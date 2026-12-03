/*
 * examples/34_c_composition - lazy container (doc/design/redesign.md, dg_lazy_*).
 *
 *   (a) a 100 000-row lazy container whose rows are arbitrary subtrees built by
 *       a synchronous provider: [Checkbox] [Label title + subtitle] [Button],
 *       and a different row type (a section header Label) every 10th row.
 *       Only the visible window exists as nodes; subtrees are recycled by row
 *       type; clicks on a row's controls bubble up carrying the row index.
 *       The poll fallback (no provider: DG_EVENT_ROW_BIND + dg_lazy_row_root())
 *       is selectable with --bench poll;
 *   (b) a Button whose content is an Image + two Labels (no new API: a Button
 *       was already a row container).
 *
 *   drawgui_c_composition                  interactive
 *   drawgui_c_composition --verify         headless oracle (ctest)
 *   drawgui_c_composition --bench provider|poll|list [frames]
 *                                          scroll cost, 100 000 rows
 *   drawgui_c_composition --shot DIR       screenshot(s) into DIR
 *   drawgui_c_composition --vbench [frames] variable heights (32-120 px): scroll cost,
 *                                          anchor jump test, insert/remove/move, slot leak check
 *   drawgui_c_composition --vshot DIR      screenshot of the variable-height list
 *
 * DG_FONT_DIR / DG_FONT_FAMILY pick the font (default: the generated test font).
 */

#define _POSIX_C_SOURCE 200809L
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "drawgui/abi/drawgui.h"

#define ROWS 100000
#define ROW_H 44
#define LIST_W 470
#define LIST_H 440


typedef struct {
  dg_app_t* app;
  dg_window_t* window;
  dg_node_t* root;
  dg_node_t* list;       /* template list (or the plain list in --bench list) */
  dg_node_t* fancy;      /* the button with arbitrary content */
  dg_node_t* status;
  unsigned char checked[ROWS];
  int binds;
  int builds;
  int bind_failures;
  int violation_rc; /* provider tried to touch a node outside its row */
  int violation_ptr_null;
  int violation_done;
  int use_template; /* 1 = poll (ROW_BIND), 2 = provider */
  char last[96];
} Scene;

static int g_failures = 0;


static void check(int ok, const char* what) {
  printf("  %s %s\n", ok ? "ok  " : "FAIL", what);
  if (!ok) {
    ++g_failures;
  }
}

static dg_value value(uint32_t type, float number, uint32_t bits) {
  dg_value v;
  memset(&v, 0, sizeof v);
  v.size = sizeof v;
  v.type = type;
  v.number = number;
  v.bits = bits;
  return v;
}

static void set(dg_node_t* node, uint16_t prop, dg_value v) {
  (void)dg_node_set_prop(node, prop, &v);
}

static void set_len(dg_node_t* node, uint16_t prop, float px) {
  set(node, prop, value(DG_VALUE_LENGTH, px, 0));
}

static void set_text(dg_node_t* node, const char* text) {
  (void)dg_node_set_text(node, DG_PROP_TEXT, text, (uint32_t)strlen(text));
}

static dg_node_t* add(Scene* s, dg_node_t* parent, uint16_t type) {
  dg_node_t* node = dg_node_create(s->app, type);
  (void)dg_node_insert_before(parent, node, NULL);
  return node;
}

static void direction(dg_node_t* node, uint32_t dir) {
  set(node, DG_PROP_DIRECTION, value(DG_VALUE_ENUM, 0, dir));
}

static void align_center(dg_node_t* node) {
  set(node, DG_PROP_ALIGN, value(DG_VALUE_ENUM, 0, DG_ALIGN_CENTER));
}

static double now_us(void) {
  struct timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return ((double)ts.tv_sec * 1e6) + ((double)ts.tv_nsec / 1e3);
}

/* ---- scene ----------------------------------------------------------------- */

/* Row types: 0 = [Checkbox] [Box [Label title, Label subtitle]] [Button Del],
 * 1 = a section header (a single Label) every 10th row. Rows of one type share
 * a subtree shape and are recycled into each other; the handles of a row's
 * controls hang off the row root (user data), so a recycled row is rebound
 * without searching. */
typedef struct {
  dg_node_t* check;
  dg_node_t* title;
  dg_node_t* sub;
  dg_node_t* button;
} RowW;

static int row_type(int row) { return row % 10 == 0 ? 1 : 0; }

static RowW* row_w(dg_node_t* root) {
  uint64_t v = 0;
  (void)dg_node_get_user_data(root, &v);
  return (RowW*)(uintptr_t)v;
}

