# Animation

[中文](animation.zh-CN.md)

Two ways, both advanced by the event pump (`dg_wait_events` wakes about every 16 ms while animations are running, and sits idle using no CPU otherwise).

## Explicit animation

```c
dg_value to = { .size = sizeof to, .type = DG_VALUE_FLOAT, .number = 300 };
int32_t id = dg_node_animate(node, DG_PROP_WIDTH, NULL /* from = current value */, &to, 250, DG_CURVE_EASE_OUT);
```

- Returns an animation id (> 0); when it ends, `DG_EVENT_ANIMATION_FINISHED` (`node`, `x` = id). Cancel with `dg_animation_cancel(window, id)` (stops at the current value, produces no event).
- Curves: `DG_CURVE_LINEAR`, `EASE_IN`, `EASE_OUT`, `EASE_IN_OUT`.

## Implicit transitions

After `dg_node_set_transition(node, prop, duration_ms, curve)`, every `dg_node_set_prop` on that property interpolates from the current (or in-flight) value to the new one; `duration_ms = 0` removes it. Implicit transitions produce no end event.

## Animatable properties

Only 9 properties can read back their current value: `background_color`, `border_color`, `text_color`, `image_tint`, `opacity`, `left`, `top`, `width`, `height`. All other properties jump straight to the target (`dg_node_animate` with `from = NULL` returns `DG_ERR_UNSUPPORTED`, and transitions jump silently).

## Reduced motion

`dg_app_set_reduced_motion(app, 1)`: the duration of animations and transitions in all windows (including ones created later) is treated as 0, so the final value is reached on the next poll.

## Known issue

If the theme is switched on a property that is currently animating, the theme value is visible for only one frame and is then overwritten by the animation track.

Examples: `examples/03_gallery`, `examples/06_popups`.
