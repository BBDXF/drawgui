// dg::Window: node records, creation (the one place a node's default box and
// composed children are chosen), removal, property routing, and the thin
// forwards to the OS window.

#include <algorithm>
#include <cmath>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

#include "app/components/components.h"
#include "app/internal.h"
#include "app/style_layer.h"
#include "drawgui/render/node_lifecycle.h"
#include "drawgui/theme/theme_bindings.h"

namespace dg::app_detail {

NodeRecord* record_of(WinState& window, dg::NodeId id) {
  const auto found = window.records.find(id);
  return found == window.records.end() ? nullptr : &found->second;
}

const NodeRecord* record_of(const WinState& window, dg::NodeId id) {
  const auto found = window.records.find(id);
  return found == window.records.end() ? nullptr : &found->second;
}

std::vector<NodeRecord*> records_in_order(WinState& window) {
  std::vector<NodeRecord*> out;
  out.reserve(window.order.size());
  for (const dg::NodeId id : window.order) {
    out.push_back(&window.records.at(id));
  }
  return out;
}

// -- ABI 0.47: GL image bookkeeping (see internal.h's declarations) -------------

void drop_gl_image(WinState& window, dg::NodeId node) {
  const auto it = window.gl_images.find(node);
  if (it == window.gl_images.end()) {
    return;
  }
  std::function<void()> release = std::move(it->second.release);
  window.gl_images.erase(it);
  if (release) {
    release();
  }
}

void blank_gl_images(WinState& window) {
  if (window.gl_images.empty()) {
    return;
  }
  RenderTree& tree = window.tree.render();
  for (auto& [node, gl] : window.gl_images) {
    if (record_of(window, node) != nullptr) {
      // Blank: the renderer the texture was wrapped against is gone (or on
      // its way out), so the node paints its placeholder until the caller
      // pushes a frame the current backend can present. The catalog entry's
      // reference belongs to the ABI slot and is released by the caller's
      // next set call, not here.
      ImageStyle style = tree.style(node).image;
      style.source = ImageId{};
      tree.set_image(node, style);
    }
    if (gl.release) {
      gl.release();
    }
  }
  window.gl_images.clear();
}

std::optional<dg::NodeId> exact_node(const WinState& window, dg::NodeId id) {
  return window.records.contains(id) ? std::optional<dg::NodeId>(id) : std::nullopt;
}

std::optional<dg::NodeId> nearest_node(const WinState& window, dg::NodeId id) {
  const dg::RenderTree& tree = window.tree.render();
  dg::NodeId current = id;
  while (true) {
    if (window.records.contains(current)) {
      return current;
    }
    const dg::NodeId parent = tree.parent(current);
    if (parent == current) {
      return std::nullopt;
    }
    current = parent;
  }
}

void emit(AppState& app, const dg::Event& event) {
  app.pending_events.push_back(event);
}

dg::Status to_status(dg::PropStatus status) {
  switch (status) {
    case dg::PropStatus::kApplied:
      return dg::Status::kOk;
    case dg::PropStatus::kUnknownId:
      return dg::Status::kUnknownId;
    case dg::PropStatus::kTypeMismatch:
      return dg::Status::kTypeMismatch;
    case dg::PropStatus::kValueOutOfRange:
      return dg::Status::kValueOutOfRange;
    case dg::PropStatus::kNotApplicable:
      return dg::Status::kNotApplicable;
    case dg::PropStatus::kUnsupported:
      return dg::Status::kUnsupported;
  }
  return dg::Status::kUnsupported;
}

bool is_text_editor(const WinState& window, dg::NodeId id) {
  return window.widgets.has(id) && dg::is_editable_text(window.widgets.at(id).kind);
}

bool is_text_area(const WinState& window, dg::NodeId id) {
  return window.widgets.has(id) && window.widgets.at(id).kind == dg::WidgetKind::kTextArea;
}

// The one place a node comes into existence - shared by the parentless
// create() (parent_id == the tree's own structural root), a create() under
// a live node, and tabs_add()'s panels. Defaults are chosen by kind because
// a property write needs a real LayoutTree&/NodeId - so a node needs a sane
// box the instant it is added, not an invisible 0x0 one waiting for a
// property write.
const char* kind_name(NodeKind kind) {
  switch (kind) {
    case NodeKind::kBox: return "Box";
    case NodeKind::kButton: return "Button";
    case NodeKind::kLabel: return "Label";
    case NodeKind::kCheckbox: return "Checkbox";
    case NodeKind::kTextField: return "TextField";
    case NodeKind::kTextArea: return "TextArea";
    case NodeKind::kScrollView: return "ScrollView";
    case NodeKind::kList: return "List";
    case NodeKind::kImage: return "Image";
    case NodeKind::kDropdown: return "Dropdown";
    case NodeKind::kProgress: return "Progress";
    case NodeKind::kTabs: return "Tabs";
    case NodeKind::kTree: return "Tree";
    case NodeKind::kTable: return "Table";
    case NodeKind::kSlider: return "Slider";
    case NodeKind::kRadio: return "Radio";
    case NodeKind::kMenuBar: return "MenuBar";
  }
  return "Box";
}

dg::NodeId attach_new(WinState& window, NodeKind kind, dg::NodeId parent_id) {
  dg::BoxStyle box;
  dg::NodeStyle style;
  components::defaults(window, kind, box, style);
  if (kind == NodeKind::kImage && window.tree.box(parent_id).kind == dg::LayoutKind::kStack) {
    // An image in a stack is an unsized child like any other: it fills the stack (not its 64x64 default).
    box.width.reset();
    box.height.reset();
  }
  const dg::NodeId new_id = window.tree.add_child(parent_id, box, style);
  NodeRecord& record = window.records[new_id];
  record.kind = kind;
  record.id = new_id;
  window.order.push_back(new_id);
  components::compose(window, record);
  style_register(window, new_id, kind_name(kind));
  return new_id;
}

bool is_frame_prop(std::uint16_t prop_id) {
  switch (prop_id) {
    case DG_PROP_BORDER_WIDTH_L: case DG_PROP_BORDER_WIDTH_T: case DG_PROP_BORDER_WIDTH_R:
    case DG_PROP_BORDER_WIDTH_B: case DG_PROP_BORDER_COLOR: case DG_PROP_BORDER_RADIUS_TL:
    case DG_PROP_BORDER_RADIUS_TR: case DG_PROP_BORDER_RADIUS_BR: case DG_PROP_BORDER_RADIUS_BL:
      return true;
    default:
      return false;
  }
}

namespace {

// NodeKind::kScrollView forwards these to its content node.
bool is_container_prop(std::uint16_t prop_id) {
  return prop_id == DG_PROP_DIRECTION || prop_id == DG_PROP_JUSTIFY ||
         prop_id == DG_PROP_ALIGN || prop_id == DG_PROP_GAP || prop_id == DG_PROP_MAIN_SIZE ||
         prop_id == DG_PROP_RUN_GAP || prop_id == DG_PROP_ALIGN_CONTENT ||
         prop_id == DG_PROP_WRAP;
}

// The text editors forward these to their composed content node.
bool is_text_prop(std::uint16_t prop_id) {
  return prop_id == DG_PROP_FONT_SIZE || prop_id == DG_PROP_TEXT_ALIGN ||
         prop_id == DG_PROP_TEXT_COLOR || prop_id == DG_PROP_FONT_WEIGHT ||
         prop_id == DG_PROP_FONT_FAMILY;
}

// Which node a property write on `record` lands on.
dg::NodeId prop_target(const NodeRecord& record, const WinState& window,
                       std::uint16_t prop_id) {
  if (record.frame_part.has_value() && is_frame_prop(prop_id)) {
    return *record.frame_part;
  }
  if (record.kind == NodeKind::kScrollView && is_container_prop(prop_id)) {
    return record.content;
  }
  if (is_editor_kind(record.kind) && is_text_prop(prop_id) && window.widgets.has(record.id)) {
    return window.widgets.at(record.id).content;
  }
  return record.id;
}

// A kFloat value carrying a whole number within [lo, hi], or nothing.
std::optional<int> whole_number(const dg::PropValue& value, int lo, int hi) {
  const float number = value.scalar();
  if (value.type() != dg::PropType::k_float || !std::isfinite(number) ||
      number != std::trunc(number) || number < static_cast<float>(lo) ||
      number > static_cast<float>(hi)) {
    return std::nullopt;
  }
  return static_cast<int>(number);
}

// DG_PROP_TAB_INDEX / DG_PROP_MAX_LENGTH: widget state, not node style.
dg::Status set_widget_prop(WinState& window, const NodeRecord& record, std::uint16_t prop_id,
                           const dg::PropValue& value) {
  if (value.type() != dg::PropType::k_float) {
    return dg::Status::kTypeMismatch;
  }
  constexpr int kLimit = 1 << 24;
  const std::optional<int> number = whole_number(
      value, (prop_id == DG_PROP_MAX_LENGTH || prop_id == DG_PROP_MASK_CHAR || prop_id == DG_PROP_TAB_INSERTS) ? 0
                                                                                                  : -kLimit,
      prop_id == DG_PROP_MASK_CHAR ? 0x10FFFF : kLimit);
  if (!number.has_value()) {
    return dg::Status::kValueOutOfRange;
  }
  if (prop_id == DG_PROP_MAX_LENGTH) {
    if (!is_editor_kind(record.kind)) {
      return dg::Status::kNotApplicable;
    }
    window.widgets.editor_set_max_length(record.id, *number);
    return dg::Status::kOk;
  }
  if (prop_id == DG_PROP_TAB_INSERTS) {
    if (record.kind != NodeKind::kTextArea) {
      return dg::Status::kNotApplicable;
    }
    window.widgets.editor_set_tab_inserts(record.id, *number != 0);
    return dg::Status::kOk;
  }
  if (prop_id == DG_PROP_MASK_CHAR) {
    if (!is_editor_kind(record.kind)) {
      return dg::Status::kNotApplicable;
    }
    window.widgets.editor_set_mask(record.id, static_cast<std::uint32_t>(*number));
    if (const dg::TextEditState* edit = window.widgets.editor_state(record.id)) {
      if (const dg::FontCatalog* fonts = app_detail::components::fonts_of(window.app)) {
        const std::string text = edit->text;
        window.widgets.editor_set_text(window.tree.render(), *fonts, record.id, text,
                                       window.focus.current() == record.id);
      }
    }
    return dg::Status::kOk;
  }
  if (!window.widgets.has(record.id) || !dg::takes_focus(window.widgets.at(record.id))) {
    return dg::Status::kNotApplicable;
  }
  // attach() replaces the stored Widget by value; a copy with only the tab
  // index changed keeps the rest of its state.
  dg::Widget updated = window.widgets.at(record.id);
  updated.tab_index = number;
  window.widgets.attach(record.id, updated);
  return dg::Status::kOk;
}

// dg::set_prop() on `target`, except that DG_PROP_DIRECTION on a plain BOX
// (a leaf until now) makes it a row/column container first - the C++ layer
// only switches between container kinds, and a C caller has no other way
// to build one. A refused write leaves the leaf as it was.
dg::PropWrite write_prop(WinState& window, const NodeRecord& record, dg::NodeId target,
                         std::uint16_t prop_id, const dg::PropValue& value) {
  const dg::BoxStyle before = window.tree.box(target);
  const bool make_container = prop_id == DG_PROP_DIRECTION && record.kind == NodeKind::kBox &&
                              before.kind == dg::LayoutKind::kLeaf &&
                              before.scroll_axis == dg::ScrollAxis::kNone;
  if (make_container) {
    dg::BoxStyle container = before;
    container.kind = dg::LayoutKind::kColumn;
    window.tree.set_box(target, container);
  }
  dg::PropWrite result = dg::set_prop(window.tree, target, prop_id, value);
  if (!result.ok() && make_container) {
    window.tree.set_box(target, before);
  }
  return result;
}

// The widget-layer follow-ups of a successful write.
void after_prop_write(WinState& window, const NodeRecord& record, dg::NodeId target,
                      std::uint16_t prop_id, const dg::PropValue& value) {
  // Node props are the INLINE style (normal slot): they beat the stylesheet
  // in that slot, and children inherit them. Props the engine cannot replay
  // (widget state, ...) are just fenced off from it.
  if (window.style != nullptr) {
    if (dg::style::Engine::inline_eligible(prop_id)) {
      window.style->set_inline(target, dg::style::kSlotNormal,
                               dg::style::Resolved{prop_id, dg::style::Decl::Kind::kValue, value, nullptr},
                               true);
    } else {
      window.style->mark_inline(target, prop_id);
    }
  }
  if (prop_id == DG_PROP_DISABLED || prop_id == DG_PROP_VISIBLE) {
    sync_disabled(window, record.id);
  } else if ((prop_id == DG_PROP_SCROLL_AXIS || prop_id == DG_PROP_OVERFLOW_X ||
              prop_id == DG_PROP_OVERFLOW_Y) &&
             record.kind == NodeKind::kScrollView) {
    follow_scroll_axis(window, record);
  } else if (prop_id == DG_PROP_SCROLLBAR) {
    window.relaid = true;  // re-derive the bar's visibility at the next pump
  } else if (prop_id == DG_PROP_SCROLLBAR_GUTTER) {
    window.relaid = true;  // the strip moved: re-lay out and re-derive the bar
    if (record.kind == NodeKind::kTextArea) {
      refresh_editor_text(window, record);
    }
  }
  if (target != record.id && is_editor_kind(record.kind)) {
    refresh_editor_text(window, record);
  }
}

bool is_padding_prop(std::uint16_t prop_id) {
  return prop_id == DG_PROP_PADDING_L || prop_id == DG_PROP_PADDING_T ||
         prop_id == DG_PROP_PADDING_R || prop_id == DG_PROP_PADDING_B;
}

bool is_user_colour_prop(std::uint16_t prop_id) {
  return prop_id == DG_PROP_BACKGROUND_COLOR || prop_id == DG_PROP_TEXT_COLOR ||
         prop_id == DG_PROP_BORDER_COLOR;
}

// A caller colour write (or token binding) on a button/checkbox/radio: the
// runtime's theme styling stops touching that property, and a background
// colour becomes the widget's fill (its hover/press shades derived).
void note_user_colour(WinState& window, NodeRecord& record, std::uint16_t prop_id,
                      std::optional<dg::Color> colour, std::optional<std::uint16_t> token) {
  if (!is_user_colour_prop(prop_id) || record.kind != NodeKind::kRadio) {
    return;
  }
  if (std::find(record.user_props.begin(), record.user_props.end(), prop_id) ==
      record.user_props.end()) {
    record.user_props.push_back(prop_id);
  }
  if (prop_id == DG_PROP_BACKGROUND_COLOR) {
    record.user_fill = colour;
    record.user_fill_token = token;
  }
  components::style_control(window, record);
}

// Where an insertion under `parent` goes, or the Status that refuses it.
dg::Status insertion_point(const WinState& window, dg::NodeId parent,
                           std::optional<dg::NodeId> before, dg::NodeId& container) {
  const NodeRecord* record = record_of(window, parent);
  if (record == nullptr) {
    return dg::Status::kInvalidNode;
  }
  if (!accepts_children(record->kind)) {
    return dg::Status::kUnsupported;
  }
  container = record->kind == NodeKind::kScrollView ? record->content : record->id;
  // `before` must be a created DIRECT child of the container - anything
  // else names no position.
  if (before.has_value() && (!window.records.contains(*before) ||
                             window.tree.render().parent(*before) != container)) {
    return dg::Status::kInvalidArgument;
  }
  return dg::Status::kOk;
}

}  // namespace
}  // namespace dg::app_detail

