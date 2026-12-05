// Simple components through the C ABI: button/checkbox/switch/radio/slider/progress/splitter/titlebar/tabs.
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
double get(dg_node_t* n) {
  dg_value r{};
  r.size = sizeof r;
  REQUIRE(dg_call(n, DG_METHOD_GET_VALUE, nullptr, 0, &r) == DG_ERR_OK);
  return r.number;
}
int count(const std::vector<dg_event>& ev, std::uint32_t kind, dg_node_t* n) {
  int c = 0;
  for (const auto& e : ev) c += (e.kind == kind && e.node == n) ? 1 : 0;
  return c;
}
double last_value(const std::vector<dg_event>& ev, std::uint32_t kind, dg_node_t* n) {
  double v = -1;
  for (const auto& e : ev) if (e.kind == kind && e.node == n) v = e.value;
  return v;
}

}  // namespace

TEST_SUITE("abi controls") {
  TEST_CASE("slider: keyboard arrows/PageUp/PageDown/Home/End emit CHANGE") {
    Env e;
    dg_node_t* s = dg_create(e.root, DG_COMPONENT_SLIDER, nullptr, nullptr, 0);
    REQUIRE(s != nullptr);
    CHECK(dg_node_set_prop(s, DG_PROP_VALUE, nullptr) != DG_ERR_OK);  // sanity: null rejected
    dg_value v = f(50);
    CHECK(dg_node_set_prop(s, DG_PROP_VALUE, &v) == DG_ERR_OK);
    (void)e.pump();
    CHECK(get(s) == doctest::Approx(50));
    REQUIRE(dg_call(s, DG_METHOD_FOCUS, nullptr, 0, nullptr) == DG_ERR_OK);
    e.key("Right");
    auto ev = e.pump();
    CHECK(count(ev, DG_EVENT_CHANGE, s) >= 1);
    CHECK(get(s) > 50);
    e.key("Home");
    ev = e.pump();
    CHECK(get(s) == doctest::Approx(0));
    CHECK(last_value(ev, DG_EVENT_CHANGE, s) == doctest::Approx(0));
    e.key("PageUp");
    (void)e.pump();
    CHECK(get(s) == doctest::Approx(10));
    e.key("End");
    (void)e.pump();
    CHECK(get(s) == doctest::Approx(100));
    e.key("Left");
    (void)e.pump();
    CHECK(get(s) < 100);
    CHECK(dg_component_part(s, "thumb") == s);
  }

  TEST_CASE("radio: arrow keys move selection (injected keys)") {
    Env e;
    dg_node_t* g = dg_create(e.root, DG_COMPONENT_RADIO_GROUP, nullptr, nullptr, 0);
    REQUIRE(g != nullptr);
    REQUIRE(dg_set_items(g, "a\nb\nc") == DG_ERR_OK);
    (void)e.pump();
    dg_node_t* r0 = dg_component_part(g, "radio:0");
    dg_node_t* r2 = dg_component_part(g, "radio:2");
    REQUIRE(r0 != nullptr);
    REQUIRE(dg_call(r0, DG_METHOD_SELECT, nullptr, 0, nullptr) == DG_ERR_OK);
    REQUIRE(dg_call(r0, DG_METHOD_FOCUS, nullptr, 0, nullptr) == DG_ERR_OK);
    (void)e.pump();
    e.key("Down");
    auto ev = e.pump();
    CHECK(get(g) == 1);
    CHECK(count(ev, DG_EVENT_CHANGE, g) >= 1);
    e.key("Right");
    (void)e.pump();
    CHECK(get(g) == 2);
    e.key("Right");  // wraps
    (void)e.pump();
    CHECK(get(g) == 0);
    e.key("Up");
    (void)e.pump();
    CHECK(get(g) == 2);
    CHECK(get(r2) == 2);
  }

  TEST_CASE("button: ACTIVATE on click (Space) and text part") {
    Env e;
    dg_node_t* b = dg_create(e.root, DG_COMPONENT_BUTTON, nullptr, nullptr, 0);
    REQUIRE(b != nullptr);
    CHECK(dg_node_set_text(b, DG_PROP_TEXT, "Go", 2) == DG_ERR_OK);
    CHECK(dg_component_part(b, "label") != nullptr);
    (void)e.pump();
    REQUIRE(dg_call(b, DG_METHOD_FOCUS, nullptr, 0, nullptr) == DG_ERR_OK);
    e.key("Enter");
    auto ev = e.pump();
    CHECK(count(ev, DG_EVENT_ACTIVATE, b) == count(ev, DG_EVENT_CLICK, b));
    // pointer click
    int32_t x = 0, y = 0, w = 0, h = 0;
    REQUIRE(dg_node_get_rect(b, &x, &y, &w, &h) == DG_ERR_OK);
    REQUIRE(dg_debug_warp_pointer(e.win, x + w / 2, y + h / 2) == DG_ERR_OK);
    REQUIRE(dg_debug_post_pointer_button(e.win, 1, x + w / 2, y + h / 2) == DG_ERR_OK);
    REQUIRE(dg_debug_post_pointer_button(e.win, 0, x + w / 2, y + h / 2) == DG_ERR_OK);
    ev = e.pump();
    CHECK(count(ev, DG_EVENT_ACTIVATE, b) == 1);
  }

  TEST_CASE("progress, splitter, titlebar kinds") {
    Env e;
    dg_node_t* p = dg_create(e.root, DG_COMPONENT_PROGRESS, nullptr, nullptr, 0);
    REQUIRE(p != nullptr);
    dg_value v = f(0.5);
    CHECK(dg_node_set_prop(p, DG_PROP_VALUE, &v) == DG_ERR_OK);

    dg_node_t* sp = dg_create(e.root, DG_COMPONENT_SPLITTER, nullptr, nullptr, 0);
    REQUIRE(sp != nullptr);
    dg_value w = {};
    w.size = sizeof w;
    w.type = DG_VALUE_LENGTH;
    w.number = 300;
    w.bits = DG_LENGTH_UNIT_PX;
    dg_node_set_prop(sp, DG_PROP_WIDTH, &w);
    w.number = 100;
    dg_node_set_prop(sp, DG_PROP_HEIGHT, &w);
    v = f(120);
    CHECK(dg_node_set_prop(sp, DG_PROP_VALUE, &v) == DG_ERR_OK);
    (void)e.pump();
    dg_node_t* h = dg_component_part(sp, "handle");
    dg_node_t* first = dg_component_part(sp, "first");
    REQUIRE(h != nullptr);
    REQUIRE(first != nullptr);
    CHECK(get(sp) == doctest::Approx(120));
    int32_t x = 0, y = 0, hw = 0, hh = 0, fw = 0, fh = 0;
    REQUIRE(dg_node_get_rect(h, &x, &y, &hw, &hh) == DG_ERR_OK);
    const int px = x + hw / 2, py = y + hh / 2;
    REQUIRE(dg_debug_warp_pointer(e.win, px, py) == DG_ERR_OK);
    REQUIRE(dg_debug_post_pointer_button(e.win, 1, px, py) == DG_ERR_OK);
    REQUIRE(dg_debug_warp_pointer(e.win, px + 40, py) == DG_ERR_OK);
    auto ev = e.pump();
    REQUIRE(dg_debug_post_pointer_button(e.win, 0, px + 40, py) == DG_ERR_OK);
    for (const auto& x2 : e.pump()) ev.push_back(x2);
    CHECK(get(sp) == doctest::Approx(160).epsilon(0.1));
    CHECK(count(ev, DG_EVENT_RESIZE, sp) >= 1);
    CHECK(count(ev, DG_EVENT_CHANGE, sp) >= 1);
    REQUIRE(dg_node_get_rect(first, &x, &y, &fw, &fh) == DG_ERR_OK);
    CHECK(fw == doctest::Approx(get(sp)).epsilon(0.05));

    dg_node_t* tb = dg_create(e.root, DG_COMPONENT_TITLEBAR, nullptr, nullptr, 0);
    REQUIRE(tb != nullptr);
    CHECK(dg_node_set_text(tb, DG_PROP_TEXT, "Hi", 2) == DG_ERR_OK);
    CHECK(dg_component_part(tb, "slot") != nullptr);
    CHECK(dg_create(e.root, DG_COMPONENT_TITLEBAR, nullptr, nullptr, 0) == nullptr);  // one per window
  }
  TEST_CASE("tabs: SELECT by key emits SELECT, unknown key refused") {
    Env e;
    dg_node_t* t = dg_create(e.root, DG_COMPONENT_TABS, nullptr, nullptr, 0);
    REQUIRE(t != nullptr);
    REQUIRE(dg_set_items(t, "10\tAlpha\n20\tBeta\n30\tGamma") == DG_ERR_OK);
    (void)e.pump();
    CHECK(dg_component_part(t, "panel:20") != nullptr);
    dg_value k = f(20);
    CHECK(dg_call(t, DG_METHOD_SELECT, &k, 1, nullptr) == DG_ERR_OK);
    CHECK(count(e.pump(), DG_EVENT_SELECT, t) == 1);
    dg_value bad = f(99);
    CHECK(dg_call(t, DG_METHOD_SELECT, &bad, 1, nullptr) == DG_ERR_NOT_FOUND);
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
    REQUIRE(dg_window_set_root(w, root) == DG_ERR_OK);
  }
  Env(const Env&) = delete;
  Env& operator=(const Env&) = delete;
  ~Env() { dg_app_destroy(app); }
  std::vector<dg_event> events() {
    std::vector<dg_event> out(64);
    for (auto& e : out) e.size = sizeof(dg_event);
    const std::int32_t n = dg_poll_events(app, out.data(), 64);
    out.resize(n > 0 ? static_cast<std::size_t>(n) : 0);
    return out;
  }
};

