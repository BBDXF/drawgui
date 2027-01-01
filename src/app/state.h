// The runtime's internal state behind dg::App / dg::Window (pimpl), shared by
// every src/app translation unit. Nothing here is public API.
//
// A node created through Window::create() has a NodeRecord, keyed by its
// NodeId in its window's `records`; `order` holds the same ids in creation
// order, and every per-node loop below walks `order`, so iteration order is
// deterministic (the C ABI's former node arena was walked in creation order
// too). A component-typed node keeps its src/ui component, plus the data
// needed to rebuild it (a theme switch or a size change rebuilds the composed
// nodes from it), in NodeRecord::state.

#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <unordered_map>
#include <variant>
#include <vector>

#include "drawgui/anim/animation_engine.h"
#include "drawgui/app/app.h"
#include "drawgui/app/events.h"
#include "drawgui/app/node_kind.h"
#include "drawgui/app/window.h"
#include "drawgui/graphics/raster_surface.h"
#include "drawgui/layout/layout_tree.h"
#include "drawgui/render/font_catalog.h"
#include "drawgui/render/image_catalog.h"
#include "drawgui/render/render_tree.h"
#include "drawgui/shortcuts/action_scopes.h"
#include "drawgui/shortcuts/router.h"
#include "drawgui/theme/theme.h"
#include "drawgui/theme/theme_bindings.h"
#include "drawgui/ui/dialog.h"
#include "drawgui/ui/dropdown.h"
#include "drawgui/ui/menu.h"
#include "drawgui/ui/progress_bar.h"
#include "drawgui/ui/table.h"
#include "drawgui/ui/tabs.h"
#include "drawgui/ui/tooltip_popup.h"
#include "drawgui/ui/tree_view.h"
#include "drawgui/widget/focus.h"
#include "drawgui/widget/interaction.h"
#include "drawgui/widget/widget_set.h"
#include "drawgui/window/popup_host.h"
#include "drawgui/window/window_manager.h"
#include "style/style.h"

namespace dg::app_detail {

// NodeKind::kList: the rows list_set_items() copied, and the selected row -
// the data the recycled pool rows are painted from.
// Where rows sit along the scroll axis. The lazy container only ever asks
// this interface (row offsets, hit rows, content extent). Heights are an
// estimate until a row has been materialised and measured after layout.
struct RowOffsets {
  virtual ~RowOffsets() = default;
  virtual void set_count(int count) = 0;
  [[nodiscard]] virtual int count() const = 0;
  [[nodiscard]] virtual int offset_of(int row) const = 0;  // top of `row`, content px
  [[nodiscard]] virtual int height_of(int row) const = 0;
  [[nodiscard]] virtual int row_at(int offset) const = 0;  // row containing `offset`, clamped
  [[nodiscard]] virtual int total() const = 0;             // content extent
};

// Variable row heights: per-row height (estimate until measured) + a Fenwick
// tree of prefix sums. offset_of / row_at / set_height are O(log n);
// insert / erase / move rebuild the tree in O(n) (sub-ms at 100k rows).
class FenwickRowOffsets final : public RowOffsets {
 public:
  explicit FenwickRowOffsets(int estimate) : estimate_(std::max(1, estimate)) {}

