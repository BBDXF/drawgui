# Widgets

[中文](widgets.zh-CN.md)

All widgets go through the same API: create, write properties, subscribe to events, call methods.

| Step | C | JS |
|---|---|---|
| Create | `dg_create(parent, DG_COMPONENT_X, NULL, init, n)` or `dg_create(parent, DG_COMPONENT_BY_NAME, "x", …)` | `ui.<kind>(parent, props)`, `ui.create(parent, "kind", props)` |
| Write/read properties | `dg_node_set_prop` / `dg_node_set_text` / `dg_node_get_prop` / `dg_node_get_prop_text` | `node.set(name, v)` / `node.get(name)` |
| Subscribe to events | `dg_on(node, DG_EVENT_X)`, then take from `dg_poll_events` | `node.on("select", fn)` |
| Call methods | `dg_call(node, DG_METHOD_X, args, n, &ret)` | `node.call("select", key)` |
| Get internal parts | `dg_component_part(node, "row:3")` | `node.part("row:3")` |
| Query capabilities | `dg_component_info` / `dg_component_decl` / `dg_component_supports` | `ui.componentInfo("table")` |

A property/method/event that a kind does not declare always returns `DG_ERR_UNSUPPORTED`; it is never silently accepted. The complete tables of kinds, properties, methods and events are in `abi/drawgui.def.toml` (the four constant groups `component`, `component_prop`, `method`, `event_kind`) and [properties.md](../reference/properties.md).

```js
import * as ui from "drawgui";
const row = ui.box(root, { direction: "row", gap: 8 });
const name = ui.textField(row, { placeholder: "name", width: 200 });
const ok = ui.button(row, { text: "OK" });
ok.on("activate", () => console.log(ui.getText(name)));
```

## Basic widgets

