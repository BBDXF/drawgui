# Resource packs (ABI 0.8)

[中文](resource-packs.zh-CN.md)

A **resource pack** is a plain zip (`.dgpack` or `.zip`) — or, in development, a plain
directory — with this layout:

```
manifest.json            {"name": "...", "version": "...", "drawgui": "0.3.0", "main": "main.js"}
themes/<name>/theme.json
icons/<set>/<style>/<name>.svg      e.g. icons/fluent/regular/add.svg, icons/fluent/filled/add.svg
layouts/                 reserved (no format yet)
fonts/  images/  i18n/   free for the app (fonts: load with dg_app_add_font_file("fonts/Brand.ttf", ...), or list them in a theme's theme.json "fonts")
*.js                     app scripts when the pack is run by drawgui_qjs (`main` = entry module)
```

## C API (`drawgui.h`)

| Function | Purpose |
|---|---|
| `dg_res_mount_file(path, priority)` / `_memory(bytes, len, priority)` / `_dir(dir, priority)` | mount a pack; returns a mount id (> 0) |
| `dg_res_unmount(id)` | remove a mount |
| `dg_res_read(app, path, buf, cap, &len)` | read `path` (two-trip sizing); `DG_ERR_NOT_FOUND` if absent |
| `dg_app_load_icon(app, name, style, tint_argb)` | `icons/<set>/<style>/<name>.svg` → image id (same cache/tint/release rules as `dg_app_load_image()`); `name` is `"add"` (set `fluent`) or `"set/add"`; `style` `"regular"` (default) / `"filled"`, falling back to regular |
| `dg_theme_load_pack(app, name, &err)` | `themes/<name>/theme.json` → `dg_theme_t*` |

* Mounts are **process-wide** (usable before an app exists; `app` may be NULL in `dg_res_read`).
* Search order: higher `priority` first, most recently mounted first on a tie. The **builtin
  pack** (theme `fluent2` light/dark + the ~50 curated Fluent icons, ≈30 KiB zip) is compiled
  into libdrawgui and always searched last — nothing needs mounting for the default look.
* drawgui never mounts anything by itself; apps decide which packs to mount and with which priority
  (overriding = mount your pack with a higher priority).
* **Untrusted zips**: entries with absolute, `..`, backslash, drive-letter or empty segments,
  encrypted entries, > 50000 entries, a file > 64 MiB or > 512 MiB uncompressed in total make the
  whole mount fail (`DG_ERR_INVALID_ARGUMENT`, reason in `dg_last_error()`). Read paths are checked
  the same way.

## Text config files: stylesheets and tokens (ABI 0.35)

| Function | Purpose |
|---|---|
| `dg_res_exists(app, location)` | 1 / 0: does the location resolve (cheap check for an optional file) |
| `dg_app_load_stylesheet_file(app, location, layer)` | `dg_app_load_stylesheet()` from a location |
| `dg_app_set_tokens_file(app, location)` | `dg_app_set_tokens()` from a location |
| `dg_app_add_font_file(app, location, family)` | register a font file from a location (≤ 64 MiB; ABI 0.45); a theme pair's `theme.json` may list `"fonts": ["fonts/Brand.ttf"]` |
| `dg_app_clear_stylesheets(app, layer)` / `dg_app_clear_tokens(app)` | hot reload: drop what the app loaded |

`location` = a pack-relative path (mounts by priority, then the builtin pack — so an embedded pack works) or, if no pack has it, a file-system path. Recommended: ship `style/default.css` and `tokens.json` in the embedded pack, then load `user.css` / `user.json` from the data dir after them (later wins). See [theming](guide/theming.md) and `examples/10_user_files`.

## `drawgui_pack`

```
drawgui_pack build <dir> -o app.dgpack [--bytecode]
drawgui_pack bundle --runtime <exe> --pack <pack> -o <out>
drawgui_pack embed <pack> -o file.c [--symbol name]
drawgui_pack list <pack>
```

* `--bytecode` stores every `.js`/`.mjs` as QuickJS bytecode (`"DGBC"` + `JS_WriteObject`). Bytecode
  only runs on the exact quickjs-ng build that wrote it (the same drawgui release).
