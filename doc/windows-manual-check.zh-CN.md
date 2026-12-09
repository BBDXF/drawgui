# Windows 手动验证清单（drawgui_platform + drawgui_qjs 示例）

[English](windows-manual-check.md)

CI 只能证明「能编译、单测通过」，看不到真实桌面上的 DPI、输入法、多显示器。
本清单用 `examples/08_platform`（`drawgui_platform.exe`，C）以及发布包里的 QuickJS 示例
（`drawgui_qjs.exe share\drawgui\examples\<名>\main.js`）覆盖这些项目，约 10 分钟。

## 获取程序

1. 打开 GitHub Actions 里对应的 CI 运行，下载 artifact **`drawgui-win-check-portable`**（内含 `drawgui-win-check.zip`）。
2. 解压到任意目录（zip 内有 `drawgui_platform.exe`、`SDL3.dll`，以及本文档）。
3. 双击或在 PowerShell 运行 `.\drawgui_platform.exe`。强制缩放：环境变量 `DRAWGUI_SCALE=1.5`。

若闪退，请在 PowerShell 里运行并复制输出。

## 清单

| # | 做什么 | 期望 | 回报 |
|---|--------|------|------|
| 1 HiDPI | 系统显示缩放分别试 100% / 150% / 200%（设置 → 显示），每次重启程序，看 `drawgui_platform` 第一行 | `HiDPI scale` 等于系统缩放；文字清晰不发虚；窗口物理大小随缩放变大，布局不变 | 每个缩放下截图 |
| 2 自绘标题栏 | 拖标题栏移动窗口；双击最大化/还原；点最小化/最大化/关闭 | 与系统窗口行为一致；关闭按钮悬停变红 | 异常现象 + 截图 |
| 3 多窗口 | 点 “New window”，关闭第二个窗口，再开 | 第二个窗口独立出现/关闭，主窗口不受影响 | 现象 |
| 4 剪贴板 | 点 Copy，在记事本里粘贴；在别处复制文字后点 Paste | 内容双向一致（含中文） | 现象 |
| 5 拖放 | 把文件从资源管理器拖进窗口 | `dropped:` 显示完整路径（含中文路径） | 现象 |
| 6 输入法 | 运行（发布包里）`drawgui_qjs.exe share\drawgui\examples\…`（仓库里 `examples/05_text/main.js`），点输入框，切到微软拼音，输入 `nihao` 并上屏 | 组合期间能看到拼音；候选窗出现在输入框/光标附近；上屏后文字正确 | 候选窗位置截图；输入法名称 |
| 7 字体 | 同一个窗口里看多行示例文本 | 中日韩、阿拉伯、emoji 都能显示（不是方框） | 显示为方框的字符 |
| 8 大数据 | 运行 `…\examples\04_data\main.js`，滚动 10 万行表格、点表头排序、输入过滤 | 滚动顺滑，排序/过滤即时 | 是否卡顿 |
| 9 无控制台 | 双击 `bin\drawgui_qjsw.exe` 运行脚本（或建一个带脚本路径的快捷方式），再从 cmd/PowerShell 运行 | 双击时没有黑色控制台窗口；从终端运行时错误 / `console.log` 仍在该终端输出；`drawgui_qjs.exe`（控制台版）通过管道仍有输出 | 是否闪现控制台 |
| 10 图标 | 在资源管理器（大图标）、运行时的任务栏、属性 > 详细信息中查看 `drawgui_qjs.exe` / `drawgui_qjsw.exe` | 各处都是 drawgui 图标（蓝底窗口网格）；版本号为当前发布版 | 通用图标或尺寸不对 |

## 回报格式

- Windows 版本（`winver`）、显卡、显示器数量与各自缩放。
- 每项：通过 / 不通过 + 现象 + 截图（Win+Shift+S）。
- 如果崩溃：运行命令及控制台输出。

## 窗口诊断

环境变量 `DRAWGUI_DEBUG_WINDOW=1` 会向 stderr 输出每个 SDL 窗口事件（附窗口大小、像素大小、像素密度、显示缩放、surface 大小与标志）、每次 present（图像/surface 大小、首个脏矩形）以及每次系统命中测试（逻辑坐标、换算后的设备像素、结果：0 普通、1 可拖动、2 及以上为缩放边缘）。用于对比真实合成器（如 WSLg）与 dummy 驱动的差异。
