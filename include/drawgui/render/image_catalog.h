// The decoded bitmaps a render tree is allowed to paint, named once and
// referred to by number afterwards - the same shape FontCatalog already has
// for typefaces, one layer over.
//
// This exists because design.md section 5.10.1 makes ImageSource a shared
// loading/caching path, and slice 4-10's completeness audit found nothing
// here at all: no image field on NodeStyle, no decode call anywhere the
// engine's own render tree could reach. This is that path's bitmap-only
// entry, decoding synchronously (design.md section 5.10.3's thread pool is
// explicitly out of this slice - the call sites
// below are still shaped so a future async decode does not have to move).
//
// SCOPE: bitmaps (PNG, JPEG, WebP - the three codecs registered and tested)
// and SVG vector icons, from encoded bytes already in memory or from a file.
// design.md section 5.10.1's nine-patch row is still declined by name.
//
// SVG entries are kept as a parsed vector document, NOT rasterized at decode
// time: the paint path renders them as vectors at the node's own size every
// paint, so an icon is crisp at any node size or DPI scale and a size change
// needs no re-rasterization or cache invalidation (the trade: an SVG costs a
// vector draw per paint rather than one bitmap blit - fine for icons, the
// intended use). An SVG's pixel_size() is its intrinsic size (width/height
// attributes, else the viewBox), which is what fit-mode arithmetic scales.
//
// No Skia type appears below, matching FontCatalog and RasterSurface: the
// decoded images live behind the pimpl, and src/render/image_access.h is the
// seam that lets the paint path reach them without this header naming
// SkImage.
#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "drawgui/base/expected.h"
#include "drawgui/base/pixel_geometry.h"
#include "drawgui/graphics/types.h"
#include "drawgui/window/window_manager.h"

namespace dg {

struct ImageEntry;

// Why a decode failed, as text. The same reasoning as FontError and
// WindowError: nothing here branches on the reason, and the reason (which
// codec rejected which byte, or that no codec was registered for the format)
// is the whole of what makes it fixable.
struct ImageError {
  std::string message;
};

// Names one entry of an ImageCatalog.
//
// Zero is not an image, matching FontId's zero-is-invalid contract: a
// default-constructed ImageStyle therefore carries no image, so "I forgot to
// assign one" and "decode has not produced one yet" are the same visible
// state - the placeholder colour paints, never a hole and never a stale
// frame's pixels (design.md section 5.10.3).
struct ImageId {
  std::uint16_t value = 0;

  [[nodiscard]] constexpr bool is_valid() const { return value != 0; }

  friend bool operator==(ImageId, ImageId) = default;
};

// Options for an SVG entry. `tint`, when set, recolours every painted pixel
// of the icon to that colour while keeping the icon's own coverage/alpha
// (a SrcIn colour filter) - the usual treatment for monochrome icon sets. It
// is fixed per catalog entry; the same SVG wanted in two tints is decoded
// twice (cheap: a parsed DOM, not a bitmap).
struct SvgOptions {
  std::optional<Color> tint;
  // Bitmaps only: when > 0 and the decoded image's longer side exceeds it, the
  // image is downscaled (aspect kept, longer side == max_dimension) before it
  // is stored, bounding memory for e.g. 3000px album art shown in a 200px node.
  // 0 = keep full size. Ignored for SVG.
  int max_dimension = 0;
  // SVG only: keep the document's own colours even where a row/control would
  // otherwise paint it in the theme's icon colour (ImageStyle::fallback_tint).
  bool keep_colors = false;
};

// A shared, append-only table of decoded bitmaps.
//
// Copyable, and a copy names the same table - a handle, not a container that
// can fork into two that disagree, exactly like FontCatalog. A render tree
// holds one through TreeSpec::images; every node whose NodeStyle::image names
// a source holds an ImageId into it.
class ImageCatalog {
 public:
  ImageCatalog();