  void set_count(int count) override {
    count = std::max(0, count);
    if (count == static_cast<int>(h_.size())) {
      return;
    }
    h_.resize(static_cast<std::size_t>(count), estimate_);
    measured_.resize(static_cast<std::size_t>(count), 0);
    rebuild();
  }
  [[nodiscard]] int count() const override { return static_cast<int>(h_.size()); }
  [[nodiscard]] int offset_of(int row) const override {
    row = std::clamp(row, 0, count());
    long long sum = 0;
    for (int i = row; i > 0; i -= i & -i) {
      sum += tree_[static_cast<std::size_t>(i)];
    }
    return static_cast<int>(sum);
  }
  [[nodiscard]] int height_of(int row) const override {
    return row >= 0 && row < count() ? h_[static_cast<std::size_t>(row)] : estimate_;
  }
  [[nodiscard]] int row_at(int offset) const override {
    const int n = count();
    if (n <= 0) {
      return 0;
    }
    int pos = 0;
    long long rest = std::max(0, offset);
    int pw = 1;
    while (pw * 2 <= n) {
      pw *= 2;
    }
    for (; pw > 0; pw >>= 1) {
      if (pos + pw <= n && tree_[static_cast<std::size_t>(pos + pw)] <= rest) {
        pos += pw;
        rest -= tree_[static_cast<std::size_t>(pos)];
      }
    }
    return std::min(pos, n - 1);
  }
  [[nodiscard]] int total() const override { return offset_of(count()); }

  [[nodiscard]] int estimate() const { return estimate_; }
  [[nodiscard]] bool measured(int row) const {
    return row >= 0 && row < count() && measured_[static_cast<std::size_t>(row)] != 0;
  }
  // Records a measured height; true when it changed the model.
  bool set_height(int row, int height) {
    if (row < 0 || row >= count() || height <= 0) {
      return false;
    }
    const auto i = static_cast<std::size_t>(row);
    measured_[i] = 1;
    if (h_[i] == height) {
      return false;
    }
    const int delta = height - h_[i];
    h_[i] = height;
    for (int k = row + 1; k <= count(); k += k & -k) {
      tree_[static_cast<std::size_t>(k)] += delta;
    }
    return true;
  }
  void forget(int row) {  // back to the estimate
    if (row >= 0 && row < count()) {
      measured_[static_cast<std::size_t>(row)] = 0;
      (void)set_height_raw(row, estimate_);
    }
  }
  void insert(int at, int n) {
    at = std::clamp(at, 0, count());
    h_.insert(h_.begin() + at, static_cast<std::size_t>(n), estimate_);
    measured_.insert(measured_.begin() + at, static_cast<std::size_t>(n), 0);
    rebuild();
  }
  void erase(int at, int n) {
    h_.erase(h_.begin() + at, h_.begin() + at + n);
    measured_.erase(measured_.begin() + at, measured_.begin() + at + n);
    rebuild();
  }
  // Rows [from, from+n) end up starting at `to` (in the result).
  void move(int from, int n, int to) {
    rotate_block(h_, from, n, to);
    rotate_block(measured_, from, n, to);
    rebuild();
  }
  [[nodiscard]] std::vector<int> heights() const { return h_; }
  [[nodiscard]] std::vector<char> measured_flags() const { return measured_; }
  void assign(std::vector<int> h, std::vector<char> m) {
    h_ = std::move(h);
    measured_ = std::move(m);
    rebuild();
  }

