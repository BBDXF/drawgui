/*
 * examples/11_gl_texture - ABI 0.47's GL texture seam: an externally-owned
 * GL texture displayed on an IMAGE node with no CPU-side producer copy.
 *
 *   drawgui_gl_texture            interactive (a real display)
 *   drawgui_gl_texture --verify   self-check
 *
 * Under a real display (DRAWGUI_RENDERER=auto/gpu) the window's backend is
 * GL and the example walks the full path: a 2x2 opaque red GL_TEXTURE_2D is
 * made with raw GL entry points resolved through dg_gl_get_proc_address()
 * (no GL link of its own - the seam's whole point), pushed with
 * dg_node_set_image_gl_texture(), and the centre pixel of the presented
 * frame is read back with glReadPixels() on FBO 0 - R/B-swap and +-8
 * tolerance, the GL presenter's own verify_frame() contract. The node is
 * then removed and the release callback must have fired exactly once.
 *
 * Under SDL's dummy video driver (the CTest example.* entry) the window is
 * the CPU path, so the example verifies that side of the contract instead:
 * dg_window_gl_info() reports CPU/unknown, dg_node_set_image_gl_texture()
 * answers DG_ERR_UNSUPPORTED with the release callback fired, the node is
 * still defined (an rgba push succeeds afterwards), and
 * dg_gl_get_proc_address() is safe to call.
 *
 * Exit codes:
 *
 *   0  everything passed
 *   1  dg_app_create / dg_window_create / node creation failed
 *   2  dg_window_gl_info failed or contradicted the backend it announced
 *   3  the GL entry points or the texture setup failed (GL path)
 *   4  dg_node_set_image_gl_texture refused the push (GL path)
 *   5  the centre-pixel readback did not find the texture's red (GL path)
 *   7  the UI outside the node did not composite over the video layer (GL path)
 *   6  the release callback did not fire exactly once on removal
 *   7  the CPU contract broke (dummy-driver path)
 */

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "drawgui/abi/drawgui.h"

/* The handful of GL entry points the example needs, by name through
 * dg_gl_get_proc_address() - no GL header or library of its own. The GL
 * constants are the core-profile values they resolve to. */
#define GL_TEXTURE_2D 0x0DE1u
#define GL_RGBA 0x1908u
#define GL_UNSIGNED_BYTE 0x1401u
#define GL_RGBA8 0x8058u

typedef void (*PFN_glGenTextures)(int32_t n, uint32_t* textures);
typedef void (*PFN_glBindTexture)(uint32_t target, unsigned int texture);
typedef void (*PFN_glTexImage2D)(uint32_t target, int32_t level, uint32_t internalformat,
                                 int32_t width, int32_t height, int32_t border, uint32_t format,
                                 uint32_t type, const void* pixels);
typedef void (*PFN_glReadPixels)(int32_t x, int32_t y, int32_t width, int32_t height,
                                 uint32_t format, uint32_t type, void* pixels);

/* The release callback's only state: how many times it fired. */
static int g_released = 0;
static void gl_release(void* user) {
  (void)user;
  ++g_released;
}

static void set_px(dg_node_t* node, const char* prop, float px) {
  dg_value v;
  memset(&v, 0, sizeof v);
  v.size = sizeof v;
  v.type = DG_VALUE_LENGTH;
  v.number = px;
  (void)dg_node_set_prop(node, (uint16_t)dg_prop_by_name(prop), &v);
}

static int channel_diff(int a, int b) {
  return a > b ? a - b : b - a;
}

/* ISO C11 forbids an object pointer -> function pointer cast (-Wpedantic),
 * so the resolved addresses are memcpy'd into place. Returns 0 when the name
 * did not resolve. */
static int load_proc(void* dst, size_t size, const char* name) {
  void* addr = dg_gl_get_proc_address(name);
  if (addr == NULL) {
    return 0;
  }
  memcpy(dst, &addr, size);
  return 1;
}

