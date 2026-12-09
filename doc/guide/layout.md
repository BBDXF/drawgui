# Layout

[中文](layout.zh-CN.md)

Flexbox-style layout, controlled through properties (C: `dg_node_set_prop`; JS: `node.set` / props at creation). Layout runs at most once per frame and only computes dirty nodes; scrolling, typing, dragging sliders, list recycling, focus changes and color token switches never trigger a relayout.

## Containers

`box` is a leaf by default (children are stacked at the top-left). Writing `direction` (`row`/`column`) turns it into a container, after which `justify`, `align`, `gap` and `main_size` take effect; `wrap=true` wraps lines (plus `run_gap`, `align_content`). Once a container it cannot go back to a leaf; `row_reverse`/`column_reverse` mirror a plain row/column (not wraps or stacks); `grow` takes decimal weights (0..1000, three decimals); `align: baseline` is not implemented (`DG_ERR_UNSUPPORTED`).

```js
const bar = ui.box(root, { direction: "row", gap: 8, align: "center", padding_l: 12 });
const grow = ui.box(bar, { grow: 1 });          // takes the remaining space
const fixed = ui.button(bar, { text: "OK", width: 80 });
```

| Task | Properties |
|---|---|
| Distribute remaining space | child `grow` (integer weight), `shrink`, `basis`; parent `justify` (including `space_between/around/evenly`) |
| Align a single child | `align_self` |
| Wrapping | `wrap` + `run_gap` + `align_content` |
| Absolute positioning | child `left`/`top`/`right`/`bottom` (relative to the parent's content box) |
| Constraints | `min_*`/`max_*`, `aspect_ratio` |
| Clipping | `overflow = clip` (also clips hit testing) |
| Group transparency | `opacity` (whole subtree) |
| Scrolling | use the `scroll` widget, see [widgets.md](widgets.md) |
| Hiding | `visible = false` |

### `stack` — overlapping children

`ui.stack(parent, props)` / `<stack>` / `dg_create(parent, DG_COMPONENT_STACK, ...)` (a box with `direction: stack`, class `.dg-stack`) lays every child out **inside its content box, on top of each other**: a child with no explicit `width` / `height` fills that axis (a blurred background image next to content needs no size at all), percent sizes resolve against the content box, and an explicitly sized child is placed by the stack's `justify` (horizontal) and `align` (vertical) as `start | center | end`. Later children are painted on top and hit-tested first; focus and scroll order follow child order; `overflow: clip` clips to the stack. An auto-sized stack is as large as its largest explicitly/naturally sized child, and a percent child (`width: 100%`) asks for that share of the room the stack is offered, so it does not collapse the stack to a narrow content row; a child with no size at all does not influence it. The room an auto-sized stack is offered comes from its parent (a flex item shrink-wraps unless it has `grow`, a definite size or `align: stretch`), so for a page-filling stack **give it `width: 100%` / `height: 100%` or `grow`** — e.g. `ui.stack(page, { width: "100%", height: "100%" })` with the blurred backdrop (`width/height: 100%`), a scrim (100%) and the content row on top. Plain boxes (including the content row and its columns) default to an opaque `color.surface` fill, which hides what is below: give every layer that should let the backdrop show through `background: transparent`. Margins are honoured inside the content box.

```js
const cover = ui.stack(page, { width: "100%", height: 240, align: "center", justify: "center" });
ui.image(cover, { image_blur: 24 });            // fills the stack (an image without a size just fills)
ui.text(cover, { text: "Now playing", width: 200, height: 32 });  // placed in the middle
```

### Scrollbar gutter

`list`, `scroll` and `text_area` reserve the scrollbar's `size.scrollbar` strip by default (`scrollbar_gutter: true`, ABI 0.43): on the right for a vertically scrollable component and at the bottom for a horizontal one, even while the bar is hidden (like CSS `scrollbar-gutter: stable`), so a right-aligned control in a row never sits under the bar. A component that cannot scroll on an axis (`overflow_*: hidden`) reserves nothing. This is extra content inset on top of `padding_*`. Set `scrollbar_gutter: false` for the old overlay bar.

## Size units

`DG_VALUE_LENGTH` in `dg_value` uses `bits` to distinguish units: `DG_LENGTH_UNIT_PX` (0), `PERCENT` (1, a percentage of the parent's available content box on that axis, 50 = half), `AUTO` (2, reverts to unset: sized by content, or decided by the parent container's stretch/`grow`). Percent and auto only apply to `width`/`height`/`min_*`/`max_*`; when the reference axis is unbounded (e.g. the scroll axis of a scroll viewport) they are treated as auto. 

**Sizing.** A node with no explicit `width`/`height` is `auto`, like CSS: a plain `box` is as large as its children in the layout direction plus padding and border (an empty box is 0×0), and a `label`/text leaf is as wide as its text (one line unless `wrap_text` is on) and as high as its line height plus padding. Cross-axis stretching follows `align` exactly as before. Kinds with an intrinsic size keep it: `image`, `button`, `text_field`, `dropdown`, `slider`, `progress`, `checkbox`, `radio` and the scrollers (`list`, `tree`, `table`, `grid`-like views, `scroll`, `tabs`) have their control/theme-token sizes; write `AUTO` to drop those. Explicit px / percent / auto values behave as written.

Coordinates are integer device pixels and percentages are rounded with `floor`, so incremental layout and full layout agree rect by rect.

## Text sizing

A leaf with no children and with text is sized by the typesetting result, with priority: explicit `width`/`height` > flex/percent allocation > measured value (only for auto axes, then clamped by `min_*`/`max_*`). Auto width = widest line + padding; with `wrap_text` on and a bounded width, lines wrap at that width; auto height is the line height laid out at the final width. A fixed height smaller than the text clips it, and `text_overflow = ellipsis` (the default for buttons, tabs, menu items, etc.) ends with "…".

## Hidden nodes

`visible=false` is `display:none`: the node and its subtree take no space (margin and `gap` not counted), are not drawn, not hit-tested, not focusable and show no tooltip; hiding the subtree that holds focus clears focus. To keep the space, use `opacity = 0` plus `disabled`.

## Partial repaint

The engine tracks dirty regions and repaints only the dirty rectangles; the number of dirty rectangles is capped (default 8), and beyond that they are merged into a bigger one — this is by design, not a bug. Switching integer tokens (`radius`/`space`/`size`) always relayouts; color tokens do not.

Examples: `examples/03_gallery`, `examples/04_data`.
