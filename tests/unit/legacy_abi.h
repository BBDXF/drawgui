// Test-only shim (M11a): the per-type C ABI functions were removed from the public ABI (ABI 0.29).
// These tests still exercise the internal implementations they used to reach, so they call the
// dg::abi:: functions directly (same exception -> error-code mapping as the old trampolines).
// New tests should use dg_create/dg_set_prop/dg_call/dg_model_*/dg_set_provider instead.
#pragma once
#include <exception>
#include <new>
#include "drawgui/abi/drawgui.h"
#include "abi/abi_impl.h"

namespace legacy_abi {

inline int32_t dg_list_set_items(dg_node_t* node, const char* const* items,
                                               uint32_t count, int32_t item_height) {
  try {
    return dg::abi::list_set_items(node, items, count, item_height);
  } catch (const std::bad_alloc&) {
    return DG_ERR_OOM;
  } catch (...) {
    return DG_ERR_INTERNAL;
  }
}

inline int32_t dg_list_update_items(dg_node_t* node, uint32_t first,
                                                  const char* const* items, uint32_t count,
                                                  int32_t total) {
  try {
    return dg::abi::list_update_items(node, first, items, count, total);
  } catch (const std::bad_alloc&) {
    return DG_ERR_OOM;
  } catch (...) {
    return DG_ERR_INTERNAL;
  }
}

inline int32_t dg_list_get_selected(dg_node_t* node) {
  try {
    return dg::abi::list_get_selected(node);
  } catch (const std::bad_alloc&) {
    return DG_ERR_OOM;
  } catch (...) {
    return DG_ERR_INTERNAL;
  }
}

inline int32_t dg_list_set_selected(dg_node_t* node, int32_t index) {
  try {
    return dg::abi::list_set_selected(node, index);
  } catch (const std::bad_alloc&) {
    return DG_ERR_OOM;
  } catch (...) {
    return DG_ERR_INTERNAL;
  }
}

inline int32_t dg_menu_open(dg_window_t* window, dg_node_t* anchor, int32_t x,
                                          int32_t y, const char* const* labels,
                                          const uint32_t* flags, uint32_t count) {
  try {
    return dg::abi::menu_open(window, anchor, x, y, labels, flags, count);
  } catch (const std::bad_alloc&) {
    return DG_ERR_OOM;
  } catch (...) {
    return DG_ERR_INTERNAL;
  }
}

inline int32_t dg_menu_close(dg_window_t* window) {
  try {
    return dg::abi::menu_close(window);
  } catch (const std::bad_alloc&) {
    return DG_ERR_OOM;
  } catch (...) {
    return DG_ERR_INTERNAL;
  }
}

inline int32_t dg_dropdown_set_items(dg_node_t* node, const char* const* items,
                                                   uint32_t count) {
  try {
    return dg::abi::dropdown_set_items(node, items, count);
  } catch (const std::bad_alloc&) {
    return DG_ERR_OOM;
  } catch (...) {
    return DG_ERR_INTERNAL;
  }
}

inline int32_t dg_dropdown_get_selected(dg_node_t* node) {
  try {
    return dg::abi::dropdown_get_selected(node);
  } catch (const std::bad_alloc&) {
    return DG_ERR_OOM;
  } catch (...) {
    return DG_ERR_INTERNAL;
  }
}

inline int32_t dg_dropdown_set_selected(dg_node_t* node, int32_t index) {
  try {
    return dg::abi::dropdown_set_selected(node, index);
  } catch (const std::bad_alloc&) {
    return DG_ERR_OOM;
  } catch (...) {
    return DG_ERR_INTERNAL;
  }
}

inline int32_t dg_dialog_open(dg_window_t* window, const char* title,
                                            const char* body, const char* const* buttons,
                                            uint32_t count, int32_t default_button,
                                            int32_t cancel_button) {
  try {
    return dg::abi::dialog_open(window, title, body, buttons, count, default_button, cancel_button);
  } catch (const std::bad_alloc&) {
    return DG_ERR_OOM;
  } catch (...) {
    return DG_ERR_INTERNAL;
  }
}

inline int32_t dg_dialog_close(dg_window_t* window) {
  try {
    return dg::abi::dialog_close(window);
  } catch (const std::bad_alloc&) {
    return DG_ERR_OOM;
  } catch (...) {
    return DG_ERR_INTERNAL;
  }
}

inline dg_node_t* dg_tabs_add(dg_node_t* node, const char* label,
                                            int32_t disabled) {
  try {
    return dg::abi::tabs_add(node, label, disabled);
  } catch (const std::bad_alloc&) {
    return nullptr;
  } catch (...) {
    return nullptr;
  }
}

inline int32_t dg_tabs_get_selected(dg_node_t* node) {
  try {
    return dg::abi::tabs_get_selected(node);
  } catch (const std::bad_alloc&) {
    return DG_ERR_OOM;
  } catch (...) {
    return DG_ERR_INTERNAL;
  }
}

inline int32_t dg_tabs_set_selected(dg_node_t* node, int32_t index) {
  try {
    return dg::abi::tabs_set_selected(node, index);
  } catch (const std::bad_alloc&) {
    return DG_ERR_OOM;
  } catch (...) {
    return DG_ERR_INTERNAL;
  }
}

inline int32_t dg_tree_set_items(dg_node_t* node, const char* const* labels,
                                               const int32_t* depths, const uint32_t* flags,
                                               uint32_t count) {
  try {
    return dg::abi::tree_set_items(node, labels, depths, flags, count);
  } catch (const std::bad_alloc&) {
    return DG_ERR_OOM;
  } catch (...) {
    return DG_ERR_INTERNAL;
  }
}

inline int32_t dg_tree_get_selected(dg_node_t* node) {
  try {
    return dg::abi::tree_get_selected(node);
  } catch (const std::bad_alloc&) {
    return DG_ERR_OOM;
  } catch (...) {
    return DG_ERR_INTERNAL;
  }
}

inline int32_t dg_tree_set_selected(dg_node_t* node, int32_t index) {
  try {
    return dg::abi::tree_set_selected(node, index);
  } catch (const std::bad_alloc&) {
    return DG_ERR_OOM;
  } catch (...) {
    return DG_ERR_INTERNAL;
  }
}

inline int32_t dg_tree_set_expanded(dg_node_t* node, int32_t index,
                                                  int32_t expanded) {
  try {
    return dg::abi::tree_set_expanded(node, index, expanded);
  } catch (const std::bad_alloc&) {
    return DG_ERR_OOM;
  } catch (...) {
    return DG_ERR_INTERNAL;
  }
}

inline int32_t dg_table_set_columns(dg_node_t* node, const char* const* titles,
                                                  const float* widths, const uint32_t* units,
                                                  const uint32_t* flags, uint32_t count) {
  try {
    return dg::abi::table_set_columns(node, titles, widths, units, flags, count);
  } catch (const std::bad_alloc&) {
    return DG_ERR_OOM;
  } catch (...) {
    return DG_ERR_INTERNAL;
  }
}

inline int32_t dg_table_set_cells(dg_node_t* node, const char* const* cells,
                                                uint32_t count, uint32_t rows) {
  try {
    return dg::abi::table_set_cells(node, cells, count, rows);
  } catch (const std::bad_alloc&) {
    return DG_ERR_OOM;
  } catch (...) {
    return DG_ERR_INTERNAL;
  }
}

inline int32_t dg_table_get_selected(dg_node_t* node) {
  try {
    return dg::abi::table_get_selected(node);
  } catch (const std::bad_alloc&) {
    return DG_ERR_OOM;
  } catch (...) {
    return DG_ERR_INTERNAL;
  }
}

inline int32_t dg_table_set_selected(dg_node_t* node, int32_t row) {
  try {
    return dg::abi::table_set_selected(node, row);
  } catch (const std::bad_alloc&) {
    return DG_ERR_OOM;
  } catch (...) {
    return DG_ERR_INTERNAL;
  }
}

inline int32_t dg_table_set_sort_indicator(dg_node_t* node, int32_t column,
                                                         int32_t ascending) {
  try {
    return dg::abi::table_set_sort_indicator(node, column, ascending);
  } catch (const std::bad_alloc&) {
    return DG_ERR_OOM;
  } catch (...) {
    return DG_ERR_INTERNAL;
  }
}

inline int32_t dg_list_set_rows(dg_node_t* node, const char* const* texts,
                                              const char* const* secondaries,
                                              const uint32_t* icons, const uint32_t* flags,
                                              const uint32_t* trailing_actions, uint32_t count,
                                              int32_t item_height) {
  try {
    return dg::abi::list_set_rows(node, texts, secondaries, icons, flags, trailing_actions, count, item_height);
  } catch (const std::bad_alloc&) {
    return DG_ERR_OOM;
  } catch (...) {
    return DG_ERR_INTERNAL;
  }
}

inline int32_t dg_list_set_row_actions(dg_node_t* node, const uint32_t* icons,
                                                     const char* const* tooltips,
                                                     uint32_t count) {
  try {
    return dg::abi::list_set_row_actions(node, icons, tooltips, count);
  } catch (const std::bad_alloc&) {
    return DG_ERR_OOM;
  } catch (...) {
    return DG_ERR_INTERNAL;
  }
}

inline int32_t dg_list_row_checked(dg_node_t* node, int32_t row) {
  try {
    return dg::abi::list_row_checked(node, row);
  } catch (const std::bad_alloc&) {
    return DG_ERR_OOM;
  } catch (...) {
    return DG_ERR_INTERNAL;
  }
}

inline int32_t dg_tree_set_items_ex(dg_node_t* node, const char* const* labels,
                                                  const int32_t* depths, const uint32_t* flags,
                                                  const uint32_t* icons,
                                                  const char* const* secondaries,
                                                  uint32_t count) {
  try {
    return dg::abi::tree_set_items_ex(node, labels, depths, flags, icons, secondaries, count);
  } catch (const std::bad_alloc&) {
    return DG_ERR_OOM;
  } catch (...) {
    return DG_ERR_INTERNAL;
  }
}

inline int32_t dg_tree_row_checked(dg_node_t* node, int32_t index) {
  try {
    return dg::abi::tree_row_checked(node, index);
  } catch (const std::bad_alloc&) {
    return DG_ERR_OOM;
  } catch (...) {
    return DG_ERR_INTERNAL;
  }
}

inline int32_t dg_table_set_cells_ex(dg_node_t* node, const char* const* cells,
                                                   const uint32_t* icons, const uint32_t* flags,
                                                   uint32_t count, uint32_t rows) {
  try {
    return dg::abi::table_set_cells_ex(node, cells, icons, flags, count, rows);
  } catch (const std::bad_alloc&) {
    return DG_ERR_OOM;
  } catch (...) {
    return DG_ERR_INTERNAL;
  }
}

inline int32_t dg_table_cell_checked(dg_node_t* node, int32_t row,
                                                   int32_t column) {
  try {
    return dg::abi::table_cell_checked(node, row, column);
  } catch (const std::bad_alloc&) {
    return DG_ERR_OOM;
  } catch (...) {
    return DG_ERR_INTERNAL;
  }
}

inline int32_t dg_list_set_row_keys(dg_node_t* node, const uint64_t* keys,
                                                  uint32_t count) {
  try {
    return dg::abi::list_set_row_keys(node, keys, count);
  } catch (const std::bad_alloc&) {
    return DG_ERR_OOM;
  } catch (...) {
    return DG_ERR_INTERNAL;
  }
}

inline int32_t dg_tree_set_item_keys(dg_node_t* node, const uint64_t* keys,
                                                   uint32_t count) {
  try {
    return dg::abi::tree_set_item_keys(node, keys, count);
  } catch (const std::bad_alloc&) {
    return DG_ERR_OOM;
  } catch (...) {
    return DG_ERR_INTERNAL;
  }
}

inline int32_t dg_table_set_row_keys(dg_node_t* node, const uint64_t* keys,
                                                   uint32_t count) {
  try {
    return dg::abi::table_set_row_keys(node, keys, count);
  } catch (const std::bad_alloc&) {
    return DG_ERR_OOM;
  } catch (...) {
    return DG_ERR_INTERNAL;
  }
}

inline int32_t dg_menubar_set_menus(dg_node_t* node, const char* const* titles,
                                                  const uint32_t* entry_counts,
                                                  uint32_t menu_count,
                                                  const char* const* labels,
                                                  const char* const* shortcut_labels,
                                                  const uint32_t* flags,
                                                  const int32_t* commands,
                                                  uint32_t entry_total) {
  try {
    return dg::abi::menubar_set_menus(node, titles, entry_counts, menu_count, labels, shortcut_labels, flags, commands, entry_total);
  } catch (const std::bad_alloc&) {
    return DG_ERR_OOM;
  } catch (...) {
    return DG_ERR_INTERNAL;
  }
}

inline int32_t dg_menubar_set_entry(dg_node_t* node, int32_t menu, int32_t item,
                                                  const char* label, const char* shortcut_label,
                                                  uint32_t flags, int32_t command) {
  try {
    return dg::abi::menubar_set_entry(node, menu, item, label, shortcut_label, flags, command);
  } catch (const std::bad_alloc&) {
    return DG_ERR_OOM;
  } catch (...) {
    return DG_ERR_INTERNAL;
  }
}

inline int32_t dg_menu_open_ex(dg_window_t* window, dg_node_t* anchor, int32_t x,
                                             int32_t y, const char* const* labels,
                                             const uint32_t* flags,
                                             const char* const* shortcut_labels,
                                             const int32_t* commands, uint32_t count) {
  try {
    return dg::abi::menu_open_ex(window, anchor, x, y, labels, flags, shortcut_labels, commands, count);
  } catch (const std::bad_alloc&) {
    return DG_ERR_OOM;
  } catch (...) {
    return DG_ERR_INTERNAL;
  }
}

inline int32_t dg_dialog_open_ex(dg_window_t* window, const char* title,
                                               const char* body, const char* const* buttons,
                                               uint32_t count, int32_t default_button,
                                               int32_t cancel_button, dg_node_t* content) {
  try {
    return dg::abi::dialog_open_ex(window, title, body, buttons, count, default_button, cancel_button, content);
  } catch (const std::bad_alloc&) {
    return DG_ERR_OOM;
  } catch (...) {
    return DG_ERR_INTERNAL;
  }
}

inline int32_t dg_dialog_set_button_disabled(dg_window_t* window,
                                                           int32_t dialog_id, int32_t button,
                                                           int32_t disabled) {
  try {
    return dg::abi::dialog_set_button_disabled(window, dialog_id, button, disabled);
  } catch (const std::bad_alloc&) {
    return DG_ERR_OOM;
  } catch (...) {
    return DG_ERR_INTERNAL;
  }
}

inline int32_t dg_lazy_set(dg_node_t* list, int32_t row_height, int32_t count,
                                         dg_lazy_provider_fn fn, void* user) {
  try {
    return dg::abi::lazy_set(list, row_height, count, fn, user);
  } catch (const std::bad_alloc&) {
    return DG_ERR_OOM;
  } catch (...) {
    return DG_ERR_INTERNAL;
  }
}

inline int32_t dg_lazy_set_count(dg_node_t* list, int32_t count) {
  try {
    return dg::abi::lazy_set_count(list, count);
  } catch (const std::bad_alloc&) {
    return DG_ERR_OOM;
  } catch (...) {
    return DG_ERR_INTERNAL;
  }
}

inline int32_t dg_lazy_rebind(dg_node_t* list) {
  try {
    return dg::abi::lazy_rebind(list);
  } catch (const std::bad_alloc&) {
    return DG_ERR_OOM;
  } catch (...) {
    return DG_ERR_INTERNAL;
  }
}

inline int32_t dg_lazy_set_keys(dg_node_t* list, const uint64_t* keys,
                                              int32_t count) {
  try {
    return dg::abi::lazy_set_keys(list, keys, count);
  } catch (const std::bad_alloc&) {
    return DG_ERR_OOM;
  } catch (...) {
    return DG_ERR_INTERNAL;
  }
}

inline int32_t dg_lazy_insert(dg_node_t* list, int32_t at, int32_t n) {
  try {
    return dg::abi::lazy_insert(list, at, n);
  } catch (const std::bad_alloc&) {
    return DG_ERR_OOM;
  } catch (...) {
    return DG_ERR_INTERNAL;
  }
}

inline int32_t dg_lazy_remove(dg_node_t* list, int32_t at, int32_t n) {
  try {
    return dg::abi::lazy_remove(list, at, n);
  } catch (const std::bad_alloc&) {
    return DG_ERR_OOM;
  } catch (...) {
    return DG_ERR_INTERNAL;
  }
}

inline int32_t dg_lazy_move(dg_node_t* list, int32_t from, int32_t n,
                                          int32_t to) {
  try {
    return dg::abi::lazy_move(list, from, n, to);
  } catch (const std::bad_alloc&) {
    return DG_ERR_OOM;
  } catch (...) {
    return DG_ERR_INTERNAL;
  }
}

inline dg_node_t* dg_lazy_row_root(dg_node_t* list, int32_t row,
                                                 int32_t* out_built) {
  try {
    return dg::abi::lazy_row_root(list, row, out_built);
  } catch (const std::bad_alloc&) {
    return nullptr;
  } catch (...) {
    return nullptr;
  }
}

inline int32_t dg_lazy_get_stats(dg_node_t* list, uint64_t* out_frames,
                                               uint64_t* out_stale_frames,
                                               uint64_t* out_provider_calls,
                                               uint64_t* out_bind_events, uint64_t* out_nodes,
                                               uint64_t* out_abi_slots) {
  try {
    return dg::abi::lazy_get_stats(list, out_frames, out_stale_frames, out_provider_calls, out_bind_events, out_nodes, out_abi_slots);
  } catch (const std::bad_alloc&) {
    return DG_ERR_OOM;
  } catch (...) {
    return DG_ERR_INTERNAL;
  }
}

inline int32_t dg_lazy_get_range(dg_node_t* list, int32_t* out_first,
                                               int32_t* out_last) {
  try {
    return dg::abi::lazy_get_range(list, out_first, out_last);
  } catch (const std::bad_alloc&) {
    return DG_ERR_OOM;
  } catch (...) {
    return DG_ERR_INTERNAL;
  }
}

inline int32_t dg_lazy_scroll_to_row(dg_node_t* list, int32_t row,
                                                   int32_t align) {
  try {
    return dg::abi::lazy_scroll_to_row(list, row, align);
  } catch (const std::bad_alloc&) {
    return DG_ERR_OOM;
  } catch (...) {
    return DG_ERR_INTERNAL;
  }
}

}  // namespace legacy_abi


