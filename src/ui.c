#include "oled.h"
#include "ui_font.h"
#include "ui.h"
#include "settings.h"
#include "measurements.h"
#include "buttons.h"
#include "realtime.h"

/* Ukrainian UI for the 128x32 SSD1306.
 *
 * Buttons (seen from the USB-C side): the right one is "+" (code LEFT,
 * P3.2), the left one is "-" (code RIGHT, P3.3). Holding a button repeats
 * 5 times a second and switches to steps of 10 after two seconds.
 *
 * Home: +/- change the target (saved automatically on release), both short
 * toggles heating, both held for a second opens the menu.
 * Menu: - moves up, + moves down, both short opens the value (or switches
 * the display / exits), both held returns home. Heating keeps running.
 * Edit: +/- change the value; both short saves it, both held restores the
 * previous value. Nothing is written to EEPROM while a value is open. */

enum { HOME, MENU, EDIT };
enum {
    ITEM_KP,
    ITEM_KI,
    ITEM_KD,
    ITEM_MAX,
    ITEM_MIN,
    ITEM_CAL,
    ITEM_OFFSET,
    ITEM_MODE,
    ITEM_EXIT,
    ITEM_COUNT
};
#define NO_SETTING 0xFF
#define ROWS 3
#define ROW_PITCH 11
#define LIST_RIGHT 120 /* menu rows end here, the scroll bar sits to the right */
#define LOW_SUPPLY_CENTIVOLTS 1500
#define BUTTON_PLUS (BUTTON_EVENT_LEFT_RELEASE | BUTTON_EVENT_LEFT_REPEAT)
#define BUTTON_MINUS (BUTTON_EVENT_RIGHT_RELEASE | BUTTON_EVENT_RIGHT_REPEAT)

static const __code uint8_t item_text[ITEM_COUNT] = {
    TXT_KP, TXT_KI, TXT_KD, TXT_MAX, TXT_MIN, TXT_CAL, TXT_OFFSET, TXT_MODE, TXT_EXIT};
static const __code uint8_t item_setting[ITEM_COUNT] = {
    SET_KP, SET_KI, SET_KD, SET_MAX, SET_MIN, SET_CAL, SET_OFFSET, SET_MODE, NO_SETTING};

static uint8_t screen;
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

