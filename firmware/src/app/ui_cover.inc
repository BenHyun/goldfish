// Part of ui.cpp, for the wide screen.
//
// Calculator cover: a working calculator over everything else, for people who
// should not see what the device is. It stands in for the first screen after
// power-on and for the screensaver. The code set by the owner, typed on its own
// and followed by "=", removes it. It hides the device and protects nothing.
// The arithmetic and the looks are Kern's.
extern "C" {
#include <calc.h>
LV_FONT_DECLARE(calc_15);
LV_FONT_DECLARE(calc_20);
LV_FONT_DECLARE(calc_26);
LV_FONT_DECLARE(calc_40);
}

constexpr uint32_t COVER_MIN = 1000, COVER_MAX = 999999999;   // 4 to 9 digits, the first not 0
constexpr int COVER_LINES = 4;
static uint32_t cover_code;       // 0: the cover is off
static lv_obj_t *cover, *cover_past, *cover_line, *cover_number;
static calc_t cover_calc;
static char cover_history[COVER_LINES][CALC_LINE_SIZE + 2 * CALC_TEXT_SIZE];
static bool cover_opening;

static const struct { char key; const char *s; } COVER_KEYS[] = {
    {'C', "C"},        {'B', LV_SYMBOL_BACKSPACE}, {'%', "%"}, {'/', "\xC3\xB7"},
    {'7', "7"},        {'8', "8"},                 {'9', "9"}, {'*', "\xC3\x97"},
    {'4', "4"},        {'5', "5"},                 {'6', "6"}, {'-', "\xE2\x88\x92"},
    {'1', "1"},        {'2', "2"},                 {'3', "3"}, {'+', "+"},
    {'n', "\xC2\xB1"}, {'0', "0"},                 {'.', "."}, {'=', "="},
};
constexpr int COVER_KX = 230, COVER_PAD = 10, COVER_GAP = 6;   // the keys start at KX, the numbers are left of them

static void cover_close(void *) {
    if (cover) lv_obj_delete(cover);
    cover = nullptr;
    cover_opening = false;
    secure_zero(&cover_calc, sizeof(cover_calc));
    secure_zero(cover_history, sizeof(cover_history));
}

