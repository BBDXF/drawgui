// examples/33_theme_gallery: every base control on one page, built with
// default sizes only - so it shows exactly what a theme controls.
//
//   drawgui_theme_gallery [--theme-file theme.json] [--variant light|dark]
//                         [--scale N] [--font-dir DIR] [--family NAME]
//                         [--show menu|dialog|tooltip] [--icon-dir DIR]
//                         [--bench-scroll icons|plain]   (headless frame timing)
//                         [--titlebar 1]         (borderless window, built-in title bar)
//                         [--dump-png FILE]      (headless, no display)
//
// Without --theme-file it uses the built-in Fluent 2 theme. The presets
// live in themes/presets/<name>/theme.json (installed to share/drawgui/themes).

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <memory>
#include <sstream>
#include <string>
#include <utility>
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
  std::string font_dir;  // empty = the OS font manager
  std::string family = "Adwaita Sans";
  std::string show;
  std::string icon_dir = DG_ICON_DIR;
  std::string bench;
  dg::ThemeVariant variant = dg::ThemeVariant::kLight;
  float scale = 1.0F;
  bool titlebar = false;
};

class Gallery {
 public:
  Gallery(dg::App& app, dg::Window& w, std::string icon_dir, int row_height, bool titlebar)
      : app_(app), w_(w), icon_dir_(std::move(icon_dir)), row_(row_height), titlebar_(titlebar) {}

  // Icon ids stay loaded for the window's lifetime (set_icon() does not copy
  // the reference; the C ABI's dg_node_set_icon() does).
  dg::ImageId icon(const char* name) {
    auto loaded = app_.load_image_file(icon_dir_ + "/" + name + ".svg");
    return loaded ? loaded.value() : dg::ImageId{};
  }

  dg::MenuEntry mi(const char* text, const char* icon_name) {
    dg::MenuEntry e = item(text);
    e.icon = icon(icon_name);
    return e;
  }

  NodeId icon_button(NodeId parent, const char* name, const char* text, const char* tip = nullptr) {
    const NodeId b = make(NodeKind::kButton, parent, text);
    (void)w_.set_icon(b, icon(name));
    if (text == nullptr || *text == '\0') {
      (void)w_.set(b, dg::prop::width(row_ > 40 ? 48 : 36));
    }
    if (tip != nullptr) {
      (void)w_.set_tooltip(b, tip);
    }
    return b;
  }

  void build() {
    const NodeId root = w_.create(NodeKind::kBox).value();
    (void)w_.set(root, {dg::prop::column(), dg::prop::gap(0), dg::prop::width_percent(100), dg::prop::height_percent(100)});
    (void)w_.bind_token(root, DG_PROP_BACKGROUND_COLOR, DG_TOKEN_COLOR_SURFACE_ALT);
    if (titlebar_) {
      dg::Window::TitlebarSpec spec;
      spec.title = "drawgui theme gallery";
      const auto made = w_.titlebar_create(root, spec);
      if (made) {
        // The app's own buttons live in the slot, left of minimize / maximize / close.
        // Quiet buttons: the bar's own colour, the normal text colour.
        for (const NodeId b : {icon_button(made.value().slot, "dark-theme", "", "切换主题"),
                               icon_button(made.value().slot, "folder-open", "", "打开文件夹")}) {
          (void)w_.bind_token(b, DG_PROP_BACKGROUND_COLOR, DG_TOKEN_COLOR_TITLEBAR);
          (void)w_.bind_token(b, DG_PROP_TEXT_COLOR, DG_TOKEN_COLOR_ON_SURFACE);
        }
      }
    }
    bar_ = w_.create(NodeKind::kMenuBar, root).value();
    (void)w_.set(bar_, dg::prop::width_percent(100));
    (void)w_.menu_bar(bar_).value().set_menus(
        {{"文件", {mi("新建", "add"), mi("打开…", "open")}},
         {"编辑", {mi("复制", "copy"), item("粘贴")}},
         {"帮助", {mi("关于", "info")}}});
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
                         {mi("复制", "copy"), item("粘贴"), item("", false, true),
                          item("显示网格", true), mi("属性…", "settings")});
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
  // Whole rows (list/tree items, table header + 3 rows) so none is clipped.
  int rows() const { return 4; }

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
    (void)w_.set(row, dg::prop::width_percent(100));
    for (const NodeId b : {button_, b2, b3}) {
      (void)w_.set(b, {dg::prop::grow(1), dg::prop::Setting{DG_PROP_SHRINK, dg::PropValue::number(1)}, dg::prop::width(0)});
    }

