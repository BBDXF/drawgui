## drawgui __TAG__

ABI 0.44（仍属 0.x，**尚未冻结**）。包含 Linux x64 / Windows x64 的共享库、CMake 包、QuickJS 宿主与示例，以及资源包。
ABI 0.44 (still 0.x and **not frozen**). Ships the shared library, CMake package, QuickJS host and examples for Linux x64 / Windows x64, plus the resource pack.

### 行为变化 / Behaviour changes
- **滚动条默认预留位置（ABI 0.43）**：滚动视图、列表、文本域默认在可滚动的轴上预留 `size.scrollbar` 的条带（`scrollbar_gutter`，默认 true），内容不再被滚动条盖住；设置 `scrollbar_gutter: false` 可恢复旧的覆盖式。表格和树本来就预留。
- **普通 `box` 默认透明（对齐网页 CSS）**：只有按钮、输入框、下拉框、弹出层等控件/面和列表/表格/树主体有默认填充；需要底色请显式写 `background`。**表格和树遵循 `scrollbar_gutter`**（false = 覆盖式，不预留）。**样式表里的 `padding` 对列表/滚动视图/文本域/表格/树生效**。
- **组合型外层 box 默认透明**：开关/复选/单选行、slider、progress、stack、splitter 面板、menu/dialog/tooltip 宿主、tabs、表格行与单元格不再在悬停/选中行上盖出一块表面色矩形；普通 `box`、按钮、输入框、弹出层表面保持不透明。详见组件样式参考的“默认填充”一节。
- *EN:* **Plain `box` is transparent by default (web-aligned):** only controls/surfaces (button, inputs, dropdown, popups) and list/table/tree bodies keep a default fill; set `background` explicitly when you need one. **Table and tree honour `scrollbar_gutter`** (false = overlay, no reserved strip). **Stylesheet `padding` applies to list/scroll/text area/table/tree.**
- *EN:* **Scrollbar gutter on by default (ABI 0.43):** scroll views, lists and text areas reserve the `size.scrollbar` strip on axes that can scroll (`scrollbar_gutter`, default true), so content no longer sits under the bar; set `scrollbar_gutter: false` for the old overlay. Tables and trees already reserved it. **Composed wrapper boxes are transparent by default:** switch/checkbox/radio rows, slider, progress, stack, splitter panes, menu/dialog/tooltip hosts, tabs, table rows/cells no longer paint a surface-coloured rectangle over hovered/selected rows; plain `box`, buttons, inputs and popup surfaces stay opaque (see "Default fills" in the component styling reference).

### 修复 / Fixes
- **Windows：修复鼠标只是移动经过标题栏就触发最大化/还原**：SDL 在 Windows 上对每次 `WM_NCHITTEST` 都发 `SDL_EVENT_WINDOW_HIT_TEST`，不再把它当作标题栏按下。
- *EN:* **Windows: fixed maximize/restore firing on a plain mouse move over the title bar:** SDL posts `SDL_EVENT_WINDOW_HIT_TEST` for every `WM_NCHITTEST` on Windows; it is no longer counted as a title-bar press.

### 系统托盘与窗口 / System tray and window
- 系统托盘（ABI 0.42）：`dg_app_tray_create` / `_set_tooltip` / `_set_menu` / `_destroy` + 事件 `DG_EVENT_TRAY_ACTIVATE`；菜单支持分隔线、子菜单、复选、禁用；Linux 需 GTK3 + AppIndicator，无托盘时返回 `DG_ERR_UNSUPPORTED`；无图标点击事件，见 `doc/guide/tray.md`。
- `dg_window_hide()` / `dg_window_show()`（ABI 0.44；show 同时还原最小化窗口并置顶），配合 `dg_window_set_close_confirmation()` 实现“关闭到托盘”。
- *EN:* System tray (ABI 0.42): `dg_app_tray_create/_set_tooltip/_set_menu/_destroy` + `DG_EVENT_TRAY_ACTIVATE`; separators, submenus, checks, disabled items; Linux needs GTK3 + AppIndicator, returns `DG_ERR_UNSUPPORTED` when unavailable; no icon-click event (see `doc/guide/tray.md`). `dg_window_hide()`/`dg_window_show()` (ABI 0.44; show also restores a minimized window and raises it) enable close-to-tray together with `dg_window_set_close_confirmation()`.

### Windows：无控制台与图标 / Windows: no console window, icon
- 新增 `bin\drawgui_qjsw.exe`（GUI 子系统版 JS 宿主，双击不再弹黑色控制台窗口，从终端启动仍输出到父控制台）；用 `drawgui_pack bundle` 打包 GUI 应用时请用它作 `--runtime`。`drawgui_qjs.exe` 与 `drawgui_qjsw.exe` 带 drawgui 图标和版本资源。CMake 包新增 `drawgui_gui_app(target [ICON x.ico])`。新增 `tools/check_pe.py`、`tools/gen_app_icon.py`。
- *EN:* New `bin\drawgui_qjsw.exe` (GUI-subsystem JS host: no black console window on double-click; still prints to the parent console from a terminal). Use it as `--runtime` for bundled GUI apps. Both hosts carry the drawgui icon and version resource. The CMake package adds `drawgui_gui_app(target [ICON x.ico])`. New `tools/check_pe.py` and `tools/gen_app_icon.py`.

### 注意事项 / Caveats
- ABI 尚未冻结，后续版本可能有破坏性变化。/ The ABI is not frozen; breaking changes will be called out.
- 托盘与窗口隐藏/显示尚未在真实 Linux/Windows 桌面上系统验证；Windows 基本功能已在真机（mmplayer）使用，IME 与 HiDPI 尚未系统验证，见 `doc/windows-manual-check.md`。/ The tray and window hide/show are not yet systematically verified on real Linux/Windows desktops; Windows basics are used on a real machine (mmplayer); IME and HiDPI not systematically verified, see `doc/windows-manual-check.md`.
