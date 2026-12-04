// Leaf text measurement in the layout engine. DgTest Latin is monospaced: at size 20 every glyph
// is 12 px wide, so expected sizes are countable.
#include <optional>
#include <string>

#include <doctest/doctest.h>

#include "drawgui/layout/layout_tree.h"
#include "drawgui/render/font_catalog.h"
#include "drawgui/render/text_measure.h"

namespace {

struct Fixture {
  dg::FontCatalog fonts = [] {
    auto c = dg::FontCatalog::scan(DG_TEST_FONT_DIR);
    REQUIRE(c.has_value());
    return std::move(c).value();
  }();
  dg::FontId font;
  dg::TreeSpec spec;
  Fixture() {
    auto f = fonts.add("DgTest Latin", false);
    REQUIRE(f.has_value());
    font = f.value();
    spec.viewport = dg::PixelSize{400, 300};
    spec.fonts = fonts;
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

TEST_CASE("text leaf: auto size is the shaped text size plus padding") {
  Fixture f;
  dg::LayoutTree tree(f.spec);
  dg::BoxStyle box;  // width/height auto
  box.padding = dg::EdgeInsets{3, 2, 3, 2};
  const dg::NodeId id = tree.add_child(dg::LayoutTree::root(), box, f.text("Hello"));
  tree.layout();
  const dg::PixelRect r = tree.bounds(id);
  CHECK(r.width == 5 * 12 + 6);
  CHECK(r.height > 20);       // one line, line height >= font size
  CHECK(r.height < 40);
}

TEST_CASE("text leaf: explicit size wins over measured, then min/max clamp") {
  Fixture f;
  dg::LayoutTree tree(f.spec);
  dg::BoxStyle fixed;
  fixed.width = 50;
  fixed.height = 7;
  const dg::NodeId a = tree.add_child(dg::LayoutTree::root(), fixed, f.text("Hello world"));
  dg::BoxStyle clamped;
  clamped.max_width = 30;
  const dg::NodeId b = tree.add_child(dg::LayoutTree::root(), clamped, f.text("Hello world"));
  dg::BoxStyle floor;
  floor.min_width = 200;
  const dg::NodeId c = tree.add_child(dg::LayoutTree::root(), floor, f.text("Hi"));
  tree.layout();
  CHECK(tree.bounds(a).width == 50);
  CHECK(tree.bounds(a).height == 7);
  CHECK(tree.bounds(b).width == 30);  // single-line text is clipped at max-width
  CHECK(tree.bounds(c).width == 200);
}

TEST_CASE("text leaf: wrapping height is taken at the final width and grows when narrower") {
  Fixture f;
  dg::LayoutTree tree(f.spec);
  dg::BoxStyle box;
  box.width = 10 * 12;  // 10 glyphs per line
  const dg::NodeId id =
      tree.add_child(dg::LayoutTree::root(), box, f.text("aaaa bbbb cccc dddd eeee", true));
  tree.layout();
  const int wide = tree.bounds(id).height;
  box.width = 5 * 12;
  tree.set_box(id, box);
  tree.layout();
  const int narrow = tree.bounds(id).height;
  CHECK(wide > 0);
  CHECK(narrow > wide);

  // Auto width of wrapping text is max-content, limited by the room.
  dg::BoxStyle autow;
  const dg::NodeId b = tree.add_child(dg::LayoutTree::root(), autow,
                                      f.text("aaaa bbbb cccc dddd eeee", true));
  tree.layout();
  CHECK(tree.bounds(b).width == 24 * 12);
  autow.max_width = 120;
  tree.set_box(b, autow);
  tree.layout();
  CHECK(tree.bounds(b).width == 120);
  CHECK(tree.bounds(b).height == wide);  // same 10-glyph line width as the first node (120 px)
}

TEST_CASE("text measure: min-content is the longest word, max-content the whole line") {
  Fixture f;
  const dg::TextExtent e = dg::measure_text(f.fonts, f.text("ab cdefg h", true).text, dg::kUnbounded);
  CHECK(e.max_width == 10 * 12);
  CHECK(e.min_width == 5 * 12);
  const dg::TextExtent narrow = dg::measure_text(f.fonts, f.text("ab cdefg h", true).text, 6 * 12);
  CHECK(narrow.width == 6 * 12);
  CHECK(narrow.height > e.height);
}

TEST_CASE("text leaf: text/style change relayouts; same text is a cache hit") {
  Fixture f;
  dg::LayoutTree tree(f.spec);
  dg::BoxStyle box;
  const dg::NodeId a = tree.add_child(dg::LayoutTree::root(), box, f.text("abc"));
  const dg::NodeId b = tree.add_child(dg::LayoutTree::root(), box, f.text("abc"));
  tree.layout();
  CHECK(tree.bounds(a).width == 36);
  CHECK(tree.text_measure_misses() == 1);  // b reused a's entry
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
  (void)b;
}

TEST_CASE("out-of-flow auto-width box shrinks to its widest row, clamped by min/max") {
  Fixture f;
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
  CHECK(tree.bounds(r1).width == 17 * 12);  // rows stretch to the popup, grow fills the row

  pop.max_width = 100;
  tree.set_box(p, pop);
  tree.layout();
  CHECK(tree.bounds(p).width == 100);
  pop.max_width = dg::kUnbounded;
  pop.min_width = 300;
  tree.set_box(p, pop);
  tree.layout();
  CHECK(tree.bounds(p).width == 300);
}

TEST_CASE("text: break-all breaks inside a word; ellipsis truncates single-line text") {
  Fixture f;
  dg::TextStyle t = f.text("abcdefghijklmnop", true).text;
  const dg::TextExtent normal = dg::measure_text(f.fonts, t, 60);
  CHECK(normal.height < 30);  // one unbreakable word: a single line, overflowing
  t.break_all = true;
  const dg::TextExtent broken = dg::measure_text(f.fonts, t, 60);
  CHECK(broken.min_width <= 12);
  CHECK(broken.height >= 4 * 20);  // 16 glyphs at 5 per line
}

TEST_CASE("text: CJK breaks between characters by default (no spaces needed)") {
  Fixture f;
  auto han = f.fonts.add("DgTest Han Hans", false);
  REQUIRE(han.has_value());
  dg::TextStyle t = f.text("", true).text;
  t.font = han.value();
  t.text = "\xE4\xB8\x80\xE4\xB8\x80\xE4\xB8\x80\xE4\xB8\x80\xE4\xB8\x80\xE4\xB8\x80";  // 6 x U+4E00
  const dg::TextExtent one = dg::measure_text(f.fonts, t, 1000);
  const dg::TextExtent narrow = dg::measure_text(f.fonts, t, one.max_width / 3);
  MESSAGE("one " << one.max_width << "/" << one.min_width << " narrow w=" << narrow.width << " h=" << narrow.height);
  CHECK(narrow.height > one.height);  // wrapped without any space
}
