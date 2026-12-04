// LIST at scale: a tall list shows more than 30 rows and a 100k-row list scrolls within a
// frame budget.

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

#include <doctest/doctest.h>

#include "drawgui/abi/drawgui.h"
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
    dg_node_t* root = dg_node_create(app, DG_NODE_TYPE_BOX);
    REQUIRE(dg_window_set_root(window, root) == DG_ERR_OK);
    const dg_value rw = length(400);
    const dg_value rh = length(static_cast<float>(win_h));
    REQUIRE(dg_node_set_prop(root, DG_PROP_WIDTH, &rw) == DG_ERR_OK);
    REQUIRE(dg_node_set_prop(root, DG_PROP_HEIGHT, &rh) == DG_ERR_OK);
    list = dg_create(root, DG_COMPONENT_LIST, nullptr, nullptr, 0);
    REQUIRE(list != nullptr);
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

void fill(Fixture& f, int n, int height) {
  dg_node_t* list = f.list;
  const std::string sheet = ".row { height: " + std::to_string(height) + "px; }";
  REQUIRE(dg_app_load_stylesheet(f.app, sheet.c_str(), DG_STYLE_LAYER_APP) == DG_ERR_OK);
  dg_value rh{};
  rh.size = sizeof(rh);
  rh.type = DG_VALUE_FLOAT;
  rh.number = static_cast<float>(height);
  REQUIRE(dg_node_set_prop(list, DG_PROP_ROW_HEIGHT, &rh) == DG_ERR_OK);
  std::string items;
  for (int i = 0; i < n; ++i) {
    items += "Track " + std::to_string(i);
    items += '\n';
  }
  REQUIRE(dg_set_items(list, items.c_str()) == DG_ERR_OK);
}

}  // namespace

TEST_SUITE("abi list scale") {
  TEST_CASE("100k rows scroll within a frame budget") {
    Fixture f(1000, 900);
    const auto t0 = std::chrono::steady_clock::now();
    fill(f, 100000, 28);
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
    (void)f.pump(1);
    const double edit_ms =
        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - b).count();
    std::printf("[list-perf] set_items(100k)+first frame %.1f ms; scroll frame avg %.2f ms "
                "worst %.2f ms over %d frames; idle frame %.2f ms\n",
                std::chrono::duration<double, std::milli>(t1 - t0).count(), total / kFrames, worst,
                kFrames, edit_ms);
    // Generous bound so slow CI does not flake; Release numbers are far lower.
    CHECK(total / kFrames < 16.0);
  }
}
