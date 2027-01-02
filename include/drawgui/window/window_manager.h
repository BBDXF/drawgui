// WindowManager - several OS windows at once, and the routing that keeps them
// independent.
//
// This header was extracted from src/platform/sdl3/window_manager.cpp after
// that implementation was running, and it declares only what
// examples/01_sdl3_multi_window/main.cpp actually calls. Nothing here is a seam for a
// second backend: the project's previous attempt wrote twelve abstract
// platform headers before any backend existed, and an interface no
// implementation has ever contradicted is a guess with a build rule. When a
// second platform is measured, whatever the two genuinely share can be
// extracted then - from two working implementations rather than from a
// document.
//
// Nothing from the underlying windowing library appears below, and nothing
// from it ever should. A caller includes this header and links drawgui; that
// is the entire contract.

#pragma once

#include <functional>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "drawgui/anim/clock.h"
#include "drawgui/base/cursor.h"
#include "drawgui/base/expected.h"
#include "drawgui/base/pixel_geometry.h"
#include "drawgui/graphics/types.h"
#include "drawgui/render/video_layer.h"
#include "drawgui/shortcuts/chord.h"
#include "drawgui/window/window_id.h"

// Forward decl only, at GLOBAL scope on purpose: the GL seam below hands out
// a GrDirectContext* so a caller can wrap an externally-owned texture into an
// SkImage, and nothing here needs Skia's headers. Global rather than inside
// namespace dg because the real type is Skia's global GrDirectContext - a
// dg:: forward declaration would be a DIFFERENT incomplete type, and the
// upcast to GrRecordingContext* (BorrowTextureFrom's parameter) would not
// compile where the real header is included.
class GrDirectContext;

namespace dg {

// Why an operation failed, in a form fit for a diagnostic.
//
// A message rather than an error code, because nothing branches on the
// reason - every caller so far prints it - and the platform's own text
// ("Couldn't find matching GL context", "No available video device") is the
// part that makes a failure debuggable. A code would discard exactly that and
// buy a switch statement nobody writes. It can become a code the day some
// caller needs to act differently on one.
struct WindowError {
  std::string message;
};

// What a window should be when it appears.
//
// Grouped rather than passed as four arguments: title, width and height and
// fill describe one thing, and a call site reading open(title, 480, 320, c)
// invites the two ints to be swapped.
struct WindowSpec {
  std::string title;
  int width = 0;
  int height = 0;

  // Filled flat, so that "which window is this" is answerable by looking at
  // it. The alpha channel is ignored; a window is opaque.
  Color fill;

  // design.md section 5.2's own `on_close_request` being cancellable (the
  // unsaved-changes-prompt case) - 7-5b's own prerequisite for `Dialog`.
  // False, the default, preserves every
  // existing window's behaviour byte-for-byte: request_close()/the user's
  // own close button still destroy the window immediately and report it
  // through PumpResult::closed, exactly as before this field existed. True
  // routes the SAME close-requested event through PumpResult::
  // close_requested instead - the window is NOT destroyed automatically -
  // and the caller decides, by calling close_now() or doing nothing at
  // all, which is the whole of what "cancellable" has to mean: refusing to
  // act until told to.
  bool cancellable_close = false;

  // Whether the user may resize the window by dragging its frame. False, the
  // default, is what every window was before this field existed.
  bool resizable = false;

  // No system title bar and frame (SDL_WINDOW_BORDERLESS). The app draws its own
  // and tells the platform where it may be dragged through set_hit_test().
  bool borderless = false;

  // Size limits, in the same logical units as width/height. Zero on either
  // axis means "no limit on that axis" - the default.
  int min_width = 0;
  int min_height = 0;
  int max_width = 0;
  int max_height = 0;
};

// How the bytes of one pixel are arranged in memory.
//
// A window surface on this platform is a 32-bit XRGB word, which on a
// little-endian machine is the bytes blue, green, red, unused - the same
// order a CPU-rasterized drawgui frame comes out in, so a frame reaches the
// screen by copying rather than converting. surface_format() reports a
// failure rather than a new enumerator when a window disagrees, because
// nothing can convert yet and quietly presenting the wrong channels is worse
// than saying so.
//
// kRgba8888 is accepted only by set_icon(), which converts; present() rejects
// it rather than showing red and blue swapped.
enum class PixelFormat : std::uint8_t {
  kBgra8888,
  kRgba8888,
};

// Which backend is presenting a window's frames. kGl is Skia Ganesh drawing
// the frame into the window's FBO 0 and swapping it; kCpu is the software
// surface copy (SDL_GetWindowSurface / SDL_UpdateWindowSurfaceRects) that
// every window ran before the GL presenter existed - and the destination of
// a GL window that degraded at runtime, because a GL-flagged window keeps
// its software surface (measured, examples/probe_gl's hot-switch test 1).
//
// Per window, not per manager: the environment (DRAWGUI_RENDERER) decides
// whether GL is attempted at all, and a window whose GL chain fails - at
// open() or later, through a context loss - presents through its own CPU
// path while its siblings keep GL. backend() below reports which one a
// window ended up with.
enum class RenderBackend : std::uint8_t {
  kCpu,
  kGl,
};

// Which GL profile a kGl backend speaks - GL_VERSION's own prefix, probed
// once at context creation (GlPresenter::init()). kUnknown is what a CPU
// window reports: the question only exists on a GL backend.
enum class GlFlavor : std::uint8_t {
  kUnknown,
  kDesktop,
  kGles,
};

// The GL seam's answer to "what is this window's renderer?" - the shape
// dg_window_gl_info() copies straight into its out struct, so the two are
// kept field-for-field identical here.
struct GlInfo {
  RenderBackend backend = RenderBackend::kCpu;
  GlFlavor flavor = GlFlavor::kUnknown;
};

// Resolves a GL entry point by name - SDL_GL_GetProcAddress, the same
// resolver the GL presenter assembles its Skia interface from (so WSLg's
// libGL dispatch is covered). Process-wide, not per window: SDL resolves
// against whatever GL library the process loaded. Returns null when no GL
// context is current or the name is unknown. For a host that wants to
// produce textures with its own GL calls without linking GL itself.
void* gl_proc_address(const char* name);

// Somebody else's pixels, borrowed for the duration of one call.
//
// This is the whole of what the window layer knows about rendering: an
// address, a shape, a row stride and a channel order. It names no surface
// type, no renderer and no graphics library, so the window layer stays
// ignorant of how the image was produced - which is the property that let
// this header survive the previous attempt's deletion.
struct ImageView {
  const std::uint8_t* pixels = nullptr;
  int width = 0;
  int height = 0;

