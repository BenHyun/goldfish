// ../../src/app/qrscan.h with Kern's two QR readers, in place of
// ../../src/app/qrscan.cpp:
// - k_quirc: its threshold follows the light across the picture, so a shadow
//   over the code doesn't hide it. Versions up to 27 (125x125 modules).
// - dot_qr: SeedQRs marked as one dot a module, or punched as dents in metal.
//   It draws them again as a solid code for k_quirc. Versions 1 to 3, which
//   hold every SeedQR. It takes many times longer than k_quirc, so it works on
//   the other core while the screen goes on.
#include "qrscan.h"
#include <atomic>
#include <stdlib.h>
#include <string.h>
#ifdef ESP_PLATFORM
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#elif defined(QRSCAN_THREADS)
#include <thread>
#endif
extern "C" {
#include <dot_qr.h>
#include <k_quirc.h>
#include <k_quirc_internal.h>   // num_capstones: finder patterns seen; k_quirc_bzero
}

static_assert(QR_MODE_NUMERIC == K_QUIRC_DATA_TYPE_NUMERIC && QR_MODE_ALPHA == K_QUIRC_DATA_TYPE_ALPHA &&
              QR_MODE_BYTE == K_QUIRC_DATA_TYPE_BYTE && QR_MODE_KANJI == K_QUIRC_DATA_TYPE_KANJI, "k_quirc's modes");

// Dots are looked for after this many frames in a row without a solid code.
constexpr int NO_CODE = 3;

// One search for dots, handed back and forth between the scanner's task and the
// worker's. `state` says whose it is; whoever finds it ORPHAN frees it.
enum { IDLE, BUSY, DONE, ORPHAN };   // BUSY: the worker's; IDLE and DONE: the scanner's
struct DotSearch {
    dot_qr_t *dots;    // the middle square of a frame
    int side;
    bool found;
    std::atomic<int> state;
};

static k_quirc_t *q;
static DotSearch *search;   // null if out of memory
static int qw, qh;
static int no_code;      // frames in a row without a solid code
static int finders;
static bool located;
static bool dots_seen;   // the last search found a code's corner patterns
static int outline[8];

// k_quirc gives every mode the QR's segments use, one bit each.
static int highest(int modes) {
    while (modes & (modes - 1)) modes &= modes - 1;
    return modes;
}

static void search_free(DotSearch *s) {
    if (!s) return;
    dot_qr_free(s->dots);   // wipes it
    free(s);
}

// On the worker: draws the code over the square it was read from.
static void search_run(DotSearch *s) {
    s->found = dot_qr_redraw(s->dots, dot_qr_frame(s->dots));
    int was = BUSY;
    if (!s->state.compare_exchange_strong(was, DONE)) search_free(s);   // scanning stopped meanwhile
}

#ifdef ESP_PLATFORM
static QueueHandle_t searches;
static void search_task(void *) {
    for (DotSearch *s;;)
        if (xQueueReceive(searches, &s, portMAX_DELAY) == pdTRUE) search_run(s);
}
// Internal RAM for the stack, as for the other tasks that see secrets. Below them all.
static bool worker_start() {
    if (searches) return true;
    QueueHandle_t made = xQueueCreate(2, sizeof(DotSearch *));
    if (!made) return false;
    searches = made;
    if (xTaskCreatePinnedToCore(search_task, "dots", 12 * 1024, nullptr, 1, nullptr, 1) == pdPASS) return true;
    vQueueDelete(made);
    searches = nullptr;
    return false;
}
static bool worker_give(DotSearch *s) { return xQueueSend(searches, &s, 0) == pdTRUE; }
#elif defined(QRSCAN_THREADS)   // tests on a PC
static bool worker_start() { return true; }
static bool worker_give(DotSearch *s) { std::thread(search_run, s).detach(); return true; }
#else
static bool worker_start() { return true; }
static bool worker_give(DotSearch *s) { search_run(s); return true; }
#endif

static DotSearch *search_new(int side) {
    if (!worker_start()) return nullptr;
    DotSearch *s = (DotSearch *)calloc(1, sizeof(DotSearch));
    if (!s) return nullptr;
    s->dots = dot_qr_new(side);
    s->side = side;
    if (s->dots) return s;
    free(s);
    return nullptr;
}

