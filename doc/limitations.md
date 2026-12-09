# Limitations

[中文](limitations.zh-CN.md)

Three categories: **costly pitfalls**, **unimplemented gaps**, and **explicitly not done**. Do not report the third category as bugs.

## Costly pitfalls

- **Wrap text** relays out completely (O(n)) on every content or width change; text_area relays out the whole text on every keystroke, so long documents get slow. Static paragraphs are fine to use freely.
- **Integer tokens** (`radius`/`space`/`size`) always relayout when switched; color tokens do not.
- **Implicit transitions** cover only 9 properties (`background_color`, `border_color`, `text_color`, `image_tint`, `opacity`, `left`, `top`, `width`, `height`); other properties jump straight to the target. If the theme is switched on a property that is animating, the theme value is visible for only one frame.
- **The focus ring** fills the entire widget on widgets smaller than 8 px.
- **A scroll view is not itself focusable**: PageUp/PageDown/Home/End scroll the nearest scrollable ancestor of the focused node.
- **Popups are not repainted on theme switch**; each window has at most one menu root and one dialog at a time (a menu can stack above a dialog).
- **Nodes can only be moved within the same window** (`DG_ERR_ALREADY_ATTACHED`).
- **A container cannot turn back into a leaf**; `row_reverse`/`column_reverse`, `align: baseline`, `stretch` inside a wrap container, and negative margins are not implemented.
- **Images**: a reference-counted shared cache; every `dg_app_load_image*` must be paired with one `dg_app_release_image`; image ids are 16-bit (at most 65535 alive at once); SVG is treated as a trusted resource, does not show `<text>`, does not load external references, and `tint` suits only single-color icons; only PNG/JPEG/WebP are registered as bitmaps, and animated images take only the first frame; no nine-patch.
- **Uncovered characters** are drawn as a `.notdef` box; system font fallback (on by default) mitigates this.
- **Timer ids < 2^31**, held in an `int32_t x`; the 64-bit payload of `USER` events is split across `x`/`y`.
- **Focus events report only the new focus**; when focus lands on a node without a handle, `node` is NULL.
- **IME** composition-offset conversion has only been tested with synthesized events; for real-device verification see the recipe below.
- **Edit fields**: the undo snapshot is a full copy (depth 100); word segmentation uses simple rules, with no dictionary; Tab in text_area only moves focus and cannot insert `\t`; there is no rich text, one node has one font size/color/weight.

## Platforms

- Only Linux/SDL3 is fully verified; Windows has a manual checklist ([windows-manual-check.md](windows-manual-check.md)); macOS and mobile are not done.
- The SDL dummy driver does not support minimize/maximize/icon (`DG_ERR_UNSUPPORTED`) and has no cursor.
- BEGIN/POSITION of drag and drop depend on the window system; the dummy driver has no drag and drop apart from synthesized events.
- The native file dialog uses SDL3: on Linux xdg-desktop-portal or zenity is required, otherwise `FILE_DIALOG` reports an error; it cannot run headless (tests inject with `dg_debug_post_file_dialog_result`); closing the parent window does not cancel the dialog, and the result carries a NULL window.
- The clipboard is text only.
- Rendering is CPU rasterization and needs no GPU.

### IME real-device verification recipe (WSLg, manual)

1. Run `examples/05_text`, configure an fcitx5/ibus CJK input method, and set `SDL_IM_MODULE`/`GTK_IM_MODULE` as needed.
2. Focus an input field and type pinyin/kana: the preview should show inline with an underline, and the candidate window sits next to the caret (following it when text_area scrolls too).
3. Space/Enter commits (`text_changed`); Esc, clicking elsewhere or Tab cancels without committing.

## Test coverage

- Golden tests have only a few baselines (bare canvas primitives and a few scenes built through the ABI). There is no pixel-level regression for widget appearance, theme application or complex layout.
- Structurally not automatically testable: look and feel on a real monitor, real IME, system clipboard interop, minimize/icon on a window manager, real cursor shapes, real resize feel.

## Unimplemented / deferred

- Layout: percentages cover only the six size properties (padding/margin/gap not supported); RTL UI mirroring; vertical text.
- System tray: implemented (ABI 0.42) but only the unsupported path is tested; no icon-click event, see [doc/guide/tray.md](guide/tray.md).
- Properties: `transform`; backdrop (frosted-glass) blur; radial/sweep gradients; C ABI setter for shadow.
- Gesture arena, inertial scrolling/bounce.
- Menu features beyond submenus: menubar mnemonics.
- Cell editing, custom-draw nodes, an outward event callback mode (`dg_set_event_callback`) — events are always polled.
- Language bindings other than JS; mobile.

## Explicitly not done

- **Accessibility** (UIA/NSAccessibility/AT-SPI): only architectural hooks are left; the library itself does not provide it.
