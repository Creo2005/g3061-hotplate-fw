/* Production application sources with simulated hardware. Including the sources
 * lets tests reset private state without shipping test-only firmware APIs.
 * Host integers/bit variables and scheduling do not prove the SDCC ABI. */
#include <assert.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <setjmp.h>

#ifdef NDEBUG
#error These tests require assertions
#endif

#define BOARD_H
#define CONFIG_H
#define __BIT _Bool
#define __code
static volatile uint8_t EA = 1, heat;
#define vol_channel 0
#define tem_channel 1
#define vcc_channel 15

#include "../src/settings.c"
#include "../src/pid.c"
#include "../src/buttons.c"
#include "../src/realtime.c"
#include "../src/protect.c"
#include "../src/temperature.c"
#include "../src/measurements.c"
#include "../src/ui.c"

/* Execute the actual main-loop pipeline with scripted display/ADC callbacks. */
#define ___FW_EXTI_H___
#define INTERRUPT(name, vector) void name(void)
#define HEATER_PIN 0x10
#define BUTTON_PINS 0x0c
#define SUPPLY_ADC_PIN 1
#define TEMPERATURE_ADC_PIN 2
#define GPIO_Mode_Output_PP 1
#define GPIO_Mode_Input_HIP 2
#define GPIO_Mode_InOut_OD 3
#define HAL_State_ON 1
#define HAL_State_OFF 0
/* Factory BGV 1190 mV as bgv_crtclear leaves it at idata 0xEF/0xF0. */
#define IDATA_BYTE(address) ((address) == 0xEF ? 0x04 : 0xA6)
static uint8_t key0, key1, extended, startup_step;
static void mock_p3(uint8_t pins, uint8_t mode);
static void mock_p1(uint8_t pins, uint8_t mode);
#define GPIO_P3_SetMode(pins, mode) mock_p3(pins, mode)
#define GPIO_P1_SetMode(pins, mode) mock_p1(pins, mode)
#define SFRX_ON() (extended = 1)
#define EXTI_Global_SetIntState(value) (EA = (value))
#define main firmware_main
#include "../src/main.c"
#undef main

static uint8_t eeprom[0x800];
static unsigned erases[4], writes[SET_COUNT], reads[SET_COUNT], displays, draws;
static unsigned inverted_draws;
static struct {
    uint8_t x, y, width, height, inverted;
    const uint8_t *bmp;
} draw_log[16];
static unsigned draw_count;
static uint8_t record_draws;
static uint16_t adc_temperature = 1000, adc_reference = 1477, adc_supply = 2048;
static unsigned adc_calls[16], stall_ticks;
static uint8_t stalled_low;
static uint8_t integration, verify_resume;
static uint8_t rendered_screen;
static uint16_t rendered_target;
static jmp_buf pipeline_done;

static void mock_p3(uint8_t pins, uint8_t mode) {
    if (pins == HEATER_PIN) {
        assert(mode == GPIO_Mode_Output_PP && !heat && startup_step == 0);
        startup_step = 1;
    } else {
        assert(pins == BUTTON_PINS && mode == GPIO_Mode_InOut_OD && key0 && key1 &&
               startup_step == 2);
        startup_step = 3;
    }
}
static void mock_p1(uint8_t pins, uint8_t mode) {
    assert(pins == 3 && mode == GPIO_Mode_Input_HIP && extended && startup_step == 1);
    startup_step = 2;
}
void adc_init(void) {
    assert(startup_step == 3 && extended);
    startup_step = 4;
}
void OLED_Init(void) {
    assert(startup_step == 4);
    startup_step = 5;
}
void Timer0Init(void) {
    assert(startup_step == 5);
    startup_step = 6;
}

static void ticks(unsigned n) {
    while (n--)
        realtime_tick();
}

static void reset_realtime(void) {
    phase = pending = active = events = 0;
    age = 2000;
    enabled = fault = paused = fresh = 0;
    waiting = 1;
    heat = 0;
    EA = 1;
}

/* EEPROM layout, in Setting order; test_settings checks it against settings.c. */
static const uint16_t addresses[SET_COUNT] = {0,     0x200, 0x204, 0x208, 0x400,
                                              0x404, 0x600, 0x408, 0x40A};

static unsigned address_index(uint16_t address) {
    unsigned n;
    for (n = 0; n < SET_COUNT; ++n)
        if (address == addresses[n])
            return n;
    assert(0);
    return 0;
}

void EEPROM_read_n(uint16_t address, uint8_t *bytes, uint16_t size) {
    unsigned n = address_index(address);
    assert(size == 2);
    ++reads[n];
    memcpy(bytes, eeprom + address, size);
}
void EEPROM_write_n(uint16_t address, uint8_t *bytes, uint16_t size) {
    unsigned n = address_index(address);
    assert(size == 2);
    assert(paused && !heat);
    ticks(1100); // Model interrupts between IAP operations, not CPU-halted time.
    assert(!heat);
    ++writes[n];
    memcpy(eeprom + address, bytes, size);
    if (integration)
        verify_resume = 1;
}
void EEPROM_SectorErase(uint16_t address) {
    assert(address % 512 == 0 && address < sizeof eeprom);
    assert(paused && !heat);
    ticks(1100);
    assert(!heat);
    ++erases[address / 512];
    memset(eeprom + address, 0xff, 512);
}

uint16_t get_adc(uint16_t channel) {
    assert(channel < 16);
    if (verify_resume) {
        assert(enabled && waiting && !fresh && !paused && !heat && !integral && !previous);
        verify_resume = 0;
    }
    ++adc_calls[channel];
    if (stall_ticks) {
        ticks(stall_ticks);
        stall_ticks = 0;
        stalled_low = !heat && realtime_needs_reset();
    }
    if (channel == tem_channel)
        return adc_temperature;
    if (channel == vcc_channel)
        return adc_reference;
    assert(channel == vol_channel);
    return adc_supply;
}

