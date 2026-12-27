// GT911 touch on the I2C bus it shares with the camera.
#include "board.h"
#include "esp_check.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_touch_gt911.h"
#include "esp_log.h"
#include "esp_timer.h"

static const char *TAG = "touch";
static esp_lcd_touch_handle_t tp;
static int res_x = PANEL_W, res_y = PANEL_H;   // what the GT911 counts in

// As on the other board: a touch ends when no finger has been reported for
// UP_MS, not at the first read without one.
constexpr int64_t UP_US = 40 * 1000;

static void read_cb(lv_indev_t *, lv_indev_data_t *data) {
    static bool down, ignored;
    static int64_t seen;
    static lv_point_t last;
    esp_lcd_touch_point_data_t pt[1];
    uint8_t n = 0;
    const int64_t now = esp_timer_get_time();
    if (esp_lcd_touch_read_data(tp) == ESP_OK && esp_lcd_touch_get_data(tp, pt, &n, 1) == ESP_OK && n > 0) {
        const Placement p = display_placement();
        int x = int(pt[0].x) * PANEL_W / res_x - p.x;
        int y = int(pt[0].y) * PANEL_H / res_y - p.y;
        // A touch that starts beside the app's screen isn't for it; one that
        // slides out of it stays at its edge.
        if (!down) ignored = x < 0 || x >= p.w || y < 0 || y >= p.h;
        if (!ignored) {
            last.x = LV_CLAMP(0, x * p.app_w / p.w, p.app_w - 1);
            last.y = LV_CLAMP(0, y * p.app_h / p.h, p.app_h - 1);
        }
        down = true;
        seen = now;
    } else if (down && now - seen >= UP_US) {
        down = false;
    }
    data->point = last;
    data->state = down && !ignored ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
}

void touch_init() {
    // The board leaves INT floating at reset, so either address is possible.
    esp_lcd_panel_io_i2c_config_t io_cfg = ESP_LCD_TOUCH_IO_I2C_GT911_CONFIG();
    if (i2c_master_probe(board_i2c(), ESP_LCD_TOUCH_IO_I2C_GT911_ADDRESS, 100) != ESP_OK)
        io_cfg.dev_addr = ESP_LCD_TOUCH_IO_I2C_GT911_ADDRESS_BACKUP;
    io_cfg.scl_speed_hz = 400000;
    esp_lcd_panel_io_handle_t io;
    ESP_ERROR_CHECK(esp_lcd_new_panel_io_i2c(board_i2c(), &io_cfg, &io));

    esp_lcd_touch_config_t cfg = {};
    cfg.x_max = PANEL_W;
    cfg.y_max = PANEL_H;
    cfg.rst_gpio_num = GPIO_NUM_NC;
    cfg.int_gpio_num = GPIO_NUM_NC;
    esp_err_t err = esp_lcd_touch_new_i2c_gt911(io, &cfg, &tp);
    if (err != ESP_OK) {   // the screen still shows: better than a restart loop
        ESP_LOGE(TAG, "GT911: %s", esp_err_to_name(err));
        return;
    }
    // Some units may be set to 800x480 (the vendor's code has a conversion for it).
    uint8_t r[4];
    if (esp_lcd_panel_io_rx_param(io, 0x8048, r, sizeof(r)) == ESP_OK) {
        int x = r[0] | r[1] << 8, y = r[2] | r[3] << 8;
        if (x && y) { res_x = x; res_y = y; }
        ESP_LOGI(TAG, "GT911 counts in %dx%d", x, y);
    }

    lv_indev_t *t = lv_indev_create();
    lv_indev_set_type(t, LV_INDEV_TYPE_POINTER);
    lv_indev_set_read_cb(t, read_cb);
}
