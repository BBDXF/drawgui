// The SDL3 backing for dg::WindowManager: several real OS windows at once,
// and the event routing that keeps them independent of one another.
//
// This file was written before the public header was, and the header says
// only what this file turned out to need. That order is the point - the
// previous attempt at a platform layer wrote twelve abstract headers against
// design.md and never ran any of them, so nothing ever disproved a field.
//
// There is no abstract base here and no vtable. A second backend is not
// anticipated in code; when one is written it will be measured first, and
// whatever the two genuinely share will be extracted then.
//
// Deliberately no renderer and no GL context. Painting goes through the
// window's own surface (SDL_GetWindowSurface / SDL_UpdateWindowSurfaceRects),
// which is the smallest thing that can put pixels on screen.
// SDL_CreateRenderer would pick an OpenGL backend on Linux and thereby decide,
// silently, how Skia attaches.
//
// present() is the whole of the Skia integration on this side, and it knows
// nothing about Skia: it takes an address, a shape, a stride and a channel
// order. The graphics layer owns the rasterizer and hands over finished
// bytes. That is the same direction the ownership ran in the deleted
// FrameTarget design, without the abstract base class it did not need.

#include "drawgui/window/window_manager.h"

#include <SDL3/SDL.h>

#include "drawgui/widget/click_counter.h"

#include <algorithm>
#include <array>
#include <bit>
#include <clocale>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <limits>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#ifdef _WIN32
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

namespace dg {
namespace {

constexpr std::size_t kBytesPerPixel = 4;

// SDL names a pixel format by the layout of the packed 32-bit word, so
// XRGB8888 means blue in the lowest-addressed byte only on a little-endian
// machine. Every platform in design.md section 3.2 is little-endian, and
// present() copies bytes rather than words, so the assumption is asserted at
// compile time instead of being handled: a big-endian port would otherwise
// swap red and blue in every frame and pass every test that does not look at
// a pixel.
static_assert(std::endian::native == std::endian::little,
              "present() copies BGRA bytes straight into an SDL XRGB8888 surface, which is "
              "only the same layout on a little-endian machine");

bool is_bgra8888(SDL_PixelFormat format) {
  return format == SDL_PIXELFORMAT_XRGB8888 || format == SDL_PIXELFORMAT_ARGB8888;
}

// One window and everything that has to die with it.
//
// The SDL_WindowID is stored rather than derived from the pointer on demand,
// because it is the only handle that stays meaningful once SDL_DestroyWindow
// has run: an event already sitting in the queue still names the id, and this
// entry is gone by then. Looking the id up and finding nothing is how a stale
// event is recognised.
struct OwnedWindow {
  SDL_WindowID sdl_id = 0;
  SDL_Window* window = nullptr;
  Color fill;

  // Cleared by the first present(). Until then the window shows its flat
  // WindowSpec::fill and repaints itself on exposure; afterwards the owner's
  // pixels are the truth and repainting over them with a colour would erase
  // the frame it just drew.
  bool shows_fill = true;

  // WindowSpec::cancellable_close, carried per-window - dispatch()'s
  // SDL_EVENT_WINDOW_CLOSE_REQUESTED case reads this to decide whether a
  // close request destroys the window immediately (false, every window's
  // behaviour before 7-5b) or surfaces through PumpResult::close_requested
  // instead, leaving the window open until close_now() is called.
  bool cancellable_close = false;

  // The physical size last reported through WindowEventKind::kResized (or
  // the size at open()). SDL reports a pixel-size change at creation and on
  // every no-op resize request; comparing against this is what keeps
  // kResized meaning "the size is now different".
  PixelSize reported_size;

  // HiDPI. forced_scale > 0 wins over everything (DRAWGUI_SCALE or
  // set_scale_override()). Otherwise the scale is SDL's pixel density, except
  // when the platform reports density 1 on a scaled display (X11): then
  // use_display_scale makes it follow SDL_GetWindowDisplayScale().
  float forced_scale = 0.0F;
  bool use_display_scale = false;

  // WindowManager::set_cursor() / set_cursor_override(). Never kAuto.
  Cursor cursor = Cursor::kDefault;
  std::optional<Cursor> cursor_override;

  [[nodiscard]] Cursor effective_cursor() const { return cursor_override.value_or(cursor); }

