# 主题与样式

[English](theming.md)

## Token

主题是一张 token → 值的表，分三类：颜色（有 light / dark 两个 variant）、整数和字符串（后两者与 variant 无关，写在 `base`）。字符串 token（`font.family`、`font.family-mono`，ABI 0.45）是字体族列表，在样式表里写 `font-family: var(--font-family)`；它们随主题切换，用 `dg_app_get_token_string` 读取。完整清单（颜色 `color.surface`、`color.primary`、`color.focus-ring`、`color.disabled`、`color.scrollbar-*`、`color.scrim`……；尺寸/圆角/间距 `size.control-height`、`radius.control`、`space.md`……）见 [theme-tokens.generated.md](../reference/theme-tokens.generated.md)。token id 追加式、永不复用，`DG_TOKEN_*` 常量可以硬编码。

控件的颜色、尺寸、圆角都取自 token；你写在节点上的属性总是优先于主题。节点属性也可以绑定 token：`dg_value` 的类型用 `DG_VALUE_TOKEN`（`bits` = token id），随主题切换自动更新。

内置主题是 Fluent 2（浅/深）。预设 `fluent2`、`material3`、`ant`、`shadcn` 在发布包的 `share/drawgui/themes/<name>/theme.json`，也可从资源包加载。

### 语义色与半透明

除 `color.primary` 外，主题还定义四组状态色 `success`、`warning`、`danger`、`info`，每组有 `color.<x>`（实色）、`color.on-<x>`（实色上的文字）、`color.<x>-hover`、`color.<x>-pressed`、`color.<x>-subtle`（半透明淡底，用于徽标 / 提示条 / 行背景）。`color.primary-subtle` / `color.on-primary-subtle` 是主色的淡底（如"正在播放"行）；`color.surface-raised` / `color.surface-overlay` 是抬高的表面（卡片；弹层，略带透明）。已有的 `color.scrim`、`color.hover`、`color.pressed`、`color.selected` 仍分别是模态遮罩和中性状态色。

颜色值写 `#RRGGBB` 或 `#RRGGBBAA`；带 alpha 的颜色会叠加合成在下层之上。内置 Button 支持类名 `success` / `warning` / `danger` / `info`（`dg_node_set_class(btn, "danger")`）。应用在自己的样式表里引用 token：

```css
.playing { background: var(--color-primary-subtle); color: var(--color-on-primary-subtle); }
.badge-error { background: var(--color-danger-subtle); color: var(--color-danger); }
```

### 渐变与图片模糊

`background: linear-gradient(<角度>|to <方向>, <颜色> [<百分比>], ...)`（也可写 `background-image`，`none` 清除）叠在 `background_color` 之上，并按 `border-radius` 裁剪。角度遵循 CSS（`0deg` 朝上，`90deg` 朝右）；色标可写字面颜色（可带 alpha）或 `var(--color-x)`，随主题切换更新。`image-blur: <px>` 对节点的位图做高斯模糊（σ，0..100；边缘复制、结果裁剪在节点内，所以比盒子更大的封面图可做干净的模糊背景）。

```css
.hero { background: linear-gradient(135deg, var(--color-primary) 0%, var(--color-primary-subtle) 100%); border-radius: 12px; }
.backdrop { image-blur: 24px; }
```

代码里：`dg_node_set_gradient(node, DG_PROP_BACKGROUND_GRADIENT, angle_deg, offsets, colors, count)`（渲染角度：0 = 从左到右，90 = 从上到下；count 为 0 清除）、JS `node.set("background_gradient", { angle: 90, stops: [[0, "#ff0000"], [1, "#0000ff"]] })`，以及 `DG_PROP_IMAGE_BLUR` / `node.set("image_blur", 12)`。节点上直接写的值优先于样式表。不支持：背景（毛玻璃）模糊、径向渐变、transform。

## 加载与切换

```c
dg_theme_err err = { .size = sizeof err };
dg_theme_t* t = dg_theme_load_pack(app, "material3", &err);   // 资源包里的主题
// 或 dg_theme_load_dir(app, dir, &err) / dg_theme_load_memory(app, json, len, base_dir, &err)
dg_theme_set_variant(t, "dark");
dg_app_set_theme(app, t);                                       // 立即对所有窗口重新应用
dg_theme_override(t, DG_TOKEN_COLOR_PRIMARY, &value);            // 就地覆盖单个 token
dg_app_set_tokens(app, "{...}", len);                           // app 层覆盖：default < theme < app，跨 set_theme 保留，多次调用累加
```

热重载：重新 `load_dir`/`load_memory`，再 `dg_app_set_theme`。尺寸类 token 在控件创建时读取，所以应先设主题再建 UI；整数 token 切换会重排，颜色 token 不会。弹层不随切换重绘（见 [popups.md](popups.zh-CN.md)）。

### 从文件、内嵌资源包和数据目录加载

`dg_app_load_stylesheet_file(app, location, layer)` 和 `dg_app_set_tokens_file(app, location)`（JS：`ui.loadStyleFile`、`ui.setTokensFile`）接收**位置**而不是文本。位置的解析方式与 `dg_res_read` 相同：先把它当作资源包内相对路径（`"style/user.css"`），按优先级查已挂载的资源包，再查内置包——因此内嵌在 exe 里的包（`dgjs_mount_embedded_pack`、`dg_res_mount_memory`）、`.dgpack` 以及用 `dg_res_mount_dir` 挂载的目录都适用；都没有时再把字符串当作文件系统路径（绝对路径，或相对工作目录）。限制：单文件 1 MiB；包内路径与其它包读取一样做安全检查。返回值：文件不存在为 `DG_ERR_NOT_FOUND`，文件过大或文档有误/规则被丢弃为 `DG_ERR_INVALID_ARGUMENT`（有效规则仍生效）。`dg_res_exists(app, location)`（`ui.resExists`）可低成本检查可选文件是否存在。整套主题仍用 `dg_theme_load_dir` / `dg_theme_load_pack` 加载。

