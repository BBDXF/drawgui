// drawgui.js - the JS helper library of the drawgui QuickJS host.
//
//   import * as ui from "drawgui";
//
// Everything here is plain JS on top of the generated `dg` module (one
// function per C ABI function) and the host's `host` module. The C ABI is
// poll-based: the host loop (bindings/quickjs/src/host.cpp) pumps
// dg_wait_events()/dg_poll_events() on the main thread and calls the one
// handler registered by run() with an array of events; this file dispatches
// them to handlers registered with on(). JS never runs on another thread.
import * as dg from "dg";
import * as host from "host";

export { dg, host };

const K = dg.constants;

// --- constants ----------------------------------------------------------------

function group(prefix) {
  const out = {};
  for (const name of Object.keys(K)) {
    if (name.startsWith(prefix)) out[name.slice(prefix.length).toLowerCase()] = K[name];
  }
  return Object.freeze(out);
}

/** Event kinds by short name: EVENT.click === DG_EVENT_CLICK. */
export const EVENT = group("DG_EVENT_");
/** Node types by short name: NODE.button === DG_NODE_TYPE_BUTTON. */
export const NODE = group("DG_NODE_TYPE_");
export const ERR = group("DG_ERR_");
export const STYLE_LAYER = group("DG_STYLE_LAYER_");
/** Behaviour bits for dg.dg_node_set_behaviors(): BEHAVIOR.pressable/toggle/selectable/focusable. */
export const BEHAVIOR = group("DG_BEHAVIOR_");

/** Key codes of the "key" event's `x`: KEY.left/right/up/down/tab/enter/escape/space/... */
export const KEY = group("DG_KEY_");

const eventNameToKind = EVENT;

function kindOf(kind) {
  if (typeof kind === "number") return kind;
  const k = eventNameToKind[String(kind).toLowerCase()];
  if (k === undefined) throw new Error(`unknown event kind '${kind}'`);
  return k;
}

function nodeTypeOf(t) {
  if (typeof t === "number") return t;
  const v = NODE[String(t).toLowerCase()];
  if (v === undefined) throw new Error(`unknown node type '${t}'`);
  return v;
}

// --- errors ---------------------------------------------------------------------

export class DrawguiError extends Error {
  constructor(what, status) {
    super(`${what}: status ${status}: ${dg.dg_last_error() ?? ""}`);
    this.name = "DrawguiError";
    this.status = status;
  }
}

/** Throws DrawguiError when a status-returning ABI call failed (status < 0). */
export function check(status, what = "drawgui call") {
  if (typeof status === "object" && status !== null) status = status.status;
  if (status < 0) throw new DrawguiError(what, status);
  return status;
}

// --- app / window -------------------------------------------------------------------

/**
 * createApp({fontDir, fontFamily}) - dg_app_create + (optionally) the one font
 * family the app draws text with.
 */
let lastApp = null;

export function createApp(opts = {}) {
  const app = dg.dg_app_create(null);
  if (app === null) throw new Error(`dg_app_create failed: ${dg.dg_last_error()}`);
  lastApp = app;
  if (opts.fontFamily) {
    check(dg.dg_app_add_font(app, opts.fontDir ?? "", opts.fontFamily), "dg_app_add_font");
  }
  return app;
}

export function createWindow(app, opts = {}) {
  const w = dg.dg_window_create(app, {
    title: opts.title ?? "drawgui",
    width: opts.width ?? 640,
    height: opts.height ?? 480,
    background_argb: opts.background ?? 0xff202020,
    resizable: opts.resizable === false ? 0 : 1,
    min_width: opts.minWidth ?? 0,
    min_height: opts.minHeight ?? 0,
    max_width: opts.maxWidth ?? 0,
    max_height: opts.maxHeight ?? 0,
    // ABI 0.6: DG_WINDOW_FLAG_BORDERLESS - no system frame; see dg_titlebar_create().
    flags: opts.borderless ? 1 : 0,
  });
  if (w === null) throw new Error(`dg_window_create failed: ${dg.dg_last_error()}`);
  return w;
}

// --- properties -------------------------------------------------------------------------

/** 0xAARRGGBB number, or "#rgb" / "#rrggbb" / "#aarrggbb". */
/** Loads a stylesheet into a cascade layer (STYLE_LAYER.DEFAULT/THEME/APP; default APP). */
export function loadStyle(app, css, layer = K.DG_STYLE_LAYER_APP) {
  return dg.dg_app_load_stylesheet(app, css, layer);
}

export function color(v) {
  if (typeof v === "number") return v >>> 0;
  const m = /^#([0-9a-f]+)$/i.exec(v);
  if (m) {
    let h = m[1];
    if (h.length === 3) h = [...h].map((c) => c + c).join("");
    if (h.length === 6) return (0xff000000 | parseInt(h, 16)) >>> 0;
    if (h.length === 8) return parseInt(h, 16) >>> 0;
  }
  throw new Error(`bad color '${v}'`);
}

const STATES = ["normal", "hover", "active", "focus", "checked", "selected", "disabled"];

/**
 * setProp(node, "width", 120) - writes one property, picking the dg_value
 * shape from the property's type (dg.prop_info):
 *   float   number            length  number (px) | "50%" | "auto"
 *   color   see color()       enum    value name ("row") or ordinal
 *   bool    boolean           text    string (dg_node_set_text)
 * Optional 4th argument: a state slot ("hover" | "active" | "focus" | "checked" |
 * "selected" | "disabled", or a DG_STATE_* number): sets that slot's value
 * (dg_node_set_prop_state); default "normal". Visual props only.
 * gradient/shadow/transform/image properties have dedicated ABI setters and
 * are not reachable through this helper.
 */
