// The active theme: resolving colours from it (else from the builtin theme,
// dark variant), and re-applying it to every open window when it changes.

#include <algorithm>
#include <memory>
#include <optional>
#include <utility>

#include "app/components/components.h"
#include "app/internal.h"
#include "app/style_layer.h"
#include "drawgui/theme/theme_loader.h"

namespace dg::app_detail {

std::pair<const dg::Theme*, dg::ThemeVariant> theme_for(const AppState& app) {
  if (app.theme != nullptr) {
    return {app.theme.get(), app.variant};
  }
  static const dg::Expected<dg::Theme, dg::ThemeLoadError> builtin = dg::load_builtin_theme();
  return {builtin.has_value() ? &builtin.value() : nullptr, dg::ThemeVariant::kDark};
}

// DG_PROP_DISABLED's appearance, from the theme tokens color.disabled/
// color.on-disabled: the app's active theme when it has one, else the
// builtin theme (dark variant, matching the runtime's own dark default
// palette). Held once per window (WidgetSet::set_disabled_palette()), so a
// theme change re-resolves it in reapply_theme() instead of leaving stale
// colours on widgets attached earlier.
dg::DisabledPalette disabled_palette_for(const AppState& app) {
  const auto [theme, variant] = theme_for(app);
  if (theme == nullptr) {
    return {};
  }
  return dg::DisabledPalette{theme->color_value(DG_TOKEN_COLOR_DISABLED, variant),
                             theme->color_value(DG_TOKEN_COLOR_ON_DISABLED, variant)};
}

// The scrollbar look (scroll views, lists, text areas) from the theme tokens
// color.scrollbar-* and size.scrollbar, resolved like the disabled palette.
dg::ScrollbarStyle scrollbar_style_for(const AppState& app) {
  const auto [theme, variant] = theme_for(app);
  dg::ScrollbarStyle style;
  if (theme == nullptr) {
    return style;
  }
  style.track = theme->color_value(DG_TOKEN_COLOR_SCROLLBAR_TRACK, variant);
  style.thumb = theme->color_value(DG_TOKEN_COLOR_SCROLLBAR_THUMB, variant);
  style.thumb_hover = theme->color_value(DG_TOKEN_COLOR_SCROLLBAR_THUMB_HOVER, variant);
  style.thumb_pressed = theme->color_value(DG_TOKEN_COLOR_SCROLLBAR_THUMB_PRESSED, variant);
  style.size = theme->int_value(DG_TOKEN_SIZE_SCROLLBAR).value_or(style.size);
  return style;
}

// set_theme()/set_theme_variant()/the token overrides all end here: whichever
// one changed the theme's DATA, the same re-apply against every open
// window's own dg::ThemeBindings is what makes the change live - design.md
// section 5.7.6's hot reload, reusing 6-2's ThemeBindings::apply() unchanged
// rather than inventing per-caller invalidation logic three times over. The
// disabled palette is re-resolved AFTER the bindings, so a disabled node
// whose colour is token-bound keeps its disabled look and remembers the new
// enabled colour for later.
void reapply_theme(AppState& app) {
  if (app.theme == nullptr) {
    return;
  }
  const dg::DisabledPalette palette = disabled_palette_for(app);
  for (const std::unique_ptr<dg::Window>& handle : app.windows) {
    WinState& window = handle->impl();
    if (window.closed) {
      continue;
    }
    window.theme_bindings.apply(window.tree, *app.theme, app.variant);
    window.widgets.set_disabled_palette(palette);
    window.widgets.set_scrollbar_style(scrollbar_style_for(app));
    window.tree.set_scrollbar_gutter_size(scrollbar_style_for(app).size);
    restyle_editors(window);
    for (const NodeRecord* record : records_in_order(window)) {
      if (record->kind == NodeKind::kList) {
        restyle_list_frame(window, *record);
        repaint_list(window, *record);
      }
    }
    components::restyle(window);
    style_restyle_all(window, /*rematch=*/false);  // theme switch: rules unchanged
    window.widgets.refresh_subtree(window.tree.render(), dg::LayoutTree::root(),
                                   window.interaction);
  }
}

}  // namespace dg::app_detail

