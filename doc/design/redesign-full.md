# drawgui redesign — full plan (exp/slice-c @ caac53f)

Status: design only. Builds on `redesign.md` (sections 1–8 = what exists). This file = principles, control
inventory, resolutions for slice A/B/C friction, ABI plan, phases, estimate. No code changed by this doc.

## 1. Principles (recap, frozen)

| # | Principle | Consequence |
|---|---|---|
| 1 | Primitives: **box, text, image, icon, scroll, lazy** (+ engine-level text-edit) | Every control = tree of these; no control-specific paint code left in `src/ui/*` |
| 2 | Behaviours attach to a node: **pressable, toggle, selectable, draggable, focusable, text-editable, scrollable, popup-anchor** | They feed state bits (`:hover :active :focus :checked :selected :disabled`) and emit events; never paint |
| 3 | Look = **CSS-subset stylesheet** over the existing prop store (redesign.md §4/4a); inline prop wins | Theme = stylesheet file + token vars |
| 4 | ABI `dg_*`/`DG_*`, **no compat**; def.toml is source, lock regenerated, minor bump per phase | Old node types/calls deleted when their replacement lands |
| 5 | Focus: **one focus item per row**, container = Tab stop, arrows move row, Enter/Space activate; in-row controls mouse-only | Tree/table/list/menu share one keyNav behaviour |
| 6 | Collections via **sync provider** on lazy container (call 1 type, call 2 build/rebind), reentrancy rule | Table/tree/list/dropdown-menu all lazy |
| 7 | Paint cache: **direct / SkPicture per subtree by default**; bitmap layer only for small static (≤~2 MB @1x) or expensive (blur/shadow/filter/opacity group) | `cache: auto|none|bitmap` hint, default auto=picture |

## 2. Inventory: existing node types → recipe

Legend: **Done** = on primitives+stylesheet in a slice; **JS** = built in drawgui.js on lazy; **Old** = still
hardcoded visuals (`control_visuals.cpp`, `src/ui/*.cpp`, `WidgetKind::k*`); slice letters A (style), B (table), C (check).
Existing ABI node types: BOX, BUTTON, LABEL, CHECKBOX, TEXT_FIELD, TEXT_AREA, SCROLL_VIEW, LIST, IMAGE, DROPDOWN,
PROGRESS, TABS, TREE, TABLE, SLIDER, RADIO, MENUBAR (+ titlebar, dialog, menu popups, tooltip as non-type calls).
There is **no splitter** and no standalone Switch/ContextMenu type today.

