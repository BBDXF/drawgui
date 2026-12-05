# 核心概念

[English](concepts.md)

几个不符合常规 GUI 框架直觉的设计。

## 1. 没有 widget 树，只有节点

引擎只有一棵节点树（渲染树 + 布局树），控件是「节点 + 挂在节点上的控件状态」的组合；一个按钮不是独立的类。组件层（`dg_create` 的 kind）把「建节点、加默认样式、组合内部部件、处理输入」打包起来，内部部件可以用 `dg_component_part` 取到，也可以用样式表按部件名（`.label`、`.icon`、`.thumb`……）定制。设计细节见 `doc/design.zh-CN.md`。

## 2. 属性是数字

节点的视觉/布局属性通过一个 id（`DG_PROP_*`）寻址：`dg_node_set_prop(node, id, &value)`。id 来自 `props/drawgui.props.toml`，由 `props/prop_ids.lock` 钉死：发布后永不挪作他用，只追加。复杂类型（渐变、阴影、图片、变换）不走标量通道。见 [reference/properties.md](reference/properties.zh-CN.md)。

## 3. 一套 API，轮询事件

创建、属性、方法、事件对所有组件一致，组件声明自己支持的子集，未声明的一律 `DG_ERR_UNSUPPORTED`。事件不通过回调，而是进入队列，应用 `dg_wait_events` / `dg_poll_events`；唯一的同步回调是数据提供者（`dg_set_provider`），因为行内容必须在这一帧绘制前绑定好。

## 4. 局部重绘

引擎跟踪脏区，只重新光栅化脏矩形；矩形数有上限（默认 8），超过就合并成更大的一块——「只改了一个像素却重绘半屏」是设计行为。

## 5. 布局每帧最多一次

滚动、拖滑块、打字、列表回收、颜色 token 切换、焦点变化都不触发布局。例外：整数 token（`radius`/`space`/`size`）切换会影响盒子尺寸，必然重排。

## 6. 整数设备像素

布局用整型设备像素，使脏矩形边界精确，不会因为浮点误差产生一像素缝隙。百分比按 `floor` 取整。非整数缩放要在进入布局之前折算。

## 7. 删除是整棵子树

`dg_node_remove` 清理整棵子树的全部状态（控件、主题绑定、焦点、动画、快捷键作用域、交互状态），其所有后代句柄一并失效。句柄从不释放，失效后只会得到 `DG_ERR_INVALID_HANDLE`。

## 下一步

- 一步步上手：[getting-started.md](getting-started.zh-CN.md)
- 各主题的用法：[guide/](guide/)
- 约定与设计：[design.md](design.zh-CN.md)、[contracts.md](contracts.zh-CN.md)
- 完整清单：[reference/](reference/)；已知缺口：[limitations.md](limitations.zh-CN.md)
