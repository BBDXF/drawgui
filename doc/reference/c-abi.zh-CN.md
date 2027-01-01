# C ABI 参考

[English](c-abi.md)

权威来源：`abi/drawgui.def.toml`（唯一真源）。`include/drawgui/abi/drawgui.h`（纯 C 头）、`src/abi/drawgui_abi.generated.cpp`（每个函数同形状的 try/catch 边界）、`abi/drawgui.d.ts` 都由 `tools/gen_abi.py` 生成，手改会被 `tools/abi_lock.py --check` 拦下。每个函数、常量、结构体字段的详细语义写在 def.toml 的 `summary` 里，本页只给地图。

## 统一 API

所有控件（包括弹层）和自定义组件走同一套函数；没有按控件类型的函数。

| 函数 | 作用 |
|---|---|
| `dg_create(parent, kind, name, init, n)` | 在 live 父节点下创建组件；`kind = DG_COMPONENT_BY_NAME` 时按 `name` 解析 |
| `dg_node_set_prop` / `dg_node_set_text` | 写属性（标量 / 文字）；`dg_node_set_prop_state` 写某状态（hover/active/…）下的值 |
| `dg_node_get_prop` / `dg_node_get_prop_text` | 读属性 |
| `dg_call(node, DG_METHOD_*, args, n, &ret)` | 调方法 |
| `dg_on(node, DG_EVENT_*)` | 订阅事件（校验该 kind 是否声明）；事件从轮询队列取，没有回调 |
| `dg_set_items` / `dg_set_columns` / `dg_get_columns` | 条目文本 / 表格列 |
| `dg_set_provider` / `dg_set_provider_ex` | 按需提供行（`DG_PROVIDER_COUNT/KEY/TYPE/BIND/CELL`） |
| `dg_model_*` + `dg_model_attach` | 键控数据模型（增删改、批量、排序、过滤、选中按 key、绑定自定义单元格） |
| `dg_component_part(node, "row:3")` | 取内部部件节点 |
| `dg_component_info` / `_decl` / `_supports`、`dg_kind_by_name` / `_name`、`dg_prop_by_name` / `_name` / `_type`、`dg_method_*`、`dg_event_by_name` / `_name` | 自省 |
| `dg_register_component` / `dg_component_emit` | 注册自定义组件 / 发自己声明的事件 |
| `dg_popup_set_anchor` | 设弹层锚点 |
| `dg_app_set_tokens` | app 层 token 覆盖 |

属性 id 来自 `props/drawgui.props.toml`（`DG_PROP_*`，见 [properties.md](properties.zh-CN.md)）；组件级属性 id ≥ `DG_PROP_COMPONENT_BASE`（1024），自定义的 ≥ 2048。

## 句柄与结构体

- 四个不透明句柄：`dg_app_t`、`dg_window_t`、`dg_node_t`、`dg_theme_t`（另有 `dg_model_t`）。都是只分配一次的 `{index, generation}` 小包装，永不释放，失效后用它得到 `DG_ERR_INVALID_HANDLE`。
- 结构体首字段都是 `size`：调用方 `memset` 清零后设 `size = sizeof`，让以后追加字段时能识别短结构体。主要结构体：`dg_value`、`dg_prop_kv`、`dg_window_opts`、`dg_app_opts`、`dg_event`、`dg_theme_err`、`dg_gl_info`、`dg_component_def`（及 `dg_prop_decl`/`dg_method_decl`）、`dg_component_desc`。

### `dg_event`

按 `kind` 解释字段：`window`、`node`、`x`/`y`、`action_id`、`clicks`、`item`/`column`、`command`、`item_key`。`dg_poll_events` 总是按当前 `sizeof(dg_event)` 写入每个条目，传未初始化数组是安全的。通用组件事件（`CHANGE`、`ACTIVATE`、`SELECT`、`TOGGLE`、`OPEN`、`CLOSE`、`SORT`、`RESIZE`、`FOCUS`）的 `index`/`key`/`value` 约定见 def.toml 的 `event_kind`；无意义的字段为 -1 / 0。