| Control | Primitives | Behaviours | Parts / classes | Default-sheet selectors | Events | State |
|---|---|---|---|---|---|---|
| Box/Label/Image/Icon | box / text / image / icon | — | — | `Box`, `Label`, `Image` | — | primitive (Label/Image keep native painters; fold into `text`/`image` kinds in P-B1) |
| Button | box + text (+ icon) | pressable, focusable | `.button .primary .ghost .danger` | `.button`, `:hover/:active/:focus/:disabled` | CLICK | **Done (A)**; Space/Enter missing → R14 |
| Checkbox | box + `.indicator` box | pressable, toggle, focusable | `.checkbox .indicator` | `:checked .indicator` | CLICK (+checked query) | **Done (A)** |
| Radio | box + `.dot` | toggle (group), focusable, keyNav(group) | `.radio .dot` | `.radio:checked .dot` | CLICK | Old → P-B2 |
| Switch | box track + `.thumb` box | toggle, pressable, draggable(opt) | `.switch .track .thumb` | `.switch:checked .thumb {transform}` | CLICK | **New** (no existing type) → P-B2 |
| Slider | box `.track` > `.fill`,`.thumb` | draggable(value), focusable | `.slider .track .fill .thumb` | `:active .thumb` | SLIDER_CHANGED | **Done (A)** |
| Progress | box `.track` > `.bar` (+ indeterminate anim) | — (value prop) | `.progress .bar` | `.bar{width:calc-free: flex-basis %}` | — | Old → P-B2 (width via `flex-basis:%` driven by value; indeterminate = anim prop) |
| TextField | box + text-edit + `.placeholder` + prefix/suffix icons | text-editable, focusable | `.input .placeholder .caret .selection` | `.input:focus` border | TEXT_CHANGED, SUBMIT, BLUR | Old (engine editor stays; only chrome moves) → P-B3 |
| TextArea | scroll > text-edit | text-editable, scrollable | as TextField + `.scrollbar` | same | same | Old → P-B3 |
| IME | text-edit's composition underline | — | `.composition` | — | none exported today (ABI gap) | **Missing**: add `DG_EVENT_COMPOSITION` + `dg_node_set_ime_rect` in P-B3 |
| ScrollView | scroll + `.scrollbar .track .thumb` parts | scrollable (wheel v/h, drag thumb) | `.scroll` | `.scrollbar:hover .thumb` | SCROLL | Old → P-B1 (parts styled, placement fix R12) |
| List | lazy + row box | selectable, keyNav, focusable | `.list .row` | `.row:hover .row:selected` | LIST_SELECT, ROW_PART | lazy engine **Done (P1a/b)**; row chrome Old → P-B1 |
| Table | scroll > [header box row, lazy] | selectable, keyNav, draggable(dividers) | `.table .dg-th-row .dg-th .dg-sortable .dg-th-div .row .cell` | header **Done (C)**; rows → R2/R3 | JS onSort/onResize/onSelect | **JS (B/C)**; native `DG_NODE_TYPE_TABLE` to delete P-D1 |
| Tree | lazy (flattened) + row (indent box, chevron icon, label) | selectable, keyNav (←/→ collapse/expand), toggle(chevron) | `.tree .row .chevron .indent` | `.row:selected` | TREE_SELECT, expand | Old (`tree_view.cpp`) → JS `ui.tree` P-C2 |
| Dropdown/Select | box (value text + chevron icon) + popup(lazy list) | pressable, focusable, popup-anchor, keyNav | `.select .popup .option` | `.option:hover/:selected` | VALUE_CHANGED | Old → P-C1 |
| Tabs | box row `.tab` + panel boxes | selectable(single), keyNav(←/→), focusable | `.tabs .tab .panel` | `.tab:selected` underline | TAB_SELECT | Old → P-C1 |
| Menu / MenuBar / ContextMenu | popup layer + lazy list of `.menuitem` (icon, label, accelerator, submenu chevron) | pressable, keyNav, popup-anchor | `.menu .menuitem .sep` | `.menuitem:hover/:disabled` | MENU_ACTIVATE/DISMISS | Old → P-C1; ContextMenu = `dg_menu_open_ex` at point (exists) |
| Tooltip | popup layer box + text | hover-delay (anchor) | `.tooltip` | `.tooltip` | — | Old (`tooltip_popup.cpp`) → P-C1 |
| Dialog | modal popup layer: box `.dialog` > title, body slot, button row | focusScope(trap), keyNav(Esc) | `.dialog .dialog-actions` | `.dialog` shadow | DIALOG_RESULT | Old → P-C1 |
| Titlebar | box row + icon + text + slot + 3 caption `.button`s | pressable, window-drag region | `.titlebar .caption .close` | `.caption:hover` | none (acts) | Old → P-C1 (pure composition, no new behaviour) |
| Splitter | box + draggable divider | draggable | `.splitter .divider` | `.divider:hover/:active` | JS onResize | **New**, JS helper in P-C2 (needed by mmplayer layout) |
| Image grid/cover | lazy (grid layout) + `image` cells | selectable | `.cell` | — | — | needs `display:grid`-lite or wrap → open Q4 |

## 3. Resolutions (A/B/C friction)

Numbering R1… used by phases. "A"/"B"/"C" = slice source (redesign.md §4a gaps 1–8, §7 limits, §8 friction 1–10).