void OLED_display_clear(void) {}
void OLED_display(void) {
    /* ui_fault publishes the SENSOR FAULT frame and main then halts. */
    if (integration == 5) {
        assert(fault && !heat);
        longjmp(pipeline_done, 1);
    }
    ++displays;
    rendered_screen = screen;
    rendered_target = settings_get(SET_TARGET);
    if (!integration)
        return;
    assert(startup_step == 6 && extended && EA);
    if (integration == 1) {
        assert(!enabled && !heat);
        pending_button_events = BUTTON_EVENT_BOTH_TAP;
    } else if (integration == 2) {
        assert(enabled && !waiting && pending && !active);
        ticks(1000);
        assert(heat);
        pending_button_events = BUTTON_EVENT_LEFT_RELEASE | BUTTON_EVENT_ALL_RELEASED;
    } else if (integration == 3) {
        assert(enabled && !waiting && pending && !active && !verify_resume);
        assert(settings_get(SET_TARGET) == 301 && !settings_dirty());
        ticks(1000);
        assert(heat);
        stall_ticks = 2000;
    } else if (integration == 4) {
        assert(stalled_low && enabled && !waiting && pending);
        adc_temperature = 0;
    } else
        assert(0);
    ++integration;
}
void OLED_ShowChar(uint8_t x, uint8_t y, uint8_t c, uint8_t size) {
    assert(x < 128 && y < 8 && size == 16);
    (void)c;
}
void OLED_DrawStringSmall(uint8_t x, uint8_t y, const char *text) {
    assert(x < 128 && y + 8 <= 32 && text && *text);
}
void OLED_FillRect(uint8_t x, uint8_t y, uint8_t width, uint8_t height, uint8_t color) {
    assert(width && height && x + width <= 128 && y + height <= 32 && color <= 1);
}
void OLED_DrawPixel(uint8_t x, uint8_t y, uint8_t color) {
    assert(x < 128 && y < 32 && color <= 1);
}
void OLED_DrawLine(uint8_t x, uint8_t y, uint8_t x2, uint8_t y2, uint8_t color) {
    assert(x < 128 && x2 < 128 && y < 32 && y2 < 32 && color <= 1);
}
void OLED_DrawBitmap(uint8_t x, uint8_t y, uint8_t width, uint8_t height, const uint8_t *bmp,
                     uint8_t inverted) {
    unsigned n;
    volatile uint8_t byte;
    assert(inverted <= 1);
    assert(x + width <= 128 && y + height <= 32);
    if (record_draws && draw_count < sizeof draw_log / sizeof draw_log[0]) {
        draw_log[draw_count].x = x;
        draw_log[draw_count].y = y;
        draw_log[draw_count].width = width;
        draw_log[draw_count].height = height;
        draw_log[draw_count].bmp = bmp;
        draw_log[draw_count++].inverted = inverted;
    }
    inverted_draws += inverted;
    for (n = 0; n < (unsigned)width * ((height + 7) / 8); ++n)
        byte = bmp[n];
    (void)byte;
    ++draws;
}

static void seed(uint16_t target, uint16_t maximum, uint16_t minimum) {
    const uint16_t defaults[SET_COUNT] = {target, 10, 20, 30, maximum, minimum, 0, 1000, 30};
    unsigned n;
    memset(eeprom, 0xff, sizeof eeprom);
    for (n = 0; n < SET_COUNT; ++n) {
        eeprom[addresses[n]] = (uint8_t)defaults[n];
        eeprom[addresses[n] + 1] = defaults[n] >> 8;
    }
    settings_load();
}

static void commit(void) {
    realtime_pause();
    settings_commit();
    pid_reset();
    realtime_resume();
}

static void test_settings(void) {
    unsigned n;
    for (n = 0; n < SET_COUNT; ++n)
        assert(descriptors[n].address == addresses[n]);
    /* Blank EEPROM loads the defaults and marks every group dirty. */
    memset(eeprom, 0xff, sizeof eeprom);
    settings_load();
    assert(settings_get(SET_TARGET) == 190 && settings_get(SET_MAX) == 350);
    assert(settings_get(SET_MIN) == 0 && settings_get(SET_MODE) == 0);
    assert(settings_get(SET_KP) == 112 && settings_get(SET_KI) == 4 && settings_get(SET_KD) == 160);
    assert(settings_get(SET_CAL) == 1000);
    assert(settings_dirty() == 15);
    seed(300, 350, 1);
    for (n = 0; n < SET_COUNT; ++n)
        assert(reads[n] == 2);
    assert(!settings_dirty());
    settings_edit(SET_TARGET, 1);
    settings_edit(SET_KP, 1);
    settings_edit(SET_KI, -1);
    settings_edit(SET_KD, 1);
    settings_edit(SET_MAX, -1);
    settings_edit(SET_MIN, 1);
    settings_edit(SET_MODE, 1);
    assert(settings_dirty() == 15);
    realtime_enable(1);
    commit();
    assert(realtime_enabled() && !heat && waiting && !fresh);
    assert(!settings_dirty());
    for (n = 0; n < 4; ++n)
        assert(erases[n] == 1);
    /* Calibration shares the limits' sector, so it is rewritten with them. */
    for (n = 0; n < SET_COUNT; ++n)
        assert(writes[n] == 1);
    assert(eeprom[0] == 45 && eeprom[1] == 1);
    assert(eeprom[0x200] == 11 && eeprom[0x204] == 19 && eeprom[0x208] == 31);
    assert(eeprom[0x400] == 93 && eeprom[0x401] == 1 && eeprom[0x404] == 2 && eeprom[0x600] == 1);
    assert(eeprom[0x408] == 0xe8 && eeprom[0x409] == 3 && eeprom[0x40A] == 30);
    assert(eeprom[0x202] == 255 && eeprom[0x403] == 255 && eeprom[0x602] == 255);
    settings_load();
    assert(settings_get(SET_TARGET) == 301 && !settings_dirty());
    /* Minimum not below maximum and target above maximum fall back to defaults. */
    seed(300, 200, 200);
    assert(settings_get(SET_MIN) == 0 && settings_get(SET_TARGET) == 190);
    assert(settings_dirty() == 5);
    settings_edit(SET_MIN, 1);
    settings_edit(SET_MAX, -1);
    assert(settings_get(SET_MIN) == 1 && settings_get(SET_MAX) == 200);
    seed(350, 350, 0);
    settings_edit(SET_MAX, -1);
    assert(settings_get(SET_TARGET) == 349 && settings_dirty() == 5);
    for (n = 0; n < 1100; ++n) {
        settings_edit(SET_KP, 1);
        settings_edit(SET_TARGET, -1);
        settings_edit(SET_MIN, 1);
    }
    assert(settings_get(SET_KP) == 1000 && settings_get(SET_MIN) == 200 &&
           settings_get(SET_TARGET) == 200);
    for (n = 0; n < 1100; ++n)
        settings_edit(SET_KP, -1);
    assert(settings_get(SET_KP) == 0);
    seed(100, 350, 0);
    eeprom[0x200] = 0xe8;
    eeprom[0x201] = 3;
    settings_load();
    assert(settings_get(SET_KP) == 1000);
    settings_edit(SET_KP, 1);
    assert(settings_get(SET_KP) == 1000);
    settings_edit(SET_KP, -1);
    assert(settings_get(SET_KP) == 999);
    /* Calibration: 700..1300, out-of-range EEPROM falls back to 1000. */
    seed(100, 350, 0);
    for (n = 0; n < 400; ++n)
        settings_edit(SET_CAL, 1);
    assert(settings_get(SET_CAL) == 1300 && settings_dirty() == 4);
    for (n = 0; n < 700; ++n)
        settings_edit(SET_CAL, -1);
    assert(settings_get(SET_CAL) == 700);
    eeprom[0x408] = 0x15; /* 1301 */
    eeprom[0x409] = 5;
    settings_load();
    assert(settings_get(SET_CAL) == 1000 && settings_dirty() == 4);
    /* Offset: biased 0..60, out-of-range EEPROM falls back to zero. */
    seed(100, 350, 0);
    assert(settings_get(SET_OFFSET) == SETTING_OFFSET_ZERO);
    for (n = 0; n < 100; ++n)
        settings_edit(SET_OFFSET, 1);
    assert(settings_get(SET_OFFSET) == 60 && settings_dirty() == 4);
    eeprom[0x40A] = 61;
    eeprom[0x40B] = 0;
    settings_load();
    assert(settings_get(SET_OFFSET) == SETTING_OFFSET_ZERO && settings_dirty() == 4);
    /* Limits include the cross-setting ones; settings_set clamps to them. */
    seed(250, 300, 50);
    {
        uint16_t low, high;
        settings_limits(SET_TARGET, &low, &high);
        assert(low == 50 && high == 300);
        settings_limits(SET_MAX, &low, &high);
        assert(low == 200 && high == 350);
        settings_limits(SET_MIN, &low, &high);
        assert(low == 0 && high == 200);
        values[SET_MIN] = 220;
        settings_limits(SET_MAX, &low, &high);
        assert(low == 221);
        values[SET_MIN] = 50;
        settings_limits(SET_KP, &low, &high);
        assert(low == 0 && high == 1000);
    }
    settings_set(SET_KP, 77);
    assert(settings_get(SET_KP) == 77 && settings_dirty() == 2);
    settings_set(SET_CAL, 5000);
    assert(settings_get(SET_CAL) == 1300);
    settings_set(SET_MAX, 240);
    assert(settings_get(SET_MAX) == 240 && settings_get(SET_TARGET) == 240);
    seed(250, 300, 50);
    settings_set(SET_KP, 10);
    assert(!settings_dirty());
}

