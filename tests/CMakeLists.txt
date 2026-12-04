# The test suite: doctest unit tests plus the golden-image runner.
#
# design.md section 7 requires both to be in place from the start - a
# self-drawn GUI has no DOM to assert against, so pixel comparison is the only
# defence against a layout change quietly breaking a corner, and the unit
# tests are what keep the pieces underneath it honest.

include(${CMAKE_CURRENT_LIST_DIR}/../cmake/FetchDoctest.cmake)

# MSVC, unlike libstdc++, leaves operator<<(ostream&, string/string_view)
# undefined until <ostream> is included, and doctest streams std::string
# values from CHECK/CAPTURE/INFO on every failed assertion. Almost every test
# file compares strings, so rather than add the include to each of ~80 files
# the library's test executables force-include it here. The first MSVC build
# (feat/windows-build) died in __msvc_string_view.hpp for exactly this.
add_library(drawgui_test_ostream INTERFACE)
if(MSVC)
  target_compile_options(drawgui_test_ostream INTERFACE /FI ostream)
endif()

# --- Test fonts -------------------------------------------------------------

# The font-fallback tests resolve against FOUR FONTS THIS BUILD GENERATES, not
# against the fonts of whichever machine is running the suite.
#
# The reason is that the resolver's answer is a function of the fonts it was
# given, so an assertion about /usr/share/fonts is green here and red on a CI
# image with a different font package set - and the usual way out, asserting
# only that the call returned something, passes just as happily on a tofu box.
# Generated fonts let a test pin an exact family name and an exact glyph id.
#
# tests/fonts/gen_test_fonts.py writes byte-identical output on every run, so
# this is not a source of build nondeterminism.
find_package(Python3 3.11 REQUIRED COMPONENTS Interpreter)

set(DRAWGUI_TEST_FONT_DIR "${CMAKE_CURRENT_BINARY_DIR}/test-fonts")
set(DRAWGUI_TEST_FONT_SCRIPT "${CMAKE_CURRENT_LIST_DIR}/fonts/gen_test_fonts.py")
set(DRAWGUI_TEST_FONT_STAMP "${CMAKE_CURRENT_BINARY_DIR}/test-fonts.stamp")

add_custom_command(
  OUTPUT "${DRAWGUI_TEST_FONT_STAMP}"
  COMMAND ${Python3_EXECUTABLE} "${DRAWGUI_TEST_FONT_SCRIPT}" --out "${DRAWGUI_TEST_FONT_DIR}"
  COMMAND ${CMAKE_COMMAND} -E touch "${DRAWGUI_TEST_FONT_STAMP}"
  DEPENDS "${DRAWGUI_TEST_FONT_SCRIPT}"
  COMMENT "Generating the fallback test fonts")

add_custom_target(drawgui_test_fonts DEPENDS "${DRAWGUI_TEST_FONT_STAMP}")

# --- Unit tests -------------------------------------------------------------

