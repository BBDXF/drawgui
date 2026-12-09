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
| `font_family` | 字体族名或逗号分隔的候选列表（可用 `system-ui`、`monospace`）；都不存在时提示一次并用默认字体 |
| `text_align` | `left`/`center`/`right` |
| `wrap_text` | 按宽度折行（不会撑高节点，高度仍由布局决定，见 [layout.md](layout.zh-CN.md)） |
| `text_overflow` / `word_break` | `ellipsis`；`break_all` |
| `padding_*` | 同时移动节点自己的文字 |

## 字体

**启动默认字体。** 应用即使从未调用 `dg_app_add_font` 也能显示文字：第一次 `dg_window_create` 时框架会把操作系统默认 UI 字体注册为默认字体族（不存在“没有字体”的状态），并且无论应用注册了什么族，系统默认字体始终作为最后的回退保留。`dg_app_add_font(app, directory, family)` 仍然支持，可多次调用，第一个成功的族成为默认字体（会取代隐式注册的系统默认字体）。`directory` 为空 = 系统字体管理器（fontconfig / DirectWrite / CoreText）；非空目录是确定性模式（测试/golden），行为与以前完全一致。`family` 可以是逗号分隔的候选列表（`"Inter, Segoe UI"`），取第一个存在的。

**`system-ui` 策略**（空 family、`sans-serif` 和默认字体都指它）。框架按平台**和用户系统语言**选一个族，使拉丁字母和汉字尽量来自同一个字体族：

| 平台 | 语言 | 主字体（取第一个存在的） |
|---|---|---|
| Windows | 简体中文 | Microsoft YaHei UI、Microsoft YaHei |
| Windows | 繁体中文 | Microsoft JhengHei UI、Microsoft JhengHei |
| Windows | 日 / 韩 | Yu Gothic UI、Meiryo UI / Malgun Gothic |
| Windows | 其他 | Segoe UI |
| macOS | 中 / 日 / 韩 / 其他 | PingFang SC·TC / Hiragino Sans / Apple SD Gothic Neo / 系统 UI 字体 |
| Linux | 任意 | fontconfig `sans-serif`（随 locale） |

如果选中的字体缺少用户语言的文字（CJK 语言环境下主字体没有汉字/假名/谚文），则改用该文字回退表里第一个存在且覆盖它的族。拉丁语言环境的用户保留拉丁 UI 字体（Windows 上是 Segoe UI），中文**逐字符**回退到 Noto Sans CJK / 微软雅黑；想让混排文本使用同一个族，请显式指定：`font-family: "Microsoft YaHei UI", "Segoe UI"`。语言取自用户区域设置（Windows 用 `GetUserDefaultLocaleName`，其他系统用 `LC_ALL` / `LC_MESSAGES` / `LANG`）。`monospace` 依次尝试 Cascadia Mono / Consolas / Menlo / DejaVu Sans Mono 等。

**找不到字体：先提示，再自动回退。** 字体族不存在不会静默：`dg_app_add_font` 仍返回 `DG_ERR_INVALID_ARGUMENT`（`dg_last_error()` 列出本机可用的族），它以及节点 `font_family` / 样式表 `font-family` / 字体 token 指向未安装的族时，每个名字只向 stderr 打印**一行** `drawgui: font family "X" not found; using "Y"`，然后使用默认字体链，应用照常工作。候选列表里取第一个存在的，只有全部不存在才提示。用 `dg_app_set_font_warnings(app, 0)` 或环境变量 `DG_FONT_WARN=0` 静音；用 `dg_app_get_font_warnings` 读取已收集的提示。

**字体 token。** 主题 token `font.family`、`font.family-mono`（字符串，写在 theme.json 的 `base` 中，因此随主题和 `dg_app_apply_theme_pair` 切换）可在样式表里使用：`Label { font-family: var(--font-family); }`、`.code { font-family: var(--font-family-mono); }`。用 `dg_app_get_token_string` 读取。内置值分别是 `system-ui` 和一串等宽候选；主题或 `dg_app_set_tokens` 可设为任意候选列表。

**自带字体。** `dg_app_add_font_file(app, location, family)` 从一个 *location*（经已挂载/内嵌资源包的相对路径如 `fonts/Brand.ttf`，否则按文件系统路径；最大 64 MiB）注册 TrueType / OpenType / TTC 文件；`dg_app_add_font_data(app, bytes, len, family)` 则从内存注册。`family` 是注册名（空 = 字体自带的族名）。之后该族与系统族一样可用于 `font_family` / `font-family`，并覆盖同名的已安装族；同名的多个文件会成为它的常规/粗体样式。文件不存在（`DG_ERR_NOT_FOUND`）或不是字体（`DG_ERR_INVALID_ARGUMENT`）会返回错误，原因见 `dg_last_error()`。主题对也可以携带字体：`theme.json` 的 `"fonts": ["fonts/Brand.ttf"]`（相对于该目录的路径）会在 `dg_app_apply_theme_pair` 时注册。JS：通过 `dg` 模块的 `dg_app_add_font_file` / `dg_app_add_font_data`。

**已安装字体与用户字体。** 系统模式下由操作系统的字体管理器枚举：fontconfig（Linux：`/usr/share/fonts`、`~/.local/share/fonts`、`~/.fonts` 及 fontconfig 配置）、CoreText（macOS：`/Library/Fonts`、`~/Library/Fonts`）、DirectWrite（Windows：系统字体；Windows 10 1809 起含用户字体）。Windows 上，当请求的族无其他途径找到时，还会（惰性、仅一次）扫描用户目录 `%LOCALAPPDATA%\Microsoft\Windows\Fonts`。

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
