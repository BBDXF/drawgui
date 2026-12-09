# 系统托盘

[English](tray.md)

自 ABI 0.42 起，应用可拥有一个系统托盘（通知区域）图标及菜单，基于 SDL3 的托盘 API（`SDL_tray.h`，SDL ≥ 3.2.0）；drawgui 不内置 SDL。

## API（C ABI）

| 函数 | 作用 |
|---|---|
| `dg_app_tray_create(app, pixels, w, h, row_bytes, format, tooltip)` | 用 32 位像素（`DG_PIXEL_FORMAT_*`，会被拷贝；建议约 64 px）创建图标。每个应用一个。 |
| `dg_app_tray_set_tooltip(app, tooltip)` | 替换提示文字。 |
| `dg_app_tray_set_menu(app, items)` | 替换菜单。 |
| `dg_app_tray_destroy(app)` | 移除图标（销毁应用时也会移除）。 |

`items` 是以 LF 分隔的行：`id<TAB>label[<TAB>flags]`。`id` 为非负整数；label 为 `-` 表示分隔线；开头 N 个 `>` 表示是上一个深度 N-1 条目的子项（子菜单）；flags：`c` 复选、`x` 已勾选复选、`d` 禁用。

选择菜单项后，通过普通事件队列收到 `DG_EVENT_TRAY_ACTIVATE`：`index` = 条目 id，`value` = 复选框的新状态（否则为 0）。SDL 在主线程的事件泵内回调，并会唤醒 `dg_wait_events()`。JS 中用 `dg.dg_app_tray_*`（原始绑定，见 `dg.d.ts`），事件名 `tray_activate`。

## 可用性 —— 把“没有托盘”当作正常情况

在 headless dummy 驱动或 SDL 无法创建托盘时，`dg_app_tray_create` 返回 `DG_ERR_UNSUPPORTED`（原因见 `dg_last_error()`，不会崩溃）。请保留窗口或其他退出途径。

- **Windows**：原生 `Shell_NotifyIcon`，始终可用。
- **Linux**：运行时需要 GTK3 和 `libayatana-appindicator3` / `libappindicator3`（dlopen），且桌面需显示 StatusNotifier 项（KDE、XFCE、Cinnamon、MATE；原版 GNOME 需 AppIndicator 扩展）。
- **macOS**：不是 drawgui 的目标平台。

## 限制

- SDL 没有托盘图标的点击回调，只有菜单项回调。应用应提供 **“显示窗口”** 菜单项（以及退出），不要依赖左键点击。
- 没有气泡通知，没有图标的隐藏/显示（销毁后重建），没有单项更新（用完整列表重新调用 `dg_app_tray_set_menu`）。
- 各桌面的图标尺寸不同（通常 22–32 px）。
- 关闭到托盘：见下面的做法。

## 关闭到托盘（ABI 0.44）

`dg_window_hide(window)` 把窗口从屏幕上拿走但不关闭；`dg_window_show(window)` 重新显示，若已最小化则还原，并置于最前。

1. `dg_window_set_close_confirmation(window, 1)`：点关闭按钮改为排入 `DG_EVENT_CLOSE_REQUESTED`，而不是直接关闭。
2. 收到 `DG_EVENT_CLOSE_REQUESTED`：调用 `dg_window_hide(window)`（真要退出则 `dg_window_close(window)`）。
3. 托盘“显示窗口”项（`DG_EVENT_TRAY_ACTIVATE`）：调用 `dg_window_show(window)`。保留一个关闭窗口的“退出”项。

被隐藏的窗口仍然是打开的：仍计入打开窗口数，事件循环继续运行，“最后一个窗口关闭即退出”的应用不会退出。仅当 `dg_app_tray_create` 返回 `DG_ERR_OK` 时才启用关闭到托盘，否则用户无法找回窗口。

## 验证状态


已在没有 GTK/AppIndicator 的机器上实现并构建：测试只覆盖“不支持”路径；真实的 Linux 托盘和 Windows 未测试。
