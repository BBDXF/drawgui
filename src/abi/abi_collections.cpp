// ABI 0.25: LIST, TREE and GRID kinds (doc/design/components.md sections 6 and 18). All three are
// a DG_NODE_TYPE_LIST (the lazy pool) fed by a dg_model_t view, a dg_provider_fn or ITEMS.
//   LIST: the lazy list with SELECT/ACTIVATE, scroll_to(key), refresh.
//   TREE: LIST + a tree-mode model; default rows get .indent/.chevron parts (abi_model.cpp);
//         chevron click and Left/Right toggle rows, TOGGLE queues (index, key, value 1 = expanded).
//   GRID: lazy rows that each hold `cols` fixed-size cells (.cell); the provider is indexed by
//         cell. Columns follow the viewport width. Selection is by key, 2D arrow navigation.

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <sstream>
#include <string>
#include <unordered_map>
#include <vector>

#include "abi_impl.h"
#include "abi_internal.h"

namespace dg::abi {
namespace {

constexpr std::int32_t kGridMarker = 0x47524944;  // dg_event.item of events queued by the grid itself

struct CellRec {
  std::int32_t idx = -1;
  bool built = false, selected = false, shown = true, styled = false;
};

struct CollState {
  std::int32_t kind = 0;
  dg_node_t* node = nullptr;
  bool lazy = false;  // tree: rows without children show a chevron until expanded once
  // grid
  std::int32_t cw = 96, ch = 96, gap = 0, min_w = 0, fixed_cols = 0;
  std::int32_t W = 0, cols = 1, cell_w = 96, n = 0;
  bool has_sel = false;
  std::uint64_t sel_key = 0;
  std::int32_t sel_idx = -1;
  std::unordered_map<dg_node_t*, CellRec> cells;
  std::unordered_map<dg_node_t*, std::vector<dg_node_t*>> rows;
  std::chrono::steady_clock::time_point last_press{};
  std::uint64_t last_key = 0;
};

CollState* cs_of(dg_node_t* node) {
  NodeSlot* slot = node != nullptr ? slot_of_unrestricted(node) : nullptr;
  return slot != nullptr ? static_cast<CollState*>(slot->coll.get()) : nullptr;
}
CollState* grid_of(dg_node_t* node) {
  CollState* s = cs_of(node);
  return s != nullptr && s->kind == DG_COMPONENT_GRID ? s : nullptr;
}

void put(dg_node_t* n, int prop, std::uint32_t type, double number, std::uint32_t bits = 0) {
  dg_value v{};
  v.size = sizeof(dg_value);
  v.type = type;
  v.number = static_cast<float>(number);
  v.bits = bits;
  node_set_prop(n, static_cast<std::uint16_t>(prop), &v);
}
void put_len(dg_node_t* n, int prop, double px) { put(n, prop, DG_VALUE_LENGTH, px, DG_LENGTH_UNIT_PX); }
void put_enum(dg_node_t* n, int prop, std::uint32_t e) { put(n, prop, DG_VALUE_ENUM, 0, e); }
void put_bool(dg_node_t* n, int prop, bool b) { put(n, prop, DG_VALUE_BOOL, 0, b ? 1U : 0U); }

dg_node_t* child(dg_node_t* parent, std::uint16_t type) {
  dg_node_t* c = node_create(parent->app, type);
  if (c == nullptr || node_insert_before(parent, c, nullptr) != DG_ERR_OK) return nullptr;
  return c;
}

void push(AppImpl& impl, dg_node_t* node, std::uint32_t kind, int index, std::uint64_t key, double value,
          bool marker) {
  dg_event e{};
  e.size = sizeof(dg_event);
  e.kind = kind;
  e.node = node;
  e.x = index;
  e.index = index;
  e.key = static_cast<std::int64_t>(key);
  e.value = value;
  if (marker) e.item = kGridMarker;
  const NodeSlot* slot = slot_of_unrestricted(node);
  if (slot != nullptr) e.window = impl.windows[slot->window_index]->self_handle;
  impl.pending_events.push_back(e);
}

void relayout(CollState& g) {
  const std::int32_t W = std::max(g.W, 1);
  if (g.fixed_cols > 0) {
    g.cols = g.fixed_cols;
    g.cell_w = std::max(1, (W - g.gap * (g.cols - 1)) / g.cols);
  } else if (g.min_w > 0) {
    g.cols = std::max(1, (W + g.gap) / (g.min_w + g.gap));
    g.cell_w = std::max(1, (W - g.gap * (g.cols - 1)) / g.cols);
  } else {
    g.cols = std::max(1, (W + g.gap) / (g.cw + g.gap));
    g.cell_w = g.cw;
  }
}

void rearm(CollState& g) {  // rows must be rebuilt (columns / cell size changed)
  g.cells.clear();
  g.rows.clear();
  provider_reinstall(g.node);
}

std::uint64_t key_of(CollState& g, std::int32_t idx) {
  const std::uint64_t k = provider_query(g.node, DG_PROVIDER_KEY, idx);
  return k != 0 ? k : static_cast<std::uint64_t>(idx) + 1;
}

// The view index of the selected key (-1 = none / gone).
std::int32_t sel_index(CollState& g) {
  if (!g.has_sel) return -1;
  if (g.sel_idx >= 0 && g.sel_idx < g.n && key_of(g, g.sel_idx) == g.sel_key) return g.sel_idx;
  std::int32_t i = model_view_index_of(g.node, g.sel_key);
  if (i < 0 && !provider_is_model(g.node)) {
    for (std::int32_t k = 0; k < g.n && i < 0; ++k) {
      if (key_of(g, k) == g.sel_key) i = k;
    }
  }
  g.sel_idx = i;
  return i;
}

bool is_press_down(const dg_event& e) { return e.clicks == 1 && e.y == 0; }

std::int32_t selected_view_index(dg_node_t* list) { return list_get_selected(list); }

std::int32_t tree_toggle(AppImpl& impl, dg_node_t* node, std::uint64_t key, std::int32_t mode) {
  CollState* t = cs_of(node);
  if (t == nullptr) return DG_ERR_UNSUPPORTED;
  bool exp = false, fresh = false;
  const std::int32_t rc = model_view_expand(node, key, mode, t->lazy, &exp, &fresh);
  if (rc != DG_ERR_OK) return rc;
  push(impl, node, DG_EVENT_TOGGLE, model_view_index_of(node, key), key, exp ? 1.0 : 0.0, false);
  return DG_ERR_OK;
}

void grid_nav(AppImpl& impl, CollState& g, std::int32_t key) {
  if (g.n <= 0) return;
  const std::int32_t cur = sel_index(g);
  std::int32_t to = cur;
  switch (key) {
    case DG_KEY_LEFT: to = cur < 0 ? 0 : std::max(0, cur - 1); break;
    case DG_KEY_RIGHT: to = cur < 0 ? 0 : std::min(g.n - 1, cur + 1); break;
    case DG_KEY_UP: to = cur < 0 ? 0 : (cur - g.cols >= 0 ? cur - g.cols : cur); break;
    case DG_KEY_DOWN:
      to = cur < 0 ? 0 : (cur + g.cols < g.n ? cur + g.cols : ((cur / g.cols) < ((g.n - 1) / g.cols) ? g.n - 1 : cur));
      break;
    case DG_KEY_HOME: to = 0; break;
    case DG_KEY_END: to = g.n - 1; break;
    case DG_KEY_PAGE_UP: to = cur < 0 ? 0 : std::max(0, cur - g.cols * 3); break;
    case DG_KEY_PAGE_DOWN: to = cur < 0 ? 0 : std::min(g.n - 1, cur + g.cols * 3); break;
    case DG_KEY_ENTER:
      if (cur >= 0) push(impl, g.node, DG_EVENT_ACTIVATE, cur, g.sel_key, 0, true);
      return;
    default: return;
  }
  if (to != cur) {
    grid_select_index(g.node, to, true);
    grid_scroll_index(g.node, to, 0);
  }
}

}  // namespace

// ---- hooks used by the registry / model ---------------------------------------------------

bool coll_is_grid(dg_node_t* node) { return grid_of(node) != nullptr; }
bool coll_is_tree(dg_node_t* node) {
  const CollState* s = cs_of(node);
  return s != nullptr && s->kind == DG_COMPONENT_TREE;
}
bool coll_tree_lazy(dg_node_t* node) {
  const CollState* s = cs_of(node);
  return s != nullptr && s->kind == DG_COMPONENT_TREE && s->lazy;
}
std::int32_t coll_rows(dg_node_t* node, std::int32_t count) {
  CollState* g = grid_of(node);
  if (g == nullptr) return count;
  g->n = std::max(0, count);
  relayout(*g);
  return (g->n + g->cols - 1) / g->cols;
}
std::int32_t coll_row_height(dg_node_t* node, std::int32_t dflt) {
  const CollState* g = grid_of(node);
  return g != nullptr ? g->ch + g->gap : dflt;
}
std::int32_t coll_row_of_index(dg_node_t* node, std::int32_t index) {
  const CollState* g = grid_of(node);
  return g != nullptr ? index / std::max(1, g->cols) : index;
}

void coll_build(dg_node_t* node, std::int32_t kind) {
  NodeSlot* slot = slot_of_unrestricted(node);
  if (slot == nullptr) return;
  auto s = std::make_shared<CollState>();
  s->kind = kind;
  s->node = node;
  slot->coll = s;
  if (kind == DG_COMPONENT_TREE || kind == DG_COMPONENT_GRID) node_set_key_events(node, 1);
  if (kind == DG_COMPONENT_GRID) {
    node_set_resize_events(node, 1);
    node_set_class(node, "dg-grid");
  }
  if (kind == DG_COMPONENT_TREE) node_set_class(node, "dg-tree");
}

std::int32_t grid_select_index(dg_node_t* node, std::int32_t index, bool emit) {
  CollState* g = grid_of(node);
  if (g == nullptr) return DG_ERR_UNSUPPORTED;
  if (index < 0 || index >= g->n) return DG_ERR_VALUE_OUT_OF_RANGE;
  g->has_sel = true;
  g->sel_idx = index;
  g->sel_key = key_of(*g, index);
  lazy_rebind(node);
  if (emit) {
    AppImpl& impl = *app_of(node->app);
    push(impl, node, DG_EVENT_SELECT, index, g->sel_key, static_cast<double>(g->sel_key), true);
  }
  return DG_ERR_OK;
}

std::int32_t grid_scroll_index(dg_node_t* node, std::int32_t index, std::int32_t align) {
  CollState* g = grid_of(node);
  if (g == nullptr) return DG_ERR_UNSUPPORTED;
  if (index < 0 || index >= g->n) return DG_ERR_VALUE_OUT_OF_RANGE;
  return lazy_scroll_to_row(node, index / g->cols, align);
}

std::uint64_t grid_selected_key(dg_node_t* node) {
  CollState* g = grid_of(node);
  return g != nullptr && g->has_sel ? g->sel_key : 0;
}

std::int32_t grid_trampoline(dg_node_t* list, std::int32_t row, dg_node_t* root, std::int32_t built,
                             const std::function<std::uint64_t(std::int32_t, std::int32_t, dg_node_t*, std::int32_t)>& src) {
  CollState* g = grid_of(list);
  if (g == nullptr || root == nullptr) return 0;
  std::vector<dg_node_t*>& boxes = g->rows[root];
  if (built == -1 || boxes.empty()) {
    boxes.clear();
    put_enum(root, DG_PROP_DIRECTION, DG_DIRECTION_ROW);
    put_len(root, DG_PROP_HEIGHT, g->ch + g->gap);
    put(root, DG_PROP_GAP, DG_VALUE_FLOAT, g->gap);
    node_set_class(root, "grid-row");
    for (std::int32_t c = 0; c < g->cols; ++c) {
      dg_node_t* box = child(root, DG_NODE_TYPE_BOX);
      if (box == nullptr) continue;
      put_len(box, DG_PROP_WIDTH, g->cell_w);
      put_len(box, DG_PROP_HEIGHT, g->ch);
      node_set_class(box, "cell grid-cell");
      node_set_drag_events(box, 1);
      if (NodeSlot* s = slot_of_unrestricted(box)) s->coll_owner = list;
      boxes.push_back(box);
      g->cells[box] = CellRec{};
    }
  }
  for (std::size_t c = 0; c < boxes.size(); ++c) {
    dg_node_t* box = boxes[c];
    CellRec& cl = g->cells[box];
    const std::int32_t idx = row * g->cols + static_cast<std::int32_t>(c);
    if (idx >= g->n) {
      if (cl.shown) put_bool(box, DG_PROP_VISIBLE, false);
      cl.shown = false;
      cl.idx = -1;
      continue;
    }
    if (!cl.shown || !cl.styled) put_bool(box, DG_PROP_VISIBLE, true);
    cl.shown = true;
    const std::uint64_t k = src(DG_PROVIDER_KEY, idx, nullptr, -1);
    const std::uint64_t key = k != 0 ? k : static_cast<std::uint64_t>(idx) + 1;
    const bool sel = g->has_sel && key == g->sel_key;
    if (!cl.styled || sel != cl.selected) {
      node_set_class(box, sel ? "cell grid-cell selected" : "cell grid-cell");
      cl.selected = sel;
      cl.styled = true;
    }
    src(DG_PROVIDER_BIND, idx, box, cl.built ? 0 : -1);
    cl.built = true;
    cl.idx = idx;
  }
  return 0;
}

bool coll_filter_event(AppImpl& impl, std::size_t index) {
  const dg_event e = impl.pending_events[index];
  if (e.node == nullptr) return false;
  NodeSlot* slot = slot_of_unrestricted(e.node);
  if (slot == nullptr) return false;
  if (e.kind == DG_EVENT_DRAG) {
    if (slot->coll_owner != nullptr) {  // a grid cell
      CollState* g = grid_of(slot->coll_owner);
      if (g == nullptr) return false;
      if (e.clicks == 0) {
        const auto it = g->cells.find(e.node);
        if (it == g->cells.end() || it->second.idx < 0) return true;
        const std::int32_t idx = it->second.idx;
        node_focus(g->node);
        const std::uint64_t key = key_of(*g, idx);
        const auto now = std::chrono::steady_clock::now();
        const bool dbl = g->has_sel && g->last_key == key &&
                         now - g->last_press < std::chrono::milliseconds(500);
        g->last_press = now;
        g->last_key = key;
        grid_select_index(g->node, idx, true);
        if (dbl) push(impl, g->node, DG_EVENT_ACTIVATE, idx, key, 0, true);
      }
      return true;
    }
    if (e.clicks == 0) {  // a tree chevron? (a row part of a TREE list)
      dg_node_t* list = nullptr;
      std::int32_t row = -1;
      if (node_get_row(e.node, &list, &row) == DG_ERR_OK && coll_is_tree(list)) {
        const std::uint64_t key = model_view_key_at(list, row);
        if (key != 0) tree_toggle(impl, list, key, 2);
        return true;
      }
    }
    return false;
  }
  CollState* s = cs_of(e.node);
  if (s == nullptr) return false;
  if (s->kind == DG_COMPONENT_GRID) {
    if ((e.kind == DG_EVENT_LIST_SELECT || e.kind == DG_EVENT_SELECT || e.kind == DG_EVENT_ACTIVATE) &&
        e.item != kGridMarker) {
      return true;  // the lazy rows' own selection is not the grid's
    }
    if (e.kind == DG_EVENT_RESIZED) {
      if (e.x != s->W) {
        s->W = e.x;
        const std::int32_t cols = s->cols, cw = s->cell_w;
        relayout(*s);
        if (cols != s->cols || cw != s->cell_w) {
          rearm(*s);
        }
      }
      return false;
    }
    if (e.kind == DG_EVENT_KEY && is_press_down(e)) {
      grid_nav(impl, *s, e.x);
      return false;
    }
    return false;
  }
  if (s->kind == DG_COMPONENT_TREE && e.kind == DG_EVENT_KEY && is_press_down(e) &&
      (e.x == DG_KEY_LEFT || e.x == DG_KEY_RIGHT)) {
    const std::int32_t sel = selected_view_index(e.node);
    const std::uint64_t key = model_view_key_at(e.node, sel);
    if (key == 0) return true;
    std::uint64_t parent = 0;
    bool has_children = false, expanded = false;
    if (model_view_tree_info(e.node, key, &parent, &has_children, &expanded) != DG_ERR_OK) return true;
    if (e.x == DG_KEY_RIGHT) {
      if (!expanded) tree_toggle(impl, e.node, key, 1);
      else if (has_children) list_set_selected(e.node, sel + 1);
    } else {
      if (expanded) tree_toggle(impl, e.node, key, 0);
      else if (parent != 0) {
        const std::int32_t pi = model_view_index_of(e.node, parent);
        if (pi >= 0) list_set_selected(e.node, pi);
      }
    }
    return true;
  }
  return false;
}

std::int32_t coll_call(dg_node_t* node, std::int32_t kind, std::int32_t method, const dg_value* args,
                       std::int32_t n) {
  AppImpl& impl = *app_of(node->app);
  if (method == DG_METHOD_REFRESH) return provider_refresh(node);
  if (method == DG_METHOD_SCROLL_TO) {
    const std::int32_t align = n > 1 ? static_cast<std::int32_t>(args[1].number) : 0;
    const std::int32_t rc = model_scroll_view_key(node, static_cast<std::uint64_t>(args[0].number), align);
    if (rc != DG_ERR_NOT_APPLICABLE) return rc;
    const auto row = static_cast<std::int32_t>(args[0].number);
    return kind == DG_COMPONENT_GRID ? grid_scroll_index(node, row, align) : lazy_scroll_to_row(node, row, align);
  }
  if (method == DG_METHOD_SELECT) {
    if (n < 1) return DG_ERR_INVALID_ARGUMENT;
    std::int32_t idx = model_view_index_of(node, static_cast<std::uint64_t>(args[0].number));
    if (idx < 0 && !provider_is_model(node)) idx = static_cast<std::int32_t>(args[0].number);  // no model: row index
    if (idx < 0) return DG_ERR_NOT_FOUND;
    if (kind == DG_COMPONENT_GRID) return grid_select_index(node, idx, true);
    return list_set_selected(node, idx);
  }
  if ((method == DG_METHOD_EXPAND || method == DG_METHOD_COLLAPSE) && kind == DG_COMPONENT_TREE) {
    std::uint64_t key = n > 0 ? static_cast<std::uint64_t>(args[0].number) : 0;
    if (n == 0) key = model_view_key_at(node, list_get_selected(node));
    if (key == 0) return DG_ERR_NOT_FOUND;
    const std::int32_t rc = tree_toggle(impl, node, key, method == DG_METHOD_EXPAND ? 1 : 0);
    return rc == DG_ERR_NOT_APPLICABLE ? DG_ERR_OK : rc;
  }
  return DG_ERR_UNSUPPORTED;
}

// "name=value ..." tokens (grid: cell_width cell_height min_width columns gap; tree: lazy expanded=k,k;
// all: row_height).
std::int32_t coll_set_options(dg_node_t* node, const char* spec) {
  if (node == nullptr) return DG_ERR_INVALID_ARGUMENT;
  CollState* s = cs_of(node);
  if (s == nullptr) return slot_of(node) == nullptr ? DG_ERR_INVALID_HANDLE : DG_ERR_UNSUPPORTED;
  std::istringstream in(spec != nullptr ? spec : "");
  std::string tok;
  bool rearm_needed = false, reinstall = false;
  std::vector<std::uint64_t> expanded;
  bool has_expanded = false;
  while (in >> tok) {
    const auto eq = tok.find('=');
    if (eq == std::string::npos) return DG_ERR_INVALID_ARGUMENT;
    const std::string k = tok.substr(0, eq), v = tok.substr(eq + 1);
    const int iv = std::atoi(v.c_str());
    if (k == "row_height") {
      if (NodeSlot* slot = slot_of_unrestricted(node)) slot->row_height = iv > 0 ? iv : 0;
      if (s->kind == DG_COMPONENT_GRID && iv > 0) s->ch = iv;
      reinstall = true;
    } else if (s->kind == DG_COMPONENT_GRID && (k == "cell_height")) {
      if (iv > 0) s->ch = iv;
      rearm_needed = true;
    } else if (s->kind == DG_COMPONENT_GRID && k == "cell_width") {
      if (iv > 0) s->cw = iv;
      s->min_w = 0;
      rearm_needed = true;
    } else if (s->kind == DG_COMPONENT_GRID && k == "min_width") {
      s->min_w = std::max(0, iv);
      rearm_needed = true;
    } else if (s->kind == DG_COMPONENT_GRID && k == "columns") {
      s->fixed_cols = std::max(0, iv);
      rearm_needed = true;
    } else if (s->kind == DG_COMPONENT_GRID && k == "gap") {
      s->gap = std::max(0, iv);
      rearm_needed = true;
    } else if (s->kind == DG_COMPONENT_TREE && k == "lazy") {
      s->lazy = iv != 0;
      reinstall = true;
    } else if (s->kind == DG_COMPONENT_TREE && k == "expanded") {
      has_expanded = true;
      std::istringstream ks(v);
      std::string one;
      while (std::getline(ks, one, ',')) {
        if (!one.empty()) expanded.push_back(std::strtoull(one.c_str(), nullptr, 10));
      }
    } else {
      return DG_ERR_INVALID_ARGUMENT;
    }
  }
  if (has_expanded) {
    std::vector<std::uint64_t> cur;
    if (model_view_expanded_keys(node, cur) != DG_ERR_OK) return DG_ERR_NOT_APPLICABLE;
    for (std::uint64_t key : cur) {
      if (std::find(expanded.begin(), expanded.end(), key) == expanded.end()) {
        model_view_expand(node, key, 0, s->lazy, nullptr, nullptr);
      }
    }
    for (std::uint64_t key : expanded) model_view_expand(node, key, 1, s->lazy, nullptr, nullptr);
  }
  if (rearm_needed) {
    relayout(*s);
    rearm(*s);
  } else if (reinstall) {
    provider_reinstall(node);
  }
  return DG_ERR_OK;
}

std::int32_t coll_get_options(dg_node_t* node, char* buf, std::uint32_t cap, std::uint32_t* out_len) {
  if (node == nullptr) return DG_ERR_INVALID_ARGUMENT;
  CollState* s = cs_of(node);
  if (s == nullptr) return slot_of(node) == nullptr ? DG_ERR_INVALID_HANDLE : DG_ERR_UNSUPPORTED;
  if (cap > 0 && buf == nullptr) return DG_ERR_INVALID_ARGUMENT;
  std::string o;
  if (s->kind == DG_COMPONENT_GRID) {
    o = "columns=" + std::to_string(s->cols) + " cell_width=" + std::to_string(s->cell_w) +
        " cell_height=" + std::to_string(s->ch) + " gap=" + std::to_string(s->gap) +
        " width=" + std::to_string(s->W) + " count=" + std::to_string(s->n) +
        " selected=" + std::to_string(s->has_sel ? s->sel_key : 0);
  } else if (s->kind == DG_COMPONENT_TREE) {
    std::vector<std::uint64_t> keys;
    model_view_expanded_keys(node, keys);
    o = std::string("lazy=") + (s->lazy ? "1" : "0") + " expanded=";
    for (std::size_t i = 0; i < keys.size(); ++i) o += (i ? "," : "") + std::to_string(keys[i]);
  } else {
    o = "row_height=" + std::to_string(slot_of_unrestricted(node)->row_height);
  }
  if (out_len != nullptr) *out_len = static_cast<std::uint32_t>(o.size());
  if (cap > 0) std::memcpy(buf, o.data(), std::min<std::size_t>(cap, o.size()));
  return DG_ERR_OK;
}

}  // namespace dg::abi
