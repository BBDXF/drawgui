// ABI 0.25 LIST / TREE / GRID kinds; injected key + pointer events.
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <chrono>
#include <string>
#include <vector>

#include <doctest/doctest.h>

#include "drawgui/abi/drawgui.h"
#include "legacy_abi.h"
#include "drawgui/render/prop_ids.generated.h"
#include "dg_test_env.h"

namespace {

struct Env {
  dg_app_t* app = nullptr;
  dg_window_t* win = nullptr;
  dg_node_t* root = nullptr;
  Env() {
    dg::set_dummy_driver();
    app = dg_app_create(nullptr);
    REQUIRE(app != nullptr);
    dg_window_opts o{};
    o.size = sizeof(o);
    o.title = "t";
    o.width = 400;
    o.height = 300;
    win = dg_window_create(app, &o);
    REQUIRE(win != nullptr);
    root = dg_node_create(app, DG_NODE_TYPE_BOX);
    REQUIRE(dg_window_set_root(win, root) == DG_ERR_OK);
    dg_value v{};
    v.size = sizeof v;
    v.type = DG_VALUE_ENUM;
    v.bits = DG_DIRECTION_COLUMN;
    dg_node_set_prop(root, DG_PROP_DIRECTION, &v);
    dg_value rw{}, rh{};
    rw.size = rh.size = sizeof rw;
    rw.type = rh.type = DG_VALUE_LENGTH;
    rw.bits = rh.bits = DG_LENGTH_UNIT_PX;
    rw.number = 400;
    rh.number = 300;
    dg_node_set_prop(root, DG_PROP_WIDTH, &rw);
    dg_node_set_prop(root, DG_PROP_HEIGHT, &rh);
    (void)pump();
  }
  Env(const Env&) = delete;
  Env& operator=(const Env&) = delete;
  ~Env() { dg_app_destroy(app); }
  std::vector<dg_event> pump(int rounds = 3) {
    std::vector<dg_event> all;
    for (int i = 0; i < rounds; ++i) {
      REQUIRE(dg_wait_events(app, 5) >= 0);
      dg_event ev[64];
      const std::int32_t n = dg_poll_events(app, ev, 64);
      all.insert(all.end(), ev, ev + n);
    }
    return all;
  }
  void key(const char* k) {
    REQUIRE(dg_debug_post_key(win, 1, k) == DG_ERR_OK);
    REQUIRE(dg_debug_post_key(win, 0, k) == DG_ERR_OK);
  }
};

dg_value f(double x) {
  dg_value v{};
  v.size = sizeof v;
  v.type = DG_VALUE_FLOAT;
  v.number = static_cast<float>(x);
  return v;
}
dg_value px(double x) {
  dg_value v{};
  v.size = sizeof v;
  v.type = DG_VALUE_LENGTH;
  v.number = static_cast<float>(x);
  v.bits = DG_LENGTH_UNIT_PX;
  return v;
}
void size(Env& e, dg_node_t* n, double w, double h) {  // after one pump: a list resets its box when it goes live
  (void)e.pump();
  dg_value a = px(w), b = px(h);
  dg_node_set_prop(n, DG_PROP_WIDTH, &a);
  dg_node_set_prop(n, DG_PROP_HEIGHT, &b);
  (void)e.pump();
}
std::string expanded_keys(dg_node_t* n) {
  std::uint32_t len = 0;
  REQUIRE(dg_node_get_prop_text(n, DG_PROP_EXPANDED_KEYS, nullptr, 0, &len) == DG_ERR_OK);
  std::string s(len, '\0');
  REQUIRE(dg_node_get_prop_text(n, DG_PROP_EXPANDED_KEYS, s.data(), len, &len) == DG_ERR_OK);
  return s;
}
int prop(dg_node_t* n, int id) {
  dg_value v{};
  v.size = sizeof(v);
  if (dg_node_get_prop(n, id, &v) != DG_ERR_OK) return -999;
  return v.type == DG_VALUE_BOOL ? static_cast<int>(v.bits) : static_cast<int>(v.number);
}
int setp(dg_node_t* n, int id, double x) {
  dg_value v{};
  v.size = sizeof(v);
  v.type = DG_VALUE_FLOAT;
  v.number = static_cast<float>(x);
  return dg_node_set_prop(n, static_cast<std::uint16_t>(id), &v);
}
std::vector<dg_event> of(const std::vector<dg_event>& ev, std::uint32_t kind, dg_node_t* n) {
  std::vector<dg_event> o;
  for (const auto& e : ev) if (e.kind == kind && e.node == n) o.push_back(e);
  return o;
}
void click(Env& e, int x, int y) {
  REQUIRE(dg_debug_warp_pointer(e.win, x, y) == DG_ERR_OK);
  REQUIRE(dg_debug_post_pointer_button(e.win, 1, x, y) == DG_ERR_OK);
  REQUIRE(dg_debug_post_pointer_button(e.win, 0, x, y) == DG_ERR_OK);
}

}  // namespace