  // set_hit_test(); read by sdl_hit_test() below.
  WindowHitTest hit_test;
};

SDL_HitTestResult to_sdl_hit(WindowHit hit) {
  switch (hit) {
    case WindowHit::kNormal: return SDL_HITTEST_NORMAL;
    case WindowHit::kDraggable: return SDL_HITTEST_DRAGGABLE;
    case WindowHit::kResizeTopLeft: return SDL_HITTEST_RESIZE_TOPLEFT;
    case WindowHit::kResizeTop: return SDL_HITTEST_RESIZE_TOP;
    case WindowHit::kResizeTopRight: return SDL_HITTEST_RESIZE_TOPRIGHT;
    case WindowHit::kResizeRight: return SDL_HITTEST_RESIZE_RIGHT;
    case WindowHit::kResizeBottomRight: return SDL_HITTEST_RESIZE_BOTTOMRIGHT;
    case WindowHit::kResizeBottom: return SDL_HITTEST_RESIZE_BOTTOM;
    case WindowHit::kResizeBottomLeft: return SDL_HITTEST_RESIZE_BOTTOMLEFT;
    case WindowHit::kResizeLeft: return SDL_HITTEST_RESIZE_LEFT;
  }
  return SDL_HITTEST_NORMAL;
}

SDL_SystemCursor to_system_cursor(Cursor cursor) {
  switch (cursor) {
    case Cursor::kAuto:
    case Cursor::kDefault:
      return SDL_SYSTEM_CURSOR_DEFAULT;
    case Cursor::kPointer:
      return SDL_SYSTEM_CURSOR_POINTER;
    case Cursor::kText:
      return SDL_SYSTEM_CURSOR_TEXT;
    case Cursor::kCrosshair:
      return SDL_SYSTEM_CURSOR_CROSSHAIR;
    case Cursor::kMove:
      return SDL_SYSTEM_CURSOR_MOVE;
    case Cursor::kNotAllowed:
      return SDL_SYSTEM_CURSOR_NOT_ALLOWED;
    case Cursor::kWait:
      return SDL_SYSTEM_CURSOR_WAIT;
    case Cursor::kProgress:
      return SDL_SYSTEM_CURSOR_PROGRESS;
    case Cursor::kResizeEw:
      return SDL_SYSTEM_CURSOR_EW_RESIZE;
    case Cursor::kResizeNs:
      return SDL_SYSTEM_CURSOR_NS_RESIZE;
    case Cursor::kResizeNwse:
      return SDL_SYSTEM_CURSOR_NWSE_RESIZE;
    case Cursor::kResizeNesw:
      return SDL_SYSTEM_CURSOR_NESW_RESIZE;
  }
  return SDL_SYSTEM_CURSOR_DEFAULT;
}

Cursor normalized(Cursor cursor) {
  return cursor == Cursor::kAuto ? Cursor::kDefault : cursor;
}

// SDL reports failure as false or nullptr and leaves the reason in
// SDL_GetError(). Losing that string is what turns "window creation failed"
// into an afternoon, so it is carried out to the caller verbatim.
std::string sdl_failure(std::string_view call) {
  std::string message{call};
  message += " failed";
  const char* detail = SDL_GetError();
  if (detail != nullptr && *detail != '\0') {
    message += ": ";
    message += detail;
  }
  return message;
}

// Best effort, and no error to report: the only way this fails in practice is
// a window that is being destroyed or has no surface yet, and in both cases
// the next exposure repaints it.
void paint(const OwnedWindow& owned) {
  if (!owned.shows_fill) {
    return;
  }
  SDL_Surface* surface = SDL_GetWindowSurface(owned.window);
  if (surface == nullptr) {
    return;
  }
  const Uint32 colour =
      SDL_MapSurfaceRGB(surface, owned.fill.red(), owned.fill.green(), owned.fill.blue());
  if (SDL_FillSurfaceRect(surface, nullptr, colour)) {
    SDL_UpdateWindowSurface(owned.window);
  }
}

// Intersection of a caller's dirty region with the window it is being copied
// into. Done here rather than trusted, because the caller's idea of the
// window size is one pump() out of date whenever a resize is in flight, and
// an unclipped copy of a stale rectangle is a heap overflow.
PixelRect clip_to(const PixelRect& dirty, int width, int height) {
  return intersect(dirty, PixelRect{0, 0, width, height});
}

// SDL reports pointer positions in LOGICAL window coordinates and this library
// speaks physical framebuffer pixels everywhere else. The two differ by the
// window's pixel density on a scaled display, and a pointer that is off by
// that factor lands near widgets rather than on them - a defect that is
// invisible at density 1, which is every developer machine that has not been
// tested on a second monitor.
//
// Floored rather than rounded: a coordinate names the pixel it is inside, and
// rounding would make the upper half of the last row belong to the row after
// it, which does not exist.
PixelPoint to_physical(SDL_Window* window, float x, float y) {
  const float density = SDL_GetWindowPixelDensity(window);
  const float scale = density > 0.0F ? density : 1.0F;
  return PixelPoint{static_cast<int>(std::floor(x * scale)),
                    static_cast<int>(std::floor(y * scale))};
}

// Only the keys this engine's editing intents consume - see Key's own
// comment for why an unrecognised key becomes kOther rather than a bespoke
// enumerator.
Key to_key(SDL_Keycode keycode) {
  switch (keycode) {
    case SDLK_LEFT:
      return Key::kLeft;
    case SDLK_RIGHT:
      return Key::kRight;
    case SDLK_HOME:
      return Key::kHome;
    case SDLK_END:
      return Key::kEnd;
    case SDLK_BACKSPACE:
      return Key::kBackspace;
    case SDLK_DELETE:
      return Key::kDelete;
    case SDLK_ESCAPE:
      return Key::kEscape;
    case SDLK_TAB:
      return Key::kTab;
    case SDLK_UP:
      return Key::kUp;
    case SDLK_DOWN:
      return Key::kDown;
    case SDLK_RETURN:
    case SDLK_KP_ENTER:
      return Key::kEnter;
    case SDLK_PAGEUP:
      return Key::kPageUp;
    case SDLK_PAGEDOWN:
      return Key::kPageDown;
    default:
      return Key::kOther;
  }
}

SDL_Keycode from_key(Key key) {
  switch (key) {
    case Key::kLeft:
      return SDLK_LEFT;
    case Key::kRight:
      return SDLK_RIGHT;
    case Key::kHome:
      return SDLK_HOME;
    case Key::kEnd:
      return SDLK_END;
    case Key::kBackspace:
      return SDLK_BACKSPACE;
    case Key::kDelete:
      return SDLK_DELETE;
    case Key::kEscape:
      return SDLK_ESCAPE;
    case Key::kTab:
      return SDLK_TAB;
    case Key::kUp:
      return SDLK_UP;
    case Key::kDown:
      return SDLK_DOWN;
    case Key::kEnter:
      return SDLK_RETURN;
    case Key::kPageUp:
      return SDLK_PAGEUP;
    case Key::kPageDown:
      return SDLK_PAGEDOWN;
    case Key::kOther:
      break;
  }
  return SDLK_UNKNOWN;
}

// SDL_Keymod -> dg::Modifier (design.md section 5.5.1). `Mod` is Linux's own
// Ctrl per that section ("Mod 是 macOS 的 Cmd，其它平台的 Ctrl") - this
// backend is Linux-only (this file's own top comment), so the substitution
// this project's generator otherwise performs at label-text time
// (chord.h's mod_label()) is simply which physical key IS `Mod` here, done
// once at the one place a real SDL_Keymod ever reaches this engine. Only
// the three modifiers dg::Modifier itself names are read - Caps/Num/Scroll/
// Level5/AltGr/GUI carry no bit in dg::Modifier because nothing in
// input/shortcuts.toml binds against them.
Modifier to_modifier(SDL_Keymod sdl_mods) {
  Modifier mods = Modifier::kNone;
  if ((sdl_mods & SDL_KMOD_CTRL) != 0) {
    mods = mods | Modifier::kMod;
  }
  if ((sdl_mods & SDL_KMOD_SHIFT) != 0) {
    mods = mods | Modifier::kShift;
  }
  if ((sdl_mods & SDL_KMOD_ALT) != 0) {
    mods = mods | Modifier::kAlt;
  }
  return mods;
}

// SDL_Keycode -> LogicalKey, covering exactly the keys
// input/shortcuts.toml's bindings reference (LogicalKey's own generated
// header lists them). Same shape as to_key() above: SDL_Keycode is an open,
// platform-defined set, so `default:` is what reports "no shortcut key"
// here, the same way to_key()'s own `default:` reports "no editing intent" -
// LogicalKey itself is the closed side of this mapping, not this switch's
// input.
struct SdlKeyEntry {
  SDL_Keycode keycode;
  LogicalKey key;
};

// Generated by tools/gen_shortcuts.py from input/shortcuts.toml's keys.
constexpr auto kSdlKeys = std::to_array<SdlKeyEntry>({
#include "platform/sdl3/sdl_key_table.generated.inc"
});

LogicalKey to_logical_key(SDL_Keycode keycode) {
  for (const SdlKeyEntry& entry : kSdlKeys) {
    if (entry.keycode == keycode) {
      return entry.key;
    }
  }
  return LogicalKey::kInvalid;
}

// dg::Modifier -> SDL_Keymod, the reverse of to_modifier() above -
// post_logical_key()'s own real caller for a non-kNone `mods` (8-4's real
// end-to-end clipboard check, examples/12_text_input) is what makes this
// worth building now, the identical "a real caller is what justifies the
// reverse mapping" precedent from_logical_key() below already sets for
// LogicalKey itself. Only the three bits dg::Modifier carries are
// translated; SDL_Keymod's own other bits (Caps/Num/GUI/...) have no
// source in a `Modifier` value to set them from.
SDL_Keymod from_modifier(Modifier mods) {
  SDL_Keymod sdl_mods = SDL_KMOD_NONE;
  if (has(mods, Modifier::kMod)) {
    sdl_mods = static_cast<SDL_Keymod>(sdl_mods | SDL_KMOD_CTRL);
  }
  if (has(mods, Modifier::kShift)) {
    sdl_mods = static_cast<SDL_Keymod>(sdl_mods | SDL_KMOD_SHIFT);
  }
  if (has(mods, Modifier::kAlt)) {
    sdl_mods = static_cast<SDL_Keymod>(sdl_mods | SDL_KMOD_ALT);
  }
  return sdl_mods;
}

// LogicalKey -> SDL_Keycode, from_key()'s own shape, over the identical
// set to_logical_key() maps in the other direction - post_logical_key()'s
// own real caller (8-3c's keyboard-scrolling check, examples/10_scrolling)
// is what makes this worth building now: PageUp/PageDown have no `Key`
// (this file's own editing-intent enum) enumerator at all, so post_key()'s
// existing `from_key()` cannot drive them onto the platform's own event
// queue. `kInvalid` falls to `SDLK_UNKNOWN`, the same "no real key behind
// this value" answer `from_key(Key::kOther)` already gives for itself.
SDL_Keycode from_logical_key(LogicalKey key) {
  for (const SdlKeyEntry& entry : kSdlKeys) {
    if (entry.key == key) {
      return entry.keycode;
    }
  }
  return SDLK_UNKNOWN;
}

// PointerButton <-> SDL_BUTTON_*. std::nullopt is what X1/X2 ("back"/"forward") map to - still
// dropped, unchanged from before this slice, matching the file's own
// existing "only a primary-button event survives" comment at the one call
// site that reads this (dispatch()'s SDL_EVENT_MOUSE_BUTTON_DOWN/UP case).
std::optional<PointerButton> to_pointer_button(Uint8 sdl_button) {
  switch (sdl_button) {
    case SDL_BUTTON_LEFT:
      return PointerButton::kPrimary;
    case SDL_BUTTON_RIGHT:
      return PointerButton::kSecondary;
    case SDL_BUTTON_MIDDLE:
      return PointerButton::kMiddle;
    default:
      return std::nullopt;
  }
}

Uint8 from_pointer_button(PointerButton button) {
  switch (button) {
    case PointerButton::kPrimary:
      return SDL_BUTTON_LEFT;
    case PointerButton::kSecondary:
      return SDL_BUTTON_RIGHT;
    case PointerButton::kMiddle:
      return SDL_BUTTON_MIDDLE;
  }
  return SDL_BUTTON_LEFT;
}

std::optional<SDL_EventType> to_sdl_window_event(WindowEventKind kind) {
  switch (kind) {
    case WindowEventKind::kMinimized:
      return SDL_EVENT_WINDOW_MINIMIZED;
    case WindowEventKind::kMaximized:
      return SDL_EVENT_WINDOW_MAXIMIZED;
    case WindowEventKind::kRestored:
      return SDL_EVENT_WINDOW_RESTORED;
    case WindowEventKind::kFocusGained:
      return SDL_EVENT_WINDOW_FOCUS_GAINED;
    case WindowEventKind::kFocusLost:
      return SDL_EVENT_WINDOW_FOCUS_LOST;
    case WindowEventKind::kEnteredFullscreen:
      return SDL_EVENT_WINDOW_ENTER_FULLSCREEN;
    case WindowEventKind::kLeftFullscreen:
      return SDL_EVENT_WINDOW_LEAVE_FULLSCREEN;
    case WindowEventKind::kResized:
    case WindowEventKind::kMoved:
      break;
  }
  return std::nullopt;
}

// The payload-free window events, by SDL type. kResized and kMoved carry
// data and are handled where they are dispatched.
std::optional<WindowEventKind> to_window_event_kind(Uint32 sdl_type) {
  switch (sdl_type) {
    case SDL_EVENT_WINDOW_MINIMIZED:
      return WindowEventKind::kMinimized;
    case SDL_EVENT_WINDOW_MAXIMIZED:
      return WindowEventKind::kMaximized;
    case SDL_EVENT_WINDOW_RESTORED:
      return WindowEventKind::kRestored;
    case SDL_EVENT_WINDOW_FOCUS_GAINED:
      return WindowEventKind::kFocusGained;
    case SDL_EVENT_WINDOW_FOCUS_LOST:
      return WindowEventKind::kFocusLost;
    case SDL_EVENT_WINDOW_ENTER_FULLSCREEN:
      return WindowEventKind::kEnteredFullscreen;
    case SDL_EVENT_WINDOW_LEAVE_FULLSCREEN:
      return WindowEventKind::kLeftFullscreen;
    default:
      return std::nullopt;
  }
}

// SDL's X11 backend converts a title through the process's LC_CTYPE before
// it sets _NET_WM_NAME. A program that never calls setlocale() runs in the
// "C" locale, where some UTF-8 (an em dash, for one) fails that conversion,
// and SDL then leaves the old title on screen while SDL_GetWindowTitle()
// reports the new one. Run `call` under a UTF-8 LC_CTYPE, restored after.
template <typename Call>
auto with_utf8_ctype(Call call) {
  const char* driver = SDL_GetCurrentVideoDriver();
  const char* current = std::setlocale(LC_CTYPE, nullptr);
  const std::string saved = current != nullptr ? current : "C";
  const bool utf8 = saved.find("UTF-8") != std::string::npos ||
                    saved.find("utf8") != std::string::npos;
  if (driver == nullptr || std::strcmp(driver, "x11") != 0 || utf8 ||
      (std::setlocale(LC_CTYPE, "C.UTF-8") == nullptr &&
       std::setlocale(LC_CTYPE, "en_US.UTF-8") == nullptr)) {
    return call();
  }
  auto result = call();
  std::setlocale(LC_CTYPE, saved.c_str());
  return result;
}

// SDL_CreateWindow plus everything WindowSpec asks for beyond a title and a
// size. Shared by open() and open_dialog(); a limit the platform rejects
// fails the open rather than leaving a window without it.
Expected<SDL_Window*, WindowError> create_sdl_window(const WindowSpec& spec) {
  // HIGH_PIXEL_DENSITY: without it SDL (and Windows, via DPI virtualisation)
  // upscales a 1x framebuffer, which is what makes text blurry on a scaled
  // display. With it the window surface is in device pixels.
  const SDL_WindowFlags flags =
      SDL_WINDOW_HIGH_PIXEL_DENSITY | (spec.resizable ? SDL_WINDOW_RESIZABLE : 0) |
      (spec.borderless ? SDL_WINDOW_BORDERLESS : 0);
  SDL_Window* window = with_utf8_ctype(
      [&] { return SDL_CreateWindow(spec.title.c_str(), spec.width, spec.height, flags); });
  if (window == nullptr) {
    return Unexpected{WindowError{sdl_failure("SDL_CreateWindow")}};
  }
  if ((spec.min_width != 0 || spec.min_height != 0) &&
      !SDL_SetWindowMinimumSize(window, spec.min_width, spec.min_height)) {
    WindowError error{sdl_failure("SDL_SetWindowMinimumSize")};
    SDL_DestroyWindow(window);
    return Unexpected{std::move(error)};
  }
  if ((spec.max_width != 0 || spec.max_height != 0) &&
      !SDL_SetWindowMaximumSize(window, spec.max_width, spec.max_height)) {
    WindowError error{sdl_failure("SDL_SetWindowMaximumSize")};
    SDL_DestroyWindow(window);
    return Unexpected{std::move(error)};
  }
  return window;
}

// DRAWGUI_DEBUG_WINDOW=1: stderr trace of window events, sizes, scales and
// hit tests (see doc/guide/debugging window diagnostics).
bool debug_window() {
  static const bool on = [] {
    const char* v = std::getenv("DRAWGUI_DEBUG_WINDOW");
    return v != nullptr && *v != '\0' && *v != '0';
  }();
  return on;
}

void log_window(SDL_Window* window, const char* what) {
  int w = 0;
  int h = 0;
  int pw = 0;
  int ph = 0;
  SDL_GetWindowSize(window, &w, &h);
  SDL_GetWindowSizeInPixels(window, &pw, &ph);
  const SDL_Surface* surface = SDL_GetWindowSurface(window);
  std::fprintf(stderr,
               "drawgui window: %s size=%dx%d px=%dx%d density=%.3f display_scale=%.3f "
               "surface=%dx%d flags=0x%llx\n",
               what, w, h, pw, ph, static_cast<double>(SDL_GetWindowPixelDensity(window)),
               static_cast<double>(SDL_GetWindowDisplayScale(window)), surface != nullptr ? surface->w : -1,
               surface != nullptr ? surface->h : -1,
               static_cast<unsigned long long>(SDL_GetWindowFlags(window)));
}

PixelSize pixel_size_of(SDL_Window* window) {
  int width = 0;
  int height = 0;
  SDL_GetWindowSizeInPixels(window, &width, &height);
  return PixelSize{width, height};
}

float density_of(SDL_Window* window) {
  const float density = SDL_GetWindowPixelDensity(window);
  return density > 0.0F ? density : 1.0F;
}

// DRAWGUI_SCALE=1.5 forces a scale (test / demo hook); 0 when unset or junk.
float env_forced_scale() {
  const char* text = std::getenv("DRAWGUI_SCALE");
  if (text == nullptr) {
    return 0.0F;
  }
  char* end = nullptr;
  const float value = std::strtof(text, &end);
  return (end != text && value >= 0.5F && value <= 8.0F) ? value : 0.0F;
}

float scale_of(const OwnedWindow& entry) {
  if (entry.forced_scale > 0.0F) {
    return entry.forced_scale;
  }
  if (entry.use_display_scale) {
    const float display = SDL_GetWindowDisplayScale(entry.window);
    return display > 0.0F ? display : 1.0F;
  }
  return density_of(entry.window);
}

// Decides where a new window's scale comes from and, when the pixel density
// is not the scale, resizes it so the LOGICAL size the caller asked for holds.
void apply_initial_scale(OwnedWindow& entry, const WindowSpec& spec) {
  entry.forced_scale = env_forced_scale();
  const float density = density_of(entry.window);
  if (entry.forced_scale <= 0.0F && density <= 1.001F) {
    const float display = SDL_GetWindowDisplayScale(entry.window);
    entry.use_display_scale = display > 1.001F;
  }
  const float scale = scale_of(entry);
  if (std::fabs(scale - density) < 0.001F) {
    return;
  }
  const float points = scale / density;
  SDL_SetWindowSize(entry.window, static_cast<int>(std::ceil(static_cast<float>(spec.width) * points)),
                    static_cast<int>(std::ceil(static_cast<float>(spec.height) * points)));
  if (spec.min_width != 0 || spec.min_height != 0) {
    SDL_SetWindowMinimumSize(entry.window, static_cast<int>(std::ceil(static_cast<float>(spec.min_width) * points)),
                             static_cast<int>(std::ceil(static_cast<float>(spec.min_height) * points)));
  }
  if (spec.max_width != 0 || spec.max_height != 0) {
    SDL_SetWindowMaximumSize(entry.window, static_cast<int>(std::ceil(static_cast<float>(spec.max_width) * points)),
                             static_cast<int>(std::ceil(static_cast<float>(spec.max_height) * points)));
  }
  entry.reported_size = pixel_size_of(entry.window);
}

}  // namespace

// The whole of the manager's state. Its destructor is the only place windows
// and the video subsystem are released, so a moved-from WindowManager - whose
// unique_ptr is null - releases nothing, and the moved-to one releases
// everything exactly once.
namespace {
// Userdata of one tray entry callback (see WindowManager::tray_set_menu()).
struct TrayCb {
  std::vector<WindowManager::TrayActivation>* sink = nullptr;
  Uint32 event_type = 0;
  std::int32_t id = 0;
};
}  // namespace

namespace {
// File-dialog results from SDL's callback thread (see WindowManager::Impl).
struct DialogMailbox {
  std::mutex mutex;
  std::vector<FileDialogResult> results;
  Uint32 event_type = 0;
};
}  // namespace

struct WindowManager::Impl {
  Impl() = default;
  Impl(const Impl&) = delete;
  Impl& operator=(const Impl&) = delete;
  Impl(Impl&&) = delete;
  Impl& operator=(Impl&&) = delete;