  // Decodes `encoded` (a complete RASTER file's bytes: PNG, JPEG or WebP,
  // sniffed by Skia's codecs) and returns the id that names it from now on.
  // Never parses SVG, on purpose: theme_package.h hands untrusted resource
  // bytes here and its security decision declines an SVG parser by name. Use
  // decode_any() / decode_svg() for SVG.
  //
  // SYNCHRONOUS, on purpose and only for this slice: the thread pool design.md
  // section 5.10.3 asks for is explicitly out of scope. Nothing about this
  // signature would need to change for a future async version to call it from
  // a worker thread and hand the resulting ImageId back to the main one -
  // that migration would leave the decode call sites otherwise untouched.
  //
  // Fails rather than substituting: a corrupt file or an unregistered codec
  // is reported, never silently skipped or replaced with a placeholder here -
  // the placeholder is a PAINT-time decision (NodeStyle::image.placeholder),
  // not a decode-time one, so a caller that wants one still has to ask for it
  // explicitly.
  [[nodiscard]] Expected<ImageId, ImageError> decode(const std::uint8_t* encoded,
                                                     std::size_t size);

  // FORMAT-AGNOSTIC: bytes that start (after an optional UTF-8 BOM and
  // whitespace) with '<' go to decode_svg() with `options`, everything else
  // to decode(). For trusted, application-supplied assets.
  [[nodiscard]] Expected<ImageId, ImageError> decode_any(const std::uint8_t* encoded,
                                                         std::size_t size,
                                                         const SvgOptions& options = {});

  // Parses `encoded` as SVG explicitly (no sniffing), with `options`.
  // Fails on bytes that are not a well-formed SVG document with a positive
  // intrinsic size (width/height or viewBox).
  [[nodiscard]] Expected<ImageId, ImageError> decode_svg(const std::uint8_t* encoded,
                                                         std::size_t size,
                                                         const SvgOptions& options = {});

  // Reads `path` and hands its bytes to decode_any(). `options` is ignored
  // for bitmaps.
  [[nodiscard]] Expected<ImageId, ImageError> decode_file(const std::string& path,
                                                          const SvgOptions& options = {});

  // ADOPTS RAW PIXELS: a frame already decoded to memory by somebody else
  // (mpv's software-rendered video frames, a camera pipeline, a test harness)
  // shown as-is, with no PNG/JPEG encode/decode round trip. `pixels` is
  // `row_bytes` bytes per row for `h` rows - row_bytes >= w*4, padding
  // allowed - in the channel order `format` names, and STRAIGHT (not
  // premultiplied) alpha, which is what every producer of such frames has.
  // The buffer is copied (SkData::MakeWithCopy), so the caller may reuse it
  // for the next frame the moment this returns.
  //
  // No deduplication: every call adopts a fresh entry (the content hash of a
  // video frame is wasted work per frame), so the entry is NOT registered in
  // the by-hash table - hash 0 means "unhashable" and adopt() leaves it out.
  // `options` is accepted for symmetry with the decode*() family; a raw frame
  // carries no SVG to tint and is adopted at its own size (a caller bounding
  // memory scales before submitting). Main thread.
  [[nodiscard]] Expected<ImageId, ImageError> decode_raw(const std::uint8_t* pixels, int w, int h,
                                                         std::size_t row_bytes, PixelFormat format,
                                                         SvgOptions options);

  // ADOPTS AN EXTERNAL GL TEXTURE (ABI 0.47): a frame already living in a GL
  // texture the producer owns (mpv's video output, a camera pipeline, the
  // host's own renderer) shown with NO CPU-side frame copy. `context` is the
  // window's GrDirectContext - the one the texture is wrapped against - and
  // `tex_id` its GL_TEXTURE_2D name. `bottom_left` flips the image vertically
  // (mpv renders bottom-up); false is the usual top-left convention.
  //
  // The texture is BORROWED, never copied and never deleted by drawgui:
  // SkImages::BorrowTextureFrom() wraps it (no release proc), so the entry
  // holds the texture for as long as the catalog holds the entry and the
  // producer keeps owning it. Like decode_raw(), every call adopts a fresh
  // UNHASHABLE entry (no dedup - a video frame's content hash is wasted work
  // per frame), and the wrap is made against `context`, which the borrowed
  // image keeps alive. Main thread, with the context current.
  //
  // A build without a GL backend (no SDL3) answers an ImageError: the ABI
  // layer's dg_node_set_image_gl_texture() never gets that far on such a
  // build (dg_window_gl_info() reports no GL window), so the error is a
  // backstop, not a path.
  [[nodiscard]] Expected<ImageId, ImageError> adopt_gl_texture(GrDirectContext* context,
                                                               std::uint32_t tex_id, int w,
                                                               int h, bool bottom_left);

