# 文本

[English](text.md)

## 显示文字

```js
ui.text(root, { text: "你好, world 😀", font_size: 16, text_color: 0xffe0e0e0, wrap_text: true });
```

| 属性 | 说明 |
|---|---|
| `text`（`dg_node_set_text`） | UTF-8 字符串 |
| `text_color` | 默认全透明，必须设置才看得见（控件由主题着色） |
| `font_size` | 逻辑像素，不会自动撑高节点盒子 |
| `font_weight` | 100–900 |
| `font_family` | 族名或逗号分隔的候选列表；无匹配回落到默认族 |
| `text_align` | `left`/`center`/`right` |
| `wrap_text` | 按宽度折行（不会撑高节点，高度仍由布局决定，见 [layout.md](layout.zh-CN.md)） |
| `text_overflow` / `word_break` | `ellipsis`；`break_all` |
| `padding_*` | 同时移动节点自己的文字 |

## 字体

`dg_app_add_font(app, directory, family)` 必须在第一次 `dg_window_create` 之前调用，可多次调用注册多个族，第一个成功的成为默认字体。`directory` 为空串表示使用系统字体管理器（fontconfig / DirectWrite / CoreText），`family` 为空或 `"system-ui"` 取系统默认 UI 字体；非空目录是确定性模式（测试/golden）。

一个族名覆盖中日韩等多种文字和彩色 emoji（自动字体回退）；Han 字形可由语言标签选择。中文无空格也能正确换行，编辑按整个字素簇移动。没有任何字体覆盖的字符画成 `.notdef` 方框。

## 编辑框

`text_field`（单行）和 `text_area`（多行，软换行，自带滚动）共用同一个编辑内核：

- 属性：`text`、`placeholder`（`dg_node_set_text`）、`max_length`（字素簇数，0 = 不限；不截断已有文字）。读取：`dg_node_get_text`（两趟调用）。`dg_node_set_text` 会清空选区、组字和撤销历史，不产生事件。
- 事件：`text_changed`（用户编辑）、`submit`（单行框按 Enter）、`blur`、`composition`。
- 键盘：Ctrl+Left/Right 按词移动、Ctrl+Backspace/Delete 删词；text_area 的 Enter 换行、Up/Down 保持列、Home/End 按视觉行、Ctrl+Home/End 到首尾、PageUp/PageDown 翻页。Tab 始终切焦点。
- 鼠标：双击选词，三击在单行框全选、在多行框选行；拖动选择。
- 撤销/重做：Mod+Z、Mod+Shift+Z、Mod+Y，深度 100，连续输入合并；剪贴板见 [input.md](input.zh-CN.md)。

## 输入法

组字预览在编辑框内联显示并带下划线，候选窗跟随光标；上屏产生 `text_changed`。`DG_EVENT_COMPOSITION`（`clicks` 1 = 组字中、0 = 结束）配合 `dg_node_get_composition` 读取预览。组字期间所有按键归输入法。

## 边界

- text_area 每次按键整段重新排版（O(n)），长文档会慢；撤销快照是整段拷贝。
- 一个节点只有一种字号/颜色/字重，没有富文本；没有 RTL 界面镜像和竖排。
- 逐帧变化的 wrap 文本每帧完整重排，放进高频路径前先量一下。

示例：`examples/05_text`。