  // Bytes between the starts of consecutive rows. Passed rather than assumed
  // to be width * 4, because a rasterizer is free to pad rows.
  std::size_t row_bytes = 0;

  PixelFormat format = PixelFormat::kBgra8888;
};

// Which physical button produced a kDown/kUp PointerEvent - 7-5b's own
// prerequisite for a context menu: before this
// slice, `PointerEvent` carried no button identity anywhere, and the SDL3
// backend dropped every button except the primary one before a PointerEvent
// was ever constructed, so "a right-click cannot activate a widget here" was
// a fact about a missing FIELD, not a routing decision.
//
// A FIELD ON PointerEvent, NOT A NEW PointerAction ENUMERATOR - the
// project's own standing preference, restated: PointerAction names WHAT
// HAPPENED (a move, a press, a release, a leave, a wheel notch), and every
// one of those four things can happen with any button held; WHICH button
// is an orthogonal question a sibling field answers without multiplying
// PointerAction's own cases by three. This also means every existing
// EXHAUSTIVE switch over PointerAction (examples/22_dropdown_menu's own
// dispatch_pointer(), examples/21_focus's, and every prior one) needs no
// fixup at all - the identical exhaustive-switch-fixup cost 7-5 paid for
// extending Key (kUp/kDown/kEnter) does NOT recur here, because nothing was
// added to the enum a switch already covers.
enum class PointerButton : std::uint8_t {
  kPrimary,
  kSecondary,
  kMiddle,
};

// What the pointer did.
//
// Four actions. Until 7-5b, no button identity at all was carried anywhere
// on this path - only the PRIMARY button produced an event, and the backend
// dropped every other one before a PointerEvent was ever constructed,
// because nothing routed them and an enumerator naming a button no widget
// could receive would have been a promise. `PointerEvent::button` (below)
// is the fix: the SECONDARY button now also produces kDown/kUp events - for
// a context menu, a follow-up (7-5b) - and the MIDDLE
// button is passed through for the identical "measured, not assumed"
// reason (SDL reports it with the same enum, and dropping a value nothing
// asked for yet is a decision a future caller can still make, not one this
// slice has to make FOR them by omission). Every other SDL button (X1/X2 -
// "back"/"forward" side buttons) is still dropped, unchanged from before
// this slice: nothing routes them and this project's own standing rule
// (`Key::kOther`'s identical comment) is that an enumerator/field value
// nothing consumes is a promise this engine does not keep.
enum class PointerAction : std::uint8_t {
  kMove,
  kDown,
  kUp,

  // The pointer left the window. It carries NO position - `x` and `y` are
  // zero and mean nothing - because the platform does not report where the
  // pointer went, only that it is no longer here. A caller reading them would
  // be hit-testing the top-left corner and clearing hover for the wrong
  // reason, which is a bug that looks exactly like correct behaviour.
  kLeave,

  // A mouse wheel or trackpad scroll. Carries a position - the pointer's, at
  // the moment of the event - because design.md section 5.5 routes a wheel to
  // "the scrollable ancestor under the pointer", not to whatever last had
  // focus or hover; a caller hit-tests `x, y` to find it. `wheel_x`/`wheel_y`
  // hold the scroll amount, which `x`/`y` do not.
  kWheel,
};

// One thing the pointer did to one window.
//
// The position is in the window's PHYSICAL pixels - the same coordinates
// drawable_size() reports and present() copies into - not the logical ones the
// platform delivers. The conversion happens once, in the backend, because a
// pointer coordinate and a framebuffer coordinate that differ by a display
// scale is how clicks land near a widget instead of on it, and every consumer
// would otherwise have to remember to apply it.
struct PointerEvent {
  WindowId window;
  PointerAction action = PointerAction::kMove;
  int x = 0;
  int y = 0;

  // Meaningful only for kDown/kUp - which physical button changed state.
  // kMove/kLeave/kWheel carry no real button of their own (a motion or a
  // leave is not "a button doing something"), so the default kPrimary on
  // those three is a don't-care value, never read by anything this project
  // ships: the routing decision this field exists to answer is that a
  // secondary-button kDown does NOT feed
  // dg::Interaction's hover/press/click machine the way a primary-button one
  // does (it is a PARALLEL, non-activating channel that only ever opens a
  // context menu), so every caller that already only ever constructed a
  // primary-button PointerEvent by hand keeps doing exactly that with no
  // change in observed behaviour.
  PointerButton button = PointerButton::kPrimary;

  // kWheel only. Positive scrolls up / left, matching the platform's own sign
  // convention (SDL3 already flips SDL_MOUSEWHEEL_FLIPPED for the backend, so
  // a caller never sees that platform detail). FLOAT, unlike every other
  // measurement in this library: a wheel amount is not a device pixel, it is
  // an abstract "how many notches", and a trackpad reports fractional
  // notches that rounding to an int would silently zero.
  float wheel_x = 0.0F;
  float wheel_y = 0.0F;

  // kDown/kUp only: this press's position in a multi-click sequence - 1 for
  // a single click, 2 for a double click, 3 for a triple. A kUp carries the
  // count of the kDown it ends. 0 on every other action.
  //
  // Taken from the platform when it reports one (SDL's own clicks field,
  // which uses the OS double-click time and distance and keeps counting past
  // 3). A press with no platform count - post_pointer_button() with
  // clicks = 0 - is counted by the manager itself with dg::ClickCounter's
  // thresholds (kMultiClickMs / kMultiClickSlopPx, widget/click_counter.h)
  // against the manager's clock (set_clock()), and cycles 1, 2, 3, 1. Test
  // for a double click with `clicks == 2`, so both sources agree.
  int clicks = 0;

  // kWheel only: Shift was held (vertical wheel then scrolls horizontally).
  bool shift = false;

  // kDown/kUp: keyboard modifiers held at the time (multi-select lists).
  Modifier mods = Modifier::kNone;
};

// Which key changed. Not a full keyboard map - only the editing intents
// design.md section 5.5.2 names as belonging to a text field rather than to
// a shortcut table (`MoveCaretLineStart`, `DeleteWordBackward`, and this
// slice's smaller set of them). Everything else is `kOther`, the identical
// policy PointerAction already has for a non-primary mouse button: an
// enumerator naming a key nothing consumes as an EDITING INTENT would be a
// promise this engine does not keep. `kOther` no longer means "dropped
// before it becomes a KeyEvent" as of 8-2, though: a key with no editing
// intent can still carry a real `LogicalKey` (KeyEvent::logical_key below) -
// 'C' is `kOther` here and `LogicalKey::kC` there, and 8-3's router is what
// will eventually read the second field, not this one.
enum class Key : std::uint8_t {
  kOther,
  kLeft,
  kRight,
  kHome,
  kEnd,
  kBackspace,
  kDelete,

