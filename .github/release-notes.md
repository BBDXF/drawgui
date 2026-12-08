## drawgui __TAG__

ABI 0.33（仍属 0.x，**尚未冻结**）。包含 Linux x64 / Windows x64 的共享库、CMake 包、QuickJS 宿主与示例，以及资源包。
ABI 0.33 (still 0.x and **not frozen**). Ships the shared library, CMake package, QuickJS host and examples for Linux x64 / Windows x64, plus the resource pack.

### 最近的变化 / Recent changes
- 新增主题 token（id 58–81，追加式）：语义色 `color.success` / `warning` / `danger` / `info`（各含 `on-` / `-hover` / `-pressed` / `-subtle` 变体）、`color.primary-subtle` / `color.on-primary-subtle`、`color.surface-raised`、`color.surface-overlay`。内置主题与 `material3` / `ant` / `shadcn` 预设的浅/深色均已提供；`-subtle` 与 overlay 为半透明（`#RRGGBBAA`）。
- 内置 Button 新增类名 `success` / `warning` / `danger` / `info`；应用样式表可用 `var(--color-danger-subtle)` 等引用新 token。画廊示例新增 Status 一行。
- *English:* New theme tokens (ids 58-81, append-only): semantic `color.success` / `warning` / `danger` / `info` (each with `on-`, `-hover`, `-pressed`, `-subtle`), `color.primary-subtle` / `color.on-primary-subtle`, `color.surface-raised`, `color.surface-overlay`, provided in the built-in theme and the `material3` / `ant` / `shadcn` presets (light and dark); `-subtle` and overlay are translucent (`#RRGGBBAA`). Built-in Buttons take the classes `success` / `warning` / `danger` / `info`; app stylesheets can use `var(--color-danger-subtle)` etc. The gallery example gains a Status row.

### 注意事项 / Caveats
- ABI 尚未冻结，后续版本可能有破坏性变化，会在说明里标出。/ The ABI is not frozen; breaking changes will be called out in the notes.
- Windows 尚未在真机上验证（IME、HiDPI），见 `doc/windows-manual-check.md`。/ Windows is not verified on real hardware yet (IME, HiDPI), see `doc/windows-manual-check.md`.
