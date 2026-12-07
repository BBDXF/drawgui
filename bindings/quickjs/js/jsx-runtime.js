// drawgui/jsx-runtime (also importable as "drawgui/jsx") - SolidJS-style JSX without a virtual DOM.
//
// Design: jsx() returns a cheap *descriptor* {$$dg, type, props}; nothing is created until it is mounted,
// either by render(() => <App/>, parentNode) or as a child of an element that is being mounted. Mounting
// creates each node once (ui.create) and wires fine-grained effects:
//   - function-valued props (not onXxx)  -> reactive (drawgui/reactive bind); onXxx -> event handlers
//   - ref={(node) => ...}; `key` is ignored; children: strings/numbers (-> `text` prop of text-like kinds
//     text/button/checkbox/radio/switch/tooltip, otherwise a <text> node), nested elements, arrays/fragments,
//     and functions `{() => ...}` (dynamic regions: re-run when their signals change)
//   - function components (props) => child run once, untracked, in the current owner scope
//   - <Show when fallback>, <For each key>{(item, index) => ...}</For>: regions that insert/remove nodes in place
// Limits: a dynamic region's content is replaced wholesale (use Show/For for keyed reuse); For keys must be
// unique; regions inside an element you node.remove() by hand are only released with their owner scope.
import * as dg from "dg";
import { create, wrap } from "drawgui";
import { effect, untrack, onCleanup, createRoot, signal, runMounting, onMount } from "drawgui/reactive";
export { onMount };

const TEXT_KINDS = new Set(["text", "button", "checkbox", "radio", "switch", "tooltip"]);
const isDesc = (v) => v !== null && typeof v === "object" && v.$$dg === 1;
const isPrim = (v) => typeof v === "string" || typeof v === "number";
const read = (v) => (typeof v === "function" ? v() : v);
const EMPTY = { first: () => null, all: () => [], remove() {} };

export function jsx(type, props, key) {
  return { $$dg: 1, type, props: props || {}, key };
}
export const jsxs = jsx, jsxDEV = jsx;
export function Fragment(props) { return props.children; }

export function Show(props) {
  const on = typeof props.when === "function" ? props.when : () => props.when;
  const flag = signal(false); // memoise: only a truthiness change remounts
  effect(() => { flag.set(!!on()); });
  return () => (flag() ? props.children : props.fallback);
}
export function For(props) { return { $$dg: 1, type: For, props }; }

function flatten(c, out = []) {
  if (Array.isArray(c)) c.forEach((x) => flatten(x, out)); else if (c !== undefined && c !== null && c !== false && c !== true) out.push(c);
  return out;
}
const snake = (s) => s.replace(/[A-Z]/g, (m) => "_" + m.toLowerCase());

function placeBefore(parent, node, ref) {
  if (ref) dg.dg_node_insert_before(parent.handle, node.handle, ref.handle);
}
function firstOf(parts, from) {
  for (let i = from; i < parts.length; i++) { const f = parts[i].first(); if (f) return f; }
  return null;
}

function mountItem(parent, item, refFn) {
  if (item === undefined || item === null || typeof item === "boolean") return EMPTY;
  // Whitespace-only text between sibling elements (`<a/> {/* c */}`) is JSX formatting, not content: mounting
  // it would add a visible empty label to the flow (and eat height from a 100% column).
  if (typeof item === "string" && item.trim() === "") return EMPTY;
  if (Array.isArray(item)) {
    const parts = [];
    item.forEach((it, i) => { parts.push(EMPTY); parts[i] = mountItem(parent, it, () => firstOf(parts, i + 1) || refFn()); });
    return {
      first: () => firstOf(parts, 0),
      all: () => parts.flatMap((p) => p.all()),
      remove() { parts.forEach((p) => p.remove()); },
    };
  }
  if (isPrim(item)) return mountNode(parent, "text", { text: String(item) }, refFn);
  if (typeof item === "function") return mountDynamic(parent, item, refFn);
  if (isDesc(item)) {
    if (typeof item.type === "function") {
      if (item.type === For) return mountFor(parent, item.props, refFn);
      return mountItem(parent, untrack(() => item.type(item.props)), refFn);
    }
    return mountElement(parent, item, refFn);
  }
  if (item && typeof item.handle !== "undefined") { // an already-created Node
    placeBefore(parent, item, refFn());
    return { first: () => item, all: () => [item], remove() { item.remove(); } };
  }
  throw new Error("drawgui/jsx: cannot render child " + String(item));
}