 private:
  template <typename V>
  static void rotate_block(V& v, int from, int n, int to) {
    if (to > from) {
      std::rotate(v.begin() + from, v.begin() + from + n, v.begin() + to + n);
    } else if (to < from) {
      std::rotate(v.begin() + to, v.begin() + from, v.begin() + from + n);
    }
  }
  bool set_height_raw(int row, int height) {
    const int delta = height - h_[static_cast<std::size_t>(row)];
    if (delta == 0) {
      return false;
    }
    h_[static_cast<std::size_t>(row)] = height;
    for (int k = row + 1; k <= count(); k += k & -k) {
      tree_[static_cast<std::size_t>(k)] += delta;
    }
    return true;
  }
  void rebuild() {
    const std::size_t n = h_.size();
    tree_.assign(n + 1, 0);
    for (std::size_t i = 1; i <= n; ++i) {
      tree_[i] += h_[i - 1];
      const std::size_t parent = i + (i & (~i + 1));
      if (parent <= n) {
        tree_[parent] += tree_[i];
      }
    }
  }
  int estimate_;
  std::vector<int> h_;
  std::vector<char> measured_;
  std::vector<long long> tree_;
};

// What a lazy container counted (see dg_lazy_get_stats()).
struct TemplateStats {
  std::uint64_t frames = 0;        // damaged frames painted while the list was lazy
  std::uint64_t stale_frames = 0;  // ...of which a visible row was still unbound
  std::uint64_t provider_calls = 0;
  std::uint64_t bind_events = 0;
};

struct ListState {
  std::vector<std::string> items;
  // Rows of the list: the items' count, or the lazy container's row count
  // (a lazy list keeps no per-row strings).
  int lazy_count = 0;
  [[nodiscard]] std::size_t rows_size() const { return static_cast<std::size_t>(count()); }
  [[nodiscard]] int count() const {
    return lazy ? lazy_count : static_cast<int>(items.size());
  }
  // Lazy container (dg_lazy_set()). Row roots live in WidgetSet's
  // list_pool/list_assigned (assigned -1 = free, parked invisible, kept for
  // recycling by type); the parallel vectors below are indexed by pool slot.
  //   lazy_type[slot]  the type the slot's subtree was built for, -1 = empty
  //   bound_row[slot]  the row the slot was last bound for (stale statistic)
  // `provider(root, row, built_type)`: root empty = type query (returns the
  // row's type); else bind (return ignored). Empty provider = poll mode
  // (RowBindEvent + placeholder).
  bool lazy = false;
  std::shared_ptr<FenwickRowOffsets> offsets;
  // Optional row keys (dg_lazy_set_keys); empty = unkeyed.
  std::vector<std::uint64_t> keys;
  std::function<int(std::optional<dg::NodeId>, int, int)> provider;
  std::vector<int> lazy_type;
  mutable std::vector<int> bound_row;
  mutable TemplateStats stats;
  int selected = -1;
  // select_mode multi: every selected row (`selected` stays the focus row and
  // is in the set); empty and unused in single mode.
  bool multi = false;
  std::set<int> multi_sel;
  int anchor = -1;
  [[nodiscard]] bool is_selected(int row) const {
    return multi ? multi_sel.count(row) != 0 : row == selected;
  }
  // dg_lazy_scroll_to_row() on a list with no viewport yet (extent 0): the
  // target waits here and is applied by the first lazy_sync() that has one.
  int pending_scroll_row = -1;
  int pending_scroll_align = 0;
  // Lazy list: the row under the pointer (-1 none); with `selected` drives the
  // :hover/:selected/:focus bits of the row roots (and their descendants).
  int hover_row = -1;
  // The themed frame colours last written to the list node; a theme change
  // only replaces a colour that still equals these (an app's own
  // DG_PROP_BACKGROUND_COLOR / DG_PROP_BORDER_COLOR write survives).
  mutable dg::Color frame_fill{};
  mutable dg::Color frame_border{};
  // ListRef::set_rows(): one per item (empty after set_items()), and the
  // shared trailing actions. `rich` once the pool rows carry part children.
  std::vector<dg::RowItem> rows;
  std::vector<dg::RowAction> actions;
  bool rich = false;
  // An action button's tooltip borrowed onto the list record while hovered:
  // the app's own tooltip to restore and the borrowed text.
  bool tooltip_borrowed = false;
  std::string own_tooltip;
  std::string borrowed_tooltip;
};

struct DropdownState {
  std::optional<dg::Dropdown> dropdown;
  std::string placeholder;
  // Window::set_item_icon(): one per option (invalid = none).
  std::vector<dg::ImageId> icons;
};

struct ProgressState {
  dg::ProgressBar progress;
};

struct TabsState {
  dg::Tabs tabs;
  std::vector<dg::TabItem> items;
  // The caller-visible panel BOX of each tab (NodeId{} once removed).
  std::vector<dg::NodeId> panels;
};

// `built_height`: the node height the composed view was last built for; a
// layout that settles another height (grow, stretch, a percentage) rebuilds.
struct TreeState {
  dg::TreeView tree;
  std::vector<dg::TreeItem> items;
  int built_height = 0;
  // TreeRef::set_row_height() / DG_PROP_ROW_HEIGHT; nothing = the theme's.
  std::optional<int> row_height;
};

struct TableState {
  dg::Table table;
  std::vector<dg::TableColumn> columns;
  std::vector<std::vector<std::string>> rows;
  // TableRef::set_cells()' icons/check boxes (empty after set_rows()).
  std::vector<std::vector<dg::TableCellPart>> parts;
  // TableRef::set_row_keys() (empty = none).
  std::vector<std::uint64_t> keys;
  // ABI 0.7: the key of the row that was selected when the rows were replaced
  // (0 = none); the next TableRef::set_row_keys() re-selects its new position.
  std::uint64_t reselect_key = 0;
  std::optional<int> sort_column;
  bool sort_ascending = true;
  int built_height = 0;
  // TableRef::set_row_height() / DG_PROP_ROW_HEIGHT; nothing = the theme's.
  // The header keeps the theme's row height.
  std::optional<int> row_height;
};

// NodeKind::kSlider: the WidgetSet kSlider widget holds the value and range;
// this only remembers a pointer drag in progress (kSlider is not
// accepts_pointer(), so dg::Interaction never captures a press on it).
struct SliderState {
  bool dragging = false;
  // Sizes a stylesheet set on the parts (`.track { height }`, `.thumb { width/height }`);
  // unset = the size.slider-track / size.slider-thumb tokens (the slider's own height).
  std::optional<int> track_h;
  std::optional<int> thumb_w;
  std::optional<int> thumb_h;
};

// NodeKind::kRadio: a WidgetSet kCheckbox with Widget::group set; the state
// alternative only routes the arrow keys to it.
struct RadioState {};

// NodeKind::kMenuBar (components/menubar.cpp): its menus, one composed
// title node per menu, and the keyboard mode (F10 / Alt) with the title it
// highlights.
struct MenuBarState {
  std::vector<dg::MenuBarMenu> menus;
  std::vector<dg::NodeId> titles;
  bool active = false;
  int highlight = -1;
  std::optional<int> hover;
};

using ComponentState = std::variant<std::monostate, ListState, DropdownState, TabsState,
                                    TreeState, TableState, ProgressState, SliderState,
                                    RadioState, MenuBarState>;

struct NodeRecord {
  NodeKind kind = NodeKind::kBox;
  dg::NodeId id{};
  // NodeKind::kScrollView: the composed content node every child inserted
  // under it actually goes into (the widget's scroll_content).
  dg::NodeId content{};
  // A composed node that draws this node's frame: border width / colour / radius
  // written on this node (inline or by a rule) land on it (a table's body list).
  std::optional<dg::NodeId> frame_part;
  ComponentState state;
  // The text Window::set_tooltip() bound.
  std::string tooltip;
  // NodeKind::kButton: the icon Window::set_icon() set (size/gap/tint come
  // from the theme).
  dg::ImageId icon{};
  // NodeKind::kTextField: the suffix icon, its composed icon nodes, and how
  // many px of text_inset the icons added (Window::set_item_icon()).
  dg::ImageId suffix_icon{};
  std::optional<dg::NodeId> icon_node;
  std::optional<dg::NodeId> suffix_node;
  int icon_extra = 0;
  // Colour properties the caller wrote or token-bound on this node: the
  // runtime's own theme styling (buttons, checkboxes, radios) leaves them
  // alone. A caller BACKGROUND_COLOR becomes the widget's normal fill (as a
  // colour, or as the token it is bound to).
  std::vector<std::uint16_t> user_props;
  std::optional<dg::Color> user_fill;
  std::optional<std::uint16_t> user_fill_token;
  // NodeKind::kTextField / kTextArea: the composed placeholder node and the
  // text DG_PROP_PLACEHOLDER set.
  dg::NodeId placeholder{};
  std::string placeholder_text;
  // Window::set_user_data(): opaque to the runtime, never dereferenced.
  std::uint64_t user_data = 0;
  // Behaviour bits attached to this node (app/style_layer.h).
  std::uint8_t behaviours = 0;
  // Window chrome: DG_PROP_WINDOW_DRAG, and which caption button this is
  // (0 none, 1 minimize, 2 maximize / restore, 3 close).
  bool drag = false;
  bool key_events = false;  // ABI 0.17: KeyNodeEvent while focused
  bool resize_events = false;  // ABI 0.14: ResizedEvent after layout
  int resize_w = -1;
  int resize_h = -1;
  bool drag_events = false;  // ABI 0.10: DragEvent on press-drag
  std::uint8_t caption = 0;
};

struct NodeIdHash {
  std::size_t operator()(dg::NodeId id) const noexcept {
    return std::hash<std::uint64_t>{}((static_cast<std::uint64_t>(id.generation) << 32U) |
                                      id.index);
  }
};

struct AppState;

// One open window: the platform id window_manager.h already owns, and the
// layout/render/widget/interaction state the runtime drives through it -
// the same four objects examples/11_form_controls's own Runner and Scene
// hold, generalised from "one example, one window" to "one app, N windows".
struct WinState {
  WinState(AppState& owner, const dg::TreeSpec& spec) : app(owner), tree(spec) {}