static void test_pid(void) {
    unsigned n, t, actual;
    uint32_t random = 17;
    int64_t expected_integral = 0, expected_previous = 0;
    pid_reset();
    assert(pid_step((int16_t)(100 - (110)), 1000, 1000, 1000) == 0);
    pid_reset();
    assert(pid_step((int16_t)(350 - (0)), 1000, 1000, 1000) == 1000);
    assert(previous == 350); // Term limits must not change raw previous error.
    assert(pid_step((int16_t)(350 - (350)), 0, 0, 1000) == 0);
    pid_reset();
    assert(pid_step((int16_t)(100 - (95)), 0, 1, 1000) == 1000);
    assert(integral == 5 && previous == 5);
    assert(pid_step((int16_t)(100 - (95)), 0, 1, 1000) == 10);
    pid_reset();
    assert(pid_step((int16_t)(100 - (100.9f)), 100, 0, 0) == 0 && previous == 0);
    for (n = 0; n < 1000; ++n)
        pid_step((int16_t)(100 - (99)), 0, 0, 0);
    assert(integral == 500);
    for (n = 0; n < 2000; ++n)
        pid_step((int16_t)(100 - (101)), 0, 0, 0);
    assert(integral == -500);
    assert(pid_step((int16_t)(0 - (400)), 1000, 1000, 1000) == 0);
    pid_reset();
    assert(integral == 0 && previous == 0);
    for (t = 0; t <= 350; t += 7)
        for (actual = 0; actual <= 400; ++actual)
            assert(pid_step((int16_t)(t - (actual)), 1000, 1000, 1000) <= 1000);
    pid_reset();
    assert(pid_step((int16_t)(100 - (99)), 0, 1000, 0) == 1000);
    assert(pid_step((int16_t)(100 - (99)), 0, 1000, 0) == 1000 && integral == 1);
    pid_reset();
    for (n = 0; n < 50000; ++n) {
        uint16_t gains[3], result;
        int64_t error, p, in, d, expected;
        unsigned g;
        random = random * 1664525u + 1013904223u;
        t = random % 351;
        random = random * 1664525u + 1013904223u;
        actual = random % 401;
        for (g = 0; g < 3; ++g) {
            random = random * 1664525u + 1013904223u;
            gains[g] = random % 1001;
        }
        error = (int64_t)t - actual;
        if (error > -10 && error < 10)
            expected_integral += error;
        if (expected_integral > 500)
            expected_integral = 500;
        if (expected_integral < -500)
            expected_integral = -500;
        p = gains[0] * error;
        in = gains[1] * expected_integral;
        d = gains[2] * (error - expected_previous);
        if (p > 1000)
            p = 1000;
        if (in > 1000) {
            expected_integral = 1000 / gains[1];
            in = gains[1] * expected_integral;
        }
        if (d > 1000)
            d = 1000;
        expected = p + in + d;
        if (expected < 0)
            expected = 0;
        if (expected > 1000)
            expected = 1000;
        result = pid_step((int16_t)(t - (actual)), gains[0], gains[1], gains[2]);
        assert(result == expected && integral == expected_integral && previous == error);
        expected_previous = error;
    }
}

