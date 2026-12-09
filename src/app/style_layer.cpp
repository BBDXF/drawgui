#include "app/style_layer.h"

#include <algorithm>
#include <cstdio>
#include <memory>

#include "app/components/components.h"
#include "app/internal.h"

namespace dg::app_detail {
namespace {

// Fluent 2 look of the three rebuilt controls, written against the theme
// tokens (var(--color-primary) == token "color.primary"). Layout sizes stay in
// the components' defaults; this is only the visuals.
constexpr std::string_view kDefaultSheet = R"CSS(
/* ---- Default fills: wrappers / parts are transparent ----
   A plain box paints an opaque color.surface fill; composed wrappers, layout containers and non-surface
   parts must not, or they show as a rectangle on a hovered/selected/zebra row or coloured parent behind
   them. Listed FIRST so every later rule (hover, selected, part fills) and any user rule wins. */
.dg-control-row, .dg-checkbox-row, .dg-radio-group, .dg-slider, .dg-progress, .dg-stack,
.dg-splitter, .dg-splitter .pane, .dg-menu, .dg-dialog-host, .dg-tooltip-host, .dg-tabs, .dg-tabs .panel,
.dg-dialog .body, .dg-dialog .buttons, .dg-menu-popup .item, .dg-menubar .bar-item, .tab,
.row, .grid-row, .grid-cell, .indent { background: transparent; }
/* ---- Popup layer (POPUP kind) ---- */
.dg-popup { background: var(--color-surface); color: var(--color-on-surface);
            border: var(--size-border-width) solid var(--color-border-strong);
            border-radius: var(--radius-md); box-shadow: 0 4px 16px var(--color-scrim); }
.dg-popup-backdrop { background: var(--color-scrim); }
/* ---- Dropdown / Menu / Menubar / Tooltip / Dialog / Tabs (M9) ---- */
.dg-dropdown { background: var(--color-control); color: var(--color-on-surface);
               border: var(--size-border-width) solid var(--color-border-strong); border-radius: var(--radius-control); }
.dg-dropdown:hover { background: var(--color-hover); }
.dg-dropdown:focus { border-color: var(--color-primary); }
.dg-dropdown:disabled { background: var(--color-disabled); color: var(--color-on-disabled); }
.dg-dropdown .arrow { color: var(--color-on-surface-muted); font-size: 12px; }
.dg-menu-popup .item { color: var(--color-on-surface); border-radius: var(--radius-sm); }
.dg-menu-popup .item:hover, .dg-menu-popup .item:focus { background: var(--color-hover); }
.dg-menu-popup .item:active { background: var(--color-pressed); }
.dg-menu-popup .item.current { background: var(--color-selected); }
.dg-menu-popup .item.disabled, .dg-menu-popup .item.disabled .label { color: var(--color-on-disabled); }
.dg-menu-popup .item .label { text-align: left; }
.dg-menu-popup .shortcut, .dg-menu-popup .chevron { color: var(--color-on-surface-muted); text-align: right; }
.dg-menu-popup .sep { background: var(--color-border-strong); margin: 4px 0; }
.dg-menubar { background: var(--color-surface-alt); color: var(--color-on-surface); }
.dg-menubar .bar-item { border-radius: var(--radius-sm); }
.dg-menubar .bar-item:hover, .dg-menubar .bar-item:focus { background: var(--color-hover); }
.dg-menubar .bar-item:active { background: var(--color-pressed); }
.dg-tooltip { background: var(--color-surface-alt); color: var(--color-on-surface); font-size: 12px; }
.dg-dialog .title { font-size: 16px; font-weight: 600; color: var(--color-on-surface); }
.dg-dialog .body { color: var(--color-on-surface); }
.dg-dialog .title, .dg-dialog .body .text { text-align: left; }
.dg-dropdown .field { text-align: left; text-overflow: ellipsis; }
.dg-menu-popup .item .label, .dg-tabs .tab .label { text-overflow: ellipsis; }
.dg-menubar .bar-item .label, .dg-tabs .tab .label { text-align: center; }
.dg-tabs .tab-bar { background: var(--color-surface-alt); }
.dg-tabs .tab { color: var(--color-on-surface-muted); }
.dg-tabs .tab:hover, .dg-tabs .tab:focus { background: var(--color-hover); color: var(--color-on-surface); }
.dg-tabs .tab.selected { color: var(--color-on-surface); }
.dg-tabs .tab .indicator { background: transparent; }
.dg-tabs .tab.selected .indicator { background: var(--color-primary); }
.dg-tabs .panel { color: var(--color-on-surface); }
/* ---- Button ---- */
Button, .dg-button { background: var(--color-primary); color: var(--color-on-primary);
         text-overflow: ellipsis;
         font-size: var(--size-font);
         border-radius: var(--radius-control); }
.dg-button { flex-direction: row; align-items: center; justify-content: center;
             gap: var(--space-icon-gap); padding: 6px 14px; }
.dg-button.dg-icon-only { padding: 0; gap: 0; }
.dg-button .icon { image-tint: currentColor; }
/* ---- Titlebar caption buttons (Caption type: app rules on Button do not match) ---- */
Caption { background: transparent; color: var(--color-on-surface); border-width: 0; border-radius: 0; }
Caption:hover { background: var(--color-caption-hover); }
Caption:active { background: var(--color-caption-pressed); }
Caption.dg-caption-close:hover, Caption.dg-caption-close:active { background: var(--color-caption-close-hover); }
Button:hover, .dg-button:hover { background: var(--color-primary-hover); }
Button:active, .dg-button:active { background: var(--color-primary-pressed); }
Button.toggle, .dg-button.toggle { background: var(--color-control); color: var(--color-on-surface);
                border: var(--size-border-width) solid var(--color-border-strong); }
Button.toggle:hover, .dg-button.toggle:hover { background: var(--color-hover); }
Button.toggle:active, .dg-button.toggle:active { background: var(--color-pressed); }
Button.toggle:checked, .dg-button.toggle:checked { background: var(--color-selected); border-color: var(--color-primary); }
/* status variants: add class success/warning/danger/info to a Button */
Button.success, .dg-button.success { background: var(--color-success); color: var(--color-on-success); }
Button.success:hover, .dg-button.success:hover { background: var(--color-success-hover); }
Button.success:active, .dg-button.success:active { background: var(--color-success-pressed); }
Button.warning, .dg-button.warning { background: var(--color-warning); color: var(--color-on-warning); }
Button.warning:hover, .dg-button.warning:hover { background: var(--color-warning-hover); }
Button.warning:active, .dg-button.warning:active { background: var(--color-warning-pressed); }
Button.danger, .dg-button.danger { background: var(--color-danger); color: var(--color-on-danger); }
Button.danger:hover, .dg-button.danger:hover { background: var(--color-danger-hover); }
Button.danger:active, .dg-button.danger:active { background: var(--color-danger-pressed); }
Button.info, .dg-button.info { background: var(--color-info); color: var(--color-on-info); }
Button.info:hover, .dg-button.info:hover { background: var(--color-info-hover); }
Button.info:active, .dg-button.info:active { background: var(--color-info-pressed); }
Button:focus-visible, .dg-button:focus-visible, Button.toggle:focus-visible, .dg-button.toggle:focus-visible { box-shadow: 0 0 0 2px var(--color-focus-ring); }
Button:disabled, .dg-button:disabled, Button.toggle:disabled, .dg-button.toggle:disabled { background: var(--color-disabled);
         color: var(--color-on-disabled); }

/* ---- Checkbox ---- */
Checkbox, .dg-checkbox { background: var(--color-control); border: var(--size-border-width) solid var(--color-border-strong);
           border-radius: var(--radius-sm); }
Checkbox:hover, .dg-checkbox:hover { border-color: var(--color-primary); }
Checkbox:active, .dg-checkbox:active { border-color: var(--color-primary-pressed); }
Checkbox:checked, .dg-checkbox:checked { background: var(--color-primary); border-color: var(--color-primary); }
Checkbox:focus-visible, .dg-checkbox:focus-visible { border-color: var(--color-focus-ring); }
Checkbox:disabled, .dg-checkbox:disabled { background: var(--color-disabled); border-color: var(--color-disabled); }
Checkbox .indicator, .dg-checkbox .indicator { color: transparent; font-size: 12px; border-radius: 3px; }
Checkbox .indicator:checked, .dg-checkbox .indicator:checked { color: var(--color-on-primary); }
Checkbox .indicator:disabled, .dg-checkbox .indicator:disabled { color: var(--color-on-disabled); }

.dg-checkbox .indicator { color: transparent; font-size: 12px; }
.dg-checkbox .indicator.checked { color: var(--color-on-primary); }
.dg-checkbox .indicator.checked:disabled { color: var(--color-on-disabled); }

/* ---- JS helpers: radio / switch / progress ---- */
.dg-radio { background: var(--color-control); border: var(--size-border-width) solid var(--color-border-strong);
            border-radius: 100px; }
.dg-radio:hover { border-color: var(--color-primary); }
.dg-radio:checked { border-color: var(--color-primary); }
.dg-radio:focus-visible { border-color: var(--color-focus-ring); }
.dg-radio:disabled { background: var(--color-disabled); border-color: var(--color-disabled); }
.dg-radio .dot { width: 8px; height: 8px; border-radius: 100px; background: transparent; }
.dg-radio .dot.checked { background: var(--color-primary); }

.dg-switch { background: var(--color-control); border: var(--size-border-width) solid var(--color-border-strong);
             border-radius: 100px; padding: 0 3px; }
.dg-switch:hover { border-color: var(--color-primary); }
.dg-switch:checked { background: var(--color-primary); border-color: var(--color-primary); }
.dg-switch:focus-visible { box-shadow: 0 0 0 2px var(--color-focus-ring); }
.dg-switch:disabled { background: var(--color-disabled); border-color: var(--color-disabled); }
.dg-switch .thumb { width: 12px; height: 12px; border-radius: 100px; background: var(--color-on-surface);
                    margin-left: 0; }
.dg-switch .thumb.checked { background: var(--color-on-primary); margin-left: 20px; }

Progress .track, .dg-progress .track { background: var(--color-border); border-radius: 100px; }
Progress .fill, .dg-progress .fill { background: var(--color-primary); border-radius: 100px; }

/* ---- Slider ---- */
Slider .track { background: var(--color-border-strong); border-radius: 100px; }
Slider .fill  { background: var(--color-primary); border-radius: 100px; }
Slider .thumb { background: var(--color-primary); border-radius: 100px;
                border: 4px solid var(--color-control); }
/* Composed parts mirror their owner's state, so a part's own pseudo works. */
Slider .thumb:hover  { background: var(--color-primary-hover); }
Slider .thumb:active { background: var(--color-primary-pressed); }
Slider .thumb:focus-visible  { border-color: var(--color-focus-ring); }
Slider .track:disabled { background: var(--color-disabled); }
Slider .fill:disabled  { background: var(--color-on-disabled); }
Slider .thumb:disabled { background: var(--color-on-disabled); }

/* ---- Scrollbars (scroll view + lazy list): overlay parts, `.scrollbar` is the
   track and `.thumb` the draggable pill; both follow their own :hover/:active ---- */
.scrollbar { background: var(--color-scrollbar-track); border-radius: 100px; }
.scrollbar .thumb { background: var(--color-scrollbar-thumb); border-radius: 100px;
                    border: 2px solid var(--color-scrollbar-track); }
.scrollbar .thumb:hover  { background: var(--color-scrollbar-thumb-hover); border-width: 1px; }
.scrollbar .thumb:active { background: var(--color-scrollbar-thumb-pressed); border-width: 1px; }
.scrollbar:disabled { background: var(--color-disabled); }
.scrollbar .thumb:disabled { background: var(--color-on-disabled); border-color: var(--color-disabled); }

/* ---- Text editors: box + parts (.content .selection .underline .placeholder .caret) ---- */
TextField, TextArea { background: var(--color-control); color: var(--color-on-surface);
                      border: var(--size-border-width) solid var(--color-border-strong);
                      border-radius: var(--radius-control); }
TextArea { border-radius: var(--radius-md); }
TextField:hover, TextArea:hover { background: var(--color-hover); }
TextField:focus, TextArea:focus { background: var(--color-control); border-color: var(--color-primary); }
TextField:disabled, TextArea:disabled { background: var(--color-disabled); border-color: var(--color-disabled);
                                        color: var(--color-on-disabled); }
TextField .selection, TextArea .selection { background: var(--color-text-selection); }
TextField .underline, TextArea .underline { background: var(--color-on-surface); }
TextField .caret, TextArea .caret { background: var(--color-primary); }
TextField .placeholder, TextArea .placeholder { color: var(--color-on-surface-muted); }
TextField .content:disabled, TextArea .content:disabled { color: var(--color-on-disabled); }

/* ---- Table parts (.header .cell .row .resizer) ---- */
.header { background-color: var(--color-surface-alt); }
.header .cell { color: var(--color-on-surface); font-weight: 600; }
.header .cell.sortable:hover { background-color: var(--color-hover); }
.header .cell.sortable:active { background-color: var(--color-pressed); }
.resizer { background-color: var(--color-border-strong); }
.resizer:hover, .resizer:active { background-color: var(--color-primary); }
.resizer.fixed { background-color: transparent; }
/* a table row's cell boxes are transparent so the row's hover/selected fill shows through */
.row > Box { background-color: transparent; }
.row:hover { background-color: var(--color-hover); }
.row:selected { background-color: var(--color-selected); }
.grid-cell:hover { background-color: var(--color-hover); }
.grid-cell.selected { background-color: var(--color-selected); }
.chevron { color: var(--color-on-surface); font-size: 12px; text-align: center; }

/* ---- JS-composed rows / tabs: 100 ms hover fade ---- */
.row, .tab { transition: background 100ms ease; }
)CSS";

class WindowStyleHost final : public dg::style::Host {
 public:
  explicit WindowStyleHost(WinState& window) : window_(window) {}

