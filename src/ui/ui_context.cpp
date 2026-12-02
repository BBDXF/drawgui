#include "drawgui/ui/ui_context.h"

#include <cstdint>

#include "drawgui/render/paragraph.h"
#include "drawgui/theme/token_ids.generated.h"

namespace dg {
namespace {

void read_color(const Theme& theme, ThemeVariant variant, dg_token_id id, Color& out) {
  if (const std::optional<Color> value = theme.color_value(id, variant)) {
    out = *value;
  }
}

void read_int(const Theme& theme, dg_token_id id, int& out) {
  if (const std::optional<int> value = theme.int_value(id)) {
    out = *value;
  }
}

}  // namespace

PopupStyle popup_style_from_theme(const Theme& theme, ThemeVariant variant) {
  PopupStyle style;
  read_color(theme, variant, DG_TOKEN_COLOR_SURFACE, style.surface);
  read_color(theme, variant, DG_TOKEN_COLOR_ON_SURFACE, style.on_surface);
  read_color(theme, variant, DG_TOKEN_COLOR_BORDER, style.border);
  read_color(theme, variant, DG_TOKEN_COLOR_PRIMARY_HOVER, style.item_hover);
  read_color(theme, variant, DG_TOKEN_COLOR_ON_PRIMARY, style.on_item_hover);
  read_color(theme, variant, DG_TOKEN_COLOR_PRIMARY_PRESSED, style.item_pressed);
  read_color(theme, variant, DG_TOKEN_COLOR_PRIMARY, style.accent);
  read_color(theme, variant, DG_TOKEN_COLOR_ON_PRIMARY, style.on_accent);
  read_color(theme, variant, DG_TOKEN_COLOR_PRIMARY_HOVER, style.accent_hover);
  read_color(theme, variant, DG_TOKEN_COLOR_PRIMARY_PRESSED, style.accent_pressed);
  read_color(theme, variant, DG_TOKEN_COLOR_ON_DISABLED, style.on_disabled);
  read_color(theme, variant, DG_TOKEN_COLOR_FOCUS_RING, style.focus_ring);
  read_color(theme, variant, DG_TOKEN_COLOR_SCRIM, style.scrim);
  read_int(theme, DG_TOKEN_RADIUS_MD, style.radius);

  read_color(theme, variant, DG_TOKEN_COLOR_HOVER, style.hover);
  read_color(theme, variant, DG_TOKEN_COLOR_PRESSED, style.pressed);
  read_color(theme, variant, DG_TOKEN_COLOR_CONTROL, style.control);
  read_color(theme, variant, DG_TOKEN_COLOR_BORDER_STRONG, style.border_strong);
  read_color(theme, variant, DG_TOKEN_COLOR_ON_SURFACE_MUTED, style.muted);
  read_color(theme, variant, DG_TOKEN_COLOR_SHADOW, style.shadow);
  // A highlighted menu row / secondary button uses the neutral hover and
  // pressed fills; the text keeps its normal colour.
  style.item_hover = style.hover;
  style.item_pressed = style.pressed;
  style.on_item_hover = style.on_surface;
  read_int(theme, DG_TOKEN_SIZE_CONTROL_HEIGHT, style.control_height);
  read_int(theme, DG_TOKEN_SPACE_CONTROL_X, style.control_x);
  read_int(theme, DG_TOKEN_RADIUS_CONTROL, style.radius_control);
  read_int(theme, DG_TOKEN_RADIUS_LG, style.radius_large);
  read_int(theme, DG_TOKEN_SIZE_SHADOW_BLUR, style.shadow_blur);
  read_int(theme, DG_TOKEN_SIZE_BORDER_WIDTH, style.border_width);
  read_int(theme, DG_TOKEN_SIZE_FOCUS_WIDTH, style.focus_width);
  read_int(theme, DG_TOKEN_SIZE_MENU_ITEM_HEIGHT, style.item_height);
  read_int(theme, DG_TOKEN_SIZE_ICON, style.icon);
  read_int(theme, DG_TOKEN_SPACE_ICON_GAP, style.icon_gap);
  int px = 0;
  px = static_cast<int>(style.font_size);
  read_int(theme, DG_TOKEN_SIZE_FONT, px);
  style.font_size = static_cast<float>(px);
  px = static_cast<int>(style.small_font_size);
  read_int(theme, DG_TOKEN_SIZE_FONT_SMALL, px);
  style.small_font_size = static_cast<float>(px);
  read_int(theme, DG_TOKEN_SPACE_MD, style.padding);
  return style;
}

int measure_text_width(const FontCatalog* fonts, FontId font, float size,
                       const std::string& text) {
  if (text.empty()) {
    return 0;
  }
  if (fonts != nullptr) {
    TextStyle style;
    style.text = text;
    style.font = font;
    style.size = size;
    style.align = TextAlign::kLeft;
    const Expected<Paragraph, FontError> built = Paragraph::build(*fonts, style, 100000.0F);
    if (built) {
      return static_cast<int>(built.value().caret_x(static_cast<int>(text.size())) + 0.999F);
    }
  }
  return static_cast<int>(static_cast<float>(text.size()) * size * 0.6F);
}

}  // namespace dg
