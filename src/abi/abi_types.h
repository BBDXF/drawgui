// The C++-side state behind every opaque ABI handle.
//
// Every dg_*_t the host holds is a pointer to a tiny wrapper - {app, index},
// or just {index} for dg_app_t itself - allocated once by the function that
// hands it out and NEVER FREED. That is the whole of the handle-validation
// design: dereferencing a stale handle always reads
// two ordinary, still-allocated integers, never freed memory, so a caller
// that keeps using a handle after dg_node_remove()/dg_app_destroy() gets an
// ordinary DG_ERR_INVALID_HANDLE rather than undefined behaviour. The real
// resource (AppImpl/WindowImpl/NodeSlot) lives in an arena indexed by that
// same integer and is what actually gets torn down or marked removed.
//
// THIS IS NOT 6-1's AnimHandle{index, generation} even though the shape
// looks similar, and the difference is deliberate, not an oversight: an
// AnimHandle needs a generation counter because animation SLOTS are reused
// (a finished slot's storage is reclaimed for the next animate() call,
// which reopens the classic ABA problem 6-1's own header documents at
// length). Nothing here is ever reused. dg_node_create()/dg_window_create()/
// dg_app_create() only ever APPEND to their arena - removal marks an entry
// dead, exactly like WidgetSet's `std::optional<Widget>` already does one
// layer down, and the ThemeBindings comment already worked out
// which of the two precedents applies to an append-only table: "there is no
// reuse, so there is no ABA problem to guard against". That argument
// transfers here verbatim - a handle's index is claimed once, forever, so a
// generation field would be answering a question this arena's own data
// never asks. The cost this shares with the engine underneath it: an arena
// that never reclaims an index grows without bound over a long enough
// session, exactly like RenderTree/LayoutTree already do - an ABI cannot
// promise memory behaviour the engine underneath does not have.

#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "drawgui/abi/drawgui.h"
#include "drawgui/app/app.h"
#include "drawgui/app/window.h"
#include "drawgui/theme/theme.h"
#include "drawgui/theme/theme_package.h"

// The wrapper structs the opaque `typedef struct dg_xxx_s dg_xxx_t;` forward
// declarations in drawgui.h name. Deliberately trivial and deliberately
// never `delete`d - see the file header.
struct dg_app_s {
  std::uint32_t index = 0;
};

struct dg_window_s {
  dg_app_t* app = nullptr;
  std::uint32_t index = 0;
};

struct dg_node_s {
  dg_app_t* app = nullptr;
  std::uint32_t index = 0;
  // ABI 0.12: must equal NodeSlot::gen; a recycled lazy-row slot bumps it, so a
  // stale handle to the old row stops resolving (DG_ERR_INVALID_HANDLE).
  std::uint32_t gen = 0;
};

// 7-6: a loaded dg::Theme belongs to exactly one app (dg_theme_load_dir()'s
// own first parameter), the same one-owner shape dg_window_s/dg_node_s
// already have - see AppImpl::themes below for why the arena, not this
// wrapper, is what a handle actually resolves through.
struct dg_theme_s {
  dg_app_t* app = nullptr;
  std::uint32_t index = 0;
};

namespace dg::abi {

// One dg_node_t's real state. PENDING until attached (dg_window_set_root()
// or dg_node_insert_before() as a child), LIVE afterwards, REMOVED once
// dg_node_remove() is called. A pending node is only a type: every write
// needs a live node (DG_ERR_NO_WINDOW otherwise), so there is nothing to
// stage - attaching it is one dg::Window::create().
struct NodeSlot {
  enum class State : std::uint8_t { kPending, kLive, kRemoved };

