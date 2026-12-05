// ABI 0.27 POPUP kind: placement (flip/shift), outside-click / Escape dismissal, nesting, modal
// backdrop, focus trap + restore. Injected keys and pointer presses.
#include <cstdint>
#include <vector>

#include <doctest/doctest.h>

#include "drawgui/abi/drawgui.h"
#include "drawgui/render/prop_ids.generated.h"
#include "dg_test_env.h"

namespace {

dg_value val(std::uint32_t type, double n, std::uint32_t bits = 0) {
  dg_value v{};
  v.size = sizeof v;
  v.type = type;
  v.number = static_cast<float>(n);
  v.bits = bits;
  return v;
}
void setp(dg_node_t* n, int id, dg_value v) { REQUIRE(dg_node_set_prop(n, static_cast<std::uint16_t>(id), &v) == DG_ERR_OK); }
void size(dg_node_t* n, double w, double h) {
  setp(n, DG_PROP_WIDTH, val(DG_VALUE_LENGTH, w, DG_LENGTH_UNIT_PX));
  setp(n, DG_PROP_HEIGHT, val(DG_VALUE_LENGTH, h, DG_LENGTH_UNIT_PX));
}

struct Rect { int x = 0, y = 0, w = 0, h = 0; };

struct Env {
  dg_app_t* app = nullptr;
  dg_window_t* win = nullptr;
  dg_node_t *root = nullptr, *field = nullptr, *filler = nullptr, *anchor = nullptr, *under = nullptr;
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
    REQUIRE(dg_window_set_root(win, root) == DG_ERR_OK);
    setp(root, DG_PROP_DIRECTION, val(DG_VALUE_ENUM, 0, DG_DIRECTION_COLUMN));
    field = dg_create(root, DG_COMPONENT_TEXT_FIELD, nullptr, nullptr, 0);
    anchor = dg_create(root, DG_COMPONENT_BUTTON, nullptr, nullptr, 0);   // near the top
    filler = dg_create(root, DG_COMPONENT_BOX, nullptr, nullptr, 0);
    size(filler, 100, 190);
    under = dg_create(root, DG_COMPONENT_BUTTON, nullptr, nullptr, 0);    // near the bottom
    REQUIRE(field != nullptr);
    REQUIRE(anchor != nullptr);
    REQUIRE(under != nullptr);
    dg_node_set_text(anchor, DG_PROP_TEXT, "anchor", 6);
    dg_node_set_text(under, DG_PROP_TEXT, "under", 5);
    pump();
  }
  Env(const Env&) = delete;
  Env& operator=(const Env&) = delete;
  ~Env() { dg_app_destroy(app); }
  void pump(int rounds = 4) {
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
  void click(int x, int y) {
    REQUIRE(dg_debug_warp_pointer(win, x, y) == DG_ERR_OK);
    pump(2);
    REQUIRE(dg_debug_post_pointer_button(win, 1, x, y) == DG_ERR_OK);
    REQUIRE(dg_debug_post_pointer_button(win, 0, x, y) == DG_ERR_OK);
    pump();
  }
  Rect rect(dg_node_t* n) {
    Rect r;
    REQUIRE(dg_node_get_rect(n, &r.x, &r.y, &r.w, &r.h) == DG_ERR_OK);
    return r;
  }
  dg_node_t* popup(dg_node_t* anchor_node, double w, double h, dg_node_t** inner = nullptr) {
    dg_node_t* p = dg_create(root, DG_COMPONENT_POPUP, nullptr, nullptr, 0);
    REQUIRE(p != nullptr);
    dg_node_t* b = dg_create(p, DG_COMPONENT_BUTTON, nullptr, nullptr, 0);
    REQUIRE(b != nullptr);
    size(b, w, h);
    if (inner != nullptr) *inner = b;
    if (anchor_node != nullptr) REQUIRE(dg_popup_set_anchor(p, anchor_node) == DG_ERR_OK);
    return p;
  }
  void open(dg_node_t* p) {
    REQUIRE(dg_call(p, DG_METHOD_OPEN, nullptr, 0, nullptr) == DG_ERR_OK);
    pump();
  }
  bool is_open(dg_node_t* p) {
    dg_value v{};
    v.size = sizeof v;
    REQUIRE(dg_node_get_prop(p, DG_PROP_OPEN, &v) == DG_ERR_OK);
    return v.bits != 0;
  }
  int reason(dg_node_t* p) {
    dg_value v{};
    v.size = sizeof v;
    REQUIRE(dg_node_get_prop(p, DG_PROP_CLOSE_REASON, &v) == DG_ERR_OK);
    return static_cast<int>(v.number);
  }
  int count(std::uint32_t kind, dg_node_t* n) const {
    int c = 0;
    for (const auto& e : log) c += (e.kind == kind && e.node == n) ? 1 : 0;
    return c;
  }
  int close_reason_event(dg_node_t* n) const {
    for (const auto& e : log) if (e.kind == DG_EVENT_CLOSE && e.node == n) return e.index;
    return -1;
  }
};

}  // namespace

