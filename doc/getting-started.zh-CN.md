# 快速上手

[English](getting-started.md)

drawgui 是 C++20 自绘 GUI：Skia CPU 光栅，SDL3 窗口，导出纯 C ABI，另带 QuickJS 宿主 `drawgui_qjs`。

## 1. 构建

前置条件：CMake ≥ 3.24、Ninja、支持 C++20 的 clang 或 gcc、`libfreetype-dev`、`libfontconfig1-dev`（后者只在配置/链接时需要，运行时不依赖）。

```sh
sudo apt-get install -y libfreetype-dev libfontconfig1-dev
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Debug
cmake --build build
ctest --test-dir build --output-on-failure
```

首次配置会下载 `BBDXF/libskia2` 预编译包和 doctest（都有 SHA256 校验），之后可离线构建；`-DDRAWGUI_BUILD_TESTS=OFF` 跳过 doctest。

```sh
./build/examples/drawgui_hello_c                                  # 纯 C
./build/examples/drawgui_qjs examples/03_gallery/main.js          # JS
./build/examples/drawgui_qjs --verify examples/02_hello_js/main.js  # 无显示自检（等价 DG_VERIFY=1）
```

**Windows：** `drawgui_qjs.exe` 是控制台程序（适合脚本/CI，stdout 可用）。双击或 GUI 方式启动请用 `drawgui_qjsw.exe`——同一宿主的 GUI 子系统版本（没有黑色控制台窗口；从终端启动时会附加到父控制台，错误仍可见）。用 `drawgui_pack bundle` 打包的应用应以 w 版本作为 `--runtime`。C/C++ 应用可用 `drawgui_gui_app(<target> [ICON app.ico])`（来自 `find_package(drawgui)`）把自己的 exe 标记为 GUI。两个宿主都带 drawgui 图标；`python tools/check_pe.py <exe>` 可打印子系统与是否含图标。

示例（`examples/`）列表见 [README](../README.zh-CN.md#示例)。字体用系统默认，`DG_FONT_DIR` / `DG_FONT_FAMILY` 可覆盖。

## 2. 最小 JS 程序

```js
import * as ui from "drawgui";
import { dg } from "drawgui";

const app = ui.createApp();
const win = ui.createWindow(app, { title: "hello", width: 360, height: 200 });
const root = dg.dg_node_create(app, dg.constants.DG_NODE_TYPE_BOX);   // 窗口根
dg.dg_window_set_root(win, root);
for (const [k, v] of Object.entries({ direction: "column", gap: 12, padding_l: 24, padding_t: 24, width: 360, height: 200 })) ui.setProp(root, k, v);

const label = ui.text(root, { text: "Clicked 0 times" });
const button = ui.button(root, { text: "Click me", width: 140, height: 40 });
let n = 0;
button.on("activate", () => label.set("text", `Clicked ${++n} times`));

ui.on(win, "window_closed", () => ui.quit(0));
ui.run(app);
```

要点：`ui.<kind>(parent, props)` 创建组件并返回 `Node`；`node.on(event, fn)` 订阅该 kind 声明的事件；`node.set` / `node.get` 读写属性；`node.call(method, …)` 调方法。窗口根节点的写法以 `examples/02_hello_js` 为准。

## 3. 最小 C 程序

```c
#include "drawgui/abi/drawgui.h"
#include <string.h>

int main(void) {
  dg_app_t* app = dg_app_create(NULL);
  dg_window_opts o; memset(&o, 0, sizeof o);   /* 先清零，再设 size：所有结构体首字段是 size */
  o.size = sizeof o; o.title = "hello"; o.width = 360; o.height = 200; o.resizable = 1;
  dg_window_t* win = dg_window_create(app, &o);

  dg_node_t* root = dg_node_create(app, DG_NODE_TYPE_BOX);   /* 只有窗口根用 dg_node_create */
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
      else if (ev[i].kind == DG_EVENT_ACTIVATE && ev[i].node == button) { /* 被点击 */ }
    }
  }
  dg_app_destroy(app);
  return 0;
}
```

给节点写数值属性要填 `dg_value`（`size`、`type`、`number`/`bits`）：

```c
dg_value v = { .size = sizeof v, .type = DG_VALUE_LENGTH, .number = 140 };
dg_node_set_prop(button, (uint16_t)dg_prop_by_name("width"), &v);
```

失败时函数返回负的 `DG_ERR_*`（指针返回 NULL），`dg_last_error()` 给出原因。完整示例：`examples/01_hello_c`。

### TypeScript（可选）

QuickJS 只运行 JS；TypeScript 由用户自行安装的 [esbuild](https://esbuild.github.io) 打包（`npm i -g esbuild`，或用 `DRAWGUI_ESBUILD` 指向其可执行文件）。类型声明请从随库安装的 `share/drawgui/types` 取 tsconfig，并在项目的 `tsconfig.json` 中 extends。

```sh
drawgui_qjs main.ts                       # 打包到临时目录并运行（manifest 的 main 为 .ts 的包目录同样可用）
drawgui_qjs --watch app_dir               # 文件变化时自动重新打包并重启应用（POSIX）
drawgui_pack build app_dir -o app.dgpack  # main 为 .ts 时先打包；可照常加 --bytecode
```

也支持 JSX（`.tsx` 入口，类 SolidJS 信号、无虚拟 DOM，见 `doc/guide/app.zh-CN.md` 的 “JSX”）。

示例见 `examples/09_todo_ts`（TSX，tsconfig.json 指向类型声明）与 `examples/09_todo_js`（纯 JS + `// @ts-check`）。


纯 `.js` 应用不需要 esbuild。

## 4. 下一步

- 概念：[concepts.md](concepts.zh-CN.md)
- 控件与数据：[guide/widgets.md](guide/widgets.zh-CN.md)；弹层：[guide/popups.md](guide/popups.zh-CN.md)；布局：[guide/layout.md](guide/layout.zh-CN.md)；文本：[guide/text.md](guide/text.zh-CN.md)；输入：[guide/input.md](guide/input.zh-CN.md)；主题：[guide/theming.md](guide/theming.zh-CN.md)；动画：[guide/animation.md](guide/animation.zh-CN.md)；应用与窗口：[guide/app.md](guide/app.zh-CN.md)
- 资源包与打包：[resource-packs.md](resource-packs.zh-CN.md)
- 参考：[reference/c-abi.md](reference/c-abi.zh-CN.md)、[reference/properties.md](reference/properties.zh-CN.md)
- 设计与约定：[design.md](design.zh-CN.md)、[contracts.md](contracts.zh-CN.md)、[contributing.md](contributing.zh-CN.md)；已知缺口：[limitations.md](limitations.zh-CN.md)