  AppState& app;
  dg::Window* self = nullptr;

  dg::WindowId sdl_window;
  dg::LayoutTree tree;
  dg::WidgetSet widgets;
  dg::Interaction interaction;
  // The CSS-like style layer (src/style); host = this window.
  std::unique_ptr<dg::style::Host> style_host;
  std::unique_ptr<dg::style::Engine> style;
  std::optional<dg::RasterSurface> surface;
  bool closed = false;

  // A layout pass re-placed nodes since the composed children of scroll
  // views/lists/text areas were last re-derived (resync_widgets()).
  bool relaid = true;
  // True while a trimmed lazy row subtree is being removed (the ABI recycles its slots).
  bool row_teardown = false;

  // The click count of the latest primary press (PointerEvent::clicks),
  // reported by the ClickEvent its release completes.
  int last_press_clicks = 1;
  // A key press since the last primary press restarts the multi-click
  // count: click_offset is subtracted from PointerEvent::clicks.
  bool key_since_press = false;
  int click_offset = 0;
  std::optional<dg::NodeId> drag_node;  // DragEvent capture

  // Set once by the first parentless create(); a second is kAlreadyAttached.
  std::optional<dg::NodeId> root;

  // 7-6: this window's own $token binding side table (ThemeBindings,
  // unchanged) - one per window, mirroring the fact that a
  // NodeId numbering space is per-window (dg::ThemeBindings is keyed by
  // NodeId), not per-app.
  dg::ThemeBindings theme_bindings;

