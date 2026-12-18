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
set(ESP386_TARGET "nano386" CACHE STRING "Target board: nano386 | p4wifi6kit | osptek_c5 | xc_34c | xc_4c | nano_w700 | pico_w700")
string(TOUPPER "${ESP386_TARGET}" ESP386_TARGET_UPPER)
string(REPLACE "-" "_" ESP386_TARGET_UPPER "${ESP386_TARGET_UPPER}")
idf_build_set_property(COMPILE_OPTIONS "-DESP386_TARGET_${ESP386_TARGET_UPPER}" APPEND)
message(STATUS "ESP386 target board: ${ESP386_TARGET}")

# ---- WiFi co-processor selection (C5 vs C6) ---------------------------------
# The board decides which co-processor is soldered down. Keep that choice in
# one place instead of hand-editing a generated sdkconfig per board:
#   nano386, p4wifi6kit -> ESP32-C6
#   osptek_c5          -> ESP32-C5
# Override for a new board with -DESP386_COPROC=c5|c6 (see docs/PORTING.md).
set(ESP386_COPROC "" CACHE STRING "WiFi co-processor: c5 | c6 (empty = derive from board)")
if(ESP386_COPROC STREQUAL "")
  if(ESP386_TARGET STREQUAL "osptek_c5")
    set(ESP386_COPROC "c5")
  elseif(ESP386_TARGET STREQUAL "pico_w700")
    set(ESP386_COPROC "none")   # Pico has no on-board WiFi co-processor
  else()
    set(ESP386_COPROC "c6")
  endif()
endif()
if(NOT ESP386_COPROC STREQUAL "c5" AND NOT ESP386_COPROC STREQUAL "c6" AND NOT ESP386_COPROC STREQUAL "none")
  message(FATAL_ERROR "ESP386_COPROC must be c5, c6 or none, got '${ESP386_COPROC}'")
endif()
message(STATUS "ESP386 WiFi co-processor: ${ESP386_COPROC}")

# The generated sdkconfig is never edited by hand; changing board/coproc is a
# configure-time choice and Kconfig regenerates it. Setting SDKCONFIG_DEFAULTS
# replaces IDF's auto-detected sdkconfig.defaults, so list the common file
# first, then the coproc fragment (later files win on a Kconfig choice).
set(SDKCONFIG_DEFAULTS "${CMAKE_CURRENT_LIST_DIR}/sdkconfig.defaults")
if(NOT ESP386_COPROC STREQUAL "none")
  list(APPEND SDKCONFIG_DEFAULTS "${CMAKE_CURRENT_LIST_DIR}/sdkconfig.defaults.coproc_${ESP386_COPROC}")
endif()

# The sketch ships its own lv_conf.h (a copy is placed in lvgl's src/ so the
# library and the app see identical struct layouts, as in the Arduino build).
idf_build_set_property(COMPILE_OPTIONS "-DLV_CONF_INCLUDE_SIMPLE" APPEND)
idf_build_set_property(COMPILE_OPTIONS "-DNANO_DYNAMIC_FMOPL" APPEND)
idf_build_set_property(COMPILE_OPTIONS "-Wno-error=cpp" APPEND)
idf_build_set_property(COMPILE_OPTIONS "-Wno-deprecated-declarations" APPEND)
idf_build_set_property(COMPILE_OPTIONS "-Wno-error=unused-function" APPEND)
idf_build_set_property(COMPILE_OPTIONS "-Wno-error=unused-variable" APPEND)

project(nano386_idf)