/* The GL path: push the texture, pump, read the centre pixel back. */
static int verify_gl(dg_app_t* app, dg_window_t* window, dg_node_t* image, int width,
                     int height) {
  (void)window;
  /* The GL context only exists (and becomes current) once the window has
   * presented its first frame - the texture setup below needs it. */
  for (int i = 0; i < 5; ++i) {
    (void)dg_wait_events(app, 20);
  }
  PFN_glGenTextures gen_textures;
  PFN_glBindTexture bind_texture;
  PFN_glTexImage2D tex_image_2d;
  PFN_glReadPixels read_pixels;
  if (!load_proc(&gen_textures, sizeof gen_textures, "glGenTextures") ||
      !load_proc(&bind_texture, sizeof bind_texture, "glBindTexture") ||
      !load_proc(&tex_image_2d, sizeof tex_image_2d, "glTexImage2D") ||
      !load_proc(&read_pixels, sizeof read_pixels, "glReadPixels")) {
    printf(
        "  FAIL dg_gl_get_proc_address did not resolve the entry points the example needs\n");
    return 3;
  }

  unsigned int tex = 0;
  gen_textures(1, &tex);
  {
    /* The context must be current for the texture setup to mean anything. */
    typedef const char* (*PFN_glGetString)(uint32_t);
    PFN_glGetString get_string;
    if (load_proc(&get_string, sizeof get_string, "glGetString")) {
      const char* ver = get_string(0x1F02 /* GL_VERSION */);
      printf("  ok   GL context is current (%s)\n", ver != NULL ? ver : "?");
    }
  }
  if (tex == 0) {
    printf("  FAIL glGenTextures handed back name 0\n");
    return 3;
  }
  bind_texture(GL_TEXTURE_2D, tex);
  /* memory row 0: red, green; memory row 1: blue, white */
  const uint8_t red[2 * 2 * 4] = {255, 0, 0, 255, 0, 255, 0, 255,
                                  0, 0, 255, 255, 255, 255, 255, 255};
  tex_image_2d(GL_TEXTURE_2D, 0, GL_RGBA8, 2, 2, 0, GL_RGBA, GL_UNSIGNED_BYTE, red);

  g_released = 0;
  const int32_t pushed =
      dg_node_set_image_gl_texture(image, tex, 2, 2, DG_GL_ORIGIN_TOP_LEFT, gl_release, NULL);
  if (pushed != DG_ERR_OK) {
    printf("  FAIL dg_node_set_image_gl_texture: %s\n", dg_last_error());
    return 4;
  }
  printf("  ok   pushed texture %u (2x2, four colours) onto the IMAGE node\n", tex);

  for (int i = 0; i < 30; ++i) {
    (void)dg_wait_events(app, 20); /* let the first frame present */
  }

  /* The centre pixel of the presented frame: the logical centre scales to
   * the pixel centre under uniform scale, and a full-window red image makes
   * the whole frame red, so any rounding still lands on red. */
  /* Orientation: the texture's memory row 0 (red, green) must land at the TOP
   * of the node for DG_GL_ORIGIN_TOP_LEFT, left to right (a mirrored or flipped
   * video is the visible symptom of getting this wrong). Probes are in GL
   * window coordinates (row 0 = bottom). R/B swap tolerated. */
  {
    static const uint8_t expect[2][2][3] = {
        /* top row:    */ {{255, 0, 0}, {0, 255, 0}},
        /* bottom row: */ {{0, 0, 255}, {255, 255, 255}}};
    const int xs[2] = {width / 8, width * 3 / 8};
    const int ys[2] = {height * 3 / 4, height / 4}; /* top, bottom */
    int ok_all = 1;
    for (int yi = 0; yi < 2; ++yi) {
      for (int xi = 0; xi < 2; ++xi) {
        uint8_t q[4] = {0, 0, 0, 255};
        read_pixels(xs[xi], ys[yi], 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, q);
        const uint8_t* e = expect[yi][xi];
        const int plain = channel_diff(q[0], e[0]) <= 8 && channel_diff(q[1], e[1]) <= 8 &&
                          channel_diff(q[2], e[2]) <= 8;
        const int swapped = channel_diff(q[0], e[2]) <= 8 && channel_diff(q[1], e[1]) <= 8 &&
                            channel_diff(q[2], e[0]) <= 8;
        if (!plain && !swapped) {
          ok_all = 0;
        }
        printf("  %s   %s-%s quadrant (got %d %d %d)\n", (plain || swapped) ? "ok  " : "FAIL",
               yi ? "bottom" : "top", xi ? "right" : "left", q[0], q[1], q[2]);
      }
    }
    if (!ok_all) {
      return 5;
    }
  }

  /* The right half is plain UI (window background 0x202020): the UI frame is
   * drawn over the video layer, and only the image node's own rect is a hole. */
  uint8_t bg[4] = {0, 0, 0, 255};
  read_pixels(width * 3 / 4, height / 2, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, bg);
  const int bg_ok = channel_diff(bg[0], 0x20) <= 8 && channel_diff(bg[1], 0x20) <= 8 &&
                    channel_diff(bg[2], 0x20) <= 8;
  printf("  %s   UI outside the node composites over the video layer (got %d %d %d)\n",
         bg_ok ? "ok  " : "FAIL", bg[0], bg[1], bg[2]);
  if (!bg_ok) {
    return 7;
  }

  dg_node_remove(image);
  if (g_released != 1) {
    printf("  FAIL the release callback fired %d time(s) on removal, expected 1\n", g_released);
    return 6;
  }
  printf("  ok   the release callback fired exactly once on removal\n");
  return 0;
}

/* The CPU contract (the dummy driver's path): unsupported, released, still
 * defined. */
