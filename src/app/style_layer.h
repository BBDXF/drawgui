// The runtime side of the style layer (src/style) and the behaviour layer:
// a window's Engine + its Host, the state bits pointer / focus / toggle drive,
// the default stylesheet (Button, Checkbox, Slider), and the attachable
// behaviours (pressable, toggle, draggable value). See doc/design/redesign.md
// sections 1 and 4.

#pragma once

#include <cstdint>
#include <string_view>

#include "app/state.h"

namespace dg::app_detail {

// Behaviour bits (NodeRecord::behaviours).
inline constexpr std::uint8_t kBehaviourPressable = 1;  // hover / active / click, focusable
inline constexpr std::uint8_t kBehaviourToggle = 2;     // a click flips :checked
inline constexpr std::uint8_t kBehaviourDraggable = 4;  // slider: press/drag sets the value
inline constexpr std::uint8_t kBehaviourSelectable = 8;  // a click sets :selected (siblings cleared)
inline constexpr std::uint8_t kBehaviourFocusable = 16;  // Tab order + click focus

// Creates the window's Engine and loads the default + app stylesheets.
void style_init(WinState& window);
// The stylesheet used before any app sheet: Button / Checkbox / Slider.
[[nodiscard]] std::string_view default_stylesheet();
void style_register(WinState& window, dg::NodeId id, std::string_view type);
// A composed child of a control: type "Part" + class `cls`.
void style_part(WinState& window, dg::NodeId id, std::string_view cls);
// Everything again (new stylesheet, theme switch).
void style_restyle_all(WinState& window, bool rematch = true);
// Restyles the queued nodes; call before layout.
void style_flush(WinState& window);

// Interaction / focus / checked / disabled -> state bits.
void style_pointer_change(WinState& window, const dg::InteractionChange& change);
void style_focus_change(WinState& window, const dg::FocusChange& change);
void style_disabled_changed(WinState& window, dg::NodeId node);

// Attaches behaviours to a plain node (a Box becomes a button-like thing).
void behaviours_attach(WinState& window, NodeRecord& record, std::uint8_t mask);
// A completed click: runs toggle. True when it flipped something.
bool behaviour_click(WinState& window, dg::NodeId clicked);
void behaviour_set_checked(WinState& window, dg::NodeId id, bool checked);

}  // namespace dg::app_detail