namespace dg {

namespace {
// `base` with every token `over` defines written on top (the app tier).
std::shared_ptr<const Theme> overlay_tokens(const Theme& base, const Theme& over) {
  auto merged = std::make_shared<Theme>(base);
  for (dg_token_id id = 0; id <= kDgTokenMaxId; ++id) {
    if (const auto v = over.int_value(id)) {
      merged->set_int(id, *v);
    }
    if (auto t = over.string_value(id)) {
      merged->set_string(id, std::move(*t));
    }
    for (const ThemeVariant var : {ThemeVariant::kLight, ThemeVariant::kDark}) {
      if (const auto c = over.color_value(id, var)) {
        merged->set_color(id, var, *c);
      }
    }
  }
  return merged;
}
}  // namespace

Status App::set_tokens(std::string_view json, std::string* error) {
  Expected<Theme, ThemeLoadError> parsed = load_theme(json, true);
  if (!parsed) {
    if (error != nullptr) {
      *error = parsed.error().message;
    }
    return Status::kInvalidArgument;
  }
  // Successive calls accumulate; later keys win.
  state_->app_tokens = state_->app_tokens
                           ? overlay_tokens(*state_->app_tokens, parsed.value())
                           : std::make_shared<Theme>(std::move(parsed).value());
  const Theme* base = state_->theme_base.get();
  if (base == nullptr) {
    // No theme set: the builtin (dark) is the base, as theme_for() would use.
    const auto [builtin, variant] = app_detail::theme_for(*state_);
    if (builtin == nullptr) {
      return Status::kNoActiveTheme;
    }
    base = builtin;
    state_->variant = variant;
  }
  state_->theme = overlay_tokens(*base, *state_->app_tokens);
  app_detail::reapply_theme(*state_);
  return Status::kOk;
}

void App::clear_tokens() {
  if (!state_->app_tokens) {
    return;
  }
  state_->app_tokens.reset();
  state_->theme = state_->theme_base;
  if (state_->theme == nullptr) {  // no theme was set: the builtin is the base again
    auto builtin = dg::load_builtin_theme();
    if (builtin.has_value()) {
      state_->theme = std::make_shared<Theme>(std::move(builtin).value());
    }
  }
  app_detail::reapply_theme(*state_);
}

void App::set_theme(std::shared_ptr<const Theme> theme, ThemeVariant variant) {
  state_->theme_base = theme;
  state_->theme = state_->app_tokens && theme ? overlay_tokens(*theme, *state_->app_tokens)
                                              : std::move(theme);
  state_->variant = variant;
  app_detail::reapply_theme(*state_);
}

Status App::set_theme_variant(ThemeVariant variant) {
  if (state_->theme == nullptr) {
    return Status::kNoActiveTheme;
  }
  state_->variant = variant;
  app_detail::reapply_theme(*state_);
  return Status::kOk;
}

Status App::override_color(std::uint16_t token_id, Color value) {
  if (state_->theme == nullptr) {
    return Status::kNoActiveTheme;
  }
  auto copy = std::make_shared<Theme>(*state_->theme);
  copy->set_color(static_cast<dg_token_id>(token_id), state_->variant, value);
  state_->theme = std::move(copy);
  app_detail::reapply_theme(*state_);
  return Status::kOk;
}

Status App::override_int(std::uint16_t token_id, int value) {
  if (state_->theme == nullptr) {
    return Status::kNoActiveTheme;
  }
  auto copy = std::make_shared<Theme>(*state_->theme);
  copy->set_int(static_cast<dg_token_id>(token_id), value);
  state_->theme = std::move(copy);
  app_detail::reapply_theme(*state_);
  return Status::kOk;
}

std::optional<Color> App::token_color(std::uint16_t token_id) const {
  const auto [theme, variant] = app_detail::theme_for(*state_);
  if (theme == nullptr) {
    return std::nullopt;
  }
  return theme->color_value(static_cast<dg_token_id>(token_id), variant);
}

bool App::has_theme() const {
  return state_->theme != nullptr;
}

}  // namespace dg

namespace dg {

Status App::load_stylesheet(std::string_view css, std::string* error, int layer) {
  const auto lyr = static_cast<dg::style::Layer>(std::clamp(layer, 0, 2));
  state_->stylesheets.emplace_back(lyr, std::string(css));
  std::string first_error;
  for (const std::unique_ptr<Window>& handle : state_->windows) {
    app_detail::WinState& window = handle->impl();
    if (window.closed || window.style == nullptr) {
      continue;
    }
    std::string e;
    if (!window.style->load(css, &e, lyr) && first_error.empty()) {
      first_error = e;
    }
    app_detail::style_restyle_all(window);
  }
  if (state_->windows.empty()) {
    // Validate against a throwaway engine-less parse: nothing to do until a window opens.
    return Status::kOk;
  }
  if (!first_error.empty()) {
    if (error != nullptr) {
      *error = first_error;
    }
    return Status::kInvalidArgument;
  }
  return Status::kOk;
}

void App::clear_stylesheets(int layer) {
  const auto lyr = static_cast<dg::style::Layer>(std::clamp(layer, 0, 2));
  auto& sheets = state_->stylesheets;
  sheets.erase(std::remove_if(sheets.begin(), sheets.end(),
                              [&](const auto& s) { return s.first == lyr; }),
               sheets.end());
  for (const std::unique_ptr<Window>& handle : state_->windows) {
    app_detail::WinState& window = handle->impl();
    if (window.closed || window.style == nullptr) {
      continue;
    }
    window.style->clear_layer(lyr);
    app_detail::style_restyle_all(window);
  }
}

}  // namespace dg

namespace dg {
std::optional<std::string> App::token_string(std::uint16_t token_id) const {
  const auto [theme, variant] = app_detail::theme_for(*state_);
  (void)variant;
  if (theme == nullptr) {
    return std::nullopt;
  }
  return theme->string_value(static_cast<dg_token_id>(token_id));
}

}  // namespace dg