  // SHARED OWNERSHIP. Every entry is reference counted. decode*()/decode_file()
  // return an id carrying ONE reference for the caller; an identical source
  // (same file path + options, or same bytes + options, by content hash)
  // returns the existing entry with its count raised instead of decoding again.
  // Each holder (a node's picture, a row icon, the caller's own handle, an
  // in-flight async request) owns one reference and drops it with release().
  // When the count reaches zero the entry is not freed at once: it parks in an
  // LRU cache bounded by set_cache_limit() bytes (default 64 MiB), so scrolling
  // back or re-showing an image does not decode again; the least recently
  // released are freed when over budget. A limit of 0 frees at zero.
  // Ids of freed entries are reused. Main thread.
  //
  // Adds a reference. False when `id` names nothing live here.
  bool retain(ImageId id);
  // Drops one reference. False when `id` names nothing here or holds none
  // (double release is refused).
  bool release(ImageId id);

  // References currently held on `id` (0 = cached or unknown).
  [[nodiscard]] std::uint32_t ref_count(ImageId id) const;

  // Entries with at least one reference.
  [[nodiscard]] std::size_t live_count() const;
  // Zero-reference entries parked in the LRU cache, and their bytes.
  [[nodiscard]] std::size_t cached_count() const;
  [[nodiscard]] std::size_t cached_bytes() const;
  // Budget for zero-reference entries; evicts immediately if now over.
  void set_cache_limit(std::size_t bytes);
  [[nodiscard]] std::size_t cache_limit() const;

  // ASYNC DECODE. Copies `encoded` and decodes it (decode_any semantics, with
  // `options`) on a worker thread; the result is adopted by poll_async() on
  // the thread that owns the catalog. `on_ready` (may be empty) is called from
  // the WORKER thread once the result is queued - make it thread-safe, e.g.
  // Waker::wake().
  void decode_async(const std::uint8_t* encoded, std::size_t size, const SvgOptions& options,
                    std::uint64_t token, std::function<void()> on_ready);

  // Adopts every finished async decode, calling `done(token, result)` for each
  // in completion order. Owner thread only. Each successful id carries one
  // reference, now the callback's to keep or release(). Returns how many completed.
  std::size_t poll_async(
      const std::function<void(std::uint64_t, Expected<ImageId, ImageError>)>& done);

  // Async decodes submitted and not yet delivered by poll_async().
  [[nodiscard]] std::size_t async_pending() const;

  [[nodiscard]] std::size_t size() const;

  // True when `id` names an SVG (vector) entry of this table.
  [[nodiscard]] bool is_vector(ImageId id) const;

  // True when `id` names an entry of THIS table. A node carrying an id from a
  // different catalog is a bug the paint path must not dereference, matching
  // FontCatalog::holds().
  [[nodiscard]] bool holds(ImageId id) const;

  // The decoded pixel dimensions, or nothing when `id` names nothing here.
  //
  // PAINT-TIME ONLY. This is what fit-mode arithmetic (fill/contain/cover/
  // none) scales against, and nothing else may read it: design.md section
  // 5.10.3 forbids a node's LAYOUT size from depending on decoded content, and
  // the only caller of this accessor is src/render/skia_paint.cpp, after
  // layout has already run. LayoutTree never calls this.
  [[nodiscard]] std::optional<PixelSize> pixel_size(ImageId id) const;

 private:
  struct Impl;

  ImageId adopt(ImageEntry entry, std::uint64_t hash, std::size_t source_size);
  Expected<ImageId, ImageError> decode_mode(int mode, const std::uint8_t* encoded,
                                            std::size_t size, const SvgOptions& options);

  std::shared_ptr<Impl> impl_;

  friend struct ImageAccess;
};

}  // namespace dg
