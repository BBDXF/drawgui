// @ts-check
// examples/09_todo_js - the same app as 09_todo_ts, plain JS type-checked via JSDoc: text_field + button + list (JS provider) with a checkbox per
// row, a registered custom kind ("badge") and ui.setTokens. Typed events: list.on("select", e => e.index).
//
//   drawgui_qjs examples/09_todo_js/main.js          
//   DG_VERIFY=1 drawgui_qjs examples/09_todo_js/main.js
//   npx -p typescript tsc --noEmit -p examples/09_todo_js   (types come from bindings/quickjs/*.d.ts)
import * as ui from "drawgui";
import { dg } from "drawgui";

/** @typedef {{ text: string, done: boolean }} Todo */
/** @type {Todo[]} */
const todos = [{ text: "Write the app", done: true }, { text: "Ship it", done: false }];

const app = ui.createApp();
ui.setTokens(app, { "color-primary": "#0f7b6c" });
const window = ui.createWindow(app, { title: "drawgui todo (JS)", width: 420, height: 420 });
/** @type {dg.dg_node_t} */
const root = /** @type {any} */ (dg.dg_node_create(app, dg.constants.DG_NODE_TYPE_BOX));
dg.dg_window_set_root(window, root);
for (const [k, v] of Object.entries({ direction: "column", width: 420, height: 420, gap: 10, padding_l: 16, padding_t: 16 })) ui.setProp(root, k, v);

// A custom component kind: shows "n left". Its "n" prop is set from the app.
const Badge = ui.register("badge", {
  props: [{ name: "n", type: "float" }],
  create(node) { ui.setProp(node, "height", 24); ui.setProp(node, "width", 160); },
});
const badge = Badge(root, { n: 0 });
const status = ui.text(root, { text: "", width: 380, height: 24 });

const bar = ui.box(root, { direction: "row", gap: 8, width: 388, height: 36 });
const field = ui.textField(bar, { width: 260, height: 36 });
const add = ui.button(bar, { text: "Add", width: 100, height: 36 });
const list = ui.list(root, { width: 388, height: 260 });

let selected = -1;
/** @type {Map<ui.NodeLike, { cb: ui.Checkbox, row: number }>} */
const boxes = new Map(); // per recycled row cell
function refresh() {
  const left = todos.filter((t) => !t.done).length;
  ui.set(badge, "n", left);
  status.set("text", `${left} of ${todos.length} left`);
  list.refresh();
}
ui.provider(list, {
  count: () => todos.length,
  key: (i) => i + 1,
  bind(i, cell) {
    if (!cell) return;
    let slot = boxes.get(cell.handle);
    if (!slot) {
      const s = { cb: ui.checkbox(cell, { width: 340, height: 28 }), row: i };
      s.cb.on("toggle", (e) => {
        const t = todos[s.row];
        if (t) { t.done = !!e.value; refresh(); }
      });
      boxes.set(cell.handle, s);
      slot = s;
    }
    slot.row = i;
    slot.cb.set("text", todos[i].text);
    slot.cb.set("checked", todos[i].done);
  },
});
list.on("select", (e) => { selected = e.index ?? -1; });
add.on("activate", () => {
  const text = String(field.get("text") ?? "").trim();
  if (!text) return;
  todos.push({ text, done: false });
  field.set("text", "");
  refresh();
});
refresh();
ui.on(window, "window_closed", () => ui.quit(0));
ui.run(app);

// --- self-check (DG_VERIFY=1) ---------------------------------------------------------------------------
if (ui.env("DG_VERIFY") === "1") {
  (async () => {
    /** @param {string} m */
    const fail = (m) => { console.log("VERIFY FAIL: " + m); ui.quit(1); };
    setTimeout(() => fail("watchdog"), 20000);
    await ui.sleep(100);
    /** @param {ui.Node} n */
    const click = (n) => {
      const r = dg.dg_node_get_rect(n.handle);
      const x = r.x + (r.w >> 1), y = r.y + (r.h >> 1);
      dg.dg_debug_warp_pointer(window, x, y);
      dg.dg_debug_post_pointer_button(window, 1, x, y);
      dg.dg_debug_post_pointer_button(window, 0, x, y);
    };
    field.set("text", "Verify me");
    click(add);
    await ui.sleep(150);
    if (todos.length !== 3 || todos[2].text !== "Verify me") return fail(`add: ${JSON.stringify(todos)}`);
    if (ui.get(badge, "n") !== 2) return fail(`badge n=${ui.get(badge, "n")}`);
    todos[0].done = false; refresh();
    if (ui.get(badge, "n") !== 3) return fail("badge after toggle");
    console.log("VERIFY OK");
    ui.quit(0);
  })();
}
