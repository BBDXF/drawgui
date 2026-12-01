// Font weight / family selection and system fallback.
//
// Family selection is pinned against the generated DgTest fonts (exact
// outlines, host-independent). Weight needs a family that really has a bold
// face, which the generated fonts do not, so those cases scan the machine's own
// font directory and skip - loudly, with a MESSAGE - when it has none. System
// (CJK) fallback likewise needs a CJK font on the machine; CI's Linux job
// installs fonts-noto-cjk.

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <doctest/doctest.h>

#include "drawgui/base/pixel_geometry.h"
#include "drawgui/graphics/raster_surface.h"
#include "drawgui/render/font_catalog.h"
#include "drawgui/render/paragraph.h"
#include "drawgui/render/render_tree.h"

namespace {

using dg::FontCatalog;
using dg::FontId;

constexpr int kWidth = 320;
constexpr int kHeight = 96;

dg::TextStyle style_for(const std::string& content, FontId font, bool wrap = false) {
  dg::TextStyle text;
  text.text = content;
  text.font = font;
  text.size = 32.0F;
  text.color = dg::Color::from_argb(0xFFFFFFFF);
  text.align = dg::TextAlign::kLeft;
  text.wrap = wrap;
  return text;
}

std::vector<std::uint32_t> render(const FontCatalog& catalog, const dg::TextStyle& text) {
  dg::TreeSpec spec;
  spec.viewport = dg::PixelSize{kWidth, kHeight};
  spec.background.fill = dg::Color::from_argb(0xFF000000);
  spec.fonts = catalog;

  dg::RenderTree tree{spec};
  dg::NodeStyle style;
  style.text = text;
  tree.add_child(dg::RenderTree::root(), dg::PixelRect{0, 0, kWidth, kHeight}, style);

  std::optional<dg::RasterSurface> surface = dg::RasterSurface::create(kWidth, kHeight);
  std::vector<std::uint32_t> pixels;
  if (!surface.has_value()) {
    return pixels;
  }
  tree.repaint_full(*surface);
  const dg::PixelView view = surface->peek_pixels();
  pixels.resize(static_cast<std::size_t>(kWidth) * kHeight);
  for (int y = 0; y < kHeight; ++y) {
    const std::uint8_t* row = view.pixels + (static_cast<std::size_t>(y) * view.row_bytes);
    std::memcpy(&pixels[static_cast<std::size_t>(y) * kWidth], row,
                static_cast<std::size_t>(kWidth) * 4);
  }
  return pixels;
}

// Sum of channel-ish intensity of non-background pixels: bold ink is heavier.
std::uint64_t ink(const std::vector<std::uint32_t>& pixels) {
  if (pixels.empty()) {
    return 0;
  }
  const std::uint32_t background = pixels[0];
  std::uint64_t total = 0;
  for (std::uint32_t value : pixels) {
    if (value != background) {
      total += (value & 0xFFU) + 1U;
    }
  }
  return total;
}

std::string system_font_dir() {
  for (const char* dir : {"/usr/share/fonts", "/usr/local/share/fonts", "C:\\Windows\\Fonts"}) {
    std::error_code ec;
    if (std::filesystem::is_directory(dir, ec)) {
      return dir;
    }
  }
  return {};
}

bool machine_has_cjk_font() {
  const std::string dir = system_font_dir();
  if (dir.empty()) {
    return false;
  }
  std::error_code ec;
  for (std::filesystem::recursive_directory_iterator it{dir, ec}, end; !ec && it != end;
       it.increment(ec)) {
    std::string name = it->path().filename().string();
    std::transform(name.begin(), name.end(), name.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    if (name.find("cjk") != std::string::npos || name.find("msyh") != std::string::npos ||
        name.find("simsun") != std::string::npos || name.find("wqy") != std::string::npos ||
        name.find("notosanssc") != std::string::npos) {
      return true;
    }
  }
  return false;
}

}  // namespace

TEST_CASE("TextStyle::family picks a registered or scanned family by name") {
  dg::Expected<FontCatalog, dg::FontError> scanned = FontCatalog::scan(DG_TEST_FONT_DIR);
  REQUIRE(scanned.has_value());
  FontCatalog catalog = std::move(scanned).value();
  catalog.set_system_fallback(false);
  const dg::Expected<FontId, dg::FontError> latin = catalog.add("DgTest Latin", false);
  REQUIRE(latin.has_value());

  // U+4E2D: DgTest Han Hans draws a low bar, DgTest Han Ja a high bar, the
  // Latin face has no such glyph (draws nothing here with no chain match).
  const std::string han = "\xE4\xB8\xAD";
  catalog.set_fallback_rules({});  // no chain: only the named family can draw it

  dg::TextStyle plain = style_for(han, latin.value());
  dg::TextStyle hans = plain;
  hans.family = "DgTest Han Hans";
  dg::TextStyle ja = plain;
  ja.family = "dgtest han ja";  // case-insensitive
  dg::TextStyle listed = plain;
  listed.family = "No Such Family, DgTest Han Ja";
  dg::TextStyle unknown = plain;
  unknown.family = "No Such Family";

  const auto a = render(catalog, hans);
  const auto b = render(catalog, ja);
  CHECK(a != b);                       // two families, two outlines
  CHECK(render(catalog, listed) == b);  // list falls through to the 2nd name
  CHECK(render(catalog, unknown) == render(catalog, plain));  // keeps the default

  // Wrapped (SkParagraph) path honours the family too.
  dg::TextStyle hans_wrap = hans;
  hans_wrap.wrap = true;
  dg::TextStyle ja_wrap = ja;
  ja_wrap.wrap = true;
  CHECK(render(catalog, hans_wrap) != render(catalog, ja_wrap));

  CHECK(catalog.lookup_family("DgTest Han Hans").is_valid());
  CHECK_FALSE(catalog.lookup_family("No Such Family").is_valid());
  CHECK(catalog.lookup_family("DgTest Han Hans") == catalog.lookup_family("DgTest Han Hans"));
}

TEST_CASE("several families can be registered in one catalog") {
  dg::Expected<FontCatalog, dg::FontError> scanned = FontCatalog::scan(DG_TEST_FONT_DIR);
  REQUIRE(scanned.has_value());
  FontCatalog catalog = std::move(scanned).value();
  const auto one = catalog.add("DgTest Latin", false);
  const auto two = catalog.add("DgTest Han Ja", false);
  REQUIRE(one.has_value());
  REQUIRE(two.has_value());
  CHECK(one.value() != two.value());
  CHECK(catalog.family_name(two.value()) == "DgTest Han Ja");
}

TEST_CASE("bold measures and renders differently from normal") {
  const std::string dir = system_font_dir();
  if (dir.empty()) {
    MESSAGE("skipped: no system font directory");
    return;
  }
  dg::Expected<FontCatalog, dg::FontError> scanned = FontCatalog::scan(dir);
  if (!scanned) {
    MESSAGE("skipped: " << scanned.error().message);
    return;
  }
  FontCatalog catalog = std::move(scanned).value();

  // Any family with a real bold face; the first candidate that renders
  // differently at 700 proves the wiring (a family without one would draw
  // identically, which is the documented nearest-face behaviour).
  const std::vector<std::string> candidates = {"DejaVu Sans", "Liberation Sans", "Noto Sans",
                                               "Noto Sans CJK JP", "Arial", "Segoe UI"};
  bool exercised = false;
  for (const std::string& family : candidates) {
    const dg::Expected<FontId, dg::FontError> added = catalog.add(family, false);
    if (!added) {
      continue;
    }
    dg::TextStyle normal = style_for("Hamburgefonstiv", added.value());
    dg::TextStyle bold = normal;
    bold.weight = 700;
    if (render(catalog, normal) == render(catalog, bold)) {
      continue;
    }
    exercised = true;
    CHECK(ink(render(catalog, bold)) > ink(render(catalog, normal)));

    // The same through the property channel's TextStyle field on the wrapped
    // path, and through dg::Paragraph's measurement.
    dg::TextStyle normal_wrap = normal;
    normal_wrap.wrap = true;
    dg::TextStyle bold_wrap = bold;
    bold_wrap.wrap = true;
    CHECK(render(catalog, normal_wrap) != render(catalog, bold_wrap));
    const auto measured_normal = dg::Paragraph::build(catalog, normal_wrap, 10000.0F);
    const auto measured_bold = dg::Paragraph::build(catalog, bold_wrap, 10000.0F);
    REQUIRE(measured_normal.has_value());
    REQUIRE(measured_bold.has_value());
    const int end = static_cast<int>(bold_wrap.text.size());
    CHECK(measured_bold.value().caret_x(end) > measured_normal.value().caret_x(end));
    break;
  }
  if (!exercised) {
    MESSAGE("skipped: no scanned family has a distinct bold face");
  }
}

TEST_CASE("CJK text renders through system font fallback, not tofu") {
  if (!machine_has_cjk_font()) {
    MESSAGE("skipped: no CJK font installed on this machine");
    return;
  }
  dg::Expected<FontCatalog, dg::FontError> scanned = FontCatalog::scan(DG_TEST_FONT_DIR);
  REQUIRE(scanned.has_value());
  FontCatalog catalog = std::move(scanned).value();
  catalog.set_fallback_rules({});
  const auto latin = catalog.add("DgTest Latin", false);
  REQUIRE(latin.has_value());

  // U+6F22 / U+5B57 are in none of the generated fonts.
  const std::string cjk = "\xE6\xBC\xA2\xE5\xAD\x97";
  catalog.set_system_fallback(false);
  const auto tofu = render(catalog, style_for(cjk, latin.value()));
  const auto tofu_wrapped = render(catalog, style_for(cjk, latin.value(), true));

  catalog.set_system_fallback(true);
  const dg::FontResolution resolved = catalog.resolve(latin.value(), "", 0x6F22);
  CHECK_FALSE(resolved.family.empty());
  CHECK(resolved.glyph != 0);
  CHECK_FALSE(resolved.from_primary);

  const auto drawn = render(catalog, style_for(cjk, latin.value()));
  CHECK(ink(drawn) > 0);
  CHECK(drawn != tofu);  // a real glyph, not the .notdef box

  const auto drawn_wrapped = render(catalog, style_for(cjk, latin.value(), true));
  CHECK(ink(drawn_wrapped) > 0);
  CHECK(drawn_wrapped != tofu_wrapped);
}
