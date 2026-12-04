// ABI 0.23: CHECKBOX, SWITCH, RADIO and RADIO_GROUP components (doc/design/components.md section 6, 16).
// One toggle behaviour: the kind node is a row holding a toggle BOX part (.box/.track/.dot; focusable,
// carries the :checked pseudo-class so the existing .dg-checkbox/.dg-radio/.dg-switch rules still
// apply), its mark (.mark/.thumb/.dot/.indicator) and a .label. Clicks and Space/Enter on the box are
// turned into TOGGLE/CHANGE (checkbox, switch) or SELECT/CHANGE (radio, group) events on the kind node;
// radios share a RadioSet (exclusivity + arrow-key navigation) owned by a RADIO_GROUP or by an integer
// group id (DG_PROP_RADIO_GROUP).

#include <string_view>
#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "abi_impl.h"
#include "abi_internal.h"

namespace dg::abi {
namespace {

struct RadioSet {
  std::vector<dg_node_t*> radios;  // creation order
  dg_node_t* group = nullptr;      // owning RADIO_GROUP node, if any
};

struct TS {
  std::int32_t kind = 0;
  dg_node_t *self = nullptr, *box = nullptr, *mark = nullptr, *label = nullptr;
  bool checked = false, has_key = false;
  double key = 0;
  std::shared_ptr<RadioSet> set;  // radio: its set; group: the group's set
  int group_id = 0;
};

TS* ts_of(dg_node_t* n) {
  NodeSlot* s = n != nullptr ? slot_of_unrestricted(n) : nullptr;
  return s != nullptr ? static_cast<TS*>(s->toggle.get()) : nullptr;
}
bool live(dg_node_t* n) {
  NodeSlot* s = n != nullptr ? slot_of_unrestricted(n) : nullptr;
  return s != nullptr && s->state == NodeSlot::State::kLive;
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

dg_node_t* child(dg_node_t* parent, std::uint16_t type, const char* cls) {
  dg_node_t* c = node_create(parent->app, type);
  if (c == nullptr || node_insert_before(parent, c, nullptr) != DG_ERR_OK) return nullptr;
  if (cls != nullptr) node_set_class(c, cls);
  NodeSlot* s = slot_of_unrestricted(c);
  if (s != nullptr) s->toggle_owner = parent;
  if (type == DG_NODE_TYPE_LABEL && cls != nullptr && std::string_view(cls) == "label") {
    put_auto(c, DG_PROP_WIDTH);  // the label sizes to its text (the row's app size still wins)
    put_auto(c, DG_PROP_HEIGHT);
  }
  return c;
}

void set_box(TS& t, bool on) {
  dg_value v{};
  v.size = sizeof(dg_value);
  v.type = DG_VALUE_BOOL;
  v.bits = on ? 1u : 0u;
  node_set_prop(t.box, DG_PROP_CHECKED, &v);
  // The stylesheet cannot key a part on its ancestor's :checked, so the mark mirrors it as a class.
  if (t.mark != nullptr) {
    const char* base = t.kind == DG_COMPONENT_CHECKBOX ? "indicator mark" : t.kind == DG_COMPONENT_RADIO ? "dot mark" : "thumb mark";
    node_set_class(t.mark, (std::string(base) + (on ? " checked" : "")).c_str());
  }
}

void push_event(dg_node_t* node, std::uint32_t kind, int index, double key, double value) {
  AppImpl& impl = *app_of(node->app);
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

std::map<std::pair<void*, int>, std::shared_ptr<RadioSet>>& global_sets() {
  static std::map<std::pair<void*, int>, std::shared_ptr<RadioSet>> m;
  return m;
}

void prune(RadioSet& s) {
  s.radios.erase(std::remove_if(s.radios.begin(), s.radios.end(), [](dg_node_t* n) { return !live(n); }),
                 s.radios.end());
}

int index_in(RadioSet& s, dg_node_t* r) {
  for (std::size_t i = 0; i < s.radios.size(); ++i) {
    if (s.radios[i] == r) return static_cast<int>(i);
  }
  return -1;
}
double key_of(RadioSet& s, dg_node_t* r) {
  const TS* t = ts_of(r);
  if (t != nullptr && t->has_key) return t->key;
  return index_in(s, r);
}
dg_node_t* selected_of(RadioSet& s) {
  for (dg_node_t* r : s.radios) {
    const TS* t = ts_of(r);
    if (t != nullptr && t->checked) return r;
  }
  return nullptr;
}

void join(dg_node_t* radio, TS& t, std::shared_ptr<RadioSet> set) {
  if (t.set) {
    auto& v = t.set->radios;
    v.erase(std::remove(v.begin(), v.end(), radio), v.end());
  }
  t.set = std::move(set);
  t.set->radios.push_back(radio);
}

// Selects `radio`, clearing the others of its set; events only when `emit` and it was not selected.
void select_radio(dg_node_t* radio, bool emit) {
  TS* t = ts_of(radio);
  if (t == nullptr || !t->set) return;
  RadioSet& s = *t->set;
  prune(s);
  const bool changed = !t->checked;
  for (dg_node_t* r : s.radios) {
    TS* o = ts_of(r);
    if (o == nullptr) continue;
    o->checked = r == radio;
    set_box(*o, o->checked);
  }
  if (changed && emit) {
    const int idx = index_in(s, radio);
    const double key = key_of(s, radio);
    push_event(radio, DG_EVENT_SELECT, idx, key, 1);
    push_event(radio, DG_EVENT_CHANGE, idx, key, 1);
    if (s.group != nullptr && live(s.group)) {
      push_event(s.group, DG_EVENT_SELECT, idx, key, key);
      push_event(s.group, DG_EVENT_CHANGE, idx, key, key);
    }
  }
}

void set_checked_state(dg_node_t* node, TS& t, bool on, bool emit) {
  if (t.kind == DG_COMPONENT_RADIO) {
    if (on) select_radio(node, emit);
    else {
      t.checked = false;
      set_box(t, false);
    }
    return;
  }
  const bool changed = t.checked != on;
  t.checked = on;
  set_box(t, on);
  if (changed && emit) {
    push_event(node, DG_EVENT_TOGGLE, 0, 0, on ? 1 : 0);
    push_event(node, DG_EVENT_CHANGE, 0, 0, on ? 1 : 0);
  }
}

dg_node_t* ensure_label(dg_node_t* node, TS& t) {
  if (t.label == nullptr) t.label = child(node, DG_NODE_TYPE_LABEL, "label");
  return t.label;
}

dg_node_t* neighbour(dg_node_t* radio, int delta) {
  TS* t = ts_of(radio);
  if (t == nullptr || !t->set) return nullptr;
  RadioSet& s = *t->set;
  prune(s);
  const int n = static_cast<int>(s.radios.size());
  const int i = index_in(s, radio);
  if (n == 0 || i < 0) return nullptr;
  return s.radios[static_cast<std::size_t>(((i + delta) % n + n) % n)];
}

}  // namespace

void toggle_build(dg_node_t* node, dg_node_t* parent, std::int32_t kind) {
  NodeSlot* slot = slot_of_unrestricted(node);
  if (slot == nullptr) return;
  auto st = std::make_shared<TS>();
  st->kind = kind;
  st->self = node;
  slot->toggle = st;
  const bool is_group = kind == DG_COMPONENT_RADIO_GROUP;
  node_set_class(node, is_group ? "dg-radio-group" : kind == DG_COMPONENT_CHECKBOX ? "dg-checkbox-row" : "dg-control-row");
  put_enum(node, DG_PROP_DIRECTION, is_group ? DG_DIRECTION_COLUMN : DG_DIRECTION_ROW);
  put_auto(node, DG_PROP_WIDTH);
  put_auto(node, DG_PROP_HEIGHT);
  put(node, DG_PROP_GAP, DG_VALUE_FLOAT, is_group ? 6 : 8);
  if (is_group) {
    st->set = std::make_shared<RadioSet>();
    st->set->group = node;
    return;
  }
  put_enum(node, DG_PROP_ALIGN, DG_ALIGN_CENTER);
  const char* box_cls = kind == DG_COMPONENT_CHECKBOX ? "dg-checkbox box" : kind == DG_COMPONENT_RADIO ? "dg-radio box" : "dg-switch track";
  st->box = child(node, DG_NODE_TYPE_BOX, box_cls);
  if (st->box == nullptr) return;
  node_set_behaviors(st->box, DG_BEHAVIOR_TOGGLE | DG_BEHAVIOR_FOCUSABLE);
  put_enum(st->box, DG_PROP_DIRECTION, DG_DIRECTION_ROW);
  put_enum(st->box, DG_PROP_ALIGN, DG_ALIGN_CENTER);
  if (kind == DG_COMPONENT_SWITCH) {
    put_len(st->box, DG_PROP_WIDTH, 40);
    put_len(st->box, DG_PROP_HEIGHT, 20);
    st->mark = child(st->box, DG_NODE_TYPE_BOX, "thumb mark");
  } else {
    put_len(st->box, DG_PROP_WIDTH, 18);
    put_len(st->box, DG_PROP_HEIGHT, 18);
    put_enum(st->box, DG_PROP_JUSTIFY, DG_JUSTIFY_CENTER);
    if (kind == DG_COMPONENT_CHECKBOX) {
      st->mark = child(st->box, DG_NODE_TYPE_LABEL, "indicator mark");
      if (st->mark != nullptr) node_set_text(st->mark, DG_PROP_TEXT, "\xE2\x9C\x93", 3);
    } else {
      st->mark = child(st->box, DG_NODE_TYPE_BOX, "dot mark");
    }
  }
  if (kind == DG_COMPONENT_RADIO) {
    node_set_key_events(st->box, 1);
    TS* g = parent != nullptr ? ts_of(parent) : nullptr;
    std::shared_ptr<RadioSet> set;
    if (g != nullptr && g->kind == DG_COMPONENT_RADIO_GROUP) {
      set = g->set;
    } else {
      auto& slotset = global_sets()[{node->app, 0}];
      if (!slotset) slotset = std::make_shared<RadioSet>();
      set = slotset;
    }
    join(node, *st, set);
  }
}

bool toggle_set_prop(dg_node_t* node, std::uint16_t prop, const dg_value* v, std::int32_t* rc) {
  TS* t = ts_of(node);
  if (t == nullptr) return false;
  if (prop == DG_PROP_DISABLED && t->box != nullptr) {
    node_set_prop(t->box, prop, v);
    return false;  // the row follows too
  }
  if (prop == DG_PROP_CHECKED && t->kind != DG_COMPONENT_RADIO_GROUP) {
    set_checked_state(node, *t, v->bits != 0, false);
    *rc = DG_ERR_OK;
    return true;
  }
  if (prop == DG_PROP_VALUE) {
    const double x = static_cast<double>(v->number);
    if (t->kind == DG_COMPONENT_RADIO) {
      t->has_key = true;
      t->key = x;
      *rc = DG_ERR_OK;
      return true;
    }
    if (t->kind == DG_COMPONENT_RADIO_GROUP && t->set) {
      prune(*t->set);
      for (dg_node_t* r : t->set->radios) {
        if (key_of(*t->set, r) == x) select_radio(r, false);
      }
      *rc = DG_ERR_OK;
      return true;
    }
  }
  if (prop == DG_PROP_RADIO_GROUP && t->kind == DG_COMPONENT_RADIO) {
    t->group_id = static_cast<int>(v->number);
    auto& s = global_sets()[{node->app, t->group_id}];
    if (!s) s = std::make_shared<RadioSet>();
    join(node, *t, s);
    *rc = DG_ERR_OK;
    return true;
  }
  return false;
}

bool toggle_set_text(dg_node_t* node, const char* utf8, std::uint32_t len, std::int32_t* rc) {
  TS* t = ts_of(node);
  if (t == nullptr || t->kind == DG_COMPONENT_RADIO_GROUP) return false;
  dg_node_t* l = ensure_label(node, *t);
  *rc = l != nullptr ? node_set_text(l, DG_PROP_TEXT, utf8, len) : DG_ERR_INTERNAL;
  return true;
}

bool toggle_get_checked(dg_node_t* node, std::int32_t* out) {
  const TS* t = ts_of(node);
  if (t == nullptr || t->kind == DG_COMPONENT_RADIO_GROUP) return false;
  *out = t->checked ? 1 : 0;
  return true;
}

std::int32_t toggle_call(dg_node_t* node, std::int32_t method, const dg_value* args, std::int32_t n,
                         dg_value* ret) {
  TS* t = ts_of(node);
  if (t == nullptr) return DG_ERR_UNSUPPORTED;
  const bool group = t->kind == DG_COMPONENT_RADIO_GROUP;
  switch (method) {
    case DG_METHOD_FOCUS: {
      dg_node_t* target = t->box;
      if (group && t->set) {
        prune(*t->set);
        dg_node_t* sel = selected_of(*t->set);
        if (sel == nullptr && !t->set->radios.empty()) sel = t->set->radios.front();
        target = sel != nullptr ? ts_of(sel)->box : nullptr;
      }
      return target != nullptr ? node_focus(target) : DG_ERR_NOT_APPLICABLE;
    }
    case DG_METHOD_TOGGLE:
      if (group || t->kind == DG_COMPONENT_RADIO) return DG_ERR_UNSUPPORTED;
      set_checked_state(node, *t, !t->checked, true);
      return DG_ERR_OK;
    case DG_METHOD_SELECT:
      if (t->kind == DG_COMPONENT_RADIO) {
        select_radio(node, true);
        return DG_ERR_OK;
      }
      if (group && n > 0 && t->set) {
        prune(*t->set);
        for (dg_node_t* r : t->set->radios) {
          if (key_of(*t->set, r) == static_cast<double>(args[0].number)) {
            select_radio(r, true);
            return DG_ERR_OK;
          }
        }
        return DG_ERR_NOT_FOUND;
      }
      return DG_ERR_UNSUPPORTED;
    case DG_METHOD_GET_VALUE: {
      double v = 0;
      if (group && t->set) {
        prune(*t->set);
        dg_node_t* sel = selected_of(*t->set);
        v = sel != nullptr ? key_of(*t->set, sel) : -1;
      } else if (t->kind == DG_COMPONENT_RADIO && t->set) {
        v = key_of(*t->set, node);
      } else {
        v = t->checked ? 1 : 0;
      }
      if (ret != nullptr) {
        ret->type = DG_VALUE_FLOAT;
        ret->number = static_cast<float>(v);
      }
      return DG_ERR_OK;
    }
    default:
      return DG_ERR_UNSUPPORTED;
  }
}

// Group ITEMS: newline separated `text` or `key<TAB>text` lines become radios (key default = index).
std::int32_t toggle_set_items(dg_node_t* node, const char* items) {
  TS* t = ts_of(node);
  if (t == nullptr || t->kind != DG_COMPONENT_RADIO_GROUP) return DG_ERR_UNSUPPORTED;
  for (dg_node_t* r : std::vector<dg_node_t*>(t->set->radios)) node_remove(r);
  t->set->radios.clear();
  const std::string all = items != nullptr ? items : "";
  std::size_t pos = 0;
  int idx = 0;
  while (pos <= all.size() && !all.empty()) {
    std::size_t e = all.find('\n', pos);
    if (e == std::string::npos) e = all.size();
    std::string line = all.substr(pos, e - pos);
    pos = e + 1;
    if (line.empty() && e >= all.size()) break;
    double key = idx;
    const std::size_t tab = line.find('\t');
    if (tab != std::string::npos) {
      key = static_cast<double>(std::strtoull(line.c_str(), nullptr, 10));
      line = line.substr(tab + 1);
    }
    dg_node_t* r = create(node, DG_COMPONENT_RADIO, nullptr, nullptr, 0);
    if (r == nullptr) return DG_ERR_INTERNAL;
    TS* rt = ts_of(r);
    rt->has_key = true;
    rt->key = key;
    std::int32_t rc = DG_ERR_OK;
    toggle_set_text(r, line.data(), static_cast<std::uint32_t>(line.size()), &rc);
    ++idx;
  }
  return DG_ERR_OK;
}

dg_node_t* toggle_part(dg_node_t* node, const char* name) {
  TS* t = ts_of(node);
  if (t == nullptr || name == nullptr) return nullptr;
  const std::string n = name;
  if (n == "box" || n == "track") return t->box;
  if (n == "mark" || n == "thumb" || n == "dot" || n == "indicator") return t->mark;
  if (n == "label") return t->label;
  if (t->kind == DG_COMPONENT_RADIO && (n == "next" || n == "prev")) return neighbour(node, n == "next" ? 1 : -1);
  if (t->kind == DG_COMPONENT_RADIO_GROUP && n.compare(0, 6, "radio:") == 0 && t->set) {
    prune(*t->set);
    const auto i = static_cast<std::size_t>(std::atoi(n.c_str() + 6));
    return i < t->set->radios.size() ? t->set->radios[i] : nullptr;
  }
  return nullptr;
}

// Events of a toggle box: CLICK (pointer, Space, Enter) and KEY (radio arrows). true = consumed.
bool toggle_filter_event(AppImpl& impl, std::size_t index) {
  const dg_event e = impl.pending_events[index];
  if (e.node == nullptr || (e.kind != DG_EVENT_CLICK && e.kind != DG_EVENT_KEY)) return false;
  NodeSlot* slot = slot_of_unrestricted(e.node);
  if (slot == nullptr || slot->toggle_owner == nullptr) return false;
  dg_node_t* owner = slot->toggle_owner;
  TS* t = ts_of(owner);
  if (t == nullptr || t->box != e.node) return false;
  if (e.kind == DG_EVENT_KEY) {
    if (t->kind != DG_COMPONENT_RADIO || e.clicks != 1 || e.y != 0) return false;
    int delta = 0;
    if (e.x == DG_KEY_LEFT || e.x == DG_KEY_UP) delta = -1;
    else if (e.x == DG_KEY_RIGHT || e.x == DG_KEY_DOWN) delta = 1;
    if (delta == 0) return false;
    dg_node_t* to = neighbour(owner, delta);
    if (to == nullptr) return true;
    select_radio(to, true);
    if (TS* tt = ts_of(to)) node_focus(tt->box);
    return true;
  }
  // CLICK: the runtime already flipped the box's :checked; make the state the component's.
  impl.pending_events[index].node = owner;
  if (t->kind == DG_COMPONENT_RADIO) {
    if (t->checked) set_box(*t, true);  // clicking the selected radio keeps it selected
    else select_radio(owner, true);
    return false;
  }
  const std::int32_t now = node_get_checked(t->box);
  if (now >= 0) set_checked_state(owner, *t, now == 1, true);
  return false;
}

}  // namespace dg::abi
