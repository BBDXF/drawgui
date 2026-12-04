// Full-layout cost of a ~5k-node tree (rows of leaves, a third carrying text with explicit size).
// On demand: `make drawgui_layout_bench`. Prints ms per layout_full().
#include <chrono>
#include <cstdio>

#include "drawgui/layout/layout_tree.h"

int main() {
  dg::TreeSpec spec;
  spec.viewport = dg::PixelSize{1200, 900};
  dg::LayoutTree tree(spec);
  dg::BoxStyle col;
  col.kind = dg::LayoutKind::kColumn;
  const dg::NodeId top = tree.add_child(dg::LayoutTree::root(), col, dg::NodeStyle{});
  for (int r = 0; r < 100; ++r) {
    dg::BoxStyle row;
    row.kind = dg::LayoutKind::kRow;
    row.height = 20;
    const dg::NodeId rid = tree.add_child(top, row, dg::NodeStyle{});
    for (int c = 0; c < 49; ++c) {
      dg::BoxStyle leaf;
      leaf.width = 20;
      leaf.height = 18;
      dg::NodeStyle st;
      if (c % 3 == 0) st.text.text = "label";
      tree.add_child(rid, leaf, st);
    }
  }
  tree.layout_full();
  constexpr int kReps = 200;
  const auto t0 = std::chrono::steady_clock::now();
  for (int i = 0; i < kReps; ++i) tree.layout_full();
  const auto t1 = std::chrono::steady_clock::now();
  std::printf("nodes=%zu layout_full: %.4f ms\n", tree.node_count(),
              std::chrono::duration<double, std::milli>(t1 - t0).count() / kReps);
  return 0;
}