/* Builds the subtree of `type` under the (empty) row root. */
static void build_row(Scene* s, dg_node_t* root, int type) {
  RowW* w = (RowW*)calloc(1, sizeof *w);
  dg_node_t* texts;
  ++s->builds;
  set_len(root, DG_PROP_HEIGHT, ROW_H); /* rows size themselves; this one is fixed */
  direction(root, DG_DIRECTION_ROW); /* before ALIGN/GAP: it makes the leaf a container */
  align_center(root);
  set(root, DG_PROP_PADDING_L, value(DG_VALUE_FLOAT, 10, 0));
  set(root, DG_PROP_PADDING_R, value(DG_VALUE_FLOAT, 10, 0));
  if (type == 1) {
    w->title = add(s, root, DG_NODE_TYPE_LABEL);
    set_len(w->title, DG_PROP_WIDTH, 300);
    set_len(w->title, DG_PROP_HEIGHT, 22);
    set(w->title, DG_PROP_TEXT_ALIGN, value(DG_VALUE_ENUM, 0, DG_TEXT_ALIGN_LEFT));
    set(w->title, DG_PROP_TEXT_COLOR, value(DG_VALUE_COLOR, 0, 0xFFE0A33AU));
  } else {
    set(root, DG_PROP_GAP, value(DG_VALUE_FLOAT, 10, 0));
    w->check = add(s, root, DG_NODE_TYPE_CHECKBOX);
    texts = add(s, root, DG_NODE_TYPE_BOX);
    direction(texts, DG_DIRECTION_COLUMN);
    set(texts, DG_PROP_GROW, value(DG_VALUE_FLOAT, 1, 0));
    set(texts, DG_PROP_BACKGROUND_COLOR, value(DG_VALUE_COLOR, 0, 0x00000000U));
    set_len(texts, DG_PROP_HEIGHT, 36);
    w->title = add(s, texts, DG_NODE_TYPE_LABEL);
    set_len(w->title, DG_PROP_WIDTH, 260);
    set_len(w->title, DG_PROP_HEIGHT, 20);
    set(w->title, DG_PROP_TEXT_ALIGN, value(DG_VALUE_ENUM, 0, DG_TEXT_ALIGN_LEFT));
    w->sub = add(s, texts, DG_NODE_TYPE_LABEL);
    set_len(w->sub, DG_PROP_WIDTH, 260);
    set_len(w->sub, DG_PROP_HEIGHT, 16);
    set(w->sub, DG_PROP_TEXT_ALIGN, value(DG_VALUE_ENUM, 0, DG_TEXT_ALIGN_LEFT));
    set(w->sub, DG_PROP_FONT_SIZE, value(DG_VALUE_FLOAT, 11, 0));
    set(w->sub, DG_PROP_TEXT_COLOR, value(DG_VALUE_COLOR, 0, 0xFF8A93A3U));
    w->button = add(s, root, DG_NODE_TYPE_BUTTON);
    set_len(w->button, DG_PROP_WIDTH, 56);
    set_len(w->button, DG_PROP_HEIGHT, 28);
    set_text(w->button, "Del");
  }
  (void)dg_node_set_user_data(root, (uint64_t)(uintptr_t)w);
}

/* Fills (or refills) the controls of a built row for model row `row`. */
static void bind_row(Scene* s, dg_node_t* root, int row) {
  char text[64];
  RowW* w = row_w(root);
  if (w == NULL) {
    return;
  }
  if (row_type(row) == 1) {
    snprintf(text, sizeof text, "Section %d", row / 10 + 1);
    set_text(w->title, text);
  } else {
    snprintf(text, sizeof text, "Track %d", row + 1);
    set_text(w->title, text);
    snprintf(text, sizeof text, "artist %d - %d:%02d", row % 97, (row * 7) % 6, (row * 13) % 60);
    set_text(w->sub, text);
    {
      dg_value v = value(DG_VALUE_BOOL, 0, s->checked[row] ? 1U : 0U);
      const int32_t rc = dg_node_set_prop(w->check, DG_PROP_CHECKED, &v);
      if (rc != DG_ERR_OK) {
        ++s->bind_failures;
        if (s->bind_failures == 1) {
          fprintf(stderr, "bind: set checked failed (row %d): %d %s\n", row, (int)rc, dg_last_error());
        }
      }
    }
  }
  ++s->binds;
}

/* The synchronous provider: runs during layout/scroll, before paint.
 * Call 1 (root == NULL) answers the row's type; call 2 builds (built_type -1)
 * or just rebinds a recycled row. */
static int32_t provider_cb(dg_node_t* list, int32_t row, dg_node_t* root, int32_t built_type,
                           void* user) {
  Scene* s = (Scene*)user;
  (void)list;
  if (root == NULL) {
    return row_type(row);
  }
  if (!s->violation_done && s->status != NULL) {
    /* reentrancy rule: a node outside this row must be refused ... */
    s->violation_rc = dg_node_set_text(s->status, DG_PROP_TEXT, "illegal", 7);
    /* ... and a call that cannot carry an error code returns NULL + last error */
    s->violation_ptr_null = dg_window_get_focus(s->window) == NULL &&
                            strstr(dg_last_error(), "REENTRANT") != NULL;
    s->violation_done = 1;
  }
  if (built_type < 0) {
    build_row(s, root, row_type(row));
  }
  bind_row(s, root, row);
  return 0;
}

/* Poll mode: the app fills a row on DG_EVENT_ROW_BIND (all rows are one shape). */
static void poll_bind(Scene* s, int row) {
  int32_t built = -1;
  dg_node_t* root = dg_lazy_row_root(s->list, row, &built);
  if (root == NULL) {
    return;
  }
  if (built < 0) {
    build_row(s, root, 0);
  }
  bind_row(s, root, row);
}

