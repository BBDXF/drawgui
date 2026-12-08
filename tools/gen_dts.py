"""Generate bindings/quickjs/drawgui.d.ts (types of `import * as ui from "drawgui"`).

Called from tools/gen_qjs.py (same --check/no_drift flow). Output = the hand-written
bindings/quickjs/js/drawgui.base.d.ts + per-component types generated from the
[[component]] / [[component_base]] tables, the property table and the DG_PROP_ summaries.
The set of ui.<kind> factories is read from drawgui.js (`kindFn("...")` exports).
"""
from __future__ import annotations

import re
from pathlib import Path

OUT_RELPATH = Path("bindings") / "quickjs" / "drawgui.d.ts"
BASE_RELPATH = Path("bindings") / "quickjs" / "js" / "drawgui.base.d.ts"
JSX_OUT_RELPATH = Path("bindings") / "quickjs" / "jsx-runtime.d.ts"
JS_RELPATH = Path("bindings") / "quickjs" / "js" / "drawgui.js"

COMP_ENUMS = {
    "orientation": ["horizontal", "vertical"],
    "placement": ["bottom-start", "bottom", "bottom-end", "top-start", "top", "top-end", "left", "right", "auto"],
}
# props set through JS sugar in drawgui.js applyProp (not registry props)
EXTRA = {
    "*": {"class": "string", "text": "string"},
    "table": {"columns": "ColumnSpec[]", "headerHeight": "number", "model": "Model", "provider": "Provider | null"},
    "list": {"model": "Model", "provider": "Provider | null", "items": "Item[]"},
    "lazy": {"model": "Model", "provider": "Provider | null"},
    "tree": {"model": "Model", "provider": "Provider | null", "items": "Item[]", "expanded": "ModelKey[]"},
    "grid": {"model": "Model", "provider": "Provider | null", "items": "Item[]", "minWidth": "number", "gap": "number"},
    "dropdown": {"items": "Item[]", "placeholder": "string"},
    "menu": {"items": "Item[]", "anchor": "NodeLike"},
    "menubar": {"items": "Item[]"},
    "tabs": {"items": "Item[]"},
    "dialog": {"items": "Item[]", "title": "string", "buttons": "Item[]"},
    "radio_group": {"items": "Item[]"},
    "radio": {"group": "string"},
    "popup": {"anchor": "NodeLike"},
    "tooltip": {"anchor": "NodeLike"},
    "button": {"icon": "string | number", "toggle": "boolean"},
    "checkbox": {"checked": "boolean"},
    "switch": {"checked": "boolean"},
    "slider": {"min": "number", "max": "number"},
    "splitter": {"size": "number"},
    "titlebar": {"title": "string"},
}
def camel(s):
    return re.sub(r"_([a-z0-9])", lambda m: m.group(1).upper(), s)


def pascal(s):
    c = camel(s)
    return c[0].upper() + c[1:]


def render_prop_type(p):
    t = p.type
    if t == "float":
        return "number"
    if t == "length":
        return "Length"
    if t == "color":
        return "Color"
    if t == "enum":
        return " | ".join([f'"{v}"' for v in p.values] + ["number"])
    if t == "bool":
        return "boolean"
    if t == "text":
        return "string"
    if t == "gradient":
        return "Gradient | null"
    return None  # shadow/transform/image: dedicated setters


def comp_prop_type(name, t):
    if name in COMP_ENUMS:
        return " | ".join([f'"{v}"' for v in COMP_ENUMS[name]] + ["number"])
    if name == "selected":
        return "number | string"
    return {"bool": "boolean", "text": "string | number[]", "float": "number", "enum": "number"}[t]


JS_TYPE = {"float": "number", "bool": "boolean", "text": "string"}

def method_sig(x):
    """TS signature from a DG_METHOD_ constant's min_args/max_args/args/arg_names/ret."""
    ps = []
    for i, (t, n) in enumerate(zip(x["args"], x["arg_names"])):
        ps.append(f"{camel(n)}{'?' if i >= x['min_args'] else ''}: {JS_TYPE[t]}")
    ret = JS_TYPE[x["ret"]] if "ret" in x else "void"
    return f"({', '.join(ps)}): {ret}"


