# drawgui

[English](README.md)

drawgui 是一个用 C++20 写的轻量自绘 GUI 框架。所有界面都由它自己用 Skia 在 CPU 上绘制，窗口通过 SDL3 创建；同时导出一套纯 C 接口，任何能调用 C 函数的语言都可以使用。QuickJS 宿主 `drawgui_qjs` 用同一套 API 运行 JavaScript 程序。

## 统一的 API

所有组件（包括弹层）用同一种方式驱动：

| | C | JS |
| --- | --- | --- |
| 创建 | `dg_create(parent, kind, name, init, n)` | `ui.<kind>(parent, props)`、`ui.create` |
| 属性 | `dg_node_set_prop` / `dg_node_get_prop` | `node.set(name, v)` / `node.get(name)` |
| 事件 | `dg_on(node, event)`，再 `dg_poll_events` | `node.on("select", fn)` |
| 方法 | `dg_call(node, method, args, n, &ret)` | `node.call("select", key)` |
| 数据 | `dg_set_items`、`dg_set_provider`、`dg_model_*` | `ui.model({columns})` |
| 自定义组件 | `dg_register_component`、`dg_component_emit` | `ui.register`、`ui.emit` |
| 主题 | `dg_app_set_tokens`、`dg_theme_*` | `ui.setTokens` |

```js
import * as ui from "drawgui";
const app = ui.createApp();
const win = ui.createWindow(app, { title: "hello", width: 360, height: 200 });
// ……建好根 box 后：
const label = ui.text(root, { text: "Clicked 0 times" });
const button = ui.button(root, { text: "Click me" });
let n = 0;
button.on("activate", () => label.set("text", `Clicked ${++n} times`));
ui.on(win, "window_closed", () => ui.quit(0));
ui.run(app);
```

## 特点

- **任何语言都能嵌入。** C 接口由一份定义文件（`abi/drawgui.def.toml`）生成并加锁，不小心破坏兼容性时构建会失败。事件一律轮询，没有回调。
- **只做变化的工作，空闲不占 CPU。** 每帧最多布局一次且只算脏节点；滚动、输入、焦点、颜色主题切换都不重排；没有动画时事件循环阻塞等待。
- **大数据量，固定开销。** list、tree、table、grid 在带 key 的模型上虚拟化（每个视图有自己的排序、过滤、选中），10 万行和 20 行开销相近。
- **能力内置。** 键盘操作、焦点限制、快捷键、提示、禁用状态、主题、关闭确认都是组件自带的。
- **Skia CPU 绘制**，不需要 GPU：抗锯齿、渐变、阴影、矢量 SVG、高质量文字。
- **Flexbox 布局和类 CSS 样式**，另有带部件和 `:hover`/`:checked` 等状态的小型样式表。
- **文字**：中日韩、emoji、双向文字和复杂文字通过自动字体回退开箱即用；输入法、选区、撤销/重做、按词和多击选择。
- **主题**：设计 token，浅/深两个 variant；预设 Fluent 2（默认）、Material 3、Ant、shadcn；外部主题包可热重载。
- **资源包**：主题、图标、字体、图片、JS 打成 zip，运行时挂载或打进可执行文件。
- **动画**：显式动画和隐式过渡，缓动曲线，结束事件，减少动态效果开关。
- **窗口**：多窗口；标题、尺寸、位置、全屏、图标；无边框窗口与内置标题栏；原生文件对话框、拖放。

## 组件

`box`、`text`、`image`、`icon`、`button`（`checked` 即切换按钮）、`checkbox`、`switch`、`radio`、`radio_group`、`slider`、`progress`、`text_field`、`text_area`、`scroll`、`splitter`、`list`、`tree`、`table`、`grid`、`tabs`、`dropdown`、`menu`、`menubar`、`popup`、`tooltip`、`dialog`、`titlebar`，以及通过 `register` 自定义的组件。

## 示例

都在 `examples/`，每个都有自检模式（C：`--verify`；JS：`DG_VERIFY=1`）。

| 示例 | 内容 |
| --- | --- |
| `01_hello_c`、`02_hello_js` | 最小程序：窗口、按钮、事件 |
| `03_gallery` | 全部组件，浅/深色，四套主题预设 |
| `04_data` | 同一个 10 万行模型上的 table、list、tree、grid |
| `05_text` | 文本框/文本域、输入法、中日韩与字体回退 |
| `06_popups` | 下拉框、菜单、菜单栏、对话框、tooltip、页签 |
| `07_custom` | 应用样式表与自定义组件 |
| `08_platform` | 多窗口、自定义标题栏、HiDPI、剪贴板、拖放 |
| `09_todo_ts`, `09_todo_js` | 同一个待办应用的 TypeScript 版与 `// @ts-check` 的 JS 版 |

## JS 或 TS

可以用纯 JavaScript，也可以用 TypeScript（每个组件、属性、事件载荷都有类型）。TS 由用户自行安装的 esbuild 打包，纯 `.js` 无需额外工具。详见[入门](doc/getting-started.zh-CN.md)与 `examples/09_todo_ts` / `examples/09_todo_js`。

## 状态

- 经过完整验证的平台是 Linux + SDL3；Windows 有手动验证清单。
- v0.4.0 是首个正式版本；C 接口为 0.x、尚未冻结，仍可能变化（破坏性变化会写在发布说明里）。
- 已知缺口：macOS 与移动端、无障碍、单元格编辑、自定义绘制节点、经 C 接口设置阴影。见 `doc/limitations.zh-CN.md`。

## 构建

```sh
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Debug
cmake --build build
ctest --test-dir build --output-on-failure
./build/examples/drawgui_qjs examples/03_gallery/main.js
```

首次配置会下载预编译的 Skia 和 doctest。前置条件和第一个程序见 [doc/getting-started.zh-CN.md](doc/getting-started.zh-CN.md)，资源包见 [doc/resource-packs.zh-CN.md](doc/resource-packs.zh-CN.md)，样式表语法见 [doc/reference/stylesheet.zh-CN.md](doc/reference/stylesheet.zh-CN.md)，各组件的可用选择器见 [doc/reference/components-styling.zh-CN.md](doc/reference/components-styling.zh-CN.md)，其余指南和参考见 `doc/`。
