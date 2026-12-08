// ABI 0.22: the TABLE component (doc/design/components.md section 6 and 15). One registered
// kind composed of primitives: a horizontal scroll view holding a column of
//   header row (.header: one .cell per column + a .resizer divider) and a lazy body list (.row).
// Column model, flex fill, divider-drag resize, header-click sort (RESIZE / SORT events) and
// selection forwarding live here; the body is fed by a dg_model_t (default cells from the column
// types, the view sorts itself), a dg_provider_fn (DG_PROVIDER_CELL per cell) or - with neither -
// by the host through dg_lazy_set() on the body part (the JS wrapper does that).

#include <algorithm>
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

struct Col {
  std::string title;
  int width = 120, min = 24, max = 1000000, flex = 0;
  std::uint32_t align = DG_TEXT_ALIGN_LEFT;
  bool sortable = false, resizable = true;
};

struct RowCells {
  std::vector<dg_node_t*> boxes;
  int version = 0;
};

struct TableState {
  dg_node_t *sv = nullptr, *inner = nullptr, *header = nullptr, *body = nullptr;
  std::vector<Col> cols;
  std::vector<int> eff, base;
  std::vector<dg_node_t*> hcells, hlabels, dividers;
  int W = 0, hh = 32, rh = 36, version = 1;
  int sort_col = -1;
  bool sort_asc = true;
  int drag_col = -1, drag_x = 0, drag_w = 0;
  int down_col = -1, down_x = 0;
  std::unordered_map<dg_node_t*, RowCells> rows;  // body row root -> its column boxes
};

constexpr int kDivW = 6;

TableState* state_of(dg_node_t* sv) {
  NodeSlot* slot = sv != nullptr ? slot_of_unrestricted(sv) : nullptr;
  return slot != nullptr ? static_cast<TableState*>(slot->table.get()) : nullptr;
}

