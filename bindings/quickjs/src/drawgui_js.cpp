// drawgui_js - the embeddable QuickJS runtime for drawgui (see
// include/drawgui/js/drawgui_js.h). drawgui_qjs is a thin main over it.
//
// JS runs ONLY on the thread that calls main(). The C ABI stays poll-based
// (no C callbacks): the loop below pumps dg_wait_events()/dg_poll_events() and
// hands the events to the JS handler registered with host.set_event_handler()
// (bindings/quickjs/js/drawgui.js turns that into on(node, kind, fn)).
//
// Native modules: "dg" (every ABI function, generated) and "host" (this file).
// Globals: setTimeout/clearTimeout/setInterval/clearInterval/queueMicrotask,
// console, print.
#include "drawgui/js/drawgui_js.h"

#include <quickjs.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include "dgq.h"
#include "drawgui/abi/drawgui.h"

#ifdef _WIN32
#include <stdlib.h>
#endif

extern "C" {
extern const unsigned char dgq_drawgui_js[];
extern const unsigned long dgq_drawgui_js_len;
}

namespace {

using Clock = std::chrono::steady_clock;

double now_ms() {
  return std::chrono::duration<double, std::milli>(Clock::now().time_since_epoch()).count();
}

struct Timer {
  int id;
  unsigned long seq;
  double deadline;
  double interval;  // < 0: one shot
  JSValue fn;
  std::vector<JSValue> args;
};

struct Host {
  JSRuntime* rt = nullptr;
  JSContext* ctx = nullptr;
  std::vector<Timer> timers;
  int next_timer_id = 1;
  unsigned long next_seq = 0;
  bool quit = false;
  int exit_code = 0;
  dg_app_t* app = nullptr;
  JSValue handler = JS_UNDEFINED;
  std::vector<std::string> argv;
  std::vector<std::thread> threads;
  JSValue main_promise = JS_UNDEFINED;
  dgjs_hooks hooks{};
  std::vector<std::string> paths;
  bool finished = false;
  std::vector<std::pair<JSValue, JSValue>> rejected;  // unhandled so far
};

Host* g_host = nullptr;

std::string display(JSContext* ctx, JSValueConst v) {
  if (JS_IsString(v)) {
    const char* s = JS_ToCString(ctx, v);
    std::string r = s ? s : "";
    JS_FreeCString(ctx, s);
    return r;
  }
  if (JS_IsObject(v) && !JS_IsFunction(ctx, v) && !JS_IsError(v)) {
    JSValue g = JS_GetGlobalObject(ctx);
    JSValue json = JS_GetPropertyStr(ctx, g, "JSON");
    JSValue fn = JS_GetPropertyStr(ctx, json, "stringify");
    JSValue res = JS_Call(ctx, fn, json, 1, &v);
    JS_FreeValue(ctx, fn);
    JS_FreeValue(ctx, json);
    JS_FreeValue(ctx, g);
    if (JS_IsString(res)) {
      const char* s = JS_ToCString(ctx, res);
      std::string r = s ? s : "";
      JS_FreeCString(ctx, s);
      JS_FreeValue(ctx, res);
      return r;
    }
    if (JS_IsException(res)) JS_FreeValue(ctx, JS_GetException(ctx));
    JS_FreeValue(ctx, res);
  }
  const char* s = JS_ToCString(ctx, v);
  std::string r = s ? s : "<unprintable>";
  if (s) JS_FreeCString(ctx, s);
  return r;
}

void dump_exception_value(JSContext* ctx, JSValueConst exc) {
  std::string msg = display(ctx, exc);
  if (JS_IsError(exc)) {
    JSValue stack = JS_GetPropertyStr(ctx, exc, "stack");
    if (JS_IsString(stack)) msg += "\n" + display(ctx, stack);
    JS_FreeValue(ctx, stack);
  }
  std::fprintf(stderr, "Uncaught: %s\n", msg.c_str());
  std::fflush(stderr);
}

void fatal(Host& h, int code = 1) {
  if (!h.quit || h.exit_code == 0) h.exit_code = code;
  h.quit = true;
}

void report_pending_exception(Host& h) {
  JSValue exc = JS_GetException(h.ctx);
  dump_exception_value(h.ctx, exc);
  JS_FreeValue(h.ctx, exc);
  fatal(h);
}

void drain_jobs(Host& h) {
  for (;;) {
    JSContext* c = nullptr;
    const int r = JS_ExecutePendingJob(h.rt, &c);
    if (r == 0) break;
    if (r < 0) {
      report_pending_exception(h);
      return;
    }
  }
  if (!h.rejected.empty()) {
    std::fprintf(stderr, "Unhandled promise rejection: ");
    dump_exception_value(h.ctx, h.rejected.front().second);
    fatal(h);
  }
}

// --- console -------------------------------------------------------------------

JSValue js_console_log(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv, int magic) {
  std::string line;
  for (int i = 0; i < argc; ++i) {
    if (i) line += ' ';
    line += display(ctx, argv[i]);
  }
  line += '\n';
  std::FILE* f = magic == 0 ? stdout : stderr;
  std::fwrite(line.data(), 1, line.size(), f);
  std::fflush(f);
  return JS_UNDEFINED;
}

// --- timers --------------------------------------------------------------------

JSValue add_timer(JSContext* ctx, int argc, JSValueConst* argv, bool repeat) {
  Host& h = *g_host;
  if (argc < 1 || !JS_IsFunction(ctx, argv[0])) return JS_ThrowTypeError(ctx, "callback must be a function");
  double ms = 0;
  if (argc > 1 && !JS_IsUndefined(argv[1]) && JS_ToFloat64(ctx, &ms, argv[1]) < 0) return JS_EXCEPTION;
  if (!(ms >= 0)) ms = 0;
  if (ms < 1 && repeat) ms = 1;
  Timer t;
  t.id = h.next_timer_id++;
  t.seq = h.next_seq++;
  t.deadline = now_ms() + ms;
  t.interval = repeat ? ms : -1;
  t.fn = JS_DupValue(ctx, argv[0]);
  for (int i = 2; i < argc; ++i) t.args.push_back(JS_DupValue(ctx, argv[i]));
  h.timers.push_back(std::move(t));
  return JS_NewInt32(ctx, h.timers.back().id);
}

void free_timer(Host& h, Timer& t) {
  JS_FreeValue(h.ctx, t.fn);
  for (JSValue a : t.args) JS_FreeValue(h.ctx, a);
  t.args.clear();
}

JSValue js_set_timeout(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
  return add_timer(ctx, argc, argv, false);
}
JSValue js_set_interval(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
  return add_timer(ctx, argc, argv, true);
}
JSValue js_clear_timer(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
  Host& h = *g_host;
  int32_t id = 0;
  if (argc < 1 || JS_ToInt32(ctx, &id, argv[0]) < 0) return JS_UNDEFINED;
  for (size_t i = 0; i < h.timers.size(); ++i) {
    if (h.timers[i].id == id) {
      free_timer(h, h.timers[i]);
      h.timers.erase(h.timers.begin() + static_cast<std::ptrdiff_t>(i));
      break;
    }
  }
  return JS_UNDEFINED;
}

JSValue js_queue_microtask(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
  if (argc < 1 || !JS_IsFunction(ctx, argv[0])) return JS_ThrowTypeError(ctx, "callback must be a function");
  JS_EnqueueJob(
      ctx,
      [](JSContext* c, int, JSValueConst* a) -> JSValue { return JS_Call(c, a[0], JS_UNDEFINED, 0, nullptr); },
      1, argv);
  return JS_UNDEFINED;
}

double next_deadline(const Host& h) {
  double best = -1;
  for (const Timer& t : h.timers) {
    if (best < 0 || t.deadline < best) best = t.deadline;
  }
  return best;
}

void run_due_timers(Host& h) {
  const double now = now_ms();
  std::vector<std::pair<double, unsigned long>> due;
  for (const Timer& t : h.timers) {
    if (t.deadline <= now) due.emplace_back(t.deadline, t.seq);
  }
  std::sort(due.begin(), due.end());
  for (const auto& d : due) {
    if (h.quit) return;
    auto it = std::find_if(h.timers.begin(), h.timers.end(),
                           [&](const Timer& t) { return t.seq == d.second; });
    if (it == h.timers.end()) continue;  // cleared by an earlier callback
    Timer t = *it;  // copy: the callback may add/clear timers
    JSValue fn = JS_DupValue(h.ctx, t.fn);
    std::vector<JSValue> args;
    for (JSValue a : t.args) args.push_back(JS_DupValue(h.ctx, a));
    if (t.interval >= 0) {
      it->deadline = std::max(now_ms(), t.deadline + t.interval);
      it->seq = h.next_seq++;
    } else {
      free_timer(h, *it);
      h.timers.erase(it);
    }
    JSValue r = JS_Call(h.ctx, fn, JS_UNDEFINED, static_cast<int>(args.size()), args.data());
    if (JS_IsException(r)) report_pending_exception(h);
    JS_FreeValue(h.ctx, r);
    JS_FreeValue(h.ctx, fn);
    for (JSValue a : args) JS_FreeValue(h.ctx, a);
    drain_jobs(h);
  }
}

// --- "host" module ---------------------------------------------------------------

JSValue host_set_app(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
  dgq::Call c(ctx, argc, argv, "host.set_app");
  void* p = nullptr;
  if (!c.handle(0, "app", dgq::kApp, &p)) return JS_EXCEPTION;
  g_host->app = static_cast<dg_app_t*>(p);
  return JS_UNDEFINED;
}

JSValue host_set_event_handler(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
  Host& h = *g_host;
  JS_FreeValue(ctx, h.handler);
  h.handler = JS_UNDEFINED;
  if (argc > 0 && JS_IsFunction(ctx, argv[0])) h.handler = JS_DupValue(ctx, argv[0]);
  return JS_UNDEFINED;
}

JSValue host_quit(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
  int32_t code = 0;
  if (argc > 0 && JS_ToInt32(ctx, &code, argv[0]) < 0) return JS_EXCEPTION;
  Host& h = *g_host;
  if (!h.quit) h.exit_code = code;
  h.quit = true;
  return JS_UNDEFINED;
}

JSValue host_env(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
  if (argc < 1) return JS_UNDEFINED;
  const char* n = JS_ToCString(ctx, argv[0]);
  if (!n) return JS_EXCEPTION;
  const char* v = std::getenv(n);
  JS_FreeCString(ctx, n);
  return v ? JS_NewString(ctx, v) : JS_NULL;
}

JSValue host_now(JSContext* ctx, JSValueConst, int, JSValueConst*) { return JS_NewFloat64(ctx, now_ms()); }

JSValue host_read_file(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
  if (argc < 1) return JS_UNDEFINED;
  const char* n = JS_ToCString(ctx, argv[0]);
  if (!n) return JS_EXCEPTION;
  std::ifstream in(n, std::ios::binary);
  JS_FreeCString(ctx, n);
  if (!in) return JS_NULL;
  std::stringstream ss;
  ss << in.rdbuf();
  const std::string s = ss.str();
  return JS_NewStringLen(ctx, s.data(), s.size());
}

// Test aid: a native thread posts dg_post_user_event(app, payload) after
// delay_ms - the same path a libmpv/curl worker thread uses.
JSValue host_test_post_from_thread(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
  dgq::Call c(ctx, argc, argv, "host.test_post_from_thread");
  void* p = nullptr;
  uint64_t payload = 0;
  int32_t delay = 0;
  int32_t count = 1;
  if (!c.handle(0, "app", dgq::kApp, &p) || !c.u64(1, "payload", &payload) ||
      !c.i32(2, "delay_ms", &delay)) {
    return JS_EXCEPTION;
  }
  if (argc > 3 && !JS_IsUndefined(argv[3]) && !c.i32(3, "count", &count)) return JS_EXCEPTION;
  dg_app_t* app = static_cast<dg_app_t*>(p);
  g_host->threads.emplace_back([app, payload, delay, count] {
    std::this_thread::sleep_for(std::chrono::milliseconds(delay));
    for (int32_t i = 0; i < count; ++i) dg_post_user_event(app, payload + static_cast<uint64_t>(i));
  });
  return JS_UNDEFINED;
}

int host_module_init(JSContext* ctx, JSModuleDef* m) {
  const struct {
    const char* name;
    JSCFunction* fn;
    int arity;
  } fns[] = {{"set_app", host_set_app, 1},
             {"set_event_handler", host_set_event_handler, 1},
             {"quit", host_quit, 1},
             {"env", host_env, 1},
             {"now", host_now, 0},
             {"read_file", host_read_file, 1},
             {"test_post_from_thread", host_test_post_from_thread, 4}};
  for (const auto& f : fns) {
    if (JS_SetModuleExport(ctx, m, f.name, JS_NewCFunction(ctx, f.fn, f.name, f.arity)) < 0) return -1;
  }
  JSValue arr = JS_NewArray(ctx);
  for (size_t i = 0; i < g_host->argv.size(); ++i) {
    JS_SetPropertyUint32(ctx, arr, static_cast<uint32_t>(i), JS_NewString(ctx, g_host->argv[i].c_str()));
  }
  return JS_SetModuleExport(ctx, m, "argv", arr);
}

bool register_host_module(JSContext* ctx) {
  JSModuleDef* m = JS_NewCModule(ctx, "host", host_module_init);
  if (!m) return false;
  for (const char* n : {"set_app", "set_event_handler", "quit", "env", "now", "read_file",
                        "test_post_from_thread", "argv"}) {
    JS_AddModuleExport(ctx, m, n);
  }
  return true;
}

// --- module loading ---------------------------------------------------------------

char* normalize(JSContext* ctx, const char* base, const char* name, void*) {
  if (name[0] != '.') return js_strdup(ctx, name);
  std::string b = base ? base : "";
  const size_t slash = b.find_last_of("/\\");
  std::string dir = slash == std::string::npos ? "" : b.substr(0, slash + 1);
  std::string n = name;
  // collapse leading ./ and ../ segments
  for (;;) {
    if (n.rfind("./", 0) == 0) {
      n.erase(0, 2);
    } else if (n.rfind("../", 0) == 0) {
      n.erase(0, 3);
      if (!dir.empty()) {
        dir.pop_back();
        const size_t s2 = dir.find_last_of("/\\");
        dir = s2 == std::string::npos ? "" : dir.substr(0, s2 + 1);
      }
    } else {
      break;
    }
  }
  return js_strdup(ctx, (dir + n).c_str());
}

JSModuleDef* compile_module(JSContext* ctx, const std::string& src, const char* name) {
  JSValue f = JS_Eval(ctx, src.c_str(), src.size(), name, JS_EVAL_TYPE_MODULE | JS_EVAL_FLAG_COMPILE_ONLY);
  if (JS_IsException(f)) return nullptr;
  auto* m = static_cast<JSModuleDef*>(JS_VALUE_GET_PTR(f));
  JS_FreeValue(ctx, f);
  return m;
}

JSModuleDef* loader(JSContext* ctx, const char* name, void*) {
  if (std::strcmp(name, "drawgui") == 0) {
    std::string src(reinterpret_cast<const char*>(dgq_drawgui_js), dgq_drawgui_js_len);
    return compile_module(ctx, src, "drawgui");
  }
  std::ifstream in(name, std::ios::binary);
  if (!in && g_host) {
    for (const std::string& dir : g_host->paths) {
      const char last = dir.empty() ? '/' : dir.back();
      in.clear();
      in.open(dir + (last == '/' || last == '\\' ? "" : "/") + name, std::ios::binary);
      if (in) break;
    }
  }
  if (!in) {
    JS_ThrowReferenceError(ctx, "could not load module '%s'", name);
    return nullptr;
  }
  std::stringstream ss;
  ss << in.rdbuf();
  return compile_module(ctx, ss.str(), name);
}

// A rejection is "unhandled" only if nothing attaches a handler before the job
// queue is empty (`try { await Promise.reject(e) } catch {}` attaches one a
// tick later), so the tracker records it and check_rejections() judges it.
void rejection_tracker(JSContext* ctx, JSValueConst promise, JSValueConst reason, bool is_handled, void*) {
  if (!g_host) return;
  auto& v = g_host->rejected;
  if (is_handled) {
    for (size_t i = 0; i < v.size(); ++i) {
      if (JS_VALUE_GET_PTR(v[i].first) == JS_VALUE_GET_PTR(promise)) {
        JS_FreeValue(ctx, v[i].first);
        JS_FreeValue(ctx, v[i].second);
        v.erase(v.begin() + static_cast<std::ptrdiff_t>(i));
        return;
      }
    }
    return;
  }
  v.emplace_back(JS_DupValue(ctx, promise), JS_DupValue(ctx, reason));
}

// --- loop ----------------------------------------------------------------------------

void dispatch_events(Host& h) {
  for (;;) {
    JSValue arr = dgq::poll_events_to_array(h.ctx, h.app, 64);
    JSValue len = JS_GetPropertyStr(h.ctx, arr, "length");
    uint32_t n = 0;
    JS_ToUint32(h.ctx, &n, len);
    JS_FreeValue(h.ctx, len);
    if (n == 0) {
      JS_FreeValue(h.ctx, arr);
      return;
    }
    if (JS_IsFunction(h.ctx, h.handler)) {
      JSValue r = JS_Call(h.ctx, h.handler, JS_UNDEFINED, 1, &arr);
      if (JS_IsException(r)) report_pending_exception(h);
      JS_FreeValue(h.ctx, r);
      drain_jobs(h);
    }
    JS_FreeValue(h.ctx, arr);
    if (n < 64 || h.quit) return;
  }
}

std::string read_all(const char* path, bool* ok) {
  std::ifstream in(path, std::ios::binary);
  *ok = static_cast<bool>(in);
  std::stringstream ss;
  if (in) ss << in.rdbuf();
  return ss.str();
}


void finish(Host& h) {
  if (h.finished) return;
  h.finished = true;
  // a module that threw during evaluation rejects its promise
  if (!h.quit || h.exit_code == 0) {
    if (JS_IsObject(h.main_promise) && JS_PromiseState(h.ctx, h.main_promise) == JS_PROMISE_REJECTED) {
      JSValue r = JS_PromiseResult(h.ctx, h.main_promise);
      dump_exception_value(h.ctx, r);
      JS_FreeValue(h.ctx, r);
      h.exit_code = 1;
    }
  }
  for (auto& t : h.threads) t.join();
  h.threads.clear();
  if (h.hooks.shutdown) h.hooks.shutdown(h.ctx, h.hooks.user);
  // Destroy every app the script created and did not destroy itself -
  // dg_app_destroy() on an already destroyed handle is a harmless no-op.
  for (const void* app : dgq::issued_handles(dgq::kApp)) {
    dg_app_destroy(static_cast<dg_app_t*>(const_cast<void*>(app)));
  }
  h.app = nullptr;
  h.quit = true;  // drain below only reports, it cannot change the exit code
  for (;;) {
    JSContext* jc = nullptr;
    if (JS_ExecutePendingJob(h.rt, &jc) <= 0) break;
  }
}

int start_module(Host& h, const char* src, size_t len, const char* name) {
  JSValue fn = JS_Eval(h.ctx, src, len, name, JS_EVAL_TYPE_MODULE | JS_EVAL_FLAG_COMPILE_ONLY);
  if (JS_IsException(fn)) {
    report_pending_exception(h);
  } else {
    h.main_promise = JS_EvalFunction(h.ctx, fn);
    if (JS_IsException(h.main_promise)) {
      h.main_promise = JS_UNDEFINED;
      report_pending_exception(h);
    }
  }
  return 0;
}

}  // namespace

