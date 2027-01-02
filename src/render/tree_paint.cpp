#include <cstdint>
#include <utility>
#include <vector>

#include "include/core/SkCanvas.h"
#include "include/core/SkPicture.h"
#include "include/core/SkPictureRecorder.h"
#include "include/core/SkRect.h"

#include "render/image_access.h"
#include "render/image_catalog_impl.h"
#include "render/skia_paint.h"
#include "render/tree_impl.h"

namespace dg {
namespace {

// A clip-atomic node needs one pixel of slack around it, not merely
// containment. Measured: a clip laid exactly on a rounded rectangle's bounds
// still changes its coverage, while one pixel of margin makes the result
// bit-identical - 3200 randomized clips, zero differing pixels at a slack of
// one, 19544 at a slack of zero. Skia's analytic anti-aliasing evidently
// walks a row and a column past the geometry.
//
// A ROUNDED CLIP OBEYS THE SAME NUMBER, and that was measured rather than
// assumed - it is the question this slice was warned about. Reference clip
// stack {rrect} against subject {damage rect, rrect}, compared inside the
// damage rect, 600 randomized damage rectangles per cell:
//
//     clip                     slack 0    slack 1    slack 2
//     square clipRect(aa=0)      0          0          0
//     rounded clipRRect r=6     18          0          0
//     rounded clipRRect r=18   204          0          0
//     nested rounded r=6        86          0          0
//     nested rounded r=18      476          0          0
//
// So one pixel is necessary and sufficient for a rounded clip too, nesting
// included, and NO NEW RULE IS NEEDED: a rounded clipper has non-zero radii,
// which already makes clips_atomically() true for it, so expand() already
// grows any damage rectangle touching it to contain it and its halo. Its
// descendants are confined to its box, so they are inside that rectangle as
// well and the damage clip never cuts one.
constexpr int kAntiAliasSlack = 1;

}  // namespace

PixelRect RenderTree::Impl::subtree_extent(std::uint32_t index) const {
  PixelRect extent;
  std::vector<std::uint32_t> stack{index};
  while (!stack.empty()) {
    const std::uint32_t walk = stack.back();
    stack.pop_back();
    if (!nodes[walk].style.visible) {
      continue;
    }
    extent = join(extent, nodes[walk].visible_bounds());
    for (const std::uint32_t child : nodes[walk].children) {
      stack.push_back(child);
    }
  }
  return extent;
}

void RenderTree::Impl::paint_subtree(const PaintPass& pass, std::uint32_t index) const {
  const Node& node = nodes[index];

  // A subtree faded to nothing is skipped rather than composited and then
  // multiplied away. Its descendants cannot become visible again further
  // down - alpha only ever multiplies - so this is a pruning, not a shortcut
  // that a nested opacity could invalidate.
  if (paints_nothing(node.style)) {
    return;
  }

  const bool layered = needs_layer(node.style);
  if (layered) {
    // The layer covers the whole subtree, not the node's own box: a child is
    // free to overflow its parent here, and a layer sized to the parent would
    // silently cut the overflow away - Skia treats saveLayer bounds as a clip,
    // not merely as an allocation hint.
    //
    // NO ANTI-ALIAS SLACK, and that is a proof rather than an omission. The
    // one-pixel halo a damage rectangle carries exists because a damage
    // rectangle DIFFERS between an incremental and a full repaint, so a
    // rounded node cut by one is rasterized under two different clips. This
    // rectangle is derived from the tree alone, so it is the SAME rectangle in
    // both passes; a rounded node flush with its edge is cut identically in
    // both and produces identical pixels. Inflating it was measured to change
    // nothing - the injection that removed the slack was the one defect of
    // thirteen that no test could see - so the constant is not carried here
    // just because it is carried next door.
    //
    // VISIBLE bounds, not declared ones. A descendant an ancestor clip has
    // removed entirely has no pixels, so including it would open an offscreen
    // buffer for a region that paints nothing.
    const PixelRect extent = subtree_extent(index);
    if (extent.is_empty()) {
      return;
    }
    if (pass.region.has_value() && !intersects(extent, *pass.region)) {
      return;
    }
    const SkRect bounds = detail::to_sk_rect(extent);
    pass.canvas->saveLayerAlphaf(&bounds, node.style.opacity);
    ++pass.stats->layers;
  }

  paint_node_and_children(pass, index);

  if (layered) {
    pass.canvas->restore();
  }
}

void RenderTree::Impl::paint_node_and_children(const PaintPass& pass,
                                               std::uint32_t index) const {
  const Node& node = nodes[index];
  const PixelRect visible = node.visible_bounds();

  const bool wanted = !pass.region.has_value() || intersects(visible, *pass.region);
  if (wanted) {
    detail::paint_node(*pass.canvas, node.absolute, node.style, pass.fonts, pass.images,
                       &node.paragraph_cache);
    ++pass.stats->nodes_drawn;
  }

  if (node.children.empty()) {
    return;
  }

  const bool clipping = clips_subtree(node.style);
  if (clipping) {
    // A clip with no area removes everything under it, so the subtree is not
    // traversed at all rather than traversed under an empty clip.
    //
    // MEASURED TO BE INERT TODAY, and kept anyway with the reason written
    // down rather than left to be rediscovered. Deleting it passes every test
    // in this project, because both of the things it looks like it is
    // protecting are already guaranteed elsewhere: PixelRect::from_edges
    // cannot produce an inverted rectangle, so Skia never sees one; and
    // fit_radii() returns zero radii for an empty box, so apply_clip() takes
    // clipRect rather than handing SkRRect a degenerate one. An empty clip
    // then removes the subtree by itself and the pixels are identical.
    //
    // What it buys is that the traversal STOPS, which is the only thing that
    // will still be true when a clip shape arrives that is not derived from a
    // PixelRect. tests/unit/test_clip.cpp asserts the guarantee at its real
    // source instead - fit_radii of an empty rectangle is zero.
    if (clip_box(node.absolute, node.style).is_empty() || visible.is_empty()) {
      return;
    }
    if (pass.region.has_value() && !intersects(visible, *pass.region)) {
      return;
    }
    pass.canvas->save();
    detail::apply_clip(*pass.canvas, clip_box(node.absolute, node.style),
                       clip_radii(node.style));
  }

  for (const std::uint32_t child : node.children) {
    if (nodes[child].style.sticky == Sticky::kNone) {
      paint_subtree(pass, child);
    }
  }
  // Sticky children paint above their siblings.
  for (const std::uint32_t child : node.children) {
    if (nodes[child].style.sticky != Sticky::kNone) {
      paint_subtree(pass, child);
    }
  }

  if (clipping) {
    pass.canvas->restore();
  }
}

namespace {

// A node an ancestor clip removes entirely paints nothing, so nothing about
// it can be cut by a damage rectangle and it must not drag one wider. Without
// this a rounded node scrolled far outside its clipping container would keep
// forcing its own area into every damage rectangle that reached it.
//
// SHADOW-ATOMIC NODES ARE THE SAME QUESTION, not a second one: a blurred
// shadow reads neighbouring pixels exactly as a rounded rectangle's analytic
// anti-aliasing does, so cutting either with a damage
// rectangle changes the pixels inside the cut. shadow_atomic() is therefore
// ORed alongside clip_atomic here rather than given its own growth loop.
[[nodiscard]] bool can_be_cut(const Node& node) {
  return (node.clip_atomic || shadow_atomic(node.style)) && !node.visible_bounds().is_empty();
}

}  // namespace

PixelRect RenderTree::Impl::expand_to_whole_nodes(PixelRect region) const {
  bool grew = true;
  while (grew) {
    grew = false;
    for (const Node& node : nodes) {
      // declared_paint_bounds(), not node.absolute directly: a shadow paints
      // outside the node's own box by definition, so the region a damage
      // rectangle must swallow whole is the OUTSET box for a shadowed node
      // and node.absolute unchanged for every node this project already had
      // (shadow_reach() is 0 without a shadow, so this is byte-for-byte the
      // prior behaviour for every scene built before this slice).
      const PixelRect declared = declared_paint_bounds(node.absolute, node.style);
      const PixelRect halo = declared.inflated_by(kAntiAliasSlack);
      if (can_be_cut(node) && intersects(declared, region) && !contains(region, halo)) {
        region = join(region, halo);
        grew = true;
      }
    }
  }
  return region;
}

DamageRegion RenderTree::Impl::expand(const DamageRegion& raw) const {
  DamageRegion grown{max_damage_rects};
  for (const PixelRect& rect : raw.rects()) {
    grown.add(expand_to_whole_nodes(rect));
  }
  // Merging two expanded rectangles - either because they now overlap or
  // because the cap forced it - can produce one that cuts a node again.
  for (bool stable = false; !stable;) {
    stable = true;
    DamageRegion next{max_damage_rects};
    for (const PixelRect& rect : grown.rects()) {
      const PixelRect expanded = expand_to_whole_nodes(rect);
      stable = stable && expanded == rect;
      next.add(expanded);
    }
    grown = std::move(next);
  }
  return grown;
}

void RenderTree::Impl::record() {
  SkPictureRecorder recorder;
  SkCanvas* canvas = recorder.beginRecording(
      detail::to_sk_rect(PixelRect{0, 0, viewport.width, viewport.height}));
  RepaintStats discarded;
  PaintPass pass;
  pass.canvas = canvas;
  pass.fonts = fonts.has_value() ? &*fonts : nullptr;
  pass.images = images.has_value() ? &*images : nullptr;
  pass.stats = &discarded;
  paint_subtree(pass, 0);
  picture = recorder.finishRecordingAsPicture();
  picture_stale = false;
}

void RenderTree::Impl::paint_region(SkCanvas& canvas, const PixelRect& region,
                                    RepaintStats& stats) {
  ++stats.rects;
  stats.pixels += region.area();

  canvas.save();
  // Anti-aliasing off: the clip is a pixel mask, not a shape, and an
  // anti-aliased edge would blend the boundary of a damage rectangle
  // differently from the same pixels in a full repaint.
  canvas.clipRect(detail::to_sk_rect(region), false);
  // `region` is in DEVICE pixels; the tree is in logical ones. Scale once, here.
  PixelRect logical_region = region;
  if (scale != 1.0F) {
    canvas.scale(scale, scale);
    logical_region = to_logical_rect(region, scale);
  }

  // Switched rather than branched, so that a third paint mode is a compile
  // error here instead of quietly taking the direct path.
  switch (paint_mode) {
    case PaintMode::kPicture:
      if (picture) {
        canvas.drawPicture(picture.get());
        stats.nodes_drawn += nodes.size();
        break;
      }
      // Recording can fail; drawing nothing would be worse than traversing.
      [[fallthrough]];
    case PaintMode::kDirect: {
      // Depth-first, and that is what a clip costs structurally: a clip is a
      // canvas state that has to be pushed before a subtree and popped after
      // it, so the flat pre-order list this used to walk - which had
      // forgotten where the subtrees were - is gone rather than kept beside
      // a traversal that no longer reads it. The order visited is identical,
      // so the z-order is unchanged.
      PaintPass pass;
      pass.canvas = &canvas;
      pass.fonts = fonts.has_value() ? &*fonts : nullptr;
      pass.images = images.has_value() ? &*images : nullptr;
      pass.region = logical_region;
      pass.stats = &stats;
      paint_subtree(pass, 0);
      break;
    }
  }
  canvas.restore();
}

void RenderTree::Impl::collect_video_layers(std::uint32_t index,
                                            std::vector<VideoLayer>& out) const {
  const Node& node = nodes[index];
  if (paints_nothing(node.style)) {
    return;
  }
  const PixelRect visible = node.visible_bounds();
  const ImageStyle& image = node.style.image;
  if (images.has_value() && image.source.is_valid() && !visible.is_empty() &&
      !node.absolute.is_empty()) {
    const ImageEntry* entry = ImageAccess::entry(*images, image.source);
    if (entry != nullptr && entry->gl_texture != 0 && entry->gl_width > 0 &&
        entry->gl_height > 0) {
      const auto dst = detail::image_dst(node.absolute, static_cast<float>(entry->gl_width),
                                         static_cast<float>(entry->gl_height), image.fit);
      VideoLayer layer;
      layer.texture = entry->gl_texture;
      layer.width = entry->gl_width;
      layer.height = entry->gl_height;
      layer.bottom_left = entry->gl_bottom_left;
      layer.dst_x = dst[0];
      layer.dst_y = dst[1];
      layer.dst_w = dst[2];
      layer.dst_h = dst[3];
      layer.node = node.absolute;
      layer.radii = node.style.radii;
      layer.clip = visible;
      layer.scale = scale;
      out.push_back(layer);
    }
  }
  for (const std::uint32_t child : node.children) {
    if (nodes[child].style.sticky == Sticky::kNone) {
      collect_video_layers(child, out);
    }
  }
  for (const std::uint32_t child : node.children) {
    if (nodes[child].style.sticky != Sticky::kNone) {
      collect_video_layers(child, out);
    }
  }
}

RepaintStats RenderTree::Impl::paint(RasterSurface& surface, const DamageRegion& region) {
  RepaintStats stats;
  stats.nodes_total = nodes.size();
  if (paint_mode == PaintMode::kPicture && picture_stale) {
    record();
    stats.recorded = true;
  }

  const PixelRect surface_bounds{0, 0, surface.width(), surface.height()};
  SkCanvas* canvas = surface.sk_canvas();
  for (const PixelRect& requested : region.rects()) {
    const PixelRect clipped = intersect(to_device_rect(requested, scale), surface_bounds);
    if (!clipped.is_empty()) {
      paint_region(*canvas, clipped, stats);
    }
  }
  return stats;
}

}  // namespace dg