| R | Problem | Resolution | Engine/ABI work |
|---|---|---|---|
| R1 (C1) | `ui.table` needs fixed px size | Table root is a normal flex item (`flex:1`, `width/height:%` via stylesheet); body lazy list sized by layout; `resize()` is removed. Layout gives `kVirtual`/scroll viewport its rect after layout pass → table re-measures columns in a `DG_EVENT_RESIZED` for that node (new, per-node, only for nodes with `dg_node_set_resize_events`) | `DG_EVENT_NODE_RESIZED`, `dg_node_set_resize_events` |
| R2 (C2) | row-level class, `:hover/:selected`, row bg | Provider call 2 root **is** the row box: `.row` class applied by the lazy container itself; `:hover` (pointer over row) and `:selected` set on row root by engine; `bind(state,row,root)` gets root and may `addClass`. Cells are children `.cell`; stylesheet `.row:hover`, `.row:selected`, `.row.playing .cell`. Table passes `root` to JS `bind` | lazy sets state bits on row roots; `dg_node_set_class` allowed in provider |
| R3 (C3) | table selection API | `t.selected` / `t.select(row, {scroll})` / `t.onSelect`; native: `dg_lazy_get_selected/set_selected` (+ multi? `dg_lazy_set_select_mode(none/single/multi)`; multi = Ctrl/Shift, tracked in `ListState`) | 3 calls |
| R4 (C4) | image cells by id | `dg_node_set_image(node, image_id)` (shared decoded-image cache keyed by id, refcount by node; same id used in 1000 rows decodes once); JS `cell.setImage(id)`. App decodes through `dg_app_load_image*` (cover cache lives in the app, LRU) | `dg_node_set_image`, reuse `dg_app_load_image` ids |
| R5 (C9) | scroll offset / visible range | `dg_lazy_get_range(list,&first,&last,&offset_y)` + `DG_EVENT_SCROLL` extended for lazy (x=first, y=last); `dg_lazy_scroll_to_row(list,row,align,duration)` (key-anchored). Replaces covers.js hack | 2 calls |
| R6 (C8) | class in `append()` specs | JS `append(parent,{type,class:"a b",name,...})` → `dg_node_set_class` before insert; same for `classes:[...]` | JS only |
| R7 (C5, A) | app palette vs theme tokens; (C10) sheet order | **Cascade layers, fixed order, low→high**: 1 `engine` default sheet (per control, loaded lazily) → 2 `theme` sheet (+tokens) → 3 `app` sheets (load order) → 4 inline. Within a layer: specificity then order. `dg_app_load_stylesheet(app, css, layer)` with `DG_STYLE_LAYER_{DEFAULT,THEME,APP}`; engine default sheets always sit in DEFAULT regardless of when loaded, so app overrides never depend on first-`table()` timing. App palette is expressed as `dg_app_set_tokens(map)` (token overrides above theme, below nothing else) → `var(--x)`; `paint()` hard-coded colours in mmplayer become tokens/rules | layer arg on load; token override layer |
| R8 (A1) | inline text props don't inherit | Inline values live in the node's slot table (normal slot), so children inherit `color`/`font-*` through the ordinary resolve path including inline values; a changed inherited prop re-picks the children | engine only |
| R9 (A2) | Button inline bg kills derived hover/press | **Per-state value slots instead of pseudo-class restyle**: every (node, prop) has sparse slots normal/hover/active/focus/checked/selected/disabled; paint picks by fixed priority `disabled > active > hover > focus > selected > checked > normal`, unset falls back to normal. A trailing pseudo in a selector (`Button:hover`) just selects the slot; compound pseudo combos (`:checked:hover`) are a parse error. `set_prop` = normal slot; `dg_node_set_prop_state(node,prop,state,value)` sets another slot; inline beats the sheet per slot. **Auto-derive**: a caller (theme/app/inline) background/border colour whose hover/active slot would only come from the DEFAULT sheet gets hover = lighten, active = darken of the caller's colour (theme tokens `size.hover-lighten` 12 / `size.press-darken` 20, percent mix toward white/black). No `color-mix()`, no `--custom` props, no `var()` ancestor lookup; `var(--token)` stays and follows theme switches | engine; ABI `dg_node_set_prop_state`, `DG_STATE_*`, 2 theme tokens |
| R10 (A3) | toggle border layout | Checkbox/Radio/Switch borders always participate in layout (box-sizing: border-box, border widths are layout props) – define as the rule; remove the legacy "paint border outside layout" path with the Old visuals; golden rebaseline once in P-B2 | golden update |
| R11 (B/2a-bis) | JS `states` leak of trimmed roots | Native hook: `DG_EVENT_ROW_RELEASED` (row root handle) is queued when a pooled root is destroyed (free-pool trim, list removed, window closed). JS lazyList deletes `states[root]`. Roots in the free pool are *kept* (and keep their state, rebind overwrites) | 1 event kind |
| R12 | recycled handle aliasing | Handles already `{index,generation}`; the gap is `NodeSlot` reuse: a recycled slot must bump generation and a row root reused for another row keeps its handle (documented: handle = *root*, not *row*). Provide `dg_node_get_row` validity + JS `states` keyed by `handle.gen<<24|index`, so a stale JS cache hit is impossible. Add test: trim → re-create → old handle returns `DG_ERR_INVALID_HANDLE` | gen bump on slot recycle; tests |
| R13 (C7, B) | vertical scrollbar clipped in h-scrolled table | Table = scroll view with **two axes on one viewport**: scrollbars are overlay parts of the viewport (`.scrollbar-v` pinned to viewport right edge, `.scrollbar-h` bottom), not of the content box; header is sticky (position inside content, `top:0` sticky = `DG_PROP_STICKY`). Body is a lazy child of the same scroll node, so v-bar never leaves view | scroll primitive: 2-axis, overlay bars, sticky child |
| R14 (C… wheel) | horizontal wheel | Scroll primitive: wheel dx → x offset; Shift+wheel y→x; trackpad dx native. Applies to scroll v/h and table | scroll primitive |
| R15 (A5) | transitions for stylesheet writes | `transition: <prop> <ms> <ease>` in subset (props: background, color, opacity, transform, border-color, box-shadow). Engine: on diff-write of a transitioned prop, hand `(from,to)` to the existing anim system instead of writing; inline set cancels. Default sheet: 100 ms on `.button/.row/.tab` backgrounds | parser + hook to `src/anim` |
| R16 (A4) | Space/Enter activation | `pressable` behaviour on a focused node: Space key-down → `:active`, key-up → CLICK(clicks=0); Enter → CLICK immediately (Button) — Checkbox/Switch/Radio: Space toggles. Lists/tables: Enter=activate (done), Space = toggle row check if a check part, else activate | in behaviour layer |
| R17 (C6) | table sort 3-state | `ui.table` option `sort:"cycle3"` (none→asc→desc→none) and `t.sort` property; `onSort(col, dir|null)`. JS only | JS |
| R18 (B/§7) | header as DRAG gives no hover/pressed | Header cell = `.dg-th.dg-sortable` with `pressable`; divider keeps drag. Done in C for hover; click is pressable CLICK with clicks, no DRAG | JS |
| R19 | **Tree on lazy** | `ui.tree(app,parent,{data})`: model = flattened visible array (`depth, key, hasChildren, expanded`) maintained in JS; expand/collapse = `lazy.insert/remove` (n children) → anchor keeps position; keys = node ids so selection survives; row = `.row` > `.indent`(width = depth·indent) + `.chevron` icon (pressable, rotate transform with `transition`) + content provided by `build/bind`. ←/→ collapse/expand, `*` expands subtree. Lazy children: `loadChildren(node)` async hook → placeholder row. Native `DG_NODE_TYPE_TREE` + `dg_tree_*` removed | none new beyond R2/R3 |
| R20 | lazy container ownership of selection/hover/keys for tree+table+list+menu+select popup | One keyNav behaviour implemented in lazy container (already for list); table/tree/menu/select-popup reuse. Menu/select popups are lazy lists in a popup layer | popup layer (P-C1) |

