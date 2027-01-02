#include "drawgui/render/image_catalog.h"

#include <algorithm>
#include <cmath>
#include <deque>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <list>
#include <system_error>
#include <iterator>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "include/codec/SkCodec.h"
#include "include/codec/SkJpegDecoder.h"
#include "include/codec/SkPngDecoder.h"
#include "include/codec/SkWebpDecoder.h"
#include "include/core/SkBitmap.h"
#include "include/core/SkData.h"
#include "include/core/SkSamplingOptions.h"
#include "include/core/SkImage.h"
#include "include/core/SkRefCnt.h"
#include "include/core/SkSize.h"
#include "include/core/SkStream.h"

// The GL wrap (adopt_gl_texture(), ABI 0.47): window_manager.cpp's own GL
// include block, same reasoning - GL_GLEXT_PROTOTYPES makes Linux's glext.h
// declare the entry points, and CMake names DRAWGUI_HAVE_GL exactly when a
// GL backend exists (SDL3 found; OpenGL::GL linked on Linux). A build
// without it still compiles: adopt_gl_texture() answers an ImageError there
// (see its declaration), and the ABI layer never reaches it because
// dg_window_gl_info() reports no GL window on such a build.
#ifdef DRAWGUI_HAVE_GL
#if defined(_WIN32)
// <GL/gl.h> needs WINGDIAPI/APIENTRY from <windows.h> first (MSVC).
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <GL/gl.h>  // GL 1.1 only: GL_RGBA8 / GL_TEXTURE_2D suffice here
#else
#define GL_GLEXT_PROTOTYPES
#include <GL/gl.h>
#include <GL/glext.h>
#endif

#include "include/gpu/ganesh/GrBackendSurface.h"
#include "include/gpu/ganesh/GrDirectContext.h"
#include "include/gpu/ganesh/SkImageGanesh.h"
#include "include/gpu/ganesh/gl/GrGLBackendSurface.h"
#endif

#include "modules/svg/include/SkSVGDOM.h"
#include "modules/svg/include/SkSVGRenderContext.h"
#include "modules/svg/include/SkSVGSVG.h"

#include "render/image_catalog_impl.h"

