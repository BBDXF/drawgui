// ABI 0.21 dg_model: rows/columns/tree, per-view sort+filter, multi-attach, ITEMS, bench.
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <string>

#include <doctest/doctest.h>

#include "drawgui/abi/drawgui.h"
#include "drawgui/render/prop_ids.generated.h"
#include "dg_test_env.h"

namespace {

struct Env {
  dg_app_t* app = nullptr;
  dg_node_t* root = nullptr;
  Env() {
    dg::set_dummy_driver();
    app = dg_app_create(nullptr);
    REQUIRE(app != nullptr);
    dg_window_opts o{};
    o.size = sizeof(o);
    o.title = "m";
    o.width = 300;
    o.height = 300;
    dg_window_t* w = dg_window_create(app, &o);
    REQUIRE(w != nullptr);
    root = dg_node_create(app, DG_NODE_TYPE_BOX);
    REQUIRE(dg_window_set_root(w, root) == DG_ERR_OK);
  }
  Env(const Env&) = delete;
  Env& operator=(const Env&) = delete;
  ~Env() { dg_app_destroy(app); }
  dg_node_t* lazy() { return dg_create(root, DG_COMPONENT_LAZY, nullptr, nullptr, 0); }
};

std::uint64_t key_at(dg_model_t* m, dg_node_t* l, int i) {
  std::uint64_t k = 0;
  dg_model_key_at(m, l, i, &k);
  return k;
}

}  // namespace

