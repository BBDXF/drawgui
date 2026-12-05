# 使用契约

[English](contracts.md)

调用方必须遵守、但代码不强制检查的规则（设计上没有运行时校验；违反会出现视觉异常，而不是报错）。建议照抄 `examples/` 里的循环结构。

## 使用 `dg::App` / `dg::Window` 或 C ABI

- **逃生口**（`Window::layout()`、渲染/布局树访问器）：只在两次 `pump()` 之间使用；读取始终安全。只写运行时不负责组合的节点，然后调用 `window.invalidate(node)`。对组合出的子节点或绑定了主题的属性的写入，会在下一次重新样式/缩放时被静默覆盖。
- **删除 / 移动节点**：只能通过 `Window::remove()` / `move()`（对 `create()` 出来的节点，绝不要直接调用 `remove_subtree()` / `move_child()`）。
- **生命周期**：`App::destroy_window()` 之后，丢弃从该窗口得到的所有引用。要处理 `CloseRequestedEvent`，否则窗口不会关闭。失效的 C 句柄返回 `DG_ERR_INVALID_HANDLE`。
- **字体**：第一个文本节点构建之前，`FontCatalog` 必须已经持有字体族；否则文字会静默地什么都不画。

## 直接使用底层 `WindowManager` / `LayoutTree` / `PopupHost`

1. `needs_repaint` 之后，用 `drawable_size()` 重建 surface，绝不要用原始的 `WindowSpec`。
2. 先处理 `needs_repaint`，再处理 `pointer` 事件。
3. `repaint_full()` 之后总是无条件 `present()`（不要放在脏区判断后面）。
4. 折行文本节点的高度不由布局推导：先用 `Paragraph::build()` 测量，再用结果设置节点边界。
5. 覆盖层内容必须挂到宿主自己的 `WidgetSet` 上，否则 Tab/方向键的焦点遍历够不到它。
6. 弹层的焦点环必须是弹层 `content_root` 的子节点。
7. 删除节点走 `dg::remove_subtree()`（清理所有旁路表）；移动保留 `NodeId`，不能调用它。弹层使用 `PopupHost::destroy()`。

## 面向库维护者

`PopupHost::show()` 通过 `RenderTree::add_child()` 挂载覆盖层容器，所以它们永远不在 `LayoutNode::children` 里，`layout()` 也不会覆盖它们的边界。若改为通过 `LayoutTree::add_child()` 挂载就会破坏这一点；如果修改这里，请添加测试（`layout()` 前后覆盖层边界不变）。