namespace dg {
namespace {

// Skia's static build registers no codecs at all until asked - measured
// already by examples/02_skia_cpu_gallery/resources.cpp. The prebuilt
// archive carries PNG, JPEG (libjpeg-turbo) and WebP (libwebp) decoders;
// those three are registered and tested. std::call_once keeps this a
// one-time global mutation rather than one per decode() call.
void ensure_codecs_registered() {
  static std::once_flag registered;
  std::call_once(registered, [] {
    SkCodecs::Register(SkPngDecoder::Decoder());
    SkCodecs::Register(SkJpegDecoder::Decoder());
    SkCodecs::Register(SkWebpDecoder::Decoder());
  });
}

// SVG has no magic number; an XML document starts with '<' (an <?xml
// prolog, a comment, a doctype or <svg itself) after an optional UTF-8 BOM
// and whitespace. None of PNG/JPEG/WebP can start that way.
bool looks_like_svg(const std::uint8_t* bytes, std::size_t size) {
  std::size_t i = 0;
  if (size >= 3 && bytes[0] == 0xEF && bytes[1] == 0xBB && bytes[2] == 0xBF) {
    i = 3;
  }
  while (i < size && std::isspace(bytes[i]) != 0) {
    ++i;
  }
  return i < size && bytes[i] == '<';
}

// width/height when the document gives absolute ones, else the viewBox.
SkSize svg_intrinsic_size(const SkSVGDOM& dom) {
  const SkSVGSVG* root = dom.getRoot();
  if (root == nullptr) {
    return SkSize::MakeEmpty();
  }
  const SkSize sized = root->intrinsicSize(SkSVGLengthContext(SkSize::Make(0, 0)));
  if (sized.width() > 0 && sized.height() > 0) {
    return sized;
  }
  const std::optional<SkSVGViewBoxType>& view_box = root->getViewBox();
  if (view_box.has_value() && view_box->width() > 0 && view_box->height() > 0) {
    return SkSize::Make(view_box->width(), view_box->height());
  }
  return SkSize::MakeEmpty();
}

}  // namespace

ImageCatalog::ImageCatalog() : impl_(std::make_shared<Impl>()) {}

namespace {

// Pure (touches no catalog): safe on any thread.
Expected<ImageEntry, ImageError> decode_bitmap_entry(const std::uint8_t* encoded,
                                                     std::size_t size, int max_dimension) {
  if (encoded == nullptr || size == 0) {
    return Unexpected{ImageError{"image: decode() was given no bytes"}};
  }
  ensure_codecs_registered();

  sk_sp<SkData> data = SkData::MakeWithCopy(encoded, size);
  std::unique_ptr<SkCodec> codec = SkCodec::MakeFromData(data);
  if (!codec) {
    return Unexpected{ImageError{"image: no registered codec (PNG/JPEG/WebP) accepted these " +
                                 std::to_string(size) + " bytes"}};
  }

  auto [decoded, result] = codec->getImage();
  if (!decoded) {
    return Unexpected{ImageError{"image: decode failed with SkCodec::Result " +
                                 std::to_string(static_cast<int>(result))}};
  }
  if (decoded->width() <= 0 || decoded->height() <= 0) {
    return Unexpected{ImageError{"image: decoded to a non-positive size"}};
  }

  const int longer = std::max(decoded->width(), decoded->height());
  if (max_dimension > 0 && longer > max_dimension) {
    const double scale = static_cast<double>(max_dimension) / longer;
    const int w = std::max(1, static_cast<int>(std::lround(decoded->width() * scale)));
    const int h = std::max(1, static_cast<int>(std::lround(decoded->height() * scale)));
    SkBitmap bitmap;
    if (!bitmap.tryAllocPixels(decoded->imageInfo().makeWH(w, h)) ||
        !decoded->scalePixels(bitmap.pixmap(),
                              SkSamplingOptions(SkFilterMode::kLinear, SkMipmapMode::kLinear))) {
      return Unexpected{ImageError{"image: downscale failed"}};
    }
    bitmap.setImmutable();
    decoded = bitmap.asImage();
  }

  ImageEntry entry;
  entry.bitmap = std::move(decoded);
  return entry;
}

Expected<ImageEntry, ImageError> decode_svg_entry(const std::uint8_t* encoded, std::size_t size,
                                                  const SvgOptions& options) {
  if (encoded == nullptr || size == 0) {
    return Unexpected{ImageError{"image: decode_svg() was given no bytes"}};
  }
  SkMemoryStream stream(encoded, size, /*copyData=*/false);
  sk_sp<SkSVGDOM> dom = SkSVGDOM::Builder().make(stream);
  if (!dom || dom->getRoot() == nullptr) {
    return Unexpected{ImageError{"image: bytes are not a parseable SVG document"}};
  }
  const SkSize intrinsic = svg_intrinsic_size(*dom);
  if (intrinsic.isEmpty()) {
    return Unexpected{
        ImageError{"image: SVG has no positive intrinsic size (width/height or viewBox)"}};
  }
  dom->setContainerSize(intrinsic);

  ImageEntry entry;
  entry.svg = std::move(dom);
  entry.intrinsic = intrinsic;
  entry.tint = options.tint;
  entry.keep_colors = options.keep_colors;
  return entry;
}

Expected<ImageEntry, ImageError> decode_any_entry(const std::uint8_t* encoded, std::size_t size,
                                                  const SvgOptions& options) {
  if (encoded != nullptr && looks_like_svg(encoded, size)) {
    return decode_svg_entry(encoded, size, options);
  }
  return decode_bitmap_entry(encoded, size, options.max_dimension);
}

}  // namespace

namespace {

// Mode: 0 = decode_any, 1 = raster only, 2 = SVG only.
std::uint64_t content_key(int mode, const std::uint8_t* bytes, std::size_t size,
                          const SvgOptions& options) {
  std::uint64_t h = 1469598103934665603ULL;
  const auto mix = [&h](std::uint64_t v) {
    for (int i = 0; i < 8; ++i) {
      h ^= (v >> (8 * i)) & 0xFFU;
      h *= 1099511628211ULL;
    }
  };
  for (std::size_t i = 0; i < size; ++i) {
    h ^= bytes[i];
    h *= 1099511628211ULL;
  }
  mix(size);
  mix(static_cast<std::uint64_t>(mode));
  mix(static_cast<std::uint64_t>(options.max_dimension));
  mix(options.tint.has_value() ? (0x100000000ULL | options.tint->argb()) : 0);
  mix(options.keep_colors ? 1 : 0);
  return h;
}

std::size_t entry_bytes(const ImageEntry& entry, std::size_t source_size) {
  if (entry.bitmap) {
    return static_cast<std::size_t>(entry.bitmap->width()) *
           static_cast<std::size_t>(entry.bitmap->height()) * 4U;
  }
  return source_size + 1024U;
}

}  // namespace

void ImageCatalog::Impl::free_slot(std::uint16_t slot) {
  ImageMeta& m = meta[slot - 1];
  if (m.in_lru) {
    lru.erase(m.lru_it);
    cached_bytes -= m.bytes;
    m.in_lru = false;
  }
  const auto h = by_hash.find(m.hash);
  if (h != by_hash.end() && h->second == slot) {
    by_hash.erase(h);
  }
  for (const std::string& key : m.path_keys) {
    const auto it = by_path.find(key);
    if (it != by_path.end() && it->second.slot == slot) {
      by_path.erase(it);
    }
  }
  images[slot - 1] = ImageEntry{};
  m = ImageMeta{};
  free_slots.push_back(slot);
}

void ImageCatalog::Impl::evict() {
  while (cached_bytes > cache_limit && !lru.empty()) {
    free_slot(lru.front());
  }
}

ImageId ImageCatalog::adopt(ImageEntry entry, std::uint64_t hash, std::size_t source_size) {
  std::uint16_t slot = 0;
  if (!impl_->free_slots.empty()) {
    slot = impl_->free_slots.back();
    impl_->free_slots.pop_back();
    impl_->images[slot - 1] = std::move(entry);
  } else {
    impl_->images.push_back(std::move(entry));
    impl_->meta.emplace_back();
    slot = static_cast<std::uint16_t>(impl_->images.size());
  }
  ImageMeta& m = impl_->meta[slot - 1];
  m = ImageMeta{};
  m.refs = 1;
  m.hash = hash;
  m.source_size = source_size;
  m.bytes = entry_bytes(impl_->images[slot - 1], source_size);
  // Hash 0 means "unhashable" (decode_raw's per-frame entries): such an entry
  // stays out of by_hash instead of every unhashable frame colliding on slot
  // key 0 and shadowing each other. decode_mode()/poll_async() only ever look
  // up content_key() values, which is beyond FNV-1a's practical reach of 0.
  if (hash != 0) {
    impl_->by_hash[hash] = slot;
  }
  ++impl_->live;
  return ImageId{slot};
}

bool ImageCatalog::retain(ImageId id) {
  if (!holds(id)) {
    return false;
  }
  ImageMeta& m = impl_->meta[id.value - 1];
  if (m.refs == 0) {
    if (m.in_lru) {
      impl_->lru.erase(m.lru_it);
      impl_->cached_bytes -= m.bytes;
      m.in_lru = false;
    }
    ++impl_->live;
  }
  ++m.refs;
  return true;
}

Expected<ImageId, ImageError> ImageCatalog::decode_mode(int mode, const std::uint8_t* encoded,
                                                        std::size_t size,
                                                        const SvgOptions& options) {
  const std::uint64_t hash =
      encoded != nullptr ? content_key(mode, encoded, size, options) : 0;
  if (encoded != nullptr) {
    const auto hit = impl_->by_hash.find(hash);
    if (hit != impl_->by_hash.end() && impl_->meta[hit->second - 1].source_size == size) {
      const ImageId id{hit->second};
      retain(id);
      return id;
    }
  }
  auto entry = mode == 1   ? decode_bitmap_entry(encoded, size, options.max_dimension)
               : mode == 2 ? decode_svg_entry(encoded, size, options)
                           : decode_any_entry(encoded, size, options);
  if (!entry) {
    return Unexpected{entry.error()};
  }
  return adopt(std::move(entry).value(), hash, size);
}

Expected<ImageId, ImageError> ImageCatalog::decode(const std::uint8_t* encoded,
                                                   std::size_t size) {
  return decode_mode(1, encoded, size, {});
}

Expected<ImageId, ImageError> ImageCatalog::decode_any(const std::uint8_t* encoded,
                                                       std::size_t size,
                                                       const SvgOptions& options) {
  return decode_mode(0, encoded, size, options);
}

Expected<ImageId, ImageError> ImageCatalog::decode_svg(const std::uint8_t* encoded,
                                                       std::size_t size,
                                                       const SvgOptions& options) {
  return decode_mode(2, encoded, size, options);
}

Expected<ImageId, ImageError> ImageCatalog::decode_raw(const std::uint8_t* pixels, int w, int h,
                                                       std::size_t row_bytes, PixelFormat format,
                                                       SvgOptions options) {
  (void)options;  // symmetry only: a raw frame carries no SVG to tint (see the
                  // declaration); a caller bounding memory scales before submit.
  if (pixels == nullptr || w <= 0 || h <= 0 || row_bytes < static_cast<std::size_t>(w) * 4U) {
    return Unexpected{ImageError{"image: decode_raw() needs pixels, a positive size and "
                                 "row_bytes >= width * 4"}};
  }
  // Skia's own header spelling of the two orders: the prebuilt archive's
  // kN32_SkColorType macro reads as kRGBA_8888 while its surfaces are
  // kBGRA_8888 (raster_surface.cpp's peek_pixels() comment), so the order is
  // named here explicitly, never inferred from kN32.
  const SkColorType color_type =
      format == PixelFormat::kRgba8888 ? kRGBA_8888_SkColorType : kBGRA_8888_SkColorType;
  // Straight alpha: every producer of raw frames (mpv's software renderer,
  // camera pipelines) hands out unpremultiplied pixels; premultiplying here
  // would darken every semi-transparent edge.
  const SkImageInfo info = SkImageInfo::Make(w, h, color_type, kUnpremul_SkAlphaType);
  const std::size_t len = row_bytes * static_cast<std::size_t>(h);
  sk_sp<SkData> data = SkData::MakeWithCopy(pixels, len);
  sk_sp<SkImage> image = SkImages::RasterFromData(info, data, row_bytes);
  if (!image) {
    return Unexpected{ImageError{"image: decode_raw() - Skia rejected the pixel buffer (" +
                                 std::to_string(w) + "x" + std::to_string(h) + ", row_bytes " +
                                 std::to_string(row_bytes) + ")"}};
  }
  ImageEntry entry;
  entry.bitmap = std::move(image);
  // Hash 0 = "unhashable": adopt() leaves such entries out of by_hash, so a
  // per-frame call neither hashes a whole frame nor pollutes the dedup table
  // (decode_mode()'s lookups are guarded on encoded != nullptr, and a
  // content_key() of exactly 0 is beyond FNV-1a's practical reach).
  return adopt(std::move(entry), /*hash=*/0, static_cast<std::size_t>(w) * 4U *
                                                 static_cast<std::size_t>(h));
}

Expected<ImageId, ImageError> ImageCatalog::adopt_gl_texture(GrDirectContext* context,
                                                             std::uint32_t tex_id, int w, int h,
                                                             bool bottom_left) {
#ifdef DRAWGUI_HAVE_GL
  if (context == nullptr || tex_id == 0 || w <= 0 || h <= 0) {
    return Unexpected{
        ImageError{"image: adopt_gl_texture() needs a GL context, a texture name "
                   "and a positive size"}};
  }
  // The wrap: a GL_TEXTURE_2D of the producer's own name, borrowed.
  // BorrowTextureFrom() takes no release proc, so the texture's lifetime is
  // the producer's alone - drawgui holds the WRAP (and a strong reference to
  // `context`, which keeps a lost-context image from outliving its own
  // validity), never the GL object.
  GrGLTextureInfo tex_info{};
  tex_info.fTarget = GL_TEXTURE_2D;
  tex_info.fID = tex_id;
  tex_info.fFormat = GL_RGBA8;
  const GrBackendTexture backend =
      GrBackendTextures::MakeGL(w, h, skgpu::Mipmapped::kNo, tex_info);
  if (!backend.isValid()) {
    return Unexpected{
        ImageError{"image: adopt_gl_texture() - the GL backend texture wrap was "
                   "rejected (" +
                   std::to_string(w) + "x" + std::to_string(h) + ")"}};
  }
  sk_sp<SkImage> image = SkImages::BorrowTextureFrom(
      context, backend, bottom_left ? kBottomLeft_GrSurfaceOrigin : kTopLeft_GrSurfaceOrigin,
      kRGBA_8888_SkColorType, kPremul_SkAlphaType, /*colorSpace=*/nullptr);
  if (!image) {
    return Unexpected{ImageError{
        "image: adopt_gl_texture() - Skia rejected the texture wrap (" + std::to_string(w) +
        "x" + std::to_string(h) + ", tex " + std::to_string(tex_id) + ")"}};
  }
  ImageEntry entry;
  entry.bitmap = std::move(image);
  entry.gl_texture = tex_id;
  entry.gl_width = w;
  entry.gl_height = h;
  entry.gl_bottom_left = bottom_left;
  // Hash 0 = "unhashable", exactly decode_raw()'s per-frame story: every
  // frame re-wraps, nothing pollutes by_hash, no content hash is computed.
  return adopt(std::move(entry), /*hash=*/0,
               static_cast<std::size_t>(w) * 4U * static_cast<std::size_t>(h));
#else
  (void)context;
  (void)tex_id;
  (void)w;
  (void)h;
  (void)bottom_left;
  return Unexpected{ImageError{"image: adopt_gl_texture() - this build has no GL backend"}};
#endif
}

bool ImageCatalog::release(ImageId id) {
  if (!holds(id)) {
    return false;
  }
  ImageMeta& m = impl_->meta[id.value - 1];
  if (m.refs == 0) {
    return false;
  }
  if (--m.refs > 0) {
    return true;
  }
  --impl_->live;
  if (impl_->cache_limit == 0 || m.bytes > impl_->cache_limit) {
    impl_->free_slot(id.value);
    return true;
  }
  impl_->lru.push_back(id.value);
  m.lru_it = std::prev(impl_->lru.end());
  m.in_lru = true;
  impl_->cached_bytes += m.bytes;
  impl_->evict();
  return true;
}

std::uint32_t ImageCatalog::ref_count(ImageId id) const {
  return holds(id) ? impl_->meta[id.value - 1].refs : 0U;
}

std::size_t ImageCatalog::live_count() const {
  return impl_->live;
}

std::size_t ImageCatalog::cached_count() const {
  return impl_->lru.size();
}

std::size_t ImageCatalog::cached_bytes() const {
  return impl_->cached_bytes;
}

void ImageCatalog::set_cache_limit(std::size_t bytes) {
  impl_->cache_limit = bytes;
  impl_->evict();
}

std::size_t ImageCatalog::cache_limit() const {
  return impl_->cache_limit;
}

void ImageCatalog::decode_async(const std::uint8_t* encoded, std::size_t size,
                                const SvgOptions& options, std::uint64_t token,
                                std::function<void()> on_ready) {
  std::vector<std::uint8_t> bytes;
  if (encoded != nullptr) {
    bytes.assign(encoded, encoded + size);
  }
  std::shared_ptr<ImageAsyncShared> shared = impl_->shared;
  const std::uint64_t hash = encoded != nullptr ? content_key(0, encoded, size, options) : 0;
  {
    const std::lock_guard<std::mutex> lock(shared->mutex);
    ++shared->in_flight;
  }
  // Already cached: the in-flight request takes its own reference now and no
  // decode runs.
  if (encoded != nullptr) {
    const auto hit = impl_->by_hash.find(hash);
    if (hit != impl_->by_hash.end() && impl_->meta[hit->second - 1].source_size == size) {
      const ImageId id{hit->second};
      retain(id);
      ImageCompletion completion{token, Unexpected{ImageError{}}, hash, size, id};
      {
        const std::lock_guard<std::mutex> lock(shared->mutex);
        shared->done.push_back(std::move(completion));
      }
      if (on_ready) {
        on_ready();
      }
      return;
    }
  }
  impl_->workers.emplace_back([shared, bytes = std::move(bytes), options, token, hash, size,
                               on_ready = std::move(on_ready)]() mutable {
    ImageCompletion completion{token, decode_any_entry(bytes.data(), bytes.size(), options), hash,
                               size, ImageId{}};
    {
      const std::lock_guard<std::mutex> lock(shared->mutex);
      shared->done.push_back(std::move(completion));
    }
    if (on_ready) {
      on_ready();
    }
  });
}

std::size_t ImageCatalog::poll_async(
    const std::function<void(std::uint64_t, Expected<ImageId, ImageError>)>& done) {
  std::deque<ImageCompletion> ready;
  {
    const std::lock_guard<std::mutex> lock(impl_->shared->mutex);
    ready.swap(impl_->shared->done);
    impl_->shared->in_flight -= ready.size();
  }
  const std::size_t count = ready.size();
  for (ImageCompletion& completion : ready) {
    if (completion.existing.is_valid()) {
      if (done) {
        done(completion.token, completion.existing);
      } else {
        release(completion.existing);
      }
    } else if (completion.result) {
      ImageId id;
      const auto hit = impl_->by_hash.find(completion.hash);
      if (hit != impl_->by_hash.end() &&
          impl_->meta[hit->second - 1].source_size == completion.source_size) {
        id = ImageId{hit->second};  // decoded twice in flight: share, drop the copy
        retain(id);
      } else {
        id = adopt(std::move(completion.result).value(), completion.hash,
                   completion.source_size);
      }
      if (done) {
        done(completion.token, id);
      } else {
        release(id);
      }
    } else if (done) {
      done(completion.token, Unexpected{completion.result.error()});
    }
  }
  if (count > 0) {
    // Every thread that has delivered is finished or about to be; joining here
    // could block on a thread still inside on_ready(), so only trim when idle.
    if (impl_->shared->in_flight == 0) {
      for (std::thread& worker : impl_->workers) {
        if (worker.joinable()) {
          worker.join();
        }
      }
      impl_->workers.clear();
    }
  }
  return count;
}

std::size_t ImageCatalog::async_pending() const {
  const std::lock_guard<std::mutex> lock(impl_->shared->mutex);
  return impl_->shared->in_flight;
}

Expected<ImageId, ImageError> ImageCatalog::decode_file(const std::string& path,
                                                        const SvgOptions& options) {
  namespace fs = std::filesystem;
  std::error_code ec;
  const std::int64_t mtime = static_cast<std::int64_t>(
      fs::last_write_time(path, ec).time_since_epoch().count());
  const std::uintmax_t fsize = ec ? 0 : fs::file_size(path, ec);
  const std::string key = path + '|' + std::to_string(options.max_dimension) + '|' +
                          (options.tint ? std::to_string(options.tint->argb()) : "-") +
                          (options.keep_colors ? "|k" : "");
  if (!ec) {
    const auto hit = impl_->by_path.find(key);
    if (hit != impl_->by_path.end() && hit->second.mtime == mtime &&
        hit->second.file_size == fsize && holds(ImageId{hit->second.slot})) {
      const ImageId id{hit->second.slot};
      retain(id);
      return id;
    }
  }
  std::ifstream file(path, std::ios::binary);
  if (!file) {
    return Unexpected{ImageError{"image: cannot open " + path}};
  }
  const std::vector<std::uint8_t> bytes{std::istreambuf_iterator<char>(file),
                                        std::istreambuf_iterator<char>()};
  if (bytes.empty()) {
    return Unexpected{ImageError{"image: " + path + " is empty"}};
  }
  auto id = decode_any(bytes.data(), bytes.size(), options);
  if (id && !ec) {
    impl_->by_path[key] = Impl::PathInfo{id.value().value, mtime, fsize};
    impl_->meta[id.value().value - 1].path_keys.push_back(key);
  }
  return id;
}

bool ImageCatalog::is_vector(ImageId id) const {
  return holds(id) && impl_->images[id.value - 1].svg != nullptr;
}

std::size_t ImageCatalog::size() const {
  return impl_->images.size();
}

bool ImageCatalog::holds(ImageId id) const {
  return id.is_valid() && id.value <= impl_->images.size() &&
         (impl_->images[id.value - 1].bitmap || impl_->images[id.value - 1].svg);
}

std::optional<PixelSize> ImageCatalog::pixel_size(ImageId id) const {
  if (!holds(id)) {
    return std::nullopt;
  }
  const ImageEntry& entry = impl_->images[id.value - 1];
  if (entry.svg) {
    return PixelSize{static_cast<int>(std::ceil(entry.intrinsic.width())),
                     static_cast<int>(std::ceil(entry.intrinsic.height()))};
  }
  return PixelSize{entry.bitmap->width(), entry.bitmap->height()};
}

}  // namespace dg