  [[nodiscard]] dg::NodeId parent(dg::NodeId id) const override {
    return window_.tree.render().parent(id);
  }
  [[nodiscard]] std::vector<dg::NodeId> children(dg::NodeId id) const override {
    return window_.tree.render().children(id);
  }
  [[nodiscard]] bool alive(dg::NodeId id) const override {
    return window_.tree.render().is_valid(id);
  }
  [[nodiscard]] bool owns_state(dg::NodeId id) const override {
    const NodeRecord* record = record_of(window_, id);
    return record != nullptr &&
           (record->behaviours & (kBehaviourPressable | kBehaviourDraggable | kBehaviourFocusable)) != 0;
  }
  [[nodiscard]] bool disabled(dg::NodeId id) const override {
    return dg::is_disabled(window_.tree.render(), id);
  }
  [[nodiscard]] std::optional<dg::Color> token_color(std::uint16_t token) const override {
    const auto [theme, variant] = theme_for(window_.app);
    return theme != nullptr ? theme->color_value(static_cast<dg_token_id>(token), variant)
                            : std::nullopt;
  }
  [[nodiscard]] std::optional<std::string> token_text(std::uint16_t token) const override {
    const auto [theme, variant] = theme_for(window_.app);
    (void)variant;
    return theme != nullptr ? theme->string_value(static_cast<dg_token_id>(token)) : std::nullopt;
  }
  [[nodiscard]] std::optional<int> token_int(std::uint16_t token) const override {
    const auto [theme, variant] = theme_for(window_.app);
    // A theme that leaves a token unset gets the same fallback the control
    // metrics always had (dg::ControlStyle's defaults).
    if (theme != nullptr) {
      if (const std::optional<int> v = theme->int_value(static_cast<dg_token_id>(token))) {
        return v;
      }
    }
    const dg::ControlStyle d;
    switch (token) {
      case DG_TOKEN_SIZE_BORDER_WIDTH: return d.border_width;
      case DG_TOKEN_RADIUS_MD: return d.radius;
      case DG_TOKEN_RADIUS_SM: return 4;
      case DG_TOKEN_RADIUS_CONTROL: return d.radius_control;
      case DG_TOKEN_SIZE_FONT: return static_cast<int>(d.font_size);
      case DG_TOKEN_SIZE_FOCUS_WIDTH: return d.focus_width;
      default: return std::nullopt;
    }
  }
  void write(dg::NodeId id, const dg::style::Resolved& value) override {
    using Kind = dg::style::Decl::Kind;
    if ((value.prop == DG_PROP_WIDTH || value.prop == DG_PROP_HEIGHT) &&
        components::slider_part_write(window_, id, value.prop, value.value)) {
      return;  // a slider's track / thumb size: laid out by the slider
    }
    if (is_frame_prop(value.prop)) {
      if (const NodeRecord* record = record_of(window_, id);
          record != nullptr && record->frame_part.has_value()) {
        id = *record->frame_part;
      }
    }
    if (value.kind == Kind::kShadow && value.extra != nullptr) {
      if (value.extra->shadow_none) {
        dg::NodeStyle style = window_.tree.render().style(id);
        style.shadow.reset();
        window_.tree.render().set_style(id, style);
      } else {
        (void)dg::set_shadow(window_.tree, id, value.prop, value.extra->shadow);
      }
    } else if (value.kind == Kind::kGradient && value.extra != nullptr) {
      if (value.extra->gradient_none) {
        dg::NodeStyle style = window_.tree.render().style(id);
        style.background_gradient.reset();
        window_.tree.render().set_style(id, style);
      } else {
        (void)dg::set_gradient(window_.tree, id, value.prop, value.extra->gradient);
      }
    } else if (value.prop == dg::style::kTransitionProp) {
      declare_transitions(id, value.extra != nullptr ? value.extra->text : std::string());
    } else if (value.kind == Kind::kText && value.extra != nullptr) {
      (void)dg::set_text(window_.tree, id, value.prop, value.extra->text);
    } else if (window_.animation.has_transition(id, value.prop)) {
      // A declared `transition` interpolates the write (state change or sheet
      // re-resolve); an inline write goes through Window::set_prop, which
      // retargets/cancels the same way.
      (void)transition_write(window_, id, value.prop, value.value);
    } else {
      // A rule's flex-direction on a plain (leaf) BOX makes it a container, like
      // the inline write path does (Window::set_prop).
      if (value.prop == DG_PROP_DIRECTION) {
        const NodeRecord* record = record_of(window_, id);
        dg::BoxStyle box = window_.tree.box(id);
        if (record != nullptr && record->kind == NodeKind::kBox &&
            box.kind == dg::LayoutKind::kLeaf && box.scroll_axis == dg::ScrollAxis::kNone) {
          box.kind = dg::LayoutKind::kColumn;
          window_.tree.set_box(id, box);
        }
      }
      (void)dg::set_prop(window_.tree, id, value.prop, value.value);
    }
  }