namespace dg {

using app_detail::NodeRecord;
using app_detail::WinState;

Window::Window(std::unique_ptr<WinState> state) : state_(std::move(state)) {
  state_->self = this;
}

Window::~Window() {
  // ABI 0.47: every GL image this window still shows owes its producer a
  // release. The tree dies with the window, so the blanking half of
  // blank_gl_images() is moot here - the releases are the point.
  app_detail::blank_gl_images(*state_);
}

WindowId Window::id() const {
  return state_->sdl_window;
}

bool Window::closed() const {
  return state_->closed;
}

void Window::set_close_confirmation(bool enabled) {
  state_->close_confirmation = enabled;
}

bool Window::close_confirmation() const {
  return state_->close_confirmation;
}

void Window::close() {
  app_detail::WinState& window = *state_;
  if (window.closed) {
    return;
  }
  window.app.wm.close_now(window.sdl_window);
  window.closed = true;
  app_detail::emit(window.app, events::WindowClosedEvent{window.sdl_window});
}

std::optional<NodeId> Window::root() const {
  return state_->root;
}

Expected<NodeId, Status> Window::create(NodeKind kind, std::optional<NodeId> parent,
                                        std::optional<NodeId> before) {
  WinState& window = *state_;
  if (!parent.has_value()) {
    if (window.root.has_value()) {
      return Unexpected(Status::kAlreadyAttached);
    }
    const NodeId id = app_detail::attach_new(window, kind, LayoutTree::root());
    window.root = id;
    return id;
  }
  NodeId container;
  if (const Status status = app_detail::insertion_point(window, *parent, before, container);
      status != Status::kOk) {
    return Unexpected(status);
  }
  const NodeId id = app_detail::attach_new(window, kind, container);
  if (before.has_value()) {
    // attach_new() always appends; a fresh last child moved before a
    // sibling of the same parent cannot fail.
    window.tree.move_child(id, container, before);
  }
  return id;
}

Status Window::move(NodeId child, NodeId parent, std::optional<NodeId> before) {
  WinState& window = *state_;
  if (!window.records.contains(child)) {
    return Status::kInvalidNode;
  }
  NodeId container;
  if (const Status status = app_detail::insertion_point(window, parent, before, container);
      status != Status::kOk) {
    return status;
  }
  if (before == child) {
    return Status::kInvalidArgument;
  }
  // A move keeps the node's NodeId, widget state and record, so no side
  // table is touched. Refused by LayoutTree::move_child() when `parent`
  // lies inside `child`'s own subtree (including parent == child) - a cycle.
  if (!window.tree.move_child(child, container, before)) {
    return Status::kInvalidArgument;
  }
  if (window.root == child) {
    // Unreachable in practice - a window root moved under any live node is
    // always a cycle - but kept honest rather than leaving a stale root.
    window.root.reset();
  }
  return Status::kOk;
}

Status Window::raise_overlay(NodeId node) {
  WinState& window = *state_;
  if (!window.records.contains(node)) {
    return Status::kInvalidNode;
  }
  if (window.root == node) {
    return Status::kInvalidArgument;
  }
  return window.tree.move_child(node, LayoutTree::root(), std::nullopt) ? Status::kOk
                                                                        : Status::kInvalidArgument;
}

Status Window::remove(NodeId node) {
  WinState& window = *state_;
  if (!window.records.contains(node)) {
    return Status::kInvalidNode;
  }
  // Collected BEFORE removal: afterwards the subtree's NodeIds are
  // tombstoned and may be reused by the next add_child().
  const std::vector<NodeId> subtree = subtree_of(window.tree.render(), node);
  const std::optional<NodeId> focused_before = window.focus.current();
  app_detail::components::before_remove(window, subtree);
  if (!remove_subtree(window.tree, node, app_detail::components::tables_of(window))) {
    // Unreachable: a record never names the structural root
    // LayoutTree::root() (the window's root is always a CHILD of it).
    // Reported rather than asserted.
    return Status::kUnsupported;
  }
  if (focused_before.has_value() && window.focus.current() != focused_before) {
    // The focused node went with the subtree: report the blur.
    app_detail::emit(window.app, events::FocusChangedEvent{window.sdl_window, std::nullopt});
  }
  const auto inside = [&subtree](NodeId id) {
    return std::find(subtree.begin(), subtree.end(), id) != subtree.end();
  };
  // Removing the window's root node clears the root: the window shows its
  // bare background and a parentless create() may attach a new one.
  if (window.root.has_value() && inside(*window.root)) {
    window.root.reset();
  }
  // Every created DESCENDANT is gone too - its record must not keep
  // resolving a NodeId a later add_child() may reuse.
  std::vector<NodeId> removed;
  for (const NodeId id : window.order) {
    if (inside(id)) {
      removed.push_back(id);
    }
  }
  std::erase_if(window.order, inside);
  for (const NodeId id : removed) {
    window.records.erase(id);
    // ABI 0.47: a removed node's GL record owes its producer a release
    // (the node is gone, so nothing needs blanking).
    app_detail::drop_gl_image(window, id);
  }
  for (NodeRecord* record : app_detail::records_in_order(window)) {
    if (auto* tabs = std::get_if<app_detail::TabsState>(&record->state)) {
      for (NodeId& panel : tabs->panels) {
        if (inside(panel)) {
          panel = NodeId{};
        }
      }
    }
  }
  if (window.on_removed) {
    for (const NodeId id : removed) {
      window.on_removed(id);
    }
  }
  window.reported_focus = window.focus.current();
  return Status::kOk;
}

void Window::set_on_removed(std::function<void(NodeId)> hook) {
  state_->on_removed = std::move(hook);
}

NodeId Window::child_container(NodeId node) const {
  const NodeRecord* record = app_detail::record_of(*state_, node);
  if (record != nullptr && record->kind == NodeKind::kScrollView) {
    return record->content;
  }
  return node;
}

std::optional<NodeKind> Window::kind_of(NodeId node) const {
  const NodeRecord* record = app_detail::record_of(*state_, node);
  return record != nullptr ? std::optional<NodeKind>(record->kind) : std::nullopt;
}

bool Window::contains(NodeId ancestor, NodeId node) const {
  if (app_detail::record_of(*state_, ancestor) == nullptr ||
      app_detail::record_of(*state_, node) == nullptr) {
    return false;
  }
  const dg::RenderTree& tree = state_->tree.render();
  NodeId current = node;
  while (current != ancestor) {
    const NodeId parent = tree.parent(current);
    if (parent == current) {
      return false;
    }
    current = parent;
  }
  return true;
}

Status Window::set(NodeId node, const prop::Setting& setting) {
  return set_prop(node, setting.id, setting.value);
}

Status Window::set(NodeId node, std::initializer_list<prop::Setting> settings) {
  Status first = Status::kOk;
  for (const prop::Setting& setting : settings) {
    const Status status = set_prop(node, setting.id, setting.value);
    if (first == Status::kOk) {
      first = status;
    }
  }
  return first;
}

int Window::node_count() const {
  const RenderTree& tree = state_->tree.render();
  return static_cast<int>(subtree_of(tree, RenderTree::root()).size());
}

const RasterSurface* Window::frame() const {
  return state_->surface.has_value() ? &*state_->surface : nullptr;
}

void Window::invalidate(NodeId node) {
  RenderTree& tree = state_->tree.render();
  if (tree.is_valid(node)) {
    tree.damage_rect(tree.absolute_bounds(node));
    state_->relaid = true;
  }
}

namespace {

template <class S>
Status kind_status(app_detail::WinState& window, NodeId node) {
  return app_detail::components::component_of<S>(window, node).status;
}

}  // namespace

Expected<ListRef, Status> Window::list(NodeId node) {
  if (const Status status = kind_status<app_detail::ListState>(*state_, node);
      status != Status::kOk) {
    return Unexpected(status);
  }
  return ListRef(state_.get(), node);
}

Expected<DropdownRef, Status> Window::dropdown(NodeId node) {
  if (const Status status = kind_status<app_detail::DropdownState>(*state_, node);
      status != Status::kOk) {
    return Unexpected(status);
  }
  return DropdownRef(state_.get(), node);
}

Expected<TabsRef, Status> Window::tabs(NodeId node) {
  if (const Status status = kind_status<app_detail::TabsState>(*state_, node);
      status != Status::kOk) {
    return Unexpected(status);
  }
  return TabsRef(state_.get(), node);
}

Expected<TreeRef, Status> Window::tree(NodeId node) {
  if (const Status status = kind_status<app_detail::TreeState>(*state_, node);
      status != Status::kOk) {
    return Unexpected(status);
  }
  return TreeRef(state_.get(), node);
}

Expected<TableRef, Status> Window::table(NodeId node) {
  if (const Status status = kind_status<app_detail::TableState>(*state_, node);
      status != Status::kOk) {
    return Unexpected(status);
  }
  return TableRef(state_.get(), node);
}

Expected<ProgressRef, Status> Window::progress(NodeId node) {
  if (const Status status = kind_status<app_detail::ProgressState>(*state_, node);
      status != Status::kOk) {
    return Unexpected(status);
  }
  return ProgressRef(state_.get(), node);
}

Expected<SliderRef, Status> Window::slider(NodeId node) {
  if (const Status status = kind_status<app_detail::SliderState>(*state_, node);
      status != Status::kOk) {
    return Unexpected(status);
  }
  return SliderRef(state_.get(), node);
}

Expected<RadioRef, Status> Window::radio(NodeId node) {
  if (const Status status = kind_status<app_detail::RadioState>(*state_, node);
      status != Status::kOk) {
    return Unexpected(status);
  }
  return RadioRef(state_.get(), node);
}

Status Window::set_prop(NodeId node, std::uint16_t prop_id, const PropValue& value) {
  WinState& window = *state_;
  NodeRecord* record = app_detail::record_of(window, node);
  if (record == nullptr) {
    return Status::kInvalidNode;
  }
  if (prop_id == DG_PROP_WINDOW_DRAG) {
    if (value.type() != PropType::k_bool) {
      return Status::kTypeMismatch;
    }
    record->drag = value.ordinal() != 0U;
    return Status::kOk;
  }
  if (prop_id == DG_PROP_CHECKED) {
    return app_detail::components::set_checked_prop(window, *record, value);
  }
  const NodeId target = app_detail::prop_target(*record, window, prop_id);
  if (const std::optional<Status> handled =
          app_detail::components::set_prop(window, *record, prop_id, value)) {
    return *handled;
  }
  if (prop_id == DG_PROP_TAB_INDEX || prop_id == DG_PROP_MAX_LENGTH || prop_id == DG_PROP_MASK_CHAR ||
      prop_id == DG_PROP_TAB_INSERTS) {
    return app_detail::set_widget_prop(window, *record, prop_id, value);
  }
  if (record->kind == NodeKind::kList &&
      (prop_id == DG_PROP_SCROLL_AXIS || prop_id == DG_PROP_OVERFLOW_X ||
       prop_id == DG_PROP_OVERFLOW_Y || prop_id == DG_PROP_FONT_SIZE)) {
    return app_detail::set_list_prop(window, *record, prop_id, value);
  }
  if (is_editor_kind(record->kind) && app_detail::is_padding_prop(prop_id) &&
      window.widgets.has(record->id)) {
    // The editor's text inset, not its box padding: the composed children
    // are placed by the widget layer, not by layout.
    return app_detail::set_editor_padding(window, *record, value);
  }
  const std::optional<PropWrite> transitioned =
      app_detail::transition_write(window, target, prop_id, value);
  const PropWrite result = transitioned.has_value()
                               ? *transitioned
                               : app_detail::write_prop(window, *record, target, prop_id, value);
  if (result.ok()) {
    app_detail::after_prop_write(window, *record, target, prop_id, value);
    app_detail::components::after_prop(window, *record, prop_id);
    if (target == record->id && value.type() == PropType::k_color) {
      app_detail::note_user_colour(window, *record, prop_id, value.as_color(), std::nullopt);
    }
  }
  return app_detail::to_status(result.status);
}

Status Window::set_prop_state(NodeId node, std::uint16_t prop_id, int state,
                              const PropValue& value) {
  WinState& window = *state_;
  if (state < 0 || state >= dg::style::kSlotCount) {
    return Status::kInvalidArgument;
  }
  if (state == dg::style::kSlotNormal) {
    return set_prop(node, prop_id, value);
  }
  const NodeRecord* record = app_detail::record_of(window, node);
  if (record == nullptr) {
    return Status::kInvalidNode;
  }
  if (window.style == nullptr || !dg::style::Engine::inline_eligible(prop_id)) {
    return Status::kUnsupported;
  }
  if (value.type() != dg::style::Engine::value_type(prop_id)) {
    return Status::kTypeMismatch;
  }
  const NodeId target = app_detail::prop_target(*record, window, prop_id);
  window.style->set_inline(target, static_cast<dg::style::Slot>(state),
                           dg::style::Resolved{prop_id, dg::style::Decl::Kind::kValue, value, nullptr},
                           false);
  return Status::kOk;
}

Status Window::bind_token(NodeId node, std::uint16_t prop_id, std::uint16_t token_id) {
  WinState& window = *state_;
  const NodeRecord* record = app_detail::record_of(window, node);
  if (record == nullptr) {
    return Status::kInvalidNode;
  }
  const NodeId target = app_detail::prop_target(*record, window, prop_id);
  // 7-6: a $token live reference (design.md section 5.7.2) by token_id,
  // resolved through dg::set_prop() unchanged.
  if (window.app.theme == nullptr) {
    return Status::kNoActiveTheme;
  }
  const PropWrite result =
      dg::bind_token(window.tree, window.theme_bindings, target, prop_id, *window.app.theme,
                     window.app.variant, static_cast<dg_token_id>(token_id));
  if (result.ok() && window.style != nullptr) {
    window.style->mark_inline(target, prop_id);
  }
  if (result.ok() && target == record->id) {
    NodeRecord& self = *app_detail::record_of(window, node);
    app_detail::note_user_colour(window, self, prop_id,
                                 window.app.theme->color_value(
                                     static_cast<dg_token_id>(token_id), window.app.variant),
                                 token_id);
  }
  return app_detail::to_status(result.status);
}

Status Window::set_frame_part(NodeId owner, NodeId part) {
  NodeRecord* record = app_detail::record_of(*state_, owner);
  if (record == nullptr || app_detail::record_of(*state_, part) == nullptr) {
    return Status::kInvalidNode;
  }
  record->frame_part = part;
  return Status::kOk;
}

Status Window::set_text(NodeId node, std::uint16_t prop_id, std::string_view text) {
  WinState& window = *state_;
  NodeRecord* record = app_detail::record_of(window, node);
  if (record == nullptr) {
    return Status::kInvalidNode;
  }
  if (prop_id == DG_PROP_TEXT) {
    if (const std::optional<Status> handled =
            app_detail::components::set_text(window, *record, text)) {
      return *handled;
    }
  }
  if (prop_id == DG_PROP_PLACEHOLDER && is_editor_kind(record->kind)) {
    record->placeholder_text.assign(text);
    app_detail::sync_placeholder(window, *record);
    return Status::kOk;
  }
  if (prop_id == DG_PROP_TEXT && app_detail::is_text_editor(window, record->id)) {
    // An editor's text is its MODEL, not its own node's TextStyle: replace
    // it (caret to the end). Not reported as a TextChangedEvent - that
    // event is for user edits, and the caller already knows what it set.
    if (const FontCatalog* fonts = app_detail::components::fonts_of(window.app)) {
      window.widgets.editor_set_text(window.tree.render(), *fonts, record->id, text,
                                     window.focus.current() == record->id);
    }
    app_detail::sync_placeholder(window, *record);
    return Status::kOk;
  }
  const NodeId target = app_detail::prop_target(*record, window, prop_id);
  const PropWrite result = dg::set_text(window.tree, target, prop_id, text);
  return app_detail::to_status(result.status);
}

Status Window::set_gradient(NodeId node, std::uint16_t prop_id, const LinearGradientStyle* gradient) {
  WinState& window = *state_;
  const NodeRecord* record = app_detail::record_of(window, node);
  if (record == nullptr) {
    return Status::kInvalidNode;
  }
  const NodeId target = app_detail::prop_target(*record, window, prop_id);
  PropWrite result;
  if (gradient == nullptr) {
    if (prop_id != DG_PROP_BACKGROUND_GRADIENT) {
      return Status::kTypeMismatch;
    }
    dg::NodeStyle style = window.tree.render().style(target);
    style.background_gradient.reset();
    window.tree.render().set_style(target, style);
  } else {
    result = dg::set_gradient(window.tree, target, prop_id, *gradient);
  }
  if (result.ok() && window.style != nullptr) {
    window.style->mark_inline(target, prop_id);
  }
  return app_detail::to_status(result.status);
}

Expected<std::string, Status> Window::text(NodeId node) const {
  const NodeRecord* record = app_detail::record_of(*state_, node);
  if (record == nullptr) {
    return Unexpected(Status::kInvalidNode);
  }
  if (!is_editor_kind(record->kind)) {
    return Unexpected(Status::kUnsupported);
  }
  const TextEditState* state = state_->widgets.editor_state(record->id);
  return state != nullptr ? state->text : std::string();
}

Expected<std::string, Status> Window::composition(NodeId node) const {
  const NodeRecord* record = app_detail::record_of(*state_, node);
  if (record == nullptr) {
    return Unexpected(Status::kInvalidNode);
  }
  if (!is_editor_kind(record->kind)) {
    return Unexpected(Status::kUnsupported);
  }
  const TextEditState* state = state_->widgets.editor_state(record->id);
  return (state != nullptr && state->composing) ? state->composition_text : std::string();
}

Status Window::set_drag_events(NodeId node, bool enabled) {
  NodeRecord* record = app_detail::record_of(*state_, node);
  if (record == nullptr) {
    return Status::kInvalidNode;
  }
  record->drag_events = enabled;
  return Status::kOk;
}

Status Window::set_key_events(NodeId node, bool enabled) {
  NodeRecord* record = app_detail::record_of(*state_, node);
  if (record == nullptr) {
    return Status::kInvalidNode;
  }
  record->key_events = enabled;
  return Status::kOk;
}

Status Window::set_resize_events(NodeId node, bool enabled) {
  NodeRecord* record = app_detail::record_of(*state_, node);
  if (record == nullptr) {
    return Status::kInvalidNode;
  }
  record->resize_events = enabled;
  record->resize_w = -1;
  record->resize_h = -1;
  state_->relaid = true;  // report the current size at the next pump
  return Status::kOk;
}

Status Window::set_user_data(NodeId node, std::uint64_t value) {
  NodeRecord* record = app_detail::record_of(*state_, node);
  if (record == nullptr) {
    return Status::kInvalidNode;
  }
  record->user_data = value;
  return Status::kOk;
}

Expected<std::uint64_t, Status> Window::user_data(NodeId node) const {
  const NodeRecord* record = app_detail::record_of(*state_, node);
  if (record == nullptr) {
    return Unexpected(Status::kInvalidNode);
  }
  return record->user_data;
}

Expected<bool, Status> Window::checked(NodeId node) const {
  const NodeRecord* record = app_detail::record_of(*state_, node);
  if (record == nullptr) {
    return Unexpected(Status::kInvalidNode);
  }
  if (record->kind == NodeKind::kButton) {
    if (!app_detail::components::is_toggle_button(*record)) {
      return Unexpected(Status::kNotApplicable);
    }
  } else if (record->kind == NodeKind::kBox && (record->behaviours & 2U) != 0) {
    // a box with DG_BEHAVIOR_TOGGLE
  } else if (record->kind != NodeKind::kCheckbox && record->kind != NodeKind::kRadio) {
    return Unexpected(Status::kUnsupported);
  }
  return state_->widgets.is_checked(record->id);
}

Status Window::set_class(NodeId node, std::string_view classes) {
  if (app_detail::record_of(*state_, node) == nullptr) {
    return Status::kInvalidNode;
  }
  state_->style->set_classes(node, classes);
  return Status::kOk;
}

Status Window::add_class(NodeId node, std::string_view cls) {
  if (app_detail::record_of(*state_, node) == nullptr) {
    return Status::kInvalidNode;
  }
  state_->style->add_class(node, cls);
  return Status::kOk;
}

Status Window::remove_class(NodeId node, std::string_view cls) {
  if (app_detail::record_of(*state_, node) == nullptr) {
    return Status::kInvalidNode;
  }
  state_->style->remove_class(node, cls);
  return Status::kOk;
}

Status Window::set_name(NodeId node, std::string_view name) {
  if (app_detail::record_of(*state_, node) == nullptr) {
    return Status::kInvalidNode;
  }
  state_->style->set_name(node, name);
  return Status::kOk;
}

Status Window::set_behaviors(NodeId node, std::uint32_t mask) {
  NodeRecord* record = app_detail::record_of(*state_, node);
  if (record == nullptr) {
    return Status::kInvalidNode;
  }
  if ((mask & ~0x1FU) != 0U) {
    return Status::kInvalidArgument;
  }
  if (record->kind != NodeKind::kBox) {
    return Status::kUnsupported;
  }
  if ((mask & 4U) != 0U) {  // DRAGGABLE: DragEvent phases + :active (implies PRESSABLE)
    record->drag_events = true;
    mask |= 1U;
  }
  app_detail::behaviours_attach(*state_, *record, static_cast<std::uint8_t>(mask));
  return Status::kOk;
}

Status Window::set_disabled(NodeId node, bool disabled) {
  return set_prop(node, DG_PROP_DISABLED, PropValue::boolean(disabled));
}

Status Window::set_image(NodeId node, ImageId image) {
  const NodeRecord* record = app_detail::record_of(*state_, node);
  if (record == nullptr) {
    return Status::kInvalidNode;
  }
  if (record->kind != NodeKind::kImage && record->kind != NodeKind::kBox) {
    return Status::kUnsupported;
  }
  // ABI 0.47: any picture replacement drops the node's GL record - the
  // producer's release fires here. The catalog reference itself belongs to
  // the ABI slot (released by the caller's next set call), not to this map.
  app_detail::drop_gl_image(*state_, node);
  RenderTree& tree = state_->tree.render();
  ImageStyle style = tree.style(record->id).image;
  style.source = image;
  tree.set_image(record->id, style);
  return Status::kOk;
}

Expected<ImageId, Status> Window::set_image_gl_texture(NodeId node, std::uint32_t tex_id,
                                                       int width, int height, bool bottom_left,
                                                       std::function<void()> release) {
  WinState& window = *state_;
  const NodeRecord* record = app_detail::record_of(window, node);
  if (record == nullptr) {
    return Unexpected{Status::kInvalidNode};
  }
  if (record->kind != NodeKind::kImage && record->kind != NodeKind::kBox) {
    return Unexpected{Status::kUnsupported};
  }
  if (tex_id == 0 || width <= 0 || height <= 0) {
    return Unexpected{Status::kInvalidArgument};
  }
  // The window's Ganesh context: null when the window presents through its
  // software surface - never a GL window, or one already degraded - which is
  // the unsupported path the caller answers with dg_node_set_image_rgba().
  GrDirectContext* context = window.app.wm.gl_direct_context(window.sdl_window);
  if (context == nullptr) {
    return Unexpected{Status::kUnsupported};
  }
  auto adopted =
      window.app.images.adopt_gl_texture(context, tex_id, width, height, bottom_left);
  if (!adopted) {
    return Unexpected{Status::kUnsupported};
  }
  const ImageId image = adopted.value();
  // The old GL record (if any) goes first: its release fires before the new
  // picture is installed, so a host watching its own release never sees the
  // new texture under the old callback.
  drop_gl_image(window, node);
  RenderTree& tree = window.tree.render();
  ImageStyle style = tree.style(record->id).image;
  style.source = image;
  tree.set_image(record->id, style);
  window.gl_images[node] = WinState::GlImage{image, std::move(release)};
  return image;
}

Status Window::set_icon(NodeId node, ImageId image) {
  NodeRecord* record = app_detail::record_of(*state_, node);
  if (record == nullptr) {
    return Status::kInvalidNode;
  }
  if (record->kind != NodeKind::kButton) {
    return Status::kUnsupported;
  }
  record->icon = image;
  app_detail::components::apply_button_icon(*state_, *record);
  return Status::kOk;
}

Status Window::set_item_icon(NodeId node, int index, ImageId image) {
  WinState& window = *state_;
  NodeRecord* record = app_detail::record_of(window, node);
  if (record == nullptr) {
    return Status::kInvalidNode;
  }
  if (index < 0) {
    return Status::kValueOutOfRange;
  }
  const auto at = static_cast<std::size_t>(index);
  if (auto* tabs = std::get_if<app_detail::TabsState>(&record->state)) {
    if (at >= tabs->items.size()) {
      return Status::kValueOutOfRange;
    }
    tabs->items[at].icon = image;
    app_detail::components::build_tabs(window, *record);
    return Status::kOk;
  }
  if (auto* dropdown = std::get_if<app_detail::DropdownState>(&record->state)) {
    if (at >= window.widgets.dropdown_options(record->id).size()) {
      return Status::kValueOutOfRange;
    }
    dropdown->icons.resize(std::max(dropdown->icons.size(), at + 1));
    dropdown->icons[at] = image;
    if (dropdown->dropdown.has_value()) {
      dropdown->dropdown->set_icons(dropdown->icons);
    }
    return Status::kOk;
  }
  if (record->kind == NodeKind::kTextField) {
    if (index > 1) {
      return Status::kValueOutOfRange;
    }
    (index == 0 ? record->icon : record->suffix_icon) = image;
    app_detail::apply_editor_icons(window, *record);
    return Status::kOk;
  }
  return Status::kUnsupported;
}

Status Window::scope_action(NodeId node, std::uint16_t action_id) {
  const NodeRecord* record = app_detail::record_of(*state_, node);
  if (record == nullptr) {
    return Status::kInvalidNode;
  }
  state_->action_scopes.scope(record->id, static_cast<dg_action_id>(action_id));
  return Status::kOk;
}

Expected<PixelPoint, Status> Window::scroll_offset(NodeId node) const {
  const NodeRecord* record = app_detail::record_of(*state_, node);
  if (record == nullptr) {
    return Unexpected(Status::kInvalidNode);
  }
  if (record->kind != NodeKind::kScrollView && record->kind != NodeKind::kList &&
      record->kind != NodeKind::kTextArea) {
    return Unexpected(Status::kUnsupported);
  }
  return state_->tree.render().scroll_offset(record->id);
}

Expected<PixelRect, Status> Window::node_bounds(NodeId node) const {
  const NodeRecord* record = app_detail::record_of(*state_, node);
  if (record == nullptr) {
    return Unexpected(Status::kInvalidNode);
  }
  return state_->tree.render().absolute_bounds(record->id);
}

std::optional<PropValue> Window::resolved_prop(NodeId node, std::uint16_t prop_id) const {
  const NodeRecord* record = app_detail::record_of(*state_, node);
  if (record == nullptr) {
    return std::nullopt;
  }
  const dg::NodeStyle& style = state_->tree.render().style(record->id);
  switch (prop_id) {
    case DG_PROP_BACKGROUND_COLOR: return PropValue::color(style.fill);
    case DG_PROP_BORDER_COLOR: return PropValue::color(style.border_color);
    case DG_PROP_TEXT_COLOR: return PropValue::color(style.text.color);
    case DG_PROP_IMAGE_TINT: return PropValue::color(style.image.tint);
    case DG_PROP_OPACITY: return PropValue::number(style.opacity);
    case DG_PROP_IMAGE_BLUR: return PropValue::number(style.image.blur);
    default: return std::nullopt;
  }
}

std::size_t Window::active_animations() const { return state_->animation.active_count(); }

// -- The OS window ------------------------------------------------------------

Expected<void, WindowError> Window::set_title(const std::string& title) {
  return state_->app.wm.set_title(state_->sdl_window, title);
}

Expected<std::string, WindowError> Window::title() const {
  return state_->app.wm.title(state_->sdl_window);
}

Expected<void, WindowError> Window::set_size(int width, int height) {
  // Logical -> SDL points: points = logical * scale / density, where density
  // is device pixels per SDL point (differs from scale only when forced).
  const auto points = state_->app.wm.size(state_->sdl_window);
  const auto device = state_->app.wm.drawable_size(state_->sdl_window);
  if (points && device && points.value().width > 0) {
    const float density =
        static_cast<float>(device.value().width) / static_cast<float>(points.value().width);
    const float ratio = scale() / density;
    if (ratio != 1.0F) {
      return state_->app.wm.set_size(state_->sdl_window,
                                     static_cast<int>(std::ceil(static_cast<float>(width) * ratio)),
                                     static_cast<int>(std::ceil(static_cast<float>(height) * ratio)));
    }
  }
  return state_->app.wm.set_size(state_->sdl_window, width, height);
}

Expected<PixelSize, WindowError> Window::size() const {
  // Logical units: the framebuffer divided by the scale.
  const auto device = state_->app.wm.drawable_size(state_->sdl_window);
  if (!device) {
    return state_->app.wm.size(state_->sdl_window);
  }
  const float s = scale();
  if (s == 1.0F) {
    return state_->app.wm.size(state_->sdl_window);
  }
  return PixelSize{static_cast<int>(std::lround(static_cast<float>(device.value().width) / s)),
                   static_cast<int>(std::lround(static_cast<float>(device.value().height) / s))};
}

float Window::scale() const {
  return state_->app.wm.scale(state_->sdl_window);
}

void Window::set_scale_override(float scale) {
  state_->app.wm.set_scale_override(state_->sdl_window, scale);
}

Expected<PixelSize, WindowError> Window::drawable_size() const {
  return state_->app.wm.drawable_size(state_->sdl_window);
}

Expected<void, WindowError> Window::set_position(int x, int y) {
  return state_->app.wm.set_position(state_->sdl_window, x, y);
}

Expected<PixelPoint, WindowError> Window::position() const {
  return state_->app.wm.position(state_->sdl_window);
}

Expected<void, WindowError> Window::minimize() {
  return state_->app.wm.minimize(state_->sdl_window);
}

Expected<void, WindowError> Window::maximize() {
  return state_->app.wm.maximize(state_->sdl_window);
}

Expected<void, WindowError> Window::restore() {
  return state_->app.wm.restore(state_->sdl_window);
}

Expected<void, WindowError> Window::hide() {
  return state_->app.wm.hide(state_->sdl_window);
}

Expected<void, WindowError> Window::show() {
  return state_->app.wm.show(state_->sdl_window);
}

Expected<void, WindowError> Window::set_fullscreen(bool fullscreen) {
  return state_->app.wm.set_fullscreen(state_->sdl_window, fullscreen);
}

Expected<void, WindowError> Window::set_resizable(bool resizable) {
  return state_->app.wm.set_resizable(state_->sdl_window, resizable);
}

Expected<void, WindowError> Window::set_min_size(int width, int height) {
  return state_->app.wm.set_min_size(state_->sdl_window, width, height);
}

Expected<void, WindowError> Window::set_max_size(int width, int height) {
  return state_->app.wm.set_max_size(state_->sdl_window, width, height);
}

Expected<void, WindowError> Window::set_icon(const ImageView& icon) {
  return state_->app.wm.set_icon(state_->sdl_window, icon);
}

Expected<WindowState, WindowError> Window::state() const {
  return state_->app.wm.state(state_->sdl_window);
}

// -- Escape hatches -----------------------------------------------------------

LayoutTree& Window::layout() {
  return state_->tree;
}

const LayoutTree& Window::layout() const {
  return state_->tree;
}

WidgetSet& Window::widgets() {
  return state_->widgets;
}

Focus& Window::focus_state() {
  return state_->focus;
}

Interaction& Window::interaction() {
  return state_->interaction;
}

ThemeBindings& Window::theme_bindings() {
  return state_->theme_bindings;
}

AnimationEngine& Window::animation() {
  return state_->animation;
}

ActionScopes& Window::action_scopes() {
  return state_->action_scopes;
}

PopupHost& Window::popups() {
  if (!state_->popups.has_value()) {
    state_->popups.emplace(state_->app.wm);
  }
  return *state_->popups;
}

}  // namespace dg
