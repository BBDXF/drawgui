# Contributing

[中文](contributing.zh-CN.md)

## Setup

```sh
git config core.hooksPath .githooks          # rejects commits with a non-project author/committer identity
pip install "clang-format==18.1.3"           # exact PyPI version; CI enforces formatting
clang-format --style=file -i <changed files>
```

System build dependency: `libfontconfig1-dev` (Skia link time only). Skia comes from `BBDXF/libskia2` via
`cmake/FetchSkia2.cmake`.

## Build and test

```sh
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Debug
cmake --build build
ctest --test-dir build --output-on-failure
```

Testing rules (see `AGENTS.md`):
- Test behaviour through the public C ABI / JS API only; never internal classes or private state.
- No hardcoded counts or pixel-exact values; check ranges, signs, before/after relations.
- When refactoring, delete obsolete tests instead of porting them; add a few new ones afterwards.
- Two tiers: smoke tests (a few cases per module, seconds) run on every commit and gate CI; golden / scenes /
  bench are manual or pre-release.
- Run only the tests of the module you touched; the full suite and CI run once at the end.
- Keep test files small (~10–20 cases, < 500 lines).

Optional: sanitizers in a separate build dir (`-DDG_SANITIZE=ON`, Debug, then `ctest`); `clang-tidy` is local
only (not a CI gate). On WSL, set `GALLIUM_DRIVER=d3d12` to use the GPU; otherwise Mesa silently falls back to
llvmpipe.

## Generated tables (single source of truth, append-only)

| Family | Source | Generate | Lock |
|---|---|---|---|
| Properties | `props/drawgui.props.toml` | `python3 tools/gen_props.py` | `python3 tools/prop_lock.py --write` → `props/prop_ids.lock` |
| Shortcuts/actions | `input/shortcuts.toml` | `python3 tools/gen_shortcuts.py` | `python3 tools/shortcut_lock.py --write` → `input/action_ids.lock` |
| C ABI | `abi/drawgui.def.toml` | built by `cmake/GenerateAbi.cmake` (`tools/gen_abi.py`) | `python3 tools/abi_lock.py --write` → `abi/drawgui_abi.lock` |

Rules: append at the end (new property ids from `meta.next_id`), never reuse or renumber ids, never hand-edit
generated files, and commit source + generated files + lock together. Adding a property also changes
`drawgui.h`.

If a lock check fails, fix the source TOML (restore the id/name/entry), not the lock. The only fix that
updates the lock is "appended but not recorded": run `--write`. Breaking a locked id is a MAJOR change.

## Where code goes

Behaviour lives in `src/app` (`dg::App` / `dg::Window`, one `components/*.cpp` per component). `src/abi` is a
thin shell (handles, `dg_value` conversion, error codes); `src/app` must not include `drawgui.h` (`app.no_c_abi`
test). Design: `doc/design.md`.
