// Fonts (ABI 0.45): OS default at startup, missing-family warning + fallback,
// bring-your-own fonts, font tokens. One smoke case per feature.
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include <doctest/doctest.h>

#include "dg_test_env.h"
#include "drawgui/abi/drawgui.h"
#include "drawgui/render/prop_ids.generated.h"
#include "drawgui/theme/token_ids.generated.h"

namespace {

struct Scene {
  dg_app_t* app = nullptr;
  dg_node_t* label = nullptr;
  Scene() {
    dg::set_dummy_driver();
    app = dg_app_create(nullptr);
    REQUIRE(app != nullptr);
    dg_app_set_font_warnings(app, 0);  // keep the test output quiet; still collected
  }
  ~Scene() { dg_app_destroy(app); }
  Scene(const Scene&) = delete;
  Scene& operator=(const Scene&) = delete;

  void open(const char* family = nullptr, const char* css = nullptr) {
    dg_window_opts o{};
    o.size = sizeof(o);
    o.title = "fonts";
    o.width = 400;
    o.height = 200;
    dg_window_t* w = dg_window_create(app, &o);
    REQUIRE(w != nullptr);
    dg_node_t* root = dg_node_create(app, DG_NODE_TYPE_BOX);
    REQUIRE(dg_window_set_root(w, root) == DG_ERR_OK);
    label = dg_node_create(app, DG_NODE_TYPE_LABEL);
    REQUIRE(dg_node_insert_before(root, label, nullptr) == DG_ERR_OK);
    REQUIRE(dg_node_set_text(label, DG_PROP_TEXT, "Hello world", 11) == DG_ERR_OK);
    if (css != nullptr) {
      REQUIRE(dg_app_load_stylesheet(app, css, DG_STYLE_LAYER_APP) == DG_ERR_OK);
      REQUIRE(dg_node_set_class(label, "t") == DG_ERR_OK);
    }
    if (family != nullptr) {
      REQUIRE(dg_node_set_text(label, DG_PROP_FONT_FAMILY, family,
                               static_cast<std::uint32_t>(std::string(family).size())) == DG_ERR_OK);
    }
  }
  int width() const {
    for (int i = 0; i < 3; ++i) {
      dg_wait_events(app, 5);
    }
    int x = 0, y = 0, w = 0, h = 0;
    REQUIRE(dg_node_get_rect(label, &x, &y, &w, &h) == DG_ERR_OK);
    return w;
  }
  std::string warnings() const {
    std::uint32_t len = 0;
    REQUIRE(dg_app_get_font_warnings(app, nullptr, 0, &len) == DG_ERR_OK);
    std::string out(len, '\0');
    REQUIRE(dg_app_get_font_warnings(app, out.data(), len, &len) == DG_ERR_OK);
    return out;
  }
};

}  // namespace

TEST_SUITE("fonts system") {
  TEST_CASE("no add_font: the OS default font draws, a missing family warns once and falls back") {
    Scene s;
    s.open("NoSuchFamily-ZZ");
    CHECK(s.width() > 0);  // default family chain, not "no font"
    const std::string first = s.warnings();
    CHECK(first.find("NoSuchFamily-ZZ") != std::string::npos);
    (void)s.width();
    CHECK(s.warnings() == first);  // once per name
    CHECK(dg_app_add_font(s.app, "", "AlsoMissing-ZZ") == DG_ERR_INVALID_ARGUMENT);
    CHECK(s.warnings().find("AlsoMissing-ZZ") != std::string::npos);
  }

  TEST_CASE("bring your own font: bytes and a file register a family") {
    Scene s;
    const std::string path = std::string(DG_TEST_FONT_DIR) + "/DgTestLatin.ttf";
    std::ifstream in(path, std::ios::binary);
    const std::vector<char> bytes((std::istreambuf_iterator<char>(in)),
                                  std::istreambuf_iterator<char>());
    REQUIRE(!bytes.empty());
    CHECK(dg_app_add_font_data(s.app, bytes.data(), static_cast<std::uint32_t>(bytes.size()),
                               "Brand-ZZ") == DG_ERR_OK);
    CHECK(dg_app_add_font_file(s.app, path.c_str(), "Brand2-ZZ") == DG_ERR_OK);
    CHECK(dg_app_add_font_file(s.app, "/no/such/font.ttf", "") == DG_ERR_NOT_FOUND);
    CHECK(dg_app_add_font_data(s.app, "not a font", 10, "") == DG_ERR_INVALID_ARGUMENT);
    // A theme pair may carry font files: theme.json "fonts": [relative paths].
    const std::filesystem::path dir = std::filesystem::temp_directory_path() / "dg_font_pair_test";
    std::filesystem::create_directories(dir);
    std::filesystem::copy_file(path, dir / "f.ttf", std::filesystem::copy_options::overwrite_existing);
    std::ofstream(dir / "theme.json") << R"({"schema_version":1,"fonts":["f.ttf"]})";
    CHECK(dg_app_apply_theme_pair(s.app, dir.string().c_str()) == DG_ERR_OK);
    std::filesystem::remove_all(dir);
    s.open("Brand-ZZ");
    CHECK(s.width() > 0);
    CHECK(s.warnings().find("Brand-ZZ") == std::string::npos);  // it exists: no warning
  }

  TEST_CASE("font tokens: readable, usable from a stylesheet") {
    Scene s;
    std::uint32_t len = 0;
    REQUIRE(dg_app_get_token_string(s.app, DG_TOKEN_FONT_FAMILY, nullptr, 0, &len) == DG_ERR_OK);
    CHECK(len > 0);
    CHECK(dg_app_get_token_string(s.app, DG_TOKEN_COLOR_SURFACE, nullptr, 0, &len) == DG_ERR_NOT_FOUND);
    s.open(nullptr, ".t { font-family: var(--font-family-mono); }");
    CHECK(s.width() > 0);
  }
}
