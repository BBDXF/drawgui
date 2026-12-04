// examples/43_js_popup - text field, text area, tree, grid and an open popup (the M8 popup layer).
//
//   drawgui_qjs examples/43_js_popup/main.js
//   DG_SHOT=/tmp/dir drawgui_qjs examples/43_js_popup/main.js   -> writes popup.png and exits
//
// DG_FONT_DIR / DG_FONT_FAMILY pick the font (default: the system fonts, a few common families).
import * as ui from "drawgui";
import { dg, host } from "drawgui";

const SHOT = ui.env("DG_SHOT");
const dir = ui.env("DG_FONT_DIR");
const forced = ui.env("DG_FONT_FAMILY");
const app = ui.createApp();
if (dir || forced) {
  const families = forced ? [forced] : ["Adwaita Sans", "Noto Sans", "DejaVu Sans"];
  let found = false;
  for (const f of families) if (dg.dg_app_add_font(app, dir ?? "/usr/share/fonts", f) === 0) { found = true; break; }
  if (!found) console.log("warning: no font family found");
} else {
  for (const f of ["Noto Sans", "DejaVu Sans", "Segoe UI", "Arial"]) if (dg.dg_app_add_font(app, "/usr/share/fonts", f) === 0) break;
}
const window = ui.createWindow(app, { title: "drawgui popup layer", width: 720, height: 520, background: 0xff1e1e1e });
const root = dg.dg_node_create(app, dg.constants.DG_NODE_TYPE_BOX);
dg.dg_window_set_root(window, root);
ui.setProp(root, "direction", "column");
ui.setProp(root, "width", 720); ui.setProp(root, "height", 520);
ui.setProp(root, "padding_l", 16); ui.setProp(root, "padding_r", 16); ui.setProp(root, "padding_t", 16); ui.setProp(root, "padding_b", 16);
ui.setProp(root, "gap", 10);

const field = ui.create(root, "text_field", { width: 400, height: 32 });
ui.set(field, "placeholder", "Search...");
dg.dg_node_set_text(field, dg.constants.DG_PROP_TEXT, "hello popup");

const row = ui.create(root, "box", { direction: "row", gap: 12, width: 688, height: 170 });
const area = ui.create(row, "text_area", { width: 200, height: 150 });
dg.dg_node_set_text(area, dg.constants.DG_PROP_TEXT, "A text area:\nfirst line\nsecond line");

const m = ui.model({ columns: [{ name: "name" }], tree: true });
m.addMany([
  { key: 1, name: "src" }, { key: 2, name: "app", parent: 1 }, { key: 3, name: "abi", parent: 1 },
  { key: 4, name: "tests" }, { key: 5, name: "unit", parent: 4 }, { key: 6, name: "docs" },
]);
const tree = ui.tree(row, { model: m, width: 180, height: 150, expanded: [1] });

const gm = ui.model({ columns: [{ name: "name" }] });
gm.addMany(Array.from({ length: 24 }, (_, i) => ({ key: i + 1, name: `Cell ${i + 1}` })));
const grid = ui.grid(row, { model: gm, width: 260, height: 150, minWidth: 80, cellHeight: 40, gap: 4 });

const open = ui.button(root, { text: "Open menu" });
ui.setProp(open, "width", 120);
ui.setProp(open, "align_self", "start");

// The popup: anchored under the button, hosting a few buttons.
const pop = ui.popup(root, {
  anchor: open, placement: "bottom-start", offset: 4,
  onClose: (e) => console.log("popup closed, reason", e.index),
});
for (const t of ["Cut", "Copy", "Paste"]) ui.setProp(ui.button(pop, { text: t }), "width", 120);

ui.on(window, "window_closed", () => ui.quit(0));
ui.listen(open, "activate", () => (ui.get(pop, "open") ? ui.popupClose(pop) : ui.popupOpen(pop)));
ui.run(app);

if (SHOT) {
  (async () => {
    await ui.sleep(150);
    ui.popupOpen(pop);
    await ui.sleep(300);
    if (ui.env('DG_DEBUG')) console.log('open', ui.get(pop, 'open'), JSON.stringify(dg.dg_node_get_rect(pop)), JSON.stringify(dg.dg_node_get_rect(open)));
    const png = dg.dg_debug_capture_png(window);
    if (png) host.write_file(`${SHOT}/popup.png`, png);
    console.log(`screenshot ${SHOT}/popup.png`);
    ui.quit(0);
  })();
}