  // 8-3d: which node currently has keyboard focus, and which nodes scope
  // which action_ids - the SAME per-window placement as theme_bindings
  // immediately above, for the identical reason (design.md section 5.5.2's
  // NodeId-keyed router state has no meaning outside the NodeId numbering
  // space of one window's own RenderTree). `focus` is driven the same way
  // examples/21_focus's own Scene drives it (focus_scene.cpp's
  // dispatch_pointer(): a pointer press on a focusable widget focuses it,
  // one anywhere else blurs) - process_pointer_event() is the runtime's
  // one caller of that rule. `action_scopes` backs Window::scope_action().
  dg::Focus focus;
  dg::ActionScopes action_scopes;

  // Window::animate()/set_transition()'s engine, ticked once per pump
  // (src/app/animation.cpp); remove_subtree() cancels a removed node's
  // animations through it.
  dg::AnimationEngine animation;
  // Window::animate() ids still running, and the next one to hand out.
  std::unordered_map<dg::AnimationId, dg::AnimHandle> animations;
  dg::AnimationId next_animation = 1;
  // Window::scroll_to() animations (ABI 0.7).
  struct ScrollAnim {
    dg::NodeId node;
    dg::PixelPoint from;
    dg::PixelPoint to;
    std::int64_t start_ms = 0;
    int duration_ms = 0;
  };
  std::vector<ScrollAnim> scroll_anims;
  // Window::set_close_confirmation().
  bool close_confirmation = false;

