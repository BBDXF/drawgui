// Text: measurement, wrapping, ellipsis/clipping rules and font fallback.
// DgTest Latin is monospaced: at size 20 every glyph is 12 px wide.

#include <optional>
#include <string>
#include <vector>

#include <doctest/doctest.h>

#include "drawgui/layout/layout_tree.h"
#include "drawgui/render/font_catalog.h"
#include "drawgui/render/text_measure.h"

namespace {

struct Fx {
  dg::FontCatalog fonts = [] {
    auto c = dg::FontCatalog::scan(DG_TEST_FONT_DIR);
    REQUIRE(c.has_value());
    return std::move(c).value();
  }();
  dg::FontId font;
  dg::TreeSpec spec;
  Fx() {
    auto f = fonts.add("DgTest Latin", false);
    REQUIRE(f.has_value());
    font = f.value();
    spec.viewport = dg::PixelSize{400, 300};
    spec.fonts = fonts;
  }
  void hermetic_fallback() {
    fonts.set_system_fallback(false);
    fonts.set_fallback_rules({
        dg::FontFallbackRule{"zh-Hans", {"DgTest Han Hans"}},
        dg::FontFallbackRule{"ja", {"DgTest Han Ja"}},
        dg::FontFallbackRule{"", {"DgTest Latin", "DgTest Rare"}},
    });
  }
  dg::NodeStyle text(const std::string& s, bool wrap = false) const {
    dg::NodeStyle st;
    st.text.text = s;
    st.text.font = font;
    st.text.size = 20.0F;
    st.text.wrap = wrap;
    st.text.align = dg::TextAlign::kLeft;
    return st;
  }
};

}  // namespace

TEST_CASE("text leaf: auto size is shaped text plus padding") {
  Fx f;
  dg::LayoutTree tree(f.spec);
  dg::BoxStyle box;
  box.padding = dg::EdgeInsets{3, 2, 3, 2};
  const dg::NodeId id = tree.add_child(dg::LayoutTree::root(), box, f.text("Hello"));
  tree.layout();
  const dg::PixelRect r = tree.bounds(id);
  CHECK(r.width == 5 * 12 + 6);
  CHECK(r.height > 20);
  CHECK(r.height < 40);
}

TEST_CASE("text leaf: explicit size wins, then min/max clamp") {
  Fx f;
  dg::LayoutTree tree(f.spec);
  dg::BoxStyle fixed;
  fixed.width = 50;
  fixed.height = 7;
  const dg::NodeId a = tree.add_child(dg::LayoutTree::root(), fixed, f.text("Hello world"));
  dg::BoxStyle capped;
  capped.max_width = 30;
  const dg::NodeId b = tree.add_child(dg::LayoutTree::root(), capped, f.text("Hello world"));
  dg::BoxStyle floor;
  floor.min_width = 200;
  const dg::NodeId c = tree.add_child(dg::LayoutTree::root(), floor, f.text("Hi"));
  tree.layout();
  CHECK(tree.bounds(a).width == 50);
  CHECK(tree.bounds(a).height == 7);
  CHECK(tree.bounds(b).width == 30);
  CHECK(tree.bounds(c).width == 200);
}

TEST_CASE("wrapping text: height follows the final width; auto width is max-content") {
  Fx f;
  dg::LayoutTree tree(f.spec);
  dg::BoxStyle box;
  box.width = 10 * 12;
  const dg::NodeId id =
      tree.add_child(dg::LayoutTree::root(), box, f.text("aaaa bbbb cccc dddd eeee", true));
  tree.layout();
  const int wide = tree.bounds(id).height;
  box.width = 5 * 12;
  tree.set_box(id, box);
  tree.layout();
  CHECK(tree.bounds(id).height > wide);

  dg::BoxStyle autow;
  const dg::NodeId b =
      tree.add_child(dg::LayoutTree::root(), autow, f.text("aaaa bbbb cccc dddd eeee", true));
  tree.layout();
  CHECK(tree.bounds(b).width == 24 * 12);
  autow.max_width = 120;
  tree.set_box(b, autow);
  tree.layout();
  CHECK(tree.bounds(b).width == 120);
  CHECK(tree.bounds(b).height == wide);
}

TEST_CASE("measure: min-content is the longest word, max-content the whole line") {
  Fx f;
  const dg::TextStyle t = f.text("ab cdefg h", true).text;
  const dg::TextExtent e = dg::measure_text(f.fonts, t, dg::kUnbounded);
  CHECK(e.max_width == 10 * 12);
  CHECK(e.min_width == 5 * 12);
  const dg::TextExtent narrow = dg::measure_text(f.fonts, t, 6 * 12);
  CHECK(narrow.width == 6 * 12);
  CHECK(narrow.height > e.height);
}

