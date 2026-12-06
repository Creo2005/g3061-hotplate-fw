#include "oled.h"
#include "ui_font.h"
#include "ui.h"
#include "settings.h"
#include "measurements.h"
#include "buttons.h"
#include "realtime.h"
#include "profile.h"

/* Ukrainian UI for the 128x32 SSD1306.
 *
 * Buttons (seen from the USB-C side): the right one is "+" (code LEFT,
 * P3.2), the left one is "-" (code RIGHT, P3.3). Holding a button repeats
 * 5 times a second and switches to steps of 10 after 2.5 seconds.
 *
 * Home: with the plain profile, +/- change the target (saved automatically
 * on release) and both short toggle heating; with a reflow profile both
 * short start or stop it. Both held for a second open the menu.
 * Menus: - moves up, + moves down, both short opens the row, both held
 * returns home. Heating keeps running.
 * Edit: +/- change the value; both short saves it, both held restores the
 * previous value. Nothing is written to EEPROM while a value is open. */

enum { HOME, MENU, EDIT };
enum { LIST_MAIN, LIST_PROFILE, LIST_P1, LIST_P2, LIST_COUNT };
enum { K_VALUE, K_MODE, K_BACK, K_SUB, K_SELECT };

typedef struct {
    uint8_t text, kind, arg; /* arg: setting, list or profile number */
} MenuItem;

typedef struct {
    const __code MenuItem *items;
    uint8_t count, parent, parent_item;
} MenuList;

static const __code MenuItem main_items[] = {
    {TXT_PROFILE, K_SUB, LIST_PROFILE}, {TXT_KP, K_VALUE, SET_KP},
    {TXT_KI, K_VALUE, SET_KI},          {TXT_KD, K_VALUE, SET_KD},
    {TXT_MAX, K_VALUE, SET_MAX},        {TXT_MIN, K_VALUE, SET_MIN},
    {TXT_CAL, K_VALUE, SET_CAL},        {TXT_OFFSET, K_VALUE, SET_OFFSET},
    {TXT_MODE, K_MODE, SET_MODE},       {TXT_EXIT, K_BACK, 0}};
static const __code MenuItem profile_items[] = {
    {TXT_P_NORMAL, K_SELECT, 0},  {TXT_P_PB, K_SELECT, 1},      {TXT_P_BI, K_SELECT, 2},
    {TXT_PARAMS, K_SUB, LIST_P1}, {TXT_PARAMS, K_SUB, LIST_P2}, {TXT_BACK, K_BACK, 0}};
static const __code MenuItem p1_items[] = {{TXT_PRE_T, K_VALUE, SET_P1_PRE_T},
                                           {TXT_PRE_S, K_VALUE, SET_P1_PRE_S},
                                           {TXT_SOAK_T, K_VALUE, SET_P1_SOAK_T},
                                           {TXT_SOAK_S, K_VALUE, SET_P1_SOAK_S},
                                           {TXT_PEAK_T, K_VALUE, SET_P1_PEAK_T},
                                           {TXT_PEAK_S, K_VALUE, SET_P1_PEAK_S},
                                           {TXT_BACK, K_BACK, 0}};
static const __code MenuItem p2_items[] = {{TXT_PRE_T, K_VALUE, SET_P2_PRE_T},
                                           {TXT_PRE_S, K_VALUE, SET_P2_PRE_S},
                                           {TXT_SOAK_T, K_VALUE, SET_P2_SOAK_T},
                                           {TXT_SOAK_S, K_VALUE, SET_P2_SOAK_S},
                                           {TXT_PEAK_T, K_VALUE, SET_P2_PEAK_T},
                                           {TXT_PEAK_S, K_VALUE, SET_P2_PEAK_S},
                                           {TXT_BACK, K_BACK, 0}};
#define COUNT(a) (sizeof a / sizeof a[0])
static const __code MenuList lists[LIST_COUNT] = {
    {main_items, COUNT(main_items), LIST_MAIN, 0},
    {profile_items, COUNT(profile_items), LIST_MAIN, 0},
    {p1_items, COUNT(p1_items), LIST_PROFILE, 3},
    {p2_items, COUNT(p2_items), LIST_PROFILE, 4},
};
static const __code uint8_t profile_names[PROFILE_COUNT + 1] = {TXT_P_NORMAL, TXT_P_PB, TXT_P_BI};
static const __code uint8_t stage_text[] = {TXT_OFF,     TXT_ST_PRE,  TXT_ST_SOAK, TXT_ST_REFLOW,
                                            TXT_ST_PEAK, TXT_ST_COOL, TXT_ST_DONE};