## 4. ABI plan (0.9/0.10 → 0.11 … 0.14, then **1.0-preview** at merge)

Each phase bumps minor, regenerates lock/d.ts/qjs binding (`gen --check` in CI). No compat: removals land in the
same phase as their replacement's last consumer.

| Phase | Added | Removed / changed |
|---|---|---|
| P-A (R-engine) 0.11 | `dg_app_load_stylesheet(app,css,layer)`, `DG_STYLE_LAYER_*`, `dg_app_set_tokens`, `DG_EVENT_NODE_RESIZED`, `dg_node_set_resize_events`, `DG_EVENT_ROW_RELEASED`, `dg_lazy_get/set_selected`, `dg_lazy_set_select_mode`, `dg_lazy_get_range`, `dg_lazy_scroll_to_row`, `dg_node_set_image`, `DG_PROP_STICKY`, `dg_node_set_prop_state(node,prop,state,value)` + `DG_STATE_{NORMAL,HOVER,ACTIVE,FOCUS,CHECKED,SELECTED,DISABLED}` (no `dg_node_set_var`) | `dg_app_load_stylesheet` 2-arg form |
| P-B 0.12 | `DG_EVENT_COMPOSITION`, `dg_node_set_ime_rect`, `cache` prop (`DG_PROP_CACHE`: auto/none/bitmap) | `DG_NODE_TYPE_{BUTTON,CHECKBOX,RADIO,SLIDER,PROGRESS}` visual-only variants → **single `DG_NODE_TYPE_BOX` + `dg_node_set_behaviors(mask)`** (`DG_BEHAVIOR_PRESSABLE|TOGGLE|SELECTABLE|DRAGGABLE|FOCUSABLE|TEXT_EDIT|SCROLL`). Convenience constructors stay as JS/`dg_ui_*` helpers (not ABI) that attach class+behaviour |
| P-C 0.13 | popup layer: `dg_popup_open(anchor, root_node, placement, flags)`, `dg_popup_close`; `DG_EVENT_POPUP_DISMISSED` | `dg_dropdown_*`, `dg_tabs_*`, `dg_menu*`(open/close/_ex, menubar_*) `dg_dialog_*`, `dg_titlebar_*`, `dg_node_set_tooltip` → replaced by JS/C helper libs on box+popup+lazy; `DG_NODE_TYPE_{DROPDOWN,TABS,MENUBAR,TREE,PROGRESS}` |
| P-D 0.14 | — | `DG_NODE_TYPE_{TABLE,LIST(text-only)}`, `dg_list_*`, `dg_table_*`, `dg_tree_*`, `dg_list_set_row_*`, `*_checked`, template remnants, poll-mode `DG_EVENT_ROW_BIND` fallback; keep `DG_NODE_TYPE_{BOX,LABEL,IMAGE,TEXT_FIELD,TEXT_AREA,SCROLL_VIEW,LIST(=lazy)}` |

