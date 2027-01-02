// A GL-texture image node's place in the frame, for the GL presenter.
//
// The UI tree is painted on a CPU raster surface. A node whose image is an
// externally owned GL texture (dg_node_set_image_gl_texture) is never drawn
// into that surface - reading a GPU texture back to the CPU every frame would
// stall the UI thread on the producer's GPU work. Instead the raster paint
// leaves a transparent hole where the node's image lands, and the GL
// presenter draws the texture UNDER the finished UI frame, at the place this
// record describes. All rectangles are LOGICAL pixels (multiply by `scale`
// for device pixels); the type names no graphics library so the window layer
// stays ignorant of how the tree was painted.
#ifndef DRAWGUI_RENDER_VIDEO_LAYER_H
#define DRAWGUI_RENDER_VIDEO_LAYER_H

#include <cstdint>

#include "drawgui/base/pixel_geometry.h"
#include "drawgui/graphics/types.h"

namespace dg {

struct VideoLayer {
  std::uint32_t texture = 0;  // GL texture name, owned by the producer
  int width = 0;              // texture size in pixels
  int height = 0;
  bool bottom_left = false;   // texture origin (mpv renders bottom-left)

  // Where the image lands inside the node (after ImageFit), logical pixels.
  float dst_x = 0;
  float dst_y = 0;
  float dst_w = 0;
  float dst_h = 0;

  // The node's own box and corner radii (the image respects them), and the
  // intersection of every clipping ancestor's box, all logical pixels.
  PixelRect node;
  Radii radii;
  PixelRect clip;

  float scale = 1.0F;  // device pixels per logical pixel
};

}  // namespace dg

#endif
