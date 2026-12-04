/*
 * examples/08_platform - what the platform layer gives an app, in plain C11:
 * several windows, a custom (borderless) title bar, HiDPI scale, the
 * clipboard, and file drop.
 *
 *   drawgui_platform            interactive: drop files on the window, use the buttons
 *   drawgui_platform --verify   headless self-check (SDL dummy driver): pushes a
 *                               synthetic drop, clicks "New window" with injected
 *                               input, round-trips the clipboard, closes the second
 *                               window and checks every event
 *
 * Fonts: the system default; DG_FONT_DIR / DG_FONT_FAMILY pick another.
 * DRAWGUI_SCALE=2 forces a HiDPI scale for a preview.
 */

#include <SDL3/SDL.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "drawgui/abi/drawgui.h"

#define MAX_EVENTS 32

typedef struct Ui {
  dg_app_t* app;
  dg_window_t* main_window;
  dg_window_t* second_window; /* NULL while closed */
  dg_node_t* titlebar;
  dg_node_t* info;   /* scale / size */
  dg_node_t* drop;   /* last dropped path */
  dg_node_t* status; /* clipboard / window messages */
  dg_node_t* new_window;
  dg_node_t* copy;
  dg_node_t* paste;
  char last_drop[512];
  int windows_opened;
  int main_closed;
} Ui;

static int g_failures = 0;

static void check(int ok, const char* what) {
  printf("  %s %s\n", ok ? "ok  " : "FAIL", what);
  if (!ok) {
    ++g_failures;
  }
}

static void set_px(dg_node_t* node, const char* prop, float px) {
  dg_value v;
  memset(&v, 0, sizeof v);
  v.size = sizeof v;
  v.type = DG_VALUE_LENGTH;
  v.number = px;
  (void)dg_node_set_prop(node, (uint16_t)dg_prop_by_name(prop), &v);
}

static void set_direction(dg_node_t* node, int column) {
  dg_value v;
  memset(&v, 0, sizeof v);
  v.size = sizeof v;
  v.type = DG_VALUE_ENUM;
  v.bits = column ? 1U : 0U; /* row, column */
  (void)dg_node_set_prop(node, (uint16_t)dg_prop_by_name("direction"), &v);
}

static void set_text(dg_node_t* node, const char* text) {
  (void)dg_node_set_text(node, (uint16_t)dg_prop_by_name("text"), text, (uint32_t)strlen(text));
}

static dg_window_t* open_window(dg_app_t* app, const char* title, int w, int h, int borderless) {
  dg_window_opts opts;
  memset(&opts, 0, sizeof opts);
  opts.size = sizeof opts;
  opts.title = title;
  opts.width = w;
  opts.height = h;
  opts.background_argb = 0xFF202020U;
  opts.resizable = 1;
  opts.flags = borderless ? DG_WINDOW_FLAG_BORDERLESS : 0U;
  return dg_window_create(app, &opts);
}

static dg_node_t* new_root(dg_app_t* app, dg_window_t* window, int w, int h) {
  dg_node_t* root = dg_node_create(app, DG_NODE_TYPE_BOX);
  (void)dg_window_set_root(window, root);
  set_px(root, "width", (float)w);
  set_px(root, "height", (float)h);
  set_direction(root, 1);
  set_px(root, "gap", 10);
  return root;
}

static dg_node_t* add(dg_node_t* parent, int kind, const char* text, float width) {
  dg_node_t* n = dg_create(parent, kind, NULL, NULL, 0);
  if (n == NULL) {
    return NULL;
  }
  if (text != NULL) {
    set_text(n, text);
  }
  if (width > 0) {
    set_px(n, "width", width);
  }
  return n;
}

static void refresh_info(Ui* ui) {
  float scale = 1.0F;
  int32_t w = 0, h = 0;
  (void)dg_window_get_scale(ui->main_window, &scale);
  (void)dg_window_get_size(ui->main_window, &w, &h);
  char buf[128];
  (void)snprintf(buf, sizeof buf, "HiDPI scale %.2f - window %dx%d logical, %dx%d device px", (double)scale,
                 (int)w, (int)h, (int)((float)w * scale), (int)((float)h * scale));
  set_text(ui->info, buf);
}

static void open_second(Ui* ui) {
  if (ui->second_window != NULL) {
    return;
  }
  ui->second_window = open_window(ui->app, "second window", 320, 160, 0);
  if (ui->second_window == NULL) {
    set_text(ui->status, "could not open a second window");
    return;
  }
  dg_node_t* root = new_root(ui->app, ui->second_window, 320, 160);
  set_px(root, "padding_l", 16);
  set_px(root, "padding_t", 16);
  (void)add(root, DG_COMPONENT_TEXT, "A second window of the same app.", 0);
  (void)add(root, DG_COMPONENT_TEXT, "Close it from its own frame.", 0);
  ++ui->windows_opened;
  set_text(ui->status, "second window opened");
}

