// Window chrome for borderless windows (ABI 0.6): the OS hit test (drag regions
// and resize edges), the built-in title bar, and the window outline.
//
// The platform does the real work - SDL_SetWindowHitTest makes the OS move,
// resize and snap the window - so this file only answers "what is under this
// point" from the node tree, builds the bar out of ordinary nodes, and paints a
// 1px ring over the finished frame.

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <optional>
#include <string>
#include <vector>

#include "app/components/components.h"
#include "app/internal.h"
#include "drawgui/ui/ui_context.h"
#include "drawgui/app/window.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkPaint.h"
#include "include/core/SkRRect.h"
#include "include/core/SkRect.h"

namespace dg::app_detail {
namespace {

constexpr int kResizeEdge = 6;     // logical px of the resize zone along each edge
constexpr int kResizeCorner = 14;  // logical px of the corner zones
constexpr int kDoubleClickMs = 450;
constexpr float kRoundedRadius = 8.0F;  // Windows 11's own corner radius

constexpr int kMaximize = 1;
constexpr int kClose = 2;

std::int64_t now_ms() {
  return std::chrono::duration_cast<std::chrono::milliseconds>(
             std::chrono::steady_clock::now().time_since_epoch())
      .count();
}

bool interactive_kind(NodeKind kind) {
  return kind != NodeKind::kBox && kind != NodeKind::kLabel && kind != NodeKind::kImage;
}

// The caption glyphs: 16x16, a 10px mark drawn with 1px strokes so it stays
// crisp at 16px; tinted with the text colour like any icon.
constexpr const char* kCaptionSvg[4] = {
    "<svg xmlns='http://www.w3.org/2000/svg' width='16' height='16' viewBox='0 0 16 16'>"
    "<path d='M3 8.5H13' stroke='#000' stroke-width='1' fill='none'/></svg>",
    "<svg xmlns='http://www.w3.org/2000/svg' width='16' height='16' viewBox='0 0 16 16'>"
    "<rect x='3.5' y='3.5' width='9' height='9' stroke='#000' stroke-width='1' fill='none'/></svg>",
    "<svg xmlns='http://www.w3.org/2000/svg' width='16' height='16' viewBox='0 0 16 16'>"
    "<path d='M5.5 5.5V3.5H12.5V10.5H10.5' stroke='#000' stroke-width='1' fill='none'/>"
    "<rect x='3.5' y='5.5' width='7' height='7' stroke='#000' stroke-width='1' fill='none'/></svg>",
    "<svg xmlns='http://www.w3.org/2000/svg' width='16' height='16' viewBox='0 0 16 16'>"
    "<path d='M3.5 3.5L12.5 12.5M12.5 3.5L3.5 12.5' stroke='#000' stroke-width='1' "
    "fill='none'/></svg>"};

void ensure_caption_icons(AppState& app) {
  for (int i = 0; i < 4; ++i) {
    if (app.caption_icons[i].is_valid()) {
      continue;
    }
    const char* svg = kCaptionSvg[i];
    auto decoded = app.images.decode_any(reinterpret_cast<const std::uint8_t*>(svg),
                                         std::strlen(svg), dg::SvgOptions{});
    if (decoded) {
      app.caption_icons[i] = decoded.value();
    }
  }
}

dg::Color caption_pressed_close(const dg::ControlStyle& cs) {
  const dg::Color c = cs.caption_close_hover;
  return dg::Color::rgba(c.red(), c.green(), c.blue(), 0xCC);
}

void set_button_visuals(WinState& window, NodeRecord& record, const dg::ControlStyle& cs,
                        dg::ImageId icon) {
  dg::RenderTree& tree = window.tree.render();
  if (window.widgets.has(record.id)) {
    dg::Widget widget = window.widgets.at(record.id);
    const bool close = record.caption == 3;
    widget.fill_normal = dg::Color{};
    widget.fill_hover = close ? cs.caption_close_hover : cs.caption_hover;
    widget.fill_pressed = close ? caption_pressed_close(cs) : cs.caption_pressed;
    window.widgets.attach(record.id, widget);
  }
  dg::NodeStyle style = tree.style(record.id);
  style.radii = dg::Radii::all(0.0F);
  style.text.color = cs.on_surface;
  style.icon.source = icon;
  style.icon.size = 16;
  style.icon.gap = 0;
  tree.set_style(record.id, style);
  window.widgets.refresh(tree, record.id, window.interaction.state_of(record.id));
}

// A label has no intrinsic width, so the title is given its measured one.
void fit_title(WinState& window) {
  WinState::Titlebar& bar = window.titlebar;
  const dg::ControlStyle cs = components::control_style(window.app);
  const dg::NodeStyle style = window.tree.render().style(bar.title);
  const int width = dg::measure_text_width(components::fonts_of(window.app), window.app.default_font,
                                           cs.font_size, style.text.text) +
                    2;
  dg::BoxStyle box = window.tree.box(bar.title);
  if (box.width != width) {
    box.width = width;
    window.tree.set_box(bar.title, box);
  }
}

void style_titlebar(WinState& window) {
  WinState::Titlebar& bar = window.titlebar;
  if (!bar.present) {
    return;
  }
  const dg::ControlStyle cs = components::control_style(window.app);
  dg::RenderTree& tree = window.tree.render();
  dg::BoxStyle root_box = window.tree.box(bar.root);
  root_box.height = cs.titlebar_height;
  window.tree.set_box(bar.root, root_box);
  tree.set_fill(bar.root, cs.titlebar);
  dg::NodeStyle title = tree.style(bar.title);
  title.text.color = window.chrome_focused ? cs.on_surface : cs.muted;
  title.text.size = cs.font_size;
  tree.set_style(bar.title, title);
  fit_title(window);
  ensure_caption_icons(window.app);
  for (int i = 0; i < 3; ++i) {
    if (!bar.has_button[i]) {
      continue;
    }
    NodeRecord* record = record_of(window, bar.buttons[i]);
    if (record == nullptr) {
      continue;
    }
    dg::BoxStyle box = window.tree.box(record->id);
    box.width = cs.caption_width;
    window.tree.set_box(record->id, box);
    const int glyph = i == kMaximize ? (window.chrome_maximized ? 2 : 1) : (i == kClose ? 3 : 0);
    set_button_visuals(window, *record, cs, window.app.caption_icons[glyph]);
  }
}

// Where the OS should treat a point (device px): resize edge, drag region, or
// plain client area.
dg::WindowHit hit_at(WinState& window, int device_x, int device_y) {
  const float scale = window.tree.render().scale() > 0.0F ? window.tree.render().scale() : 1.0F;
  const dg::PixelPoint at{static_cast<int>(std::floor(static_cast<float>(device_x) / scale)),
                          static_cast<int>(std::floor(static_cast<float>(device_y) / scale))};
  const dg::PixelSize size = window.tree.viewport();
  if (window.resizable && !window.chrome_maximized) {
    const bool left = at.x < kResizeEdge;
    const bool right = at.x >= size.width - kResizeEdge;
    const bool top = at.y < kResizeEdge;
    const bool bottom = at.y >= size.height - kResizeEdge;
    const bool corner_x_left = at.x < kResizeCorner;
    const bool corner_x_right = at.x >= size.width - kResizeCorner;
    const bool corner_y_top = at.y < kResizeCorner;
    const bool corner_y_bottom = at.y >= size.height - kResizeCorner;
    if ((top && corner_x_left) || (left && corner_y_top)) {
      return dg::WindowHit::kResizeTopLeft;
    }
    if ((top && corner_x_right) || (right && corner_y_top)) {
      return dg::WindowHit::kResizeTopRight;
    }
    if ((bottom && corner_x_left) || (left && corner_y_bottom)) {
      return dg::WindowHit::kResizeBottomLeft;
    }
    if ((bottom && corner_x_right) || (right && corner_y_bottom)) {
      return dg::WindowHit::kResizeBottomRight;
    }
    if (top) {
      return dg::WindowHit::kResizeTop;
    }
    if (bottom) {
      return dg::WindowHit::kResizeBottom;
    }
    if (left) {
      return dg::WindowHit::kResizeLeft;
    }
    if (right) {
      return dg::WindowHit::kResizeRight;
    }
  }
  return chrome_is_drag_point(window, at) ? dg::WindowHit::kDraggable : dg::WindowHit::kNormal;
}

void toggle_maximize(WinState& window) {
  const auto state = window.app.wm.state(window.sdl_window);
  if (!state || !window.resizable) {
    return;
  }
  if (state.value().maximized) {
    (void)window.app.wm.restore(window.sdl_window);
  } else {
    (void)window.app.wm.maximize(window.sdl_window);
  }
}

dg::Color ring_color(const WinState& window) {
  const dg::ControlStyle cs = components::control_style(window.app);
  return window.chrome_focused ? cs.window_border : cs.window_border_inactive;
}

}  // namespace

bool chrome_is_drag_point(WinState& window, dg::PixelPoint logical) {
  const std::optional<dg::NodeId> hit = window.tree.render().hit_test(logical);
  if (!hit.has_value()) {
    return false;
  }
  dg::NodeId node = *hit;
  const dg::RenderTree& tree = window.tree.render();
  while (tree.is_valid(node)) {
    if (const NodeRecord* record = record_of(window, node)) {
      if (record->drag) {
        return true;
      }
      if (interactive_kind(record->kind)) {
        return false;
      }
    }
    if (node == tree.root()) {
      break;
    }
    node = tree.parent(node);
  }
  return false;
}

void chrome_install(WinState& window) {
  window.borderless = true;
  WinState* self = &window;
  (void)window.app.wm.set_hit_test(
      window.sdl_window, [self](int x, int y) { return hit_at(*self, x, y); });
  window.native_rounded = window.app.wm.apply_native_frame(window.sdl_window);
}

void chrome_before_remove(WinState& window, const std::vector<dg::NodeId>& subtree) {
  if (window.titlebar.present &&
      std::find(subtree.begin(), subtree.end(), window.titlebar.root) != subtree.end()) {
    window.titlebar = WinState::Titlebar{};
  }
}

void chrome_restyle(WinState& window) {
  style_titlebar(window);
}

void chrome_tick(WinState& window) {
  if (!window.borderless) {
    return;
  }
  const auto state = window.app.wm.state(window.sdl_window);
  if (!state) {
    return;
  }
  const bool maximized = state.value().maximized || state.value().fullscreen;
  const bool focused = state.value().focused;
  const bool changed = maximized != window.chrome_maximized || focused != window.chrome_focused;
  window.chrome_maximized = maximized;
  window.chrome_focused = focused;
  window.resizable = state.value().resizable;
  if (changed) {
    style_titlebar(window);
  }
  // The close glyph turns white on its red hover fill.
  WinState::Titlebar& bar = window.titlebar;
  if (bar.present && bar.has_button[kClose]) {
    dg::RenderTree& tree = window.tree.render();
    const dg::PointerState pointer = window.interaction.state_of(bar.buttons[kClose]);
    const dg::Color tint = (pointer.hovered || pointer.pressed) ? dg::Color::rgba(255, 255, 255)
                                                                 : dg::Color{};
    dg::NodeStyle style = tree.style(bar.buttons[kClose]);
    if (!(style.icon.tint == tint)) {
      style.icon.tint = tint;
      tree.set_style(bar.buttons[kClose], style);
    }
  }
}

bool chrome_ring_stale(const WinState& window) {
  if (!window.borderless || !window.surface.has_value() || window.chrome_maximized) {
    return false;
  }
  return !window.ring_shown || window.ring_argb != ring_color(window).argb() ||
         window.ring_width != window.surface->width() ||
         window.ring_height != window.surface->height();
}

void chrome_paint_ring(WinState& window, bool damaged, std::vector<dg::PixelRect>& device_rects) {
  if (!window.borderless || !window.surface.has_value()) {
    return;
  }
  if (window.chrome_maximized) {
    window.ring_shown = false;
    return;
  }
  const int w = window.surface->width();
  const int h = window.surface->height();
  const float scale = std::max(1.0F, window.tree.render().scale());
  const int stroke = std::max(1, static_cast<int>(std::lround(scale)));
  const dg::Color color = ring_color(window);
  const bool stale = chrome_ring_stale(window);
  bool touches = false;
  if (damaged && !stale) {
    for (const dg::PixelRect& rect : window.tree.render().painted().rects()) {
      const dg::PixelRect d = dg::to_device_rect(rect, window.tree.render().scale());
      if (d.x <= stroke || d.y <= stroke || d.x + d.width >= w - stroke ||
          d.y + d.height >= h - stroke) {
        touches = true;
        break;
      }
    }
  }
  if (!stale && !touches) {
    return;
  }
  SkCanvas* canvas = window.surface->sk_canvas();
  if (canvas == nullptr) {
    return;
  }
  SkPaint paint;
  paint.setStyle(SkPaint::kStroke_Style);
  paint.setStrokeWidth(static_cast<float>(stroke));
  paint.setColor(static_cast<SkColor>(color.argb()));
  const float half = static_cast<float>(stroke) * 0.5F;
  const SkRect rect =
      SkRect::MakeWH(static_cast<float>(w), static_cast<float>(h)).makeInset(half, half);
  if (window.native_rounded) {
    paint.setAntiAlias(true);
    const float radius = kRoundedRadius * scale - half;
    canvas->drawRRect(SkRRect::MakeRectXY(rect, radius, radius), paint);
  } else {
    paint.setAntiAlias(false);
    canvas->drawRect(rect, paint);
  }
  window.ring_shown = true;
  window.ring_argb = color.argb();
  window.ring_width = w;
  window.ring_height = h;
  if (stale) {
    const int band =
        stroke + (window.native_rounded ? static_cast<int>(kRoundedRadius * scale) : 0);
    device_rects.push_back(dg::PixelRect{0, 0, w, band});
    device_rects.push_back(dg::PixelRect{0, h - band, w, band});
    device_rects.push_back(dg::PixelRect{0, 0, band, h});
    device_rects.push_back(dg::PixelRect{w - band, 0, band, h});
  }
}

bool chrome_caption_click(WinState& window, dg::NodeId node) {
  const NodeRecord* record = record_of(window, node);
  if (record == nullptr || record->caption == 0) {
    return false;
  }
  switch (record->caption) {
    case 1:
      (void)window.app.wm.minimize(window.sdl_window);
      break;
    case 2:
      toggle_maximize(window);
      break;
    default:
      // The same road as the system close button: honours set_close_confirmation().
      window.app.wm.request_close(window.sdl_window);
      break;
  }
  return true;
}

void chrome_title_press(WinState& window) {
  const std::int64_t now = now_ms();
  if (window.drag_press_ms != 0 && now - window.drag_press_ms <= kDoubleClickMs) {
    window.drag_press_ms = 0;
    toggle_maximize(window);
    return;
  }
  window.drag_press_ms = now;
}

}  // namespace dg::app_detail