  State state = State::kPending;
  std::uint16_t type_id = 0;
  std::int32_t component_kind = 0;  // ABI 0.19: set by dg_create(); 0 = derive from type_id
  // ABI 0.21: the collection provider/model state of this node (type-erased; destroyed with the
  // slot) and the DG_PROP_ROW_HEIGHT estimate last written to it (0 = none).
  std::shared_ptr<void> provider;
  std::int32_t row_height = 0;
  // ABI 0.22: a TABLE node's state (abi_table.cpp), and on its header cells / dividers / body
  // the owning table node (events of those parts are handled by the table).
  std::shared_ptr<void> table;
  dg_node_t* table_owner = nullptr;
  // ABI 0.23: a CHECKBOX/SWITCH/RADIO/RADIO_GROUP node's state (abi_toggle.cpp); on its parts the owner.
  std::shared_ptr<void> toggle;
  dg_node_t* toggle_owner = nullptr;
  // ABI 0.24: BUTTON/SPLITTER/TITLEBAR state (abi_controls.cpp); on a splitter handle the owner.
  std::shared_ptr<void> ctl;
  dg_node_t* ctl_owner = nullptr;
  // ABI 0.25: LIST/TREE/GRID state (abi_collections.cpp); on a grid cell/tree chevron the owner.
  std::shared_ptr<void> coll;
  dg_node_t* coll_owner = nullptr;
  // ABI 0.27: a POPUP node's state (abi_popup.cpp).
  std::shared_ptr<void> popup;
  // ABI 0.28: DROPDOWN/MENU/MENUBAR/TOOLTIP/DIALOG/TABS state (abi_overlay.cpp); on their parts the owner.
  std::shared_ptr<void> ovl;
  dg_node_t* ovl_owner = nullptr;
  // ABI 0.31: state of a dg_register_component() node (abi_registry.cpp).
  std::shared_ptr<void> custom;
  std::string text_cache;  // last DG_PROP_TEXT written (read back by dg_node_get_text on non-editable kinds)
  std::uint32_t gen = 0;  // see dg_node_s::gen

  // Meaningful only when state == kLive.
  std::size_t window_index = 0;
  dg::NodeId node_id{};

  // dg_node_set_user_data() on a PENDING node; handed to the window's record
  // when the node goes live (a live node's value lives there).
  std::uint64_t pending_user_data = 0;

  // The SAME pointer dg_node_create() returned, reused verbatim by every
  // dg_event naming this node - a fresh wrapper here would still compare
  // equal in content but not in address, and a host is entitled to compare
  // handles by pointer identity.
  dg_node_t* self_handle = nullptr;

  // The image set through dg_node_set_image_data[_ex]() (owned: released when
  // replaced or when the slot is removed), and the latest async request's
  // token (0 = none pending). A completion whose token no longer matches was
  // superseded or the node is gone.
  dg::ImageId owned_image{};
  std::uint64_t pending_image_token = 0;

  // One reference per icon id the host last passed to this node's rows/cells/
  // items (row_refs) and row-action buttons (action_refs), so a host releasing
  // its dg_app_load_image() handle cannot leave the rows dangling. Replaced on
  // every set call; dropped when the node is removed.
  std::vector<dg::ImageId> row_refs;
  std::vector<dg::ImageId> action_refs;
  // The reference dg_node_set_icon() holds for a button.
  dg::ImageId icon_ref{};
};

// One dg_window_t: the runtime window (owned by the app's dg::App) and the
// handle every dg_event naming it carries.
struct WindowImpl {
  dg::Window* window = nullptr;
  dg_window_t* self_handle = nullptr;
  std::size_t self_index = 0;
};

// 7-6: one loaded theme, and (if it came from dg_theme_load_dir(), or from
// dg_theme_load_memory() with a non-null base_dir) the untrusted package
// directory it can still read resources from. Shared with the runtime while
// active; dg_theme_set_variant()/dg_theme_override() on the active theme
// hand it to dg::App::set_theme() again, which re-applies it.
struct ThemeImpl {
  std::shared_ptr<dg::Theme> theme;
  dg::ThemeVariant variant = dg::ThemeVariant::kLight;
  std::optional<dg::ThemePackage> package;

  dg_theme_t* self_handle = nullptr;
};

// One dg_app_t: the runtime dg::App, and the append-only arenas this ABI's
// handles index into.
class AppImpl {
 public:
  explicit AppImpl(dg::App runtime) : app(std::move(runtime)) {}

  dg::App app;
  std::vector<std::unique_ptr<WindowImpl>> windows;
  // ABI 0.27: the popup layer state of every window (abi_popup.cpp).
  std::shared_ptr<void> popup;
  std::shared_ptr<void> ovl;  // ABI 0.28 overlay kinds (abi_overlay.cpp)
  std::vector<NodeSlot> nodes;
  // Indices of `nodes` freed by trimming lazy rows (reused by node creation).
  std::vector<std::uint32_t> free_slots;