TEST_SUITE("abi popup") {
  TEST_CASE("open below the anchor, then dismiss on an outside click") {
    Env e;
    dg_node_t* p = e.popup(e.anchor, 120, 40);
    e.open(p);
    CHECK(e.is_open(p));
    CHECK(e.count(DG_EVENT_OPEN, p) == 1);
    const Rect a = e.rect(e.anchor), r = e.rect(p);
    CHECK(r.w >= 120);
    CHECK(r.y >= a.y + a.h);       // below
    CHECK(r.x == a.x);             // bottom-start
    e.log.clear();
    e.click(380, 280);             // outside
    CHECK_FALSE(e.is_open(p));
    CHECK(e.close_reason_event(p) == DG_CLOSE_OUTSIDE);
    CHECK(e.reason(p) == DG_CLOSE_OUTSIDE);
    // the dismissing press was consumed, nothing below was clicked
    CHECK(e.count(DG_EVENT_CLICK, e.under) == 0);
  }

  TEST_CASE("a press inside the popup does not dismiss it") {
    Env e;
    dg_node_t* inner = nullptr;
    dg_node_t* p = e.popup(e.anchor, 120, 40, &inner);
    e.open(p);
    const Rect r = e.rect(inner);
    e.log.clear();
    e.click(r.x + 5, r.y + 5);
    CHECK(e.is_open(p));
    CHECK(e.count(DG_EVENT_CLICK, inner) >= 1);
  }

  TEST_CASE("Escape closes the topmost popup with reason ESCAPE") {
    Env e;
    dg_node_t* p = e.popup(e.anchor, 100, 30);
    e.open(p);
    e.log.clear();
    e.key("Escape");
    CHECK_FALSE(e.is_open(p));
    CHECK(e.close_reason_event(p) == DG_CLOSE_ESCAPE);
    // dismiss = 0: Escape does nothing
    setp(p, DG_PROP_DISMISS, val(DG_VALUE_BOOL, 0, 0));
    e.open(p);
    e.key("Escape");
    CHECK(e.is_open(p));
    REQUIRE(dg_call(p, DG_METHOD_CLOSE, nullptr, 0, nullptr) == DG_ERR_OK);
    CHECK(e.reason(p) == DG_CLOSE_API);
  }

  TEST_CASE("flips above at the bottom edge and shifts to stay in the window") {
    Env e;
    dg_node_t* p = e.popup(e.under, 120, 90);
    e.open(p);
    const Rect a = e.rect(e.under), r = e.rect(p);
    CHECK(r.y + r.h <= a.y);        // flipped above the anchor
    CHECK(r.y >= 0);
    REQUIRE(dg_call(p, DG_METHOD_CLOSE, nullptr, 0, nullptr) == DG_ERR_OK);
    // wide popup under an anchor at x=0 is fine; a point near the right edge shifts left
    dg_node_t* q = e.popup(nullptr, 150, 30);
    dg_value args[2] = {val(DG_VALUE_FLOAT, 380), val(DG_VALUE_FLOAT, 20)};
    REQUIRE(dg_call(q, DG_METHOD_OPEN, args, 2, nullptr) == DG_ERR_OK);
    e.pump();
    const Rect s = e.rect(q);
    CHECK(s.x + s.w <= 400);
    CHECK(s.x >= 0);
    // placement TOP with room above keeps it above
    REQUIRE(dg_call(q, DG_METHOD_CLOSE, nullptr, 0, nullptr) == DG_ERR_OK);
    setp(q, DG_PROP_PLACEMENT, val(DG_VALUE_ENUM, 0, DG_PLACEMENT_TOP));
    REQUIRE(dg_popup_set_anchor(q, e.under) == DG_ERR_OK);
    e.open(q);
    CHECK(e.rect(q).y + e.rect(q).h <= e.rect(e.under).y);
  }

  TEST_CASE("closing a parent popup closes its children; clicks stack top-down") {
    Env e;
    dg_node_t* inner = nullptr;
    dg_node_t* a = e.popup(e.anchor, 140, 40, &inner);
    e.open(a);
    dg_node_t* b = e.popup(inner, 100, 30);  // opened from inside `a`
    setp(b, DG_PROP_PLACEMENT, val(DG_VALUE_ENUM, 0, DG_PLACEMENT_RIGHT));
    e.open(b);
    CHECK(e.is_open(a));
    CHECK(e.is_open(b));
    const Rect ra = e.rect(a), rb = e.rect(b);
    CHECK(rb.x >= ra.x + ra.w - 1);  // right of the parent
    e.log.clear();
    REQUIRE(dg_call(a, DG_METHOD_CLOSE, nullptr, 0, nullptr) == DG_ERR_OK);
    e.pump();
    CHECK_FALSE(e.is_open(a));
    CHECK_FALSE(e.is_open(b));
    CHECK(e.close_reason_event(b) == DG_CLOSE_PARENT);
    CHECK(e.close_reason_event(a) == DG_CLOSE_API);
    // Escape closes only the top one
    e.open(a);
    e.open(b);
    e.key("Escape");
    CHECK(e.is_open(a));
    CHECK_FALSE(e.is_open(b));
    // a click outside both closes both
    e.open(b);
    e.click(390, 290);
    CHECK_FALSE(e.is_open(a));
    CHECK_FALSE(e.is_open(b));
  }

  TEST_CASE("modal: backdrop blocks clicks below; focus is trapped and restored") {
    Env e;
    REQUIRE(dg_node_focus(e.field) == DG_ERR_OK);
    e.pump(2);
    CHECK(dg_window_get_focus(e.win) == e.field);
    dg_node_t* inner = nullptr;
    dg_node_t* p = e.popup(nullptr, 120, 40, &inner);
    setp(p, DG_PROP_MODAL, val(DG_VALUE_BOOL, 0, 1));
    setp(p, DG_PROP_DISMISS, val(DG_VALUE_BOOL, 0, 0));
    e.open(p);
    CHECK(dg_component_part(p, "backdrop") != nullptr);
    CHECK(dg_window_get_focus(e.win) == inner);  // moved in
    // centred (no anchor)
    const Rect r = e.rect(p);
    CHECK(r.x + r.w / 2 == doctest::Approx(200).epsilon(0.05));
    // the trap: a click on the button below does nothing and the popup stays
    const Rect u = e.rect(e.under);
    e.log.clear();
    e.click(u.x + 3, u.y + 3);
    CHECK(e.count(DG_EVENT_CLICK, e.under) == 0);
    CHECK(e.is_open(p));
    // dismiss on, Escape closes and focus returns to the text field
    setp(p, DG_PROP_DISMISS, val(DG_VALUE_BOOL, 0, 1));
    e.key("Escape");
    CHECK_FALSE(e.is_open(p));
    CHECK(dg_window_get_focus(e.win) == e.field);
    // below works again
    e.log.clear();
    e.click(u.x + 3, u.y + 3);
    CHECK(e.count(DG_EVENT_CLICK, e.under) >= 1);
  }

  TEST_CASE("repositions when the anchor moves") {
    Env e;
    dg_node_t* p = e.popup(e.anchor, 100, 30);
    e.open(p);
    const Rect before = e.rect(p);
    setp(e.anchor, DG_PROP_MARGIN_L, val(DG_VALUE_FLOAT, 60));
    e.pump(6);
    CHECK(e.rect(p).x == before.x + 60);
  }

  TEST_CASE("removing an open popup removes its backdrop and layer state") {
    Env e;
    dg_node_t* p = e.popup(nullptr, 100, 30);
    setp(p, DG_PROP_MODAL, val(DG_VALUE_BOOL, 0, 1));
    e.open(p);
    REQUIRE(dg_node_remove(p) == DG_ERR_OK);
    e.pump();
    e.log.clear();
    const Rect u = e.rect(e.under);
    e.click(u.x + 3, u.y + 3);
    CHECK(e.count(DG_EVENT_CLICK, e.under) >= 1);
  }

  TEST_CASE("text_field focus via dg_call focuses the editor") {
    Env e;
    REQUIRE(dg_call(e.field, DG_METHOD_FOCUS, nullptr, 0, nullptr) == DG_ERR_OK);
    e.pump();
    CHECK(dg_window_get_focus(e.win) == e.field);
  }
}
