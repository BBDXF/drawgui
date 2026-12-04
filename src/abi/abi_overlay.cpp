// ABI 0.28: DROPDOWN, MENU, MENUBAR, TOOLTIP, DIALOG and TABS (doc/design/components.md 6, 21).
// All of them are composed in C++ from BOX/label nodes, the POPUP layer (abi_popup.cpp) and a
// dg_model_t (ITEMS = a one-level model the component owns; dg_model_attach feeds an external one).
// The model is attached to a hidden LIST "data node" so the existing model machinery (views,
// change notification) is reused; the component re-reads the rows (model_dump) on every change.
//   DROPDOWN: field + arrow + popup list; keyboard open/arrows/Enter/Esc, typeahead; SELECT/CHANGE.
//   MENU/MENUBAR: tree-mode model, a popup per level (submenus anchored on their row); ACTIVATE(key).
//   TOOLTIP: popup shown after a hover delay over its parent (non-modal, never dismisses on a press).
//   DIALOG: modal popup with title/body/buttons parts; button -> ACTIVATE(key), Esc -> CLOSE.
//   TABS: tab row + one panel per tab; arrow keys select; ADD_ITEM / REMOVE_ITEM.

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <map>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include "drawgui/layout/layout_tree.h"
#include "drawgui/ui/ui_context.h"
#include "drawgui/widget/focus.h"
#include "abi_impl.h"
#include "abi_internal.h"

