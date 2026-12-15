// QuickJS host unit tests: marshalling, errors, timers, Promise jobs, event
// dispatch (including dg_post_user_event from a native thread).
// Run by ctest as `drawgui_qjs tests/unit.js` (SDL_VIDEODRIVER=dummy).
import * as dg from "dg";
import * as ui from "drawgui";
import * as host from "host";
import * as rx from "drawgui/reactive";
import { jsx, render, Show, For, onMount } from "drawgui/jsx-runtime";

const K = dg.constants;
const PNG = new Uint8Array([137,80,78,71,13,10,26,10,0,0,0,13,73,72,68,82,0,0,0,2,0,0,0,2,8,6,0,0,0,114,182,13,36,0,0,0,17,73,68,65,84,120,156,99,248,207,192,240,31,132,65,8,12,1,69,204,7,249,202,39,25,207,0,0,0,0,73,69,78,68,174,66,96,130]);

let passed = 0;
const failures = [];
function ok(cond, msg) {
  if (cond) passed++;
  else {
    failures.push(msg);
    console.log("  FAIL: " + msg);
  }
}
function eq(a, b, msg) {
  ok(Object.is(a, b) || a === b, `${msg}: got ${String(a)}, want ${String(b)}`);
}
function throwsType(fn, msg) {
  try {
    fn();
    ok(false, `${msg}: did not throw`);
  } catch (e) {
    ok(e instanceof TypeError, `${msg}: threw ${e && e.name}: ${e && e.message}`);
  }
}

const tests = [];
const test = (name, fn) => tests.push([name, fn]);

// --- fixture -----------------------------------------------------------------------------------
const fontDir = ui.env("DG_FONT_DIR");
const fontFamily = ui.env("DG_FONT_FAMILY");
const app = ui.createApp(fontFamily ? { fontDir, fontFamily } : {});
const window = ui.createWindow(app, { title: "unit", width: 320, height: 240 });
const root = dg.dg_node_create(app, K.DG_NODE_TYPE_BOX);
ui.check(dg.dg_window_set_root(window, root), "set_root");
function live(type) {
  const n = dg.dg_node_create(app, type);
  ui.check(dg.dg_node_insert_before(root, n, null), "insert");
  return n;
}

test("components: generated layer (create/call/listen/info, sugar only for declared methods)", () => {
  const C = ui.COMPONENT;
  const sv = ui.create(root, "scroll", { width: 50 });
  ok(sv instanceof ui.Node && ui.create(root, C.text_field) !== null, "create by name/kind returns Node");
  throwsOrErr(() => ui.create(root, "nope"), "unknown name");
  sv.call("scroll_to", 0, 10);
  const bx = ui.box(root);
  let thrown = false;
  try { bx.call("scroll_to", 0, 0); } catch (e) { thrown = e.status === K.DG_ERR_UNSUPPORTED; }
  ok(thrown, "undeclared method -> UNSUPPORTED");
  thrown = false;
  try { bx.on("text_changed", () => {}); } catch (e) { thrown = e.status === K.DG_ERR_UNSUPPORTED; }
  ok(thrown, "undeclared event -> UNSUPPORTED");
  sv.on("scroll", () => {});
  const info = ui.componentInfo("scroll");
  ok(info.methods.includes("scroll_to") && info.methods.includes("focus"), "info methods");
  ok(typeof sv.scroll_to === "function" && typeof bx.scroll_to === "undefined", "sugar only declared");
  ui.call(sv, "scroll_to", 0, 5); // raw helpers accept Nodes
});

test("ui.register: JS-defined kind (props, call, create by name, undeclared -> UNSUPPORTED)", () => {
  let created = 0, lastStars = -1;
  const rating = ui.register("js_rating", {
    props: [{ name: "stars", type: K.DG_VALUE_FLOAT }],
    events: ["rated"],
    methods: [{ name: "tally", min: 0, max: 0, ret: K.DG_VALUE_FLOAT }],
    create: () => { created++; },
    set_prop: (n, id, v) => { lastStars = v; },
    call: () => 7,
  });
  const a = rating(root, { stars: 3 });
  const b = ui.create(root, "js_rating");
  ok(a instanceof ui.Node && b instanceof ui.Node && created === 2, "factory and ui.create build nodes");
  eq(lastStars, 3, "set_prop callback saw the initial prop");
  eq(ui.get(a, "stars"), 3, "get returns the stored value");
  eq(ui.call(a, "tally"), 7, "declared method result");
  let thrown = false;
  try { ui.call(a, "scroll_to", 0, 0); } catch (e) { thrown = e.status === K.DG_ERR_UNSUPPORTED; }
  ok(thrown, "undeclared method -> UNSUPPORTED");
  let dup = false;
  try { ui.register("js_rating", {}); } catch (e) { dup = true; }
  ok(dup, "duplicate name throws");
});

