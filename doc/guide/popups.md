# Popups: popup, dropdown, menu, tooltip, dialog

[中文](popups.zh-CN.md)

Popups are components too and use the same API: `dg_create` / `ui.<kind>`, write properties, `dg_on`, `dg_call`. They attach to the window's overlay layer and take no layout space.

| kind | Notes |
|---|---|
| `popup` | General floating layer; children are the content. `OPEN` (at the anchor, or `OPEN(x, y)`) / `CLOSE` methods, or write `open`. `dg_popup_set_anchor(popup, anchor)` sets the anchor (centered in the window without one) |
| `dropdown` | Field + arrow + popup list. Items come from `dg_set_items`, `dg_model_attach` or `ADD_ITEM`/`REMOVE_ITEM`; `selected` = key; `text` = placeholder |
| `menu` | Items `[>…>][key\t]label[\tshortcut[\tflags]]`, each leading `>` nests one level, label `-` is a separator, flag `d` disables; submenus can be stacked |
| `menubar` | A row of titles; click/Down/Enter opens its submenu, Left/Right switches; F10 or a lone Alt enters keyboard mode |
| `tooltip` | Shown after hovering the parent longer than `delay` (default 500 ms). Writing `tooltip` text on any node creates one implicitly |
| `dialog` | Modal: `title`, `body` (text or a column holding content), `buttons` (`key\tlabel` lines), scrim |

## Events

| Event | Source | Fields |
|---|---|---|
| `activate` | menu item, dialog button | `index`, `key` |
| `select` / `change` | dropdown selection | `index`, `key` |
| `open` / `close` | all popups | for `close`, `index` = `DG_CLOSE_API/OUTSIDE/ESCAPE/PARENT` |

A dialog button fires `activate` first and then closes; Esc or clicking the scrim only produces `close`.

## Example

```js
const menu = ui.menu(root, { items: "new\tNew\tCtrl+N\nopen\tOpen\n-\n>recent1\tfoo.txt\nquit\tQuit" });
menu.on("activate", (e) => run(e.key));
ui.on(root, "context_click", (e) => menu.call("open", e.x, e.y));

const dlg = ui.dialog(root, { title: "Delete?", body: "This cannot be undone.", items: "ok\tDelete\ncancel\tCancel" });
dlg.on("activate", (e) => { if (e.key === 1) doDelete(); });
dlg.call("open");
```

Generate shortcut text with `dg_chord_label`; menu items, menubar items and shortcuts with the same command number can share one dispatch `switch` (`examples/06_popups`).

## Placement and stacking

- `placement` (8 values like `bottom_start`, plus `auto`) and `offset`: flips to the opposite side when it does not fit, then shifts into the window; recomputed on every poll when the anchor moves or the window is resized.
- `modal` adds a translucent scrim, blocks input to the layers below and confines Tab focus; `dismiss` (on by default) makes a click outside or Esc close it, and that click is swallowed.
- A popup opened from inside another popup (its anchor is within it) is that popup's child and closes with it (`DG_CLOSE_PARENT`); later-opened ones are on top. This is why a menu can stack above a dialog.
- Popup focus: on open it goes to the first focusable item, and is restored on close.

## Limits

- An already-open popup is not repainted on theme switch; the new theme applies the next time it opens.
- Popup sizes: tooltips max 320 px wide, menus max 50% of the window width, dialogs max 560 px wide and 90% high; none exceed the window.
- Full parameters and event fields are in the `component` group of `abi/drawgui.def.toml`.