static void draw_text_centered(uint8_t y, uint8_t id) {
    draw_text((OLED_WIDTH - text_width(id)) / 2, y, id, 0);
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

/* ---------- values ---------- */

/* field[] for a setting value; the fixed glyphs share indices in both fonts. */
static uint8_t put_value(uint8_t len, uint8_t item, uint16_t value) {
    switch (item) {
    case ITEM_MAX:
    case ITEM_MIN:
        return put_degrees(put_number(len, value, 0));
    case ITEM_CAL:
        return put_glyph(put_number(len, value, 1), UI_G_PERCENT);
    case ITEM_OFFSET:
        if (value > SETTING_OFFSET_ZERO)
            len = put_number(put_glyph(len, UI_G_PLUS), value - SETTING_OFFSET_ZERO, 0);
        else if (value < SETTING_OFFSET_ZERO)
            len = put_number(put_glyph(len, UI_G_MINUS), SETTING_OFFSET_ZERO - value, 0);
        else
            len = put_number(len, 0, 0);
        return put_degrees(len);
    case ITEM_MODE:
        return put_text(len, value ? TXT_GRAPH : TXT_DIGITS);
    default:
        return put_number(len, value, 0);
    }
}

/* Rows with a numeric value that opens in the edit screen. */
static uint8_t editable(uint8_t item) {
    return item < ITEM_COUNT && item != ITEM_MODE && item_setting[item] != NO_SETTING;
}

static uint8_t format_item(uint8_t item) {
    if (item >= ITEM_COUNT || item_setting[item] == NO_SETTING)
        return 0;
    return put_value(0, item, settings_get(item_setting[item]));
}

/* ---------- screens ---------- */

static void render_home(void) {
    uint16_t actual = measurements_temperature(), target = settings_get(SET_TARGET);
    uint16_t centivolts = measurements_voltage_centivolts();
    uint8_t len, power = power_percent(), x;

    /* Left: thermometer and the plate temperature. */
    draw_icon(0, 2, UI_ICON_THERMO_W, UI_ICON_THERMO_H, ui_icon_thermo, 0);
    draw_big_number(48, 0, actual);
    draw_text(49, 1, TXT_S_DEGC, 0);
    OLED_FillRect(61, 0, 1, 21, 1);

    /* Right: target, then the heating state. */
    draw_icon(64, 0, UI_ICON_TARGET_W, UI_ICON_TARGET_H, ui_icon_target, 0);
    x = draw_text(72, 0, TXT_S_TARGET, 0);
    len = put_degrees(put_number(0, target, 0));
    draw_field(x + 3, 0, len, 1, 0);
    if (!realtime_enabled()) {
        draw_icon(64, 11, UI_ICON_POWER_W, UI_ICON_POWER_H, ui_icon_power, 0);
        draw_text(76, 10, TXT_OFF, 0);
    } else {
        uint8_t state = (int16_t)target - (int16_t)actual > 5 ? TXT_HEAT : TXT_HOLD;
        if (state == TXT_HEAT)
            draw_icon(64, 11, UI_ICON_FLAME_W, UI_ICON_FLAME_H, ui_icon_flame, 0);
        else
            draw_icon(64, 11, UI_ICON_WAVES_W, UI_ICON_WAVES_H, ui_icon_waves, 0);
        draw_pill(75, 9, text_width(state) + 6, 12);
        draw_text(78, 10, state, 1);
    }

    /* Bottom: supply voltage, heater power bar and percent. */
    OLED_FillRect(0, 22, OLED_WIDTH, 1, 1);
    len = put_number(0, (centivolts + 5u) / 10u, 1);
    x = draw_field(0, 24, len, 1, 0);
    draw_text(x, 24, TXT_S_VOLT, 0);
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
    uint16_t actual = measurements_temperature(), target = settings_get(SET_TARGET);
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
    uint8_t row, item, y, len, selected, thumb;
    for (row = 0; row < ROWS; ++row) {
        item = top + row;
        if (item >= ITEM_COUNT)
            break;
        y = row * ROW_PITCH;
        selected = item == selection;
        if (selected) {
            draw_pill(0, y, LIST_RIGHT + 1, UI_TEXT_H);
            draw_icon(2, y + 1, UI_ICON_CURSOR_W, UI_ICON_CURSOR_H, ui_icon_cursor, 1);
        }
        draw_text(9, y, item_text[item], selected);
        if (item == ITEM_EXIT)
            draw_icon(LIST_RIGHT - 9, y + 1, UI_ICON_ENTER_W, UI_ICON_ENTER_H, ui_icon_enter,
                      selected);
        len = format_item(item);
        if (len)
            draw_field_right(LIST_RIGHT - 1, y, len, 0, selected);
    }
    /* Scroll bar: track and a thumb sized to the visible share. */
    draw_frame(122, 0, 6, 32);
    thumb = 28 * ROWS / ITEM_COUNT;
    OLED_FillRect(124, 2 + (uint16_t)top * (28 - thumb) / (ITEM_COUNT - ROWS), 2, thumb, 1);
    if (toast) {
        OLED_FillRect(20, 8, 88, 16, 0);
        draw_pill(22, 10, 84, 12);
        draw_text(22 + (84 - text_width(TXT_SAVED)) / 2, 11, TXT_SAVED, 1);
    }
}

static void render_edit(void) {
    uint8_t len, w, x, n, setting = item_setting[selection];
    uint16_t low, high;

    draw_text_centered(0, selection == ITEM_CAL ? TXT_CAL_TITLE : item_text[selection]);
    /* - and + keys, as on the case. */
    draw_frame(1, 10, 13, 12);
    OLED_FillRect(4, 15, 7, 1, 1);
    draw_frame(114, 10, 13, 12);
    OLED_FillRect(117, 15, 7, 1, 1);
    OLED_FillRect(120, 12, 1, 7, 1);
    /* The value being edited, inverted between arrows. */
    len = format_item(selection);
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
    len = put_value(len, selection, low);
    len = put_glyph(len, UI_G_SPACE);
    len = put_glyph(len, UI_G_ELLIPSIS);
    len = put_glyph(len, UI_G_SPACE);
    len = put_value(len, selection, high);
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

static void select_item(uint8_t item) {
    selection = item;
    if (selection < top)
        top = selection;
    if (selection >= top + ROWS)
        top = selection - (ROWS - 1);
}

static void input_home(uint8_t events) {
    step_value(SET_TARGET, events);
    if (events & BUTTON_EVENT_BOTH_HOLD) {
        screen = MENU;
        top = 0;
        select_item(ITEM_KP);
        toast = 0;
    } else if (events & BUTTON_EVENT_BOTH_TAP)
        realtime_enable(!realtime_enabled());
}

static void input_menu(uint8_t events) {
    if (events & BUTTON_EVENT_BOTH_HOLD) {
        screen = HOME;
        return;
    }
    if (events & BUTTON_PLUS)
        select_item(selection >= ITEM_COUNT - 1 ? 0 : selection + 1);
    if (events & BUTTON_MINUS)
        select_item(selection && selection < ITEM_COUNT ? selection - 1 : ITEM_COUNT - 1);
    if (events & BUTTON_EVENT_BOTH_TAP) {
        if (selection == ITEM_EXIT)
            screen = HOME;
        else if (selection == ITEM_MODE)
            settings_edit(SET_MODE, settings_get(SET_MODE) ? -1 : 1);
        else if (editable(selection)) {
            edit_backup = settings_get(item_setting[selection]);
            toast = 0;
            screen = EDIT;
        }
    }
}

static void input_edit(uint8_t events) {
    uint8_t setting;
    if (!editable(selection)) {
        screen = MENU;
        return;
    }
    setting = item_setting[selection];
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
    } else if (screen == EDIT && editable(selection)) {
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