  // (window_index, NodeId) -> index into `nodes` for every LIVE slot: the O(1)
  // reverse lookup event conversion and clone adoption use (it was a linear
  // scan over `nodes`). Maintained by index_live()/unindex_live() only.
  struct LiveKey {
    std::size_t window = 0;
    std::uint32_t index = 0;
    std::uint32_t generation = 0;
    friend bool operator==(const LiveKey&, const LiveKey&) = default;
  };
  struct LiveKeyHash {
    std::size_t operator()(const LiveKey& k) const noexcept {
      std::uint64_t h = (static_cast<std::uint64_t>(k.index) << 32) | k.generation;
      h ^= (static_cast<std::uint64_t>(k.window) + 0x9e3779b97f4a7c15ULL) * 0xff51afd7ed558ccdULL;
      h ^= h >> 33;
      h *= 0xc4ceb9fe1a85ec53ULL;
      h ^= h >> 29;
      return static_cast<std::size_t>(h);
    }
  };
  std::unordered_map<LiveKey, std::size_t, LiveKeyHash> live_nodes;

  // Set while a dg_list_provider_fn runs: the ONLY row subtree (and list) the
  // callback may touch; every other node handle / teardown / pump call fails
  // with DG_ERR_REENTRANT (resolve_node_slot(), reentrant()).
  struct ProviderCall {
    bool active = false;
    std::size_t window = 0;
    dg::NodeId list{};
    int row = -1;
  } provider_call;
  void index_live(std::size_t window, dg::NodeId id, std::size_t slot_index) {
    live_nodes[LiveKey{window, id.index, id.generation}] = slot_index;
  }
  void unindex_live(std::size_t window, dg::NodeId id) {
    live_nodes.erase(LiveKey{window, id.index, id.generation});
  }
  NodeSlot* find_live(std::size_t window, dg::NodeId id) {
    const auto it = live_nodes.find(LiveKey{window, id.index, id.generation});
    return it == live_nodes.end() ? nullptr : &nodes[it->second];
  }

  // 7-6: every dg_theme_t this app has ever loaded (append-only, the same
  // shape `nodes`/`windows` already are), and which one (if any) is
  // currently active - dg_app_set_theme()'s own state. A theme that is
  // never made active still lives here; nothing about loading one commits
  // an app to using it.
  std::vector<std::unique_ptr<ThemeImpl>> themes;
  ThemeImpl* active_theme = nullptr;

  // dg_poll_events()'s queue - design.md section 5.8 decision 2's mandatory
  // dequeue mode: every dg::Event the runtime queued, converted to a
  // dg_event (drain_events()), drained by poll_events(); never delivered
  // any other way (dg_set_event_callback is this ABI's own declined item -
  // see abi/drawgui.def.toml's own header).
  std::vector<dg_event> pending_events;

  // dg_app_set_command_icon(): menu command -> icon (the app holds one reference each).
  std::unordered_map<std::int32_t, dg::ImageId> command_icons;

  // Strings of DROP/FILE_DIALOG events (dg_event::item_key tokens), alive until
  // the poll_events() call after the one that handed the event out.
  std::uint64_t next_text_token = 1;
  std::unordered_map<std::uint64_t, std::vector<std::string>> event_texts;
  std::vector<std::uint64_t> texts_handed_out;

  // Async image requests: token -> node slot index.
  std::uint64_t next_image_token = 1;
  std::unordered_map<std::uint64_t, std::size_t> image_requests;
  // ABI 0.7: dg_app_load_image_ex(DG_IMAGE_LOAD_ASYNC) requests (token == the id returned).
  std::unordered_set<std::uint64_t> app_image_requests;
};

// Drops the references a node holds for its rows/cells/items/row-action icons.
inline void drop_row_images(AppImpl& impl, NodeSlot& slot) {
  for (const dg::ImageId id : slot.row_refs) {
    (void)impl.app.images().release(id);
  }
  slot.row_refs.clear();
  for (const dg::ImageId id : slot.action_refs) {
    (void)impl.app.images().release(id);
  }
  slot.action_refs.clear();
  if (slot.icon_ref.is_valid()) {
    (void)impl.app.images().release(slot.icon_ref);
    slot.icon_ref = dg::ImageId{};
  }
}

}  // namespace dg::abi