# golden/golden_image.cpp is compiled in rather than linked from
# drawgui_golden_test: the comparator is what test_golden_image.cpp exercises,
# and there is no library target holding it.
#
# tests/scenes/damage_scene.cpp (the scene the old damage demo animated) is compiled in for a different reason.
# The damage verification compares a partially repainted frame against a fully
# repainted one byte for byte, and that comparison is worth much more when it
# runs the scene that is actually on screen than when it runs a second scene
# written to be easy to verify. The file needs neither SDL3 nor a display -
# only the render tree - which is what lets the verification be a CTest entry
# on a headless machine while the demo itself cannot be one.
add_executable(drawgui_unit_test
  unit/unit_test_main.cpp
  unit/test_expected.cpp
  unit/test_utf8.cpp
  unit/test_font_fallback.cpp
  unit/test_font_coverage.cpp
  unit/test_font_weight_family.cpp
  unit/test_golden_image.cpp
  unit/test_pixel_geometry.cpp
  unit/test_damage.cpp
  unit/test_damage_repaint.cpp
  unit/test_clip_damage.cpp
  unit/test_clip.cpp
  unit/test_opacity.cpp
  unit/test_opacity_damage.cpp
  unit/test_hit_test.cpp
  unit/test_interaction.cpp
  unit/test_text_damage.cpp
  unit/test_widget_pipeline.cpp
  unit/test_layout.cpp
  unit/test_text_leaf_layout.cpp
  unit/test_layout_identity.cpp
  unit/test_wrap.cpp
  unit/test_sizing.cpp
  unit/test_scroll.cpp
  unit/test_list.cpp
  unit/test_scrollbar.cpp
  unit/test_form_controls.cpp
  unit/test_text_input.cpp
  unit/test_border_paint.cpp
  unit/test_props_parity.cpp
  unit/test_props_boundary.cpp
  unit/test_props_damage.cpp
  unit/test_complex_props.cpp
  unit/test_image.cpp
  unit/test_image_formats.cpp
  unit/test_image_lifecycle.cpp
  unit/test_animation.cpp
  unit/test_theme.cpp
  unit/test_theme_package.cpp
  unit/test_skia_textlayout_smoke.cpp
  unit/test_paragraph.cpp
  unit/test_grapheme.cpp
  unit/test_paragraph_geometry.cpp
  unit/test_text_edit.cpp
  unit/test_editor_polish.cpp
  unit/test_focus.cpp
  unit/test_disabled.cpp
  unit/test_dropdown.cpp
  unit/test_tooltip.cpp
  unit/test_shortcuts.cpp
  unit/test_shortcut_routing.cpp
  unit/test_node_removal.cpp
  unit/test_node_move.cpp

  # One TU per public runtime header, each including only that header: they
  # must compile standalone.
  headers/app_node_kind.cpp
  headers/app_status.cpp
  headers/app_events.cpp
  headers/app_app.cpp
  headers/app_window.cpp
  headers/app_items.cpp
  headers/app_refs.cpp
  headers/app_limits.cpp
  golden/golden_image.cpp
  ${CMAKE_CURRENT_LIST_DIR}/scenes/damage_scene.cpp
  ${CMAKE_CURRENT_LIST_DIR}/scenes/layout_scene.cpp
  ${CMAKE_CURRENT_LIST_DIR}/scenes/widget_scene.cpp
  ${CMAKE_CURRENT_LIST_DIR}/scenes/scroll_scene.cpp)

# 8-4's clipboard tests construct a real dg::WindowManager (the seam is
# METHODS ON IT, not a free function - window_manager.h's own comment on
# why), which exists only when SDL3 was found. test_popup.cpp depends on the
# same two SDL3-gated types (dg::PopupHost, dg::WindowManager). Both files
# are added conditionally rather than unconditionally, matching every other
# place in this build that depends on dg::WindowManager (src/window/popup_host.cpp,
# src/abi/abi_impl.cpp) rather than assuming SDL3 is always present the way
# every OTHER file in this list already gets to.
if(DRAWGUI_HAVE_SDL3)
  target_sources(drawgui_unit_test PRIVATE unit/test_clipboard.cpp
    unit/test_popup.cpp
    unit/test_first_frame_present.cpp
  unit/test_hidpi.cpp
    unit/test_expose_repaint.cpp
    unit/test_event_loop.cpp
    unit/test_abi_phase_a.cpp
    unit/test_abi_phase_b.cpp
    unit/test_abi_tree_ops.cpp
    unit/test_window_ops.cpp
    unit/test_abi_window_ops.cpp
    unit/test_abi_components_registry.cpp
    unit/test_abi_model.cpp
    unit/test_abi_table.cpp
    unit/test_abi_toggle.cpp
    unit/test_default_fill.cpp
    unit/test_abi_controls.cpp
    unit/test_abi_popup.cpp
    unit/test_abi_overlays.cpp
    unit/test_abi_collections.cpp
    unit/test_abi_res.cpp
    unit/test_text_area.cpp
    unit/test_cursor.cpp
    unit/test_scrollbar_abi.cpp
    unit/test_scroll_both_axes.cpp
    unit/test_ui_components.cpp
    unit/test_data_controls.cpp
    unit/test_app_events.cpp
    unit/test_runtime_input.cpp
    unit/test_runtime_components.cpp
    unit/test_runtime_polish.cpp
    unit/test_runtime_form_controls.cpp
    unit/test_runtime_loop.cpp
    unit/test_style.cpp
    unit/test_runtime_rows.cpp
    unit/test_abi_rows.cpp
    unit/test_abi_list_scale.cpp
    unit/test_runtime_loop2.cpp
    unit/test_abi_runtime_loop2.cpp
    unit/test_runtime_menus.cpp
    unit/test_runtime_focus_fixes.cpp
    unit/test_runtime_layout_props.cpp
    unit/test_abi_menus.cpp
    unit/test_abi_image_lifecycle.cpp
    unit/test_abi_wake_stress.cpp
    unit/test_abi_lazy_a3.cpp
    unit/test_image_refcount.cpp
    unit/test_abi_platform.cpp)
  # test_abi_platform.cpp pushes synthetic SDL drop events.
  target_link_libraries(drawgui_unit_test PRIVATE ${DRAWGUI_SDL3_LINK_TARGET})
