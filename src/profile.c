#include "profile.h"
#include "settings.h"

/* Reflow profile runner, stepped once per controller period (one second).
 *
 *   PREHEAT  target ramps from the start temperature to the preheat
 *            temperature over the preheat time, then waits (at most
 *            PROFILE_WAIT_LIMIT s) until the plate is within 5 C of it
 *   SOAK     target ramps from preheat to soak temperature over the soak time
 *   REFLOW   target is the peak; waits (at most PROFILE_WAIT_LIMIT s) until
 *            the plate is within PROFILE_PEAK_BAND of it
 *   PEAK     holds the peak for the peak time
 *   COOL     heater off until the plate is below PROFILE_COOL_END
 *   DONE     finished; shown until the next start or stop
 *
 * Every target is capped at the configured maximum temperature. */

static uint8_t stage = PROFILE_IDLE, number;
static uint16_t seconds, stage_seconds, start, target;
static uint8_t peak_missed;

static uint16_t param(uint8_t which) {
    return settings_get(SET_P1_PRE_T + (number - 1) * PROFILE_PARAMS + which);
}

/* from + (to - from) * t / span, for either direction. */
static uint16_t ramp(uint16_t from, uint16_t to, uint16_t t, uint16_t span) {
    if (!span || t >= span)
        return to;
    if (to >= from)
        return from + (uint16_t)((uint32_t)(to - from) * t / span);
    return from - (uint16_t)((uint32_t)(from - to) * t / span);
}

static void enter(uint8_t next) {
    stage = next;
    stage_seconds = 0;
}

void profile_start(uint8_t profile, uint16_t temperature) {
    if (profile < 1 || profile > PROFILE_COUNT) {
        stage = PROFILE_IDLE;
        return;
    }
    number = profile;
    start = temperature;
    seconds = 0;
    peak_missed = 0;
    enter(PROFILE_PREHEAT);
    target = start;
}

void profile_stop(void) {
    stage = PROFILE_IDLE;
}

void profile_tick(uint16_t temperature) {
    uint16_t limit = settings_get(SET_MAX), pre, soak, peak;
    if (stage == PROFILE_IDLE || stage == PROFILE_DONE)
        return;
    pre = param(PROFILE_PRE_T);
    soak = param(PROFILE_SOAK_T);
    peak = param(PROFILE_PEAK_T);
    ++seconds;
    ++stage_seconds;
    switch (stage) {
    case PROFILE_PREHEAT:
        target = ramp(start < pre ? start : pre, pre, stage_seconds, param(PROFILE_PRE_S));
        if (stage_seconds >= param(PROFILE_PRE_S) &&
            (temperature + 5 >= pre || stage_seconds >= param(PROFILE_PRE_S) + PROFILE_WAIT_LIMIT))
            enter(PROFILE_SOAK);
        break;
    case PROFILE_SOAK:
        target = ramp(pre, soak, stage_seconds, param(PROFILE_SOAK_S));
        if (stage_seconds >= param(PROFILE_SOAK_S))
            enter(PROFILE_REFLOW);
        break;
    case PROFILE_REFLOW:
        target = peak;
        if (temperature + PROFILE_PEAK_BAND >= peak) {
            enter(PROFILE_PEAK);
        } else if (stage_seconds >= PROFILE_WAIT_LIMIT) {
            peak_missed = 1;
            enter(PROFILE_PEAK);
        }
        break;
    case PROFILE_PEAK:
        target = peak;
        if (stage_seconds >= param(PROFILE_PEAK_S))
            enter(PROFILE_COOL);
        break;
    case PROFILE_COOL:
        target = 0;
        if (temperature < PROFILE_COOL_END)
            enter(PROFILE_DONE);
        break;
    }
    if (target > limit)
        target = limit;
}

uint8_t profile_stage(void) {
    return stage;
}

uint8_t profile_running(void) {
    return stage != PROFILE_IDLE && stage != PROFILE_DONE;
}

uint8_t profile_heating(void) {
    return stage >= PROFILE_PREHEAT && stage <= PROFILE_PEAK;
}

uint8_t profile_number(void) {
    return number;
}

uint16_t profile_target(void) {
    return target;
}

uint16_t profile_seconds(void) {
    return seconds;
}

uint8_t profile_peak_missed(void) {
    return peak_missed;
}
