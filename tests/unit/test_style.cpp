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
#include "app/style_layer.h"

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

  TEST_CASE("slots: fallback to normal, priority, bad pseudo combos, inheritance") {
    FakeHost h;
    const NodeId root = h.add(0);
    const NodeId a = h.add(root.index);
    const NodeId b = h.add(a.index);
    Engine e(&h);
    std::string err;
    CHECK_FALSE(e.load("Box{frobnicate:1} Box:hover:active{background:#0b0b0b}"
                       "Box:nope{color:#fff} Box:hover .x{color:#fff}", &err));
    CHECK(e.rule_count() == 0);  // unknown prop, pseudo combo, unknown pseudo, ancestor pseudo
    CHECK(e.load("Box:hover{background:#0a0a0a} Box:active{background:#0b0b0b}"
                 "Box:focus{background:#0c0c0c} Box:checked{background:#0d0d0d}"
                 "Box:disabled{background:#0e0e0e} Box{color:var(--color-primary);"
                 "padding:1 2;gap:var(--space-sm)}"));
    e.register_node(root, "Root");
    e.register_node(a, "Box");
    e.register_node(b, "Part");
    e.flush();
    CHECK_FALSE(h.bg(a).has_value());  // no normal slot -> nothing to show
    CHECK(e.computed(a, DG_PROP_TEXT_COLOR)->value.as_color() == rgb(1, 2, 3));  // token
    CHECK(e.computed(b, DG_PROP_TEXT_COLOR)->value.as_color() == rgb(1, 2, 3));  // inherited
    CHECK(e.computed(a, DG_PROP_PADDING_L)->value.scalar() == doctest::Approx(2.0F));
    CHECK(e.computed(a, DG_PROP_GAP)->value.scalar() == doctest::Approx(7.0F));
    e.set_state(a, kChecked, true);
    e.flush();
    CHECK(h.bg(a) == rgb(13, 13, 13));
    e.set_state(a, kFocus, true);
    e.flush();
    CHECK(h.bg(a) == rgb(12, 12, 12));  // focus > checked
    e.set_state(a, kHover, true);
    e.flush();
    CHECK(h.bg(a) == rgb(10, 10, 10));  // hover > focus
    e.set_state(a, kActive, true);
    e.flush();
    CHECK(h.bg(a) == rgb(11, 11, 11));  // active > hover
    h.dis = true;
    e.invalidate_subtree(a);
    e.flush();
    CHECK(h.bg(a) == rgb(14, 14, 14));  // disabled beats all
    h.dis = false;
    e.invalidate_subtree(a);
    e.set_state(a, kHover | kActive | kFocus | kChecked, false);
    e.flush();
    CHECK(h.bg(a) == Color{});  // back to the initial value
  }

  TEST_CASE("state change re-picks without rule matching; unset slot falls back to normal") {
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
    e.set_state(items[151], kActive, true);  // no active slot: nothing to do
    e.flush();
    CHECK(e.stats().restyled == 0);
    CHECK(e.stats().rules_tested == 0);
    CHECK(e.stats().repicked == 1);
    CHECK(h.bg(items[150]) == rgb(0x22, 0x22, 0x22));
    CHECK(h.bg(items[151]) == rgb(0x11, 0x11, 0x11));
  }

  TEST_CASE("inline beats the sheet per slot; the other slots keep the sheet") {
    FakeHost h;
    const NodeId root = h.add(0);
    const NodeId a = h.add(root.index);
    const NodeId b = h.add(a.index);
    Engine e(&h);
    CHECK(e.load("Box{background:#111;color:#999} Box:hover{background:#222} Box:active{background:#333}"));
    e.register_node(root, "Root");
    e.register_node(a, "Box");
    e.register_node(b, "Part");
    e.flush();
    const auto bg = [](Color c) {
      return Resolved{DG_PROP_BACKGROUND_COLOR, Decl::Kind::kValue, PropValue::color(c), nullptr};
    };
    e.set_inline(a, kSlotHover, bg(rgb(9, 9, 9)), false);
    CHECK(h.bg(a) == rgb(0x11, 0x11, 0x11));  // not hovered yet
    e.set_state(a, kHover, true);
    e.flush();
    CHECK(h.bg(a) == rgb(9, 9, 9));
    e.set_state(a, kActive, true);
    e.flush();
    CHECK(h.bg(a) == rgb(0x33, 0x33, 0x33));  // sheet's active slot untouched
    e.set_state(a, kActive, false);
    e.set_inline(a, kSlotNormal, bg(rgb(5, 5, 5)), false);
    e.set_state(a, kHover, false);
    e.flush();
    CHECK(h.bg(a) == rgb(5, 5, 5));  // inline normal beats the sheet's normal
    e.set_inline(a, kSlotNormal,
                 Resolved{DG_PROP_TEXT_COLOR, Decl::Kind::kValue, PropValue::color(rgb(7, 7, 7)), nullptr},
                 false);
    e.flush();
    CHECK(e.computed(b, DG_PROP_TEXT_COLOR)->value.as_color() == rgb(7, 7, 7));  // inline text inherits
    // a restyle (class change) keeps the inline values
    e.add_class(a, "z");
    e.flush();
    CHECK(h.bg(a) == rgb(5, 5, 5));
  }

  TEST_CASE("auto-derive: a caller fill gets derived hover / active, a sheet hover wins") {
    FakeHost h;
    const NodeId root = h.add(0);
    const NodeId a = h.add(root.index);
    const NodeId c = h.add(root.index);
    Engine e(&h);
    // the DEFAULT layer expects state visuals ...
    CHECK(e.load("Btn{background:#808080} Btn:hover{background:#ff00ff} Btn:active{background:#00ff00}",
                 nullptr, kLayerDefault));
    // ... the app only sets a normal fill on .red, and a full set on .own
    CHECK(e.load(".red{background:#c80000} .own{background:#c80000} .own:hover{background:#010203}",
                 nullptr, kLayerApp));
    e.register_node(root, "Root");
    e.register_node(a, "Btn");
    e.register_node(c, "Btn");
    e.add_class(a, "red");
    e.add_class(c, "own");
    e.flush();
    e.set_state(a, kHover, true);
    e.set_state(c, kHover, true);
    e.flush();
    CHECK(h.bg(a) == rgb(204, 18, 18));  // lightened: token (fake host: 7%) toward white
    CHECK(h.bg(c) == rgb(1, 2, 3));                                  // explicit app hover wins
    e.set_state(a, kActive, true);
    e.flush();
    CHECK(h.bg(a) == rgb(186, 0, 0));  // darkened: token toward black
    // inline normal on an untouched Btn derives too
    const NodeId d = h.add(root.index);
    e.register_node(d, "Btn");
    e.flush();
    e.set_inline(d, kSlotNormal,
                 Resolved{DG_PROP_BACKGROUND_COLOR, Decl::Kind::kValue, PropValue::color(rgb(0, 100, 0)), nullptr},
                 false);
    e.set_state(d, kHover, true);
    e.flush();
    CHECK(h.bg(d) == rgb(18, 111, 18));
  }

  TEST_CASE("layers: app > theme > default regardless of specificity and load order") {
    FakeHost h;
    const NodeId root = h.add(0);
    const NodeId a = h.add(root.index);
    Engine e(&h);
    CHECK(e.load("Box{background:#030303}", nullptr, kLayerApp));
    CHECK(e.load("#n.k{background:#010101}", nullptr, kLayerDefault));
    CHECK(e.load("Box{background:#020202}", nullptr, kLayerTheme));
    e.register_node(root, "Root");
    e.register_node(a, "Box");
    e.set_name(a, "n");
    e.add_class(a, "k");
    e.flush();
    CHECK(h.bg(a) == rgb(3, 3, 3));
    e.clear_rules();
    CHECK(e.load("Box{background:#020202}", nullptr, kLayerTheme));
    CHECK(e.load("#n.k{background:#010101}", nullptr, kLayerDefault));
    e.restyle_all(root);
    CHECK(h.bg(a) == rgb(2, 2, 2));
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
    CHECK(tree.style(b).fill == Color::rgba(204, 0, 0));  // inline normal; the sheet's hover slot stays
    // per-state slot via the new call; inline normal keeps the sheet's hover
    CHECK(t.win->set_prop_state(b, DG_PROP_BACKGROUND_COLOR, 1, PropValue::color(Color::rgba(1, 2, 3))) ==
          Status::kOk);
    (void)t.pump(3);
    CHECK(tree.style(b).fill == Color::rgba(1, 2, 3));
    CHECK(t.win->set_prop_state(b, DG_PROP_VALUE, 1, PropValue::number(1)) == Status::kUnsupported);
    CHECK(t.win->set_prop_state(b, DG_PROP_BACKGROUND_COLOR, 9, PropValue::color(Color{})) ==
          Status::kInvalidArgument);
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

  TEST_CASE("transition: parsed into a pseudo-prop, applied after the first values") {
    FakeHost h;
    const NodeId root = h.add(0);
    const NodeId a = h.add(root.index);
    Engine e(&h);
    std::string err;
    CHECK_FALSE(e.load("Box{transition:wobble 100ms}", &err));
    CHECK_FALSE(e.load("Box{transition:background fast}", &err));
    CHECK(e.load("Box{background:#111;transition:background 100ms ease, opacity .2s linear}"));
    e.register_node(root, "Root");
    e.register_node(a, "Box");
    e.flush();
    const auto it = h.values.find({a.index, kTransitionProp});
    REQUIRE(it != h.values.end());
    CHECK(it->second.extra->text ==
          std::to_string(DG_PROP_BACKGROUND_COLOR) + ":100:4;" + std::to_string(DG_PROP_OPACITY) + ":200:1;");
    CHECK(Engine::inline_eligible(kTransitionProp) == false);
  }

  TEST_CASE("state change writes only the props that differ (layout props are ordinary writes)") {
    FakeHost h;
    const NodeId root = h.add(0);
    const NodeId a = h.add(root.index);
    const NodeId b = h.add(root.index);
    Engine e(&h);
    CHECK(e.load("Box{background:#111;padding:4px} .p:hover{padding:9px} .c:hover{background:#222}"));
    e.register_node(root, "Root");
    e.register_node(a, "Box");
    e.register_node(b, "Box");
    e.add_class(a, "p");
    e.add_class(b, "c");
    e.flush();
    h.writes = 0;
    e.set_state(b, kHover, true);
    e.flush();
    CHECK(h.writes == 1);  // paint-only: the fill alone
    CHECK(h.bg(b) == rgb(0x22, 0x22, 0x22));
    h.writes = 0;
    e.set_state(a, kHover, true);
    e.flush();
    CHECK(h.writes == 4);  // padding t/r/b/l, no colour
    CHECK(h.values[{a.index, DG_PROP_PADDING_T}].value.scalar() == 9.0F);
    e.set_state(a, kHover, false);
    e.flush();
    CHECK(h.values[{a.index, DG_PROP_PADDING_T}].value.scalar() == 4.0F);
  }

  TEST_CASE("hover on a layout prop relayouts; a transition interpolates the fill") {
    Rt t;
    std::int64_t now_ms = dg::steady_anim_time().ms;
    t.app.set_clock([&now_ms] { return dg::AnimTime{now_ms}; });
    const NodeId pad = t.add(NodeKind::kButton);
    t.set(pad, DG_PROP_WIDTH, PropValue::length(120.0F));
    t.set(pad, DG_PROP_HEIGHT, PropValue::length(60.0F));
    const NodeId kid = t.add(NodeKind::kBox, pad);
    t.set(kid, DG_PROP_GROW, PropValue::number(1.0F));
    t.set(kid, DG_PROP_HEIGHT, PropValue::length(10.0F));
    const NodeId fade = t.add(NodeKind::kButton);
    REQUIRE(t.win->add_class(pad, "pad") == Status::kOk);
    REQUIRE(t.win->add_class(fade, "fade") == Status::kOk);
    CHECK(t.app.load_stylesheet(
              "Button.pad:hover{padding:20px}"
              "Button.fade{background:#000000;transition:background 100ms linear}"
              "Button.fade:hover{background:#ffffff}") == Status::kOk);
    (void)t.pump(3);
    RenderTree& tree = t.win->layout().render();
    const PixelRect before = t.bounds(pad);
    const int kid_w = t.bounds(kid).width;
    t.wm().warp_pointer(t.win->id(), before.x + 100, before.y + 50);
    (void)t.pump(3);
    CHECK(t.bounds(kid).width < kid_w);  // padding differs between slots -> relayout
    const PixelRect fr = t.bounds(fade);
    CHECK(tree.style(fade).fill == Color::rgba(0, 0, 0));
    t.wm().warp_pointer(t.win->id(), fr.x + 3, fr.y + 3);
    (void)t.pump(3);
    const Color start = tree.style(fade).fill;
    CHECK(start.red() < 255);  // not snapped to the hover value
    now_ms += 50;
    (void)t.pump(3);
    const Color mid = tree.style(fade).fill;
    CHECK(mid.red() > start.red());
    CHECK(mid.red() < 255);
    now_ms += 200;
    (void)t.pump(3);
    CHECK(tree.style(fade).fill == Color::rgba(255, 255, 255));
  }

  TEST_CASE("loader warns (sheet:line + reason) for dropped parts and keeps valid declarations") {
    FakeHost h;
    Engine e(&h);
    std::vector<std::string> warns;
    e.set_warning_handler([&](const std::string& m) { warns.push_back(m); });
    const bool ok = e.load("/* c */\nBox { background:#111; frobnicate:1; color:#222 }\n"
                           ".a .b:checked .c { color:#333 }\nBox:hover:active { color:#444 }\n",
                           nullptr, kLayerApp, "t.css");
    CHECK_FALSE(ok);
    REQUIRE(warns.size() == 3);
    CHECK(warns[0].rfind("t.css:2:", 0) == 0);
    CHECK(warns[0].find("frobnicate") != std::string::npos);
    CHECK(warns[1].rfind("t.css:3:", 0) == 0);
    CHECK(warns[2].rfind("t.css:4:", 0) == 0);
    const NodeId root = h.add(0);
    e.register_node(root, "Box");
    e.flush();
    CHECK(h.values.count({root.index, static_cast<std::uint16_t>(DG_PROP_BACKGROUND_COLOR)}) == 1);
    CHECK(h.values.count({root.index, static_cast<std::uint16_t>(DG_PROP_TEXT_COLOR)}) == 1);
  }

  TEST_CASE("the default stylesheet loads with zero warnings") {
    FakeHost h;
    Engine e(&h);
    std::vector<std::string> warns;
    e.set_warning_handler([&](const std::string& m) { warns.push_back(m); });
    CHECK(e.load(dg::app_detail::default_stylesheet(), nullptr, kLayerDefault, "default"));
    for (const auto& w : warns) MESSAGE(w);
    CHECK(warns.empty());
  }
}
