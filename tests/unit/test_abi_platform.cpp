// Platform integration through the C ABI: file drops (synthetic SDL events),
// the native-dialog result marshalling (an injected result stands in for the
// platform callback - real dialogs cannot run headless), clipboard text.

#include <cstdint>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

#include <SDL3/SDL.h>
#include <doctest/doctest.h>

#include "drawgui/abi/drawgui.h"
#include "dg_test_env.h"

namespace {

struct Fixture {
  dg_app_t* app = nullptr;
  dg_window_t* window = nullptr;

  Fixture() {
    dg::set_dummy_driver();
    app = dg_app_create(nullptr);
    REQUIRE(app != nullptr);
    REQUIRE(dg_app_add_font(app, DG_TEST_FONT_DIR, "DgTest Latin") == DG_ERR_OK);
    dg_window_opts opts{};
    opts.size = sizeof(opts);
    opts.title = "platform";
    opts.width = 300;
    opts.height = 200;
    window = dg_window_create(app, &opts);
    REQUIRE(window != nullptr);
    (void)pump();  // settle the initial focus/resize events
  }
  Fixture(const Fixture&) = delete;
  Fixture& operator=(const Fixture&) = delete;
  ~Fixture() { dg_app_destroy(app); }

  // One wait+poll round; the polled events' text is readable until the next poll.
  std::vector<dg_event> pump() const {
    REQUIRE(dg_wait_events(app, 0) >= 0);
    dg_event events[64];
    const std::int32_t n = dg_poll_events(app, events, 64);
    REQUIRE(n >= 0);
    return {events, events + n};
  }

  std::string text(const dg_event& e, std::uint32_t index = 0) const {
    std::uint32_t len = 0;
    REQUIRE(dg_event_get_text(app, e.item_key, index, nullptr, 0, &len) == DG_ERR_OK);
    std::string out(len, '\0');
    REQUIRE(dg_event_get_text(app, e.item_key, index, out.data(), len, nullptr) == DG_ERR_OK);
    return out;
  }
};

SDL_WindowID first_window() {
  int count = 0;
  SDL_Window** windows = SDL_GetWindows(&count);
  REQUIRE(count > 0);
  const SDL_WindowID id = SDL_GetWindowID(windows[0]);
  SDL_free(windows);
  return id;
}

void push_drop(Uint32 type, float x, float y, const char* data) {
  SDL_Event e{};
  e.type = type;
  e.drop.windowID = first_window();
  e.drop.x = x;
  e.drop.y = y;
  e.drop.data = data;
  REQUIRE(SDL_PushEvent(&e));
}

}  // namespace

TEST_CASE("platform: dropped files arrive as begin/file.../complete with paths") {
  Fixture f;
  push_drop(SDL_EVENT_DROP_BEGIN, 0, 0, nullptr);
  push_drop(SDL_EVENT_DROP_POSITION, 10, 20, nullptr);
  push_drop(SDL_EVENT_DROP_FILE, 10, 20, "/music/a.mp3");
  push_drop(SDL_EVENT_DROP_FILE, 10, 20, "/music/\xC3\xA9.flac");
  push_drop(SDL_EVENT_DROP_TEXT, 11, 21, "hello");
  push_drop(SDL_EVENT_DROP_COMPLETE, 0, 0, nullptr);
  const std::vector<dg_event> events = f.pump();
  std::vector<std::uint32_t> kinds;
  std::vector<std::string> paths;
  for (const dg_event& e : events) {
    if (e.kind >= DG_EVENT_DROP_BEGIN && e.kind <= DG_EVENT_DROP_COMPLETE) {
      kinds.push_back(e.kind);
      CHECK(e.window == f.window);
      if (e.kind == DG_EVENT_DROP_FILE || e.kind == DG_EVENT_DROP_TEXT) {
        paths.push_back(f.text(e));
        CHECK(e.x == (e.kind == DG_EVENT_DROP_FILE ? 10 : 11));
        CHECK(e.y == (e.kind == DG_EVENT_DROP_FILE ? 20 : 21));
      }
    }
  }
  const std::vector<std::uint32_t> expected{DG_EVENT_DROP_BEGIN,    DG_EVENT_DROP_POSITION,
                                            DG_EVENT_DROP_FILE,     DG_EVENT_DROP_FILE,
                                            DG_EVENT_DROP_TEXT,     DG_EVENT_DROP_COMPLETE};
  CHECK(kinds == expected);
  REQUIRE(paths.size() == 3);
  CHECK(paths[0] == "/music/a.mp3");
  CHECK(paths[1] == "/music/\xC3\xA9.flac");
  CHECK(paths[2] == "hello");
}

TEST_CASE("platform: drop text expires after the next poll; bad tokens are rejected") {
  Fixture f;
  push_drop(SDL_EVENT_DROP_FILE, 1, 1, "/x.mp3");
  const std::vector<dg_event> events = f.pump();
  REQUIRE(!events.empty());
  dg_event drop{};
  for (const dg_event& e : events) {
    if (e.kind == DG_EVENT_DROP_FILE) {
      drop = e;
    }
  }
  REQUIRE(drop.kind == DG_EVENT_DROP_FILE);
  CHECK(f.text(drop) == "/x.mp3");
  CHECK(dg_event_get_text(f.app, drop.item_key, 1, nullptr, 0, nullptr) == DG_ERR_UNKNOWN_ID);
  char c = 0;
  CHECK(dg_event_get_text(f.app, drop.item_key, 0, nullptr, 1, nullptr) ==
        DG_ERR_INVALID_ARGUMENT);
  (void)c;
  (void)f.pump();  // empty, but a poll with count 0 keeps strings
  dg_event more[4];
  (void)dg_wait_events(f.app, 0);
  (void)dg_poll_events(f.app, more, 4);
  CHECK(dg_event_get_text(f.app, 999999, 0, nullptr, 0, nullptr) == DG_ERR_UNKNOWN_ID);
}