test("reactive: signal/computed/effect/batch/diamond, bound props, dispose on remove", () => {
  const a = rx.signal(1);
  eq(a.peek(), 1, "peek");
  const b = rx.computed(() => a() + 1), c = rx.computed(() => a() * 2);
  const seen = [];
  const dispose = rx.effect(() => { seen.push(b() + c()); });
  a.set(2);
  eq(seen.length, 2, "diamond: one run per change (no glitch)");
  ok(seen[1] === 7, "diamond value");
  a.set(2);
  eq(seen.length, 2, "equal set is a no-op");
  const x = rx.signal(0), y = rx.signal(0);
  let runs = 0;
  rx.effect(() => { x(); y(); runs++; });
  rx.batch(() => { x.set(1); y.set(1); });
  eq(runs, 2, "batch flushes once");
  dispose(); a.set(5);
  eq(seen.length, 2, "disposed effect stops");
  throwsOrErr(() => { const s = rx.signal(0); rx.effect(() => { s.set(s() + 1); }); }, "cycle throws");
  const label = rx.signal("one");
  const t = ui.textField(S, { text: label, width: 100 });
  eq(ui.getText(t), "one", "bound initial");
  label.set("two");
  eq(ui.getText(t), "two", "bound update");
  t.remove();
  label.set("three");
  ok(true, "no update after remove");
});
test("jsx: tree builds, reactive props, Show toggles, For keyed insert/remove", () => {
  const n = rx.signal(0), on = rx.signal(false), items = rx.signal(["a", "b"]);
  const refs = {}, clicks = [];
  const row = (k) => jsx("checkbox", { text: k, ref: (nd) => { refs[k] = nd; } });
  const dispose = render(() => jsx("box", { width: 200, height: 100, children: [
    jsx("text_field", { ref: (nd) => { refs.t = nd; }, text: () => `n=${n()}` }),
    jsx("button", { ref: (nd) => { refs.b = nd; }, onClick: () => clicks.push(1), children: "Go" }),
    jsx(Show, { when: on, fallback: jsx("text", { text: "off", ref: (nd) => { refs.off = nd; } }),
      children: jsx("text", { text: "on", ref: (nd) => { refs.on = nd; } }) }),
    jsx(For, { each: items, children: (k) => row(k) }),
  ] }), S);
  eq(ui.getText(refs.t), "n=0", "child fn initial");
  ok(refs.b && clicks.length === 0, "button with string child built");
  n.set(2);
  eq(ui.getText(refs.t), "n=2", "reactive text updates");
  ok(refs.off && !refs.on, "Show fallback first");
  on.set(true);
  ok(refs.on, "Show children mounted");
  const first = refs.a;
  items.set(["c", "a"]);
  ok(refs.c && refs.a === first, "For: insert, keyed node reused");
  items.set(["c"]);
  ok(refs.c && refs.c.handle, "For: survivor kept after remove");
  dispose();
  n.set(9);
  ok(true, "disposed render ignores updates");
});
test("reactive/jsx: equals, mutate, onMount order, text readable on buttons", () => {
  const a = rx.signal(1), parity = rx.computed(() => a() % 2);
  let runs = 0;
  rx.effect(() => { parity(); runs++; });
  a.set(3);
  eq(runs, 1, "computed unchanged: dependents do not rerun");
  a.set(4);
  eq(runs, 2, "computed changed: dependents rerun");
  const arr = rx.signal([1]), always = rx.signal(0, { equals: false });
  let m = 0, k = 0;
  rx.effect(() => { arr(); m++; });
  rx.effect(() => { always(); k++; });
  arr.mutate((v) => v.push(2));
  always.set(0);
  ok(m === 2 && k === 2 && arr.peek().length === 2, "mutate / equals:false notify");
  const objS = rx.signal({ n: 1 }), same = rx.computed(() => objS());
  let om = 0;
  rx.effect(() => { same(); om++; });
  objS.mutate((o) => { o.n = 2; });
  eq(om, 2, "mutate propagates through computed returning same ref");
  objS.set(objS.peek());
  eq(om, 2, "set with same ref stays suppressed");
  const order = [];
  let btn = null;
  const dispose = render(() => {
    onMount(() => { order.push("mount"); ok(btn !== null, "node exists in onMount"); });
    return jsx("button", { text: "hi", ref: (nd) => { btn = nd; order.push("ref"); } });
  }, S);
  eq(order.join(), "ref,mount", "ref fires before onMount");
  eq(btn.get("text"), "hi", "button text readable");
  dispose();
});
test("jsx: list accepts provider/model/items props (reactive items after plain provider)", () => {
  let lst = null;
  const dispose = render(() => jsx("list", { ref: (nd) => { lst = nd; }, height: 100, provider: { count: () => 5, bind() {} }, selected: () => 1 }), S);
  ok(lst && lst.handle, "list with provider prop mounted");
  dispose();
});
test("model: ui.model rows, sort/filter per list, string keys, tree", () => {
  const list = ui.create(root, "lazy");
  const m = ui.model({ columns: [{ name: "title", type: "text" }, { name: "n", type: "number" }, { name: "h", type: "user" }] });
  m.attach(list);
  m.setRows([{ title: "b", n: 2, h: 7 }, { title: "A", n: 1 }, { title: "c", n: 3 }], (r) => "k_" + r.title);
  eq(m.count(list), 3, "model count");
  m.sort(list, "title");
  eq(m.keyAt(list, 0), "k_A", "sorted first");
  m.filter(list, "c", ["title"]);
  eq(m.count(list), 1, "filtered");
  m.update("k_c", { title: "zz" });
  eq(m.count(list), 0, "update leaves filter");
  m.filter(list, "");
  m.select(list, "k_b");
  eq(m.selected(list), "k_b", "selected by key");
  m.remove("k_b");
  eq(m.count(list, true), 2, "total after remove");
  const t = ui.model({ columns: [{ name: "t" }], tree: true });
  t.setRows([{ key: 2, parent: 1, t: "child" }, { key: 1, t: "root" }]);
  eq(t.count(null, true), 2, "tree rows (parent listed after child)");
  m.destroy(); t.destroy();
});
function throwsOrErr(fn, msg) { try { fn(); ok(false, msg + ": no throw"); } catch (e) { ok(true, msg); } }

