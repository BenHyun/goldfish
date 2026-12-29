// Part of ui.cpp, for boards with a wide screen and a sharp camera.
//
// Dot plate: a blank 50 mm metal plate with a seed as punched dots. One row a
// word, twelve to a plate; its columns count 2048, 1024 ... 1, and the dots of
// a row add up to the word's place in the BIP-39 list, from 1. A line of guide
// dots along the top and the left edge is on every plate: the reader finds the
// grid by them. The layout, the reader (seed_plate) and the way to correct what
// it read on the photo are Kern's "blank plate", so either device reads the
// other's plates.
extern "C" {
#include <seed_plate.h>
}

constexpr int PLATE_ROWS = 12, PLATE_BITS = SEED_PLATE_BITS, PLATE_MAX = 2;
constexpr int PIC = 284, PIC_X = W - 8 - PIC, PIC_Y = 8;      // the camera's view, then the photo
constexpr float PIC_SPAN = PLATE_BITS + 2;                    // steps of the grid across the photo
constexpr int SIDE_W = 100;                                   // left of it: what to do

struct PlateShot {
    uint8_t *photo;      // side x side, gray; ours
    int side;
    seed_plate_t plate;
    uint16_t number[PLATE_ROWS], doubt[PLATE_ROWS];   // as corrected; a bit a column, 2048 the highest
};
static PlateShot plates[PLATE_MAX];
static int plate_i, plate_taken;      // the one on screen or being taken, and how many were read
static bool plate_fresh;              // it was just read: Back takes the photo again
static bool plate_placing;            // the grid is being placed by hand
static bool plate_unread;             // ... since the reader found none
static bool plate_unsure;             // the words make sense from the plate's back, too
static bool plate_unclear;            // both orders of the two plates make a seed
static float plate_corner[4][2];      // in the photo's pixels, from the guide dots' corner along the top
static int plate_held = -1;           // the corner under the finger
static lv_point_t plate_last;
static lv_timer_t *plate_timer;
static bool plate_working, plate_placed, plate_ok;   // the job beside: under way, its kind, its result
static seed_plate_t plate_result;
static bool plate_armed;
static uint32_t plate_armed_at, plate_steady_at;
static uint8_t plate_ref[32 * 32];    // the last view, small, to see it move
static CAMERA_MEM uint8_t plate_pic[PIC * PIC];
static lv_image_dsc_t plate_dsc;
static lv_obj_t *plate_img, *plate_hint, *plate_word[PLATE_ROWS];
static int plate_first;               // backup: 0, or 12 on the second plate
static int plate_marked = -1;         // backup: the row tapped, to keep one's place

static void plate_shot_free(PlateShot *s) {
    if (s->photo) {
        secure_zero(s->photo, (size_t)s->side * s->side);
        free(s->photo);
    }
    secure_zero(s, sizeof(*s));
}

static void dice_wipe();   // ui_dice.inc
static void grid_wipe();   // ui_grid.inc
static int grid_n;         // the words read off a metal plate; 0: this is a dot plate
static void plate_wipe() {
    if (plate_timer) { lv_timer_delete(plate_timer); plate_timer = nullptr; }
    platform_aside_wait();   // it reads the photo
    platform_camera_square(false);
    for (PlateShot &s : plates) plate_shot_free(&s);
    dice_wipe();
    grid_wipe();
    secure_zero(&plate_result, sizeof(plate_result));
    secure_zero(plate_pic, sizeof(plate_pic));
    secure_zero(plate_ref, sizeof(plate_ref));
    plate_i = plate_taken = plate_first = 0;
    plate_marked = plate_held = -1;
    plate_fresh = plate_placing = plate_unread = plate_unsure = plate_unclear = plate_working = plate_armed = false;
}

// Leaving a screen: its live view ends with it. (A job's timer is gone before its result is shown.)
static void plate_live_stop() {
    if (plate_working || !plate_timer) return;
    lv_timer_delete(plate_timer);
    plate_timer = nullptr;
    plate_armed = false;
    platform_camera_square(false);
}

static bool plate_is_word(uint16_t number) { return number >= 1 && number <= 2048; }

// The seed of the plates read so far, in this order. Numbers count from 1.
static bool plate_seed_ok(const uint16_t *first, const uint16_t *second) {
    uint16_t idx[24];
    bool ok = true;
    const int n = second ? 24 : 12;
    for (int i = 0; i < n; i++) {
        uint16_t v = i < 12 ? first[i] : second[i - 12];
        ok = ok && plate_is_word(v);
        idx[i] = uint16_t(v - 1);
    }
    SeedEntropy e;
    ok = ok && seed_from_words(idx, n, &e);
    seedqr_wipe(&e);
    secure_zero(idx, sizeof(idx));
    return ok;
}

// ---- the grid, as drawn for the backup and the guide
struct PlateArt {
    int cell;                      // a step of the grid; the guide dots' corner is half a step in
    const uint16_t *number;        // PLATE_ROWS of them
};
static uint16_t plate_numbers[PLATE_ROWS];   // the backup's

