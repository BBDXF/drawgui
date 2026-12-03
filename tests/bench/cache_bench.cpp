// P0 prototype (doc/design/redesign.md, "Cache strategy"): measures how to
// replay static, scrolled content on the CPU raster path the engine uses.
//
//   direct   : draw every visible row each frame (prebuilt text blobs; i.e.
//              today's cost with text layout already cached)
//   picture  : SkPicture per block of rows/lines (recorded once), replayed
//              with a translate on scroll
//   bitmap   : N32 raster tile per block, blitted with a translate
//   blit     : scroll the previous frame in place and draw only the exposed
//              strip directly (no per-block cache at all)
//
// Content: "list"  = 10 000 rows (checkbox, 20px icon image, title + subtitle
//                    text, separator) in a 470x440 viewport
//          "panel" = text-heavy static panel, 760x600 viewport over 300 lines
// Scales 1 and 2 (HiDPI). Usage: drawgui_cache_bench [font.ttf]

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "include/core/SkBitmap.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkFont.h"
#include "include/core/SkFontMgr.h"
#include "include/core/SkImage.h"
#include "include/core/SkPaint.h"
#include "include/core/SkPicture.h"
#include "include/core/SkPictureRecorder.h"
#include "include/core/SkRRect.h"
#include "include/core/SkSurface.h"
#include "include/core/SkTextBlob.h"
#include "include/ports/SkFontMgr_directory.h"

