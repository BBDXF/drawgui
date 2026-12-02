if(DRAWGUI_HAVE_SDL3)
  add_executable(drawgui_theme_gallery main.cpp)
  target_link_libraries(drawgui_theme_gallery PRIVATE
    drawgui::drawgui drawgui_warnings drawgui_sanitizers)
  target_include_directories(drawgui_theme_gallery PRIVATE
    "${CMAKE_CURRENT_LIST_DIR}/../common")
  target_compile_definitions(drawgui_theme_gallery PRIVATE
    DG_ICON_DIR="${CMAKE_SOURCE_DIR}/icons/fluent")
  set_target_properties(drawgui_theme_gallery PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/examples")
  # A manual tool (screenshots of every control under a theme), not a test.
endif()
