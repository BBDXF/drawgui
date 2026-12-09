# App and Windows

[中文](app.zh-CN.md)

## Lifecycle

```c
dg_app_t* app = dg_app_create(NULL);
dg_app_add_font(app, "", "system-ui");           // optional: the OS default UI font is registered anyway (ABI 0.45)
dg_window_opts o = { .size = sizeof o, .title = "demo", .width = 800, .height = 600, .resizable = 1 };
dg_window_t* win = dg_window_create(app, &o);
dg_node_t* root = dg_node_create(app, DG_NODE_TYPE_BOX);   // root node: the only use of a pending node
dg_window_set_root(win, root);
/* after that always dg_create(root, kind, …) / ui.<kind>(root, …) */
for (;;) { dg_wait_events(app, -1); /* dg_poll_events(...) */ }
dg_app_destroy(app);
```

JS: `ui.createApp()`, `ui.createWindow(app, opts)`, `ui.on(window, "window_closed", () => ui.quit(0))`, `ui.run(app)`. `ui.mount` / `ui.patch` provide declarative mounting and key-based diff updates.

The window root node is built with `dg_node_create` and then `dg_window_set_root`; all other nodes are built with `dg_create` under a live parent. `dg_node_insert_before(parent, child, ref)` inserts or moves within the same window (keeping identity and state; across windows it returns `DG_ERR_ALREADY_ATTACHED`); `dg_node_remove` deletes a whole subtree and invalidates the handles of all its descendants. A handle is a wrapper allocated only once; once stale it yields `DG_ERR_INVALID_HANDLE`, never a use-after-free.

## Window operations

`dg_window_set_title/size/position/min_size/max_size/resizable/fullscreen/icon`, `minimize/maximize/restore`, `get_state`, `get_scale`. Results are confirmed by `DG_EVENT_WINDOW_*` (on a real display server minimize/maximize/fullscreen are asynchronous; Wayland may ignore position). The dummy driver does not support minimize/maximize/icon and returns `DG_ERR_UNSUPPORTED`.

### Close confirmation

By default closing happens immediately and produces `WINDOW_CLOSED`. After `dg_window_set_close_confirmation(win, 1)`, a user close only produces `DG_EVENT_CLOSE_REQUESTED` and the window stays open: to accept, call `dg_window_close(win)`; doing nothing rejects it (the common pattern is to pop up a dialog). `dg_window_close` and `dg_app_destroy` do not go through confirmation.

## Native dialogs and clipboard

`dg_window_show_open_file_dialog` / `_folder_` / `_save_file_dialog` (SDL3; on Linux xdg-desktop-portal or zenity is required); the result is `DG_EVENT_FILE_DIALOG`, and the path is read with `dg_event_get_text`. Write filters as `"Name|*.mp3;*.flac"`. Text clipboard: `dg_app_set/get_clipboard_text`.

## Multiple windows

One app can open several windows, each with its own focus and popups. Window events carry `window`; timer/user events do not.

## Reactivity (`drawgui/reactive`)

```js
import { signal, computed, effect, batch, bind } from "drawgui/reactive";
const n = signal(0);
const label = computed(() => `clicks: ${n()}`);
ui.button(parent, { text: label, onClick: () => n.update((v) => v + 1) });
```

Fine-grained, no virtual DOM: a function-valued prop (except `onXxx` handlers) in `ui.<kind>(parent, props)`, `node.set({...})` or `bind(node, props)` becomes an effect that calls `node.set(name, value())` when its signals change. Updates propagate synchronously, are glitch-free (diamond dependencies run once) and coalesce inside `batch(fn)`; a cycle throws. `effect(fn)` returns a dispose function (`fn` may return a cleanup); `untrack`, `onCleanup` and `createRoot(fn(dispose))` manage owner scopes. A node's bound effects are disposed by `node.remove()` (and with its parent's).

`signal(v, {equals})` / `computed(fn, {equals})` take an equality (default `Object.is`; `equals: false` = always notify), so a computed whose value is unchanged does not rerun its dependents. For arrays/objects mutated in place use `sig.mutate((v) => v.push(x))`: it runs the callback, then notifies regardless of identity, and the change propagates through computeds even if they return the same reference (plain `set` keeps the equality check). Every prop `ui.<kind>` accepts (`provider`, `model`, `items`, `columns`...) is also a typed JSX prop, applied in the same order. `onMount(fn)` runs after the enclosing render (or a `Show`/`For` branch) has attached its nodes, after all `ref` callbacks (it may return a cleanup). `node.get("text")` reads back the `text` of any kind that accepts it.

## JSX (`drawgui/jsx`)

```tsx
import { signal } from "drawgui/reactive";
import { render, Show, For } from "drawgui/jsx";
const n = signal(0), todos = signal(["a", "b"]);
render(() => (
  <box direction="column" gap={8}>
    <button onClick={() => n.update((v) => v + 1)}>{() => `clicks: ${n()}`}</button>
    <Show when={() => n() > 2} fallback={<text>keep clicking</text>}><text>enough!</text></Show>
    <For each={todos}>{(t) => <checkbox text={t} />}</For>
  </box>
), rootNode);
```

SolidJS-style, no virtual DOM: `.tsx`/`.jsx` entries are bundled by esbuild with `--jsx=automatic --jsx-import-source=drawgui` (the `tsconfig.json` template sets `"jsx": "react-jsx"`, `"jsxImportSource": "drawgui"`). `jsx()` only builds descriptors; `render(() => <App/>, parent)` creates each node once and wires effects. Tags are component kind names (`<box>`, `<text_field>` / `<textField>`, `<table>`, ...). Function-valued props are reactive, `onXxx` are event handlers, `ref={(node) => ...}` receives the node. String children set `text` on text/button/checkbox/radio/switch/tooltip, otherwise they become `<text>` nodes; `{() => ...}` children are dynamic regions (replaced wholesale). Function components `(props) => <.../>` run once. `<Show when fallback>` and `<For each key>` (keyed reuse, unique keys) insert/remove nodes in place; for large collections use `list`/`table` with `items={() => ...}` or a provider instead. `render` returns a dispose function.

## Examples

`examples/01_hello_c` (C, minimal), `02_hello_js`, `08_platform` (multi-window, custom title bar, HiDPI, clipboard, drag and drop). Each has a headless self-check (C: `--verify`; JS: `DG_VERIFY=1`).