export function setProp(node, name, v, state) {
  const info = dg.prop_info[name];
  if (!info) throw new Error(`unknown property '${name}'`);
  const slot = state === undefined ? 0 : typeof state === "string" ? STATES.indexOf(state) : state;
  if (slot < 0) throw new Error(`unknown state '${state}' (${STATES.join("|")})`);
  const put = slot === 0 ? dg.dg_node_set_prop : (n, id, val) => dg.dg_node_set_prop_state(n, id, slot, val);
  let r;
  switch (info.type) {
    case "float":
      r = put(node, info.id, { type: K.DG_VALUE_FLOAT, number: v });
      break;
    case "length":
      if (v === "auto") {
        r = put(node, info.id, { type: K.DG_VALUE_LENGTH, bits: K.DG_LENGTH_UNIT_AUTO });
      } else if (typeof v === "string" && v.endsWith("%")) {
        r = put(node, info.id, {
          type: K.DG_VALUE_LENGTH,
          number: parseFloat(v),
          bits: K.DG_LENGTH_UNIT_PERCENT,
        });
      } else {
        r = put(node, info.id, { type: K.DG_VALUE_LENGTH, number: v, bits: K.DG_LENGTH_UNIT_PX });
      }
      break;
    case "color":
      r = put(node, info.id, { type: K.DG_VALUE_COLOR, bits: color(v) });
      break;
    case "enum": {
      const ord = typeof v === "string" ? info.values.indexOf(v) : v;
      if (ord < 0) throw new Error(`'${v}' is not a value of ${name} (${info.values.join("|")})`);
      r = put(node, info.id, { type: K.DG_VALUE_ENUM, bits: ord });
      break;
    }
    case "bool":
      r = put(node, info.id, { type: K.DG_VALUE_BOOL, bits: v ? 1 : 0 });
      break;
    case "text":
      if (slot !== 0) throw new Error("text properties have no state slots");
      r = dg.dg_node_set_text(node, info.id, String(v));
      break;
    default:
      throw new Error(`property '${name}' (${info.type}) is not settable through setProp`);
  }
  return check(r, `set ${name}`);
}

// --- behaviour-built controls (BOX + class + dg_node_set_behaviors) -------------------------
// These use the default stylesheet's `.dg-button` / `.dg-checkbox` classes; the native
// NODE.button / NODE.checkbox types are untouched. `opts.app` overrides the app of the
// most recent createApp(); `opts.class` adds extra classes.

function behaviourBox(parent, opts, cls, mask) {
  const app = opts.app ?? lastApp;
  if (!app) throw new Error("no app: call createApp() first or pass opts.app");
  const node = dg.dg_node_create(app, K.DG_NODE_TYPE_BOX);
  if (node === null) throw new Error(`dg_node_create(box) failed: ${dg.dg_last_error()}`);
  check(dg.dg_node_insert_before(parent, node, null), "dg_node_insert_before"); // class/behaviours need a live node
  check(dg.dg_node_set_class(node, opts.class ? `${cls} ${opts.class}` : cls), "dg_node_set_class");
  if (mask) check(dg.dg_node_set_behaviors(node, mask), "dg_node_set_behaviors");
  return node;
}

/**
 * button(parent, {text, icon, class, toggle, checked, app}) - a pressable BOX styled as a
 * button; listen with on(node, "click"). `icon` is an image id (dg_image_load...). With
 * `toggle: true` (or `checked` given) it is a toggle button (.toggle) keeping :checked.
 */
export function button(parent, opts = {}) {
  const toggle = !!opts.toggle || opts.checked !== undefined;
  const cls = toggle ? "dg-button toggle" : "dg-button";
  const node = behaviourBox(parent, opts, cls, toggle ? BEHAVIOR.toggle : BEHAVIOR.pressable);
  const app = opts.app ?? lastApp;
  setProp(node, "direction", "row");
  setProp(node, "align", "center");
  setProp(node, "justify", "center");
  setProp(node, "gap", 6);
  setProp(node, "padding_l", 14);
  setProp(node, "padding_r", 14);
  setProp(node, "padding_t", 6);
  setProp(node, "padding_b", 6);
  setProp(node, "width", "auto");
  setProp(node, "height", "auto");
  if (opts.icon !== undefined) {
    const img = dg.dg_node_create(app, K.DG_NODE_TYPE_IMAGE);
    check(dg.dg_node_set_image_id(img, opts.icon), "dg_node_set_image_id");
    check(dg.dg_node_insert_before(node, img, null), "dg_node_insert_before");
  }
  if (opts.text !== undefined) {
    const label = dg.dg_node_create(app, K.DG_NODE_TYPE_LABEL);
    check(dg.dg_node_insert_before(node, label, null), "dg_node_insert_before");
    setText(label, opts.text);
  }
  if (toggle && opts.checked) setChecked(node, true);
  return node;
}

/**
 * checkbox(parent, {text, checked, class, app}) - a row with a toggle BOX (`.dg-checkbox`, the
 * returned node: listen with on(node, "click"), read getChecked(node)) and a label.
 */
export function checkbox(parent, opts = {}) {
  const app = opts.app ?? lastApp;
  const row = behaviourBox(parent, { app }, "dg-checkbox-row", 0);
  setProp(row, "direction", "row");
  setProp(row, "align", "center");
  setProp(row, "gap", 8);
  setProp(row, "width", "auto");
  setProp(row, "height", "auto");
  const box = behaviourBox(row, opts, "dg-checkbox", BEHAVIOR.toggle | BEHAVIOR.focusable);
  setProp(box, "width", 18);
  setProp(box, "height", 18);
  // Tick glyph: shown by `.dg-checkbox:checked .indicator` (transparent otherwise).
  const tick = dg.dg_node_create(app, K.DG_NODE_TYPE_LABEL);
  check(dg.dg_node_insert_before(box, tick, null), "dg_node_insert_before");
  check(dg.dg_node_set_class(tick, "indicator"), "dg_node_set_class");
  setText(tick, "\u2713");
  setProp(box, "direction", "row");
  setProp(box, "align", "center");
  setProp(box, "justify", "center");
  if (opts.checked) setChecked(box, true);
  if (opts.text !== undefined) {
    const label = dg.dg_node_create(app, K.DG_NODE_TYPE_LABEL);
    check(dg.dg_node_insert_before(row, label, null), "dg_node_insert_before");
    setText(label, opts.text);
  }
  return box;
}

function labelled(row, app, text) {
  if (text === undefined) return;
  const label = dg.dg_node_create(app, K.DG_NODE_TYPE_LABEL);
  check(dg.dg_node_insert_before(row, label, null), "dg_node_insert_before");
  setText(label, text);
}

function partBox(parent, app, cls) {
  const part = dg.dg_node_create(app, K.DG_NODE_TYPE_BOX);
  check(dg.dg_node_insert_before(parent, part, null), "dg_node_insert_before");
  check(dg.dg_node_set_class(part, cls), "dg_node_set_class");
  return part;
}