  ~Impl() {
    if (tray != nullptr) {
      SDL_DestroyTray(tray);
    }
    for (const OwnedWindow& owned : windows) {
      SDL_DestroyWindow(owned.window);
    }
    for (std::size_t i = 0; i < system_cursors.size(); ++i) {
      if (system_cursors[i] != nullptr && owned_cursors[i]) {
        SDL_DestroyCursor(system_cursors[i]);
      }
    }
    SDL_Quit();
  }

  [[nodiscard]] std::vector<OwnedWindow>::iterator find(SDL_WindowID sdl_id) {
    return std::find_if(windows.begin(), windows.end(),
                        [sdl_id](const OwnedWindow& owned) { return owned.sdl_id == sdl_id; });
  }

  // Destroys one window and forgets it. Every other window is untouched -
  // this is the operation the whole file exists to get right.
  void close(std::vector<OwnedWindow>::iterator entry) {
    if (pointer_window == entry->sdl_id) {
      pointer_window = 0;
    }
    if (captured_window == entry->sdl_id) {
      release_capture();
    }
    SDL_DestroyWindow(entry->window);
    windows.erase(entry);
  }

  static bool debug_cursor() {
    static const bool on = [] {
      const char* v = std::getenv("DRAWGUI_DEBUG_CURSOR");
      return v != nullptr && *v != '\0' && *v != '0';
    }();
    return on;
  }
  // DRAWGUI_CURSOR=off leaves the platform cursor completely alone.
  static bool cursor_disabled() {
    static const bool off = [] {
      const char* v = std::getenv("DRAWGUI_CURSOR");
      return v != nullptr && (std::strcmp(v, "off") == 0 || std::strcmp(v, "0") == 0);
    }();
    return off;
  }

  // Created on first use and kept until shutdown; a shape the platform
  // cannot make is tried once and then remembered as missing, so a driver
  // with no cursors (SDL's dummy one) is not asked again on every move.
  [[nodiscard]] SDL_Cursor* system_cursor(Cursor cursor) {
    const auto index = static_cast<std::size_t>(cursor);
    if (!cursor_tried[index]) {
      cursor_tried[index] = true;
      if (cursor == Cursor::kDefault || cursor == Cursor::kAuto) {
        // The platform's own arrow; owned by SDL, never destroyed by us.
        system_cursors[index] = SDL_GetDefaultCursor();
      } else {
        system_cursors[index] = SDL_CreateSystemCursor(to_system_cursor(cursor));
        owned_cursors[index] = system_cursors[index] != nullptr;
      }
      if (debug_cursor()) {
        std::fprintf(stderr, "drawgui cursor: create %zu -> %p (%s)\n", index,
                     static_cast<void*>(system_cursors[index]),
                     system_cursors[index] != nullptr ? "ok" : SDL_GetError());
      }
    }
    return system_cursors[index];
  }

  // Puts `owned`'s cursor on screen if the pointer is in it (or has not been
  // seen in any window yet) and it differs from what is already showing.
  void apply_cursor(const OwnedWindow& owned) {
    if (pointer_window != 0 && pointer_window != owned.sdl_id) {
      return;
    }
    const Cursor wanted = owned.effective_cursor();
    if (shown_cursor == wanted) {
      return;
    }
    shown_cursor = wanted;
    ++cursor_switches;
    if (cursor_disabled()) {
      return;
    }
    SDL_Cursor* cursor = system_cursor(wanted);
    if (cursor == nullptr) {
      cursor = SDL_GetDefaultCursor();  // never leave a blank/unknown shape
    }
    if (cursor != nullptr) {
      const bool ok = SDL_SetCursor(cursor);
      if (debug_cursor()) {
        std::fprintf(stderr, "drawgui cursor: set %p -> %d (%s) visible=%d\n",
                     static_cast<void*>(cursor), ok ? 1 : 0, ok ? "" : SDL_GetError(),
                     SDL_CursorVisible() ? 1 : 0);
      }
    }
  }

  void pointer_entered(const OwnedWindow& owned) {
    if (pointer_window == owned.sdl_id) {
      return;
    }
    pointer_window = owned.sdl_id;
    apply_cursor(owned);
  }

  // Handles one event and records what the caller now has to do about it.
  void dispatch(const SDL_Event& event, PumpResult& result) {
    // A registered type is not a constant, so it cannot be a case label.
    if (user_event_type != 0 && event.type == user_event_type) {
      dispatch_user(event, result);
      return;
    }
    if (debug_window() && event.type >= SDL_EVENT_WINDOW_FIRST &&
        event.type <= SDL_EVENT_WINDOW_LAST) {
      SDL_Window* w = SDL_GetWindowFromID(event.window.windowID);
      if (w != nullptr) {
        char what[64];
        std::snprintf(what, sizeof what, "event=%u d1=%d d2=%d", static_cast<unsigned>(event.type),
                      event.window.data1, event.window.data2);
        log_window(w, what);
      }
    }
    switch (event.type) {
      case SDL_EVENT_WINDOW_CLOSE_REQUESTED: {
        const SDL_WindowID sdl_id = event.window.windowID;
        const auto entry = find(sdl_id);
        // Not an error. SDL keeps delivering events that were queued before
        // the window was destroyed, and request_close() is allowed to be
        // called twice; both arrive here as an id nobody owns.
        if (entry != windows.end()) {
          if (entry->cancellable_close) {
            // Left open on purpose (WindowSpec::cancellable_close,
            // design.md section 5.2's cancellable on_close_request) - the
            // caller decides via close_now() below, not this dispatch loop.
            result.close_requested.push_back(WindowId{sdl_id});
          } else {
            close(entry);
            result.closed.push_back(WindowId{sdl_id});
          }
        }
        break;
      }
      case SDL_EVENT_MOUSE_MOTION: {
        const auto entry = find(event.motion.windowID);
        if (entry != windows.end()) {
          pointer_entered(*entry);
          const PixelPoint at = to_physical(entry->window, event.motion.x, event.motion.y);
          result.pointer.push_back(
              PointerEvent{WindowId{entry->sdl_id}, PointerAction::kMove, at.x, at.y});
        }
        break;
      }
      case SDL_EVENT_MOUSE_BUTTON_DOWN:
      case SDL_EVENT_MOUSE_BUTTON_UP:
        dispatch_button(event, result);
        break;
      case SDL_EVENT_WINDOW_MOUSE_ENTER: {
        const auto entry = find(event.window.windowID);
        if (entry != windows.end()) {
          pointer_entered(*entry);
        }
        break;
      }
      case SDL_EVENT_WINDOW_MOUSE_LEAVE: {
        const auto entry = find(event.window.windowID);
        if (entry != windows.end()) {
          // No position, deliberately: SDL does not report where the pointer
          // went, and inventing one would clear hover against a hit test of
          // the origin.
          result.pointer.push_back(
              PointerEvent{WindowId{entry->sdl_id}, PointerAction::kLeave});
        }
        break;
      }
      case SDL_EVENT_MOUSE_WHEEL: {
        const auto entry = find(event.wheel.windowID);
        if (entry != windows.end()) {
          // SDL_MOUSEWHEEL_FLIPPED means "natural scrolling" is off at the
          // OS level and the reported sign is already reversed from what a
          // normal wheel would produce - flip it back once here rather than
          // teach every consumer the platform's own convention.
          const float sign = event.wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -1.0F : 1.0F;
          const PixelPoint at =
              to_physical(entry->window, event.wheel.mouse_x, event.wheel.mouse_y);
          PointerEvent wheel{WindowId{entry->sdl_id}, PointerAction::kWheel, at.x, at.y};
          wheel.wheel_x = sign * event.wheel.x;
          wheel.wheel_y = sign * event.wheel.y;
          wheel.shift = (SDL_GetModState() & SDL_KMOD_SHIFT) != 0;
          result.pointer.push_back(wheel);
        }
        break;
      }
      case SDL_EVENT_KEY_DOWN:
      case SDL_EVENT_KEY_UP:
      case SDL_EVENT_TEXT_INPUT:
      case SDL_EVENT_TEXT_EDITING:
        // Split out to keep dispatch()'s own branching within this
        // project's cognitive-complexity budget - clang-tidy's
        // readability-function-cognitive-complexity measured this switch at
        // 31 against a threshold of 25 once these three cases joined it.
        dispatch_keyboard(event, result);
        break;
      case SDL_EVENT_TEXT_EDITING_CANDIDATES:
        // Read and dropped, named rather than silently falling to
        // `default:` below: on this
        // project's own measured platform, a real IME never sends this
        // event at all (it draws its own candidate window), and nothing
        // else in this codebase has ever needed a second, redundant
        // candidate-list UI to build against - the same "an enumerator/
        // event nothing consumes is a promise this engine does not keep"
        // policy PointerAction's own comment already states for a
        // non-primary mouse button.
        break;
      case SDL_EVENT_WINDOW_EXPOSED:
      case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
      case SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED:
        dispatch_repaint(event, result);
        break;
      case SDL_EVENT_WINDOW_HIT_TEST: {
#ifndef _WIN32
        // X11: posted when the platform takes a press on a drag region.
        // Windows: SDL posts it for EVERY WM_NCHITTEST (each mouse move over
        // the region), so counting it as a press made two quick moves toggle
        // maximize/restore. Windows handles the caption double-click itself
        // (HTCAPTION), so nothing is needed there.
        const auto entry = find(event.window.windowID);
        if (entry != windows.end()) {
          result.drag_presses.push_back(WindowId{entry->sdl_id});
        }
#endif
        break;
      }
      case SDL_EVENT_WINDOW_MOVED:
      case SDL_EVENT_WINDOW_MINIMIZED:
      case SDL_EVENT_WINDOW_MAXIMIZED:
      case SDL_EVENT_WINDOW_RESTORED:
      case SDL_EVENT_WINDOW_FOCUS_GAINED:
      case SDL_EVENT_WINDOW_FOCUS_LOST:
      case SDL_EVENT_WINDOW_ENTER_FULLSCREEN:
      case SDL_EVENT_WINDOW_LEAVE_FULLSCREEN:
        dispatch_window_state(event, result);
        break;
      case SDL_EVENT_DROP_BEGIN:
      case SDL_EVENT_DROP_POSITION:
      case SDL_EVENT_DROP_FILE:
      case SDL_EVENT_DROP_TEXT:
      case SDL_EVENT_DROP_COMPLETE:
        dispatch_drop(event, result);
        break;
      default:
        // SDL_EVENT_QUIT lands here on purpose. SDL raises it when the last
        // window goes away, which the caller already knows from
        // open_window_count(); acting on it would be a second, redundant way
        // to end the same loop.
        break;
    }
  }

