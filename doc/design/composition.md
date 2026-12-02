# Composition prototype: real subtrees inside List/Table rows, button content, slots

Status: **experiment** (branch `exp/composition`, nothing on master). Evaluates
whether controls can be freely composed — a Button / Checkbox inside a List or
Table row, arbitrary content in a Button, etc. — without giving up virtualisation
or the poll-based C ABI.

## 1. Model being tested

1. Controls are made of real child nodes; a control keeps only behaviour
   (click / select / focus / keys). Visible parts are *slots* with default content.
2. Virtualisation is a **container capability**: a virtual container + a *row
   template* subtree. drawgui clones the template only into the recycled pool rows
   (visible + spare), recycles on scroll and queues `ROW_BIND {row}`; the app fills
   the row's clones. The ABI stays poll-based. List = one template; Table =
   per-column cells in the template (+ shared column widths, not built).
3. **Bubbling**: events from nodes inside a row carry the row index and the container.
4. The existing fast data-row APIs (`dg_list_set_items`, `set_rows`, tables…)
   are untouched and keep working.

## 2. What the prototype contains

| Piece | Where |
|---|---|
| Template mode of `kList` (clone/recycle/bind/selection/keys/wheel/scrollbar all reuse the existing list ring-buffer pool) | `src/app/components/list.cpp`, `ListState::{templated,tmpl,clones}` in `src/app/state.h` |
| C++: `ListRef::set_row_template / set_row_count / rebind_rows / row_child`, `Window::row_context`, `events::RowBindEvent`, `ClickEvent::container` | `include/drawgui/app/{refs,window,events}.h` |
| Bubbling + "press inside a row keeps focus on the list" | `src/app/pointer.cpp`, `template_row_of()` |
| **Experimental** C ABI (hand written, not in `drawgui.def.toml`, not in the ABI lock/generators, `dg_exp_*`, `DG_EXP_EVENT_ROW_BIND`) | `include/drawgui/abi/drawgui_experimental.h`, `src/abi/abi_experimental.cpp` (+ 2 small hooks in `abi_impl.cpp`) |
| Demo / verify / bench / screenshot | `examples/34_c_composition` (ctest `c_composition.verify`) |

(b) *Button with arbitrary content* needed **no new code**: a `kButton` is already a
centring row container, so `Image + Box[Label, Label]` children work, and a click on
any of that content clicks the Button (verified). (c) *Table with per-column
templates* was **not** built (see §6); a row template with fixed-width cells already
gives the visual, but not header / shared column widths / sort.

### API sketch (C, experimental)

```c
dg_node_t* row = dg_node_create(app, DG_NODE_TYPE_BOX);   // the template: ordinary nodes
/* ... children: Checkbox(0) Box(1)[Label(2) Label(3)] Button(4)  -> pre-order indices */
int32_t clones;
dg_exp_vlist_set_template(list, row, /*row_height*/44, /*count*/10000, &clones);
dg_node_remove(row);                      // snapshot taken; template no longer needed

for (;;) { dg_wait_events(app, -1); n = dg_poll_events(app, ev, 64);
  for each e:
    case DG_EXP_EVENT_ROW_BIND:           // e->node = list, e->x = row
      set_text(dg_exp_vlist_row_child(list, e->x, 2), title_of(e->x));
      set_checked(dg_exp_vlist_row_child(list, e->x, 0), model[e->x].checked);
    case DG_EVENT_CLICK:                  // bubbled from inside a row: e->item = row
      if (dg_exp_node_row(e->node, &lst, &row) == DG_ERR_OK) { ... e->node is the Checkbox/Button clone }
    case DG_EVENT_LIST_SELECT: ...        // selection + Up/Down/Home/End/PageUp/PageDown are the list's
}
dg_exp_vlist_set_count(list, n);  dg_exp_vlist_rebind(list);   // data changed
```

### JS usage (sketch — the QuickJS binding is generated from the stable ABI, so
`dg_exp_*` is **not wired**; once it is, the shape would be)

```js
const tpl = ui.box({direction: "row", align: "center", gap: 10, padding: [0, 10]}, [
  ui.checkbox(), ui.box({direction: "column", grow: 1}, [ui.label(), ui.label({size: 11})]),
  ui.button("Del")]);
const list = ui.virtualList({rowHeight: 44, count: 10000, template: tpl});
list.onBind = (row, [check, , title, sub]) => { title.text = tracks[row].name; check.checked = tracks[row].on; };
list.onClick = (row, node) => { if (node === ...) remove(row); };     // bubbled, row index included
```

## 3. Measurements

