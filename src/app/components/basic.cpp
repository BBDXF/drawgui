// NodeKind::kBox, kButton, kLabel, kCheckbox and kImage: their default boxes
// and the widgets composed inside them.

#include <algorithm>
#include <cstdint>
#include <optional>

#include "app/components/components.h"
#include "app/internal.h"
#include "app/style_layer.h"
#include "ui/control_visuals.h"

namespace dg::app_detail::components {
namespace {

// NodeKind::kLabel's engine-chosen default text size (props/drawgui.props
// .toml's own comment on `text`: font_size is not a property of the C ABI).
// Not measured against anything - only large enough to be legible at the
// default window sizes, and small enough to fit a one-line label inside
// the 32px-tall default box basic_defaults() gives it.
constexpr float kDefaultLabelTextSize = 14.0F;  // only when no theme is active

// `base` with `over` laid on top at `amount` (0..1); alpha from `base`.
dg::Color mix(dg::Color base, dg::Color over, float amount) {
  const auto channel = [amount](std::uint8_t a, std::uint8_t b) {
    return static_cast<std::uint8_t>(static_cast<float>(a) +
                                     ((static_cast<float>(b) - static_cast<float>(a)) * amount) +
                                     0.5F);
  };
  return dg::Color::rgba(channel(base.red(), over.red()), channel(base.green(), over.green()),
                         channel(base.blue(), over.blue()), base.alpha());
}

bool is_dark(dg::Color c) {
  return (299 * c.red()) + (587 * c.green()) + (114 * c.blue()) < 128000;
}

// Hover/press shades of a caller's own fill: towards white on a dark fill,
// towards black on a light one.
constexpr float kHoverShade = 0.08F;
constexpr float kPressShade = 0.16F;
dg::Color shade(dg::Color c, float amount) {
  return mix(c, is_dark(c) ? dg::Color::rgba(0xFF, 0xFF, 0xFF) : dg::Color::rgba(0, 0, 0),
             amount);
}

bool user_set(const NodeRecord& record, std::uint16_t prop_id) {
  return std::find(record.user_props.begin(), record.user_props.end(), prop_id) !=
         record.user_props.end();
}

constexpr int kImageSize = 64;

// A caller fill (pressed shade when a toggle is on), or a toggle button's
// own tone: quiet surface when off, the lists' soft selection tint when on.
void set_toggle_or_user_fills(dg::Widget& widget, const dg::ControlStyle& cs,
                              std::optional<dg::Color> user_fill, bool toggle) {
  if (user_fill.has_value()) {
    const dg::Color base = toggle && widget.checked ? shade(*user_fill, kPressShade) : *user_fill;
    widget.fill_normal = base;
    widget.fill_hover = shade(base, kHoverShade);
    widget.fill_pressed = shade(base, kPressShade);
    return;
  }
  const dg::Color base = widget.checked ? cs.selected : cs.control;
  widget.fill_normal = base;
  widget.fill_hover = widget.checked ? mix(base, cs.on_surface, 0.06F) : cs.hover;
  widget.fill_pressed = widget.checked ? mix(base, cs.on_surface, 0.12F) : cs.pressed;
}

}  // namespace

float default_text_size() {
  return kDefaultLabelTextSize;
}

float default_text_size(const AppState& app) {
  return control_style(app).font_size;
}

void basic_defaults(const AppState& app, NodeKind kind, dg::BoxStyle& box,
                    dg::NodeStyle& style) {
  const dg::ControlStyle cs = control_style(app);
  if (kind == NodeKind::kLabel) {
    // A label's own box carries NO fill - only the text paints. Text size and
    // colour come from the theme (size.font, color.on-surface); a theme
    // switch re-colours it unless the caller set DG_PROP_TEXT_COLOR.
    box.width = 240;
    box.height = cs.control_height;
    style.text.font = app.default_font;
    style.text.size = cs.font_size;
    style.text.color = cs.on_surface;
    style.text.align = dg::TextAlign::kLeft;  // labels read from the left edge
  } else if (kind == NodeKind::kCheckbox) {
    // The box itself is the visible checkbox (size.indicator square); its
    // border, radius and colours come from the stylesheet (app/style_layer.cpp),
    // the tick is composed inside it by compose_basic().
    box.width = cs.indicator;
    box.height = cs.indicator;
  } else if (kind == NodeKind::kImage) {
    box.width = kImageSize;
    box.height = kImageSize;
    style.image.fit = dg::ImageFit::kContain;
  } else if (kind == NodeKind::kButton) {
    box.width = std::max(80, cs.control_height * 5 / 2);
    box.height = cs.control_height;
    // A row that centres what the caller puts inside it (an icon, a label)
    // on both axes; DG_PROP_DIRECTION / JUSTIFY / ALIGN override it.
    box.kind = dg::LayoutKind::kRow;
    box.main_align = dg::MainAlign::kCenter;
    box.cross_align = dg::CrossAlign::kCenter;
    // Ready for set_text(): the label's default font and size. The colours
    // come from style_control(), once the node exists.
    style.text.font = app.default_font;
    style.text.size = cs.font_size;
  } else {
    // A plain box: 240x120 (DG_LENGTH_UNIT_AUTO / dg::prop::width_auto()
    // drops it, back to content-sized), painted color.surface.
    style.fill = cs.surface;
    box.width = 240;
    box.height = 120;
  }
}

void compose_basic(WinState& window, NodeRecord& record) {
  const dg::NodeId new_id = record.id;
  if (record.kind == NodeKind::kButton) {
    // Button = a box + the pressable behaviour; the look is the stylesheet's.
    dg::Widget widget;
    widget.kind = dg::WidgetKind::kControl;
    window.widgets.attach(new_id, widget);
    behaviours_attach(window, record, kBehaviourPressable);
    style_register(window, new_id, "Button");
  } else if (record.kind == NodeKind::kLabel) {
    dg::Widget widget;
    widget.kind = dg::WidgetKind::kLabel;
    window.widgets.attach(new_id, widget);
    style_register(window, new_id, "Label");
  } else if (record.kind == NodeKind::kCheckbox) {
    // Checkbox = a box + a tick child (".indicator") + pressable + toggle.
    const dg::ControlStyle cs = control_style(window.app);
    dg::BoxStyle indicator_box;
    indicator_box.width = cs.indicator - (2 * cs.border_width);
    indicator_box.height = indicator_box.width;
    dg::NodeStyle indicator_style;
    indicator_style.text.text = "\u2713";
    indicator_style.text.font = window.app.default_font;
    indicator_style.text.size = std::max(8.0F, static_cast<float>(cs.indicator) * 0.75F);
    indicator_style.text.align = dg::TextAlign::kCenter;
    const dg::NodeId indicator = window.tree.add_child(new_id, indicator_box, indicator_style);
    dg::Widget widget;
    widget.kind = dg::WidgetKind::kControl;
    window.widgets.attach(new_id, widget);
    dg::Widget part;
    part.styled = true;
    window.widgets.attach(indicator, part);
    behaviours_attach(window, record, kBehaviourPressable | kBehaviourToggle);
    style_register(window, new_id, "Checkbox");
    style_part(window, indicator, "indicator");
  } else if (record.kind == NodeKind::kBox) {
    style_register(window, new_id, "Box");
  } else if (record.kind == NodeKind::kImage) {
    style_register(window, new_id, "Image");
  }
}

// A button's icon (Window::set_icon()): size/gap from the theme.
void apply_button_icon(WinState& window, NodeRecord& record) {
  if (record.kind != NodeKind::kButton) {
    return;
  }
  const dg::ControlStyle cs = control_style(window.app);
  dg::RenderTree& tree = window.tree.render();
  dg::NodeStyle style = tree.style(record.id);
  if (record.icon.is_valid()) {
    style.icon.source = record.icon;
    style.icon.size = cs.icon;
    style.icon.gap = cs.icon_gap;
  } else {
    style.icon = dg::IconStyle{};
  }
  tree.set_style(record.id, style);
}

// Buttons: color.primary / -hover / -pressed with color.on-primary text.
// Checkboxes and radios: a color.surface box (hover/press a shade of
// color.on-surface over it) with a color.border outline; the checked
// indicator is color.primary, the unchecked one transparent. A colour
// property the caller wrote or bound on the node wins (NodeRecord::
// user_props); a caller BACKGROUND_COLOR becomes the normal fill, with the
// hover/press shades derived from it.
void style_control(WinState& window, NodeRecord& record) {
  // Radios keep the pre-stylesheet look (WidgetSet fills, slice B/C will move
  // them); Button and Checkbox are styled by the engine.
  if (record.kind != NodeKind::kRadio || !window.widgets.has(record.id)) {
    return;
  }
  const dg::ControlStyle cs = control_style(window.app);
  dg::RenderTree& tree = window.tree.render();
  dg::Widget widget = window.widgets.at(record.id);
  if (record.user_fill_token.has_value()) {
    const auto [theme, variant] = theme_for(window.app);
    if (theme != nullptr) {
      if (const std::optional<dg::Color> c =
              theme->color_value(static_cast<dg_token_id>(*record.user_fill_token), variant)) {
        record.user_fill = *c;
      }
    }
  }
  if (record.user_fill.has_value()) {
    set_toggle_or_user_fills(widget, cs, record.user_fill, false);
  } else {
    widget.fill_normal = cs.control;
    widget.fill_hover = cs.hover;
    widget.fill_pressed = cs.pressed;
  }
  dg::NodeStyle style = tree.style(record.id);
  const dg::Color border = user_set(record, DG_PROP_BORDER_COLOR) ? style.border_color
                                                                  : cs.border_strong;
  widget.border_normal = border;
  widget.border_checked = cs.accent;
  widget.indicator_on = cs.accent;
  widget.indicator_off = dg::Color{};
  style.border_color = border;
  tree.set_style(record.id, style);
  window.widgets.attach(record.id, widget);
  window.widgets.refresh(tree, record.id, window.interaction.state_of(record.id));
}

void restyle_plain(WinState& window, NodeRecord& record) {
  if (record.kind != NodeKind::kLabel && record.kind != NodeKind::kBox) {
    return;
  }
  const dg::ControlStyle cs = control_style(window.app);
  dg::RenderTree& tree = window.tree.render();
  dg::NodeStyle style = tree.style(record.id);
  if (record.kind == NodeKind::kLabel) {
    // A label the stylesheet colours (an ABI button's label is a styled label, color.on-primary)
    // keeps that colour: the engine rewrites it on a theme change.
    if (user_set(record, DG_PROP_TEXT_COLOR) || style.text.color == cs.on_surface ||
        (window.style != nullptr &&
         window.style->computed(record.id, DG_PROP_TEXT_COLOR).has_value())) {
      return;
    }
    style.text.color = cs.on_surface;
  } else {
    // A box whose fill the stylesheet provides (ABI button / switch track /
    // thumb carry .dg-* classes) keeps it: the engine only rewrites on change.
    if (user_set(record, DG_PROP_BACKGROUND_COLOR) || record.user_fill.has_value() ||
        style.fill == cs.surface ||
        (window.style != nullptr &&
         window.style->computed(record.id, DG_PROP_BACKGROUND_COLOR).has_value())) {
      return;
    }
    style.fill = cs.surface;
  }
  tree.set_style(record.id, style);
}

bool is_toggle_button(const NodeRecord& record) {
  return record.kind == NodeKind::kButton && user_set(record, DG_PROP_CHECKED);
}

dg::Status set_checked_prop(WinState& window, NodeRecord& record, const dg::PropValue& value) {
  if (value.type() != dg::PropType::k_bool) {
    return dg::Status::kTypeMismatch;
  }
  const bool toggle_box = record.kind == NodeKind::kBox &&
                          (record.behaviours & kBehaviourToggle) != 0;  // set_behaviors(TOGGLE)
  if ((record.kind != NodeKind::kButton && record.kind != NodeKind::kCheckbox && !toggle_box) ||
      !window.widgets.has(record.id)) {
    return dg::Status::kUnsupported;
  }
  dg::Widget widget = window.widgets.at(record.id);
  if (record.kind == NodeKind::kButton && !user_set(record, DG_PROP_CHECKED)) {
    // Writing DG_PROP_CHECKED makes a button a toggle: the toggle behaviour
    // and the .toggle class the default stylesheet keys on.
    record.user_props.push_back(DG_PROP_CHECKED);
    widget.toggles = true;
    record.behaviours = static_cast<std::uint8_t>(record.behaviours | kBehaviourToggle);
    window.style->add_class(record.id, "toggle");
  }
  widget.checked = value.ordinal() != 0U;
  window.widgets.attach(record.id, widget);
  behaviour_set_checked(window, record.id, widget.checked);
  return dg::Status::kOk;
}

}  // namespace dg::app_detail::components
