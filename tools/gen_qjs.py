#!/usr/bin/env python3
"""Generate the QuickJS `dg` module bindings from abi/drawgui.def.toml.

Outputs (never hand-edited):

  bindings/quickjs/src/dg_qjs.generated.cpp   one JS C-function per ABI function
                                              (argument marshalling included)
                                              and the constants tables
  bindings/quickjs/dg.d.ts                    the TypeScript surface of that
                                              module (NOT the same as
                                              abi/drawgui.d.ts, which describes
                                              the raw C signatures)

Marshalling rules (the JS surface differs from the C one in these ways only):

  * handles (dg_app_t*, dg_window_t*, dg_node_t*, dg_theme_t*) are JS numbers
    (the wrapper address - 47 bits on every supported target); NULL is null.
    A number that was never handed out by the library is a TypeError, never
    dereferenced.
  * int/uint/float scalars are JS numbers (range checked); uint64_t takes a
    number <= 2^53 or a BigInt.
  * const char* is a JS string (UTF-8) or null; `const char* const*` and the
    numeric `const T*` arrays are JS arrays (typed arrays also work for the
    numeric ones). Every array that precedes a count parameter must agree in
    length; the count parameter (count / filter_count / menu_count /
    entry_total) and a `len` that follows a string/buffer are DERIVED, not
    passed from JS.
  * const void* is an ArrayBuffer or a typed array.
  * const dg_X* struct parameters are plain objects ({field: value}; `size`
    is filled in, missing fields are 0, string fields are strings).
  * output parameters are not arguments: when a function has any, it returns
    an object {status|value, <out>: ...} (status when the C return is a status
    int32_t, value otherwise).
  * a (char* buf, uint32_t cap, uint32_t* out_len) triple becomes a `text`
    string in that object (two-call sizing is done for the caller).

Functions listed in MANUAL are implemented by hand in
bindings/quickjs/src/dgq_manual.cpp; the generator only registers them.

Usage:
  python3 tools/gen_qjs.py            regenerate the outputs
  python3 tools/gen_qjs.py --check    exit non-zero if any output is stale
"""

from __future__ import annotations

import argparse
import sys
from dataclasses import dataclass, field
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import gen_abi  # noqa: E402
import gen_dts  # noqa: E402

TOOL_NAME = "tools/gen_qjs.py"
SOURCE_NAME = "abi/drawgui.def.toml"
CPP_RELPATH = Path("bindings") / "quickjs" / "src" / "dg_qjs.generated.cpp"
DTS_RELPATH = Path("bindings") / "quickjs" / "dg.d.ts"

# name -> (JS signature for d.ts, reason it is hand-written, JS arity)
MANUAL = {
    "dg_poll_events": (
        "(app: dg_app_t, max?: number): dg_event[]",
        "fills a native dg_event[]; returns an array of event objects",
        2,
    ),
    "dg_debug_capture_png": (
        "(window: dg_window_t): ArrayBuffer | null",
        "returns the PNG bytes as an ArrayBuffer (pairs with dg_debug_capture_png_len)",
        1,
    ),
}

MANUAL["dg_call"] = (
    "(node: dg_node_t | null, method: number, args?: (number | boolean)[] | null): "
    "{ status: number; ret: number | boolean | null }",
    "takes a JS array of values converted by the method's dg_method_info() signature; ret is a "
    "plain number/boolean (null when the method returns nothing)",
    3,
)

MANUAL["dg_set_provider_ex"] = (
    "(node: dg_node_t, provider: ((op: number, index: number, cell: dg_node_t | null, built: number, "
    "node: dg_node_t) => number) | null): number",
    "installs a JS function as the unified provider (COUNT/KEY/TYPE/BIND/CELL; returns count/key/type, "
    "ignored for BIND/CELL); the function is released with the provider or its node",
    2,
)

MANUAL["dg_register_component"] = (
    "(name: string, spec: { props?: { name: string; type: number }[]; events?: string[]; "
    "methods?: { name: string; min?: number; max?: number; ret?: number }[]; "
    "create?: (node: dg_node_t) => number | void; "
    "set_prop?: (node: dg_node_t, prop: number, value: number | boolean | string) => number | void; "
    "call?: (node: dg_node_t, method: number, args: (number | boolean)[]) => number | boolean | void }): number",
    "takes a spec object with JS callbacks (trampolines keep the functions until the host tears the runtime "
    "down); returns the new kind id or a negative DG_ERR_*",
    2,
)

