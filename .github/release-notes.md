## drawgui __TAG__

首个正式版（ABI 0.32，仍属 0.x，**尚未冻结**）。包含 Linux x64 / Windows x64 的共享库、CMake 包、QuickJS 宿主与示例，以及资源包。
First stable-numbered release (ABI 0.32, still 0.x and **not frozen**). Ships the shared library, CMake package, QuickJS host and examples for Linux x64 / Windows x64, plus the resource pack.

### 最近的变化 / Recent changes
- **行为变化**：没写尺寸的普通 BOX 和 LABEL/文字按内容自动撑开（空盒子为 0×0），不再默认 240×120 和高度 32；已写明确尺寸的不受影响，列表/树的模型行保持原行高。
- 新增 `:focus-visible` 伪类（`DG_STATE_FOCUS_VISIBLE`）：内置按钮/开关/复选框/单选/滑块的焦点环只在键盘或程序聚焦时显示，鼠标点击不再留下焦点环。
- 修复：隐藏（`visible=false`）视图里的节点不再被当作"禁用"画成灰色；外阴影（含焦点环）不再画进元素自己的边框内。
- 新增：`dg_node_get_prop` 可读 `background_color` / `border_color` / `text_color` / `image_tint`（当前实际 ARGB）与 `opacity`。
- *English:* **Behaviour change**: a plain BOX and a LABEL/text with no explicit size are content-sized (auto; an empty box is 0x0) instead of 240x120 / height 32; explicit sizes and list/tree model rows are unchanged. New `:focus-visible` pseudo-class (`DG_STATE_FOCUS_VISIBLE`): built-in focus rings show only for keyboard/programmatic focus. Fixes: nodes in a hidden view are no longer painted as disabled; outer box-shadows (focus rings) are not painted inside the element's own border box. New: `dg_node_get_prop` reads resolved `background_color` / `border_color` / `text_color` / `image_tint` and `opacity`.

### 注意事项 / Caveats
- ABI 尚未冻结，后续版本可能有破坏性变化，会在说明里标出。/ The ABI is not frozen; breaking changes will be called out in the notes.
- Windows 尚未在真机上验证（IME、HiDPI），见 `doc/windows-manual-check.md`。/ Windows is not verified on real hardware yet (IME, HiDPI), see `doc/windows-manual-check.md`.
