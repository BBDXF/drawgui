// Painting one node, and the one geometry conversion the render layer needs.
//
// Split out of render_tree.cpp rather than inlined there because it is the
// only part of the render layer that names Skia types, and because both this
// file and the tree's picture recorder need the rectangle conversion. It is
// an implementation header under src/, not an interface: nothing outside the
// library can include it, and it exists because two translation units share
// code today rather than because a second implementation is anticipated.

#pragma once

#include <memory>

#include "drawgui/base/pixel_geometry.h"
#include <array>

#include "drawgui/render/render_tree.h"

#include "include/core/SkRect.h"

class SkCanvas;

namespace dg::detail {

[[nodiscard]] SkRect to_sk_rect(const PixelRect& rect);

// Where an image of `source_width` x `source_height` lands inside `bounds`
// under `fit` ({x, y, w, h}); the same arithmetic paint_image() uses, shared
// with the GL presenter's video layers so the texture lands where the hole is.
[[nodiscard]] std::array<float, 4> image_dst(const PixelRect& bounds, float source_width,
                                             float source_height, ImageFit fit);

// Draws `style` at `bounds`, touching no pixel outside `bounds`. That
// containment is the contract the whole damage model rests on: a node whose
// paint escapes its declared rectangle leaves pixels that nothing will ever
// invalidate.
//
// `fonts` may be null, and is null for every tree built before sub-step 3. A
// node asking for text without a catalog to resolve its family draws no text,
// which is the same visible outcome as naming a family the machine does not
// have - deliberately, because with no fallback chain those two failures have
// the same cause and the same fix.
//
// `images` may be null the same way `fonts` may: a tree built before this
// slice names no image, so a null catalog and an invalid ImageId produce the
// identical visible outcome - the placeholder colour, or nothing.
struct ParagraphCacheEntry;

// `paragraph_cache` is the node's own slot for a wrapped paragraph's layout
// (Node::paragraph_cache); null means "build every time".
void paint_node(SkCanvas& canvas, const PixelRect& bounds, const NodeStyle& style,
                const FontCatalog* fonts, const ImageCatalog* images,
                std::shared_ptr<ParagraphCacheEntry>* paragraph_cache = nullptr);

// Confines everything drawn until the matching restore() to `bounds` rounded
// by `radii`.
//
// ANTI-ALIASED FOR A ROUNDED SHAPE, ALIASED FOR A SQUARE ONE, and the two
// halves are decided by different arguments. A square clip lands on integer
// pixel boundaries, so anti-aliasing it could only blend an edge that has no
// fraction to blend - and the damage clip in paint_region() is aliased for
// exactly that reason, so an aliased square clip is also the one that cannot
// disagree with it. A rounded clip has a real curve, and the whole point of
// the feature is that content follows the curve rather than its bounding box.
//
// The radii handed to SkRRect are fit_radii()'s, not the caller's, so that
// hit testing - which asks clip_contains() about the same numbers - cannot
// answer for a shape the rasterizer never drew.
void apply_clip(SkCanvas& canvas, const PixelRect& bounds, const Radii& radii);

}  // namespace dg::detail