  // PopupHost's own dismissal key (design.md section 5.2's Popup window
  // kind: "click outside or Escape"). Not a text-field editing intent like
  // the six above it, but the same "only what has a real consumer" policy
  // this enum's own comment states applies to it too.
  kEscape,

  // 7-4's Tab/Shift-Tab (`mods` on KeyEvent below already carries the
  // distinction). design.md section 5.5.2 lists Tab under "焦点树 + 显式
  // tab_index" (section 5.5), not under a text field's own editing intents
  // - it is the one keyboard input this project routes through
  // `dg::Focus::focus_next()`/`focus_previous()` rather than through a
  // widget's model at all.
  kTab,

  // 7-5's Dropdown/menu keyboard navigation (design.md section 5.6's
  // Dropdown/Menu): arrow-key highlight movement and Enter to
  // activate the highlighted option. Neither existed before this slice
  // because nothing here had a list of options to move a highlight through
  // - the identical "only what has a real consumer" policy this enum's own
  // comment already states for kEscape/kTab. kUp/kDown are deliberately NOT
  // named kBackward/kForward or folded into a generic "menu navigate"
  // action: a dropdown's own vertical option list is the only consumer so
  // far, matching this project's own standing rule against a speculative
  // vocabulary.
  kUp,
  kDown,
  kEnter,

  // kTextArea's page-wise caret movement (WidgetSet::text_area_move()).
  kPageUp,
  kPageDown,
};

enum class KeyAction : std::uint8_t {
  kDown,
  kUp,
};

// One key changing state on one window.
//
// `mods` is design.md section 5.5.1's own bitmask (dg::Modifier,
// drawgui/shortcuts/chord.h) - Shift/Mod/Alt, not just Shift, because 8-3's
// router needs the full set to build a dg::Chord and match it against
// dg::all_shortcut_bindings(). Replacing the single `shift` bool this field
// used to be, rather than adding `mods` alongside it: two fields carrying
// overlapping truth (`shift` and `has(mods, Modifier::kShift)`) could
// disagree, and this struct's own prior comment already argued against
// exactly that ("a field nobody reads is a field nobody can trust stayed
// correct" - the same reasoning applies to two fields that both claim to
// answer the same question).
//
// `logical_key` is design.md section 5.5.2's OTHER routing level: `key`
// above is an editing intent a widget consumes directly, and `logical_key`
// is the shortcut-table half a dg::Chord is built from - two separate
// fields for two separate levels, per chord.h's own comment and
// LogicalKey's own generated header. `LogicalKey::kInvalid` means this key
// has no entry in input/shortcuts.toml at all, the identical "no
// enumerator/mapping without a real consumer" policy `Key::kOther` already
// states for itself.
struct KeyEvent {
  WindowId window;
  KeyAction action = KeyAction::kDown;
  Key key = Key::kOther;
  Modifier mods = Modifier::kNone;
  LogicalKey logical_key = LogicalKey::kInvalid;
};

// Committed text from the platform's text-input mechanism, UTF-8 as SDL
// delivers it. This is ALSO design.md's IME hook point (line ~142-143's
// `start_text_input`/`stop_text_input`) doing its ordinary ASCII job: SDL3
// generates no SDL_EVENT_TEXT_INPUT at all until start_text_input() has been
// called on the window, IME or not, so this plumbing is required for plain
// ASCII typing to work in the first place - it is not a placeholder built
// "just in case" for a later slice. A composed, non-ASCII character an IME
// commits still arrives here as ordinary committed text - this library does
// not distinguish "typed" from "IME-committed", and a TextField widget's
// text_field_insert() is the single place
// either kind lands, unchanged by which one it was.
//
// 7-3 is what now also reads TextEditingEvent below for the
// PREVIEW half of composition - this struct's own job (the COMMIT half) is
// untouched by that: a real IME still delivers a TextInputEvent exactly like
// this at the moment it commits, whether or not any TextEditingEvent ever
// preceded it.
struct TextInputEvent {
  WindowId window;
  std::string text;
};

// The IME's in-progress, NOT YET COMMITTED composition/preedit string -
// SDL_EVENT_TEXT_EDITING, unread by 4-9 and named there as P7's own job
// (design.md line ~1719); this is 7-3 reading it. The short version:
//
// `text` is UTF-8, exactly like TextInputEvent::text - empty means
// composition just ended WITHOUT committing anything (SDL's own convention:
// a real commit is a SEPARATE, later TextInputEvent, never folded into this
// one).
//
// `start`/`length` are SDL's OWN documented unit, quoted verbatim because it
// is a THIRD offset convention this project had not measured before this
// slice: "the start cursor is the position, in UTF-8 CHARACTERS, where new
// typing will be inserted... length is the number of UTF-8 characters that
// will be replaced by new typing" (SDL3's own SDL_events.h). This is neither
// of the two units 7-2b already measured for Skia's own editing surface
// (UTF-8-byte-native, the API this project actually calls; UTF-16, the
// legacy API it never calls) - "UTF-8 characters" reads as a codepoint
// count, not a byte offset, which is exactly the trigger 7-2b's own
// cross-reference said to watch for. `-1` is SDL's documented sentinel for
// "not set" on either field. This could NOT be verified against a genuine
// composition sequence on this project's own
// development machine - every real IME probed here never delivers this
// event at all (section 2) - so WidgetSet::text_field_composition_update()
// converts these units to a byte offset by walking codepoints (the only
// literal reading of SDL's own words available), clamped defensively
// against exactly the "absurd offset from an untrusted source" case
// `-DDG_SANITIZE=ON` is meant to catch, but the conversion itself is
// unverified against a live IME - named, not hidden.
struct TextEditingEvent {
  WindowId window;
  std::string text;
  int start = -1;
  int length = -1;
};

// A change in a window's geometry, visibility or focus, as reported by the
// platform - including changes the caller asked for itself (set_size(),
// minimize(), ...), because on most platforms those take effect
// asynchronously and the event is the only confirmation that they happened.
enum class WindowEventKind : std::uint8_t {
  // The drawable size changed. `width`/`height` are the new size in PHYSICAL
  // pixels - the same numbers drawable_size() reports - and the window is
  // also in PumpResult::needs_repaint. Reported only when the size actually
  // differs from the last one reported (or the size at open()).
  kResized,
  // The window moved. `x`/`y` are the new top-left position in the
  // platform's logical screen coordinates, the same units position() uses.
  kMoved,
  kMinimized,
  kMaximized,
  // Back to normal from minimized or maximized.
  kRestored,
  kFocusGained,
  kFocusLost,
  kEnteredFullscreen,
  kLeftFullscreen,
};

struct WindowEvent {
  WindowId window;
  WindowEventKind kind = WindowEventKind::kResized;
  int x = 0;
  int y = 0;
  int width = 0;
  int height = 0;
};

// A window's current state, read from the platform at the time of the call.
struct WindowState {
  bool minimized = false;
  bool maximized = false;
  bool fullscreen = false;
  bool focused = false;
  bool resizable = false;
};

// What a point of a borderless window means to the OS (SDL_HitTestResult): the
// platform then does the move / resize / snap itself.
enum class WindowHit : std::uint8_t {
  kNormal,
  kDraggable,
  kResizeTopLeft,
  kResizeTop,
  kResizeTopRight,
  kResizeRight,
  kResizeBottomRight,
  kResizeBottom,
  kResizeBottomLeft,
  kResizeLeft,
};

// Asked for a point in DEVICE pixels inside the window. Runs on the thread that
// pumps events (and, on Windows, possibly inside the OS's move/size loop), so it
// must only read.
using WindowHitTest = std::function<WindowHit(int x, int y)>;

// A file/text drop (SDL_EVENT_DROP_*). x/y are DEVICE pixels inside the
// window (0 for kBegin/kComplete when the platform gives none). `data` is the
// UTF-8 path (kFile) or dropped text (kText); empty otherwise.
struct DropEvent {
  enum class Kind : std::uint8_t { kBegin, kPosition, kFile, kText, kComplete };
  WindowId window;
  Kind kind = Kind::kFile;
  int x = 0;
  int y = 0;
  std::string data;
};

enum class FileDialogKind : std::uint8_t { kOpenFile, kOpenFolder, kSaveFile };

// One filter of a native file dialog: a label and extensions without the
// "*." (e.g. {"Audio", "mp3;flac"}); "*" means everything.
struct FileDialogFilter {
  std::string name;
  std::string pattern;
};

struct FileDialogRequest {
  FileDialogKind kind = FileDialogKind::kOpenFile;
  std::optional<WindowId> parent;
  std::vector<FileDialogFilter> filters;
  bool allow_many = false;
  std::string default_location;
};

// The outcome of one show_file_dialog(): chosen UTF-8 paths, or cancelled
// (no paths), or an error with a message.
struct FileDialogResult {
  enum class Status : std::uint8_t { kOk, kCanceled, kError };
  std::uint64_t request_id = 0;
  std::optional<WindowId> window;
  Status status = Status::kOk;
  std::vector<std::string> paths;
  std::string error;
};

// Everything one pump() turned up, split by what the caller has to do about
// it.
struct PumpResult {
  // Drop events and finished native file dialogs, in arrival order.
  std::vector<DropEvent> drops;
  std::vector<FileDialogResult> file_dialogs;

