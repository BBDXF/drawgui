// ABI 0.47: the GL texture seam under the dummy video driver - a window whose
// backend is the CPU path. Every GL call on such a window answers
// DG_ERR_UNSUPPORTED (the caller falls back to dg_node_set_image_rgba()), the
// node stays defined, the release callback fires on the failed call, and the
// event registry knows DG_EVENT_RENDERER_CHANGED. The GL side of the seam
// (a real texture, the wrap, the degrade event) is validated by the
// display-gated example (examples/11_gl_texture), not here: the dummy driver
// rejects GL windows, so no real context exists in this process.

#include <doctest/doctest.h>
#include <cstdint>
#include <cstring>
#include <string>

#include "dg_test_env.h"
#include "drawgui/abi/drawgui.h"

namespace {

struct GlTex {
  dg_app_t* app = nullptr;
  dg_window_t* window = nullptr;
  dg_node_t* root = nullptr;

  GlTex() {
    dg::set_dummy_driver();
    app = dg_app_create(nullptr);
    REQUIRE(app != nullptr);
    dg_window_opts opts{};
    opts.size = sizeof(opts);
    opts.title = "gl texture";
    opts.width = 200;
    opts.height = 160;
    window = dg_window_create(app, &opts);
    REQUIRE(window != nullptr);
    root = dg_node_create(app, DG_NODE_TYPE_BOX);
    REQUIRE(dg_window_set_root(window, root) == DG_ERR_OK);
  }
  GlTex(const GlTex&) = delete;
  GlTex& operator=(const GlTex&) = delete;
  ~GlTex() { dg_app_destroy(app); }

  dg_node_t* add(dg_node_t* parent, std::uint16_t type) const {
    dg_node_t* created = dg_node_create(app, type);
    REQUIRE(created != nullptr);
    REQUIRE(dg_node_insert_before(parent, created, nullptr) == DG_ERR_OK);
    return created;
  }
};

// The release callback's counter: passed as `user`, so every call names its
// own without a global that a failing test could leave behind.
struct ReleaseCount {
  int calls = 0;
};

void count_release(void* user) {
  auto* count = static_cast<ReleaseCount*>(user);
  ++count->calls;
}

}  // namespace

TEST_SUITE("gl texture seam") {
  TEST_CASE("dg_window_gl_info: a dummy-driver window is the CPU backend") {
    GlTex t;
    dg_gl_info info{};
    info.size = static_cast<std::uint32_t>(sizeof(dg_gl_info));
    REQUIRE(dg_window_gl_info(t.window, &info) == DG_ERR_OK);
    CHECK(info.backend == DG_GL_BACKEND_CPU);
    CHECK(info.flavor == DG_GL_FLAVOR_UNKNOWN);
    CHECK(info.size == sizeof(dg_gl_info));

    // A null out is refused; a null window handle is refused.
    CHECK(dg_window_gl_info(t.window, nullptr) == DG_ERR_INVALID_ARGUMENT);
    CHECK(dg_window_gl_info(nullptr, &info) == DG_ERR_INVALID_HANDLE);
  }

  TEST_CASE("dg_node_set_image_gl_texture: a CPU window answers unsupported") {
    GlTex t;
    dg_node_t* image = t.add(t.root, DG_NODE_TYPE_IMAGE);

    // The designed fallback path: unsupported here means "push frames with
    // dg_node_set_image_rgba() instead" - and the node must still be defined
    // afterwards, which the rgba push proves.
    CHECK(dg_node_set_image_gl_texture(image, 7, 64, 32, DG_GL_ORIGIN_TOP_LEFT, nullptr,
                                       nullptr) == DG_ERR_UNSUPPORTED);
    CHECK(dg_node_set_image_gl_texture(image, 7, 64, 32, DG_GL_ORIGIN_BOTTOM_LEFT, nullptr,
                                       nullptr) == DG_ERR_UNSUPPORTED);

    const std::uint8_t pixels[2 * 3 * 4] = {255, 0, 0,   255, 0,   255, 0,   255,
                                            0,   0, 255, 255, 255, 255, 0,   255,
                                            0,   0, 0,   255, 128, 128, 128, 255};
    REQUIRE(dg_node_set_image_rgba(image, pixels, 2, 3, 8, DG_PIXEL_FORMAT_RGBA8888) ==
            DG_ERR_OK);

    // A node that is neither IMAGE nor BOX is refused the same way.
    dg_node_t* button = t.add(t.root, DG_NODE_TYPE_BUTTON);
    CHECK(dg_node_set_image_gl_texture(button, 7, 64, 32, DG_GL_ORIGIN_TOP_LEFT, nullptr,
                                       nullptr) == DG_ERR_UNSUPPORTED);
  }

  TEST_CASE("dg_node_set_image_gl_texture: bad arguments and the failed-call release") {
    GlTex t;
    dg_node_t* image = t.add(t.root, DG_NODE_TYPE_IMAGE);

    ReleaseCount none{};
    CHECK(dg_node_set_image_gl_texture(image, 0, 64, 32, DG_GL_ORIGIN_TOP_LEFT, &count_release,
                                       &none) == DG_ERR_INVALID_ARGUMENT);
    CHECK(none.calls == 1);  // the failed call owns the release

    CHECK(dg_node_set_image_gl_texture(image, 7, 0, 32, DG_GL_ORIGIN_TOP_LEFT, nullptr,
                                       nullptr) == DG_ERR_INVALID_ARGUMENT);
    CHECK(dg_node_set_image_gl_texture(image, 7, 64, -1, DG_GL_ORIGIN_TOP_LEFT, nullptr,
                                       nullptr) == DG_ERR_INVALID_ARGUMENT);
    CHECK(dg_node_set_image_gl_texture(image, 7, 64, 32, 99, nullptr, nullptr) ==
          DG_ERR_INVALID_ARGUMENT);

    // Still unsupported-with-release on the CPU window: exactly one fire.
    ReleaseCount once{};
    CHECK(dg_node_set_image_gl_texture(image, 7, 64, 32, DG_GL_ORIGIN_BOTTOM_LEFT,
                                       &count_release, &once) == DG_ERR_UNSUPPORTED);
    CHECK(once.calls == 1);
  }

  TEST_CASE("dg_gl_get_proc_address: safe under the dummy driver") {
    GlTex t;
    (void)t;
    // No GL context is current in this process: an unknown name resolves to
    // null, a null name is refused the same way, and neither crashes.
    CHECK(dg_gl_get_proc_address("dg_test_no_such_gl_entry_point") == nullptr);
    CHECK(dg_gl_get_proc_address(nullptr) == nullptr);
  }

  TEST_CASE("the event registry knows renderer_changed") {
    GlTex t;
    (void)t;
    const char* name = dg_event_name(DG_EVENT_RENDERER_CHANGED);
    REQUIRE(name != nullptr);
    CHECK(std::strcmp(name, "renderer_changed") == 0);
    CHECK(dg_event_by_name("renderer_changed") ==
          static_cast<std::int32_t>(DG_EVENT_RENDERER_CHANGED));
  }
}