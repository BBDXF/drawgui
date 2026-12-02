/*
 * examples/34_c_composition - EXPERIMENTAL composition prototype
 * (doc/design/composition.md, include/drawgui/abi/drawgui_experimental.h).
 *
 *   (a) a 10 000-row virtual list whose rows are REAL subtrees cloned from one
 *       template: [Checkbox] [Box [Label title, Label subtitle]] [Button];
 *       drawgui materialises only the visible rows, recycles them on scroll and
 *       asks the app to fill each with DG_EVENT_ROW_BIND (poll-based);
 *       clicks on the checkbox / button bubble up carrying the row index;
 *   (b) a Button whose content is an Image + two Labels (no new API: a Button
 *       was already a row container).
 *
 *   drawgui_c_composition                  interactive
 *   drawgui_c_composition --verify         headless oracle (ctest)
 *   drawgui_c_composition --bench vlist|list [frames]
 *                                          scroll cost: template list vs the
 *                                          existing text LIST, 10 000 rows
 *   drawgui_c_composition --shot DIR       screenshot(s) into DIR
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

#define ROWS 10000
#define ROW_H 44
#define LIST_W 470
#define LIST_H 440

/* pre-order index of each cloned descendant of the row template */
enum { C_CHECK = 0, C_TEXTS = 1, C_TITLE = 2, C_SUB = 3, C_BUTTON = 4, C_COUNT = 5 };

