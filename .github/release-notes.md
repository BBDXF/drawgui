## drawgui __TAG__

ABI 0.45 (0.x, **not frozen** / 尚未冻结). Linux x64 / Windows x64: shared library, CMake package, QuickJS host, examples, resource pack.

### 中文
- **默认外观**：普通 `box` 默认透明（对齐网页 CSS）；控件、弹出层、列表/表格/树主体保持填充；滚动视图/列表/文本域默认预留滚动条位置（`scrollbar_gutter`，设为 false 恢复覆盖式）。
- **字体**：未注册字体时使用系统默认字体；`system-ui` 按平台和语言选字体；找不到的字体族在 stderr 提示一次后回退（`DG_FONT_WARN=0` 静音）；新增字体 token、`dg_app_add_font_file/_data` 与主题 `fonts` 列表。
- **系统托盘**（ABI 0.42）与 `dg_window_hide/show`（ABI 0.44），可实现“关闭到托盘”。
- **Windows**：新增无控制台的 GUI 宿主 `drawgui_qjsw.exe`、应用图标与版本资源；修复鼠标经过标题栏即最大化/还原。
- **输入法**：候选窗现在也跟随单行文本框的光标——聚焦、点击、移动光标的按键与输入文本都会重新定位文本输入区域（此前仅多行文本域会）。
- 托盘、窗口隐藏/显示、Windows 每用户字体目录尚未在更多真机上系统验证。

### English
- **Look**: plain `box` is transparent by default (web-aligned); controls, popups and list/table/tree bodies stay filled; scroll views, lists and text areas reserve the scrollbar strip by default (`scrollbar_gutter`, set false for the old overlay).
- **Fonts**: the OS default font is used when none is registered; `system-ui` picks a family per platform and language; a missing family warns once on stderr then falls back (`DG_FONT_WARN=0` silences it); new font tokens, `dg_app_add_font_file/_data` and a theme `fonts` list.
- **System tray** (ABI 0.42) and `dg_window_hide/show` (ABI 0.44) for close-to-tray.
- **Windows**: a console-less GUI host `drawgui_qjsw.exe`, app icon and version resources; fixed maximize/restore firing on a plain mouse move over the title bar.
- **IME**: the candidate window now follows single-line text fields too — focus, clicks, caret-move keys and typed text all reposition the text input area (previously only the multi-line text area did).
- The tray, window hide/show and the Windows per-user font folder are not yet verified on many real desktops.