TableState* state_of_body(dg_node_t* body) {
  NodeSlot* slot = body != nullptr ? slot_of_unrestricted(body) : nullptr;
  if (slot == nullptr || slot->table_owner == nullptr) return nullptr;
  TableState* t = state_of(slot->table_owner);
  return t != nullptr && t->body == body ? t : nullptr;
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
void put_pct(dg_node_t* n, int prop, double pct) { put(n, prop, DG_VALUE_LENGTH, pct, DG_LENGTH_UNIT_PERCENT); }
void put_f(dg_node_t* n, int prop, double v) { put(n, prop, DG_VALUE_FLOAT, v); }
void put_enum(dg_node_t* n, int prop, std::uint32_t e) { put(n, prop, DG_VALUE_ENUM, 0, e); }

dg_node_t* child(dg_node_t* parent, std::uint16_t type) {
  dg_node_t* c = node_create(parent->app, type);
  if (c == nullptr || node_insert_before(parent, c, nullptr) != DG_ERR_OK) return nullptr;
  return c;
}

int clamp_w(const Col& c, double w) {
  return std::max(c.min, std::min(c.max, static_cast<int>(w + (w < 0 ? -0.5 : 0.5))));
}
int total(const TableState& t) {
  int s = 0;
  for (int w : t.eff) s += w;
  return s;
}
int span(const TableState& t) { return std::max(total(t), t.W); }

void layout(TableState& t) {
  const std::size_t n = t.cols.size();
  for (std::size_t i = 0; i < n; ++i) {
    if (t.cols[i].flex > 0) t.eff[i] = t.base[i];
  }
  const int sum = total(t);
  int flex = 0;
  for (const Col& c : t.cols) flex += c.flex > 0 ? c.flex : 0;
  if (sum < t.W && flex > 0) {
    const int extra = t.W - sum;
    for (std::size_t i = 0; i < n; ++i) {
      if (t.cols[i].flex > 0) t.eff[i] = clamp_w(t.cols[i], t.eff[i] + (extra * t.cols[i].flex) / flex);
    }
  }
  ++t.version;
}

void paint_titles(TableState& t) {
  for (std::size_t i = 0; i < t.cols.size() && i < t.hlabels.size(); ++i) {
    std::string s = t.cols[i].title;
    if (static_cast<int>(i) == t.sort_col) s += t.sort_asc ? "  \xE2\x96\xB2" : "  \xE2\x96\xBC";
    node_set_text(t.hlabels[i], DG_PROP_TEXT, s.data(), static_cast<std::uint32_t>(s.size()));
  }
}

void push_event(AppImpl& impl, dg_node_t* node, std::uint32_t kind, int index, double value) {
  dg_event e{};
  e.size = sizeof(dg_event);
  e.kind = kind;
  e.node = node;
  e.x = index;
  e.y = static_cast<std::int32_t>(value);
  e.index = index;
  e.value = value;
  const NodeSlot* slot = slot_of_unrestricted(node);
  if (slot != nullptr) e.window = impl.windows[slot->window_index]->self_handle;
  impl.pending_events.push_back(e);
}

// Re-applies widths to the layout and re-binds the body when the table feeds it itself.
void apply_widths(TableState& t) {
  const int s = span(t);
  put_len(t.inner, DG_PROP_WIDTH, s);
  put_len(t.header, DG_PROP_WIDTH, s);
  put_len(t.body, DG_PROP_WIDTH, s);
  for (std::size_t i = 0; i < t.cols.size() && i < t.hcells.size(); ++i) {
    put_len(t.hcells[i], DG_PROP_WIDTH, t.eff[i]);
  }
  if (provider_installed(t.body)) lazy_rebind(t.body);
}

bool set_width(AppImpl& impl, TableState& t, int i, int w) {
  const auto k = static_cast<std::size_t>(i);
  const int nw = clamp_w(t.cols[k], w);
  if (nw == t.eff[k]) return false;
  t.eff[k] = nw;
  t.base[k] = nw;
  t.cols[k].flex = 0;
  ++t.version;
  apply_widths(t);
  push_event(impl, t.sv, DG_EVENT_RESIZE, i, nw);
  return true;
}

void sort_header(AppImpl& impl, TableState& t, int i) {
  const bool asc = t.sort_col == i ? !t.sort_asc : true;
  t.sort_col = i;
  t.sort_asc = asc;
  paint_titles(t);
  model_sort_view(t.body, i, asc ? 0 : 1);  // a model view sorts itself; others: the SORT event
  push_event(impl, t.sv, DG_EVENT_SORT, i, asc ? 1 : 0);
}

void clear_columns(TableState& t) {
  for (dg_node_t* c : t.hcells) node_remove(c);
  t.hcells.clear();
  t.hlabels.clear();
  t.dividers.clear();
}

void build_columns(TableState& t) {
  clear_columns(t);
  const std::size_t n = t.cols.size();
  for (std::size_t i = 0; i < n; ++i) {
    const Col& c = t.cols[i];
    dg_node_t* cell = child(t.header, DG_NODE_TYPE_BOX);
    put_enum(cell, DG_PROP_DIRECTION, DG_DIRECTION_ROW);
    put_enum(cell, DG_PROP_ALIGN, DG_ALIGN_CENTER);
    put_len(cell, DG_PROP_WIDTH, t.eff[i]);
    put_len(cell, DG_PROP_HEIGHT, t.hh);
    node_set_class(cell, c.sortable ? "cell sortable" : "cell");
    dg_node_t* label = child(cell, DG_NODE_TYPE_LABEL);
    put_f(label, DG_PROP_GROW, 1);
    put_len(label, DG_PROP_HEIGHT, t.hh);
    put_enum(label, DG_PROP_TEXT_ALIGN, c.align);
    put_f(label, DG_PROP_PADDING_L, 8);
    put_f(label, DG_PROP_PADDING_R, 8);
    dg_node_t* div = child(cell, DG_NODE_TYPE_BOX);
    put_len(div, DG_PROP_WIDTH, kDivW);
    put_len(div, DG_PROP_HEIGHT, std::max(1, t.hh - 12));
    put_enum(div, DG_PROP_CURSOR, c.resizable ? DG_CURSOR_RESIZE_EW : DG_CURSOR_DEFAULT);
    node_set_class(div, c.resizable ? "resizer" : "resizer fixed");
    if (c.resizable) node_set_drag_events(div, 1);
    if (c.sortable) node_set_drag_events(cell, 1);
    for (dg_node_t* n2 : {cell, div}) {
      if (NodeSlot* s = slot_of_unrestricted(n2)) s->table_owner = t.sv;
    }
    t.hcells.push_back(cell);
    t.hlabels.push_back(label);
    t.dividers.push_back(div);
  }
  put_len(t.header, DG_PROP_HEIGHT, t.hh);
  paint_titles(t);
  apply_widths(t);
}

std::string trim(const std::string& s) {
  const auto a = s.find_first_not_of(" \r");
  if (a == std::string::npos) return "";
  return s.substr(a, s.find_last_not_of(" \r") - a + 1);
}

}  // namespace

