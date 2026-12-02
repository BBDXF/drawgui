/* drawgui_js.h - embeddable QuickJS runtime for drawgui (libdrawgui_js).
 *
 * drawgui_js is a separate shared library (drawgui_js.dll / libdrawgui_js.so)
 * released with libdrawgui. It contains ONE quickjs-ng instance and exports
 * the whole QuickJS C API (<quickjs.h>, installed next to this header), so an
 * application registers its own native modules on the same engine.
 *
 * Provided to JS: native modules "dg" (every drawgui ABI function) and "host"
 * (set_app, set_event_handler, quit, env, now, read_file, argv), the importable
 * "drawgui" helper module, and the globals setTimeout/clearTimeout/setInterval/
 * clearInterval/queueMicrotask/console/print.
 *
 * Threading: everything here runs on the thread that created the runtime. One
 * runtime per process (timers/host module use process-wide state).
 *
 * Typical use:
 *   dgjs_t* js = dgjs_new(argc, argv);
 *   dgjs_register_modules(js, my_init, NULL);   // JS_NewCModule(...) etc.
 *   dgjs_run_file(js, "app/main.js");
 *   int code = dgjs_run(js);                    // event loop until quit/idle
 *   dgjs_free(js);
 */
#ifndef DRAWGUI_JS_H
#define DRAWGUI_JS_H

#include <quickjs.h>

#if defined(_WIN32)
#if defined(DRAWGUI_JS_BUILD)
#define DGJS_API __declspec(dllexport)
#elif defined(DRAWGUI_JS_SHARED)
#define DGJS_API __declspec(dllimport)
#else
#define DGJS_API
#endif
#else
#define DGJS_API __attribute__((visibility("default")))
#endif

