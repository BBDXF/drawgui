# Component styling reference

[中文](components-styling.zh-CN.md)

What a `user.css` / theme stylesheet can select on every built-in component: type selector, classes, named parts, states, the default look from the built-in sheet, and notes. For the language itself (selectors, cascade, values, what is not supported) see the [stylesheet reference](stylesheet.md); this page only lists component facts.

## How to read this page

- **Type selector**: the node's kind name (`Button`, `Slider`, `TextField` …). Most components also carry a `.dg-<kind>` class; prefer the class when both are listed.
- **Parts** are composed children with a class (`.icon`, `.thumb` …). Write them as descendants: `.dg-button .icon`. A state on the owner is written with an ancestor-state selector: `.dg-button:hover .icon`. Slider parts also mirror the owner's own states.
- **Layers**: the built-in sheet < theme (`user.css` of a theme pair) < app; a higher layer always wins. Values written on a node win over every sheet.
- **Popups live in the window's popup layer**, a separate overlay tree beside your page root. Menus, dropdown lists, tooltips and dialogs are `.dg-popup` surfaces; a rule like `.page .item` does not reach them — write `.dg-menu-popup .item`, `.dg-tooltip`, `.dg-dialog .title` …
- **Sizes read at creation**: control metrics such as `size.indicator`, `size.slider-thumb`, `size.row-height`, `size.tab-height`, `size.scrollbar` are read when the node is created; change them before building the UI (CSS cannot resize them).
- Tokens are referenced as `var(--color-primary)` etc.; see [theme tokens](theme-tokens.generated.md).

## Contents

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

- **Selector**: type `Box`; no class
- **Parts**: none (children are whatever you add)
- **States**: none of its own (`:hover`/`:active` only on nodes made pressable with `dg_node_set_behaviors`; `:disabled` from `disabled`)
- **Default look**: filled with the opaque `color.surface`, no border (set `background: transparent` to see what is behind it)
- **Properties**: All box properties apply (background, gradient, border, radius, shadow, opacity, padding, margin, flex, size). `color`/`font-*` inherit to text children.
- **Notes**: A box with no explicit size is content-sized.

Example:

```css
.card { background: var(--color-surface-raised); border-radius: 12px; padding: 14px; }
.card:hover { background: var(--color-hover); }
.hero { background: linear-gradient(135deg, var(--color-primary), var(--color-primary-subtle)); }
```

## text
<a id="text"></a>

- **Selector**: type `Label`
- **Parts**: none
- **States**: `:disabled`
- **Default look**: inherits `color` / `font-*` from its parent; no fill
- **Properties**: Text properties: `color`, `font-size`, `font-weight`, `font-family`, `text-align`, `text-overflow`, `word-break`. `icon-color` is ignored.
- **Notes**: No explicit size = content-sized.

Example:

```css
Label { color: var(--color-on-surface); }
.caption { color: var(--color-on-surface-muted); font-size: 12px; }
.title { font-size: 18px; font-weight: bold; text-overflow: ellipsis; }
```

## image
<a id="image"></a>

- **Selector**: type `Image`
- **Parts**: none
- **States**: none
- **Default look**: none (bitmap/SVG drawn with `image_fit`)
- **Properties**: `image-blur: <px>` (bitmaps only; clipped to the node), `icon-color` / `image-tint` (recolours bitmaps and SVGs), `border-radius` clips the image, `background*` draws behind it.
- **Notes**: A blurred cover used as a backdrop should be larger than its box (edges replicate, the node clips).

Example:

```css
.cover { image-blur: 24px; opacity: 0.6; }
.avatar { border-radius: 999px; }
```

## icon
<a id="icon"></a>