  // ABI 0.2 phase B: the overlay popups (menus, dropdown menus, the
  // dialog, tooltips) all share this host; at most one open_menu() menu
  // and one dialog are open at a time.
  std::optional<dg::PopupHost> popups;
  bool (*key_tap)(void*, const dg::KeyEvent&) = nullptr;  // Window::set_key_tap
  void* key_tap_user = nullptr;
  bool (*pointer_tap)(void*, const dg::PointerEvent&) = nullptr;
  void* pointer_tap_user = nullptr;
  dg::Menu menu;
  std::int32_t menu_id = 0;
  std::optional<dg::NodeId> menu_anchor;
  // The open menu's MenuEntry::command per item, and - for a menu-bar
  // menu - the bar and which of its menus (components/menubar.cpp).
  std::vector<std::int32_t> menu_commands;
  std::optional<dg::NodeId> menu_bar;
  int bar_menu = -1;
  // A bare Alt press not yet followed by another key (focuses the menu bar
  // on release).
  bool alt_armed = false;
  dg::Dialog dialog;
  std::int32_t dialog_id = 0;
  // DialogOptions::content while its dialog is open, the layout box hosting
  // it inside the dialog body, and the hidden box content is parked in once
  // the dialog closes (created on first use).
  std::optional<dg::NodeId> dialog_content;
  std::optional<dg::NodeId> dialog_host;
  std::optional<dg::NodeId> parking;
  // Window::add_shortcut() bindings (router level 2).
  std::vector<dg::UserShortcut> user_shortcuts;
  dg::Tooltip tooltip;
  // The last pointer position inside the window (tooltip hover), and the
  // focus last reported through FocusChangedEvent - components move
  // focus themselves, the pump reports the difference.
  std::optional<dg::PixelPoint> pointer;
  std::optional<dg::NodeId> reported_focus;
  bool focus_by_pointer = false;  // a pointer press is moving focus (no :focus-visible)

  // Window chrome (chrome.cpp). `borderless`: the app draws the frame, so the
  // runtime outlines the window; `native_rounded`: DWM rounds its corners.
  bool borderless = false;
  bool native_rounded = false;
  bool resizable = false;
  bool chrome_maximized = false;
  bool chrome_focused = true;
  // What the outline was last painted as (colour, surface size), so a change
  // repaints just the ring.
  std::uint32_t ring_argb = 0;
  int ring_width = 0;
  int ring_height = 0;
  bool ring_shown = false;
  std::int64_t drag_press_ms = 0;
  struct Titlebar {
    bool present = false;
    dg::NodeId root{};
    dg::NodeId icon{};
    dg::NodeId title{};
    dg::NodeId slot{};
    dg::NodeId buttons[3]{};  // minimize, maximize / restore, close
    bool has_button[3] = {false, false, false};
  } titlebar;

  std::unordered_map<dg::NodeId, NodeRecord, NodeIdHash> records;
  std::vector<dg::NodeId> order;
  std::function<void(dg::NodeId)> on_removed;

