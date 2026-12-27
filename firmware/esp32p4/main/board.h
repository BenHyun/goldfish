#pragma once
// Guition JC1060P470C_I_W_Y, from its schematic.
#include "driver/i2c_master.h"
#include "esp_err.h"
#include "esp_lcd_panel_ops.h"

#define PANEL_W 1024
#define PANEL_H 600
#define PIN_PANEL_RST 0
#define PIN_PANEL_BL 23
#define PIN_I2C_SDA 7    // touch and camera
#define PIN_I2C_SCL 8
#define PIN_C6_EN 54     // the ESP32-C6 (Wi-Fi and Bluetooth): low holds it in reset

#ifdef __cplusplus
extern "C" {
#endif
// The JD9165 over MIPI-DSI, RGB565, one frame buffer.
esp_err_t panel_new(esp_lcd_panel_handle_t *panel);
i2c_master_bus_handle_t board_i2c(void);
#ifdef __cplusplus
}

#include <lvgl.h>
void display_init();
void touch_init();
void camera_init();
// Where the app's screen sits on the panel, for the touches.
struct Placement { int x, y, w, h, app_w, app_h; };
Placement display_placement();
#endif
