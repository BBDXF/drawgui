## drawgui __TAG__

Bug fix only — no ABI change (stays 0.46). Linux x64 / Windows x64: shared library, CMake package, QuickJS host, examples, resource pack.

### 中文
- **修复：右键点击落在行内子节点时没有行信息**。`DG_EVENT_CONTEXT_CLICK` 原来只有在最近的节点本身是 List / Tree / Table 时才填 `item` / `column` / `key` 并选中该行；指针落在行里应用自建的节点（单元格文字、封面、行内按钮）时这些字段全是 -1。现在会沿父节点找到最近的 List / Tree / Table 再解析行；事件的 `node` 仍然是那个子节点，所以原有依赖 `node` 的代码不受影响。
- 无 API / ABI 变化。

### English
- **Fix: a context click over a node inside a row carried no row info**. `DG_EVENT_CONTEXT_CLICK` filled `item` / `column` / `key` (and selected the row) only when the nearest node was itself a List / Tree / Table; with the pointer over an app-created node inside a row (cell label, cover, row button) they were all -1. The row is now resolved against the nearest enclosing List / Tree / Table; the event's `node` stays that inner node, so code relying on `node` is unaffected.
- No API / ABI change.
