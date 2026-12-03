// ABI 0.2 enterprise features: app shortcuts, app-wide images, rich
// list/tree/table rows, the menu bar, and the menu/dialog *_ex variants.
// Each entry point validates its C arguments, builds the runtime's C++
// values and calls dg::App/dg::Window (src/app), mapping Status to DG_ERR_*.

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "abi_impl.h"
#include "abi_internal.h"
#include "drawgui/app/limits.h"

namespace dg::abi {
namespace {

constexpr std::uint32_t kMaxMenuItems = dg::limits::kMaxMenuItems;
constexpr std::uint32_t kMaxDialogButtons = dg::limits::kMaxDialogButtons;
constexpr std::uint32_t kMaxItems = dg::limits::kMaxDataItems;
constexpr std::uint32_t kMaxRowActions = 8;

struct Resolved {
  NodeSlot* slot = nullptr;
  AppImpl* impl = nullptr;
  dg::Window* window = nullptr;
  std::int32_t status = DG_ERR_OK;
};

// A live node (of `type_id`, unless 0), or the DG_ERR_* saying why not.
Resolved resolve(dg_node_t* node_h, std::uint16_t type_id) {
  Resolved out;
  out.slot = slot_of(node_h);
  if (out.slot == nullptr) {
    out.status = slot_refused_reentrant() ? DG_ERR_REENTRANT : DG_ERR_INVALID_HANDLE;
    return out;
  }
  if (out.slot->state != NodeSlot::State::kLive) {
    out.status = DG_ERR_NO_WINDOW;
    return out;
  }
  if (type_id != 0 && out.slot->type_id != type_id) {
    out.status = DG_ERR_UNSUPPORTED;
    return out;
  }
  out.impl = app_of(node_h->app);
  out.window = out.impl->windows[out.slot->window_index]->window;
  return out;
}

std::string text_or_empty(const char* text) {
  return text == nullptr ? std::string() : std::string(text);
}

std::string text_at(const char* const* texts, std::size_t i) {
  return texts == nullptr ? std::string() : text_or_empty(texts[i]);
}

dg::ImageId image_at(const std::uint32_t* icons, std::size_t i) {
  if (icons == nullptr || icons[i] > 0xFFFFU) {
    return dg::ImageId{};
  }
  return dg::ImageId{static_cast<std::uint16_t>(icons[i])};
}

// Gives `owner` one reference per valid id in `ids` (taken before the old ones
// are dropped, so ids present in both never touch zero).
void hold_images(dg::ImageCatalog& catalog, std::vector<dg::ImageId>& owner,
                 const std::vector<dg::ImageId>& ids) {
  std::vector<dg::ImageId> next;
  next.reserve(ids.size());
  for (const dg::ImageId id : ids) {
    if (id.is_valid() && catalog.retain(id)) {
      next.push_back(id);
    }
  }
  for (const dg::ImageId id : owner) {
    (void)catalog.release(id);
  }
  owner = std::move(next);
}

std::optional<bool> check_of(std::uint32_t bits, std::uint32_t checkable, std::uint32_t checked) {
  if ((bits & (checkable | checked)) == 0U) {
    return std::nullopt;
  }
  return (bits & checked) != 0U;
}

dg::MenuEntry menu_entry(const char* label, const char* shortcut, std::uint32_t bits,
                         std::int32_t command) {
  dg::MenuEntry item;
  item.text = text_or_empty(label);
  item.separator = (bits & DG_MENU_ITEM_SEPARATOR) != 0U;
  item.disabled = (bits & DG_MENU_ITEM_DISABLED) != 0U;
  item.checked = check_of(bits, DG_MENU_ITEM_CHECKABLE, DG_MENU_ITEM_CHECKED);
  item.shortcut_label = text_or_empty(shortcut);
  item.command = command;
  return item;
}

dg::ImageId command_icon(dg_app_t* app, std::int32_t command) {
  const AppImpl* impl = app_of(app);
  if (impl == nullptr || command == 0) {
    return dg::ImageId{};
  }
  const auto found = impl->command_icons.find(command);
  return found == impl->command_icons.end() ? dg::ImageId{} : found->second;
}

std::int32_t bool_or_error(const dg::Expected<bool, dg::Status>& result) {
  return result ? (result.value() ? 1 : 0) : to_error_code(result.error());
}

std::optional<dg::Color> tint_of(std::uint32_t argb) {
  if ((argb >> 24U) == 0U) {
    return std::nullopt;
  }
  return dg::Color::from_argb(argb);
}

std::int32_t image_result(const dg::Expected<dg::ImageId, dg::AppError>& loaded,
                          const char* function) {
  if (!loaded) {
    set_last_error(std::string(function) + ": " + loaded.error().message);
    return to_error_code(loaded.error().status);
  }
  return loaded.value().value;
}

std::string& chord_label_storage() {
  static thread_local std::string buffer;
  return buffer;
}

}  // namespace

// -- Shortcuts ---------------------------------------------------------------

std::int32_t app_add_shortcut(dg_app_t* app, const char* chord, std::uint16_t action_id) {
  AppImpl* impl = app_of(app);
  if (impl == nullptr) {
    return DG_ERR_INVALID_HANDLE;
  }
  if (chord == nullptr) {
    return DG_ERR_INVALID_ARGUMENT;
  }
  return to_error_code(impl->app.add_shortcut(chord, action_id));
}

std::int32_t window_add_shortcut(dg_node_t* scope, const char* chord, std::uint16_t action_id) {
  const Resolved r = resolve(scope, 0);
  if (r.status != DG_ERR_OK) {
    return r.status;
  }
  if (chord == nullptr) {
    return DG_ERR_INVALID_ARGUMENT;
  }
  return to_error_code(r.window->add_shortcut(r.slot->node_id, chord, action_id));
}

std::int32_t app_remove_shortcut(dg_app_t* app, const char* chord) {
  AppImpl* impl = app_of(app);
  if (impl == nullptr) {
    return DG_ERR_INVALID_HANDLE;
  }
  if (chord == nullptr) {
    return DG_ERR_INVALID_ARGUMENT;
  }
  return to_error_code(impl->app.remove_shortcut(chord));
}

const char* chord_label(dg_app_t* app, const char* chord) {
  AppImpl* impl = app_of(app);
  if (impl == nullptr || chord == nullptr) {
    set_last_error("dg_chord_label: invalid argument");
    return nullptr;
  }
  dg::Expected<std::string, dg::Status> label = impl->app.chord_label(chord);
  if (!label) {
    set_last_error("dg_chord_label: the chord has no label");
    return nullptr;
  }
  std::string& buffer = chord_label_storage();
  buffer = std::move(label.value());
  return buffer.c_str();
}

// -- Images ------------------------------------------------------------------

std::int32_t app_load_image(dg_app_t* app, const void* bytes, std::uint32_t len,
                            std::uint32_t svg_tint_argb) {
  AppImpl* impl = app_of(app);
  if (impl == nullptr) {
    return DG_ERR_INVALID_HANDLE;
  }
  return image_result(impl->app.load_image(static_cast<const std::uint8_t*>(bytes), len,
                                           tint_of(svg_tint_argb)),
                      "dg_app_load_image");
}

std::int32_t app_release_image(dg_app_t* app, std::int32_t image_id) {
  AppImpl* impl = app_of(app);
  if (impl == nullptr) {
    return DG_ERR_INVALID_HANDLE;
  }
  if (image_id <= 0 || image_id > 0xFFFF ||
      !impl->app.images().release(dg::ImageId{static_cast<std::uint16_t>(image_id)})) {
    return DG_ERR_INVALID_ARGUMENT;
  }
  return DG_ERR_OK;
}

std::int32_t app_retain_image(dg_app_t* app, std::int32_t image_id) {
  AppImpl* impl = app_of(app);
  if (impl == nullptr) {
    return DG_ERR_INVALID_HANDLE;
  }
  if (image_id <= 0 || image_id > 0xFFFF ||
      !impl->app.images().retain(dg::ImageId{static_cast<std::uint16_t>(image_id)})) {
    return DG_ERR_INVALID_ARGUMENT;
  }
  return DG_ERR_OK;
}

std::int32_t node_set_icon(dg_node_t* node_h, std::int32_t image_id) {
  const Resolved r = resolve(node_h, DG_NODE_TYPE_BUTTON);
  if (r.status != DG_ERR_OK) {
    return r.status;
  }
  if (image_id < 0 || image_id > 0xFFFF) {
    return DG_ERR_INVALID_ARGUMENT;
  }
  const dg::ImageId id{static_cast<std::uint16_t>(image_id)};
  if (id.is_valid() && !r.impl->app.images().retain(id)) {
    return DG_ERR_INVALID_ARGUMENT;
  }
  const std::int32_t status = to_error_code(r.window->set_icon(r.slot->node_id, id));
  if (id.is_valid()) {
    if (status != DG_ERR_OK) {
      (void)r.impl->app.images().release(id);
      return status;
    }
  } else if (status != DG_ERR_OK) {
    return status;
  }
  if (r.slot->icon_ref.is_valid()) {
    (void)r.impl->app.images().release(r.slot->icon_ref);
  }
  r.slot->icon_ref = id;
  return DG_ERR_OK;
}

// Swaps the reference a slot holds at `index` of row_refs for `id` (already
// retained by the caller); the previous one is released.
void swap_item_ref(AppImpl& impl, NodeSlot& slot, std::size_t index, dg::ImageId id) {
  if (slot.row_refs.size() <= index) {
    slot.row_refs.resize(index + 1);
  }
  if (slot.row_refs[index].is_valid()) {
    (void)impl.app.images().release(slot.row_refs[index]);
  }
  slot.row_refs[index] = id;
}

// A retained ImageId for an image_id argument (0 = none); false = unknown id.
bool retain_image_arg(AppImpl& impl, std::int32_t image_id, dg::ImageId& out) {
  out = dg::ImageId{};
  if (image_id < 0 || image_id > 0xFFFF) {
    return false;
  }
  const dg::ImageId id{static_cast<std::uint16_t>(image_id)};
  if (id.is_valid() && !impl.app.images().retain(id)) {
    return false;
  }
  out = id;
  return true;
}

dg_node_t* titlebar_create(dg_window_t* window_h, dg_node_t* parent, const char* title,
                           std::int32_t icon_image, std::uint32_t flags) {
  WindowImpl* window = window_of(window_h);
  if (window == nullptr) {
    set_last_error("dg_titlebar_create: invalid window handle");
    return nullptr;
  }
  AppImpl* impl = app_of(window_h->app);
  dg::NodeId parent_id;
  if (parent != nullptr) {
    const NodeSlot* slot = slot_of(parent);
    if (slot == nullptr || parent->app != window_h->app ||
        slot->state != NodeSlot::State::kLive || slot->window_index != window->self_index) {
      set_last_error("dg_titlebar_create: parent is not a live node of this window");
      return nullptr;
    }
    parent_id = slot->node_id;
  } else if (window->window->root().has_value()) {
    parent_id = *window->window->root();
  } else {
    set_last_error("dg_titlebar_create: the window has no root node yet");
    return nullptr;
  }
  dg::ImageId icon;
  if (!retain_image_arg(*impl, icon_image, icon)) {
    set_last_error("dg_titlebar_create: unknown icon image id");
    return nullptr;
  }
  dg::Window::TitlebarSpec spec;
  spec.title = text_or_empty(title);
  spec.icon = icon;
  spec.minimize = (flags & DG_TITLEBAR_NO_MINIMIZE) == 0U;
  spec.maximize = (flags & DG_TITLEBAR_NO_MAXIMIZE) == 0U;
  const dg::Expected<dg::Window::TitlebarNodes, dg::Status> made =
      window->window->titlebar_create(parent_id, spec);
  if (!made) {
    if (icon.is_valid()) {
      (void)impl->app.images().release(icon);
    }
    set_last_error(made.error() == dg::Status::kAlreadyAttached
                       ? "dg_titlebar_create: the window already has a title bar"
                       : "dg_titlebar_create: could not build the title bar");
    return nullptr;
  }
  dg_node_t* handle = adopt_node(window_h->app, window->self_index, made.value().root,
                                 DG_NODE_TYPE_BOX);
  slot_of(handle)->icon_ref = icon;
  return handle;
}

dg_node_t* titlebar_slot(dg_node_t* titlebar_h) {
  const Resolved r = resolve(titlebar_h, DG_NODE_TYPE_BOX);
  if (r.status != DG_ERR_OK) {
    set_last_error("dg_titlebar_slot: not a live title bar");
    return nullptr;
  }
  const std::optional<dg::NodeId> slot = r.window->titlebar_slot(r.slot->node_id);
  if (!slot.has_value()) {
    set_last_error("dg_titlebar_slot: not a live title bar");
    return nullptr;
  }
  return adopt_node(titlebar_h->app, r.slot->window_index, *slot, DG_NODE_TYPE_BOX);
}

std::int32_t titlebar_set_title(dg_node_t* titlebar_h, const char* utf8) {
  const Resolved r = resolve(titlebar_h, DG_NODE_TYPE_BOX);
  if (r.status != DG_ERR_OK) {
    return r.status;
  }
  if (!r.window->titlebar_slot(r.slot->node_id).has_value()) {
    return DG_ERR_UNSUPPORTED;
  }
  return to_error_code(r.window->titlebar_set_title(text_or_empty(utf8)));
}

std::int32_t titlebar_set_icon(dg_node_t* titlebar_h, std::int32_t image_id) {
  const Resolved r = resolve(titlebar_h, DG_NODE_TYPE_BOX);
  if (r.status != DG_ERR_OK) {
    return r.status;
  }
  if (!r.window->titlebar_slot(r.slot->node_id).has_value()) {
    return DG_ERR_UNSUPPORTED;
  }
  dg::ImageId id;
  if (!retain_image_arg(*r.impl, image_id, id)) {
    return DG_ERR_INVALID_ARGUMENT;
  }
  const std::int32_t status = to_error_code(r.window->titlebar_set_icon(id));
  if (status != DG_ERR_OK) {
    if (id.is_valid()) {
      (void)r.impl->app.images().release(id);
    }
    return status;
  }
  if (r.slot->icon_ref.is_valid()) {
    (void)r.impl->app.images().release(r.slot->icon_ref);
  }
  r.slot->icon_ref = id;
  return DG_ERR_OK;
}

std::int32_t node_set_item_icon(dg_node_t* node_h, std::int32_t index, std::int32_t image_id) {
  const Resolved r = resolve(node_h, 0);
  if (r.status != DG_ERR_OK) {
    return r.status;
  }
  const std::uint16_t type = r.slot->type_id;
  if (type != DG_NODE_TYPE_TABS && type != DG_NODE_TYPE_DROPDOWN &&
      type != DG_NODE_TYPE_TEXT_FIELD) {
    return DG_ERR_UNSUPPORTED;
  }
  if (index < 0) {
    return DG_ERR_INVALID_ARGUMENT;
  }
  dg::ImageId id;
  if (!retain_image_arg(*r.impl, image_id, id)) {
    return DG_ERR_INVALID_ARGUMENT;
  }
  const std::int32_t status = to_error_code(r.window->set_item_icon(r.slot->node_id, index, id));
  if (status != DG_ERR_OK) {
    if (id.is_valid()) {
      (void)r.impl->app.images().release(id);
    }
    return status == DG_ERR_VALUE_OUT_OF_RANGE ? DG_ERR_INVALID_ARGUMENT : status;
  }
  swap_item_ref(*r.impl, *r.slot, static_cast<std::size_t>(index), id);
  return DG_ERR_OK;
}

std::int32_t app_set_command_icon(dg_app_t* app, std::int32_t command, std::int32_t image_id) {
  AppImpl* impl = app_of(app);
  if (impl == nullptr) {
    return DG_ERR_INVALID_HANDLE;
  }
  if (command == 0) {
    return DG_ERR_INVALID_ARGUMENT;
  }
  dg::ImageId id;
  if (!retain_image_arg(*impl, image_id, id)) {
    return DG_ERR_INVALID_ARGUMENT;
  }
  const auto found = impl->command_icons.find(command);
  if (found != impl->command_icons.end()) {
    (void)impl->app.images().release(found->second);
    impl->command_icons.erase(found);
  }
  if (id.is_valid()) {
    impl->command_icons[command] = id;
  }
  return DG_ERR_OK;
}

std::int32_t app_set_image_cache_limit(dg_app_t* app, std::uint64_t bytes) {
  AppImpl* impl = app_of(app);
  if (impl == nullptr) {
    return DG_ERR_INVALID_HANDLE;
  }
  impl->app.images().set_cache_limit(static_cast<std::size_t>(bytes));
  return DG_ERR_OK;
}

std::int32_t app_load_image_file(dg_app_t* app, const char* path, std::uint32_t svg_tint_argb) {
  AppImpl* impl = app_of(app);
  if (impl == nullptr) {
    return DG_ERR_INVALID_HANDLE;
  }
  if (path == nullptr) {
    return DG_ERR_INVALID_ARGUMENT;
  }
  return image_result(impl->app.load_image_file(path, tint_of(svg_tint_argb)),
                      "dg_app_load_image_file");
}

namespace {

dg::SvgOptions image_options(std::uint32_t svg_tint_argb, std::int32_t max_dimension,
                             std::uint32_t flags) {
  dg::SvgOptions options;
  options.tint = tint_of(svg_tint_argb);
  options.max_dimension = max_dimension;
  options.keep_colors = (flags & DG_IMAGE_LOAD_KEEP_COLORS) != 0U;
  return options;
}

}  // namespace

std::int32_t app_load_image_ex(dg_app_t* app, const void* bytes, std::uint32_t len,
                               std::uint32_t svg_tint_argb, std::int32_t max_dimension,
                               std::uint32_t flags) {
  AppImpl* impl = app_of(app);
  if (impl == nullptr) {
    return DG_ERR_INVALID_HANDLE;
  }
  if (bytes == nullptr || len == 0 || max_dimension < 0 ||
      (flags & ~(DG_IMAGE_LOAD_ASYNC | DG_IMAGE_LOAD_KEEP_COLORS)) != 0U) {
    return DG_ERR_INVALID_ARGUMENT;
  }
  const dg::SvgOptions options = image_options(svg_tint_argb, max_dimension, flags);
  const auto* data = static_cast<const std::uint8_t*>(bytes);
  if ((flags & DG_IMAGE_LOAD_ASYNC) == 0U) {
    auto decoded = impl->app.images().decode_any(data, len, options);
    if (!decoded) {
      set_last_error("dg_app_load_image_ex: " + decoded.error().message);
      return DG_ERR_INVALID_ARGUMENT;
    }
    return decoded.value().value;
  }
  if (impl->next_image_token > 0x7FFFFFFFULL) {
    return DG_ERR_OOM;
  }
  const std::uint64_t token = impl->next_image_token++;
  impl->app_image_requests.insert(token);
  impl->app.images().decode_async(data, len, options, token,
                                  [waker = impl->app.waker()]() { (void)waker.wake(); });
  return static_cast<std::int32_t>(token);
}

std::int32_t app_load_image_file_ex(dg_app_t* app, const char* path,
                                    std::uint32_t svg_tint_argb, std::int32_t max_dimension,
                                    std::uint32_t flags) {
  AppImpl* impl = app_of(app);
  if (impl == nullptr) {
    return DG_ERR_INVALID_HANDLE;
  }
  if (path == nullptr || max_dimension < 0 || (flags & ~DG_IMAGE_LOAD_KEEP_COLORS) != 0U) {
    return DG_ERR_INVALID_ARGUMENT;
  }
  auto decoded =
      impl->app.images().decode_file(path, image_options(svg_tint_argb, max_dimension, flags));
  if (!decoded) {
    set_last_error("dg_app_load_image_file_ex: " + decoded.error().message);
    return DG_ERR_INVALID_ARGUMENT;
  }
  return decoded.value().value;
}

// -- Rich rows ---------------------------------------------------------------

std::int32_t list_set_rows(dg_node_t* node_h, const char* const* texts,
                           const char* const* secondaries, const std::uint32_t* icons,
                           const std::uint32_t* flags, const std::uint32_t* trailing_actions,
                           std::uint32_t count, std::int32_t item_height) {
  const Resolved r = resolve(node_h, DG_NODE_TYPE_LIST);
  if (r.status != DG_ERR_OK) {
    return r.status;
  }
  if ((count > 0 && texts == nullptr) || count > kMaxItems || item_height < 0) {
    return DG_ERR_INVALID_ARGUMENT;
  }
  std::vector<dg::RowItem> rows;
  rows.reserve(count);
  for (std::uint32_t i = 0; i < count; ++i) {
    dg::RowItem row;
    row.text = text_at(texts, i);
    row.secondary = text_at(secondaries, i);
    row.icon = image_at(icons, i);
    row.check = check_of(flags == nullptr ? 0U : flags[i], DG_ROW_CHECKABLE, DG_ROW_CHECKED);
    const std::uint32_t actions = trailing_actions == nullptr ? 0U : trailing_actions[i];
    if (actions > kMaxRowActions) {
      return DG_ERR_VALUE_OUT_OF_RANGE;
    }
    row.trailing_actions = static_cast<std::uint8_t>(actions);
    rows.push_back(std::move(row));
  }
  std::vector<dg::ImageId> ids;
  for (const dg::RowItem& row : rows) {
    ids.push_back(row.icon);
  }
  const std::int32_t status = to_error_code(
      r.window->list(r.slot->node_id).value().set_rows(std::move(rows), item_height));
  if (status == DG_ERR_OK) {
    hold_images(r.impl->app.images(), r.slot->row_refs, ids);
  }
  return status;
}

std::int32_t list_set_row_actions(dg_node_t* node_h, const std::uint32_t* icons,
                                  const char* const* tooltips, std::uint32_t count) {
  const Resolved r = resolve(node_h, DG_NODE_TYPE_LIST);
  if (r.status != DG_ERR_OK) {
    return r.status;
  }
  if (count > kMaxRowActions) {
    return DG_ERR_INVALID_ARGUMENT;
  }
  std::vector<dg::RowAction> actions;
  actions.reserve(count);
  for (std::uint32_t i = 0; i < count; ++i) {
    actions.push_back(dg::RowAction{image_at(icons, i), text_at(tooltips, i)});
  }
  std::vector<dg::ImageId> ids;
  for (const dg::RowAction& action : actions) {
    ids.push_back(action.icon);
  }
  const std::int32_t status = to_error_code(
      r.window->list(r.slot->node_id).value().set_row_actions(std::move(actions)));
  if (status == DG_ERR_OK) {
    hold_images(r.impl->app.images(), r.slot->action_refs, ids);
  }
  return status;
}

std::int32_t list_row_checked(dg_node_t* node_h, std::int32_t row) {
  const Resolved r = resolve(node_h, DG_NODE_TYPE_LIST);
  if (r.status != DG_ERR_OK) {
    return r.status;
  }
  return bool_or_error(r.window->list(r.slot->node_id).value().row_checked(row));
}

std::int32_t tree_set_items_ex(dg_node_t* node_h, const char* const* labels,
                               const std::int32_t* depths, const std::uint32_t* flags,
                               const std::uint32_t* icons, const char* const* secondaries,
                               std::uint32_t count) {
  const Resolved r = resolve(node_h, DG_NODE_TYPE_TREE);
  if (r.status != DG_ERR_OK) {
    return r.status;
  }
  if ((count > 0 && (labels == nullptr || depths == nullptr)) || count > kMaxItems) {
    return DG_ERR_INVALID_ARGUMENT;
  }
  std::vector<dg::TreeEntry> items;
  items.reserve(count);
  int previous = -1;
  for (std::uint32_t i = 0; i < count; ++i) {
    const int depth = depths[i];
    if (depth < 0 || depth > previous + 1) {
      set_last_error("dg_tree_set_items_ex: item " + std::to_string(i) +
                     " is more than one level deeper than the item before it");
      return DG_ERR_INVALID_ARGUMENT;
    }
    previous = depth;
    const std::uint32_t bits = flags == nullptr ? 0U : flags[i];
    dg::TreeEntry item;
    item.label = text_or_empty(labels[i]);
    item.depth = depth;
    item.expanded = (bits & DG_TREE_ITEM_EXPANDED) != 0U;
    item.icon = image_at(icons, i);
    item.secondary = text_at(secondaries, i);
    item.check = check_of(bits, DG_TREE_ITEM_CHECKABLE, DG_TREE_ITEM_CHECKED);
    items.push_back(std::move(item));
  }
  std::vector<dg::ImageId> ids;
  for (const dg::TreeEntry& item : items) {
    ids.push_back(item.icon);
  }
  const std::int32_t status =
      to_error_code(r.window->tree(r.slot->node_id).value().set_items(std::move(items)));
  if (status == DG_ERR_OK) {
    hold_images(r.impl->app.images(), r.slot->row_refs, ids);
  }
  return status;
}

std::int32_t tree_row_checked(dg_node_t* node_h, std::int32_t index) {
  const Resolved r = resolve(node_h, DG_NODE_TYPE_TREE);
  if (r.status != DG_ERR_OK) {
    return r.status;
  }
  return bool_or_error(r.window->tree(r.slot->node_id).value().row_checked(index));
}

std::int32_t table_set_cells_ex(dg_node_t* node_h, const char* const* cells,
                                const std::uint32_t* icons, const std::uint32_t* flags,
                                std::uint32_t count, std::uint32_t rows) {
  const Resolved r = resolve(node_h, DG_NODE_TYPE_TABLE);
  if (r.status != DG_ERR_OK) {
    return r.status;
  }
  dg::TableRef table = r.window->table(r.slot->node_id).value();
  const dg::Expected<int, dg::Status> column_count = table.column_count();
  if (!column_count) {
    return to_error_code(column_count.error());
  }
  const auto columns = static_cast<std::size_t>(column_count.value());
  if ((rows > 0 && columns == 0) || static_cast<std::uint64_t>(rows) * columns != count ||
      (count > 0 && (cells == nullptr || static_cast<std::uint64_t>(count) > kMaxItems))) {
    return DG_ERR_INVALID_ARGUMENT;
  }
  std::vector<std::vector<dg::TableCell>> data(rows);
  for (std::size_t row = 0; row < rows; ++row) {
    data[row].reserve(columns);
    for (std::size_t col = 0; col < columns; ++col) {
      const std::size_t i = (row * columns) + col;
      dg::TableCell cell;
      cell.text = text_or_empty(cells[i]);
      cell.icon = image_at(icons, i);
      cell.check = check_of(flags == nullptr ? 0U : flags[i], DG_ROW_CHECKABLE, DG_ROW_CHECKED);
      cell.accent = flags != nullptr && (flags[i] & DG_ROW_ACCENT) != 0U;
      data[row].push_back(std::move(cell));
    }
  }
  std::vector<dg::ImageId> ids;
  for (const auto& row : data) {
    for (const dg::TableCell& cell : row) {
      ids.push_back(cell.icon);
    }
  }
  const std::int32_t status = to_error_code(table.set_cells(std::move(data)));
  if (status == DG_ERR_OK) {
    hold_images(r.impl->app.images(), r.slot->row_refs, ids);
  }
  return status;
}

std::int32_t table_cell_checked(dg_node_t* node_h, std::int32_t row, std::int32_t column) {
  const Resolved r = resolve(node_h, DG_NODE_TYPE_TABLE);
  if (r.status != DG_ERR_OK) {
    return r.status;
  }
  return bool_or_error(r.window->table(r.slot->node_id).value().cell_checked(row, column));
}

std::int32_t list_set_row_keys(dg_node_t* node_h, const std::uint64_t* keys,
                               std::uint32_t count) {
  const Resolved r = resolve(node_h, DG_NODE_TYPE_LIST);
  if (r.status != DG_ERR_OK) {
    return r.status;
  }
  if (count > 0 && keys == nullptr) {
    return DG_ERR_INVALID_ARGUMENT;
  }
  return to_error_code(r.window->list(r.slot->node_id).value().set_row_keys(
      std::vector<std::uint64_t>(keys, keys + count)));
}

std::int32_t tree_set_item_keys(dg_node_t* node_h, const std::uint64_t* keys,
                                std::uint32_t count) {
  const Resolved r = resolve(node_h, DG_NODE_TYPE_TREE);
  if (r.status != DG_ERR_OK) {
    return r.status;
  }
  if (count > 0 && keys == nullptr) {
    return DG_ERR_INVALID_ARGUMENT;
  }
  return to_error_code(r.window->tree(r.slot->node_id).value().set_row_keys(
      std::vector<std::uint64_t>(keys, keys + count)));
}

std::int32_t table_set_row_keys(dg_node_t* node_h, const std::uint64_t* keys,
                                std::uint32_t count) {
  const Resolved r = resolve(node_h, DG_NODE_TYPE_TABLE);
  if (r.status != DG_ERR_OK) {
    return r.status;
  }
  if (count > 0 && keys == nullptr) {
    return DG_ERR_INVALID_ARGUMENT;
  }
  return to_error_code(r.window->table(r.slot->node_id).value().set_row_keys(
      std::vector<std::uint64_t>(keys, keys + count)));
}

// -- Menu bar ----------------------------------------------------------------

std::int32_t menubar_set_menus(dg_node_t* node_h, const char* const* titles,
                               const std::uint32_t* entry_counts, std::uint32_t menu_count,
                               const char* const* labels, const char* const* shortcut_labels,
                               const std::uint32_t* flags, const std::int32_t* commands,
                               std::uint32_t entry_total) {
  const Resolved r = resolve(node_h, DG_NODE_TYPE_MENUBAR);
  if (r.status != DG_ERR_OK) {
    return r.status;
  }
  if ((menu_count > 0 && (titles == nullptr || entry_counts == nullptr)) ||
      (entry_total > 0 && labels == nullptr) || menu_count > kMaxMenuItems ||
      entry_total > kMaxItems) {
    return DG_ERR_INVALID_ARGUMENT;
  }
  std::vector<dg::MenuBarMenu> menus;
  menus.reserve(menu_count);
  std::uint64_t next = 0;
  for (std::uint32_t m = 0; m < menu_count; ++m) {
    if (entry_counts[m] > kMaxMenuItems || next + entry_counts[m] > entry_total) {
      set_last_error("dg_menubar_set_menus: entry_counts exceed entry_total");
      return DG_ERR_INVALID_ARGUMENT;
    }
    dg::MenuBarMenu menu;
    menu.title = text_or_empty(titles[m]);
    for (std::uint32_t k = 0; k < entry_counts[m]; ++k, ++next) {
      const auto i = static_cast<std::size_t>(next);
      menu.entries.push_back(menu_entry(labels[i],
                                        shortcut_labels == nullptr ? nullptr : shortcut_labels[i],
                                        flags == nullptr ? 0U : flags[i],
                                        commands == nullptr ? 0 : commands[i]));
      menu.entries.back().icon = command_icon(node_h->app, menu.entries.back().command);
    }
    menus.push_back(std::move(menu));
  }
  if (next != entry_total) {
    set_last_error("dg_menubar_set_menus: entry_counts do not sum to entry_total");
    return DG_ERR_INVALID_ARGUMENT;
  }
  return to_error_code(
      r.window->menu_bar(r.slot->node_id).value().set_menus(std::move(menus)));
}

std::int32_t menubar_set_entry(dg_node_t* node_h, std::int32_t menu, std::int32_t item,
                               const char* label, const char* shortcut_label,
                               std::uint32_t flags, std::int32_t command) {
  const Resolved r = resolve(node_h, DG_NODE_TYPE_MENUBAR);
  if (r.status != DG_ERR_OK) {
    return r.status;
  }
  dg::MenuEntry entry = menu_entry(label, shortcut_label, flags, command);
  entry.icon = command_icon(node_h->app, command);
  return to_error_code(
      r.window->menu_bar(r.slot->node_id).value().set_entry(menu, item, std::move(entry)));
}

// -- Menu / dialog *_ex ------------------------------------------------------

std::int32_t menu_open_ex(dg_window_t* window_h, dg_node_t* anchor, std::int32_t x,
                          std::int32_t y, const char* const* labels, const std::uint32_t* flags,
                          const char* const* shortcut_labels, const std::int32_t* commands,
                          std::uint32_t count) {
  WindowImpl* window = window_of(window_h);
  if (window == nullptr) {
    return DG_ERR_INVALID_HANDLE;
  }
  if (labels == nullptr || count == 0 || count > kMaxMenuItems) {
    set_last_error("dg_menu_open_ex: need 1..4096 labels");
    return DG_ERR_INVALID_ARGUMENT;
  }
  std::optional<dg::NodeId> anchor_id;
  if (anchor != nullptr) {
    const NodeSlot* slot = slot_of(anchor);
    if (slot == nullptr) {
      return DG_ERR_INVALID_HANDLE;
    }
    if (anchor->app != window_h->app || slot->state != NodeSlot::State::kLive ||
        slot->window_index != window->self_index) {
      set_last_error("dg_menu_open_ex: the anchor is not live in this window");
      return DG_ERR_INVALID_ARGUMENT;
    }
    anchor_id = slot->node_id;
  }
  std::vector<dg::MenuEntry> items;
  items.reserve(count);
  for (std::uint32_t i = 0; i < count; ++i) {
    items.push_back(menu_entry(labels[i], shortcut_labels == nullptr ? nullptr : shortcut_labels[i],
                               flags == nullptr ? 0U : flags[i],
                               commands == nullptr ? 0 : commands[i]));
    items.back().icon = command_icon(window_h->app, items.back().command);
  }
  const dg::Expected<std::int32_t, dg::Status> opened =
      window->window->open_menu(anchor_id, dg::PixelPoint{x, y}, items);
  return opened ? opened.value() : to_error_code(opened.error());
}

std::int32_t dialog_open_ex(dg_window_t* window_h, const char* title, const char* body,
                            const char* const* buttons, std::uint32_t count,
                            std::int32_t default_button, std::int32_t cancel_button,
                            dg_node_t* content) {
  WindowImpl* window = window_of(window_h);
  if (window == nullptr) {
    return DG_ERR_INVALID_HANDLE;
  }
  if (title == nullptr || (buttons == nullptr && count > 0) || count > kMaxDialogButtons ||
      default_button < -1 || cancel_button < -1) {
    return DG_ERR_INVALID_ARGUMENT;
  }
  dg::DialogOptions options;
  if (content != nullptr) {
    const NodeSlot* slot = slot_of(content);
    if (slot == nullptr) {
      return DG_ERR_INVALID_HANDLE;
    }
    if (content->app != window_h->app || slot->state != NodeSlot::State::kLive ||
        slot->window_index != window->self_index) {
      set_last_error("dg_dialog_open_ex: the content is not live in this window");
      return DG_ERR_INVALID_ARGUMENT;
    }
    options.content = slot->node_id;
  }
  const auto button = [](std::int32_t index) {
    return index >= 0 ? std::optional<int>(index) : std::nullopt;
  };
  options.title = title;
  options.body = text_or_empty(body);
  for (std::uint32_t i = 0; i < count; ++i) {
    options.buttons.push_back(text_or_empty(buttons[i]));
  }
  options.default_button = button(default_button);
  options.cancel_button = button(cancel_button);
  const dg::Expected<std::int32_t, dg::Status> opened =
      window->window->open_dialog(std::move(options));
  return opened ? opened.value() : to_error_code(opened.error());
}

std::int32_t dialog_set_button_disabled(dg_window_t* window_h, std::int32_t dialog_id,
                                        std::int32_t button, std::int32_t disabled) {
  WindowImpl* window = window_of(window_h);
  if (window == nullptr) {
    return DG_ERR_INVALID_HANDLE;
  }
  return to_error_code(
      window->window->set_dialog_button_disabled(dialog_id, button, disabled != 0));
}

}  // namespace dg::abi