static void clipboard_get(dg_app_t* app, char* out, size_t cap) {
  uint32_t len = 0;
  out[0] = '\0';
  if (dg_app_get_clipboard_text(app, NULL, 0, &len) != DG_ERR_OK || len == 0) {
    return;
  }
  if (len >= cap) {
    len = (uint32_t)cap - 1U;
  }
  (void)dg_app_get_clipboard_text(app, out, len, NULL);
  out[len] = '\0';
}

static void event_text(dg_app_t* app, const dg_event* e, char* out, size_t cap) {
  uint32_t len = 0;
  out[0] = '\0';
  if (dg_event_get_text(app, e->item_key, 0, NULL, 0, &len) != DG_ERR_OK) {
    return;
  }
  if (len >= cap) {
    len = (uint32_t)cap - 1U;
  }
  (void)dg_event_get_text(app, e->item_key, 0, out, len, NULL);
  out[len] = '\0';
}

static void handle(Ui* ui, const dg_event* e) {
  char buf[600];
  switch (e->kind) {
    case DG_EVENT_WINDOW_CLOSED:
      if (e->window == ui->second_window) {
        ui->second_window = NULL;
        set_text(ui->status, "second window closed");
      } else if (e->window == ui->main_window) {
        ui->main_closed = 1;
      }
      break;
    case DG_EVENT_WINDOW_RESIZED:
      if (e->window == ui->main_window) {
        refresh_info(ui);
      }
      break;
    case DG_EVENT_DROP_FILE:
    case DG_EVENT_DROP_TEXT:
      event_text(ui->app, e, ui->last_drop, sizeof ui->last_drop);
      (void)snprintf(buf, sizeof buf, "dropped: %s", ui->last_drop);
      set_text(ui->drop, buf);
      break;
    case DG_EVENT_ACTIVATE:
      if (e->node == ui->new_window) {
        open_second(ui);
      } else if (e->node == ui->copy) {
        (void)dg_app_set_clipboard_text(ui->app, ui->last_drop[0] != '\0' ? ui->last_drop : "drawgui");
        set_text(ui->status, "copied to the clipboard");
      } else if (e->node == ui->paste) {
        clipboard_get(ui->app, buf + 11, sizeof buf - 11);
        memcpy(buf, "clipboard: ", 11);
        set_text(ui->status, buf);
      }
      break;
    default:
      break;
  }
}

/* Waits up to `ms` and handles every pending event. */
static void pump(Ui* ui, int ms) {
  (void)dg_wait_events(ui->app, ms);
  dg_event events[MAX_EVENTS];
  const int32_t n = dg_poll_events(ui->app, events, MAX_EVENTS);
  for (int32_t k = 0; k < n; ++k) {
    handle(ui, &events[k]);
  }
}

static void push_drop(Uint32 type, const char* data) {
  int count = 0;
  SDL_Window** windows = SDL_GetWindows(&count);
  if (windows == NULL || count == 0) {
    return;
  }
  SDL_Event e;
  memset(&e, 0, sizeof e);
  e.type = type;
  e.drop.windowID = SDL_GetWindowID(windows[0]);
  e.drop.x = 10.0F;
  e.drop.y = 20.0F;
  e.drop.data = data;
  SDL_free(windows);
  (void)SDL_PushEvent(&e);
}

static void click(Ui* ui, dg_node_t* node) {
  int32_t x = 0, y = 0, w = 0, h = 0;
  (void)dg_node_get_rect(node, &x, &y, &w, &h);
  (void)dg_debug_warp_pointer(ui->main_window, x + w / 2, y + h / 2);
  (void)dg_debug_post_pointer_button(ui->main_window, 1, x + w / 2, y + h / 2);
  (void)dg_debug_post_pointer_button(ui->main_window, 0, x + w / 2, y + h / 2);
}

