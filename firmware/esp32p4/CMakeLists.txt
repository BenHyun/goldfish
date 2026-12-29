# Goldfish on the Guition JC1060P470C_I_W_Y (ESP32-P4, 7" 1024x600).
# The app itself is ../src/app, shared with the RP2350 board and the simulator.
cmake_minimum_required(VERSION 3.22)

if(NOT EXISTS "${CMAKE_CURRENT_LIST_DIR}/components/wally/libwally-core/src/secp256k1/include")
    message(FATAL_ERROR "libwally-core is missing: git submodule update --init --recursive")
endif()

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
# Only what main needs: no Wi-Fi or Bluetooth stack is even compiled.
idf_build_set_property(MINIMAL_BUILD ON)
project(goldfish)

# LVGL is configured by the file the other targets use, ../include/lv_conf.h
# (CONFIG_LV_CONF_SKIP is off), not by Kconfig.
foreach(name lvgl__lvgl lvgl)
    if(TARGET __idf_${name})
        target_include_directories(__idf_${name} PUBLIC "${CMAKE_CURRENT_LIST_DIR}/../include")
    endif()
endforeach()
