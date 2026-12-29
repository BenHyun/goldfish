// Part of ui.cpp, after ui_plate.inc, whose camera view and photo it shares.
//
// Dice photo: the rolls for a new seed read off one photo of loose dice. The
// reader (dice_detect) and the check of every die against the photo are Kern's.
// The dice count in reading order, which depends on where they lie and never on
// what they show, so the order takes nothing from the entropy.
extern "C" {
#include <dice_detect.h>
}

static CAMERA_MEM dice_detect_result_t dice;
static bool dice_ok;              // the job's result
static int dice_i;                // the die compared with the photo
static bool dice_new;             // it was just added by hand
static uint8_t dice_last[6];      // how often each face came in the last photo used
static bool dice_has_last;
static lv_obj_t *dice_key[6], *dice_title, *dice_next;

static void dice_wipe() {
    secure_zero(&dice, sizeof(dice));
    dice_i = 0;
    dice_ok = dice_new = false;
}
static void dice_forget_last() {
    secure_zero(dice_last, sizeof(dice_last));
    dice_has_last = false;
}

// ---- what to show the camera
static void dice_guide_back_cb(lv_event_t *) {
    if (entropy_n) ui_goto(UI_ENTROPY_DICE);   // rolls that are in already stay
    else entropy_leave();
}

