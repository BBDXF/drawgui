## drawgui __TAG__

ABI 0.41（仍属 0.x，**尚未冻结**）。包含 Linux x64 / Windows x64 的共享库、CMake 包、QuickJS 宿主与示例，以及资源包。
ABI 0.41 (still 0.x and **not frozen**). Ships the shared library, CMake package, QuickJS host and examples for Linux x64 / Windows x64, plus the resource pack.

### 最近的变化 / Recent changes
- 文本框密码遮罩：属性 `mask_char`（码点，如 8226）把每个字符画成该符号；禁用复制/剪切；`dg_node_get_text` 仍返回真实内容。文本域新增 `tab_inserts`（单独按 Tab 插入制表符，默认仍是移动焦点）。
- 窗口第一帧默认用主题的 `color.surface` 清屏（`background_argb` 为 0 时；`DG_WINDOW_FLAG_NO_THEME_BACKGROUND` 可关闭）；新增 `dg_app_get_token_color()`。
- 样式表新增 `:focus-within`（可作主体状态或祖先状态，仅在有规则使用时才跟踪）。
- 布局：`row_reverse` / `column_reverse`（普通行/列的镜像），`flex-grow` / `grow` 支持小数权重（0..1000，三位小数）。
- *English:* Password masking: the `mask_char` property (a code point, e.g. 8226) draws every character as that glyph; copy/cut are disabled; `dg_node_get_text` still returns the real value. Text areas get `tab_inserts` (a bare Tab inserts a tab; focus traversal stays the default). The first frame of a window is cleared with the theme's `color.surface` (when `background_argb` is 0; `DG_WINDOW_FLAG_NO_THEME_BACKGROUND` opts out), and `dg_app_get_token_color()` reads a resolved token colour. Stylesheets accept `:focus-within` (subject or ancestor state; tracked only while a rule uses it). Layout: `row_reverse` / `column_reverse` (mirrors plain rows/columns) and decimal `grow` weights (0..1000, three decimals).

### 注意事项 / Caveats
- ABI 尚未冻结，后续版本可能有破坏性变化，会在说明里标出。/ The ABI is not frozen; breaking changes will be called out in the notes.
- Windows 基本功能已在真机上试用（mmplayer），IME、HiDPI 尚未系统验证，见 `doc/windows-manual-check.md`。/ Windows basics were used on a real machine (via mmplayer); IME and HiDPI are not systematically verified yet, see `doc/windows-manual-check.md`.