 private:
  // `prop:ms:curve;...`; the old declaration is dropped first.
  void declare_transitions(dg::NodeId id, const std::string& text) {
    for (const std::uint16_t prop : kTransitionable) {
      window_.animation.clear_transition(id, prop);
    }
    std::size_t at = 0;
    while (at < text.size()) {
      const std::size_t end = text.find(';', at);
      const std::string item = text.substr(at, end == std::string::npos ? end : end - at);
      at = end == std::string::npos ? text.size() : end + 1;
      int prop = 0;
      int ms = 0;
      int curve = 0;
      if (std::sscanf(item.c_str(), "%d:%d:%d", &prop, &ms, &curve) == 3 && ms > 0) {
        window_.animation.set_transition(id, static_cast<std::uint16_t>(prop), ms,
                                         static_cast<dg_curve_id>(curve));
      }
    }
  }
  static constexpr std::uint16_t kTransitionable[] = {
      DG_PROP_BACKGROUND_COLOR, DG_PROP_TEXT_COLOR, DG_PROP_BORDER_COLOR, DG_PROP_IMAGE_TINT, DG_PROP_OPACITY,
      DG_PROP_WIDTH, DG_PROP_HEIGHT, DG_PROP_GAP, DG_PROP_FONT_SIZE,
      DG_PROP_PADDING_T, DG_PROP_PADDING_R, DG_PROP_PADDING_B, DG_PROP_PADDING_L,
      DG_PROP_MARGIN_T, DG_PROP_MARGIN_R, DG_PROP_MARGIN_B, DG_PROP_MARGIN_L,
      DG_PROP_BORDER_WIDTH_T, DG_PROP_BORDER_WIDTH_R, DG_PROP_BORDER_WIDTH_B, DG_PROP_BORDER_WIDTH_L,
      DG_PROP_BORDER_RADIUS_TL, DG_PROP_BORDER_RADIUS_TR, DG_PROP_BORDER_RADIUS_BR,
      DG_PROP_BORDER_RADIUS_BL};

