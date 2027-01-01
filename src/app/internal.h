// Seams between the src/app translation units. Nothing here is public API.

#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "app/state.h"
#include "drawgui/props/node_props.h"
#include "drawgui/widget/widget_set.h"

namespace dg::app_detail {

// -- window.cpp: records and events -------------------------------------------

[[nodiscard]] NodeRecord* record_of(WinState& window, dg::NodeId id);
[[nodiscard]] const NodeRecord* record_of(const WinState& window, dg::NodeId id);
// Every record of `window`, in creation order.
[[nodiscard]] std::vector<NodeRecord*> records_in_order(WinState& window);
// `id` when it has a record, else none.
[[nodiscard]] std::optional<dg::NodeId> exact_node(const WinState& window, dg::NodeId id);
// The nearest ancestor-or-self of `id` that has a record.
[[nodiscard]] std::optional<dg::NodeId> nearest_node(const WinState& window, dg::NodeId id);
void emit(AppState& app, const dg::Event& event);
[[nodiscard]] dg::Status to_status(dg::PropStatus status);

// ABI 0.47: GL image bookkeeping (WinState::gl_images). drop_gl_image()
// fires one node's release and erases its record; blank_gl_images() fires
// every release the window holds and blanks each node's picture (the
// renderer changed underneath it). Both are idempotent - a node without a
// GL record is a no-op.
void drop_gl_image(WinState& window, dg::NodeId node);
void blank_gl_images(WinState& window);

[[nodiscard]] bool is_text_editor(const WinState& window, dg::NodeId id);
[[nodiscard]] bool is_text_area(const WinState& window, dg::NodeId id);
// Adds a node of `kind` under `parent_id` (any node, composed or not), with
// its default box and composed children, and records it.
dg::NodeId attach_new(WinState& window, NodeKind kind, dg::NodeId parent_id);

// -- chrome.cpp: borderless windows, title bar, window outline ----------------------

// After a borderless window opened: hit test, native frame.
void chrome_install(WinState& window);
// Once per pump, before painting: maximize glyph, caption hover colours, focus.
void chrome_tick(WinState& window);
// The theme changed: title bar colours.
void chrome_restyle(WinState& window);
// After repaint(): (re)draws the 1px outline; adds the device rects it touched.
void chrome_paint_ring(WinState& window, bool damaged, std::vector<dg::PixelRect>& device_rects);
// Whether the ring needs drawing/presenting even though the tree did not change.
[[nodiscard]] bool chrome_ring_stale(const WinState& window);
// A completed click on a caption button: runs its action. True = it was one.
bool chrome_caption_click(WinState& window, dg::NodeId node);
// A press on a drag region: two quick ones toggle maximize.
void chrome_title_press(WinState& window);
[[nodiscard]] bool chrome_is_drag_point(WinState& window, dg::PixelPoint logical);
void chrome_before_remove(WinState& window, const std::vector<dg::NodeId>& subtree);

// -- theme.cpp ------------------------------------------------------------------

// The app's active theme and variant, else the builtin theme (dark).
// Border width / colour / radius props: forwarded to a node's frame_part.
[[nodiscard]] bool is_frame_prop(std::uint16_t prop_id);

[[nodiscard]] std::pair<const dg::Theme*, dg::ThemeVariant> theme_for(const AppState& app);
[[nodiscard]] dg::DisabledPalette disabled_palette_for(const AppState& app);
[[nodiscard]] dg::ScrollbarStyle scrollbar_style_for(const AppState& app);
// Re-applies the active theme to every open window.
void reapply_theme(AppState& app);

// -- focus.cpp --------------------------------------------------------------------

// Every focus change ends here: the editors' side effects, then one
// FocusChangedEvent.
void apply_focus_change(WinState& window, const dg::FocusChange& change);
void set_editor_focus(WinState& window, dg::NodeId id, bool focused);
// After a popup moved Focus itself: the editors' focus/blur side effects.
void sync_editor_focus(WinState& window, std::optional<dg::NodeId> before);
// Points the platform IME's candidate window at a focused text area's caret.
void follow_caret(WinState& window, dg::NodeId area);
void sync_disabled(WinState& window, dg::NodeId node);
// Reports a focus move a component made by itself.
void report_focus_drift(WinState& window);

// -- pointer.cpp / keys.cpp ---------------------------------------------------------

void process_pointer_event(WinState& window, const dg::PointerEvent& event);
void process_key_event(WinState& window, const dg::KeyEvent& event);
[[nodiscard]] bool is_scroller(const WinState& window, dg::NodeId id);
[[nodiscard]] int viewport_extent(const WinState& window, dg::NodeId owner);

// -- animation.cpp ----------------------------------------------------------------

[[nodiscard]] dg::AnimTime anim_now(const AppState& app);
void sync_animation_clock(WinState& window);
// The write of a property with a declared transition (Window::
// set_transition()); nullopt when (target, prop_id) has none.
[[nodiscard]] std::optional<dg::PropWrite> transition_write(WinState& window, dg::NodeId target,
                                                            std::uint16_t prop_id,
                                                            const dg::PropValue& value);
// Advances the window's animations to now and queues AnimationFinishedEvent.
void tick_animations(WinState& window);
// `timeout_ms` cut to one frame while any window animates.
[[nodiscard]] int clamp_animation_timeout(const AppState& app, int timeout_ms);

// -- pump.cpp ---------------------------------------------------------------------

void process_pump(AppState& app, int timeout_ms);
void relayout(WinState& window);
bool ensure_surface_current(WinState& window);

// -- components/editors.cpp -------------------------------------------------------

void restyle_editors(WinState& window);
bool insert_into_editor(WinState& window, dg::NodeId editor, const std::string& text);
void refresh_editor_text(WinState& window, const NodeRecord& record);
// Shows/hides and places an editor's placeholder (empty text, not composing).
void sync_placeholder(WinState& window, const NodeRecord& record);
// A text field's prefix / suffix icons (Window::set_item_icon()): creates the
// icon nodes, widens the text inset, and (place_) positions them after layout.
void apply_editor_icons(WinState& window, NodeRecord& record);
void place_editor_icons(WinState& window, NodeRecord& record);
// DG_PROP_PADDING_* on a text editor: its symmetric text inset.
dg::Status set_editor_padding(WinState& window, const NodeRecord& record,
                              const dg::PropValue& value);

// -- components/list.cpp ----------------------------------------------------------

// Lazy container: materialises the scroll window's rows (provider / ROW_BIND),
// recycles by type, trims the pool. Idempotent.
bool lazy_sync(WinState& window, const NodeRecord& record);
void lazy_resync(WinState& window, const NodeRecord& record);
void lazy_release_all(WinState& window, const NodeRecord& record);
void lazy_drop_rows(WinState& window, const NodeRecord& record);
// Per damaged frame: counts frames / frames with an unbound visible row.
void count_template_frame(WinState& window);
void paint_list_rows(WinState& window, const NodeRecord& record,
                     const std::vector<dg::ListSlot>& rows, bool bind = false);
// The lazy container and row `node` sits in.
[[nodiscard]] std::optional<std::pair<dg::NodeId, int>> template_row_of(const WinState& window,
                                                                        dg::NodeId node);
void repaint_list(WinState& window, const NodeRecord& record);
// Lazy list: pushes :hover/:selected/:focus onto the row roots and descendants.
void lazy_apply_states(WinState& window, const NodeRecord& record);
void list_pointer_over(WinState& window, dg::PixelPoint at);
void restyle_list_frame(WinState& window, const NodeRecord& record);
void apply_scroll_result(WinState& window, dg::NodeId owner, const dg::ScrollResult& result);
// Scrolls a scroll view / list / text area by (dx, dy) device pixels, clamped.
void scroll_container_by(WinState& window, dg::NodeId id, int dx, int dy);
bool press_list_row(WinState& window, dg::PixelPoint at, int clicks,
                    dg::Modifier mods = dg::Modifier::kNone);
// The enabled runtime List under `at` (any part of it), or nothing.
[[nodiscard]] std::optional<dg::NodeId> list_at(WinState& window, dg::PixelPoint at);
dg::Status set_list_prop(WinState& window, const NodeRecord& record, std::uint16_t prop_id,
                         const dg::PropValue& value);
void resync_list(WinState& window, const NodeRecord& record);
bool ensure_list_pool(WinState& window, const NodeRecord& record, int viewport);
// A pointer move: shows a hovered row action's tooltip (borrowed onto the
// list record while hovered).
void list_pointer_clear(WinState& window);
void hover_list_actions(WinState& window, dg::PixelPoint at);

// -- Row parts (list.cpp / tree.cpp / table.cpp) -----------------------------------

// The row a secondary press over a List/Tree/Table `record` lands on: it is
// selected first (its normal select event queued) and named for the
// ContextClickEvent. Empty outside the rows.
struct RowHit {
  std::optional<int> item;
  std::optional<int> column;
  std::uint64_t key = 0;
};
RowHit list_context_row(WinState& window, NodeRecord& record, dg::PixelPoint at);
RowHit tree_context_row(WinState& window, NodeRecord& record, dg::PixelPoint at);
RowHit table_context_row(WinState& window, NodeRecord& record, dg::PixelPoint at);
// Space on a focused Tree/Table: toggles the selected row's check box
// (RowPartEvent{kCheck}). True when consumed.
bool toggle_tree_row_check(WinState& window, NodeRecord& record);
bool toggle_table_row_check(WinState& window, NodeRecord& record);

// -- components/scroll_view.cpp ---------------------------------------------------

void follow_scroll_axis(WinState& window, const NodeRecord& record);

}  // namespace dg::app_detail
