// examples/04_data - the data components on one dg_model: a 100,000-row table, the same model shown again as a
// list (own sort/filter/selection per view), a tree and a grid, with sort / filter / update-by-key.
//
//   drawgui_qjs examples/04_data/main.js
//   drawgui_qjs --verify examples/04_data/main.js      (DG_VERIFY=1: injected input, exits 0/1)
//   DG_SHOT=/tmp/dir drawgui_qjs examples/04_data/main.js   writes data.png and exits
//
// The component owns the data: rows are keyed, columns typed (text / number / check), sorting and filtering run in
// C++ per attached view, edits go by key (m.update(key, {...})) and only the affected rows rebind.
// The font is the system default (DG_FONT_DIR / DG_FONT_FAMILY pick another).
import * as ui from "drawgui";
import { dg, host } from "drawgui";

const ROWS = 100000;
const VERIFY = ui.env("DG_VERIFY") === "1";
const SHOT = ui.env("DG_SHOT");

const app = ui.createApp();
const window = ui.createWindow(app, { title: "drawgui data", width: 1100, height: 680, background: 0xff1e1e1e });
const root = dg.dg_node_create(app, dg.constants.DG_NODE_TYPE_BOX);
dg.dg_window_set_root(window, root);
ui.setProp(root, "direction", "column");
ui.setProp(root, "width", 1100);
ui.setProp(root, "height", 680);
ui.setProp(root, "gap", 8);
ui.setProp(root, "padding_l", 12); ui.setProp(root, "padding_r", 12); ui.setProp(root, "padding_t", 12); ui.setProp(root, "padding_b", 12);

// --- model: 100k keyed rows ----------------------------------------------------------------------------------
const DEPTS = ["Engineering", "Design", "Sales", "Support", "Legal", "Finance"];
const NAMES = ["Ada", "Grace", "Linus", "Margaret", "Dennis", "Barbara", "Ken", "Radia", "李雷", "韩梅梅", "佐藤", "Zoë"];
const rows = new Array(ROWS);
for (let i = 0; i < ROWS; i++) {
  rows[i] = { key: i + 1, id: i + 1, name: `${NAMES[i % NAMES.length]} #${i + 1}`, dept: DEPTS[(i * 7) % DEPTS.length], salary: 40000 + ((i * 7919) % 60000), active: i % 3 !== 0 };
}
const model = ui.model({ columns: [{ name: "id", type: "number" }, { name: "name" }, { name: "dept" }, { name: "salary", type: "number" }, { name: "active", type: "check" }] });
const t0 = host.now();
model.setRows(rows);
const loadMs = host.now() - t0;

// --- toolbar -------------------------------------------------------------------------------------------------------
const bar = ui.box(root, { direction: "row", gap: 8, align: "center", width: 1076, height: 36 });
const filter = ui.textField(bar, { width: 260, height: 32, placeholder: "filter name / dept" });
const bump = ui.button(bar, { text: "Raise row 5", width: 130, height: 32 });
const add = ui.button(bar, { text: "Add row", width: 100, height: 32 });
const del = ui.button(bar, { text: "Remove row 6", width: 130, height: 32 });
const status = ui.text(bar, { text: "", width: 420, height: 32 });
const say = (t) => status.set("text", t);

// --- body: table | (list, tree, grid) ----------------------------------------------------------------------------
const body = ui.box(root, { direction: "row", gap: 12, width: 1076, height: 590 });
body.set("grow", 1);
const table = ui.table(body, {
  width: 680, height: 580, rowHeight: 28, headerHeight: 30,
  columns: [
    { title: "ID", width: 80, sortable: true, align: "right" },
    { title: "Name", width: 220, sortable: true },
    { title: "Department", width: 150, sortable: true },
    { title: "Salary", width: 120, sortable: true, align: "right" },
    { title: "Active", width: 80 },
  ],
  model,
  onSort: (e) => say(`sorted by column ${e.index} (${e.value ? "asc" : "desc"})`),
  onSelect: (e) => say(`selected row key ${e.key}`),
});

