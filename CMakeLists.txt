# ============================================================================
# drawgui - a lightweight self-drawn GUI kernel.
#
# Current phase: P0 (design.md section 9) - build system, CPU raster path,
# and the golden-image pipeline. No GPU, text, windowing, layout, widgets,
# theming, C ABI or JS yet; those are P1 and later.
# ============================================================================

cmake_minimum_required(VERSION 3.24)

# C, alongside CXX, as of 6-3: examples/01_hello_c is compiled by a real C
# compiler, not a C++ one told to accept .c files - that distinction is the
# whole of what proves drawgui.h is C-compilable rather than merely C-shaped.
project(drawgui
  VERSION 0.6.8
  DESCRIPTION "A self-drawn GUI kernel embeddable through a C ABI"
  LANGUAGES CXX C)

# design.md section 3.1: C++20 is the baseline, chosen for cross-platform
# determinism. C++23 library features are deliberately unused - Android NDK
# and Xcode libc++ support for them is uneven, and this project would find
# out at the worst possible moment.
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(DRAWGUI_IS_TOP_LEVEL OFF)
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
  set(DRAWGUI_IS_TOP_LEVEL ON)
endif()

option(DRAWGUI_BUILD_TESTS "Build the drawgui test suite" ${DRAWGUI_IS_TOP_LEVEL})
option(DRAWGUI_BUILD_EXAMPLES "Build the drawgui examples" ${DRAWGUI_IS_TOP_LEVEL})
option(DRAWGUI_WERROR "Treat compiler warnings as errors" ON)
option(DRAWGUI_BUILD_QJS "Build the QuickJS host (drawgui_qjs) and its dg bindings (fetches quickjs-ng)" ON)
option(DRAWGUI_REQUIRE_SDL3 "Fail configuration if SDL3 is not found (release/CI builds)" OFF)

# The GPU presenter probe (examples/probe_gl): a standalone SDL3 + Skia binary
# that answers "can this host present via GL (GLES3 or desktop), and can a
# window switch presenters at runtime?" for the GPU->CPU fallback decision.
# Off by default - it is a decision tool, not part of the normal build.
option(DRAWGUI_BUILD_GPU_PROBE "Build the standalone GPU presenter probe (examples/probe_gl)" OFF)

# libskia2's windows-x64-msvc tarball is a Release build that links the
# dynamic CRT (/MD). MSVC's default for a Debug config is /MDd, which
# mismatches Skia's /MD and fails every target at link time with LNK2038
# ("RuntimeLibrary 'MD_DynamicRelease' doesn't match 'MDd_DynamicDebug'").
# Skia publishes no Debug tarball, so force the whole tree onto /MD in every
# config rather than have the Debug job rebuild against a runtime that the one
# third-party static archive cannot be relinked against.
if(MSVC)
  set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreadedDLL")
endif()

# design.md section 7 (constraint C4): ASan + UBSan run the test suite. OFF by
# default - the instrumented build is roughly 2x slower and its binaries are
# not what ships, so it is a deliberate extra run rather than the normal one.
option(DG_SANITIZE "Build first-party code with AddressSanitizer + UndefinedBehaviorSanitizer" OFF)

# Always emit compile_commands.json: clang-tidy and editor tooling need it,
# and design.md section 7 puts the linter in CI from the start (constraint C4).
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_LIST_DIR}/cmake")

include(${CMAKE_CURRENT_LIST_DIR}/cmake/GenerateProps.cmake)
include(${CMAKE_CURRENT_LIST_DIR}/cmake/GenerateTheme.cmake)
include(${CMAKE_CURRENT_LIST_DIR}/cmake/GenerateAbi.cmake)
include(${CMAKE_CURRENT_LIST_DIR}/cmake/GenerateShortcuts.cmake)
include(${CMAKE_CURRENT_LIST_DIR}/cmake/FetchSkia2.cmake)

# --- Warning configuration --------------------------------------------------

# An interface target rather than global flags, so that only first-party code
# is held to this standard. Skia's headers are attached as SYSTEM includes and
# are exempt - GCC warns about clang's `reinitializes` attribute in
# SkTemplates.h, which is not something this project can fix.
add_library(drawgui_warnings INTERFACE)
if(MSVC)
  target_compile_options(drawgui_warnings INTERFACE /W4 /permissive- /utf-8)
  if(DRAWGUI_WERROR)
    target_compile_options(drawgui_warnings INTERFACE /WX)
  endif()
