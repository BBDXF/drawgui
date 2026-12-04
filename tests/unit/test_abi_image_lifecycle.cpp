// Image lifecycle through the C ABI: replacement reclaims, async delivers.

#include <cstdint>
#include <cstring>
#include <optional>
#include <vector>

#include <doctest/doctest.h>

#include "drawgui/abi/drawgui.h"
#include "drawgui/graphics/canvas.h"
#include "drawgui/graphics/raster_surface.h"
#include "dg_test_env.h"

namespace {

std::vector<std::uint8_t> png(int w, int h) {
  std::optional<dg::RasterSurface> surface = dg::RasterSurface::create(w, h);
  REQUIRE(surface.has_value());
  surface->canvas().fill_rect(dg::Rect::from_xywh(0, 0, static_cast<float>(w) / 2, static_cast<float>(h)),
                              dg::Color::rgba(30, 30, 200));
  return surface->encode_png();
}

struct Fixture {
  dg_app_t* app = nullptr;
  dg_window_t* window = nullptr;
  dg_node_t* image = nullptr;
  Fixture() {
    dg::set_dummy_driver();
    app = dg_app_create(nullptr);
    REQUIRE(app != nullptr);
    dg_window_opts opts{};
    opts.size = sizeof(opts);
    opts.title = "img";
    opts.width = 200;
    opts.height = 200;
    window = dg_window_create(app, &opts);
    REQUIRE(window != nullptr);
    image = dg_node_create(app, DG_NODE_TYPE_IMAGE);
    REQUIRE(dg_window_set_root(window, image) == DG_ERR_OK);
  }
  Fixture(const Fixture&) = delete;
  Fixture& operator=(const Fixture&) = delete;
  ~Fixture() { dg_app_destroy(app); }
};

}  // namespace

TEST_CASE("abi image: replacing a node's image 1000 times reuses image ids") {
  Fixture f;
  const std::vector<std::uint8_t> bytes = png(16, 16);
  for (int i = 0; i < 1000; ++i) {
    REQUIRE(dg_node_set_image_data(f.image, bytes.data(), static_cast<std::uint32_t>(bytes.size()),
                                   0) == DG_ERR_OK);
  }
  // Ids come from a 16-bit space; a leak would have failed (or wrapped) long
  // before 1000. A fresh app-level load must get a small, reused id.
  const std::int32_t id = dg_app_load_image(f.app, bytes.data(),
                                            static_cast<std::uint32_t>(bytes.size()), 0);
  CHECK(id > 0);
  CHECK(id <= 4);
  CHECK(dg_app_release_image(f.app, id) == DG_ERR_OK);
  // (the node shares this image by content, so a second release would drop the node's ref)
}

TEST_CASE("abi image: async decode is applied and reported by dg_wait_events") {
  Fixture f;
  const std::vector<std::uint8_t> bytes = png(64, 64);
  const std::uint8_t garbage[3] = {9, 9, 9};
  REQUIRE(dg_node_set_image_data_ex(f.image, bytes.data(), static_cast<std::uint32_t>(bytes.size()),
                                    0, 16, DG_IMAGE_LOAD_ASYNC) == DG_ERR_OK);
  bool loaded = false;
  for (int i = 0; i < 400 && !loaded; ++i) {
    REQUIRE(dg_wait_events(f.app, 50) >= 0);
    dg_event events[32];
    const std::int32_t n = dg_poll_events(f.app, events, 32);
    for (std::int32_t k = 0; k < n; ++k) {
      if (events[k].kind == DG_EVENT_IMAGE_LOADED) {
        CHECK(events[k].node == f.image);
        CHECK(events[k].x == DG_ERR_OK);
        loaded = true;
      }
    }
  }
  CHECK(loaded);

  // A bad async request reports failure, and a flag/size misuse is refused.
  REQUIRE(dg_node_set_image_data_ex(f.image, garbage, 3, 0, 0, DG_IMAGE_LOAD_ASYNC) == DG_ERR_OK);
  bool failed = false;
  for (int i = 0; i < 400 && !failed; ++i) {
    REQUIRE(dg_wait_events(f.app, 50) >= 0);
    dg_event events[32];
    const std::int32_t n = dg_poll_events(f.app, events, 32);
    for (std::int32_t k = 0; k < n; ++k) {
      if (events[k].kind == DG_EVENT_IMAGE_LOADED && events[k].x == DG_ERR_INVALID_ARGUMENT) {
        failed = true;
      }
    }
  }
  CHECK(failed);
  CHECK(dg_node_set_image_data_ex(f.image, bytes.data(), 4, 0, -1, 0) == DG_ERR_INVALID_ARGUMENT);
  CHECK(dg_node_set_image_data_ex(f.image, bytes.data(), 4, 0, 0, 0x80) == DG_ERR_INVALID_ARGUMENT);
}

