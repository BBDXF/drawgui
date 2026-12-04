#include "drawgui/render/font_catalog.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstddef>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "include/core/SkFontMgr.h"
#include "include/core/SkFontStyle.h"
#include "include/core/SkString.h"
#include "include/core/SkTypeface.h"
#include "include/ports/SkFontMgr_directory.h"
#if defined(_WIN32)
#include <windows.h>

#include "include/ports/SkTypeface_win.h"
#elif defined(__APPLE__)
#include "include/ports/SkFontMgr_mac_ct.h"
#elif defined(__linux__)
#include "include/ports/SkFontMgr_fontconfig.h"
#include "include/ports/SkFontScanner_FreeType.h"
#endif

#include "render/font_access.h"
#include "render/font_catalog_impl.h"

namespace dg {
namespace {

constexpr SkFontTableTag kCbdt = SkSetFourByteTag('C', 'B', 'D', 'T');
constexpr SkFontTableTag kSbix = SkSetFourByteTag('s', 'b', 'i', 'x');
constexpr SkFontTableTag kColr = SkSetFourByteTag('C', 'O', 'L', 'R');

char lower(char c) {
  return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
}

// Builds one representative face per family and sorts the result by family
// name. See FontCatalog::scan in the header for why sorting is required.
std::vector<FaceEntry> build_pool(const SkFontMgr& manager) {
  std::vector<FaceEntry> pool;
  const int families = manager.countFamilies();
  pool.reserve(static_cast<std::size_t>(families));
  for (int index = 0; index < families; ++index) {
    SkString name;
    manager.getFamilyName(index, &name);
    sk_sp<SkFontStyleSet> styles = manager.createStyleSet(index);
    if (!styles || styles->count() == 0) {
      continue;
    }
    sk_sp<SkTypeface> face = styles->matchStyle(SkFontStyle::Normal());
    if (!face) {
      continue;
    }
    const bool colour = has_colour_glyphs(*face);
    pool.push_back(FaceEntry{std::string{name.c_str()}, std::move(face), colour});
  }
  std::sort(pool.begin(), pool.end(),
            [](const FaceEntry& a, const FaceEntry& b) { return a.family < b.family; });
  return pool;
}

// Most specific first, so a "zh-Hans" rule beats a "zh" rule beats the generic
// one whatever order the caller listed them in. Stable, so two rules of equal
// specificity keep the caller's order and the answer stays a function of the
// table rather than of the sort.
void order_by_specificity(std::vector<FontFallbackRule>& rules) {
  std::stable_sort(rules.begin(), rules.end(),
                   [](const FontFallbackRule& a, const FontFallbackRule& b) {
                     return a.language.size() > b.language.size();
                   });
}

bool iequals(std::string_view a, std::string_view b) {
  if (a.size() != b.size()) {
    return false;
  }
  for (std::size_t i = 0; i < a.size(); ++i) {
    if (lower(a[i]) != lower(b[i])) {
      return false;
    }
  }
  return true;
}

std::string_view trim(std::string_view s) {
  while (!s.empty() && (s.front() == ' ' || s.front() == '\t' || s.front() == '"' ||
                        s.front() == '\'')) {
    s.remove_prefix(1);
  }
  while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '"' ||
                        s.back() == '\'')) {
    s.remove_suffix(1);
  }
  return s;
}

sk_sp<SkFontMgr> make_system_manager() {
#if defined(_WIN32)
  return SkFontMgr_New_DirectWrite();
#elif defined(__linux__)
  return SkFontMgr_New_FontConfig(nullptr, SkFontScanner_Make_FreeType());
#elif defined(__APPLE__)
  return SkFontMgr_New_CoreText(nullptr);
#else
  return nullptr;
#endif
}

bool is_system_default_name(std::string_view family) {
  return family.empty() || iequals(family, "system-ui") || iequals(family, "sans-serif");
}

