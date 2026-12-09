// NodeKind::kList: a fixed pool of recycled rows painted from the items
// Window::list_set_items() copied, with a scrollbar and a selected row.

#include <algorithm>
#include <cstddef>
#include <functional>
#include <unordered_map>
#include <optional>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include "app/components/components.h"
#include "app/internal.h"
#include "drawgui/render/node_lifecycle.h"
#include "ui/control_visuals.h"

namespace dg::app_detail {
namespace {

// The default box. A list recycles kListPool rows, so at most kListPool - 2
// rows can be visible at once (list_sync() needs one spare row at each edge).
constexpr int kListWidth = 240;
constexpr int kListHeight = 200;
constexpr int kListPool = 32;
// The frame TreeView / Table draw (control_visuals' build_frame()): a 1px
// color.border outline around a color.surface fill, square corners.
constexpr int kListFrame = 1;

// Everything comes from the same dg::ControlStyle TreeView / Table are
// built from (control_style_from_theme()), so the three share one border,
// fill, text colour, soft selection tint, row height, inset and font size.
struct ListPalette {
  dg::Color text;
  dg::Color selection;
  dg::Color fill;
  dg::Color border;
};

ListPalette list_palette_for(const AppState& app) {
  const dg::ControlStyle style = components::control_style(app);
  return ListPalette{style.on_surface, dg::control_visuals::selection_fill(style), style.surface,
                     style.border};
}

// A rich pool row's children: check box, icon, secondary text, then one
// image per trailing action (kMaxRowActions of them).
constexpr std::size_t kPartCheck = 0;
constexpr std::size_t kPartIcon = 1;
constexpr std::size_t kPartSecondary = 2;
constexpr std::size_t kPartFirstAction = 3;
constexpr std::size_t kMaxRowActions = 8;
constexpr std::size_t kRowParts = kPartFirstAction + kMaxRowActions;

// Gives every pool row its part children (once); the pool size is kept.
void make_list_rich(WinState& window, NodeRecord& record) {
  ListState& state = std::get<ListState>(record.state);
  if (state.rich) {
    return;
  }
  state.rich = true;
  dg::ControlContext ctx = components::controls(window);
  for (const dg::NodeId row : window.widgets.at(record.id).list_pool) {
    for (std::size_t i = 0; i < kRowParts; ++i) {
      (void)dg::control_visuals::add_part(ctx, row);
    }
  }
}

}  // namespace

// The list node's own frame, re-themed; a colour the app overrode is kept.
void restyle_list_frame(WinState& window, const NodeRecord& record) {
  const ListState& list = std::get<ListState>(record.state);
  dg::RenderTree& tree = window.tree.render();
  const ListPalette palette = list_palette_for(window.app);
  dg::NodeStyle style = tree.style(record.id);
  bool changed = false;
  if (style.fill == list.frame_fill && style.fill != palette.fill) {
    style.fill = palette.fill;
    changed = true;
  }
  if (style.border_color == list.frame_border && style.border_color != palette.border) {
    style.border_color = palette.border;
    changed = true;
  }
  list.frame_fill = palette.fill;
  list.frame_border = palette.border;
  if (changed) {
    tree.set_style(record.id, style);
  }
}

namespace {

// Places one rich row's parts; returns the main text's {pad_left, pad_right}.
std::pair<int, int> paint_row_parts(WinState& window, dg::ControlContext& ctx,
                                    const ListState& list, dg::NodeId row,
                                    const dg::RowItem* item) {
  namespace cv = dg::control_visuals;
  dg::RenderTree& tree = window.tree.render();
  const std::vector<dg::NodeId> kids = tree.children(row);
  if (kids.size() < kRowParts) {
    return {0, 0};
  }
  const dg::PixelRect bounds = tree.local_bounds(row);
  const int h = bounds.height;
  const int pad = ctx.style.padding;
  int x = pad;
  const std::optional<bool> check = item != nullptr ? item->check : std::nullopt;
  cv::paint_check(ctx, kids[kPartCheck], x, h, check);
  if (check.has_value()) {
    x += cv::kCheckSize + cv::kPartGap;
  }
  const dg::ImageId icon = item != nullptr ? item->icon : dg::ImageId{};
  cv::paint_icon(ctx, kids[kPartIcon],
                 dg::PixelRect{x, std::max(0, (h - cv::kIconSize) / 2), cv::kIconSize,
                               cv::kIconSize},
                 icon);
  if (icon.is_valid()) {
    x += cv::kIconSize + cv::kPartGap;
  }
  int right = bounds.width - (pad / 2);
  const std::size_t shown =
      item == nullptr ? 0
                      : std::min<std::size_t>({item->trailing_actions, list.actions.size(),
                                               kMaxRowActions});
  for (std::size_t k = kMaxRowActions; k-- > 0;) {
    const dg::NodeId node = kids[kPartFirstAction + k];
    if (k >= shown) {
      cv::hide_part(ctx, node);
      continue;
    }
    right -= cv::kActionBox;
    const int inset = (cv::kActionBox - cv::kIconSize) / 2;
    const dg::ImageId image = list.actions[k].icon;
    if (image.is_valid()) {
      cv::paint_icon(ctx, node,
                     dg::PixelRect{right + inset, std::max(0, (h - cv::kIconSize) / 2),
                                   cv::kIconSize, cv::kIconSize},
                     image);
    } else {
      cv::hide_part(ctx, node);
    }
  }
  int pad_right = bounds.width - right;
  const std::string& secondary = item != nullptr ? item->secondary : std::string();
  if (!secondary.empty()) {
    const int width = cv::text_width(ctx, ctx.style.font_size, secondary);
    const int left = std::max(x, right - width - (pad / 2));
    cv::paint_part_text(ctx, kids[kPartSecondary],
                        dg::PixelRect{left, 0, std::max(0, right - left - (pad / 2)), h},
                        secondary, dg::TextAlign::kRight);
    pad_right = bounds.width - left;
  } else {
    cv::hide_part(ctx, kids[kPartSecondary]);
  }
  return {x - pad, std::max(0, pad_right - pad)};
}

}  // namespace

void count_template_frame(WinState& window) {
  for (auto& entry : window.records) {
    NodeRecord& record = entry.second;
    if (record.kind != NodeKind::kList) {
      continue;
    }
    const ListState& state = std::get<ListState>(record.state);
    if (!state.lazy || !window.widgets.has(record.id)) {
      continue;
    }
    const dg::Widget& widget = window.widgets.at(record.id);
    ++state.stats.frames;
    bool stale = false;
    for (std::size_t i = 0; i < widget.list_assigned.size(); ++i) {
      const int row = widget.list_assigned[i];
      if (row >= 0 && static_cast<std::size_t>(row) < state.rows_size() &&
          (i >= state.bound_row.size() || state.bound_row[i] != row)) {
        stale = true;
      }
    }
    if (stale) {
      ++state.stats.stale_frames;
    }
  }
}

// Paints recycled list rows with the items they now show.
void paint_list_rows(WinState& window, const NodeRecord& record,
                     const std::vector<dg::ListSlot>& rows, bool /*bind*/) {
  const ListState& list = std::get<ListState>(record.state);
  dg::RenderTree& tree = window.tree.render();
  const ListPalette palette = list_palette_for(window.app);
  std::optional<dg::ControlContext> ctx;
  if (list.rich) {
    ctx.emplace(components::controls(window));
  }
  for (const dg::ListSlot& row : rows) {
    const bool in_range = row.logical_index >= 0 &&
                          static_cast<std::size_t>(row.logical_index) < list.rows_size();
    if (list.lazy) {
      // Lazy rows: the provider/app owns the row's content; only the
      // selection fill is ours.
      tree.set_fill(row.node, in_range && list.is_selected(row.logical_index) ? palette.selection
                                                                             : dg::Color{});
      continue;
    }
    const auto index = static_cast<std::size_t>(row.logical_index);
    dg::TextStyle text = tree.style(row.node).text;
    text.text = in_range ? list.items[index] : std::string();
    text.color = palette.text;
    if (ctx.has_value()) {
      const dg::RowItem* item = in_range && index < list.rows.size() ? &list.rows[index] : nullptr;
      const auto [left, right] = paint_row_parts(window, *ctx, list, row.node, item);
      text.pad_left = left;
      text.pad_right = right;
    }
    tree.set_text(row.node, text);
    tree.set_fill(row.node, in_range && list.is_selected(row.logical_index) ? palette.selection
                                                                           : dg::Color{});
  }
}

// Every pool row of a list that currently shows an item, repainted (after a
// selection or theme change).
void repaint_list(WinState& window, const NodeRecord& record) {
  const dg::Widget& widget = window.widgets.at(record.id);
  std::vector<dg::ListSlot> rows;
  for (std::size_t i = 0; i < widget.list_pool.size() && i < widget.list_assigned.size(); ++i) {
    if (widget.list_assigned[i] >= 0) {
      rows.push_back(dg::ListSlot{widget.list_pool[i], widget.list_assigned[i]});
    }
  }
  paint_list_rows(window, record, rows);
  lazy_apply_states(window, record);
}

void apply_scroll_result(WinState& window, dg::NodeId owner, const dg::ScrollResult& result) {
  if (result.slots.empty()) {
    return;
  }
  const NodeRecord* record = record_of(window, owner);
  if (record != nullptr && record->kind == NodeKind::kList &&
      std::get<ListState>(record->state).lazy) {
    lazy_sync(window, *record);  // the marker slot: the offset moved
    return;
  }
  if (record != nullptr && record->kind == NodeKind::kList) {
    paint_list_rows(window, *record, result.slots, true);
  }
}

namespace {

struct ListRowAt {
  NodeRecord* record = nullptr;
  int index = -1;
  // The rich part pressed, if any (kRowParts = the row itself).
  std::size_t part = kRowParts;
};

// The list row (and part) under `at`, for an enabled list.
ListRowAt list_row_at(WinState& window, dg::PixelPoint at) {
  dg::RenderTree& tree = window.tree.render();
  const std::optional<dg::NodeId> hit = tree.hit_test(at);
  const std::optional<dg::NodeId> list =
      hit.has_value() ? window.widgets.list_owner_of(tree, *hit) : std::nullopt;
  if (!list.has_value() || dg::is_disabled(tree, *list)) {
    return {};
  }
  NodeRecord* record = record_of(window, *list);
  if (record == nullptr || std::get_if<ListState>(&record->state) == nullptr) {
    return {};
  }
  const ListState& state = std::get<ListState>(record->state);
  const dg::Widget& widget = window.widgets.at(*list);
  // Climb from the hit node to its pool row.
  dg::NodeId node = *hit;
  dg::NodeId child = node;
  while (node != *list) {
    const auto slot = std::find(widget.list_pool.begin(), widget.list_pool.end(), node);
    if (slot != widget.list_pool.end()) {
      const auto i = static_cast<std::size_t>(slot - widget.list_pool.begin());
      const int index = i < widget.list_assigned.size() ? widget.list_assigned[i] : -1;
      if (index < 0 || static_cast<std::size_t>(index) >= state.rows_size()) {
        return {};
      }
      ListRowAt out{record, index, kRowParts};
      if (child != node && state.rich) {
        const std::vector<dg::NodeId> kids = tree.children(node);
        const auto part = static_cast<std::size_t>(
            std::find(kids.begin(), kids.end(), child) - kids.begin());
        out.part = part;
      }
      return out;
    }
    const dg::NodeId parent = tree.parent(node);
    if (parent == node) {
      break;
    }
    child = node;
    node = parent;
  }
  return {};
}

}  // namespace

std::optional<dg::NodeId> list_at(WinState& window, dg::PixelPoint at) {
  dg::RenderTree& tree = window.tree.render();
  const std::optional<dg::NodeId> hit = tree.hit_test(at);
  const std::optional<dg::NodeId> list =
      hit.has_value() ? window.widgets.list_owner_of(tree, *hit) : std::nullopt;
  if (!list.has_value() || dg::is_disabled(tree, *list)) {
    return std::nullopt;
  }
  const NodeRecord* record = record_of(window, *list);
  if (record == nullptr || record->kind != NodeKind::kList) {
    return std::nullopt;
  }
  return list;
}

// A primary press on a list row selects it and queues a ListSelectEvent,
// then a ClickEvent naming the row. A press on a row's check box or action
// button reports RowPartEvent instead and leaves the selection alone. True
// when `at` hit a row of an enabled list.
bool press_list_row(WinState& window, dg::PixelPoint at, int clicks, dg::Modifier mods) {
  const ListRowAt row = list_row_at(window, at);
  if (row.record == nullptr) {
    return false;
  }
  NodeRecord& record = *row.record;
  apply_focus_change(window, window.focus.set_guarded(window.tree.render(), record.id));
  ListState& state = std::get<ListState>(record.state);
  const auto index = static_cast<std::size_t>(row.index);
  const dg::RowItem* item = index < state.rows.size() ? &state.rows[index] : nullptr;
  using Part = dg::events::RowPartEvent::Part;
  if (item != nullptr && row.part == kPartCheck && item->check.has_value()) {
    state.rows[index].check = !*item->check;
    repaint_list(window, record);
    emit(window.app, dg::events::RowPartEvent{window.sdl_window, record.id, row.index, -1,
                                              Part::kCheck, -1, state.rows[index].key});
    return true;
  }
  if (item != nullptr && row.part >= kPartFirstAction && row.part < kRowParts) {
    const int action = static_cast<int>(row.part - kPartFirstAction);
    emit(window.app, dg::events::RowPartEvent{window.sdl_window, record.id, row.index, -1,
                                              Part::kAction, action, item->key});
    return true;
  }
  if (state.multi && dg::has(mods, dg::Modifier::kMod)) {
    if (!state.multi_sel.erase(row.index)) state.multi_sel.insert(row.index);
    state.anchor = row.index;
  } else if (state.multi && dg::has(mods, dg::Modifier::kShift) && state.anchor >= 0) {
    state.multi_sel.clear();
    for (int i = std::min(state.anchor, row.index); i <= std::max(state.anchor, row.index); ++i) {
      state.multi_sel.insert(i);
    }
  } else if (state.multi) {
    state.multi_sel = {row.index};
    state.anchor = row.index;
  }
  state.selected = row.index;
  repaint_list(window, record);
  emit(window.app, dg::events::ListSelectEvent{window.sdl_window, record.id, row.index, clicks});
  dg::events::ClickEvent click{window.sdl_window, record.id, at.x, at.y, clicks, row.index};
  if (state.lazy) {
    click.container = record.id;
  }
  click.item_key = item != nullptr ? item->key : 0;
  emit(window.app, click);
  return true;
}

RowHit list_context_row(WinState& window, NodeRecord& record, dg::PixelPoint at) {
  const ListRowAt row = list_row_at(window, at);
  if (row.record != &record) {
    return {};
  }
  ListState& state = std::get<ListState>(record.state);
  if (state.selected != row.index) {
    state.selected = row.index;
    repaint_list(window, record);
    emit(window.app, dg::events::ListSelectEvent{window.sdl_window, record.id, row.index, 1});
  }
  const auto index = static_cast<std::size_t>(row.index);
  return RowHit{row.index, std::nullopt, index < state.rows.size() ? state.rows[index].key : 0};
}

void list_pointer_over(WinState& window, dg::PixelPoint at) {
  const ListRowAt row = list_row_at(window, at);
  for (NodeRecord* record : records_in_order(window)) {
    ListState* state = std::get_if<ListState>(&record->state);
    if (state == nullptr || !state->lazy) {
      continue;
    }
    const int want = record == row.record ? row.index : -1;
    if (state->hover_row != want) {
      state->hover_row = want;
      lazy_apply_states(window, *record);
    }
  }
}

void list_pointer_clear(WinState& window) {
  for (NodeRecord* record : records_in_order(window)) {
    ListState* state = std::get_if<ListState>(&record->state);
    if (state != nullptr && state->lazy && state->hover_row != -1) {
      state->hover_row = -1;
      lazy_apply_states(window, *record);
    }
  }
}

void hover_list_actions(WinState& window, dg::PixelPoint at) {
  list_pointer_over(window, at);
  const ListRowAt row = list_row_at(window, at);
  const std::string* text = nullptr;
  if (row.record != nullptr && row.part >= kPartFirstAction && row.part < kRowParts) {
    const ListState& state = std::get<ListState>(row.record->state);
    const std::size_t action = row.part - kPartFirstAction;
    if (action < state.actions.size() && !state.actions[action].tooltip.empty()) {
      text = &state.actions[action].tooltip;
    }
  }
  // Give back every other list's borrowed tooltip.
  for (NodeRecord* record : records_in_order(window)) {
    ListState* state = std::get_if<ListState>(&record->state);
    if (state == nullptr || !state->tooltip_borrowed) {
      continue;
    }
    if (record->tooltip != state->borrowed_tooltip) {
      state->tooltip_borrowed = false;  // the app set its own since
      continue;
    }
    if (record == row.record && text != nullptr && *text == state->borrowed_tooltip) {
      continue;
    }
    record->tooltip = state->own_tooltip;
    state->tooltip_borrowed = false;
    dg::UiContext ctx = components::ui(window);
    if (window.tooltip.shown_for() == record->id) {
      window.tooltip.hide(ctx);
    }
    if (record->tooltip.empty()) {
      window.tooltip.unbind(record->id);
    } else {
      window.tooltip.bind(record->id, record->tooltip);
    }
  }
  if (text == nullptr) {
    return;
  }
  ListState& state = std::get<ListState>(row.record->state);
  if (state.tooltip_borrowed) {
    return;
  }
  state.own_tooltip = row.record->tooltip;
  state.borrowed_tooltip = *text;
  state.tooltip_borrowed = true;
  row.record->tooltip = *text;
  window.tooltip.bind(row.record->id, *text);
}

// Vertical only, and DG_PROP_FONT_SIZE goes to every recycled row so the
// size survives recycling.
dg::Status set_list_prop(WinState& window, const NodeRecord& record, std::uint16_t prop_id,
                         const dg::PropValue& value) {
  if (prop_id == DG_PROP_SCROLL_AXIS || prop_id == DG_PROP_OVERFLOW_X ||
      prop_id == DG_PROP_OVERFLOW_Y) {
    return dg::Status::kUnsupported;
  }
  for (const dg::NodeId row : window.widgets.at(record.id).list_pool) {
    const dg::PropWrite result =
        dg::set_prop(window.tree, row, static_cast<dg_prop_id>(prop_id), value);
    if (!result.ok()) {
      return to_status(result.status);
    }
  }
  return dg::Status::kOk;
}

// Grows the row pool so it covers the viewport (plus a spare row at each
// edge). Never shrinks. Returns true when rows were added (every slot's
// assignment is then stale: the caller list_reset()s).
bool ensure_list_pool(WinState& window, const NodeRecord& record, int viewport) {
  dg::Widget widget = window.widgets.at(record.id);
  const int item = std::max(1, widget.list_item_extent);
  const auto needed =
      static_cast<std::size_t>(std::max(0, viewport) / item + 3);
  if (widget.list_pool.empty() || widget.list_pool.size() >= needed) {
    return false;
  }
  const dg::NodeId first = widget.list_pool.front();
  const dg::BoxStyle box = window.tree.box(first);
  const dg::NodeStyle style = window.tree.render().style(first);
  const bool rich = std::get<ListState>(record.state).rich;
  dg::ControlContext ctx = components::controls(window);
  while (widget.list_pool.size() < needed) {
    const dg::NodeId row = window.tree.add_child(record.id, box, style);
    widget.list_pool.push_back(row);
    if (rich) {
      for (std::size_t i = 0; i < kRowParts; ++i) {
        (void)dg::control_visuals::add_part(ctx, row);
      }
    }
  }
  window.widgets.attach(record.id, widget);
  window.relaid = true;
  return true;
}

// After a layout pass that re-placed nodes: the rows and the scrollbar.
void resync_list(WinState& window, const NodeRecord& record) {
  dg::RenderTree& tree = window.tree.render();
  const int extent = viewport_extent(window, record.id);
  if (std::get<ListState>(record.state).lazy) {
    lazy_resync(window, record);
    window.widgets.sync_scrollbar(tree, record.id, viewport_extent(window, record.id));
    return;
  }
  ensure_list_pool(window, record, extent);
  const std::vector<dg::ListSlot> slots = window.widgets.list_reset(
      tree, record.id, static_cast<int>(std::get<ListState>(record.state).count()), extent);
  paint_list_rows(window, record, slots);
  window.widgets.sync_scrollbar(tree, record.id, extent);
}

// -- Lazy container (doc/design/redesign.md) ----------------------------------

namespace {

constexpr int kLazyMargin = 2;  // rows kept materialised beyond each viewport edge

void set_row_visible(WinState& window, dg::NodeId node, bool visible) {
  dg::BoxStyle box = window.tree.box(node);
  if (box.visible != visible) {
    box.visible = visible;
    window.tree.set_box(node, box);
  }
  const dg::NodeStyle& style = window.tree.render().style(node);
  if (style.visible != visible) {
    dg::NodeStyle next = style;
    next.visible = visible;
    window.tree.render().set_style(node, next);
  }
}

// The engine owns a row root's width and position: the list's content width,
// `top` from the row-offset model (its own layout kind - leaf, row, column -
// stays the app's). The height is the app's (auto = content, measured after
// layout) in provider mode; poll-mode placeholders get the estimate. Writes
// only on a change.
void place_row_root(WinState& window, dg::NodeId node, std::optional<int> fixed_height, int top) {
  dg::BoxStyle box = window.tree.box(node);
  if ((fixed_height.has_value() && box.height != fixed_height) || box.width.has_value() ||
      box.percent.width != 100.0F || box.top != top || !box.visible) {
    if (fixed_height.has_value()) {
      box.height = fixed_height;
    }
    box.width.reset();
    box.percent.width = 100.0F;
    box.top = top;
    box.visible = true;
    window.tree.set_box(node, box);
  }
  set_row_visible(window, node, true);
}

// In-row controls are mouse-only: out of the Tab order (the list is the stop).
void drop_tab_stops(WinState& window, dg::NodeId id) {
  for (const dg::NodeId child : window.tree.render().children(id)) {
    if (dg::Widget* widget = window.widgets.mutable_widget(child)) {
      if (!widget->tab_index.has_value() || *widget->tab_index >= 0) {
        widget->tab_index = -1;
      }
    }
    drop_tab_stops(window, child);
  }
}

dg::Widget& lazy_widget(WinState& window, dg::NodeId list) {
  return *window.widgets.mutable_widget(list);
}

std::uint8_t row_state_bits(const WinState& window, const NodeRecord& record, const ListState& st,
                            int row) {
  std::uint8_t bits = 0;
  if (row == st.hover_row) bits |= dg::style::kHover;
  if (st.is_selected(row)) bits |= dg::style::kSelected;
  if (row == st.selected && window.focus.current() == record.id) bits |= dg::style::kFocus;
  return bits;
}

void apply_row_state(WinState& window, dg::NodeId root, std::uint8_t bits) {
  for (const std::uint8_t bit : {dg::style::kHover, dg::style::kSelected, dg::style::kFocus}) {
    window.style->set_state_deep(root, bit, (bits & bit) != 0);
  }
}

// Removes pool slot `slot` (a free row root and its subtree).
void drop_slot(WinState& window, const NodeRecord& record, std::size_t slot) {
  ListState& st = std::get<ListState>(const_cast<NodeRecord&>(record).state);
  dg::Widget& widget = lazy_widget(window, record.id);
  const dg::NodeId node = widget.list_pool[slot];
  {
    const auto data = window.self->user_data(node);
    emit(window.app, dg::events::RowReleasedEvent{window.sdl_window, record.id,
                                                  st.bound_row[slot], data ? data.value() : 0});
  }
  widget.list_pool.erase(widget.list_pool.begin() + static_cast<std::ptrdiff_t>(slot));
  widget.list_assigned.erase(widget.list_assigned.begin() + static_cast<std::ptrdiff_t>(slot));
  st.lazy_type.erase(st.lazy_type.begin() + static_cast<std::ptrdiff_t>(slot));
  st.bound_row.erase(st.bound_row.begin() + static_cast<std::ptrdiff_t>(slot));
  window.row_teardown = true;  // the ABI recycles the NodeSlots of these nodes
  if (window.records.contains(node)) {
    (void)window.self->remove(node);
  } else {
    (void)dg::remove_subtree(window.tree, node, components::tables_of(window));
  }
  window.row_teardown = false;
}

}  // namespace

void lazy_apply_states(WinState& window, const NodeRecord& record) {
  const ListState& st = std::get<ListState>(record.state);
  if (!st.lazy || window.style == nullptr || !window.widgets.has(record.id)) {
    return;
  }
  const dg::Widget& widget = window.widgets.at(record.id);
  for (std::size_t i = 0; i < widget.list_pool.size() && i < widget.list_assigned.size(); ++i) {
    const int row = widget.list_assigned[i];
    const std::uint8_t bits = row < 0 ? 0 : row_state_bits(window, record, st, row);
    if (window.style->state_of(widget.list_pool[i]) != bits) {
      apply_row_state(window, widget.list_pool[i], bits);
    }
  }
}

// Materialises the rows of the scroll window (visible + margin) and frees /
// recycles the rest. Idempotent: an unchanged window writes nothing.
// The scroll offset that brings `row` into a viewport of `extent` per `align`
// (0 nearest, 1 start, 2 center, 3 end), clamped to the content.
int lazy_scroll_target(const ListState& st, int row, int align, int extent, int offset) {
  const int top = st.offsets->offset_of(row);
  const int height = st.offsets->height_of(row);
  int target = offset;
  switch (align) {
    case 0:
      if (top < offset) target = top;
      else if (top + height > offset + extent) target = top + height - extent;
      break;
    case 1: target = top; break;
    case 2: target = top + height / 2 - extent / 2; break;
    default: target = top + height - extent; break;
  }
  return std::clamp(target, 0, std::max(0, st.offsets->total() - extent));
}

bool lazy_sync(WinState& window, const NodeRecord& record) {
  ListState& st = std::get<ListState>(const_cast<NodeRecord&>(record).state);
  if (!st.lazy || !st.offsets || !window.widgets.has(record.id)) {
    return false;
  }
  dg::RenderTree& tree = window.tree.render();
  const int count = st.count();
  const int extent = viewport_extent(window, record.id);
  st.offsets->set_count(count);
  if (st.pending_scroll_row >= 0 && extent > 0) {
    if (st.pending_scroll_row < count) {
      dg::PixelPoint at = tree.scroll_offset(record.id);
      at.y = lazy_scroll_target(st, st.pending_scroll_row, st.pending_scroll_align, extent, at.y);
      tree.set_scroll_offset(record.id, at);
    }
    st.pending_scroll_row = -1;
  }
  {
    dg::Widget& widget = lazy_widget(window, record.id);
    widget.list_item_count = count;
    widget.list_content_extent = st.offsets->total();
    widget.list_assigned.resize(widget.list_pool.size(), -1);
    st.lazy_type.resize(widget.list_pool.size(), -1);
    st.bound_row.resize(widget.list_pool.size(), -1);
  }
  dg::PixelPoint offset = tree.scroll_offset(record.id);
  const int clamped = std::clamp(offset.y, 0, std::max(0, st.offsets->total() - extent));
  if (clamped != offset.y) {
    offset.y = clamped;
    tree.set_scroll_offset(record.id, offset);
  }
  int lo = 0;
  int hi = -1;
  if (count > 0 && extent > 0) {
    lo = std::max(0, st.offsets->row_at(clamped) - kLazyMargin);
    hi = std::min(count - 1, st.offsets->row_at(clamped + extent - 1) + kLazyMargin);
  }

  bool changed = false;
  // 1. Free what left the window; keep the others where the model puts them.
  std::vector<char> have(static_cast<std::size_t>(std::max(0, hi - lo + 1)), 0);
  {
    dg::Widget& widget = lazy_widget(window, record.id);
    for (std::size_t i = 0; i < widget.list_pool.size(); ++i) {
      const int row = widget.list_assigned[i];
      if (row < 0) {
        continue;
      }
      if (row < lo || row > hi) {
        widget.list_assigned[i] = -1;
        st.bound_row[i] = -1;
        set_row_visible(window, widget.list_pool[i], false);
        if (window.style != nullptr) apply_row_state(window, widget.list_pool[i], 0);
        changed = true;
      } else {
        have[static_cast<std::size_t>(row - lo)] = 1;
        place_row_root(window, widget.list_pool[i],
                       st.provider ? std::nullopt : std::optional<int>(st.offsets->height_of(row)),
                       st.offsets->offset_of(row));
      }
    }
  }

  // 2. Materialise the missing rows.
  for (int row = lo; row <= hi; ++row) {
    if (have[static_cast<std::size_t>(row - lo)] != 0) {
      continue;
    }
    changed = true;
    int type = 0;
    if (st.provider) {
      ++st.stats.provider_calls;
      type = std::max(0, st.provider(std::nullopt, row, -1));
    }
    std::size_t slot = std::string::npos;
    {
      const dg::Widget& widget = lazy_widget(window, record.id);
      for (std::size_t i = 0; i < widget.list_pool.size(); ++i) {
        if (widget.list_assigned[i] < 0 && st.lazy_type[i] == type) {
          slot = i;
          break;
        }
      }
      if (slot == std::string::npos) {
        for (std::size_t i = 0; i < widget.list_pool.size(); ++i) {
          if (widget.list_assigned[i] < 0 && st.lazy_type[i] < 0) {
            slot = i;  // an empty root takes any type
            break;
          }
        }
      }
    }
    if (slot == std::string::npos) {
      const dg::NodeId root = attach_new(window, NodeKind::kBox, record.id);
      if (st.provider) {  // a kBox defaults to 120 px; provider rows size themselves
        dg::BoxStyle box = window.tree.box(root);
        box.height.reset();
        window.tree.set_box(root, box);
      }
      dg::Widget& widget = lazy_widget(window, record.id);
      widget.list_pool.push_back(root);
      widget.list_assigned.push_back(-1);
      st.lazy_type.push_back(-1);
      st.bound_row.push_back(-1);
      slot = widget.list_pool.size() - 1;
    }
    const dg::NodeId root = lazy_widget(window, record.id).list_pool[slot];
    const std::optional<int> height =
        st.provider ? std::nullopt : std::optional<int>(st.offsets->height_of(row));
    const int top = st.offsets->offset_of(row);
    const int built = st.lazy_type[slot] == type ? type : -1;
    lazy_widget(window, record.id).list_assigned[slot] = row;  // row_context() sees it
    place_row_root(window, root, height, top);
    if (st.provider) {
      ++st.stats.provider_calls;
      (void)st.provider(root, row, built);
      drop_tab_stops(window, root);
      place_row_root(window, root, height, top);
      st.lazy_type[slot] = type;
      st.bound_row[slot] = row;
      if (window.style != nullptr) {  // fresh children carry no state yet
        apply_row_state(window, root, row_state_bits(window, record, st, row));
      }
    } else {
      st.bound_row[slot] = -1;
      ++st.stats.bind_events;
      emit(window.app, dg::events::RowBindEvent{window.sdl_window, record.id, row});
    }
  }

  // The overlay bars stay above (paint + hit) rows materialised after them.
  if (changed) {
    const dg::Widget& bars = lazy_widget(window, record.id);
    for (const dg::NodeId track : {bars.scrollbar_track, bars.scrollbar_track_x}) {
      if (track != dg::RenderTree::root()) {
        (void)tree.move_child(track, record.id, std::nullopt);
      }
    }
  }

  // 3. Trim the free rows (viewport shrank / types churned).
  const auto max_free = static_cast<std::size_t>((hi - lo + 1) / 2 + 4);
  while (true) {
    const dg::Widget& widget = lazy_widget(window, record.id);
    std::size_t free_count = 0;
    std::size_t last_free = 0;
    for (std::size_t i = 0; i < widget.list_pool.size(); ++i) {
      if (widget.list_assigned[i] < 0) {
        ++free_count;
        last_free = i;
      }
    }
    if (free_count <= max_free) {
      break;
    }
    drop_slot(window, record, last_free);
    changed = true;
  }
  if (changed) {
    repaint_list(window, record);
    window.relaid = true;
  }
  return changed;
}

// After layout (provider mode): reads every materialised row's laid-out
// height into the offset model. The first visible row stays where it is on
// screen: scroll moves by whatever the corrections above it added.
bool lazy_measure(WinState& window, const NodeRecord& record) {
  ListState& st = std::get<ListState>(const_cast<NodeRecord&>(record).state);
  if (!st.lazy || !st.provider || !st.offsets || !window.widgets.has(record.id)) {
    return false;
  }
  dg::RenderTree& tree = window.tree.render();
  const dg::Widget& widget = lazy_widget(window, record.id);
  const int scroll = tree.scroll_offset(record.id).y;
  const int anchor = st.offsets->row_at(scroll);
  const int delta = st.offsets->offset_of(anchor) - scroll;
  bool changed = false;
  for (std::size_t i = 0; i < widget.list_pool.size() && i < widget.list_assigned.size(); ++i) {
    const int row = widget.list_assigned[i];
    if (row < 0) {
      continue;
    }
    changed |= st.offsets->set_height(row, tree.local_bounds(widget.list_pool[i]).height);
  }
  if (!changed) {
    return false;
  }
  const int extent = viewport_extent(window, record.id);
  const int wanted =
      std::clamp(st.offsets->offset_of(anchor) - delta, 0, std::max(0, st.offsets->total() - extent));
  if (wanted != scroll) {
    tree.set_scroll_offset(record.id, dg::PixelPoint{tree.scroll_offset(record.id).x, wanted});
  }
  return true;
}

// Measure -> re-place -> provide until the window and the heights agree (a few
// passes at most), so the frame that paints already has corrected positions.
void lazy_resync(WinState& window, const NodeRecord& record) {
  for (int pass = 0; pass < 6; ++pass) {
    window.tree.layout();
    const bool measured = lazy_measure(window, record);
    const bool synced = lazy_sync(window, record);
    if (!measured && !synced) {
      return;
    }
  }
  window.relaid = true;
}

// Un-assigns every materialised row (roots stay, for recycling by type).
void lazy_release_all(WinState& window, const NodeRecord& record) {
  ListState& st = std::get<ListState>(const_cast<NodeRecord&>(record).state);
  dg::Widget& widget = lazy_widget(window, record.id);
  for (std::size_t i = 0; i < widget.list_assigned.size(); ++i) {
    if (widget.list_assigned[i] >= 0) {
      widget.list_assigned[i] = -1;
      if (i < st.bound_row.size()) {
        st.bound_row[i] = -1;
      }
      set_row_visible(window, widget.list_pool[i], false);
    }
  }
}

// Drops every row root of a lazy list (the provider/count/height changed).
void lazy_drop_rows(WinState& window, const NodeRecord& record) {
  while (!lazy_widget(window, record.id).list_pool.empty()) {
    drop_slot(window, record, lazy_widget(window, record.id).list_pool.size() - 1);
  }
}

namespace components {

void list_defaults(const WinState& window, dg::BoxStyle& box, dg::NodeStyle& style) {
  // A clipping viewport whose overlay scrollbar gets a reserved gutter, framed like TreeView /
  // Table: 1px color.border outline over a color.surface fill.
  const ListPalette palette = list_palette_for(window.app);
  box.kind = dg::LayoutKind::kVirtual;
  box.width = kListWidth;
  box.height = kListHeight;
  box.scroll_axis = dg::ScrollAxis::kNone;
  box.border = dg::EdgeInsets::all(kListFrame);
  style.overflow = dg::Overflow::kClip;
  box.scrollbar_gutter = true;  // ABI 0.43: rows stop short of the bar's strip
  style.scrollbar_gutter = true;
  style.fill = palette.fill;
  style.border_color = palette.border;
  style.border_width = dg::BorderWidths::all(static_cast<float>(kListFrame));
}

void compose_list(WinState& window, NodeRecord& record) {
  ListState& state = record.state.emplace<ListState>();
  {
    const dg::NodeStyle& own = window.tree.render().style(record.id);
    state.frame_fill = own.fill;
    state.frame_border = own.border_color;
  }
  const dg::NodeId new_id = record.id;
  // A fixed pool of rows, each 100% of the content width (the gutter is
  // padding), recycled by list_sync()/list_scroll_by().
  dg::Widget widget;
  widget.kind = dg::WidgetKind::kList;
  // A tab stop like TreeView / Table's frame: control_key() below moves the
  // selection.
  widget.focusable = true;
  widget.list_axis = dg::ScrollAxis::kVertical;
  widget.list_item_count = 0;  // list_set_items() fills it
  const dg::ControlStyle look = components::control_style(window.app);
  widget.list_item_extent = look.row_height;
  dg::BoxStyle row_box;
  row_box.height = look.row_height;
  row_box.percent.width = 100.0F;
  dg::NodeStyle row_style;
  row_style.text.font = window.app.default_font;
  row_style.text.size = look.font_size;
  row_style.text.align = dg::TextAlign::kLeft;
  row_style.text.inset = look.padding;
  row_style.radii = dg::Radii::all(static_cast<float>(look.radius));
  for (int i = 0; i < kListPool; ++i) {
    widget.list_pool.push_back(window.tree.add_child(new_id, row_box, row_style));
  }
  window.widgets.attach(new_id, widget);
  compose_overlay_scrollbars(window, new_id, /*both=*/false);
  window.relaid = true;
}

namespace {

// Scrolls the minimum needed so `row` is fully visible (row_list::reveal()'s
// rule, with this list's own item extent and content viewport).
void reveal_list_row(WinState& window, const NodeRecord& record, int row) {
  dg::RenderTree& tree = window.tree.render();
  const ListState& st = std::get<ListState>(record.state);
  const int height = viewport_extent(window, record.id);
  const int offset = tree.scroll_offset(record.id).y;
  const int extent = st.lazy && st.offsets ? st.offsets->height_of(row)
                                           : std::max(1, window.widgets.at(record.id).list_item_extent);
  const int top = st.lazy && st.offsets ? st.offsets->offset_of(row) : row * extent;
  int target = offset;
  if (top < offset) {
    target = top;
  } else if (top + extent > offset + height) {
    target = top + extent - height;
  }
  if (target != offset) {
    const std::vector<dg::ListSlot> rows =
        window.widgets.list_scroll_by(tree, record.id, height, 0, target - offset);
    apply_scroll_result(window, record.id, dg::ScrollResult{true, rows});
  }
}

// Up/Down/Home/End/PageUp/PageDown from `current` over `count` rows; no
// selection yet: Down/Home/PageDown start at 0, Up/End at the end.
std::optional<int> list_nav_target(const WinState& window, const NodeRecord& record,
                                   dg::Key key, int current, int count) {
  if (count <= 0) {
    return std::nullopt;
  }
  const int extent = std::max(1, window.widgets.at(record.id).list_item_extent);
  const int page = std::max(1, viewport_extent(window, record.id) / extent);
  const int last = count - 1;
  const bool none = current < 0;
  switch (key) {
    case dg::Key::kUp:
      return none ? last : std::max(0, current - 1);
    case dg::Key::kDown:
      return none ? 0 : std::min(last, current + 1);
    case dg::Key::kHome:
      return 0;
    case dg::Key::kEnd:
      return last;
    case dg::Key::kPageUp:
      return none ? 0 : std::max(0, current - page);
    case dg::Key::kPageDown:
      return none ? 0 : std::min(last, current + page);
    default:
      return std::nullopt;
  }
}

// Space on a focused list: the selected row's check box, as a press on it.
bool toggle_list_selected(WinState& window, NodeRecord& record, ListState& state) {
  if (state.selected < 0) {
    return false;
  }
  const auto index = static_cast<std::size_t>(state.selected);
  if (index >= state.rows.size()) {
    return false;
  }
  std::optional<bool>& check = state.rows[index].check;
  if (!check.has_value()) {
    return false;
  }
  check = !*check;
  repaint_list(window, record);
  emit(window.app,
       dg::events::RowPartEvent{window.sdl_window, record.id, state.selected, -1,
                                dg::events::RowPartEvent::Part::kCheck, -1,
                                state.rows[index].key});
  return true;
}

}  // namespace

bool control_key(WinState& window, NodeRecord& record, ListState& state,
                 const dg::KeyEvent& event) {
  if (event.action != dg::KeyAction::kDown || window.focus.current() != record.id ||
      dg::is_disabled(window.tree.render(), record.id)) {
    return false;
  }
  if (state.multi && event.mods == dg::Modifier::kMod && event.logical_key == dg::LogicalKey::kA) {
    state.multi_sel.clear();
    for (int i = 0; i < state.count(); ++i) state.multi_sel.insert(i);
    if (state.selected < 0 && state.count() > 0) state.selected = 0;
    repaint_list(window, record);
    emit(window.app, dg::events::ListSelectEvent{window.sdl_window, record.id, state.selected, 0});
    return true;
  }
  if (event.mods != dg::Modifier::kNone) {
    return false;
  }
  if (event.logical_key == dg::LogicalKey::kSpace) {
    return toggle_list_selected(window, record, state);
  }
  if (state.lazy && event.logical_key == dg::LogicalKey::kEnter) {
    if (state.selected < 0) {
      return false;
    }
    // Enter activates the selected row: a double-click's LIST_SELECT.
    emit(window.app,
         dg::events::ListSelectEvent{window.sdl_window, record.id, state.selected, 2});
    return true;
  }
  const std::optional<int> target = list_nav_target(
      window, record, event.key, state.selected, static_cast<int>(state.count()));
  if (!target.has_value()) {
    return false;
  }
  if (*target != state.selected) {
    state.selected = *target;
    if (state.multi) {
      state.multi_sel = {*target};
      state.anchor = *target;
    }
    repaint_list(window, record);
    emit(window.app,
         dg::events::ListSelectEvent{window.sdl_window, record.id, *target, 0});
  }
  reveal_list_row(window, record, *target);
  return true;
}

}  // namespace components
}  // namespace dg::app_detail

