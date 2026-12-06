#ifndef PROFILE_H
#define PROFILE_H
#include <stdint.h>

#define PROFILE_COUNT 2
/* Parameters of one profile, in settings order from SET_P1_PRE_T. */
#define PROFILE_PRE_T 0  /* preheat temperature, C */
#define PROFILE_PRE_S 1  /* preheat ramp time, s */
#define PROFILE_SOAK_T 2 /* soak end temperature, C */
#define PROFILE_SOAK_S 3 /* soak time, s */
#define PROFILE_PEAK_T 4 /* peak temperature, C */
#define PROFILE_PEAK_S 5 /* time held at peak, s */
#define PROFILE_PARAMS 6

#define PROFILE_IDLE 0
#define PROFILE_PREHEAT 1
#define PROFILE_SOAK 2
#define PROFILE_REFLOW 3
#define PROFILE_PEAK 4
#define PROFILE_COOL 5
#define PROFILE_DONE 6

#define PROFILE_WAIT_LIMIT 180 /* s to reach preheat or peak before moving on */
#define PROFILE_PEAK_BAND 3    /* C below peak that counts as reached */
#define PROFILE_COOL_END 50    /* C at which cooling is finished */

/* profile is 1..PROFILE_COUNT; others leave the runner idle. */
void profile_start(uint8_t profile, uint16_t temperature);
void profile_stop(void);
/* Once per controller period with the measured plate temperature. */
void profile_tick(uint16_t temperature);
uint8_t profile_stage(void);
uint8_t profile_running(void); /* PREHEAT..COOL */
uint8_t profile_heating(void); /* PREHEAT..PEAK: heater should be enabled */
uint8_t profile_number(void);
uint16_t profile_target(void);
uint16_t profile_seconds(void);
uint8_t profile_peak_missed(void);
#endif