* `bundle` appends the pack to the runtime executable followed by a 16-byte trailer
  (little-endian u64 pack size + `DGPACK01`). Shared libraries stay separate (no static linking).
  `drawgui_qjs` — or any exe that calls `dgjs_mount_embedded_pack(NULL)` + `dgjs_run_pack_main()` —
  mounts the appended pack at startup and runs the manifest's `main`; all command-line arguments
  then belong to the app. `drawgui_qjs --pack app.dgpack|dir [args]` runs a pack without bundling.
* **Windows console:** `drawgui_qjs` is a console-subsystem exe (a black console window opens on double-click).
  For bundled GUI apps pass the GUI-subsystem twin as the runtime: `drawgui_pack bundle --runtime drawgui_qjsw.exe ...`.
  `drawgui_qjsw` opens no console, but attaches to the parent console (and only then reopens stdout/stderr
  when they are not already redirected), so errors stay visible when started from a terminal.
  Check the result with `python tools/check_pe.py app.exe` (Subsystem 2 = GUI, 3 = console).
* **Windows icon:** set the exe icon / version resource (e.g. `rcedit`) *before* `bundle`; editing
  resources afterwards drops or corrupts the appended data, and signing (`signtool`) must also
  happen before appending or the signature will not cover the pack. (Optional support is not built in.)

JS modules resolve imports from mounted packs first (`name`, `name.js`, `name.mjs`; relative
`./x.js` paths are pack-relative), then the file system.

## CMake

```cmake
find_package(drawgui CONFIG REQUIRED COMPONENTS js)
add_executable(app main.c)
drawgui_add_pack(app DIR ${CMAKE_SOURCE_DIR}/pack [BYTECODE] [EMBED])
```

`EMBED` compiles the pack into `app` as `app_pack_data[]` / `app_pack_size` (mount it with
`dg_res_mount_memory`); without it the `.dgpack` is simply built (`DRAWGUI_PACK_FILE` property).

## Isolated JS contexts (plugins)

`dgjs_sandbox_new(memory_limit, timeout_ms)` creates a separate runtime + context with only the
ECMAScript built-ins — no `dg`, `host`, timers or console. The app exposes what it wants with
`dgjs_sandbox_register_modules()` (`JS_NewCModule`) and runs plugin source with
`dgjs_sandbox_eval()` (ES module; may import only the registered modules). Throws, rejections,
out-of-memory and runaway loops (timeout) are contained and returned as text. Discovering and
loading plugin files is the app's job.

## Full resources release asset

`drawgui-resources-<version>.zip` (a pack, mountable as-is): all four themes (`fluent2`, `material3`,
`ant`, `shadcn`), the complete Fluent UI System Icons (MIT, microsoft/fluentui-system-icons 1.1.347)
regular + filled 20px SVGs as `icons/fluent/{regular,filled}/<name>.svg`, their `LICENSE`, and
`icons/fluent/index.txt` (one icon name per line). Built by `tools/make_resources_pack.py`.

## TypeScript packs (build time only)

If the manifest `main` (or `drawgui_add_pack(... ENTRY app.ts)`) is a `.ts` file, `drawgui_add_pack` bundles it with
[esbuild](https://esbuild.github.io/) into a staging dir (`<target>_pack_stage`) next to the other assets
(`manifest.json` is rewritten so `main` points at the bundled `.js`), then packs that dir as usual
(`BYTECODE`/`EMBED` unchanged). The runtime stays plain JS; pure-JS packs never need esbuild.
esbuild is not bundled or downloaded: install it yourself (`npm i -g esbuild` or the standalone binary) or set
`DRAWGUI_ESBUILD` (CMake variable or environment) to its path; configuring fails with a clear error otherwise.
Modules `drawgui` and `dg` are external; add more with `EXTERNAL <mod>...`. Typings live in
`share/drawgui/types/` (`drawgui.d.ts`, `dg.d.ts`, `tsconfig.json`). The `drawgui_pack` CLI does not compile TS yet.