    // Icon + text buttons: primary, toggle (on) and disabled.
    row = box(c, true, 8);
    (void)w_.set(row, dg::prop::width_percent(100));
    NodeId i1 = icon_button(row, "play", "播放");
    NodeId i2 = icon_button(row, "heart", "收藏");
    (void)w_.set(i2, dg::prop::checked());
    NodeId i3 = icon_button(row, "delete", "删除");
    (void)w_.set_disabled(i3, true);
    for (const NodeId b : {i1, i2, i3}) {
      (void)w_.set(b, {dg::prop::grow(1), dg::prop::Setting{DG_PROP_SHRINK, dg::PropValue::number(1)}, dg::prop::width(0)});
    }

    // Icon-only buttons (hover for the tooltip): primary, toggle, normal, disabled.
    row = box(c, true, 8);
    icon_button(row, "play", "", "播放");
    NodeId t1 = icon_button(row, "shuffle", "", "随机播放");
    (void)w_.set(t1, dg::prop::checked());
    icon_button(row, "previous", "", "上一首");
    icon_button(row, "next", "", "下一首");
    icon_button(row, "settings", "", "设置");
    NodeId d1 = icon_button(row, "more", "", "更多");
    (void)w_.set_disabled(d1, true);

    c = card(col, "输入 Inputs");
    NodeId f = make(NodeKind::kTextField, c);
    (void)w_.set_text(f, DG_PROP_TEXT, "Hello 你好 drawgui");
    (void)w_.set_item_icon(f, 1, icon("close"));
    f = make(NodeKind::kTextField, c);
    (void)w_.set_text(f, DG_PROP_PLACEHOLDER, "搜索…");
    (void)w_.set_item_icon(f, 0, icon("search"));
    f = make(NodeKind::kTextField, c);
    (void)w_.set_text(f, DG_PROP_TEXT, "已禁用");
    (void)w_.set_disabled(f, true);
    f = make(NodeKind::kTextArea, c);
    (void)w_.set(f, dg::prop::height(row_ > 40 ? 96.0F : 72.0F));
    (void)w_.set_text(f, DG_PROP_TEXT, "多行文本框\n第二行文字");
    const NodeId dd = make(NodeKind::kDropdown, c);
    (void)w_.dropdown(dd).value().set_items({"北京", "上海", "广州"});
    (void)w_.dropdown(dd).value().select(1);
    (void)w_.set_item_icon(dd, 0, icon("home"));
    (void)w_.set_item_icon(dd, 1, icon("star"));
    (void)w_.set_item_icon(dd, 2, icon("heart"));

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
    const char* tab_icons[] = {"home", "settings", "info"};
    int tab_index = 0;
    for (const char* t : {"概览", "设置", "关于"}) {
      (void)w_.tabs(tabs).value().add(t);
      (void)w_.set_item_icon(tabs, tab_index, icon(tab_icons[tab_index]));
      ++tab_index;
    }

    c = card(col, "列表 List");
    const NodeId list = make(NodeKind::kList, c);
    (void)w_.set(list, {dg::prop::width_percent(100), dg::prop::height(static_cast<float>(rows() * row_ + 2))});
    (void)w_.list(list).value().set_items({"第 1 项", "第 2 项（选中）", "第 3 项", "第 4 项"});
    (void)w_.list(list).value().select(1);

