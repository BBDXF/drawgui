#include "drawgui/render/font_catalog.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstddef>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "include/core/SkData.h"
#include "include/core/SkFontMgr.h"
#include "include/core/SkFontStyle.h"
#include "include/core/SkString.h"
#include "include/core/SkTypeface.h"
#include "include/ports/SkFontMgr_directory.h"
#if defined(_WIN32)
#include <filesystem>
#include <fstream>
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

std::string lower_copy(std::string_view text) {
  std::string out(text);
  for (char& c : out) {
    c = lower(c);
  }
  return out;
}

// The script the user's locale needs from a UI font: "zh-Hans", "zh-Hant",
// "ja", "ko", or "" (Latin/other: nothing beyond the platform default).
std::string locale_script(std::string locale) {
  for (char& c : locale) {
    c = c == '_' ? '-' : lower(c);
  }
  const std::size_t dot = locale.find_first_of(".@");
  if (dot != std::string::npos) {
    locale.erase(dot);
  }
  if (locale.rfind("zh", 0) == 0) {
    const bool traditional = locale.find("hant") != std::string::npos ||
                             locale.find("-tw") != std::string::npos ||
                             locale.find("-hk") != std::string::npos ||
                             locale.find("-mo") != std::string::npos;
    return traditional ? "zh-Hant" : "zh-Hans";
  }
  if (locale.rfind("ja", 0) == 0) {
    return "ja";
  }
  if (locale.rfind("ko", 0) == 0) {
    return "ko";
  }
  return {};
}

// Windows: the user locale; elsewhere the usual locale variables.
std::string current_locale_script() {
#if defined(_WIN32)
  wchar_t name[LOCALE_NAME_MAX_LENGTH] = {};
  if (GetUserDefaultLocaleName(name, LOCALE_NAME_MAX_LENGTH) > 0) {
    std::string narrow;
    for (const wchar_t* c = name; *c != L'\0'; ++c) {
      narrow.push_back(*c < 128 ? static_cast<char>(*c) : '?');
    }
    return locale_script(narrow);
  }
  return {};
#else
  for (const char* var : {"LC_ALL", "LC_MESSAGES", "LANG"}) {
    const char* value = std::getenv(var);
    if (value != nullptr && *value != '\0') {
      return locale_script(value);
    }
  }
  return {};
#endif
}

// One sample character of the script: a face that lacks it cannot be the
// single family for that user's text.
char32_t script_probe(const std::string& script) {
  if (script == "ja") {
    return 0x3042;  // hiragana A
  }
  if (script == "ko") {
    return 0xD55C;  // hangul HAN
  }
  return 0x4E2D;  // han ZHONG
}

bool covers(const SkTypeface& face, char32_t cp) {
  return face.unicharToGlyph(static_cast<SkUnichar>(cp)) != 0;
}

// A face whose family name IS `family` (case-insensitive): fontconfig and
// DirectWrite answer an unknown name with some substitute, which here is a
// miss.
sk_sp<SkTypeface> match_exact(const SkFontMgr& manager, const std::string& family,
                              SkFontStyle style) {
  sk_sp<SkTypeface> face = manager.matchFamilyStyle(family.c_str(), style);
  if (face) {
    SkString got;
    face->getFamilyName(&got);
    if (!iequals(got.c_str(), family)) {
      return nullptr;
    }
  }
  return face;
}

// The platform's UI families for a script, best first. These are the
// families the OS itself uses for UI in that language, so Latin and Han come
// from ONE family - the point of the policy.
std::vector<std::string> platform_ui_families(const std::string& script) {
#if defined(_WIN32)
  if (script == "zh-Hans") {
    return {"Microsoft YaHei UI", "Microsoft YaHei"};
  }
  if (script == "zh-Hant") {
    return {"Microsoft JhengHei UI", "Microsoft JhengHei"};
  }
  if (script == "ja") {
    return {"Yu Gothic UI", "Meiryo UI", "Meiryo"};
  }
  if (script == "ko") {
    return {"Malgun Gothic"};
  }
  return {"Segoe UI"};
#elif defined(__APPLE__)
  if (script == "zh-Hans") {
    return {"PingFang SC"};
  }
  if (script == "zh-Hant") {
    return {"PingFang TC"};
  }
  if (script == "ja") {
    return {"Hiragino Sans"};
  }
  if (script == "ko") {
    return {"Apple SD Gothic Neo"};
  }
  return {".AppleSystemUIFont", "Helvetica Neue"};
#else
  (void)script;
  return {};  // fontconfig's "sans-serif" below already follows the locale
#endif
}