function rowBox(parent, app) {
  const row = behaviourBox(parent, { app }, "dg-control-row", 0);
  setProp(row, "direction", "row");
  setProp(row, "align", "center");
  setProp(row, "gap", 8);
  setProp(row, "width", "auto");
  setProp(row, "height", "auto");
  return row;
}

const radioGroups = new Map(); // group name -> [node]

/**
 * radio(parent, {text, checked, group, class, app}) - a row with a circular toggle BOX
 * (`.dg-radio`, returned; listen with on(node, "click")). Radios sharing `group` are exclusive:
 * selecting one unchecks the others (a click on the selected one keeps it selected).
 * Use radioSelect(node) / radioMove(node, +1|-1) for programmatic / keyboard-style moves.
 */
export function radio(parent, opts = {}) {
  const app = opts.app ?? lastApp;
  const row = rowBox(parent, app);
  const box = behaviourBox(row, opts, "dg-radio", BEHAVIOR.toggle | BEHAVIOR.focusable);
  setProp(box, "width", 18);
  setProp(box, "height", 18);
  setProp(box, "direction", "row");
  setProp(box, "align", "center");
  setProp(box, "justify", "center");
  partBox(box, app, "dot");
  labelled(row, app, opts.text);
  const group = opts.group ?? "";
  let list = radioGroups.get(group);
  if (!list) radioGroups.set(group, (list = []));
  list.push(box);
  radioMeta.set(box, { group, list });
  on(box, "click", () => radioSelect(box));
  keyNav(box, { prev: [KEY.left, KEY.up], next: [KEY.right, KEY.down] }, (delta) => {
    const to = radioMove(box, delta);
    dg.dg_node_focus(to);
  });
  if (opts.checked) radioSelect(box);
  return box;
}

const radioMeta = new Map();

/**
 * keyNav(node, {prev: [KEY...], next: [KEY...]}, fn) - the shared keyboard navigation of
 * behaviour controls: while `node` has focus, an unmodified press (or auto-repeat) of a `next`
 * key calls fn(+1), of a `prev` key fn(-1). Tab order (FOCUSABLE boxes) and the `:focus` ring
 * are the runtime's. Returns an unsubscribe function.
 */
export function keyNav(node, keys, fn) {
  check(dg.dg_node_set_key_events(node, 1), "dg_node_set_key_events");
  return on(node, "key", (e) => {
    if (e.clicks !== 1 || e.y !== 0) return;
    if (keys.next?.includes(e.x)) fn(1);
    else if (keys.prev?.includes(e.x)) fn(-1);
  });
}

/** Checks `node` and unchecks the others of its group. */
export function radioSelect(node) {
  const m = radioMeta.get(node);
  if (!m) throw new Error("not a radio");
  for (const n of m.list) setChecked(n, n === node);
}

/** Selects the next (+1) / previous (-1) radio of the group, wrapping; returns it. */
export function radioMove(node, delta) {
  const m = radioMeta.get(node);
  if (!m) throw new Error("not a radio");
  const i = m.list.indexOf(node);
  const next = m.list[(i + delta + m.list.length) % m.list.length];
  radioSelect(next);
  return next;
}

/** switch_(parent, {text, checked, class, app}) - `.dg-switch` toggle track + `.thumb` part. Exported as `switch`. */
export function switch_(parent, opts = {}) {
  const app = opts.app ?? lastApp;
  const row = rowBox(parent, app);
  const track = behaviourBox(row, opts, "dg-switch", BEHAVIOR.toggle | BEHAVIOR.focusable);
  setProp(track, "direction", "row");
  setProp(track, "align", "center");
  setProp(track, "width", 40);
  setProp(track, "height", 20);
  partBox(track, app, "thumb");
  if (opts.checked) setChecked(track, true);
  labelled(row, app, opts.text);
  return track;
}
export { switch_ as switch };

const progressFill = new Map();

/** progress(parent, {value 0..1, class, app}) - `.dg-progress` track with a `.fill` part. */
export function progress(parent, opts = {}) {
  const app = opts.app ?? lastApp;
  const track = behaviourBox(parent, opts, "dg-progress", 0);
  setProp(track, "direction", "row");
  setProp(track, "width", 200);
  setProp(track, "height", 4);
  const fill = partBox(track, app, "fill");
  setProp(fill, "height", "100%");
  progressFill.set(track, fill);
  setProgress(track, opts.value ?? 0);
  return track;
}

/** Sets a progress() value (clamped 0..1). */
export function setProgress(node, v) {
  const fill = progressFill.get(node);
  if (!fill) throw new Error("not a progress");
  const f = Math.min(1, Math.max(0, Number(v) || 0));
  setProp(fill, "width", `${f * 100}%`);
}

/** :checked of a behaviour-built toggle (button({toggle}) / checkbox()). */
export function getChecked(node) {
  const r = dg.dg_node_get_checked(node);
  check(r, "dg_node_get_checked");
  return r === 1;
}

/** Sets :checked of a toggle node (DG_PROP_CHECKED). */
export function setChecked(node, on) {
  setProp(node, "checked", !!on);
}

/** Text of a TEXT_FIELD / TEXT_AREA. */
export function getText(node) {
  const r = dg.dg_node_get_text(node);
  check(r, "dg_node_get_text");
  return r.text;
}

export function setText(node, text) {
  return check(dg.dg_node_set_text(node, K.DG_PROP_TEXT, String(text)), "dg_node_set_text");
}

export function getSlider(node) {
  const r = dg.dg_slider_get_value(node);
  check(r, "dg_slider_get_value");
  return r.out_value;
}

// --- declarative mounting + keyed reconciler -----------------------------------------------
//
// A spec is {type, key?, props?, text?, children?, ref?}. The C ABI has no
// reconciler of its own - dg_node_insert_before() MOVES a live node, which is
// the primitive a keyed reconciler needs, and this is that reconciler in JS:
// patch() matches old and new children by key (or by position when unkeyed),
// reuses the node when the type matches, writes only changed props, removes
// leftovers with dg_node_remove() and orders with dg_node_insert_before().

const STRUCTURAL = new Set(["type", "key", "children", "ref"]);

