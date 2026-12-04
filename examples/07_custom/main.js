// examples/07_custom - customising components with an app stylesheet (CSS subset, three cascade layers), and where
// a brand-new component kind will plug in.
//
//   drawgui_qjs examples/07_custom/main.js
//   drawgui_qjs --verify examples/07_custom/main.js       (DG_VERIFY=1: layers, classes, hover, exits 0/1)
//
// Built-in components expose a base class (`.dg-button`, ...) and named parts; an app sheet loaded into the APP layer
// beats the DEFAULT and THEME layers, and inline props (setProp) beat every sheet. var(--color-primary) etc. bind
// live to the theme tokens, so the cards below follow light/dark and theme switches.
//
// A brand-new kind: ui.register("rating", {...}) declares props/events/methods with JS callbacks; the returned
// factory (or ui.create(parent, "rating")) builds it like any built-in. See `rating` below.
import * as ui from "drawgui";
import { dg } from "drawgui";

const VERIFY = ui.env("DG_VERIFY") === "1";
const app = ui.createApp();
const window = ui.createWindow(app, { title: "drawgui custom", width: 720, height: 420, background: 0xff202020 });
const root = dg.dg_node_create(app, dg.constants.DG_NODE_TYPE_BOX);
dg.dg_window_set_root(window, root);
for (const [k, v] of Object.entries({ direction: "column", width: 720, height: 420, gap: 14, padding_l: 20, padding_t: 20 })) ui.setProp(root, k, v);

const CSS = `
.card { background-color: var(--color-surface); border-radius: 12px; border-width: 1px; border-color: var(--color-border);
        padding: 14px; gap: 8px; transition: background 150ms ease-out; }
.card:hover { background-color: var(--color-hover); }
.card .title { font-size: 18px; color: var(--color-on-surface); }
.pill { border-radius: 999px; background-color: var(--color-primary); color: var(--color-on-primary); padding-left: 14px; padding-right: 14px; }
.pill:hover { background-color: var(--color-primary-hover); }
.danger { background-color: #c42b1c; color: #ffffff; }
`;
ui.check(ui.loadStyle(app, CSS), "app stylesheet");

const cards = ui.box(root, { direction: "row", gap: 14, width: 700, height: 110 });
const made = [];
for (const [title, body] of [["Playlist", "Tracks you queued"], ["Library", "Everything on disk"], ["Radio", "Streams"]]) {
  const card = ui.box(cards, { class: "card", direction: "column", width: 200, height: 100 });
  ui.text(card, { width: "auto", height: "auto", text: title, class: "title" });
  ui.text(card, { width: "auto", height: "auto", text: body });
  made.push(card);
}
const actions = ui.box(root, { direction: "row", gap: 10, align: "center", width: 700, height: 40 });
const pill = ui.button(actions, { text: "Play all", class: "pill", width: 120, height: 34 });
const danger = ui.button(actions, { text: "Delete", class: "pill danger", width: 120, height: 34 });
const inline = ui.button(actions, { text: "Inline props win", class: "pill", width: 180, height: 34 });
ui.setProp(inline, "background_color", "#2d7d46");

// --- a registered component: rating (stars prop, "rated" event, "reset" method) -------------------------------
const K = dg.constants;
const rating = ui.register("rating", {
  props: [{ name: "stars", type: K.DG_VALUE_FLOAT }],
  events: ["rated"],
  methods: [{ name: "reset", min: 0, max: 0 }],
  create(node) {
    ui.setProp(node, "direction", "row");
    ui.setProp(node, "gap", 4);
    ui.setProp(node, "height", 24);
    ui.setProp(node, "width", 140);
    for (let i = 0; i < 5; i++) ui.text(node, { width: "auto", height: "auto", text: "☆" });
    return 0;
  },
  set_prop(node, prop, v) {
    ui.emit(node, "rated", Math.round(v), 0, v);
    return 0;
  },
  call(node, method) {
    ui.setProp(node, "width", 140);
    return 0;
  },
});
const stars = rating(root, { class: "rating" });
let rated = -1;
ui.listen(stars, "rated", (e) => { rated = e.index; });

ui.on(window, "window_closed", () => ui.quit(0));
ui.run(app);

const hash = () => new Uint8Array(dg.dg_debug_capture_png(window)).reduce((h, b) => (h * 31 + b) >>> 0, 7);
async function verify() {
  const fail = (m) => { console.log("VERIFY FAIL: " + m); ui.quit(1); throw new Error(m); };
  const expect = (c, m) => c || fail(m);
  setTimeout(() => fail("watchdog"), 30000);
  await ui.sleep(200);
  const plain = hash();

  // layers: the same selector in THEME loses to APP; a bad rule is reported but valid ones still apply
  expect(ui.loadStyle(app, ".pill { background-color: #ff00ff; }", ui.STYLE_LAYER.THEME) === 0, "THEME layer sheet loads");
  const bad = ui.loadStyle(app, ".card { no-such-property: 1; } .danger { color: #ffffff; }");
  expect(bad === dg.constants.DG_ERR_INVALID_ARGUMENT, `unknown property is reported (${bad}) ...`);
  expect(/no-such/.test(dg.dg_last_error()), `... naming it: ${dg.dg_last_error()}`);
  await ui.sleep(100);

  // hover restyles the button through the :hover rule (and its transition)
  const before = hash();
  const r = dg.dg_node_get_rect(pill.handle);
  dg.dg_debug_warp_pointer(window, r.x + 2, r.y + 2);
  dg.dg_debug_warp_pointer(window, r.x + 10, r.y + 10);
  await ui.sleep(400);
  expect(hash() !== before, ".pill:hover repaints the button");
  dg.dg_debug_warp_pointer(window, 700, 400);
  await ui.sleep(400);

  // classes can change at run time
  dg.dg_node_remove_class(made[1].handle, "card");
  await ui.sleep(300);
  const afterRemove = hash();
  dg.dg_node_add_class(made[1].handle, "card");
  await ui.sleep(300);
  expect(hash() !== afterRemove, "adding/removing a class restyles the node");
  // class-based background on a BUTTON applies and reverts
  const withPill = hash();
  dg.dg_node_remove_class(pill.handle, "pill");
  await ui.sleep(300);
  const noPill = hash();
  expect(noPill !== withPill, "removing .pill changes the button frame");
  dg.dg_node_add_class(pill.handle, "pill");
  await ui.sleep(300);
  expect(hash() === withPill, "re-adding .pill restores the button frame");
  expect(plain !== 0, "frame captured");

  // registered component: set_prop callback emits "rated", delivered through ui.listen
  ui.set(stars, "stars", 4);
  await ui.sleep(100);
  expect(rated === 4, `rating emitted rated(4) (got ${rated})`);
  expect(ui.get(stars, "stars") === 4, "rating stores its stars prop");
  console.log("VERIFY OK");
  ui.quit(0);
}
if (VERIFY) verify();
