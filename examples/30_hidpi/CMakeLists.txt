if(DRAWGUI_HAVE_SDL3)
  add_executable(drawgui_hidpi main.cpp)
  target_link_libraries(drawgui_hidpi PRIVATE
    drawgui::drawgui
    drawgui_warnings
    drawgui_sanitizers)
  set_target_properties(drawgui_hidpi PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/examples")
  if(DRAWGUI_BUILD_TESTS)
    add_test(NAME hidpi.verify_demo COMMAND drawgui_hidpi --verify)
  endif()
endif()
