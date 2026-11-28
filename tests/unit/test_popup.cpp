// Unit tests for resolve_popup_placement() - the pure placement math
// PopupHost::show() applies. Pure function, no WindowManager/SDL/surface
// needed (popup_host.h's own comment on resolve_popup_placement() names this
// file by name), so this is the direct oracle: every rectangle below is
// hand-derived, not "call the implementation and compare it to itself".
//
// examples/14_popup/popup_check.cpp exercises the same function through the
// real PopupHost::show() API against a real (dummy-driver) WindowManager;
// this file is the exhaustive matrix that would be unwieldy to drive through
// that heavier path.

#include <cstddef>
#include <cstdlib>
#include <optional>
#include <utility>

#include <doctest/doctest.h>

#include "drawgui/anim/animation_engine.h"
#include "drawgui/base/expected.h"
#include "drawgui/layout/box.h"
#include "drawgui/layout/layout_tree.h"
#include "drawgui/render/node_lifecycle.h"
#include "drawgui/render/render_tree.h"
#include "drawgui/shortcuts/action_scopes.h"
#include "drawgui/theme/theme_bindings.h"
#include "drawgui/widget/focus.h"
#include "drawgui/widget/interaction.h"
#include "drawgui/widget/widget_set.h"
#include "drawgui/window/popup_host.h"
#include "drawgui/window/window_manager.h"

// The headless fixtures set SDL_VIDEODRIVER=dummy so no window really opens.
// The call to set it is spelled differently per platform: POSIX has
// setenv(name, value, overwrite), MSVC has _putenv_s(name, value). The first
// MSVC build (feat/windows-build) hit setenv not existing at all under MSVC.
#ifdef _WIN32
#  define DG_SET_ENV(name, value) ::_putenv_s(name, value)
#else
#  define DG_SET_ENV(name, value) ::setenv(name, value, 1)
#endif

