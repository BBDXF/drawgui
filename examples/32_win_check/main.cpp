// examples/32_win_check: interactive checklist app for what CI cannot see on a
// real Windows desktop (see doc/windows-manual-check.md).
//
//   drawgui_win_check                 run interactively
//   drawgui_win_check --scale 1.5     force the scale (same as DRAWGUI_SCALE=1.5)
//   drawgui_win_check --verify        headless smoke run (CTest)
//
// Sections: [1] HiDPI scale + crisp text + 1px hairline, [2] IME text field,
// [3] CJK / emoji / bold, [4] album art (async PNG), [5] 100k-row list + FPS,
// [6] live window size / position / scale (resize, drag between monitors).

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "drawgui/abi/drawgui.h"
#include "drawgui/render/prop_ids.generated.h"

namespace {

void set_env(const char* name, const char* val) {
#ifdef _WIN32
  _putenv_s(name, val);
#else
  ::setenv(name, val, 1);
#endif
}

dg_value value(std::uint32_t type, float number, std::uint32_t bits) {
  dg_value out{};
  out.size = sizeof(dg_value);
  out.type = type;
  out.number = number;
  out.bits = bits;
  return out;
}
void set(dg_node_t* n, std::uint16_t prop, const dg_value& v) { (void)dg_node_set_prop(n, prop, &v); }
void px(dg_node_t* n, std::uint16_t prop, float v) { set(n, prop, value(DG_VALUE_LENGTH, v, DG_LENGTH_UNIT_PX)); }
void text(dg_node_t* n, const std::string& s) {
  (void)dg_node_set_text(n, DG_PROP_TEXT, s.data(), static_cast<std::uint32_t>(s.size()));
}
dg_node_t* add(dg_app_t* app, dg_node_t* parent, std::uint16_t type) {
  dg_node_t* n = dg_node_create(app, type);
  if (n != nullptr) (void)dg_node_insert_before(parent, n, nullptr);
  return n;
}
dg_node_t* label(dg_app_t* app, dg_node_t* parent, const std::string& s, float size = 14,
                 float weight = 400, const char* family = nullptr) {
  dg_node_t* l = add(app, parent, DG_NODE_TYPE_LABEL);
  px(l, DG_PROP_WIDTH, 560);
  set(l, DG_PROP_FONT_SIZE, value(DG_VALUE_FLOAT, size, 0));
  set(l, DG_PROP_FONT_WEIGHT, value(DG_VALUE_FLOAT, weight, 0));
  set(l, DG_PROP_TEXT_COLOR, value(DG_VALUE_COLOR, 0, 0xFF111111U));
  if (family != nullptr) {
    (void)dg_node_set_text(l, DG_PROP_FONT_FAMILY, family, static_cast<std::uint32_t>(std::strlen(family)));
  }
  text(l, s);
  return l;
}
dg_node_t* heading(dg_app_t* app, dg_node_t* parent, const std::string& s) {
  dg_node_t* l = label(app, parent, s, 16, 700);
  set(l, DG_PROP_TEXT_COLOR, value(DG_VALUE_COLOR, 0, 0xFF0B5CADU));
  return l;
}

// ---- a 96x96 RGB PNG built in memory (stored deflate blocks; no encoder dep) ----
std::uint32_t crc32(const std::uint8_t* d, std::size_t n, std::uint32_t crc = 0) {
  crc = ~crc;
  for (std::size_t i = 0; i < n; ++i) {
    crc ^= d[i];
    for (int k = 0; k < 8; ++k) crc = (crc >> 1U) ^ (0xEDB88320U & (0U - (crc & 1U)));
  }
  return ~crc;
}
void be32(std::vector<std::uint8_t>& v, std::uint32_t x) {
  for (int s = 24; s >= 0; s -= 8) v.push_back(static_cast<std::uint8_t>(x >> s));
}
void chunk(std::vector<std::uint8_t>& png, const char* type, const std::vector<std::uint8_t>& data) {
  be32(png, static_cast<std::uint32_t>(data.size()));
  std::vector<std::uint8_t> body(type, type + 4);
  body.insert(body.end(), data.begin(), data.end());
  png.insert(png.end(), body.begin(), body.end());
  be32(png, crc32(body.data(), body.size()));
}
std::vector<std::uint8_t> make_png(int w, int h) {
  std::vector<std::uint8_t> raw;
  for (int y = 0; y < h; ++y) {
    raw.push_back(0);  // filter none
    for (int x = 0; x < w; ++x) {
      const bool checker = ((x / 16) + (y / 16)) % 2 == 0;
      raw.push_back(static_cast<std::uint8_t>(x * 255 / (w - 1)));
      raw.push_back(static_cast<std::uint8_t>(y * 255 / (h - 1)));
      raw.push_back(checker ? 200 : 60);
    }
  }
  std::vector<std::uint8_t> z{0x78, 0x01};
  for (std::size_t pos = 0; pos < raw.size();) {
    const std::size_t n = std::min<std::size_t>(65535, raw.size() - pos);
    z.push_back(pos + n == raw.size() ? 1 : 0);
    z.push_back(static_cast<std::uint8_t>(n & 0xFFU));
    z.push_back(static_cast<std::uint8_t>(n >> 8U));
    z.push_back(static_cast<std::uint8_t>(~n & 0xFFU));
    z.push_back(static_cast<std::uint8_t>((~n >> 8U) & 0xFFU));
    z.insert(z.end(), raw.begin() + static_cast<std::ptrdiff_t>(pos),
             raw.begin() + static_cast<std::ptrdiff_t>(pos + n));
    pos += n;
  }
  std::uint32_t a = 1, b = 0;
  for (const std::uint8_t c : raw) {
    a = (a + c) % 65521U;
    b = (b + a) % 65521U;
  }
  be32(z, (b << 16U) | a);
  std::vector<std::uint8_t> png{0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};
  std::vector<std::uint8_t> ihdr;
  be32(ihdr, static_cast<std::uint32_t>(w));
  be32(ihdr, static_cast<std::uint32_t>(h));
  ihdr.insert(ihdr.end(), {8, 2, 0, 0, 0});
  chunk(png, "IHDR", ihdr);
  chunk(png, "IDAT", z);
  chunk(png, "IEND", {});
  return png;
}

std::string field_text(dg_node_t* f) {
  std::uint32_t len = 0;
  if (dg_node_get_text(f, nullptr, 0, &len) != DG_ERR_OK) return {};
  std::string s(len, '\0');
  if (len > 0) (void)dg_node_get_text(f, s.data(), len, &len);
  return s;
}

}  // namespace

