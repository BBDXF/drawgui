## drawgui __TAG__

### v0.4.0 (ABI 0.32) - 首个正式版 / first stable-numbered release
- 汇总 preview.1–21 的全部内容（见下方各预览版说明）；组件、统一 API、TS/JSX/响应式层、主题（fluent2 / material3 / ant / shadcn，亮/暗）、Linux 与 Windows 包。ABI 仍为 0.x，尚未冻结，破坏性变化会在说明里标出
- *English:* Rolls up everything from preview.1-21 (see the notes below): components, uniform API, the TS/JSX/reactive layer, themes (fluent2 / material3 / ant / shadcn, light/dark), Linux and Windows packages. The ABI is still 0.x and not frozen; breaking changes are called out in the notes.

### preview.21 (ABI 0.32, 行为变化 / behaviour change)
- 行为变化：没写尺寸的普通 BOX 和 LABEL/文字现在按内容自动撑开（空盒子为 0×0），不再默认 240×120 和高度 32；已经写了明确尺寸的不受影响。列表/树的模型行保持原来的行高。文档新增 "Sizing" 说明
- *English:* Behaviour change: a plain BOX and a LABEL/text with no explicit size are now content-sized (auto; an empty box is 0x0) instead of defaulting to 240x120 and height 32. Explicit sizes are unchanged; list/tree model rows keep their row height. Docs gain a "Sizing" paragraph.

### preview.20 (ABI 0.32)
- 修复：隐藏（`visible=false`）的视图里的节点被当成"禁用"画成灰色，再显示时部分行文字、封面一直发灰（例如进入"正在播放"页再回到歌曲列表）；现在隐藏不再等于禁用，隐藏节点仍不响应点击
- 修复：外阴影（含焦点环）不再画在元素自己的边框内，透明按钮获得焦点后不再出现实心方块
- 新增：`:focus-visible` 伪类（`DG_STATE_FOCUS_VISIBLE`），内置按钮/开关/复选框/单选/滑块的焦点环只在键盘或程序聚焦时显示，鼠标点击不再留下焦点环；文本框、下拉、菜单、标签页仍用 `:focus`
- 新增：`dg_node_get_prop` 可读 `background_color` / `border_color` / `text_color` / `image_tint`（当前实际 ARGB，含过渡中间值）和 `opacity`；测试用 `dg_debug_anim_active`
- *English:* Fixes: nodes inside a hidden (`visible=false`) view were painted as disabled (grey text/covers that stayed grey after showing the view again); hiding no longer means disabled (hit-testing still skips hidden nodes). Outer box-shadows (focus rings included) are no longer painted inside the element's own border box, so a focused transparent button is no longer a solid square. New: `:focus-visible` pseudo-class (`DG_STATE_FOCUS_VISIBLE`): built-in button/switch/checkbox/radio/slider focus rings show only for keyboard/programmatic focus, not after a mouse click (text fields, dropdowns, menus, tabs keep `:focus`). New: `dg_node_get_prop` reads `background_color`/`border_color`/`text_color`/`image_tint` (current ARGB, mid-transition values included) and `opacity`; test-only `dg_debug_anim_active`.

### preview.19 (ABI 0.32)
- 修复：颜色过渡（transition）现在在预乘 alpha 空间里插值；之前从 `transparent` 渐变到某个颜色时会经过一段发灰的中间色（列表行悬停/选中时出现灰色闪烁，慢机器上很明显）
- *English:* Fix: colour transitions now interpolate in premultiplied space; fading from `transparent` used to pass through a dark grey (grey flashes on row hover/select, very visible on slow machines).

