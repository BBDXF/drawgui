// ABI 0.19: component registry (docs: doc/design/components.md section 11).
// name <-> kind <-> node type, with per-kind declared props/events/methods/parts
// and a base list the kinds inherit. dg_create/dg_call/dg_on/dg_component_*.

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <deque>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "abi_impl.h"
#include "abi_internal.h"

namespace dg::abi {
namespace {

struct Base {
  std::vector<std::int32_t> props, events, methods;
};

struct Component {
  std::int32_t kind;
  const char* name;
  std::uint16_t node_type;
  const Base* base;  // inherited declarations (may be null)
  std::vector<std::int32_t> props, events, methods;
  std::vector<const char*> parts;
};

const Base& node_base() {
  static const Base b{{DG_PROP_WIDTH, DG_PROP_HEIGHT, DG_PROP_BACKGROUND_COLOR, DG_PROP_DISABLED, DG_PROP_TOOLTIP},
                      {DG_EVENT_CLICK, DG_EVENT_FOCUS_CHANGED, DG_EVENT_BLUR, DG_EVENT_RESIZED,
                       DG_EVENT_KEY},
                      {DG_METHOD_FOCUS}};
  return b;
}

const std::vector<Component>& registry() {
  static const std::vector<Component> r = {
      {DG_COMPONENT_BOX, "box", DG_NODE_TYPE_BOX, &node_base(), {}, {}, {}, {}},
      {DG_COMPONENT_TEXT, "text", DG_NODE_TYPE_LABEL, &node_base(), {DG_PROP_TEXT}, {}, {}, {}},
      {DG_COMPONENT_IMAGE, "image", DG_NODE_TYPE_IMAGE, &node_base(), {}, {}, {}, {}},
      {DG_COMPONENT_ICON, "icon", DG_NODE_TYPE_IMAGE, &node_base(), {}, {}, {}, {}},
      {DG_COMPONENT_SCROLL, "scroll", DG_NODE_TYPE_SCROLL_VIEW, &node_base(),
       {DG_PROP_SCROLL_AXIS, DG_PROP_OVERFLOW_X, DG_PROP_OVERFLOW_Y, DG_PROP_SCROLLBAR},
       {DG_EVENT_SCROLL}, {DG_METHOD_SCROLL_TO}, {"scrollbar", "thumb"}},
      {DG_COMPONENT_LAZY, "lazy", DG_NODE_TYPE_LIST, &node_base(), {},
       {DG_EVENT_SCROLL, DG_EVENT_ROW_BIND, DG_EVENT_ROW_RELEASED, DG_EVENT_SELECT,
        DG_EVENT_ACTIVATE},
       {DG_METHOD_SCROLL_TO, DG_METHOD_REFRESH}, {"row"}},
      {DG_COMPONENT_TABLE, "table", DG_NODE_TYPE_SCROLL_VIEW, &node_base(),
       {DG_PROP_ROW_HEIGHT, DG_PROP_SELECTED, DG_PROP_SELECT_MODE, DG_PROP_SELECTED_ROWS},
       {DG_EVENT_SELECT, DG_EVENT_ACTIVATE, DG_EVENT_SORT, DG_EVENT_RESIZE, DG_EVENT_SCROLL},
       {DG_METHOD_SORT_BY, DG_METHOD_SCROLL_TO, DG_METHOD_REFRESH, DG_METHOD_SET_COLUMN_WIDTH},
       {"header", "cell", "row", "resizer"}},
      {DG_COMPONENT_LIST, "list", DG_NODE_TYPE_LIST, &node_base(),
       {DG_PROP_ROW_HEIGHT, DG_PROP_COUNT, DG_PROP_SELECTED, DG_PROP_SELECT_MODE, DG_PROP_SELECTED_ROWS},
       {DG_EVENT_SELECT, DG_EVENT_ACTIVATE, DG_EVENT_SCROLL},
       {DG_METHOD_SCROLL_TO, DG_METHOD_REFRESH, DG_METHOD_SELECT}, {"row"}},
      {DG_COMPONENT_TREE, "tree", DG_NODE_TYPE_LIST, &node_base(),
       {DG_PROP_ROW_HEIGHT, DG_PROP_EXPANDED_KEYS, DG_PROP_LAZY, DG_PROP_COUNT, DG_PROP_SELECTED},
       {DG_EVENT_SELECT, DG_EVENT_ACTIVATE, DG_EVENT_TOGGLE, DG_EVENT_SCROLL},
       {DG_METHOD_SCROLL_TO, DG_METHOD_REFRESH, DG_METHOD_SELECT, DG_METHOD_EXPAND, DG_METHOD_COLLAPSE},
       {"row", "chevron", "indent"}},
      {DG_COMPONENT_GRID, "grid", DG_NODE_TYPE_LIST, &node_base(),
       {DG_PROP_ROW_HEIGHT, DG_PROP_COLUMNS, DG_PROP_CELL_WIDTH, DG_PROP_CELL_HEIGHT,
        DG_PROP_MIN_CELL_WIDTH, DG_PROP_GAP_CELLS, DG_PROP_COUNT, DG_PROP_SELECTED},
       {DG_EVENT_SELECT, DG_EVENT_ACTIVATE, DG_EVENT_SCROLL},
       {DG_METHOD_SCROLL_TO, DG_METHOD_REFRESH, DG_METHOD_SELECT}, {"cell"}},
      {DG_COMPONENT_CHECKBOX, "checkbox", DG_NODE_TYPE_BOX, &node_base(), {DG_PROP_CHECKED, DG_PROP_TEXT},
       {DG_EVENT_TOGGLE, DG_EVENT_CHANGE}, {DG_METHOD_TOGGLE, DG_METHOD_GET_VALUE}, {"box", "mark", "label"}},
      {DG_COMPONENT_RADIO, "radio", DG_NODE_TYPE_BOX, &node_base(),
       {DG_PROP_CHECKED, DG_PROP_TEXT, DG_PROP_VALUE, DG_PROP_RADIO_GROUP},
       {DG_EVENT_CHANGE, DG_EVENT_SELECT}, {DG_METHOD_SELECT, DG_METHOD_GET_VALUE}, {"box", "dot", "label"}},
      {DG_COMPONENT_RADIO_GROUP, "radio_group", DG_NODE_TYPE_BOX, &node_base(), {DG_PROP_VALUE},
       {DG_EVENT_CHANGE, DG_EVENT_SELECT}, {DG_METHOD_SELECT, DG_METHOD_GET_VALUE}, {"radio"}},
      {DG_COMPONENT_SWITCH, "switch", DG_NODE_TYPE_BOX, &node_base(), {DG_PROP_CHECKED, DG_PROP_TEXT},
       {DG_EVENT_TOGGLE, DG_EVENT_CHANGE}, {DG_METHOD_TOGGLE, DG_METHOD_GET_VALUE}, {"track", "thumb", "label"}},
      {DG_COMPONENT_BUTTON, "button", DG_NODE_TYPE_BOX, &node_base(), {DG_PROP_TEXT, DG_PROP_CHECKED},
       {DG_EVENT_ACTIVATE}, {}, {"label", "icon"}},
      {DG_COMPONENT_SLIDER, "slider", DG_NODE_TYPE_SLIDER, &node_base(),
       {DG_PROP_MIN_VALUE, DG_PROP_MAX_VALUE, DG_PROP_STEP, DG_PROP_VALUE},
       {DG_EVENT_CHANGE}, {DG_METHOD_GET_VALUE}, {"track", "fill", "thumb"}},
      {DG_COMPONENT_PROGRESS, "progress", DG_NODE_TYPE_PROGRESS, &node_base(),
       {DG_PROP_VALUE, DG_PROP_INDETERMINATE, DG_PROP_MIN, DG_PROP_MAX}, {}, {DG_METHOD_GET_VALUE}, {"track", "bar"}},
      {DG_COMPONENT_SPLITTER, "splitter", DG_NODE_TYPE_BOX, &node_base(), {DG_PROP_VALUE, DG_PROP_DIRECTION, DG_PROP_ORIENTATION},
       {DG_EVENT_CHANGE, DG_EVENT_RESIZE}, {DG_METHOD_GET_VALUE}, {"first", "handle", "second"}},
      {DG_COMPONENT_TITLEBAR, "titlebar", DG_NODE_TYPE_BOX, &node_base(), {DG_PROP_TEXT}, {}, {}, {"slot"}},
      {DG_COMPONENT_POPUP, "popup", DG_NODE_TYPE_BOX, &node_base(),
       {DG_PROP_PLACEMENT, DG_PROP_MODAL, DG_PROP_OFFSET, DG_PROP_DISMISS, DG_PROP_OPEN, DG_PROP_CLOSE_REASON},
       {DG_EVENT_OPEN, DG_EVENT_CLOSE}, {DG_METHOD_OPEN, DG_METHOD_CLOSE}, {"backdrop"}},
      {DG_COMPONENT_DROPDOWN, "dropdown", DG_NODE_TYPE_BOX, &node_base(),
       {DG_PROP_TEXT, DG_PROP_PLACEMENT, DG_PROP_OPEN, DG_PROP_SELECTED, DG_PROP_COUNT, DG_PROP_ITEM_TEXT},
       {DG_EVENT_SELECT, DG_EVENT_CHANGE, DG_EVENT_OPEN, DG_EVENT_CLOSE},
       {DG_METHOD_OPEN, DG_METHOD_CLOSE, DG_METHOD_SELECT, DG_METHOD_GET_VALUE, DG_METHOD_ADD_ITEM, DG_METHOD_REMOVE_ITEM},
       {"field", "arrow", "popup", "item"}},
      {DG_COMPONENT_MENU, "menu", DG_NODE_TYPE_BOX, &node_base(),
       {DG_PROP_PLACEMENT, DG_PROP_OPEN, DG_PROP_COUNT},
       {DG_EVENT_ACTIVATE, DG_EVENT_OPEN, DG_EVENT_CLOSE}, {DG_METHOD_OPEN, DG_METHOD_CLOSE},
       {"menu", "popup", "item"}},
      {DG_COMPONENT_MENUBAR, "menubar", DG_NODE_TYPE_BOX, &node_base(),
       {DG_PROP_OPEN, DG_PROP_COUNT},
       {DG_EVENT_ACTIVATE, DG_EVENT_OPEN, DG_EVENT_CLOSE}, {DG_METHOD_OPEN, DG_METHOD_CLOSE},
       {"title", "menu", "item"}},
      {DG_COMPONENT_TOOLTIP, "tooltip", DG_NODE_TYPE_BOX, &node_base(),
       {DG_PROP_TEXT, DG_PROP_PLACEMENT, DG_PROP_OPEN, DG_PROP_DELAY},
       {DG_EVENT_OPEN, DG_EVENT_CLOSE}, {DG_METHOD_OPEN, DG_METHOD_CLOSE}, {"tooltip", "text"}},
      {DG_COMPONENT_DIALOG, "dialog", DG_NODE_TYPE_BOX, &node_base(),
       {DG_PROP_TEXT, DG_PROP_BODY, DG_PROP_OPEN},
       {DG_EVENT_ACTIVATE, DG_EVENT_OPEN, DG_EVENT_CLOSE}, {DG_METHOD_OPEN, DG_METHOD_CLOSE},
       {"backdrop", "title", "body", "buttons", "button"}},
      {DG_COMPONENT_TABS, "tabs", DG_NODE_TYPE_BOX, &node_base(),
       {DG_PROP_SELECTED, DG_PROP_COUNT, DG_PROP_ITEM_TEXT},
       {DG_EVENT_SELECT, DG_EVENT_CHANGE},
       {DG_METHOD_SELECT, DG_METHOD_GET_VALUE, DG_METHOD_ADD_ITEM, DG_METHOD_REMOVE_ITEM},
       {"bar", "tab", "indicator", "panel"}},
      {DG_COMPONENT_TEXT_FIELD, "text_field", DG_NODE_TYPE_TEXT_FIELD, &node_base(),
       {DG_PROP_TEXT, DG_PROP_PLACEHOLDER, DG_PROP_MAX_LENGTH},
       {DG_EVENT_TEXT_CHANGED, DG_EVENT_SUBMIT, DG_EVENT_COMPOSITION}, {},
       {"caret", "selection", "placeholder"}},
      {DG_COMPONENT_TEXT_AREA, "text_area", DG_NODE_TYPE_TEXT_AREA, &node_base(),
       {DG_PROP_TEXT, DG_PROP_PLACEHOLDER, DG_PROP_MAX_LENGTH},
       {DG_EVENT_TEXT_CHANGED, DG_EVENT_COMPOSITION, DG_EVENT_SCROLL}, {DG_METHOD_SCROLL_TO},
       {"caret", "selection", "placeholder", "scrollbar", "thumb"}},
  };
  return r;
}

// ABI 0.31: app-registered kinds (dg_register_component). Deques: element addresses stay valid.
struct CustomProp {
  std::int32_t id;
  std::int32_t type;  // DG_VALUE_FLOAT / BOOL / TEXT
};
struct CustomMethod {
  std::int32_t id;
  std::uint32_t min_args, max_args, ret;
};
struct Custom {
  std::string name;
  Component comp;
  std::vector<CustomProp> props;
  std::vector<CustomMethod> methods;
  dg_component_create_fn create = nullptr;
  dg_component_set_prop_fn set_prop = nullptr;
  dg_component_call_fn call = nullptr;
  void* user = nullptr;
};
std::deque<Custom>& customs() {
  static std::deque<Custom> d;
  return d;
}
const Custom* custom_of(const Component* c) {
  if (c == nullptr || c->kind < DG_COMPONENT_USER_BASE) return nullptr;
  const std::size_t i = static_cast<std::size_t>(c->kind - DG_COMPONENT_USER_BASE);
  return i < customs().size() ? &customs()[i] : nullptr;
}

struct Stored {
  float number = 0;
  std::uint32_t bits = 0;
  std::string text;
};
struct CustomState {
  const Custom* def = nullptr;
  std::map<std::int32_t, Stored> vals;
};
constexpr std::int32_t kEventUserBase = 4096, kMethodUserBase = 4096, kPropCustomBase = 2048;
struct DynProp { std::string name; std::int32_t type; };
struct DynEvent { std::string name; };
struct DynMethod { std::string name; std::uint32_t min_args, max_args, ret; };
std::deque<DynProp>& dyn_props() { static std::deque<DynProp> d; return d; }
std::deque<DynEvent>& dyn_events() { static std::deque<DynEvent> d; return d; }
std::deque<DynMethod>& dyn_methods() { static std::deque<DynMethod> d; return d; }

const Component* find_kind(std::int32_t kind) {
  if (kind <= 0) return nullptr;
  if (kind >= DG_COMPONENT_USER_BASE) {
    const std::size_t i = static_cast<std::size_t>(kind - DG_COMPONENT_USER_BASE);
    return i < customs().size() ? &customs()[i].comp : nullptr;
  }
  for (const Component& c : registry()) {
    if (c.kind == kind) return &c;
  }
  return nullptr;
}

const Component* find_name(const char* name) {
  if (name == nullptr) return nullptr;
  for (const Component& c : registry()) {
    if (std::strcmp(c.name, name) == 0) return &c;
  }
  for (const Custom& c : customs()) {
    if (c.name == name) return &c.comp;
  }
  return nullptr;
}

// A node's component: the kind dg_create recorded, else derived from its node type.
const Component* component_of(const NodeSlot& slot) {
  if (slot.component_kind != 0) return find_kind(slot.component_kind);
  for (const Component& c : registry()) {
    if (c.node_type == slot.type_id) return &c;  // ICON shares IMAGE: IMAGE is listed first
  }
  return nullptr;
}

// Own members followed by inherited ones.
std::vector<std::int32_t> members(const Component& c, std::int32_t category) {
  std::vector<std::int32_t> out;
  const auto add = [&](const std::vector<std::int32_t>& v) { out.insert(out.end(), v.begin(), v.end()); };
  switch (category) {
    case DG_MEMBER_PROP: add(c.props); if (c.base) add(c.base->props); break;
    case DG_MEMBER_EVENT: add(c.events); if (c.base) add(c.base->events); break;
    case DG_MEMBER_METHOD: add(c.methods); if (c.base) add(c.base->methods); break;
    default: break;
  }
  return out;
}

bool declares(const Component& c, std::int32_t category, std::int32_t id) {
  for (std::int32_t v : members(c, category)) {
    if (v == id) return true;
  }
  return false;
}

struct MethodSig {
  std::int32_t id;
  const char* name;
  std::uint32_t min_args, max_args;
  std::uint32_t arg[4];
  std::uint32_t ret;
};

const MethodSig kMethods[] = {
    {DG_METHOD_FOCUS, "focus", 0, 0, {0, 0, 0, 0}, 0},
    {DG_METHOD_SCROLL_TO, "scroll_to", 1, 3, {DG_VALUE_FLOAT, DG_VALUE_FLOAT, DG_VALUE_FLOAT, 0}, 0},
    {DG_METHOD_OPEN, "open", 0, 2, {DG_VALUE_FLOAT, DG_VALUE_FLOAT, 0, 0}, 0},
    {DG_METHOD_CLOSE, "close", 0, 0, {0, 0, 0, 0}, 0},
    {DG_METHOD_TOGGLE, "toggle", 0, 0, {0, 0, 0, 0}, 0},
    {DG_METHOD_SELECT, "select", 0, 1, {DG_VALUE_FLOAT, 0, 0, 0}, 0},
    {DG_METHOD_CLEAR, "clear", 0, 0, {0, 0, 0, 0}, 0},
    {DG_METHOD_REFRESH, "refresh", 0, 0, {0, 0, 0, 0}, 0},
    {DG_METHOD_GET_VALUE, "get_value", 0, 0, {0, 0, 0, 0}, DG_VALUE_FLOAT},
    {DG_METHOD_SORT_BY, "sort_by", 1, 2, {DG_VALUE_FLOAT, DG_VALUE_BOOL, 0, 0}, 0},
    {DG_METHOD_EXPAND, "expand", 0, 1, {DG_VALUE_FLOAT, 0, 0, 0}, 0},
    {DG_METHOD_COLLAPSE, "collapse", 0, 1, {DG_VALUE_FLOAT, 0, 0, 0}, 0},
    {DG_METHOD_ADD_ITEM, "add_item", 0, 1, {DG_VALUE_FLOAT, 0, 0, 0}, 0},
    {DG_METHOD_REMOVE_ITEM, "remove_item", 0, 1, {DG_VALUE_FLOAT, 0, 0, 0}, 0},
    {DG_METHOD_SET_COLUMN_WIDTH, "set_column_width", 1, 2, {DG_VALUE_FLOAT, DG_VALUE_FLOAT, 0, 0}, 0},
};

const MethodSig* find_method(std::int32_t id) {
  for (const MethodSig& m : kMethods) {
    if (m.id == id) return &m;
  }
  if (id >= kMethodUserBase) {
    static MethodSig tmp;  // describes a dynamic method for the caller (UI thread only)
    const std::size_t i = static_cast<std::size_t>(id - kMethodUserBase);
    if (i < dyn_methods().size()) {
      const DynMethod& d = dyn_methods()[i];
      tmp = {id, d.name.c_str(), d.min_args, d.max_args, {DG_VALUE_FLOAT, DG_VALUE_FLOAT, DG_VALUE_FLOAT, DG_VALUE_FLOAT}, d.ret};
      return &tmp;
    }
  }
  return nullptr;
}

struct EventName {
  std::int32_t id;
  const char* name;
};
const EventName kEvents[] = {
    {DG_EVENT_WINDOW_CLOSED, "window_closed"},
    {DG_EVENT_CLICK, "click"},
    {DG_EVENT_ACTION, "action"},
    {DG_EVENT_TEXT_CHANGED, "text_changed"},
    {DG_EVENT_WINDOW_RESIZED, "window_resized"},
    {DG_EVENT_WINDOW_MOVED, "window_moved"},
    {DG_EVENT_WINDOW_MINIMIZED, "window_minimized"},
    {DG_EVENT_WINDOW_MAXIMIZED, "window_maximized"},
    {DG_EVENT_WINDOW_RESTORED, "window_restored"},
    {DG_EVENT_WINDOW_FOCUS_GAINED, "window_focus_gained"},
    {DG_EVENT_WINDOW_FOCUS_LOST, "window_focus_lost"},
    {DG_EVENT_WINDOW_FULLSCREEN_ENTERED, "window_fullscreen_entered"},
    {DG_EVENT_WINDOW_FULLSCREEN_LEFT, "window_fullscreen_left"},
    {DG_EVENT_FOCUS_CHANGED, "focus_changed"},
    {DG_EVENT_TIMER, "timer"},
    {DG_EVENT_USER, "user"},
    {DG_EVENT_CONTEXT_CLICK, "context_click"},
    {DG_EVENT_LIST_SELECT, "list_select"},
    {DG_EVENT_MENU_ACTIVATE, "menu_activate"},
    {DG_EVENT_MENU_DISMISS, "menu_dismiss"},
    {DG_EVENT_VALUE_CHANGED, "value_changed"},
    {DG_EVENT_DIALOG_RESULT, "dialog_result"},
    {DG_EVENT_TAB_SELECT, "tab_select"},
    {DG_EVENT_TREE_SELECT, "tree_select"},
    {DG_EVENT_TREE_EXPAND, "tree_expand"},
    {DG_EVENT_TREE_COLLAPSE, "tree_collapse"},
    {DG_EVENT_TABLE_SELECT, "table_select"},
    {DG_EVENT_TABLE_SORT, "table_sort"},
    {DG_EVENT_SLIDER_CHANGED, "slider_changed"},
    {DG_EVENT_ROW_PART, "row_part"},
    {DG_EVENT_CLOSE_REQUESTED, "close_requested"},
    {DG_EVENT_ANIMATION_FINISHED, "animation_finished"},
    {DG_EVENT_IMAGE_LOADED, "image_loaded"},
    {DG_EVENT_DROP_BEGIN, "drop_begin"},
    {DG_EVENT_DROP_POSITION, "drop_position"},
    {DG_EVENT_DROP_FILE, "drop_file"},
    {DG_EVENT_DROP_TEXT, "drop_text"},
    {DG_EVENT_DROP_COMPLETE, "drop_complete"},
    {DG_EVENT_FILE_DIALOG, "file_dialog"},
    {DG_EVENT_SUBMIT, "submit"},
    {DG_EVENT_BLUR, "blur"},
    {DG_EVENT_ROW_BIND, "row_bind"},
    {DG_EVENT_DRAG, "drag"},
    {DG_EVENT_ROW_RELEASED, "row_released"},
    {DG_EVENT_RESIZED, "resized"},
    {DG_EVENT_KEY, "key"},
    {DG_EVENT_COMPOSITION, "composition"},
    {DG_EVENT_SCROLL, "scroll"},
    {DG_EVENT_CHANGE, "change"},
    {DG_EVENT_ACTIVATE, "activate"},
    {DG_EVENT_SELECT, "select"},
    {DG_EVENT_TOGGLE, "toggle"},
    {DG_EVENT_OPEN, "open"},
    {DG_EVENT_CLOSE, "close"},
    {DG_EVENT_SORT, "sort"},
    {DG_EVENT_RESIZE, "resize"},
    {DG_EVENT_FOCUS, "focus"},
};

struct PropName {
  const char* name;
  std::int32_t id;
};
const PropName kPropNames[] = {
#include "render/prop_names.generated.inc"
};

// ABI 0.26 component-level props: a separate id range, never in the render prop table.
struct CompProp {
  const char* name;
  std::int32_t id;
  std::int32_t vtype;  // DG_VALUE_*
  bool read_only;
};
const CompProp kCompProps[] = {
    {"expanded_keys", DG_PROP_EXPANDED_KEYS, DG_VALUE_TEXT, false},
    {"lazy", DG_PROP_LAZY, DG_VALUE_BOOL, false},
    {"columns", DG_PROP_COLUMNS, DG_VALUE_FLOAT, false},
    {"cell_width", DG_PROP_CELL_WIDTH, DG_VALUE_FLOAT, false},
    {"cell_height", DG_PROP_CELL_HEIGHT, DG_VALUE_FLOAT, false},
    {"min_cell_width", DG_PROP_MIN_CELL_WIDTH, DG_VALUE_FLOAT, false},
    {"gap_cells", DG_PROP_GAP_CELLS, DG_VALUE_FLOAT, false},
    {"orientation", DG_PROP_ORIENTATION, DG_VALUE_ENUM, false},
    {"min", DG_PROP_MIN, DG_VALUE_FLOAT, false},
    {"max", DG_PROP_MAX, DG_VALUE_FLOAT, false},
    {"count", DG_PROP_COUNT, DG_VALUE_FLOAT, true},
    {"selected", DG_PROP_SELECTED, DG_VALUE_FLOAT, true},
    {"placement", DG_PROP_PLACEMENT, DG_VALUE_ENUM, false},
    {"modal", DG_PROP_MODAL, DG_VALUE_BOOL, false},
    {"offset", DG_PROP_OFFSET, DG_VALUE_FLOAT, false},
    {"dismiss", DG_PROP_DISMISS, DG_VALUE_BOOL, false},
    {"open", DG_PROP_OPEN, DG_VALUE_BOOL, false},
    {"close_reason", DG_PROP_CLOSE_REASON, DG_VALUE_FLOAT, true},
    {"tooltip", DG_PROP_TOOLTIP, DG_VALUE_TEXT, false},
    {"delay", DG_PROP_DELAY, DG_VALUE_FLOAT, false},
    {"body", DG_PROP_BODY, DG_VALUE_TEXT, false},
    {"item_text", DG_PROP_ITEM_TEXT, DG_VALUE_TEXT, false},
    {"select_mode", DG_PROP_SELECT_MODE, DG_VALUE_ENUM, false},
    {"selected_rows", DG_PROP_SELECTED_ROWS, DG_VALUE_TEXT, false},
};
const CompProp* comp_prop(std::int32_t id) {
  for (const CompProp& p : kCompProps) {
    if (p.id == id) return &p;
  }
  return nullptr;
}

// Pull provider / ITEMS state of a collection node (UI thread only).
struct Provider {
  dg_provider_fn fn = nullptr;
  void* user = nullptr;
  bool model = false;  // installed by dg_model_attach
  std::shared_ptr<void> owner;  // keeps an ITEMS model alive
  dg_release_fn release = nullptr;  // ABI 0.24: frees `user` with the provider
  Provider() = default;
  Provider(const Provider&) = delete;
  Provider& operator=(const Provider&) = delete;
  ~Provider() {
    if (release != nullptr) release(user);
  }
};
// The provider lives on the node slot (destroyed with it), not in a global map.
Provider* provider_of(dg_node_t* node) {
  NodeSlot* slot = slot_of(node);
  return slot != nullptr ? static_cast<Provider*>(slot->provider.get()) : nullptr;
}

std::int32_t provider_count(dg_node_t* node, const Provider& p) {
  return static_cast<std::int32_t>(p.fn(node, DG_PROVIDER_COUNT, 0, nullptr, -1, p.user));
}

bool collection_kind(const Component* c) {
  return c != nullptr && (c->kind == DG_COMPONENT_LAZY || c->kind == DG_COMPONENT_LIST ||
                          c->kind == DG_COMPONENT_TREE || c->kind == DG_COMPONENT_GRID);
}

std::uint64_t provider_key(dg_node_t* node, const Provider& p, std::int32_t i) {
  return p.fn(node, DG_PROVIDER_KEY, i, nullptr, -1, p.user);
}

// Pushes the provider's count and keys into the lazy pool (all-zero keys = unkeyed).
std::int32_t provider_sync(dg_node_t* node, const Provider& p) {
  const std::int32_t count = provider_count(node, p);
  std::int32_t rc = lazy_set_count(node, coll_rows(node, count));
  if (rc != DG_ERR_OK) return rc;
  if (coll_is_grid(node)) return DG_ERR_OK;
  std::vector<std::uint64_t> keys(static_cast<std::size_t>(count));
  bool any = false;
  for (std::int32_t i = 0; i < count; ++i) {
    keys[static_cast<std::size_t>(i)] = provider_key(node, p, i);
    any = any || keys[static_cast<std::size_t>(i)] != 0;
  }
  return lazy_set_keys(node, any ? keys.data() : nullptr, any ? count : 0);
}

std::int32_t lazy_trampoline(dg_node_t* list, std::int32_t row, dg_node_t* root,
                             std::int32_t built, void* user) {
  Provider* p = static_cast<Provider*>(user);
  if (coll_is_grid(list)) {
    if (root == nullptr) return 0;
    return grid_trampoline(list, row, root, built,
                           [&](std::int32_t op, std::int32_t idx, dg_node_t* cell, std::int32_t b) {
                             return p->fn(list, op, idx, cell, b, p->user);
                           });
  }
  if (root != nullptr && !p->model && table_column_count(list) >= 0) {
    // raw provider on a TABLE: the table builds the row (one box per column), the provider
    // fills each column box with DG_PROVIDER_CELL (built = column | 0x40000000 once built).
    std::vector<dg_node_t*> boxes;
    if (built == -1) {
      table_row_build(list, root, boxes);
    } else {
      table_row_sync(list, root);
      boxes = table_row_boxes(list, root);
    }
    for (std::size_t c = 0; c < boxes.size(); ++c) {
      const std::int32_t b = static_cast<std::int32_t>(c) | (built == -1 ? 0 : 0x40000000);
      p->fn(list, DG_PROVIDER_CELL, row, boxes[c], b, p->user);
    }
    return 0;
  }
  const std::uint64_t r = p->fn(list, root == nullptr ? DG_PROVIDER_TYPE : DG_PROVIDER_BIND, row,
                                root, built, p->user);
  return root == nullptr ? static_cast<std::int32_t>(r) : 0;
}

std::int32_t install_provider(dg_node_t* node, std::unique_ptr<Provider> p) {
  if (node == nullptr) return DG_ERR_INVALID_ARGUMENT;
  NodeSlot* slot = slot_of(node);
  if (slot == nullptr) return DG_ERR_INVALID_HANDLE;
  const Component* c = component_of(*slot);
  if (c != nullptr && c->kind == DG_COMPONENT_TABLE) {  // a table shows its collection in its body
    node = table_body_of(node);
    slot = slot_of_unrestricted(node);
    if (slot == nullptr) return DG_ERR_INVALID_HANDLE;
    c = component_of(*slot);
  }
  if (!collection_kind(c)) return DG_ERR_UNSUPPORTED;
  const std::int32_t rh = coll_row_height(node, slot->row_height > 0 ? slot->row_height : 24);  // DG_PROP_ROW_HEIGHT
  if (p == nullptr) {
    const std::int32_t rc = lazy_set(node, rh, 0, nullptr, nullptr);
    slot->provider.reset();
    return rc;
  }
  const std::int32_t count = provider_count(node, *p);
  if (count < 0) return DG_ERR_INVALID_ARGUMENT;
  Provider* raw = p.get();
  const std::int32_t rc = lazy_set(node, rh, coll_rows(node, count), &lazy_trampoline, raw);
  if (rc != DG_ERR_OK) return rc;
  slot = slot_of(node);  // building rows inside lazy_set may have moved the slot storage
  if (slot == nullptr) return DG_ERR_INVALID_HANDLE;
  slot->provider = std::shared_ptr<void>(p.release(), [](void* q) { delete static_cast<Provider*>(q); });
  return provider_sync(node, *raw);
}

}  // namespace

bool provider_installed(dg_node_t* node) { return provider_of(node) != nullptr; }
bool provider_is_model(dg_node_t* node) {
  const Provider* p = provider_of(node);
  return p != nullptr && p->model;
}
namespace {
bool g_next_is_model = false;
}
void provider_mark_model(dg_node_t*) { g_next_is_model = true; }  // the next set_provider is a model's
std::int32_t provider_reinstall(dg_node_t* node) {
  Provider* p = provider_of(node);
  if (p == nullptr) return DG_ERR_OK;
  NodeSlot* slot = slot_of(node);
  const std::int32_t rh = coll_row_height(node, slot != nullptr && slot->row_height > 0 ? slot->row_height : 24);
  const std::int32_t rc = lazy_set(node, rh, coll_rows(node, provider_count(node, *p)), &lazy_trampoline, p);
  return rc != DG_ERR_OK ? rc : provider_sync(node, *p);
}
std::uint64_t provider_query(dg_node_t* node, std::int32_t op, std::int32_t index) {
  const Provider* p = provider_of(node);
  return p != nullptr ? p->fn(node, op, index, nullptr, -1, p->user) : 0;
}
std::int32_t provider_refresh(dg_node_t* node) {
  if (const Provider* p = provider_of(node)) {
    const std::int32_t rc = provider_sync(node, *p);
    if (rc != DG_ERR_OK) return rc;
    return lazy_rebind(node);
  }
  return DG_ERR_OK;  // no provider: the host drives the body
}

dg_node_t* create(dg_node_t* parent, std::int32_t kind, const char* name, const dg_prop_kv* init,
                  std::int32_t n) {
  if (parent == nullptr || n < 0 || (n > 0 && init == nullptr)) {
    set_last_error("dg_create: invalid parent/init");
    return nullptr;
  }
  const Component* c = kind != DG_COMPONENT_BY_NAME ? find_kind(kind) : find_name(name);
  if (c == nullptr) {
    set_last_error("dg_create: unknown component kind/name");
    return nullptr;
  }
  if (c->kind == DG_COMPONENT_TITLEBAR) {  // the window builds its own node
    dg_node_t* tb = ctl_create(parent, c->kind);
    if (tb == nullptr) return nullptr;
    for (std::int32_t i = 0; i < n; ++i) {
      dg_value v{};
      v.size = sizeof(dg_value);
      v.type = init[i].type;
      v.number = init[i].number;
      v.bits = init[i].bits;
      if (node_set_prop(tb, static_cast<std::uint16_t>(init[i].prop_id), &v) != DG_ERR_OK) {
        set_last_error("dg_create: initial property rejected");
        node_remove(tb);
        return nullptr;
      }
    }
    return tb;
  }
  dg_node_t* node = node_create(parent->app, c->node_type);
  if (node == nullptr) return nullptr;
  if (NodeSlot* slot = slot_of(node)) slot->component_kind = c->kind;
  if (node_insert_before(parent, node, nullptr) != DG_ERR_OK) {
    set_last_error("dg_create: parent is not a live node");
    return nullptr;
  }
  if (const Custom* cu = custom_of(c)) {
    auto st = std::make_shared<CustomState>();
    st->def = cu;
    if (NodeSlot* slot = slot_of(node)) slot->custom = st;
    node_set_class(node, ("dg-" + cu->name).c_str());
    if (cu->create != nullptr && cu->create(node, cu->user) != DG_ERR_OK) {
      set_last_error("dg_create: the component's create callback failed");
      node_remove(node);
      return nullptr;
    }
  }
  if (c->kind == DG_COMPONENT_TABLE) table_build(node);
  if (c->kind == DG_COMPONENT_LIST || c->kind == DG_COMPONENT_TREE || c->kind == DG_COMPONENT_GRID) coll_build(node, c->kind);
  if (c->kind == DG_COMPONENT_CHECKBOX || c->kind == DG_COMPONENT_RADIO ||
      c->kind == DG_COMPONENT_RADIO_GROUP || c->kind == DG_COMPONENT_SWITCH) {
    toggle_build(node, parent, c->kind);
  }
  if (ctl_is_kind(c->kind)) ctl_build(node, c->kind);
  if (c->kind == DG_COMPONENT_POPUP) popup_build(node);
  if (ovl_is_kind(c->kind)) ovl_build(node, parent, c->kind);
  for (std::int32_t i = 0; i < n; ++i) {
    dg_value v{};
    v.size = sizeof(dg_value);
    v.type = init[i].type;
    v.number = init[i].number;
    v.bits = init[i].bits;
    if (node_set_prop(node, static_cast<std::uint16_t>(init[i].prop_id), &v) != DG_ERR_OK) {
      set_last_error("dg_create: initial property rejected");
      node_remove(node);
      return nullptr;
    }
  }
  return node;
}

std::int32_t kind_by_name(const char* name) {
  const Component* c = find_name(name);
  return c != nullptr ? c->kind : DG_ERR_NOT_FOUND;
}

const char* kind_name(std::int32_t kind) {
  const Component* c = find_kind(kind);
  return c != nullptr ? c->name : nullptr;
}

std::int32_t call(dg_node_t* node, std::int32_t method, const dg_value* args, std::int32_t n,
                  dg_value* ret) {
  if (node == nullptr || n < 0 || (n > 0 && args == nullptr)) return DG_ERR_INVALID_ARGUMENT;
  NodeSlot* slot = slot_of(node);
  if (slot == nullptr) return DG_ERR_INVALID_HANDLE;
  const Component* c = component_of(*slot);
  if (c == nullptr || !declares(*c, DG_MEMBER_METHOD, method)) return DG_ERR_UNSUPPORTED;
  if (const Custom* cu = custom_of(c)) {
    for (const CustomMethod& m : cu->methods) {
      if (m.id != method) continue;
      if (static_cast<std::uint32_t>(n) < m.min_args || static_cast<std::uint32_t>(n) > m.max_args) {
        return DG_ERR_INVALID_ARGUMENT;
      }
      if (ret != nullptr) {
        *ret = dg_value{};
        ret->size = sizeof(dg_value);
      }
      return cu->call != nullptr ? cu->call(node, method, args, n, ret, cu->user) : DG_ERR_UNSUPPORTED;
    }
    return method == DG_METHOD_FOCUS ? node_focus(node) : DG_ERR_UNSUPPORTED;
  }
  const MethodSig* sig = find_method(method);
  if (sig == nullptr) return DG_ERR_UNSUPPORTED;
  if (static_cast<std::uint32_t>(n) < sig->min_args || static_cast<std::uint32_t>(n) > sig->max_args) {
    return DG_ERR_INVALID_ARGUMENT;
  }
  if (ret != nullptr) {
    *ret = dg_value{};
    ret->size = sizeof(dg_value);
  }
  if (c->kind == DG_COMPONENT_POPUP && (method == DG_METHOD_OPEN || method == DG_METHOD_CLOSE)) {
    return popup_call(node, method, args, n);
  }
  if (ovl_is_kind(c->kind)) {
    if (method == DG_METHOD_FOCUS) return node_focus(node);
    return ovl_call(node, method, args, n, ret);
  }
  if (slot->toggle) return toggle_call(node, method, args, n, ret);
  if (ctl_is_kind(c->kind) && method == DG_METHOD_GET_VALUE) return ctl_call(node, c->kind, method, ret);
  if (c->kind == DG_COMPONENT_TABLE) {
    if (method == DG_METHOD_FOCUS) return node_focus(table_body_of(node));
    return table_call(node, method, args, n);
  }
  if (c->kind == DG_COMPONENT_LIST || c->kind == DG_COMPONENT_TREE || c->kind == DG_COMPONENT_GRID) {
    if (method == DG_METHOD_FOCUS) return node_focus(node);
    return coll_call(node, c->kind, method, args, n);
  }
  const bool lazy = c->kind == DG_COMPONENT_LAZY;
  switch (method) {
    case DG_METHOD_FOCUS:
      return node_focus(node);
    case DG_METHOD_SCROLL_TO:
      if (lazy) {
        return lazy_scroll_to_row(node, static_cast<std::int32_t>(args[0].number),
                                  n > 1 ? static_cast<std::int32_t>(args[1].number) : 0);
      }
      return node_scroll_to(node, static_cast<std::int32_t>(args[0].number),
                            n > 1 ? static_cast<std::int32_t>(args[1].number) : 0,
                            n > 2 ? static_cast<std::int32_t>(args[2].number) : 0);
    case DG_METHOD_REFRESH: {
      if (const Provider* p = provider_of(node)) {
        const std::int32_t rc = provider_sync(node, *p);
        if (rc != DG_ERR_OK) return rc;
      }
      return lazy_rebind(node);
    }
    default:
      return DG_ERR_UNSUPPORTED;
  }
}

std::int32_t on(dg_node_t* node, std::int32_t event) {
  if (node == nullptr) return DG_ERR_INVALID_ARGUMENT;
  NodeSlot* slot = slot_of(node);
  if (slot == nullptr) return DG_ERR_INVALID_HANDLE;
  const Component* c = component_of(*slot);
  if (c == nullptr || !declares(*c, DG_MEMBER_EVENT, event)) return DG_ERR_UNSUPPORTED;
  return DG_ERR_OK;
}

std::int32_t component_info(std::int32_t kind, dg_component_desc* out) {
  if (out == nullptr) return DG_ERR_INVALID_ARGUMENT;
  const Component* c = find_kind(kind);
  if (c == nullptr) return DG_ERR_NOT_FOUND;
  out->size = sizeof(dg_component_desc);
  out->kind = c->kind;
  out->node_type = c->node_type;
  out->n_props = static_cast<std::uint32_t>(members(*c, DG_MEMBER_PROP).size());
  out->n_events = static_cast<std::uint32_t>(members(*c, DG_MEMBER_EVENT).size());
  out->n_methods = static_cast<std::uint32_t>(members(*c, DG_MEMBER_METHOD).size());
  out->n_parts = static_cast<std::uint32_t>(c->parts.size());
  return DG_ERR_OK;
}

std::int32_t component_decl(std::int32_t kind, std::int32_t category, std::uint32_t index,
                            std::int32_t* out_id, char* buf, std::uint32_t cap,
                            std::uint32_t* out_len) {
  const Component* c = find_kind(kind);
  if (c == nullptr) return DG_ERR_NOT_FOUND;
  if (category == DG_MEMBER_PART) {
    if (index >= c->parts.size()) return DG_ERR_VALUE_OUT_OF_RANGE;
    const std::string s = c->parts[index];
    if (cap > 0 && buf == nullptr) return DG_ERR_INVALID_ARGUMENT;
    if (out_len != nullptr) *out_len = static_cast<std::uint32_t>(s.size());
    if (cap > 0) std::memcpy(buf, s.data(), s.size() < cap ? s.size() : cap);
    if (out_id != nullptr) *out_id = static_cast<std::int32_t>(index);
    return DG_ERR_OK;
  }
  if (category != DG_MEMBER_PROP && category != DG_MEMBER_EVENT && category != DG_MEMBER_METHOD) {
    return DG_ERR_INVALID_ARGUMENT;
  }
  const std::vector<std::int32_t> list = members(*c, category);
  if (index >= list.size()) return DG_ERR_VALUE_OUT_OF_RANGE;
  if (out_id == nullptr) return DG_ERR_INVALID_ARGUMENT;
  *out_id = list[index];
  return DG_ERR_OK;
}

std::int32_t component_supports(std::int32_t kind, std::int32_t category, std::int32_t id) {
  const Component* c = find_kind(kind);
  if (c == nullptr) return DG_ERR_NOT_FOUND;
  if (category != DG_MEMBER_PROP && category != DG_MEMBER_EVENT && category != DG_MEMBER_METHOD) {
    return DG_ERR_INVALID_ARGUMENT;
  }
  return declares(*c, category, id) ? 1 : 0;
}

std::int32_t method_by_name(const char* name) {
  if (name != nullptr) {
    for (const MethodSig& m : kMethods) {
      if (std::strcmp(m.name, name) == 0) return m.id;
    }
    for (std::size_t i = 0; i < dyn_methods().size(); ++i) {
      if (dyn_methods()[i].name == name) return kMethodUserBase + static_cast<std::int32_t>(i);
    }
  }
  return DG_ERR_NOT_FOUND;
}

const char* method_name(std::int32_t method) {
  const MethodSig* m = find_method(method);
  return m != nullptr ? m->name : nullptr;
}

std::int32_t method_info(std::int32_t method, dg_method_desc* out) {
  if (out == nullptr) return DG_ERR_INVALID_ARGUMENT;
  const MethodSig* m = find_method(method);
  if (m == nullptr) return DG_ERR_UNSUPPORTED;
  out->size = sizeof(dg_method_desc);
  out->id = m->id;
  out->min_args = m->min_args;
  out->max_args = m->max_args;
  out->arg0_type = m->arg[0];
  out->arg1_type = m->arg[1];
  out->arg2_type = m->arg[2];
  out->arg3_type = m->arg[3];
  out->ret_type = m->ret;
  return DG_ERR_OK;
}

std::int32_t event_by_name(const char* name) {
  if (name != nullptr) {
    for (const EventName& e : kEvents) {
      if (std::strcmp(e.name, name) == 0) return e.id;
    }
    for (std::size_t i = 0; i < dyn_events().size(); ++i) {
      if (dyn_events()[i].name == name) return kEventUserBase + static_cast<std::int32_t>(i);
    }
  }
  return DG_ERR_NOT_FOUND;
}

const char* event_name(std::int32_t event) {
  for (const EventName& e : kEvents) {
    if (e.id == event) return e.name;
  }
  if (event >= kEventUserBase) {
    const std::size_t i = static_cast<std::size_t>(event - kEventUserBase);
    if (i < dyn_events().size()) return dyn_events()[i].name.c_str();
  }
  return nullptr;
}

std::int32_t set_provider(dg_node_t* node, dg_provider_fn fn, void* user) {
  if (fn == nullptr) return install_provider(node, nullptr);
  auto p = std::make_unique<Provider>();
  p->fn = fn;
  p->user = user;
  p->model = g_next_is_model;
  g_next_is_model = false;
  return install_provider(node, std::move(p));
}

std::int32_t set_provider_ex(dg_node_t* node, dg_provider_fn fn, void* user, dg_release_fn release) {
  if (fn == nullptr) {
    const std::int32_t rc = install_provider(node, nullptr);
    if (release != nullptr) release(user);
    return rc;
  }
  auto p = std::make_unique<Provider>();
  p->fn = fn;
  p->user = user;
  p->release = release;  // a failed install destroys `p`, which releases `user`
  return install_provider(node, std::move(p));
}

void* provider_user_of(dg_node_t* node) {
  const Provider* p = provider_of(node);
  return p != nullptr ? p->user : nullptr;
}

void provider_set_owner(dg_node_t* node, std::shared_ptr<void> owner) {
  if (Provider* p = provider_of(node)) p->owner = std::move(owner);
}

// ITEMS is shorthand for a one-column model (key<TAB>text lines; key defaults to index + 1).
std::int32_t set_items(dg_node_t* node, const char* items) {
  NodeSlot* slot = node != nullptr ? slot_of(node) : nullptr;
  if (node == nullptr) return DG_ERR_INVALID_ARGUMENT;
  if (slot == nullptr) return DG_ERR_INVALID_HANDLE;
  const Component* c = component_of(*slot);
  if (slot->toggle) return toggle_set_items(node, items);
  if (slot->ovl) return ovl_set_items(node, items);
  if (c != nullptr && c->kind == DG_COMPONENT_TABLE) return DG_ERR_UNSUPPORTED;  // columns come from a model
  if (!collection_kind(c) || c->kind == DG_COMPONENT_TREE) return DG_ERR_UNSUPPORTED;
  const std::int32_t col = DG_MODEL_COL_TEXT;
  std::shared_ptr<dg_model_t> model(model_create(&col, 1, 0), [](dg_model_t* m) { model_destroy(m); });
  if (!model) return DG_ERR_INTERNAL;
  model_batch(model.get(), 1);
  const std::string all = items != nullptr ? items : "";
  std::size_t pos = 0;
  std::uint64_t n = 0;
  while (pos < all.size()) {
    std::size_t end = all.find('\n', pos);
    if (end == std::string::npos) end = all.size();
    std::string line = all.substr(pos, end - pos);
    pos = end + 1;
    std::uint64_t key = ++n;
    const std::size_t tab = line.find('\t');
    if (tab != std::string::npos) {
      const std::string k = line.substr(0, tab);
      if (!k.empty() && k.find_first_not_of("0123456789") == std::string::npos) {
        key = std::strtoull(k.c_str(), nullptr, 10);
        line = line.substr(tab + 1);
      }
    }
    if (model_add(model.get(), key, 0) == DG_ERR_OK) model_set_text(model.get(), key, 0, line.c_str());
  }
  model_batch(model.get(), 0);
  const std::int32_t rc = model_attach(node, model.get());
  if (rc == DG_ERR_OK) provider_set_owner(node, model);
  return rc;
}

// Shared by set/get: the node's component must declare the id (kinds validate their own props).
static const Component* declared_comp(dg_node_t* node, std::int32_t id, std::int32_t* rc) {
  NodeSlot* slot = node != nullptr ? slot_of(node) : nullptr;
  if (node == nullptr) { *rc = DG_ERR_INVALID_ARGUMENT; return nullptr; }
  if (slot == nullptr) { *rc = DG_ERR_INVALID_HANDLE; return nullptr; }
  if (comp_prop(id) == nullptr) {
    *rc = id >= DG_PROP_COMPONENT_BASE ? DG_ERR_UNKNOWN_ID : DG_ERR_UNSUPPORTED;
    return nullptr;
  }
  const Component* c = component_of(*slot);
  if (c == nullptr || !declares(*c, DG_MEMBER_PROP, id)) {
    *rc = DG_ERR_UNSUPPORTED;
    return nullptr;
  }
  *rc = DG_ERR_OK;
  return c;
}

static std::int32_t dispatch_set(const Component& c, dg_node_t* node, std::int32_t id, double num,
                                 const std::string& text) {
  if (id == DG_PROP_TOOLTIP) return ovl_prop_set(node, id, num, text);
  if (ovl_is_kind(c.kind)) return ovl_prop_set(node, id, num, text);
  if (id == DG_PROP_SELECT_MODE || id == DG_PROP_SELECTED_ROWS) {
    dg_node_t* body = table_body_of(node);
    if (id == DG_PROP_SELECT_MODE) return list_set_multi(body, num != 0);
    std::vector<std::int32_t> rows;
    for (std::size_t p = 0; p < text.size();) {
      char* end = nullptr;
      const long v = std::strtol(text.c_str() + p, &end, 10);
      if (end == text.c_str() + p) { ++p; continue; }
      rows.push_back(static_cast<std::int32_t>(v));
      p = static_cast<std::size_t>(end - text.c_str());
    }
    return list_set_selected_rows(body, rows);
  }
  if (c.kind == DG_COMPONENT_TABLE && id == DG_PROP_SELECTED)
    return list_set_selected(table_body_of(node), static_cast<std::int32_t>(num));
  if (collection_kind(&c)) return coll_prop_set(node, id, num, text);
  if (c.kind == DG_COMPONENT_POPUP) return popup_prop_set(node, id, num) ? DG_ERR_OK : DG_ERR_UNSUPPORTED;
  return ctl_prop_set(node, id, num);
}

// ---- ABI 0.31: registered kinds ------------------------------------------------------------
namespace {
CustomState* custom_state(dg_node_t* node) {
  NodeSlot* slot = node != nullptr ? slot_of(node) : nullptr;
  return slot != nullptr ? static_cast<CustomState*>(slot->custom.get()) : nullptr;
}
const CustomProp* custom_decl(const CustomState* st, std::int32_t id) {
  if (st == nullptr || st->def == nullptr) return nullptr;
  for (const CustomProp& p : st->def->props) {
    if (p.id == id) return &p;
  }
  return nullptr;
}
}  // namespace

bool custom_prop_set(dg_node_t* node, std::int32_t id, const dg_value* v, const char* text, std::uint32_t len,
                     std::int32_t* rc) {
  CustomState* st = custom_state(node);
  const CustomProp* d = custom_decl(st, id);
  if (d == nullptr) return false;
  const Custom* def = st->def;
  if (d->type == DG_VALUE_TEXT) {
    if (v != nullptr) { *rc = DG_ERR_TYPE_MISMATCH; return true; }
  } else {
    if (v == nullptr || v->type != static_cast<std::uint32_t>(d->type)) { *rc = DG_ERR_TYPE_MISMATCH; return true; }
    if (d->type == DG_VALUE_FLOAT && !(v->number == v->number)) { *rc = DG_ERR_VALUE_OUT_OF_RANGE; return true; }
  }
  const std::string str(d->type == DG_VALUE_TEXT && text != nullptr ? text : "", d->type == DG_VALUE_TEXT ? len : 0);
  if (def->set_prop != nullptr) {
    const std::int32_t r = def->set_prop(node, id, v, d->type == DG_VALUE_TEXT ? str.c_str() : nullptr,
                                         static_cast<std::uint32_t>(str.size()), def->user);
    if (r != DG_ERR_OK) { *rc = r; return true; }
  }
  st = custom_state(node);  // the callback may have touched the node table
  if (st != nullptr) {
    Stored& s = st->vals[id];
    if (d->type == DG_VALUE_TEXT) s.text = str;
    else if (d->type == DG_VALUE_BOOL) s.bits = v->bits != 0 ? 1 : 0;
    else s.number = v->number;
  }
  *rc = DG_ERR_OK;
  return true;
}

std::int32_t component_emit(dg_node_t* node, std::int32_t event, std::int32_t index, std::uint64_t key, float value) {
  if (node == nullptr) return DG_ERR_INVALID_ARGUMENT;
  NodeSlot* slot = slot_of(node);
  if (slot == nullptr) return DG_ERR_INVALID_HANDLE;
  const Component* c = component_of(*slot);
  if (c == nullptr || !declares(*c, DG_MEMBER_EVENT, event)) return DG_ERR_UNSUPPORTED;
  if (slot->state != NodeSlot::State::kLive) return DG_ERR_NO_WINDOW;
  AppImpl* impl = app_of(node->app);
  if (impl == nullptr) return DG_ERR_INVALID_HANDLE;
  dg_event e{};
  e.size = sizeof(dg_event);
  e.kind = static_cast<std::uint32_t>(event);
  e.node = node;
  e.x = index;
  e.index = index;
  e.key = static_cast<std::int64_t>(key);
  e.value = value;
  e.window = impl->windows[slot->window_index]->self_handle;
  impl->pending_events.push_back(e);
  return DG_ERR_OK;
}

namespace {
bool snake_name(const char* n) {
  if (n == nullptr || n[0] < 'a' || n[0] > 'z') return false;
  for (const char* p = n; *p != 0; ++p) {
    if (!((*p >= 'a' && *p <= 'z') || (*p >= '0' && *p <= '9') || *p == '_')) return false;
  }
  return std::strlen(n) <= 48;
}
}  // namespace

std::int32_t register_component(const dg_component_def* def, std::int32_t* out_kind) {
  const auto bad = [](const char* why) {
    set_last_error(std::string("dg_register_component: ") + why);
    return static_cast<std::int32_t>(DG_ERR_INVALID_ARGUMENT);
  };
  if (def == nullptr || def->size < sizeof(dg_component_def)) return bad("def is null or its size is too small");
  if (!snake_name(def->name)) return bad("name must be snake_case ([a-z][a-z0-9_]*)");
  if (find_name(def->name) != nullptr) return bad("name already registered");
  if ((def->n_props > 0 && def->props == nullptr) || (def->n_events > 0 && def->events == nullptr) ||
      (def->n_methods > 0 && def->methods == nullptr)) {
    return bad("declaration array is null");
  }
  Custom cu;
  cu.name = def->name;
  cu.create = def->create;
  cu.set_prop = def->set_prop;
  cu.call = def->call;
  cu.user = def->user;
  std::vector<std::int32_t> props, events, methods;
  const auto dup = [](const std::vector<std::int32_t>& v, std::int32_t id) {
    return std::find(v.begin(), v.end(), id) != v.end();
  };
  // validate everything first, then intern (a rejected def leaves no ids behind)
  for (std::uint32_t i = 0; i < def->n_props; ++i) {
    const dg_prop_decl& p = def->props[i];
    if (p.size < sizeof(dg_prop_decl) || !snake_name(p.name)) return bad("bad prop declaration");
    if (p.type != DG_VALUE_FLOAT && p.type != DG_VALUE_BOOL && p.type != DG_VALUE_TEXT) return bad("prop type must be float/bool/text");
    for (std::uint32_t j = 0; j < i; ++j) {
      if (std::strcmp(def->props[j].name, p.name) == 0) return bad("duplicate prop");
    }
    const std::int32_t have = prop_by_name(p.name);
    if (have >= kPropCustomBase && dyn_props()[static_cast<std::size_t>(have - kPropCustomBase)].type != p.type) {
      return bad("prop already declared with another type");
    }
  }
  for (std::uint32_t i = 0; i < def->n_events; ++i) {
    if (!snake_name(def->events[i])) return bad("bad event name");
    for (std::uint32_t j = 0; j < i; ++j) {
      if (std::strcmp(def->events[j], def->events[i]) == 0) return bad("duplicate event");
    }
  }
  for (std::uint32_t i = 0; i < def->n_methods; ++i) {
    const dg_method_decl& m = def->methods[i];
    if (m.size < sizeof(dg_method_decl) || !snake_name(m.name)) return bad("bad method declaration");
    if (m.min_args > m.max_args || m.max_args > 4) return bad("method args: min <= max <= 4");
    for (std::uint32_t j = 0; j < i; ++j) {
      if (std::strcmp(def->methods[j].name, m.name) == 0) return bad("duplicate method");
    }
  }
  for (std::uint32_t i = 0; i < def->n_props; ++i) {
    const dg_prop_decl& p = def->props[i];
    std::int32_t id = prop_by_name(p.name);
    if (id < 0) {
      dyn_props().push_back({p.name, p.type});
      id = kPropCustomBase + static_cast<std::int32_t>(dyn_props().size()) - 1;
    }
    cu.props.push_back({id, p.type});
    if (!dup(props, id)) props.push_back(id);
  }
  for (std::uint32_t i = 0; i < def->n_events; ++i) {
    std::int32_t id = event_by_name(def->events[i]);
    if (id < 0) {
      dyn_events().push_back({def->events[i]});
      id = kEventUserBase + static_cast<std::int32_t>(dyn_events().size()) - 1;
    }
    if (!dup(events, id)) events.push_back(id);
  }
  for (std::uint32_t i = 0; i < def->n_methods; ++i) {
    const dg_method_decl& m = def->methods[i];
    std::int32_t id = method_by_name(m.name);
    if (id < 0) {
      dyn_methods().push_back({m.name, m.min_args, m.max_args, m.ret_type});
      id = kMethodUserBase + static_cast<std::int32_t>(dyn_methods().size()) - 1;
    }
    cu.methods.push_back({id, m.min_args, m.max_args, m.ret_type});
    if (!dup(methods, id)) methods.push_back(id);
  }
  const std::int32_t kind = DG_COMPONENT_USER_BASE + static_cast<std::int32_t>(customs().size());
  customs().push_back(std::move(cu));
  Custom& stored = customs().back();
  stored.comp = Component{kind, stored.name.c_str(), DG_NODE_TYPE_BOX, &node_base(), props, events, methods, {}};
  if (out_kind != nullptr) *out_kind = kind;
  return DG_ERR_OK;
}

std::int32_t comp_prop_set(dg_node_t* node, std::int32_t id, const dg_value* v, const char* text,
                           std::uint32_t len) {
  {
    std::int32_t crc = DG_ERR_OK;
    if (custom_prop_set(node, id, v, text, len, &crc)) return crc;
  }
  std::int32_t rc = DG_ERR_OK;
  const Component* c = declared_comp(node, id, &rc);
  if (c == nullptr) return rc;
  const CompProp* p = comp_prop(id);
  if (p->read_only && !(id == DG_PROP_SELECTED && (c->kind == DG_COMPONENT_TABLE || c->kind == DG_COMPONENT_LIST || c->kind == DG_COMPONENT_TREE))) return DG_ERR_UNSUPPORTED;
  if (p->vtype == DG_VALUE_TEXT) {
    if (v != nullptr) return DG_ERR_TYPE_MISMATCH;
    return dispatch_set(*c, node, id, 0, std::string(text != nullptr ? text : "", len));
  }
  if (v == nullptr) return DG_ERR_TYPE_MISMATCH;
  if (v->type != static_cast<std::uint32_t>(p->vtype)) return DG_ERR_TYPE_MISMATCH;
  const double num = (p->vtype == DG_VALUE_BOOL || p->vtype == DG_VALUE_ENUM) ? static_cast<double>(v->bits) : static_cast<double>(v->number);
  if (p->vtype == DG_VALUE_FLOAT && !(num == num)) return DG_ERR_VALUE_OUT_OF_RANGE;
  return dispatch_set(*c, node, id, num, std::string());
}

std::int32_t node_get_prop(dg_node_t* node, std::int32_t id, dg_value* out) {
  if (const CustomProp* d = custom_decl(custom_state(node), id)) {
    if (out == nullptr) return DG_ERR_INVALID_ARGUMENT;
    if (d->type == DG_VALUE_TEXT) return DG_ERR_TYPE_MISMATCH;
    const Stored& s = custom_state(node)->vals[id];
    *out = dg_value{};
    out->size = sizeof(dg_value);
    out->type = static_cast<std::uint32_t>(d->type);
    if (d->type == DG_VALUE_BOOL) out->bits = s.bits;
    else out->number = s.number;
    return DG_ERR_OK;
  }
  std::int32_t rc = DG_ERR_OK;
  const Component* c = declared_comp(node, id, &rc);
  if (c == nullptr) return rc;
  if (out == nullptr) return DG_ERR_INVALID_ARGUMENT;
  const CompProp* p = comp_prop(id);
  if (p->vtype == DG_VALUE_TEXT) return DG_ERR_TYPE_MISMATCH;
  double num = 0;
  std::string unused;
  if (ovl_is_kind(c->kind)) rc = ovl_prop_get(node, id, &num, &unused);
  else if (c->kind == DG_COMPONENT_POPUP) rc = popup_prop_get(node, id, &num) ? DG_ERR_OK : DG_ERR_UNSUPPORTED;
  else if (id == DG_PROP_SELECT_MODE) { num = list_get_multi(table_body_of(node)) ? 1 : 0; rc = DG_ERR_OK; }
  else if (c->kind == DG_COMPONENT_TABLE && id == DG_PROP_SELECTED) { num = list_get_selected(table_body_of(node)); rc = DG_ERR_OK; }
  else rc = collection_kind(c) ? coll_prop_get(node, id, &num, &unused) : ctl_prop_get(node, id, &num);
  if (rc != DG_ERR_OK) return rc;
  *out = dg_value{};
  out->size = sizeof(dg_value);
  out->type = static_cast<std::uint32_t>(p->vtype);
  if (p->vtype == DG_VALUE_BOOL || p->vtype == DG_VALUE_ENUM) out->bits = static_cast<std::uint32_t>(num);
  else out->number = static_cast<float>(num);
  return DG_ERR_OK;
}

std::int32_t node_get_prop_text(dg_node_t* node, std::int32_t id, char* buf, std::uint32_t cap,
                                std::uint32_t* out_len) {
  if (const CustomProp* d = custom_decl(custom_state(node), id)) {
    if (cap > 0 && buf == nullptr) return DG_ERR_INVALID_ARGUMENT;
    if (d->type != DG_VALUE_TEXT) return DG_ERR_TYPE_MISMATCH;
    const std::string& t = custom_state(node)->vals[id].text;
    if (out_len != nullptr) *out_len = static_cast<std::uint32_t>(t.size());
    if (cap > 0) std::memcpy(buf, t.data(), std::min<std::size_t>(cap, t.size()));
    return DG_ERR_OK;
  }
  std::int32_t rc = DG_ERR_OK;
  const Component* c = declared_comp(node, id, &rc);
  if (c == nullptr) return rc;
  if (cap > 0 && buf == nullptr) return DG_ERR_INVALID_ARGUMENT;
  if (comp_prop(id)->vtype != DG_VALUE_TEXT) return DG_ERR_TYPE_MISMATCH;
  double num = 0;
  std::string o;
  if (id == DG_PROP_SELECTED_ROWS) {
    std::vector<std::int32_t> rows;
    rc = list_get_selected_rows(table_body_of(node), rows);
    for (std::size_t i = 0; i < rows.size(); ++i) o += (i ? "," : "") + std::to_string(rows[i]);
  } else {
    rc = coll_prop_get(node, id, &num, &o);
  }
  if (rc != DG_ERR_OK) return rc;
  if (out_len != nullptr) *out_len = static_cast<std::uint32_t>(o.size());
  if (cap > 0) std::memcpy(buf, o.data(), std::min<std::size_t>(cap, o.size()));
  return DG_ERR_OK;
}

const char* prop_name(std::int32_t id) {
  if (const CompProp* p = comp_prop(id)) return p->name;
  if (id >= kPropCustomBase) {
    const std::size_t i = static_cast<std::size_t>(id - kPropCustomBase);
    return i < dyn_props().size() ? dyn_props()[i].name.c_str() : nullptr;
  }
  for (const PropName& e : kPropNames) {
    if (e.id == id) return e.name;
  }
  return nullptr;
}

std::int32_t prop_type(std::int32_t id) {
  if (const CompProp* p = comp_prop(id)) return p->vtype;
  if (id >= kPropCustomBase) {
    const std::size_t i = static_cast<std::size_t>(id - kPropCustomBase);
    return i < dyn_props().size() ? dyn_props()[i].type : DG_ERR_NOT_FOUND;
  }
  return prop_name(id) != nullptr ? DG_ERR_UNSUPPORTED : DG_ERR_NOT_FOUND;
}

std::int32_t prop_by_name(const char* name) {
  if (name != nullptr) {
    for (const CompProp& p : kCompProps) {
      if (std::strcmp(p.name, name) == 0) return p.id;
    }
    for (const PropName& e : kPropNames) {
      if (std::strcmp(e.name, name) == 0) return e.id;
    }
    for (std::size_t i = 0; i < dyn_props().size(); ++i) {
      if (dyn_props()[i].name == name) return kPropCustomBase + static_cast<std::int32_t>(i);
    }
  }
  return DG_ERR_NOT_FOUND;
}

}  // namespace dg::abi
