/* Pure C99 smoke test for the SHARED library (libdrawgui.so / drawgui.dll).
 * Links only drawgui::drawgui_shared and uses only the C ABI. Meant to run
 * headless (SDL_VIDEODRIVER=dummy). Also reused by tests/consumer, which
 * builds it against an installed tree via find_package(drawgui). */
#include <drawgui/abi/drawgui.h>

#include <stdio.h>
#include <string.h>

#define CHECK(cond)                                                       \
  do {                                                                    \
    if (!(cond)) {                                                        \
      fprintf(stderr, "FAIL %s:%d: %s (last error: %s)\n", __FILE__,      \
              __LINE__, #cond, dg_last_error());                          \
      return 1;                                                           \
    }                                                                     \
  } while (0)

int main(void) {
  dg_app_t* app = NULL;
  dg_window_t* window = NULL;
  dg_node_t* button = NULL;
  dg_window_opts opts;
  dg_event events[8];

  CHECK(dg_abi_version() ==
        (((uint32_t)DG_ABI_VERSION_MAJOR << 16) | (uint32_t)DG_ABI_VERSION_MINOR));

  app = dg_app_create(NULL);
  CHECK(app != NULL);

  memset(&opts, 0, sizeof(opts));
  opts.size = (uint32_t)sizeof(opts);
  opts.title = "shared smoke";
  opts.width = 200;
  opts.height = 120;
  opts.background_argb = 0xFF101820U;
  window = dg_window_create(app, &opts);
  CHECK(window != NULL);

  button = dg_node_create(app, DG_NODE_TYPE_BUTTON);
  CHECK(button != NULL);
  CHECK(dg_window_set_root(window, button) == DG_ERR_OK);
  CHECK(dg_poll_events(app, events, 8) >= 0);

  dg_app_destroy(app);
  printf("drawgui shared smoke OK (abi %u)\n", (unsigned)dg_abi_version());
  return 0;
}
