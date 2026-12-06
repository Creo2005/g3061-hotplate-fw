#include "board.h"
#include "fw_exti.h"
#include "timer0.h"
#include "ADC.h"
#include "oled.h"
#include "settings.h"
#include "measurements.h"
#include "pid.h"
#include "buttons.h"
#include "realtime.h"
#include "ui.h"
#include "protect.h"
#include "profile.h"

INTERRUPT(timer0, EXTI_VectTimer0) {
    realtime_tick();
    buttons_tick((!key0 ? 1 : 0) | (!key1 ? 2 : 0));
}

static void update_controller(uint8_t events) {
    int16_t error;
    uint16_t duty, target;
    /* A running reflow profile moves the target and ends the heating. */
    if ((events & REALTIME_PID) && profile_running()) {
        profile_tick(measurements_temperature());
        if (!profile_heating() && realtime_enabled())
            realtime_enable(0);
    }
    if (realtime_enabled() && ((events & REALTIME_PID) || realtime_needs_reset())) {
        if (realtime_needs_reset()) {
            pid_reset();
            protect_reset();
        }
        target = profile_heating() ? profile_target() : settings_get(SET_TARGET);
        error = (int16_t)target - (int16_t)measurements_temperature();
        duty = pid_step(error, settings_get(SET_KP), settings_get(SET_KI), settings_get(SET_KD));
        realtime_publish(duty);
        if ((events & REALTIME_PID) &&
            protect_step(duty, measurements_voltage_centivolts(), measurements_temperature()))
            realtime_fault_heating();
    }
}

static uint8_t run_home(void) {
    uint8_t events, keys;
    if (!measurements_sample())
        return 0;
    events = realtime_take();
    update_controller(events);
    ui_render(events & REALTIME_GRAPH);
    keys = buttons_take();
    ui_input(keys);
    return keys;
}

/* Menus keep measuring and controlling: heating continues while editing. */
static uint8_t run_settings(void) {
    uint8_t events, keys;
    if (!measurements_sample())
        return 0;
    events = realtime_take();
    update_controller(events);
    keys = buttons_take();
    ui_input(keys);
    ui_render(events & REALTIME_GRAPH);
    return keys;
}

static void run_fault(void) {
    ui_fault(realtime_fault_reason());
    while (1) {
    } // Faults require a power cycle, not another button gesture.
}

static void run_persistence(uint8_t keys) {
    /* Input must create dirty state before this one-shot release is handled. */
    /* An open edit is committed only after it is confirmed. */
    if ((keys & BUTTON_EVENT_ALL_RELEASED) && settings_dirty() && !ui_editing()) {
        realtime_pause();
        settings_commit();
        pid_reset();
        realtime_resume();
        // The next home iteration measures and computes before publication.
    }
}

void main(void) {
    uint8_t bgv_high, bgv_low, keys;
    /* Set the off latch before enabling the heater's push-pull driver. */
    heat = 0;
    EXTI_Global_SetIntState(HAL_State_OFF);
    /* bgv_crtclear retains these bytes; copy before any calls use the stack. */
    bgv_high = IDATA_BYTE(0xEF);
    bgv_low = IDATA_BYTE(0xF0);
    GPIO_P3_SetMode(HEATER_PIN, GPIO_Mode_Output_PP);
    SFRX_ON(); // Extended-register access stays enabled globally.
    measurements_init(((uint16_t)bgv_high << 8) | bgv_low);
    settings_load();
    GPIO_P1_SetMode(SUPPLY_ADC_PIN | TEMPERATURE_ADC_PIN, GPIO_Mode_Input_HIP);
    key0 = key1 = 1;
    GPIO_P3_SetMode(BUTTON_PINS, GPIO_Mode_InOut_OD);
    adc_init();
    OLED_Init();
    Timer0Init();
    EXTI_Global_SetIntState(HAL_State_ON);
    measurements_sample();
    while (1) {
        if (realtime_faulted())
            run_fault();
        keys = ui_home() ? run_home() : run_settings();
        run_persistence(keys);
    }
}