namespace dg {

using app_detail::ListState;
using app_detail::components::component_of;

Status ListRef::set_items(std::vector<std::string> items, int item_height) {
  app_detail::WinState& win = window();
  const auto found = component_of<ListState>(win, node());
  if (found.status != Status::kOk) {
    return found.status;
  }
  if (found.state->lazy) {
    return Status::kUnsupported;  // a lazy container is fed by its provider
  }
  if (item_height < 0 || items.size() > limits::kListMaxItems) {
    return Status::kInvalidArgument;
  }
  ListState& state = *found.state;
  const app_detail::NodeRecord& record = *found.record;
  state.items = std::move(items);
  state.rows.clear();
  state.selected = -1;
  state.multi_sel.clear();
  state.anchor = -1;
  dg::RenderTree& tree = win.tree.render();
  dg::Widget updated = win.widgets.at(record.id);
  if (item_height > 0 && item_height != updated.list_item_extent) {
    updated.list_item_extent = item_height;
    for (const dg::NodeId row : updated.list_pool) {
      dg::BoxStyle box = win.tree.box(row);
      box.height = item_height;
      win.tree.set_box(row, box);
    }
  }
  updated.list_item_count = static_cast<int>(state.count());
  win.widgets.attach(record.id, updated);
  const int extent = app_detail::viewport_extent(win, record.id);
  app_detail::ensure_list_pool(win, record, extent);
  app_detail::paint_list_rows(
      win, record,
      win.widgets.list_reset(tree, record.id, static_cast<int>(state.count()), extent));
  win.widgets.sync_scrollbar(tree, record.id, extent);
  win.relaid = true;
  return Status::kOk;
}

Status ListRef::update_items(int first, std::vector<std::string> items, int total) {
  app_detail::WinState& win = window();
  const auto found = component_of<ListState>(win, node());
  if (found.status != Status::kOk) {
    return found.status;
  }
  if (found.state->lazy) {
    return Status::kUnsupported;  // a lazy container is fed by its provider
  }
  ListState& state = *found.state;
  const app_detail::NodeRecord& record = *found.record;
  if (total < 0) {
    total = static_cast<int>(state.count());
  }
  if (first < 0 || static_cast<std::size_t>(total) > limits::kListMaxItems ||
      static_cast<std::size_t>(first) + items.size() > static_cast<std::size_t>(total)) {
    return Status::kInvalidArgument;
  }
  const bool resized = static_cast<std::size_t>(total) != state.rows_size();
  state.items.resize(static_cast<std::size_t>(total));
  if (!state.rows.empty()) {
    state.rows.resize(static_cast<std::size_t>(total));
  }
  for (std::size_t i = 0; i < items.size(); ++i) {
    const std::size_t at = static_cast<std::size_t>(first) + i;
    if (!state.rows.empty()) {
      state.rows[at].text = items[i];
    }
    state.items[at] = std::move(items[i]);
  }
  if (state.selected >= total) {
    state.selected = -1;
  state.multi_sel.clear();
  state.anchor = -1;
  }
  if (resized) {
    dg::RenderTree& tree = win.tree.render();
    const int extent = app_detail::viewport_extent(win, record.id);
    app_detail::ensure_list_pool(win, record, extent);
    app_detail::paint_list_rows(
        win, record, win.widgets.list_reset(tree, record.id, total, extent));
    win.widgets.sync_scrollbar(tree, record.id, extent);
    win.relaid = true;
  } else {
    app_detail::repaint_list(win, record);
  }
  return Status::kOk;
}

Expected<int, Status> ListRef::selected() const {
  const auto found = component_of<ListState>(std::as_const(window()), node());
  if (found.status != Status::kOk) {
    return Unexpected(found.status);
  }
  return found.state->selected;
}

Status ListRef::select(int index) {
  app_detail::WinState& win = window();
  const auto found = component_of<ListState>(win, node());
  if (found.status != Status::kOk) {
    return found.status;
  }
  if (index < -1 || index >= static_cast<int>(found.state->count())) {
    return Status::kValueOutOfRange;
  }
  found.state->selected = index;
  app_detail::repaint_list(win, *found.record);
  return Status::kOk;
}

Status ListRef::set_multi(bool multi) {
  app_detail::WinState& win = window();
  const auto found = component_of<ListState>(win, node());
  if (found.status != Status::kOk) {
    return found.status;
  }
  ListState& st = *found.state;
  if (st.multi != multi) {
    st.multi = multi;
    st.multi_sel.clear();
    st.anchor = st.selected;
    if (multi && st.selected >= 0) st.multi_sel.insert(st.selected);
    app_detail::repaint_list(win, *found.record);
  }
  return Status::kOk;
}

Expected<bool, Status> ListRef::multi() const {
  const auto found = component_of<ListState>(std::as_const(window()), node());
  if (found.status != Status::kOk) {
    return Unexpected(found.status);
  }
  return found.state->multi;
}

Expected<std::vector<int>, Status> ListRef::selected_rows() const {
  const auto found = component_of<ListState>(std::as_const(window()), node());
  if (found.status != Status::kOk) {
    return Unexpected(found.status);
  }
  if (!found.state->multi) {
    return found.state->selected >= 0 ? std::vector<int>{found.state->selected} : std::vector<int>{};
  }
  return std::vector<int>(found.state->multi_sel.begin(), found.state->multi_sel.end());
}

Status ListRef::select_rows(const std::vector<int>& rows) {
  app_detail::WinState& win = window();
  const auto found = component_of<ListState>(win, node());
  if (found.status != Status::kOk) {
    return found.status;
  }
  ListState& st = *found.state;
  for (const int r : rows) {
    if (r < 0 || r >= st.count()) return Status::kValueOutOfRange;
  }
  if (!st.multi) {
    st.selected = rows.empty() ? -1 : rows.back();
  } else {
    st.multi_sel = std::set<int>(rows.begin(), rows.end());
    st.selected = rows.empty() ? -1 : rows.back();
    st.anchor = st.selected;
  }
  app_detail::repaint_list(win, *found.record);
  return Status::kOk;
}

}  // namespace dg

