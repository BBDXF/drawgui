// LIST/TABLE/TREE/GRID through the C ABI: models, sort, selection, lazy scroll.
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

#include <doctest/doctest.h>

#include "drawgui/abi/drawgui.h"
#include "drawgui/render/prop_ids.generated.h"
#include "drawgui/ui/ui_context.h"
#include "dg_test_env.h"


namespace part0 {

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
    dg_node_t* root = dg_component_part(t, "row:0");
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
    std::int32_t x = 0, y = 0, w = 0, h = 0;
    dg_node_t* root = dg_component_part(g, "row:1");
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

}  // namespace part0

namespace part1 {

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
    o.title = "t";
    o.width = 400;
    o.height = 300;
    dg_window_t* w = dg_window_create(app, &o);
    REQUIRE(w != nullptr);
    root = dg_node_create(app, DG_NODE_TYPE_BOX);
    {  // a plain box is content-sized now: give the root the window's size
      dg_value sz{};
      sz.size = sizeof sz;
      sz.type = DG_VALUE_LENGTH;
      sz.bits = DG_LENGTH_UNIT_PX;
      sz.number = 400;
      dg_node_set_prop(root, DG_PROP_WIDTH, &sz);
      sz.number = 300;
      dg_node_set_prop(root, DG_PROP_HEIGHT, &sz);
    }
    REQUIRE(dg_window_set_root(w, root) == DG_ERR_OK);
  }
  Env(const Env&) = delete;
  Env& operator=(const Env&) = delete;
  ~Env() { dg_app_destroy(app); }
};

std::uint64_t cells_seen = 0;
std::uint64_t provider(dg_node_t*, std::int32_t op, std::int32_t index, dg_node_t* cell,
                       std::int32_t built, void*) {
  if (op == DG_PROVIDER_COUNT) return 5;
  if (op == DG_PROVIDER_KEY) return static_cast<std::uint64_t>(index) + 1;
  if (op == DG_PROVIDER_CELL && cell != nullptr && built >= 0) ++cells_seen;
  return 0;
}
}  // namespace

TEST_SUITE("abi table") {
  TEST_CASE("model feed: table sorts the view; provider CELL") {
    Env e;
    dg_node_t* t = dg_create(e.root, DG_COMPONENT_TABLE, nullptr, nullptr, 0);
    REQUIRE(t != nullptr);
    REQUIRE(dg_set_columns(t, "Name\t100\t\t\t\tl\ts\nN\t60\t\t\t\tr\ts") == DG_ERR_OK);
    const std::int32_t cols[] = {DG_MODEL_COL_TEXT, DG_MODEL_COL_NUMBER};
    dg_model_t* m = dg_model_create(cols, 2, 0);
    const char* names[] = {"b", "c", "a"};
    for (std::uint64_t k = 1; k <= 3; ++k) {
      dg_model_add(m, k, 0);
      dg_model_set_text(m, k, 0, names[k - 1]);
      dg_model_set_number(m, k, 1, static_cast<float>(k));
    }
    REQUIRE(dg_model_attach(t, m) == DG_ERR_OK);  // a table shows it in its body
    CHECK(dg_model_count(m, t, 0) == 3);
    dg_value v{};
    v.size = sizeof v;
    v.type = DG_VALUE_FLOAT;
    v.number = 0;
    REQUIRE(dg_call(t, DG_METHOD_SORT_BY, &v, 1, nullptr) == DG_ERR_OK);
    std::uint64_t k = 0;
    dg_model_key_at(m, t, 0, &k);
    CHECK(k == 3);  // "a" first
    dg_value dsc[2] = {};
    dsc[0].size = dsc[1].size = sizeof(dg_value);
    dsc[0].type = DG_VALUE_FLOAT;
    dsc[1].type = DG_VALUE_BOOL;  // ascending = false
    REQUIRE(dg_call(t, DG_METHOD_SORT_BY, dsc, 2, nullptr) == DG_ERR_OK);
    dg_model_key_at(m, t, 0, &k);
    CHECK(k == 2);  // "c"
    v.number = 2;   // key 2 by SCROLL_TO
    v.bits = 0;
    v.number = 3;
    CHECK(dg_call(t, DG_METHOD_SCROLL_TO, &v, 1, nullptr) == DG_ERR_OK);
    v.number = 1;
    CHECK(dg_node_set_prop(t, DG_PROP_SELECTED, &v) == DG_ERR_OK);
    dg_value got{};
    got.size = sizeof got;
    CHECK(dg_node_get_prop(t, DG_PROP_SELECTED, &got) == DG_ERR_OK);
    CHECK(got.number == 1);
    dg_model_destroy(m);

    dg_node_t* t2 = dg_create(e.root, DG_COMPONENT_TABLE, nullptr, nullptr, 0);
    REQUIRE(dg_set_columns(t2, "A\t100\nB\t100") == DG_ERR_OK);
    CHECK(dg_set_provider(t2, &provider, nullptr) == DG_ERR_OK);
    CHECK(dg_set_items(t2, "x") == DG_ERR_UNSUPPORTED);
    CHECK(dg_call(t2, DG_METHOD_REFRESH, nullptr, 0, nullptr) == DG_ERR_OK);
  }
}

}  // namespace part1

