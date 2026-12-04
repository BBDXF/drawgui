// LIST at scale: a tall list shows more than 30 rows, dg_list_update_items()
// edits incrementally, and a 100k-row list scrolls within a frame budget.

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

#include <doctest/doctest.h>

#include "drawgui/abi/drawgui.h"
#include "legacy_abi.h"
#include "drawgui/render/prop_ids.generated.h"
#include "dg_test_env.h"

namespace {

dg_value length(float value) {
  dg_value out{};
  out.size = sizeof(dg_value);
  out.type = DG_VALUE_LENGTH;
  out.number = value;
  return out;
}

struct Fixture {
  dg_app_t* app = nullptr;
  dg_window_t* window = nullptr;
  dg_node_t* list = nullptr;

  Fixture(int win_h, int list_h) {
    dg::set_dummy_driver();
    app = dg_app_create(nullptr);
    REQUIRE(app != nullptr);
    REQUIRE(dg_app_add_font(app, DG_TEST_FONT_DIR, "DgTest Latin") == DG_ERR_OK);
    dg_window_opts opts{};
    opts.size = sizeof(opts);
    opts.title = "list scale";
    opts.width = 400;
    opts.height = win_h;
    window = dg_window_create(app, &opts);
    REQUIRE(window != nullptr);
    list = dg_node_create(app, DG_NODE_TYPE_LIST);
    REQUIRE(dg_window_set_root(window, list) == DG_ERR_OK);
    const dg_value w = length(400);
    const dg_value h = length(static_cast<float>(list_h));
    REQUIRE(dg_node_set_prop(list, DG_PROP_WIDTH, &w) == DG_ERR_OK);
    REQUIRE(dg_node_set_prop(list, DG_PROP_HEIGHT, &h) == DG_ERR_OK);
  }
  Fixture(const Fixture&) = delete;
  Fixture& operator=(const Fixture&) = delete;
  ~Fixture() { dg_app_destroy(app); }

  std::vector<dg_event> pump(int rounds = 3) const {
    std::vector<dg_event> all;
    for (int i = 0; i < rounds; ++i) {
      REQUIRE(dg_wait_events(app, 0) >= 0);
      dg_event events[64];
      const std::int32_t n = dg_poll_events(app, events, 64);
      all.insert(all.end(), events, events + n);
    }
    return all;
  }

  void press(int x, int y) const {
    REQUIRE(dg_debug_warp_pointer(window, x, y) == DG_ERR_OK);
    REQUIRE(dg_debug_post_pointer_button_ex(window, 1, x, y, DG_POINTER_BUTTON_PRIMARY, 0) ==
            DG_ERR_OK);
    REQUIRE(dg_debug_post_pointer_button_ex(window, 0, x, y, DG_POINTER_BUTTON_PRIMARY, 0) ==
            DG_ERR_OK);
  }
};

void fill(dg_node_t* list, int n, int height) {
  std::vector<std::string> texts;
  texts.reserve(static_cast<std::size_t>(n));
  for (int i = 0; i < n; ++i) {
    texts.push_back("Track " + std::to_string(i));
  }
  std::vector<const char*> ptrs;
  ptrs.reserve(texts.size());
  for (const std::string& t : texts) {
    ptrs.push_back(t.c_str());
  }
  REQUIRE(dg_list_set_items(list, ptrs.data(), static_cast<std::uint32_t>(n), height) ==
          DG_ERR_OK);
}

int select_at(Fixture& f, int y) {
  f.press(50, y);
  for (const dg_event& e : f.pump()) {
    if (e.kind == DG_EVENT_LIST_SELECT) {
      return static_cast<int>(e.x);
    }
  }
  return -1;
}

}  // namespace

