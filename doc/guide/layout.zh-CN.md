# 布局

[English](layout.md)

Flexbox 风格的布局，用属性控制（C：`dg_node_set_prop`；JS：`node.set` / 创建时的 props）。每帧最多布局一次且只算脏节点；滚动、打字、拖滑块、列表回收、焦点变化、颜色 token 切换都不触发重排。

## 容器

`box` 默认是叶子（子节点叠放在左上角）。写 `direction`（`row`/`column`）变成容器，之后 `justify`、`align`、`gap`、`main_size` 生效；`wrap=true` 换行（再加 `run_gap`、`align_content`）。变成容器后不能变回叶子；`row_reverse`/`column_reverse` 对普通行/列做镜像（不支持换行容器和 stack）；`grow` 可写小数权重（0..1000，三位小数）；`align: baseline` 未实现（`DG_ERR_UNSUPPORTED`）。

```js
const bar = ui.box(root, { direction: "row", gap: 8, align: "center", padding_l: 12 });
const grow = ui.box(bar, { grow: 1 });          // 吃掉剩余空间
const fixed = ui.button(bar, { text: "OK", width: 80 });
```

| 任务 | 属性 |
|---|---|
| 分配剩余空间 | 子节点 `grow`（整数权重）、`shrink`、`basis`；父节点 `justify`（含 `space_between/around/evenly`） |
| 单个子节点对齐 | `align_self` |
| 换行 | `wrap` + `run_gap` + `align_content` |
| 绝对定位 | 子节点写 `left`/`top`/`right`/`bottom`（相对父节点内容盒） |
| 约束 | `min_*`/`max_*`、`aspect_ratio` |
| 裁剪 | `overflow = clip`（同时裁剪命中测试） |
| 整组透明 | `opacity`（子树整体） |
| 滚动 | 用 `scroll` 控件，见 [widgets.md](widgets.zh-CN.md) |
| 隐藏 | `visible = false` |

### `stack` —— 子节点叠放

`ui.stack(parent, props)` / `<stack>` / `dg_create(parent, DG_COMPONENT_STACK, ...)`（`direction: stack` 的盒子，类名 `.dg-stack`）把每个子节点**叠放在它的内容盒内**：没写明确 `width` / `height` 的子节点在该轴上填满（模糊背景图加内容不需要写任何尺寸），百分比尺寸按内容盒解析，写了明确尺寸的子节点由 stack 的 `justify`（水平）和 `align`（垂直）按 `start | center | end` 摆放。后面的子节点绘制在上面并优先命中；焦点和滚动顺序按子节点顺序；`overflow: clip` 会裁剪到 stack。自动尺寸的 stack 与有明确/自然尺寸的最大子节点一样大；百分比子节点（`width: 100%`）会按它所得到的空间的该比例撑大 stack，因此不会让 stack 缩成窄窄的内容行；完全没写尺寸的子节点不影响它。自动尺寸的 stack 能得到多少空间取决于父节点（flex 子项默认按内容收缩，除非有 `grow`、明确尺寸或 `align: stretch`），所以要铺满页面的 stack **请给它 `width: 100%` / `height: 100%` 或 `grow`**，例如 `ui.stack(page, { width: "100%", height: "100%" })`，里面依次是模糊背景图（`width/height: 100%`）、遮罩（100%）和上层的内容行。普通盒子（包括内容行和它的各列）默认填充不透明的 `color.surface`，会盖住下面的内容：凡是要透出背景的层都请写 `background: transparent`。外边距在内容盒内生效。

```js
const cover = ui.stack(page, { width: "100%", height: 240, align: "center", justify: "center" });
ui.image(cover, { image_blur: 24 });            // 填满 stack（没有尺寸的图片直接填满）
ui.text(cover, { text: "Now playing", width: 200, height: 32 });  // 摆在中间
```

### 滚动条预留

`list`、`scroll`、`text_area` 默认预留滚动条的 `size.scrollbar` 条带（`scrollbar_gutter: true`，ABI 0.43）：纵向可滚动的在右侧，横向可滚动的在底部，即使滚动条隐藏也保留（同 CSS `scrollbar-gutter: stable`），因此行内靠右的控件不会被滚动条盖住。在某个轴上不能滚动的组件（`overflow_*: hidden`）不预留。它是 `padding_*` 之外额外的内容内边距。设置 `scrollbar_gutter: false` 可恢复旧的覆盖式滚动条。

## 尺寸单位

`dg_value` 的 `DG_VALUE_LENGTH` 用 `bits` 区分单位：`DG_LENGTH_UNIT_PX`（0）、`PERCENT`（1，父节点该轴可用内容盒的百分比，50 = 一半）、`AUTO`（2，恢复为未设置：按内容尺寸，或由父容器 stretch/`grow` 决定）。百分比和 auto 只用于 `width`/`height`/`min_*`/`max_*`；参照轴无界（如滚动视口的滚动轴）时按 auto 处理。

**尺寸默认值。** 未显式设置 `width`/`height` 的节点即为 `auto`（与 CSS 一致）：普通 `box` 的大小是其子节点（沿布局方向）加 padding 和 border（空 box 为 0×0）；`label`/文本叶子的宽度为文本宽度（除非开启 `wrap_text`，否则单行），高度为行高加 padding。交叉轴拉伸仍由 `align` 决定，与之前一致。带固有尺寸的类型保持原有默认：`image`、`button`、`text_field`、`dropdown`、`slider`、`progress`、`checkbox`、`radio` 以及滚动类控件（`list`、`tree`、`table`、`scroll`、`tabs`）使用控件/主题 token 尺寸；写 `AUTO` 可去掉。显式的 px / 百分比 / auto 行为不变。

坐标是整数设备像素，百分比按 `floor` 取整，所以增量布局与完整布局逐矩形一致。

## 文本尺寸

无子节点、有文字的叶子按排版结果定尺寸，优先级：显式 `width`/`height` > flex/百分比分配 > 测量值（只用于 auto 轴，再被 `min_*`/`max_*` 夹取）。auto 宽度 = 最宽一行 + padding；开了 `wrap_text` 且宽度有界时按宽度折行；auto 高度是在最终宽度下排出的行高。固定高度小于文字时被裁剪，`text_overflow = ellipsis`（按钮、标签页、菜单项等默认）以 "…" 结尾。

## 隐藏节点

`visible=false` 是 `display:none`：节点及子树不占空间（不计 margin 与 `gap`）、不绘制、不命中、不可聚焦、不弹 tooltip，隐藏焦点所在子树会清除焦点。想保留空位就用 `opacity = 0` 加 `disabled`。

## 局部重绘

引擎跟踪脏区只重绘脏矩形；脏矩形数有上限（默认 8），超过就合并成更大的一块——这是设计行为，不是 bug。整数型 token（`radius`/`space`/`size`）切换必然重排，颜色 token 不会。

示例：`examples/03_gallery`、`examples/04_data`。