function mountNode(parent, kind, props, refFn, kids, ref) {
  const node = create(parent, kind, props);
  placeBefore(parent, node, refFn());
  if (kids && kids.length) mountItem(node, kids, () => null);
  if (ref) ref(node);
  return { first: () => node, all: () => [node], remove() { node.remove(); }, node };
}

function mountElement(parent, d, refFn) {
  const { children, ref, key, ...rest } = d.props;
  void key;
  const kind = String(d.type) === "switch_" ? "switch" : snake(String(d.type));
  let kids = flatten(children);
  if (TEXT_KINDS.has(kind) && kids.length && !("text" in rest) && kids.every((k) => isPrim(k) || typeof k === "function")) {
    rest.text = kids.length === 1 && isPrim(kids[0]) ? String(kids[0]) : () => kids.map((k) => String(read(k) ?? "")).join("");
    kids = [];
  }
  return mountNode(parent, kind, rest, refFn, kids, ref);
}

function mountDynamic(parent, fn, refFn) {
  let inner = null, isText = false;
  const stop = effect(() => {
    const v = fn();
    runMounting(() => untrack(() => {
      if (isText && isPrim(v)) { inner.node.set("text", String(v)); return; }
      if (inner) inner.remove();
      inner = mountItem(parent, v, refFn);
      isText = isPrim(v);
    }));
  });
  return {
    first: () => (inner ? inner.first() : null),
    all: () => (inner ? inner.all() : []),
    remove() { stop(); if (inner) inner.remove(); inner = null; },
  };
}

function mountFor(parent, props, refFn) {
  const keyFn = props.key || ((item) => item);
  const render = props.children;
  let cache = new Map(); // key -> {part, dispose, idx}
  let order = []; // keys in current DOM order
  const stop = effect(() => {
    const list = read(props.each) || [];
    runMounting(() => untrack(() => {
      const next = new Map(), keys = [];
      list.forEach((item, i) => { const k = keyFn(item, i); keys.push(k); next.set(k, item); });
      for (const [k, e] of cache) if (!next.has(k)) { e.part.remove(); e.dispose(); cache.delete(k); }
      const kept = order.filter((k) => cache.has(k));
      const created = [];
      keys.forEach((k, i) => {
        const e = cache.get(k);
        if (e) { e.idx.set(i); return; }
        const item = list[i];
        const ent = createRoot((dispose) => {
          const idx = signal(i);
          return { idx, dispose, part: mountItem(parent, render(item, idx), refFn) };
        });
        cache.set(k, ent); created.push(k);
      });
      const actual = kept.concat(created);
      if (actual.length !== keys.length || actual.some((k, i) => k !== keys[i])) {
        let ref = refFn();
        for (let i = keys.length - 1; i >= 0; i--) {
          const ns = cache.get(keys[i]).part.all();
          for (let j = ns.length - 1; j >= 0; j--) { placeBefore(parent, ns[j], ref); ref = ns[j]; }
        }
      }
      order = keys;
    }));
  });
  const parts = () => order.map((k) => cache.get(k).part);
  const release = () => { stop(); for (const e of cache.values()) e.dispose(); };
  onCleanup(release);
  return {
    first: () => firstOf(parts(), 0),
    all: () => parts().flatMap((p) => p.all()),
    remove() { release(); for (const e of cache.values()) e.part.remove(); cache = new Map(); order = []; },
  };
}

/** render(() => <App/>, parent) - mounts into `parent` (Node or handle); returns dispose (removes what it created). */
export function render(fn, parent) {
  const p = wrap(parent);
  return createRoot((dispose) => {
    const part = runMounting(() => mountItem(p, untrack(fn), () => null));
    return () => { part.remove(); dispose(); };
  });
}
