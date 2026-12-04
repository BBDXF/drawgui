/*
 * examples/01_hello_c - the smallest drawgui program, in plain C11: one
 * window, a button, a label, one event.
 *
 *   drawgui_hello_c            interactive
 *   drawgui_hello_c --verify   headless self-check (SDL dummy driver): clicks
 *                              the button with injected pointer input and
 *                              checks the event
 *
 * The unified component API in four calls: dg_create() makes a component by
 * kind, dg_node_set_prop()/dg_node_set_text() configure it, dg_on() subscribes
 * to one of its declared events, dg_wait_events()/dg_poll_events() deliver it.
 * The font is the system default; DG_FONT_DIR / DG_FONT_FAMILY pick another.
 */

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "drawgui/abi/drawgui.h"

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

static void show_count(dg_node_t* label, int clicks) {
  char buf[64];
  (void)snprintf(buf, sizeof buf, "Clicked %d times", clicks);
  set_text(label, buf);
}

static int run_verify(dg_app_t* app, dg_window_t* window, dg_node_t* button, dg_node_t* label) {
  int clicks = 0;
  int failures = 0;
  int32_t x = 0, y = 0, w = 0, h = 0;
  for (int i = 0; i < 5; ++i) {
    (void)dg_wait_events(app, 20); /* let the first frame lay out */
  }
  if (dg_node_get_rect(button, &x, &y, &w, &h) != DG_ERR_OK || w <= 0 || h <= 0) {
    printf("  FAIL button has no layout\n");
    return 1;
  }
  const int32_t cx = x + w / 2, cy = y + h / 2;
  (void)dg_debug_warp_pointer(window, cx, cy);
  (void)dg_debug_post_pointer_button(window, 1, cx, cy);
  (void)dg_debug_post_pointer_button(window, 0, cx, cy);
  for (int i = 0; i < 10 && clicks == 0; ++i) {
    (void)dg_wait_events(app, 20);
    dg_event events[16];
    const int32_t n = dg_poll_events(app, events, 16);
    for (int32_t k = 0; k < n; ++k) {
      if (events[k].kind == DG_EVENT_ACTIVATE && events[k].node == button) {
        show_count(label, ++clicks);
      }
    }
  }
  printf("  %s one activate event from the injected click (got %d)\n", clicks == 1 ? "ok  " : "FAIL", clicks);
  failures += clicks != 1;
  return failures;
}

int main(int argc, char** argv) {
  const int verify = argc > 1 && strcmp(argv[1], "--verify") == 0;

  dg_app_t* app = dg_app_create(NULL);
  if (app == NULL) {
    fprintf(stderr, "dg_app_create: %s\n", dg_last_error());
    return 1;
  }
  const char* font_dir = getenv("DG_FONT_DIR");
  const char* font_family = getenv("DG_FONT_FAMILY");
  (void)dg_app_add_font(app, font_dir != NULL ? font_dir : "", font_family != NULL ? font_family : "");

  dg_window_opts opts;
  memset(&opts, 0, sizeof opts);
  opts.size = sizeof opts;
  opts.title = "drawgui hello (C)";
  opts.width = 360;
  opts.height = 200;
  opts.background_argb = 0xFF202020U;
  opts.resizable = 1;
  dg_window_t* window = dg_window_create(app, &opts);
  if (window == NULL) {
    fprintf(stderr, "dg_window_create: %s\n", dg_last_error());
    return 1;
  }

  dg_node_t* root = dg_node_create(app, DG_NODE_TYPE_BOX);
  (void)dg_window_set_root(window, root);
  set_px(root, "width", 360);
  set_px(root, "height", 200);
  set_direction(root, 1);
  set_px(root, "gap", 12);
  set_px(root, "padding_l", 24);
  set_px(root, "padding_t", 24);

  dg_node_t* label = dg_create(root, DG_COMPONENT_TEXT, NULL, NULL, 0);
  dg_node_t* button = dg_create(root, DG_COMPONENT_BUTTON, NULL, NULL, 0);
  if (label == NULL || button == NULL) {
    fprintf(stderr, "dg_create: %s\n", dg_last_error());
    return 1;
  }
  set_text(button, "Click me");
  set_px(button, "width", 140);
  set_px(button, "height", 40);
  show_count(label, 0);
  (void)dg_on(button, DG_EVENT_ACTIVATE);

  int status = 0;
  if (verify) {
    status = run_verify(app, window, button, label);
    printf(status == 0 ? "hello_c: ok\n" : "hello_c: FAILED\n");
  } else {
    int clicks = 0;
    for (int running = 1; running;) {
      (void)dg_wait_events(app, 100);
      dg_event events[16];
      const int32_t n = dg_poll_events(app, events, 16);
      for (int32_t k = 0; k < n; ++k) {
        if (events[k].kind == DG_EVENT_WINDOW_CLOSED) {
          running = 0;
        } else if (events[k].kind == DG_EVENT_ACTIVATE && events[k].node == button) {
          show_count(label, ++clicks);
        }
      }
    }
  }
  dg_app_destroy(app);
  return status;
}
