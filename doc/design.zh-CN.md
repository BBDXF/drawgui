# drawgui 设计

[English](design.md)

只描述当前架构。API 参考见 `doc/reference/`；指南在 `doc/guide/`。C ABI 的唯一真源是 `abi/drawgui.def.toml`（生成头文件、锁、`.d.ts`、QuickJS 绑定）；属性在 `props/drawgui.props.toml`。

## 1. 目标与硬约束

- 跨平台的保留模式 UI 工具包：C++20 核心，Skia（libskia2）渲染，**扁平 C ABI**（`dg_*`），以及生成的 QuickJS 绑定（`drawgui.js`）用于脚本。
- 继承自 stonegui 的约束：每个生成表（属性、快捷键、ABI）只有一个真源，id 锁定为仅追加；属性没有逐节点哈希表；异常不跨 ABI；边界处只用 UTF-8；id 永不复用；CI 门禁是冒烟测试（见 `doc/contributing.zh-CN.md`）。
- CPU 光栅是测试基础设施（golden 图像），不是给用户的回退；GPU 后端按平台选择。
- 平台相关内容（窗口、输入、剪贴板、IME、DPI）放在平台层之后；一个进程可以拥有多个窗口（`dg_app` 拥有 N 个 `dg_window`，各有自己的树、弹层和事件队列）。

## 2. 架构

```
app / JS  ──►  C ABI (src/abi: handles, dg_value, errors)
                 │
              runtime (src/app: dg::App / dg::Window, components/*.cpp, behaviours, default stylesheet)
                 │
   style engine (src/style) · layout (src/layout) · render tree + paint (src/render) · input/focus
                 │
              platform (window, events, IME) + graphics (Skia)
```

- `src/abi` 是薄壳：句柄 arena + 校验、`dg_value` ↔ `dg::PropValue`、`dg::Event` ↔ `dg_event`、`dg::Status` ↔ `DG_ERR_*`。行为属于 `src/app`。`src/app` 绝不包含 `drawgui.h`（`app.no_c_abi` 测试）。
- 渲染按需进行：事件或动画标记损坏区域；事件泵依次执行样式刷新 → 布局 → 绘制 → 呈现。失效有三个递进的级别（绘制、布局、重新样式）。属性存放在紧凑的逐节点数组里，而不是哈希表。
- 线程：所有调用都在 UI 线程；`dg_wake` 是唯一的跨线程入口。
- ABI 异常绝不跨越边界；失败返回负的 `DG_ERR_*` 并附 `dg_last_error()` 文本。句柄带有 generation；失效句柄得到 `DG_ERR_INVALID_HANDLE`。

## 3. 组件模型与统一 API

### 3.1 分层
1. **原语**：box、text、image、icon、scroll、lazy、text_field、text_area。
2. **内置组件**：组合原语 + 行为 + 默认样式表的 C++ 类（button、checkbox、radio、switch、slider、progress、dropdown、tabs、menu/menubar、popup、tooltip、dialog、list、table、tree、grid、titlebar、splitter）。内置组件可以互相实例化（Dropdown → popup → list）。
3. **接口**：一套统一 API；没有按类型的函数。

行为（pressable、toggle、selectable、draggable、focusable、text-editable、scrollable、popup-anchor）挂在节点上，提供状态位（`:hover :active :focus :checked :selected :disabled`）并发出事件；它们从不绘制。外观来自样式表。