#define ROWS 3
#define ROW_PITCH 11
#define LIST_RIGHT 120 /* menu rows end here, the scroll bar sits to the right */
#define LOW_SUPPLY_CENTIVOLTS 1500
#define BUTTON_PLUS (BUTTON_EVENT_LEFT_RELEASE | BUTTON_EVENT_LEFT_REPEAT)
#define BUTTON_MINUS (BUTTON_EVENT_RIGHT_RELEASE | BUTTON_EVENT_RIGHT_REPEAT)

static uint8_t screen;
static uint8_t list;
static uint8_t selection;
static uint8_t top;
static uint8_t toast; /* seconds left for the "saved" message */
static uint16_t edit_backup;
static __BIT blink;
/* Native normalized 0..29 coordinates save 101 bytes versus uint16_t temperatures.
 * Clear history when limits change, so old and new scales never mix. */
static uint8_t history[101];
static uint16_t graph_min, graph_max;
#define DUTY_Q6_SCALE 64u
static uint16_t shown_duty; /* Q6 percent, 0..6400. */
static __BIT graph_due = 1;
/* Glyph indices of one line being assembled. */
static uint8_t field[28];

uint8_t ui_home(void) {
    return screen == HOME;
}

uint8_t ui_editing(void) {
    return screen == EDIT;
}

static const __code MenuItem *current_item(void) {
    if (list >= LIST_COUNT || selection >= lists[list].count)
        return 0;
    return &lists[list].items[selection];
}

/* ---------- text ---------- */

static uint8_t draw_glyph(uint8_t x, uint8_t y, uint8_t small, uint8_t glyph, uint8_t inverted) {
    if (small) {
        OLED_DrawBitmap(x, y, UI_SMALL_W, UI_SMALL_H, ui_small_font[glyph], inverted);
        return x + UI_SMALL_W;
    }
    OLED_DrawBitmap(x, y, UI_TEXT_W, UI_TEXT_H, ui_text_font[glyph], inverted);
    return x + UI_TEXT_W;
}

static uint8_t text_length(uint8_t id) {
    const __code uint8_t *s = &ui_text_data[ui_text_offset[id]];
    uint8_t n = 0;
    while (s[n] != UI_END)
        ++n;
    return n;
}

static uint8_t text_width(uint8_t id) {
    return text_length(id) * (ui_text_small[id] ? UI_SMALL_W : UI_TEXT_W);
}

static uint8_t draw_text(uint8_t x, uint8_t y, uint8_t id, uint8_t inverted) {
    const __code uint8_t *s = &ui_text_data[ui_text_offset[id]];
    uint8_t small = ui_text_small[id];
    while (*s != UI_END)
        x = draw_glyph(x, y, small, *s++, inverted);
    return x;
}

/* field[] builders: each takes the current length and returns the new one. */
static uint8_t put_glyph(uint8_t len, uint8_t glyph) {
    if (len < sizeof field)
        field[len++] = glyph;
    return len;
}

static uint8_t put_number(uint8_t len, uint16_t value, uint8_t decimals) {
    uint8_t digits[5], n = 0;
    do {
        digits[n++] = value % 10;
        value /= 10;
    } while (value || n <= decimals);
    while (n) {
        if (n == decimals)
            len = put_glyph(len, UI_G_DOT);
        len = put_glyph(len, digits[--n]);
    }
    return len;
}

static uint8_t put_two_digits(uint8_t len, uint8_t value) {
    return put_glyph(put_glyph(len, value / 10 % 10), value % 10);
}

static uint8_t put_text(uint8_t len, uint8_t id) {
    const __code uint8_t *s = &ui_text_data[ui_text_offset[id]];
    while (*s != UI_END)
        len = put_glyph(len, *s++);
    return len;
}

static uint8_t put_degrees(uint8_t len) {
    return put_glyph(put_glyph(len, UI_G_DEGREE), UI_G_C);
}

