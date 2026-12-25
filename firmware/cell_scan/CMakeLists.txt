# cell_scan: NoModem's LTE cell scanner (nomodem/, a submodule) on the watch's original ESP32. Receive only.
# A firmware of its own: it takes the place of the watch's until that is flashed again. See README.md.
cmake_minimum_required(VERSION 3.22)

set(ENV{IDF_COMPONENT_MANAGER} 0) # Nothing to download
set(EXTRA_COMPONENT_DIRS "${CMAKE_CURRENT_LIST_DIR}/nomodem/components/common/sdr_os")
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
idf_build_set_property(MINIMAL_BUILD ON)
project(cell_scan)
