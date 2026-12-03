if(DRAWGUI_HAVE_SDL3)
  # Button / Checkbox / Slider on the style layer: screenshots (--shot PREFIX).
  add_executable(drawgui_c_style main.c)
  set_source_files_properties(main.c PROPERTIES LANGUAGE C)
  set_target_properties(drawgui_c_style PROPERTIES
    C_STANDARD 11
    C_STANDARD_REQUIRED ON
    C_EXTENSIONS OFF
    LINKER_LANGUAGE CXX
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/examples")
  target_link_libraries(drawgui_c_style PRIVATE drawgui::drawgui drawgui_c_warnings drawgui_sanitizers)
endif()
