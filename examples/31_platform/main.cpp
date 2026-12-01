// examples/31_platform: drag-and-drop, native file dialogs and the clipboard.
//
//   drawgui_platform            interactive: drop files on the window, press
//                               the buttons (dialogs need xdg-desktop-portal or
//                               zenity on Linux)
//   drawgui_platform --verify   headless check (CTest): injected dialog
//                               result + clipboard round-trip
//
// "Copy" puts the last chosen/dropped path on the clipboard, "Paste" shows the
// clipboard text in the status line.

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "drawgui/abi/drawgui.h"
#include "drawgui/render/prop_ids.generated.h"

namespace {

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

void set_text(dg_node_t* node, const std::string& text) {
  (void)dg_node_set_text(node, DG_PROP_TEXT, text.data(), static_cast<std::uint32_t>(text.size()));
}

dg_node_t* add(dg_app_t* app, dg_node_t* parent, std::uint16_t type, const char* text,
               float width) {
  dg_node_t* node = dg_node_create(app, type);
  (void)dg_node_insert_before(parent, node, nullptr);
  set(node, DG_PROP_WIDTH, value(DG_VALUE_LENGTH, width, DG_LENGTH_UNIT_PX));
  if (type == DG_NODE_TYPE_LABEL) {
    set(node, DG_PROP_TEXT_COLOR, value(DG_VALUE_COLOR, 0, 0xFF111111U));
  }
  if (text != nullptr) {
    set_text(node, text);
  }
  return node;
}

std::string event_text(dg_app_t* app, const dg_event& e, std::uint32_t index) {
  std::uint32_t len = 0;
  if (dg_event_get_text(app, e.item_key, index, nullptr, 0, &len) != DG_ERR_OK) {
    return {};
  }
  std::string out(len, '\0');
  (void)dg_event_get_text(app, e.item_key, index, out.data(), len, nullptr);
  return out;
}

std::string clipboard(dg_app_t* app) {
  std::uint32_t len = 0;
  if (dg_app_get_clipboard_text(app, nullptr, 0, &len) != DG_ERR_OK) {
    return {};
  }
  std::string out(len, '\0');
  (void)dg_app_get_clipboard_text(app, out.data(), len, nullptr);
  return out;
}

struct Ui {
  dg_app_t* app = nullptr;
  dg_window_t* window = nullptr;
  dg_node_t* status = nullptr;
  dg_node_t* list = nullptr;
  std::string last_path;
  std::vector<std::string> batch;

  void handle(const dg_event& e) {
    switch (e.kind) {
      case DG_EVENT_DROP_BEGIN:
        batch.clear();
        set_text(status, "dragging...");
        break;
      case DG_EVENT_DROP_FILE:
      case DG_EVENT_DROP_TEXT:
        batch.push_back(event_text(app, e, 0));
        break;
      case DG_EVENT_DROP_COMPLETE:
        show("dropped", batch);
        break;
      case DG_EVENT_FILE_DIALOG: {
        std::vector<std::string> paths;
        for (std::int32_t i = 0; i < e.item; ++i) {
          paths.push_back(event_text(app, e, static_cast<std::uint32_t>(i)));
        }
        if (e.y == DG_FILE_DIALOG_OK) {
          show("chosen", paths);
        } else if (e.y == DG_FILE_DIALOG_CANCELED) {
          set_text(status, "dialog canceled");
        } else {
          set_text(status, "dialog error: " + (paths.empty() ? std::string() : paths[0]));
        }
        break;
      }
      default:
        break;
    }
  }

  void show(const char* what, const std::vector<std::string>& paths) {
    std::string text = std::string(what) + " " + std::to_string(paths.size()) + ":";
    for (const std::string& p : paths) {
      text += "\n" + p;
      last_path = p;
    }
    set_text(list, text);
    set_text(status, what);
  }
};

}  // namespace