Machine: this box, Release, CPU raster, SDL dummy driver, 10 000 rows, 470x440 list,
row height 44; one iteration = post wheel + `dg_wait_events(0)` (layout/paint) +
`dg_poll_events` + the app's bind work (template list: 3 `row_child` lookups,
2 `set_text`, 1 `set_prop` per bound row). `drawgui_c_composition --bench list|vlist 600`.

| scenario | avg | p50 | p95 | max | nodes | RSS |
|---|---|---|---|---|---|---|
| existing text LIST, 1 notch/frame (~0.9 row) | 171 µs | 157 | 241 | 489 | 45 | 49.4 MB |
| template list, 1 notch/frame (576 binds) | 345 µs | 325 | 453 | 715 | 237 | 49.5 MB |
| existing text LIST, 12 notches/frame (full pool turnover) | 160 µs | 156 | 187 | 382 | 45 | 49.4 MB |
| template list, 12 notches/frame (6 576 binds) | 353 µs | 343 | 414 | 696 | 237 | 49.2 MB |

* Template list costs ≈ 2x the plain list per scroll frame, both < 0.5 ms (frame
  budget 16 ms). Cost is independent of row count (pool is fixed at 32 slots).
* Node count: 237 for 10 000 rows (5 clones + the row = 6 nodes x 32 pool rows +
  list chrome), vs 45 for the plain list; **no growth with data size**. RSS is
  dominated by the process baseline, difference not measurable.
* `--verify` (ctest) covers: bounded node count, bind of visible rows only, checkbox
  / button clicks bubbling with the right row, selection + keyboard Down/End over
  10 000 rows, focus kept on the list after pressing a control inside a row, recycling
  without node growth, Button content slot.
* Not measured: first-frame latency of the bind round trip (see risks), Windows/macOS.

Screenshots: `/tmp/opencode/dgcompose/vlist-initial.png`, `vlist-scrolled.png`
(not committed; regenerate with `drawgui_c_composition --shot DIR` plus
`DG_FONT_DIR=/usr/share/fonts DG_FONT_FAMILY="Adwaita Sans"`).

## 4. What in the current architecture helps / blocks

**Helps**

* **Render tree / theme / restyle**: clones are normal `create()`-style records
  (`attach_new`), so hover/press/theme restyle (`restyle()` walks all records),
  tooltips, props and painting just work — no per-control row painter needed.
* **Hit testing**: `RenderTree::hit_test` + `WidgetSet::widget_at` already resolve
  the innermost interactive node and climb to its owner, so a Button in a row is
  hit before the row; presses on non-interactive row content fall through to the
  list's row selection unchanged.
* **Layout**: a `kLeaf` lays each pool row out as a real flex subtree (direction,
  gap, align, grow work in a row for free).
* **Existing virtual list** (`list_pool` ring buffer, `list_sync/list_scroll_by`,
  selection, key navigation, scrollbar) is ~all reusable: the prototype is ~350
  lines of core code.
* **Events**: `dg_event` already has `item`/`column`/`item_key`; bubbling reused them
  (no struct growth). Poll-based ABI needed no callbacks.

**Blocks / debt found**

1. **Layout is not virtualisation-aware.** Rows are laid out *at the origin* by the
   leaf every pass and then re-positioned by `list_reset()` (`resync_widgets` after
   `relaid`) via `set_local_bounds`. It works, but it is a hack: every relayout
   re-measures all 32 pool rows (O(pool x subtree)) and re-parks them, and I had to
   de-duplicate re-binds (`resync_list` binds only slots whose row really changed).
   A proper `LayoutKind::kVirtual` (lay out only materialised rows at their row
   offsets) is needed for the real thing; it also unlocks variable row heights
   (today fixed extent: `list_item_extent`).
2. **Focus**: `collect_focus_order` walks *every* node, so cloned buttons/checkboxes
   become Tab stops (x32 pool rows, with stale data). The prototype only keeps the
   keyboard on the list when pressing inside a row; the real design needs
   row-level roving focus (Tab enters a row, arrows move rows) or `tab_index = -1`
   for clones + "focus within row" rules.
3. **Pool is not trimmed** (min 32 rows from `compose_list`; all 32 are bound, not
   just the ~10 visible) and never shrinks (the engine has no cheap node removal for
   plain nodes).
4. **ABI handles are append-only and looked up linearly** (`find_node_handle` /
   `handle_of_clone` scan all node slots): fine for ~160 clones, but needs a hash
   map before a table with many cells (also an existing O(N) per-event cost).
