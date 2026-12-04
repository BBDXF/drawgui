// The text editors' palette, shared by editors.cpp, focus.cpp and list.cpp.

#pragma once

#include <cstdint>

#include "app/state.h"
#include "drawgui/graphics/types.h"
#include "drawgui/render/render_tree.h"

namespace dg::app_detail {

// NodeKind::kTextField / kTextArea metrics from the theme (size.control-height,
// space.control-x, size.font). Every colour, border and radius is the default
// stylesheet's: `TextField` / `TextArea` (box; :hover :focus :disabled) and the parts
// `.content .selection .underline .placeholder .caret` (+ the shared `.scrollbar`).
struct EditorPalette {
  int height = 32;
  int inset = 10;
  float font_size = 14.0F;
};

[[nodiscard]] EditorPalette editor_palette_for(const AppState& app);

}  // namespace dg::app_detail