优先级不变：样式表层 default < theme < app（同层内按加载顺序），token 为 default < theme < app，多次加载会累加；所以**先加载内嵌默认，再加载用户文件**，后者生效：

```js
for (const loc of ["style/default.css", "user.css"]) if (ui.resExists(app, loc)) ui.loadStyleFile(app, loc);
if (ui.resExists(app, "user.json")) ui.setTokensFile(app, "user.json");
```

热重载：`dg_app_clear_stylesheets(app, layer)`（内置默认样式表保留）和 `dg_app_clear_tokens(app)` 会清掉应用加载的内容，然后重新加载文件即可。示例：`examples/10_user_files`。

### 用 `theme.json` + `user.css` 组成主题

`dg_app_apply_theme_pair(app, "<位置>")`（JS `ui.applyThemePair`）应用 `<位置>/theme.json`（token，与 `dg_app_set_tokens` 一样叠加在基础主题之上）和可选的 `<位置>/user.css`（加载到 `THEME` 层，因此应用自己的 `APP` 层样式表仍然优先）。两个文件都可以缺失（仅当两者都缺时返回 `DG_ERR_NOT_FOUND`，且不做任何改动）。再次调用会**替换**上一对：先清掉应用 token 覆盖和 THEME 层样式表，再应用新的，所有窗口立即重绘（尺寸 token 会重新布局）——这就是运行时切换主题的方式。`<位置>` 的解析与 `dg_app_load_stylesheet_file` 相同（内嵌/已挂载包路径，否则文件系统）。底层原语是 `dg_app_clear_tokens` / `dg_app_clear_stylesheets`。

token 覆盖路径（`dg_app_set_tokens`、`…_file`、主题对里的 `theme.json`）是宽松的：`base`、`variants` 可以省略，`variants` 可以只有 `light` 或只有 `dark`（缺失即不覆盖）。完整主题（`dg_theme_load_*`）仍要求两个 variant 都有。

### 图标颜色

`icon-color: <颜色>`（`image-tint` 的别名；可写带 alpha 的字面色、`var(--color-x)` 或 `currentColor`）给 `icon` / `image` 节点着色，并可参与 `transition`。按钮的图标是它的 `.icon` 部件：`.dg-button .icon { icon-color: var(--color-primary); }`（默认 `currentColor`，即按钮文字色）。随按钮状态变化用祖先状态选择器：`.dg-button:hover .icon { icon-color: var(--color-primary); }`（也支持 `:checked`、`:active`、`:focus`、`:selected`）。本版本菜单 / 标签 / 下拉项没有图标。`font-family` 也可在样式表里设置（取第一个字体族，找不到时回退到应用注册的字体）。

### 窗口背景与读取 token

`background_argb` 为 0 的窗口（JS 的默认值）在第一帧之前用当前主题的 `color.surface` 清屏，启动时不会闪一下默认颜色；传 `DG_WINDOW_FLAG_NO_THEME_BACKGROUND`（或显式颜色）可关闭。`dg_app_get_token_color(app, token_id, &argb)` 返回任意颜色 token 在当前主题、变体和应用覆盖下的解析值（未知 token 返回 `DG_ERR_NOT_FOUND`），可用来给应用自己的界面配色。

## 外部主题包

主题目录或 zip 被当作不可信输入：路径规范化后不能落在包外（含符号链接绕行），`theme.json` ≤ 1 MiB，单资源 ≤ 4 MiB，最多 256 个资源、总计 32 MiB。主题资源只支持位图，不解析 SVG。未知 token 名或类型不匹配使加载失败，不会静默跳过。失败原因在 `dg_theme_err` 与 `dg_last_error()`。

## 样式表

节点有 class 与部件（part）。`dg_node_set_class` / `add_class` / `remove_class` 设 class；`dg_app_load_stylesheet(app, css, layer)` 加载样式（层：`DG_STYLE_LAYER_DEFAULT` < `THEME` < `APP`），选择器子集支持 kind 类、`.part`、`:hover` / `:active` / `:disabled` / `:checked` / `:selected` / `:focus` / `:focus-visible`（非指针按下获得的焦点）。滚动条：`.scrollbar`、`.scrollbar .thumb`。JS：`ui.loadStyle(app, css, layer)`；按状态写属性用 `ui.setProp(node, name, v, "hover")`（`dg_node_set_prop_state`）。祖先上也可带状态（`.row:hover .title`）。支持的选择器、属性、取值的完整清单（以及不支持的内容）见[样式表参考](../reference/stylesheet.zh-CN.md)；每个内置组件暴露的类名、部件和状态见[组件样式参考](../reference/components-styling.zh-CN.md)。示例：`examples/07_custom`。

## 窗口外观

- 无边框窗口：`dg_window_opts.flags = DG_WINDOW_FLAG_BORDERLESS`。在节点上写 `window_drag` 使其空白处可拖动窗口；`ui.titlebar(parent, {text})`（`dg_titlebar_create`）提供带图标、标题、自定义按钮槽（`dg_titlebar_slot`）和最小化/最大化/关闭的内置标题栏。窗口有 1 px `color.window-border` 描边。
- 按钮图标：`dg_node_set_icon(button, image_id)`，随文字色，大小取 `size.icon`；纯图标按钮请给宽度和 tooltip。
- 菜单/标签/下拉项的图标：`dg_node_set_item_icon`、`dg_app_set_command_icon`。

示例：`examples/03_gallery`（四套预设、浅/深切换）。
