## drawgui __TAG__

ABI 0.47 (unchanged). Linux x64 / Windows x64: shared library, CMake package, QuickJS host, examples, resource pack.

### 中文
- **Linux 包兼容性**：Linux x64 包改为在 **Debian 12（glibc 2.36）** 上构建，SDL3 在 CI 中从固定版本源码编译（不再依赖构建机系统包），可运行于 Debian 12/13、Ubuntu 24.04+、Arch 等使用 glibc 的现代发行版（Ubuntu 22.04 的 glibc 2.35 不支持）。包本身仍不捆绑 SDL3，运行环境需要 libSDL3.so.0（可由下层应用自带）。
- ABI、C API、JS 绑定与 v0.6.6 相同；Windows 包不变。

### English
- **Linux package compatibility**: the Linux x64 package is now built on **Debian 12 (glibc 2.36)**; SDL3 is compiled from a pinned source release in CI instead of using the runner's system package. It runs on glibc-based modern distros such as Debian 12/13, Ubuntu 24.04+ and Arch (Ubuntu 22.04 with glibc 2.35 is not supported). The package still does not bundle SDL3; the runtime needs libSDL3.so.0 (an application on top may ship it).
- ABI, C API, JS bindings are unchanged from v0.6.6; the Windows package is unchanged.
