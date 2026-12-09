# 控件

[English](widgets.md)

所有控件走同一套 API：创建、写属性、订阅事件、调方法。

| 步骤 | C | JS |
|---|---|---|
| 创建 | `dg_create(parent, DG_COMPONENT_X, NULL, init, n)` 或 `dg_create(parent, DG_COMPONENT_BY_NAME, "x", …)` | `ui.<kind>(parent, props)`、`ui.create(parent, "kind", props)` |
| 写/读属性 | `dg_node_set_prop` / `dg_node_set_text` / `dg_node_get_prop` / `dg_node_get_prop_text` | `node.set(name, v)` / `node.get(name)` |
| 订阅事件 | `dg_on(node, DG_EVENT_X)`，再从 `dg_poll_events` 取 | `node.on("select", fn)` |
| 调方法 | `dg_call(node, DG_METHOD_X, args, n, &ret)` | `node.call("select", key)` |
| 取内部部件 | `dg_component_part(node, "row:3")` | `node.part("row:3")` |
| 查能力 | `dg_component_info` / `dg_component_decl` / `dg_component_supports` | `ui.componentInfo("table")` |

某个 kind 没声明的属性/方法/事件一律返回 `DG_ERR_UNSUPPORTED`，不会静默接受。完整的 kind、属性、方法、事件表见 `abi/drawgui.def.toml`（`component`、`component_prop`、`method`、`event_kind` 四个常量组）和 [properties.md](../reference/properties.zh-CN.md)。

```js
import * as ui from "drawgui";
const row = ui.box(root, { direction: "row", gap: 8 });
const name = ui.textField(row, { placeholder: "name", width: 200 });
const ok = ui.button(row, { text: "OK" });
ok.on("activate", () => console.log(ui.getText(name)));
```

## 基础控件

| kind | 说明 | 事件 / 方法 |
|---|---|---|
| `box` | 容器；写 `direction` 变成行/列（见 [layout.md](layout.zh-CN.md)） | — |
| `text` / `image` / `icon` | 文字；图片（PNG/JPEG/WebP/SVG，`image_fit`、`image_tint`）；图标 | — |
| `button` | `text`、可带 `.icon`（用 `image-tint: currentColor` 跟随按钮文字色，按 `size.icon` 绘制；仅图标的按钮居中且无内边距）。方向/间距/内边距是内置 `.dg-button` 规则的默认值，应用样式（如 `justify-content: flex-start`）可覆盖。标题栏按钮是独立的 `Caption` 类型（透明，悬停/按下用 `color.caption-*`）；写 `checked` 即切换按钮 | `activate`、`click` |
| `checkbox` / `switch` | `checked`、`text` | `toggle`、`change`；`GET_VALUE` |
| `radio` / `radio_group` | 同组互斥；`radio_group` 用 `dg_set_items` 建一组，`value` 按 key 选择 | `select`、`change`；`SELECT`、`GET_VALUE` |
| `slider` | `value`/`min_value`/`max_value`/`step`，方向键、PageUp/Down、Home/End、拖动 | `change` |
| `progress` | `value`（0..1，或 `min`/`max` 范围）、`indeterminate` | — |
| `text_field` / `text_area` | 见 [text.md](text.zh-CN.md) | `text_changed`、`submit`、`blur` |
| `scroll` | 滚动视图，见下 | `scroll` |
| `splitter` | 两个窗格 `first`/`second` 加拖动条；`value` = 第一窗格像素 | `change`、`resize` |
| `titlebar` | 无边框窗口的内置标题栏，见 [app.md](app.zh-CN.md) | — |

任何节点都可以：`visible=false`（`display:none`）、`disabled=true`（整棵子树不响应，进行中的按下不产生点击，焦点移走）、`tooltip`（文字）、`cursor`、`tab_index`、`dg_node_set_user_data`。

控件的颜色来自主题 token；你在节点上写的 `background_color`/`text_color`/`border_color` 优先于主题。

## 数据控件：list / tree / table / grid

四者共用一套数据入口，按需选一种：

1. **条目文本**：`dg_set_items(node, "key\ttext\n…")`（每行 `text` 或 `key<TAB>text`）。
2. **模型**：`dg_model_create` + `dg_model_attach(list, model)`；同一个模型可以挂到多个视图，各视图有自己的排序、过滤和选中。
3. **提供者**：`dg_set_provider(node, fn, user)`（或 `_ex` 带释放回调），按需 `COUNT`/`KEY`/`TYPE`/`BIND`（表格用 `CELL`），`dg_call(node, DG_METHOD_REFRESH)` 重新查询。

