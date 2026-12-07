// ABI 0.21: dg_model_t, the component-owned data model (docs: doc/design/components.md
// section 13). Keyed rows (uint64 keys), typed columns, optional tree, batch, and a VIEW
// (sort/filter) computed here over the rows - the rows are never reordered by it. Shown
// through the unified pull provider (dg_set_provider) of a LAZY list.

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "abi_impl.h"
#include "abi_internal.h"

struct dg_model_s;

// One attached component's view of a model: its own sort/filter/index (selection and scroll live
// in the list, by key).
struct dg_view_s {
  dg_model_s* model = nullptr;
  dg_node_t* node = nullptr;
  std::int32_t sort_col = -1;
  bool sort_desc = false;
  std::string filter;  // lower-cased
  std::vector<std::int32_t> filter_cols;
  std::vector<std::uint64_t> view;
  std::unordered_map<std::uint64_t, std::int32_t> index;  // key -> view index (lazy)
  bool index_valid = false;
};

namespace {

struct Cell {
  std::string text;   // TEXT: as set; NUMBER: formatted
  std::string lower;  // lower-cased `text` (sort/filter)
  double num = 0.0;   // NUMBER value / IMAGE,CHECK,USER id
};

struct Row {
  std::uint64_t key = 0;
  std::uint64_t parent = 0;
  bool expanded = false;
  bool loaded = false;  // ABI 0.25: expanded at least once (lazy tree children)
  std::vector<Cell> cells;
  std::vector<std::uint64_t> children;  // natural order (tree mode)
};

struct Bind {
  dg_model_bind_fn fn = nullptr;
  void* user = nullptr;
};

}  // namespace

struct dg_model_s {
  std::vector<std::int32_t> cols;
  std::vector<float> widths;
  std::vector<Bind> binds;
  bool tree = false;
  std::unordered_map<std::uint64_t, Row> rows;
  std::vector<std::uint64_t> roots;  // natural order of top-level rows
  int batch = 0;
  bool pending = false;     // something changed during a batch
  std::vector<std::unique_ptr<dg_view_s>> views;
  std::vector<std::vector<dg_node_t*>> cell_sets;  // per row root: its column cells
  std::vector<std::pair<dg_node_t*, dg_node_t*>> tree_parts;  // parallel: (indent, chevron) of tree rows
};