Resulting node types (target): `BOX, TEXT, IMAGE, ICON, SCROLL, LAZY, TEXT_FIELD, TEXT_AREA` (8, from 17).

JS binding changes (`bindings/quickjs/js/drawgui.js`): `append` gets `class/classes/name/behaviors`; `lazyList` gets
`bind(state,row,root)`, `select/selected/onSelect`, `range()`, `scrollTo(row)`, state cleanup on ROW_RELEASED; `ui.table`
drops `resize`, gains `selected/select/sort`; new `ui.tree`, `ui.select`, `ui.tabs`, `ui.menu`, `ui.dialog`,
`ui.splitter`, `ui.switch`, `ui.progress`; `ui.style.load(css,layer)`, `ui.tokens(map)`.
`drawgui.d.ts` regenerated from def.toml.

## 5. Migration phases (each ≈ one 1–2 h task)

Verify methods: **U** = unit/ctest, **G** = golden pixel scene (`tests/golden`), **B** = bench (`drawgui_style_bench`,
`34_c_composition --vbench`, `DG_BENCH=1` table), **M** = mmplayer smoke (`MMPLAYER_BENCH=20000`, selftest.js, dummy driver). No screenshots required.

| Phase | Scope | Rs | Verify | Deps |
|---|---|---|---|---|
| **P-A1** | Style engine: cascade layers (default < theme < app), per-node per-prop **state slots** (sparse; fixed priority pick, no restyle on state change), slot-selecting trailing pseudos, auto-derived hover/active from caller colours, inline-in-slot + inheritance of inline text props; ABI `dg_node_set_prop_state` + `DG_STATE_*` (+ `dg_app_load_stylesheet` layer arg and token override layer still to land with the 0.11 bump) | R7 R8 R9 | U (cascade/precedence tests, order-independence), B (restyle numbers unchanged ±10%) | slice A |
| **P-A6** | Lazy virtual grid (auto columns, virtual rows) for galleries | — | U, B | A3 |
| **P-A2** | Transitions on stylesheet writes; `transition` property; default 100 ms hover | R15 | U (anim hooks, inline cancels), B | A1 |