static uint8_t draw_field(uint8_t x, uint8_t y, uint8_t len, uint8_t small, uint8_t inverted) {
    uint8_t n;
    for (n = 0; n < len; ++n)
        x = draw_glyph(x, y, small, field[n], inverted);
    return x;
}

static void draw_field_right(uint8_t x_end, uint8_t y, uint8_t len, uint8_t small,
                             uint8_t inverted) {
    draw_field(x_end - len * (small ? UI_SMALL_W : UI_TEXT_W), y, len, small, inverted);
}

/* ---------- shapes ---------- */

static void draw_icon(uint8_t x, uint8_t y, uint8_t w, uint8_t h, const __code uint8_t *bmp,
                      uint8_t inverted) {
    OLED_DrawBitmap(x, y, w, h, bmp, inverted);
}

static void draw_circled(uint8_t x, uint8_t y, uint8_t number, uint8_t inverted) {
    static const __code uint8_t *const
        __code circled[PROFILE_COUNT + 1] = {ui_icon_circle0, ui_icon_circle1, ui_icon_circle2};
    if (number <= PROFILE_COUNT)
        draw_icon(x, y, UI_ICON_CIRCLE1_W, UI_ICON_CIRCLE1_H, circled[number], inverted);
}

/* One-pixel outline with clipped corners. */
static void draw_frame(uint8_t x, uint8_t y, uint8_t w, uint8_t h) {
    OLED_FillRect(x + 1, y, w - 2, 1, 1);
    OLED_FillRect(x + 1, y + h - 1, w - 2, 1, 1);
    OLED_FillRect(x, y + 1, 1, h - 2, 1);
    OLED_FillRect(x + w - 1, y + 1, 1, h - 2, 1);
}

/* Filled rectangle with clipped corners. */
static void draw_pill(uint8_t x, uint8_t y, uint8_t w, uint8_t h) {
    OLED_FillRect(x, y, w, h, 1);
    OLED_DrawPixel(x, y, 0);
    OLED_DrawPixel(x + w - 1, y, 0);
    OLED_DrawPixel(x, y + h - 1, 0);
    OLED_DrawPixel(x + w - 1, y + h - 1, 0);
}

static void draw_big_number(uint8_t x_end, uint8_t y, uint16_t value) {
    do {
        x_end -= UI_BIG_W;
        OLED_DrawBitmap(x_end, y, UI_BIG_W, UI_BIG_H, ui_big_digits[value % 10], 0);
        value /= 10;
    } while (value);
}

static uint8_t normalized(uint16_t value, uint8_t scale) {
    uint16_t low = settings_get(SET_MIN), high = settings_get(SET_MAX);
    if (high <= low || value <= low)
        return 0;
    if (value >= high)
        return scale;
    return ((uint32_t)(value - low) * scale) / (high - low);
}

/* Smoothed heater power in whole percent. */
static uint8_t power_percent(void) {
    /* Numerator <= 4 * 6400 + 64 * 100 + 2 fits unsigned 16 bits. */
    shown_duty = (4u * shown_duty + DUTY_Q6_SCALE * (realtime_duty() / 10u) + 2u) / 5u;
    return shown_duty >= 99u * DUTY_Q6_SCALE ? 100
                                             : (shown_duty + DUTY_Q6_SCALE / 2) / DUTY_Q6_SCALE;
}

/* The temperature the controller is (or would be) heading for. */
static uint16_t shown_target(void) {
    uint8_t profile = settings_get(SET_PROFILE);
    if (profile_heating())
        return profile_target();
    if (profile_running())
        return PROFILE_COOL_END;
    if (profile)
        return settings_get(SET_P1_PEAK_T + (profile - 1) * PROFILE_PARAMS);
    return settings_get(SET_TARGET);
}

/* ---------- values ---------- */

static uint8_t is_temperature(uint8_t setting) {
    switch (setting) {
    case SET_MAX:
    case SET_MIN:
    case SET_P1_PRE_T:
    case SET_P1_SOAK_T:
    case SET_P1_PEAK_T:
    case SET_P2_PRE_T:
    case SET_P2_SOAK_T:
    case SET_P2_PEAK_T:
        return 1;
    }
    return 0;
}

static uint8_t is_seconds(uint8_t setting) {
    switch (setting) {
    case SET_P1_PRE_S:
    case SET_P1_SOAK_S:
    case SET_P1_PEAK_S:
    case SET_P2_PRE_S:
    case SET_P2_SOAK_S:
    case SET_P2_PEAK_S:
        return 1;
    }
    return 0;
}