static int react(Scene* s, const dg_event* e) {
  if (getenv("DG_TRACE") != NULL) {
    printf("ev kind %u node %p x %d item %d clicks %d\n", e->kind, (void*)e->node, e->x, e->item, e->clicks);
  }
  switch (e->kind) {
    case DG_EVENT_WINDOW_CLOSED:
      return 0;
    case DG_EVENT_ROW_BIND:
      poll_bind(s, e->x);
      break;
    case DG_EVENT_CLICK: {
      dg_node_t* list = NULL;
      int32_t row = -1;
      if (dg_node_get_row(e->node, &list, &row) == DG_ERR_OK && list == s->list) {
        /* bubbled: which control inside which row */
        dg_node_t* root = dg_lazy_row_root(list, row, NULL);
        RowW* w = root != NULL ? row_w(root) : NULL;
        if (w != NULL && e->node == w->check) {
          s->checked[row] = (unsigned char)dg_node_get_checked(w->check);
          snprintf(s->last, sizeof s->last, "row %d: checkbox -> %d", (int)row, s->checked[row]);
        } else if (w != NULL && e->node == w->button) {
          snprintf(s->last, sizeof s->last, "row %d: Del pressed", (int)row);
        } else {
          snprintf(s->last, sizeof s->last, "row %d: click", (int)row);
        }
        if (s->status != NULL) {
          set_text(s->status, s->last);
        }
      } else if (e->node == s->fancy) {
        snprintf(s->last, sizeof s->last, "fancy button clicked");
        set_text(s->status, s->last);
      }
      break;
    }
    case DG_EVENT_LIST_SELECT:
      snprintf(s->last, sizeof s->last, e->clicks == 2 ? "activated row %d" : "selected row %d",
               (int)e->x);
      if (s->status != NULL) {
        set_text(s->status, s->last);
      }
      break;
    default:
      break;
  }
  return 1;
}

/* Pumps until quiet, reacting to every event (the bind round-trip). */
static int pump(Scene* s, uint32_t kind, dg_event* last) {
  int seen = 0;
  int round;
  for (round = 0; round < 3; ++round) {
    dg_event events[64];
    int32_t n;
    int32_t i;
    (void)dg_wait_events(s->app, 0);
    n = dg_poll_events(s->app, events, 64);
    for (i = 0; i < n; ++i) {
      (void)react(s, &events[i]);
      if (events[i].kind == kind) {
        ++seen;
        if (last != NULL) {
          *last = events[i];
        }
      }
    }
  }
  return seen;
}

