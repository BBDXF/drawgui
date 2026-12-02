// EXPERIMENTAL composition prototype: the hand-written C entry points of
// include/drawgui/abi/drawgui_experimental.h (template lists). Thin shell over
// dg::ListRef / dg::Window::row_context.

#include <cstdint>

#include "abi_impl.h"
#include "abi_internal.h"
#include "drawgui/abi/drawgui_experimental.h"

namespace dg::abi {
namespace {

struct Live {
  NodeSlot* slot = nullptr;
  AppImpl* impl = nullptr;
  dg::Window* window = nullptr;
  std::int32_t status = DG_ERR_OK;
};

Live live_of(dg_node_t* handle) {
  Live out;
  out.slot = slot_of(handle);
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

}  // namespace

// The handle of a runtime-created node (a template clone), made on first use.
dg_node_t* handle_of_clone(dg_app_t* app, AppImpl& impl, std::size_t window_index,
                           dg::NodeId id, std::uint16_t type_id) {
  for (NodeSlot& slot : impl.nodes) {
    if (slot.state == NodeSlot::State::kLive && slot.window_index == window_index &&
        slot.node_id == id) {
      return slot.self_handle;
    }
  }
  return adopt_node(app, window_index, id, type_id);
}

}  // namespace dg::abi

extern "C" DG_EXPORT int32_t dg_exp_vlist_set_template(dg_node_t* list, dg_node_t* row_template,
                                                       int32_t row_height, int32_t count,
                                                       int32_t* out_clones) {
  const dg::abi::Live live = dg::abi::live_of(list);
  const dg::abi::Live tmpl = dg::abi::live_of(row_template);
  if (live.status != DG_ERR_OK) {
    return live.status;
  }
  if (tmpl.status != DG_ERR_OK) {
    return tmpl.status;
  }
  if (live.slot->type_id != DG_NODE_TYPE_LIST) {
    return DG_ERR_UNSUPPORTED;
  }
  if (live.slot->window_index != tmpl.slot->window_index) {
    return DG_ERR_INVALID_ARGUMENT;
  }
  const auto result = live.window->list(live.slot->node_id)
                          .value()
                          .set_row_template(tmpl.slot->node_id, row_height, count);
  if (!result) {
    return dg::abi::to_error_code(result.error());
  }
  if (out_clones != nullptr) {
    *out_clones = result.value();
  }
  return DG_ERR_OK;
}

extern "C" DG_EXPORT int32_t dg_exp_vlist_set_count(dg_node_t* list, int32_t count) {
  const dg::abi::Live live = dg::abi::live_of(list);
  if (live.status != DG_ERR_OK) {
    return live.status;
  }
  if (live.slot->type_id != DG_NODE_TYPE_LIST || count < 0) {
    return DG_ERR_INVALID_ARGUMENT;
  }
  return dg::abi::to_error_code(
      live.window->list(live.slot->node_id).value().set_row_count(count));
}

extern "C" DG_EXPORT int32_t dg_exp_vlist_rebind(dg_node_t* list) {
  const dg::abi::Live live = dg::abi::live_of(list);
  if (live.status != DG_ERR_OK) {
    return live.status;
  }
  if (live.slot->type_id != DG_NODE_TYPE_LIST) {
    return DG_ERR_UNSUPPORTED;
  }
  return dg::abi::to_error_code(live.window->list(live.slot->node_id).value().rebind_rows());
}

extern "C" DG_EXPORT dg_node_t* dg_exp_vlist_row_child(dg_node_t* list, int32_t row,
                                                       int32_t index) {
  const dg::abi::Live live = dg::abi::live_of(list);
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
  return dg::abi::handle_of_clone(list->app, *live.impl, live.slot->window_index, child.value(),
                                  static_cast<std::uint16_t>(*kind));
}

extern "C" DG_EXPORT int32_t dg_exp_node_row(dg_node_t* node, dg_node_t** out_list,
                                             int32_t* out_row) {
  const dg::abi::Live live = dg::abi::live_of(node);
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
    *out_list = dg::abi::handle_of_clone(node->app, *live.impl, live.slot->window_index,
                                         row->first, DG_NODE_TYPE_LIST);
  }
  return DG_ERR_OK;
}
