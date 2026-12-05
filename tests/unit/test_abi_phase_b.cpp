// ABI 0.2 phase B through the C ABI, headless (SDL's dummy driver): menus,
// dropdowns, tooltips, dialogs, progress bars, tabs, trees and tables -
// event routing through the real pump, the typed results as dg_events, and
// node-count baselines after every close/remove (dg_debug_node_count()).

#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <string>
#include <vector>

#include <doctest/doctest.h>
#include <cstring>

#include "drawgui/abi/drawgui.h"
#include "drawgui/render/prop_ids.generated.h"
#include "dg_test_env.h"

namespace {

dg_value number(float value) {
  dg_value out{};
  out.size = sizeof(dg_value);
  out.type = DG_VALUE_FLOAT;
  out.number = value;
  return out;
}

dg_value length(float value) {
  dg_value out{};
  out.size = sizeof(dg_value);
  out.type = DG_VALUE_LENGTH;
  out.number = value;
  return out;
}

dg_value option(std::uint32_t ordinal, std::uint32_t type = DG_VALUE_ENUM) {
  dg_value out{};
  out.size = sizeof(dg_value);
  out.type = type;
  out.bits = ordinal;
  return out;
}

struct App {
  dg_app_t* app = nullptr;
  dg_window_t* window = nullptr;
  dg_node_t* root = nullptr;

  App() {
    dg::set_dummy_driver();
    app = dg_app_create(nullptr);
    REQUIRE(app != nullptr);
    REQUIRE(dg_app_add_font(app, DG_TEST_FONT_DIR, "DgTest Latin") == DG_ERR_OK);
    dg_window_opts opts{};
    opts.size = sizeof(opts);
    opts.title = "abi phase b";
    opts.width = 480;
    opts.height = 360;
    window = dg_window_create(app, &opts);
    REQUIRE(window != nullptr);
    root = dg_node_create(app, DG_NODE_TYPE_BOX);
    REQUIRE(dg_window_set_root(window, root) == DG_ERR_OK);
    set(root, DG_PROP_WIDTH, length(480));
    set(root, DG_PROP_HEIGHT, length(360));
    set(root, DG_PROP_DIRECTION, option(DG_DIRECTION_COLUMN));
    (void)pump(2);
  }
  App(const App&) = delete;
  App& operator=(const App&) = delete;
  App(App&&) = delete;
  App& operator=(App&&) = delete;
  ~App() { dg_app_destroy(app); }

  dg_node_t* add(std::uint16_t type) const {
    dg_node_t* created = dg_node_create(app, type);
    REQUIRE(created != nullptr);
    REQUIRE(dg_node_insert_before(root, created, nullptr) == DG_ERR_OK);
    return created;
  }

  static void set(dg_node_t* target, std::uint16_t prop, const dg_value& value) {
    REQUIRE(dg_node_set_prop(target, prop, &value) == DG_ERR_OK);
  }

  std::vector<dg_event> pump(int rounds = 3) const {
    std::vector<dg_event> all;
    for (int i = 0; i < rounds; ++i) {
      REQUIRE(dg_wait_events(app, 5) >= 0);
      dg_event events[64];
      const std::int32_t n = dg_poll_events(app, events, 64);
      all.insert(all.end(), events, events + n);
    }
    return all;
  }

  [[nodiscard]] int count() const { return dg_debug_node_count(window); }

  void press(int x, int y, int button = DG_POINTER_BUTTON_PRIMARY) const {
    REQUIRE(dg_debug_warp_pointer(window, x, y) == DG_ERR_OK);
    REQUIRE(dg_debug_post_pointer_button_ex(window, 1, x, y, button, 0) == DG_ERR_OK);
    REQUIRE(dg_debug_post_pointer_button_ex(window, 0, x, y, button, 0) == DG_ERR_OK);
  }

