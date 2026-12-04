// A3: lazy container visible range / scroll_to_row, keyed selection, row state
// classes (:selected on the row root), ROW_RELEASED and stale-handle rejection.

#include <cstdint>
#include <vector>

#include <doctest/doctest.h>

#include "drawgui/abi/drawgui.h"
#include "legacy_abi.h"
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

struct Fx {
  dg_app_t* app = nullptr;
  dg_window_t* window = nullptr;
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
    list = dg_node_create(app, DG_NODE_TYPE_LIST);
    REQUIRE(dg_window_set_root(window, list) == DG_ERR_OK);
    const dg_value w = length(400);
    const dg_value h = length(100);
    REQUIRE(dg_node_set_prop(list, DG_PROP_WIDTH, &w) == DG_ERR_OK);
    REQUIRE(dg_node_set_prop(list, DG_PROP_HEIGHT, &h) == DG_ERR_OK);
    REQUIRE(dg_lazy_set(list, 20, 100, &provider, nullptr) == DG_ERR_OK);
    pump();
  }
  Fx(const Fx&) = delete;
  Fx& operator=(const Fx&) = delete;
  ~Fx() { dg_app_destroy(app); }

  static int32_t provider(dg_node_t* /*list*/, int32_t row, dg_node_t* root, int32_t /*built*/,
                          void* /*user*/) {
    if (root == nullptr) return 0;
    (void)dg_node_set_class(root, "row");
    (void)dg_node_set_user_data(root, static_cast<std::uint64_t>(row) + 1);
    return 0;
  }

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

}  // namespace

TEST_CASE("lazy A3: visible range and scroll_to_row") {
  Fx fx;
  int32_t first = -2;
  int32_t last = -2;
  REQUIRE(dg_lazy_get_range(fx.list, &first, &last) == DG_ERR_OK);
  CHECK(first == 0);
  CHECK(last >= 3);
  CHECK(last <= 5);
  CHECK(dg_lazy_scroll_to_row(fx.list, 50, 1) == DG_ERR_OK);
  fx.pump();
  REQUIRE(dg_lazy_get_range(fx.list, &first, &last) == DG_ERR_OK);
  CHECK(first == 50);
  CHECK(dg_lazy_scroll_to_row(fx.list, 99, 3) == DG_ERR_OK);
  fx.pump();
  REQUIRE(dg_lazy_get_range(fx.list, &first, &last) == DG_ERR_OK);
  CHECK(last == 99);
  int32_t x = 0;
  int32_t y = 0;
  REQUIRE(dg_node_get_scroll_offset(fx.list, &x, &y) == DG_ERR_OK);
  CHECK(y > 0);
  CHECK(dg_lazy_scroll_to_row(fx.list, 100, 0) == DG_ERR_VALUE_OUT_OF_RANGE);
  CHECK(dg_lazy_scroll_to_row(fx.list, 0, 9) == DG_ERR_VALUE_OUT_OF_RANGE);
}

TEST_CASE("lazy A3: keyed selection follows rows") {
  Fx fx;
  std::vector<std::uint64_t> keys(100);
  for (std::size_t i = 0; i < keys.size(); ++i) keys[i] = 1000 + i;
  REQUIRE(dg_lazy_set_keys(fx.list, keys.data(), 100) == DG_ERR_OK);
  REQUIRE(dg_list_set_selected(fx.list, 10) == DG_ERR_OK);
  REQUIRE(dg_lazy_insert(fx.list, 0, 2) == DG_ERR_OK);
  CHECK(dg_list_get_selected(fx.list) == 12);
  REQUIRE(dg_lazy_remove(fx.list, 0, 1) == DG_ERR_OK);
  CHECK(dg_list_get_selected(fx.list) == 11);
  REQUIRE(dg_lazy_move(fx.list, 11, 1, 0) == DG_ERR_OK);
  CHECK(dg_list_get_selected(fx.list) == 0);
}

TEST_CASE("lazy A3: selected row root carries :selected") {
  Fx fx;
  dg_node_t* root = dg_lazy_row_root(fx.list, 2, nullptr);
  REQUIRE(root != nullptr);
  int32_t x = 0, y = 0, w = 0, h = 0;
  REQUIRE(dg_node_get_rect(root, &x, &y, &w, &h) == DG_ERR_OK);
  CHECK(h == 20);
  REQUIRE(dg_list_set_selected(fx.list, 2) == DG_ERR_OK);
  fx.pump();
  root = dg_lazy_row_root(fx.list, 2, nullptr);
  REQUIRE(root != nullptr);
  REQUIRE(dg_node_get_rect(root, &x, &y, &w, &h) == DG_ERR_OK);
  CHECK(h == 33);
  REQUIRE(dg_list_set_selected(fx.list, -1) == DG_ERR_OK);
  fx.pump();
  root = dg_lazy_row_root(fx.list, 2, nullptr);
  REQUIRE(root != nullptr);
  REQUIRE(dg_node_get_rect(root, &x, &y, &w, &h) == DG_ERR_OK);
  CHECK(h == 20);
}

