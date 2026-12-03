// examples/42_js_table - a song table: 100 000 rows x 5 columns on the lazy container.
//
//   drawgui_qjs examples/42_js_table/main.js
//
// Columns: # / Title (cover swatch + text) / Artist / Time / a Button column. Drag a header
// divider to resize, click a sortable header to sort (the app sorts its own data, then
// rebinds), horizontal scrollbar when the columns are wider than the window; Up/Down/PageUp/
// PageDown/Home/End select rows, Enter activates. Controls in a cell report row + column.
//
// DG_VERIFY=1 (`drawgui_qjs --verify`) runs a scripted check and exits 0/1.
// DG_BENCH=1 prints scroll / h-scroll / resize timings. DG_SHOT=dir writes dir/table.png.
// DG_FONT_DIR / DG_FONT_FAMILY pick the font.
import * as ui from "drawgui";
import { dg, host } from "drawgui";

const VERIFY = ui.env("DG_VERIFY") === "1";
const BENCH = ui.env("DG_BENCH") === "1";
const SHOT = ui.env("DG_SHOT");
const ROWS = 100000;
const W = 640; // initial window content size only; the table sizes itself from layout
const H = 420;

const app = ui.createApp(
  ui.env("DG_FONT_DIR") ? { fontDir: ui.env("DG_FONT_DIR"), fontFamily: ui.env("DG_FONT_FAMILY") } : {},
);
const window = ui.createWindow(app, { title: "drawgui table (JS)", width: W + 16, height: H + 56 });

// --- the data model (the app owns it, sorts it, and rebinds) --------------------------------
const ARTISTS = ["Aurora", "Beck", "Cleo", "Dua", "Enya", "Fiona", "Gorillaz", "Hozier"];
const song = (id) => ({
  id,
  title: `Song number ${id + 1}`,
  artist: ARTISTS[(id * 7) % ARTISTS.length],
  secs: 120 + ((id * 37) % 240),
});
let order = Array.from({ length: ROWS }, (_, i) => i); // display row -> song id
const mmss = (s) => `${Math.floor(s / 60)}:${String(s % 60).padStart(2, "0")}`;
const coverColor = (id) => 0xff000000 | (((id * 53) & 0xff) << 16) | (((id * 97) & 0xff) << 8) | ((id * 29) & 0xff);
const SONGS = Array.from({ length: ROWS }, (_, i) => song(i));
const sortBy = (col, asc) => {
  const key = [(id) => id, (id) => SONGS[id].title, (id) => SONGS[id].artist, (id) => SONGS[id].secs][col];
  if (!key) return;
  const dir = asc ? 1 : -1;
  order.sort((a, b) => {
    const ka = key(a), kb = key(b);
    return (ka < kb ? -1 : ka > kb ? 1 : a - b) * dir;
  });
};

let status, holder, tbl;
ui.mount(app, window, {
  type: "box",
  props: { direction: "column", width: "100%", height: "100%", gap: 8, padding_l: 8, padding_t: 8, padding_r: 8, padding_b: 8 },
  children: [
    { type: "box", props: { direction: "column", width: "100%", grow: 1 }, ref: (n) => (holder = n) },
    { type: "label", props: { width: "100%", height: 24 }, text: "(click a header / row / button)", ref: (n) => (status = n) },
  ],
});
const say = (t) => ui.setText(status, t);

tbl = ui.table(app, holder, {
  count: ROWS, // no width/height: 100% of the holder, flex columns follow DG_EVENT_RESIZED

  rowHeight: 40,
  headerHeight: 32,
  columns: [
    { title: "#", width: 70, min: 40, max: 160, sortable: true, align: "right", text: (row) => String(order[row] + 1) },
    {
      title: "Title", width: 240, min: 80, max: 600, flex: 1, sortable: true,
      build(box) {
        const sw = ui.append(app, box, { type: "box", props: { width: 28, height: 28, border_radius_tl: 4, border_radius_tr: 4, border_radius_bl: 4, border_radius_br: 4 } });
        const label = ui.append(app, box, { type: "label", props: { grow: 1, height: 28, text_align: "left", padding_l: 8 } });
        return { sw, label };
      },
      bind(st, row) {
        ui.setProp(st.sw, "background_color", coverColor(order[row]));
        ui.setText(st.label, SONGS[order[row]].title);
      },
    },
    { title: "Artist", width: 160, min: 60, sortable: true, text: (row) => SONGS[order[row]].artist },
    { title: "Time", width: 80, min: 50, sortable: true, align: "right", text: (row) => mmss(SONGS[order[row]].secs) },
    {
      title: "", width: 90, min: 90, max: 90, resizable: false, align: "center",
      build(box) {
        return { btn: ui.append(app, box, { type: "button", props: { width: 70, height: 28 }, text: "Play" }) };
      },
      bind() {},
    },
  ],
  onSort(col, asc) {
    sortBy(col, asc);
    tbl.rebind();
    say(`sorted by column ${col} ${asc ? "asc" : "desc"}`);
  },
  onResize: (col, w) => say(`TABLE_COLUMN_RESIZED col ${col} -> ${w}`),
  onSelect: (row, activated) => say(`${activated ? "activated" : "selected"} row ${row}`),
});