> **A2 done (exp/slice-c)**: `transition: <prop> <ms|s> [linear\|ease-in\|ease-out\|ease\|ease-in-out], ...` (background/color/border-color/opacity/width/height/gap/font-size/padding/margin/border-width/border-radius) is a pseudo-prop (`kTransitionProp`) in the cascade; the host declares it on the existing `AnimationEngine` and routes state-change / re-resolve writes through `transition_write` (so the first apply never animates). Default sheet: `.row, .tab` 100 ms background (native Button/Checkbox stay instant: goldens/tests read the final fill). Layout props that differ between slots are ordinary `set_prop` writes -> relayout only then (unit-tested). ABI 0.11: `dg_app_load_stylesheet(app,css,layer)` + `DG_STYLE_LAYER_*`, JS `loadStyle(app,css,layer)`/`STYLE_LAYER`. **Not done:** `dg_app_set_tokens` (token override layer) -> still open for P-A. Theme switch re-resolves without re-matching rules (restyle 7.8 -> 5.5 ms @5k nodes).
| **P-A3** | Lazy container: row root `.row` class + `:hover/:selected` bits, selection API (+multi), range/scroll_to_row, `ROW_RELEASED`, handle generation bump; NODE_RESIZED | R2 R3 R5 R11 R12 R1(native) | U (lazy tests, stale-handle test), B (`--vbench` 0 stale frames, slots flat) | slice P1b |
| **P-A4** | Scroll primitive: overlay 2-axis bars, sticky child, h-wheel; image-by-id on nodes; `append` class | R13 R14 R4 R6 | U + G (scrollbar scene), B | A3 |
| **P-A5** | `ui.table` v2 on A3/A4 (no `resize`, row classes, selection, sort cycle, pressable header); example 42 updated | R1 R2 R3 R13 R17 R18 | B table (≥ slice B numbers), U qjs example test | A3 A4 |
| **P-B1** | Behaviour mask ABI (`dg_node_set_behaviors`), Space/Enter activation, keyNav shared; List/ScrollView chrome on sheet; ~~remove BUTTON/CHECKBOX/SLIDER as separate types~~ (moved to D1) | R16 R20 | U (key tests), G (existing golden must stay identical or rebaselined once, listed) | A1 |
| **P-B2** | Radio, Switch, Progress on sheet; toggle border rule; golden rebaseline | R10 | G, U | B1 |
| **P-B3** | TextField/TextArea chrome on sheet; IME composition event + ime rect; `cache` prop (auto=picture) incl. bitmap hybrid rule | principle 7 | U (text_edit), B (`cache_bench` re-run on real content: verify picture win) | B1 |
| **P-C1** | Popup layer; Dropdown/Select, Tabs, Menu/MenuBar/ContextMenu, Tooltip, Dialog, Titlebar as compositions; remove their ABI | R20 | U (each ctest ported), G per control, M (mmplayer titlebar/menus/dialogs) | B1 A3 |
| **P-C2** | `ui.tree` on lazy; `ui.splitter`; `ui.tabs/select/menu` JS helper surface; `.d.ts` | R19 | U, B (100k-node tree flatten/expand ≤ 2 ms) | C1 A5 |
| **P-D1** | Delete native TABLE/TREE/LIST(text)/templates/poll fallback; migrate examples 25/27/29/33 etc. to JS helpers; ABI 0.14; lock; docs | — | U full ctest, all examples smoke | C2 |
| **P-D2** | mmplayer adoption (below), merge + release prep | — | M + selftest | all |

Counts: **A: 5 tasks, B: 3, C: 2, D: 2 = 12 tasks** (≈ 14–20 h AI wall time serial; A2/B2/B3 parallelisable).

### mmplayer adoption points (app/, branch exp/slice-c)

| File / area | Change | Phase |
|---|---|---|
| `views.js` all-songs/playlist/album tables | drop host-box measuring + `resize` on `window_resized`; `flex:1` table; `.row.playing` class via bind root; selection via `t.select/onSelect`; cover thumbs back via `cell.setImage(id)` | A5 |
| `covers.js` | replace scroll-offset workaround by `range()`; LRU of image ids | A3/A5 |
| PAL / `paint()` colours | become `dg_app_set_tokens` + `app` layer stylesheet; delete inline colour writes | A1 |
| `layout.js` | splitter between sidebar and content; sidebar list = lazy list `.row` | C2 |
| titlebar, menus, dialogs, dropdowns, tooltips | swap to `ui.*` helpers (same call shape where possible) | C1/C2 |
| `lyricview.js`, `ui.setProp` call sites (7) | colour/font props → classes | B1 |
| `selftest.js` / `bench.js` | extend with row-hover, selection, sort-3-state assertions and bench thresholds | each phase |