void table_build(dg_node_t* sv) {
  if (slot_of_unrestricted(sv) == nullptr) return;
  auto t = std::make_shared<TableState>();
  t->sv = sv;
  put_pct(sv, DG_PROP_WIDTH, 100);
  put_pct(sv, DG_PROP_HEIGHT, 100);
  put_enum(sv, DG_PROP_SCROLL_AXIS, DG_SCROLL_AXIS_HORIZONTAL);
  t->inner = child(sv, DG_NODE_TYPE_BOX);
  put_enum(t->inner, DG_PROP_DIRECTION, DG_DIRECTION_COLUMN);
  put_pct(t->inner, DG_PROP_HEIGHT, 100);
  t->header = child(t->inner, DG_NODE_TYPE_BOX);
  put_enum(t->header, DG_PROP_DIRECTION, DG_DIRECTION_ROW);
  put_len(t->header, DG_PROP_HEIGHT, t->hh);
  node_set_class(t->header, "header");
  t->body = child(t->inner, DG_NODE_TYPE_LIST);
  put_f(t->body, DG_PROP_GROW, 1);
  for (dg_node_t* n : {t->header, t->body}) {
    if (NodeSlot* s = slot_of_unrestricted(n)) s->table_owner = sv;
  }
  if (NodeSlot* b = slot_of_unrestricted(t->body)) b->row_height = t->rh;
  node_set_class(t->body, "body");
  if (NodeSlot* s = slot_of_unrestricted(sv)) {
    NodeSlot* b = slot_of_unrestricted(t->body);
    if (AppImpl* impl = app_of(sv->app); impl != nullptr && b != nullptr) {
      // The frame is drawn by the body list: border props on the table land on it.
      (void)impl->windows[s->window_index]->window->set_frame_part(s->node_id, b->node_id);
    }
  }
  node_set_resize_events(sv, 1);
  if (NodeSlot* slot = slot_of_unrestricted(sv)) slot->table = t;  // (node creation may move slots)
  apply_widths(*t);
}

