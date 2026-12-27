// The app's camera (../../src/app/qrscan.h) on the board's OV02C10. The
// sensor sends 800x800, about 30 a second. Its middle 768x576 becomes a
// 480x360 grayscale picture: twice the other board's 240x180, so QR codes get
// four times the pixels, and exactly the "sharper picture" (CAM_ZOOM) that
// handwritten words are cut from.
#include "board.h"
#include <stdio.h>
#include <string.h>
#include "driver/ppa.h"
#include "esp_check.h"
#include "esp_heap_caps.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "qrscan.h"
#include "video.h"

constexpr int OUT_W = 480, OUT_H = 360;              // the frames
constexpr int STILL_W = OUT_W / CAM_ZOOM, STILL_H = OUT_H / CAM_ZOOM;
constexpr int VIEW_W = 768, VIEW_H = 576;            // of the sensor's: scaled by 10/16
constexpr int ZOOM_W = VIEW_W / 2, ZOOM_H = VIEW_H / 2;   // Scan QR's 2x: by 20/16
constexpr size_t SLOT = OUT_W * OUT_H;
constexpr size_t RGB_BYTES = SLOT * 2;
constexpr size_t ROOM = 4 * STILL_W * STILL_H;       // the still, and the words' strips after it
constexpr size_t ALIGN = 128;
static_assert(RGB_BYTES % ALIGN == 0, "the PPA's buffer is whole cache lines");

// Three pictures: one the app reads, the newest whole one, and one to write.
static uint8_t *slot[3];
static uint8_t *rgb;             // the PPA's output, before it is made gray
static uint8_t *still;
static ppa_client_handle_t ppa;
static SemaphoreHandle_t lock;   // the four below
static int ready = -1;           // a picture the app hasn't had yet
static int shown = -1;           // the one last given to the app
static uint32_t count;           // pictures since the start
static bool ready_zoomed;

static bool works, running, still_held;
static volatile bool qr_zoom, turned;
static int64_t last_us;          // when the app last got a picture, or the camera started
static char cam_err[40];

static void wipe(void *p, size_t n) {
    if (!p) return;
    memset(p, 0, n);
    __asm__ volatile("" : : "r"(p) : "memory");
}

static void to_gray(uint8_t *out) {
    // 0.299 R + 0.587 G + 0.114 B, from 5, 6 and 5 bits to 8
    const uint16_t *in = (const uint16_t *)rgb;
    for (size_t i = 0; i < SLOT; i++) {
        const uint32_t p = in[i];
        out[i] = uint8_t(((p >> 11) * 629 + (p >> 5 & 63) * 608 + (p & 31) * 240) >> 8);
    }
}

// On the video task (core 1).
static void on_frame(const uint8_t *frame, int w, int h) {
    const bool z = qr_zoom;
    const int cw = z ? ZOOM_W : VIEW_W, ch = z ? ZOOM_H : VIEW_H;
    if (w < cw || h < ch) return;
    ppa_srm_oper_config_t op = {};
    op.in.buffer = frame;
    op.in.pic_w = w;
    op.in.pic_h = h;
    op.in.block_w = cw;
    op.in.block_h = ch;
    op.in.block_offset_x = (w - cw) / 2;
    op.in.block_offset_y = (h - ch) / 2;
    op.in.srm_cm = PPA_SRM_COLOR_MODE_RGB565;
    op.out.buffer = rgb;
    op.out.buffer_size = RGB_BYTES;
    op.out.pic_w = OUT_W;
    op.out.pic_h = OUT_H;
    op.out.srm_cm = PPA_SRM_COLOR_MODE_RGB565;
    op.rotation_angle = turned ? PPA_SRM_ROTATION_ANGLE_180 : PPA_SRM_ROTATION_ANGLE_0;
    op.scale_x = float(OUT_W) / cw;
    op.scale_y = float(OUT_H) / ch;
    op.mode = PPA_TRANS_MODE_BLOCKING;
    if (ppa_do_scale_rotate_mirror(ppa, &op) != ESP_OK) return;

    // Only this task fills slots, so the one picked stays free without the lock.
    xSemaphoreTake(lock, portMAX_DELAY);
    int s = 0;
    while (s == ready || s == shown) s++;
    xSemaphoreGive(lock);
    to_gray(slot[s]);
    xSemaphoreTake(lock, portMAX_DELAY);
    ready = s;
    ready_zoomed = z;
    count++;
    xSemaphoreGive(lock);
}