namespace dg::abi {
namespace {

using Clock = std::chrono::steady_clock;

struct Item {
  std::uint64_t key = 0, parent = 0;
  std::string text, shortcut;
  bool disabled = false, sep = false, has_children = false;
};

struct Level {
  std::uint64_t parent_key = 0;
  dg_node_t* pop = nullptr;
  dg_node_t* anchor_row = nullptr;  // submenu: the row it hangs off (else the anchor node / null)
  bool sub = false;
  std::vector<dg_node_t*> rows;     // one node per item shown (separators included)
  std::vector<int> item_of_row;
  int min_w = 0;                    // dropdown: the field width
};

struct RowRef {
  std::uint64_t level = 0;  // Level::parent_key
  int item = -1;            // index into Ovl::items (or a tab/button/title index)
};

struct Ovl {
  std::int32_t kind = 0;
  dg_node_t* node = nullptr;
  dg_node_t* data = nullptr;
  dg_model_t* own = nullptr;
  std::vector<Item> items;
  std::string item_text;  // DG_PROP_ITEM_TEXT: the label of the next ADD_ITEM
  std::int32_t placement = -1;
  bool has_sel = false;
  std::uint64_t sel_key = 0;
  // dropdown
  dg_node_t *field = nullptr, *arrow = nullptr;
  std::string placeholder, typed;
  Clock::time_point typed_at{};
  // menus
  std::map<std::uint64_t, Level> levels;
  dg_node_t* anchor = nullptr;
  std::vector<dg_node_t*> titles;  // menubar
  std::uint64_t open_title = 0;
  // shared: row/tab/button node -> what it is
  std::unordered_map<dg_node_t*, RowRef> refs;
  dg_node_t* want_focus = nullptr;
  dg_node_t* want_focus_pop = nullptr;
  // tooltip
  dg_node_t *pop = nullptr, *text = nullptr, *target = nullptr;
  Clock::time_point since{};
  bool timing = false;
  float delay = 500;
  // dialog
  dg_node_t *title = nullptr, *body = nullptr, *buttons = nullptr, *body_text = nullptr;
  // tabs
  dg_node_t* bar = nullptr;
  std::vector<dg_node_t*> tabs, inds;
  std::map<std::uint64_t, dg_node_t*> panels;
};

struct Ctx {
  std::vector<Ovl*> all;
  std::map<dg_node_t*, dg_node_t*> tips;  // target node -> its TOOLTIP node (the TOOLTIP prop)
};

Ctx& ctx_of(AppImpl& impl) {
  if (!impl.ovl) impl.ovl = std::make_shared<Ctx>();
  return *static_cast<Ctx*>(impl.ovl.get());
}

Ovl* ov(dg_node_t* n) {
  NodeSlot* s = n != nullptr ? slot_of_unrestricted(n) : nullptr;
  return s != nullptr ? static_cast<Ovl*>(s->ovl.get()) : nullptr;
}
Ovl* owner_of(dg_node_t* n) {
  NodeSlot* s = n != nullptr ? slot_of_unrestricted(n) : nullptr;
  return s != nullptr && s->ovl_owner != nullptr ? ov(s->ovl_owner) : nullptr;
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
void put_auto(dg_node_t* n, int prop) { put(n, prop, DG_VALUE_LENGTH, 0, DG_LENGTH_UNIT_AUTO); }
void put_enum(dg_node_t* n, int prop, std::uint32_t e) { put(n, prop, DG_VALUE_ENUM, 0, e); }
void put_bool(dg_node_t* n, int prop, bool b) { put(n, prop, DG_VALUE_BOOL, 0, b ? 1U : 0U); }
void put_f(dg_node_t* n, int prop, double v) { put(n, prop, DG_VALUE_FLOAT, v); }
void pad(dg_node_t* n, double v, double h) {
  put_f(n, DG_PROP_PADDING_T, v);
  put_f(n, DG_PROP_PADDING_B, v);
  put_f(n, DG_PROP_PADDING_L, h);
  put_f(n, DG_PROP_PADDING_R, h);
}

// Auto-width labels fill the available width in this engine (it has no max-content pass), so the
// overlay boxes are shrink-wrapped to the REAL shaped text width (CJK included) via the font catalog.
// Set per fill/open from the owning app; no byte-count estimate.
struct Meas {
  dg::FontCatalog* fonts = nullptr;
  dg::FontId font;
};
thread_local Meas g_meas;
void use_app(AppImpl& impl) {
  g_meas.fonts = impl.app.fonts();
  g_meas.font = impl.app.default_font();
}
void use_node(dg_node_t* n) { use_app(*app_of(n->app)); }
int est_px(const std::string& t) { return dg::measure_text_width(g_meas.fonts, g_meas.font, 14.0F, t); }

dg_node_t* mk(dg_node_t* parent, std::uint16_t type, const char* cls) {
  dg_node_t* c = node_create(parent->app, type);
  if (c == nullptr || node_insert_before(parent, c, nullptr) != DG_ERR_OK) return nullptr;
  if (cls != nullptr) node_set_class(c, cls);
  if (type == DG_NODE_TYPE_BOX) {  // a BOX defaults to 120 px: size to content
    put_auto(c, DG_PROP_WIDTH);
    put_auto(c, DG_PROP_HEIGHT);
  }
  return c;
}
dg_node_t* label(dg_node_t* parent, const std::string& text, const char* cls) {
  dg_node_t* l = mk(parent, DG_NODE_TYPE_LABEL, cls);
  if (l != nullptr) node_set_text(l, DG_PROP_TEXT, text.data(), static_cast<std::uint32_t>(text.size()));
  return l;
}
void set_text(dg_node_t* l, const std::string& t) {
  if (l != nullptr) node_set_text(l, DG_PROP_TEXT, t.data(), static_cast<std::uint32_t>(t.size()));
}
void owned(dg_node_t* n, dg_node_t* owner) {
  if (NodeSlot* s = slot_of_unrestricted(n)) s->ovl_owner = owner;
}

void push(AppImpl& impl, dg_node_t* node, std::uint32_t kind, int index, std::uint64_t key, double value) {
  dg_event e{};
  e.size = sizeof(dg_event);
  e.kind = kind;
  e.node = node;
  e.x = index;
  e.index = index;
  e.key = static_cast<std::int64_t>(key);
  e.value = value;
  const NodeSlot* slot = slot_of_unrestricted(node);
  if (slot != nullptr) e.window = impl.windows[slot->window_index]->self_handle;
  impl.pending_events.push_back(e);
}

dg_value fval(double n) {
  dg_value v{};
  v.size = sizeof(dg_value);
  v.type = DG_VALUE_FLOAT;
  v.number = static_cast<float>(n);
  return v;
}

bool is_press_down(const dg_event& e) { return e.clicks == 1 && e.y == 0; }

dg_node_t* new_popup(dg_node_t* parent) {
  dg_node_t* p = dg_create(parent, DG_COMPONENT_POPUP, nullptr, nullptr, 0);
  return p;
}
void popup_close(dg_node_t* pop) { (void)popup_call(pop, DG_METHOD_CLOSE, nullptr, 0); }
void popup_open(dg_node_t* pop) { (void)popup_call(pop, DG_METHOD_OPEN, nullptr, 0); }

void destroy_children(std::vector<dg_node_t*>& v) {
  for (dg_node_t* n : v) (void)node_remove(n);
  v.clear();
}

std::uint64_t next_key(const Ovl& o) {
  std::uint64_t k = 0;
  for (const Item& i : o.items) k = std::max(k, i.key);
  return k + 1;
}

// -- items ---------------------------------------------------------------------------------------

// Own model fed from the ITEMS text: columns text, shortcut text, flags number (1 disabled, 2 separator).
// Lines: [key<TAB>]label[<TAB>shortcut[<TAB>flags d|-]]; menus nest with leading '>' characters.
void ensure_own(Ovl& o) {
  if (o.own != nullptr) return;
  const std::int32_t cols[3] = {DG_MODEL_COL_TEXT, DG_MODEL_COL_TEXT, DG_MODEL_COL_NUMBER};
  const bool tree = o.kind == DG_COMPONENT_MENU || o.kind == DG_COMPONENT_MENUBAR;
  o.own = model_create(cols, 3, tree ? DG_MODEL_TREE : 0);
  if (o.own != nullptr && o.data != nullptr) model_attach(o.data, o.own);
}

void reload(Ovl& o);

std::int32_t parse_items(Ovl& o, const char* items) {
  if (o.own != nullptr && o.data != nullptr && provider_user_of(o.data) == nullptr) {  // external model replaced it
    o.own = nullptr;
  }
  ensure_own(o);
  if (o.own == nullptr) return DG_ERR_INTERNAL;
  model_batch(o.own, 1);
  model_clear(o.own);
  const std::string all = items != nullptr ? items : "";
  std::size_t pos = 0;
  std::uint64_t n = 0;
  std::vector<std::uint64_t> stack;  // key of the last item at each depth
  while (pos < all.size()) {
    std::size_t end = all.find('\n', pos);
    if (end == std::string::npos) end = all.size();
    std::string line = all.substr(pos, end - pos);
    pos = end + 1;
    if (line.empty()) continue;
    ++n;
    std::size_t depth = 0;
    while (depth < line.size() && line[depth] == '>') ++depth;
    line.erase(0, depth);
    std::vector<std::string> f;
    for (std::size_t a = 0;;) {
      const std::size_t t = line.find('\t', a);
      f.push_back(line.substr(a, t == std::string::npos ? std::string::npos : t - a));
      if (t == std::string::npos) break;
      a = t + 1;
    }
    std::uint64_t key = n;
    if (f.size() >= 2 && !f[0].empty() && f[0].find_first_not_of("0123456789") == std::string::npos) {
      key = std::strtoull(f[0].c_str(), nullptr, 10);
      f.erase(f.begin());
    }
    if (depth > stack.size()) depth = stack.size();
    const std::uint64_t parent = depth == 0 ? 0 : stack[depth - 1];
    if (model_add(o.own, key, parent) != DG_ERR_OK) continue;
    stack.resize(depth);
    stack.push_back(key);
    model_set_text(o.own, key, 0, f[0].c_str());
    if (f.size() > 1) model_set_text(o.own, key, 1, f[1].c_str());
    double flags = f[0] == "-" ? 2 : 0;
    if (f.size() > 2 && f[2].find('d') != std::string::npos) flags += 1;
    if (flags != 0) model_set_number(o.own, key, 2, static_cast<float>(flags));
  }
  model_batch(o.own, 0);
  reload(o);
  return DG_ERR_OK;
}

void rebuild_ui(Ovl& o);

void reload(Ovl& o) {
  o.items.clear();
  std::vector<ModelItem> rows;
  if (o.data != nullptr && model_dump(o.data, rows) == DG_ERR_OK) {
    for (const ModelItem& r : rows) {
      Item it;
      it.key = r.key;
      it.parent = r.parent;
      it.text = r.text;
      it.shortcut = r.text2;
      const auto fl = static_cast<int>(r.flags);
      it.disabled = (fl & 1) != 0;
      it.sep = (fl & 2) != 0;
      it.has_children = r.has_children;
      o.items.push_back(std::move(it));
    }
  }
  if (o.has_sel) {
    bool found = false;
    for (const Item& i : o.items) found = found || i.key == o.sel_key;
    if (!found) o.has_sel = false;
  }
  rebuild_ui(o);
}

int index_of_key(const Ovl& o, std::uint64_t key) {
  for (std::size_t i = 0; i < o.items.size(); ++i) {
    if (o.items[i].key == key) return static_cast<int>(i);
  }
  return -1;
}

std::vector<int> children_of(const Ovl& o, std::uint64_t parent) {
  std::vector<int> out;
  for (std::size_t i = 0; i < o.items.size(); ++i) {
    if (o.items[i].parent == parent) out.push_back(static_cast<int>(i));
  }
  return out;
}

// -- selection (dropdown / tabs) -----------------------------------------------------------------

void tabs_sync(Ovl& o);
void update_field(Ovl& o) {
  if (o.kind != DG_COMPONENT_DROPDOWN || o.field == nullptr) return;
  const int i = o.has_sel ? index_of_key(o, o.sel_key) : -1;
  set_text(o.field, i >= 0 ? o.items[static_cast<std::size_t>(i)].text : o.placeholder);
}

bool select_key(AppImpl& impl, Ovl& o, std::uint64_t key, bool emit) {
  const int i = index_of_key(o, key);
  if (i < 0) return false;
  const bool changed = !o.has_sel || o.sel_key != key;
  o.has_sel = true;
  o.sel_key = key;
  update_field(o);
  if (o.kind == DG_COMPONENT_TABS) tabs_sync(o);
  if (emit) {
    push(impl, o.node, DG_EVENT_SELECT, i, key, static_cast<double>(key));
    if (changed) push(impl, o.node, DG_EVENT_CHANGE, i, key, static_cast<double>(key));
  }
  return true;
}

// -- menu levels / dropdown popup ----------------------------------------------------------------

Level& level_for(Ovl& o, std::uint64_t parent_key) {
  Level& l = o.levels[parent_key];
  l.parent_key = parent_key;
  return l;
}

void clear_level_rows(Ovl& o, Level& l) {
  for (dg_node_t* r : l.rows) o.refs.erase(r);
  destroy_children(l.rows);
  l.item_of_row.clear();
}

// Builds (or rebuilds) the rows of one level: the items whose parent is `l.parent_key`.
void fill_level(Ovl& o, Level& l) {
  use_node(o.node);
  clear_level_rows(o, l);
  const bool menu = o.kind != DG_COMPONENT_DROPDOWN;
  int widest = 60;
  for (int i : children_of(o, l.parent_key)) {
    const Item& it = o.items[static_cast<std::size_t>(i)];
    dg_node_t* row = nullptr;
    if (it.sep) {
      row = mk(l.pop, DG_NODE_TYPE_BOX, "sep");
      if (row != nullptr) put_len(row, DG_PROP_HEIGHT, 1);
    } else {
      std::string cls = "item";
      if (it.disabled) cls += " disabled";
      if (!menu && o.has_sel && o.sel_key == it.key) cls += " current";
      row = mk(l.pop, DG_NODE_TYPE_BOX, cls.c_str());
      if (row == nullptr) continue;
      put_enum(row, DG_PROP_DIRECTION, DG_DIRECTION_ROW);
      put_enum(row, DG_PROP_ALIGN, DG_ALIGN_CENTER);
      put_f(row, DG_PROP_GAP, 24);
      pad(row, 5, 10);
      if (dg_node_t* lb = label(row, it.text, "label")) {
        put_len(lb, DG_PROP_WIDTH, est_px(it.text));
        put_f(lb, DG_PROP_GROW, 1);
      }
      if (menu && (!it.shortcut.empty() || it.has_children)) {
        dg_node_t* tail = label(row, it.has_children ? "\xE2\x80\xBA" : it.shortcut, it.has_children ? "chevron" : "shortcut");
        if (tail != nullptr) put_len(tail, DG_PROP_WIDTH, it.has_children ? 12 : est_px(it.shortcut));
      }
      if (!it.disabled) {
        node_set_behaviors(row, DG_BEHAVIOR_PRESSABLE);
        node_set_key_events(row, 1);
      }
      o.refs[row] = RowRef{l.parent_key, i};
    }
    if (row == nullptr) continue;
    owned(row, o.node);
    l.rows.push_back(row);
    l.item_of_row.push_back(i);
    if (!it.sep) widest = std::max(widest, est_px(it.text) + (menu && (!it.shortcut.empty() || it.has_children) ? 24 + est_px(it.has_children ? "  " : it.shortcut) : 0) + 20);
  }
  put_len(l.pop, DG_PROP_WIDTH, std::max(widest, l.min_w) + 10);
}

dg_node_t* row_of_item(const Level& l, int item) {
  for (std::size_t r = 0; r < l.rows.size(); ++r) {
    if (l.item_of_row[r] == item) return l.rows[r];
  }
  return nullptr;
}

dg_node_t* first_enabled_row(const Ovl& o, const Level& l, bool last) {
  dg_node_t* found = nullptr;
  for (std::size_t r = 0; r < l.rows.size(); ++r) {
    const Item& it = o.items[static_cast<std::size_t>(l.item_of_row[r])];
    if (it.sep || it.disabled) continue;
    found = l.rows[r];
    if (!last) break;
  }
  return found;
}

void ensure_level_popup(Ovl& o, Level& l) {
  if (l.pop != nullptr) return;
  l.pop = new_popup(o.node);
  if (l.pop == nullptr) return;
  owned(l.pop, o.node);
  node_set_class(l.pop, "dg-popup dg-menu-popup");
  if (NodeSlot* s = slot_of_unrestricted(l.pop)) s->ovl_owner = o.node;
  put_f(l.pop, DG_PROP_PADDING_T, 4);
}

void open_level(Ovl& o, Level& l, dg_node_t* anchor, std::int32_t placement, float offset, bool point, float px, float py) {
  ensure_level_popup(o, l);
  if (l.pop == nullptr) return;
  if (o.kind == DG_COMPONENT_DROPDOWN && anchor != nullptr) {
    std::int32_t x = 0, y = 0, w = 0, h = 0;
    if (node_get_rect(anchor, &x, &y, &w, &h) == DG_ERR_OK && w > 0) l.min_w = w;
  }
  fill_level(o, l);
  (void)popup_prop_set(l.pop, DG_PROP_PLACEMENT, placement);
  (void)popup_prop_set(l.pop, DG_PROP_OFFSET, offset);
  if (point) {
    const dg_value a[2] = {fval(px), fval(py)};
    (void)popup_call(l.pop, DG_METHOD_OPEN, a, 2);
  } else {
    (void)popup_set_anchor(l.pop, anchor);
    popup_open(l.pop);
  }
  // keyboard focus: the current item of a dropdown, the first enabled row of a menu
  dg_node_t* want = nullptr;
  if (o.kind == DG_COMPONENT_DROPDOWN && o.has_sel) want = row_of_item(l, index_of_key(o, o.sel_key));
  if (want == nullptr) want = first_enabled_row(o, l, false);
  o.want_focus = want;
  o.want_focus_pop = l.pop;
}

void close_all_levels(Ovl& o) {
  for (auto& [k, l] : o.levels) {
    if (l.pop != nullptr && popup_is_open(l.pop)) popup_close(l.pop);
  }
}

void open_sub(Ovl& o, dg_node_t* row, const RowRef& ref) {
  const Item& it = o.items[static_cast<std::size_t>(ref.item)];
  if (!it.has_children) return;
  Level& l = level_for(o, it.key);
  l.sub = true;
  l.anchor_row = row;
  if (l.pop != nullptr && popup_is_open(l.pop)) return;
  open_level(o, l, row, DG_PLACEMENT_RIGHT, -2, false, 0, 0);
}

void open_menu_at(Ovl& o, dg_node_t* anchor, bool point, float x, float y) {
  Level& l = level_for(o, 0);
  l.sub = false;
  open_level(o, l, anchor, o.placement >= 0 ? o.placement : DG_PLACEMENT_BOTTOM_START, 2, point, x, y);
}

void open_title(Ovl& o, std::size_t t) {
  if (t >= o.titles.size()) return;
  const auto it = o.refs.find(o.titles[t]);
  if (it == o.refs.end()) return;
  const Item& item = o.items[static_cast<std::size_t>(it->second.item)];
  close_all_levels(o);
  Level& l = level_for(o, item.key);
  l.sub = false;
  l.anchor_row = nullptr;
  o.open_title = item.key;
  open_level(o, l, o.titles[t], DG_PLACEMENT_BOTTOM_START, 0, false, 0, 0);
}

// -- tabs ----------------------------------------------------------------------------------------

void tabs_sync(Ovl& o) {
  for (std::size_t i = 0; i < o.tabs.size() && i < o.items.size(); ++i) {
    const bool sel = o.has_sel && o.items[i].key == o.sel_key;
    node_set_class(o.tabs[i], sel ? "tab selected" : "tab");
    if (i < o.inds.size() && o.inds[i] != nullptr) put_bool(o.inds[i], DG_PROP_VISIBLE, sel);
  }
  for (auto& [key, panel] : o.panels) put_bool(panel, DG_PROP_VISIBLE, o.has_sel && key == o.sel_key);
}

dg_node_t* panel_for(Ovl& o, std::uint64_t key) {
  if (index_of_key(o, key) < 0) return nullptr;
  auto it = o.panels.find(key);
  if (it != o.panels.end()) return it->second;
  dg_node_t* p = mk(o.node, DG_NODE_TYPE_BOX, "panel");
  if (p == nullptr) return nullptr;
  put_enum(p, DG_PROP_DIRECTION, DG_DIRECTION_COLUMN);
  put_f(p, DG_PROP_GROW, 1);
  put_bool(p, DG_PROP_VISIBLE, o.has_sel && key == o.sel_key);
  o.panels[key] = p;
  return p;
}

void rebuild_tabs(Ovl& o) {
  destroy_children(o.tabs);
  o.inds.clear();
  o.refs.clear();
  for (std::size_t i = 0; i < o.items.size(); ++i) {
    const Item& it = o.items[i];
    dg_node_t* tab = mk(o.bar, DG_NODE_TYPE_BOX, "tab");
    if (tab == nullptr) continue;
    put_enum(tab, DG_PROP_DIRECTION, DG_DIRECTION_COLUMN);
    put_enum(tab, DG_PROP_ALIGN, DG_ALIGN_STRETCH);
    pad(tab, 6, 14);
    put_len(tab, DG_PROP_WIDTH, est_px(it.text) + 28);
    label(tab, it.text, "label");
    dg_node_t* ind = mk(tab, DG_NODE_TYPE_BOX, "indicator");
    if (ind != nullptr) put_len(ind, DG_PROP_HEIGHT, 2);
    o.inds.push_back(ind);
    node_set_behaviors(tab, DG_BEHAVIOR_PRESSABLE);
    node_set_key_events(tab, 1);
    owned(tab, o.node);
    o.refs[tab] = RowRef{0, static_cast<int>(i)};
    o.tabs.push_back(tab);
  }
  // panels of removed items go away
  for (auto it = o.panels.begin(); it != o.panels.end();) {
    if (index_of_key(o, it->first) < 0) {
      (void)node_remove(it->second);
      it = o.panels.erase(it);
    } else {
      ++it;
    }
  }
  if (!o.has_sel && !o.items.empty()) {
    o.has_sel = true;
    o.sel_key = o.items.front().key;
  }
  tabs_sync(o);
}

void rebuild_menubar(Ovl& o) {
  destroy_children(o.titles);
  o.refs.clear();
  for (int i : children_of(o, 0)) {
    const Item& it = o.items[static_cast<std::size_t>(i)];
    dg_node_t* t = mk(o.node, DG_NODE_TYPE_BOX, it.disabled ? "bar-item disabled" : "bar-item");
    if (t == nullptr) continue;
    put_enum(t, DG_PROP_ALIGN, DG_ALIGN_CENTER);
    pad(t, 5, 12);
    put_len(t, DG_PROP_WIDTH, est_px(it.text) + 24);
    label(t, it.text, "label");
    if (!it.disabled) {
      node_set_behaviors(t, DG_BEHAVIOR_PRESSABLE);
      node_set_key_events(t, 1);
    }
    owned(t, o.node);
    o.refs[t] = RowRef{0, i};
    o.titles.push_back(t);
  }
}

void rebuild_ui(Ovl& o) {
  switch (o.kind) {
    case DG_COMPONENT_DROPDOWN: update_field(o); break;
    case DG_COMPONENT_TABS: rebuild_tabs(o); break;
    case DG_COMPONENT_MENUBAR: rebuild_menubar(o); break;
    case DG_COMPONENT_DIALOG: {
      if (o.buttons == nullptr) break;
      for (dg_node_t* b : o.titles) (void)node_remove(b);
      o.titles.clear();
      o.refs.clear();
      for (std::size_t i = 0; i < o.items.size(); ++i) {
        dg_node_t* b = dg_create(o.buttons, DG_COMPONENT_BUTTON, nullptr, nullptr, 0);
        if (b == nullptr) continue;
        node_set_text(b, DG_PROP_TEXT, o.items[i].text.data(), static_cast<std::uint32_t>(o.items[i].text.size()));
        put_len(b, DG_PROP_WIDTH, 96);
        owned(b, o.node);
        o.refs[b] = RowRef{0, static_cast<int>(i)};
        o.titles.push_back(b);
      }
      break;
    }
    default: break;
  }
  // open menus show the old rows: drop the cached popups' rows so the next open rebuilds
  if (o.kind == DG_COMPONENT_MENU || o.kind == DG_COMPONENT_MENUBAR || o.kind == DG_COMPONENT_DROPDOWN) {
    for (auto& [k, l] : o.levels) {
      if (l.pop != nullptr && !popup_is_open(l.pop)) clear_level_rows(o, l);
    }
  }
}

// -- build ---------------------------------------------------------------------------------------

void make_data(Ovl& o) {
  o.data = dg_create(o.node, DG_COMPONENT_LIST, nullptr, nullptr, 0);
  if (o.data == nullptr) return;
  put_bool(o.data, DG_PROP_VISIBLE, false);
  owned(o.data, o.node);
}

}  // namespace

bool ovl_is_kind(std::int32_t k) {
  return k == DG_COMPONENT_DROPDOWN || k == DG_COMPONENT_MENU || k == DG_COMPONENT_MENUBAR ||
         k == DG_COMPONENT_TOOLTIP || k == DG_COMPONENT_DIALOG || k == DG_COMPONENT_TABS;
}

void ovl_build(dg_node_t* node, dg_node_t* parent, std::int32_t kind) {
  NodeSlot* slot = slot_of_unrestricted(node);
  if (slot == nullptr) return;
  AppImpl& impl = *app_of(node->app);
  use_app(impl);
  auto o = std::make_shared<Ovl>();
  o->kind = kind;
  o->node = node;
  slot->ovl = o;
  ctx_of(impl).all.push_back(o.get());
  switch (kind) {
    case DG_COMPONENT_DROPDOWN: {
      node_set_class(node, "dg-dropdown");
      put_enum(node, DG_PROP_DIRECTION, DG_DIRECTION_ROW);
      put_enum(node, DG_PROP_ALIGN, DG_ALIGN_CENTER);
      put_enum(node, DG_PROP_JUSTIFY, DG_JUSTIFY_SPACE_BETWEEN);
      put_len(node, DG_PROP_WIDTH, 200);
      put_auto(node, DG_PROP_HEIGHT);
      put_f(node, DG_PROP_GAP, 8);
      pad(node, 6, 10);
      node_set_behaviors(node, DG_BEHAVIOR_PRESSABLE);
      node_set_key_events(node, 1);
      o->field = label(node, "", "field");
      o->arrow = label(node, "\xE2\x96\xBE", "arrow");
      make_data(*o);
      break;
    }
    case DG_COMPONENT_MENU:
    case DG_COMPONENT_DIALOG:
    case DG_COMPONENT_TOOLTIP:
      node_set_class(node, kind == DG_COMPONENT_MENU ? "dg-menu" : kind == DG_COMPONENT_DIALOG ? "dg-dialog-host" : "dg-tooltip-host");
      put_bool(node, DG_PROP_VISIBLE, false);  // a host: its popups hang on the window root
      if (kind == DG_COMPONENT_MENU) {
        make_data(*o);
      } else if (kind == DG_COMPONENT_TOOLTIP) {
        o->target = parent;  // hovers over its parent
        o->pop = new_popup(node);
        if (o->pop != nullptr) {
          owned(o->pop, node);
          node_set_class(o->pop, "dg-popup dg-tooltip");
          (void)popup_prop_set(o->pop, DG_PROP_DISMISS, 0);
          (void)popup_prop_set(o->pop, DG_PROP_PLACEMENT, DG_PLACEMENT_BOTTOM);
          (void)popup_prop_set(o->pop, DG_PROP_OFFSET, 6);
          pad(o->pop, 4, 8);
          o->text = label(o->pop, "", "text");
        }
      } else {
        o->pop = new_popup(node);
        if (o->pop != nullptr) {
          owned(o->pop, node);
          node_set_class(o->pop, "dg-popup dg-dialog");
          (void)popup_prop_set(o->pop, DG_PROP_MODAL, 1);
          (void)popup_prop_set(o->pop, DG_PROP_OFFSET, 0);
          put_len(o->pop, DG_PROP_MIN_WIDTH, 320);
          pad(o->pop, 16, 20);
          put_f(o->pop, DG_PROP_GAP, 12);
          o->title = label(o->pop, "", "title");
          o->body = mk(o->pop, DG_NODE_TYPE_BOX, "body");
          if (o->body != nullptr) put_enum(o->body, DG_PROP_DIRECTION, DG_DIRECTION_COLUMN);
          o->buttons = mk(o->pop, DG_NODE_TYPE_BOX, "buttons");
          if (o->buttons != nullptr) {
            put_enum(o->buttons, DG_PROP_DIRECTION, DG_DIRECTION_ROW);
            put_enum(o->buttons, DG_PROP_JUSTIFY, DG_JUSTIFY_END);
            put_f(o->buttons, DG_PROP_GAP, 8);
          }
        }
      }
      break;
    case DG_COMPONENT_MENUBAR:
      node_set_class(node, "dg-menubar");
      put_enum(node, DG_PROP_DIRECTION, DG_DIRECTION_ROW);
      put_enum(node, DG_PROP_ALIGN, DG_ALIGN_CENTER);
      put_auto(node, DG_PROP_HEIGHT);
      make_data(*o);
      break;
    case DG_COMPONENT_TABS:
      node_set_class(node, "dg-tabs");
      put_enum(node, DG_PROP_DIRECTION, DG_DIRECTION_COLUMN);
      o->bar = mk(node, DG_NODE_TYPE_BOX, "tab-bar");
      if (o->bar != nullptr) put_enum(o->bar, DG_PROP_DIRECTION, DG_DIRECTION_ROW);
      make_data(*o);
      break;
    default: break;
  }
}

void ovl_before_remove(dg_node_t* node) {
  AppImpl* impl = app_of(node->app);
  if (impl == nullptr) return;
  Ctx& c = ctx_of(*impl);
  if (auto it = c.tips.find(node); it != c.tips.end()) {  // a node with a TOOLTIP prop
    dg_node_t* tip = it->second;
    c.tips.erase(it);
    (void)node_remove(tip);
  }
  Ovl* o = ov(node);
  if (o == nullptr) return;
  c.all.erase(std::remove(c.all.begin(), c.all.end(), o), c.all.end());
  for (auto& [k, l] : o->levels) {
    if (l.pop != nullptr) (void)node_remove(l.pop);
  }
  o->levels.clear();
  if (o->pop != nullptr) (void)node_remove(o->pop);
  for (auto& [k, p] : o->panels) (void)node_remove(p);
  o->panels.clear();
  if (o->data != nullptr) (void)node_remove(o->data);
  o->data = nullptr;
  if (o->own != nullptr) model_destroy(o->own);
  o->own = nullptr;
}

dg_node_t* ovl_data_of(dg_node_t* node) {
  Ovl* o = ov(node);
  return o != nullptr ? o->data : nullptr;
}

void ovl_data_changed(dg_node_t* data) {
  Ovl* o = owner_of(data);
  if (o != nullptr && o->data == data) reload(*o);
}

std::int32_t ovl_set_items(dg_node_t* node, const char* items) {
  Ovl* o = ov(node);
  if (o == nullptr) return DG_ERR_UNSUPPORTED;
  if (o->kind == DG_COMPONENT_TOOLTIP) return DG_ERR_UNSUPPORTED;
  if (o->data == nullptr) {  // dialog: the items are its buttons
    o->items.clear();
    const std::string all = items != nullptr ? items : "";
    std::size_t pos = 0;
    std::uint64_t n = 0;
    while (pos < all.size()) {
      std::size_t end = all.find('\n', pos);
      if (end == std::string::npos) end = all.size();
      std::string line = all.substr(pos, end - pos);
      pos = end + 1;
      if (line.empty()) continue;
      Item it;
      it.key = ++n;
      const std::size_t tab = line.find('\t');
      if (tab != std::string::npos && line.find_first_not_of("0123456789") == tab) {
        it.key = std::strtoull(line.substr(0, tab).c_str(), nullptr, 10);
        line = line.substr(tab + 1);
      }
      it.text = line;
      o->items.push_back(std::move(it));
    }
    rebuild_ui(*o);
    return DG_ERR_OK;
  }
  return parse_items(*o, items);
}

std::int32_t ovl_set_anchor(dg_node_t* node, dg_node_t* anchor) {
  Ovl* o = ov(node);
  if (o == nullptr) return DG_ERR_UNSUPPORTED;
  if (anchor != nullptr && slot_of_unrestricted(anchor) == nullptr) return DG_ERR_INVALID_HANDLE;
  o->anchor = anchor;
  if (o->kind == DG_COMPONENT_TOOLTIP) o->target = anchor;
  if (o->kind == DG_COMPONENT_DIALOG && o->pop != nullptr) return popup_set_anchor(o->pop, anchor);
  return DG_ERR_OK;
}

bool ovl_set_text(dg_node_t* node, const char* utf8, std::uint32_t len) {
  Ovl* o = ov(node);
  if (o == nullptr) return false;
  const std::string t(utf8 != nullptr ? utf8 : "", len);
  switch (o->kind) {
    case DG_COMPONENT_DROPDOWN: o->placeholder = t; update_field(*o); return true;
    case DG_COMPONENT_TOOLTIP:
      set_text(o->text, t);
      use_node(node);
      if (o->pop != nullptr) put_len(o->pop, DG_PROP_WIDTH, est_px(t) + 20);
      return true;
    case DG_COMPONENT_DIALOG: set_text(o->title, t); return true;
    default: return false;
  }
}

dg_node_t* ovl_part(dg_node_t* node, const char* name) {
  Ovl* o = ov(node);
  if (o == nullptr || name == nullptr) return nullptr;
  const std::string n = name;
  const auto idx = [&](const char* prefix, const std::vector<dg_node_t*>& v) -> dg_node_t* {
    const std::size_t len = std::strlen(prefix);
    if (n.compare(0, len, prefix) != 0) return nullptr;
    const auto i = static_cast<std::size_t>(std::atoi(n.c_str() + len));
    return i < v.size() ? v[i] : nullptr;
  };
  switch (o->kind) {
    case DG_COMPONENT_DROPDOWN:
      if (n == "field") return o->field;
      if (n == "arrow") return o->arrow;
      if (n == "popup") return level_for(*o, 0).pop;
      if (n == "item" || n.compare(0, 5, "item:") == 0) {
        Level& l = level_for(*o, 0);
        const auto i = n.size() > 5 ? static_cast<std::size_t>(std::atoi(n.c_str() + 5)) : 0;
        return i < l.rows.size() ? l.rows[i] : nullptr;
      }
      break;
    case DG_COMPONENT_MENU:
    case DG_COMPONENT_MENUBAR:
      if (n == "menu" || n == "popup") return level_for(*o, 0).pop;
      if (n.compare(0, 5, "menu:") == 0) return level_for(*o, std::strtoull(n.c_str() + 5, nullptr, 10)).pop;
      if (n.compare(0, 6, "title:") == 0) return idx("title:", o->titles);
      if (n.compare(0, 5, "item:") == 0) {  // item:KEY = the row of that key (its level must have been opened)
        const std::uint64_t key = std::strtoull(n.c_str() + 5, nullptr, 10);
        for (auto& [k, l] : o->levels) {
          if (dg_node_t* r = row_of_item(l, index_of_key(*o, key))) return r;
        }
      }
      break;
    case DG_COMPONENT_TOOLTIP:
      if (n == "tooltip" || n == "popup") return o->pop;
      if (n == "text") return o->text;
      break;
    case DG_COMPONENT_DIALOG:
      if (n == "title") return o->title;
      if (n == "body") return o->body;
      if (n == "buttons") return o->buttons;
      if (n == "backdrop") return popup_part(o->pop, "backdrop");
      if (n == "popup") return o->pop;
      if (n.compare(0, 7, "button:") == 0) return idx("button:", o->titles);
      break;
    case DG_COMPONENT_TABS:
      if (n == "bar") return o->bar;
      if (n == "indicator" || n == "tab:selected") {
        const int i = o->has_sel ? index_of_key(*o, o->sel_key) : -1;
        if (i < 0 || static_cast<std::size_t>(i) >= o->tabs.size()) return nullptr;
        if (n == "tab:selected") return o->tabs[static_cast<std::size_t>(i)];
        return static_cast<std::size_t>(i) < o->inds.size() ? o->inds[static_cast<std::size_t>(i)] : nullptr;
      }
      if (n.compare(0, 4, "tab:") == 0) return idx("tab:", o->tabs);
      if (n == "panel") return o->has_sel ? panel_for(*o, o->sel_key) : nullptr;
      if (n.compare(0, 6, "panel:") == 0) return panel_for(*o, std::strtoull(n.c_str() + 6, nullptr, 10));
      break;
    default: break;
  }
  return nullptr;
}

std::int32_t ovl_prop_set(dg_node_t* node, std::int32_t id, double num, const std::string& text) {
  if (id == DG_PROP_TOOLTIP) {  // any node
    AppImpl& impl = *app_of(node->app);
    Ctx& c = ctx_of(impl);
    const auto it = c.tips.find(node);
    if (text.empty()) {
      if (it != c.tips.end()) {
        (void)node_remove(it->second);
        c.tips.erase(it);
      }
      return DG_ERR_OK;
    }
    dg_node_t* tip = it != c.tips.end() ? it->second : nullptr;
    if (tip == nullptr) {
      tip = dg_create(node, DG_COMPONENT_TOOLTIP, nullptr, nullptr, 0);
      if (tip == nullptr) return DG_ERR_INTERNAL;
      c.tips[node] = tip;
    }
    ovl_set_text(tip, text.data(), static_cast<std::uint32_t>(text.size()));
    return DG_ERR_OK;
  }
  Ovl* o = ov(node);
  if (o == nullptr) return DG_ERR_UNSUPPORTED;
  switch (id) {
    case DG_PROP_PLACEMENT:
      if (num < 0 || num > DG_PLACEMENT_AUTO) return DG_ERR_VALUE_OUT_OF_RANGE;
      o->placement = static_cast<std::int32_t>(num);
      if (o->pop != nullptr) (void)popup_prop_set(o->pop, DG_PROP_PLACEMENT, o->placement);
      return DG_ERR_OK;
    case DG_PROP_OPEN: {
      const dg_value* none = nullptr;
      return ovl_call(node, num != 0 ? DG_METHOD_OPEN : DG_METHOD_CLOSE, none, 0, nullptr);
    }
    case DG_PROP_DELAY: o->delay = static_cast<float>(std::max(0.0, num)); return DG_ERR_OK;
    case DG_PROP_BODY:
      if (o->kind != DG_COMPONENT_DIALOG || o->body == nullptr) return DG_ERR_UNSUPPORTED;
      if (o->body_text == nullptr) o->body_text = label(o->body, text, "text");
      else set_text(o->body_text, text);
      return DG_ERR_OK;
    case DG_PROP_ITEM_TEXT: o->item_text = text; return DG_ERR_OK;
    default: return DG_ERR_UNSUPPORTED;
  }
}

std::int32_t ovl_prop_get(dg_node_t* node, std::int32_t id, double* num, std::string* text) {
  Ovl* o = ov(node);
  if (o == nullptr) return DG_ERR_UNSUPPORTED;
  switch (id) {
    case DG_PROP_PLACEMENT: *num = o->placement < 0 ? DG_PLACEMENT_BOTTOM_START : o->placement; return DG_ERR_OK;
    case DG_PROP_OPEN: {
      bool open = o->pop != nullptr && popup_is_open(o->pop);
      for (auto& [k, l] : o->levels) open = open || (l.pop != nullptr && popup_is_open(l.pop));
      *num = open ? 1 : 0;
      return DG_ERR_OK;
    }
    case DG_PROP_SELECTED: *num = o->has_sel ? static_cast<double>(o->sel_key) : 0; return DG_ERR_OK;
    case DG_PROP_COUNT: *num = static_cast<double>(o->kind == DG_COMPONENT_MENU || o->kind == DG_COMPONENT_MENUBAR ? children_of(*o, 0).size() : o->items.size()); return DG_ERR_OK;
    case DG_PROP_DELAY: *num = o->delay; return DG_ERR_OK;
    case DG_PROP_TOOLTIP: case DG_PROP_BODY: case DG_PROP_ITEM_TEXT: (void)text; return DG_ERR_NOT_APPLICABLE;
    default: return DG_ERR_UNSUPPORTED;
  }
}

std::int32_t ovl_call(dg_node_t* node, std::int32_t method, const dg_value* args, std::int32_t n, dg_value* ret) {
  Ovl* o = ov(node);
  if (o == nullptr) return DG_ERR_UNSUPPORTED;
  AppImpl& impl = *app_of(node->app);
  switch (method) {
    case DG_METHOD_OPEN:
      switch (o->kind) {
        case DG_COMPONENT_DROPDOWN: open_menu_at(*o, node, false, 0, 0); return DG_ERR_OK;
        case DG_COMPONENT_MENU:
          if (n == 2) open_menu_at(*o, nullptr, true, args[0].number, args[1].number);
          else open_menu_at(*o, o->anchor, o->anchor == nullptr, 0, 0);
          return DG_ERR_OK;
        case DG_COMPONENT_MENUBAR: open_title(*o, 0); return DG_ERR_OK;
        case DG_COMPONENT_TOOLTIP:
        case DG_COMPONENT_DIALOG:
          if (o->pop == nullptr) return DG_ERR_INTERNAL;
          if (o->kind == DG_COMPONENT_TOOLTIP && o->target != nullptr) (void)popup_set_anchor(o->pop, o->target);
          if (n == 2 && o->kind == DG_COMPONENT_TOOLTIP) return popup_call(o->pop, DG_METHOD_OPEN, args, n);
          popup_open(o->pop);
          return DG_ERR_OK;
        default: return DG_ERR_UNSUPPORTED;
      }
    case DG_METHOD_CLOSE:
      close_all_levels(*o);
      if (o->pop != nullptr) popup_close(o->pop);
      o->timing = false;
      return DG_ERR_OK;
    case DG_METHOD_SELECT:
      if (n < 1) return DG_ERR_INVALID_ARGUMENT;
      return select_key(impl, *o, static_cast<std::uint64_t>(args[0].number), true) ? DG_ERR_OK : DG_ERR_NOT_FOUND;
    case DG_METHOD_GET_VALUE:
      if (ret != nullptr) {
        ret->type = DG_VALUE_FLOAT;
        ret->number = o->has_sel ? static_cast<float>(o->sel_key) : -1.0F;
      }
      return DG_ERR_OK;
    case DG_METHOD_ADD_ITEM: {
      if (o->kind != DG_COMPONENT_TABS && o->kind != DG_COMPONENT_DROPDOWN) return DG_ERR_UNSUPPORTED;
      if (o->own == nullptr && provider_user_of(o->data) != nullptr) {
        set_last_error("ADD_ITEM: items come from an attached model; add rows to it instead");
        return DG_ERR_NOT_APPLICABLE;
      }
      ensure_own(*o);
      const std::uint64_t key = n > 0 && args[0].number >= 1 ? static_cast<std::uint64_t>(args[0].number) : next_key(*o);
      const std::string text = !o->item_text.empty() ? o->item_text : "Item " + std::to_string(key);
      model_batch(o->own, 1);
      const std::int32_t rc = model_add(o->own, key, 0);
      if (rc == DG_ERR_OK) model_set_text(o->own, key, 0, text.c_str());
      model_batch(o->own, 0);
      o->item_text.clear();
      return rc;
    }
    case DG_METHOD_REMOVE_ITEM: {
      if (n < 1) return DG_ERR_INVALID_ARGUMENT;
      if (o->own == nullptr) return DG_ERR_NOT_APPLICABLE;
      return model_remove(o->own, static_cast<std::uint64_t>(args[0].number));
    }
    default: return DG_ERR_UNSUPPORTED;
  }
}

// -- events --------------------------------------------------------------------------------------

namespace {

dg_node_t* focus_next(const Ovl& o, const Level& l, dg_node_t* from, int dir) {
  const auto it = std::find(l.rows.begin(), l.rows.end(), from);
  if (it == l.rows.end()) return nullptr;
  auto i = static_cast<std::ptrdiff_t>(it - l.rows.begin());
  const auto n = static_cast<std::ptrdiff_t>(l.rows.size());
  for (std::ptrdiff_t k = 0; k < n; ++k) {
    i += dir;
    if (i < 0) i = n - 1;
    if (i >= n) i = 0;
    const Item& item = o.items[static_cast<std::size_t>(l.item_of_row[static_cast<std::size_t>(i)])];
    if (!item.sep && !item.disabled) return l.rows[static_cast<std::size_t>(i)];
  }
  return nullptr;
}

int typeahead(Ovl& o, const Level* l, int ch, int cur_item) {
  const auto now = Clock::now();
  if (now - o.typed_at > std::chrono::milliseconds(800)) o.typed.clear();
  o.typed_at = now;
  std::string c;
  if (ch < 0x80) c.push_back(static_cast<char>(ch >= 'A' && ch <= 'Z' ? ch + 32 : ch));
  else return -1;
  o.typed += c;
  const auto lower = [](std::string s) {
    for (char& x : s) x = static_cast<char>(x >= 'A' && x <= 'Z' ? x + 32 : x);
    return s;
  };
  std::vector<int> cand = l != nullptr ? l->item_of_row : children_of(o, 0);
  const std::size_t n = cand.size();
  std::size_t start = 0;
  for (std::size_t i = 0; i < n; ++i) {
    if (cand[i] == cur_item) start = o.typed.size() > 1 ? i : i + 1;
  }
  for (std::size_t k = 0; k < n; ++k) {
    const std::size_t i = (start + k) % n;
    const Item& it = o.items[static_cast<std::size_t>(cand[i])];
    if (it.sep || it.disabled) continue;
    if (lower(it.text).compare(0, o.typed.size(), o.typed) == 0) {
      return cand[i];
    }
  }
  return -1;
}

void dropdown_choose(AppImpl& impl, Ovl& o, std::uint64_t key) {
  close_all_levels(o);
  select_key(impl, o, key, true);
}

void menu_activate(AppImpl& impl, Ovl& o, int item) {
  const Item& it = o.items[static_cast<std::size_t>(item)];
  const std::uint64_t key = it.key;
  close_all_levels(o);
  push(impl, o.node, DG_EVENT_ACTIVATE, item, key, static_cast<double>(key));
}

bool row_event(AppImpl& impl, Ovl& o, const dg_event& e, const RowRef& ref) {
  Level& l = level_for(o, ref.level);
  const Item& it = o.items[static_cast<std::size_t>(ref.item)];
  if (e.kind == DG_EVENT_CLICK) {
    if (o.kind == DG_COMPONENT_DROPDOWN) dropdown_choose(impl, o, it.key);
    else if (it.has_children) open_sub(o, e.node, ref);
    else menu_activate(impl, o, ref.item);
    return true;
  }
  if (e.kind == DG_EVENT_KEY && is_press_down(e)) {
    if (e.key != 0 && e.x == 0) {  // typeahead
      const int hit = typeahead(o, &l, static_cast<int>(e.key), ref.item);
      if (hit >= 0) {
        if (dg_node_t* r = row_of_item(l, hit)) node_focus(r);
      }
      return true;
    }
    switch (e.x) {
      case DG_KEY_DOWN: if (dg_node_t* r = focus_next(o, l, e.node, 1)) node_focus(r); return true;
      case DG_KEY_UP: if (dg_node_t* r = focus_next(o, l, e.node, -1)) node_focus(r); return true;
      case DG_KEY_HOME: if (dg_node_t* r = first_enabled_row(o, l, false)) node_focus(r); return true;
      case DG_KEY_END: if (dg_node_t* r = first_enabled_row(o, l, true)) node_focus(r); return true;
      case DG_KEY_RIGHT:
        if (o.kind != DG_COMPONENT_DROPDOWN) {
          if (it.has_children) {
            open_sub(o, e.node, ref);
          } else if (o.kind == DG_COMPONENT_MENUBAR && !l.sub) {  // next bar menu
            for (std::size_t t = 0; t < o.titles.size(); ++t) {
              if (o.refs[o.titles[t]].item >= 0 && o.items[static_cast<std::size_t>(o.refs[o.titles[t]].item)].key == l.parent_key) {
                open_title(o, (t + 1) % o.titles.size());
                break;
              }
            }
          }
        }
        return true;
      case DG_KEY_LEFT:
        if (o.kind != DG_COMPONENT_DROPDOWN) {
          if (l.sub) {
            popup_close(l.pop);
          } else if (o.kind == DG_COMPONENT_MENUBAR) {
            for (std::size_t t = 0; t < o.titles.size(); ++t) {
              if (o.items[static_cast<std::size_t>(o.refs[o.titles[t]].item)].key == l.parent_key) {
                open_title(o, (t + o.titles.size() - 1) % o.titles.size());
                break;
              }
            }
          }
        }
        return true;
      default: return false;
    }
  }
  return false;
}

}  // namespace

dg_node_t* ovl_popup_event_target(dg_node_t* pop, bool* drop) {
  NodeSlot* slot = slot_of_unrestricted(pop);
  if (slot == nullptr || slot->ovl_owner == nullptr || !slot->popup) return nullptr;
  Ovl* o = ov(slot->ovl_owner);
  if (o == nullptr) return nullptr;
  bool report = o->kind == DG_COMPONENT_TOOLTIP || o->kind == DG_COMPONENT_DIALOG;
  for (auto& [k, l] : o->levels) {
    if (l.pop == pop && !l.sub) report = true;
  }
  if (o->kind == DG_COMPONENT_MENUBAR) report = false;
  *drop = !report;
  return slot->ovl_owner;
}

bool ovl_filter_event(AppImpl& impl, std::size_t index) {
  const dg_event e = impl.pending_events[index];
  if (e.node == nullptr) return false;
  NodeSlot* slot = slot_of_unrestricted(e.node);
  if (slot == nullptr) return false;
  Ovl* o = slot->ovl_owner != nullptr ? ov(slot->ovl_owner) : ov(e.node);
  if (o == nullptr) return false;
  const bool self = slot->ovl_owner == nullptr;
  if (o->kind == DG_COMPONENT_DROPDOWN && self) {
    Level& l = level_for(*o, 0);
    const bool open = l.pop != nullptr && popup_is_open(l.pop);
    if (e.kind == DG_EVENT_CLICK) {
      if (!open) open_menu_at(*o, o->node, false, 0, 0);
      return false;
    }
    if (e.kind == DG_EVENT_KEY && is_press_down(e) && !open) {
      if (e.key != 0 && e.x == 0) {  // closed typeahead: select the match directly
        const int cur = o->has_sel ? index_of_key(*o, o->sel_key) : -1;
        const int hit = typeahead(*o, nullptr, static_cast<int>(e.key), cur);
        if (hit >= 0) select_key(impl, *o, o->items[static_cast<std::size_t>(hit)].key, true);
      } else if (e.x == DG_KEY_DOWN || e.x == DG_KEY_UP) {
        open_menu_at(*o, o->node, false, 0, 0);
      }
    }
    return false;
  }
  if (o->kind == DG_COMPONENT_MENUBAR && self) return false;
  const auto ref = o->refs.find(e.node);
  if (ref == o->refs.end()) return false;
  const RowRef r = ref->second;
  switch (o->kind) {
    case DG_COMPONENT_DROPDOWN:
    case DG_COMPONENT_MENU:
      return row_event(impl, *o, e, r);
    case DG_COMPONENT_MENUBAR:
      if (r.level == 0 && std::find(o->titles.begin(), o->titles.end(), e.node) != o->titles.end()) {  // a bar title
        if (e.kind == DG_EVENT_CLICK) {
          const auto t = static_cast<std::size_t>(std::find(o->titles.begin(), o->titles.end(), e.node) - o->titles.begin());
          open_title(*o, t);
          return true;
        }
        if (e.kind == DG_EVENT_KEY && is_press_down(e)) {
          const auto t = static_cast<std::size_t>(std::find(o->titles.begin(), o->titles.end(), e.node) - o->titles.begin());
          if (e.x == DG_KEY_DOWN || e.x == DG_KEY_ENTER) open_title(*o, t);
          else if (e.x == DG_KEY_RIGHT && !o->titles.empty()) node_focus(o->titles[(t + 1) % o->titles.size()]);
          else if (e.x == DG_KEY_LEFT && !o->titles.empty()) node_focus(o->titles[(t + o->titles.size() - 1) % o->titles.size()]);
          return true;
        }
        return false;
      }
      return row_event(impl, *o, e, r);
    case DG_COMPONENT_DIALOG:
      if (e.kind == DG_EVENT_CLICK) {
        const Item& it = o->items[static_cast<std::size_t>(r.item)];
        push(impl, o->node, DG_EVENT_ACTIVATE, r.item, it.key, static_cast<double>(it.key));
        if (o->pop != nullptr) popup_close(o->pop);
        return true;
      }
      return false;
    case DG_COMPONENT_TABS:
      if (e.kind == DG_EVENT_CLICK && e.clicks <= 1) {
        select_key(impl, *o, o->items[static_cast<std::size_t>(r.item)].key, true);
        return true;
      }
      if (e.kind == DG_EVENT_KEY && is_press_down(e)) {
        const int n = static_cast<int>(o->items.size());
        int to = r.item;
        if (e.x == DG_KEY_RIGHT || e.x == DG_KEY_DOWN) to = (r.item + 1) % n;
        else if (e.x == DG_KEY_LEFT || e.x == DG_KEY_UP) to = (r.item + n - 1) % n;
        else if (e.x == DG_KEY_HOME) to = 0;
        else if (e.x == DG_KEY_END) to = n - 1;
        else return false;
        if (to != r.item) {
          select_key(impl, *o, o->items[static_cast<std::size_t>(to)].key, true);
          if (static_cast<std::size_t>(to) < o->tabs.size()) node_focus(o->tabs[static_cast<std::size_t>(to)]);
        }
        return true;
      }
      return false;
    default: return false;
  }
}

// Hover tooltips and the keyboard-focus hand-over of freshly opened popups.
bool ovl_tick(AppImpl& impl) {
  if (!impl.ovl) return false;
  Ctx& c = ctx_of(impl);
  bool changed = false;
  const auto now = Clock::now();
  const std::vector<Ovl*> all = c.all;
  for (Ovl* o : all) {
    if (o->want_focus != nullptr && o->want_focus_pop != nullptr && popup_ready(o->want_focus_pop)) {
      (void)node_focus(o->want_focus);
      o->want_focus = nullptr;
      changed = true;
    }
    if (o->kind != DG_COMPONENT_TOOLTIP || o->pop == nullptr) continue;
    dg_node_t* target = o->target;
    if (target == nullptr) {
      if (const NodeSlot* s = slot_of_unrestricted(o->node)) (void)s;
      continue;
    }
    NodeSlot* ts = slot_of_unrestricted(target);
    NodeSlot* ps = slot_of_unrestricted(o->pop);
    if (ts == nullptr || ps == nullptr || ts->state != NodeSlot::State::kLive) continue;
    dg::Window& win = *impl.windows[ts->window_index]->window;
    const auto hov = win.hovered_node();
    const bool inside = hov.has_value() && dg::is_within(win.layout().render(), ts->node_id, *hov);
    const bool open = popup_is_open(o->pop);
    if (inside && !open) {
      if (!o->timing) {
        o->timing = true;
        o->since = now;
      } else if (now - o->since >= std::chrono::milliseconds(static_cast<int>(o->delay))) {
        (void)popup_set_anchor(o->pop, target);
        popup_open(o->pop);
        o->timing = false;
        changed = true;
      }
    } else if (!inside) {
      o->timing = false;
      if (open) {
        popup_close(o->pop);
        changed = true;
      }
    }
  }
  return changed;
}

int ovl_wake_ms(AppImpl& impl) {
  if (!impl.ovl) return -1;
  int best = -1;
  const auto now = Clock::now();
  for (Ovl* o : ctx_of(impl).all) {
    if (o->kind == DG_COMPONENT_TOOLTIP && o->timing) {
      const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(
                            std::chrono::milliseconds(static_cast<int>(o->delay)) - (now - o->since)).count();
      const int ms = static_cast<int>(std::max<long long>(1, left));
      best = best < 0 ? ms : std::min(best, ms);
    }
  }
  return best;
}

}  // namespace dg::abi
