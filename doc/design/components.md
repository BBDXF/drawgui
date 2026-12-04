# Component architecture (decisions 9–12 of redesign-full.md)

Baseline: master @ 31e0710, ABI 0.18, 169 functions.

## 1. Layers
| Layer | Contents | Exposed? |
|---|---|---|
| 1 Primitives | box, text, image, icon, scroll, lazy, text_field, text_area | via components only (`DG_COMPONENT_BOX` etc. are also kinds) |
| 2 Built-ins | C++ classes composing primitives + behaviours + default stylesheet; may instantiate each other (Dropdown→Menu→Lazy list) | internal |
| 3 Interface | `dg_create/destroy/set_prop/get_prop/call/on` + provider | the whole public API |

## 2. API
```c
// Two ways to name a kind: enum value or registered name. kind != 0 wins;
// kind == DG_COMPONENT_BY_NAME (0) looks `name` up in the registry.
dg_node dg_create(dg_node parent, int kind, const char* name, const dg_prop_kv* init, int n);
int  dg_set_prop(dg_node, int prop, dg_value v);   // dg_value: tagged int/float/bool/str/color/ptr
int  dg_get_prop(dg_node, int prop, dg_value* out);
int  dg_call(dg_node, int method, const dg_value* args, int n, dg_value* ret);
int  dg_set_provider(dg_node, const dg_provider*);
int  dg_component_info(int kind, dg_component_desc* out); // name, props[], events[], methods[], parts[]
// def carries both a unique name ("my-song-row") and an enum value; pass
// def->kind = 0 to get one assigned (>= DG_COMPONENT_USER_BASE) in *out_kind.
// Built-ins are registered the same way (name + DG_COMPONENT_* value).
int  dg_register_component(const dg_component_def*, int* out_kind); // LAST
```
JS: `ui.create("table", {props})` or `ui.create(COMPONENT.TABLE, {props})` / generated sugar `ui.table(...)`; both forms go through the same registry (`dg_kind_by_name` / `dg_kind_name` map name ↔ value).

**Method surface: `dg_call` with global method ids, not a fixed generic set.** Justification: methods are few but component-specific (`sort_by`, `expand`, `set_selected`, `scroll_to`); a fixed set (scroll_to/open/close/focus) can't express them without growing, while `dg_call` adds zero functions per component, is introspectable per component (`methods[]`), and maps 1:1 to JS `node.call("open")`. Unsupported method → `DG_ERR_UNSUPPORTED`. Shared ids: `FOCUS, SCROLL_TO, OPEN, CLOSE, TOGGLE, SELECT, CLEAR, REFRESH, SORT_BY, EXPAND, COLLAPSE, ADD_ITEM, REMOVE_ITEM`.

## 3. Props (global numbering; each component declares subset)
| Group | Props |
|---|---|
| Common | ID, CLASS, NAME, TEXT, VALUE, CHECKED, DISABLED, VISIBLE, TOOLTIP, CACHE, + existing layout/style props (unchanged ids) |
| Range | MIN, MAX, STEP, VALUE |
| Selection | SELECTED (index/key), SELECTION_MODE, MULTI |
| Collection | COUNT, ROW_HEIGHT, COLUMNS, SORT_COLUMN, SORT_DIR, EXPANDED_KEYS |
| Overlay | OPEN, PLACEMENT, ANCHOR, MODAL |
| Group | GROUP (radio), ORIENTATION |
Arrays/strings (items, columns, menus) are props of type str/JSON blob or provider-supplied, never new functions.

## 4. Events (one struct)
`dg_event{ node, kind, key(i64 row key / -1), index, prop, value(dg_value), x,y, mods }`
Kinds: CHANGE (value edited), ACTIVATE (click/Enter/double-click row), SELECT, TOGGLE (checked/expanded), OPEN, CLOSE, SORT, RESIZE, SCROLL, FOCUS, BLUR, plus existing pointer/key raw kinds. Delivered through one `dg_on(node, kind, cb, ud)` / the existing queue.

## 5. Data provider (table, tree, grid, list, dropdown, menu)
```c
typedef struct { int (*count)(void*); int64_t (*key)(void*,int i);
  void (*bind)(void*, int i, int col, dg_node cell_root);  // fill cell via dg_set_prop
  int (*children)(void*,int i);  /* tree: depth/child-count, NULL otherwise */
  void* ud; } dg_provider;
```
Built on the existing lazy pool (keys give stable identity; rebind/insert/remove/move become `dg_call REFRESH/INSERT/REMOVE/MOVE`). Convenience: `DG_PROP_ITEMS` (string list) wraps a built-in static provider so simple dropdowns need no callbacks. Columns = child `column` descriptors declared via props/JSON.

