# Contracts

[中文](contracts.zh-CN.md)

Rules callers must follow that the code does not enforce (no runtime validation by design; breaking one gives
a visual symptom, not an error). Prefer copying the loop structure of `examples/`.

## Using `dg::App` / `dg::Window` or the C ABI

- **Escape hatches** (`Window::layout()`, render/layout tree accessors): use only between `pump()` calls;
  reads are always safe. Write only nodes the runtime does not compose, then call `window.invalidate(node)`.
  Writes to composed children or theme-bound props are silently overwritten on the next restyle/resize.
- **Removing / moving nodes**: only through `Window::remove()` / `move()` (never `remove_subtree()` /
  `move_child()` directly on `create()`d nodes).
- **Lifetimes**: after `App::destroy_window()` drop every reference obtained from that window. Handle
  `CloseRequestedEvent` or the window will not close. Stale C handles return `DG_ERR_INVALID_HANDLE`.
- **Fonts**: the `FontCatalog` must hold the font families before the first text node is built; otherwise text
  silently renders nothing.

## Using the low-level `WindowManager` / `LayoutTree` / `PopupHost` directly

1. After `needs_repaint`, rebuild the surface from `drawable_size()`, never from the original `WindowSpec`.
2. Handle `needs_repaint` before `pointer` events.
3. After `repaint_full()` always `present()` unconditionally (not behind a damage guard).
4. A wrapping text node's height is not derived by layout: measure with `Paragraph::build()` first and set
   the node bounds from the result.
5. Overlay content must attach to the host's own `WidgetSet`, or Tab/arrow focus traversal cannot reach it.
6. A popup's focus ring must be a child of the popup's `content_root`.
7. Removing nodes goes through `dg::remove_subtree()` (clears all side tables); moving keeps `NodeId`s and
   must not call it. Popups use `PopupHost::destroy()`.

## For library maintainers

`PopupHost::show()` attaches overlay containers via `RenderTree::add_child()`, so they are never in
`LayoutNode::children` and `layout()` does not overwrite their bounds. Attaching them through
`LayoutTree::add_child()` would break that; add a test (overlay bounds unchanged across `layout()`) if you
change it.