static void plate_dot(lv_layer_t *layer, int x, int y, int r, lv_color_t c) {
    lv_draw_rect_dsc_t d;
    lv_draw_rect_dsc_init(&d);
    d.radius = LV_RADIUS_CIRCLE;
    d.bg_color = c;
    d.bg_opa = LV_OPA_COVER;
    lv_area_t a = {x - r, y - r, x + r, y + r};
    lv_draw_rect(layer, &d, &a);
}

static void plate_art_cb(lv_event_t *e) {
    const PlateArt *art = (const PlateArt *)lv_event_get_user_data(e);
    lv_layer_t *layer = lv_event_get_layer(e);
    lv_area_t a;
    lv_obj_get_coords(lv_event_get_target_obj(e), &a);
    const int c = art->cell;
    // columns in groups of four, a line around every square
    lv_draw_rect_dsc_t d;
    lv_draw_rect_dsc_init(&d);
    d.bg_opa = LV_OPA_COVER;
    for (int g = 0; g < 3; g++) {
        d.bg_color = g == 1 ? SURFACE : SURFACE_2;
        lv_area_t s = {a.x1 + c + 4 * g * c, a.y1 + c, a.x1 + c + 4 * (g + 1) * c - 1, a.y1 + 13 * c - 1};
        lv_draw_rect(layer, &d, &s);
    }
    if (plate_marked >= 0 && art->number == plate_numbers) {
        d.bg_color = ACCENT_DIM;
        lv_area_t s = {a.x1 + c, a.y1 + (plate_marked + 1) * c, a.x1 + 13 * c - 1, a.y1 + (plate_marked + 2) * c - 1};
        lv_draw_rect(layer, &d, &s);
    }
    d.bg_color = BORDER;
    for (int i = 1; i <= 13; i++) {
        lv_area_t h = {a.x1 + c, a.y1 + i * c, a.x1 + 13 * c, a.y1 + i * c};
        lv_area_t v = {a.x1 + i * c, a.y1 + c, a.x1 + i * c, a.y1 + 13 * c};
        lv_draw_rect(layer, &d, &h);
        lv_draw_rect(layer, &d, &v);
    }
    const int r = c * 3 / 10;
    for (int i = 0; i < 13; i++) {
        plate_dot(layer, a.x1 + i * c + c / 2, a.y1 + c / 2, r, ACCENT);
        if (i) plate_dot(layer, a.x1 + c / 2, a.y1 + i * c + c / 2, r, ACCENT);
    }
    for (int y = 0; y < PLATE_ROWS; y++)
        for (int x = 0; x < PLATE_BITS; x++)
            if (art->number[y] >> (PLATE_BITS - 1 - x) & 1)
                plate_dot(layer, a.x1 + (x + 1) * c + c / 2, a.y1 + (y + 1) * c + c / 2, r, TEXT);
}

static lv_obj_t *plate_art(lv_obj_t *scr, const PlateArt *art, int x, int y) {
    lv_obj_t *o = lv_obj_create(scr);
    lv_obj_remove_style_all(o);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_pos(o, x, y);
    lv_obj_set_size(o, 13 * art->cell + 1, 13 * art->cell + 1);
    lv_obj_add_event_cb(o, plate_art_cb, LV_EVENT_DRAW_MAIN, (void *)art);
    return o;
}

static lv_obj_t *plate_label(lv_obj_t *scr, const char *s, const lv_font_t *f, lv_color_t c, int x, int y, int w,
                             lv_text_align_t align = LV_TEXT_ALIGN_LEFT) {
    lv_obj_t *l = text(scr, s, f, c, align);
    lv_obj_set_width(l, w);
    lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP);
    lv_obj_set_pos(l, x, y);
    return l;
}

static void plate_btn(lv_obj_t *b, int x, int y, int w, int h) {
    lv_obj_set_size(b, w, h);
    lv_obj_set_pos(b, x, y);
    lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
}

// ---- backup
static void plate_other_cb(lv_event_t *) {
    plate_first = plate_first ? 0 : 12;
    plate_marked = -1;
    ui_goto(UI_BACKUP_PLATE);
}