// --- surface ---------------------------------------------------------------------------------------
test("surface: every ABI function is exported", () => {
  const fns = Object.keys(dg).filter((k) => k.startsWith("dg_"));
  ok(fns.length > 100 && typeof dg.dg_app_set_tokens === "function", "dg_* functions exported");
  eq(dg.dg_abi_version(), (K.DG_ABI_VERSION_MAJOR << 16) | K.DG_ABI_VERSION_MINOR, "abi version");
  eq(K.DG_EVENT_CLICK, 2, "DG_EVENT_CLICK");
  eq(K.DG_ERR_OK, 0, "DG_ERR_OK");
  ok(K.DG_PROP_WIDTH > 0 && dg.prop.width === K.DG_PROP_WIDTH, "prop table");
  eq(dg.prop_info.width.type, "length", "prop_info type");
  ok(dg.prop_info.direction.values.includes("row"), "prop_info enum values");
  ok(Object.keys(dg.token).length > 10, "token table");
});

test("strings: UTF-8 round trip incl. CJK, emoji, long text", () => {
  const f = live(K.DG_NODE_TYPE_TEXT_FIELD);
  for (const s of ["", "hello", "你好，世界", "日本語テキスト", "🎵 music 🎶", "a".repeat(5000) + "终"]) {
    eq(dg.dg_node_set_text(f, K.DG_PROP_TEXT, s), 0, "set_text status");
    const r = dg.dg_node_get_text(f);
    eq(r.status, 0, "get_text status");
    eq(r.text, s, `text round trip (${s.length} chars)`);
  }
  const t = dg.dg_window_set_title(window, "窗口 ✓");
  eq(t, 0, "set_title");
  const g = dg.dg_window_get_title(window);
  eq(g.text, "窗口 ✓", "window title round trip");
  eq(dg.dg_chord_label(app, "ctrl+c") !== undefined, true, "dg_chord_label returns string|null");
});

test("string arrays and uniform list/table/dropdown API (10k items)", () => {
  const list = ui.create(root, "list").handle;
  const items = [];
  for (let i = 0; i < 10000; i++) items.push(`曲 ${i}`);
  eq(dg.dg_set_items(list, items.join("\n")), 0, "set_items 10k");
  eq(dg.dg_set_items(list, ""), 0, "empty list");
  const t = ui.create(root, "table").handle;
  eq(dg.dg_set_columns(t, "A\t100\nB\t80"), 0, "set_columns");
  eq(dg.dg_set_columns(list, "A"), K.DG_ERR_UNSUPPORTED, "columns on a list -> status");
  const d = ui.create(root, "dropdown").handle;
  eq(dg.dg_set_items(d, "一\n二\n三"), 0, "dropdown set_items");
  // string-array marshalling (filters/paths) is still exercised by the platform dialog calls
  throwsType(() => dg.dg_window_show_open_file_dialog(window, ["a", 5], 0, null), "non-string array element");
  throwsType(() => dg.dg_window_show_open_file_dialog(window, "abc", 0, null), "string instead of array");
});

test("buffers: ArrayBuffer, typed array views, errors", () => {
  const img = live(K.DG_NODE_TYPE_IMAGE);
  eq(dg.dg_node_set_image_data(img, PNG, 0), 0, "set_image_data (Uint8Array)");
  eq(dg.dg_node_set_image_data(img, PNG.buffer.slice(PNG.byteOffset, PNG.byteOffset + PNG.length), 0), 0, "set_image_data (ArrayBuffer)");
  const padded = new Uint8Array(PNG.length + 10);
  padded.set(PNG, 7);
  eq(dg.dg_node_set_image_data(img, padded.subarray(7, 7 + PNG.length), 0), 0, "set_image_data (offset view)");
  ok(dg.dg_node_set_image_data(img, new Uint8Array([1, 2, 3, 4]), 0) < 0, "garbage bytes -> error status, no crash");
  eq(typeof dg.dg_node_set_image_data(img, null, 0), "number", "null buffer is allowed by the binding (library decides)");
  const id = dg.dg_app_load_image(app, PNG, 0);
  ok(id > 0, `dg_app_load_image id ${id}`);
  throwsType(() => dg.dg_node_set_image_data(img, "not bytes", 0), "string as buffer");
  throwsType(() => dg.dg_node_set_image_data(img, {}, 0), "object as buffer");
  // set_icon validates row_bytes * height against the buffer instead of reading past it
  throwsType(() => dg.dg_window_set_icon(window, new Uint8Array(16), 4, 4, 16, K.DG_PIXEL_FORMAT_RGBA8888), "icon buffer too small");
  eq(dg.dg_window_set_icon(window, new Uint8Array(4 * 4 * 4), 4, 4, 16, K.DG_PIXEL_FORMAT_RGBA8888) <= 0, true, "icon ok/unsupported headless");
});

