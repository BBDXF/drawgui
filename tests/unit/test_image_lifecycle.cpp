// ImageCatalog lifecycle: slot reclamation, downsampling, async decode.

#include <atomic>
#include <chrono>
#include <cstdint>
#include <optional>
#include <thread>
#include <vector>

#include <doctest/doctest.h>

#include "drawgui/graphics/canvas.h"
#include "drawgui/graphics/raster_surface.h"
#include "drawgui/render/image_catalog.h"

namespace {

std::vector<std::uint8_t> png(int w, int h) {
  std::optional<dg::RasterSurface> surface = dg::RasterSurface::create(w, h);
  REQUIRE(surface.has_value());
  surface->canvas().fill_rect(dg::Rect::from_xywh(0, 0, static_cast<float>(w) / 2, static_cast<float>(h)),
                              dg::Color::rgba(200, 30, 30));
  return surface->encode_png();
}

}  // namespace

TEST_CASE("image lifecycle: replacing 1000 times keeps the catalog bounded") {
  dg::ImageCatalog catalog;
  const std::vector<std::uint8_t> bytes = png(32, 32);
  dg::ImageId current;
  for (int i = 0; i < 1000; ++i) {
    auto next = catalog.decode(bytes.data(), bytes.size());
    REQUIRE(next.has_value());
    if (current.is_valid()) {
      REQUIRE(catalog.release(current));
    }
    current = next.value();
  }
  CHECK(catalog.live_count() == 1);
  CHECK(catalog.size() <= 2);
  CHECK(catalog.release(current));
  CHECK(catalog.live_count() == 0);
  CHECK_FALSE(catalog.release(current));  // double release is refused
}

TEST_CASE("image lifecycle: max_dimension downsamples, keeping aspect") {
  dg::ImageCatalog catalog;
  const std::vector<std::uint8_t> big = png(300, 150);
  dg::SvgOptions options;
  options.max_dimension = 100;
  auto id = catalog.decode_any(big.data(), big.size(), options);
  REQUIRE(id.has_value());
  const auto size = catalog.pixel_size(id.value());
  REQUIRE(size.has_value());
  CHECK(size->width == 100);
  CHECK(size->height == 50);

  // Smaller than the cap, or no cap: untouched.
  options.max_dimension = 1000;
  auto small = catalog.decode_any(big.data(), big.size(), options);
  REQUIRE(small.has_value());
  CHECK(catalog.pixel_size(small.value())->width == 300);
  auto uncapped = catalog.decode_any(big.data(), big.size());
  CHECK(catalog.pixel_size(uncapped.value())->height == 150);
}

TEST_CASE("image lifecycle: async decode completes on poll and wakes") {
  dg::ImageCatalog catalog;
  const std::vector<std::uint8_t> bytes = png(64, 40);
  const std::uint8_t garbage[4] = {1, 2, 3, 4};
  std::atomic<int> wakes{0};
  dg::SvgOptions options;
  options.max_dimension = 32;
  catalog.decode_async(bytes.data(), bytes.size(), options, 7, [&] { ++wakes; });
  catalog.decode_async(garbage, sizeof(garbage), {}, 8, [&] { ++wakes; });
  CHECK(catalog.async_pending() == 2);

  bool ok7 = false;
  bool bad8 = false;
  const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
  while ((!ok7 || !bad8) && std::chrono::steady_clock::now() < deadline) {
    catalog.poll_async([&](std::uint64_t token, dg::Expected<dg::ImageId, dg::ImageError> r) {
      if (token == 7) {
        REQUIRE(r.has_value());
        CHECK(catalog.pixel_size(r.value())->width == 32);
        CHECK(catalog.pixel_size(r.value())->height == 20);
        ok7 = true;
      } else if (token == 8) {
        CHECK_FALSE(r.has_value());
        bad8 = true;
      }
    });
    std::this_thread::sleep_for(std::chrono::milliseconds(2));
  }
  CHECK(ok7);
  CHECK(bad8);
  CHECK(catalog.async_pending() == 0);
  CHECK(wakes.load() == 2);
  CHECK(catalog.live_count() == 1);
}
