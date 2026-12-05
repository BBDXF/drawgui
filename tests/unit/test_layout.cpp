// Layout contract (doc/design/components.md): box model, flex arrangements,
// sizing clamps, wrapping runs, out-of-flow boxes and hit testing, pinned to
// concrete numbers. Text-dependent sizing lives in test_text.cpp.

#include <vector>

#include <doctest/doctest.h>

#include "drawgui/base/pixel_geometry.h"
#include "drawgui/layout/box.h"
#include "drawgui/layout/layout_tree.h"
#include "drawgui/render/render_tree.h"

namespace {

using dg::AlignContent;
using dg::BoxStyle;
using dg::CrossAlign;
using dg::EdgeInsets;
using dg::LayoutKind;
using dg::LayoutTree;
using dg::MainAlign;
using dg::NodeId;
using dg::NodeStyle;
using dg::PixelPoint;
using dg::PixelRect;

dg::TreeSpec spec_of(int w, int h) {
  dg::TreeSpec s;
  s.viewport = dg::PixelSize{w, h};
  return s;
}

BoxStyle sized(int w, int h) {
  BoxStyle b;
  b.width = w;
  b.height = h;
  return b;
}

BoxStyle stack(LayoutKind k, int w, int h) {
  BoxStyle b = sized(w, h);
  b.kind = k;
  return b;
}

struct Fx {
  LayoutTree tree{spec_of(400, 300)};
  Fx() {
    BoxStyle root;
    root.kind = LayoutKind::kColumn;
    tree.set_box(LayoutTree::root(), root);
  }
  NodeId add(NodeId parent, const BoxStyle& b) { return tree.add_child(parent, b, NodeStyle{}); }
  PixelRect at(NodeId n) { return tree.bounds(n); }
};

}  // namespace

TEST_CASE("constraints: clamp, loosen, deflate; unbounded stays unbounded") {
  const dg::BoxConstraints c{40, 120, 10, 60};
  CHECK(c.constrain_width(200) == 120);
  CHECK(c.constrain_width(5) == 40);
  CHECK(c.loosened() == dg::BoxConstraints{0, 120, 0, 60});
  CHECK(c.deflate(EdgeInsets::all(8)) == dg::BoxConstraints{24, 104, 0, 44});
  CHECK(dg::shrink_bound(100, 30) == 70);
  CHECK(dg::shrink_bound(20, 30) == 0);
  CHECK_FALSE(dg::is_bounded(dg::shrink_bound(dg::kUnbounded, 1)));
}

TEST_CASE("width is border-box: border and padding inside, margin outside") {
  Fx f;
  BoxStyle b = stack(LayoutKind::kColumn, 200, 100);
  b.cross_align = CrossAlign::kStretch;
  b.border = EdgeInsets::all(2);
  b.padding = EdgeInsets::all(10);
  b.margin = EdgeInsets{20, 5, 0, 0};
  const NodeId outer = f.add(LayoutTree::root(), b);
  BoxStyle fill;
  fill.kind = LayoutKind::kColumn;
  fill.cross_align = CrossAlign::kStretch;
  fill.grow = 1;
  const NodeId inner = f.add(outer, fill);
  f.tree.layout_full();
  CHECK(f.at(outer) == PixelRect{20, 5, 200, 100});
  CHECK(f.tree.content_bounds(outer) == PixelRect{32, 17, 176, 76});
  CHECK(f.at(inner) == PixelRect{32, 17, 176, 76});
}

TEST_CASE("row: grow splits leftover by weight without losing a pixel") {
  Fx f;
  const NodeId row = f.add(LayoutTree::root(), stack(LayoutKind::kRow, 100, 20));
  BoxStyle g;
  g.grow = 1;
  const NodeId a = f.add(row, g);
  const NodeId b = f.add(row, g);
  const NodeId c = f.add(row, g);
  f.tree.layout_full();
  CHECK(f.at(a) == PixelRect{0, 0, 33, 0});
  CHECK(f.at(b) == PixelRect{33, 0, 33, 0});
  CHECK(f.at(c) == PixelRect{66, 0, 34, 0});
  g.grow = 3;
  f.tree.set_box(c, g);
  f.tree.layout();
  CHECK(f.at(a).width + f.at(b).width + f.at(c).width == 100);
  CHECK(f.at(c).width > f.at(a).width * 2);
}