namespace {

using Clock = std::chrono::steady_clock;
double us_since(Clock::time_point t) {
  return std::chrono::duration<double, std::micro>(Clock::now() - t).count();
}

struct Stats {
  double avg = 0, p50 = 0, p95 = 0, max = 0;
};
Stats stats_of(std::vector<double> v) {
  Stats s;
  if (v.empty()) return s;
  double sum = 0;
  for (double x : v) sum += x;
  std::sort(v.begin(), v.end());
  s.avg = sum / static_cast<double>(v.size());
  s.p50 = v[v.size() / 2];
  s.p95 = v[v.size() * 95 / 100];
  s.max = v.back();
  return s;
}

sk_sp<SkTypeface> g_face;

// One scrollable document made of equal-height "items" (rows / text lines).
struct Content {
  const char* name;
  int item_h;        // logical px
  int items;
  int width;         // logical
  int view_h;        // logical viewport height
  int block_items;   // items per cache block
  std::function<void(SkCanvas*, int item, float scale)> draw_item;  // origin at item top-left
  int block_h() const { return item_h * block_items; }
  int blocks() const { return (items + block_items - 1) / block_items; }
};

sk_sp<SkImage> make_icon(int px) {
  SkBitmap bm;
  bm.allocN32Pixels(px, px);
  SkCanvas c(bm);
  c.clear(SK_ColorTRANSPARENT);
  SkPaint p;
  p.setAntiAlias(true);
  p.setColor(0xFF4C8DFF);
  c.drawCircle(px / 2.0f, px / 2.0f, px * 0.45f, p);
  p.setColor(0xFFFFFFFF);
  c.drawRect(SkRect::MakeLTRB(px * 0.35f, px * 0.3f, px * 0.65f, px * 0.7f), p);
  return bm.asImage();
}

Content make_list(float scale) {
  Content c;
  c.name = "list 10k rows 470x440";
  c.item_h = 44;
  c.items = 10000;
  c.width = 470;
  c.view_h = 440;
  c.block_items = 16;
  auto icon = std::make_shared<sk_sp<SkImage>>(make_icon(static_cast<int>(20 * scale)));
  auto title = std::make_shared<SkFont>(g_face, 14 * scale);
  auto sub = std::make_shared<SkFont>(g_face, 12 * scale);
  title->setSubpixel(true);
  sub->setSubpixel(true);
  // prebuilt per-row blobs (text layout cached, as the engine's paragraphs are)
  auto blobs = std::make_shared<std::vector<std::pair<sk_sp<SkTextBlob>, sk_sp<SkTextBlob>>>>();
  blobs->reserve(10000);
  for (int i = 0; i < 10000; ++i) {
    const std::string t = "Track " + std::to_string(i + 1);
    const std::string s = "artist " + std::to_string(i % 97) + " - " + std::to_string((i * 7) % 6) +
                          ":" + std::to_string(10 + (i * 13) % 50);
    blobs->emplace_back(SkTextBlob::MakeFromString(t.c_str(), *title),
                        SkTextBlob::MakeFromString(s.c_str(), *sub));
  }
  c.draw_item = [=](SkCanvas* cv, int i, float sc) {
    SkPaint p;
    p.setAntiAlias(true);
    if (i % 2 == 1) {
      p.setColor(0x10808080);
      cv->drawRect(SkRect::MakeWH(470 * sc, 44 * sc), p);
    }
    p.setColor(0xFF8A8F98);
    p.setStyle(SkPaint::kStroke_Style);
    p.setStrokeWidth(1.5f * sc);
    cv->drawRRect(SkRRect::MakeRectXY(SkRect::MakeXYWH(14 * sc, 14 * sc, 16 * sc, 16 * sc), 3 * sc, 3 * sc), p);
    p.setStyle(SkPaint::kFill_Style);
    cv->drawImage(*icon, 40 * sc, 12 * sc);
    p.setColor(0xFFE6E6E6);
    cv->drawTextBlob((*blobs)[static_cast<size_t>(i)].first, 72 * sc, 20 * sc, p);
    p.setColor(0xFF9A9A9A);
    cv->drawTextBlob((*blobs)[static_cast<size_t>(i)].second, 72 * sc, 37 * sc, p);
    p.setColor(0x30FFFFFF);
    cv->drawRect(SkRect::MakeXYWH(0, 43 * sc, 470 * sc, 1 * sc), p);
  };
  return c;
}

Content make_panel(float scale) {
  Content c;
  c.name = "text panel 300 lines 760x600";
  c.item_h = 20;
  c.items = 300;
  c.width = 760;
  c.view_h = 600;
  c.block_items = 30;  // 600px blocks
  auto font = std::make_shared<SkFont>(g_face, 14 * scale);
  font->setSubpixel(true);
  auto lines = std::make_shared<std::vector<sk_sp<SkTextBlob>>>();
  for (int i = 0; i < 300; ++i) {
    std::string t = "L" + std::to_string(i) + "  The quick brown fox jumps over the lazy dog; pack my box with five dozen liquor jugs. ";
    t += std::to_string(i * 7919 % 1000) + " lorem ipsum dolor sit amet consectetur";
    lines->push_back(SkTextBlob::MakeFromString(t.c_str(), *font));
  }
  c.draw_item = [=](SkCanvas* cv, int i, float sc) {
    SkPaint p;
    p.setAntiAlias(true);
    p.setColor(i % 5 == 0 ? 0xFFFFFFFF : 0xFFCCCCCC);
    cv->drawTextBlob((*lines)[static_cast<size_t>(i)], 10 * sc, 15 * sc, p);
  };
  return c;
}

void draw_items(const Content& c, SkCanvas* cv, int first, int last, float scale) {
  for (int i = first; i < last && i < c.items; ++i) {
    cv->save();
    cv->translate(0, static_cast<float>(i * c.item_h) * scale);
    c.draw_item(cv, i, scale);
    cv->restore();
  }
}

struct Block {
  sk_sp<SkPicture> picture;
  sk_sp<SkImage> bitmap;
};

enum class Mode { kDirect, kPicture, kBitmap };

struct Run {
  std::string label;
  Stats hot;       // replay, cache warm
  Stats cold;      // first touch (record / rasterize included)
  double build_us_per_block = 0;
  double bytes_per_block = 0;
};

// Draws the viewport at scroll offset y (logical px) with the chosen mode.
struct Renderer {
  const Content& c;
  float scale;
  Mode mode;
  std::map<int, Block> cache;
  size_t bytes = 0;
  double build_us = 0;
  int built = 0;

  Block& block(int b) {
    auto it = cache.find(b);
    if (it != cache.end()) return it->second;
    const auto t0 = Clock::now();
    Block blk;
    const int first = b * c.block_items;
    const int last = first + c.block_items;
    const float w = static_cast<float>(c.width) * scale;
    const float h = static_cast<float>(c.block_h()) * scale;
    if (mode == Mode::kPicture) {
      SkPictureRecorder rec;
      SkCanvas* cv = rec.beginRecording(SkRect::MakeWH(w, h));
      cv->translate(0, -static_cast<float>(first * c.item_h) * scale);
      draw_items(c, cv, first, last, scale);
      blk.picture = rec.finishRecordingAsPicture();
      bytes += blk.picture->approximateBytesUsed();
    } else {
      auto surf = SkSurfaces::Raster(SkImageInfo::MakeN32Premul(static_cast<int>(w), static_cast<int>(h)));
      surf->getCanvas()->clear(SK_ColorTRANSPARENT);
      surf->getCanvas()->translate(0, -static_cast<float>(first * c.item_h) * scale);
      draw_items(c, surf->getCanvas(), first, last, scale);
      blk.bitmap = surf->makeImageSnapshot();
      bytes += static_cast<size_t>(w) * static_cast<size_t>(h) * 4;
    }
    build_us += us_since(t0);
    ++built;
    return cache.emplace(b, std::move(blk)).first->second;
  }