TEST_CASE("abi icon: dg_node_set_icon holds its own image reference, buttons only") {
  Fixture f;
  const char* svg =
      "<svg xmlns='http://www.w3.org/2000/svg' width='20' height='20'><rect width='20' height='20'/></svg>";
  const std::int32_t id =
      dg_app_load_image(f.app, svg, static_cast<std::uint32_t>(std::strlen(svg)), 0);
  REQUIRE(id > 0);
  dg_node_t* button = dg_node_create(f.app, DG_NODE_TYPE_BUTTON);
  REQUIRE(dg_node_insert_before(f.image, button, nullptr) == DG_ERR_OK);
  CHECK(dg_node_set_icon(button, id) == DG_ERR_OK);
  CHECK(dg_node_set_icon(f.image, id) == DG_ERR_UNSUPPORTED);
  CHECK(dg_node_set_icon(button, 0x7000) == DG_ERR_INVALID_ARGUMENT);
  // The caller's handle can go; the button's reference keeps the image alive.
  CHECK(dg_app_release_image(f.app, id) == DG_ERR_OK);
  CHECK(dg_app_retain_image(f.app, id) == DG_ERR_OK);
  CHECK(dg_app_release_image(f.app, id) == DG_ERR_OK);
  CHECK(dg_node_set_icon(button, 0) == DG_ERR_OK);  // removes it, drops the button's reference
  CHECK(dg_app_release_image(f.app, id) == DG_ERR_INVALID_ARGUMENT);
}

TEST_CASE("abi chrome: a borderless window takes one title bar with a slot") {
  dg::set_dummy_driver();
  dg_app_t* app = dg_app_create(nullptr);
  REQUIRE(app != nullptr);
  dg_window_opts opts{};
  opts.size = sizeof(opts);
  opts.title = "chrome";
  opts.width = 300;
  opts.height = 200;
  opts.flags = DG_WINDOW_FLAG_BORDERLESS;
  dg_window_t* window = dg_window_create(app, &opts);
  REQUIRE(window != nullptr);
  dg_node_t* root = dg_node_create(app, DG_NODE_TYPE_BOX);
  REQUIRE(dg_window_set_root(window, root) == DG_ERR_OK);
  dg_node_t* bar = dg_titlebar_create(window, nullptr, "Title", 0, 0);
  REQUIRE(bar != nullptr);
  CHECK(dg_titlebar_slot(bar) != nullptr);
  CHECK(dg_titlebar_set_title(bar, "Other") == DG_ERR_OK);
  CHECK(dg_titlebar_create(window, nullptr, "Again", 0, 0) == nullptr);
  CHECK(dg_node_set_item_icon(root, 0, 0) == DG_ERR_UNSUPPORTED);
  CHECK(dg_app_set_command_icon(app, 0, 0) == DG_ERR_INVALID_ARGUMENT);
  dg_app_destroy(app);
}

