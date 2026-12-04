// examples/06_popups - the popup layer and what is built on it: dropdown, menu + menubar (with submenus),
// context menu, dialog, tooltip and tabs. All C++ components; this file is only wiring.
//
//   drawgui_qjs examples/06_popups/main.js
//   drawgui_qjs --verify examples/06_popups/main.js       (DG_VERIFY=1: injected input, exits 0/1)
//   DG_SHOT=/tmp/dir drawgui_qjs examples/06_popups/main.js   writes popups.png (menu + submenu open) and exits
//
// The font is the system default (DG_FONT_DIR / DG_FONT_FAMILY pick another).
import * as ui from "drawgui";
import { dg, host } from "drawgui";

const VERIFY = ui.env("DG_VERIFY") === "1";
const SHOT = ui.env("DG_SHOT");
const app = ui.createApp();
const window = ui.createWindow(app, { title: "drawgui popups", width: 720, height: 520, background: 0xff202020 });
const root = dg.dg_node_create(app, dg.constants.DG_NODE_TYPE_BOX);
dg.dg_window_set_root(window, root);
for (const [k, v] of Object.entries({ direction: "column", width: 720, height: 520, gap: 10 })) ui.setProp(root, k, v);

const log = [];
let status;
const say = (t) => { log.push(t); status.set("text", t); };

// Menubar: top-level items are the titles, their children the menus (submenus nest further).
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
  onActivate: (e) => { say(`menu item ${e.key}`); if (e.key === 5) dlg.open(); },
});

const body = ui.box(root, { direction: "column", gap: 10, padding_l: 16, padding_r: 16, width: 720, height: 400 });
body.set("grow", 1);
const row = ui.box(body, { direction: "row", gap: 12, align: "center", width: 688, height: 40 });
const dd = ui.dropdown(row, { items: ["Small", "Medium", "Large", "Extra large"], selected: 2, placeholder: "Size", width: 180, onSelect: (e) => say(`size -> key ${e.key}`) });
const ctxBtn = ui.button(row, { text: "Context menu", width: 150, height: 34 });
const ctx = ui.menu(row, { items: [{ key: 51, text: "Copy", shortcut: "Ctrl+C" }, { key: 52, text: "Paste" }], onActivate: (e) => say(`context ${e.key}`), onClose: () => say("context menu closed") });
ctxBtn.on("activate", () => { const r = dg.dg_node_get_rect(ctxBtn.handle); ctx.open(r.x, r.y + r.h + 2); });
const askBtn = ui.button(row, { text: "Ask...", width: 90, height: 34 });
askBtn.set("tooltip", "Opens a modal dialog");
const dlg = ui.dialog(root, { title: "Quit?", body: "Unsaved changes will be lost.", buttons: [[1, "Cancel"], [2, "Quit"]], onActivate: (e) => { say(`dialog -> ${e.key}`); if (e.key === 2 && !VERIFY) ui.quit(0); } });
askBtn.on("activate", () => dlg.open());

const tabs = ui.tabs(body, { items: [[1, "Editors"], [2, "Data"]], onSelect: (e) => say(`tab ${e.key}`) });
tabs.set("grow", 1);
const p1 = tabs.part("panel:1"), p2 = tabs.part("panel:2");
ui.setProp(p1, "gap", 8); ui.setProp(p1, "padding_t", 8);
ui.textField(p1, { width: 400, height: 32, placeholder: "Search..." });
ui.textArea(p1, { width: 400, height: 90 }).set("text", "A text area\nin the first tab");
ui.setProp(p2, "direction", "row"); ui.setProp(p2, "gap", 12); ui.setProp(p2, "padding_t", 8);
const tm = ui.model({ columns: [{ name: "name" }], tree: true });
tm.addMany([{ key: 1, name: "src" }, { key: 2, name: "app", parent: 1 }, { key: 3, name: "abi", parent: 1 }, { key: 4, name: "tests" }]);
ui.tree(p2, { model: tm, width: 180, height: 140, expanded: [1] });
ui.list(p2, { items: ["alpha", "beta", "gamma"], width: 160, height: 140 });

