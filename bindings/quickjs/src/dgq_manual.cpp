// Hand-written bindings the generator cannot derive (listed in MANUAL in
// tools/gen_qjs.py).
#include <cstdio>
#include <map>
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

// -- dg_lazy_set: a JS function as the synchronous row provider --------------

namespace {

struct LazyProvider {
  JSContext* ctx = nullptr;
  JSValue fn = JS_UNDEFINED;
};

// One entry per list handle (a replaced provider's function is released).
std::map<const void*, LazyProvider>& lazy_providers() {
  static std::map<const void*, LazyProvider> providers;
  return providers;
}

int32_t lazy_trampoline(dg_node_t* list, int32_t row, dg_node_t* root, int32_t built, void* user) {
  auto* p = static_cast<LazyProvider*>(user);
  JSValue args[4] = {JS_NewInt32(p->ctx, row), handle_to_js(p->ctx, kNode, root),
                     JS_NewInt32(p->ctx, built), handle_to_js(p->ctx, kNode, list)};
  JSValue r = JS_Call(p->ctx, p->fn, JS_UNDEFINED, 4, args);
  int32_t out = 0;
  if (JS_IsException(r)) {
    JSValue ex = JS_GetException(p->ctx);
    const char* msg = JS_ToCString(p->ctx, ex);
    std::fprintf(stderr, "dg_lazy_set provider threw: %s\n", msg != nullptr ? msg : "?");
    if (msg != nullptr) JS_FreeCString(p->ctx, msg);
    JS_FreeValue(p->ctx, ex);
  } else {
    JS_ToInt32(p->ctx, &out, r);
  }
  JS_FreeValue(p->ctx, r);
  for (JSValue& a : args) JS_FreeValue(p->ctx, a);
  return out;
}

}  // namespace

JSValue manual_dg_lazy_set(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
  Call c(ctx, argc, argv, "dg_lazy_set");
  void* list = nullptr;
  int32_t row_height = 0;
  int32_t count = 0;
  if (!c.handle(0, "list", kNode, &list) || !c.i32(1, "row_height", &row_height) ||
      !c.i32(2, "count", &count)) {
    return JS_EXCEPTION;
  }
  const bool has_fn = argc > 3 && JS_IsFunction(ctx, argv[3]);
  if (argc > 3 && !has_fn && !JS_IsNull(argv[3]) && !JS_IsUndefined(argv[3])) {
    return JS_ThrowTypeError(ctx, "dg_lazy_set: provider must be a function or null");
  }
  auto& providers = lazy_providers();
  LazyProvider& slot = providers[list];
  if (!JS_IsUndefined(slot.fn)) {
    JS_FreeValue(slot.ctx, slot.fn);
  }
  slot.ctx = ctx;
  slot.fn = has_fn ? JS_DupValue(ctx, argv[3]) : JS_UNDEFINED;
  const int32_t r = dg_lazy_set(static_cast<dg_node_t*>(list), row_height, count,
                                has_fn ? &lazy_trampoline : nullptr, has_fn ? &slot : nullptr);
  return JS_NewInt32(ctx, r);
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

}  // namespace dgq