TEST_CASE("break-all splits inside a word; CJK breaks between characters") {
  Fx f;
  dg::TextStyle t = f.text("abcdefghijklmnop", true).text;
  CHECK(dg::measure_text(f.fonts, t, 60).height < 30);
  t.break_all = true;
  const dg::TextExtent broken = dg::measure_text(f.fonts, t, 60);
  CHECK(broken.min_width <= 12);
  CHECK(broken.height >= 4 * 20);

  auto han = f.fonts.add("DgTest Han Hans", false);
  REQUIRE(han.has_value());
  dg::TextStyle cjk = f.text("", true).text;
  cjk.font = han.value();
  cjk.text = "\xE4\xB8\x80\xE4\xB8\x80\xE4\xB8\x80\xE4\xB8\x80\xE4\xB8\x80\xE4\xB8\x80";
  const dg::TextExtent one = dg::measure_text(f.fonts, cjk, 1000);
  const dg::TextExtent narrow = dg::measure_text(f.fonts, cjk, one.max_width / 3);
  CHECK(narrow.height > one.height);
}

TEST_CASE("text measure cache: same text hits, a text or size change relayouts") {
  Fx f;
  dg::LayoutTree tree(f.spec);
  dg::BoxStyle box;
  const dg::NodeId a = tree.add_child(dg::LayoutTree::root(), box, f.text("abc"));
  const dg::NodeId b = tree.add_child(dg::LayoutTree::root(), box, f.text("abc"));
  tree.layout();
  CHECK(tree.bounds(a).width == 36);
  CHECK(tree.text_measure_misses() == 1);
  dg::NodeStyle st = tree.render().style(a);
  st.text.text = "abcdef";
  tree.render().set_style(a, st);
  tree.layout();
  CHECK(tree.bounds(a).width == 72);
  CHECK(tree.bounds(b).width == 36);
  st.text.size = 10.0F;
  tree.render().set_style(a, st);
  tree.layout();
  CHECK(tree.bounds(a).width == 36);
}

TEST_CASE("out-of-flow auto-width box shrinks to its widest row, clamped by min/max") {
  Fx f;
  dg::LayoutTree tree(f.spec);
  dg::BoxStyle pop;
  pop.kind = dg::LayoutKind::kColumn;
  pop.out_of_flow = true;
  const dg::NodeId p = tree.add_child(dg::LayoutTree::root(), pop, dg::NodeStyle{});
  dg::BoxStyle row;
  row.kind = dg::LayoutKind::kRow;
  const dg::NodeId r1 = tree.add_child(p, row, dg::NodeStyle{});
  const dg::NodeId r2 = tree.add_child(p, row, dg::NodeStyle{});
  dg::BoxStyle label;
  label.grow = 1;
  tree.add_child(r1, label, f.text("short"));
  tree.add_child(r2, label, f.text("a much longer row"));
  tree.layout();
  CHECK(tree.bounds(p).width == 17 * 12);
  CHECK(tree.bounds(r1).width == 17 * 12);
  pop.max_width = 100;
  tree.set_box(p, pop);
  tree.layout();
  CHECK(tree.bounds(p).width == 100);
}

TEST_CASE("ellipsis flag is carried on single-line text without changing its measure") {
  Fx f;
  dg::TextStyle t = f.text("a long single line of text").text;
  const dg::TextExtent plain = dg::measure_text(f.fonts, t, dg::kUnbounded);
  t.ellipsis = true;
  const dg::TextExtent ell = dg::measure_text(f.fonts, t, dg::kUnbounded);
  CHECK(ell.max_width == plain.max_width);
  CHECK(ell.height == plain.height);
}

TEST_CASE("font fallback: named family answers what it covers, chain answers the rest") {
  Fx f;
  f.hermetic_fallback();
  CHECK(f.fonts.resolve(f.font, "", U'A').family == "DgTest Latin");
  CHECK(f.fonts.resolve(f.font, "", U'A').from_primary);
  const dg::FontResolution rare = f.fonts.resolve(f.font, "", 0x16A0);
  CHECK(rare.family == "DgTest Rare");
  CHECK_FALSE(rare.from_primary);
  const dg::FontResolution emoji = f.fonts.resolve(f.font, "", 0x1F600);
  CHECK(emoji.family == "DgTest Colour");
  CHECK(emoji.colour_glyphs);
}

TEST_CASE("font fallback: language tag selects the Han face; uncovered is reported") {
  Fx f;
  f.hermetic_fallback();
  CHECK(f.fonts.resolve(f.font, "ja", 0x4E2D).family == "DgTest Han Ja");
  CHECK(f.fonts.resolve(f.font, "zh-Hans", 0x4E2D).family == "DgTest Han Hans");
  const dg::FontResolution missing = f.fonts.resolve(f.font, "", 0x0500);
  CHECK(missing.family.empty());
  CHECK(missing.glyph == 0);
  const auto bad = f.fonts.resolve_text(f.font, "", std::string("A\xFF" "B"));
  REQUIRE(bad.size() == 3);
  CHECK(bad[1].glyph == 0);
  CHECK(bad[2].glyph != 0);
}

TEST_CASE("naming a family the machine lacks fails; the chain never answers for names") {
  Fx f;
  const auto missing = f.fonts.add("Inter", false);
  CHECK_FALSE(missing.has_value());
}
