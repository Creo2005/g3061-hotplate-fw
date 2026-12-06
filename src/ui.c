#include "oled.h"
#include "ui_font.h"
#include "ui.h"
#include "settings.h"
#include "measurements.h"
#include "buttons.h"
#include "realtime.h"

/* Ukrainian list-style UI for the 128x32 OLED.
 *
 * Home: large plate temperature on the left; target, state, supply voltage
 * and heater power on the right. LEFT/RIGHT change the target, a short
 * press of both toggles heating, holding both opens the menu.
 *
 * Menu: three 10 px rows with the selected row inverted. LEFT moves down,
 * RIGHT moves up, both pressed opens the value for editing (or acts on
 * Display/Exit). While editing, LEFT/RIGHT change the value and both pressed
 * returns to the list. Holding both always returns home. Settings are saved
 * by main once all buttons are released. */

enum { HOME, MENU, EDIT };
enum { ITEM_KP, ITEM_KI, ITEM_KD, ITEM_MAX, ITEM_MIN, ITEM_CAL, ITEM_MODE, ITEM_EXIT, ITEM_COUNT };
#define NO_SETTING 0xFF
#define ROWS 3
#define ROW_PITCH 11

static const __code uint8_t item_text[ITEM_COUNT] = {TXT_KP,  TXT_KI,  TXT_KD,   TXT_MAX,
                                                     TXT_MIN, TXT_CAL, TXT_MODE, TXT_EXIT};
static const __code uint8_t item_setting[ITEM_COUNT] = {SET_KP,  SET_KI,  SET_KD,   SET_MAX,
                                                        SET_MIN, SET_CAL, SET_MODE, NO_SETTING};

static uint8_t screen;
static uint8_t selection;
static uint8_t top;
/* Native normalized 0..30 coordinates save 101 bytes versus uint16_t temperatures.
 * Clear history when limits change, so old and new scales never mix. */
static uint8_t history[101];
static uint16_t graph_min, graph_max;
#define DUTY_Q6_SCALE 64u
static uint16_t shown_duty; /* Q6 percent, 0..6400. */
static __BIT graph_due = 1;
/* Glyph indices of one formatted value, most significant first. */
static uint8_t field[8];

uint8_t ui_home(void) {
    return screen == HOME;
}

/* ---------- drawing primitives ---------- */

static uint8_t draw_glyph(uint8_t x, uint8_t y, uint8_t glyph, uint8_t inverted) {
    OLED_DrawBitmap(x, y, UI_FONT_W, UI_FONT_H, ui_glyphs[glyph], inverted);
    return x + UI_FONT_W;
}

static uint8_t text_length(uint8_t id) {
    const __code uint8_t *s = &ui_text_data[ui_text_offset[id]];
    uint8_t n = 0;
    while (s[n] != UI_END)
        ++n;
    return n;
}

static uint8_t draw_text(uint8_t x, uint8_t y, uint8_t id, uint8_t inverted) {
    const __code uint8_t *s = &ui_text_data[ui_text_offset[id]];
    while (*s != UI_END)
        x = draw_glyph(x, y, *s++, inverted);
    return x;
}

/* Fill field[] with value, at least decimals + 1 digits, a dot before the
 * last `decimals` digits, then the optional suffix glyph. Returns length. */
static uint8_t format_number(uint16_t value, uint8_t decimals, uint8_t suffix) {
    uint8_t digits[5], n = 0, len = 0;
    do {
        digits[n++] = value % 10;
        value /= 10;
    } while (value || n <= decimals);
    while (n) {
        if (n == decimals)
            field[len++] = UI_G_DOT;
        field[len++] = digits[--n];
    }
    if (suffix != UI_END)
        field[len++] = suffix;
    return len;
}

static uint8_t format_text(uint8_t id) {
    const __code uint8_t *s = &ui_text_data[ui_text_offset[id]];
    uint8_t len = 0;
    while (*s != UI_END && len < sizeof field)
        field[len++] = *s++;
    return len;
}

