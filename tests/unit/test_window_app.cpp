// Consolidated tests.

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <string>
#include <vector>
#include <doctest/doctest.h>
#include "drawgui/abi/drawgui.h"
#include "dg_test_env.h"
#include <optional>
#include <ostream>
#include "drawgui/shortcuts/action_ids.generated.h"
#include "drawgui/shortcuts/action_scope.generated.h"
#include "drawgui/shortcuts/chord.h"
#include "drawgui/shortcuts/logical_key.generated.h"
#include "drawgui/window/window_manager.h"
#include <utility>
#include "drawgui/base/cursor.h"
#include "drawgui/base/expected.h"
#include "drawgui/base/pixel_geometry.h"
#include "drawgui/layout/box.h"
#include "drawgui/layout/layout_tree.h"
#include "drawgui/props/node_props.h"
#include "drawgui/render/prop_ids.generated.h"
#include "drawgui/render/render_tree.h"
#include "drawgui/widget/cursor.h"
#include "drawgui/widget/interaction.h"
#include "drawgui/widget/widget_set.h"

namespace part0 {




namespace {

dg_app_t* create_headless_app() {
  dg::set_dummy_driver();
  return dg_app_create(nullptr);
}

dg_window_opts default_opts() {
  dg_window_opts opts{};
  opts.size = sizeof(opts);
  opts.title = "abi window ops";
  opts.width = 160;
  opts.height = 120;
  opts.background_argb = 0xFF10141CU;
  return opts;
}

struct Fixture {
  dg_app_t* app = create_headless_app();
  dg_window_t* window = nullptr;

  explicit Fixture(const dg_window_opts& opts = default_opts()) {
    REQUIRE(app != nullptr);
    window = dg_window_create(app, &opts);
    REQUIRE(window != nullptr);
  }
  Fixture(const Fixture&) = delete;
  Fixture& operator=(const Fixture&) = delete;
  Fixture(Fixture&&) = delete;
  Fixture& operator=(Fixture&&) = delete;
  ~Fixture() { dg_app_destroy(app); }

  std::vector<dg_event> drain() const {
    REQUIRE(dg_wait_events(app, 0) >= 0);
    std::vector<dg_event> events(64);
    const std::int32_t count = dg_poll_events(app, events.data(), 64);
    REQUIRE(count >= 0);
    events.resize(static_cast<std::size_t>(count));
    return events;
  }