endif()

target_include_directories(drawgui_unit_test PRIVATE
  ${CMAKE_CURRENT_LIST_DIR}/golden

  # 8-3c's keyboard-scrolling test reuses tests/scenes/scroll_scene's scene
  # (scroll_scene::build()) rather than a second, hand-rolled fixture - the
  # identical precedent the two directories above already set.
  ${CMAKE_CURRENT_LIST_DIR}/scenes

  # src/ so that the clip geometry can be tested DIRECTLY rather than only
  # through the pixels it produces. Two of the fifteen defect injections for
  # this slice survived because the only observers of fit_radii() were a
  # rasterizer and a hit test that both degrade a bad radius to a square
  # corner in the same way - the arithmetic itself had no test at all.
  # clip_shape.h names no Skia type, so this pulls nothing else in.
  ${CMAKE_CURRENT_LIST_DIR}/../src)

# Skia is linked directly, mirroring drawgui_golden_test, because the golden
# comparator decodes and encodes PNG. drawgui itself keeps Skia PRIVATE.
target_link_libraries(drawgui_unit_test PRIVATE
  drawgui::drawgui
  skia2::skia2
  drawgui::doctest
  drawgui_warnings
  drawgui_sanitizers
  drawgui_test_ostream)

# The generated font directory, and the system one the coverage test scans.
#
# DRAWGUI_SYSTEM_FONT_DIR is a cache variable rather than a literal so that a
# machine keeping its fonts elsewhere can point the test at them instead of
# having the test quietly report "nothing to check" - which is how a coverage
# gate becomes a tautology.
if(WIN32)
  # Windows keeps its fonts in %WINDIR%\Fonts. The coverage test scans this
  # through the FreeType custom-directory font manager (the same
  # SkFontMgr_New_Custom_Directory path libskia2 v0.1.1 exports on Windows),
  # which reads the TrueType files directly, so the system path is usable.
  if(DEFINED ENV{WINDIR})
    set(_dg_default_system_font_dir "$ENV{WINDIR}/Fonts")
  else()
    set(_dg_default_system_font_dir "C:/Windows/Fonts")
  endif()
else()
  set(_dg_default_system_font_dir "/usr/share/fonts")
endif()
set(DRAWGUI_SYSTEM_FONT_DIR "${_dg_default_system_font_dir}"
  CACHE PATH "Directory the system-font coverage test scans")

target_compile_definitions(drawgui_unit_test PRIVATE
  DG_TEST_FONT_DIR="${DRAWGUI_TEST_FONT_DIR}"
  DG_SYSTEM_FONT_DIR="${DRAWGUI_SYSTEM_FONT_DIR}"
  DG_TEST_FIXTURE_DIR="${CMAKE_CURRENT_LIST_DIR}/fixtures")

add_dependencies(drawgui_unit_test drawgui_test_fonts)

# One CTest entry running every case, deliberately: a per-suite entry would be
# filtered by name, and doctest exits 0 when a filter matches nothing. A typo
# in a filter would then read as a pass, which is the trap design.md section 7
# warns about.
add_test(NAME unit
  COMMAND drawgui_unit_test)