def both(out, name, typ):
    """camelCase and snake_case spelling (drawgui.js applyNodeProps accepts both)."""
    for n in dict.fromkeys([camel(name), name]):
        out[n] = typ


def render(defs, root):
    root = Path(root)
    js = (root / JS_RELPATH).read_text(encoding="utf-8")
    exports = {}  # js export name -> kind
    for m in re.finditer(r"(\w+)\s*=\s*kindFn\(\"(\w+)\"\)", js):
        exports[m.group(1)] = m.group(2)
    alias = {}
    am = re.search(r"export \{([^}]*)\};\s*\n", js[js.index("kindFn(\"tabs\")"):])
    if am:
        for part in am.group(1).split(","):
            a, _, b = part.strip().partition(" as ")
            alias[a] = b
    comps = {c["name"]: c for c in defs.components}
    bases = {b["name"]: b for b in defs.component_bases}
    cprops = {}
    methods_sig = {}
    event_fields = {}
    for g in defs.constant_groups:
        if g.prefix == "DG_PROP_":
            for v in g.values:
                if "type" in v.extra:
                    cprops[v.name.lower()] = v.extra["type"]
        elif g.prefix == "DG_METHOD_":
            for v in g.values:
                if "min_args" in v.extra:
                    methods_sig[v.name.lower()] = method_sig(v.extra)
        elif g.prefix == "DG_EVENT_":
            for v in g.values:
                if "fields" in v.extra:
                    event_fields[v.name.lower()] = v.extra["fields"]
    render_props = {p.name: p for p in defs.props.properties}

    def handler(e):
        return f"(e: {pascal(e)}Payload) => void" if e in event_fields else "EventHandler"

    L = []
    L.append("// " + "=" * 74)
    L.append("// DO NOT EDIT - generated by tools/gen_qjs.py (tools/gen_dts.py) from")
    L.append("// abi/drawgui.def.toml + bindings/quickjs/js/drawgui.base.d.ts.")
    L.append('// Types of the high-level module: import * as ui from "drawgui".')
    L.append("// " + "=" * 74)
    L.append("")
    L.append((root / BASE_RELPATH).read_text(encoding="utf-8").rstrip())
    L.append("")
    L.append("// --- generated: render props shared by every node --------------------------------------")
    rp = {}
    for p in defs.props.properties:
        t = render_prop_type(p)
        if t:
            both(rp, p.name, t)
    L.append("export interface RenderProps {")
    for n, t in rp.items():
        L.append(f"  {n}?: {t};")
    L.append("}")
    L.append("export interface GenericProps extends RenderProps {")
    L.append("  class?: string;")
    L.append("  text?: string;")
    L.append("  [k: string]: unknown;")
    L.append("}")
    L.append("")
    L.append("// --- generated: per-event payloads (the meaningful dg_event fields; DG_EVENT_ `fields`) ---")
    for e, fl in event_fields.items():
        keys = " | ".join(f'"{k}"' for k in ["kind", "window", "node"] + list(fl))
        L.append(f"export type {pascal(e)}Payload = Pick<UiEvent, {keys}>;")
    L.append("")

    for name, c in comps.items():
        base = bases[c["base"]]
        P = pascal(name)
        events = list(dict.fromkeys(base["events"] + c["events"]))
        methods = list(dict.fromkeys(base["methods"] + c["methods"]))
        declared = {}
        for pn in list(dict.fromkeys(base["props"] + c["props"])):
            if pn in render_props:
                continue  # already typed by RenderProps
            both(declared, pn, comp_prop_type(pn, cprops.get(pn, "float")))
        for k, v in {**EXTRA["*"], **EXTRA.get(name, {})}.items():
            declared[k] = v
        summ = " ".join(c["summary"].split()).replace("*/", "* /")
        L.append(f"/** {summ[:200]} */")
        L.append(f"export type {P}Event = " + (" | ".join(f'"{e}"' for e in events) or "never") + ";")
        L.append(f"export interface {P}Props extends RenderProps {{")
        for n, t in declared.items():
            L.append(f"  {n}?: {t};")
        for e in events:
            L.append(f"  on{pascal(e)}?: {handler(e)};")
        L.append("}")
        L.append(f"export interface {P} extends Node {{")
        for e in events:
            L.append(f'  on(event: "{e}", fn: {handler(e)}): Unsubscribe;')
        L.append("  on(event: string, fn: EventHandler): Unsubscribe;")  # untyped fallback (also Node-compatible)
        for m in methods:
            L.append(f"  {m}{methods_sig.get(m, '(...args: Array<number | boolean>): any')};")
        L.append("}")
        L.append("")

    L.append("// --- generated: ui.<kind>(parent, props) factories ---------------------------------------")
    for var, kind in exports.items():
        if kind not in comps:
            continue
        P = pascal(kind)
        fname = var
        L.append(f"export function {fname}(parent: Parent, props?: {P}Props): {P};")
    for a, b in alias.items():
        kind = exports.get(a)
        if not (kind and kind in comps):
            continue
        if a == "switch_":
            L.append("export { switch_ as switch };")
        else:
            P = pascal(kind)
            L.append(f"export function {b}(parent: Parent, props?: {P}Props): {P};")
    L.append("")
    return "\n".join(L)


