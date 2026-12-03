// The style layer (doc/design/redesign.md section 4): the engine against a
// fake host (selectors, cascade, inheritance, states, inline, tokens) and the
// rebuilt Button / Checkbox / Slider through a headless dg::App.

#include <map>
#include <string>
#include <vector>

#include <doctest/doctest.h>

#include "drawgui/theme/theme_loader.h"
#include "runtime_fixture.h"
#include "style/style.h"

using namespace dg;
using namespace dg::style;

namespace {

struct FakeHost final : Host {
  std::vector<std::uint32_t> parents;  // index -> parent index (0 = itself)
  std::map<std::pair<std::uint32_t, std::uint16_t>, Resolved> values;
  int writes = 0;
  bool dis = false;
  NodeId add(std::uint32_t parent) {
    parents.push_back(parent);
    return NodeId{static_cast<std::uint32_t>(parents.size() - 1)};
  }
  NodeId parent(NodeId id) const override { return NodeId{parents[id.index]}; }
  std::vector<NodeId> children(NodeId id) const override {
    std::vector<NodeId> out;
    for (std::uint32_t i = 1; i < parents.size(); ++i) {
      if (parents[i] == id.index && i != id.index) {
        out.push_back(NodeId{i});
      }
    }
    return out;
  }
  bool alive(NodeId) const override { return true; }
  bool disabled(NodeId) const override { return dis; }
  std::optional<Color> token_color(std::uint16_t) const override {
    return Color::rgba(1, 2, 3);
  }
  std::optional<int> token_int(std::uint16_t) const override { return 7; }
  void write(NodeId id, const Resolved& v) override {
    values[{id.index, v.prop}] = v;
    ++writes;
  }
  std::optional<Color> bg(NodeId id) const {
    const auto it = values.find({id.index, DG_PROP_BACKGROUND_COLOR});
    return it == values.end() ? std::nullopt : std::optional<Color>(it->second.value.as_color());
  }
};

Color rgb(std::uint8_t r, std::uint8_t g, std::uint8_t b) { return Color::rgba(r, g, b); }

}  // namespace

TEST_SUITE("style") {
  TEST_CASE("cascade: specificity, source order, comma lists, combinators") {
    FakeHost h;
    const NodeId root = h.add(0);
    const NodeId box = h.add(root.index);
    const NodeId btn = h.add(box.index);
    Engine e(&h);
    std::string err;
    CHECK(e.load("Button{background:#010101} .a{background:#020202} #n{background:#030303}"
                 "Box > Button.a{background:#040404} Box Button{color:#050505}"
                 ".z, .y{opacity:0.5} Button{background:#060606}",
                 &err));
    e.register_node(root, "Root");
    e.register_node(box, "Box");
    e.register_node(btn, "Button");
    e.flush();
    CHECK(h.bg(btn) == rgb(6, 6, 6));  // type rules: later wins
    e.add_class(btn, "a");
    e.flush();
    CHECK(h.bg(btn) == rgb(4, 4, 4));  // (child combinator + class) > class > type
    e.set_name(btn, "n");
    e.flush();
    CHECK(h.bg(btn) == rgb(3, 3, 3));  // #id beats class + child combinator
    CHECK(e.computed(btn, DG_PROP_TEXT_COLOR).has_value());  // descendant rule
    e.add_class(box, "y");
    e.flush();
    CHECK(e.computed(box, DG_PROP_OPACITY)->value.scalar() == doctest::Approx(0.5F));
    e.remove_class(box, "y");
    e.flush();
    CHECK_FALSE(e.computed(box, DG_PROP_OPACITY).has_value());
    CHECK(h.values.at({box.index, DG_PROP_OPACITY}).value.scalar() == doctest::Approx(1.0F));  // reverted
  }

  TEST_CASE("states, inline wins, inheritance, vars, bad rules") {
    FakeHost h;
    const NodeId root = h.add(0);
    const NodeId a = h.add(root.index);
    const NodeId b = h.add(a.index);
    Engine e(&h);
    std::string err;
    CHECK_FALSE(e.load("Box{frobnicate:1} Box:hover{background:#0a0a0a}"
                       "Box:hover:active{background:#0b0b0b} Box{color:var(--color-primary);"
                       "padding:1 2;gap:var(--space-sm)} Box:nope{color:#fff}",
                       &err));
    CHECK(err.find("frobnicate") != std::string::npos);
    e.register_node(root, "Root");
    e.register_node(a, "Box");
    e.register_node(b, "Part");
    e.flush();
    CHECK_FALSE(h.bg(a).has_value());
    CHECK(e.computed(a, DG_PROP_TEXT_COLOR)->value.as_color() == rgb(1, 2, 3));  // token
    CHECK(e.computed(b, DG_PROP_TEXT_COLOR)->value.as_color() == rgb(1, 2, 3));  // inherited
    CHECK(e.computed(a, DG_PROP_PADDING_L)->value.scalar() == doctest::Approx(2.0F));
    CHECK(e.computed(a, DG_PROP_GAP)->value.scalar() == doctest::Approx(7.0F));
    e.set_state(a, kHover, true);
    e.flush();
    CHECK(h.bg(a) == rgb(10, 10, 10));
    e.set_state(a, kActive, true);
    e.flush();
    CHECK(h.bg(a) == rgb(11, 11, 11));
    e.set_state(a, kHover | kActive, false);
    e.flush();
    CHECK(h.bg(a) == Color{});  // back to the initial value
    e.mark_inline(a, DG_PROP_BACKGROUND_COLOR);
    h.values.clear();
    e.set_state(a, kHover, true);
    e.flush();
    CHECK_FALSE(h.bg(a).has_value());  // inline style is never overwritten
  }

  TEST_CASE("incremental: a hover restyles one node, not the tree") {
    FakeHost h;
    const NodeId root = h.add(0);
    Engine e(&h);
    CHECK(e.load("Item{background:#111} Item:hover{background:#222} .k{color:#333}"));
    std::vector<NodeId> items;
    for (int i = 0; i < 300; ++i) {
      items.push_back(h.add(root.index));
      e.register_node(items.back(), "Item");
    }
    e.flush();
    e.reset_stats();
    e.set_state(items[150], kHover, true);
    e.flush();
    CHECK(e.stats().restyled == 1);
    CHECK(e.stats().rules_tested <= 2);  // buckets: only the type bucket's rules
  }
}

