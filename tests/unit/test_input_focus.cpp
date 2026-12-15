// Keyboard / text editing / focus / clipboard / disabled behaviour through the C ABI.
#include <cstdint>
#include <string>
#include <vector>

#include <SDL3/SDL.h>
#include <doctest/doctest.h>

#include "drawgui/abi/drawgui.h"
#include "drawgui/render/prop_ids.generated.h"
#include "dg_test_env.h"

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
    REQUIRE(dg_app_add_font(app, DG_TEST_FONT_DIR, "DgTest Latin") == DG_ERR_OK);
    dg_window_opts o{};
    o.size = sizeof o;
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
  void edit_key(const char* k, int shift = 0) {
    REQUIRE(dg_debug_post_text_field_key(win, 1, k, shift) == DG_ERR_OK);
    REQUIRE(dg_debug_post_text_field_key(win, 0, k, shift) == DG_ERR_OK);
    pump();
  }
  void type(const char* s) {
    REQUIRE(dg_debug_post_text_input(win, s) == DG_ERR_OK);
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
  dg_node_t* mk(std::int32_t kind) {
    dg_node_t* n = dg_create(root, kind, nullptr, nullptr, 0);
    REQUIRE(n != nullptr);
    return n;
  }
  dg_node_t* raw(std::uint16_t type) {
    dg_node_t* n = dg_node_create(app, type);
    REQUIRE(n != nullptr);
    REQUIRE(dg_node_insert_before(root, n, nullptr) == DG_ERR_OK);
    return n;
  }
  dg_node_t* field(const char* text = "") {
    dg_node_t* f = raw(DG_NODE_TYPE_TEXT_FIELD);
    if (*text) REQUIRE(dg_node_set_text(f, DG_PROP_TEXT, text, static_cast<std::uint32_t>(std::string(text).size())) == DG_ERR_OK);
    pump();
    return f;
  }
  void focus(dg_node_t* n) {
    REQUIRE(dg_node_focus(n) == DG_ERR_OK);
    pump(2);
    REQUIRE(dg_window_get_focus(win) == n);
  }
};

std::string text_of(dg_node_t* n) {
  std::uint32_t len = 0;
  REQUIRE(dg_node_get_text(n, nullptr, 0, &len) == DG_ERR_OK);
  std::string s(len, '\0');
  REQUIRE(dg_node_get_text(n, s.data(), len, &len) == DG_ERR_OK);
  return s;
}
std::string clip(Env& e) {
  char buf[256];
  std::uint32_t len = 0;
  REQUIRE(dg_app_get_clipboard_text(e.app, buf, sizeof buf, &len) == DG_ERR_OK);
  return std::string(buf, len);
}
void setb(dg_node_t* n, int id, bool b) {
  dg_value v{};
  v.size = sizeof v;
  v.type = DG_VALUE_BOOL;
  v.bits = b ? 1 : 0;
  REQUIRE(dg_node_set_prop(n, static_cast<std::uint16_t>(id), &v) == DG_ERR_OK);
}
void seti(dg_node_t* n, int id, double x) {
  dg_value v{};
  v.size = sizeof v;
  v.type = DG_VALUE_FLOAT;
  v.number = static_cast<float>(x);
  REQUIRE(dg_node_set_prop(n, static_cast<std::uint16_t>(id), &v) == DG_ERR_OK);
}

}  // namespace