TEST_CASE("abi 0.7: async app image id, node rect") {
  Fixture f;
  const std::vector<std::uint8_t> bytes = png(64, 64);
  const std::int32_t request = dg_app_load_image_ex(
      f.app, bytes.data(), static_cast<std::uint32_t>(bytes.size()), 0, 16,
      DG_IMAGE_LOAD_ASYNC | DG_IMAGE_LOAD_KEEP_COLORS);
  REQUIRE(request > 0);
  std::int32_t image = -1;
  for (int i = 0; i < 400 && image < 0; ++i) {
    REQUIRE(dg_wait_events(f.app, 50) >= 0);
    dg_event events[32];
    const std::int32_t n = dg_poll_events(f.app, events, 32);
    for (std::int32_t k = 0; k < n; ++k) {
      if (events[k].kind == DG_EVENT_IMAGE_LOADED && events[k].item_key == static_cast<std::uint64_t>(request)) {
        CHECK(events[k].x == DG_ERR_OK);
        image = events[k].item;
      }
    }
  }
  REQUIRE(image > 0);
  CHECK(dg_app_release_image(f.app, image) == DG_ERR_OK);
  CHECK(dg_app_load_image_ex(f.app, bytes.data(), 0, 0, 0, 0) == DG_ERR_INVALID_ARGUMENT);
  std::int32_t x = -1;
  std::int32_t y = -1;
  std::int32_t w = -1;
  std::int32_t h = -1;
  CHECK(dg_node_get_rect(f.image, &x, &y, &w, &h) == DG_ERR_OK);
  CHECK(dg_node_scroll_to(f.image, 0, 10, 0) == DG_ERR_UNSUPPORTED);
  dg_window_opts lopts{};
  lopts.size = sizeof(lopts);
  lopts.title = "list";
  lopts.width = 100;
  lopts.height = 100;
  dg_window_t* lw = dg_window_create(f.app, &lopts);
  REQUIRE(lw != nullptr);
  dg_node_t* lbox = dg_node_create(f.app, DG_NODE_TYPE_BOX);
  REQUIRE(dg_window_set_root(lw, lbox) == DG_ERR_OK);
  dg_node_t* list = dg_create(lbox, DG_COMPONENT_LIST, nullptr, nullptr, 0);
  REQUIRE(list != nullptr);
  CHECK(dg_node_scroll_to(list, 0, 10, 0) == DG_ERR_OK);
  CHECK(dg_node_get_rect(nullptr, &x, &y, &w, &h) != DG_ERR_OK);
}

TEST_CASE("abi image: dg_node_set_image_id shares one decode, refcounted") {
  Fixture f;
  const std::vector<std::uint8_t> bytes = png(32, 32);
  const std::int32_t id = dg_app_load_image(f.app, bytes.data(),
                                            static_cast<std::uint32_t>(bytes.size()), 0);
  REQUIRE(id > 0);
  dg_node_t* img = f.image;
  dg_window_opts opts{};
  opts.size = sizeof(opts);
  opts.title = "img2";
  opts.width = 100;
  opts.height = 100;
  dg_window_t* w2 = dg_window_create(f.app, &opts);
  REQUIRE(w2 != nullptr);
  dg_node_t* box = dg_node_create(f.app, DG_NODE_TYPE_BOX);
  REQUIRE(dg_window_set_root(w2, box) == DG_ERR_OK);

  CHECK(dg_node_set_image_id(img, id) == DG_ERR_OK);
  CHECK(dg_node_set_image_id(box, id) == DG_ERR_OK);
  CHECK(dg_node_set_image_id(img, 0x7000) == DG_ERR_INVALID_ARGUMENT);
  CHECK(dg_node_set_image_id(img, -1) == DG_ERR_INVALID_ARGUMENT);

  // Release the caller's handle while both nodes still show it: still valid.
  CHECK(dg_app_release_image(f.app, id) == DG_ERR_OK);
  CHECK(dg_app_retain_image(f.app, id) == DG_ERR_OK);  // still alive: the nodes hold it
  CHECK(dg_app_release_image(f.app, id) == DG_ERR_OK);

  // Clearing one node keeps the other's picture; clearing both frees the refs.
  CHECK(dg_node_set_image_id(box, 0) == DG_ERR_OK);
  CHECK(dg_node_set_image_id(img, 0) == DG_ERR_OK);
  CHECK(dg_wait_events(f.app, 0) >= 0);
}
