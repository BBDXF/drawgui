#include "render/paragraph_build.h"

#include <algorithm>
#include <cstdint>
#include <string>
#include <utility>

#include "drawgui/base/utf8.h"

#include "include/core/SkColor.h"
#include "include/core/SkFontMgr.h"
#include "include/core/SkFontStyle.h"
#include "include/core/SkString.h"
#include "modules/skparagraph/include/FontCollection.h"
#include "modules/skparagraph/include/Paragraph.h"
#include "modules/skparagraph/include/ParagraphBuilder.h"
#include "modules/skparagraph/include/ParagraphStyle.h"
#include "modules/skunicode/include/SkUnicode.h"
#include "modules/skunicode/include/SkUnicode_libgrapheme.h"

#include "render/font_access.h"
#include "render/paragraph_runs.h"

namespace dg::detail {
namespace {

std::uint64_t& build_counter() {
  static std::uint64_t count = 0;
  return count;
}

SkColor to_sk_color(Color color) {
  return static_cast<SkColor>(color.argb());
}

skia::textlayout::TextAlign to_sk_text_align(TextAlign align) {
  switch (align) {
    case TextAlign::kLeft:
      return skia::textlayout::TextAlign::kLeft;
    case TextAlign::kRight:
      return skia::textlayout::TextAlign::kRight;
    case TextAlign::kCenter:
      return skia::textlayout::TextAlign::kCenter;
  }
  return skia::textlayout::TextAlign::kLeft;
}


bool is_cjk(char32_t c) {
  return (c >= 0x2E80U && c <= 0x9FFFU && c != 0x303FU) || (c >= 0xAC00U && c <= 0xD7AFU) ||
         (c >= 0xF900U && c <= 0xFAFFU) || (c >= 0xFF00U && c <= 0xFFEFU) ||
         (c >= 0x20000U && c <= 0x3FFFFU);
}

// Not allowed before: closing punctuation and the like; not allowed after: opening brackets.
bool no_break_before(char32_t c) {
  switch (c) {
    case 0x3001: case 0x3002: case 0x3009: case 0x300B: case 0x300D: case 0x300F: case 0x3011:
    case 0xFF01: case 0xFF09: case 0xFF0C: case 0xFF0E: case 0xFF1A: case 0xFF1B: case 0xFF1F:
    case 0xFF3D: case 0xFF5D:
      return true;
    default:
      return false;
  }
}

bool no_break_after(char32_t c) {
  switch (c) {
    case 0x3008: case 0x300A: case 0x300C: case 0x300E: case 0x3010: case 0xFF08: case 0xFF3B:
    case 0xFF5B:
      return true;
    default:
      return false;
  }
}

bool break_between(char32_t previous, char32_t next, bool break_all) {
  if (no_break_before(next) || no_break_after(previous)) {
    return false;
  }
  return break_all || (is_cjk(previous) && is_cjk(next));
}

}  // namespace

ParagraphCacheEntry::ParagraphCacheEntry() = default;
ParagraphCacheEntry::~ParagraphCacheEntry() = default;

std::uint64_t paragraph_build_count() {
  return build_counter();
}

std::unique_ptr<skia::textlayout::Paragraph> build_paragraph(const FontCatalog& fonts,
                                                             const TextStyle& text,
                                                             float width) {
  if (text.text.empty() || !fonts.holds(FontAccess::effective_font(fonts, text)) || text.size <= 0.0F) {
    return nullptr;
  }

  sk_sp<SkUnicode> unicode = SkUnicodes::Libgrapheme::Make();
  if (!unicode) {
    return nullptr;
  }

  // One collection per FontCatalog, shared by every paragraph built over it
  // (FontAccess::paragraph_collection()), so its typeface lookups and
  // shaping cache survive from one build to the next.
  sk_sp<skia::textlayout::FontCollection> collection = FontAccess::paragraph_collection(fonts);
  ++build_counter();

  skia::textlayout::TextStyle base_style;
  base_style.setFontSize(text.size);
  base_style.setColor(to_sk_color(text.color));
  base_style.setFontStyle(SkFontStyle(std::clamp(text.weight, 100, 900),
                                      SkFontStyle::kNormal_Width,
                                      SkFontStyle::kUpright_Slant));
  if (!text.language.empty()) {
    base_style.setLocale(SkString(text.language));
  }

  skia::textlayout::ParagraphStyle paragraph_style;
  paragraph_style.setTextStyle(base_style);
  paragraph_style.setTextAlign(to_sk_text_align(text.align));
  const int lines = text.max_lines > 0 ? text.max_lines : (text.ellipsis && !text.wrap ? 1 : 0);
  if (lines > 0) {
    paragraph_style.setMaxLines(static_cast<std::size_t>(lines));
    paragraph_style.setEllipsis(SkString(text.ellipsis ? "\xE2\x80\xA6" : "..."));
  }

  std::unique_ptr<skia::textlayout::ParagraphBuilder> builder =
      skia::textlayout::ParagraphBuilder::make(paragraph_style, collection, unicode);
  if (!builder) {
    return nullptr;
  }

  // Break opportunities the Skia/libgrapheme backend does not report on its own, as zero-width
  // spaces: between any two characters for CSS `word-break: break-all`, and between CJK
  // characters by default (not before closing punctuation, not after opening brackets). They are
  // inserted before the runs are resolved so each gets its own (fallback) run - inside a run of a
  // font without the glyph the break opportunity is not honoured.
  const TextStyle* source = &text;
  TextStyle spaced_text;
  if (text.wrap && !text.verbatim) {
    const std::string_view all{text.text};
    std::string out;
    bool changed = false;
    char32_t previous = 0;
    for (std::size_t i = 0; i < all.size();) {
      std::size_t len = 1;
      char32_t cp = static_cast<unsigned char>(all[i]);
      if (cp >= 0xF0U) { len = 4; cp &= 0x07U; } else if (cp >= 0xE0U) { len = 3; cp &= 0x0FU; } else if (cp >= 0xC0U) { len = 2; cp &= 0x1FU; }
      if (i + len > all.size()) { len = 1; cp = static_cast<unsigned char>(all[i]); }
      else { for (std::size_t k = 1; k < len; ++k) { cp = (cp << 6U) | (static_cast<unsigned char>(all[i + k]) & 0x3FU); } }
      if (previous != 0 && cp >= 0x20U && previous != U' ' && cp != U' ' && cp != 0x200BU &&
          previous != 0x200BU && break_between(previous, cp, text.break_all)) {
        out += "\xE2\x80\x8B";
        changed = true;
      }
      out.append(all.substr(i, len));
      previous = cp;
      i += len;
    }
    if (changed) {
      spaced_text = text;
      spaced_text.text = std::move(out);
      source = &spaced_text;
    }
  }
  for (const ParagraphRun& run : paragraph_runs(fonts, *source)) {
    skia::textlayout::TextStyle run_style = base_style;
    run_style.setFontFamilies({SkString(run.family)});
    builder->pushStyle(run_style);
    if (run.invalid) {
      // dg::sanitize_utf8() (include/drawgui/base/utf8.h) is what does the
      // substitution now - one U+FFFD (the well-formed 3-byte UTF-8
      // encoding \xEF\xBF\xBD) per invalid byte, never the raw bytes
      // themselves, see ParagraphRun::invalid's comment for why the raw
      // bytes are not safe to hand SkParagraph. 7-2b promoted this from an
      // inline loop here into that shared function so its OWN new boundary
      // (WidgetSet::text_field_insert()) calls the identical policy rather than a second one -
      // this is an internal substitution to keep a third-party shaping
      // library from hanging on ill-formed input, not the ABI-level
      // "silently rewritten to U+FFFD" design.md section 5.13.3 forbids:
      // nothing here reports back to a caller, because nothing in this
      // measurement/paint path has an error channel to report through - the
      // plain SkFont path already draws a comparable stand-in (the primary's
      // .notdef box) for the identical input.
      const std::string replacement =
          sanitize_utf8(std::string_view{source->text}.substr(run.begin, run.end - run.begin));
      builder->addText(replacement.data(), replacement.size());
    } else {
      builder->addText(source->text.data() + run.begin, run.end - run.begin);
    }
    builder->pop();
  }

  std::unique_ptr<skia::textlayout::Paragraph> paragraph = builder->Build();
  if (!paragraph) {
    return nullptr;
  }
  paragraph->layout(width);
  return paragraph;
}

}  // namespace dg::detail