// The OS's default UI face ("system-ui"):
//  1. the platform UI family for the user's locale script (Windows zh:
//     Microsoft YaHei UI, ja: Yu Gothic UI, ko: Malgun Gothic ...; macOS:
//     PingFang / Hiragino / Apple SD Gothic Neo; otherwise Segoe UI /
//     the San Francisco system font);
//  2. else the generic default (fontconfig "sans-serif", which honours the
//     locale);
//  3. when the user's script is CJK and that face lacks it, the first family
//     of the fallback table for that script that exists and covers it, so the
//     primary face and the Han glyphs are ONE family rather than a Latin face
//     plus per-character Han fallback.
// A Latin-locale user keeps the platform Latin UI font; any CJK text then
// falls back per character (see doc/guide/text.md).
sk_sp<SkTypeface> match_system_default(const SkFontMgr& manager, SkFontStyle style) {
  const std::string script = current_locale_script();
  const char32_t probe = script_probe(script);
  sk_sp<SkTypeface> first;
  for (const std::string& family : platform_ui_families(script)) {
    sk_sp<SkTypeface> face = match_exact(manager, family, style);
    if (!face) {
      continue;
    }
    if (script.empty() || covers(*face, probe)) {
      return face;
    }
    if (!first) {
      first = std::move(face);
    }
  }
  if (!first) {
    first = manager.matchFamilyStyle("sans-serif", style);
  }
  if (!first) {
    first = manager.matchFamilyStyle(nullptr, style);
  }
  if (first && !script.empty() && !covers(*first, probe)) {
    for (const FontFallbackRule& rule : FontCatalog::default_fallback_rules()) {
      if (rule.language != script && !(script == "zh-Hans" && rule.language == "zh")) {
        continue;
      }
      for (const std::string& family : rule.families) {
        sk_sp<SkTypeface> face = match_exact(manager, family, style);
        if (face && covers(*face, probe)) {
          return face;
        }
      }
      break;
    }
  }
  return first;
}

// "monospace": the platform monospace UI family, first that exists.
sk_sp<SkTypeface> match_monospace(const SkFontMgr& manager, SkFontStyle style) {
  for (const char* family : {"Cascadia Mono", "Consolas", "Menlo", "SF Mono", "DejaVu Sans Mono",
                             "Liberation Mono", "Noto Sans Mono", "Courier New"}) {
    if (sk_sp<SkTypeface> face = match_exact(manager, family, style)) {
      return face;
    }
  }
  return manager.matchFamilyStyle("monospace", style);
}

// Process-wide one-time diagnostics (see FontCatalog::warn_missing_family).
std::mutex& warn_mutex() {
  static std::mutex m;
  return m;
}
std::set<std::string>& warned_names() {
  static std::set<std::string> s;
  return s;
}
std::vector<std::string>& warning_lines() {
  static std::vector<std::string> v;
  return v;
}
bool& warn_to_stderr() {
  static bool enabled = []() {
    const char* v = std::getenv("DG_FONT_WARN");
    return v == nullptr || std::string_view{v} != "0";
  }();
  return enabled;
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
      raw->paragraph_collection->setTestFontManager(system);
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
      raw->paragraph_collection->setTestFontManager(system);
    }
  };
  return FontCatalog{std::move(impl)};
}

sk_sp<SkTypeface> FontAccess::default_face(const FontCatalog& catalog, const SkFontStyle& style) {
  FontCatalog::Impl& impl = *catalog.impl_;
  sk_sp<SkTypeface> typeface;
  if (impl.system_backed) {
    typeface = match_system_default(*impl.manager, style);
  } else if (!impl.chain.pool_list().empty()) {
    // Deterministic (directory) mode: the directory's first family.
    typeface = impl.manager->matchFamilyStyle(impl.chain.pool_list().front().family.c_str(), style);
  }
  if (!typeface && impl.chain.system_enabled) {
    if (const sk_sp<SkFontMgr>& system = impl.chain.system_manager()) {
      typeface = match_system_default(*system, style);
    }
  }
  return typeface;
}