static int verify_cpu(dg_app_t* app, dg_window_t* window, dg_node_t* image) {
  dg_gl_info info;
  memset(&info, 0, sizeof info);
  info.size = (uint32_t)sizeof(dg_gl_info);
  if (dg_window_gl_info(window, &info) != DG_ERR_OK || info.backend != DG_GL_BACKEND_CPU ||
      info.flavor != DG_GL_FLAVOR_UNKNOWN) {
    printf("  FAIL dg_window_gl_info: backend=%u flavor=%u, expected cpu/unknown\n",
           info.backend, info.flavor);
    return 7;
  }
  printf("  ok   dg_window_gl_info: cpu backend, unknown flavor\n");

  g_released = 0;
  if (dg_node_set_image_gl_texture(image, 7, 64, 32, DG_GL_ORIGIN_TOP_LEFT, gl_release, NULL) !=
      DG_ERR_UNSUPPORTED) {
    printf("  FAIL dg_node_set_image_gl_texture: %s, expected DG_ERR_UNSUPPORTED\n",
           dg_last_error());
    return 7;
  }
  if (g_released != 1) {
    printf("  FAIL the failed call's release callback fired %d time(s), expected 1\n",
           g_released);
    return 7;
  }
  printf("  ok   unsupported on a CPU window, release fired once\n");

  /* The node is still defined: the rgba fallback works on it. */
  const uint8_t px[2 * 2 * 4] = {255, 0, 0,   255, 0,   255, 0, 255,
                                 0,   0, 255, 255, 255, 255, 0, 255};
  if (dg_node_set_image_rgba(image, px, 2, 2, 8, DG_PIXEL_FORMAT_RGBA8888) != DG_ERR_OK) {
    printf("  FAIL the rgba fallback was refused after the unsupported GL push\n");
    return 7;
  }
  (void)dg_wait_events(app, 20);
  printf("  ok   the node stayed defined (rgba fallback pushed)\n");

  /* The resolver is safe to call under the dummy driver. */
  (void)dg_gl_get_proc_address("dg_test_no_such_gl_entry_point");
  printf("  ok   dg_gl_get_proc_address is safe without a GL context\n");
  return 0;
}

int main(int argc, char** argv) {
  const int verify = argc > 1 && strcmp(argv[1], "--verify") == 0;

  dg_app_t* app = dg_app_create(NULL);
  if (app == NULL) {
    fprintf(stderr, "dg_app_create: %s\n", dg_last_error());
    return 1;
  }

  dg_window_opts opts;
  memset(&opts, 0, sizeof opts);
  opts.size = sizeof opts;
  opts.title = "drawgui gl texture";
  opts.width = 320;
  opts.height = 240;
  opts.background_argb = 0xFF202020U;
  dg_window_t* window = dg_window_create(app, &opts);
  if (window == NULL) {
    fprintf(stderr, "dg_window_create: %s\n", dg_last_error());
    return 1;
  }

  dg_node_t* root = dg_node_create(app, DG_NODE_TYPE_BOX);
  if (root == NULL) {
    return 1;
  }
  (void)dg_window_set_root(window, root);
  set_px(root, "width", 320);
  set_px(root, "height", 240);

  dg_node_t* image = dg_node_create(app, DG_NODE_TYPE_IMAGE);
  if (image == NULL) {
    return 1;
  }
  (void)dg_node_insert_before(root, image, NULL);
  set_px(image, "width", 160); /* left half only: the right half stays plain UI */
  set_px(image, "height", 240);

  dg_gl_info info;
  memset(&info, 0, sizeof info);
  info.size = (uint32_t)sizeof(dg_gl_info);
  if (dg_window_gl_info(window, &info) != DG_ERR_OK) {
    fprintf(stderr, "dg_window_gl_info: %s\n", dg_last_error());
    return 2;
  }
  printf("gl_texture: backend=%u flavor=%u\n", info.backend, info.flavor);

  int status = 0;
  if (verify) {
    status = info.backend == DG_GL_BACKEND_GL ? verify_gl(app, window, image, 320, 240)
                                              : verify_cpu(app, window, image);
    printf(status == 0 ? "gl_texture: ok\n" : "gl_texture: FAILED (exit %d)\n", status);
  } else {
    /* Interactive: push whatever the backend allows and keep the window up
     * until it closes. */
    if (info.backend == DG_GL_BACKEND_GL) {
      (void)verify_gl(app, window, image, 320, 240);
    } else {
      (void)verify_cpu(app, window, image);
    }
    for (int running = 1; running;) {
      (void)dg_wait_events(app, 100);
      dg_event events[16];
      const int32_t n = dg_poll_events(app, events, 16);
      for (int32_t k = 0; k < n; ++k) {
        if (events[k].kind == DG_EVENT_WINDOW_CLOSED ||
            events[k].kind == DG_EVENT_RENDERER_CHANGED) {
          if (events[k].kind == DG_EVENT_RENDERER_CHANGED) {
            printf("gl_texture: renderer changed - re-push frames through rgba\n");
          } else {
            running = 0;
          }
        }
      }
    }
  }

  dg_app_destroy(app);
  return status;
}