function specProps(spec) {
  const p = { ...(spec.props ?? {}) };
  if (spec.text !== undefined) p.text = spec.text;
  return p;
}

function applyProps(node, next, prev) {
  for (const name of Object.keys(next)) {
    if (prev && Object.is(prev[name], next[name])) continue;
    if (name === "text") setText(node, next[name]);
    else setProp(node, name, next[name]);
  }
}

function createNode(app, spec) {
  const node = dg.dg_node_create(app, nodeTypeOf(spec.type));
  if (node === null) throw new Error(`dg_node_create(${spec.type}) failed: ${dg.dg_last_error()}`);
  return node;
}

function mountChildren(app, m, specs) {
  m.children = [];
  for (const s of specs ?? []) {
    const c = mountInto(app, m.node, null, s);
    m.children.push(c);
  }
}

function mountInto(app, parent, ref, spec) {
  const node = createNode(app, spec);
  // attach FIRST: set_text/set_prop on text-ish widgets need a live node
  check(dg.dg_node_insert_before(parent, node, ref), "dg_node_insert_before");
  const props = specProps(spec);
  applyProps(node, props, null);
  const m = { node, spec, props, key: spec.key, type: spec.type, children: [] };
  if (spec.ref) spec.ref(node);
  mountChildren(app, m, spec.children);
  return m;
}

/** Builds `spec` (same shape as mount()) as the last child of the live node `parent`. Returns the node. */
export function append(app, parent, spec) {
  return mountInto(app, parent, null, spec).node;
}

/**
 * Lazy container over a LIST node `list` (dg_lazy_set): `count` rows whose height is
 * `rowHeight` px until they have been laid out (an ESTIMATE: rows size themselves from
 * their content, or from a `height` the build/bind sets; the engine measures them and keeps
 * the first visible row anchored), each an arbitrary subtree built on demand by a JS provider that the engine calls
 * synchronously during layout/scroll (so no stale frame is ever painted).
 *
 *   lazyList(app, list, {
 *     rowHeight: 40, count: 100000,
 *     rowType: (row) => (row % 10 === 0 ? "header" : "item"),   // optional; default: first type
 *     types: {
 *       item:   { build(root) { ...return state }, bind(state, row, root) { ... } },
 *       header: { ... },
 *     },
 *   })
 *
 * build(root) runs once per fresh row root (use append()/setProp() on `root` and its
 * children, return the controls you will rebind); bind() runs every time the row shows
 * data row `row`, on a fresh OR recycled subtree of that type. Only visible rows plus a
 * small margin exist; recycling is per type. Events from controls inside a row carry the
 * row in e.item; stateOf(row) returns that row's build() state to tell the controls apart.
 * A provider may only touch its own `root` subtree (anything else: DG_ERR_REENTRANT).
 */
export function lazyList(app, list, { rowHeight, count, rowType, types }) {
  const names = Object.keys(types);
  const states = new Map();
  let nextId = 1;
  const typeOf = (row) => {
    const i = rowType ? names.indexOf(rowType(row)) : 0;
    if (i < 0) throw new Error(`lazyList: rowType(${row}) is not one of ${names.join("|")}`);
    return i;
  };
  const stateAt = (root) => states.get(Number(dg.dg_node_get_user_data(root).out_value));
  const provider = (row, root, built) => {
    const t = typeOf(row);
    if (root === null) return t; // call 1: the row's type
    const def = types[names[t]];
    let st;
    if (built < 0) {
      st = def.build(root);
      const id = nextId++;
      states.set(id, st);
      check(dg.dg_node_set_user_data(root, id), "dg_node_set_user_data");
    } else {
      st = stateAt(root);
    }
    def.bind(st, row, root);
    return 0;
  };
  check(dg.dg_lazy_set(list, rowHeight, count, provider), "dg_lazy_set");
  // The engine trims row roots (scroll away, shrink): drop their build() state (ROW_RELEASED
  // carries the root's user data in e.y).
  on(list, "row_released", (e) => states.delete(e.y));
  return {
    // Selection (single; survives insert/remove/move/setKeys of a keyed list). The row root
    // and its descendants carry :hover/:selected/:focus. "list_select" fires on user changes.
    focus: () => dg.dg_node_focus(list),
    selected: () => dg.dg_list_get_selected(list),
    select: (row) => check(dg.dg_list_set_selected(list, row), "dg_list_set_selected"),
    // Scroll: offset in px, visible rows {first,last} (-1/-1 empty), scrollToRow(row, align)
    // with align "nearest" | "start" | "center" | "end".
    scrollOffset: () => dg.dg_node_get_scroll_offset(list).y,
    setScrollOffset: (y) => check(dg.dg_node_scroll_to(list, 0, y, 0), "dg_node_scroll_to"),
    range: () => {
      const r = dg.dg_lazy_get_range(list);
      return { first: r.out_first, last: r.out_last };
    },
    scrollToRow: (row, align = "nearest") =>
      check(
        dg.dg_lazy_scroll_to_row(list, row, { nearest: 0, start: 1, center: 2, end: 3 }[align] ?? align),
        "dg_lazy_scroll_to_row",
      ),
    setCount: (n) => check(dg.dg_lazy_set_count(list, n), "dg_lazy_set_count"),
    rebind: () => check(dg.dg_lazy_rebind(list), "dg_lazy_rebind"),
    stateOf: (row) => {
      const r = dg.dg_lazy_row_root(list, row);
      return r.value === null ? undefined : stateAt(r.value);
    },
    stats: () => dg.dg_lazy_get_stats(list),
    // Data changes (selection, measured heights and the scroll anchor stay stable):
    insert: (at, n) => check(dg.dg_lazy_insert(list, at, n), "dg_lazy_insert"),
    remove: (at, n) => check(dg.dg_lazy_remove(list, at, n), "dg_lazy_remove"),
    move: (from, n, to) => check(dg.dg_lazy_move(list, from, n, to), "dg_lazy_move"),
    // Optional unique row keys (BigInt/number, 0 = none): rows are matched by key afterwards.
    setKeys: (keys) => check(dg.dg_lazy_set_keys(list, keys, keys ? keys.length : 0), "dg_lazy_set_keys"),
  };
}

