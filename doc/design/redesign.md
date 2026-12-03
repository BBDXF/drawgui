# drawgui redesign (branch exp/composition) — source of truth

Status: **style slice A done (exp/style, section 4a)**. P0 done (this file, provider ABI skeleton, cache measurement).
**P1a done: lazy container** - see section 2a. **P1b done: variable row heights**
(Fenwick offsets, estimate+measure, anchor), keys + insert/remove/move, slot recycling,
see 2a-bis. Next: table/tree on the lazy container, P2+ styling/paint cache.
Supersedes the sketches in `composition.md` where they differ.

## 1. Composition model
- All controls are built from **primitives**: Box, Text, Image/Icon, Shape/Path,
  plus two engine-level ones: TextEdit and Viewport/Scroll.
- Interaction is **attachable behaviours**: pressable, toggle, selectable,
  focusScope, draggable, keyNav. A control = primitives + behaviours + style.
  Every control can host any children.
- Focus (minimal, decided): each row is one focus item; the container is the
  Tab stop, arrows move the focused row, Enter activates. Controls inside rows
  are mouse-only for now; no in-row keyboard navigation.

## 2. Large collections
- One **lazy container**: `count`, `key(i)`, `build(i)` → arbitrary subtree.
  Rows may differ; variable heights = estimate + measure with Fenwick prefix
  sums; scrolling is key-anchored; only the visible window + margin is
  instantiated; nodes recycle by type/key.
- Table = 2D lazy container + header + column model. Tree = flattened lazy list.
- **Sync provider callback** (decided; overturns the old "no C callbacks" note
  in `abi/drawgui.def.toml`), see 2a.
- Template cloning (`dg_list_template_*`) is **removed** (no compat).

