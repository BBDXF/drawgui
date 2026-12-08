# 动画

[English](animation.md)

两种方式，都由事件泵推进（`dg_wait_events` 在有动画时约每 16 ms 醒一次，没有时空闲不占 CPU）。

## 显式动画

```c
dg_value to = { .size = sizeof to, .type = DG_VALUE_FLOAT, .number = 300 };
int32_t id = dg_node_animate(node, DG_PROP_WIDTH, NULL /* from = 当前值 */, &to, 250, DG_CURVE_EASE_OUT);
```

- 返回动画 id（> 0）；结束时 `DG_EVENT_ANIMATION_FINISHED`（`node`、`x` = id）。取消用 `dg_animation_cancel(window, id)`（停在当前值，不产生事件）。
- 曲线：`DG_CURVE_LINEAR`、`EASE_IN`、`EASE_OUT`、`EASE_IN_OUT`。

## 隐式过渡

`dg_node_set_transition(node, prop, duration_ms, curve)` 之后，对该属性的每次 `dg_node_set_prop` 都从当前（或飞行中）的值插值到新值；`duration_ms = 0` 删除。隐式过渡不产生结束事件。

## 可动画的属性

只有 9 个属性能读回当前值：`background_color`、`border_color`、`text_color`、`image_tint`、`opacity`、`left`、`top`、`width`、`height`。其它属性直接跳到目标值（`dg_node_animate` 对 `from = NULL` 返回 `DG_ERR_UNSUPPORTED`，过渡则静默跳变）。

## 减少动态效果

`dg_app_set_reduced_motion(app, 1)`：所有窗口（含以后创建的）的动画和过渡时长视为 0，下一次轮询即到终值。

## 已知问题

对同一个正在动画的属性切换主题，主题值只在一帧内可见，随后被动画轨迹覆盖。

示例：`examples/03_gallery`、`examples/06_popups`。
