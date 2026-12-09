# 应用与窗口

[English](app.md)

## 生命周期

```c
dg_app_t* app = dg_app_create(NULL);
dg_app_add_font(app, "", "system-ui");           // 可省略：系统默认 UI 字体会自动注册（ABI 0.45）
dg_window_opts o = { .size = sizeof o, .title = "demo", .width = 800, .height = 600, .resizable = 1 };
dg_window_t* win = dg_window_create(app, &o);
dg_node_t* root = dg_node_create(app, DG_NODE_TYPE_BOX);   // 根节点：唯一的 pending 节点用法
dg_window_set_root(win, root);
/* 之后一律 dg_create(root, kind, …) / ui.<kind>(root, …) */
for (;;) { dg_wait_events(app, -1); /* dg_poll_events(...) */ }
dg_app_destroy(app);
```

JS：`ui.createApp()`、`ui.createWindow(app, opts)`、`ui.on(window, "window_closed", () => ui.quit(0))`、`ui.run(app)`。`ui.mount` / `ui.patch` 提供声明式的挂载与按 key 对比更新。

窗口根节点用 `dg_node_create` 建好再 `dg_window_set_root`；其余节点都用 `dg_create` 建在 live 父节点下。`dg_node_insert_before(parent, child, ref)` 插入或在同一窗口内移动（保留身份和状态，跨窗口返回 `DG_ERR_ALREADY_ATTACHED`）；`dg_node_remove` 删除整棵子树，其所有后代句柄一并失效。句柄是只分配一次的包装，失效后得到 `DG_ERR_INVALID_HANDLE`，不会 use-after-free。

## 窗口操作

`dg_window_set_title/size/position/min_size/max_size/resizable/fullscreen/icon`、`minimize/maximize/restore`、`get_state`、`get_scale`。结果以 `DG_EVENT_WINDOW_*` 确认（真实显示服务器上最小化/最大化/全屏是异步的；Wayland 可能忽略位置）。dummy 驱动不支持最小化/最大化/图标，返回 `DG_ERR_UNSUPPORTED`。

### 关闭确认

默认关闭立即发生并产生 `WINDOW_CLOSED`。`dg_window_set_close_confirmation(win, 1)` 后用户关闭只产生 `DG_EVENT_CLOSE_REQUESTED`，窗口仍开着：接受就 `dg_window_close(win)`，不做什么即拒绝（常见做法是弹出对话框）。`dg_window_close` 与 `dg_app_destroy` 不经过确认。

## 原生对话框与剪贴板

`dg_window_show_open_file_dialog` / `_folder_` / `_save_file_dialog`（SDL3；Linux 需要 xdg-desktop-portal 或 zenity），结果为 `DG_EVENT_FILE_DIALOG`，路径用 `dg_event_get_text` 读。过滤器写 `"Name|*.mp3;*.flac"`。文本剪贴板 `dg_app_set/get_clipboard_text`。

## 多窗口

一个 app 可开多个窗口，各有独立焦点和弹层。窗口事件带 `window`；定时器/用户事件没有。

## 响应式（`drawgui/reactive`）

```js
import { signal, computed, effect, batch, bind } from "drawgui/reactive";
const n = signal(0);
const label = computed(() => `clicks: ${n()}`);
ui.button(parent, { text: label, onClick: () => n.update((v) => v + 1) });
```

细粒度响应式，无虚拟 DOM：`ui.<kind>(parent, props)`、`node.set({...})` 或 `bind(node, props)` 中值为函数的属性（`onXxx` 事件处理除外）会成为 effect，依赖的 signal 变化时调用 `node.set(name, value())`。更新同步传播、无 glitch（菱形依赖只执行一次），`batch(fn)` 内合并更新，循环依赖会抛错。`effect(fn)` 返回 dispose 函数（`fn` 可返回清理函数）；`untrack`、`onCleanup`、`createRoot(fn(dispose))` 管理所有者作用域。节点绑定的 effect 在 `node.remove()` 时（连同其父节点移除时）自动释放。

`signal(v, {equals})` / `computed(fn, {equals})` 可传相等判断（默认 `Object.is`；`equals: false` = 总是通知），computed 值未变时不会重跑下游。原地修改数组/对象用 `sig.mutate((v) => v.push(x))`：执行回调后无论引用是否变化都会通知，并穿过返回同一引用的 computed 继续传播（普通 `set` 仍按相等判断）。`ui.<kind>` 接受的所有属性（`provider`、`model`、`items`、`columns`…）同样是带类型的 JSX 属性，应用顺序一致。`onMount(fn)` 在所在 render（或 `Show`/`For` 分支）挂载完成后执行，晚于所有 `ref` 回调（可返回清理函数）。`node.get("text")` 可读取任何支持 `text` 的控件的文本。

## JSX（`drawgui/jsx`）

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

类 SolidJS 写法，无虚拟 DOM：`.tsx`/`.jsx` 入口由 esbuild 以 `--jsx=automatic --jsx-import-source=drawgui` 打包（tsconfig 模板已设 `"jsx": "react-jsx"`、`"jsxImportSource": "drawgui"`）。`jsx()` 只生成描述符；`render(() => <App/>, parent)` 一次性创建节点并挂接 effect。标签即组件 kind 名（`<box>`、`<text_field>` / `<textField>`、`<table>` 等）。函数值属性为响应式，`onXxx` 为事件处理，`ref={(node) => ...}` 取得节点。字符串子节点对 text/button/checkbox/radio/switch/tooltip 设置 `text`，其他情况生成 `<text>` 节点；`{() => ...}` 子节点是动态区域（整体替换）。函数组件 `(props) => <.../>` 只执行一次。`<Show when fallback>` 与 `<For each key>`（按 key 复用，key 须唯一）原位插入/删除节点；大集合请用 `list`/`table` 配 `items={() => ...}` 或 provider。`render` 返回 dispose 函数。

## 示例

`examples/01_hello_c`（C，最小）、`02_hello_js`、`08_platform`（多窗口、自定义标题栏、HiDPI、剪贴板、拖放）。每个都有无显示自检（C：`--verify`；JS：`DG_VERIFY=1`）。