static void test_buttons(void) {
    unsigned n, repeats = 0, fast = 0, last = 0, gap_ok = 1;
    uint8_t e;
    assert(buttons_take() == BUTTON_EVENT_ALL_RELEASED);
    assert(!buttons_take() && EA == 1);
    /* A gesture held across startup produces nothing but its release. */
    for (n = 0; n < 1200; ++n)
        buttons_tick(3);
    assert(!buttons_take());
    buttons_tick(0);
    assert(buttons_take() == BUTTON_EVENT_ALL_RELEASED);
    buttons_tick(0);
    assert(!buttons_take());

    /* Short press: one release step. */
    buttons_tick(1);
    buttons_tick(0);
    assert(buttons_take() == (BUTTON_EVENT_LEFT_RELEASE | BUTTON_EVENT_ALL_RELEASED));
    assert(!buttons_take());

    /* Hold: first repeat at 0.5 s, then every 0.2 s, fast from 2.5 s, and no
     * release step when it ends. */
    for (n = 1; n < 500; ++n)
        buttons_tick(2);
    assert(!buttons_take());
    buttons_tick(2);
    assert(buttons_take() == BUTTON_EVENT_RIGHT_REPEAT);
    for (n = 1; n < 200; ++n)
        buttons_tick(2);
    assert(!buttons_take());
    buttons_tick(2);
    assert(buttons_take() == BUTTON_EVENT_RIGHT_REPEAT);
    for (n = 701; n <= 5000; ++n) {
        buttons_tick(2);
        e = buttons_take();
        if (e) {
            assert((e & ~BUTTON_EVENT_FAST) == BUTTON_EVENT_RIGHT_REPEAT);
            assert(!!(e & BUTTON_EVENT_FAST) == (n >= 2500));
            ++repeats;
            fast += !!(e & BUTTON_EVENT_FAST);
        }
    }
    assert(repeats == 21 && fast == 13);
    /* The rate survives the hold counter wrap during a very long hold. */
    last = 4900;
    for (n = 5001; n <= 130000; ++n) {
        buttons_tick(2);
        e = buttons_take();
        if (e) {
            gap_ok &= e == (BUTTON_EVENT_RIGHT_REPEAT | BUTTON_EVENT_FAST) && n - last == 200;
            last = n;
        }
    }
    assert(gap_ok && 130000 - last < 200);
    buttons_tick(0);
    assert(buttons_take() == BUTTON_EVENT_ALL_RELEASED);

    /* Both pressed: a tap on release, a hold after one second. */
    buttons_tick(1);
    buttons_tick(3);
    buttons_tick(2);
    buttons_tick(0);
    assert(buttons_take() == (BUTTON_EVENT_BOTH_TAP | BUTTON_EVENT_ALL_RELEASED));
    for (n = 0; n < 999; ++n)
        buttons_tick(3);
    assert(!buttons_take());
    buttons_tick(3);
    assert(buttons_take() == BUTTON_EVENT_BOTH_HOLD);
    for (n = 0; n < 70000; ++n)
        buttons_tick(3);
    assert(!buttons_take());
    buttons_tick(1);
    buttons_tick(0);
    assert(buttons_take() == BUTTON_EVENT_ALL_RELEASED);
    assert(!buttons_take());

    /* A short press of one button while the other is held still steps. */
    for (n = 0; n < 500; ++n)
        buttons_tick(1);
    assert(buttons_take() == BUTTON_EVENT_LEFT_REPEAT);
    buttons_tick(3);
    buttons_tick(1);
    assert(buttons_take() == BUTTON_EVENT_RIGHT_RELEASE);
    buttons_tick(0);
    assert(buttons_take() == BUTTON_EVENT_ALL_RELEASED);

    /* A release followed by a new press before take is not an idle snapshot. */
    buttons_tick(1);
    buttons_tick(0);
    buttons_tick(2);
    assert(buttons_take() == BUTTON_EVENT_LEFT_RELEASE);
    for (n = 1; n < 499; ++n)
        buttons_tick(2);
    assert(!buttons_take());
    buttons_tick(2);
    assert(buttons_take() == BUTTON_EVENT_RIGHT_REPEAT);
    buttons_tick(0);
    assert(buttons_take() == BUTTON_EVENT_ALL_RELEASED);
    EA = 0;
    buttons_take();
    assert(EA == 0);
    EA = 1;
}

static void test_protect(void) {
    unsigned n;
    /* Full power from a healthy supply with no rise: fault after 60 periods. */
    protect_reset();
    for (n = 0; n < 60; ++n)
        assert(!protect_step(1000, 2000, 40));
    assert(protect_step(1000, 2000, 40));
    /* A rise of 5 C restarts the window. */
    protect_reset();
    for (n = 0; n < 200; ++n)
        assert(!protect_step(1000, 2000, 40 + n / 50 * 5));
    /* A slow rise below 5 C per window still faults. */
    protect_reset();
    for (n = 0; n < 60; ++n)
        assert(!protect_step(1000, 2000, 40 + n / 15));
    assert(protect_step(1000, 2000, 44));
    /* Not applied: partial power, weak supply, or at or above 120 C. */
    protect_reset();
    for (n = 0; n < 500; ++n) {
        assert(!protect_step(949, 2000, 40));
        assert(!protect_step(1000, 1499, 40));
        assert(!protect_step(1000, 2000, 120));
    }
    /* Each excluded period also restarts the window. */
    protect_reset();
    for (n = 0; n < 500; ++n) {
        assert(!protect_step(1000, 2000, 40));
        if (n % 50 == 49)
            assert(!protect_step(0, 2000, 40));
    }
    protect_reset();
}

static void test_realtime(void) {
    unsigned duty, n, on;
    for (duty = 0; duty <= 1000; ++duty) {
        reset_realtime();
        realtime_enable(1);
        realtime_sample();
        realtime_publish(duty);
        ticks(999);
        assert(!heat);
        realtime_sample();
        on = 0;
        for (n = 0; n < 1000; ++n) {
            realtime_tick();
            on += heat;
        }
        assert(on == duty);
    }
    reset_realtime();
    realtime_enable(1);
    realtime_sample();
    realtime_publish(800);
    ticks(1000);
    assert(heat && realtime_duty() == 800);
    realtime_sample();
    realtime_publish(1);
    ticks(1);
    assert(heat && realtime_duty() == 800); // No torn or mid-period latch.
    ticks(999);
    assert(heat && realtime_duty() == 1);
    ticks(1);
    assert(!heat);
    reset_realtime();
    realtime_enable(1);
    realtime_sample();
    realtime_publish(1000);
    ticks(1999);
    assert(heat);
    ticks(1);
    assert(!heat && !fault && waiting);
    realtime_publish(1000);
    ticks(1000);
    assert(!heat && waiting);
    realtime_sample();
    ticks(1);
    assert(!heat && waiting);
    pid_reset();
    realtime_publish(pid_step((int16_t)(350 - (0)), 10, 20, 30));
    ticks(999);
    assert(heat && !waiting);
    realtime_pause();
    assert(!heat && enabled);
    ticks(1000);
    assert(!heat);
    realtime_sample();
    realtime_publish(1000);
    assert(paused && waiting && !fresh);
    realtime_resume();
    realtime_publish(1000);
    ticks(1);
    assert(!heat && waiting);
    realtime_sample();
    pid_reset();
    realtime_publish(1000);
    ticks(999);
    assert(heat);
    realtime_fault();
    assert(!heat && fault);
    realtime_enable(1);
    realtime_sample();
    realtime_publish(1000);
    ticks(1000);
    assert(!heat && fault);
    reset_realtime();
    ticks(1000);
    assert(realtime_take() == (REALTIME_PID | REALTIME_GRAPH) && !realtime_take());
    EA = 0;
    realtime_enable(1);
    realtime_pause();
    realtime_resume();
    realtime_sample();
    realtime_publish(65535);
    realtime_duty();
    realtime_take();
    realtime_fault();
    assert(EA == 0);
    reset_realtime();
    realtime_enable(1);
    realtime_sample();
    realtime_publish(65535);
    ticks(1000);
    assert(realtime_duty() == 1000);
    realtime_enable(0);
    assert(!heat && !realtime_duty());
    reset_realtime();
    realtime_enable(1);
    realtime_sample();
    pid_reset();
    duty = pid_step((int16_t)(350 - (0)), 10, 20, 30);
    ticks(2000); // Stale interrupt between PID calculation and publication.
    realtime_publish(duty);
    assert(waiting && !heat && !pending);
}

/* Display-side measurements without running the ADC pipeline. */
static void set_temperature(uint16_t degrees) {
    temperature_sum = (uint32_t)degrees * MEASUREMENT_SAMPLE_COUNT;
}

static uint16_t adc_for_temperature(uint16_t degrees) {
    uint16_t code;
    for (code = 682; code <= 1449; ++code)
        if (temperature_from_adc(code) == degrees)
            return code;
    assert(0);
    return 0;
}

