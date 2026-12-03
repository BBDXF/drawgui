// Scroll view on both axes (DG_PROP_OVERFLOW_X/Y), overlay scrollbars that do
// not shift layout, and dragging the bar thumbs.

#include <cstdint>

#include <doctest/doctest.h>

#include "drawgui/abi/drawgui.h"
#include "drawgui/render/prop_ids.generated.h"
#include "dg_test_env.h"

namespace {

dg_value val(std::uint32_t type, float number, std::uint32_t bits = 0) {
  dg_value out{};
  out.size = sizeof(dg_value);
  out.type = type;
  out.number = number;
  out.bits = bits;
  return out;
}

struct Fx {
  dg_app_t* app = nullptr;
  dg_window_t* window = nullptr;
  dg_node_t* root = nullptr;
  dg_node_t* view = nullptr;
  dg_node_t* item = nullptr;

  Fx() {
    dg::set_dummy_driver();
    app = dg_app_create(nullptr);
    REQUIRE(app != nullptr);
    dg_window_opts opts{};
    opts.size = sizeof(opts);
    opts.title = "scroll both";
    opts.width = 400;
    opts.height = 300;
    window = dg_window_create(app, &opts);
    REQUIRE(window != nullptr);
    root = dg_node_create(app, DG_NODE_TYPE_BOX);
    REQUIRE(dg_window_set_root(window, root) == DG_ERR_OK);
    set(root, DG_PROP_WIDTH, val(DG_VALUE_LENGTH, 400));
    set(root, DG_PROP_HEIGHT, val(DG_VALUE_LENGTH, 300));
    set(root, DG_PROP_DIRECTION, val(DG_VALUE_ENUM, 0, DG_DIRECTION_COLUMN));
    view = dg_node_create(app, DG_NODE_TYPE_SCROLL_VIEW);
    REQUIRE(dg_node_insert_before(root, view, nullptr) == DG_ERR_OK);
    item = dg_node_create(app, DG_NODE_TYPE_BOX);
    REQUIRE(dg_node_insert_before(view, item, nullptr) == DG_ERR_OK);
    set(item, DG_PROP_WIDTH, val(DG_VALUE_LENGTH, 600));
    set(item, DG_PROP_HEIGHT, val(DG_VALUE_LENGTH, 400));
    pump();
  }
  Fx(const Fx&) = delete;
  Fx& operator=(const Fx&) = delete;
  ~Fx() { dg_app_destroy(app); }

  static void set(dg_node_t* n, std::uint16_t prop, const dg_value& v) {
    REQUIRE(dg_node_set_prop(n, prop, &v) == DG_ERR_OK);
  }
  void both() {
    set(view, DG_PROP_OVERFLOW_X, val(DG_VALUE_ENUM, 0, DG_OVERFLOW_X_AUTO));
    set(view, DG_PROP_OVERFLOW_Y, val(DG_VALUE_ENUM, 0, DG_OVERFLOW_Y_AUTO));
    pump();
  }
  void pump(int rounds = 3) {
    for (int i = 0; i < rounds; ++i) {
      REQUIRE(dg_wait_events(app, 0) >= 0);
      dg_event events[32];
      (void)dg_poll_events(app, events, 32);
    }
  }
  void offset(int& x, int& y) {
    std::int32_t ox = -1;
    std::int32_t oy = -1;
    REQUIRE(dg_node_get_scroll_offset(view, &ox, &oy) == DG_ERR_OK);
    x = ox;
    y = oy;
  }
};

}  // namespace

TEST_CASE("scroll view: both axes scroll on the wheel and clamp") {
  Fx fx;
  fx.both();
  REQUIRE(dg_debug_warp_pointer(fx.window, 50, 50) == DG_ERR_OK);
  REQUIRE(dg_debug_post_wheel(fx.window, -2.0F, -2.0F) == DG_ERR_OK);
  fx.pump();
  int x = 0;
  int y = 0;
  fx.offset(x, y);
  CHECK(x > 0);
  CHECK(y > 0);
  REQUIRE(dg_debug_post_wheel(fx.window, -1000.0F, -1000.0F) == DG_ERR_OK);
  fx.pump();
  fx.offset(x, y);
  CHECK(x == 600 - 240);
  CHECK(y == 400 - 160);
}

TEST_CASE("scroll view: overlay scrollbars do not shift layout") {
  Fx fx;
  std::int32_t w0 = 0;
  std::int32_t vw = 0;
  REQUIRE(dg_node_get_rect(fx.view, nullptr, nullptr, &vw, nullptr) == DG_ERR_OK);
  Fx::set(fx.item, DG_PROP_WIDTH, val(DG_VALUE_LENGTH, 100, DG_LENGTH_UNIT_PERCENT));
  fx.pump();
  REQUIRE(dg_node_get_rect(fx.item, nullptr, nullptr, &w0, nullptr) == DG_ERR_OK);
  CHECK(w0 == vw);  // no gutter reserved even though the vertical bar shows
  fx.both();
  std::int32_t ix = -1;
  REQUIRE(dg_node_get_rect(fx.item, &ix, nullptr, nullptr, nullptr) == DG_ERR_OK);
  CHECK(ix == 0);
}

TEST_CASE("scroll view: dragging the bar thumbs scrolls each axis") {
  Fx fx;
  fx.both();
  int x = 0;
  int y = 0;
  // Vertical bar: right edge, thumb at the top. Drag it down.
  REQUIRE(dg_debug_warp_pointer(fx.window, 235, 8) == DG_ERR_OK);
  REQUIRE(dg_debug_post_pointer_button_ex(fx.window, 1, 235, 8, DG_POINTER_BUTTON_PRIMARY, 0) ==
          DG_ERR_OK);
  fx.pump(1);
  REQUIRE(dg_debug_warp_pointer(fx.window, 235, 60) == DG_ERR_OK);
  fx.pump(1);
  REQUIRE(dg_debug_post_pointer_button_ex(fx.window, 0, 235, 60, DG_POINTER_BUTTON_PRIMARY, 0) ==
          DG_ERR_OK);
  fx.pump(1);
  fx.offset(x, y);
  CHECK(y > 0);
  CHECK(x == 0);
  // Horizontal bar: bottom edge, thumb at the left. Drag it right.
  REQUIRE(dg_debug_warp_pointer(fx.window, 8, 155) == DG_ERR_OK);
  REQUIRE(dg_debug_post_pointer_button_ex(fx.window, 1, 8, 155, DG_POINTER_BUTTON_PRIMARY, 0) ==
          DG_ERR_OK);
  fx.pump(1);
  REQUIRE(dg_debug_warp_pointer(fx.window, 80, 155) == DG_ERR_OK);
  fx.pump(1);
  REQUIRE(dg_debug_post_pointer_button_ex(fx.window, 0, 80, 155, DG_POINTER_BUTTON_PRIMARY, 0) ==
          DG_ERR_OK);
  fx.pump(1);
  fx.offset(x, y);
  CHECK(x > 0);
}
