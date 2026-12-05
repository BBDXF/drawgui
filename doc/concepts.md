# Core Concepts

[中文](concepts.zh-CN.md)

A few designs that go against the intuition of conventional GUI frameworks.

## 1. No widget tree, only nodes

The engine has a single node tree (render tree + layout tree); a widget is the combination of "a node + widget state attached to the node", and a button is not a standalone class. The component layer (the kind of `dg_create`) packages "build the node, add default styles, compose internal parts, handle input"; internal parts can be obtained with `dg_component_part`, or customized by part name in a stylesheet (`.label`, `.icon`, `.thumb`…). For design details see `doc/design.md`.

## 2. Properties are numbers

A node's visual/layout properties are addressed by an id (`DG_PROP_*`): `dg_node_set_prop(node, id, &value)`. Ids come from `props/drawgui.props.toml` and are pinned by `props/prop_ids.lock`: once released they are never repurposed, only appended. Complex types (gradient, shadow, image, transform) do not go through the scalar channel. See [reference/properties.md](reference/properties.md).

## 3. One API, polled events

Creation, properties, methods and events are uniform across all components; a component declares the subset it supports, and anything undeclared is always `DG_ERR_UNSUPPORTED`. Events do not use callbacks; they enter a queue that the app drains with `dg_wait_events` / `dg_poll_events`. The only synchronous callback is the data provider (`dg_set_provider`), because row content must be bound before this frame is drawn.

## 4. Partial repaint

The engine tracks dirty regions and re-rasterizes only the dirty rectangles; the number of rectangles is capped (default 8), and beyond that they are merged into a bigger one — "changed one pixel but repainted half the screen" is by design.

## 5. Layout at most once per frame

Scrolling, dragging a slider, typing, list recycling, color token switches and focus changes never trigger layout. Exception: switching integer tokens (`radius`/`space`/`size`) affects box sizes and necessarily relayouts.

## 6. Integer device pixels

Layout uses integer device pixels, so dirty-rectangle boundaries are exact and floating-point error never produces a one-pixel gap. Percentages are rounded with `floor`. Non-integer scaling must be converted before entering layout.

## 7. Removal is a whole subtree

`dg_node_remove` cleans up all state of the whole subtree (widgets, theme bindings, focus, animations, shortcut scopes, interaction state), and the handles of all its descendants become stale together. Handles are never freed; once stale you only get `DG_ERR_INVALID_HANDLE`.

## Next steps

- Step-by-step start: [getting-started.md](getting-started.md)
- Usage by topic: [guide/](guide/)
- Conventions and design: [design.md](design.md), [contracts.md](contracts.md)
- Full lists: [reference/](reference/); known gaps: [limitations.md](limitations.md)