### 3.2 API
```c
dg_node dg_create(dg_node parent, int kind, const char* name, const dg_prop_kv* init, int n);
int dg_set_prop(dg_node, int prop, dg_value v);     // tagged int/float/bool/str/color/ptr
int dg_get_prop(dg_node, int prop, dg_value* out);
int dg_call(dg_node, int method, const dg_value* args, int n, dg_value* ret);
int dg_on(dg_node, int event_kind, cb, ud);          // or the polled event queue
int dg_set_provider(dg_node, const dg_provider*);    // data providers
int dg_model_attach(...) / dg_set_items / dg_set_columns  // models, see §6
int dg_component_info(int kind, dg_component_desc* out); // name, props[], events[], methods[], parts[]
int dg_register_component(const dg_component_def*, int* out_kind);
```
- kind 用枚举或注册名寻址（`kind == DG_COMPONENT_BY_NAME` 时按 `name` 查找；内置组件以同样方式注册）。应用组件的 id ≥ `DG_COMPONENT_USER_BASE`。
- 方法使用全局 id（`FOCUS, SCROLL_TO, OPEN, CLOSE, TOGGLE, SELECT, CLEAR, REFRESH, SORT_BY, EXPAND, COLLAPSE, ADD_ITEM, REMOVE_ITEM, GET_VALUE`）；不支持则 `DG_ERR_UNSUPPORTED`。`dg_call` 不给每个组件增加任何函数，并且可通过 `component_info` 自省。
- 属性有全局 id；每个组件声明一个子集。通用：ID、CLASS、NAME、TEXT、VALUE、CHECKED、DISABLED、VISIBLE、TOOLTIP，加上布局/样式属性。集合类增加 ITEMS、COUNT、SELECTED、SORT_*、EXPANDED_KEYS；覆盖层增加 OPEN、PLACEMENT、OFFSET、ANCHOR、MODAL、DISMISS。
- 事件共用一个结构（`node, kind, key, index, prop, value, x, y, mods`）。种类：CHANGE、ACTIVATE、SELECT、TOGGLE、OPEN、CLOSE（带原因）、SORT、RESIZE、SCROLL、FOCUS、BLUR、原始指针/键盘。
- 部件（`.thumb`、`.row`、`.cell`……）是每个组件通过 `component_info` 记录的样式挂点。
- JS：`ui.create("table", {...})` / `ui.table(...)`，由同一份注册表生成。
- 懒加载行：行根的 `DG_EVENT_ROW_RELEASED` 让 JS 丢弃逐行状态；回收的槽位得到新的句柄 generation。

## 4. 样式层

叠加在现有属性存储（`DG_PROP_*`）之上的 CSS 子集；存储和布局不变。样式表解析选择器并把计算值写入属性存储；节点自己设置的值（`dg_set_prop`）是**内联**的，优先级最高。

- **选择器**：类型、`.class`、`#name`、后代、子代、逗号列表。最多一个结尾伪类（`:hover :active :focus :checked :selected :disabled`），它只选中**目标节点自己的状态槽**。复合伪类和祖先上的伪类是解析错误；要给选中行的单元格设样式，请写 `.cell:selected`（状态向下传播到行的后代）。
- **稀疏状态槽**：每个 (node, prop) 按状态持有槽；状态变化时重新挑选槽，没有规则匹配的则不选。优先级：`disabled > active > hover > focus > focus-visible > selected > checked > normal`；未设置则回落到 normal。只有 class/name/sheet/theme 变化才会重新匹配规则。调用方给的颜色，其 hover/press 色调由 token `size.hover-lighten` / `size.press-darken` 推导。
- 每个槽的**层叠**：先看层（default < theme < app），再看特异性，再看源顺序；内联优先于样式表。层：`dg_app_load_stylesheet(app, css, DG_STYLE_LAYER_*)`。
- **警告**：未知属性/选择器和解析错误通过样式警告处理器上报（行号 + 消息），而不是静默忽略；该规则被跳过。
- 继承：仅文本属性（`color`、`font-*`、`text-align`、`line-height`）。
- `var(--color-primary)` = token `color.primary`（第一个短横线 → 点），主题变化时实时重新解析。
- 属性：background、color、border(-color/-width)、border-radius、padding、margin、gap、font-*、opacity、box-shadow、width/height/min/max、flex-*、align/justify、text-align、cursor、display:none、transform、`transition:`。不支持：`@media`、`calc()`、属性选择器、`!important`、`::before/::after`。
- 开销（Release，5k 节点，229 条规则）：hover 重新样式 ≈ 1 µs/次转换；完整重新样式 ≈ 3.4 ms；主题切换 ≈ 5 ms。`flush()` 在每次事件泵里布局之前运行一次。