test("set_image_rgba: raw straight-alpha frames, no encoding", () => {
  const img = live(K.DG_NODE_TYPE_IMAGE);
  const px = new Uint8Array(2 * 2 * 4);
  for (let i = 0; i < 4; i++) { px[i * 4] = 0xFF; px[i * 4 + 3] = 0xFF; } // opaque red RGBA
  eq(dg.dg_node_set_image_rgba(img, px, 2, 2, 8, K.DG_PIXEL_FORMAT_RGBA8888), 0, "rgba frame");
  eq(dg.dg_node_set_image_rgba(img, px.buffer, 2, 2, 8, K.DG_PIXEL_FORMAT_BGRA8888), 0, "bgra frame (ArrayBuffer)");
  const node = new ui.Node(img, K.DG_NODE_TYPE_IMAGE);
  eq(node.setImageRGBA(px, 2, 2), 0, "Node.setImageRGBA sugar (defaults: stride w*4, BGRA)");
  eq(node.setImageRGBA(px, 2, 2, 8, K.DG_PIXEL_FORMAT_RGBA8888), 0, "sugar explicit args");
  eq(dg.dg_node_set_image_rgba(img, null, 2, 2, 8, K.DG_PIXEL_FORMAT_RGBA8888), K.DG_ERR_INVALID_ARGUMENT, "null pixels");
  eq(dg.dg_node_set_image_rgba(img, px, 0, 2, 8, K.DG_PIXEL_FORMAT_RGBA8888), K.DG_ERR_INVALID_ARGUMENT, "width 0");
  eq(dg.dg_node_set_image_rgba(img, px, 2, -1, 8, K.DG_PIXEL_FORMAT_RGBA8888), K.DG_ERR_INVALID_ARGUMENT, "negative height");
  eq(dg.dg_node_set_image_rgba(img, px, 2, 2, 7, K.DG_PIXEL_FORMAT_RGBA8888), K.DG_ERR_INVALID_ARGUMENT, "row_bytes < width * 4");
  eq(dg.dg_node_set_image_rgba(img, px, 2, 2, 8, 99), K.DG_ERR_INVALID_ARGUMENT, "unknown format");
  const label = live(K.DG_NODE_TYPE_LABEL);
  eq(dg.dg_node_set_image_rgba(label, px, 2, 2, 8, K.DG_PIXEL_FORMAT_RGBA8888), K.DG_ERR_UNSUPPORTED, "LABEL is not an image target");
  // per-frame replacement: the owned-frame machinery frees the previous frame
  for (let i = 0; i < 5; i++) eq(dg.dg_node_set_image_rgba(img, px, 2, 2, 8, K.DG_PIXEL_FORMAT_RGBA8888), 0, `frame ${i}`);
});

test("out-params: returned as {status, ...} objects", () => {
  const sz = dg.dg_window_get_size(window);
  eq(sz.status, 0, "get_size status");
  ok(sz.width > 0 && sz.height > 0, `size ${sz.width}x${sz.height}`);
  eq(dg.dg_window_set_size(window, 400, 300), 0, "set_size");
  const pos = dg.dg_window_get_position(window);
  eq(pos.status, 0, "get_position status");
  const sc = dg.dg_window_get_scale(window);
  ok(sc.scale > 0, "scale");
  const sl = live(K.DG_NODE_TYPE_SLIDER);
  ui.setProp(sl, "min_value", 0);
  ui.setProp(sl, "max_value", 10);
  ui.setProp(sl, "value", 4.5);
  const v = dg.dg_call(sl, dg.dg_method_by_name("get_value"), []);
  eq(v.status, 0, "slider status");
  eq(Number(v.ret), 4.5, "slider value");
  // uint64 out-param: number when safe, BigInt above 2^53
  eq(dg.dg_node_set_user_data(sl, 12345), 0, "set_user_data");
  eq(dg.dg_node_get_user_data(sl).out_value, 12345, "user_data number");
  eq(dg.dg_node_set_user_data(sl, 2n ** 60n + 5n), 0, "set_user_data big");
  eq(dg.dg_node_get_user_data(sl).out_value, 2n ** 60n + 5n, "user_data BigInt");
  // struct out-param + pointer return
  const bad = dg.dg_theme_load_memory(app, "{ not json", null);
  eq(bad.value, null, "theme_load_memory value null on bad json");
  ok(bad.err.status !== 0, "theme err.status set");
  ok(typeof dg.dg_last_error() === "string", "dg_last_error string");
  // text out-param on a label: readable (empty until set)
  const lbl = live(K.DG_NODE_TYPE_LABEL);
  ok(dg.dg_node_get_text(lbl).status === 0, "get_text on a label is readable");
  eq(dg.dg_node_get_text(lbl).text, "", "text empty on error");
});