// Spec: optional first line "row_height=40 header_height=32"; then one line per column,
// tab separated: title, width, min, max, flex, align (l|c|r), flags (s = sortable, f = fixed).
std::int32_t set_columns(dg_node_t* node, const char* spec) {
  if (node == nullptr) return DG_ERR_INVALID_ARGUMENT;
  TableState* t = state_of(node);
  if (t == nullptr) return slot_of(node) == nullptr ? DG_ERR_INVALID_HANDLE : DG_ERR_UNSUPPORTED;
  std::vector<Col> cols;
  int rh = t->rh, hh = t->hh;
  std::istringstream in(spec != nullptr ? spec : "");
  std::string line;
  bool first = true;
  while (std::getline(in, line)) {
    if (first && line.find('\t') == std::string::npos) {
      first = false;
      std::istringstream opts(line);
      std::string kv;
      while (opts >> kv) {
        const auto eq = kv.find('=');
        if (eq == std::string::npos) continue;
        const int v = std::atoi(kv.c_str() + eq + 1);
        if (kv.compare(0, eq, "row_height") == 0 && v > 0) rh = v;
        if (kv.compare(0, eq, "header_height") == 0 && v > 0) hh = v;
      }
      continue;
    }
    first = false;
    if (line.empty()) continue;
    std::vector<std::string> f;
    std::size_t pos = 0;
    while (true) {
      const auto tab = line.find('\t', pos);
      f.push_back(line.substr(pos, tab == std::string::npos ? std::string::npos : tab - pos));
      if (tab == std::string::npos) break;
      pos = tab + 1;
    }
    Col c;
    c.title = f[0];
    if (f.size() > 1 && !trim(f[1]).empty()) c.width = std::atoi(f[1].c_str());
    if (f.size() > 2 && !trim(f[2]).empty()) c.min = std::atoi(f[2].c_str());
    if (f.size() > 3 && !trim(f[3]).empty()) c.max = std::atoi(f[3].c_str());
    if (f.size() > 4 && !trim(f[4]).empty()) c.flex = std::atoi(f[4].c_str());
    if (f.size() > 5) {
      c.align = f[5] == "c" ? DG_TEXT_ALIGN_CENTER : f[5] == "r" ? DG_TEXT_ALIGN_RIGHT : DG_TEXT_ALIGN_LEFT;
    }
    if (f.size() > 6) {
      c.sortable = f[6].find('s') != std::string::npos;
      c.resizable = f[6].find('f') == std::string::npos;
    }
    if (c.max < c.min) c.max = c.min;
    cols.push_back(std::move(c));
    if (cols.size() > 256) return DG_ERR_INVALID_ARGUMENT;
  }
  t->cols = std::move(cols);
  t->rh = rh;
  t->hh = hh;
  t->eff.assign(t->cols.size(), 0);
  t->base.assign(t->cols.size(), 0);
  for (std::size_t i = 0; i < t->cols.size(); ++i) {
    t->eff[i] = t->base[i] = clamp_w(t->cols[i], t->cols[i].width);
  }
  t->sort_col = -1;
  if (NodeSlot* b = slot_of_unrestricted(t->body)) b->row_height = rh;
  layout(*t);
  t->rows.clear();
  build_columns(*t);
  provider_reinstall(t->body);
  return DG_ERR_OK;
}

// "W<TAB>sort_col<TAB>asc<TAB>w0<TAB>w1..." (the viewport width, the sort indicator, the widths).
std::int32_t get_columns(dg_node_t* node, char* buf, std::uint32_t cap, std::uint32_t* out_len) {
  if (node == nullptr) return DG_ERR_INVALID_ARGUMENT;
  TableState* t = state_of(node);
  if (t == nullptr) return slot_of(node) == nullptr ? DG_ERR_INVALID_HANDLE : DG_ERR_UNSUPPORTED;
  if (cap > 0 && buf == nullptr) return DG_ERR_INVALID_ARGUMENT;
  std::string s = std::to_string(t->W) + "\t" + std::to_string(t->sort_col) + "\t" + (t->sort_asc ? "1" : "0");
  for (int w : t->eff) s += "\t" + std::to_string(w);
  if (out_len != nullptr) *out_len = static_cast<std::uint32_t>(s.size());
  if (cap > 0) std::memcpy(buf, s.data(), std::min<std::size_t>(cap, s.size()));
  return DG_ERR_OK;
}

dg_node_t* component_part(dg_node_t* node, const char* name) {
  // `row:N`: the materialised row root of a lazy collection (LAZY/LIST/TREE/GRID, a table's body).
  if (node != nullptr && name != nullptr && std::strncmp(name, "row:", 4) == 0) {
    return lazy_row_root(table_body_of(node), std::atoi(name + 4), nullptr);
  }
  if (node != nullptr && name != nullptr) {
    NodeSlot* s = slot_of_unrestricted(node);
    if (s != nullptr && s->toggle) return toggle_part(node, name);
    if (s != nullptr && s->popup) return popup_part(node, name);
    if (s != nullptr && s->ovl) return ovl_part(node, name);
    if (s != nullptr && s->ctl) return ctl_part(node, name);
    if (s != nullptr && (s->component_kind == DG_COMPONENT_SLIDER || s->component_kind == DG_COMPONENT_PROGRESS)) return ctl_part(node, name);
  }
  TableState* t = node != nullptr ? state_of(node) : nullptr;
  if (t == nullptr || name == nullptr) return nullptr;
  const std::string n = name;
  if (n == "header") return t->header;
  if (n == "body" || n == "list") return t->body;
  if (n == "inner") return t->inner;
  const auto idx = [&](const char* prefix, const std::vector<dg_node_t*>& v) -> dg_node_t* {
    const std::size_t len = std::strlen(prefix);
    if (n.compare(0, len, prefix) != 0) return nullptr;
    const auto i = static_cast<std::size_t>(std::atoi(n.c_str() + len));
    return i < v.size() ? v[i] : nullptr;
  };
  if (dg_node_t* r = idx("cell:", t->hcells)) return r;
  return idx("resizer:", t->dividers);
}

