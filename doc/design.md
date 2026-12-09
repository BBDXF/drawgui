# drawgui design

[中文](design.zh-CN.md)

Current architecture only. Reference for the API is `doc/reference/`; guides are in `doc/guide/`.
The source of truth for the C ABI is `abi/drawgui.def.toml` (generated header, lock, `.d.ts`, QuickJS binding);
properties live in `props/drawgui.props.toml`.

## 1. Goals and hard constraints

- A cross-platform retained-mode UI toolkit: C++20 core, Skia (libskia2) rendering, a **flat C ABI** (`dg_*`),
  and a generated QuickJS binding (`drawgui.js`) for scripting.
- Constraints inherited from stonegui: one source of truth per generated table (props, shortcuts, ABI) with
  append-only id locks; no per-node hash tables for props; no exceptions across the ABI; UTF-8 only at the
  boundary; ids never reused; CI gates are smoke tests (see `doc/contributing.md`).
- CPU raster is test infrastructure (golden images), not a fallback for users; GPU backend selected per platform.
- Platform specifics (window, input, clipboard, IME, DPI) sit behind a platform layer; one process may own many
  windows (`dg_app` owns N `dg_window`s, each with its own tree, popup layer and event queue).

## 2. Architecture

```
app / JS  ──►  C ABI (src/abi: handles, dg_value, errors)
                 │
              runtime (src/app: dg::App / dg::Window, components/*.cpp, behaviours, default stylesheet)
                 │
   style engine (src/style) · layout (src/layout) · render tree + paint (src/render) · input/focus
                 │
              platform (window, events, IME) + graphics (Skia)
```

- `src/abi` is a thin shell: handle arena + validation, `dg_value` ↔ `dg::PropValue`, `dg::Event` ↔ `dg_event`,
  `dg::Status` ↔ `DG_ERR_*`. Behaviour belongs in `src/app`. `src/app` never includes `drawgui.h`
  (`app.no_c_abi` test).
- Rendering is on demand: an event or animation marks damage; the pump runs style flush → layout → paint →
  present. Invalidation has three escalating levels (paint, layout, restyle). Props are stored in compact
  per-node arrays, not hash tables.
- Threading: all calls on the UI thread; `dg_wake` is the only cross-thread entry.
- ABI exceptions never cross the boundary; failures return negative `DG_ERR_*` and `dg_last_error()` text.
  Handles carry a generation; a stale handle yields `DG_ERR_INVALID_HANDLE`.

## 3. Component model and uniform API

### 3.1 Layers
1. **Primitives**: box, text, image, icon, scroll, lazy, text_field, text_area.
2. **Built-ins**: C++ classes that compose primitives + behaviours + a default stylesheet (button, checkbox,
   radio, switch, slider, progress, dropdown, tabs, menu/menubar, popup, tooltip, dialog, list, table, tree,
   grid, titlebar, splitter). Built-ins may instantiate each other (Dropdown → popup → list).
3. **Interface**: one uniform API; no per-type functions.

Behaviours (pressable, toggle, selectable, draggable, focusable, text-editable, scrollable, popup-anchor)
attach to nodes, feed state bits (`:hover :active :focus :checked :selected :disabled`) and emit events;
they never paint. Look comes from the stylesheet.

### 3.2 API
```c
dg_node dg_create(dg_node parent, int kind, const char* name, const dg_prop_kv* init, int n);
int dg_set_prop(dg_node, int prop, dg_value v);     // tagged int/float/bool/str/color/ptr
int dg_get_prop(dg_node, int prop, dg_value* out);
int dg_call(dg_node, int method, const dg_value* args, int n, dg_value* ret);
int dg_on(dg_node, int event_kind, cb, ud);          // or the polled event queue
int dg_set_provider(dg_node, const dg_provider*);    // data providers
int dg_model_attach(...) / dg_set_items / dg_set_columns  // models, see §6
int dg_component_info(int kind, dg_component_desc* out); // name, props[], events[], methods[], parts[]
int dg_register_component(const dg_component_def*, int* out_kind);
```
- A kind is addressed by enum or registered name (`kind == DG_COMPONENT_BY_NAME` looks `name` up; built-ins
  are registered the same way). App components get ids ≥ `DG_COMPONENT_USER_BASE`.
- Methods use global ids (`FOCUS, SCROLL_TO, OPEN, CLOSE, TOGGLE, SELECT, CLEAR, REFRESH, SORT_BY, EXPAND,
  COLLAPSE, ADD_ITEM, REMOVE_ITEM, GET_VALUE`); unsupported → `DG_ERR_UNSUPPORTED`. `dg_call` adds zero
  functions per component and is introspectable via `component_info`.
- Props have global ids; each component declares a subset. Common: ID, CLASS, NAME, TEXT, VALUE, CHECKED,
  DISABLED, VISIBLE, TOOLTIP, plus layout/style props. Collections add ITEMS, COUNT, SELECTED, SORT_*,
  EXPANDED_KEYS; overlays add OPEN, PLACEMENT, OFFSET, ANCHOR, MODAL, DISMISS.