  // An expose or a resize: either way the window needs a fresh frame. A
  // resize is additionally reported as kResized, but only when the size
  // really differs from the last one reported.
  void dispatch_button(const SDL_Event& event, PumpResult& result) {
    // X1/X2 ("back"/"forward") are still dropped here rather than
    // carried and ignored upstream - nothing routes them, matching
    // Key::kOther's identical policy. Left/Right/Middle all now survive:
    // PointerEvent::button is where a
    // caller tells them apart, not this dispatch loop.
    const std::optional<PointerButton> button = to_pointer_button(event.button.button);
    if (!button.has_value()) {
      return;
    }
    const auto entry = find(event.button.windowID);
    if (entry != windows.end()) {
      const PixelPoint at = to_physical(entry->window, event.button.x, event.button.y);
      const PointerAction action =
          event.button.down ? PointerAction::kDown : PointerAction::kUp;
      PointerEvent pointer_event{WindowId{entry->sdl_id}, action, at.x, at.y};
      pointer_event.button = *button;
      pointer_event.mods = to_modifier(SDL_GetModState());
      pointer_event.clicks = click_count(*button, event.button.down, event.button.clicks, at);
      result.pointer.push_back(pointer_event);
    }
    track_buttons(*button, event.button.down);
  }

  static void dispatch_user(const SDL_Event& event, PumpResult& result) {
    if (event.user.code == kWakeCode) {
      result.woken = true;
      return;
    }
    if (event.user.code == kDialogCode) {
      result.woken = true;
      return;  // pump() drains the mailbox after the loop
    }
    const auto low = std::bit_cast<std::uintptr_t>(event.user.data1);
    const auto high = std::bit_cast<std::uintptr_t>(event.user.data2);
    result.user_events.push_back((static_cast<std::uint64_t>(high) << 32U) |
                                 (static_cast<std::uint64_t>(low) & 0xFFFFFFFFU));
  }

  // The platform's count when it has one; otherwise this manager's own,
  // with ClickCounter's thresholds. A release repeats its press's count.
  int click_count(PointerButton button, bool down, Uint8 platform_clicks, PixelPoint at) {
    const auto index = static_cast<std::size_t>(button);
    if (down) {
      last_down_clicks[index] = platform_clicks > 0
                                    ? static_cast<int>(platform_clicks)
                                    : register_click(click_counters[index], at, clock());
      return last_down_clicks[index];
    }
    if (platform_clicks > 0) {
      return static_cast<int>(platform_clicks);
    }
    return last_down_clicks[index] > 0 ? last_down_clicks[index] : 1;
  }

  void track_buttons(PointerButton button, bool down) {
    const unsigned bit = 1U << static_cast<unsigned>(button);
    if (down) {
      buttons_held |= bit;
      return;
    }
    buttons_held &= ~bit;
    if (buttons_held == 0 && captured_window != 0) {
      release_capture();
    }
  }

  void release_capture() {
    captured_window = 0;
    SDL_CaptureMouse(false);
  }

  [[nodiscard]] AnimTime clock() const { return now_fn(); }

  // Pops every timer due at `now` into `result`, earliest first, and
  // reschedules the repeating ones one period after `now`.
  void fire_timers(PumpResult& result) {
    const AnimTime now = clock();
    std::vector<PendingTimer> due;
    std::erase_if(timers, [&](const PendingTimer& timer) {
      if (now < timer.due) {
        return false;
      }
      due.push_back(timer);
      return true;
    });
    std::sort(due.begin(), due.end(), [](const PendingTimer& lhs, const PendingTimer& rhs) {
      return lhs.due.ms != rhs.due.ms ? lhs.due.ms < rhs.due.ms : lhs.id < rhs.id;
    });
    for (PendingTimer& timer : due) {
      result.timers.push_back(TimerId{timer.id});
      if (timer.period_ms > 0) {
        timer.due = AnimTime{now.ms + timer.period_ms};
        timers.push_back(timer);
      }
    }
  }

  void dispatch_repaint(const SDL_Event& event, PumpResult& result) {
    const auto entry = find(event.window.windowID);
    if (entry == windows.end()) {
      return;
    }
    paint(*entry);
    result.needs_repaint.push_back(WindowId{entry->sdl_id});
    if (event.type != SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED) {
      return;
    }
    const PixelSize now{event.window.data1, event.window.data2};
    if (now == entry->reported_size) {
      return;
    }
    entry->reported_size = now;
    WindowEvent resized{WindowId{entry->sdl_id}, WindowEventKind::kResized};
    resized.width = now.width;
    resized.height = now.height;
    result.window_events.push_back(resized);
  }

  // Moves, minimize/maximize/restore, focus and fullscreen - split out of
  // dispatch() for the same complexity budget as dispatch_keyboard().
  void dispatch_window_state(const SDL_Event& event, PumpResult& result) {
    const auto entry = find(event.window.windowID);
    if (entry == windows.end()) {
      return;
    }
    const WindowId id{entry->sdl_id};
    if (event.type == SDL_EVENT_WINDOW_MOVED) {
      WindowEvent moved{id, WindowEventKind::kMoved};
      moved.x = event.window.data1;
      moved.y = event.window.data2;
      result.window_events.push_back(moved);
      return;
    }
    const std::optional<WindowEventKind> kind = to_window_event_kind(event.type);
    if (kind.has_value()) {
      result.window_events.push_back(WindowEvent{id, *kind});
    }
  }

  // SDL_EVENT_KEY_DOWN/UP and SDL_EVENT_TEXT_INPUT, split out of dispatch()'s
  // own switch - see the case's own comment for why.
  void dispatch_keyboard(const SDL_Event& event, PumpResult& result) {
    if (event.type == SDL_EVENT_TEXT_INPUT) {
      const auto entry = find(event.text.windowID);
      if (entry != windows.end() && event.text.text != nullptr) {
        result.text_input.push_back(TextInputEvent{WindowId{entry->sdl_id}, event.text.text});
      }
      return;
    }
    if (event.type == SDL_EVENT_TEXT_EDITING) {
      const auto entry = find(event.edit.windowID);
      if (entry != windows.end()) {
        const std::string text = event.edit.text != nullptr ? event.edit.text : std::string{};
        result.text_editing.push_back(TextEditingEvent{WindowId{entry->sdl_id}, text,
                                                       event.edit.start, event.edit.length});
      }
      return;
    }
    const Key key = to_key(event.key.key);
    const LogicalKey logical_key = to_logical_key(event.key.key);
    // Dropped only when NEITHER routing level names this key: no editing
    // intent (Key::kOther) AND no shortcut binding (LogicalKey::kInvalid) -
    // matching PointerAction's identical policy for a non-primary mouse
    // button, extended to two independent "does anything consume this"
    // questions instead of one. A letter key like 'C' is exactly the case
    // that now survives this check where it did not before 8-2: kOther as
    // an editing intent, but LogicalKey::kC as a shortcut key 8-3's router
    // will read.
    if (key == Key::kOther && logical_key == LogicalKey::kInvalid) {
      return;
    }
    const auto entry = find(event.key.windowID);
    if (entry == windows.end()) {
      return;
    }
    const KeyAction action =
        event.key.type == SDL_EVENT_KEY_DOWN ? KeyAction::kDown : KeyAction::kUp;
    const Modifier mods = to_modifier(event.key.mod);
    result.key.push_back(KeyEvent{WindowId{entry->sdl_id}, action, key, mods, logical_key});
  }

  std::vector<OwnedWindow> windows;

  // File-dialog results from SDL's callback thread. Shared with in-flight
  // callbacks so a late callback never touches a destroyed manager.
  std::shared_ptr<DialogMailbox> mailbox = std::make_shared<DialogMailbox>();
  std::uint64_t next_dialog_id = 1;

  void drain_dialogs(PumpResult& result) {
    const std::scoped_lock lock(mailbox->mutex);
    for (FileDialogResult& r : mailbox->results) {
      result.file_dialogs.push_back(std::move(r));
    }
    mailbox->results.clear();
  }

  void dispatch_drop(const SDL_Event& event, PumpResult& result) {
    DropEvent out;
    switch (event.type) {
      case SDL_EVENT_DROP_BEGIN: out.kind = DropEvent::Kind::kBegin; break;
      case SDL_EVENT_DROP_POSITION: out.kind = DropEvent::Kind::kPosition; break;
      case SDL_EVENT_DROP_FILE: out.kind = DropEvent::Kind::kFile; break;
      case SDL_EVENT_DROP_TEXT: out.kind = DropEvent::Kind::kText; break;
      default: out.kind = DropEvent::Kind::kComplete; break;
    }
    const auto entry = find(event.drop.windowID);
    if (entry == windows.end()) {
      return;
    }
    out.window = WindowId{entry->sdl_id};
    const PixelPoint at = to_physical(entry->window, event.drop.x, event.drop.y);
    out.x = at.x;
    out.y = at.y;
    if (event.drop.data != nullptr &&
        (out.kind == DropEvent::Kind::kFile || out.kind == DropEvent::Kind::kText)) {
      out.data = event.drop.data;
    }
    result.drops.push_back(std::move(out));
  }

  // A registered SDL event type for wake()/post_user_event(), 0 if SDL had
  // none left. Written once in create(), read from any thread afterwards.
  Uint32 user_event_type = 0;
  // System tray (main thread only; callbacks run inside SDL_PumpEvents).
  SDL_Tray* tray = nullptr;
  std::vector<std::unique_ptr<TrayCb>> tray_cbs;
  std::vector<WindowManager::TrayActivation> tray_events;
  static constexpr Sint32 kWakeCode = 1;
  static constexpr Sint32 kPayloadCode = 2;
  static constexpr Sint32 kDialogCode = 3;

  // Timers (add_timer()). Unordered: there are few, and pump() scans them.
  // period_ms is 0 for a one-shot timer.
  struct PendingTimer {
    std::uint64_t id = 0;
    AnimTime due;
    std::int64_t period_ms = 0;
  };
  std::vector<PendingTimer> timers;
  std::uint64_t next_timer_id = 1;
  AnimTime (*now_fn)() = &steady_anim_time;

  // Derived click counts, per PointerButton, for presses with no platform
  // count; and the count of each button's last press, repeated on its kUp.
  std::array<ClickCounter, 3> click_counters{};
  std::array<int, 3> last_down_clicks{};

  // Pointer capture: bit per PointerButton currently held, and the captured
  // window (0 when none).
  unsigned buttons_held = 0;
  SDL_WindowID captured_window = 0;

  // The cursor machinery (apply_cursor()). `pointer_window` is the window
  // the last motion/enter event came from, 0 before the first one;
  // `shown_cursor` is what the platform was last told to show.
  std::array<SDL_Cursor*, kCursorCount> system_cursors{};
  std::array<bool, kCursorCount> cursor_tried{};
  std::array<bool, kCursorCount> owned_cursors{};
  SDL_WindowID pointer_window = 0;
  std::optional<Cursor> shown_cursor;
  std::uint64_t cursor_switches = 0;