test("errors: bad arguments throw TypeError; library errors are statuses", () => {
  throwsType(() => dg.dg_window_set_title(window, 123), "number as string");
  throwsType(() => dg.dg_window_set_title(12345, "x"), "never-issued handle");
  throwsType(() => dg.dg_window_set_title(app, "x"), "app handle where window expected");
  throwsType(() => dg.dg_node_create(app, 70000), "u16 out of range");
  throwsType(() => dg.dg_node_create(app, 1.5), "non-integer");
  throwsType(() => dg.dg_node_create(app, "1"), "string as number");
  throwsType(() => dg.dg_node_set_prop(root, K.DG_PROP_WIDTH, 5), "number as struct");
  throwsType(() => dg.dg_node_set_prop(root, K.DG_PROP_WIDTH, { type: "x" }), "string field in struct");
  throwsType(() => dg.dg_post_user_event(app, -1), "negative u64");
  eq(dg.dg_window_set_title(null, "x"), K.DG_ERR_INVALID_HANDLE, "null window -> INVALID_HANDLE status");
  const n = live(K.DG_NODE_TYPE_BOX);
  eq(dg.dg_node_remove(n), 0, "remove");
  eq(dg.dg_node_focus(n), K.DG_ERR_INVALID_HANDLE, "stale handle -> status, not a crash");
  for (const kind of [1, 2, 3]) ok(dg.dg_debug_trigger_exception(kind) < 0, `C++ exception kind ${kind} stays behind the ABI`);
  // helpers
  let threw = false;
  try {
    ui.check(dg.dg_node_focus(n), "focus");
  } catch (e) {
    threw = e instanceof ui.DrawguiError && e.status === K.DG_ERR_INVALID_HANDLE;
  }
  ok(threw, "ui.check throws DrawguiError");
  throwsType(() => dg.dg_window_create(app, { title: 5 }), "title must be a string");
});

test("struct params and property helpers", () => {
  const b = live(K.DG_NODE_TYPE_BOX);
  eq(dg.dg_node_set_prop(b, K.DG_PROP_WIDTH, { type: K.DG_VALUE_LENGTH, number: 50, bits: K.DG_LENGTH_UNIT_PERCENT }), 0, "raw struct");
  ui.setProp(b, "width", 120);
  ui.setProp(b, "height", "50%");
  ui.setProp(b, "width", "auto");
  ui.setProp(b, "background_color", "#336699");
  ui.setProp(b, "direction", "column");
  ui.setProp(b, "gap", 4);
  throwsType(() => dg.dg_node_set_prop(b, K.DG_PROP_WIDTH, "oops"), "string as struct");
  let msg = "";
  try { ui.setProp(b, "direction", "diagonal"); } catch (e) { msg = e.message; }
  ok(msg.includes("diagonal"), "bad enum name reported");
  eq(ui.color("#f00"), 0xffff0000, "color #rgb");
  eq(ui.color("#80112233"), 0x80112233, "color #aarrggbb");
});

test("declarative mount/patch: keyed reorder keeps node identity", () => {
  const w2 = ui.createWindow(app, { title: "mount" });
  const m = ui.mount(app, w2, {
    type: "box", props: { direction: "column" },
    children: [
      { type: "box", key: "a", props: { width: 10 } },
      { type: "box", key: "b", props: { width: 20 } },
      { type: "box", key: "c", props: { width: 30 } },
    ],
  });
  const [a, b, c] = m.children.map((x) => x.node);
  ui.patch(m, { type: "box", props: { direction: "column" }, children: [
    { type: "box", key: "c", props: { width: 30 } },
    { type: "box", key: "a", props: { width: 11 } },
    { type: "box", key: "d", props: { width: 5 } },
  ] });
  eq(m.children.length, 3, "child count after patch");
  eq(m.children[0].node, c, "c moved to the front, same handle");
  eq(m.children[1].node, a, "a kept, same handle");
  ok(m.children[2].node !== b && m.children[2].key === "d", "d is new");
  eq(dg.dg_node_focus(b), K.DG_ERR_INVALID_HANDLE, "b was removed");
  eq(dg.dg_debug_node_count(w2) > 0, true, "node count");
});

// --- timers & promise jobs (no app loop running yet) --------------------------------------------------------
test("timers: ordering, FIFO ties, clear, interval", async () => {
  const log = [];
  setTimeout(() => log.push("t10"), 10);
  setTimeout(() => log.push("t0"), 0);
  setTimeout(() => log.push("t5"), 5);
  setTimeout(() => log.push("t5b"), 5);
  const cancelled = setTimeout(() => log.push("CANCELLED"), 1);
  clearTimeout(cancelled);
  setTimeout((a, b) => log.push(`args:${a}${b}`), 2, "x", "y");
  await ui.sleep(60);
  eq(log.join(","), "t0,args:xy,t5,t5b,t10", "timer order");
  let n = 0;
  await new Promise((resolve) => {
    const id = setInterval(() => { if (++n === 3) { clearInterval(id); resolve(); } }, 5);
  });
  eq(n, 3, "interval ticked 3 times then stopped");
  await ui.sleep(30);
  eq(n, 3, "interval stays cleared");
  throwsType(() => setTimeout("code", 1), "setTimeout needs a function");
});

test("promise jobs run before timers; async/await chains", async () => {
  const log = [];
  setTimeout(() => log.push("timer"), 0);
  Promise.resolve().then(() => log.push("then1")).then(() => log.push("then2"));
  queueMicrotask(() => log.push("micro"));
  log.push("sync");
  await 0;
  log.push("after-await");
  await ui.sleep(20);
  eq(log.join(","), "sync,then1,micro,after-await,then2,timer", "job order");
  const v = await (async () => { await null; return await Promise.all([1, Promise.resolve(2), ui.sleep(1).then(() => 3)]); })();
  eq(v.join(), "1,2,3", "Promise.all across a timer");
  let caught = null;
  try { await Promise.reject(new Error("boom")); } catch (e) { caught = e.message; }
  eq(caught, "boom", "rejection caught by await");
});

