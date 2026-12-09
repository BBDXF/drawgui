// The state behind FontCatalog, shared by the table and the fallback chain.
//
// Two translation units need it: font_catalog.cpp owns the table and the pool,
// font_fallback.cpp owns the question "which face draws this codepoint". They
// were split because those are two different jobs, not because either is large.

#pragma once

#include <functional>
#include <map>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "drawgui/render/font_catalog.h"

#include "include/core/SkFontMgr.h"
#include "include/core/SkRefCnt.h"
#include "include/core/SkTypeface.h"
#include "modules/skparagraph/include/FontCollection.h"
#include "modules/skparagraph/include/TypefaceFontProvider.h"

#include <set>

namespace dg {

// One family's representative face.
//
// ONE face per family, not one per style, and that is a decision. Coverage is
// read from this face, and this face is what draws - so the index cannot
// disagree with the result. Choosing a weight-matched face at draw time would
// reintroduce that gap: DejaVu Sans regular has 6253 glyphs and DejaVu Sans
// Bold has 6196, so a family selected because the regular covered a codepoint
// can hand back a bold face that does not.
//
// The cost is stated rather than hidden: a bold run that falls through to the
// chain is drawn in the fallback family's representative weight, not in bold.
struct FaceEntry {
  std::string family;
  sk_sp<SkTypeface> face;

  // CBDT/CBLC, sbix or COLR present. Detected from the font's own tables
  // rather than from its name, so a machine whose colour emoji font is called
  // something else still works.
  bool colour_glyphs = false;
};

// Everything the fallback walk reads. A type of its own rather than four
// members of Impl, because Impl is private to FontCatalog and the walk lives in
// its own translation unit - and because "the chain" is a thing with its own
// invariants: the pool is sorted by family name, the rules by specificity.
struct FontChain {
  // mutable + lazy: for the OS font manager the pool is only enumerated on
  // the first miss (fallback walk, family listing); always go through
  // pool_list().
  mutable std::vector<FaceEntry> pool;
  mutable bool pool_pending = false;
  mutable sk_sp<SkFontMgr> pool_manager;
  mutable std::map<std::string, FaceEntry> named;  // per-name lookups while the pool is pending
  [[nodiscard]] const std::vector<FaceEntry>& pool_list() const;
  std::vector<FontFallbackRule> rules;

  // The system font manager (fontconfig / DirectWrite), the LAST resort for a
  // codepoint no directory family covers. Built on first use - initialising
  // fontconfig costs tens of milliseconds an app that never needs it should
  // not pay - hence mutable. `on_system_created` lets the catalog attach it to
  // the paragraph FontCollection, which resolves faces by family NAME and so
  // must be able to find the families this manager hands out.
  bool system_enabled = true;
  mutable bool system_tried = false;
  mutable sk_sp<SkFontMgr> system;
  std::function<void(const sk_sp<SkFontMgr>&)> on_system_created;
  struct SystemHit {
    sk_sp<SkTypeface> face;
    std::string family;
    std::uint16_t glyph = 0;
    bool colour = false;
  };
  mutable std::map<std::pair<char32_t, std::string>, SystemHit> system_cache;

  [[nodiscard]] const sk_sp<SkFontMgr>& system_manager() const;
};

struct FontCatalog::Impl {
  sk_sp<SkFontMgr> manager;
  // manager is the OS font manager (FontCatalog::system()), not a scanned directory.
  bool system_backed = false;

  // The families the caller named, one-based ids into this vector.
  std::vector<sk_sp<SkTypeface>> typefaces;

  FontChain chain;

  // Fonts the app supplied (ABI 0.45 add_memory): consulted BEFORE the
  // directory / system manager, so an app font overrides a system family. It
  // is also the paragraph collection's first manager.
  sk_sp<skia::textlayout::TypefaceFontProvider> user_fonts =
      sk_make_sp<skia::textlayout::TypefaceFontProvider>();
  std::map<std::string, std::string> user_alias;     // lower-case name -> registered alias
  std::map<std::uint32_t, std::string> alias_of;     // typeface unique id -> alias
  std::map<std::string, std::uint16_t> by_name;      // lower-case name -> id already handed out
  mutable std::set<std::string> missing;             // lower-case names that resolved to nothing
  bool user_dir_loaded = false;                      // Windows per-user font dir

  // SkParagraph's font collection over `manager`, built lazily by the first
  // wrapped paragraph and then reused by every later one
  // (detail::build_paragraph()) - building one per paragraph was the whole
  // of doc/limitations.md A1's old cost. `manager` never changes after
  // scan(), so nothing ever needs to invalidate it.
  sk_sp<skia::textlayout::FontCollection> paragraph_collection;

  // (family, weight) -> the face FontAccess::styled() found; null results are
  // cached too so a missing weight is asked of the managers once.
  std::map<std::pair<std::string, int>, sk_sp<SkTypeface>> styled;
};

// CBDT/CBLC, sbix or COLR present. Read off the font's own tables rather than
// its name, so a machine whose colour emoji font is called something else
// still works.
[[nodiscard]] bool has_colour_glyphs(const SkTypeface& face);

// True when a BCP 47 rule prefix applies to a tag, on subtag boundaries and
// case-insensitively. An empty rule matches everything.
[[nodiscard]] bool language_matches(std::string_view rule, std::string_view tag);

// The codepoints routed to a colour font BEFORE the family the caller named.
//
// design.md section 5.10.4 makes emoji a consumer of the fallback chain, and
// it has to jump the queue: DejaVu Sans carries a monochrome outline for
// U+1F600, so "the primary wins" would answer every emoji with a line-art face
// on a machine that has a colour one.
//
// The range is the plane-1 emoji blocks and nothing else. The BMP symbols that
// Unicode also gives an emoji presentation - U+2714, U+2B50 and their
// neighbours - are deliberately left to the ordinary chain: routing them to a
// colour font changes how existing symbol text renders, and doing it correctly
// needs the real Emoji_Presentation property table, which this project does
// not ship.
[[nodiscard]] bool prefers_colour_font(char32_t codepoint);

}  // namespace dg