### 主题
- 主题**只有 token**（JSON：`schema_version`、`base`、`variants.light/dark`；颜色、尺寸、字体、圆角、时长）。控件外观存在于默认样式表并引用 token；主题绝不携带规则。schema 是契约；值是数据（token 名仅追加）。
- 层级：default < theme < app。`dg_app_set_theme` 替换主题并重新解析所有窗口；`dg_app_set_tokens(app, json, len)` 把 token 文档合并到当前主题之上，跨 `set_theme` 保留，可累加，并触发重绘。主题包从目录或内存加载，通过再次加载并调用 `dg_app_set_theme` 热重载。token 颜色允许带 alpha；可以跟随系统深色/浅色。

## 5. 布局、文本与溢出

- 自有布局引擎（不是 Yoga/Taffy）：约束向下，尺寸向上，父节点定位。模式：stack（绝对）、flex（row/column、grow/shrink/basis、wrap、gap、align/justify）和 wrap。无界约束会以点名节点的错误诊断，而不是静默夹取。单位是按 DPI 缩放的逻辑 px。
- 尺寸为 `auto` / px / 百分比 / flex。被测量的（文本）子节点按顺序解析：固有测量，然后来自紧约束的 flex/百分比分配，然后 `min_*/max_*` 夹取；测量只适用于 `auto` 轴。
- auto 宽度 = max-content + padding（折行文本受可用空间限制，除非 `max_width` 强制，否则不会比最长单词更窄）；auto 高度 = 在最终宽度下排版的文本。
- 溢出：`kClip` 把绘制、命中测试和损坏区域裁剪到节点的边框盒。滚动视图设置逐轴的 `overflow_x/y`（`hidden|auto|scroll`）；滚动轴按无界布局。
- 文本默认值：button、tab、菜单项、dropdown 字段、表格单元格、列表行里的单行文本默认 `text-overflow: ellipsis`（应用可用 `clip`）；悬停在被省略的节点上时，除非它自己有 tooltip，否则以 tooltip 显示完整文字。不折行的溢出从左边缘开始并被裁剪。CJK 在字符之间断行并遵循 kinsoku；可用 `word-break: break-all`。
- 文本只用 UTF-8；ABI 处的索引是字节偏移；无效 UTF-8 会被替换。显示文字开销很小（Skia paragraph）；编辑仅限 text_field/text_area。
- 绘制缓存：默认每个子树直接绘制或用 SkPicture（速度与位图相当，内存约少 100 倍）；位图层只用于小的静态（@1x 下 ≤ ~2 MB）或昂贵的（模糊/阴影/滤镜/opacity 组）子树。`cache: auto|none|bitmap` 是提示。

## 6. 集合

- 一个**懒容器**支撑 LIST、TABLE、TREE 和 GRID：`count`、稳定的 `key(i)`、来自同步提供者（或内置模型/`ITEMS`）的 `bind(i, col, cell)`。只实例化可见窗口加边距；节点回收；可变高度用估计 + 测量加前缀和；滚动以 key 为锚。触碰其行之外节点的提供者会被拒绝；重入调用返回 `DG_ERR_REENTRANT`。提供者避免在快速滚动时出现过期（未绑定）的帧。
- 模型：`dg_set_items`（`key<TAB>text` 行）、`dg_model_attach`（平铺或树）、`dg_set_columns`。模型可以自己排序（`SORT_BY`）。
- **选择**：LIST 和 TABLE 支持单选或多选（ctrl/shift 范围）。对集合而言，`SELECTED` 是**行下标**（可设置，对带 key 的列表在插入/删除/移动后保持）；dropdown/tabs 按 key 选择。`SELECT` 事件带 index 和 key。
- **排序**：`dg_call(table, SORT_BY, column, ascending)`；`sort_by(-1)` 清除排序（恢复模型顺序）。点击表头排序；并排入一个 SORT 事件。
- Table = scroll(h) + 粘性表头 + 带可调列宽的懒加载表体（`RESIZE`、`SET_COLUMN_WIDTH`）。Tree = 带缩进/chevron 的扁平化懒列表，`EXPAND/COLLAPSE`。
- 行状态：行根及其后代带有 `:hover`、`:selected`、`:focus` 位；应用在 bind 回调里设置 class。焦点：容器是 Tab 停靠点，方向键移动行，Enter/Space 激活；行内的控件只能用鼠标。
- 列表/表格上提供 `scroll_to`、`scroll_to_row(row, align)`、可见范围和滚动偏移。