  // Windows that closed during this call, in the order they closed. A
  // cancellable_close window (WindowSpec) is never in here directly from a
  // user's close request - see close_requested below.
  std::vector<WindowId> closed;

  // A cancellable_close window's own close request - `on_close_request`,
  // design.md section 5.2 - reported HERE INSTEAD OF closed above, and the
  // window is NOT destroyed: it stays exactly as open as it was before this
  // pump() call, with nothing else about it changed. A caller runs whatever
  // veto logic it wants (an "unsaved changes" prompt, most concretely) and
  // then either calls close_now(id) to actually destroy it or does nothing
  // at all, which is what makes doing nothing the same thing as vetoing -
  // there is no separate "cancel" call to remember to make.
  std::vector<WindowId> close_requested;

  // Windows whose contents are now stale - newly exposed, or resized. A
  // resize also appears in window_events below with its new size, but the
  // only correct response to either is the same: ask for the drawable size
  // again and draw a frame at it. Assuming the old size is still valid is
  // how a resize turns into a torn frame or a heap overflow.
  std::vector<WindowId> needs_repaint;

  // Windows where the platform took a press on a drag region (set_hit_test()
  // kDraggable) for a window move, so no pointer event arrives for it. The
  // runtime counts two quick ones as a double-click (maximize / restore).
  std::vector<WindowId> drag_presses;

  // In the order they happened, which is the whole of what makes them usable:
  // a press and the release that ends it are only a click if nothing was
  // reordered between them.
  //
  // A caller must handle `needs_repaint` BEFORE these. A resize changes where
  // every widget is, and a pointer event that arrived in the same pump would
  // otherwise be hit-tested against the layout the window no longer has.
  std::vector<PointerEvent> pointer;

  // Keyboard and committed-text events, in the order they arrived. Routing
  // either to a specific widget (which one has FOCUS) is the caller's job -
  // this layer only reports that a window received them, the same
  // window-scoped granularity every event above already has.
  std::vector<KeyEvent> key;
  std::vector<TextInputEvent> text_input;

  // Composition-preview events (7-3) - SDL_EVENT_TEXT_EDITING.
  // Ordinary on every platform this project has measured; on the one it
  // develops on, a real IME never
  // produces one at all (it draws its own composition window instead), so
  // this vector is empty in every real run so far and is exercised by
  // WindowManager::post_text_editing()'s synthetic injection instead.
  std::vector<TextEditingEvent> text_editing;

  // Geometry, minimize/maximize/fullscreen and focus changes, in the order
  // they happened. A resize is reported here AND in needs_repaint above:
  // the repaint is still the only correct response to it, this entry just
  // says what the new size is.
  std::vector<WindowEvent> window_events;

  // Timers (add_timer()) whose deadline had passed when this pump() checked,
  // earliest deadline first (ties in creation order). A repeating timer
  // appears at most ONCE per pump() even if it is several periods late - it
  // is rescheduled one period after the time it was found due, never
  // replayed in a burst. A one-shot timer is gone once it appears here.
  std::vector<TimerId> timers;

  // Payloads of post_user_event() calls, in the order they were posted (per
  // posting thread; between threads, the order the platform queue took
  // them).
  std::vector<std::uint64_t> user_events;

  // True when at least one wake() was consumed by this pump(). Several
  // wake()s before one pump() collapse into one true.
  bool woken = false;
};

// THREADS. Every WindowManager method must be called on the thread that
// called create() (the "main thread" - SDL requires its video calls there),
// EXCEPT wake() and post_user_event(), which may be called from any thread at
// any time while the WindowManager is alive, concurrently with each other and
// with whatever the main thread is doing (including blocking in pump()). The
// caller must stop/join those threads before the WindowManager is destroyed
// or moved from; a call racing destruction is undefined.
class WindowManager {
 public:
  // Initializes the platform's video subsystem. One at a time per process.
  [[nodiscard]] static Expected<WindowManager, WindowError> create();

