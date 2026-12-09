# Windows Manual Check List (drawgui_platform + drawgui_qjs examples)

[中文](windows-manual-check.zh-CN.md)

CI can only prove "it compiles and unit tests pass"; it cannot see DPI, input methods or multiple monitors on a real desktop.
This checklist uses `examples/08_platform` (`drawgui_platform.exe`, C) and the QuickJS examples in the release package
(`drawgui_qjs.exe share\drawgui\examples\<name>\main.js`) to cover those items, in about 10 minutes.

## Getting the program

1. Open the corresponding CI run in GitHub Actions and download the artifact **`drawgui-win-check-portable`** (containing `drawgui-win-check.zip`).
2. Extract to any directory (the zip contains `drawgui_platform.exe`, `SDL3.dll`, and this document).
3. Double-click, or run `.\drawgui_platform.exe` in PowerShell. To force a scale: environment variable `DRAWGUI_SCALE=1.5`.

If it crashes immediately, run it in PowerShell and copy the output.

## Checklist

| # | What to do | Expected | Report |
|---|--------|------|------|
| 1 HiDPI | Try system display scaling at 100% / 150% / 200% (Settings → Display), restart the program each time, and look at the first line of `drawgui_platform` | `HiDPI scale` equals the system scale; text is crisp, not blurry; the physical window size grows with the scale, layout unchanged | A screenshot at each scale |
| 2 Custom title bar | Drag the title bar to move the window; double-click to maximize/restore; click minimize/maximize/close | Behaves like a system window; the close button turns red on hover | Anomalies + screenshot |
| 3 Multiple windows | Click “New window”, close the second window, open again | The second window appears/closes independently, the main window is unaffected | Observations |
| 4 Clipboard | Click Copy and paste in Notepad; copy text elsewhere and click Paste | Content matches both ways (including Chinese) | Observations |
| 5 Drag and drop | Drag a file from Explorer into the window | `dropped:` shows the full path (including paths with Chinese) | Observations |
| 6 Input method | Run (from the release package) `drawgui_qjs.exe share\drawgui\examples\…` (in the repo `examples/05_text/main.js`), click the input field, switch to Microsoft Pinyin, type `nihao` and commit | Pinyin is visible during composition; the candidate window appears near the field/caret; the text is correct after commit | Screenshot of the candidate window position; the IME name |
| 7 Fonts | Look at the multi-line sample text in one window | CJK, Arabic and emoji all display (not boxes) | Characters shown as boxes |
| 8 Big data | Run `…\examples\04_data\main.js`, scroll the 100,000-row table, click a header to sort, type a filter | Smooth scrolling; sort/filter are instant | Whether it stutters |
| 9 No console | Double-click `bin\drawgui_qjsw.exe` with a script (or a shortcut with the script path), then run it from cmd/PowerShell | No black console window on double-click; from a terminal errors / `console.log` still print there; `drawgui_qjs.exe` (console) still prints through pipes | Whether a console flashes |
| 10 Icon | Look at `drawgui_qjs.exe` / `drawgui_qjsw.exe` in Explorer (large icons), the taskbar while running, and Properties > Details | The drawgui icon (blue tile with a window grid) everywhere; the version shows the release | Generic icon or wrong size |

## Report format

- Windows version (`winver`), GPU, number of monitors and the scale of each.
- Per item: pass / fail + observation + screenshot (Win+Shift+S).
- If it crashes: the command run and the console output.

## Window diagnostics

`DRAWGUI_DEBUG_WINDOW=1` prints to stderr every SDL window event (with window size, size in pixels, pixel density, display scale, surface size and flags), every present (image/surface size, first dirty rect) and every OS hit-test query (logical point, converted device pixels, result: 0 normal, 1 draggable, 2+ resize edges). Use it to compare what a real compositor reports (e.g. WSLg) with the dummy driver.