int main(int argc, char** argv) {
  bool verify = false;
  for (int i = 1; i < argc; ++i) {
    if (std::strcmp(argv[i], "--verify") == 0) {
      verify = true;
#ifdef _WIN32
      _putenv_s("SDL_VIDEODRIVER", "dummy");
#else
      ::setenv("SDL_VIDEODRIVER", "dummy", 1);
#endif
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
  opts.title = "drawgui: platform";
  opts.width = 520;
  opts.height = 360;
  opts.background_argb = 0xFFFFFFFFU;
  dg_window_t* window = dg_window_create(app, &opts);
  if (window == nullptr) {
    return 1;
  }
  dg_node_t* root = dg_node_create(app, DG_NODE_TYPE_BOX);
  (void)dg_window_set_root(window, root);
  set(root, DG_PROP_WIDTH, value(DG_VALUE_LENGTH, 520, DG_LENGTH_UNIT_PX));
  set(root, DG_PROP_HEIGHT, value(DG_VALUE_LENGTH, 360, DG_LENGTH_UNIT_PX));
  set(root, DG_PROP_DIRECTION, value(DG_VALUE_ENUM, 0, DG_DIRECTION_COLUMN));
  set(root, DG_PROP_PADDING_L, value(DG_VALUE_FLOAT, 16, 0));
  set(root, DG_PROP_PADDING_T, value(DG_VALUE_FLOAT, 16, 0));
  set(root, DG_PROP_GAP, value(DG_VALUE_FLOAT, 8, 0));

  Ui ui;
  ui.app = app;
  ui.window = window;
  add(app, root, DG_NODE_TYPE_LABEL, "Drop files here, or use the buttons", 480);
  dg_node_t* open_file = add(app, root, DG_NODE_TYPE_BUTTON, "Open file(s)...", 200);
  dg_node_t* open_folder = add(app, root, DG_NODE_TYPE_BUTTON, "Open folder...", 200);
  dg_node_t* save_file = add(app, root, DG_NODE_TYPE_BUTTON, "Save as...", 200);
  dg_node_t* copy = add(app, root, DG_NODE_TYPE_BUTTON, "Copy last path", 200);
  dg_node_t* paste = add(app, root, DG_NODE_TYPE_BUTTON, "Show clipboard", 200);
  ui.status = add(app, root, DG_NODE_TYPE_LABEL, "ready", 480);
  ui.list = add(app, root, DG_NODE_TYPE_LABEL, "", 480);

  if (verify) {
    const char* paths[] = {"/tmp/a.mp3", "/tmp/b.flac"};
    bool ok = dg_debug_post_file_dialog_result(app, window, 1, DG_FILE_DIALOG_OK, paths, 2) ==
              DG_ERR_OK;
    bool seen = false;
    for (int i = 0; i < 3 && !seen; ++i) {
      (void)dg_wait_events(app, 5);
      dg_event events[16];
      const std::int32_t n = dg_poll_events(app, events, 16);
      for (std::int32_t k = 0; k < n; ++k) {
        if (events[k].kind == DG_EVENT_FILE_DIALOG && events[k].item == 2 &&
            event_text(app, events[k], 1) == "/tmp/b.flac") {
          seen = true;
        }
      }
    }
    // The dummy driver may refuse the clipboard; only a mismatch after a
    // successful write is a failure.
    if (dg_app_set_clipboard_text(app, "verify") == DG_ERR_OK) {
      ok = ok && clipboard(app) == "verify";
    }
    std::printf("dialog_event=%d ok=%d\n", seen ? 1 : 0, ok ? 1 : 0);
    dg_app_destroy(app);
    return (ok && seen) ? 0 : 1;
  }

  const std::vector<std::string> filter_storage{"Audio|*.mp3;*.flac;*.ogg;*.wav", "All files|*"};
  const char* filters[] = {filter_storage[0].c_str(), filter_storage[1].c_str()};
  for (;;) {
    (void)dg_wait_events(app, 100);
    dg_event events[32];
    const std::int32_t n = dg_poll_events(app, events, 32);
    for (std::int32_t k = 0; k < n; ++k) {
      const dg_event& e = events[k];
      if (e.kind == DG_EVENT_WINDOW_CLOSED) {
        dg_app_destroy(app);
        return 0;
      }
      if (e.kind == DG_EVENT_CLICK) {
        std::uint32_t id = 0;
        if (e.node == open_file) {
          (void)dg_window_show_open_file_dialog(window, filters, 2, 1, nullptr, &id);
        } else if (e.node == open_folder) {
          (void)dg_window_show_open_folder_dialog(window, 0, nullptr, &id);
        } else if (e.node == save_file) {
          (void)dg_window_show_save_file_dialog(window, filters, 2, nullptr, &id);
        } else if (e.node == copy) {
          (void)dg_app_set_clipboard_text(app, ui.last_path.c_str());
        } else if (e.node == paste) {
          set_text(ui.status, "clipboard: " + clipboard(app));
        }
      }
      ui.handle(e);
    }
  }
}
