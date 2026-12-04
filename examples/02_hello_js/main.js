// examples/02_hello_js - the smallest drawgui program in JS: one window, a button, a label, one event.
//
//   drawgui_qjs examples/02_hello_js/main.js
//   drawgui_qjs --verify examples/02_hello_js/main.js      (DG_VERIFY=1: injected click, exits 0/1)
//
// Every component is `ui.<kind>(parent, props)` -> Node; node.on(event, fn) subscribes to one of the kind's
// declared events; node.set(...) / node.get(...) read and write props. The font is the system default
// (DG_FONT_DIR / DG_FONT_FAMILY pick another).
import * as ui from "drawgui";
import { dg } from "drawgui";

const app = ui.createApp();
const window = ui.createWindow(app, { title: "drawgui hello (JS)", width: 360, height: 200 });
const root = dg.dg_node_create(app, dg.constants.DG_NODE_TYPE_BOX);
dg.dg_window_set_root(window, root);
ui.setProp(root, "direction", "column");
ui.setProp(root, "width", 360);
ui.setProp(root, "height", 200);
ui.setProp(root, "gap", 12);
ui.setProp(root, "padding_l", 24);
ui.setProp(root, "padding_t", 24);

const label = ui.text(root, { text: "Clicked 0 times" });
const button = ui.button(root, { text: "Click me", width: 140, height: 40 });

let clicks = 0;
button.on("activate", () => label.set("text", `Clicked ${++clicks} times`));
ui.on(window, "window_closed", () => ui.quit(0));
ui.run(app);

// --- self-check (DG_VERIFY=1) -----------------------------------------------------------------------------
if (ui.env("DG_VERIFY") === "1") {
  (async () => {
    const fail = (m) => { console.log("VERIFY FAIL: " + m); ui.quit(1); };
    setTimeout(() => fail("watchdog"), 20000);
    await ui.sleep(100);
    const r = dg.dg_node_get_rect(button.handle);
    const x = r.x + (r.w >> 1), y = r.y + (r.h >> 1);
    dg.dg_debug_warp_pointer(window, x, y);
    dg.dg_debug_post_pointer_button(window, 1, x, y);
    dg.dg_debug_post_pointer_button(window, 0, x, y);
    await ui.sleep(100);
    if (clicks !== 1) return fail(`want 1 click, got ${clicks}`);
    console.log("VERIFY OK");
    ui.quit(0);
  })();
}
