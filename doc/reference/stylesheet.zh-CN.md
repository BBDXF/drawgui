# 样式表参考

[English](stylesheet.md)

drawgui 样式表引擎接受的 CSS 子集的完整清单（`dg_app_load_stylesheet*`、主题的 `user.css`、内置默认样式表）。此处没有列出的都不支持：带未知属性或选择器的规则会被跳过，其余规则仍生效，加载返回 `DG_ERR_INVALID_ARGUMENT`（`dg_last_error()` 给出第一个问题）。如果解析器接受的某个属性没有出现在下面的属性表里，`tools/check_consistency.py` 会失败。

## 选择器

| 形式 | 例子 | 说明 |
|---|---|---|
| 类型 | `Button`、`Box`、`TextField` | 节点的种类名 |
| 类 | `.card`、`.dg-button` | `dg_node_set_class` / `add_class`；内置组件带 `.dg-<kind>` |
| 部件 | `.icon`、`.thumb`、`.label` | 组件的组成子节点就是带类名的普通节点 |
| 名称 | `#title` | |
| 通配 | `*` | |
| 复合 | `Button.toggle#ok` | 类型 + 类 + 名称 |
| 后代 | `.row .title` | |
| 子代 | `.row > .title` | |
| 状态 | `:hover` `:active` `:focus` `:focus-visible` `:focus-within` `:checked` `:selected` `:disabled` | 每个复合选择器最多一个伪类；`:focus-within` = 节点自身或后代有焦点（仅当有规则使用时才跟踪） |
| 祖先状态 | `.btn:hover .icon`、`.row:checked .x` | 非末尾复合选择器上的伪类按该祖先自身的状态匹配（`:hover :active :focus :focus-visible :focus-within :checked :selected`，不含 `:disabled`）；状态变化时只重算可能被这类规则选中的后代 |

末尾的伪类决定所写属性落在哪个**状态槽**；状态关闭时用普通值。多个状态同时存在时的优先级：disabled > active > hover > focus > focus-visible > focus-within > selected > checked > normal。不支持：属性选择器、`+`/`~`、`:not()`、`:first-child` 等、伪元素（`::before`）、同一复合选择器上的两个伪类（`:checked:hover`）、`@media`/`@import` 等 at 规则。

## 层叠

层从低到高：`DG_STYLE_LAYER_DEFAULT`（内置样式表）< `THEME`（主题的 `user.css`）< `APP`。高层总是胜出，与优先度、顺序无关。同层内：优先度（id，其次类 + 伪类，含祖先伪类，再次类型），然后按书写顺序。直接写在节点上的值（`dg_node_set_prop`、JS `set`）在各自槽里压过所有样式表；按状态写用 `dg_node_set_prop_state`。文本属性（`color`、`font-*`、`text-align`）会继承。

## 值

- 长度/数字：`12`、`12px`、`50%`（仅限 width/height/min/max）、`auto`（同一集合）；没有 `em`/`rem`/`vw`/`calc()`。
- 颜色：`#RGB`、`#RRGGBB`、`#RRGGBBAA`、`rgb()` / `rgba()`、`transparent`、`white`、`black`、`currentColor`（颜色类属性）、`var(--color-<token>)`——`--` 后第一个短横线对应 token 名里的点（`--color-primary-hover` = `color.primary-hover`）。alpha 会与下层合成。
- 整数 token：`var(--radius-md)`、`var(--size-border-width)`、`var(--space-icon-gap)` 等，可用于任何长度/数字属性。（不会新增布局/尺寸类 token 家族，见“不支持”。）
- token 引用在主题/变体切换时重新解析。

## 属性

| 属性 | 取值 |
|---|---|
| `background` | 颜色，或 `linear-gradient(...)`（设置渐变层） |
| `background-color` | 颜色 |
| `background-image` | `linear-gradient(<角度>\|to <方向>[ <方向>], <颜色> [<百分比>], ...)` 或 `none`；CSS 角度（`0deg` 朝上，`90deg` 朝右）；色标可带 alpha 或 `var(--color-x)`；2..32 个色标；按 `border-radius` 裁剪，`background-color` 仍在下层 |
| `color` | 颜色（继承） |
| `icon-color` | 颜色或 `currentColor`；给 icon / image 节点着色（`image-tint` 的别名） |
| `image-tint` | 颜色或 `currentColor` |
| `image-blur` | px，0..100：位图的高斯模糊，裁剪在节点内 |
| `border-color` | 颜色 |
| `border-width` | 1-4 个长度（上 右 下 左） |
| `border` | `<宽度> solid <颜色>` 或 `none` |
| `border-radius` | 1-4 个长度 |
| `box-shadow` | `<x> <y> [<模糊> [<扩展>]] <颜色>`（或 `var(--color-x)`），或 `none` |
| `opacity` | 0..1 |
| `width` `height` `min-width` `max-width` `min-height` `max-height` | px、%、auto |
| `padding` `margin` | 1-4 个长度 |
| `padding-left` `padding-right` `padding-top` `padding-bottom` `margin-left` `margin-right` `margin-top` `margin-bottom` | px |
| `gap` | px |
| `flex-grow` `flex-shrink` `flex-basis` | 数字 / px（`flex-grow` 可写小数如 `1.5`，范围 0..1000） |
| `flex-direction` | `row` `column` `row-reverse` `column-reverse`（仅普通行/列；`stack` 是节点属性，不是 CSS） |
| `justify-content` | `flex-start` `flex-end` `center` `space-between` `space-around` `space-evenly`（及 `start` `end`） |
| `align-items` | `flex-start` `flex-end` `center` `stretch` `baseline`（及 `start` `end`） |
| `align-self` | `auto` `flex-start` `flex-end` `center` `stretch` |
| `display` | `none` 隐藏；其它值显示 |
| `cursor` | `auto` `default` `pointer` `text` `not-allowed` |
| `font-size` | px |
| `font-weight` | 数字、`normal`、`bold` |
| `font-family` | 候选列表（`"Inter", system-ui`：取第一个已安装的族，全都没有则提示一次）或 `var(--font-family)` / `var(--font-family-mono)`；找不到时用默认字体 |
| `text-align` | `left` `start` `center` `right` `end` |
| `text-overflow` | `clip` `ellipsis` |
| `word-break` | `normal` `break-all` |
| `transition` | `<属性> <时长> [<缓动>]`，逗号分隔，或 `none` |

`transition` 可用的属性：`background` / `background-color`、`color`、`border-color`、`icon-color` / `image-tint`、`opacity`、`width`、`height`、`gap`、`font-size`、`padding`、`margin`、`border-width`、`border-radius`；时长 `ms` 或 `s`；缓动 `linear` `ease-in` `ease-out` `ease` `ease-in-out`。只有当前值能被读回的属性才会过渡（见[动画](../guide/animation.zh-CN.md)），其余直接跳变。

## 不支持

`@media`、`@import`、`@font-face`、`calc()`/`min()`/`max()`、`!important`、除 `var(--token)` 形式外的自定义属性、伪元素、属性选择器、`:not()`、多重背景、径向/锥形渐变、`transform`、背景（毛玻璃）模糊、窗口透明、新的尺寸/布局类 token 家族。见[限制](../limitations.zh-CN.md)。

另见：[组件样式参考](components-styling.zh-CN.md)（每个内置组件的选择器、部件和状态）、[主题指南](../guide/theming.zh-CN.md)、[主题 token](theme-tokens.generated.md)、[属性](properties.zh-CN.md)。
