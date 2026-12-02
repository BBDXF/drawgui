# drawgui redesign (branch exp/composition) — source of truth

Status: P0 (this file, provider ABI skeleton, cache measurement). Supersedes
the sketches in `composition.md` where they differ.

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
  in `abi/drawgui.def.toml`): `dg_list_provider_fn(list,row,user)` is invoked on
  the UI thread during layout/scroll, before paint, to bind a row.
  Reentrancy: the callback may only touch the row subtree it is given
  (property/text/checked/image setters, `dg_list_template_row_child`). Other
  nodes, structural changes (`dg_node_remove/insert_before`), the event pump,
  `dg_window_close/set_root`, `dg_app_destroy` and other `dg_list_template_*`
  calls fail with `DG_ERR_REENTRANT`/invalid handle (+`dg_last_error`). Poll
  fallback (`DG_EVENT_ROW_BIND`, placeholder rows) stays for hosts without
  callbacks. drawgui_js wiring (JS function as provider) is **not done yet** (P1).
- Clone fidelity: with `build(i)` per row, template cloning is a stop-gap. The
  clone copies box/layout/style only (not user props, token bindings, tooltip,
  icon/image, checked). **Decision: skipped**; cloning is removed when the
  build(i) container lands.

## 3. ABI
No compatibility required; old APIs may be removed/renamed. Naming stays
`dg_*`/`DG_*`, generated from `def.toml` (+ lock regenerated). P0 folded
`dg_exp_*` into 0.9: `dg_list_template_{set,set_count,rebind,row_child,
set_provider,get_stats}`, `dg_node_get_row`, `DG_EVENT_ROW_BIND`,
`DG_ERR_REENTRANT`, `[[callback]]` typedefs in the generators (C-only for
gen_qjs). Handle lookup is now a hash map.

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
- Selectors: type (`Button`), `.class`, `#name`, pseudo-classes `:hover :active
  :focus :checked :selected :disabled`, descendant (`A B`) and child (`A > B`)
  combinators, comma lists. Cascade: specificity (id > class/pseudo > type),
  then source order; inline (node props) beats all.
- Inheritance for text props only (`color`, `font-*`, `text-*`, `line-height`).
- `var(--token)` bound to theme tokens (live: theme change re-resolves).
- Properties (CSS names → existing props): `background`, `color`, `border`,
  `border-radius`, `padding`, `margin`, `gap`, `font-*`, `opacity`,
  `box-shadow`, `width/height/min-*/max-*`, flex (`flex-direction, flex-grow,
  flex-shrink, align-items, justify-content`), `transform`.
- Not in subset: `@media`, `calc()`, attribute selectors, `!important`,
  `::before/::after`, animations beyond existing transitions.
- Incremental restyle: each node carries state dirty bits (hover/active/focus/
  checked/selected/disabled, class set, structure); a change restyles only the
  affected node/subtree via per-state rule buckets, not a full tree walk.
- Themes become stylesheet files (convertible from today's JSON).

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
