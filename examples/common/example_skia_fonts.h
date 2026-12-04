// Raw-Skia font lookup for the examples that draw outside dg::FontCatalog
// (the gallery and the HUD overlays). An empty directory means the OS font
// manager and the OS default families; a directory is the deterministic mode.
#pragma once

#include <string>

#include "include/core/SkFontMgr.h"
#include "include/core/SkFontStyle.h"
#include "include/core/SkTypeface.h"
#include "include/ports/SkFontMgr_directory.h"
#if defined(_WIN32)
#include "include/ports/SkTypeface_win.h"
#elif defined(__linux__)
#include "include/ports/SkFontMgr_fontconfig.h"
#include "include/ports/SkFontScanner_FreeType.h"
#endif

namespace example {

inline sk_sp<SkFontMgr> skia_font_manager(const std::string& font_dir) {
  if (!font_dir.empty()) {
    return SkFontMgr_New_Custom_Directory(font_dir.c_str());
  }
#if defined(_WIN32)
  return SkFontMgr_New_DirectWrite();
#elif defined(__linux__)
  return SkFontMgr_New_FontConfig(nullptr, SkFontScanner_Make_FreeType());
#else
  return nullptr;
#endif
}

// The UI sans (OS "sans-serif" / Segoe UI when the manager is the system one).
inline sk_sp<SkTypeface> skia_sans(SkFontMgr& manager, SkFontStyle style) {
  for (const char* name : {"sans-serif", "Segoe UI", "DejaVu Sans"}) {
    if (sk_sp<SkTypeface> face = manager.matchFamilyStyle(name, style)) {
      return face;
    }
  }
  return manager.matchFamilyStyle(nullptr, style);
}

inline sk_sp<SkTypeface> skia_mono(SkFontMgr& manager, SkFontStyle style) {
  for (const char* name : {"monospace", "Consolas", "DejaVu Sans Mono"}) {
    if (sk_sp<SkTypeface> face = manager.matchFamilyStyle(name, style)) {
      return face;
    }
  }
  return manager.matchFamilyStyle(nullptr, style);
}

inline sk_sp<SkTypeface> skia_serif(SkFontMgr& manager, SkFontStyle style) {
  for (const char* name : {"serif", "Times New Roman", "DejaVu Serif"}) {
    if (sk_sp<SkTypeface> face = manager.matchFamilyStyle(name, style)) {
      return face;
    }
  }
  return manager.matchFamilyStyle(nullptr, style);
}

}  // namespace example
