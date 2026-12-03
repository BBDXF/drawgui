// Lazy containers (rows as arbitrary subtrees built by a synchronous
// provider): the C entry points behind dg_lazy_* / dg_node_get_row
// (abi/drawgui.def.toml, doc/design/redesign.md). Thin shell over
// dg::ListRef / dg::Window::row_context.

#include <cstdint>
#include <vector>

#include "abi_impl.h"
#include "abi_internal.h"

namespace dg::abi {
namespace {

struct Live {
  NodeSlot* slot = nullptr;
  AppImpl* impl = nullptr;
  dg::Window* window = nullptr;
  std::int32_t status = DG_ERR_OK;
};

Live live_of(dg_node_t* handle, bool restricted = true) {
  Live out;
  out.slot = restricted ? slot_of(handle) : slot_of_unrestricted(handle);
  if (out.slot == nullptr) {
    out.status = DG_ERR_INVALID_HANDLE;
    return out;
  }
  if (out.slot->state != NodeSlot::State::kLive) {
    out.status = DG_ERR_NO_WINDOW;
    return out;
  }
  out.impl = app_of(handle->app);
  out.window = out.impl->windows[out.slot->window_index]->window;
  return out;
}

// The list-level calls: a live DG_NODE_TYPE_LIST, never from a provider.
Live list_of(dg_node_t* list) {
  if (list != nullptr) {
    AppImpl* impl = app_of(list->app);
    if (impl != nullptr && impl->provider_call.active) {
      set_last_error("DG_ERR_REENTRANT: dg_lazy_* inside a provider callback");
      Live out;
      out.status = DG_ERR_REENTRANT;
      return out;
    }
  }
  Live out = live_of(list);
  if (out.status == DG_ERR_OK && out.slot->type_id != DG_NODE_TYPE_LIST) {
    out.status = DG_ERR_UNSUPPORTED;
  }
  return out;
}

struct ProviderScope {
  AppImpl& impl;
  AppImpl::ProviderCall saved;
  ProviderScope(AppImpl& i, std::size_t window, dg::NodeId list, int row)
      : impl(i), saved(i.provider_call) {
    impl.provider_call = AppImpl::ProviderCall{true, window, list, row};
  }
  ~ProviderScope() { impl.provider_call = saved; }
};

}  // namespace

// The handle of a runtime-created node (a lazy row root), made on first use.
dg_node_t* handle_of_clone(dg_app_t* app, AppImpl& impl, std::size_t window_index,
                           dg::NodeId id, std::uint16_t type_id) {
  if (NodeSlot* slot = impl.find_live(window_index, id)) {
    return slot->self_handle;
  }
  return adopt_node(app, window_index, id, type_id);
}

std::int32_t lazy_set(dg_node_t* list, std::int32_t row_height, std::int32_t count,
                      dg_lazy_provider_fn fn, void* user) {
  const Live live = list_of(list);
  if (live.status != DG_ERR_OK) {
    return live.status;
  }
  AppImpl* impl = live.impl;
  const std::size_t window_index = live.slot->window_index;
  const dg::NodeId list_id = live.slot->node_id;
  dg::ListRef::RowProvider provider;
  if (fn != nullptr) {
    provider = [impl, window_index, list_id, list, fn, user](std::optional<dg::NodeId> root,
                                                            int row, int built) -> int {
      ProviderScope scope(*impl, window_index, list_id, row);
      dg_node_t* root_handle = nullptr;
      if (root.has_value()) {
        root_handle = handle_of_clone(list->app, *impl, window_index, *root, DG_NODE_TYPE_BOX);
      }
      return fn(list, row, root_handle, built, user);
    };
  }
  return to_error_code(live.window->list(live.slot->node_id)
                           .value()
                           .set_lazy(row_height, count, std::move(provider)));
}

std::int32_t lazy_set_count(dg_node_t* list, std::int32_t count) {
  const Live live = list_of(list);
  if (live.status != DG_ERR_OK) {
    return live.status;
  }
  if (count < 0) {
    return DG_ERR_INVALID_ARGUMENT;
  }
  return to_error_code(live.window->list(live.slot->node_id).value().set_row_count(count));
}

std::int32_t lazy_set_keys(dg_node_t* list, const std::uint64_t* keys, std::int32_t count) {
  const Live live = list_of(list);
  if (live.status != DG_ERR_OK) {
    return live.status;
  }
  if (count < 0 || (keys == nullptr && count > 0)) {
    return DG_ERR_INVALID_ARGUMENT;
  }
  return to_error_code(live.window->list(live.slot->node_id)
                           .value()
                           .set_lazy_keys(std::vector<std::uint64_t>(keys, keys + count)));
}

std::int32_t lazy_insert(dg_node_t* list, std::int32_t at, std::int32_t n) {
  const Live live = list_of(list);
  if (live.status != DG_ERR_OK) {
    return live.status;
  }
  return to_error_code(live.window->list(live.slot->node_id).value().insert_rows(at, n));
}

std::int32_t lazy_remove(dg_node_t* list, std::int32_t at, std::int32_t n) {
  const Live live = list_of(list);
  if (live.status != DG_ERR_OK) {
    return live.status;
  }
  return to_error_code(live.window->list(live.slot->node_id).value().remove_rows(at, n));
}

std::int32_t lazy_move(dg_node_t* list, std::int32_t from, std::int32_t n, std::int32_t to) {
  const Live live = list_of(list);
  if (live.status != DG_ERR_OK) {
    return live.status;
  }
  return to_error_code(live.window->list(live.slot->node_id).value().move_rows(from, n, to));
}

std::int32_t lazy_get_range(dg_node_t* list, std::int32_t* out_first, std::int32_t* out_last) {
  const Live live = list_of(list);
  if (live.status != DG_ERR_OK) {
    return live.status;
  }
  int first = -1;
  int last = -1;
  const dg::Status status = live.window->list(live.slot->node_id).value().visible_range(&first, &last);
  if (status == dg::Status::kOk) {
    if (out_first != nullptr) *out_first = first;
    if (out_last != nullptr) *out_last = last;
  }
  return to_error_code(status);
}

std::int32_t lazy_scroll_to_row(dg_node_t* list, std::int32_t row, std::int32_t align) {
  const Live live = list_of(list);
  if (live.status != DG_ERR_OK) {
    return live.status;
  }
  return to_error_code(live.window->list(live.slot->node_id).value().scroll_to_row(row, align));
}

std::int32_t lazy_rebind(dg_node_t* list) {
  const Live live = list_of(list);
  if (live.status != DG_ERR_OK) {
    return live.status;
  }
  return to_error_code(live.window->list(live.slot->node_id).value().rebind_rows());
}

dg_node_t* lazy_row_root(dg_node_t* list, std::int32_t row, std::int32_t* out_built) {
  const Live live = list_of(list);
  if (live.status != DG_ERR_OK) {
    if (live.status != DG_ERR_REENTRANT) {
      set_last_error("dg_lazy_row_root: not a live list");
    }
    return nullptr;
  }
  bool built = false;
  const auto root = live.window->list(live.slot->node_id).value().row_root(row, &built);
  if (!root) {
    set_last_error("dg_lazy_row_root: row is not materialised (or the list is not lazy)");
    return nullptr;
  }
  if (out_built != nullptr) {
    *out_built = built ? 0 : -1;
  }
  return handle_of_clone(list->app, *live.impl, live.slot->window_index, root.value(),
                         DG_NODE_TYPE_BOX);
}

std::int32_t node_get_row(dg_node_t* node, dg_node_t** out_list, std::int32_t* out_row) {
  const Live live = live_of(node);
  if (live.status != DG_ERR_OK) {
    return live.status;
  }
  const auto row = live.window->row_context(live.slot->node_id);
  if (!row.has_value()) {
    return DG_ERR_NOT_APPLICABLE;
  }
  if (out_row != nullptr) {
    *out_row = row->second;
  }
  if (out_list != nullptr) {
    *out_list = handle_of_clone(node->app, *live.impl, live.slot->window_index, row->first,
                                DG_NODE_TYPE_LIST);
  }
  return DG_ERR_OK;
}

std::int32_t lazy_get_stats(dg_node_t* list, std::uint64_t* out_frames,
                            std::uint64_t* out_stale_frames, std::uint64_t* out_provider_calls,
                            std::uint64_t* out_bind_events, std::uint64_t* out_nodes,
                            std::uint64_t* out_abi_slots) {
  const Live live = live_of(list);
  if (live.status != DG_ERR_OK) {
    return live.status;
  }
  const auto stats = live.window->list(live.slot->node_id).value().template_stats();
  if (!stats) {
    return to_error_code(stats.error());
  }
  if (out_frames != nullptr) *out_frames = stats.value().frames;
  if (out_stale_frames != nullptr) *out_stale_frames = stats.value().stale_frames;
  if (out_provider_calls != nullptr) *out_provider_calls = stats.value().provider_calls;
  if (out_bind_events != nullptr) *out_bind_events = stats.value().bind_events;
  if (out_nodes != nullptr) *out_nodes = stats.value().row_nodes;
  if (out_abi_slots != nullptr) {
    *out_abi_slots = live.impl->nodes.size() - live.impl->free_slots.size();
  }
  return DG_ERR_OK;
}

}  // namespace dg::abi