    c = card(col, "表格 Table");
    const NodeId table = make(NodeKind::kTable, c);
    (void)w_.set(table, {dg::prop::width_percent(100), dg::prop::height(static_cast<float>(rows() * row_ + 2))});
    (void)w_.table(table).value().set_columns(
        {column("名称", 120), column("数量", 80), column("产地", 120)});
    (void)w_.table(table).value().set_rows(
        {{"苹果", "12", "山东"}, {"香蕉", "30", "海南"}, {"樱桃", "8", "智利"}});
    (void)w_.table(table).value().select(1);

    c = card(col, "树 Tree");
    const NodeId tree = make(NodeKind::kTree, c);
    (void)w_.set(tree, {dg::prop::width_percent(100), dg::prop::height(static_cast<float>(rows() * row_ + 2))});
    (void)w_.tree(tree).value().set_items(
        {{"文档", 0, true}, {"周报.md", 1, false}, {"设计稿.fig", 1, false}, {"图片", 0, false}});
    (void)w_.tree(tree).value().select(2);
  }

  dg::App& app_;
  dg::Window& w_;
  NodeId bar_{};
  NodeId button_{};
  std::string icon_dir_;
  int row_ = 32;
  bool titlebar_ = false;
};

// Headless scrolling benchmark: a 2000-row list, every row with an SVG icon
// (or none), scrolled by wheel for 300 frames; prints the mean frame time.
int bench_scroll(dg::App& app, dg::Window& window, const std::string& icon_dir, bool icons) {
  const NodeId list = window.create(NodeKind::kList).value();
  (void)window.set(list, {dg::prop::width_percent(100), dg::prop::height_percent(100)});
  static const char* const names[] = {"play", "pause", "heart", "folder-open", "settings",
                                      "search", "music-note", "star"};
  std::vector<dg::ImageId> ids;
  for (const char* n : names) {
    if (auto img = app.load_image_file(icon_dir + "/" + n + ".svg")) {
      ids.push_back(img.value());
    }
  }
  std::vector<dg::RowItem> rows;
  for (int i = 0; i < 2000; ++i) {
    dg::RowItem r;
    r.text = "Row " + std::to_string(i);
    if (icons && !ids.empty()) {
      r.icon = ids[static_cast<std::size_t>(i) % ids.size()];
    }
    rows.push_back(r);
  }
  (void)window.list(list).value().set_rows(rows);
  example::Driver driver(app, window);
  driver.pump(4);
  const auto t0 = std::chrono::steady_clock::now();
  constexpr int kFrames = 300;
  for (int i = 0; i < kFrames; ++i) {
    driver.wheel(100, 100, -1.0F);
  }
  const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0)
                        .count();
  std::cout << (icons ? "icons" : "plain") << ": " << kFrames << " frames, " << ms / kFrames
            << " ms/frame\n";
  return 0;
}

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
    else if (k == "--icon-dir") o.icon_dir = v;
    else if (k == "--bench-scroll") o.bench = v;
    else if (k == "--titlebar") o.titlebar = v != "0";
    else if (k == "--dump-png") o.png = v;
  }
  if (!o.png.empty() || !o.bench.empty()) {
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
  const int row_height = loaded.value().int_value(DG_TOKEN_SIZE_ROW_HEIGHT).value_or(32);
  app.value().set_theme(std::make_shared<dg::Theme>(std::move(loaded).value()), o.variant);

  dg::WindowOptions wo;
  wo.title = "drawgui theme gallery";
  wo.width = 900;
  wo.height = 960 + std::max(0, row_height - 32) * 14;
  wo.resizable = true;
  wo.borderless = o.titlebar;
  dg::Expected<dg::Window*, dg::AppError> made = app.value().create_window(wo);
  if (!made) {
    return 1;
  }
  dg::Window& window = *made.value();
  window.set_scale_override(o.scale);
  if (!o.bench.empty()) {
    return bench_scroll(app.value(), window, o.icon_dir, o.bench == "icons");
  }
  Gallery gallery(app.value(), window, o.icon_dir, row_height, o.titlebar);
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
