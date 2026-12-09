#include "drawgui/layout/layout_tree.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "drawgui/base/pixel_geometry.h"
#include "drawgui/layout/box.h"
#include "drawgui/render/damage.h"
#include "drawgui/render/render_tree.h"

#include "layout/layout_impl.h"

namespace dg {
namespace {

// Bounded so that a window size which trips a conflict on every node cannot
// turn a per-frame diagnostic into a per-frame allocation storm. The count is
// still reported, so the truncation is visible rather than silent.
constexpr std::size_t kMaxDiagnostics = 8;

const char* kind_name(LayoutKind kind) {
  switch (kind) {
    case LayoutKind::kLeaf:
      return "leaf";
    case LayoutKind::kRow:
      return "row";
    case LayoutKind::kColumn:
      return "column";
    case LayoutKind::kWrapRow:
      return "wrap-row";
    case LayoutKind::kWrapColumn:
      return "wrap-column";
    case LayoutKind::kAbsolute:
      return "absolute";
    case LayoutKind::kVirtual:
      return "virtual";
    case LayoutKind::kStack:
      return "stack";
  }
  return "?";
}

// Fields a node carries but its PARENT consumes.
//
// design.md section 5.8 decision 7 calls these parentData, and
// props/drawgui.props.toml marks them `parent_data = true`: margin on the
// ParentData base, grow, shrink, basis and align_self on the flex scope,
// left/top/right/bottom on the stack scope. Those are exactly the fields
// listed here.
//
// They matter here because they break the assumption mark_needs_layout() rests
// on. That function absorbs a node's OWN style change when the node's incoming
// constraints are tight, reasoning that a style cannot override a constraint
// the parent already fixed. True for everything the node consumes itself - and
// false for these, because the tight constraint was DERIVED from the value
// that just changed. A flexible, stretched child is tight on both axes, so
// changing its weight from 1 to 0 was absorbed by the child and never reached
// the row that hands weights out: the incremental pass left it at its old
// size while a full pass resized it. Measured, not theorised.
//
// `shrink` and `basis` join for exactly that reason and it is not theoretical
// for them either: a child laid out tight at its declared base is tight on the
// main axis BY CONSTRUCTION, so absorbing its own change there is the same
// defect one property over.
[[nodiscard]] bool differs_in_parent_data(const BoxStyle& before, const BoxStyle& after) {
  return before.margin != after.margin || before.grow != after.grow ||
         before.shrink != after.shrink || before.basis != after.basis ||
         before.align_self != after.align_self || before.left != after.left ||
         before.top != after.top || before.right != after.right ||
         before.bottom != after.bottom || before.percent != after.percent ||
         before.visible != after.visible || before.out_of_flow != after.out_of_flow ||
         // Whether an axis is explicit decides if a parent (stack fill, flex stretch) hands this
         // node a tight constraint: setting or clearing it must re-run the parent, or the stale
         // tight constraint keeps the old size.
         before.width.has_value() != after.width.has_value() ||
         before.height.has_value() != after.height.has_value();
}

}  // namespace

namespace {

// Only what a text leaf's intrinsic size depends on. Colour and alignment are not part of it.
TextStyle measure_key(const TextStyle& t) {
  TextStyle k;
  k.text = t.text;
  k.font = t.font;
  k.language = t.language;
  k.weight = t.weight;
  k.family = t.family;
  k.size = t.size;
  k.inset = t.inset;
  k.wrap = t.wrap;
  k.max_lines = t.max_lines;
  k.break_all = t.break_all;
  k.ellipsis = t.ellipsis;
  return k;
}

std::uint64_t mix_hash(std::uint64_t h, std::uint64_t v) {
  return (h ^ v) * 0x100000001b3ULL + 0x9e3779b97f4a7c15ULL;
}

std::uint64_t measure_hash(const TextStyle& k, int available) {
  std::uint64_t h = 0xcbf29ce484222325ULL;
  h = mix_hash(h, std::hash<std::string>{}(k.text));
  h = mix_hash(h, std::hash<std::string>{}(k.family));
  h = mix_hash(h, std::hash<std::string>{}(k.language));
  h = mix_hash(h, static_cast<std::uint64_t>(k.weight));
  h = mix_hash(h, std::hash<float>{}(k.size));
  h = mix_hash(h, static_cast<std::uint64_t>(k.inset));
  h = mix_hash(h, (k.wrap ? 1U : 0U) | (k.break_all ? 2U : 0U) | (k.ellipsis ? 4U : 0U) |
                           (static_cast<std::uint64_t>(k.max_lines) << 3));
  h = mix_hash(h, static_cast<std::uint64_t>(static_cast<std::uint32_t>(available)));
  return h;
}

constexpr std::size_t kMeasureCacheMax = 8192;

}  // namespace

std::optional<LeafSize> LayoutTree::Impl::measure_content(std::uint32_t index, int available) {
  const NodeStyle& style = render.style(NodeId{index});
  if (leaf_measure && !default_measure) {
    return leaf_measure(style, available);
  }
  const TextStyle& text = style.text;
  const FontCatalog* fonts = render.fonts();
  if (fonts == nullptr || text.text.empty() || text.size <= 0.0F) {
    return std::nullopt;
  }
  // A non-wrapping run is one line whatever the offer, so it shares one cache entry.
  const int offer = text.wrap ? available : kUnbounded;
  if (measure_cache_fonts != fonts->size() || measure_cache.size() >= kMeasureCacheMax) {
    measure_cache.clear();  // font set changed, or bound the growth
    measure_cache_fonts = fonts->size();
  }
  const TextStyle key = measure_key(text);
  const std::uint64_t hash = measure_hash(key, offer);
  auto found = measure_cache.find(hash);
  if (found == measure_cache.end() || found->second.available != offer ||
      found->second.text != key) {
    ++measure_misses;
    MeasureEntry entry;
    entry.text = key;
    entry.available = offer;
    entry.extent = measure_text(*fonts, text, offer);
    found = measure_cache.insert_or_assign(hash, std::move(entry)).first;
  }
  return LeafSize{found->second.extent.width, found->second.extent.height};
}

void LayoutTree::set_leaf_measure(LeafMeasureFn fn) {
  impl_->leaf_measure = std::move(fn);
  impl_->default_measure = false;
  impl_->mark_needs_layout(0, true);
}

std::size_t LayoutTree::text_measure_misses() const {
  return impl_->measure_misses;
}

LayoutTree::Impl::Impl(const TreeSpec& spec)
    : render(spec), max_damage_rects(spec.max_damage_rects) {
  render.set_text_changed_hook([this](NodeId id, const TextStyle& previous) {
    if (id.index >= nodes.size() || !nodes[id.index].children.empty()) {
      return;
    }
    const LayoutNode& node = nodes[id.index];
    if (node.box.width.has_value() && node.box.height.has_value()) {
      return;
    }
    if (measure_key(previous) == measure_key(render.style(id).text)) {
      return;
    }
    mark_needs_layout(id.index, true);
  });
  LayoutNode root_node;
  root_node.box.kind = LayoutKind::kColumn;
  root_node.used = root_node.box;
  root_node.percent_base = spec.viewport;
  root_node.cached_percent_base = spec.viewport;
  root_node.constraints = BoxConstraints::tight(spec.viewport);
  root_node.local = PixelRect{0, 0, spec.viewport.width, spec.viewport.height};
  nodes.push_back(std::move(root_node));
  dirty.push_back(0);
}

std::string LayoutTree::Impl::path_of(std::uint32_t index) const {
  std::vector<std::uint32_t> chain;
  for (std::uint32_t current = index;; current = nodes[current].parent) {
    chain.push_back(current);
    if (current == 0) {
      break;
    }
  }
  std::string path;
  for (auto step = chain.rbegin(); step != chain.rend(); ++step) {
    if (!path.empty()) {
      path += " > ";
    }
    path += *step == 0 ? std::string{"root"} : "#" + std::to_string(*step);
    path += "(";
    path += kind_name(nodes[*step].box.kind);
    path += ")";
  }
  return path;
}

void LayoutTree::Impl::report(std::uint32_t index, const std::string& message) {
  if (diagnostics.size() >= kMaxDiagnostics) {
    return;
  }
  diagnostics.push_back("layout: " + message + "\n    at " + path_of(index));
}

bool LayoutTree::Impl::is_boundary(std::uint32_t index) const {
  // The root always stops the walk: it has no parent to climb to, and its
  // constraints are tight to the viewport, so it is a boundary by the same
  // rule as everything else. A node that has never been laid out has no
  // boundary to consult yet, so the mark keeps climbing until it reaches one
  // that has - the pass that lays the ancestor out will reach it.
  return index == 0 || (nodes[index].has_cached && nodes[index].relayout_boundary == index);
}

void LayoutTree::Impl::mark_needs_layout(std::uint32_t index, bool own_style_changed) {
  std::uint32_t current = index;
  bool first = true;
  while (true) {
    LayoutNode& node = nodes[current];
    if (node.needs_layout && !first) {
      return;
    }
    const bool was_marked = node.needs_layout;
    node.needs_layout = true;

    const bool absorbs = first && own_style_changed
                             ? current == 0 || (node.has_cached && node.constraints.is_tight())
                             : is_boundary(current);
    if (absorbs) {
      if (!was_marked || first) {
        dirty.push_back(current);
      }
      return;
    }
    if (was_marked && !first) {
      return;
    }
    first = false;
    current = node.parent;
  }
}

PixelSize LayoutTree::Impl::layout_node(std::uint32_t index,
                                        const BoxConstraints& constraints) {
  LayoutNode& node = nodes[index];
  ++stats.nodes_visited;

  // Two ways a node's size can be settled before its children are consulted,
  // and both make it a boundary. Tight constraints are the obvious one. The
  // other is a style that fixes both dimensions inside what the parent
  // permits - a row with a definite height stretched across its column - and
  // leaving it out is what made a list of a thousand rows cost a thousand
  // nodes to change one cell. Measured, not assumed: without this clause the
  // incremental pass's cost grew linearly with the tree.
  const SizeLimits limits = limits_for(node.used, constraints);
  const bool settled =
      constraints.is_tight() || (limits.tight_width() && limits.tight_height());
  const std::uint32_t boundary =
      index == 0 || settled ? index : nodes[node.parent].relayout_boundary;

  // The cheap half of incremental layout. A node re-entered with exactly the
  // constraints it was last laid out under, not itself marked dirty, and
  // still under the same boundary, cannot produce a different size or a
  // different arrangement - L1 in design.md section 5.4.1 says its size
  // depends on nothing else. So the whole subtree is skipped.
  //
  // The boundary term is the one part of that key no test can justify, and
  // the reason is worth writing down so the next reader does not go hunting
  // for one. The state it describes is real, and needs no resize: a style
  // change on an ancestor can flip that ancestor's settled-ness while handing
  // this node byte-identical constraints, and tests/unit builds exactly that
  // case. But the value stored here is only ever read by is_boundary(), which
  // compares it against the node's own index - and `boundary == index` holds
  // precisely when `index == 0 || settled`, a pure function of the box and
  // the constraints this key has already pinned equal. A stale boundary and a
  // fresh one therefore agree on the only question anybody asks of them.
  // Deleting this term leaves every test green; that was measured, not
  // assumed.
  //
  // It stays because that equivalence is a property of today's single reader.
  // The obvious next optimisation - having mark_needs_layout() jump straight
  // to nodes[index].relayout_boundary instead of climbing to it - would read
  // the stored value for its own sake, and a stale one would land the mark on
  // a node that has stopped being a boundary. Dropping the term now would buy
  // a handful of cache hits and leave a trap for that change.
  // A node's percentages depend on its parent's content box, which its
  // constraints do not always carry (a declared flex child is handed a tight
  // extent its parent already resolved), so the reference is part of the
  // cache key - but only for a node that has percentages, so a tree without
  // any revisits exactly the nodes it did before.
  const bool same_reference =
      node.cached_scroll_ref == node.scroll_ref &&
      (!node.box.percent.any() || node.cached_percent_base == node.percent_base);
  if (!node.needs_layout && node.has_cached && node.constraints == constraints &&
      node.relayout_boundary == boundary && same_reference) {
    return node.size;
  }

  ++stats.nodes_relaid_out;
  node.constraints = constraints;
  node.relayout_boundary = boundary;
  node.has_cached = true;
  node.cached_percent_base = node.percent_base;
  node.cached_scroll_ref = node.scroll_ref;

  const PixelSize size = measure(index, constraints);

  LayoutNode& laid_out = nodes[index];
  laid_out.size = size;
  laid_out.local.width = size.width;
  laid_out.local.height = size.height;
  laid_out.needs_layout = false;
  for (const std::uint32_t child : laid_out.children) {
    if (!nodes[child].box.visible) {
      collapse_hidden(child);
    }
  }
  return size;
}

// A hidden subtree is left exactly as a full pass leaves it - never laid
// out - so incremental and full layout agree on every rectangle, and
// showing it again lays it out from scratch.
void LayoutTree::Impl::collapse_hidden(std::uint32_t index) {
  std::vector<std::uint32_t> stack{index};
  while (!stack.empty()) {
    LayoutNode& node = nodes[stack.back()];
    stack.pop_back();
    node.local = PixelRect{};
    node.size = PixelSize{};
    node.needs_layout = true;
    node.has_cached = false;
    stack.insert(stack.end(), node.children.begin(), node.children.end());
  }
}

bool LayoutTree::Impl::in_hidden_subtree(std::uint32_t index) const {
  for (std::uint32_t current = index;; current = nodes[current].parent) {
    if (!nodes[current].box.visible) {
      return true;
    }
    if (current == 0) {
      return false;
    }
  }
}

std::vector<std::uint32_t> LayoutTree::Impl::shown_children(std::uint32_t index) const {
  std::vector<std::uint32_t> shown;
  shown.reserve(nodes[index].children.size());
  for (const std::uint32_t child : nodes[index].children) {
    if (nodes[child].box.visible && !nodes[child].box.out_of_flow) {
      shown.push_back(child);
    }
  }
  return shown;
}

std::vector<std::uint32_t> LayoutTree::Impl::out_of_flow_children(std::uint32_t index) const {
  std::vector<std::uint32_t> out;
  for (const std::uint32_t child : nodes[index].children) {
    if (nodes[child].box.visible && nodes[child].box.out_of_flow) {
      out.push_back(child);
    }
  }
  return out;
}

void LayoutTree::Impl::set_percent_base(std::uint32_t index, PixelSize base,
                                        const PixelSize* scroll_ref) {
  LayoutNode& node = nodes[index];
  node.scroll_ref = scroll_ref != nullptr ? *scroll_ref : nodes[node.parent].scroll_ref;
  if (!is_bounded(base.width) && is_bounded(node.scroll_ref.width)) {
    base.width = node.scroll_ref.width;
  }
  if (!is_bounded(base.height) && is_bounded(node.scroll_ref.height)) {
    base.height = node.scroll_ref.height;
  }
  node.percent_base = base;
  if (node.box.percent.any()) {
    node.used = resolve_percents(node.box, base);
  }
}

void LayoutTree::Impl::add_subtree(std::uint32_t index, DamageRegion& region) const {
  std::vector<std::uint32_t> stack{index};
  while (!stack.empty()) {
    const std::uint32_t current = stack.back();
    stack.pop_back();
    region.add(render.absolute_bounds(NodeId{current}));
    for (const std::uint32_t child : nodes[current].children) {
      stack.push_back(child);
    }
  }
}

void LayoutTree::Impl::apply_bounds(std::uint32_t index, DamageRegion& moved,
                                    bool parent_moved) {
  const NodeId id{index};
  const bool changed = render.local_bounds(id) != nodes[index].local;
  if (changed) {
    ++stats.nodes_moved;
    if (!parent_moved) {
      // Both extents, in this order. The pixels the subtree vacated are only
      // knowable before the move and the ones it occupies only after, and
      // damaging one without the other is what leaves a trail behind
      // something that slides.
      add_subtree(index, moved);
      render.set_local_bounds(id, nodes[index].local);
      add_subtree(index, moved);
    } else {
      render.set_local_bounds(id, nodes[index].local);
    }
  }
  for (const std::uint32_t child : nodes[index].children) {
    apply_bounds(child, moved, parent_moved || changed);
  }
}

LayoutStats LayoutTree::Impl::run(bool full) {
  stats = LayoutStats{};
  stats.nodes_total = nodes.size();
  diagnostics.clear();

  if (full) {
    for (LayoutNode& node : nodes) {
      node.needs_layout = true;
      node.has_cached = false;
    }
    dirty.clear();
    dirty.push_back(0);
  }

  std::vector<std::uint32_t> roots;
  roots.swap(dirty);

  // Shallowest first, so that a boundary nested inside another one is already
  // clean by the time its turn comes and is skipped instead of laid out
  // twice. That is a cost claim, not a correctness one: reversing this
  // comparator leaves every bound identical, because a nested boundary laid
  // out too early is laid out again on the way down from its ancestor and its
  // rectangle overwritten rather than trusted. What reversing it does change
  // is dirty_roots, and that is what tests/unit pins. The demo scene cannot
  // pin it - its four boundaries sit in four different subtrees, so no order
  // of them is wrong - which is why that test builds a tree of its own.
  //
  // The index tie-break is what makes this a total order, and std::unique
  // below needs one: a node whose own constraints are tight absorbs its own
  // style change, so it is pushed on every set_box rather than only the
  // first, and unique() removes duplicates only where they are adjacent.
  std::sort(roots.begin(), roots.end(), [this](std::uint32_t a, std::uint32_t b) {
    return nodes[a].depth != nodes[b].depth ? nodes[a].depth < nodes[b].depth : a < b;
  });
  roots.erase(std::unique(roots.begin(), roots.end()), roots.end());

  DamageRegion moved{max_damage_rects};
  for (const std::uint32_t index : roots) {
    // A root inside a hidden subtree stays marked: a full pass never lays a
    // hidden subtree out either, and showing it marks the parent, whose
    // pass reaches it.
    if (!nodes[index].needs_layout || in_hidden_subtree(index)) {
      continue;
    }
    ++stats.dirty_roots;
    layout_node(index, nodes[index].constraints);
    apply_bounds(index, moved, false);
  }

  stats.damage_area = moved.area();
  stats.damage_rects = moved.size();
  return stats;
}

LayoutTree::LayoutTree(const TreeSpec& spec) : impl_(std::make_unique<Impl>(spec)) {}

LayoutTree::LayoutTree(LayoutTree&&) noexcept = default;
LayoutTree& LayoutTree::operator=(LayoutTree&&) noexcept = default;

LayoutTree::~LayoutTree() = default;

NodeId LayoutTree::add_child(NodeId parent, const BoxStyle& box, const NodeStyle& style) {
  // An empty rectangle rather than a guess: nothing outside this class is
  // entitled to an opinion about where the node goes, and a placeholder that
  // looked plausible would paint one wrong frame before the first layout.
  const NodeId id = impl_->render.add_child(parent, PixelRect{}, style);

  // `id.index` may be a REUSED slot (RenderTree::add_child()'s own
  // free-list), not necessarily one past the end of `nodes` - resize
  // rather than push_back, so this array's indices never drift out of
  // step with RenderTree's, which is the whole of what lets every other
  // method here trust `impl_->nodes[id.index]` unconditionally.
  if (impl_->nodes.size() <= id.index) {
    impl_->nodes.resize(id.index + 1);
  }
  LayoutNode node;
  node.box = box;
  node.box.gutter_px = box.scrollbar_gutter ? impl_->gutter_size : 0;
  node.used = resolve_percents(node.box, node.percent_base);
  node.parent = parent.index;
  node.depth = impl_->nodes[parent.index].depth + 1;
  impl_->nodes[id.index] = std::move(node);
  impl_->nodes[parent.index].children.push_back(id.index);
  impl_->mark_needs_layout(id.index, true);
  return id;
}

bool LayoutTree::remove_child(NodeId id, RemovalKey key) {
  if (!impl_->render.remove_child(id, key)) {
    return false;
  }

  // RenderTree::remove_child() already validated `id`, walked its subtree
  // and tombstoned every render node in it; this repeats the identical
  // walk over LayoutNode's own `children` (the same indices, by this
  // class's own append-in-lockstep invariant) so the two trees' dirty
  // lists and parent links never disagree about which nodes still exist.
  std::vector<std::uint32_t> subtree{id.index};
  for (std::size_t i = 0; i < subtree.size(); ++i) {
    for (const std::uint32_t child : impl_->nodes[subtree[i]].children) {
      subtree.push_back(child);
    }
  }

  const std::uint32_t parent_index = impl_->nodes[id.index].parent;
  std::vector<std::uint32_t>& siblings = impl_->nodes[parent_index].children;
  siblings.erase(std::remove(siblings.begin(), siblings.end(), id.index), siblings.end());

  for (const std::uint32_t index : subtree) {
    impl_->nodes[index] = LayoutNode{};
  }
  // A tombstoned node's stale `needs_layout` bit must never be picked up by
  // the next run()'s dirty-roots pass - layout_node() indexes `nodes` by
  // the SAME slot a later add_child() may have already reused for an
  // unrelated node by the time that pass runs.
  impl_->dirty.erase(std::remove_if(impl_->dirty.begin(), impl_->dirty.end(),
                                    [&subtree](std::uint32_t index) {
                                      return std::find(subtree.begin(), subtree.end(), index) !=
                                             subtree.end();
                                    }),
                     impl_->dirty.end());

  // Exactly one relayout of the FORMER PARENT: mark it dirty (own_style_
  // changed = false, matching set_box()'s own "something inside you
  // changed" call) so the next layout() call re-measures it - and only it
  // and whatever boundary it bubbles up to - without the child that is now
  // gone.
  impl_->mark_needs_layout(parent_index, false);
  return true;
}

bool LayoutTree::move_child(NodeId id, NodeId new_parent, std::optional<NodeId> before) {
  if (!impl_->render.is_valid(id)) {
    return false;
  }
  const std::uint32_t old_parent = impl_->nodes[id.index].parent;
  if (!impl_->render.move_child(id, new_parent, before)) {
    return false;
  }

  // Mirror the render side's re-parenting; layout node i IS render node i.
  std::vector<std::uint32_t>& old_siblings = impl_->nodes[old_parent].children;
  old_siblings.erase(std::remove(old_siblings.begin(), old_siblings.end(), id.index),
                     old_siblings.end());
  std::vector<std::uint32_t>& siblings = impl_->nodes[new_parent.index].children;
  auto position = siblings.end();
  if (before.has_value()) {
    position = std::find(siblings.begin(), siblings.end(), before->index);
  }
  siblings.insert(position, id.index);
  impl_->nodes[id.index].parent = new_parent.index;

  // Depth orders the dirty list, so the whole moved subtree must follow its
  // new position.
  std::vector<std::uint32_t> subtree{id.index};
  for (std::size_t i = 0; i < subtree.size(); ++i) {
    LayoutNode& node = impl_->nodes[subtree[i]];
    node.depth = impl_->nodes[node.parent].depth + 1;
    for (const std::uint32_t child : node.children) {
      subtree.push_back(child);
    }
  }

  // The moved node's cache describes its old parent's constraints; drop it
  // so the new parent's pass measures it afresh.
  impl_->nodes[id.index].has_cached = false;
  impl_->nodes[id.index].needs_layout = true;
  impl_->mark_needs_layout(old_parent, false);
  impl_->mark_needs_layout(new_parent.index, false);
  return true;
}

std::size_t LayoutTree::node_count() const {
  return impl_->nodes.size();
}

const BoxStyle& LayoutTree::box(NodeId id) const {
  return impl_->nodes[id.index].box;
}

void LayoutTree::set_box(NodeId id, const BoxStyle& box) {
  const bool parent_data_changed = differs_in_parent_data(impl_->nodes[id.index].box, box);
  LayoutNode& node = impl_->nodes[id.index];
  node.box = box;
  node.box.gutter_px = box.scrollbar_gutter ? impl_->gutter_size : 0;
  node.used = resolve_percents(node.box, node.percent_base);
  impl_->mark_needs_layout(id.index, true);

  // A parentData change has to reach the node that reads it. Marking only this
  // node is correct for everything it consumes itself, and silently wrong for
  // the six fields above: the arrangement that would notice runs one level up.
  // Passing false says "something inside you changed", which is what happened
  // from the parent's point of view and which stops at the parent's own
  // relayout boundary rather than climbing to the root.
  if (parent_data_changed && id != root()) {
    impl_->mark_needs_layout(impl_->nodes[id.index].parent, false);
  }
}

void LayoutTree::set_scrollbar_gutter_size(int px) {
  px = std::max(0, px);
  if (px == impl_->gutter_size) {
    return;
  }
  impl_->gutter_size = px;
  for (std::uint32_t i = 0; i < impl_->nodes.size(); ++i) {
    if (impl_->nodes[i].box.scrollbar_gutter && impl_->nodes[i].box.gutter_px != px) {
      set_box(NodeId{i}, impl_->nodes[i].box);
    }
  }
}

RenderTree& LayoutTree::render() {
  return impl_->render;
}

const RenderTree& LayoutTree::render() const {
  return impl_->render;
}

PixelRect LayoutTree::bounds(NodeId id) const {
  return impl_->render.absolute_bounds(id);
}

PixelRect LayoutTree::content_bounds(NodeId id) const {
  const PixelRect border_box = impl_->render.absolute_bounds(id);
  const EdgeInsets insets = content_insets(impl_->nodes[id.index].box);
  return PixelRect::from_edges(border_box.left() + insets.left, border_box.top() + insets.top,
                               border_box.right() - insets.right,
                               border_box.bottom() - insets.bottom);
}

LayoutStats LayoutTree::layout() {
  return impl_->run(false);
}

LayoutStats LayoutTree::layout_full() {
  return impl_->run(true);
}

void LayoutTree::resize(PixelSize viewport) {
  impl_->render.resize(viewport);
  impl_->nodes[0].constraints = BoxConstraints::tight(viewport);
  impl_->set_percent_base(0, viewport);
  impl_->nodes[0].needs_layout = true;
  impl_->dirty.push_back(0);
}

PixelSize LayoutTree::viewport() const {
  return impl_->render.viewport();
}

const std::vector<std::string>& LayoutTree::diagnostics() const {
  return impl_->diagnostics;
}

std::string LayoutTree::path_of(NodeId id) const {
  return impl_->path_of(id.index);
}

}  // namespace dg