MANUAL["dg_node_set_image_gl_texture"] = (
    "(node: dg_node_t, tex_id: number, width: number, height: number, origin?: number, "
    "release?: (() => void) | null): number",
    "takes a JS function as the borrowed texture's release callback (fired exactly once when the texture is "
    "replaced, the node is removed or the window degrades GL -> CPU); the trampoline keeps the function until "
    "then. Returns the DG_ERR_* status (DG_ERR_UNSUPPORTED: the window's renderer is not GL - fall back to "
    "dg_node_set_image_rgba)",
    6,
)

MANUAL["dg_gl_get_proc_address"] = (
    "(name: string): number | null",
    "returns a GL entry point's address as a number, or null when unknown - a void* return the generator "
    "cannot express; for a host producing its own textures without linking GL",
    1,
)

COUNT_NAMES = {"count", "filter_count", "menu_count", "entry_total"}
SCALARS = {
    "int32_t": "i32",
    "uint32_t": "u32",
    "uint16_t": "u16",
    "float": "f32",
    "uint64_t": "u64",
}
OUT_SCALARS = {
    "uint32_t*": ("uint32_t", "u32"),
    "int32_t*": ("int32_t", "i32"),
    "float*": ("float", "f32"),
    "uint64_t*": ("uint64_t", "u64"),
}
ARRAY_ELEMS = {
    "const uint32_t*": ("uint32_t", "u32"),
    "const int32_t*": ("int32_t", "i32"),
    "const uint64_t*": ("uint64_t", "u64"),
    "const float*": ("float", "f32"),
}
HANDLE_KIND = {"dg_app_t": "kApp", "dg_window_t": "kWindow", "dg_node_t": "kNode", "dg_theme_t": "kTheme", "dg_model_t": "kModel"}


@dataclass
class Arg:
    name: str
    ctype: str
    kind: str
    conv: str = ""
    js_index: int = -1
    count_for: list = field(default_factory=list)
    elem: str = ""
    len_of: str = ""


def classify(fn, opaque, structs):
    args: list[Arg] = []
    ps = list(fn.params)
    i = 0
    pending: list[Arg] = []
    js = 0
    while i < len(ps):
        p = ps[i]
        t = p.type
        if (
            t == "char*"
            and i + 2 < len(ps)
            and ps[i + 1].type == "uint32_t"
            and ps[i + 2].type == "uint32_t*"
        ):
            args.append(Arg(p.name, t, "text", conv=f"{ps[i + 1].name}|{ps[i + 2].name}"))
            i += 3
            continue
        if t.endswith("*") and t[:-1] in opaque:
            a = Arg(p.name, t, "handle", conv=t[:-1], js_index=js)
            js += 1
        elif t.startswith("const ") and t.endswith("*") and t[6:-1] in structs:
            a = Arg(p.name, t, "struct_in", conv=t[6:-1], js_index=js)
            js += 1
        elif t.endswith("*") and t[:-1] in structs:
            a = Arg(p.name, t, "out_struct", conv=t[:-1])
        elif t in SCALARS:
            if t == "uint32_t" and p.name in COUNT_NAMES:
                a = Arg(p.name, t, "derived_count", count_for=pending)
                pending = []
            else:
                a = Arg(p.name, t, "scalar", conv=SCALARS[t], js_index=js)
                js += 1
        elif t in ("const char*", "const void*"):
            kind = "str" if t == "const char*" else "bytes"
            a = Arg(p.name, t, kind, js_index=js)
            js += 1
            if i + 1 < len(ps) and ps[i + 1].name == "len" and ps[i + 1].type == "uint32_t":
                args.append(a)
                args.append(Arg("len", "uint32_t", "derived_len", len_of=p.name))
                i += 2
                continue
        elif t == "const char* const*":
            a = Arg(p.name, t, "str_array", js_index=js)
            js += 1
            pending.append(a)
        elif t in ARRAY_ELEMS:
            a = Arg(p.name, t, "num_array", js_index=js, elem=ARRAY_ELEMS[t][0], conv=ARRAY_ELEMS[t][1])
            js += 1
            pending.append(a)
        elif t in OUT_SCALARS:
            a = Arg(p.name, t, "out_scalar", elem=OUT_SCALARS[t][0], conv=OUT_SCALARS[t][1])
        else:
            raise gen_abi.GenError(f"gen_qjs: {fn.name}: no marshalling for param type '{t}' ({p.name})")
        args.append(a)
        i += 1
    return args, pending


