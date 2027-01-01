# The eight examples, all on the unified component API (dg_create / dg_set_prop /
# dg_on / dg_call, or the generated JS layer ui.<kind>(parent, props)):
#
#   01_hello_c   C      minimal: window, button, event
#   02_hello_js  JS     minimal: the same through ui.button(...)
#   03_gallery   JS     every component, light/dark, four themes
#   04_data      JS     table/tree/grid/list on dg_model, 100k rows
#   05_text      JS     text field/area, IME, CJK + fallback
#   06_popups    JS     dropdown, menu/menubar, dialog, tooltip, tabs
#   07_custom    JS     app stylesheet (ui.register: a custom component)
#   08_platform  C      multi-window, custom titlebar, HiDPI, clipboard, drop
#   10_user_files JS   embedded default.css + user.css / user.json overrides
#   09_todo_ts/js TS/JS todo app: text_field, list provider, checkbox rows, register(); typed + JSDoc
#   11_gl_texture C    ABI 0.47: an externally-owned GL texture on an IMAGE node
#                      (raw GL through dg_gl_get_proc_address; --verify checks
#                      the CPU/dummy-driver contract; a real display exercises
#                      the GL path with a centre-pixel readback)
#
# Every example has a self-check (C: --verify; JS: DG_VERIFY=1, which
# `drawgui_qjs --verify` sets) driven by injected input. They read no hard-coded
# font: the system default is used unless DG_FONT_DIR / DG_FONT_FAMILY say
# otherwise (the tests set them to the deterministic generated fonts).
# The JS examples are registered in bindings/quickjs/CMakeLists.txt (they need
# drawgui_qjs); engine verification scenes live in tests/scenes/.

if(DRAWGUI_HAVE_SDL3)
  find_package(Python3 3.11 REQUIRED COMPONENTS Interpreter)
  set(DRAWGUI_EXAMPLES_FONT_DIR "${CMAKE_CURRENT_BINARY_DIR}/test-fonts")
  set(DRAWGUI_EXAMPLES_FONT_STAMP "${CMAKE_CURRENT_BINARY_DIR}/test-fonts.stamp")
  add_custom_command(
    OUTPUT "${DRAWGUI_EXAMPLES_FONT_STAMP}"
    COMMAND ${Python3_EXECUTABLE}
      "${CMAKE_CURRENT_LIST_DIR}/../tests/fonts/gen_test_fonts.py"
      --out "${DRAWGUI_EXAMPLES_FONT_DIR}"
    COMMAND ${CMAKE_COMMAND} -E touch "${DRAWGUI_EXAMPLES_FONT_STAMP}"
    DEPENDS "${CMAKE_CURRENT_LIST_DIR}/../tests/fonts/gen_test_fonts.py"
    COMMENT "Generating the examples' deterministic test fonts")
  add_custom_target(drawgui_examples_test_fonts DEPENDS "${DRAWGUI_EXAMPLES_FONT_STAMP}")

  # Plain C11: if drawgui.h ever leaks a C++ or Skia type, this is what fails.
  # drawgui_warnings carries C++-only flags, hence a C set of its own.
  add_library(drawgui_c_warnings INTERFACE)
  if(MSVC)
    target_compile_options(drawgui_c_warnings INTERFACE /W4 /utf-8)
  else()
    target_compile_options(drawgui_c_warnings INTERFACE
      -Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion)
  endif()
  if(DRAWGUI_WERROR)
    if(MSVC)
      target_compile_options(drawgui_c_warnings INTERFACE /WX)
    else()
      target_compile_options(drawgui_c_warnings INTERFACE -Werror)
    endif()
  endif()

  # drawgui_add_c_example(<target> <source> [LINK_SDL])
  function(drawgui_add_c_example target source)
    add_executable(${target} ${source})
    set_source_files_properties(${source} PROPERTIES LANGUAGE C)
    set_target_properties(${target} PROPERTIES
      C_STANDARD 11
      C_STANDARD_REQUIRED ON
      C_EXTENSIONS OFF
      LINKER_LANGUAGE CXX
      RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/examples")
    target_link_libraries(${target} PRIVATE drawgui::drawgui drawgui_c_warnings drawgui_sanitizers)
    if("LINK_SDL" IN_LIST ARGN)
      target_link_libraries(${target} PRIVATE ${DRAWGUI_SDL3_LINK_TARGET})
    endif()
    add_dependencies(${target} drawgui_examples_test_fonts)
    if(DRAWGUI_BUILD_TESTS)
      add_test(NAME example.${target} COMMAND ${target} --verify)
      set_tests_properties(example.${target} PROPERTIES
        ENVIRONMENT "SDL_VIDEODRIVER=dummy;DG_FONT_DIR=${DRAWGUI_EXAMPLES_FONT_DIR};DG_FONT_FAMILY=DgTest Latin"
        TIMEOUT 120)
    endif()
  endfunction()

  drawgui_add_c_example(drawgui_hello_c 01_hello_c/main.c)
  drawgui_add_c_example(drawgui_platform 08_platform/main.c LINK_SDL)
  drawgui_add_c_example(drawgui_gl_texture 11_gl_texture/main.c)
endif()
