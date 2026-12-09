# Text

[中文](text.zh-CN.md)

## Displaying text

```js
ui.text(root, { text: "你好, world 😀", font_size: 16, text_color: 0xffe0e0e0, wrap_text: true });
```

| Property | Notes |
|---|---|
| `text` (`dg_node_set_text`) | UTF-8 string |
| `text_color` | Fully transparent by default, must be set to be visible (widgets are colored by the theme) |
| `font_size` | Logical pixels; does not automatically grow the node box |
| `font_weight` | 100–900 |
| `font_family` | Family name or comma-separated candidate list (`system-ui`, `monospace` allowed); if none exists, one warning and the default family |
| `text_align` | `left`/`center`/`right` |
| `wrap_text` | Wrap by width (does not grow the node; height is still decided by layout, see [layout.md](layout.md)) |
| `text_overflow` / `word_break` | `ellipsis`; `break_all` |
| `padding_*` | Also moves the node's own text |

## Fonts

**Startup default.** An app that never calls `dg_app_add_font` still draws text: at the first `dg_window_create` the framework registers the OS default UI font as the default family (there is no "no font" state), and the OS default always stays available as the last fallback behind any family the app registers. `dg_app_add_font(app, directory, family)` stays supported and can be called several times; the first family that succeeds becomes the default (it replaces an implicitly registered OS default). An empty `directory` = the system font manager (fontconfig / DirectWrite / CoreText); a non-empty directory is the deterministic mode (tests/golden) and behaves exactly as before. `family` may be a comma list (`"Inter, Segoe UI"`): the first family that exists wins.

**`system-ui` policy** (also what an empty family, `sans-serif` and the default mean). The framework picks one family for the platform *and the user's system language*, so Latin and Han come from the same family where the OS has one:

| Platform | Language | Primary family (first that exists) |
|---|---|---|
| Windows | zh-Hans | Microsoft YaHei UI, Microsoft YaHei |
| Windows | zh-Hant | Microsoft JhengHei UI, Microsoft JhengHei |
| Windows | ja / ko | Yu Gothic UI, Meiryo UI / Malgun Gothic |
| Windows | other | Segoe UI |
| macOS | zh / ja / ko / other | PingFang SC·TC / Hiragino Sans / Apple SD Gothic Neo / the system UI font |
| Linux | any | fontconfig `sans-serif` (follows the locale) |

When the chosen face lacks the user's script (CJK locale, primary without Han / kana / hangul), the first family of the fallback table for that script that exists and covers it is used instead. A Latin-locale user keeps the Latin UI font (Segoe UI on Windows) and Chinese text falls back **per character** (Noto Sans CJK / Microsoft YaHei); if you want one family for mixed text, name it: `font-family: "Microsoft YaHei UI", "Segoe UI"`. The language comes from the user locale (`GetUserDefaultLocaleName` on Windows, `LC_ALL` / `LC_MESSAGES` / `LANG` elsewhere). `monospace` picks Cascadia Mono / Consolas / Menlo / DejaVu Sans Mono ….

**Missing families warn, then fall back.** A family that does not exist is never silent: `dg_app_add_font` still returns `DG_ERR_INVALID_ARGUMENT` (`dg_last_error()` lists what the machine offers), and both it and a node `font_family` / stylesheet `font-family` / font token naming no installed family print **one** line per name, `drawgui: font family "X" not found; using "Y"`, to stderr, then the default family chain is used and the app keeps working. In a candidate list the first existing family wins and the warning appears only if none exists. Silence it with `dg_app_set_font_warnings(app, 0)` or `DG_FONT_WARN=0`; read the collected lines with `dg_app_get_font_warnings`.

**Font tokens.** The theme tokens `font.family` and `font.family-mono` (strings, in theme.json `base`, so they switch with the theme and with `dg_app_apply_theme_pair`) are used from a stylesheet: `Label { font-family: var(--font-family); }` `.code { font-family: var(--font-family-mono); }`. Read one with `dg_app_get_token_string`. The builtin values are `system-ui` and a monospace candidate list; a theme or `dg_app_set_tokens` can set any candidate list.

**Bring your own fonts.** `dg_app_add_font_file(app, location, family)` registers a TrueType / OpenType / TTC file from a *location* (a pack-relative path such as `fonts/Brand.ttf` through mounted/embedded packs, else a file-system path; up to 64 MiB); `dg_app_add_font_data(app, bytes, len, family)` does the same from memory. `family` is the name it is registered under (empty = the font's own family). Afterwards the family is usable with `font_family` / `font-family` exactly like a system family, and it overrides an installed family of the same name; several files under one name become its regular / bold styles. A file that is missing (`DG_ERR_NOT_FOUND`) or not a font (`DG_ERR_INVALID_ARGUMENT`) returns an error and `dg_last_error()` says why. A theme pair may carry fonts: `theme.json` `"fonts": ["fonts/Brand.ttf"]` (paths relative to the pair directory) are registered when `dg_app_apply_theme_pair` runs. JS: `dg.dg_app_add_font_file` / `dg_app_add_font_data` through the `dg` module.

**Installed fonts and per-user fonts.** In system mode the OS manager enumerates them: fontconfig (Linux: `/usr/share/fonts`, `~/.local/share/fonts`, `~/.fonts` and the fontconfig configuration), CoreText (macOS: `/Library/Fonts`, `~/Library/Fonts`) and DirectWrite (Windows: system fonts; per-user fonts from Windows 10 1809). On Windows the per-user directory `%LOCALAPPDATA%\Microsoft\Windows\Fonts` is additionally scanned (once, lazily) when a requested family was not found any other way.

One family name covers CJK and other scripts and color emoji (automatic font fallback); Han glyphs can be selected by language tag. Chinese wraps correctly without spaces, and editing moves by whole grapheme clusters. Characters not covered by any font are drawn as a `.notdef` box.

## Edit fields

`text_field` (single line) and `text_area` (multi-line, soft wrap, built-in scrolling) share one editing core:

- Properties: `text`, `placeholder` (`dg_node_set_text`), `max_length` (grapheme clusters, 0 = unlimited; does not truncate existing text). Read: `dg_node_get_text` (two-call sizing). `dg_node_set_text` clears the selection, composition and undo history, and produces no event.
- Events: `text_changed` (user edit), `submit` (Enter in a single-line field), `blur`, `composition`.
- Keyboard: Ctrl+Left/Right move by word, Ctrl+Backspace/Delete delete a word; in text_area Enter inserts a newline, Up/Down keep the column, Home/End use visual lines, Ctrl+Home/End go to start/end, PageUp/PageDown page. Tab always moves focus.
- Mouse: double-click selects a word, triple-click selects all in a single-line field and a line in a multi-line one; drag to select.
- Undo/redo: Mod+Z, Mod+Shift+Z, Mod+Y, depth 100, consecutive typing merged; for the clipboard see [input.md](input.md).

## Input method (IME)

The composition preview is shown inline in the edit field with an underline, and the candidate window follows the caret; committing produces `text_changed`. `DG_EVENT_COMPOSITION` (`clicks` 1 = composing, 0 = ended) together with `dg_node_get_composition` reads the preview. While composing, all keys belong to the IME.

## Limits

- text_area relays out the whole text on every keystroke (O(n)), so long documents get slow; the undo snapshot is a full copy.
- A node has one font size/color/weight; there is no rich text, no RTL UI mirroring and no vertical text.
- Wrap text that changes every frame is fully relaid out every frame; measure before putting it in a hot path.

Example: `examples/05_text`.