def ts_scalar(t):
    return "number | bigint" if t == "uint64_t" else "number"


def c_only(defs, fn):
    """Functions taking a C callback (dg_*_fn) have no QuickJS binding: the JS host wires provider
    callbacks by hand (dgq_manual.cpp) once it needs them."""
    names = {c.name for c in defs.callbacks}
    return any(p.type in names or p.type == 'void*' or p.type.endswith('**') for p in fn.params)


def build_all(defs):
    opaque = {o.name for o in defs.opaque_types}
    structs = {s.name: s for s in defs.structs}
    sigs = {}
    for fn in defs.functions:
        if fn.name in MANUAL or c_only(defs, fn):
            continue
        sigs[fn.name] = classify(fn, opaque, structs)
    return opaque, structs, sigs


# ---------------------------------------------------------------------------
# C++ emission
# ---------------------------------------------------------------------------

STRUCT_FIELD = {"uint32_t": "u32", "int32_t": "i32", "uint16_t": "u16", "float": "f32", "uint64_t": "u64"}


def emit_struct_reader(s):
    out = [f"bool read_{s.name}([[maybe_unused]] dgq::Call& c, [[maybe_unused]] JSValueConst obj, [[maybe_unused]] const char* pname, {s.name}* out) {{"]
    out.append("  *out = {};")
    for f in s.fields:
        if f.name == "size":
            out.append(f"  out->size = static_cast<uint32_t>(sizeof({s.name}));")
        elif f.type == "const char*":
            out.append(f'  if (!c.field_str(obj, pname, "{f.name}", &out->{f.name})) return false;')
        elif f.type in STRUCT_FIELD:
            out.append(f'  if (!c.field_{STRUCT_FIELD[f.type]}(obj, pname, "{f.name}", &out->{f.name})) return false;')
        else:
            raise gen_abi.GenError(f"gen_qjs: struct {s.name}.{f.name}: unsupported field type {f.type}")
    out.append("  return true;")
    out.append("}")
    return out


def emit_out_struct_writer(s):
    out = [f"JSValue write_{s.name}(JSContext* ctx, const {s.name}& v) {{"]
    out.append("  JSValue o = JS_NewObject(ctx);")
    for f in s.fields:
        if f.name == "size":
            continue
        if f.type in STRUCT_FIELD:
            out.append(f'  JS_SetPropertyStr(ctx, o, "{f.name}", dgq::num_{STRUCT_FIELD[f.type]}(ctx, v.{f.name}));')
        else:
            raise gen_abi.GenError(f"gen_qjs: out struct {s.name}.{f.name}: unsupported {f.type}")
    out.append("  return o;")
    out.append("}")
    return out


def ret_expr(fn, var):
    r = fn.ret
    if r == "int32_t":
        return f"JS_NewInt32(ctx, {var})"
    if r == "uint32_t":
        return f"JS_NewUint32(ctx, {var})"
    if r == "const char*":
        return f"dgq::str_or_null(ctx, {var})"
    if r.endswith("*") and r[:-1] in HANDLE_KIND:
        return f"dgq::handle_to_js(ctx, dgq::{HANDLE_KIND[r[:-1]]}, {var})"
    raise gen_abi.GenError(f"gen_qjs: {fn.name}: unsupported return type {r}")


