// CSS-like style layer (doc/design/redesign.md section 4).
//
// NOT a new storage: a stylesheet resolves selectors / states / specificity /
// inheritance and writes the computed values into the EXISTING DG_PROP_* store
// through Host::write(). Props a node had written itself (inline style) are
// never touched. The engine is host-agnostic (tree access via Host) so it can
// be benchmarked without a window.
//
// State model: every (node, prop) has sparse SLOTS (normal, hover, active,
// focus, checked, selected, disabled). Rule matching ignores the node's
// state: a trailing pseudo-class (`Button:hover`) only chooses the target
// slot, specificity / layer / order decide per slot, and an inline write beats
// the sheet in its slot. A state change just re-picks a slot per prop
// (priority disabled > active > hover > focus > focus-visible > selected > checked > normal,
// unset falls back to normal) - no rule matching. Only a class / name / sheet
// / theme change re-matches (queue + flush); descendants only when the sheet
// has combinator rules. Layout props that differ between slots relayout
// through the ordinary prop write (Host::write -> dg::set_prop), nothing
// special. Rules live in buckets keyed by id / first class / type.

#pragma once

#include <functional>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "drawgui/graphics/types.h"
#include "drawgui/props/node_props.h"
#include "drawgui/render/node_id.h"
#include "drawgui/render/render_tree.h"

namespace dg::style {

// Pseudo property carrying a node's `transition` declaration: a kText Resolved
// whose text is `prop:ms:curve;...` (empty = none). Sorts after every real
// prop, so on a node's first apply the values land before the declaration
// (no transition from the initial value) and later changes animate.
constexpr std::uint16_t kTransitionProp = 127;  // below the engine's 128 prop cells, above every DG_PROP_*

enum State : std::uint8_t {
  kHover = 1,
  kActive = 2,
  kFocus = 4,
  kChecked = 8,
  kSelected = 16,
  kDisabled = 32,
  kFocusVisible = 64,  // focus NOT gained by a pointer press (keyboard / programmatic)
  kFocusWithin = 128,  // the node or a descendant has focus (maintained only when a rule uses it)
};

// Non-scalar payloads (shadow / font family).
struct Extra {
  LinearGradientStyle gradient;
  bool gradient_none = false;
  std::vector<std::uint16_t> stop_tokens;  // per gradient stop: theme colour token, 0 = literal colour
  ShadowStyle shadow;
  bool shadow_none = false;
  std::string text;
};

// Cascade layers, low -> high (a higher layer wins regardless of specificity
// or load order; within a layer specificity then source order).
enum Layer : std::uint8_t { kLayerDefault = 0, kLayerTheme = 1, kLayerApp = 2 };

// Value slots (fixed internal enum; ABI DG_STATE_* mirrors the order).
enum Slot : std::uint8_t {
  kSlotNormal = 0,
  kSlotHover,
  kSlotActive,
  kSlotFocus,
  kSlotChecked,
  kSlotSelected,
  kSlotDisabled,
  kSlotFocusVisible,  // :focus-visible; priority sits just below :focus
  kSlotFocusWithin,   // :focus-within; just below :focus-visible
  kSlotCount
};

struct Decl {
  enum class Kind : std::uint8_t { kValue, kTokenColor, kTokenInt, kShadow, kText, kCurrentColor, kGradient, kTokenText };
  std::uint16_t prop = 0;
  Kind kind = Kind::kValue;
  PropValue value = PropValue::number(0.0F);
  std::uint16_t token = 0;
  std::shared_ptr<const Extra> extra;
};

// A resolved (token-free) value as written to / remembered on a node.
struct Resolved {
  std::uint16_t prop = 0;
  Decl::Kind kind = Decl::Kind::kValue;  // kValue, kShadow or kText
  PropValue value = PropValue::number(0.0F);
  std::shared_ptr<const Extra> extra;
  [[nodiscard]] bool same(const Resolved& o) const;
};

class Host {
 public:
  virtual ~Host() = default;
  [[nodiscard]] virtual NodeId parent(NodeId id) const = 0;  // root: itself
  [[nodiscard]] virtual std::vector<NodeId> children(NodeId id) const = 0;
  [[nodiscard]] virtual bool alive(NodeId id) const = 0;
  [[nodiscard]] virtual bool disabled(NodeId id) const = 0;
  [[nodiscard]] virtual std::optional<Color> token_color(std::uint16_t token) const = 0;
  [[nodiscard]] virtual std::optional<int> token_int(std::uint16_t token) const = 0;
  // A text token (font.family ...), for `font-family: var(--font-family)`.
  [[nodiscard]] virtual std::optional<std::string> token_text(std::uint16_t /*token*/) const {
    return std::nullopt;
  }
  virtual void write(NodeId id, const Resolved& value) = 0;
  // A node that tracks its own :hover/:active/:focus (pressable / draggable /
  // focusable control). A lazy row's state is not pushed into it or below it.
  [[nodiscard]] virtual bool owns_state(NodeId /*id*/) const { return false; }
};

struct Stats {
  std::uint64_t restyled = 0;      // restyle_node() calls (rule matching)
  std::uint64_t repicked = 0;      // slot re-picks without matching (state changes)
  std::uint64_t rules_tested = 0;  // candidate rules whose selector was checked
  std::uint64_t writes = 0;        // prop writes that actually changed
};

class Engine {
 public:
  explicit Engine(Host* host) : host_(host) {}

