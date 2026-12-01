// examples/40_js_minimal - a minimal player-like UI written in JS.
//
//   drawgui_qjs examples/40_js_minimal/main.js
//
// A search field filters a 10,000-row track list (dg_list_update_items), a
// button toggles play/pause, and a slider shows progress, advanced by a 4 Hz
// setTimeout chain. All of it runs on the main thread inside the host's
// dg_wait_events() loop; the C ABI itself stays poll-based.
//
// DG_VERIFY=1 (what `drawgui_qjs --verify` sets, and the ctest uses) runs a
// scripted check against the same UI - types in the field, clicks play,
// waits for slider ticks - and exits 0 on success, 1 on the first failure.
// DG_FONT_DIR / DG_FONT_FAMILY pick the font (the test uses a generated one).
import * as ui from "drawgui";
import { dg } from "drawgui";

const VERIFY = ui.env("DG_VERIFY") === "1";
const TRACKS = 10000;
const WIDTH = 640;
const HEIGHT = 480;

// --- model --------------------------------------------------------------------
const all = [];
for (let i = 1; i <= TRACKS; i++) all.push(`Track ${i} - 曲目 ${i}`);

const state = {
  query: "",
  visible: all,
  playing: false,
  progress: 0, // 0..1
  ticks: 0,
};

// --- app ----------------------------------------------------------------------------
function makeApp() {
  const dir = ui.env("DG_FONT_DIR");
  const forced = ui.env("DG_FONT_FAMILY");
  const win = ui.env("OS") === "Windows_NT";
  const fontDir = dir ?? (win ? "C:\\Windows\\Fonts" : "/usr/share/fonts");
  const families = forced ? [forced] : ["Noto Sans CJK SC", "Noto Sans", "DejaVu Sans", "Segoe UI", "Arial"];
  const app = ui.createApp();
  let ok = false;
  for (const f of families) {
    if (dg.dg_app_add_font(app, fontDir, f) === 0) {
      ok = true;
      break;
    }
  }
  if (!ok) console.log("warning: no font family found; text will not render");
  return app;
}

const app = makeApp();
const window = ui.createWindow(app, { title: "drawgui + QuickJS", width: WIDTH, height: HEIGHT });

let field, list, button, slider, status;
const spec = (playing) => ({
  type: "box",
  props: { direction: "column", width: WIDTH, height: HEIGHT, gap: 8, padding_l: 8, padding_t: 8, padding_r: 8 },
  children: [
    { type: "text_field", key: "q", props: { width: WIDTH - 16, height: 32, placeholder: "filter tracks" }, ref: (n) => (field = n) },
    { type: "list", key: "list", props: { width: WIDTH - 16, height: 340 }, ref: (n) => (list = n) },
    {
      type: "box",
      key: "bar",
      props: { direction: "row", gap: 8, width: WIDTH - 16, height: 44 },
      children: [
        { type: "button", key: "play", props: { width: 96, height: 40 }, text: playing ? "Pause" : "Play", ref: (n) => (button = n) },
        { type: "slider", key: "seek", props: { width: 360, height: 40, min_value: 0, max_value: 1, step: 0.001, value: state.progress }, ref: (n) => (slider = n) },
        { type: "label", key: "status", props: { width: 120, height: 40 }, text: statusText(), ref: (n) => (status = n) },
      ],
    },
  ],
});

function statusText() {
  const secs = Math.round(state.progress * 300);
  return `${Math.floor(secs / 60)}:${String(secs % 60).padStart(2, "0")}`;
}

const mounted = ui.mount(app, window, spec(false));

function setList(items) {
  ui.check(dg.dg_list_update_items(list, 0, items, items.length), "dg_list_update_items");
}
setList(all);

function render() {
  ui.patch(mounted, spec(state.playing));
}

// --- behaviour --------------------------------------------------------------------------
ui.on(field, "text_changed", () => {
  state.query = ui.getText(field);
  const q = state.query.toLowerCase();
  state.visible = q === "" ? all : all.filter((s) => s.toLowerCase().includes(q));
  setList(state.visible);
});

ui.on(button, "click", () => {
  state.playing = !state.playing;
  render();
});

ui.on(slider, "slider_changed", () => {
  state.progress = ui.getSlider(slider);
  ui.setText(status, statusText());
});

ui.on(window, "window_closed", () => ui.quit(0));

// 4 Hz progress ticker (a setTimeout chain, so a slow tick never queues up)
function tick() {
  if (state.playing) {
    state.ticks++;
    state.progress = Math.min(1, state.progress + 0.004);
    ui.setProp(slider, "value", state.progress);
    ui.setText(status, statusText());
  }
  setTimeout(tick, 250);
}
setTimeout(tick, 250);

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

  await ui.sleep(100); // let the first frames paint
  expect(state.visible.length === TRACKS, "all tracks visible initially");

  // 1. typing in the field filters the list
  ui.check(dg.dg_node_focus(field), "focus field");
  ui.check(dg.dg_debug_post_text_input(window, "99"), "post text");
  await ui.sleep(100);
  expect(ui.getText(field) === "99", `field text is '99' (got '${ui.getText(field)}')`);
  expect(state.visible.length > 0 && state.visible.length < TRACKS, `filtered: ${state.visible.length}`);
  expect(state.visible.every((s) => s.includes("99")), "every visible track matches");
  expect(state.visible.length === all.filter((s) => s.includes("99")).length, "filter count");

  // 2. clicking Play toggles state
  const bx = 8 + 48;
  const by = 8 + 32 + 8 + 340 + 8 + 22;
  const click = (x, y) => {
    dg.dg_debug_warp_pointer(window, x, y);
    dg.dg_debug_post_pointer_button(window, 1, x, y);
    dg.dg_debug_post_pointer_button(window, 0, x, y);
  };
  click(bx, by);
  await ui.sleep(100);
  expect(state.playing === true, "click on Play started playback");

  // 3. the 4 Hz ticker advances the slider
  const before = state.ticks;
  await ui.sleep(1100);
  expect(state.ticks - before >= 3, `slider ticked ${state.ticks - before}x in 1.1 s (want >= 3)`);
  const v = ui.getSlider(slider);
  expect(Math.abs(v - state.progress) < 0.001 && v > 0, `slider value ${v} follows progress ${state.progress}`);

  // 4. pause again
  click(bx, by);
  await ui.sleep(100);
  expect(state.playing === false, "second click paused");

  console.log("VERIFY OK");
  ui.quit(0);
}

if (VERIFY) verify();
