#include "font_check.h"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <optional>
#include <ostream>
#include <string>
#include <vector>

#include "drawgui/base/pixel_geometry.h"
#include "drawgui/base/utf8.h"
#include "drawgui/graphics/raster_surface.h"
#include "drawgui/render/font_catalog.h"
#include "drawgui/render/render_tree.h"

#include "font_scene.h"

namespace font_check {
namespace {

// U+FDD0, a Unicode noncharacter. The scene carries it on purpose; every other
// codepoint in the scene must resolve. Must agree with font_scene.cpp. Chosen
// over U+10330 GOTHIC (Yu Gothic on Windows covers it) and U+13000 EGYPTIAN
// HIEROGLYPH (Segoe UI Historic on Windows covers it): a noncharacter is
// reserved by the standard and never appears in any font's cmap, so it is
// deliberately missing on every platform.
constexpr char32_t kDeliberatelyUncovered = 0xFDD0;

bool contains_uncovered(const std::string& text) {
  for (std::size_t offset = 0; offset < text.size();) {
    const dg::Utf8Step step = dg::utf8_decode(text, offset);
    offset += step.length;
    if (step.valid && step.codepoint == kDeliberatelyUncovered) {
      return true;
    }
  }
  return false;
}

std::uint32_t pixel_at(const dg::PixelView& view, int x, int y) {
  std::uint32_t value = 0;
  std::memcpy(&value,
              view.pixels + (static_cast<std::size_t>(y) * view.row_bytes) +
                  (static_cast<std::size_t>(x) * 4),
              4);
  return value;
}

// Compares the two panels cell by cell relative to their own origins. They are
// the same size by construction, so this is a like-for-like comparison rather
// than a hash of two different regions.
std::size_t compare_panels(const dg::PixelView& view, const dg::PixelRect& left,
                           const dg::PixelRect& right) {
  std::size_t differences = 0;
  const int height = left.height < right.height ? left.height : right.height;
  const int width = left.width < right.width ? left.width : right.width;
  for (int y = 0; y < height; ++y) {
    for (int x = 0; x < width; ++x) {
      if (pixel_at(view, left.x + x, left.y + y) != pixel_at(view, right.x + x, right.y + y)) {
        ++differences;
      }
    }
  }
  return differences;
}

// Codepoints of a UTF-8 string (invalid bytes are skipped).
std::vector<char32_t> decode_utf8(const std::string& text) {
  std::vector<char32_t> out;
  for (std::size_t i = 0; i < text.size();) {
    const auto b = static_cast<unsigned char>(text[i]);
    const std::size_t len = b < 0x80 ? 1 : b >= 0xF0 ? 4 : b >= 0xE0 ? 3 : b >= 0xC0 ? 2 : 1;
    char32_t cp = len == 1 ? b : static_cast<char32_t>(b & (0xFFU >> (len + 1)));
    for (std::size_t k = 1; k < len && i + k < text.size(); ++k) {
      cp = (cp << 6) | (static_cast<unsigned char>(text[i + k]) & 0x3FU);
    }
    out.push_back(cp);
    i += len;
  }
  return out;
}

// Scripts every machine this runs on is expected to cover: Latin, punctuation
// and symbols, CJK. Any other script (Hebrew, Arabic, Georgian, ...) depends on
// which fonts the OS happens to have installed - the default font now comes
// from the OS rather than a bundled family - so a gap there is reported, not
// failed.
bool is_core_script(char32_t cp) {
  return cp < 0x250 || (cp >= 0x1E00 && cp <= 0x1EFF) || (cp >= 0x2000 && cp <= 0x2BFF) ||
         (cp >= 0x2E80 && cp <= 0x9FFF) || (cp >= 0xAC00 && cp <= 0xD7AF) ||
         (cp >= 0xFF00 && cp <= 0xFFEF);
}

}  // namespace

Result verify(font_scene::Scene& scene) {
  Result result;
  result.han_families_distinct = scene.hans_family != scene.ja_family;

  for (std::uint32_t index = 0; index < scene.tree.node_count(); ++index) {
    const dg::NodeId id{index};
    const dg::TextStyle& text = scene.tree.style(id).text;
    if (text.text.empty()) {
      continue;
    }
    const std::vector<dg::FontResolution> resolved =
        scene.catalog.resolve_text(text.font, text.language, text.text);
    result.codepoints += resolved.size();

    const std::vector<char32_t> codepoints = decode_utf8(text.text);
    std::size_t missing = 0;
    std::size_t missing_core = 0;
    for (std::size_t k = 0; k < resolved.size(); ++k) {
      if (resolved[k].glyph != 0) {
        continue;
      }
      ++missing;
      if (k >= codepoints.size() || is_core_script(codepoints[k])) {
        ++missing_core;
      }
    }
    if (missing == 0) {
      continue;
    }
    result.missing += missing;
    if (contains_uncovered(text.text)) {
      result.deliberate_missing += missing;
    } else if (missing_core > 0) {
      result.nodes_with_missing.push_back(text.text);
    } else {
      result.environment_gaps.push_back(text.text);
    }
  }

  std::optional<dg::RasterSurface> surface =
      dg::RasterSurface::create(scene.tree.viewport().width, scene.tree.viewport().height);
  if (!surface.has_value()) {
    return result;
  }
  scene.tree.repaint_full(*surface);
  const dg::PixelView view = surface->peek_pixels();
  result.han_panel_differences =
      compare_panels(view, scene.tree.absolute_bounds(scene.hans_panel),
                     scene.tree.absolute_bounds(scene.ja_panel));

  // Passing means three things, and the third is the one that was learned the
  // hard way. The row that exists to show a missing glyph MUST actually be
  // missing: the first codepoint chosen for it turned out to be covered by
  // WenQuanYi Zen Hei, so the row rendered fine and this check reported a
  // clean pass over a demo that had stopped demonstrating its own point.
  const bool coverage_ok = result.nodes_with_missing.empty();
  const bool demonstration_ok = result.deliberate_missing > 0;
  const bool routing_ok = !result.han_families_distinct || result.han_panel_differences > 0;
  result.passed = coverage_ok && routing_ok && demonstration_ok;
  return result;
}

void print(const font_scene::Scene& scene, const Result& result, std::ostream& out) {
  out << "font fallback check\n";
  out << "  primary family      " << scene.catalog.size() << " catalog entries\n";
  out << "  codepoints in scene " << result.codepoints << "\n";
  out << "  without a glyph     " << result.missing << ", of which deliberate "
      << result.deliberate_missing << "\n";
  if (result.deliberate_missing == 0) {
    out << "  ERROR: the row that exists to show a missing glyph has none - some font "
           "here covers it, so the demonstration is vacuous\n";
  }
  out << "  zh-Hans face        " << scene.hans_family << "\n";
  out << "  ja face             " << scene.ja_family << "\n";
  out << "  Han panels differ   " << result.han_panel_differences << " pixels\n";
  for (const std::string& node : result.nodes_with_missing) {
    out << "  UNEXPECTED missing glyph in: " << node << "\n";
  }
  for (const std::string& node : result.environment_gaps) {
    out << "  note: no installed font covers (not a failure): " << node << "\n";
  }
  if (!result.han_families_distinct) {
    out << "  note: only one Han-capable family here, so the two panels are the same\n";
  }
  out << (result.passed ? "PASS\n" : "FAIL\n");
}

}  // namespace font_check
