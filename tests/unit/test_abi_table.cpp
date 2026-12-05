// ABI 0.22 TABLE: registry kind, columns, model feed with header sort, SORT_BY / SCROLL_TO,
// raw provider CELL op, parts.
#include <cstdint>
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
  TEST_CASE("kind, columns, parts, errors") {
    Env e;
    CHECK(dg_kind_by_name("table") == DG_COMPONENT_TABLE);
    dg_node_t* t = dg_create(e.root, DG_COMPONENT_TABLE, nullptr, nullptr, 0);
    REQUIRE(t != nullptr);
    CHECK(dg_component_part(t, "header") != nullptr);
    CHECK(dg_component_part(t, "body") != nullptr);
    CHECK(dg_component_part(t, "nope") == nullptr);
    REQUIRE(dg_set_columns(t, "row_height=30 header_height=28\nA\t100\t40\t200\t\tl\ts\nB\t80\t\t\t1\tr\t") ==
            DG_ERR_OK);
    CHECK(dg_component_part(t, "cell:1") != nullptr);
    CHECK(dg_component_part(t, "cell:2") == nullptr);
    char buf[128];
    std::uint32_t len = 0;
    REQUIRE(dg_get_columns(t, buf, sizeof buf, &len) == DG_ERR_OK);
    CHECK(std::string(buf, len) == "0\t-1\t1\t100\t80");
    dg_node_t* plain = dg_create(e.root, DG_COMPONENT_BOX, nullptr, nullptr, 0);
    CHECK(dg_set_columns(plain, "A") == DG_ERR_UNSUPPORTED);
    dg_value v{};
    v.size = sizeof v;
    v.type = DG_VALUE_FLOAT;
    v.number = 0;
    CHECK(dg_call(plain, DG_METHOD_SORT_BY, &v, 1, nullptr) == DG_ERR_UNSUPPORTED);
    CHECK(dg_call(t, DG_METHOD_SORT_BY, &v, 1, nullptr) == DG_ERR_OK);  // sortable col 0
    v.number = 1;
    CHECK(dg_call(t, DG_METHOD_SORT_BY, &v, 1, nullptr) == DG_ERR_NOT_APPLICABLE);  // col 1 not sortable
    v.number = 0;
    REQUIRE(dg_call(t, DG_METHOD_SORT_BY, &v, 1, nullptr) == DG_ERR_OK);
    v.number = -1;  // clear the sort indicator
    CHECK(dg_call(t, DG_METHOD_SORT_BY, &v, 1, nullptr) == DG_ERR_OK);
    REQUIRE(dg_get_columns(t, buf, sizeof buf, &len) == DG_ERR_OK);
    CHECK(std::string(buf, len).substr(0, 4) == "0\t-1");
    v.number = 0;  // restore the sort for the checks below
    REQUIRE(dg_call(t, DG_METHOD_SORT_BY, &v, 1, nullptr) == DG_ERR_OK);
    v.number = 1;
    dg_value two[2] = {};
    two[0].size = two[1].size = sizeof(dg_value);
    two[0].type = two[1].type = DG_VALUE_FLOAT;
    two[0].number = 0;
    two[1].number = 150;
    CHECK(dg_call(t, DG_METHOD_SET_COLUMN_WIDTH, two, 2, nullptr) == DG_ERR_OK);
    REQUIRE(dg_get_columns(t, buf, sizeof buf, &len) == DG_ERR_OK);
    CHECK(std::string(buf, len) == "0\t0\t1\t150\t80");  // clamped to max 200? 150 <= 200
  }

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
