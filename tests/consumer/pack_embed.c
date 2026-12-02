/* Consumer of the installed drawgui_add_pack(... EMBED ...): mounts the pack
 * compiled into this exe, reads its manifest and loads a builtin icon. */
#include <drawgui/abi/drawgui.h>

#include <stdio.h>
#include <string.h>

extern const unsigned char pack_embed_pack_data[];
extern const unsigned long pack_embed_pack_size;

int main(void) {
  char buf[256];
  uint32_t len = 0;
  dg_app_t* app;
  int icon;
  if (dg_res_mount_memory(pack_embed_pack_data, (uint32_t)pack_embed_pack_size, 10) <= 0) {
    fprintf(stderr, "mount failed: %s\n", dg_last_error());
    return 1;
  }
  if (dg_res_read(NULL, "manifest.json", buf, sizeof buf - 1, &len) != DG_ERR_OK || len == 0) return 1;
  buf[len < sizeof buf - 1 ? len : sizeof buf - 1] = 0;
  if (strstr(buf, "consumer-pack") == NULL) return 1;
  app = dg_app_create(NULL);
  if (!app) return 1;
  icon = dg_app_load_icon(app, "settings", "regular", 0);
  dg_app_destroy(app);
  if (icon <= 0) return 1;
  printf("pack_embed OK\n");
  return 0;
}
