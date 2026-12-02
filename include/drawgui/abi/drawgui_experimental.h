/*
 * EXPERIMENTAL - composition prototype (branch exp/composition,
 * doc/design/composition.md). Hand-written, NOT part of the stable ABI, NOT
 * generated from abi/drawgui.def.toml and NOT covered by abi/drawgui_abi.lock.
 * Everything here may change or vanish.
 *
 * Template lists: a DG_NODE_TYPE_LIST whose rows are real subtrees. The app
 * builds ONE row template (a BOX with Label/Button/Checkbox/Image/Box
 * children, any nesting); drawgui clones it into the recycled pool rows only
 * (visible rows + a few spare), and announces every (re)assigned row with
 * DG_EXP_EVENT_ROW_BIND so the app can fill the clones with that row's data
 * (dg_node_set_text / DG_PROP_CHECKED ... on the nodes dg_exp_vlist_row_child()
 * returns). Events from controls inside a row are bubbled: a DG_EVENT_CLICK
 * on a cloned Button/Checkbox carries the ROW in dg_event.item, and
 * dg_exp_node_row() names the owning list. Selection, keyboard (Up/Down/
 * Home/End/Page*), the wheel and the scrollbar are the LIST's; a press on a
 * control inside a row keeps keyboard focus on the list.
 */

#ifndef DRAWGUI_ABI_DRAWGUI_EXPERIMENTAL_H
#define DRAWGUI_ABI_DRAWGUI_EXPERIMENTAL_H

#include "drawgui/abi/drawgui.h"

#ifdef __cplusplus
extern "C" {
#endif

/* dg_event.kind: the list `node` shows row `x` in a pool slot whose clones hold */
/* stale data - fill them now. Queued for each newly materialised row (scroll, */
/* resize, set_template/set_count/rebind). */
#define DG_EXP_EVENT_ROW_BIND 0x7001u

/* Makes `list` (DG_NODE_TYPE_LIST) a template list of `count` rows of */
/* `row_height` px. `row_template` is a live BOX: its layout props (direction, */
/* gap, padding, align) become the row's, its descendants are cloned per pool */
/* row (snapshot - the template may be removed afterwards). *out_clones (may be */
/* NULL) = number of cloned descendants, i.e. the index space of */
/* dg_exp_vlist_row_child() (pre-order, 0-based). Queues ROW_BIND for visible rows. */
DG_EXPORT int32_t dg_exp_vlist_set_template(dg_node_t* list, dg_node_t* row_template,
                                            int32_t row_height, int32_t count,
                                            int32_t* out_clones);
/* New row count (data added/removed); queues ROW_BIND for visible rows. */
DG_EXPORT int32_t dg_exp_vlist_set_count(dg_node_t* list, int32_t count);
/* Queues ROW_BIND for every visible row (the app's data changed). */
DG_EXPORT int32_t dg_exp_vlist_rebind(dg_node_t* list);
/* The handle of clone `index` inside the pool row currently showing `row`; NULL */
/* when the row is not materialised right now. */
DG_EXPORT dg_node_t* dg_exp_vlist_row_child(dg_node_t* list, int32_t row, int32_t index);
/* The template list and row a node inside a row lives in (either out may be */
/* NULL). DG_ERR_NOT_APPLICABLE outside a template list. */
DG_EXPORT int32_t dg_exp_node_row(dg_node_t* node, dg_node_t** out_list, int32_t* out_row);

#ifdef __cplusplus
}
#endif

#endif