std::string FontCatalog::register_user_face(const void* bytes, std::size_t size,
                                            const std::string& alias, std::string* error) const {
  Impl& impl = *impl_;
  sk_sp<SkData> data = SkData::MakeWithCopy(bytes, size);
  sk_sp<SkTypeface> face = impl.manager->makeFromData(data);
  if (!face && impl.chain.system_enabled) {
    if (const sk_sp<SkFontMgr>& system = impl.chain.system_manager()) {
      face = system->makeFromData(data);
    }
  }
  if (!face) {
    if (error != nullptr) {
      *error = "not a usable font file (expected TrueType / OpenType / TTC)";
    }
    return {};
  }
  SkString own;
  face->getFamilyName(&own);
  const std::string name = alias.empty() ? std::string{own.c_str()} : alias;
  impl.user_fonts->registerTypeface(face, SkString{name.c_str()});
  if (name != own.c_str()) {
    // Paragraph runs name the face by its own family, so it must resolve too.
    impl.user_fonts->registerTypeface(face, own);
  }
  const std::string key = lower_copy(name);
  impl.user_alias[key] = name;
  impl.alias_of[face->uniqueID()] = name;
  impl.missing.erase(key);
  impl.styled.clear();
  if (impl.paragraph_collection) {
    impl.paragraph_collection->clearCaches();
  }
  return name;
}

void FontCatalog::load_platform_user_fonts() const {
#if defined(_WIN32)
  Impl& impl = *impl_;
  if (impl.user_dir_loaded || !impl.system_backed) {
    return;
  }
  impl.user_dir_loaded = true;
  wchar_t base[MAX_PATH] = {};
  const DWORD n = GetEnvironmentVariableW(L"LOCALAPPDATA", base, MAX_PATH);
  if (n == 0 || n >= MAX_PATH) {
    return;
  }
  std::error_code ec;
  const std::filesystem::path dir =
      std::filesystem::path(base) / L"Microsoft" / L"Windows" / L"Fonts";
  for (std::filesystem::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
    std::wstring ext = it->path().extension().wstring();
    for (wchar_t& c : ext) {
      c = static_cast<wchar_t>(towlower(c));
    }
    if (ext != L".ttf" && ext != L".otf" && ext != L".ttc") {
      continue;
    }
    std::ifstream in(it->path(), std::ios::binary);
    const std::vector<char> bytes((std::istreambuf_iterator<char>(in)),
                                  std::istreambuf_iterator<char>());
    if (!bytes.empty()) {
      std::string ignored;
      (void)register_user_face(bytes.data(), bytes.size(), std::string{}, &ignored);
    }
  }
#endif
}

Expected<FontId, FontError> FontCatalog::add_memory(const void* bytes, std::size_t size,
                                                    const std::string& alias) {
  if (bytes == nullptr || size == 0) {
    return Unexpected{FontError{"no font bytes"}};
  }
  std::string error;
  const std::string name = register_user_face(bytes, size, alias, &error);
  if (name.empty()) {
    return Unexpected{FontError{error}};
  }
  if (impl_->typefaces.size() >= 0xFFFFU) {
    return Unexpected{FontError{"too many fonts registered"}};
  }
  const sk_sp<SkTypeface> face =
      impl_->user_fonts->matchFamilyStyle(name.c_str(), SkFontStyle::Normal());
  impl_->typefaces.push_back(face);
  const auto id = static_cast<std::uint16_t>(impl_->typefaces.size());
  impl_->by_name.emplace(lower_copy(name), id);  // a second file under one alias keeps the first id
  return FontId{id};
}

void FontCatalog::warn_missing_family(std::string_view family, std::string_view used) {
  const std::lock_guard<std::mutex> lock(warn_mutex());
  if (!warned_names().insert(std::string{family}).second) {
    return;
  }
  std::string line = "drawgui: font family \"" + std::string{family} + "\" not found";
  if (!used.empty()) {
    line += "; using \"" + std::string{used} + "\"";
  }
  if (warn_to_stderr()) {
    std::fprintf(stderr, "%s\n", line.c_str());
  }
  if (warning_lines().size() < 100) {
    warning_lines().push_back(std::move(line));
  }
}

std::string FontCatalog::warnings() {
  const std::lock_guard<std::mutex> lock(warn_mutex());
  std::string out;
  for (const std::string& line : warning_lines()) {
    out += line;
    out += '\n';
  }
  return out;
}