  void key(const char* name, bool shift = false) const {
    REQUIRE(dg_debug_post_text_field_key(window, 1, name, shift ? 1 : 0) == DG_ERR_OK);
    REQUIRE(dg_debug_post_text_field_key(window, 0, name, shift ? 1 : 0) == DG_ERR_OK);
  }
};

std::vector<dg_event> of_kind(const std::vector<dg_event>& events, std::uint32_t kind) {
  std::vector<dg_event> out;
  for (const dg_event& event : events) {
    if (event.kind == kind) {
      out.push_back(event);
    }
  }
  return out;
}

// A field of root's index-th child in dg_dump_layout_tree(root) - root sits
// at the window origin, so these are window coordinates.
int child_field(dg_node_t* parent, int index, const char* field) {
  const std::string dump = dg_dump_layout_tree(parent);
  std::size_t at = dump.find("\"children\":[");
  REQUIRE(at != std::string::npos);
  at += 12;
  int depth = 0;
  int seen = -1;
  for (std::size_t i = at; i < dump.size(); ++i) {
    if (dump[i] == '{') {
      if (depth == 0 && ++seen == index) {
        const std::string key = std::string("\"") + field + "\":";
        return std::atoi(dump.c_str() + dump.find(key, i) + key.size());
      }
      ++depth;
    } else if (dump[i] == '}') {
      --depth;
    }
  }
  FAIL("no such child");
  return 0;
}

long long elapsed_ms(std::chrono::steady_clock::time_point since) {
  return std::chrono::duration_cast<std::chrono::milliseconds>(
             std::chrono::steady_clock::now() - since)
      .count();
}

}  // namespace

namespace {
// DG_METHOD_GET_VALUE on a slider (the old dg_slider_get_value()).
std::int32_t slider_value(dg_node_t* node, float* out) {
  dg_value v{};
  v.size = sizeof(v);
  const std::int32_t rc = dg_call(node, DG_METHOD_GET_VALUE, nullptr, 0, &v);
  if (rc == DG_ERR_OK) *out = v.number;
  return rc;
}
}  // namespace