namespace dg {

Status ListRef::set_rows(std::vector<RowItem> rows, int item_height) {
  app_detail::WinState& win = window();
  const auto found = component_of<ListState>(win, node());
  if (found.status != Status::kOk) {
    return found.status;
  }
  if (found.state->lazy) {
    return Status::kUnsupported;  // a lazy container is fed by its provider
  }
  for (const RowItem& row : rows) {
    if (row.trailing_actions > app_detail::kMaxRowActions) {
      return Status::kValueOutOfRange;
    }
  }
  std::vector<std::string> texts;
  texts.reserve(rows.size());
  for (const RowItem& row : rows) {
    texts.push_back(row.text);
  }
  const Status status = set_items(std::move(texts), item_height);
  if (status != Status::kOk) {
    return status;
  }
  ListState& state = *found.state;
  const bool parts = std::any_of(rows.begin(), rows.end(), [](const RowItem& row) {
    return row.icon.is_valid() || row.check.has_value() || !row.secondary.empty() ||
           row.trailing_actions > 0;
  });
  state.rows = std::move(rows);
  if (parts) {
    app_detail::make_list_rich(win, *found.record);
  }
  app_detail::repaint_list(win, *found.record);
  return Status::kOk;
}

Status ListRef::set_row_actions(std::vector<RowAction> actions) {
  app_detail::WinState& win = window();
  const auto found = component_of<ListState>(win, node());
  if (found.status != Status::kOk) {
    return found.status;
  }
  if (actions.size() > app_detail::kMaxRowActions) {
    return Status::kValueOutOfRange;
  }
  found.state->actions = std::move(actions);
  if (!found.state->actions.empty()) {
    app_detail::make_list_rich(win, *found.record);
  }
  app_detail::repaint_list(win, *found.record);
  return Status::kOk;
}

Expected<bool, Status> ListRef::row_checked(int row) const {
  const auto found = component_of<ListState>(std::as_const(window()), node());
  if (found.status != Status::kOk) {
    return Unexpected(found.status);
  }
  const ListState& state = *found.state;
  if (row < 0 || static_cast<std::size_t>(row) >= state.rows_size()) {
    return Unexpected(Status::kValueOutOfRange);
  }
  const std::optional<bool> check = static_cast<std::size_t>(row) < state.rows.size()
                                        ? state.rows[static_cast<std::size_t>(row)].check
                                        : std::nullopt;
  if (!check.has_value()) {
    return Unexpected(Status::kNotApplicable);
  }
  return *check;
}

}  // namespace dg