namespace dg {

Expected<Window::TitlebarNodes, Status> Window::titlebar_create(NodeId parent,
                                                                 const TitlebarSpec& spec,
                                                                 std::optional<NodeId> before) {
  app_detail::WinState& win = *state_;
  if (win.titlebar.present) {
    return Unexpected(Status::kAlreadyAttached);
  }
  const auto make = [&](NodeKind kind, NodeId under) -> Expected<NodeId, Status> {
    return create(kind, under, std::nullopt);
  };
  if (!before.has_value()) {
    const std::vector<NodeId> kids = win.tree.render().children(parent);
    if (!kids.empty()) {
      before = kids.front();
    }
  }
  Expected<NodeId, Status> root = create(NodeKind::kBox, parent, before);
  if (!root) {
    return Unexpected(root.error());
  }
  app_detail::NodeRecord* root_record = app_detail::record_of(win, root.value());
  root_record->drag = true;
  const dg::ControlStyle cs = app_detail::components::control_style(win.app);
  dg::BoxStyle box = win.tree.box(root.value());
  box.kind = dg::LayoutKind::kRow;
  box.cross_align = dg::CrossAlign::kCenter;
  box.main_align = dg::MainAlign::kStart;
  box.width.reset();
  box.percent.width = 100.0F;
  box.height = cs.titlebar_height;
  win.tree.set_box(root.value(), box);

  app_detail::WinState::Titlebar bar;
  bar.root = root.value();

  // App icon (hidden until given one).
  {
    Expected<NodeId, Status> icon = make(NodeKind::kImage, root.value());
    if (!icon) {
      return Unexpected(icon.error());
    }
    dg::BoxStyle b = win.tree.box(icon.value());
    b.width = 16;
    b.height = 16;
    b.margin.left = 12;
    b.visible = spec.icon.is_valid();
    win.tree.set_box(icon.value(), b);
    dg::NodeStyle s = win.tree.render().style(icon.value());
    s.visible = b.visible;
    s.image.source = spec.icon;
    s.image.fit = dg::ImageFit::kContain;
    win.tree.render().set_style(icon.value(), s);
    bar.icon = icon.value();
  }
  // Title.
  {
    Expected<NodeId, Status> title = make(NodeKind::kLabel, root.value());
    if (!title) {
      return Unexpected(title.error());
    }
    dg::BoxStyle b = win.tree.box(title.value());
    b.width.reset();
    b.margin.left = 12;
    win.tree.set_box(title.value(), b);
    (void)dg::set_text(win.tree, title.value(), DG_PROP_TEXT, spec.title);
    bar.title = title.value();
  }
  // Slot for the app's own buttons: takes the free width, packs to the right.
  {
    Expected<NodeId, Status> slot = make(NodeKind::kBox, root.value());
    if (!slot) {
      return Unexpected(slot.error());
    }
    dg::BoxStyle b = win.tree.box(slot.value());
    b.kind = dg::LayoutKind::kRow;
    b.width.reset();
    b.height.reset();
    b.percent.height = 100.0F;
    b.grow = 1;
    b.gap = 4;
    b.padding.right = 6;
    b.main_align = dg::MainAlign::kEnd;
    b.cross_align = dg::CrossAlign::kCenter;
    win.tree.set_box(slot.value(), b);
    dg::NodeStyle s = win.tree.render().style(slot.value());
    s.fill = dg::Color{};
    win.tree.render().set_style(slot.value(), s);
    if (app_detail::NodeRecord* r = app_detail::record_of(win, slot.value())) {
      r->user_props.push_back(DG_PROP_BACKGROUND_COLOR);  // stays transparent on re-theme
    }
    bar.slot = slot.value();
  }
  // Minimize / maximize / close.
  const bool want[3] = {spec.minimize, spec.maximize, true};
  for (int i = 0; i < 3; ++i) {
    if (!want[i]) {
      continue;
    }
    Expected<NodeId, Status> button = make(NodeKind::kButton, root.value());
    if (!button) {
      return Unexpected(button.error());
    }
    dg::BoxStyle b = win.tree.box(button.value());
    b.width = cs.caption_width;
    b.height.reset();
    b.percent.height = 100.0F;
    win.tree.set_box(button.value(), b);
    app_detail::NodeRecord* record = app_detail::record_of(win, button.value());
    record->caption = static_cast<std::uint8_t>(i + 1);
    bar.buttons[i] = button.value();
    bar.has_button[i] = true;
  }
  bar.present = true;
  win.titlebar = bar;
  app_detail::style_titlebar(win);
  win.relaid = true;
  return TitlebarNodes{root.value(), bar.slot};
}

std::optional<NodeId> Window::titlebar_slot(NodeId root) const {
  const app_detail::WinState& win = *state_;
  if (win.titlebar.present && win.titlebar.root == root) {
    return win.titlebar.slot;
  }
  return std::nullopt;
}

Status Window::titlebar_set_title(const std::string& title) {
  app_detail::WinState& win = *state_;
  if (!win.titlebar.present) {
    return Status::kInvalidNode;
  }
  const PropWrite written = dg::set_text(win.tree, win.titlebar.title, DG_PROP_TEXT, title);
  app_detail::fit_title(win);
  win.relaid = true;
  return app_detail::to_status(written.status);
}

Status Window::titlebar_set_icon(ImageId icon) {
  app_detail::WinState& win = *state_;
  if (!win.titlebar.present) {
    return Status::kInvalidNode;
  }
  dg::BoxStyle b = win.tree.box(win.titlebar.icon);
  b.visible = icon.is_valid();
  win.tree.set_box(win.titlebar.icon, b);
  dg::NodeStyle s = win.tree.render().style(win.titlebar.icon);
  s.visible = b.visible;
  s.image.source = icon;
  win.tree.render().set_style(win.titlebar.icon, s);
  return Status::kOk;
}

}  // namespace dg
