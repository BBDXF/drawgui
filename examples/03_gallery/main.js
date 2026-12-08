// examples/03_gallery - every built-in component on one page, with light/dark and four themes
// (Fluent 2 builtin, Material 3, Ant, shadcn) switchable at runtime: one live tree, re-resolved in place.
//
//   drawgui_qjs examples/03_gallery/main.js
//   drawgui_qjs --verify examples/03_gallery/main.js         (DG_VERIFY=1: every kind, every theme x variant)
//   DG_SHOT=/tmp/dir drawgui_qjs examples/03_gallery/main.js    writes gallery.png (light, Basics tab) and exits
//
// Presets other than Fluent 2 are theme packages loaded with dg_theme_load_dir() from the themes/ directory next to
// the examples (the source tree's themes/presets/, or the installed share/drawgui/themes/).
// The font is the system default (DG_FONT_DIR / DG_FONT_FAMILY pick another).
import * as ui from "drawgui";
import { dg, host } from "drawgui";

const VERIFY = ui.env("DG_VERIFY") === "1";
const SHOT = ui.env("DG_SHOT");
const THEMES = ["fluent2", "material3", "ant", "shadcn"];

const app = ui.createApp();
const window = ui.createWindow(app, { title: "drawgui gallery", width: 1120, height: 740, background: 0xff202020 });
const root = dg.dg_node_create(app, dg.constants.DG_NODE_TYPE_BOX);
dg.dg_window_set_root(window, root);
const P = (n, o) => Object.entries(o).forEach(([k, v]) => ui.setProp(n, k, v));
P(root, { direction: "column", width: 1120, height: 740, gap: 8 });

// --- themes ------------------------------------------------------------------------------------------------------------
const scriptPath = ui.argv[ui.argv.length - 1] || ".";
const slash = Math.max(scriptPath.lastIndexOf("/"), scriptPath.lastIndexOf("\\"));
const scriptDir = slash < 0 ? "." : slash === 0 ? "/" : scriptPath.slice(0, slash); // bare "main.js" -> "."
const loaded = new Map();
function themeOf(name) {
  if (loaded.has(name)) return loaded.get(name);
  let r = dg.dg_theme_load_pack(app, name); // the builtin pack carries fluent2
  for (const base of [`${scriptDir}/../../themes/presets`, `${scriptDir}/../../themes`]) {
    if (r.value) break;
    r = dg.dg_theme_load_dir(app, `${base}/${name}`);
  }
  if (!r.value) throw new Error(`theme '${name}' not found (${dg.dg_last_error()})`);
  loaded.set(name, r.value);
  return r.value;
}
let current = { name: "fluent2", dark: false };
function applyTheme(name, dark) {
  const t = themeOf(name);
  ui.check(dg.dg_theme_set_variant(t, dark ? "dark" : "light"), "theme variant");
  ui.check(dg.dg_app_set_theme(app, t), "dg_app_set_theme");
  current = { name, dark };
}
applyTheme("fluent2", false); // a theme must be active before a token can be bound
// the page surface follows the theme (token binding), so light/dark and every preset repaint it
ui.check(dg.dg_node_set_prop(root, dg.prop.background_color, { type: dg.constants.DG_VALUE_TOKEN, bits: dg.token["color.surface"] }), "root surface");

// --- menubar + toolbar -------------------------------------------------------------------------------------------------
const kinds = new Set(); // every kind this page creates (the self-check compares it with the registry)
// Nodes size themselves from their content unless a size is given (a box defaults to 240x120).
const make = (kind, parent, props = {}) => {
  kinds.add(kind);
  const fit = ["box", "button", "icon", "dropdown", "text", "checkbox", "switch", "radio"].includes(kind);
  return ui.create(parent, kind, fit ? { width: "auto", height: "auto", ...props } : props);
};