namespace dg {

Expected<std::uint64_t, Status> ListRef::key_of(int index) const {
  const auto found = component_of<ListState>(std::as_const(window()), node());
  if (found.status != Status::kOk) {
    return Unexpected(found.status);
  }
  const ListState& state = *found.state;
  if (index < 0 || static_cast<std::size_t>(index) >= state.rows_size()) {
    return Unexpected(Status::kValueOutOfRange);
  }
  return static_cast<std::size_t>(index) < state.rows.size()
             ? state.rows[static_cast<std::size_t>(index)].key
             : std::uint64_t{0};
}

Expected<int, Status> ListRef::index_of(std::uint64_t key) const {
  const auto found = component_of<ListState>(std::as_const(window()), node());
  if (found.status != Status::kOk) {
    return Unexpected(found.status);
  }
  if (key == 0) {
    return Unexpected(Status::kInvalidArgument);
  }
  const std::vector<RowItem>& rows = found.state->rows;
  for (std::size_t i = 0; i < rows.size(); ++i) {
    if (rows[i].key == key) {
      return static_cast<int>(i);
    }
  }
  return Unexpected(Status::kUnknownId);
}

Status ListRef::set_row_keys(std::vector<std::uint64_t> keys) {
  const auto found = component_of<ListState>(window(), node());
  if (found.status != Status::kOk) {
    return found.status;
  }
  ListState& state = *found.state;
  if (keys.size() != state.rows_size()) {
    return Status::kInvalidArgument;
  }
  if (state.rows.size() != state.rows_size()) {
    state.rows.clear();
    for (const std::string& text : state.items) {
      RowItem row;
      row.text = text;
      state.rows.push_back(std::move(row));
    }
  }
  for (std::size_t i = 0; i < keys.size(); ++i) {
    state.rows[i].key = keys[i];
  }
  return Status::kOk;
}

Status ListRef::select_key(std::uint64_t key) {
  const Expected<int, Status> index = index_of(key);
  return index ? select(index.value()) : index.error();
}

}  // namespace dg