static int build(Scene* s, int use_template) {
  dg_window_opts opts;
  dg_node_t* left;
  dg_node_t* right;
  dg_node_t* body;
  dg_node_t* col;
  dg_node_t* img;
  const char* font_dir = getenv("DG_FONT_DIR");
  const char* family = getenv("DG_FONT_FAMILY");
  memset(s, 0, sizeof *s);
  s->use_template = use_template;
  s->app = dg_app_create(NULL);
  if (font_dir == NULL) {
    font_dir = DRAWGUI_C_COMPOSITION_FONT_DIR;
    family = "DgTest Latin";
  } else if (family == NULL) {
    family = "Noto Sans";
  }
  if (s->app == NULL || dg_app_add_font(s->app, font_dir, family) != DG_ERR_OK) {
    fprintf(stderr, "could not start: %s\n", dg_last_error());
    return 0;
  }
  memset(&opts, 0, sizeof opts);
  opts.size = sizeof opts;
  opts.title = "drawgui composition prototype";
  opts.width = 820;
  opts.height = 520;
  opts.background_argb = 0xFF1B1F27U;
  s->window = dg_window_create(s->app, &opts);
  if (s->window == NULL) {
    fprintf(stderr, "could not open a window: %s\n", dg_last_error());
    return 0;
  }
  s->root = dg_node_create(s->app, DG_NODE_TYPE_BOX);
  (void)dg_window_set_root(s->window, s->root);
  set_len(s->root, DG_PROP_WIDTH, 820);
  set_len(s->root, DG_PROP_HEIGHT, 520);
  direction(s->root, DG_DIRECTION_ROW);
  set(s->root, DG_PROP_GAP, value(DG_VALUE_FLOAT, 20, 0));
  set(s->root, DG_PROP_PADDING_L, value(DG_VALUE_FLOAT, 20, 0));
  set(s->root, DG_PROP_PADDING_T, value(DG_VALUE_FLOAT, 20, 0));

  left = add(s, s->root, DG_NODE_TYPE_BOX);
  set_len(left, DG_PROP_WIDTH, LIST_W);
  set_len(left, DG_PROP_HEIGHT, LIST_H);
  set(left, DG_PROP_BACKGROUND_COLOR, value(DG_VALUE_COLOR, 0, 0x00000000U));
  s->list = add(s, left, DG_NODE_TYPE_LIST);
  set_len(s->list, DG_PROP_WIDTH, LIST_W);
  set_len(s->list, DG_PROP_HEIGHT, LIST_H);

  if (use_template) {
    if (dg_lazy_set(s->list, ROW_H, ROWS, use_template == 2 ? provider_cb : NULL, s) !=
        DG_ERR_OK) {
      fprintf(stderr, "dg_lazy_set failed: %s\n", dg_last_error());
      return 0;
    }
  } else {
    static char names[ROWS][24];
    static const char* items[ROWS];
    int i;
    for (i = 0; i < ROWS; ++i) {
      snprintf(names[i], sizeof names[i], "Track %d", i + 1);
      items[i] = names[i];
    }
    (void)dg_list_set_items(s->list, items, ROWS, ROW_H);
  }

  right = add(s, s->root, DG_NODE_TYPE_BOX);
  set_len(right, DG_PROP_WIDTH, 290);
  set_len(right, DG_PROP_HEIGHT, 300);
  direction(right, DG_DIRECTION_COLUMN);
  set(right, DG_PROP_GAP, value(DG_VALUE_FLOAT, 14, 0));
  set(right, DG_PROP_BACKGROUND_COLOR, value(DG_VALUE_COLOR, 0, 0x00000000U));

  /* (b) a button whose content is an image and two text lines */
  s->fancy = add(s, right, DG_NODE_TYPE_BUTTON);
  set_len(s->fancy, DG_PROP_WIDTH, 290);
  set_len(s->fancy, DG_PROP_HEIGHT, 72);
  set(s->fancy, DG_PROP_GAP, value(DG_VALUE_FLOAT, 12, 0));
  set(s->fancy, DG_PROP_JUSTIFY, value(DG_VALUE_ENUM, 0, DG_ALIGN_START));
  set(s->fancy, DG_PROP_PADDING_L, value(DG_VALUE_FLOAT, 12, 0));
  img = add(s, s->fancy, DG_NODE_TYPE_IMAGE);
  set_len(img, DG_PROP_WIDTH, 40);
  set_len(img, DG_PROP_HEIGHT, 40);
  (void)dg_node_set_image_file(img, DRAWGUI_C_COMPOSITION_ICON, 0);
  col = add(s, s->fancy, DG_NODE_TYPE_BOX);
  direction(col, DG_DIRECTION_COLUMN);
  set(col, DG_PROP_BACKGROUND_COLOR, value(DG_VALUE_COLOR, 0, 0x00000000U));
  set_len(col, DG_PROP_WIDTH, 200);
  set_len(col, DG_PROP_HEIGHT, 40);
  body = add(s, col, DG_NODE_TYPE_LABEL);
  set_len(body, DG_PROP_WIDTH, 200);
  set_len(body, DG_PROP_HEIGHT, 22);
  set_text(body, "Now playing");
  body = add(s, col, DG_NODE_TYPE_LABEL);
  set_len(body, DG_PROP_WIDTH, 200);
  set_len(body, DG_PROP_HEIGHT, 16);
  set(body, DG_PROP_FONT_SIZE, value(DG_VALUE_FLOAT, 11, 0));
  set_text(body, "Album - image + two text lines");

  s->status = add(s, right, DG_NODE_TYPE_LABEL);
  set_len(s->status, DG_PROP_WIDTH, 290);
  set_text(s->status, "(click a row control)");
  return 1;
}

/* ---- modes ----------------------------------------------------------------- */

static void click(Scene* s, int x, int y) {
  (void)dg_debug_warp_pointer(s->window, x, y);
  (void)dg_debug_post_pointer_button_ex(s->window, 1, x, y, DG_POINTER_BUTTON_PRIMARY, 0);
  (void)dg_debug_post_pointer_button_ex(s->window, 0, x, y, DG_POINTER_BUTTON_PRIMARY, 0);
}

static void key(Scene* s, const char* name) {
  (void)dg_debug_post_text_field_key(s->window, 1, name, 0);
  (void)dg_debug_post_text_field_key(s->window, 0, name, 0);
}

/* A wheel event reports wherever SDL thinks the cursor is, and SDL applies a warp
 * asynchronously: aim until a probe wheel step really scrolls, then rewind. */
static void aim_wheel(Scene* s) {
  int tries;
  for (tries = 0; tries < 40; ++tries) {
    int32_t ox = 0;
    int32_t oy = 0;
    (void)dg_debug_warp_pointer(s->window, 200, 200);
    (void)pump(s, 0, NULL);
    (void)dg_debug_post_wheel(s->window, 0, -1.0F);
    (void)pump(s, 0, NULL);
    (void)dg_node_get_scroll_offset(s->list, &ox, &oy);
    if (oy > 0) {
      (void)dg_node_scroll_to(s->list, 0, 0, 0);
      (void)pump(s, 0, NULL);
      return;
    }
  }
  fprintf(stderr, "warning: could not aim the pointer over the list\n");
}