static void test_measurements(void) {
    uint16_t code, cutoff = 0, t1000, t1001;
    uint32_t vcc;
    reset_realtime();
    seed(300, 350, 1);
    measurements_init(1190);
    primed = 0;
    memset(adc_calls, 0, sizeof adc_calls);
    adc_temperature = 1000;
    assert(measurements_sample());
    assert(adc_calls[0] == 1 && adc_calls[1] == 1 && adc_calls[15] == 1);
    t1000 = temperature_from_adc(1000);
    t1001 = temperature_from_adc(1001);
    assert(measurements_temperature() == t1000); // Primed, not ramped from zero.
    vcc = (1190UL * 4096 * 10 + 1477 / 2) / 1477;
    assert(measurements_voltage_centivolts() == (vcc * 2048 + 10240) / 20480);
    adc_temperature = 1001;
    assert(measurements_sample());
    assert(adc_calls[0] == 2 && adc_calls[1] == 2 && adc_calls[15] == 2);
    assert(measurements_temperature() == (29u * t1000 + t1001 + 15) / 30);
    realtime_enable(1);
    realtime_sample();
    realtime_publish(1000);
    ticks(1000);
    assert(heat);
    stall_ticks = 2000;
    assert(measurements_sample());
    assert(stalled_low && waiting && fresh && !heat);
    pid_reset();
    realtime_publish(1000);
    ticks(1000);
    assert(heat);
    adc_reference = 0;
    assert(!measurements_sample() && fault && !heat);
    reset_realtime();
    adc_reference = 4096;
    assert(!measurements_sample() && fault);
    adc_reference = 1477;
    for (code = 0; code < 4096; ++code) {
        uint16_t temp = temperature_from_adc(code);
        if (code < 682 || code > 1449)
            assert(temp == TEMPERATURE_INVALID);
        else
            assert(temp <= 479);
        if (!cutoff && temp != TEMPERATURE_INVALID && temp >= 360)
            cutoff = code;
    }
    reset_realtime();
    adc_temperature = cutoff - 1;
    assert(measurements_sample());
    adc_temperature = cutoff;
    assert(!measurements_sample() && fault);
    reset_realtime();
    adc_temperature = 0;
    assert(!measurements_sample() && fault);
    reset_realtime();
    adc_temperature = 4095;
    assert(!measurements_sample() && fault);
    /* Regression: an open sensor must latch the heater off, not be averaged
     * in until the mean wraps negative and the controller heats flat out. */
    reset_realtime();
    adc_temperature = 1000;
    assert(measurements_sample());
    realtime_enable(1);
    realtime_sample();
    realtime_publish(1000);
    ticks(1000);
    assert(heat);
    adc_temperature = 4095;
    assert(!measurements_sample() && fault && !heat);
    assert(measurements_temperature() < 400);
    /* Calibration scales the rise above 25 C; the cutoff ignores it. */
    reset_realtime();
    values[SET_CAL] = 864;
    primed = 0;
    adc_temperature = adc_for_temperature(150);
    assert(measurements_sample() && measurements_temperature() == 133);
    primed = 0;
    adc_temperature = adc_for_temperature(25);
    assert(measurements_sample() && measurements_temperature() == 25);
    primed = 0;
    values[SET_CAL] = 1000;
    values[SET_OFFSET] = SETTING_OFFSET_ZERO - 7;
    adc_temperature = adc_for_temperature(150);
    assert(measurements_sample() && measurements_temperature() == 143);
    primed = 0;
    values[SET_OFFSET] = SETTING_OFFSET_ZERO - 30;
    adc_temperature = adc_for_temperature(20);
    assert(measurements_sample() && measurements_temperature() == 0); /* clamped */
    values[SET_OFFSET] = SETTING_OFFSET_ZERO;
    values[SET_CAL] = 700;
    adc_temperature = cutoff;
    assert(!measurements_sample() && fault);
    reset_realtime();
    values[SET_CAL] = 1000;
    primed = 0;
    adc_temperature = 1000;
    assert(measurements_sample());
}

static void expect_draw(unsigned n, uint8_t x, uint8_t y, uint8_t width, uint8_t height,
                        const uint8_t *bmp, uint8_t inverted) {
    assert(n < draw_count);
    assert(draw_log[n].x == x && draw_log[n].y == y && draw_log[n].width == width &&
           draw_log[n].height == height && draw_log[n].bmp == bmp &&
           draw_log[n].inverted == inverted);
}

/* Rendering: layout anchors, inversion and bounds. The mocks assert every
 * bitmap, rectangle, line and pixel stays on the 128x32 panel; the OLED
 * suite verifies the pixels these calls produce. */