# --- Layout identity ---------------------------------------------------------

# The acceptance gate for incremental layout, given a name of its own in the
# CTest list. The same comparison runs inside `unit`; this target exists so
# that `ctest -R layout` answers the question directly instead of requiring a
# reader to know it is one case inside a suite called `unit`.
#
# Built unconditionally. It shares its scene with tests/scenes/layout_scene but needs
# neither SDL3 nor a display, which is what lets it gate CI while the demo it
# describes cannot.
add_executable(drawgui_layout_identity
  layout/layout_identity_main.cpp
  ${CMAKE_CURRENT_LIST_DIR}/scenes/layout_check.cpp
  ${CMAKE_CURRENT_LIST_DIR}/scenes/layout_scene.cpp)

target_include_directories(drawgui_layout_identity PRIVATE
  ${CMAKE_CURRENT_LIST_DIR}/scenes)

target_link_libraries(drawgui_layout_identity PRIVATE
  drawgui::drawgui
  drawgui_warnings
  drawgui_sanitizers
  drawgui_test_ostream)

add_test(NAME layout.incremental_equals_full
  COMMAND drawgui_layout_identity)

# --- Widget interaction ------------------------------------------------------

# The two acceptance gates for sub-step 3: interaction-driven repaint against a
# full repaint byte for byte, and hit testing against a brute-force paint-order
# oracle at every pixel of the demo scene.
#
# Built unconditionally, for the reason the layout gate is. It shares
# widget_scene.cpp - the scene AND the pointer routing - with the demo a human
# clicks, so the thing verified here is the thing on screen; but it opens no
# window, so CI can run it.
add_executable(drawgui_widget_identity
  widget/widget_identity_main.cpp
  ${CMAKE_CURRENT_LIST_DIR}/scenes/widget_check.cpp
  ${CMAKE_CURRENT_LIST_DIR}/scenes/widget_scene.cpp)

target_include_directories(drawgui_widget_identity PRIVATE
  ${CMAKE_CURRENT_LIST_DIR}/scenes

  # src/ so that the clip geometry can be tested DIRECTLY rather than only
  # through the pixels it produces. Two of the fifteen defect injections for
  # this slice survived because the only observers of fit_radii() were a
  # rasterizer and a hit test that both degrade a bad radius to a square
  # corner in the same way - the arithmetic itself had no test at all.
  # clip_shape.h names no Skia type, so this pulls nothing else in.
  ${CMAKE_CURRENT_LIST_DIR}/../src)

target_link_libraries(drawgui_widget_identity PRIVATE
  drawgui::drawgui
  drawgui_warnings
  drawgui_sanitizers
  drawgui_test_ostream)

add_test(NAME widgets.interaction_equals_full
  COMMAND drawgui_widget_identity)

# --- Golden-image tests -----------------------------------------------------

add_executable(drawgui_golden_test
  golden/golden_image.cpp
  golden/golden_test.cpp)

target_include_directories(drawgui_golden_test PRIVATE
  ${CMAKE_CURRENT_LIST_DIR}/golden)

target_link_libraries(drawgui_golden_test PRIVATE
  drawgui::drawgui
  skia2::skia2
  drawgui_warnings
  drawgui_sanitizers
  drawgui_test_ostream)

# P6 sub-step a1's fifth golden scene is built through the C ABI
# (include/drawgui/abi/drawgui.h), which only exists when SDL3 was found -
# CMakeLists.txt's own reason for gating src/abi/*.cpp on DRAWGUI_HAVE_SDL3
# applies identically here: dg_app_t wraps dg::WindowManager, so there is no
# C ABI to link against on a machine without SDL3. abi_label_scene.cpp/.h
# are therefore only added to this target, and DRAWGUI_GOLDEN_HAVE_ABI_SCENE
# only defined, inside this guard - the exact "no SDL3, no ABI, no
# problem" shape examples/01_hello_c already has.
if(DRAWGUI_HAVE_SDL3)
  target_sources(drawgui_golden_test PRIVATE
    golden/abi_label_scene.cpp
    golden/abi_checkbox_scene.cpp
    golden/abi_text_field_scene.cpp)
  target_compile_definitions(drawgui_golden_test PRIVATE
    DRAWGUI_GOLDEN_HAVE_ABI_SCENE=1
    DRAWGUI_GOLDEN_ABI_FONT_DIR="${DRAWGUI_TEST_FONT_DIR}")
  add_dependencies(drawgui_golden_test drawgui_test_fonts)