int main(int argc, char** argv) {
  bool verify = false;
  for (int i = 1; i < argc; ++i) {
    if (std::strcmp(argv[i], "--verify") == 0) {
      verify = true;
      set_env("SDL_VIDEODRIVER", "dummy");
    } else if (std::strcmp(argv[i], "--scale") == 0 && i + 1 < argc) {
      set_env("DRAWGUI_SCALE", argv[++i]);
    }
  }
  dg_app_t* app = dg_app_create(nullptr);
  if (app == nullptr) {
    std::fprintf(stderr, "dg_app_create failed\n");
    return 1;
  }
  for (const char* dir : {"C:/Windows/Fonts", "/usr/share/fonts"}) {
    for (const char* family : {"Segoe UI", "Noto Sans", "DejaVu Sans", "Liberation Sans"}) {
      if (dg_app_add_font(app, dir, family) == DG_ERR_OK) goto fonts_done;
    }
  }
fonts_done:
  dg_window_opts opts{};
  opts.size = sizeof(opts);
  opts.title = "drawgui win_check";
  opts.width = 640;
  opts.height = 900;
  opts.background_argb = 0xFFFFFFFFU;
  opts.resizable = 1;
  opts.min_width = 400;
  opts.min_height = 400;
  dg_window_t* window = dg_window_create(app, &opts);
  if (window == nullptr) return 1;
  float scale = 0.0F;
  (void)dg_window_get_scale(window, &scale);

  // Everything scrolls: root is a SCROLL_VIEW holding a column.
  dg_node_t* scroll = dg_node_create(app, DG_NODE_TYPE_SCROLL_VIEW);
  (void)dg_window_set_root(window, scroll);
  dg_node_t* root = add(app, scroll, DG_NODE_TYPE_BOX);
  px(root, DG_PROP_WIDTH, 600);
  set(root, DG_PROP_DIRECTION, value(DG_VALUE_ENUM, 0, DG_DIRECTION_COLUMN));
  set(root, DG_PROP_PADDING_L, value(DG_VALUE_FLOAT, 16, 0));
  set(root, DG_PROP_PADDING_T, value(DG_VALUE_FLOAT, 12, 0));
  set(root, DG_PROP_PADDING_B, value(DG_VALUE_FLOAT, 24, 0));
  set(root, DG_PROP_GAP, value(DG_VALUE_FLOAT, 6, 0));

  // [1] HiDPI
  heading(app, root, "[1] HiDPI");
  char buf[256];
  std::snprintf(buf, sizeof buf, "dg_window_get_scale = %.2f   (DRAWGUI_SCALE=1.5 or --scale 1.5 overrides it)",
                static_cast<double>(scale));
  label(app, root, buf);
  for (const float size : {11.0F, 14.0F, 18.0F, 24.0F}) {
    std::snprintf(buf, sizeof buf, "%.0f px text: The quick brown fox 0123456789", static_cast<double>(size));
    label(app, root, buf, size);
  }
  label(app, root, "1 logical px hairline below: 1 device px at 100%, 2 at 200% - must be crisp, not blurry");
  dg_node_t* line = add(app, root, DG_NODE_TYPE_BOX);
  px(line, DG_PROP_WIDTH, 560);
  px(line, DG_PROP_HEIGHT, 1);
  set(line, DG_PROP_BACKGROUND_COLOR, value(DG_VALUE_COLOR, 0, 0xFF000000U));

  // [2] IME
  heading(app, root, "[2] IME (Chinese input)");
  label(app, root, "Click the field, switch to a Chinese IME, type 'nihao' -> candidates -> pick one.");
  dg_node_t* field = add(app, root, DG_NODE_TYPE_TEXT_FIELD);
  px(field, DG_PROP_WIDTH, 400);
  const char* ph = "type here...";
  (void)dg_node_set_text(field, DG_PROP_PLACEHOLDER, ph, static_cast<std::uint32_t>(std::strlen(ph)));
  dg_node_t* committed = label(app, root, "committed: (nothing yet)", 14, 400, "Microsoft YaHei, Noto Sans CJK SC");
  label(app, root,
        "Candidate window: the ABI exports no IME-rect call, so just note where Windows puts it "
        "(should sit right under the field / caret).");
  dg_node_t* field_info = label(app, root, "");

  // [3] CJK / emoji / bold
  heading(app, root, "[3] CJK / emoji / bold");
  const char* cjk = "Microsoft YaHei, Noto Sans CJK SC";
  label(app, root, "中文：你好，世界！音乐播放器 - 周杰伦《晴天》", 16, 400, cjk);
  label(app, root, "中文粗体：你好，世界！", 16, 700, cjk);
  label(app, root, "日本語：こんにちは  한국어: 안녕하세요", 16, 400, "Microsoft YaHei, Yu Gothic, Malgun Gothic, Noto Sans CJK SC");
  label(app, root, "Emoji: 🎵 🎧 😀 ❤️ 👍🏽 🇨🇳", 16, 400, "Segoe UI Emoji, Noto Color Emoji");
  label(app, root, "Bold Latin 700: Hamburgefonstiv", 16, 700);
  label(app, root, "Light 300 / Regular 400 / Black 900", 16, 300);

  // [4] album art
  heading(app, root, "[4] Album art (async PNG decode)");
  dg_node_t* art = add(app, root, DG_NODE_TYPE_IMAGE);
  px(art, DG_PROP_WIDTH, 192);
  px(art, DG_PROP_HEIGHT, 192);
  dg_node_t* art_status = label(app, root, "art: loading...");
  const std::vector<std::uint8_t> png = make_png(96, 96);
  const std::int32_t art_rc = dg_node_set_image_data_ex(art, png.data(), static_cast<std::uint32_t>(png.size()), 0, 512,
                                                        DG_IMAGE_LOAD_ASYNC);
  label(app, root, "Expect: a red/green gradient with a blue-grey checker, no UI stall.");

  // [5] 100k list
  heading(app, root, "[5] 100,000-row list (scroll with wheel / drag)");
  dg_node_t* fps = label(app, root, "FPS: (scroll the list)");
  dg_node_t* list = add(app, root, DG_NODE_TYPE_LIST);
  px(list, DG_PROP_WIDTH, 560);
  px(list, DG_PROP_HEIGHT, 300);
  constexpr std::uint32_t kRows = 100000;
  std::vector<std::string> rows(kRows);
  std::vector<const char*> ptrs(kRows);
  for (std::uint32_t i = 0; i < kRows; ++i) {
    rows[i] = "Track " + std::to_string(i + 1) + " - 歌曲 " + std::to_string(i + 1);
    ptrs[i] = rows[i].c_str();
  }
  const std::int32_t list_rc = dg_list_set_items(list, ptrs.data(), kRows, 28);

  // [6] window geometry
  heading(app, root, "[6] Resize / move / monitor change");
  label(app, root, "Resize the window, drag it to another monitor (different DPI): scale and sizes update live.");
  dg_node_t* geom = label(app, root, "");

  auto refresh_geom = [&] {
    std::int32_t w = 0, h = 0, x = 0, y = 0;
    float s = 0;
    (void)dg_window_get_size(window, &w, &h);
    (void)dg_window_get_position(window, &x, &y);
    (void)dg_window_get_scale(window, &s);
    std::snprintf(buf, sizeof buf, "size %dx%d logical, pos (%d,%d), scale %.2f", w, h, x, y, static_cast<double>(s));
    text(geom, buf);
  };
  refresh_geom();
  const std::uint32_t fps_timer = dg_timer_add(app, 500, 1);
  auto last = std::chrono::steady_clock::now();
  int frames = 0;
  int art_status_code = 1;  // 1 = pending
  int events_seen = 0;
  const auto start = std::chrono::steady_clock::now();

  for (;;) {
    const std::int32_t n = dg_wait_events(app, verify ? 20 : 1000);
    dg_event ev[64];
    const std::int32_t got = dg_poll_events(app, ev, 64);
    bool real = false;
    for (std::int32_t k = 0; k < got; ++k) {
      ++events_seen;
      switch (ev[k].kind) {
        case DG_EVENT_WINDOW_CLOSED:
          dg_app_destroy(app);
          return 0;
        case DG_EVENT_TIMER:
          if (static_cast<std::uint32_t>(ev[k].x) == fps_timer) {
            const auto now = std::chrono::steady_clock::now();
            const double secs = std::chrono::duration<double>(now - last).count();
            std::snprintf(buf, sizeof buf, "FPS (frames per second while busy): %.1f", frames / secs);
            if (frames > 1) text(fps, buf);
            frames = 0;
            last = now;
            continue;
          }
          break;
        case DG_EVENT_TEXT_CHANGED:
          if (ev[k].node == field) {
            const std::string t = field_text(field);
            text(committed, "committed: " + t + "   (" + std::to_string(t.size()) + " UTF-8 bytes)");
            std::int32_t w = 0, h = 0;
            (void)dg_window_get_size(window, &w, &h);
            text(field_info, "field is at the top of section [2]; window " + std::to_string(w) + "x" + std::to_string(h));
          }
          break;
        case DG_EVENT_IMAGE_LOADED:
          art_status_code = ev[k].x;
          text(art_status, ev[k].x == DG_ERR_OK ? "art: loaded OK (async)" : "art: DECODE FAILED");
          break;
        case DG_EVENT_WINDOW_RESIZED:
        case DG_EVENT_WINDOW_MOVED:
          refresh_geom();
          break;
        default:
          break;
      }
      real = true;
    }
    if (n >= 0 && (real || got == 0)) ++frames;
    if (verify && (art_status_code != 1 || std::chrono::steady_clock::now() - start > std::chrono::seconds(5))) {
      std::printf("scale=%.2f art_rc=%d list_rc=%d art_status=%d events=%d\n", static_cast<double>(scale), art_rc,
                  list_rc, art_status_code, events_seen);
      dg_app_destroy(app);
      return (art_rc == DG_ERR_OK && list_rc == DG_ERR_OK && art_status_code == DG_ERR_OK) ? 0 : 1;
    }
  }
}
