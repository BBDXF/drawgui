#include "dgq.h"

#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <string>
#include <unordered_set>

namespace dgq {

namespace {
std::unordered_set<uintptr_t>& handles(HandleKind k) {
  static std::unordered_set<uintptr_t> sets[kHandleKinds];
  return sets[k];
}
constexpr double kMaxSafe = 9007199254740992.0;  // 2^53
}  // namespace

void register_handle(HandleKind kind, const void* p) {
  if (p != nullptr) handles(kind).insert(reinterpret_cast<uintptr_t>(p));
}

bool known_handle(HandleKind kind, uintptr_t value) { return handles(kind).count(value) != 0; }

std::vector<const void*> issued_handles(HandleKind kind) {
  std::vector<const void*> out;
  for (uintptr_t v : handles(kind)) out.push_back(reinterpret_cast<const void*>(v));
  return out;
}

JSValue handle_to_js(JSContext* ctx, HandleKind kind, const void* p) {
  if (p == nullptr) return JS_NULL;
  register_handle(kind, p);
  return JS_NewFloat64(ctx, static_cast<double>(reinterpret_cast<uintptr_t>(p)));
}

JSValue str_or_null(JSContext* ctx, const char* s) {
  return s != nullptr ? JS_NewString(ctx, s) : JS_NULL;
}

JSValue num_u64(JSContext* ctx, uint64_t v) {
  if (static_cast<double>(v) <= kMaxSafe) return JS_NewFloat64(ctx, static_cast<double>(v));
  return JS_NewBigUint64(ctx, v);
}

Call::Call(JSContext* ctx, int argc, JSValueConst* argv, const char* fn)
    : ctx_(ctx), argc_(argc), argv_(argv), fn_(fn) {}

Call::~Call() {
  for (const char* s : owned_) JS_FreeCString(ctx_, s);
}

JSValueConst Call::arg(int idx) const { return idx < argc_ ? argv_[idx] : JS_UNDEFINED; }

bool Call::fail(const char* fmt, ...) {
  char buf[512];
  va_list ap;
  va_start(ap, fmt);
  std::vsnprintf(buf, sizeof buf, fmt, ap);
  va_end(ap);
  JS_ThrowTypeError(ctx_, "%s: %s", fn_, buf);
  return false;
}

bool Call::number(JSValueConst v, const char* what, double lo, double hi, bool integral,
                  double* out) {
  double d = 0;
  if (JS_IsBool(v)) {
    d = JS_ToBool(ctx_, v) ? 1.0 : 0.0;
  } else if (JS_IsNumber(v)) {
    if (JS_ToFloat64(ctx_, &d, v) < 0) return false;
  } else {
    return fail("'%s' must be a number", what);
  }
  if (std::isnan(d) || (integral && d != std::floor(d)) || d < lo || d > hi) {
    return fail("'%s' is out of range or not an integer", what);
  }
  *out = d;
  return true;
}

bool Call::i32(int idx, const char* name, int32_t* out) {
  double d;
  if (!number(arg(idx), name, -2147483648.0, 2147483647.0, true, &d)) return false;
  *out = static_cast<int32_t>(d);
  return true;
}
bool Call::u32(int idx, const char* name, uint32_t* out) {
  double d;
  if (!number(arg(idx), name, 0.0, 4294967295.0, true, &d)) return false;
  *out = static_cast<uint32_t>(d);
  return true;
}
bool Call::u16(int idx, const char* name, uint16_t* out) {
  double d;
  if (!number(arg(idx), name, 0.0, 65535.0, true, &d)) return false;
  *out = static_cast<uint16_t>(d);
  return true;
}
bool Call::f32(int idx, const char* name, float* out) {
  double d;
  if (!number(arg(idx), name, -1e300, 1e300, false, &d)) return false;
  *out = static_cast<float>(d);
  return true;
}
bool Call::to_u64(JSValueConst v, const char* what, uint64_t* out) {
  if (JS_IsBigInt(v)) {
    return JS_ToBigUint64(ctx_, out, v) >= 0;
  }
  double d;
  if (!number(v, what, 0.0, kMaxSafe, true, &d)) return false;
  *out = static_cast<uint64_t>(d);
  return true;
}
bool Call::u64(int idx, const char* name, uint64_t* out) { return to_u64(arg(idx), name, out); }

bool Call::handle(int idx, const char* name, HandleKind kind, void** out) {
  JSValueConst v = arg(idx);
  if (JS_IsNull(v) || JS_IsUndefined(v)) {
    *out = nullptr;
    return true;
  }
  double d;
  if (!number(v, name, 1.0, kMaxSafe, true, &d)) return false;
  const auto p = static_cast<uintptr_t>(d);
  if (!known_handle(kind, p)) return fail("'%s' is not a live handle of the expected kind", name);
  *out = reinterpret_cast<void*>(p);
  return true;
}

bool Call::str(int idx, const char* name, const char** out, size_t* len) {
  JSValueConst v = arg(idx);
  if (JS_IsNull(v) || JS_IsUndefined(v)) {
    *out = nullptr;
    if (len != nullptr) *len = 0;
    return true;
  }
  if (!JS_IsString(v)) return fail("'%s' must be a string or null", name);
  size_t n = 0;
  const char* s = JS_ToCStringLen(ctx_, &n, v);
  if (s == nullptr) return false;
  owned_.push_back(s);
  *out = s;
  if (len != nullptr) *len = n;
  return true;
}

bool Call::bytes(int idx, const char* name, const void** out, size_t* len) {
  JSValueConst v = arg(idx);
  *out = nullptr;
  *len = 0;
  if (JS_IsNull(v) || JS_IsUndefined(v)) return true;
  if (!JS_IsObject(v)) return fail("'%s' must be an ArrayBuffer or typed array", name);
  size_t off = 0;
  size_t blen = 0;
  size_t total = 0;
  if (JS_GetTypedArrayType(v) >= 0) {
    size_t bpe = 0;
    JSValue buf = JS_GetTypedArrayBuffer(ctx_, v, &off, &blen, &bpe);
    if (JS_IsException(buf)) return false;
    uint8_t* base = JS_GetArrayBuffer(ctx_, &total, buf);
    JS_FreeValue(ctx_, buf);
    if (base == nullptr) {
      if (JS_HasException(ctx_)) JS_FreeValue(ctx_, JS_GetException(ctx_));
      if (blen != 0) return fail("'%s' has a detached buffer", name);
      return true;
    }
    *out = base + off;
    *len = blen;
    return true;
  }
  uint8_t* p = JS_GetArrayBuffer(ctx_, &total, v);
  if (p == nullptr) {
    if (JS_HasException(ctx_)) {
      JS_FreeValue(ctx_, JS_GetException(ctx_));
      return fail("'%s' must be an ArrayBuffer or typed array", name);
    }
    return true;  // zero-length buffer
  }
  *out = p;
  *len = total;
  return true;
}

bool Call::array_len(JSValueConst arr, const char* name, uint32_t* n) {
  if (!JS_IsObject(arr)) return fail("'%s' must be an array", name);
  JSValue l = JS_GetPropertyStr(ctx_, arr, "length");
  const bool ok = JS_IsNumber(l) && JS_ToUint32(ctx_, n, l) == 0;
  JS_FreeValue(ctx_, l);
  if (!ok) return fail("'%s' must be an array", name);
  return true;
}

bool Call::str_array(int idx, const char* name, std::vector<const char*>* out, bool* present) {
  JSValueConst v = arg(idx);
  *present = false;
  if (JS_IsNull(v) || JS_IsUndefined(v)) return true;
  uint32_t n = 0;
  if (!array_len(v, name, &n)) return false;
  *present = true;
  out->reserve(n);
  for (uint32_t i = 0; i < n; ++i) {
    JSValue e = JS_GetPropertyUint32(ctx_, v, i);
    if (!JS_IsString(e)) {
      JS_FreeValue(ctx_, e);
      return fail("'%s'[%u] must be a string", name, i);
    }
    const char* s = JS_ToCString(ctx_, e);
    JS_FreeValue(ctx_, e);
    if (s == nullptr) return false;
    owned_.push_back(s);
    out->push_back(s);
  }
  return true;
}

template <typename T, typename Conv>
bool Call::num_array(int idx, const char* name, std::vector<T>* out, bool* present, Conv conv) {
  JSValueConst v = arg(idx);
  *present = false;
  if (JS_IsNull(v) || JS_IsUndefined(v)) return true;
  uint32_t n = 0;
  if (!array_len(v, name, &n)) return false;
  *present = true;
  out->reserve(n);
  for (uint32_t i = 0; i < n; ++i) {
    JSValue e = JS_GetPropertyUint32(ctx_, v, i);
    T t{};
    const bool ok = conv(e, &t);
    JS_FreeValue(ctx_, e);
    if (!ok) return false;
    out->push_back(t);
  }
  return true;
}

bool Call::num_array_u32(int idx, const char* name, std::vector<uint32_t>* out, bool* present) {
  return num_array(idx, name, out, present, [&](JSValueConst e, uint32_t* t) {
    double d;
    if (!number(e, name, 0.0, 4294967295.0, true, &d)) return false;
    *t = static_cast<uint32_t>(d);
    return true;
  });
}
bool Call::num_array_i32(int idx, const char* name, std::vector<int32_t>* out, bool* present) {
  return num_array(idx, name, out, present, [&](JSValueConst e, int32_t* t) {
    double d;
    if (!number(e, name, -2147483648.0, 2147483647.0, true, &d)) return false;
    *t = static_cast<int32_t>(d);
    return true;
  });
}
bool Call::num_array_u64(int idx, const char* name, std::vector<uint64_t>* out, bool* present) {
  return num_array(idx, name, out, present,
                   [&](JSValueConst e, uint64_t* t) { return to_u64(e, name, t); });
}
bool Call::num_array_f32(int idx, const char* name, std::vector<float>* out, bool* present) {
  return num_array(idx, name, out, present, [&](JSValueConst e, float* t) {
    double d;
    if (!number(e, name, -1e300, 1e300, false, &d)) return false;
    *t = static_cast<float>(d);
    return true;
  });
}

#define DGQ_FIELD(NAME, T, LO, HI, INTEGRAL)                                                \
  bool Call::field_##NAME(JSValueConst obj, const char* pname, const char* field, T* out) { \
    JSValue v = JS_GetPropertyStr(ctx_, obj, field);                                        \
    if (JS_IsException(v)) return false;                                                    \
    if (JS_IsUndefined(v)) return true;                                                     \
    std::string what = std::string(pname) + "." + field;                                    \
    double d;                                                                               \
    const bool ok = number(v, what.c_str(), LO, HI, INTEGRAL, &d);                          \
    JS_FreeValue(ctx_, v);                                                                  \
    if (!ok) return false;                                                                  \
    *out = static_cast<T>(d);                                                               \
    return true;                                                                            \
  }
