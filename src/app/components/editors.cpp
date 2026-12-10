// NodeKind::kTextField and kTextArea: default boxes, the composed editing
// children, re-colouring on a theme change, and committed-text insertion.
// Their keys are handled by keys.cpp, their pointer presses by pointer.cpp.

#include <algorithm>
#include <cmath>
#include <optional>
#include <string>
#include <vector>

#include "app/components/components.h"
#include "app/components/editors.h"
#include "app/internal.h"
#include "app/style_layer.h"
#include "drawgui/anim/clock.h"

namespace dg::app_detail {
namespace {

constexpr int kTextFieldWidth = 260;

// NodeKind::kTextArea: the text field's palette and font size above,
// reused verbatim so the two editors look like one family; only the box is
// larger. `kTextAreaHighlightPool` bounds how many selected lines can show
// at once (WidgetSet's pool contract) - comfortably more than the default
// box holds, with room for a host that enlarges it.
constexpr int kTextAreaWidth = 320;
constexpr int kTextAreaHeight = 160;
constexpr int kTextAreaHighlightPool = 64;
constexpr int kTextAreaUnderlinePool = 4;

}  // namespace

EditorPalette editor_palette_for(const AppState& app) {
  // Metrics only: every colour / border / radius of the editors is the default
  // stylesheet's (TextField / TextArea / .caret / .selection / .placeholder ...).
  const auto [theme, variant] = theme_for(app);
  (void)variant;
  EditorPalette palette;
  if (theme == nullptr) {
    return palette;
  }
  const auto metric = [&](dg_token_id id, int fallback) {
    return theme->int_value(id).value_or(fallback);
  };
  palette.height = metric(DG_TOKEN_SIZE_CONTROL_HEIGHT, palette.height);
  palette.inset = metric(DG_TOKEN_SPACE_CONTROL_X, palette.inset);
  palette.font_size = static_cast<float>(metric(DG_TOKEN_SIZE_FONT, 14));
  return palette;
}

// A theme switch: the style engine re-resolves the editors' colours (style_restyle_all);
// only the placeholder text needs re-syncing here.
void restyle_editors(WinState& window) {
  for (const NodeRecord* record : records_in_order(window)) {
    if (is_editor_kind(record->kind) && window.widgets.has(record->id)) {
      sync_placeholder(window, *record);
    }
  }
}

namespace {

// A prefix / suffix icon node: icon only, painted in the muted text colour so it
// follows the theme.
dg::NodeId make_icon_node(WinState& window, dg::NodeId parent) {
  dg::BoxStyle box;
  box.kind = dg::LayoutKind::kLeaf;
  box.width = 1;
  box.height = 1;
  return window.tree.add_child(parent, box, dg::NodeStyle{});
}

void style_icon_node(WinState& window, dg::NodeId node, dg::ImageId icon, bool disabled) {
  const dg::ControlStyle cs = components::control_style(window.app);
  dg::RenderTree& tree = window.tree.render();
  dg::NodeStyle style = tree.style(node);
  style.icon.source = icon;
  style.icon.size = icon.is_valid() ? cs.icon : 0;
  style.icon.gap = 0;
  style.text.color = disabled ? cs.on_disabled : cs.muted;
  style.text.size = cs.font_size;
  if (!(style.icon == tree.style(node).icon) || !(style.text.color == tree.style(node).text.color)) {
    tree.set_style(node, style);
  }
}

}  // namespace

void apply_editor_icons(WinState& window, NodeRecord& record) {
  if (record.kind != NodeKind::kTextField || !window.widgets.has(record.id)) {
    return;
  }
  const dg::ControlStyle cs = components::control_style(window.app);
  if (record.icon.is_valid() && !record.icon_node.has_value()) {
    record.icon_node = make_icon_node(window, record.id);
  }
  if (record.suffix_icon.is_valid() && !record.suffix_node.has_value()) {
    record.suffix_node = make_icon_node(window, record.id);
  }
  const int extra = (record.icon.is_valid() || record.suffix_icon.is_valid())
                        ? cs.icon + cs.icon_gap
                        : 0;
  dg::Widget widget = window.widgets.at(record.id);
  widget.text_inset += extra - record.icon_extra;
  record.icon_extra = extra;
  window.widgets.attach(record.id, widget);
  refresh_editor_text(window, record);
  window.relaid = true;
}

void place_editor_icons(WinState& window, NodeRecord& record) {
  if (record.kind != NodeKind::kTextField) {
    return;
  }
  dg::RenderTree& tree = window.tree.render();
  const dg::PixelRect bounds = tree.local_bounds(record.id);
  const dg::ControlStyle cs = components::control_style(window.app);
  const int base = window.widgets.at(record.id).text_inset - record.icon_extra;
  const bool disabled = dg::is_disabled(tree, record.id);
  const auto place = [&](const std::optional<dg::NodeId>& made, dg::ImageId icon, bool left) {
    if (!made.has_value() || !tree.is_valid(*made)) {
      return;
    }
    const dg::NodeId node = *made;
    style_icon_node(window, node, icon, disabled);
    const int size = icon.is_valid() ? cs.icon : 0;
    const dg::PixelRect want{left ? base : bounds.width - base - size, (bounds.height - size) / 2,
                             size, size};
    if (tree.local_bounds(node) != want) {
      tree.set_local_bounds(node, want);
    }
  };
  place(record.icon_node, record.icon, true);
  place(record.suffix_node, record.suffix_icon, false);
}

void sync_placeholder(WinState& window, const NodeRecord& record) {
  if (!window.widgets.has(record.id) || record.placeholder == dg::RenderTree::root() ||
      !window.tree.render().is_valid(record.placeholder)) {
    return;
  }
  dg::RenderTree& tree = window.tree.render();
  const dg::Widget& widget = window.widgets.at(record.id);
  const dg::TextEditState* edit = window.widgets.editor_state(record.id);
  const bool show = !record.placeholder_text.empty() && edit != nullptr && edit->text.empty() &&
                    !edit->composing;
  const dg::TextStyle& content = tree.style(widget.content).text;
  dg::TextStyle text = tree.style(record.placeholder).text;
  text.text = show ? record.placeholder_text : std::string();
  text.font = content.font;
  text.size = content.size;
  text.align = dg::TextAlign::kLeft;
  text.wrap = record.kind == NodeKind::kTextArea;
  tree.set_text(record.placeholder, text);
  const dg::PixelRect field = tree.local_bounds(record.id);
  const int inset = std::max(0, std::min(widget.text_inset, field.width / 2));
  const int top = record.kind == NodeKind::kTextArea ? inset : 0;
  const dg::PixelRect placed{inset, top, std::max(1, field.width - (2 * inset)),
                             std::max(1, field.height - (2 * top))};
  if (tree.local_bounds(record.placeholder) != placed) {
    tree.set_local_bounds(record.placeholder, placed);
  }
}

dg::Status set_editor_padding(WinState& window, const NodeRecord& record,
                              const dg::PropValue& value) {
  if (value.type() != dg::PropType::k_float) {
    return dg::Status::kTypeMismatch;
  }
  const float number = value.scalar();
  constexpr float kMaxInset = 1 << 16;
  if (!std::isfinite(number) || number < 0.0F || number > kMaxInset) {
    return dg::Status::kValueOutOfRange;
  }
  dg::Widget updated = window.widgets.at(record.id);
  updated.text_inset = static_cast<int>(std::lround(number));
  window.widgets.attach(record.id, updated);
  refresh_editor_text(window, record);
  sync_placeholder(window, record);
  window.relaid = true;
  return dg::Status::kOk;
}

bool insert_into_editor(WinState& window, dg::NodeId editor, const std::string& text) {
  AppState& app = window.app;
  if (!app.fonts.has_value()) {
    return false;
  }
  window.widgets.set_edit_time(dg::steady_anim_time());
  const bool changed =
      window.widgets.editor_insert(window.tree.render(), *app.fonts, editor, text);
  follow_caret(window, editor); // self-guards: both editor kinds have a caret rect
  return changed;
}

// After a text property reached an editor's content node: re-derive the
// editor's display (caret position, truncation, wrapping).
void refresh_editor_text(WinState& window, const NodeRecord& record) {
  AppState& app = window.app;
  if (!app.fonts.has_value()) {
    return;
  }
  dg::RenderTree& tree = window.tree.render();
  const bool focused = window.focus.current() == record.id;
  if (record.kind == NodeKind::kTextArea) {
    window.widgets.text_area_set_focus(tree, *app.fonts, record.id, focused);
  } else {
    window.widgets.text_field_set_focus(tree, *app.fonts, record.id, focused);
  }
}

namespace components {

void editor_defaults(const AppState& app, NodeKind kind, dg::BoxStyle& box,
                     dg::NodeStyle& style) {
  if (kind == NodeKind::kTextField) {
    // examples/12_text_input/text_field_scene.cpp's add_field() box, copied
    // unchanged - starts unfocused (field_style(false)).
    box.width = kTextFieldWidth;
    box.height = editor_palette_for(app).height;
  } else {
    box.width = kTextAreaWidth;
    box.height = kTextAreaHeight;
    // ABI 0.43: the wrapped text keeps clear of the overlay scrollbar's strip (DG_PROP_SCROLLBAR_GUTTER).
    box.scrollbar_gutter = true;
    style.scrollbar_gutter = true;
  }
  style.overflow = dg::Overflow::kClip;  // colours/border/radius: the default stylesheet
}

namespace {

// A composed part painted by the style engine (`.caret`, `.selection`, `.placeholder`, ...).
void editor_part(WinState& window, dg::NodeId node, const char* cls) {
  dg::Widget part;
  part.styled = true;
  window.widgets.attach(node, part);
  style_part(window, node, cls);
}

}  // namespace

void compose_editor(WinState& window, NodeRecord& record) {
  AppState& app = window.app;
  const dg::NodeId new_id = record.id;
  const EditorPalette editor = editor_palette_for(app);
  dg::BoxStyle placeholder;
  placeholder.kind = dg::LayoutKind::kLeaf;
  placeholder.width = 1;
  placeholder.height = 1;
  dg::NodeStyle content_style;
  content_style.text.font = app.default_font;
  content_style.text.size = editor.font_size;
  content_style.text.align = dg::TextAlign::kLeft;

  if (record.kind == NodeKind::kTextField) {
    // Caller-invisible children in paint order (selection highlight, composition
    // underline, text content, placeholder, caret - background before foreground).
    // Their colours are the default stylesheet's parts, not hard-coded here.
    const dg::NodeId highlight = window.tree.add_child(new_id, placeholder, dg::NodeStyle{});
    const dg::NodeId underline = window.tree.add_child(new_id, placeholder, dg::NodeStyle{});
    const dg::NodeId content = window.tree.add_child(new_id, placeholder, content_style);
    record.placeholder = window.tree.add_child(new_id, placeholder, dg::NodeStyle{});
    const dg::NodeId caret = window.tree.add_child(new_id, placeholder, dg::NodeStyle{});

    dg::Widget widget;
    widget.kind = dg::WidgetKind::kTextField;
    widget.styled = true;  // box fill/border: `TextField` / `:hover` / `:focus` / `:disabled`
    widget.content = content;
    widget.caret = caret;
    widget.selection_highlight = highlight;
    widget.composition_underline = underline;
    widget.text_inset = editor.inset;
    window.widgets.attach(new_id, widget);
    editor_part(window, highlight, "selection");
    editor_part(window, underline, "underline");
    editor_part(window, content, "content");
    editor_part(window, record.placeholder, "placeholder");
    editor_part(window, caret, "caret");
    if (app.fonts.has_value()) {
      window.widgets.text_field_set_focus(window.tree.render(), *app.fonts, new_id, false);
    }
    return;
  }
  // The text field's recipe, multi-line: a selection LAYER holding a pool of highlight
  // nodes (one per visible selected line), an underline pool, the wrapping content, the
  // placeholder, the caret, and the shared overlay scrollbars added last (they paint and
  // hit-test on top).
  dg::Widget widget;
  widget.kind = dg::WidgetKind::kTextArea;
  widget.styled = true;
  widget.text_inset = editor.inset;

  widget.selection_layer = window.tree.add_child(new_id, placeholder, dg::NodeStyle{});
  for (int i = 0; i < kTextAreaHighlightPool; ++i) {
    widget.highlight_pool.push_back(
        window.tree.add_child(widget.selection_layer, placeholder, dg::NodeStyle{}));
  }
  for (int i = 0; i < kTextAreaUnderlinePool; ++i) {
    widget.underline_pool.push_back(window.tree.add_child(new_id, placeholder, dg::NodeStyle{}));
  }
  content_style.text.wrap = true;
  content_style.text.verbatim = true;
  widget.content = window.tree.add_child(new_id, placeholder, content_style);
  record.placeholder = window.tree.add_child(new_id, placeholder, dg::NodeStyle{});
  widget.caret = window.tree.add_child(new_id, placeholder, dg::NodeStyle{});

  window.widgets.attach(new_id, widget);
  for (const dg::NodeId n : widget.highlight_pool) editor_part(window, n, "selection");
  for (const dg::NodeId n : widget.underline_pool) editor_part(window, n, "underline");
  editor_part(window, widget.content, "content");
  editor_part(window, record.placeholder, "placeholder");
  editor_part(window, widget.caret, "caret");
  components::compose_overlay_scrollbars(window, new_id, /*both=*/false);
  // Before the first layout the area's bounds are still zero; a refresh
  // after every layout (resync_widgets()) puts the children right.
  if (app.fonts.has_value()) {
    window.widgets.text_area_set_focus(window.tree.render(), *app.fonts, new_id, false);
  }
}

}  // namespace components
}  // namespace dg::app_detail