  std::string title() const {
    std::uint32_t len = 0;
    REQUIRE(dg_window_get_title(window, nullptr, 0, &len) == DG_ERR_OK);
    std::string text(len, '\0');
    REQUIRE(dg_window_get_title(window, text.data(), len, nullptr) == DG_ERR_OK);
    return text;
  }
};

const dg_event* find_kind(const std::vector<dg_event>& events, std::uint32_t kind) {
  for (const dg_event& event : events) {
    if (event.kind == kind) {
      return &event;
    }
  }
  return nullptr;
}

}  // namespace

TEST_SUITE("abi window operations") {
  TEST_CASE("dg_abi_version reports 0.44") {
    CHECK(DG_ABI_VERSION_MAJOR == 0U);
    CHECK(DG_ABI_VERSION_MINOR == 44U);
    CHECK(dg_abi_version() == ((0U << 16) | 44U));
  }

  TEST_CASE("tray on the headless driver is unsupported, never a crash") {
    const Fixture f;
    const std::uint32_t pixels[16 * 16] = {};
    const std::int32_t status =
        dg_app_tray_create(f.app, pixels, 16, 16, 16 * 4, DG_PIXEL_FORMAT_RGBA8888, "tip");
    CHECK((status == DG_ERR_UNSUPPORTED || status == DG_ERR_OK));
    if (status != DG_ERR_OK) {
      CHECK(dg_app_tray_set_menu(f.app, "1\tShow") == DG_ERR_NOT_APPLICABLE);
    }
    CHECK(dg_app_tray_destroy(f.app) == DG_ERR_OK);
  }

  TEST_CASE("title round-trip") {
    const Fixture f;
    CHECK(f.title() == "abi window ops");
    REQUIRE(dg_window_set_title(f.window, "新的标题") == DG_ERR_OK);
    CHECK(f.title() == "新的标题");
    CHECK(dg_window_set_title(f.window, nullptr) == DG_ERR_INVALID_ARGUMENT);
    CHECK(dg_window_get_title(f.window, nullptr, 4, nullptr) == DG_ERR_INVALID_ARGUMENT);

    // Truncated read: at most cap bytes, the rest untouched.
    char buf[4] = {'x', 'x', 'x', 'x'};
    std::uint32_t len = 0;
    REQUIRE(dg_window_set_title(f.window, "abcdef") == DG_ERR_OK);
    REQUIRE(dg_window_get_title(f.window, buf, 3, &len) == DG_ERR_OK);
    CHECK(len == 6U);
    CHECK(std::string(buf, 4) == "abcx");
  }

  TEST_CASE("set_size: queries, DG_EVENT_WINDOW_RESIZED, and argument checks") {
    const Fixture f;
    const std::vector<dg_event> initial = f.drain();
    CHECK(find_kind(initial, DG_EVENT_WINDOW_RESIZED) == nullptr);

    REQUIRE(dg_window_set_size(f.window, 240, 180) == DG_ERR_OK);
    std::int32_t width = 0;
    std::int32_t height = 0;
    REQUIRE(dg_window_get_size(f.window, &width, &height) == DG_ERR_OK);
    CHECK(width == 240);
    CHECK(height == 180);
    const std::vector<dg_event> events = f.drain();
    const dg_event* resized = find_kind(events, DG_EVENT_WINDOW_RESIZED);
    REQUIRE(resized != nullptr);
    CHECK(resized->window == f.window);
    CHECK(resized->x == 240);
    CHECK(resized->y == 180);
    CHECK(resized->node == nullptr);

    CHECK(dg_window_set_size(f.window, 0, 10) == DG_ERR_INVALID_ARGUMENT);
    CHECK(dg_window_get_size(f.window, nullptr, nullptr) == DG_ERR_OK);
  }




  TEST_CASE("hide/show: accepted on a live window, the window stays open") {
    const Fixture f;
    CHECK(dg_window_hide(f.window) == DG_ERR_OK);
    CHECK(dg_window_get_state(f.window) >= 0);
    CHECK(dg_window_show(f.window) == DG_ERR_OK);
  }

  TEST_CASE("fullscreen: state bit and enter/leave events") {
    const Fixture f;
    (void)f.drain();
    CHECK((dg_window_get_state(f.window) & DG_WINDOW_STATE_FULLSCREEN) == 0);
    REQUIRE(dg_window_set_fullscreen(f.window, 1) == DG_ERR_OK);
    CHECK((dg_window_get_state(f.window) & DG_WINDOW_STATE_FULLSCREEN) != 0);
    CHECK(find_kind(f.drain(), DG_EVENT_WINDOW_FULLSCREEN_ENTERED) != nullptr);
    REQUIRE(dg_window_set_fullscreen(f.window, 0) == DG_ERR_OK);
    CHECK((dg_window_get_state(f.window) & DG_WINDOW_STATE_FULLSCREEN) == 0);
    CHECK(find_kind(f.drain(), DG_EVENT_WINDOW_FULLSCREEN_LEFT) != nullptr);
  }




  TEST_CASE("null and stale windows are DG_ERR_INVALID_HANDLE") {
    dg_window_t* const none = nullptr;
    std::uint8_t pixel[4] = {};
    std::int32_t value = 0;
    CHECK(dg_window_set_title(none, "x") == DG_ERR_INVALID_HANDLE);
    CHECK(dg_window_get_title(none, nullptr, 0, nullptr) == DG_ERR_INVALID_HANDLE);
    CHECK(dg_window_set_size(none, 1, 1) == DG_ERR_INVALID_HANDLE);
    CHECK(dg_window_get_size(none, &value, &value) == DG_ERR_INVALID_HANDLE);
    CHECK(dg_window_set_position(none, 1, 1) == DG_ERR_INVALID_HANDLE);
    CHECK(dg_window_get_position(none, &value, &value) == DG_ERR_INVALID_HANDLE);
    CHECK(dg_window_minimize(none) == DG_ERR_INVALID_HANDLE);
    CHECK(dg_window_maximize(none) == DG_ERR_INVALID_HANDLE);
    CHECK(dg_window_restore(none) == DG_ERR_INVALID_HANDLE);
    CHECK(dg_window_hide(none) == DG_ERR_INVALID_HANDLE);
    CHECK(dg_window_show(none) == DG_ERR_INVALID_HANDLE);
    CHECK(dg_window_set_fullscreen(none, 1) == DG_ERR_INVALID_HANDLE);
    CHECK(dg_window_set_resizable(none, 1) == DG_ERR_INVALID_HANDLE);
    CHECK(dg_window_set_min_size(none, 1, 1) == DG_ERR_INVALID_HANDLE);
    CHECK(dg_window_set_max_size(none, 1, 1) == DG_ERR_INVALID_HANDLE);
    CHECK(dg_window_set_icon(none, pixel, 1, 1, 4, DG_PIXEL_FORMAT_BGRA8888) ==
          DG_ERR_INVALID_HANDLE);
    CHECK(dg_window_get_state(none) == DG_ERR_INVALID_HANDLE);

    // A window whose app is gone: the handle stays readable but names nothing.
    dg_app_t* app = create_headless_app();
    REQUIRE(app != nullptr);
    const dg_window_opts opts = default_opts();
    dg_window_t* stale = dg_window_create(app, &opts);
    REQUIRE(stale != nullptr);
    dg_app_destroy(app);
    CHECK(dg_window_set_title(stale, "x") == DG_ERR_INVALID_HANDLE);
    CHECK(dg_window_set_size(stale, 10, 10) == DG_ERR_INVALID_HANDLE);
    CHECK(dg_window_get_state(stale) == DG_ERR_INVALID_HANDLE);
    CHECK(std::string(dg_last_error()).find("invalid window handle") != std::string::npos);
  }
}

}  // namespace part0