  WindowManager(WindowManager&&) noexcept;
  WindowManager& operator=(WindowManager&&) noexcept;
  WindowManager(const WindowManager&) = delete;
  WindowManager& operator=(const WindowManager&) = delete;

  // Closes every window still open and shuts the video subsystem down.
  ~WindowManager();

  // Opens a window immediately. Windows already open are unaffected, and the
  // new one is filled with spec.fill before this returns.
  [[nodiscard]] Expected<WindowId, WindowError> open(const WindowSpec& spec);

  // Opens an ordinary top-level window that is also `owner`'s CHILD - real
  // SDL_SetWindowParent()/SDL_SetWindowModal() ownership, not a convention
  // this engine invents on top of an unrelated window - design.md section
  // 5.2's `Dialog` window kind ("有 owner，可模态"), 7-5b's own prerequisite.
  // `owner` must already be open. This is the
  // window's OS-level shape only: the modal FOCUS trap this engine's own
  // dg::Focus enforces (set_guarded(), focus.h) is a separate, necessary
  // mechanism, because SDL's own modal enforcement (blocking input to the
  // owner at the platform level) and this engine's own click/set() routing
  // are two different layers - a headless/dummy-driver backend, in
  // particular, has no platform-level modal enforcement to fall back on at
  // all - measured on THIS call specifically.
  [[nodiscard]] Expected<WindowId, WindowError> open_dialog(const WindowSpec& spec,
                                                            WindowId owner);

  [[nodiscard]] std::size_t open_window_count() const;

  // Asks for one window to close, by the same route the window manager's own
  // close button takes. It has not closed when this returns - the close is
  // observed from pump(), exactly like a user-initiated one. An id that names
  // no open window is ignored, which is what makes asking twice harmless.
  //
  // A window opened with WindowSpec::cancellable_close does NOT close from
  // this alone: the request surfaces through PumpResult::close_requested
  // instead (see its own comment), and close_now() below is what actually
  // destroys it.
  void request_close(WindowId id);

  // Destroys a window immediately and synchronously, applied to an
  // ordinary/dialog window: once a caller has decided (perhaps after
  // running its own on_close_request veto logic) that a close should
  // actually happen, there is no "same route a user takes" left to
  // imitate, because the route a user took is exactly what already
  // produced the close_requested entry this is answering. An id naming no
  // open window is ignored, matching request_close()'s idempotence. Safe
  // to call on a window that was never cancellable_close at all - it is
  // simply request_close() without the round trip through pump().
  void close_now(WindowId id);

  // Waits up to timeout_ms for something to happen, then handles everything
  // queued. Empty on a timeout.
  //
  // timeout_ms < 0 waits with no limit. Either way the wait is cut short at
  // the nearest pending timer's deadline (see add_timer()) and by wake() /
  // post_user_event() from any thread; with no timers and no events the
  // thread sleeps in the platform's own wait - no polling, no idle CPU.
  [[nodiscard]] PumpResult pump(int timeout_ms);

  // -- Timers and cross-thread wake-ups --------------------------------------

  // Schedules a timer `delay_ms` (clamped to >= 0) after now, by this
  // manager's clock. It is reported through PumpResult::timers by the first
  // pump() that runs at or after its deadline; there are no callbacks. A
  // repeating timer is then rescheduled `delay_ms` (clamped to >= 1) later,
  // until cancelled. Timers belong to the manager, not to a window.
  TimerId add_timer(int delay_ms, bool repeat = false);

  // Stops a timer. True if it was pending; false for an id that already fired
  // (one-shot), was cancelled, or was never issued - so cancelling twice is
  // harmless. A timer cancelled before a pump() never appears in it.
  bool cancel_timer(TimerId id);

  // How long pump(timeout_ms) would actually wait right now: timeout_ms, cut
  // to the time until the nearest timer deadline (0 when one is already
  // due). -1 means "no limit". A test observation point for "pump wakes for
  // the timer", and what pump() itself uses.
  [[nodiscard]] int effective_wait_ms(int timeout_ms) const;

  // The clock timers and derived click counts read. Defaults to
  // dg::steady_anim_time (anim/clock.h); a test passes a function returning
  // a hand-advanced AnimTime so deadlines are exact. nullptr restores the
  // default. Changing clocks does not move pending deadlines.
  void set_clock(AnimTime (*now)());

  // Wakes a pump() blocked on any thread's behalf - the only methods here
  // that are THREAD-SAFE (see the class comment). wake() sets
  // PumpResult::woken; post_user_event() appends `payload` to
  // PumpResult::user_events. Both go through the platform's own thread-safe
  // event queue, so they are delivered in order with every other event and
  // never lost while the manager lives; if the queue is full (SDL: 65535
  // events) the call returns false and nothing is posted.
  bool wake();
  bool post_user_event(std::uint64_t payload);

  // -- System tray (SDL_tray; one icon per manager) -------------------------
  //
  // Unsupported drivers (dummy/headless, Linux without GTK3 + AppIndicator)
  // answer with an error and never crash. Main thread only.
  [[nodiscard]] Expected<void, WindowError> tray_create(const ImageView& icon,
                                                        std::string_view tooltip);
  Expected<void, WindowError> tray_set_tooltip(std::string_view tooltip);
  // `items`: lines "id<TAB>label[<TAB>flags]"; label "-" is a separator, N
  // leading '>' make the entry a child of the previous entry of depth N-1
  // (a submenu); flags: c checkbox, x checked checkbox, d disabled. Replaces
  // the whole menu.
  Expected<void, WindowError> tray_set_menu(std::string_view items);
  void tray_destroy();
  // Entry activations since the last call (id; checked state of a checkbox,
  // else 0), in order. Entry callbacks run inside pump() and wake it.
  struct TrayActivation {
    std::int32_t id = 0;
    bool checked = false;
  };
  [[nodiscard]] std::vector<TrayActivation> take_tray_activations();

  // -- Native file dialogs -------------------------------------------------
  //
  // Shows SDL's async open/save/folder dialog. Returns a request id (> 0), or
  // 0 when `request` is unusable (unknown parent). The platform calls back on
  // an arbitrary thread; the result is queued under a mutex and delivered by a
  // later pump() in PumpResult::file_dialogs (woken like wake()). Main thread.
  [[nodiscard]] std::uint64_t show_file_dialog(const FileDialogRequest& request);
  // TEST-ONLY: delivers `result` exactly as the platform callback would
  // (thread-safe). False when the event queue is full.
  bool inject_file_dialog_result(FileDialogResult result);

