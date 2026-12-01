// The state behind ImageCatalog.
//
// One translation unit needs it today (image_catalog.cpp); split into its own
// header anyway, mirroring font_catalog_impl.h, because src/render/image_access.h
// - the seam skia_paint.cpp uses - needs the same struct without pulling in
// the decode machinery.

#pragma once

#include <cstdint>
#include <deque>
#include <functional>
#include <mutex>
#include <optional>
#include <thread>
#include <vector>

#include "drawgui/render/image_catalog.h"

#include "include/core/SkImage.h"
#include "include/core/SkRefCnt.h"
#include "include/core/SkSize.h"

#include "modules/svg/include/SkSVGDOM.h"

namespace dg {

// Exactly one of `bitmap` / `svg` is set. For an SVG, `intrinsic` is the
// document's own size and its container size is already set to it, so the
// paint path only scales - it never mutates the shared DOM.
struct ImageEntry {
  sk_sp<SkImage> bitmap;
  sk_sp<SkSVGDOM> svg;
  SkSize intrinsic = SkSize::MakeEmpty();
  std::optional<Color> tint;
};

// A finished background decode waiting for the main thread to adopt it.
struct ImageCompletion {
  std::uint64_t token = 0;
  Expected<ImageEntry, ImageError> result;
};

// State the worker threads touch. Everything else in Impl is main-thread only.
struct ImageAsyncShared {
  std::mutex mutex;
  std::deque<ImageCompletion> done;
  std::size_t in_flight = 0;  // submitted, not yet adopted by poll_async()
};

struct ImageCatalog::Impl {
  Impl() : shared(std::make_shared<ImageAsyncShared>()) {}
  ~Impl() {
    for (std::thread& worker : workers) {
      if (worker.joinable()) {
        worker.join();
      }
    }
  }
  Impl(const Impl&) = delete;
  Impl& operator=(const Impl&) = delete;

  // One-based: index 0 of this vector backs ImageId{1}, matching
  // FontCatalog::Impl::typefaces and leaving ImageId{0} meaning "no image".
  // A released slot is an empty ImageEntry (neither bitmap nor svg) listed in
  // `free_slots` for reuse.
  std::vector<ImageEntry> images;
  std::vector<std::uint16_t> free_slots;
  std::size_t live = 0;

  std::shared_ptr<ImageAsyncShared> shared;
  std::vector<std::thread> workers;  // joined at destruction
};

}  // namespace dg
