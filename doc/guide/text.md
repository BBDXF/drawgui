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
| `font_family` | Family name or comma-separated candidate list; falls back to the default family if none match |
| `text_align` | `left`/`center`/`right` |
| `wrap_text` | Wrap by width (does not grow the node; height is still decided by layout, see [layout.md](layout.md)) |
| `text_overflow` / `word_break` | `ellipsis`; `break_all` |
| `padding_*` | Also moves the node's own text |

## Fonts

`dg_app_add_font(app, directory, family)` must be called before the first `dg_window_create`; it can be called several times to register multiple families, and the first one that succeeds becomes the default font. An empty `directory` means use the system font manager (fontconfig / DirectWrite / CoreText), and an empty `family` or `"system-ui"` takes the system default UI font; a non-empty directory is deterministic mode (tests/golden).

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