## 6. Registry (kind → composition)
| Kind | Primitives / behaviours | Parts (styling) | Key props | Events | Methods |
|---|---|---|---|---|---|
| BOX/TEXT/IMAGE/ICON | itself | – | layout, TEXT, SRC | – | – |
| SCROLL | scroll | .scrollbar .thumb | SCROLL_X/Y | SCROLL | SCROLL_TO |
| TEXT_FIELD/AREA | text_field/area | .caret .selection .placeholder | TEXT, PLACEHOLDER, MAXLEN | CHANGE, ACTIVATE | FOCUS |
| BUTTON | box+text/icon, press | .label .icon | TEXT, DISABLED | ACTIVATE | FOCUS |
| CHECKBOX | box+press, toggle | .box .mark .label | CHECKED, TEXT | TOGGLE, CHANGE | TOGGLE |
| RADIO / RADIO_GROUP | like checkbox; group owns exclusivity+arrow keys | .dot .label | CHECKED, GROUP, VALUE | CHANGE, SELECT | SELECT |
| SWITCH | box, toggle, anim | .track .thumb | CHECKED | TOGGLE | TOGGLE |
| SLIDER | box, drag | .track .fill .thumb | MIN MAX STEP VALUE | CHANGE | – |
| PROGRESS | box | .track .bar | VALUE MIN MAX | – | – |
| DROPDOWN | button+popup+list | .field .arrow .popup .item | ITEMS, SELECTED | SELECT, CHANGE, OPEN, CLOSE | OPEN CLOSE |
| TABS | box row+box panel, key nav | .tab .panel .indicator | SELECTED | SELECT | SELECT, ADD_ITEM, REMOVE_ITEM |
| MENU / MENUBAR | popup+lazy list | .menu .item .sep .shortcut | ITEMS, OPEN | ACTIVATE, OPEN, CLOSE | OPEN CLOSE |
| POPUP | out-of-flow box on the layout root + backdrop part | .backdrop | PLACEMENT, OFFSET, MODAL, DISMISS, OPEN, CLOSE_REASON, anchor (`dg_popup_set_anchor`) | OPEN, CLOSE (reason) | OPEN([x,y]) CLOSE |
| TOOLTIP | popup+text | .tooltip | TEXT, PLACEMENT | OPEN, CLOSE | OPEN CLOSE |
| DIALOG | popup(modal)+box | .backdrop .title .body .buttons | OPEN, MODAL, TEXT | OPEN, CLOSE, ACTIVATE | OPEN CLOSE |
| LIST | lazy+scroll | .row | provider, SELECTED | SELECT, ACTIVATE | SCROLL_TO REFRESH |
| TABLE | scroll(h)+header+lazy body | .header .cell .row .resizer | provider, columns, SORT_* | SELECT, SORT, RESIZE, ACTIVATE | SORT_BY SCROLL_TO |
| TREE | lazy list + indent/chevron | .row .chevron .indent | provider(children), EXPANDED_KEYS | SELECT, TOGGLE, ACTIVATE | EXPAND COLLAPSE |
| GRID (lazy) | lazy, auto columns | .cell | provider, COLUMNS, ROW_HEIGHT | SELECT, ACTIVATE | SCROLL_TO |
| TITLEBAR | box, drag/window-control behaviours | .title .controls .close .min .max | TEXT | ACTIVATE | – |
| SPLITTER | box, drag | .handle | VALUE, ORIENTATION | CHANGE, RESIZE | – |
| (app) | `dg_register_component` | declared | declared | declared | declared |

## 7. ABI deltas
Removed (37 funcs): `dg_table_*`(7), `dg_tree_*`(7), `dg_list_*`(8), `dg_dropdown_*`(3), `dg_tabs_*`(3), `dg_menu_*`/`dg_menubar_*`(5), `dg_dialog_*`(4), plus per-type `dg_create_<type>` constructors, per-type setters (checked/value/text/…), and `dg_lazy_*` (11) folded into provider + `dg_call` (keep only `dg_lazy_get_stats`→ prop/call STATS).
Added (~9): `dg_create` (kept name, new signature), `dg_set_prop/get_prop` (existing, extended), `dg_call`, `dg_set_provider`, `dg_on`, `dg_component_info`, `dg_kind_by_name`, `dg_prop_by_name`, `dg_register_component`.
**Estimated final count: ~95 functions (from 169)**, remainder = window/app/loop/stylesheet/theme/render/text-measure/images/clipboard/IME/diagnostics. Exact count to be fixed at D3. Version → 0.19 (components, additive) then 1.0 at D (removal).

## 8. JS wrapper
As built in M10a (section 22): the component layer in `drawgui.js` is generated at module load from the registry (`dg_component_info/decl`, `dg_method_by_name`, `dg_prop_by_name`); there is no per-component JS logic. `ui.<kind>(parent, props)` -> `Node` wrapper; only conveniences (`createApp`, `model`, `provider`, declarative `mount/patch/h`-style builder) remain.

## 9. Migration tasks (~1h each, order)
| # | Task |
|---|---|
| M1 | Registry + `dg_create/set_prop/get_prop/call/on/component_info`, prop/method/event id tables, event struct; wrap existing 8 primitives. |
| M2 | Unified provider (`dg_set_provider`) over lazy pool; ITEMS static provider; unified event payload; `dg_prop_by_name`. |
| M2b | Data model (`dg_model`, section 13): keyed rows/typed columns/tree/sort/filter in C++, auto-refresh by key. |
| M3 | **TABLE** in C++ (header, resize, sort, selection, columns via provider); port ui.table. **Done (ABI 0.22, section 15).** |
| M4 | **RADIO + RADIO_GROUP** (exclusivity, arrow keys), then CHECKBOX/SWITCH in C++ on same toggle behaviour. **Done (ABI 0.23, section 16).** |
| M5 | BUTTON, SLIDER, PROGRESS, SPLITTER, TITLEBAR C++ (+ keyNav behaviour). |
| M6 | **LIST + TREE + lazy GRID (P-A6)** on provider. **Done (ABI 0.25, section 18).** |
| M7 | **Leftover:** TEXT_FIELD/TEXT_AREA stylesheet visuals (`.caret/.selection/.placeholder`, states) + overlay scrollbars (2-axis, stylable `.scrollbar/.thumb`, sticky child; A4 leftovers R13). |
| M8 | **C-phase popup layer** (anchor/placement, modal, outside-click, focus trap, z-order) — prerequisite for the next row. |
| M9 | **DROPDOWN, MENU/MENUBAR, TOOLTIP, DIALOG, TABS** on popup layer. **Done (ABI 0.28, section 21).** |
| M10 | JS thin generator + remove JS ui.* logic; update docs/examples. **Part a (generated layer, tests) done, section 22; part b (examples) open.** |
| M11 | **D-phase removal:** delete old `dg_table_*/tree_*/list_*/dropdown_*/tabs_*/menu*/dialog_*`/per-type fns/lazy_*, bump ABI, tests/goldens updated. |
| M12 | LAST: `dg_register_component` (+JS `ui.register`), example composite, introspection docs. |
Each task: old API remains until M11 (shim-free dual path), so master stays green.

