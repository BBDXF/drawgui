# 资源包（ABI 0.8）

[English](resource-packs.md)

**资源包**是一个普通 zip（`.dgpack` 或 `.zip`）——开发时也可以是普通目录——布局如下：

```
manifest.json            {"name": "...", "version": "...", "drawgui": "0.3.0", "main": "main.js"}
themes/<name>/theme.json
icons/<set>/<style>/<name>.svg      例如 icons/fluent/regular/add.svg、icons/fluent/filled/add.svg
layouts/                 保留（暂无格式）
fonts/  images/  i18n/   留给应用自由使用（字体：用 dg_app_add_font_file("fonts/Brand.ttf", ...) 加载，或写进主题 theme.json 的 "fonts"）
*.js                     由 drawgui_qjs 运行资源包时的应用脚本（`main` = 入口模块）
```

## C API（`drawgui.h`）

| 函数 | 用途 |
|---|---|
| `dg_res_mount_file(path, priority)` / `_memory(bytes, len, priority)` / `_dir(dir, priority)` | 挂载资源包；返回挂载 id（> 0） |
| `dg_res_unmount(id)` | 移除一个挂载 |
| `dg_res_read(app, path, buf, cap, &len)` | 读取 `path`（两趟确定大小）；不存在则 `DG_ERR_NOT_FOUND` |
| `dg_app_load_icon(app, name, style, tint_argb)` | `icons/<set>/<style>/<name>.svg` → image id（缓存/着色/释放规则与 `dg_app_load_image()` 相同）；`name` 为 `"add"`（set 为 `fluent`）或 `"set/add"`；`style` 为 `"regular"`（默认）/ `"filled"`，找不到时回落到 regular |
| `dg_theme_load_pack(app, name, &err)` | `themes/<name>/theme.json` → `dg_theme_t*` |

* 挂载是**进程级**的（app 存在之前即可使用；`dg_res_read` 中 `app` 可以为 NULL）。
* 搜索顺序：`priority` 高的优先，同优先级时最近挂载的优先。**内置包**（主题 `fluent2` 浅/深 + 约 50 个精选 Fluent 图标，zip 约 30 KiB）编译进 libdrawgui，总是最后搜索——默认外观不需要挂载任何东西。
* drawgui 自己从不挂载任何东西；由应用决定挂载哪些包、用什么优先级（覆盖 = 以更高优先级挂载你的包）。
* **不可信 zip**：含绝对路径、`..`、反斜杠、盘符或空段的条目、加密条目、超过 50000 个条目、单个文件 > 64 MiB 或解压总量 > 512 MiB，都会使整个挂载失败（`DG_ERR_INVALID_ARGUMENT`，原因在 `dg_last_error()`）。读取路径也按同样方式检查。

## 文本配置文件：样式表与 token（ABI 0.35）

| 函数 | 作用 |
|---|---|
| `dg_res_exists(app, location)` | 1 / 0：位置是否能解析（检查可选文件是否存在） |
| `dg_app_load_stylesheet_file(app, location, layer)` | 从位置执行 `dg_app_load_stylesheet()` |
| `dg_app_set_tokens_file(app, location)` | 从位置执行 `dg_app_set_tokens()` |
| `dg_app_add_font_file(app, location, family)` | 从位置注册字体文件（≤ 64 MiB；ABI 0.45）；主题对的 `theme.json` 可写 `"fonts": ["fonts/Brand.ttf"]` |
| `dg_app_clear_stylesheets(app, layer)` / `dg_app_clear_tokens(app)` | 热重载：清掉应用加载的内容 |

`location` = 资源包内相对路径（按优先级查已挂载包，再查内置包，所以内嵌包可用），包里没有时按文件系统路径读取。推荐：把 `style/default.css`、`tokens.json` 放进内嵌包，再在其后加载数据目录里的 `user.css` / `user.json`（后者生效）。见 [主题指南](guide/theming.zh-CN.md) 与 `examples/10_user_files`。

## `drawgui_pack`

```
drawgui_pack build <dir> -o app.dgpack [--bytecode]
drawgui_pack bundle --runtime <exe> --pack <pack> -o <out>
drawgui_pack embed <pack> -o file.c [--symbol name]
drawgui_pack list <pack>
```