  WinState& window_;
};

}  // namespace

std::string_view default_stylesheet() { return kDefaultSheet; }

void style_init(WinState& window) {
  window.style_host = std::make_unique<WindowStyleHost>(window);
  window.style = std::make_unique<dg::style::Engine>(window.style_host.get());
  std::string error;
  (void)window.style->load(kDefaultSheet, &error, dg::style::kLayerDefault, "default-stylesheet");
  // Layers make the result independent of load order.
  for (const auto& [layer, sheet] : window.app.stylesheets) {
    (void)window.style->load(sheet, nullptr, layer);
  }
}

void style_register(WinState& window, dg::NodeId id, std::string_view type) {
  if (window.style != nullptr) {
    window.style->register_node(id, type);
  }
}

void style_part(WinState& window, dg::NodeId id, std::string_view cls) {
  style_register(window, id, "Part");
  window.style->add_class(id, cls);
}

void style_restyle_all(WinState& window, bool rematch) {
  if (window.style != nullptr) {
    window.style->restyle_all(dg::LayoutTree::root(), rematch);
  }
}

void style_flush(WinState& window) {
  if (window.style != nullptr && window.style->pending()) {
    window.style->flush();
  }
}

void style_pointer_change(WinState& window, const dg::InteractionChange& change) {
  if (window.style == nullptr) {
    return;
  }
  const std::optional<dg::NodeId> touched[] = {change.left, change.entered, change.pressed,
                                               change.released, change.clicked};
  for (const std::optional<dg::NodeId>& id : touched) {
    if (!id.has_value() || !window.tree.render().is_valid(*id)) {
      continue;
    }
    const dg::PointerState s = window.interaction.state_of(*id);
    window.style->set_state(*id, dg::style::kHover, s.hovered);
    window.style->set_state(*id, dg::style::kActive, s.pressed);
  }
}

