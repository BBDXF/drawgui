// CSS-like style layer (doc/design/redesign.md section 4).
//
// NOT a new storage: a stylesheet resolves selectors / states / specificity /
// inheritance and writes the computed values into the EXISTING DG_PROP_* store
// through Host::write(). Props a node had written itself (inline style) are
// never touched. The engine is host-agnostic (tree access via Host) so it can
// be benchmarked without a window.
//
// Incremental restyle: a state / class change queues just that node (plus its
// descendants only when the sheet has combinator rules); flush() restyles the
// queue. Rules live in buckets keyed by the subject's id / first class / type,
// so a node only tests the rules that can possibly match it.

#pragma once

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

enum State : std::uint8_t {
  kHover = 1,
  kActive = 2,
  kFocus = 4,
  kChecked = 8,
  kSelected = 16,
  kDisabled = 32,
};

// Non-scalar payloads (shadow / font family).
struct Extra {
  ShadowStyle shadow;
  bool shadow_none = false;
  std::string text;
};

struct Decl {
  enum class Kind : std::uint8_t { kValue, kTokenColor, kTokenInt, kShadow, kText };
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
  virtual void write(NodeId id, const Resolved& value) = 0;
};

struct Stats {
  std::uint64_t restyled = 0;      // restyle_node() calls
  std::uint64_t rules_tested = 0;  // candidate rules whose selector was checked
  std::uint64_t writes = 0;        // prop writes that actually changed
};

class Engine {
 public:
  explicit Engine(Host* host) : host_(host) {}

  // Appends the rules of `css` (source order continues across calls). Returns
  // false and fills `error` on a syntax error; rules parsed before it stay.
  bool load(std::string_view css, std::string* error = nullptr);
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
  [[nodiscard]] std::uint8_t state_of(NodeId id) const;
  // The node wrote `prop` itself: the stylesheet leaves it alone from now on.
  void mark_inline(NodeId id, std::uint16_t prop);
  // A node's own disabled flag (or an ancestor's) changed.
  void invalidate_subtree(NodeId id);
  void invalidate(NodeId id);

  [[nodiscard]] bool pending() const { return !dirty_.empty(); }
  void flush();
  // Theme switch / new sheet: everything under `root`, parents first.
  void restyle_all(NodeId root);

  [[nodiscard]] Stats stats() const { return stats_; }
  void reset_stats() { stats_ = Stats{}; }
  // The computed value of `prop` last written/derived for `id`.
  [[nodiscard]] std::optional<Resolved> computed(NodeId id, std::uint16_t prop) const;

 private:
  struct Compound {
    std::uint32_t type = 0;
    std::uint32_t name = 0;
    std::vector<std::uint32_t> classes;
    std::uint8_t states = 0;
  };
  struct Rule {
    std::vector<Compound> parts;
    std::vector<std::uint8_t> comb;  // comb[i] joins parts[i] and parts[i+1]; 1 = child
    std::uint32_t spec = 0;
    std::uint32_t order = 0;
    std::vector<Decl> decls;
  };
  struct NodeInfo {
    NodeId id{};
    bool used = false;
    bool queued = false;
    std::uint32_t type = 0;
    std::uint32_t name = 0;
    std::uint8_t state = 0;
    std::vector<std::uint32_t> classes;
    std::vector<std::uint16_t> inline_props;
    std::vector<Resolved> applied;  // sorted by prop
  };

  std::uint32_t intern(std::string_view s);
  [[nodiscard]] std::optional<std::uint32_t> find_interned(std::string_view s) const;
  NodeInfo& info(NodeId id);
  [[nodiscard]] const NodeInfo* find(NodeId id) const;
  void queue(NodeInfo& n, NodeId id);
  void restyle_node(NodeId id);
  void restyle_tree(NodeId id);
  bool parse_rule_block(std::string_view selectors, std::string_view body, std::string* error);
  bool parse_selector(std::string_view text, Rule& rule);
  void add_rule(Rule&& rule);
  [[nodiscard]] bool match_compound(const Compound& c, NodeId id, std::uint8_t state) const;
  [[nodiscard]] bool match_from(const Rule& r, std::size_t idx, NodeId id, std::uint8_t state);
  [[nodiscard]] std::optional<Resolved> resolve(const Decl& d) const;

  Host* host_;
  std::vector<Rule> rules_;
  std::unordered_map<std::string, std::uint32_t> interned_;
  std::unordered_map<std::uint32_t, std::vector<std::uint32_t>> by_name_;
  std::unordered_map<std::uint32_t, std::vector<std::uint32_t>> by_class_;
  std::unordered_map<std::uint32_t, std::vector<std::uint32_t>> by_type_;
  std::vector<std::uint32_t> universal_;
  bool has_combinators_ = false;
  bool uses_disabled_ = false;
  bool bulk_ = false;
  std::vector<NodeInfo> infos_;
  std::vector<NodeId> dirty_;
  Stats stats_;
};

// CSS property name -> declarations (shorthands expand). False: unknown /
// malformed. Exposed for tests.
bool parse_declaration(std::string_view name, std::string_view value, std::vector<Decl>& out);

}  // namespace dg::style