const status = { node: null, say(t) { this.node.set("text", t); } };
const menubar = make("menubar", root, {
  width: "100%",
  items: [
    { key: 100, text: "File", children: [{ key: 1, text: "New", shortcut: "Ctrl+N" }, { key: 2, text: "Open..." }, { separator: true }, { key: 3, text: "Quit", shortcut: "Ctrl+Q" }] },
    { key: 200, text: "View", children: [{ key: 21, text: "Light" }, { key: 22, text: "Dark" }] },
  ],
  onActivate: (e) => {
    if (e.key === 21 || e.key === 22) { applyTheme(current.name, e.key === 22); darkSwitch.set("checked", e.key === 22); }
    status.say(`menu item ${e.key}`);
  },
});
const toolbar = make("box", root, { direction: "row", gap: 12, align: "center", height: 40, padding_l: 12, padding_r: 12 });
make("text", toolbar, { text: "Theme" });
const themeDd = make("dropdown", toolbar, {
  items: THEMES.map((t, i) => [i + 1, t]), selected: 1, width: 160,
  onSelect: (e) => { applyTheme(THEMES[e.key - 1], current.dark); status.say(`theme: ${THEMES[e.key - 1]}`); },
});
const darkSwitch = make("switch", toolbar, { text: "Dark" });
darkSwitch.on("toggle", () => { applyTheme(current.name, darkSwitch.get("checked")); status.say(current.dark ? "dark" : "light"); });
status.node = make("text", toolbar, { text: "ready" });

// --- tabs: Basics | Collections | Overlays | Layout ----------------------------------------------------------
const tabs = make("tabs", root, { items: [[1, "Basics"], [2, "Collections"], [3, "Overlays"], [4, "Layout"]] });
tabs.set("grow", 1);
const panel = (k) => { const p = tabs.part(`panel:${k}`); P(p, { direction: "column", gap: 14, padding_t: 12, padding_l: 12 }); return p; };
const row = (parent, gap = 14) => make("box", parent, { direction: "row", gap, align: "center" });

// Basics
const basics = panel(1);
// A row grid: label column (fixed track) + control column. Gaps are bound to spacing tokens (space.md / space.lg).
const tok = (n, prop, name) => ui.check(dg.dg_node_set_prop(n.handle ?? n, dg.prop[prop], { type: dg.constants.DG_VALUE_TOKEN, bits: dg.token[name] }), `${name} -> ${prop}`);
tok(basics, "gap", "space.lg");
const LABEL_W = 120; // label track shared by every row, so controls line up in one column
const grid = (label, props = {}) => {
  const r = make("box", basics, { direction: "row", align: "center", ...props });
  tok(r, "gap", "space.lg");
  make("text", r, { text: label, width: LABEL_W });
  return r; // controls follow the label in the same row (one gap token for the whole row)
};
const r1 = grid("Buttons");
const addIcon = dg.dg_app_load_icon(app, "add", "regular", 0); // 0 = untinted; the default sheet tints it from the theme
const primary = make("button", r1, { text: "Button", width: 120, height: 36 });
make("button", r1, { text: "Disabled", width: 120, height: 36, disabled: true });
make("button", r1, { text: "Toggle", width: 120, height: 36, toggle: true });
const iconBtn = make("button", r1, { text: "With icon", width: 140, height: 36, icon: addIcon > 0 ? addIcon : undefined });
function ui_set_gradient(n) { n.set("background_gradient", { angle: 0, stops: [[0, "#0F6CBD"], [1, "#C50F1F80"]] }); }
const rs = grid("Status"); // semantic colours: a Button class + var(--color-<x>) tokens
for (const k of ["success", "warning", "danger", "info"]) {
  const b = make("button", rs, { text: k, width: 100, height: 36 });
  dg.dg_node_set_class(b.handle, k);
}
const grad = make("box", rs, { width: 160, height: 36 });
ui_set_gradient(grad);
const r2 = grid("Choices");
const check = make("checkbox", r2, { text: "Checkbox", checked: true });
make("checkbox", r2, { text: "Unchecked" });
make("switch", r2, { text: "Switch", checked: true });
make("radio", r2, { text: "Radio A", group: "g", checked: true });
make("radio", r2, { text: "Radio B", group: "g" });
const rg = make("radio_group", r2, { items: [[1, "One"], [2, "Two"], [3, "Three"]] });
const r3 = grid("Range");
const slider = make("slider", r3, { min: 0, max: 100, step: 1, value: 35, width: 260 });
const progress = make("progress", r3, { min: 0, max: 100, value: 35, width: 260, height: 8 });
const stackDemo = make("stack", r3, { width: 120, height: 24 });
make("text", stackDemo, { text: "stack" });
slider.on("change", () => progress.set("value", slider.get("value")));
const r4 = grid("Input");
const field = make("text_field", r4, { width: 260, height: 34, placeholder: "Text field" });
make("text_area", r4, { width: 300, height: 80 }).set("text", "Text area\nwith two lines");
const r5 = grid("Text");
make("text", r5, { text: "中文, 日本語, العربية, emoji 🎵", width: 300 });
make("icon", r5, { width: 24, height: 24 }); // (an icon node shows an image id; empty here)
const img = make("image", r5, { width: 40, height: 40 });
dg.dg_node_set_image_data(img.handle, new Uint8Array([137,80,78,71,13,10,26,10,0,0,0,13,73,72,68,82,0,0,0,2,0,0,0,2,8,6,0,0,0,114,182,13,36,0,0,0,17,73,68,65,84,120,156,99,248,207,192,240,31,132,65,8,12,1,69,204,7,249,202,39,25,207,0,0,0,0,73,69,78,68,174,66,96,130]), 0);

