# drawgui QuickJS host (`drawgui_qjs`)

Runs a JS module against the drawgui C ABI. Built with `-DDRAWGUI_BUILD_QJS=ON`
(default; quickjs-ng 0.18.0 is fetched with a SHA256 check by
`cmake/FetchQuickJS.cmake`; if the download fails the host is skipped with a
warning). Needs SDL3 like the C ABI itself.

    drawgui_qjs [--verify] script.js [args...]
    drawgui_qjs examples/40_js_minimal/main.js

## Design

* **The C ABI stays poll-based.** No C callbacks. The host loop pumps
  `dg_wait_events(timeout = next JS timer deadline)` and `dg_poll_events()` on
  the main thread and hands each batch to one JS function; `drawgui.js` routes
  events to handlers registered with `on(node, kind, fn)`.
* **JS runs only on the main thread.** Worker threads (libmpv, curl) wake the
  loop with `dg_wake()` / `dg_post_user_event()`; the JS side sees a
  `DG_EVENT_USER`.
* After every callback (timer, event handler, module evaluation) the host
  drains the Promise job queue. A rejection nobody handles by the time the
  queue is empty, an uncaught exception, or a failed `dg_wait_events()` ends
  the process with exit code 1. `host.quit(code)` exits with `code`; a script
  that cannot be read exits 2.

## Modules and globals

| name | what |
|---|---|
| `import * as dg from "dg"` | every ABI function by its C name (`dg_node_create`, ...), plus `constants` (all `DG_*`), `prop`, `prop_info`, `token`. Generated: `tools/gen_qjs.py`; types in `dg.d.ts`. |
| `import * as ui from "drawgui"` | `js/drawgui.js` (embedded): `createApp/createWindow`, `setProp`, `mount/patch` (keyed reconciler over `dg_node_insert_before`), `on/once/dispatch/run`, `sleep`, `check`. |
| `import * as host from "host"` | `set_app`, `set_event_handler`, `quit`, `env`, `now`, `read_file`, `write_file`, `argv`, `test_post_from_thread`. |
| globals | `setTimeout/setInterval/clear*`, `queueMicrotask`, `console`, `print`. |

## Marshalling (summary; full rules in `tools/gen_qjs.py`)

Handles are opaque numbers (`null` = NULL; a number the library never issued is
a `TypeError`). Strings are UTF-8. `const char* const*` and numeric arrays are
JS arrays; the `count` parameter is derived from them. `const void*` is an
`ArrayBuffer` or typed array. Struct inputs are plain objects. Output
parameters come back as `{status, ...}` / `{value, ...}` objects, text buffers
as `text`. Wrong argument types throw `TypeError`; library errors are the
usual negative status numbers (use `ui.check`).

## Tests (ctest)

`qjs.no_drift` (generator `--check`), `qjs.unit` (`tests/unit.js`),
`qjs.exit_codes`, `qjs.example_40_js_minimal` (`DG_VERIFY=1` scripted run).

## Embedding: `drawgui_js` (`drawgui::js`)

The runtime behind `drawgui_qjs` is also a shared library, `drawgui_js`
(`libdrawgui_js.so` / `drawgui_js.dll`), released alongside libdrawgui. It
contains the single quickjs-ng instance and exports the QuickJS C API, so an
app registers its own native modules on the same engine:

    find_package(drawgui CONFIG REQUIRED COMPONENTS js)
    target_link_libraries(app PRIVATE drawgui::js)   # <quickjs.h> + <drawgui/js/drawgui_js.h>

    dgjs_t* js = dgjs_new(argc, argv);               // dg, host, drawgui modules; timers; console
    dgjs_register_modules(js, my_init, NULL);        // JS_NewCModule(ctx, "mymod", ...)
    dgjs_run_file(js, "main.js");
    int code = dgjs_run(js);                         // loop until quit; dgjs_pump() for one step
    dgjs_free(js);

`dgjs_set_hooks()` lets the app add a wake-up deadline, a per-wake-up pump and a
shutdown callback. One runtime per process. See `include/drawgui/js/drawgui_js.h`.
