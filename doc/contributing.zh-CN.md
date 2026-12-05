# 贡献指南

[English](contributing.md)

## 环境准备

```sh
git config core.hooksPath .githooks          # 拒绝作者/提交者身份不属于本项目的提交
pip install "clang-format==18.1.3"           # 精确的 PyPI 版本；CI 强制检查格式
clang-format --style=file -i <changed files>
```

系统构建依赖：`libfontconfig1-dev`（仅 Skia 链接时需要）。Skia 来自 `BBDXF/libskia2`，通过 `cmake/FetchSkia2.cmake` 获取。

## 构建与测试

```sh
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Debug
cmake --build build
ctest --test-dir build --output-on-failure
```

测试规则（见 `AGENTS.md`）：
- 只通过公开的 C ABI / JS API 测试行为；绝不测试内部类或私有状态。
- 不写死数量或像素精确值；检查范围、符号、前后关系。
- 重构时删除过时的测试，而不是移植；之后再补几个新的。
- 两层：冒烟测试（每个模块几个用例，几秒钟）每次提交都跑并作为 CI 门禁；golden / scenes / bench 是手动或发布前运行。
- 只运行你改动的模块的测试；完整测试集和 CI 在最后跑一次。
- 测试文件保持小（约 10–20 个用例，< 500 行）。

可选：在单独的构建目录里用 sanitizer（`-DDG_SANITIZE=ON`，Debug，然后 `ctest`）；`clang-tidy` 只在本地使用（不是 CI 门禁）。在 WSL 上设 `GALLIUM_DRIVER=d3d12` 以使用 GPU；否则 Mesa 会静默回落到 llvmpipe。

## 生成表（唯一真源，仅追加）

| 类别 | 源 | 生成 | 锁 |
|---|---|---|---|
| 属性 | `props/drawgui.props.toml` | `python3 tools/gen_props.py` | `python3 tools/prop_lock.py --write` → `props/prop_ids.lock` |
| 快捷键/action | `input/shortcuts.toml` | `python3 tools/gen_shortcuts.py` | `python3 tools/shortcut_lock.py --write` → `input/action_ids.lock` |
| C ABI | `abi/drawgui.def.toml` | 由 `cmake/GenerateAbi.cmake` 构建（`tools/gen_abi.py`） | `python3 tools/abi_lock.py --write` → `abi/drawgui_abi.lock` |

规则：在末尾追加（新属性 id 取自 `meta.next_id`），绝不复用或重新编号 id，绝不手改生成文件，源文件 + 生成文件 + 锁一起提交。新增属性也会改动 `drawgui.h`。

如果锁检查失败，应修复源 TOML（恢复 id/名字/条目），而不是改锁。唯一会更新锁的修复是“已追加但未记录”：运行 `--write`。破坏已锁定的 id 属于 MAJOR 变更。

## 代码放哪里

行为放在 `src/app`（`dg::App` / `dg::Window`，每个组件一个 `components/*.cpp`）。`src/abi` 是薄壳（句柄、`dg_value` 转换、错误码）；`src/app` 不得包含 `drawgui.h`（`app.no_c_abi` 测试）。设计见 `doc/design.zh-CN.md`。
