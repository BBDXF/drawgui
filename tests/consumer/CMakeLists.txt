# Tiny out-of-tree consumer: proves an INSTALLED drawgui works through
# find_package(drawgui). Used by CI / release workflows, not by the main build:
#   cmake -S tests/consumer -B cbuild -DCMAKE_PREFIX_PATH=<install>
cmake_minimum_required(VERSION 3.24)
project(drawgui_consumer LANGUAGES C)
find_package(drawgui CONFIG REQUIRED)
add_executable(consumer ../abi_shared/smoke.c)
target_link_libraries(consumer PRIVATE drawgui::drawgui_shared)

# Optional: the "js" component (drawgui::js, libdrawgui_js).
find_package(drawgui CONFIG QUIET COMPONENTS js)
if(drawgui_js_FOUND)
  add_executable(js_smoke js_smoke.c)
  target_link_libraries(js_smoke PRIVATE drawgui::js)
endif()

# drawgui_add_pack(... EMBED): pack compiled into an exe (needs component js for drawgui::pack).
if(drawgui_js_FOUND)
  add_executable(pack_embed pack_embed.c)
  target_link_libraries(pack_embed PRIVATE drawgui::drawgui_shared)
  drawgui_add_pack(pack_embed DIR ${CMAKE_CURRENT_LIST_DIR}/pack EMBED)
endif()