status = ui.text(root, { width: "auto", height: "auto", text: "ready", padding_l: 16 });
ui.on(window, "window_closed", () => ui.quit(0));
ui.run(app);

const click = (n) => {
  const r = dg.dg_node_get_rect(n.handle);
  const x = r.x + (r.w >> 1), y = r.y + (r.h >> 1);
  dg.dg_debug_warp_pointer(window, x, y);
  dg.dg_debug_post_pointer_button(window, 1, x, y);
  dg.dg_debug_post_pointer_button(window, 0, x, y);
};
const hash = () => new Uint8Array(dg.dg_debug_capture_png(window)).reduce((h, b) => (h * 31 + b) >>> 0, 7);

async function verify() {
  const fail = (m) => { console.log("VERIFY FAIL: " + m); ui.quit(1); throw new Error(m); };
  const expect = (c, m) => c || fail(m);
  setTimeout(() => fail("watchdog"), 30000);
  await ui.sleep(150);

  // dropdown: select by key emits SELECT; the popup opens and closes by method
  dd.select(3);
  await ui.sleep(60);
  expect(log.includes("size -> key 3") && dd.get("selected") === 3, "dropdown select by key");
  dd.call("open");
  await ui.sleep(80);
  expect(dd.get("open") === true, "dropdown popup open");
  dd.call("close");
  await ui.sleep(60);
  expect(dd.get("open") === false, "dropdown popup closed");

  // menubar: open a menu, activate an item with the keyboard-free pointer path
  bar.call("open", 0);
  await ui.sleep(80);
  expect(bar.part("item:1") !== null, "File menu items exist");
  const r = dg.dg_node_get_rect(bar.part("item:1").handle);
  dg.dg_debug_warp_pointer(window, r.x + 20, r.y + (r.h >> 1));
  dg.dg_debug_post_pointer_button(window, 1, r.x + 20, r.y + (r.h >> 1));
  dg.dg_debug_post_pointer_button(window, 0, r.x + 20, r.y + (r.h >> 1));
  await ui.sleep(100);
  expect(log.includes("menu item 1"), `menu item activated (log: ${log.slice(-3).join(" | ")})`);

  // context menu: open, close, CLOSE event
  ctx.open(300, 120);
  await ui.sleep(80);
  expect(ctx.get("open") === true, "context menu open");
  ctx.close();
  await ui.sleep(60);
  expect(log.includes("context menu closed"), "context menu CLOSE event");

  // dialog: modal; Escape cancels, a button click reports its key
  click(askBtn);
  await ui.sleep(100);
  expect(dlg.get("open") === true, "dialog opened by the button");
  dg.dg_debug_post_key(window, 1, "Escape"); dg.dg_debug_post_key(window, 0, "Escape");
  await ui.sleep(100);
  expect(dlg.get("open") === false, "Escape closes the dialog");
  dlg.open();
  await ui.sleep(80);
  expect(dlg.part("button:1") !== null, "dialog has button parts");
  click(dlg.part("button:1")); // parts are numbered by position: button:1 = [2, "Quit"]
  await ui.sleep(100);
  expect(log.includes("dialog -> 2"), "dialog button reports its key");

  // tooltip: hovering a node with a TOOLTIP prop repaints (a tooltip popup appears after the delay)
  const base = hash();
  const rb = dg.dg_node_get_rect(askBtn.handle);
  dg.dg_debug_warp_pointer(window, rb.x + 4, rb.y + 4);
  dg.dg_debug_warp_pointer(window, rb.x + 8, rb.y + 8);
  await ui.sleep(900);
  expect(hash() !== base, "tooltip shows after hovering");

  // tabs: select by key
  tabs.select(2);
  await ui.sleep(80);
  expect(tabs.get("selected") === 2 && log.includes("tab 2"), "tabs select");
  console.log("VERIFY OK");
  ui.quit(0);
}
if (VERIFY) verify();
else if (SHOT) (async () => {
  await ui.sleep(250);
  bar.call("open", 0);
  await ui.sleep(250);
  const png = dg.dg_debug_capture_png(window);
  if (png) host.write_file(`${SHOT}/popups.png`, png);
  console.log(`screenshot ${SHOT}/popups.png`);
  ui.quit(0);
})();