- **Selector**: type `Image` (an icon is an IMAGE node)
- **Parts**: none
- **States**: none (follow an owner's state with an ancestor-state selector, e.g. `.row:hover .glyph`)
- **Default look**: SVG icons keep their own colours unless tinted; the built-in sheet only tints a button's `.icon`
- **Properties**: `icon-color: <colour>|currentColor` (alias of `image-tint`; alpha respected; follows theme switches; can `transition`).
- **Notes**: Icons are images loaded with `dg_app_load_icon`; size comes from the node (`width`/`height`) or `size.icon` inside a button.

Example:

```css
.glyph { icon-color: var(--color-on-surface-muted); transition: icon-color 120ms ease; }
.row:hover .glyph { icon-color: var(--color-primary); }
```

## Default fills
<a id="default-fills"></a>

Rule (aligned with web CSS): **`background-color` is `transparent` by default; only real controls and surfaces are filled.** Override either way in a stylesheet. Since v0.6.0 a plain `box` (and every container / wrapper / part) paints nothing.

| Component | Default fill |
|---|---|
| plain `box`, `scroll`, `stack`, `splitter` (+ `.pane`), `tabs` (+ `.panel`), table `.row` / cells, `.indent`, wrappers (`.dg-control-row`, `.dg-checkbox-row`, `.dg-radio-group`, `.dg-slider`, `.dg-progress`, `.dg-menu`, `.dg-dialog-host`, `.dg-tooltip-host`), dialog `.body` / `.buttons`, menu `.item`, `.bar-item`, `.tab` | transparent |
| button, text field / text area, dropdown, checkbox / radio / switch boxes | filled (control colour) |
| popups, menus, dialog surfaces, tooltip, menubar, tab bar, table header | filled (surface) |
| list / table / tree / grid bodies | filled `color.surface` (documented filled bodies) |
| window root | transparent; the first frame is cleared with `color.surface`, so it shows through |

Hover / selected rules still fill transparent parts. A page that relied on the old opaque box should set `background: var(--color-surface)` explicitly.

## button
<a id="button"></a>

- **Selector**: type `Button`; class `.dg-button` (the JS/component path; a toggle also has `.toggle`); `.dg-icon-only` when it has an icon and no text; status classes `.success` `.warning` `.danger` `.info`
- **Parts**: `.label` (text), `.icon` (image, created on first use)
- **States**: `:hover` `:active` `:focus-visible` `:disabled` on the button; `:checked` on a toggle (`checked` prop). Style the icon per state with an ancestor-state selector: `.dg-button:hover .icon`
- **Default look**: fill `color.primary` / `-hover` / `-pressed`, text `color.on-primary`, radius `radius.control`, padding 6px 14px, gap `space.icon-gap`; toggle: `color.control` fill + `color.border-strong` border, `:checked` = `color.selected` fill + primary border; focus ring `color.focus-ring`; disabled `color.disabled` / `color.on-disabled`; `.success` etc. use `color.<x>` / `-hover` / `-pressed` / `on-<x>`; `.icon` tint = `currentColor`
- **Properties**: —
- **Notes**: A button's own `background` written inline gets derived hover/press shades (`size.hover-lighten` / `size.press-darken`) unless you set `:hover`/`:active` rules. Direction, alignment and padding are default rules, so app rules win. Title-bar caption buttons are `Caption`, not `Button`.

Example:

```css
.dg-button.flat { background: transparent; color: var(--color-on-surface); }
.dg-button.flat:hover { background: var(--color-hover); }
.dg-button:hover .icon { icon-color: var(--color-primary); }
.dg-button.danger { border-radius: 999px; }
```

## checkbox
<a id="checkbox"></a>

- **Selector**: component: row `.dg-checkbox-row` containing the box `.dg-checkbox.box`; primitive node kind: type `Checkbox` (class `.dg-checkbox` in the default sheet)
- **Parts**: `.box` (the square), `.indicator` (the check mark, also `.mark`), `.label`
- **States**: `:hover` `:active` `:checked` `:focus-visible` `:disabled` on `.dg-checkbox`; the mark follows: `.dg-checkbox .indicator:checked`
- **Default look**: fill `color.control`, border `color.border-strong`, radius `radius.sm`; hover border `color.primary`; checked fill `color.primary` + mark `color.on-primary`; disabled `color.disabled`
- **Properties**: —
- **Notes**: Box size = `size.indicator`, read when the node is created. The mark is text (✓): `color` / `font-size` apply to it.

Example:

```css
.dg-checkbox { border-radius: 6px; }
.dg-checkbox:checked { background: var(--color-success); border-color: var(--color-success); }
.dg-checkbox .indicator:checked { color: var(--color-on-success); }
```

## switch
<a id="switch"></a>

- **Selector**: component: row `.dg-control-row` containing the track `.dg-switch.track`
- **Parts**: `.track` (the pill), `.thumb` (the knob, also `.mark`), `.label`
- **States**: `:hover` `:checked` `:focus-visible` `:disabled` on `.dg-switch`; `.thumb.checked` when on
- **Default look**: off: `color.control` + `color.border-strong`; on: `color.primary`; thumb `color.on-surface` / `color.on-primary`
- **Properties**: —
- **Notes**: Thumb travel is a `margin-left` (0 / 20px) in the default sheet; changing track width means overriding `.dg-switch .thumb.checked { margin-left }` too.

Example:

```css
.dg-switch:checked { background: var(--color-success); border-color: var(--color-success); }
.dg-switch .thumb.checked { background: var(--color-on-success); }
```

## radio
<a id="radio"></a>

- **Selector**: component: row `.dg-control-row` containing `.dg-radio.box`; a group is `.dg-radio-group`
- **Parts**: `.box` (the ring), `.dot` (the centre dot, also `.mark`), `.label`
- **States**: `:hover` `:checked` `:focus-visible` `:disabled` on `.dg-radio`; `.dot.checked` when selected
- **Default look**: ring `color.control` + `color.border-strong`, selected ring `color.primary`, dot `color.primary`, fully round
- **Properties**: —
- **Notes**: Ring size = `size.indicator` (read at creation); dot size is a fixed 8px in the sheet.

Example:

```css
.dg-radio:checked { border-color: var(--color-success); }
.dg-radio .dot.checked { background: var(--color-success); }
```

## radio_group
<a id="radio-group"></a>

- **Selector**: class `.dg-radio-group`
- **Parts**: its items are radios (see radio)
- **States**: none of its own
- **Default look**: transparent column of radios
- **Properties**: Layout: `flex-direction`, `gap`, `padding` apply.
- **Notes**: Selection moves with the arrow keys; style the selected radio via `.dg-radio:checked`.

Example:

```css
.dg-radio-group { gap: 10px; }
```

## slider
<a id="slider"></a>

- **Selector**: type `Slider`; class `.dg-slider` (component)
- **Parts**: `.track`, `.fill` (the part before the thumb), `.thumb`
- **States**: parts mirror the owner's state: `Slider .thumb:hover` `:active` `:focus-visible` `:disabled`, `Slider .track:disabled`, `Slider .fill:disabled`
- **Default look**: track `color.border-strong`, fill and thumb `color.primary` (`-hover` / `-pressed`), thumb ring `color.control`, disabled `color.disabled` / `color.on-disabled`
- **Properties**: —
- **Notes**: Track thickness: `.track { height }` (the fill follows it, both stay centred in the slider's height). Thumb size: `.thumb { width; height }`. Unset = the tokens `size.slider-track` / `size.slider-thumb` (the thumb defaults to the slider's height). Set the slider's own `height` at least as tall as the thumb. Colours, radius and the thumb border are ordinary rules on the parts.

Example:

```css
.dg-slider .track { height: 6px; }
.dg-slider .thumb { width: 14px; height: 14px; }
Slider .fill { background: var(--color-success); }
Slider .thumb:hover { background: var(--color-success-hover); }
```

## progress
<a id="progress"></a>

- **Selector**: type `Progress`; class `.dg-progress` (component)
- **Parts**: `.track` (the capsule), `.fill` (the filled part / the indeterminate segment)
- **States**: `:disabled`
- **Default look**: track `color.border`, fill `color.primary`, fully rounded (`border-radius: 100px`)
- **Properties**: Thickness: `.track { height }` (the fill is 100% of the track). Radius and colours: `border-radius` / `background` on `.track` and `.fill`. Unset = the track fills the node's height, so set the `Progress` node's own `height` (default `size.slider-track`) to the thickness you want, or a smaller `.track` height inside a taller node.
- **Notes**: The parts are rebuilt on a theme switch; rules re-apply automatically.

Example:

```css
.dg-progress .track { height: 6px; background: var(--color-primary-subtle); }
.dg-progress .fill { background: var(--color-success); }
```

## text_field
<a id="text-field"></a>

- **Selector**: type `TextField`
- **Parts**: `.content`, `.placeholder`, `.selection`, `.underline` (IME composition), `.caret`
- **States**: `:hover` `:focus` `:disabled` on the field; `TextField .content:disabled`
- **Default look**: fill `color.control`, text `color.on-surface`, border `color.border-strong`, radius `radius.control`; focus border `color.primary`; selection `color.text-selection`; caret `color.primary`; placeholder `color.on-surface-muted`
- **Properties**: —
- **Notes**: The parts are painted by the style engine; `color` / `font-*` on the field style the text. Default height `size.control-height`. Password field: set the `mask_char` property (a code point, e.g. 8226) — every character is drawn as that glyph, copy/cut are disabled, caret/selection/IME keep working; `dg_node_get_text` still returns the real text. Use `TextField:focus-within`-style rules on a wrapper to highlight the whole input row.

Example:

```css
TextField { border-radius: 999px; padding-left: 12px; }
TextField:focus { border-color: var(--color-success); }
TextField .caret { background: var(--color-success); }
```

## text_area
<a id="text-area"></a>

- **Selector**: type `TextArea`
- **Parts**: `.content`, `.placeholder`, `.selection`, `.underline`, `.caret`, overlay scrollbars `.scrollbar` (`.vertical` / `.horizontal`) with `.thumb`
- **States**: as text_field; scrollbar thumb `:hover` / `:active`
- **Default look**: like TextField with `radius.md`
- **Properties**: —
- **Notes**: See scroll for scrollbar rules. Soft-wraps; clips overflow. Set `tab_inserts: 1` (property) to make a bare Tab insert a tab character; Shift+Tab / Ctrl+Tab still move focus.

Example:

```css
TextArea { padding: 8px; }
TextArea .selection { background: var(--color-primary-subtle); }
```

## scroll
<a id="scroll"></a>

- **Selector**: type `ScrollView`
- **Parts**: overlay scrollbars: track `.scrollbar` with `.vertical` or `.horizontal`, draggable `.thumb` (parts have type `Bar`)
- **States**: `.scrollbar:disabled`; `.scrollbar .thumb:hover` `:active` `:disabled`
- **Default look**: track `color.scrollbar-track`, thumb `color.scrollbar-thumb` / `-hover` / `-pressed`, pill-shaped
- **Properties**: —
- **Notes**: Bar thickness = `size.scrollbar` (read at creation). Since ABI 0.43 the bar's strip is reserved by default (property `scrollbar_gutter`, default true; a stable gutter on every axis that can scroll, nothing on an axis with `overflow: hidden`); `scrollbar_gutter: false` restores the old overlay. Lists, tables, trees and text areas do the same (rows / wrapped text stop short of the bar; `scrollbar_gutter: false` on a table / tree removes the strip). A stylesheet `padding` applies to every scroller (list, scroll, text area; table / tree pad their outer box) like web CSS: the bar sits inside the border, the padding inside the bar's strip. The same `.scrollbar` rules style lists, tables and text areas.

Example:

```css
.scrollbar .thumb { background: var(--color-primary-subtle); }
.scrollbar .thumb:hover { background: var(--color-primary); }
```

## splitter
<a id="splitter"></a>

- **Selector**: class `.dg-splitter`
- **Parts**: `.first.pane`, `.handle`, `.second.pane`
- **States**: `.handle:hover` `:active`
- **Default look**: no visual defaults beyond the handle's cursor; pane content is yours
- **Properties**: Style the divider with `.dg-splitter .handle { background: ...; }`.
- **Notes**: Put content into the panes (`dg_component_part(node, "first")`).

Example:

```css
.dg-splitter .handle { background: var(--color-border-strong); }
.dg-splitter .handle:hover { background: var(--color-primary); }
```

## list
<a id="list"></a>

- **Selector**: type `List`
- **Parts**: rows are built from your model by the native list control; cells you bind are ordinary boxes/labels you can give classes
- **States**: row hover / selected fills come from the theme (`color.hover`, `color.selected`); overlay `.scrollbar`
- **Default look**: rows `size.row-height`, selected fill `color.selected`
- **Properties**: The row root carries no CSS class in this version (row visuals are theme tokens); use classes on your own cell content, and `.scrollbar` rules for the bar. Parts: `row` is the part name for `dg_component_part`.
- **Notes**: Row height is read at creation (`size.row-height`).

Example:

```css
List { background: var(--color-surface); }
.cell-title { font-weight: 600; }
```

## tree
<a id="tree"></a>

- **Selector**: class `.dg-tree` (a list over a tree model)
- **Parts**: `.indent` (16px per level), `.chevron` (expand/collapse glyph) before the label; `row` part name
- **States**: `.chevron` colour/size via the default `.chevron` rule; row fills from the theme
- **Default look**: chevron `color.on-surface`, 12px, centred
- **Properties**: Rows follow list rules. `.chevron` is shared with menus (`.dg-menu-popup .chevron` overrides it there).
- **Notes**: Indent width is fixed (16px per level).

Example:

```css
.dg-tree .chevron { color: var(--color-on-surface-muted); }
```

## table
<a id="table"></a>

- **Selector**: type `ScrollView` for the table node; its class is yours (`dg_node_set_class`); the body list is `.body` (type `List`)
- **Parts**: `.body` (the body list), `.header` (header row), `.cell` (header cell; `.sortable` when sortable), `.resizer` (`.fixed` when not resizable), `.row` (body row; its cell boxes are plain `Box` children), overlay `.scrollbar`
- **States**: `.row:hover` `.row:selected`; `.header .cell.sortable:hover` / `:active`; `.resizer:hover` / `:active`
- **Default look**: header `color.surface-alt`, header text `color.on-surface` weight 600, resizer `color.border-strong` (hover `color.primary`), row hover `color.hover`, selected `color.selected`, 100 ms hover fade
- **Properties**: —
- **Notes**: The outer frame is drawn by the body list but is controlled from the table node: `border-width`, `border-color` and `border-radius` written on the table node (rule or property) land on it, so `.song-table { border-width: 0; }` or `border: none` removes the frame, `.song-table { border-color: ... }` recolours it. `.body` / `List` also accept them directly. Row height / header height come from the table spec at creation. Cell boxes are transparent so the row fill shows through.

Example:

```css
.song-table { border: none; }
.header { background: var(--color-surface-raised); }
.row:hover { background: var(--color-primary-subtle); }
.row:selected { background: var(--color-selected); }
```

## grid
<a id="grid"></a>

- **Selector**: class `.dg-grid` (virtual grid of equal cells)
- **Parts**: `.grid-row`, `.cell.grid-cell` (`.selected` when selected)
- **States**: `.grid-cell:hover`; selection via the `.selected` class
- **Default look**: cell hover `color.hover`, selected `color.selected`
- **Properties**: Cell width/height come from `min_cell_width` / `gap_cells` props, not CSS.
- **Notes**: Cell size is fixed by the component props.

Example:

```css
.grid-cell { border-radius: 8px; }
.grid-cell.selected { background: var(--color-primary-subtle); }
```

## tabs
<a id="tabs"></a>

- **Selector**: class `.dg-tabs`
- **Parts**: `.tab-bar`, `.tab` (`.selected` for the active one), `.label`, `.indicator`, `.panel`
- **States**: `.dg-tabs .tab:hover` `:focus`; selection via `.tab.selected`
- **Default look**: bar `color.surface-alt`, tab text `color.on-surface-muted` (selected `color.on-surface`), indicator `color.primary` on the selected tab, 100 ms hover fade
- **Properties**: Tab height = `size.tab-height` (read at creation).
- **Notes**: Panels are children of the tabs node, not popups.

Example:

```css
.dg-tabs .tab.selected .indicator { background: var(--color-success); }
.dg-tabs .tab:hover { background: var(--color-primary-subtle); }
```

## dropdown
<a id="dropdown"></a>

- **Selector**: class `.dg-dropdown`; its popup list is `.dg-popup.dg-menu-popup`
- **Parts**: closed box: `.field` (selected text), `.arrow`; popup: `.item` (`.current` = selected, `.disabled`) with `.label`
- **States**: `.dg-dropdown:hover` `:focus` `:disabled`; popup `.item:hover` `:focus` `:active`
- **Default look**: box `color.control` + `color.border-strong`, focus border `color.primary`; items `color.hover` / `color.pressed`, current `color.selected`
- **Properties**: —
- **Notes**: The list lives in the popup layer: page-level selectors such as `.page .item` do NOT reach it; write `.dg-menu-popup .item` (see top section).

Example:

```css
.dg-dropdown { border-radius: 999px; }
.dg-dropdown .arrow { color: var(--color-primary); }
.dg-menu-popup .item.current { background: var(--color-primary-subtle); }
```

## menu
<a id="menu"></a>

- **Selector**: class `.dg-menu` (host node, no visuals); the popup is `.dg-popup.dg-menu-popup`
- **Parts**: popup: `.item` (`.disabled`) with `.label`, `.shortcut`, `.chevron` (submenu), `.sep`
- **States**: `.item:hover` `:focus` `:active`
- **Default look**: popup `color.surface`, border `color.border-strong`, shadow with `color.scrim`; item hover `color.hover`, active `color.pressed`; shortcut/chevron `color.on-surface-muted`; separator `color.border-strong`
- **Properties**: Popup layer: see the top section. Item height = `size.menu-item-height`.
- **Notes**: Item height is read at creation.

Example:

```css
.dg-menu-popup { border-radius: 10px; }
.dg-menu-popup .item:hover { background: var(--color-primary-subtle); }
.dg-menu-popup .shortcut { color: var(--color-on-surface-muted); }
```

## menubar
<a id="menubar"></a>

- **Selector**: class `.dg-menubar`
- **Parts**: `.bar-item` (`.disabled`) with `.label`; the dropdown menus are `.dg-menu-popup`
- **States**: `.bar-item:hover` `:focus` `:active`
- **Default look**: bar `color.surface-alt`, text `color.on-surface`, item hover `color.hover`, active `color.pressed`, radius `radius.sm`
- **Properties**: Bar height = `size.menu-item-height`.
- **Notes**: Item height read at creation.

Example:

```css
.dg-menubar { background: var(--color-surface); }
.dg-menubar .bar-item:hover { background: var(--color-primary-subtle); }
```

## popup
<a id="popup"></a>

- **Selector**: class `.dg-popup` (every popup-layer surface: menus, tooltips, dialogs, plain popups)
- **Parts**: `.dg-popup-backdrop` (the modal scrim behind a dialog/modal popup)
- **States**: none of its own
- **Default look**: fill `color.surface`, text `color.on-surface`, border `color.border-strong`, radius `radius.md`, shadow `color.scrim`; backdrop `color.scrim`
- **Properties**: Popups live in the window's popup layer, a separate overlay tree next to your page root: write `.dg-popup ...` rules, not `.page .x`. `color.surface-overlay` is available as a translucent popup surface (not applied by default).
- **Notes**: Popup geometry (anchor, placement) is not CSS.

Example:

```css
.dg-popup { background: var(--color-surface-overlay); border-radius: 12px; }
.dg-popup-backdrop { background: var(--color-scrim); }
```

## tooltip
<a id="tooltip"></a>

- **Selector**: class `.dg-tooltip-host` (host node); the bubble is `.dg-popup.dg-tooltip`
- **Parts**: `.text`
- **States**: none
- **Default look**: fill `color.surface-alt`, text `color.on-surface`, 12px
- **Properties**: Popup layer rules apply. A node's own tooltip text prop creates one.
- **Notes**: Show delay is a prop, not CSS.

Example:

```css
.dg-tooltip { background: var(--color-surface-raised); font-size: 13px; }
```

## dialog
<a id="dialog"></a>

- **Selector**: class `.dg-dialog-host` (host node); the dialog is `.dg-popup.dg-dialog`
- **Parts**: `.title`, `.body` (with `.text` for body text), `.buttons` (holds `.dg-button` buttons), `.dg-popup-backdrop`
- **States**: buttons use the Button states
- **Default look**: title 16px / weight 600 `color.on-surface`, body `color.on-surface`, left aligned
- **Properties**: Modal, centred; popup layer rules apply.
- **Notes**: Button order/keys are API, not CSS.

Example:

```css
.dg-dialog .title { color: var(--color-primary); }
.dg-dialog .buttons .dg-button { border-radius: 999px; }
```

## titlebar
<a id="titlebar"></a>

- **Selector**: component `titlebar` (part `slot`); caption buttons are type `Caption` (`.dg-caption-close` for close)
- **Parts**: `slot` (content area); caption buttons `Caption` ×3
- **States**: `Caption:hover` `Caption:active`; `Caption.dg-caption-close:hover`
- **Default look**: transparent; hover `color.caption-hover`, pressed `color.caption-pressed`, close hover `color.caption-close-hover`
- **Properties**: App rules on `Button` do not match caption buttons; use `Caption`. Height `size.titlebar-height`, width `size.caption-width` (read at creation).
- **Notes**: Only for borderless windows (`dg_titlebar_create`).

Example:

```css
Caption:hover { background: var(--color-primary-subtle); }
Caption.dg-caption-close:hover { background: var(--color-danger); }
```

## stack
<a id="stack"></a>

- **Selector**: component `stack`: a `Box` with class `.dg-stack` (`direction: stack`)
- **Parts**: none (its children overlap)
- **States**: none of its own
- **Default look**: filled with the opaque `color.surface`, no border (set `background: transparent` to see what is behind it)
- **Properties**: All box properties apply. `justify` places explicitly sized children horizontally and `align` vertically (`start|center|end`, via props). Children are layout-only (no stack-specific CSS): give them classes as usual.
- **Notes**: A stack and its plain boxes are transparent by default (since v0.6.0), so layered children show the backdrop without extra rules; give a layer an explicit `background` if it should hide what is below. A child without explicit width/height fills the stack's content box (so a blurred cover image needs no size); percentages resolve against the content box; later children paint on top and are hit-tested first; an auto-sized stack is as large as its largest sized child, and a percent child asks for that share of the offered room (it does not collapse the stack). For a page-filling stack give it `width: 100%` / `height: 100%` or `grow`. See the layout guide.

Example:

```css
.dg-stack { border-radius: 12px; background: var(--color-surface-alt); }
.cover { image-blur: 24px; opacity: 0.55; }
```

## lazy
<a id="lazy"></a>

- **Selector**: type: a plain `Box` container (no class)
- **Parts**: rows are built by your provider callback; give your row roots classes
- **States**: whatever your row roots are (`:hover` needs `dg_node_set_behaviors`)
- **Default look**: none
- **Properties**: Style rows through your own classes, e.g. `.row` (the default sheet already fades `.row` / `.tab` backgrounds 100 ms).
- **Notes**: Row types are recycled: do not rely on per-instance inline state.

Example:

```css
.row:hover { background: var(--color-hover); }
```
