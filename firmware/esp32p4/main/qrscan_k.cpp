// ../../src/app/qrscan.h with Kern's two QR readers, in place of
// ../../src/app/qrscan.cpp:
// - k_quirc: its threshold follows the light across the picture, so a shadow
//   over the code doesn't hide it. Versions up to 27 (125x125 modules).
// - dot_qr: SeedQRs marked or punched as one dot a module. It draws them again
//   as a solid code for k_quirc. Versions 1 to 3, which hold every SeedQR.
#include "qrscan.h"
#include <string.h>
extern "C" {
#include <dot_qr.h>
#include <k_quirc.h>
#include <k_quirc_internal.h>   // num_capstones: finder patterns seen; k_quirc_bzero
}

static_assert(QR_MODE_NUMERIC == K_QUIRC_DATA_TYPE_NUMERIC && QR_MODE_ALPHA == K_QUIRC_DATA_TYPE_ALPHA &&
              QR_MODE_BYTE == K_QUIRC_DATA_TYPE_BYTE && QR_MODE_KANJI == K_QUIRC_DATA_TYPE_KANJI, "k_quirc's modes");

// Dots are looked for in one of this many frames without a solid code: it
// takes time from the screen, which this runs on the task of.
constexpr int DOTS_EVERY = 3;

static k_quirc_t *q;
static dot_qr_t *dots;   // the middle square of the frame; null if out of memory
static int qw, qh, side;
static int no_code;      // frames in a row without a solid code
static int finders;
static bool located;
static int outline[8];

// k_quirc gives every mode the QR's segments use, one bit each.
static int highest(int modes) {
    while (modes & (modes - 1)) modes &= modes - 1;
    return modes;
}

bool qrscan_init(int width, int height) {
    if (!q) q = k_quirc_new();
    if (!q || k_quirc_resize(q, width, height) < 0) return false;
    const int s = width < height ? width : height;
    if (dots && s != side) { dot_qr_free(dots); dots = nullptr; }
    if (!dots) dots = dot_qr_new(s);
    qw = width; qh = height; side = s;
    no_code = 0;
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

static bool read_dots(const uint8_t *gray, QrPayload *out) {
    uint8_t *sq = dot_qr_frame(dots);
    const int x0 = (qw - side) / 2, y0 = (qh - side) / 2;
    for (int y = 0; y < side; y++) memcpy(sq + y * side, gray + (y0 + y) * qw + x0, side);
    // Drawn over the square it was read from: only the mask made of it is still used by then.
    bool found = dot_qr_redraw(dots, sq);
    uint8_t *img = found ? k_quirc_begin(q, nullptr, nullptr) : nullptr;
    if (img) {
        memset(img, 255, size_t(qw) * qh);
        for (int y = 0; y < side; y++) memcpy(img + (y0 + y) * qw + x0, sq + y * side, side);
        k_quirc_end(q, false);
        found = read_codes(out);
    }
    k_quirc_bzero(sq, size_t(side) * side);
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
    if (located) no_code = 0;
    else if (dots && ++no_code >= DOTS_EVERY) {
        no_code = 0;
        found = read_dots(gray, out);   // no outline: it would be the drawn code's
    }
    // the frame buffer holds a picture of the QR; clear it too
    k_quirc_bzero(img, size_t(qw) * qh);
    return found;
}

int qrscan_finders() { return finders; }
bool qrscan_outline(int xy[8]) {
    if (!located) return false;
    memcpy(xy, outline, sizeof(outline));
    return true;
}

void qrscan_free() {
    k_quirc_destroy(q);   // both wipe what they hold
    dot_qr_free(dots);
    q = nullptr;
    dots = nullptr;
    finders = 0;
    located = false;
}