else()
  target_compile_options(drawgui_warnings INTERFACE
    -Wall -Wextra -Wpedantic
    -Wshadow -Wnon-virtual-dtor -Wold-style-cast -Wcast-align
    -Wunused -Woverloaded-virtual -Wconversion -Wsign-conversion
    -Wdouble-promotion)
  if(DRAWGUI_WERROR)
    target_compile_options(drawgui_warnings INTERFACE -Werror)
  endif()
endif()

# --- Sanitizer configuration ------------------------------------------------

# design.md section 7 requires ASan + UBSan over the test suite. This is a
# second interface target rather than more flags on drawgui_warnings, because
# the two do different jobs: warnings only change diagnostics, whereas these
# change the emitted code, add a runtime, and - the part that is easy to get
# wrong - must appear on the LINK line as well as the compile line. A target
# compiled with -fsanitize=address but linked without it fails on undefined
# __asan_* symbols, which reads as a mysterious linker error rather than as
# the misconfiguration it is. Hence both target_compile_options and
# target_link_options below, from one list, so they cannot drift.
#
# Like drawgui_warnings it is attached per-target rather than set globally:
# Skia is a prebuilt archive with no instrumentation, and only first-party
# code is being held to this standard. ASan is designed to link against
# uninstrumented code, so the mix works; tests/CMakeLists.txt records what was
# measured about the one boundary where it is known to need help.
#
# The target always exists so that every first-party target can link it
# unconditionally; when DG_SANITIZE is OFF it carries nothing at all.
add_library(drawgui_sanitizers INTERFACE)

if(DG_SANITIZE)
  if(MSVC)
    # /fsanitize=address exists on MSVC but there is no UBSan, so the half
    # this build would get is not what section 7 asks for. Fail loudly rather
    # than quietly delivering a weaker check under the same option name.
    message(FATAL_ERROR
      "DG_SANITIZE is not supported under MSVC: MSVC has no UndefinedBehaviorSanitizer, "
      "and an ASan-only build under this option name would misrepresent what ran.")
  endif()

  set(_dg_sanitize_flags
    -fsanitize=address
    -fsanitize=undefined
    # The load-bearing flag. Without it UBSan prints its diagnostic and lets
    # the program carry on, the test exits 0, and CI stays green over code
    # that is undefined. design.md sections 5.4.7 and 5.17.5 both choose loud
    # failure over quiet wrongness; a sanitizer that only warns is the
    # opposite of that.
    -fno-sanitize-recover=undefined
    # The one sub-check that is switched off, and it is switched off because
    # it cannot work here rather than because it is noisy. -fsanitize=vptr
    # emits a `typeinfo for T` reference at every polymorphic dereference; the
    # prebuilt Skia archive is compiled without RTTI, so `SkCanvas` has no
    # typeinfo and the sanitized link fails outright with
    # `undefined reference to 'typeinfo for SkCanvas'`. First-party code
    # declares no virtual function, no dynamic_cast and no typeid anywhere
    # (design.md section 5.15.3 stores render-object state as plain fields),
    # so this check has nothing of ours to inspect in the first place. Revisit
    # if drawgui ever grows a polymorphic type of its own.
    -fno-sanitize=vptr
    # Without a frame pointer the reports still arrive, but their stack traces
    # degrade to a handful of frames and stop naming the caller that matters.
    -fno-omit-frame-pointer
    # Line numbers in those traces, independent of CMAKE_BUILD_TYPE. A
    # sanitized Release run is worth having and is useless without this.
    -g)

  target_compile_options(drawgui_sanitizers INTERFACE ${_dg_sanitize_flags})
  target_link_options(drawgui_sanitizers INTERFACE ${_dg_sanitize_flags})
  # Keep Skia's headers on the archive's (uninstrumented) ABI; see the header.
  target_compile_options(drawgui_sanitizers INTERFACE
    "$<$<COMPILE_LANGUAGE:CXX>:SHELL:-include ${CMAKE_CURRENT_SOURCE_DIR}/cmake/skia_uninstrumented_asan.h>")

  message(STATUS "Sanitizers: ASan + UBSan (non-recovering) on first-party code")
endif()

# --- SDL3 -------------------------------------------------------------------

