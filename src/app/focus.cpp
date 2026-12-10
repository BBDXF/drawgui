// Keyboard focus: every focus change's editor side effects and its
// FocusChangedEvent, and the DG_PROP_DISABLED follow-ups that can blur.

#include <optional>

#include "app/components/components.h"
#include "app/components/editors.h"
#include "app/internal.h"
#include "app/style_layer.h"

namespace dg::app_detail {

// Focus/blur side effects for either text editor: the display mode, the
// border colour, and the IME's caret rectangle.
void set_editor_focus(WinState& window, dg::NodeId id, bool focused) {
  AppState& app = window.app;
  if (!app.fonts.has_value() || !is_text_editor(window, id)) {
    return;
  }
  dg::RenderTree& tree = window.tree.render();
  if (is_text_area(window, id)) {
    window.widgets.text_area_set_focus(tree, *app.fonts, id, focused);
  } else {
    window.widgets.text_field_set_focus(tree, *app.fonts, id, focused);
  }
  if (focused) {
    follow_caret(window, id); // self-guards: the caret rect covers both editor kinds
  }
}

// After a popup (the dialog) moved Focus itself: the editor side effects
// apply_focus_change() would have applied, without a FocusChangedEvent.
void sync_editor_focus(WinState& window, std::optional<dg::NodeId> before) {
  const std::optional<dg::NodeId> now = window.focus.current();
  if (now == before) {
    return;
  }
  if (before.has_value() && window.tree.render().is_valid(*before)) {
    set_editor_focus(window, *before, false);
  }
  if (now.has_value()) {
    set_editor_focus(window, *now, true);
  }
}

void follow_caret(WinState& window, dg::NodeId area) {
  const std::optional<dg::PixelRect> caret =
      window.widgets.text_area_caret_rect(window.tree.render(), area);
  if (caret.has_value()) {
    // caret is logical; the window manager takes device pixels.
    window.app.wm.start_text_input(
        window.sdl_window, dg::to_device_rect(*caret, window.tree.render().scale()));
  }
}

// Every focus change ends here: the editors' focus/blur side effects, then
// one FocusChangedEvent naming the newly focused node (none = blurred).
void apply_focus_change(WinState& window, const dg::FocusChange& change) {
  style_focus_change(window, change);
  for (const std::optional<dg::NodeId>& id : {change.blurred, change.focused}) {
    const NodeRecord* record = id.has_value() ? record_of(window, *id) : nullptr;
    if (record != nullptr && record->kind == NodeKind::kList) {
      lazy_apply_states(window, *record);
    }
  }
  if (change.blurred.has_value()) {
    set_editor_focus(window, *change.blurred, false);
    if (window.tree.render().is_valid(*change.blurred) &&
        is_text_editor(window, *change.blurred)) {
      emit(window.app, dg::events::EditorEvent{window.sdl_window,
                                               exact_node(window, *change.blurred),
                                               dg::events::EditorEvent::Kind::kBlur});
    }
  }
  if (change.focused.has_value()) {
    set_editor_focus(window, *change.focused, true);
  }
  if (!change.any()) {
    return;
  }
  window.reported_focus = window.focus.current();
  // A component's composed node (a tab, a tree) reports the component.
  emit(window.app,
       dg::events::FocusChangedEvent{
           window.sdl_window,
           change.focused.has_value() ? nearest_node(window, *change.focused) : std::nullopt});
}

// After a DG_PROP_DISABLED write on `node`: cancel a press/hover the write
// just disabled (no click fires), blur a focus it just disabled, and repaint
// every widget in the subtree, since the bit inherits.
void sync_disabled(WinState& window, dg::NodeId node) {
  dg::RenderTree& tree = window.tree.render();
  const dg::InteractionChange change = window.interaction.cancel_disabled(tree);
  apply_focus_change(window, window.focus.blur_if_disabled(tree));
  const std::optional<dg::NodeId> touched[] = {change.left, change.released};
  for (const std::optional<dg::NodeId>& id : touched) {
    if (id.has_value()) {
      window.widgets.refresh(tree, *id, window.interaction.state_of(*id));
    }
  }
  window.widgets.refresh_subtree(tree, node, window.interaction);
  style_disabled_changed(window, node);
}

void report_focus_drift(WinState& window) {
  if (window.dialog.is_open() || window.menu.is_open() ||
      components::any_dropdown_open(window)) {
    return;  // popups move focus inside themselves; it comes back on close
  }
  const std::optional<dg::NodeId> current = window.focus.current();
  if (current == window.reported_focus) {
    return;
  }
  dg::FocusChange change;
  change.blurred = window.reported_focus;
  change.focused = current;
  apply_focus_change(window, change);
}

}  // namespace dg::app_detail

namespace dg {

Status Window::focus(NodeId node) {
  app_detail::WinState& window = *state_;
  const app_detail::NodeRecord* record = app_detail::record_of(window, node);
  if (record == nullptr) {
    return Status::kInvalidNode;
  }
  const dg::NodeId id = app_detail::components::focus_target(*record);
  if (!window.widgets.has(id) || !dg::takes_focus(window.widgets.at(id)) ||
      dg::is_disabled(window.tree.render(), id)) {
    return Status::kUnsupported;
  }
  app_detail::apply_focus_change(window, window.focus.set(id));
  return Status::kOk;
}

void Window::set_key_tap(KeyTap tap, void* user) {
  state_->key_tap = tap;
  state_->key_tap_user = user;
}

void Window::set_pointer_tap(PointerTap tap, void* user) {
  state_->pointer_tap = tap;
  state_->pointer_tap_user = user;
}

Status Window::enter_focus_scope(NodeId root, bool modal) {
  if (!state_->tree.render().is_valid(root)) {
    return Status::kInvalidNode;
  }
  state_->focus.enter_scope(root, modal);
  return Status::kOk;
}

void Window::exit_focus_scope() {
  app_detail::apply_focus_change(*state_, state_->focus.exit_scope(state_->tree.render()));
}

Status Window::focus_first_in(NodeId root) {
  app_detail::WinState& window = *state_;
  if (!window.tree.render().is_valid(root)) {
    return Status::kInvalidNode;
  }
  const std::vector<NodeId> order = dg::focus_order(window.tree.render(), window.widgets, root);
  if (order.empty()) {
    return Status::kUnsupported;
  }
  app_detail::apply_focus_change(window, window.focus.set(order.front()));
  return Status::kOk;
}

void Window::clear_focus() {
  app_detail::apply_focus_change(*state_, state_->focus.set(std::nullopt));
}

std::optional<NodeId> Window::focused() const {
  const std::optional<NodeId> current = state_->focus.current();
  return current.has_value() ? app_detail::nearest_node(*state_, *current) : std::nullopt;
}

std::optional<NodeId> Window::hovered_node() const {
  return state_->interaction.hovered();
}

std::optional<NodeId> Window::focused_node() const {
  return state_->focus.current();
}

}  // namespace dg
