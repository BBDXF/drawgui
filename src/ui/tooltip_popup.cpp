#include "drawgui/ui/tooltip_popup.h"

#include <algorithm>
#include <utility>

#include "ui/ui_visuals.h"

namespace dg {

void Tooltip::bind(NodeId target, std::string text) {
  for (Binding& binding : bindings_) {
    if (binding.target == target) {
      binding.text = std::move(text);
      return;
    }
  }
  bindings_.push_back(Binding{target, std::move(text)});
}

void Tooltip::unbind(NodeId target) {
  std::erase_if(bindings_, [&](const Binding& binding) { return binding.target == target; });
}

const std::string* Tooltip::text_for(NodeId id) const {
  for (const Binding& binding : bindings_) {
    if (binding.target == id) {
      return &binding.text;
    }
  }
  return nullptr;
}

namespace {

// The full text of an ellipsized label that is currently cut off, on `id` or just below it.
std::optional<std::string> truncated_text(UiContext& ctx, NodeId id, int depth = 2) {
  if (!ctx.tree.is_valid(id)) {
    return std::nullopt;
  }
  const TextStyle& text = ctx.tree.style(id).text;
  if (text.ellipsis && !text.text.empty() && !text.wrap) {
    const PixelRect box = ctx.tree.absolute_bounds(id);
    const int avail = box.width - text.pad_left - text.pad_right - (2 * text.inset);
    if (measure_text_width(ctx.fonts, text.font, text.size, text.text) > avail) {
      return text.text;
    }
  }
  if (depth > 0) {
    for (const NodeId child : ctx.tree.children(id)) {
      if (auto found = truncated_text(ctx, child, depth - 1)) {
        return found;
      }
    }
  }
  return std::nullopt;
}

}  // namespace

TooltipEvent Tooltip::tick(UiContext& ctx, std::optional<NodeId> hovered, AnimTime now) {
  update_hover_timer(timer_, hovered, now);
  if (hovered != auto_for_) {
    auto_for_ = hovered;
    auto_text_.clear();
    if (hovered.has_value() && text_for(*hovered) == nullptr) {
      if (auto found = truncated_text(ctx, *hovered)) {
        auto_text_ = std::move(*found);
      }
    }
  }
  if (suppressed_.has_value() && hovered != suppressed_) {
    suppressed_.reset();
  }
  if (is_open() && hovered != shown_for_) {
    hide(ctx);
    return TooltipEvent::kHidden;
  }
  if (is_open() || !hovered.has_value() || hovered == suppressed_) {
    return TooltipEvent::kNone;
  }
  const std::string* text = text_for(*hovered);
  if (text == nullptr && !auto_text_.empty()) {
    text = &auto_text_;
  }
  if (text == nullptr || !ctx.tree.is_valid(*hovered) || !hover_ready(timer_, now, delay_ms_)) {
    return TooltipEvent::kNone;
  }
  show(ctx, *hovered, *text);
  return is_open() ? TooltipEvent::kShown : TooltipEvent::kNone;
}

void Tooltip::show(UiContext& ctx, NodeId target, const std::string& text) {
  const PixelRect anchor = ctx.tree.absolute_bounds(target);
  const PixelSize size = ui_visuals::tooltip_size(ctx, text);
  // Neither dismissal flag: a tooltip never eats an event, tick() and
  // handle_pointer() decide when it goes.
  const Expected<PopupHandle, WindowError> shown = ctx.popups.show(
      ctx.window, ctx.tree, PixelRect{anchor.x, anchor.y, anchor.width, anchor.height + 4},
      size, PopupPlacement::kBelow, PopupFlags{false, false});
  if (!shown) {
    return;
  }
  handle_ = shown.value();
  shown_for_ = target;
  ui_visuals::build_tooltip(ctx, handle_->content_root, text, size);
}

TooltipEvent Tooltip::handle_pointer(UiContext& ctx, const PointerEvent& event) {
  if (event.action == PointerAction::kMove) {
    return TooltipEvent::kNone;
  }
  // A press/scroll/leave over a target cancels its pending or shown bubble
  // until the pointer moves off it.
  if (timer_.target.has_value()) {
    suppressed_ = timer_.target;
  }
  if (!is_open()) {
    return TooltipEvent::kNone;
  }
  hide(ctx);
  return TooltipEvent::kHidden;
}

void Tooltip::hide(UiContext& ctx) {
  if (handle_.has_value()) {
    ctx.popups.destroy(*handle_, ctx.tables);
  }
  handle_.reset();
  shown_for_.reset();
}

std::optional<AnimTime> Tooltip::next_deadline() const {
  if (is_open() || !timer_.target.has_value() || timer_.target == suppressed_ ||
      (text_for(*timer_.target) == nullptr && !(auto_for_ == timer_.target && !auto_text_.empty()))) {
    return std::nullopt;
  }
  return AnimTime{timer_.since.ms + delay_ms_};
}

}  // namespace dg
