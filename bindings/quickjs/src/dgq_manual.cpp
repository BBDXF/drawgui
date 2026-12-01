// Hand-written bindings the generator cannot derive (listed in MANUAL in
// tools/gen_qjs.py).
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

JSValue manual_dg_debug_capture_png(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
  Call c(ctx, argc, argv, "dg_debug_capture_png");
  void* w = nullptr;
  if (!c.handle(0, "window", kWindow, &w)) return JS_EXCEPTION;
  const char* p = dg_debug_capture_png(static_cast<dg_window_t*>(w));
  if (p == nullptr) return JS_NULL;
  const uint32_t n = dg_debug_capture_png_len();
  return JS_NewArrayBufferCopy(ctx, reinterpret_cast<const uint8_t*>(p), n);
}

}  // namespace dgq