def render_jsx(defs, root):
    """bindings/quickjs/jsx-runtime.d.ts: JSX namespace (IntrinsicElements per component kind) + render/Show/For."""
    comps = list(defs.components)
    L = []
    L.append("// " + "=" * 74)
    L.append("// DO NOT EDIT - generated by tools/gen_qjs.py (tools/gen_dts.py) from abi/drawgui.def.toml.")
    L.append('// Types of "drawgui/jsx-runtime" and "drawgui/jsx": JSX without a virtual DOM (see doc/guide/app.md).')
    L.append("// " + "=" * 74)
    L.append('import type { Node, NodeLike, ' + ", ".join(f"{pascal(c['name'])}, {pascal(c['name'])}Props" for c in comps) + ' } from "drawgui";')
    L.append("")
    L.append("export type Child = JSX.Element | string | number | boolean | null | undefined | Node | (() => Child) | Child[];")
    L.append("/** Every prop may be a plain value or a `() => value` getter / signal (reactive); onXxx handlers stay plain. */")
    L.append("export type Reactive<P> = { [K in keyof P]: K extends `on${string}` ? P[K] : P[K] | (() => P[K]) };")
    L.append("export type ElementProps<P, N> = Reactive<P> & { ref?: (node: N) => void; children?: Child; key?: unknown };")
    L.append("")
    L.append("export function jsx(type: unknown, props: Record<string, unknown> | null, key?: unknown): JSX.Element;")
    L.append("export const jsxs: typeof jsx;")
    L.append("export const jsxDEV: typeof jsx;")
    L.append("export function Fragment(props: { children?: Child }): Child;")
    L.append("/** Mounts `fn()` into `parent`; returns a dispose function that removes what was created. */")
    L.append("export function render(fn: () => Child, parent: NodeLike): () => void;")
    L.append("/** Runs `fn` after the enclosing render / Show / For branch is attached (`ref` callbacks fire first); may return a cleanup. */")
    L.append("export function onMount(fn: () => void | (() => void)): void;")
    L.append("export function Show(props: { when: unknown | (() => unknown); fallback?: Child; children?: Child }): Child;")
    L.append("/** Keyed list of children (small, static-ish lists; use list/table + provider for big data). Keys must be unique. */")
    L.append("export function For<T>(props: { each: readonly T[] | (() => readonly T[] | undefined); key?: (item: T, index: number) => unknown;")
    L.append("  children: (item: T, index: () => number) => Child }): Child;")
    L.append("")
    L.append("declare global {")
    L.append("  namespace JSX {")
    L.append("    interface JSXDescriptor { readonly $$dg: 1 }")
    L.append("    type Element = JSXDescriptor;")
    L.append('    type ElementType = keyof IntrinsicElements | ((props: any) => import("drawgui/jsx-runtime").Child);')
    L.append("    interface ElementChildrenAttribute { children: {} }")
    L.append("    interface IntrinsicElements {")
    for c in comps:
        P = pascal(c["name"])
        for tag in dict.fromkeys([c["name"], camel(c["name"])]):
            L.append(f"      {tag}: ElementProps<{P}Props, {P}>;")
    L.append("    }")
    L.append("  }")
    L.append("}")
    L.append("")
    return "\n".join(L)