TEST_CASE("row: fixed children keep size, grow takes only the remainder") {
  Fx f;
  const NodeId row = f.add(LayoutTree::root(), stack(LayoutKind::kRow, 200, 20));
  const NodeId fixed = f.add(row, sized(50, 10));
  BoxStyle g;
  g.grow = 1;
  const NodeId rest = f.add(row, g);
  f.tree.layout_full();
  CHECK(f.at(fixed).width == 50);
  CHECK(f.at(rest) == PixelRect{50, 0, 150, 0});
}

TEST_CASE("gap and margins stack rather than collapse") {
  Fx f;
  BoxStyle r = stack(LayoutKind::kRow, 300, 30);
  r.gap = 10;
  const NodeId row = f.add(LayoutTree::root(), r);
  BoxStyle a = sized(40, 10);
  a.margin.right = 5;
  BoxStyle b = sized(40, 10);
  b.margin.left = 7;
  f.add(row, a);
  const NodeId nb = f.add(row, b);
  f.tree.layout_full();
  CHECK(f.at(nb).x == 40 + 5 + 10 + 7);
}

TEST_CASE("main-axis alignment: center, end, space-between, space-around, space-evenly") {
  Fx f;
  BoxStyle r = stack(LayoutKind::kRow, 200, 20);
  const NodeId row = f.add(LayoutTree::root(), r);
  const NodeId a = f.add(row, sized(20, 10));
  const NodeId b = f.add(row, sized(20, 10));
  auto run = [&](MainAlign m) {
    r.main_align = m;
    f.tree.set_box(row, r);
    f.tree.layout();
  };
  run(MainAlign::kCenter);
  CHECK(f.at(a).x == 80);
  run(MainAlign::kEnd);
  CHECK(f.at(b).right() == 200);
  run(MainAlign::kSpaceBetween);
  CHECK(f.at(a).x == 0);
  CHECK(f.at(b).right() == 200);
  run(MainAlign::kSpaceAround);
  CHECK(f.at(a).x == 40);
  run(MainAlign::kSpaceEvenly);
  CHECK(f.at(a).x == 53);
}

TEST_CASE("cross alignment: start, center, end, stretch, align_self") {
  Fx f;
  BoxStyle r = stack(LayoutKind::kRow, 200, 100);
  const NodeId row = f.add(LayoutTree::root(), r);
  BoxStyle cs = sized(20, 30);
  const NodeId c = f.add(row, cs);
  auto run = [&](CrossAlign a) {
    r.cross_align = a;
    f.tree.set_box(row, r);
    f.tree.layout();
  };
  run(CrossAlign::kCenter);
  CHECK(f.at(c) == PixelRect{0, 35, 20, 30});
  run(CrossAlign::kEnd);
  CHECK(f.at(c).y == 70);
  cs = BoxStyle{};
  cs.width = 20;
  f.tree.set_box(c, cs);
  run(CrossAlign::kStretch);
  CHECK(f.at(c).height == 100);
  cs.align_self = CrossAlign::kStart;
  cs.height = 30;
  f.tree.set_box(c, cs);
  f.tree.layout();
  CHECK(f.at(c) == PixelRect{0, 0, 20, 30});
}

TEST_CASE("min/max clamp explicit sizes, and auto containers hug their children") {
  Fx f;
  BoxStyle b = sized(500, 50);
  b.max_width = 120;
  const NodeId capped = f.add(LayoutTree::root(), b);
  BoxStyle s = sized(10, 10);
  s.min_width = 40;
  const NodeId floor = f.add(LayoutTree::root(), s);
  BoxStyle hug;
  hug.kind = LayoutKind::kRow;
  hug.padding = EdgeInsets::all(4);
  hug.gap = 6;
  const NodeId host = f.add(LayoutTree::root(), hug);
  f.add(host, sized(30, 10));
  f.add(host, sized(30, 20));
  f.tree.layout_full();
  CHECK(f.at(capped).width == 120);
  CHECK(f.at(floor).width == 40);
  CHECK(f.at(host).width == 30 + 6 + 30 + 8);
  CHECK(f.at(host).height == 20 + 8);
}

TEST_CASE("shrink lets overflowing children give way; without it they overflow") {
  Fx f;
  const NodeId row = f.add(LayoutTree::root(), stack(LayoutKind::kRow, 100, 20));
  BoxStyle a = sized(80, 10);
  const NodeId na = f.add(row, a);
  const NodeId nb = f.add(row, a);
  f.tree.layout_full();
  CHECK(f.at(na).width == 80);
  CHECK(f.at(nb).right() > 100);
  a.shrink = 1;
  f.tree.set_box(na, a);
  f.tree.set_box(nb, a);
  f.tree.layout();
  CHECK(f.at(na).width == 50);
  CHECK(f.at(nb).right() == 100);
}

