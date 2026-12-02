// examples/33_theme_gallery: every base control on one page, built with
// default sizes only - so it shows exactly what a theme controls.
//
//   drawgui_theme_gallery [--theme-file theme.json] [--variant light|dark]
//                         [--scale N] [--font-dir DIR] [--family NAME]
//                         [--show menu|dialog|tooltip]
//                         [--dump-png FILE]      (headless, no display)
//
// Without --theme-file it uses the built-in Fluent 2 theme. The presets
// live in themes/presets/<name>/theme.json (installed to share/drawgui/themes).

#include <cstdint>
#include <fstream>
#include <iostream>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

#include "drawgui/app/app.h"
#include "drawgui/app/window.h"
#include "drawgui/theme/theme_loader.h"
#include "example_app.h"

namespace {

dg::MenuEntry item(const char* text, bool checked = false, bool separator = false) {
  dg::MenuEntry e;
  e.text = text;
  e.separator = separator;
  if (checked) {
    e.checked = true;
  }
  return e;
}

dg::TableColumnSpec column(const char* title, int width) {
  dg::TableColumnSpec c;
  c.title = title;
  c.width_px = width;
  return c;
}

using dg::NodeId;
using dg::NodeKind;

struct Options {
  std::string theme_file;
  std::string png;
  std::string font_dir = "/usr/share/fonts";
  std::string family = "Adwaita Sans";
  std::string show;
  dg::ThemeVariant variant = dg::ThemeVariant::kLight;
  float scale = 1.0F;
};

class Gallery {
 public:
  Gallery(dg::App& app, dg::Window& w) : app_(app), w_(w) {}

  void build() {
    const NodeId root = w_.create(NodeKind::kBox).value();
    (void)w_.set(root, {dg::prop::column(), dg::prop::gap(0), dg::prop::width_percent(100), dg::prop::height_percent(100)});
    (void)w_.bind_token(root, DG_PROP_BACKGROUND_COLOR, DG_TOKEN_COLOR_SURFACE_ALT);
    bar_ = w_.create(NodeKind::kMenuBar, root).value();
    (void)w_.set(bar_, dg::prop::width_percent(100));
    (void)w_.menu_bar(bar_).value().set_menus(
        {{"文件", {item("新建"), item("打开…")}},
         {"编辑", {item("复制"), item("粘贴")}},
         {"帮助", {item("关于")}}});
    const NodeId page = box(root, true, 16);
    (void)w_.set(page, {dg::prop::width_percent(100), dg::prop::grow(1)});
    (void)w_.bind_token(page, DG_PROP_BACKGROUND_COLOR, DG_TOKEN_COLOR_SURFACE_ALT);
    pad(page, 16);
    left(box(page, false, 12));
    right(box(page, false, 12));
  }

  void open(const std::string& what) {
    if (what == "menu") {
      (void)w_.open_menu(button_, {0, 0},
                         {item("复制"), item("粘贴"), item("", false, true),
                          item("显示网格", true), item("属性…")});
    } else if (what == "dialog") {
      dg::DialogOptions d;
      d.title = "确认删除";
      d.body = "删除后无法恢复，确定要删除选中的 3 个文件吗？";
      d.buttons = {"取消", "删除"};
      d.default_button = 1;
      (void)w_.open_dialog(d);
    } else if (what == "tooltip") {
      (void)w_.set_tooltip(button_, "这是一个提示 Tooltip");
    }
  }

