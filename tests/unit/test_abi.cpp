// Consolidated tests.

#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <cstring>
#include <string>
#include <doctest/doctest.h>
#include "drawgui/abi/drawgui.h"
#include "drawgui/render/prop_ids.generated.h"
#include "dg_test_env.h"
#include "golden_image.h"
#include <chrono>
#include <cstdlib>
#include <thread>
#include <vector>
#include "drawgui/theme/theme_loader.h"
#include "drawgui/theme/token_ids.generated.h"
#include "drawgui/ui/ui_context.h"

namespace part0 {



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

TEST_SUITE("abi component registry") {
  TEST_CASE("create by enum and by name, with init props") {
    const Reg r;
    dg_prop_kv kv{};
    kv.size = sizeof(kv);
    kv.prop_id = DG_PROP_WIDTH;
    kv.type = DG_VALUE_LENGTH;
    kv.number = 77.0F;
    dg_node_t* a = dg_create(r.root, DG_COMPONENT_SCROLL, nullptr, &kv, 1);
    CHECK(a != nullptr);
    dg_node_t* b = dg_create(r.root, DG_COMPONENT_BY_NAME, "text_field", nullptr, 0);
    CHECK(b != nullptr);
    // kind != 0 wins over a bogus name
    CHECK(dg_create(r.root, DG_COMPONENT_BOX, "nonsense", nullptr, 0) != nullptr);
    CHECK(dg_kind_by_name("lazy") == DG_COMPONENT_LAZY);
    CHECK(std::strcmp(dg_kind_name(DG_COMPONENT_TEXT_AREA), "text_area") == 0);
  }

  TEST_CASE("unknown name/kind and bad parent fail") {
    const Reg r;
    CHECK(dg_create(r.root, DG_COMPONENT_BY_NAME, "no-such", nullptr, 0) == nullptr);
    CHECK(dg_create(r.root, DG_COMPONENT_USER_BASE, nullptr, nullptr, 0) == nullptr);
    CHECK(dg_create(nullptr, DG_COMPONENT_BOX, nullptr, nullptr, 0) == nullptr);
    CHECK(dg_kind_by_name("no-such") == DG_ERR_NOT_FOUND);
    CHECK(dg_kind_name(999) == nullptr);
  }

  TEST_CASE("a selected table row shows the selected fill through its cells; a button inside keeps its look") {
    const Reg r;
    const auto num = [](dg_node_t* n, std::uint16_t prop, float v) {
      dg_value val{};
      val.size = sizeof(val);
      val.type = DG_VALUE_LENGTH;
      val.number = v;
      val.bits = DG_LENGTH_UNIT_PX;
      REQUIRE(dg_node_set_prop(n, prop, &val) == DG_ERR_OK);
    };
    REQUIRE(dg_app_load_stylesheet(r.app, ".plain { background-color: transparent; border-width: 0; }", DG_STYLE_LAYER_APP) >= 0);
    dg_node_t* table = dg_create(r.root, DG_COMPONENT_TABLE, nullptr, nullptr, 0);
    REQUIRE(table != nullptr);
    num(table, DG_PROP_WIDTH, 200);
    num(table, DG_PROP_HEIGHT, 160);
    REQUIRE(dg_set_columns(table, "row_height=40 header_height=30\nA\t60\nB\t60") == DG_ERR_OK);
    struct P {
      static std::uint64_t fn(dg_node_t*, std::int32_t op, std::int32_t index, dg_node_t* cell,
                              std::int32_t built, void*) {
        if (op == DG_PROVIDER_COUNT) return 3;
        if (op == DG_PROVIDER_KEY) return static_cast<std::uint64_t>(index) + 1;
        if (op == DG_PROVIDER_CELL && cell != nullptr && (built & 0xFFFF) == 1 && (built & 0x40000000) == 0) {
          dg_node_t* b = dg_create(cell, DG_COMPONENT_BUTTON, nullptr, nullptr, 0);
          if (b != nullptr) {
            (void)dg_node_set_class(b, "plain");
            dg_value v{};
            v.size = sizeof(v);
            v.type = DG_VALUE_LENGTH;
            v.bits = DG_LENGTH_UNIT_PX;
            v.number = 32;
            (void)dg_node_set_prop(b, DG_PROP_WIDTH, &v);
            v.number = 30;
            (void)dg_node_set_prop(b, DG_PROP_HEIGHT, &v);
          }
        }
        return 0;
      }
    };
    REQUIRE(dg_set_provider(table, &P::fn, nullptr) == DG_ERR_OK);
    dg_value sel{};
    sel.size = sizeof(sel);
    sel.type = DG_VALUE_FLOAT;
    sel.number = 1;
    REQUIRE(dg_node_set_prop(table, DG_PROP_SELECTED, &sel) == DG_ERR_OK);
    // Pump > 150 ms of frames so any transition has finished before the capture.
    for (int i = 0; i < 12; ++i) {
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
    const auto empty_selected = px(185, 90);  // row 1, right of the columns: the row's own fill
    const auto unselected = px(185, 130);     // row 2
    CHECK(empty_selected != unselected);
    CHECK(px(20, 90) == empty_selected);      // a plain cell box does not cover the row fill
    CHECK(px(72, 78) == empty_selected);      // the button (transparent look) is not turned solid
  }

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
        REQUIRE(dg_wait_events(r.app, 10) >= 0);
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
        REQUIRE(dg_wait_events(r.app, 10) >= 0);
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
        REQUIRE(dg_wait_events(r.app, 10) >= 0);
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
        REQUIRE(dg_wait_events(r.app, 10) >= 0);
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
        REQUIRE(dg_wait_events(r.app, 10) >= 0);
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
      REQUIRE(dg_wait_events(r.app, 10) >= 0);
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

  TEST_CASE("a background transition from transparent keeps the target hue (no dark grey midway)") {
    const Reg r;
    REQUIRE(dg_app_load_stylesheet(r.app, ".fade { background-color: transparent; transition: background 600ms linear; } .fade.on { background-color: #ff0000; }", DG_STYLE_LAYER_APP) >= 0);
    dg_node_t* backdrop = dg_create(r.root, DG_COMPONENT_BOX, nullptr, nullptr, 0);
    REQUIRE(backdrop != nullptr);
    const auto setp = [](dg_node_t* n, std::uint16_t prop, std::uint32_t type, float num, std::uint32_t bits) {
      dg_value v{};
      v.size = sizeof(v);
      v.type = type;
      v.number = num;
      v.bits = bits;
      REQUIRE(dg_node_set_prop(n, prop, &v) == DG_ERR_OK);
    };
    setp(backdrop, DG_PROP_WIDTH, DG_VALUE_LENGTH, 200, DG_LENGTH_UNIT_PX);
    setp(backdrop, DG_PROP_HEIGHT, DG_VALUE_LENGTH, 200, DG_LENGTH_UNIT_PX);
    setp(backdrop, DG_PROP_BACKGROUND_COLOR, DG_VALUE_COLOR, 0, 0xFFFFFFFFU);
    dg_node_t* box = dg_create(backdrop, DG_COMPONENT_BOX, nullptr, nullptr, 0);
    REQUIRE(box != nullptr);
    setp(box, DG_PROP_WIDTH, DG_VALUE_LENGTH, 100, DG_LENGTH_UNIT_PX);
    setp(box, DG_PROP_HEIGHT, DG_VALUE_LENGTH, 100, DG_LENGTH_UNIT_PX);
    REQUIRE(dg_node_set_class(box, "fade") == DG_ERR_OK);
    const auto pump = [&](int n) {
      for (int i = 0; i < n; ++i) {
        REQUIRE(dg_wait_events(r.app, 20) >= 0);
        dg_event events[32];
        (void)dg_poll_events(r.app, events, 32);
      }
    };
    const auto sample = [&]() {
      const char* png = dg_debug_capture_png(r.window);
      REQUIRE(png != nullptr);
      const std::vector<std::uint8_t> bytes(png, png + dg_debug_capture_png_len());
      const auto img = dg::testing::decode_png(bytes);
      REQUIRE(img.has_value());
      const auto px = [&](int x, int y) {
        const std::uint8_t* p = &img->pixels[(static_cast<std::size_t>(y) * static_cast<std::size_t>(img->width) + static_cast<std::size_t>(x)) * 4];
        return std::array<int, 3>{p[0], p[1], p[2]};
      };
      return std::array<std::array<int, 3>, 2>{px(50, 50), px(img->width - 5, img->height - 5)};
    };
    pump(4);
    const auto before = sample();
    REQUIRE(dg_node_set_class(box, "fade on") == DG_ERR_OK);
    for (int i = 0; i < 8; ++i) {
      pump(2);
      const auto now = sample();
      // red over the backdrop: the red channel never drops below the backdrop's (premultiplied blend)
      CHECK(now[0][0] >= before[0][0] - 3);
    }
    pump(40);
    const auto after = sample();
    CHECK(after[0][1] < before[0][1] - 50);  // reached the target fill
    CHECK(after[0][0] >= before[0][0] - 3);
  }

  TEST_CASE("dg_node_get_prop reads resolved colours; hiding then showing a subtree leaves no disabled look") {
    const Reg r;
    REQUIRE(dg_app_load_stylesheet(r.app, ".cellx { color: #112233; } .cellx2 { background-color: #445566; }", DG_STYLE_LAYER_APP) >= 0);
    const auto setv = [](dg_node_t* n, std::uint16_t prop, std::uint32_t type, float num, std::uint32_t bits) {
      dg_value v{};
      v.size = sizeof(v);
      v.type = type;
      v.number = num;
      v.bits = bits;
      REQUIRE(dg_node_set_prop(n, prop, &v) == DG_ERR_OK);
    };
    const auto colour = [](dg_node_t* n, std::uint16_t prop) {
      dg_value out{};
      out.size = sizeof(out);
      REQUIRE(dg_node_get_prop(n, prop, &out) == DG_ERR_OK);
      CHECK(out.type == DG_VALUE_COLOR);
      return out.bits;
    };
    dg_node_t* host = dg_create(r.root, DG_COMPONENT_BOX, nullptr, nullptr, 0);
    REQUIRE(host != nullptr);
    dg_node_t* cell = dg_create(host, DG_COMPONENT_BOX, nullptr, nullptr, 0);
    dg_node_t* label = dg_create(cell, DG_COMPONENT_TEXT, nullptr, nullptr, 0);
    REQUIRE(cell != nullptr);
    REQUIRE(label != nullptr);
    REQUIRE(dg_node_set_text(label, DG_PROP_TEXT, "hello", 5) == DG_ERR_OK);
    REQUIRE(dg_node_set_class(label, "cellx") == DG_ERR_OK);
    REQUIRE(dg_node_set_class(cell, "cellx2") == DG_ERR_OK);
    const auto pump = [&](int n) {
      for (int i = 0; i < n; ++i) {
        REQUIRE(dg_wait_events(r.app, 20) >= 0);
        dg_event events[32];
        (void)dg_poll_events(r.app, events, 32);
      }
    };
    pump(3);
    const std::uint32_t text0 = colour(label, DG_PROP_TEXT_COLOR);
    const std::uint32_t fill0 = colour(cell, DG_PROP_BACKGROUND_COLOR);
    CHECK((text0 & 0xFFFFFFU) == 0x112233U);
    CHECK((fill0 & 0xFFFFFFU) == 0x445566U);
    dg_value opacity{};
    opacity.size = sizeof(opacity);
    CHECK(dg_node_get_prop(cell, DG_PROP_OPACITY, &opacity) == DG_ERR_OK);
    CHECK(opacity.number > 0.99F);
    CHECK(dg_node_get_prop(cell, DG_PROP_WIDTH, &opacity) == DG_ERR_UNSUPPORTED);
    CHECK(dg_debug_anim_active(r.window) == 0);
    setv(host, DG_PROP_VISIBLE, DG_VALUE_BOOL, 0, 0);
    pump(2);
    CHECK(colour(label, DG_PROP_TEXT_COLOR) == text0);  // hidden is not "disabled"
    CHECK(colour(cell, DG_PROP_BACKGROUND_COLOR) == fill0);
    setv(host, DG_PROP_VISIBLE, DG_VALUE_BOOL, 0, 1);
    pump(2);
    CHECK(colour(label, DG_PROP_TEXT_COLOR) == text0);
    CHECK(colour(cell, DG_PROP_BACKGROUND_COLOR) == fill0);
    // a class change on a cell while its host is hidden resolves the new colour at once
    setv(host, DG_PROP_VISIBLE, DG_VALUE_BOOL, 0, 0);
    REQUIRE(dg_node_set_class(label, "") == DG_ERR_OK);
    pump(2);
    REQUIRE(dg_node_set_class(label, "cellx") == DG_ERR_OK);
    setv(host, DG_PROP_VISIBLE, DG_VALUE_BOOL, 0, 1);
    pump(3);
    CHECK(colour(label, DG_PROP_TEXT_COLOR) == text0);
  }

  TEST_CASE("a clipping node's border stays visible next to overflowing child fills") {
    const Reg r;
    const auto set = [](dg_node_t* n, std::uint16_t prop, std::uint32_t type, float num,
                        std::uint32_t bits) {
      dg_value v{};
      v.size = sizeof(v);
      v.type = type;
      v.number = num;
      v.bits = bits;
      REQUIRE(dg_node_set_prop(n, prop, &v) == DG_ERR_OK);
    };
    dg_node_t* frame = dg_create(r.root, DG_COMPONENT_BOX, nullptr, nullptr, 0);
    REQUIRE(frame != nullptr);
    set(frame, DG_PROP_WIDTH, DG_VALUE_LENGTH, 100, 0);
    set(frame, DG_PROP_HEIGHT, DG_VALUE_LENGTH, 100, 0);
    for (const std::uint16_t side : {DG_PROP_BORDER_WIDTH_L, DG_PROP_BORDER_WIDTH_T,
                                     DG_PROP_BORDER_WIDTH_R, DG_PROP_BORDER_WIDTH_B}) {
      set(frame, side, DG_VALUE_FLOAT, 4, 0);
    }
    set(frame, DG_PROP_BORDER_COLOR, DG_VALUE_COLOR, 0, 0xFFFF0000U);
    set(frame, DG_PROP_OVERFLOW, DG_VALUE_ENUM, 0, 1);
    dg_node_t* fill = dg_create(frame, DG_COMPONENT_BOX, nullptr, nullptr, 0);
    REQUIRE(fill != nullptr);
    set(fill, DG_PROP_WIDTH, DG_VALUE_LENGTH, 300, 0);
    set(fill, DG_PROP_HEIGHT, DG_VALUE_LENGTH, 300, 0);
    set(fill, DG_PROP_MIN_WIDTH, DG_VALUE_LENGTH, 300, 0);
    set(fill, DG_PROP_BACKGROUND_COLOR, DG_VALUE_COLOR, 0, 0xFF0000FFU);
    for (int i = 0; i < 3; ++i) {
      REQUIRE(dg_wait_events(r.app, 5) >= 0);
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
    const auto red = [](const std::array<int, 3>& c) { return c[0] > 200 && c[2] < 60; };
    const auto blue = [](const std::array<int, 3>& c) { return c[2] > 200 && c[0] < 60; };
    CHECK(blue(px(50, 50)));
    CHECK(red(px(1, 50)));
    CHECK(red(px(98, 50)));
    CHECK(red(px(50, 1)));
    CHECK(red(px(50, 98)));
  }

  TEST_CASE("introspection incl. inherited members") {
    dg_component_desc d{};
    REQUIRE(dg_component_info(DG_COMPONENT_SCROLL, &d) == DG_ERR_OK);
    CHECK(d.node_type == DG_NODE_TYPE_SCROLL_VIEW);
    CHECK(d.n_methods == 2);  // scroll_to + inherited focus
    CHECK(d.n_parts == 2);
    CHECK(dg_component_supports(DG_COMPONENT_SCROLL, DG_MEMBER_METHOD, DG_METHOD_SCROLL_TO) == 1);
    CHECK(dg_component_supports(DG_COMPONENT_SCROLL, DG_MEMBER_METHOD, DG_METHOD_FOCUS) == 1);
    CHECK(dg_component_supports(DG_COMPONENT_BOX, DG_MEMBER_METHOD, DG_METHOD_SCROLL_TO) == 0);
    CHECK(dg_component_supports(DG_COMPONENT_BOX, DG_MEMBER_METHOD, 9999) == 0);
    CHECK(dg_component_supports(DG_COMPONENT_BOX, DG_MEMBER_EVENT, DG_EVENT_CLICK) == 1);
    CHECK(dg_component_supports(12345, DG_MEMBER_EVENT, 1) == DG_ERR_NOT_FOUND);
    std::int32_t id = 0;
    char buf[16] = {};
    std::uint32_t len = 0;
    REQUIRE(dg_component_decl(DG_COMPONENT_SCROLL, DG_MEMBER_PART, 1, &id, buf, 16, &len) == DG_ERR_OK);
    CHECK(std::string(buf, len) == "thumb");
    CHECK(dg_component_decl(DG_COMPONENT_BOX, DG_MEMBER_METHOD, 5, &id, nullptr, 0, nullptr) ==
          DG_ERR_VALUE_OUT_OF_RANGE);
    CHECK(dg_method_by_name("scroll_to") == DG_METHOD_SCROLL_TO);
    CHECK(dg_event_by_name("text_changed") == DG_EVENT_TEXT_CHANGED);
    CHECK(std::strcmp(dg_event_name(DG_EVENT_CLICK), "click") == 0);
    dg_method_desc m{};
    REQUIRE(dg_method_info(DG_METHOD_SCROLL_TO, &m) == DG_ERR_OK);
    CHECK(m.max_args == 3);
    CHECK(m.arg0_type == DG_VALUE_FLOAT);
    CHECK(dg_method_info(9999, &m) == DG_ERR_UNSUPPORTED);
  }

  TEST_CASE("dg_call and dg_on honour declarations") {
    const Reg r;
    dg_node_t* box = dg_create(r.root, DG_COMPONENT_BOX, nullptr, nullptr, 0);
    dg_node_t* scroll = dg_create(r.root, DG_COMPONENT_SCROLL, nullptr, nullptr, 0);
    REQUIRE(box != nullptr);
    REQUIRE(scroll != nullptr);
    dg_value a[2]{};
    a[0].size = a[1].size = sizeof(dg_value);
    a[0].type = a[1].type = DG_VALUE_FLOAT;
    CHECK(dg_call(box, DG_METHOD_SCROLL_TO, a, 2, nullptr) == DG_ERR_UNSUPPORTED);
    CHECK(dg_call(box, 9999, nullptr, 0, nullptr) == DG_ERR_UNSUPPORTED);
    CHECK(dg_call(scroll, DG_METHOD_SCROLL_TO, a, 2, nullptr) == DG_ERR_OK);
    CHECK(dg_call(scroll, DG_METHOD_SCROLL_TO, nullptr, 0, nullptr) == DG_ERR_INVALID_ARGUMENT);
    CHECK(dg_call(scroll, DG_METHOD_OPEN, nullptr, 0, nullptr) == DG_ERR_UNSUPPORTED);
    CHECK(dg_on(box, DG_EVENT_CLICK) == DG_ERR_OK);
    CHECK(dg_on(box, DG_EVENT_TEXT_CHANGED) == DG_ERR_UNSUPPORTED);
    CHECK(dg_on(scroll, DG_EVENT_SCROLL) == DG_ERR_OK);
    CHECK(dg_on(scroll, 99999) == DG_ERR_UNSUPPORTED);
  }



  TEST_CASE("dg_register_component: register/create/prop/call/emit/unsupported") {
    struct St {
      int created = 0;
      float last = -1;
      int bumps = 0;
    };
    static St st;
    st = St{};
    const dg_prop_decl props[] = {{sizeof(dg_prop_decl), "stars", DG_VALUE_FLOAT}};
    const char* const events[] = {"rated"};
    const dg_method_decl methods[] = {{sizeof(dg_method_decl), "bump", 0, 1, DG_VALUE_FLOAT}};
    dg_component_def def{};
    def.size = sizeof(def);
    def.name = "c_rating";
    def.props = props;
    def.n_props = 1;
    def.events = events;
    def.n_events = 1;
    def.methods = methods;
    def.n_methods = 1;
    def.create = [](dg_node_t*, void* u) -> int32_t { ++static_cast<St*>(u)->created; return DG_ERR_OK; };
    def.set_prop = [](dg_node_t* n, int32_t, const dg_value* v, const char*, uint32_t, void* u) -> int32_t {
      static_cast<St*>(u)->last = v->number;
      return dg_component_emit(n, dg_event_by_name("rated"), static_cast<int32_t>(v->number), 0, v->number);
    };
    def.call = [](dg_node_t*, int32_t, const dg_value*, int32_t, dg_value* ret, void* u) -> int32_t {
      ret->type = DG_VALUE_FLOAT;
      ret->number = static_cast<float>(++static_cast<St*>(u)->bumps);
      return DG_ERR_OK;
    };
    def.user = &st;
    int32_t kind = 0;
    REQUIRE(dg_register_component(&def, &kind) == DG_ERR_OK);
    CHECK(kind >= DG_COMPONENT_USER_BASE);
    CHECK(dg_register_component(&def, nullptr) == DG_ERR_INVALID_ARGUMENT);
    CHECK(dg_kind_by_name("c_rating") == kind);

    const Reg r;
    dg_node_t* n = dg_create(r.root, kind, nullptr, nullptr, 0);
    REQUIRE(n != nullptr);
    CHECK(st.created == 1);
    const int32_t pid = dg_prop_by_name("stars");
    REQUIRE(pid >= DG_PROP_CUSTOM_BASE);
    REQUIRE(dg_on(n, dg_event_by_name("rated")) == DG_ERR_OK);
    dg_value v{};
    v.size = sizeof(v);
    v.type = DG_VALUE_FLOAT;
    v.number = 4.0F;
    CHECK(dg_node_set_prop(n, static_cast<uint16_t>(pid), &v) == DG_ERR_OK);
    CHECK(st.last == 4.0F);
    dg_value out{};
    out.size = sizeof(out);
    CHECK(dg_node_get_prop(n, pid, &out) == DG_ERR_OK);
    CHECK(out.number == 4.0F);
    dg_value ret{};
    ret.size = sizeof(ret);
    CHECK(dg_call(n, dg_method_by_name("bump"), nullptr, 0, &ret) == DG_ERR_OK);
    CHECK(ret.number == 1.0F);
    dg_event ev[8];
    for (auto& e : ev) e.size = sizeof(dg_event);
    const int32_t got = dg_poll_events(r.app, ev, 8);
    bool seen = false;
    for (int32_t i = 0; i < got; ++i) {
      if (ev[i].node == n && ev[i].kind == static_cast<uint32_t>(dg_event_by_name("rated"))) {
        seen = ev[i].index == 4;
      }
    }
    CHECK(seen);
    CHECK(dg_call(n, DG_METHOD_SCROLL_TO, nullptr, 0, nullptr) == DG_ERR_UNSUPPORTED);
  }

  TEST_CASE("focus ring: outer shadow stays outside a transparent button; pointer focus shows no ring") {
    const Reg r;
    REQUIRE(dg_app_load_stylesheet(r.app,
        ".ring { background-color: transparent; border-width: 0; }"
        ".ring:focus { box-shadow: 0 0 0 4px #ff0000; }"
        ".vis { background-color: transparent; border-width: 0; }"
        ".vis:focus-visible { box-shadow: 0 0 0 4px #ff0000; }",
        DG_STYLE_LAYER_APP) >= 0);
    dg_node_t* a = dg_create(r.root, DG_COMPONENT_BUTTON, nullptr, nullptr, 0);
    dg_node_t* b = dg_create(r.root, DG_COMPONENT_BUTTON, nullptr, nullptr, 0);
    REQUIRE(a != nullptr);
    REQUIRE(b != nullptr);
    REQUIRE(dg_node_set_class(a, "ring") == DG_ERR_OK);
    REQUIRE(dg_node_set_class(b, "vis") == DG_ERR_OK);
    for (dg_node_t* n : {a, b}) {
      dg_value v{};
      v.size = sizeof(v);
      v.type = DG_VALUE_LENGTH;
      v.bits = DG_LENGTH_UNIT_PX;
      v.number = 40;
      REQUIRE(dg_node_set_prop(n, DG_PROP_WIDTH, &v) == DG_ERR_OK);
      v.number = 30;
      REQUIRE(dg_node_set_prop(n, DG_PROP_HEIGHT, &v) == DG_ERR_OK);
      v.type = DG_VALUE_FLOAT;
      v.number = 20;
      REQUIRE(dg_node_set_prop(n, DG_PROP_MARGIN_L, &v) == DG_ERR_OK);
      REQUIRE(dg_node_set_prop(n, DG_PROP_MARGIN_T, &v) == DG_ERR_OK);
    }
    const auto pump = [&] {
      for (int i = 0; i < 12; ++i) {
        REQUIRE(dg_wait_events(r.app, 20) >= 0);
        dg_event events[32];
        (void)dg_poll_events(r.app, events, 32);
      }
    };
    const auto shot = [&] {
      const char* png = dg_debug_capture_png(r.window);
      REQUIRE(png != nullptr);
      const std::vector<std::uint8_t> bytes(png, png + dg_debug_capture_png_len());
      auto img = dg::testing::decode_png(bytes);
      REQUIRE(img.has_value());
      return *img;
    };
    const auto at = [](const auto& img, int x, int y) {
      const std::uint8_t* p = &img.pixels[(static_cast<std::size_t>(y) * static_cast<std::size_t>(img.width) + static_cast<std::size_t>(x)) * 4];
      return std::array<int, 3>{p[0], p[1], p[2]};
    };
    const auto red = [](const std::array<int, 3>& c) { return c[0] > 180 && c[1] < 80 && c[2] < 80; };
    pump();
    const auto base = shot();
    std::int32_t ax = 0, ay = 0, aw = 0, ah = 0, bx = 0, by = 0, bw = 0, bh = 0;
    REQUIRE(dg_node_get_rect(a, &ax, &ay, &aw, &ah) == DG_ERR_OK);
    REQUIRE(dg_node_get_rect(b, &bx, &by, &bw, &bh) == DG_ERR_OK);
    REQUIRE(aw > 0);
    REQUIRE(bw > 0);
    // (1) programmatic focus: ring pixels outside the box, interior == unfocused look.
    REQUIRE(dg_node_focus(a) == DG_ERR_OK);
    pump();
    const auto f = shot();
    CHECK(at(f, ax + aw / 2, ay + ah / 2) == at(base, ax + aw / 2, ay + ah / 2));
    CHECK_FALSE(red(at(f, ax + aw / 2, ay + ah / 2)));
    CHECK(red(at(f, ax - 2, ay + ah / 2)));
    CHECK(red(at(f, ax + aw / 2, ay - 2)));
    // (2) pointer press focus: :focus-visible does not apply; keyboard focus does.
    REQUIRE(dg_debug_warp_pointer(r.window, bx + bw / 2, by + bh / 2) == DG_ERR_OK);
    pump();
    REQUIRE(dg_debug_post_pointer_button(r.window, 1, bx + bw / 2, by + bh / 2) == DG_ERR_OK);
    REQUIRE(dg_debug_post_pointer_button(r.window, 0, bx + bw / 2, by + bh / 2) == DG_ERR_OK);
    REQUIRE(dg_debug_warp_pointer(r.window, 190, 150) == DG_ERR_OK);
    pump();
    REQUIRE(dg_window_get_focus(r.window) == b);
    CHECK_FALSE(red(at(shot(), bx - 2, by + bh / 2)));
    REQUIRE(dg_node_focus(a) == DG_ERR_OK);
    REQUIRE(dg_node_focus(b) == DG_ERR_OK);  // programmatic: ring shown
    pump();
    CHECK(red(at(shot(), bx - 2, by + bh / 2)));
    // (3) Tab moves focus with the ring; a pointer click elsewhere hides it again.
    REQUIRE(dg_node_focus(a) == DG_ERR_OK);
    REQUIRE(dg_debug_post_text_field_key(r.window, 1, "Tab", 0) == DG_ERR_OK);
    REQUIRE(dg_debug_post_text_field_key(r.window, 0, "Tab", 0) == DG_ERR_OK);
    pump();
    REQUIRE(dg_window_get_focus(r.window) == b);
    CHECK(red(at(shot(), bx - 2, by + bh / 2)));
    REQUIRE(dg_debug_post_pointer_button(r.window, 1, 190, 150) == DG_ERR_OK);
    REQUIRE(dg_debug_post_pointer_button(r.window, 0, 190, 150) == DG_ERR_OK);
    pump();
    CHECK_FALSE(red(at(shot(), bx - 2, by + bh / 2)));
  }

}

}  // namespace part0

namespace part1 {




namespace {

dg_value number(float value) {
  dg_value out{};
  out.size = sizeof(dg_value);
  out.type = DG_VALUE_FLOAT;
  out.number = value;
  return out;
}

dg_value length(float value, std::uint32_t unit = DG_LENGTH_UNIT_PX) {
  dg_value out{};
  out.size = sizeof(dg_value);
  out.type = DG_VALUE_LENGTH;
  out.number = value;
  out.bits = unit;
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

  explicit App(bool fonts = false) {
    dg::set_dummy_driver();
    app = dg_app_create(nullptr);
    REQUIRE(app != nullptr);
    if (fonts) {
      REQUIRE(dg_app_add_font(app, DG_TEST_FONT_DIR, "DgTest Latin") == DG_ERR_OK);
    }
    dg_window_opts opts{};
    opts.size = sizeof(opts);
    opts.title = "abi phase a";
    opts.width = 400;
    opts.height = 300;
    window = dg_window_create(app, &opts);
    REQUIRE(window != nullptr);
    root = node(DG_NODE_TYPE_BOX);
    REQUIRE(dg_window_set_root(window, root) == DG_ERR_OK);
    set(root, DG_PROP_WIDTH, length(400));
    set(root, DG_PROP_HEIGHT, length(300));
    set(root, DG_PROP_DIRECTION, option(DG_DIRECTION_COLUMN));
  }
  App(const App&) = delete;
  App& operator=(const App&) = delete;
  App(App&&) = delete;
  App& operator=(App&&) = delete;
  ~App() { dg_app_destroy(app); }

  dg_node_t* node(std::uint16_t type) const {
    dg_node_t* created = dg_node_create(app, type);
    REQUIRE(created != nullptr);
    return created;
  }

  dg_node_t* add(dg_node_t* parent, std::uint16_t type) const {
    dg_node_t* created = node(type);
    REQUIRE(dg_node_insert_before(parent, created, nullptr) == DG_ERR_OK);
    return created;
  }

  static void set(dg_node_t* target, std::uint16_t prop, const dg_value& value) {
    REQUIRE(dg_node_set_prop(target, prop, &value) == DG_ERR_OK);
  }

  // Pumps a few times and returns every event that arrived.
  std::vector<dg_event> pump(int rounds = 3, int timeout_ms = 5) const {
    std::vector<dg_event> all;
    for (int i = 0; i < rounds; ++i) {
      REQUIRE(dg_wait_events(app, timeout_ms) >= 0);
      dg_event events[32];
      const std::int32_t n = dg_poll_events(app, events, 32);
      all.insert(all.end(), events, events + n);
    }
    return all;
  }

  void press(std::int32_t x, std::int32_t y, std::int32_t button = DG_POINTER_BUTTON_PRIMARY,
             std::int32_t clicks = 0) const {
    REQUIRE(dg_debug_warp_pointer(window, x, y) == DG_ERR_OK);
    REQUIRE(dg_debug_post_pointer_button_ex(window, 1, x, y, button, clicks) == DG_ERR_OK);
    REQUIRE(dg_debug_post_pointer_button_ex(window, 0, x, y, button, clicks) == DG_ERR_OK);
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

// "x":N of the index-th child object in dg_dump_layout_tree(parent).
[[maybe_unused]] int child_field(dg_node_t* parent, int index, const char* field) {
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

}  // namespace

TEST_SUITE("abi phase a") {





  TEST_CASE("focus: dg_node_focus, Tab order, tab_index, clear, and removal") {
    App a(true);
    dg_node_t* first = a.add(a.root, DG_NODE_TYPE_BUTTON);
    dg_node_t* field = a.add(a.root, DG_NODE_TYPE_TEXT_FIELD);
    dg_node_t* label = a.add(a.root, DG_NODE_TYPE_LABEL);
    (void)a.pump(1);
    CHECK(dg_window_get_focus(a.window) == nullptr);

    REQUIRE(dg_node_focus(field) == DG_ERR_OK);
    CHECK(dg_window_get_focus(a.window) == field);
    std::vector<dg_event> focus = of_kind(a.pump(1), DG_EVENT_FOCUS_CHANGED);
    REQUIRE(focus.size() == 1);
    CHECK(focus[0].node == field);
    CHECK(dg_node_focus(label) == DG_ERR_UNSUPPORTED);

    REQUIRE(dg_debug_post_text_field_key(a.window, 1, "Tab", 0) == DG_ERR_OK);
    focus = of_kind(a.pump(), DG_EVENT_FOCUS_CHANGED);
    REQUIRE(focus.size() == 1);
    CHECK(focus[0].node == first);  // wrapped around
    REQUIRE(dg_debug_post_text_field_key(a.window, 1, "Tab", 1) == DG_ERR_OK);
    (void)a.pump();
    CHECK(dg_window_get_focus(a.window) == field);

    // A positive tab_index goes first.
    App::set(field, DG_PROP_TAB_INDEX, number(1));
    REQUIRE(dg_window_clear_focus(a.window) == DG_ERR_OK);
    focus = of_kind(a.pump(1), DG_EVENT_FOCUS_CHANGED);
    REQUIRE(focus.size() == 1);
    CHECK(focus[0].node == nullptr);
    REQUIRE(dg_debug_post_text_field_key(a.window, 1, "Tab", 0) == DG_ERR_OK);
    (void)a.pump();
    CHECK(dg_window_get_focus(a.window) == field);
    const dg_value fraction = number(1.5F);
    CHECK(dg_node_set_prop(field, DG_PROP_TAB_INDEX, &fraction) == DG_ERR_VALUE_OUT_OF_RANGE);
    CHECK(dg_node_set_prop(label, DG_PROP_TAB_INDEX, &fraction) == DG_ERR_VALUE_OUT_OF_RANGE);
    const dg_value one = number(1);
    CHECK(dg_node_set_prop(label, DG_PROP_TAB_INDEX, &one) == DG_ERR_NOT_APPLICABLE);
    const dg_value wrong_type = option(1);
    CHECK(dg_node_set_prop(field, DG_PROP_TAB_INDEX, &wrong_type) == DG_ERR_TYPE_MISMATCH);

    REQUIRE(dg_node_remove(field) == DG_ERR_OK);
    focus = of_kind(a.pump(1), DG_EVENT_FOCUS_CHANGED);
    REQUIRE(focus.size() == 1);
    CHECK(focus[0].node == nullptr);
    CHECK(dg_window_get_focus(a.window) == nullptr);
  }






  TEST_CASE("images decode from bytes into an IMAGE node; bad data and types are refused") {
    App a;
    dg_node_t* image = a.add(a.root, DG_NODE_TYPE_IMAGE);
    const char* svg =
        "<svg xmlns='http://www.w3.org/2000/svg' width='16' height='16'>"
        "<rect width='16' height='16' fill='black'/></svg>";
    CHECK(dg_node_set_image_data(image, svg, static_cast<std::uint32_t>(std::strlen(svg)),
                                 0xFFFF0000U) == DG_ERR_OK);
    (void)a.pump(1);
    const char* png = dg_debug_capture_png(a.window);
    CHECK(png != nullptr);
    const char junk[] = "not an image";
    CHECK(dg_node_set_image_data(image, junk, sizeof(junk), 0) == DG_ERR_INVALID_ARGUMENT);
    CHECK(dg_node_set_image_data(image, nullptr, 0, 0) == DG_ERR_INVALID_ARGUMENT);
    CHECK(dg_node_set_image_file(image, "/nonexistent/x.png", 0) == DG_ERR_INVALID_ARGUMENT);
    dg_node_t* button = a.add(a.root, DG_NODE_TYPE_BUTTON);
    CHECK(dg_node_set_image_data(button, svg, 4, 0) == DG_ERR_UNSUPPORTED);
    const dg_value fit = option(DG_IMAGE_FIT_COVER);
    CHECK(dg_node_set_prop(image, DG_PROP_IMAGE_FIT, &fit) == DG_ERR_OK);
  }

  TEST_CASE("color.scrim is a theme token PopupStyle reads") {
    CHECK(DG_TOKEN_COLOR_SCRIM == 20);
    const auto theme = dg::load_builtin_theme();
    REQUIRE(theme.has_value());
    CHECK(dg::popup_style_from_theme(theme.value(), dg::ThemeVariant::kDark).scrim.argb() ==
          0x99000000U);
    CHECK(dg::popup_style_from_theme(theme.value(), dg::ThemeVariant::kLight).scrim.argb() ==
          0x660F141AU);
  }

}

}  // namespace part1
