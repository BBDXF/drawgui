// A3: lazy list (DG_COMPONENT_LIST + dg_set_provider) visible range / SCROLL_TO, row state
// classes (:selected on the row root), ROW_RELEASED and stale-handle rejection.

#include <cstdint>
#include <string>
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

int32_t select_row(dg_node_t* list, int row) {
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

TEST_CASE("lazy A3: selected row root carries :selected") {
  Fx fx;
  dg_node_t* root = dg_component_part(fx.list, "row:2");
  REQUIRE(root != nullptr);
  int32_t x = 0, y = 0, w = 0, h = 0;
  REQUIRE(dg_node_get_rect(root, &x, &y, &w, &h) == DG_ERR_OK);
  CHECK(h == 20);
  REQUIRE(select_row(fx.list, 2) == DG_ERR_OK);
  fx.pump();
  root = dg_component_part(fx.list, "row:2");
  REQUIRE(root != nullptr);
  REQUIRE(dg_node_get_rect(root, &x, &y, &w, &h) == DG_ERR_OK);
  CHECK(h == 33);
  REQUIRE(select_row(fx.list, 3) == DG_ERR_OK);
  fx.pump();
  root = dg_component_part(fx.list, "row:2");
  REQUIRE(root != nullptr);
  REQUIRE(dg_node_get_rect(root, &x, &y, &w, &h) == DG_ERR_OK);
  CHECK(h == 20);
}

TEST_CASE("lazy A3: trimmed rows raise ROW_RELEASED and stale handles die") {
  Fx fx;
  dg_node_t* old_root = dg_component_part(fx.list, "row:0");
  REQUIRE(old_root != nullptr);
  std::uint64_t data = 0;
  REQUIRE(dg_node_get_user_data(old_root, &data) == DG_ERR_OK);
  CHECK(data == 1);
  // Re-setting the provider drops every row root; the slots are recycled.
  REQUIRE(dg_set_provider(fx.list, &provider, nullptr) == DG_ERR_OK);
  fx.pump();
  CHECK(fx.released > 0);
  CHECK(dg_node_get_user_data(old_root, &data) == DG_ERR_INVALID_HANDLE);
  dg_node_t* fresh = dg_component_part(fx.list, "row:0");
  REQUIRE(fresh != nullptr);
  CHECK(fresh != old_root);
  CHECK(dg_node_get_user_data(fresh, &data) == DG_ERR_OK);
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
uint64_t building_provider(dg_node_t* /*list*/, int32_t op, int32_t /*row*/, dg_node_t* root,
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

TEST_CASE("lazy A3: scroll_to with a building provider on an unlaid / zero-height list") {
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
  dg_node_t* l = dg_create(root, DG_COMPONENT_LIST, nullptr, nullptr, 0);
  REQUIRE(l != nullptr);
  const dg_value zero = length(0);
  (void)dg_node_set_prop(l, DG_PROP_HEIGHT, &zero);
  REQUIRE(dg_set_provider(l, &building_provider, nullptr) == DG_ERR_OK);
  CHECK(scroll_to(l, 60, 1) == DG_ERR_OK);
  CHECK(scroll_to(l, 99, 3) == DG_ERR_OK);
  fx.pump(3);
  // The pending target (row 99, end) is applied once the list gets a viewport.
  const dg_value tall = length(100);
  REQUIRE(dg_node_set_prop(l, DG_PROP_HEIGHT, &tall) == DG_ERR_OK);
  fx.pump(4);
  int32_t first = -2;
  int32_t last = -2;
  range(l, 100, &first, &last);
  CHECK(last == 99);
  CHECK(scroll_to(l, 10, 1) == DG_ERR_OK);
  fx.pump(3);
}
