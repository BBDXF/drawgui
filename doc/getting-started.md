# Getting Started

[中文](getting-started.zh-CN.md)

drawgui is a self-drawn C++20 GUI: Skia CPU rasterization, SDL3 windows, an exported pure C ABI, plus a QuickJS host `drawgui_qjs`.

## 1. Build

Prerequisites: CMake ≥ 3.24, Ninja, a C++20-capable clang or gcc, `libfreetype-dev`, `libfontconfig1-dev` (the latter is only needed at configure/link time, not at runtime).

```sh
sudo apt-get install -y libfreetype-dev libfontconfig1-dev
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Debug
cmake --build build
ctest --test-dir build --output-on-failure
```

The first configure downloads the prebuilt `BBDXF/libskia2` package and doctest (both SHA256-verified); afterwards you can build offline; `-DDRAWGUI_BUILD_TESTS=OFF` skips doctest.

```sh
./build/examples/drawgui_hello_c                                  # pure C
./build/examples/drawgui_qjs examples/03_gallery/main.js          # JS
./build/examples/drawgui_qjs --verify examples/02_hello_js/main.js  # headless self-check (equivalent to DG_VERIFY=1)
```

**Windows:** `drawgui_qjs.exe` is a console program (best for scripts/CI: stdout works). For double-click / GUI launches use `drawgui_qjsw.exe`, the same host built for the GUI subsystem (no black console window; from a terminal it attaches to the parent console so errors stay visible). Apps bundled with `drawgui_pack bundle` should use the w-variant as `--runtime`. C/C++ apps can mark their own exe with `drawgui_gui_app(<target> [ICON app.ico])` (from `find_package(drawgui)`). Both hosts carry the drawgui icon; `python tools/check_pe.py <exe>` prints subsystem and icon presence.

For the list of examples (`examples/`) see the [README](../README.md#examples). Fonts use the system default; `DG_FONT_DIR` / `DG_FONT_FAMILY` can override.

## 2. Minimal JS program

```js
import * as ui from "drawgui";
import { dg } from "drawgui";

const app = ui.createApp();
const win = ui.createWindow(app, { title: "hello", width: 360, height: 200 });
const root = dg.dg_node_create(app, dg.constants.DG_NODE_TYPE_BOX);   // window root
dg.dg_window_set_root(win, root);
for (const [k, v] of Object.entries({ direction: "column", gap: 12, padding_l: 24, padding_t: 24, width: 360, height: 200 })) ui.setProp(root, k, v);

const label = ui.text(root, { text: "Clicked 0 times" });
const button = ui.button(root, { text: "Click me", width: 140, height: 40 });
let n = 0;
button.on("activate", () => label.set("text", `Clicked ${++n} times`));

ui.on(win, "window_closed", () => ui.quit(0));
ui.run(app);
```

Key points: `ui.<kind>(parent, props)` creates a component and returns a `Node`; `node.on(event, fn)` subscribes to an event declared by that kind; `node.set` / `node.get` read and write properties; `node.call(method, …)` calls a method. For how to write the window root node, `examples/02_hello_js` is authoritative.

## 3. Minimal C program

```c
#include "drawgui/abi/drawgui.h"
#include <string.h>

int main(void) {
  dg_app_t* app = dg_app_create(NULL);
  dg_window_opts o; memset(&o, 0, sizeof o);   /* zero first, then set size: the first field of every struct is size */
  o.size = sizeof o; o.title = "hello"; o.width = 360; o.height = 200; o.resizable = 1;
  dg_window_t* win = dg_window_create(app, &o);

  dg_node_t* root = dg_node_create(app, DG_NODE_TYPE_BOX);   /* only the window root uses dg_node_create */
  dg_window_set_root(win, root);

  dg_node_t* button = dg_create(root, DG_COMPONENT_BUTTON, NULL, NULL, 0);
  dg_node_set_text(button, (uint16_t)dg_prop_by_name("text"), "Click me", 8);
  dg_on(button, DG_EVENT_ACTIVATE);

  for (int running = 1; running;) {
    dg_wait_events(app, -1);
    dg_event ev[16];
    int32_t n = dg_poll_events(app, ev, 16);
    for (int32_t i = 0; i < n; ++i) {
      if (ev[i].kind == DG_EVENT_WINDOW_CLOSED) running = 0;
      else if (ev[i].kind == DG_EVENT_ACTIVATE && ev[i].node == button) { /* clicked */ }
    }
  }
  dg_app_destroy(app);
  return 0;
}
```

To write a numeric property on a node, fill in a `dg_value` (`size`, `type`, `number`/`bits`):

```c
dg_value v = { .size = sizeof v, .type = DG_VALUE_LENGTH, .number = 140 };
dg_node_set_prop(button, (uint16_t)dg_prop_by_name("width"), &v);
```

On failure a function returns a negative `DG_ERR_*` (pointers return NULL), and `dg_last_error()` gives the reason. Full example: `examples/01_hello_c`.

### TypeScript (optional)

QuickJS runs JS only; TypeScript is bundled by a user-installed [esbuild](https://esbuild.github.io) (`npm i -g esbuild`, or point `DRAWGUI_ESBUILD` at the binary). For types, copy `tsconfig` from `share/drawgui/types` (installed with the library) and extend it in your project's `tsconfig.json`.

```sh
drawgui_qjs main.ts                       # bundle to a temp dir and run (a pack dir whose manifest main is .ts works too)
drawgui_qjs --watch app_dir               # rebuild and restart the app on every file change (POSIX)
drawgui_pack build app_dir -o app.dgpack  # bundles .ts main first; add --bytecode as usual
```

JSX works too (`.tsx` entries, SolidJS-style signals, no virtual DOM: see `doc/guide/app.md`, "JSX").

See `examples/09_todo_ts` (TSX, with a `tsconfig.json` pointing at the types) and `examples/09_todo_js` (plain JS checked with `// @ts-check`).


Plain `.js` apps never need esbuild.

## 4. Next steps

- Concepts: [concepts.md](concepts.md)
- Widgets and data: [guide/widgets.md](guide/widgets.md); popups: [guide/popups.md](guide/popups.md); layout: [guide/layout.md](guide/layout.md); text: [guide/text.md](guide/text.md); input: [guide/input.md](guide/input.md); theming: [guide/theming.md](guide/theming.md); animation: [guide/animation.md](guide/animation.md); app and windows: [guide/app.md](guide/app.md)
- Resource packs and packaging: [resource-packs.md](resource-packs.md)
- Reference: [reference/c-abi.md](reference/c-abi.md), [reference/properties.md](reference/properties.md)
- Design and conventions: [design.md](design.md), [contracts.md](contracts.md), [contributing.md](contributing.md); known gaps: [limitations.md](limitations.md)
