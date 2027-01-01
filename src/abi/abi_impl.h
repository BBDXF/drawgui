// The hand-written half of the C ABI (design.md section 5.17.1): every
// function below is free to throw, has the IDENTICAL signature as its
// generated dg_*() trampoline (src/abi/drawgui_abi.generated.cpp), and is
// never itself exported with C linkage - only tools/gen_abi.py's trampolines
// are, and they are what wraps the try/catch around a call to one of these.
//
// "If you find yourself hand-writing an export function, that is the slice
// telling you the generator is incomplete" (the task's own words) is honoured
// by construction here: nothing in this file has `extern "C"` and nothing in
// it is declared in drawgui.h, so there is no way to call one of these except
// through the generated trampoline that wraps it.

#pragma once

#include <cstdint>
#include <functional>
#include <string>

#include <memory>
#include <vector>

#include "drawgui/abi/drawgui.h"

// ABI 0.30: native node types that only exist as the bodies of components (dg_create()); not part of
// the public ABI (dg_node_create() rejects them).
#define DG_NODE_TYPE_LIST 8u
#define DG_NODE_TYPE_DROPDOWN 10u
#define DG_NODE_TYPE_TABS 12u
#define DG_NODE_TYPE_TREE 13u
#define DG_NODE_TYPE_TABLE 14u
#define DG_NODE_TYPE_MENUBAR 17u

