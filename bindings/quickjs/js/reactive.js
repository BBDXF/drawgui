// drawgui/reactive - fine-grained reactivity (signals, computed, effects) for the QuickJS layer.
// Synchronous propagation; effects flush once per batch in creation order; computeds are lazy
// and pull-based, so diamond dependencies never produce glitches.

let current = null; // running effect/computed (dependency tracker)
let owner = null; // current owner scope (root or effect)
let batchDepth = 0;
let nextId = 1;
let queue = [];
let flushing = false;

function link(sub, src) { src.subs.add(sub); sub.deps.add(src); }
function unlinkDeps(sub) { for (const d of sub.deps) d.subs.delete(sub); sub.deps.clear(); }

function notify(src, forced) {
  for (const s of [...src.subs]) {
    if (s.isEffect) { if (!s.queued && !s.dead) { s.queued = true; queue.push(s); } }
    else if (!s.stale) {
      s.stale = true;
      if (s.subs.size === 0) continue; // unobserved: stay lazy
      // observed: recompute now so unchanged values (per equals) stop propagating
      const old = s.value;
      try { s.pull(); } catch (_) { notify(s, forced); continue; }
      if (forced || s.equals === false || !s.equals(old, s.value)) notify(s, forced);
    }
  }
}
function flush() {
  if (flushing || batchDepth > 0) return;
  flushing = true;
  let runs = 0;
  try {
    while (queue.length) {
      queue.sort((a, b) => a.id - b.id);
      const e = queue.shift();
      e.queued = false;
      if (e.dead) continue;
      if (++runs > 10000) { queue = []; throw new Error("drawgui/reactive: cycle detected (effects keep re-triggering)"); }
      runEffect(e);
    }
  } finally {
    flushing = false;
    for (const e of queue) e.queued = false;
    queue = [];
  }
}

function disposeScope(s) {
  const kids = s.children; s.children = [];
  for (const k of kids) disposeNode(k);
  const cl = s.cleanups; s.cleanups = [];
  for (const f of cl.reverse()) f();
}
function disposeNode(n) {
  if (n.dead) return;
  n.dead = true;
  disposeScope(n);
  unlinkDeps(n);
  if (n.parent) { const i = n.parent.children.indexOf(n); if (i >= 0) n.parent.children.splice(i, 1); }
}
function scope(parent) { return { id: nextId++, parent, children: [], cleanups: [], dead: false, deps: new Set(), subs: new Set() }; }

function runEffect(e) {
  disposeScope(e);
  unlinkDeps(e);
  const pc = current, po = owner;
  current = e; owner = e;
  try {
    const r = e.fn();
    if (typeof r === "function") e.cleanups.push(r);
  } finally { current = pc; owner = po; }
}

const isEq = (o) => (o && o.equals !== undefined ? o.equals : Object.is);

/** signal(v, {equals}) - equals defaults to Object.is; `equals: false` always notifies. */
export function signal(v, opts) {
  const s = { value: v, subs: new Set() };
  const eq = isEq(opts);
  const g = () => { if (current) link(current, s); return s.value; };
  g.peek = () => s.value;
  g.set = (nv) => {
    if (eq !== false && eq(nv, s.value)) return nv;
    s.value = nv;
    notify(s);
    flush();
    return nv;
  };
  g.update = (fn) => g.set(fn(s.value));
  /** Mutate the value in place (array push, object field...) then notify regardless of identity/equals. */
  g.mutate = (fn) => { const r = fn(s.value); notify(s, true); flush(); return r; };
  return g;
}

/** computed(fn, {equals}) - downstream only reruns when the value changes per equals (default Object.is). */
export function computed(fn, opts) {
  const c = { stale: true, running: false, value: undefined, deps: new Set(), subs: new Set(), isEffect: false, equals: isEq(opts) };
  c.pull = () => {
    if (c.running) throw new Error("drawgui/reactive: cycle detected in computed");
    if (c.stale) {
      unlinkDeps(c);
      const pc = current; current = c; c.running = true;
      try { c.value = fn(); c.stale = false; } finally { current = pc; c.running = false; }
    }
  };
  const g = () => {
    c.pull();
    if (current) link(current, c);
    return c.value;
  };
  g.peek = () => untrack(g);
  if (owner) owner.cleanups.push(() => { unlinkDeps(c); c.stale = true; });
  return g;
}

export function effect(fn) {
  const e = scope(owner);
  e.fn = fn; e.isEffect = true; e.queued = false;
  if (owner) owner.children.push(e);
  batchDepth++;
  try { runEffect(e); } catch (err) { disposeNode(e); throw err; } finally { batchDepth--; }
  flush();
  return () => disposeNode(e);
}

export function batch(fn) {
  batchDepth++;
  try { return fn(); } finally { batchDepth--; flush(); }
}

export function untrack(fn) {
  const pc = current; current = null;
  try { return fn(); } finally { current = pc; }
}

export function onCleanup(fn) { if (owner) owner.cleanups.push(fn); }

export function createRoot(fn) {
  const r = scope(null);
  r.isRoot = true;
  const po = owner, pc = current;
  owner = r; current = null;
  try { return fn(() => disposeNode(r)); } finally { owner = po; current = pc; }
}

/** Owner scope of a Node (created lazily; child nodes hang under their parent's scope). */
export function nodeScope(node, parentNode) {
  if (!node._rx) {
    const p = parentNode && parentNode._rx;
    node._rx = scope(p || null);
    node._rx.isRoot = true;
    if (p) p.children.push(node._rx);
  }
  return node._rx;
}
export function disposeNodeScope(node) { if (node._rx) disposeNode(node._rx); }

/** bind(node, props): function-valued props (not onXxx) become effects calling node.set(name, v()). */
export function bind(node, props) {
  const sc = nodeScope(node);
  const plain = {}, fns = [];
  for (const k of Object.keys(props)) {
    const v = props[k];
    if (typeof v === "function" && !/^on[A-Z]/.test(k)) fns.push(k); else plain[k] = v;
  }
  node.set(plain);
  const po = owner; owner = sc;
  try { for (const k of fns) { const f = props[k]; effect(() => { node.set(k, f()); }); } } finally { owner = po; }
  return node;
}

// onMount support: render()/dynamic regions collect callbacks and flush them once the subtree is attached.
let mountQueue = null;
/** Runs fn(), then every onMount callback registered during it (after fn returned, i.e. nodes exist). */
export function runMounting(fn) {
  if (mountQueue) return fn();
  const q = mountQueue = [];
  let r;
  try { r = fn(); } finally { mountQueue = null; }
  for (let i = 0; i < q.length; i++) {
    const m = q[i], po = owner, pc = current;
    owner = m.owner; current = null;
    try { const c = m.fn(); if (typeof c === "function" && owner) owner.cleanups.push(c); } finally { owner = po; current = pc; }
  }
  return r;
}
/** onMount(fn) - runs untracked after the enclosing render / Show / For branch is mounted; may return a cleanup. */
export function onMount(fn) {
  if (mountQueue) mountQueue.push({ fn, owner });
  else untrack(() => { const c = fn(); if (typeof c === "function" && owner) owner.cleanups.push(c); });
}