namespace {

using dg::PixelRect;
using dg::PixelSize;
using dg::PopupPlacement;
using dg::resolve_popup_placement;

// --- Vertical axis -----------------------------------------------------

TEST_CASE("vertical: below fits, stays below") {
  // anchor bottom = 40+24 = 64; 64+104 = 168 <= 300: fits.
  const PixelRect result = resolve_popup_placement(
      PixelRect{40, 40, 100, 24}, PixelSize{160, 104}, PopupPlacement::kBelow, PixelSize{400, 300});
  CHECK(result == PixelRect{40, 64, 160, 104});
}

TEST_CASE("vertical: below does not fit, above does, flips to above") {
  // anchor at y=220: below would end at 220+24+104=348 > 300, overruns.
  // above: anchor.top() - content.height = 220-104 = 116 >= 0, fits.
  const PixelRect result =
      resolve_popup_placement(PixelRect{40, 220, 100, 24}, PixelSize{160, 104},
                              PopupPlacement::kBelow, PixelSize{400, 300});
  CHECK(result == PixelRect{40, 116, 160, 104});
}

TEST_CASE("vertical: neither side fits, clamps into the parent") {
  // anchor at y=50, height 24 -> bottom=74. Parent height 150.
  // below: 74+104=178 > 150, overruns.
  // above: 50-104=-54 < 0, overruns.
  // Neither flip condition triggers (each fallback also fails), so
  // use_below keeps the caller's kBelow preference: top = anchor.bottom() =
  // 74 before clamping. content.height (104) < parent.height (150), so this
  // clamps rather than top-aligning: top = parent.height - content.height =
  // 150 - 104 = 46.
  const PixelRect result =
      resolve_popup_placement(PixelRect{40, 50, 100, 24}, PixelSize{160, 104},
                              PopupPlacement::kBelow, PixelSize{400, 150});
  CHECK(result == PixelRect{40, 46, 160, 104});
}

TEST_CASE("vertical: content taller than the parent top-aligns instead of overrunning") {
  // content.height (104) >= parent.height (90): the clamp interval
  // [0, 90-104] is empty/inverted, so this top-aligns at 0 rather than
  // producing a negative top.
  const PixelRect result =
      resolve_popup_placement(PixelRect{40, 50, 100, 24}, PixelSize{160, 104},
                              PopupPlacement::kBelow, PixelSize{400, 90});
  CHECK(result == PixelRect{40, 0, 160, 104});
}

TEST_CASE("vertical: an anchor already above the parent clamps to 0") {
  // anchor.top()=-20 (already off-screen above). below "fits" by the height
  // check alone (-20+24+104=108<=300) so use_below stays true and
  // top=anchor.bottom()=4, which is not negative here - construct instead
  // an above-preferred anchor that IS off the top: preferred kAbove,
  // anchor.top()=-20. above_fits: -20-104=-124<0, does not fit; below_fits:
  // -20+24+104=108<=300, does fit, so use_below flips to true (the
  // preferred-above branch's own fallback), giving top=anchor.bottom()=4 -
  // still not the case this test wants. To reach top<0 by construction
  // needs BOTH sides to fail so the flip never triggers and the initial
  // (already off-screen) side is kept as-is: anchor.top()=-20, height 24,
  // parent height 10 (shorter than the anchor's own bottom). below_fits:
  // -20+24+104=108<=10? no. above_fits: -20-104=-124>=0? no. preferred
  // kAbove keeps use_below=false, top=anchor.top()-content.height=-124.
  // content.height (104) >= parent.height (10): top-aligns at 0 (the
  // content-taller-than-parent branch, not the plain clamp one - both
  // produce 0 here, which is why this case cannot isolate top<0 alone;
  // see this file's horizontal analog instead, which can).
  const PixelRect result =
      resolve_popup_placement(PixelRect{40, -20, 100, 24}, PixelSize{160, 104},
                              PopupPlacement::kAbove, PixelSize{400, 10});
  CHECK(result.top() == 0);
}

// --- Horizontal axis -----------------------------------------------------

TEST_CASE("horizontal: left-aligned fits, stays left-aligned") {
  // anchor.left() (40) + content.width (160) = 200 <= 400: fits.
  const PixelRect result = resolve_popup_placement(
      PixelRect{40, 40, 100, 24}, PixelSize{160, 104}, PopupPlacement::kBelow, PixelSize{400, 300});
  CHECK(result.left() == 40);
}

TEST_CASE("horizontal: left-aligned does not fit, right-aligned does, flips") {
  // anchor{350,40,20,24}: left-aligned would end at 350+160=510 > 400.
  // right-aligned-to-anchor: anchor.right() - content.width = 370-160=210
  // >= 0, fits.
  const PixelRect result =
      resolve_popup_placement(PixelRect{350, 40, 20, 24}, PixelSize{160, 104},
                              PopupPlacement::kBelow, PixelSize{400, 300});
  CHECK(result == PixelRect{210, 64, 160, 104});
}

TEST_CASE("horizontal: neither side fits, clamps to the parent's right edge") {
  // anchor{350,40,10,24}, content width 380 (narrower than the 400-wide
  // parent). left-aligned: 350+380=730 > 400, overruns.
  // right-aligned-to-anchor: anchor.right()=360; 360-380=-20 < 0, overruns.
  // content.width (380) < parent.width (400), so this clamps rather than
  // left-aligning at 0: left = parent.width - content.width = 400-380 = 20.
  const PixelRect result =
      resolve_popup_placement(PixelRect{350, 40, 10, 24}, PixelSize{380, 40},
                              PopupPlacement::kBelow, PixelSize{400, 300});
  CHECK(result.left() == 20);
}

TEST_CASE("horizontal: an anchor already left of the parent clamps to 0") {
  // anchor.left()=-20 (a widget partially scrolled off the left edge, or
  // otherwise already off-screen). left-aligned "fits" by the width check
  // alone (-20+160=140<=400) but would place content.x at -20, which is
  // itself off the parent: the final clamp catches this even though no
  // flip triggered.
  const PixelRect result =
      resolve_popup_placement(PixelRect{-20, 40, 100, 24}, PixelSize{160, 104},
                              PopupPlacement::kBelow, PixelSize{400, 300});
  CHECK(result.left() == 0);
}

TEST_CASE("horizontal: content wider than the parent left-aligns instead of overrunning") {
  // content.width (450) >= parent.width (400): the clamp interval
  // [0, 400-450] is empty/inverted, so this left-aligns at 0 rather than
  // producing a negative left edge.
  const PixelRect result =
      resolve_popup_placement(PixelRect{10, 40, 20, 24}, PixelSize{450, 40},
                              PopupPlacement::kBelow, PixelSize{400, 300});
  CHECK(result.left() == 0);
}

// --- Combined: both axes flip together -----------------------------------

TEST_CASE("both axes flip together for a bottom-right anchor") {
  // anchor{350,220,20,24} in a 400x300 parent, content 160x104.
  // Vertical: below overruns (220+24+104=348>300); above fits
  // (220-104=116>=0): flips to top=116.
  // Horizontal: left-aligned overruns (350+160=510>400); right-aligned-to-
  // anchor fits (anchor.right()=370; 370-160=210>=0): flips to left=210.
  const PixelRect result =
      resolve_popup_placement(PixelRect{350, 220, 20, 24}, PixelSize{160, 104},
                              PopupPlacement::kBelow, PixelSize{400, 300});
  CHECK(result == PixelRect{210, 116, 160, 104});
}

// --- Zero-size anchor (a real use: examples/23_menu_tooltip_dialog's
// context menu opens at the pointer with a zero-size anchor rect) ---------

TEST_CASE("a zero-size anchor places content flush against its own point") {
  // anchor{100,100,0,0}: bottom==top==100, left==right==100.
  // below fits (100+104=204<=300): top=100 (== anchor.bottom(), which for a
  // zero-height rect is the same as anchor.top(), the pointer's own y).
  // left-aligned fits (100+160=260<=400): left=100 (== anchor.left(), the
  // pointer's own x).
  const PixelRect result = resolve_popup_placement(
      PixelRect{100, 100, 0, 0}, PixelSize{160, 104}, PopupPlacement::kBelow, PixelSize{400, 300});
  CHECK(result == PixelRect{100, 100, 160, 104});
}

}  // namespace

