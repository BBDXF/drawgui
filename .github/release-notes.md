## drawgui __TAG__

Icons only — no ABI change (stays 0.46). Linux x64 / Windows x64: shared library, CMake package, QuickJS host, examples, resource pack.

### 中文
- **内置图标包扩充**：新增 `full-screen-maximize` / `full-screen-minimize`（regular + filled），并打包约 325 个常用 Fluent 图标（regular + filled；内置 pack 原先仅约 50 个 regular）。全部来自 Fluent UI System Icons（MIT），`dg_app_load_icon()` 直接按名可用，无需挂载额外的 pack。
- 无 API / ABI 变化：仅新增 `icons/fluent/**/*.svg` 与内置 pack 的构建 glob（regular + filled）。

### English
- **Builtin icon pack expansion**: adds `full-screen-maximize` / `full-screen-minimize` (regular + filled) and bundles ~325 common Fluent icons (regular + filled; the builtin pack previously held only ~50 regulars). All from Fluent UI System Icons (MIT) — `dg_app_load_icon()` resolves them by name with no extra pack mount.
- No API / ABI change (stays 0.46): only new `icons/fluent/**/*.svg` files and the builtin pack's build glob (regular + filled).