endif()

set(DRAWGUI_GOLDEN_BASELINE_DIR "${CMAKE_CURRENT_LIST_DIR}/golden/baseline")
set(DRAWGUI_GOLDEN_OUTPUT_DIR "${CMAKE_CURRENT_BINARY_DIR}/golden-output")
file(MAKE_DIRECTORY "${DRAWGUI_GOLDEN_OUTPUT_DIR}")

# Tolerance is 0. design.md section 5.3.2 chose CPU raster precisely because
# its output is bit-exact and reproducible, so any drift is a real change.
add_test(NAME golden.scenes
  COMMAND drawgui_golden_test
    --baseline-dir "${DRAWGUI_GOLDEN_BASELINE_DIR}"
    --output-dir "${DRAWGUI_GOLDEN_OUTPUT_DIR}"
    --tolerance 0
    --all)

# The comparator's own tests live in `unit`. If it is broken, every golden
# result is meaningless, so run it first and read its verdict first.
set_tests_properties(golden.scenes PROPERTIES DEPENDS unit)

# The abi_label_text scene opens a REAL dg_window_t (the C ABI has no
# offscreen/headless mode of its own - abi_label_scene.cpp drives the exact
# same dg_app_create()/dg_window_create() path a real host would) - dummy is
# what lets that happen on a CTest runner with no display, the identical
# technique examples/01_hello_c's own example.drawgui_hello_c test
# already uses. Harmless to set unconditionally: the other four scenes never
# touch SDL at all.
if(DRAWGUI_HAVE_SDL3)
  set_tests_properties(golden.scenes PROPERTIES ENVIRONMENT "SDL_VIDEODRIVER=dummy")
endif()

# --- Sanitizer runtime options ----------------------------------------------

# Only the two entries that actually run an instrumented binary; props.no_drift
# and props.abi_lock shell out to the build system.
#
# UBSan prints a bare `file:line: runtime error: ...` and nothing else by
# default, which names the expression but not the caller that produced the bad
# value. print_stacktrace=1 is what turns that one line into a usable report,
# and it is a runtime option rather than a compile flag, so it has to be set
# here to apply automatically under `ctest`. Measured identical on GCC 15.2 and
# clang 21.1.
#
# Deliberately NOT set: ASAN_OPTIONS=detect_container_overflow=0. That is the
# standard remedy for a std::vector crossing into non-instrumented code - Skia
# here - but it was measured unnecessary rather than assumed so: libstdc++ 15
# gates its container annotations behind _GLIBCXX_SANITIZE_STD_ALLOCATOR, which
# this build does not define, and a deliberate read into a vector's
# [size, capacity) slack went unreported under both compilers. Turning a live
# check off on speculation is how a build stops finding things.
#
# Also deliberately NOT set: detect_leaks=0. LeakSanitizer is on by default
# inside ASan on Linux, it is armed here (verified against a deliberate leak),
# and it currently reports nothing - Skia's lazily registered PNG decoder and
# its other process-lifetime state stay reachable at exit, so LSan is content.
# Leak detection is left fully on until something real forces the question.
if(DG_SANITIZE)
  set_tests_properties(unit layout.incremental_equals_full
    widgets.interaction_equals_full PROPERTIES
    ENVIRONMENT "UBSAN_OPTIONS=print_stacktrace=1")
  # golden.scenes ALSO needs SDL_VIDEODRIVER=dummy (set above, for the
  # abi_label_text scene's real dg_window_t) - set_tests_properties()
  # REPLACES a test's ENVIRONMENT list rather than appending to it, so
  # this test's two environment variables have to be set together in one
  # call rather than split across the two call sites that would otherwise
  # each want to own one of them.
  if(DRAWGUI_HAVE_SDL3)
    set_tests_properties(golden.scenes PROPERTIES
      ENVIRONMENT "UBSAN_OPTIONS=print_stacktrace=1;SDL_VIDEODRIVER=dummy")
  else()
    set_tests_properties(golden.scenes PROPERTIES
      ENVIRONMENT "UBSAN_OPTIONS=print_stacktrace=1")
  endif()