namespace part1 {



namespace {

using dg::Chord;
using dg::LogicalKey;
using dg::Modifier;
using dg::Platform;

}  // namespace


TEST_CASE("parse_chord round-trips a modifier combination") {
  const auto chord = dg::parse_chord("Mod+Shift+C");
  REQUIRE(chord.has_value());
  CHECK(dg::has(chord->mods, Modifier::kMod));
  CHECK(dg::has(chord->mods, Modifier::kShift));
  CHECK_FALSE(dg::has(chord->mods, Modifier::kAlt));
  CHECK(chord->key == LogicalKey::kC);

  const auto bare_key = dg::parse_chord("PageUp");
  REQUIRE(bare_key.has_value());
  CHECK(bare_key->mods == Modifier::kNone);
  CHECK(bare_key->key == LogicalKey::kPageUp);
}

TEST_CASE("parse_chord rejects malformed input") {
  CHECK_FALSE(dg::parse_chord("").has_value());             // empty
  CHECK_FALSE(dg::parse_chord("Mod+").has_value());         // trailing '+', no key
  CHECK_FALSE(dg::parse_chord("+C").has_value());           // leading '+', empty segment
  CHECK_FALSE(dg::parse_chord("Shift+Mod+C").has_value());  // scrambled order
  CHECK_FALSE(dg::parse_chord("Mod+Mod+C").has_value());    // repeated modifier
  CHECK_FALSE(dg::parse_chord("Mod+Nope").has_value());     // unknown key
  CHECK_FALSE(dg::parse_chord("Ctrl+C").has_value());       // not the `Mod` pseudo-modifier
  CHECK_FALSE(dg::parse_chord("Mod").has_value());          // bare modifier, no key
}



TEST_CASE("no two actions share a chord within the same scope") {
  // design.md section 7's own duplicate-binding check, re-proven here
  // against the LIVE generated table rather than only at generation time -
  // tools/gen_shortcuts.py already refuses to emit a table that fails
  // this, so a pass here is a second, independent witness of the same
  // property tools/shortcut_lock_selftest.py's "duplicate chord" case
  // proves the generator rejects when it is violated.
  const auto bindings = dg::all_shortcut_bindings();
  for (std::size_t i = 0; i < bindings.size(); ++i) {
    for (std::size_t j = i + 1; j < bindings.size(); ++j) {
      const bool same_scope = bindings[i].scope == bindings[j].scope;
      const bool same_chord = bindings[i].chord == bindings[j].chord;
      CHECK_FALSE((same_scope && same_chord));
    }
  }
}





}  // namespace part1

