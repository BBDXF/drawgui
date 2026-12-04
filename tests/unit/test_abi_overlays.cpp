// ABI 0.28: DROPDOWN, MENU/MENUBAR, TOOLTIP, DIALOG, TABS - injected keys, text and pointer.
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <string>
#include <thread>
#include <vector>

#include <doctest/doctest.h>

#include "drawgui/abi/drawgui.h"
#include "drawgui/render/prop_ids.generated.h"
#include "drawgui/ui/ui_context.h"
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

  TEST_CASE("menubar: title click opens, Right switches menu") {
    Env e;
    dg_node_t* bar = dg_create(e.root, DG_COMPONENT_MENUBAR, nullptr, nullptr, 0);
    REQUIRE(bar != nullptr);
    REQUIRE(dg_set_items(bar, "1\tFile\n>11\tOpen\n>12\tClose\n2\tEdit\n>21\tCopy") == DG_ERR_OK);
    e.pump();
    dg_node_t* t0 = dg_component_part(bar, "title:0");
    REQUIRE(t0 != nullptr);
    e.click_node(t0);
    CHECK(e.open(bar));
    e.key("Right");  // no submenu on Open -> next bar menu (Edit)
    e.key("Enter");
    const dg_event* a = e.last(DG_EVENT_ACTIVATE, bar);
    REQUIRE(a != nullptr);
    CHECK(a->key == 21);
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

  TEST_CASE("tooltip shows on hover while a dropdown is open (not over its popup)") {
    Env e;
    dg_node_t* b = dg_create(e.root, DG_COMPONENT_BUTTON, nullptr, nullptr, 0);
    dg_node_set_text(b, DG_PROP_TEXT, "Hover me", 8);
    dg_node_t* tip = dg_create(b, DG_COMPONENT_TOOLTIP, nullptr, nullptr, 0);
    REQUIRE(tip != nullptr);
    setp(tip, DG_PROP_DELAY, val(DG_VALUE_FLOAT, 50));
    dg_node_set_text(tip, DG_PROP_TEXT, "tip", 3);
    dg_node_t* dd = dg_create(e.root, DG_COMPONENT_DROPDOWN, nullptr, nullptr, 0);
    REQUIRE(dg_set_items(dd, "1\tOne\n2\tTwo") == DG_ERR_OK);
    e.pump();
    REQUIRE(dg_call(dd, DG_METHOD_OPEN, nullptr, 0, nullptr) == DG_ERR_OK);
    e.pump();
    REQUIRE(e.open(dd));
    std::int32_t x = 0, y = 0, w = 0, h = 0;
    REQUIRE(dg_node_get_rect(b, &x, &y, &w, &h) == DG_ERR_OK);
    REQUIRE(dg_debug_warp_pointer(e.win, x + w / 2, y + h / 2) == DG_ERR_OK);
    const auto t0 = std::chrono::steady_clock::now();
    while (!e.open(tip) && std::chrono::steady_clock::now() - t0 < std::chrono::seconds(2)) {
      REQUIRE(dg_wait_events(e.app, 100) >= 0);
      dg_event ev[16];
      const auto n = dg_poll_events(e.app, ev, 16);
      e.log.insert(e.log.end(), ev, ev + n);
    }
    CHECK(e.open(tip));
  }

  TEST_CASE("tabs: click, arrow keys, add/remove item, panels") {
    Env e;
    dg_node_t* t = dg_create(e.root, DG_COMPONENT_TABS, nullptr, nullptr, 0);
    REQUIRE(t != nullptr);
    REQUIRE(dg_set_items(t, "1\tOne\n2\tTwo\n3\tThree") == DG_ERR_OK);
    e.pump();
    CHECK(e.selected(t) == 1);  // first selected automatically
    dg_node_t* tab0 = dg_component_part(t, "tab:0");
    dg_node_t* tab2 = dg_component_part(t, "tab:2");
    REQUIRE(tab0 != nullptr);
    REQUIRE(tab2 != nullptr);
    CHECK(dg_component_part(t, "indicator") != nullptr);
    CHECK(dg_component_part(t, "panel:2") != nullptr);
    e.click_node(tab0);
    REQUIRE(dg_node_focus(tab0) == DG_ERR_OK);
    e.pump();
    e.log.clear();
    e.key("Right");
    CHECK(e.selected(t) == 2);
    CHECK(e.count(DG_EVENT_SELECT, t) == 1);
    e.key("Right");
    e.key("Right");  // wraps to One
    CHECK(e.selected(t) == 1);
    e.key("Left");   // wraps to Three
    CHECK(e.selected(t) == 3);
    dg_node_set_text(t, DG_PROP_ITEM_TEXT, "Four", 4);
    dg_value a = val(DG_VALUE_FLOAT, 4);
    REQUIRE(dg_call(t, DG_METHOD_ADD_ITEM, &a, 1, nullptr) == DG_ERR_OK);
    e.pump();
    CHECK(dg_component_part(t, "tab:3") != nullptr);
    dg_value r = val(DG_VALUE_FLOAT, 3);
    REQUIRE(dg_call(t, DG_METHOD_REMOVE_ITEM, &r, 1, nullptr) == DG_ERR_OK);
    e.pump();
    CHECK(dg_component_part(t, "tab:3") == nullptr);
    dg_value n2 = val(DG_VALUE_FLOAT, 2);
    REQUIRE(dg_call(t, DG_METHOD_SELECT, &n2, 1, nullptr) == DG_ERR_OK);
    CHECK(e.selected(t) == 2);
  }

  TEST_CASE("popups shrink to measured content (max-content), tooltip too") {
    Env e(true);
    const auto menu_width = [&](const std::string& items) {
      dg_node_t* m = dg_create(e.root, DG_COMPONENT_MENU, nullptr, nullptr, 0);
      REQUIRE(dg_set_items(m, items.c_str()) == DG_ERR_OK);
      REQUIRE(dg_call(m, DG_METHOD_OPEN, nullptr, 0, nullptr) == DG_ERR_OK);
      e.pump();
      dg_node_t* pop = dg_component_part(m, "menu");
      REQUIRE(pop != nullptr);
      std::int32_t x, y, w, h;
      REQUIRE(dg_node_get_rect(pop, &x, &y, &w, &h) == DG_ERR_OK);
      REQUIRE(dg_call(m, DG_METHOD_CLOSE, nullptr, 0, nullptr) == DG_ERR_OK);
      e.pump();
      return w;
    };
    const int shortw = menu_width("1\tOpen\n2\tSave");
    const int longw = menu_width("1\tA rather long latin menu entry\n2\tSave");
    const int longer = menu_width("1\tA rather long latin menu entry that goes on and on\n2\tSave");
    CHECK(shortw > 0);
    CHECK(longw > shortw + 40);   // wider with the widest row, not a fixed/estimated width
    CHECK(longer > longw + 40);
    CHECK(longer < 500);          // still shrink-to-fit inside the 500 px window
    std::int32_t x, y, w, h;
    dg_node_t* hb = dg_create(e.root, DG_COMPONENT_BUTTON, nullptr, nullptr, 0);
    dg_node_set_text(hb, DG_PROP_TEXT, "Hover", 5);
    dg_node_t* tip = dg_create(hb, DG_COMPONENT_TOOLTIP, nullptr, nullptr, 0);
    setp(tip, DG_PROP_DELAY, val(DG_VALUE_FLOAT, 20));
    dg_node_set_text(tip, DG_PROP_TEXT, "Hi", 2);
    e.pump();
    REQUIRE(dg_node_get_rect(hb, &x, &y, &w, &h) == DG_ERR_OK);
    REQUIRE(dg_debug_warp_pointer(e.win, x + w / 2, y + h / 2) == DG_ERR_OK);
    for (int i = 0; i < 40 && !e.open(tip); ++i) {
      REQUIRE(dg_wait_events(e.app, 50) >= 0);
      dg_event ev[16];
      dg_poll_events(e.app, ev, 16);
    }
    REQUIRE(e.open(tip));
    e.pump();
    dg_node_t* tp = dg_component_part(tip, "tooltip");
    REQUIRE(tp != nullptr);
    REQUIRE(dg_node_get_rect(tp, &x, &y, &w, &h) == DG_ERR_OK);
    CHECK(w > 0);
    CHECK(w < 100);
  }
}