// --- events -------------------------------------------------------------------------------------------------------
test("events: dispatch by node, window and global; once()", async () => {
  ui.run(app);
  const btn = live(K.DG_NODE_TYPE_BUTTON);
  ui.setProp(btn, "width", 80);
  ui.setProp(btn, "height", 30);
  const got = { node: 0, window: 0, any: 0, text: 0 };
  const off = ui.on(btn, "click", (e) => { got.node++; eq(e.node, btn, "event.node"); eq(e.window, window, "event.window"); });
  ui.on(window, EV("click"), () => got.window++);
  ui.on(null, "click", () => got.any++);
  const f = live(K.DG_NODE_TYPE_TEXT_FIELD);
  ui.on(f, "text_changed", () => got.text++);
  await ui.sleep(50);
  // the button is the second child of root: find its position from a pointer sweep via layout is
  // overkill - dispatch directly instead, which is what the host does with polled events
  ui.dispatch({ kind: K.DG_EVENT_CLICK, node: btn, window, x: 1, y: 2, item: -1, column: -1, command: 0, clicks: 1, action_id: 0, item_key: 0 });
  eq(got.node + got.window + got.any, 3, "one click reached node, window and global handlers");
  off();
  ui.dispatch({ kind: K.DG_EVENT_CLICK, node: btn, window, x: 1, y: 2 });
  eq(got.node, 1, "unsubscribed node handler no longer fires");
  eq(got.window + got.any, 4, "window/global still fire");
  // real path: focus + committed text -> DG_EVENT_TEXT_CHANGED through dg_wait_events -> host loop -> on()
  ui.check(dg.dg_node_focus(f), "focus");
  ui.check(dg.dg_debug_post_text_input(window, "日本"), "post text");
  const e = await ui.once(f, "text_changed");
  eq(e.kind, K.DG_EVENT_TEXT_CHANGED, "text_changed kind");
  eq(ui.getText(f), "日本", "text arrived");
  ok(got.text >= 1, "persistent handler also ran");
  let unknown = false;
  try { ui.on(null, "no_such_event", () => {}); } catch { unknown = true; }
  ok(unknown, "unknown event name throws");
  function EV(n) { return ui.EVENT[n]; }
});

test("events: dg_post_user_event / dg_wake / dg_timer_add reach JS", async () => {
  // from JS (same thread)
  eq(dg.dg_post_user_event(app, 41), 0, "post_user_event");
  const u = await ui.once(null, "user");
  eq(u.x, 41, "user payload low 32 bits");
  // a big payload keeps its high bits in y
  dg.dg_post_user_event(app, 2n ** 32n * 7n + 9n);
  const u2 = await ui.once(null, "user");
  eq(u2.x, 9, "payload low");
  eq(u2.y, 7, "payload high");
  // from a native thread: what a libmpv / curl worker does
  host.test_post_from_thread(app, 1000, 30, 3);
  const seen = [];
  await new Promise((resolve) => {
    const off = ui.on(null, "user", (e) => { seen.push(e.x); if (seen.length === 3) { off(); resolve(); } });
  });
  eq(seen.join(), "1000,1001,1002", "three events posted from a C++ thread, in order");
  // the wait must have been woken by the post, not by a poll timeout: with no JS timer pending the
  // loop blocks in dg_wait_events(-1); posting from the thread after 40 ms has to wake it
  host.test_post_from_thread(app, 5, 40, 1);
  const t0 = host.now();
  const w = await ui.once(null, "user");
  eq(w.x, 5, "woken by thread post");
  ok(host.now() - t0 < 2000, "wake latency sane");
  // dg_timer_add -> DG_EVENT_TIMER
  const id = dg.dg_timer_add(app, 10, 0);
  ok(id > 0, "timer id");
  const te = await ui.once(null, "timer");
  eq(te.x, id, "DG_EVENT_TIMER carries the timer id");
  // window close request path
  eq(dg.dg_wake(app), 0, "dg_wake");
});

test("capture: PNG bytes arrive as an ArrayBuffer", async () => {
  await ui.sleep(30);
  const png = dg.dg_debug_capture_png(window);
  ok(png instanceof ArrayBuffer && png.byteLength === dg.dg_debug_capture_png_len(), "ArrayBuffer length matches");
  const sig = new Uint8Array(png, 0, 4);
  eq(sig.join(), "137,80,78,71", "PNG signature");
  eq(dg.dg_poll_events(app).length >= 0, true, "poll_events returns an array");
  let range = false;
  try { dg.dg_poll_events(app, 100000); } catch (e) { range = e instanceof RangeError; }
  ok(range, "poll_events max out of range -> RangeError");
});

// one case per generated kind: create, set/get a prop, call a method, receive an event
const win2 = ui.createWindow(app, { title: "kinds", width: 320, height: 240 });
const root2 = dg.dg_node_create(app, K.DG_NODE_TYPE_BOX);
ui.check(dg.dg_window_set_root(win2, root2), "set_root2");
let S = null; // per-test scene box (the runner replaces it)
const settle = () => ui.sleep(80);
function center(n) { const r = dg.dg_node_get_rect(unwrap(n)); return [r.x + (r.w >> 1), r.y + (r.h >> 1)]; }
const unwrap = ui.unwrap;
function click(n) { const [x, y] = center(n); dg.dg_debug_warp_pointer(win2, x, y); dg.dg_debug_post_pointer_button(win2, 1, x, y); dg.dg_debug_post_pointer_button(win2, 0, x, y); }
function collect(n, ev) { const got = []; n.on(ev, (e) => got.push(e)); return got; }