事件分组：窗口（`WINDOW_*`、`CLOSE_REQUESTED`、`RENDERER_CHANGED`）、指针/焦点（`CLICK`、`CONTEXT_CLICK`、`DRAG`、`FOCUS_CHANGED`、`KEY`、`SCROLL`、`RESIZED`）、编辑（`TEXT_CHANGED`、`SUBMIT`、`BLUR`、`COMPOSITION`）、快捷键/循环（`ACTION`、`TIMER`、`USER`）、动画/异步（`ANIMATION_FINISHED`、`IMAGE_LOADED`、`FILE_DIALOG`、`DROP_*`）、组件（上面的通用事件）。

## 常量组

`node_type`、`component`、`value_type`、`event_kind`、`method`、`component_prop`、`placement`、`close_reason`、`provider_op`、`model_col`、`model_flag`、`length_unit`、`curve`、`pointer_button`、`pixel_format`、`window_state`、`window_flag`、`style_layer`、`node_state`、`image_load_flag`、`file_dialog_status`、`behavior`、`key`、`user_action`、`error`、`theme_err`、`gl_backend` / `gl_flavor` / `gl_origin`（0.47），以及每个枚举属性的取值 `DG_<PROP>_<VALUE>`。

错误码 `DG_ERR_*`：`OK`、`OOM`、`INTERNAL`、`INVALID_ARGUMENT`、`INVALID_HANDLE`、`UNKNOWN_ID`、`TYPE_MISMATCH`、`VALUE_OUT_OF_RANGE`、`NOT_APPLICABLE`、`UNSUPPORTED`、`ALREADY_ATTACHED`、`NO_WINDOW`、`NO_ACTIVE_THEME`、`NOT_FOUND`、`REENTRANT`。失败时 `dg_last_error()` 给出本线程最近一次失败的消息，有效期到下一次 drawgui 调用。

## 其它函数（按用途）