TEST_SUITE("abi model") {
  TEST_CASE("rows, per-view sort/filter, multi-attach, selection by key") {
    Env e;
    const std::int32_t cols[] = {DG_MODEL_COL_TEXT, DG_MODEL_COL_NUMBER, DG_MODEL_COL_USER};
    dg_model_t* m = dg_model_create(cols, 3, 0);
    REQUIRE(m != nullptr);
    CHECK(dg_model_create(nullptr, 0, 0) == nullptr);
    dg_node_t* a = e.lazy();
    dg_node_t* b = e.lazy();
    REQUIRE(dg_model_attach(a, m) == DG_ERR_OK);
    REQUIRE(dg_model_attach(b, m) == DG_ERR_OK);
    const char* names[] = {"delta", "Alpha", "charlie", "bravo"};
    dg_model_batch(m, 1);
    for (std::uint64_t k = 1; k <= 4; ++k) {
      REQUIRE(dg_model_add(m, k, 0) == DG_ERR_OK);
      REQUIRE(dg_model_set_text(m, k, 0, names[k - 1]) == DG_ERR_OK);
      REQUIRE(dg_model_set_number(m, k, 1, static_cast<float>(10 - k)) == DG_ERR_OK);
      REQUIRE(dg_model_set_id(m, k, 2, 0x123456789abcdefULL + k) == DG_ERR_OK);
    }
    CHECK(dg_model_add(m, 1, 0) == DG_ERR_INVALID_ARGUMENT);
    CHECK(dg_model_add(m, 9, 77) == DG_ERR_NOT_FOUND);
    CHECK(dg_model_set_number(m, 1, 0, 1.0F) == DG_ERR_TYPE_MISMATCH);
    dg_model_batch(m, 0);
    CHECK(dg_model_count(m, a, 0) == 4);
    // USER values pass through exactly; not sortable
    std::uint64_t id = 0;
    CHECK(dg_model_get_id(m, 2, 2, &id) == DG_ERR_OK);
    CHECK(id == 0x123456789abcdefULL + 2);
    CHECK(dg_model_set_sort(m, a, 2, 0) == DG_ERR_INVALID_ARGUMENT);
    // per-view: a sorted by text, b natural
    CHECK(dg_model_set_sort(m, a, 0, 0) == DG_ERR_OK);
    CHECK(key_at(m, a, 0) == 2);  // Alpha (case-insensitive)
    CHECK(key_at(m, a, 3) == 1);  // delta
    CHECK(key_at(m, b, 0) == 1);
    CHECK(dg_model_set_sort(m, a, 1, 1) == DG_ERR_OK);  // number desc
    CHECK(key_at(m, a, 0) == 1);
    CHECK(dg_model_set_filter(m, b, "ar", nullptr, 0) == DG_ERR_OK);  // charlie only (not "Alpha": "lph")
    CHECK(dg_model_count(m, b, 0) == 1);
    CHECK(dg_model_count(m, a, 0) == 4);
    CHECK(dg_model_count(m, b, 1) == 4);
    // selection follows the key through a re-sort
    CHECK(dg_model_select_key(m, a, 3) == DG_ERR_OK);
    std::uint64_t sel = 0;
    dg_model_selected_key(m, a, &sel);
    CHECK(sel == 3);
    CHECK(dg_model_set_sort(m, a, 0, 1) == DG_ERR_OK);
    dg_model_selected_key(m, a, &sel);
    CHECK(sel == 3);
    // update of a filter column refreshes the other view's filter; remove refreshes all
    CHECK(dg_model_set_text(m, 1, 0, "arrow") == DG_ERR_OK);
    CHECK(dg_model_count(m, b, 0) == 2);
    CHECK(dg_model_remove(m, 3) == DG_ERR_OK);
    CHECK(dg_model_count(m, a, 0) == 3);
    CHECK(dg_model_count(m, b, 0) == 1);
    CHECK(dg_model_move(m, 4, 0, 0) == DG_ERR_OK);
    CHECK(dg_model_clear(m) == DG_ERR_OK);
    CHECK(dg_model_count(m, a, 0) == 0);
    CHECK(dg_model_destroy(m) == DG_ERR_OK);
  }

  TEST_CASE("tree mode: parent keys, subtree remove, move, cycles") {
    Env e;
    const std::int32_t cols[] = {DG_MODEL_COL_TEXT};
    dg_model_t* m = dg_model_create(cols, 1, DG_MODEL_TREE);
    dg_node_t* l = e.lazy();
    REQUIRE(dg_model_attach(l, m) == DG_ERR_OK);
    dg_model_add(m, 1, 0);
    dg_model_add(m, 2, 1);
    dg_model_add(m, 3, 2);
    dg_model_add(m, 4, 0);
    CHECK(dg_model_count(m, l, 0) == 2);  // collapsed
    dg_model_set_expanded(m, 1, 1);
    CHECK(dg_model_count(m, l, 0) == 3);
    dg_model_set_expanded(m, 2, 1);
    CHECK(dg_model_count(m, l, 0) == 4);
    CHECK(dg_model_move(m, 1, 3, -1) == DG_ERR_INVALID_ARGUMENT);
    CHECK(dg_model_move(m, 3, 4, 0) == DG_ERR_OK);
    CHECK(dg_model_remove(m, 1) == DG_ERR_OK);  // subtree 1,2
    CHECK(dg_model_count(m, l, 1) == 2);        // 4 and its child 3
    dg_model_destroy(m);
  }

  TEST_CASE("attach validation, ITEMS via model, row height, destroy order") {
    Env e;
    const std::int32_t only_user[] = {DG_MODEL_COL_USER};
    dg_model_t* m = dg_model_create(only_user, 1, 0);
    dg_node_t* l = e.lazy();
    CHECK(dg_model_attach(l, m) == DG_ERR_INVALID_ARGUMENT);  // nothing drawable
    dg_node_t* box = dg_create(e.root, DG_COMPONENT_BOX, nullptr, nullptr, 0);
    const std::int32_t t[] = {DG_MODEL_COL_TEXT};
    dg_model_t* m2 = dg_model_create(t, 1, 0);
    CHECK(dg_model_attach(box, m2) == DG_ERR_UNSUPPORTED);
    dg_value rh{};
    rh.size = sizeof(rh);
    rh.type = DG_VALUE_FLOAT;
    rh.number = 40.0F;
    dg_node_set_prop(l, DG_PROP_ROW_HEIGHT, &rh);
    CHECK(dg_model_attach(l, m2) == DG_ERR_OK);
    CHECK(dg_set_items(l, "a\n7\tb\nc") == DG_ERR_OK);  // replaces the model provider
    CHECK(dg_model_destroy(m2) == DG_ERR_OK);          // detached already: harmless
    CHECK(dg_model_destroy(m) == DG_ERR_OK);
    CHECK(dg_set_items(l, nullptr) == DG_ERR_OK);
    // model destroyed while attached
    dg_model_t* m3 = dg_model_create(t, 1, 0);
    dg_node_t* l2 = e.lazy();
    CHECK(dg_model_attach(l2, m3) == DG_ERR_OK);
    CHECK(dg_model_destroy(m3) == DG_ERR_OK);
    CHECK(dg_node_remove(l2) == DG_ERR_OK);  // slot teardown frees the provider
  }

  TEST_CASE("bench: 20k rows sort + filter") {
    Env e;
    const std::int32_t cols[] = {DG_MODEL_COL_TEXT, DG_MODEL_COL_TEXT, DG_MODEL_COL_NUMBER};
    dg_model_t* m = dg_model_create(cols, 3, 0);
    dg_node_t* l = e.lazy();
    REQUIRE(dg_model_attach(l, m) == DG_ERR_OK);
    using clk = std::chrono::steady_clock;
    const auto ms = [](clk::time_point a) {
      return std::chrono::duration<double, std::milli>(clk::now() - a).count();
    };
    auto t0 = clk::now();
    dg_model_batch(m, 1);
    std::uint32_t seed = 12345;
    for (std::uint64_t k = 1; k <= 20000; ++k) {
      seed = seed * 1664525U + 1013904223U;
      dg_model_add(m, k, 0);
      dg_model_set_text(m, k, 0, ("Title " + std::to_string(seed % 100000)).c_str());
      dg_model_set_text(m, k, 1, ("Artist " + std::to_string(seed % 777)).c_str());
      dg_model_set_number(m, k, 2, static_cast<float>(seed % 500));
    }
    dg_model_batch(m, 0);
    const double load = ms(t0);
    t0 = clk::now();
    dg_model_set_sort(m, l, 0, 0);
    const double sort = ms(t0);
    t0 = clk::now();
    dg_model_set_filter(m, l, "artist 7", nullptr, 0);
    const double filter = ms(t0);
    t0 = clk::now();
    dg_model_set_text(m, 5, 2 - 2, "zzz");
    const double upd = ms(t0);
    std::printf("[bench] 20k rows: load %.1f ms, sort(text) %.1f ms, filter %.1f ms, 1 update %.1f ms (filtered=%d)\n",
                load, sort, filter, upd, dg_model_count(m, l, 0));
    CHECK(dg_model_count(m, l, 1) == 20000);
    dg_model_destroy(m);
  }
}