// --- PopupHost, through a real (dummy-driver) WindowManager --------------
//
// Everything above only ever constructed the pure function. The bug this
// file exists to catch (two concurrently-open overlays, the second one's
// close() silently no-oping the first) can only be triggered by actually
// constructing PopupHost against a real WindowManager and window, which none
// of the twelve cases above did - that omission is exactly how the bug
// escaped this file the first time. See examples/14_popup/popup_check.cpp
// for the construction shape this borrows.
namespace {

using dg::BoxStyle;
using dg::Expected;
using dg::KeyAction;
using dg::KeyEvent;
using dg::Key;
using dg::LayoutTree;
using dg::NodeId;
using dg::NodeStyle;
using dg::PixelPoint;
using dg::PointerAction;
using dg::PointerEvent;
using dg::PopupFlags;
using dg::PopupHandle;
using dg::PopupHost;
using dg::RenderTree;
using dg::TreeSpec;
using dg::WindowError;
using dg::WindowId;
using dg::WindowManager;
using dg::WindowSpec;

constexpr PixelSize kHostViewport{400, 300};

struct HostFixture {
  WindowManager windows;
  WindowId window;

  static HostFixture make() {
    DG_SET_ENV("SDL_VIDEODRIVER", "dummy");
    Expected<WindowManager, WindowError> made = WindowManager::create();
    REQUIRE(made.has_value());
    WindowSpec spec;
    spec.title = "popup host unit test";
    spec.width = kHostViewport.width;
    spec.height = kHostViewport.height;
    WindowManager mgr = std::move(made.value());
    Expected<WindowId, WindowError> opened = mgr.open(spec);
    REQUIRE(opened.has_value());
    return HostFixture{std::move(mgr), opened.value()};
  }
};

TEST_CASE("two concurrently-open overlays each close independently") {
  HostFixture fixture = HostFixture::make();
  TreeSpec spec;
  spec.viewport = kHostViewport;
  RenderTree tree{spec};
  PopupHost host{fixture.windows};

  const PixelRect anchor_a{10, 10, 20, 20};
  const PixelRect anchor_b{200, 10, 20, 20};
  const PixelSize size{50, 30};

  Expected<PopupHandle, WindowError> a =
      host.show(fixture.window, tree, anchor_a, size, PopupPlacement::kBelow, PopupFlags{});
  Expected<PopupHandle, WindowError> b =
      host.show(fixture.window, tree, anchor_b, size, PopupPlacement::kBelow, PopupFlags{});
  REQUIRE(a.has_value());
  REQUIRE(b.has_value());
  CHECK(a.value().content_root != b.value().content_root);

  PopupHandle handle_a = a.value();
  PopupHandle handle_b = b.value();

  // Close the SECOND-opened handle first - the exact order that used to
  // clobber PopupHost's single open_tree_ pointer and leave the first
  // handle's close() a no-op.
  host.close(handle_b);
  CHECK(tree.absolute_bounds(handle_b.content_root).is_empty());

  host.close(handle_a);
  CHECK(tree.absolute_bounds(handle_a.content_root).is_empty());
}

TEST_CASE("closing one handle does not touch an unrelated RenderTree") {
  HostFixture fixture = HostFixture::make();
  TreeSpec spec1;
  spec1.viewport = kHostViewport;
  RenderTree tree1{spec1};
  TreeSpec spec2;
  spec2.viewport = kHostViewport;
  RenderTree tree2{spec2};

  NodeStyle unrelated_style;
  const NodeId unrelated =
      tree2.add_child(RenderTree::root(), PixelRect{5, 5, 40, 40}, unrelated_style);
  const PixelRect unrelated_before = tree2.absolute_bounds(unrelated);

  PopupHost host{fixture.windows};
  const PixelRect anchor{10, 10, 20, 20};
  const PixelSize size{50, 30};
  Expected<PopupHandle, WindowError> a =
      host.show(fixture.window, tree1, anchor, size, PopupPlacement::kBelow, PopupFlags{});
  REQUIRE(a.has_value());
  PopupHandle handle_a = a.value();

  host.close(handle_a);
  CHECK(tree2.absolute_bounds(unrelated) == unrelated_before);
}

TEST_CASE("a kDown on a different window closes the popup even inside content_bounds") {
  HostFixture fixture = HostFixture::make();
  WindowSpec spec2;
  spec2.title = "second window";
  spec2.width = kHostViewport.width;
  spec2.height = kHostViewport.height;
  Expected<WindowId, WindowError> window2 = fixture.windows.open(spec2);
  REQUIRE(window2.has_value());

  TreeSpec spec;
  spec.viewport = kHostViewport;
  RenderTree tree{spec};
  PopupHost host{fixture.windows};
  const PixelRect anchor{10, 10, 20, 20};
  const PixelSize size{50, 30};
  Expected<PopupHandle, WindowError> opened =
      host.show(fixture.window, tree, anchor, size, PopupPlacement::kBelow, PopupFlags{});
  REQUIRE(opened.has_value());
  PopupHandle handle = opened.value();

  // Coordinates deliberately land INSIDE handle.content_bounds - only the
  // window mismatch should matter.
  const PointerEvent event{window2.value(), PointerAction::kDown, handle.content_bounds.x + 5,
                           handle.content_bounds.y + 5};
  CHECK(host.handle_pointer(handle, window2.value(), event));
  CHECK_FALSE(handle.open);
}

TEST_CASE("Escape on a different window does not close the popup") {
  HostFixture fixture = HostFixture::make();
  WindowSpec spec2;
  spec2.title = "second window";
  spec2.width = kHostViewport.width;
  spec2.height = kHostViewport.height;
  Expected<WindowId, WindowError> window2 = fixture.windows.open(spec2);
  REQUIRE(window2.has_value());

  TreeSpec spec;
  spec.viewport = kHostViewport;
  RenderTree tree{spec};
  PopupHost host{fixture.windows};
  const PixelRect anchor{10, 10, 20, 20};
  const PixelSize size{50, 30};
  Expected<PopupHandle, WindowError> opened =
      host.show(fixture.window, tree, anchor, size, PopupPlacement::kBelow, PopupFlags{});
  REQUIRE(opened.has_value());
  PopupHandle handle = opened.value();

  const KeyEvent escape{window2.value(), KeyAction::kDown, Key::kEscape};
  CHECK_FALSE(host.handle_key(handle, window2.value(), escape));
  CHECK(handle.open);
}

TEST_CASE("layout_full() on the caller's LayoutTree does not move an open overlay") {
  HostFixture fixture = HostFixture::make();
  TreeSpec spec;
  spec.viewport = kHostViewport;
  LayoutTree layout{spec};

  // A handful of ordinary layout nodes, so layout_full() has real work to
  // do, not just an empty root.
  BoxStyle box;
  box.width = 40;
  box.height = 20;
  layout.add_child(LayoutTree::root(), box, NodeStyle{});
  layout.add_child(LayoutTree::root(), box, NodeStyle{});

  PopupHost host{fixture.windows};
  const PixelRect anchor{10, 10, 20, 20};
  const PixelSize size{50, 30};
  Expected<PopupHandle, WindowError> opened = host.show(
      fixture.window, layout.render(), anchor, size, PopupPlacement::kBelow, PopupFlags{});
  REQUIRE(opened.has_value());
  PopupHandle handle = opened.value();

  const PixelRect before = layout.render().absolute_bounds(handle.content_root);
  layout.layout_full();
  CHECK(layout.render().absolute_bounds(handle.content_root) == before);
}

TEST_CASE("a LayoutTree::add_child() hole after an overlay is open still doesn't move it") {
  HostFixture fixture = HostFixture::make();
  TreeSpec spec;
  spec.viewport = kHostViewport;
  LayoutTree layout{spec};

  PopupHost host{fixture.windows};
  const PixelRect anchor{10, 10, 20, 20};
  const PixelSize size{50, 30};
  Expected<PopupHandle, WindowError> opened = host.show(
      fixture.window, layout.render(), anchor, size, PopupPlacement::kBelow, PopupFlags{});
  REQUIRE(opened.has_value());
  PopupHandle handle = opened.value();
  const PixelRect before = layout.render().absolute_bounds(handle.content_root);

  // Add MORE LayoutTree-owned nodes after the overlay was already appended
  // to the RenderTree - this is exactly the "hole in `nodes`" shape
  // layout_tree.h's LayoutStats::nodes_total comment now describes.
  BoxStyle box;
  box.width = 10;
  box.height = 10;
  layout.add_child(LayoutTree::root(), box, NodeStyle{});
  layout.layout_full();

  CHECK(layout.render().absolute_bounds(handle.content_root) == before);
}

// --- PopupHost::destroy() ----------------------------------------------

struct Tables {
  dg::WidgetSet widgets;
  dg::ThemeBindings theme_bindings;
  dg::Focus focus;
  dg::AnimationEngine animation;
  dg::ActionScopes action_scopes;
  dg::Interaction interaction;

