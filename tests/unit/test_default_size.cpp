// Sizing default: a node with no explicit width/height is content-sized.
#include <cstdint>
#include <doctest/doctest.h>
#include "drawgui/abi/drawgui.h"
#include "drawgui/render/prop_ids.generated.h"
#include "dg_test_env.h"

namespace {

struct Rect {
  int x = 0, y = 0, w = 0, h = 0;
};

void set_len(dg_node_t* n, std::uint16_t prop, float v) {
  dg_value val{};
  val.size = sizeof(val);
  val.type = DG_VALUE_LENGTH;
  val.number = v;
  val.bits = DG_LENGTH_UNIT_PX;
  REQUIRE(dg_node_set_prop(n, prop, &val) == DG_ERR_OK);
}

void set_f(dg_node_t* n, std::uint16_t prop, float v) {
  dg_value val{};
  val.size = sizeof(val);
  val.type = DG_VALUE_FLOAT;
  val.number = v;
  REQUIRE(dg_node_set_prop(n, prop, &val) == DG_ERR_OK);
}

void column(dg_node_t* n) {
  dg_value d{};
  d.size = sizeof(d);
  d.type = DG_VALUE_ENUM;
  d.bits = DG_DIRECTION_COLUMN;
  REQUIRE(dg_node_set_prop(n, DG_PROP_DIRECTION, &d) == DG_ERR_OK);
}

struct Scene {
  dg_app_t* app = nullptr;
  dg_node_t* root = nullptr;
  Scene() {
    dg::set_dummy_driver();
    app = dg_app_create(nullptr);
    REQUIRE(app != nullptr);
    REQUIRE(dg_app_add_font(app, DG_TEST_FONT_DIR, "DgTest Latin") == DG_ERR_OK);
    dg_window_opts o{};
    o.size = sizeof(o);
    o.title = "size";
    o.width = 400;
    o.height = 300;
    dg_window_t* w = dg_window_create(app, &o);
    REQUIRE(w != nullptr);
    root = dg_node_create(app, DG_NODE_TYPE_BOX);
    REQUIRE(dg_window_set_root(w, root) == DG_ERR_OK);
    set_len(root, DG_PROP_WIDTH, 400);
    set_len(root, DG_PROP_HEIGHT, 300);
    column(root);
  }
  Scene(const Scene&) = delete;
  Scene& operator=(const Scene&) = delete;
  ~Scene() { dg_app_destroy(app); }
  dg_node_t* add(dg_node_t* parent, std::uint16_t type) {
    dg_node_t* n = dg_node_create(app, type);
    REQUIRE(n != nullptr);
    REQUIRE(dg_node_insert_before(parent, n, nullptr) == DG_ERR_OK);
    return n;
  }
  Rect rect(dg_node_t* n) {
    for (int i = 0; i < 3; ++i) {
      dg_wait_events(app, 5);
    }
    Rect r;
    REQUIRE(dg_node_get_rect(n, &r.x, &r.y, &r.w, &r.h) == DG_ERR_OK);
    return r;
  }
};

}  // namespace

TEST_SUITE("default size") {
  TEST_CASE("an empty default box is 0x0") {
    Scene s;
    dg_node_t* b = s.add(s.root, DG_NODE_TYPE_BOX);
    const Rect r = s.rect(b);
    CHECK(r.w == 0);
    CHECK(r.h == 0);
  }

  TEST_CASE("a default box shrink-wraps its children, nested too") {
    Scene s;
    dg_node_t* outer = s.add(s.root, DG_NODE_TYPE_BOX);
    column(outer);
    set_f(outer, DG_PROP_GAP, 5);
    dg_node_t* a = s.add(outer, DG_NODE_TYPE_BOX);
    dg_node_t* inner = s.add(outer, DG_NODE_TYPE_BOX);
    column(inner);
    dg_node_t* c = s.add(inner, DG_NODE_TYPE_BOX);
    set_len(a, DG_PROP_WIDTH, 50);
    set_len(a, DG_PROP_HEIGHT, 20);
    set_len(c, DG_PROP_WIDTH, 30);
    set_len(c, DG_PROP_HEIGHT, 10);
    const Rect inner_r = s.rect(inner);
    CHECK(inner_r.w == 30);
    CHECK(inner_r.h == 10);
    const Rect outer_r = s.rect(outer);
    CHECK(outer_r.h == 20 + 5 + 10);
    CHECK(outer_r.w >= 50);
    CHECK(outer_r.w <= 400);
  }

  TEST_CASE("explicit sizes are unchanged") {
    Scene s;
    dg_node_t* b = s.add(s.root, DG_NODE_TYPE_BOX);
    set_len(b, DG_PROP_WIDTH, 77);
    set_len(b, DG_PROP_HEIGHT, 33);
    const Rect r = s.rect(b);
    CHECK(r.w == 77);
    CHECK(r.h == 33);
  }

  TEST_CASE("default texts are line-high; a column of two is the sum plus gap") {
    Scene s;
    dg_node_t* col = s.add(s.root, DG_NODE_TYPE_BOX);
    column(col);
    set_f(col, DG_PROP_GAP, 7);
    dg_node_t* t1 = s.add(col, DG_NODE_TYPE_LABEL);
    dg_node_t* t2 = s.add(col, DG_NODE_TYPE_LABEL);
    REQUIRE(dg_node_set_text(t1, DG_PROP_TEXT, "Hello", 5) == DG_ERR_OK);
    REQUIRE(dg_node_set_text(t2, DG_PROP_TEXT, "Hello world, longer", 19) == DG_ERR_OK);
    const Rect r1 = s.rect(t1);
    const Rect r2 = s.rect(t2);
    const Rect rc = s.rect(col);
    CHECK(r1.h > 0);
    CHECK(r1.h == r2.h);
    CHECK(r2.w > r1.w);
    CHECK(rc.h == r1.h + r2.h + 7);
    CHECK(rc.w >= r2.w);
  }
}
