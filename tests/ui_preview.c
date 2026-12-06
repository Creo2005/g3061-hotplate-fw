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
static uint8_t eeprom[0x800];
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
    frame("03_home_off");
    centivolts = 520;
    ui_render(1);
    frame("04_home_low_supply");
    centivolts = 2004;

    enabled = 1;
    values[SET_MODE] = 1;
    for (n = 0; n < 101; ++n) {
        temperature = n < 60 ? 24 + n * 3 : 218 + (n % 5 == 0);
        ui_render(1);
    }
    duty = 310;
    frame("05_home_graph");
    values[SET_MODE] = 0;

    ui_input(BUTTON_EVENT_BOTH_HOLD);
    frame("06_menu_top");
    ui_input(BUTTON_EVENT_BOTH_TAP);
    frame("07_edit_kp");
    ui_input(BUTTON_EVENT_BOTH_HOLD);
    for (n = 0; n < 5; ++n)
        ui_input(BUTTON_EVENT_LEFT_RELEASE);
    frame("08_menu_calibration");
    ui_input(BUTTON_EVENT_BOTH_TAP);
    for (n = 0; n < 136; ++n)
        ui_input(BUTTON_EVENT_RIGHT_RELEASE);
    frame("09_edit_calibration");
    ui_input(BUTTON_EVENT_BOTH_TAP);
    ui_render(0);
    save("10_menu_saved");
    ui_input(BUTTON_EVENT_LEFT_RELEASE);
    ui_input(BUTTON_EVENT_BOTH_TAP);
    for (n = 0; n < 5; ++n)
        ui_input(BUTTON_EVENT_RIGHT_RELEASE);
    frame("11_edit_offset");
    ui_input(BUTTON_EVENT_BOTH_HOLD);
    ui_input(BUTTON_EVENT_LEFT_RELEASE);
    ui_input(BUTTON_EVENT_LEFT_RELEASE);
    for (n = 0; n < 4; ++n)
        ui_render(1);
    frame("12_menu_end");
    ui_input(BUTTON_EVENT_BOTH_HOLD);

    ui_fault(REALTIME_FAULT_SENSOR);
    save("13_fault_sensor");
    ui_fault(REALTIME_FAULT_HEATING);
    save("14_fault_heating");
    puts("preview frames written to build/preview");
    return 0;
}
