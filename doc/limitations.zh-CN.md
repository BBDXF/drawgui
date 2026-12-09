# 能力边界

[English](limitations.md)

分三类：**有代价的坑**、**未实现的缺口**、**明确不做**。第三类不要当 bug 报告。

## 有代价的坑

- **wrap 文本**每次内容或宽度变化都完整重排（O(n)）；text_area 每次按键重排整段，长文档会慢。静态段落随便用。
- **整数 token**（`radius`/`space`/`size`）切换必然重排；颜色 token 不会。
- **隐式过渡**只覆盖 9 个属性（`background_color`、`border_color`、`text_color`、`image_tint`、`opacity`、`left`、`top`、`width`、`height`）；其它属性直接跳到目标值。对动画中的属性切主题，主题值只在一帧内可见。
- **焦点环**在小于 8 px 的控件上会填满整个控件。
- **滚动视图本身不可聚焦**：PageUp/PageDown/Home/End 滚动的是焦点节点最近的可滚动祖先。
- **弹层不随主题切换重绘**；每个窗口同时最多一个菜单根和一个对话框（菜单可叠在对话框之上）。
- **节点移动只能在同一窗口内**（`DG_ERR_ALREADY_ATTACHED`）。
- **容器不能变回叶子**；`row_reverse`/`column_reverse`、`align: baseline`、wrap 容器内 `stretch`、负 margin 未实现。
- **图片**：引用计数共享缓存，每次 `dg_app_load_image*` 要配一次 `dg_app_release_image`；图片 id 是 16 位（最多 65535 张同时存在）；SVG 视为可信资源，不显示 `<text>`、不加载外部引用，`tint` 只适合单色图标；位图只注册 PNG/JPEG/WebP，动图只取第一帧；无九宫格。
- **未覆盖的字符**画成 `.notdef` 方框；系统字体回落（默认开）可缓解。
- **定时器 id < 2^31**，放在 `int32_t x` 里；`USER` 事件的 64 位负载拆在 `x`/`y`。
- **焦点事件只报新焦点**；焦点落在无句柄的节点上时 `node` 为 NULL。
- **IME** 组字偏移换算只经合成事件测试，真机验证见下方配方。
- **编辑框**的撤销快照是整段拷贝（深度 100）；分词是简单规则，没有词典；text_area 的 Tab 只切焦点，不能插入 `\t`；没有富文本，一个节点一种字号/颜色/字重。

## 平台

- 只有 Linux/SDL3 经过完整验证；Windows 有手动清单（[windows-manual-check.md](windows-manual-check.zh-CN.md)）；macOS、移动端未做。
- SDL dummy 驱动不支持最小化/最大化/图标（`DG_ERR_UNSUPPORTED`），没有光标。
- 拖放的 BEGIN/POSITION 取决于窗口系统；dummy 驱动除合成事件外没有拖放。
- 原生文件对话框用 SDL3：Linux 需要 xdg-desktop-portal 或 zenity，否则 `FILE_DIALOG` 报错；不能无显示运行（测试用 `dg_debug_post_file_dialog_result` 注入）；父窗口关闭不会取消对话框，结果带 NULL 窗口。
- 剪贴板只有文本。
- 渲染是 CPU 光栅，不需要 GPU。

### IME 真机验证配方（WSLg，手动）

1. 运行 `examples/05_text`，配置 fcitx5/ibus 加中日韩输入法，并按需设 `SDL_IM_MODULE`/`GTK_IM_MODULE`。
2. 聚焦输入框，输入拼音/假名：预览应内联显示并带下划线，候选窗贴着光标（text_area 滚动时也跟随）。
3. 空格/Enter 上屏（`text_changed`），Esc、点别处或 Tab 取消且不上屏。

## 测试覆盖

- golden 测试只有少量 baseline（裸画布原语和几个经 ABI 建的场景）。控件外观、主题应用、复杂布局没有像素级回归。
- 结构上无法自动测：真实显示器观感、真实 IME、系统剪贴板互操作、窗口管理器上的最小化/图标、真实光标形状、真实 resize 手感。

## 未实现 / 推迟

- 布局：百分比只覆盖六个尺寸属性（padding/margin/gap 不支持）；分数 grow 权重；RTL 界面镜像；竖排文本。
- 系统托盘：已实现（ABI 0.42），但仅测试了“不支持”路径；无图标点击事件，见 [doc/guide/tray.zh-CN.md](guide/tray.zh-CN.md)。
- 属性：`transform`；背景（毛玻璃）模糊；径向/扫描渐变；阴影的 C ABI setter。
- 手势竞技场、惯性滚动/回弹。
- 子菜单之外的菜单特性：菜单栏助记符。
- 单元格编辑、自定义绘制节点、对外事件回调模式（`dg_set_event_callback`）——事件一律轮询。
- JS 之外的语言绑定；移动端。

## 明确不做

- **无障碍**（UIA/NSAccessibility/AT-SPI）：只留架构挂点，库本身不提供。