### Merge and release
1. Merge order into master (each a merge commit, ABI lock regenerated, `ctest` + `--check` green): **exp/composition → exp/style → exp/table → exp/slice-c (= A1–A5 done) → master** as soon as P-A5 lands: engine+table are additive until P-B/C removals, and mmplayer's table is already on it. Tag per the renumbered scheme in Decisions (first merge = `preview.11`).
2. P-B (B1–B3) and P-C (C1–C2) go on `exp/slice-d`; merge after each of B and C passes golden + mmplayer smoke (see Decisions for numbering).
3. P-D1 (deletions, ABI 0.14) is the **breaking release**: merge only with P-D2 (mmplayer ported) → tag `1.0.0-rc1`; keep the previous preview tag as fallback. Do not merge experimental ABI half-states (0.12/0.13) with removals unless mmplayer builds against them.
4. mmplayer: merge its exp/slice-c after the first drawgui merge (preview.11) (needs only A-phase APIs); later phases adopt on its own branch per phase.

## 6. Effort re-estimate

Measured (git commit stamps 2026-12-03, AI session incl. tests+doc): P1a 53 min, P1b 20 min, slice B (table) 42 min,
slice A (style MVP) 45 min, slice C (merge+check) 25 min. Avg ≈ 40 min per ~"1-2 h" planned task → AI runs at ≈ 0.4–0.6× the plan size, review/rework not included.

| Block | Tasks | AI wall | Human (review, decisions, golden approval, real-display test) | Total |
|---|---|---|---|---|
| A (engine, lazy, scroll, table v2) | 5 | 4–6 h | 2–3 h | ≈ 7–9 h |
| B (behaviours, form controls, text, cache) | 3 | 3–4 h | 2 h | ≈ 5–6 h |
| C (popup, composites, tree, splitter) | 2 | 3–4 h | 2 h | ≈ 5–6 h |
| D (deletions, mmplayer, release) | 2 | 2–3 h | 2–3 h | ≈ 4–6 h |
| **Total** | 12 | **12–17 h** | **8–10 h** | **≈ 20–27 h** (≈ 3–4 working days) |
Add 25% contingency for golden rebaselines/IME on real platforms → plan **~30 h**.

### Risks
| Risk | Impact | Mitigation |
|---|---|---|
| Behaviour-mask ABI removes types used by 40+ examples/tests | big churn in P-B1/D1 | convert examples with a script; keep helper constructors in C/JS; do removals last |
| Golden pixel drift (border-in-layout, derived hover) | many rebaselines | one rebaseline per phase, diff-% threshold report, reviewed by human |
| Popup layer (focus trap, outside click, multi-window, Wayland popups) | highest complexity | prototype on Select first; Dialog reuses modal path; test with dummy + real display |
| IME on composed text-edit | platform specific (Win/Linux) | keep editor engine native; only chrome moves; manual test on user machine |
| Picture cache win unverified on real content | principle 7 unproven | P-B3 re-runs bench with real paragraphs; default stays direct if no win |
| CSS creep | scope blow-up | subset frozen: no calc, color-mix, custom props, @media, attribute selectors, `!important`, compound pseudos |
| Tree/table JS provider speed at 1M rows | frame time | already 0.2–0.6 ms @100k; Fenwick O(log n); sort in native helper if needed |
| Real-display-only issues (no screenshots here) | late discoveries | pixel goldens on dummy driver + human smoke after A5, C1 |