- Events share one struct (`node, kind, key, index, prop, value, x, y, mods`). Kinds: CHANGE, ACTIVATE,
  SELECT, TOGGLE, OPEN, CLOSE (with reason), SORT, RESIZE, SCROLL, FOCUS, BLUR, raw pointer/key.
- Parts (`.thumb`, `.row`, `.cell`, ...) are the styling hooks each component documents via `component_info`.
- JS: `ui.create("table", {...})` / `ui.table(...)`, generated from the same registry.
- Lazy rows: a row root's `DG_EVENT_ROW_RELEASED` lets JS drop per-row state; recycled slots get a new handle
  generation.

## 4. Style layer

A CSS subset layered over the existing prop store (`DG_PROP_*`); storage and layout are unchanged.
The stylesheet resolves selectors and writes computed values into the prop store; values a node sets itself
(`dg_set_prop`) are **inline** and win.

- **Selectors**: type, `.class`, `#name`, descendant, child, comma lists. At most one trailing pseudo-class
  (`:hover :active :focus :checked :selected :disabled`), which selects the **state slot of the target node
  only**. Compound pseudos and pseudos on ancestors are parse errors; to style a cell of a selected row,
  style `.cell:selected` (state propagates down to row descendants).
- **Sparse state slots**: each (node, prop) holds slots per state; a state change re-picks a slot with no rule
  matching. Priority: `disabled > active > hover > focus > focus-visible > selected > checked > normal`; unset falls back to
  normal. Only class/name/sheet/theme changes re-match rules. Caller colours get hover/press shades derived
  from tokens `size.hover-lighten` / `size.press-darken`.
- **Cascade** per slot: layer (default < theme < app), then specificity, then source order; inline beats the
  sheet. Layers: `dg_app_load_stylesheet(app, css, DG_STYLE_LAYER_*)`.
- **Warnings**: unknown properties/selectors and parse errors are reported through the style warning handler
  (line + message) rather than silently ignored; the rule is skipped.
- Inheritance: text props only (`color`, `font-*`, `text-align`, `line-height`).
- `var(--color-primary)` = token `color.primary` (first dash → dot), re-resolved live on theme change.
- Properties: background, color, border(-color/-width), border-radius, padding, margin, gap, font-*,
  opacity, box-shadow, width/height/min/max, flex-*, align/justify, text-align, cursor, display:none,
  transform, `transition:`. Not supported: `@media`, `calc()`, attribute selectors, `!important`,
  `::before/::after`.
- Cost (Release, 5k nodes, 229 rules): hover restyle ≈ 1 µs/transition; full restyle ≈ 3.4 ms; theme switch
  ≈ 5 ms. `flush()` runs once per pump before layout.

### Themes
- A theme is **tokens only** (JSON: `schema_version`, `base`, `variants.light/dark`; colours, sizes, fonts,
  radii, durations). Control looks live in the default stylesheet and reference tokens; themes never carry
  rules. The schema is a contract; values are data (append-only token names).
- Tiers: default < theme < app. `dg_app_set_theme` swaps the theme and re-resolves every window;
  `dg_app_set_tokens(app, json, len)` merges a token document over the active theme, persists across
  `set_theme`, accumulates, and repaints. Theme packages are loaded from a directory or memory and hot-reload
  by loading again and calling `dg_app_set_theme`. Alpha is allowed in token colours; system dark/light
  can be followed.

## 5. Layout, text and overflow

- Own layout engine (not Yoga/Taffy): constraints go down, sizes go up, parent positions. Modes: stack
  (absolute), flex (row/column, grow/shrink/basis, wrap, gap, align/justify) and wrap. Unbounded
  constraints are diagnosed with an error naming the node, not silently clamped. Units are logical px
  scaled by DPI.
- Sizes are `auto` / px / percent / flex. A measured (text) child resolves in order: intrinsic measurement,
  then flex/percent allocation from a tight constraint, then `min_*/max_*` clamp; measurement only applies
  to `auto` axes.
- Auto width = max-content + padding (wrapping text is bounded by the room, never narrower than its longest
  word unless `max_width` forces it); auto height = text laid out at the final width.
- Overflow: `kClip` clips paint, hit-testing and damage to the node's border box. Scroll views set per-axis
  `overflow_x/y` (`hidden|auto|scroll`); a scrolling axis is laid out unbounded.
- Text defaults: `text-overflow: ellipsis` for single-line text in button, tab, menu item, dropdown field,
  table cell, list row (apps may use `clip`); a hovered ellipsized node shows its full text as a tooltip
  unless it has one. Non-wrapping overflow starts at the left edge and is clipped. CJK breaks between
  characters with kinsoku; `word-break: break-all` is available.
- Text is UTF-8 only; indices at the ABI are byte offsets; invalid UTF-8 is replaced. Display text is cheap
  (Skia paragraph); editing is limited to text_field/text_area.
