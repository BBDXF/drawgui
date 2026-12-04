// ABI 0.19 component registry: dg_create by enum/name, introspection, declared methods/events.
#include <cstdint>
#include <cstring>
#include <string>

#include <doctest/doctest.h>

#include "drawgui/abi/drawgui.h"
#include "drawgui/render/prop_ids.generated.h"
#include "dg_test_env.h"

namespace {

struct Reg {
  dg_app_t* app = nullptr;
  dg_window_t* window = nullptr;
  dg_node_t* root = nullptr;
  Reg() {
    dg::set_dummy_driver();
    app = dg_app_create(nullptr);
    REQUIRE(app != nullptr);
    dg_window_opts o{};
    o.size = sizeof(o);
    o.title = "reg";
    o.width = 200;
    o.height = 160;
    window = dg_window_create(app, &o);
    REQUIRE(window != nullptr);
    root = dg_node_create(app, DG_NODE_TYPE_BOX);
    REQUIRE(dg_window_set_root(window, root) == DG_ERR_OK);
  }
  Reg(const Reg&) = delete;
  Reg& operator=(const Reg&) = delete;
  ~Reg() { dg_app_destroy(app); }
};

}  // namespace

TEST_SUITE("abi component registry") {
  TEST_CASE("create by enum and by name, with init props") {
    const Reg r;
    dg_prop_kv kv{};
    kv.size = sizeof(kv);
    kv.prop_id = DG_PROP_WIDTH;
    kv.type = DG_VALUE_LENGTH;
    kv.number = 77.0F;
    dg_node_t* a = dg_create(r.root, DG_COMPONENT_SCROLL, nullptr, &kv, 1);
    CHECK(a != nullptr);
    dg_node_t* b = dg_create(r.root, DG_COMPONENT_BY_NAME, "text_field", nullptr, 0);
    CHECK(b != nullptr);
    // kind != 0 wins over a bogus name
    CHECK(dg_create(r.root, DG_COMPONENT_BOX, "nonsense", nullptr, 0) != nullptr);
    CHECK(dg_kind_by_name("lazy") == DG_COMPONENT_LAZY);
    CHECK(std::strcmp(dg_kind_name(DG_COMPONENT_TEXT_AREA), "text_area") == 0);
  }

  TEST_CASE("unknown name/kind and bad parent fail") {
    const Reg r;
    CHECK(dg_create(r.root, DG_COMPONENT_BY_NAME, "no-such", nullptr, 0) == nullptr);
    CHECK(dg_create(r.root, DG_COMPONENT_USER_BASE, nullptr, nullptr, 0) == nullptr);
    CHECK(dg_create(nullptr, DG_COMPONENT_BOX, nullptr, nullptr, 0) == nullptr);
    CHECK(dg_kind_by_name("no-such") == DG_ERR_NOT_FOUND);
    CHECK(dg_kind_name(999) == nullptr);
  }

  TEST_CASE("introspection incl. inherited members") {
    dg_component_desc d{};
    REQUIRE(dg_component_info(DG_COMPONENT_SCROLL, &d) == DG_ERR_OK);
    CHECK(d.node_type == DG_NODE_TYPE_SCROLL_VIEW);
    CHECK(d.n_methods == 2);  // scroll_to + inherited focus
    CHECK(d.n_parts == 2);
    CHECK(dg_component_supports(DG_COMPONENT_SCROLL, DG_MEMBER_METHOD, DG_METHOD_SCROLL_TO) == 1);
    CHECK(dg_component_supports(DG_COMPONENT_SCROLL, DG_MEMBER_METHOD, DG_METHOD_FOCUS) == 1);
    CHECK(dg_component_supports(DG_COMPONENT_BOX, DG_MEMBER_METHOD, DG_METHOD_SCROLL_TO) == 0);
    CHECK(dg_component_supports(DG_COMPONENT_BOX, DG_MEMBER_METHOD, 9999) == 0);
    CHECK(dg_component_supports(DG_COMPONENT_BOX, DG_MEMBER_EVENT, DG_EVENT_CLICK) == 1);
    CHECK(dg_component_supports(12345, DG_MEMBER_EVENT, 1) == DG_ERR_NOT_FOUND);
    std::int32_t id = 0;
    char buf[16] = {};
    std::uint32_t len = 0;
    REQUIRE(dg_component_decl(DG_COMPONENT_SCROLL, DG_MEMBER_PART, 1, &id, buf, 16, &len) == DG_ERR_OK);
    CHECK(std::string(buf, len) == "thumb");
    CHECK(dg_component_decl(DG_COMPONENT_BOX, DG_MEMBER_METHOD, 5, &id, nullptr, 0, nullptr) ==
          DG_ERR_VALUE_OUT_OF_RANGE);
    CHECK(dg_method_by_name("scroll_to") == DG_METHOD_SCROLL_TO);
    CHECK(dg_event_by_name("text_changed") == DG_EVENT_TEXT_CHANGED);
    CHECK(std::strcmp(dg_event_name(DG_EVENT_CLICK), "click") == 0);
    dg_method_desc m{};
    REQUIRE(dg_method_info(DG_METHOD_SCROLL_TO, &m) == DG_ERR_OK);
    CHECK(m.max_args == 3);
    CHECK(m.arg0_type == DG_VALUE_FLOAT);
    CHECK(dg_method_info(9999, &m) == DG_ERR_UNSUPPORTED);
  }

  TEST_CASE("dg_call and dg_on honour declarations") {
    const Reg r;
    dg_node_t* box = dg_create(r.root, DG_COMPONENT_BOX, nullptr, nullptr, 0);
    dg_node_t* scroll = dg_create(r.root, DG_COMPONENT_SCROLL, nullptr, nullptr, 0);
    REQUIRE(box != nullptr);
    REQUIRE(scroll != nullptr);
    dg_value a[2]{};
    a[0].size = a[1].size = sizeof(dg_value);
    a[0].type = a[1].type = DG_VALUE_FLOAT;
    CHECK(dg_call(box, DG_METHOD_SCROLL_TO, a, 2, nullptr) == DG_ERR_UNSUPPORTED);
    CHECK(dg_call(box, 9999, nullptr, 0, nullptr) == DG_ERR_UNSUPPORTED);
    CHECK(dg_call(scroll, DG_METHOD_SCROLL_TO, a, 2, nullptr) == DG_ERR_OK);
    CHECK(dg_call(scroll, DG_METHOD_SCROLL_TO, nullptr, 0, nullptr) == DG_ERR_INVALID_ARGUMENT);
    CHECK(dg_call(scroll, DG_METHOD_OPEN, nullptr, 0, nullptr) == DG_ERR_UNSUPPORTED);
    CHECK(dg_on(box, DG_EVENT_CLICK) == DG_ERR_OK);
    CHECK(dg_on(box, DG_EVENT_TEXT_CHANGED) == DG_ERR_UNSUPPORTED);
    CHECK(dg_on(scroll, DG_EVENT_SCROLL) == DG_ERR_OK);
    CHECK(dg_on(scroll, 99999) == DG_ERR_UNSUPPORTED);
  }

  TEST_CASE("dg_prop_by_name and shared event names") {
    CHECK(dg_prop_by_name("width") == DG_PROP_WIDTH);
    CHECK(dg_prop_by_name("no_such_prop") == DG_ERR_NOT_FOUND);
    CHECK(dg_event_by_name("activate") == DG_EVENT_ACTIVATE);
    CHECK(dg_event_by_name("sort") == DG_EVENT_SORT);
    dg_event e{};
    CHECK(sizeof(e) == 80);
  }

  TEST_CASE("dg_set_provider over the lazy pool and ITEMS") {
    const Reg r;
    struct Ctx {
      int count = 3;
      int binds = 0;
    } ctx;
    const auto fn = [](dg_node_t*, int32_t op, int32_t index, dg_node_t* cell, int32_t,
                       void* user) -> uint64_t {
      Ctx* c = static_cast<Ctx*>(user);
      switch (op) {
        case DG_PROVIDER_COUNT: return static_cast<uint64_t>(c->count);
        case DG_PROVIDER_KEY: return static_cast<uint64_t>(100 + index);
        case DG_PROVIDER_TYPE: return 0;
        case DG_PROVIDER_BIND: (void)cell; ++c->binds; return 0;
        default: return 0;
      }
    };
    dg_node_t* box = dg_create(r.root, DG_COMPONENT_BOX, nullptr, nullptr, 0);
    CHECK(dg_set_provider(box, fn, &ctx) == DG_ERR_UNSUPPORTED);
    dg_node_t* list = dg_create(r.root, DG_COMPONENT_LAZY, nullptr, nullptr, 0);
    REQUIRE(list != nullptr);
    CHECK(dg_set_provider(list, fn, &ctx) == DG_ERR_OK);
    ctx.count = 5;
    CHECK(dg_call(list, DG_METHOD_REFRESH, nullptr, 0, nullptr) == DG_ERR_OK);
    CHECK(dg_set_items(list, "alpha\n7\tbeta\ngamma") == DG_ERR_OK);
    CHECK(dg_set_items(box, "x") == DG_ERR_UNSUPPORTED);
    CHECK(dg_set_provider(list, nullptr, nullptr) == DG_ERR_OK);
    CHECK(dg_on(list, DG_EVENT_SELECT) == DG_ERR_OK);
    CHECK(dg_on(list, DG_EVENT_ACTIVATE) == DG_ERR_OK);
  }

  TEST_CASE("dg_register_component: register/create/prop/call/emit/unsupported") {
    struct St {
      int created = 0;
      float last = -1;
      int bumps = 0;
    };
    static St st;
    st = St{};
    const dg_prop_decl props[] = {{sizeof(dg_prop_decl), "stars", DG_VALUE_FLOAT}};
    const char* const events[] = {"rated"};
    const dg_method_decl methods[] = {{sizeof(dg_method_decl), "bump", 0, 1, DG_VALUE_FLOAT}};
    dg_component_def def{};
    def.size = sizeof(def);
    def.name = "c_rating";
    def.props = props;
    def.n_props = 1;
    def.events = events;
    def.n_events = 1;
    def.methods = methods;
    def.n_methods = 1;
    def.create = [](dg_node_t*, void* u) -> int32_t { ++static_cast<St*>(u)->created; return DG_ERR_OK; };
    def.set_prop = [](dg_node_t* n, int32_t, const dg_value* v, const char*, uint32_t, void* u) -> int32_t {
      static_cast<St*>(u)->last = v->number;
      return dg_component_emit(n, dg_event_by_name("rated"), static_cast<int32_t>(v->number), 0, v->number);
    };
    def.call = [](dg_node_t*, int32_t, const dg_value*, int32_t, dg_value* ret, void* u) -> int32_t {
      ret->type = DG_VALUE_FLOAT;
      ret->number = static_cast<float>(++static_cast<St*>(u)->bumps);
      return DG_ERR_OK;
    };
    def.user = &st;
    int32_t kind = 0;
    REQUIRE(dg_register_component(&def, &kind) == DG_ERR_OK);
    CHECK(kind >= DG_COMPONENT_USER_BASE);
    CHECK(dg_register_component(&def, nullptr) == DG_ERR_INVALID_ARGUMENT);
    CHECK(dg_kind_by_name("c_rating") == kind);

    const Reg r;
    dg_node_t* n = dg_create(r.root, kind, nullptr, nullptr, 0);
    REQUIRE(n != nullptr);
    CHECK(st.created == 1);
    const int32_t pid = dg_prop_by_name("stars");
    REQUIRE(pid >= DG_PROP_CUSTOM_BASE);
    REQUIRE(dg_on(n, dg_event_by_name("rated")) == DG_ERR_OK);
    dg_value v{};
    v.size = sizeof(v);
    v.type = DG_VALUE_FLOAT;
    v.number = 4.0F;
    CHECK(dg_node_set_prop(n, static_cast<uint16_t>(pid), &v) == DG_ERR_OK);
    CHECK(st.last == 4.0F);
    dg_value out{};
    out.size = sizeof(out);
    CHECK(dg_node_get_prop(n, pid, &out) == DG_ERR_OK);
    CHECK(out.number == 4.0F);
    dg_value ret{};
    ret.size = sizeof(ret);
    CHECK(dg_call(n, dg_method_by_name("bump"), nullptr, 0, &ret) == DG_ERR_OK);
    CHECK(ret.number == 1.0F);
    dg_event ev[8];
    for (auto& e : ev) e.size = sizeof(dg_event);
    const int32_t got = dg_poll_events(r.app, ev, 8);
    bool seen = false;
    for (int32_t i = 0; i < got; ++i) {
      if (ev[i].node == n && ev[i].kind == static_cast<uint32_t>(dg_event_by_name("rated"))) {
        seen = ev[i].index == 4;
      }
    }
    CHECK(seen);
    CHECK(dg_call(n, DG_METHOD_SCROLL_TO, nullptr, 0, nullptr) == DG_ERR_UNSUPPORTED);
  }
}
