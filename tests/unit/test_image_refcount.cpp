// Shared ownership of decoded images: refcount, dedup, LRU budget, async.

#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include <doctest/doctest.h>

#include "drawgui/abi/drawgui.h"
#include "drawgui/graphics/canvas.h"
#include "drawgui/graphics/raster_surface.h"
#include "drawgui/render/image_catalog.h"
#include "dg_test_env.h"

namespace {

std::vector<std::uint8_t> png(int w, int h, int shade = 0) {
  std::optional<dg::RasterSurface> surface = dg::RasterSurface::create(w, h);
  REQUIRE(surface.has_value());
  surface->canvas().fill_rect(dg::Rect::from_xywh(0, 0, static_cast<float>(w) / 2, static_cast<float>(h)),
                              dg::Color::rgba(static_cast<std::uint8_t>(shade), 30, 30));
  return surface->encode_png();
}

}  // namespace

TEST_CASE("image refcount: 1000 holders share one entry, last release frees it") {
  dg::ImageCatalog catalog;
  catalog.set_cache_limit(0);
  const auto bytes = png(16, 16);
  std::vector<dg::ImageId> holders;
  for (int i = 0; i < 1000; ++i) {
    auto id = catalog.decode_any(bytes.data(), bytes.size());
    REQUIRE(id.has_value());
    holders.push_back(id.value());
  }
  CHECK(catalog.live_count() == 1);
  CHECK(catalog.size() == 1);
  CHECK(catalog.ref_count(holders[0]) == 1000);
  for (std::size_t i = 0; i + 1 < holders.size(); ++i) {
    REQUIRE(catalog.release(holders[i]));
  }
  CHECK(catalog.holds(holders.back()));  // still valid while one holder remains
  CHECK(catalog.release(holders.back()));
  CHECK(catalog.live_count() == 0);
  CHECK_FALSE(catalog.holds(holders.back()));
  CHECK_FALSE(catalog.release(holders.back()));
}

TEST_CASE("image refcount: retain keeps entry alive after the loader releases") {
  dg::ImageCatalog catalog;
  catalog.set_cache_limit(0);
  const auto bytes = png(8, 8);
  const dg::ImageId id = catalog.decode(bytes.data(), bytes.size()).value();
  REQUIRE(catalog.retain(id));  // e.g. a row
  CHECK(catalog.release(id));   // caller handle dropped
  CHECK(catalog.holds(id));
  CHECK(catalog.pixel_size(id)->width == 8);
  CHECK(catalog.release(id));
  CHECK_FALSE(catalog.holds(id));
}

TEST_CASE("image refcount: dedup by content and by file path") {
  dg::ImageCatalog catalog;
  const auto a = png(10, 10, 10);
  const auto b = png(10, 10, 200);
  const auto ia = catalog.decode_any(a.data(), a.size()).value();
  const auto ia2 = catalog.decode_any(a.data(), a.size()).value();
  const auto ib = catalog.decode_any(b.data(), b.size()).value();
  CHECK(ia == ia2);
  CHECK_FALSE(ia == ib);
  CHECK(catalog.live_count() == 2);

  const std::filesystem::path path = std::filesystem::temp_directory_path() / "dg_refcount_test.png";
  {
    std::ofstream out(path, std::ios::binary);
    out.write(reinterpret_cast<const char*>(a.data()), static_cast<std::streamsize>(a.size()));
  }
  const auto f1 = catalog.decode_file(path.string()).value();
  const auto f2 = catalog.decode_file(path.string()).value();
  CHECK(f1 == f2);
  CHECK(f1 == ia);  // same bytes as the in-memory load
  CHECK(catalog.live_count() == 2);
  std::filesystem::remove(path);
}

TEST_CASE("image refcount: LRU of zero-ref entries is bounded by bytes") {
  dg::ImageCatalog catalog;
  catalog.set_cache_limit(2U * 20U * 20U * 4U);  // room for two 20x20 bitmaps
  std::vector<dg::ImageId> ids;
  for (int i = 0; i < 4; ++i) {
    const auto bytes = png(20, 20, i * 40);
    ids.push_back(catalog.decode(bytes.data(), bytes.size()).value());
  }
  for (const dg::ImageId id : ids) {
    REQUIRE(catalog.release(id));
  }
  CHECK(catalog.live_count() == 0);
  CHECK(catalog.cached_count() == 2);
  CHECK(catalog.cached_bytes() <= catalog.cache_limit());
  // The two most recently released survive: re-decoding one is a cache hit
  // (same id, no new slot), the oldest is gone.
  CHECK(catalog.holds(ids[3]));
  CHECK(catalog.holds(ids[2]));
  const auto again = png(20, 20, 3 * 40);
  CHECK(catalog.decode(again.data(), again.size()).value() == ids[3]);
  CHECK(catalog.live_count() == 1);
  CHECK(catalog.cached_count() == 1);
  catalog.set_cache_limit(0);
  CHECK(catalog.cached_count() == 0);
  CHECK(catalog.cached_bytes() == 0);
}

