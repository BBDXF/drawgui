# DrawguiGuiApp.cmake - mark an executable as a Windows GUI-subsystem app (no console window).
# Installed next to drawguiConfig.cmake and included by it, so after find_package(drawgui CONFIG REQUIRED):
#
#   drawgui_gui_app(<target> [ICON <file.ico>])
#
# Windows: links with /SUBSYSTEM:WINDOWS /ENTRY:mainCRTStartup (MSVC) or -mwindows (MinGW/clang), so a plain
# `int main()` keeps working and no console opens on double-click. Output to stdout/stderr is then lost
# unless the app attaches to the parent console itself (AttachConsole(ATTACH_PARENT_PROCESS)).
# ICON (optional) embeds the .ico as the exe icon through a generated .rc (needs a resource compiler).
# Other platforms: no-op.
function(drawgui_gui_app target)
  cmake_parse_arguments(ARG "" "ICON" "" ${ARGN})
  if(NOT WIN32)
    return()
  endif()
  if(MSVC)
    target_link_options(${target} PRIVATE /SUBSYSTEM:WINDOWS /ENTRY:mainCRTStartup)
  else()
    target_link_options(${target} PRIVATE -mwindows)
  endif()
  if(ARG_ICON)
    get_filename_component(_ico "${ARG_ICON}" ABSOLUTE)
    set(_rc "${CMAKE_CURRENT_BINARY_DIR}/${target}_icon.rc")
    file(WRITE "${_rc}" "1 ICON \"${_ico}\"\n")
    enable_language(RC)
    target_sources(${target} PRIVATE "${_rc}")
    set_source_files_properties("${_rc}" PROPERTIES OBJECT_DEPENDS "${_ico}")
  endif()
endfunction()
