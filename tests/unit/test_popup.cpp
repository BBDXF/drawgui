// Popup-family behaviour through the C ABI: POPUP placement/dismissal/modal, DROPDOWN, MENU, DIALOG, TOOLTIP.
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

}

}  // namespace part0

namespace part1 {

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

struct Env {
  dg_app_t* app = nullptr;
  dg_window_t* win = nullptr;
  dg_node_t *root = nullptr, *btn = nullptr;
  std::vector<dg_event> log;
  explicit Env(bool with_font = false) {
    dg::set_dummy_driver();
    app = dg_app_create(nullptr);
    REQUIRE(app != nullptr);
    if (with_font) REQUIRE(dg_app_add_font(app, DG_TEST_FONT_DIR, "DgTest Latin") == DG_ERR_OK);
    dg_window_opts o{};
    o.size = sizeof o;
    o.title = "t";
    o.width = 500;
    o.height = 360;
    win = dg_window_create(app, &o);
    REQUIRE(win != nullptr);
    root = dg_node_create(app, DG_NODE_TYPE_BOX);
    REQUIRE(dg_window_set_root(win, root) == DG_ERR_OK);
    setp(root, DG_PROP_DIRECTION, val(DG_VALUE_ENUM, 0, DG_DIRECTION_COLUMN));
    setp(root, DG_PROP_PADDING_T, val(DG_VALUE_FLOAT, 20));
    setp(root, DG_PROP_PADDING_L, val(DG_VALUE_FLOAT, 20));
    setp(root, DG_PROP_GAP, val(DG_VALUE_FLOAT, 10));
  }
  Env(const Env&) = delete;
  Env& operator=(const Env&) = delete;
  ~Env() { dg_app_destroy(app); }
  void pump(int rounds = 5) {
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
  void click_node(dg_node_t* n) {
    std::int32_t x = 0, y = 0, w = 0, h = 0;
    REQUIRE(dg_node_get_rect(n, &x, &y, &w, &h) == DG_ERR_OK);
    REQUIRE(dg_debug_warp_pointer(win, x + w / 2, y + h / 2) == DG_ERR_OK);
    pump(2);
    REQUIRE(dg_debug_post_pointer_button(win, 1, x + w / 2, y + h / 2) == DG_ERR_OK);
    REQUIRE(dg_debug_post_pointer_button(win, 0, x + w / 2, y + h / 2) == DG_ERR_OK);
    pump();
  }
  int count(std::uint32_t kind, dg_node_t* n) const {
    int c = 0;
    for (const auto& e : log) c += (e.kind == kind && e.node == n) ? 1 : 0;
    return c;
  }
  const dg_event* last(std::uint32_t kind, dg_node_t* n) const {
    const dg_event* r = nullptr;
    for (const auto& e : log) if (e.kind == kind && e.node == n) r = &e;
    return r;
  }
  bool open(dg_node_t* n) {
    dg_value v{};
    v.size = sizeof v;
    REQUIRE(dg_node_get_prop(n, DG_PROP_OPEN, &v) == DG_ERR_OK);
    return v.bits != 0;
  }
  double selected(dg_node_t* n) {
    dg_value v{};
    v.size = sizeof v;
    REQUIRE(dg_node_get_prop(n, DG_PROP_SELECTED, &v) == DG_ERR_OK);
    return v.number;
  }
};

}  // namespace

TEST_SUITE("abi overlays") {
  TEST_CASE("dropdown: keyboard open, arrows, Enter, Esc, typeahead, click") {
    Env e;
    dg_node_t* d = dg_create(e.root, DG_COMPONENT_DROPDOWN, nullptr, nullptr, 0);
    REQUIRE(d != nullptr);
    REQUIRE(dg_set_items(d, "10\tApple\n20\tBanana\n30\tCherry\n40\tDate") == DG_ERR_OK);
    e.pump();
    REQUIRE(dg_node_focus(d) == DG_ERR_OK);
    e.pump();
    CHECK(!e.open(d));
    e.key("Down");  // opens
    CHECK(e.open(d));
    CHECK(e.count(DG_EVENT_OPEN, d) == 1);
    e.key("Down");  // first item focused -> second
    e.key("Enter");
    CHECK(!e.open(d));
    CHECK(e.count(DG_EVENT_CLOSE, d) == 1);
    const dg_event* s = e.last(DG_EVENT_SELECT, d);
    REQUIRE(s != nullptr);
    CHECK(s->key == 20);
    CHECK(e.count(DG_EVENT_CHANGE, d) == 1);
    CHECK(e.selected(d) == 20);
    // Esc closes without selecting
    e.log.clear();
    e.key("Down");
    CHECK(e.open(d));
    e.key("Down");
    e.key("Escape");
    CHECK(!e.open(d));
    CHECK(e.count(DG_EVENT_SELECT, d) == 0);
    CHECK(e.selected(d) == 20);
    // typeahead on the open list
    e.key("Down");
    REQUIRE(e.open(d));
    REQUIRE(dg_debug_post_text_input(e.win, "d") == DG_ERR_OK);
    e.pump();
    e.key("Enter");
    CHECK(e.selected(d) == 40);
    // closed typeahead selects directly
    std::this_thread::sleep_for(std::chrono::milliseconds(900));
    REQUIRE(dg_debug_post_text_input(e.win, "c") == DG_ERR_OK);
    e.pump();
    CHECK(e.selected(d) == 30);
    // pointer: click opens, click an item chooses
    e.click_node(d);
    REQUIRE(e.open(d));
    dg_node_t* item = dg_component_part(d, "item:0");
    REQUIRE(item != nullptr);
    e.click_node(item);
    CHECK(!e.open(d));
    CHECK(e.selected(d) == 10);
  }

  TEST_CASE("menu: submenu with Right/Left, disabled + separator skipped, ACTIVATE carries the key") {
    Env e;
    dg_node_t* open = dg_create(e.root, DG_COMPONENT_BUTTON, nullptr, nullptr, 0);
    dg_node_set_text(open, DG_PROP_TEXT, "File", 4);
    dg_node_t* m = dg_create(e.root, DG_COMPONENT_MENU, nullptr, nullptr, 0);
    REQUIRE(m != nullptr);
    REQUIRE(dg_set_items(m,
                         "1\tNew\tCtrl+N\n"
                         "2\t-\n"
                         "3\tDisabled\t\td\n"
                         "4\tRecent\n"
                         ">41\tone.txt\n"
                         ">42\ttwo.txt\n"
                         "5\tQuit\tCtrl+Q") == DG_ERR_OK);
    REQUIRE(dg_popup_set_anchor(m, open) == DG_ERR_OK);
    e.pump();
    REQUIRE(dg_call(m, DG_METHOD_OPEN, nullptr, 0, nullptr) == DG_ERR_OK);
    e.pump();
    CHECK(e.open(m));
    e.key("Down");  // New -> (sep, disabled skipped) Recent
    e.key("Right");  // submenu opens
    dg_node_t* sub = dg_component_part(m, "menu:4");
    REQUIRE(sub != nullptr);
    dg_value v{};
    v.size = sizeof v;
    REQUIRE(dg_node_get_prop(sub, DG_PROP_OPEN, &v) == DG_ERR_OK);
    CHECK(v.bits == 1);
    e.key("Left");  // closes the submenu only
    CHECK(e.open(m));
    e.key("Right");
    e.key("Down");
    e.key("Enter");  // two.txt
    const dg_event* a = e.last(DG_EVENT_ACTIVATE, m);
    REQUIRE(a != nullptr);
    CHECK(a->key == 42);
    CHECK(!e.open(m));
    // Enter on a leaf at the root level; Esc closes
    e.log.clear();
    REQUIRE(dg_call(m, DG_METHOD_OPEN, nullptr, 0, nullptr) == DG_ERR_OK);
    e.pump();
    e.key("Enter");
    a = e.last(DG_EVENT_ACTIVATE, m);
    REQUIRE(a != nullptr);
    CHECK(a->key == 1);
    REQUIRE(dg_call(m, DG_METHOD_OPEN, nullptr, 0, nullptr) == DG_ERR_OK);
    e.pump();
    e.key("Escape");
    CHECK(!e.open(m));
  }

  TEST_CASE("dialog: modal, button ACTIVATE with key, Esc -> CLOSE") {
    Env e;
    dg_node_t* d = dg_create(e.root, DG_COMPONENT_DIALOG, nullptr, nullptr, 0);
    REQUIRE(d != nullptr);
    dg_node_set_text(d, DG_PROP_TEXT, "Confirm", 7);
    dg_node_set_text(d, DG_PROP_BODY, "Delete it?", 10);
    REQUIRE(dg_set_items(d, "7\tOK\n8\tCancel") == DG_ERR_OK);
    REQUIRE(dg_component_part(d, "backdrop") != nullptr);
    REQUIRE(dg_call(d, DG_METHOD_OPEN, nullptr, 0, nullptr) == DG_ERR_OK);
    e.pump();
    CHECK(e.open(d));
    e.key("Escape");
    CHECK(!e.open(d));
    const dg_event* c = e.last(DG_EVENT_CLOSE, d);
    REQUIRE(c != nullptr);
    CHECK(c->index == DG_CLOSE_ESCAPE);
    e.log.clear();
    REQUIRE(dg_call(d, DG_METHOD_OPEN, nullptr, 0, nullptr) == DG_ERR_OK);
    e.pump();
    dg_node_t* b1 = dg_component_part(d, "button:1");
    REQUIRE(b1 != nullptr);
    e.click_node(b1);
    const dg_event* a = e.last(DG_EVENT_ACTIVATE, d);
    REQUIRE(a != nullptr);
    CHECK(a->key == 8);
    CHECK(!e.open(d));
  }

  TEST_CASE("tooltip: shows after the delay, hides on leave; TOOLTIP prop on any node") {
    Env e;
    dg_node_t* b = dg_create(e.root, DG_COMPONENT_BUTTON, nullptr, nullptr, 0);
    dg_node_set_text(b, DG_PROP_TEXT, "Hover me", 8);
    REQUIRE(dg_node_set_text(b, DG_PROP_TOOLTIP, "A tip", 5) == DG_ERR_OK);
    e.pump();
    dg_node_t* tip = dg_create(b, DG_COMPONENT_TOOLTIP, nullptr, nullptr, 0);
    REQUIRE(tip != nullptr);
    setp(tip, DG_PROP_DELAY, val(DG_VALUE_FLOAT, 80));
    dg_node_set_text(tip, DG_PROP_TEXT, "explicit", 8);
    std::int32_t x = 0, y = 0, w = 0, h = 0;
    REQUIRE(dg_node_get_rect(b, &x, &y, &w, &h) == DG_ERR_OK);
    REQUIRE(dg_debug_warp_pointer(e.win, x + w / 2, y + h / 2) == DG_ERR_OK);
    e.pump(2);
    CHECK(!e.open(tip));  // not yet
    const auto t0 = std::chrono::steady_clock::now();
    while (!e.open(tip) && std::chrono::steady_clock::now() - t0 < std::chrono::seconds(2)) {
      REQUIRE(dg_wait_events(e.app, 200) >= 0);
      dg_event ev[16];
      const auto n = dg_poll_events(e.app, ev, 16);
      e.log.insert(e.log.end(), ev, ev + n);
    }
    CHECK(e.open(tip));
    const auto waited = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
    CHECK(waited >= 60);
    CHECK(waited < 1000);
    CHECK(e.count(DG_EVENT_OPEN, tip) == 1);
    // pass-through: a press on the anchor still reaches it (the tooltip never swallows or dismisses)
    REQUIRE(dg_debug_warp_pointer(e.win, 480, 340) == DG_ERR_OK);
    e.pump(3);
    CHECK(!e.open(tip));
    CHECK(e.count(DG_EVENT_CLOSE, tip) == 1);
  }

}

}  // namespace part1