  // ABI 0.47: the GL images this window shows (dg_node_set_image_gl_texture,
  // ABI 0.47): every node currently displaying an externally-owned GL
  // texture, with the producer's release callback. std::function<void()>
  // rather than dg_release_fn because this layer must not name C ABI types
  // (app.no_c_abi) - the ABI layer wraps (release, user) into it. The
  // callback fires exactly once when the node's picture is replaced (any
  // Window::set_image() call), the node is removed, the window is destroyed,
  // or the window degrades GL -> CPU - pump.cpp's renderer-change check
  // blanks the nodes first, then fires.
  struct GlImage {
    dg::ImageId image{};
    std::function<void()> release;
  };
  std::unordered_map<dg::NodeId, GlImage, NodeIdHash> gl_images;

  // The render backend this window last presented through (pump.cpp's
  // renderer-change check, which runs after repaint_and_present() because a
  // degrade happens inside present()). nullopt = not checked yet; the first
  // check only initializes.
  std::optional<dg::RenderBackend> seen_backend;
};

// One dg::App: the window manager every one of its windows shares (SDL3's
// own multi-window design already supports this - examples/01_sdl3_multi_window
// is the precedent), its windows, and the event queue pump()/poll() drain.
struct AppState {
  explicit AppState(dg::WindowManager manager) : wm(std::move(manager)) {}

  dg::WindowManager wm;
  std::vector<std::unique_ptr<dg::Window>> windows;

  // The active theme and its variant (set_theme()); null = none, and the
  // runtime then styles everything from the builtin theme, dark variant.
  std::shared_ptr<const dg::Theme> theme;
  dg::ThemeVariant variant = dg::ThemeVariant::kLight;
  // App::set_tokens(): the app tier of the cascade (default < theme < app),
  // overlaid on whatever theme is active, now or later.
  std::shared_ptr<const dg::Theme> app_tokens;
  std::shared_ptr<const dg::Theme> theme_base;  // theme before app_tokens (null = builtin)

  // App::load_stylesheet() texts, replayed into every new window.
  std::vector<std::pair<dg::style::Layer, std::string>> stylesheets;
  std::vector<dg::Event> pending_events;
  // App::quit() during App::run().
  bool quit_requested = false;

  // App::set_clock() (null = dg::steady_anim_time()) and
  // App::set_reduced_motion().
  std::function<dg::AnimTime()> clock;
  bool reduced_motion = false;

  // P6 sub-step a1: this app's ONE shared FontCatalog (design.md's
  // dg::FontCatalog is copyable and a copy names the same fonts - a
  // reference-counted table, per its own header comment - so every window
  // this app opens gets a cheap copy in its dg::TreeSpec rather than a
  // second scan). Absent until the first successful add_font() call; a
  // window opened before that has no fonts and therefore draws no text
  // (render_tree.h's own "absent means no node in this tree draws text").
  std::optional<dg::FontCatalog> fonts;

  // The family add_font() added FIRST, successfully - NodeKind::kLabel's
  // engine-chosen default font. Default-constructed FontId::is_valid() is
  // false, matching "no font added yet" without a second field to
  // disagree with it.
  dg::FontId default_font;
  // default_font is the OS default registered implicitly (no / failed
  // add_font()): the first font an app adds successfully replaces it.
  bool default_is_implicit = false;
  // The catalog itself was created implicitly (OS fonts, by the first window): a later
  // add_font() with a directory still scans that directory (deterministic mode).
  bool fonts_implicit = false;

  // Every image a node shows, shared by all of this app's windows (each
  // TreeSpec gets a copy of this handle).
  dg::ImageCatalog images;
  // The caption-button glyphs, decoded once on the first title bar (chrome.cpp):
  // minimize, maximize, restore, close.
  dg::ImageId caption_icons[4]{};

  // App::add_shortcut() bindings (router level 4; UserShortcut::scope none).
  std::vector<dg::UserShortcut> user_shortcuts;

  // set_tooltip_delay(), and the ids handed out by open_menu()/open_dialog().
  int tooltip_delay_ms = 500;
  std::int32_t next_popup_id = 1;
};

}  // namespace dg::app_detail