// Default header look: theme tokens + :hover/:active on sortable header cells. An app
// restyles it with its own stylesheet loaded later (.dg-th-row, .dg-th, .dg-sortable, .dg-th-div).
const TABLE_CSS = `
.dg-th-row { background-color: var(--color-surface-alt); }
.dg-th { color: var(--color-on-surface); font-weight: 600; }
.dg-th.dg-sortable:hover { background-color: var(--color-hover); }
.dg-th.dg-sortable:active { background-color: var(--color-pressed); }
.dg-th-div { background-color: var(--color-border-strong); }
.dg-th-div:hover, .dg-th-div:active { background-color: var(--color-primary); }
.dg-th-div.dg-fixed { background-color: transparent; }
.row:hover { background-color: var(--color-hover); }
.row:selected { background-color: var(--color-selected); }
`;
let tableStyled = false;
function loadTableStyle(app) {
  if (tableStyled) return;
  tableStyled = true;
  dg.dg_app_load_stylesheet(app, TABLE_CSS, K.DG_STYLE_LAYER_DEFAULT); // unknown tokens fall back; ignore partial-skip errors
}

/**
 * Table on the lazy container (doc/design/redesign.md, "Table"): a column model shared by a
 * header row and the lazy body, horizontal scrolling when the columns are wider than the
 * viewport (the header scrolls with the body, stays fixed vertically), resizable columns
 * (drag the header divider), sortable headers, arbitrary cell content.
 *
 *   const t = table(app, parent, {
 *     count: 100000, rowHeight: 40, headerHeight: 32,
 *     columns: [{ title: "Title", width: 200, min: 60, max: 600, flex: 1, resizable: true,
 *                 sortable: true, align: "left",
 *                 build(cellBox, col) { return state },      // once per fresh cell (optional)
 *                 bind(state, row, col, cellBox) { ... },     // every time it shows `row`
 *                 text: (row, col) => "..." }],              // default cell: a Label showing text()
 *     onSort(col, ascending) {}, onResize(col, width) {}, onSelect(row, activated) {},
 *     rowClass: (row) => "playing",   // extra classes of the row root (".row.playing"); re-evaluated on rebind()
 *   });
 *   t.setCount(n) t.rebind() t.insert/remove/move/setKeys   (as lazyList)
 *   t.selected() t.select(row) t.range() t.scrollToRow(row, align) t.scrollOffset() t.setScrollOffset(y)
 *   Rows are `.row` (+ rowClass): style `.row:hover`, `.row:selected`, `.row.playing`; the state also
 *   reaches the cells (`.cell:selected` style: give cells a class via build()).
 *   t.setSort(col, asc)  (indicator)   t.widths()   t.cellOf(e) -> {row, col} | null
 *   t.stateOf(row) -> {cells: [state per column]}  t.setColumnWidth(col, px)
 *
 * With no state to build, a cell is a Label; with build() the cell box is yours (a row
 * container sized to the column: add an Image, a Button, ...). Events from controls in a cell
 * carry the row in e.item; t.cellOf(e) names the column. The whole body stays one focus item:
 * Up/Down/PageUp/PageDown/Home/End select a row, Enter activates it (onSelect(row, true)).
 * Sizing: the table is a layout item (width/height 100% of its parent; pass grow:1 for a flex
 * child, or width/height in px). Flex columns re-fill on DG_EVENT_RESIZED; there is no resize().
 * The body's vertical scrollbar is pinned to the viewport edge, also while h-scrolled.
 */
