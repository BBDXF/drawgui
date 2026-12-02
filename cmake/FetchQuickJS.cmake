# ============================================================================
# FetchQuickJS.cmake - obtain quickjs-ng (pinned release tag) and expose its
# static library as drawgui::quickjs.
#
# Same supply-chain discipline as FetchDoctest.cmake: the release tarball is
# verified by SHA256 on every configure; a mismatch deletes it and hard-errors.
# Unlike doctest, a failed DOWNLOAD is not fatal: DRAWGUI_BUILD_QJS defaults
# to ON "if the fetch works", so the caller gets DRAWGUI_QJS_AVAILABLE=OFF and
# a warning, and the rest of the build proceeds without the JS host.
#
# quickjs-ng is MIT licensed, plain C11, and builds with gcc, clang and MSVC.
# Only its `qjs` library target is built (EXCLUDE_FROM_ALL; its CLI, qjsc,
# examples and tests are never compiled).
# ============================================================================

if(DEFINED DRAWGUI_FETCH_QUICKJS_INCLUDED)
  return()
endif()
set(DRAWGUI_FETCH_QUICKJS_INCLUDED TRUE)

set(DRAWGUI_QUICKJS_VERSION "0.18.0"
    CACHE STRING "quickjs-ng release tag to consume, without the leading v")
set(DRAWGUI_QUICKJS_SHA256 "28bcd89aa3683fd2a946537e5ce3f11cc46b5cbf3383c7561aaef3df5ff9f1dd"
    CACHE STRING "Expected SHA256 of the quickjs-ng release tarball")
set(DRAWGUI_QUICKJS_URL
    "https://github.com/quickjs-ng/quickjs/archive/refs/tags/v${DRAWGUI_QUICKJS_VERSION}.tar.gz"
    CACHE STRING "Where the quickjs-ng tarball is fetched from")

set(DRAWGUI_QJS_AVAILABLE OFF)

get_filename_component(_dg_qjs_root
    "${CMAKE_CURRENT_LIST_DIR}/../third_party/quickjs-ng-${DRAWGUI_QUICKJS_VERSION}" ABSOLUTE)
set(_dg_qjs_tar "${_dg_qjs_root}.tar.gz")
set(_dg_qjs_src "${_dg_qjs_root}/quickjs-${DRAWGUI_QUICKJS_VERSION}")

if(NOT EXISTS "${_dg_qjs_src}/CMakeLists.txt")
  message(STATUS "Downloading quickjs-ng ${DRAWGUI_QUICKJS_VERSION}")
  file(DOWNLOAD "${DRAWGUI_QUICKJS_URL}" "${_dg_qjs_tar}"
       EXPECTED_HASH SHA256=${DRAWGUI_QUICKJS_SHA256}
       STATUS _dg_qjs_status TLS_VERIFY ON)
  list(GET _dg_qjs_status 0 _dg_qjs_code)
  if(NOT _dg_qjs_code EQUAL 0)
    list(GET _dg_qjs_status 1 _dg_qjs_msg)
    file(REMOVE "${_dg_qjs_tar}")
    message(WARNING "FetchQuickJS.cmake: could not fetch quickjs-ng "
      "${DRAWGUI_QUICKJS_VERSION} (${_dg_qjs_code}): ${_dg_qjs_msg}. "
      "The QuickJS host (drawgui_qjs) will not be built.")
  else()
    file(MAKE_DIRECTORY "${_dg_qjs_root}")
    file(ARCHIVE_EXTRACT INPUT "${_dg_qjs_tar}" DESTINATION "${_dg_qjs_root}")
  endif()
endif()

if(EXISTS "${_dg_qjs_src}/CMakeLists.txt")
  set(QJS_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
  set(QJS_ENABLE_INSTALL OFF CACHE BOOL "" FORCE)
  set(QJS_BUILD_CLI_STATIC OFF CACHE BOOL "" FORCE)
  set(QJS_BUILD_LIBC OFF CACHE BOOL "" FORCE)
  add_subdirectory("${_dg_qjs_src}" "${CMAKE_BINARY_DIR}/third_party/quickjs-ng" EXCLUDE_FROM_ALL)
  add_library(drawgui_quickjs INTERFACE)
  target_link_libraries(drawgui_quickjs INTERFACE qjs)
  add_library(drawgui::quickjs ALIAS drawgui_quickjs)
  set(DRAWGUI_QUICKJS_INCLUDE_DIR "${_dg_qjs_src}")
  set(DRAWGUI_QJS_AVAILABLE ON)
  message(STATUS "quickjs-ng: ${DRAWGUI_QUICKJS_VERSION} (SHA256 verified)")
endif()