static void test_rendering(void) {
    unsigned mode, on, n, len;
    static const uint16_t temps[] = {0, 7, 24, 99, 187, 249, 250, 260, 359, 479};
    seed(250, 350, 100);
    screen = HOME;
    for (mode = 0; mode < 2; ++mode)
        for (on = 0; on < 2; ++on)
            for (n = 0; n < sizeof temps / sizeof temps[0]; ++n) {
                values[SET_MODE] = mode;
                realtime_enable(on);
                set_temperature(temps[n]);
                voltage_centivolts = n * 1111u; /* includes the low-supply notice */
                ui_render(n & 1);
            }
    realtime_enable(0);
    voltage_centivolts = 2000;

    /* Graph history uses the 29-pixel plot height. */
    values[SET_MODE] = 1;
    set_temperature(300);
    ui_render(1);
    assert(history[100] == 23); /* (300 - 100) * 29 / (350 - 100) */
    set_temperature(100);
    ui_render(0);
    assert(history[100] == 23);
    ui_render(1);
    assert(history[100] == 0);
    set_temperature(359);
    ui_render(1);
    assert(history[100] == 29);
    values[SET_MAX] = values[SET_MIN];
    ui_render(1);
    assert(history[100] == 0);
    seed(250, 350, 100);

    /* Home: thermometer, then large digits right-aligned at x 48. */
    values[SET_MODE] = 0;
    set_temperature(187);
    draw_count = 0;
    record_draws = 1;
    ui_render(0);
    record_draws = 0;
    expect_draw(0, 0, 2, UI_ICON_THERMO_W, UI_ICON_THERMO_H, ui_icon_thermo, 0);
    expect_draw(1, 35, 0, UI_BIG_W, UI_BIG_H, ui_big_digits[7], 0);
    expect_draw(2, 22, 0, UI_BIG_W, UI_BIG_H, ui_big_digits[8], 0);
    expect_draw(3, 9, 0, UI_BIG_W, UI_BIG_H, ui_big_digits[1], 0);
    set_temperature(24);
    draw_count = 0;
    record_draws = 1;
    ui_render(0);
    record_draws = 0;
    expect_draw(1, 35, 0, UI_BIG_W, UI_BIG_H, ui_big_digits[4], 0);
    expect_draw(2, 22, 0, UI_BIG_W, UI_BIG_H, ui_big_digits[2], 0);
    assert(draw_log[3].width != UI_BIG_W);

    /* State: inverted pill while heating or holding, plain text when off. */
    realtime_enable(1);
    set_temperature(200);
    inverted_draws = 0;
    ui_render(0);
    assert(inverted_draws == text_length(TXT_HEAT));
    set_temperature(248);
    inverted_draws = 0;
    ui_render(0);
    assert(inverted_draws == text_length(TXT_HOLD));
    realtime_enable(0);
    inverted_draws = 0;
    ui_render(0);
    assert(!inverted_draws);

    /* Menu: the selected row inverts cursor, label and value. */
    screen = MENU;
    top = 0;
    select_item(ITEM_KP);
    inverted_draws = 0;
    ui_render(0);
    len = format_item(ITEM_KP);
    assert(inverted_draws == 1u + text_length(TXT_KP) + len);
    select_item(ITEM_EXIT);
    inverted_draws = 0;
    ui_render(0);
    assert(inverted_draws == 1u + text_length(TXT_EXIT) + 1);
    /* Edit: only the value is inverted. */
    select_item(ITEM_CAL);
    screen = EDIT;
    inverted_draws = 0;
    ui_render(0);
    assert(inverted_draws == format_item(ITEM_CAL));
    /* Every row and every edit screen renders inside the panel. */
    screen = MENU;
    for (n = 0; n < 2 * ITEM_COUNT; ++n) {
        ui_input(BUTTON_EVENT_LEFT_RELEASE);
        assert(selection >= top && selection < top + ROWS && top + ROWS <= ITEM_COUNT);
        ui_render(0);
        screen = EDIT;
        ui_render(0);
        screen = MENU;
    }
    /* Range lines fit at the extremes of every setting. */
    for (n = 0; n < ITEM_COUNT; ++n) {
        if (item_setting[n] == NO_SETTING || n == ITEM_MODE)
            continue;
        select_item(n);
        screen = EDIT;
        values[item_setting[n]] = descriptors[item_setting[n]].min;
        ui_render(0);
        values[item_setting[n]] = descriptors[item_setting[n]].max;
        ui_render(0);
        seed(250, 350, 100);
    }
    screen = MENU;

    /* Value formats. */
    values[SET_CAL] = 864;
    assert(format_item(ITEM_CAL) == 5 && field[0] == 8 && field[1] == 6 && field[2] == UI_G_DOT &&
           field[3] == 4 && field[4] == UI_G_PERCENT);
    values[SET_CAL] = 1300;
    assert(format_item(ITEM_CAL) == 6 && field[3] == UI_G_DOT);
    values[SET_MAX] = 350;
    assert(format_item(ITEM_MAX) == 5 && field[3] == UI_G_DEGREE && field[4] == UI_G_C);
    values[SET_KI] = 0;
    assert(format_item(ITEM_KI) == 1 && field[0] == 0);
    values[SET_OFFSET] = SETTING_OFFSET_ZERO + 5;
    assert(format_item(ITEM_OFFSET) == 4 && field[0] == UI_G_PLUS && field[1] == 5);
    values[SET_OFFSET] = SETTING_OFFSET_ZERO - 12;
    assert(format_item(ITEM_OFFSET) == 5 && field[0] == UI_G_MINUS && field[1] == 1 &&
           field[2] == 2);
    values[SET_OFFSET] = SETTING_OFFSET_ZERO;
    assert(format_item(ITEM_OFFSET) == 3 && field[0] == 0);
    values[SET_MODE] = 1;
    assert(format_item(ITEM_MODE) == text_length(TXT_GRAPH));
    assert(!format_item(ITEM_EXIT) && !format_item(ITEM_COUNT));
    seed(250, 350, 100);

    /* The saved notice overlays the list, inverted, until it expires. */
    toast = 2;
    inverted_draws = 0;
    ui_render(0);
    assert(inverted_draws >= text_length(TXT_SAVED));
    ui_render(1);
    ui_render(1);
    assert(!toast);
    inverted_draws = 0;
    select_item(ITEM_KP);
    ui_render(0);
    assert(inverted_draws == 1u + text_length(TXT_KP) + format_item(ITEM_KP));

    /* Fault screens: inverted banner with the warning icon. */
    draws = inverted_draws = 0;
    ui_fault(REALTIME_FAULT_SENSOR);
    assert(inverted_draws == 1u + text_length(TXT_FAULT_SENSOR));
    assert(draws == inverted_draws + 1 + text_length(TXT_S_POWER_OFF) + text_length(TXT_S_CHECK));
    draws = inverted_draws = 0;
    ui_fault(REALTIME_FAULT_HEATING);
    assert(inverted_draws == 1u + text_length(TXT_FAULT_HEAT));
    assert(draws == inverted_draws + 1 + text_length(TXT_S_NO_RISE) + text_length(TXT_S_POWER_OFF));
    screen = HOME;
}

