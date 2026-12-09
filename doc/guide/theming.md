# Theming and Styling

[中文](theming.zh-CN.md)

## Tokens

A theme is a token → value table, in three kinds: color (light / dark variants), integer and string (both variant-independent, in `base`). String tokens (`font.family`, `font.family-mono`, ABI 0.45) are font-family lists used as `font-family: var(--font-family)` in a stylesheet; they switch with the theme and are read with `dg_app_get_token_string`. The full list (colors `color.surface`, `color.primary`, `color.focus-ring`, `color.disabled`, `color.scrollbar-*`, `color.scrim`…; size/radius/spacing `size.control-height`, `radius.control`, `space.md`…) is in [theme-tokens.generated.md](../reference/theme-tokens.generated.md). Token ids are append-only and never reused, so `DG_TOKEN_*` constants can be hard-coded.

Widget colors, sizes and radii all come from tokens; properties you write on a node always take priority over the theme. Node properties can also be bound to a token: use the `DG_VALUE_TOKEN` type of `dg_value` (`bits` = token id), and it updates automatically on theme switch.

The built-in theme is Fluent 2 (light/dark). The presets `fluent2`, `material3`, `ant`, `shadcn` are in `share/drawgui/themes/<name>/theme.json` of the release package, and can also be loaded from a resource pack.

### Semantic colours and translucency

Besides `color.primary`, a theme defines four status families — `success`, `warning`, `danger`, `info` — each with `color.<x>` (solid), `color.on-<x>` (text on the solid), `color.<x>-hover`, `color.<x>-pressed` and `color.<x>-subtle` (a translucent tint for badges / banners / row backgrounds). `color.primary-subtle` / `color.on-primary-subtle` give the same tinted look for the primary colour (e.g. a "now playing" row), and `color.surface-raised` / `color.surface-overlay` are the elevated surfaces (cards; popups, slightly translucent). The existing `color.scrim`, `color.hover`, `color.pressed` and `color.selected` stay the modal backdrop and neutral state overlays.

Colour values are `#RRGGBB` or `#RRGGBBAA`; a colour with alpha composites over whatever is beneath it. Built-in Buttons take the classes `success` / `warning` / `danger` / `info` (`dg_node_set_class(btn, "danger")`). Apps reference the tokens in their own stylesheet:

```css
.playing { background: var(--color-primary-subtle); color: var(--color-on-primary-subtle); }
.badge-error { background: var(--color-danger-subtle); color: var(--color-danger); }
```

### Gradients and image blur

`background: linear-gradient(<angle>|to <side>, <color> [<pct>], ...)` (also `background-image`, `none` clears) paints over `background_color`, clipped by `border-radius`. Angles follow CSS (`0deg` = to top, `90deg` = to right); stop colours may be literals (alpha allowed) or `var(--color-x)`, so they follow theme switches. `image-blur: <px>` blurs the node's bitmap (Gaussian sigma, 0..100; edges replicate and the result is clipped to the node, so a cover image larger than its box makes a clean backdrop).

```css
.hero { background: linear-gradient(135deg, var(--color-primary) 0%, var(--color-primary-subtle) 100%); border-radius: 12px; }
.backdrop { image-blur: 24px; }
```

From code: `dg_node_set_gradient(node, DG_PROP_BACKGROUND_GRADIENT, angle_deg, offsets, colors, count)` (render angle: 0 = left to right, 90 = top to bottom; count 0 clears), JS `node.set("background_gradient", { angle: 90, stops: [[0, "#ff0000"], [1, "#0000ff"]] })`, and `DG_PROP_IMAGE_BLUR` / `node.set("image_blur", 12)`. A node write beats the stylesheet. Not supported: backdrop (frosted-glass) blur, radial gradients, transform.

## Loading and switching

```c
dg_theme_err err = { .size = sizeof err };
dg_theme_t* t = dg_theme_load_pack(app, "material3", &err);   // a theme in a resource pack
// or dg_theme_load_dir(app, dir, &err) / dg_theme_load_memory(app, json, len, base_dir, &err)
dg_theme_set_variant(t, "dark");
dg_app_set_theme(app, t);                                       // re-applies to all windows immediately
dg_theme_override(t, DG_TOKEN_COLOR_PRIMARY, &value);            // override a single token in place
dg_app_set_tokens(app, "{...}", len);                           // app-level override: default < theme < app, kept across set_theme, accumulates over calls
```

Hot reload: `load_dir`/`load_memory` again, then `dg_app_set_theme`. Size tokens are read when a widget is created, so set the theme before building the UI; switching integer tokens relayouts, color tokens do not. Popups are not repainted on switch (see [popups.md](popups.md)).

### Loading from files, embedded packs and the data dir

`dg_app_load_stylesheet_file(app, location, layer)` and `dg_app_set_tokens_file(app, location)` (JS: `ui.loadStyleFile`, `ui.setTokensFile`) take a **location** instead of text. It resolves like `dg_res_read`: a pack-relative path (`"style/user.css"`) through the mounted packs by priority and then the builtin pack — which covers the pack embedded in the exe (`dgjs_mount_embedded_pack`, `dg_res_mount_memory`), a `.dgpack` and a directory mounted with `dg_res_mount_dir` — and otherwise the string is read as a file-system path (absolute, or relative to the working directory). Limits: 1 MiB per file; pack paths are checked like any pack read. Results: `DG_ERR_NOT_FOUND` for a missing file, `DG_ERR_INVALID_ARGUMENT` for an over-size file or a bad document / dropped rule (valid rules still apply). `dg_res_exists(app, location)` (`ui.resExists`) is the cheap check for optional files. A whole theme still loads through `dg_theme_load_dir` / `dg_theme_load_pack`.