ui.on(null, "click", (e) => {
  const c = tbl.cellOf(e);
  if (c) say(`row ${c.row} col ${c.col}: ${c.col === 4 ? "Play " + SONGS[order[c.row]].title : "click"}`);
});
ui.on(window, "window_closed", () => ui.quit(0));

ui.run(app);

// --- scripted verification / bench / screenshot -------------------------------------------------
const fail = (msg) => {
  console.log("VERIFY FAIL: " + msg);
  ui.quit(1);
  throw new Error(msg);
};
const expect = (cond, msg) => cond || fail(msg);
const click = (x, y) => {
  dg.dg_debug_warp_pointer(window, x, y);
  dg.dg_debug_post_pointer_button(window, 1, x, y);
  dg.dg_debug_post_pointer_button(window, 0, x, y);
};
const rect = (n) => dg.dg_node_get_rect(n);

async function frames(n, step) {
  const t0 = host.now();
  for (let i = 0; i < n; ++i) {
    step(i);
    await ui.sleep(0);
  }
  return (host.now() - t0) / n;
}

async function verify() {
  setTimeout(() => fail("watchdog: scripted check did not finish in 60 s"), 60000);
  await ui.sleep(200);
  expect(dg.dg_debug_node_count(window) < 400, `bounded node count (${dg.dg_debug_node_count(window)})`);
  expect(tbl.stateOf(0) !== undefined, "row 0 materialised");
  const w0 = tbl.widths();
  const total0 = w0.reduce((a, b) => a + b, 0);
  const vw = tbl.viewportWidth();
  expect(Math.abs(rect(tbl.root).w - vw) <= 1 && vw > 300, `viewport width from layout (${vw}, root ${rect(tbl.root).w})`);
  expect(total0 >= vw && total0 <= vw + 4, `flex fills the viewport (${w0.join(",")} = ${total0})`);
  expect(rect(tbl.root).h > H - 80, `table fills the holder height (${rect(tbl.root).h})`);

  // resize: drag the divider after "Artist" (column 2) 40 px to the right
  const r = rect(tbl.header);
  const dx = r.x + w0[0] + w0[1] + w0[2] - 3;
  const dy = r.y + 16;
  dg.dg_debug_warp_pointer(window, dx, dy);
  dg.dg_debug_post_pointer_button(window, 1, dx, dy);
  for (let k = 1; k <= 4; ++k) {
    dg.dg_debug_warp_pointer(window, dx + k * 10, dy);
    await ui.sleep(20);
  }
  dg.dg_debug_post_pointer_button(window, 0, dx + 40, dy);
  await ui.sleep(100);
  const w1 = tbl.widths();
  expect(w1[2] === w0[2] + 40, `column 2 resized by the drag (${w0[2]} -> ${w1[2]})`);
  const cellRect = rect(tbl.stateOf(0).boxes[2]);
  expect(cellRect.w === w1[2], `body cell follows the header width (${cellRect.w})`);
  expect(rect(tbl.header).w === w1.reduce((a, b) => a + b, 0), "header width = total column width");

  // sort: click the Title header (x = after # column) -> row 0 shows song with the smallest title
  click(rect(tbl.header).x + w1[0] + 40, rect(tbl.header).y + 16);
  await ui.sleep(300);
  expect(SONGS[order[0]].title <= SONGS[order[1]].title, "sorted by title ascending");
  click(rect(tbl.header).x + w1[0] + 40, rect(tbl.header).y + 16);
  await ui.sleep(300);
  expect(SONGS[order[0]].title >= SONGS[order[1]].title, "second click sorts descending: " + order.slice(0, 3));

  // horizontal scroll: columns now wider than the viewport
  tbl.setColumnWidth(2, 500);
  await ui.sleep(100);
  const wide = tbl.widths().reduce((a, b) => a + b, 0);
  expect(wide > tbl.viewportWidth(), `wider than the viewport (${wide})`);
  const hx0 = rect(tbl.header).x;
  dg.dg_node_scroll_to(tbl.root, 120, 0, 0);
  await ui.sleep(100);
  expect(rect(tbl.header).x === hx0 - 120, `header scrolled with the body (${hx0} -> ${rect(tbl.header).x})`);
  expect(rect(tbl.header).y === rect(tbl.header).y && rect(tbl.list).y > rect(tbl.header).y, "header stays above the body");
  // the vertical bar stays at the viewport edge while h-scrolled: a click on its track, below
  // the thumb, pages the body down
  tbl.setScrollOffset(0);
  await ui.sleep(50);
  const sr = rect(tbl.root);
  const y0 = tbl.scrollOffset();
  click(sr.x + sr.w - 4, sr.y + sr.h - 20);
  await ui.sleep(100);
  expect(tbl.scrollOffset() > y0, `vertical bar usable at the viewport edge while h-scrolled (${y0} -> ${tbl.scrollOffset()})`);
  tbl.setScrollOffset(0);
  dg.dg_node_scroll_to(tbl.root, 0, 0, 0);
  tbl.setColumnWidth(2, 120);
  await ui.sleep(100);

  // auto-size: a bigger window re-fills the flex columns (no table.resize)
  const wBefore = tbl.viewportWidth();
  dg.dg_window_set_size(window, W + 16 + 200, H + 56);
  await ui.sleep(300);
  expect(tbl.viewportWidth() === wBefore + 200, `viewport follows the window (${wBefore} -> ${tbl.viewportWidth()})`);
  expect(tbl.widths().reduce((a, b) => a + b, 0) >= tbl.viewportWidth(), "flex columns re-filled on resize");

  // keyboard on the body: End selects the last row
  tbl.focus();
  dg.dg_debug_post_text_field_key(window, 1, "End", 0);
  dg.dg_debug_post_text_field_key(window, 0, "End", 0);
  await ui.sleep(150);
  expect(tbl.stateOf(ROWS - 1) !== undefined, "last row materialised after End");
  expect(dg.dg_debug_node_count(window) < 400, "node count bounded after scrolling 100 000 rows");
  expect(tbl.stats().out_stale_frames === 0, "0 stale frames");

  // a cell control reports row + column
  tbl.setScrollOffset(0);
  await ui.sleep(100);
  const btn = rect(tbl.stateOf(1).cells[4].btn);
  let got = null;
  const off = ui.on(null, "click", (e) => (got = tbl.cellOf(e)));
  click(btn.x + 10, btn.y + 10);
  await ui.sleep(100);
  off();
  expect(got && got.row === 1 && got.col === 4, `button click names row 1 col 4 (${JSON.stringify(got)})`);

  if (BENCH) await bench();
  if (SHOT) await shot();
  console.log("VERIFY OK");
  ui.quit(0);
}

