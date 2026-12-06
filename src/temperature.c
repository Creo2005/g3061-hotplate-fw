#include "temperature.h"

/* PT100 to ground, 500 ohm pull-up to the ADC reference supply.
 * Ratiometric divider, so R/R0 = 5*adc / (4096 - adc).
 * IEC 60751 positive branch: R/R0 = 1 + A*t + B*t^2,
 * A = 0.0039083, B = -0.0000005775.
 *
 * Curve sampled every 32 ADC codes and stored in tenths of a degree
 * (the first node, -0.3 C, is stored as 0). Interpolating tenths and then
 * rounding to whole degrees keeps the error within -0.5 to +0.8 C over the
 * whole range; the 128-code whole-degree table it replaces reached +2.4 C.
 * Regenerate with the IEC 60751 formula above if the divider changes.
 *
 * The last node is one code past the valid range. It exists only so the
 * top interval is a full 32 wide; it is never used as a base index.
 */

#define ADC_FIRST_NODE 682u  /* first sampled code, 0 C */
#define ADC_LAST_VALID 1449u /* last code that still leaves a node above it */
#define NODE_SPACING 32u     /* ADC codes between table entries */

static const __code uint16_t temperature_tenths[25] = {
    0,    143,  291,  444,  600,  760,  924,  1092, 1265, 1442, 1623, 1810, 2001,
    2198, 2401, 2609, 2823, 3043, 3270, 3504, 3746, 3994, 4251, 4517, 4791,
};

uint16_t temperature_from_adc(uint16_t adc) {
    uint16_t offset, index, fraction, delta, temp;

    /* Reject out of range. An open sensor reads near 4095, a shorted one 0. */
    if (adc < ADC_FIRST_NODE || adc > ADC_LAST_VALID) {
        return TEMPERATURE_INVALID;
    }

    /* Locate the reading: which interval, and how far into it. */
    offset = adc - ADC_FIRST_NODE;    /* 0..767 */
    index = offset / NODE_SPACING;    /* 0..23  */
    fraction = offset % NODE_SPACING; /* 0..31  */

    /* Straight-line interpolation between the two nodes, in tenths.
     * Adding half the divisor rounds to nearest instead of down.
     * Largest delta is 274, so the numerator stays under 8510. */
    temp = temperature_tenths[index];
    delta = temperature_tenths[index + 1u] - temp;
    temp += (delta * fraction + NODE_SPACING / 2u) / NODE_SPACING;
    temp = (temp + 5u) / 10u;

    return temp;
}
