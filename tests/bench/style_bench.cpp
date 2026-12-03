// Style layer cost (doc/design/redesign.md section 4): a ~5k node tree, ~200
// rules. Reports the cost of a hover restyle (state set + flush), a class
// change, a full restyle_all, and a whole theme switch (bindings, widgets,
// restyle_all). Run: SDL_VIDEODRIVER=dummy drawgui_style_bench

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include "app/state.h"
#include "drawgui/app/app.h"
#include "drawgui/app/window.h"
#include "drawgui/render/node_lifecycle.h"
#include "drawgui/render/prop_ids.generated.h"
#include "drawgui/theme/theme_loader.h"
#include "drawgui/window/window_manager.h"

namespace {
using Clock = std::chrono::steady_clock;
double us_since(Clock::time_point t) {
  return std::chrono::duration<double, std::micro>(Clock::now() - t).count();
}
}  // namespace

int main() {
  setenv("SDL_VIDEODRIVER", "dummy", 1);
  dg::Expected<dg::App, dg::AppError> created = dg::App::create();
  if (!created) {
    std::fprintf(stderr, "no app\n");
    return 1;
  }
  dg::App app = std::move(created).value();
  (void)app.add_font(DG_TEST_FONT_DIR, "DgTest Latin");
  dg::WindowOptions options;
  options.width = 900;
  options.height = 700;
  dg::Window* win = app.create_window(options).value();
  const dg::NodeId root = win->create(dg::NodeKind::kBox).value();
  (void)win->set_prop(root, DG_PROP_DIRECTION, dg::PropValue::option(DG_DIRECTION_COLUMN));

  // ~200 rules: 40 classes x 5 shapes (class, :hover, child, descendant+state, type+class).
  std::string css;
  for (int k = 0; k < 40; ++k) {
    const std::string c = ".c" + std::to_string(k);
    css += c + "{background:#10" + std::to_string(10 + k) + "20;padding:2 4;border-radius:3;opacity:0.9}\n";
    css += c + ":hover{background:#20" + std::to_string(10 + k) + "30;color:#ffffff}\n";
    css += "Box > " + c + "{border:1px solid #334455}\n";
    css += "Row " + c + ":active{background:#304050}\n";
    css += "Button" + c + "{color:#ddeeff;font-size:13px}\n";
  }
  (void)app.load_stylesheet(css);  // before nodes exist: rules only

  std::vector<dg::NodeId> buttons;
  int made = 0;
  for (int r = 0; r < 100; ++r) {
    const dg::NodeId row = win->create(dg::NodeKind::kBox, root).value();
    (void)win->set_class(row, "Row");
    for (int i = 0; i < 40; ++i) {
      const int kind = i % 4;
      const dg::NodeKind nk = kind == 0 ? dg::NodeKind::kButton
                              : kind == 1 ? dg::NodeKind::kBox
                              : kind == 2 ? dg::NodeKind::kLabel
                                          : dg::NodeKind::kCheckbox;
      const dg::NodeId n = win->create(nk, row).value();
      (void)win->set_class(n, "c" + std::to_string((r + i) % 40));
      if (kind == 0) {
        buttons.push_back(n);
      }
      ++made;
    }
  }
  for (int i = 0; i < 3; ++i) {
    (void)app.pump(0);
  }
  dg::app_detail::WinState& ws = win->impl();
  dg::style::Engine& eng = *ws.style;
  const std::size_t nodes = dg::subtree_of(ws.tree.render(), dg::RenderTree::root()).size();
  std::printf("nodes=%zu rules=%zu (created %d)\n", nodes, eng.rule_count(), made);

  // 1. hover: state bit + flush only.
  eng.reset_stats();
  const int kIter = 4000;
  auto t0 = Clock::now();
  for (int i = 0; i < kIter; ++i) {
    const dg::NodeId b = buttons[static_cast<std::size_t>(i * 7) % buttons.size()];
    eng.set_state(b, dg::style::kHover, true);
    eng.flush();
    eng.set_state(b, dg::style::kHover, false);
    eng.flush();
  }
  const double hover_us = us_since(t0) / (2.0 * kIter);
  const dg::style::Stats hs = eng.stats();
  std::printf("hover restyle: %.2f us/transition (nodes restyled/transition %.2f, rules tested %.1f, prop writes %.1f; slot re-picks via flush)\n",
              hover_us, static_cast<double>(hs.restyled) / (2.0 * kIter),
              static_cast<double>(hs.rules_tested) / (2.0 * kIter),
              static_cast<double>(hs.writes) / (2.0 * kIter));

  // 2. hover + the whole frame (layout + paint) through the real pump.
  t0 = Clock::now();
  const int kFrames = 300;
  for (int i = 0; i < kFrames; ++i) {
    const dg::NodeId b = buttons[static_cast<std::size_t>(i * 13) % buttons.size()];
    eng.set_state(b, dg::style::kHover, (i & 1) == 0);
    (void)app.pump(0);
  }
  std::printf("hover + pump(frame): %.1f us/frame\n", us_since(t0) / kFrames);

  // 3. a class change.
  t0 = Clock::now();
  for (int i = 0; i < kIter; ++i) {
    const dg::NodeId b = buttons[static_cast<std::size_t>(i) % buttons.size()];
    eng.add_class(b, "extra");
    eng.flush();
    eng.remove_class(b, "extra");
    eng.flush();
  }
  std::printf("class add+flush: %.2f us\n", us_since(t0) / (2.0 * kIter));

  // 4. full restyle (all %zu nodes), and a full theme switch.
  eng.reset_stats();
  const int kFull = 20;
  t0 = Clock::now();
  for (int i = 0; i < kFull; ++i) {
    eng.restyle_all(dg::LayoutTree::root());
  }
  const double full_us = us_since(t0) / kFull;
  std::printf("restyle_all: %.0f us (%.2f us/node, restyled/run %llu, rules tested/run %llu)\n", full_us,
              full_us / static_cast<double>(nodes),
              static_cast<unsigned long long>(eng.stats().restyled / kFull),
              static_cast<unsigned long long>(eng.stats().rules_tested / kFull));
  t0 = Clock::now();
  for (int i = 0; i < kFull; ++i) {
    eng.restyle_all(dg::LayoutTree::root(), /*rematch=*/false);
  }
  std::printf("restyle_all (token refresh, no rematch): %.0f us\n", us_since(t0) / kFull);
  auto theme = std::make_shared<dg::Theme>(dg::load_builtin_theme().value());
  app.set_theme(theme, dg::ThemeVariant::kLight);
  t0 = Clock::now();
  for (int i = 0; i < kFull; ++i) {
    (void)app.set_theme_variant((i & 1) != 0 ? dg::ThemeVariant::kLight : dg::ThemeVariant::kDark);
  }
  std::printf("set_theme_variant (whole switch incl. restyle_all): %.0f us\n", us_since(t0) / kFull);
  t0 = Clock::now();
  (void)app.pump(0);
  std::printf("first frame after switch (layout+paint): %.0f us\n", us_since(t0));
  return 0;
}