static void build_backup_plate() {
    constexpr int C = 20, X = 82, Y = 32;
    static const PlateArt art = {C, plate_numbers};
    lv_obj_t *scr = screen();
    topbar(scr, "", to_backup_options_cb);
    if (new_words != 24) plate_first = 0;
    uint16_t idx[24];
    seed_word_indexes(pending, idx);
    for (int i = 0; i < PLATE_ROWS; i++) plate_numbers[i] = uint16_t(idx[plate_first + i] + 1);
    secure_zero(idx, sizeof(idx));

    static const char *const weights[] = {"20\n48", "10\n24", "5\n12", "2\n56", "1\n28", "64",
                                          "32",     "16",     "8",     "4",     "2",     "1"};
    for (int i = 0; i < PLATE_BITS; i++) {
        lv_obj_t *l = text(scr, weights[i], &inter_13, TEXT_3);
        lv_obj_set_style_text_line_space(l, -3, 0);
        lv_obj_set_width(l, C + 4);
        lv_obj_update_layout(l);
        lv_obj_set_pos(l, X + (i + 1) * C - 2, Y + 1 - lv_obj_get_height(l));
    }
    lv_obj_t *grid = plate_art(scr, &art, X, Y);
    lv_obj_add_flag(grid, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(grid, [](lv_event_t *e) {   // tap a row to keep your place while punching
        lv_point_t p;
        lv_area_t a;
        lv_indev_get_point(lv_indev_active(), &p);
        lv_obj_get_coords(lv_event_get_target_obj(e), &a);
        int row = (p.y - a.y1) / C - 1;
        if (row >= PLATE_ROWS) return;
        plate_marked = row < 0 || row == plate_marked ? -1 : row;
        lv_obj_invalidate(lv_event_get_target_obj(e));
    }, LV_EVENT_CLICKED, nullptr);
    for (int i = 0; i < PLATE_ROWS; i++) {
        const int y = Y + (i + 1) * C;
        char num[12];
        snprintf(num, sizeof(num), "%d", plate_first + i + 1);
        plate_label(scr, num, &inter_13, TEXT_3, X - 32, y + 2, 28, LV_TEXT_ALIGN_RIGHT);
        snprintf(txt_words[i], sizeof(txt_words[i]), "%s", seed_word(plate_numbers[i] - 1));
        lv_label_set_text_static(plate_label(scr, "", &inter_15, TEXT, X + 13 * C + 8, y, 76), txt_words[i]);
    }
    constexpr int RX = X + 13 * C + 8 + 76, RW = W - 8 - RX;
    plate_label(scr, new_words == 24 ? plate_first ? "Plate 2 of 2" : "Plate 1 of 2" : "Dot plate", &inter_13, TEXT, RX, 14, RW);
    plate_label(scr, "Punch the orange dots too.", &inter_13, ACCENT, RX, 52, RW);
    plate_label(scr, "Tap a row to keep your place.", &inter_13, TEXT_3, RX, 120, RW);
    lv_obj_t *done = plate_first || new_words != 24 ? btn_primary(scr, "Done", backup_exit_cb)
                                                    : btn_primary(scr, "Plate 2", plate_other_cb);
    plate_btn(done, RX, H - 8 - BTN_H, RW, BTN_H);
    if (plate_first) plate_btn(btn_ghost(scr, "Plate 1", plate_other_cb, nullptr, TEXT), RX, H - 16 - 2 * BTN_H, RW, BTN_H);
    show(scr);
}

// ---- reading one: what to show the camera
static void build_plate_guide() {
    // "legal winner thank year wave sausage worth useful legal winner thank yellow", the BIP-39 test words
    static const uint16_t example[] = {1020, 2016, 1791, 2040, 1984, 1534, 2032, 1920, 1020, 2016, 1791, 2041};
    static const PlateArt art = {17, example};
    lv_obj_t *scr = screen();
    topbar(scr, "Dot plate", [](lv_event_t *) { ui_goto(LOAD_FROM); });
    plate_art(scr, &art, 24, BAR + 10);
    constexpr int X = 272, TW = W - X - M;
    static const char *const lines[] = {"A plate punched as Back up, Dot plate shows it.",
                                        "All 25 orange guide dots in view, along both edges.",
                                        "Even light, the plate large in the picture.",
                                        "24 words: two plates, one after the other."};
    int y = BAR + 8;
    for (const char *s : lines) {
        plate_label(scr, s, &inter_15, TEXT_2, X, y, TW);
        y += 44;
    }
    plate_btn(btn_primary(scr, ICON_CAMERA "   Start", go_cb, GO(UI_PLATE_SCAN)), X, H - M - BTN_H, TW, BTN_H);
    show(scr);
}

// ---- the camera, and the job that reads its photo
static lv_obj_t *plate_picture(lv_obj_t *scr) {
    plate_dsc.header.magic = LV_IMAGE_HEADER_MAGIC;
    plate_dsc.header.cf = LV_COLOR_FORMAT_L8;
    plate_dsc.header.w = plate_dsc.header.h = plate_dsc.header.stride = PIC;
    plate_dsc.data_size = sizeof(plate_pic);
    plate_dsc.data = plate_pic;
    lv_image_cache_drop(&plate_dsc);
    plate_img = lv_image_create(scr);
    lv_image_set_src(plate_img, &plate_dsc);
    lv_obj_set_pos(plate_img, PIC_X, PIC_Y);
    lv_obj_add_flag(plate_img, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_flag(plate_img, LV_OBJ_FLAG_SCROLL_CHAIN);
    return plate_img;
}

static void plate_say(const char *s, lv_color_t c = TEXT_2) {
    lv_label_set_text(plate_hint, s);
    lv_obj_set_style_text_color(plate_hint, c, 0);
}

static void plate_job() {
    const PlateShot &s = plates[plate_i];
    plate_ok = plate_placed ? seed_plate_read_blank_at(s.photo, s.side, plate_corner, &plate_result)
                            : seed_plate_detect_blank(s.photo, s.side, &plate_result);
}

// Shared with the dice photo (ui_dice.inc) up to square_job_over(), and square_tick() and square_scan() below.
static void square_job(const char *msg, void (*job)(), lv_timer_cb_t tick) {
    plate_working = true;
    loading_show(msg);
    lv_obj_add_flag(loading, LV_OBJ_FLAG_CLICKABLE);   // no taps on what it covers
    if (plate_timer) lv_timer_delete(plate_timer);
    plate_timer = lv_timer_create(tick, 30, nullptr);
    if (platform_aside_start(job)) return;
    lv_timer_delete(plate_timer);
    plate_timer = nullptr;
    plate_working = false;
    loading_hide();
    plate_say("Out of memory. Restart the device.", AMBER);
}
static void square_job_over() {
    lv_timer_delete(plate_timer);
    plate_timer = nullptr;
    plate_working = false;
}

static void plate_job_tick(lv_timer_t *);
static void plate_start(bool placed) {
    plate_placed = placed;
    plate_ok = false;
    square_job("Reading the dots" "\xE2\x80\xA6", plate_job, plate_job_tick);
}

static void plate_take_reading(PlateShot *s, int reading) {
    seed_plate_read(&s->plate, reading);
    for (int i = 0; i < PLATE_ROWS; i++) {
        s->number[i] = seed_plate_number(&s->plate, i);
        s->doubt[i] = seed_plate_doubt(&s->plate, i);
    }
}

// The guide dots tell which end is up, but not whether the plate is seen from
// the back, through its holes. The words mostly do. False if both ways make a seed.
static bool plate_find_reading(PlateShot *s) {
    int best = 0, best_score = -1, right = 0;
    const int n = seed_plate_readings(&s->plate);
    for (int r = 0; r < n; r++) {
        plate_take_reading(s, r);
        int score = 0;
        for (uint16_t v : s->number) score += plate_is_word(v);
        if (plate_i == 0 && plate_seed_ok(s->number, nullptr)) { score += PLATE_ROWS; right++; }
        if (score > best_score) { best_score = score; best = r; }
    }
    plate_take_reading(s, best);
    return right <= 1;
}

// Where the rings to drag start: on the grid found or guessed, else near the picture's corners.
static void plate_corners_reset(const PlateShot &s) {
    static const float at[4][2] = {{-1, -1}, {PLATE_BITS - 1, -1}, {PLATE_BITS - 1, PLATE_BITS - 1}, {-1, PLATE_BITS - 1}};
    const float n = s.side;
    for (int i = 0; i < 4; i++) {
        float *c = plate_corner[i];
        if (s.plate.blank) {
            seed_plate_position(&s.plate, at[i][0], at[i][1], &c[0], &c[1]);
            if (c[0] > -n && c[0] < 2 * n && c[1] > -n && c[1] < 2 * n) {   // not so if the guess makes no sense
                c[0] = LV_CLAMP(0.0f, c[0], n - 1);
                c[1] = LV_CLAMP(0.0f, c[1], n - 1);
                continue;
            }
        }
        c[0] = n * (at[i][0] < 0 ? 0.15f : 0.85f);
        c[1] = n * (at[i][1] < 0 ? 0.15f : 0.85f);
    }
}

static void plate_job_tick(lv_timer_t *) {
    if (!platform_aside_done()) return;
    square_job_over();
    PlateShot &s = plates[plate_i];
    if (plate_ok || !plate_placed) s.plate = plate_result;   // not read: its guess of where the plate is
    secure_zero(&plate_result, sizeof(plate_result));
    if (!plate_ok && plate_placed) {   // what was read before stays
        loading_hide();
        plate_say("These corners make no plate.", AMBER);
        return;
    }
    bool dots = false;
    if (plate_ok) {
        plate_unsure = !plate_find_reading(&s);
        for (uint16_t v : s.number) dots |= v != 0;
    }
    plate_unread = !plate_ok || (!dots && !plate_placed);
    plate_placing = plate_unread;
    if (!plate_unread) plate_taken = LV_MAX(plate_taken, plate_i + 1);
    plate_corners_reset(s);
    ui_goto(UI_PLATE_PHOTO);
}

// The photo is taken once the view has held still after the tap, which shakes
// it, or in the end anyway: as on Scan seed. True with the photo in *s.
static bool square_tick(PlateShot *s) {
    int w, h;
    const uint8_t *f = platform_camera_frame(&w, &h);
    if (!f) {
        const char *err = platform_camera_error();
        if (err) plate_say(err, RED);
        return false;
    }
    const int side = LV_MIN(w, h), x0 = (w - side) / 2, y0 = (h - side) / 2;
    for (int y = 0; y < PIC; y++) {
        const uint8_t *row = f + (y0 + y * side / PIC) * w + x0;
        for (int x = 0; x < PIC; x++) plate_pic[y * PIC + x] = row[x * side / PIC];
    }
    lv_obj_invalidate(plate_img);
    int moved = 0;
    for (int i = 0; i < 32 * 32; i++) {
        uint8_t v = plate_pic[(i / 32) * PIC / 32 * PIC + (i % 32) * PIC / 32];
        moved += abs(v - plate_ref[i]);
        plate_ref[i] = v;
    }
    if (moved / (32 * 32) > STEADY_DIFF) plate_steady_at = lv_tick_get();
    if (!plate_armed) return false;
    if (lv_tick_elaps(plate_steady_at) < ARM_STEADY_MS && lv_tick_elaps(plate_armed_at) < ARM_MAX_MS) return false;
    plate_armed = false;
    plate_shot_free(s);
    s->photo = platform_camera_photo(&s->side);
    if (!s->photo) { plate_say("No picture. Tap to try again.", AMBER); return false; }
    platform_camera_stop();
    platform_camera_square(false);
    return true;
}
static void plate_scan_tick(lv_timer_t *) {
    if (!square_tick(&plates[plate_i])) return;
    plate_fresh = true;
    plate_start(false);
}

static const char *square_hint;
static void plate_arm_cb(lv_event_t *) {
    if (plate_working || !plate_timer) return;
    plate_armed = !plate_armed;
    plate_armed_at = plate_steady_at = lv_tick_get();
    if (plate_armed) plate_say("Hold still" "\xE2\x80\xA6", ACCENT);
    else plate_say(square_hint);
}

static void plate_scan_back_cb(lv_event_t *) {
    if (plate_working) return;
    ui_goto(plate_taken ? UI_PLATE_NEXT : UI_PLATE_GUIDE);
}

static void square_scan(const char *title, const char *hint, lv_event_cb_t back, lv_timer_cb_t tick) {
    square_hint = hint;
    plate_armed = false;
    plate_steady_at = lv_tick_get();
    secure_zero(plate_pic, sizeof(plate_pic));
    platform_camera_long_exposure(true);
    platform_camera_zoom(false);
    platform_camera_square(true);
    lv_obj_t *scr = screen();
    lv_obj_add_event_cb(plate_picture(scr), plate_arm_cb, LV_EVENT_CLICKED, nullptr);
    lv_obj_t *bar = topbar(scr, title, back);
    lv_obj_set_width(bar, PIC_X - 8);
    lv_obj_t *rot = lv_button_create(bar);   // turns the picture around, as on Scan seed
    lv_obj_remove_style_all(rot);
    lv_obj_set_size(rot, 44, 44);
    lv_obj_align(rot, LV_ALIGN_RIGHT_MID, 0, 2);
    lv_obj_add_event_cb(rot, [](lv_event_t *) { platform_camera_rotate(); }, LV_EVENT_CLICKED, nullptr);
    lv_obj_center(text(rot, ICON_ROTATE, &icons_17, TEXT_2));
    plate_hint = plate_label(scr, "", &inter_15, TEXT_2, M, BAR + 16, PIC_X - 2 * M);
    plate_say(square_hint);
    plate_btn(btn_primary(scr, ICON_CAMERA "   Take photo", plate_arm_cb), M, H - M - BTN_H, PIC_X - 2 * M, BTN_H);
    show(scr);
    if (plate_timer) lv_timer_delete(plate_timer);
    plate_timer = lv_timer_create(tick, 30, nullptr);
}

static void build_plate_scan() {
    plate_i = plate_taken;
    for (int i = plate_i; i < PLATE_MAX; i++) plate_shot_free(&plates[i]);
    square_scan(plate_i ? "Plate 2" : "Dot plate", "All guide dots in view, then tap.", plate_scan_back_cb, plate_scan_tick);
}

// ---- the photo, straightened, with what was read
static void plate_draw_photo() {
    const PlateShot &s = plates[plate_i];
    for (int y = 0; y < PIC; y++)
        for (int x = 0; x < PIC; x++) {
            float px = (x + 0.5f) * s.side / PIC, py = (y + 0.5f) * s.side / PIC;
            if (!plate_placing)
                seed_plate_position(&s.plate, (x + 0.5f) * PIC_SPAN / PIC - 2, (y + 0.5f) * PIC_SPAN / PIC - 2, &px, &py);
            const bool in = px >= 0 && py >= 0 && px < s.side && py < s.side;
            plate_pic[y * PIC + x] = in ? s.photo[(int)py * s.side + (int)px] : 0;
        }
    lv_obj_invalidate(plate_img);
}

static int plate_cell(int i) { return (int)lroundf((i + 2) * PIC / PIC_SPAN); }   // a column's or row's middle on it

static void plate_ring(lv_layer_t *layer, int x, int y, int size, int width, lv_color_t c) {
    lv_draw_rect_dsc_t d;
    lv_draw_rect_dsc_init(&d);
    d.radius = LV_RADIUS_CIRCLE;
    d.bg_opa = LV_OPA_TRANSP;
    d.border_width = width;
    d.border_color = c;
    lv_area_t a = {x - size / 2, y - size / 2, x - size / 2 + size - 1, y - size / 2 + size - 1};
    lv_draw_rect(layer, &d, &a);
}

// Brighter than the theme's colours: these lie on a gray photo.
static const lv_color_t ON_DOT = LV_COLOR_MAKE(0x00, 0xD0, 0x4A), ON_DOUBT = LV_COLOR_MAKE(0xFF, 0xA0, 0x00),
                        ON_GUIDE = LV_COLOR_MAKE(0xFF, 0x7A, 0x30), ON_MISSING = LV_COLOR_MAKE(0xFF, 0x20, 0x20);

static void plate_rings_cb(lv_event_t *e) {
    lv_layer_t *layer = lv_event_get_layer(e);
    lv_area_t a;
    lv_obj_get_coords(lv_event_get_target_obj(e), &a);
    const PlateShot &s = plates[plate_i];
    if (!s.photo) return;   // wiped, and fading out
    if (plate_placing) {
        const float k = (float)PIC / s.side;
        static const uint8_t line[4][2] = {{1, 2}, {2, 3}, {0, 1}, {0, 3}};   // the last two: along the guide dots
        for (int i = 0; i < 4; i++) {
            lv_draw_line_dsc_t d;
            lv_draw_line_dsc_init(&d);
            d.color = i < 2 ? lv_color_white() : ON_GUIDE;
            d.width = i < 2 ? 1 : 3;
            d.p1.x = a.x1 + (int)(plate_corner[line[i][0]][0] * k);
            d.p1.y = a.y1 + (int)(plate_corner[line[i][0]][1] * k);
            d.p2.x = a.x1 + (int)(plate_corner[line[i][1]][0] * k);
            d.p2.y = a.y1 + (int)(plate_corner[line[i][1]][1] * k);
            lv_draw_line(layer, &d);
        }
        for (int i = 0; i < 4; i++)
            plate_ring(layer, a.x1 + (int)(plate_corner[i][0] * k), a.y1 + (int)(plate_corner[i][1] * k), 22, 3,
                       i == plate_held ? ON_DOT : ON_GUIDE);
        return;
    }
    for (int r = -1; r < PLATE_ROWS; r++)
        for (int c = -1; c < PLATE_BITS; c++) {
            const int x = a.x1 + plate_cell(c), y = a.y1 + plate_cell(r);
            if (r < 0 || c < 0) {
                const bool missing = seed_plate_guide_missing(&s.plate, c, r);
                plate_ring(layer, x, y, 15, missing ? 2 : 1, missing ? ON_MISSING : ON_GUIDE);
                continue;
            }
            const uint16_t bit = uint16_t(1u << (PLATE_BITS - 1 - c));
            const bool doubt = s.doubt[r] & bit;
            if (s.number[r] & bit) plate_ring(layer, x, y, 15, 2, doubt ? ON_DOUBT : ON_DOT);
            else if (doubt) plate_ring(layer, x, y, 10, 1, ON_DOUBT);
        }
}

static void plate_row_show(int r) {
    const uint16_t v = plates[plate_i].number[r];
    const bool ok = plate_is_word(v), doubt = plates[plate_i].doubt[r];
    lv_label_set_text(plate_word[r], ok ? seed_word(v - 1) : "?");
    lv_obj_set_style_text_color(plate_word[r], !ok ? RED : doubt ? AMBER : TEXT, 0);
}

static void plate_touch_cb(lv_event_t *e) {
    const lv_event_code_t code = lv_event_get_code(e);
    PlateShot &s = plates[plate_i];
    lv_point_t p = {0, 0};
    if (plate_working || !s.photo) return;
    if (code == LV_EVENT_CLICKED || code == LV_EVENT_PRESSED || code == LV_EVENT_PRESSING) {
        lv_indev_t *in = lv_indev_active();
        if (!in) return;
        lv_indev_get_point(in, &p);
        p.x -= PIC_X;
        p.y -= PIC_Y;
    }
    if (!plate_placing) {
        if (code != LV_EVENT_CLICKED) return;
        const int c = (int)lroundf(p.x * PIC_SPAN / PIC - 2), r = (int)lroundf(p.y * PIC_SPAN / PIC - 2);
        if (c < 0 || r < 0 || c >= PLATE_BITS || r >= PLATE_ROWS) return;
        const uint16_t bit = uint16_t(1u << (PLATE_BITS - 1 - c));
        s.number[r] ^= bit;
        s.doubt[r] &= uint16_t(~bit);
        plate_row_show(r);
        lv_obj_invalidate(plate_img);
        return;
    }
    const float k = (float)s.side / PIC;
    if (code == LV_EVENT_PRESSED) {
        float nearest = INFINITY;
        for (int i = 0; i < 4; i++) {
            float away = hypotf(plate_corner[i][0] - p.x * k, plate_corner[i][1] - p.y * k);
            if (away < nearest) { nearest = away; plate_held = i; }
        }
        plate_last = p;
    } else if (code == LV_EVENT_PRESSING && plate_held >= 0) {
        // by as much as the finger moves, wherever it is: on the ring it would hide the dot
        float *c = plate_corner[plate_held];
        c[0] = LV_CLAMP(0.0f, c[0] + (p.x - plate_last.x) * k, (float)s.side - 1);
        c[1] = LV_CLAMP(0.0f, c[1] + (p.y - plate_last.y) * k, (float)s.side - 1);
        plate_last = p;
    } else if (code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST) {
        plate_held = -1;
    } else {
        return;
    }
    lv_obj_invalidate(plate_img);
}

// The words of the plates, in this order, to the list all pages end on.
static void plate_to_review(int first) {
    nslots = 0;
    for (int k = 0; k < plate_taken; k++)
        for (uint16_t v : plates[plate_taken > 1 ? (first + k) % 2 : 0].number) {
            slots[nslots] = {};
            slots[nslots].word = int16_t(v - 1);
            slots[nslots++].piece = -1;
        }
    new_words = nslots;
    secure_zero(word_idx, sizeof(word_idx));
    word_n = 0;
    page_review_y = 0;
    from_plate = true;
    ui_goto(UI_PAGE_REVIEW);
}

// Nothing on two plates says which comes first, but the checksum does.
static void plate_decide() {
    plate_unclear = false;
    if (plate_taken > 1) {
        const bool kept = plate_seed_ok(plates[0].number, plates[1].number);
        const bool swapped = plate_seed_ok(plates[1].number, plates[0].number);
        plate_unclear = kept && swapped;
        if (kept != swapped) { plate_to_review(swapped ? 1 : 0); return; }
    }
    ui_goto(UI_PLATE_NEXT);
}

static void plate_done_cb(lv_event_t *) {
    if (plate_working) return;
    if (plate_placing) { plate_start(true); return; }
    for (int r = 0; r < PLATE_ROWS; r++)
        if (!plate_is_word(plates[plate_i].number[r])) {
            char s[48];
            snprintf(s, sizeof(s), "Row %d isn't a word. Check its dots.", r + 1);
            plate_say(s, RED);
            return;
        }
    plate_fresh = false;
    plate_decide();
}

static void plate_move_cb(lv_event_t *) {
    if (plate_working) return;
    plate_corners_reset(plates[plate_i]);
    plate_placing = true;
    ui_goto(UI_PLATE_PHOTO);
}

static void plate_photo_back_cb(lv_event_t *) {
    if (plate_working) return;
    if (plate_placing && !plate_unread) { plate_placing = false; ui_goto(UI_PLATE_PHOTO); return; }
    if (!plate_fresh) { ui_goto(UI_PLATE_NEXT); return; }
    plate_taken = plate_i;   // this one again
    ui_goto(UI_PLATE_SCAN);
}

static void build_plate_photo() {
    lv_obj_t *scr = screen();
    plate_held = -1;
    char title[16];
    snprintf(title, sizeof(title), "Plate %d", plate_i + 1);
    lv_obj_set_width(topbar(scr, title, plate_photo_back_cb), PIC_X - 8);
    lv_obj_t *img = plate_picture(scr);
    lv_obj_add_event_cb(img, plate_touch_cb, LV_EVENT_ALL, nullptr);
    lv_obj_add_event_cb(img, plate_rings_cb, LV_EVENT_DRAW_POST, nullptr);
    plate_draw_photo();
    const int w = plate_placing ? PIC_X - 2 * M : SIDE_W;
    plate_hint = plate_label(scr, "", &inter_13, TEXT_2, M, BAR + 6, w - (plate_placing ? 0 : 4));
    if (plate_placing) {
        if (plate_unread) plate_say("Not read. Drag the rings onto the plate's corners: the thick lines go along the "
                                    "guide dots. Or go back and take another photo.", AMBER);
        else plate_say("Drag the rings onto the plate's corners: the thick lines go along the guide dots.");
        plate_btn(btn_primary(scr, "Read", plate_done_cb), M, H - M - BTN_H, w, BTN_H);
        show(scr);
        return;
    }
    if (plate_unsure) plate_say("Reads as a seed from the back, too. Compare every word.", AMBER);
    else plate_say("Tap to add or remove a dot. Orange: not sure.");
    for (int r = 0; r < PLATE_ROWS; r++) {   // each beside its row
        const int y = PIC_Y + plate_cell(r) - 10;
        char num[12];
        snprintf(num, sizeof(num), "%d", 12 * plate_i + r + 1);
        plate_label(scr, num, &inter_13, TEXT_3, PIC_X - 100, y + 1, 18, LV_TEXT_ALIGN_RIGHT);
        plate_word[r] = plate_label(scr, "", &inter_15, TEXT, PIC_X - 78, y - 1, 76);
        plate_row_show(r);
    }
    plate_btn(btn_ghost(scr, "Move grid", plate_move_cb, nullptr, TEXT), M, H - M - 2 * BTN_H - 8, SIDE_W, BTN_H);
    plate_btn(btn_primary(scr, "Done", plate_done_cb), M, H - M - BTN_H, SIDE_W, BTN_H);
    show(scr);
}

// ---- after a plate
static void plate_open_cb(lv_event_t *e) {
    plate_i = (int)(intptr_t)lv_event_get_user_data(e);
    plate_fresh = plate_placing = plate_unread = false;
    ui_goto(UI_PLATE_PHOTO);
}
static void plate_use_cb(lv_event_t *e) { plate_to_review((int)(intptr_t)lv_event_get_user_data(e)); }

// Back from Check words: to the dots. Words changed there by hand would be read from the dots again.
static void plate_reopen() {
    nslots = 0;
    ui_goto(grid_n ? UI_GRID_PHOTO : UI_PLATE_NEXT);
}
static void plate_from_review() {
    bool typed = nslots != (grid_n ? grid_n : 12 * plate_taken);
    for (int i = 0; i < nslots; i++) typed |= slots[i].typed;
    if (typed) ask("Back to the dots?", "The words you changed here are dropped.", "Back", plate_reopen, true);
    else plate_reopen();
}

static void plate_drop() {
    page_flow_wipe();
    ui_goto(LOAD_FROM);
}
static void plate_drop_cb(lv_event_t *) {
    ask("Discard the photos?", "What was read from the plate is forgotten.", "Discard", plate_drop, true);
}

static void build_plate_next() {
    lv_obj_t *scr = screen();
    from_plate = false;
    topbar(scr, plate_taken > 1 ? "Two plates" : "Plate 1", plate_drop_cb);
    const bool two = plate_taken > 1;
    const int first = plate_seed_ok(plates[0].number, two ? plates[1].number : nullptr) ? 0
                      : two && plate_seed_ok(plates[1].number, plates[0].number)        ? 1 : -1;
    const bool ok = first >= 0;
    lv_obj_align(icon_badge(scr, ok ? ICON_CHECK : ICON_WARNING, ok ? GREEN : AMBER, ok ? GREEN_DIM : AMBER_DIM, 56),
                 LV_ALIGN_TOP_MID, 0, 40);
    const char *title, *body;
    lv_obj_t *left, *right;
    static char one[28], other[28];
    if (two && plate_unclear) {
        title = "Which plate is first?";
        body = "The 24 words make a seed in both orders. Choose the plate your backup starts with.";
        snprintf(one, sizeof(one), "It starts: %s", seed_word(plates[0].number[0] - 1));
        snprintf(other, sizeof(other), "It starts: %s", seed_word(plates[1].number[0] - 1));
        left = btn_ghost(scr, one, plate_use_cb, (void *)0, TEXT);
        right = btn_ghost(scr, other, plate_use_cb, (void *)1, TEXT);
        secure_zero(one, sizeof(one));
        secure_zero(other, sizeof(other));
    } else if (two) {
        title = ok ? "24 words read" : "These aren't a seed yet";
        body = ok ? "They make a valid seed. Check them against your backup."
                  : "A dot was missed or read too many. Compare the words beside each photo with the dots.";
        left = btn_ghost(scr, ok ? "Check dots" : "Plate 1 dots", plate_open_cb, (void *)0, TEXT);
        right = ok ? btn_primary(scr, "Check words", plate_use_cb, (void *)(intptr_t)first)
                   : btn_primary(scr, "Plate 2 dots", plate_open_cb, (void *)1);
    } else {
        title = ok ? "12 words read" : "Not a seed by itself";
        body = ok ? "They make a valid seed. If yours has 24 words, there is a second plate."
                  : "If your seed has 24 words, scan its second plate. If it has 12, a dot is wrong: check the dots.";
        left = ok ? btn_ghost(scr, "Second plate", go_cb, GO(UI_PLATE_SCAN), TEXT)
                  : btn_ghost(scr, "Check dots", plate_open_cb, (void *)0, TEXT);
        right = ok ? btn_primary(scr, "Check words", plate_use_cb, (void *)0)
                   : btn_primary(scr, "Second plate", go_cb, GO(UI_PLATE_SCAN));
    }
    lv_obj_align(text(scr, title, &rethink_24, TEXT), LV_ALIGN_TOP_MID, 0, 108);
    lv_obj_align(para(scr, body), LV_ALIGN_TOP_MID, 0, 146);
    constexpr int BW = 180;
    plate_btn(left, W / 2 - BW - 4, H - M - BTN_H, BW, BTN_H);
    plate_btn(right, W / 2 + 4, H - M - BTN_H, BW, BTN_H);
    show(scr);
}
