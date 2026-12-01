if(DRAWGUI_HAVE_SDL3)
  add_executable(drawgui_platform main.cpp)
  target_link_libraries(drawgui_platform PRIVATE
    drawgui::drawgui
    drawgui_warnings
    drawgui_sanitizers)
  set_target_properties(drawgui_platform PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/examples")
  if(DRAWGUI_BUILD_TESTS)
    add_test(NAME platform.verify_demo COMMAND drawgui_platform --verify)
  endif()
endif()
