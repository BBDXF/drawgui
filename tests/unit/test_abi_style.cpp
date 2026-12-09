// Stylesheet / theme / paint-property smoke tests through the public C ABI: semantic tokens, gradient,
// image blur, location loading + theme pair, icon colour, ancestor-state selectors, table frame,
// slider/progress part sizes and the stack container. One case per feature.

#include <array>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include <doctest/doctest.h>

#include "drawgui/abi/drawgui.h"
#include "drawgui/render/prop_ids.generated.h"
#include "dg_test_env.h"
#include "golden_image.h"
#include "drawgui/theme/token_ids.generated.h"

namespace abi_style {



namespace {

struct Reg {
  dg_app_t* app = nullptr;
  dg_window_t* window = nullptr;
  dg_node_t* root = nullptr;
  Reg() {
    dg::set_dummy_driver();
    app = dg_app_create(nullptr);
    REQUIRE(app != nullptr);
    dg_window_opts o{};
    o.size = sizeof(o);
    o.title = "reg";
    o.width = 200;
    o.height = 160;
    window = dg_window_create(app, &o);
    REQUIRE(window != nullptr);
    root = dg_node_create(app, DG_NODE_TYPE_BOX);
    REQUIRE(dg_window_set_root(window, root) == DG_ERR_OK);
  }
  Reg(const Reg&) = delete;
  Reg& operator=(const Reg&) = delete;
  ~Reg() { dg_app_destroy(app); }
};

}  // namespace

TEST_SUITE("abi style and paint properties") {
  TEST_CASE("semantic tokens: status button classes use them; translucent fills composite over the backdrop") {
    const Reg r;
    const auto setp = [](dg_node_t* n, std::uint16_t prop, std::uint32_t type, float num, std::uint32_t bits) {
      dg_value v{};
      v.size = sizeof(v);
      v.type = type;
      v.number = num;
      v.bits = bits;
      REQUIRE(dg_node_set_prop(n, prop, &v) == DG_ERR_OK);
    };
    dg_node_t* plain = dg_create(r.root, DG_COMPONENT_BUTTON, nullptr, nullptr, 0);
    dg_node_t* danger = dg_create(r.root, DG_COMPONENT_BUTTON, nullptr, nullptr, 0);
    REQUIRE(plain != nullptr);
    REQUIRE(danger != nullptr);
    REQUIRE(dg_node_set_class(danger, "danger") == DG_ERR_OK);
    dg_node_t* backdrop = dg_create(r.root, DG_COMPONENT_BOX, nullptr, nullptr, 0);
    REQUIRE(backdrop != nullptr);
    setp(backdrop, DG_PROP_WIDTH, DG_VALUE_LENGTH, 100, DG_LENGTH_UNIT_PX);
    setp(backdrop, DG_PROP_HEIGHT, DG_VALUE_LENGTH, 100, DG_LENGTH_UNIT_PX);
    setp(backdrop, DG_PROP_BACKGROUND_COLOR, DG_VALUE_COLOR, 0, 0xFFFFFFFFU);
    dg_node_t* tint = dg_create(backdrop, DG_COMPONENT_BOX, nullptr, nullptr, 0);
    REQUIRE(tint != nullptr);
    setp(tint, DG_PROP_WIDTH, DG_VALUE_LENGTH, 50, DG_LENGTH_UNIT_PX);
    setp(tint, DG_PROP_HEIGHT, DG_VALUE_LENGTH, 50, DG_LENGTH_UNIT_PX);
    setp(tint, DG_PROP_BACKGROUND_COLOR, DG_VALUE_COLOR, 0, 0x80000000U);  // 50% black
    for (int i = 0; i < 6; ++i) {
      REQUIRE(dg_wait_events(r.app, 20) >= 0);
      dg_event events[32];
      (void)dg_poll_events(r.app, events, 32);
    }
    dg_value a{};
    dg_value b{};
    a.size = sizeof(a);
    b.size = sizeof(b);
    REQUIRE(dg_node_get_prop(plain, DG_PROP_BACKGROUND_COLOR, &a) == DG_ERR_OK);
    REQUIRE(dg_node_get_prop(danger, DG_PROP_BACKGROUND_COLOR, &b) == DG_ERR_OK);
    CHECK(a.bits != b.bits);  // the danger class swaps the primary fill for color.danger
    const char* png = dg_debug_capture_png(r.window);
    REQUIRE(png != nullptr);
    const std::vector<std::uint8_t> bytes(png, png + dg_debug_capture_png_len());
    const auto img = dg::testing::decode_png(bytes);
    REQUIRE(img.has_value());
    const auto lum = [&](int x, int y) {
      const std::uint8_t* p = &img->pixels[(static_cast<std::size_t>(y) * static_cast<std::size_t>(img->width) + static_cast<std::size_t>(x)) * 4];
      return static_cast<int>(p[0]) + p[1] + p[2];
    };
    // locate the backdrop by scanning for the white->tinted transition on any row is overkill;
    // just require a mid-grey (neither white nor black) pixel exists: the blend result.
    bool mid = false;
    for (int y = 0; y < img->height && !mid; ++y) {
      for (int x = 0; x < img->width; ++x) {
        const int l = lum(x, y);
        if (l > 3 * 100 && l < 3 * 160) { mid = true; break; }
      }
    }
    CHECK(mid);
  }

  TEST_CASE("gradient: dg_node_set_gradient and a stylesheet linear-gradient paint a change across the node, clipped by the radius") {
    const Reg r;
    const auto setp = [](dg_node_t* n, std::uint16_t prop, std::uint32_t type, float num, std::uint32_t bits) {
      dg_value v{};
      v.size = sizeof(v);
      v.type = type;
      v.number = num;
      v.bits = bits;
      REQUIRE(dg_node_set_prop(n, prop, &v) == DG_ERR_OK);
    };
    setp(r.root, DG_PROP_DIRECTION, DG_VALUE_ENUM, 0, DG_DIRECTION_COLUMN);
    REQUIRE(dg_app_load_stylesheet(r.app, ".sheet { background: linear-gradient(to right, #ff0000, var(--color-primary)); }", DG_STYLE_LAYER_APP) >= 0);
    dg_node_t* a = dg_create(r.root, DG_COMPONENT_BOX, nullptr, nullptr, 0);
    dg_node_t* b = dg_create(r.root, DG_COMPONENT_BOX, nullptr, nullptr, 0);
    REQUIRE(a != nullptr);
    REQUIRE(b != nullptr);
    for (dg_node_t* n : {a, b}) {
      setp(n, DG_PROP_WIDTH, DG_VALUE_LENGTH, 100, DG_LENGTH_UNIT_PX);
      setp(n, DG_PROP_HEIGHT, DG_VALUE_LENGTH, 40, DG_LENGTH_UNIT_PX);
    }
    setp(a, DG_PROP_BORDER_RADIUS_TL, DG_VALUE_FLOAT, 30, 0);
    const float offsets[2] = {0.0F, 1.0F};
    const std::uint32_t colors[2] = {0xFF000000U, 0xFFFFFFFFU};
    CHECK(dg_node_set_gradient(a, DG_PROP_BACKGROUND_GRADIENT, 0.0F, offsets, colors, 2) == DG_ERR_OK);
    const float bad[2] = {0.5F, 0.5F};
    CHECK(dg_node_set_gradient(a, DG_PROP_BACKGROUND_GRADIENT, 0.0F, bad, colors, 2) == DG_ERR_VALUE_OUT_OF_RANGE);
    CHECK(dg_node_set_gradient(a, DG_PROP_WIDTH, 0.0F, offsets, colors, 2) != DG_ERR_OK);
    REQUIRE(dg_node_set_class(b, "sheet") == DG_ERR_OK);
    for (int i = 0; i < 6; ++i) {
      REQUIRE(dg_wait_events(r.app, 20) >= 0);
      dg_event events[32];
      (void)dg_poll_events(r.app, events, 32);
    }
    const char* png = dg_debug_capture_png(r.window);
    REQUIRE(png != nullptr);
    const std::vector<std::uint8_t> bytes(png, png + dg_debug_capture_png_len());
    const auto img = dg::testing::decode_png(bytes);
    REQUIRE(img.has_value());
    const auto px = [&](int x, int y) {
      const std::uint8_t* p = &img->pixels[(static_cast<std::size_t>(y) * static_cast<std::size_t>(img->width) + static_cast<std::size_t>(x)) * 4];
      return std::array<int, 3>{p[0], p[1], p[2]};
    };
    const auto sum = [](std::array<int, 3> c) { return c[0] + c[1] + c[2]; };
    CHECK(sum(px(95, 20)) > sum(px(10, 20)) + 150);  // black -> white, left to right
    CHECK(px(50, 20) != px(10, 20));
    CHECK(px(1, 1) != px(10, 20));                    // the rounded corner is clipped: not gradient-coloured
    CHECK(px(10, 60) != px(95, 60));                  // stylesheet gradient (box b, second row)
  }

  TEST_CASE("image_blur softens a bitmap, stays inside the node, and is range-checked") {
    const Reg r;
    const std::uint8_t png2x2[] = {137,80,78,71,13,10,26,10,0,0,0,13,73,72,68,82,0,0,0,2,0,0,0,2,8,6,0,0,0,114,182,13,36,0,0,0,17,73,68,65,84,120,156,99,248,207,192,240,31,132,65,8,12,1,69,204,7,249,202,39,25,207,0,0,0,0,73,69,78,68,174,66,96,130};
    dg_node_t* image = dg_create(r.root, DG_COMPONENT_BOX, nullptr, nullptr, 0);
    REQUIRE(image != nullptr);
    const auto setf = [&](std::uint16_t prop, std::uint32_t type, float num, std::uint32_t bits) {
      dg_value v{};
      v.size = sizeof(v);
      v.type = type;
      v.number = num;
      v.bits = bits;
      return dg_node_set_prop(image, prop, &v);
    };
    REQUIRE(setf(DG_PROP_WIDTH, DG_VALUE_LENGTH, 80, DG_LENGTH_UNIT_PX) == DG_ERR_OK);
    REQUIRE(setf(DG_PROP_HEIGHT, DG_VALUE_LENGTH, 80, DG_LENGTH_UNIT_PX) == DG_ERR_OK);
    {
      dg_value dir{};
      dir.size = sizeof(dir);
      dir.type = DG_VALUE_ENUM;
      dir.bits = DG_DIRECTION_COLUMN;
      REQUIRE(dg_node_set_prop(r.root, DG_PROP_DIRECTION, &dir) == DG_ERR_OK);
    }
    REQUIRE(dg_node_set_image_data(image, png2x2, sizeof(png2x2), 0) >= 0);
    const auto capture = [&]() {
      for (int i = 0; i < 4; ++i) {
        REQUIRE(dg_wait_events(r.app, 20) >= 0);
        dg_event events[32];
        (void)dg_poll_events(r.app, events, 32);
      }
      const char* png = dg_debug_capture_png(r.window);
      REQUIRE(png != nullptr);
      const std::vector<std::uint8_t> bytes(png, png + dg_debug_capture_png_len());
      const auto img = dg::testing::decode_png(bytes);
      REQUIRE(img.has_value());
      return *img;
    };
    const auto before = capture();
    CHECK(setf(DG_PROP_IMAGE_BLUR, DG_VALUE_FLOAT, 12, 0) == DG_ERR_OK);
    CHECK(setf(DG_PROP_IMAGE_BLUR, DG_VALUE_FLOAT, -1, 0) != DG_ERR_OK);
    CHECK(setf(DG_PROP_IMAGE_BLUR, DG_VALUE_FLOAT, 1000, 0) != DG_ERR_OK);
    const auto after = capture();
    REQUIRE(before.width == after.width);
    int changed_inside = 0;
    int changed_outside = 0;
    for (int y = 0; y < before.height; ++y) {
      for (int x = 0; x < before.width; ++x) {
        const std::size_t i = (static_cast<std::size_t>(y) * static_cast<std::size_t>(before.width) + static_cast<std::size_t>(x)) * 4;
        const bool diff = before.pixels[i] != after.pixels[i] || before.pixels[i + 1] != after.pixels[i + 1] || before.pixels[i + 2] != after.pixels[i + 2];
        if (diff) {
          (x < 80 && y < 80) ? ++changed_inside : ++changed_outside;
        }
      }
    }
    CHECK(changed_inside > 0);
    CHECK(changed_outside == 0);
  }

  TEST_CASE("location loading: stylesheet/tokens from a mounted dir or a file path; missing is NOT_FOUND; clear reloads") {
    const Reg r;
    namespace fs = std::filesystem;
    const fs::path dir = fs::temp_directory_path() / "dg_loc_test";
    fs::create_directories(dir / "style");
    const auto write = [](const fs::path& p, const char* text) { std::ofstream(p, std::ios::binary) << text; };
    write(dir / "style" / "user.css", ".mark { background-color: #112233; }");
    write(dir / "tokens.json", R"({"schema_version":1,"name":"t","base":{},"variants":{"light":{"color.primary":"#112233FF"},"dark":{"color.primary":"#112233FF"}}})");
    CHECK(dg_res_exists(r.app, "style/nope.css") == 0);
    CHECK(dg_app_load_stylesheet_file(r.app, "style/nope.css", DG_STYLE_LAYER_APP) == DG_ERR_NOT_FOUND);
    CHECK(dg_app_set_tokens_file(r.app, (dir / "missing.json").string().c_str()) == DG_ERR_NOT_FOUND);
    // a file-system path
    CHECK(dg_res_exists(r.app, (dir / "style" / "user.css").string().c_str()) == 1);
    CHECK(dg_app_load_stylesheet_file(r.app, (dir / "style" / "user.css").string().c_str(), DG_STYLE_LAYER_APP) >= 0);
    // a pack-relative path through a mounted dir
    const int mount = dg_res_mount_dir(dir.string().c_str(), 10);
    REQUIRE(mount > 0);
    CHECK(dg_res_exists(r.app, "style/user.css") == 1);
    CHECK(dg_app_load_stylesheet_file(r.app, "style/user.css", DG_STYLE_LAYER_APP) >= 0);
    dg_node_t* box = dg_create(r.root, DG_COMPONENT_BOX, nullptr, nullptr, 0);
    REQUIRE(box != nullptr);
    REQUIRE(dg_node_set_class(box, "mark") == DG_ERR_OK);
    dg_node_t* btn = dg_create(r.root, DG_COMPONENT_BUTTON, nullptr, nullptr, 0);
    REQUIRE(btn != nullptr);
    const auto bg = [&](dg_node_t* n) {
      dg_value v{};
      v.size = sizeof(v);
      REQUIRE(dg_node_get_prop(n, DG_PROP_BACKGROUND_COLOR, &v) == DG_ERR_OK);
      return v.bits;
    };
    const auto pump = [&]() {
      for (int i = 0; i < 3; ++i) {
        REQUIRE(dg_wait_events(r.app, 2) >= 0);
        dg_event events[32];
        (void)dg_poll_events(r.app, events, 32);
      }
    };
    pump();
    const std::uint32_t themed = bg(btn);
    CHECK(bg(box) == 0xFF112233U);
    CHECK(dg_app_set_tokens_file(r.app, "tokens.json") == DG_ERR_OK);
    pump();
    CHECK(bg(btn) == 0xFF112233U);
    CHECK(dg_app_clear_tokens(r.app) == DG_ERR_OK);
    pump();
    CHECK(bg(btn) == themed);
    CHECK(dg_app_clear_stylesheets(r.app, DG_STYLE_LAYER_APP) == DG_ERR_OK);
    pump();
    CHECK(bg(box) != 0xFF112233U);
    CHECK(dg_app_clear_stylesheets(r.app, 99) == DG_ERR_INVALID_ARGUMENT);
    CHECK(dg_res_unmount(mount) == DG_ERR_OK);
    fs::remove_all(dir);
  }

  TEST_CASE("icon-color tints an image/icon node from a stylesheet; a theme pair applies, is replaced, and partial tokens are accepted") {
    const Reg r;
    namespace fs = std::filesystem;
    const auto pump = [&]() {
      for (int i = 0; i < 4; ++i) {
        REQUIRE(dg_wait_events(r.app, 2) >= 0);
        dg_event events[32];
        (void)dg_poll_events(r.app, events, 32);
      }
    };
    REQUIRE(dg_app_load_stylesheet(r.app, ".red { icon-color: #ff0000; } .blue { icon-color: #0000ff; }", DG_STYLE_LAYER_APP) >= 0);
    dg_node_t* image = dg_create(r.root, DG_COMPONENT_IMAGE, nullptr, nullptr, 0);
    REQUIRE(image != nullptr);
    const char* svg = "<svg xmlns='http://www.w3.org/2000/svg' width='16' height='16'><rect width='16' height='16' fill='black'/></svg>";
    REQUIRE(dg_node_set_image_data(image, svg, static_cast<std::uint32_t>(std::strlen(svg)), 0) == DG_ERR_OK);
    const auto centre = [&]() {
      pump();
      const char* png = dg_debug_capture_png(r.window);
      REQUIRE(png != nullptr);
      const std::vector<std::uint8_t> bytes(png, png + dg_debug_capture_png_len());
      const auto img = dg::testing::decode_png(bytes);
      REQUIRE(img.has_value());
      const std::uint8_t* p = &img->pixels[(static_cast<std::size_t>(8) * static_cast<std::size_t>(img->width) + 8) * 4];
      return std::array<int, 3>{p[0], p[1], p[2]};
    };
    REQUIRE(dg_node_set_class(image, "red") == DG_ERR_OK);
    const auto red = centre();
    REQUIRE(dg_node_set_class(image, "blue") == DG_ERR_OK);
    const auto blue = centre();
    CHECK(red[0] > red[2]);
    CHECK(blue[2] > blue[0]);

    // theme pair: tokens (one variant only) + user.css in the THEME layer, replaced by the next pair
    const fs::path dir = fs::temp_directory_path() / "dg_pair_test";
    fs::create_directories(dir / "a");
    fs::create_directories(dir / "b");
    std::ofstream(dir / "a" / "theme.json") << R"({"schema_version":1,"variants":{"light":{"color.primary":"#112233FF"},"dark":{"color.primary":"#112233FF"}}})";
    std::ofstream(dir / "a" / "user.css") << ".pairmark { background-color: var(--color-primary); }";
    std::ofstream(dir / "b" / "user.css") << ".pairmark { background-color: #445566; }";
    const char* none = R"({"schema_version":1})";
    const char* one = R"({"schema_version":1,"variants":{"dark":{"color.primary":"#010203FF"}}})";
    CHECK(dg_app_set_tokens(r.app, none, static_cast<std::uint32_t>(std::strlen(none))) == DG_ERR_OK);
    CHECK(dg_app_set_tokens(r.app, one, static_cast<std::uint32_t>(std::strlen(one))) == DG_ERR_OK);
    dg_node_t* box = dg_create(r.root, DG_COMPONENT_BOX, nullptr, nullptr, 0);
    REQUIRE(box != nullptr);
    REQUIRE(dg_node_set_class(box, "pairmark") == DG_ERR_OK);
    const auto bg = [&]() {
      pump();
      dg_value v{};
      v.size = sizeof(v);
      REQUIRE(dg_node_get_prop(box, DG_PROP_BACKGROUND_COLOR, &v) == DG_ERR_OK);
      return v.bits;
    };
    CHECK(dg_app_apply_theme_pair(r.app, (dir / "a").string().c_str()) == DG_ERR_OK);
    CHECK(bg() == 0xFF112233U);
    CHECK(dg_app_apply_theme_pair(r.app, (dir / "b").string().c_str()) == DG_ERR_OK);  // replaces: tokens dropped, css swapped
    CHECK(bg() == 0xFF445566U);
    CHECK(dg_app_apply_theme_pair(r.app, (dir / "nothing").string().c_str()) == DG_ERR_NOT_FOUND);
    CHECK(bg() == 0xFF445566U);
    fs::remove_all(dir);
  }

  TEST_CASE("ancestor-state selectors: .btn:hover .icon and .btn:checked .icon restyle the part, and restore") {
    const Reg r;
    const auto pump = [&]() {
      for (int i = 0; i < 4; ++i) {
        REQUIRE(dg_wait_events(r.app, 2) >= 0);
        dg_event events[32];
        (void)dg_poll_events(r.app, events, 32);
      }
    };
    REQUIRE(dg_app_load_stylesheet(r.app, ".dg-button:hover .icon { icon-color: #ff0000; } .dg-button:checked .icon { icon-color: #00ff00; }", DG_STYLE_LAYER_APP) >= 0);
    dg_node_t* btn = dg_create(r.root, DG_COMPONENT_BUTTON, nullptr, nullptr, 0);
    REQUIRE(btn != nullptr);
    const int icon = dg_app_load_icon(r.app, "add", "regular", 0);
    REQUIRE(icon > 0);
    dg_node_t* part = dg_component_part(btn, "icon");
    REQUIRE(part != nullptr);
    REQUIRE(dg_node_set_image_id(part, icon) == DG_ERR_OK);
    pump();
    const auto tint = [&]() {
      pump();
      dg_value v{};
      v.size = sizeof(v);
      REQUIRE(dg_node_get_prop(part, DG_PROP_IMAGE_TINT, &v) == DG_ERR_OK);
      return v.bits;
    };
    const std::uint32_t base = tint();
    CHECK(base != 0xFFFF0000U);
    std::int32_t x = 0, y = 0, w = 0, h = 0;
    REQUIRE(dg_node_get_rect(btn, &x, &y, &w, &h) == DG_ERR_OK);
    REQUIRE(dg_debug_warp_pointer(r.window, x + w / 2, y + h / 2) == DG_ERR_OK);
    CHECK(tint() == 0xFFFF0000U);
    REQUIRE(dg_debug_warp_pointer(r.window, 195, 155) == DG_ERR_OK);
    CHECK(tint() == base);
    dg_value tog{};
    tog.size = sizeof(tog);
    tog.type = DG_VALUE_BOOL;
    tog.bits = 1;
    REQUIRE(dg_node_set_behaviors(btn, DG_BEHAVIOR_TOGGLE) == DG_ERR_OK);
    REQUIRE(dg_node_set_class(btn, "dg-button toggle") == DG_ERR_OK);
    REQUIRE(dg_node_set_prop(btn, DG_PROP_CHECKED, &tog) == DG_ERR_OK);
    CHECK(tint() == 0xFF00FF00U);
    tog.bits = 0;
    REQUIRE(dg_node_set_prop(btn, DG_PROP_CHECKED, &tog) == DG_ERR_OK);
    CHECK(tint() == base);
  }

  TEST_CASE("table frame: border-width / border on the table node removes or recolours the outer frame") {
    const auto edge = [](const char* css) {
      const Reg r;
      dg_value dv{};
      dv.size = sizeof(dv);
      dv.type = DG_VALUE_ENUM;
      dv.bits = DG_DIRECTION_COLUMN;
      REQUIRE(dg_node_set_prop(r.root, DG_PROP_DIRECTION, &dv) == DG_ERR_OK);
      REQUIRE(dg_app_load_stylesheet(r.app, css, DG_STYLE_LAYER_APP) >= 0);
      dg_node_t* t = dg_create(r.root, DG_COMPONENT_TABLE, nullptr, nullptr, 0);
      REQUIRE(t != nullptr);
      dg_value v{};
      v.size = sizeof(v);
      v.type = DG_VALUE_LENGTH;
      v.bits = DG_LENGTH_UNIT_PX;
      v.number = 120;
      REQUIRE(dg_node_set_prop(t, DG_PROP_WIDTH, &v) == DG_ERR_OK);
      v.number = 80;
      REQUIRE(dg_node_set_prop(t, DG_PROP_HEIGHT, &v) == DG_ERR_OK);
      REQUIRE(dg_node_set_class(t, "t") == DG_ERR_OK);
      REQUIRE(dg_set_columns(t, "row_height=30 header_height=30\nA\t60\nB\t60") == DG_ERR_OK);
      for (int i = 0; i < 6; ++i) {
        REQUIRE(dg_wait_events(r.app, 2) >= 0);
        dg_event ev[8];
        (void)dg_poll_events(r.app, ev, 8);
      }
      const char* png = dg_debug_capture_png(r.window);
      REQUIRE(png != nullptr);
      const std::vector<std::uint8_t> bytes(png, png + dg_debug_capture_png_len());
      const auto img = dg::testing::decode_png(bytes);
      REQUIRE(img.has_value());
      const auto px = [&](int x) {
        const std::uint8_t* p = &img->pixels[(static_cast<std::size_t>(50) * static_cast<std::size_t>(img->width) + static_cast<std::size_t>(x)) * 4];
        return std::array<int, 3>{p[0], p[1], p[2]};
      };
      return std::pair{px(0), px(3)};  // the outer edge and the inside
    };
    const auto framed = edge("");
    CHECK(framed.first != framed.second);
    const auto none = edge(".t { border-width: 0; }");
    CHECK(none.first == none.second);
    const auto red = edge(".t { border-color: #ff0000; }");
    CHECK(red.first[0] > red.first[2] + 100);
  }

  TEST_CASE("slider and progress thickness follow the stylesheet on their parts, falling back to the tokens") {
    // vertical extent (px) of what differs from the page background at x = 60
    const auto thickness = [](const char* css, std::int32_t kind, bool slider) {
      const Reg r;
      dg_value v{};
      v.size = sizeof(v);
      v.type = DG_VALUE_COLOR;
      v.bits = 0xFF202020U;
      REQUIRE(dg_node_set_prop(r.root, DG_PROP_BACKGROUND_COLOR, &v) == DG_ERR_OK);
      v.type = DG_VALUE_ENUM;
      v.bits = DG_DIRECTION_COLUMN;
      REQUIRE(dg_node_set_prop(r.root, DG_PROP_DIRECTION, &v) == DG_ERR_OK);
      REQUIRE(dg_app_load_stylesheet(r.app, css, DG_STYLE_LAYER_APP) >= 0);
      dg_node_t* n = dg_create(r.root, kind, nullptr, nullptr, 0);
      REQUIRE(n != nullptr);
      v.type = DG_VALUE_LENGTH;
      v.bits = DG_LENGTH_UNIT_PX;
      v.number = 120;
      REQUIRE(dg_node_set_prop(n, DG_PROP_WIDTH, &v) == DG_ERR_OK);
      v.number = 24;
      REQUIRE(dg_node_set_prop(n, DG_PROP_HEIGHT, &v) == DG_ERR_OK);
      (void)slider;
      for (int i = 0; i < 6; ++i) {
        REQUIRE(dg_wait_events(r.app, 2) >= 0);
        dg_event ev[8];
        (void)dg_poll_events(r.app, ev, 8);
      }
      const char* png = dg_debug_capture_png(r.window);
      REQUIRE(png != nullptr);
      const std::vector<std::uint8_t> bytes(png, png + dg_debug_capture_png_len());
      const auto img = dg::testing::decode_png(bytes);
      REQUIRE(img.has_value());
      int count = 0;
      for (int y = 0; y < 60; ++y) {
        const std::uint8_t* p = &img->pixels[(static_cast<std::size_t>(y) * static_cast<std::size_t>(img->width) + 100) * 4];
        if (p[0] != 0x20 || p[1] != 0x20 || p[2] != 0x20) ++count;
      }
      return count;
    };
    const int slider_default = thickness("", DG_COMPONENT_SLIDER, true);
    const int slider_css = thickness(".dg-slider .track { height: 12px; }", DG_COMPONENT_SLIDER, true);
    CHECK(slider_default > 0);
    CHECK(slider_css > slider_default + 4);
    const int bar_default = thickness("", DG_COMPONENT_PROGRESS, false);
    const int bar_css = thickness("Progress .track { height: 14px; }", DG_COMPONENT_PROGRESS, false);
    CHECK(bar_default > 0);
    CHECK(bar_css < bar_default - 4);  // the track is thinner than the node it defaults to fill
  }

  TEST_CASE("stack: children overlap in the content box, fill by default, later on top; auto size = largest child") {
    const Reg r;
    const auto set = [](dg_node_t* n, std::uint16_t prop, std::uint32_t type, float num, std::uint32_t bits) {
      dg_value v{};
      v.size = sizeof(v);
      v.type = type;
      v.number = num;
      v.bits = bits;
      REQUIRE(dg_node_set_prop(n, prop, &v) == DG_ERR_OK);
    };
    set(r.root, DG_PROP_DIRECTION, DG_VALUE_ENUM, 0, DG_DIRECTION_COLUMN);
    dg_node_t* stack = dg_create(r.root, DG_COMPONENT_STACK, nullptr, nullptr, 0);
    REQUIRE(stack != nullptr);
    set(stack, DG_PROP_WIDTH, DG_VALUE_LENGTH, 100, DG_LENGTH_UNIT_PX);
    set(stack, DG_PROP_HEIGHT, DG_VALUE_LENGTH, 60, DG_LENGTH_UNIT_PX);
    dg_node_t* back = dg_create(stack, DG_COMPONENT_BOX, nullptr, nullptr, 0);   // no size: fills
    dg_node_t* pct = dg_create(stack, DG_COMPONENT_BOX, nullptr, nullptr, 0);    // 100% x 50%
    dg_node_t* front = dg_create(stack, DG_COMPONENT_BOX, nullptr, nullptr, 0);  // explicit, centred
    REQUIRE(back != nullptr);
    REQUIRE(pct != nullptr);
    REQUIRE(front != nullptr);
    set(back, DG_PROP_BACKGROUND_COLOR, DG_VALUE_COLOR, 0, 0xFFFF0000U);
    set(pct, DG_PROP_WIDTH, DG_VALUE_LENGTH, 100, DG_LENGTH_UNIT_PERCENT);
    set(pct, DG_PROP_HEIGHT, DG_VALUE_LENGTH, 50, DG_LENGTH_UNIT_PERCENT);
    set(front, DG_PROP_WIDTH, DG_VALUE_LENGTH, 20, DG_LENGTH_UNIT_PX);
    set(front, DG_PROP_HEIGHT, DG_VALUE_LENGTH, 20, DG_LENGTH_UNIT_PX);
    set(front, DG_PROP_BACKGROUND_COLOR, DG_VALUE_COLOR, 0, 0xFF00FF00U);
    set(stack, DG_PROP_JUSTIFY, DG_VALUE_ENUM, 0, DG_JUSTIFY_CENTER);
    set(stack, DG_PROP_ALIGN, DG_VALUE_ENUM, 0, DG_ALIGN_CENTER);
    // an auto-sized stack: as large as its largest child
    dg_node_t* autos = dg_create(r.root, DG_COMPONENT_STACK, nullptr, nullptr, 0);
    REQUIRE(autos != nullptr);
    dg_node_t* a = dg_create(autos, DG_COMPONENT_BOX, nullptr, nullptr, 0);
    dg_node_t* b = dg_create(autos, DG_COMPONENT_BOX, nullptr, nullptr, 0);
    set(a, DG_PROP_WIDTH, DG_VALUE_LENGTH, 60, DG_LENGTH_UNIT_PX);
    set(a, DG_PROP_HEIGHT, DG_VALUE_LENGTH, 40, DG_LENGTH_UNIT_PX);
    set(b, DG_PROP_WIDTH, DG_VALUE_LENGTH, 80, DG_LENGTH_UNIT_PX);
    set(b, DG_PROP_HEIGHT, DG_VALUE_LENGTH, 20, DG_LENGTH_UNIT_PX);
    for (int i = 0; i < 6; ++i) {
      REQUIRE(dg_wait_events(r.app, 2) >= 0);
      dg_event ev[8];
      (void)dg_poll_events(r.app, ev, 8);
    }
    const auto rect = [](dg_node_t* n) {
      std::int32_t x = 0, y = 0, w = 0, h = 0;
      REQUIRE(dg_node_get_rect(n, &x, &y, &w, &h) == DG_ERR_OK);
      return std::array<int, 4>{x, y, w, h};
    };
    const auto rs = rect(stack);
    const auto rb = rect(back);
    const auto rp = rect(pct);
    const auto rf = rect(front);
    CHECK(rb == rs);                                   // overlaps exactly the content box
    CHECK(rp[2] == rs[2]);                             // 100% resolves against it
    CHECK(rp[3] == rs[3] / 2);                         // 50%
    CHECK(rf[2] == 20);                                // explicit size kept
    CHECK(rf[0] > rs[0]);                              // centred, not at the start
    CHECK(rf[0] + rf[2] < rs[0] + rs[2]);
    const auto ra = rect(autos);
    CHECK(ra[2] == 80);
    CHECK(ra[3] == 40);
    // the later child is painted on top of the earlier ones
    const char* png = dg_debug_capture_png(r.window);
    REQUIRE(png != nullptr);
    const std::vector<std::uint8_t> bytes(png, png + dg_debug_capture_png_len());
    const auto img = dg::testing::decode_png(bytes);
    REQUIRE(img.has_value());
    const auto px = [&](int x, int y) {
      const std::uint8_t* p = &img->pixels[(static_cast<std::size_t>(y) * static_cast<std::size_t>(img->width) + static_cast<std::size_t>(x)) * 4];
      return std::array<int, 3>{p[0], p[1], p[2]};
    };
    const auto on_top = px(rf[0] + 10, rf[1] + 10);
    CHECK(on_top[1] > on_top[0]);                      // green front over the red back
    const auto behind = px(rs[0] + 2, rs[1] + 2);
    CHECK(behind[0] > behind[1]);                      // red where only the back child is
  }


  TEST_CASE("editor props and themed window: mask_char / tab_inserts / token colour / first-frame fill") {
    const Reg r;
    REQUIRE(dg_app_add_font(r.app, DG_TEST_FONT_DIR, "DgTest Latin") == DG_ERR_OK);  // editors need a font
    const auto pump = [&]() {
      for (int i = 0; i < 4; ++i) {
        REQUIRE(dg_wait_events(r.app, 2) >= 0);
        dg_event ev[8];
        (void)dg_poll_events(r.app, ev, 8);
      }
    };
    dg_value one{};
    one.size = sizeof(one);
    one.type = DG_VALUE_FLOAT;
    one.number = 1;
    dg_node_t* field = dg_create(r.root, DG_COMPONENT_TEXT_FIELD, nullptr, nullptr, 0);
    dg_node_t* area = dg_create(r.root, DG_COMPONENT_TEXT_AREA, nullptr, nullptr, 0);
    REQUIRE(field != nullptr);
    REQUIRE(area != nullptr);
    REQUIRE(dg_node_set_text(field, DG_PROP_TEXT, "secret", 6) == DG_ERR_OK);
    pump();
    one.number = 8226;
    CHECK(dg_node_set_prop(field, DG_PROP_MASK_CHAR, &one) == DG_ERR_OK);
    char buf[16] = {};
    std::uint32_t len = 0;
    REQUIRE(dg_node_get_text(field, buf, sizeof(buf), &len) == DG_ERR_OK);
    CHECK(std::string(buf, len) == "secret");  // the value stays readable; only the display is masked
    one.number = 1;
    REQUIRE(dg_node_set_prop(area, DG_PROP_TAB_INSERTS, &one) == DG_ERR_OK);
    REQUIRE(dg_node_focus(area) == DG_ERR_OK);
    pump();
    REQUIRE(dg_debug_post_text_field_key(r.window, 1, "Tab", 0) == DG_ERR_OK);
    REQUIRE(dg_debug_post_text_field_key(r.window, 0, "Tab", 0) == DG_ERR_OK);
    pump();
    REQUIRE(dg_node_get_text(area, buf, sizeof(buf), &len) == DG_ERR_OK);
    CHECK(std::string(buf, len) == "\t");
    std::uint32_t surface = 0;
    REQUIRE(dg_app_get_token_color(r.app, DG_TOKEN_COLOR_SURFACE, &surface) == DG_ERR_OK);
    CHECK(surface != 0);
    CHECK(dg_app_get_token_color(r.app, 0xFFFF, &surface) == DG_ERR_NOT_FOUND);
  }

  TEST_CASE("focus-within, row_reverse and fractional grow") {
    const Reg r;
    const auto set = [](dg_node_t* n, std::uint16_t prop, std::uint32_t type, float num, std::uint32_t bits) {
      dg_value v{};
      v.size = sizeof(v);
      v.type = type;
      v.number = num;
      v.bits = bits;
      REQUIRE(dg_node_set_prop(n, prop, &v) == DG_ERR_OK);
    };
    const auto pump = [&]() {
      for (int i = 0; i < 4; ++i) {
        REQUIRE(dg_wait_events(r.app, 2) >= 0);
        dg_event ev[8];
        (void)dg_poll_events(r.app, ev, 8);
      }
    };
    REQUIRE(dg_app_load_stylesheet(r.app, ".p:focus-within { background-color: #445566; } .p:focus-within .c { background-color: #112233; }", DG_STYLE_LAYER_APP) >= 0);
    dg_node_t* p = dg_create(r.root, DG_COMPONENT_BOX, nullptr, nullptr, 0);
    REQUIRE(p != nullptr);
    REQUIRE(dg_node_set_class(p, "p") == DG_ERR_OK);
    dg_node_t* field = dg_create(p, DG_COMPONENT_TEXT_FIELD, nullptr, nullptr, 0);
    dg_node_t* c = dg_create(p, DG_COMPONENT_BOX, nullptr, nullptr, 0);
    REQUIRE(field != nullptr);
    REQUIRE(c != nullptr);
    REQUIRE(dg_node_set_class(c, "c") == DG_ERR_OK);
    const auto bg = [&](dg_node_t* n) {
      pump();
      dg_value v{};
      v.size = sizeof(v);
      REQUIRE(dg_node_get_prop(n, DG_PROP_BACKGROUND_COLOR, &v) == DG_ERR_OK);
      return v.bits;
    };
    const std::uint32_t before = bg(c);
    CHECK(before != 0xFF112233U);
    REQUIRE(dg_node_focus(field) == DG_ERR_OK);
    CHECK(bg(p) == 0xFF445566U);   // subject form: a descendant has focus
    CHECK(bg(c) == 0xFF112233U);   // ancestor form
    REQUIRE(dg_window_clear_focus(r.window) == DG_ERR_OK);
    CHECK(bg(c) != 0xFF112233U);  // restored when the focus leaves

    dg_node_t* row = dg_create(r.root, DG_COMPONENT_BOX, nullptr, nullptr, 0);
    REQUIRE(row != nullptr);
    set(row, DG_PROP_DIRECTION, DG_VALUE_ENUM, 0, DG_DIRECTION_ROW_REVERSE);
    set(row, DG_PROP_WIDTH, DG_VALUE_LENGTH, 100, DG_LENGTH_UNIT_PX);
    set(row, DG_PROP_HEIGHT, DG_VALUE_LENGTH, 20, DG_LENGTH_UNIT_PX);
    dg_node_t* a = dg_create(row, DG_COMPONENT_BOX, nullptr, nullptr, 0);
    dg_node_t* b = dg_create(row, DG_COMPONENT_BOX, nullptr, nullptr, 0);
    set(a, DG_PROP_GROW, DG_VALUE_FLOAT, 1.0F, 0);
    set(b, DG_PROP_GROW, DG_VALUE_FLOAT, 1.5F, 0);
    pump();
    std::int32_t ax = 0, ay = 0, aw = 0, ah = 0, bx = 0, by = 0, bw = 0, bh = 0;
    REQUIRE(dg_node_get_rect(a, &ax, &ay, &aw, &ah) == DG_ERR_OK);
    REQUIRE(dg_node_get_rect(b, &bx, &by, &bw, &bh) == DG_ERR_OK);
    CHECK(bw > aw);        // 1.5 : 1
    CHECK(ax > bx);        // reversed order: the first child is on the right
  }

  TEST_CASE("stack: a 100% child of an auto-sized stack fills the offered room instead of collapsing to the narrow content") {
    const Reg r;
    const auto set = [](dg_node_t* n, std::uint16_t prop, std::uint32_t type, float num, std::uint32_t bits) {
      dg_value v{};
      v.size = sizeof(v);
      v.type = type;
      v.number = num;
      v.bits = bits;
      REQUIRE(dg_node_set_prop(n, prop, &v) == DG_ERR_OK);
    };
    set(r.root, DG_PROP_DIRECTION, DG_VALUE_ENUM, 0, DG_DIRECTION_COLUMN);
    dg_node_t* stack = dg_create(r.root, DG_COMPONENT_STACK, nullptr, nullptr, 0);  // no size: auto
    dg_node_t* back = dg_create(stack, DG_COMPONENT_BOX, nullptr, nullptr, 0);
    dg_node_t* content = dg_create(stack, DG_COMPONENT_BOX, nullptr, nullptr, 0);   // narrow, fixed
    REQUIRE(stack != nullptr);
    REQUIRE(back != nullptr);
    REQUIRE(content != nullptr);
    set(back, DG_PROP_WIDTH, DG_VALUE_LENGTH, 100, DG_LENGTH_UNIT_PERCENT);
    set(back, DG_PROP_HEIGHT, DG_VALUE_LENGTH, 100, DG_LENGTH_UNIT_PERCENT);
    set(content, DG_PROP_WIDTH, DG_VALUE_LENGTH, 60, DG_LENGTH_UNIT_PX);
    set(content, DG_PROP_HEIGHT, DG_VALUE_LENGTH, 40, DG_LENGTH_UNIT_PX);
    for (int i = 0; i < 6; ++i) {
      REQUIRE(dg_wait_events(r.app, 2) >= 0);
      dg_event ev[8];
      (void)dg_poll_events(r.app, ev, 8);
    }
    std::int32_t x = 0, y = 0, w = 0, h = 0, bw = 0, bh = 0;
    REQUIRE(dg_node_get_rect(stack, &x, &y, &w, &h) == DG_ERR_OK);
    REQUIRE(dg_node_get_rect(back, &x, &y, &bw, &bh) == DG_ERR_OK);
    CHECK(w > 60);          // not the content's 60 px
    CHECK(h > 40);
    CHECK(bw == w);         // the backdrop fills the stack
    CHECK(bh == h);
  }

  TEST_CASE("stack: a blurred image child fills the stack, also after being enlarged / shown later") {
    const Reg r;
    const std::uint8_t png2x2[] = {137,80,78,71,13,10,26,10,0,0,0,13,73,72,68,82,0,0,0,2,0,0,0,2,8,6,0,0,0,114,182,13,36,0,0,0,17,73,68,65,84,120,156,99,248,207,192,240,31,132,65,8,12,1,69,204,7,249,202,39,25,207,0,0,0,0,73,69,78,68,174,66,96,130};
    const auto set = [](dg_node_t* n, std::uint16_t prop, std::uint32_t type, float num, std::uint32_t bits) {
      dg_value v{};
      v.size = sizeof(v);
      v.type = type;
      v.number = num;
      v.bits = bits;
      REQUIRE(dg_node_set_prop(n, prop, &v) == DG_ERR_OK);
    };
    const auto pump = [&]() {
      for (int i = 0; i < 6; ++i) {
        REQUIRE(dg_wait_events(r.app, 2) >= 0);
        dg_event ev[8];
        (void)dg_poll_events(r.app, ev, 8);
      }
    };
    set(r.root, DG_PROP_BACKGROUND_COLOR, DG_VALUE_COLOR, 0, 0xFF000000U);
    set(r.root, DG_PROP_DIRECTION, DG_VALUE_ENUM, 0, DG_DIRECTION_COLUMN);
    dg_node_t* stack = dg_create(r.root, DG_COMPONENT_STACK, nullptr, nullptr, 0);
    REQUIRE(stack != nullptr);
    set(stack, DG_PROP_WIDTH, DG_VALUE_LENGTH, 150, DG_LENGTH_UNIT_PX);
    set(stack, DG_PROP_HEIGHT, DG_VALUE_LENGTH, 100, DG_LENGTH_UNIT_PX);
    dg_node_t* image = dg_create(stack, DG_COMPONENT_IMAGE, nullptr, nullptr, 0);  // no size at all
    REQUIRE(image != nullptr);
    set(image, DG_PROP_IMAGE_BLUR, DG_VALUE_FLOAT, 6, 0);
    set(image, DG_PROP_IMAGE_FIT, DG_VALUE_ENUM, 0, DG_IMAGE_FIT_COVER);
    set(image, DG_PROP_VISIBLE, DG_VALUE_BOOL, 0, 0);
    REQUIRE(dg_node_set_image_data(image, png2x2, sizeof(png2x2), 0) >= 0);
    pump();
    const auto shot = [&]() {
      const char* png = dg_debug_capture_png(r.window);
      REQUIRE(png != nullptr);
      const std::vector<std::uint8_t> bytes(png, png + dg_debug_capture_png_len());
      const auto img = dg::testing::decode_png(bytes);
      REQUIRE(img.has_value());
      const std::uint8_t* p = &img->pixels[(static_cast<std::size_t>(90) * static_cast<std::size_t>(img->width) + 140) * 4];
      return std::array<int, 3>{p[0], p[1], p[2]};
    };
    const auto bare = shot();  // the stack's own fill at the far corner, image still hidden
    set(image, DG_PROP_VISIBLE, DG_VALUE_BOOL, 0, 1);
    pump();
    std::int32_t x = 0, y = 0, w = 0, h = 0;
    REQUIRE(dg_node_get_rect(image, &x, &y, &w, &h) == DG_ERR_OK);
    CHECK(w == 150);   // an unsized image child fills the stack (not its 64x64 default)
    CHECK(h == 100);
    CHECK(shot() != bare);  // painted far from the old 64x64 box
    // shrink it, then enlarge to 100%: the paint must follow the new bounds both ways
    set(image, DG_PROP_WIDTH, DG_VALUE_LENGTH, 20, DG_LENGTH_UNIT_PX);
    set(image, DG_PROP_HEIGHT, DG_VALUE_LENGTH, 20, DG_LENGTH_UNIT_PX);
    pump();
    CHECK(shot() == bare);  // the vacated area is repainted clean
    set(image, DG_PROP_WIDTH, DG_VALUE_LENGTH, 100, DG_LENGTH_UNIT_PERCENT);
    set(image, DG_PROP_HEIGHT, DG_VALUE_LENGTH, 100, DG_LENGTH_UNIT_PERCENT);
    pump();
    CHECK(shot() != bare);  // and the whole new bounds are painted again
  }

  TEST_CASE("stack: an ambient blurred backdrop shown late paints the whole stack; opaque siblings are what hide it") {
    const Reg r;
    const std::uint8_t png2x2[] = {137,80,78,71,13,10,26,10,0,0,0,13,73,72,68,82,0,0,0,2,0,0,0,2,8,6,0,0,0,114,182,13,36,0,0,0,17,73,68,65,84,120,156,99,248,207,192,240,31,132,65,8,12,1,69,204,7,249,202,39,25,207,0,0,0,0,73,69,78,68,174,66,96,130};
    const auto set = [](dg_node_t* n, std::uint16_t prop, std::uint32_t type, float num, std::uint32_t bits) {
      dg_value v{};
      v.size = sizeof(v);
      v.type = type;
      v.number = num;
      v.bits = bits;
      REQUIRE(dg_node_set_prop(n, prop, &v) == DG_ERR_OK);
    };
    const auto pump = [&]() {
      for (int i = 0; i < 6; ++i) {
        REQUIRE(dg_wait_events(r.app, 2) >= 0);
        dg_event ev[8];
        (void)dg_poll_events(r.app, ev, 8);
      }
    };
    set(r.root, DG_PROP_DIRECTION, DG_VALUE_ENUM, 0, DG_DIRECTION_COLUMN);
    dg_node_t* stack = dg_create(r.root, DG_COMPONENT_STACK, nullptr, nullptr, 0);
    set(stack, DG_PROP_WIDTH, DG_VALUE_LENGTH, 190, DG_LENGTH_UNIT_PX);
    set(stack, DG_PROP_HEIGHT, DG_VALUE_LENGTH, 120, DG_LENGTH_UNIT_PX);
    set(stack, DG_PROP_OVERFLOW, DG_VALUE_ENUM, 0, DG_OVERFLOW_CLIP);
    dg_node_t* back = dg_create(stack, DG_COMPONENT_IMAGE, nullptr, nullptr, 0);
    set(back, DG_PROP_WIDTH, DG_VALUE_LENGTH, 100, DG_LENGTH_UNIT_PERCENT);
    set(back, DG_PROP_HEIGHT, DG_VALUE_LENGTH, 100, DG_LENGTH_UNIT_PERCENT);
    set(back, DG_PROP_IMAGE_FIT, DG_VALUE_ENUM, 0, DG_IMAGE_FIT_COVER);
    set(back, DG_PROP_IMAGE_BLUR, DG_VALUE_FLOAT, 6, 0);
    set(back, DG_PROP_VISIBLE, DG_VALUE_BOOL, 0, 0);
    dg_node_t* row = dg_create(stack, DG_COMPONENT_BOX, nullptr, nullptr, 0);  // the content row
    set(row, DG_PROP_DIRECTION, DG_VALUE_ENUM, 0, DG_DIRECTION_ROW);
    dg_node_t* column = dg_create(row, DG_COMPONENT_BOX, nullptr, nullptr, 0);
    set(column, DG_PROP_WIDTH, DG_VALUE_LENGTH, 70, DG_LENGTH_UNIT_PX);
    const auto shot = [&](int x) {
      const char* png = dg_debug_capture_png(r.window);
      REQUIRE(png != nullptr);
      const std::vector<std::uint8_t> bytes(png, png + dg_debug_capture_png_len());
      const auto img = dg::testing::decode_png(bytes);
      REQUIRE(img.has_value());
      const std::uint8_t* p = &img->pixels[(static_cast<std::size_t>(60) * static_cast<std::size_t>(img->width) + static_cast<std::size_t>(x)) * 4];
      return std::array<int, 3>{p[0], p[1], p[2]};
    };
    pump();
    REQUIRE(dg_node_set_image_data(back, png2x2, sizeof(png2x2), 0) >= 0);
    pump();
    set(back, DG_PROP_VISIBLE, DG_VALUE_BOOL, 0, 1);
    pump();
    // boxes are transparent by default; an opaque row hides the backdrop until it is made transparent again
    set(row, DG_PROP_BACKGROUND_COLOR, DG_VALUE_COLOR, 0, 0xFFFFFFFFU);
    set(column, DG_PROP_BACKGROUND_COLOR, DG_VALUE_COLOR, 0, 0xFFFFFFFFU);
    pump();
    const auto hidden = shot(170);
    set(row, DG_PROP_BACKGROUND_COLOR, DG_VALUE_COLOR, 0, 0x00000000U);
    set(column, DG_PROP_BACKGROUND_COLOR, DG_VALUE_COLOR, 0, 0x00000000U);
    pump();
    const auto shown = shot(170);
    CHECK(hidden != shown);
    CHECK(shown == shot(30));   // the right part is painted like the left: the whole backdrop, not a column's worth
  }
  TEST_CASE("composed control wrappers (switch/checkbox/radio/slider/progress) are transparent over a coloured parent") {
    const Reg r;
    const auto set = [](dg_node_t* n, std::uint16_t prop, std::uint32_t type, float num, std::uint32_t bits) {
      dg_value v{};
      v.size = sizeof(v);
      v.type = type;
      v.number = num;
      v.bits = bits;
      REQUIRE(dg_node_set_prop(n, prop, &v) == DG_ERR_OK);
    };
    set(r.root, DG_PROP_DIRECTION, DG_VALUE_ENUM, 0, DG_DIRECTION_COLUMN);
    dg_node_t* parent = dg_create(r.root, DG_COMPONENT_BOX, nullptr, nullptr, 0);
    set(parent, DG_PROP_DIRECTION, DG_VALUE_ENUM, 0, DG_DIRECTION_COLUMN);
    set(parent, DG_PROP_WIDTH, DG_VALUE_LENGTH, 180, DG_LENGTH_UNIT_PX);
    set(parent, DG_PROP_BACKGROUND_COLOR, DG_VALUE_COLOR, 0, 0xFFFF0000U);
    for (const std::int32_t kind : {DG_COMPONENT_SWITCH, DG_COMPONENT_CHECKBOX, DG_COMPONENT_RADIO, DG_COMPONENT_SLIDER, DG_COMPONENT_PROGRESS}) {
      dg_node_t* w = dg_create(parent, kind, nullptr, nullptr, 0);
      set(w, DG_PROP_WIDTH, DG_VALUE_LENGTH, 170, DG_LENGTH_UNIT_PX);  // wider than track + label
    }
    for (int i = 0; i < 6; ++i) {
      REQUIRE(dg_wait_events(r.app, 2) >= 0);
      dg_event ev[8];
      (void)dg_poll_events(r.app, ev, 8);
    }
    const char* png = dg_debug_capture_png(r.window);
    REQUIRE(png != nullptr);
    const std::vector<std::uint8_t> bytes(png, png + dg_debug_capture_png_len());
    const auto img = dg::testing::decode_png(bytes);
    REQUIRE(img.has_value());
    // the right end of every wrapper row shows the parent's red, not an opaque surface fill
    int red_rows = 0;
    for (int y = 0; y < img->height; ++y) {
      const std::uint8_t* p = &img->pixels[(static_cast<std::size_t>(y) * static_cast<std::size_t>(img->width) + 170) * 4];
      if (p[0] > 200 && p[1] < 60 && p[2] < 60) ++red_rows;
    }
    CHECK(red_rows > 60);
  }
}

}  // namespace abi_style
