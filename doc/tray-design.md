# System tray — investigation note (no implementation)

[中文](tray-design.zh-CN.md)

**SDL3.** drawgui uses the system SDL3 (found by `pkg-config sdl3` / `SDL3Config.cmake`, 3.4.22 on the dev box); it is not vendored. The tray API (`SDL_CreateTray`, `SDL_SetTrayTooltip`, `SDL_CreateTrayMenu`, `SDL_InsertTrayEntryAt`, `SDL_SetTrayEntryCallback`, `SDL_DestroyTray`, in `SDL_tray.h`) exists since **SDL 3.2.0**, so any SDL3 drawgui already requires has it.

**Backends and runtime needs.**
- *Windows*: `Shell_NotifyIcon`, always available.
- *macOS*: `NSStatusItem` (drawgui does not target macOS).
- *Linux*: GTK3 + an AppIndicator library, both `dlopen`ed at runtime (`libayatana-appindicator3` or `libappindicator3`). If they are missing `SDL_CreateTray` fails (returns NULL) — not a crash. The desktop must show StatusNotifier items: KDE, XFCE, Cinnamon and MATE do; stock GNOME needs the AppIndicator extension; some Wayland compositors/minimal WMs show nothing. Neither library was present on the dev machine, so nothing could be tried here.
- No tray on the SDL dummy/headless driver paths used by the tests.

**Limits of the SDL API.** The icon is an `SDL_Surface` (RGBA); there is no "left click" callback — only menu entry callbacks (and a click on the icon opens the menu on AppIndicator). No balloon/notification, no icon-state events (double-click, hover). Entries: normal, checkbox, submenu, separator. Callbacks run on the SDL event thread (the one calling `SDL_PumpEvents`).

**Proposed drawgui API (small).**
```c
dg_tray_t* dg_tray_create(dg_app_t*, int32_t image_id, const char* tooltip);  // NULL + dg_last_error() when unsupported
int32_t dg_tray_set_tooltip(dg_tray_t*, const char*);
int32_t dg_tray_set_icon(dg_tray_t*, int32_t image_id);
int32_t dg_tray_set_menu(dg_tray_t*, const char* items);   // same line format as dg_set_items: key<TAB>label[<TAB>flags], '>' nesting, '-' separator
void    dg_tray_destroy(dg_tray_t*);
// entry activation arrives through dg_poll_events as DG_EVENT_TRAY_ACTIVATE { node = NULL, index = key }
int32_t dg_tray_supported(void);  // cheap probe: 1 if a tray can be created (loads the libs once)
```
JS: `ui.tray({ icon, tooltip, items, onSelect })`. The SDL callback only pushes an event into the existing queue (like drops), so no new threading rules; the image id is read back to an `SDL_Surface` through the image catalog.

**Risks.** (1) Availability varies on Linux, so the app must treat "no tray" as normal and keep a window/exit path (`dg_tray_supported()` first). (2) No click-to-toggle-window gesture on Linux: apps need a menu entry such as "Show / Hide". (3) Icon sizing/HiDPI differs per desktop (typically 22–32 px; supply a 64 px image). (4) The tray lifetime must be tied to the app, destroyed before `SDL_Quit`. (5) Window-close-to-tray needs an app-level close policy (`dg_window_set_close_confirmation` can be reused). Effort: roughly one file in `src/abi` plus an event kind; small, but only worth doing once a Linux desktop with an indicator host is available for testing.
