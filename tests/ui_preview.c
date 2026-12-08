/* Host preview of the real UI code: renders screens into PBM files.
 * make preview  ->  PBM frames in build/preview (tools/preview_png.py makes PNGs). */
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define BOARD_H
#define CONFIG_H
#define __BIT _Bool
#define __code
#define __xdata
#define ___FW_SYS_H___
static uint8_t reset_pin;
#define OLED_RES reset_pin
#define OLED_RES_PIN 8
#define GPIO_Mode_Output_PP 1
#define GPIO_P2_SetMode(pins, mode)
void SYS_Delay(uint16_t t) {
    (void)t;
}
void i2c_init(void) {}
void i2c_start(void) {}
void i2c_stop(void) {}
void i2c_write_byte(uint8_t dat) {
    (void)dat;
}
void i2c_clock_ack(void) {}

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-value"
#pragma GCC diagnostic ignored "-Wunused-function"
#include "../src/oled.c"
#pragma GCC diagnostic pop

/* Settings from the real module, EEPROM simulated as erased. */
static uint8_t eeprom[0xa00];
void EEPROM_read_n(uint16_t a, uint8_t *b, uint16_t n) {
    memcpy(b, eeprom + a, n);
}
void EEPROM_write_n(uint16_t a, uint8_t *b, uint16_t n) {
    memcpy(eeprom + a, b, n);
}
void EEPROM_SectorErase(uint16_t a) {
    memset(eeprom + a, 0xff, 512);
}
#include "../src/settings.c"

static uint16_t temperature = 187, centivolts = 2004, duty = 640;
static uint8_t enabled = 1;
uint16_t measurements_temperature(void) {
    return temperature;
}
uint16_t measurements_voltage_centivolts(void) {
    return centivolts;
}
uint8_t realtime_enabled(void) {
    return enabled;
}
void realtime_enable(uint8_t v) {
    enabled = v;
}
uint16_t realtime_duty(void) {
    return duty;
}
#include "../src/profile.c"
#include "../src/ui.c"

static void save(const char *name) {
    char path[128];
    FILE *f;
    unsigned x, y;
    snprintf(path, sizeof path, "build/preview/%s.pbm", name);
    f = fopen(path, "w");
    if (!f) {
        perror(path);
        return;
    }
    fprintf(f, "P1\n%d %d\n", OLED_WIDTH, OLED_HEIGHT);
    for (y = 0; y < OLED_HEIGHT; ++y) {
        for (x = 0; x < OLED_WIDTH; ++x)
            fputs(oled_buffer[(y / 8) * OLED_WIDTH + x] >> (y % 8) & 1 ? "1 " : "0 ", f);
        fputc('\n', f);
    }
    fclose(f);
}

static void frame(const char *name) {
    unsigned n;
    for (n = 0; n < 40; ++n) /* settle the smoothed power readout */
        ui_render(0);
    save(name);
}

static void run_profile_until(uint8_t stage, uint16_t temp) {
    unsigned n;
    for (n = 0; n < 2000 && profile_stage() != stage; ++n)
        profile_tick(temp);
}

int main(void) {
    unsigned n;
    memset(eeprom, 0xff, sizeof eeprom);
    settings_load();
    values[SET_TARGET] = 220;

    enabled = 1;
    temperature = 187;
    duty = 640;
    frame("01_home_heating");
    temperature = 219;
    duty = 310;
    frame("02_home_holding");
    enabled = 0;
    temperature = 24;
    duty = 0;
    centivolts = 520;
    ui_render(1);
    frame("03_home_low_supply");
    centivolts = 2004;

    enabled = 1;
    values[SET_MODE] = 1;
    for (n = 0; n < 101; ++n) {
        temperature = n < 60 ? 24 + n * 3 : 218 + (n % 5 == 0);
        ui_render(1);
    }
    duty = 310;
    frame("04_home_graph");
    values[SET_MODE] = 0;

    ui_input(BUTTON_EVENT_BOTH_HOLD);
    frame("05_menu_top");
    ui_input(BUTTON_EVENT_BOTH_TAP);
    ui_input(BUTTON_EVENT_LEFT_RELEASE);
    ui_input(BUTTON_EVENT_BOTH_TAP);
    frame("06_profiles");
    ui_input(BUTTON_EVENT_LEFT_RELEASE);
    ui_input(BUTTON_EVENT_LEFT_RELEASE);
    frame("07_profiles_params");
    ui_input(BUTTON_EVENT_BOTH_TAP);
    ui_input(BUTTON_EVENT_LEFT_RELEASE);
    ui_input(BUTTON_EVENT_LEFT_RELEASE);
    ui_input(BUTTON_EVENT_LEFT_RELEASE);
    frame("08_params_1");
    ui_input(BUTTON_EVENT_BOTH_TAP);
    frame("09_edit_soak_time");
    ui_input(BUTTON_EVENT_BOTH_HOLD);
    ui_input(BUTTON_EVENT_BOTH_HOLD);

    enabled = 1;
    temperature = 96;
    duty = 900;
    profile_start(1, 24);
    for (n = 0; n < 50; ++n)
        profile_tick(24 + n * 2);
    frame("10_profile_preheat");
    run_profile_until(PROFILE_SOAK, 150);
    for (n = 0; n < 30; ++n)
        profile_tick(157);
    temperature = 157;
    duty = 420;
    frame("11_profile_soak");
    run_profile_until(PROFILE_PEAK, 213);
    temperature = 214;
    duty = 1000;
    frame("12_profile_peak");
    run_profile_until(PROFILE_COOL, 214);
    enabled = 0;
    temperature = 162;
    duty = 0;
    frame("13_profile_cool");
    run_profile_until(PROFILE_DONE, 45);
    temperature = 45;
    frame("14_profile_done");
    profile_stop();
    values[SET_PROFILE] = 2;
    temperature = 23;
    frame("15_profile2_ready");
    values[SET_PROFILE] = 0;

    values[SET_CAL] = 980;
    values[SET_OFFSET] = SETTING_OFFSET_ZERO - 5;
    ui_input(BUTTON_EVENT_BOTH_HOLD);
    for (n = 0; n < 6; ++n)
        ui_input(BUTTON_EVENT_LEFT_RELEASE);
    frame("16_menu_calibration");
    ui_input(BUTTON_EVENT_BOTH_TAP);
    frame("17_edit_calibration");
    ui_input(BUTTON_EVENT_BOTH_HOLD);
    ui_input(BUTTON_EVENT_LEFT_RELEASE);
    ui_input(BUTTON_EVENT_BOTH_TAP);
    for (n = 0; n < 7; ++n)
        ui_input(BUTTON_EVENT_LEFT_RELEASE);
    frame("18_edit_offset");
    ui_input(BUTTON_EVENT_BOTH_TAP);
    frame("19_saved");
    ui_input(BUTTON_EVENT_BOTH_HOLD);

    ui_fault(REALTIME_FAULT_SENSOR);
    save("20_fault_sensor");
    ui_fault(REALTIME_FAULT_HEATING);
    save("21_fault_heating");
    puts("preview frames written to build/preview");
    return 0;
}
