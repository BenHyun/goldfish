// Part of ui.cpp, after ui_plate.inc, whose camera view and photo it shares.
//
// Metal plate: the plates sold for seeds that have a square for every bit. One
// row a word, 12 or 24 of them, twelve columns from 2048 to 1 or, on some, from
// 1 to 2048, and the marked squares of a row add up to the word's place in the
// BIP-39 list, from 1. The reader (seed_plate) is Kern's. The squares don't tell
// which end is up or which way the columns go: the words do.
constexpr int GRID_MAX = 24;
static seed_plate_t grid_plate;
static uint16_t grid_number[GRID_MAX], grid_doubt[GRID_MAX];   // as corrected; a bit a column, 2048 the highest
static int grid_page, grid_reading;                            // with grid_n words: page 0, or 1 for 13 to 24; of the plate's readings
static bool grid_ok, grid_unsure;                              // the job's result; more than one reading is a seed
static bool grid_flip;                                         // backup: columns from 1 to 2048

static void grid_wipe() {
    secure_zero(&grid_plate, sizeof(grid_plate));
    secure_zero(grid_number, sizeof(grid_number));
    secure_zero(grid_doubt, sizeof(grid_doubt));
    grid_n = grid_page = grid_reading = 0;
    grid_ok = grid_unsure = false;
}

// ---- the plate, as drawn for the backup and the guide
struct GridArt {
    int cell;
    const uint16_t *number;   // PLATE_ROWS of them
    const bool *flip;
};

static void grid_art_cb(lv_event_t *e) {
    const GridArt *art = (const GridArt *)lv_event_get_user_data(e);
    lv_layer_t *layer = lv_event_get_layer(e);
    lv_area_t a;
    lv_obj_get_coords(lv_event_get_target_obj(e), &a);
    const int c = art->cell;
    lv_draw_rect_dsc_t d;
    lv_draw_rect_dsc_init(&d);
    d.bg_opa = LV_OPA_COVER;
    for (int g = 0; g < 3; g++) {   // columns in groups of four
        d.bg_color = g == 1 ? SURFACE : SURFACE_2;
        lv_area_t s = {a.x1 + 4 * g * c, a.y1, a.x1 + 4 * (g + 1) * c - 1, a.y1 + 12 * c - 1};
        lv_draw_rect(layer, &d, &s);
    }
    if (plate_marked >= 0 && art->number == plate_numbers) {
        d.bg_color = ACCENT_DIM;
        lv_area_t s = {a.x1, a.y1 + plate_marked * c, a.x1 + 12 * c - 1, a.y1 + (plate_marked + 1) * c - 1};
        lv_draw_rect(layer, &d, &s);
    }
    d.bg_color = BORDER;
    for (int i = 0; i <= 12; i++) {
        lv_area_t h = {a.x1, a.y1 + i * c, a.x1 + 12 * c, a.y1 + i * c};
        lv_area_t v = {a.x1 + i * c, a.y1, a.x1 + i * c, a.y1 + 12 * c};
        lv_draw_rect(layer, &d, &h);
        lv_draw_rect(layer, &d, &v);
    }
    for (int y = 0; y < PLATE_ROWS; y++)
        for (int x = 0; x < PLATE_BITS; x++) {
            const bool on = art->number[y] >> (*art->flip ? x : PLATE_BITS - 1 - x) & 1;
            plate_dot(layer, a.x1 + x * c + c / 2, a.y1 + y * c + c / 2, on ? c * 3 / 10 : 1, on ? TEXT : TEXT_3);
        }
}

static lv_obj_t *grid_art(lv_obj_t *scr, const GridArt *art, int x, int y) {
    lv_obj_t *o = lv_obj_create(scr);
    lv_obj_remove_style_all(o);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_pos(o, x, y);
    lv_obj_set_size(o, 12 * art->cell + 1, 12 * art->cell + 1);
    lv_obj_add_event_cb(o, grid_art_cb, LV_EVENT_DRAW_MAIN, (void *)art);
    return o;
}

