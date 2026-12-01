// HiDPI: layout stays in logical pixels while the framebuffer is device
// pixels (design.md 5.4.9). Scale is injected with DRAWGUI_SCALE /
// Window::set_scale_override() because the dummy video driver has density 1.

#include <cstdlib>
#include <optional>
#include <vector>

#include <doctest/doctest.h>

#include "drawgui/graphics/raster_surface.h"
#include "drawgui/render/render_tree.h"
#include "drawgui/abi/drawgui.h"
#include "dg_test_env.h"
#include "runtime_fixture.h"

namespace {

dg::Color pixel(const dg::PixelView& view, int x, int y) {
  const std::size_t offset =
      (static_cast<std::size_t>(y) * view.row_bytes) + (static_cast<std::size_t>(x) * 4);
  return dg::Color::rgba(view.pixels[offset + 2], view.pixels[offset + 1], view.pixels[offset]);
}

}  // namespace

TEST_SUITE("hidpi") {
  TEST_CASE("RenderTree at scale 2 paints crisp device-pixel edges from logical geometry") {
    dg::TreeSpec spec;
    spec.viewport = dg::PixelSize{20, 10};
    spec.background.fill = dg::Color::from_argb(0xFFFFFFFF);
    dg::RenderTree tree{spec};
    dg::NodeStyle style;
    style.fill = dg::Color::from_argb(0xFF0000FF);
    (void)tree.add_child(dg::RenderTree::root(), dg::PixelRect{5, 2, 3, 4}, style);
    tree.set_scale(2.0F);

    std::optional<dg::RasterSurface> surface = dg::RasterSurface::create(40, 20);
    REQUIRE(surface.has_value());
    tree.repaint_full(*surface);
    const dg::PixelView view = surface->peek_pixels();
    REQUIRE(view.pixels != nullptr);

    // logical x 5..8 / y 2..6  ->  device x 10..16 / y 4..12, no blended edge.
    CHECK(pixel(view, 9, 5) == dg::Color::from_argb(0xFFFFFFFF));
    CHECK(pixel(view, 10, 5) == dg::Color::from_argb(0xFF0000FF));
    CHECK(pixel(view, 15, 11) == dg::Color::from_argb(0xFF0000FF));
    CHECK(pixel(view, 16, 11) == dg::Color::from_argb(0xFFFFFFFF));
    CHECK(pixel(view, 12, 3) == dg::Color::from_argb(0xFFFFFFFF));
    CHECK(pixel(view, 12, 12) == dg::Color::from_argb(0xFFFFFFFF));

    // A logical damage rect maps outward to device pixels.
    const dg::PixelRect device = dg::to_device_rect(dg::PixelRect{5, 2, 3, 4}, 2.0F);
    CHECK(device.x == 10);
    CHECK(device.width == 6);
    const dg::PixelRect fractional = dg::to_device_rect(dg::PixelRect{1, 1, 1, 1}, 1.5F);
    CHECK(fractional.x == 1);
    CHECK(fractional.right() == 3);
  }

  TEST_CASE("window at forced scale: device framebuffer, logical layout, mapped input") {
    DG_SET_ENV("DRAWGUI_SCALE", "2");
    runtime_test::Rt rt(300, 200);
    DG_SET_ENV("DRAWGUI_SCALE", "");

    CHECK(rt.win->scale() == doctest::Approx(2.0F));
    const auto drawable = rt.win->drawable_size();
    REQUIRE(drawable.has_value());
    CHECK(drawable.value().width == 600);
    CHECK(drawable.value().height == 400);
    CHECK(rt.win->layout().render().viewport() == dg::PixelSize{300, 200});
    CHECK(rt.win->layout().render().scale() == doctest::Approx(2.0F));
    CHECK(rt.bounds(rt.root) == dg::PixelRect{0, 0, 300, 200});

    const dg::NodeId button = rt.add(dg::NodeKind::kButton);
    rt.set(button, DG_PROP_WIDTH, dg::PropValue::length(100));
    rt.set(button, DG_PROP_HEIGHT, dg::PropValue::length(40));
    (void)rt.pump(2);
    CHECK(rt.bounds(button).width == 100);  // logical, not 200
    CHECK(rt.bounds(button).height == 40);

    // A click at DEVICE (2*50, 2*20) is logical (50, 20): inside the button.
    rt.press(100, 40);
    bool clicked = false;
    for (const dg::Event& event : rt.pump(2)) {
      clicked = clicked || dg::event_as<dg::events::ClickEvent>(event) != nullptr;
    }
    CHECK(clicked);

    // Device (250, 150) = logical (125, 75): outside the 100x40 button.
    rt.press(250, 150);
    for (const dg::Event& event : rt.pump(2)) {
      CHECK(dg::event_as<dg::events::ClickEvent>(event) == nullptr);
    }
  }

  TEST_CASE("scale change re-renders: framebuffer follows, logical size does not") {
    runtime_test::Rt rt(300, 200);
    CHECK(rt.win->scale() == doctest::Approx(1.0F));
    for (const float scale : {1.5F, 2.0F, 1.0F}) {
      rt.win->set_scale_override(scale);
      (void)rt.pump(3);
      CHECK(rt.win->scale() == doctest::Approx(scale));
      const auto drawable = rt.win->drawable_size();
      REQUIRE(drawable.has_value());
      CHECK(drawable.value().width == static_cast<int>(300 * scale));
      CHECK(drawable.value().height == static_cast<int>(200 * scale));
      CHECK(rt.win->layout().render().viewport() == dg::PixelSize{300, 200});
      CHECK(rt.win->layout().render().scale() == doctest::Approx(scale));
    }
  }

  TEST_CASE("dg_window_get_scale reports the scale and rejects null / bad handle") {
    dg::set_dummy_driver();
    DG_SET_ENV("DRAWGUI_SCALE", "1.5");
    dg_app_t* app = dg_app_create(nullptr);
    REQUIRE(app != nullptr);
    dg_window_opts opts{};
    opts.size = sizeof(opts);
    opts.title = "scale";
    opts.width = 200;
    opts.height = 100;
    dg_window_t* window = dg_window_create(app, &opts);
    DG_SET_ENV("DRAWGUI_SCALE", "");
    REQUIRE(window != nullptr);
    float scale = 0.0F;
    CHECK(dg_window_get_scale(window, &scale) == DG_ERR_OK);
    CHECK(scale == doctest::Approx(1.5F));
    CHECK(dg_window_get_scale(window, nullptr) == DG_ERR_INVALID_ARGUMENT);
    CHECK(dg_window_get_scale(nullptr, &scale) == DG_ERR_INVALID_HANDLE);
    dg_app_destroy(app);
  }
}