void FontCatalog::set_warnings_to_stderr(bool enabled) {
  const std::lock_guard<std::mutex> lock(warn_mutex());
  warn_to_stderr() = enabled;
}

Expected<FontId, FontError> FontCatalog::add(const std::string& family, bool bold) {
  const SkFontStyle style = bold ? SkFontStyle::Bold() : SkFontStyle::Normal();
  sk_sp<SkTypeface> typeface;
  if (is_system_default_name(family)) {
    typeface = FontAccess::default_face(*this, style);
  } else {
    const auto alias = impl_->user_alias.find(lower_copy(family));
    if (alias != impl_->user_alias.end()) {
      typeface = impl_->user_fonts->matchFamilyStyle(alias->second.c_str(), style);
    }
    if (!typeface) {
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
    if (!typeface && impl_->system_backed) {
      load_platform_user_fonts();
      const auto again = impl_->user_alias.find(lower_copy(family));
      if (again != impl_->user_alias.end()) {
        typeface = impl_->user_fonts->matchFamilyStyle(again->second.c_str(), style);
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
    const std::string key = lower_copy(name);

    // Already resolved (by add(), or by an earlier lookup).
    if (const auto known = impl.by_name.find(key); known != impl.by_name.end()) {
      return FontId{known->second};
    }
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
    if (impl.missing.count(key) != 0) {
      continue;  // asked before and nothing answered; add_memory() clears this
    }

    sk_sp<SkTypeface> found;
    // App-supplied fonts first: they override a system family of that name.
    if (const auto alias = impl.user_alias.find(key); alias != impl.user_alias.end()) {
      found = impl.user_fonts->matchFamilyStyle(alias->second.c_str(), SkFontStyle::Normal());
    }
    if (!found && is_system_default_name(name)) {
      found = FontAccess::default_face(*this, SkFontStyle::Normal());
    }
    if (!found && iequals(name, "monospace")) {
      found = match_monospace(*impl.manager, SkFontStyle::Normal());
      if (!found && impl.chain.system_enabled && impl.chain.system_manager()) {
        found = match_monospace(*impl.chain.system_manager(), SkFontStyle::Normal());
      }
    }
    // Pending (lazy) system pool: answer through the manager below instead.
    if (!found && !impl.chain.pool_pending) {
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
    if (!found && impl.system_backed) {
      load_platform_user_fonts();
      if (const auto alias = impl.user_alias.find(key); alias != impl.user_alias.end()) {
        found = impl.user_fonts->matchFamilyStyle(alias->second.c_str(), SkFontStyle::Normal());
      }
    }
    if (found) {
      impl.typefaces.push_back(std::move(found));
      const auto id = static_cast<std::uint16_t>(impl.typefaces.size());
      impl.by_name[key] = id;
      return FontId{id};
    }
    impl.missing.insert(key);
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
    // Nothing in the candidate list exists: say so once, then fall back to
    // the default font chain (text.font).
    FontCatalog::warn_missing_family(text.family, catalog.family_name(text.font));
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
  std::string family_key{family.c_str()};
  const auto aliased = impl.alias_of.find(base->uniqueID());
  if (aliased != impl.alias_of.end()) {
    family_key = aliased->second;  // an app font: ask the app-font provider for its styles
  }
  const auto key = std::make_pair(family_key, weight);
  const auto cached = impl.styled.find(key);
  if (cached != impl.styled.end()) {
    return cached->second ? cached->second : base;
  }

  const SkFontStyle style{weight, SkFontStyle::kNormal_Width, SkFontStyle::kUpright_Slant};
  sk_sp<SkTypeface> face;
  if (aliased != impl.alias_of.end()) {
    face = impl.user_fonts->matchFamilyStyle(family_key.c_str(), style);
    impl.styled.emplace(key, face);
    return face ? face : base;
  }
  face = impl.manager->matchFamilyStyle(family.c_str(), style);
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
  // App fonts first (they override), then the scanned directory / OS
  // manager, then the lazily created system manager (test slot).
  collection->setDynamicFontManager(catalog.impl_->user_fonts);
  collection->setAssetFontManager(catalog.impl_->manager);
  collection->setTestFontManager(catalog.impl_->chain.system);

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
