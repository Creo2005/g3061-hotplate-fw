#ifndef BUTTONS_H
#define BUTTONS_H
#include <stdint.h>
/* LEFT is P3.2, physically to the right of USB-C ("+"); RIGHT is P3.3 ("-"). */
#define BUTTON_EVENT_LEFT_RELEASE 1 /* short press, released before the hold time */
#define BUTTON_EVENT_RIGHT_RELEASE 2
#define BUTTON_EVENT_BOTH_TAP 4
#define BUTTON_EVENT_BOTH_HOLD 8    /* both held for one second */
#define BUTTON_EVENT_LEFT_REPEAT 16 /* held: after 0.5 s, then every 0.2 s */
#define BUTTON_EVENT_RIGHT_REPEAT 32
#define BUTTON_EVENT_ALL_RELEASED 64
#define BUTTON_EVENT_FAST 128 /* with a repeat, after 2.5 s of holding */
/* tick is ISR-only; take consumes all pending events in one byte.
 * ALL_RELEASED is initially pending, then one-shot on release. A new press
 * cancels an unconsumed ALL_RELEASED so persistence cannot use a stale release. */
/* pressed bits: bit 0 = LEFT, bit 1 = RIGHT. */
void buttons_tick(uint8_t pressed);
uint8_t buttons_take(void);
#endif
