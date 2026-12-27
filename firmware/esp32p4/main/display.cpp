// The app draws its 240x320 screen as on the other board. Each finished
// picture is enlarged by the chip's pixel engine (PPA) into the middle of the
// 1024x600 panel: upright 1.875 times (450x600), turned (the typing screens,
// 320x240) 2.5 times (800x600). The PPA scales in 1/16 steps: both are exact.
#include "board.h"
#include <string.h>
#include "board_pins.h"
#include "driver/ledc.h"
#include "driver/ppa.h"
#include "esp_cache.h"
#include "esp_check.h"
#include "esp_heap_caps.h"
#include "esp_lcd_mipi_dsi.h"
#include "theme.h"
#include "ui.h"

constexpr size_t ALIGN = 128;   // the L2 cache line: the PPA's buffers must keep to it
constexpr size_t FB_BYTES = PANEL_W * PANEL_H * 2;
constexpr size_t CANVAS_BYTES = LCD_W * LCD_H * 2;
static_assert(FB_BYTES % ALIGN == 0 && CANVAS_BYTES % ALIGN == 0);

static uint16_t *fb;        // what the panel shows
static uint16_t *canvas;    // the app's whole screen
static ppa_client_handle_t ppa;
static bool turned;
static bool clear_around = true;
static bool lit;            // the first picture is on the panel
static int backlight = 100;

alignas(LV_DRAW_BUF_ALIGN) static uint8_t buf1[LCD_W * 40 * 2];
alignas(LV_DRAW_BUF_ALIGN) static uint8_t buf2[LCD_W * 40 * 2];

Placement display_placement() {
    Placement p;
    p.app_w = turned ? LCD_H : LCD_W;
    p.app_h = turned ? LCD_W : LCD_H;
    p.w = turned ? 800 : 450;
    p.h = PANEL_H;
    // even: the PPA wants no less for some formats, and it costs nothing
    p.x = (PANEL_W - p.w) / 2 & ~1;
    p.y = 0;
    return p;
}

constexpr ledc_mode_t BL_MODE = LEDC_LOW_SPEED_MODE;
constexpr ledc_channel_t BL_CH = LEDC_CHANNEL_1;
constexpr uint32_t BL_MAX = 1023;

static void backlight_set(int percent) {
    ledc_set_duty(BL_MODE, BL_CH, BL_MAX * percent / 100);
    ledc_update_duty(BL_MODE, BL_CH);
}

void platform_backlight(int percent) {
    backlight = LV_CLAMP(0, percent, 100);
    if (lit) backlight_set(backlight);
}

// The app turned its screen (320x240). The panel is wide already, so the
// picture isn't turned, only shown wider. Turned back, the picture is narrower
// than what is on the panel: what was beside it (words being typed) goes too.
void platform_landscape(bool on) {
    turned = on;
    clear_around = true;
}

static void show_canvas() {
    const Placement p = display_placement();
    if (clear_around) {
        clear_around = false;
        const uint16_t c = lv_color_to_u16(th::SURFACE_2);
        for (size_t i = 0; i < FB_BYTES / 2; i++) fb[i] = c;
        ESP_ERROR_CHECK(esp_cache_msync(fb, FB_BYTES, ESP_CACHE_MSYNC_FLAG_DIR_C2M));
    }
    ppa_srm_oper_config_t op = {};
    op.in.buffer = canvas;
    op.in.pic_w = op.in.block_w = p.app_w;
    op.in.pic_h = op.in.block_h = p.app_h;
    op.in.srm_cm = PPA_SRM_COLOR_MODE_RGB565;
    op.out.buffer = fb;
    op.out.buffer_size = FB_BYTES;
    op.out.pic_w = PANEL_W;
    op.out.pic_h = PANEL_H;
    op.out.block_offset_x = p.x;
    op.out.block_offset_y = p.y;
    op.out.srm_cm = PPA_SRM_COLOR_MODE_RGB565;
    op.rotation_angle = PPA_SRM_ROTATION_ANGLE_0;
    op.scale_x = float(p.w) / p.app_w;
    op.scale_y = float(p.h) / p.app_h;
    op.mode = PPA_TRANS_MODE_BLOCKING;
    ESP_ERROR_CHECK(ppa_do_scale_rotate_mirror(ppa, &op));
    if (!lit) {
        lit = true;
        backlight_set(backlight);
    }
}

static void flush_cb(lv_display_t *disp, const lv_area_t *a, uint8_t *px) {
    const int32_t w = lv_area_get_width(a), stride = lv_display_get_horizontal_resolution(disp);
    const uint16_t *src = (const uint16_t *)px;
    for (int32_t y = a->y1; y <= a->y2; y++, src += w)
        memcpy(canvas + y * stride + a->x1, src, w * 2);
    if (lv_display_flush_is_last(disp)) show_canvas();
    lv_display_flush_ready(disp);
}

static void backlight_init() {
    ledc_timer_config_t t = {};
    t.speed_mode = BL_MODE;
    t.duty_resolution = LEDC_TIMER_10_BIT;
    t.timer_num = LEDC_TIMER_1;
    t.freq_hz = 5000;
    t.clk_cfg = LEDC_AUTO_CLK;
    ESP_ERROR_CHECK(ledc_timer_config(&t));
    ledc_channel_config_t c = {};
    c.gpio_num = PIN_PANEL_BL;
    c.speed_mode = BL_MODE;
    c.channel = BL_CH;
    c.timer_sel = LEDC_TIMER_1;
    ESP_ERROR_CHECK(ledc_channel_config(&c));   // duty 0: dark until there is a picture
}

void display_init() {
    backlight_init();
    esp_lcd_panel_handle_t panel;
    ESP_ERROR_CHECK(panel_new(&panel));
    void *p;
    ESP_ERROR_CHECK(esp_lcd_dpi_panel_get_frame_buffer(panel, 1, &p));
    fb = (uint16_t *)p;

    canvas = (uint16_t *)heap_caps_aligned_calloc(ALIGN, 1, CANVAS_BYTES, MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA);
    if (!canvas) canvas = (uint16_t *)heap_caps_aligned_calloc(ALIGN, 1, CANVAS_BYTES, MALLOC_CAP_SPIRAM);
    ESP_ERROR_CHECK(canvas ? ESP_OK : ESP_ERR_NO_MEM);

    ppa_client_config_t pc = {};
    pc.oper_type = PPA_OPERATION_SRM;
    ESP_ERROR_CHECK(ppa_register_client(&pc, &ppa));

    lv_display_t *d = lv_display_create(LCD_W, LCD_H);
    lv_display_set_color_format(d, LV_COLOR_FORMAT_RGB565);
    lv_display_set_flush_cb(d, flush_cb);
    lv_display_set_buffers(d, buf1, buf2, sizeof(buf1), LV_DISPLAY_RENDER_MODE_PARTIAL);
}
