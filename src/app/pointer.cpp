// Pointer events: press/hover/click through dg::Interaction, focus on press,
// scrollbars, wheel scrolling, list rows, editors' carets and context
// clicks. Components and popups see every event first (route_pointer()).

#include <algorithm>
#include <optional>
#include <vector>

#include "app/components/components.h"
#include "app/internal.h"
#include "app/style_layer.h"
#include "drawgui/widget/cursor.h"

namespace dg::app_detail {
namespace {

// One wheel notch, in device pixels, for every wheel-scrolled node type.
constexpr float kWheelStepPx = 40.0F;

// Every transition dg::Interaction reports, refreshed the same way every
// prior C++ example's own dispatch()/react() pair already does (examples/
// 05_widgets/widget_scene.cpp) - asking dg::Interaction::state_of() for each
// touched widget rather than deriving an appearance from the event kind.
void refresh_touched(WinState& window, const dg::InteractionChange& change) {
  style_pointer_change(window, change);
  const std::optional<dg::NodeId> touched[] = {change.left, change.entered, change.pressed,
                                               change.released, change.clicked};
  for (const std::optional<dg::NodeId>& id : touched) {
    if (id.has_value()) {
      window.widgets.refresh(window.tree.render(), *id, window.interaction.state_of(*id));
    }
  }
}

// A drag that started on a focused text editor extends its selection; one that
// started on a scrollbar thumb scrolls its owner.
void drag_held(WinState& window, dg::PixelPoint at) {
  AppState& app = window.app;
  const std::optional<dg::NodeId> held = window.interaction.holding();
  if (!held.has_value()) {
    return;
  }
  const std::optional<dg::NodeId> bar_owner = window.widgets.scrollbar_owner_of(*held);
  if (bar_owner.has_value() && is_scroller(window, *bar_owner)) {
    apply_scroll_result(window, *bar_owner,
                        window.widgets.scrollbar_drag(window.tree.render(), *held,
                                                      viewport_extent(window, *bar_owner), at));
  } else if (app.fonts.has_value() && is_text_area(window, *held) &&
             window.focus.current() == held) {
    window.widgets.text_area_click(window.tree.render(), *app.fonts, *held, at,
                                   /*extend_selection=*/true);
    follow_caret(window, *held);
  } else if (app.fonts.has_value() && is_text_editor(window, *held) &&
             window.focus.current() == held) {
    window.widgets.text_field_click(window.tree.render(), *app.fonts, *held, at.x,
                                    /*extend_selection=*/true);
    follow_caret(window, *held);
  }
}

// A press on a scroll view's, list's or text area's own scrollbar scrolls
// it without moving focus or the caret. True when `hit` was such a part.
bool press_scrollbar(WinState& window, std::optional<dg::NodeId> hit, dg::PixelPoint at) {
  const std::optional<dg::NodeId> bar_owner =
      hit.has_value() ? window.widgets.scrollbar_owner_of(*hit) : std::nullopt;
  if (!bar_owner.has_value() || !is_scroller(window, *bar_owner)) {
    return false;
  }
  apply_scroll_result(window, *bar_owner,
                      window.widgets.scrollbar_press(window.tree.render(), *hit,
                                                     viewport_extent(window, *bar_owner), at));
  return true;
}

// Every press on a focused editor places its caret, not only the press that
// focused it. `clicks` is the press's PointerEvent::clicks.
void place_editor_caret(WinState& window, std::optional<dg::NodeId> hit, dg::PixelPoint at,
                        int clicks) {
  AppState& app = window.app;
  if (!app.fonts.has_value() || !hit.has_value() || !is_text_editor(window, *hit) ||
      window.focus.current() != hit) {
    return;
  }
  clicks = std::max(clicks, 1);
  if (is_text_area(window, *hit)) {
    window.widgets.text_area_click(window.tree.render(), *app.fonts, *hit, at,
                                   /*extend_selection=*/false, clicks);
    follow_caret(window, *hit);
  } else {
    window.widgets.text_field_click(window.tree.render(), *app.fonts, *hit, at.x,
                                    /*extend_selection=*/false, clicks);
    follow_caret(window, *hit);
  }
}

bool is_ancestor_or_self(const dg::RenderTree& tree, dg::NodeId ancestor, dg::NodeId id) {
  dg::NodeId current = id;
  while (true) {
    if (current == ancestor) {
      return true;
    }
    const dg::NodeId parent = tree.parent(current);
    if (parent == current) {
      return false;
    }
    current = parent;
  }
}

void scroll_container_by_impl(WinState& window, dg::NodeId id, int dx, int dy) {
  dg::RenderTree& tree = window.tree.render();
  {  // A horizontal-only scroller takes the plain vertical wheel too.
    const dg::Widget& w = window.widgets.at(id);
    const dg::ScrollAxis axis = w.kind == dg::WidgetKind::kList ? w.list_axis : w.scroll_axis;
    if (axis == dg::ScrollAxis::kHorizontal && dx == 0 && !is_text_area(window, id)) {
      dx = dy;
      dy = 0;
    }
  }
  if (window.widgets.at(id).kind == dg::WidgetKind::kList) {
    const std::vector<dg::ListSlot> rows =
        window.widgets.list_scroll_by(tree, id, viewport_extent(window, id), dx, dy);
    apply_scroll_result(window, id, dg::ScrollResult{true, rows});
  } else if (is_text_area(window, id)) {
    const dg::PixelRect bounds = tree.local_bounds(id);
    window.widgets.scroll_by(tree, id, dg::PixelRect{0, 0, bounds.width, bounds.height}, 0, dy);
  } else {
    window.widgets.scroll_by(tree, id, window.tree.content_bounds(id), dx, dy);
  }
}

void wheel_notify(WinState& window, dg::NodeId scroller) {
  window.scroll_anims.erase(
      std::remove_if(window.scroll_anims.begin(), window.scroll_anims.end(),
                     [scroller](const WinState::ScrollAnim& a) { return a.node == scroller; }),
      window.scroll_anims.end());
  const dg::PixelPoint offset = window.tree.render().scroll_offset(scroller);
  emit(window.app, dg::events::ScrollEvent{window.sdl_window, nearest_node(window, scroller),
                                           offset.x, offset.y});
}

// The wheel scrolls the nearest list, scroll view or text area under the
// pointer; a text area's caret stays where it is.
void wheel_scroll(WinState& window, const dg::PointerEvent& event) {
  const dg::PixelPoint at{event.x, event.y};
  dg::RenderTree& tree = window.tree.render();
  const std::optional<dg::NodeId> hit = tree.hit_test(at);
  if (!hit.has_value()) {
    return;
  }
  int dx = static_cast<int>(-event.wheel_x * kWheelStepPx);
  int dy = static_cast<int>(-event.wheel_y * kWheelStepPx);
  if (event.shift && dx == 0) {
    dx = dy;  // Shift+wheel scrolls horizontally
    dy = 0;
  }
  // The innermost of the two climbs wins: a list inside a scroll view
  // scrolls itself.
  const std::optional<dg::NodeId> list = window.widgets.list_owner_of(tree, *hit);
  const std::optional<dg::NodeId> view = window.widgets.scrollable_owner_of(tree, *hit);
  const bool list_inside_view =
      list.has_value() && view.has_value() && is_ancestor_or_self(tree, *view, *list);
  if (list.has_value() && (!view.has_value() || list_inside_view)) {
    if (dg::is_disabled(tree, *list)) {
      return;
    }
    scroll_container_by_impl(window, *list, dx, dy);
    wheel_notify(window, *list);
    return;
  }
  if (!view.has_value() || dg::is_disabled(tree, *view)) {
    return;
  }
  scroll_container_by_impl(window, *view, dx, dy);
  wheel_notify(window, *view);
}

// A secondary-button press: a ContextClickEvent on the nearest created node
// under the pointer. Nothing is pressed or focused.
void context_click(WinState& window, const dg::PointerEvent& event) {
  const dg::PixelPoint at{event.x, event.y};
  const std::optional<dg::NodeId> hit = window.tree.render().hit_test(at);
  if (hit.has_value() && dg::is_disabled(window.tree.render(), *hit)) {
    return;
  }
  const std::optional<dg::NodeId> node =
      hit.has_value() ? nearest_node(window, *hit) : std::nullopt;
  // A press on a List/Tree/Table row selects that row first and names it. The pointer is often over a
  // node the app put INSIDE a row (a cell label, a row button): the event keeps that node, but the row
  // is still resolved against the nearest enclosing List/Tree/Table.
  RowHit row;
  NodeRecord* record = node.has_value() ? record_of(window, *node) : nullptr;
  {
    const dg::RenderTree& tree = window.tree.render();
    while (record != nullptr && record->kind != NodeKind::kList && record->kind != NodeKind::kTree &&
           record->kind != NodeKind::kTable) {
      const dg::NodeId parent = tree.parent(record->id);
      if (parent == record->id) {
        record = nullptr;
        break;
      }
      const std::optional<dg::NodeId> up = nearest_node(window, parent);
      record = up.has_value() && *up != record->id ? record_of(window, *up) : nullptr;
    }
  }
  if (record != nullptr) {
    if (record->kind == NodeKind::kList) {
      row = list_context_row(window, *record, at);
    } else if (record->kind == NodeKind::kTree) {
      row = tree_context_row(window, *record, at);
    } else if (record->kind == NodeKind::kTable) {
      row = table_context_row(window, *record, at);
    }
  }
  emit(window.app, dg::events::ContextClickEvent{window.sdl_window, node, event.x, event.y,
                                                 event.clicks, row.item, row.column, row.key});
}

// PointerEvent::clicks (WindowManager's count), restarted at 1 when a key
// was pressed since the previous press.
int effective_clicks(WinState& window, int clicks) {
  clicks = std::max(clicks, 1);
  if (clicks == 1) {
    window.click_offset = 0;
  } else if (window.key_since_press) {
    window.click_offset = clicks - 1;
  }
  window.key_since_press = false;
  return std::max(clicks - window.click_offset, 1);
}

}  // namespace

// The scroll-view/list/text-area kinds that own a scroll offset and a
// scrollbar.
bool is_scroller(const WinState& window, dg::NodeId id) {
  if (!window.widgets.has(id)) {
    return false;
  }
  const dg::WidgetKind kind = window.widgets.at(id).kind;
  return kind == dg::WidgetKind::kScrollView || kind == dg::WidgetKind::kList ||
         kind == dg::WidgetKind::kTextArea;
}

void scroll_container_by(WinState& window, dg::NodeId id, int dx, int dy) {
  if (window.widgets.has(id)) {
    scroll_container_by_impl(window, id, dx, dy);
  }
}

// The visible length along `owner`'s scroll axis - what scroll_by()/
// list_scroll_by()/the scrollbar functions call `viewport_extent`.
int viewport_extent(const WinState& window, dg::NodeId owner) {
  const dg::Widget& widget = window.widgets.at(owner);
  if (widget.kind == dg::WidgetKind::kTextArea) {
    return window.tree.render().local_bounds(owner).height;
  }
  const dg::PixelRect content = window.tree.content_bounds(owner);
  const dg::ScrollAxis axis =
      widget.kind == dg::WidgetKind::kList ? widget.list_axis : widget.scroll_axis;
  return axis == dg::ScrollAxis::kHorizontal ? content.width : content.height;
}

void process_pointer_event(WinState& window, const dg::PointerEvent& event) {
  if (window.pointer_tap != nullptr && window.pointer_tap(window.pointer_tap_user, event)) {
    return;
  }
  // ABI 0.2 phase B: an open dialog/menu, dropdowns, tabs, trees and tables
  // see the event first.
  if (components::route_pointer(window, event)) {
    return;
  }
  const dg::PixelPoint at{event.x, event.y};
  const bool is_button =
      event.action == dg::PointerAction::kDown || event.action == dg::PointerAction::kUp;
  if (is_button && event.button != dg::PointerButton::kPrimary) {
    // ABI 0.2: only the primary button presses/clicks/focuses; a secondary
    // press is a context click, the middle button does nothing.
    if (event.action == dg::PointerAction::kDown &&
        event.button == dg::PointerButton::kSecondary) {
      context_click(window, event);
    }
    return;
  }
  dg::InteractionChange change;
  switch (event.action) {
    case dg::PointerAction::kMove: {
      change =
          window.interaction.moved_over(window.widgets.widget_at(window.tree.render(), at));
      drag_held(window, at);
      if (window.drag_node.has_value()) {
        emit(window.app, dg::events::DragEvent{window.sdl_window, window.drag_node, event.x,
                                               event.y, 1});
      }
      hover_list_actions(window, at);
      break;
    }
    case dg::PointerAction::kDown: {
      if (window.borderless && chrome_is_drag_point(window, at)) {
        chrome_title_press(window);  // Wayland delivers the press; X11 sends drag_presses
      }
      window.last_press_clicks = effective_clicks(window, event.clicks);
      const std::optional<dg::NodeId> hit = window.widgets.widget_at(window.tree.render(), at);
      change = window.interaction.pressed_on(hit);
      {
        std::optional<dg::NodeId> cur = window.tree.render().hit_test(at);
        while (cur.has_value()) {
          const NodeRecord* rec = record_of(window, *cur);
          if (rec != nullptr && rec->drag_events) {
            window.drag_node = cur;
            emit(window.app, dg::events::DragEvent{window.sdl_window, cur, event.x, event.y, 0});
            break;
          }
          const dg::NodeId parent = window.tree.render().parent(*cur);
          cur = parent == *cur ? std::nullopt : std::optional<dg::NodeId>(parent);
        }
      }
      // 8-3d: a press on a focusable widget focuses it (blurring whatever
      // held focus before), a press anywhere else blurs - the identical
      // rule examples/21_focus/focus_scene.cpp's own dispatch_pointer()
      // already applies to its own Scene. This is what gives
      // Window::scope_action() a real `focused` node to bubble FROM
      // (design.md section 5.5.2 level 2).
      const bool hit_is_focusable = hit.has_value() && window.widgets.has(*hit) &&
                                    dg::takes_focus(window.widgets.at(*hit));
      if (press_scrollbar(window, hit, at)) {
        break;
      }
      if (!hit.has_value() && press_list_row(window, at, window.last_press_clicks, event.mods)) {
        break;
      }
      std::optional<dg::NodeId> new_focus = hit_is_focusable ? hit : std::nullopt;
      if (hit.has_value()) {
        // EXPERIMENTAL: a press on a control inside a template list row keeps
        // the keyboard on the list (Up/Down keep moving the selection).
        if (const auto row = template_row_of(window, *hit); row.has_value()) {
          new_focus = row->first;
        }
      }
      if (!hit.has_value()) {
        new_focus = list_at(window, at);  // a press on a list's empty area
      }
      // The border recolour + display re-derivation for editors, and
      // the FocusChangedEvent, all in apply_focus_change().
      // Inside a modal dialog's content a press on nothing focusable (a
      // disabled control, a label) keeps focus, like the dialog's own panel.
      if (new_focus.has_value() || !window.dialog.is_open()) {
        window.focus_by_pointer = true;
        apply_focus_change(window, window.focus.set(new_focus));
        window.focus_by_pointer = false;
      }
      place_editor_caret(window, hit, at, window.last_press_clicks);
      break;
    }
    case dg::PointerAction::kUp:
      change =
          window.interaction.released_on(window.widgets.widget_at(window.tree.render(), at));
      window.widgets.scrollbar_release();
      if (window.drag_node.has_value()) {
        emit(window.app, dg::events::DragEvent{window.sdl_window, window.drag_node, event.x,
                                               event.y, 2});
        window.drag_node.reset();
      }
      break;
    case dg::PointerAction::kLeave:
      change = window.interaction.left_window();
      list_pointer_clear(window);
      break;
    case dg::PointerAction::kWheel:
      wheel_scroll(window, event);
      return;
  }
  refresh_touched(window, change);
  // ABI 0.2: the cursor follows the pointer. WindowManager only calls the
  // platform when the shape changes, so this is cheap on every motion.
  if (event.action != dg::PointerAction::kLeave) {
    window.app.wm.set_cursor(
        window.sdl_window,
        dg::cursor_at(window.tree.render(), window.widgets, window.interaction, at));
  }
  if (change.clicked.has_value() && window.widgets.has(*change.clicked) &&
      window.widgets.at(*change.clicked).kind == dg::WidgetKind::kCheckbox) {
    // P6 sub-step a2: a completed click on a checkbox flips its checked bit
    // immediately, before the ClickEvent is queued - "receive CLICK, then
    // dg_node_get_checked() to ask" (abi/drawgui.def.toml's comment on
    // dg_node_get_checked()). toggle() cannot repaint, so refresh() follows.
    window.widgets.toggle(*change.clicked);
    window.widgets.refresh(window.tree.render(), *change.clicked,
                           window.interaction.state_of(*change.clicked));
    // A radio button (NodeKind::kRadio, a grouped checkbox): toggle() cleared
    // the rest of its group but cannot repaint them.
    for (const dg::NodeId other : window.widgets.group_members(*change.clicked)) {
      window.widgets.refresh(window.tree.render(), other, window.interaction.state_of(other));
    }
  }
  if (change.clicked.has_value()) {
    (void)behaviour_click(window, *change.clicked);
  }
  if (change.clicked.has_value() && chrome_caption_click(window, *change.clicked)) {
    return;  // minimize / maximize / close: the runtime's own buttons, no ClickEvent
  }
  if (change.clicked.has_value()) {
    // The release carries no count of its own; the press that started this
    // click did, and Interaction only clicks on a release after a press.
    dg::events::ClickEvent click{window.sdl_window, exact_node(window, *change.clicked), event.x,
                                 event.y, window.last_press_clicks};
    // EXPERIMENTAL: a click inside a template list row bubbles to the list.
    if (const auto row = template_row_of(window, *change.clicked); row.has_value()) {
      click.container = row->first;
      click.item = row->second;
    }
    emit(window.app, click);
  }
}

}  // namespace dg::app_detail
