# 属性参考

[English](properties.md)

权威来源：`props/drawgui.props.toml`（节点属性，`DG_PROP_*` 1–79）和 `abi/drawgui.def.toml` 的 `component_prop` 组（组件属性，id ≥ 1024）。id 追加式、永不复用，可以硬编码。每个属性的一句话说明在 toml 的 `summary` 里，本页只列分组和需要注意的地方。

## 写入

`dg_node_set_prop(node, prop_id, &value)`，`dg_value` 带类型标签：

| 类型 | 说明 |
|---|---|
| `DG_VALUE_FLOAT` | 普通数值 |
| `DG_VALUE_LENGTH` | `number` + `bits` = `DG_LENGTH_UNIT_PX/PERCENT/AUTO`；百分比和 auto 只用于 `width`/`height`/`min_*`/`max_*` |
| `DG_VALUE_COLOR` | `bits` = 0xAARRGGBB（非预乘） |
| `DG_VALUE_ENUM` | `bits` = 取值序号（`DG_<PROP>_<VALUE>`） |
| `DG_VALUE_BOOL` | `bits` 只能是 0/1 |
| `DG_VALUE_TOKEN` | `bits` = 主题 token id，随主题切换更新（需要活动主题，否则 `DG_ERR_NO_ACTIVE_THEME`） |

文字属性（`text`、`mask_char`（文本编辑器：用该码点代替每个字符，如 8226；0 = 明文；禁用复制/剪切，`dg_node_get_text` 仍返回真实内容）、`tab_inserts`（文本域：1 = 单独按 Tab 插入制表符；默认 Tab 移动焦点）， `placeholder`、`font_family`、`expanded_keys`、`tooltip`、`body`、`selected_rows`、`item_text`）用 `dg_node_set_text(node, prop_id, utf8, len)`；读用 `dg_node_get_prop_text`。JS 里 `node.set(name, v)` 按名字自动选择。

`scrollbar_gutter`（bool，ABI 0.43；滚动视图 / 列表 / 文本域）：默认 **true** —— 组件在每个可滚动的轴上预留 `size.scrollbar` 宽的条带（竖向滚动条在右侧，横向在底部），无论滚动条当前是否显示都保留，内容不会被滚动条盖住。在该轴上不能滚动的组件（如 `overflow_y: hidden`）不预留。这是相对此前纯覆盖式布局的**行为变更**：设为 `scrollbar_gutter: false` 可恢复旧的浮动滚动条。表格和树同样遵循（默认 true；false = 覆盖式滚动条，不预留条带）。不支持样式表设置。

写入失败不会留下半配置的节点。返回码：`TYPE_MISMATCH`（类型不符，或把文字属性当标量写）、`VALUE_OUT_OF_RANGE`（非有限数、负长度、枚举序号越界、`grow`/`shrink` 非整数）、`NOT_APPLICABLE`（对这个节点不适用，如叶子上的 `gap`）、`UNSUPPORTED`（未实现，或该 kind 没声明这个属性）、`UNKNOWN_ID`。

## 节点属性

### 盒模型
`width`、`height`、`min_width`/`max_width`/`min_height`/`max_height`、`aspect_ratio`、`padding_l/t/r/b`、`margin_l/t/r/b`。

- `margin_*` 只支持非负值。
- `padding_*` 同时移动节点自己的文字；在 `text_field`/`text_area` 上设置对称的文字内边距（默认 10）。

### 视觉
`background_color`、`background_gradient`（线性渐变，叠在 `background_color` 之上并按圆角裁剪；`dg_node_set_gradient()`，或样式表 `background: linear-gradient(...)`）、`border_width_l/t/r/b`、`border_color`、`border_radius_tl/tr/br/bl`、`opacity`（子树整体，0..1，越界拒绝而非夹取）、`shadow`（专用 setter，未导出）、`overflow`（`visible|clip`）、`transform`（**未实现**，永远 `UNSUPPORTED`）、`visible`。

### 文字与图片
`text`、`text_color`、`font_size`、`font_weight`、`font_family`、`text_align`、`wrap_text`、`text_overflow`、`word_break`、`placeholder`（仅编辑框）、`image_source`（专用 setter）、`image_fit`（`fill|contain|cover|none`）、`image_placeholder_color`、`image_blur`（高斯模糊 σ，像素，0..100，仅位图，裁剪在节点内）、`image_tint`（绘制时着色，可绑 token）。

### 容器
`direction`（`row|column|row_reverse|column_reverse|stack`；reverse 对普通行/列做镜像，不支持换行容器；`stack` 让子节点叠放，见布局指南）、`justify`、`align`（`baseline` 未实现）、`gap`、`main_size`、`run_gap`、`align_content`、`wrap`、`scroll_axis`（`none|vertical|horizontal|both`）、`overflow_x`/`overflow_y`（`hidden|auto|scroll`）、`scrollbar`（`auto|always|never`）、`sticky`。

### 子节点（由父容器消费）
`grow`、`shrink`（非负整数权重；写入时不检查，布局时检查）、`basis`、`align_self`、`left`/`top`/`right`/`bottom`（写任一个即绝对定位）。

### 交互与控件状态
`disabled`、`cursor`、`tab_index`、`max_length`、`value`（progress 0..1 / slider / splitter / radio_group）、`indeterminate`、`min_value`/`max_value`/`step`、`radio_group`、`checked`（复选框、单选、切换按钮）、`row_height`（1..1024 的整数）、`window_drag`。

`checked`/`value`/`min_value`/`max_value`/`step`/`radio_group`/`tab_index`/`max_length`/`row_height` 是控件状态，写到不适用的节点返回 `UNSUPPORTED`。

## 组件属性（id ≥ 1024）

| 属性 | kind | 说明 |
|---|---|---|
| `selected` | list/tree/table/grid | 行下标，可读可写，`-1` 清除；dropdown/tabs 的 `selected` 是 key |
| `select_mode` | list/table | `single`（默认）/ `multi` |
| `selected_rows` | list/table | 逗号分隔的行下标，可读可写，静默 |
| `count` | list/tree/grid | 当前行数（只读） |
| `expanded_keys` / `lazy` | tree | 展开的 key 集合 / 按需加载子行 |
| `columns`、`cell_width`、`cell_height`、`min_cell_width`、`gap_cells` | grid | 网格布局 |
| `orientation` | splitter | 0 左右并排 / 1 上下堆叠 |
| `min` / `max` | progress | 空/满对应的值 |
| `placement`、`offset`、`modal`、`dismiss`、`open`、`close_reason` | popup | 见 [popups.md](../guide/popups.zh-CN.md) |
| `tooltip`、`delay` | 任何节点 / tooltip | 悬停提示文字；延迟 ms |
| `body`、`item_text` | dialog / dropdown、tabs | 对话框正文；`ADD_ITEM` 给下一项的标签 |

表格 `sort_by(col, asc)` 是方法，`sort_by(-1)` 清除排序。

## 相关

- 函数与常量地图：[c-abi.md](c-abi.zh-CN.md)
- 复杂属性（渐变/阴影/变换）尚未经 C ABI 导出，见 `doc/limitations.zh-CN.md`。