# Discovered rather than required. src/platform/sdl3/ and examples/08_platform
# are its only consumers, and a host without SDL3 should still be able
# to build and test the CPU raster path and the golden images.
#
# Discovery is two-pronged. On Linux SDL3 ships a pkg-config file (sdl3.pc)
# and that is the canonical way to find it. On Windows pkg-config is not the
# convention: SDL3 installs a CMake package (SDL3Config.cmake, exporting
# SDL3::SDL3), typically via vcpkg. Either path sets DRAWGUI_HAVE_SDL3; the
# link target below is whichever was found.
#
# This is not the "a check that passes by having nothing to check" trap: a
# target either builds or does not, and there is no test entry whose verdict
# could be faked by its absence. The status line below says which way it went,
# on every configure, so a missing SDL3 is visible rather than inferred.
set(DRAWGUI_HAVE_SDL3 OFF)
set(DRAWGUI_SDL3_LINK_TARGET "")

find_package(PkgConfig QUIET)
if(PkgConfig_FOUND)
  pkg_check_modules(DRAWGUI_SDL3 QUIET IMPORTED_TARGET sdl3)
  if(DRAWGUI_SDL3_FOUND)
    set(DRAWGUI_HAVE_SDL3 ON)
    set(DRAWGUI_SDL3_LINK_TARGET PkgConfig::DRAWGUI_SDL3)
  endif()
endif()

# Windows/other pkg-config-less hosts: fall back to the official CMake
# package (SDL3::SDL3). find_package(SDL3) is harmless on Linux where the
# pkg-config path already won - this branch only runs if the one above did
# not. A host with neither SDL3 source is skipped, not failed.
if(NOT DRAWGUI_HAVE_SDL3)
  find_package(SDL3 QUIET)
  if(SDL3_FOUND AND TARGET SDL3::SDL3)
    set(DRAWGUI_HAVE_SDL3 ON)
    set(DRAWGUI_SDL3_LINK_TARGET SDL3::SDL3)
  endif()
endif()

if(DRAWGUI_HAVE_SDL3)
  message(STATUS
    "SDL3 found (${DRAWGUI_SDL3_LINK_TARGET}): building the multi-window backend and examples/08_platform")
else()
  if(DRAWGUI_REQUIRE_SDL3)
    message(FATAL_ERROR
      "SDL3 not found (pkg-config sdl3 / find_package(SDL3)) but DRAWGUI_REQUIRE_SDL3 is ON")
  endif()
  message(STATUS
    "SDL3 not found (pkg-config sdl3 / find_package(SDL3)): skipping the multi-window backend and "
    "examples/08_platform")
endif()

# --- The library ------------------------------------------------------------