/* Draw field[0..len) so that it ends at x_end. Returns its start x. */
static uint8_t draw_field_right(uint8_t x_end, uint8_t y, uint8_t len, uint8_t inverted) {
    uint8_t n, x = x_end - len * UI_FONT_W;
    for (n = 0; n < len; ++n)
        draw_glyph(x + n * UI_FONT_W, y, field[n], inverted);
    return x;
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

static uint8_t state_text(uint16_t target, uint16_t actual) {
    if (!realtime_enabled())
        return TXT_OFF;
    return (int16_t)target - (int16_t)actual > 5 ? TXT_HEAT : TXT_HOLD;
}

/* ---------- screens ---------- */

static void render_home(void) {
    uint16_t actual = measurements_temperature(), target = settings_get(SET_TARGET);
    uint8_t len, power = power_percent(), state = state_text(target, actual), x;

    /* Plate temperature, right-aligned in the left panel. */
    draw_big_number(3 * UI_BIG_W, 0, actual);
    draw_glyph(3 * UI_BIG_W + 1, 0, UI_G_DEGREE, 0);
    /* Heater power bar under the digits. */
    OLED_FillRect(0, 26, 52, 1, 1);
    OLED_FillRect(0, 31, 52, 1, 1);
    OLED_FillRect(0, 26, 1, 6, 1);
    OLED_FillRect(51, 26, 1, 6, 1);
    if (power >= 2)
        OLED_FillRect(1, 27, (uint16_t)power * 50 / 100, 4, 1);

    /* Right panel: target, state, supply and power. */
    draw_text(60, 0, TXT_TARGET, 0);
    len = format_number(target, 0, UI_G_DEGREE);
    draw_field_right(128, 0, len, 0);

    if (state == TXT_HEAT) {
        OLED_FillRect(60, 11, 68, 10, 1);
        x = 60 + (68 - text_length(state) * UI_FONT_W) / 2;
        draw_text(x, 11, state, 1);
    } else {
        draw_text(60 + (68 - text_length(state) * UI_FONT_W) / 2, 11, state, 0);
    }

    len = format_number((measurements_voltage_centivolts() + 5u) / 10u, 1, UI_END);
    x = draw_field_right(60 + len * UI_FONT_W, 22, len, 0);
    draw_text(x + len * UI_FONT_W, 22, TXT_VOLT, 0);
    len = format_number(power, 0, UI_G_PERCENT);
    draw_field_right(128, 22, len, 0);
}

static void render_graph(void) {
    uint8_t n, len;
    uint16_t actual = measurements_temperature(), target = settings_get(SET_TARGET);
    len = format_number(actual, 0, UI_END);
    draw_field_right(24, 0, len, 0);
    len = format_number(target, 0, UI_END);
    draw_field_right(24, 11, len, !realtime_enabled());
    len = format_number(power_percent(), 0, UI_G_PERCENT);
    draw_field_right(24, 22, len, 0);
    OLED_DrawLine(26, 0, 26, 31, 1);
    for (n = 27; n < 128; ++n)
        if ((n + 1) % 4 == 0)
            OLED_DrawPixel(n, 31 - normalized(target, 30), 1);
    if (graph_min != settings_get(SET_MIN) || graph_max != settings_get(SET_MAX)) {
        for (n = 0; n < 101; ++n)
            history[n] = 0;
        graph_min = settings_get(SET_MIN);
        graph_max = settings_get(SET_MAX);
    }
    if (graph_due) {
        for (n = 0; n < 100; ++n)
            history[n] = history[n + 1];
        history[100] = normalized(actual, 30);
        graph_due = 0;
    }
    for (n = 0; n < 101; ++n)
        OLED_DrawPixel(27 + n, 31 - history[n], 1);
}

/* Value column of one menu row, or 0 for none. */
static uint8_t format_item(uint8_t item) {
    uint8_t setting = item_setting[item];
    uint16_t value;
    if (setting == NO_SETTING)
        return 0;
    value = settings_get(setting);
    switch (item) {
    case ITEM_MAX:
    case ITEM_MIN:
        return format_number(value, 0, UI_G_DEGREE);
    case ITEM_CAL:
        return format_number(value, 1, UI_G_PERCENT);
    case ITEM_MODE:
        return format_text(value ? TXT_GRAPH : TXT_DIGITS);
    default:
        return format_number(value, 0, UI_END);
    }
}

static void render_menu(void) {
    uint8_t row, item, y, len, selected, editing;
    for (row = 0; row < ROWS; ++row) {
        item = top + row;
        if (item >= ITEM_COUNT)
            break;
        y = row * ROW_PITCH;
        selected = item == selection;
        editing = selected && screen == EDIT;
        if (selected && !editing)
            OLED_FillRect(0, y, OLED_WIDTH, UI_FONT_H, 1);
        draw_text(2, y, item_text[item], selected && !editing);
        len = format_item(item);
        if (!len)
            continue;
        if (editing) {
            /* Inverted value with a one-pixel frame marks the field being edited. */
            OLED_FillRect(OLED_WIDTH - 3 - len * UI_FONT_W, y, len * UI_FONT_W + 3, UI_FONT_H, 1);
            draw_field_right(OLED_WIDTH - 1, y, len, 1);
        } else {
            draw_field_right(OLED_WIDTH - 1, y, len, selected);
        }
    }
    /* Scroll position on the right edge when the list continues. */
    if (top > 0)
        OLED_DrawPixel(OLED_WIDTH - 1, 0, !(selection == top && screen != EDIT));
    if (top + ROWS < ITEM_COUNT)
        OLED_DrawPixel(OLED_WIDTH - 1, OLED_HEIGHT - 1, 1);
}

/* ---------- input ---------- */

static void edit_value(uint8_t setting, uint8_t events) {
    if (events & (BUTTON_EVENT_LEFT_RELEASE | BUTTON_STATE_LEFT_HELD))
        settings_edit(setting, 1);
    if (events & (BUTTON_EVENT_RIGHT_RELEASE | BUTTON_STATE_RIGHT_HELD))
        settings_edit(setting, -1);
}

static void go_home(void) {
    screen = HOME;
    realtime_enable(0);
}

static void select_item(uint8_t item) {
    selection = item;
    if (selection < top)
        top = selection;
    if (selection >= top + ROWS)
        top = selection - (ROWS - 1);
}

static void input_home(uint8_t events) {
    edit_value(SET_TARGET, events);
    if (events & BUTTON_EVENT_BOTH_HOLD) {
        screen = MENU;
        top = 0;
        select_item(ITEM_KP);
        realtime_enable(0);
    } else if (events & BUTTON_EVENT_BOTH_TAP)
        realtime_enable(!realtime_enabled());
}

static void input_menu(uint8_t events) {
    if (events & BUTTON_EVENT_BOTH_HOLD) {
        go_home();
        return;
    }
    if (events & BUTTON_EVENT_LEFT_RELEASE)
        select_item(selection == ITEM_COUNT - 1 ? 0 : selection + 1);
    if (events & BUTTON_EVENT_RIGHT_RELEASE)
        select_item(selection ? selection - 1 : ITEM_COUNT - 1);
    if (events & BUTTON_EVENT_BOTH_TAP) {
        if (selection == ITEM_EXIT)
            go_home();
        else if (selection == ITEM_MODE)
            settings_edit(SET_MODE, settings_get(SET_MODE) ? -1 : 1);
        else if (selection < ITEM_COUNT)
            screen = EDIT;
    }
}

static void input_edit(uint8_t events) {
    if (events & BUTTON_EVENT_BOTH_HOLD) {
        go_home();
        return;
    }
    if (selection < ITEM_COUNT && item_setting[selection] != NO_SETTING)
        edit_value(item_setting[selection], events);
    if (events & BUTTON_EVENT_BOTH_TAP)
        screen = MENU;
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
    if (graph_tick)
        graph_due = 1;
    OLED_display_clear();
    if (screen == HOME) {
        if (settings_get(SET_MODE) == 0)
            render_home();
        else
            render_graph();
    } else {
        render_menu();
    }
    OLED_display();
}

static void draw_centered(uint8_t y, uint8_t id) {
    draw_text((OLED_WIDTH - text_length(id) * UI_FONT_W) / 2, y, id, 0);
}

void ui_fault(void) {
    OLED_display_clear();
    draw_centered(4, TXT_FAULT1);
    draw_centered(18, TXT_FAULT2);
    OLED_display();
}
