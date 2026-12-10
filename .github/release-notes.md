## drawgui __TAG__

ABI 0.45 (0.x, **not frozen** / 尚未冻结). Linux x64 / Windows x64: shared library, CMake package, QuickJS host, examples, resource pack.

### 中文
- **输入法**：候选窗现在也跟随单行文本框（`text_field`）——聚焦、点击、移动光标的按键与输入文本都会重新定位文本输入区域；此前仅多行文本域会。同时修复 `text_field_set_focus()` 未维护 focused 标志、光标矩形恒为空的问题。
- 自 0.6.0 起的唯一修复，无 ABI 变化。IME 观感基于 SDL 的文本输入区域，真机输入法验证由使用方完成。

### English
- **IME**: the candidate window now follows single-line text fields (`text_field`) too — focus, clicks, caret-move keys and typed text all reposition the text input area (previously only the multi-line text area did). Also fixes `text_field_set_focus()` never maintaining the focused flag, leaving the field's caret rect empty.
- The only fix since 0.6.0; no ABI change. IME feel rides on SDL's text input area; real-desktop verification is left to users.