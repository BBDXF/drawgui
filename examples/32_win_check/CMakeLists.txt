if(DRAWGUI_HAVE_SDL3)
  add_executable(drawgui_win_check main.cpp)
  target_link_libraries(drawgui_win_check PRIVATE
    drawgui::drawgui
    drawgui_warnings
    drawgui_sanitizers)
  set_target_properties(drawgui_win_check PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/examples")
  if(DRAWGUI_BUILD_TESTS)
    add_test(NAME win_check.verify_demo COMMAND drawgui_win_check --verify)
  endif()
endif()