double value_of(dg_node_t* n) {
  dg_value r{};
  r.size = sizeof r;
  REQUIRE(dg_call(n, DG_METHOD_GET_VALUE, nullptr, 0, &r) == DG_ERR_OK);
  return r.number;
}
dg_value f(double x) {
  dg_value v{};
  v.size = sizeof v;
  v.type = DG_VALUE_FLOAT;
  v.number = static_cast<float>(x);
  return v;
}

int count(const std::vector<dg_event>& ev, std::uint32_t kind, dg_node_t* n) {
  int c = 0;
  for (const auto& e : ev) c += (e.kind == kind && e.node == n) ? 1 : 0;
  return c;
}

}  // namespace

TEST_SUITE("abi toggle") {
  TEST_CASE("checkbox and switch: kinds, parts, toggle events") {
    Env e;
    CHECK(dg_kind_by_name("checkbox") == DG_COMPONENT_CHECKBOX);
    CHECK(dg_kind_by_name("switch") == DG_COMPONENT_SWITCH);
    dg_node_t* c = dg_create(e.root, DG_COMPONENT_CHECKBOX, nullptr, nullptr, 0);
    REQUIRE(c != nullptr);
    CHECK(dg_component_part(c, "box") != nullptr);
    CHECK(dg_component_part(c, "mark") != nullptr);
    CHECK(dg_node_set_text(c, DG_PROP_TEXT, "Opt", 3) == DG_ERR_OK);
    CHECK(dg_component_part(c, "label") != nullptr);
    CHECK(dg_node_get_checked(c) == 0);
    dg_value on{};
    on.size = sizeof on;
    on.type = DG_VALUE_BOOL;
    on.bits = 1;
    CHECK(dg_node_set_prop(c, DG_PROP_CHECKED, &on) == DG_ERR_OK);
    CHECK(dg_node_get_checked(c) == 1);
    CHECK(value_of(c) == 1);
    e.events();
    CHECK(dg_call(c, DG_METHOD_TOGGLE, nullptr, 0, nullptr) == DG_ERR_OK);
    CHECK(dg_node_get_checked(c) == 0);
    auto ev = e.events();
    CHECK(count(ev, DG_EVENT_TOGGLE, c) == 1);
    CHECK(count(ev, DG_EVENT_CHANGE, c) == 1);
    dg_node_t* s = dg_create(e.root, DG_COMPONENT_SWITCH, nullptr, nullptr, 0);
    REQUIRE(s != nullptr);
    CHECK(dg_component_part(s, "track") != nullptr);
    CHECK(dg_component_part(s, "thumb") != nullptr);
    CHECK(dg_call(s, DG_METHOD_SELECT, nullptr, 0, nullptr) == DG_ERR_UNSUPPORTED);
  }

  TEST_CASE("radios: exclusive set, neighbours, group value and items") {
    Env e;
    dg_node_t* a = dg_create(e.root, DG_COMPONENT_RADIO, nullptr, nullptr, 0);
    dg_node_t* b = dg_create(e.root, DG_COMPONENT_RADIO, nullptr, nullptr, 0);
    REQUIRE((a != nullptr && b != nullptr));
    CHECK(dg_component_part(a, "next") == b);
    CHECK(dg_component_part(b, "next") == a);  // wraps
    e.events();
    CHECK(dg_call(a, DG_METHOD_SELECT, nullptr, 0, nullptr) == DG_ERR_OK);
    CHECK(dg_call(b, DG_METHOD_SELECT, nullptr, 0, nullptr) == DG_ERR_OK);
    CHECK(dg_node_get_checked(a) == 0);
    CHECK(dg_node_get_checked(b) == 1);
    auto ev = e.events();
    CHECK(count(ev, DG_EVENT_SELECT, b) == 1);
    CHECK(count(ev, DG_EVENT_CHANGE, b) == 1);
    CHECK(dg_call(b, DG_METHOD_SELECT, nullptr, 0, nullptr) == DG_ERR_OK);
    CHECK(count(e.events(), DG_EVENT_SELECT, b) == 0);  // already selected

    dg_node_t* g = dg_create(e.root, DG_COMPONENT_RADIO_GROUP, nullptr, nullptr, 0);
    REQUIRE(g != nullptr);
    REQUIRE(dg_set_items(g, "10\tOne\n20\tTwo\nThree") == DG_ERR_OK);
    CHECK(value_of(g) == -1);
    dg_value k = f(20);
    CHECK(dg_call(g, DG_METHOD_SELECT, &k, 1, nullptr) == DG_ERR_OK);
    CHECK(value_of(g) == 20);
    ev = e.events();
    CHECK(count(ev, DG_EVENT_SELECT, g) == 1);
    dg_value kv = f(2);  // third item: default key = index 2
    CHECK(dg_call(g, DG_METHOD_SELECT, &kv, 1, nullptr) == DG_ERR_OK);
    CHECK(value_of(g) == 2);
    CHECK(dg_component_part(g, "radio:2") != nullptr);
    CHECK(dg_component_part(g, "radio:3") == nullptr);
    dg_value bad = f(99);
    CHECK(dg_call(g, DG_METHOD_SELECT, &bad, 1, nullptr) == DG_ERR_NOT_FOUND);
    CHECK(dg_get_columns(g, nullptr, 0, nullptr) != DG_ERR_OK);
  }
}

}  // namespace part1