## 10. mmplayer adaptation
mmplayer uses ui.table/lazyList/dropdown/dialog/menu via JS. Steps: keep old calls working until M11; after M10 swap to `ui.table({provider})`, `ui.dropdown`, `ui.dialog` (mechanical: setX calls → props, callbacks → `onSelect/onActivate`); playlist/library lists move to provider `bind` (same key semantics as lazy keys); style hooks move to fixed parts (`Table .row:selected`). Verify at M10 against mmplayer smoke, user acceptance on WSLg.

## 11. Known issue (unverified)
`text_input.verify_demo_scene` fails on ellipsis/underline checks — probably missing DejaVu font in this environment; not confirmed. Check before M7 so it isn't mistaken for a regression.

## 12. M1 as built: per-kind members, names, binding compatibility (ABI 0.19)
- **Declared per kind.** Each registered kind declares props, events, methods, parts; kinds inherit a shared base list (focus; click/focus_changed/blur/resized/key; width/height/background/disabled). A kind with a deeper base (table → list) just points `base` at another list (M3+). `dg_component_info` gives counts, `dg_component_decl(kind, DG_MEMBER_*, i)` walks them, `dg_component_supports(kind, DG_MEMBER_*, id)` is the cheap query (1/0).
- **Strict.** `dg_call(node, method…)` and `dg_on(node, event)` return `DG_ERR_UNSUPPORTED` when the node's kind doesn't declare the id (unknown/future ids included, no crash). `dg_on` is validate+subscribe only: events keep arriving on the existing queue (`dg_poll_events`/`dg_set_event_callback`); no per-node callback exists, hosts dispatch on `dg_event.node/kind`. Prop declarations are advisory (set_prop is not filtered yet).
- **Stable ids + names.** Methods (`DG_METHOD_*`), events (`DG_EVENT_*`), kinds (`DG_COMPONENT_*`) have append-only numeric ids in the ABI lock and snake_case names (`dg_method_by_name/name`, `dg_event_by_name/name`, `dg_kind_by_name/name`; name = lower-cased id suffix: "scroll_to", "text_changed", "text_field"). `dg_method_info(id, &dg_method_desc)` returns min/max args, arg types (`DG_VALUE_*`) and return type so bindings convert/validate generically. Prop names stay in the props table (`dg.prop_info`); `dg_prop_by_name` is not yet added.
- **JS.** `ui.create(parent, nameOrKind, props)`, `ui.call(node, "scroll_to", …)`, `ui.listen(node, "select", fn)` (validated), `ui.componentInfo`, `ui.component(...)` (wrapper whose sugar methods are only the declared ones), `ui.COMPONENT`. Note `dg_create` needs a live parent (the app comes from it); root nodes still use `dg_node_create`.
- Not in M1: `dg_event` struct unification, new event kinds (CHANGE/ACTIVATE…), `dg_register_component`, `dg_provider`. `dg_create` did not collide with an existing function.

## 13. Data model (M2b)
User-approved design. Three layers, pick the lowest-effort one that fits:
1. **ITEMS** - simple keyed `{key,text}` items for list/tabs/dropdown (`dg_set_items`, no callbacks; keys default to the index).
2. **Data model (`dg_model`)** - the component owns the data. Keyed rows, typed columns (`text`/`number`/`image`/`check`). Mutation by key: `add`/`addMany`/`update`/`remove`/`move`, `batch` (one refresh for many edits), `setRows(rows, keyFn)`. Tree mode: rows carry a parent key; an `expand` event lets the app supply lazy children. **Sort and filter are done in C++ by the component** through props `sort {field,dir}` and `filter` text (no app callback per compare). The component refreshes only the affected rows; selection, expanded set and scroll are tracked **by key** (survive sort/filter/updates). A per-column custom `bind` is still allowed for cells the typed columns do not cover.
3. **Raw provider** - low level pull `dg_set_provider` (count/key/type/bind over the lazy pool) for anything else; the model is built on it.

## 14. M2 as built (ABI 0.20)
- **Event payload.** `dg_event` gained `index` (int32), `key` (int64), `value` (double) (sizeof 56 -> 80). New shared kinds `CHANGE, ACTIVATE, SELECT, TOGGLE, OPEN, CLOSE, SORT, RESIZE, FOCUS` (existing `SCROLL`, `BLUR` are shared too). Queue-based (the QJS generator cannot bind C callbacks). Lists emit `SELECT` (and `ACTIVATE` on double-click/Enter) alongside the old `LIST_SELECT`, with index/key.
- **`dg_prop_by_name`** from a generated name table (gen_props).
- **`dg_set_provider(node, fn, user)`**: one pull callback `dg_provider_fn(node, op, index, cell, built, user)` with ops COUNT/KEY/TYPE/BIND (`DG_PROVIDER_*`), on LAZY kind (row estimate 24). `dg_call REFRESH` re-queries count+keys then rebinds. Table/tree kinds come later. Not available from JS (callback); JS uses ITEMS.
- **`dg_set_items(node, text)`** static provider: newline-separated lines, `key<TAB>text` or `text` (key = index).