### 2a. Lazy container as built (P1a)
`dg_lazy_set(list, row_height, count, provider, user)` turns a LIST node into
a lazy container; `dg_lazy_set_count`, `dg_lazy_rebind`, `dg_lazy_row_root`,
`dg_lazy_get_stats`, `dg_node_get_row`. `dg_lazy_provider_fn(list,row,root,
built_type,user)` is called twice per materialisation on the UI thread, before
paint: call 1 (`root==NULL`) returns the row **type**; call 2 gets the row root
box - a recycled one of that type (`built_type == type`: just rebind) or a fresh
empty one (`built_type == -1`: build the subtree with `dg_node_create` +
`dg_node_insert_before(root, ...)`; keep control handles in the root's user
data). Rows may differ freely; recycling is per type; only visible rows + 2
margin rows exist; the free pool is trimmed to `window/2 + 4` when the viewport
shrinks. No provider = poll fallback: `DG_EVENT_ROW_BIND` + an empty
placeholder root the app fills via `dg_lazy_row_root` (one shape, type 0).
- **Layout**: new `LayoutKind::kVirtual` (the LIST node's kind). Like a leaf, but
  a child with `top` set is placed at that content-space y; the app layer sets
  `top = offsets.offset_of(row)` for materialised rows only. The old "lay out
  all pool rows at origin, then `list_reset` repositions" hack is gone for lazy
  lists. Offsets sit behind `RowOffsets` (state.h; `FixedRowOffsets` today) -
  content extent, `row_at(offset)`, `offset_of(row)`, `height_of(row)` - which is
  all a Fenwick implementation must provide; `Widget::list_content_extent`
  feeds scrolling/scrollbar from it.
- **Input**: the list stays one focus item and the only Tab stop (in-row widgets
  get `tab_index = -1`, applied after each provider bind); Up/Down/Home/End/
  PageUp/PageDown select, **Enter** emits `LIST_SELECT` with `clicks = 2`; a press
  on an in-row control keeps focus on the list; `CLICK` from nodes inside a row
  carries the row in `item` (`dg_node_get_row` gives list + row).
- **Reentrancy (uniform rule)**: inside a provider only the given row's subtree
  and nodes the callback itself created may be touched (setters, `dg_node_create`,
  `insert_before`/`remove` with a row-internal parent/node). Anything else fails:
  `int32_t`-returning calls return `DG_ERR_REENTRANT` (also from per-node
  resolution: node handles outside the row, component calls), calls that cannot
  carry an error (pointers/void: `dg_window_get_focus`, `dg_app_destroy`,
  `dg_lazy_row_root`) return NULL / do nothing and set `dg_last_error()` to a
  message starting `DG_ERR_REENTRANT:`.
- **drawgui_js**: `dg.dg_lazy_set(list, h, count, fn)` takes a JS function
  `(row, root|null, built_type, list) => type`, called synchronously during
  layout; `drawgui.js` adds `append()` and `lazyList(app, list, {rowHeight,
  count, rowType, types:{name:{build(root), bind(state,row,root)}}})`
  (`examples/41_js_lazy`, ctest `qjs.example_41_js_lazy`).
- **Measured** (`examples/34_c_composition --bench`, 100 000 rows x 44 px,
  dummy driver, 600 scroll frames incl. app bind): provider avg 295 us (p95 366),
  87 nodes total (16 row roots), RSS ~19 MB, **0 stale frames of 604**; poll
  mode avg 314 us, 545/605 frames stale; plain text LIST avg 154 us (45 nodes).
  Fast scroll, 200 steps: events 201 stale frames, provider 0.
- **Left for variable heights**: a Fenwick `RowOffsets` + height estimate/measure
  (rows currently forced to the fixed height; `place_row_root` overwrites height),
  key-anchored scroll, `ListState::items` (one empty string per row) replaced
  by a plain count (32 B/row today), freeing ABI handle slots of trimmed rows
  (their `NodeSlot`s are leaked), bitmap/picture caching of rows.

### 2a-bis. Variable heights, keys, data changes (P1b)
- `row_height` is the ESTIMATE. Provider rows size themselves (root height auto
  = content, or a `height` the provider sets on every bind); poll-mode placeholders
  keep the fixed estimate. `FenwickRowOffsets` (state.h): O(log n) offset_of/row_at/
  set_height; insert/erase/move rebuild in O(n).
- After layout `resync_list` loops layout -> `lazy_measure` (laid-out heights into the
  tree; scroll moves by what changed above the first visible row) -> `lazy_sync`
  (<= 6 passes), all before paint: no visible jump, 0 stale frames.
- `dg_lazy_insert(list,at,n)`, `dg_lazy_remove(list,at,n)`, `dg_lazy_move(list,from,n,to)`,
  `dg_lazy_set_keys(list,keys,count)`: selection, anchor, measured heights and bound
  rows follow their rows (by index math; by key after set_keys); only new rows are provided.
- `ListState::items` is gone for lazy lists (plain count). NodeSlots of trimmed rows are
  recycled (`dg_lazy_get_stats` got `out_abi_slots`). JS: `lazyList().insert/remove/move/setKeys`.
- Measured (`drawgui_c_composition --vbench`, 100k rows 32-120 px, dummy driver, 800 frames):
  avg ~200 us (p95 ~310), 0 stale frames, jump test 0 (22/40 without the anchor),
  insert 500 / remove 300 / move above the viewport: anchor y unchanged, ABI slots flat.
- Left: JS `states` map entries of trimmed roots are not released; table/tree on lazy;
  picture caching of rows.

### 2a-ter. Row state, selection/scroll API, row release (A3, ABI 0.12)

- **Row state classes.** A lazy row root (and every registered descendant) carries the
  style states `:hover` (pointer over the row), `:selected` (the list's selected row) and
  `:focus` (selected row while the list has focus). An ancestor pseudo (`.row:selected .cell`)
  stays a parse error; instead the state propagates DOWN: style the cell itself,
  `.cell:selected`, `.row:hover`. The app sets classes (`.row`, `.row.playing`) on the root in
  its bind callback; the engine keeps the state bits in sync on recycle/bind.
- **Selection.** Single selection (`dg_list_get/set_selected`, `DG_EVENT_LIST_SELECT`);
  keyed lists keep it across insert/remove/move/set_keys. Multi-select (ctrl/shift ranges)
  is not implemented.
- **Scroll.** `dg_node_get_scroll_offset` / `dg_node_scroll_to(list,0,y,0)` for the offset,
  `dg_lazy_get_range()` for the visible rows (no margin), `dg_lazy_scroll_to_row(row, align)`
  (0 nearest, 1 start, 2 center, 3 end). JS: `selected/select/range/scrollToRow/scrollOffset/
  setScrollOffset/focus` on `lazyList` and `ui.table`; `table({rowClass})`.
- **Trim hook.** `DG_EVENT_ROW_RELEASED` (node = list, item = last row, y = root user data)
  is queued whenever a row root is destroyed; `lazyList` uses it to drop its per-row state
  (fixes the `states` Map leak).
- **Handle generation.** A recycled node slot gets a fresh handle and a bumped generation:
  a stale `dg_node_t*` of a trimmed row resolves to `DG_ERR_INVALID_HANDLE` (retired
  wrappers are only reused after a 4096-entry quarantine).

## 3. ABI
No compatibility required; old APIs may be removed/renamed. Naming stays
`dg_*`/`DG_*`, generated from `def.toml` (+ lock regenerated). 0.9 carries
`dg_lazy_{set,set_count,rebind,row_root,get_stats}`, `dg_node_get_row`,
`DG_EVENT_ROW_BIND`, `DG_ERR_REENTRANT`, `[[callback]]` typedefs in the
generators (C-only for gen_qjs; `dg_lazy_set` is hand-bound for JS via MANUAL).
Handle lookup is a hash map.

## 4. Styling: CSS-like layer on the EXISTING property system
**Not a rewrite of storage or layout.** The existing system is reused as-is:
`DG_PROP_*` storage (~75 props: flex layout, per-side padding/margin/border,
per-corner radius, background/gradient, shadow, opacity, transform, font, text,
state props), the layout engine, and theme token bindings. The stylesheet is a
**new layer on top**: it parses the CSS subset, resolves selectors / states /
specificity / inheritance, and writes *computed values into the existing prop
store*. Node-level `dg_node_set_prop` values act as **inline style** (highest
priority). Props may be renamed to CSS names (no compat), storage unchanged.
The theme JSON token table becomes the `var(--token)` source plus rules.
What gets rewritten (P4) is only the **hardcoded control visuals**
(`control_visuals.cpp` and per-component paint code), re-expressed as
primitives + default stylesheet.

Subset (no implementation in P0):
- Selectors: type (`Button`), `.class`, `#name`, descendant (`A B`) and child
  (`A > B`) combinators, comma lists. One trailing pseudo-class (`:hover :active
  :focus :checked :selected :disabled`) selects the target **state slot** of the
  subject; compound pseudos and pseudos on ancestors are parse errors. Cascade
  per slot: layer (default < theme < app), specificity, source order; inline
  (node props, `set_prop` = normal slot, `dg_node_set_prop_state` = other slots)
  beats the sheet in its slot.
- Inheritance for text props only (`color`, `font-*`, `text-*`, `line-height`).
- `var(--token)` bound to theme tokens (live: theme change re-resolves).
- Properties (CSS names → existing props): `background`, `color`, `border`,
  `border-radius`, `padding`, `margin`, `gap`, `font-*`, `opacity`,
  `box-shadow`, `width/height/min-*/max-*`, flex (`flex-direction, flex-grow,
  flex-shrink, align-items, justify-content`), `transform`.
- Not in subset: `@media`, `calc()`, attribute selectors, `!important`,
  `::before/::after`, animations beyond existing transitions.
- State slots instead of restyle: each (node, prop) has sparse slots; a state
  change only re-picks a slot (priority disabled > active > hover > focus >
  selected > checked > normal, unset -> normal) - no rule matching. Only class /
  name / sheet / theme changes re-match. Caller colours get hover/active derived
  (theme tokens `size.hover-lighten`, `size.press-darken`). See redesign-full.md.
- Themes become stylesheet files (convertible from today's JSON).

### 4a. Style layer MVP as built (exp/style, slice A)
- `src/style/style.{h,cpp}`: host-agnostic `style::Engine` (parser, rule buckets, matcher,
  cascade, inheritance, diff-and-write). Writes through `dg::set_prop` / `set_shadow` /
  `set_text` into the existing prop store; nothing about storage or layout changed.
  Props a node wrote itself (`Window::set_prop`, `bind_token`) are marked **inline** and are
  never touched again. A prop that stops matching is reset to a per-prop initial value.
- Subset implemented: type, `.class`, `#name`, `:hover :active :focus :checked :selected
  :disabled`, descendant/child, comma lists; specificity (id, class+pseudo, type) then order;
  inherited: `color font-size font-weight font-family text-align`; `var(--color-primary)` =
  token `color.primary` (first dash -> dot), re-resolved on theme switch; properties:
  background(-color) color border(-color/-width) border-radius padding margin (+sides) gap
  opacity box-shadow(literal or var colour) width/height/min/max flex-direction/grow/shrink/
  basis justify-content align-items/self font-* text-align cursor display:none.
- Incremental: nodes carry state bits + classes; `set_state/add_class/...` queue the node
  (plus descendants only when the sheet has combinators); `flush()` once per pump before
  layout. Candidates come from buckets by id / first class / type / universal.
- API: `Window::set_class/add_class/remove_class/set_name/set_behaviors`,
  `App::load_stylesheet`; C ABI `dg_node_{set,add,remove}_class`, `dg_app_load_stylesheet(app, css, layer)` (`DG_STYLE_LAYER_*`, ABI 0.11); `transition:` in the subset animates state-change / re-resolve writes.
- Behaviour layer (`app/style_layer.*`): `kControl` widget = a plain node that is pointer-
  interactive + focusable and paints nothing; bits pressable / toggle (draggable value =
  the slider's existing value model + `:active`/`:hover` on the slider). Interaction /
  Focus / toggle / disabled feed state bits; `WidgetSet::refresh` and the disabled dimming
  skip `styled` widgets.
- Button, Checkbox, Slider are now primitives (+ `.indicator` / `.track .fill .thumb` parts)
  + behaviours + `default_stylesheet()` (Fluent look from tokens). Radio unchanged (old path).
- **Measured** (`drawgui_style_bench`, 5102 nodes, 229 rules, Release, dummy driver):
  hover restyle (state + flush) **0.86 us**/transition (1 node, 10 rules tested, 2 prop
  writes); class add 0.66 us; **full restyle 3.4 ms** (0.67 us/node); whole theme switch
  (bindings + widgets + restyle_all) 4.9 ms; hover + full frame pump 3.7 ms (dominated by
  the frame, not the style).
- Visual parity vs 5d8eedd: golden checkbox scenes pixel-identical; Adwaita Sans button/checkbox/slider shot differs in <0.3% of pixels (light) / 0.02% (dark).
- Known gaps / risks: (1) inline props of text-inherited kind do not propagate to children
  (the engine does not read inline values back); (2) a caller `background` on a Button is
  now inline and also drops the derived hover/press shades; (3) toggle buttons now take a
  layout border (old code painted it without layout); (4) Button focus ring is a 2px
  box-shadow (spread), no Space/Enter key activation exists yet (unchanged); (5) transitions
  are not applied to stylesheet writes; (6) disabled state is recomputed per restyled node
  (walks ancestors) only when the sheet uses `:disabled`; (7) Radio, dropdown, tabs etc. are
  still hardcoded visuals (slice C); (8) no ABI minor bump yet.

## 5. Paint cache (measured in P0)
Prototype `tests/bench/cache_bench.cpp` (target `drawgui_cache_bench`; raw
output `cache_bench_results.txt`): CPU raster, text blobs prebuilt (layout
cost excluded), blocks of 16 rows / 30 lines, hot = cache warm. Per-frame µs
(smooth scroll 3px/frame), memory = per block:

| content @scale | direct | picture/block | bitmap/block | scroll-blit | pic mem/blk | bmp mem/blk |
|---|---|---|---|---|---|---|
| 10k list @1 | 108 | 107 | **84** | 116 | 10 kB | 1.3 MB |
| 10k list @2 | 293 | 293 | 387 | 727 | 10 kB | 5.2 MB |
| text panel @1 | 264 | 285 | **187** | 274 | 5 kB | 1.8 MB |
| text panel @2 | 820 | 967 | 1437 | 2377 | 5 kB | 7.1 MB |

Cold (miss) cost/block: picture 6–33 µs; bitmap 0.4–4 ms. Random jumps through
the list touch 155 blocks: bitmaps 196 MB @1, 783 MB @2 without eviction;
pictures 1.6 MB. Full 10k doc: pictures 6.3 MB vs bitmaps 789 MB (@1) /
3.2 GB (@2). Static full repaint: picture ≈ direct; bitmap 85/187 µs @1 but
376/1910 µs @2.

**Recommendation:** default = recorded display lists (SkPicture) per subtree
or direct draw — equal speed, ~100× less memory, cheap on cache miss, scale
independent. Bitmap layers only as a **hybrid rule**: for small, rarely
changing subtrees at scale 1 (≤ ~2 MB) or ones whose paint is expensive
(blur/shadow/filter/opacity group) — at HiDPI the bitmap blit is memory-bound
and slower than redrawing. Scroll-blit is not worth it (worse at scale 2).
Caveat: with text layout prebuilt, direct drawing is already ~0.1–0.3 ms; the
picture win to verify in P1 is skipping paragraph layout/SVG rasterisation on
real engine content, which this standalone bench does not include.

## 6. Provider stale-frame measurement
`examples/34_c_composition` (`--verify`, `--bench vlist|provider`), 10k rows,
200 fast wheel steps: event mode 202 frames painted, **201 with unbound rows**;
provider mode 202 frames, **0 unbound**. Bench (400 steps): events 363/402
stale, provider 0/402; frame time unchanged (~324 µs avg both).
Provider callback touching a node outside its row is refused (verified).

## 7. Table on the lazy container (slice B, branch exp/table)
- **Built as `ui.table(app, parent, opts)` in drawgui.js** (no new native node kind; the old
  `DG_NODE_TYPE_TABLE` stays alongside, removal is not cheap: examples 25/27/29/33 use it).
  Structure: horizontal SCROLL_VIEW > column box [header row (normal nodes), lazy LIST]. The
  header scrolls horizontally with the body and stays fixed vertically; body rows are lazy
  rows whose first-level children are one box per column (width = column width), cell content
  is built per (row, col) by `column.build/bind` or a default Label (`column.text`).
- Column model (JS): width, min, max, flex weight (fills a viewport wider than the columns),
  resizable, sortable, align; shared by header and body (`version` counter -> rows re-apply widths on bind).
- **New engine bit: `DG_EVENT_DRAG` + `dg_node_set_drag_events()`** (ABI 0.10, lock updated): press-drag
  with pointer capture on a marked node (phase in `clicks`: 0 press, 1 move, 2 release; x/y pointer).
  Used for the column dividers and as the header "click" (a Label/Box is not a widget so it gets no CLICK).
  `host.write_file` added to the QuickJS host (screenshots from scripts).
- Events at JS level: `onSort(col, asc)` (app sorts, then `rebind()`), `onResize(col, w)`,
  `onSelect(row, activated)`; `cellOf(e)` -> {row, col} for controls inside cells.
- **Measured** (`DG_BENCH=1 drawgui_qjs examples/42_js_table/main.js`, 100k rows x 5 cols, dummy driver,
  Adwaita Sans, JS provider, wall time per scroll+layout+paint step): vertical scroll ~0.6 ms,
  horizontal scroll ~0.35 ms, column resize step (header + rebind of the visible rows) ~0.8 ms,
  0 stale frames of 617, 208 nodes.
- **Limits / risks**: the body's vertical scrollbar is at the body's right edge, so with columns wider than the
  viewport it is off-screen until scrolled right; the wheel scrolls the body vertically only; the horizontal
  offset is not re-clamped by the app when columns shrink (scroll view clamps at the next scroll); header
  colours are fixed props (no theme token binding from JS yet - slice A); cover images are colour swatches
  (set_image_data per row not exercised); header uses DRAG press+release as click, so no hover/pressed visuals;
  per-row `states` map entries of trimmed roots still leak (see 2a-bis). QuickJS build needs
  `DRAWGUI_WERROR=OFF` here (old-style casts in quickjs.h macros).

## 8. Slice C: real-app check (mmplayer on `ui.table`, branch exp/slice-c in both repos)
- exp/style + exp/table merged cleanly (ABI lock/generated files all `--check` clean, 162 fns). QuickJS now builds with `-Werror`:
  `drawgui_qjs_nocast` interface lib (`-Wno-old-style-cast`, C++ only) linked after `drawgui_warnings`.
- `ui.table` header is now styled by a default stylesheet (`.dg-th-row .dg-th .dg-sortable .dg-th-div`; theme tokens via `var()`,
  `:hover/:active` on sortable header cells and dividers); `headerBackground` option kept as inline override. New `t.resize(w, h)`;
  fixed `setKeys` wrapper (it never passed `count`). Per-row JS `states` of trimmed roots still leak (needs a native "root released" hook).
- mmplayer (all-songs / playlist / album-group view) now uses `ui.table` with 20k fake tracks (MMPLAYER_BENCH=20000, dummy driver, Release, Adwaita Sans):
  scroll 1.40 ms/frame (idle frame 0.11 ms), 945 nodes, show 20k rows 118 ms, sort title/artist/album/duration 212/166/149/22 ms
  (JS sort + setKeys + rebind; the sort itself dominates), startup indistinguishable from main (smoke test 2.32 s both, sleep-bound).
- API friction found: (1) `ui.table` needs fixed px width/height: no grow/percent, app must read `dg_node_get_rect` of a host box and call
  `resize` on `window_resized` (0 before the first layout -> size estimate); (2) `bind` gets only the cell box: no row root, so no row-level class,
  `:hover`/`:selected` row styling or row background (the "playing" class is set on all 5 cells of the row); (3) no selection API on the table
  (`dg_list_get/set_selected` on the inner list); (4) no cell-level icon/cover from an image id (`dg_node_set_image_data` only), so the old cover thumbs
  were dropped from the main table; (5) the app's own PAL colours vs theme tokens: styles must be re-expressed as tokens or the sheet fights `paint()`;
  (6) sorting is app-side with 3 states needing manual `setSort(-1)`; (7) vertical scrollbar is clipped by the 12 px hscroll gutter / off-screen when wide;
  (8) `dg_node_set_class` has no `class` field in `append()` specs; (9) no way to read scroll offset / visible range (old covers.js workaround);
  (10) stylesheet load order: the table's default sheet is loaded on first `table()`, app overrides need to load after it.