Precedence is unchanged: stylesheet layers default < theme < app (load order decides inside a layer), tokens default < theme < app, and repeated loads accumulate, so **load the embedded defaults first, then the user files** and the later one wins:

```js
for (const loc of ["style/default.css", "user.css"]) if (ui.resExists(app, loc)) ui.loadStyleFile(app, loc);
if (ui.resExists(app, "user.json")) ui.setTokensFile(app, "user.json");
```

Hot reload: `dg_app_clear_stylesheets(app, layer)` (the built-in default sheet stays) and `dg_app_clear_tokens(app)` drop what the app loaded; load the files again. Example: `examples/10_user_files`.

### Themes as a `theme.json` + `user.css` pair

`dg_app_apply_theme_pair(app, "<location>")` (JS `ui.applyThemePair`) applies `<location>/theme.json` (tokens, merged over the base theme like `dg_app_set_tokens`) and the optional `<location>/user.css` (loaded into the `THEME` layer, so the app's own `APP`-layer sheets still win). Either file may be missing (`DG_ERR_NOT_FOUND`, nothing changed, only when both are). Calling it again **replaces** the previous pair: the app token override and the THEME-layer sheets are dropped first, then all windows restyle live (size tokens relayout) — the way to switch themes at runtime. `<location>` is resolved per file like `dg_app_load_stylesheet_file` (embedded/mounted pack path, else file system). The primitives are `dg_app_clear_tokens` / `dg_app_clear_stylesheets`.

The token override path (`dg_app_set_tokens`, `…_file`, the pair's `theme.json`) is lenient: `base` and `variants` may be omitted and `variants` may hold only `light` or only `dark` (a missing part means no override). Full themes (`dg_theme_load_*`) still require both variants.

### Icon colour

`icon-color: <color>` (alias of `image-tint`; literal with alpha, `var(--color-x)` or `currentColor`) tints an `icon` / `image` node and animates in a `transition`. A button's icon is its `.icon` part: `.dg-button .icon { icon-color: var(--color-primary); }` (default `currentColor`, i.e. the button text colour). Follow a state of the button with an ancestor-state selector: `.dg-button:hover .icon { icon-color: var(--color-primary); }` (also `:checked`, `:active`, `:focus`, `:selected`). Menu / tab / dropdown items have no icons in this version. `font-family` is also settable from stylesheets (first family; falls back to the app's registered fonts).

### Window background and reading tokens

A window whose `background_argb` is 0 (the JS default) is cleared with the active theme's `color.surface` before the first frame, so there is no flash of a default colour; pass `DG_WINDOW_FLAG_NO_THEME_BACKGROUND` (or an explicit colour) to opt out. `dg_app_get_token_color(app, token_id, &argb)` returns the resolved colour of any colour token for the active theme, variant and app overrides (`DG_ERR_NOT_FOUND` for an unknown token), e.g. to colour app chrome.

## External theme packs

A theme directory or zip is treated as untrusted input: after path normalization it must not fall outside the pack (including via symlink detours), `theme.json` ≤ 1 MiB, a single resource ≤ 4 MiB, at most 256 resources and 32 MiB in total. Theme resources support bitmaps only; SVG is not parsed. An unknown token name or a type mismatch makes loading fail rather than being skipped silently. The failure reason is in `dg_theme_err` and `dg_last_error()`.

## Stylesheets

Nodes have classes and parts. `dg_node_set_class` / `add_class` / `remove_class` set classes; `dg_app_load_stylesheet(app, css, layer)` loads styles (layers: `DG_STYLE_LAYER_DEFAULT` < `THEME` < `APP`); the selector subset supports kind classes, `.part`, `:hover` / `:active` / `:disabled` / `:checked` / `:selected` / `:focus` / `:focus-visible` (focus not gained by a pointer press). Scrollbars: `.scrollbar`, `.scrollbar .thumb`. JS: `ui.loadStyle(app, css, layer)`; to write a property per state use `ui.setProp(node, name, v, "hover")` (`dg_node_set_prop_state`). Selectors may carry a state on an ancestor (`.row:hover .title`). The complete list of supported selectors, properties and values — and what is not supported — is the [stylesheet reference](../reference/stylesheet.md); what each built-in component exposes (classes, parts, states) is in the [component styling reference](../reference/components-styling.md). Example: `examples/07_custom`.

## Window appearance

- Borderless window: `dg_window_opts.flags = DG_WINDOW_FLAG_BORDERLESS`. Write `window_drag` on a node to make its empty areas drag the window; `ui.titlebar(parent, {text})` (`dg_titlebar_create`) provides a built-in title bar with icon, title, custom button slots (`dg_titlebar_slot`) and minimize/maximize/close. The window has a 1 px `color.window-border` outline.
- Button icon: `dg_node_set_icon(button, image_id)`, follows the text color, size from `size.icon`; give an icon-only button a width and a tooltip.
- Icons for menu/tab/dropdown items: `dg_node_set_item_icon`, `dg_app_set_command_icon`.

Example: `examples/03_gallery` (four presets, light/dark switching).