namespace dg::abi {
namespace {

bool valid_col(const dg_model_s& m, std::int32_t c) {
  return c >= 0 && static_cast<std::size_t>(c) < m.cols.size();
}

std::string lower_of(const std::string& s) {
  std::string o = s;
  for (char& ch : o) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
  return o;
}

std::string format_number(double v) {
  char buf[48];
  if (v == static_cast<double>(static_cast<long long>(v))) {
    std::snprintf(buf, sizeof buf, "%lld", static_cast<long long>(v));
  } else {
    std::snprintf(buf, sizeof buf, "%.2f", v);
  }
  return buf;
}

bool sortable(std::int32_t type) { return type != DG_MODEL_COL_USER; }
bool filterable(std::int32_t type) { return type == DG_MODEL_COL_TEXT || type == DG_MODEL_COL_NUMBER; }

bool row_matches(const dg_model_s& m, const dg_view_s& v, const Row& r) {
  if (v.filter.empty()) return true;
  const auto test = [&](std::int32_t c) {
    return filterable(m.cols[static_cast<std::size_t>(c)]) &&
           r.cells[static_cast<std::size_t>(c)].lower.find(v.filter) != std::string::npos;
  };
  if (v.filter_cols.empty()) {
    for (std::size_t c = 0; c < m.cols.size(); ++c) {
      if (test(static_cast<std::int32_t>(c))) return true;
    }
    return false;
  }
  for (std::int32_t c : v.filter_cols) {
    if (test(c)) return true;
  }
  return false;
}

void sort_rows(const dg_model_s& m, const dg_view_s& v, std::vector<const Row*>& rows) {
  if (v.sort_col < 0) return;
  const auto c = static_cast<std::size_t>(v.sort_col);
  const bool text = m.cols[c] == DG_MODEL_COL_TEXT;
  const bool desc = v.sort_desc;
  std::stable_sort(rows.begin(), rows.end(), [&](const Row* a, const Row* b) {
    const Cell& x = a->cells[c];
    const Cell& y = b->cells[c];
    const Cell& l = desc ? y : x;
    const Cell& r = desc ? x : y;
    return text ? l.lower < r.lower : l.num < r.num;
  });
}

// Tree: a row shows if it or a descendant matches the filter; children only when expanded
// (always while filtering).
bool tree_collect(const dg_model_s& m, const dg_view_s& v, const std::vector<std::uint64_t>& ids,
                  bool filtering, std::vector<std::uint64_t>& out) {
  std::vector<const Row*> level;
  level.reserve(ids.size());
  for (std::uint64_t id : ids) level.push_back(&m.rows.at(id));
  sort_rows(m, v, level);
  bool any = false;
  for (const Row* r : level) {
    const std::size_t mark = out.size();
    out.push_back(r->key);
    const bool self = !filtering || row_matches(m, v, *r);
    const bool sub = tree_collect(m, v, r->children, filtering, out);
    if (!(r->expanded || filtering)) out.resize(mark + 1);
    if (self || sub) {
      any = true;
    } else {
      out.resize(mark);
    }
  }
  return any;
}

void rebuild_view(dg_view_s& v) {
  const dg_model_s& m = *v.model;
  v.view.clear();
  const bool filtering = !v.filter.empty();
  if (m.tree) {
    tree_collect(m, v, m.roots, filtering, v.view);
  } else {
    std::vector<const Row*> rows;
    rows.reserve(m.roots.size());
    for (std::uint64_t id : m.roots) {
      const Row& r = m.rows.at(id);
      if (!filtering || row_matches(m, v, r)) rows.push_back(&r);
    }
    sort_rows(m, v, rows);
    v.view.reserve(rows.size());
    for (const Row* r : rows) v.view.push_back(r->key);
  }
  v.index_valid = false;
}

void ensure_index(dg_view_s& v) {
  if (v.index_valid) return;
  v.index.clear();
  v.index.reserve(v.view.size());
  for (std::size_t i = 0; i < v.view.size(); ++i) v.index[v.view[i]] = static_cast<std::int32_t>(i);
  v.index_valid = true;
}

bool attached(const dg_view_s& v) { return v.node != nullptr && provider_user_of(v.node) == &v; }

// Pushes the view into the list (count + keys keep selection/scroll by key), then rebinds.
void sync_list(dg_view_s& v) {
  const auto count = static_cast<std::int32_t>(v.view.size());
  if (coll_is_grid(v.node)) {  // grid: lazy rows hold several cells, selection is the grid's own
    lazy_set_count(v.node, coll_rows(v.node, count));
    lazy_rebind(v.node);
    return;
  }
  lazy_set_count(v.node, count);
  lazy_set_keys(v.node, v.view.empty() ? nullptr : v.view.data(), count);
  lazy_rebind(v.node);
}

bool col_affects(const dg_view_s& v, std::int32_t col) {
  if (col < 0 || v.sort_col == col) return true;  // structural change / sort column
  if (v.filter.empty()) return false;
  return v.filter_cols.empty() ||
         std::find(v.filter_cols.begin(), v.filter_cols.end(), col) != v.filter_cols.end();
}

// A change happened. `col` = the column whose cell changed (-1 = rows/structure). Every attached
// view refreshes: rebuilt + resynced when it is affected, else only a rebind when `row_key` is in
// its materialised range. Detached/stale views are dropped.
void changed(dg_model_s& m, std::int32_t col, std::uint64_t row_key = 0) {
  if (m.batch > 0) {
    m.pending = true;
    return;
  }
  m.views.erase(std::remove_if(m.views.begin(), m.views.end(),
                               [](const std::unique_ptr<dg_view_s>& v) { return !attached(*v); }),
                m.views.end());
  for (const auto& vp : m.views) {
    dg_view_s& v = *vp;
    if (col_affects(v, col)) {
      rebuild_view(v);
      sync_list(v);
      ovl_data_changed(v.node);
      continue;
    }
    if (row_key == 0) continue;
    ensure_index(v);
    const auto it = v.index.find(row_key);
    if (it == v.index.end()) continue;
    std::int32_t first = -1, last = -1;
    if (lazy_get_range(v.node, &first, &last) != DG_ERR_OK) continue;
    const std::int32_t at = coll_row_of_index(v.node, it->second);
    if (at >= first && at <= last) lazy_rebind(v.node);
  }
}

dg_view_s* find_view(dg_model_s* m, dg_node_t* list) {
  for (const auto& v : m->views) {
    if (v->node == list && attached(*v)) return v.get();
  }
  return nullptr;
}

// ---- default cell binding -----------------------------------------------------------

dg_node_t* make_child(dg_node_t* parent, std::uint16_t type) {
  dg_node_t* c = node_create(parent->app, type);
  if (c == nullptr || node_insert_before(parent, c, nullptr) != DG_ERR_OK) return nullptr;
  return c;
}

void set_width(dg_node_t* n, float w) {
  dg_value v{};
  v.size = sizeof(dg_value);
  v.type = DG_VALUE_LENGTH;
  v.number = w;
  node_set_prop(n, DG_PROP_WIDTH, &v);
}

void set_text(dg_node_t* n, const std::string& t) {
  node_set_text(n, DG_PROP_TEXT, t.data(), static_cast<std::uint32_t>(t.size()));
}

std::uint64_t model_provider(dg_node_t* list, std::int32_t op, std::int32_t index, dg_node_t* cell,
                             std::int32_t built, void* user) {
  auto* vw = static_cast<dg_view_s*>(user);
  dg_model_s* m = vw->model;
  switch (op) {
    case DG_PROVIDER_COUNT: return vw->view.size();
    case DG_PROVIDER_KEY:
      return index >= 0 && static_cast<std::size_t>(index) < vw->view.size()
                 ? vw->view[static_cast<std::size_t>(index)] : 0;
    case DG_PROVIDER_TYPE: return 0;
    case DG_PROVIDER_BIND: break;
    default: return 0;
  }
  if (index < 0 || static_cast<std::size_t>(index) >= vw->view.size()) return 0;
  const std::uint64_t key = vw->view[static_cast<std::size_t>(index)];
  const Row& row = m->rows.at(key);
  const std::size_t ncol = m->cols.size();
  std::vector<dg_node_t*>* set = nullptr;
  std::size_t set_idx = 0;
  if (built != -1) table_row_sync(list, cell);
  if (built == -1) {
    dg_value d{};
    d.size = sizeof(dg_value);
    d.type = DG_VALUE_ENUM;
    d.bits = DG_DIRECTION_ROW;
    node_set_prop(cell, DG_PROP_DIRECTION, &d);
    {
      // A row box is exactly one row high (DG_PROP_ROW_HEIGHT) and centres its
      // parts vertically; its text parts are content-sized, not row-sized.
      NodeSlot* lslot = slot_of_unrestricted(list);
      const std::int32_t rh = lslot != nullptr && lslot->row_height > 0 ? lslot->row_height : 24;
      dg_value h{};
      h.size = sizeof(dg_value);
      h.type = DG_VALUE_LENGTH;
      h.number = static_cast<float>(rh);
      node_set_prop(cell, DG_PROP_HEIGHT, &h);
      dg_value al{};
      al.size = sizeof(dg_value);
      al.type = DG_VALUE_ENUM;
      al.bits = DG_ALIGN_CENTER;
      node_set_prop(cell, DG_PROP_ALIGN, &al);
    }
    std::vector<dg_node_t*> boxes;  // TABLE body: one box per column, cells go inside
    const bool in_table = table_row_build(list, cell, boxes);
    m->cell_sets.emplace_back(ncol, nullptr);
    m->tree_parts.emplace_back(nullptr, nullptr);
    const bool tree_kind = m->tree && coll_is_tree(list);
    bool tree_first = true;
    set = &m->cell_sets.back();
    set_idx = m->cell_sets.size() - 1;
    node_set_user_data(cell, m->cell_sets.size());  // 1-based
    for (std::size_t c = 0; c < ncol; ++c) {
      const std::int32_t t = m->cols[c];
      dg_node_t* n = nullptr;
      dg_node_t* host = cell;
      if (in_table) {
        if (c >= boxes.size()) continue;
        host = boxes[c];
      }
      if (m->binds[c].fn != nullptr) {
        n = in_table ? host : make_child(cell, DG_NODE_TYPE_BOX);
      } else if (t == DG_MODEL_COL_TEXT || t == DG_MODEL_COL_NUMBER) {
        if (tree_kind && tree_first) {  // ABI 0.25: .indent + .chevron parts before the label
          tree_first = false;
          dg_node_t* ind = make_child(host, DG_NODE_TYPE_BOX);
          dg_node_t* chev = make_child(host, DG_NODE_TYPE_LABEL);
          if (ind != nullptr) node_set_class(ind, "indent");
          if (chev != nullptr) {
            node_set_class(chev, "chevron");
            set_width(chev, 18);
            dg_value full{};  // the whole row height is the hit target
            full.size = sizeof(dg_value);
            full.type = DG_VALUE_LENGTH;
            full.bits = DG_LENGTH_UNIT_PERCENT;
            full.number = 100;
            node_set_prop(chev, DG_PROP_HEIGHT, &full);
            node_set_drag_events(chev, 1);
          }
          m->tree_parts.back() = {ind, chev};
        }
        n = make_child(host, DG_NODE_TYPE_LABEL);
        if (!in_table && tree_kind && n != nullptr) {  // tree label: fill the row, text on the left
          dg_value g{};
          g.size = sizeof(dg_value);
          g.type = DG_VALUE_FLOAT;
          g.number = 1;
          node_set_prop(n, DG_PROP_GROW, &g);
          dg_value a{};
          a.size = sizeof(dg_value);
          a.type = DG_VALUE_ENUM;
          a.bits = DG_TEXT_ALIGN_LEFT;
          node_set_prop(n, DG_PROP_TEXT_ALIGN, &a);
        }
        if (in_table && n != nullptr) {
          dg_value g{};
          g.size = sizeof(dg_value);
          g.type = DG_VALUE_FLOAT;
          g.number = 1;
          node_set_prop(n, DG_PROP_GROW, &g);
          dg_value a{};
          a.size = sizeof(dg_value);
          a.type = DG_VALUE_ENUM;
          a.bits = static_cast<std::uint32_t>(table_column_align(list, static_cast<std::int32_t>(c)));
          node_set_prop(n, DG_PROP_TEXT_ALIGN, &a);
        }
      } else if (t == DG_MODEL_COL_IMAGE) {
        n = make_child(host, DG_NODE_TYPE_IMAGE);
      } else if (t == DG_MODEL_COL_CHECK) {
        n = make_child(host, DG_NODE_TYPE_CHECKBOX);
      }
      if (!in_table && n != nullptr && m->widths[c] > 0) set_width(n, m->widths[c]);
      (*set)[c] = n;
    }
  } else {
    std::uint64_t v = 0;
    node_get_user_data(cell, &v);
    if (v == 0 || v > m->cell_sets.size()) return 0;
    set_idx = static_cast<std::size_t>(v - 1);
    set = &m->cell_sets[set_idx];
  }
  const std::pair<dg_node_t*, dg_node_t*> tparts = m->tree_parts[set_idx];
  bool first_text = true;
  for (std::size_t c = 0; c < ncol; ++c) {
    dg_node_t* n = (*set)[c];
    if (n == nullptr) continue;
    const std::int32_t t = m->cols[c];
    if (m->binds[c].fn != nullptr) {
      m->binds[c].fn(m, key, index, static_cast<std::int32_t>(c), n, built, m->binds[c].user);
      continue;
    }
    const Cell& cl = row.cells[c];
    if (t == DG_MODEL_COL_TEXT || t == DG_MODEL_COL_NUMBER) {
      std::string text = cl.text;
      if (m->tree && first_text && tparts.second != nullptr) {
        std::size_t depth = 0;
        for (std::uint64_t p = row.parent; p != 0; p = m->rows.at(p).parent) ++depth;
        set_width(tparts.first, static_cast<float>(depth * 16));
        const bool expandable = !row.children.empty() || (coll_tree_lazy(list) && !row.loaded);
        const char* glyph = !expandable ? "" : (row.expanded ? "\xE2\x96\xBE" : "\xE2\x96\xB8");
        set_text(tparts.second, glyph);
      } else if (m->tree && first_text) {
        std::size_t depth = 0;
        for (std::uint64_t p = row.parent; p != 0; p = m->rows.at(p).parent) ++depth;
        const char* mark = row.children.empty() ? "  " : (row.expanded ? "- " : "+ ");
        text = std::string(depth * 2, ' ') + mark + text;
      }
      first_text = false;
      set_text(n, text);
    } else if (t == DG_MODEL_COL_IMAGE) {
      node_set_image_id(n, static_cast<std::int32_t>(cl.num));
    } else if (t == DG_MODEL_COL_CHECK) {
      dg_value v{};
      v.size = sizeof(dg_value);
      v.type = DG_VALUE_BOOL;
      v.bits = cl.num != 0.0 ? 1U : 0U;
      node_set_prop(n, DG_PROP_CHECKED, &v);
    }
  }
  return 0;
}

Row* find_row(dg_model_s* m, std::uint64_t key) {
  const auto it = m->rows.find(key);
  return it == m->rows.end() ? nullptr : &it->second;
}

std::int32_t insert_row(dg_model_s& m, std::uint64_t key, std::uint64_t parent) {
  if (key == 0 || m.rows.count(key) != 0) return DG_ERR_INVALID_ARGUMENT;
  if (parent != 0 && (!m.tree || find_row(&m, parent) == nullptr)) return DG_ERR_NOT_FOUND;
  Row r;
  r.key = key;
  r.parent = parent;
  r.cells.resize(m.cols.size());
  m.rows.emplace(key, std::move(r));
  (parent == 0 ? m.roots : m.rows.at(parent).children).push_back(key);
  return DG_ERR_OK;
}

void drop_subtree(dg_model_s& m, std::uint64_t key) {
  std::vector<std::uint64_t> stack{key};
  while (!stack.empty()) {
    const std::uint64_t k = stack.back();
    stack.pop_back();
    const auto it = m.rows.find(k);
    if (it == m.rows.end()) continue;
    for (std::uint64_t c : it->second.children) stack.push_back(c);
    m.rows.erase(it);
  }
}

std::vector<std::uint64_t>& siblings(dg_model_s& m, std::uint64_t parent) {
  return parent == 0 ? m.roots : m.rows.at(parent).children;
}

Cell* cell_of(dg_model_s* m, std::uint64_t key, std::int32_t col, std::int32_t* rc) {
  if (m == nullptr || !valid_col(*m, col)) { *rc = DG_ERR_INVALID_ARGUMENT; return nullptr; }
  Row* r = find_row(m, key);
  if (r == nullptr) { *rc = DG_ERR_NOT_FOUND; return nullptr; }
  *rc = DG_ERR_OK;
  return &r->cells[static_cast<std::size_t>(col)];
}

}  // namespace

dg_model_t* model_create(const std::int32_t* col_types, std::uint32_t count, std::uint32_t flags) {
  if (col_types == nullptr || count == 0 || count > 64) {
    set_last_error("dg_model_create: need 1..64 column types");
    return nullptr;
  }
  auto m = std::make_unique<dg_model_s>();
  for (std::uint32_t i = 0; i < count; ++i) {
    if (col_types[i] < DG_MODEL_COL_TEXT || col_types[i] > DG_MODEL_COL_USER) {
      set_last_error("dg_model_create: unknown column type");
      return nullptr;
    }
    m->cols.push_back(col_types[i]);
    m->widths.push_back(col_types[i] == DG_MODEL_COL_IMAGE || col_types[i] == DG_MODEL_COL_CHECK ? 24.0F : 120.0F);
  }
  m->binds.resize(count);
  m->tree = (flags & DG_MODEL_TREE) != 0;
  return m.release();
}

std::int32_t model_destroy(dg_model_t* m) {
  if (m == nullptr) return DG_ERR_INVALID_ARGUMENT;
  for (const auto& v : m->views) {
    if (attached(*v)) set_provider(v->node, nullptr, nullptr);
  }
  delete m;
  return DG_ERR_OK;
}

std::int32_t model_batch(dg_model_t* m, std::int32_t begin) {
  if (m == nullptr) return DG_ERR_INVALID_ARGUMENT;
  if (begin != 0) {
    ++m->batch;
    return DG_ERR_OK;
  }
  if (m->batch == 0) return DG_ERR_INVALID_ARGUMENT;
  if (--m->batch == 0 && m->pending) {
    m->pending = false;
    changed(*m, -1);  // a batch always re-syncs every view
  }
  return DG_ERR_OK;
}

std::int32_t model_add(dg_model_t* m, std::uint64_t key, std::uint64_t parent) {
  if (m == nullptr) return DG_ERR_INVALID_ARGUMENT;
  const std::int32_t rc = insert_row(*m, key, parent);
  if (rc == DG_ERR_OK) changed(*m, -1);
  return rc;
}

std::int32_t model_add_many(dg_model_t* m, const std::uint64_t* keys, std::uint32_t count,
                            std::uint64_t parent) {
  if (m == nullptr || (keys == nullptr && count > 0)) return DG_ERR_INVALID_ARGUMENT;
  std::unordered_set<std::uint64_t> seen;
  for (std::uint32_t i = 0; i < count; ++i) {
    if (keys[i] == 0 || m->rows.count(keys[i]) != 0 || !seen.insert(keys[i]).second) return DG_ERR_INVALID_ARGUMENT;
  }
  if (parent != 0 && (!m->tree || find_row(m, parent) == nullptr)) return DG_ERR_NOT_FOUND;
  for (std::uint32_t i = 0; i < count; ++i) insert_row(*m, keys[i], parent);
  changed(*m, -1);
  return DG_ERR_OK;
}

std::int32_t model_set_text(dg_model_t* m, std::uint64_t key, std::int32_t col, const char* text) {
  std::int32_t rc = 0;
  Cell* c = cell_of(m, key, col, &rc);
  if (c == nullptr) return rc;
  if (m->cols[static_cast<std::size_t>(col)] != DG_MODEL_COL_TEXT) return DG_ERR_TYPE_MISMATCH;
  c->text = text != nullptr ? text : "";
  c->lower = lower_of(c->text);
  changed(*m, col, key);
  return DG_ERR_OK;
}

std::int32_t model_set_number(dg_model_t* m, std::uint64_t key, std::int32_t col, float value) {
  std::int32_t rc = 0;
  Cell* c = cell_of(m, key, col, &rc);
  if (c == nullptr) return rc;
  if (m->cols[static_cast<std::size_t>(col)] != DG_MODEL_COL_NUMBER) return DG_ERR_TYPE_MISMATCH;
  c->num = value;
  c->text = format_number(value);
  c->lower = c->text;
  changed(*m, col, key);
  return DG_ERR_OK;
}

std::int32_t model_set_id(dg_model_t* m, std::uint64_t key, std::int32_t col, std::uint64_t value) {
  std::int32_t rc = 0;
  Cell* c = cell_of(m, key, col, &rc);
  if (c == nullptr) return rc;
  const std::int32_t t = m->cols[static_cast<std::size_t>(col)];
  if (t != DG_MODEL_COL_IMAGE && t != DG_MODEL_COL_CHECK && t != DG_MODEL_COL_USER) return DG_ERR_TYPE_MISMATCH;
  c->num = static_cast<double>(value);
  // USER ids can exceed 2^53: keep exact bits in `text` for USER
  if (t == DG_MODEL_COL_USER) c->text.assign(reinterpret_cast<const char*>(&value), sizeof value);
  changed(*m, col, key);
  return DG_ERR_OK;
}

std::int32_t model_get_text(dg_model_t* m, std::uint64_t key, std::int32_t col, char* buf,
                            std::uint32_t cap, std::uint32_t* out_len) {
  std::int32_t rc = 0;
  Cell* c = cell_of(m, key, col, &rc);
  if (c == nullptr) return rc;
  const std::int32_t t = m->cols[static_cast<std::size_t>(col)];
  if (t != DG_MODEL_COL_TEXT && t != DG_MODEL_COL_NUMBER) return DG_ERR_TYPE_MISMATCH;
  if (cap > 0 && buf == nullptr) return DG_ERR_INVALID_ARGUMENT;
  if (out_len != nullptr) *out_len = static_cast<std::uint32_t>(c->text.size());
  if (cap > 0) std::memcpy(buf, c->text.data(), std::min<std::size_t>(cap, c->text.size()));
  return DG_ERR_OK;
}

std::int32_t model_get_number(dg_model_t* m, std::uint64_t key, std::int32_t col, float* out) {
  std::int32_t rc = 0;
  Cell* c = cell_of(m, key, col, &rc);
  if (c == nullptr) return rc;
  if (out == nullptr) return DG_ERR_INVALID_ARGUMENT;
  if (m->cols[static_cast<std::size_t>(col)] != DG_MODEL_COL_NUMBER) return DG_ERR_TYPE_MISMATCH;
  *out = static_cast<float>(c->num);
  return DG_ERR_OK;
}

std::int32_t model_get_id(dg_model_t* m, std::uint64_t key, std::int32_t col, std::uint64_t* out) {
  std::int32_t rc = 0;
  Cell* c = cell_of(m, key, col, &rc);
  if (c == nullptr) return rc;
  if (out == nullptr) return DG_ERR_INVALID_ARGUMENT;
  const std::int32_t t = m->cols[static_cast<std::size_t>(col)];
  if (t != DG_MODEL_COL_IMAGE && t != DG_MODEL_COL_CHECK && t != DG_MODEL_COL_USER) return DG_ERR_TYPE_MISMATCH;
  if (t == DG_MODEL_COL_USER && c->text.size() == sizeof(std::uint64_t)) {
    std::memcpy(out, c->text.data(), sizeof(std::uint64_t));
  } else {
    *out = static_cast<std::uint64_t>(c->num);
  }
  return DG_ERR_OK;
}

std::int32_t model_remove(dg_model_t* m, std::uint64_t key) {
  if (m == nullptr) return DG_ERR_INVALID_ARGUMENT;
  Row* r = find_row(m, key);
  if (r == nullptr) return DG_ERR_NOT_FOUND;
  auto& sib = siblings(*m, r->parent);
  sib.erase(std::remove(sib.begin(), sib.end(), key), sib.end());
  drop_subtree(*m, key);
  changed(*m, -1);
  return DG_ERR_OK;
}

std::int32_t model_move(dg_model_t* m, std::uint64_t key, std::uint64_t parent, std::int32_t index) {
  if (m == nullptr) return DG_ERR_INVALID_ARGUMENT;
  Row* r = find_row(m, key);
  if (r == nullptr) return DG_ERR_NOT_FOUND;
  if (parent != 0 && (!m->tree || find_row(m, parent) == nullptr)) return DG_ERR_NOT_FOUND;
  for (std::uint64_t p = parent; p != 0; p = m->rows.at(p).parent) {
    if (p == key) return DG_ERR_INVALID_ARGUMENT;  // into its own subtree
  }
  auto& from = siblings(*m, r->parent);
  from.erase(std::remove(from.begin(), from.end(), key), from.end());
  auto& to = siblings(*m, parent);
  const std::size_t at = index < 0 || static_cast<std::size_t>(index) > to.size()
                             ? to.size() : static_cast<std::size_t>(index);
  to.insert(to.begin() + static_cast<std::ptrdiff_t>(at), key);
  r->parent = parent;
  changed(*m, -1);
  return DG_ERR_OK;
}

std::int32_t model_clear(dg_model_t* m) {
  if (m == nullptr) return DG_ERR_INVALID_ARGUMENT;
  m->rows.clear();
  m->roots.clear();
  changed(*m, -1);
  return DG_ERR_OK;
}

std::int32_t model_set_sort(dg_model_t* m, dg_node_t* list, std::int32_t col, std::int32_t descending) {
  list = table_body_of(list);
  if (m == nullptr) return DG_ERR_INVALID_ARGUMENT;
  dg_view_s* v = find_view(m, list);
  if (v == nullptr) return DG_ERR_NOT_APPLICABLE;
  if (col >= 0 && (!valid_col(*m, col) || !sortable(m->cols[static_cast<std::size_t>(col)]))) {
    return DG_ERR_INVALID_ARGUMENT;
  }
  v->sort_col = col < 0 ? -1 : col;
  v->sort_desc = descending != 0;
  rebuild_view(*v);
  sync_list(*v);
  return DG_ERR_OK;
}

std::int32_t model_set_filter(dg_model_t* m, dg_node_t* list, const char* text,
                              const std::int32_t* cols, std::uint32_t count) {
  list = table_body_of(list);
  if (m == nullptr || (cols == nullptr && count > 0)) return DG_ERR_INVALID_ARGUMENT;
  dg_view_s* v = find_view(m, list);
  if (v == nullptr) return DG_ERR_NOT_APPLICABLE;
  std::vector<std::int32_t> fc;
  for (std::uint32_t i = 0; i < count; ++i) {
    if (!valid_col(*m, cols[i])) return DG_ERR_INVALID_ARGUMENT;
    fc.push_back(cols[i]);
  }
  v->filter = lower_of(text != nullptr ? text : "");
  v->filter_cols = std::move(fc);
  rebuild_view(*v);
  sync_list(*v);
  return DG_ERR_OK;
}

std::int32_t model_set_expanded(dg_model_t* m, std::uint64_t key, std::int32_t expanded) {
  if (m == nullptr) return DG_ERR_INVALID_ARGUMENT;
  Row* r = find_row(m, key);
  if (r == nullptr) return DG_ERR_NOT_FOUND;
  if (!m->tree) return DG_ERR_NOT_APPLICABLE;
  r->expanded = expanded != 0;
  if (expanded != 0) r->loaded = true;
  changed(*m, -1);
  return DG_ERR_OK;
}

std::int32_t model_set_column_width(dg_model_t* m, std::int32_t col, float width) {
  if (m == nullptr || !valid_col(*m, col) || !(width >= 0)) return DG_ERR_INVALID_ARGUMENT;
  m->widths[static_cast<std::size_t>(col)] = width;
  return DG_ERR_OK;
}

std::int32_t model_set_bind(dg_model_t* m, std::int32_t col, dg_model_bind_fn fn, void* user) {
  if (m == nullptr || !valid_col(*m, col)) return DG_ERR_INVALID_ARGUMENT;
  m->binds[static_cast<std::size_t>(col)] = Bind{fn, user};
  return DG_ERR_OK;
}

// ABI 0.28: the rows of the model attached to `list` for the overlay kinds (dropdown/menu/tabs): a
// flat model in view order, a tree model in natural DFS order (expansion/filter ignored).
std::int32_t model_dump(dg_node_t* list, std::vector<ModelItem>& out) {
  out.clear();
  auto* v = static_cast<dg_view_s*>(provider_user_of(list));
  if (v == nullptr || v->model == nullptr) return DG_ERR_NOT_APPLICABLE;
  const dg_model_s& m = *v->model;
  std::int32_t text_col = -1, text2_col = -1, num_col = -1;
  for (std::size_t c = 0; c < m.cols.size(); ++c) {
    if (m.cols[c] == DG_MODEL_COL_TEXT) {
      if (text_col < 0) text_col = static_cast<std::int32_t>(c);
      else if (text2_col < 0) text2_col = static_cast<std::int32_t>(c);
    } else if (m.cols[c] == DG_MODEL_COL_NUMBER && num_col < 0) {
      num_col = static_cast<std::int32_t>(c);
    }
  }
  if (text_col < 0) return DG_ERR_INVALID_ARGUMENT;
  const auto emit = [&](const Row& r) {
    ModelItem it;
    it.key = r.key;
    it.parent = r.parent;
    it.text = r.cells[static_cast<std::size_t>(text_col)].text;
    if (text2_col >= 0) it.text2 = r.cells[static_cast<std::size_t>(text2_col)].text;
    if (num_col >= 0) it.flags = r.cells[static_cast<std::size_t>(num_col)].num;
    it.has_children = !r.children.empty();
    out.push_back(std::move(it));
  };
  if (m.tree) {
    std::vector<std::uint64_t> stack(m.roots.rbegin(), m.roots.rend());
    while (!stack.empty()) {
      const std::uint64_t k = stack.back();
      stack.pop_back();
      const Row& r = m.rows.at(k);
      emit(r);
      stack.insert(stack.end(), r.children.rbegin(), r.children.rend());
    }
  } else {
    for (std::uint64_t k : v->view) emit(m.rows.at(k));
  }
  return DG_ERR_OK;
}

std::int32_t model_attach(dg_node_t* list, dg_model_t* m) {
  if (list == nullptr) return DG_ERR_INVALID_ARGUMENT;
  if (dg_node_t* data = ovl_data_of(list)) list = data;
  list = table_body_of(list);
  if (m == nullptr) return set_provider(list, nullptr, nullptr);
  if (coll_is_tree(list) && !m->tree) {
    set_last_error("dg_model_attach: a tree needs a DG_MODEL_TREE model");
    return DG_ERR_INVALID_ARGUMENT;
  }
  // Validation (components.md section 13): a lazy list needs something drawable.
  bool drawable = false;
  for (std::size_t c = 0; c < m->cols.size(); ++c) {
    drawable = drawable || m->cols[c] != DG_MODEL_COL_USER || m->binds[c].fn != nullptr;
  }
  if (!drawable) {
    set_last_error("dg_model_attach: no drawable column (a USER column needs a bind)");
    return DG_ERR_INVALID_ARGUMENT;
  }
  auto v = std::make_unique<dg_view_s>();
  v->model = m;
  v->node = list;
  rebuild_view(*v);
  provider_mark_model(list);
  const std::int32_t rc = set_provider(list, &model_provider, v.get());
  if (rc != DG_ERR_OK) return rc;
  m->views.push_back(std::move(v));
  ovl_data_changed(list);
  return DG_ERR_OK;
}

std::int32_t model_count(dg_model_t* m, dg_node_t* list, std::int32_t total) {
  list = table_body_of(list);
  if (m == nullptr) return DG_ERR_INVALID_ARGUMENT;
  if (total != 0) return static_cast<std::int32_t>(m->rows.size());
  const dg_view_s* v = find_view(m, list);
  return v != nullptr ? static_cast<std::int32_t>(v->view.size()) : DG_ERR_NOT_APPLICABLE;
}

std::int32_t model_key_at(dg_model_t* m, dg_node_t* list, std::int32_t index, std::uint64_t* out_key) {
  list = table_body_of(list);
  if (m == nullptr || out_key == nullptr) return DG_ERR_INVALID_ARGUMENT;
  *out_key = 0;
  const dg_view_s* v = find_view(m, list);
  if (v == nullptr) return DG_ERR_NOT_APPLICABLE;
  if (index < 0 || static_cast<std::size_t>(index) >= v->view.size()) return DG_ERR_VALUE_OUT_OF_RANGE;
  *out_key = v->view[static_cast<std::size_t>(index)];
  return DG_ERR_OK;
}

std::int32_t model_index_of(dg_model_t* m, dg_node_t* list, std::uint64_t key) {
  list = table_body_of(list);
  dg_view_s* v = m != nullptr ? find_view(m, list) : nullptr;
  if (v == nullptr) return -1;
  ensure_index(*v);
  const auto it = v->index.find(key);
  return it == v->index.end() ? -1 : it->second;
}

std::int32_t model_select_key(dg_model_t* m, dg_node_t* list, std::uint64_t key) {
  list = table_body_of(list);
  const std::int32_t i = model_index_of(m, list, key);
  if (i < 0) return DG_ERR_NOT_FOUND;
  if (coll_is_grid(list)) return grid_select_index(list, i, false);
  return list_set_selected(list, i);
}

std::int32_t model_selected_key(dg_model_t* m, dg_node_t* list, std::uint64_t* out_key) {
  list = table_body_of(list);
  if (m == nullptr || out_key == nullptr) return DG_ERR_INVALID_ARGUMENT;
  *out_key = 0;
  if (find_view(m, list) == nullptr) return DG_ERR_NOT_APPLICABLE;
  if (coll_is_grid(list)) {
    *out_key = grid_selected_key(list);
    return DG_ERR_OK;
  }
  const std::int32_t sel = list_get_selected(list);
  return sel < 0 ? DG_ERR_OK : model_key_at(m, list, sel, out_key);
}

std::int32_t model_sort_view(dg_node_t* list, std::int32_t col, std::int32_t descending) {
  if (list == nullptr || !provider_is_model(list)) return DG_ERR_NOT_APPLICABLE;
  auto* v = static_cast<dg_view_s*>(provider_user_of(list));
  if (v == nullptr) return DG_ERR_NOT_APPLICABLE;
  return model_set_sort(v->model, list, col, descending);
}

std::int32_t model_scroll_view_key(dg_node_t* list, std::uint64_t key, std::int32_t align) {
  if (list == nullptr || !provider_is_model(list)) return DG_ERR_NOT_APPLICABLE;
  auto* v = static_cast<dg_view_s*>(provider_user_of(list));
  if (v == nullptr) return DG_ERR_NOT_APPLICABLE;
  return model_scroll_to_key(v->model, list, key, align);
}

std::int32_t model_scroll_to_key(dg_model_t* m, dg_node_t* list, std::uint64_t key, std::int32_t align) {
  list = table_body_of(list);
  const std::int32_t i = model_index_of(m, list, key);
  if (i < 0) return DG_ERR_NOT_FOUND;
  if (coll_is_grid(list)) return grid_scroll_index(list, i, align);
  return lazy_scroll_to_row(list, i, align);
}


// ---- ABI 0.25: view helpers for LIST / TREE / GRID --------------------------------------

namespace {
dg_view_s* view_of(dg_node_t* list) {
  if (list == nullptr || !provider_is_model(list)) return nullptr;
  return static_cast<dg_view_s*>(provider_user_of(list));
}
}  // namespace

std::int32_t model_view_index_of(dg_node_t* list, std::uint64_t key) {
  dg_view_s* v = view_of(list);
  return v != nullptr ? model_index_of(v->model, list, key) : -1;
}

std::uint64_t model_view_key_at(dg_node_t* list, std::int32_t index) {
  const dg_view_s* v = view_of(list);
  return v != nullptr && index >= 0 && static_cast<std::size_t>(index) < v->view.size()
             ? v->view[static_cast<std::size_t>(index)] : 0;
}

std::int32_t model_view_count(dg_node_t* list) {
  const dg_view_s* v = view_of(list);
  return v != nullptr ? static_cast<std::int32_t>(v->view.size()) : -1;
}

std::int32_t model_view_expand(dg_node_t* list, std::uint64_t key, std::int32_t mode, bool lazy,
                               bool* out_expanded, bool* out_fresh) {
  dg_view_s* v = view_of(list);
  if (v == nullptr) return DG_ERR_NOT_APPLICABLE;
  Row* r = find_row(v->model, key);
  if (r == nullptr) return DG_ERR_NOT_FOUND;
  const bool expandable = !r->children.empty() || (lazy && !r->loaded);
  bool want = mode == 2 ? !r->expanded : mode == 1;
  if (want && !expandable) want = false;
  const bool fresh = want && !r->expanded && r->children.empty() && !r->loaded;
  if (want == r->expanded && !fresh) {
    if (out_expanded != nullptr) *out_expanded = r->expanded;
    if (out_fresh != nullptr) *out_fresh = false;
    return DG_ERR_NOT_APPLICABLE;  // nothing changed
  }
  r->expanded = want;
  if (want) r->loaded = true;
  changed(*v->model, -1);
  if (out_expanded != nullptr) *out_expanded = want;
  if (out_fresh != nullptr) *out_fresh = fresh;
  return DG_ERR_OK;
}

std::int32_t model_view_tree_info(dg_node_t* list, std::uint64_t key, std::uint64_t* parent,
                                  bool* has_children, bool* expanded) {
  dg_view_s* v = view_of(list);
  if (v == nullptr) return DG_ERR_NOT_APPLICABLE;
  const Row* r = find_row(v->model, key);
  if (r == nullptr) return DG_ERR_NOT_FOUND;
  if (parent != nullptr) *parent = r->parent;
  if (has_children != nullptr) *has_children = !r->children.empty();
  if (expanded != nullptr) *expanded = r->expanded;
  return DG_ERR_OK;
}

std::int32_t model_view_expanded_keys(dg_node_t* list, std::vector<std::uint64_t>& out) {
  dg_view_s* v = view_of(list);
  if (v == nullptr) return DG_ERR_NOT_APPLICABLE;
  for (const auto& kv : v->model->rows) {
    if (kv.second.expanded) out.push_back(kv.first);
  }
  std::sort(out.begin(), out.end());
  return DG_ERR_OK;
}

}  // namespace dg::abi