export function table(app, parent, opts) {
  const cols = opts.columns.map((c) => ({
    title: "",
    width: 120,
    min: 24,
    max: 1e6,
    flex: 0,
    resizable: true,
    sortable: false,
    align: "left",
    ...c,
  }));
  // Size: a normal layout item (100% of the parent by default; give `grow`/`width`/`height`
  // to place it yourself). The viewport width arrives with DG_EVENT_RESIZED; flex columns
  // re-fill from it. opts.width / opts.height (px) are optional fixed sizes.
  let W = typeof opts.width === "number" ? opts.width : 0;
  const hh = opts.headerHeight ?? 32;
  const rh = opts.rowHeight ?? 36;
  const divW = 6;
  loadTableStyle(app);
  const clampW = (c, w) => Math.max(c.min, Math.min(c.max, Math.round(w)));
  const eff = cols.map((c) => clampW(c, c.width));
  const base = cols.map((c) => clampW(c, c.width)); // flex columns' unstretched width
  let version = 1;
  const total = () => eff.reduce((a, b) => a + b, 0);
  const layout = () => {
    cols.forEach((c, i) => {
      if (c.flex > 0) eff[i] = base[i];
    });
    const sum = total();
    const flex = cols.reduce((a, c) => a + (c.flex > 0 ? c.flex : 0), 0);
    if (sum < W && flex > 0) {
      const extra = W - sum;
      cols.forEach((c, i) => {
        if (c.flex > 0) eff[i] = clampW(c, eff[i] + Math.floor((extra * c.flex) / flex));
      });
    }
    ++version;
  };
  layout();
  const span = () => Math.max(total(), W);

  // ONE horizontal scroll viewport; the column inside holds the header row and the lazy body.
  // The body's own vertical bar is pinned to the viewport's right edge by the engine, so it
  // stays visible however wide the columns are.
  const sv = append(app, parent, {
    type: "scroll_view",
    props: {
      width: typeof opts.width === "number" ? opts.width : "100%",
      height: typeof opts.height === "number" ? opts.height : "100%",
      scroll_axis: "horizontal",
      ...(opts.grow !== undefined ? { grow: opts.grow } : {}),
    },
  });
  const inner = append(app, sv, { type: "box", props: { direction: "column", width: span(), height: "100%" } });
  const header = append(app, inner, {
    type: "box",
    props: { direction: "row", width: span(), height: hh, ...(opts.headerBackground ? { background_color: opts.headerBackground } : {}) },
  });
  check(dg.dg_node_set_class(header, "dg-th-row"), "dg_node_set_class");
  const hcells = [];
  const hlabels = [];
  const dividers = [];
  cols.forEach((c, i) => {
    const cell = append(app, header, { type: "box", props: { direction: "row", align: "center", width: eff[i], height: hh } });
    const label = append(app, cell, {
      type: "label",
      props: { grow: 1, height: hh, text_align: c.align, padding_l: 8, padding_r: 8 },
      text: c.title,
    });
    const div = append(app, cell, {
      type: "box",
      props: { width: divW, height: hh - 12, cursor: c.resizable ? "resize_ew" : "default" },
    });
    check(dg.dg_node_set_class(div, c.resizable ? "dg-th-div" : "dg-th-div dg-fixed"), "dg_node_set_class");
    check(dg.dg_node_set_class(cell, c.sortable ? "dg-th dg-sortable" : "dg-th"), "dg_node_set_class");
    if (c.resizable) check(dg.dg_node_set_drag_events(div, 1), "dg_node_set_drag_events");
    hcells.push(cell);
    hlabels.push(label);
    dividers.push(div);
  });
  const list = append(app, inner, { type: "list", props: { width: span(), grow: 1 } });

  let sortCol = -1;
  let sortAsc = true;
  const paintTitles = () =>
    cols.forEach((c, i) => setText(hlabels[i], c.title + (i === sortCol ? (sortAsc ? "  \u25B2" : "  \u25BC") : "")));
  const applyWidths = () => {
    const t = span();
    setProp(inner, "width", t);
    setProp(header, "width", t);
    setProp(list, "width", t);
    cols.forEach((_, i) => setProp(hcells[i], "width", eff[i]));
  };

  const rows = lazyList(app, list, {
    rowHeight: rh,
    count: opts.count,
    types: {
      row: {
        build(root) {
          setProp(root, "direction", "row");
          setProp(root, "height", rh);
          const st = { v: 0, boxes: [], cells: [] };
          cols.forEach((c, i) => {
            const box = append(app, root, {
              type: "box",
              props: { direction: "row", align: "center", width: eff[i], height: rh, padding_l: 8, padding_r: 8 },
            });
            st.boxes.push(box);
            st.cells.push(
              c.build
                ? c.build(box, i)
                : append(app, box, { type: "label", props: { grow: 1, text_align: c.align, height: rh - 8 } }),
            );
          });
          return st;
        },
        bind(st, row, root) {
          const cls = opts.rowClass ? `row ${opts.rowClass(row) ?? ""}`.trim() : "row";
          if (st.cls !== cls) {
            st.cls = cls;
            check(dg.dg_node_set_class(root, cls), "dg_node_set_class");
          }
          if (st.v !== version) {
            st.v = version;
            st.boxes.forEach((b, i) => setProp(b, "width", eff[i]));
          }
          cols.forEach((c, i) => {
            if (c.bind) c.bind(st.cells[i], row, i, st.boxes[i]);
            else setText(st.cells[i], c.text ? c.text(row, i) : "");
          });
        },
      },
    },
  });

  // header: sort on click, resize on divider drag
  // (a Label is not a widget, so it gets no CLICK: a press + release on it via DRAG events is the click)
  hlabels.forEach((lab, i) => {
    if (!cols[i].sortable) return;
    check(dg.dg_node_set_drag_events(hcells[i], 1), "dg_node_set_drag_events");
    let down = null;
    on(hcells[i], "drag", (e) => {
      if (e.clicks === 0) down = e.x;
      else if (e.clicks === 2 && down !== null) {
        const moved = Math.abs(e.x - down) > 4;
        down = null;
        if (moved) return;
        const asc = sortCol === i ? !sortAsc : true;
        sortCol = i;
        sortAsc = asc;
        paintTitles();
        if (opts.onSort) opts.onSort(i, asc);
      }
    });
  });
  let drag = null;
  const setWidth = (i, w) => {
    const nw = clampW(cols[i], w);
    if (nw === eff[i]) return false;
    eff[i] = nw;
    cols[i].flex = 0;
    base[i] = nw;
    ++version;
    applyWidths();
    rows.rebind();
    return true;
  };
  dividers.forEach((div, i) => {
    on(div, "drag", (e) => {
      if (e.clicks === 0) drag = { col: i, x: e.x, w: eff[i] };
      else if (drag && e.clicks === 1) setWidth(drag.col, drag.w + (e.x - drag.x));
      else if (drag && e.clicks === 2) {
        if (opts.onResize) opts.onResize(i, eff[i]);
        drag = null;
      }
    });
  });
  const fit = (w) => {
    if (w === W) return;
    W = w;
    layout();
    applyWidths();
    rows.rebind();
  };
  check(dg.dg_node_set_resize_events(sv, 1), "dg_node_set_resize_events");
  on(sv, "resized", (e) => fit(e.x));
  if (opts.onSelect) on(list, "list_select", (e) => opts.onSelect(e.x, e.clicks === 2));

  return {
    root: sv,
    list,
    header,
    ...rows,
    viewportWidth: () => W,
    widths: () => [...eff],
    setColumnWidth: (i, w) => setWidth(i, w),
    setSort(col, asc = true) {
      sortCol = col;
      sortAsc = asc;
      paintTitles();
    },
    cellOf(e) {
      if (e.item < 0) return null;
      const st = rows.stateOf(e.item);
      if (!st) return null;
      for (let i = 0; i < cols.length; ++i) {
        const cell = st.cells[i];
        if (cell === e.node || st.boxes[i] === e.node) return { row: e.item, col: i };
        if (cell !== null && typeof cell === "object" && Object.values(cell).includes(e.node)) {
          return { row: e.item, col: i };
        }
      }
      return null;
    },
  };
}

/** Mounts `spec` as the root of `window`. Returns the mounted tree for patch(). */
export function mount(app, window, spec) {
  const node = createNode(app, spec);
  check(dg.dg_window_set_root(window, node), "dg_window_set_root");
  const props = specProps(spec);
  applyProps(node, props, null);
  const m = { node, spec, props, key: spec.key, type: spec.type, children: [] };
  if (spec.ref) spec.ref(node);
  mountChildren(app, m, spec.children);
  m.app = app;
  return m;
}

