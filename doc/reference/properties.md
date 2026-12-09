# Property Reference

[中文](properties.zh-CN.md)

Authoritative sources: `props/drawgui.props.toml` (node properties, `DG_PROP_*` 1–79) and the `component_prop` group of `abi/drawgui.def.toml` (component properties, id ≥ 1024). Ids are append-only and never reused, so they can be hard-coded. A one-line description of each property is in the toml `summary`; this page only lists the groups and the things to watch out for.

## Writing

`dg_node_set_prop(node, prop_id, &value)`, where `dg_value` carries a type tag:

| Type | Notes |
|---|---|
| `DG_VALUE_FLOAT` | Plain number |
| `DG_VALUE_LENGTH` | `number` + `bits` = `DG_LENGTH_UNIT_PX/PERCENT/AUTO`; percent and auto only for `width`/`height`/`min_*`/`max_*` |
| `DG_VALUE_COLOR` | `bits` = 0xAARRGGBB (non-premultiplied) |
| `DG_VALUE_ENUM` | `bits` = value ordinal (`DG_<PROP>_<VALUE>`) |
| `DG_VALUE_BOOL` | `bits` must be 0/1 |
| `DG_VALUE_TOKEN` | `bits` = theme token id, updated on theme switch (needs an active theme, otherwise `DG_ERR_NO_ACTIVE_THEME`) |

Text properties (`text`, `mask_char` (text editors: a code point drawn instead of every character, e.g. 8226; 0 = plain; copy/cut disabled, `dg_node_get_text` still returns the value), `tab_inserts` (text area: 1 = a bare Tab inserts a tab character; default Tab moves focus), `placeholder`, `font_family`, `expanded_keys`, `tooltip`, `body`, `selected_rows`, `item_text`) use `dg_node_set_text(node, prop_id, utf8, len)`; read with `dg_node_get_prop_text`. In JS, `node.set(name, v)` picks the right one by name.

`scrollbar_gutter` (bool, ABI 0.43; scroll view / list / text area): default **true** - the component reserves a `size.scrollbar` strip on each axis it can scroll (right for the vertical bar, bottom for the horizontal one), always, whether or not the bar is visible, so content never sits under the bar. A component that cannot scroll on that axis (e.g. `overflow_y: hidden`) reserves nothing. **Behaviour change** from the earlier overlay-only layout: set `scrollbar_gutter: false` to get the old floating bar. Table and tree honour it too (default true; false = overlay bar, no reserved strip). Not settable from stylesheets.

A failed write never leaves a half-configured node. Return codes: `TYPE_MISMATCH` (wrong type, or a text property written as a scalar), `VALUE_OUT_OF_RANGE` (non-finite number, negative length, enum ordinal out of range, non-integer `grow`/`shrink`), `NOT_APPLICABLE` (does not apply to this node, e.g. `gap` on a leaf), `UNSUPPORTED` (not implemented, or the kind does not declare this property), `UNKNOWN_ID`.

## Node properties

### Box model
`width`, `height`, `min_width`/`max_width`/`min_height`/`max_height`, `aspect_ratio`, `padding_l/t/r/b`, `margin_l/t/r/b`.

- `margin_*` only supports non-negative values.
- `padding_*` also moves the node's own text; on `text_field`/`text_area` it sets symmetric text padding (default 10).

### Visual
`background_color`, `background_gradient` (linear gradient over `background_color`, clipped by the radii; `dg_node_set_gradient()`, or `background: linear-gradient(...)` in a stylesheet), `border_width_l/t/r/b`, `border_color`, `border_radius_tl/tr/br/bl`, `opacity` (whole subtree, 0..1, out-of-range is rejected rather than clamped), `shadow` (dedicated setter, not exported), `overflow` (`visible|clip`), `transform` (**not implemented**, always `UNSUPPORTED`), `visible`.

### Text and images
`text`, `text_color`, `font_size`, `font_weight`, `font_family`, `text_align`, `wrap_text`, `text_overflow`, `word_break`, `placeholder` (edit fields only), `image_source` (dedicated setter), `image_fit` (`fill|contain|cover|none`), `image_placeholder_color`, `image_tint` (tinted at draw time, can be bound to a token), `image_blur` (Gaussian sigma in px, 0..100, bitmaps only, clipped to the node).

### Containers
`direction` (`row|column|row_reverse|column_reverse|stack`; reverse mirrors a plain row/column, not wraps; `stack` overlaps the children, see the layout guide), `justify`, `align` (`baseline` not implemented), `gap`, `main_size`, `run_gap`, `align_content`, `wrap`, `scroll_axis` (`none|vertical|horizontal|both`), `overflow_x`/`overflow_y` (`hidden|auto|scroll`), `scrollbar` (`auto|always|never`), `sticky`.

### Children (consumed by the parent container)
`grow`, `shrink` (non-negative integer weights; not checked at write time, checked at layout time), `basis`, `align_self`, `left`/`top`/`right`/`bottom` (writing any one makes the node absolutely positioned).

### Interaction and widget state
`disabled`, `cursor`, `tab_index`, `max_length`, `value` (progress 0..1 / slider / splitter / radio_group), `indeterminate`, `min_value`/`max_value`/`step`, `radio_group`, `checked` (checkbox, radio, toggle button), `row_height` (integer 1..1024), `window_drag`.

`checked`/`value`/`min_value`/`max_value`/`step`/`radio_group`/`tab_index`/`max_length`/`row_height` are widget state; writing them to a node they do not apply to returns `UNSUPPORTED`.

## Component properties (id ≥ 1024)

| Property | Kind | Notes |
|---|---|---|
| `selected` | list/tree/table/grid | Row index, readable and writable, `-1` clears; for dropdown/tabs `selected` is a key |
| `select_mode` | list/table | `single` (default) / `multi` |
| `selected_rows` | list/table | Comma-separated row indices, readable and writable, silent |
| `count` | list/tree/grid | Current row count (read-only) |
| `expanded_keys` / `lazy` | tree | Set of expanded keys / load child rows on demand |
| `columns`, `cell_width`, `cell_height`, `min_cell_width`, `gap_cells` | grid | Grid layout |
| `orientation` | splitter | 0 side by side / 1 stacked vertically |
| `min` / `max` | progress | Values for empty / full |
| `placement`, `offset`, `modal`, `dismiss`, `open`, `close_reason` | popup | See [popups.md](../guide/popups.md) |
| `tooltip`, `delay` | any node / tooltip | Hover tooltip text; delay in ms |
| `body`, `item_text` | dialog / dropdown, tabs | Dialog body; label for the next item of `ADD_ITEM` |

Table `sort_by(col, asc)` is a method; `sort_by(-1)` clears the sort.

## Related

- Map of functions and constants: [c-abi.md](c-abi.md)
- The complex properties (gradient/shadow/transform) are not yet exported through the C ABI; see `doc/limitations.md`.