// True when the user's UI language is Chinese (Windows: the user locale;
// elsewhere the usual locale variables).
bool locale_is_chinese() {
#if defined(_WIN32)
  wchar_t name[LOCALE_NAME_MAX_LENGTH] = {};
  if (GetUserDefaultLocaleName(name, LOCALE_NAME_MAX_LENGTH) > 0) {
    return name[0] == L'z' && name[1] == L'h';
  }
  return false;
#else
  for (const char* var : {"LC_ALL", "LC_MESSAGES", "LANG"}) {
    const char* value = std::getenv(var);
    if (value != nullptr && *value != '\0') {
      return value[0] == 'z' && value[1] == 'h';
    }
  }
  return false;
#endif
}

// The OS's default UI face: fontconfig's "sans-serif" on Linux (it honours the
// locale, so CJK users get a CJK-capable match), Segoe UI / Microsoft YaHei on
// Windows, the system UI font on macOS.
sk_sp<SkTypeface> match_system_default(const SkFontMgr& manager, SkFontStyle style) {
  sk_sp<SkTypeface> face;
#if defined(_WIN32)
  face = manager.matchFamilyStyle(locale_is_chinese() ? "Microsoft YaHei" : "Segoe UI", style);
  if (!face) {
    face = manager.matchFamilyStyle("Segoe UI", style);
  }
#elif defined(__APPLE__)
  face = manager.matchFamilyStyle(".AppleSystemUIFont", style);
  if (!face) {
    face = manager.matchFamilyStyle("Helvetica Neue", style);
  }
#else
  (void)locale_is_chinese;
  face = manager.matchFamilyStyle("sans-serif", style);
#endif
  if (!face) {
    face = manager.matchFamilyStyle(nullptr, style);
  }
  return face;
}

}  // namespace

const std::vector<FaceEntry>& FontChain::pool_list() const {
  if (pool_pending) {
    pool_pending = false;
    const auto t0 = std::chrono::steady_clock::now();
    pool = build_pool(*pool_manager);
    pool_manager = nullptr;
    if (std::getenv("DG_FONT_TIMING") != nullptr) {
      const auto ms =
          std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0);
      std::fprintf(stderr, "dg: system font pool (lazy): %zu families, %.1f ms\n", pool.size(),
                   ms.count());
    }
  }
  return pool;
}

const sk_sp<SkFontMgr>& FontChain::system_manager() const {
  if (!system_tried) {
    system_tried = true;
    system = make_system_manager();
    if (system && on_system_created) {
      on_system_created(system);
    }
  }
  return system;
}

bool has_colour_glyphs(const SkTypeface& face) {
  return face.getTableSize(kCbdt) > 0 || face.getTableSize(kSbix) > 0 ||
         face.getTableSize(kColr) > 0;
}

bool language_matches(std::string_view rule, std::string_view tag) {
  if (rule.empty()) {
    return true;
  }
  if (tag.size() < rule.size()) {
    return false;
  }
  for (std::size_t i = 0; i < rule.size(); ++i) {
    if (lower(rule[i]) != lower(tag[i])) {
      return false;
    }
  }
  return tag.size() == rule.size() || tag[rule.size()] == '-';
}

bool prefers_colour_font(char32_t codepoint) {
  return codepoint >= 0x1F000 && codepoint <= 0x1FAFF;
}

FontCatalog::FontCatalog(std::shared_ptr<Impl> impl) : impl_(std::move(impl)) {}

Expected<FontCatalog, FontError> FontCatalog::system() {
  auto impl = std::make_shared<Impl>();
  impl->manager = make_system_manager();
  if (!impl->manager) {
    return Unexpected{FontError{"this platform has no system font manager"}};
  }
  impl->system_backed = true;
  impl->chain.system_tried = true;
  impl->chain.system = impl->manager;
  impl->chain.rules = default_fallback_rules();
  order_by_specificity(impl->chain.rules);
  // Enumerating every family costs ~180 ms: deferred to the first miss.
  impl->chain.pool_manager = impl->manager;
  impl->chain.pool_pending = true;
  Impl* raw = impl.get();
  impl->chain.on_system_created = [raw](const sk_sp<SkFontMgr>& system) {
    if (raw->paragraph_collection) {
      raw->paragraph_collection->setAssetFontManager(system);
    }
  };
  return FontCatalog{std::move(impl)};
}