## 7. 滚动

- 滚动视图（`SCROLL_VIEW`、list、table 表体）裁剪一个内容节点；滚轮、拖动和键盘滚动它。轴：垂直、水平或 `DG_SCROLL_AXIS_BOTH`；逐轴的 `overflow_x/y`。
- 滚动条是**覆盖层**部件，由 `.scrollbar` / `.thumb` 规则设样式；不占布局槽。
- 惯性/动画滚动在 C++ 中运行；宿主只声明。

## 8. 弹层

- `POPUP` 是窗口覆盖层上的一个列 box，脱离文档流，只在打开时显示。定位先翻转再平移以适配，每次 wait 重新计算；`dg_popup_set_anchor`；`OFFSET`。
- `MODAL` 增加一个变暗的背景（`.backdrop`），阻挡输入并困住 Tab 焦点；`DISMISS`（默认开）在外部按下或 Escape 时关闭（导致关闭的那次按下被吞掉）。焦点移到内部第一个可聚焦项，关闭时恢复。从另一个弹层内部打开的弹层是其子级，随之关闭（`DG_CLOSE_PARENT`）；后开的在先开的之上。
- Dropdown、menu（嵌套层级）、menubar、tooltip（非模态、延迟、由 `DG_PROP_TOOLTIP` 显示）和 dialog（模态，title/body/buttons）都建立在弹层之上。弹层根收缩以适配内容，受窗口限制（tooltip 320 px、menu 50% 宽、dialog 560 px × 90%）。
- 事件 OPEN / CLOSE（原因：escape、outside、parent……）。

## 9. 输入、焦点、无障碍

- 快捷键绑定到 **action**（`input/shortcuts.toml`，id 仅追加），而不是按键；路由顺序：弹层、焦点节点/行为、窗口快捷键、应用。
- 每个窗口一个 Tab 序；焦点环绘制在焦点节点上；节点上有无障碍挂点（role/name），供以后的平台桥接。
- 图片使用统一的 `ImageSource` 抽象（光栅、SVG、emoji），异步解码不改变布局；窗口级透明和 `opacity`（组 vs. 逐颜色 alpha）是不同的概念。
- 平台集成分层（核心、通过查询获得的可选服务、逃生口原生句柄）。

## 10. 推迟项

- **Table 单个双轴滚动节点（R13）**：推迟；当前的嵌套滚动（水平滚动包着带粘性表头的垂直懒表体）够用。
- 文本项的 flex `min-width: auto` = min-content（被测量的子节点只受传入约束夹取；`min-width: 0` 无法区分）。
- Button 标签自动尺寸（按钮保持默认尺寸；应用设置的尺寸优先）。
- 非模态弹层的 Tab 陷阱（只有模态弹层困住 Tab）。
- macOS CoreText 文本路径未编译。
- TREE/GRID 多选（仅 LIST 和 TABLE）。

**事件规则：** 程序化调用和属性写入（`sort_by`、`select`、`selected`、`expand`/`collapse` 等）不触发事件；只有用户输入才触发事件。