#ifdef __cplusplus
extern "C" {
#endif

typedef struct dgjs dgjs_t;
struct dg_app_s; /* dg_app_t, drawgui/abi/drawgui.h */

/* Optional per-iteration extension points for apps with their own event
 * sources (worker threads must wake the loop with dg_wake()/dg_post_user_event()). */
typedef struct dgjs_hooks {
  /* Absolute dgjs_now_ms() time the loop must wake at, or < 0 for none. May be NULL. */
  double (*next_deadline)(void* user);
  /* Called on the main thread after each wake-up; runs JS callbacks. Return 0 when a
   * callback left an exception pending (it is reported and the exit code becomes 1). May be NULL. */
  int (*pump)(JSContext* ctx, void* user);
  /* Called once at the end of dgjs_run()/dgjs_free(), before apps are destroyed. May be NULL. */
  void (*shutdown)(JSContext* ctx, void* user);
  void* user;
} dgjs_hooks;

DGJS_API const char* dgjs_version(void);

/* Create runtime + context, install globals, loader and the dg/host/drawgui
 * modules. argv is copied and exposed as host.argv (argv[0] is the script by
 * convention). Returns NULL on failure. */
DGJS_API dgjs_t* dgjs_new(int argc, const char* const* argv);
DGJS_API JSRuntime* dgjs_runtime(dgjs_t* h);
DGJS_API JSContext* dgjs_context(dgjs_t* h);

/* Call `init(ctx, user)` now so the app can JS_NewCModule(...) its native
 * modules. Returns init's result (0 = ok). */
DGJS_API int dgjs_register_modules(dgjs_t* h, int (*init)(JSContext* ctx, void* user), void* user);
/* Bare import specifiers that are not built in resolve to <dir>/<name>. The
 * lookup also tries the name as given (path relative to the cwd). */
DGJS_API void dgjs_add_module_path(dgjs_t* h, const char* dir);
DGJS_API void dgjs_set_hooks(dgjs_t* h, const dgjs_hooks* hooks);

/* Evaluate a script as an ES module. Returns 0, or 2 if the file cannot be
 * read; a throw at load time is printed to stderr and turns into exit code 1 in dgjs_run(). */
DGJS_API int dgjs_run_file(dgjs_t* h, const char* path);
DGJS_API int dgjs_run_source(dgjs_t* h, const char* src, size_t len, const char* name);

/* One loop iteration: due timers, then waits up to timeout_ms (<0: until the
 * next timer/event) for drawgui events and dispatches them, runs hooks and
 * promise jobs. Returns 1 to keep going, 0 once quit was requested or nothing
 * can ever wake the loop again. */
DGJS_API int dgjs_pump(dgjs_t* h, int timeout_ms);
/* Run dgjs_pump() until it returns 0, then finish (join threads, shutdown hook,
 * destroy apps still alive). Returns the process exit code. */
DGJS_API int dgjs_run(dgjs_t* h);
/* Ask the loop to stop (same as host.quit(code) in JS). */
DGJS_API void dgjs_quit(dgjs_t* h, int exit_code);
/* The dg_app_t* the script registered with host.set_app(), or NULL. */
DGJS_API struct dg_app_s* dgjs_app(dgjs_t* h);
/* Monotonic milliseconds used for timers and hooks. */
DGJS_API double dgjs_now_ms(void);
/* Destroy context and runtime (finishes dgjs_run's teardown if not done). */
DGJS_API void dgjs_free(dgjs_t* h);

/* ---- Bundled resource packs ----------------------------------------------------
 * `drawgui_pack bundle` appends a pack (zip) to an exe followed by a 16-byte trailer
 * (u64 little-endian pack size + "DGPACK01"). Module imports resolve from mounted
 * packs first (name, name.js, name.mjs), then the file system; a module whose
 * bytes start with "DGBC" is precompiled QuickJS bytecode (`drawgui_pack build --bytecode`;
 * it only runs on the exact quickjs-ng version that produced it). */

/* Mounts the pack appended to `exe_path` (NULL = the running executable).
 * Returns the mount id (> 0), 0 when no pack is appended, < 0 on error. */
DGJS_API int dgjs_mount_embedded_pack(const char* exe_path);
/* Runs the module named by "main" in the mounted packs' manifest.json (the most
 * recently mounted pack that has a manifest wins). Returns 0, or 2 when the manifest
 * or entry is missing; load-time throws are reported like dgjs_run_file(). */
DGJS_API int dgjs_run_pack_main(dgjs_t* h);

/* ---- Isolated contexts for app-managed plugins -----------------------------------
 * A sandbox is a separate JSRuntime + JSContext with NO dg/host/drawgui modules, no
 * timers and no console: only the ECMAScript built-ins and the native modules the app
 * registers with dgjs_sandbox_register_modules() (JS_NewCModule on the sandbox's
 * context). Scripts are evaluated as ES modules and may import only those modules.
 * Errors (throws, rejections, out-of-memory, the time limit) are contained and
 * reported as text. Independent of dgjs_new(): any number may exist. The app finds
 * and loads its plugin files itself. */
typedef struct dgjs_sandbox dgjs_sandbox_t;
/* memory_limit_bytes 0 = unlimited; timeout_ms > 0 interrupts one eval running longer. */
DGJS_API dgjs_sandbox_t* dgjs_sandbox_new(size_t memory_limit_bytes, double timeout_ms);
DGJS_API JSContext* dgjs_sandbox_context(dgjs_sandbox_t* s);
DGJS_API int dgjs_sandbox_register_modules(dgjs_sandbox_t* s, int (*init)(JSContext* ctx, void* user), void* user);
/* Evaluates `src` as a module and runs its pending promise jobs. Returns 0, or 1
 * with the message (and stack) copied, NUL-terminated, into err (may be NULL). */
DGJS_API int dgjs_sandbox_eval(dgjs_sandbox_t* s, const char* src, size_t len, const char* name, char* err, size_t err_cap);
DGJS_API void dgjs_sandbox_free(dgjs_sandbox_t* s);

#ifdef __cplusplus
}
#endif
#endif