  void frame(SkCanvas* cv, float y) {
    cv->clear(0xFF202124);
    const int bh = c.block_h();
    const int b0 = std::max(0, static_cast<int>(y) / bh);
    const int b1 = std::min(c.blocks() - 1, (static_cast<int>(y) + c.view_h) / bh);
    for (int b = b0; b <= b1; ++b) {
      const float top = static_cast<float>(b * bh) - y;
      if (mode == Mode::kDirect) {
        // handled by caller
        return;
      }
      Block& blk = block(b);
      cv->save();
      cv->translate(0, top * scale);
      if (blk.picture) {
        cv->drawPicture(blk.picture);
      } else {
        cv->drawImage(blk.bitmap, 0, 0);
      }
      cv->restore();
    }
  }
};

std::vector<float> path_smooth(const Content& c, int frames) {
  std::vector<float> v;
  const float range = static_cast<float>(c.items * c.item_h - c.view_h);
  for (int i = 0; i < frames; ++i) v.push_back(std::min(range, 3.0f * static_cast<float>(i)));
  return v;
}
std::vector<float> path_jumps(const Content& c, int frames) {
  std::vector<float> v;
  const float range = static_cast<float>(c.items * c.item_h - c.view_h);
  for (int i = 0; i < frames; ++i) v.push_back(std::min(range, static_cast<float>((i * 5237) % static_cast<int>(range))));
  return v;
}

void direct_frame(const Content& c, SkCanvas* cv, float y, float scale) {
  cv->clear(0xFF202124);
  cv->save();
  cv->translate(0, -y * scale);
  const int first = std::max(0, static_cast<int>(y) / c.item_h);
  const int last = (static_cast<int>(y) + c.view_h) / c.item_h + 2;
  draw_items(c, cv, first, last, scale);
  cv->restore();
}

// scroll-blit: reuse last frame's pixels, draw only the exposed strip
struct Blit {
  const Content& c;
  float scale;
  sk_sp<SkSurface> surf;
  float last_y = -1e9f;
  void frame(float y) {
    SkCanvas* cv = surf->getCanvas();
    const int dy = static_cast<int>((y - last_y) * scale);
    const int h = surf->height();
    const int w = surf->width();
    if (last_y < -1e8f || std::abs(dy) >= h) {
      direct_frame(c, cv, y, scale);
    } else if (dy != 0) {
      // shift existing pixels (copy through a snapshot), then fill the strip
      sk_sp<SkImage> prev = surf->makeImageSnapshot();
      cv->drawImage(prev, 0, static_cast<float>(-dy));
      SkRect strip = dy > 0 ? SkRect::MakeLTRB(0, static_cast<float>(h - dy), static_cast<float>(w), static_cast<float>(h))
                            : SkRect::MakeLTRB(0, 0, static_cast<float>(w), static_cast<float>(-dy));
      cv->save();
      cv->clipRect(strip);
      direct_frame(c, cv, y, scale);
      cv->restore();
    }
    last_y = y;
  }
};

void report(const char* head, const Run& r) {
  std::printf("  %-34s hot avg %7.0f p50 %7.0f p95 %7.0f max %7.0f us | cold avg %8.0f us | build %8.0f us/blk, %8.0f kB/blk\n",
              head, r.hot.avg, r.hot.p50, r.hot.p95, r.hot.max, r.cold.avg, r.build_us_per_block,
              r.bytes_per_block / 1024.0);
}

void bench(Content c, float scale) {
  const int W = static_cast<int>(static_cast<float>(c.width) * scale);
  const int H = static_cast<int>(static_cast<float>(c.view_h) * scale);
  auto surf = SkSurfaces::Raster(SkImageInfo::MakeN32Premul(W, H));
  SkCanvas* cv = surf->getCanvas();
  std::printf("\n== %s @ scale %.0f (viewport %dx%d px) ==\n", c.name, scale, W, H);
  const struct { const char* name; std::vector<float> path; } paths[] = {
      {"smooth scroll 3px/frame x400", path_smooth(c, 400)},
      {"random jumps x120", path_jumps(c, 120)},
  };
  for (const auto& p : paths) {
    std::printf(" [%s]\n", p.name);
    // direct
    {
      Run r;
      std::vector<double> t;
      for (float y : p.path) { const auto t0 = Clock::now(); direct_frame(c, cv, y, scale); t.push_back(us_since(t0)); }
      r.hot = stats_of(t); r.cold = r.hot;
      report("direct (blobs prebuilt)", r);
    }
    for (Mode m : {Mode::kPicture, Mode::kBitmap}) {
      Renderer rd{c, scale, m, {}, 0, 0, 0};
      Run r;
      std::vector<double> cold, hot;
      for (float y : p.path) { const auto t0 = Clock::now(); rd.frame(cv, y); cold.push_back(us_since(t0)); }
      for (float y : p.path) { const auto t0 = Clock::now(); rd.frame(cv, y); hot.push_back(us_since(t0)); }
      r.cold = stats_of(cold); r.hot = stats_of(hot);
      r.build_us_per_block = rd.built ? rd.build_us / rd.built : 0;
      r.bytes_per_block = rd.built ? static_cast<double>(rd.bytes) / rd.built : 0;
      report(m == Mode::kPicture ? "picture per block (translate)" : "bitmap per block (blit)", r);
      std::printf("      blocks touched %d, resident %.1f MB\n", rd.built, static_cast<double>(rd.bytes) / 1048576.0);
    }
    {
      Blit b{c, scale, SkSurfaces::Raster(SkImageInfo::MakeN32Premul(W, H)), -1e9f};
      Run r;
      std::vector<double> t;
      for (float y : p.path) { const auto t0 = Clock::now(); b.frame(y); t.push_back(us_since(t0)); }
      r.hot = stats_of(t); r.cold = r.hot;
      report("scroll-blit + direct strip", r);
    }
  }
  // full repaint of a static viewport (e.g. a fade/theme change/resize): same y, N times
  std::printf(" [static viewport, full repaint x200 at y=%d]\n", c.view_h);
  {
    const float y = static_cast<float>(c.view_h);
    Run r;
    std::vector<double> t;
    for (int i = 0; i < 200; ++i) { const auto t0 = Clock::now(); direct_frame(c, cv, y, scale); t.push_back(us_since(t0)); }
    r.hot = stats_of(t); r.cold = r.hot; report("direct", r);
    for (Mode m : {Mode::kPicture, Mode::kBitmap}) {
      Renderer rd{c, scale, m, {}, 0, 0, 0};
      rd.frame(cv, y);
      std::vector<double> h;
      for (int i = 0; i < 200; ++i) { const auto t0 = Clock::now(); rd.frame(cv, y); h.push_back(us_since(t0)); }
      r.hot = stats_of(h); r.cold = r.hot;
      report(m == Mode::kPicture ? "picture" : "bitmap", r);
    }
  }
  // total footprint if EVERY block were cached (full document)
  {
    Renderer rp{c, scale, Mode::kPicture, {}, 0, 0, 0};
    for (int b = 0; b < c.blocks(); ++b) rp.block(b);
    const double bm = static_cast<double>(W) * c.block_h() * scale * 4.0 * c.blocks();
    std::printf(" [full document cached] pictures: %.1f MB (record %.0f ms total) | bitmaps: %.1f MB (w*h*4)\n",
                static_cast<double>(rp.bytes) / 1048576.0, rp.build_us / 1000.0, bm / 1048576.0);
  }
}

}  // namespace

int main(int argc, char** argv) {
  const char* font = argc > 1 ? argv[1] : "/usr/share/fonts/TTF/JetBrainsMonoNerdFontMono-Regular.ttf";
  sk_sp<SkFontMgr> mgr = SkFontMgr_New_Custom_Directory("/usr/share/fonts/TTF");
  g_face = mgr->makeFromFile(font, 0);
  if (!g_face) {
    std::fprintf(stderr, "cannot load font %s\n", font);
    return 1;
  }
  for (float scale : {1.0f, 2.0f}) {
    bench(make_list(scale), scale);
    bench(make_panel(scale), scale);
  }
  return 0;
}