TEST_CASE("lazy A3: trimmed rows raise ROW_RELEASED and stale handles die") {
  Fx fx;
  dg_node_t* old_root = dg_lazy_row_root(fx.list, 0, nullptr);
  REQUIRE(old_root != nullptr);
  std::uint64_t data = 0;
  REQUIRE(dg_node_get_user_data(old_root, &data) == DG_ERR_OK);
  CHECK(data == 1);
  // Re-setting the provider drops every row root; the slots are recycled.
  REQUIRE(dg_lazy_set(fx.list, 20, 100, &Fx::provider, nullptr) == DG_ERR_OK);
  fx.pump();
  CHECK(fx.released > 0);
  CHECK(dg_node_get_user_data(old_root, &data) == DG_ERR_INVALID_HANDLE);
  dg_node_t* fresh = dg_lazy_row_root(fx.list, 0, nullptr);
  REQUIRE(fresh != nullptr);
  CHECK(fresh != old_root);
  CHECK(dg_node_get_user_data(fresh, &data) == DG_ERR_OK);
}

TEST_CASE("lazy A3: scroll_to_row before first layout is safe and applied after layout") {
  dg::set_dummy_driver();
  dg_app_t* app = dg_app_create(nullptr);
  REQUIRE(app != nullptr);
  REQUIRE(dg_app_add_font(app, DG_TEST_FONT_DIR, "DgTest Latin") == DG_ERR_OK);
  REQUIRE(dg_app_load_stylesheet(app, ".row { height: 20px; }", DG_STYLE_LAYER_APP) == DG_ERR_OK);
  dg_window_opts opts{};
  opts.size = sizeof(opts);
  opts.title = "lazy early";
  opts.width = 400;
  opts.height = 120;
  dg_window_t* window = dg_window_create(app, &opts);
  REQUIRE(window != nullptr);
  dg_node_t* list = dg_node_create(app, DG_NODE_TYPE_LIST);
  REQUIRE(dg_window_set_root(window, list) == DG_ERR_OK);
  const dg_value w = length(400);
  const dg_value h = length(100);
  REQUIRE(dg_node_set_prop(list, DG_PROP_WIDTH, &w) == DG_ERR_OK);
  REQUIRE(dg_node_set_prop(list, DG_PROP_HEIGHT, &h) == DG_ERR_OK);
  REQUIRE(dg_lazy_set(list, 20, 100, &Fx::provider, nullptr) == DG_ERR_OK);
  // Laid out at height 0 (pool empty) and also not laid out yet: must not crash.
  for (int i = 0; i < 2; ++i) {
    REQUIRE(dg_wait_events(app, 0) >= 0);
    dg_event ev[64];
    (void)dg_poll_events(app, ev, 64);
  }
  for (int a = 0; a < 4; ++a) {
    CHECK(dg_lazy_scroll_to_row(list, 99, a) == DG_ERR_OK);
    CHECK(dg_lazy_scroll_to_row(list, 0, a) == DG_ERR_OK);
  }
  CHECK(dg_lazy_scroll_to_row(list, 50, 1) == DG_ERR_OK);
  for (int i = 0; i < 4; ++i) {
    REQUIRE(dg_wait_events(app, 0) >= 0);
    dg_event events[64];
    (void)dg_poll_events(app, events, 64);
  }
  int32_t first = -2;
  int32_t last = -2;
  REQUIRE(dg_lazy_get_range(list, &first, &last) == DG_ERR_OK);
  CHECK(first == 50);
  dg_app_destroy(app);
}

TEST_CASE("lazy A3: scroll_to_row on a list added after the last layout") {
  Fx fx;
  dg_node_t* root = dg_node_create(fx.app, DG_NODE_TYPE_BOX);
  REQUIRE(root != nullptr);
  dg_window_opts opts{};
  opts.size = sizeof(opts);
  opts.title = "late";
  opts.width = 300;
  opts.height = 100;
  dg_window_t* w2 = dg_window_create(fx.app, &opts);
  REQUIRE(w2 != nullptr);
  REQUIRE(dg_window_set_root(w2, root) == DG_ERR_OK);
  fx.pump();
  dg_node_t* late = dg_node_create(fx.app, DG_NODE_TYPE_LIST);
  REQUIRE(dg_node_insert_before(root, late, nullptr) == DG_ERR_OK);
  REQUIRE(dg_lazy_set(late, 20, 100, &Fx::provider, nullptr) == DG_ERR_OK);
  int32_t first = -2;
  int32_t last = -2;
  CHECK(dg_lazy_get_range(late, &first, &last) == DG_ERR_OK);
  CHECK(dg_lazy_scroll_to_row(late, 40, 1) == DG_ERR_OK);
  fx.pump(4);
  REQUIRE(dg_lazy_get_range(late, &first, &last) == DG_ERR_OK);
  CHECK(first == 40);
}

