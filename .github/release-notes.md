## drawgui __TAG__

ABI 0.41（仍属 0.x，**尚未冻结**）。包含 Linux x64 / Windows x64 的共享库、CMake 包、QuickJS 宿主与示例，以及资源包。
ABI 0.41 (still 0.x and **not frozen**). Ships the shared library, CMake package, QuickJS host and examples for Linux x64 / Windows x64, plus the resource pack.

### 主题与样式 / Theming and styling
- 语义色 token（id 58–81）：`success` / `warning` / `danger` / `info`（含 `on-` / `-hover` / `-pressed` / `-subtle`）、`primary-subtle`、`surface-raised`、`surface-overlay`；`-subtle` 与 overlay 为半透明；Button 新增对应类。
- 背景渐变 `linear-gradient()`、`image_blur`、`icon-color`；从位置（文件/资源包/内嵌）加载样式表与 token；`dg_app_apply_theme_pair()` 应用/替换主题对；应用 token 可省略 `base`/variant。
- 选择器：祖先状态与 `:focus-within`；表格外框、滑块、进度条可由样式表控制。新增 `doc/reference/stylesheet.md`、`components-styling.md`。
- *EN:* Semantic colour tokens (ids 58-81; `-subtle`/overlay translucent) and Button classes; `linear-gradient()`, `image_blur`, `icon-color`; loading stylesheets/tokens from a location (fs/pack/embedded), `dg_app_apply_theme_pair()` apply/replace, lenient app tokens; ancestor-state selectors and `:focus-within`; table frame/slider/progress styling from CSS; new stylesheet and per-component styling references.

### 控件与布局 / Controls and layout
- `stack` 容器；密码 `mask_char`；文本域 `tab_inserts`；`row_reverse` / `column_reverse`；小数 `flex-grow`；`dg_app_get_token_color()`。系统托盘仅有调研笔记（`doc/tray-design.md`），未实现。
- *EN:* `stack` container; password `mask_char`; text area `tab_inserts`; `row_reverse`/`column_reverse`; fractional grow; `dg_app_get_token_color()`. System tray is a research note only (`doc/tray-design.md`), not implemented.

### 行为变化 / Behaviour change
- **窗口第一帧默认用主题 `color.surface` 清屏**：JS 窗口默认背景由 `0xff202020` 改为主题色；用 `DG_WINDOW_FLAG_NO_THEME_BACKGROUND` 关闭。
- *EN:* **The window's first frame is cleared with the theme's `color.surface`**: the JS default window background changes from `0xff202020` to the theme colour; opt out with `DG_WINDOW_FLAG_NO_THEME_BACKGROUND`.

### 注意事项 / Caveats
- ABI 尚未冻结，后续版本可能有破坏性变化。/ The ABI is not frozen; breaking changes will be called out.
- Windows 基本功能已在真机（mmplayer）使用，IME 与 HiDPI 尚未系统验证，见 `doc/windows-manual-check.md`。/ Windows basics used on a real machine (mmplayer); IME and HiDPI not systematically verified, see `doc/windows-manual-check.md`.
