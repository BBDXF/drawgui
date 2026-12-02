// NodeKind::kDropdown: a dg::Dropdown anchored on the node itself, with a
// composed label showing the selection (or the placeholder text).

#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

#include "app/components/components.h"
#include "app/internal.h"

namespace dg::app_detail {
namespace {

constexpr int kDropdownWidth = 200;

}  // namespace

namespace components {

void dropdown_defaults(const AppState& app, dg::BoxStyle& box, dg::NodeStyle& style) {
  const dg::ControlStyle colors = control_style(app);
  box.kind = dg::LayoutKind::kLeaf;
  box.width = kDropdownWidth;
  box.height = colors.control_height;
  style.fill = colors.control;
  style.border_color = colors.border_strong;
  style.border_width = dg::BorderWidths::all(static_cast<float>(colors.border_width));
  style.radii = dg::Radii::all(static_cast<float>(colors.radius_control));
}

void compose_dropdown(WinState& window, NodeRecord& record) {
  DropdownState& state = record.state.emplace<DropdownState>();
  dg::BoxStyle label_box;
  label_box.percent.width = 100.0F;
  label_box.percent.height = 100.0F;
  dg::NodeStyle label_style;
  label_style.text.font = window.app.default_font;
  const dg::ControlStyle cs = control_style(window.app);
  label_style.text.size = cs.font_size;
  label_style.text.align = dg::TextAlign::kLeft;
  label_style.text.inset = cs.control_x;
  dg::Widget widget;
  widget.kind = dg::WidgetKind::kDropdown;
  widget.label = window.tree.add_child(record.id, label_box, label_style);
  // The chevron on the trailing edge (a second child over the same box).
  dg::NodeStyle arrow_style = label_style;
  arrow_style.text.align = dg::TextAlign::kRight;
  arrow_style.text.text = "\u25BE";
  arrow_style.text.size = std::max(8.0F, cs.font_size);
  (void)window.tree.add_child(record.id, label_box, arrow_style);
  window.widgets.attach(record.id, widget);
  state.dropdown.emplace(record.id);
  paint_dropdown(window, record);
}

void paint_dropdown(WinState& window, NodeRecord& record) {
  const dg::ControlStyle style = control_style(window.app);
  dg::RenderTree& tree = window.tree.render();
  dg::NodeStyle node_style = tree.style(record.id);
  if (!user_set_prop(record, DG_PROP_BORDER_COLOR)) {
    node_style.border_color = style.border_strong;
  }
  tree.set_style(record.id, node_style);
  dg::Widget widget = window.widgets.at(record.id);
  widget.fill_normal = style.control;
  widget.fill_hover = style.hover;
  widget.fill_pressed = style.pressed;
  window.widgets.attach(record.id, widget);
  dg::TextStyle text = tree.style(widget.label).text;
  text.color = style.on_surface;
  if (!widget.selected_index.has_value()) {
    text.text = std::get<DropdownState>(record.state).placeholder;
  }
  tree.set_text(widget.label, text);
  const std::vector<dg::NodeId> parts = tree.children(record.id);
  if (parts.size() >= 2 && parts[0] == widget.label) {
    dg::TextStyle arrow = tree.style(parts[1]).text;
    arrow.color = style.muted;
    tree.set_text(parts[1], arrow);
  }
  window.widgets.refresh(tree, record.id, window.interaction.state_of(record.id));
}

// The closed box shows the selected option's icon, in the label's text colour.
void tick_state(WinState& window, NodeRecord& record, DropdownState& state, dg::AnimTime /*now*/) {
  if (!window.widgets.has(record.id)) {
    return;
  }
  const dg::Widget& widget = window.widgets.at(record.id);
  dg::ImageId icon{};
  if (widget.selected_index.has_value() && *widget.selected_index >= 0 &&
      static_cast<std::size_t>(*widget.selected_index) < state.icons.size()) {
    icon = state.icons[static_cast<std::size_t>(*widget.selected_index)];
  }
  dg::RenderTree& tree = window.tree.render();
  dg::NodeStyle style = tree.style(widget.label);
  const int size = icon.is_valid() ? control_style(window.app).icon : 0;
  if (style.icon.source == icon && style.icon.size == size) {
    return;
  }
  style.icon.source = icon;
  style.icon.size = size;
  style.icon.gap = control_style(window.app).icon_gap;
  tree.set_style(widget.label, style);
}

void restyle_state(WinState& window, NodeRecord& record, DropdownState& /*state*/) {
  paint_dropdown(window, record);
}

std::optional<dg::Status> set_text_state(WinState& window, NodeRecord& record,
                                         DropdownState& state, std::string_view text) {
  state.placeholder = std::string(text);
  paint_dropdown(window, record);
  return dg::Status::kOk;
}

}  // namespace components
}  // namespace dg::app_detail

namespace dg {

using app_detail::DropdownState;
using app_detail::components::component_of;

Status DropdownRef::set_items(std::vector<std::string> items) {
  app_detail::WinState& win = window();
  const auto found = component_of<DropdownState>(win, node());
  if (found.status != Status::kOk) {
    return found.status;
  }
  if (items.size() > limits::kMaxMenuItems) {
    return Status::kInvalidArgument;
  }
  app_detail::NodeRecord& record = *found.record;
  dg::UiContext ctx = app_detail::components::ui(win);
  if (found.state->dropdown.has_value()) {
    found.state->dropdown->close(ctx);
  }
  dg::Widget widget = win.widgets.at(record.id);
  widget.options = items;
  widget.selected_index.reset();
  found.state->icons.clear();
  if (found.state->dropdown.has_value()) {
    found.state->dropdown->set_icons({});
  }
  win.widgets.attach(record.id, widget);
  if (const dg::FontCatalog* fonts = app_detail::components::fonts_of(win.app)) {
    win.widgets.dropdown_set_options(win.tree.render(), *fonts, record.id, std::move(items));
  }
  app_detail::components::paint_dropdown(win, record);
  app_detail::report_focus_drift(win);
  return Status::kOk;
}

Expected<int, Status> DropdownRef::selected() const {
  const app_detail::WinState& win = window();
  const auto found = component_of<DropdownState>(win, node());
  if (found.status != Status::kOk) {
    return Unexpected(found.status);
  }
  return win.widgets.dropdown_selected_index(found.record->id).value_or(-1);
}

Status DropdownRef::select(int index) {
  app_detail::WinState& win = window();
  const auto found = component_of<DropdownState>(win, node());
  if (found.status != Status::kOk) {
    return found.status;
  }
  const dg::NodeId id = found.record->id;
  const auto count = static_cast<int>(win.widgets.dropdown_options(id).size());
  if (index < -1 || index >= count) {
    return Status::kValueOutOfRange;
  }
  const dg::FontCatalog* fonts = app_detail::components::fonts_of(win.app);
  if (index >= 0 && fonts != nullptr) {
    (void)win.widgets.dropdown_select(win.tree.render(), *fonts, id, index);
    return Status::kOk;
  }
  dg::Widget widget = win.widgets.at(id);
  widget.selected_index = index >= 0 ? std::optional<int>(index) : std::nullopt;
  win.widgets.attach(id, widget);
  app_detail::components::paint_dropdown(win, *found.record);
  return Status::kOk;
}

}  // namespace dg
