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

import { bind, nodeScope, disposeNodeScope } from "drawgui/reactive";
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
    // A missing family/directory does not stop the app: the C layer warns once and the OS
    // default font stays the default (dg.dg_app_get_font_warnings() lists the warnings).
    const status = dg.dg_app_add_font(app, dir, family);
    if (status !== 0 && dir !== "" && typeof console !== "undefined") {
      console.error(`drawgui: ${dg.dg_last_error()}`);
    }
  }
  return app;
}

export function createWindow(app, opts = {}) {
  const w = dg.dg_window_create(app, {
    title: opts.title ?? "drawgui",
    width: opts.width ?? 640,
    height: opts.height ?? 480,
    background_argb: opts.background ?? 0, // 0 = the theme's color.surface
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

/** App-tier theme tokens: theme-format JSON (string or object) merged over the theme. */
export function setTokens(app, json) {
  const text = typeof json === "string" ? json : JSON.stringify(json);
  return dg.dg_app_set_tokens(app, text);
}

/**
 * Loads a stylesheet from a LOCATION (pack-relative path through the mounted / embedded packs, else a file-system
 * path). Returns 0 on success, ERR.NOT_FOUND when absent (check with resExists first for optional files).
 */
export function loadStyleFile(app, location, layer = K.DG_STYLE_LAYER_APP) {
  return dg.dg_app_load_stylesheet_file(app, location, layer);
}

/** App-tier tokens from a theme-format JSON file at a LOCATION (same resolution as loadStyleFile). */
export function setTokensFile(app, location) {
  return dg.dg_app_set_tokens_file(app, location);
}

/**
 * Applies a theme PAIR from a directory-like location: <location>/theme.json (partial tokens) + optional
 * <location>/user.css (THEME layer). Replaces the previous pair live. 0 ok, ERR.NOT_FOUND when both are missing.
 */
export function applyThemePair(app, location) {
  return dg.dg_app_apply_theme_pair(app, location);
}

/** true when `location` resolves (pack path or file) - the check for optional user files. */
export function resExists(app, location) {
  return dg.dg_res_exists(app, location) === 1;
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
 * gradient: { angle, stops: [[offset, color], ...] } or null to clear (dg_node_set_gradient).
 * shadow/transform/image properties have dedicated ABI setters and
 * are not reachable through this helper.
 */
export function setProp(node, name, v, state) {
  node = unwrap(node);
  if (state === undefined && compProp(name) >= 0) return setNamed(node, name, v);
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
    case "gradient": {
      // null clears; { angle, stops: [[offset, color], ...] } (angle in degrees: 0 = left to right, 90 = top to bottom)
      if (slot !== 0) throw new Error("background_gradient has no state slots");
      if (v === null || v === false) {
        r = dg.dg_node_set_gradient(node, info.id, 0, null, null, 0);
        break;
      }
      const stops = v.stops ?? [];
      r = dg.dg_node_set_gradient(
        node, info.id, v.angle ?? 90,
        new Float32Array(stops.map((t) => (Array.isArray(t) ? t[0] : t.offset))),
        new Uint32Array(stops.map((t) => color(Array.isArray(t) ? t[1] : t.color))),
        stops.length,
      );
      break;
    }
    default:
      throw new Error(`property '${name}' (${info.type}) is not settable through setProp`);
  }
  return check(r, `set ${name}`);
}

// --- generated component layer (M10a, doc/design/components.md section 22) ---------------------------------
//
// Everything below is driven by the C++ registry (dg_component_info / dg_component_decl / dg_method_info /
// dg_prop_by_name): one Node wrapper class per kind whose sugar methods are exactly the kind's declared
// methods, and one constructor per kind (ui.button(parent, props) ...). There is no per-component logic.

/** Unwraps a Node wrapper to its raw dg_node handle (raw handles pass through). */
export function unwrap(n) {
  return n instanceof Node ? n.handle : n;
}

const snake = (s) => s.replace(/[A-Z]/g, (c) => "_" + c.toLowerCase());

/** Component kinds by short name: COMPONENT.box === DG_COMPONENT_BOX (also .scroll, .text_field ...). */
export const COMPONENT = group("DG_COMPONENT_");

function kindArg(k) {
  if (typeof k === "number") return [k, null];
  if (typeof k === "string") return [0, k];
  throw new TypeError("component kind must be a name or COMPONENT.* number");
}

/** Declared members of a kind: {kind, name, props (names), events, methods, parts}. */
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
    props: list(K.DG_MEMBER_PROP, d.out.n_props, (id) => dg.dg_prop_name(id)),
    events: list(K.DG_MEMBER_EVENT, d.out.n_events, (id) => dg.dg_event_name(id)),
    methods: list(K.DG_MEMBER_METHOD, d.out.n_methods, (id) => dg.dg_method_name(id)),
  };
}

// property aliases per kind: the friendly option name -> the registry prop name
const ALIAS = {
  slider: { min: "min_value", max: "max_value" },
  splitter: { size: "value" },
  dropdown: { placeholder: "text" },
  dialog: { title: "text", buttons: "items" },
  titlebar: { title: "text" },
  grid: { minWidth: "min_cell_width", gap: "gap_cells" },
};
// class of the kind node (button) or of its `box` part (toggles), kept when the app adds its own classes
const BASE_CLASS = { button: ["", "dg-button"], checkbox: ["box", "dg-checkbox box"], radio: ["box", "dg-radio box"], switch: ["box", "dg-switch track"] };
const ITEM_KINDS = new Set(["list", "tree", "grid", "dropdown", "menu", "menubar", "tabs", "dialog", "radio_group"]);
const SELECT_KINDS = new Set(["dropdown", "tabs"]); // `selected` = select(key) (list/tree/grid: read-only prop)
const groupIds = new Map(); // radio group name -> integer id (DG_PROP_RADIO_GROUP)

// items: ["text", ...] | [[key, "text"], ...] | [{key, text, shortcut, disabled, separator, children: [...]}] (menus nest)
function itemLines(items, depth = 0, out = []) {
  items.forEach((it) => {
    const o = Array.isArray(it) ? { key: it[0], text: it[1] } : typeof it === "string" ? { text: it } : it;
    const text = o.separator ? "-" : o.text;
    const fields = [o.key !== undefined ? String(o.key) : "", text];
    if (o.shortcut || o.disabled) fields.push(o.shortcut ?? "", o.disabled ? "d" : "");
    out.push(">".repeat(depth) + (o.key !== undefined ? fields.join("\t") : fields.slice(1).join("\t")));
    if (o.children) itemLines(o.children, depth + 1, out);
  });
  return out;
}

const COMP_ENUMS = {
  orientation: ["horizontal", "vertical"],
  placement: ["bottom-start", "bottom", "bottom-end", "top-start", "top", "top-end", "left", "right", "auto"],
};

function compProp(name) {
  const id = dg.dg_prop_by_name(name);
  return id >= K.DG_PROP_COMPONENT_BASE ? id : -1;
}

function setNamed(node, name, v) {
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

function getNamed(node, name) {
  const id = compProp(name);
  if (id >= 0) {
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
  if (name === "checked") {
    const r = dg.dg_node_get_checked(node);
    check(r, "get checked");
    return r === 1;
  }
  if (name === "text") return getText(node);
  if (name === "value") return call(node, "get_value");
  throw new Error(`'${name}' cannot be read`);
}

/** set(node, "expanded_keys", [1, 2]) - one prop by name (render or component prop; Node or raw handle). */
export function set(node, name, v) {
  return setNamed(unwrap(node), name, v);
}
/** get(node, "selected") - component props, plus checked / text / value (GET_VALUE). */
export function get(node, name) {
  return getNamed(unwrap(node), name);
}

/** call(node, "scroll_to", x, y) - dg_call() by method name; unsupported/unknown -> DrawguiError. */
export function call(node, method, ...args) {
  const id = typeof method === "number" ? method : dg.dg_method_by_name(method);
  if (id < 0) throw new DrawguiError(`unknown method '${method}'`, K.DG_ERR_UNSUPPORTED);
  const r = dg.dg_call(unwrap(node), id, args);
  check(r.status, `call ${method}`);
  return r.ret;
}

/** listen(node, "select", fn) - like on() but validated against the node's component (dg_on()). */
export function listen(node, event, fn) {
  const id = typeof event === "number" ? event : dg.dg_event_by_name(snake(event));
  if (id < 0) throw new DrawguiError(`unknown event '${event}'`, K.DG_ERR_UNSUPPORTED);
  check(dg.dg_on(unwrap(node), id), `on ${event}`);
  return on(node, id, fn);
}

/**
 * provider(node, p | null) - a JS-supplied provider for a TABLE (cells) or LIST/lazy (rows):
 * p = {count(), key?(i), type?(i), bind?(i, cell, built) (list), cell?(i, col, cell, rebind) (table)}.
 * The function lives on the node and is released with it (dg_set_provider_ex). refresh with node.refresh().
 */
export function provider(node, p) {
  node = unwrap(node);
  if (p === null || p === undefined) return check(dg.dg_set_provider_ex(node, null), "dg_set_provider_ex");
  const fn = (op, index, cell, built) => {
    switch (op) {
      case K.DG_PROVIDER_COUNT: return p.count();
      case K.DG_PROVIDER_KEY: return p.key ? p.key(index) : 0;
      case K.DG_PROVIDER_TYPE: return p.type ? p.type(index) : 0;
      case K.DG_PROVIDER_BIND: p.bind?.(index, wrap(cell), built); return 0;
      case K.DG_PROVIDER_CELL: p.cell?.(index, built & 0xffff, wrap(cell), (built & 0x40000000) !== 0); return 0;
      default: return 0;
    }
  };
  return check(dg.dg_set_provider_ex(node, fn), "dg_set_provider_ex");
}

const ctors = new Map(); // kind id -> Node subclass
function ctorOf(kind) {
  let C = ctors.get(kind);
  if (C) return C;
  C = class extends Node {};
  const info = componentInfo(kind);
  C.kindName = info.name;
  for (const m of info.methods) if (!(m in Node.prototype)) C.prototype[m] = function (...a) { return call(this.handle, m, ...a); };
  ctors.set(kind, C);
  return C;
}

/**
 * One JS object per node: {handle, kind}, set/get/on/call/part + sugar methods for the methods the kind
 * declares (button.focus(), table.sort_by(col, asc), popup.open(), dropdown.select(key) ...).
 */
export class Node {
  constructor(handle, kind) {
    this.handle = handle;
    this.kind = kind ?? 0;
  }
  /** set("text", "x") or set({text: "x", rowHeight: 40, onSelect: fn}) */
  set(name, v) {
    if (typeof name === "object") {
      if (Object.keys(name).some((k) => isReactive(k, name[k]))) bind(this, name); else applyNodeProps(this, name);
      return this;
    }
    if (isReactive(name, v)) bind(this, { [name]: v }); else applyProp(this, name, v);
    return this;
  }
  get(name) { return getNamed(this.handle, name); }
  /** on("select", fn) - validated against the kind's declared events; returns an unsubscribe function. */
  on(event, fn) { return listen(this.handle, event, fn); }
  call(method, ...args) { return call(this.handle, method, ...args); }
  /** A named part (dg_component_part) as a generic Node, or null. */
  part(name) {
    const p = dg.dg_component_part(this.handle, name);
    return p === null || p === undefined ? null : new Node(p, 0);
  }
  /**
   * setImageRGBA(buf, w, h, stride?, format?) - raw straight-alpha 32-bit pixels (ArrayBuffer or
   * typed array, row-major, stride >= w*4, default w*4) shown in an IMAGE/BOX node with no
   * PNG/JPEG encoding - the path for a host's own decoded frames (mpv software render). format
   * 1 = BGRA8888 (default, the platform's own order), 2 = RGBA8888. The buffer is copied before
   * returning, so the caller may reuse it for the next frame. Returns the status.
   */
  setImageRGBA(buf, w, h, stride = w * 4, format = 1) {
    return check(dg.dg_node_set_image_rgba(this.handle, buf, w, h, stride, format), "dg_node_set_image_rgba");
  }
  remove() { disposeNodeScope(this); return check(dg.dg_node_remove(this.handle), "dg_node_remove"); }
  get kindName() { return dg.dg_kind_name(this.kind); }
}

/** Wraps a raw node handle (e.g. `e.node` of an event) as a generic Node. */
export function wrap(handle) {
  return handle === null || handle === undefined ? null : handle instanceof Node ? handle : new Node(handle, 0);
}

function isReactive(a, b) {
  return typeof b === "function" && !/^on[A-Z]/.test(a);
}
const ORDER = ["rowHeight", "headerHeight", "columns", "model", "provider", "items", "buttons"];
function sortedKeys(props) {
  const keys = Object.keys(props).filter((k) => props[k] !== undefined);
  const rank = (k) => (ORDER.includes(k) ? ORDER.indexOf(k) : /^on[A-Z]/.test(k) ? 98 : k === "selected" || k === "expanded" ? 99 : 50);
  return keys.sort((a, b) => rank(a) - rank(b));
}
function applyNodeProps(node, props) {
  for (const k of sortedKeys(props)) applyProp(node, k, props[k]);
}

function tableSpec(node) {
  const t = node._tbl;
  if (!t.columns) return;
  const al = { left: "l", center: "c", right: "r" };
  const rows = t.columns.map((c) => [c.title ?? "", c.width ?? 120, c.min ?? 24, c.max ?? 1e6, c.flex ?? 0, al[c.align] ?? "l", (c.sortable ? "s" : "") + (c.resizable === false ? "f" : "")].join("\t"));
  check(dg.dg_set_columns(node.handle, `row_height=${t.rowHeight ?? 36} header_height=${t.headerHeight ?? 32}\n${rows.join("\n")}`), "dg_set_columns");
}

function applyProp(node, name, v) {
  if (v === undefined) return;
  const h = node.handle;
  const kn = node.constructor.kindName;
  if (typeof v === "function" && /^on[A-Z]/.test(name)) { node.on(name[2].toLowerCase() + name.slice(3), v); return; }
  name = ALIAS[kn]?.[name] ?? name;
  if (kn === "table" && (name === "columns" || name === "rowHeight" || name === "headerHeight")) {
    (node._tbl ??= {})[name] = v;
    tableSpec(node);
    return;
  }
  switch (name) {
    case "model": node._model = v; check(dg.dg_model_attach(h, v.handle), "model attach"); return;
    case "provider": provider(h, v); return;
    case "items": check(dg.dg_set_items(h, itemLines(v).join("\n")), "dg_set_items"); return;
    case "anchor": check(dg.dg_popup_set_anchor(h, unwrap(v)), "popup anchor"); return;
    case "class": {
      const [part, base] = BASE_CLASS[kn] ?? [null, ""];
      const target = part ? dg.dg_component_part(h, part) : h;
      check(dg.dg_node_set_class(target, [base, v].filter(Boolean).join(" ")), "dg_node_set_class");
      return;
    }
    case "icon": check(dg.dg_node_set_image_id(dg.dg_component_part(h, "icon"), v), "dg_node_set_image_id"); return;
    case "toggle": if (v) { dg.dg_node_set_behaviors(h, BEHAVIOR.toggle); dg.dg_node_set_class(h, "dg-button toggle"); } return;
    case "text": setText(h, v); return;
    case "selected": if (SELECT_KINDS.has(kn)) { call(h, "select", v); return; } break;
    case "expanded": setNamed(h, "expanded_keys", v.map((k) => (node._model ? node._model.key(k) : k))); return;
    case "group":
      if (v !== "") {
        if (!groupIds.has(v)) groupIds.set(v, groupIds.size + 1);
        setNamed(h, "radio_group", groupIds.get(v));
      }
      return;
    default: break;
  }
  setNamed(h, snake(name), v);
}

/**
 * create(parent, nameOrKind, props) - dg_create() of a registered kind appended to the live `parent`
 * (Node or raw handle); `props` are set by name (camelCase accepted) in a sensible order: columns / model /
 * provider / items first, onXxx handlers (-> node.on("xxx")), then selected. Returns a Node.
 */
export function create(parent, nameOrKind, props = {}) {
  const [k0, name] = kindArg(nameOrKind);
  const h = dg.dg_create(unwrap(parent), k0, name, null, 0);
  if (h === null) throw new Error(`dg_create(${nameOrKind}) failed: ${dg.dg_last_error()}`);
  const node = new (ctorOf(k0 || dg.dg_kind_by_name(name)))(h, k0 || dg.dg_kind_by_name(name));
  if (Object.keys(props).some((k) => isReactive(k, props[k]))) {
    if (parent instanceof Node) { nodeScope(parent); nodeScope(node, parent); }
    for (const k of sortedKeys(props)) bind(node, { [k]: props[k] });
  } else applyNodeProps(node, props);
  return node;
}

/**
 * register(name, spec) - dg_register_component(): an app-defined kind. spec = {props:[{name,type}], events:[names],
 * methods:[{name,min,max,ret}], create(node), set_prop(node, prop, value), call(node, method, args)}. Returns a
 * factory (parent, props) => Node, the same as ui.button; ui.create(parent, name) works too.
 */
export function register(name, spec = {}) {
  const kind = dg.dg_register_component(name, spec);
  if (kind < 0) throw new DrawguiError(`dg_register_component(${name}) failed: ${dg.dg_last_error()}`, kind);
  return (parent, props = {}) => create(parent, name, props);
}

/** emit(node, event, index, key, value) - dg_component_emit() from a registered component's callbacks. */
export function emit(node, event, index = 0, key = 0, value = 0) {
  const id = typeof event === "number" ? event : dg.dg_event_by_name(snake(event));
  check(dg.dg_component_emit(unwrap(node), id, index, key, value), `emit ${event}`);
}

// ui.<kind>(parent, props): generated from the registry (every built-in kind that is registered).
function kindFn(name) {
  return (parent, props = {}) => create(parent, name, props);
}
export const box = kindFn("box"), text = kindFn("text"), image = kindFn("image"), icon = kindFn("icon"), scroll = kindFn("scroll"),
  lazy = kindFn("lazy"), textField = kindFn("text_field"), textArea = kindFn("text_area"), table = kindFn("table"),
  checkbox = kindFn("checkbox"), radio = kindFn("radio"), radioGroup = kindFn("radio_group"), switch_ = kindFn("switch"),
  button = kindFn("button"), slider = kindFn("slider"), progress = kindFn("progress"), splitter = kindFn("splitter"),
  titlebar = kindFn("titlebar"), list = kindFn("list"), tree = kindFn("tree"), grid = kindFn("grid"), popup = kindFn("popup"),
  dropdown = kindFn("dropdown"), menu = kindFn("menu"), menubar = kindFn("menubar"), tooltip = kindFn("tooltip"),
  dialog = kindFn("dialog"), tabs = kindFn("tabs"), stack = kindFn("stack");
export { switch_ as switch, textField as text_field, textArea as text_area, radioGroup as radio_group };

/** Text of a TEXT_FIELD / TEXT_AREA (or a kind's label). */
export function getText(node) {
  const r = dg.dg_node_get_text(unwrap(node));
  check(r, "dg_node_get_text");
  return r.text;
}

export function setText(node, text) {
  return check(dg.dg_node_set_text(unwrap(node), K.DG_PROP_TEXT, String(text)), "dg_node_set_text");
}

/** Value of a native slider node (call(node, "get_value")). */
export function getSlider(node) {
  return call(node, "get_value");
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
  return mountInto(app, unwrap(parent), null, spec).node;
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
  target = unwrap(target);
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
  target = unwrap(target);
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
    attach: (list) => check(dg.dg_model_attach(unwrap(list), m), "model attach"),
    detach: (list) => check(dg.dg_model_attach(unwrap(list), null), "model detach"),
    sort: (list, c, desc = false) => check(dg.dg_model_set_sort(m, unwrap(list), c == null ? -1 : col(c), desc ? 1 : 0), "model sort"),
    filter: (list, text, cols = []) => check(dg.dg_model_set_filter(m, unwrap(list), text, cols.map(col)), "model filter"),
    count: (list, total = false) => dg.dg_model_count(m, unwrap(list), total ? 1 : 0),
    keyAt: (list, i) => { const r = dg.dg_model_key_at(m, unwrap(list), i); return r.status === 0 ? w.keyName(r.out_key) : null; },
    indexOf: (list, key) => dg.dg_model_index_of(m, unwrap(list), k(key)),
    select: (list, key) => check(dg.dg_model_select_key(m, unwrap(list), k(key)), "model select"),
    selected: (list) => { const r = dg.dg_model_selected_key(m, unwrap(list)); return r.status === 0 && r.out_key !== 0 ? w.keyName(r.out_key) : null; },
    scrollTo: (list, key, align = 0) => check(dg.dg_model_scroll_to_key(m, unwrap(list), k(key), align), "model scroll"),
    destroy: () => check(dg.dg_model_destroy(m), "model destroy"),
  };
  return w;
}
