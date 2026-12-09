// NodeKind::kScrollView: a clipping viewport whose children live in a
// composed content node, with overlay scrollbars (one or two axes).

#include "app/components/components.h"
#include "app/internal.h"
#include "app/style_layer.h"

namespace dg::app_detail {
namespace {

constexpr int kScrollViewWidth = 240;
constexpr int kScrollViewHeight = 160;

}  // namespace

// DG_PROP_SCROLL_AXIS / OVERFLOW_X / OVERFLOW_Y on a scroll view: the widget's
// axis follows the layout's, the content's direction follows the axis.
void follow_scroll_axis(WinState& window, const NodeRecord& record) {
  const dg::BoxStyle own = window.tree.box(record.id);
  const dg::ScrollAxis axis = own.scroll_axis;
  dg::Widget updated = window.widgets.at(record.id);
  updated.scroll_axis = axis;
  updated.scroll_always = own.scroll_always;
  window.widgets.attach(record.id, updated);
  dg::BoxStyle content = window.tree.box(record.content);
  const bool wraps = dg::wraps_children(content.kind);
  if (axis == dg::ScrollAxis::kHorizontal) {
    content.kind = wraps ? dg::LayoutKind::kWrapRow : dg::LayoutKind::kRow;
  } else {
    content.kind = wraps ? dg::LayoutKind::kWrapColumn : dg::LayoutKind::kColumn;
  }
  window.tree.set_box(record.content, content);
  window.tree.render().set_scroll_offset(record.id, dg::PixelPoint{0, 0});
  window.relaid = true;
}

namespace components {

// A clipping kLeaf viewport. The scrollbars overlay its edges and (ABI 0.43, by default) a
// gutter of size.scrollbar is reserved on the scrolling axes, so content never sits under them.
void scroll_view_defaults(const WinState& /*window*/, dg::BoxStyle& box, dg::NodeStyle& style) {
  box.kind = dg::LayoutKind::kLeaf;
  box.width = kScrollViewWidth;
  box.height = kScrollViewHeight;
  box.scroll_axis = dg::ScrollAxis::kVertical;
  style.overflow = dg::Overflow::kClip;
  box.scrollbar_gutter = true;  // ABI 0.43: the bar's strip is reserved (DG_PROP_SCROLLBAR_GUTTER)
  style.scrollbar_gutter = true;
}

void compose_overlay_scrollbars(WinState& window, dg::NodeId owner, bool both) {
  const auto make = [&](bool secondary) {
    const dg::NodeId track = window.tree.add_child(owner, dg::BoxStyle{}, dg::NodeStyle{});
    const dg::NodeId thumb = window.tree.add_child(track, dg::BoxStyle{}, dg::NodeStyle{});
    if (secondary) {
      window.widgets.attach_scrollbar_x(window.tree.render(), owner, track, thumb);
    } else {
      window.widgets.attach_scrollbar(window.tree.render(), owner, track, thumb);
    }
    for (const dg::NodeId part : {track, thumb}) {
      dg::Widget w = window.widgets.at(part);
      w.styled = true;  // painted by the style engine (`.scrollbar` / `.thumb`)
      window.widgets.attach(part, w);
    }
    style_register(window, track, "Bar");
    window.style->add_class(track, secondary ? "scrollbar horizontal" : "scrollbar vertical");
    style_register(window, thumb, "Bar");
    window.style->add_class(thumb, "thumb");
  };
  make(false);
  if (both) {
    make(true);
  }
}

void compose_scroll_view(WinState& window, NodeRecord& record) {
  const dg::NodeId new_id = record.id;
  // The content node every caller child goes into (create()), then the
  // scrollbars, added last so they paint on top.
  dg::BoxStyle content_box;
  content_box.kind = dg::LayoutKind::kColumn;
  record.content = window.tree.add_child(new_id, content_box, dg::NodeStyle{});
  dg::Widget widget;
  widget.kind = dg::WidgetKind::kScrollView;
  widget.scroll_axis = dg::ScrollAxis::kVertical;
  widget.scroll_content = record.content;
  window.widgets.attach(new_id, widget);
  compose_overlay_scrollbars(window, new_id, /*both=*/true);
  window.relaid = true;
}

}  // namespace components
}  // namespace dg::app_detail
