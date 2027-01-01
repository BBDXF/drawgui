# ============================================================================
# examples/probe_gl - the standalone GPU presenter probe.
#
# NOT part of examples/CMakeLists.txt's example set and NOT built by default:
# the root CMakeLists adds this directory only with -DDRAWGUI_BUILD_GPU_PROBE=
# ON, because the probe is a decision tool for the GPU->CPU fallback work, not
# a shipping example. It links SDL3 + the prebuilt Skia directly (no drawgui,
# no window_manager) so it can answer "can this host present via GL, and can a
# window switch presenters at runtime?" without the rest of the tree in the
# way. See probe_gl.cpp's header for the exit-code table.
# ============================================================================

add_executable(drawgui_probe_gl probe_gl.cpp)
set_target_properties(drawgui_probe_gl PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/examples")
target_link_libraries(drawgui_probe_gl PRIVATE
  skia2::skia2
  ${DRAWGUI_SDL3_LINK_TARGET}
  drawgui_warnings
  drawgui_sanitizers)

# The probe calls glReadPixels/glBindFramebuffer/etc. directly. skia2 only
# guarantees opengl32 on Windows (via its own interface link); on Linux the
# GL loader has to be named here.
if(NOT WIN32)
  find_package(OpenGL REQUIRED)
  target_link_libraries(drawgui_probe_gl PRIVATE OpenGL::GL)
endif()