function patchChildren(app, m, specs) {
  specs = specs ?? [];
  const old = m.children;
  const byKey = new Map();
  old.forEach((c, i) => {
    if (c.key !== undefined) byKey.set(c.key, c);
  });
  const used = new Set();
  const next = [];
  specs.forEach((s, i) => {
    let cand;
    if (s.key !== undefined) cand = byKey.get(s.key);
    else if (i < old.length && old[i].key === undefined) cand = old[i];
    if (cand && !used.has(cand) && cand.type === s.type) {
      used.add(cand);
      patchNode(app, cand, s);
      next.push(cand);
    } else {
      next.push({ spec: s, fresh: true });
    }
  });
  for (const c of old) {
    if (!used.has(c)) check(dg.dg_node_remove(c.node), "dg_node_remove");
  }
  // order: walk from the end so each insert has a settled `ref` (a node already in place)
  let ref = null;
  for (let i = next.length - 1; i >= 0; --i) {
    let c = next[i];
    if (c.fresh) {
      c = mountInto(app, m.node, ref, c.spec);
      next[i] = c;
    } else {
      check(dg.dg_node_insert_before(m.node, c.node, ref), "dg_node_insert_before");
    }
    ref = c.node;
  }
  m.children = next;
}

function patchNode(app, m, spec) {
  const props = specProps(spec);
  applyProps(m.node, props, m.props);
  m.props = props;
  m.spec = spec;
  if (spec.ref) spec.ref(m.node);
  patchChildren(app, m, spec.children);
}

/** Re-renders `mounted` (from mount()) to `spec` (same root type) in place. */
export function patch(mounted, spec) {
  if (mounted.type !== spec.type) throw new Error("patch(): root type changed; mount() again");
  patchNode(mounted.app, mounted, spec);
}

// --- events -----------------------------------------------------------------------------------

// handlers: target (node / window handle number, or "*") -> kind -> [fn]
const handlers = new Map();

/**
 * on(target, kind, fn) - target is a node handle, a window handle, or null for
 * "any". kind is a DG_EVENT_* number or its short name ("click", "slider_changed").
 * fn receives the event object. Returns an unsubscribe function.
 */
export function on(target, kind, fn) {
  const k = kindOf(kind);
  const t = target ?? "*";
  let byKind = handlers.get(t);
  if (!byKind) handlers.set(t, (byKind = new Map()));
  let list = byKind.get(k);
  if (!list) byKind.set(k, (list = []));
  list.push(fn);
  return () => {
    const i = list.indexOf(fn);
    if (i >= 0) list.splice(i, 1);
  };
}

/** Promise that resolves with the next matching event (then unsubscribes). */
export function once(target, kind) {
  return new Promise((resolve) => {
    const off = on(target, kind, (e) => {
      off();
      resolve(e);
    });
  });
}

function fire(t, e) {
  const byKind = handlers.get(t);
  const list = byKind && byKind.get(e.kind);
  if (!list) return false;
  for (const fn of [...list]) fn(e);
  return list.length > 0;
}

/** Dispatches one event: node handlers, then window handlers, then "*" handlers. */
export function dispatch(e) {
  if (e.node !== null) fire(e.node, e);
  if (e.window !== null) fire(e.window, e);
  fire("*", e);
}

/** Registers `app` with the host loop; events reach on() handlers from now on. */
export function run(app) {
  host.set_app(app);
  host.set_event_handler((events) => {
    for (const e of events) dispatch(e);
  });
}

export function quit(code = 0) {
  host.quit(code);
}

/** Promise-based sleep on the host's timers. */
export function sleep(ms) {
  return new Promise((resolve) => setTimeout(resolve, ms));
}

export const env = host.env;
export const argv = host.argv;

// --- component registry (ABI 0.19, doc/design/components.md section 11) ----------------------

/** Component kinds by short name: COMPONENT.box === DG_COMPONENT_BOX (also .scroll, .text_field ...). */
export const COMPONENT = group("DG_COMPONENT_");

function kindArg(k) {
  if (typeof k === "number") return [k, null];
  if (typeof k === "string") return [0, k];
  throw new TypeError("component kind must be a name or COMPONENT.* number");
}

/**
 * create(parent, nameOrKind, props) - dg_create(): a registered component appended to the live
 * `parent`. `props` ({width: 100, ...}) go through setProp() after creation (text props too).
 * Returns the node handle.
 */
export function create(parent, nameOrKind, props = {}) {
  const [kind, name] = kindArg(nameOrKind);
  const node = dg.dg_create(parent, kind, name, null, 0);
  if (node === null) throw new Error(`dg_create(${nameOrKind}) failed: ${dg.dg_last_error()}`);
  for (const [p, v] of Object.entries(props)) setProp(node, p, v);
  return node;
}

/** call(node, "scroll_to", x, y) - dg_call() by method name; unsupported/unknown -> DrawguiError. */
export function call(node, method, ...args) {
  const id = typeof method === "number" ? method : dg.dg_method_by_name(method);
  if (id < 0) throw new DrawguiError(`unknown method '${method}'`, K.DG_ERR_UNSUPPORTED);
  const vals = args.map((a) =>
    typeof a === "boolean" ? { type: K.DG_VALUE_BOOL, bits: a ? 1 : 0 } : { type: K.DG_VALUE_FLOAT, number: a });
  const r = dg.dg_call(node, id, vals[0] ?? null, vals.length, null);
  return check(typeof r === "object" && r !== null ? r.status : r, `call ${method}`);
}

/** listen(node, "select", fn) - like on() but validated against the node's component (dg_on()). */
export function listen(node, event, fn) {
  const id = typeof event === "number" ? event : dg.dg_event_by_name(event);
  if (id < 0) throw new DrawguiError(`unknown event '${event}'`, K.DG_ERR_UNSUPPORTED);
  check(dg.dg_on(node, id), `on ${event}`);
  return on(node, id, fn);
}

/** Declared members of a kind: {methods, events, props, parts}. */
export function componentInfo(nameOrKind) {
  const [k0, name] = kindArg(nameOrKind);
  const kind = k0 || dg.dg_kind_by_name(name);
  const d = dg.dg_component_info(kind);
  if (!d || d.status < 0) throw new Error(`unknown component '${nameOrKind}'`);
  const list = (cat, n, nameOf) => {
    const out = [];
    for (let i = 0; i < n; i++) {
      const r = dg.dg_component_decl(kind, cat, i);
      out.push(nameOf ? nameOf(r.out_id) : r.out_id);
    }
    return out;
  };
  return {
    kind,
    name: dg.dg_kind_name(kind),
    props: list(K.DG_MEMBER_PROP, d.out.n_props),
    events: list(K.DG_MEMBER_EVENT, d.out.n_events, (id) => dg.dg_event_name(id)),
    methods: list(K.DG_MEMBER_METHOD, d.out.n_methods, (id) => dg.dg_method_name(id)),
  };
}

