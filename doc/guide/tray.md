# System tray

[中文](tray.zh-CN.md)

Since ABI 0.42 an app can have one system-tray (notification-area) icon with a menu. It uses SDL3's tray API (`SDL_tray.h`, SDL ≥ 3.2.0); drawgui does not vendor SDL.

## API (C ABI)

| Function | Purpose |
|---|---|
| `dg_app_tray_create(app, pixels, w, h, row_bytes, format, tooltip)` | Create the icon from 32-bit pixels (`DG_PIXEL_FORMAT_*`, copied; supply ~64 px). One per app. |
| `dg_app_tray_set_tooltip(app, tooltip)` | Replace the tooltip. |
| `dg_app_tray_set_menu(app, items)` | Replace the menu. |
| `dg_app_tray_destroy(app)` | Remove the icon (also done at app destroy). |

`items` is LF-separated lines `id<TAB>label[<TAB>flags]`: `id` a non-negative integer; label `-` is a separator; N leading `>` make an entry a child of the previous entry of depth N-1 (a submenu); flags `c` checkbox, `x` checked checkbox, `d` disabled.

Choosing an entry arrives through the normal event queue as `DG_EVENT_TRAY_ACTIVATE`: `index` = entry id, `value` = new checked state (checkboxes, else 0). SDL calls back inside event pumping on the main thread, which wakes `dg_wait_events()`. In JS: `dg.dg_app_tray_*` (raw binding; `dg.d.ts`) and event name `tray_activate`.

## Availability — treat "no tray" as normal

`dg_app_tray_create` returns `DG_ERR_UNSUPPORTED` (reason in `dg_last_error()`, never a crash) on the headless dummy driver and where SDL cannot make a tray. Keep a window or another exit path.

- **Windows**: native `Shell_NotifyIcon`, always available.
- **Linux**: needs GTK3 and `libayatana-appindicator3` / `libappindicator3` at run time (dlopen'ed), and a desktop that shows StatusNotifier items (KDE, XFCE, Cinnamon, MATE; stock GNOME needs the AppIndicator extension).
- **macOS**: not a drawgui target.

## Limits

- SDL has no tray-icon click callback, only menu-entry callbacks. Apps should offer a **"Show window"** entry (and Quit); do not rely on left-click.
- No balloon notifications, no hide/show of the icon (destroy and recreate), no per-entry update (call `dg_app_tray_set_menu` again with the full list).
- Icon size differs per desktop (typically 22–32 px).
- Close-to-tray: see the recipe below.

## Close to tray (ABI 0.44)

`dg_window_hide(window)` takes the window off the screen without closing it; `dg_window_show(window)` shows it again, restores it if minimized and raises it to the front.

1. `dg_window_set_close_confirmation(window, 1)`: the close button now queues `DG_EVENT_CLOSE_REQUESTED` instead of closing.
2. On `DG_EVENT_CLOSE_REQUESTED`: `dg_window_hide(window)` (or `dg_window_close(window)` to really quit).
3. On the tray entry "Show window" (`DG_EVENT_TRAY_ACTIVATE`): `dg_window_show(window)`. Keep a "Quit" entry that closes the window.

A hidden window stays open: it still counts as an open window, the event loop keeps running and an app that exits when its last window closes does not exit. Only enable close-to-tray when `dg_app_tray_create` returned `DG_ERR_OK`, otherwise the user cannot get the window back.

## Verification status

Implemented and built on a machine without GTK/AppIndicator: only the "unsupported" path is exercised by the test suite. The real Linux tray and Windows were not tested.