endif()

# Fails the build rather than silently regenerating when the committed
# property files have drifted from props/drawgui.props.toml.
add_test(NAME props.no_drift
  COMMAND ${CMAKE_COMMAND} --build ${CMAKE_BINARY_DIR} --target drawgui_props_check)

# props.no_drift only proves the generated files match the TOML; it passes
# just as happily after an id is renumbered. This one guards the numbers
# themselves against props/prop_ids.lock.
add_test(NAME props.abi_lock
  COMMAND ${CMAKE_COMMAND} --build ${CMAKE_BINARY_DIR} --target drawgui_props_lock_check)

# props.abi_lock proves the committed table honours the lock. It cannot prove
# the lock would notice if it did not, because it only ever sees a correct
# table. This entry tampers on purpose and requires a rejection every time,
# including the exact case that silently passed before commit c5ce347.
add_test(NAME props.lock_selftest
  COMMAND ${CMAKE_COMMAND} --build ${CMAKE_BINARY_DIR} --target drawgui_props_lock_selftest)

# The theme token family's own three gates, mirroring props.no_drift/
# props.abi_lock/consistency exactly (cmake/GenerateTheme.cmake,
# design.md section 5.7.7).
add_test(NAME theme.no_drift
  COMMAND ${CMAKE_COMMAND} --build ${CMAKE_BINARY_DIR} --target drawgui_theme_check)

add_test(NAME theme.abi_lock
  COMMAND ${CMAKE_COMMAND} --build ${CMAKE_BINARY_DIR} --target drawgui_theme_lock_check)

# design.md section 5.7.7 (C4): the builtin theme must cover every schema
# token - the gate this slice's task names by name (tools/check_consistency.py).
add_test(NAME theme.consistency
  COMMAND ${CMAKE_COMMAND} --build ${CMAKE_BINARY_DIR} --target drawgui_theme_consistency)

# The C ABI family's own two gates, mirroring props.no_drift/props.abi_lock
# exactly (cmake/GenerateAbi.cmake, design.md section 5.8 decision 5).
add_test(NAME abi.no_drift
  COMMAND ${CMAKE_COMMAND} --build ${CMAKE_BINARY_DIR} --target drawgui_abi_check)

# abi.no_drift only proves the generated files match abi/drawgui.def.toml; it
# regenerates just as happily after a function is re-signed or a struct field
# reordered. This one guards the definitions themselves against
# abi/drawgui_abi.lock (design.md section 5.8 decision 4).
add_test(NAME abi.abi_lock
  COMMAND ${CMAKE_COMMAND} --build ${CMAKE_BINARY_DIR} --target drawgui_abi_lock_check)

# The shortcut/action family's three gates, mirroring props.no_drift/
# props.abi_lock/props.lock_selftest (cmake/GenerateShortcuts.cmake).
# shortcuts.lock_selftest was CI-only once and rotted unnoticed for that
# reason: a hard-coded next_id went stale when input/shortcuts.toml grew.
add_test(NAME shortcuts.no_drift
  COMMAND ${CMAKE_COMMAND} --build ${CMAKE_BINARY_DIR} --target drawgui_shortcuts_check)

add_test(NAME shortcuts.abi_lock
  COMMAND ${CMAKE_COMMAND} --build ${CMAKE_BINARY_DIR} --target drawgui_shortcuts_lock_check)

add_test(NAME shortcuts.lock_selftest
  COMMAND ${CMAKE_COMMAND} --build ${CMAKE_BINARY_DIR} --target drawgui_shortcuts_lock_selftest)

