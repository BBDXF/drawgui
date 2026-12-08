# drawgui

[中文](README.zh-CN.md)

drawgui is a lightweight, self-drawn GUI framework written in C++20. It draws
every pixel itself with Skia on the CPU, opens windows through SDL3, and
exports a pure C ABI, so any language that can call C functions can use it.
A QuickJS host (`drawgui_qjs`) runs JavaScript programs against the same API.

## One uniform API

Every component, popups included, is driven the same way:

| | C | JS |
| --- | --- | --- |
| create | `dg_create(parent, kind, name, init, n)` | `ui.<kind>(parent, props)`, `ui.create` |
| properties | `dg_node_set_prop` / `dg_node_get_prop` | `node.set(name, v)` / `node.get(name)` |
| events | `dg_on(node, event)`, then `dg_poll_events` | `node.on("select", fn)` |
| methods | `dg_call(node, method, args, n, &ret)` | `node.call("select", key)` |
| data | `dg_set_items`, `dg_set_provider`, `dg_model_*` | `ui.model({columns})` |
| custom kinds | `dg_register_component`, `dg_component_emit` | `ui.register`, `ui.emit` |
| theming | `dg_app_set_tokens`, `dg_theme_*` | `ui.setTokens` |

```js
import * as ui from "drawgui";
const app = ui.createApp();
const win = ui.createWindow(app, { title: "hello", width: 360, height: 200 });
// ... root box, then:
const label = ui.text(root, { text: "Clicked 0 times" });
const button = ui.button(root, { text: "Click me" });
let n = 0;
button.on("activate", () => label.set("text", `Clicked ${++n} times`));
ui.on(win, "window_closed", () => ui.quit(0));
ui.run(app);
```

## Features

- **Embeddable from any language.** The ABI is generated from one definition
  file (`abi/drawgui.def.toml`) and locked, so accidental breaking changes fail
  the build. Events are polled; there are no callbacks.
- **Does only the work that changed, sleeps when idle.** Layout runs at most
  once per frame for dirty nodes; scrolling, typing, focus and colour-theme
  switches cause no relayout. With nothing animating the event loop blocks.
- **Large data on a fixed budget.** List, tree, table and grid are virtualised
  over keyed models (own sort, filter and selection per view): 100,000 rows
  cost about the same as 20.
- **Built-in behaviour.** Keyboard navigation, focus traps, shortcuts,
  tooltips, disabled states, theming, close confirmation.
- **Skia rendering** on the CPU (no GPU, no libGL): anti-aliasing, gradients,
  shadows, vector SVG, high-quality text.
- **Flexbox layout and CSS-like styling**: row/column/wrap, `justify`/`align`,
  `grow`/`shrink`/`basis`, percent and `auto` sizes, absolute positioning,
  borders, radii, opacity, `overflow`, plus a small stylesheet with parts and
  `:hover`/`:checked`/… states.
- **Text**: CJK, emoji, BiDi and complex scripts via automatic font fallback,
  IME, selection, undo/redo, word and multi-click selection.
- **Themes**: design tokens with light/dark variants; presets Fluent 2 (default),
  Material 3, Ant, shadcn; external theme packs reload at runtime.
- **Resource packs**: zips of themes, icons, fonts, images and JS, mounted at
  runtime or bundled into an executable.
- **Animation**: explicit animations and implicit transitions with easing,
  finished events, and a reduced-motion switch.
- **Windows**: several per app; title, size, position, fullscreen, icon,
  borderless with a built-in title bar, native file dialogs, drag and drop.

## Components

`box`, `text`, `image`, `icon`, `button` (toggle with `checked`), `checkbox`,
`switch`, `radio`, `radio_group`, `slider`, `progress`, `text_field`,
`text_area`, `scroll`, `splitter`, `list`, `tree`, `table`, `grid`, `tabs`,
`dropdown`, `menu`, `menubar`, `popup`, `tooltip`, `dialog`, `titlebar`, and
your own through `register`.

## Examples

All in `examples/`; each has a self-check mode (C: `--verify`; JS: `DG_VERIFY=1`).

| Example | What it shows |
| --- | --- |
| `01_hello_c`, `02_hello_js` | Smallest program: window, button, event |
| `03_gallery` | Every component, light/dark, four theme presets |
| `04_data` | Table, list, tree and grid on one 100,000-row model |
| `05_text` | Text fields and areas, IME, CJK and font fallback |
| `06_popups` | Dropdown, menus, menu bar, dialog, tooltip, tabs |
| `07_custom` | App stylesheet and custom components |
| `08_platform` | Multiple windows, custom title bar, HiDPI, clipboard, drag and drop |
| `09_todo_ts`, `09_todo_js` | The same todo app in TypeScript and in type-checked JS (`// @ts-check`) |

## JS or TS

Write apps in plain JavaScript, or in TypeScript with full types for every component, prop and event payload. TS is bundled by a user-installed esbuild; plain `.js` needs nothing extra. See [Getting started](doc/getting-started.md) and `examples/09_todo_ts` / `examples/09_todo_js`.

## Status

- Linux with SDL3 is the verified platform; Windows has a manual checklist.
- v0.4.0 is the first stable-numbered release; the C ABI is 0.x and not frozen, so it may still change (breaking changes are called out in the release notes).
- Known gaps: macOS and mobile, accessibility, cell editing, custom-paint
  node, a shadow setter over the ABI. See `doc/limitations.md`.

## Build

```sh
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Debug
cmake --build build
ctest --test-dir build --output-on-failure
./build/examples/drawgui_qjs examples/03_gallery/main.js
```

The first configure downloads a prebuilt Skia and doctest. See
[doc/getting-started.md](doc/getting-started.md) for prerequisites and first
programs, [doc/resource-packs.md](doc/resource-packs.md) for packs, and `doc/`
for the guides and references (e.g. the [stylesheet reference](doc/reference/stylesheet.md) and the [component styling reference](doc/reference/components-styling.md)).
