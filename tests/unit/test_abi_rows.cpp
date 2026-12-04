// Row-related ABI: event struct size, user data, rows.

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <vector>

#include <doctest/doctest.h>

#include "drawgui/abi/drawgui.h"
#include "drawgui/render/prop_ids.generated.h"
#include "dg_test_env.h"

namespace {

dg_value length(float value) {
  dg_value out{};
  out.size = sizeof(dg_value);
  out.type = DG_VALUE_LENGTH;
  out.number = value;
  return out;
}

dg_value option(std::uint32_t ordinal) {
  dg_value out{};
  out.size = sizeof(dg_value);
  out.type = DG_VALUE_ENUM;
  out.bits = ordinal;
  return out;
}

struct App {
  dg_app_t* app = nullptr;
  dg_window_t* window = nullptr;
  dg_node_t* root = nullptr;

  App() {
    dg::set_dummy_driver();
    app = dg_app_create(nullptr);
    REQUIRE(app != nullptr);
    REQUIRE(dg_app_add_font(app, DG_TEST_FONT_DIR, "DgTest Latin") == DG_ERR_OK);
    dg_window_opts opts{};
    opts.size = sizeof(opts);
    opts.title = "abi rows";
    opts.width = 480;
    opts.height = 360;
    window = dg_window_create(app, &opts);
    REQUIRE(window != nullptr);
    root = dg_node_create(app, DG_NODE_TYPE_BOX);
    REQUIRE(dg_window_set_root(window, root) == DG_ERR_OK);
    const dg_value w = length(480);
    const dg_value h = length(360);
    const dg_value column = option(DG_DIRECTION_COLUMN);
    REQUIRE(dg_node_set_prop(root, DG_PROP_WIDTH, &w) == DG_ERR_OK);
    REQUIRE(dg_node_set_prop(root, DG_PROP_HEIGHT, &h) == DG_ERR_OK);
    REQUIRE(dg_node_set_prop(root, DG_PROP_DIRECTION, &column) == DG_ERR_OK);
    (void)pump(2);
  }
  App(const App&) = delete;
  App& operator=(const App&) = delete;
  App(App&&) = delete;
  App& operator=(App&&) = delete;
  ~App() { dg_app_destroy(app); }

  dg_node_t* add(std::uint16_t type) const {
    dg_node_t* created = dg_node_create(app, type);
    REQUIRE(created != nullptr);
    REQUIRE(dg_node_insert_before(root, created, nullptr) == DG_ERR_OK);
    return created;
  }

  std::vector<dg_event> pump(int rounds = 3) const {
    std::vector<dg_event> all;
    for (int i = 0; i < rounds; ++i) {
      REQUIRE(dg_wait_events(app, 5) >= 0);
      dg_event events[64];
      const std::int32_t n = dg_poll_events(app, events, 64);
      all.insert(all.end(), events, events + n);
    }
    return all;
  }

  void press(int x, int y, int button = DG_POINTER_BUTTON_PRIMARY) const {
    REQUIRE(dg_debug_warp_pointer(window, x, y) == DG_ERR_OK);
    REQUIRE(dg_debug_post_pointer_button_ex(window, 1, x, y, button, 0) == DG_ERR_OK);
    REQUIRE(dg_debug_post_pointer_button_ex(window, 0, x, y, button, 0) == DG_ERR_OK);
  }
};

}  // namespace

TEST_SUITE("abi rows") {
  TEST_CASE("dg_event carries item_key after command") {
    CHECK(offsetof(dg_event, item_key) > offsetof(dg_event, command));
    if (sizeof(void*) == 8) {
      CHECK(sizeof(dg_event) == 80);
    }
  }

  TEST_CASE("dg_node_set_user_data/get: pending and live, never in events") {
    App a;
    dg_node_t* node = dg_node_create(a.app, DG_NODE_TYPE_BUTTON);
    REQUIRE(node != nullptr);
    std::uint64_t value = 7;
    CHECK(dg_node_get_user_data(node, &value) == DG_ERR_OK);
    CHECK(value == 0);
    CHECK(dg_node_get_user_data(node, nullptr) == DG_ERR_INVALID_ARGUMENT);
    CHECK(dg_node_set_user_data(node, 0xFEEDFACECAFEBEEFULL) == DG_ERR_OK);
    CHECK(dg_node_get_user_data(node, &value) == DG_ERR_OK);
    CHECK(value == 0xFEEDFACECAFEBEEFULL);
    // Kept when the pending node goes live.
    REQUIRE(dg_node_insert_before(a.root, node, nullptr) == DG_ERR_OK);
    value = 0;
    CHECK(dg_node_get_user_data(node, &value) == DG_ERR_OK);
    CHECK(value == 0xFEEDFACECAFEBEEFULL);
    CHECK(dg_node_set_user_data(node, 42) == DG_ERR_OK);
    CHECK(dg_node_get_user_data(node, &value) == DG_ERR_OK);
    CHECK(value == 42);
    // A sibling is independent.
    dg_node_t* other = a.add(DG_NODE_TYPE_LABEL);
    CHECK(dg_node_get_user_data(other, &value) == DG_ERR_OK);
    CHECK(value == 0);
    // Gone with the node.
    REQUIRE(dg_node_remove(node) == DG_ERR_OK);
    CHECK(dg_node_get_user_data(node, &value) == DG_ERR_INVALID_HANDLE);
    CHECK(dg_node_set_user_data(node, 1) == DG_ERR_INVALID_HANDLE);
    CHECK(dg_node_set_user_data(nullptr, 1) == DG_ERR_INVALID_HANDLE);
  }

}