TEST_CASE("image refcount: async request holds a reference; unclaimed completion is released") {
  dg::ImageCatalog catalog;
  catalog.set_cache_limit(0);
  const auto bytes = png(32, 32);
  const dg::ImageId loaded = catalog.decode_any(bytes.data(), bytes.size()).value();
  // Already cached/live content: the in-flight request takes its own ref.
  catalog.decode_async(bytes.data(), bytes.size(), {}, 1, {});
  CHECK(catalog.ref_count(loaded) == 2);
  catalog.release(loaded);  // loader lets go while request is in flight
  CHECK(catalog.holds(loaded));

  const auto other = png(24, 24, 99);
  catalog.decode_async(other.data(), other.size(), {}, 2, {});
  const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
  std::size_t completed = 0;
  while (completed < 2 && std::chrono::steady_clock::now() < deadline) {
    // The "node" was deleted: the consumer releases what it is handed.
    completed += catalog.poll_async([&](std::uint64_t, dg::Expected<dg::ImageId, dg::ImageError> r) {
      REQUIRE(r.has_value());
      CHECK(catalog.release(r.value()));
    });
    std::this_thread::sleep_for(std::chrono::milliseconds(2));
  }
  CHECK(completed == 2);
  CHECK(catalog.live_count() == 0);
  CHECK(catalog.async_pending() == 0);
}

TEST_CASE("abi image: rows keep an image alive after dg_app_release_image") {
  dg::set_dummy_driver();
  dg_app_t* app = dg_app_create(nullptr);
  REQUIRE(app != nullptr);
  dg_window_opts opts{};
  opts.size = sizeof(opts);
  opts.title = "rows";
  opts.width = 200;
  opts.height = 200;
  dg_window_t* window = dg_window_create(app, &opts);
  REQUIRE(window != nullptr);
  dg_node_t* root = dg_node_create(app, DG_NODE_TYPE_BOX);
  REQUIRE(dg_window_set_root(window, root) == DG_ERR_OK);
  dg_node_t* list = dg_create(root, DG_COMPONENT_LIST, nullptr, nullptr, 0);
  REQUIRE(list != nullptr);
  REQUIRE(dg_app_set_image_cache_limit(app, 0) == DG_ERR_OK);

  const auto bytes = png(16, 16, 5);
  const auto other = png(16, 16, 250);
  const std::int32_t id = dg_app_load_image(app, bytes.data(), static_cast<std::uint32_t>(bytes.size()), 0);
  REQUIRE(id > 0);
  CHECK(dg_app_load_image(app, bytes.data(), static_cast<std::uint32_t>(bytes.size()), 0) == id);  // dedup
  CHECK(dg_app_release_image(app, id) == DG_ERR_OK);  // second load's ref

  const std::int32_t cols[] = {DG_MODEL_COL_TEXT, DG_MODEL_COL_IMAGE};
  dg_model_t* model = dg_model_create(cols, 2, 0);
  REQUIRE(model != nullptr);
  REQUIRE(dg_model_batch(model, 1) == DG_ERR_OK);
  for (std::uint64_t k = 1; k <= 1000; ++k) {
    REQUIRE(dg_model_add(model, k, 0) == DG_ERR_OK);
    REQUIRE(dg_model_set_text(model, k, 0, "row") == DG_ERR_OK);
    REQUIRE(dg_model_set_id(model, k, 1, static_cast<std::uint64_t>(id)) == DG_ERR_OK);
  }
  REQUIRE(dg_model_batch(model, 0) == DG_ERR_OK);
  REQUIRE(dg_model_attach(list, model) == DG_ERR_OK);
  CHECK(dg_app_release_image(app, id) == DG_ERR_OK);       // caller's handle gone
  CHECK(dg_app_retain_image(app, id) == DG_ERR_OK);        // rows still hold it
  CHECK(dg_app_release_image(app, id) == DG_ERR_OK);
  // The slot must not be reused while rows reference it.
  const std::int32_t b = dg_app_load_image(app, other.data(), static_cast<std::uint32_t>(other.size()), 0);
  REQUIRE(b > 0);
  CHECK(b != id);
  CHECK(dg_app_release_image(app, b) == DG_ERR_OK);

  // Rows replaced with icon-less ones: now the image is gone.
  REQUIRE(dg_model_destroy(model) == DG_ERR_OK);
  REQUIRE(dg_set_items(list, "x") == DG_ERR_OK);
  CHECK(dg_app_release_image(app, id) == DG_ERR_INVALID_ARGUMENT);
  CHECK(dg_app_retain_image(app, id) == DG_ERR_INVALID_ARGUMENT);
  dg_app_destroy(app);
}
