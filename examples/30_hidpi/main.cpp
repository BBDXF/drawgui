// examples/30_hidpi: look at HiDPI by eye.
//
//   drawgui_hidpi                 real display scale
//   drawgui_hidpi --scale 1.5     force the scale (same as DRAWGUI_SCALE=1.5)
//   drawgui_hidpi --verify        headless check (CTest)
//
// The window is 360x200 LOGICAL. At 200% the framebuffer is 720x400 and the
// text and the 1px hairlines stay crisp; the layout does not change. The
// label shows the scale and the logical size.

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

#include "drawgui/abi/drawgui.h"
#include "drawgui/render/prop_ids.generated.h"

namespace {

void set_env(const char* name, const char* val, int) {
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

void set(dg_node_t* node, std::uint16_t prop, const dg_value& v) {
  (void)dg_node_set_prop(node, prop, &v);
}

dg_node_t* add(dg_app_t* app, dg_node_t* parent, std::uint16_t type) {
  dg_node_t* node = dg_node_create(app, type);
  if (node != nullptr) {
    (void)dg_node_insert_before(parent, node, nullptr);
  }
  return node;
}

}  // namespace

int main(int argc, char** argv) {
  bool verify = false;
  for (int i = 1; i < argc; ++i) {
    if (std::strcmp(argv[i], "--verify") == 0) {
      verify = true;
      set_env("SDL_VIDEODRIVER", "dummy", 1);
      set_env("DRAWGUI_SCALE", "2", 1);
    } else if (std::strcmp(argv[i], "--scale") == 0 && i + 1 < argc) {
      set_env("DRAWGUI_SCALE", argv[++i], 1);
    }
  }
  dg_app_t* app = dg_app_create(nullptr);
  if (app == nullptr) {
    std::fprintf(stderr, "dg_app_create failed\n");
    return 1;
  }
  for (const char* family : {"Noto Sans", "DejaVu Sans", "Ubuntu Sans", "Liberation Sans"}) {
    if (dg_app_add_font(app, "/usr/share/fonts", family) == DG_ERR_OK) {
      break;
    }
  }
  dg_window_opts opts{};
  opts.size = sizeof(opts);
  opts.title = "drawgui: hidpi";
  opts.width = 360;
  opts.height = 200;
  opts.background_argb = 0xFFFFFFFFU;
  dg_window_t* window = dg_window_create(app, &opts);
  if (window == nullptr) {
    return 1;
  }
  float scale = 0.0F;
  (void)dg_window_get_scale(window, &scale);

  dg_node_t* root = dg_node_create(app, DG_NODE_TYPE_BOX);
  (void)dg_window_set_root(window, root);
  set(root, DG_PROP_WIDTH, value(DG_VALUE_LENGTH, 360, DG_LENGTH_UNIT_PX));
  set(root, DG_PROP_HEIGHT, value(DG_VALUE_LENGTH, 200, DG_LENGTH_UNIT_PX));
  set(root, DG_PROP_BACKGROUND_COLOR, value(DG_VALUE_COLOR, 0, 0xFFFFFFFFU));
  set(root, DG_PROP_DIRECTION, value(DG_VALUE_ENUM, 0, DG_DIRECTION_COLUMN));
  set(root, DG_PROP_PADDING_L, value(DG_VALUE_FLOAT, 16, 0));
  set(root, DG_PROP_PADDING_T, value(DG_VALUE_FLOAT, 16, 0));
  set(root, DG_PROP_GAP, value(DG_VALUE_FLOAT, 8, 0));

  for (const float size : {12.0F, 16.0F, 24.0F}) {
    dg_node_t* label = add(app, root, DG_NODE_TYPE_LABEL);
    set(label, DG_PROP_WIDTH, value(DG_VALUE_LENGTH, 320, DG_LENGTH_UNIT_PX));
    set(label, DG_PROP_FONT_SIZE, value(DG_VALUE_FLOAT, size, 0));
    set(label, DG_PROP_TEXT_COLOR, value(DG_VALUE_COLOR, 0, 0xFF111111U));
    const std::string text = "scale " + std::to_string(scale) + "  " + std::to_string(size) + "px text";
    (void)dg_node_set_text(label, DG_PROP_TEXT, text.data(), static_cast<std::uint32_t>(text.size()));
  }
  // A 1 logical px hairline: one device pixel at 100%, two at 200%.
  dg_node_t* line = add(app, root, DG_NODE_TYPE_BOX);
  set(line, DG_PROP_WIDTH, value(DG_VALUE_LENGTH, 320, DG_LENGTH_UNIT_PX));
  set(line, DG_PROP_HEIGHT, value(DG_VALUE_LENGTH, 1, DG_LENGTH_UNIT_PX));
  set(line, DG_PROP_BACKGROUND_COLOR, value(DG_VALUE_COLOR, 0, 0xFF000000U));

  if (verify) {
    for (int i = 0; i < 3; ++i) {
      (void)dg_wait_events(app, 5);
    }
    std::int32_t w = 0;
    std::int32_t h = 0;
    (void)dg_window_get_size(window, &w, &h);
    std::printf("scale=%.2f logical=%dx%d\n", static_cast<double>(scale), w, h);
    dg_app_destroy(app);
    return (scale == 2.0F && w == 360 && h == 200) ? 0 : 1;
  }
  for (;;) {
    (void)dg_wait_events(app, 100);
    dg_event events[16];
    const std::int32_t n = dg_poll_events(app, events, 16);
    for (std::int32_t k = 0; k < n; ++k) {
      if (events[k].kind == DG_EVENT_WINDOW_CLOSED) {
        dg_app_destroy(app);
        return 0;
      }
    }
  }
}