| kind | Notes | Events / methods |
|---|---|---|
| `box` | Container; write `direction` to make it a row/column (see [layout.md](layout.md)) | — |
| `text` / `image` / `icon` | Text; image (PNG/JPEG/WebP/SVG, `image_fit`, `image_tint`); icon | — |
| `button` | `text`, can carry `.icon` (tinted with the button's text colour via `image-tint: currentColor`, drawn at `size.icon`; an icon-only button is centred with no padding). Direction/gap/padding are defaults in the built-in `.dg-button` rule, so app rules such as `justify-content: flex-start` apply. Title-bar caption buttons are a separate `Caption` type (transparent, `color.caption-*` hover/press fills); writing `checked` makes it a toggle button | `activate`, `click` |
| `checkbox` / `switch` | `checked`, `text` | `toggle`, `change`; `GET_VALUE` |
| `radio` / `radio_group` | Mutually exclusive within a group; `radio_group` builds a group with `dg_set_items`, `value` selects by key | `select`, `change`; `SELECT`, `GET_VALUE` |
| `slider` | `value`/`min_value`/`max_value`/`step`, arrows, PageUp/Down, Home/End, drag | `change` |
| `progress` | `value` (0..1, or a `min`/`max` range), `indeterminate` | — |
| `text_field` / `text_area` | See [text.md](text.md) | `text_changed`, `submit`, `blur` |
| `scroll` | Scroll view, see below | `scroll` |
| `splitter` | Two panes `first`/`second` plus a drag bar; `value` = first pane in pixels | `change`, `resize` |
| `titlebar` | Built-in title bar for borderless windows, see [app.md](app.md) | — |

Any node can have: `visible=false` (`display:none`), `disabled=true` (the whole subtree does not respond, an in-progress press produces no click, focus moves away), `tooltip` (text), `cursor`, `tab_index`, `dg_node_set_user_data`.

Widget colors come from theme tokens; `background_color`/`text_color`/`border_color` that you write on a node take priority over the theme.

## Data widgets: list / tree / table / grid

All four share one data entry point; pick one as needed:

1. **Item text**: `dg_set_items(node, "key\ttext\n…")` (each line is `text` or `key<TAB>text`).
2. **Model**: `dg_model_create` + `dg_model_attach(list, model)`; the same model can be attached to several views, each with its own sort, filter and selection.
3. **Provider**: `dg_set_provider(node, fn, user)` (or `_ex` with a release callback), on demand `COUNT`/`KEY`/`TYPE`/`BIND` (`CELL` for tables), and `dg_call(node, DG_METHOD_REFRESH)` to re-query.

Virtualization: only rows within the viewport are built, so 100,000 rows and 20 rows have about the same node count.

### Selection

- `selected`: the **row index**, readable and writable, `-1` clears; writing produces no event.
- `select_mode`: `single` (default) or `multi` (Ctrl+click toggles, Shift+click ranges, Ctrl+A selects all).
- `selected_rows`: comma-separated row-index text, readable and writable, silent.
- User selection produces `select` (`index`, `key`); double-click or Enter produces `activate`.
- Find a row again by key: `dg_model_index_of` / `dg_model_key_at` / `dg_model_select_key` / `dg_model_selected_key`.

### tree

The model carries `DG_MODEL_TREE` (rows have a parent key). Clicking the chevron or Left/Right expands/collapses, producing `toggle` (`value` 1 = expanded); `expanded_keys` reads/writes the expanded set; with `lazy=true`, a row with no child rows first shows a chevron, and child rows are added to the model after the expand event is received.

### table

```js
const model = ui.model({ columns: [{ name: "id", type: "number" }, { name: "name" }, { name: "ok", type: "check" }] });
model.setRows(rows);
const table = ui.table(parent, {
  model, rowHeight: 28,
  columns: [{ title: "ID", width: 80, sortable: true }, { title: "Name", width: 220, sortable: true }, { title: "OK", width: 60 }],
  onSelect: (e) => console.log(e.key),
});
table.sort_by(1, true);   // ascending; sort_by(-1) clears the sort
```

Columns are declared with `dg_set_columns`; clicking a sortable header or `SORT_BY` triggers `sort` (`index` = column, `value` 1 = ascending), and the model view sorts itself. Column widths are draggable, with `SET_COLUMN_WIDTH(col, px)`. `row_height` changes the data row height; the header keeps the theme row height.

### Model

`dg_model_*`: add/remove/update (`add`/`add_many`/`set_text`/`set_number`/`set_id`/`remove`/`move`/`clear`, wrap bulk changes in `batch`); column types `TEXT`/`NUMBER`/`IMAGE`/`CHECK`/`USER`; per-view `set_sort`/`set_filter`; `set_bind` for custom cells; updating by key rebinds only the affected rows. JS `ui.model({columns, tree})` offers the same operations, with string keys automatically converted to integers.

Full example: `examples/04_data`.

### Scrolling

`scroll` supports both axes (`overflow_x`/`overflow_y` = `hidden|auto|scroll`, or `scroll_axis`). Scrollbars sit on the viewport edge; since ABI 0.43 `scrollbar_gutter` (default `true`) reserves their `size.scrollbar` strip on every scrollable axis so content never sits under them (`scrollbar_gutter: false` = the old overlay; this also applies to `list`, `table`, `tree` and `text_area`); style them in a stylesheet with `.scrollbar`/`.thumb`. `sticky` (`top`/`left`/`both`) pins a child of the scrolled content inside the viewport (such as a header). `dg_node_scroll_to` and `dg_node_get_scroll_offset` write/read the position.

## Custom components

```c
int32_t kind;
dg_component_def def = { .size = sizeof def, .name = "rating", /* props, events, methods, callbacks */ };
dg_register_component(&def, &kind);
dg_node_t* n = dg_create(parent, kind, NULL, NULL, 0);
dg_component_emit(n, event_id, index, key, value);   // emit an event it declared
```

JS: after `ui.register("rating", spec)` there is `ui.create(parent, "rating", props)`, and `ui.emit(node, event, index, key, value)` emits events. A registered kind gets the same treatment as built-in ones: undeclared properties, methods and events return `DG_ERR_UNSUPPORTED`. Example: `examples/07_custom`.

## Images and icons

`dg_app_load_image` / `_file` (returns an image id, call `dg_app_release_image` when done; identical content shares one reference-counted cache entry), `dg_node_set_image_id`, `dg_node_set_icon` (button icon, follows the text color), `dg_app_load_icon(app, "add", "regular", 0)` (from a resource pack, see [resource-packs.md](../resource-packs.md)). `dg_node_set_image_data_ex` can decode asynchronously, followed by `DG_EVENT_IMAGE_LOADED` on completion.