/* field[] for a setting value; the fixed glyphs share indices in both fonts. */
static uint8_t put_value(uint8_t len, uint8_t setting, uint16_t value) {
    if (is_temperature(setting))
        return put_degrees(put_number(len, value, 0));
    if (is_seconds(setting))
        return put_glyph(put_number(len, value, 0), UI_G_SECONDS);
    switch (setting) {
    case SET_CAL:
        return put_glyph(put_number(len, value, 1), UI_G_PERCENT);
    case SET_OFFSET:
        if (value > SETTING_OFFSET_ZERO)
            len = put_number(put_glyph(len, UI_G_PLUS), value - SETTING_OFFSET_ZERO, 0);
        else if (value < SETTING_OFFSET_ZERO)
            len = put_number(put_glyph(len, UI_G_MINUS), SETTING_OFFSET_ZERO - value, 0);
        else
            len = put_number(len, 0, 0);
        return put_degrees(len);
    case SET_MODE:
        return put_text(len, value ? TXT_GRAPH : TXT_DIGITS);
    default:
        return put_number(len, value, 0);
    }
}

/* Value column of a menu row in field[], or 0 for none. */
static uint8_t format_row(const __code MenuItem *item) {
    if (!item)
        return 0;
    switch (item->kind) {
    case K_VALUE:
    case K_MODE:
        return put_value(0, item->arg, settings_get(item->arg));
    case K_SUB:
        if (item->arg == LIST_PROFILE && settings_get(SET_PROFILE) <= PROFILE_COUNT)
            return put_text(0, profile_names[settings_get(SET_PROFILE)]);
        return 0;
    default:
        return 0;
    }
}

/* Rows with a numeric value that opens in the edit screen. */
static uint8_t editable(const __code MenuItem *item) {
    return item && item->kind == K_VALUE && item->arg < SET_COUNT;
}

/* Profile whose parameters a row belongs to, or 0. */
static uint8_t row_profile(const __code MenuItem *item) {
    if (!item)
        return 0;
    if (item->kind == K_SUB && item->arg >= LIST_P1)
        return item->arg - LIST_P1 + 1;
    if (item->kind == K_VALUE && item->arg >= SET_P1_PRE_T)
        return (item->arg - SET_P1_PRE_T) / PROFILE_PARAMS + 1;
    return 0;
}

/* ---------- screens ---------- */

