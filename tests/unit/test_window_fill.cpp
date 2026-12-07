// The app root (100% x 100%) must follow the window across resizes.
#include <cstdint>
#include <doctest/doctest.h>
#include "drawgui/abi/drawgui.h"
#include "drawgui/render/prop_ids.generated.h"
#include "dg_test_env.h"

namespace {

void set_len(dg_node_t* n, std::uint16_t prop, float v, std::uint32_t unit) {
  dg_value val{};
  val.size = sizeof(val);
  val.type = DG_VALUE_LENGTH;
  val.number = v;
  val.bits = unit;
  REQUIRE(dg_node_set_prop(n, prop, &val) == DG_ERR_OK);
}

}  // namespace

TEST_SUITE("window fill") {
  TEST_CASE("root column with a titlebar fills the window before and after resize") {
    dg::set_dummy_driver();
    dg_app_t* app = dg_app_create(nullptr);
    REQUIRE(app != nullptr);
    dg_window_opts o{};
    o.size = sizeof(o);
    o.title = "fill";
    o.width = 400;
    o.height = 300;
    o.flags = DG_WINDOW_FLAG_BORDERLESS;
    dg_window_t* w = dg_window_create(app, &o);
    REQUIRE(w != nullptr);
    dg_node_t* root = dg_node_create(app, DG_NODE_TYPE_BOX);
    REQUIRE(dg_window_set_root(w, root) == DG_ERR_OK);
    dg_value dir{};
    dir.size = sizeof(dir);
    dir.type = DG_VALUE_ENUM;
    dir.bits = DG_DIRECTION_COLUMN;
    REQUIRE(dg_node_set_prop(root, DG_PROP_DIRECTION, &dir) == DG_ERR_OK);
    set_len(root, DG_PROP_WIDTH, 100, DG_LENGTH_UNIT_PERCENT);
    set_len(root, DG_PROP_HEIGHT, 100, DG_LENGTH_UNIT_PERCENT);
    REQUIRE(dg_titlebar_create(w, root, "t", 0, 0) != nullptr);
    dg_node_t* mid = dg_node_create(app, DG_NODE_TYPE_BOX);
    REQUIRE(dg_node_insert_before(root, mid, nullptr) == DG_ERR_OK);
    dg_value one{};
    one.size = sizeof(one);
    one.type = DG_VALUE_FLOAT;
    one.number = 1.0F;
    REQUIRE(dg_node_set_prop(mid, DG_PROP_GROW, &one) == DG_ERR_OK);
    set_len(mid, DG_PROP_WIDTH, 100, DG_LENGTH_UNIT_PERCENT);
    dg_node_t* side = dg_node_create(app, DG_NODE_TYPE_BOX);
    REQUIRE(dg_node_insert_before(mid, side, nullptr) == DG_ERR_OK);
    set_len(side, DG_PROP_WIDTH, 50, DG_LENGTH_UNIT_PX);
    set_len(side, DG_PROP_HEIGHT, 100, DG_LENGTH_UNIT_PERCENT);
    // Invisible nodes in the root's flow (popup hosts, hidden helpers) must not take space.
    dg_node_t* hidden = dg_node_create(app, DG_NODE_TYPE_BOX);
    REQUIRE(dg_node_insert_before(root, hidden, nullptr) == DG_ERR_OK);
    set_len(hidden, DG_PROP_WIDTH, 240, DG_LENGTH_UNIT_PX);
    set_len(hidden, DG_PROP_HEIGHT, 32, DG_LENGTH_UNIT_PX);
    dg_value off{};
    off.size = sizeof(off);
    off.type = DG_VALUE_BOOL;
    off.bits = 0;
    REQUIRE(dg_node_set_prop(hidden, DG_PROP_VISIBLE, &off) == DG_ERR_OK);
    dg_node_t* bar = dg_node_create(app, DG_NODE_TYPE_BOX);
    REQUIRE(dg_node_insert_before(root, bar, hidden) == DG_ERR_OK);
    set_len(bar, DG_PROP_WIDTH, 100, DG_LENGTH_UNIT_PERCENT);
    set_len(bar, DG_PROP_HEIGHT, 40, DG_LENGTH_UNIT_PX);

    const int sizes[][2] = {{400, 300}, {640, 480}, {320, 200}};
    for (const auto& s : sizes) {
      REQUIRE(dg_window_set_size(w, s[0], s[1]) == DG_ERR_OK);
      for (int i = 0; i < 4; ++i) {
        dg_wait_events(app, 5);
      }
      int x = 0, y = 0, rw = 0, rh = 0;
      REQUIRE(dg_node_get_rect(root, &x, &y, &rw, &rh) == DG_ERR_OK);
      CHECK(rw == s[0]);
      CHECK(rh == s[1]);
      REQUIRE(dg_node_get_rect(bar, &x, &y, &rw, &rh) == DG_ERR_OK);
      CHECK(y + rh == s[1]);
    }
    dg_app_destroy(app);
  }
}
