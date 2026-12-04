// ABI 0.27: the POPUP component and the per-window popup layer (doc/design/components.md 6, 20).
//
// A POPUP node is a plain column BOX that the runtime hangs on the layout root (above the window content) as an out-of-flow
// child (BoxStyle::out_of_flow: no space in the root's flow, placed with left/top like an absolute
// child, drawn after - above - everything in flow). Its children are the popup's content. Open
// popups form a z-ordered stack: opening moves the node (and its optional modal backdrop) to the
// end of the layout root's children. Placement (bottom-start/.../left/right/auto + flip + shift + offset)
// is recomputed every time the host waits for events (popup_tick), so a moved anchor or a resized
// window repositions the popup. Outside presses, Escape and the focus trap are handled through
// Window::set_pointer_tap / set_key_tap / enter_focus_scope; the work is deferred to popup_tick so
// the tree is never edited in the middle of an input dispatch.

#include <algorithm>
#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "drawgui/layout/layout_tree.h"
#include "drawgui/widget/focus.h"
#include "abi_impl.h"
#include "abi_internal.h"

namespace dg::abi {
namespace {

struct Pop {
  dg_node_t* node = nullptr;
  dg_node_t* backdrop = nullptr;
  dg_node_t* anchor = nullptr;
  dg_node_t* parent = nullptr;   // the open popup whose content holds the anchor
  dg_node_t* restore = nullptr;  // the node focused when it opened
  std::size_t window = 0;
  float px = 0, py = 0;
  bool has_point = false;
  std::int32_t placement = DG_PLACEMENT_BOTTOM_START;
  float offset = 4;
  bool modal = false, dismiss = true, open = false, placed = false, focus_pending = false;
  std::int32_t reason = 0;
  int left = 0, top = 0;
};

struct Ctx;
struct WinCtx {
  AppImpl* impl = nullptr;
  std::size_t window = 0;
  bool tapped = false;
  std::vector<Pop*> stack;                               // open popups, bottom first
  std::vector<std::pair<dg_node_t*, std::int32_t>> due;  // closes requested by input
};

struct Ctx {
  std::map<std::size_t, WinCtx> windows;
};

Ctx& ctx_of(AppImpl& impl) {
  if (!impl.popup) impl.popup = std::make_shared<Ctx>();
  return *static_cast<Ctx*>(impl.popup.get());
}

Pop* pop_of(dg_node_t* n) {
  NodeSlot* s = n != nullptr ? slot_of_unrestricted(n) : nullptr;
  return s != nullptr ? static_cast<Pop*>(s->popup.get()) : nullptr;
}

void put(dg_node_t* n, int prop, std::uint32_t type, double number, std::uint32_t bits = 0) {
  dg_value v{};
  v.size = sizeof(dg_value);
  v.type = type;
  v.number = static_cast<float>(number);
  v.bits = bits;
  node_set_prop(n, static_cast<std::uint16_t>(prop), &v);
}
void show(dg_node_t* n, bool on) { put(n, DG_PROP_VISIBLE, DG_VALUE_BOOL, 0, on ? 1 : 0); }

void push_event(AppImpl& impl, dg_node_t* node, std::uint32_t kind, int index, double value) {
  bool drop = false;
  dg_node_t* target = ovl_popup_event_target(node, &drop);  // popups owned by a dropdown/menu/dialog/tooltip
  if (drop) return;
  if (target != nullptr) node = target;
  dg_event e{};
  e.size = sizeof(dg_event);
  e.kind = kind;
  e.node = node;
  e.index = index;
  e.value = value;
  const NodeSlot* slot = slot_of_unrestricted(node);
  if (slot != nullptr) e.window = impl.windows[slot->window_index]->self_handle;
  impl.pending_events.push_back(e);
}

struct Rect {
  int x = 0, y = 0, w = 0, h = 0;
};
bool rect_of(dg_node_t* n, Rect* r) {
  return n != nullptr && node_get_rect(n, &r->x, &r->y, &r->w, &r->h) == DG_ERR_OK;
}

dg::Window& window_of_slot(AppImpl& impl, const NodeSlot& s) { return *impl.windows[s.window_index]->window; }

// Moves `n` to the end of the window root's children (on top of everything).
void raise(AppImpl& impl, dg_node_t* n) {
  NodeSlot* s = slot_of_unrestricted(n);
  if (s == nullptr || s->state != NodeSlot::State::kLive) return;
  dg::Window& w = window_of_slot(impl, *s);
  (void)w.raise_overlay(s->node_id);
}

void float_box(AppImpl& impl, dg_node_t* n, bool stretch) {
  NodeSlot* s = slot_of_unrestricted(n);
  if (s == nullptr) return;
  dg::Window& w = window_of_slot(impl, *s);
  dg::BoxStyle b = w.layout().box(s->node_id);
  b.out_of_flow = true;
  b.left = 0;
  b.top = 0;
  if (stretch) {
    b.right = 0;
    b.bottom = 0;
  }
  w.layout().set_box(s->node_id, b);
  (void)w.invalidate(s->node_id);
}

// -- placement ----------------------------------------------------------------------------------

enum Side { kBottom, kTop, kLeft, kRight };

bool fits(Side s, const Rect& a, int cw, int ch, int W, int H, int off) {
  switch (s) {
    case kBottom: return a.y + a.h + off + ch <= H;
    case kTop: return a.y - off - ch >= 0;
    case kRight: return a.x + a.w + off + cw <= W;
    case kLeft: return a.x - off - cw >= 0;
  }
  return false;
}
int room(Side s, const Rect& a, int W, int H, int off) {
  switch (s) {
    case kBottom: return H - (a.y + a.h + off);
    case kTop: return a.y - off;
    case kRight: return W - (a.x + a.w + off);
    case kLeft: return a.x - off;
  }
  return 0;
}
Side opposite(Side s) {
  return s == kBottom ? kTop : s == kTop ? kBottom : s == kLeft ? kRight : kLeft;
}

Rect place(std::int32_t placement, const Rect& a, int cw, int ch, int W, int H, int off) {
  Side side = kBottom;
  int align = 0;  // 0 start, 1 centre, 2 end (cross axis of top/bottom)
  switch (placement) {
    case DG_PLACEMENT_BOTTOM_START: side = kBottom; align = 0; break;
    case DG_PLACEMENT_BOTTOM: side = kBottom; align = 1; break;
    case DG_PLACEMENT_BOTTOM_END: side = kBottom; align = 2; break;
    case DG_PLACEMENT_TOP_START: side = kTop; align = 0; break;
    case DG_PLACEMENT_TOP: side = kTop; align = 1; break;
    case DG_PLACEMENT_TOP_END: side = kTop; align = 2; break;
    case DG_PLACEMENT_LEFT: side = kLeft; break;
    case DG_PLACEMENT_RIGHT: side = kRight; break;
    default: break;
  }
  if (placement == DG_PLACEMENT_AUTO) {
    const Side order[4] = {kBottom, kTop, kRight, kLeft};
    Side best = kBottom;
    int best_room = -1000000;
    bool found = false;
    for (Side s : order) {
      if (fits(s, a, cw, ch, W, H, off)) {
        side = s;
        found = true;
        break;
      }
      if (room(s, a, W, H, off) > best_room) {
        best_room = room(s, a, W, H, off);
        best = s;
      }
    }
    if (!found) side = best;
  } else if (!fits(side, a, cw, ch, W, H, off)) {
    const Side o = opposite(side);
    if (fits(o, a, cw, ch, W, H, off) || room(o, a, W, H, off) > room(side, a, W, H, off)) side = o;
  }
  int x = 0, y = 0;
  if (side == kBottom || side == kTop) {
    y = side == kBottom ? a.y + a.h + off : a.y - off - ch;
    x = align == 0 ? a.x : align == 1 ? a.x + (a.w - cw) / 2 : a.x + a.w - cw;
  } else {
    x = side == kRight ? a.x + a.w + off : a.x - off - cw;
    y = a.y;
  }
  x = std::max(0, std::min(x, W - cw));  // shift back into the window
  y = std::max(0, std::min(y, H - ch));
  return Rect{x, y, cw, ch};
}

// -- the stack ----------------------------------------------------------------------------------

WinCtx* win_of(AppImpl& impl, const Pop& p) {
  Ctx& c = ctx_of(impl);
  const auto it = c.windows.find(p.window);
  return it != c.windows.end() ? &it->second : nullptr;
}

bool inside(const Rect& r, int x, int y) { return x >= r.x && y >= r.y && x < r.x + r.w && y < r.y + r.h; }

bool pointer_tap(void* user, const dg::PointerEvent& e) {
  if (e.action != dg::PointerAction::kDown) return false;
  WinCtx& w = *static_cast<WinCtx*>(user);
  bool consumed = false;
  for (std::size_t i = w.stack.size(); i-- > 0;) {
    Pop& p = *w.stack[i];
    Rect r;
    if (rect_of(p.node, &r) && inside(r, e.x, e.y)) break;
    if (p.dismiss) {
      w.due.emplace_back(p.node, DG_CLOSE_OUTSIDE);
      consumed = true;
    }
    if (p.modal) {
      consumed = true;
      break;
    }
  }
  return consumed;
}

bool key_tap(void* user, const dg::KeyEvent& e) {
  if (e.key != dg::Key::kEscape || e.action != dg::KeyAction::kDown) return false;
  WinCtx& w = *static_cast<WinCtx*>(user);
  for (std::size_t i = w.stack.size(); i-- > 0;) {
    Pop& p = *w.stack[i];
    if (p.dismiss) {
      w.due.emplace_back(p.node, DG_CLOSE_ESCAPE);
      return true;
    }
    if (p.modal) return false;
  }
  return false;
}

WinCtx& win_ctx(AppImpl& impl, std::size_t window) {
  WinCtx& w = ctx_of(impl).windows[window];
  w.impl = &impl;
  w.window = window;
  if (!w.tapped) {
    w.tapped = true;
    dg::Window& win = *impl.windows[window]->window;
    win.set_key_tap(&key_tap, &w);
    win.set_pointer_tap(&pointer_tap, &w);
  }
  return w;
}

void retrap(AppImpl& impl, WinCtx& w) {
  dg::Window& win = *impl.windows[w.window]->window;
  win.exit_focus_scope();
  for (std::size_t i = w.stack.size(); i-- > 0;) {
    if (w.stack[i]->modal) {
      const NodeSlot* s = slot_of_unrestricted(w.stack[i]->node);
      if (s != nullptr) (void)win.enter_focus_scope(s->node_id, true);
      break;
    }
  }
}

void close_popup(AppImpl& impl, Pop& p, std::int32_t reason) {
  if (!p.open) return;
  WinCtx* w = win_of(impl, p);
  if (w == nullptr) return;
  std::vector<Pop*> kids;
  for (Pop* q : w->stack) {
    if (q != &p && q->parent == p.node) kids.push_back(q);
  }
  for (Pop* q : kids) close_popup(impl, *q, DG_CLOSE_PARENT);
  p.open = false;
  p.focus_pending = false;
  w->stack.erase(std::remove(w->stack.begin(), w->stack.end(), &p), w->stack.end());
  show(p.node, false);
  if (p.backdrop != nullptr) show(p.backdrop, false);
  p.reason = reason;
  if (p.modal) retrap(impl, *w);
  if (p.restore != nullptr) (void)node_focus(p.restore);
  p.restore = nullptr;
  p.parent = nullptr;
  push_event(impl, p.node, DG_EVENT_CLOSE, reason, reason);
}

void open_popup(AppImpl& impl, dg_node_t* node, Pop& p) {
  if (p.open) return;
  NodeSlot* s = slot_of_unrestricted(node);
  if (s == nullptr || s->state != NodeSlot::State::kLive) return;
  WinCtx& w = win_ctx(impl, s->window_index);
  dg::Window& win = *impl.windows[s->window_index]->window;
  p.window = s->window_index;
  p.parent = nullptr;
  if (p.anchor != nullptr) {  // a popup opened from inside another one is its child
    const NodeSlot* as = slot_of_unrestricted(p.anchor);
    if (as != nullptr && as->state == NodeSlot::State::kLive) {
      for (std::size_t i = w.stack.size(); i-- > 0;) {
        const NodeSlot* ps = slot_of_unrestricted(w.stack[i]->node);
        if (ps != nullptr && dg::is_within(win.layout().render(), ps->node_id, as->node_id)) {
          p.parent = w.stack[i]->node;
          break;
        }
      }
    }
  }
  if (p.backdrop != nullptr) {
    raise(impl, p.backdrop);
    show(p.backdrop, p.modal);
  }
  raise(impl, node);
  put(node, DG_PROP_OPACITY, DG_VALUE_FLOAT, 0);
  show(node, true);
  p.restore = window_get_focus(impl.windows[s->window_index]->self_handle);
  p.open = true;
  p.placed = false;
  p.focus_pending = true;
  w.stack.push_back(&p);
  if (p.modal) (void)win.enter_focus_scope(s->node_id, true);
  push_event(impl, node, DG_EVENT_OPEN, 0, 0);
}

bool tick_popup(AppImpl& impl, WinCtx& w, Pop& p) {
  NodeSlot* s = slot_of_unrestricted(p.node);
  if (s == nullptr || s->state != NodeSlot::State::kLive) return false;
  dg::Window& win = *impl.windows[w.window]->window;
  Rect r;
  if (!rect_of(p.node, &r) || (r.w == 0 && r.h == 0)) return false;  // not laid out yet
  bool changed = false;
  const dg::PixelSize vp = win.layout().render().viewport();
  const int W = vp.width, H = vp.height;
  Rect a;
  if (p.anchor != nullptr && rect_of(p.anchor, &a)) {
    // anchor rect as is
  } else if (p.has_point) {
    a = Rect{static_cast<int>(p.px), static_cast<int>(p.py), 0, 0};
  } else {
    a = Rect{(W - r.w) / 2, (H - r.h) / 2, r.w, r.h};  // no anchor: centred
  }
  Rect at = (p.anchor == nullptr && !p.has_point)
                ? a
                : place(p.placement, a, r.w, r.h, W, H, static_cast<int>(p.offset));
  const int left = at.x, top = at.y;  // the layout root has no insets
  if (left != p.left || top != p.top || !p.placed) {
    p.left = left;
    p.top = top;
    dg::BoxStyle b = win.layout().box(s->node_id);
    b.left = left;
    b.top = top;
    win.layout().set_box(s->node_id, b);
    (void)win.invalidate(s->node_id);
    changed = true;
  }
  if (!p.placed) {
    changed = true;
    p.placed = true;
    put(p.node, DG_PROP_OPACITY, DG_VALUE_FLOAT, 1);
  }
  if (p.focus_pending) {
    p.focus_pending = false;
    (void)win.focus_first_in(s->node_id);
    changed = true;
  }
  return changed;
}

}  // namespace

void popup_build(dg_node_t* node) {
  NodeSlot* slot = slot_of_unrestricted(node);
  if (slot == nullptr || slot->state != NodeSlot::State::kLive) return;
  AppImpl& impl = *app_of(node->app);
  auto p = std::make_shared<Pop>();
  p->node = node;
  p->window = slot->window_index;
  slot->popup = p;
  node_set_class(node, "dg-popup");
  put(node, DG_PROP_DIRECTION, DG_VALUE_ENUM, 0, DG_DIRECTION_COLUMN);
  put(node, DG_PROP_WIDTH, DG_VALUE_LENGTH, 0, DG_LENGTH_UNIT_AUTO);
  put(node, DG_PROP_HEIGHT, DG_VALUE_LENGTH, 0, DG_LENGTH_UNIT_AUTO);
  for (int pad : {DG_PROP_PADDING_L, DG_PROP_PADDING_R, DG_PROP_PADDING_T, DG_PROP_PADDING_B}) {
    put(node, pad, DG_VALUE_FLOAT, 4);
  }
  // The modal backdrop: a full-window box behind the popup, visible only while a modal one is open.
  dg::Window& win = *impl.windows[slot->window_index]->window;
  if (const auto root = win.root()) {
    const auto id = win.create(dg::NodeKind::kBox, *root, std::nullopt);
    if (id) {
      (void)win.raise_overlay(id.value());
      p->backdrop = adopt_node(node->app, slot->window_index, id.value(), DG_NODE_TYPE_BOX);
      if (p->backdrop != nullptr) {
        node_set_class(p->backdrop, "dg-popup-backdrop");
        float_box(impl, p->backdrop, true);
        show(p->backdrop, false);
        if (NodeSlot* bs = slot_of_unrestricted(p->backdrop)) bs->ctl_owner = node;
      }
    }
  }
  float_box(impl, node, false);
  show(node, false);
  raise(impl, node);
}

void popup_before_remove(dg_node_t* node) {
  Pop* p = pop_of(node);
  AppImpl* impl = app_of(node->app);
  if (p == nullptr || impl == nullptr) return;
  close_popup(*impl, *p, DG_CLOSE_API);
  if (p->backdrop != nullptr) {
    node_remove(p->backdrop);
    p->backdrop = nullptr;
  }
  if (WinCtx* w = win_of(*impl, *p)) {
    w->due.erase(std::remove_if(w->due.begin(), w->due.end(),
                                [node](const auto& d) { return d.first == node; }),
                 w->due.end());
  }
}

bool popup_prop_set(dg_node_t* node, std::int32_t id, double num) {
  Pop* p = pop_of(node);
  AppImpl* impl = app_of(node->app);
  if (p == nullptr || impl == nullptr) return false;
  switch (id) {
    case DG_PROP_PLACEMENT:
      if (num < 0 || num > DG_PLACEMENT_AUTO) return false;
      p->placement = static_cast<std::int32_t>(num);
      return true;
    case DG_PROP_MODAL: {
      const bool m = num != 0;
      if (m != p->modal) {
        p->modal = m;
        if (p->open) {  // re-apply the trap and the backdrop to the open popup
          if (p->backdrop != nullptr) show(p->backdrop, m);
          if (WinCtx* w = win_of(*impl, *p)) retrap(*impl, *w);
        }
      }
      return true;
    }
    case DG_PROP_OFFSET: p->offset = static_cast<float>(num); return true;
    case DG_PROP_DISMISS: p->dismiss = num != 0; return true;
    case DG_PROP_OPEN:
      if (num != 0) open_popup(*impl, node, *p);
      else close_popup(*impl, *p, DG_CLOSE_API);
      return true;
    default: return false;
  }
}

bool popup_prop_get(dg_node_t* node, std::int32_t id, double* num) {
  const Pop* p = pop_of(node);
  if (p == nullptr) return false;
  switch (id) {
    case DG_PROP_PLACEMENT: *num = p->placement; return true;
    case DG_PROP_MODAL: *num = p->modal ? 1 : 0; return true;
    case DG_PROP_OFFSET: *num = p->offset; return true;
    case DG_PROP_DISMISS: *num = p->dismiss ? 1 : 0; return true;
    case DG_PROP_OPEN: *num = p->open ? 1 : 0; return true;
    case DG_PROP_CLOSE_REASON: *num = p->reason; return true;
    default: return false;
  }
}

std::int32_t popup_call(dg_node_t* node, std::int32_t method, const dg_value* args, std::int32_t n) {
  Pop* p = pop_of(node);
  AppImpl* impl = app_of(node->app);
  if (p == nullptr || impl == nullptr) return DG_ERR_UNSUPPORTED;
  if (method == DG_METHOD_CLOSE) {
    close_popup(*impl, *p, DG_CLOSE_API);
    return DG_ERR_OK;
  }
  if (n == 1) return DG_ERR_INVALID_ARGUMENT;
  if (n == 2) {
    p->px = args[0].number;
    p->py = args[1].number;
    p->has_point = true;
    p->anchor = nullptr;
  }
  open_popup(*impl, node, *p);
  return DG_ERR_OK;
}

std::int32_t popup_set_anchor(dg_node_t* popup, dg_node_t* anchor) {
  Pop* p = pop_of(popup);
  if (p == nullptr) return ovl_set_anchor(popup, anchor);  // menu / dialog / tooltip components
  if (anchor != nullptr && slot_of_unrestricted(anchor) == nullptr) return DG_ERR_INVALID_HANDLE;
  p->anchor = anchor;
  if (anchor != nullptr) p->has_point = false;
  return DG_ERR_OK;
}

bool popup_is_open(dg_node_t* node) {
  const Pop* p = pop_of(node);
  return p != nullptr && p->open;
}
bool popup_ready(dg_node_t* node) {
  const Pop* p = pop_of(node);
  return p != nullptr && p->open && p->placed && !p->focus_pending;
}

dg_node_t* popup_part(dg_node_t* node, const char* name) {
  const Pop* p = pop_of(node);
  return p != nullptr && name != nullptr && std::string(name) == "backdrop" ? p->backdrop : nullptr;
}

bool popup_tick(AppImpl& impl) {
  if (!impl.popup) return false;
  bool changed = false;
  Ctx& c = ctx_of(impl);
  for (auto& entry : c.windows) {
    WinCtx& w = entry.second;
    for (auto due = std::move(w.due); const auto& d : due) {
      if (Pop* p = pop_of(d.first)) {
        close_popup(impl, *p, d.second);
        changed = true;
      }
    }
    w.due.clear();
    const std::vector<Pop*> stack = w.stack;
    for (Pop* p : stack) {
      if (p->open) changed = tick_popup(impl, w, *p) || changed;
    }
  }
  return changed;
}

}  // namespace dg::abi