### preview.18 (ABI 0.32)
- 修复：标题栏槽（slot）里的自定义按钮在 Linux（Wayland）上被当成窗口拖动区域，点击会变成移动窗口、按钮收不到点击（例如标题栏里的主题切换）；现在槽里带行为的控件都按可点击处理
- 新增：环境变量 `DRAWGUI_DEBUG_WINDOW=1` 在 stderr 输出窗口事件、尺寸/缩放/画面大小和标题栏命中测试，用于排查平台相关的窗口问题（见 doc/windows-manual-check.md）
- 新增：切换浅色/深色只改颜色、不改布局的测试
- *English:* Fix: custom buttons placed in the title bar slot were treated as window-drag area on Linux (Wayland): a press started a compositor move and the click never reached the app (e.g. a theme toggle in the title bar); controls with behaviours in the slot are now clickable. New: env `DRAWGUI_DEBUG_WINDOW=1` logs window events, sizes/scale/surface size and title-bar hit tests to stderr (see doc/windows-manual-check.md). New test: switching light/dark changes colours only, never geometry.

### preview.17 (ABI 0.32)
- 修复：带边框的容器（列表、表格等）里的子节点被裁剪在边框以内，满宽的行背景不再盖住边框线
- 修复：选中行的背景色现在能显示出来（表格行内的单元格默认透明）；行的状态（focus 等）不再传进行内的控件，所以行里的按钮不会因为选中变成黑块
- *English:* Fixes: children of bordered clipping containers (list, table…) are clipped inside the border, so full-width row fills no longer cover the border line. Selected row fill now shows (table row cell boxes are transparent by default); a row's state (focus…) is no longer pushed into controls inside the row, so row buttons no longer turn into solid squares when the row is selected.

### preview.16 (ABI 0.32)
- 修复：按钮图标跟随按钮文字颜色（新增样式值 `image-tint: currentColor`），浅色背景下不再是白色图标；只有图标的按钮保持 `size.icon` 大小并居中；标题栏最小化/最大化/关闭按钮有独立样式（透明，悬停用 caption 颜色），不再被默认蓝色按钮样式覆盖
- 修复：样式表里的 `justify-content` / `align-items` / `gap` / `padding` 现在可以覆盖按钮默认布局，对叶子 BOX 也生效；按钮默认布局移到内置样式表
- 修复：JSX 不再把元素之间的空白文本挂成空标签（会多占一行高度）
- 新增：窗口缩放后根节点铺满窗口的测试
- *English:* Fixes: button icons follow the button's text colour (new style value `image-tint: currentColor`), no more white icons on light backgrounds; icon-only buttons keep `size.icon` and are centred; title-bar caption buttons have their own style (transparent, caption hover colours) and no longer pick up the default blue button; app stylesheet `justify-content`/`align-items`/`gap`/`padding` now override button defaults (also on leaf BOX), button defaults moved into the built-in sheet; JSX no longer mounts whitespace-only text between elements as an empty label. New test: root fills the window after resize.

### preview.15 (ABI 0.32)
- 响应式：`drawgui/reactive`（signal / computed / effect / batch / untrack / onCleanup / createRoot / mutate，可选 equals）；`ui.<kind>` 与 `node.set` 中函数形式的属性自动更新
- JSX：`drawgui/jsx`（render / Show / For / onMount / ref），esbuild `--jsx=automatic`，支持 `.tsx` 入口；JSX 标签类型由 def.toml 生成
- 所有节点都可读 `text`；`drawgui_add_pack` 正确解析 `ENTRY` / `EXTERNAL`；示例 09_todo_ts 改为 JSX
- *English:* fine-grained reactivity `drawgui/reactive` (signal/computed/effect/batch/untrack/onCleanup/createRoot/mutate, optional equals); function-valued props in `ui.<kind>`/`node.set` are reactive. JSX via `drawgui/jsx` (render/Show/For/onMount/ref), esbuild automatic runtime, `.tsx` entries, generated JSX element types. `text` readable on every node; `drawgui_add_pack` parses `ENTRY`/`EXTERNAL`; 09_todo_ts uses JSX.

