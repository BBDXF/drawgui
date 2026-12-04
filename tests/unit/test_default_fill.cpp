// Regression: ABI buttons and switches keep their stylesheet fill (button background,
// switch track, thumb) - including after the active theme is re-applied, which used to
// repaint every ABI box (button, track, thumb) with the plain-box surface colour.
#include <cstddef>
#include <string>
#include <cstdio>
#include <cstdint>
#include <vector>

#include <doctest/doctest.h>

#include "drawgui/abi/drawgui.h"
#include "drawgui/render/prop_ids.generated.h"
#include "dg_test_env.h"
#include "golden_image.h"

namespace {

using Px = std::uint32_t;

Px at(const dg::testing::Image& im, int x, int y) {
  const auto* p = &im.pixels[(static_cast<std::size_t>(y) * static_cast<std::size_t>(im.width) +
                              static_cast<std::size_t>(x)) * 4U];
  return (Px{p[0]} << 16) | (Px{p[1]} << 8) | Px{p[2]};
}

void run(int reapply, bool before = false) {
  dg::set_dummy_driver();
  dg_app_t* app = dg_app_create(nullptr);
  dg_theme_err err{};
  dg_theme_t* t = dg_theme_load_pack(app, "fluent2", &err);
  REQUIRE(t != nullptr);
  REQUIRE(dg_theme_set_variant(t, "light") == DG_ERR_OK);
  REQUIRE(dg_app_set_theme(app, t) == DG_ERR_OK);
  dg_window_opts o{};
  o.size = sizeof(o);
  o.title = "t";
  o.width = 400;
  o.height = 300;
  dg_window_t* w = dg_window_create(app, &o);
  dg_node_t* root = dg_node_create(app, DG_NODE_TYPE_BOX);
  dg_window_set_root(w, root);
  dg_value col{};
  col.size = sizeof col;
  col.type = DG_VALUE_ENUM;
  col.bits = DG_DIRECTION_COLUMN;
  dg_node_set_prop(root, DG_PROP_DIRECTION, &col);
  for (int i = 0; before && i < reapply; ++i) {  // a theme switch before any control exists
    REQUIRE(dg_theme_set_variant(t, "light") == DG_ERR_OK);
  }
  dg_node_t* b = dg_create(root, DG_COMPONENT_BUTTON, nullptr, nullptr, 0);
  dg_node_t* s = dg_create(root, DG_COMPONENT_SWITCH, nullptr, nullptr, 0);
  REQUIRE(b != nullptr);
  REQUIRE(s != nullptr);
  dg_node_set_class(b, "dg-button");
  dg_node_set_text(b, DG_PROP_TEXT, "B", 1);
  dg_node_set_text(s, DG_PROP_TEXT, "S", 1);
  for (int i = 0; !before && i < reapply; ++i) {  // what a gallery's theme dropdown does at startup
    REQUIRE(dg_theme_set_variant(t, "light") == DG_ERR_OK);
    REQUIRE(dg_app_set_theme(app, t) == DG_ERR_OK);
  }
  const char* png = nullptr;
  for (int i = 0; i < 3; ++i) {
    dg_wait_events(app, 5);
    dg_event ev[8];
    for (auto& e : ev) e.size = sizeof e;
    dg_poll_events(app, ev, 8);
    png = dg_debug_capture_png(w);
  }
  REQUIRE(png != nullptr);
  const auto* bytes = reinterpret_cast<const std::uint8_t*>(png);
  const auto img = dg::testing::decode_png(
      std::vector<std::uint8_t>(bytes, bytes + dg_debug_capture_png_len()));
  REQUIRE(img.has_value());
  int x = 0, y = 0, rw = 0, rh = 0;
  REQUIRE(dg_node_get_rect(b, &x, &y, &rw, &rh) == DG_ERR_OK);
  CHECK(at(*img, x + 6, y + rh / 2) == 0x0F6CBDU);  // fluent2 color.primary
  {  // the label is color.on-primary (white), not dark
    int white = 0, dark = 0;
    for (int yy = y; yy < y + rh; ++yy) {
      for (int xx = x; xx < x + rw; ++xx) {
        const Px p = at(*img, xx, yy);
        white += (p & 0xFF) > 0xE0 && ((p >> 8) & 0xFF) > 0xE0 ? 1 : 0;
        dark += (p & 0xFF) < 0x60 ? 1 : 0;
      }
    }
    CHECK(white > 0);
    CHECK(dark == 0);
  }
  REQUIRE(dg_node_get_rect(s, &x, &y, &rw, &rh) == DG_ERR_OK);
  CHECK(rw > 0);
  dg_node_t* th = dg_component_part(s, "thumb");
  dg_node_t* tr = dg_component_part(s, "track");
  REQUIRE(th != nullptr);
  REQUIRE(tr != nullptr);
  int tx = 0, ty = 0, tw = 0, thh = 0, rx = 0, ry = 0, rrw = 0, rrh = 0;
  REQUIRE(dg_node_get_rect(th, &tx, &ty, &tw, &thh) == DG_ERR_OK);
  REQUIRE(dg_node_get_rect(tr, &rx, &ry, &rrw, &rrh) == DG_ERR_OK);
  CHECK(tw == 12);
  CHECK(thh == 12);
  CHECK(at(*img, tx + tw / 2, ty + thh / 2) == 0x242424U);  // unchecked: color.on-surface
  CHECK(tx - rx < 10);  // unchecked: thumb at the left end
  dg_value on{};
  on.size = sizeof on;
  on.type = DG_VALUE_BOOL;
  on.bits = 1;
  REQUIRE(dg_node_set_prop(s, DG_PROP_CHECKED, &on) == DG_ERR_OK);
  const char* png2 = nullptr;
  for (int i = 0; i < 20; ++i) {
    dg_wait_events(app, 20);
    dg_event ev[8];
    for (auto& e : ev) e.size = sizeof e;
    dg_poll_events(app, ev, 8);
    png2 = dg_debug_capture_png(w);
  }
  REQUIRE(png2 != nullptr);
  const auto* b2 = reinterpret_cast<const std::uint8_t*>(png2);
  const auto img2 = dg::testing::decode_png(
      std::vector<std::uint8_t>(b2, b2 + dg_debug_capture_png_len()));
  REQUIRE(img2.has_value());
  REQUIRE(dg_node_get_rect(th, &tx, &ty, &tw, &thh) == DG_ERR_OK);
  CHECK(tw == 12);
  CHECK(tx - rx > 15);  // checked: thumb moved right
  CHECK(at(*img2, tx + tw / 2, ty + thh / 2) == 0xFFFFFFU);  // color.on-primary
  dg_app_destroy(app);
}

// The indicator's own rect, sampled at its centre-left (the stylesheet below paints its
// background so the selector's match is observable without depending on glyph rasterising).
Px indicator_px(dg_app_t* app, dg_window_t* w, dg_node_t* ind) {
  const char* png = nullptr;
  for (int i = 0; i < 3; ++i) {
    dg_wait_events(app, 5);
    dg_event ev[8];
    for (auto& e : ev) e.size = sizeof e;
    dg_poll_events(app, ev, 8);
    png = dg_debug_capture_png(w);
  }
  REQUIRE(png != nullptr);
  const auto* bytes = reinterpret_cast<const std::uint8_t*>(png);
  const auto img = dg::testing::decode_png(
      std::vector<std::uint8_t>(bytes, bytes + dg_debug_capture_png_len()));
  REQUIRE(img.has_value());
  int x = 0, y = 0, rw = 0, rh = 0;
  REQUIRE(dg_node_get_rect(ind, &x, &y, &rw, &rh) == DG_ERR_OK);
  return at(*img, x + rw / 2, y + rh / 2);
}

// `.dg-checkbox .indicator.checked:disabled` (class on the mark + :disabled inherited from the
// box) must match on the real host. A probe sheet reuses the exact selector with a background.
void checked_disabled_indicator() {
  dg::set_dummy_driver();
  dg_app_t* app = dg_app_create(nullptr);
  dg_theme_err err{};
  dg_theme_t* t = dg_theme_load_pack(app, "fluent2", &err);
  REQUIRE(t != nullptr);
  REQUIRE(dg_theme_set_variant(t, "light") == DG_ERR_OK);
  REQUIRE(dg_app_set_theme(app, t) == DG_ERR_OK);
  REQUIRE(dg_app_load_stylesheet(app,
      ".dg-checkbox .indicator.checked { background: #00ff00; }"
      ".dg-checkbox .indicator.checked:disabled { background: #ff00ff; }", 2) == DG_ERR_OK);
  dg_window_opts o{};
  o.size = sizeof(o);
  o.title = "t";
  o.width = 200;
  o.height = 100;
  dg_window_t* w = dg_window_create(app, &o);
  dg_node_t* root = dg_node_create(app, DG_NODE_TYPE_BOX);
  dg_window_set_root(w, root);
  dg_node_t* c = dg_create(root, DG_COMPONENT_CHECKBOX, nullptr, nullptr, 0);
  REQUIRE(c != nullptr);
  dg_value on{};
  on.size = sizeof on;
  on.type = DG_VALUE_BOOL;
  on.bits = 1;
  REQUIRE(dg_node_set_prop(c, DG_PROP_CHECKED, &on) == DG_ERR_OK);
  dg_node_t* ind = dg_component_part(c, "indicator");
  REQUIRE(ind != nullptr);
  CHECK(indicator_px(app, w, ind) == 0x00FF00U);  // checked class applies
  REQUIRE(dg_node_set_prop(c, DG_PROP_DISABLED, &on) == DG_ERR_OK);
  CHECK(indicator_px(app, w, ind) == 0xFF00FFU);  // + disabled (inherited) applies
  on.bits = 0;
  REQUIRE(dg_node_set_prop(c, DG_PROP_DISABLED, &on) == DG_ERR_OK);
  CHECK(indicator_px(app, w, ind) == 0x00FF00U);
  dg_app_destroy(app);
}

// The tick of a checked checkbox is drawn in color.on-primary (white) over the primary box, with the
// test font so the glyph rasterises headlessly: some indicator pixels are white, none are dark.
void checked_tick_on_primary() {
  dg::set_dummy_driver();
  dg_app_t* app = dg_app_create(nullptr);
  REQUIRE(dg_app_add_font(app, DG_TEST_FONT_DIR, "DgTest Latin") == DG_ERR_OK);
  dg_theme_err err{};
  dg_theme_t* t = dg_theme_load_pack(app, "fluent2", &err);
  REQUIRE(t != nullptr);
  REQUIRE(dg_theme_set_variant(t, "light") == DG_ERR_OK);
  REQUIRE(dg_app_set_theme(app, t) == DG_ERR_OK);
  dg_window_opts o{};
  o.size = sizeof(o);
  o.title = "t";
  o.width = 200;
  o.height = 100;
  dg_window_t* w = dg_window_create(app, &o);
  dg_node_t* root = dg_node_create(app, DG_NODE_TYPE_BOX);
  dg_window_set_root(w, root);
  dg_node_t* c = dg_create(root, DG_COMPONENT_CHECKBOX, nullptr, nullptr, 0);
  REQUIRE(c != nullptr);
  dg_value on{};
  on.size = sizeof on;
  on.type = DG_VALUE_BOOL;
  on.bits = 1;
  REQUIRE(dg_node_set_prop(c, DG_PROP_CHECKED, &on) == DG_ERR_OK);
  dg_node_t* ind = dg_component_part(c, "indicator");
  REQUIRE(ind != nullptr);
  const char* png = nullptr;
  for (int i = 0; i < 3; ++i) {
    dg_wait_events(app, 5);
    dg_event ev[8];
    for (auto& e : ev) e.size = sizeof e;
    dg_poll_events(app, ev, 8);
    png = dg_debug_capture_png(w);
  }
  REQUIRE(png != nullptr);
  const auto* bytes = reinterpret_cast<const std::uint8_t*>(png);
  const auto img = dg::testing::decode_png(
      std::vector<std::uint8_t>(bytes, bytes + dg_debug_capture_png_len()));
  REQUIRE(img.has_value());
  int x = 0, y = 0, rw = 0, rh = 0;
  REQUIRE(dg_node_get_rect(ind, &x, &y, &rw, &rh) == DG_ERR_OK);
  int white = 0, other = 0;
  for (int py = y; py < y + rh; ++py) {
    for (int px = x; px < x + rw; ++px) {
      const Px p = at(*img, px, py);
      if (p == 0xFFFFFFU) ++white;
      else if (p != 0x0F6CBDU) ++other;  // anti-aliased edge pixels blend white into primary
    }
  }
  CHECK(white > 0);  // the tick, color.on-primary
  CHECK(white > other / 4);
  dg_app_destroy(app);
}

}  // namespace

TEST_SUITE("default fill") {
  TEST_CASE("checked checkbox tick is on-primary") { checked_tick_on_primary(); }
  TEST_CASE("checked + disabled checkbox indicator takes the disabled colour") { checked_disabled_indicator(); }
  TEST_CASE("button and switch fills after creation") { run(0); }
  TEST_CASE("button and switch fills survive a theme re-apply") { run(2); }
  TEST_CASE("button label stays on-primary when the theme was switched before creation") { run(1, true); }
}