// Collections
const coll = panel(2);
P(coll, { direction: "row", gap: 16 });
const lst = make("list", coll, { items: Array.from({ length: 20 }, (_, i) => [i + 1, `List item ${i + 1}`]), width: 220, height: 360 });
const tm = ui.model({ columns: [{ name: "name" }], tree: true });
tm.addMany([{ key: 1, name: "src" }, { key: 2, name: "app", parent: 1 }, { key: 3, name: "abi", parent: 1 }, { key: 4, name: "tests" }, { key: 5, name: "unit", parent: 4 }, { key: 6, name: "docs" }]);
make("tree", coll, { model: tm, width: 220, height: 360, expanded: [1, 4] });
const gm = ui.model({ columns: [{ name: "name" }] });
gm.addMany(Array.from({ length: 24 }, (_, i) => ({ key: i + 1, name: `Cell ${i + 1}` })));
make("grid", coll, { model: gm, width: 260, height: 360, minWidth: 80, cellHeight: 40, gap: 4 });
const people = ui.model({ columns: [{ name: "name" }, { name: "role" }, { name: "age", type: "number" }] });
people.addMany(["Ada|Engineer|36", "Grace|Admiral|45", "Linus|Maintainer|54", "李雷|Designer|29", "Zoë|Support|31"].map((s, i) => { const [name, role, age] = s.split("|"); return { key: i + 1, name, role, age: +age }; }));
make("table", coll, { width: 340, height: 360, rowHeight: 30, headerHeight: 32, model: people,
  columns: [{ title: "Name", width: 120, sortable: true }, { title: "Role", width: 120, sortable: true }, { title: "Age", width: 80, sortable: true, align: "right" }] });

// Overlays
const over = panel(3);
const o1 = row(over);
make("dropdown", o1, { items: ["Small", "Medium", "Large"], selected: 2, placeholder: "Size", width: 180 });
const menuBtn = make("button", o1, { text: "Menu...", width: 110, height: 36 });
const ctxMenu = make("menu", o1, { items: [{ key: 51, text: "Copy", shortcut: "Ctrl+C" }, { key: 52, text: "Paste" }], onActivate: (e) => status.say(`menu ${e.key}`) });
menuBtn.on("activate", () => { const r = dg.dg_node_get_rect(menuBtn.handle); ctxMenu.open(r.x, r.y + r.h + 2); });
const dlgBtn = make("button", o1, { text: "Dialog...", width: 110, height: 36 });
const dialog = make("dialog", root, { title: "Confirm", body: "A modal dialog.", buttons: [[1, "Cancel"], [2, "OK"]], onActivate: (e) => status.say(`dialog -> ${e.key}`) });
dlgBtn.on("activate", () => dialog.open());
const tipBtn = make("button", over, { text: "Hover for a tooltip", height: 36, width: 200 });
make("tooltip", tipBtn, { text: "A tooltip", delay: 200 });
const popBtn = make("button", over, { text: "Popup", height: 36, width: 120 });
const popup = make("popup", over, { anchor: popBtn, placement: "bottom-start", offset: 4 });
P(popup.handle, { padding_l: 12, padding_t: 12, padding_r: 12, padding_b: 12 });
make("text", popup, { text: "Anchored popup" });
popBtn.on("activate", () => popup.open());

// Layout
const lay = panel(4);
const split = make("splitter", lay, { direction: "row", size: 220, width: 560, height: 120 });
make("text", split.part("first"), { text: "left pane" });
make("text", split.part("second"), { text: "right pane" });
const sc = make("scroll", lay, { width: 360, height: 100 });
for (let i = 0; i < 12; i++) make("text", sc, { text: `scrolled line ${i + 1}` });
const lz = make("lazy", lay, { width: 360, height: 100 });
ui.provider(lz, { count: () => 100000, key: (i) => i + 1, bind: (i, cell) => cell.set("text", `lazy row ${i + 1}`) });
make("titlebar", lay, { title: "titlebar", width: 360, height: 32 });

