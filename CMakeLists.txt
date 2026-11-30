# Tab5 PC (nano_386) on ESP-IDF 6.1.1 -- Route B
# USB Host comes from IDF 6.1.1 (verified: NEW_DEV addr=1 on this board),
# the application source is the Arduino sketch with a thin Arduino shim.
cmake_minimum_required(VERSION 3.16)

include($ENV{IDF_PATH}/tools/cmake/project.cmake)

# ---- target board selection --------------------------------------------------
# One firmware, several ESP32-P4 boards. Pick yours at configure time:
#     idf.py build                          (default: nano386)
#     idf.py -DESP386_TARGET=p4wifi6kit build
# Each board's pin map lives in main/targets/<board>.h -- see docs/PORTING.md
# to add your own.
set(ESP386_TARGET "nano386" CACHE STRING "Target board: nano386 | p4wifi6kit | osptek_c5")
string(TOUPPER "${ESP386_TARGET}" ESP386_TARGET_UPPER)
string(REPLACE "-" "_" ESP386_TARGET_UPPER "${ESP386_TARGET_UPPER}")
idf_build_set_property(COMPILE_OPTIONS "-DESP386_TARGET_${ESP386_TARGET_UPPER}" APPEND)
message(STATUS "ESP386 target board: ${ESP386_TARGET}")

# The sketch ships its own lv_conf.h (a copy is placed in lvgl's src/ so the
# library and the app see identical struct layouts, as in the Arduino build).
idf_build_set_property(COMPILE_OPTIONS "-DLV_CONF_INCLUDE_SIMPLE" APPEND)
idf_build_set_property(COMPILE_OPTIONS "-DNANO_DYNAMIC_FMOPL" APPEND)
idf_build_set_property(COMPILE_OPTIONS "-Wno-error=cpp" APPEND)
idf_build_set_property(COMPILE_OPTIONS "-Wno-deprecated-declarations" APPEND)
idf_build_set_property(COMPILE_OPTIONS "-Wno-error=unused-function" APPEND)
idf_build_set_property(COMPILE_OPTIONS "-Wno-error=unused-variable" APPEND)

project(nano386_idf)