const side = ui.box(body, { direction: "column", gap: 8, width: 360, height: 580 });
const list = ui.list(side, { model, width: 360, height: 180 });
const treeModel = ui.model({ columns: [{ name: "name" }], tree: true });
treeModel.addMany([
  { key: 1, name: "company" }, { key: 2, name: "engineering", parent: 1 }, { key: 3, name: "design", parent: 1 },
  { key: 4, name: "platform", parent: 2 }, { key: 5, name: "apps", parent: 2 }, { key: 6, name: "sales", parent: 1 },
]);
const tree = ui.tree(side, { model: treeModel, width: 360, height: 150, expanded: [1, 2] });
const gridModel = ui.model({ columns: [{ name: "name" }] });
gridModel.addMany(Array.from({ length: 30 }, (_, i) => ({ key: i + 1, name: `Tile ${i + 1}` })));
const grid = ui.grid(side, { model: gridModel, width: 360, height: 190, minWidth: 80, cellHeight: 36, gap: 4 });

// --- behaviour -------------------------------------------------------------------------------------------------------
let nextKey = ROWS + 1;
filter.on("text_changed", () => {
  const q = ui.getText(filter);
  model.filter(table, q, ["name", "dept"]);
  say(`${model.count(table)} of ${model.count(table, true)} rows`);
});
bump.on("activate", () => { model.update(5, { salary: 123456 }); say("row 5: salary -> 123456 (one-row update)"); });
add.on("activate", () => { model.add({ key: nextKey, id: nextKey, name: `New row #${nextKey}`, dept: "Design", salary: 50000, active: true }); nextKey++; say(`${model.count(table, true)} rows`); });
del.on("activate", () => { model.remove(6); say("row 6 removed"); });
ui.on(window, "window_closed", () => ui.quit(0));
ui.run(app);

// --- self-check / screenshot ----------------------------------------------------------------------------------------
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
  expect(model.count(table, true) === ROWS && model.count(table) === ROWS, `table shows ${ROWS} rows`);
  expect(model.count(list) === ROWS, "the same model in a list: its own view, all rows");
  expect(treeModel.count(tree) === 6, `tree shows its 6 expanded rows (got ${treeModel.count(tree)})`);
  console.log(`load ${ROWS} rows: ${loadMs.toFixed(0)} ms`);

  // sort: header click (injected) and the method; the list view keeps natural order
  table.sort_by(3, false);
  await ui.sleep(60);
  expect(model.keyAt(table, 0) !== 1, "sorted view differs from natural order");
  const top = model.keyAt(table, 0);
  expect(model.keyAt(list, 0) === 1, "list view unaffected by the table's sort");
  expect(top !== null, "top key after sort");
  table.sort_by(0, true);
  await ui.sleep(60);
  expect(model.keyAt(table, 0) === 1, "sort by id ascending restores key 1");

  // filter by typing into the field (injected text), counted in C++
  filter.call("focus");
  dg.dg_debug_post_text_input(window, "Legal");
  await ui.sleep(120);
  const legal = rows.filter((r) => r.dept === "Legal").length;
  expect(model.count(table) === legal, `filter 'Legal': ${model.count(table)} rows (want ${legal})`);
  expect(model.count(table, true) === ROWS, "total unchanged by the filter");
  model.filter(table, "");
  expect(model.count(table) === ROWS, "filter cleared");

  // update by key, through the injected click on the button
  click(bump);
  await ui.sleep(60);
  const got = dg.dg_model_get_number(model.handle, 5, 3);
  expect(got.out_value === 123456, `row 5 salary is ${got.out_value}`);
  click(del);
  await ui.sleep(60);
  expect(model.count(table, true) === ROWS - 1, "row 6 removed by key");
  click(add);
  await ui.sleep(60);
  expect(model.count(table, true) === ROWS, "row added");

  // selection by key survives a sort
  model.select(table, 77);
  table.sort_by(1, true);
  await ui.sleep(60);
  expect(model.selected(table) === 77, "selection kept by key across a sort");
  console.log("VERIFY OK");
  ui.quit(0);
}
if (VERIFY) verify();
else if (SHOT) (async () => {
  await ui.sleep(300);
  table.sort_by(3, false);
  await ui.sleep(100);
  const png = dg.dg_debug_capture_png(window);
  if (png) host.write_file(`${SHOT}/data.png`, png);
  console.log(`screenshot ${SHOT}/data.png`);
  ui.quit(0);
})();