虚拟化：只建视口内的行，10 万行和 20 行的节点数差不多。

### 选择

- `selected`：**行下标**，可读可写，`-1` 清除；写入不产生事件。
- `select_mode`：`single`（默认）或 `multi`（Ctrl+点击切换、Shift+点击范围、Ctrl+A 全选）。
- `selected_rows`：逗号分隔的行下标文本，可读可写，静默。
- 用户选择产生 `select`（`index`、`key`）；双击或 Enter 产生 `activate`。
- 按 key 找回行：`dg_model_index_of` / `dg_model_key_at` / `dg_model_select_key` / `dg_model_selected_key`。

### tree

模型带 `DG_MODEL_TREE`（行有父 key）。点击 chevron 或 Left/Right 展开/折叠，产生 `toggle`（`value` 1 = 展开）；`expanded_keys` 读写展开集合；`lazy=true` 时无子行的行先显示 chevron，收到展开事件后再往模型加子行。

### table

```js
const model = ui.model({ columns: [{ name: "id", type: "number" }, { name: "name" }, { name: "ok", type: "check" }] });
model.setRows(rows);
const table = ui.table(parent, {
  model, rowHeight: 28,
  columns: [{ title: "ID", width: 80, sortable: true }, { title: "Name", width: 220, sortable: true }, { title: "OK", width: 60 }],
  onSelect: (e) => console.log(e.key),
});
table.sort_by(1, true);   // 升序；sort_by(-1) 清除排序
```

列用 `dg_set_columns` 声明；点可排序表头或 `SORT_BY` 触发 `sort`（`index` = 列，`value` 1 = 升序），模型视图自己排序。列宽可拖，`SET_COLUMN_WIDTH(col, px)`。`row_height` 改数据行高，表头保持主题行高。

### 模型

`dg_model_*`：增删改（`add`/`add_many`/`set_text`/`set_number`/`set_id`/`remove`/`move`/`clear`，用 `batch` 包住批量修改）；列类型 `TEXT`/`NUMBER`/`IMAGE`/`CHECK`/`USER`；每个视图 `set_sort`/`set_filter`；`set_bind` 自定义单元格；按 key 更新只重绑受影响的行。JS 的 `ui.model({columns, tree})` 提供同样的操作，字符串 key 自动转成整数。

完整示例：`examples/04_data`。

### 滚动

`scroll` 支持双轴（`overflow_x`/`overflow_y` = `hidden|auto|scroll`，或 `scroll_axis`）。滚动条位于视口边缘；自 ABI 0.43 起 `scrollbar_gutter`（默认 `true`）在每个可滚动的轴上预留 `size.scrollbar` 宽的条带，内容不会被盖住（`scrollbar_gutter: false` = 旧的覆盖式；`list`、`table`、`tree`、`text_area` 同样适用），样式表用 `.scrollbar`/`.thumb`。`sticky`（`top`/`left`/`both`）把滚动内容里的子节点钉在视口内（如表头）。`dg_node_scroll_to`、`dg_node_get_scroll_offset` 读写位置。

## 自定义组件

```c
int32_t kind;
dg_component_def def = { .size = sizeof def, .name = "rating", /* props, events, methods, 回调 */ };
dg_register_component(&def, &kind);
dg_node_t* n = dg_create(parent, kind, NULL, NULL, 0);
dg_component_emit(n, event_id, index, key, value);   // 发自己声明的事件
```

JS：`ui.register("rating", spec)` 注册后即有 `ui.create(parent, "rating", props)`，用 `ui.emit(node, event, index, key, value)` 发事件。注册后的 kind 与内置的待遇相同：未声明的属性、方法、事件返回 `DG_ERR_UNSUPPORTED`。示例：`examples/07_custom`。

## 图片与图标

`dg_app_load_image` / `_file`（返回 image id，用完 `dg_app_release_image`，相同内容共享一条引用计数的缓存）、`dg_node_set_image_id`、`dg_node_set_icon`（按钮图标，随文字色）、`dg_app_load_icon(app, "add", "regular", 0)`（来自资源包，见 [resource-packs.md](../resource-packs.zh-CN.md)）。`dg_node_set_image_data_ex` 可异步解码，完成后 `DG_EVENT_IMAGE_LOADED`。
