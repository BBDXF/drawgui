// ABI 0.24: BUTTON, SLIDER, PROGRESS, SPLITTER and TITLEBAR components (doc/design/components.md 6, 17).
//  - BUTTON: pressable BOX row + lazily created `.label` / `.icon` parts; CLICK also queues ACTIVATE.
//  - SLIDER / PROGRESS: the native slider / progress nodes registered as kinds (keyboard, drag and the
//    indeterminate sweep are the runtime's); SLIDER_CHANGED also queues CHANGE (value).
//  - SPLITTER: BOX (DG_PROP_DIRECTION = orientation) holding `first`, `handle`, `second`; dragging the
//    handle sets the first pane's size (DG_PROP_VALUE, px) and queues CHANGE + RESIZE.
//  - TITLEBAR: the window's built-in title bar (dg_titlebar_create) created through dg_create().

#include <algorithm>
#include <cstdint>
#include <memory>
#include <string>

#include "abi_impl.h"
#include "abi_internal.h"

namespace dg::abi {
namespace {

struct CS {
  std::int32_t kind = 0;
  dg_node_t *label = nullptr, *icon = nullptr;
  bool icon_only = false;
  std::uint32_t has_text = 0;                        // button
  dg_node_t *first = nullptr, *handle = nullptr, *second = nullptr;  // splitter
  double size = 200;
  double pmin = 0, pmax = 1, praw = 0;  // progress range and the last DG_PROP_VALUE (in that range)
  bool row = true;
  int drag_from = 0;
  double drag_size = 0;
};

CS* cs_of(dg_node_t* n) {
  NodeSlot* s = n != nullptr ? slot_of_unrestricted(n) : nullptr;
  return s != nullptr ? static_cast<CS*>(s->ctl.get()) : nullptr;
}

void put(dg_node_t* n, int prop, std::uint32_t type, double number, std::uint32_t bits = 0) {
  dg_value v{};
  v.size = sizeof(dg_value);
  v.type = type;
  v.number = static_cast<float>(number);
  v.bits = bits;
  node_set_prop(n, static_cast<std::uint16_t>(prop), &v);
}
void len(dg_node_t* n, int prop, double px) { put(n, prop, DG_VALUE_LENGTH, px, DG_LENGTH_UNIT_PX); }
void autol(dg_node_t* n, int prop) { put(n, prop, DG_VALUE_LENGTH, 0, DG_LENGTH_UNIT_AUTO); }
void en(dg_node_t* n, int prop, std::uint32_t e) { put(n, prop, DG_VALUE_ENUM, 0, e); }

dg_node_t* child(dg_node_t* parent, std::uint16_t type, const char* cls, dg_node_t* before = nullptr) {
  dg_node_t* c = node_create(parent->app, type);
  if (c == nullptr || node_insert_before(parent, c, before) != DG_ERR_OK) return nullptr;
  if (cls != nullptr) node_set_class(c, cls);
  NodeSlot* s = slot_of_unrestricted(c);
  if (s != nullptr) s->ctl_owner = parent;
  return c;
}

void push_event(AppImpl& impl, dg_node_t* node, std::uint32_t kind, int index, double value) {
  dg_event e{};
  e.size = sizeof(dg_event);
  e.kind = kind;
  e.node = node;
  e.x = index;
  e.index = index;
  e.value = value;
  const NodeSlot* slot = slot_of_unrestricted(node);
  if (slot != nullptr) e.window = impl.windows[slot->window_index]->self_handle;
  impl.pending_events.push_back(e);
}

void layout(dg_node_t* node, CS& c) {
  if (c.first == nullptr) return;
  (void)node;
  const int main_w = c.row ? DG_PROP_WIDTH : DG_PROP_HEIGHT, cross = c.row ? DG_PROP_HEIGHT : DG_PROP_WIDTH;
  for (dg_node_t* p : {c.first, c.handle, c.second}) {  // reset both axes: the orientation may have changed
    autol(p, DG_PROP_WIDTH);
    autol(p, DG_PROP_HEIGHT);
  }
  (void)cross;
  len(c.first, main_w, c.size);
  len(c.handle, main_w, 6);
  put(c.first, DG_PROP_GROW, DG_VALUE_FLOAT, 0);
  put(c.handle, DG_PROP_GROW, DG_VALUE_FLOAT, 0);
  put(c.second, DG_PROP_GROW, DG_VALUE_FLOAT, 1);
}

void set_size(AppImpl& impl, dg_node_t* node, CS& c, double px, bool emit) {
  std::int32_t w = 0, h = 0;
  if (node_get_rect(node, nullptr, nullptr, &w, &h) == DG_ERR_OK) {
    const double total = c.row ? w : h;
    if (total > 46) px = std::min(px, total - 6 - 20);
  }
  px = std::max(20.0, px);
  const bool changed = px != c.size;
  c.size = px;
  layout(node, c);
  if (changed && emit) {
    push_event(impl, node, DG_EVENT_CHANGE, 0, px);
    push_event(impl, node, DG_EVENT_RESIZE, 0, px);
  }
}

}  // namespace

bool ctl_is_kind(std::int32_t k) {
  return k == DG_COMPONENT_BUTTON || k == DG_COMPONENT_SLIDER || k == DG_COMPONENT_PROGRESS ||
         k == DG_COMPONENT_SPLITTER || k == DG_COMPONENT_TITLEBAR;
}

void ctl_build(dg_node_t* node, std::int32_t kind) {
  NodeSlot* slot = slot_of_unrestricted(node);
  if (slot == nullptr) return;
  if (kind == DG_COMPONENT_SLIDER) node_set_class(node, "dg-slider");
  if (kind == DG_COMPONENT_BUTTON) {
    slot->ctl = std::make_shared<CS>();
    static_cast<CS*>(slot->ctl.get())->kind = kind;
    node_set_class(node, "dg-button");
    node_set_behaviors(node, DG_BEHAVIOR_PRESSABLE);
    // Direction / alignment / gap / padding live in the default stylesheet
    // (`.dg-button`), so an app rule such as `justify-content: flex-start` wins.
    autol(node, DG_PROP_WIDTH);
    autol(node, DG_PROP_HEIGHT);
  } else if (kind == DG_COMPONENT_PROGRESS) {
    slot->ctl = std::make_shared<CS>();
    static_cast<CS*>(slot->ctl.get())->kind = kind;
    node_set_class(node, "dg-progress");
  } else if (kind == DG_COMPONENT_SPLITTER) {
    auto st = std::make_shared<CS>();
    st->kind = kind;
    slot->ctl = st;
    node_set_class(node, "dg-splitter");
    en(node, DG_PROP_DIRECTION, DG_DIRECTION_ROW);
    en(node, DG_PROP_ALIGN, DG_ALIGN_STRETCH);
    st->first = child(node, DG_NODE_TYPE_BOX, "first pane");
    st->handle = child(node, DG_NODE_TYPE_BOX, "handle");
    st->second = child(node, DG_NODE_TYPE_BOX, "second pane");
    if (st->first == nullptr || st->handle == nullptr || st->second == nullptr) return;
    node_set_drag_events(st->handle, 1);
    layout(node, *st);
  }
}

dg_node_t* ctl_create(dg_node_t* parent, std::int32_t kind) {
  if (kind != DG_COMPONENT_TITLEBAR) return nullptr;
  NodeSlot* ps = slot_of_unrestricted(parent);
  if (ps == nullptr || ps->state != NodeSlot::State::kLive) {
    set_last_error("dg_create: parent is not a live node");
    return nullptr;
  }
  AppImpl& impl = *app_of(parent->app);
  dg_node_t* tb = titlebar_create(impl.windows[ps->window_index]->self_handle, parent, "", 0, 0);
  if (tb == nullptr) return nullptr;
  if (NodeSlot* s = slot_of_unrestricted(tb)) {
    s->component_kind = kind;
    s->ctl = std::make_shared<CS>();
    static_cast<CS*>(s->ctl.get())->kind = kind;
  }
  return tb;
}

bool ctl_set_prop(dg_node_t* node, std::uint16_t prop, const dg_value* v, std::int32_t* rc) {
  CS* c = cs_of(node);
  if (c == nullptr || c->kind != DG_COMPONENT_SPLITTER) return false;
  if (prop == DG_PROP_VALUE) {
    set_size(*app_of(node->app), node, *c, static_cast<double>(v->number), false);
    *rc = DG_ERR_OK;
    return true;
  }
  if (prop == DG_PROP_DIRECTION) {
    c->row = v->bits != DG_DIRECTION_COLUMN;
    layout(node, *c);
    return false;  // the BOX direction itself is set natively
  }
  return false;
}

bool ctl_map_value(dg_node_t* node, std::uint16_t prop, const dg_value* in, dg_value* out) {
  CS* c = cs_of(node);
  if (c == nullptr || c->kind != DG_COMPONENT_PROGRESS || prop != DG_PROP_VALUE || in->type != DG_VALUE_FLOAT) {
    return false;
  }
  c->praw = in->number;
  *out = *in;
  out->number = static_cast<float>(std::clamp((c->praw - c->pmin) / (c->pmax - c->pmin), 0.0, 1.0));
  return true;
}

std::int32_t ctl_prop_set(dg_node_t* node, std::int32_t id, double num) {
  CS* c = cs_of(node);
  if (c == nullptr) return DG_ERR_UNSUPPORTED;
  if (c->kind == DG_COMPONENT_SPLITTER && id == DG_PROP_ORIENTATION) {
    dg_value v{};
    v.size = sizeof(dg_value);
    v.type = DG_VALUE_ENUM;
    v.bits = num >= 1 ? DG_DIRECTION_COLUMN : DG_DIRECTION_ROW;
    return node_set_prop(node, DG_PROP_DIRECTION, &v);
  }
  if (c->kind == DG_COMPONENT_PROGRESS && (id == DG_PROP_MIN || id == DG_PROP_MAX)) {
    const double lo = id == DG_PROP_MIN ? num : c->pmin, hi = id == DG_PROP_MAX ? num : c->pmax;
    if (!(lo < hi)) return DG_ERR_VALUE_OUT_OF_RANGE;
    c->pmin = lo;
    c->pmax = hi;
    dg_value v{};
    v.size = sizeof(dg_value);
    v.type = DG_VALUE_FLOAT;
    v.number = static_cast<float>(c->praw);
    return node_set_prop(node, DG_PROP_VALUE, &v);
  }
  return DG_ERR_UNSUPPORTED;
}

std::int32_t ctl_prop_get(dg_node_t* node, std::int32_t id, double* num) {
  const CS* c = cs_of(node);
  if (c == nullptr) return DG_ERR_UNSUPPORTED;
  if (c->kind == DG_COMPONENT_SPLITTER && id == DG_PROP_ORIENTATION) { *num = c->row ? 0 : 1; return DG_ERR_OK; }
  if (c->kind == DG_COMPONENT_PROGRESS && id == DG_PROP_MIN) { *num = c->pmin; return DG_ERR_OK; }
  if (c->kind == DG_COMPONENT_PROGRESS && id == DG_PROP_MAX) { *num = c->pmax; return DG_ERR_OK; }
  return DG_ERR_UNSUPPORTED;
}

// A button whose only content is its icon drops the label padding / gap
// (`.dg-button.dg-icon-only`), so the glyph is centred at size.icon.
void sync_icon_only(dg_node_t* node, CS& c) {
  const bool only = c.icon != nullptr && (c.label == nullptr || c.has_text == 0);
  if (only == c.icon_only) return;
  c.icon_only = only;
  if (only) node_add_class(node, "dg-icon-only"); else node_remove_class(node, "dg-icon-only");
}

void ctl_class_changed(dg_node_t* node) {
  CS* c = cs_of(node);
  if (c != nullptr && c->icon_only) node_add_class(node, "dg-icon-only");
}

bool ctl_set_text(dg_node_t* node, const char* utf8, std::uint32_t n, std::int32_t* rc) {
  CS* c = cs_of(node);
  if (c == nullptr) return false;
  if (c->kind == DG_COMPONENT_TITLEBAR) {
    *rc = titlebar_set_title(node, std::string(utf8 != nullptr ? utf8 : "", n).c_str());
    return true;
  }
  if (c->kind != DG_COMPONENT_BUTTON) return false;
  if (c->label == nullptr) {
    c->label = child(node, DG_NODE_TYPE_LABEL, "label");
  }
  c->has_text = (n != 0 || (utf8 != nullptr && utf8[0] != 0)) ? 1U : 0U;
  *rc = c->label != nullptr ? node_set_text(c->label, DG_PROP_TEXT, utf8, n) : DG_ERR_INTERNAL;
  sync_icon_only(node, *c);
  return true;
}

std::int32_t ctl_call(dg_node_t* node, std::int32_t kind, std::int32_t, dg_value* ret) {
  float v = 0;
  if (kind == DG_COMPONENT_SLIDER) {
    const std::int32_t rc = slider_get_value(node, &v);
    if (rc != DG_ERR_OK) return rc;
  } else if (const CS* c = cs_of(node); kind == DG_COMPONENT_SPLITTER && c != nullptr) {
    v = static_cast<float>(c->size);
  } else {
    return DG_ERR_UNSUPPORTED;  // progress: read what you set
  }
  if (ret != nullptr) {
    ret->type = DG_VALUE_FLOAT;
    ret->number = v;
  }
  return DG_ERR_OK;
}

dg_node_t* ctl_part(dg_node_t* node, const char* name) {
  if (node == nullptr || name == nullptr) return nullptr;
  const std::string n = name;
  NodeSlot* s = slot_of_unrestricted(node);
  if (s != nullptr && (s->component_kind == DG_COMPONENT_SLIDER || s->component_kind == DG_COMPONENT_PROGRESS)) {
    return (n == "track" || n == "fill" || n == "thumb" || n == "bar") ? node : nullptr;
  }
  CS* c = cs_of(node);
  if (c == nullptr) return nullptr;
  if (c->kind == DG_COMPONENT_BUTTON) {
    if (n == "label") {
      if (c->label == nullptr) {
        c->label = child(node, DG_NODE_TYPE_LABEL, "label");
      }
      return c->label;
    }
    if (n == "icon") {
      if (c->icon == nullptr) {
        c->icon = child(node, DG_NODE_TYPE_IMAGE, "icon", c->label != nullptr ? c->label : nullptr);
        if (c->icon != nullptr) {  // a glyph-sized slot (size.icon), not the 64px image default
          len(c->icon, DG_PROP_WIDTH, 20);  // size.icon
          len(c->icon, DG_PROP_HEIGHT, 20);
          if (c->label != nullptr) {  // content-sized label, so icon + label sit side by side
            autol(c->label, DG_PROP_WIDTH);
            autol(c->label, DG_PROP_HEIGHT);
          }
        }
      }
      sync_icon_only(node, *c);
      return c->icon;
    }
  } else if (c->kind == DG_COMPONENT_SPLITTER) {
    if (n == "first") return c->first;
    if (n == "handle") return c->handle;
    if (n == "second") return c->second;
  } else if (c->kind == DG_COMPONENT_TITLEBAR) {
    if (n == "slot") return titlebar_slot(node);
  }
  return nullptr;
}

// SLIDER_CHANGED -> CHANGE; CLICK on a BUTTON -> ACTIVATE; DRAG on a splitter handle. true = consumed.
bool ctl_filter_event(AppImpl& impl, std::size_t index) {
  const dg_event e = impl.pending_events[index];
  if (e.node == nullptr) return false;
  NodeSlot* slot = slot_of_unrestricted(e.node);
  if (slot == nullptr) return false;
  if (e.kind == DG_EVENT_SLIDER_CHANGED && slot->component_kind == DG_COMPONENT_SLIDER) {
    float v = 0;
    slider_get_value(e.node, &v);
    push_event(impl, e.node, DG_EVENT_CHANGE, 0, v);
    return false;
  }
  if (e.kind == DG_EVENT_CLICK && slot->component_kind == DG_COMPONENT_BUTTON) {
    push_event(impl, e.node, DG_EVENT_ACTIVATE, 0, 0);
    return false;
  }
  if (e.kind == DG_EVENT_DRAG && slot->ctl_owner != nullptr) {
    dg_node_t* owner = slot->ctl_owner;
    CS* c = cs_of(owner);
    if (c == nullptr || c->kind != DG_COMPONENT_SPLITTER || c->handle != e.node) return false;
    const int pos = c->row ? e.x : e.y;
    if (e.clicks == 0) {
      c->drag_from = pos;
      c->drag_size = c->size;
    } else if (e.clicks == 1) {
      set_size(impl, owner, *c, c->drag_size + (pos - c->drag_from), true);
    }
    return true;
  }
  return false;
}

}  // namespace dg::abi