# Resource packs: miniz (vendored, pinned - third_party/miniz-3.0.2/VERSION.txt) and the
# builtin pack (fluent2 theme + curated icons) generated into a byte array.
find_package(Python3 3.11 REQUIRED COMPONENTS Interpreter)
set(DRAWGUI_BUILTIN_PACK_CPP "${CMAKE_BINARY_DIR}/generated/builtin_pack.cpp")
set(DRAWGUI_BUILTIN_PACK_ZIP "${CMAKE_BINARY_DIR}/generated/drawgui-builtin.dgpack")
file(GLOB DRAWGUI_BUILTIN_ICONS CONFIGURE_DEPENDS ${CMAKE_CURRENT_LIST_DIR}/icons/fluent/*.svg ${CMAKE_CURRENT_LIST_DIR}/icons/fluent/filled/*.svg)
add_custom_command(
  OUTPUT "${DRAWGUI_BUILTIN_PACK_CPP}" "${DRAWGUI_BUILTIN_PACK_ZIP}"
  COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_BINARY_DIR}/generated"
  COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_LIST_DIR}/tools/gen_builtin_pack.py
          --root ${CMAKE_CURRENT_LIST_DIR} --out "${DRAWGUI_BUILTIN_PACK_CPP}"
          --zip "${DRAWGUI_BUILTIN_PACK_ZIP}"
  DEPENDS ${CMAKE_CURRENT_LIST_DIR}/tools/gen_builtin_pack.py ${CMAKE_CURRENT_LIST_DIR}/themes/builtin/theme.json
          ${DRAWGUI_BUILTIN_ICONS} ${CMAKE_CURRENT_LIST_DIR}/CMakeLists.txt
  COMMENT "Generating the builtin resource pack")
set(DRAWGUI_MINIZ_C ${CMAKE_CURRENT_LIST_DIR}/third_party/miniz-3.0.2/miniz.c)
if(MSVC)
  set_source_files_properties(${DRAWGUI_MINIZ_C} PROPERTIES COMPILE_OPTIONS "/w")
else()
  set_source_files_properties(${DRAWGUI_MINIZ_C} PROPERTIES COMPILE_OPTIONS "-w")
endif()

add_library(drawgui_core OBJECT
  src/res/respack.cpp
  ${DRAWGUI_MINIZ_C}
  "${DRAWGUI_BUILTIN_PACK_CPP}"
  src/anim/animation_engine.cpp
  src/anim/clock.cpp
  src/anim/curve.cpp
  src/graphics/canvas.cpp
  src/graphics/raster_surface.cpp
  src/layout/box_layout.cpp
  src/layout/layout_tree.cpp
  src/props/node_props.cpp
  src/render/clip_shape.cpp
  src/render/damage.cpp
  src/render/font_catalog.cpp
  src/render/font_fallback.cpp
  src/render/grapheme.cpp
  src/render/hit_test.cpp
  src/render/image_catalog.cpp
  src/render/node_lifecycle.cpp
  src/render/paragraph.cpp
  src/render/paragraph_build.cpp
  src/render/paragraph_runs.cpp
  src/render/render_tree.cpp
  src/render/skia_paint.cpp
  src/render/tree_paint.cpp
  src/shortcuts/action_scopes.cpp
  src/shortcuts/chord.cpp
  src/shortcuts/keyboard_scroll.cpp
  src/shortcuts/router.cpp
  src/theme/mini_json.cpp
  src/theme/theme.cpp
  src/theme/theme_bindings.cpp
  src/theme/theme_loader.cpp
  src/theme/theme_package.cpp
  src/widget/click_counter.cpp
  src/widget/cursor.cpp
  src/widget/focus.cpp
  src/widget/interaction.cpp
  src/widget/tooltip.cpp
  src/widget/text_area.cpp
  src/widget/text_edit.cpp
  src/widget/widget_set.cpp)

if(DRAWGUI_HAVE_SDL3)
  # The GL seam: image_catalog.cpp's adopt_gl_texture() (ABI 0.47) wraps an
  # externally-owned texture and needs the GL headers; named here so a
  # no-SDL3 build compiles the catalog without them (adopt_gl_texture() then
  # answers an ImageError - see its declaration).
  target_compile_definitions(drawgui_core PRIVATE DRAWGUI_HAVE_GL)
  target_sources(drawgui_core PRIVATE
    src/platform/sdl3/window_manager.cpp
    src/window/popup_host.cpp

    # The popup components (Menu/Dropdown/Tooltip/Dialog) are built on
    # PopupHost, so they need the same WindowManager-backed build.
    src/app/style_layer.cpp
    src/style/style.cpp
    src/ui/control_visuals.cpp
    src/ui/dialog.cpp
    src/ui/dropdown.cpp
    src/ui/menu.cpp
    src/ui/progress_bar.cpp
    src/ui/row_list.cpp
    src/ui/table.cpp
    src/ui/tabs.cpp
    src/ui/tooltip_popup.cpp
    src/ui/tree_view.cpp
    src/ui/ui_context.cpp
    src/ui/ui_visuals.cpp

    # 8-4's clipboard consumer: apply_clipboard_action() calls
    # WindowManager::set_clipboard_text()/get_clipboard_text() directly,
    # the same WindowManager-dependency reason popup_host.cpp sits in this
    # SDL3-gated block rather than beside keyboard_scroll.cpp above (which
    # needs no WindowManager at all).
    src/shortcuts/clipboard_actions.cpp

    # The C++ runtime (dg::App / dg::Window): one WindowManager-backed app,
    # its windows' widgets and src/ui components, and the event pump. The C
    # ABI below is a thin shell over it.
    src/app/animation.cpp
    src/app/app.cpp
    src/app/chrome.cpp
    src/app/focus.cpp
    src/app/keys.cpp
    src/app/pointer.cpp
    src/app/pump.cpp
    src/app/shortcuts.cpp
    src/app/theme.cpp
    src/app/window.cpp
    src/app/components/basic.cpp
    src/app/components/dispatch.cpp
    src/app/components/dropdown.cpp
    src/app/components/editors.cpp
    src/app/components/list.cpp
    src/app/components/menubar.cpp
    src/app/components/popups.cpp
    src/app/components/progress.cpp
    src/app/components/slider_radio.cpp
    src/app/components/scroll_view.cpp
    src/app/components/table.cpp
    src/app/components/tabs.cpp
    src/app/components/tree.cpp)

  # PRIVATE for the same reason Skia is: include/drawgui/window/window_manager.h
  # names no SDL type, and linking SDL3 PUBLIC would let every consumer include
  # SDL headers, which is exactly what that header exists to prevent. A static
  # library still forwards the link requirement itself, so the demo links.
  target_link_libraries(drawgui_core PRIVATE ${DRAWGUI_SDL3_LINK_TARGET})

  # The GL presenter in window_manager.cpp calls glReadPixels/glGetString/
  # glGetError/glBindFramebuffer directly. skia2 only guarantees opengl32 on
  # Windows (via its own interface link); on Linux the GL loader has to be
  # named here - the same reason examples/probe_gl names it. The link is
  # repeated on the targets that consume drawgui_core's objects below,
  # because an OBJECT library's link usage requirements do not travel
  # through $<TARGET_OBJECTS:>.
  set(DRAWGUI_GL_LINK_TARGET "")
  if(NOT WIN32)
    find_package(OpenGL REQUIRED)
    set(DRAWGUI_GL_LINK_TARGET OpenGL::GL)
    target_link_libraries(drawgui_core PRIVATE OpenGL::GL)
  endif()

  # The C ABI (design.md section 5.8): dg_app_t wraps dg::App, so nothing here
  # can exist without a real windowing backend. A build without SDL3 has no C
  # ABI at all. Kept out of drawgui_core because the shared library compiles
  # these files with DG_ABI_BUILD_SHARED (dllexport on Windows) while the
  # static one must not.
  set(DRAWGUI_ABI_SOURCES
    src/abi/abi_components.cpp
    src/abi/abi_registry.cpp
    src/abi/abi_model.cpp
    src/abi/abi_table.cpp
    src/abi/abi_toggle.cpp
    src/abi/abi_controls.cpp
    src/abi/abi_popup.cpp
    src/abi/abi_overlay.cpp
    src/abi/abi_collections.cpp
    src/abi/abi_enterprise.cpp
    src/abi/abi_lazy.cpp
    src/abi/abi_impl.cpp
    src/abi/abi_res.cpp
    src/abi/drawgui_abi.generated.cpp)
endif()

# The internal C++ code is compiled once, as PIC objects, and shared by the
# static library (C++ users, tests, examples) and the shared library (C ABI
# only). Visibility is hidden so nothing but DG_EXPORT symbols can ever leak
# out of the shared library.
set_target_properties(drawgui_core PROPERTIES
  POSITION_INDEPENDENT_CODE ON
  C_VISIBILITY_PRESET hidden
  CXX_VISIBILITY_PRESET hidden
  VISIBILITY_INLINES_HIDDEN ON)
target_include_directories(drawgui_core
  PUBLIC  ${CMAKE_CURRENT_LIST_DIR}/include
  PRIVATE ${CMAKE_CURRENT_LIST_DIR}/src ${CMAKE_CURRENT_LIST_DIR}/third_party/miniz-3.0.2)
target_link_libraries(drawgui_core PRIVATE skia2::skia2 drawgui_warnings drawgui_sanitizers)
add_dependencies(drawgui_core drawgui_props_generate drawgui_theme_generate
  drawgui_shortcuts_generate drawgui_abi_generate)

add_library(drawgui STATIC $<TARGET_OBJECTS:drawgui_core> ${DRAWGUI_ABI_SOURCES})
if(DRAWGUI_HAVE_SDL3)
  target_link_libraries(drawgui PRIVATE ${DRAWGUI_SDL3_LINK_TARGET} ${DRAWGUI_GL_LINK_TARGET})
endif()
add_library(drawgui::drawgui ALIAS drawgui)

target_include_directories(drawgui
  PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_LIST_DIR}/include>
    $<INSTALL_INTERFACE:include>
  PRIVATE
    ${CMAKE_CURRENT_LIST_DIR}/src)

# PRIVATE: Skia is an implementation detail. design.md section 5.3 keeps Skia
# types out of layer 3 and above, and linking it PUBLIC would let every
# consumer include Skia headers, which is precisely what that rule forbids.
target_link_libraries(drawgui
  PRIVATE
    skia2::skia2
    drawgui_warnings
    drawgui_sanitizers)

# The generated property header is committed but regenerated every build, so
# a stale copy cannot survive. See cmake/GenerateProps.cmake.
add_dependencies(drawgui drawgui_props_generate)

# Likewise for the theme token header - see cmake/GenerateTheme.cmake.
add_dependencies(drawgui drawgui_theme_generate)

# Likewise for action_id/LogicalKey/ActionScope - see cmake/GenerateShortcuts.cmake.
add_dependencies(drawgui drawgui_shortcuts_generate)

# Likewise for drawgui.h / drawgui_abi.generated.cpp - see cmake/GenerateAbi.cmake.
add_dependencies(drawgui drawgui_abi_generate)

set_target_properties(drawgui PROPERTIES
  POSITION_INDEPENDENT_CODE ON)

# --- Shared library (C ABI only) ----------------------------------------------

# libdrawgui.so / drawgui.dll + drawgui.lib: exports ONLY the dg_* C ABI
# (include/drawgui/abi/drawgui.h). Skia, FreeType-facing code and all C++
# internals are linked statically inside it and are not visible:
#   Linux:   -fvisibility=hidden objects + a linker version script + --exclude-libs
#   Windows: only DG_EXPORT (__declspec(dllexport)) symbols are exported
if(DRAWGUI_HAVE_SDL3)
  add_library(drawgui_shared SHARED $<TARGET_OBJECTS:drawgui_core> ${DRAWGUI_ABI_SOURCES})
  set_target_properties(drawgui_shared PROPERTIES
    OUTPUT_NAME drawgui
    VERSION ${PROJECT_VERSION}
    SOVERSION ${PROJECT_VERSION_MAJOR}
    CXX_VISIBILITY_PRESET hidden
    VISIBILITY_INLINES_HIDDEN ON
    POSITION_INDEPENDENT_CODE ON)
  target_compile_definitions(drawgui_shared
    PRIVATE DG_ABI_BUILD_SHARED
    INTERFACE DG_ABI_SHARED)
  target_include_directories(drawgui_shared
    PUBLIC
      $<BUILD_INTERFACE:${CMAKE_CURRENT_LIST_DIR}/include>
      $<INSTALL_INTERFACE:include>
    PRIVATE
      ${CMAKE_CURRENT_LIST_DIR}/src)
  # PRIVATE: for a shared library these are not part of the exported interface.
  target_link_libraries(drawgui_shared PRIVATE
    skia2::skia2
    ${DRAWGUI_SDL3_LINK_TARGET}
    ${DRAWGUI_GL_LINK_TARGET}
    drawgui_warnings
    drawgui_sanitizers)
  add_dependencies(drawgui_shared drawgui_abi_generate)
  if(UNIX AND NOT APPLE)
    target_link_options(drawgui_shared PRIVATE
      "LINKER:--version-script=${CMAKE_CURRENT_LIST_DIR}/cmake/drawgui.map"
      "LINKER:--exclude-libs,ALL")
    set_property(TARGET drawgui_shared APPEND PROPERTY
      LINK_DEPENDS ${CMAKE_CURRENT_LIST_DIR}/cmake/drawgui.map)
    # Find a bundled libSDL3.so next to libdrawgui.so (only if installed via DRAWGUI_INSTALL_SDL3_RUNTIME).
    set_target_properties(drawgui_shared PROPERTIES INSTALL_RPATH "$ORIGIN")
  endif()
  add_library(drawgui::drawgui_shared ALIAS drawgui_shared)
  if(WIN32)
    # drawgui.lib is the DLL's import library; keep the static archive apart.
    set_target_properties(drawgui PROPERTIES OUTPUT_NAME drawgui_static)
  endif()
endif()

# --- Tests and examples -----------------------------------------------------

if(DRAWGUI_BUILD_TESTS)
  enable_testing()
  add_subdirectory(tests)
endif()

if(DRAWGUI_BUILD_EXAMPLES)
  add_subdirectory(examples)
endif()

# The GPU presenter probe: standalone (SDL3 + Skia only, no drawgui), opt-in
# via DRAWGUI_BUILD_GPU_PROBE. See examples/probe_gl/CMakeLists.txt.
if(DRAWGUI_BUILD_GPU_PROBE)
  if(NOT DRAWGUI_HAVE_SDL3)
    message(FATAL_ERROR
      "DRAWGUI_BUILD_GPU_PROBE is ON but SDL3 was not found "
      "(pkg-config sdl3 / find_package(SDL3)); the probe needs a windowing backend")
  endif()
  add_subdirectory(examples/probe_gl)
endif()

# QuickJS host (poll-based; JS runs on the main thread). Needs the C ABI, so
# SDL3; quickjs-ng is fetched and, if the fetch fails, the host is skipped.
if(DRAWGUI_BUILD_QJS AND DRAWGUI_HAVE_SDL3)
  include(${CMAKE_CURRENT_LIST_DIR}/cmake/FetchQuickJS.cmake)
  if(DRAWGUI_QJS_AVAILABLE)
    add_subdirectory(bindings/quickjs)
  endif()
endif()

# --- Install / export ---------------------------------------------------------
#
# Installs the shared library + C ABI header + d.ts + CMake package config
# (find_package(drawgui CONFIG) -> drawgui::drawgui_shared) and, optionally, the
# examples. The static library is NOT exported: it links Skia and SDL3
# privately, which cannot be expressed as an installable CMake target.

option(DRAWGUI_INSTALL_SDL3_RUNTIME
  "Also install the SDL3 shared library next to drawgui (for self-contained packages)" OFF)

if(DRAWGUI_HAVE_SDL3 AND DRAWGUI_IS_TOP_LEVEL)
  include(GNUInstallDirs)
  include(CMakePackageConfigHelpers)

  install(TARGETS drawgui_shared
    EXPORT drawguiTargets
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    INCLUDES DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
  install(FILES include/drawgui/abi/drawgui.h
    DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/drawgui/abi)
  install(FILES abi/drawgui.d.ts
    DESTINATION ${CMAKE_INSTALL_DATADIR}/drawgui)
  # Theme files for dg_theme_load_dir(): share/drawgui/themes/<name>/theme.json
  install(FILES themes/builtin/theme.json
    DESTINATION ${CMAKE_INSTALL_DATADIR}/drawgui/themes/fluent2)
  install(DIRECTORY themes/presets/
    DESTINATION ${CMAKE_INSTALL_DATADIR}/drawgui/themes
    FILES_MATCHING PATTERN "theme.json")
  # Icon set for dg_app_load_image_file(): share/drawgui/icons/fluent/<name>.svg
  install(DIRECTORY icons/fluent/
    DESTINATION ${CMAKE_INSTALL_DATADIR}/drawgui/icons/fluent)

  set(_dg_cmake_dir ${CMAKE_INSTALL_LIBDIR}/cmake/drawgui)
  install(EXPORT drawguiTargets
    NAMESPACE drawgui::
    FILE drawguiTargets.cmake
    DESTINATION ${_dg_cmake_dir})
  configure_package_config_file(cmake/drawguiConfig.cmake.in
    ${CMAKE_CURRENT_BINARY_DIR}/drawguiConfig.cmake
    INSTALL_DESTINATION ${_dg_cmake_dir})
  write_basic_package_version_file(
    ${CMAKE_CURRENT_BINARY_DIR}/drawguiConfigVersion.cmake
    VERSION ${PROJECT_VERSION}
    COMPATIBILITY SameMinorVersion)
  install(FILES
    ${CMAKE_CURRENT_BINARY_DIR}/drawguiConfig.cmake
    ${CMAKE_CURRENT_BINARY_DIR}/drawguiConfigVersion.cmake
    DESTINATION ${_dg_cmake_dir})

  if(DRAWGUI_BUILD_EXAMPLES)
    foreach(_ex IN ITEMS drawgui_hello_c drawgui_platform)
      if(TARGET ${_ex})
        if(UNIX AND NOT APPLE)
          set_target_properties(${_ex} PROPERTIES INSTALL_RPATH "$ORIGIN/../lib")
        endif()
        install(TARGETS ${_ex} RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
      endif()
    endforeach()
  endif()

  # QuickJS: libdrawgui_js (drawgui::js, component "js") + its headers (including
  # quickjs.h, so apps can write native modules), bin/drawgui_qjs, the JS
  # example, dg.d.ts and the README (drawgui.js is embedded in the library).
  if(TARGET drawgui_js)
    install(TARGETS drawgui_js
      EXPORT drawguiJsTargets
      RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
      LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
      ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
      INCLUDES DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
    install(EXPORT drawguiJsTargets
      NAMESPACE drawgui::
      FILE drawguiJsTargets.cmake
      DESTINATION ${_dg_cmake_dir})
    install(FILES cmake/DrawguiPack.cmake cmake/DrawguiTsStage.cmake cmake/DrawguiGuiApp.cmake DESTINATION ${_dg_cmake_dir})
    install(FILES include/drawgui/js/drawgui_js.h
      DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/drawgui/js)
    install(FILES "${DRAWGUI_QUICKJS_INCLUDE_DIR}/quickjs.h"
      DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/drawgui/js)
    install(FILES "${DRAWGUI_QUICKJS_INCLUDE_DIR}/LICENSE"
      DESTINATION ${CMAKE_INSTALL_DATADIR}/drawgui/licenses RENAME quickjs-ng_LICENSE)
  endif()
  if(TARGET drawgui_pack)
    if(UNIX AND NOT APPLE)
      set_target_properties(drawgui_pack PROPERTIES INSTALL_RPATH "$ORIGIN/../lib")
    endif()
    install(TARGETS drawgui_pack EXPORT drawguiJsTargets RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
    install(FILES third_party/miniz-3.0.2/LICENSE
      DESTINATION ${CMAKE_INSTALL_DATADIR}/drawgui/licenses RENAME miniz_LICENSE)
    install(FILES doc/resource-packs.md DESTINATION ${CMAKE_INSTALL_DATADIR}/drawgui/doc)
  endif()
  if(TARGET drawgui_qjs)
    if(UNIX AND NOT APPLE)
      set_target_properties(drawgui_qjs PROPERTIES INSTALL_RPATH "$ORIGIN/../lib")
    endif()
    install(TARGETS drawgui_qjs RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
    if(TARGET drawgui_qjsw)  # Windows only: GUI-subsystem twin (no console window)
      install(TARGETS drawgui_qjsw RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
    endif()
    install(FILES examples/02_hello_js/main.js
      DESTINATION ${CMAKE_INSTALL_DATADIR}/drawgui/examples/02_hello_js)
    install(FILES bindings/quickjs/dg.d.ts bindings/quickjs/README.md
      DESTINATION ${CMAKE_INSTALL_DATADIR}/drawgui/quickjs)
    # TypeScript / // @ts-check types of the `drawgui` and `dg` modules + a tsconfig template.
    install(FILES bindings/quickjs/drawgui.d.ts bindings/quickjs/dg.d.ts bindings/quickjs/js/reactive.d.ts bindings/quickjs/jsx-runtime.d.ts
      DESTINATION ${CMAKE_INSTALL_DATADIR}/drawgui/types)
    install(FILES bindings/quickjs/tsconfig.template.json
      DESTINATION ${CMAKE_INSTALL_DATADIR}/drawgui/types RENAME tsconfig.json)
  endif()

  if(DRAWGUI_INSTALL_SDL3_RUNTIME)
    if(WIN32)
      if(NOT TARGET SDL3::SDL3)
        message(FATAL_ERROR "DRAWGUI_INSTALL_SDL3_RUNTIME needs the SDL3::SDL3 CMake package on Windows")
      endif()
      install(FILES $<TARGET_FILE:SDL3::SDL3> DESTINATION ${CMAKE_INSTALL_BINDIR})
    else()
      if(DRAWGUI_SDL3_FOUND)
        pkg_get_variable(_dg_sdl3_libdir sdl3 libdir)
      endif()
      find_library(DRAWGUI_SDL3_SONAME_LIB NAMES libSDL3.so.0
        HINTS ${_dg_sdl3_libdir} NO_CACHE)
      if(NOT DRAWGUI_SDL3_SONAME_LIB)
        message(FATAL_ERROR "DRAWGUI_INSTALL_SDL3_RUNTIME: libSDL3.so.0 not found")
      endif()
      message(STATUS "Installing SDL3 runtime: ${DRAWGUI_SDL3_SONAME_LIB}")
      # install(FILES) would copy the symlink itself (dangling); install the
      # resolved file under the soname.
      file(REAL_PATH "${DRAWGUI_SDL3_SONAME_LIB}" _dg_sdl3_real)
      install(FILES ${_dg_sdl3_real} DESTINATION ${CMAKE_INSTALL_LIBDIR}
        RENAME libSDL3.so.0)
    endif()
  endif()
endif()
