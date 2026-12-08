// Style and theme: stylesheet cascade (default < theme < app), state slot
// priority, inline-vs-sheet, loader warnings, the builtin and preset themes
// loading cleanly, light/dark switching and dg_app_set_tokens.

#include <cstdint>
#include <cstring>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <doctest/doctest.h>

#include "drawgui/abi/drawgui.h"
#include "drawgui/theme/theme_loader.h"
#include "drawgui/theme/theme_package.h"
#include "runtime_fixture.h"
#include "style/style.h"
#include "app/style_layer.h"
#include "dg_test_env.h"

using namespace dg;
using namespace dg::style;
using runtime_test::Rt;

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

  TEST_CASE("ancestor-state rules: new/re-classed children see the current state; unrelated hover does not re-match") {
    FakeHost h;
    const NodeId root = h.add(0);
    const NodeId card = h.add(root.index);
    const NodeId other = h.add(root.index);
    const NodeId kid = h.add(card.index);
    std::vector<NodeId> many;
    for (int i = 0; i < 20; ++i) {
      many.push_back(h.add(other.index));
    }
    Engine e(&h);
    CHECK(e.load(".card:hover .x{background:#0a0a0a} .x{background:#0b0b0b}"));
    e.register_node(root, "Box");
    e.register_node(card, "Box");
    e.register_node(other, "Box");
    e.register_node(kid, "Box");
    for (const NodeId n : many) {
      e.register_node(n, "Box");
      e.add_class(n, "x");
    }
    e.add_class(card, "card");
    e.flush();
    e.set_state(card, kHover, true);
    e.flush();
    e.add_class(kid, "x");  // classed while the ancestor is already hovered
    e.flush();
    CHECK(h.bg(kid) == rgb(10, 10, 10));
    e.set_state(card, kHover, false);
    e.flush();
    CHECK(h.bg(kid) == rgb(11, 11, 11));
    // `other` is not a .card: its hover must not re-match its subtree
    e.reset_stats();
    e.set_state(other, kHover, true);
    e.flush();
    CHECK(e.stats().restyled == 0);
  }

  TEST_CASE("slots: fallback to normal, priority, bad pseudo combos, inheritance") {
    FakeHost h;
    const NodeId root = h.add(0);
    const NodeId a = h.add(root.index);
    const NodeId b = h.add(a.index);
    Engine e(&h);
    std::string err;
    CHECK_FALSE(e.load("Box{frobnicate:1} Box:hover:active{background:#0b0b0b}"
                       "Box:nope{color:#fff} Box:disabled .x{color:#fff}", &err));
    CHECK(e.rule_count() == 0);  // unknown prop, pseudo combo, unknown pseudo, ancestor :disabled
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

  TEST_CASE("theme variant switch changes colours only: geometry of table/list/percent boxes is kept") {
    Rt t(600, 400);
    auto theme = std::make_shared<Theme>(load_builtin_theme().value());
    t.app.set_theme(theme, ThemeVariant::kLight);
    const NodeId box = t.add(NodeKind::kBox);
    t.set(box, DG_PROP_WIDTH, PropValue::percent(50));
    t.set(box, DG_PROP_HEIGHT, PropValue::length(40));
    const NodeId table = t.add(NodeKind::kTable);
    t.set(table, DG_PROP_WIDTH, PropValue::percent(100));
    t.set(table, DG_PROP_HEIGHT, PropValue::length(120));
    const NodeId list = t.add(NodeKind::kList);
    t.set(list, DG_PROP_WIDTH, PropValue::percent(80));
    t.set(list, DG_PROP_HEIGHT, PropValue::length(80));
    auto tr = t.win->table(table);
    REQUIRE(tr.has_value());
    REQUIRE(tr.value().set_columns({{"A", std::nullopt, 50.0F, true}, {"B", std::nullopt, std::nullopt, true}}) == Status::kOk);
    REQUIRE(tr.value().set_rows({{"a", "b"}, {"c", "d"}}) == Status::kOk);
    (void)t.pump(4);
    const NodeId all[] = {box, table, list};
    PixelRect before[3];
    for (int i = 0; i < 3; ++i) before[i] = t.bounds(all[i]);
    CHECK(before[1].width > 300);
    for (const ThemeVariant v : {ThemeVariant::kDark, ThemeVariant::kLight, ThemeVariant::kDark}) {
      REQUIRE(t.app.set_theme_variant(v) == Status::kOk);
      (void)t.pump(4);
      for (int i = 0; i < 3; ++i) {
        const PixelRect now = t.bounds(all[i]);
        CHECK(now.x == before[i].x);
        CHECK(now.y == before[i].y);
        CHECK(now.width == before[i].width);
        CHECK(now.height == before[i].height);
      }
    }
  }

  TEST_CASE("loader warns (sheet:line + reason) for dropped parts and keeps valid declarations") {
    FakeHost h;
    Engine e(&h);
    std::vector<std::string> warns;
    e.set_warning_handler([&](const std::string& m) { warns.push_back(m); });
    const bool ok = e.load("/* c */\nBox { background:#111; frobnicate:1; color:#222 }\n"
                           "Box:hover:active { color:#444 }\n",
                           nullptr, kLayerApp, "t.css");
    CHECK_FALSE(ok);
    REQUIRE(warns.size() == 2);
    CHECK(warns[0].rfind("t.css:2:", 0) == 0);
    CHECK(warns[0].find("frobnicate") != std::string::npos);
    CHECK(warns[1].rfind("t.css:3:", 0) == 0);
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

TEST_SUITE("theme") {
  TEST_CASE("builtin and every preset theme load with zero errors and resolve core tokens") {
    for (const char* dir : {"builtin", "presets/ant", "presets/material3", "presets/shadcn"}) {
      const std::string path = std::string(DG_TEST_FIXTURE_DIR "/../../themes/") + dir;
      INFO(path);
      const Expected<ThemePackage, ThemeLoadError> pkg = ThemePackage::open(path);
      REQUIRE(pkg.has_value());
      const Expected<Theme, ThemeLoadError> theme = pkg.value().load_theme_json();
      REQUIRE(theme.has_value());
      CHECK(theme.value().color_value(DG_TOKEN_COLOR_PRIMARY, ThemeVariant::kLight).has_value());
      CHECK(theme.value().color_value(DG_TOKEN_COLOR_PRIMARY, ThemeVariant::kDark).has_value());
    }
    CHECK(load_builtin_theme().has_value());
  }

  TEST_CASE("a malformed or unknown-token theme is rejected, not half-applied") {
    CHECK_FALSE(load_theme("{").has_value());
    CHECK_FALSE(load_theme(R"({"schema_version":1,"base":{"no.such-token":1},"variants":{}})").has_value());
  }

  TEST_CASE("dg_app_set_tokens validates, applies and accumulates app-tier tokens") {
    set_dummy_driver();
    dg_app_t* app = dg_app_create(nullptr);
    REQUIRE(app != nullptr);
    CHECK(dg_app_set_tokens(app, "{", 1) == DG_ERR_INVALID_ARGUMENT);
    CHECK(dg_app_set_tokens(app, nullptr, 0) == DG_ERR_INVALID_ARGUMENT);
    const char* ok =
        R"({"schema_version":1,"base":{"size.icon":20},"variants":{"light":{},"dark":{"color.primary":"#ff0000ff"}}})";
    CHECK(dg_app_set_tokens(app, ok, static_cast<uint32_t>(std::strlen(ok))) == DG_ERR_OK);
    CHECK(dg_app_set_tokens(app, ok, static_cast<uint32_t>(std::strlen(ok))) == DG_ERR_OK);
    dg_app_destroy(app);
  }
}