// -- lazy container: row lookup + ListRef API ------------------------------------

namespace dg::app_detail {

std::optional<std::pair<dg::NodeId, int>> template_row_of(const WinState& window,
                                                           dg::NodeId node) {
  const dg::RenderTree& tree = window.tree.render();
  dg::NodeId child = node;
  while (true) {
    const dg::NodeId parent = tree.parent(child);
    if (parent == child) {
      return std::nullopt;
    }
    const NodeRecord* record = record_of(window, parent);
    const ListState* list = record != nullptr ? std::get_if<ListState>(&record->state) : nullptr;
    if (list != nullptr && list->lazy) {
      const dg::Widget& widget = window.widgets.at(parent);
      const auto slot = std::find(widget.list_pool.begin(), widget.list_pool.end(), child);
      if (slot == widget.list_pool.end()) {
        return std::nullopt;  // the scrollbar track, not a row
      }
      const auto i = static_cast<std::size_t>(slot - widget.list_pool.begin());
      const int row = i < widget.list_assigned.size() ? widget.list_assigned[i] : -1;
      if (row < 0) {
        return std::nullopt;
      }
      return std::make_pair(parent, row);
    }
    child = parent;
  }
}

}  // namespace dg::app_detail

namespace dg {

using app_detail::ListState;
using app_detail::components::component_of;

Status ListRef::set_lazy(int row_height, int count, RowProvider provider) {
  app_detail::WinState& win = window();
  const auto found = component_of<ListState>(win, node());
  if (found.status != Status::kOk) {
    return found.status;
  }
  if (row_height <= 0 || count < 0 || static_cast<std::size_t>(count) > limits::kListMaxItems) {
    return Status::kInvalidArgument;
  }
  ListState& state = *found.state;
  if (state.rich) {
    return Status::kAlreadyAttached;
  }
  const app_detail::NodeRecord& record = *found.record;
  // The permanent plain pool rows of a text list are not used by a lazy one.
  if (!state.lazy) {
    dg::Widget& widget = *win.widgets.mutable_widget(record.id);
    for (const dg::NodeId row : widget.list_pool) {
      (void)dg::remove_subtree(win.tree, row, app_detail::components::tables_of(win));
    }
    widget.list_pool.clear();
    widget.list_assigned.clear();
    state.lazy_type.clear();
    state.bound_row.clear();
  } else {
    app_detail::lazy_drop_rows(win, record);
  }
  state.items.clear();
  state.items.shrink_to_fit();
  state.lazy = true;
  state.provider = std::move(provider);
  state.stats = {};
  state.offsets = std::make_shared<app_detail::FenwickRowOffsets>(row_height);
  state.offsets->set_count(count);
  state.lazy_count = count;
  state.keys.clear();
  state.selected = -1;
  state.multi_sel.clear();
  state.anchor = -1;
  dg::Widget& widget = *win.widgets.mutable_widget(record.id);
  widget.list_lazy = true;
  widget.list_item_extent = row_height;
  widget.list_item_count = count;
  win.tree.render().set_scroll_offset(record.id, dg::PixelPoint{});
  app_detail::lazy_sync(win, record);
  win.widgets.sync_scrollbar(win.tree.render(), record.id,
                             app_detail::viewport_extent(win, record.id));
  win.relaid = true;
  return Status::kOk;
}

Status ListRef::set_row_count(int count) {
  app_detail::WinState& win = window();
  const auto found = component_of<ListState>(win, node());
  if (found.status != Status::kOk) {
    return found.status;
  }
  if (!found.state->lazy) {
    return Status::kNotApplicable;
  }
  if (count < 0 || static_cast<std::size_t>(count) > limits::kListMaxItems) {
    return Status::kInvalidArgument;
  }
  ListState& state = *found.state;
  state.lazy_count = count;
  state.offsets->set_count(count);
  if (!state.keys.empty()) {
    state.keys.resize(static_cast<std::size_t>(count), 0);
  }
  if (state.selected >= count) {
    state.selected = -1;
  state.multi_sel.clear();
  state.anchor = -1;
  }
  return rebind_rows();
}

namespace app_detail {
namespace {

// Applies a data change to a lazy list and keeps the world stable: `op`
// mutates the model (offsets/keys/count), `map(old_row)` gives the row's new
// index (-1 = gone). Selection follows; materialised rows keep their binding
// under the new index (only rows that appear are provided); the first visible
// row keeps its screen position.
void lazy_apply(WinState& win, const NodeRecord& record, int fallback_anchor,
                const std::function<void()>& op, const std::function<int(int)>& map) {
  ListState& st = std::get<ListState>(const_cast<NodeRecord&>(record).state);
  dg::RenderTree& tree = win.tree.render();
  const int scroll = tree.scroll_offset(record.id).y;
  const int old_count = st.count();
  const int anchor = old_count > 0 ? st.offsets->row_at(scroll) : 0;
  const int delta = old_count > 0 ? st.offsets->offset_of(anchor) - scroll : 0;
  op();
  st.lazy_count = st.offsets->count();
  if (st.selected >= 0) {
    st.selected = map(st.selected);
  }
  if (!st.multi_sel.empty()) {
    std::set<int> moved;
    for (const int r : st.multi_sel) {
      const int m = map(r);
      if (m >= 0) moved.insert(m);
    }
    st.multi_sel = std::move(moved);
  }
  dg::Widget& widget = *win.widgets.mutable_widget(record.id);
  widget.list_assigned.resize(widget.list_pool.size(), -1);
  for (std::size_t i = 0; i < widget.list_pool.size(); ++i) {
    const int row = widget.list_assigned[i];
    if (row < 0) {
      continue;
    }
    const int moved = map(row);
    widget.list_assigned[i] = moved;
    if (i < st.bound_row.size()) {
      st.bound_row[i] = moved;
    }
    if (moved < 0) {
      set_row_visible(win, widget.list_pool[i], false);
    }
  }
  int new_anchor = old_count > 0 ? map(anchor) : 0;
  int new_delta = delta;
  if (new_anchor < 0) {
    new_anchor = std::clamp(fallback_anchor, 0, std::max(0, st.count() - 1));
    new_delta = 0;
  }
  const int extent = viewport_extent(win, record.id);
  const int wanted = std::clamp(st.offsets->offset_of(new_anchor) - new_delta, 0,
                                std::max(0, st.offsets->total() - extent));
  tree.set_scroll_offset(record.id, dg::PixelPoint{tree.scroll_offset(record.id).x, wanted});
  lazy_resync(win, record);
  win.widgets.sync_scrollbar(tree, record.id, viewport_extent(win, record.id));
  win.relaid = true;
}

}  // namespace
}  // namespace app_detail

Status ListRef::insert_rows(int at, int n) {
  app_detail::WinState& win = window();
  const auto found = component_of<ListState>(win, node());
  if (found.status != Status::kOk) {
    return found.status;
  }
  ListState& st = *found.state;
  if (!st.lazy) {
    return Status::kNotApplicable;
  }
  if (at < 0 || at > st.count() || n <= 0 ||
      static_cast<std::size_t>(st.count()) + static_cast<std::size_t>(n) > limits::kListMaxItems) {
    return Status::kInvalidArgument;
  }
  app_detail::lazy_apply(
      win, *found.record, at,
      [&] {
        st.offsets->insert(at, n);
        if (!st.keys.empty()) {
          st.keys.insert(st.keys.begin() + at, static_cast<std::size_t>(n), 0);
        }
      },
      [at, n](int r) { return r >= at ? r + n : r; });
  return Status::kOk;
}

Status ListRef::remove_rows(int at, int n) {
  app_detail::WinState& win = window();
  const auto found = component_of<ListState>(win, node());
  if (found.status != Status::kOk) {
    return found.status;
  }
  ListState& st = *found.state;
  if (!st.lazy) {
    return Status::kNotApplicable;
  }
  if (at < 0 || n <= 0 || static_cast<long long>(at) + n > st.count()) {
    return Status::kInvalidArgument;
  }
  app_detail::lazy_apply(
      win, *found.record, at,
      [&] {
        st.offsets->erase(at, n);
        if (!st.keys.empty()) {
          st.keys.erase(st.keys.begin() + at, st.keys.begin() + at + n);
        }
      },
      [at, n](int r) { return r < at ? r : (r < at + n ? -1 : r - n); });
  return Status::kOk;
}

Status ListRef::move_rows(int from, int n, int to) {
  app_detail::WinState& win = window();
  const auto found = component_of<ListState>(win, node());
  if (found.status != Status::kOk) {
    return found.status;
  }
  ListState& st = *found.state;
  if (!st.lazy) {
    return Status::kNotApplicable;
  }
  const int count = st.count();
  if (from < 0 || n <= 0 || static_cast<long long>(from) + n > count || to < 0 ||
      static_cast<long long>(to) + n > count) {
    return Status::kInvalidArgument;
  }
  if (from == to) {
    return Status::kOk;
  }
  app_detail::lazy_apply(
      win, *found.record, from,
      [&] {
        st.offsets->move(from, n, to);
        if (!st.keys.empty()) {
          if (to > from) {
            std::rotate(st.keys.begin() + from, st.keys.begin() + from + n,
                        st.keys.begin() + to + n);
          } else {
            std::rotate(st.keys.begin() + to, st.keys.begin() + from, st.keys.begin() + from + n);
          }
        }
      },
      [from, n, to](int r) {
        if (r >= from && r < from + n) {
          return to + (r - from);
        }
        if (to > from) {
          return (r >= from + n && r < to + n) ? r - n : r;
        }
        return (r >= to && r < from) ? r + n : r;
      });
  return Status::kOk;
}

Status ListRef::set_lazy_keys(std::vector<std::uint64_t> keys) {
  app_detail::WinState& win = window();
  const auto found = component_of<ListState>(win, node());
  if (found.status != Status::kOk) {
    return found.status;
  }
  ListState& st = *found.state;
  if (!st.lazy) {
    return Status::kNotApplicable;
  }
  if (!keys.empty() && static_cast<int>(keys.size()) != st.count()) {
    return Status::kInvalidArgument;
  }
  std::unordered_map<std::uint64_t, int> now;  // new key -> new row
  now.reserve(keys.size());
  for (std::size_t i = 0; i < keys.size(); ++i) {
    if (keys[i] != 0 && !now.emplace(keys[i], static_cast<int>(i)).second) {
      return Status::kInvalidArgument;  // duplicate key
    }
  }
  const std::vector<std::uint64_t> old = st.keys;
  const bool had_keys = !old.empty();
  std::vector<int> new_of;  // old row -> new row (-1 gone)
  if (had_keys) {
    new_of.assign(old.size(), -1);
    for (std::size_t i = 0; i < old.size(); ++i) {
      const auto it = old[i] != 0 ? now.find(old[i]) : now.end();
      if (it != now.end()) {
        new_of[i] = it->second;
      }
    }
  }
  app_detail::lazy_apply(
      win, *found.record, 0,
      [&] {
        if (had_keys) {
          const std::vector<int> h = st.offsets->heights();
          const std::vector<char> m = st.offsets->measured_flags();
          std::vector<int> nh(h.size(), st.offsets->estimate());
          std::vector<char> nm(h.size(), 0);
          for (std::size_t i = 0; i < new_of.size(); ++i) {
            if (new_of[i] >= 0) {
              nh[static_cast<std::size_t>(new_of[i])] = h[i];
              nm[static_cast<std::size_t>(new_of[i])] = m[i];
            }
          }
          st.offsets->assign(std::move(nh), std::move(nm));
        }
        st.keys = std::move(keys);
      },
      [&](int r) {
        if (!had_keys) {
          return r;
        }
        return r < static_cast<int>(new_of.size()) ? new_of[static_cast<std::size_t>(r)] : -1;
      });
  return Status::kOk;
}

Status ListRef::rebind_rows() {
  app_detail::WinState& win = window();
  const auto found = component_of<ListState>(win, node());
  if (found.status != Status::kOk) {
    return found.status;
  }
  if (!found.state->lazy) {
    return Status::kNotApplicable;
  }
  // Drop every materialised row's assignment (the roots stay for recycling by
  // type) so lazy_sync() provides the whole window again.
  app_detail::lazy_release_all(win, *found.record);
  app_detail::lazy_resync(win, *found.record);
  win.widgets.sync_scrollbar(win.tree.render(), found.record->id,
                             app_detail::viewport_extent(win, found.record->id));
  return Status::kOk;
}

Status ListRef::visible_range(int* first, int* last) const {
  const app_detail::WinState& win = window();
  const auto found = component_of<ListState>(win, node());
  if (found.status != Status::kOk) {
    return found.status;
  }
  const ListState& st = *found.state;
  if (!st.lazy || !st.offsets) {
    return Status::kNotApplicable;
  }
  int lo = -1;
  int hi = -1;
  const int count = st.count();
  const int extent = win.widgets.has(found.record->id)
                         ? app_detail::viewport_extent(const_cast<app_detail::WinState&>(win),
                                                       found.record->id)
                         : 0;
  if (count > 0 && extent > 0) {
    const int scroll = win.tree.render().scroll_offset(found.record->id).y;
    lo = st.offsets->row_at(scroll);
    hi = std::min(count - 1, st.offsets->row_at(scroll + extent - 1));
  }
  if (first != nullptr) *first = lo;
  if (last != nullptr) *last = hi;
  return Status::kOk;
}

Expected<int, Status> ListRef::row_count() const {
  const app_detail::WinState& win = window();
  const auto found = component_of<ListState>(win, node());
  if (found.status != Status::kOk) {
    return Unexpected(found.status);
  }
  return found.state->count();
}

Status ListRef::scroll_to_row(int row, int align) {
  app_detail::WinState& win = window();
  const auto found = component_of<ListState>(win, node());
  if (found.status != Status::kOk) {
    return found.status;
  }
  ListState& st = *found.state;
  if (!st.lazy && row >= 0 && row < st.count() && align >= 0 && align <= 3) {
    if (win.widgets.has(found.record->id)) {
      app_detail::components::reveal_list_row(win, *found.record, row);
    }
    return Status::kOk;
  }
  if (!st.lazy || !st.offsets) {
    return Status::kNotApplicable;
  }
  if (row < 0 || row >= st.count() || align < 0 || align > 3) {
    return Status::kValueOutOfRange;
  }
  st.offsets->set_count(st.count());
  const int extent =
      win.widgets.has(found.record->id) ? app_detail::viewport_extent(win, found.record->id) : 0;
  if (extent <= 0) {
    // Not laid out (or collapsed): remember the target, apply at the first layout with a viewport.
    st.pending_scroll_row = row;
    st.pending_scroll_align = align;
    return Status::kOk;
  }
  st.pending_scroll_row = -1;
  const int offset = win.tree.render().scroll_offset(found.record->id).y;
  const int target = lazy_scroll_target(st, row, align, extent, offset);
  if (target != offset) {
    const std::vector<dg::ListSlot> rows = win.widgets.list_scroll_by(
        win.tree.render(), found.record->id, extent, 0, target - offset);
    app_detail::apply_scroll_result(win, found.record->id, dg::ScrollResult{true, rows});
  }
  return Status::kOk;
}

Expected<NodeId, Status> ListRef::row_root(int row, bool* built) {
  app_detail::WinState& win = window();
  const auto found = component_of<ListState>(win, node());
  if (found.status != Status::kOk) {
    return Unexpected(found.status);
  }
  ListState& state = *found.state;
  if (!state.lazy) {
    return Unexpected(Status::kNotApplicable);
  }
  const dg::Widget& widget = win.widgets.at(found.record->id);
  for (std::size_t i = 0; i < widget.list_assigned.size() && i < state.lazy_type.size(); ++i) {
    if (widget.list_assigned[i] == row) {
      if (built != nullptr) {
        *built = state.lazy_type[i] >= 0;
      }
      if (!state.provider) {
        state.lazy_type[i] = 0;  // poll mode: the app fills the row now (one shape, type 0)
        state.bound_row[i] = row;
      }
      return widget.list_pool[i];
    }
  }
  return Unexpected(Status::kNotApplicable);
}

Expected<ListTemplateStats, Status> ListRef::template_stats() const {
  const auto found = component_of<ListState>(std::as_const(window()), node());
  if (found.status != Status::kOk) {
    return Unexpected(found.status);
  }
  const auto& st = found.state->stats;
  const dg::Widget& widget = window().widgets.at(found.record->id);
  return ListTemplateStats{st.frames, st.stale_frames, st.provider_calls, st.bind_events,
                           widget.list_pool.size()};
}

bool Window::in_row_teardown() const { return state_->row_teardown; }

std::optional<std::pair<NodeId, int>> Window::row_context(NodeId node) const {
  return app_detail::template_row_of(*state_, node);
}

}  // namespace dg