- Paint caching: direct draw or SkPicture per subtree by default (≈ same speed as bitmaps, ~100× less memory);
  bitmap layers only for small static (≤ ~2 MB @1x) or expensive (blur/shadow/filter/opacity group) subtrees.
  `cache: auto|none|bitmap` is a hint.

## 6. Collections

- One **lazy container** underlies LIST, TABLE, TREE and GRID: `count`, stable `key(i)`, `bind(i, col, cell)`
  from a synchronous provider (or a built-in model/`ITEMS`). Only the visible window plus margin is
  instantiated; nodes recycle; variable heights use estimate + measure with prefix sums; scrolling is
  key-anchored. A provider that touches a node outside its row is refused; re-entrant calls return
  `DG_ERR_REENTRANT`. Providers avoid stale (unbound) frames during fast scrolling.
- Models: `dg_set_items` (`key<TAB>text` lines), `dg_model_attach` (flat or tree), `dg_set_columns`. Models can
  sort themselves (`SORT_BY`).
- **Selection**: single or multi (ctrl/shift ranges) for LIST and TABLE. For collections, `SELECTED` is the
  **row index** (settable, kept across insert/remove/move for keyed lists); dropdown/tabs select by key.
  `SELECT` events carry index and key.
- **Sorting**: `dg_call(table, SORT_BY, column, ascending)`; `sort_by(-1)` clears the sort (restores model
  order). Header click sorts; a SORT event is queued.
- Table = scroll(h) + sticky header + lazy body with resizable columns (`RESIZE`, `SET_COLUMN_WIDTH`).
  Tree = flattened lazy list with indent/chevron, `EXPAND/COLLAPSE`.
- Row state: row roots and descendants carry `:hover`, `:selected`, `:focus` bits; the app sets classes in its
  bind callback. Focus: the container is the Tab stop, arrows move the row, Enter/Space activates; controls
  inside rows are mouse-only.
- `scroll_to`, `scroll_to_row(row, align)`, visible range and scroll offset are available on lists/tables.

## 7. Scrolling

- Scroll views (`SCROLL_VIEW`, list, table body) clip one content node; the wheel, drag and keyboard scroll it.
  Axes: vertical, horizontal or `DG_SCROLL_AXIS_BOTH`; per-axis `overflow_x/y`.
- Scroll bars are **overlay** parts styled by `.scrollbar` / `.thumb` rules; since ABI 0.43 `scrollbar_gutter` (default true) reserves their `size.scrollbar` strip as extra right/bottom content inset on each scrollable axis (`BoxStyle::scrollbar_gutter`, filled by `LayoutTree::set_scrollbar_gutter_size`).
- Kinetic/animated scrolling runs in C++; hosts only declare it.

## 8. Popups

- `POPUP` is a column box on the window's overlay layer, out of flow, shown only while open. Placement with
  flip then shift to fit, re-evaluated every wait; `dg_popup_set_anchor`; `OFFSET`.
- `MODAL` adds a dimmed backdrop (`.backdrop`) that blocks input and traps Tab focus; `DISMISS` (default on)
  closes on outside press or Escape (the dismissing press is consumed). Focus moves to the first focusable
  inside and is restored on close. Popups opened from inside another popup are its children and close with
  it (`DG_CLOSE_PARENT`); later popups are above earlier ones.
- Dropdown, menu (nested levels), menubar, tooltip (non-modal, delayed, shown by `DG_PROP_TOOLTIP`) and
  dialog (modal, title/body/buttons) are built on popups. Popup roots shrink to fit content, bounded by the
  window (tooltip 320 px, menu 50% width, dialog 560 px × 90%).
- Events OPEN / CLOSE (reason: escape, outside, parent, ...).

## 9. Input, focus, accessibility

- Shortcuts bind to **actions** (`input/shortcuts.toml`, append-only ids), not keys; routing order:
  popup layer, focused node/behaviour, window shortcuts, app.
- One Tab order per window; focus ring is drawn on the focused node; accessibility hooks exist on nodes
  (role/name) for later platform bridges.
- Images use one `ImageSource` abstraction (raster, SVG, emoji) with async decode that does not change layout;
  window-level transparency and `opacity` (group vs. per-colour alpha) are separate concepts.
- Platform integration is tiered (core, optional services via query, escape-hatch native handles).

## 10. Deferred

- **Table single 2-axis scroll node (R13)**: deferred; the current nested scroll (horizontal scroll around a
  vertical lazy body with a sticky header) is fine.
- Flex `min-width: auto` = min-content for text items (measured children are only clamped by the incoming
  constraint; `min-width: 0` is indistinguishable).
- Button label auto-size (a button keeps its default size; app sizes win).
- Non-modal popup Tab trap (only modal popups trap Tab).
- macOS CoreText text path is not compiled.
- TREE/GRID multi-select (LIST and TABLE only).

**Event rule:** programmatic calls and property writes (`sort_by`, `select`, `selected`, `expand`/`collapse`, ...) are silent; only user input emits events.