#define dg_list_set_items legacy_abi::dg_list_set_items
#define dg_list_update_items legacy_abi::dg_list_update_items
#define dg_list_get_selected legacy_abi::dg_list_get_selected
#define dg_list_set_selected legacy_abi::dg_list_set_selected
#define dg_menu_open legacy_abi::dg_menu_open
#define dg_menu_close legacy_abi::dg_menu_close
#define dg_dropdown_set_items legacy_abi::dg_dropdown_set_items
#define dg_dropdown_get_selected legacy_abi::dg_dropdown_get_selected
#define dg_dropdown_set_selected legacy_abi::dg_dropdown_set_selected
#define dg_dialog_open legacy_abi::dg_dialog_open
#define dg_dialog_close legacy_abi::dg_dialog_close
#define dg_tabs_add legacy_abi::dg_tabs_add
#define dg_tabs_get_selected legacy_abi::dg_tabs_get_selected
#define dg_tabs_set_selected legacy_abi::dg_tabs_set_selected
#define dg_tree_set_items legacy_abi::dg_tree_set_items
#define dg_tree_get_selected legacy_abi::dg_tree_get_selected
#define dg_tree_set_selected legacy_abi::dg_tree_set_selected
#define dg_tree_set_expanded legacy_abi::dg_tree_set_expanded
#define dg_table_set_columns legacy_abi::dg_table_set_columns
#define dg_table_set_cells legacy_abi::dg_table_set_cells
#define dg_table_get_selected legacy_abi::dg_table_get_selected
#define dg_table_set_selected legacy_abi::dg_table_set_selected
#define dg_table_set_sort_indicator legacy_abi::dg_table_set_sort_indicator
#define dg_list_set_rows legacy_abi::dg_list_set_rows
#define dg_list_set_row_actions legacy_abi::dg_list_set_row_actions
#define dg_list_row_checked legacy_abi::dg_list_row_checked
#define dg_tree_set_items_ex legacy_abi::dg_tree_set_items_ex
#define dg_tree_row_checked legacy_abi::dg_tree_row_checked
#define dg_table_set_cells_ex legacy_abi::dg_table_set_cells_ex
#define dg_table_cell_checked legacy_abi::dg_table_cell_checked
#define dg_list_set_row_keys legacy_abi::dg_list_set_row_keys
#define dg_tree_set_item_keys legacy_abi::dg_tree_set_item_keys
#define dg_table_set_row_keys legacy_abi::dg_table_set_row_keys
#define dg_menubar_set_menus legacy_abi::dg_menubar_set_menus
#define dg_menubar_set_entry legacy_abi::dg_menubar_set_entry
#define dg_menu_open_ex legacy_abi::dg_menu_open_ex
#define dg_dialog_open_ex legacy_abi::dg_dialog_open_ex
#define dg_dialog_set_button_disabled legacy_abi::dg_dialog_set_button_disabled
#define dg_lazy_set legacy_abi::dg_lazy_set
#define dg_lazy_set_count legacy_abi::dg_lazy_set_count
#define dg_lazy_rebind legacy_abi::dg_lazy_rebind
#define dg_lazy_set_keys legacy_abi::dg_lazy_set_keys
#define dg_lazy_insert legacy_abi::dg_lazy_insert
#define dg_lazy_remove legacy_abi::dg_lazy_remove
#define dg_lazy_move legacy_abi::dg_lazy_move
#define dg_lazy_row_root legacy_abi::dg_lazy_row_root
#define dg_lazy_get_stats legacy_abi::dg_lazy_get_stats
#define dg_lazy_get_range legacy_abi::dg_lazy_get_range
#define dg_lazy_scroll_to_row legacy_abi::dg_lazy_scroll_to_row