void style_focus_change(WinState& window, const dg::FocusChange& change) {
  if (window.style == nullptr) {
    return;
  }
  if (change.blurred.has_value() && window.tree.render().is_valid(*change.blurred)) {
    window.style->set_state(*change.blurred, dg::style::kFocus, false);
    window.style->set_state(*change.blurred, dg::style::kFocusVisible, false);
  }
  if (change.focused.has_value()) {
    window.style->set_state(*change.focused, dg::style::kFocus, true);
    window.style->set_state(*change.focused, dg::style::kFocusVisible,
                            !window.focus_by_pointer);
  }
}

void style_disabled_changed(WinState& window, dg::NodeId node) {
  if (window.style != nullptr) {
    window.style->invalidate_subtree(node);
  }
}

void behaviours_attach(WinState& window, NodeRecord& record, std::uint8_t mask) {
  record.behaviours = static_cast<std::uint8_t>(record.behaviours | mask);
  if ((mask & kBehaviourToggle) != 0) {
    record.behaviours = static_cast<std::uint8_t>(record.behaviours | kBehaviourPressable);
  }
  if ((mask & (kBehaviourPressable | kBehaviourToggle | kBehaviourSelectable |
               kBehaviourFocusable)) != 0) {
    dg::Widget widget = window.widgets.has(record.id) ? window.widgets.at(record.id) : dg::Widget{};
    if (!window.widgets.has(record.id)) {
      widget.kind = dg::WidgetKind::kControl;
    }
    widget.styled = true;
    widget.toggles = (record.behaviours & kBehaviourToggle) != 0;
    if ((mask & kBehaviourFocusable) != 0) {
      widget.focusable = true;
    }
    window.widgets.attach(record.id, widget);
  }
}

void behaviour_set_checked(WinState& window, dg::NodeId id, bool checked) {
  if (window.style != nullptr) {
    window.style->set_state(id, dg::style::kChecked, checked);
  }
}

bool behaviour_click(WinState& window, dg::NodeId clicked) {
  if (!window.widgets.has(clicked)) {
    return false;
  }
  const dg::Widget& widget = window.widgets.at(clicked);
  if (widget.kind != dg::WidgetKind::kControl) {
    return false;
  }
  if (const NodeRecord* rec = record_of(window, clicked);
      rec != nullptr && (rec->behaviours & kBehaviourSelectable) != 0 && window.style != nullptr) {
    const dg::RenderTree& tree = window.tree.render();
    const dg::NodeId parent = tree.parent(clicked);
    for (const dg::NodeId sib : tree.children(parent)) {
      window.style->set_state(sib, dg::style::kSelected, sib == clicked);
    }
  }
  if (!widget.toggles) {
    return false;
  }
  (void)window.widgets.toggle(clicked);
  behaviour_set_checked(window, clicked, window.widgets.is_checked(clicked));
  return true;
}

}  // namespace dg::app_detail
