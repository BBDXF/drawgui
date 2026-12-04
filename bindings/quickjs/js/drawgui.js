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
  // No fontDir/fontFamily = the OS default UI font (fontconfig "sans-serif" / Segoe UI / system font);
  // fontDir = deterministic mode (a fixed directory); DG_FONT_DIR / DG_FONT_FAMILY override either.
  const dir = opts.fontDir ?? host.env("DG_FONT_DIR") ?? "";
  const family = opts.fontFamily ?? host.env("DG_FONT_FAMILY") ?? "";
  if (opts.fontFamily || opts.fontDir || opts.systemFont !== false) {
    check(dg.dg_app_add_font(app, dir, family), "dg_app_add_font");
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

// --- component kinds as thin wrappers (C++ does the work: abi_controls.cpp, abi_toggle.cpp) -----------------

/**
 * button(parent, {text, icon, class, toggle, checked}) - thin wrapper over the BUTTON kind (pressable,
 * parts .label .icon); listen with on(node, "click" | "activate"). `icon` is an image id. With
 * `toggle: true` (or `checked` given) it is a toggle button (.toggle) keeping :checked.
 */
export function button(parent, opts = {}) {
  const toggle = !!opts.toggle || opts.checked !== undefined;
  const node = create(parent, "button", {});
  const cls = ["dg-button", toggle ? "toggle" : "", opts.class ?? ""].filter(Boolean).join(" ");
  check(dg.dg_node_set_class(node, cls), "dg_node_set_class");
  if (toggle) check(dg.dg_node_set_behaviors(node, BEHAVIOR.toggle), "dg_node_set_behaviors");
  if (opts.icon !== undefined) check(dg.dg_node_set_image_id(dg.dg_component_part(node, "icon"), opts.icon), "dg_node_set_image_id");
  if (opts.text !== undefined) setText(node, opts.text);
  if (toggle && opts.checked) setChecked(node, true);
  return node;
}

/**
 * checkbox(parent, {text, checked, class, app}) - thin wrapper over the CHECKBOX kind (C++: toggle
 * behaviour, parts .box .mark .label). Returns the component node: on(node, "click" | "toggle" |
 * "change"), getChecked(node).
 */
export function checkbox(parent, opts = {}) {
  return toggleKind(parent, "checkbox", "dg-checkbox box", opts);
}

function toggleKind(parent, kind, boxClass, opts) {
  const node = create(parent, kind, {});
  if (opts.class) check(dg.dg_node_set_class(dg.dg_component_part(node, "box"), `${boxClass} ${opts.class}`), "dg_node_set_class");
  if (opts.text !== undefined) setText(node, opts.text);
  if (opts.checked) setChecked(node, true);
  return node;
}

const groupIds = new Map(); // group name -> integer id (DG_PROP_RADIO_GROUP)

/**
 * radio(parent, {text, checked, group, value, class, app}) - thin wrapper over the RADIO kind.
 * Radios sharing `group` (a name) - or created inside a radioGroup() - are exclusive; arrow keys move
 * the selection (all in C++). Returns the component node (on "click" | "select" | "change").
 */
export function radio(parent, opts = {}) {
  const node = create(parent, "radio", {});
  if (opts.group !== undefined && opts.group !== "") {
    if (!groupIds.has(opts.group)) groupIds.set(opts.group, groupIds.size + 1);
    setProp(node, "radio_group", groupIds.get(opts.group));
  }
  if (opts.value !== undefined) setProp(node, "value", opts.value);
  if (opts.class) check(dg.dg_node_set_class(dg.dg_component_part(node, "box"), `dg-radio box ${opts.class}`), "dg_node_set_class");
  if (opts.text !== undefined) setText(node, opts.text);
  if (opts.checked) setChecked(node, true);
  return node;
}

/** radioGroup(parent, {items: ["a", [key, "b"]...], value}) - RADIO_GROUP kind; read with radioValue(). */
export function radioGroup(parent, opts = {}) {
  const node = create(parent, "radio_group", {});
  if (opts.items) {
    const lines = opts.items.map((it, i) => (Array.isArray(it) ? `${it[0]}\t${it[1]}` : String(it)));
    check(dg.dg_set_items(node, lines.join("\n")), "dg_set_items");
  }
  if (opts.value !== undefined) setProp(node, "value", opts.value);
  return node;
}

/** The selected key of a radioGroup() (-1 none), the key of a radio, 0/1 of a checkbox/switch. */
export function radioValue(node) {
  return call(node, "get_value");
}

/** keyNav(node, {prev, next}, fn) - generic key-driven navigation for JS-built controls (see KEY). */
export function keyNav(node, keys, fn) {
  check(dg.dg_node_set_key_events(node, 1), "dg_node_set_key_events");
  return on(node, "key", (e) => {
    if (e.clicks !== 1 || e.y !== 0) return;
    if (keys.next?.includes(e.x)) fn(1);
    else if (keys.prev?.includes(e.x)) fn(-1);
  });
}

/** Selects a radio (clears the others of its set). */
export function radioSelect(node) {
  call(node, "select");
}

/** Selects the next (+1) / previous (-1) radio of the set, wrapping; returns it. */
export function radioMove(node, delta) {
  const to = dg.dg_component_part(node, delta > 0 ? "next" : "prev");
  call(to, "select");
  return to;
}

/** switch_(parent, {text, checked, class}) - thin wrapper over the SWITCH kind (.track .thumb). Exported as `switch`. */
export function switch_(parent, opts = {}) {
  return toggleKind(parent, "switch", "dg-switch track", opts);
}
export { switch_ as switch };

/** progress(parent, {value 0..1, indeterminate, width}) - PROGRESS kind (native bar; indeterminate = endless sweep). */
export function progress(parent, opts = {}) {
  const node = create(parent, "progress", {});
  if (opts.width !== undefined) setProp(node, "width", opts.width);
  if (opts.min !== undefined) set(node, "min", opts.min);
  if (opts.max !== undefined) set(node, "max", opts.max);
  if (opts.indeterminate) setProp(node, "indeterminate", true);
  setProgress(node, opts.value ?? 0);
  return node;
}

/** Sets a progress() value (clamped to its min..max, default 0..1). */
export function setProgress(node, v) {
  const lo = get(node, "min"), hi = get(node, "max");
  setProp(node, "value", Math.min(hi, Math.max(lo, Number(v) || 0)));
}

/** slider(parent, {min, max, step, value, width}) - SLIDER kind (keys, drag native); on(node, "change") has e.value. */
export function slider(parent, opts = {}) {
  const node = create(parent, "slider", {});
  for (const [k, p] of [["min", "min_value"], ["max", "max_value"], ["step", "step"], ["width", "width"], ["value", "value"]]) {
    if (opts[k] !== undefined) setProp(node, p, opts[k]);
  }
  return node;
}

/**
 * splitter(parent, {direction: "row"|"column", size, width, height, grow}) - SPLITTER kind; put content in
 * splitterPanes(node) = [first, second]; on(node, "change") / "resize" report the first pane's size (e.value).
 */
export function splitter(parent, opts = {}) {
  const node = create(parent, "splitter", {});
  if (opts.orientation !== undefined) set(node, "orientation", opts.orientation);
  for (const [k, p] of [["direction", "direction"], ["width", "width"], ["height", "height"], ["grow", "grow"], ["size", "value"]]) {
    if (opts[k] !== undefined) setProp(node, p, opts[k]);
  }
  return node;
}
export function splitterPanes(node) {
  return [dg.dg_component_part(node, "first"), dg.dg_component_part(node, "second")];
}

/**
 * popup(parent, {anchor, placement: "bottom-start"|"bottom"|"bottom-end"|"top-start"|"top"|"top-end"|"left"|"right"|"auto",
 * offset, modal, dismiss, onOpen, onClose(e): e.index = "api"(0)|"outside"(1)|"escape"(2)|"parent"(3)}) - POPUP kind on the
 * window's overlay layer; put content with ui.create(popupNode, ...). popupOpen(node [, x, y]) / popupClose(node);
 * ui.get(node, "open").
 */
export function popup(parent, opts = {}) {
  const node = create(parent, "popup", {});
  if (opts.placement !== undefined) set(node, "placement", opts.placement);
  for (const k of ["offset", "modal", "dismiss"]) if (opts[k] !== undefined) set(node, k, opts[k]);
  if (opts.anchor) popupAnchor(node, opts.anchor);
  if (opts.onOpen) on(node, "open", opts.onOpen);
  if (opts.onClose) on(node, "close", opts.onClose);
  return node;
}
export function popupAnchor(node, anchor) { check(dg.dg_popup_set_anchor(node, anchor), "popupAnchor"); }
export function popupOpen(node, x, y) { return x === undefined ? call(node, "open") : call(node, "open", x, y); }
export function popupClose(node) { return call(node, "close"); }

// --- M9: overlay components (C++: DROPDOWN, MENU, MENUBAR, TOOLTIP, DIALOG, TABS) --------------------------------------
// items: ["text", ...] | [[key, "text"], ...] | [{key, text, shortcut, disabled, separator, children: [...]}] (menus nest);
// numeric keys (default index + 1). Or {model: ui.model(...)} (first text column = label; menus: tree-mode model).
function itemLines(items, depth = 0, out = []) {
  items.forEach((it, i) => {
    const o = Array.isArray(it) ? { key: it[0], text: it[1] } : typeof it === "string" ? { text: it } : it;
    const text = o.separator ? "-" : o.text;
    const fields = [o.key !== undefined ? String(o.key) : "", text];
    if (o.shortcut || o.disabled) fields.push(o.shortcut ?? "", o.disabled ? "d" : "");
    // a leading key only when given (the C++ parser reads `digits<TAB>label`)
    const line = o.key !== undefined ? fields.join("\t") : fields.slice(1).join("\t");
    out.push(">".repeat(depth) + line);
    if (o.children) itemLines(o.children, depth + 1, out);
  });
  return out;
}
function overlay(parent, kind, opts, props = {}) {
  const node = create(parent, kind, {});
  for (const k of ["width", "height", "grow"]) if (opts[k] !== undefined) setProp(node, k, opts[k]);
  for (const [k, v] of Object.entries(props)) if (v !== undefined) set(node, k, v);
  if (opts.model) opts.model.attach(node);
  else if (opts.items) check(dg.dg_set_items(node, itemLines(opts.items).join("\n")), "dg_set_items");
  if (opts.anchor) popupAnchor(node, opts.anchor);
  for (const [ev, k] of [["select", "onSelect"], ["change", "onChange"], ["activate", "onActivate"], ["open", "onOpen"], ["close", "onClose"]]) {
    if (opts[k]) on(node, ev, opts[k]);
  }
  if (opts.selected !== undefined) call(node, "select", opts.selected);
  return node;
}
/** dropdown(parent, {items | model, selected (key), placeholder, placement, width, onSelect(e), onChange(e), onOpen, onClose}); e.key = the item key. */
export function dropdown(parent, opts = {}) {
  return overlay(parent, "dropdown", opts, { placement: opts.placement, text: opts.placeholder });
}
/** menu(parent, {items | model, anchor, onActivate(e): e.key}) - popupOpen(menu [, x, y]) / popupClose(menu). */
export function menu(parent, opts = {}) {
  return overlay(parent, "menu", opts, { placement: opts.placement });
}
/** menubar(parent, {items (top level = titles, children = menus) | model, onActivate(e): e.key}). */
export function menubar(parent, opts = {}) {
  return overlay(parent, "menubar", opts);
}
/** tooltip(parent, {text, delay (ms), placement}) - shows over its parent after the delay. (setProp(node, "tooltip", text) does it for any node: ui.set(node, "tooltip", "text").) */
export function tooltip(parent, opts = {}) {
  return overlay(parent, "tooltip", opts, { text: opts.text, delay: opts.delay, placement: opts.placement });
}
/** dialog(parent, {title, body (text), buttons: ["OK", [key, "Cancel"]], onActivate(e): e.key, onClose(e)}) - body part: dialogBody(node); popupOpen/popupClose. */
export function dialog(parent, opts = {}) {
  const node = overlay(parent, "dialog", { ...opts, items: opts.buttons }, { text: opts.title, body: opts.body });
  return node;
}
export function dialogBody(node) { return dg.dg_component_part(node, "body"); }
/** tabs(parent, {items | model, selected, onSelect(e), onChange}); tabPanel(tabs, key) = the content box of a tab; tabs.add/remove via call(node, "add_item", key) / "remove_item". */
export function tabs(parent, opts = {}) {
  return overlay(parent, "tabs", opts);
}
export function tabPanel(node, key) { return dg.dg_component_part(node, key === undefined ? "panel" : `panel:${key}`); }
export function tabsAdd(node, text, key) {
  set(node, "item_text", text);
  return key === undefined ? call(node, "add_item") : call(node, "add_item", key);
}
export function tabsRemove(node, key) { return call(node, "remove_item", key); }

/** titlebar(parent, {title}) - TITLEBAR kind (the window's built-in title bar); titlebarSlot(node) is its free slot. */
export function titlebar(parent, opts = {}) {
  const node = create(parent, "titlebar", {});
  if (opts.title !== undefined) setText(node, opts.title);
  return node;
}
export function titlebarSlot(node) {
  return dg.dg_component_part(node, "slot");
}

/**
 * provider(node, p | null) - a JS-supplied provider for a TABLE (cells) or LIST/lazy (rows):
 * p = {count(), key?(i), type?(i), bind?(i, cell, built) (list), cell?(i, col, cell, rebind) (table)}.
 * The function lives on the node and is released with it (dg_set_provider_ex). refresh with call(node, "refresh").
 */
export function provider(node, p) {
  if (p === null || p === undefined) return check(dg.dg_set_provider_ex(node, null), "dg_set_provider_ex");
  const fn = (op, index, cell, built) => {
    switch (op) {
      case K.DG_PROVIDER_COUNT: return p.count();
      case K.DG_PROVIDER_KEY: return p.key ? p.key(index) : 0;
      case K.DG_PROVIDER_TYPE: return p.type ? p.type(index) : 0;
      case K.DG_PROVIDER_BIND: p.bind?.(index, cell, built); return 0;
      case K.DG_PROVIDER_CELL: p.cell?.(index, built & 0xffff, cell, (built & 0x40000000) !== 0); return 0;
      default: return 0;
    }
  };
  return check(dg.dg_set_provider_ex(node, fn), "dg_set_provider_ex");
}

/**
 * set(node, "expanded_keys", [1, 2]) / get(node, "columns") - component-level props (DG_PROP_COMPONENT_BASE+n:
 * expanded_keys lazy columns cell_width cell_height min_cell_width gap_cells orientation min max count selected).
 * Render props go through setProp(); set()/get() accept both for writing, only component props for reading.
 */
function compProp(name) {
  const id = dg.dg_prop_by_name(name);
  return id >= K.DG_PROP_COMPONENT_BASE ? id : -1;
}
const COMP_ENUMS = {
  orientation: ["horizontal", "vertical"],
  placement: ["bottom-start", "bottom", "bottom-end", "top-start", "top", "top-end", "left", "right", "auto"],
};
export function set(node, name, v) {
  const id = compProp(name);
  if (id < 0) return setProp(node, name, v);
  switch (dg.dg_prop_type(id)) {
    case K.DG_VALUE_TEXT:
      return check(dg.dg_node_set_text(node, id, Array.isArray(v) ? v.join(",") : String(v)), `set ${name}`);
    case K.DG_VALUE_BOOL:
      return check(dg.dg_node_set_prop(node, id, { type: K.DG_VALUE_BOOL, bits: v ? 1 : 0 }), `set ${name}`);
    case K.DG_VALUE_ENUM: {
      const ord = typeof v === "string" ? COMP_ENUMS[name].indexOf(v) : v;
      if (ord < 0) throw new Error(`'${v}' is not a value of ${name}`);
      return check(dg.dg_node_set_prop(node, id, { type: K.DG_VALUE_ENUM, bits: ord }), `set ${name}`);
    }
    default:
      return check(dg.dg_node_set_prop(node, id, { type: K.DG_VALUE_FLOAT, number: v }), `set ${name}`);
  }
}
export function get(node, name) {
  const id = compProp(name);
  if (id < 0) throw new Error(`'${name}' is not a component prop`);
  const t = dg.dg_prop_type(id);
  if (t === K.DG_VALUE_TEXT) {
    const r = dg.dg_node_get_prop_text(node, id);
    check(r.status, `get ${name}`);
    return r.text;
  }
  const r = dg.dg_node_get_prop(node, id);
  check(r.status, `get ${name}`);
  if (t === K.DG_VALUE_BOOL) return r.out.bits !== 0;
  if (t === K.DG_VALUE_ENUM) return COMP_ENUMS[name]?.[r.out.bits] ?? r.out.bits;
  return r.out.number;
}

function collection(parent, kind, opts, o = {}) {
  const node = create(parent, kind, {});
  for (const k of ["width", "height", "grow"]) if (opts[k] !== undefined) setProp(node, k, opts[k]);
  for (const [k, v] of Object.entries(o)) if (v !== undefined) set(node, k, v);
  if (opts.model) opts.model.attach(node);
  else if (opts.provider) provider(node, opts.provider);
  else if (opts.items) {
    const lines = opts.items.map((it) => (Array.isArray(it) ? `${it[0]}\t${it[1]}` : String(it)));
    check(dg.dg_set_items(node, lines.join("\n")), "dg_set_items");
  }
  if (opts.onSelect) on(node, "select", opts.onSelect);
  if (opts.onActivate) on(node, "activate", opts.onActivate);
  return node;
}

/** list(parent, {items | model | provider, rowHeight, width, height, grow, onSelect, onActivate}) - LIST kind. */
export function list(parent, opts = {}) {
  return collection(parent, "list", opts, { row_height: opts.rowHeight });
}

/**
 * tree(parent, {model (a tree ui.model), lazy, expanded: [keys], onSelect, onToggle(e): e.key, e.value 1 = expanded})
 * - TREE kind. Expand/collapse programmatically with call(node, "expand"|"collapse", key).
 */
export function tree(parent, opts = {}) {
  const node = collection(parent, "tree", { ...opts, model: undefined }, { row_height: opts.rowHeight, lazy: opts.lazy });
  if (opts.model) opts.model.attach(node);
  if (opts.expanded) set(node, "expanded_keys", opts.expanded.map((k) => (opts.model ? opts.model.key(k) : k)));
  if (opts.onToggle) on(node, "toggle", opts.onToggle);
  return node;
}

/** grid(parent, {model | provider | items, cellWidth, cellHeight, minWidth, columns, gap, ...}) - GRID kind (virtual, auto columns). */
export function grid(parent, opts = {}) {
  return collection(parent, "grid", opts, {
    cell_width: opts.cellWidth, cell_height: opts.cellHeight, min_cell_width: opts.minWidth, columns: opts.columns, gap_cells: opts.gap,
  });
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

/**
 * Table: a thin wrapper over the C++ TABLE component (ui.create("table"), doc/design/components.md
 * section 15). The C++ side owns the header (.header .cell .resizer), the column model (px /
 * min / max / flex fill), divider-drag resizing, header-click sorting, the horizontal scroll
 * with a sticky header and the body list (.row:hover / .row:selected from the default sheet).
 * This wrapper keeps the old option names and drives the body with JS row builders:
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
 *     model,                          // optional ui.model(): the C++ table shows it (default cells,
 *   });                               //   header click sorts the view) instead of count/text/bind
 *   t.setCount(n) t.rebind() t.insert/remove/move/setKeys   (as lazyList)
 *   t.selected() t.select(row) t.range() t.scrollToRow(row, align) t.scrollOffset() t.setScrollOffset(y)
 *   t.setSort(col, asc)  (indicator)   t.widths()   t.cellOf(e) -> {row, col} | null
 *   t.stateOf(row) -> {cells: [state per column]}  t.setColumnWidth(col, px)  t.sortBy(col, asc)
 *   t.root (the table node) t.header t.list (the body part)
 * Sizing: 100% of the parent by default (pass grow:1, or width/height in px).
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
  const rh = opts.rowHeight ?? 36;
  const hh = opts.headerHeight ?? 32;
  const sv = create(parent, "table", {
    ...(typeof opts.width === "number" ? { width: opts.width } : {}),
    ...(typeof opts.height === "number" ? { height: opts.height } : {}),
    ...(opts.grow !== undefined ? { grow: opts.grow } : {}),
  });
  const spec =
    `row_height=${rh} header_height=${hh}\n` +
    cols
      .map(
        (c) =>
          [c.title, c.width, c.min, c.max, c.flex, { left: "l", center: "c", right: "r" }[c.align] ?? "l",
           (c.sortable ? "s" : "") + (c.resizable ? "" : "f")].join("\t"),
      )
      .join("\n");
  check(dg.dg_set_columns(sv, spec), "dg_set_columns");
  const part = (n) => dg.dg_component_part(sv, n);
  const list = part("body");
  const header = part("header");

  // live column state mirrored from C++ (RESIZE events)
  let eff = cols.map((c) => Math.max(c.min, Math.min(c.max, c.width)));
  let W = 0;
  let version = 1;
  const sync = () => {
    const f = dg.dg_get_columns(sv).text.split("\t").map(Number);
    W = f[0];
    eff = f.slice(3);
    ++version;
  };
  sync();
  let silent = null;
  let sortCol = -1;
  let sortAsc = true;

  // JS cells go through ui.provider on the C++ table (DG_PROVIDER_CELL): the table builds one box per
  // column in each row, cell(i, col, box, rebind) fills it.
  let count = opts.count ?? 0;
  const boxState = new Map(); // cell box -> build() state
  const rowSt = new Map(); // row -> {boxes, cells} (last bind; visible rows are current)
  if (!opts.model) {
    provider(sv, {
      count: () => count,
      cell(row, c, box, rebind) {
        const col = cols[c];
        let st = boxState.get(box);
        if (!rebind || st === undefined) {
          st = col.build ? col.build(box, c) : append(app, box, { type: "label", props: { grow: 1, text_align: col.align, height: rh - 8 } });
          boxState.set(box, st);
        }
        let rs = rowSt.get(row);
        if (!rs) rowSt.set(row, (rs = { boxes: [], cells: [] }));
        rs.boxes[c] = box;
        rs.cells[c] = st;
        if (col.bind) col.bind(st, row, c, box);
        else setText(st, col.text ? col.text(row, c) : "");
        if (c === 0) applyRowClass(row);  // in bind: also on pure scroll (rows materialised/rebound)
      },
    });
  }
  const applyRowClass = (row) => {
    if (!opts.rowClass) return;
    const root = dg.dg_lazy_row_root(list, row).value;
    if (root === null) return;
    const cls = `row ${opts.rowClass(row) ?? ""}`.trim();
    check(dg.dg_node_set_class(root, cls), "dg_node_set_class");
  };
  const applyRowClasses = () => {
    if (!opts.rowClass) return;
    const r = dg.dg_lazy_get_range(list);
    for (let row = r.out_first; row >= 0 && row <= r.out_last; ++row) applyRowClass(row);
  };
  const rows = opts.model
    ? null
    : {
        focus: () => dg.dg_node_focus(list),
        selected: () => dg.dg_list_get_selected(list),
        select: (row) => check(dg.dg_list_set_selected(list, row), "dg_list_set_selected"),
        scrollOffset: () => dg.dg_node_get_scroll_offset(list).y,
        setScrollOffset: (y) => check(dg.dg_node_scroll_to(list, 0, y, 0), "dg_node_scroll_to"),
        range: () => {
          const r = dg.dg_lazy_get_range(list);
          return { first: r.out_first, last: r.out_last };
        },
        scrollToRow: (row, align = "nearest") => callOn("scroll_to", row, { nearest: 0, start: 1, center: 2, end: 3 }[align] ?? align),
        setCount: (n) => { count = n; check(dg.dg_call(sv, K.DG_METHOD_REFRESH, null).status, "refresh"); applyRowClasses(); },
        rebind: () => { check(dg.dg_call(sv, K.DG_METHOD_REFRESH, null).status, "refresh"); applyRowClasses(); },
        stateOf: (row) => {
          const r = dg.dg_lazy_get_range(list);
          return row >= r.out_first && row <= r.out_last ? rowSt.get(row) : undefined;
        },
        stats: () => dg.dg_lazy_get_stats(list),
        insert: (at, n) => { count += n; check(dg.dg_lazy_insert(list, at, n), "dg_lazy_insert"); },
        remove: (at, n) => { count -= n; check(dg.dg_lazy_remove(list, at, n), "dg_lazy_remove"); },
        move: (from, n, to) => check(dg.dg_lazy_move(list, from, n, to), "dg_lazy_move"),
        setKeys: (keys) => check(dg.dg_lazy_set_keys(list, keys, keys ? keys.length : 0), "dg_lazy_set_keys"),
      };
  if (opts.model) check(dg.dg_model_attach(sv, opts.model.handle), "model attach");

  on(sv, "resize", (e) => {
    sync();
    if (rows) rows.rebind();  // (the table re-binds its own cells on a width change; this re-applies row classes)
    if (e.index >= 0 && opts.onResize) opts.onResize(e.index, eff[e.index]);
  });
  on(sv, "sort", (e) => {
    const asc = e.value !== 0;
    sortCol = e.index;
    sortAsc = asc;
    if (silent && silent.col === e.index && silent.asc === asc) {
      silent = null;
      return;
    }
    if (opts.onSort) opts.onSort(e.index, asc);
  });
  if (opts.onSelect) on(list, "list_select", (e) => opts.onSelect(e.x, e.clicks === 2));
  const callOn = (method, ...args) => call(sv, method, ...args);

  return {
    root: sv,
    list,
    header,
    ...(rows ?? {
      focus: () => dg.dg_node_focus(list),
      selected: () => dg.dg_list_get_selected(list),
      select: (row) => check(dg.dg_list_set_selected(list, row), "dg_list_set_selected"),
      scrollOffset: () => dg.dg_node_get_scroll_offset(list).y,
      setScrollOffset: (y) => check(dg.dg_node_scroll_to(list, 0, y, 0), "dg_node_scroll_to"),
      rebind: () => check(dg.dg_call(sv, K.DG_METHOD_REFRESH, null).status, "refresh"),
      stats: () => dg.dg_lazy_get_stats(list),
    }),
    viewportWidth: () => W,
    widths: () => [...eff],
    setColumnWidth: (i, w) => callOn("set_column_width", i, Math.round(w)),
    sortBy: (col, asc = true) => callOn("sort_by", col, !!asc),
    setSort(col, asc = true) {
      // indicator only: no onSort callback
      silent = { col, asc };
      callOn("sort_by", col, !!asc);
      sortCol = col;
      sortAsc = asc;
    },
    cellOf(e) {
      if (!rows || e.item < 0) return null;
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
  const r = dg.dg_call(node, id, args);
  check(r.status, `call ${method}`);
  return r.ret;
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