typedef struct {
  dg_app_t* app;
  dg_window_t* window;
  dg_node_t* root;
  dg_node_t* list;       /* template list (or the plain list in --bench list) */
  dg_node_t* fancy;      /* the button with arbitrary content */
  dg_node_t* status;
  unsigned char checked[ROWS];
  int binds;
  int violation_rc; /* provider tried to touch a node outside its row */
  int violation_done;
  int use_template;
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

/* The row template: built once, as ordinary nodes, then handed to the list. */
static dg_node_t* build_template(Scene* s, dg_node_t* parent) {
  dg_node_t* row = add(s, parent, DG_NODE_TYPE_BOX);
  dg_node_t* texts;
  dg_node_t* title;
  dg_node_t* sub;
  dg_node_t* button;
  direction(row, DG_DIRECTION_ROW);
  align_center(row);
  set(row, DG_PROP_GAP, value(DG_VALUE_FLOAT, 10, 0));
  set(row, DG_PROP_PADDING_L, value(DG_VALUE_FLOAT, 10, 0));
  set(row, DG_PROP_PADDING_R, value(DG_VALUE_FLOAT, 10, 0));
  (void)add(s, row, DG_NODE_TYPE_CHECKBOX);                       /* 0 */
  texts = add(s, row, DG_NODE_TYPE_BOX);                          /* 1 */
  direction(texts, DG_DIRECTION_COLUMN);
  set(texts, DG_PROP_GROW, value(DG_VALUE_FLOAT, 1, 0));
  set(texts, DG_PROP_BACKGROUND_COLOR, value(DG_VALUE_COLOR, 0, 0x00000000U));
  set_len(texts, DG_PROP_HEIGHT, 36);
  title = add(s, texts, DG_NODE_TYPE_LABEL);                      /* 2 */
  set_len(title, DG_PROP_WIDTH, 260);
  set_len(title, DG_PROP_HEIGHT, 20);
  set(title, DG_PROP_TEXT_ALIGN, value(DG_VALUE_ENUM, 0, DG_TEXT_ALIGN_LEFT));
  sub = add(s, texts, DG_NODE_TYPE_LABEL);                        /* 3 */
  set_len(sub, DG_PROP_WIDTH, 260);
  set_len(sub, DG_PROP_HEIGHT, 16);
  set(sub, DG_PROP_TEXT_ALIGN, value(DG_VALUE_ENUM, 0, DG_TEXT_ALIGN_LEFT));
  set(sub, DG_PROP_FONT_SIZE, value(DG_VALUE_FLOAT, 11, 0));
  set(sub, DG_PROP_TEXT_COLOR, value(DG_VALUE_COLOR, 0, 0xFF8A93A3U));
  button = add(s, row, DG_NODE_TYPE_BUTTON);                      /* 4 */
  set_len(button, DG_PROP_WIDTH, 56);
  set_len(button, DG_PROP_HEIGHT, 28);
  set_text(button, "Del");
  return row;
}

/* What the app does for one ROW_BIND: fill the clones of that row. */
static void bind_row(Scene* s, int row) {
  char text[64];
  dg_node_t* check = dg_list_template_row_child(s->list, row, C_CHECK);
  dg_node_t* title = dg_list_template_row_child(s->list, row, C_TITLE);
  dg_node_t* sub = dg_list_template_row_child(s->list, row, C_SUB);
  if (check == NULL || title == NULL || sub == NULL) {
    return;
  }
  snprintf(text, sizeof text, "Track %d", row + 1);
  set_text(title, text);
  snprintf(text, sizeof text, "artist %d - %d:%02d", row % 97, (row * 7) % 6, (row * 13) % 60);
  set_text(sub, text);
  set(check, DG_PROP_CHECKED, value(DG_VALUE_BOOL, 0, s->checked[row] ? 1U : 0U));
  ++s->binds;
}

/* The synchronous provider: runs during layout/scroll, before paint. */
static void provider_cb(dg_node_t* list, int32_t row, void* user) {
  Scene* s = (Scene*)user;
  (void)list;
  if (!s->violation_done && s->status != NULL) {
    /* reentrancy rule: a node outside this row must be refused */
    s->violation_rc = dg_node_set_text(s->status, DG_PROP_TEXT, "illegal", 7);
    s->violation_done = 1;
  }
  bind_row(s, row);
}

static int react(Scene* s, const dg_event* e) {
  switch (e->kind) {
    case DG_EVENT_WINDOW_CLOSED:
      return 0;
    case DG_EVENT_ROW_BIND:
      bind_row(s, e->x);
      break;
    case DG_EVENT_CLICK: {
      dg_node_t* list = NULL;
      int32_t row = -1;
      if (dg_node_get_row(e->node, &list, &row) == DG_ERR_OK && list == s->list) {
        /* bubbled: which control inside which row */
        dg_node_t* check = dg_list_template_row_child(list, row, C_CHECK);
        dg_node_t* button = dg_list_template_row_child(list, row, C_BUTTON);
        if (e->node == check) {
          s->checked[row] = (unsigned char)dg_node_get_checked(check);
          snprintf(s->last, sizeof s->last, "row %d: checkbox -> %d", (int)row, s->checked[row]);
        } else if (e->node == button) {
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
      snprintf(s->last, sizeof s->last, "selected row %d", (int)e->x);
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
  dg_node_t* tmpl = NULL;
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
    int32_t clones = 0;
    tmpl = build_template(s, left);
    if (dg_list_template_set(s->list, tmpl, ROW_H, ROWS, &clones) != DG_ERR_OK ||
        clones != C_COUNT) {
      fprintf(stderr, "set_template failed: %s (clones %d)\n", dg_last_error(), (int)clones);
      return 0;
    }
    if (use_template == 2 && dg_list_template_set_provider(s->list, provider_cb, s) != DG_ERR_OK) {
      fprintf(stderr, "set_provider failed: %s\n", dg_last_error());
      return 0;
    }
    (void)dg_node_remove(tmpl); /* a snapshot was taken: the template is not needed */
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

static uint64_t scroll_stale(int mode, int* rc_violation);

static int run_verify(void) {
  Scene s;
  dg_event e;
  int base_nodes;
  int before;
  if (!build(&s, 1)) {
    return 1;
  }
  (void)pump(&s, 0, NULL);
  printf("template list verify\n");
  base_nodes = dg_debug_node_count(s.window);
  check(s.binds >= 8 && s.binds <= 32, "visible rows (only) were bound");
  check(base_nodes < 400, "10 000 rows cost a bounded node count");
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

  before = s.binds;
  (void)dg_debug_warp_pointer(s.window, 200, 200);
  (void)dg_debug_post_wheel(s.window, 0, -40.0F);
  (void)pump(&s, 0, NULL);
  check(s.binds > before, "scrolling binds the newly materialised rows");
  check(dg_debug_node_count(s.window) == base_nodes, "scrolling recycles: node count unchanged");

  key(&s, "End");
  (void)pump(&s, DG_EVENT_LIST_SELECT, &e);
  check(e.x == ROWS - 1, "End selects the last of 10 000 rows");
  check(dg_list_template_row_child(s.list, ROWS - 1, C_TITLE) != NULL, "the last row is bound");
  check(dg_list_template_row_child(s.list, 0, C_TITLE) == NULL, "row 0 is no longer materialised");

  /* (b) a click on the image/labels inside the fancy button reaches the button */
  click(&s, 20 + LIST_W + 20 + 150, 20 + 36);
  check(pump(&s, DG_EVENT_CLICK, &e) >= 1 && e.node == s.fancy,
        "a click on the Button's own content clicks the Button");

  dg_app_destroy(s.app);

  {
    int violation = 0;
    uint64_t ev = scroll_stale(1, NULL);
    uint64_t pr = scroll_stale(2, &violation);
    check(pr == 0, "provider mode: no frame painted with an unbound row");
    check(ev > 0, "event mode (control): frames with unbound rows are painted");
    check(violation == DG_ERR_REENTRANT || violation == DG_ERR_INVALID_HANDLE,
          "provider touching a node outside its row is refused");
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
  (void)dg_list_template_get_stats(s->list, &frames, &stale, &calls, &events);
  printf("  stats: frames painted %llu, with unbound rows %llu, provider calls %llu, "
         "ROW_BIND events %llu\n",
         (unsigned long long)frames, (unsigned long long)stale, (unsigned long long)calls,
         (unsigned long long)events);
}

/* Fast scroll with `mode` (1 = events, 2 = provider); returns the stale-frame count. */
static uint64_t scroll_stale(int mode, int* rc_violation) {
  Scene s;
  uint64_t frames = 0, stale = 0;
  int i;
  if (!build(&s, mode)) {
    return (uint64_t)-1;
  }
  (void)pump(&s, 0, NULL);
  (void)dg_debug_warp_pointer(s.window, 200, 200);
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
  (void)dg_list_template_get_stats(s.list, &frames, &stale, NULL, NULL);
  printf("  %s: 200 fast-scroll steps: %llu frames painted, %llu with unbound rows\n",
         mode == 2 ? "provider" : "events  ", (unsigned long long)frames,
         (unsigned long long)stale);
  if (rc_violation != NULL) {
    *rc_violation = s.violation_rc;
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
  (void)dg_debug_warp_pointer(s.window, 200, 200);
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
  printf("%s: %d scroll frames (wheel + pump/paint + app bind), 10000 rows: "
         "avg %.0f us, p50 %.0f, p95 %.0f, max %.0f; nodes %d; binds %d; rss %ld kB\n",
         use_template == 2 ? "provider-list" : use_template ? "template-list" : "plain-LIST    ", frames, sum / frames,
         t[frames / 2], t[(frames * 95) / 100], t[frames - 1], nodes, s.binds, rss_kb());
  free(t);
  if (use_template) {
    print_stats(&s);
  }
  dg_app_destroy(s.app);
  return 0;
}

static int run_shot(const char* dir) {
  Scene s;
  char path[512];
  dg_event e;
  if (!build(&s, 1)) {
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
  (void)dg_debug_warp_pointer(s.window, 200, 200);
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
    return run_bench(strcmp(argv[2], "provider") == 0 ? 2 : strcmp(argv[2], "vlist") == 0,
                     argc > 3 ? atoi(argv[3]) : 400);
  }
  if (argc > 2 && strcmp(argv[1], "--shot") == 0) {
    return run_shot(argv[2]);
  }
  if (!build(&s, 1)) {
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
