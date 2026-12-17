## drawgui __TAG__

Bug fix only — no ABI change (stays 0.46). Linux x64 / Windows x64: shared library, CMake package, QuickJS host, examples, resource pack.

### 中文
- **修复：单行文字的自动高度 / 基线只按主字体计算**。字符落到回退字体（如 Noto CJK 显示中文）而该字体比主字体高时，字形的顶部和底部会被裁掉。现在自动高度和垂直居中的基线取主字体与该字符串实际用到的所有字体的最大 ascent / descent；不需要回退字体的文字不变。多行换行文字（SkParagraph）原本就取各字体最大值，未改动。
- 无 API / ABI 变化。副作用：同一个固定高度的按钮里，含回退字体字符的标签基线可能与纯拉丁标签相差 1–2 px。

### English
- **Fix: single-line auto height / baseline used the primary face only**. When glyphs fall back to another face (e.g. Noto CJK for Chinese) that is taller than the primary, their top and bottom were clipped. Auto height and the vertically centred baseline now take the max ascent / descent over the primary face and every face the string actually draws with; text that needs no fallback is unchanged. Wrapped multi-line text (SkParagraph) already used the per-face maximum and is untouched.
- No API / ABI change. Side effect: in a fixed-height button, a label with fallback-face glyphs may sit 1–2 px off a Latin-only label's baseline.