### preview.14 (ABI 0.32)
- TypeScript 支持：生成的类型 `share/drawgui/types/`（drawgui.d.ts、dg.d.ts、tsconfig.json），每个组件的属性/事件/方法都有类型；`drawgui_add_pack`、`drawgui_pack build`、`drawgui_qjs main.ts [--watch]` 用用户自行安装的 esbuild 编译 TS；纯 JS 不需要 esbuild
- 组件的属性、事件、方法签名、事件字段统一写在 `abi/drawgui.def.toml`，C++ 与类型文件都由它生成
- 行为变化：程序调用（sort_by、select、设置 selected、expand/collapse 等）不再发事件，只有用户操作发事件；`ui.setProp` 与 `node.set` 统一
- 示例 09_todo（JS 与 TS 两版）；图库示例主题目录修复
- *English:* TypeScript support: generated types in `share/drawgui/types/` (per-component props/events/methods), TS bundling via user-installed esbuild in `drawgui_add_pack`, `drawgui_pack build` and `drawgui_qjs main.ts [--watch]`; pure JS needs no esbuild. Component props/events/method signatures/event fields live in `abi/drawgui.def.toml` and generate both C++ and types. Behaviour change: programmatic calls (sort_by, select, setting selected, expand/collapse…) no longer emit events; only user input does. `ui.setProp` and `node.set` share one path. Example 09_todo in JS and TS.

### preview.13 (ABI 0.32, 破坏性 / BREAKING)
- 统一组件 API：`dg_create` / `dg_node_set_prop` / `dg_call` / `dg_on` / `dg_set_provider(_ex)` / `dg_model` / `dg_component_info`；自定义组件 `dg_register_component` + `dg_component_emit`（JS `ui.register` / `ui.emit`）；旧的按类型函数已移除
- 新增：`dg_app_set_tokens`（运行时覆盖主题 token，JS `ui.setTokens`）；LIST/TABLE 多选（`select_mode`、`selected_rows`）；`selected` 统一为行号、可设置；`table.sort_by(-1)` 清除排序
- 修复：文字测量与溢出规则、按钮/开关外观、样式表警告、无模型列表的 count/selected/scroll_to、异步图片完成时目标节点已销毁
- 测试精简为 113 个用例；文档精简并提供中英两版
- *English:* uniform component API (`dg_create`/`dg_node_set_prop`/`dg_call`/`dg_on`/providers/models/`dg_component_info`), custom kinds via `dg_register_component` + `dg_component_emit` (JS `ui.register`/`ui.emit`); old per-type functions removed. New: `dg_app_set_tokens` (JS `ui.setTokens`), LIST/TABLE multi-select (`select_mode`, `selected_rows`), `selected` is a settable row index, `table.sort_by(-1)` clears the sort. Fixes: text measurement/overflow, button/switch visuals, stylesheet warnings, count/selected/scroll_to on lists without a model, async image completion for destroyed nodes. Tests cut to 113 cases; docs slimmed, English + Chinese.

### preview.12 (ABI 0.15)
- `dg_node_set_image_id`：IMAGE/BOX 节点可显示共享的已解码图片；`dg_lazy_scroll_to_row` / `dg_lazy_get_range` 在首次布局前也可安全调用（目标延迟到首次布局）
- *English:* `dg_node_set_image_id` shows shared decoded images on IMAGE/BOX nodes (ABI 0.15); `dg_lazy_scroll_to_row` / `dg_lazy_get_range` are safe before first layout (target deferred).

### preview.11 (ABI 0.14, 破坏性 / BREAKING: ABI 0.9→0.14, 模板克隆已移除 / template cloning removed)
- CSS 样式层：状态槽（hover/pressed/focus/disabled…）+ 3 层 + 过渡动画；行为（behaviours）；Button / Checkbox / Slider 基于样式层重构
- 惰性容器：可变行高、key、insert/remove/move、选择与范围 API、`ROW_RELEASED` 事件、句柄代数（generation）
- 双轴滚动 + 可样式化的覆盖式滚动条；sticky；`RESIZED` 事件；`ui.table` v2；`DG_EVENT_DRAG`
- *English:* CSS-like style layer (state slots, 3 layers, transitions); behaviours; Button/Checkbox/Slider recomposed; lazy container (variable heights, keys, insert/remove/move, selection/range APIs, ROW_RELEASED, handle generations); 2-axis scroll with overlay stylable scrollbars; sticky; RESIZED event; ui.table v2; DG_EVENT_DRAG. Breaking: ABI 0.9→0.14, template cloning removed.

