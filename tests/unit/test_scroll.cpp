// Consolidated tests.

#include <cstdint>
#include <doctest/doctest.h>
#include "drawgui/abi/drawgui.h"
#include "drawgui/render/prop_ids.generated.h"
#include "dg_test_env.h"
#include <string>
#include <vector>

namespace part0 {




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
  int count_kind(std::uint32_t kind, dg_node_t* node, std::int32_t* x = nullptr,
                 std::int32_t* y = nullptr) {
    int n = 0;
    for (int i = 0; i < 3; ++i) {
      REQUIRE(dg_wait_events(app, 0) >= 0);
      dg_event events[32];
      const int got = dg_poll_events(app, events, 32);
      for (int k = 0; k < got; ++k) {
        if (events[k].kind == kind && events[k].node == node) {
          ++n;
          if (x != nullptr) {
            *x = events[k].x;
          }
          if (y != nullptr) {
            *y = events[k].y;
          }
        }
      }
    }
    return n;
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
  // The bars' strips (scrollbar_gutter, default true) shrink the viewport on both axes, so
  // the farthest offset is the content size minus the viewport MINUS the same strip.
  CHECK(x > 600 - 240);
  CHECK(y > 400 - 160);
  CHECK(x - (600 - 240) == y - (400 - 160));
}

TEST_CASE("scroll view: scrollbar_gutter reserves the bar strip by default, false overlays it") {
  Fx fx;
  std::int32_t w0 = 0;
  std::int32_t vw = 0;
  REQUIRE(dg_node_get_rect(fx.view, nullptr, nullptr, &vw, nullptr) == DG_ERR_OK);
  Fx::set(fx.item, DG_PROP_WIDTH, val(DG_VALUE_LENGTH, 100, DG_LENGTH_UNIT_PERCENT));
  fx.pump();
  REQUIRE(dg_node_get_rect(fx.item, nullptr, nullptr, &w0, nullptr) == DG_ERR_OK);
  CHECK(w0 < vw);  // default: the strip is reserved (size.scrollbar wide) ...
  CHECK(vw - w0 <= 32);
  Fx::set(fx.view, DG_PROP_SCROLLBAR_GUTTER, val(DG_VALUE_BOOL, 0, 0));
  fx.pump();
  REQUIRE(dg_node_get_rect(fx.item, nullptr, nullptr, &w0, nullptr) == DG_ERR_OK);
  CHECK(w0 == vw);  // ... and false restores the overlay bar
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

TEST_CASE("scroll view: percent size of a child resolves against the viewport") {
  Fx fx;
  fx.both();  // both axes unbounded for the content
  Fx::set(fx.item, DG_PROP_WIDTH, val(DG_VALUE_LENGTH, 100, DG_LENGTH_UNIT_PERCENT));
  Fx::set(fx.item, DG_PROP_HEIGHT, val(DG_VALUE_LENGTH, 50, DG_LENGTH_UNIT_PERCENT));
  fx.pump();
  std::int32_t w = 0;
  std::int32_t h = 0;
  REQUIRE(dg_node_get_rect(fx.item, nullptr, nullptr, &w, &h) == DG_ERR_OK);
  // 100% / 50% of the viewport minus the bar strips (scrollbar_gutter, default true).
  CHECK(w < 240);
  CHECK(w >= 240 - 32);
  CHECK(h * 2 == 160 - (240 - w));
}

TEST_CASE("sticky: a pinned child keeps its viewport position and is hit there") {
  Fx fx;
  fx.both();
  dg_node_t* header = dg_node_create(fx.app, DG_NODE_TYPE_BUTTON);
  REQUIRE(dg_node_insert_before(fx.view, header, fx.item) == DG_ERR_OK);
  Fx::set(header, DG_PROP_WIDTH, val(DG_VALUE_LENGTH, 600));
  Fx::set(header, DG_PROP_HEIGHT, val(DG_VALUE_LENGTH, 30));
  Fx::set(header, DG_PROP_STICKY, val(DG_VALUE_ENUM, 0, DG_STICKY_TOP));
  fx.pump();
  REQUIRE(dg_debug_warp_pointer(fx.window, 50, 50) == DG_ERR_OK);
  REQUIRE(dg_debug_post_wheel(fx.window, -2.0F, -3.0F) == DG_ERR_OK);
  fx.pump();
  int x = 0;
  int y = 0;
  fx.offset(x, y);
  REQUIRE(x > 0);
  REQUIRE(y > 0);
  // Pinned: the header stays at the viewport top while the item (laid out right
  // below it, at 30) scrolls away.
  std::int32_t hy = -1;
  std::int32_t iy = -1;
  REQUIRE(dg_node_get_rect(header, nullptr, &hy, nullptr, nullptr) == DG_ERR_OK);
  REQUIRE(dg_node_get_rect(fx.item, nullptr, &iy, nullptr, nullptr) == DG_ERR_OK);
  CHECK(hy == 0);
  CHECK(iy == 30 - y);
  // The header is still under the pointer at the top of the viewport.
  REQUIRE(dg_debug_warp_pointer(fx.window, 50, 10) == DG_ERR_OK);
  REQUIRE(dg_debug_post_pointer_button_ex(fx.window, 1, 50, 10, DG_POINTER_BUTTON_PRIMARY, 0) ==
          DG_ERR_OK);
  REQUIRE(dg_debug_post_pointer_button_ex(fx.window, 0, 50, 10, DG_POINTER_BUTTON_PRIMARY, 0) ==
          DG_ERR_OK);
  CHECK(fx.count_kind(DG_EVENT_CLICK, header) == 1);
}


}  // namespace part0

namespace part1 {




namespace {

dg_value length(float value) {
  dg_value out{};
  out.size = sizeof(dg_value);
  out.type = DG_VALUE_LENGTH;
  out.number = value;
  return out;
}

dg_value num(double v) {
  dg_value out{};
  out.size = sizeof(dg_value);
  out.type = DG_VALUE_FLOAT;
  out.number = static_cast<float>(v);
  return out;
}

int32_t scroll_to(dg_node_t* list, int row, int align) {
  const dg_value args[2] = {num(row), num(align)};
  return dg_call(list, DG_METHOD_SCROLL_TO, args, 2, nullptr);
}

[[maybe_unused]] int32_t select_row(dg_node_t* list, int row) {
  const dg_value arg = num(row);
  return dg_call(list, DG_METHOD_SELECT, &arg, 1, nullptr);
}

// The materialised rows (dg_component_part "row:N" is NULL for a row without a root).
void range(dg_node_t* list, int count, int32_t* first, int32_t* last) {
  *first = -1;
  *last = -1;
  for (int i = 0; i < count; ++i) {
    if (dg_component_part(list, ("row:" + std::to_string(i)).c_str()) != nullptr) {
      if (*first < 0) *first = i;
      *last = i;
    }
  }
}

uint64_t provider(dg_node_t* /*list*/, int32_t op, int32_t row, dg_node_t* root, int32_t /*built*/,
                  void* /*user*/) {
  if (op == DG_PROVIDER_COUNT) return 100;
  if (op != DG_PROVIDER_BIND || root == nullptr) return 0;
  (void)dg_node_set_class(root, "row");
  (void)dg_node_set_user_data(root, static_cast<std::uint64_t>(row) + 1);
  return 0;
}

struct Fx {
  dg_app_t* app = nullptr;
  dg_window_t* window = nullptr;
  dg_node_t* box = nullptr;
  dg_node_t* list = nullptr;
  int released = 0;