TEST_SUITE("abi list scale") {
  TEST_CASE("a tall list shows more than 30 rows") {
    Fixture f(1100, 1000);  // 1000 / 20 = 50 rows visible
    fill(f.list, 500, 20);
    (void)f.pump();
    // Rows 31..48 are well past the old 30-row cap.
    CHECK(select_at(f, 31 * 20 + 10) == 31);
    CHECK(select_at(f, 45 * 20 + 10) == 45);
    CHECK(select_at(f, 48 * 20 + 10) == 48);
    // And the pool scrolls on: after a wheel the last visible row is a later one.
    REQUIRE(dg_debug_warp_pointer(f.window, 50, 50) == DG_ERR_OK);
    REQUIRE(dg_debug_post_wheel(f.window, 0.0F, -10.0F) == DG_ERR_OK);
    (void)f.pump();
    std::int32_t y = 0;
    REQUIRE(dg_node_get_scroll_offset(f.list, nullptr, &y) == DG_ERR_OK);
    CHECK(y > 0);
    const int top = y / 20;
    CHECK(select_at(f, 990) >= top + 47);
  }

  TEST_CASE("dg_list_update_items edits a range and resizes") {
    Fixture f(400, 300);
    fill(f.list, 100, 20);
    (void)f.pump();
    REQUIRE(dg_list_set_selected(f.list, 3) == DG_ERR_OK);
    const char* edit[] = {"Alpha", nullptr, "Gamma"};
    REQUIRE(dg_list_update_items(f.list, 5, edit, 3, -1) == DG_ERR_OK);
    CHECK(dg_list_get_selected(f.list) == 3);  // kept
    // Grow: new rows exist and are selectable.
    REQUIRE(dg_list_update_items(f.list, 100, edit, 3, 103) == DG_ERR_OK);
    REQUIRE(dg_list_set_selected(f.list, 102) == DG_ERR_OK);
    // Shrink below the selection clears it.
    REQUIRE(dg_list_update_items(f.list, 0, nullptr, 0, 50) == DG_ERR_OK);
    CHECK(dg_list_get_selected(f.list) == -1);
    // Errors.
    CHECK(dg_list_update_items(f.list, 49, edit, 3, -1) == DG_ERR_INVALID_ARGUMENT);
    CHECK(dg_list_update_items(f.list, 0, nullptr, 1, -1) == DG_ERR_INVALID_ARGUMENT);
    CHECK(dg_list_update_items(f.list, 0, nullptr, 0, 1 << 25) == DG_ERR_INVALID_ARGUMENT);
    (void)f.pump();
    REQUIRE(select_at(f, 5 * 20 + 10) == 5);
  }

  TEST_CASE("100k rows scroll within a frame budget") {
    Fixture f(1000, 900);
    const auto t0 = std::chrono::steady_clock::now();
    fill(f.list, 100000, 28);
    (void)f.pump();
    const auto t1 = std::chrono::steady_clock::now();
    REQUIRE(dg_debug_warp_pointer(f.window, 50, 50) == DG_ERR_OK);
    constexpr int kFrames = 300;
    double worst = 0.0;
    double total = 0.0;
    for (int i = 0; i < kFrames; ++i) {
      const auto a = std::chrono::steady_clock::now();
      REQUIRE(dg_debug_post_wheel(f.window, 0.0F, -3.0F) == DG_ERR_OK);
      (void)f.pump(1);
      const double ms =
          std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - a).count();
      total += ms;
      worst = ms > worst ? ms : worst;
    }
    std::int32_t y = 0;
    REQUIRE(dg_node_get_scroll_offset(f.list, nullptr, &y) == DG_ERR_OK);
    CHECK(y > 10000);
    const auto b = std::chrono::steady_clock::now();
    const char* edit[] = {"Edited"};
    for (int i = 0; i < 100; ++i) {
      REQUIRE(dg_list_update_items(f.list, static_cast<std::uint32_t>(i * 7), edit, 1, -1) ==
              DG_ERR_OK);
    }
    (void)f.pump(1);
    const double edit_ms =
        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - b).count();
    std::printf("[list-perf] set_items(100k)+first frame %.1f ms; scroll frame avg %.2f ms "
                "worst %.2f ms over %d frames; 100 range edits + frame %.2f ms\n",
                std::chrono::duration<double, std::milli>(t1 - t0).count(), total / kFrames, worst,
                kFrames, edit_ms);
    // Generous bound so slow CI does not flake; Release numbers are far lower.
    CHECK(total / kFrames < 16.0);
  }
}
