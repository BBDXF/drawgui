# Tiny out-of-tree consumer: proves an INSTALLED drawgui works through
# find_package(drawgui). Used by CI / release workflows, not by the main build:
#   cmake -S tests/consumer -B cbuild -DCMAKE_PREFIX_PATH=<install>
cmake_minimum_required(VERSION 3.24)
project(drawgui_consumer LANGUAGES C)
find_package(drawgui CONFIG REQUIRED)
add_executable(consumer ../abi_shared/smoke.c)
target_link_libraries(consumer PRIVATE drawgui::drawgui_shared)
