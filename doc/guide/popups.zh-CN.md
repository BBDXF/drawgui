# 弹层：popup、下拉框、菜单、tooltip、对话框

[English](popups.md)

弹层也是组件，用同一套 API：`dg_create` / `ui.<kind>`、写属性、`dg_on`、`dg_call`。它们挂在窗口的覆盖层上，不占布局空间。

| kind | 要点 |
|---|---|
| `popup` | 通用浮层，子节点是内容。`OPEN`（锚点处，或 `OPEN(x, y)`）/`CLOSE` 方法，或写 `open`。`dg_popup_set_anchor(popup, anchor)` 设锚点（无锚点时窗口居中） |
| `dropdown` | 字段 + 箭头 + 弹出列表。条目来自 `dg_set_items`、`dg_model_attach` 或 `ADD_ITEM`/`REMOVE_ITEM`；`selected` = key；`text` = 占位符 |
| `menu` | 条目 `[>…>][key\t]label[\tshortcut[\tflags]]`，每个前导 `>` 嵌套一层，label `-` 是分隔线，flag `d` 禁用；可叠子菜单 |
| `menubar` | 一排标题，点击/Down/Enter 打开其子菜单，Left/Right 切换；F10 或单按 Alt 进入键盘模式 |
| `tooltip` | 悬停父节点超过 `delay`（默认 500 ms）后显示。任何节点写 `tooltip` 文字即隐式创建 |
| `dialog` | 模态：`title`、`body`（文字或放内容的列）、`buttons`（`key\tlabel` 行）、遮罩 |

## 事件

| 事件 | 来源 | 字段 |
|---|---|---|
| `activate` | 菜单项、对话框按钮 | `index`、`key` |
| `select` / `change` | 下拉框选中 | `index`、`key` |
| `open` / `close` | 所有弹层 | `close` 的 `index` = `DG_CLOSE_API/OUTSIDE/ESCAPE/PARENT` |

对话框按钮先 `activate` 再关闭；Esc 或点遮罩只产生 `close`。

## 例子

```js
const menu = ui.menu(root, { items: "new\tNew\tCtrl+N\nopen\tOpen\n-\n>recent1\tfoo.txt\nquit\tQuit" });
menu.on("activate", (e) => run(e.key));
ui.on(root, "context_click", (e) => menu.call("open", e.x, e.y));

const dlg = ui.dialog(root, { title: "Delete?", body: "This cannot be undone.", items: "ok\tDelete\ncancel\tCancel" });
dlg.on("activate", (e) => { if (e.key === 1) doDelete(); });
dlg.call("open");
```

快捷键文字用 `dg_chord_label` 生成，命令号相同的菜单项、菜单栏项和快捷键可以共用一个分发 `switch`（`examples/06_popups`）。

## 定位与层叠

- `placement`（`bottom_start` 等 8 个值加 `auto`）和 `offset`：放不下时翻到对面，再平移进窗口；锚点移动或窗口缩放时每次轮询重新计算。
- `modal` 加半透明遮罩、阻挡下层输入并限制 Tab 焦点；`dismiss`（默认开）使点击外部或 Esc 关闭，该次点击被吃掉。
- 从另一个弹层内部（锚点在其中）打开的弹层是它的子弹层，随之关闭（`DG_CLOSE_PARENT`）；后开的在上层。因此菜单可以叠在对话框之上。
- 弹层的焦点：打开时进入第一个可聚焦项，关闭后恢复。

## 边界

- 已打开的弹层不随主题切换重绘，下次打开才用新主题。
- 弹层尺寸：tooltip 最大 320 px 宽，菜单最大窗口宽的 50%，对话框最大 560 px 宽、90% 高，都不会超出窗口。
- 完整的参数与事件字段见 `abi/drawgui.def.toml` 的 `component` 组。