 private:
  void pad(NodeId n, float v) {
    for (const auto id : {DG_PROP_PADDING_L, DG_PROP_PADDING_R, DG_PROP_PADDING_T,
                          DG_PROP_PADDING_B}) {
      (void)w_.set_prop(n, id, dg::PropValue::number(v));
    }
  }
  NodeId box(NodeId parent, bool row, float gap) {
    const NodeId n = w_.create(NodeKind::kBox, parent).value();
    (void)w_.set(n, {row ? dg::prop::row() : dg::prop::column(), dg::prop::gap(gap),
                     dg::prop::background(dg::Color{}), dg::prop::width_auto(),
                     dg::prop::height_auto()});
    return n;
  }
  NodeId card(NodeId parent, const char* title) {
    const NodeId c = box(parent, false, 10);
    (void)w_.set(c, dg::prop::width_percent(100));
    (void)w_.bind_token(c, DG_PROP_BACKGROUND_COLOR, DG_TOKEN_COLOR_SURFACE);
    for (const auto id : {DG_PROP_BORDER_WIDTH_L, DG_PROP_BORDER_WIDTH_T, DG_PROP_BORDER_WIDTH_R,
                          DG_PROP_BORDER_WIDTH_B}) {
      (void)w_.set_prop(c, id, dg::PropValue::number(1));
    }
    (void)w_.bind_token(c, DG_PROP_BORDER_COLOR, DG_TOKEN_COLOR_BORDER);
    for (const auto id : {DG_PROP_BORDER_RADIUS_TL, DG_PROP_BORDER_RADIUS_TR,
                          DG_PROP_BORDER_RADIUS_BR, DG_PROP_BORDER_RADIUS_BL}) {
      (void)w_.bind_token(c, id, DG_TOKEN_RADIUS_MD);
    }
    pad(c, 14);
    label(c, title, true);
    return c;
  }
  NodeId label(NodeId parent, const std::string& text, bool muted = false) {
    const NodeId n = w_.create(NodeKind::kLabel, parent).value();
    (void)w_.set(n, dg::prop::width_percent(100));
    (void)w_.set_text(n, DG_PROP_TEXT, text);
    (void)w_.set_prop(n, DG_PROP_TEXT_ALIGN, dg::PropValue::option(DG_TEXT_ALIGN_LEFT));
    (void)w_.bind_token(n, DG_PROP_TEXT_COLOR,
                        muted ? DG_TOKEN_COLOR_ON_SURFACE_MUTED : DG_TOKEN_COLOR_ON_SURFACE);
    return n;
  }
  NodeId make(NodeKind kind, NodeId parent, const char* text = nullptr) {
    const NodeId n = w_.create(kind, parent).value();
    if (text != nullptr) {
      (void)w_.set_text(n, DG_PROP_TEXT, text);
    }
    return n;
  }
  NodeId captioned(NodeId parent, NodeKind kind, const char* text, bool on, bool disabled) {
    const NodeId row = box(parent, true, 4);
    (void)w_.set_prop(row, DG_PROP_ALIGN, dg::PropValue::option(DG_ALIGN_CENTER));
    const NodeId c = make(kind, row);
    if (on) {
      (void)w_.set(c, dg::prop::checked());
    }
    if (disabled) {
      (void)w_.set_disabled(c, true);
    }
    const NodeId l = label(row, text);
    (void)w_.set(l, dg::prop::width(52));
    return c;
  }

  void left(NodeId col) {
    (void)w_.set(col, dg::prop::grow(1));
    NodeId c = card(col, "按钮 Buttons");
    NodeId row = box(c, true, 8);
    button_ = make(NodeKind::kButton, row, "主要按钮");
    NodeId b2 = make(NodeKind::kButton, row, "切换");
    (void)w_.set(b2, dg::prop::checked());
    NodeId b3 = make(NodeKind::kButton, row, "禁用");
    (void)w_.set_disabled(b3, true);

    c = card(col, "输入 Inputs");
    NodeId f = make(NodeKind::kTextField, c);
    (void)w_.set_text(f, DG_PROP_TEXT, "Hello 你好 drawgui");
    f = make(NodeKind::kTextField, c);
    (void)w_.set_text(f, DG_PROP_PLACEHOLDER, "请输入名称…");
    f = make(NodeKind::kTextField, c);
    (void)w_.set_text(f, DG_PROP_TEXT, "已禁用");
    (void)w_.set_disabled(f, true);
    f = make(NodeKind::kTextArea, c);
    (void)w_.set(f, dg::prop::height(72));
    (void)w_.set_text(f, DG_PROP_TEXT, "多行文本框\n第二行文字");
    const NodeId dd = make(NodeKind::kDropdown, c);
    (void)w_.dropdown(dd).value().set_items({"北京", "上海", "广州"});
    (void)w_.dropdown(dd).value().select(1);

    c = card(col, "选择 Selection");
    row = box(c, true, 16);
    captioned(row, NodeKind::kCheckbox, "未选", false, false);
    captioned(row, NodeKind::kCheckbox, "已选", true, false);
    captioned(row, NodeKind::kCheckbox, "禁用", true, true);
    row = box(c, true, 16);
    NodeId r1 = captioned(row, NodeKind::kRadio, "选项 A", true, false);
    NodeId r2 = captioned(row, NodeKind::kRadio, "选项 B", false, false);
    (void)w_.radio(r1).value().set_group(1);
    (void)w_.radio(r2).value().set_group(1);
    (void)w_.radio(r1).value().select();
    const NodeId s = make(NodeKind::kSlider, c);
    (void)w_.slider(s).value().set_range(0, 100, 0);
    (void)w_.slider(s).value().set_value(40);
    const NodeId p = make(NodeKind::kProgress, c);
    (void)w_.progress(p).value().set_value(0.6F);
  }

