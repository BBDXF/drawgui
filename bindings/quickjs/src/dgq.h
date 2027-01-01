// dgq.h - marshalling helpers shared by the generated QuickJS bindings
// (dg_qjs.generated.cpp), the hand-written functions (dgq_manual.cpp) and the
// host (host.cpp). JS runs on the main thread only; nothing here is
// thread-safe, by design.
#pragma once

#include <quickjs.h>

#include <cstddef>
#include <cstdint>
#include <vector>

#include "drawgui/abi/drawgui.h"

namespace dgq {

enum HandleKind { kApp = 0, kWindow = 1, kNode = 2, kTheme = 3, kModel = 4, kHandleKinds = 5 };

// Handle registry: a handle number is only accepted back if the library handed
// it out (wrappers are never freed - drawgui.def.toml - so the set only grows).
void register_handle(HandleKind kind, const void* p);
bool known_handle(HandleKind kind, uintptr_t value);
// Every handle of `kind` handed out so far (the host destroys leaked apps at exit).
std::vector<const void*> issued_handles(HandleKind kind);
JSValue handle_to_js(JSContext* ctx, HandleKind kind, const void* p);  // null -> JS_NULL

JSValue str_or_null(JSContext* ctx, const char* s);
inline JSValue num_i32(JSContext* ctx, int32_t v) { return JS_NewInt32(ctx, v); }
inline JSValue num_u16(JSContext* ctx, uint16_t v) { return JS_NewInt32(ctx, v); }
inline JSValue num_u32(JSContext* ctx, uint32_t v) { return JS_NewUint32(ctx, v); }
inline JSValue num_f32(JSContext* ctx, float v) { return JS_NewFloat64(ctx, static_cast<double>(v)); }
JSValue num_u64(JSContext* ctx, uint64_t v);  // number when <= 2^53, else BigInt

// One call's argument reader. Every failing accessor throws a TypeError on
// the context and returns false; owned strings are released in the dtor.
class Call {
 public:
  Call(JSContext* ctx, int argc, JSValueConst* argv, const char* fn);
  ~Call();
  Call(const Call&) = delete;
  Call& operator=(const Call&) = delete;

  bool i32(int idx, const char* name, int32_t* out);
  bool u32(int idx, const char* name, uint32_t* out);
  bool u16(int idx, const char* name, uint16_t* out);
  bool f32(int idx, const char* name, float* out);
  bool u64(int idx, const char* name, uint64_t* out);
  bool handle(int idx, const char* name, HandleKind kind, void** out);
  bool str(int idx, const char* name, const char** out, size_t* len);
  bool bytes(int idx, const char* name, const void** out, size_t* len);
  bool str_array(int idx, const char* name, std::vector<const char*>* out, bool* present);
  bool num_array_u32(int idx, const char* name, std::vector<uint32_t>* out, bool* present);
  bool num_array_i32(int idx, const char* name, std::vector<int32_t>* out, bool* present);
  bool num_array_u64(int idx, const char* name, std::vector<uint64_t>* out, bool* present);
  bool num_array_f32(int idx, const char* name, std::vector<float>* out, bool* present);

  // struct-field readers (property `field` of object `obj`; absent -> untouched)
  bool field_i32(JSValueConst obj, const char* pname, const char* field, int32_t* out);
  bool field_u32(JSValueConst obj, const char* pname, const char* field, uint32_t* out);
  bool field_u16(JSValueConst obj, const char* pname, const char* field, uint16_t* out);
  bool field_f32(JSValueConst obj, const char* pname, const char* field, float* out);
  bool field_u64(JSValueConst obj, const char* pname, const char* field, uint64_t* out);
  bool field_str(JSValueConst obj, const char* pname, const char* field, const char** out);

  bool len32(size_t len, const char* name, uint32_t* out);
  bool same_len(bool present, size_t have, size_t want, const char* name, const char* of);
  bool rows_check(size_t cells, uint32_t rows);
  bool icon_size(size_t bytes, int32_t height, uint32_t row_bytes);

  JSValueConst arg(int idx) const;
  bool fail(const char* fmt, ...);

 private:
  bool number(JSValueConst v, const char* what, double lo, double hi, bool integral, double* out);
  bool to_u64(JSValueConst v, const char* what, uint64_t* out);
  bool array_len(JSValueConst arr, const char* name, uint32_t* n);
  template <typename T, typename Conv>
  bool num_array(int idx, const char* name, std::vector<T>* out, bool* present, Conv conv);

  JSContext* ctx_;
  int argc_;
  JSValueConst* argv_;
  const char* fn_;
  std::vector<const char*> owned_;
};

struct FunctionEntry {
  const char* name;
  JSCFunction* fn;
  int arity;
};
struct ConstEntry {
  const char* name;
  double value;
};

struct PropEntry {
  const char* name;
  double id;
  const char* type;
  const char* values;  // '|'-separated enum value names, "" when none
};

// Defined in dg_qjs.generated.cpp.
extern const FunctionEntry kFunctions[];
extern const size_t kFunctionCount;
extern const ConstEntry kConstants[];
extern const size_t kConstantCount;
extern const PropEntry kProps[];
extern const size_t kPropCount;
extern const ConstEntry kTokens[];
extern const size_t kTokenCount;

// Defined in dgq_manual.cpp.
JSValue manual_dg_poll_events(JSContext* ctx, JSValueConst this_val, int argc, JSValueConst* argv);
JSValue manual_dg_debug_capture_png(JSContext* ctx, JSValueConst this_val, int argc,
                                    JSValueConst* argv);

JSValue manual_dg_set_provider_ex(JSContext* ctx, JSValueConst this_val, int argc, JSValueConst* argv);
JSValue manual_dg_call(JSContext* ctx, JSValueConst this_val, int argc, JSValueConst* argv);
JSValue manual_dg_register_component(JSContext* ctx, JSValueConst this_val, int argc, JSValueConst* argv);
JSValue manual_dg_node_set_image_gl_texture(JSContext* ctx, JSValueConst this_val, int argc,
                                            JSValueConst* argv);
JSValue manual_dg_gl_get_proc_address(JSContext* ctx, JSValueConst this_val, int argc,
                                      JSValueConst* argv);

// dg_poll_events() as a JS array of event objects (also used by the host loop).
JSValue poll_events_to_array(JSContext* ctx, dg_app_t* app, int32_t max);

// Registers the native module "dg" on ctx (import * as dg from "dg").
bool register_dg_module(JSContext* ctx);

// Frees the state of every dg_register_component() kind: each entry holds a
// dup'd spec JSValue, and kinds are never unregistered (the ABI keeps `user`
// for the life of the process). The host calls this when it tears the runtime
// down, before JS_FreeContext() - otherwise the dup'd specs keep objects on
// rt->gc_obj_list and JS_FreeRuntime() trips its leak assertion.
void free_components();

}  // namespace dgq