// Scanning is over. The worker may still be at it for a moment: then it frees it.
static void search_drop() {
    DotSearch *s = search;
    search = nullptr;
    int was = BUSY;
    if (s && !s->state.compare_exchange_strong(was, ORPHAN)) search_free(s);
}

bool qrscan_init(int width, int height) {
    if (!q) q = k_quirc_new();
    if (!q || k_quirc_resize(q, width, height) < 0) return false;
    const int s = width < height ? width : height;
    if (search && s != search->side) search_drop();
    if (!search) search = search_new(s);
    qw = width; qh = height;
    no_code = 0;
    dots_seen = false;
    return true;
}

// The frame's codes, the first that reads into `out`.
static bool read_codes(QrPayload *out) {
    bool found = false;
    const int n = k_quirc_count(q);
    for (int i = 0; i < n && !found; i++) {
        static k_quirc_result_t r;   // static: a 3.5KB payload
        const bool read = k_quirc_decode(q, i, &r) == K_QUIRC_SUCCESS && r.valid &&
                          size_t(r.data.payload_len) <= sizeof(out->data);
        if (read || i == 0)   // the outline: the code read, else the first one seen
            for (int c = 0; c < 4; c++) { outline[2 * c] = r.corners[c].x; outline[2 * c + 1] = r.corners[c].y; }
        if (read) {
            memcpy(out->data, r.data.payload, r.data.payload_len);
            out->len = r.data.payload_len;
            out->mode = highest(r.data.data_type);
            found = true;
        }
        k_quirc_bzero(&r, sizeof(r));   // it can hold a seed; k_quirc wipes its own copies
    }
    return found;
}

// The middle square of the frame, to the worker.
static void look_for_dots(const uint8_t *gray) {
    const int side = search->side, x0 = (qw - side) / 2, y0 = (qh - side) / 2;
    uint8_t *sq = dot_qr_frame(search->dots);
    for (int y = 0; y < side; y++) memcpy(sq + y * side, gray + (y0 + y) * qw + x0, side);
    search->state = BUSY;
    if (worker_give(search)) return;
    k_quirc_bzero(sq, size_t(side) * side);
    search->state = IDLE;
}

// What the worker made of it. Not worth reading once a solid code is in view.
static bool read_dots(bool wanted, QrPayload *out) {
    const int side = search->side, x0 = (qw - side) / 2, y0 = (qh - side) / 2;
    uint8_t *sq = dot_qr_frame(search->dots);
    bool found = false;
    dots_seen = search->found;
    uint8_t *img = wanted && search->found ? k_quirc_begin(q, nullptr, nullptr) : nullptr;
    if (img) {
        memset(img, 255, size_t(qw) * qh);
        for (int y = 0; y < side; y++) memcpy(img + (y0 + y) * qw + x0, sq + y * side, side);
        k_quirc_end(q, false);
        found = read_codes(out);
    }
    k_quirc_bzero(sq, size_t(side) * side);
    search->state = IDLE;
    return found;
}

bool qrscan_frame(const uint8_t *gray, QrPayload *out) {
    finders = 0;
    located = false;
    uint8_t *img = q ? k_quirc_begin(q, nullptr, nullptr) : nullptr;
    if (!img) return false;
    memcpy(img, gray, size_t(qw) * qh);
    k_quirc_end(q, false);
    finders = q->num_capstones;
    located = k_quirc_count(q) > 0;
    bool found = read_codes(out);
    if (located) { no_code = 0; dots_seen = false; }
    else if (no_code < NO_CODE) no_code++;
    // no outline for dots: it would be the drawn code's
    if (search && search->state == IDLE && no_code >= NO_CODE) look_for_dots(gray);
    if (search && search->state == DONE) found |= read_dots(!located, out);
    // the frame buffer holds a picture of the QR; clear it too
    k_quirc_bzero(img, size_t(qw) * qh);
    return found;
}

int qrscan_finders() { return finders; }
int qrscan_dots() { return q && !search ? -1 : dots_seen; }
bool qrscan_outline(int xy[8]) {
    if (!located) return false;
    memcpy(xy, outline, sizeof(outline));
    return true;
}

void qrscan_free() {
    k_quirc_destroy(q);   // both wipe what they hold
    q = nullptr;
    search_drop();
    dots_seen = false;
    finders = 0;
    located = false;
}