  void right(NodeId col) {
    (void)w_.set(col, dg::prop::grow(1));
    NodeId c = card(col, "标签页 Tabs");
    const NodeId tabs = make(NodeKind::kTabs, c);
    (void)w_.set(tabs, {dg::prop::width_percent(100), dg::prop::height(88)});
    for (const char* t : {"概览", "设置", "关于"}) {
      (void)w_.tabs(tabs).value().add(t);
    }

    c = card(col, "列表 List");
    const NodeId list = make(NodeKind::kList, c);
    (void)w_.set(list, {dg::prop::width_percent(100), dg::prop::height(134)});
    (void)w_.list(list).value().set_items({"第 1 项", "第 2 项（选中）", "第 3 项", "第 4 项"});
    (void)w_.list(list).value().select(1);

    c = card(col, "表格 Table");
    const NodeId table = make(NodeKind::kTable, c);
    (void)w_.set(table, {dg::prop::width_percent(100), dg::prop::height(128)});
    (void)w_.table(table).value().set_columns(
        {column("名称", 120), column("数量", 80), column("产地", 120)});
    (void)w_.table(table).value().set_rows(
        {{"苹果", "12", "山东"}, {"香蕉", "30", "海南"}, {"樱桃", "8", "智利"}});
    (void)w_.table(table).value().select(1);

    c = card(col, "树 Tree");
    const NodeId tree = make(NodeKind::kTree, c);
    (void)w_.set(tree, {dg::prop::width_percent(100), dg::prop::height(134)});
    (void)w_.tree(tree).value().set_items(
        {{"文档", 0, true}, {"周报.md", 1, false}, {"设计稿.fig", 1, false}, {"图片", 0, false}});
    (void)w_.tree(tree).value().select(2);
  }

  dg::App& app_;
  dg::Window& w_;
  NodeId bar_{};
  NodeId button_{};
};

}  // namespace

int main(int argc, char** argv) {
  Options o;
  const std::vector<std::string> a{argv + 1, argv + argc};
  for (std::size_t i = 0; i + 1 < a.size(); i += 2) {
    const std::string& k = a[i];
    const std::string& v = a[i + 1];
    if (k == "--theme-file") o.theme_file = v;
    else if (k == "--variant") o.variant = v == "dark" ? dg::ThemeVariant::kDark : dg::ThemeVariant::kLight;
    else if (k == "--scale") o.scale = std::stof(v);
    else if (k == "--font-dir") o.font_dir = v;
    else if (k == "--family") o.family = v;
    else if (k == "--show") o.show = v;
    else if (k == "--dump-png") o.png = v;
  }
  if (!o.png.empty()) {
    example::use_headless_driver();
  }
  auto app = example::make_app(o.font_dir, o.family, std::cout);
  if (!app) {
    return 1;
  }
  (void)app.value().add_font(o.font_dir, "Noto Sans CJK SC");
  (void)app.value().add_font(o.font_dir, "Noto Color Emoji");

  dg::Expected<dg::Theme, dg::ThemeLoadError> loaded = dg::load_builtin_theme();
  if (!o.theme_file.empty()) {
    std::ifstream in(o.theme_file);
    std::stringstream text;
    text << in.rdbuf();
    loaded = dg::load_theme(text.str());
  }
  if (!loaded) {
    std::cerr << "theme failed to load: " << loaded.error().message << "\n";
    return 1;
  }
  app.value().set_theme(std::make_shared<dg::Theme>(std::move(loaded).value()), o.variant);

  dg::WindowOptions wo;
  wo.title = "drawgui theme gallery";
  wo.width = 900;
  wo.height = 880;
  wo.resizable = true;
  dg::Expected<dg::Window*, dg::AppError> made = app.value().create_window(wo);
  if (!made) {
    return 1;
  }
  dg::Window& window = *made.value();
  window.set_scale_override(o.scale);
  Gallery gallery(app.value(), window);
  gallery.build();
  example::Driver driver(app.value(), window);
  driver.pump(4);
  if (!o.show.empty()) {
    gallery.open(o.show);
    driver.pump(4);
  }
  if (!o.png.empty()) {
    return example::write_png(window, o.png, std::cout);
  }
  app.value().run([&](const dg::Event&) {});
  return 0;
}