static void render_home(void) {
    uint16_t actual = measurements_temperature(), target = shown_target();
    uint16_t centivolts = measurements_voltage_centivolts(), seconds;
    uint8_t len, power = power_percent(), x, state, profile = settings_get(SET_PROFILE);

    /* Left: thermometer or the profile number, then the plate temperature. */
    if (profile && profile <= PROFILE_COUNT)
        draw_circled(0, 6, profile, 0);
    else
        draw_icon(0, 2, UI_ICON_THERMO_W, UI_ICON_THERMO_H, ui_icon_thermo, 0);
    draw_big_number(48, 0, actual);
    draw_text(49, 1, TXT_S_DEGC, 0);
    OLED_FillRect(61, 0, 1, 21, 1);

    /* Right: target, then the heating state. */
    draw_icon(64, 0, UI_ICON_TARGET_W, UI_ICON_TARGET_H, ui_icon_target, 0);
    x = draw_text(72, 0, TXT_S_TARGET, 0);
    len = put_degrees(put_number(0, target, 0));
    draw_field(x + 3, 0, len, 1, 0);
    if (profile_stage() != PROFILE_IDLE && profile_stage() < sizeof stage_text) {
        state = stage_text[profile_stage()];
        if (profile_heating())
            draw_icon(64, 11, UI_ICON_FLAME_W, UI_ICON_FLAME_H, ui_icon_flame, 0);
        else if (profile_running())
            draw_icon(64, 11, UI_ICON_WAVES_W, UI_ICON_WAVES_H, ui_icon_waves, 0);
        else
            draw_icon(64, 12, UI_ICON_CHECK_W, UI_ICON_CHECK_H, ui_icon_check, 0);
    } else if (!realtime_enabled()) {
        state = TXT_OFF;
        draw_icon(64, 11, UI_ICON_POWER_W, UI_ICON_POWER_H, ui_icon_power, 0);
    } else {
        state = (int16_t)target - (int16_t)actual > 5 ? TXT_HEAT : TXT_HOLD;
        if (state == TXT_HEAT)
            draw_icon(64, 11, UI_ICON_FLAME_W, UI_ICON_FLAME_H, ui_icon_flame, 0);
        else
            draw_icon(64, 11, UI_ICON_WAVES_W, UI_ICON_WAVES_H, ui_icon_waves, 0);
    }
    if (state == TXT_OFF) {
        draw_text(76, 10, TXT_OFF, 0);
    } else {
        draw_pill(74, 9, text_width(state) + 6, 12);
        draw_text(77, 10, state, 1);
    }

    /* Bottom: supply voltage or profile time, heater power bar and percent. */
    OLED_FillRect(0, 22, OLED_WIDTH, 1, 1);
    if (profile_stage() != PROFILE_IDLE) {
        seconds = profile_seconds();
        len = put_glyph(put_number(0, seconds / 60, 0), UI_G_COLON);
        len = put_two_digits(len, seconds % 60);
        draw_field(0, 24, len, 1, 0);
    } else {
        len = put_number(0, (centivolts + 5u) / 10u, 1);
        x = draw_field(0, 24, len, 1, 0);
        draw_text(x, 24, TXT_S_VOLT, 0);
    }
    if (centivolts < LOW_SUPPLY_CENTIVOLTS) {
        if (blink)
            draw_text(31 + (74 - text_width(TXT_S_LOWV)) / 2, 24, TXT_S_LOWV, 0);
    } else {
        draw_frame(31, 24, 74, 8);
        if (power)
            OLED_FillRect(33, 26, (uint16_t)power * 70 / 100 ? (uint16_t)power * 70 / 100 : 1, 4,
                          1);
    }
    len = put_glyph(put_number(0, power, 0), UI_G_PERCENT);
    draw_field_right(OLED_WIDTH, 24, len, 1, 0);
}

static void render_graph(void) {
    uint8_t n, len;
    uint16_t actual = measurements_temperature(), target = shown_target();
    len = put_glyph(put_number(0, actual, 0), UI_G_DEGREE);
    draw_field_right(24, 0, len, 0, 0);
    len = put_glyph(put_number(0, target, 0), UI_G_DEGREE);
    draw_field_right(24, 11, len, 0, !realtime_enabled());
    len = put_glyph(put_number(0, power_percent(), 0), UI_G_PERCENT);
    draw_field_right(24, 22, len, 0, 0);
    OLED_FillRect(26, 0, 1, 32, 1);
    OLED_FillRect(26, 31, 102, 1, 1);
    for (n = 28; n < OLED_WIDTH; n += 3)
        OLED_DrawPixel(n, 30 - normalized(target, 29), 1);
    if (graph_min != settings_get(SET_MIN) || graph_max != settings_get(SET_MAX)) {
        for (n = 0; n < 101; ++n)
            history[n] = 0;
        graph_min = settings_get(SET_MIN);
        graph_max = settings_get(SET_MAX);
    }
    if (graph_due) {
        for (n = 0; n < 100; ++n)
            history[n] = history[n + 1];
        history[100] = normalized(actual, 29);
        graph_due = 0;
    }
    for (n = 0; n < 101; ++n)
        OLED_DrawPixel(27 + n, 30 - history[n], 1);
}

