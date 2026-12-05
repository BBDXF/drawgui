// Typed handles to one component node of a dg::Window: Window::list(id),
// dropdown(id), tabs(id), tree(id), table(id), progress(id), slider(id),
// radio(id) and menu_bar(id) check the
// node's kind once and hand back the matching ref.
//
// A ref is a cheap value ({window, node}); copy it freely. It never keeps the
// node alive: every call re-checks it and answers kInvalidNode once the node
// was removed. A ref must not outlive its Window.

#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "drawgui/app/items.h"
#include "drawgui/app/status.h"
#include "drawgui/base/expected.h"
#include "drawgui/render/node_id.h"

namespace dg {

class Window;

namespace app_detail {
struct WinState;
}  // namespace app_detail

class ComponentRef {
 public:
  [[nodiscard]] NodeId node() const { return node_; }

 protected:
  ComponentRef(app_detail::WinState* window, NodeId node) : window_(window), node_(node) {}
  [[nodiscard]] app_detail::WinState& window() const { return *window_; }

 private:
  app_detail::WinState* window_;
  NodeId node_;
};

// NodeKind::kList: a virtualised list of text rows.
// EXPERIMENTAL: counters of a template list (frames painted, of which with an
// unbound visible row, provider calls, ROW_BIND events queued).
struct ListTemplateStats {
  std::uint64_t frames = 0;
  std::uint64_t stale_frames = 0;
  std::uint64_t provider_calls = 0;
  std::uint64_t bind_events = 0;
  std::uint64_t row_nodes = 0;  // row roots that exist now
};

class ListRef : public ComponentRef {
 public:
  // Replaces every row and clears the selection. `item_height` > 0 changes
  // the row height; 0 keeps it. At most limits::kListMaxItems rows.
  Status set_items(std::vector<std::string> items, int item_height = 0);
  // Incremental update: sets the row count to `total` (-1 keeps it; new rows
  // are empty, extra rows dropped) and replaces rows [first, first +
  // items.size()). Costs O(items.size()), not O(total), when the count is
  // unchanged. Keeps the selection (cleared if it falls past `total`), keys
  // and rich-row data. kInvalidArgument for a range outside `total`.
  Status update_items(int first, std::vector<std::string> items, int total = -1);
  // -1 = none.
  [[nodiscard]] Expected<int, Status> selected() const;
  // -1 deselects. Reports no event.
  Status select(int index);
  // Multi-select mode (Ctrl+click toggles, Shift+click ranges, Ctrl+A all).
  // Leaving it keeps only the focus row selected. Reports no event.
  Status set_multi(bool multi);
  [[nodiscard]] Expected<bool, Status> multi() const;
  // Every selected row, ascending (just `selected()` in single mode).
  [[nodiscard]] Expected<std::vector<int>, Status> selected_rows() const;
  // Replaces the selection (single mode keeps the last). Reports no event.
  Status select_rows(const std::vector<int>& rows);
  // Rich rows (text, secondary text, icon, check box, trailing actions);
  // replaces every row like set_items(). kValueOutOfRange for
  // trailing_actions above 8.
  Status set_rows(std::vector<RowItem> rows, int item_height = 0);
  // The trailing action buttons RowItem::trailing_actions picks from (at
  // most 8). A press reports RowPartEvent{kAction}.
  Status set_row_actions(std::vector<RowAction> actions);
  // A set_rows() row's check state; kNotApplicable for a row without one.
  [[nodiscard]] Expected<bool, Status> row_checked(int row) const;
  // Replaces every row's RowItem::key (set_items() rows included);
  // kInvalidArgument unless keys.size() == the row count.
  Status set_row_keys(std::vector<std::uint64_t> keys);
  // Row keys (RowItem/TreeEntry::key, TableRef::set_row_keys()): the key
  // of a row (0 = none), the row of a key (kUnknownId when no row has it,
  // kInvalidArgument for 0), and select(index_of(key)).
  [[nodiscard]] Expected<std::uint64_t, Status> key_of(int index) const;
  [[nodiscard]] Expected<int, Status> index_of(std::uint64_t key) const;
  Status select_key(std::uint64_t key);

