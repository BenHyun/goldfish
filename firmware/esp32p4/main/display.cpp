// The app draws its wide layout (GOLDFISH_WIDE, 512x300). What changed of each
// picture is doubled by the chip's pixel engine (PPA) onto the 1024x600 panel.
#include "board.h"
#include <string.h>
#include "driver/ledc.h"
#include "driver/ppa.h"
#include "esp_cache.h"
#include "esp_check.h"
#include "esp_heap_caps.h"
#include "esp_lcd_mipi_dsi.h"
#include "esp_system.h"
#include "theme.h"
#include "ui.h"

constexpr size_t ALIGN = 128;   // the L2 cache line: the PPA's buffers must keep to it
constexpr size_t FB_BYTES = PANEL_W * PANEL_H * 2;
constexpr int SCALE = PANEL_W / th::W;
static_assert(th::W * SCALE == PANEL_W && th::H * SCALE == PANEL_H, "the app fills the panel");
constexpr size_t CANVAS_BYTES = th::W * th::H * 2;
static_assert(FB_BYTES % ALIGN == 0 && CANVAS_BYTES % ALIGN == 0);

static uint16_t *fb;        // what the panel shows
static uint16_t *canvas;    // the app's whole screen
static ppa_client_handle_t ppa;
static lv_area_t changed;   // since the last picture, all of it in one box
static bool any_changed;
static bool lit;            // the first picture is on the panel
static int backlight = 100;

alignas(LV_DRAW_BUF_ALIGN) static uint8_t buf1[th::W * 20 * 2];
alignas(LV_DRAW_BUF_ALIGN) static uint8_t buf2[th::W * 20 * 2];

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

void platform_landscape(bool) {}   // the wide layout is never turned

static void show_canvas() {
    if (!any_changed) return;
    any_changed = false;
    ppa_srm_oper_config_t op = {};
    op.in.buffer = canvas;
    op.in.pic_w = th::W;
    op.in.pic_h = th::H;
    op.in.block_w = lv_area_get_width(&changed);
    op.in.block_h = lv_area_get_height(&changed);
    op.in.block_offset_x = changed.x1;
    op.in.block_offset_y = changed.y1;
    op.in.srm_cm = PPA_SRM_COLOR_MODE_RGB565;
    op.out.buffer = fb;
    op.out.buffer_size = FB_BYTES;
    op.out.pic_w = PANEL_W;
    op.out.pic_h = PANEL_H;
    op.out.block_offset_x = changed.x1 * SCALE;
    op.out.block_offset_y = changed.y1 * SCALE;
    op.out.srm_cm = PPA_SRM_COLOR_MODE_RGB565;
    op.rotation_angle = PPA_SRM_ROTATION_ANGLE_0;
    op.scale_x = op.scale_y = SCALE;
    op.mode = PPA_TRANS_MODE_BLOCKING;
    ESP_ERROR_CHECK(ppa_do_scale_rotate_mirror(ppa, &op));
    if (!lit) {
        lit = true;
        backlight_set(backlight);
    }
}

static void flush_cb(lv_display_t *disp, const lv_area_t *a, uint8_t *px) {
    const int32_t w = lv_area_get_width(a);
    const uint16_t *src = (const uint16_t *)px;
    for (int32_t y = a->y1; y <= a->y2; y++, src += w)
        memcpy(canvas + y * th::W + a->x1, src, w * 2);
    if (!any_changed) changed = *a;
    else {
        changed.x1 = LV_MIN(changed.x1, a->x1); changed.y1 = LV_MIN(changed.y1, a->y1);
        changed.x2 = LV_MAX(changed.x2, a->x2); changed.y2 = LV_MAX(changed.y2, a->y2);
    }
    any_changed = true;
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

void display_off() {
    backlight_set(0);
    panel_sleep();
}

void display_init() {
    backlight_init();
    esp_lcd_panel_handle_t panel;
    ESP_ERROR_CHECK(panel_new(&panel));
    ESP_ERROR_CHECK(esp_register_shutdown_handler(display_off));   // before every esp_restart()
    void *p;
    ESP_ERROR_CHECK(esp_lcd_dpi_panel_get_frame_buffer(panel, 1, &p));
    fb = (uint16_t *)p;

    canvas = (uint16_t *)heap_caps_aligned_calloc(ALIGN, 1, CANVAS_BYTES, MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA);
    if (!canvas) canvas = (uint16_t *)heap_caps_aligned_calloc(ALIGN, 1, CANVAS_BYTES, MALLOC_CAP_SPIRAM);
    ESP_ERROR_CHECK(canvas ? ESP_OK : ESP_ERR_NO_MEM);

    ppa_client_config_t pc = {};
    pc.oper_type = PPA_OPERATION_SRM;
    ESP_ERROR_CHECK(ppa_register_client(&pc, &ppa));

    lv_display_t *d = lv_display_create(th::W, th::H);
    lv_display_set_color_format(d, LV_COLOR_FORMAT_RGB565);
    lv_display_set_flush_cb(d, flush_cb);
    lv_display_set_buffers(d, buf1, buf2, sizeof(buf1), LV_DISPLAY_RENDER_MODE_PARTIAL);
}
