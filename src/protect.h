#ifndef PROTECT_H
#define PROTECT_H
#include <stdint.h>

#define PROTECT_FULL_DUTY 950       /* of 1000 */
#define PROTECT_MIN_CENTIVOLTS 1500 /* 15 V: below this weak heating is expected */
#define PROTECT_MAX_TEMP 120        /* C */
#define PROTECT_MIN_RISE 5          /* C */
#define PROTECT_WINDOW 60           /* controller periods (seconds) */

void protect_reset(void);
/* Call once per controller period with the duty just published.
 * Returns 1 when the heater should be shut down. */
uint8_t protect_step(uint16_t duty, uint16_t centivolts, uint16_t temperature);
#endif
