#include "protect.h"

/* Detached-sensor guard: if the heater runs near full power from a healthy
 * supply while the reading stays below PROTECT_MAX_TEMP and does not rise by
 * PROTECT_MIN_RISE within PROTECT_WINDOW controller periods, the sensor is
 * not measuring the plate. Above that temperature the plate may simply be at
 * the limit of the heater's power, so the check is not applied there. */

static uint8_t periods;
static uint16_t start_temperature;

void protect_reset(void) {
    periods = 0;
}

uint8_t protect_step(uint16_t duty, uint16_t centivolts, uint16_t temperature) {
    if (duty < PROTECT_FULL_DUTY || centivolts < PROTECT_MIN_CENTIVOLTS ||
        temperature >= PROTECT_MAX_TEMP) {
        periods = 0;
        return 0;
    }
    if (!periods || temperature >= start_temperature + PROTECT_MIN_RISE) {
        start_temperature = temperature;
        periods = 1;
        return 0;
    }
    if (++periods > PROTECT_WINDOW) {
        periods = 0;
        return 1;
    }
    return 0;
}
