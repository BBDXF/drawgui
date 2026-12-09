# 组件样式参考

[English](components-styling.md)

`user.css` / 主题样式表可以在每个内置组件上选择什么：类型选择器、类名、命名部件、状态、内置样式表的默认外观和注意事项。语言本身（选择器、层叠、取值、不支持的内容）见[样式表参考](stylesheet.zh-CN.md)；本页只列组件相关的事实。

## 如何阅读

- **类型选择器**：节点的种类名（`Button`、`Slider`、`TextField` ……）。多数组件还带 `.dg-<kind>` 类；两者都列出时优先用类。
- **部件**是带类名的组成子节点（`.icon`、`.thumb` ……），按后代写法：`.dg-button .icon`。随所属节点的状态变化用祖先状态选择器：`.dg-button:hover .icon`。Slider 的部件还会同步所属节点自己的状态。
- **层**：内置样式表 < 主题（主题对里的 `user.css`）< 应用；高层总是胜出。直接写在节点上的值压过所有样式表。
- **弹层位于窗口的弹层中**，是与页面根并列的独立覆盖树。菜单、下拉列表、提示和对话框都是 `.dg-popup` 表面；`.page .item` 这样的规则匹配不到它们——请写 `.dg-menu-popup .item`、`.dg-tooltip`、`.dg-dialog .title` ……
- **尺寸在创建时读取**：`size.indicator`、`size.slider-thumb`、`size.row-height`、`size.tab-height`、`size.scrollbar` 等控件尺寸在创建节点时读取；请在构建 UI 之前修改（CSS 不能改变它们）。
- token 用 `var(--color-primary)` 等引用，见[主题 token](theme-tokens.generated.md)。

## 目录

