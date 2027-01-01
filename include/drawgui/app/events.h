// dg::Event - everything dg::App::pump() reports, one struct per kind.
//
// Each alternative maps to exactly one C ABI DG_EVENT_* kind (or, for
// TreeEvent/TableEvent/WindowStateEvent, one per `kind` value); src/abi's
// own visitor is that mapping. Events name windows by WindowId and nodes by
// NodeId; a node that has no Window::create() record (a composed child) is
// reported as its nearest created ancestor where the C ABI did so, else as
// no node.

#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <type_traits>
#include <variant>
#include <vector>

#include "drawgui/render/node_id.h"
#include "drawgui/window/window_id.h"

namespace dg {
namespace events {

// A completed primary click. `node` = the clicked node when it was created
// through Window::create(). `clicks` = the multi-click count of the press.
// A checkbox or radio button has already changed when this is queued (ask
// Window::checked()). A radio button selected with the arrow keys reports
// one too, with clicks = 0 and x/y = 0.
struct ClickEvent {
  WindowId window;
  std::optional<NodeId> node;
  int x = 0;
  int y = 0;
  int clicks = 1;
  // A press on a row of a List/Table (the row) or a Tree (the pre-order
  // item); none for every other node or a press outside the rows.
  std::optional<int> item = std::nullopt;
  // The column of a Table press; none elsewhere.
  std::optional<int> column = std::nullopt;
  // The row's app key (RowItem/TreeEntry::key, TableRef::set_row_keys());
  // 0 = none.
  std::uint64_t item_key = 0;
  // EXPERIMENTAL (composition prototype): a click on a node inside a template
  // list row bubbles to the list - `container` is the list and `item` the row.
  std::optional<NodeId> container = std::nullopt;
};

// A secondary-button press on the nearest created node under the pointer.
struct ContextClickEvent {
  WindowId window;
  std::optional<NodeId> node;
  int x = 0;
  int y = 0;
  int clicks = 1;
  // As ClickEvent::item/column/item_key.
  std::optional<int> item = std::nullopt;
  std::optional<int> column = std::nullopt;
  std::uint64_t item_key = 0;
};

// A routed shortcut action; `node` = its target (none = app-wide). An
// action_id >= kUserActionBase (app.h) is one the app bound itself
// (App::add_shortcut()/Window::add_shortcut()).
struct ActionEvent {
  WindowId window;
  std::optional<NodeId> node;
  std::uint16_t action_id = 0;
};

// A user edit changed an editor's committed text.
struct TextChangedEvent {
  WindowId window;
  std::optional<NodeId> node;
};

// ABI 0.7: a text field's Enter key (kSubmit), or a text field/area losing
// keyboard focus (kBlur). `node` is the editor.
struct EditorEvent {
  enum class Kind : std::uint8_t { kSubmit, kBlur };
  WindowId window;
  std::optional<NodeId> node;
  Kind kind = Kind::kSubmit;
};

// ABI 0.7: the mouse wheel was applied to a scroll view / list / text area
// (even when it was already at its end). `x`/`y` = its offset afterwards.
struct ScrollEvent {
  WindowId window;
  std::optional<NodeId> node;
  int x = 0;
  int y = 0;
};

// ABI 0.10: a press-drag on a node marked with Window::set_drag_events().
// `phase` 0 = press, 1 = move (button held, pointer captured), 2 = release;
// `x`/`y` the pointer in device pixels.
struct DragEvent {
  WindowId window;
  std::optional<NodeId> node;
  int x = 0;
  int y = 0;
  int phase = 0;
};

// ABI 0.14: a node marked with Window::set_resize_events() got a new laid-out
// size (also once for its first size). `width`/`height` are logical pixels.
struct ResizedEvent {
  WindowId window;
  NodeId node;
  int width = 0;
  int height = 0;
};

// ABI 0.17: a key changed state while the key-events node had focus.
struct KeyNodeEvent {
  WindowId window;
  NodeId node;
  int key = 0;  // DG_KEY_*
  int mods = 0;
  bool down = true;
  int ch = 0;  // ABI 0.28: a typed codepoint (key = DG_KEY_OTHER) for a key-events node that is no editor
};

// ABI 0.18: an IME preedit changed on the focused editor (clicks: 0 = ended).
struct CompositionEvent {
  WindowId window;
  NodeId node;
  int start = 0;
  int length = 0;
  bool active = false;
};

// Keyboard focus moved; `node` = the newly focused node (none = blurred).
struct FocusChangedEvent {
  WindowId window;
  std::optional<NodeId> node;
};

// Poll mode of a lazy container (no provider): `node` materialised `row` as a
// placeholder box; fill it via the row root (dg_lazy_row_root()).
struct RowBindEvent {
  WindowId window;
  NodeId node;
  int row = -1;
};

// ABI 0.12: a lazy container trimmed a row root (and its subtree): `node` = the
// list, `row` the row it last showed (-1 if none), `user_data` the root's
// Window::set_user_data() value (read before the removal), so an app can free
// per-row state keyed by it.
struct RowReleasedEvent {
  WindowId window;
  NodeId node;
  int row = -1;
  std::uint64_t user_data = 0;
};

struct ListSelectEvent {
  WindowId window;
  NodeId node;
  int index = -1;
  int clicks = 1;
};

// A dropdown's selection changed; -1 = none.
struct ValueChangedEvent {
  WindowId window;
  NodeId node;
  int selected = -1;
  int previous = -1;
};

// A Window::open_menu() menu was activated (`item`) or dismissed (no item).
struct MenuEvent {
  WindowId window;
  std::optional<NodeId> anchor;
  std::optional<int> item = std::nullopt;
  std::int32_t menu_id = 0;
  // A menu-bar menu (NodeKind::kMenuBar): which of its menus; `anchor` is
  // the bar. None for an open_menu() menu.
  std::optional<int> bar_menu = std::nullopt;
  // The activated entry's MenuEntry::command (0 = none / dismissed).
  std::int32_t command = 0;
};

// `button` = -1 when Escape closed a dialog without a cancel button.
struct DialogResultEvent {
  WindowId window;
  int button = -1;
  std::int32_t dialog_id = 0;
};

struct TabSelectEvent {
  WindowId window;
  NodeId node;
  int index = 0;
};

struct TreeEvent {
  enum class Kind : std::uint8_t { kSelect, kExpand, kCollapse };
  Kind kind = Kind::kSelect;
  WindowId window;
  NodeId node;
  int item = 0;
};

struct TableEvent {
  enum class Kind : std::uint8_t { kSelect, kSort };
  Kind kind = Kind::kSelect;
  WindowId window;
  NodeId node;
  // The row (kSelect) or column (kSort).
  int index = 0;
  // kSelect from the pointer: the press's click count; 0 otherwise.
  int clicks = 0;
};

// The OS changed a window. kResized: x/y = the new drawable width/height;
// kMoved: x/y = the new position.
struct WindowStateEvent {
  enum class Kind : std::uint8_t {
    kResized,
    kMoved,
    kMinimized,
    kMaximized,
    kRestored,
    kFocusGained,
    kFocusLost,
    kEnteredFullscreen,
    kLeftFullscreen,
  };
  WindowId window;
  Kind kind = Kind::kResized;
  int x = 0;
  int y = 0;
};

struct WindowClosedEvent {
  WindowId window;
};

// The user asked to close a window that has close confirmation on
// (Window::set_close_confirmation()); it is still open. Call
// Window::close() (or App::destroy_window()) to accept, nothing to refuse.
struct CloseRequestedEvent {
  WindowId window;
};

// An animation Window::animate() started reached its end. Not queued for
// a cancelled one (Window::cancel_animation(), the node removed) or for
// an implicit transition (Window::set_transition()).
struct AnimationFinishedEvent {
  WindowId window;
  NodeId node;
  std::uint32_t animation = 0;
};

struct TimerEvent {
  TimerId timer;
};

struct UserEvent {
  std::uint64_t payload = 0;
};

// The user moved a slider (a drag, a track press or a key) to a different
// value; Window::slider() writes report none.
struct SliderEvent {
  WindowId window;
  NodeId node;
  float value = 0.0F;
  float previous = 0.0F;
};

// A press on a row part other than the row itself: a List/Tree/Table
// check box (kCheck; the new state is already applied - ask
// ListRef/TreeRef/TableRef::*_checked()) or a List row's trailing action
// button (kAction; `action` = its index into ListRef::set_row_actions()).
// `column` = the Table column, -1 elsewhere; `action` = -1 for kCheck.
struct RowPartEvent {
  enum class Part : std::uint8_t { kCheck, kAction };
  WindowId window;
  NodeId node;
  int item = 0;
  int column = -1;
  Part part = Part::kCheck;
  int action = -1;
  // As ClickEvent::item_key.
  std::uint64_t item_key = 0;
};

// SDL drop gesture. x/y are LOGICAL window coordinates; `node` the nearest
// created node under that point (none over bare background). `text` is the
// UTF-8 path (kFile) or dropped text (kText).
struct DropEvent {
  enum class Kind : std::uint8_t { kBegin, kPosition, kFile, kText, kComplete };
  WindowId window;
  Kind kind = Kind::kFile;
  std::optional<NodeId> node;
  int x = 0;
  int y = 0;
  std::string text;
};

// A native file dialog finished (WindowManager::show_file_dialog()).
struct FileDialogEvent {
  enum class Status : std::uint8_t { kOk, kCanceled, kError };
  std::optional<WindowId> window;
  std::uint64_t request_id = 0;
  Status status = Status::kOk;
  std::vector<std::string> paths;
  std::string error;
};

// ABI 0.47: a window's render backend changed between two pumps - currently
// only GPU -> CPU (the GL presenter's own frame verification failed and it
// degraded). Every GL image the window carried (dg_node_set_image_gl_texture)
// has been released and left BLANK by then; the app re-pushes frames through
// dg_node_set_image_rgba() while dg_window_gl_info() reads CPU. Queued by
// src/app/pump.cpp's per-window backend check, which runs after present() -
// the degrade happens INSIDE a present, so the check is the first place the
// change is visible.
struct RendererChangedEvent {
  WindowId window;
};

}  // namespace events

using Event = std::variant<
    events::ClickEvent, events::ContextClickEvent, events::ActionEvent,
    events::TextChangedEvent, events::FocusChangedEvent, events::ListSelectEvent,
    events::ValueChangedEvent, events::MenuEvent, events::DialogResultEvent,
    events::TabSelectEvent, events::TreeEvent, events::TableEvent, events::WindowStateEvent,
    events::WindowClosedEvent, events::TimerEvent, events::UserEvent, events::SliderEvent,
    events::RowPartEvent, events::CloseRequestedEvent, events::AnimationFinishedEvent,
    events::DropEvent, events::FileDialogEvent, events::EditorEvent, events::ScrollEvent,
    events::RowBindEvent, events::DragEvent, events::RowReleasedEvent, events::ResizedEvent,
    events::KeyNodeEvent, events::CompositionEvent, events::RendererChangedEvent>;

// std::visit(Overloaded{[](const events::ClickEvent& e) {...}, [](const auto&) {}}, event)
template <class... F>
struct Overloaded : F... {
  using F::operator()...;
};
template <class... F>
Overloaded(F...) -> Overloaded<F...>;

// The window an event names; none for TimerEvent/UserEvent.
[[nodiscard]] inline std::optional<WindowId> window_of(const Event& event) {
  return std::visit(
      [](const auto& e) -> std::optional<WindowId> {
        if constexpr (std::is_same_v<std::decay_t<decltype(e)>, events::TimerEvent> ||
                      std::is_same_v<std::decay_t<decltype(e)>, events::UserEvent>) {
          return std::nullopt;
        } else {
          return e.window;
        }
      },
      event);
}

// The event as `E`, or null: `if (auto* click = event_as<events::ClickEvent>(e))`.
template <class E>
[[nodiscard]] const E* event_as(const Event& event) {
  return std::get_if<E>(&event);
}

}  // namespace dg