TEST_SUITE("style controls") {
  using runtime_test::Rt;

  static Color token(dg_token_id id) {
    static const auto theme = load_builtin_theme();
    return theme.value().color_value(id, ThemeVariant::kDark).value();
  }

  TEST_CASE("button: hover / press / focus / toggle / inline / class / stylesheet") {
    Rt t;
    const NodeId b = t.add(NodeKind::kButton);
    const NodeId toggle = t.add(NodeKind::kButton);
    t.set(toggle, DG_PROP_CHECKED, PropValue::boolean(false));
    (void)t.pump(3);
    RenderTree& tree = t.win->layout().render();
    CHECK(tree.style(b).fill == token(DG_TOKEN_COLOR_PRIMARY));
    CHECK(tree.style(b).text.color == token(DG_TOKEN_COLOR_ON_PRIMARY));
    const PixelRect r = t.bounds(b);
    t.wm().warp_pointer(t.win->id(), r.x + 5, r.y + 5);
    (void)t.pump(3);
    CHECK(tree.style(b).fill == token(DG_TOKEN_COLOR_PRIMARY_HOVER));
    t.wm().post_pointer_button(t.win->id(), true, r.x + 5, r.y + 5, PointerButton::kPrimary, 1);
    (void)t.pump(3);
    CHECK(tree.style(b).fill == token(DG_TOKEN_COLOR_PRIMARY_PRESSED));
    REQUIRE(tree.style(b).shadow.has_value());  // :focus ring
    CHECK(tree.style(b).shadow->color == token(DG_TOKEN_COLOR_FOCUS_RING));
    t.wm().post_pointer_button(t.win->id(), false, r.x + 5, r.y + 5, PointerButton::kPrimary, 1);
    (void)t.pump(3);
    CHECK(tree.style(b).fill == token(DG_TOKEN_COLOR_PRIMARY_HOVER));

    // toggle button: a click flips :checked
    const PixelRect tr = t.bounds(toggle);
    CHECK(tree.style(toggle).fill == token(DG_TOKEN_COLOR_CONTROL));
    t.press(tr.x + 5, tr.y + 5);
    (void)t.pump(3);
    CHECK(t.win->checked(toggle).value());
    t.wm().warp_pointer(t.win->id(), 400, 340);
    (void)t.pump(3);
    CHECK(tree.style(toggle).fill == token(DG_TOKEN_COLOR_SELECTED));

    // a class + the app's stylesheet; inline style beats both
    REQUIRE(t.win->add_class(b, "danger") == Status::kOk);
    CHECK(t.app.load_stylesheet("Button.danger{background:#ff0000} Button.danger:hover{background:#cc0000}") ==
          Status::kOk);
    t.wm().warp_pointer(t.win->id(), 400, 340);
    (void)t.pump(3);
    INFO(tree.style(b).fill.argb());
    CHECK(tree.style(b).fill == Color::rgba(255, 0, 0));
    t.set(b, DG_PROP_BACKGROUND_COLOR, PropValue::color(Color::rgba(0, 255, 0)));
    t.wm().warp_pointer(t.win->id(), r.x + 5, r.y + 5);
    (void)t.pump(3);
    CHECK(tree.style(b).fill == Color::rgba(0, 255, 0));
    CHECK(t.app.load_stylesheet("Button{wobble:1}") == Status::kInvalidArgument);

    // disabled
    t.set(toggle, DG_PROP_DISABLED, PropValue::boolean(true));
    (void)t.pump(3);
    CHECK(tree.style(toggle).fill == token(DG_TOKEN_COLOR_DISABLED));
  }

  TEST_CASE("checkbox: click toggles, indicator follows :checked") {
    Rt t;
    const NodeId c = t.add(NodeKind::kCheckbox);
    (void)t.pump(3);
    RenderTree& tree = t.win->layout().render();
    const NodeId tick = tree.children(c).at(0);
    CHECK(tree.style(tick).text.color.alpha() == 0);
    const PixelRect r = t.bounds(c);
    t.press(r.x + 4, r.y + 4);
    (void)t.pump(3);
    CHECK(t.win->checked(c).value());
    CHECK(tree.style(c).fill == token(DG_TOKEN_COLOR_PRIMARY));
    CHECK(tree.style(tick).text.color == token(DG_TOKEN_COLOR_ON_PRIMARY));
    t.press(r.x + 4, r.y + 4);
    (void)t.pump(3);
    CHECK_FALSE(t.win->checked(c).value());
    CHECK(tree.style(tick).text.color.alpha() == 0);
  }

  TEST_CASE("slider: drag sets :active on the thumb, value still moves") {
    Rt t;
    const NodeId s = t.add(NodeKind::kSlider);
    (void)t.pump(3);
    RenderTree& tree = t.win->layout().render();
    const NodeId thumb = tree.children(s).at(2);
    CHECK(tree.style(thumb).fill == token(DG_TOKEN_COLOR_PRIMARY));
    const PixelRect r = t.bounds(s);
    t.wm().warp_pointer(t.win->id(), r.x + 100, r.y + 5);
    t.wm().post_pointer_button(t.win->id(), true, r.x + 100, r.y + 5, PointerButton::kPrimary, 1);
    (void)t.pump(3);
    CHECK(tree.style(thumb).fill == token(DG_TOKEN_COLOR_PRIMARY_PRESSED));
    t.wm().post_pointer_button(t.win->id(), false, r.x + 100, r.y + 5, PointerButton::kPrimary, 1);
    (void)t.pump(3);
    CHECK(tree.style(thumb).fill == token(DG_TOKEN_COLOR_PRIMARY_HOVER));
  }

  TEST_CASE("theme switch re-resolves var() tokens") {
    Rt t;
    const NodeId b = t.add(NodeKind::kButton);
    auto theme = std::make_shared<Theme>(load_builtin_theme().value());
    t.app.set_theme(theme, ThemeVariant::kLight);
    (void)t.pump(3);
    RenderTree& tree = t.win->layout().render();
    CHECK(tree.style(b).fill == theme->color_value(DG_TOKEN_COLOR_PRIMARY, ThemeVariant::kLight).value());
    CHECK(t.app.set_theme_variant(ThemeVariant::kDark) == Status::kOk);
    (void)t.pump(3);
    CHECK(tree.style(b).fill == theme->color_value(DG_TOKEN_COLOR_PRIMARY, ThemeVariant::kDark).value());
  }
}
