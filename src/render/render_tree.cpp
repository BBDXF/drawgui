#include "drawgui/render/render_tree.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <utility>
#include <vector>

// The tree owns an sk_sp<SkPicture>, so ~Impl - and therefore ~RenderTree,
// which is defined here - needs the complete type.
#include "include/core/SkPicture.h"

#include "render/tree_impl.h"

namespace dg {

bool clips_atomically(const NodeStyle& style) {
  // Rounded corners only, and text deliberately NOT - which is the opposite of
  // what sub-step 3 first assumed.
  //
  // Both are anti-aliased, so the expectation was that both would be
  // clip-dependent. Measured instead (examples/05_widgets --clip-probe, 600
  // random clips that cut the shape): a rounded rectangle differs by 582
  // pixels at zero slack and needs one pixel of slack to reach zero, matching
  // sub-step 1; TEXT DIFFERS BY ZERO at zero slack. Glyphs go through a mask
  // cache and a clip masks the blit, rather than through the analytic coverage
  // a path fill computes.
  //
  // Adding text here costs 1.57x the demo's damage and buys nothing.
  // tests/unit/test_text_damage.cpp holds the shape that proves it - a damage
  // rectangle laid across a run of glyphs - because the interaction scene
  // never cuts a label and so cannot see this either way.
  return !style.radii.is_zero();
}

int shadow_reach(const NodeStyle& style) {
  if (!style.shadow.has_value()) {
    return 0;
  }
  const ShadowStyle& shadow = *style.shadow;

  // Three sigma covers 99.7% of a Gaussian's energy, which is the same
  // convention Skia's own docs use when they describe a blur's practical
  // extent. A tighter bound would need to read the exact tail Skia's box-blur
  // approximation produces; this one only has to be a SAFE superset (see
  // declared_paint_bounds's own comment), and the gap costs a few repainted
  // pixels nobody can see rather than a damage rectangle that is too small.
  const float blur_extent = shadow.blur_radius * 3.0F;
  const float offset_extent = std::max(std::abs(shadow.offset_x), std::abs(shadow.offset_y));
  const float spread_extent = std::max(0.0F, shadow.spread);
  return static_cast<int>(std::ceil(blur_extent + offset_extent + spread_extent));
}

void RenderTree::Impl::reposition(std::uint32_t root_index) {
  std::vector<std::uint32_t> stack{root_index};
  while (!stack.empty()) {
    const std::uint32_t index = stack.back();
    stack.pop_back();
    Node& node = nodes[index];
    if (index == 0) {
      node.absolute = node.local;
      node.clip_bounds.reset();
    } else {
      const Node& parent = nodes[node.parent];
      node.absolute = node.local.offset_by(parent.absolute.x - parent.scroll_offset.x,
                                           parent.absolute.y - parent.scroll_offset.y);
      if (node.style.sticky != Sticky::kNone) {
        // Pinned: undo the scroll of the nearest scrolled ancestor on the
        // sticky axes, so the node keeps its unscrolled position in the viewport.
        for (std::uint32_t up = node.parent;; up = nodes[up].parent) {
          const PixelPoint off = nodes[up].scroll_offset;
          if (off.x != 0 || off.y != 0) {
            const bool pin_x = node.style.sticky == Sticky::kLeft || node.style.sticky == Sticky::kBoth;
            const bool pin_y = node.style.sticky == Sticky::kTop || node.style.sticky == Sticky::kBoth;
            node.absolute = node.absolute.offset_by(pin_x ? off.x : 0, pin_y ? off.y : 0);
            break;
          }
          if (up == 0) {
            break;
          }
        }
      }

      // The clip a child inherits is everything its ancestors impose, and
      // this is where "nested clips intersect" is actually implemented: the
      // parent's own box joins the set only if the parent asked to clip, and
      // it is INTERSECTED with what the parent had already inherited rather
      // than replacing it. Taking the innermost clip alone is the classic
      // wrong answer - an inner box wider than its clipped grandparent would
      // hand its children back the space the grandparent removed.
      node.clip_bounds = parent.clip_bounds;
      if (clips_subtree(parent.style)) {
        node.clip_bounds = node.clip_bounds.has_value()
                               ? intersect(*node.clip_bounds, clip_box(parent.absolute, parent.style))
                               : clip_box(parent.absolute, parent.style);
      }
    }
    for (const std::uint32_t child : node.children) {
      stack.push_back(child);
    }
  }
}

void RenderTree::Impl::damage_subtree(std::uint32_t root_index) {
  std::vector<std::uint32_t> stack{root_index};
  while (!stack.empty()) {
    const std::uint32_t index = stack.back();
    stack.pop_back();

    // The VISIBLE extent, not the declared one. A node inside a clip cannot
    // put a pixel outside it, so damaging its whole box would ask for a
    // repaint - and, through painted(), a present - of a region the user
    // cannot see. A node clipped away entirely contributes nothing at all,
    // and DamageRegion::add already ignores an empty rectangle.
    damage.add(nodes[index].visible_bounds());
    for (const std::uint32_t child : nodes[index].children) {
      stack.push_back(child);
    }
  }
}

void RenderTree::Impl::invalidate(std::uint32_t index) {
  picture_stale = true;
  damage_subtree(index);
}

void RenderTree::Impl::retire_damage(DamageRegion just_painted) {
  painted = std::move(just_painted);
  damage = DamageRegion{max_damage_rects};
}

RenderTree::RenderTree(const TreeSpec& spec) : impl_(std::make_unique<Impl>()) {
  impl_->viewport = spec.viewport;
  impl_->fonts = spec.fonts;
  impl_->images = spec.images;
  impl_->paint_mode = spec.paint_mode;
  impl_->max_damage_rects = spec.max_damage_rects;
  impl_->damage = DamageRegion{spec.max_damage_rects};
  impl_->painted = DamageRegion{spec.max_damage_rects};

  Node root_node;
  root_node.local = PixelRect{0, 0, spec.viewport.width, spec.viewport.height};
  root_node.absolute = root_node.local;
  root_node.style = spec.background;
  root_node.clip_atomic = clips_atomically(spec.background);
  impl_->nodes.push_back(std::move(root_node));
  damage_all();
}

RenderTree::RenderTree(RenderTree&&) noexcept = default;
RenderTree& RenderTree::operator=(RenderTree&&) noexcept = default;

// Out of line because Impl is incomplete in the header.
RenderTree::~RenderTree() = default;

NodeId RenderTree::add_child(NodeId parent, const PixelRect& bounds, const NodeStyle& style) {
  std::uint32_t index = 0;
  if (!impl_->free_indices.empty()) {
    // Reuse a tombstoned slot rather than growing forever - the free-list
    // half of the generation-counter design, mirrored from
    // AnimationEngine::allocate_slot(). The slot's `generation` was already
    // bumped by remove_child(); this call inherits that value rather than
    // resetting it, which is exactly what makes a stale NodeId naming the
    // old occupant fail is_valid() against the new one.
    index = impl_->free_indices.back();
    impl_->free_indices.pop_back();
  } else {
    index = static_cast<std::uint32_t>(impl_->nodes.size());
    impl_->nodes.emplace_back();
  }
  const std::uint32_t generation = impl_->nodes[index].generation;

  Node node;
  node.generation = generation;
  node.local = bounds;
  node.style = style;
  node.clip_atomic = clips_atomically(style);
  node.parent = parent.index;
  impl_->nodes[index] = std::move(node);
  impl_->nodes[parent.index].children.push_back(index);

  impl_->reposition(index);
  impl_->invalidate(index);
  return NodeId{index, generation};
}

bool RenderTree::is_valid(NodeId id) const {
  return id.index < impl_->nodes.size() && !impl_->nodes[id.index].removed &&
         impl_->nodes[id.index].generation == id.generation;
}

bool RenderTree::remove_child(NodeId id, RemovalKey /*key*/) {
  // The root has no parent to detach from, and design.md's own append-only
  // root (index 0, never reassigned) is what every ancestor walk in this
  // codebase terminates on - removing it is a reported failure, not a
  // no-op that leaves a caller guessing why nothing looked different.
  if (id == root() || !is_valid(id)) {
    return false;
  }

  // Damage the subtree's LAST visible bounds before anything is mutated -
  // the "old bounds ∪ new bounds" rule with new bounds empty, since nothing
  // will ever paint there again. This must run before detachment: damage_
  // subtree() walks live `children` links, which the tombstoning loop below
  // clears.
  impl_->invalidate(id.index);

  // Collect the whole subtree (id included) before mutating anything -
  // tombstoning a node clears its `children`, so the walk has to finish
  // first.
  std::vector<std::uint32_t> subtree{id.index};
  for (std::size_t i = 0; i < subtree.size(); ++i) {
    for (const std::uint32_t child : impl_->nodes[subtree[i]].children) {
      subtree.push_back(child);
    }
  }

  const std::uint32_t parent_index = impl_->nodes[id.index].parent;
  std::vector<std::uint32_t>& siblings = impl_->nodes[parent_index].children;
  siblings.erase(std::remove(siblings.begin(), siblings.end(), id.index), siblings.end());

  for (const std::uint32_t index : subtree) {
    Node& victim = impl_->nodes[index];
    victim.removed = true;
    victim.generation += 1;
    victim.children.clear();
    victim.paragraph_cache.reset();
    // `parent` is deliberately left alone rather than reset to its
    // default (0, the root's own index): RenderTree::parent() below
    // refuses to read a tombstoned node's fields at all, so nothing ever
    // observes this value again - resetting it would only recreate the
    // exact "a removed slot's default parent looks like the root" trap
    // the generation-counter argument was written to
    // avoid, one field away from where the guard actually lives.
    impl_->free_indices.push_back(index);
  }
  return true;
}

bool RenderTree::move_child(NodeId id, NodeId new_parent, std::optional<NodeId> before) {
  if (id == root() || !is_valid(id) || !is_valid(new_parent)) {
    return false;
  }
  if (before.has_value() && (!is_valid(*before) || *before == id || *before == root() ||
                             impl_->nodes[before->index].parent != new_parent.index)) {
    return false;
  }
  // Walking up from new_parent must never meet `id`, or the subtree would
  // become its own ancestor.
  for (std::uint32_t index = new_parent.index;; index = impl_->nodes[index].parent) {
    if (index == id.index) {
      return false;
    }
    if (index == 0) {
      break;
    }
  }

  impl_->invalidate(id.index);

  const std::uint32_t old_parent = impl_->nodes[id.index].parent;
  std::vector<std::uint32_t>& old_siblings = impl_->nodes[old_parent].children;
  old_siblings.erase(std::remove(old_siblings.begin(), old_siblings.end(), id.index),
                     old_siblings.end());

  std::vector<std::uint32_t>& siblings = impl_->nodes[new_parent.index].children;
  auto position = siblings.end();
  if (before.has_value()) {
    position = std::find(siblings.begin(), siblings.end(), before->index);
  }
  siblings.insert(position, id.index);
  impl_->nodes[id.index].parent = new_parent.index;

  impl_->reposition(id.index);
  impl_->invalidate(id.index);
  return true;
}

std::size_t RenderTree::node_count() const {
  return impl_->nodes.size();
}

float RenderTree::scale() const {
  return impl_->scale;
}

void RenderTree::set_scale(float scale) {
  if (!(scale > 0.0F) || scale == impl_->scale) {
    return;
  }
  impl_->scale = scale;
  impl_->picture_stale = true;
  damage_all();
}

PixelRect to_device_rect(const PixelRect& logical, float scale) {
  if (scale == 1.0F) {
    return logical;
  }
  const int left = static_cast<int>(std::floor(static_cast<float>(logical.x) * scale));
  const int top = static_cast<int>(std::floor(static_cast<float>(logical.y) * scale));
  const int right = static_cast<int>(std::ceil(static_cast<float>(logical.x + logical.width) * scale));
  const int bottom = static_cast<int>(std::ceil(static_cast<float>(logical.y + logical.height) * scale));
  return PixelRect{left, top, right - left, bottom - top};
}

PixelRect to_logical_rect(const PixelRect& device, float scale) {
  if (scale == 1.0F) {
    return device;
  }
  const int left = static_cast<int>(std::floor(static_cast<float>(device.x) / scale));
  const int top = static_cast<int>(std::floor(static_cast<float>(device.y) / scale));
  const int right = static_cast<int>(std::ceil(static_cast<float>(device.x + device.width) / scale));
  const int bottom = static_cast<int>(std::ceil(static_cast<float>(device.y + device.height) / scale));
  return PixelRect{left, top, right - left, bottom - top};
}

PixelSize RenderTree::viewport() const {
  return impl_->viewport;
}

const NodeStyle& RenderTree::style(NodeId id) const {
  return impl_->nodes[id.index].style;
}

NodeId RenderTree::parent(NodeId id) const {
  // An invalid `id` (out of range, tombstoned, or a stale generation) is
  // its own parent - the same sentinel the root already uses to terminate
  // a climb - rather than reading nodes[id.index].parent, which a
  // tombstoned slot never clears. Reading it anyway is the exact trap:
  // remove_child() leaves a dead slot's `parent` field pointing at its OLD
  // real ancestor, and a climb that trusted it would walk up through a
  // node that no longer exists as if nothing had happened, rather than
  // stopping the moment it met one. Every ancestor walk in this codebase
  // (WidgetSet::owner_of() and its three siblings, Focus::is_within(),
  // the shortcut router's resolve_action()) is built on `id == parent(id)`
  // terminating the loop, so this one check is what makes all of them
  // removal-safe at once rather than needing four separate fixes.
  if (!is_valid(id)) {
    return id;
  }
  const std::uint32_t parent_index = impl_->nodes[id.index].parent;
  return NodeId{parent_index, impl_->nodes[parent_index].generation};
}

std::vector<NodeId> RenderTree::children(NodeId id) const {
  const std::vector<std::uint32_t>& raw = impl_->nodes[id.index].children;
  std::vector<NodeId> result;
  result.reserve(raw.size());
  for (const std::uint32_t index : raw) {
    result.push_back(NodeId{index, impl_->nodes[index].generation});
  }
  return result;
}

std::optional<NodeId> RenderTree::hit_test(PixelPoint point) const {
  const std::uint32_t index = impl_->hit_test(point);
  if (index >= impl_->nodes.size()) {
    return std::nullopt;
  }
  return NodeId{index, impl_->nodes[index].generation};
}

PixelRect RenderTree::local_bounds(NodeId id) const {
  return impl_->nodes[id.index].local;
}

PixelRect RenderTree::absolute_bounds(NodeId id) const {
  return impl_->nodes[id.index].absolute;
}

void RenderTree::set_style(NodeId id, const NodeStyle& style) {
  Node& node = impl_->nodes[id.index];

  // A change to the clip is the one style change that moves pixels the node
  // does not own. Turning a clip ON hides descendants that were painted
  // outside it, and those pixels are damaged HERE, while clip_bounds still
  // describes where they used to be allowed to go - after the update they are
  // unreachable and nothing would ever repaint them. Same shape as
  // set_local_bounds()'s damage-then-move, and the same class of bug.
  const bool clip_changed = clips_subtree(node.style) != clips_subtree(style) ||
                            (clips_subtree(style) && node.style.radii != style.radii);

  // A shadow's reach is the same class of bug one field over: shrinking or
  // removing a shadow uncovers pixels that were only ever reachable through
  // the OLD, wider outset - shadow_reach(node.style) still reads the value
  // about to be replaced, so damaging now (before the assignment below)
  // reaches them. Growing a shadow needs no such care (invalidate() below
  // damages the new, larger extent regardless), but the two directions are
  // one comparison rather than two branches, so it is not worth telling them
  // apart.
  const bool shadow_changed = shadow_reach(node.style) != shadow_reach(style);

  // Hiding or showing a node adds or removes its whole subtree's pixels.
  const bool visibility_changed = node.style.visible != style.visible;
  const bool sticky_changed = node.style.sticky != style.sticky;

  if (clip_changed || shadow_changed || visibility_changed || sticky_changed) {
    impl_->damage_subtree(id.index);
  }

  const bool text_changed = node.style.text != style.text;
  TextStyle previous_text;
  if (text_changed) {
    node.paragraph_cache.reset();
    if (impl_->text_changed) {
      previous_text = node.style.text;
    }
  }
  node.style = style;
  node.clip_atomic = clips_atomically(style);
  if (clip_changed || sticky_changed) {
    impl_->reposition(id.index);
  }
  impl_->invalidate(id.index);
  if (text_changed && impl_->text_changed) {
    impl_->text_changed(id, previous_text);
  }
}

void RenderTree::set_fill(NodeId id, Color fill) {
  impl_->nodes[id.index].style.fill = fill;
  impl_->invalidate(id.index);
}

void RenderTree::set_text(NodeId id, const TextStyle& text) {
  NodeStyle& style = impl_->nodes[id.index].style;
  if (style.text == text) {
    return;
  }
  TextStyle previous_text;
  if (impl_->text_changed) {
    previous_text = style.text;
  }
  style.text = text;
  impl_->nodes[id.index].paragraph_cache.reset();
  impl_->nodes[id.index].clip_atomic = clips_atomically(style);
  impl_->invalidate(id.index);
  if (impl_->text_changed) {
    impl_->text_changed(id, previous_text);
  }
}

void RenderTree::set_image(NodeId id, const ImageStyle& image) {
  NodeStyle& style = impl_->nodes[id.index].style;
  if (style.image == image) {
    return;
  }
  style.image = image;
  impl_->invalidate(id.index);
}

void RenderTree::set_local_bounds(NodeId id, const PixelRect& bounds) {
  // The vacated pixels are damaged before the move and the occupied ones
  // after it. Damaging only the destination is what leaves a trail of stale
  // paint behind a moving node.
  impl_->damage_subtree(id.index);
  Node& node = impl_->nodes[id.index];
  if (node.local.width != bounds.width) {
    node.paragraph_cache.reset();
  }
  node.local = bounds;
  impl_->reposition(id.index);
  impl_->invalidate(id.index);
}

void RenderTree::set_local_origin(NodeId id, int x, int y) {
  const PixelRect& local = impl_->nodes[id.index].local;
  set_local_bounds(id, PixelRect{x, y, local.width, local.height});
}

void RenderTree::set_scroll_offset(NodeId id, PixelPoint offset) {
  Node& node = impl_->nodes[id.index];
  if (node.scroll_offset == offset) {
    // A caller re-asserting the offset it already has is the common case in
    // an interaction loop that recomputes a clamp on every event, exactly as
    // set_text() does for a label re-asserting its string.
    return;
  }
  // Damage-then-move: the OLD positions of every descendant are damaged while
  // `scroll_offset` still describes where they used to be, then the offset
  // updates, `reposition()` recomputes `absolute` for the whole subtree, and
  // `invalidate()` damages the NEW positions. Skipping the first half is what
  // leaves a trail of the previous frame's content behind, the same defect
  // set_local_bounds() exists to avoid for an ordinary move.
  impl_->damage_subtree(id.index);
  node.scroll_offset = offset;
  impl_->reposition(id.index);
  impl_->invalidate(id.index);
}

PixelPoint RenderTree::scroll_offset(NodeId id) const {
  return impl_->nodes[id.index].scroll_offset;
}

void RenderTree::resize(PixelSize viewport) {
  impl_->viewport = viewport;
  impl_->nodes[0].local = PixelRect{0, 0, viewport.width, viewport.height};
  impl_->reposition(0);
  impl_->picture_stale = true;
  damage_all();
}

const DamageRegion& RenderTree::damage() const {
  return impl_->damage;
}

const DamageRegion& RenderTree::painted() const {
  return impl_->painted;
}

void RenderTree::damage_rect(const PixelRect& rect) {
  impl_->damage.add(rect);
}

const FontCatalog* RenderTree::fonts() const {
  return impl_->fonts.has_value() ? &*impl_->fonts : nullptr;
}

void RenderTree::set_text_changed_hook(std::function<void(NodeId, const TextStyle&)> hook) {
  impl_->text_changed = std::move(hook);
}

std::size_t RenderTree::paragraph_cache_size() const {
  return static_cast<std::size_t>(
      std::count_if(impl_->nodes.begin(), impl_->nodes.end(),
                    [](const Node& node) { return !node.removed && node.paragraph_cache; }));
}

void RenderTree::damage_all() {
  impl_->damage.clear();
  impl_->damage.add(PixelRect{0, 0, impl_->viewport.width, impl_->viewport.height});
}

std::vector<VideoLayer> RenderTree::video_layers() const {
  std::vector<VideoLayer> out;
  if (!impl_->nodes.empty()) {
    impl_->collect_video_layers(0, out);
  }
  return out;
}

RepaintStats RenderTree::repaint(RasterSurface& surface) {
  DamageRegion expanded = impl_->expand(impl_->damage);
  RepaintStats stats = impl_->paint(surface, expanded);
  stats.requested_pixels = impl_->damage.area();
  impl_->retire_damage(std::move(expanded));
  return stats;
}

RepaintStats RenderTree::repaint_full(RasterSurface& surface) {
  DamageRegion whole{1};
  whole.add(PixelRect{0, 0, impl_->viewport.width, impl_->viewport.height});
  RepaintStats stats = impl_->paint(surface, whole);
  stats.requested_pixels = stats.pixels;
  impl_->retire_damage(std::move(whole));
  return stats;
}

}  // namespace dg