  // Backing storage for text this manager pushes onto the event queue
  // itself (post_text_input()). SDL_TextInputEvent::text is a pointer, and
  // SDL owns the string for a REAL SDL_EVENT_TEXT_INPUT it generates, but
  // gives no such guarantee for one pushed via SDL_PushEvent - the memory a
  // pushed event points to has to outlive the call and be freed by whoever
  // allocated it. A deque, not a vector: push_back never invalidates a
  // previously returned c_str(), which a vector's reallocation would.
  std::deque<std::string> posted_text;
};

WindowManager::WindowManager(std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {}

WindowManager::WindowManager(WindowManager&&) noexcept = default;
WindowManager& WindowManager::operator=(WindowManager&&) noexcept = default;

// Out of line because Impl is incomplete in the header.
WindowManager::~WindowManager() = default;

Expected<WindowManager, WindowError> WindowManager::create() {
  // SDL3 returns bool, true on success - not SDL2's 0-on-success int. Reading
  // this as SDL2 gives a manager that reports failure on every good start.
  if (!SDL_Init(SDL_INIT_VIDEO)) {
    return Unexpected{WindowError{sdl_failure("SDL_Init(SDL_INIT_VIDEO)")}};
  }
  auto impl = std::make_unique<Impl>();
  impl->user_event_type = SDL_RegisterEvents(1);
  impl->mailbox->event_type = impl->user_event_type;
  return WindowManager{std::move(impl)};
}

Expected<WindowId, WindowError> WindowManager::open(const WindowSpec& spec) {
  // SDL3's SDL_CreateWindow takes no x/y - placement belongs to the window
  // manager. Distinguishing one window from another is therefore the caller's
  // job, through the title and the fill colour it chooses.
  Expected<SDL_Window*, WindowError> created = create_sdl_window(spec);
  if (!created) {
    return Unexpected{created.error()};
  }
  SDL_Window* window = created.value();

  const SDL_WindowID sdl_id = SDL_GetWindowID(window);
  if (sdl_id == 0) {
    SDL_DestroyWindow(window);
    return Unexpected{WindowError{sdl_failure("SDL_GetWindowID")}};
  }

  impl_->windows.push_back(OwnedWindow{.sdl_id = sdl_id,
                                       .window = window,
                                       .fill = spec.fill,
                                       .cancellable_close = spec.cancellable_close,
                                       .reported_size = pixel_size_of(window),
                                       .cursor = Cursor::kDefault,
                                       .cursor_override = std::nullopt,
                                       .hit_test = {}});
  apply_initial_scale(impl_->windows.back(), spec);
  paint(impl_->windows.back());
  return WindowId{sdl_id};
}

Expected<WindowId, WindowError> WindowManager::open_dialog(const WindowSpec& spec,
                                                           WindowId owner) {
  const auto owner_entry = impl_->find(owner.value);
  if (owner_entry == impl_->windows.end()) {
    return Unexpected{WindowError{"open_dialog: no such owner window"}};
  }

  Expected<SDL_Window*, WindowError> created = create_sdl_window(spec);
  if (!created) {
    return Unexpected{created.error()};
  }
  SDL_Window* window = created.value();

  // Real OS ownership/modality, in that order - SDL_SetWindowModal()'s own
  // documented precondition ("the window must currently be the child of a
  // parent"). Failure here fails open_dialog() outright (through the
  // ordinary WindowError path)
  // rather than silently degrading to an unowned/non-modal window -
  // measured, not assumed, that this happens under SDL_VIDEODRIVER=dummy
  // (see examples/23_menu_tooltip_dialog's own headless check). This engine's OWN modal focus
  // trap (dg::Focus::set_guarded()) is a separate mechanism either way - it does not depend on
  // this OS-level call succeeding.
  if (!SDL_SetWindowParent(window, owner_entry->window)) {
    SDL_DestroyWindow(window);
    return Unexpected{WindowError{sdl_failure("SDL_SetWindowParent")}};
  }
  if (!SDL_SetWindowModal(window, true)) {
    SDL_DestroyWindow(window);
    return Unexpected{WindowError{sdl_failure("SDL_SetWindowModal")}};
  }

  const SDL_WindowID sdl_id = SDL_GetWindowID(window);
  if (sdl_id == 0) {
    SDL_DestroyWindow(window);
    return Unexpected{WindowError{sdl_failure("SDL_GetWindowID")}};
  }

  impl_->windows.push_back(OwnedWindow{.sdl_id = sdl_id,
                                       .window = window,
                                       .fill = spec.fill,
                                       .cancellable_close = spec.cancellable_close,
                                       .reported_size = pixel_size_of(window),
                                       .cursor = Cursor::kDefault,
                                       .cursor_override = std::nullopt,
                                       .hit_test = {}});
  paint(impl_->windows.back());
  return WindowId{sdl_id};
}

void WindowManager::set_cursor(WindowId id, Cursor cursor) {
  const auto entry = impl_->find(id.value);
  if (entry == impl_->windows.end()) {
    return;
  }
  entry->cursor = normalized(cursor);
  impl_->apply_cursor(*entry);
}

void WindowManager::set_cursor_override(WindowId id, std::optional<Cursor> cursor) {
  const auto entry = impl_->find(id.value);
  if (entry == impl_->windows.end()) {
    return;
  }
  entry->cursor_override =
      cursor.has_value() ? std::optional<Cursor>{normalized(*cursor)} : std::nullopt;
  impl_->apply_cursor(*entry);
}

Expected<Cursor, WindowError> WindowManager::current_cursor(WindowId id) const {
  const auto entry = impl_->find(id.value);
  if (entry == impl_->windows.end()) {
    return Unexpected{WindowError{"no such window"}};
  }
  return entry->effective_cursor();
}

std::uint64_t WindowManager::cursor_switch_count() const {
  return impl_->cursor_switches;
}

std::size_t WindowManager::open_window_count() const {
  return impl_->windows.size();
}

void WindowManager::close_now(WindowId id) {
  const auto entry = impl_->find(id.value);
  if (entry == impl_->windows.end()) {
    return;
  }
  impl_->close(entry);
}

void WindowManager::request_close(WindowId id) {
  if (impl_->find(id.value) == impl_->windows.end()) {
    return;
  }

  // A real SDL_EVENT_WINDOW_CLOSE_REQUESTED on the real queue, which is the
  // same thing the window manager's close button produces. A scripted close
  // that called close() directly would exercise a path no user can reach, and
  // would prove nothing about the one they can.
  SDL_Event event{};
  event.window.type = SDL_EVENT_WINDOW_CLOSE_REQUESTED;
  event.window.windowID = id.value;
  SDL_PushEvent(&event);
}

void WindowManager::warp_pointer(WindowId id, int x, int y) {
  const auto entry = impl_->find(id.value);
  if (entry == impl_->windows.end()) {
    return;
  }
  // Back into logical coordinates, because that is what SDL takes - the
  // inverse of the conversion every reported position goes through.
  const float density = SDL_GetWindowPixelDensity(entry->window);
  const float scale = density > 0.0F ? density : 1.0F;
  SDL_WarpMouseInWindow(entry->window, static_cast<float>(x) / scale,
                        static_cast<float>(y) / scale);
}

void WindowManager::post_pointer_button(WindowId id, bool down, int x, int y,
                                        PointerButton button, int clicks) {
  const auto entry = impl_->find(id.value);
  if (entry == impl_->windows.end()) {
    return;
  }
  const float density = SDL_GetWindowPixelDensity(entry->window);
  const float scale = density > 0.0F ? density : 1.0F;

  if (debug_window() && entry->hit_test) {
    std::fprintf(stderr, "drawgui injected button down=%d at px=(%d,%d) hit-test=%d\n", down ? 1 : 0, x, y,
                 static_cast<int>(entry->hit_test(x, y)));
  }
  SDL_Event event{};
  event.button.type = down ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP;
  event.button.windowID = id.value;
  event.button.button = from_pointer_button(button);
  event.button.down = down;
  event.button.clicks = static_cast<Uint8>(std::clamp(clicks, 0, 255));
  event.button.x = static_cast<float>(x) / scale;
  event.button.y = static_cast<float>(y) / scale;
  SDL_PushEvent(&event);
}

void WindowManager::post_expose(WindowId id) {
  if (impl_->find(id.value) == impl_->windows.end()) {
    return;
  }

  // A real SDL_EVENT_WINDOW_EXPOSED on the real queue - same precedent
  // request_close() (:717-725) argues for: a scripted expose that called an
  // internal repaint function directly would exercise a path no compositor
  // can reach, and would prove nothing about the one it actually takes.
  SDL_Event event{};
  event.window.type = SDL_EVENT_WINDOW_EXPOSED;
  event.window.windowID = id.value;
  SDL_PushEvent(&event);
}

void WindowManager::post_wheel(WindowId id, float dx, float dy) {
  const auto entry = impl_->find(id.value);
  if (entry == impl_->windows.end()) {
    return;
  }
  // A real wheel event has no position of its own - it reports wherever the
  // cursor already is - so this asks SDL for the same thing rather than
  // inventing a position a caller would have to keep in step with
  // warp_pointer().
  float logical_x = 0.0F;
  float logical_y = 0.0F;
  SDL_GetMouseState(&logical_x, &logical_y);

  SDL_Event event{};
  event.wheel.type = SDL_EVENT_MOUSE_WHEEL;
  event.wheel.windowID = id.value;
  event.wheel.x = dx;
  event.wheel.y = dy;
  event.wheel.direction = SDL_MOUSEWHEEL_NORMAL;
  event.wheel.mouse_x = logical_x;
  event.wheel.mouse_y = logical_y;
  SDL_PushEvent(&event);
}

void WindowManager::start_text_input(WindowId id, const PixelRect& caret_rect) {
  const auto entry = impl_->find(id.value);
  if (entry == impl_->windows.end()) {
    return;
  }
  // The caller speaks device pixels; SDL's text-input area is in window points.
  const float density = density_of(entry->window);
  const SDL_Rect area{static_cast<int>(static_cast<float>(caret_rect.x) / density),
                      static_cast<int>(static_cast<float>(caret_rect.y) / density),
                      static_cast<int>(static_cast<float>(caret_rect.width) / density),
                      static_cast<int>(static_cast<float>(caret_rect.height) / density)};
  SDL_SetTextInputArea(entry->window, &area, 0);
  SDL_StartTextInput(entry->window);
}

void WindowManager::stop_text_input(WindowId id) {
  const auto entry = impl_->find(id.value);
  if (entry == impl_->windows.end()) {
    return;
  }
  SDL_StopTextInput(entry->window);
}

void WindowManager::clear_composition(WindowId id) {
  const auto entry = impl_->find(id.value);
  if (entry == impl_->windows.end()) {
    return;
  }
  SDL_ClearComposition(entry->window);
}

void WindowManager::post_key(WindowId id, bool down, Key key, bool shift) {
  const auto entry = impl_->find(id.value);
  if (entry == impl_->windows.end()) {
    return;
  }
  SDL_Event event{};
  event.key.type = down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
  event.key.windowID = id.value;
  event.key.key = from_key(key);
  event.key.mod = shift ? SDL_KMOD_SHIFT : SDL_KMOD_NONE;
  event.key.down = down;
  SDL_PushEvent(&event);
}

void WindowManager::post_logical_key(WindowId id, bool down, LogicalKey key, Modifier mods) {
  const auto entry = impl_->find(id.value);
  if (entry == impl_->windows.end()) {
    return;
  }
  SDL_Event event{};
  event.key.type = down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
  event.key.windowID = id.value;
  event.key.key = from_logical_key(key);
  event.key.mod = from_modifier(mods);
  event.key.down = down;
  SDL_PushEvent(&event);
}

void WindowManager::post_text_input(WindowId id, const std::string& text) {
  const auto entry = impl_->find(id.value);
  if (entry == impl_->windows.end()) {
    return;
  }
  // SDL_TextInputEvent::text is a pointer, and SDL owns the string for a
  // REAL SDL_EVENT_TEXT_INPUT it generates internally, but a manually
  // SDL_PushEvent()'d one gives no such guarantee - the memory has to
  // outlive the call and something has to own it. impl_->posted_text does,
  // for the lifetime of this WindowManager, which is the same lifetime
  // every other resource this Impl owns already has.
  impl_->posted_text.push_back(text);
  SDL_Event event{};
  event.text.type = SDL_EVENT_TEXT_INPUT;
  event.text.windowID = id.value;
  event.text.text = impl_->posted_text.back().c_str();
  SDL_PushEvent(&event);
}

void WindowManager::post_text_editing(WindowId id, const std::string& text, int start,
                                      int length) {
  const auto entry = impl_->find(id.value);
  if (entry == impl_->windows.end()) {
    return;
  }
  // Same backing-storage requirement as post_text_input() above, and the
  // same deque - a real SDL_EVENT_TEXT_EDITING's `text` pointer has the
  // identical ownership shape as SDL_EVENT_TEXT_INPUT's.
  impl_->posted_text.push_back(text);
  SDL_Event event{};
  event.edit.type = SDL_EVENT_TEXT_EDITING;
  event.edit.windowID = id.value;
  event.edit.text = impl_->posted_text.back().c_str();
  event.edit.start = start;
  event.edit.length = length;
  SDL_PushEvent(&event);
}

PumpResult WindowManager::pump(int timeout_ms) {
  PumpResult result;

  // One wait for the first event, then drain whatever else is queued without
  // waiting again. Waiting per event instead would spend a full timeout on
  // each one and turn a burst into a visible stall.
  SDL_Event event;
  bool have_event = SDL_WaitEventTimeout(&event, effective_wait_ms(timeout_ms));
  while (have_event) {
    impl_->dispatch(event, result);
    have_event = SDL_PollEvent(&event);
  }

  impl_->drain_dialogs(result);
  impl_->fire_timers(result);
  return result;
}

TimerId WindowManager::add_timer(int delay_ms, bool repeat) {
  const std::int64_t delay = std::max(delay_ms, 0);
  const std::uint64_t id = impl_->next_timer_id++;
  impl_->timers.push_back(
      Impl::PendingTimer{.id = id,
                         .due = AnimTime{impl_->clock().ms + delay},
                         .period_ms = repeat ? std::max<std::int64_t>(delay, 1) : 0});
  return TimerId{id};
}

bool WindowManager::cancel_timer(TimerId id) {
  return std::erase_if(impl_->timers, [id](const Impl::PendingTimer& timer) {
           return timer.id == id.value;
         }) > 0;
}

int WindowManager::effective_wait_ms(int timeout_ms) const {
  if (impl_->timers.empty()) {
    return timeout_ms < 0 ? -1 : timeout_ms;
  }
  const auto nearest =
      std::min_element(impl_->timers.begin(), impl_->timers.end(),
                       [](const Impl::PendingTimer& lhs, const Impl::PendingTimer& rhs) {
                         return lhs.due < rhs.due;
                       });
  const std::int64_t until = std::max<std::int64_t>(nearest->due.ms - impl_->clock().ms, 0);
  const auto capped =
      static_cast<int>(std::min<std::int64_t>(until, std::numeric_limits<int>::max()));
  return timeout_ms < 0 ? capped : std::min(timeout_ms, capped);
}

void WindowManager::set_clock(AnimTime (*now)()) {
  impl_->now_fn = now != nullptr ? now : &steady_anim_time;
}

namespace {

bool push_user_event(Uint32 type, Sint32 code, std::uint64_t payload) {
  if (type == 0) {
    return false;
  }
  SDL_Event event{};
  event.user.type = type;
  event.user.code = code;
  // Split in two so the payload survives a 32-bit pointer; copied as bits,
  // never dereferenced.
  const auto low = static_cast<std::uintptr_t>(payload & 0xFFFFFFFFU);
  const auto high = static_cast<std::uintptr_t>(payload >> 32U);
  event.user.data1 = std::bit_cast<void*>(low);
  event.user.data2 = std::bit_cast<void*>(high);
  return SDL_PushEvent(&event);
}

}  // namespace

bool WindowManager::wake() {
  return push_user_event(impl_->user_event_type, Impl::kWakeCode, 0);
}

bool WindowManager::post_user_event(std::uint64_t payload) {
  return push_user_event(impl_->user_event_type, Impl::kPayloadCode, payload);
}

namespace {

// Heap state handed to SDL for one dialog; freed in the callback.
struct DialogCall {
  std::shared_ptr<DialogMailbox> mailbox;
  std::uint64_t id = 0;
  std::optional<WindowId> window;
  std::vector<std::string> names;
  std::vector<std::string> patterns;
  std::vector<SDL_DialogFileFilter> filters;
  std::string location;
};

bool deliver(const std::shared_ptr<DialogMailbox>& box,
             FileDialogResult result) {
  {
    const std::scoped_lock lock(box->mutex);
    box->results.push_back(std::move(result));
  }
  return push_user_event(box->event_type, 3, 0);
}

void SDLCALL dialog_callback(void* userdata, const char* const* list, int /*filter*/) {
  std::unique_ptr<DialogCall> call(static_cast<DialogCall*>(userdata));
  FileDialogResult result;
  result.request_id = call->id;
  result.window = call->window;
  if (list == nullptr) {
    result.status = FileDialogResult::Status::kError;
    const char* message = SDL_GetError();
    result.error = message != nullptr ? message : "file dialog failed";
  } else if (list[0] == nullptr) {
    result.status = FileDialogResult::Status::kCanceled;
  } else {
    for (const char* const* it = list; *it != nullptr; ++it) {
      result.paths.emplace_back(*it);
    }
  }
  (void)deliver(call->mailbox, std::move(result));
}

}  // namespace

std::uint64_t WindowManager::show_file_dialog(const FileDialogRequest& request) {
  SDL_Window* parent = nullptr;
  if (request.parent.has_value()) {
    const auto entry = impl_->find(request.parent->value);
    if (entry == impl_->windows.end()) {
      return 0;
    }
    parent = entry->window;
  }
  auto call = std::make_unique<DialogCall>();
  call->mailbox = impl_->mailbox;
  call->id = impl_->next_dialog_id++;
  call->window = request.parent;
  call->location = request.default_location;
  for (const FileDialogFilter& filter : request.filters) {
    call->names.push_back(filter.name);
    call->patterns.push_back(filter.pattern);
  }
  for (std::size_t i = 0; i < call->names.size(); ++i) {
    call->filters.push_back(SDL_DialogFileFilter{call->names[i].c_str(), call->patterns[i].c_str()});
  }
  SDL_FileDialogType type = SDL_FILEDIALOG_OPENFILE;
  if (request.kind == FileDialogKind::kOpenFolder) {
    type = SDL_FILEDIALOG_OPENFOLDER;
  } else if (request.kind == FileDialogKind::kSaveFile) {
    type = SDL_FILEDIALOG_SAVEFILE;
  }
  const std::uint64_t id = call->id;
  const SDL_PropertiesID props = SDL_CreateProperties();
  if (!call->filters.empty()) {
    SDL_SetPointerProperty(props, SDL_PROP_FILE_DIALOG_FILTERS_POINTER, call->filters.data());
    SDL_SetNumberProperty(props, SDL_PROP_FILE_DIALOG_NFILTERS_NUMBER,
                          static_cast<Sint64>(call->filters.size()));
  }
  if (parent != nullptr) {
    SDL_SetPointerProperty(props, SDL_PROP_FILE_DIALOG_WINDOW_POINTER, parent);
  }
  if (!call->location.empty()) {
    SDL_SetStringProperty(props, SDL_PROP_FILE_DIALOG_LOCATION_STRING, call->location.c_str());
  }
  SDL_SetBooleanProperty(props, SDL_PROP_FILE_DIALOG_MANY_BOOLEAN, request.allow_many);
  // Ownership passes to the callback (SDL always invokes it, even on failure).
  SDL_ShowFileDialogWithProperties(type, &dialog_callback, call.release(), props);
  SDL_DestroyProperties(props);
  return id;
}

bool WindowManager::inject_file_dialog_result(FileDialogResult result) {
  return deliver(impl_->mailbox, std::move(result));
}

bool WindowManager::capture_pointer(WindowId id) {
  if (impl_->find(id.value) == impl_->windows.end()) {
    return false;
  }
  impl_->captured_window = id.value;
  // Best effort; see the header. SDL captures to the focused window.
  SDL_CaptureMouse(true);
  return true;
}

void WindowManager::release_pointer_capture() {
  if (impl_->captured_window != 0) {
    impl_->release_capture();
  }
}

std::optional<WindowId> WindowManager::pointer_capture() const {
  if (impl_->captured_window == 0) {
    return std::nullopt;
  }
  return WindowId{impl_->captured_window};
}

bool WindowManager::set_clipboard_text(std::string_view text) {
  // SDL_SetClipboardText wants a NUL-terminated `const char*`; `text` is a
  // view and may not be one (it can point into the middle of a larger
  // buffer with no terminator at `text.size()`), so it is copied into an
  // owned std::string first rather than reinterpreted.
  const std::string owned{text};
  return SDL_SetClipboardText(owned.c_str());
}

std::string WindowManager::get_clipboard_text() const {
  // Heap-allocated by SDL (SDL_clipboard.h's own doc comment: "This should
  // be freed with SDL_free()") - this is the one call in this file that
  // owns memory SDL, not this project's allocator, handed out, so it is
  // freed here rather than at any caller, which is what keeps the public
  // signature a plain std::string with no matching "and now free it" step.
  char* text = SDL_GetClipboardText();
  if (text == nullptr) {
    return {};
  }
  std::string result{text};
  SDL_free(text);
  return result;
}

Expected<PixelSize, WindowError> WindowManager::drawable_size(WindowId id) const {
  const auto entry = impl_->find(id.value);
  if (entry == impl_->windows.end()) {
    return Unexpected{WindowError{"no such window"}};
  }

  // The surface's own dimensions rather than SDL_GetWindowSizeInPixels: the
  // two disagree for the one frame between a resize being reported and the
  // surface being rebuilt, and the surface is the thing about to be written
  // into.
  SDL_Surface* surface = SDL_GetWindowSurface(entry->window);
  if (surface == nullptr) {
    return Unexpected{WindowError{sdl_failure("SDL_GetWindowSurface")}};
  }
  return PixelSize{surface->w, surface->h};
}

float WindowManager::scale(WindowId id) const {
  const auto entry = impl_->find(id.value);
  return entry == impl_->windows.end() ? 1.0F : scale_of(*entry);
}

void WindowManager::set_scale_override(WindowId id, float scale) {
  const auto entry = impl_->find(id.value);
  if (entry == impl_->windows.end() || !(scale >= 0.5F && scale <= 8.0F)) {
    return;
  }
  // Keep the logical size: resize the window so device pixels follow.
  const float old_scale = scale_of(*entry);
  const float density = density_of(entry->window);
  int pixel_w = 0;
  int pixel_h = 0;
  SDL_GetWindowSizeInPixels(entry->window, &pixel_w, &pixel_h);
  const float ratio = scale / old_scale / density;
  entry->forced_scale = scale;
  SDL_SetWindowSize(entry->window,
                    static_cast<int>(std::ceil(static_cast<float>(pixel_w) * ratio)),
                    static_cast<int>(std::ceil(static_cast<float>(pixel_h) * ratio)));
  SDL_SyncWindow(entry->window);
}

Expected<PixelFormat, WindowError> WindowManager::surface_format(WindowId id) const {
  const auto entry = impl_->find(id.value);
  if (entry == impl_->windows.end()) {
    return Unexpected{WindowError{"no such window"}};
  }

  SDL_Surface* surface = SDL_GetWindowSurface(entry->window);
  if (surface == nullptr) {
    return Unexpected{WindowError{sdl_failure("SDL_GetWindowSurface")}};
  }
  if (!is_bgra8888(surface->format)) {
    std::string message{"window surface is "};
    message += SDL_GetPixelFormatName(surface->format);
    message += ", which drawgui cannot describe";
    return Unexpected{WindowError{std::move(message)}};
  }
  return PixelFormat::kBgra8888;
}

Expected<bool, WindowError> WindowManager::showing_fill(WindowId id) const {
  const auto entry = impl_->find(id.value);
  if (entry == impl_->windows.end()) {
    return Unexpected{WindowError{"no such window"}};
  }
  return entry->shows_fill;
}

namespace {

// The common tail of every window operation: SDL's bool result turned into
// this file's Expected, carrying SDL's own reason on failure.
Expected<void, WindowError> sdl_result(bool ok, std::string_view call) {
  if (!ok) {
    return Unexpected{WindowError{sdl_failure(call)}};
  }
  return {};
}

}  // namespace

Expected<void, WindowError> WindowManager::set_title(WindowId id, std::string_view title) {
  const auto entry = impl_->find(id.value);
  if (entry == impl_->windows.end()) {
    return Unexpected{WindowError{"no such window"}};
  }
  const std::string owned{title};
  return sdl_result(with_utf8_ctype([&] { return SDL_SetWindowTitle(entry->window, owned.c_str()); }),
                    "SDL_SetWindowTitle");
}

Expected<std::string, WindowError> WindowManager::title(WindowId id) const {
  const auto entry = impl_->find(id.value);
  if (entry == impl_->windows.end()) {
    return Unexpected{WindowError{"no such window"}};
  }
  // SDL owns the returned string; it is never null for a valid window.
  const char* title = SDL_GetWindowTitle(entry->window);
  return std::string{title != nullptr ? title : ""};
}

Expected<void, WindowError> WindowManager::set_size(WindowId id, int width, int height) {
  const auto entry = impl_->find(id.value);
  if (entry == impl_->windows.end()) {
    return Unexpected{WindowError{"no such window"}};
  }
  if (width <= 0 || height <= 0) {
    return Unexpected{WindowError{"set_size: width and height must be positive"}};
  }
  return sdl_result(SDL_SetWindowSize(entry->window, width, height), "SDL_SetWindowSize");
}

Expected<PixelSize, WindowError> WindowManager::size(WindowId id) const {
  const auto entry = impl_->find(id.value);
  if (entry == impl_->windows.end()) {
    return Unexpected{WindowError{"no such window"}};
  }
  int width = 0;
  int height = 0;
  if (!SDL_GetWindowSize(entry->window, &width, &height)) {
    return Unexpected{WindowError{sdl_failure("SDL_GetWindowSize")}};
  }
  return PixelSize{width, height};
}

Expected<void, WindowError> WindowManager::set_position(WindowId id, int x, int y) {
  const auto entry = impl_->find(id.value);
  if (entry == impl_->windows.end()) {
    return Unexpected{WindowError{"no such window"}};
  }
  return sdl_result(SDL_SetWindowPosition(entry->window, x, y), "SDL_SetWindowPosition");
}

Expected<PixelPoint, WindowError> WindowManager::position(WindowId id) const {
  const auto entry = impl_->find(id.value);
  if (entry == impl_->windows.end()) {
    return Unexpected{WindowError{"no such window"}};
  }
  int x = 0;
  int y = 0;
  if (!SDL_GetWindowPosition(entry->window, &x, &y)) {
    return Unexpected{WindowError{sdl_failure("SDL_GetWindowPosition")}};
  }
  return PixelPoint{x, y};
}

Expected<void, WindowError> WindowManager::minimize(WindowId id) {
  const auto entry = impl_->find(id.value);
  if (entry == impl_->windows.end()) {
    return Unexpected{WindowError{"no such window"}};
  }
  return sdl_result(SDL_MinimizeWindow(entry->window), "SDL_MinimizeWindow");
}

Expected<void, WindowError> WindowManager::hide(WindowId id) {
  const auto entry = impl_->find(id.value);
  if (entry == impl_->windows.end()) {
    return Unexpected{WindowError{"no such window"}};
  }
  return sdl_result(SDL_HideWindow(entry->window), "SDL_HideWindow");
}

Expected<void, WindowError> WindowManager::show(WindowId id) {
  const auto entry = impl_->find(id.value);
  if (entry == impl_->windows.end()) {
    return Unexpected{WindowError{"no such window"}};
  }
  if (!SDL_ShowWindow(entry->window)) {
    return sdl_result(false, "SDL_ShowWindow");
  }
  if ((SDL_GetWindowFlags(entry->window) & SDL_WINDOW_MINIMIZED) != 0) {
    (void)SDL_RestoreWindow(entry->window);
  }
  return sdl_result(SDL_RaiseWindow(entry->window), "SDL_RaiseWindow");
}

Expected<void, WindowError> WindowManager::maximize(WindowId id) {
  const auto entry = impl_->find(id.value);
  if (entry == impl_->windows.end()) {
    return Unexpected{WindowError{"no such window"}};
  }
  return sdl_result(SDL_MaximizeWindow(entry->window), "SDL_MaximizeWindow");
}

Expected<void, WindowError> WindowManager::restore(WindowId id) {
  const auto entry = impl_->find(id.value);
  if (entry == impl_->windows.end()) {
    return Unexpected{WindowError{"no such window"}};
  }
  return sdl_result(SDL_RestoreWindow(entry->window), "SDL_RestoreWindow");
}

Expected<void, WindowError> WindowManager::set_fullscreen(WindowId id, bool fullscreen) {
  const auto entry = impl_->find(id.value);
  if (entry == impl_->windows.end()) {
    return Unexpected{WindowError{"no such window"}};
  }
  return sdl_result(SDL_SetWindowFullscreen(entry->window, fullscreen),
                    "SDL_SetWindowFullscreen");
}

Expected<void, WindowError> WindowManager::set_resizable(WindowId id, bool resizable) {
  const auto entry = impl_->find(id.value);
  if (entry == impl_->windows.end()) {
    return Unexpected{WindowError{"no such window"}};
  }
  return sdl_result(SDL_SetWindowResizable(entry->window, resizable), "SDL_SetWindowResizable");
}

Expected<void, WindowError> WindowManager::set_hit_test(WindowId id, WindowHitTest test) {
  const auto entry = impl_->find(id.value);
  if (entry == impl_->windows.end()) {
    return Unexpected{WindowError{"no such window"}};
  }
  entry->hit_test = std::move(test);
  if (!entry->hit_test) {
    return sdl_result(SDL_SetWindowHitTest(entry->window, nullptr, nullptr), "SDL_SetWindowHitTest");
  }
  // The callback gets the manager's state, not the entry: windows move around in
  // the vector, so it looks its entry up by SDL window id each time.
  const auto callback = [](SDL_Window* window, const SDL_Point* area,
                           void* data) -> SDL_HitTestResult {
    auto* impl = static_cast<WindowManager::Impl*>(data);
    const auto found = impl->find(SDL_GetWindowID(window));
    if (found == impl->windows.end() || !found->hit_test || area == nullptr) {
      return SDL_HITTEST_NORMAL;
    }
    // SDL gives window coordinates; the tree wants device pixels.
    const float density = density_of(window);
    const int px = static_cast<int>(std::lround(static_cast<float>(area->x) * density));
    const int py = static_cast<int>(std::lround(static_cast<float>(area->y) * density));
    const WindowHit hit = found->hit_test(px, py);
    if (debug_window()) {
      std::fprintf(stderr, "drawgui hittest: logical=(%d,%d) density=%.3f -> px=(%d,%d) hit=%d\n",
                   area->x, area->y, static_cast<double>(density), px, py, static_cast<int>(hit));
    }
    return to_sdl_hit(hit);
  };
  return sdl_result(SDL_SetWindowHitTest(entry->window, callback, impl_.get()),
                    "SDL_SetWindowHitTest");
}

bool WindowManager::apply_native_frame(WindowId id) {
  const auto entry = impl_->find(id.value);
  if (entry == impl_->windows.end()) {
    return false;
  }
#ifdef _WIN32
  void* hwnd = SDL_GetPointerProperty(SDL_GetWindowProperties(entry->window),
                                      SDL_PROP_WINDOW_WIN32_HWND_POINTER, nullptr);
  if (hwnd == nullptr) {
    return false;
  }
  // dwmapi is loaded by hand so drawgui needs no extra import library, and a
  // Windows without the attributes (before 11) simply reports failure.
  HMODULE dwm = LoadLibraryW(L"dwmapi.dll");
  if (dwm == nullptr) {
    return false;
  }
  using SetAttr = HRESULT(WINAPI*)(HWND, DWORD, LPCVOID, DWORD);
  using Extend = HRESULT(WINAPI*)(HWND, const void*);
  const auto set_attr = reinterpret_cast<SetAttr>(reinterpret_cast<void*>(GetProcAddress(dwm, "DwmSetWindowAttribute")));
  const auto extend = reinterpret_cast<Extend>(reinterpret_cast<void*>(GetProcAddress(dwm, "DwmExtendFrameIntoClientArea")));
  bool rounded = false;
  if (set_attr != nullptr) {
    const int round = 2;  // DWMWCP_ROUND
    rounded = SUCCEEDED(set_attr(static_cast<HWND>(hwnd), 33 /* DWMWA_WINDOW_CORNER_PREFERENCE */, &round, sizeof(round)));
  }
  if (extend != nullptr) {
    // One pixel of frame is what makes DWM draw the drop shadow of a window
    // that has no system frame.
    const int margins[4] = {0, 0, 0, 1};
    (void)extend(static_cast<HWND>(hwnd), margins);
  }
  FreeLibrary(dwm);
  return rounded;
#else
  return false;
#endif
}

Expected<void, WindowError> WindowManager::set_min_size(WindowId id, int width, int height) {
  const auto entry = impl_->find(id.value);
  if (entry == impl_->windows.end()) {
    return Unexpected{WindowError{"no such window"}};
  }
  // SDL itself rejects a negative size and a minimum above the maximum.
  return sdl_result(SDL_SetWindowMinimumSize(entry->window, width, height),
                    "SDL_SetWindowMinimumSize");
}

Expected<void, WindowError> WindowManager::set_max_size(WindowId id, int width, int height) {
  const auto entry = impl_->find(id.value);
  if (entry == impl_->windows.end()) {
    return Unexpected{WindowError{"no such window"}};
  }
  return sdl_result(SDL_SetWindowMaximumSize(entry->window, width, height),
                    "SDL_SetWindowMaximumSize");
}

Expected<void, WindowError> WindowManager::set_icon(WindowId id, const ImageView& icon) {
  const auto entry = impl_->find(id.value);
  if (entry == impl_->windows.end()) {
    return Unexpected{WindowError{"no such window"}};
  }
  if (icon.pixels == nullptr || icon.width <= 0 || icon.height <= 0) {
    return Unexpected{WindowError{"set_icon: the image is empty"}};
  }
  const auto row_span = static_cast<std::size_t>(icon.width) * kBytesPerPixel;
  if (icon.row_bytes < row_span) {
    return Unexpected{WindowError{"set_icon: row_bytes is smaller than width * 4"}};
  }

  // Copied into a surface of SDL's own rather than wrapped around the
  // caller's bytes, so nothing SDL keeps can point at memory the caller is
  // about to free. ARGB8888 is the bytes B, G, R, A on a little-endian
  // machine (asserted at the top of this file), so BGRA rows copy straight
  // across and RGBA rows swap red and blue on the way.
  SDL_Surface* surface = SDL_CreateSurface(icon.width, icon.height, SDL_PIXELFORMAT_ARGB8888);
  if (surface == nullptr) {
    return Unexpected{WindowError{sdl_failure("SDL_CreateSurface")}};
  }
  auto* destination = static_cast<std::uint8_t*>(surface->pixels);
  const auto destination_pitch = static_cast<std::size_t>(surface->pitch);
  for (int row = 0; row < icon.height; ++row) {
    const std::uint8_t* source = icon.pixels + (static_cast<std::size_t>(row) * icon.row_bytes);
    std::uint8_t* target = destination + (static_cast<std::size_t>(row) * destination_pitch);
    std::memcpy(target, source, row_span);
    if (icon.format == PixelFormat::kRgba8888) {
      for (std::size_t px = 0; px < row_span; px += kBytesPerPixel) {
        std::swap(target[px], target[px + 2]);
      }
    }
  }
  const bool ok = SDL_SetWindowIcon(entry->window, surface);
  SDL_DestroySurface(surface);
  return sdl_result(ok, "SDL_SetWindowIcon");
}

Expected<WindowState, WindowError> WindowManager::state(WindowId id) const {
  const auto entry = impl_->find(id.value);
  if (entry == impl_->windows.end()) {
    return Unexpected{WindowError{"no such window"}};
  }
  const SDL_WindowFlags flags = SDL_GetWindowFlags(entry->window);
  return WindowState{.minimized = (flags & SDL_WINDOW_MINIMIZED) != 0,
                     .maximized = (flags & SDL_WINDOW_MAXIMIZED) != 0,
                     .fullscreen = (flags & SDL_WINDOW_FULLSCREEN) != 0,
                     .focused = (flags & SDL_WINDOW_INPUT_FOCUS) != 0,
                     .resizable = (flags & SDL_WINDOW_RESIZABLE) != 0};
}

void WindowManager::post_window_event(WindowId id, WindowEventKind kind) {
  if (impl_->find(id.value) == impl_->windows.end()) {
    return;
  }
  const std::optional<SDL_EventType> type = to_sdl_window_event(kind);
  if (!type.has_value()) {
    return;
  }
  SDL_Event event{};
  event.window.type = *type;
  event.window.windowID = id.value;
  SDL_PushEvent(&event);
}

Expected<void, WindowError> WindowManager::present(WindowId id, const ImageView& image,
                                                   const PixelRect& dirty) {
  return present(id, image, std::span<const PixelRect>{&dirty, 1});
}

Expected<void, WindowError> WindowManager::present(WindowId id, const ImageView& image,
                                                   std::span<const PixelRect> dirty) {
  const auto entry = impl_->find(id.value);
  if (entry == impl_->windows.end()) {
    return Unexpected{WindowError{"no such window"}};
  }
  if (image.pixels == nullptr) {
    return Unexpected{WindowError{"present() was given no pixels"}};
  }
  if (image.format != PixelFormat::kBgra8888) {
    return Unexpected{WindowError{"present() copies BGRA only; convert the frame first"}};
  }

  SDL_Surface* surface = SDL_GetWindowSurface(entry->window);
  if (surface == nullptr) {
    return Unexpected{WindowError{sdl_failure("SDL_GetWindowSurface")}};
  }
  if (!is_bgra8888(surface->format)) {
    return Unexpected{WindowError{"window surface is not a format present() can copy into"}};
  }

  auto* destination = static_cast<std::uint8_t*>(surface->pixels);
  if (destination == nullptr) {
    return Unexpected{WindowError{"window surface has no pixels"}};
  }

  if (debug_window()) {
    std::fprintf(stderr, "drawgui present: image=%dx%d surface=%dx%d rects=%zu first=(%d,%d %dx%d)\n",
                 image.width, image.height, surface->w, surface->h, dirty.size(),
                 dirty.empty() ? 0 : dirty[0].x, dirty.empty() ? 0 : dirty[0].y,
                 dirty.empty() ? 0 : dirty[0].width, dirty.empty() ? 0 : dirty[0].height);
  }
  std::vector<SDL_Rect> updated;
  updated.reserve(dirty.size());

  for (const PixelRect& requested : dirty) {
    // Clipped against the image as well as the window. A frame rasterized
    // before the last resize is smaller than the window it is being shown in,
    // and copying window-sized rows out of it would read past the end.
    const PixelRect region =
        clip_to(clip_to(requested, image.width, image.height), surface->w, surface->h);
    if (region.width <= 0 || region.height <= 0) {
      continue;
    }

    const auto row_span = static_cast<std::size_t>(region.width) * kBytesPerPixel;
    const auto x_offset = static_cast<std::size_t>(region.x) * kBytesPerPixel;
    const auto destination_pitch = static_cast<std::size_t>(surface->pitch);

    for (int row = 0; row < region.height; ++row) {
      const std::size_t source_row = static_cast<std::size_t>(region.y + row) * image.row_bytes;
      const std::size_t destination_row =
          static_cast<std::size_t>(region.y + row) * destination_pitch;
      std::memcpy(destination + destination_row + x_offset,
                  image.pixels + source_row + x_offset, row_span);
    }
    updated.push_back(SDL_Rect{region.x, region.y, region.width, region.height});
  }

  if (updated.empty()) {
    return {};
  }
  entry->shows_fill = false;

  // One call, however many rectangles. Each call is a round trip to the
  // display server, and at 1080p that round trip dominates everything else
  // present() does.
  if (!SDL_UpdateWindowSurfaceRects(entry->window, updated.data(),
                                    static_cast<int>(updated.size()))) {
    return Unexpected{WindowError{sdl_failure("SDL_UpdateWindowSurfaceRects")}};
  }
  return {};
}


// -- System tray -----------------------------------------------------------

namespace {

SDL_Surface* make_surface(const ImageView& icon) {
  SDL_Surface* surface = SDL_CreateSurface(icon.width, icon.height, SDL_PIXELFORMAT_ARGB8888);
  if (surface == nullptr) {
    return nullptr;
  }
  const auto row_span = static_cast<std::size_t>(icon.width) * kBytesPerPixel;
  auto* destination = static_cast<std::uint8_t*>(surface->pixels);
  for (int row = 0; row < icon.height; ++row) {
    const std::uint8_t* source = icon.pixels + (static_cast<std::size_t>(row) * icon.row_bytes);
    std::uint8_t* target = destination + (static_cast<std::size_t>(row) * static_cast<std::size_t>(surface->pitch));
    std::memcpy(target, source, row_span);
    if (icon.format == PixelFormat::kRgba8888) {
      for (std::size_t px = 0; px < row_span; px += kBytesPerPixel) {
        std::swap(target[px], target[px + 2]);
      }
    }
  }
  return surface;
}

struct TrayItem {
  std::int32_t id = 0;
  std::string label;  // empty + separator
  bool separator = false;
  bool checkbox = false;
  bool checked = false;
  bool disabled = false;
  std::vector<TrayItem> children;
};

// Parses the line format into a forest; nullopt on a malformed line.
bool parse_tray_items(std::string_view text, std::vector<TrayItem>& roots) {
  std::vector<TrayItem*> stack;  // stack[d] = last item of depth d
  std::size_t pos = 0;
  while (pos < text.size()) {
    std::size_t end = text.find('\n', pos);
    if (end == std::string_view::npos) {
      end = text.size();
    }
    std::string_view line = text.substr(pos, end - pos);
    pos = end + 1;
    if (!line.empty() && line.back() == '\r') {
      line.remove_suffix(1);
    }
    if (line.empty()) {
      continue;
    }
    const std::size_t t1 = line.find('\t');
    if (t1 == std::string_view::npos || t1 == 0) {
      return false;
    }
    TrayItem item;
    for (const char c : line.substr(0, t1)) {
      if (c < '0' || c > '9' || item.id > 100000000) {
        return false;
      }
      item.id = item.id * 10 + (c - '0');
    }
    std::string_view label = line.substr(t1 + 1);
    std::string_view flags;
    if (const std::size_t t2 = label.find('\t'); t2 != std::string_view::npos) {
      flags = label.substr(t2 + 1);
      label = label.substr(0, t2);
    }
    std::size_t depth = 0;
    while (depth < label.size() && label[depth] == '>') {
      ++depth;
    }
    label.remove_prefix(depth);
    if (depth > stack.size()) {
      return false;
    }
    item.separator = label == "-";
    item.label = std::string(label);
    for (const char f : flags) {
      item.checkbox |= f == 'c' || f == 'x';
      item.checked |= f == 'x';
      item.disabled |= f == 'd';
    }
    stack.resize(depth);
    std::vector<TrayItem>& siblings = depth == 0 ? roots : stack[depth - 1]->children;
    siblings.push_back(std::move(item));
    stack.push_back(&siblings.back());
  }
  return true;
}

}  // namespace

Expected<void, WindowError> WindowManager::tray_create(const ImageView& icon,
                                                       std::string_view tooltip) {
  if (impl_->tray != nullptr) {
    return Unexpected{WindowError{"tray_create: a tray icon already exists"}};
  }
  if (icon.pixels == nullptr || icon.width <= 0 || icon.height <= 0 ||
      icon.row_bytes < static_cast<std::size_t>(icon.width) * kBytesPerPixel) {
    return Unexpected{WindowError{"tray_create: the icon image is empty or malformed"}};
  }
  const std::string_view driver = SDL_GetCurrentVideoDriver() != nullptr
                                      ? std::string_view(SDL_GetCurrentVideoDriver())
                                      : std::string_view();
  if (driver == "dummy" || driver == "offscreen") {
    return Unexpected{WindowError{"tray_create: the headless video driver has no system tray"}};
  }
  SDL_Surface* surface = make_surface(icon);
  if (surface == nullptr) {
    return Unexpected{WindowError{sdl_failure("SDL_CreateSurface")}};
  }
  const std::string tip(tooltip);
  impl_->tray = SDL_CreateTray(surface, tip.empty() ? nullptr : tip.c_str());
  SDL_DestroySurface(surface);
  if (impl_->tray == nullptr) {
    return Unexpected{WindowError{sdl_failure("SDL_CreateTray")}};
  }
  return {};
}

Expected<void, WindowError> WindowManager::tray_set_tooltip(std::string_view tooltip) {
  if (impl_->tray == nullptr) {
    return Unexpected{WindowError{"no tray icon"}};
  }
  const std::string tip(tooltip);
  SDL_SetTrayTooltip(impl_->tray, tip.c_str());
  return {};
}

namespace {

void tray_entry_clicked(void* userdata, SDL_TrayEntry* entry) {
  auto* cb = static_cast<TrayCb*>(userdata);
  cb->sink->push_back({cb->id, SDL_GetTrayEntryChecked(entry)});
  if (cb->event_type != 0) {
    SDL_Event wake{};
    wake.type = cb->event_type;
    wake.user.code = 1;  // Impl::kWakeCode
    SDL_PushEvent(&wake);
  }
}

void build_tray_menu(std::vector<std::unique_ptr<TrayCb>>& cbs,
                     std::vector<WindowManager::TrayActivation>* sink, Uint32 event_type,
                     SDL_TrayMenu* menu, const std::vector<TrayItem>& items) {
  int pos = 0;
  for (const TrayItem& item : items) {
    SDL_TrayEntryFlags flags = 0;
    if (item.separator) {
      (void)SDL_InsertTrayEntryAt(menu, pos++, nullptr, 0);
      continue;
    }
    flags |= item.children.empty() ? (item.checkbox ? SDL_TRAYENTRY_CHECKBOX : SDL_TRAYENTRY_BUTTON)
                                   : SDL_TRAYENTRY_SUBMENU;
    flags |= item.disabled ? SDL_TRAYENTRY_DISABLED : 0;
    flags |= (item.checkbox && item.checked && item.children.empty()) ? SDL_TRAYENTRY_CHECKED : 0;
    SDL_TrayEntry* entry = SDL_InsertTrayEntryAt(menu, pos++, item.label.c_str(), flags);
    if (entry == nullptr) {
      continue;
    }
    if (!item.children.empty()) {
      if (SDL_TrayMenu* sub = SDL_CreateTraySubmenu(entry)) {
        build_tray_menu(cbs, sink, event_type, sub, item.children);
      }
    } else {
      cbs.push_back(std::make_unique<TrayCb>(TrayCb{sink, event_type, item.id}));
      SDL_SetTrayEntryCallback(entry, tray_entry_clicked, cbs.back().get());
    }
  }
}

}  // namespace

Expected<void, WindowError> WindowManager::tray_set_menu(std::string_view items) {
  if (impl_->tray == nullptr) {
    return Unexpected{WindowError{"no tray icon"}};
  }
  std::vector<TrayItem> roots;
  if (!parse_tray_items(items, roots)) {
    return Unexpected{WindowError{"tray_set_menu: malformed items (id<TAB>label[<TAB>flags])"}};
  }
  SDL_TrayMenu* menu = SDL_GetTrayMenu(impl_->tray);
  if (menu == nullptr) {
    menu = SDL_CreateTrayMenu(impl_->tray);
  }
  if (menu == nullptr) {
    return Unexpected{WindowError{sdl_failure("SDL_CreateTrayMenu")}};
  }
  int count = 0;
  const SDL_TrayEntry** existing = SDL_GetTrayEntries(menu, &count);
  for (int i = count - 1; existing != nullptr && i >= 0; --i) {
    SDL_RemoveTrayEntry(const_cast<SDL_TrayEntry*>(existing[i]));
  }
  impl_->tray_cbs.clear();
  build_tray_menu(impl_->tray_cbs, &impl_->tray_events, impl_->user_event_type, menu, roots);
  return {};
}

void WindowManager::tray_destroy() {
  if (impl_->tray != nullptr) {
    SDL_DestroyTray(impl_->tray);
    impl_->tray = nullptr;
  }
  impl_->tray_cbs.clear();
  impl_->tray_events.clear();
}

std::vector<WindowManager::TrayActivation> WindowManager::take_tray_activations() {
  return std::exchange(impl_->tray_events, {});
}

}  // namespace dg