TEST_CASE("visible=false takes no space, gap included") {
  Fx f;
  BoxStyle c = stack(LayoutKind::kColumn, 100, 200);
  c.gap = 10;
  const NodeId col = f.add(LayoutTree::root(), c);
  f.add(col, sized(10, 20));
  BoxStyle mid = sized(10, 30);
  const NodeId m = f.add(col, mid);
  const NodeId last = f.add(col, sized(10, 20));
  f.tree.layout_full();
  CHECK(f.at(last).y == 20 + 10 + 30 + 10);
  mid.visible = false;
  f.tree.set_box(m, mid);
  f.tree.layout();
  CHECK(f.at(last).y == 20 + 10);
}

TEST_CASE("wrapping row breaks where the main axis runs out; run_gap spaces runs") {
  Fx f;
  BoxStyle w = stack(LayoutKind::kWrapRow, 170, 100);
  w.gap = 5;
  w.run_gap = 6;
  const NodeId wrap = f.add(LayoutTree::root(), w);
  std::vector<NodeId> cells;
  for (int i = 0; i < 6; ++i) cells.push_back(f.add(wrap, sized(50, 20)));
  f.tree.layout_full();
  CHECK(f.at(cells[0]).x == 0);
  CHECK(f.at(cells[2]).x == 110);
  CHECK(f.at(cells[3]).x == 0);
  CHECK(f.at(cells[2]).y == 0);
  CHECK(f.at(cells[3]).y == 26);
}

TEST_CASE("wrapping: align_content places the run stack inside the container") {
  Fx f;
  BoxStyle w = stack(LayoutKind::kWrapRow, 110, 100);
  const NodeId wrap = f.add(LayoutTree::root(), w);
  const NodeId a = f.add(wrap, sized(50, 20));
  f.add(wrap, sized(50, 20));
  const NodeId c = f.add(wrap, sized(50, 20));
  f.tree.layout_full();
  CHECK(f.at(a).y == 0);
  w.align_content = AlignContent::kEnd;
  f.tree.set_box(wrap, w);
  f.tree.layout();
  CHECK(f.at(c).bottom() == 100);
  w.align_content = AlignContent::kCenter;
  f.tree.set_box(wrap, w);
  f.tree.layout();
  CHECK(f.at(a).y == 30);
}

TEST_CASE("out-of-flow boxes do not take space in their parent") {
  Fx f;
  const NodeId col = f.add(LayoutTree::root(), stack(LayoutKind::kColumn, 100, 200));
  const NodeId a = f.add(col, sized(10, 20));
  BoxStyle pop = stack(LayoutKind::kColumn, 50, 50);
  pop.out_of_flow = true;
  f.add(col, pop);
  const NodeId b = f.add(col, sized(10, 20));
  f.tree.layout_full();
  CHECK(f.at(b).y == f.at(a).bottom());
}

TEST_CASE("incremental relayout equals a full layout after an edit") {
  Fx f;
  const NodeId row = f.add(LayoutTree::root(), stack(LayoutKind::kRow, 200, 40));
  BoxStyle g;
  g.grow = 1;
  f.add(row, g);
  const NodeId b = f.add(row, sized(30, 10));
  f.tree.layout_full();
  f.tree.set_box(b, sized(80, 10));
  f.tree.layout();
  std::vector<PixelRect> inc;
  for (std::uint32_t i = 0; i < f.tree.node_count(); ++i) inc.push_back(f.tree.bounds(NodeId{i}));
  f.tree.layout_full();
  for (std::uint32_t i = 0; i < f.tree.node_count(); ++i) CHECK(f.tree.bounds(NodeId{i}) == inc[i]);
}

TEST_CASE("hit test returns the deepest node under the point, none outside the viewport") {
  Fx f;
  const NodeId col = f.add(LayoutTree::root(), stack(LayoutKind::kColumn, 200, 200));
  const NodeId a = f.add(col, sized(100, 50));
  const NodeId b = f.add(col, sized(100, 50));
  f.tree.layout_full();
  CHECK(f.tree.render().hit_test(PixelPoint{10, 10}) == std::optional<NodeId>{a});
  CHECK(f.tree.render().hit_test(PixelPoint{10, 60}) == std::optional<NodeId>{b});
  CHECK(f.tree.render().hit_test(PixelPoint{150, 150}) == std::optional<NodeId>{col});
  CHECK_FALSE(f.tree.render().hit_test(PixelPoint{-1, 10}).has_value());
  CHECK_FALSE(f.tree.render().hit_test(PixelPoint{400, 10}).has_value());
}
