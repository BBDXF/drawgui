// ABI 0.23 CHECKBOX / SWITCH / RADIO / RADIO_GROUP: kinds, parts, exclusivity, events, items.
#include <cstdint>
#include <string>
#include <vector>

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