  // Appends the rules of `css` (source order continues across calls). Returns
  // false and fills `error` on a syntax error; rules parsed before it stay.
  bool load(std::string_view css, std::string* error = nullptr, Layer layer = kLayerApp,
            std::string_view sheet_name = {});
  // Receives one message per dropped declaration/selector ("sheet:line: reason").
  // Default handler writes to stderr.
  using WarnFn = std::function<void(const std::string&)>;
  void set_warning_handler(WarnFn fn) { warn_ = std::move(fn); has_warn_ = true; }
  void clear_rules();
  [[nodiscard]] std::size_t rule_count() const { return rules_.size(); }

  // Node identity for selectors. `type` is the "Button"/"Box" name.
  void register_node(NodeId id, std::string_view type);
  void set_classes(NodeId id, std::string_view space_separated);
  void add_class(NodeId id, std::string_view cls);
  void remove_class(NodeId id, std::string_view cls);
  void set_name(NodeId id, std::string_view name);
  [[nodiscard]] std::string classes_of(NodeId id) const;

  void set_state(NodeId id, std::uint8_t bit, bool on);
  // set_state() on `id` and every registered descendant (a lazy row's state
  // reaches its cells: `.cell:selected`).
  void set_state_deep(NodeId id, std::uint8_t bit, bool on);
  [[nodiscard]] std::uint8_t state_of(NodeId id) const;
  // The node wrote `prop` itself in a way the engine cannot replay (token
  // binding, text, shadow): the engine leaves it alone from now on.
  void mark_inline(NodeId id, std::uint16_t prop);
  // Inline value of `prop` in `slot` (beats the sheet in that slot). `written`:
  // the caller already stored it (normal-slot set_prop) so it is not rewritten
  // when it is the picked value. Only visual props (see inline_eligible).
  void set_inline(NodeId id, Slot slot, const Resolved& value, bool written);
  [[nodiscard]] static bool inline_eligible(std::uint16_t prop);
  // The PropType an eligible prop carries (for validating a slot write).
  [[nodiscard]] static PropType value_type(std::uint16_t prop);
  // A node's own disabled flag (or an ancestor's) changed.
  void invalidate_subtree(NodeId id, bool rematch = false);
  void invalidate(NodeId id);

  // Drops every rule of `layer` (rebuilds the buckets; callers then restyle_all).
  void clear_layer(Layer layer);

  [[nodiscard]] bool pending() const { return !dirty_.empty(); }
  void flush();
  // Theme switch / new sheet: everything under `root`, parents first.
  // rematch=false (theme switch): rules are not re-matched, only token values re-resolved.
  void restyle_all(NodeId root, bool rematch = true);

  [[nodiscard]] Stats stats() const { return stats_; }
  void reset_stats() { stats_ = Stats{}; }
  // The computed value of `prop` last written/derived for `id`.
  [[nodiscard]] std::optional<Resolved> computed(NodeId id, std::uint16_t prop) const;