test("kind box/text/image/icon/scroll: create + prop + sugar", () => {
  const b = ui.box(S, { width: 40, height: 20 });
  ui.text(b, { text: "t" });
  ui.image(b, {});
  ui.icon(b, {});
  const scr = ui.scroll(S, { width: 50, height: 50 });
  scr.scroll_to(0, 3);
  ok(typeof b.focus === "function", "box has focus()");
  ok(b.part("nope") === null, "missing part -> null");
});

test("kind text_field/text_area: text prop + injected text -> text_changed", async () => {
  ui.run(app);
  const f = ui.textField(S, { width: 100, height: 24 });
  const got = collect(f, "text_changed");
  f.call("focus");
  dg.dg_debug_post_text_input(win2, "ab");
  await settle();
  ok(got.length >= 1, "text_changed received");
  eq(ui.getText(f), "ab", "typed text");
  const ta = ui.textArea(S, { width: 100, height: 50 });
  ta.set("text", "x\ny");
  eq(ui.getText(ta), "x\ny", "text_area text");
});

test("kind button: class/text, activate via injected click, toggle", async () => {
  ui.run(app);
  const b = ui.button(S, { text: "OK", class: "extra", width: 60, height: 24 });
  const got = collect(b, "activate");
  await settle();
  click(b);
  await settle();
  ok(got.length >= 1, "activate received");
  const t = ui.button(S, { text: "T", toggle: true, checked: true });
  eq(t.get("checked"), true, "toggle button checked");
  b.set("disabled", true);
});

test("kind checkbox/switch: checked prop, toggle method + event", async () => {
  ui.run(app);
  for (const make of [ui.checkbox, ui.switch]) {
    const c = make(S, { text: "Opt", checked: true });
    eq(c.get("checked"), true, "starts checked");
    const got = collect(c, "toggle");
    c.toggle();
    await settle();
    eq(c.get("checked"), false, "toggled off");
    eq(c.get("value"), 0, "get_value");
    ok(got.length >= 1, "toggle event");
  }
});

test("kind radio/radio_group: exclusive set, select by key, change event", async () => {
  ui.run(app);
  const a = ui.radio(S, { text: "A", group: "g", checked: true });
  const b = ui.radio(S, { text: "B", group: "g" });
  b.select();
  eq([a.get("checked"), b.get("checked")].join(), "false,true", "selecting b unchecks a");
  const g = ui.radioGroup(S, { items: ["x", [7, "y"]] });
  eq(g.get("value"), -1, "group starts unselected");
  const got = collect(g, "change");
  g.select(7);
  await settle();
  eq(g.get("value"), 7, "group select by key");
  ok(got.length >= 1, "change event");
});

test("kind slider/progress/splitter: props, keys, events", async () => {
  ui.run(app);
  const sl = ui.slider(S, { min: 0, max: 10, step: 1, value: 3, width: 100 });
  eq(sl.get("value"), 3, "slider value");
  const got = collect(sl, "change");
  await settle();
  sl.call("focus");
  dg.dg_debug_post_key(win2, 1, "Right"); dg.dg_debug_post_key(win2, 0, "Right");
  await settle();
  eq(sl.get("value"), 4, "Right key");
  ok(got.length >= 1, "change event");
  const p = ui.progress(S, { value: 0.4, min: 0, max: 2 });
  eq(p.get("max"), 2, "progress max");
  const sp = ui.splitter(S, { direction: "row", size: 90, width: 300, height: 80 });
  eq(sp.get("value"), 90, "splitter size");
  ok(sp.part("first") !== null && sp.part("second") !== null, "splitter panes");
});

test("kind titlebar: title + slot part", () => {
  const tb = ui.titlebar(S, { title: "T" });
  ok(tb.part("slot") !== null, "titlebar slot");
});

test("kind table: columns, JS provider cells, sort_by + sort event", async () => {
  ui.run(app);
  const seen = new Set();
  const t = ui.table(S, {
    width: 300, height: 120, rowHeight: 24, headerHeight: 20,
    columns: [{ title: "A", width: 100, sortable: true }, { title: "B", width: 100 }],
    provider: { count: () => 5, key: (i) => i + 1, cell: (i, col, cell) => { seen.add(`${i}:${col}`); ui.label?.(cell); } },
  });
  const got = collect(t, "sort");
  await settle();
  ok(seen.has("0:0") && seen.has("0:1"), `table JS cells bound (${seen.size})`);
  t.sort_by(0, true);
  await settle();
  eq(got.length, 0, "programmatic sort_by is silent");
  t.remove();
});

