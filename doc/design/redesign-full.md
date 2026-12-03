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
| R8 (A1) | inline text props don't inherit | Engine reads inline values back: node store keeps a per-prop `inline` bit (already) and the inheritance pass takes `value(parent)` from the *computed* store, not only from sheet results; so inline `color` on a container reaches `Label` children unless they have own rule/inline. Re-propagate on `set_prop` of inherited props (mark subtree dirty) | engine only |
| R9 (A2) | Button inline bg kills derived hover/press | Derive states from vars, not props: stylesheet `.button{--bg:var(--color-primary); background:var(--bg)} .button:hover{background:color-mix(in srgb,var(--bg) 92%,white)} :active …88% black`. Add `color-mix()` and per-node custom props (`--x`) to the subset; `Button.background` setter becomes "set `--bg`" (inline custom prop), so states keep deriving. Plain `background` inline stays literal override (documented) | parser: `--*` props, `var()` with node scope, `color-mix(srgb)`. No `calc()`, no `@media` |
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
| P-A (R-engine) 0.11 | `dg_app_load_stylesheet(app,css,layer)`, `DG_STYLE_LAYER_*`, `dg_app_set_tokens`, `DG_EVENT_NODE_RESIZED`, `dg_node_set_resize_events`, `DG_EVENT_ROW_RELEASED`, `dg_lazy_get/set_selected`, `dg_lazy_set_select_mode`, `dg_lazy_get_range`, `dg_lazy_scroll_to_row`, `dg_node_set_image`, `DG_PROP_STICKY`, prop `--*` via `dg_node_set_var(node,name,value)` | `dg_app_load_stylesheet` 2-arg form |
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
| **P-A1** | Style engine: cascade layers, token override layer, node custom props `--x`, `var()` node scope, `color-mix(srgb)`, inline-readback for inheritance; ABI 0.11 part 1 | R7 R8 R9 | U (cascade/precedence tests, order-independence), B (restyle numbers unchanged ±10%) | slice A |
| **P-A2** | Transitions on stylesheet writes; `transition` property; default 100 ms hover | R15 | U (anim hooks, inline cancels), B | A1 |
| **P-A3** | Lazy container: row root `.row` class + `:hover/:selected` bits, selection API (+multi), range/scroll_to_row, `ROW_RELEASED`, handle generation bump; NODE_RESIZED | R2 R3 R5 R11 R12 R1(native) | U (lazy tests, stale-handle test), B (`--vbench` 0 stale frames, slots flat) | slice P1b |
| **P-A4** | Scroll primitive: overlay 2-axis bars, sticky child, h-wheel; image-by-id on nodes; `append` class | R13 R14 R4 R6 | U + G (scrollbar scene), B | A3 |
| **P-A5** | `ui.table` v2 on A3/A4 (no `resize`, row classes, selection, sort cycle, pressable header); example 42 updated | R1 R2 R3 R13 R17 R18 | B table (≥ slice B numbers), U qjs example test | A3 A4 |
| **P-B1** | Behaviour mask ABI (`dg_node_set_behaviors`), Space/Enter activation, keyNav shared; List/ScrollView chrome on sheet; remove BUTTON/CHECKBOX/SLIDER as separate types | R16 R20 | U (key tests), G (existing golden must stay identical or rebaselined once, listed) | A1 |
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
1. Merge order into master (each a merge commit, ABI lock regenerated, `ctest` + `--check` green): **exp/composition → exp/style → exp/table → exp/slice-c (= A1–A5 done) → master** as soon as P-A5 lands: engine+table are additive until P-B/C removals, and mmplayer's table is already on it. Tag `preview.10`.
2. P-B (B1–B3) and P-C (C1–C2) go on `exp/slice-d`; merge after each of B and C passes golden + mmplayer smoke (`preview.11`, `preview.12`).
3. P-D1 (deletions, ABI 0.14) is the **breaking release**: merge only with P-D2 (mmplayer ported) → tag `1.0.0-rc1`; keep the previous preview tag as fallback. Do not merge experimental ABI half-states (0.12/0.13) with removals unless mmplayer builds against them.
4. mmplayer: merge its exp/slice-c after drawgui preview.10 (needs only A-phase APIs); later phases adopt on its own branch per phase.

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
| Golden pixel drift (border-in-layout, derived hover via color-mix) | many rebaselines | one rebaseline per phase, diff-% threshold report, reviewed by human |
| Popup layer (focus trap, outside click, multi-window, Wayland popups) | highest complexity | prototype on Select first; Dialog reuses modal path; test with dummy + real display |
| IME on composed text-edit | platform specific (Win/Linux) | keep editor engine native; only chrome moves; manual test on user machine |
| Picture cache win unverified on real content | principle 7 unproven | P-B3 re-runs bench with real paragraphs; default stays direct if no win |
| `color-mix`/custom props creep into full CSS | scope blow-up | subset frozen: no calc, @media, attribute selectors, `!important` |
| Tree/table JS provider speed at 1M rows | frame time | already 0.2–0.6 ms @100k; Fenwick O(log n); sort in native helper if needed |
| Real-display-only issues (no screenshots here) | late discoveries | pixel goldens on dummy driver + human smoke after A5, C1 |

## 7. Open questions (need user decision)
1. Behaviour-mask ABI (types collapse 17 → 8, removal of BUTTON/CHECKBOX/… node types) vs keeping convenience types as thin aliases (less churn, slightly bigger ABI)?
2. Cascade layers fixed to three (default/theme/app) — OK, or want arbitrary named layers?
3. Add `color-mix()` + custom props `--x` to the CSS subset (needed for R9) — accept?
4. Grid/wrap layout for cover/image galleries: add `flex-wrap` or a lazy grid mode (columns auto), or out of scope for 1.0?
5. Merge to master after P-A5 as `preview.10`, or hold everything until D for one breaking release?
6. IME/composition event + tooltip/popup real-display testing: who tests on Windows/Wayland?