 private:
  struct Compound {
    std::uint32_t type = 0;
    std::uint32_t name = 0;
    std::vector<std::uint32_t> classes;
    std::uint8_t state_bit = 0;  // ancestor-state pseudo (`.a:hover .b`); 0 on the subject compound
  };
  struct Rule {
    std::vector<Compound> parts;
    std::vector<std::uint8_t> comb;  // comb[i] joins parts[i] and parts[i+1]; 1 = child
    std::uint32_t spec = 0;
    std::uint32_t order = 0;
    std::uint8_t layer = kLayerApp;
    std::uint8_t slot = kSlotNormal;  // from the trailing pseudo-class
    std::vector<Decl> decls;
  };
  struct NodeInfo {
    NodeId id{};
    bool used = false;
    bool queued = false;
    bool matched = false;  // restyle_node() ran at least once (sheet is valid)
    bool rematch = false;  // queued for a full rule match (else just a slot re-pick)
    std::uint32_t type = 0;
    std::uint32_t name = 0;
    std::uint8_t state = 0;
    std::vector<std::uint32_t> classes;
    std::vector<std::uint16_t> inline_props;
    std::vector<Resolved> applied;  // sorted by prop
    struct Entry {
      std::uint16_t prop = 0;
      std::uint8_t slot = 0;
      std::uint64_t key = 0;  // sheet entries: layer/specificity/order
      const Decl* decl = nullptr;  // sheet entries resolve lazily (only the picked slot)
      Resolved value;
    };
    std::vector<Entry> sheet;  // matched rules, sorted by (prop, slot)
    std::vector<Entry> inl;    // inline values
    std::vector<Entry> slots;  // sheet + inline + derived (only when `merged`, else sheet is used)
    bool merged = false;
    std::uint16_t slot_mask = 0;  // non-normal slots present (bit = 1 << Slot)
  };

  std::uint32_t intern(std::string_view s);
  [[nodiscard]] std::optional<std::uint32_t> find_interned(std::string_view s) const;
  NodeInfo& info(NodeId id);
  [[nodiscard]] const NodeInfo* find(NodeId id) const;
  void queue(NodeInfo& n, NodeId id, bool rematch = true);
  void restyle_node(NodeId id);          // rule match, then apply()
  void merge(NodeInfo& n);                // sheet + inline + derived -> slots
  void apply(NodeId id, const Resolved* already = nullptr);  // pick slots, write changes
  void restyle_tree(NodeId id);
  bool parse_rule_block(std::string_view selectors, std::string_view body, std::string* error,
                        Layer layer, int line);
  void warn(int line, const std::string& msg);
  std::string sheet_name_;
  WarnFn warn_;
  bool has_warn_ = false;
  bool parse_selector(std::string_view text, Rule& rule);
  void add_rule(Rule&& rule);
  [[nodiscard]] bool match_compound(const Compound& c, NodeId id, bool with_state = true) const;
  [[nodiscard]] bool match_from(const Rule& r, std::size_t idx, NodeId id);
  [[nodiscard]] std::optional<Resolved> resolve(const Decl& d) const;

  Host* host_;
  std::vector<Rule> rules_;
  std::unordered_map<std::string, std::uint32_t> interned_;
  std::unordered_map<std::uint32_t, std::vector<std::uint32_t>> by_name_;
  std::unordered_map<std::uint32_t, std::vector<std::uint32_t>> by_class_;
  std::unordered_map<std::uint32_t, std::vector<std::uint32_t>> by_type_;
  std::vector<std::uint32_t> universal_;
  bool has_combinators_ = false;
  bool focus_within_used_ = false;  // some rule uses :focus-within: set_state keeps kFocusWithin on the ancestors
  std::uint8_t anc_state_mask_ = 0;          // state bits some rule tests on an ancestor part
  std::vector<std::uint32_t> anc_rules_;     // rules with an ancestor-state part (indices into rules_)
  bool bulk_ = false;
  std::vector<NodeInfo> infos_;
  std::vector<NodeId> dirty_;
  Stats stats_;
};

// CSS property name -> declarations (shorthands expand). False: unknown /
// malformed. Exposed for tests.
bool parse_declaration(std::string_view name, std::string_view value, std::vector<Decl>& out);

}  // namespace dg::style