TEST_SUITE("abi collections") {
  TEST_CASE("tree: Left/Right + chevron click toggle rows, selection by key survives") {
    Env e;
    const std::int32_t cols[1] = {DG_MODEL_COL_TEXT};
    dg_model_t* m = dg_model_create(cols, 1, DG_MODEL_TREE);
    REQUIRE(m != nullptr);
    dg_model_batch(m, 1);
    for (std::uint64_t k : {1ULL, 2ULL}) { dg_model_add(m, k, 0); dg_model_set_text(m, k, 0, k == 1 ? "A" : "B"); }
    for (std::uint64_t k : {11ULL, 12ULL}) { dg_model_add(m, k, 1); dg_model_set_text(m, k, 0, "child"); }
    dg_model_batch(m, 0);
    dg_node_t* t = dg_create(e.root, DG_COMPONENT_TREE, nullptr, nullptr, 0);
    REQUIRE(t != nullptr);
    size(e, t, 300, 200);
    REQUIRE(dg_model_attach(t, m) == DG_ERR_OK);
    dg_model_t* flat = nullptr;
    {  // a flat model is rejected by a tree
      const std::int32_t c1[1] = {DG_MODEL_COL_TEXT};
      flat = dg_model_create(c1, 1, 0);
      dg_node_t* t2 = dg_create(e.root, DG_COMPONENT_TREE, nullptr, nullptr, 0);
      CHECK(dg_model_attach(t2, flat) == DG_ERR_INVALID_ARGUMENT);
    }
    (void)e.pump();
    CHECK(dg_model_count(m, t, 0) == 2);
    dg_value k1 = f(1);
    REQUIRE(dg_call(t, DG_METHOD_SELECT, &k1, 1, nullptr) == DG_ERR_OK);
    (void)e.pump();
    REQUIRE(dg_call(t, DG_METHOD_FOCUS, nullptr, 0, nullptr) == DG_ERR_OK);
    e.key("Right");
    auto ev = e.pump();
    auto tg = of(ev, DG_EVENT_TOGGLE, t);
    REQUIRE(tg.size() == 1);
    CHECK(tg[0].key == 1);
    CHECK(tg[0].value == 1.0);
    CHECK(dg_model_count(m, t, 0) == 4);
    CHECK(expanded_keys(t).find("1") != std::string::npos);
    std::uint64_t sel = 0;
    dg_model_selected_key(m, t, &sel);
    CHECK(sel == 1);  // by key
    e.key("Right");  // already expanded: moves to the first child
    (void)e.pump();
    dg_model_selected_key(m, t, &sel);
    CHECK(sel == 11);
    e.key("Left");  // collapsed child: select the parent
    (void)e.pump();
    dg_model_selected_key(m, t, &sel);
    CHECK(sel == 1);
    e.key("Left");
    ev = e.pump();
    tg = of(ev, DG_EVENT_TOGGLE, t);
    REQUIRE(tg.size() == 1);
    CHECK(tg[0].value == 0.0);
    CHECK(dg_model_count(m, t, 0) == 2);
    // chevron click on row 0 (x of the chevron: the indent is 0 px wide, the chevron 18 px)
    std::int32_t built = 0;
    dg_node_t* root = dg_lazy_row_root(t, 0, &built);
    REQUIRE(root != nullptr);
    std::int32_t x = 0, y = 0, w = 0, h = 0;
    REQUIRE(dg_node_get_rect(root, &x, &y, &w, &h) == DG_ERR_OK);
    click(e, x + 9, y + 8);
    ev = e.pump();
    tg = of(ev, DG_EVENT_TOGGLE, t);
    REQUIRE(tg.size() == 1);
    CHECK(tg[0].key == 1);
    CHECK(tg[0].value == 1.0);
    CHECK(dg_model_count(m, t, 0) == 4);
    // methods + EXPANDED_KEYS option
    dg_value k2 = f(2);
    CHECK(dg_call(t, DG_METHOD_COLLAPSE, &k1, 1, nullptr) == DG_ERR_OK);
    CHECK(dg_node_set_text(t, DG_PROP_EXPANDED_KEYS, "1,2", 3) == DG_ERR_OK);
    CHECK(expanded_keys(t) == "1");  // 2 has no children: stays collapsed
    CHECK(prop(t, DG_PROP_LAZY) == 0);
    CHECK(setp(t, DG_PROP_COLUMNS, 3) == DG_ERR_UNSUPPORTED);  // grid prop on a tree
    CHECK(setp(t, DG_PROP_COUNT, 3) == DG_ERR_UNSUPPORTED);    // read only
    CHECK(dg_prop_by_name("expanded_keys") == DG_PROP_EXPANDED_KEYS);
    CHECK(std::string(dg_prop_name(DG_PROP_COLUMNS)) == "columns");
    CHECK(dg_prop_type(DG_PROP_LAZY) == DG_VALUE_BOOL);
    CHECK(dg_component_supports(DG_COMPONENT_TREE, DG_MEMBER_PROP, DG_PROP_EXPANDED_KEYS) == 1);
    CHECK(dg_component_supports(DG_COMPONENT_GRID, DG_MEMBER_PROP, DG_PROP_EXPANDED_KEYS) == 0);
    (void)k2;
    dg_model_destroy(flat);
  }

  TEST_CASE("tree: lazy children via the TOGGLE event") {
    Env e;
    const std::int32_t cols[1] = {DG_MODEL_COL_TEXT};
    dg_model_t* m = dg_model_create(cols, 1, DG_MODEL_TREE);
    dg_model_add(m, 1, 0);
    dg_model_set_text(m, 1, 0, "dir");
    dg_node_t* t = dg_create(e.root, DG_COMPONENT_TREE, nullptr, nullptr, 0);
    size(e, t, 300, 200);
    REQUIRE(dg_model_attach(t, m) == DG_ERR_OK);
    { dg_value lz{}; lz.size = sizeof(lz); lz.type = DG_VALUE_BOOL; lz.bits = 1; REQUIRE(dg_node_set_prop(t, DG_PROP_LAZY, &lz) == DG_ERR_OK); }
    (void)e.pump();
    dg_value k1 = f(1);
    CHECK(dg_call(t, DG_METHOD_EXPAND, &k1, 1, nullptr) == DG_ERR_OK);
    auto tg = of(e.pump(), DG_EVENT_TOGGLE, t);
    REQUIRE(tg.size() == 1);
    CHECK(dg_model_count(m, t, 0) == 1);  // host has not added children yet
    dg_model_add(m, 5, 1);
    dg_model_set_text(m, 5, 0, "file");
    CHECK(dg_model_count(m, t, 0) == 2);
    dg_model_destroy(m);
  }

  TEST_CASE("grid: auto columns, 2D keys, click, scroll_to(key), ACTIVATE") {
    Env e;
    const std::int32_t cols[1] = {DG_MODEL_COL_TEXT};
    dg_model_t* m = dg_model_create(cols, 1, 0);
    dg_model_batch(m, 1);
    for (std::uint64_t k = 1; k <= 100; ++k) { dg_model_add(m, k, 0); dg_model_set_text(m, k, 0, "cell"); }
    dg_model_batch(m, 0);
    dg_node_t* g = dg_create(e.root, DG_COMPONENT_GRID, nullptr, nullptr, 0);
    REQUIRE(g != nullptr);
    size(e, g, 400, 200);
    REQUIRE(setp(g, DG_PROP_CELL_WIDTH, 100) == DG_ERR_OK);
    REQUIRE(setp(g, DG_PROP_CELL_HEIGHT, 50) == DG_ERR_OK);
    REQUIRE(dg_model_attach(g, m) == DG_ERR_OK);
    (void)e.pump();
    CHECK(prop(g, DG_PROP_COLUMNS) == 4);
    CHECK(prop(g, DG_PROP_COUNT) == 100);
    REQUIRE(dg_call(g, DG_METHOD_FOCUS, nullptr, 0, nullptr) == DG_ERR_OK);
    e.key("Right");  // nothing selected: selects the first cell
    auto ev = e.pump();
    auto sl = of(ev, DG_EVENT_SELECT, g);
    REQUIRE(sl.size() == 1);
    CHECK(sl[0].key == 1);
    CHECK(sl[0].index == 0);
    e.key("Right");
    e.key("Down");  // 1 -> 5
    ev = e.pump();
    sl = of(ev, DG_EVENT_SELECT, g);
    REQUIRE(sl.size() == 2);
    CHECK(sl[0].key == 2);
    CHECK(sl[1].key == 6);
    CHECK(sl[1].index == 5);
    e.key("Left");
    e.key("Up");  // 5 -> 4 -> 0
    sl = of(e.pump(), DG_EVENT_SELECT, g);
    REQUIRE(sl.size() == 2);
    CHECK(sl[1].index == 0);
    e.key("End");
    sl = of(e.pump(), DG_EVENT_SELECT, g);
    REQUIRE(sl.size() == 1);
    CHECK(sl[0].index == 99);
    std::uint64_t sel = 0;
    CHECK(dg_model_selected_key(m, g, &sel) == DG_ERR_OK);
    CHECK(sel == 100);
    e.key("Enter");
    auto ac = of(e.pump(), DG_EVENT_ACTIVATE, g);
    REQUIRE(ac.size() == 1);
    CHECK(ac[0].key == 100);
    // scroll to the top then click the cell in row 1, column 2 (index 6)
    dg_value top = f(1);
    CHECK(dg_call(g, DG_METHOD_SCROLL_TO, &top, 1, nullptr) == DG_ERR_OK);
    (void)e.pump();
    std::int32_t built = 0, x = 0, y = 0, w = 0, h = 0;
    dg_node_t* root = dg_lazy_row_root(g, 1, &built);
    REQUIRE(root != nullptr);
    REQUIRE(dg_node_get_rect(root, &x, &y, &w, &h) == DG_ERR_OK);
    click(e, x + 250, y + 10);
    sl = of(e.pump(), DG_EVENT_SELECT, g);
    REQUIRE(sl.size() == 1);
    CHECK(sl[0].index == 6);
    CHECK(sl[0].key == 7);
    // narrower viewport -> fewer columns
    size(e, g, 250, 200);
    (void)e.pump();
    CHECK(prop(g, DG_PROP_COLUMNS) == 2);
    // selection survives a sort (by key)
    dg_value k = f(7);
    CHECK(dg_call(g, DG_METHOD_SELECT, &k, 1, nullptr) == DG_ERR_OK);
    (void)e.pump();
    dg_model_set_sort(m, g, 0, 1);
    dg_model_selected_key(m, g, &sel);
    CHECK(sel == 7);
    dg_model_destroy(m);
  }

  TEST_CASE("list kind: items, SELECT by key, scroll_to") {
    Env e;
    dg_node_t* l = dg_create(e.root, DG_COMPONENT_LIST, nullptr, nullptr, 0);
    REQUIRE(l != nullptr);
    size(e, l, 200, 100);
    REQUIRE(dg_set_items(l, "10\tone\n20\ttwo\n30\tthree") == DG_ERR_OK);
    (void)e.pump();
    dg_value k = f(20);
    CHECK(dg_call(l, DG_METHOD_SELECT, &k, 1, nullptr) == DG_ERR_OK);
    CHECK(dg_call(l, DG_METHOD_SCROLL_TO, &k, 1, nullptr) == DG_ERR_OK);
    CHECK(dg_call(l, DG_METHOD_REFRESH, nullptr, 0, nullptr) == DG_ERR_OK);
    CHECK(dg_call(l, DG_METHOD_EXPAND, &k, 1, nullptr) == DG_ERR_UNSUPPORTED);
    CHECK(prop(l, DG_PROP_COUNT) >= 0);
  }

  TEST_CASE("grid bench: 20k cells, scroll") {
    Env e;
    const std::int32_t cols[1] = {DG_MODEL_COL_TEXT};
    dg_model_t* m = dg_model_create(cols, 1, 0);
    dg_model_batch(m, 1);
    for (std::uint64_t k = 1; k <= 20000; ++k) { dg_model_add(m, k, 0); dg_model_set_text(m, k, 0, "cell"); }
    dg_model_batch(m, 0);
    dg_node_t* g = dg_create(e.root, DG_COMPONENT_GRID, nullptr, nullptr, 0);
    size(e, g, 400, 200);
    REQUIRE(setp(g, DG_PROP_CELL_WIDTH, 80) == DG_ERR_OK);
    REQUIRE(setp(g, DG_PROP_CELL_HEIGHT, 40) == DG_ERR_OK);
    REQUIRE(dg_model_attach(g, m) == DG_ERR_OK);
    (void)e.pump();
    const auto t0 = std::chrono::steady_clock::now();
    const int steps = 60;
    for (int i = 1; i <= steps; ++i) {
      REQUIRE(dg_node_scroll_to(g, 0, i * 700, 0) == DG_ERR_OK);
      REQUIRE(dg_wait_events(e.app, 0) >= 0);
    }
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count() / steps;
    MESSAGE("grid 20k cells (5 cols, 4000 rows): " << ms << " ms per scroll step");
    CHECK(ms < 50.0);
    dg_model_destroy(m);
  }
  TEST_CASE("component props: progress MIN/MAX, splitter ORIENTATION, unsupported kinds") {
    Env e;
    dg_node_t* p = dg_create(e.root, DG_COMPONENT_PROGRESS, nullptr, nullptr, 0);
    REQUIRE(p != nullptr);
    CHECK(setp(p, DG_PROP_MAX, 200) == DG_ERR_OK);
    CHECK(setp(p, DG_PROP_MIN, 300) == DG_ERR_VALUE_OUT_OF_RANGE);
    CHECK(prop(p, DG_PROP_MAX) == 200);
    CHECK(setp(p, DG_PROP_VALUE, 100) == DG_ERR_OK);
    CHECK(setp(p, DG_PROP_COLUMNS, 2) == DG_ERR_UNSUPPORTED);
    dg_node_t* sp = dg_create(e.root, DG_COMPONENT_SPLITTER, nullptr, nullptr, 0);
    REQUIRE(sp != nullptr);
    dg_value o{};
    o.size = sizeof(o);
    o.type = DG_VALUE_ENUM;
    o.bits = 1;
    CHECK(dg_node_set_prop(sp, DG_PROP_ORIENTATION, &o) == DG_ERR_OK);
    dg_value r{};
    r.size = sizeof(r);
    CHECK(dg_node_get_prop(sp, DG_PROP_ORIENTATION, &r) == DG_ERR_OK);
    CHECK(r.bits == 1);
    CHECK(setp(sp, DG_PROP_ORIENTATION, 1) == DG_ERR_TYPE_MISMATCH);
  }
}