  // -- Pointer capture ---------------------------------------------------------
  //
  // Keeps pointer motion and button releases flowing to `id` while the
  // pointer is outside it - even outside every window of this application -
  // for the length of a drag. Reported positions are then OUTSIDE the
  // window's bounds (negative, or >= drawable_size()), so a hit test finds
  // nothing; dg::Interaction already keeps the press held and reports the
  // release (without a click) in that case - see Interaction::capture_target().
  //
  // Capture ends at release_pointer_capture(), when the captured window
  // closes, or automatically when a kUp leaves no button held. The intended
  // use is to call capture_pointer() on the kDown that starts a drag and let
  // the matching kUp end it. Returns false only for an id naming no open
  // window; the platform call itself is best effort (SDL's dummy driver has
  // no capture), and SDL already captures implicitly while a button is held
  // on most desktop backends - this makes it explicit and observable.
  // A kLeave may still arrive for a captured window when the pointer exits
  // it; it does not end the capture.
  bool capture_pointer(WindowId id);
  void release_pointer_capture();
  [[nodiscard]] std::optional<WindowId> pointer_capture() const;

  // Moves the actual pointer, in the window's physical pixels.
  //
  // This is the real thing: the display server moves the cursor and delivers
  // the motion event it would have delivered had a hand done it. Together with
  // post_pointer_button() it lets a demo drive itself along a scripted path
  // THROUGH the ordinary event queue, hit testing and state machine - never
  // around them. A scripted mode that called the state machine directly would
  // prove nothing about the path a user takes, which is the only path that can
  // be wrong.
  void warp_pointer(WindowId id, int x, int y);

  // Puts a button press or release on the platform's own event queue, by the
  // same route request_close() uses for a close. `button` defaults to
  // kPrimary, so every call site written before 7-5b keeps posting exactly
  // the primary-button event it always did with no source change; a caller
  // driving the secondary-button context-menu path passes kSecondary
  // explicitly.
  //
  // Pushed rather than synthesized at the device, because no windowing system
  // offers a "press the button" call - warping the pointer is as far as the
  // real hardware path goes. The event is indistinguishable from a physical
  // one once queued, so everything downstream of pump() is exercised exactly
  // as it is for a user.
  //
  // `clicks` is the platform click count the event carries; 0, the default,
  // means "none", and the manager derives one (see PointerEvent::clicks) -
  // which is how a test drives a double click deterministically under
  // set_clock().
  void post_pointer_button(WindowId id, bool down, int x, int y,
                           PointerButton button = PointerButton::kPrimary, int clicks = 0);

  // Puts a real SDL_EVENT_WINDOW_EXPOSED on the platform's own event queue,
  // by the same route request_close()/post_pointer_button() use. Exists so
  // tests/unit/test_expose_repaint.cpp can verify the expose ->
  // PumpResult::needs_repaint dispatch contract under the dummy video
  // driver, which never generates a real expose on its own. That contract
  // is the whole fix for the defect that test file guards: the platform's
  // own paint() (src/platform/sdl3/window_manager.cpp) is a no-op once a
  // window's shows_fill has been cleared by present(), so after a window's
  // first frame, PumpResult::needs_repaint is the ONLY notification a
  // caller gets that a later expose needs a fresh frame from it.
  void post_expose(WindowId id);

  // Puts a wheel scroll on the platform's own event queue, same route as
  // post_pointer_button(). `dx`/`dy` are notches, matching
  // PointerEvent::wheel_x/wheel_y; the position at which the wheel is
  // reported to have happened is the window's LAST warped/real pointer
  // position, which is what a real wheel event also does - a wheel has no
  // position of its own, it reports wherever the cursor already is.
  void post_wheel(WindowId id, float dx, float dy);

  // design.md line ~142-143's IME hook point, `IWindow::start_text_input(rect)`
  // / `stop_text_input()`, implemented here as a direct SDL3 passthrough -
  // required for SDL_EVENT_TEXT_INPUT to be generated AT ALL (SDL3 gates it
  // on this call regardless of whether an IME is active), so it is real
  // plumbing this slice needs for plain ASCII typing, not a placeholder
  // reserved for a later one. `rect` is the on-screen caret rectangle IMEs
  // use to position a candidate window - confirmed empirically, on this
  // project's own development machine, that this rect
  // is exactly what the real IME (fcitx5) reads to place its OWN, real X11
  // composition window: moving `caret_rect` moves that window one-for-one.
  // No composition PREVIEW is read here - see TextEditingEvent's own
  // comment for that half, which 7-3 built as a separate
  // pump()-reported event rather than folding it into this call.
  void start_text_input(WindowId id, const PixelRect& caret_rect);
  void stop_text_input(WindowId id);

  // SDL_ClearComposition - tells the platform's own IME to abandon whatever
  // it is composing, without committing it. 7-3's own cancellation path
  // (Escape mid-composition) calls this alongside
  // WidgetSet::text_field_cancel_composition() so both halves - this
  // engine's model and the platform's own IME state - agree; calling only
  // one would leave the other one ahead, showing (or expecting) a
  // composition the other side has already forgotten.
  void clear_composition(WindowId id);

  // Puts a real key event on the platform's own event queue, same route
  // post_pointer_button() uses - so a scripted run exercises the actual
  // SDL event queue and this manager's own dispatch(), not a shortcut around
  // either.
  void post_key(WindowId id, bool down, Key key, bool shift);

  // The identical route post_key() uses, for a key that carries a
  // `LogicalKey` (8-3c's own shortcut keys - PageUp/PageDown, which
  // input/shortcuts.toml binds and `Key` (this file's own editing-intent
  // enum, above) has no case for) rather than a `dg::Key` editing intent.
  // Kept a separate overload rather than widening `Key` with a PageUp/
  // PageDown enumerator: `Key`'s own comment already states every
  // enumerator needs a real editing-intent consumer, and neither
  // `is_text_editing_intent()` (router.cpp) nor any other switch over `Key`
  // would ever gain a case for a key that is a shortcut, not an editing
  // intent - the identical "no enumerator without a real consumer" policy
  // `LogicalKey`'s own generated header already states for itself. Gives
  // `to_logical_key()`'s reverse mapping (SDL3's own window_manager.cpp)
  // its first real caller - previously declined by name for exactly that
  // reason ("nothing calls it yet").
  // `mods` defaults to Modifier::kNone, so 8-3c's own existing call site
  // (examples/10_scrolling, PageUp/PageDown - neither binding carries a
  // modifier) keeps posting exactly the unmodified event it always did with
  // no source change. 8-4's own real end-to-end clipboard check
  // (examples/12_text_input) is what makes a real modifier worth carrying
  // here: `Mod+C`/`Mod+X`/`Mod+V`/`Mod+A` cannot be posted onto the actual
  // SDL event queue at all without one.
  void post_logical_key(WindowId id, bool down, LogicalKey key,
                        Modifier mods = Modifier::kNone);