TEST_SUITE("abi phase b") {
  TEST_CASE("tooltips: the wait wakes for the delay; moving off or removing hides it") {
    App a;
    REQUIRE(dg_app_set_tooltip_delay(a.app, 60) == DG_ERR_OK);
    CHECK(dg_app_set_tooltip_delay(a.app, -1) == DG_ERR_VALUE_OUT_OF_RANGE);
    dg_node_t* box = a.add(DG_NODE_TYPE_BOX);
    dg_node_t* inner = dg_node_create(a.app, DG_NODE_TYPE_LABEL);
    REQUIRE(dg_node_insert_before(box, inner, nullptr) == DG_ERR_OK);
    REQUIRE(dg_node_set_tooltip(box, "A helpful tip") == DG_ERR_OK);
    (void)a.pump(1);
    const int baseline = a.count();

    REQUIRE(dg_debug_warp_pointer(a.window, 20, 10) == DG_ERR_OK);  // over the child label
    const auto start = std::chrono::steady_clock::now();
    while (a.count() == baseline && elapsed_ms(start) < 3000) {
      REQUIRE(dg_wait_events(a.app, 2000) >= 0);
    }
    CHECK(a.count() > baseline);
    CHECK(elapsed_ms(start) < 1500);  // not the 2000 ms timeout

    REQUIRE(dg_debug_warp_pointer(a.window, 400, 300) == DG_ERR_OK);
    (void)a.pump();
    CHECK(a.count() == baseline);

    REQUIRE(dg_debug_warp_pointer(a.window, 20, 10) == DG_ERR_OK);
    const auto again = std::chrono::steady_clock::now();
    while (a.count() == baseline && elapsed_ms(again) < 3000) {
      REQUIRE(dg_wait_events(a.app, 100) >= 0);
    }
    REQUIRE(a.count() > baseline);
    REQUIRE(dg_node_remove(box) == DG_ERR_OK);
    (void)a.pump();
    CHECK(a.count() == baseline - 2);  // the box and its label went too

    dg_node_t* other = a.add(DG_NODE_TYPE_BOX);
    CHECK(dg_node_set_tooltip(other, nullptr) == DG_ERR_OK);
  }

  TEST_CASE("progress: value, indeterminate animation wakes the wait, validation") {
    App a;
    const int baseline = a.count();
    dg_node_t* bar = a.add(DG_NODE_TYPE_PROGRESS);
    App::set(bar, DG_PROP_VALUE, number(0.5F));
    const dg_value too_big = number(1.5F);
    CHECK(dg_node_set_prop(bar, DG_PROP_VALUE, &too_big) == DG_ERR_VALUE_OUT_OF_RANGE);
    const dg_value wrong = option(1, DG_VALUE_BOOL);
    CHECK(dg_node_set_prop(bar, DG_PROP_VALUE, &wrong) == DG_ERR_TYPE_MISMATCH);
    dg_node_t* box = a.add(DG_NODE_TYPE_BOX);
    const dg_value half = number(0.5F);
    CHECK(dg_node_set_prop(box, DG_PROP_VALUE, &half) == DG_ERR_UNSUPPORTED);
    (void)a.pump(1);
    CHECK(child_field(a.root, 0, "w") == 200);

    App::set(bar, DG_PROP_INDETERMINATE, option(1, DG_VALUE_BOOL));
    (void)a.pump(1);
    const auto start = std::chrono::steady_clock::now();
    REQUIRE(dg_wait_events(a.app, 2000) >= 0);
    CHECK(elapsed_ms(start) < 1000);
    App::set(bar, DG_PROP_HEIGHT, length(12));
    App::set(bar, DG_PROP_INDETERMINATE, option(0, DG_VALUE_BOOL));
    (void)a.pump(1);
    CHECK(child_field(a.root, 0, "h") == 12);
    REQUIRE(dg_node_remove(bar) == DG_ERR_OK);
    REQUIRE(dg_node_remove(box) == DG_ERR_OK);
    (void)a.pump(1);
    CHECK(a.count() == baseline);
  }

  TEST_CASE("dg_app_set_tokens validates and applies app-tier token JSON") {
    App a;
    CHECK(dg_app_set_tokens(a.app, "{", 1) == DG_ERR_INVALID_ARGUMENT);
    const char* ok =
        R"({"schema_version":1,"base":{"size.icon":20},"variants":{"light":{},"dark":{"color.primary":"#ff0000ff"}}})";
    CHECK(dg_app_set_tokens(a.app, ok, static_cast<uint32_t>(std::strlen(ok))) == DG_ERR_OK);
    (void)a.pump(1);
  }

  TEST_CASE("a theme switch restyles components and keeps their state and node counts") {
    App a;
    dg_theme_t* theme =
        dg_theme_load_dir(a.app, DG_TEST_FIXTURE_DIR "/../../themes/builtin", nullptr);
    REQUIRE(theme != nullptr);
    REQUIRE(dg_app_set_theme(a.app, theme) == DG_ERR_OK);
    dg_node_t* tabs = dg_create(a.root, DG_COMPONENT_TABS, nullptr, nullptr, 0);
    REQUIRE(tabs != nullptr);
    REQUIRE(dg_set_items(tabs, "One\nTwo") == DG_ERR_OK);
    dg_node_t* dropdown = dg_create(a.root, DG_COMPONENT_DROPDOWN, nullptr, nullptr, 0);
    REQUIRE(dropdown != nullptr);
    REQUIRE(dg_set_items(dropdown, "x\ny") == DG_ERR_OK);
    const dg_value two{sizeof(dg_value), DG_VALUE_FLOAT, 2.0F, 0};
    REQUIRE(dg_call(dropdown, DG_METHOD_SELECT, &two, 1, nullptr) == DG_ERR_OK);
    REQUIRE(dg_call(tabs, DG_METHOD_SELECT, &two, 1, nullptr) == DG_ERR_OK);
    (void)a.pump(1);
    const int before = a.count();

    REQUIRE(dg_theme_set_variant(theme, "light") == DG_ERR_OK);
    (void)a.pump(1);
    CHECK(a.count() == before);
    dg_value got{};
    got.size = sizeof(got);
    REQUIRE(dg_call(tabs, DG_METHOD_GET_VALUE, nullptr, 0, &got) == DG_ERR_OK);
    CHECK(got.number == 2.0F);
    got = {};
    got.size = sizeof(got);
    REQUIRE(dg_call(dropdown, DG_METHOD_GET_VALUE, nullptr, 0, &got) == DG_ERR_OK);
    CHECK(got.number == 2.0F);  // the handles survive
  }

  TEST_CASE("slider: props, a press, keys, SLIDER_CHANGED, get_value, validation") {
    App a;
    const int baseline = a.count();
    dg_node_t* slider = a.add(DG_NODE_TYPE_SLIDER);
    float value = -1.0F;
    REQUIRE(slider_value(slider, &value) == DG_ERR_OK);
    CHECK(value == 0.0F);
    CHECK(dg_call(slider, DG_METHOD_GET_VALUE, nullptr, 0, nullptr) == DG_ERR_OK);
    App::set(slider, DG_PROP_MAX_VALUE, number(10.0F));
    App::set(slider, DG_PROP_STEP, number(1.0F));
    App::set(slider, DG_PROP_VALUE, number(3.4F));
    REQUIRE(slider_value(slider, &value) == DG_ERR_OK);
    CHECK(value == 3.0F);
    const dg_value bad_min = number(10.0F);
    CHECK(dg_node_set_prop(slider, DG_PROP_MIN_VALUE, &bad_min) == DG_ERR_VALUE_OUT_OF_RANGE);
    const dg_value wrong = option(1, DG_VALUE_BOOL);
    CHECK(dg_node_set_prop(slider, DG_PROP_VALUE, &wrong) == DG_ERR_TYPE_MISMATCH);
    CHECK(dg_node_set_prop(slider, DG_PROP_STEP, &wrong) == DG_ERR_TYPE_MISMATCH);
    CHECK(of_kind(a.pump(1), DG_EVENT_SLIDER_CHANGED).empty());
    CHECK(child_field(a.root, 0, "w") == 200);
    CHECK(child_field(a.root, 0, "h") == 20);
    CHECK(dg_node_get_checked(slider) == DG_ERR_UNSUPPORTED);
    dg_node_t* stray = dg_node_create(a.app, DG_NODE_TYPE_BOX);
    CHECK(dg_node_insert_before(slider, stray, nullptr) == DG_ERR_UNSUPPORTED);

    a.press(195, 10);  // the track's right end
    std::vector<dg_event> events = of_kind(a.pump(), DG_EVENT_SLIDER_CHANGED);
    REQUIRE(events.size() == 1);
    CHECK(events[0].node == slider);
    CHECK(events[0].x == 0);
    REQUIRE(slider_value(slider, &value) == DG_ERR_OK);
    CHECK(value == 10.0F);
    CHECK(dg_window_get_focus(a.window) == slider);
    a.key("Left");
    a.key("Home");
    events = of_kind(a.pump(), DG_EVENT_SLIDER_CHANGED);
    CHECK(events.size() == 2);
    REQUIRE(slider_value(slider, &value) == DG_ERR_OK);
    CHECK(value == 0.0F);

    dg_node_t* box = a.add(DG_NODE_TYPE_BOX);
    CHECK(slider_value(box, &value) == DG_ERR_UNSUPPORTED);
    REQUIRE(dg_node_remove(slider) == DG_ERR_OK);
    REQUIRE(dg_node_remove(box) == DG_ERR_OK);
    (void)a.pump(1);
    CHECK(a.count() == baseline);
    CHECK(slider_value(slider, &value) == DG_ERR_INVALID_HANDLE);
  }

  TEST_CASE("radio: groups, CLICK then get_checked, arrow keys") {
    App a;
    dg_node_t* first = a.add(DG_NODE_TYPE_RADIO);
    dg_node_t* second = a.add(DG_NODE_TYPE_RADIO);
    dg_node_t* other = a.add(DG_NODE_TYPE_RADIO);
    App::set(other, DG_PROP_RADIO_GROUP, number(2.0F));
    const dg_value half = number(0.5F);
    CHECK(dg_node_set_prop(other, DG_PROP_RADIO_GROUP, &half) == DG_ERR_VALUE_OUT_OF_RANGE);
    dg_node_t* checkbox = a.add(DG_NODE_TYPE_CHECKBOX);
    CHECK(dg_node_set_prop(checkbox, DG_PROP_RADIO_GROUP, &half) == DG_ERR_UNSUPPORTED);
    (void)a.pump(1);
    CHECK(dg_node_get_checked(first) == 0);

    a.press(child_field(a.root, 1, "x") + 8, child_field(a.root, 1, "y") + 8);
    std::vector<dg_event> clicks = of_kind(a.pump(), DG_EVENT_CLICK);
    REQUIRE(clicks.size() == 1);
    CHECK(clicks[0].node == second);
    CHECK(clicks[0].clicks == 1);
    CHECK(dg_node_get_checked(second) == 1);

    a.key("Up");
    clicks = of_kind(a.pump(), DG_EVENT_CLICK);
    REQUIRE(clicks.size() == 1);
    CHECK(clicks[0].node == first);
    CHECK(clicks[0].clicks == 0);
    CHECK(dg_node_get_checked(first) == 1);
    CHECK(dg_node_get_checked(second) == 0);
    CHECK(dg_window_get_focus(a.window) == first);

  }
  TEST_CASE("behaviours on a plain box: toggle by Space/Enter, bad masks") {
    App a;
    dg_node_t* box = a.add(DG_NODE_TYPE_BOX);
    CHECK(dg_node_set_behaviors(box, 0x40) == DG_ERR_INVALID_ARGUMENT);
    CHECK(dg_node_set_behaviors(box, DG_BEHAVIOR_TOGGLE | DG_BEHAVIOR_FOCUSABLE) == DG_ERR_OK);
    (void)a.pump(2);
    int32_t checked = dg_node_get_checked(box);
    CHECK(checked == 0);
    REQUIRE(dg_node_focus(box) == DG_ERR_OK);
    REQUIRE(dg_debug_post_key(a.window, 1, "Space") == DG_ERR_OK);
    CHECK(of_kind(a.pump(), DG_EVENT_CLICK).size() == 1);
    CHECK(dg_node_get_checked(box) == 1);
    REQUIRE(dg_debug_post_key(a.window, 1, "Enter") == DG_ERR_OK);
    (void)a.pump();
    CHECK(dg_node_get_checked(box) == 0);
    dg_node_t* label = a.add(DG_NODE_TYPE_LABEL);
    CHECK(dg_node_set_behaviors(label, DG_BEHAVIOR_PRESSABLE) == DG_ERR_UNSUPPORTED);
  }

  TEST_CASE("dg_node_set_key_events: DG_EVENT_KEY for the focused opted-in node only") {
    App a;
    dg_node_t* box = a.add(DG_NODE_TYPE_BOX);
    REQUIRE(dg_node_set_behaviors(box, DG_BEHAVIOR_TOGGLE | DG_BEHAVIOR_FOCUSABLE) == DG_ERR_OK);
    (void)a.pump(2);
    REQUIRE(dg_node_focus(box) == DG_ERR_OK);
    REQUIRE(dg_debug_post_key(a.window, 1, "Space") == DG_ERR_OK);
    CHECK(of_kind(a.pump(), DG_EVENT_KEY).empty());  // not opted in
    REQUIRE(dg_node_set_key_events(box, 1) == DG_ERR_OK);
    REQUIRE(dg_debug_post_key(a.window, 1, "Space") == DG_ERR_OK);
    const std::vector<dg_event> evs = a.pump();
    const std::vector<dg_event> keys = of_kind(evs, DG_EVENT_KEY);
    REQUIRE(keys.size() == 1);
    CHECK(keys[0].node == box);
    CHECK(keys[0].x == DG_KEY_SPACE);
    CHECK(keys[0].clicks == 1);
    CHECK(of_kind(evs, DG_EVENT_CLICK).size() == 1);  // Space still activates
  }

  TEST_CASE("DG_BEHAVIOR_DRAGGABLE on a plain box reports press-drag phases") {
    App a;
    dg_node_t* box = a.add(DG_NODE_TYPE_BOX);
    (void)a.pump(2);
    a.press(10, 10);
    CHECK(of_kind(a.pump(), DG_EVENT_DRAG).empty());  // not draggable yet
    CHECK(dg_node_set_behaviors(box, DG_BEHAVIOR_DRAGGABLE) == DG_ERR_OK);
    (void)a.pump(2);
    a.press(10, 10);
    const std::vector<dg_event> drags = of_kind(a.pump(), DG_EVENT_DRAG);
    REQUIRE(!drags.empty());
    CHECK(drags[0].node == box);
  }
}