### preview.10
- 修复 WSLg 等环境下鼠标指针不可见：默认箭头改用 `SDL_GetDefaultCursor()`（平台自带），其他形状创建失败时回退到默认光标。环境变量 `DRAWGUI_CURSOR=off` 完全不调用 `SDL_SetCursor`；`DRAWGUI_DEBUG_CURSOR=1` 在 stderr 打印光标创建 / 设置结果
- *English:* fix invisible mouse pointer on WSLg-like setups: the arrow now uses SDL's platform default cursor (`SDL_GetDefaultCursor()`), failed shapes fall back to it. `DRAWGUI_CURSOR=off` never calls `SDL_SetCursor`; `DRAWGUI_DEBUG_CURSOR=1` logs cursor create/set results to stderr.

### preview.9 (ABI 0.8)
- 资源包：普通 zip（`.dgpack` / `.zip`，含 `manifest.json`、`themes/`、`icons/<set>/<style>/<name>.svg`、`fonts/`、`images/`、`i18n/`）或开发用目录，通过 `dg_res_mount_file()` / `_memory()` / `_dir()` 挂载（进程级、按优先级查找）；`dg_res_read()`、`dg_app_load_icon(app, name, style, tint)`（按名称取图标，复用图片缓存）、`dg_theme_load_pack()`、`DG_ERR_NOT_FOUND`。libdrawgui 内置最小资源包（fluent2 亮 / 暗主题 + 常用图标），无需挂载；不可信 zip 有大小 / 路径（拒绝 `..`、绝对路径）限制（zip 由 miniz 3.0.2 读取）
- 完整资源包 `drawgui-resources-<ver>.zip`：四套主题 + 全部 Fluent UI System Icons（regular + filled，20px，MIT，1.1.347）+ LICENSE + 图标索引 `icons/fluent/index.txt`
- JS + 资源打进 exe：模块加载器从已挂载资源包解析 import；`drawgui_pack build <dir> -o app.dgpack [--bytecode]`（可预编译为 QuickJS 字节码）、`drawgui_pack bundle --runtime drawgui_qjs --pack app.dgpack -o app`（把包追加到 exe 尾部，启动时自动挂载并运行 manifest 的 `main`）、`drawgui_pack embed`；CMake：`drawgui_add_pack(target DIR ... [BYTECODE] [EMBED])`；`drawgui_qjs --pack`。Windows：exe 图标 / 版本资源须在追加之前设置，见 `doc/resource-packs.md`
- 隔离 JS 上下文（应用自行管理的用户插件）：`dgjs_sandbox_new/_register_modules/_eval/_free`，独立运行时，默认无 dg / host / 定时器 / console，只暴露应用注册的模块，错误、内存与超时被限制在沙箱内
- *English:* resource packs (plain zip or directory: manifest.json, themes/, icons/<set>/<style>/<name>.svg, fonts/, images/, i18n/; layouts/ reserved) mounted process-wide with priorities via `dg_res_mount_file/_memory/_dir`, plus `dg_res_read`, `dg_app_load_icon` (by name, through the image cache, tint supported), `dg_theme_load_pack`, `DG_ERR_NOT_FOUND`; a builtin pack (fluent2 light/dark + curated icons) is compiled into libdrawgui; untrusted-zip limits (size caps, `..`/absolute paths rejected; miniz 3.0.2). New release asset `drawgui-resources-<ver>.zip`: all four themes + the full Fluent UI System Icons (regular + filled 20px, MIT, 1.1.347) + LICENSE + name index. JS + resources inside an exe: the module loader resolves imports from mounted packs; `drawgui_pack build [--bytecode] | bundle | embed`, CMake `drawgui_add_pack(target DIR ... [BYTECODE] [EMBED])`, `drawgui_qjs --pack`, a pack appended to the exe is mounted and its manifest `main` run (set the Windows exe icon/version resource before bundling). Isolated JS contexts for app-managed plugins: `dgjs_sandbox_*` (separate runtime, no dg/host/timers/console, only app-registered modules, errors/memory/time contained). Docs: `doc/resource-packs.md`.

