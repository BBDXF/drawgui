#include "drawgui/window/popup_host.h"

#include "drawgui/render/node_lifecycle.h"

namespace dg {

// The whole of the placement decision: prefer `preferred` vertically and
// left-alignment horizontally, flip either axis to the other side when the
// preferred one would run past the parent's own drawable size, and clamp
// whatever is left over once both flips have been tried. This used to be
// vertical-only, with horizontal placement documented as a declined
// capability - overlay-only made that untenable: a native
// popup window could still be dragged/repositioned by the OS to stay
// on-screen, but an overlay node is confined to the parent window's own
// surface by construction (see popup_host.h's own top comment), so if this
// function does not keep the whole rectangle inside parent_size, nothing
// downstream of it ever will. Public (not file-local) so
// examples/14_popup's headless oracle and tests/unit/test_popup.cpp can pin
// it directly, independent of WindowManager/SDL.
PixelRect resolve_popup_placement(const PixelRect& anchor, PixelSize content,
                                  PopupPlacement preferred, PixelSize parent_size) {
  // --- Vertical: below/above flip, then clamp. ---
  const bool below_fits_content = anchor.bottom() + content.height <= parent_size.height;
  const bool above_fits_content = anchor.top() - content.height >= 0;

  bool use_below = preferred == PopupPlacement::kBelow;
  if (use_below && !below_fits_content && above_fits_content) {
    use_below = false;
  } else if (!use_below && !above_fits_content && below_fits_content) {
    use_below = true;
  }

  int top = use_below ? anchor.bottom() : anchor.top() - content.height;
  if (content.height >= parent_size.height) {
    // Neither edge of the parent leaves room for the whole content: the
    // clamp interval [0, parent_size.height - content.height] would be
    // empty or inverted. Top-align instead of producing a negative or
    // flipped rectangle - the content will overflow the parent's bottom
    // edge either way, and top-align keeps at least its own top in view.
    top = 0;
  } else if (top < 0) {
    top = 0;
  } else if (top + content.height > parent_size.height) {
    top = parent_size.height - content.height;
  }

  // --- Horizontal: left/right-aligned-to-anchor flip, then clamp. Mirrors
  // the vertical shape above on purpose (see this function's own top
  // comment). ---
  const bool left_fits_content = anchor.left() + content.width <= parent_size.width;
  const bool right_fits_content = anchor.right() - content.width >= 0;

  // Left-alignment (left = anchor.left()) is the only preference this type
  // is ever asked for horizontally - PopupPlacement has no left/right value
  // (declined by name) - so it is always the starting
  // preference here, unconditionally, unlike the vertical axis where
  // `preferred` picks the starting side.
  bool use_left = true;
  if (use_left && !left_fits_content && right_fits_content) {
    use_left = false;
  } else if (!use_left && !right_fits_content && left_fits_content) {
    use_left = true;
  }

  int left = use_left ? anchor.left() : anchor.right() - content.width;
  if (content.width >= parent_size.width) {
    // Same reasoning as the vertical case: the clamp interval is empty or
    // inverted, so left-align instead of producing a negative left edge.
    left = 0;
  } else if (left < 0) {
    left = 0;
  } else if (left + content.width > parent_size.width) {
    left = parent_size.width - content.width;
  }

  return PixelRect{left, top, content.width, content.height};
}

PopupHost::PopupHost(WindowManager& windows) : windows_(&windows) {}

Expected<PopupHandle, WindowError> PopupHost::show(WindowId parent_window,
                                                   RenderTree& parent_tree,
                                                   const PixelRect& anchor_rect,
                                                   PixelSize content_size,
                                                   PopupPlacement preferred, PopupFlags flags) {
  (void)parent_window;
  // The parent tree's viewport is LOGICAL pixels, like the anchor and the
  // popup geometry (drawable_size() would be device pixels).
  // A popup never exceeds its window.
  const PixelSize window_size = parent_tree.viewport();
  if (window_size.width > 0 && window_size.height > 0) {
    content_size.width = std::min(content_size.width, window_size.width);
    content_size.height = std::min(content_size.height, window_size.height);
  }
  const PixelRect resolved =
      resolve_popup_placement(anchor_rect, content_size, preferred, parent_tree.viewport());

  // One clipping container, appended directly to the parent's RenderTree
  // (never through its LayoutTree - see popup_host.h's own top comment on
  // why that is safe regardless of how many overlays are open). Confined to
  // the parent window's own surface by construction: it is a node of that
  // surface's tree, so it is clipped to the window the same way any other
  // node is.
  NodeStyle container_style;
  container_style.overflow = Overflow::kClip;
  const NodeId container = parent_tree.add_child(RenderTree::root(), resolved, container_style);

  PopupHandle handle;
  handle.open = true;
  handle.tree = &parent_tree;
  handle.window = parent_window;
  handle.content_root = container;
  handle.content_bounds = resolved;
  handle.flags = flags;
  return handle;
}

void PopupHost::close(PopupHandle& handle) {
  if (!handle.open || handle.tree == nullptr) {
    return;
  }
  // Clip the container to nothing rather than deleting it - the cheap hide;
  // destroy() is the freeing path. See close()'s own header comment.
  handle.tree->set_local_bounds(handle.content_root, PixelRect{});
  handle.open = false;
}

// A member (not static) for symmetry with close(), which has the same shape.
// NOLINTNEXTLINE(readability-convert-member-functions-to-static)
void PopupHost::destroy(PopupHandle& handle, const NodeSideTables& tables) {
  if (handle.tree == nullptr) {
    return;
  }
  // false only when content_root is already gone (nothing left to free) -
  // the handle is reset either way.
  (void)remove_subtree(*handle.tree, handle.content_root, tables);
  handle.open = false;
  handle.tree = nullptr;
  handle.content_root = NodeId{};
}

bool PopupHost::handle_pointer(PopupHandle& handle, WindowId event_window,
                               const PointerEvent& event) {
  if (!handle.open || !handle.flags.dismiss_on_click_outside ||
      event.action != PointerAction::kDown) {
    return false;
  }

  // Only the popup's own window's events can name a position inside or
  // outside content_bounds. A kDown on any OTHER window is outside by
  // definition, checked here for real (see this method's own header
  // comment on the previous `(void)event_window` bug).
  const PixelPoint at{event.x, event.y};
  const bool inside = event_window == handle.window && contains(handle.content_bounds, at);
  if (inside) {
    return false;
  }
  close(handle);
  return true;
}

bool PopupHost::handle_key(PopupHandle& handle, WindowId event_window, const KeyEvent& event) {
  if (event_window != handle.window) {
    return false;
  }
  if (!handle.open || !handle.flags.dismiss_on_escape || event.action != KeyAction::kDown) {
    return false;
  }
  if (event.key != Key::kEscape) {
    return false;
  }
  close(handle);
  return true;
}

}  // namespace dg