TEST_CASE("lazy A3: scroll_to_row/get_range on pending or zero-size lists never crash") {
  Fx fx;
  dg_node_t* pending = dg_node_create(fx.app, DG_NODE_TYPE_LIST);
  REQUIRE(pending != nullptr);
  int32_t first = 0;
  int32_t last = 0;
  (void)dg_lazy_set(pending, 20, 100, &Fx::provider, nullptr);
  (void)dg_lazy_scroll_to_row(pending, 5, 1);
  (void)dg_lazy_get_range(pending, &first, &last);
  // Zero-size list, count 0 and count > 0, in a laid-out window.
  dg_node_t* root = dg_node_create(fx.app, DG_NODE_TYPE_BOX);
  dg_window_opts opts{};
  opts.size = sizeof(opts);
  opts.title = "zero";
  opts.width = 100;
  opts.height = 100;
  dg_window_t* w2 = dg_window_create(fx.app, &opts);
  REQUIRE(dg_window_set_root(w2, root) == DG_ERR_OK);
  dg_node_t* l = dg_node_create(fx.app, DG_NODE_TYPE_LIST);
  REQUIRE(dg_node_insert_before(root, l, nullptr) == DG_ERR_OK);
  const dg_value zero = length(0);
  (void)dg_node_set_prop(l, DG_PROP_HEIGHT, &zero);
  (void)dg_node_set_prop(l, DG_PROP_WIDTH, &zero);
  REQUIRE(dg_lazy_set(l, 20, 0, &Fx::provider, nullptr) == DG_ERR_OK);
  (void)dg_lazy_scroll_to_row(l, 0, 1);
  REQUIRE(dg_lazy_set_count(l, 100) == DG_ERR_OK);
  CHECK(dg_lazy_scroll_to_row(l, 99, 3) == DG_ERR_OK);
  fx.pump(3);
  CHECK(dg_lazy_scroll_to_row(l, 50, 2) == DG_ERR_OK);
  fx.pump(3);
}

namespace {
dg_app_t* g_build_app = nullptr;
int32_t building_provider(dg_node_t* /*list*/, int32_t row, dg_node_t* root, int32_t built, void*) {
  if (root == nullptr) return 0;
  if (built < 0) {
    dg_node_t* label = dg_node_create(g_build_app, DG_NODE_TYPE_LABEL);
    if (label != nullptr) (void)dg_node_insert_before(root, label, nullptr);
    (void)dg_node_set_class(root, "row");
  }
  (void)row;
  return 0;
}
}  // namespace

TEST_CASE("lazy A3: scroll_to_row with a building provider on an unlaid / zero-height list") {
  Fx fx;
  g_build_app = fx.app;
  dg_node_t* root = dg_node_create(fx.app, DG_NODE_TYPE_BOX);
  dg_window_opts opts{};
  opts.size = sizeof(opts);
  opts.title = "build";
  opts.width = 100;
  opts.height = 100;
  dg_window_t* w2 = dg_window_create(fx.app, &opts);
  REQUIRE(dg_window_set_root(w2, root) == DG_ERR_OK);
  dg_node_t* l = dg_node_create(fx.app, DG_NODE_TYPE_LIST);
  REQUIRE(dg_node_insert_before(root, l, nullptr) == DG_ERR_OK);
  const dg_value zero = length(0);
  (void)dg_node_set_prop(l, DG_PROP_HEIGHT, &zero);
  REQUIRE(dg_lazy_set(l, 20, 100, &building_provider, nullptr) == DG_ERR_OK);
  CHECK(dg_lazy_scroll_to_row(l, 60, 1) == DG_ERR_OK);
  CHECK(dg_lazy_scroll_to_row(l, 99, 3) == DG_ERR_OK);
  fx.pump(3);
  // The pending target (row 99, end) is applied once the list gets a viewport.
  const dg_value tall = length(100);
  REQUIRE(dg_node_set_prop(l, DG_PROP_HEIGHT, &tall) == DG_ERR_OK);
  fx.pump(4);
  int32_t first = -2;
  int32_t last = -2;
  REQUIRE(dg_lazy_get_range(l, &first, &last) == DG_ERR_OK);
  CHECK(last == 99);
  CHECK(dg_lazy_scroll_to_row(l, 10, 1) == DG_ERR_OK);
  fx.pump(3);
}