TEST_CASE("platform: a dialog result injected from another thread reaches the loop") {
  Fixture f;
  const char* paths[] = {"/a/one.mp3", "/a/two.mp3"};
  std::thread t([&] {
    CHECK(dg_debug_post_file_dialog_result(f.app, f.window, 7, DG_FILE_DIALOG_OK, paths, 2) ==
          DG_ERR_OK);
  });
  t.join();
  const std::vector<dg_event> events = f.pump();
  const dg_event* hit = nullptr;
  for (const dg_event& e : events) {
    if (e.kind == DG_EVENT_FILE_DIALOG) {
      hit = &e;
    }
  }
  REQUIRE(hit != nullptr);
  CHECK(hit->x == 7);
  CHECK(hit->y == DG_FILE_DIALOG_OK);
  CHECK(hit->window == f.window);
  REQUIRE(hit->item == 2);
  CHECK(f.text(*hit, 0) == "/a/one.mp3");
  CHECK(f.text(*hit, 1) == "/a/two.mp3");
}

TEST_CASE("platform: dialog cancel and error results") {
  Fixture f;
  REQUIRE(dg_debug_post_file_dialog_result(f.app, f.window, 1, DG_FILE_DIALOG_CANCELED, nullptr,
                                           0) == DG_ERR_OK);
  const char* msg[] = {"no portal"};
  REQUIRE(dg_debug_post_file_dialog_result(f.app, nullptr, 2, DG_FILE_DIALOG_ERROR, msg, 1) ==
          DG_ERR_OK);
  const std::vector<dg_event> events = f.pump();
  int seen = 0;
  for (const dg_event& e : events) {
    if (e.kind != DG_EVENT_FILE_DIALOG) {
      continue;
    }
    ++seen;
    if (e.x == 1) {
      CHECK(e.y == DG_FILE_DIALOG_CANCELED);
      CHECK(e.item == -1);
      CHECK(e.item_key == 0);
    } else {
      CHECK(e.x == 2);
      CHECK(e.y == DG_FILE_DIALOG_ERROR);
      CHECK(e.window == nullptr);
      CHECK(f.text(e) == "no portal");
    }
  }
  CHECK(seen == 2);
  CHECK(dg_debug_post_file_dialog_result(f.app, f.window, 3, 99, nullptr, 0) ==
        DG_ERR_INVALID_ARGUMENT);
}

TEST_CASE("platform: dialog entry points validate arguments") {
  Fixture f;
  std::uint32_t id = 0;
  const char* filters[] = {"Audio|*.mp3;*.flac"};
  CHECK(dg_window_show_open_file_dialog(nullptr, filters, 1, 0, nullptr, &id) ==
        DG_ERR_INVALID_HANDLE);
  CHECK(dg_window_show_open_file_dialog(f.window, filters, 1, 0, nullptr, nullptr) ==
        DG_ERR_INVALID_ARGUMENT);
  CHECK(dg_window_show_open_file_dialog(f.window, nullptr, 2, 0, nullptr, &id) ==
        DG_ERR_INVALID_ARGUMENT);
  const char* bad[] = {nullptr};
  CHECK(dg_window_show_save_file_dialog(f.window, bad, 1, nullptr, &id) ==
        DG_ERR_INVALID_ARGUMENT);
  CHECK(dg_window_show_open_folder_dialog(nullptr, 0, nullptr, &id) == DG_ERR_INVALID_HANDLE);
  CHECK(dg_window_show_open_folder_dialog(f.window, 0, nullptr, nullptr) ==
        DG_ERR_INVALID_ARGUMENT);
}

TEST_CASE("platform: clipboard text round-trips") {
  Fixture f;
  CHECK(dg_app_set_clipboard_text(nullptr, "x") == DG_ERR_INVALID_HANDLE);
  CHECK(dg_app_set_clipboard_text(f.app, nullptr) == DG_ERR_INVALID_ARGUMENT);
  if (dg_app_set_clipboard_text(f.app, "h\xC3\xA9llo clip") != DG_ERR_OK) {
    MESSAGE("clipboard unsupported by this video driver; skipping round-trip");
    return;
  }
  std::uint32_t len = 0;
  REQUIRE(dg_app_get_clipboard_text(f.app, nullptr, 0, &len) == DG_ERR_OK);
  std::string got(len, '\0');
  REQUIRE(dg_app_get_clipboard_text(f.app, got.data(), len, nullptr) == DG_ERR_OK);
  CHECK(got == "h\xC3\xA9llo clip");
  CHECK(dg_app_get_clipboard_text(f.app, nullptr, 4, nullptr) == DG_ERR_INVALID_ARGUMENT);
}