  // Puts committed text on the platform's own event queue as a real
  // SDL_EVENT_TEXT_INPUT, the same route post_key() uses.
  void post_text_input(WindowId id, const std::string& text);

  // Puts a synthetic SDL_EVENT_TEXT_EDITING on the platform's own event
  // queue - the SAME precedent post_text_input()/post_pointer_button()
  // already establish for driving a real event through the real queue and
  // this manager's own dispatch() deterministically. This is 7-3's answer
  // to the testing problem: a real IME
  // on this development machine never produces a genuine
  // SDL_EVENT_TEXT_EDITING at all (section 2), so this is the only
  // deterministic way this project has to exercise the composition-preview
  // code path in a CTest entry - a synthesized event, observed from
  // pump() exactly like a user-initiated one, but NOT a substitute for
  // verifying against a live composing IME. `start`/`length` are passed
  // through verbatim as SDL's own ints - TextEditingEvent's own comment is
  // where the unit question is recorded.
  void post_text_editing(WindowId id, const std::string& text, int start, int length);

  // Puts UTF-8 text on the platform clipboard (8-4, design.md section
  // 5.5.1's clipboard seam). A METHOD on WindowManager, not a free
  // function: SDL's own clipboard calls require the video subsystem to be
  // initialised, and this manager is the only thing in this codebase that
  // guarantees that (this file's own top comment) - a free function would
  // compile fine and silently do nothing without a live WindowManager,
  // where a method makes the dependency a structural fact the caller
  // cannot get around. `std::string_view` in, never a `const char*`
  // reinterpreted from SDL's own type: no SDL type crosses this header,
  // matching every other method on this class.
  //
  // Returns false on an SDL-reported failure (SDL_SetClipboardText itself
  // returns bool, true on success - SDL3's own convention, not SDL2's
  // 0-on-success int, the same distinction WindowManager::create() already
  // states for SDL_Init). No WindowError is threaded through: nothing here
  // has a caller that branches on the failure REASON specifically, only on
  // whether it happened at all - see WindowError's own comment for why a
  // message rather than a code is this project's default, and see this
  // method's own boolean return for why even a message is not built ahead
  // of a caller that reads it.
  bool set_clipboard_text(std::string_view text);

  // The platform clipboard's current text, decoded as UTF-8 - SDL's own
  // encoding (SDL_GetClipboardText's documented return). Empty for every
  // "nothing to paste" case this project has measured: nothing was ever
  // set, an X11/Wayland source application's own clipboard ownership has
  // lapsed (the clipboard is served lazily by whichever process last
  // copied, and that process can exit), or any other SDL-reported failure -
  // SDL_GetClipboardText's own documented behaviour is to return an empty
  // string rather than NULL for "nothing here", verified against the
  // installed SDL3 header (SDL_clipboard.h) rather than assumed from
  // SDL2's differently-shaped API. A caller therefore gets the identical
  // answer for every absence case rather than a second one to handle -
  // never a hang, a crash, or a null dereference, which is the actual
  // guarantee this method exists to make (a lazily-served, since-exited
  // source process is a normal condition on this platform, not a bug to
  // detect).
  [[nodiscard]] std::string get_clipboard_text() const;

  // The size a frame for this window must be rasterized at, right now.
  //
  // Asked for per frame rather than remembered from open(): the window
  // manager, the user and the compositor all resize windows, and a cached
  // size is stale from the moment one of them does.
  [[nodiscard]] Expected<PixelSize, WindowError> drawable_size(WindowId id) const;

  // Device pixels per logical pixel for this window (1.0 for an unknown id).
  // Windows are created with SDL_WINDOW_HIGH_PIXEL_DENSITY, so this is the
  // real display scale (1.0 / 1.5 / 2.0 ...) and follows monitor moves. The
  // environment variable DRAWGUI_SCALE (0.5..8) forces it at open() time.
  [[nodiscard]] float scale(WindowId id) const;

  // Forces the scale (0.5..8), keeping the window's logical size - the window
  // is resized so its drawable size becomes logical * scale. For tests and
  // for previewing a layout at another DPI.
  void set_scale_override(WindowId id, float scale);

  // The channel order this window's surface expects. An error means the
  // window is in a format drawgui has never seen, not that the window is
  // broken - see PixelFormat.
  [[nodiscard]] Expected<PixelFormat, WindowError> surface_format(WindowId id) const;

  // Which backend is presenting this window's frames right now: kGl while
  // its GL presenter is up, kCpu when DRAWGUI_RENDERER=cpu forced it, when
  // GL never came up at open() (the window is then recreated without
  // SDL_WINDOW_OPENGL), or when the GL presenter degraded at runtime. See
  // RenderBackend; the fallback that got there is logged to stderr.
  [[nodiscard]] Expected<RenderBackend, WindowError> backend(WindowId id) const;

  // The GL-texture image nodes of the NEXT present() (see video_layer.h): the
  // GL presenter draws each texture under the UI frame, in the hole the raster
  // paint left. Replaces the previous list; the CPU presenter ignores it.
  // Unknown window: no-op.
  void set_video_layers(WindowId id, std::vector<VideoLayer> layers);

  // backend() plus the GL flavor: what dg_window_gl_info() reports. A CPU
  // window answers {kCpu, kUnknown}; a GL window its profile.
  [[nodiscard]] Expected<GlInfo, WindowError> gl_info(WindowId id) const;

  // The window's Skia Ganesh context - the one a host's externally-owned
  // texture must be wrapped against - or null when the window presents
  // through its software surface (no GL context, or one already degraded
  // away). Null also for an id naming no open window. A caller that got a
  // non-null context wraps the texture while it is CURRENT, which for a
  // GL-flagged window means on the thread that called pump()/present()
  // (SDL makes the context current around them); after a runtime degrade
  // the context is gone and this answers null, which is how the unsupported
  // path is told from the GL one.
  GrDirectContext* gl_direct_context(WindowId id);

  // True until this window's first successful present() - see present()'s
  // own comment ("presenting is what stops the window showing its
  // WindowSpec::fill"). This is a narrow, test-only observation point onto
  // state the window manager already tracks for its own real purpose
  // (deciding whether to redraw the flat fill colour on an expose event);
  // it exists so a regression test can prove "a frame was actually pushed to
  // the window" rather than merely inferring it from the absence of a
  // WindowError, which present() never returns just because a CALLER chose
  // not to call it at all - exactly the shape of the first-frame bug this
  // observation point was added to catch (see
  // tests/unit/test_first_frame_present.cpp).
  [[nodiscard]] Expected<bool, WindowError> showing_fill(WindowId id) const;

