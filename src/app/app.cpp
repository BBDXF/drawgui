// dg::App: the window manager, the shared fonts/images, and window creation.

#include <algorithm>
#include <fstream>
#include <functional>
#include <iterator>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "app/components/components.h"
#include "app/internal.h"
#include "app/style_layer.h"

namespace dg {

using app_detail::AppState;
using app_detail::WinState;

bool Waker::wake() const {
  return manager_ != nullptr && manager_->wake();
}

bool Waker::post_user_event(std::uint64_t payload) const {
  return manager_ != nullptr && manager_->post_user_event(payload);
}

App::App(std::unique_ptr<AppState> state) : state_(std::move(state)) {}
App::App(App&&) noexcept = default;
App& App::operator=(App&&) noexcept = default;
App::~App() = default;

namespace {

std::string_view trim_family(std::string_view s) {
  while (!s.empty() && (s.front() == ' ' || s.front() == '"' || s.front() == '\'')) s.remove_prefix(1);
  while (!s.empty() && (s.back() == ' ' || s.back() == '"' || s.back() == '\'')) s.remove_suffix(1);
  return s;
}

// Registers the OS default UI font as the app's default family when nothing
// else did (creating the system-font catalog if the app never added a font).
void ensure_default_font(AppState& app) {
  if (app.default_font.is_valid()) {
    return;
  }
  if (!app.fonts.has_value()) {
    Expected<FontCatalog, FontError> system = FontCatalog::scan(std::string());
    if (!system) {
      return;
    }
    app.fonts = std::move(system).value();
    app.fonts_implicit = true;
  }
  const Expected<FontId, FontError> added = app.fonts->add(std::string(), false);
  if (added) {
    app.default_font = added.value();
    app.default_is_implicit = true;
  }
}

}  // namespace

Expected<App, AppError> App::create(const AppOptions& /*options*/) {
  Expected<WindowManager, WindowError> created = WindowManager::create();
  if (!created) {
    return Unexpected(AppError{Status::kUnsupported, created.error().message});
  }
  return App(std::make_unique<AppState>(std::move(created).value()));
}

Expected<Window*, AppError> App::create_window(const WindowOptions& options) {
  AppState& app = *state_;
  WindowSpec spec;
  spec.title = options.title;
  spec.width = options.width;
  spec.height = options.height;
  spec.fill = options.background;
  spec.resizable = options.resizable;
  spec.borderless = options.borderless;
  spec.min_width = options.min_width;
  spec.min_height = options.min_height;
  spec.max_width = options.max_width;
  spec.max_height = options.max_height;
  // The runtime decides per window (pump.cpp): close at once, or
  // CloseRequestedEvent when close confirmation is on.
  spec.cancellable_close = true;

  Expected<WindowId, WindowError> opened = app.wm.open(spec);
  if (!opened) {
    return Unexpected(AppError{Status::kUnsupported, opened.error().message});
  }

  TreeSpec tree_spec;
  tree_spec.viewport = PixelSize{options.width, options.height};
  tree_spec.background.fill = options.background;
  // add_font()'s catalog, copied (cheap - a shared, reference-counted
  // table, per FontCatalog's own header comment) into THIS window's own
  // TreeSpec. A window opened before any add_font() call gets
  // std::nullopt here, matching render_tree.h's "absent means no node in
  // this tree draws text".
  // Startup default: an app that never called add_font() still draws text
  // with the OS default UI font (no "no font" state).
  ensure_default_font(app);
  tree_spec.fonts = app.fonts;
  tree_spec.images = app.images;

  auto state = std::make_unique<WinState>(app, tree_spec);
  state->sdl_window = opened.value();
  state->close_confirmation = options.close_confirmation;
  state->animation.set_reduced_motion(app.reduced_motion);
  state->widgets.set_disabled_palette(app_detail::disabled_palette_for(app));
  state->widgets.set_scrollbar_style(app_detail::scrollbar_style_for(app));
  state->tree.set_scrollbar_gutter_size(app_detail::scrollbar_style_for(app).size);
  // P6 sub-step a2 (second half): enabled for the window's whole lifetime,
  // never toggled per focus change - the identical choice
  // examples/12_text_input/text_field_window.cpp's own Runner::
  // resize_if_needed() makes and explains: SDL generates no
  // SDL_EVENT_TEXT_INPUT at all until this has been called on the window
  // (window_manager.h's own start_text_input() doc comment), but it is
  // the runtime's OWN dg::Focus - not SDL's IME capture state - that decides
  // which node (if any) a committed character actually reaches
  // (process_pump()'s pumped.text_input loop only ever delivers to
  // window.focus.current(), and only when it names an editor).
  app.wm.start_text_input(state->sdl_window, PixelRect{0, 0, 1, 1});
  app_detail::style_init(*state);
  app_detail::components::init_window(*state);
  state->resizable = options.resizable;
  if (options.borderless) {
    app_detail::chrome_install(*state);
  }
  app.windows.push_back(std::make_unique<Window>(std::move(state)));
  return app.windows.back().get();
}

void App::destroy_window(Window* window) {
  AppState& app = *state_;
  const auto found = std::find_if(
      app.windows.begin(), app.windows.end(),
      [window](const std::unique_ptr<Window>& owned) { return owned.get() == window; });
  if (found == app.windows.end()) {
    return;
  }
  WinState& state = (*found)->impl();
  if (!state.closed) {
    app.wm.close_now(state.sdl_window);
  }
  app.windows.erase(found);
}

std::vector<Window*> App::windows() const {
  std::vector<Window*> out;
  out.reserve(state_->windows.size());
  for (const std::unique_ptr<Window>& window : state_->windows) {
    out.push_back(window.get());
  }
  return out;
}

Window* App::find(WindowId id) const {
  for (const std::unique_ptr<Window>& window : state_->windows) {
    if (!window->closed() && window->id() == id) {
      return window.get();
    }
  }
  return nullptr;
}

Expected<void, AppError> App::add_font(const std::string& directory,
                                       const std::string& family) {
  AppState& app = *state_;
  // The scan happens once per app: a second call reuses the SAME catalog
  // (FontCatalog is a handle to one reference-counted table, per its own
  // header comment) rather than re-scanning `directory` a second time -
  // this `directory` argument is therefore ignored on every call after the
  // first.
  if (app.fonts_implicit && !directory.empty()) {
    // Only the implicit OS default was registered so far (an earlier window): the
    // first explicit directory still replaces it; open windows keep their copy.
    app.fonts.reset();
    app.default_font = FontId{};
    app.default_is_implicit = false;
    app.fonts_implicit = false;
  }
  if (!app.fonts.has_value()) {
    Expected<FontCatalog, FontError> scanned = FontCatalog::scan(directory);
    if (!scanned) {
      // The app keeps working: the OS default font is registered instead.
      ensure_default_font(app);
      return Unexpected(AppError{Status::kInvalidArgument, scanned.error().message});
    }
    app.fonts = std::move(scanned).value();
  }
  app.fonts_implicit = false;

  // `family` may be a candidate list ("A, B, C"): the first that exists wins.
  std::string_view rest = family;
  std::string last_error;
  bool any = false;
  do {
    const std::size_t comma = rest.find(',');
    const std::string name{trim_family(rest.substr(0, comma))};
    rest = comma == std::string_view::npos ? std::string_view{} : rest.substr(comma + 1);
    if (name.empty() && !family.empty() && comma != std::string_view::npos) {
      continue;
    }
    const Expected<FontId, FontError> added = app.fonts->add(name, false);
    if (added) {
      if (!app.default_font.is_valid() || app.default_is_implicit) {
        app.default_font = added.value();
        app.default_is_implicit = false;
      }
      return {};
    }
    last_error = added.error().message;
    any = true;
  } while (!rest.empty());
  (void)any;

  // Nothing exists: keep the error code, tell the user once, and fall back
  // to the OS default (the app keeps working).
  ensure_default_font(app);
  FontCatalog::warn_missing_family(family, app.fonts->family_name(app.default_font));
  return Unexpected(AppError{Status::kInvalidArgument, last_error});
}

Expected<void, AppError> App::add_font_memory(const void* bytes, std::size_t size,
                                              const std::string& alias) {
  AppState& app = *state_;
  if (!app.fonts.has_value()) {
    Expected<FontCatalog, FontError> system = FontCatalog::scan(std::string());
    if (!system) {
      return Unexpected(AppError{Status::kInvalidArgument, system.error().message});
    }
    app.fonts = std::move(system).value();
  }
  app.fonts_implicit = false;
  const Expected<FontId, FontError> added = app.fonts->add_memory(bytes, size, alias);
  if (!added) {
    return Unexpected(AppError{Status::kInvalidArgument, added.error().message});
  }
  if (!app.default_font.is_valid() || app.default_is_implicit) {
    app.default_font = added.value();
    app.default_is_implicit = false;
  }
  return {};
}

void App::set_reduced_motion(bool enabled) {
  state_->reduced_motion = enabled;
  for (const std::unique_ptr<Window>& window : state_->windows) {
    window->impl().animation.set_reduced_motion(enabled);
  }
}

bool App::reduced_motion() const {
  return state_->reduced_motion;
}

void App::set_clock(std::function<AnimTime()> clock) {
  state_->clock = std::move(clock);
}

TimerId App::add_timer(int delay_ms, bool repeat) {
  return state_->wm.add_timer(delay_ms, repeat);
}

bool App::cancel_timer(TimerId id) {
  return state_->wm.cancel_timer(id);
}

Waker App::waker() const {
  return Waker(&state_->wm);
}

WindowManager& App::window_manager() {
  return state_->wm;
}

FontCatalog* App::fonts() {
  return state_->fonts.has_value() ? &*state_->fonts : nullptr;
}

ImageCatalog& App::images() {
  return state_->images;
}

Expected<ImageId, AppError> App::load_image(const std::uint8_t* bytes, std::size_t size,
                                            std::optional<Color> svg_tint) {
  if (bytes == nullptr || size == 0) {
    return Unexpected(AppError{Status::kInvalidArgument, "load_image: no bytes"});
  }
  SvgOptions options;
  options.tint = svg_tint;
  auto decoded = state_->images.decode_any(bytes, size, options);
  if (!decoded) {
    return Unexpected(AppError{Status::kInvalidArgument, decoded.error().message});
  }
  return decoded.value();
}

Expected<ImageId, AppError> App::load_image_file(const std::string& path,
                                                 std::optional<Color> svg_tint) {
  SvgOptions options;
  options.tint = svg_tint;
  auto decoded = state_->images.decode_file(path, options);
  if (!decoded) {
    return Unexpected(AppError{Status::kInvalidArgument, decoded.error().message});
  }
  return decoded.value();
}

}  // namespace dg

namespace dg {
FontId App::default_font() const { return state_->default_font; }
}  // namespace dg