static void test_ui(void) {
    unsigned n, item;
    uint16_t before[SET_COUNT];
    static const struct {
        uint8_t item;
        Setting field;
    } edit_cases[] = {{ITEM_KP, SET_KP},        {ITEM_KI, SET_KI},   {ITEM_KD, SET_KD},
                      {ITEM_MAX, SET_MAX},      {ITEM_MIN, SET_MIN}, {ITEM_CAL, SET_CAL},
                      {ITEM_OFFSET, SET_OFFSET}};
    reset_realtime();
    seed(300, 350, 1);

    /* Home: + (LEFT) raises, - (RIGHT) lowers, fast repeats step by 10. */
    screen = HOME;
    ui_input(BUTTON_EVENT_LEFT_RELEASE);
    assert(settings_get(SET_TARGET) == 301);
    ui_input(BUTTON_EVENT_RIGHT_REPEAT);
    assert(settings_get(SET_TARGET) == 300);
    ui_input(BUTTON_EVENT_RIGHT_REPEAT | BUTTON_EVENT_FAST);
    assert(settings_get(SET_TARGET) == 290);
    ui_input(BUTTON_EVENT_LEFT_REPEAT | BUTTON_EVENT_FAST);
    ui_input(BUTTON_EVENT_LEFT_REPEAT | BUTTON_EVENT_FAST);
    ui_input(BUTTON_EVENT_LEFT_REPEAT | BUTTON_EVENT_FAST);
    assert(settings_get(SET_TARGET) == 320);
    values[SET_MAX] = 315;
    values[SET_TARGET] = 310;
    ui_input(BUTTON_EVENT_LEFT_REPEAT | BUTTON_EVENT_FAST);
    assert(settings_get(SET_TARGET) == 315);
    seed(300, 350, 1);
    ui_input(BUTTON_EVENT_BOTH_TAP);
    assert(realtime_enabled());
    ui_input(BUTTON_EVENT_BOTH_TAP);
    assert(!realtime_enabled());

    /* Holding both opens the menu; heating keeps its state. */
    realtime_enable(1);
    top = 5;
    ui_input(BUTTON_EVENT_BOTH_HOLD);
    assert(screen == MENU && selection == ITEM_KP && top == 0 && realtime_enabled());
    assert(!ui_home() && !ui_editing());

    /* + moves down, - moves up, both wrap and keep the cursor visible. */
    for (n = 0; n < ITEM_COUNT; ++n) {
        assert(selection == n && selection >= top && selection < top + ROWS);
        ui_input(n & 1 ? BUTTON_EVENT_LEFT_REPEAT : BUTTON_EVENT_LEFT_RELEASE);
    }
    assert(selection == ITEM_KP && top == 0);
    ui_input(BUTTON_EVENT_RIGHT_RELEASE);
    assert(selection == ITEM_EXIT && top == ITEM_COUNT - ROWS);
    ui_input(BUTTON_EVENT_RIGHT_REPEAT);
    assert(selection == ITEM_MODE && top == ITEM_COUNT - ROWS);

    /* Each editable row edits exactly its own setting; both short confirms. */
    for (n = 0; n < sizeof edit_cases / sizeof edit_cases[0]; ++n) {
        seed(300, 350, 1);
        screen = MENU;
        select_item(edit_cases[n].item);
        ui_input(BUTTON_EVENT_BOTH_TAP);
        assert(screen == EDIT && ui_editing() && selection == edit_cases[n].item);
        memcpy(before, values, sizeof before);
        ui_input(BUTTON_EVENT_RIGHT_RELEASE);
        for (item = 0; item < SET_COUNT; ++item)
            assert(values[item] == before[item] - (item == (unsigned)edit_cases[n].field));
        ui_input(BUTTON_EVENT_LEFT_REPEAT);
        assert(!memcmp(before, values, sizeof before));
        ui_input(BUTTON_EVENT_BOTH_TAP);
        assert(screen == MENU && selection == edit_cases[n].item && !toast);

        /* A changed value confirmed: kept, and the saved notice shows. */
        ui_input(BUTTON_EVENT_BOTH_TAP);
        ui_input(BUTTON_EVENT_RIGHT_RELEASE);
        ui_input(BUTTON_EVENT_BOTH_TAP);
        assert(screen == MENU && toast == 2);
        assert(values[edit_cases[n].field] == before[edit_cases[n].field] - 1);

        /* A changed value cancelled: restored. */
        ui_input(BUTTON_EVENT_BOTH_TAP);
        assert(screen == EDIT && edit_backup == before[edit_cases[n].field] - 1 && !toast);
        ui_input(BUTTON_EVENT_LEFT_REPEAT | BUTTON_EVENT_FAST);
        assert(values[edit_cases[n].field] != edit_backup);
        ui_input(BUTTON_EVENT_BOTH_HOLD);
        assert(screen == MENU && values[edit_cases[n].field] == before[edit_cases[n].field] - 1);
    }

    /* Display toggles in place; Exit and a long press return home. */
    seed(300, 350, 1);
    screen = MENU;
    select_item(ITEM_MODE);
    ui_input(BUTTON_EVENT_BOTH_TAP);
    assert(screen == MENU && settings_get(SET_MODE) == 1);
    ui_input(BUTTON_EVENT_BOTH_TAP);
    assert(screen == MENU && settings_get(SET_MODE) == 0);
    select_item(ITEM_EXIT);
    realtime_enable(1);
    memcpy(before, values, sizeof before);
    ui_input(BUTTON_EVENT_BOTH_TAP);
    assert(ui_home() && realtime_enabled() && !memcmp(before, values, sizeof before));
    ui_input(BUTTON_EVENT_BOTH_HOLD);
    ui_input(BUTTON_EVENT_BOTH_HOLD);
    assert(ui_home() && realtime_enabled());
    realtime_enable(0);

    /* An out-of-range cursor never edits or opens anything. */
    seed(300, 350, 1);
    memcpy(before, values, sizeof before);
    for (n = ITEM_COUNT; n <= UINT8_MAX; ++n) {
        screen = EDIT;
        selection = n;
        ui_input(BUTTON_EVENT_LEFT_RELEASE);
        assert(!memcmp(before, values, sizeof before) && screen == MENU);
        selection = n;
        ui_input(BUTTON_EVENT_BOTH_TAP);
        assert(screen == MENU && selection == n);
        screen = EDIT;
        ui_render(0);
        assert(screen == EDIT);
    }

    /* Random gestures keep the state machine and settings within range. */
    seed(300, 350, 1);
    screen = HOME;
    selection = top = 0;
    for (n = 0; n < 40000; ++n) {
        static const uint8_t gestures[] = {
            BUTTON_EVENT_LEFT_RELEASE, BUTTON_EVENT_RIGHT_RELEASE,
            BUTTON_EVENT_BOTH_TAP,     BUTTON_EVENT_BOTH_HOLD,
            BUTTON_EVENT_LEFT_REPEAT,  BUTTON_EVENT_RIGHT_REPEAT | BUTTON_EVENT_FAST,
            BUTTON_EVENT_ALL_RELEASED};
        ui_input(gestures[(n * 17u + n / 7) % 7]);
        assert(screen <= EDIT && selection < ITEM_COUNT);
        assert(selection >= top && selection < top + ROWS);
        for (item = 0; item < SET_COUNT; ++item)
            assert(values[item] >= descriptors[item].min && values[item] <= descriptors[item].max);
        if (n % 97 == 0)
            ui_render(n & 1);
    }
    screen = HOME;
    toast = 0;
    realtime_enable(0);
    reset_realtime();
}

