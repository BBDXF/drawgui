// examples/41_js_lazy - a 100 000-row lazy container driven from JS.
//
//   drawgui_qjs examples/41_js_lazy/main.js
//
// Rows have different heights: every row sizes itself from its content (a wrapped
// multi-line Label on some rows); rowHeight is only the estimate until a row has been
// laid out, and the scroll position stays anchored to the first visible row.
// Two row types built by JS provider callbacks that the engine runs synchronously
// during layout/scroll (ui.lazyList -> dg_lazy_set): "item" rows hold a Checkbox, a
// Label and a Button; every 10th row is a "header" row with just a Label. Only the
// visible rows exist as nodes; subtrees are recycled by type. Events from controls in
// a row carry the row index (e.item).
//
// DG_VERIFY=1 (`drawgui_qjs --verify`) runs a scripted check and exits 0/1.
// DG_FONT_DIR / DG_FONT_FAMILY pick the font.
import * as ui from "drawgui";
import { dg } from "drawgui";

const VERIFY = ui.env("DG_VERIFY") === "1";
const ROWS = 100000;
const ROW_H = 40; // the ESTIMATE; real heights vary (wrapped text)
const W = 480;
const H = 400;

const app = ui.createApp(
  ui.env("DG_FONT_DIR") ? { fontDir: ui.env("DG_FONT_DIR"), fontFamily: ui.env("DG_FONT_FAMILY") } : {},
);
const window = ui.createWindow(app, { title: "drawgui lazy list (JS)", width: W + 16, height: H + 56 });

let list, status;
ui.mount(app, window, {
  type: "box",
  props: { direction: "column", width: W + 16, height: H + 56, gap: 8, padding_l: 8, padding_t: 8 },
  children: [
    { type: "list", props: { width: W, height: H }, ref: (n) => (list = n) },
    { type: "label", props: { width: W, height: 24 }, text: "(click a control)", ref: (n) => (status = n) },
  ],
});

const checked = new Set(); // the model: checked rows
// Every 4th row has a long description that wraps onto 2-4 lines.
const rowText = (row) =>
  row % 4 === 3
    ? `Track ${row + 1}: ` + "a longer description that wraps ".repeat(1 + (row % 3) * 2).trim()
    : `Track ${row + 1}`;

const rows = ui.lazyList(app, list, {
  rowHeight: ROW_H,
  count: ROWS,
  rowType: (row) => (row % 10 === 0 ? "header" : "item"),
  types: {
    item: {
      build(root) {
        ui.setProp(root, "direction", "row"); // before align/gap: makes the leaf a container
        ui.setProp(root, "align", "center");
        ui.setProp(root, "gap", 10);
        ui.setProp(root, "padding_l", 10);
        ui.setProp(root, "padding_t", 6);
        ui.setProp(root, "padding_b", 6);
        const st = {};
        st.check = ui.append(app, root, { type: "checkbox" });
        st.label = ui.append(app, root, {
          type: "label",
          props: { width: 260, text_align: "left", wrap_text: true },
        });
        st.button = ui.append(app, root, { type: "button", props: { width: 60, height: 28 }, text: "Del" });
        return st;
      },
      bind(st, row) {
        ui.setText(st.label, rowText(row));
        ui.setProp(st.check, "checked", checked.has(row));
      },
    },
    header: {
      build(root) {
        ui.setProp(root, "height", ROW_H); // headers have a fixed height
        ui.setProp(root, "direction", "row");
        ui.setProp(root, "align", "center");
        ui.setProp(root, "padding_l", 10);
        return { label: ui.append(app, root, { type: "label", props: { width: 300, height: 24, text_align: "left" } }) };
      },
      bind(st, row) {
        ui.setText(st.label, `Section ${row / 10 + 1}`);
      },
    },
  },
});

ui.on(null, "click", (e) => {
  if (e.item < 0) return;
  const st = rows.stateOf(e.item);
  if (!st) return;
  if (e.node === st.check) {
    if (dg.dg_node_get_checked(st.check) === 1) checked.add(e.item);
    else checked.delete(e.item);
    ui.setText(status, `row ${e.item}: checkbox -> ${checked.has(e.item)}`);
  } else if (e.node === st.button) {
    ui.setText(status, `row ${e.item}: Del pressed`);
  }
});
ui.on(list, "list_select", (e) => ui.setText(status, `${e.clicks === 2 ? "activated" : "selected"} row ${e.x}`));
ui.on(window, "window_closed", () => ui.quit(0));

ui.run(app);

// --- scripted verification (DG_VERIFY=1) ------------------------------------------------------------
async function verify() {
  const fail = (msg) => {
    console.log("VERIFY FAIL: " + msg);
    ui.quit(1);
    throw new Error(msg);
  };
  const expect = (cond, msg) => cond || fail(msg);
  setTimeout(() => fail("watchdog: scripted check did not finish in 20 s"), 20000);
  const click = (x, y) => {
    dg.dg_debug_warp_pointer(window, x, y);
    dg.dg_debug_post_pointer_button(window, 1, x, y);
    dg.dg_debug_post_pointer_button(window, 0, x, y);
  };

  await ui.sleep(150);
  const nodes = dg.dg_debug_node_count(window);
  expect(nodes < 300, `100 000 rows cost a bounded node count (${nodes})`);
  let stats = rows.stats();
  expect(stats.out_stale_frames === 0, "no frame painted with an unbound row");
  expect(rows.stateOf(0).label !== undefined && rows.stateOf(1).check !== undefined, "two row types materialised");

  // click row 1's checkbox: list frame left 8+1, padding 10 -> x ~ 30; row 1 centre y
  click(8 + 1 + 10 + 10, 8 + 1 + ROW_H + 22);
  await ui.sleep(100);
  expect(checked.has(1), "a click on a row's Checkbox reached the app with the row index");

  // scroll far: End selects the last row; nodes stay bounded and the last row is bound
  dg.dg_node_focus(list);
  dg.dg_debug_post_text_field_key(window, 1, "End", 0);
  dg.dg_debug_post_text_field_key(window, 0, "End", 0);
  await ui.sleep(150);
  expect(rows.stateOf(ROWS - 1) !== undefined, "the last row is materialised after End");
  expect(rows.stateOf(0) === undefined, "row 0 was released");
  expect(dg.dg_debug_node_count(window) < 300, "node count still bounded after scrolling 100 000 rows");
  stats = rows.stats();
  expect(stats.out_stale_frames === 0, "still no stale frame");

  // data changes keep the model stable: insert above, remove, move
  rows.insert(5, 3);
  rows.remove(5, 3);
  rows.move(10, 2, 20);
  await ui.sleep(100);
  expect(rows.stats().out_stale_frames === 0, "no stale frame after insert/remove/move");

  console.log("VERIFY OK");
  ui.quit(0);
}

if (VERIFY) verify();