ui.on(window, "window_closed", () => ui.quit(0));
ui.run(app);

// --- self-check / screenshot ------------------------------------------------------------------------------------------
const click = (n) => {
  const r = dg.dg_node_get_rect(n.handle);
  const x = r.x + (r.w >> 1), y = r.y + (r.h >> 1);
  dg.dg_debug_warp_pointer(window, x, y);
  dg.dg_debug_post_pointer_button(window, 1, x, y);
  dg.dg_debug_post_pointer_button(window, 0, x, y);
};
async function verify() {
  const fail = (m) => { console.log("VERIFY FAIL: " + m); ui.quit(1); throw new Error(m); };
  const expect = (c, m) => c || fail(m);
  setTimeout(() => fail("watchdog"), 60000);
  await ui.sleep(150);

  // every registered built-in kind appears on the page (box..tabs; `radio_group` etc. included)
  const all = [];
  for (let k = 1; k < dg.constants.DG_COMPONENT_USER_BASE; k++) { const n = dg.dg_kind_name(k); if (n) all.push(n); }
  const missing = all.filter((n) => !kinds.has(n));
  expect(all.length >= 25 && missing.length === 0, `kinds missing from the gallery: ${missing.join(", ")}`);

  // layout: the menubar spans the window, the radio group sits inside its row, the icon button holds its content
  const R = (n) => dg.dg_node_get_rect(n.handle ?? n);
  const mb = R(menubar), r2r = R(r2), rgr = R(rg), ib = R(iconBtn);
  expect(mb.w >= 1100, `menubar spans the window (w=${mb.w})`);
  expect(rgr.y >= r2r.y && rgr.y + rgr.h <= r2r.y + r2r.h, "radio group lies inside its Choices row");
  expect(R(r3).y >= r2r.y + r2r.h, "Range row starts below the Choices row (rows size to content)");
  const lab = dg.dg_component_part(iconBtn.handle, "label");
  const lr = lab ? R(lab) : null;
  expect(!lr || (lr.x + lr.w <= ib.x + ib.w && lr.x >= ib.x), "icon button label stays inside the button");

  // components react to injected input
  let activated = 0;
  primary.on("activate", () => activated++);
  click(primary);
  await ui.sleep(80);
  expect(activated === 1, "button activate from an injected click");
  const before = check.get("checked");
  check.call("toggle");
  await ui.sleep(40);
  expect(check.get("checked") === !before, "checkbox toggle method");
  slider.call("focus");
  dg.dg_debug_post_key(window, 1, "Right"); dg.dg_debug_post_key(window, 0, "Right");
  await ui.sleep(80);
  expect(slider.get("value") === 36, `slider Right key (${slider.get("value")})`);
  field.call("focus");
  dg.dg_debug_post_text_input(window, "你好");
  await ui.sleep(60);
  expect(ui.getText(field) === "你好", "text field takes injected CJK text");
  tabs.select(2);
  await ui.sleep(80);
  expect(tabs.get("selected") === 2, "tabs select");

  // every theme x variant: applies (status 0), repaints, and light differs from dark
  const shots = {};
  for (const name of THEMES) {
    for (const dark of [false, true]) {
      applyTheme(name, dark);
      await ui.sleep(80);
      const png = dg.dg_debug_capture_png(window);
      expect(png && png.byteLength > 1000, `${name}/${dark ? "dark" : "light"} renders`);
      shots[`${name}/${dark}`] = new Uint8Array(png.slice(0)).reduce((h, b) => (h * 31 + b) >>> 0, 7);
    }
    expect(shots[`${name}/false`] !== shots[`${name}/true`], `${name}: dark differs from light`);
  }
  expect(new Set(Object.values(shots)).size === THEMES.length * 2, "all eight theme/variant frames differ");
  applyTheme("fluent2", false);
  console.log("VERIFY OK");
  ui.quit(0);
}
if (VERIFY) verify();
else if (SHOT) (async () => {
  await ui.sleep(400);
  const png = dg.dg_debug_capture_png(window);
  if (png) host.write_file(`${SHOT}/gallery.png`, png);
  console.log(`screenshot ${SHOT}/gallery.png`);
  ui.quit(0);
})();