namespace part2 {




namespace {

using dg::Cursor;
using dg::Interaction;
using dg::NodeId;
using dg::NodeStyle;
using dg::PixelPoint;
using dg::PixelRect;
using dg::RenderTree;
using dg::Widget;
using dg::WidgetKind;
using dg::WidgetSet;

dg::TreeSpec spec_of(int width, int height) {
  dg::TreeSpec spec;
  spec.viewport = dg::PixelSize{width, height};
  return spec;
}

//   root
//    |- panel (kPanel)                 (0, 0, 400, 100)
//    |    |- button (kButton)           (10, 10, 80, 30)
//    |    |    |- label (kLabel)        (5, 5, 40, 20)
//    |    |- field (kTextField)         (100, 10, 80, 30)
//    |    |    |- content               (0, 0, 80, 30)
//    |    |- slider (kSlider)           (200, 10, 80, 30)
//    |- plain (no widget)               (0, 120, 100, 50)
struct Scene {
  RenderTree tree{spec_of(400, 200)};
  WidgetSet widgets;
  NodeId panel, button, label, field, content, slider, plain;
};

Widget make(WidgetKind kind) {
  Widget w;
  w.kind = kind;
  return w;
}

Scene build() {
  Scene s;
  const NodeId root = RenderTree::root();
  s.panel = s.tree.add_child(root, PixelRect{0, 0, 400, 100}, NodeStyle{});
  s.button = s.tree.add_child(s.panel, PixelRect{10, 10, 80, 30}, NodeStyle{});
  s.label = s.tree.add_child(s.button, PixelRect{5, 5, 40, 20}, NodeStyle{});
  s.field = s.tree.add_child(s.panel, PixelRect{100, 10, 80, 30}, NodeStyle{});
  s.content = s.tree.add_child(s.field, PixelRect{0, 0, 80, 30}, NodeStyle{});
  s.slider = s.tree.add_child(s.panel, PixelRect{200, 10, 80, 30}, NodeStyle{});
  s.plain = s.tree.add_child(root, PixelRect{0, 120, 100, 50}, NodeStyle{});
  s.widgets.attach(s.panel, make(WidgetKind::kPanel));
  s.widgets.attach(s.button, make(WidgetKind::kButton));
  s.widgets.attach(s.label, make(WidgetKind::kLabel));
  s.widgets.attach(s.field, make(WidgetKind::kTextField));
  s.widgets.attach(s.slider, make(WidgetKind::kSlider));
  return s;
}

void set_cursor(RenderTree& tree, NodeId id, Cursor cursor) {
  NodeStyle style = tree.style(id);
  style.cursor = cursor;
  tree.set_style(id, style);
}

[[maybe_unused]] void set_disabled(RenderTree& tree, NodeId id, bool disabled) {
  NodeStyle style = tree.style(id);
  style.disabled = disabled;
  tree.set_style(id, style);
}

Cursor at(const Scene& s, NodeId id) {
  return dg::resolve_cursor(s.tree, s.widgets, id);
}

dg::WindowManager make_headless_manager() {
  dg::set_dummy_driver();
  dg::Expected<dg::WindowManager, dg::WindowError> made = dg::WindowManager::create();
  REQUIRE(made.has_value());
  return std::move(made.value());
}

dg::WindowId open_window(dg::WindowManager& manager) {
  dg::WindowSpec spec;
  spec.title = "cursor";
  spec.width = 100;
  spec.height = 80;
  const dg::Expected<dg::WindowId, dg::WindowError> opened = manager.open(spec);
  REQUIRE(opened.has_value());
  return opened.value();
}

Cursor current(const dg::WindowManager& manager, dg::WindowId id) {
  const dg::Expected<Cursor, dg::WindowError> cursor = manager.current_cursor(id);
  REQUIRE(cursor.has_value());
  return cursor.value();
}

}  // namespace

TEST_SUITE("cursor property") {
  TEST_CASE("DG_PROP_CURSOR writes NodeStyle::cursor and rejects unknown ordinals") {
    dg::LayoutTree tree(spec_of(100, 100));
    const NodeId node = tree.add_child(dg::LayoutTree::root(), dg::BoxStyle{}, NodeStyle{});
    CHECK(tree.render().style(node).cursor == Cursor::kAuto);
    CHECK(dg::prop_type(DG_PROP_CURSOR) == dg::PropType::k_enum);

    CHECK(dg::set_prop(tree, node, DG_PROP_CURSOR, dg::PropValue::option(DG_CURSOR_TEXT)).ok());
    CHECK(tree.render().style(node).cursor == Cursor::kText);
    CHECK(dg::set_prop(tree, node, DG_PROP_CURSOR, dg::PropValue::option(DG_CURSOR_RESIZE_NESW))
              .ok());
    CHECK(tree.render().style(node).cursor == Cursor::kResizeNesw);

    const dg::PropWrite bad =
        dg::set_prop(tree, node, DG_PROP_CURSOR, dg::PropValue::option(dg::kCursorCount));
    CHECK_FALSE(bad.ok());
    CHECK(tree.render().style(node).cursor == Cursor::kResizeNesw);
  }
}

TEST_SUITE("cursor resolution") {
  TEST_CASE("widget defaults: only a text field changes the cursor") {
    const Scene s = build();
    CHECK(dg::widget_default_cursor(WidgetKind::kTextField) == Cursor::kText);
    CHECK(dg::widget_default_cursor(WidgetKind::kButton) == Cursor::kDefault);
    CHECK(dg::widget_default_cursor(WidgetKind::kCheckbox) == Cursor::kDefault);
    CHECK(dg::widget_default_cursor(WidgetKind::kDropdown) == Cursor::kDefault);
    CHECK(dg::widget_default_cursor(WidgetKind::kSlider) == Cursor::kDefault);
    CHECK(dg::widget_default_cursor(WidgetKind::kList) == Cursor::kDefault);

    CHECK(at(s, s.field) == Cursor::kText);
    CHECK(at(s, s.content) == Cursor::kText);  // a field's own child climbs to it
    CHECK(at(s, s.button) == Cursor::kDefault);
    CHECK(at(s, s.slider) == Cursor::kDefault);
    CHECK(at(s, s.plain) == Cursor::kDefault);
    CHECK(dg::resolve_cursor(s.tree, s.widgets, std::nullopt) == Cursor::kDefault);
  }

  TEST_CASE("an explicit cursor inherits down the subtree; the nearest one wins") {
    Scene s = build();
    set_cursor(s.tree, s.panel, Cursor::kCrosshair);
    CHECK(at(s, s.button) == Cursor::kCrosshair);  // buttons have no opinion
    CHECK(at(s, s.label) == Cursor::kCrosshair);
    CHECK(at(s, s.slider) == Cursor::kCrosshair);
    CHECK(at(s, s.field) == Cursor::kText);  // nearer widget default wins
    CHECK(at(s, s.plain) == Cursor::kDefault);

    set_cursor(s.tree, s.button, Cursor::kPointer);
    CHECK(at(s, s.label) == Cursor::kPointer);
    set_cursor(s.tree, s.field, Cursor::kMove);
    CHECK(at(s, s.content) == Cursor::kMove);
    set_cursor(s.tree, s.content, Cursor::kWait);
    CHECK(at(s, s.content) == Cursor::kWait);

    set_cursor(s.tree, s.button, Cursor::kAuto);
    CHECK(at(s, s.label) == Cursor::kCrosshair);
  }


}

TEST_SUITE("window cursor") {

  TEST_CASE("an override wins until cleared") {
    dg::WindowManager manager = make_headless_manager();
    const dg::WindowId id = open_window(manager);
    manager.set_cursor(id, Cursor::kText);
    manager.set_cursor_override(id, Cursor::kResizeEw);
    CHECK(current(manager, id) == Cursor::kResizeEw);

    const std::uint64_t held = manager.cursor_switch_count();
    manager.set_cursor(id, Cursor::kDefault);  // the resolver keeps running
    manager.set_cursor(id, Cursor::kPointer);
    CHECK(current(manager, id) == Cursor::kResizeEw);
    CHECK(manager.cursor_switch_count() == held);

    manager.set_cursor_override(id, std::nullopt);
    CHECK(current(manager, id) == Cursor::kPointer);
    CHECK(manager.cursor_switch_count() == held + 1);
  }

}

namespace {

[[maybe_unused]] dg_value enum_value(std::uint32_t ordinal) {
  dg_value value{};
  value.size = sizeof(dg_value);
  value.type = DG_VALUE_ENUM;
  value.bits = ordinal;
  return value;
}

dg_value length(float number) {
  dg_value value{};
  value.size = sizeof(dg_value);
  value.type = DG_VALUE_LENGTH;
  value.number = number;
  return value;
}

void set_size(dg_node_t* node, float width, float height) {
  const dg_value w = length(width);
  const dg_value h = length(height);
  REQUIRE(dg_node_set_prop(node, DG_PROP_WIDTH, &w) == DG_ERR_OK);
  REQUIRE(dg_node_set_prop(node, DG_PROP_HEIGHT, &h) == DG_ERR_OK);
}

struct AbiFixture {
  dg_app_t* app = nullptr;
  dg_window_t* window = nullptr;
  dg_node_t* root = nullptr;