static void test_release_persistence(void) {
    uint8_t keys;
    unsigned n, target_erases;
    reset_realtime();
    seed(300, 350, 1);
    screen = HOME;
    pending_button_events = BUTTON_EVENT_ALL_RELEASED;
    single_release_pending = 0;
    single_hold_ticks[0] = single_hold_ticks[1] = both_hold_ticks = 0;
    both_gesture = was_pressed = 0;
    gesture_blocked = 1;
    adc_temperature = 1000;

    /* Startup release commits a load-time target clamp exactly once. */
    seed(351, 350, 1);
    target_erases = erases[0];
    keys = run_home();
    assert(keys == BUTTON_EVENT_ALL_RELEASED && settings_dirty());
    run_persistence(keys);
    assert(!settings_dirty() && erases[0] == target_erases + 1);
    buttons_tick(0);
    keys = run_home();
    assert(!keys);
    run_persistence(keys);
    assert(erases[0] == target_erases + 1);
    seed(300, 350, 1);

    buttons_tick(1);
    buttons_tick(0);
    keys = run_home();
    assert(keys == (BUTTON_EVENT_LEFT_RELEASE | BUTTON_EVENT_ALL_RELEASED));
    assert(rendered_target == 300 && settings_get(SET_TARGET) == 301 && settings_dirty());
    assert(!buttons_take());
    run_persistence(keys);
    assert(!settings_dirty() && eeprom[0] == 45 && eeprom[1] == 1);

    /* Accumulated target release plus long entry must save on the new page. */
    buttons_tick(1);
    buttons_tick(0);
    for (n = 0; n < 1000; ++n)
        buttons_tick(3);
    keys = run_home();
    assert(keys == (BUTTON_EVENT_LEFT_RELEASE | BUTTON_EVENT_BOTH_HOLD));
    assert(screen == MENU && rendered_screen == HOME && settings_dirty());
    run_persistence(keys);
    assert(settings_dirty());
    buttons_tick(0);
    keys = run_settings();
    assert(keys == BUTTON_EVENT_ALL_RELEASED && rendered_screen == MENU);
    run_persistence(keys);
    assert(!settings_dirty() && settings_get(SET_TARGET) == 302);

    /* An open edit is not committed on release; confirming it is. */
    screen = MENU;
    select_item(ITEM_KI);
    buttons_tick(1);
    buttons_tick(3);
    buttons_tick(0);
    keys = run_settings();
    assert(keys == (BUTTON_EVENT_BOTH_TAP | BUTTON_EVENT_ALL_RELEASED) && ui_editing());
    run_persistence(keys);
    buttons_tick(2);
    buttons_tick(0);
    keys = run_settings();
    assert(settings_get(SET_KI) == 19 && settings_dirty() && ui_editing());
    assert(!buttons_take());
    run_persistence(keys);
    assert(settings_dirty() && eeprom[0x204] == 20);
    buttons_tick(1);
    buttons_tick(3);
    buttons_tick(0);
    keys = run_settings();
    assert(!ui_editing() && toast == 2);
    run_persistence(keys);
    assert(!settings_dirty() && eeprom[0x204] == 19);

    /* A cancelled edit restores the value and commits nothing new. */
    buttons_tick(1);
    buttons_tick(3);
    buttons_tick(0);
    run_persistence(run_settings());
    buttons_tick(1);
    buttons_tick(0);
    run_persistence(run_settings());
    assert(settings_get(SET_KI) == 20 && ui_editing());
    for (n = 0; n < 1000; ++n)
        buttons_tick(3);
    buttons_tick(0);
    keys = run_settings();
    assert(!ui_editing() && settings_get(SET_KI) == 19);
    run_persistence(keys);
    assert(eeprom[0x204] == 19);

    /* Partial release while another button is held must not commit. */
    screen = HOME;
    for (n = 0; n < 500; ++n)
        buttons_tick(1);
    buttons_tick(3);
    buttons_tick(1);
    keys = run_home();
    assert(keys == (BUTTON_EVENT_RIGHT_RELEASE | BUTTON_EVENT_LEFT_REPEAT));
    run_persistence(keys);
    assert(settings_dirty());
    buttons_tick(0);
    keys = run_home();
    run_persistence(keys);
    assert(!settings_dirty() && settings_get(SET_TARGET) == 302);

    /* A settings-to-home transition forwards its release, not a second take. */
    settings_edit(SET_MODE, 1);
    screen = MENU;
    select_item(ITEM_EXIT);
    buttons_tick(1);
    buttons_tick(3);
    buttons_tick(0);
    keys = run_settings();
    assert(keys == (BUTTON_EVENT_BOTH_TAP | BUTTON_EVENT_ALL_RELEASED));
    assert(ui_home() && rendered_screen == HOME);
    run_persistence(keys);
    assert(!settings_dirty() && eeprom[0x600] == 1 && !buttons_take());

    /* Entry and its final release can also coalesce into the same snapshot. */
    buttons_tick(1);
    buttons_tick(0);
    for (n = 0; n < 1000; ++n)
        buttons_tick(3);
    buttons_tick(0);
    keys = run_home();
    assert(keys ==
           (BUTTON_EVENT_LEFT_RELEASE | BUTTON_EVENT_BOTH_HOLD | BUTTON_EVENT_ALL_RELEASED));
    assert(screen == MENU && rendered_screen == HOME && settings_dirty());
    run_persistence(keys);
    assert(!settings_dirty() && settings_get(SET_TARGET) == 303);

    /* Invalid samples leave both snapshots untouched and cannot trigger a save. */
    screen = HOME;
    settings_edit(SET_TARGET, 1);
    pending_button_events = BUTTON_EVENT_LEFT_RELEASE | BUTTON_EVENT_ALL_RELEASED;
    events = REALTIME_PID | REALTIME_GRAPH;
    adc_temperature = 0;
    n = displays;
    keys = run_home();
    run_persistence(keys);
    assert(!keys && fault && !heat && displays == n && settings_dirty());
    assert(pending_button_events == (BUTTON_EVENT_LEFT_RELEASE | BUTTON_EVENT_ALL_RELEASED));
    assert(events == (REALTIME_PID | REALTIME_GRAPH));
    adc_temperature = 1000;
}

/* Detached sensor through the real loop: full power, no rise, fault in a minute. */
/* One controller period with the main loop sampling 30 times. */
static void run_second(void) {
    unsigned k;
    for (k = 0; k < 30 && !fault; ++k) {
        ticks(k < 29 ? 33 : 43);
        run_home();
    }
}

static void test_runaway(void) {
    unsigned n;
    uint16_t code = adc_for_temperature(40);
    reset_realtime();
    seed(300, 350, 1);
    pid_reset();
    protect_reset();
    screen = HOME;
    primed = 0;
    fault_reason = REALTIME_FAULT_SENSOR;
    adc_temperature = code;
    adc_reference = 1477;
    realtime_enable(1);
    for (n = 0; n < 100 && !fault; ++n)
        run_second();
    assert(fault && !heat && n >= 60 && n <= 63);
    assert(realtime_fault_reason() == REALTIME_FAULT_HEATING);
    /* With the same conditions but a rising plate, no fault. */
    reset_realtime();
    pid_reset();
    protect_reset();
    primed = 0;
    realtime_enable(1);
    for (n = 0; n < 200; ++n) {
        adc_temperature = adc_for_temperature(40 + n / 10);
        run_second();
        assert(!fault);
    }
    reset_realtime();
    fault_reason = REALTIME_FAULT_SENSOR;
    adc_temperature = 1000;
    primed = 0;
    realtime_enable(0);
}

static void test_pipeline(void) {
    reset_realtime();
    seed(300, 350, 1);
    pid_reset();
    screen = HOME;
    primed = 0;
    pending_button_events = was_pressed = single_release_pending = 0;
    both_gesture = gesture_blocked = 0;
    adc_temperature = 1000;
    adc_reference = 1477;
    stalled_low = 0;
    startup_step = extended = 0;
    integration = 1;
    heat = 1; // Startup must clear the latch before configuring push-pull.
    if (!setjmp(pipeline_done))
        firmware_main();
    assert(integration == 5 && !verify_resume);
    integration = 0;
}

int main(void) {
    test_settings();
    test_pid();
    test_buttons();
    test_protect();
    test_realtime();
    test_measurements();
    test_rendering();
    test_ui();
    test_release_persistence();
    test_runaway();
    test_pipeline();
    puts("Application tests passed: settings, PID, buttons, protection, realtime, measurements, UI");
    return 0;
}