5. **Clone fidelity**: only kind + box + style are snapshotted. Not cloned: a
   control's `user_props` (so a theme change can overwrite a caller colour on a clone),
   `$token` bindings, tooltips, checked state, icon/image sources, action scopes,
   `scroll_view`/`text_field`/other composite kinds (rejected with `kUnsupported`).
6. **Bind latency (hypothesis, not measured):** `ROW_BIND` is delivered by poll, i.e.
   after the frame that materialised the row was painted. A fast scroll can show one
   frame of stale row content. Mitigations: spare rows already bound; hold present
   until a pending bind round-trip returned (bounded by a deadline); or let the
   app declare "cheap" cells (plain text) that drawgui fills itself from the
   existing data-row path.
7. **Component state lives inside controls** (`ListState` also owns `items`; the
   template list wastes a `vector<string>(count)` of empty strings for sizing).
   Table/Tree/Tabs/Dropdown each have their own painter in `src/ui/control_visuals.cpp`
   (≈600 lines) that must be dismantled for the unified model.
8. Popups (dropdown menu, context menu) use a separate `PopupHost` tree — slots
   there need that host to own real nodes too.

## 5. Effort estimate and migration order (full rewrite)

Rough, one engineer who knows the codebase; excludes JS-binding polish and docs.

| # | Step | Est. |
|---|---|---|
| 0 | this prototype | done |
| 1 | Promote template List to the stable ABI (def.toml + generator + d.ts + QuickJS API, handle hash map, clone fidelity incl. `user_props`/tokens/tooltips/checked, focus rules, trim pool, row-height API, `kVirtual` layout) | 2-3 wk |
| 2 | Variable row heights + horizontal/grid virtualisation (optional, later) | 1-2 wk |
| 3 | Table = virtual container + per-column templates + shared header/column widths/resizing/sort indicator slot; keep `dg_table_set_cells` as the fast path implemented on top | 2 wk |
| 4 | Tree = virtual container + depth-indented template (expander as slot) | 1 wk |
| 5 | Tabs header slots (tab strip as real nodes), Dropdown item template + popup rows, Dialog header/footer slots (body already takes a node), Menu items | 2 wk |
| 6 | Make Button/Checkbox/Radio "parts" (indicator, label, icon) real slots with defaults; remove `control_visuals` painters | 1-2 wk |
| 7 | Tests, docs, theming review, migration of examples | 1-2 wk |

Total ≈ 9-13 person-weeks for everything; **a useful first release (steps 1 + 3)
is ≈ 4-5 weeks**, and the data-row APIs stay as is throughout.

Order rationale: List first (proves the container, bubbling, focus), Table next
(biggest user value, needs shared column widths), then Tree, then the small slot
conversions, and only last the visual painters are deleted.

## 6. Not done / out of scope of the prototype

(c) Table templates, QuickJS binding, header/column widths, variable row height,
horizontal lists, nested virtual containers, a11y, Windows/macOS runs, the
generator-checked ABI (`tools/gen_abi.py --check`, the ABI lock and symbol checks
do not know the `dg_exp_*` exports — run them before ever merging this), the full
test suite (only `c_composition.verify` was run, by request).

## 7. Risks

* **Bind staleness / frame latency** (§4.6) is the biggest UX risk of the
  poll-based round trip; needs the "hold present" or fast-path answer.
* Focus semantics inside rows (§4.2) are a product decision (row vs cell focus) as much
  as a technical one; getting it wrong breaks keyboard-only users.
* Fidelity of cloning (§4.5) — any property not snapshotted silently diverges; the
  production design should clone from a live template via the prop table, not a
  hand-written copy of `BoxStyle`/`NodeStyle`.
* Per-row node cost (6 nodes/row here, tens for real rows) x pool size sets the
  memory/relayout cost; pool trimming and `kVirtual` layout are not optional.
* ABI surface growth: slots + row template + bind + bubbling is a new family of
  concepts for every binding to expose.

## 8. Recommendation: **GO** (staged)

The model is feasible and cheap on the existing engine: 10 000 rows with real
Checkbox/Button/Label children cost 237 nodes, ~0.35 ms per scroll frame (2x the
plain list, far from any budget), all interaction (hit-test, theme, selection,
keyboard, scrollbar, bubbling) worked on the first attempt, and the data-row fast
paths are untouched. Proceed with step 1 (stable List template with `kVirtual`
layout + focus rules + handle map) and decide Table (step 3) only after the bind
latency question (§4.6) has been measured on a fast-scroll real-display run.
Do **not** start deleting the `control_visuals` painters until Table and Tree are
running on the new container.
