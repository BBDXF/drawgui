# DrawguiPack.cmake - build resource packs with drawgui_pack from CMake.
# Installed next to drawguiConfig.cmake and included by it (component "js"),
# so after find_package(drawgui CONFIG REQUIRED COMPONENTS js):
#
#   drawgui_add_pack(<target> DIR <dir> [OUTPUT <file>] [BYTECODE] [EMBED]
#                                   [ENTRY <file>] [EXTERNAL <mod>...])
#   ENTRY     TypeScript entry (default: manifest "main"). If it is a .ts file the
#             pack is bundled by esbuild at build time (user-installed; found via
#             find_program or DRAWGUI_ESBUILD cache/env var) into a staging dir.
#             `drawgui`, `drawgui/*` and `dg` are always external; EXTERNAL adds more.
#
#   <target>  an existing executable/library target of the app.
#   DIR       pack source directory (manifest.json at its root).
#   OUTPUT    pack file, default <binary dir>/<target>.dgpack.
#   BYTECODE  precompile *.js/*.mjs to QuickJS bytecode (runs only on the same quickjs-ng).
#   EMBED     compile the pack into <target> as a byte array:
#               extern const unsigned char <target>_pack_data[];
#               extern const unsigned long <target>_pack_size;
#             (non-identifier characters of <target> become '_'); mount it with
#             dg_res_mount_memory(<target>_pack_data, (uint32_t)<target>_pack_size, 0).
#             Without EMBED the pack file is just built (target property
#             DRAWGUI_PACK_FILE) and <target> depends on it.
#
# The custom target <target>_pack rebuilds whenever a file under DIR changes.
set(_DRAWGUI_PACK_CMAKE_DIR "${CMAKE_CURRENT_LIST_DIR}")
function(drawgui_add_pack target)
  cmake_parse_arguments(P "BYTECODE;EMBED" "DIR;OUTPUT;ENTRY" "EXTERNAL" ${ARGN})
  if(NOT TARGET ${target})
    message(FATAL_ERROR "drawgui_add_pack: '${target}' is not a target")
  endif()
  if(NOT P_DIR)
    message(FATAL_ERROR "drawgui_add_pack: DIR is required")
  endif()
  if(NOT TARGET drawgui::pack)
    message(FATAL_ERROR "drawgui_add_pack: drawgui::pack not found (find_package(drawgui COMPONENTS js))")
  endif()
  get_filename_component(_dir "${P_DIR}" ABSOLUTE)
  if(P_OUTPUT)
    get_filename_component(_out "${P_OUTPUT}" ABSOLUTE BASE_DIR "${CMAKE_CURRENT_BINARY_DIR}")
  else()
    set(_out "${CMAKE_CURRENT_BINARY_DIR}/${target}.dgpack")
  endif()
  file(GLOB_RECURSE _files CONFIGURE_DEPENDS "${_dir}/*")
  set(_entry "${P_ENTRY}")
  if(NOT _entry AND EXISTS "${_dir}/manifest.json")
    file(READ "${_dir}/manifest.json" _mj)
    string(JSON _entry ERROR_VARIABLE _jerr GET "${_mj}" main)
    if(_jerr)
      set(_entry "")
    endif()
  endif()
  set(_src "${_dir}")
  set(_stage_dep "")
  if(_entry MATCHES "\\.([mc]?tsx?|jsx)$")
    if(NOT DRAWGUI_ESBUILD AND DEFINED ENV{DRAWGUI_ESBUILD})
      set(DRAWGUI_ESBUILD "$ENV{DRAWGUI_ESBUILD}")
    endif()
    if(NOT DRAWGUI_ESBUILD)
      find_program(DRAWGUI_ESBUILD NAMES esbuild.cmd esbuild)
    endif()
    if(NOT DRAWGUI_ESBUILD)
      message(FATAL_ERROR "drawgui_add_pack: '${_entry}' is TypeScript and needs esbuild, which was not found. Install it (e.g. `npm i -g esbuild` or the standalone binary) or set DRAWGUI_ESBUILD to its path.")
    endif()
    set(_stage "${CMAKE_CURRENT_BINARY_DIR}/${target}_pack_stage")
    set(_stamp "${_stage}.stamp")
    string(REPLACE ";" "," _ext "${P_EXTERNAL}")
    add_custom_command(OUTPUT "${_stamp}"
      COMMAND "${CMAKE_COMMAND}" "-DSRC=${_dir}" "-DSTAGE=${_stage}" "-DENTRY=${_entry}"
              "-DESBUILD=${DRAWGUI_ESBUILD}" "-DEXTERNALS=${_ext}"
              -P "${_DRAWGUI_PACK_CMAKE_DIR}/DrawguiTsStage.cmake"
      COMMAND "${CMAKE_COMMAND}" -E touch "${_stamp}"
      DEPENDS ${_files}
      COMMENT "drawgui_pack: esbuild ${_entry}"
      VERBATIM)
    set(_src "${_stage}")
    set(_stage_dep "${_stamp}")
  endif()
  set(_flags "")
  if(P_BYTECODE)
    set(_flags --bytecode)
  endif()
  add_custom_command(OUTPUT "${_out}"
    COMMAND drawgui::pack build "${_src}" -o "${_out}" ${_flags}
    DEPENDS ${_files} ${_stage_dep} drawgui::pack
    COMMENT "drawgui_pack: ${_out}"
    VERBATIM)
  set(_outputs "${_out}")
  if(P_EMBED)
    string(MAKE_C_IDENTIFIER "${target}_pack" _sym)
    set(_c "${CMAKE_CURRENT_BINARY_DIR}/${target}_pack_embed.c")
    add_custom_command(OUTPUT "${_c}"
      COMMAND drawgui::pack embed "${_out}" -o "${_c}" --symbol "${_sym}"
      DEPENDS "${_out}" drawgui::pack
      COMMENT "drawgui_pack: embedding ${_out}"
      VERBATIM)
    target_sources(${target} PRIVATE "${_c}")
    list(APPEND _outputs "${_c}")
  endif()
  add_custom_target(${target}_pack DEPENDS ${_outputs})
  add_dependencies(${target} ${target}_pack)
  set_target_properties(${target} PROPERTIES DRAWGUI_PACK_FILE "${_out}")
endfunction()