# The C++ runtime (src/app, include/drawgui/app) sits BELOW the C ABI: it
# must never include drawgui.h or name a dg_* handle or dg_event.
add_test(NAME app.no_c_abi
  COMMAND ${CMAKE_COMMAND} -DROOT=${CMAKE_CURRENT_LIST_DIR}/.. -P
    ${CMAKE_CURRENT_LIST_DIR}/../cmake/CheckAppNoAbi.cmake)

# Convenience target for deliberately refreshing baselines. Never invoked by
# CTest: a suite that can rewrite its own expectations proves nothing.
add_custom_target(golden_update
  COMMAND drawgui_golden_test
    --baseline-dir "${DRAWGUI_GOLDEN_BASELINE_DIR}"
    --output-dir "${DRAWGUI_GOLDEN_OUTPUT_DIR}"
    --update
  DEPENDS drawgui_golden_test
  COMMENT "Regenerating golden baselines - review the diff before committing")

# The SHARED C ABI library (libdrawgui.so / drawgui.dll), exercised from a pure
# C99 client that links nothing but drawgui_shared - so both CI OSes prove the
# exported surface (version script / dllexport) is complete and loadable.
if(TARGET drawgui_shared)
  add_executable(drawgui_abi_shared_smoke abi_shared/smoke.c)
  set_target_properties(drawgui_abi_shared_smoke PROPERTIES
    C_STANDARD 99
    C_STANDARD_REQUIRED ON
    C_EXTENSIONS OFF)
  target_link_libraries(drawgui_abi_shared_smoke PRIVATE drawgui_shared)
  add_test(NAME abi.shared_smoke COMMAND drawgui_abi_shared_smoke)
  set_tests_properties(abi.shared_smoke PROPERTIES
    ENVIRONMENT "SDL_VIDEODRIVER=dummy"
    TIMEOUT 120)
  if(WIN32)
    # No RPATH on Windows: drawgui.dll and SDL3.dll must be on PATH.
    set(_dg_env "PATH=path_list_prepend:$<TARGET_FILE_DIR:drawgui_shared>")
    if(TARGET SDL3::SDL3)
      list(APPEND _dg_env "PATH=path_list_prepend:$<TARGET_FILE_DIR:SDL3::SDL3>")
    endif()
    set_tests_properties(abi.shared_smoke PROPERTIES
      ENVIRONMENT_MODIFICATION "${_dg_env}")
  endif()
endif()

# P0 prototype measurement (doc/design/redesign.md, "Cache strategy"): SkPicture
# vs raster-tile caching of scrolled content. Not a test; built on demand
# (`ninja drawgui_cache_bench`).
add_executable(drawgui_cache_bench EXCLUDE_FROM_ALL bench/cache_bench.cpp)
target_link_libraries(drawgui_cache_bench PRIVATE skia2::skia2 drawgui_sanitizers)

# Style layer measurement (doc/design/redesign.md sec 4 findings): restyle cost
# of a hover in a ~5k node tree with ~200 rules, and a full restyle / theme
# switch. Built on demand (`ninja drawgui_style_bench`), run with
# SDL_VIDEODRIVER=dummy.
add_executable(drawgui_style_bench EXCLUDE_FROM_ALL bench/style_bench.cpp)
target_include_directories(drawgui_style_bench PRIVATE ${CMAKE_CURRENT_LIST_DIR}/../src)
target_compile_definitions(drawgui_style_bench PRIVATE DG_TEST_FONT_DIR="${DRAWGUI_TEST_FONT_DIR}")
target_link_libraries(drawgui_style_bench PRIVATE drawgui::drawgui skia2::skia2 drawgui_sanitizers)
if(DRAWGUI_HAVE_SDL3)
  target_link_libraries(drawgui_style_bench PRIVATE ${DRAWGUI_SDL3_LINK_TARGET})
endif()
add_dependencies(drawgui_style_bench drawgui_test_fonts)

# Full-layout cost of a ~5k-node tree. On demand (`make drawgui_layout_bench`).
add_executable(drawgui_layout_bench EXCLUDE_FROM_ALL bench/layout_bench.cpp)
target_link_libraries(drawgui_layout_bench PRIVATE drawgui::drawgui skia2::skia2 drawgui_sanitizers)