  Fx() {
    dg::set_dummy_driver();
    app = dg_app_create(nullptr);
    REQUIRE(app != nullptr);
    REQUIRE(dg_app_add_font(app, DG_TEST_FONT_DIR, "DgTest Latin") == DG_ERR_OK);
    REQUIRE(dg_app_load_stylesheet(app, ".row { height: 20px; } .row:selected { height: 33px; }",
                                   DG_STYLE_LAYER_APP) == DG_ERR_OK);
    dg_window_opts opts{};
    opts.size = sizeof(opts);
    opts.title = "lazy a3";
    opts.width = 400;
    opts.height = 120;
    window = dg_window_create(app, &opts);
    REQUIRE(window != nullptr);
    box = dg_node_create(app, DG_NODE_TYPE_BOX);
    REQUIRE(dg_window_set_root(window, box) == DG_ERR_OK);
    list = dg_create(box, DG_COMPONENT_LIST, nullptr, nullptr, 0);
    REQUIRE(list != nullptr);
    const dg_value w = length(400);
    const dg_value h = length(100);
    REQUIRE(dg_node_set_prop(list, DG_PROP_WIDTH, &w) == DG_ERR_OK);
    REQUIRE(dg_node_set_prop(list, DG_PROP_HEIGHT, &h) == DG_ERR_OK);
    REQUIRE(dg_set_provider(list, &provider, nullptr) == DG_ERR_OK);
    pump();
  }
  Fx(const Fx&) = delete;
  Fx& operator=(const Fx&) = delete;
  ~Fx() { dg_app_destroy(app); }