static void grid_weights(lv_obj_t *scr, int x, int y, int cell, bool flip) {   // over the columns, ending at y
    static const char *const weights[] = {"20\n48", "10\n24", "5\n12", "2\n56", "1\n28", "64",
                                          "32",     "16",     "8",     "4",     "2",     "1"};
    for (int i = 0; i < PLATE_BITS; i++) {
        lv_obj_t *l = text(scr, weights[flip ? PLATE_BITS - 1 - i : i], &inter_13, TEXT_3);
        lv_obj_set_style_text_line_space(l, -3, 0);
        lv_obj_set_width(l, cell + 4);
        lv_obj_update_layout(l);
        lv_obj_set_pos(l, x + i * cell - 2, y - 2 - lv_obj_get_height(l));
    }
}

// ---- backup
static void grid_other_cb(lv_event_t *) {
    plate_first = plate_first ? 0 : 12;
    plate_marked = -1;
    ui_goto(UI_BACKUP_GRID);
}
static void grid_flip_cb(lv_event_t *) { grid_flip = !grid_flip; ui_goto(UI_BACKUP_GRID); }

static void build_backup_grid() {
    constexpr int C = 21, X = 78, Y = 40;
    static const GridArt art = {C, plate_numbers, &grid_flip};
    lv_obj_t *scr = screen();
    topbar(scr, "", to_backup_options_cb);
    if (new_words != 24) plate_first = 0;
    uint16_t idx[24];
    seed_word_indexes(pending, idx);
    for (int i = 0; i < PLATE_ROWS; i++) plate_numbers[i] = uint16_t(idx[plate_first + i] + 1);
    secure_zero(idx, sizeof(idx));
    grid_weights(scr, X, Y, C, grid_flip);
    lv_obj_t *grid = grid_art(scr, &art, X, Y);
    lv_obj_add_flag(grid, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(grid, [](lv_event_t *e) {   // tap a row to keep your place while marking
        lv_point_t p;
        lv_area_t a;
        lv_indev_get_point(lv_indev_active(), &p);
        lv_obj_get_coords(lv_event_get_target_obj(e), &a);
        const int row = (p.y - a.y1) / C;
        if (row < 0 || row >= PLATE_ROWS) return;
        plate_marked = row == plate_marked ? -1 : row;
        lv_obj_invalidate(lv_event_get_target_obj(e));
    }, LV_EVENT_CLICKED, nullptr);
    for (int i = 0; i < PLATE_ROWS; i++) {
        const int y = Y + i * C;
        char num[12];
        snprintf(num, sizeof(num), "%d", plate_first + i + 1);
        plate_label(scr, num, &inter_13, TEXT_3, X - 32, y + 3, 26, LV_TEXT_ALIGN_RIGHT);
        snprintf(txt_words[i], sizeof(txt_words[i]), "%s", seed_word(plate_numbers[i] - 1));
        lv_label_set_text_static(plate_label(scr, "", &inter_15, TEXT, X + 12 * C + 6, y + 1, 76), txt_words[i]);
    }
    constexpr int RX = X + 12 * C + 6 + 76, RW = W - 8 - RX;
    plate_label(scr, new_words == 24 ? plate_first ? "Words 13 to 24" : "Words 1 to 12" : "Metal plate", &inter_13, TEXT, RX, 12, RW);
    plate_label(scr, "Match the columns to your plate: Flip turns them.", &inter_13, TEXT_2, RX, 46, RW);
    // the switch to the other words, or Done; Flip; and the way back to the first words
    lv_obj_t *next = plate_first || new_words != 24 ? btn_primary(scr, "Done", backup_exit_cb)
                                                    : btn_primary(scr, "13-24", grid_other_cb);
    plate_btn(next, RX, H - 8 - 44, RW, 44);
    plate_btn(btn_ghost(scr, "Flip", grid_flip_cb, nullptr, TEXT), RX, H - 14 - 2 * 44, RW, 44);
    if (plate_first) plate_btn(btn_ghost(scr, "1-12", grid_other_cb, nullptr, TEXT), RX, H - 20 - 3 * 44, RW, 44);
    show(scr);
}

// ---- reading one: what to show the camera
static void build_grid_guide() {
    // the BIP-39 test words of the dot plate's guide
    static const uint16_t example[] = {1020, 2016, 1791, 2040, 1984, 1534, 2032, 1920, 1020, 2016, 1791, 2041};
    static const bool flip = false;
    static const GridArt art = {17, example, &flip};
    lv_obj_t *scr = screen();
    topbar(scr, "Metal plate", [](lv_event_t *) { ui_goto(LOAD_FROM); });
    constexpr int GX = 32, GY = BAR + 36;
    plate_label(scr, "2048", &inter_13, TEXT_3, GX, GY - 18, 60);
    plate_label(scr, "1", &inter_13, TEXT_3, GX + 12 * 17 - 20, GY - 18, 16, LV_TEXT_ALIGN_RIGHT);
    grid_art(scr, &art, GX, GY);
    constexpr int X = 264, TW = W - X - M;
    static const char *const lines[] = {"A plate with a square for every number: 12 columns, 2048 to 1 or 1 to 2048.",
                                        "All squares in view, 12 or 24 rows, in even light.",
                                        "Marks clearly larger than the plate's own small dots."};
    int y = BAR + 8;
    for (const char *s : lines) {
        lv_obj_t *l = plate_label(scr, s, &inter_15, TEXT_2, X, y, TW);
        lv_obj_update_layout(l);
        y += lv_obj_get_height(l) + 8;
    }
    plate_btn(btn_primary(scr, ICON_CAMERA "   Start", go_cb, GO(UI_GRID_SCAN)), X, H - M - BTN_H, TW, BTN_H);
    show(scr);
}

// ---- the camera, and the job that reads its photo
static void grid_job() { grid_ok = seed_plate_detect(plates[0].photo, plates[0].side, &grid_plate); }

static bool grid_seed_ok() { return plate_seed_ok(grid_number, grid_n == GRID_MAX ? grid_number + 12 : nullptr); }

static int grid_take_reading(int reading) {   // how many of its rows are words, of 24
    grid_reading = reading;
    seed_plate_read(&grid_plate, reading);
    secure_zero(grid_number, sizeof(grid_number));
    secure_zero(grid_doubt, sizeof(grid_doubt));
    const int rows = grid_plate.rows >= GRID_MAX ? GRID_MAX : 12;   // some plates have a spare row
    grid_n = 12;
    int words = 0;
    for (int i = 0; i < rows; i++) {
        grid_number[i] = seed_plate_number(&grid_plate, i);
        grid_doubt[i] = seed_plate_doubt(&grid_plate, i);
        if (i >= 12 && grid_number[i]) grid_n = GRID_MAX;
    }
    for (int i = 0; i < grid_n; i++) words += plate_is_word(grid_number[i]);
    return words * GRID_MAX / grid_n;
}

// The words make sense one way only, mostly: upside down with the columns the
// wrong way round, a plate has the same words in reverse order.
static void grid_find_reading() {
    int best = 0, best_score = -1, right = 0;
    const int n = seed_plate_readings(&grid_plate);
    for (int r = 0; r < n; r++) {
        int score = grid_take_reading(r);
        if (grid_seed_ok()) { score += 2 * GRID_MAX; right++; }
        if (score > best_score) { best_score = score; best = r; }   // else the likely one, which comes first
    }
    grid_take_reading(best);
    grid_unsure = right > 1;
}

static void grid_job_tick(lv_timer_t *) {
    if (!platform_aside_done()) return;
    square_job_over();
    bool marks = false;
    if (grid_ok) {
        grid_find_reading();
        for (uint16_t v : grid_number) marks |= v != 0;
    }
    if (marks) { grid_page = 0; ui_goto(UI_GRID_PHOTO); return; }
    const bool found = grid_ok;
    ui_goto(UI_GRID_SCAN);
    plate_say(found ? "No marks found. They must be clearly larger than the plate's own dots."
                    : "No plate found. All its squares in view, close and evenly lit.", AMBER);
}

static void grid_scan_tick(lv_timer_t *) {
    if (!square_tick(&plates[0])) return;
    square_job("Reading the plate" "\xE2\x80\xA6", grid_job, grid_job_tick);
}

static void build_grid_scan() {
    plate_shot_free(&plates[0]);
    grid_wipe();
    square_scan("Metal plate", "All squares in view, then tap.",
                [](lv_event_t *) { if (!plate_working) ui_goto(UI_GRID_GUIDE); }, grid_scan_tick);
}

// ---- the photo, straightened, twelve rows at a time, with what was read
constexpr float GRID_SPAN = 13;   // steps of the grid across the photo: the squares and half a one around them
static int grid_cell(int i) { return (int)lroundf((i + 1) * PIC / GRID_SPAN); }   // a column's or row's middle on it
static uint16_t grid_bit(int column) { return uint16_t(1u << (grid_plate.reversed ? column : PLATE_BITS - 1 - column)); }

static void grid_draw_photo() {
    const PlateShot &s = plates[0];
    for (int y = 0; y < PIC; y++)
        for (int x = 0; x < PIC; x++) {
            float px, py;
            seed_plate_position(&grid_plate, (x + 0.5f) * GRID_SPAN / PIC - 1,
                                (y + 0.5f) * GRID_SPAN / PIC - 1 + 12 * grid_page, &px, &py);
            const bool in = px >= 0 && py >= 0 && px < s.side && py < s.side;
            plate_pic[y * PIC + x] = in ? s.photo[(int)py * s.side + (int)px] : 0;
        }
    lv_obj_invalidate(plate_img);
}

static void grid_rings_cb(lv_event_t *e) {
    lv_layer_t *layer = lv_event_get_layer(e);
    lv_area_t a;
    lv_obj_get_coords(lv_event_get_target_obj(e), &a);
    if (!plates[0].photo) return;   // wiped, and fading out
    for (int r = 0; r < PLATE_ROWS; r++)
        for (int c = 0; c < PLATE_BITS; c++) {
            const uint16_t bit = grid_bit(c);
            const int i = 12 * grid_page + r, x = a.x1 + grid_cell(c), y = a.y1 + grid_cell(r);
            const bool doubt = grid_doubt[i] & bit;
            if (grid_number[i] & bit) plate_ring(layer, x, y, 17, 2, doubt ? ON_DOUBT : ON_DOT);
            else if (doubt) plate_ring(layer, x, y, 11, 1, ON_DOUBT);
        }
}

static void grid_row_show(int r) {
    const uint16_t v = grid_number[12 * grid_page + r];
    const bool ok = plate_is_word(v);
    lv_label_set_text(plate_word[r], ok ? seed_word(v - 1) : "?");
    lv_obj_set_style_text_color(plate_word[r], !ok ? RED : grid_doubt[12 * grid_page + r] ? AMBER : TEXT, 0);
}

static void grid_say() {
    if (grid_unsure) plate_say("A seed in another order, too. Compare row 1.", AMBER);
    else if (grid_seed_ok()) plate_say("A valid seed. Compare it with the plate.", GREEN);
    else plate_say("Not a seed yet. Tap squares to correct them.", AMBER);
}

static void grid_touch_cb(lv_event_t *) {
    lv_indev_t *in = lv_indev_active();
    if (!in || !plates[0].photo) return;
    lv_point_t p;
    lv_indev_get_point(in, &p);
    const int c = (int)lroundf((p.x - PIC_X) * GRID_SPAN / PIC - 1), r = (int)lroundf((p.y - PIC_Y) * GRID_SPAN / PIC - 1);
    if (c < 0 || r < 0 || c >= PLATE_BITS || r >= PLATE_ROWS) return;
    grid_number[12 * grid_page + r] ^= grid_bit(c);
    grid_doubt[12 * grid_page + r] &= uint16_t(~grid_bit(c));
    grid_unsure = false;
    grid_row_show(r);
    grid_say();
    lv_obj_invalidate(plate_img);
}

// The other ways to read the plate, those in which most rows are words.
static void grid_order() {
    const int n = seed_plate_readings(&grid_plate), from = grid_reading;
    for (int i = 1; i <= n; i++)
        if (grid_take_reading((from + i) % n) * 4 >= GRID_MAX * 3) break;
    grid_page = 0;
    ui_goto(UI_GRID_PHOTO);
}
static void grid_order_cb(lv_event_t *) {
    ask("Read it another way?", "Upside down, or with the columns the other way round. Corrections are dropped.", "Read", grid_order);
}

static void grid_next_cb(lv_event_t *) {
    if (grid_n == GRID_MAX && !grid_page) { grid_page = 1; ui_goto(UI_GRID_PHOTO); return; }
    for (int i = 0; i < grid_n; i++)
        if (!plate_is_word(grid_number[i])) {
            char s[48];
            snprintf(s, sizeof(s), "Row %d isn't a word. Check its marks.", i + 1);
            plate_say(s, RED);
            return;
        }
    if (!grid_seed_ok()) { plate_say("Not a valid seed. Compare every row with the plate.", RED); return; }
    nslots = 0;
    for (int i = 0; i < grid_n; i++) {
        slots[nslots] = {};
        slots[nslots].word = int16_t(grid_number[i] - 1);
        slots[nslots++].piece = -1;
    }
    new_words = nslots;
    secure_zero(word_idx, sizeof(word_idx));
    word_n = 0;
    page_review_y = 0;
    from_plate = true;
    ui_goto(UI_PAGE_REVIEW);
}

static void grid_back_cb(lv_event_t *) {
    if (grid_page) { grid_page = 0; ui_goto(UI_GRID_PHOTO); return; }
    ask("Take another photo?", "What was read from this one is forgotten.", "New photo", [] { ui_goto(UI_GRID_SCAN); });
}

static void build_grid_photo() {
    from_plate = false;
    lv_obj_t *scr = screen();
    lv_obj_set_width(topbar(scr, grid_n == GRID_MAX ? grid_page ? "13 to 24" : "1 to 12" : "Plate", grid_back_cb), PIC_X - 8);
    lv_obj_t *img = plate_picture(scr);
    lv_obj_add_event_cb(img, grid_touch_cb, LV_EVENT_CLICKED, nullptr);
    lv_obj_add_event_cb(img, grid_rings_cb, LV_EVENT_DRAW_POST, nullptr);
    grid_draw_photo();
    plate_hint = plate_label(scr, "", &inter_13, TEXT_2, M, BAR + 6, SIDE_W - 4);
    grid_say();
    plate_label(scr, grid_plate.reversed ? "Columns 1 to 2048" : "Columns 2048 to 1", &inter_13, TEXT_3, M, BAR + 84, SIDE_W - 4);
    for (int r = 0; r < PLATE_ROWS; r++) {   // each beside its row
        const int y = PIC_Y + grid_cell(r) - 10;
        char num[12];
        snprintf(num, sizeof(num), "%d", 12 * grid_page + r + 1);
        plate_label(scr, num, &inter_13, TEXT_3, PIC_X - 100, y + 1, 18, LV_TEXT_ALIGN_RIGHT);
        plate_word[r] = plate_label(scr, "", &inter_15, TEXT, PIC_X - 78, y - 1, 76);
        grid_row_show(r);
    }
    plate_btn(btn_ghost(scr, "Order", grid_order_cb, nullptr, TEXT), M, H - M - 2 * BTN_H - 8, SIDE_W, BTN_H);
    plate_btn(btn_primary(scr, grid_n == GRID_MAX && !grid_page ? "Next" : "Done", grid_next_cb), M, H - M - BTN_H, SIDE_W, BTN_H);
    show(scr);
}