def emit_function(fn, args, tail):
    L = [f"JSValue js_{fn.name}(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {{"]
    L.append(f'  dgq::Call c(ctx, argc, argv, "{fn.name}");')
    nargs = len([a for a in args if a.js_index >= 0])
    call_args = []
    outs = []
    text_info = None
    for a in args:
        n = a.name
        idx = a.js_index
        if a.kind == "scalar":
            L.append(f"  {a.ctype} {n} = 0;")
            L.append(f'  if (!c.{a.conv}({idx}, "{n}", &{n})) return JS_EXCEPTION;')
            call_args.append(n)
        elif a.kind == "handle":
            L.append(f"  {a.ctype} {n} = nullptr;")
            L.append(
                f'  if (!c.handle({idx}, "{n}", dgq::{HANDLE_KIND[a.conv]}, reinterpret_cast<void**>(&{n}))) return JS_EXCEPTION;'
            )
            call_args.append(n)
        elif a.kind == "str":
            has_len = any(b.kind == "derived_len" and b.len_of == n for b in args)
            L.append(f"  const char* {n} = nullptr;")
            if has_len:
                L.append(f"  size_t {n}__len = 0;")
                L.append(f'  if (!c.str({idx}, "{n}", &{n}, &{n}__len)) return JS_EXCEPTION;')
            else:
                L.append(f'  if (!c.str({idx}, "{n}", &{n}, nullptr)) return JS_EXCEPTION;')
            call_args.append(n)
        elif a.kind == "bytes":
            L.append(f"  const void* {n} = nullptr;")
            L.append(f"  size_t {n}__len = 0;")
            L.append(f'  if (!c.bytes({idx}, "{n}", &{n}, &{n}__len)) return JS_EXCEPTION;')
            call_args.append(n)
        elif a.kind == "derived_len":
            src = a.len_of
            L.append(f"  uint32_t {n} = 0;")
            L.append(f'  if (!c.len32({src}__len, "{src}", &{n})) return JS_EXCEPTION;')
            call_args.append(n)
        elif a.kind == "struct_in":
            L.append(f"  {a.conv} {n}__v;")
            L.append(f"  const {a.conv}* {n} = nullptr;")
            L.append(f"  if (!JS_IsNull(argv[{idx}]) && !JS_IsUndefined(argv[{idx}])) {{")
            L.append(f'    if (!JS_IsObject(argv[{idx}])) {{ c.fail("\'{n}\' must be an object"); return JS_EXCEPTION; }}')
            L.append(f'    if (!read_{a.conv}(c, argv[{idx}], "{n}", &{n}__v)) return JS_EXCEPTION;')
            L.append(f"    {n} = &{n}__v;")
            L.append("  }")
            call_args.append(n)
        elif a.kind == "str_array":
            L.append(f"  std::vector<const char*> {n}__v;")
            L.append(f"  bool {n}__p = false;")
            L.append(f'  if (!c.str_array({idx}, "{n}", &{n}__v, &{n}__p)) return JS_EXCEPTION;')
            call_args.append(f"({n}__p ? {n}__v.data() : nullptr)")
        elif a.kind == "num_array":
            L.append(f"  std::vector<{a.elem}> {n}__v;")
            L.append(f"  bool {n}__p = false;")
            L.append(f'  if (!c.num_array_{a.conv}({idx}, "{n}", &{n}__v, &{n}__p)) return JS_EXCEPTION;')
            call_args.append(f"({n}__p ? {n}__v.data() : nullptr)")
        elif a.kind == "derived_count":
            srcs = a.count_for
            if not srcs:
                raise gen_abi.GenError(f"gen_qjs: {fn.name}: count '{n}' has no array before it")
            first = srcs[0].name
            L.append(f"  const uint32_t {n} = static_cast<uint32_t>({first}__v.size());")
            for s in srcs[1:]:
                L.append(
                    f'  if (!c.same_len({s.name}__p, {s.name}__v.size(), {n}, "{s.name}", "{first}")) return JS_EXCEPTION;'
                )
            call_args.append(n)
        elif a.kind == "out_scalar":
            L.append(f"  {a.elem} {n} = 0;")
            call_args.append(f"&{n}")
            outs.append((n, f"dgq::num_{a.conv}(ctx, {n})"))
        elif a.kind == "out_struct":
            L.append(f"  {a.conv} {n} = {{}};")
            L.append(f"  {n}.size = static_cast<uint32_t>(sizeof({a.conv}));")
            call_args.append(f"&{n}")
            outs.append((n, f"write_{a.conv}(ctx, {n})"))
        elif a.kind == "text":
            cap, outlen = a.conv.split("|")
            text_info = (a.name, cap, outlen)
            call_args.append(None)
        else:
            raise AssertionError(a.kind)

    if fn.name == "dg_window_set_icon":
        L.append("  if (!c.icon_size(pixels__len, height, row_bytes)) return JS_EXCEPTION;")

    # Arrays after the last count parameter (the `rows` shape): parallel arrays.
    if tail:
        first = tail[0].name
        for a in tail[1:]:
            L.append(
                f'  if (!c.same_len({a.name}__p, {a.name}__v.size(), {first}__v.size(), "{a.name}", "{first}")) return JS_EXCEPTION;'
            )
        if any(x.name == "rows" for x in fn.params):
            L.append(f"  if (!c.rows_check({first}__v.size(), rows)) return JS_EXCEPTION;")

    if text_info:
        buf, cap, outlen = text_info

        def build(bufexpr, capexpr):
            parts = []
            for x in call_args:
                parts.extend([bufexpr, capexpr, f"&{outlen}"] if x is None else [x])
            return ", ".join(parts)

        L.append(f"  std::vector<char> {buf};")
        L.append(f"  uint32_t {outlen} = 0;")
        L.append(f"  {fn.ret} r_ = {fn.name}({build('nullptr', '0')});")
        L.append(f"  if (r_ == 0 && {outlen} > 0) {{")
        L.append(f"    {buf}.resize(static_cast<size_t>({outlen}) + 1);")
        L.append(f"    const uint32_t cap_ = static_cast<uint32_t>({buf}.size());")
        L.append(f"    r_ = {fn.name}({build(f'{buf}.data()', 'cap_')});")
        L.append(f"    if ({outlen} >= cap_) {outlen} = cap_ - 1;")
        L.append("  } else {")
        L.append(f"    {outlen} = 0;")
        L.append("  }")
        outs.append(("text", f'JS_NewStringLen(ctx, {buf}.empty() ? "" : {buf}.data(), {outlen})'))
    else:
        call = f"{fn.name}({', '.join(call_args)})"
        L.append(f"  {call};" if fn.ret == "void" else f"  const auto r_ = {call};")

    if not outs:
        L.append("  return JS_UNDEFINED;" if fn.ret == "void" else f"  return {ret_expr(fn, 'r_')};")
    else:
        key = "status" if fn.ret == "int32_t" else "value"
        L.append("  JSValue o_ = JS_NewObject(ctx);")
        L.append(f'  JS_SetPropertyStr(ctx, o_, "{key}", {ret_expr(fn, "r_")});')
        for name, expr in outs:
            L.append(f'  JS_SetPropertyStr(ctx, o_, "{name}", {expr});')
        L.append("  return o_;")
    L.append("}")
    return L, nargs


