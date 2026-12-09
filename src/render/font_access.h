// Internal access to a FontCatalog's typefaces and to the runs a string breaks
// into.
//
// The public header names no Skia type, and the paint path needs one. This
// header is the seam between those two facts: it lives under src/, nothing
// outside the library can include it, and it exists so that skia_paint.cpp can
// turn a FontId into an SkTypeface, and a TextStyle into a sequence of faces,
// without FontCatalog growing a public accessor that leaks Skia into include/.

#pragma once

#include <cstddef>
#include <vector>

#include "drawgui/render/font_catalog.h"
#include "drawgui/render/render_tree.h"

#include "include/core/SkFontMgr.h"
#include "include/core/SkFontStyle.h"
#include "include/core/SkRefCnt.h"
#include "include/core/SkTypeface.h"

namespace skia::textlayout {
class FontCollection;
}  // namespace skia::textlayout

namespace dg {

// A maximal stretch of one string drawn by one face.
struct TextRun {
  // Never null. A run that nothing covers carries the PRIMARY typeface, so the
  // .notdef box it draws has the metrics of the font the text asked for.
  sk_sp<SkTypeface> typeface;

  // Byte offsets into TextStyle::text.
  std::size_t begin = 0;
  std::size_t end = 0;

  // How many codepoints the run spans. Only the missing-glyph path needs it -
  // it draws one .notdef per codepoint - but it is filled in either way so the
  // two run kinds have one shape.
  std::size_t codepoints = 0;

  // True when no face on this machine covers these codepoints, including when
  // the bytes are not valid UTF-8. The paint path draws glyph 0 rather than
  // the string's own glyphs, which is the deliberate, visible outcome: a
  // missing glyph must never be an invisible one.
  bool missing = false;
};

struct FontAccess {
  // Null when `id` names nothing in `catalog`, including the zero id. The
  // caller draws no text rather than substituting a family.
  [[nodiscard]] static sk_sp<SkTypeface> typeface(const FontCatalog& catalog, FontId id);

  // The SkFontMgr the catalog itself scanned with (SkFontMgr_New_Custom_
  // Directory) - what 7-2's SkParagraph seam registers as FontCollection's
  // default manager, so a paragraph's per-run family lookup resolves against
  // the exact same font set FontCatalog::resolve_text() already walked, never
  // a second, possibly-disagreeing source.
  // The OS default UI face ("system-ui" policy, see font_catalog.cpp).
  [[nodiscard]] static sk_sp<SkTypeface> default_face(const FontCatalog& catalog,
                                                      const SkFontStyle& style);

  [[nodiscard]] static sk_sp<SkFontMgr> font_manager(const FontCatalog& catalog);

  // Empty when the style names no valid font or carries no text. Otherwise
  // every byte of the string is covered by exactly one run, in order.
  // The catalog's shared SkParagraph font collection, created on first use.
  [[nodiscard]] static sk_sp<skia::textlayout::FontCollection> paragraph_collection(
      const FontCatalog& catalog);

  // The font a style actually draws with: TextStyle::family when it names a
  // family this machine has, otherwise TextStyle::font. Invalid when `font`
  // itself is invalid and no family was found.
  [[nodiscard]] static FontId effective_font(const FontCatalog& catalog, const TextStyle& text);

  // The face of `base`'s family at CSS weight `weight` (clamped to 100..900),
  // or `base` itself when weight is 400 or the family has no such face.
  [[nodiscard]] static sk_sp<SkTypeface> styled(const FontCatalog& catalog,
                                                const sk_sp<SkTypeface>& base, int weight);

  [[nodiscard]] static std::vector<TextRun> runs(const FontCatalog& catalog,
                                                 const TextStyle& text);
};

}  // namespace dg
