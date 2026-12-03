/*
 * drawgui_c_style: Button / Checkbox / Slider on the style layer
 * (doc/design/redesign.md section 4). Only C ABI calls that exist before the
 * style layer, so the same source also builds against the old library for the
 * old-vs-new screenshots.
 *
 *   drawgui_c_style --shot PREFIX     PREFIX-light.png and PREFIX-dark.png
 *
 * DG_FONT_DIR / DG_FONT_FAMILY pick the font.
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "drawgui/abi/drawgui.h"

static dg_value value(uint32_t type, float number, uint32_t bits) {
  dg_value v;
  memset(&v, 0, sizeof v);
  v.size = sizeof v;
  v.type = type;
  v.number = number;
  v.bits = bits;
  return v;
}

static void set(dg_node_t* n, uint16_t prop, dg_value v) { (void)dg_node_set_prop(n, prop, &v); }

static dg_node_t* add(dg_app_t* app, dg_node_t* parent, uint16_t type) {
  dg_node_t* n = dg_node_create(app, type);
  (void)dg_node_insert_before(parent, n, NULL);
  return n;
}

static dg_node_t* row(dg_app_t* app, dg_node_t* parent) {
  dg_node_t* r = add(app, parent, DG_NODE_TYPE_BOX);
  set(r, DG_PROP_DIRECTION, value(DG_VALUE_ENUM, 0, DG_DIRECTION_ROW));
  set(r, DG_PROP_ALIGN, value(DG_VALUE_ENUM, 0, DG_ALIGN_CENTER));
  set(r, DG_PROP_GAP, value(DG_VALUE_FLOAT, 14, 0));
  set(r, DG_PROP_WIDTH, value(DG_VALUE_LENGTH, 380, 0));
  set(r, DG_PROP_HEIGHT, value(DG_VALUE_LENGTH, 36, 0));
  set(r, DG_PROP_BACKGROUND_COLOR, value(DG_VALUE_COLOR, 0, 0));
  return r;
}

static void button(dg_app_t* app, dg_node_t* parent, const char* text, int toggle, int checked,
                   int disabled) {
  dg_node_t* b = add(app, parent, DG_NODE_TYPE_BUTTON);
  (void)dg_node_set_text(b, DG_PROP_TEXT, text, (uint32_t)strlen(text));
  if (toggle) {
    set(b, DG_PROP_CHECKED, value(DG_VALUE_BOOL, 0, (uint32_t)checked));
  }
  if (disabled) {
    set(b, DG_PROP_DISABLED, value(DG_VALUE_BOOL, 0, 1));
  }
}

static void checkbox(dg_app_t* app, dg_node_t* parent, int checked, int disabled) {
  dg_node_t* c = add(app, parent, DG_NODE_TYPE_CHECKBOX);
  if (checked) {
    set(c, DG_PROP_CHECKED, value(DG_VALUE_BOOL, 0, 1));
  }
  if (disabled) {
    set(c, DG_PROP_DISABLED, value(DG_VALUE_BOOL, 0, 1));
  }
}

static void slider(dg_app_t* app, dg_node_t* parent, float v, int disabled) {
  dg_node_t* s = add(app, parent, DG_NODE_TYPE_SLIDER);
  set(s, DG_PROP_VALUE, value(DG_VALUE_FLOAT, v, 0));
  if (disabled) {
    set(s, DG_PROP_DISABLED, value(DG_VALUE_BOOL, 0, 1));
  }
}

static void shot(dg_window_t* w, const char* path) {
  const char* png = dg_debug_capture_png(w);
  uint32_t len = dg_debug_capture_png_len();
  FILE* f = fopen(path, "wb");
  if (png != NULL && f != NULL) {
    (void)fwrite(png, 1, len, f);
  }
  if (f != NULL) {
    fclose(f);
  }
  printf("screenshot %s (%u bytes)\n", path, (unsigned)len);
}

static void settle(dg_app_t* app) {
  dg_event ev[16];
  int i;
  for (i = 0; i < 4; ++i) {
    (void)dg_wait_events(app, 0);
    (void)dg_poll_events(app, ev, 16);
  }
}

int main(int argc, char** argv) {
  const char* font_dir = getenv("DG_FONT_DIR");
  const char* family = getenv("DG_FONT_FAMILY");
  dg_app_t* app = dg_app_create(NULL);
  dg_window_opts opts;
  dg_window_t* win;
  dg_node_t* root;
  dg_theme_t* theme;
  char path[1024];
  if (argc < 3 || strcmp(argv[1], "--shot") != 0 || app == NULL) {
    fprintf(stderr, "usage: drawgui_c_style --shot PREFIX\n");
    return 2;
  }
  if (font_dir == NULL || family == NULL ||
      dg_app_add_font(app, font_dir, family) != DG_ERR_OK) {
    fprintf(stderr, "set DG_FONT_DIR / DG_FONT_FAMILY (%s)\n", dg_last_error());
    return 2;
  }
  memset(&opts, 0, sizeof opts);
  opts.size = sizeof opts;
  opts.title = "style";
  opts.width = 420;
  opts.height = 200;
  win = dg_window_create(app, &opts);
  theme = dg_theme_load_pack(app, "fluent2", NULL);
  if (win == NULL || theme == NULL) {
    fprintf(stderr, "no window/theme: %s\n", dg_last_error());
    return 1;
  }
  root = dg_node_create(app, DG_NODE_TYPE_BOX);
  set(root, DG_PROP_WIDTH, value(DG_VALUE_LENGTH, 420, 0));
  set(root, DG_PROP_HEIGHT, value(DG_VALUE_LENGTH, 200, 0));
  set(root, DG_PROP_DIRECTION, value(DG_VALUE_ENUM, 0, DG_DIRECTION_COLUMN));
  set(root, DG_PROP_GAP, value(DG_VALUE_FLOAT, 18, 0));
  set(root, DG_PROP_PADDING_L, value(DG_VALUE_FLOAT, 20, 0));
  set(root, DG_PROP_PADDING_T, value(DG_VALUE_FLOAT, 20, 0));
  (void)dg_window_set_root(win, root);
  {
    dg_node_t* r1 = row(app, root);
    dg_node_t* r2 = row(app, root);
    dg_node_t* r3 = row(app, root);
    button(app, r1, "Primary", 0, 0, 0);
    button(app, r1, "Toggle on", 1, 1, 0);
    button(app, r1, "Toggle off", 1, 0, 0);
    button(app, r1, "Disabled", 0, 0, 1);
    checkbox(app, r2, 0, 0);
    checkbox(app, r2, 1, 0);
    checkbox(app, r2, 0, 1);
    checkbox(app, r2, 1, 1);
    slider(app, r3, 40, 0);
    slider(app, r3, 75, 1);
  }
  (void)dg_app_set_theme(app, theme);
  (void)dg_theme_set_variant(theme, "light");
  (void)dg_app_set_theme(app, theme);
  settle(app);
  snprintf(path, sizeof path, "%s-light.png", argv[2]);
  shot(win, path);
  (void)dg_theme_set_variant(theme, "dark");
  (void)dg_app_set_theme(app, theme);
  settle(app);
  snprintf(path, sizeof path, "%s-dark.png", argv[2]);
  shot(win, path);
  dg_app_destroy(app);
  return 0;
}
