## drawgui __TAG__

ABI 0.46 → 0.47 (append-only). Linux x64 / Windows x64: shared library, CMake package, QuickJS host, examples, resource pack.

### 中文
- **GPU 呈现（带 CPU 兜底）**：窗口默认先尝试 Skia Ganesh GL 呈现，任何一步失败（窗口/上下文创建、软件渲染器、Ganesh 创建、首帧校验、上下文丢失）自动降级为原有的 CPU 呈现并打印一行原因。环境变量 `DRAWGUI_RENDERER=auto|gpu|cpu`（默认 auto）。
- **新 ABI**：`dg_node_set_image_gl_texture`（图像节点显示外部 GL 纹理，零 CPU 拷贝）、`dg_window_gl_info`、`dg_gl_get_proc_address`、事件 `DG_EVENT_RENDERER_CHANGED`。CPU 窗口返回 `DG_ERR_UNSUPPORTED`，调用方应回退到 `dg_node_set_image_rgba`；GL 降级为 CPU 时节点被清空并发出该事件。新增示例 `11_gl_texture` 与 JS 绑定。
- **修复**：QuickJS 宿主在释放运行时前未释放 `ui.register` 的 spec 引用，导致 `JS_FreeRuntime` 断言失败。
- 注意：仅在 Linux/WSLg（D3D12 GLES）上做过真实 GL 验证；Windows GL 分支仅通过编译，未实机验证；运行中 GL 上下文丢失的降级路径未实测。

### English
- **GPU presentation with CPU fallback**: windows try Skia Ganesh GL first; any failure (window/context creation, software renderer, Ganesh, first-frame check, unrecoverable context loss) degrades that window to the existing CPU presenter with one log line. `DRAWGUI_RENDERER=auto|gpu|cpu` (default auto).
- **New ABI**: `dg_node_set_image_gl_texture` (image node shows an externally owned GL texture, no CPU copy), `dg_window_gl_info`, `dg_gl_get_proc_address`, event `DG_EVENT_RENDERER_CHANGED`. CPU windows return `DG_ERR_UNSUPPORTED` (fall back to `dg_node_set_image_rgba`); a GL→CPU degrade blanks the node and emits the event. New example `11_gl_texture` and JS bindings.
- **Fix**: the QuickJS host never released the `ui.register` spec reference, aborting `JS_FreeRuntime` on an assertion.
- Caveats: GL verified for real only on Linux/WSLg (D3D12 GLES); the Windows GL branch is compile-tested only; the runtime context-loss degrade path is untested.