DGQ_FIELD(i32, int32_t, -2147483648.0, 2147483647.0, true)
DGQ_FIELD(u32, uint32_t, 0.0, 4294967295.0, true)
DGQ_FIELD(u16, uint16_t, 0.0, 65535.0, true)
DGQ_FIELD(f32, float, -1e300, 1e300, false)
#undef DGQ_FIELD

bool Call::field_u64(JSValueConst obj, const char* pname, const char* field, uint64_t* out) {
  JSValue v = JS_GetPropertyStr(ctx_, obj, field);
  if (JS_IsException(v)) return false;
  if (JS_IsUndefined(v)) return true;
  std::string what = std::string(pname) + "." + field;
  const bool ok = to_u64(v, what.c_str(), out);
  JS_FreeValue(ctx_, v);
  return ok;
}

bool Call::field_str(JSValueConst obj, const char* pname, const char* field, const char** out) {
  JSValue v = JS_GetPropertyStr(ctx_, obj, field);
  if (JS_IsException(v)) return false;
  if (JS_IsUndefined(v) || JS_IsNull(v)) {
    JS_FreeValue(ctx_, v);
    return true;
  }
  if (!JS_IsString(v)) {
    JS_FreeValue(ctx_, v);
    return fail("'%s.%s' must be a string", pname, field);
  }
  const char* s = JS_ToCString(ctx_, v);
  JS_FreeValue(ctx_, v);
  if (s == nullptr) return false;
  owned_.push_back(s);
  *out = s;
  return true;
}