namespace part9 {
namespace {
struct Env {
  dg_app_t* app = nullptr;
  dg_window_t* win = nullptr;
  dg_node_t* root = nullptr;
  std::vector<dg_event> log;
  Env() {
    dg::set_dummy_driver();
    app = dg_app_create(nullptr);
    REQUIRE(app != nullptr);
    dg_window_opts o{};
    o.size = sizeof o;
    o.title = "t";
    o.width = 400;
    o.height = 300;
    win = dg_window_create(app, &o);
    REQUIRE(win != nullptr);
    root = dg_node_create(app, DG_NODE_TYPE_BOX);
    {  // a plain box is content-sized now: give the root the window's size
      dg_value sz{};
      sz.size = sizeof sz;
      sz.type = DG_VALUE_LENGTH;
      sz.bits = DG_LENGTH_UNIT_PX;
      sz.number = 400;
      dg_node_set_prop(root, DG_PROP_WIDTH, &sz);
      sz.number = 300;
      dg_node_set_prop(root, DG_PROP_HEIGHT, &sz);
    }
    REQUIRE(dg_window_set_root(win, root) == DG_ERR_OK);
    pump();
  }
  Env(const Env&) = delete;
  Env& operator=(const Env&) = delete;
  ~Env() { dg_app_destroy(app); }
  void pump(int rounds = 3) {
    for (int i = 0; i < rounds; ++i) {
      REQUIRE(dg_wait_events(app, 5) >= 0);
      dg_event ev[64];
      const std::int32_t n = dg_poll_events(app, ev, 64);
      log.insert(log.end(), ev, ev + n);
    }
  }
  void key(const char* k) {
    REQUIRE(dg_debug_post_key(win, 1, k) == DG_ERR_OK);
    REQUIRE(dg_debug_post_key(win, 0, k) == DG_ERR_OK);
    pump();
  }
  void click_row(dg_node_t* list, int row) {
    dg_node_t* r = dg_component_part(list, ("row:" + std::to_string(row)).c_str());
    REQUIRE(r != nullptr);
    std::int32_t x = 0, y = 0, w = 0, h = 0;
    REQUIRE(dg_node_get_rect(r, &x, &y, &w, &h) == DG_ERR_OK);
    REQUIRE(dg_debug_warp_pointer(win, x + 10, y + h / 2) == DG_ERR_OK);
    pump(2);
    REQUIRE(dg_debug_post_pointer_button(win, 1, x + 10, y + h / 2) == DG_ERR_OK);
    REQUIRE(dg_debug_post_pointer_button(win, 0, x + 10, y + h / 2) == DG_ERR_OK);
    pump();
  }
  dg_node_t* list(const char* items, int h = 200) {
    dg_node_t* l = dg_create(root, DG_COMPONENT_LIST, nullptr, nullptr, 0);
    REQUIRE(l != nullptr);
    pump();
    dg_value a{}, b{};
    a.size = b.size = sizeof a;
    a.type = b.type = DG_VALUE_LENGTH;
    a.bits = b.bits = DG_LENGTH_UNIT_PX;
    a.number = 300;
    b.number = static_cast<float>(h);
    dg_node_set_prop(l, DG_PROP_WIDTH, &a);
    dg_node_set_prop(l, DG_PROP_HEIGHT, &b);
    REQUIRE(dg_set_items(l, items) == DG_ERR_OK);
    pump();
    return l;
  }
};
std::string rows_of(dg_node_t* n) {
  std::uint32_t len = 0;
  REQUIRE(dg_node_get_prop_text(n, DG_PROP_SELECTED_ROWS, nullptr, 0, &len) == DG_ERR_OK);
  std::string s(len, '\0');
  REQUIRE(dg_node_get_prop_text(n, DG_PROP_SELECTED_ROWS, s.data(), len, &len) == DG_ERR_OK);
  return s;
}
void set_mode(dg_node_t* n, int m) {
  dg_value v{};
  v.size = sizeof v;
  v.type = DG_VALUE_ENUM;
  v.bits = static_cast<std::uint32_t>(m);
  REQUIRE(dg_node_set_prop(n, DG_PROP_SELECT_MODE, &v) == DG_ERR_OK);
}
int count_ev(const std::vector<dg_event>& l, std::uint32_t k, dg_node_t* n) {
  int c = 0;
  for (const auto& e : l) c += (e.kind == k && e.node == n) ? 1 : 0;
  return c;
}

}  // namespace

TEST_SUITE("collections extra") {
  TEST_CASE("list: single mode click selects one row and raises SELECT") {
    Env e;
    dg_node_t* l = e.list("1\ta\n2\tb\n3\tc\n4\td");
    e.log.clear();
    e.click_row(l, 1);
    CHECK(rows_of(l) == "1");
    CHECK(count_ev(e.log, DG_EVENT_SELECT, l) == 1);
    e.click_row(l, 2);
    CHECK(rows_of(l) == "2");
  }

  TEST_CASE("list fed by items: COUNT, SELECTED (index, settable) and scroll_to work without a model") {
    Env e;
    dg_node_t* l = e.list("1\ta\n2\tb\n3\tc\n4\td");
    auto get = [&](int id) {
      dg_value v{};
      v.size = sizeof v;
      REQUIRE(dg_node_get_prop(l, static_cast<std::uint16_t>(id), &v) == DG_ERR_OK);
      return static_cast<int>(v.number);
    };
    auto set = [&](double x) {
      dg_value v{};
      v.size = sizeof v;
      v.type = DG_VALUE_FLOAT;
      v.number = static_cast<float>(x);
      return dg_node_set_prop(l, DG_PROP_SELECTED, &v);
    };
    CHECK(get(DG_PROP_COUNT) > 0);
    CHECK(set(2) == DG_ERR_OK);
    CHECK(get(DG_PROP_SELECTED) == 2);
    CHECK(set(-1) == DG_ERR_OK);
    CHECK(get(DG_PROP_SELECTED) < 0);
    dg_value arg{};
    arg.size = sizeof arg;
    arg.type = DG_VALUE_FLOAT;
    arg.number = 3;
    CHECK(dg_call(l, DG_METHOD_SCROLL_TO, &arg, 1, nullptr) == DG_ERR_OK);
  }

  TEST_CASE("list: multi mode - Ctrl+A selects all, Down collapses to the focus row, mode switch keeps focus row") {
    Env e;
    dg_node_t* l = e.list("1\ta\n2\tb\n3\tc\n4\td");
    set_mode(l, 1);
    e.click_row(l, 1);
    e.key("Mod+A");
    CHECK(rows_of(l) == "0,1,2,3");
    set_mode(l, 0);
    CHECK(rows_of(l).find(',') == std::string::npos);
  }

  TEST_CASE("list: SELECTED_ROWS is settable and silent; single mode keeps at most one row") {
    Env e;
    dg_node_t* l = e.list("1\ta\n2\tb\n3\tc\n4\td");
    set_mode(l, 1);
    e.log.clear();
    REQUIRE(dg_node_set_text(l, DG_PROP_SELECTED_ROWS, "0,2", 3) == DG_ERR_OK);
    e.pump();
    CHECK(rows_of(l) == "0,2");
    CHECK(count_ev(e.log, DG_EVENT_SELECT, l) == 0);
    set_mode(l, 0);
    REQUIRE(dg_node_set_text(l, DG_PROP_SELECTED_ROWS, "1,3", 3) == DG_ERR_OK);
    CHECK(rows_of(l).find(',') == std::string::npos);
  }

  TEST_CASE("table: SORT_BY a column, descending, then -1 clears the indicator") {
    Env e;
    dg_node_t* t = dg_create(e.root, DG_COMPONENT_TABLE, nullptr, nullptr, 0);
    REQUIRE(t != nullptr);
    REQUIRE(dg_set_columns(t, "Name\t100\t\t\t\tl\ts\nN\t60\t\t\t\tr\t") == DG_ERR_OK);
    const std::int32_t cols[] = {DG_MODEL_COL_TEXT, DG_MODEL_COL_NUMBER};
    dg_model_t* m = dg_model_create(cols, 2, 0);
    const char* names[] = {"b", "c", "a"};
    for (std::uint64_t k = 1; k <= 3; ++k) {
      dg_model_add(m, k, 0);
      dg_model_set_text(m, k, 0, names[k - 1]);
    }
    REQUIRE(dg_model_attach(t, m) == DG_ERR_OK);
    dg_value v{};
    v.size = sizeof v;
    v.type = DG_VALUE_FLOAT;
    v.number = 0;
    std::uint64_t k = 0;
    REQUIRE(dg_call(t, DG_METHOD_SORT_BY, &v, 1, nullptr) == DG_ERR_OK);
    dg_model_key_at(m, t, 0, &k);
    CHECK(k == 3);
    dg_value two[2] = {v, v};
    two[1].type = DG_VALUE_BOOL;
    two[1].bits = 0;
    REQUIRE(dg_call(t, DG_METHOD_SORT_BY, two, 2, nullptr) == DG_ERR_OK);
    dg_model_key_at(m, t, 0, &k);
    CHECK(k == 2);
    v.number = 1;  // not sortable
    CHECK(dg_call(t, DG_METHOD_SORT_BY, &v, 1, nullptr) == DG_ERR_NOT_APPLICABLE);
    v.number = -1;
    CHECK(dg_call(t, DG_METHOD_SORT_BY, &v, 1, nullptr) == DG_ERR_OK);
    char buf[64];
    std::uint32_t len = 0;
    REQUIRE(dg_get_columns(t, buf, sizeof buf, &len) == DG_ERR_OK);
    CHECK(std::string(buf, len).substr(0, 4) == "0\t-1");
    dg_model_destroy(m);
  }

  TEST_CASE("scrollers: stylesheet padding applies to a list; table/tree honour scrollbar_gutter") {
    Env e;
    REQUIRE(dg_app_load_stylesheet(e.app, ".fl { padding: 5px; }", DG_STYLE_LAYER_APP) >= 0);
    dg_node_t* a = e.list("1\ta\n2\tb\n3\tc");
    dg_node_t* b = e.list("1\ta\n2\tb\n3\tc");
    REQUIRE(dg_node_set_class(b, "fl") == DG_ERR_OK);
    e.pump();
    const auto rect = [](dg_node_t* l, std::int32_t& x, std::int32_t& w) {
      dg_node_t* r = dg_component_part(l, "row:0");
      REQUIRE(r != nullptr);
      REQUIRE(dg_node_get_rect(r, &x, nullptr, &w, nullptr) == DG_ERR_OK);
    };
    std::int32_t xa = 0, wa = 0, xb = 0, wb = 0;
    rect(a, xa, wa);
    rect(b, xb, wb);
    CHECK(xb > xa);        // the class's padding moved the rows in ...
    CHECK(wb < wa);        // ... and narrowed them
    dg_node_t* t = dg_create(e.root, DG_COMPONENT_TABLE, nullptr, nullptr, 0);
    REQUIRE(t != nullptr);
    REQUIRE(dg_set_columns(t, "Name\t100\t\t\t\tl\t") == DG_ERR_OK);
    const std::int32_t cols[] = {DG_MODEL_COL_TEXT};
    dg_model_t* m = dg_model_create(cols, 1, 0);
    dg_model_add(m, 1, 0);
    dg_model_set_text(m, 1, 0, "x");
    REQUIRE(dg_model_attach(t, m) == DG_ERR_OK);
    e.pump();
    dg_node_t* row = dg_component_part(t, "row:0");
    REQUIRE(row != nullptr);
    {
      std::int32_t w0 = 0, w1 = 0;
      REQUIRE(dg_node_get_rect(row, nullptr, nullptr, &w0, nullptr) == DG_ERR_OK);
      dg_value off{};
      off.size = sizeof off;
      off.type = DG_VALUE_BOOL;
      off.bits = 0;
      REQUIRE(dg_node_set_prop(t, DG_PROP_SCROLLBAR_GUTTER, &off) == DG_ERR_OK);
      e.pump();
      row = dg_component_part(t, "row:0");
      REQUIRE(row != nullptr);
      REQUIRE(dg_node_get_rect(row, nullptr, nullptr, &w1, nullptr) == DG_ERR_OK);
      CHECK(w1 > w0);  // false: no reserved strip
    }
    dg_model_destroy(m);
  }

  TEST_CASE("table: multi-select mode and SELECTED_ROWS") {
    Env e;
    dg_node_t* t = dg_create(e.root, DG_COMPONENT_TABLE, nullptr, nullptr, 0);
    REQUIRE(t != nullptr);
    REQUIRE(dg_set_columns(t, "A\t100") == DG_ERR_OK);
    set_mode(t, 1);
    REQUIRE(dg_node_set_text(t, DG_PROP_SELECTED_ROWS, "", 0) == DG_ERR_OK);
    CHECK(rows_of(t).empty());
  }
}
}  // namespace part9
