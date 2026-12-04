// Intrinsic text size: what a text leaf needs, so layout can size it from its content.
#pragma once

#include "drawgui/render/font_catalog.h"
#include "drawgui/render/render_tree.h"

namespace dg {

// Content-box measurement of one TextStyle (padding is the box's, not counted here;
// TextStyle::inset IS counted, on both sides).
struct TextExtent {
  int min_width = 0;  // min-content: the widest unbreakable word (== max_width when not wrapping)
  int max_width = 0;  // max-content: the widest line with no wrapping at all
  int width = 0;      // used width at the offered width: max_width, or the offer when wrapping
  int height = 0;     // height at `width`: one line, or the wrapped line count x line height
};

// `available` is the content width on offer (kUnbounded = none). Non-wrapping text is one line and
// ignores it. Empty text, an invalid font or a non-positive size measure as all zeros.
[[nodiscard]] TextExtent measure_text(const FontCatalog& fonts, const TextStyle& text,
                                      int available);

}  // namespace dg