  void pump(int rounds = 3) {
    for (int i = 0; i < rounds; ++i) {
      REQUIRE(dg_wait_events(app, 0) >= 0);
      dg_event events[64];
      const std::int32_t n = dg_poll_events(app, events, 64);
      for (int k = 0; k < n; ++k) {
        if (events[k].kind == DG_EVENT_ROW_RELEASED) ++released;
      }
    }
  }
};

dg_app_t* g_build_app = nullptr;

}  // namespace

TEST_CASE("lazy A3: visible range and scroll_to") {
  Fx fx;
  int32_t first = -2;
  int32_t last = -2;
  range(fx.list, 100, &first, &last);
  CHECK(first == 0);
  CHECK(last >= 3);
  CHECK(last <= 7);
  CHECK(scroll_to(fx.list, 50, 1) == DG_ERR_OK);
  fx.pump();
  range(fx.list, 100, &first, &last);
  CHECK(first >= 44);
  CHECK(first <= 50);  // the pool keeps a few rows above the target
  CHECK(scroll_to(fx.list, 99, 3) == DG_ERR_OK);
  fx.pump();
  range(fx.list, 100, &first, &last);
  CHECK(last == 99);
  int32_t x = 0;
  int32_t y = 0;
  REQUIRE(dg_node_get_scroll_offset(fx.list, &x, &y) == DG_ERR_OK);
  CHECK(y > 0);
  CHECK(scroll_to(fx.list, 100, 0) != DG_ERR_OK);
  CHECK(scroll_to(fx.list, 0, 9) != DG_ERR_OK);
}



TEST_CASE("lazy A3: scroll_to before first layout is safe and applied after layout") {
  Fx fx;
  dg_node_t* root = dg_node_create(fx.app, DG_NODE_TYPE_BOX);
  dg_window_opts opts{};
  opts.size = sizeof(opts);
  opts.title = "early";
  opts.width = 400;
  opts.height = 120;
  dg_window_t* w2 = dg_window_create(fx.app, &opts);
  REQUIRE(w2 != nullptr);
  REQUIRE(dg_window_set_root(w2, root) == DG_ERR_OK);
  dg_node_t* list = dg_create(root, DG_COMPONENT_LIST, nullptr, nullptr, 0);
  REQUIRE(list != nullptr);
  const dg_value w = length(400);
  const dg_value h = length(100);
  REQUIRE(dg_node_set_prop(list, DG_PROP_WIDTH, &w) == DG_ERR_OK);
  REQUIRE(dg_node_set_prop(list, DG_PROP_HEIGHT, &h) == DG_ERR_OK);
  REQUIRE(dg_set_provider(list, &provider, nullptr) == DG_ERR_OK);
  // Not laid out yet: must not crash.
  for (int a = 0; a < 4; ++a) {
    CHECK(scroll_to(list, 99, a) == DG_ERR_OK);
    CHECK(scroll_to(list, 0, a) == DG_ERR_OK);
  }
  CHECK(scroll_to(list, 50, 1) == DG_ERR_OK);
  fx.pump(4);
  int32_t first = -2;
  int32_t last = -2;
  range(list, 100, &first, &last);
  CHECK(first >= 44);
  CHECK(first <= 50);  // the pool keeps a few rows above the target
}

TEST_CASE("lazy A3: scroll_to on a zero-size list never crashes") {
  Fx fx;
  dg_node_t* root = dg_node_create(fx.app, DG_NODE_TYPE_BOX);
  dg_window_opts opts{};
  opts.size = sizeof(opts);
  opts.title = "zero";
  opts.width = 100;
  opts.height = 100;
  dg_window_t* w2 = dg_window_create(fx.app, &opts);
  REQUIRE(dg_window_set_root(w2, root) == DG_ERR_OK);
  dg_node_t* l = dg_create(root, DG_COMPONENT_LIST, nullptr, nullptr, 0);
  REQUIRE(l != nullptr);
  const dg_value zero = length(0);
  (void)dg_node_set_prop(l, DG_PROP_HEIGHT, &zero);
  (void)dg_node_set_prop(l, DG_PROP_WIDTH, &zero);
  REQUIRE(dg_set_provider(l, &provider, nullptr) == DG_ERR_OK);
  (void)scroll_to(l, 0, 1);
  CHECK(scroll_to(l, 99, 3) == DG_ERR_OK);
  fx.pump(3);
  CHECK(scroll_to(l, 50, 2) == DG_ERR_OK);
  fx.pump(3);
}

namespace {
[[maybe_unused]] uint64_t building_provider(dg_node_t* /*list*/, int32_t op, int32_t /*row*/, dg_node_t* root,
                           int32_t built, void*) {
  if (op == DG_PROVIDER_COUNT) return 100;
  if (op != DG_PROVIDER_BIND || root == nullptr) return 0;
  if (built < 0) {
    dg_node_t* label = dg_node_create(g_build_app, DG_NODE_TYPE_LABEL);
    if (label != nullptr) (void)dg_node_insert_before(root, label, nullptr);
    (void)dg_node_set_class(root, "row");
  }
  return 0;
}
}  // namespace


}  // namespace part1
