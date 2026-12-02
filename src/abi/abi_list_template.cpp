// Template lists (lazy rows as real subtrees) and the synchronous row
// provider: the C entry points behind dg_list_template_* / dg_node_get_row
// (abi/drawgui.def.toml, doc/design/redesign.md). Thin shell over
// dg::ListRef / dg::Window::row_context.

#include <cstdint>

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
      set_last_error("DG_ERR_REENTRANT: dg_list_template_* inside a provider callback");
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

// The handle of a runtime-created node (a template clone), made on first use.
dg_node_t* handle_of_clone(dg_app_t* app, AppImpl& impl, std::size_t window_index,
                           dg::NodeId id, std::uint16_t type_id) {
  if (NodeSlot* slot = impl.find_live(window_index, id)) {
    return slot->self_handle;
  }
  return adopt_node(app, window_index, id, type_id);
}

std::int32_t list_template_set(dg_node_t* list, dg_node_t* row_template, std::int32_t row_height,
                               std::int32_t count, std::int32_t* out_clones) {
  const Live live = list_of(list);
  if (live.status != DG_ERR_OK) {
    return live.status;
  }
  const Live tmpl = live_of(row_template);
  if (tmpl.status != DG_ERR_OK) {
    return tmpl.status;
  }
  if (live.slot->window_index != tmpl.slot->window_index) {
    return DG_ERR_INVALID_ARGUMENT;
  }
  const auto result = live.window->list(live.slot->node_id)
                          .value()
                          .set_row_template(tmpl.slot->node_id, row_height, count);
  if (!result) {
    return to_error_code(result.error());
  }
  if (out_clones != nullptr) {
    *out_clones = result.value();
  }
  return DG_ERR_OK;
}

std::int32_t list_template_set_count(dg_node_t* list, std::int32_t count) {
  const Live live = list_of(list);
  if (live.status != DG_ERR_OK) {
    return live.status;
  }
  if (count < 0) {
    return DG_ERR_INVALID_ARGUMENT;
  }
  return to_error_code(live.window->list(live.slot->node_id).value().set_row_count(count));
}

std::int32_t list_template_rebind(dg_node_t* list) {
  const Live live = list_of(list);
  if (live.status != DG_ERR_OK) {
    return live.status;
  }
  return to_error_code(live.window->list(live.slot->node_id).value().rebind_rows());
}

dg_node_t* list_template_row_child(dg_node_t* list, std::int32_t row, std::int32_t index) {
  const Live live = live_of(list, /*restricted=*/false);
  if (live.status != DG_ERR_OK || live.slot->type_id != DG_NODE_TYPE_LIST) {
    return nullptr;
  }
  const auto child = live.window->list(live.slot->node_id).value().row_child(row, index);
  if (!child) {
    return nullptr;
  }
  const auto kind = live.window->kind_of(child.value());
  if (!kind.has_value()) {
    return nullptr;
  }
  return handle_of_clone(list->app, *live.impl, live.slot->window_index, child.value(),
                         static_cast<std::uint16_t>(*kind));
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

std::int32_t list_template_set_provider(dg_node_t* list, dg_list_provider_fn fn, void* user) {
  const Live live = list_of(list);
  if (live.status != DG_ERR_OK) {
    return live.status;
  }
  AppImpl* impl = live.impl;
  const std::size_t window_index = live.slot->window_index;
  std::function<void(dg::NodeId, int)> provider;
  if (fn != nullptr) {
    provider = [impl, window_index, list, fn, user](dg::NodeId id, int row) {
      ProviderScope scope(*impl, window_index, id, row);
      fn(list, row, user);
    };
  }
  return to_error_code(
      live.window->list(live.slot->node_id).value().set_row_provider(std::move(provider)));
}

std::int32_t list_template_get_stats(dg_node_t* list, std::uint64_t* out_frames,
                                     std::uint64_t* out_stale_frames,
                                     std::uint64_t* out_provider_calls,
                                     std::uint64_t* out_bind_events) {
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
  return DG_ERR_OK;
}

}  // namespace dg::abi
