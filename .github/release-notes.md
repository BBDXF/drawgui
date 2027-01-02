## drawgui __TAG__ (pre-release)

No ABI change (stays 0.47). 预发布：用于在 AMD / native Linux 上验证 mmplayerEx issue #5。

### 中文
- **修复：GL 呈现下视频节点每帧被读回 CPU**。UI 由 CPU 光栅绘制，GL 纹理节点此前被画进光栅画布，Skia 每帧同步读回 GPU 纹理（在 UI 线程等待生产者的 GPU 工作），可能导致画面停滞。现在光栅绘制只留透明洞，GL 呈现器先画视频纹理，再把 UI 帧叠在上面；不再有逐帧读回。
- 每次 GL 呈现前调用 `GrDirectContext::resetContext()`，避免宿主用裸 GL（如 mpv 渲染）改动状态后 Skia 缓存失效。
- 限制：仅 WSLg(D3D12 GLES) 上验证；GL 视频节点位于 opacity<1 的子树时不做透明度合成（按不透明绘制）。

### English
- **Fix: GL-texture image nodes were read back to the CPU every frame.** The UI is painted on a CPU raster surface; a GL-texture node drawn into it forced a synchronous GPU readback on the UI thread. The raster paint now leaves a transparent hole and the GL presenter draws the texture under the UI frame — no per-frame readback.
- `GrDirectContext::resetContext()` before every GL present, for hosts that use raw GL (e.g. mpv) on the shared context.
- Caveats: verified on WSLg (D3D12 GLES) only; a GL-texture node inside a subtree with opacity < 1 is drawn opaque.