dg_node_t* table_body_of(dg_node_t* node) {
  if (node == nullptr) return nullptr;
  NodeSlot* slot = slot_of_unrestricted(node);
  if (slot == nullptr || !slot->table) return node;
  return static_cast<TableState*>(slot->table.get())->body;
}

std::int32_t table_column_count(dg_node_t* body) {
  const TableState* t = state_of_body(body);
  return t != nullptr ? static_cast<std::int32_t>(t->cols.size()) : -1;
}

std::int32_t table_column_align(dg_node_t* body, std::int32_t col) {
  const TableState* t = state_of_body(body);
  return t != nullptr && col >= 0 && static_cast<std::size_t>(col) < t->cols.size()
             ? static_cast<std::int32_t>(t->cols[static_cast<std::size_t>(col)].align)
             : 0;
}

std::int32_t table_row_height(dg_node_t* body) {
  const TableState* t = state_of_body(body);
  return t != nullptr ? t->rh : 0;
}

// A fresh row root of a table body: .row, one box per column (the caller fills them).
bool table_row_build(dg_node_t* body, dg_node_t* root, std::vector<dg_node_t*>& boxes) {
  TableState* t = state_of_body(body);
  if (t == nullptr) return false;
  put_enum(root, DG_PROP_DIRECTION, DG_DIRECTION_ROW);
  put_len(root, DG_PROP_HEIGHT, t->rh);
  node_set_class(root, "row");
  RowCells rc;
  for (std::size_t i = 0; i < t->cols.size(); ++i) {
    dg_node_t* box = child(root, DG_NODE_TYPE_BOX);
    if (box == nullptr) continue;
    put_enum(box, DG_PROP_DIRECTION, DG_DIRECTION_ROW);
    put_enum(box, DG_PROP_ALIGN, DG_ALIGN_CENTER);
    put_len(box, DG_PROP_WIDTH, t->eff[i]);
    put_len(box, DG_PROP_HEIGHT, t->rh);
    put_f(box, DG_PROP_PADDING_L, 8);
    put_f(box, DG_PROP_PADDING_R, 8);
    rc.boxes.push_back(box);
  }
  rc.version = t->version;
  boxes = rc.boxes;
  t->rows[root] = std::move(rc);
  return true;
}

// Every bind of a table row: widths follow the columns when they changed.
void table_row_sync(dg_node_t* body, dg_node_t* root) {
  TableState* t = state_of_body(body);
  if (t == nullptr) return;
  const auto it = t->rows.find(root);
  if (it == t->rows.end() || it->second.version == t->version) return;
  it->second.version = t->version;
  for (std::size_t i = 0; i < it->second.boxes.size() && i < t->eff.size(); ++i) {
    put_len(it->second.boxes[i], DG_PROP_WIDTH, t->eff[i]);
  }
}

std::vector<dg_node_t*> table_row_boxes(dg_node_t* body, dg_node_t* root) {
  TableState* t = state_of_body(body);
  if (t == nullptr) return {};
  const auto it = t->rows.find(root);
  return it == t->rows.end() ? std::vector<dg_node_t*>{} : it->second.boxes;
}