extern "C" {

const char* dgjs_version(void) { return "0.3.0"; }

double dgjs_now_ms(void) { return now_ms(); }

dgjs_t* dgjs_new(int argc, const char* const* argv) {
  if (g_host) return nullptr;  // one runtime per process
  auto* h = new Host();
  for (int i = 0; i < argc; ++i) h->argv.emplace_back(argv[i]);
  h->rt = JS_NewRuntime();
  if (!h->rt) {
    delete h;
    return nullptr;
  }
  h->ctx = JS_NewContext(h->rt);
  if (!h->ctx) {
    JS_FreeRuntime(h->rt);
    delete h;
    return nullptr;
  }
  g_host = h;
  JS_SetMemoryLimit(h->rt, 0);
  JS_SetModuleLoaderFunc(h->rt, normalize, loader, nullptr);
  JS_SetHostPromiseRejectionTracker(h->rt, rejection_tracker, nullptr);

  JSContext* ctx = h->ctx;
  JSValue g = JS_GetGlobalObject(ctx);
  JS_SetPropertyStr(ctx, g, "setTimeout", JS_NewCFunction(ctx, js_set_timeout, "setTimeout", 2));
  JS_SetPropertyStr(ctx, g, "setInterval", JS_NewCFunction(ctx, js_set_interval, "setInterval", 2));
  JS_SetPropertyStr(ctx, g, "clearTimeout", JS_NewCFunction(ctx, js_clear_timer, "clearTimeout", 1));
  JS_SetPropertyStr(ctx, g, "clearInterval", JS_NewCFunction(ctx, js_clear_timer, "clearInterval", 1));
  JS_SetPropertyStr(ctx, g, "queueMicrotask", JS_NewCFunction(ctx, js_queue_microtask, "queueMicrotask", 1));
  JSValue console = JS_NewObject(ctx);
  const char* names[] = {"log", "info", "debug", "error", "warn"};
  for (int i = 0; i < 5; ++i) {
    JS_SetPropertyStr(ctx, console, names[i],
                      JS_NewCFunctionMagic(ctx, js_console_log, names[i], 0, JS_CFUNC_generic_magic, i < 3 ? 0 : 1));
  }
  JS_SetPropertyStr(ctx, g, "console", console);
  JS_SetPropertyStr(ctx, g, "print", JS_NewCFunctionMagic(ctx, js_console_log, "print", 0, JS_CFUNC_generic_magic, 0));
  JS_FreeValue(ctx, g);

  if (!dgq::register_dg_module(ctx) || !register_host_module(ctx)) {
    std::fprintf(stderr, "drawgui_js: module registration failed\n");
    dgjs_free(reinterpret_cast<dgjs_t*>(h));
    return nullptr;
  }
  return reinterpret_cast<dgjs_t*>(h);
}

JSRuntime* dgjs_runtime(dgjs_t* h) { return reinterpret_cast<Host*>(h)->rt; }
JSContext* dgjs_context(dgjs_t* h) { return reinterpret_cast<Host*>(h)->ctx; }

int dgjs_register_modules(dgjs_t* h, int (*init)(JSContext*, void*), void* user) {
  return init(reinterpret_cast<Host*>(h)->ctx, user);
}

void dgjs_add_module_path(dgjs_t* h, const char* dir) { reinterpret_cast<Host*>(h)->paths.emplace_back(dir); }

void dgjs_set_hooks(dgjs_t* h, const dgjs_hooks* hooks) {
  reinterpret_cast<Host*>(h)->hooks = hooks ? *hooks : dgjs_hooks{};
}

int dgjs_run_file(dgjs_t* hh, const char* path) {
  bool ok = false;
  const std::string src = read_all(path, &ok);
  if (!ok) return 2;
  return start_module(*reinterpret_cast<Host*>(hh), src.c_str(), src.size(), path);
}

int dgjs_run_source(dgjs_t* h, const char* src, size_t len, const char* name) {
  return start_module(*reinterpret_cast<Host*>(h), src, len, name);
}

int dgjs_pump(dgjs_t* hh, int timeout_ms) {
  Host& h = *reinterpret_cast<Host*>(hh);
  drain_jobs(h);
  if (h.quit) return 0;
  run_due_timers(h);
  if (h.quit) return 0;
  double dl = next_deadline(h);
  if (h.hooks.next_deadline) {
    const double md = h.hooks.next_deadline(h.hooks.user);
    if (md >= 0 && (dl < 0 || md < dl)) dl = md;
  }
  if (h.app != nullptr) {
    int32_t wait = -1;
    if (dl >= 0) wait = static_cast<int32_t>(std::max(0.0, std::min(dl - now_ms(), 3.0e6)));
    if (timeout_ms >= 0 && (wait < 0 || timeout_ms < wait)) wait = timeout_ms;
    const int32_t n = dg_wait_events(h.app, wait);
    if (n < 0) {
      std::fprintf(stderr, "dg_wait_events failed: %d (%s)\n", n, dg_last_error());
      fatal(h);
      return 0;
    }
    dispatch_events(h);
    if (!h.quit && h.hooks.pump && !h.hooks.pump(h.ctx, h.hooks.user)) report_pending_exception(h);
    drain_jobs(h);
  } else if (dl >= 0) {
    double d = dl - now_ms();
    if (timeout_ms >= 0 && timeout_ms < d) d = timeout_ms;
    if (d > 0) std::this_thread::sleep_for(std::chrono::duration<double, std::milli>(d));
  } else {
    return 0;  // nothing left that could ever wake us
  }
  return h.quit ? 0 : 1;
}

int dgjs_run(dgjs_t* hh) {
  Host& h = *reinterpret_cast<Host*>(hh);
  while (dgjs_pump(hh, -1)) {
  }
  finish(h);
  std::fflush(stdout);
  std::fflush(stderr);
  return h.exit_code;
}

void dgjs_quit(dgjs_t* hh, int exit_code) {
  Host& h = *reinterpret_cast<Host*>(hh);
  if (!h.quit) h.exit_code = exit_code;
  h.quit = true;
}

dg_app_t* dgjs_app(dgjs_t* h) { return reinterpret_cast<Host*>(h)->app; }

void dgjs_free(dgjs_t* hh) {
  if (!hh) return;
  Host& h = *reinterpret_cast<Host*>(hh);
  finish(h);
  for (Timer& t : h.timers) free_timer(h, t);
  h.timers.clear();
  for (auto& pr : h.rejected) {
    JS_FreeValue(h.ctx, pr.first);
    JS_FreeValue(h.ctx, pr.second);
  }
  h.rejected.clear();
  JS_FreeValue(h.ctx, h.handler);
  JS_FreeValue(h.ctx, h.main_promise);
  JS_FreeContext(h.ctx);
  JS_FreeRuntime(h.rt);
  g_host = nullptr;
  delete &h;
  std::fflush(stdout);
  std::fflush(stderr);
}

}  // extern "C"