static void render_menu(void) {
    uint8_t row, index, y, len, selected, thumb, count, x;
    const __code MenuItem *item;
    if (list >= LIST_COUNT)
        return;
    count = lists[list].count;
    for (row = 0; row < ROWS; ++row) {
        index = top + row;
        if (index >= count)
            break;
        item = &lists[list].items[index];
        y = row * ROW_PITCH;
        selected = index == selection;
        if (selected) {
            draw_pill(0, y, LIST_RIGHT + 1, UI_TEXT_H);
            draw_icon(2, y + 1, UI_ICON_CURSOR_W, UI_ICON_CURSOR_H, ui_icon_cursor, 1);
        }
        x = 9;
        if (item->kind == K_SELECT) {
            draw_circled(x, y, item->arg, selected);
            x += UI_ICON_CIRCLE1_W + 3;
        }
        x = draw_text(x, y, item->text, selected);
        if (item->kind == K_SUB && item->arg >= LIST_P1)
            draw_circled(x + 3, y, row_profile(item), selected);
        if (item->kind == K_BACK)
            draw_icon(LIST_RIGHT - 9, y + 1, UI_ICON_ENTER_W, UI_ICON_ENTER_H, ui_icon_enter,
                      selected);
        if (item->kind == K_SELECT && item->arg == settings_get(SET_PROFILE))
            draw_icon(LIST_RIGHT - 9, y + 1, UI_ICON_CHECK_W, UI_ICON_CHECK_H, ui_icon_check,
                      selected);
        len = format_row(item);
        if (len)
            draw_field_right(LIST_RIGHT - 1, y, len, 0, selected);
    }
    /* Scroll bar: track and a thumb sized to the visible share. */
    draw_frame(122, 0, 6, 32);
    thumb = count > ROWS ? 28 * ROWS / count : 28;
    OLED_FillRect(124, 2 + (count > ROWS ? (uint16_t)top * (28 - thumb) / (count - ROWS) : 0), 2,
                  thumb, 1);
    if (toast) {
        OLED_FillRect(20, 8, 88, 16, 0);
        draw_pill(22, 10, 84, 12);
        draw_text(22 + (84 - text_width(TXT_SAVED)) / 2, 11, TXT_SAVED, 1);
    }
}

static void render_edit(void) {
    const __code MenuItem *item = current_item();
    uint8_t len, w, x, n, setting = item->arg, title = item->text, profile = row_profile(item);
    uint16_t low, high;

    if (setting == SET_CAL)
        title = TXT_CAL_TITLE;
    w = text_width(title) + (profile ? UI_ICON_CIRCLE1_W + 3 : 0);
    x = draw_text((OLED_WIDTH - w) / 2, 0, title, 0);
    if (profile)
        draw_circled(x + 3, 0, profile, 0);
    /* - and + keys, as on the case. */
    draw_frame(1, 10, 13, 12);
    OLED_FillRect(4, 15, 7, 1, 1);
    draw_frame(114, 10, 13, 12);
    OLED_FillRect(117, 15, 7, 1, 1);
    OLED_FillRect(120, 12, 1, 7, 1);
    /* The value being edited, inverted between arrows. */
    len = put_value(0, setting, settings_get(setting));
    w = len * UI_TEXT_W + 6;
    x = (OLED_WIDTH - w) / 2;
    draw_icon(x - 6, 12, UI_ICON_LEFT_W, UI_ICON_LEFT_H, ui_icon_left, 0);
    draw_pill(x, 10, w, 12);
    draw_field(x + 3, 11, len, 0, 1);
    draw_icon(x + w + 2, 12, UI_ICON_CURSOR_W, UI_ICON_CURSOR_H, ui_icon_cursor, 0);
    /* Dotted rule and the allowed range. */
    for (n = 16; n < 112; n += 2)
        OLED_DrawPixel(n, 23, 1);
    settings_limits(setting, &low, &high);
    len = put_text(0, TXT_S_RANGE);
    len = put_glyph(len, UI_G_SPACE);
    len = put_value(len, setting, low);
    len = put_glyph(len, UI_G_SPACE);
    len = put_glyph(len, UI_G_ELLIPSIS);
    len = put_glyph(len, UI_G_SPACE);
    len = put_value(len, setting, high);
    draw_field((OLED_WIDTH - len * UI_SMALL_W) / 2, 24, len, 1, 0);
}

/* ---------- input ---------- */

static void step_value(uint8_t setting, uint8_t events) {
    uint8_t n, step = events & BUTTON_EVENT_FAST ? 10 : 1;
    for (n = 0; n < step; ++n) {
        if (events & BUTTON_PLUS)
            settings_edit(setting, 1);
        if (events & BUTTON_MINUS)
            settings_edit(setting, -1);
    }
}

static void select_item(uint8_t index) {
    selection = index;
    if (selection < top)
        top = selection;
    if (selection >= top + ROWS)
        top = selection - (ROWS - 1);
}

static void open_list(uint8_t next, uint8_t index) {
    list = next;
    top = 0;
    select_item(index);
}

static void stop_profile(void) {
    if (profile_stage() != PROFILE_IDLE) {
        profile_stop();
        realtime_enable(0);
    }
}