### 13.1 Unified data layer (decision) and M2b as built (ABI 0.21)
`dg_model` is the data layer for **all** collection components; the layers in 13 collapse to: **ITEMS = shorthand that builds a one-column model** (done: `dg_set_items` creates a text model owned by the provider), model = the data, raw provider = low level escape.
- **Keys:** `uint64` non-zero (not strings): same key space as `dg_event.key` and `dg_provider_fn` KEY, cheap to hash/compare, QJS marshals them without BigInt below 2^53. The JS wrapper interns string keys (`keyFn` may return a string; `keyName()` maps back).
- **Columns:** `text`, `number` (float), `image` (image id), `check`, and **`user`** (opaque uint64/app handle: not drawn by default, not sortable, not filterable, exact bits kept; shown only through the column's custom bind).
- **Custom bind** `dg_model_set_bind(col, dg_model_bind_fn)`: called as `fn(model, key, index, col, cell, built, user)` on a BOX cell; read any column of the row with `dg_model_get_text/number/id(model, key, col)`. So a cover+title+artist cell is built from model data (e.g. from the `user` column) while other columns keep default cells and the model's sort/filter.
- **Multi-attach, per-view state:** a model attaches to several components at once (`dg_model_attach(list, model)` per component). Each attachment is a *view*: its own sort `{col, dir}`, filter (case-insensitive substring over chosen text/number columns), view index and selection/scroll (kept by key in the list). `dg_model_set_sort/set_filter/count/key_at/index_of/select_key/selected_key/scroll_to_key` take the `list`. Any model change refreshes all attached views; a cell update only rebuilds views whose sort/filter uses that column, otherwise it rebinds only if the row is in the materialised range. Batch (`dg_model_batch`) refreshes once at the end.
- **Tree:** `DG_MODEL_TREE`; `add(key, parent)`, `remove` drops the subtree, `move(key, parent, index)` (cycle = INVALID_ARGUMENT), `set_expanded`; children sort among siblings; a filter keeps ancestors of matches and expands them. Default cells indent the first text column and show `+`/`-`.
- **Leftovers fixed:** provider state lives on the node slot (freed with it; no pointer-keyed global map); `DG_PROP_ROW_HEIGHT` on a lazy list is its row estimate (default 24).
- **Not in C ABI:** `set_rows` (= clear + batched `add_many`/`set_*`, `ui.model().setRows`). Numbers are float (precision 2^24); sort is stable. Bench (20k rows, 3 cols, Release-ish unit build): load 7.7 ms, sort by text 5.5 ms, filter 1.2 ms, one-cell update ~1 ms (mmplayer JS sort ~150-200 ms).

### 13.2 Component -> model usage (validated on attach: error, never silent)
| Component | Model usage | Required on attach | Status |
|---|---|---|---|
| lazy list | one default cell per column, or custom bind | >= 1 drawable column (non-`user` or with bind), else INVALID_ARGUMENT | **done (M2b)** |
| list | first text column = row label; image column = icon | >= 1 text column | M4 |
| table | one column per model column; header click = view sort | >= 1 non-`user` column | M5 |
| tree | tree-mode model; text column = label | `DG_MODEL_TREE` + text column | M6 |
| grid | cells from image/text columns (+ custom bind) | image or text column or bind | M7 |
| tabs | one tab per row | text column (label) | M8 |
| dropdown | one option per row | text column | M8 |
| menu | tree-mode model; text label, check column = checkable | `DG_MODEL_TREE` + text column | M9 |
Kinds without collection support (`box`, `text_field`, ...) return `DG_ERR_UNSUPPORTED` today. A required column/mode missing returns `DG_ERR_INVALID_ARGUMENT` with `dg_last_error()` naming it.

## 15. TABLE (M3 as built, ABI 0.22)
- **Kind `table`** (`DG_COMPONENT_TABLE`, node type SCROLL_VIEW, h-scroll): composed in C++ (`src/abi/abi_table.cpp`) of a sticky `.header` row (one `.cell` per column + a `.resizer` divider) and a lazy body list (`.row`, `:hover/:selected` from the default sheet). Parts reachable with `dg_component_part(table, "header"|"body"|"inner"|"cell:N"|"resizer:N")`.
- **Columns:** `dg_set_columns(table, spec)` (optional first line `row_height=40 header_height=32`; per column a TAB line: title, width, min, max, flex, align l|c|r, flags `s` sortable / `f` fixed); `dg_get_columns` returns the live state (viewport width, sort col/asc, widths). Flex columns re-fill from the viewport width (the table handles its own RESIZED internally).
- **Rows:** `dg_model_attach(table, model)` (default cells per column type, a USER column needs a custom bind; header click sorts the *view*, selection/scroll by key), or `dg_set_provider(table, fn)` with `DG_PROVIDER_CELL` per cell (`built` = column, bit 0x40000000 when rebinding), or the host drives the `body` part with `dg_lazy_set` (what the JS `ui.table` does for its JS cell builders; QJS cannot bind C callbacks).
- **Events (node = the table):** `SELECT`/`ACTIVATE` (index, key), `SORT` (index = column, value 1 = ascending; queued after header click and `SORT_BY`), `RESIZE` (index = column, value = width; index -1 = flex refill). Header drag/click and viewport events are consumed internally (not queued for the host).
- **Methods:** `SORT_BY(col [, asc])`, `SCROLL_TO(key [, align])` (row index without a model), `SET_COLUMN_WIDTH(col, w)`, `REFRESH`. (Since 0.23 the QJS `dg_call` takes an array, so both are plain two-arg methods.)
- **JS:** `ui.table(app, parent, opts)` keeps its options (`columns`, `onSort/onResize/onSelect`, `rowClass`, `setSort/widths/setColumnWidth/cellOf/stateOf`...) and is now a thin wrapper over `ui.create("table")`; new `opts.model` shows a `ui.model`. Example 42 adapted unchanged in behaviour.
- **Bench (example 42, 100k rows, same machine/env, old JS table vs C++ table):** vscroll 1.27-1.9 vs 1.28-1.55 ms, hscroll 0.95-1.0 vs 0.79-0.82 ms, resize step ~1.95 vs ~1.9 ms - no regression (absolute numbers are higher than the earlier 0.37/0.22 on this host).
- Note: example 42 `--verify` pointer drags need a real display (`DISPLAY=:0`); under the dummy driver the drag check fails with the old JS table as well, and is occasionally flaky (~1 in 5) on X.

## 16. M4 as built (ABI 0.23)
- **Part 0, dg_call from QJS.** `dg.dg_call(node, method, argsArray|null) -> {status, ret}` is now hand-written (`dgq_manual.cpp`): each array element is converted by the method's `dg_method_info` signature (BOOL -> bits, else float); `ret` is a plain number/boolean or null. `SORT_BY(col, ascending)` and `SET_COLUMN_WIDTH(col, width)` are ordinary multi-arg methods; the `bits` hacks are gone. `ui.call(node, "name", ...args)` returns `ret`. JS-supplied provider/cell bind for TABLE via `dg_set_provider` is NOT done: it needs a C trampoline holding a JSValue per node with the lazy-pool scope rules (as `dg_lazy_set` does in `dgq_manual.cpp`); the table keeps using the JS-driven `dg_lazy_set` path. Cheap to add later, same shape as `manual_dg_lazy_set`.
- **Kinds** `CHECKBOX`, `SWITCH`, `RADIO`, `RADIO_GROUP` (`src/abi/abi_toggle.cpp`). Kind node = a row (`dg-checkbox-row`/`dg-control-row`); parts: `box` (alias `track`; toggle+focusable BOX keeping the `.dg-checkbox/.dg-radio/.dg-switch` classes so existing styles apply), `mark` (aliases `thumb`/`dot`/`indicator`), `label` (created by DG_PROP_TEXT). Props: CHECKED, TEXT (all), VALUE + RADIO_GROUP (radio), VALUE (group). `dg_node_get_checked(kind node)` and `dg_node_set_prop(CHECKED)` work on the kind node.
- **Events** (node = the kind node): pointer/Space/Enter on the box -> `CLICK` (retargeted from the box), `TOGGLE` + `CHANGE` (value 0/1) for checkbox/switch; `SELECT` + `CHANGE` (index, key) for a radio becoming selected, repeated on its group (value = key). Methods `TOGGLE` (queues events), `SELECT` (radio; group by key), new `GET_VALUE` (checkbox/switch 0/1, radio key, group selected key or -1). Props/`dg_set_prop` changes do not queue events.
- **Radio sets.** A radio created under a RADIO_GROUP joins it; otherwise `DG_PROP_RADIO_GROUP` n (default 0, per app) names the set. Exclusive; clicking the selected radio keeps it selected; Left/Up/Right/Down on a focused radio selects + focuses the previous/next (wrap, handled in C++, key event consumed). Radio key = VALUE, default its index in the set. Parts `next`/`prev` (radio) and `radio:N` (group) expose neighbours. `dg_set_items(group, "text\nkey<TAB>text")` builds the radios. Not done: attaching a `dg_model` to a group.
- **JS.** `ui.checkbox/radio/switch` are ~5-line wrappers over `create(kind)` and now return the kind node (not the inner box); `ui.radioGroup`, `ui.radioValue`, `ui.radioSelect/radioMove` (via `select`/`next`/`prev`). The JS radio set/`radioMeta`/row helpers were deleted; `ui.keyNav` stays as the generic helper for JS-built controls (still used by nothing in-tree except user code) until M5.

## 17. M5 as built (ABI 0.24)
- **Part 0, JS provider.** `dg_set_provider_ex(node, fn, user, release)` = `dg_set_provider` + a `release(user)` callback fired exactly once when the provider is replaced/cleared or the node (slot) is destroyed. The QuickJS binding `dg.dg_set_provider_ex(node, fn|null)` holds a `JSValue` per node in the trampoline (called as `fn(op, index, cell, built, node)`; returns count/key/type, ignored for BIND/CELL; exceptions are logged, 0 returned). `ui.provider(node, {count, key?, type?, bind?(i,cell,built), cell?(i,col,cell,rebind)})` works for LIST (`lazy`) and TABLE (cells, `built` = column | 0x40000000 on rebind), so a JS app can build custom cells (cover+title) on the C++ table. `ui.table` itself still uses its JS `lazyList` path (not migrated; mmplayer can use `ui.provider` on `ui.create(.., "table")`).
- **Kinds** (`src/abi/abi_controls.cpp`): `BUTTON` (pressable BOX, parts `label`/`icon` created on first use, CLICK also queues ACTIVATE), `SLIDER` (the native slider node: MIN_VALUE/MAX_VALUE/STEP/VALUE, arrows, PageUp/PageDown, Home/End and drag are runtime behaviour; every user change also queues CHANGE with `value`; `GET_VALUE`; parts track/fill/thumb alias the node), `PROGRESS` (native progress node: VALUE 0..1, INDETERMINATE = the runtime's endless sweep; no MIN/MAX), `SPLITTER` (BOX with parts `first`/`handle`/`second`; **DG_PROP_DIRECTION is the orientation** (no new ORIENTATION prop), DG_PROP_VALUE = first pane px; handle drag queues CHANGE + RESIZE, value = px; clamped to >= 20 px both sides), `TITLEBAR` (`dg_create` builds the window's `dg_titlebar_create` bar; TEXT = title; part `slot`; the caption buttons act by themselves and queue nothing - no ACTIVATE, and .title/.controls/.close/.min/.max are not exposed as parts).
- **JS.** `ui.button/progress/setProgress` are thin wrappers (behaviourBox/partBox/progress fill map deleted), new `ui.slider/splitter/splitterPanes/titlebar/titlebarSlot/provider`. `ui.keyNav` stays: it is the generic helper for JS-built controls and nothing in C++ replaces it cheaply.
- **Tests.** `tests/unit/test_abi_controls.cpp` injects real keys (`dg_debug_post_key`: slider Right/Left/Home/End/PageUp, radio Up/Down/Left/Right with wrap) and pointer events (button click, splitter drag through `dg_debug_warp_pointer` + `dg_debug_post_pointer_button`).

## 18. M6 as built (ABI 0.25)
- **Kinds** (`src/abi/abi_collections.cpp`), all a `DG_NODE_TYPE_LIST` (the lazy pool) fed by a `dg_model` view, `dg_set_provider[_ex]` or `dg_set_items`: `LIST` (SELECT/ACTIVATE (index, key), `SCROLL_TO(key)`, `SELECT(key)`, `REFRESH`), `TREE`, `GRID`. `DG_COMPONENT_LAZY` is unchanged (old APIs keep working).
- **Component-level props (ABI 0.26, replaces the 0.25 `dg_set_options` string bag).** A separate id range `DG_PROP_COMPONENT_BASE` (1024) + n, NOT in the render prop table (no render field): stored on the component, declared per kind (`dg_component_decl`), validated (`DG_ERR_UNSUPPORTED` when the kind does not declare it, `TYPE_MISMATCH` on a wrong `dg_value` type, `UNKNOWN_ID` for an unassigned id), written with `dg_node_set_prop` (text ones `dg_node_set_text`), read with `dg_node_get_prop` / `dg_node_get_prop_text`, introspected with `dg_prop_by_name` / `dg_prop_name` / `dg_prop_type`. Ids: tree `EXPANDED_KEYS` (text, comma keys) `LAZY`; grid `COLUMNS CELL_WIDTH CELL_HEIGHT MIN_CELL_WIDTH GAP_CELLS`; splitter `ORIENTATION`; progress `MIN MAX` (VALUE is then in min..max); list/tree/grid read-only `COUNT SELECTED`; `ROW_HEIGHT` stays a render prop. JS: `ui.set/ui.get` (`setProp` still works for render props). `dg_set_options/dg_get_options` were removed (unreleased 0.25; the lock entries were deleted deliberately).
- **TREE.** Needs a `DG_MODEL_TREE` model (a flat one: `dg_model_attach` = INVALID_ARGUMENT). Default rows: `.indent` box (16 px/level), `.chevron` label (drag-enabled; glyph by state), then the label. Pressing the chevron, or Left/Right on the focused tree (key events), toggles the selected/clicked row and queues `TOGGLE` (index, key, value 1 expanded); Left on a collapsed row selects the parent, Right on an expanded one its first child. Methods `EXPAND/COLLAPSE([key])`. `lazy=1`: childless rows that were never expanded show a chevron; the first expand queues `TOGGLE` and the host adds children (`dg_model_add(parent)`). Selection, expanded set and scroll are by key (`dg_model_set_expanded` also works). Legacy `+`/`-` text rows stay for non-TREE kinds.
- **GRID.** Lazy rows each hold `cols` cells (`.grid-row` / `.cell.grid-cell`, `selected` class on the chosen one, `:hover`); cell width fixed (`cell_width`), stretched (`min_width`) or `columns=N`; columns follow the viewport (RESIZED, rows rebuilt only when columns/size change). Provider/model are indexed by *cell* (`DG_PROVIDER_BIND` per cell, `built` -1 first time). The runtime's own row selection is swallowed; selection is the grid's: by key, 2D Left/Right/Up/Down/Home/End/PageUp/PageDown (key events), Enter and a second press within 500 ms queue `ACTIVATE`, `SELECT` has index = cell index, key. `dg_model_scroll_to_key/select_key/selected_key` and sort/filter go through the grid hooks.
- **Fix found on the way.** `install_provider` kept a `NodeSlot*` across `lazy_set`, which builds row nodes on a live, sized list and may reallocate the slot storage (the provider was silently lost).
- **ui.table** now drives its JS cells through `ui.provider` on the C++ table (`DG_PROVIDER_CELL`); the JS lazyList path is gone for tables. `stateOf(row)` is the last bind of that row (undefined outside the materialised range), `rowClass` is applied in the cell bind (also on pure scroll) and on `rebind()`/`setCount()`.
- **JS.** `ui.list/tree/grid` (thin wrappers: items/model/provider, onSelect/onActivate/onToggle), `ui.set/get`.
- **Tests.** `tests/unit/test_abi_collections.cpp`: injected keys (tree Left/Right, grid arrows/Home/End/Enter), pointer (tree chevron, grid cell), by-key selection across sort/resize, lazy tree children, 20k-cell grid scroll bench (~0.15 ms per step measured as scroll+layout without paint, 5 cols x 4000 rows, dummy driver). `qjs.unit` covers the wrappers.
- Note for tests: a list/grid under a plain BOX root needs explicit root size (a BOX defaults to 120 px).

## 19. M7 as built (ABI 0.26)
- **Text editors on the stylesheet.** `TextField` / `TextArea` boxes and their composed parts are painted by the default stylesheet (`src/app/style_layer.cpp`), not hard-coded: box `TextField, TextArea` (fill color.control, border color.border-strong, radius), slots `:hover :focus :disabled`; parts `.content .selection .underline .placeholder .caret` (type `Part`, mirror the owner's state). New token `color.text-selection` (id 57; primary at partial alpha, set in every preset). The root and part widgets are `Widget::styled`; `restyle_editors` only re-syncs the placeholder (theme switch goes through `style_restyle_all`). `EditorPalette` keeps only metrics.
- **TEXT_AREA scrollbars** are the shared `compose_overlay_scrollbars` (`.scrollbar` / `.thumb`); the old gutter is gone (wrap width = width - 2 * inset; the bar floats over the right inset).

## 20. M8 as built (ABI 0.27)
- **Engine.** `BoxStyle::out_of_flow`: a child of any container that takes no space in the parent's flow and is placed like a kAbsolute child (`left/top/right/bottom`) against the parent's whole box (`place_absolute`, shared with kAbsolute). The popup layer is NOT a covering layer node (a full-window box would swallow every hit test): each open popup (and, only when modal, its backdrop) is an out-of-flow child of the layout root, moved to the end (`Window::raise_overlay`) so later = above. New window taps: `Window::set_key_tap` / `set_pointer_tap` (see every event first, true = consumed) and `enter_focus_scope/exit_focus_scope/focus_first_in`.
- **POPUP kind** (`src/abi/abi_popup.cpp`, id 22). `dg_create(parent, POPUP)` builds a column BOX (class `dg-popup`: surface, border, radius, shadow in the default stylesheet) hidden until opened; the children you add are the content. `OPEN()` at the anchor (`dg_popup_set_anchor`; centred in the window without one), `OPEN(x, y)` at a window point, `CLOSE`; props `PLACEMENT` (`DG_PLACEMENT_*`: bottom-start/bottom/bottom-end/top-start/top/top-end/left/right/auto), `OFFSET` (4), `MODAL`, `DISMISS` (1), `OPEN` (write opens/closes), read-only `CLOSE_REASON`. Placement flips to the opposite side when it does not fit, then shifts into the window; `popup_tick` (end of `dg_wait_events`, pumping again when it changed something) recomputes it from the anchor's live rect, so a moved anchor / resized window repositions it. Content is measured at its first layout before being shown (opacity 0 until placed).
- **Dismissal.** A primary/any press outside the topmost popups (`DISMISS` on) closes them with `DG_CLOSE_OUTSIDE` and is consumed (so a click on the anchor toggles instead of reopening); a press inside a lower popup stops the scan and passes through. A modal popup consumes every outside press and shows a scrim `backdrop` (part, also blocks hover/wheel below). Escape closes the topmost dismissible popup (`DG_CLOSE_ESCAPE`). Closes requested by input are executed in `popup_tick`, never inside the dispatch. CLOSE event: `index = value = DG_CLOSE_*`; OPEN event on open.
- **Stack.** Opening raises the popup; a popup whose anchor lies inside an open popup is its child and closes with it (`DG_CLOSE_PARENT`, children first). Removing an open popup closes it and removes its backdrop.
- **Focus.** On open the focused node is remembered and focus moves to the first focusable inside (after its first layout); modal also enters a modal focus scope (Tab trapped, clicks elsewhere refused). On close the scope is left (re-entered for a remaining modal popup) and focus is restored. Not done: non-modal popups do not trap Tab; no pass-through ("tooltip") mode; the root's own padding is ignored for the point API (coordinates are window pixels); DROPDOWN/MENU kinds are M9.
- **JS.** `ui.popup(parent, {anchor, placement, offset, modal, dismiss, onOpen, onClose})`, `ui.popupOpen/popupClose/popupAnchor`, `ui.get(node, "open")`. Example `examples/43_js_popup` (honours `DG_FONT_DIR` / `DG_FONT_FAMILY`; `DG_SHOT=dir` writes a screenshot). Known, not from this task: `ui.tree({rowHeight})` throws `set row_height: status -9`, and tree rows in the example render tall with centred text.
- **Tests.** `tests/unit/test_abi_popup.cpp` (injected pointer + keys: outside click, inside press, Escape, flip/shift, nested close, modal block + focus trap/restore, anchor move, removal), `qjs.unit` wrapper test.

## 21. M9 as built (ABI 0.28)
- **Kinds** (`src/abi/abi_overlay.cpp`, ids 23-28): `DROPDOWN`, `MENU`, `MENUBAR`, `TOOLTIP`, `DIALOG`, `TABS`, composed in C++ from BOX/label nodes, POPUP kinds and a model. Items = `dg_set_items` (ITEMS, own model: text / shortcut text / flags columns), `dg_model_attach` (the first text column, menus a tree-mode model; second text column = shortcut, first number column = flags 1 disabled / 2 separator) or `ADD_ITEM`/`REMOVE_ITEM` (dropdown/tabs). The model is attached to a hidden LIST data node, so views/refresh by key are the existing machinery; the component re-reads rows on every change.
- **ITEMS lines for menus:** `[>...>][key<TAB>]label[<TAB>shortcut[<TAB>d]]` (each `>` nests, label `-` = separator). Dialog items are its buttons (`key<TAB>label`).
- **DROPDOWN** parts `.field .arrow popup item:N`; Down/Enter/click opens, Up/Down/Home/End, Enter chooses, Esc closes (focus restored by the popup layer); typeahead (typed codepoint is delivered in `DG_EVENT_KEY.key` with `x = DG_KEY_OTHER` to focused key-events nodes that are no editors; 800 ms prefix buffer; a closed dropdown selects the match). `SELECT` + `CHANGE` (index, key), `OPEN`, `CLOSE`; methods `OPEN CLOSE SELECT GET_VALUE ADD_ITEM REMOVE_ITEM`.
- **MENU / MENUBAR:** one popup per level, submenus anchored on their row (PLACEMENT right), Right/Left open/close submenus (MENUBAR: Left/Right at the top level switch menus), Up/Down/Home/End skip separators/disabled rows, Enter/click on a leaf queues `ACTIVATE` (index, key, value = key) and closes everything. MENUBAR parts `title:N menu:KEY item:KEY`. `OPEN` at the anchor or `OPEN(x, y)`.
- **TOOLTIP:** non-modal popup (dismiss off, never swallows presses) shown after `DELAY` ms (default 500) of pointer rest over its PARENT (`Window::hovered_node`), hidden on leave; `dg_wait_events` wakes for the delay. `DG_PROP_TOOLTIP` (text) on any node creates one lazily (the existing `dg_node_set_tooltip` keeps working).
- **DIALOG:** modal popup centred in the window; parts `title body buttons button:N backdrop`; button -> `ACTIVATE` (key) then close; Esc / backdrop press -> `CLOSE` (reason); props `TEXT` (title), `BODY`.
- **TABS:** `.tab-bar` of `.tab` (+ `.indicator` part, class `selected`) and one `.panel` per tab (only the selected visible); click and Left/Right/Up/Down/Home/End (wrapping) select + focus; `SELECT` + `CHANGE`, method `SELECT(key)`.
- **Sizing note:** auto-width labels fill the available width in this engine, so overlay boxes get an explicit width from a text estimate (~8 px / Latin letter at 14 px; generous so labels never wrap). A real text-measure hook would replace it.
- **JS:** `ui.dropdown/menu/menubar/tooltip/dialog/tabs`, `ui.tabPanel/tabsAdd/tabsRemove/dialogBody`; there was no JS logic to remove for these. Example 43 shows them. Tests: `tests/unit/test_abi_overlays.cpp` (injected keys/text/pointer), `qjs.unit`.

## 22. M10a as built (JS component layer from the registry)
- **Generated at load time, not by gen_qjs.py:** `componentInfo(kind)` walks `dg_component_decl` (props via `dg_prop_name`, events, methods); `ctorOf(kind)` builds one `Node` subclass per kind whose prototype gets exactly the kind's declared methods as sugar (`table.sort_by(col, asc)`, `popup.open(x, y)`, `dropdown.select(key)`; names already on `Node` are not overridden). `ui.box/text/image/icon/scroll/lazy/textField/textArea/table/checkbox/radio/radioGroup/switch/button/slider/progress/splitter/titlebar/list/tree/grid/popup/dropdown/menu/menubar/tooltip/dialog/tabs(parent, props)` are one-line `create(parent, name, props)`; `ui.create(parent, nameOrKind, props)` is the general form (a user kind registered later works the same).
- **`Node`** = `{handle, kind}`: `set(name, v)` / `set({...})`, `get(name)`, `on(event, fn)` (validated with `dg_on`; undeclared -> `DG_ERR_UNSUPPORTED`), `call(method, ...args)`, `part(name)` (generic Node or null), `remove()`. Every raw helper (`ui.set/get/call/listen/on/setText/setProp`, `model.attach/count/...`, `append`) accepts a Node or a raw handle (`ui.unwrap`, `ui.wrap(e.node)`); events still carry raw handles.
- **Props by name** (camelCase -> snake_case): render props via `setProp` (type-converted from `dg.prop_info`), component props via `dg_prop_by_name`/`dg_prop_type` (enum names such as `placement: "top"`). Applied order: `rowHeight/headerHeight/columns` (table spec), `model`, `provider`, `items`, other props, `onXxx` handlers (`onSelect` -> `node.on("select")`), then `selected`/`expanded`. Special names: `items` (strings, `[key, text]`, or `{key,text,shortcut,disabled,separator,children}`), `model`, `provider`, `anchor`, `class` (keeps the kind's base class), `icon`, `toggle`, `group` (radio name), `expanded` (keys of the attached model), table `columns` (objects -> `dg_set_columns`). Per-kind aliases: slider `min/max`, splitter `size`, dropdown `placeholder`, dialog `title/buttons`, titlebar `title`, grid `minWidth/gap`.
- **`get`**: component props, plus `checked`, `text` and `value` (`GET_VALUE`); render props are not readable (ABI).
- **Deleted from drawgui.js:** `lazyList` (dg_lazy_* stay raw), the JS `table(app, parent, opts)` (`stateOf/cellOf/rowClass/setSort...`), `keyNav`, `radioValue/radioSelect/radioMove`, `setProgress`, `popupOpen/popupClose/popupAnchor`, `tabPanel/tabsAdd/tabsRemove`, `dialogBody`, `splitterPanes`, `titlebarSlot`, `getChecked/setChecked`, `component()`, all per-kind wrapper bodies. Replacements: methods (`popup.open()`), `part("panel:3")`, `node.get("checked")`. Table cells: `ui.table(parent, {columns, provider: {count, key, cell(i, col, cell, rebind)}})`; listen to `select/activate/sort/resize`.
- **Broken examples (part b rewrites):** `examples/41, 42, 43` JS mains that use the removed helpers (41 `lazyList`, 42 `ui.table(app, ...)`, 43 `popupOpen/tabsAdd/...`); mmplayer likewise.
- **Tooltip while a popup is open (checked, not a bug):** a tooltip shows on hover over any node the pointer reaches, with a dropdown/popup open; it does not show over nodes *covered* by an open popup (hover goes to the popup) or a modal backdrop - intended. Locked by `test_abi_overlays` ("tooltip shows on hover while a dropdown is open").
- **Tests:** `bindings/quickjs/tests/unit.js` has one case per kind (create, set/get, call, event received through injected pointer/key/text) in a second window; C++ tooltip case above.

## 23. Style: theme-driven visuals (binding rule) and the selector subset

**Binding rule.** Component colours and visuals follow the theme. Fix any visual problem through
theme tokens or the shared default stylesheet (`src/app/style_layer.cpp`), consistently across
all themes. Never special-case one component, and never hardcode colours in components or
examples.

**Supported selector subset** (anything else is dropped with a warning, see below):
type, `.class`, `#name`, `*`; compound selectors (`Box.a.b`); descendant (space) and child (`>`)
combinators; comma lists; **at most one pseudo-class, on the last compound only**:
`:hover :active :focus :checked :selected :disabled`. Not supported: two pseudos on one
compound (`:checked:hover`), a pseudo on an ancestor (`.box:checked .mark`), attribute selectors,
sibling combinators, pseudo-elements.

**`.checked` class approach.** Because a part cannot key off its ancestor's `:checked`, the
component mirrors the state as a class on the part (e.g. `.dg-checkbox .indicator.checked`,
`:disabled` then stacks as the one trailing pseudo, inherited from the box). Likewise write
`.dg-button .icon:disabled`, never `.dg-button:disabled .icon`.

**Loader diagnostics.** A dropped selector or declaration logs
`[dg style] warning: <sheet>:<line>: <reason>` to stderr (`Engine::set_warning_handler` captures
it). Only the bad declaration/selector is dropped; the rule's valid declarations still apply.
The default stylesheet must load with zero warnings (unit-tested).