* `--bytecode` 把每个 `.js`/`.mjs` 存为 QuickJS 字节码（`"DGBC"` + `JS_WriteObject`）。字节码只能在写出它的同一 quickjs-ng 构建（同一 drawgui 发布版）上运行。
* `bundle` 把资源包追加到运行时可执行文件之后，再接 16 字节尾部（小端 u64 包大小 + `DGPACK01`）。共享库保持独立（不做静态链接）。`drawgui_qjs`——或任何调用 `dgjs_mount_embedded_pack(NULL)` + `dgjs_run_pack_main()` 的 exe——在启动时挂载追加的包并运行 manifest 的 `main`；此时所有命令行参数都归应用。`drawgui_qjs --pack app.dgpack|dir [args]` 可不打包直接运行一个包。
* **Windows 控制台：** `drawgui_qjs` 是控制台子系统程序（双击时会弹出黑色控制台窗口）。打包 GUI 应用时请用 GUI 子系统的孪生版本作为运行时：`drawgui_pack bundle --runtime drawgui_qjsw.exe ...`。`drawgui_qjsw` 不开控制台，但从终端启动时会附加到父控制台（仅当 stdout/stderr 尚未被重定向时才重新打开），错误信息仍可见。可用 `python tools/check_pe.py app.exe` 检查（Subsystem 2 = GUI，3 = 控制台）。
* **Windows 图标：** 请在 `bundle` *之前*设置 exe 图标/版本资源（例如 `rcedit`）；之后再编辑资源会丢失或损坏追加的数据，签名（`signtool`）也必须在追加之前完成，否则签名不会覆盖资源包。（可选支持未内置。）

JS 模块先从已挂载的包解析导入（`name`、`name.js`、`name.mjs`；相对路径 `./x.js` 相对于包），然后才查文件系统。

## CMake

```cmake
find_package(drawgui CONFIG REQUIRED COMPONENTS js)
add_executable(app main.c)
drawgui_add_pack(app DIR ${CMAKE_SOURCE_DIR}/pack [BYTECODE] [EMBED])
```

`EMBED` 把资源包以 `app_pack_data[]` / `app_pack_size` 的形式编译进 `app`（用 `dg_res_mount_memory` 挂载）；不带它则只是构建出 `.dgpack`（`DRAWGUI_PACK_FILE` 属性）。

## 隔离的 JS 上下文（插件）

`dgjs_sandbox_new(memory_limit, timeout_ms)` 创建一个独立的 runtime + context，只有 ECMAScript 内置对象——没有 `dg`、`host`、定时器或 console。应用用 `dgjs_sandbox_register_modules()`（`JS_NewCModule`）暴露想暴露的东西，并用 `dgjs_sandbox_eval()` 运行插件源码（ES 模块；只能导入已注册的模块）。抛出的异常、reject、内存耗尽和失控循环（超时）都被隔离，并以文本形式返回。发现和加载插件文件是应用自己的事。

## 完整资源发布产物

`drawgui-resources-<version>.zip`（一个资源包，可直接挂载）：全部四套主题（`fluent2`、`material3`、`ant`、`shadcn`）、完整的 Fluent UI System Icons（MIT，microsoft/fluentui-system-icons 1.1.347）regular + filled 20px SVG，路径为 `icons/fluent/{regular,filled}/<name>.svg`，它们的 `LICENSE`，以及 `icons/fluent/index.txt`（每行一个图标名）。由 `tools/make_resources_pack.py` 构建。

## TypeScript 资源包(仅构建期)

当 manifest 的 `main`(或 `drawgui_add_pack(... ENTRY app.ts)`)是 `.ts` 文件时,`drawgui_add_pack` 会用
[esbuild](https://esbuild.github.io/) 把它打包到暂存目录(`<target>_pack_stage`),连同其他资源一起复制
(`manifest.json` 会被改写,`main` 指向打包后的 `.js`),再按原流程打包(`BYTECODE`/`EMBED` 不变)。
运行时仍是纯 JS;纯 JS 包完全不需要 esbuild。esbuild 不随项目分发也不会自动下载:请自行安装
(`npm i -g esbuild` 或独立二进制),或通过 `DRAWGUI_ESBUILD`(CMake 变量或环境变量)指定路径,找不到时配置阶段会报错。
`drawgui`、`dg` 模块为外部模块,可用 `EXTERNAL <mod>...` 追加。类型声明位于 `share/drawgui/types/`
(`drawgui.d.ts`、`dg.d.ts`、`tsconfig.json`)。`drawgui_pack` 命令行暂不支持编译 TS。