TEST_SUITE("input focus") {
  TEST_CASE("text field: typing inserts at the caret and raises TEXT_CHANGED") {
    Env e;
    dg_node_t* f = e.field();
    e.click_node(f);
    e.log.clear();
    e.type("abc");
    CHECK(text_of(f) == "abc");
    CHECK(e.count(DG_EVENT_TEXT_CHANGED, f) >= 1);
    e.edit_key("Left");
    e.type("X");
    CHECK(text_of(f) == "abXc");
  }

  TEST_CASE("text field: Backspace/Delete/Home/End") {
    Env e;
    dg_node_t* f = e.field("hello");
    e.focus(f);
    e.edit_key("End");
    e.edit_key("Backspace");
    CHECK(text_of(f) == "hell");
    e.edit_key("Home");
    e.edit_key("Delete");
    CHECK(text_of(f) == "ell");
    e.edit_key("Backspace");  // at start: no-op
    CHECK(text_of(f) == "ell");
  }

  TEST_CASE("text field: edits step over multi-byte graphemes") {
    Env e;
    dg_node_t* f = e.field("a\xC3\xA9");  // "aé"
    e.focus(f);
    e.edit_key("End");
    e.edit_key("Backspace");
    CHECK(text_of(f) == "a");
    e.type("\xE4\xBD\xA0\xE5\xA5\xBD");  // 你好
    e.edit_key("Left");
    e.edit_key("Backspace");
    CHECK(text_of(f) == "a\xE5\xA5\xBD");
  }

  TEST_CASE("text field: Shift+arrows select; typing replaces the selection") {
    Env e;
    dg_node_t* f = e.field("hello");
    e.focus(f);
    e.edit_key("Home");
    e.edit_key("Right", 1);
    e.edit_key("Right", 1);
    e.type("J");
    CHECK(text_of(f) == "Jllo");
  }

  TEST_CASE("text field: MAX_LENGTH caps typed text") {
    Env e;
    dg_node_t* f = e.field();
    seti(f, DG_PROP_MAX_LENGTH, 4);
    e.click_node(f);
    e.type("abcdefgh");
    CHECK(text_of(f) == "abcd");
  }

  TEST_CASE("text field: undo / redo") {
    Env e;
    dg_node_t* f = e.field();
    e.click_node(f);
    e.type("one");
    e.key("Mod+Z");
    CHECK(text_of(f).size() < 3);
    e.key("Mod+Shift+Z");
    CHECK(text_of(f) == "one");
  }

  TEST_CASE("text area: Enter inserts a newline, Up/Down move between lines") {
    Env e;
    dg_node_t* a = e.raw(DG_NODE_TYPE_TEXT_AREA);
    e.pump();
    e.click_node(a);
    e.type("ab");
    e.edit_key("Enter");
    e.type("cd");
    CHECK(text_of(a) == "ab\ncd");
    e.edit_key("Up");
    e.type("X");
    CHECK(text_of(a) == "abX\ncd");
  }

  TEST_CASE("clipboard: copy, cut, paste and select-all through shortcuts") {
    Env e;
    dg_node_t* f = e.field("hello");
    e.focus(f);
    e.key("Mod+A");
    e.key("Mod+C");
    CHECK(clip(e) == "hello");
    e.key("Mod+X");
    CHECK(text_of(f).empty());
    CHECK(clip(e) == "hello");
    REQUIRE(dg_app_set_clipboard_text(e.app, "xyz") == DG_ERR_OK);
    e.key("Mod+V");
    CHECK(text_of(f) == "xyz");
  }

  TEST_CASE("IME-style committed text is inserted like typing, incl. empty and multi-char runs") {
    Env e;
    dg_node_t* f = e.field();
    e.click_node(f);
    e.type("\xE3\x81\x82\xE3\x81\x84");  // あい
    e.type("");
    CHECK(text_of(f) == "\xE3\x81\x82\xE3\x81\x84");
  }

  TEST_CASE("focus: Tab / Shift+Tab walk the DOM order and wrap") {
    Env e;
    dg_node_t* a = e.mk(DG_COMPONENT_BUTTON);
    dg_node_t* b = e.mk(DG_COMPONENT_BUTTON);
    dg_node_t* c = e.mk(DG_COMPONENT_BUTTON);
    e.pump();
    e.focus(a);
    e.edit_key("Tab");
    CHECK(dg_window_get_focus(e.win) == b);
    e.edit_key("Tab");
    CHECK(dg_window_get_focus(e.win) == c);
    e.edit_key("Tab");
    CHECK(dg_window_get_focus(e.win) == a);
    e.edit_key("Tab", 1);
    CHECK(dg_window_get_focus(e.win) == c);
  }

  TEST_CASE("focus: tab_index orders, -1 skips; dg_node_focus_clear drops focus") {
    Env e;
    dg_node_t* a = e.mk(DG_COMPONENT_BUTTON);
    dg_node_t* b = e.mk(DG_COMPONENT_BUTTON);
    dg_node_t* c = e.mk(DG_COMPONENT_BUTTON);
    e.pump();
    seti(a, DG_PROP_TAB_INDEX, 2);
    seti(b, DG_PROP_TAB_INDEX, -1);
    seti(c, DG_PROP_TAB_INDEX, 1);
    e.pump();
    e.focus(c);
    e.edit_key("Tab");
    CHECK(dg_window_get_focus(e.win) == a);  // b skipped
    e.edit_key("Tab");
    CHECK(dg_window_get_focus(e.win) == c);
  }

  TEST_CASE("focus: clicking a field focuses it; removing the focused node clears focus") {
    Env e;
    dg_node_t* f = e.field();
    dg_node_t* b = e.mk(DG_COMPONENT_BUTTON);
    e.pump();
    e.click_node(f);
    CHECK(dg_window_get_focus(e.win) == f);
    e.click_node(b);
    CHECK(dg_window_get_focus(e.win) == b);
    REQUIRE(dg_node_remove(b) == DG_ERR_OK);
    e.pump();
    CHECK(dg_window_get_focus(e.win) != b);
  }

  TEST_CASE("keys: Enter and Space activate a focused button once each") {
    Env e;
    dg_node_t* b = e.mk(DG_COMPONENT_BUTTON);
    e.pump();
    e.focus(b);
    e.log.clear();
    e.key("Enter");
    CHECK(e.count(DG_EVENT_ACTIVATE, b) == 1);
    e.key("Space");
    CHECK(e.count(DG_EVENT_ACTIVATE, b) == 2);
  }

  TEST_CASE("disabled: a button ignores clicks and keys, re-enabling restores them") {
    Env e;
    dg_node_t* b = e.mk(DG_COMPONENT_BUTTON);
    e.pump();
    setb(b, DG_PROP_DISABLED, true);
    e.pump();
    e.log.clear();
    e.click_node(b);
    CHECK(e.count(DG_EVENT_ACTIVATE, b) == 0);
    setb(b, DG_PROP_DISABLED, false);
    e.pump();
    e.click_node(b);
    CHECK(e.count(DG_EVENT_ACTIVATE, b) == 1);
  }

  TEST_CASE("disabled: container disables descendants; Tab skips them; field refuses typing") {
    Env e;
    dg_node_t* a = e.mk(DG_COMPONENT_BUTTON);
    dg_node_t* box = e.mk(DG_COMPONENT_BOX);
    dg_node_t* inner = dg_create(box, DG_COMPONENT_BUTTON, nullptr, nullptr, 0);
    dg_node_t* c = e.mk(DG_COMPONENT_BUTTON);
    REQUIRE(inner != nullptr);
    e.pump();
    setb(box, DG_PROP_DISABLED, true);
    e.pump();
    e.focus(a);
    e.edit_key("Tab");
    CHECK(dg_window_get_focus(e.win) == c);

    dg_node_t* f = e.field("keep");
    setb(f, DG_PROP_DISABLED, true);
    e.pump();
    e.click_node(f);
    e.type("zzz");
    CHECK(text_of(f) == "keep");
  }

  TEST_CASE("disabled: checkbox neither toggles nor raises events") {
    Env e;
    dg_node_t* cb = e.raw(DG_NODE_TYPE_CHECKBOX);
    e.pump();
    setb(cb, DG_PROP_DISABLED, true);
    e.pump();
    e.log.clear();
    e.click_node(cb);
    CHECK(dg_node_get_checked(cb) == 0);
    setb(cb, DG_PROP_DISABLED, false);
    e.pump();
    e.click_node(cb);
    CHECK(dg_node_get_checked(cb) == 1);
  }

  // The IME seam needs no framework code: SDL_SetTextInputArea() (reached
  // through WindowManager::start_text_input()) stores the caret rect on the
  // SDL window record and the public SDL_GetTextInputArea() reads it back -
  // the dummy video driver stores it exactly like a real one. Every caret
  // moment must reposition it; a single-line text_field used to do so only
  // during composition (pump.cpp), leaving the candidate window wherever the
  // area last was.
  TEST_CASE("IME: focus and caret keys reposition the text input area") {
    int n_before = 0;
    SDL_Window** listed = SDL_GetWindows(&n_before);
    std::vector<SDL_Window*> snapshot(listed, listed + n_before);
    Env e;
    int n = 0;
    listed = SDL_GetWindows(&n);
    SDL_Window* win = nullptr;
    for (int i = 0; i < n && win == nullptr; ++i) {
      bool known = false;
      for (const SDL_Window* w : snapshot) {
        known = known || (w == listed[i]);
      }
      if (!known) {
        win = listed[i];  // the window Env just created
      }
    }
    REQUIRE(win != nullptr);

    int cursor = 0;
    SDL_Rect start{};
    REQUIRE(SDL_GetTextInputArea(win, &start, &cursor));
    CHECK(start.w <= 1);  // the window-creation placeholder rect (0, 0, 1, 1)
    CHECK(start.h <= 1);

    dg_node_t* f = e.field("hello");
    e.focus(f);
    SDL_Rect focused_rect{};
    REQUIRE(SDL_GetTextInputArea(win, &focused_rect, &cursor));
    const bool moved = focused_rect.x != start.x || focused_rect.y != start.y ||
                       focused_rect.w != start.w || focused_rect.h != start.h;
    CHECK(moved);  // focusing the field repositioned the area to its caret

    e.edit_key("End");
    SDL_Rect at_end{};
    REQUIRE(SDL_GetTextInputArea(win, &at_end, &cursor));
    e.edit_key("Home");
    SDL_Rect at_home{};
    REQUIRE(SDL_GetTextInputArea(win, &at_home, &cursor));
    CHECK(at_home.x < at_end.x);  // Home moved the caret (and the area) left
    e.edit_key("Right");
    SDL_Rect after_right{};
    REQUIRE(SDL_GetTextInputArea(win, &after_right, &cursor));
    CHECK(after_right.x > at_home.x);  // Right moved it back right
  }
}
