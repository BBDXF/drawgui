# 系统托盘 —— 调研笔记（未实现）

[English](tray-design.md)

**SDL3。** drawgui 使用系统的 SDL3（通过 `pkg-config sdl3` / `SDL3Config.cmake` 找到，开发机上是 3.4.22），没有内置。托盘 API（`SDL_tray.h` 里的 `SDL_CreateTray`、`SDL_SetTrayTooltip`、`SDL_CreateTrayMenu`、`SDL_InsertTrayEntryAt`、`SDL_SetTrayEntryCallback`、`SDL_DestroyTray`）自 **SDL 3.2.0** 起提供，所以 drawgui 已要求的任何 SDL3 版本都有。

**后端与运行时要求。**
- *Windows*：`Shell_NotifyIcon`，始终可用。
- *macOS*：`NSStatusItem`（drawgui 不支持 macOS）。
- *Linux*：GTK3 + AppIndicator 库，都在运行时 `dlopen`（`libayatana-appindicator3` 或 `libappindicator3`）。缺少时 `SDL_CreateTray` 返回 NULL——不会崩溃。桌面环境必须能显示 StatusNotifier 图标：KDE、XFCE、Cinnamon、MATE 可以；原版 GNOME 需要 AppIndicator 扩展；部分 Wayland 合成器/极简窗口管理器什么也不显示。开发机上这两个库都没有，所以这里无法试验。
- 测试使用的 SDL dummy/无界面驱动没有托盘。

**SDL API 的限制。** 图标是 `SDL_Surface`（RGBA）；没有"左键点击"回调——只有菜单项回调（AppIndicator 上点击图标会打开菜单）。没有气泡通知，也没有图标状态事件（双击、悬停）。菜单项类型：普通、复选、子菜单、分隔线。回调在 SDL 事件线程（调用 `SDL_PumpEvents` 的线程）上执行。

**建议的 drawgui API（很小）。**
```c
dg_tray_t* dg_tray_create(dg_app_t*, int32_t image_id, const char* tooltip);  // 不支持时返回 NULL 并设置 dg_last_error()
int32_t dg_tray_set_tooltip(dg_tray_t*, const char*);
int32_t dg_tray_set_icon(dg_tray_t*, int32_t image_id);
int32_t dg_tray_set_menu(dg_tray_t*, const char* items);   // 与 dg_set_items 同样的行格式：key<TAB>label[<TAB>flags]，'>' 嵌套，'-' 分隔线
void    dg_tray_destroy(dg_tray_t*);
// 菜单项被激活时通过 dg_poll_events 收到 DG_EVENT_TRAY_ACTIVATE { node = NULL, index = key }
int32_t dg_tray_supported(void);  // 低成本探测：能创建托盘返回 1（会一次性加载库）
```
JS：`ui.tray({ icon, tooltip, items, onSelect })`。SDL 回调只把事件推进现有队列（和拖放一样），所以没有新的线程规则；图片 id 通过图片目录转回 `SDL_Surface`。

**风险。** (1) Linux 上可用性不一，应用必须把"没有托盘"当作正常情况，并保留窗口/退出路径（先调 `dg_tray_supported()`）。(2) Linux 上没有"点击切换窗口"的手势：应用需要"显示 / 隐藏"之类的菜单项。(3) 图标尺寸/HiDPI 因桌面而异（通常 22–32 px；请提供 64 px 的图）。(4) 托盘的生命周期要绑定应用，并在 `SDL_Quit` 之前销毁。(5) 关闭窗口最小化到托盘需要应用层的关闭策略（可复用 `dg_window_set_close_confirmation`）。工作量：`src/abi` 里大约一个文件加一种事件，不大；但最好等有带 indicator 宿主的 Linux 桌面可以测试时再做。