static void build_dice_guide() {
    entropy_dice = true;
    lv_obj_t *scr = screen();
    topbar(scr, "Dice photo", dice_guide_back_cb);
    lv_obj_t *c = card(scr, 230, 230);
    lv_obj_remove_flag(c, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_pad_all(c, 0, 0);
    lv_obj_set_pos(c, M, BAR + 6);
    static const char *const faces[] = {ICON_DICE_3, ICON_DICE_6, ICON_DICE_1, ICON_DICE_4, ICON_DICE_2, ICON_DICE_5,
                                        ICON_DICE_6, ICON_DICE_2, ICON_DICE_4, ICON_DICE_1, ICON_DICE_5, ICON_DICE_3};
    static const uint8_t at[][2] = {{14, 22}, {70, 10}, {124, 28}, {178, 12}, {30, 76}, {86, 66},
                                    {146, 82}, {12, 130}, {70, 122}, {182, 134}, {42, 178}, {120, 170}};
    for (int i = 0; i < 12; i++) lv_obj_set_pos(text(c, faces[i], &icons_40, i % 5 ? TEXT : ACCENT), at[i][0], at[i][1]);
    constexpr int X = 266, TW = W - X - M;
    static const char *const lines[] = {"Roll 50 dice on a plain surface. White with dark dots is best.",
                                        "They may touch, but not lie on each other.",
                                        "Hold the camera flat above them, every die in view.",
                                        "24 words: 99 rolls, so two photos. Roll all dice again in between."};
    static const int tall[] = {40, 40, 40, 58};
    int y = BAR + 4;
    for (int i = 0; i < 4; i++) {
        plate_label(scr, lines[i], &inter_13, TEXT_2, X, y, TW);
        y += tall[i];
    }
    plate_btn(btn_primary(scr, ICON_CAMERA "   Start", go_cb, GO(UI_DICE_SCAN)), X, H - M - BTN_H, TW, BTN_H);
    show(scr);
}

// ---- the camera, and the job that reads its photo
static void dice_job() {
    const PlateShot &s = plates[0];
    dice_ok = dice_detect(s.photo, s.side, s.side, &dice);
}

static void dice_job_tick(lv_timer_t *) {
    if (!platform_aside_done()) return;
    square_job_over();
    if (dice_ok && dice.count) { ui_goto(UI_DICE_PHOTO); return; }
    const bool ok = dice_ok;
    plate_shot_free(&plates[0]);
    ui_goto(UI_DICE_SCAN);
    plate_say(ok ? "No dice found. White dice with dark dots, evenly lit." : "Out of memory. Restart the device.", AMBER);
}

static void dice_scan_tick(lv_timer_t *) {
    PlateShot &s = plates[0];
    if (!square_tick(&s)) return;
    dice_wipe();
    square_job("Reading the dice" "\xE2\x80\xA6", dice_job, dice_job_tick);
}

static void build_dice_scan() {
    plate_shot_free(&plates[0]);
    dice_wipe();
    square_scan("Dice photo", "Flat above the dice, all in view, then tap.",
                [](lv_event_t *) { if (!plate_working) ui_goto(UI_DICE_GUIDE); }, dice_scan_tick);
}

// ---- the photo with what was read
static int dice_open() {   // dice added by hand that have no number yet
    int n = 0;
    for (size_t i = 0; i < dice.count; i++) n += dice.dice[i].value == 0;
    return n;
}

// The photo in the picture's place: k of its pixels to one, (x0, y0) at the corner.
static void dice_draw_photo(float x0, float y0, float k) {
    const PlateShot &s = plates[0];
    const int n = LV_MAX(1, (int)lroundf(k));   // smaller: the mean of n x n; larger: between four
    for (int y = 0; y < PIC; y++)
        for (int x = 0; x < PIC; x++) {
            const float px = x0 + x * k, py = y0 + y * k;
            const int ix = (int)floorf(px), iy = (int)floorf(py);
            uint8_t &to = plate_pic[y * PIC + x];
            to = 0;
            if (ix < 0 || iy < 0 || ix + n >= s.side || iy + n >= s.side) continue;
            const uint8_t *p = s.photo + iy * s.side + ix;
            if (n > 1) {
                int sum = 0;
                for (int j = 0; j < n; j++)
                    for (int i = 0; i < n; i++) sum += p[j * s.side + i];
                to = uint8_t(sum / (n * n));
            } else {
                const float fx = px - ix, fy = py - iy;
                to = uint8_t((p[0] * (1 - fx) + p[1] * fx) * (1 - fy) + (p[s.side] * (1 - fx) + p[s.side + 1] * fx) * fy);
            }
        }
    lv_obj_invalidate(plate_img);
}

static void dice_outline(lv_layer_t *layer, const lv_area_t &a, const dice_detect_die_t &d, float x0, float y0, float k,
                         lv_color_t c, int width) {
    lv_draw_line_dsc_t l;
    lv_draw_line_dsc_init(&l);
    l.color = c;
    l.width = width;
    for (int i = 0; i < 4; i++) {
        const float *p = d.corner[i], *q = d.corner[(i + 1) % 4];
        l.p1.x = a.x1 + (int)((p[0] - x0) / k);
        l.p1.y = a.y1 + (int)((p[1] - y0) / k);
        l.p2.x = a.x1 + (int)((q[0] - x0) / k);
        l.p2.y = a.y1 + (int)((q[1] - y0) / k);
        lv_draw_line(layer, &l);
    }
}

static void dice_marks_cb(lv_event_t *e) {
    const PlateShot &s = plates[0];
    if (!s.photo) return;   // wiped, and fading out
    lv_layer_t *layer = lv_event_get_layer(e);
    lv_area_t a;
    lv_obj_get_coords(lv_event_get_target_obj(e), &a);
    const float k = (float)s.side / PIC;
    for (size_t i = 0; i < dice.count; i++) {
        const dice_detect_die_t &d = dice.dice[i];
        const lv_color_t c = d.value == 0 ? ON_MISSING : d.uncertain ? ON_DOUBT : ON_DOT;
        dice_outline(layer, a, d, 0, 0, k, c, 1);
        const int x = a.x1 + (int)(d.x / k), y = a.y1 + (int)(d.y / k), h = lv_font_get_line_height(&inter_13) / 2;
        const lv_area_t box = {x - 5, y - h + 1, x + 5, y + h - 1};
        lv_draw_rect_dsc_t r;
        lv_draw_rect_dsc_init(&r);
        r.bg_color = lv_color_black();
        r.bg_opa = LV_OPA_70;
        r.radius = 3;
        lv_draw_rect(layer, &r, &box);
        const char digit[2] = {d.value ? char('0' + d.value) : '?', 0};
        const lv_area_t at = {x - 8, y - h, x + 8, y + h};
        lv_draw_label_dsc_t l;
        lv_draw_label_dsc_init(&l);
        l.color = c;
        l.font = &inter_13;
        l.align = LV_TEXT_ALIGN_CENTER;
        l.text = digit;
        l.text_local = 1;   // drawn later: it keeps its own copy
        lv_draw_label(layer, &l, &at);
    }
}

// Opens die i, wherever sorting puts it.
static void dice_open_at(int i, bool added) {
    const float x = dice.dice[i].x, y = dice.dice[i].y;
    dice_detect_sort(&dice);
    for (size_t k = 0; k < dice.count; k++)
        if (dice.dice[k].x == x && dice.dice[k].y == y) dice_i = (int)k;
    dice_new = added;
    ui_goto(UI_DICE_CHECK);
}

static void dice_tap_cb(lv_event_t *) {
    lv_indev_t *in = lv_indev_active();
    const PlateShot &s = plates[0];
    if (!in || !s.photo) return;
    lv_point_t p;
    lv_indev_get_point(in, &p);
    const float k = (float)s.side / PIC, x = (p.x - PIC_X) * k, y = (p.y - PIC_Y) * k;
    int i = dice_detect_find(&dice, x, y);
    const bool added = i < 0;
    if (added) i = dice_detect_add(&dice, x, y, s.side / 16.0f);
    if (i >= 0) dice_open_at(i, added);
}

static void dice_check_cb(lv_event_t *) {   // goes on where it was left
    size_t i = 0;
    while (i < dice.count && dice.dice[i].checked) i++;
    dice_open_at(i < dice.count ? (int)i : 0, false);
}

// ---- into the rolls
static int dice_used() { return LV_MIN((int)dice.count, entropy_needed() - entropy_n); }

static void dice_use() {
    const int n = dice_used();
    for (int i = 0; i < n; i++) entropy_in[entropy_n++] = char('0' + dice.dice[i].value);
    entropy_in[entropy_n] = 0;
    plate_wipe();
    if (entropy_n < entropy_needed()) { ui_goto(UI_ENTROPY_DICE); return; }
    dice_forget_last();
    if (entropy_check(entropy_in, entropy_n, true)) { ui_goto(UI_ENTROPY_SUSPECT); return; }
    ui_entropy_accept();
}

// The dice that were photographed before, not rolled again: nothing new in them.
static void dice_use_new() {
    uint8_t now[6] = {};
    for (size_t i = 0; i < dice.count; i++) now[dice.dice[i].value - 1]++;
    int off = 0;
    for (int i = 0; i < 6; i++) off += abs(now[i] - dice_last[i]);
    const bool same = dice_has_last && off <= 2;
    memcpy(dice_last, now, sizeof(now));
    dice_has_last = true;
    secure_zero(now, sizeof(now));
    if (same) ask("The same throw again?", "These dice show what the last photo showed. Without rolling all of them again the "
                  "seed is easier to guess.", "I rolled them again", dice_use, true);
    else dice_use();
}

static void dice_ask_use() {
    dice_detect_sort(&dice);
    char body[200];
    const int n = dice_used();
    int o = snprintf(body, sizeof(body), "Are there exactly %d dice, and does every number match its die?", (int)dice.count);
    if (n < (int)dice.count)
        snprintf(body + o, sizeof(body) - o, " Only %d more are needed: the first %d count, row by row from the top left.", n, n);
    ask("Use these rolls?", body, "Use them", dice_use_new);
}

static void dice_done_cb(lv_event_t *) {
    if (dice_open()) { plate_say("Red dice have no number yet. Tap them.", RED); return; }
    if (dice.count) dice_ask_use();
}

static void dice_photo_back_cb(lv_event_t *) {
    ask("Discard this photo?", "What was read from it is forgotten.", "Discard", [] { ui_goto(UI_DICE_SCAN); }, true);
}

static void build_dice_photo() {
    lv_obj_t *scr = screen();
    char s[48];
    snprintf(s, sizeof(s), "%d dice", (int)dice.count);
    lv_obj_set_width(topbar(scr, s, dice_photo_back_cb), PIC_X - 8);
    lv_obj_t *img = plate_picture(scr);
    lv_obj_add_event_cb(img, dice_tap_cb, LV_EVENT_CLICKED, nullptr);
    lv_obj_add_event_cb(img, dice_marks_cb, LV_EVENT_DRAW_POST, nullptr);
    dice_draw_photo(0, 0, (float)plates[0].side / PIC);
    int doubt = 0, checked = 0;
    for (size_t i = 0; i < dice.count; i++) {
        doubt += dice.dice[i].uncertain;
        checked += dice.dice[i].checked;
    }
    const int w = PIC_X - 2 * M;
    plate_hint = plate_label(scr, "", &inter_13, TEXT_2, M, BAR + 6, w);
    if (dice_open()) plate_say("Red dice have no number yet. Tap them.", RED);
    else if (dice.too_oblique && !checked) plate_say("Tilted photo: sides may have been read as dice. One from straight above works best.", AMBER);
    else if (checked) { snprintf(s, sizeof(s), "%d of %d checked.", checked, (int)dice.count); plate_say(s); }
    else if (doubt) { snprintf(s, sizeof(s), "Not sure of %d, in orange.", doubt); plate_say(s, AMBER); }
    else plate_say("Every die found?");
    plate_label(scr, "Tap a die to correct it, or one that was missed to add it.", &inter_13, TEXT_3, M, BAR + 72, w);
    const bool all = checked == (int)dice.count;   // what is left to do stands out
    lv_obj_t *one = all ? btn_ghost(scr, "Check one by one", dice_check_cb, nullptr, TEXT)
                        : btn_primary(scr, "Check one by one", dice_check_cb);
    lv_obj_t *use = all ? btn_primary(scr, "Done", dice_done_cb) : btn_ghost(scr, "Done", dice_done_cb, nullptr, TEXT);
    plate_btn(one, M, H - M - 2 * BTN_H - 8, w, BTN_H);
    plate_btn(use, M, H - M - BTN_H, w, BTN_H);
    if (!dice.count) lv_obj_add_flag(one, LV_OBJ_FLAG_HIDDEN);
    show(scr);
}

// ---- one die, large, beside the number read
constexpr float LENS_EDGES = 2.6f;   // edges of a die across the picture

static void dice_lens(const dice_detect_die_t &d, float *x0, float *y0, float *k) {
    const float across = (fabsf(d.corner[2][0] - d.corner[0][0]) + fabsf(d.corner[2][1] - d.corner[0][1])) * 0.7f * LENS_EDGES;
    *k = LV_MAX(across, 20.0f) / PIC;
    *x0 = d.x - *k * PIC / 2;
    *y0 = d.y - *k * PIC / 2;
}

static void dice_check_show() {
    const dice_detect_die_t &d = dice.dice[dice_i];
    lv_label_set_text_fmt(dice_title, "Die %d of %d", dice_i + 1, (int)dice.count);
    char s[24];
    if (d.value) snprintf(s, sizeof(s), "Reads %d. Right?", d.value);
    else snprintf(s, sizeof(s), "What does it show?");
    plate_say(s, d.value ? TEXT : AMBER);
    secure_zero(s, sizeof(s));
    for (int i = 0; i < 6; i++) {
        const bool on = d.value == i + 1;
        lv_obj_set_style_bg_color(dice_key[i], on ? ACCENT : SURFACE, 0);
        lv_obj_set_style_text_color(lv_obj_get_child(dice_key[i], 0), on ? lv_color_white() : TEXT, 0);
    }
    lv_obj_set_style_opa(dice_next, d.value ? LV_OPA_COVER : LV_OPA_40, 0);
    float x0, y0, k;
    dice_lens(d, &x0, &y0, &k);
    dice_draw_photo(x0, y0, k);
}

static void dice_key_cb(lv_event_t *e) {   // stays on the die, so that the correction is seen
    dice_detect_die_t &d = dice.dice[dice_i];
    d.value = uint8_t((intptr_t)lv_event_get_user_data(e));
    d.uncertain = false;
    dice_check_show();
}

static void dice_check_back_cb(lv_event_t *) {
    if (dice_new && dice.dice[dice_i].value == 0) dice_detect_remove(&dice, dice_i);   // tapped by mistake
    ui_goto(UI_DICE_PHOTO);
}

static void dice_step_cb(lv_event_t *e) {
    dice_detect_die_t &d = dice.dice[dice_i];
    if ((intptr_t)lv_event_get_user_data(e) < 0) {
        if (dice_i > 0) { dice_i--; dice_check_show(); }
        return;
    }
    if (!d.value) return;
    d.checked = true;
    d.uncertain = false;
    if (dice_i + 1 < (int)dice.count) { dice_i++; dice_check_show(); return; }
    size_t checked = 0;
    for (size_t i = 0; i < dice.count; i++) checked += dice.dice[i].checked;
    ui_goto(UI_DICE_PHOTO);
    if (checked == dice.count) dice_ask_use();
}

static void dice_remove() {
    dice_detect_remove(&dice, dice_i);
    dice_new = false;
    if (dice_i < (int)dice.count) ui_goto(UI_DICE_CHECK);
    else ui_goto(UI_DICE_PHOTO);
}
static void dice_remove_cb(lv_event_t *) {
    ask("Remove this one?", "Only if it is not a die. Leaving out dice for what they show makes the seed weaker.", "Remove", dice_remove, true);
}

static void build_dice_check() {
    lv_obj_t *scr = screen();
    lv_obj_t *bar = topbar(scr, "", dice_check_back_cb);
    lv_obj_set_width(bar, PIC_X - 8);
    dice_title = text(scr, "", &inter_17_semi, TEXT);
    lv_obj_set_pos(dice_title, 50, 17);
    lv_obj_t *img = plate_picture(scr);
    lv_obj_add_event_cb(img, [](lv_event_t *e) {   // says which one is meant where several touch
        if (!plates[0].photo || dice_i >= (int)dice.count) return;
        lv_area_t a;
        lv_obj_get_coords(lv_event_get_target_obj(e), &a);
        const dice_detect_die_t &d = dice.dice[dice_i];
        float x0, y0, k;
        dice_lens(d, &x0, &y0, &k);
        dice_outline(lv_event_get_layer(e), a, d, x0, y0, k, ON_GUIDE, 2);
    }, LV_EVENT_DRAW_POST, nullptr);
    constexpr int KW = (PIC_X - 2 * M - 16) / 3, KH = 62;
    plate_hint = plate_label(scr, "", &inter_15, TEXT, M, BAR + 4, PIC_X - 2 * M);
    static const char *const faces[] = {ICON_DICE_1, ICON_DICE_2, ICON_DICE_3, ICON_DICE_4, ICON_DICE_5, ICON_DICE_6};
    for (int i = 0; i < 6; i++) {
        dice_key[i] = key_button(scr, M + i % 3 * (KW + 8), BAR + 30 + i / 3 * (KH + 8), KW, KH, dice_key_cb, i + 1);
        lv_obj_center(text(dice_key[i], faces[i], &icons_40, TEXT));
    }
    constexpr int Y = BAR + 30 + 2 * (KH + 8);
    lv_obj_t *b = key_button(scr, M, Y, KW, H - 12 - Y, dice_step_cb, -1);
    lv_obj_center(text(b, ICON_LEFT, &inter_17_semi, TEXT));
    b = key_button(scr, M + KW + 8, Y, KW, H - 12 - Y, dice_remove_cb, 0);
    lv_obj_center(text(b, ICON_TRASH, &inter_17_semi, RED));
    dice_next = key_button(scr, M + 2 * (KW + 8), Y, KW, H - 12 - Y, dice_step_cb, 1);
    lv_obj_set_style_bg_color(dice_next, TEXT, 0);
    lv_obj_center(text(dice_next, ICON_RIGHT, &inter_17_semi, lv_color_white()));
    dice_check_show();
    show(scr);
}