/**
 * component(parent, nameOrKind, props) - create() wrapped in {handle, call, on, <method>...}:
 * sugar exposes only the methods the kind declares (box has focus(); scroll adds scroll_to()).
 */
export function component(parent, nameOrKind, props = {}) {
  const handle = create(parent, nameOrKind, props);
  const info = componentInfo(nameOrKind);
  const w = {
    handle,
    kind: info.kind,
    call: (m, ...a) => call(handle, m, ...a),
    on: (e, fn) => listen(handle, e, fn),
  };
  for (const m of info.methods) w[m] = (...a) => call(handle, m, ...a);
  return w;
}

const MODEL_COL = { text: "DG_MODEL_COL_TEXT", number: "DG_MODEL_COL_NUMBER", image: "DG_MODEL_COL_IMAGE", check: "DG_MODEL_COL_CHECK", user: "DG_MODEL_COL_USER" };

/**
 * model({columns: [{name, type}], tree}) - a dg_model (components.md section 13).
 * type: "text" | "number" | "image" | "check" | "user" (opaque id, not drawn/sorted/filtered).
 * Keys: positive integers, or strings (interned to integers here; keyFn(row, i) picks them, default
 * row.key ?? i + 1). Rows are objects {[column.name]: value, parent?: key}. Sort/filter are per
 * attached component (view): sort(list, "title", desc), filter(list, "text", ["title"]).
 */
export function model({ columns, tree = false }) {
  const types = columns.map((c) => K[MODEL_COL[c.type ?? "text"]]);
  const m = dg.dg_model_create(types, types.length, tree ? K.DG_MODEL_TREE : 0);
  if (m === null) throw new Error(`dg_model_create failed: ${dg.dg_last_error()}`);
  const names = columns.map((c) => c.name);
  const col = (f) => {
    const i = typeof f === "number" ? f : names.indexOf(f);
    if (i < 0 || i >= names.length) throw new Error(`unknown column '${f}'`);
    return i;
  };
  const known = new Set();
  const ids = new Map();
  const strs = new Map();
  let next = 2 ** 40;
  const k = (key) => {
    if (typeof key === "number") return key;
    if (!ids.has(key)) { ids.set(key, ++next); strs.set(next, key); }
    return ids.get(key);
  };
  const setField = (key, i, v) => {
    const t = columns[i].type ?? "text";
    if (t === "text") return dg.dg_model_set_text(m, key, i, String(v ?? ""));
    if (t === "number") return dg.dg_model_set_number(m, key, i, Number(v ?? 0));
    return dg.dg_model_set_id(m, key, i, typeof v === "boolean" ? (v ? 1 : 0) : (v ?? 0));
  };
  const setValues = (key, row) => {
    for (const f of Object.keys(row)) {
      const i = names.indexOf(f);
      if (i >= 0) check(setField(key, i, row[f]), `model set ${f}`);
    }
  };
  const addRow = (row, key) => {
    check(dg.dg_model_add(m, key, row.parent == null ? 0 : k(row.parent)), "model add");
    known.add(key);
    setValues(key, row);
  };
  const batch = (fn) => { dg.dg_model_batch(m, 1); try { fn(); } finally { dg.dg_model_batch(m, 0); } };
  const keyOf = (r, i, keyFn) => k(keyFn ? keyFn(r, i) : (r.key ?? i + 1));
  const w = {
    handle: m,
    key: k,
    keyName: (n) => strs.get(n) ?? n,
    batch,
    add: (row, keyFn) => addRow(row, keyOf(row, 0, keyFn)),
    addMany(rows, keyFn) {
      batch(() => {
        let pending = rows.map((r, i) => [r, keyOf(r, i, keyFn)]);
        while (pending.length) { // tree: parents may come later in the input
          const rest = [];
          for (const [r, key] of pending) {
            if (r.parent != null && !known.has(k(r.parent))) rest.push([r, key]);
            else addRow(r, key);
          }
          if (rest.length === pending.length) throw new Error("model: row parent not found");
          pending = rest;
        }
      });
    },
    setRows(rows, keyFn) { batch(() => { w.clear(); w.addMany(rows, keyFn); }); },
    update(key, values) { setValues(k(key), values); },
    remove: (key) => { check(dg.dg_model_remove(m, k(key)), "model remove"); known.delete(k(key)); },
    move: (key, parent = null, index = -1) => check(dg.dg_model_move(m, k(key), parent == null ? 0 : k(parent), index), "model move"),
    clear: () => { check(dg.dg_model_clear(m), "model clear"); known.clear(); },
    expand: (key, on = true) => check(dg.dg_model_set_expanded(m, k(key), on ? 1 : 0), "model expand"),
    columnWidth: (c, px) => check(dg.dg_model_set_column_width(m, col(c), px), "model width"),
    attach: (list) => check(dg.dg_model_attach(list, m), "model attach"),
    detach: (list) => check(dg.dg_model_attach(list, null), "model detach"),
    sort: (list, c, desc = false) => check(dg.dg_model_set_sort(m, list, c == null ? -1 : col(c), desc ? 1 : 0), "model sort"),
    filter: (list, text, cols = []) => check(dg.dg_model_set_filter(m, list, text, cols.map(col)), "model filter"),
    count: (list, total = false) => dg.dg_model_count(m, list, total ? 1 : 0),
    keyAt: (list, i) => { const r = dg.dg_model_key_at(m, list, i); return r.status === 0 ? w.keyName(r.out_key) : null; },
    indexOf: (list, key) => dg.dg_model_index_of(m, list, k(key)),
    select: (list, key) => check(dg.dg_model_select_key(m, list, k(key)), "model select"),
    selected: (list) => { const r = dg.dg_model_selected_key(m, list); return r.status === 0 && r.out_key !== 0 ? w.keyName(r.out_key) : null; },
    scrollTo: (list, key, align = 0) => check(dg.dg_model_scroll_to_key(m, list, k(key), align), "model scroll"),
    destroy: () => check(dg.dg_model_destroy(m), "model destroy"),
  };
  return w;
}