Expected<FontCatalog, FontError> FontCatalog::scan(const std::string& directory) {
  if (directory.empty()) {
    return system();
  }
  auto impl = std::make_shared<Impl>();
  impl->manager = SkFontMgr_New_Custom_Directory(directory.c_str());
  if (!impl->manager) {
    return Unexpected{FontError{"no font manager could be built from " + directory}};
  }
  if (impl->manager->countFamilies() == 0) {
    return Unexpected{FontError{"no font families were found under " + directory}};
  }
  impl->chain.pool = build_pool(*impl->manager);
  impl->chain.rules = default_fallback_rules();
  order_by_specificity(impl->chain.rules);
  // Impl lives in a shared_ptr and is never copied, so the raw pointer the
  // callback holds cannot dangle while the chain (a member) can call it.
  Impl* raw = impl.get();
  impl->chain.on_system_created = [raw](const sk_sp<SkFontMgr>& system) {
    if (raw->paragraph_collection) {
      raw->paragraph_collection->setAssetFontManager(system);
    }
  };
  return FontCatalog{std::move(impl)};
}

Expected<FontId, FontError> FontCatalog::add(const std::string& family, bool bold) {
  const SkFontStyle style = bold ? SkFontStyle::Bold() : SkFontStyle::Normal();
  sk_sp<SkTypeface> typeface;
  if (is_system_default_name(family)) {
    if (impl_->system_backed) {
      typeface = match_system_default(*impl_->manager, style);
    } else if (!impl_->chain.pool_list().empty()) {
      typeface = impl_->manager->matchFamilyStyle(impl_->chain.pool_list().front().family.c_str(), style);
    }
    if (!typeface && impl_->chain.system_enabled) {
      if (const sk_sp<SkFontMgr>& system = impl_->chain.system_manager()) {
        typeface = match_system_default(*system, style);
      }
    }
  } else {
    typeface = impl_->manager->matchFamilyStyle(family.c_str(), style);
    if (typeface && impl_->system_backed) {
      // fontconfig/DirectWrite answer an unknown name with a substitute.
      SkString got;
      typeface->getFamilyName(&got);
      if (!iequals(got.c_str(), family)) {
        typeface = nullptr;
      }
    }
  }
  if (!typeface) {
    return Unexpected{FontError{"no font family named '" + family + "'; this machine offers " +
                                available_families()}};
  }

  // The table is append-only and the ids are one-based, so the id of the entry
  // about to be pushed is the size before the push plus one. Zero stays
  // reserved for "no font".
  impl_->typefaces.push_back(std::move(typeface));
  return FontId{static_cast<std::uint16_t>(impl_->typefaces.size())};
}

void FontCatalog::set_system_fallback(bool enabled) {
  impl_->chain.system_enabled = enabled;
}

bool FontCatalog::system_fallback() const {
  return impl_->chain.system_enabled;
}

FontId FontCatalog::lookup_family(std::string_view families) const {
  Impl& impl = *impl_;
  while (!families.empty()) {
    const std::size_t comma = families.find(',');
    const std::string_view name = trim(families.substr(0, comma));
    families = comma == std::string_view::npos ? std::string_view{} : families.substr(comma + 1);
    if (name.empty()) {
      continue;
    }

    // Already added (by add(), or by an earlier lookup).
    for (std::size_t i = 0; i < impl.typefaces.size(); ++i) {
      SkString family;
      impl.typefaces[i]->getFamilyName(&family);
      if (iequals(family.c_str(), name)) {
        return FontId{static_cast<std::uint16_t>(i + 1)};
      }
    }
    if (impl.typefaces.size() >= 0xFFFFU) {
      return FontId{};
    }

    sk_sp<SkTypeface> found;
    // Pending (lazy) system pool: answer through the manager below instead.
    if (!impl.chain.pool_pending) {
      for (const FaceEntry& entry : impl.chain.pool) {
        if (iequals(entry.family, name)) {
          found = entry.face;
          break;
        }
      }
    }
    if (!found && impl.chain.system_enabled) {
      const std::string owned{name};
      const sk_sp<SkFontMgr>& system = impl.chain.system_manager();
      if (system) {
        sk_sp<SkTypeface> candidate = system->matchFamilyStyle(owned.c_str(), SkFontStyle::Normal());
        if (candidate) {
          SkString family;
          candidate->getFamilyName(&family);
          // fontconfig/DirectWrite may answer an unknown name with a
          // substitute; only an actual match counts as "found".
          if (iequals(family.c_str(), name)) {
            found = std::move(candidate);
          }
        }
      }
    }
    if (found) {
      impl.typefaces.push_back(std::move(found));
      return FontId{static_cast<std::uint16_t>(impl.typefaces.size())};
    }
  }
  return FontId{};
}

