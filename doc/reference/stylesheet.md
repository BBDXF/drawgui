# Stylesheet reference

[中文](stylesheet.zh-CN.md)

The exact CSS subset drawgui's stylesheet engine accepts (`dg_app_load_stylesheet*`, theme `user.css`, the built-in default sheet). Anything not listed here is not supported: a rule with an unknown property or selector is skipped, the rest still applies, and the load returns `DG_ERR_INVALID_ARGUMENT` (`dg_last_error()` names the first problem). `tools/check_consistency.py` fails if a property the parser accepts is missing from the property table below.

## Selectors

| Form | Example | Notes |
|---|---|---|
| type | `Button`, `Box`, `TextField` | the node's kind name |
| class | `.card`, `.dg-button` | `dg_node_set_class` / `add_class`; built-in components expose `.dg-<kind>` |
| part | `.icon`, `.thumb`, `.label` | composed children of a component are ordinary classes on its parts |
| name | `#title` | |
| universal | `*` | |
| compound | `Button.toggle#ok` | type + classes + name |
| descendant | `.row .title` | |
| child | `.row > .title` | |
| state | `:hover` `:active` `:focus` `:focus-visible` `:focus-within` `:checked` `:selected` `:disabled` | one pseudo per compound; `:focus-within` = the node or a descendant has focus (tracked only while a rule uses it) |
| ancestor state | `.btn:hover .icon`, `.row:checked .x` | the pseudo on any non-last compound is matched against that ancestor's own state (`:hover :active :focus :focus-visible :focus-within :checked :selected`; not `:disabled`); only descendants some such rule can select are re-resolved when it changes |

A trailing pseudo (last compound) chooses the target **state slot** of the declared properties; when the state is off the normal value applies. Priority when several are on: disabled > active > hover > focus > focus-visible > focus-within > selected > checked > normal. Not supported: attribute selectors, `+`/`~`, `:not()`, `:first-child`..., pseudo-elements (`::before`), two pseudos on one compound (`:checked:hover`), `@media`/`@import`/other at-rules.

## Cascade

Layers, low to high: `DG_STYLE_LAYER_DEFAULT` (built-in sheet) < `THEME` (a theme's `user.css`) < `APP`. A higher layer wins regardless of specificity or order. Inside a layer: specificity (ids, then classes + pseudos incl. ancestor pseudos, then types), then source order. Values written on a node (`dg_node_set_prop`, JS `set`) beat every sheet in their slot; per-state inline writes use `dg_node_set_prop_state`. Text properties (`color`, `font-*`, `text-align`) inherit.

## Values

- Lengths/numbers: `12`, `12px`, `50%` (only for width/height/min/max), `auto` (same set); no `em`/`rem`/`vw`/`calc()`.
- Colours: `#RGB`, `#RRGGBB`, `#RRGGBBAA`, `rgb()` / `rgba()`, `transparent`, `white`, `black`, `currentColor` (colour properties), `var(--color-<token>)` — the first dash after `--` is the token's dot (`--color-primary-hover` = `color.primary-hover`). Alpha composites over what is beneath.
- Integer tokens: `var(--radius-md)`, `var(--size-border-width)`, `var(--space-icon-gap)` … in any length/number property. (No new layout/size token families are added; see "Not supported".)
- Token references re-resolve on theme / variant switches.

## Properties

| Property | Values |
|---|---|
| `background` | colour, or `linear-gradient(...)` (sets the gradient layer) |
| `background-color` | colour |
| `background-image` | `linear-gradient(<angle>\|to <side>[ <side>], <colour> [<pct>], ...)` or `none`; CSS angles (`0deg` = up, `90deg` = right); stops accept alpha and `var(--color-x)`; 2..32 stops; clipped by `border-radius`, `background-color` stays underneath |
| `color` | colour (inherited) |
| `icon-color` | colour or `currentColor`; tints icon / image nodes (alias of `image-tint`) |
| `image-tint` | colour or `currentColor` |
| `image-blur` | px, 0..100: Gaussian blur of a bitmap, clipped to the node |
| `border-color` | colour |
| `border-width` | 1-4 lengths (top right bottom left) |
| `border` | `<width> solid <colour>` or `none` |
| `border-radius` | 1-4 lengths |
| `box-shadow` | `<x> <y> [<blur> [<spread>]] <colour>` (or `var(--color-x)`), or `none` |
| `opacity` | 0..1 |
| `width` `height` `min-width` `max-width` `min-height` `max-height` | px, %, auto |
| `padding` `margin` | 1-4 lengths |
| `padding-left` `padding-right` `padding-top` `padding-bottom` `margin-left` `margin-right` `margin-top` `margin-bottom` | px |
| `gap` | px |
| `flex-grow` `flex-shrink` `flex-basis` | number / px (`flex-grow` accepts decimals such as `1.5`, 0..1000) |
| `flex-direction` | `row` `column` `row-reverse` `column-reverse` (plain rows/columns; `stack` is a node property, not CSS) |
| `justify-content` | `flex-start` `flex-end` `center` `space-between` `space-around` `space-evenly` (+ `start` `end`) |
| `align-items` | `flex-start` `flex-end` `center` `stretch` `baseline` (+ `start` `end`) |
| `align-self` | `auto` `flex-start` `flex-end` `center` `stretch` |
| `display` | `none` hides; any other value shows |
| `cursor` | `auto` `default` `pointer` `text` `not-allowed` |
| `font-size` | px |
| `font-weight` | number, `normal`, `bold` |
| `font-family` | candidate list (`"Inter", system-ui`: the first installed family wins, one warning if none) or `var(--font-family)` / `var(--font-family-mono)`; falls back to the default font |
| `text-align` | `left` `start` `center` `right` `end` |
| `text-overflow` | `clip` `ellipsis` |
| `word-break` | `normal` `break-all` |
| `transition` | `<prop> <time> [<ease>]`, comma-separated, or `none` |

`transition` properties: `background` / `background-color`, `color`, `border-color`, `icon-color` / `image-tint`, `opacity`, `width`, `height`, `gap`, `font-size`, `padding`, `margin`, `border-width`, `border-radius`; time `ms` or `s`; ease `linear` `ease-in` `ease-out` `ease` `ease-in-out`. A property animates only if its current value can be read back (see [animation](../guide/animation.md)); others jump.

## Not supported

`@media`, `@import`, `@font-face`, `calc()`/`min()`/`max()`, `!important`, custom properties other than the token form `var(--token)`, pseudo-elements, attribute selectors, `:not()`, multiple backgrounds, radial/conic gradients, `transform`, backdrop (frosted-glass) blur, window transparency, new size/layout token families. See [limitations](../limitations.md).

See also: [component styling reference](components-styling.md) (selectors, parts and states of every built-in component), [theming guide](../guide/theming.md), [theme tokens](theme-tokens.generated.md), [properties](properties.md).