  // -- Lazy container (doc/design/redesign.md) --------------------------------
  // Row provider: `fn(root, row, built_type)`. root empty = type query (return
  // the row's type id >= 0); else bind `root` (an empty or recycled row box;
  // built_type == the queried type means recycled). Empty fn = poll mode
  // (RowBindEvent + placeholder rows).
  using RowProvider = std::function<int(std::optional<NodeId>, int, int)>;
  // Makes the list lazy: `count` rows whose height is `row_height` until
  // measured (rows are laid out at their content height; the estimate only
  // sizes unmeasured rows and the scrollbar); only the visible window + a
  // small margin exists as nodes. Drops existing rows and keys.
  Status set_lazy(int row_height, int count, RowProvider provider);
  // New row count; the window is re-provided.
  Status set_row_count(int count);
  // Current row count (any feed: items, lazy, provider).
  [[nodiscard]] Expected<int, Status> row_count() const;
  // Data changes that keep selection, the scroll anchor (first visible row)
  // and measured heights stable. Inserted rows start at the estimate (key 0).
  Status insert_rows(int at, int n);
  Status remove_rows(int at, int n);
  // The n rows starting at `from` start at `to` afterwards.
  Status move_rows(int from, int n, int to);
  // Row keys (0 = none; empty vector = unkeyed). Existing rows are matched by
  // key: heights, selection, anchor and bound rows follow their key.
  Status set_lazy_keys(std::vector<std::uint64_t> keys);
  // Re-provides every materialised row (or re-announces them in poll mode).
  Status rebind_rows();
  // Visible rows (without the materialised margin): first/last, -1/-1 when
  // empty. kNotApplicable on a non-lazy list.
  Status visible_range(int* first, int* last) const;
  // Scrolls so `row` is placed per `align`: 0 nearest (minimum scroll), 1 start,
  // 2 center, 3 end. Clamped; kValueOutOfRange for a bad row/align.
  Status scroll_to_row(int row, int align);
  // The root box of materialised `row` (kNotApplicable otherwise). `built`
  // (may be null) = whether it was filled before (recycled); marks it filled.
  Expected<NodeId, Status> row_root(int row, bool* built);
  [[nodiscard]] Expected<ListTemplateStats, Status> template_stats() const;

 private:
  friend class Window;
  using ComponentRef::ComponentRef;
};

// NodeKind::kDropdown. Its placeholder is Window::set_text(DG_PROP_TEXT).
class DropdownRef : public ComponentRef {
 public:
  // Replaces the options (closing the popup) and clears the selection.
  Status set_items(std::vector<std::string> items);
  // -1 = none.
  [[nodiscard]] Expected<int, Status> selected() const;
  // -1 clears. Reports no event.
  Status select(int index);

 private:
  friend class Window;
  using ComponentRef::ComponentRef;
};

// NodeKind::kTabs: a strip of tabs, each with one caller-visible panel box.
class TabsRef : public ComponentRef {
 public:
  // Adds a tab and returns its (created, initially empty) panel node.
  // kValueOutOfRange past limits::kMaxTabs.
  [[nodiscard]] Expected<NodeId, Status> add(std::string label, bool disabled = false);
  [[nodiscard]] Expected<int, Status> selected() const;
  // kValueOutOfRange for a disabled or missing tab. Reports no event.
  Status select(int index);

 private:
  friend class Window;
  using ComponentRef::ComponentRef;
};

// NodeKind::kTree.
class TreeRef : public ComponentRef {
 public:
  // kInvalidArgument when an item is more than one level deeper than the
  // one before it, or past limits::kMaxDataItems.
  Status set_items(std::vector<TreeEntry> items);
  [[nodiscard]] Expected<int, Status> selected() const;
  // -1 deselects. Reports no event.
  Status select(int index);
  Status set_expanded(int index, bool expanded);
  // An item's check state (TreeEntry::check); kNotApplicable without one.
  [[nodiscard]] Expected<bool, Status> row_checked(int index) const;
  // Replaces every item's TreeEntry::key; kInvalidArgument unless
  // keys.size() == the item count.
  Status set_row_keys(std::vector<std::uint64_t> keys);
  // Row keys (RowItem/TreeEntry::key, TableRef::set_row_keys()): the key
  // of a row (0 = none), the row of a key (kUnknownId when no row has it,
  // kInvalidArgument for 0), and select(index_of(key)).
  [[nodiscard]] Expected<std::uint64_t, Status> key_of(int index) const;
  [[nodiscard]] Expected<int, Status> index_of(std::uint64_t key) const;
  Status select_key(std::uint64_t key);
  // Every row's height in logical pixels (DG_PROP_ROW_HEIGHT; default: the
  // theme's). kValueOutOfRange outside 1..1024. The row pool is rebuilt for
  // the new height; the selection is kept and scrolled into view.
  Status set_row_height(int px);