def render_cpp(defs):
    opaque, structs, sigs = build_all(defs)
    L = [
        "// " + "=" * 74,
        f"// DO NOT EDIT - generated by {TOOL_NAME} from {SOURCE_NAME}.",
        "// QuickJS `dg` module: one JS function per C ABI function, plus constants.",
        "// " + "=" * 74,
        '#include "dgq.h"',
        "",
        "#include <vector>",
        "",
        "namespace {",
        "",
    ]
    used_in, used_out = set(), set()
    for args, _ in sigs.values():
        for a in args:
            if a.kind == "struct_in":
                used_in.add(a.conv)
            if a.kind == "out_struct":
                used_out.add(a.conv)
    for sname in sorted(used_in):
        L += emit_struct_reader(structs[sname]) + [""]
    for sname in sorted(used_out):
        L += emit_out_struct_writer(structs[sname]) + [""]

    table = []
    for fn in defs.functions:
        if c_only(defs, fn) and fn.name not in MANUAL:
            continue
        if fn.name in MANUAL:
            L.append(f"// {fn.name}: hand-written ({MANUAL[fn.name][1]}), see dgq_manual.cpp")
            L.append("")
            table.append((fn.name, f"dgq::manual_{fn.name}", MANUAL[fn.name][2]))
            continue
        args, tail = sigs[fn.name]
        # arrays that precede no count at all (and are not consumed by one)
        consumed = {x.name for a in args if a.kind == "derived_count" for x in a.count_for}
        tail = [a for a in args if a.kind in ("str_array", "num_array") and a.name not in consumed]
        body, nargs = emit_function(fn, args, tail)
        L += body + [""]
        table.append((fn.name, f"js_{fn.name}", nargs))
    L.append("}  // namespace")
    L.append("")
    L.append("namespace dgq {")
    L.append("")
    L.append("const FunctionEntry kFunctions[] = {")
    for name, sym, n in table:
        L.append(f'    {{"{name}", {sym}, {n}}},')
    L.append("};")
    L.append("const size_t kFunctionCount = sizeof(kFunctions) / sizeof(kFunctions[0]);")
    L.append("")
    L.append("const ConstEntry kConstants[] = {")
    seen = set()

    def add(n, v):
        if n in seen:
            raise gen_abi.GenError(f"gen_qjs: duplicate constant {n}")
        seen.add(n)
        L.append(f'    {{"{n}", {v}.0}},')

    add("DG_ABI_VERSION_MAJOR", defs.abi_major)
    add("DG_ABI_VERSION_MINOR", defs.abi_minor)
    for g in defs.constant_groups:
        for v in g.values:
            add(f"{g.prefix}{v.name}", v.id)
    add("DG_PROP_INVALID", 0)
    for p in defs.props.properties:
        add(f"DG_PROP_{p.name.upper()}", p.id)
    for p in defs.props.properties:
        if p.values:
            for c, o in p.value_constants:
                add(c, o)
    add("DG_TOKEN_INVALID", 0)
    for t in defs.tokens.tokens:
        add(t.constant, t.id)
    add("DG_ACTION_INVALID", 0)
    for a in defs.actions.actions:
        add(a.constant, a.id)
    L.append("};")
    L.append("const size_t kConstantCount = sizeof(kConstants) / sizeof(kConstants[0]);")
    L.append("")
    L.append("const PropEntry kProps[] = {")
    for p in defs.props.properties:
        L.append(f'    {{"{p.name}", {p.id}.0, "{p.type}", "{"|".join(p.values)}"}},')
    L.append("};")
    L.append("const size_t kPropCount = sizeof(kProps) / sizeof(kProps[0]);")
    L.append("")
    L.append("const ConstEntry kTokens[] = {")
    for t in defs.tokens.tokens:
        L.append(f'    {{"{t.name}", {t.id}.0}},')
    L.append("};")
    L.append("const size_t kTokenCount = sizeof(kTokens) / sizeof(kTokens[0]);")
    L.append("}  // namespace dgq")
    L.append("")
    return "\n".join(L)