static void shot(Scene* s, const char* path) {
  const char* png = dg_debug_capture_png(s->window);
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

/* List frame x range: left padding 20, border 1; rows are ROW_H tall from y = 21. */
#define ROW_Y(r) (21 + ((r) * ROW_H) + (ROW_H / 2))
#define CHECK_X 40
#define BUTTON_X 440

static uint64_t scroll_stale(int mode, int* rc_violation, int* ptr_null);

static int run_verify(void) {
  Scene s;
  dg_event e;
  int base_nodes;
  int before;
  if (!build(&s, 2)) {
    return 1;
  }
  (void)pump(&s, 0, NULL);
  printf("lazy container verify (100 000 rows, 2 row types)\n");
  base_nodes = dg_debug_node_count(s.window);
  check(s.binds >= 8 && s.binds <= 32, "visible rows (only) were bound");
  check(base_nodes < 400, "100 000 rows cost a bounded node count");
  printf("  nodes: %d, binds: %d\n", base_nodes, s.binds);

  click(&s, CHECK_X, ROW_Y(1));
  check(pump(&s, DG_EVENT_CLICK, &e) >= 1 && e.item == 1 && s.checked[1] == 1,
        "a click on a row's Checkbox bubbles: CLICK.item = 1, model updated");
  click(&s, BUTTON_X, ROW_Y(2));
  check(pump(&s, DG_EVENT_CLICK, &e) >= 1 && e.item == 2 && strstr(s.last, "Del") != NULL,
        "a click on a row's Button bubbles: CLICK.item = 2");

  (void)dg_node_focus(s.list);
  key(&s, "Down");
  check(pump(&s, DG_EVENT_LIST_SELECT, &e) == 1 && e.x == 0, "Down selects row 0");
  key(&s, "Down");
  check(pump(&s, DG_EVENT_LIST_SELECT, &e) == 1 && e.x == 1, "Down selects row 1");
  click(&s, CHECK_X, ROW_Y(3));
  (void)pump(&s, 0, NULL);
  key(&s, "Down");
  check(pump(&s, DG_EVENT_LIST_SELECT, &e) == 1 && e.x == 2,
        "keyboard focus stays on the list after pressing a control inside a row");

  /* Enter activates the selected row */
  key(&s, "Enter");
  check(pump(&s, DG_EVENT_LIST_SELECT, &e) == 1 && e.x == 2 && e.clicks == 2,
        "Enter activates the selected row (LIST_SELECT, clicks 2)");

  /* in-row controls are not Tab stops: Tab from the list never lands in a row */
  (void)dg_node_focus(s.list);
  key(&s, "Tab");
  (void)pump(&s, 0, NULL);
  {
    dg_node_t* focus = dg_window_get_focus(s.window);
    dg_node_t* l = NULL;
    int32_t r = -1;
    check(focus != NULL && dg_node_get_row(focus, &l, &r) == DG_ERR_NOT_APPLICABLE,
          "Tab skips the controls inside rows");
  }
  (void)dg_node_focus(s.list);

  before = s.binds;
  aim_wheel(&s);
  (void)dg_debug_post_wheel(s.window, 0, -40.0F);
  (void)pump(&s, 0, NULL);
  check(s.binds > before, "scrolling binds the newly materialised rows");
  check(dg_debug_node_count(s.window) <= base_nodes + 60, "scrolling recycles: node count bounded");

  key(&s, "End");
  (void)pump(&s, DG_EVENT_LIST_SELECT, &e);
  check(e.x == ROWS - 1, "End selects the last of 100 000 rows");
  check(dg_lazy_row_root(s.list, ROWS - 1, NULL) != NULL, "the last row is materialised");
  check(dg_lazy_row_root(s.list, 0, NULL) == NULL, "row 0 is no longer materialised");
  {
    uint64_t nodes = 0;
    (void)dg_lazy_get_stats(s.list, NULL, NULL, NULL, NULL, &nodes, NULL);
    check(nodes > 0 && nodes < 60, "row root pool stays at about one window");
    check(s.builds < 60, "subtrees are recycled by type (builds << binds)");
    printf("  row roots: %d, builds: %d, binds: %d\n", (int)nodes, s.builds, s.binds);
  }

  /* (b) a click on the image/labels inside the fancy button reaches the button */
  click(&s, 20 + LIST_W + 20 + 150, 20 + 36);
  check(pump(&s, DG_EVENT_CLICK, &e) >= 1 && e.node == s.fancy,
        "a click on the Button's own content clicks the Button");

  dg_app_destroy(s.app);

  {
    int violation = 0;
    int s2_ptr_null = 0;
    uint64_t ev = scroll_stale(1, NULL, NULL);
    uint64_t pr = scroll_stale(2, &violation, &s2_ptr_null);
    check(pr == 0, "provider mode: no frame painted with an unbound row");
    check(ev > 0, "event mode (control): frames with unbound rows are painted");
    check(violation == DG_ERR_REENTRANT,
          "provider touching a node outside its row: DG_ERR_REENTRANT");
    check(s2_ptr_null, "pointer-returning call inside a provider: NULL + REENTRANT last error");
  }
  printf(g_failures == 0 ? "PASS\n" : "FAIL\n");
  return g_failures == 0 ? 0 : 1;
}

static int cmp_double(const void* a, const void* b) {
  const double x = *(const double*)a;
  const double y = *(const double*)b;
  return (x > y) - (x < y);
}

static long rss_kb(void) {
  FILE* f = fopen("/proc/self/status", "r");
  char line[128];
  long kb = -1;
  if (f == NULL) {
    return -1;
  }
  while (fgets(line, sizeof line, f) != NULL) {
    if (strncmp(line, "VmRSS:", 6) == 0) {
      kb = atol(line + 6);
    }
  }
  fclose(f);
  return kb;
}

static void print_stats(Scene* s) {
  uint64_t frames = 0, stale = 0, calls = 0, events = 0;
  uint64_t row_nodes = 0;
  (void)dg_lazy_get_stats(s->list, &frames, &stale, &calls, &events, &row_nodes, NULL);
  printf("  stats: frames painted %llu, with unbound rows %llu, provider calls %llu, "
         "ROW_BIND events %llu, row roots %llu\n",
         (unsigned long long)frames, (unsigned long long)stale, (unsigned long long)calls,
         (unsigned long long)events, (unsigned long long)row_nodes);
}

/* Fast scroll with `mode` (1 = events, 2 = provider); returns the stale-frame count. */
static uint64_t scroll_stale(int mode, int* rc_violation, int* ptr_null) {
  Scene s;
  uint64_t frames = 0, stale = 0;
  int i;
  if (!build(&s, mode)) {
    return (uint64_t)-1;
  }
  (void)pump(&s, 0, NULL);
  aim_wheel(&s);
  for (i = 0; i < 200; ++i) {
    dg_event events[64];
    int32_t n, k;
    (void)dg_debug_post_wheel(s.window, 0, i < 100 ? -25.0F : 25.0F);
    (void)dg_wait_events(s.app, 0);
    n = dg_poll_events(s.app, events, 64);
    for (k = 0; k < n; ++k) {
      (void)react(&s, &events[k]);
    }
  }
  (void)dg_lazy_get_stats(s.list, &frames, &stale, NULL, NULL, NULL, NULL);
  printf("  %s: 200 fast-scroll steps: %llu frames painted, %llu with unbound rows\n",
         mode == 2 ? "provider" : "events  ", (unsigned long long)frames,
         (unsigned long long)stale);
  if (rc_violation != NULL) {
    *rc_violation = s.violation_rc;
  }
  if (ptr_null != NULL) {
    *ptr_null = s.violation_ptr_null;
  }
  dg_app_destroy(s.app);
  return stale;
}

static int run_bench(int use_template, int frames) {
  const char* step_env = getenv("DG_BENCH_STEP");
  const float step = step_env != NULL ? (float)atof(step_env) : 1.0F;
  Scene s;
  double* t;
  double sum = 0.0;
  int i;
  int nodes;
  if (!build(&s, use_template)) {
    return 1;
  }
  (void)pump(&s, 0, NULL);
  nodes = dg_debug_node_count(s.window);
  t = (double*)malloc(sizeof(double) * (size_t)frames);
  aim_wheel(&s);
  for (i = 0; i < frames; ++i) {
    const double t0 = now_us();
    dg_event events[64];
    int32_t n;
    int32_t k;
    (void)dg_debug_post_wheel(s.window, 0, i < frames / 2 ? -step : step);
    (void)dg_wait_events(s.app, 0);
    n = dg_poll_events(s.app, events, 64);
    for (k = 0; k < n; ++k) {
      (void)react(&s, &events[k]);
    }
    t[i] = now_us() - t0;
    sum += t[i];
  }
  qsort(t, (size_t)frames, sizeof(double), cmp_double);
  printf("%s: %d scroll frames (wheel + pump/paint + app bind), 100000 rows: "
         "avg %.0f us, p50 %.0f, p95 %.0f, max %.0f; nodes %d; binds %d; rss %ld kB\n",
         use_template == 2 ? "lazy-provider" : use_template ? "lazy-poll    " : "plain-LIST   ", frames, sum / frames,
         t[frames / 2], t[(frames * 95) / 100], t[frames - 1], nodes, s.binds, rss_kb());
  free(t);
  if (use_template) {
    print_stats(&s);
  }
  dg_app_destroy(s.app);
  return 0;
}

/* ---- variable-height bench ------------------------------------------------- */

/* Row heights 32..120 px, deterministic per row. The provider sets the root's
 * height on every bind (recycled roots change height); ROW_H is only the estimate. */
static int vh(int row) { return 32 + (int)(((unsigned)row * 2654435761U >> 8) % 89U); }

static int32_t vprovider(dg_node_t* list, int32_t row, dg_node_t* root, int32_t built, void* user) {
  Scene* s = (Scene*)user;
  char text[48];
  dg_node_t* label;
  (void)list;
  if (root == NULL) {
    return 0;
  }
  if (built < 0) {
    label = add(s, root, DG_NODE_TYPE_LABEL);
    set_len(label, DG_PROP_WIDTH, 430);
    set(label, DG_PROP_TEXT_ALIGN, value(DG_VALUE_ENUM, 0, DG_TEXT_ALIGN_LEFT));
    direction(root, DG_DIRECTION_COLUMN);
    set(root, DG_PROP_PADDING_L, value(DG_VALUE_FLOAT, 10, 0));
    set(root, DG_PROP_PADDING_T, value(DG_VALUE_FLOAT, 3, 0));
    (void)dg_node_set_user_data(root, (uint64_t)(uintptr_t)label);
  } else {
    uint64_t v = 0;
    (void)dg_node_get_user_data(root, &v);
    label = (dg_node_t*)(uintptr_t)v;
  }
  set_len(root, DG_PROP_HEIGHT, (float)vh(row));
  /* a row's own fill belongs to the list (selection): tint a child that fills the row */
  set_len(label, DG_PROP_HEIGHT, (float)vh(row) - 6.0F);
  set(label, DG_PROP_BACKGROUND_COLOR,
      value(DG_VALUE_COLOR, 0, row % 2 == 0 ? 0xFF2A3A55U : 0xFF3A4A66U));
  snprintf(text, sizeof text, "Row %d  (h=%d)", row, vh(row));
  set_text(label, text);
  ++s->binds;
  return 0;
}

/* The y of row `row` inside the window, read from its root's layout bounds
 * (absolute "bounds" in dg_dump_layout_tree). -1 when not materialised. */
static int row_screen_y(Scene* s, int row) {
  dg_node_t* root = dg_lazy_row_root(s->list, row, NULL);
  const char* json = root != NULL ? dg_dump_layout_tree(root) : NULL;
  const char* b = json != NULL ? strstr(json, "\"bounds\"") : NULL;
  int x, y, w, h;
  if (b == NULL || sscanf(b, "\"bounds\":{\"x\":%d,\"y\":%d,\"w\":%d,\"h\":%d", &x, &y, &w, &h) != 4) {
    return -1000000;
  }
  return y;
}

static int first_visible_row(Scene* s, int* screen_y) {
  int32_t ox = 0, oy = 0;
  int row;
  (void)dg_node_get_scroll_offset(s->list, &ox, &oy);
  /* rows are 32..120 px: the row at the viewport top (y = 21) is in this range */
  for (row = oy / 120 > 3 ? oy / 120 - 3 : 0; row <= oy / 32 + 3 && row < ROWS; ++row) {
    const int y = row_screen_y(s, row);
    if (y != -1000000 && y <= 21 && y + vh(row) > 21) {
      *screen_y = y;
      return row;
    }
  }
  return -1;
}

static int run_vbench(int frames) {
  Scene s;
  double* t;
  double sum = 0.0;
  uint64_t fr = 0, stale = 0, slots0 = 0, slots1 = 0, slots2 = 0;
  int i;
  int anchor;
  int y0;
  int y1;
  int jumps = 0;
  int worst = 0;
  if (!build(&s, 2)) {
    return 1;
  }
  (void)dg_lazy_set(s.list, ROW_H, ROWS, vprovider, &s);
  (void)pump(&s, 0, NULL);
  (void)dg_lazy_get_stats(s.list, NULL, NULL, NULL, NULL, NULL, &slots0);
  t = (double*)malloc(sizeof(double) * (size_t)frames);
  aim_wheel(&s);
  for (i = 0; i < frames; ++i) {
    const double t0 = now_us();
    dg_event events[64];
    int32_t n, k;
    (void)dg_debug_post_wheel(s.window, 0, i < frames / 2 ? -1.0F : 1.0F);
    (void)dg_wait_events(s.app, 0);
    n = dg_poll_events(s.app, events, 64);
    for (k = 0; k < n; ++k) {
      (void)react(&s, &events[k]);
    }
    t[i] = now_us() - t0;
    sum += t[i];
  }
  qsort(t, (size_t)frames, sizeof(double), cmp_double);
  (void)dg_lazy_get_stats(s.list, &fr, &stale, NULL, NULL, NULL, &slots1);
  printf("variable-height lazy (rows 32-120 px, estimate %d), %d scroll frames, 100000 rows: "
         "avg %.0f us, p50 %.0f, p95 %.0f, max %.0f; stale frames %llu/%llu; abi slots %llu -> %llu\n",
         ROW_H, frames, sum / frames, t[frames / 2], t[(frames * 95) / 100], t[frames - 1],
         (unsigned long long)stale, (unsigned long long)fr, (unsigned long long)slots0,
         (unsigned long long)slots1);
  free(t);

  /* jump test 1: scroll deep (unmeasured territory) in small steps; the first
   * visible row must not move on screen while the measurements arrive. */
  (void)dg_node_scroll_to(s.list, 0, 40000, 0);
  (void)pump(&s, 0, NULL);
  (void)pump(&s, 0, NULL);
  for (i = 0; i < 40; ++i) {
    anchor = first_visible_row(&s, &y0);
    (void)dg_debug_post_wheel(s.window, 0, 1.0F); /* up: new rows appear ABOVE the anchor */
    (void)pump(&s, 0, NULL);
    y1 = row_screen_y(&s, anchor);
    /* one wheel step scrolls 40 px (y grows by 40); anything else is a jump */
    if (anchor >= 0 && y1 != -1000000 && y1 - y0 != 40) {
      ++jumps;
      worst = y1 - y0;
    }
  }
  printf("  jump test (scroll): %d jumps in 40 steps (worst delta %d)\n", jumps, worst);

  /* jump test 2: insert / remove above the viewport; the anchor row keeps its y */
  jumps = 0;
  anchor = first_visible_row(&s, &y0);
  (void)dg_lazy_insert(s.list, 10, 500);
  (void)pump(&s, 0, NULL);
  y1 = row_screen_y(&s, anchor + 500);
  printf("  insert 500 above: anchor row %d y %d -> (row %d) y %d  %s\n", anchor, y0, anchor + 500,
         y1, y0 == y1 ? "ok" : "JUMP");
  jumps += y0 != y1;
  y0 = y1;
  anchor += 500;
  (void)dg_lazy_remove(s.list, 20, 300);
  (void)pump(&s, 0, NULL);
  y1 = row_screen_y(&s, anchor - 300);
  printf("  remove 300 above: y %d -> %d  %s\n", y0, y1, y0 == y1 ? "ok" : "JUMP");
  jumps += y0 != y1;
  y0 = y1;
  anchor -= 300;
  (void)dg_lazy_move(&*s.list, 30, 50, 5);
  (void)pump(&s, 0, NULL);
  y1 = row_screen_y(&s, anchor);
  printf("  move 50 rows (above, within): y %d -> %d  %s\n", y0, y1, y0 == y1 ? "ok" : "JUMP");
  jumps += y0 != y1;
  /* leak check: scroll through the whole list, count ABI slots before/after */
  for (i = 0; i < 400; ++i) {
    (void)dg_node_scroll_to(s.list, 0, (i * 9973) % 4000000, 0);
    (void)pump(&s, 0, NULL);
  }
  (void)dg_lazy_get_stats(s.list, NULL, NULL, NULL, NULL, NULL, &slots2);
  printf("  abi slots after 400 random jumps: %llu (was %llu): %s\n", (unsigned long long)slots2,
         (unsigned long long)slots0, slots2 <= slots0 + 40 ? "ok" : "LEAK");
  printf(jumps == 0 && stale == 0 ? "PASS\n" : "FAIL\n");
  dg_app_destroy(s.app);
  return jumps == 0 && stale == 0 ? 0 : 1;
}

static int run_vshot(const char* dir) {
  Scene s;
  char path[512];
  if (!build(&s, 2)) {
    return 1;
  }
  (void)dg_lazy_set(s.list, ROW_H, ROWS, vprovider, &s);
  (void)pump(&s, 0, NULL);
  aim_wheel(&s);
  (void)dg_debug_post_wheel(s.window, 0, -30.0F);
  (void)pump(&s, 0, NULL);
  (void)pump(&s, 0, NULL);
  snprintf(path, sizeof path, "%s/vlist-variable-heights.png", dir);
  shot(&s, path);
  dg_app_destroy(s.app);
  return 0;
}

static int run_shot(const char* dir) {
  Scene s;
  char path[512];
  dg_event e;
  if (!build(&s, 2)) {
    return 1;
  }
  (void)pump(&s, 0, NULL);
  snprintf(path, sizeof path, "%s/vlist-initial.png", dir);
  shot(&s, path);
  click(&s, CHECK_X, ROW_Y(1));
  click(&s, CHECK_X, ROW_Y(3));
  (void)pump(&s, DG_EVENT_CLICK, &e);
  (void)dg_node_focus(s.list);
  key(&s, "Down");
  key(&s, "Down");
  key(&s, "Down");
  (void)pump(&s, 0, NULL);
  aim_wheel(&s);
  (void)dg_debug_post_wheel(s.window, 0, -80.0F);
  (void)pump(&s, 0, NULL);
  click(&s, BUTTON_X, ROW_Y(5));
  (void)pump(&s, 0, NULL);
  (void)pump(&s, 0, NULL);
  snprintf(path, sizeof path, "%s/vlist-scrolled.png", dir);
  shot(&s, path);
  dg_app_destroy(s.app);
  return 0;
}

int main(int argc, char** argv) {
  Scene s;
  int running = 1;
  if (argc > 1 && strcmp(argv[1], "--verify") == 0) {
    return run_verify();
  }
  if (argc > 2 && strcmp(argv[1], "--bench") == 0) {
    return run_bench(strcmp(argv[2], "provider") == 0 ? 2 : strcmp(argv[2], "poll") == 0,
                     argc > 3 ? atoi(argv[3]) : 400);
  }
  if (argc > 1 && strcmp(argv[1], "--vbench") == 0) {
    return run_vbench(argc > 2 ? atoi(argv[2]) : 400);
  }
  if (argc > 2 && strcmp(argv[1], "--vshot") == 0) {
    return run_vshot(argv[2]);
  }
  if (argc > 2 && strcmp(argv[1], "--shot") == 0) {
    return run_shot(argv[2]);
  }
  if (!build(&s, 2)) {
    return 1;
  }
  while (running) {
    dg_event events[64];
    int32_t n;
    int32_t i;
    (void)dg_wait_events(s.app, -1);
    n = dg_poll_events(s.app, events, 64);
    for (i = 0; i < n && running; ++i) {
      running = react(&s, &events[i]);
    }
  }
  dg_app_destroy(s.app);
  return 0;
}