bool Call::len32(size_t len, const char* name, uint32_t* out) {
  if (len > 0xFFFFFFFFu) return fail("'%s' is larger than 4 GiB", name);
  *out = static_cast<uint32_t>(len);
  return true;
}

bool Call::same_len(bool present, size_t have, size_t want, const char* name, const char* of) {
  if (present && have != want) {
    return fail("'%s' has %zu entries but '%s' has %zu", name, have, of, want);
  }
  return true;
}

bool Call::rows_check(size_t cells, uint32_t rows) {
  if (rows == 0 ? cells != 0 : (cells % rows) != 0) {
    return fail("cell count %zu is not a multiple of rows (%u)", cells, rows);
  }
  return true;
}

bool Call::icon_size(size_t bytes, int32_t height, uint32_t row_bytes) {
  if (height < 0 || static_cast<uint64_t>(row_bytes) * static_cast<uint64_t>(height) > bytes) {
    return fail("pixel buffer (%zu bytes) is smaller than row_bytes * height", bytes);
  }
  return true;
}

// --- module registration -----------------------------------------------------

namespace {

int dg_module_init(JSContext* ctx, JSModuleDef* m) {
  for (size_t i = 0; i < kFunctionCount; ++i) {
    JSValue f = JS_NewCFunction(ctx, kFunctions[i].fn, kFunctions[i].name, kFunctions[i].arity);
    if (JS_SetModuleExport(ctx, m, kFunctions[i].name, f) < 0) return -1;
  }
  const struct {
    const char* name;
    const ConstEntry* entries;
    size_t count;
  } tables[] = {{"constants", kConstants, kConstantCount}, {"token", kTokens, kTokenCount}};
  for (const auto& t : tables) {
    JSValue o = JS_NewObject(ctx);
    for (size_t i = 0; i < t.count; ++i) {
      JS_DefinePropertyValueStr(ctx, o, t.entries[i].name, JS_NewFloat64(ctx, t.entries[i].value),
                                JS_PROP_ENUMERABLE);
    }
    if (JS_SetModuleExport(ctx, m, t.name, o) < 0) return -1;
  }
  JSValue prop = JS_NewObject(ctx);
  JSValue info = JS_NewObject(ctx);
  for (size_t i = 0; i < kPropCount; ++i) {
    const PropEntry& p = kProps[i];
    JS_DefinePropertyValueStr(ctx, prop, p.name, JS_NewFloat64(ctx, p.id), JS_PROP_ENUMERABLE);
    JSValue o = JS_NewObject(ctx);
    JS_SetPropertyStr(ctx, o, "id", JS_NewFloat64(ctx, p.id));
    JS_SetPropertyStr(ctx, o, "type", JS_NewString(ctx, p.type));
    JSValue vals = JS_NewArray(ctx);
    uint32_t n = 0;
    const char* s = p.values;
    while (*s != '\0') {
      const char* e = s;
      while (*e != '\0' && *e != '|') ++e;
      JS_SetPropertyUint32(ctx, vals, n++, JS_NewStringLen(ctx, s, static_cast<size_t>(e - s)));
      s = (*e == '|') ? e + 1 : e;
    }
    JS_SetPropertyStr(ctx, o, "values", vals);
    JS_DefinePropertyValueStr(ctx, info, p.name, o, JS_PROP_ENUMERABLE);
  }
  if (JS_SetModuleExport(ctx, m, "prop", prop) < 0) return -1;
  if (JS_SetModuleExport(ctx, m, "prop_info", info) < 0) return -1;
  return 0;
}

}  // namespace

bool register_dg_module(JSContext* ctx) {
  JSModuleDef* m = JS_NewCModule(ctx, "dg", dg_module_init);
  if (m == nullptr) return false;
  for (size_t i = 0; i < kFunctionCount; ++i) JS_AddModuleExport(ctx, m, kFunctions[i].name);
  JS_AddModuleExport(ctx, m, "constants");
  JS_AddModuleExport(ctx, m, "prop");
  JS_AddModuleExport(ctx, m, "prop_info");
  JS_AddModuleExport(ctx, m, "token");
  return true;
}

}  // namespace dgq