- [box](#box)
- [text](#text)
- [image](#image)
- [icon](#icon)
- [button](#button)
- [checkbox](#checkbox)
- [switch](#switch)
- [radio](#radio)
- [radio_group](#radio-group)
- [slider](#slider)
- [progress](#progress)
- [text_field](#text-field)
- [text_area](#text-area)
- [scroll](#scroll)
- [splitter](#splitter)
- [list](#list)
- [tree](#tree)
- [table](#table)
- [grid](#grid)
- [tabs](#tabs)
- [dropdown](#dropdown)
- [menu](#menu)
- [menubar](#menubar)
- [popup](#popup)
- [tooltip](#tooltip)
- [dialog](#dialog)
- [titlebar](#titlebar)
- [stack](#stack)
- [lazy](#lazy)

## box
<a id="box"></a>

- **选择器**: 类型 `Box`；无类名
- **部件**: 无（子节点由你添加）
- **状态**: 自身无（仅用 `dg_node_set_behaviors` 变成可按下的节点才有 `:hover`/`:active`；`:disabled` 来自 `disabled`）
- **默认外观**: 填充不透明的 `color.surface`，无边框（要透出下层请写 `background: transparent`）
- **属性**: 所有盒属性都适用（背景、渐变、边框、圆角、阴影、透明度、内外边距、flex、尺寸）。`color`/`font-*` 会继承给文字子节点。
- **注意**: 没写尺寸的盒子按内容自动撑开。

示例:

```css
.card { background: var(--color-surface-raised); border-radius: 12px; padding: 14px; }
.card:hover { background: var(--color-hover); }
.hero { background: linear-gradient(135deg, var(--color-primary), var(--color-primary-subtle)); }
```

## text
<a id="text"></a>

- **选择器**: 类型 `Label`
- **部件**: 无
- **状态**: `:disabled`
- **默认外观**: 继承父级的 `color` / `font-*`；无填充
- **属性**: 文字属性：`color`、`font-size`、`font-weight`、`font-family`、`text-align`、`text-overflow`、`word-break`。`icon-color` 无效。
- **注意**: 没写尺寸时按内容自动撑开。

示例:

```css
Label { color: var(--color-on-surface); }
.caption { color: var(--color-on-surface-muted); font-size: 12px; }
.title { font-size: 18px; font-weight: bold; text-overflow: ellipsis; }
```

## image
<a id="image"></a>

- **选择器**: 类型 `Image`
- **部件**: 无
- **状态**: 无
- **默认外观**: 无（按 `image_fit` 绘制位图/SVG）
- **属性**: `image-blur: <px>`（仅位图，裁剪在节点内）、`icon-color` / `image-tint`（给位图和 SVG 重新着色）；`border-radius` 会裁剪图片，`background*` 画在图片之下。
- **注意**: 把模糊封面当背景用时，图片应比盒子更大（边缘复制，节点裁剪）。

示例:

```css
.cover { image-blur: 24px; opacity: 0.6; }
.avatar { border-radius: 999px; }
```

## icon
<a id="icon"></a>

- **选择器**: 类型 `Image`（icon 是 IMAGE 节点）
- **部件**: 无
- **状态**: 无（用祖先状态选择器跟随所属节点的状态，如 `.row:hover .glyph`）
- **默认外观**: SVG 图标除非着色否则保持自身颜色；内置样式表只给按钮的 `.icon` 着色
- **属性**: `icon-color: <颜色>|currentColor`（`image-tint` 的别名；尊重 alpha；随主题切换；可参与 `transition`）。
- **注意**: 图标是用 `dg_app_load_icon` 加载的图片；尺寸来自节点的 `width`/`height`，在按钮里则用 `size.icon`。

示例:

```css
.glyph { icon-color: var(--color-on-surface-muted); transition: icon-color 120ms ease; }
.row:hover .glyph { icon-color: var(--color-primary); }
```

## 默认填充
<a id="default-fills"></a>

规则（与网页 CSS 对齐）：**`background-color` 默认 `transparent`，只有真正的控件和“面”才有默认填充。** 两者都可在样式表里覆盖。自 v0.6.0 起，普通 `box`（以及所有容器 / 包装器 / 部件）默认不绘制任何底色。

| 组件 | 默认填充 |
|---|---|
| 普通 `box`、`scroll`、`stack`、`splitter`（及 `.pane`）、`tabs`（及 `.panel`）、表格 `.row` / 单元格、`.indent`、包装器（`.dg-control-row`、`.dg-checkbox-row`、`.dg-radio-group`、`.dg-slider`、`.dg-progress`、`.dg-menu`、`.dg-dialog-host`、`.dg-tooltip-host`）、对话框 `.body` / `.buttons`、菜单 `.item`、`.bar-item`、`.tab` | 透明 |
| 按钮、文本框 / 多行文本框、下拉框、复选 / 单选 / 开关的框体 | 填充（控件色） |
| 弹出层、菜单、对话框的面、提示、菜单栏、标签栏、表头 | 填充（surface） |
| 列表 / 表格 / 树 / 网格的主体 | 填充 `color.surface`（文档约定的有底主体） |
| 窗口根 | 透明；首帧用 `color.surface` 清屏，因此仍显示该底色 |

悬停 / 选中规则仍会给透明部件上色。依赖旧版不透明 box 的页面请显式写 `background: var(--color-surface)`。

## button
<a id="button"></a>

- **选择器**: 类型 `Button`；类 `.dg-button`（JS/组件路径；开关按钮另有 `.toggle`）；只有图标没有文字时带 `.dg-icon-only`；状态类 `.success` `.warning` `.danger` `.info`
- **部件**: `.label`（文字）、`.icon`（图片，首次使用时创建）
- **状态**: 按钮上的 `:hover` `:active` `:focus-visible` `:disabled`；开关按钮有 `:checked`（`checked` 属性）。按状态给图标着色用祖先状态选择器：`.dg-button:hover .icon`
- **默认外观**: 填充 `color.primary` / `-hover` / `-pressed`，文字 `color.on-primary`，圆角 `radius.control`，内边距 6px 14px，间距 `space.icon-gap`；开关按钮：`color.control` 填充 + `color.border-strong` 边框，`:checked` 为 `color.selected` 填充 + 主色边框；焦点环 `color.focus-ring`；禁用 `color.disabled` / `color.on-disabled`；`.success` 等用 `color.<x>` / `-hover` / `-pressed` / `on-<x>`；`.icon` 着色为 `currentColor`
- **属性**: —
- **注意**: 节点上直接写的 `background` 会自动派生 hover/按下色（`size.hover-lighten` / `size.press-darken`），除非你写了 `:hover`/`:active` 规则。方向、对齐和内边距只是默认规则，应用规则优先。标题栏按钮是 `Caption` 而不是 `Button`。

示例:

```css
.dg-button.flat { background: transparent; color: var(--color-on-surface); }
.dg-button.flat:hover { background: var(--color-hover); }
.dg-button:hover .icon { icon-color: var(--color-primary); }
.dg-button.danger { border-radius: 999px; }
```

## checkbox
<a id="checkbox"></a>

- **选择器**: 组件：行 `.dg-checkbox-row`，内含框 `.dg-checkbox.box`；原生节点：类型 `Checkbox`（默认样式表里用 `.dg-checkbox`）
- **部件**: `.box`（方框）、`.indicator`（对勾，同时带 `.mark`）、`.label`
- **状态**: 在 `.dg-checkbox` 上有 `:hover` `:active` `:checked` `:focus-visible` `:disabled`；对勾跟随：`.dg-checkbox .indicator:checked`
- **默认外观**: 填充 `color.control`，边框 `color.border-strong`，圆角 `radius.sm`；悬停边框 `color.primary`；选中填充 `color.primary`，对勾 `color.on-primary`；禁用 `color.disabled`
- **属性**: —
- **注意**: 方框尺寸 = `size.indicator`，创建节点时读取。对勾是文字（✓）：`color` / `font-size` 对它有效。

示例:

```css
.dg-checkbox { border-radius: 6px; }
.dg-checkbox:checked { background: var(--color-success); border-color: var(--color-success); }
.dg-checkbox .indicator:checked { color: var(--color-on-success); }
```

## switch
<a id="switch"></a>

- **选择器**: 组件：行 `.dg-control-row`，内含轨道 `.dg-switch.track`
- **部件**: `.track`（药丸形轨道）、`.thumb`（滑块，同时带 `.mark`）、`.label`
- **状态**: `.dg-switch` 上有 `:hover` `:checked` `:focus-visible` `:disabled`；开启时 `.thumb` 带 `.checked`
- **默认外观**: 关闭：`color.control` + `color.border-strong`；开启：`color.primary`；滑块 `color.on-surface` / `color.on-primary`
- **属性**: —
- **注意**: 滑块位移在默认样式表里是 `margin-left`（0 / 20px）；改轨道宽度时也要覆盖 `.dg-switch .thumb.checked { margin-left }`。

示例:

```css
.dg-switch:checked { background: var(--color-success); border-color: var(--color-success); }
.dg-switch .thumb.checked { background: var(--color-on-success); }
```

## radio
<a id="radio"></a>

- **选择器**: 组件：行 `.dg-control-row`，内含 `.dg-radio.box`；分组为 `.dg-radio-group`
- **部件**: `.box`（圆环）、`.dot`（中心圆点，同时带 `.mark`）、`.label`
- **状态**: `.dg-radio` 上有 `:hover` `:checked` `:focus-visible` `:disabled`；选中时 `.dot` 带 `.checked`
- **默认外观**: 圆环 `color.control` + `color.border-strong`，选中圆环 `color.primary`，圆点 `color.primary`，完全圆形
- **属性**: —
- **注意**: 圆环尺寸 = `size.indicator`（创建时读取）；圆点在样式表里固定为 8px。

示例:

```css
.dg-radio:checked { border-color: var(--color-success); }
.dg-radio .dot.checked { background: var(--color-success); }
```

## radio_group
<a id="radio-group"></a>

- **选择器**: 类 `.dg-radio-group`
- **部件**: 子项是 radio（见 radio）
- **状态**: 自身无
- **默认外观**: 透明的 radio 列
- **属性**: 布局属性 `flex-direction`、`gap`、`padding` 有效。
- **注意**: 方向键移动选中项；选中项样式用 `.dg-radio:checked`。

示例:

```css
.dg-radio-group { gap: 10px; }
```

## slider
<a id="slider"></a>

- **选择器**: 类型 `Slider`；类 `.dg-slider`（组件）
- **部件**: `.track`、`.fill`（滑块之前的部分）、`.thumb`
- **状态**: 部件跟随所属节点的状态：`Slider .thumb:hover` `:active` `:focus-visible` `:disabled`、`Slider .track:disabled`、`Slider .fill:disabled`
- **默认外观**: 轨道 `color.border-strong`，填充与滑块 `color.primary`（`-hover` / `-pressed`），滑块外圈 `color.control`，禁用 `color.disabled` / `color.on-disabled`
- **属性**: —
- **注意**: 轨道粗细：`.track { height }`（填充部分随之变化，二者都在滑块高度内居中）。滑块大小：`.thumb { width; height }`。未设置时用 token `size.slider-track` / `size.slider-thumb`（滑块默认与滑块自身高度一致）。请让滑块自身的 `height` 不小于滑块圆点。颜色、圆角和滑块边框是部件上的普通规则。

示例:

```css
.dg-slider .track { height: 6px; }
.dg-slider .thumb { width: 14px; height: 14px; }
Slider .fill { background: var(--color-success); }
Slider .thumb:hover { background: var(--color-success-hover); }
```

## progress
<a id="progress"></a>

- **选择器**: 类型 `Progress`；类 `.dg-progress`（组件）
- **部件**: `.track`（胶囊轨道）、`.fill`（已填充部分 / 不确定进度的滑动段）
- **状态**: `:disabled`
- **默认外观**: 轨道 `color.border`，填充 `color.primary`，完全圆角（`border-radius: 100px`）
- **属性**: 粗细：`.track { height }`（填充部分是轨道高度的 100%）。圆角和颜色：`.track` / `.fill` 上的 `border-radius` / `background`。未设置时轨道填满节点高度，所以请把 `Progress` 节点自身的 `height`（默认 `size.slider-track`）设为想要的粗细，或在更高的节点里给 `.track` 设更小的高度。
- **注意**: 主题切换时部件会重建，规则会自动重新应用。

示例:

```css
.dg-progress .track { height: 6px; background: var(--color-primary-subtle); }
.dg-progress .fill { background: var(--color-success); }
```

## text_field
<a id="text-field"></a>

- **选择器**: 类型 `TextField`
- **部件**: `.content`、`.placeholder`、`.selection`、`.underline`（输入法组合下划线）、`.caret`
- **状态**: 字段上有 `:hover` `:focus` `:disabled`；`TextField .content:disabled`
- **默认外观**: 填充 `color.control`，文字 `color.on-surface`，边框 `color.border-strong`，圆角 `radius.control`；聚焦边框 `color.primary`；选区 `color.text-selection`；光标 `color.primary`；占位符 `color.on-surface-muted`
- **属性**: —
- **注意**: 部件由样式引擎绘制；字段上的 `color` / `font-*` 决定文字样式。默认高度 `size.control-height`。密码框：设置 `mask_char` 属性（码点，如 8226），每个字符都画成该符号，复制/剪切被禁用，光标/选区/输入法照常工作；`dg_node_get_text` 仍返回真实文本。要高亮整个输入行，可在外层容器上写 `:focus-within` 规则。

示例:

```css
TextField { border-radius: 999px; padding-left: 12px; }
TextField:focus { border-color: var(--color-success); }
TextField .caret { background: var(--color-success); }
```

## text_area
<a id="text-area"></a>

- **选择器**: 类型 `TextArea`
- **部件**: `.content`、`.placeholder`、`.selection`、`.underline`、`.caret`，以及覆盖式滚动条 `.scrollbar`（`.vertical` / `.horizontal`）和 `.thumb`
- **状态**: 同 text_field；滚动条滑块有 `:hover` / `:active`
- **默认外观**: 与 TextField 相同，圆角为 `radius.md`
- **属性**: —
- **注意**: 滚动条规则见 scroll。自动换行；溢出被裁剪。设置 `tab_inserts: 1`（属性）后，单独按 Tab 会插入制表符；Shift+Tab / Ctrl+Tab 仍移动焦点。

示例:

```css
TextArea { padding: 8px; }
TextArea .selection { background: var(--color-primary-subtle); }
```

## scroll
<a id="scroll"></a>

- **选择器**: 类型 `ScrollView`
- **部件**: 覆盖式滚动条：轨道 `.scrollbar`（带 `.vertical` 或 `.horizontal`）和可拖动的 `.thumb`（部件类型为 `Bar`）
- **状态**: `.scrollbar:disabled`；`.scrollbar .thumb:hover` `:active` `:disabled`
- **默认外观**: 轨道 `color.scrollbar-track`，滑块 `color.scrollbar-thumb` / `-hover` / `-pressed`，药丸形
- **属性**: —
- **注意**: 滚动条粗细 = `size.scrollbar`（创建时读取）。自 ABI 0.43 起默认预留滚动条的条带（属性 `scrollbar_gutter`，默认 true；在每个可滚动的轴上稳定预留，`overflow: hidden` 的轴不预留）；`scrollbar_gutter: false` 恢复旧的覆盖式。列表和文本域同理（行 / 换行文字不进入滚动条区域）；表格和树同样遵循（在表格 / 树上设 `scrollbar_gutter: false` 去掉条带）；样式表里的 `padding` 对列表 / 滚动视图 / 文本域同样生效（滚动条位于边框内、内边距外，与网页一致）。同一套 `.scrollbar` 规则也作用于列表、表格和文本域。

示例:

```css
.scrollbar .thumb { background: var(--color-primary-subtle); }
.scrollbar .thumb:hover { background: var(--color-primary); }
```

## splitter
<a id="splitter"></a>

- **选择器**: 类 `.dg-splitter`
- **部件**: `.first.pane`、`.handle`、`.second.pane`
- **状态**: `.handle:hover` `:active`
- **默认外观**: 除分隔条的光标外没有视觉默认值；窗格内容由你决定
- **属性**: 分隔条用 `.dg-splitter .handle { background: ...; }`。
- **注意**: 内容放进窗格（`dg_component_part(node, "first")`）。

示例:

```css
.dg-splitter .handle { background: var(--color-border-strong); }
.dg-splitter .handle:hover { background: var(--color-primary); }
```

## list
<a id="list"></a>

- **选择器**: 类型 `List`
- **部件**: 行由原生列表控件根据你的模型构建；你绑定的单元格是可自行加类名的普通盒/标签
- **状态**: 行的悬停/选中填充来自主题（`color.hover`、`color.selected`）；覆盖式 `.scrollbar`
- **默认外观**: 行高 `size.row-height`，选中填充 `color.selected`
- **属性**: 本版本行根节点没有 CSS 类名（行的视觉来自主题 token）；对你自己的单元格内容加类名，滚动条用 `.scrollbar` 规则。部件：`row` 是 `dg_component_part` 的部件名。
- **注意**: 行高在创建时读取（`size.row-height`）。

示例:

```css
List { background: var(--color-surface); }
.cell-title { font-weight: 600; }
```

## tree
<a id="tree"></a>

- **选择器**: 类 `.dg-tree`（树模型之上的列表）
- **部件**: `.indent`（每层 16px）、`.chevron`（展开/折叠符号），位于标签之前；部件名 `row`
- **状态**: `.chevron` 的颜色/大小来自默认 `.chevron` 规则；行填充来自主题
- **默认外观**: chevron 使用 `color.on-surface`，12px，居中
- **属性**: 行规则同 list。`.chevron` 与菜单共用（菜单里被 `.dg-menu-popup .chevron` 覆盖）。
- **注意**: 缩进宽度固定（每层 16px）。

示例:

```css
.dg-tree .chevron { color: var(--color-on-surface-muted); }
```

## table
<a id="table"></a>

- **选择器**: 表格节点的类型是 `ScrollView`，类名由你设置（`dg_node_set_class`）；表体列表是 `.body`（类型 `List`）
- **部件**: `.body`（表体列表）、`.header`（表头行）、`.cell`（表头单元格；可排序时带 `.sortable`）、`.resizer`（不可拖动时带 `.fixed`）、`.row`（表体行；其单元格是普通 `Box` 子节点）、覆盖式 `.scrollbar`
- **状态**: `.row:hover` `.row:selected`；`.header .cell.sortable:hover` / `:active`；`.resizer:hover` / `:active`
- **默认外观**: 表头 `color.surface-alt`，表头文字 `color.on-surface` 字重 600，分隔条 `color.border-strong`（悬停 `color.primary`），行悬停 `color.hover`，选中 `color.selected`，悬停 100 ms 渐变
- **属性**: —
- **注意**: 外框由表体列表绘制，但由表格节点控制：写在表格节点上的 `border-width`、`border-color`、`border-radius`（规则或属性）会作用到外框，所以 `.song-table { border-width: 0; }` 或 `border: none` 可以去掉外框，`.song-table { border-color: ... }` 可以改颜色。`.body` / `List` 也可以直接接收这些属性。行高 / 表头高度在创建时由表格配置决定。单元格盒是透明的，行的填充会透出来。

示例:

```css
.song-table { border: none; }
.header { background: var(--color-surface-raised); }
.row:hover { background: var(--color-primary-subtle); }
.row:selected { background: var(--color-selected); }
```

## grid
<a id="grid"></a>

- **选择器**: 类 `.dg-grid`（等大单元格的虚拟网格）
- **部件**: `.grid-row`、`.cell.grid-cell`（选中时带 `.selected`）
- **状态**: `.grid-cell:hover`；选中通过 `.selected` 类
- **默认外观**: 单元格悬停 `color.hover`，选中 `color.selected`
- **属性**: 单元格宽高来自 `min_cell_width` / `gap_cells` 属性，不是 CSS。
- **注意**: 单元格尺寸由组件属性固定。

示例:

```css
.grid-cell { border-radius: 8px; }
.grid-cell.selected { background: var(--color-primary-subtle); }
```

## tabs
<a id="tabs"></a>

- **选择器**: 类 `.dg-tabs`
- **部件**: `.tab-bar`、`.tab`（当前页带 `.selected`）、`.label`、`.indicator`、`.panel`
- **状态**: `.dg-tabs .tab:hover` `:focus`；选中通过 `.tab.selected`
- **默认外观**: 标签栏 `color.surface-alt`，标签文字 `color.on-surface-muted`（选中为 `color.on-surface`），选中标签的指示条 `color.primary`，悬停 100 ms 渐变
- **属性**: 标签高度 = `size.tab-height`（创建时读取）。
- **注意**: 页面面板是 tabs 节点的子节点，不是弹层。

示例:

```css
.dg-tabs .tab.selected .indicator { background: var(--color-success); }
.dg-tabs .tab:hover { background: var(--color-primary-subtle); }
```

## dropdown
<a id="dropdown"></a>

- **选择器**: 类 `.dg-dropdown`；弹出列表是 `.dg-popup.dg-menu-popup`
- **部件**: 收起状态：`.field`（选中文字）、`.arrow`；弹层：`.item`（`.current` = 选中项，`.disabled`）及 `.label`
- **状态**: `.dg-dropdown:hover` `:focus` `:disabled`；弹层 `.item:hover` `:focus` `:active`
- **默认外观**: 方框 `color.control` + `color.border-strong`，聚焦边框 `color.primary`；选项 `color.hover` / `color.pressed`，当前项 `color.selected`
- **属性**: —
- **注意**: 列表在弹层里：`.page .item` 这类页面级选择器**不会**匹配到它；要写 `.dg-menu-popup .item`（见顶部说明）。

示例:

```css
.dg-dropdown { border-radius: 999px; }
.dg-dropdown .arrow { color: var(--color-primary); }
.dg-menu-popup .item.current { background: var(--color-primary-subtle); }
```

## menu
<a id="menu"></a>

- **选择器**: 类 `.dg-menu`（宿主节点，无视觉）；弹层是 `.dg-popup.dg-menu-popup`
- **部件**: 弹层：`.item`（`.disabled`）及 `.label`、`.shortcut`、`.chevron`（子菜单）、`.sep`
- **状态**: `.item:hover` `:focus` `:active`
- **默认外观**: 弹层 `color.surface`，边框 `color.border-strong`，阴影用 `color.scrim`；选项悬停 `color.hover`，按下 `color.pressed`；快捷键/箭头 `color.on-surface-muted`；分隔线 `color.border-strong`
- **属性**: 弹层：见顶部说明。选项高度 = `size.menu-item-height`。
- **注意**: 选项高度在创建时读取。

示例:

```css
.dg-menu-popup { border-radius: 10px; }
.dg-menu-popup .item:hover { background: var(--color-primary-subtle); }
.dg-menu-popup .shortcut { color: var(--color-on-surface-muted); }
```

## menubar
<a id="menubar"></a>

- **选择器**: 类 `.dg-menubar`
- **部件**: `.bar-item`（`.disabled`）及 `.label`；下拉菜单是 `.dg-menu-popup`
- **状态**: `.bar-item:hover` `:focus` `:active`
- **默认外观**: 菜单栏 `color.surface-alt`，文字 `color.on-surface`，悬停 `color.hover`，按下 `color.pressed`，圆角 `radius.sm`
- **属性**: 菜单栏高度 = `size.menu-item-height`。
- **注意**: 选项高度创建时读取。

示例:

```css
.dg-menubar { background: var(--color-surface); }
.dg-menubar .bar-item:hover { background: var(--color-primary-subtle); }
```

## popup
<a id="popup"></a>

- **选择器**: 类 `.dg-popup`（弹层上所有面：菜单、提示、对话框、普通弹层）
- **部件**: `.dg-popup-backdrop`（对话框/模态弹层背后的遮罩）
- **状态**: 自身无
- **默认外观**: 填充 `color.surface`，文字 `color.on-surface`，边框 `color.border-strong`，圆角 `radius.md`，阴影 `color.scrim`；遮罩 `color.scrim`
- **属性**: 弹层位于窗口的弹层中，是与页面根并列的独立覆盖树：请写 `.dg-popup ...` 规则，而不是 `.page .x`。`color.surface-overlay` 可用作半透明弹层表面（默认不应用）。
- **注意**: 弹层几何（锚点、位置）不是 CSS。

示例:

```css
.dg-popup { background: var(--color-surface-overlay); border-radius: 12px; }
.dg-popup-backdrop { background: var(--color-scrim); }
```

## tooltip
<a id="tooltip"></a>

- **选择器**: 类 `.dg-tooltip-host`（宿主节点）；气泡是 `.dg-popup.dg-tooltip`
- **部件**: `.text`
- **状态**: 无
- **默认外观**: 填充 `color.surface-alt`，文字 `color.on-surface`，12px
- **属性**: 遵循弹层规则。节点自己的 tooltip 文本属性会创建一个。
- **注意**: 显示延迟是属性，不是 CSS。

示例:

```css
.dg-tooltip { background: var(--color-surface-raised); font-size: 13px; }
```

## dialog
<a id="dialog"></a>

- **选择器**: 类 `.dg-dialog-host`（宿主节点）；对话框是 `.dg-popup.dg-dialog`
- **部件**: `.title`、`.body`（正文文字为 `.text`）、`.buttons`（里面是 `.dg-button` 按钮）、`.dg-popup-backdrop`
- **状态**: 按钮使用 Button 的状态
- **默认外观**: 标题 16px / 字重 600 `color.on-surface`，正文 `color.on-surface`，左对齐
- **属性**: 模态、居中；遵循弹层规则。
- **注意**: 按钮顺序/键位由 API 决定，不是 CSS。

示例:

```css
.dg-dialog .title { color: var(--color-primary); }
.dg-dialog .buttons .dg-button { border-radius: 999px; }
```

## titlebar
<a id="titlebar"></a>

- **选择器**: 组件 `titlebar`（部件 `slot`）；标题栏按钮的类型是 `Caption`（关闭按钮带 `.dg-caption-close`）
- **部件**: `slot`（内容区）；标题栏按钮 `Caption` ×3
- **状态**: `Caption:hover` `Caption:active`；`Caption.dg-caption-close:hover`
- **默认外观**: 透明；悬停 `color.caption-hover`，按下 `color.caption-pressed`，关闭按钮悬停 `color.caption-close-hover`
- **属性**: 应用对 `Button` 写的规则不会匹配标题栏按钮；请用 `Caption`。高度 `size.titlebar-height`，宽度 `size.caption-width`（创建时读取）。
- **注意**: 仅用于无边框窗口（`dg_titlebar_create`）。

示例:

```css
Caption:hover { background: var(--color-primary-subtle); }
Caption.dg-caption-close:hover { background: var(--color-danger); }
```

## stack
<a id="stack"></a>

- **选择器**: 组件 `stack`：带类 `.dg-stack` 的 `Box`（`direction: stack`）
- **部件**: 无（子节点相互叠放）
- **状态**: 自身无
- **默认外观**: 填充不透明的 `color.surface`，无边框（要透出下层请写 `background: transparent`）
- **属性**: 所有盒属性都适用。`justify` 决定写了明确尺寸的子节点的水平位置，`align` 决定垂直位置（`start|center|end`，通过属性设置）。子节点没有 stack 专用的 CSS，照常加类名即可。
- **注意**: stack 和普通盒子默认透明（自 v0.6.0），叠放子项无需再写 `background: transparent`；要有底色请显式写。没有明确宽/高的子节点会填满 stack 的内容盒（模糊封面图不需要写尺寸）；百分比按内容盒解析；后面的子节点绘制在上面并优先命中；自动尺寸的 stack 与有尺寸的最大子节点一样大，百分比子节点会按所得空间的该比例撑大它（不会让它缩小）。要铺满页面的 stack 请给它 `width: 100%` / `height: 100%` 或 `grow`。见布局指南。

示例:

```css
.dg-stack { border-radius: 12px; background: var(--color-surface-alt); }
.cover { image-blur: 24px; opacity: 0.55; }
```

## lazy
<a id="lazy"></a>

- **选择器**: 类型：普通 `Box` 容器（无类名）
- **部件**: 行由你的 provider 回调构建；给你的行根节点加类名
- **状态**: 取决于你的行根节点（`:hover` 需要 `dg_node_set_behaviors`）
- **默认外观**: 无
- **属性**: 通过你自己的类名给行加样式，例如 `.row`（默认样式表已为 `.row` / `.tab` 加了 100 ms 背景渐变）。
- **注意**: 行类型会被回收复用：不要依赖单个实例上的内联状态。

示例:

```css
.row:hover { background: var(--color-hover); }
```
