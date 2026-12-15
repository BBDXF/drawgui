## drawgui v0.6.2

ABI 0.46 (0.x, **not frozen** / 尚未冻结). Linux x64 / Windows x64: shared library, CMake package, QuickJS host, examples, resource pack.

### 中文
- **原始像素帧（ABI 0.45 → 0.46）**：新增 `dg_node_set_image_rgba()`，IMAGE/BOX 节点直接接受 straight-alpha 32-bit 原始像素（BGRA/RGBA，row-major，`row_bytes >= width*4`），缓冲在返回前拷贝、逐帧替换不涨内存——宿主自己解码的帧（如 mpv 软件渲染路径）不经 PNG/JPEG 编码往返直接上屏。JS 侧新增 `Node.setImageRGBA()` sugar。
- **输入法**：候选窗也跟随单行文本框（`text_field`），并修复 `text_field_set_focus()` 的 focused 标志与光标矩形（随 v0.6.1 一并发布）。
- 原始帧不做内容去重（无 hash 条目）；真机视频观感由使用方验证。

### English
- **Raw pixel frames (ABI 0.45 → 0.46)**: new `dg_node_set_image_rgba()` lets an IMAGE/BOX node take straight-alpha 32-bit pixels directly (BGRA/RGBA, row-major, `row_bytes >= width*4`); the buffer is copied before returning and each call replaces the picture, so per-frame updates do not grow memory — a host's own decoded frames (e.g. the mpv software-render path) reach the screen with no PNG/JPEG round trip. JS sugar: `Node.setImageRGBA()`.
- **IME**: the candidate window now follows single-line text fields (`text_field`) too, and `text_field_set_focus()` keeps the focused flag and caret rect (shipped with v0.6.1).
- Raw frames are not content-hashed (no dedup entry); real-desktop video feel is left to users.