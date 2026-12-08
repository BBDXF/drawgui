// examples/10_user_files - embedded defaults + user overrides.
//
//   drawgui_qjs examples/10_user_files/main.js
//
// Recommended pattern: load the defaults shipped INSIDE the exe (pack-relative location, resolved through the
// mounted/embedded pack), then the optional user files from the data dir; later loads win. A location that no pack
// has is read as a file-system path, so the same call serves both. Put `user.css` / `user.json` (theme-format token
// JSON) in the working directory (or pass absolute paths) to override.
//
// In a bundled app the pack is embedded: `drawgui_pack bundle --runtime drawgui_qjs --pack pack.dgpack -o app`
// (or dgjs_mount_embedded_pack()); here the dir is mounted by hand so the example runs from a checkout.
import * as ui from "drawgui";
import { dg } from "drawgui";

const app = ui.createApp();
dg.dg_res_mount_dir(ui.env("DG_EXAMPLE_PACK") ?? "examples/10_user_files/pack", 0);
const window = ui.createWindow(app, { title: "user files", width: 420, height: 160 });
const root = dg.dg_node_create(app, dg.constants.DG_NODE_TYPE_BOX);
dg.dg_window_set_root(window, root);
ui.setProp(root, "padding_l", 20);
ui.setProp(root, "padding_t", 20);

function loadAll() {
  dg.dg_app_clear_stylesheets(app, ui.STYLE_LAYER.APP); // hot reload: drop, then load again
  dg.dg_app_clear_tokens(app);
  for (const loc of ["style/default.css", "user.css"]) { // embedded default first, user override last
    if (ui.resExists(app, loc)) ui.loadStyleFile(app, loc);
  }
  if (ui.resExists(app, "user.json")) ui.setTokensFile(app, "user.json");
}
loadAll();
const label = ui.create(root, "text", { text: "Edit user.css and restart (loadAll() reloads)" });
dg.dg_node_set_class(label.handle, "hello");
// the window stays open until closed; drawgui_qjs runs the event loop after the script returns
