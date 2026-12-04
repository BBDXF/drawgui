// examples/05_text - text input: single-line field, multi-line area, CJK and font fallback, IME state.
//
//   drawgui_qjs examples/05_text/main.js
//   drawgui_qjs --verify examples/05_text/main.js        (DG_VERIFY=1: injected text/keys, exits 0/1)
//
// Both editors are C++ components: caret, selection, undo-free grapheme editing, word movement, clipboard and the
// platform IME (the OS candidate window follows the caret; the uncommitted preedit is readable with
// dg_node_get_composition) need no JS. The text below mixes scripts the default UI font does not cover; glyphs
// come from the system fallback fonts. The font is the system default (DG_FONT_DIR / DG_FONT_FAMILY pick another).
import * as ui from "drawgui";
import { dg } from "drawgui";

const VERIFY = ui.env("DG_VERIFY") === "1";
const app = ui.createApp();
const window = ui.createWindow(app, { title: "drawgui text", width: 760, height: 560, background: 0xff202020 });
const root = dg.dg_node_create(app, dg.constants.DG_NODE_TYPE_BOX);
dg.dg_window_set_root(window, root);
for (const [k, v] of Object.entries({ direction: "column", width: 760, height: 560, gap: 10, padding_l: 20, padding_t: 16, padding_r: 20 })) ui.setProp(root, k, v);

const SAMPLE = [
  "Latin: The quick brown fox — ǅ é ñ ß",
  "中文：你好，世界。 日本語：こんにちは、世界。 한국어: 안녕하세요",
  "Кириллица, Ελληνικά, עברית, العربية, हिन्दी, ไทย",
  "Emoji: 🎵 👨‍👩‍👧 🇨🇳 — each is one caret step",
].join("\n");

ui.text(root, { width: "auto", height: "auto", text: "Single-line field (try the IME: pinyin / kana / hangul)" });
const field = ui.textField(root, { width: 700, height: 36, placeholder: "type here — 在这里输入" });
ui.text(root, { width: "auto", height: "auto", text: "Multi-line text area (soft wrap, Enter inserts a newline)" });
const area = ui.textArea(root, { width: 700, height: 220 });
area.set("text", SAMPLE);
const info = ui.text(root, { width: "auto", height: "auto", text: "" });
const prefilled = ui.textField(root, { width: 700, height: 36 });
prefilled.set("text", "已有文字 prefilled ✓");

const say = (t) => info.set("text", t);
const count = (s) => [...s].length;
field.on("text_changed", () => {
  const t = ui.getText(field);
  say(`field: ${count(t)} code points; preedit "${dg.dg_node_get_composition(field.handle).text ?? ""}"`);
});
area.on("text_changed", () => say(`area: ${ui.getText(area).split("\n").length} lines`));
ui.on(window, "window_closed", () => ui.quit(0));
ui.run(app);

async function verify() {
  const fail = (m) => { console.log("VERIFY FAIL: " + m); ui.quit(1); throw new Error(m); };
  const expect = (c, m) => c || fail(m);
  setTimeout(() => fail("watchdog"), 30000);
  const key = (name, shift = 0) => { dg.dg_debug_post_text_field_key(window, 1, name, shift); dg.dg_debug_post_text_field_key(window, 0, name, shift); };
  await ui.sleep(150);

  // the sample text round-trips (CJK, RTL, emoji ZWJ sequences) through the C++ editor
  expect(ui.getText(area) === SAMPLE, "text area holds the multi-script sample exactly");
  expect(ui.getText(prefilled) === "已有文字 prefilled ✓", "prefilled CJK text");

  // typing: committed text from the platform (what an IME ends up delivering)
  field.call("focus");
  dg.dg_debug_post_text_input(window, "你好 hello");
  await ui.sleep(80);
  expect(ui.getText(field) === "你好 hello", `typed text '${ui.getText(field)}'`);

  // editing is per grapheme: Backspace removes a whole emoji / ZWJ family, Left moves one cluster
  dg.dg_debug_post_text_input(window, "🎵👨‍👩‍👧");
  await ui.sleep(60);
  key("Backspace");
  await ui.sleep(60);
  expect(ui.getText(field) === "你好 hello🎵", `Backspace removed one grapheme cluster (got '${ui.getText(field)}')`);
  key("Home");
  key("Delete");
  await ui.sleep(60);
  expect(ui.getText(field) === "好 hello🎵", `Home + Delete (got '${ui.getText(field)}')`);

  // multi-line: Enter splits the line
  area.call("focus");
  key("Enter");
  dg.dg_debug_post_text_input(window, "新行");
  await ui.sleep(80);
  expect(ui.getText(area).split("\n").length === SAMPLE.split("\n").length + 1, "Enter added a line to the text area");

  // the IME preedit is empty when not composing, and the query is supported on both editors
  expect(dg.dg_node_get_composition(field.handle).status === 0 && dg.dg_node_get_composition(area.handle).status === 0, "composition readable on field and area");
  expect(dg.dg_node_get_composition(field.handle).text === "", "no preedit while not composing");
  console.log("VERIFY OK");
  ui.quit(0);
}
if (VERIFY) verify();