  // -- Window operations ---------------------------------------------------
  //
  // Every one of these fails with "no such window" for an id that names no
  // open window, like drawable_size(), and otherwise with the platform's own
  // reason when it refuses. Several take effect asynchronously on a real
  // display server: success means the request was accepted, and the
  // matching WindowEvent from pump() is what confirms it happened.
  //
  // Under SDL's dummy video driver (the one the tests run under), title,
  // size, position, min/max size and fullscreen all work and report
  // themselves back; minimize(), maximize(), restore() and set_icon() are
  // refused by the platform and fail; set_resizable() succeeds but the
  // driver never reports the window as resizable.

  [[nodiscard]] Expected<void, WindowError> set_title(WindowId id, std::string_view title);
  [[nodiscard]] Expected<std::string, WindowError> title(WindowId id) const;

  // Width and height in the platform's logical units - the units
  // WindowSpec::width/height are in - not the physical pixels
  // drawable_size() reports. Both must be positive.
  [[nodiscard]] Expected<void, WindowError> set_size(WindowId id, int width, int height);
  [[nodiscard]] Expected<PixelSize, WindowError> size(WindowId id) const;

  // Top-left corner in logical screen coordinates. Some window managers
  // (Wayland's in particular) never let a client choose or learn its own
  // position; there position() reports what the platform says, often 0, 0.
  [[nodiscard]] Expected<void, WindowError> set_position(WindowId id, int x, int y);
  [[nodiscard]] Expected<PixelPoint, WindowError> position(WindowId id) const;

  [[nodiscard]] Expected<void, WindowError> minimize(WindowId id);
  [[nodiscard]] Expected<void, WindowError> maximize(WindowId id);
  [[nodiscard]] Expected<void, WindowError> restore(WindowId id);
  // hide(): the window leaves the screen but stays open (it still counts in
  // open_window_count()). show(): shows it, restores it if minimized and raises it.
  [[nodiscard]] Expected<void, WindowError> hide(WindowId id);
  [[nodiscard]] Expected<void, WindowError> show(WindowId id);
  [[nodiscard]] Expected<void, WindowError> set_fullscreen(WindowId id, bool fullscreen);
  [[nodiscard]] Expected<void, WindowError> set_resizable(WindowId id, bool resizable);

  // Installs the hit test of a borderless window (an empty function removes it).
  [[nodiscard]] Expected<void, WindowError> set_hit_test(WindowId id, WindowHitTest test);

  // Windows 11: asks DWM for rounded corners and a shadow on a borderless window.
  // True when it did (false everywhere else - the caller then draws a square
  // border itself).
  [[nodiscard]] bool apply_native_frame(WindowId id);

  // Logical units; 0 on an axis removes that axis's limit. Negative values,
  // or a minimum larger than an already-set maximum (or the reverse), fail.
  [[nodiscard]] Expected<void, WindowError> set_min_size(WindowId id, int width, int height);
  [[nodiscard]] Expected<void, WindowError> set_max_size(WindowId id, int width, int height);

  // Copied before this returns. `icon.format` may be kBgra8888 or kRgba8888;
  // unlike a presented frame the alpha channel is honoured. Fails without
  // calling the platform when the image is empty, has no pixels, or a
  // row_bytes smaller than width * 4.
  [[nodiscard]] Expected<void, WindowError> set_icon(WindowId id, const ImageView& icon);

  [[nodiscard]] Expected<WindowState, WindowError> state(WindowId id) const;

  // Puts the platform's own event for `kind` on its event queue, by the
  // same route post_expose() uses, so a test can drive the WindowEvent
  // dispatch for changes the dummy driver never produces itself
  // (minimize/maximize/restore/focus). `kResized` and `kMoved` carry no
  // payload here and are ignored - set_size()/set_position() produce real
  // ones.
  void post_window_event(WindowId id, WindowEventKind kind);

  // -- Mouse cursor ----------------------------------------------------------
  //
  // Each window remembers the cursor it wants: the RESOLVED one - what the
  // node under the pointer asks for, normally dg::cursor_at()
  // (widget/cursor.h) recomputed by the caller after every pointer event -
  // and an optional OVERRIDE that wins over it while set (a caller keeping a
  // resize cursor for the length of its own drag, say). kAuto is stored as
  // kDefault. An id naming no open window is ignored.
  //
  // The platform cursor is one per pointer, not one per window, so a
  // window's cursor is put on screen only while the pointer is in that
  // window (the last one a motion or enter event came from - or any window
  // before the first such event), and again when the pointer enters it.
  // The platform is only called when the shape actually changes, so calling
  // set_cursor() on every motion event with the same value costs nothing.
  //
  // Best effort: a platform without the shape (SDL's dummy driver has no
  // cursors at all) keeps whatever it showed, silently and only tried once
  // per shape - current_cursor() still reports what was asked for.
  void set_cursor(WindowId id, Cursor cursor);
  void set_cursor_override(WindowId id, std::optional<Cursor> cursor);

  // The window's effective cursor: the override if set, else the resolved
  // one. Never kAuto.
  [[nodiscard]] Expected<Cursor, WindowError> current_cursor(WindowId id) const;

  // How many times the platform cursor has been switched (or a switch
  // attempted, on a platform with no cursors). A test observation point for
  // "only on change"; nothing else should need it.
  [[nodiscard]] std::uint64_t cursor_switch_count() const;

  // Copies `dirty` out of `image` onto the window and puts it on screen.
  //
  // `image` must cover the whole window - `dirty` selects the part of it that
  // has actually changed, in the window's own pixel coordinates, and is
  // clipped to the window before anything is copied. A caller repainting
  // everything passes the full bounds; a caller repainting a hover highlight
  // or a blinking caret passes just that, and pays for just that.
  //
  // Presenting is what stops the window showing its WindowSpec::fill: that
  // flat colour is what a window displays until its owner draws something,
  // and never again afterwards.
  [[nodiscard]] Expected<void, WindowError> present(WindowId id, const ImageView& image,
                                                    const PixelRect& dirty);

  // The same, for a caller that has several disjoint damage rectangles.
  //
  // Each call to the single-rectangle form is its own round trip to the
  // display server, and at 1080p that round trip costs far more than the
  // pixels do. Measured over six runs each, presenting a frame's two to four
  // damage rectangles one call at a time took 0.57 ms; one call carrying all
  // of them took 0.42 ms.
  //
  // Overlapping rectangles would be copied twice, so the set is expected to
  // be disjoint. dg::DamageRegion produces one.
  [[nodiscard]] Expected<void, WindowError> present(WindowId id, const ImageView& image,
                                                    std::span<const PixelRect> dirty);

 private:
  struct Impl;

  explicit WindowManager(std::unique_ptr<Impl> impl);

  std::unique_ptr<Impl> impl_;
};

}  // namespace dg