namespace dg::abi {

class AppImpl;

// Shared by every trampoline's catch clauses (src/abi/drawgui_abi.generated.cpp)
// and by last_error() below. Thread-local, matching design.md section 5.8's
// `const char* dg_last_error(void)` - no app parameter, so the answer has to
// live somewhere that is not per-app.
void set_last_error(std::string message);

std::uint32_t abi_version();

dg_app_t* app_create(const dg_app_opts* opts);
void app_destroy(dg_app_t* app);
std::int32_t app_add_font(dg_app_t* app, const char* directory, const char* family);

dg_window_t* window_create(dg_app_t* app, const dg_window_opts* opts);
std::int32_t window_set_root(dg_window_t* window, dg_node_t* node);
std::int32_t window_set_title(dg_window_t* window, const char* utf8);
std::int32_t window_get_title(dg_window_t* window, char* buf, std::uint32_t cap,
                              std::uint32_t* out_len);
std::int32_t window_set_size(dg_window_t* window, std::int32_t width, std::int32_t height);
std::int32_t window_get_size(dg_window_t* window, std::int32_t* width, std::int32_t* height);
std::int32_t window_set_position(dg_window_t* window, std::int32_t x, std::int32_t y);
std::int32_t window_get_scale(dg_window_t* window, float* scale);
std::int32_t window_get_position(dg_window_t* window, std::int32_t* x, std::int32_t* y);
std::int32_t window_minimize(dg_window_t* window);
std::int32_t window_maximize(dg_window_t* window);
std::int32_t window_restore(dg_window_t* window);
std::int32_t window_hide(dg_window_t* window);
std::int32_t window_show(dg_window_t* window);
std::int32_t window_set_fullscreen(dg_window_t* window, std::int32_t fullscreen);
std::int32_t window_set_resizable(dg_window_t* window, std::int32_t resizable);
std::int32_t window_set_min_size(dg_window_t* window, std::int32_t width, std::int32_t height);
std::int32_t window_set_max_size(dg_window_t* window, std::int32_t width, std::int32_t height);
std::int32_t window_set_icon(dg_window_t* window, const void* pixels, std::int32_t width,
                             std::int32_t height, std::uint32_t row_bytes,
                             std::uint32_t format);
std::int32_t window_get_state(dg_window_t* window);

dg_node_t* node_create(dg_app_t* app, std::uint16_t type_id);
// dg_node_create(): node_create() minus the internal composition types below.
dg_node_t* node_create_public(dg_app_t* app, std::uint16_t type_id);
std::int32_t node_set_prop(dg_node_t* node, std::uint16_t prop_id, const dg_value* value);
std::int32_t node_set_gradient(dg_node_t* node, std::uint16_t prop_id, float angle_deg,
                               const float* offsets, const std::uint32_t* colors,
                               std::uint32_t count);
std::int32_t node_set_text(dg_node_t* node, std::uint16_t prop_id, const char* utf8,
                           std::uint32_t len);
std::int32_t node_insert_before(dg_node_t* parent, dg_node_t* child, dg_node_t* ref);
std::int32_t node_remove(dg_node_t* node);
// ABI 0.19 component registry (abi_registry.cpp)
dg_node_t* create(dg_node_t* parent, std::int32_t kind, const char* name, const dg_prop_kv* init,
                  std::int32_t n);
std::int32_t kind_by_name(const char* name);
const char* kind_name(std::int32_t kind);
std::int32_t call(dg_node_t* node, std::int32_t method, const dg_value* args, std::int32_t n,
                  dg_value* ret);
std::int32_t on(dg_node_t* node, std::int32_t event);
std::int32_t component_info(std::int32_t kind, dg_component_desc* out);
std::int32_t component_decl(std::int32_t kind, std::int32_t category, std::uint32_t index,
                            std::int32_t* out_id, char* buf, std::uint32_t cap,
                            std::uint32_t* out_len);
std::int32_t register_component(const dg_component_def* def, std::int32_t* out_kind);
std::int32_t component_emit(dg_node_t* node, std::int32_t event, std::int32_t index, std::uint64_t key, float value);
// ABI 0.31: a registered kind's declared prop on `node`; false = not one of its declared props (rc untouched).
bool custom_prop_set(dg_node_t* node, std::int32_t id, const dg_value* v, const char* text, std::uint32_t len,
                     std::int32_t* rc);
std::int32_t component_supports(std::int32_t kind, std::int32_t category, std::int32_t id);
std::int32_t method_by_name(const char* name);
const char* method_name(std::int32_t method);
std::int32_t method_info(std::int32_t method, dg_method_desc* out);
std::int32_t event_by_name(const char* name);
const char* event_name(std::int32_t event);
// ABI 0.20 (abi_registry.cpp)
std::int32_t set_provider(dg_node_t* node, dg_provider_fn fn, void* user);
std::int32_t set_provider_ex(dg_node_t* node, dg_provider_fn fn, void* user, dg_release_fn release);
std::int32_t set_items(dg_node_t* node, const char* items);
// The `user` of the node's installed pull provider (nullptr: none / ITEMS). abi_model.cpp.
void* provider_user_of(dg_node_t* node);
// Keeps `owner` alive as long as the node's provider (ITEMS owns its one-column model).
void provider_set_owner(dg_node_t* node, std::shared_ptr<void> owner);
// ABI 0.21 data model (abi_model.cpp).
dg_model_t* model_create(const std::int32_t* col_types, std::uint32_t count, std::uint32_t flags);
std::int32_t model_destroy(dg_model_t* m);
std::int32_t model_batch(dg_model_t* m, std::int32_t begin);
std::int32_t model_add(dg_model_t* m, std::uint64_t key, std::uint64_t parent);
std::int32_t model_add_many(dg_model_t* m, const std::uint64_t* keys, std::uint32_t count, std::uint64_t parent);
std::int32_t model_set_text(dg_model_t* m, std::uint64_t key, std::int32_t col, const char* text);
std::int32_t model_set_number(dg_model_t* m, std::uint64_t key, std::int32_t col, float value);
std::int32_t model_set_id(dg_model_t* m, std::uint64_t key, std::int32_t col, std::uint64_t value);
std::int32_t model_get_text(dg_model_t* m, std::uint64_t key, std::int32_t col, char* buf, std::uint32_t cap, std::uint32_t* out_len);
std::int32_t model_get_number(dg_model_t* m, std::uint64_t key, std::int32_t col, float* out_value);
std::int32_t model_get_id(dg_model_t* m, std::uint64_t key, std::int32_t col, std::uint64_t* out_value);
std::int32_t model_remove(dg_model_t* m, std::uint64_t key);
std::int32_t model_move(dg_model_t* m, std::uint64_t key, std::uint64_t parent, std::int32_t index);
std::int32_t model_clear(dg_model_t* m);
std::int32_t model_set_sort(dg_model_t* m, dg_node_t* list, std::int32_t col, std::int32_t descending);
std::int32_t model_set_filter(dg_model_t* m, dg_node_t* list, const char* text, const std::int32_t* cols, std::uint32_t count);
std::int32_t model_set_expanded(dg_model_t* m, std::uint64_t key, std::int32_t expanded);
std::int32_t model_set_column_width(dg_model_t* m, std::int32_t col, float width);
std::int32_t model_set_bind(dg_model_t* m, std::int32_t col, dg_model_bind_fn fn, void* user);
std::int32_t model_attach(dg_node_t* list, dg_model_t* m);
std::int32_t model_count(dg_model_t* m, dg_node_t* list, std::int32_t total);
std::int32_t model_key_at(dg_model_t* m, dg_node_t* list, std::int32_t index, std::uint64_t* out_key);
std::int32_t model_index_of(dg_model_t* m, dg_node_t* list, std::uint64_t key);
std::int32_t model_select_key(dg_model_t* m, dg_node_t* list, std::uint64_t key);
std::int32_t model_selected_key(dg_model_t* m, dg_node_t* list, std::uint64_t* out_key);
std::int32_t model_scroll_to_key(dg_model_t* m, dg_node_t* list, std::uint64_t key, std::int32_t align);

// ABI 0.23 toggles: CHECKBOX/SWITCH/RADIO/RADIO_GROUP (abi_toggle.cpp).
void toggle_build(dg_node_t* node, dg_node_t* parent, std::int32_t kind);
bool toggle_set_prop(dg_node_t* node, std::uint16_t prop, const dg_value* v, std::int32_t* rc);
bool toggle_set_text(dg_node_t* node, const char* utf8, std::uint32_t len, std::int32_t* rc);
bool toggle_get_checked(dg_node_t* node, std::int32_t* out);
std::int32_t toggle_call(dg_node_t* node, std::int32_t method, const dg_value* args, std::int32_t n,
                         dg_value* ret);
std::int32_t toggle_set_items(dg_node_t* node, const char* items);
dg_node_t* toggle_part(dg_node_t* node, const char* name);
bool toggle_filter_event(AppImpl& impl, std::size_t index);
dg_node_t* create(dg_node_t* parent, std::int32_t kind, const char* name, const dg_prop_kv* init,
                  std::int32_t n);

// ABI 0.24 controls: BUTTON/SLIDER/PROGRESS/SPLITTER/TITLEBAR (abi_controls.cpp).
bool ctl_is_kind(std::int32_t kind);
dg_node_t* ctl_create(dg_node_t* parent, std::int32_t kind);  // builds node + parts (TITLEBAR: its own node)
void ctl_build(dg_node_t* node, std::int32_t kind);
bool ctl_set_prop(dg_node_t* node, std::uint16_t prop, const dg_value* v, std::int32_t* rc);
std::int32_t ctl_prop_set(dg_node_t* node, std::int32_t id, double num);
std::int32_t ctl_prop_get(dg_node_t* node, std::int32_t id, double* num);
// PROGRESS with a MIN/MAX range: rewrites DG_PROP_VALUE into the 0..1 fraction the bar draws.
bool ctl_map_value(dg_node_t* node, std::uint16_t prop, const dg_value* in, dg_value* out);
bool ctl_set_text(dg_node_t* node, const char* utf8, std::uint32_t len, std::int32_t* rc);
// After the node's classes were replaced: re-applies the state classes a control keeps (icon-only button).
void ctl_class_changed(dg_node_t* node);
std::int32_t ctl_call(dg_node_t* node, std::int32_t kind, std::int32_t method, dg_value* ret);
dg_node_t* ctl_part(dg_node_t* node, const char* name);
bool ctl_filter_event(AppImpl& impl, std::size_t index);
// ABI 0.28 overlay kinds (abi_overlay.cpp): DROPDOWN, MENU, MENUBAR, TOOLTIP, DIALOG, TABS.
struct ModelItem {
  std::uint64_t key = 0, parent = 0;
  std::string text, text2;
  double flags = 0;
  bool has_children = false;
};
std::int32_t model_dump(dg_node_t* list, std::vector<ModelItem>& out);  // abi_model.cpp
bool ovl_is_kind(std::int32_t kind);
void ovl_build(dg_node_t* node, dg_node_t* parent, std::int32_t kind);
void ovl_before_remove(dg_node_t* node);
dg_node_t* ovl_data_of(dg_node_t* node);       // the hidden data list of a dropdown/menu/tabs (else nullptr)
void ovl_data_changed(dg_node_t* data_list);   // a model attached to a data list changed
std::int32_t ovl_set_items(dg_node_t* node, const char* items);  // DG_ERR_UNSUPPORTED when not an overlay kind
std::int32_t ovl_prop_set(dg_node_t* node, std::int32_t id, double num, const std::string& text);
std::int32_t ovl_prop_get(dg_node_t* node, std::int32_t id, double* num, std::string* text);
std::int32_t ovl_call(dg_node_t* node, std::int32_t method, const dg_value* args, std::int32_t n, dg_value* ret);
dg_node_t* ovl_part(dg_node_t* node, const char* name);
bool ovl_set_text(dg_node_t* node, const char* utf8, std::uint32_t len);  // DG_PROP_TEXT of dialog/tooltip/dropdown
dg_node_t* ovl_popup_event_target(dg_node_t* pop, bool* drop);  // OPEN/CLOSE of a component's own popup
bool ovl_filter_event(AppImpl& impl, std::size_t index);
bool ovl_tick(AppImpl& impl);        // true when it changed the tree
int ovl_wake_ms(AppImpl& impl);      // ms until the next hover-tooltip is due (-1 none)
std::int32_t ovl_set_anchor(dg_node_t* node, dg_node_t* anchor);  // menu/dropdown/dialog: DG_ERR_UNSUPPORTED otherwise
// popup helpers used by the overlay kinds (abi_popup.cpp)
bool popup_is_open(dg_node_t* node);
bool popup_ready(dg_node_t* node);  // open, laid out and past its first focus move
// ABI 0.27 popup layer (abi_popup.cpp).
void popup_build(dg_node_t* node);
void popup_before_remove(dg_node_t* node);
bool popup_prop_set(dg_node_t* node, std::int32_t id, double num);
bool popup_prop_get(dg_node_t* node, std::int32_t id, double* num);
std::int32_t popup_call(dg_node_t* node, std::int32_t method, const dg_value* args, std::int32_t n);
std::int32_t popup_set_anchor(dg_node_t* popup, dg_node_t* anchor);
dg_node_t* popup_part(dg_node_t* node, const char* name);
bool popup_tick(AppImpl& impl);  // true when it changed the tree (pump again)

// ABI 0.22 TABLE (abi_table.cpp).
std::int32_t set_columns(dg_node_t* node, const char* spec);
std::int32_t get_columns(dg_node_t* node, char* buf, std::uint32_t cap, std::uint32_t* out_len);
dg_node_t* component_part(dg_node_t* node, const char* name);
void table_build(dg_node_t* sv);
dg_node_t* table_body_of(dg_node_t* node);  // a table's body list; any other node: itself
std::int32_t table_column_count(dg_node_t* body);  // -1: not a table body
std::int32_t table_column_align(dg_node_t* body, std::int32_t col);
std::int32_t table_row_height(dg_node_t* body);
bool table_row_build(dg_node_t* body, dg_node_t* root, std::vector<dg_node_t*>& boxes);
void table_row_sync(dg_node_t* body, dg_node_t* root);
std::vector<dg_node_t*> table_row_boxes(dg_node_t* body, dg_node_t* root);
std::int32_t table_call(dg_node_t* node, std::int32_t method, const dg_value* args, std::int32_t n);
bool table_filter_event(AppImpl& impl, std::size_t index);
// ABI 0.25 LIST / TREE / GRID (abi_collections.cpp)
void coll_build(dg_node_t* node, std::int32_t kind);
bool coll_filter_event(AppImpl& impl, std::size_t index);
std::int32_t coll_call(dg_node_t* node, std::int32_t kind, std::int32_t method, const dg_value* args, std::int32_t n);
void coll_row_height_changed(dg_node_t* node, std::int32_t px);
// Component-level props (DG_PROP_COMPONENT_BASE+n), validated/dispatched by abi_registry.cpp.
std::int32_t coll_prop_set(dg_node_t* node, std::int32_t id, double num, const std::string& text);
std::int32_t coll_prop_get(dg_node_t* node, std::int32_t id, double* num, std::string* text);
bool coll_is_grid(dg_node_t* node);
bool coll_is_tree(dg_node_t* node);
bool coll_tree_lazy(dg_node_t* node);
std::int32_t coll_rows(dg_node_t* node, std::int32_t count);       // lazy rows for `count` items
std::int32_t coll_row_height(dg_node_t* node, std::int32_t dflt);
std::int32_t coll_row_of_index(dg_node_t* node, std::int32_t index);
std::int32_t grid_select_index(dg_node_t* node, std::int32_t index, bool emit);
std::int32_t grid_scroll_index(dg_node_t* node, std::int32_t index, std::int32_t align);
std::uint64_t grid_selected_key(dg_node_t* node);
std::int32_t grid_trampoline(dg_node_t* list, std::int32_t row, dg_node_t* root, std::int32_t built,
                             const std::function<std::uint64_t(std::int32_t, std::int32_t, dg_node_t*, std::int32_t)>& src);
std::uint64_t provider_query(dg_node_t* node, std::int32_t op, std::int32_t index);
// model views (abi_model.cpp)
std::int32_t model_view_index_of(dg_node_t* list, std::uint64_t key);
std::uint64_t model_view_key_at(dg_node_t* list, std::int32_t index);
std::int32_t model_view_count(dg_node_t* list);
// mode 0 collapse, 1 expand, 2 toggle. out_expanded/out_fresh (expanded with no children yet, lazy) optional.
std::int32_t model_view_expand(dg_node_t* list, std::uint64_t key, std::int32_t mode, bool lazy, bool* out_expanded, bool* out_fresh);
std::int32_t model_view_tree_info(dg_node_t* list, std::uint64_t key, std::uint64_t* parent, bool* has_children, bool* expanded);
std::int32_t model_view_expanded_keys(dg_node_t* list, std::vector<std::uint64_t>& out);
// abi_registry.cpp / abi_model.cpp helpers used by the table.
bool provider_installed(dg_node_t* node);
std::int32_t provider_reinstall(dg_node_t* node);  // re-arm the lazy pool (rows rebuilt)
std::int32_t provider_refresh(dg_node_t* node);    // re-query count/keys, rebind
bool provider_is_model(dg_node_t* node);
void provider_mark_model(dg_node_t* node);
std::int32_t model_sort_view(dg_node_t* list, std::int32_t col, std::int32_t descending);
std::int32_t model_scroll_view_key(dg_node_t* list, std::uint64_t key, std::int32_t align);

std::int32_t prop_by_name(const char* name);
const char* prop_name(std::int32_t id);
std::int32_t prop_type(std::int32_t id);
// ABI 0.26 component-level props. set: `v` for scalar ids, `text` (v == nullptr) for text ids.
std::int32_t comp_prop_set(dg_node_t* node, std::int32_t id, const dg_value* v, const char* text, std::uint32_t len);
std::int32_t node_get_prop(dg_node_t* node, std::int32_t id, dg_value* out);
std::int32_t node_get_prop_text(dg_node_t* node, std::int32_t id, char* buf, std::uint32_t cap, std::uint32_t* out_len);
std::int32_t node_get_checked(dg_node_t* node);
std::int32_t node_get_composition(dg_node_t* node, char* buf, std::uint32_t cap,
                                  std::uint32_t* out_len);
std::int32_t node_get_text(dg_node_t* node, char* buf, std::uint32_t cap,
                           std::uint32_t* out_len);
std::int32_t node_scope_action(dg_node_t* node, std::uint16_t action_id);

std::int32_t wait_events(dg_app_t* app, std::int32_t timeout_ms);
std::int32_t poll_events(dg_app_t* app, dg_event* out, std::int32_t max);

const char* last_error();
const char* dump_layout_tree(dg_node_t* node);
const char* shortcut_label(std::uint16_t action_id);

std::int32_t res_mount_file(const char* path, std::int32_t priority);
std::int32_t res_mount_memory(const void* bytes, std::uint32_t len, std::int32_t priority);
std::int32_t res_mount_dir(const char* dir, std::int32_t priority);
std::int32_t res_unmount(std::int32_t mount_id);
std::int32_t res_read(dg_app_t* app, const char* path, char* buf, std::uint32_t cap,
                      std::uint32_t* out_len);
std::int32_t app_load_icon(dg_app_t* app, const char* name, const char* style,
                           std::uint32_t svg_tint_argb);
dg_theme_t* theme_load_pack(dg_app_t* app, const char* name, dg_theme_err* err);
dg_theme_t* theme_load_dir(dg_app_t* app, const char* dir, dg_theme_err* err);
dg_theme_t* theme_load_memory(dg_app_t* app, const char* json, std::uint32_t len,
                              const char* base_dir, dg_theme_err* err);
std::int32_t theme_set_variant(dg_theme_t* theme, const char* variant);
std::int32_t theme_override(dg_theme_t* theme, std::uint16_t token_id, const dg_value* value);
std::int32_t app_set_theme(dg_app_t* app, dg_theme_t* theme);

std::int32_t debug_warp_pointer(dg_window_t* window, std::int32_t x, std::int32_t y);
std::int32_t debug_get_cursor(dg_window_t* window);
std::int32_t debug_post_pointer_button(dg_window_t* window, std::int32_t down, std::int32_t x,
                                       std::int32_t y);
std::int32_t debug_post_key(dg_window_t* window, std::int32_t down,
                            const char* logical_key_name);
std::int32_t debug_trigger_exception(std::int32_t kind);

const char* debug_capture_png(dg_window_t* window);
std::int32_t render_prop_get(dg_node_t* node, std::int32_t id, dg_value* out);
std::int32_t debug_anim_active(dg_window_t* window);
std::uint32_t debug_capture_png_len();
std::int32_t debug_post_text_input(dg_window_t* window, const char* utf8);
std::int32_t debug_post_text_field_key(dg_window_t* window, std::int32_t down,
                                       const char* key_name, std::int32_t shift);

std::int32_t lazy_set(dg_node_t* list, std::int32_t row_height, std::int32_t count,
                      dg_lazy_provider_fn fn, void* user);
std::int32_t lazy_set_count(dg_node_t* list, std::int32_t count);
std::int32_t lazy_rebind(dg_node_t* list);
std::int32_t lazy_set_keys(dg_node_t* list, const std::uint64_t* keys, std::int32_t count);
std::int32_t lazy_insert(dg_node_t* list, std::int32_t at, std::int32_t n);
std::int32_t lazy_remove(dg_node_t* list, std::int32_t at, std::int32_t n);
std::int32_t lazy_get_range(dg_node_t* list, std::int32_t* out_first, std::int32_t* out_last);
std::int32_t lazy_scroll_to_row(dg_node_t* list, std::int32_t row, std::int32_t align);
std::int32_t lazy_move(dg_node_t* list, std::int32_t from, std::int32_t n, std::int32_t to);
dg_node_t* lazy_row_root(dg_node_t* list, std::int32_t row, std::int32_t* out_built);
std::int32_t node_get_row(dg_node_t* node, dg_node_t** out_list, std::int32_t* out_row);
std::int32_t lazy_get_stats(dg_node_t* list, std::uint64_t* out_frames,
                            std::uint64_t* out_stale_frames, std::uint64_t* out_provider_calls,
                            std::uint64_t* out_bind_events, std::uint64_t* out_nodes,
                            std::uint64_t* out_abi_slots);

std::int32_t node_focus(dg_node_t* node);
dg_node_t* window_get_focus(dg_window_t* window);
std::int32_t window_clear_focus(dg_window_t* window);
std::int32_t node_scroll_to(dg_node_t* node, std::int32_t x, std::int32_t y,
                            std::int32_t duration_ms);
std::int32_t node_get_rect(dg_node_t* node, std::int32_t* x, std::int32_t* y, std::int32_t* w,
                           std::int32_t* h);
std::int32_t node_get_scroll_offset(dg_node_t* node, std::int32_t* x, std::int32_t* y);
std::int32_t list_set_items(dg_node_t* node, const char* const* items, std::uint32_t count,
                            std::int32_t item_height);
std::int32_t list_update_items(dg_node_t* node, std::uint32_t first, const char* const* items,
                               std::uint32_t count, std::int32_t total);
std::int32_t list_get_selected(dg_node_t* node);
std::int32_t list_row_count(dg_node_t* node);
std::int32_t list_set_selected(dg_node_t* node, std::int32_t index);
std::int32_t list_set_multi(dg_node_t* node, bool multi);
bool list_get_multi(dg_node_t* node);
std::int32_t list_get_selected_rows(dg_node_t* node, std::vector<std::int32_t>& out);
std::int32_t list_set_selected_rows(dg_node_t* node, const std::vector<std::int32_t>& rows);
std::int32_t node_set_image_data(dg_node_t* node, const void* bytes, std::uint32_t len,
                                 std::uint32_t svg_tint_argb);
std::int32_t node_set_image_data_ex(dg_node_t* node, const void* bytes, std::uint32_t len,
                                    std::uint32_t svg_tint_argb, std::int32_t max_dimension,
                                    std::uint32_t flags);
std::int32_t node_set_image_file(dg_node_t* node, const char* path,
                                 std::uint32_t svg_tint_argb);
std::int32_t node_set_image_rgba(dg_node_t* node, const void* pixels, std::int32_t width,
                                 std::int32_t height, std::uint32_t row_bytes,
                                 std::uint32_t format);
// ABI 0.47: the GL seam - an externally-owned texture borrowed onto an
// IMAGE/BOX node, the window's current backend/flavor, and the GL entry
// point resolver.
std::int32_t node_set_image_gl_texture(dg_node_t* node, std::uint32_t tex_id,
                                       std::int32_t width, std::int32_t height,
                                       std::uint32_t origin, dg_release_fn release, void* user);
std::int32_t window_gl_info(dg_window_t* window, dg_gl_info* out);
void* gl_get_proc_address(const char* name);
std::uint32_t timer_add(dg_app_t* app, std::int32_t delay_ms, std::int32_t repeat);
std::int32_t timer_cancel(dg_app_t* app, std::uint32_t timer_id);
std::int32_t wake(dg_app_t* app);
std::int32_t post_user_event(dg_app_t* app, std::uint64_t payload);
std::int32_t window_show_open_file_dialog(dg_window_t* window, const char* const* filters,
                                          std::uint32_t filter_count, std::int32_t allow_many,
                                          const char* default_location,
                                          std::uint32_t* out_request_id);
std::int32_t window_show_open_folder_dialog(dg_window_t* window, std::int32_t allow_many,
                                            const char* default_location,
                                            std::uint32_t* out_request_id);
std::int32_t window_show_save_file_dialog(dg_window_t* window, const char* const* filters,
                                          std::uint32_t filter_count,
                                          const char* default_location,
                                          std::uint32_t* out_request_id);
std::int32_t event_get_text(dg_app_t* app, std::uint64_t token, std::uint32_t index, char* buf,
                            std::uint32_t cap, std::uint32_t* out_len);
std::int32_t app_set_clipboard_text(dg_app_t* app, const char* utf8);
std::int32_t app_tray_create(dg_app_t* app, const void* pixels, std::int32_t width,
                             std::int32_t height, std::uint32_t row_bytes, std::uint32_t format,
                             const char* tooltip);
std::int32_t app_tray_set_tooltip(dg_app_t* app, const char* tooltip);
std::int32_t app_tray_set_menu(dg_app_t* app, const char* items);
std::int32_t app_tray_destroy(dg_app_t* app);
std::int32_t app_get_clipboard_text(dg_app_t* app, char* buf, std::uint32_t cap,
                                    std::uint32_t* out_len);
std::int32_t debug_post_file_dialog_result(dg_app_t* app, dg_window_t* window,
                                           std::uint32_t request_id, std::int32_t status,
                                           const char* const* paths, std::uint32_t count);
std::int32_t debug_post_wheel(dg_window_t* window, float dx, float dy);
std::int32_t debug_post_pointer_button_ex(dg_window_t* window, std::int32_t down,
                                          std::int32_t x, std::int32_t y, std::int32_t button,
                                          std::int32_t clicks);

// ABI 0.2 phase B (src/abi/abi_components.cpp).
std::int32_t menu_open(dg_window_t* window, dg_node_t* anchor, std::int32_t x, std::int32_t y,
                       const char* const* labels, const std::uint32_t* flags,
                       std::uint32_t count);
std::int32_t menu_close(dg_window_t* window);
std::int32_t dropdown_set_items(dg_node_t* node, const char* const* items, std::uint32_t count);
std::int32_t dropdown_get_selected(dg_node_t* node);
std::int32_t dropdown_set_selected(dg_node_t* node, std::int32_t index);
std::int32_t slider_get_value(dg_node_t* node, float* out_value);
std::int32_t radio_select(dg_node_t* node);
std::int32_t node_set_tooltip(dg_node_t* node, const char* utf8);
std::int32_t node_set_behaviors(dg_node_t* node, std::uint32_t mask);
std::int32_t node_set_class(dg_node_t* node, const char* classes);
std::int32_t node_set_prop_state(dg_node_t* node, std::uint16_t prop_id, std::uint32_t state,
                                 const dg_value* value);
std::int32_t node_add_class(dg_node_t* node, const char* cls);
std::int32_t node_remove_class(dg_node_t* node, const char* cls);
std::int32_t app_set_tokens(dg_app_t* app, const char* json, std::uint32_t len);
std::int32_t res_exists(dg_app_t* app, const char* location);
std::int32_t app_load_stylesheet_file(dg_app_t* app, const char* location, std::int32_t layer);
std::int32_t app_set_tokens_file(dg_app_t* app, const char* location);
std::int32_t app_clear_stylesheets(dg_app_t* app, std::int32_t layer);
std::int32_t app_clear_tokens(dg_app_t* app);
std::int32_t app_add_font_file(dg_app_t* app, const char* location, const char* family);
std::int32_t app_add_font_data(dg_app_t* app, const void* data, std::uint32_t len, const char* family);
std::int32_t app_get_font_warnings(dg_app_t* app, char* buf, std::uint32_t cap, std::uint32_t* out_len);
std::int32_t app_set_font_warnings(dg_app_t* app, std::int32_t stderr_enabled);
std::int32_t app_get_token_string(dg_app_t* app, std::uint32_t token_id, char* buf, std::uint32_t cap,
                                  std::uint32_t* out_len);
std::int32_t app_get_token_color(dg_app_t* app, std::uint32_t token_id, std::uint32_t* out_argb);
std::int32_t app_apply_theme_pair(dg_app_t* app, const char* location);
std::int32_t app_load_stylesheet(dg_app_t* app, const char* css, std::int32_t layer);
std::int32_t node_set_image_id(dg_node_t* node, std::int32_t image_id);
std::int32_t node_set_icon(dg_node_t* node, std::int32_t image_id);
dg_node_t* titlebar_create(dg_window_t* window, dg_node_t* parent, const char* title,
                           std::int32_t icon_image, std::uint32_t flags);
dg_node_t* titlebar_slot(dg_node_t* titlebar);
std::int32_t titlebar_set_title(dg_node_t* titlebar, const char* utf8);
std::int32_t titlebar_set_icon(dg_node_t* titlebar, std::int32_t image_id);
std::int32_t node_set_item_icon(dg_node_t* node, std::int32_t index, std::int32_t image_id);
std::int32_t app_set_command_icon(dg_app_t* app, std::int32_t command, std::int32_t image_id);
std::int32_t node_set_user_data(dg_node_t* node, std::uint64_t value);
std::int32_t node_set_drag_events(dg_node_t* node, std::int32_t enabled);
std::int32_t node_set_key_events(dg_node_t* node, std::int32_t enabled);
std::int32_t node_set_resize_events(dg_node_t* node, std::int32_t enabled);
std::int32_t node_get_user_data(dg_node_t* node, std::uint64_t* out_value);
std::int32_t app_set_tooltip_delay(dg_app_t* app, std::int32_t delay_ms);
std::int32_t window_set_close_confirmation(dg_window_t* window, std::int32_t enabled);
std::int32_t window_close(dg_window_t* window);
std::int32_t node_animate(dg_node_t* node, std::uint16_t prop_id, const dg_value* from,
                          const dg_value* to, std::uint32_t duration_ms, std::uint32_t curve);
std::int32_t node_set_transition(dg_node_t* node, std::uint16_t prop_id,
                                 std::uint32_t duration_ms, std::uint32_t curve);
std::int32_t animation_cancel(dg_window_t* window, std::int32_t animation);
std::int32_t app_set_reduced_motion(dg_app_t* app, std::int32_t enabled);
std::int32_t dialog_open(dg_window_t* window, const char* title, const char* body,
                         const char* const* buttons, std::uint32_t count,
                         std::int32_t default_button, std::int32_t cancel_button);
std::int32_t dialog_close(dg_window_t* window);
dg_node_t* tabs_add(dg_node_t* node, const char* label, std::int32_t disabled);
std::int32_t tabs_get_selected(dg_node_t* node);
std::int32_t tabs_set_selected(dg_node_t* node, std::int32_t index);
std::int32_t tree_set_items(dg_node_t* node, const char* const* labels,
                            const std::int32_t* depths, const std::uint32_t* flags,
                            std::uint32_t count);
std::int32_t tree_get_selected(dg_node_t* node);
std::int32_t tree_set_selected(dg_node_t* node, std::int32_t index);
std::int32_t tree_set_expanded(dg_node_t* node, std::int32_t index, std::int32_t expanded);
std::int32_t table_set_columns(dg_node_t* node, const char* const* titles, const float* widths,
                               const std::uint32_t* units, const std::uint32_t* flags,
                               std::uint32_t count);
std::int32_t table_set_cells(dg_node_t* node, const char* const* cells, std::uint32_t count,
                              std::uint32_t rows);
std::int32_t table_get_selected(dg_node_t* node);
std::int32_t table_set_selected(dg_node_t* node, std::int32_t row);
std::int32_t table_set_sort_indicator(dg_node_t* node, std::int32_t column,
                                      std::int32_t ascending);
std::int32_t debug_node_count(dg_window_t* window);

// ABI 0.2 enterprise features (src/abi/abi_enterprise.cpp).
std::int32_t app_add_shortcut(dg_app_t* app, const char* chord, std::uint16_t action_id);
std::int32_t window_add_shortcut(dg_node_t* scope, const char* chord, std::uint16_t action_id);
std::int32_t app_remove_shortcut(dg_app_t* app, const char* chord);
const char* chord_label(dg_app_t* app, const char* chord);
std::int32_t app_load_image(dg_app_t* app, const void* bytes, std::uint32_t len,
                            std::uint32_t svg_tint_argb);
std::int32_t app_release_image(dg_app_t* app, std::int32_t image_id);
std::int32_t app_retain_image(dg_app_t* app, std::int32_t image_id);
std::int32_t app_set_image_cache_limit(dg_app_t* app, std::uint64_t bytes);
std::int32_t app_load_image_ex(dg_app_t* app, const void* bytes, std::uint32_t len,
                               std::uint32_t svg_tint_argb, std::int32_t max_dimension,
                               std::uint32_t flags);
std::int32_t app_load_image_file_ex(dg_app_t* app, const char* path,
                                    std::uint32_t svg_tint_argb, std::int32_t max_dimension,
                                    std::uint32_t flags);
std::int32_t app_load_image_file(dg_app_t* app, const char* path, std::uint32_t svg_tint_argb);
std::int32_t list_set_rows(dg_node_t* node, const char* const* texts,
                           const char* const* secondaries, const std::uint32_t* icons,
                           const std::uint32_t* flags, const std::uint32_t* trailing_actions,
                           std::uint32_t count, std::int32_t item_height);
std::int32_t list_set_row_actions(dg_node_t* node, const std::uint32_t* icons,
                                  const char* const* tooltips, std::uint32_t count);
std::int32_t list_row_checked(dg_node_t* node, std::int32_t row);
std::int32_t tree_set_items_ex(dg_node_t* node, const char* const* labels,
                               const std::int32_t* depths, const std::uint32_t* flags,
                               const std::uint32_t* icons, const char* const* secondaries,
                               std::uint32_t count);
std::int32_t tree_row_checked(dg_node_t* node, std::int32_t index);
std::int32_t table_set_cells_ex(dg_node_t* node, const char* const* cells,
                                const std::uint32_t* icons, const std::uint32_t* flags,
                                std::uint32_t count, std::uint32_t rows);
std::int32_t list_set_row_keys(dg_node_t* node, const std::uint64_t* keys, std::uint32_t count);
std::int32_t tree_set_item_keys(dg_node_t* node, const std::uint64_t* keys, std::uint32_t count);
std::int32_t table_set_row_keys(dg_node_t* node, const std::uint64_t* keys, std::uint32_t count);
std::int32_t table_cell_checked(dg_node_t* node, std::int32_t row, std::int32_t column);
std::int32_t menubar_set_menus(dg_node_t* node, const char* const* titles,
                               const std::uint32_t* entry_counts, std::uint32_t menu_count,
                               const char* const* labels, const char* const* shortcut_labels,
                               const std::uint32_t* flags, const std::int32_t* commands,
                               std::uint32_t entry_total);
std::int32_t menubar_set_entry(dg_node_t* node, std::int32_t menu, std::int32_t item,
                               const char* label, const char* shortcut_label,
                               std::uint32_t flags, std::int32_t command);
std::int32_t menu_open_ex(dg_window_t* window, dg_node_t* anchor, std::int32_t x,
                          std::int32_t y, const char* const* labels, const std::uint32_t* flags,
                          const char* const* shortcut_labels, const std::int32_t* commands,
                          std::uint32_t count);
std::int32_t dialog_open_ex(dg_window_t* window, const char* title, const char* body,
                            const char* const* buttons, std::uint32_t count,
                            std::int32_t default_button, std::int32_t cancel_button,
                            dg_node_t* content);
std::int32_t dialog_set_button_disabled(dg_window_t* window, std::int32_t dialog_id,
                                        std::int32_t button, std::int32_t disabled);

}  // namespace dg::abi