 private:
  friend class Window;
  using ComponentRef::ComponentRef;
};

// NodeKind::kTable. A header click on a sortable column reports a
// TableEvent::Kind::kSort request; sorting the rows is the caller's job.
class TableRef : public ComponentRef {
 public:
  // Replaces the columns and drops the rows and the sort indicator.
  // kInvalidArgument for none or more than limits::kMaxTableColumns.
  Status set_columns(std::vector<TableColumnSpec> columns);
  [[nodiscard]] Expected<int, Status> column_count() const;
  // One string per column per row (a missing cell shows empty).
  Status set_rows(std::vector<std::vector<std::string>> rows);
  [[nodiscard]] Expected<int, Status> selected() const;
  // -1 deselects. Reports no event.
  Status select(int row);
  // nullopt = no indicator.
  Status set_sort_indicator(std::optional<int> column, bool ascending);
  // set_rows() with icons and check boxes per cell.
  Status set_cells(std::vector<std::vector<TableCell>> rows);
  // A cell's check state (TableCell::check); kNotApplicable without one.
  [[nodiscard]] Expected<bool, Status> cell_checked(int row, int column) const;
  // One key per row (cleared by set_rows()/set_cells()); kInvalidArgument
  // unless keys.size() == the row count.
  Status set_row_keys(std::vector<std::uint64_t> keys);
  // Row keys (RowItem/TreeEntry::key, TableRef::set_row_keys()): the key
  // of a row (0 = none), the row of a key (kUnknownId when no row has it,
  // kInvalidArgument for 0), and select(index_of(key)).
  [[nodiscard]] Expected<std::uint64_t, Status> key_of(int index) const;
  [[nodiscard]] Expected<int, Status> index_of(std::uint64_t key) const;
  Status select_key(std::uint64_t key);
  // Every body row's height in logical pixels (DG_PROP_ROW_HEIGHT; default:
  // the theme's); the header keeps the theme's. kValueOutOfRange outside
  // 1..1024. The row pool is rebuilt for the new height; the selection is
  // kept and scrolled into view.
  Status set_row_height(int px);

 private:
  friend class Window;
  using ComponentRef::ComponentRef;
};

// NodeKind::kProgress. The same values as DG_PROP_VALUE/DG_PROP_INDETERMINATE.
class ProgressRef : public ComponentRef {
 public:
  // 0..1; kValueOutOfRange otherwise.
  Status set_value(float value);
  [[nodiscard]] Expected<float, Status> value() const;
  Status set_indeterminate(bool indeterminate);
  [[nodiscard]] Expected<bool, Status> indeterminate() const;

 private:
  friend class Window;
  using ComponentRef::ComponentRef;
};

// NodeKind::kSlider: a horizontal track whose thumb a drag, a press on the
// track or the keys (Left/Right/Up/Down a step, PageUp/PageDown a tenth of
// the range, Home/End the ends) move. User changes report a SliderEvent;
// these calls report none. The same values as DG_PROP_VALUE/MIN_VALUE/
// MAX_VALUE/STEP. Defaults: 0..100, step 0 (continuous), value 0.
class SliderRef : public ComponentRef {
 public:
  // Clamped to the range and snapped to the step. kValueOutOfRange for a
  // non-finite value.
  Status set_value(float value);
  [[nodiscard]] Expected<float, Status> value() const;
  // kValueOutOfRange unless min < max (both finite) and step >= 0. The value
  // is re-clamped and re-snapped.
  Status set_range(float min_value, float max_value, float step = 0.0F);
  [[nodiscard]] Expected<float, Status> min_value() const;
  [[nodiscard]] Expected<float, Status> max_value() const;
  [[nodiscard]] Expected<float, Status> step() const;

 private:
  friend class Window;
  using ComponentRef::ComponentRef;
};

// NodeKind::kRadio: a round checkbox in a group (DG_PROP_RADIO_GROUP,
// default 0) of its window; selecting one clears the others in the group.
// A click selects it (a ClickEvent follows); Left/Up and Right/Down on a
// focused radio move focus and the selection to the previous/next enabled
// radio of its group, in creation order, wrapping (a ClickEvent with
// clicks = 0 follows). Window::checked() reads it.
class RadioRef : public ComponentRef {
 public:
  // Selects it (clearing the rest of its group). Reports no event.
  Status select();
  [[nodiscard]] Expected<bool, Status> selected() const;
  // Moves it to another group; kValueOutOfRange outside +-2^24. A selected
  // radio joining a group with a selection is cleared.
  Status set_group(int group);
  [[nodiscard]] Expected<int, Status> group() const;

 private:
  friend class Window;
  using ComponentRef::ComponentRef;
};

// NodeKind::kMenuBar: a row of titles, each dropping down a menu of
// MenuEntry rows. Choosing one reports MenuEvent{anchor = the bar,
// bar_menu, item, command}.
class MenuBarRef : public ComponentRef {
 public:
  // Replaces every menu (closing an open one).
  Status set_menus(std::vector<MenuBarMenu> menus);
  // Replaces one entry (e.g. to toggle checked/disabled); kValueOutOfRange
  // for a missing menu/item.
  Status set_entry(int menu, int item, MenuEntry entry);

 private:
  friend class Window;
  using ComponentRef::ComponentRef;
};

}  // namespace dg