# ---------------------------------------------------------------------------
# d.ts
# ---------------------------------------------------------------------------


def ts_for_arg(a):
    if a.kind == "scalar":
        return ts_scalar(a.ctype)
    if a.kind == "handle":
        return f"{a.conv} | null"
    if a.kind == "str":
        return "string | null"
    if a.kind == "bytes":
        return "ArrayBuffer | ArrayBufferView | null"
    if a.kind == "struct_in":
        return f"Partial<{a.conv}> | null"
    if a.kind == "str_array":
        return "string[] | null"
    if a.kind == "num_array":
        return "ArrayLike<number | bigint> | null"
    raise AssertionError(a.kind)


def render_dts(defs):
    opaque, structs, sigs = build_all(defs)
    L = [
        "// " + "=" * 74,
        f"// DO NOT EDIT - generated by {TOOL_NAME} from {SOURCE_NAME}.",
        '// The JS surface of the QuickJS `dg` module (import * as dg from "dg").',
        "// Handles are opaque numbers (null = NULL). Output parameters are returned",
        "// as {status|value, ...} objects. See tools/gen_qjs.py for the full rules.",
        "// " + "=" * 74,
        "",
    ]
    for o in defs.opaque_types:
        L.append(f"export type {o.name} = number & {{ readonly __dg: '{o.name}' }};")
    L.append("")
    for s in defs.structs:
        L.append(f"export interface {s.name} {{")
        for f in s.fields:
            if f.name == "size":
                continue
            if f.type == "const char*":
                t = "string"
            elif s.name == "dg_event" and f.type in ("dg_window_t*", "dg_node_t*"):
                t = f"{f.type[:-1]} | null"
            elif s.name == "dg_event" and f.type == "uint64_t":
                t = "number | bigint"
            else:
                t = "number"
            opt = "?" if s.name != "dg_event" else ""
            L.append(f"  {f.name}{opt}: {t};")
        L.append("}")
        L.append("")
    L.append("export const constants: { readonly [name: string]: number };")
    L.append("export const prop: { readonly [name: string]: number };")
    L.append("// per property: wire id, value type (float|length|color|enum|bool|text|...) and the")
    L.append("// ordered enum value names (ordinal = index) for type 'enum'")
    L.append("export const prop_info: { readonly [name: string]: { id: number; type: string; values: string[] } };")
    L.append("export const token: { readonly [name: string]: number };")
    L.append("")
    for fn in defs.functions:
        if c_only(defs, fn) and fn.name not in MANUAL:
            continue
        if fn.name in MANUAL:
            L.append(f"export function {fn.name}{MANUAL[fn.name][0]};")
            continue
        args, _ = sigs[fn.name]
        params = ", ".join(f"{a.name}: {ts_for_arg(a)}" for a in args if a.js_index >= 0)
        outs = []
        for a in args:
            if a.kind == "out_scalar":
                outs.append(f"{a.name}: {ts_scalar(a.elem)}")
            elif a.kind == "out_struct":
                body = "; ".join(f"{f.name}: number" for f in structs[a.conv].fields if f.name != "size")
                outs.append(f"{a.name}: {{ {body} }}")
            elif a.kind == "text":
                outs.append("text: string")
        if fn.ret == "void":
            ret = "void"
        elif fn.ret in ("int32_t", "uint32_t"):
            ret = "number"
        elif fn.ret == "const char*":
            ret = "string | null"
        else:
            ret = f"{fn.ret[:-1]} | null"
        if outs:
            key = "status" if fn.ret == "int32_t" else "value"
            ret = "{ " + f"{key}: {ret}; " + "; ".join(outs) + " }"
        L.append(f"export function {fn.name}({params}): {ret};")
    L.append("")
    return "\n".join(L)