static void verify(Ui* ui) {
  for (int i = 0; i < 5; ++i) {
    pump(ui, 20);
  }
  /* HiDPI: scale is positive and the info line was built from it. */
  float scale = 0.0F;
  check(dg_window_get_scale(ui->main_window, &scale) == DG_ERR_OK && scale > 0.0F, "window scale is positive");

  /* Custom title bar: a live node with a laid-out rect. */
  int32_t x = 0, y = 0, w = 0, h = 0;
  check(ui->titlebar != NULL && dg_node_get_rect(ui->titlebar, &x, &y, &w, &h) == DG_ERR_OK && h > 0,
        "borderless window has a laid-out title bar");

  /* Drop: begin / file / complete reach the app with the path. */
  push_drop(SDL_EVENT_DROP_BEGIN, NULL);
  push_drop(SDL_EVENT_DROP_FILE, "/music/caf\xC3\xA9.flac");
  push_drop(SDL_EVENT_DROP_COMPLETE, NULL);
  for (int i = 0; i < 5; ++i) {
    pump(ui, 20);
  }
  check(strcmp(ui->last_drop, "/music/caf\xC3\xA9.flac") == 0, "dropped file path arrives (UTF-8)");

  /* Clipboard: only a mismatch after a successful write is a failure (a dummy driver may refuse). */
  if (dg_app_set_clipboard_text(ui->app, "verify") == DG_ERR_OK) {
    char got[64];
    clipboard_get(ui->app, got, sizeof got);
    check(strcmp(got, "verify") == 0, "clipboard round-trips");
  } else {
    printf("  skip clipboard (platform refused)\n");
  }

  /* Multi-window: a click opens the second window; closing it delivers WINDOW_CLOSED. */
  click(ui, ui->new_window);
  for (int i = 0; i < 10 && ui->second_window == NULL; ++i) {
    pump(ui, 20);
  }
  check(ui->second_window != NULL && ui->windows_opened == 1, "'New window' opens a second window");
  if (ui->second_window != NULL) {
    (void)dg_window_close(ui->second_window);
    for (int i = 0; i < 10 && ui->second_window != NULL; ++i) {
      pump(ui, 20);
    }
    check(ui->second_window == NULL, "closing the second window delivers WINDOW_CLOSED");
  }
}

int main(int argc, char** argv) {
  const int is_verify = argc > 1 && strcmp(argv[1], "--verify") == 0;
  Ui ui;
  memset(&ui, 0, sizeof ui);

  ui.app = dg_app_create(NULL);
  if (ui.app == NULL) {
    fprintf(stderr, "dg_app_create: %s\n", dg_last_error());
    return 1;
  }
  const char* font_dir = getenv("DG_FONT_DIR");
  const char* font_family = getenv("DG_FONT_FAMILY");
  (void)dg_app_add_font(ui.app, font_dir != NULL ? font_dir : "", font_family != NULL ? font_family : "");

  ui.main_window = open_window(ui.app, "drawgui platform", 560, 300, 1 /* borderless: we draw the frame */);
  if (ui.main_window == NULL) {
    fprintf(stderr, "dg_window_create: %s\n", dg_last_error());
    return 1;
  }
  dg_node_t* root = new_root(ui.app, ui.main_window, 560, 300);
  ui.titlebar = dg_titlebar_create(ui.main_window, root, "drawgui platform", 0, 0);

  dg_node_t* body = add(root, DG_COMPONENT_BOX, NULL, 560);
  set_direction(body, 1);
  set_px(body, "gap", 10);
  set_px(body, "padding_l", 16);
  set_px(body, "padding_t", 8);
  ui.info = add(body, DG_COMPONENT_TEXT, NULL, 0);
  ui.drop = add(body, DG_COMPONENT_TEXT, "drop a file on this window", 0);
  dg_node_t* row = add(body, DG_COMPONENT_BOX, NULL, 0);
  set_direction(row, 0);
  set_px(row, "gap", 8);
  ui.new_window = add(row, DG_COMPONENT_BUTTON, "New window", 130);
  ui.copy = add(row, DG_COMPONENT_BUTTON, "Copy", 90);
  ui.paste = add(row, DG_COMPONENT_BUTTON, "Paste", 90);
  ui.status = add(body, DG_COMPONENT_TEXT, "ready", 0);
  if (ui.titlebar == NULL || ui.status == NULL || ui.paste == NULL) {
    fprintf(stderr, "building the UI failed: %s\n", dg_last_error());
    return 1;
  }
  (void)dg_on(ui.new_window, DG_EVENT_ACTIVATE);
  (void)dg_on(ui.copy, DG_EVENT_ACTIVATE);
  (void)dg_on(ui.paste, DG_EVENT_ACTIVATE);
  refresh_info(&ui);

  if (is_verify) {
    verify(&ui);
    printf(g_failures == 0 ? "platform: ok\n" : "platform: FAILED\n");
  } else {
    while (!ui.main_closed) {
      pump(&ui, 100);
    }
  }
  dg_app_destroy(ui.app);
  return g_failures == 0 ? 0 : 1;
}