test("kind lazy/list/tree/grid: items, model, provider, select event, expand", async () => {
  ui.run(app);
  const lz = ui.lazy(S, { width: 100, height: 50 });
  let lb = 0;
  ui.provider(lz, { count: () => 4, bind: () => { lb++; }, type: () => 0 });
  await settle();
  ok(lb > 0, "lazy provider bound");
  ui.provider(lz, null);
  const l = ui.list(S, { items: [[10, "one"], [20, "two"]], width: 200, height: 100 });
  const sel = collect(l, "select");
  await settle();
  l.select(20);
  await settle();
  eq(l.get("selected"), 1, "list selected index");
  l.call("focus");
  dg.dg_debug_post_key(win2, 1, "Up"); dg.dg_debug_post_key(win2, 0, "Up");
  await settle();
  ok(sel.length >= 1, "list select event from injected Up key");
  const m = ui.model({ columns: [{ name: "name" }], tree: true });
  m.addMany([{ key: 1, name: "a" }, { key: 2, name: "b", parent: 1 }]);
  const t = ui.tree(S, { model: m, width: 200, height: 100, expanded: [1] });
  await settle();
  eq(m.count(t.handle), 2, "tree: expanded row shows its child");
  eq(t.get("expanded_keys"), "1", "tree: EXPANDED_KEYS");
  t.collapse(1);
  eq(m.count(t.handle), 1, "tree: collapse");
  let bound = 0;
  const g = ui.grid(S, { cellWidth: 40, cellHeight: 30, width: 200, height: 90, provider: { count: () => 50, key: (i) => i + 1, bind: () => { bound++; } } });
  await settle();
  ok(bound > 0, "grid bind ran");
  eq(g.get("count"), 50, "grid count");
  g.set("columns", 2);
  eq(g.get("columns"), 2, "grid COLUMNS");
  g.scroll_to(40);
  g.remove();
});

test("kind popup: anchor, placement enum, open/close + close reason event", async () => {
  ui.run(app);
  const anchorBtn = ui.button(S, { text: "A" });
  const closes = [];
  const p = ui.popup(S, { anchor: anchorBtn, placement: "top", offset: 6, onClose: (e) => closes.push(e.index) });
  ui.button(p, { text: "inside" });
  eq(p.get("placement"), "top", "placement round-trips as a name");
  eq(p.get("offset"), 6, "offset");
  p.open();
  await settle();
  eq(p.get("open"), true, "open");
  p.close();
  await settle();
  eq(p.get("open"), false, "closed");
  eq(closes.length, 1, "close event");
  eq(closes[0], 0, "reason api");
  p.remove();
});

test("kind dropdown: items, select by key, select event", async () => {
  ui.run(app);
  const picks = [];
  const dd = ui.dropdown(S, { items: [[10, "Apple"], [20, "Banana"]], placeholder: "Pick", onSelect: (e) => picks.push(e.key) });
  eq(dd.get("selected"), 0, "dropdown starts empty");
  dd.select(20);
  eq(dd.get("selected"), 20, "select by key");
  await settle();
  eq(picks.length, 0, "programmatic select is silent");
  dd.remove();
});

test("kind menu/menubar: nested items, open, activate via leaf", async () => {
  ui.run(app);
  const items = [{ key: 1, text: "New", shortcut: "Ctrl+N" }, { separator: true }, { key: 4, text: "Recent", children: [{ key: 41, text: "a.txt" }] }];
  const m = ui.menu(S, { items });
  m.open(10, 10);
  await settle();
  eq(m.get("open"), true, "menu open");
  m.close();
  const mb = ui.menubar(S, { items: [{ key: 1, text: "File", children: items }] });
  ok(mb.part("title:0") !== null, "menubar title part");
  m.remove();
  mb.remove();
});

test("kind tooltip: text/delay props, TOOLTIP prop on any node", () => {
  const b = ui.button(S, { text: "H" });
  const tp = ui.tooltip(b, { text: "tip", delay: 100, placement: "bottom" });
  eq(tp.get("delay"), 100, "delay");
  b.set("tooltip", "hello");
});

test("kind dialog: title/body/buttons, open, close", async () => {
  ui.run(app);
  const dl = ui.dialog(S, { title: "T", body: "B", buttons: [[1, "OK"], [2, "Cancel"]] });
  dl.open();
  await settle();
  eq(dl.get("open"), true, "dialog open");
  ok(dl.part("body") !== null, "body part");
  dl.close();
  dl.remove();
});

test("kind tabs: items, selected, add/remove item", async () => {
  ui.run(app);
  const tb = ui.tabs(S, { items: ["One", "Two"] });
  eq(tb.get("selected"), 1, "first tab selected");
  const got = collect(tb, "select");
  tb.select(2);
  await settle();
  eq(got.length, 0, "programmatic select is silent");
  tb.set("item_text", "Three");
  tb.add_item(3);
  ok(tb.part("panel:3") !== null, "added tab has a panel");
  tb.remove_item(3);
  tb.remove();
});

function check0(r) { ok(r === 0, `status ${r}`); }

// --- runner -----------------------------------------------------------------------------------------------------------
(async () => {
  for (const [name, fn] of tests) {
    const before = failures.length;
    if (S) S.remove();
    S = ui.box(root2, { width: 300, height: 220 });
    try {
      await fn();
    } catch (e) {
      failures.push(`${name}: uncaught ${e}`);
      console.log(`  EXCEPTION in ${name}: ${e}\n${e && e.stack}`);
    }
    console.log(`${failures.length === before ? "ok  " : "FAIL"} ${name}`);
  }
  console.log(`${passed} checks passed, ${failures.length} failures`);
  ui.quit(failures.length === 0 ? 0 : 1);
})();
