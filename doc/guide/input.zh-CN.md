# 输入：指针、键盘、焦点、快捷键

[English](input.md)

运行时负责分发，应用只读事件：`dg_wait_events` → `dg_poll_events`（JS：`ui.on(target, "click", fn)` 或 `node.on(…)`，`ui.run(app)` 驱动循环）。

## 指针

- 只有主键按下/点击/聚焦控件。`DG_EVENT_CLICK` 的 `clicks` 是连击数（平台给出，否则 drawgui 按 500 ms / 4 px 阈值计数）；双击判断写 `clicks == 2`。
- 右键产生 `DG_EVENT_CONTEXT_CLICK`（`node` = 指针下最近的有句柄节点，`x`/`y` 位置）。Menu 键或 Shift+F10 对焦点节点产生同样的事件（`clicks == 0`；列表/树/表格带选中行，`x`/`y` 是节点左下角）。
- 拖动：`dg_node_set_drag_events(node, 1)` 后产生 `DG_EVENT_DRAG`（`clicks` = 阶段：0 按下、1 移动、2 抬起，按住期间指针被该节点捕获）。`dg_node_set_resize_events`、`dg_node_set_key_events` 同理产生 `RESIZED`、`KEY`。
- 光标形状：写 `cursor`（`auto` 继承，文本框默认 `text`，其余默认箭头）。指针移动时自动切换；属性改了但指针没动，下一次指针事件才生效。
- 文件拖放：`DROP_BEGIN/POSITION/FILE/TEXT/COMPLETE`，路径用 `dg_event_get_text(app, item_key, i, …)` 读，下次轮询前有效。

## 焦点

- Tab / Shift+Tab 按树序（`tab_index`：正数先走，0 按树序，负数退出 Tab 序但仍可点击）。点击可聚焦控件也会聚焦。
- `dg_node_focus`、`dg_window_get_focus`、`dg_window_clear_focus`；每次变化产生一条 `DG_EVENT_FOCUS_CHANGED`（`node` = 新焦点，NULL = 无）。
- 禁用的节点及其子树不可聚焦；焦点所在节点被禁用/删除时焦点清除。
- 编辑框之间切换时，旧编辑框的光标和选区撤掉，同一时刻只有一个光标。
- 模态弹层（对话框、`modal` 的 popup）打开时焦点被限制在其中，关闭后恢复。

## 快捷键

四级路由，从高到低：

1. 输入法正在组字：所有按键归输入法。
2. 聚焦编辑框自己的编辑键（方向键、Home/End、Backspace/Delete、撤销/重做、剪贴板键、按词移动/删除）。
3. 作用域级：焦点在 `scope` 子树内时触发，最近的 scope 胜；`DG_EVENT_ACTION.node` = scope。
4. 应用级：所有窗口，`node` 为 NULL。

每一级先查应用的绑定、再查内置表（`input/shortcuts.toml`，列表见 [shortcuts.generated.md](../reference/shortcuts.generated.md)）。模态对话框打开期间不路由快捷键。

```c
#define CMD_SAVE (DG_USER_ACTION_BASE + 1)
dg_app_add_shortcut(app, "Ctrl+S", CMD_SAVE);          // 同一组合键再绑定即替换
dg_window_add_shortcut(table, "F2", CMD_RENAME);       // 作用域级；同一 scope 重复绑定返回 DG_ERR_ALREADY_ATTACHED
dg_app_remove_shortcut(app, "Ctrl+S");
const char* label = dg_chord_label(app, "ctrl+s");     // "Ctrl+S"，放进菜单的快捷键列
```

- 组合键语法：修饰键 `Ctrl`/`Mod`/`Cmd`、`Shift`、`Alt`（任意顺序、不分大小写）加键名（字母、数字、`F1`–`F12`、`Delete`、`Enter`、`Space`、方向键、`Home`/`End`/`PageUp`/`PageDown` 等）。`Mod` 在 Linux/Windows 是 Ctrl，在 macOS 是 Cmd。
- `action_id >= DG_USER_ACTION_BASE` 归应用，更小的是内置 action；解析失败或 id 太小返回 `DG_ERR_INVALID_ARGUMENT`。
- 编辑框里不带 Ctrl/Alt 的可打字键不当快捷键，绑定裸 `K` 不会吞掉输入的 k。
- `dg_node_scope_action(node, action_id)` 让节点消费某个内置 action。
- 菜单栏：F10 或单按 Alt 进入键盘模式，见 [popups.md](popups.zh-CN.md)。

## 剪贴板与键盘滚动

- 文本剪贴板：`dg_app_set_clipboard_text` / `dg_app_get_clipboard_text`（仅文本，主线程）。编辑框的复制/剪切/粘贴/全选、撤销/重做由运行时直接处理；无选区时复制/剪切是空操作，单行框粘贴会丢掉换行。
- PageUp/PageDown/Home/End 滚动焦点节点最近的可滚动祖先（仅垂直）。

## 定时器与跨线程

- `dg_timer_add(app, delay_ms, repeat)` → id（< 2^31，失败为 0），到期 `DG_EVENT_TIMER`（`x` = id）；重复定时器每次轮询最多报一次，迟到不补发。`dg_timer_cancel`。
- `dg_wake(app)` 与 `dg_post_user_event(app, payload)` 线程安全，其它函数只能在创建 app 的线程调用。`USER` 事件的 64 位负载拆在 `x`（低）/`y`（高）。
- `dg_wait_events(app, -1)` 空闲不占 CPU，会为最近的定时器、tooltip 延迟、动画帧提前醒来。

## 测试里注入输入

`dg_debug_warp_pointer`、`dg_debug_post_pointer_button(_ex)`、`dg_debug_post_key`（可带修饰键，如 `"Mod+Z"`）、`dg_debug_post_text_input`、`dg_debug_post_text_field_key`、`dg_debug_post_wheel`、`dg_debug_capture_png`。非稳定接口，只用于无显示环境的自检；各示例的 `--verify` / `DG_VERIFY=1` 就是这么写的。