std::int32_t table_call(dg_node_t* node, std::int32_t method, const dg_value* args, std::int32_t n) {
  TableState* t = state_of(node);
  if (t == nullptr) return DG_ERR_UNSUPPORTED;
  AppImpl& impl = *app_of(node->app);
  if (method == DG_METHOD_SORT_BY) {
    const int col = static_cast<int>(args[0].number);
    const bool asc = n < 2 || args[1].bits != 0;
    if (col == -1) {  // sort_by(-1): clear the sort indicator (row order is left as is)
      t->sort_col = -1;
      t->sort_asc = true;
      paint_titles(*t);
      return DG_ERR_OK;
    }
    if (col < 0 || static_cast<std::size_t>(col) >= t->cols.size()) return DG_ERR_VALUE_OUT_OF_RANGE;
    if (!t->cols[static_cast<std::size_t>(col)].sortable) return DG_ERR_NOT_APPLICABLE;
    t->sort_col = col;
    t->sort_asc = asc;
    paint_titles(*t);
    const std::int32_t rc = model_sort_view(t->body, col, asc ? 0 : 1);
    if (rc != DG_ERR_OK && rc != DG_ERR_NOT_APPLICABLE) return rc;
    return DG_ERR_OK;
  }
  if (method == DG_METHOD_SCROLL_TO) {
    // scroll_to(key [, align]): by row key with a model, else by row index.
    const std::int32_t align = n > 1 ? static_cast<std::int32_t>(args[1].number) : 0;
    const auto key = static_cast<std::uint64_t>(args[0].number);
    const std::int32_t rc = model_scroll_view_key(t->body, key, align);
    if (rc != DG_ERR_NOT_APPLICABLE) return rc;
    return lazy_scroll_to_row(t->body, static_cast<std::int32_t>(args[0].number), align);
  }
  if (method == DG_METHOD_SET_COLUMN_WIDTH) {
    const int col = static_cast<int>(args[0].number);
    const double w = n > 1 ? static_cast<double>(args[1].number) : 0.0;
    if (col < 0 || static_cast<std::size_t>(col) >= t->cols.size()) return DG_ERR_VALUE_OUT_OF_RANGE;
    set_width(impl, *t, col, static_cast<int>(w));
    return DG_ERR_OK;
  }
  if (method == DG_METHOD_REFRESH) return provider_refresh(t->body);
  return DG_ERR_UNSUPPORTED;
}

// Internal handling of the events of a table's parts; true = consumed (not queued for the host).
bool table_filter_event(AppImpl& impl, std::size_t index) {
  const dg_event e = impl.pending_events[index];
  if (e.node == nullptr) return false;
  NodeSlot* slot = slot_of_unrestricted(e.node);
  if (slot == nullptr) return false;
  if (slot->table) {  // the table node itself: the viewport width
    if (e.kind != DG_EVENT_RESIZED) return false;
    auto* t = static_cast<TableState*>(slot->table.get());
    if (e.x != t->W) {
      t->W = e.x;
      layout(*t);
      apply_widths(*t);
      push_event(impl, t->sv, DG_EVENT_RESIZE, -1, total(*t));
    }
    return true;
  }
  if (slot->table_owner == nullptr) return false;
  TableState* t = state_of(slot->table_owner);
  if (t == nullptr) return false;
  if (e.node == t->body) {
    if (e.kind == DG_EVENT_SELECT || e.kind == DG_EVENT_ACTIVATE) impl.pending_events[index].node = t->sv;
    return false;
  }
  if (e.kind != DG_EVENT_DRAG) return false;
  for (std::size_t i = 0; i < t->dividers.size(); ++i) {
    if (t->dividers[i] == e.node) {
      if (e.clicks == 0) {
        t->drag_col = static_cast<int>(i);
        t->drag_x = e.x;
        t->drag_w = t->eff[i];
      } else if (t->drag_col == static_cast<int>(i) && e.clicks == 1) {
        set_width(impl, *t, t->drag_col, t->drag_w + (e.x - t->drag_x));
      } else if (e.clicks == 2) {
        t->drag_col = -1;
      }
      return true;
    }
    if (t->hcells[i] == e.node) {
      if (e.clicks == 0) {
        t->down_col = static_cast<int>(i);
        t->down_x = e.x;
      } else if (e.clicks == 2 && t->down_col == static_cast<int>(i)) {
        const bool moved = std::abs(e.x - t->down_x) > 4;
        t->down_col = -1;
        if (!moved) sort_header(impl, *t, static_cast<int>(i));
      }
      return true;
    }
  }
  return false;
}

}  // namespace dg::abi