  [[nodiscard]] dg::NodeSideTables get() {
    return {widgets, theme_bindings, focus, animation, action_scopes, interaction};
  }
};

std::size_t live_nodes(const RenderTree& tree) {
  return dg::subtree_of(tree, RenderTree::root()).size();
}

TEST_CASE("destroy: N show/destroy cycles return the node count to baseline") {
  HostFixture fixture = HostFixture::make();
  TreeSpec spec;
  spec.viewport = kHostViewport;
  RenderTree tree{spec};
  Tables tables;
  PopupHost host{fixture.windows};
  const PixelRect anchor{10, 10, 20, 20};
  const PixelSize size{50, 30};

  const std::size_t live_baseline = live_nodes(tree);
  std::optional<std::size_t> slots_after_first;
  for (int i = 0; i < 8; ++i) {
    Expected<PopupHandle, WindowError> shown =
        host.show(fixture.window, tree, anchor, size, PopupPlacement::kBelow, PopupFlags{});
    REQUIRE(shown.has_value());
    PopupHandle handle = shown.value();
    tree.add_child(handle.content_root, PixelRect{0, 0, 50, 10}, NodeStyle{});
    tree.add_child(handle.content_root, PixelRect{0, 10, 50, 10}, NodeStyle{});
    host.destroy(handle, tables.get());
    CHECK_FALSE(handle.open);
    CHECK(handle.tree == nullptr);
    CHECK(live_nodes(tree) == live_baseline);
    if (!slots_after_first.has_value()) {
      slots_after_first = tree.node_count();
    }
    // Freed slots are reused: the slot count stops growing.
    CHECK(tree.node_count() == *slots_after_first);
  }
}

TEST_CASE("destroy: double destroy is a no-op and a held child id is refused") {
  HostFixture fixture = HostFixture::make();
  TreeSpec spec;
  spec.viewport = kHostViewport;
  RenderTree tree{spec};
  Tables tables;
  PopupHost host{fixture.windows};
  Expected<PopupHandle, WindowError> shown = host.show(
      fixture.window, tree, PixelRect{10, 10, 20, 20}, PixelSize{50, 30},
      PopupPlacement::kBelow, PopupFlags{});
  REQUIRE(shown.has_value());
  PopupHandle handle = shown.value();
  const NodeId held = tree.add_child(handle.content_root, PixelRect{0, 0, 50, 10}, NodeStyle{});
  const NodeId root = handle.content_root;

  // close() then destroy() also works: close is the cheap hide, destroy frees.
  host.close(handle);
  CHECK(tree.is_valid(held));
  host.destroy(handle, tables.get());
  CHECK_FALSE(tree.is_valid(held));
  CHECK_FALSE(tree.is_valid(root));

  const std::size_t before = live_nodes(tree);
  host.destroy(handle, tables.get());
  CHECK(live_nodes(tree) == before);
  CHECK(handle.tree == nullptr);

  // A reused slot does not make the held id valid again.
  const NodeId fresh = tree.add_child(RenderTree::root(), PixelRect{0, 0, 5, 5}, NodeStyle{});
  CHECK(tree.is_valid(fresh));
  CHECK_FALSE(tree.is_valid(held));
}

TEST_CASE("destroy: focus inside the popup is blurred") {
  HostFixture fixture = HostFixture::make();
  TreeSpec spec;
  spec.viewport = kHostViewport;
  RenderTree tree{spec};
  Tables tables;
  PopupHost host{fixture.windows};
  Expected<PopupHandle, WindowError> shown = host.show(
      fixture.window, tree, PixelRect{10, 10, 20, 20}, PixelSize{50, 30},
      PopupPlacement::kBelow, PopupFlags{});
  REQUIRE(shown.has_value());
  PopupHandle handle = shown.value();
  const NodeId row = tree.add_child(handle.content_root, PixelRect{0, 0, 50, 10}, NodeStyle{});
  dg::Widget widget;
  widget.kind = dg::WidgetKind::kButton;
  tables.widgets.attach(row, widget);
  tables.focus.set(row);
  REQUIRE(tables.focus.current() == row);

  host.destroy(handle, tables.get());
  CHECK_FALSE(tables.focus.current().has_value());
  CHECK_FALSE(tables.widgets.has(row));
}

}  // namespace