std::size_t FontCatalog::size() const {
  return impl_->typefaces.size();
}

bool FontCatalog::holds(FontId id) const {
  return id.is_valid() && id.value <= impl_->typefaces.size();
}

std::string FontCatalog::family_name(FontId id) const {
  sk_sp<SkTypeface> face = FontAccess::typeface(*this, id);
  if (!face) {
    return {};
  }
  SkString name;
  face->getFamilyName(&name);
  return std::string{name.c_str()};
}

std::string FontCatalog::available_families() const {
  std::string names;
  for (const FaceEntry& entry : impl_->chain.pool_list()) {
    if (!names.empty()) {
      names += ", ";
    }
    names += entry.family;
  }
  return names;
}

void FontCatalog::set_fallback_rules(std::vector<FontFallbackRule> rules) {
  impl_->chain.rules = std::move(rules);
  order_by_specificity(impl_->chain.rules);
}

std::vector<std::string> FontCatalog::fallback_families() const {
  std::vector<std::string> names;
  names.reserve(impl_->chain.pool_list().size());
  for (const FaceEntry& entry : impl_->chain.pool_list()) {
    names.push_back(entry.family);
  }
  return names;
}

// The shipped chain (design.md section 5.13.5).
//
// It is a TABLE, not an algorithm, and that is the point: per-language font
// preference cannot be derived from the fonts themselves. Measured on this
// machine - every CJK font present declares ALL FIVE CJK codepages in its OS/2
// ulCodePageRange (932 Japanese, 936 simplified, 949 and 1361 Korean, 950
// traditional), so the font's own metadata cannot tell Japanese from Chinese.
// fontconfig does not derive it either; it reads /etc/fonts. The choice is
// therefore between a table this repository owns and a table the host owns,
// and only the first has an answer that is the same on two machines.
//
// Families this machine does not have are skipped, so one table names the
// right font on Linux, Windows and macOS without any conditional compilation.
std::vector<FontFallbackRule> FontCatalog::default_fallback_rules() {
  // Kept as named locals so the shared tails are visible rather than
  // accidentally divergent copies.
  const std::vector<std::string> hans = {
      "Noto Sans CJK SC",  "Source Han Sans SC",  "Noto Sans SC",
      "PingFang SC",       "Microsoft YaHei",     "SimSun",
      "WenQuanYi Zen Hei", "WenQuanYi Micro Hei", "Droid Sans Fallback"};
  const std::vector<std::string> hant = {
      "Noto Sans CJK TC",  "Source Han Sans TC",  "Noto Sans TC",
      "PingFang TC",       "Microsoft JhengHei",  "PMingLiU",
      "WenQuanYi Zen Hei", "WenQuanYi Micro Hei", "Droid Sans Fallback"};
  const std::vector<std::string> japanese = {
      "Noto Sans CJK JP", "Source Han Sans JP", "Noto Sans JP", "Hiragino Sans", "Yu Gothic",
      "Meiryo", "IPAGothic", "TakaoPGothic", "Droid Sans Japanese",
      // Last, and knowingly wrong: a Chinese face draws Japanese Han with
      // Chinese glyph shapes. It is still preferred over a tofu box, and this
      // says so out loud rather than letting a reader
      // believe the ja chain succeeded.
      "WenQuanYi Zen Hei", "Droid Sans Fallback"};
  const std::vector<std::string> korean = {
      "Noto Sans CJK KR",   "Source Han Sans K", "Noto Sans KR", "Apple SD Gothic Neo",
      "Malgun Gothic",      "NanumGothic",       "UnDotum",      "WenQuanYi Zen Hei",
      "Droid Sans Fallback"};

  return {
      {"zh-Hans", hans},
      {"zh-CN", hans},
      {"zh-SG", hans},
      {"zh-Hant", hant},
      {"zh-TW", hant},
      {"zh-HK", hant},
      {"zh", hans},
      {"ja", japanese},
      {"ko", korean},
      // The generic chain. Latin first because most text is Latin and the
      // first face that covers a codepoint wins, then the broad-coverage
      // families, then CJK, then colour emoji.
      {"",
       {"Noto Sans", "DejaVu Sans", "Ubuntu Sans", "Noto Sans Symbols 2", "Noto Sans Symbols",
        "Noto Sans CJK SC", "WenQuanYi Zen Hei", "Droid Sans Fallback", "Noto Color Emoji",
        "Segoe UI Emoji", "Apple Color Emoji"}},
  };
}

