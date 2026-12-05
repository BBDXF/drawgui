# Input: pointer, keyboard, focus, shortcuts

[中文](input.zh-CN.md)

The runtime does the dispatching and the app only reads events: `dg_wait_events` → `dg_poll_events` (JS: `ui.on(target, "click", fn)` or `node.on(…)`, with `ui.run(app)` driving the loop).

## Pointer

- Only the primary button presses/clicks/focuses widgets. `clicks` of `DG_EVENT_CLICK` is the click count (given by the platform, otherwise drawgui counts with a 500 ms / 4 px threshold); to detect a double-click write `clicks == 2`.
- The right button produces `DG_EVENT_CONTEXT_CLICK` (`node` = the nearest handle-bearing node under the pointer, `x`/`y` the position). The Menu key or Shift+F10 produces the same event for the focused node (`clicks == 0`; list/tree/table carry the selected row, and `x`/`y` is the node's bottom-left corner).
- Dragging: after `dg_node_set_drag_events(node, 1)` it produces `DG_EVENT_DRAG` (`clicks` = phase: 0 down, 1 move, 2 up; the pointer is captured by that node while held). `dg_node_set_resize_events` and `dg_node_set_key_events` likewise produce `RESIZED` and `KEY`.
- Cursor shape: write `cursor` (`auto` inherits; edit fields default to `text`, everything else to the arrow). It switches automatically as the pointer moves; if the property changes without pointer movement, it takes effect on the next pointer event.
- File drag and drop: `DROP_BEGIN/POSITION/FILE/TEXT/COMPLETE`; read paths with `dg_event_get_text(app, item_key, i, …)`, valid until the next poll.

## Focus

- Tab / Shift+Tab follow tree order (`tab_index`: positive goes first, 0 follows tree order, negative leaves the Tab order but stays clickable). Clicking a focusable widget also focuses it.
- `dg_node_focus`, `dg_window_get_focus`, `dg_window_clear_focus`; every change produces one `DG_EVENT_FOCUS_CHANGED` (`node` = new focus, NULL = none).
- A disabled node and its subtree cannot be focused; when the focused node is disabled/removed, focus is cleared.
- When switching between edit fields, the old field's caret and selection are withdrawn, so there is only one caret at a time.
- While a modal popup (dialog, `modal` popup) is open, focus is confined to it, and restored when it closes.

## Shortcuts

Four routing levels, from highest to lowest:

1. The input method is composing: all keys belong to the IME.
2. The focused edit field's own editing keys (arrows, Home/End, Backspace/Delete, undo/redo, clipboard keys, word movement/deletion).
3. Scope level: fires when focus is inside a `scope` subtree, the nearest scope wins; `DG_EVENT_ACTION.node` = scope.
4. App level: all windows, `node` is NULL.

Each level checks the app's bindings first, then the built-in table (`input/shortcuts.toml`, list in [shortcuts.generated.md](../reference/shortcuts.generated.md)). Shortcuts are not routed while a modal dialog is open.

```c
#define CMD_SAVE (DG_USER_ACTION_BASE + 1)
dg_app_add_shortcut(app, "Ctrl+S", CMD_SAVE);          // binding the same chord again replaces it
dg_window_add_shortcut(table, "F2", CMD_RENAME);       // scope level; binding twice on the same scope returns DG_ERR_ALREADY_ATTACHED
dg_app_remove_shortcut(app, "Ctrl+S");
const char* label = dg_chord_label(app, "ctrl+s");     // "Ctrl+S", for the shortcut column of a menu
```

- Chord syntax: modifiers `Ctrl`/`Mod`/`Cmd`, `Shift`, `Alt` (any order, case-insensitive) plus a key name (letters, digits, `F1`–`F12`, `Delete`, `Enter`, `Space`, arrows, `Home`/`End`/`PageUp`/`PageDown`, etc.). `Mod` is Ctrl on Linux/Windows and Cmd on macOS.
- `action_id >= DG_USER_ACTION_BASE` belongs to the app; smaller ones are built-in actions; a parse failure or too-small id returns `DG_ERR_INVALID_ARGUMENT`.
- A typable key without Ctrl/Alt in an edit field is not treated as a shortcut, so binding a bare `K` will not swallow a typed k.
- `dg_node_scope_action(node, action_id)` makes a node consume a built-in action.
- Menubar: F10 or a lone Alt enters keyboard mode, see [popups.md](popups.md).

## Clipboard and keyboard scrolling

- Text clipboard: `dg_app_set_clipboard_text` / `dg_app_get_clipboard_text` (text only, main thread). Copy/cut/paste/select-all and undo/redo of edit fields are handled directly by the runtime; copy/cut with no selection is a no-op, and pasting into a single-line field drops newlines.
- PageUp/PageDown/Home/End scroll the nearest scrollable ancestor of the focused node (vertical only).

## Timers and threads

- `dg_timer_add(app, delay_ms, repeat)` → id (< 2^31, 0 on failure); on expiry `DG_EVENT_TIMER` (`x` = id); a repeating timer reports at most once per poll, and late ticks are not made up. `dg_timer_cancel`.
- `dg_wake(app)` and `dg_post_user_event(app, payload)` are thread-safe; all other functions may only be called on the thread that created the app. The 64-bit payload of a `USER` event is split across `x` (low) / `y` (high).
- `dg_wait_events(app, -1)` uses no CPU when idle, and wakes early for the nearest timer, tooltip delay or animation frame.

## Injecting input in tests

`dg_debug_warp_pointer`, `dg_debug_post_pointer_button(_ex)`, `dg_debug_post_key` (can carry modifiers, e.g. `"Mod+Z"`), `dg_debug_post_text_input`, `dg_debug_post_text_field_key`, `dg_debug_post_wheel`, `dg_debug_capture_png`. Unstable interfaces, only for self-checks in headless environments; the `--verify` / `DG_VERIFY=1` of each example is written this way.