async function bench() {
  tbl.setColumnWidth(2, 160);
  await ui.sleep(100);
  const N = 600;
  const idle = await frames(N, () => {});
  const v = await frames(N, (i) => tbl.setScrollOffset(i * 53 + 1));
  const st = tbl.stats();
  // make the table wide, then scroll horizontally (header + body move together)
  tbl.setColumnWidth(1, 600);
  tbl.setColumnWidth(2, 600);
  await ui.sleep(100);
  const hm = await frames(N, (i) => dg.dg_node_scroll_to(tbl.root, (i * 7) % 900, 0, 0));
  let k = 0;
  const rz = await frames(N, () => tbl.setColumnWidth(1, 400 + (++k % 2) * 40));
  tbl.setColumnWidth(1, 240);
  let wk = 0;
  const wr = await frames(N / 6, () => dg.dg_window_set_size(window, W + 16 + (++wk % 2) * 80, H + 56));
  console.log(
    `BENCH rows=${ROWS} cols=5 idle_frame=${idle.toFixed(3)}ms vscroll=${v.toFixed(3)}ms hscroll=${hm.toFixed(3)}ms ` +
      `resize_step=${rz.toFixed(3)}ms win_resize=${wr.toFixed(3)}ms stale=${st.out_stale_frames}/${st.out_frames} nodes=${dg.dg_debug_node_count(window)}`,
  );
}

async function shot() {
  tbl.setColumnWidth(1, 240);
  tbl.setColumnWidth(2, 160);
  dg.dg_node_scroll_to(tbl.root, 0, 0, 0);
  tbl.setSort(1, true);
  tbl.setScrollOffset(40 * 1234);
  await ui.sleep(200);
  const png = dg.dg_debug_capture_png(window);
  if (png) host.write_file(`${SHOT}/table.png`, png);
  console.log(`screenshot ${SHOT}/table.png`);
}

if (VERIFY || BENCH || SHOT) verify();