def build_outputs(defs, root):
    return [(root / CPP_RELPATH, render_cpp(defs)), (root / DTS_RELPATH, render_dts(defs)),
            (root / gen_dts.OUT_RELPATH, gen_dts.render(defs, root)),
            (root / gen_dts.JSX_OUT_RELPATH, gen_dts.render_jsx(defs, root))]


def main(argv):
    default_root = Path(__file__).resolve().parent.parent
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--check", action="store_true")
    ap.add_argument("--root", type=Path, default=default_root)
    args = ap.parse_args(argv)
    root = args.root.resolve()
    try:
        defs = gen_abi.load_definitions(
            root / gen_abi.TOML_RELPATH,
            root / gen_abi.gen_props.TOML_RELPATH,
            root / gen_abi.gen_theme.TOML_RELPATH,
            root / gen_abi.gen_shortcuts.TOML_RELPATH,
        )
        outputs = build_outputs(defs, root)
        exposed = sum(1 for fn in defs.functions if fn.name in MANUAL or not c_only(defs, fn))
    except gen_abi.GenError as exc:
        print(f"error: {exc}", file=sys.stderr)
        return 2
    if args.check:
        drift = gen_abi.check_outputs(outputs, root)
        if drift:
            print(f"error: stale: {', '.join(drift)}; run `python3 {TOOL_NAME}`", file=sys.stderr)
            return 1
        print(f"{len(defs.functions)} functions ({exposed} in JS); QuickJS bindings are current")
        return 0
    n = gen_abi.write_outputs(outputs, root)
    print(f"{len(defs.functions)} functions ({exposed} in JS); {n} file(s) updated")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