void camera_init() {
    lock = xSemaphoreCreateMutex();
    bool ok = lock != nullptr;
    for (uint8_t *&s : slot) ok &= (s = (uint8_t *)heap_caps_calloc(1, SLOT, MALLOC_CAP_SPIRAM)) != nullptr;
    ok &= (still = (uint8_t *)heap_caps_calloc(1, ROOM, MALLOC_CAP_SPIRAM)) != nullptr;
    ok &= (rgb = (uint8_t *)heap_caps_aligned_calloc(ALIGN, 1, RGB_BYTES, MALLOC_CAP_SPIRAM)) != nullptr;
    ppa_client_config_t pc = {};
    pc.oper_type = PPA_OPERATION_SRM;
    ok &= ppa_register_client(&pc, &ppa) == ESP_OK;
    if (!ok) {
        snprintf(cam_err, sizeof(cam_err), "Out of memory");
        return;
    }
    if (video_init(board_i2c()) != ESP_OK) {   // the ribbon, most often
        snprintf(cam_err, sizeof(cam_err), "Not found: check its cable");
        return;
    }
    works = true;
}

static bool start() {
    if (running) return true;
    if (!works) return false;
    ready = shown = -1;
    if (video_start(on_frame, 1) != ESP_OK) {
        snprintf(cam_err, sizeof(cam_err), "Doesn't start: plug in again");
        return false;
    }
    last_us = esp_timer_get_time();
    running = true;
    return true;
}

const uint8_t *platform_camera_frame(int *width, int *height) {
    if (!start()) return nullptr;
    xSemaphoreTake(lock, portMAX_DELAY);
    int s = ready;
    if (s >= 0) { shown = s; ready = -1; }
    xSemaphoreGive(lock);
    if (s < 0) {
        if (esp_timer_get_time() - last_us > 2000000)
            snprintf(cam_err, sizeof(cam_err), "No picture: check its cable");
        return nullptr;
    }
    last_us = esp_timer_get_time();
    cam_err[0] = 0;
    *width = OUT_W;
    *height = OUT_H;
    return slot[s];
}

const char *platform_camera_error() { return cam_err[0] ? cam_err : nullptr; }

// The picture the preview showed, at its size.
uint8_t *platform_camera_still(int *width, int *height, size_t *room) {
    if (!running || shown < 0) return nullptr;
    const uint8_t *in = slot[shown];   // the video task leaves it alone while it's `shown`
    wipe(still, ROOM);
    for (int y = 0; y < STILL_H; y++)
        for (int x = 0; x < STILL_W; x++) {
            const uint8_t *p = in + y * CAM_ZOOM * OUT_W + x * CAM_ZOOM;
            still[y * STILL_W + x] = uint8_t((p[0] + p[1] + p[OUT_W] + p[OUT_W + 1] + 2) / 4);
        }
    static_assert(CAM_ZOOM == 2, "the mean of 2x2");
    still_held = true;
    *width = STILL_W;
    *height = STILL_H;
    *room = ROOM;
    return still;
}

void platform_camera_still_free() {
    if (still_held) wipe(still, ROOM);
    still_held = false;
}

// Rows of a new picture. After a start the exposure takes some to settle.
bool platform_camera_band(int y0, int rows, uint8_t *buf) {
    if (y0 < 0 || rows <= 0 || y0 + rows > OUT_H) return false;
    const bool woken = !running;
    if (!start()) return false;
    xSemaphoreTake(lock, portMAX_DELAY);
    const uint32_t want = count + (woken ? 10 : 2);   // 2: the next one may have been under way
    xSemaphoreGive(lock);
    const int64_t t0 = esp_timer_get_time();
    for (;;) {
        xSemaphoreTake(lock, portMAX_DELAY);
        const bool have = int32_t(count - want) >= 0 && ready >= 0 && !ready_zoomed;
        if (have) { shown = ready; ready = -1; }
        xSemaphoreGive(lock);
        if (have) break;
        if (esp_timer_get_time() - t0 > 1500000) {
            snprintf(cam_err, sizeof(cam_err), "No picture: check its cable");
            return false;
        }
        vTaskDelay(pdMS_TO_TICKS(3));
    }
    memcpy(buf, slot[shown] + y0 * OUT_W, size_t(rows) * OUT_W);
    return true;
}

void platform_camera_stop() {
    if (!running) return;
    running = false;
    // its frames can be pictures of a seed; the still is the app's to give back
    video_stop();
    ready = shown = -1;
    for (uint8_t *s : slot) wipe(s, SLOT);
    wipe(rgb, RGB_BYTES);
}

void platform_camera_zoom(bool on) { qr_zoom = on; }
void platform_camera_rotate() { turned = !turned; }
// The ISP's exposure control picks its own times here.
void platform_camera_long_exposure(bool) {}
bool platform_camera_still_average() { return false; }
