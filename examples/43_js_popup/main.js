// examples/43_js_popup - the popup layer and the components built on it (M8 + M9): menubar with submenus,
// dropdown, tooltip, dialog, tabs (editors / data) - all C++ components, this file is only wiring.
//
//   drawgui_qjs examples/43_js_popup/main.js
//   DG_SHOT=/tmp/dir drawgui_qjs examples/43_js_popup/main.js   -> writes popup.png (menu + submenu + tooltip open) and exits
//
// Default font: the OS UI font. DG_FONT_DIR / DG_FONT_FAMILY pick a fixed one (deterministic mode).
import * as ui from "drawgui";
import { dg, host } from "drawgui";

const SHOT = ui.env("DG_SHOT");
const app = ui.createApp(); // the OS default UI font (DG_FONT_DIR / DG_FONT_FAMILY override)
const window = ui.createWindow(app, { title: "drawgui overlays", width: 720, height: 520, background: 0xff1e1e1e });
const root = dg.dg_node_create(app, dg.constants.DG_NODE_TYPE_BOX);
dg.dg_window_set_root(window, root);
ui.setProp(root, "direction", "column");
ui.setProp(root, "width", 720); ui.setProp(root, "height", 520);
ui.setProp(root, "gap", 10);

const status = { node: null, set(t) { dg.dg_node_set_text(this.node, dg.constants.DG_PROP_TEXT, t); } };

// Menubar: top-level items are titles, their children the menus (submenus nest further).
const bar = ui.menubar(root, {
  items: [
    { key: 100, text: "File", children: [
      { key: 1, text: "New", shortcut: "Ctrl+N" },
      { key: 2, text: "Open...", shortcut: "Ctrl+O" },
      { key: 3, text: "Recent", children: [{ key: 31, text: "notes.txt" }, { key: 32, text: "todo.md" }] },
      { separator: true },
      { key: 4, text: "Save", shortcut: "Ctrl+S", disabled: true },
      { key: 5, text: "Quit", shortcut: "Ctrl+Q" },
    ] },
    { key: 200, text: "Edit", children: [{ key: 21, text: "Cut" }, { key: 22, text: "Copy" }, { key: 23, text: "Paste" }] },
  ],
  onActivate: (e) => { status.set(`menu item ${e.key}`); if (e.key === 5) dlg && ui.popupOpen(dlg); },
});

const body = ui.create(root, "box", { direction: "column", gap: 10, padding_l: 16, padding_r: 16, width: 720 });
ui.setProp(body, "grow", 1);

const row = ui.create(body, "box", { direction: "row", gap: 12, align: "center" });
const dd = ui.dropdown(row, {
  items: ["Small", "Medium", "Large", "Extra large"], selected: 2, placeholder: "Size", width: 180,
  onChange: (e) => status.set(`size -> key ${e.key}`),
});
const ctx = ui.button(row, { text: "Context menu (right-click here)" });
ui.set(ctx, "tooltip", "Opens the menu at the pointer");
const ask = ui.button(row, { text: "Ask..." });
ui.set(ask, "tooltip", "A modal dialog");
const cm = ui.menu(row, { items: [{ key: 51, text: "Copy", shortcut: "Ctrl+C" }, { key: 52, text: "Paste" }], onActivate: (e) => status.set(`context ${e.key}`) });
ui.listen(ctx, "activate", () => { const r = dg.dg_node_get_rect(ctx); ui.popupOpen(cm, r.x, r.y + r.h + 2); });

const dlg = ui.dialog(root, {
  title: "Quit?", body: "Unsaved changes will be lost.", buttons: [[1, "Cancel"], [2, "Quit"]],
  onActivate: (e) => { status.set(`dialog -> ${e.key}`); if (e.key === 2) ui.quit(0); },
});
ui.listen(ask, "activate", () => ui.popupOpen(dlg));

const tabs = ui.tabs(body, { items: [[1, "Editors"], [2, "Data"]], onSelect: (e) => status.set(`tab ${e.key}`) });
ui.setProp(tabs, "grow", 1);
const p1 = ui.tabPanel(tabs, 1), p2 = ui.tabPanel(tabs, 2);
ui.setProp(p1, "gap", 8); ui.setProp(p1, "padding_t", 8);
const field = ui.create(p1, "text_field", { width: 400, height: 32 });
ui.set(field, "placeholder", "Search...");
const area = ui.create(p1, "text_area", { width: 400, height: 90 });
dg.dg_node_set_text(area, dg.constants.DG_PROP_TEXT, "A text area:\nfirst line\nsecond line");

ui.setProp(p2, "direction", "row"); ui.setProp(p2, "gap", 12); ui.setProp(p2, "padding_t", 8);
const m = ui.model({ columns: [{ name: "name" }], tree: true });
m.addMany([
  { key: 1, name: "src" }, { key: 2, name: "app", parent: 1 }, { key: 3, name: "abi", parent: 1 },
  { key: 4, name: "tests" }, { key: 5, name: "unit", parent: 4 }, { key: 6, name: "docs" },
]);
ui.tree(p2, { model: m, width: 180, height: 140, expanded: [1] });
const gm = ui.model({ columns: [{ name: "name" }] });
gm.addMany(Array.from({ length: 24 }, (_, i) => ({ key: i + 1, name: `Cell ${i + 1}` })));
ui.grid(p2, { model: gm, width: 300, height: 140, minWidth: 80, cellHeight: 40, gap: 4 });

status.node = ui.create(root, "text", {});
ui.setProp(status.node, "padding_l", 16);
status.set("ready");

ui.on(window, "window_closed", () => ui.quit(0));
ui.run(app);

if (SHOT) {
  (async () => {
    await ui.sleep(200);
    ui.popupOpen(bar); // File menu
    await ui.sleep(200);
    const recent = dg.dg_component_part(bar, "item:3");
    const k = recent ? dg.dg_node_get_rect(recent) : null;
    if (k) {
      // open the Recent submenu by pointer hover/press on its row
      dg.dg_debug_warp_pointer(window, k.x + 20, k.y + 10);
      dg.dg_debug_post_pointer_button(window, 1, k.x + 20, k.y + 10);
      dg.dg_debug_post_pointer_button(window, 0, k.x + 20, k.y + 10);
      await ui.sleep(200);
    }
    const png = dg.dg_debug_capture_png(window);
    if (png) host.write_file(`${SHOT}/popup.png`, png);
    console.log(`screenshot ${SHOT}/popup.png`);
    ui.quit(0);
  })();
}