| 用途 | 函数 |
|---|---|
| 生命周期 | `dg_abi_version`、`dg_app_create`、`dg_app_destroy` |
| 字体 (0.45) | `dg_app_add_font`、`dg_app_add_font_file`、`dg_app_add_font_data`、`dg_app_get_font_warnings`、`dg_app_set_font_warnings`、`dg_app_get_token_string`（见[文本指南](../guide/text.zh-CN.md)） |
| 窗口 | `dg_window_create` / `_set_root` / `_set_title` / `_get_title` / `_set_size` / `_get_size` / `_set_position` / `_get_position` / `_get_scale` / `_minimize` / `_maximize` / `_restore` / `_set_fullscreen` / `_set_resizable` / `_set_min_size` / `_set_max_size` / `_set_icon` / `_get_state` / `_set_close_confirmation` / `_close` |
| 节点 | `dg_node_create`（仅用于窗口根）、`_insert_before`、`_remove`、`_get_rect`、`_get_checked`、`_get_text`、`_get_composition`、`_set_user_data` / `_get_user_data`、`_set_tooltip`、`_set_class` / `_add_class` / `_remove_class`、`_set_drag_events` / `_set_key_events` / `_set_resize_events` / `_set_behaviors` |
| 焦点/滚动 | `dg_node_focus`、`dg_window_get_focus`、`dg_window_clear_focus`、`dg_node_scroll_to`、`dg_node_get_scroll_offset` |
| 图片/图标 | `dg_node_set_image_data(_ex)` / `_set_image_file` / `_set_image_id` / `_set_icon` / `_set_item_icon`、`dg_app_load_image(_ex)` / `_load_image_file(_ex)` / `_load_icon` / `_retain_image` / `_release_image` / `_set_image_cache_limit` / `_set_command_icon` |
| GL 纹理 (0.47) | `dg_node_set_image_gl_texture`（把外部拥有的 GL 纹理借贴到 IMAGE/BOX 节点，无 CPU 侧拷贝；`DG_ERR_UNSUPPORTED` 表示"不是 GL - 回退 `dg_node_set_image_rgba`"，GL -> CPU 降级时节点变空白并排队 `DG_EVENT_RENDERER_CHANGED`）、`dg_window_gl_info`（窗口的后端 + GL flavor）、`dg_gl_get_proc_address`（不链接 GL 解析入口点；见 `examples/11_gl_texture`） |
| 标题栏 | `dg_titlebar_create` / `_slot` / `_set_title` / `_set_icon` |
| 快捷键 | `dg_node_scope_action`、`dg_shortcut_label`、`dg_app_add_shortcut`、`dg_window_add_shortcut`、`dg_app_remove_shortcut`、`dg_chord_label` |
| 事件循环 | `dg_wait_events`、`dg_poll_events`、`dg_timer_add` / `_cancel`、`dg_wake`、`dg_post_user_event`、`dg_event_get_text` |
| 动画 | `dg_node_animate`、`dg_node_set_transition`、`dg_animation_cancel`、`dg_app_set_reduced_motion` |
| 主题/样式 | `dg_theme_load_pack` / `_load_dir` / `_load_memory` / `_set_variant` / `_override`、`dg_app_set_theme`、`dg_app_set_tokens`、`dg_app_load_stylesheet` |
| 资源包 | `dg_res_mount_file` / `_memory` / `_dir`、`dg_res_unmount`、`dg_res_read`（见 [resource-packs.md](../resource-packs.zh-CN.md)） |
| 平台 | `dg_window_show_open_file_dialog` / `_folder_dialog` / `_save_file_dialog`、`dg_app_set_clipboard_text` / `_get_clipboard_text`、`dg_app_set_tooltip_delay`、`dg_app_tray_create` / `_set_tooltip` / `_set_menu` / `_destroy`（[托盘指南](../guide/tray.zh-CN.md)） |
| 诊断 | `dg_last_error`、`dg_dump_layout_tree` |
| 测试（`dg_debug_*`，非稳定面） | `warp_pointer`、`post_pointer_button(_ex)`、`post_key`、`post_text_input`、`post_text_field_key`、`post_wheel`、`capture_png(_len)`、`get_cursor`、`node_count`、`trigger_exception`、`post_file_dialog_result` |

线程规则：除 `dg_wake` / `dg_post_user_event` 外，所有函数只能在创建 app 的线程调用。

## 能力边界

- 没有事件回调（事件一律轮询）、没有自定义绘制节点；唯一的同步回调是 `dg_set_provider` 的提供者（UI 线程、布局/滚动期间调用，只能触碰给定的 `cell` 子树，否则 `DG_ERR_REENTRANT`）、自定义组件的 `create`/`set_prop`/`call`，以及 `dg_node_set_image_gl_texture` 的 `release`（恰好触发一次 - 纹理被替换、节点被移除或窗口 GL -> CPU 降级时）。
- 渐变/阴影/变换三个复杂属性的 setter 尚未导出；`transform` 本身未实现。
- 弹层、列表、表格等的内部原生节点类型（`DG_NODE_TYPE_LIST` 等）是内部的，`dg_node_create` 拒绝它们。

## 兼容机制

- 函数按 `(name, 归一化签名)` 锁定，只能新增；结构体按有序字段列表锁定，只能在末尾追加；常量按 `(name, value)` 锁定；不透明类型按名字锁定。全部由 `tools/abi_lock.py` 对 `abi/drawgui_abi.lock` 机械校验。
- 版本号 `DG_ABI_VERSION_MAJOR/MINOR` 来自 def.toml 的 `[meta]`，MINOR 的逐项变更记录在 def.toml 注释和 git 历史里，不在这里重复。

## 相关文档

- 属性语义：[properties.md](properties.zh-CN.md)
- 设计与约定：`doc/design.zh-CN.md`
- 主题包加载：`include/drawgui/theme/theme_package.h` 的注释
