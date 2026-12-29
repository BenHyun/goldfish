set(fw "${CMAKE_CURRENT_LIST_DIR}/../..")
file(GLOB app_srcs "${fw}/src/app/*.cpp" "${fw}/src/app/fonts/*.c" "${fw}/src/app/images/*.c")
list(REMOVE_ITEM app_srcs "${fw}/src/app/qrscan.cpp")   # qrscan_k.cpp instead

idf_component_register(
    SRCS "main.cpp" "aside.cpp" "cover.cpp" "display.cpp" "panel.c" "touch.cpp" "camera.cpp" "video.c" "qrscan_k.cpp" ${app_srcs}
    INCLUDE_DIRS "."
    PRIV_INCLUDE_DIRS "${fw}/src/app" "${fw}/include" "../components/k_quirc/src"
    PRIV_REQUIRES lvgl esp_lcd esp_lcd_jd9165 esp_lcd_touch esp_lcd_touch_gt911
                  esp_cam_ov02c10 esp_cam_sensor esp_video
                  esp_driver_gpio esp_driver_i2c esp_driver_ledc esp_driver_ppa
                  esp_hal_usb esp_hal_wdt esp_mm esp_timer esp_psram esp_partition bus_timeout calculator dice_detect dot_qr k_quirc seed_plate wally
)

# A crash must never print or store RAM: it can hold seed or signing buffers.
# Checked here so that no board, overlay or old local sdkconfig can bring it back.
if(NOT CONFIG_ESP_SYSTEM_PANIC_SILENT_REBOOT OR CONFIG_ESP_COREDUMP_ENABLE)
    message(FATAL_ERROR
        "Crash output is on. Set CONFIG_ESP_SYSTEM_PANIC_SILENT_REBOOT=y and "
        "CONFIG_ESP_COREDUMP_ENABLE_TO_NONE=y, or delete the old sdkconfig.")
endif()
if(NOT CONFIG_ESP_CONSOLE_NONE OR NOT CONFIG_ESP_CONSOLE_SECONDARY_NONE)
    message(FATAL_ERROR
        "Log output is on. Set CONFIG_ESP_CONSOLE_NONE=y and "
        "CONFIG_ESP_CONSOLE_SECONDARY_NONE=y, or delete the old sdkconfig.")
endif()
target_compile_definitions(${COMPONENT_LIB} PRIVATE GOLDFISH_ESP32P4 GOLDFISH_WIDE GOLDFISH_PLATE GOLDFISH_COVER)
target_linker_script(${COMPONENT_LIB} INTERFACE "internal_ram.ld")
if(CONFIG_GOLDFISH_DUAL_BOOT)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE GOLDFISH_DUAL)
endif()
if(NOT CONFIG_GOLDFISH_USB_OFF)
    target_compile_definitions(${COMPONENT_LIB} PRIVATE GOLDFISH_USB_SERIAL)
endif()
# ESP-IDF turns warnings into errors; the app's (%d for int32_t, say) are the
# other targets' business.
target_compile_options(${COMPONENT_LIB} PRIVATE -Wno-missing-field-initializers)
set_source_files_properties(${app_srcs} PROPERTIES COMPILE_OPTIONS "-Wno-error;-Wno-format;-Wno-deprecated-enum-enum-conversion;-Wno-maybe-uninitialized")

# The version the home screen shows, as ../version.py makes it for the others.
execute_process(COMMAND git describe --tags --exact-match --match "v*"
    WORKING_DIRECTORY "${fw}" OUTPUT_VARIABLE version OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
if(NOT version)
    execute_process(COMMAND git rev-parse --short=7 HEAD
        WORKING_DIRECTORY "${fw}" OUTPUT_VARIABLE version OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
endif()
if(NOT version)
    set(version "unknown")
endif()
file(CONFIGURE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/gen/version.h"
     CONTENT "#pragma once\n#define FW_VERSION \"@version@\"\n" @ONLY)
target_include_directories(${COMPONENT_LIB} BEFORE PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/gen")
