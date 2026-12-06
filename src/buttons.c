#include "board.h"
#include "buttons.h"

/* 1 ms ticks. */
#define HOLD_TICKS 500   /* single press becomes a hold */
#define REPEAT_TICKS 200 /* then repeats 5 times a second */
#define FAST_TICKS 2500  /* and from here repeats carry BUTTON_EVENT_FAST */
#define BOTH_HOLD_TICKS 1000
/* Hold counters wrap back by a multiple of REPEAT_TICKS, keeping the phase. */
#define WRAP_TICKS 60000u
#define WRAP_BY 50000u

#if (WRAP_BY % REPEAT_TICKS) || (WRAP_TICKS - WRAP_BY < FAST_TICKS)
#error Hold counter wrap must keep the repeat phase and the fast state
#endif

static uint16_t single_hold_ticks[2], both_hold_ticks;
static uint8_t single_release_pending;
static volatile uint8_t pending_button_events = BUTTON_EVENT_ALL_RELEASED;
/* A gesture held across startup must not enable the heater on release. */
static __BIT both_gesture, gesture_blocked = 1, was_pressed;

void buttons_tick(uint8_t pressed) {
    uint8_t n, mask;
    uint16_t ticks;
    if (!pressed) {
        if (was_pressed)
            pending_button_events |= BUTTON_EVENT_ALL_RELEASED;
        was_pressed = 0;
        if (!gesture_blocked) {
            if (both_gesture)
                pending_button_events |= BUTTON_EVENT_BOTH_TAP;
            else
                pending_button_events |= single_release_pending;
        }
        single_hold_ticks[0] = single_hold_ticks[1] = both_hold_ticks = 0;
        single_release_pending = 0;
        both_gesture = gesture_blocked = 0;
        return;
    }
    was_pressed = 1;
    pending_button_events &= ~BUTTON_EVENT_ALL_RELEASED;
    if (gesture_blocked)
        return;
    if (pressed == 3 && single_hold_ticks[0] < HOLD_TICKS && single_hold_ticks[1] < HOLD_TICKS) {
        both_gesture = 1;
        single_release_pending = 0;
        single_hold_ticks[0] = single_hold_ticks[1] = 0;
        if (both_hold_ticks < BOTH_HOLD_TICKS)
            ++both_hold_ticks;
        if (both_hold_ticks == BOTH_HOLD_TICKS) {
            pending_button_events |= BUTTON_EVENT_BOTH_HOLD;
            gesture_blocked = 1;
        }
        return;
    }
    if (both_gesture)
        return;
    for (n = 0; n < 2; ++n) {
        mask = 1 << n;
        if (pressed & mask) {
            ticks = ++single_hold_ticks[n];
            if (ticks >= WRAP_TICKS)
                ticks = single_hold_ticks[n] -= WRAP_BY;
            if (ticks < HOLD_TICKS) {
                single_release_pending |= mask;
            } else {
                /* A hold repeats instead of producing a release step. */
                single_release_pending &= ~mask;
                if ((ticks - HOLD_TICKS) % REPEAT_TICKS == 0)
                    pending_button_events |=
                        (n ? BUTTON_EVENT_RIGHT_REPEAT : BUTTON_EVENT_LEFT_REPEAT) |
                        (ticks >= FAST_TICKS ? BUTTON_EVENT_FAST : 0);
            }
        } else {
            if (single_release_pending & mask) {
                pending_button_events |= mask;
                single_release_pending &= ~mask;
            }
            single_hold_ticks[n] = 0;
        }
    }
}

uint8_t buttons_take(void) {
    uint8_t saved = EA, result;
    EA = 0;
    result = pending_button_events;
    pending_button_events = 0;
    EA = saved;
    return result;
}