### preview.8 (ABI 0.7)
- 表格：`DG_ROW_ACCENT`（`dg_table_set_cells_ex()`）把整行以主题强调色加粗显示（标记"正在播放"行）；`dg_table_set_cells()` / `_ex()` 刷新数据后保持选中行（设置了 `dg_table_set_row_keys()` 时按行 key 跟随，否则按索引）
- 图片：`dg_app_load_image_ex()` / `dg_app_load_image_file_ex()`：`max_dimension` 缩小位图、`DG_IMAGE_LOAD_KEEP_COLORS`（SVG 在行内保留原色）、`DG_IMAGE_LOAD_ASYNC`（后台解码并缩放，`DG_EVENT_IMAGE_LOADED` 返回图片 id，适合封面缩略图）
- `dg_node_get_rect()`：布局后节点的逻辑像素矩形；文本框新增 `DG_EVENT_SUBMIT`（回车）与 `DG_EVENT_BLUR`（失焦）
- `dg_node_scroll_to()`：以编程方式滚动滚动视图 / 列表 / 文本区（可选缓动动画，读取用 `dg_node_get_scroll_offset()`）；新增 `DG_EVENT_SCROLL`：用户鼠标滚轮作用于滚动容器时通知应用（可用来暂停自动滚动）
- 新增 Fluent 图标：album、repeat-one、repeat-off、lyrics、playlist-add、queue-next、shuffle-off
- *English:* tables: `DG_ROW_ACCENT` row highlight (bold, theme accent colour) and selection kept across `dg_table_set_cells()`/`_ex()` (by row key when `dg_table_set_row_keys()` is used, else by index); images: `dg_app_load_image_ex()`/`dg_app_load_image_file_ex()` with `max_dimension` downscale, `DG_IMAGE_LOAD_KEEP_COLORS` (untinted SVG in rows) and `DG_IMAGE_LOAD_ASYNC` (off-thread decode + downscale, result via `DG_EVENT_IMAGE_LOADED` carrying the image id); `dg_node_get_rect()`; text-field `DG_EVENT_SUBMIT` (Enter) and `DG_EVENT_BLUR`; `dg_node_scroll_to()` (programmatic, optionally eased scrolling of scroll views / lists / text areas) and `DG_EVENT_SCROLL` (the user's wheel was applied to a scroller); new Fluent icons (album, repeat-one, repeat-off, lyrics, playlist-add, queue-next, shuffle-off). Text input in dialogs: put a `DG_NODE_TYPE_TEXT_FIELD` in `dg_dialog_open_ex()`'s `content` (no new API).

### preview.7
- 新增独立共享库 `drawgui_js`（`drawgui_js.dll` / `libdrawgui_js.so`，与 libdrawgui 同版本发布，不并入核心库，不用 JS 的应用无需链接）：内含唯一一份 quickjs-ng 并导出 QuickJS C API（应用可在同一引擎上注册自己的原生模块，避免重复的 quickjs），以及 `dg` 模块绑定、`drawgui` 辅助模块和运行时 API（`drawgui/js/drawgui_js.h`：创建运行时、模块路径、注册 C 模块、运行脚本、定时器 / console、事件循环、关闭）。CMake：`find_package(drawgui CONFIG REQUIRED COMPONENTS js)` → `drawgui::js`；包内同时安装 `quickjs.h`。`drawgui_qjs` 现在只是它之上的一个很薄的 main
- *English:* new separate shared library `drawgui_js` (`drawgui_js.dll` / `libdrawgui_js.so`, released with libdrawgui at the same version; not merged into the core library, apps without JS never link it). It holds the single quickjs-ng instance and exports the QuickJS C API so apps register their own native modules on the same engine (no duplicate quickjs), plus the `dg` module bindings, the `drawgui` helper module and a small runtime API (`drawgui/js/drawgui_js.h`: create runtime, module search paths, register C modules, run script/module, timers + console, event loop, shutdown). CMake: `find_package(drawgui CONFIG REQUIRED COMPONENTS js)` → `drawgui::js`; `quickjs.h` is installed too. `drawgui_qjs` is now a thin main over it.

### preview.6 (ABI 0.6)
- 无边框窗口：`dg_window_opts.flags = DG_WINDOW_FLAG_BORDERLESS`。拖动区域用 `DG_PROP_WINDOW_DRAG` 标记（区域内的按钮、输入框等仍可点击），窗口边缘自动可缩放；通过 `SDL_SetWindowHitTest` 由系统完成移动 / 缩放 / 贴靠
- 内置标题栏 `dg_titlebar_create()`：应用图标、标题、供应用放按钮的 slot（`dg_titlebar_slot()`），以及最小化 / 最大化-还原 / 关闭按钮（Fluent 图标，关闭悬停为红色）；双击标题栏切换最大化；关闭走正常路径，`DG_EVENT_CLOSE_REQUESTED` 与关闭确认照常生效
- 窗口边框：1px 主题边框（亮 / 暗主题，失焦变暗），最大化时不画；Windows 11 上请求 DWM 圆角与阴影。新增主题 token：`color.titlebar`、`color.window-border(-inactive)`、`color.caption-*`、`size.titlebar-height`、`size.caption-width`（四套主题均已提供）
- 更多控件支持图标并随主题着色：标签页、菜单项（`dg_app_set_command_icon()`）、下拉选项、文本框前 / 后缀图标（`dg_node_set_item_icon()`）
- *English:* borderless windows (`DG_WINDOW_FLAG_BORDERLESS`) with app-marked drag regions (`DG_PROP_WINDOW_DRAG`) and automatic resize edges, done by the OS through `SDL_SetWindowHitTest`; a built-in themed title bar (`dg_titlebar_create()`: icon, title, a slot for app buttons, minimize / maximize-restore / close with Fluent glyphs and a red close hover, double-click to maximize, close confirmation still honoured); a 1px theme window border (dimmer when unfocused, none when maximized; DWM rounded corners + shadow requested on Windows 11); 8 new theme tokens; and theme-tinted icons on tabs, menu items, dropdown options and text field prefix / suffix. The Windows parts (DWM corners, native double-click) are untested on real hardware.

### 主要特性
- Windows / MSVC 支持（CI 构建并测试）
- HiDPI 支持
- LIST 虚拟化与 `dg_list_update_items`
- 图片引用计数 / 去重 / LRU 缓存 + 异步解码
- 字体 weight / family 与系统字体回退
- 拖放、文件对话框、剪贴板
- 唤醒（wake）压力测试

### ⚠️ 注意事项（Caveats）
- ABI（0.x）**尚未冻结**，后续版本可能变更；预览版（带 `-` 的标签）仅作预览。
- **Windows 尚未在真机上验证**：IME、HiDPI 待验证，见 `doc/windows-manual-check.md`。
- 代码质量类 CI 检查（格式、sanitizer、Debug、Werror）暂时移除。
- 发布包提供共享库（仅导出 C ABI `dg_*`，Skia 静态链接于内部），含 CMake 包（`find_package(drawgui)`）与示例程序。

*English:* Preview release. ABI is not frozen and may change. Windows is not yet verified on real hardware (IME/HiDPI pending, see doc/windows-manual-check.md). Quality CI checks (format, sanitizers, Debug, Werror) are temporarily removed. Packages ship the shared C-ABI library (+ CMake package, SDL3 runtime, examples); the static library is no longer packaged.