  AbiFixture() {
    dg::set_dummy_driver();
    app = dg_app_create(nullptr);
    REQUIRE(app != nullptr);
    dg_window_opts opts{};
    opts.size = sizeof(opts);
    opts.title = "abi cursor";
    opts.width = 200;
    opts.height = 100;
    window = dg_window_create(app, &opts);
    REQUIRE(window != nullptr);
    root = dg_node_create(app, DG_NODE_TYPE_BOX);
    REQUIRE(dg_window_set_root(window, root) == DG_ERR_OK);
  }
  AbiFixture(const AbiFixture&) = delete;
  AbiFixture& operator=(const AbiFixture&) = delete;
  AbiFixture(AbiFixture&&) = delete;
  AbiFixture& operator=(AbiFixture&&) = delete;
  ~AbiFixture() { dg_app_destroy(app); }

  dg_node_t* child(std::uint16_t type) const {
    dg_node_t* node = dg_node_create(app, type);
    REQUIRE(node != nullptr);
    REQUIRE(dg_node_insert_before(root, node, nullptr) == DG_ERR_OK);
    set_size(node, 100, 40);
    return node;
  }

  // A real press + release through the real SDL queue, then the pump.
  void click(std::int32_t x, std::int32_t y) const {
    REQUIRE(dg_wait_events(app, 0) >= 0);  // lay out first
    REQUIRE(dg_debug_warp_pointer(window, x, y) == DG_ERR_OK);
    REQUIRE(dg_debug_post_pointer_button(window, 1, x, y) == DG_ERR_OK);
    REQUIRE(dg_debug_post_pointer_button(window, 0, x, y) == DG_ERR_OK);
    for (int i = 0; i < 5; ++i) {
      REQUIRE(dg_wait_events(app, 10) >= 0);
      dg_event events[8];
      (void)dg_poll_events(app, events, 8);
    }
  }
};

}  // namespace

TEST_SUITE("abi cursor") {


}

}  // namespace part2
