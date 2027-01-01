// Hand-written bindings the generator cannot derive (listed in MANUAL in
// tools/gen_qjs.py).
#include <cstdio>
#include <map>
#include <string>
#include <vector>

#include "dgq.h"

namespace dgq {

JSValue poll_events_to_array(JSContext* ctx, dg_app_t* app, int32_t max) {
  std::vector<dg_event> buf(static_cast<size_t>(max));
  for (auto& e : buf) e.size = static_cast<uint32_t>(sizeof(dg_event));
  const int32_t n = dg_poll_events(app, buf.data(), max);
  JSValue arr = JS_NewArray(ctx);
  for (int32_t i = 0; i < n && i < max; ++i) {
    const dg_event& e = buf[static_cast<size_t>(i)];
    JSValue o = JS_NewObject(ctx);
    JS_SetPropertyStr(ctx, o, "kind", JS_NewUint32(ctx, e.kind));
    JS_SetPropertyStr(ctx, o, "window", handle_to_js(ctx, kWindow, e.window));
    JS_SetPropertyStr(ctx, o, "node", handle_to_js(ctx, kNode, e.node));
    JS_SetPropertyStr(ctx, o, "x", JS_NewInt32(ctx, e.x));
    JS_SetPropertyStr(ctx, o, "y", JS_NewInt32(ctx, e.y));
    JS_SetPropertyStr(ctx, o, "action_id", JS_NewUint32(ctx, e.action_id));
    JS_SetPropertyStr(ctx, o, "clicks", JS_NewUint32(ctx, e.clicks));
    JS_SetPropertyStr(ctx, o, "item", JS_NewInt32(ctx, e.item));
    JS_SetPropertyStr(ctx, o, "column", JS_NewInt32(ctx, e.column));
    JS_SetPropertyStr(ctx, o, "command", JS_NewInt32(ctx, e.command));
    JS_SetPropertyStr(ctx, o, "item_key", num_u64(ctx, e.item_key));
    JS_SetPropertyStr(ctx, o, "index", JS_NewInt32(ctx, e.index));
    JS_SetPropertyStr(ctx, o, "key", JS_NewInt64(ctx, e.key));
    JS_SetPropertyStr(ctx, o, "value", JS_NewFloat64(ctx, e.value));
    JS_SetPropertyUint32(ctx, arr, static_cast<uint32_t>(i), o);
  }
  return arr;
}

JSValue manual_dg_poll_events(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
  Call c(ctx, argc, argv, "dg_poll_events");
  void* app_p = nullptr;
  if (!c.handle(0, "app", kApp, &app_p)) return JS_EXCEPTION;
  int32_t max = 64;
  if (argc > 1 && !JS_IsUndefined(argv[1])) {
    if (!c.i32(1, "max", &max)) return JS_EXCEPTION;
    if (max < 0 || max > 4096) return JS_ThrowRangeError(ctx, "dg_poll_events: max must be 0..4096");
  }
  return poll_events_to_array(ctx, static_cast<dg_app_t*>(app_p), max);
}

JSValue manual_dg_call(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
  Call c(ctx, argc, argv, "dg_call");
  void* node_p = nullptr;
  if (!c.handle(0, "node", kNode, &node_p)) return JS_EXCEPTION;
  int32_t method = 0;
  if (!c.i32(1, "method", &method)) return JS_EXCEPTION;
  dg_method_desc desc{};
  desc.size = static_cast<uint32_t>(sizeof(dg_method_desc));
  const bool known = dg_method_info(method, &desc) == DG_ERR_OK;
  dg_value vals[4] = {};
  int32_t n = 0;
  if (argc > 2 && !JS_IsNull(argv[2]) && !JS_IsUndefined(argv[2])) {
    JSValue lenv = JS_GetPropertyStr(ctx, argv[2], "length");
    uint32_t len = 0;
    JS_ToUint32(ctx, &len, lenv);
    JS_FreeValue(ctx, lenv);
    if (len > 4) return JS_ThrowRangeError(ctx, "dg_call: at most 4 args");
    const uint32_t types[4] = {desc.arg0_type, desc.arg1_type, desc.arg2_type, desc.arg3_type};
    for (uint32_t i = 0; i < len; ++i) {
      JSValue v = JS_GetPropertyUint32(ctx, argv[2], i);
      dg_value& d = vals[i];
      d.size = static_cast<uint32_t>(sizeof(dg_value));
      const uint32_t t = known ? types[i] : DG_VALUE_FLOAT;
      if (t == DG_VALUE_BOOL || JS_IsBool(v)) {
        d.type = DG_VALUE_BOOL;
        d.bits = JS_ToBool(ctx, v) ? 1u : 0u;
      } else {
        double x = 0;
        JS_ToFloat64(ctx, &x, v);
        d.type = DG_VALUE_FLOAT;
        d.number = static_cast<float>(x);
      }
      JS_FreeValue(ctx, v);
    }
    n = static_cast<int32_t>(len);
  }
  dg_value ret{};
  ret.size = static_cast<uint32_t>(sizeof(dg_value));
  const int32_t st = dg_call(static_cast<dg_node_t*>(node_p), method, n > 0 ? vals : nullptr, n, &ret);
  JSValue o = JS_NewObject(ctx);
  JS_SetPropertyStr(ctx, o, "status", JS_NewInt32(ctx, st));
  JSValue rv = JS_NULL;
  if (st == DG_ERR_OK && known) {
    if (desc.ret_type == DG_VALUE_BOOL) rv = JS_NewBool(ctx, ret.bits != 0);
    else if (desc.ret_type != 0) rv = JS_NewFloat64(ctx, static_cast<double>(ret.number));
  }
  JS_SetPropertyStr(ctx, o, "ret", rv);
  return o;
}

JSValue manual_dg_debug_capture_png(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
  Call c(ctx, argc, argv, "dg_debug_capture_png");
  void* w = nullptr;
  if (!c.handle(0, "window", kWindow, &w)) return JS_EXCEPTION;
  const char* p = dg_debug_capture_png(static_cast<dg_window_t*>(w));
  if (p == nullptr) return JS_NULL;
  const uint32_t n = dg_debug_capture_png_len();
  return JS_NewArrayBufferCopy(ctx, reinterpret_cast<const uint8_t*>(p), n);
}

// -- dg_set_provider_ex: a JS function as the unified provider (TABLE cells / LIST rows) -------

namespace {

struct JsProvider {
  JSContext* ctx = nullptr;
  JSValue fn = JS_UNDEFINED;
};

uint64_t js_provider_trampoline(dg_node_t* node, int32_t op, int32_t index, dg_node_t* cell, int32_t built,
                                void* user) {
  auto* p = static_cast<JsProvider*>(user);
  JSValue args[5] = {JS_NewInt32(p->ctx, op), JS_NewInt32(p->ctx, index), handle_to_js(p->ctx, kNode, cell),
                     JS_NewInt32(p->ctx, built), handle_to_js(p->ctx, kNode, node)};
  JSValue r = JS_Call(p->ctx, p->fn, JS_UNDEFINED, 5, args);
  uint64_t out = 0;
  if (JS_IsException(r)) {
    JSValue ex = JS_GetException(p->ctx);
    const char* msg = JS_ToCString(p->ctx, ex);
    std::fprintf(stderr, "dg_set_provider_ex provider threw: %s\n", msg != nullptr ? msg : "?");
    if (msg != nullptr) JS_FreeCString(p->ctx, msg);
    JS_FreeValue(p->ctx, ex);
  } else {
    double d = 0;
    if (JS_ToFloat64(p->ctx, &d, r) == 0 && d > 0) out = static_cast<uint64_t>(d);
  }
  JS_FreeValue(p->ctx, r);
  for (JSValue& a : args) JS_FreeValue(p->ctx, a);
  return out;
}

void js_provider_release(void* user) {
  auto* p = static_cast<JsProvider*>(user);
  JS_FreeValue(p->ctx, p->fn);
  delete p;
}

}  // namespace

JSValue manual_dg_set_provider_ex(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
  Call c(ctx, argc, argv, "dg_set_provider_ex");
  void* node = nullptr;
  if (!c.handle(0, "node", kNode, &node)) return JS_EXCEPTION;
  const bool has_fn = argc > 1 && JS_IsFunction(ctx, argv[1]);
  if (argc > 1 && !has_fn && !JS_IsNull(argv[1]) && !JS_IsUndefined(argv[1])) {
    return JS_ThrowTypeError(ctx, "dg_set_provider_ex: provider must be a function or null");
  }
  if (!has_fn) return JS_NewInt32(ctx, dg_set_provider_ex(static_cast<dg_node_t*>(node), nullptr, nullptr, nullptr));
  auto* p = new JsProvider{ctx, JS_DupValue(ctx, argv[1])};
  return JS_NewInt32(ctx, dg_set_provider_ex(static_cast<dg_node_t*>(node), &js_provider_trampoline, p,
                                             &js_provider_release));
}

namespace {
struct JsComp {
  JSContext* ctx;
  JSValue spec;
};

// Every JsComp, in registration order. A kind is never unregistered (the ABI
// contract: `user` must outlive the process), so the entries live until the
// host tears the runtime down - free_components() releases them then, with the
// rest of the host-owned JS values (otherwise the dup'd spec keeps the object
// on rt->gc_obj_list and JS_FreeRuntime() trips its leak assertion).
std::vector<JsComp*>& live_components() {
  static std::vector<JsComp*> v;
  return v;
}

void report_ex(JSContext* ctx, const char* what) {
  JSValue ex = JS_GetException(ctx);
  const char* msg = JS_ToCString(ctx, ex);
  std::fprintf(stderr, "dg_register_component %s threw: %s\n", what, msg != nullptr ? msg : "?");
  if (msg != nullptr) JS_FreeCString(ctx, msg);
  JS_FreeValue(ctx, ex);
}

int32_t status_of(JSContext* ctx, JSValue r, const char* what) {
  int32_t out = 0;
  if (JS_IsException(r)) {
    report_ex(ctx, what);
    out = DG_ERR_INTERNAL;
  } else if (JS_IsNumber(r)) {
    JS_ToInt32(ctx, &out, r);
  }
  JS_FreeValue(ctx, r);
  return out;
}

int32_t js_comp_create(dg_node_t* node, void* user) {
  auto* c = static_cast<JsComp*>(user);
  JSValue fn = JS_GetPropertyStr(c->ctx, c->spec, "create");
  int32_t st = 0;
  if (JS_IsFunction(c->ctx, fn)) {
    JSValue a = handle_to_js(c->ctx, kNode, node);
    st = status_of(c->ctx, JS_Call(c->ctx, fn, c->spec, 1, &a), "create");
    JS_FreeValue(c->ctx, a);
  }
  JS_FreeValue(c->ctx, fn);
  return st;
}

int32_t js_comp_set_prop(dg_node_t* node, int32_t prop, const dg_value* value, const char* text, uint32_t len,
                         void* user) {
  auto* c = static_cast<JsComp*>(user);
  JSValue fn = JS_GetPropertyStr(c->ctx, c->spec, "set_prop");
  int32_t st = 0;
  if (JS_IsFunction(c->ctx, fn)) {
    JSValue a[3] = {handle_to_js(c->ctx, kNode, node), JS_NewInt32(c->ctx, prop), JS_UNDEFINED};
    if (text != nullptr) a[2] = JS_NewStringLen(c->ctx, text, len);
    else if (value != nullptr && value->type == DG_VALUE_BOOL) a[2] = JS_NewBool(c->ctx, value->bits != 0);
    else if (value != nullptr) a[2] = JS_NewFloat64(c->ctx, static_cast<double>(value->number));
    st = status_of(c->ctx, JS_Call(c->ctx, fn, c->spec, 3, a), "set_prop");
    for (JSValue& v : a) JS_FreeValue(c->ctx, v);
  }
  JS_FreeValue(c->ctx, fn);
  return st;
}

int32_t js_comp_call(dg_node_t* node, int32_t method, const dg_value* args, int32_t n, dg_value* ret, void* user) {
  auto* c = static_cast<JsComp*>(user);
  JSValue fn = JS_GetPropertyStr(c->ctx, c->spec, "call");
  int32_t st = 0;
  if (JS_IsFunction(c->ctx, fn)) {
    JSValue arr = JS_NewArray(c->ctx);
    for (int32_t i = 0; i < n; ++i) {
      const dg_value& v = args[i];
      JS_SetPropertyUint32(c->ctx, arr, static_cast<uint32_t>(i),
                           v.type == DG_VALUE_BOOL ? JS_NewBool(c->ctx, v.bits != 0)
                                                   : JS_NewFloat64(c->ctx, static_cast<double>(v.number)));
    }
    JSValue a[3] = {handle_to_js(c->ctx, kNode, node), JS_NewInt32(c->ctx, method), arr};
    JSValue r = JS_Call(c->ctx, fn, c->spec, 3, a);
    if (JS_IsException(r)) {
      report_ex(c->ctx, "call");
      st = DG_ERR_INTERNAL;
    } else if (ret != nullptr && JS_IsBool(r)) {
      ret->type = DG_VALUE_BOOL;
      ret->bits = JS_ToBool(c->ctx, r) ? 1u : 0u;
    } else if (ret != nullptr && JS_IsNumber(r)) {
      double d = 0;
      JS_ToFloat64(c->ctx, &d, r);
      ret->type = DG_VALUE_FLOAT;
      ret->number = static_cast<float>(d);
    }
    JS_FreeValue(c->ctx, r);
    for (JSValue& v : a) JS_FreeValue(c->ctx, v);
  }
  JS_FreeValue(c->ctx, fn);
  return st;
}
}  // namespace

JSValue manual_dg_register_component(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
  if (argc < 2 || !JS_IsString(argv[0]) || !JS_IsObject(argv[1])) {
    return JS_ThrowTypeError(ctx, "dg_register_component: (name: string, spec: object) expected");
  }
  const char* name = JS_ToCString(ctx, argv[0]);
  if (name == nullptr) return JS_EXCEPTION;
  JSValueConst spec = argv[1];
  // Everything below outlives the call: dg copies names, so local storage is fine.
  std::vector<std::string> names;
  std::vector<dg_prop_decl> props;
  std::vector<dg_method_decl> methods;
  std::vector<std::string> evs;
  auto list = [&](const char* key) {
    JSValue a = JS_GetPropertyStr(ctx, spec, key);
    uint32_t len = 0;
    if (JS_IsObject(a)) {
      JSValue l = JS_GetPropertyStr(ctx, a, "length");
      JS_ToUint32(ctx, &len, l);
      JS_FreeValue(ctx, l);
    }
    return std::pair<JSValue, uint32_t>(a, len);
  };
  auto str = [&](JSValue o, const char* k) {
    JSValue v = JS_GetPropertyStr(ctx, o, k);
    const char* t = JS_ToCString(ctx, v);
    std::string r = t != nullptr ? t : "";
    if (t != nullptr) JS_FreeCString(ctx, t);
    JS_FreeValue(ctx, v);
    return r;
  };
  auto num = [&](JSValue o, const char* k, int32_t dflt) {
    JSValue v = JS_GetPropertyStr(ctx, o, k);
    int32_t r = dflt;
    if (JS_IsNumber(v)) JS_ToInt32(ctx, &r, v);
    JS_FreeValue(ctx, v);
    return r;
  };
  auto [pa, pn] = list("props");
  names.reserve(pn * 2 + 64);
  for (uint32_t i = 0; i < pn; ++i) {
    JSValue o = JS_GetPropertyUint32(ctx, pa, i);
    names.push_back(str(o, "name"));
    dg_prop_decl d{};
    d.size = sizeof(d);
    d.type = num(o, "type", DG_VALUE_FLOAT);
    props.push_back(d);
    JS_FreeValue(ctx, o);
  }
  JS_FreeValue(ctx, pa);
  auto [ea, en] = list("events");
  for (uint32_t i = 0; i < en; ++i) {
    JSValue v = JS_GetPropertyUint32(ctx, ea, i);
    const char* t = JS_ToCString(ctx, v);
    evs.push_back(t != nullptr ? t : "");
    if (t != nullptr) JS_FreeCString(ctx, t);
    JS_FreeValue(ctx, v);
  }
  JS_FreeValue(ctx, ea);
  auto [ma, mn] = list("methods");
  const size_t mbase = names.size();
  for (uint32_t i = 0; i < mn; ++i) {
    JSValue o = JS_GetPropertyUint32(ctx, ma, i);
    names.push_back(str(o, "name"));
    dg_method_decl d{};
    d.size = sizeof(d);
    d.min_args = static_cast<uint32_t>(num(o, "min", 0));
    d.max_args = static_cast<uint32_t>(num(o, "max", num(o, "min", 0)));
    d.ret_type = static_cast<uint32_t>(num(o, "ret", 0));
    methods.push_back(d);
    JS_FreeValue(ctx, o);
  }
  JS_FreeValue(ctx, ma);
  for (size_t i = 0; i < props.size(); ++i) props[i].name = names[i].c_str();
  for (size_t i = 0; i < methods.size(); ++i) methods[i].name = names[mbase + i].c_str();
  std::vector<const char*> evp;
  for (const auto& e : evs) evp.push_back(e.c_str());

  auto* jc = new JsComp{ctx, JS_DupValue(ctx, spec)};
  dg_component_def def{};
  def.size = sizeof(def);
  def.name = name;
  def.props = props.empty() ? nullptr : props.data();
  def.n_props = static_cast<uint32_t>(props.size());
  def.events = evp.empty() ? nullptr : evp.data();
  def.n_events = static_cast<uint32_t>(evp.size());
  def.methods = methods.empty() ? nullptr : methods.data();
  def.n_methods = static_cast<uint32_t>(methods.size());
  def.create = &js_comp_create;
  def.set_prop = &js_comp_set_prop;
  def.call = &js_comp_call;
  def.user = jc;
  int32_t kind = 0;
  const int32_t st = dg_register_component(&def, &kind);
  JS_FreeCString(ctx, name);
  if (st != DG_ERR_OK) {
    JS_FreeValue(ctx, jc->spec);
    delete jc;
    return JS_NewInt32(ctx, st);
  }
  live_components().push_back(jc);
  return JS_NewInt32(ctx, kind);
}

// Frees every registered kind's JsComp (see live_components()): releases the
// dup'd spec JSValue and the entry. Called by the host (dgjs_free()) when it
// tears the runtime down, before JS_FreeContext().
void free_components() {
  for (JsComp* jc : live_components()) {
    JS_FreeValue(jc->ctx, jc->spec);
    delete jc;
  }
  live_components().clear();
}

// -- dg_node_set_image_gl_texture: a JS function as the borrowed texture's release callback
// ------
//
// Same shape as JsProvider above: the function is heap-allocated and dup'd,
// the C release callback frees it when the texture is replaced, the node is
// removed, the window degrades GL -> CPU, or the call itself fails (the ABI
// layer fires it then - dg_set_provider_ex()'s "also if installing fails"
// precedent). A throwing function is reported like JsProvider's.

namespace {

struct JsGlRelease {
  JSContext* ctx = nullptr;
  JSValue fn = JS_UNDEFINED;
};

void js_gl_release_trampoline(void* user) {
  auto* p = static_cast<JsGlRelease*>(user);
  JSValue r = JS_Call(p->ctx, p->fn, JS_UNDEFINED, 0, nullptr);
  if (JS_IsException(r)) {
    JSValue ex = JS_GetException(p->ctx);
    const char* msg = JS_ToCString(p->ctx, ex);
    std::fprintf(stderr, "dg_node_set_image_gl_texture release threw: %s\n",
                 msg != nullptr ? msg : "?");
    if (msg != nullptr) JS_FreeCString(p->ctx, msg);
    JS_FreeValue(p->ctx, ex);
  }
  JS_FreeValue(p->ctx, r);
  JS_FreeValue(p->ctx, p->fn);
  delete p;
}

}  // namespace

JSValue manual_dg_node_set_image_gl_texture(JSContext* ctx, JSValueConst, int argc,
                                            JSValueConst* argv) {
  Call c(ctx, argc, argv, "dg_node_set_image_gl_texture");
  void* node = nullptr;
  if (!c.handle(0, "node", kNode, &node)) return JS_EXCEPTION;
  uint32_t tex_id = 0;
  if (!c.u32(1, "tex_id", &tex_id)) return JS_EXCEPTION;
  int32_t width = 0;
  if (!c.i32(2, "width", &width)) return JS_EXCEPTION;
  int32_t height = 0;
  if (!c.i32(3, "height", &height)) return JS_EXCEPTION;
  uint32_t origin = DG_GL_ORIGIN_TOP_LEFT;
  if (argc > 4 && !JS_IsUndefined(argv[4]) && !JS_IsNull(argv[4])) {
    if (!c.u32(4, "origin", &origin)) return JS_EXCEPTION;
  }
  dg_release_fn release = nullptr;
  void* user = nullptr;
  if (argc > 5 && JS_IsFunction(ctx, argv[5])) {
    auto* p = new JsGlRelease{ctx, JS_DupValue(ctx, argv[5])};
    release = &js_gl_release_trampoline;
    user = p;
  }
  return JS_NewInt32(ctx, dg_node_set_image_gl_texture(static_cast<dg_node_t*>(node), tex_id,
                                                       width, height, origin, release, user));
}

// -- dg_gl_get_proc_address: a void* return the generator cannot express ------

JSValue manual_dg_gl_get_proc_address(JSContext* ctx, JSValueConst, int argc,
                                      JSValueConst* argv) {
  Call c(ctx, argc, argv, "dg_gl_get_proc_address");
  const char* name = nullptr;
  size_t len = 0;
  if (!c.str(0, "name", &name, &len)) return JS_EXCEPTION;
  if (name == nullptr) return JS_NULL;
  void* addr = dg_gl_get_proc_address(name);
  if (addr == nullptr) return JS_NULL;
  return num_u64(ctx, static_cast<uint64_t>(reinterpret_cast<uintptr_t>(addr)));
}

}  // namespace dgq