static void input_home(uint8_t events) {
    uint8_t profile = settings_get(SET_PROFILE);
    if (!profile)
        step_value(SET_TARGET, events);
    if (events & BUTTON_EVENT_BOTH_HOLD) {
        screen = MENU;
        open_list(LIST_MAIN, 0);
        toast = 0;
    } else if (events & BUTTON_EVENT_BOTH_TAP) {
        if (!profile) {
            realtime_enable(!realtime_enabled());
        } else if (profile_running()) {
            stop_profile();
        } else {
            profile_start(profile, measurements_temperature());
            realtime_enable(1);
        }
    }
}

static void input_menu(uint8_t events) {
    const __code MenuItem *item;
    uint8_t count;
    if (events & BUTTON_EVENT_BOTH_HOLD || list >= LIST_COUNT) {
        screen = HOME;
        return;
    }
    count = lists[list].count;
    if (events & BUTTON_PLUS)
        select_item(selection >= count - 1 ? 0 : selection + 1);
    if (events & BUTTON_MINUS)
        select_item(selection && selection < count ? selection - 1 : count - 1);
    if (!(events & BUTTON_EVENT_BOTH_TAP) || !(item = current_item()))
        return;
    switch (item->kind) {
    case K_BACK:
        if (list == LIST_MAIN)
            screen = HOME;
        else
            open_list(lists[list].parent, lists[list].parent_item);
        break;
    case K_SUB:
        if (item->arg < LIST_COUNT)
            open_list(item->arg, 0);
        break;
    case K_MODE:
        settings_edit(item->arg, settings_get(item->arg) ? -1 : 1);
        break;
    case K_SELECT:
        if (item->arg != settings_get(SET_PROFILE)) {
            stop_profile();
            settings_set(SET_PROFILE, item->arg);
        }
        break;
    case K_VALUE:
        if (editable(item)) {
            edit_backup = settings_get(item->arg);
            toast = 0;
            screen = EDIT;
        }
        break;
    }
}

static void input_edit(uint8_t events) {
    const __code MenuItem *item = current_item();
    uint8_t setting;
    if (!editable(item)) {
        screen = MENU;
        return;
    }
    setting = item->arg;
    if (events & BUTTON_EVENT_BOTH_HOLD) {
        settings_set(setting, edit_backup); /* cancel */
        screen = MENU;
        return;
    }
    if (events & BUTTON_EVENT_BOTH_TAP) {
        if (settings_get(setting) != edit_backup)
            toast = 2;
        screen = MENU;
        return;
    }
    step_value(setting, events);
}

void ui_input(uint8_t events) {
    switch (screen) {
    case HOME:
        input_home(events);
        break;
    case MENU:
        input_menu(events);
        break;
    case EDIT:
        input_edit(events);
        break;
    }
}

void ui_render(uint8_t graph_tick) {
    if (graph_tick) {
        graph_due = 1;
        blink = !blink;
        if (toast)
            --toast;
    }
    OLED_display_clear();
    if (screen == HOME) {
        if (settings_get(SET_MODE) == 0)
            render_home();
        else
            render_graph();
    } else if (screen == EDIT && editable(current_item())) {
        render_edit();
    } else {
        render_menu();
    }
    OLED_display();
}

void ui_fault(uint8_t reason) {
    OLED_display_clear();
    draw_pill(0, 0, OLED_WIDTH, 12);
    draw_icon(3, 1, UI_ICON_WARNING_W, UI_ICON_WARNING_H, ui_icon_warning, 1);
    draw_text(17, 1, reason == REALTIME_FAULT_HEATING ? TXT_FAULT_HEAT : TXT_FAULT_SENSOR, 1);
    draw_icon(2, 14, UI_ICON_PROBE_W, UI_ICON_PROBE_H, ui_icon_probe, 0);
    OLED_FillRect(27, 14, 1, 18, 1);
    if (reason == REALTIME_FAULT_HEATING) {
        draw_text(31, 15, TXT_S_NO_RISE, 0);
        draw_text(31, 24, TXT_S_POWER_OFF, 0);
    } else {
        draw_text(31, 15, TXT_S_POWER_OFF, 0);
        draw_text(31, 24, TXT_S_CHECK, 0);
    }
    OLED_display();
}