static void cover_show() {
    static const lv_font_t *const fonts[] = {&calc_40, &calc_26, &calc_20, &calc_15};
    char s[CALC_LINE_SIZE];
    calc_text(&cover_calc, s, sizeof(s));
    const lv_font_t *font = fonts[0];   // the largest it fits in
    for (const lv_font_t *f : fonts) {
        font = f;
        lv_point_t size;
        lv_text_get_size(&size, s, f, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
        if (size.x <= COVER_KX - 2 * COVER_PAD) break;
    }
    lv_obj_set_style_text_font(cover_number, font, 0);
    lv_label_set_text(cover_number, s);
    calc_line(&cover_calc, s, sizeof(s));
    lv_label_set_text(cover_line, s);
    secure_zero(s, sizeof(s));
}

static void cover_key(char key) {
    if (key != '=') { calc_key(&cover_calc, key); cover_show(); return; }
    const uint32_t n = calc_plain_number(&cover_calc);
    if (n && n == cover_code) {   // not from within the event of a button that goes away with it
        cover_opening = true;
        lv_async_call(cover_close, nullptr);
        return;
    }
    // Only whole calculations are kept above the number, so that a mistyped code is not.
    const bool whole = cover_calc.count > 0 && cover_calc.typing;
    static char line[CALC_LINE_SIZE], all[sizeof(cover_history) + COVER_LINES];
    char last[CALC_TEXT_SIZE], result[CALC_TEXT_SIZE];
    calc_line(&cover_calc, line, sizeof(line));
    calc_text(&cover_calc, last, sizeof(last));
    calc_key(&cover_calc, key);
    if (whole) {
        calc_text(&cover_calc, result, sizeof(result));
        memmove(cover_history[0], cover_history[1], sizeof(cover_history) - sizeof(cover_history[0]));
        snprintf(cover_history[COVER_LINES - 1], sizeof(cover_history[0]), "%s %s = %s", line, last, result);
        int o = 0;
        all[0] = 0;
        for (const char *h : cover_history)
            if (h[0]) o += snprintf(all + o, sizeof(all) - o, "%s%s", o ? "\n" : "", h);
        lv_label_set_text(cover_past, all);
    }
    cover_show();
}

static lv_obj_t *cover_label(lv_obj_t *parent, lv_color_t c, lv_label_long_mode_t mode) {
    lv_obj_t *l = text(parent, "", &calc_15, c, LV_TEXT_ALIGN_RIGHT);
    lv_obj_set_width(l, LV_PCT(100));
    lv_label_set_long_mode(l, mode);
    return l;
}

static void cover_open() {
    if (cover) return;
    ui_screensaver(false);
    calc_reset(&cover_calc);
    // Its own colours: nothing here should look like the rest of the device.
    const lv_color_t back = lv_color_hex(0x15171C), digit = lv_color_hex(0x2C3038), function = lv_color_hex(0x4B515E),
                     op = lv_color_hex(0x2F7DF6), ink = lv_color_hex(0xF4F6FA), faint = lv_color_hex(0x8A92A3);
    cover = lv_obj_create(lv_layer_top());
    lv_obj_remove_style_all(cover);
    lv_obj_set_size(cover, W, H);
    lv_obj_set_style_bg_color(cover, back, 0);
    lv_obj_set_style_bg_opa(cover, LV_OPA_COVER, 0);
    lv_obj_remove_flag(cover, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(cover, LV_OBJ_FLAG_CLICKABLE);

    lv_obj_t *d = lv_obj_create(cover);
    lv_obj_remove_style_all(d);
    lv_obj_remove_flag(d, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_remove_flag(d, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_pos(d, COVER_PAD, COVER_PAD);
    lv_obj_set_size(d, COVER_KX - 2 * COVER_PAD, H - 2 * COVER_PAD);
    lv_obj_set_flex_flow(d, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(d, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_END);
    lv_obj_set_style_pad_row(d, 6, 0);
    cover_past = cover_label(d, faint, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_line_space(cover_past, 6, 0);
    cover_line = cover_label(d, faint, LV_LABEL_LONG_WRAP);
    cover_number = cover_label(d, ink, LV_LABEL_LONG_CLIP);

    constexpr int KW = (W - COVER_PAD - COVER_KX - 3 * COVER_GAP) / 4, KH = (H - 2 * COVER_PAD - 4 * COVER_GAP) / 5;
    for (int i = 0; i < 20; i++) {
        const char k = COVER_KEYS[i].key;
        const lv_color_t c = strchr("/*-+=", k) ? op : strchr("CB%", k) ? function : digit;
        lv_obj_t *b = lv_button_create(cover);
        lv_obj_remove_style_all(b);
        lv_obj_set_pos(b, COVER_KX + i % 4 * (KW + COVER_GAP), COVER_PAD + i / 4 * (KH + COVER_GAP));
        lv_obj_set_size(b, KW, KH);
        lv_obj_set_style_radius(b, KH / 3, 0);
        lv_obj_set_style_bg_color(b, c, 0);
        lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
        lv_obj_set_style_bg_color(b, lv_color_lighten(c, LV_OPA_30), LV_STATE_PRESSED);
        lv_obj_add_event_cb(b, [](lv_event_t *e) {
            if (cover && !cover_opening) cover_key(COVER_KEYS[(intptr_t)lv_event_get_user_data(e)].key);
        }, LV_EVENT_CLICKED, (void *)(intptr_t)i);
        lv_obj_center(text(b, COVER_KEYS[i].s, k == 'B' ? &calc_20 : &calc_26, ink));
    }
    cover_show();
}

// ---- settings, from Home
static char cover_entry[10];
static uint32_t cover_first;      // the new code, while it is asked for again
static const char *cover_err;
static lv_obj_t *cover_entry_l;

static void cover_forget_entry() {
    secure_zero(cover_entry, sizeof(cover_entry));
    cover_first = 0;
    cover_err = nullptr;
}

static void cover_set_cb(lv_event_t *) { cover_forget_entry(); ui_goto(UI_COVER_CODE); }

static void cover_turn_off() {
    cover_err = platform_cover_save(0) ? nullptr : "Couldn't turn it off. Try again.";
    if (!cover_err) cover_code = 0;
    ui_goto(UI_COVER);
}

static void build_cover_settings() {
    const char *err = cover_err;
    cover_forget_entry();
    lv_obj_t *scr = screen();
    topbar(scr, "Calculator cover", to_home_cb);
    static const char *const off[] = {
        "The device looks like a calculator when it starts, and after a minute without a touch.",
        "Type your code on it, then =, to get to Goldfish. Everything else just calculates.",
        "It hides Goldfish but doesn't lock it. The code is the only thing ever saved on the device, never a seed.",
        "A forgotten code can only be removed with a computer."};
    static const char *const on[] = {
        "It is on: the calculator comes up at every start, and after a minute without a touch.",
        "Type your code, then =, to get to Goldfish.",
        "A seed that is loaded stays loaded behind it. Unplug the device to forget the seed.",
        "A forgotten code can only be removed with a computer."};
    int y = BAR + 8;
    for (const char *s : cover_code ? on : off) {
        lv_obj_t *l = text(scr, s, &inter_13, TEXT_2, LV_TEXT_ALIGN_LEFT);
        lv_obj_set_width(l, W - 2 * M);
        lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP);
        lv_obj_set_pos(l, M, y);
        lv_obj_update_layout(l);
        y += lv_obj_get_height(l) + 10;
    }
    if (err) lv_obj_align(text(scr, err, &inter_13, RED), LV_ALIGN_BOTTOM_LEFT, M, -M - BTN_H - 8);
    auto put = [&](lv_obj_t *b, int i, int n) {
        const int w = (W - 2 * M - (n - 1) * 8) / n;
        lv_obj_set_size(b, w, BTN_H);
        lv_obj_set_pos(b, M + i * (w + 8), H - M - BTN_H);
        lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
    };
    if (!cover_code) {
        put(btn_primary(scr, "Choose a code", cover_set_cb), 0, 1);
    } else {
        put(btn_ghost(scr, "Turn off", [](lv_event_t *) {
            ask("Turn the cover off?", "The code is erased, and the device starts as Goldfish.", "Turn off", cover_turn_off);
        }, nullptr, TEXT), 0, 3);
        put(btn_ghost(scr, "Change code", cover_set_cb, nullptr, TEXT), 1, 3);
        put(btn_primary(scr, "Show it now", [](lv_event_t *) { cover_open(); }), 2, 3);
    }
    show(scr);
}

static void cover_code_key_cb(lv_event_t *e) {
    const intptr_t v = (intptr_t)lv_event_get_user_data(e);
    const size_t n = strlen(cover_entry);
    if (v == 'D') { if (n) cover_entry[n - 1] = 0; }
    else if (v != 'O') { if (n + 1 < sizeof(cover_entry)) cover_entry[n] = char(v); }
    else {
        const uint32_t code = strtoul(cover_entry, nullptr, 10);
        if (cover_entry[0] == '0' || code < COVER_MIN || code > COVER_MAX) {
            cover_err = "4 to 9 digits, the first one not 0.";
        } else if (!cover_first) {
            cover_first = code;
            cover_err = nullptr;
        } else if (code != cover_first) {
            cover_first = 0;
            cover_err = "Not the same code. Start again.";
        } else {
            const bool ok = platform_cover_save(code);
            cover_code = platform_cover_code();
            cover_forget_entry();
            if (!ok) cover_err = "Couldn't save the code. Try again.";
            ui_goto(UI_COVER);
            return;
        }
        secure_zero(cover_entry, sizeof(cover_entry));
        ui_goto(UI_COVER_CODE);
        return;
    }
    lv_label_set_text(cover_entry_l, cover_entry);
}

static void build_cover_code() {
    lv_obj_t *scr = screen();
    topbar(scr, cover_first ? "Repeat the code" : "New code", [](lv_event_t *) { ui_goto(UI_COVER); });
    constexpr int LX = M, LWD = 220 - 2 * M, GAP = 8, X0 = 220, KW = (W - M - X0 - 2 * GAP) / 3, KH = 52, Y0 = H - M - 4 * KH - 3 * GAP;
    auto left = [&](const char *s, const lv_font_t *f, lv_color_t c, int y) {
        lv_obj_t *l = text(scr, s, f, c, LV_TEXT_ALIGN_LEFT);
        lv_obj_set_width(l, LWD);
        lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP);
        lv_obj_set_pos(l, LX, y);
        return l;
    };
    cover_entry_l = left(cover_entry, &mono_26, TEXT, BAR + 24);
    left(cover_err ? cover_err : cover_first ? "The same one again." : "4 to 9 digits, the first one not 0.", &inter_13,
         cover_err ? RED : TEXT_2, BAR + 66);
    left("It is typed in plain sight: don't use a PIN or password you have elsewhere.", &inter_13, TEXT_3, BAR + 116);
    static const char *const names[] = {"1", "2", "3", "4", "5", "6", "7", "8", "9", "Del", "0", "OK"};
    for (int i = 0; i < 12; i++) {
        const intptr_t v = i == 9 ? 'D' : i == 11 ? 'O' : names[i][0];
        lv_obj_t *b = key_button(scr, X0 + i % 3 * (KW + GAP), Y0 + i / 3 * (KH + GAP), KW, KH, cover_code_key_cb, v);
        if (v == 'O') {
            lv_obj_set_style_bg_color(b, TEXT, 0);
            lv_obj_set_style_bg_color(b, TEXT_2, LV_STATE_PRESSED);
        }
        lv_obj_center(text(b, names[i], &inter_17_semi, v == 'O' ? BG : TEXT));
    }
    show(scr);
}