sk_sp<SkTypeface> FontAccess::typeface(const FontCatalog& catalog, FontId id) {
  if (!catalog.holds(id)) {
    return nullptr;
  }
  return catalog.impl_->typefaces[id.value - 1];
}

FontId FontAccess::effective_font(const FontCatalog& catalog, const TextStyle& text) {
  if (!text.family.empty()) {
    const FontId id = catalog.lookup_family(text.family);
    if (id.is_valid()) {
      return id;
    }
  }
  return text.font;
}

sk_sp<SkTypeface> FontAccess::styled(const FontCatalog& catalog, const sk_sp<SkTypeface>& base,
                                     int weight) {
  weight = std::clamp(weight, 100, 900);
  if (!base || weight == 400) {
    return base;
  }
  SkString family;
  base->getFamilyName(&family);
  FontCatalog::Impl& impl = *catalog.impl_;
  const auto key = std::make_pair(std::string{family.c_str()}, weight);
  const auto cached = impl.styled.find(key);
  if (cached != impl.styled.end()) {
    return cached->second ? cached->second : base;
  }

  const SkFontStyle style{weight, SkFontStyle::kNormal_Width, SkFontStyle::kUpright_Slant};
  sk_sp<SkTypeface> face = impl.manager->matchFamilyStyle(family.c_str(), style);
  if (!face && impl.chain.system_enabled) {
    if (const sk_sp<SkFontMgr>& system = impl.chain.system_manager()) {
      face = system->matchFamilyStyle(family.c_str(), style);
    }
  }
  if (face) {
    SkString got;
    face->getFamilyName(&got);
    if (!iequals(got.c_str(), family.c_str())) {
      face = nullptr;
    }
  }
  impl.styled.emplace(key, face);
  return face ? face : base;
}

sk_sp<SkFontMgr> FontAccess::font_manager(const FontCatalog& catalog) {
  return catalog.impl_->manager;
}

sk_sp<skia::textlayout::FontCollection> FontAccess::paragraph_collection(
    const FontCatalog& catalog) {
  sk_sp<skia::textlayout::FontCollection>& collection = catalog.impl_->paragraph_collection;
  if (collection) {
    return collection;
  }
  collection = sk_make_sp<skia::textlayout::FontCollection>();
  // ASSET, not "default": FontCollection only consults its "default" manager
  // for automatic fallback search (defaultFallback()/defaultEmojiFallback()),
  // never for an explicit family-name lookup - findTypefaces() walks asset,
  // dynamic and test managers instead. Every paragraph run names an explicit
  // family (paragraph_runs.h), so this is the manager that has to be
  // registered here, not the other one.
  // FontCollection asks its dynamic manager, then its asset manager. The
  // scanned directory goes first so a family both have resolves to the
  // directory's face; the system manager (when something already created it,
  // else attached later by FontChain::on_system_created) comes second.
  collection->setDynamicFontManager(catalog.impl_->manager);
  collection->setAssetFontManager(catalog.impl_->chain.system);

  // No FontCollection-driven fallback search: every run already names its
  // own family, resolved by FontCatalog::resolve() the same way the plain
  // SkFont paint path resolves it (paragraph_runs.h). Leaving fallback
  // enabled would ask this project's SkFontMgr for
  // matchFamilyStyleCharacter(), which this project already measured as
  // always null here - so it would find nothing SkParagraph's own search
  // could not, and would cost a search on every run for it.
  collection->disableFontFallback();
  return collection;
}

}  // namespace dg