## Decisions (user, 2026-12-03)
1. Node types collapse 17 → 8 behaviour-based types; common names (Button, Checkbox, …) stay as aliases/helper constructors.
2. Cascade is fixed three layers: default < theme < app (no named layers).
3. (Revised) No `color-mix()` / `--x` custom props. Instead per-node per-prop **state slots** (normal/hover/active/focus/checked/selected/disabled): a trailing pseudo selects the slot, state changes re-pick a slot without rule matching, and hover/active are auto-derived (theme lighten/darken tokens) from a caller-set colour.
4. Lazy virtual grid (gallery/cover wall) is in 1.0 → new task **P-A6** (lazy grid mode: auto columns, virtualised rows, reuses lazy provider/pool); lands before first release of B.
5. Phased merges + releases. `preview.10` is already used (cursor fix): first merge = `preview.11`, then `.12`, `.13`, … (every number in this doc shifts by +1).
6. IME/popups are tested by the user on WSLg; real Windows machine later.
7. (Supersedes 5's per-phase releases.) No intermediate releases: B/C/D land on master, one release at the end, before the user's manual acceptance.
8. `cache` prop: `none|picture|bitmap`, default `none`; manual opt-in only, no auto heuristic. Invalidates on subtree change (bitmap also on scale change). Stats: hits / rebuilds / bytes.

## 7. Open questions (answered above) (need user decision)
1. Behaviour-mask ABI (types collapse 17 → 8, removal of BUTTON/CHECKBOX/… node types) vs keeping convenience types as thin aliases (less churn, slightly bigger ABI)?
2. Cascade layers fixed to three (default/theme/app) — OK, or want arbitrary named layers?
3. (Superseded by the slot model, see Decisions 3.)
4. Grid/wrap layout for cover/image galleries: add `flex-wrap` or a lazy grid mode (columns auto), or out of scope for 1.0?
5. Merge to master after P-A5 as `preview.10`, or hold everything until D for one breaking release?
6. IME/composition event + tooltip/popup real-display testing: who tests on Windows/Wayland?

## Implementation notes — P-A1 (slice-c, as built)

- Engine: `NodeInfo` keeps sheet entries (matched once per class/name/sheet/theme change, sorted by prop/slot, token values resolved lazily at pick), inline entries and — only when needed (inline present or a caller colour over a default-sheet hover/active) — a merged+derived `slots` table. `set_state` queues a *re-pick* only if the node has a slot for that state; `flush` re-picks (no matching) or re-matches (`rematch` flag). Composed `Part` children mirror their owner's state bits so `Slider .thumb:hover` is the part's own hover slot. `disabled` comes from the host (own or ancestor flag) via `invalidate_subtree`.
- Layout props that differ between slots need no special path: the pick writes through `dg::set_prop`, which dirties layout only when the value changed.
- Priority caveat: hover beats checked, so default sheets must not put the *checked* look in a property that `:hover` also sets (Checkbox hover/active change only `border-color`, which equals the checked fill colour).
- Cost (5k nodes, 229 rules): hover transition 0.7–0.9 µs (0 rules tested, was 1 restyle); full restyle/theme switch rises because every matched pseudo rule now becomes a slot entry (see redesign.md §4a).

**A5 (slice-c):** `ui.table` v2 = one horizontal scroll_view (header + lazy body column), 100%/flex sized, flex columns follow DG_EVENT_RESIZED, `resize()` removed. Engine: list vertical bar pinned to the nearest scroll-view viewport edge (re-synced on its scroll); lazy list keeps bars above later-materialised rows (bars were unclickable). Body still scrolls vertically itself (not one 2-axis node); sticky caveat not needed/unfixed. Bench 42: vscroll 0.37 / hscroll 0.22 / col-resize 0.73 / window-resize 0.77 ms.

**A4 partial (slice-c):** done — Shift+wheel → horizontal (`PointerEvent::shift`), plain wheel drives horizontal-only scrollers, scroll-view offset re-clamped when content shrinks, lazy-row `:hover` cleared on window leave. Deferred — 2-axis overlay bars/sticky child (R13), stylable `.scrollbar/.thumb` parts, table auto-size (R1), image-by-id. No ABI change.

## Decisions (user, 2026-12-04) — component architecture
9. Three layers: (1) 8 engine primitives (box, text, image, icon, scroll, lazy, text_field, text_area); (2) ALL built-in components (button, checkbox, radio+group, switch, slider, progress, dropdown, tabs, menu, tooltip, dialog, table, tree, titlebar, splitter, lazy grid, …) implemented in C/C++ from primitives + behaviours + stylesheet, reusing each other in code; (3) ONE uniform external component interface — no per-component function families.
10. Uniform API: `dg_create(parent, kind, …)` (int `DG_COMPONENT_*` in C, string in JS, one registry table); `dg_set_prop/dg_get_prop` with global prop ids, per-component declared props (introspectable); one event struct with shared kinds; one data-provider contract for all collections on the lazy provider; fixed classes/parts per component; small method surface.
11. JS becomes a thin generated wrapper; ui.table/lazyList/button/checkbox/radio/switch/progress/keyNav move to C++.
12. App-defined composites via `dg_register_component` are supported but scheduled LAST.
See doc/design/components.md.

## Decision (2026-12-04) — theme-driven visuals

Component colours and visuals follow the theme. Visual problems are fixed through theme tokens or
the shared default stylesheet, consistently across all themes — never by special-casing one
component or hardcoding colours in components or examples. Stylesheet subset: type/.class/#name/*,
descendant and `>`, one trailing pseudo (`:hover :active :focus :checked :selected :disabled`) on
the last compound; parts mirror ancestor state as a class (`.checked`). The loader warns
(`sheet:line: reason`) for every dropped declaration/selector and keeps the rule's valid
declarations; see components.md §23.
