#ifndef SETTINGS_H
#define SETTINGS_H
#include <stdint.h>

typedef enum {
    SET_TARGET,
    SET_KP,
    SET_KI,
    SET_KD,
    SET_MAX,
    SET_MIN,
    SET_MODE,
    SET_CAL,
    SET_OFFSET,
    SET_PROFILE,
    SET_P1_PRE_T,
    SET_P1_PRE_S,
    SET_P1_SOAK_T,
    SET_P1_SOAK_S,
    SET_P1_PEAK_T,
    SET_P1_PEAK_S,
    SET_P2_PRE_T,
    SET_P2_PRE_S,
    SET_P2_SOAK_T,
    SET_P2_SOAK_S,
    SET_P2_PEAK_T,
    SET_P2_PEAK_S,
    SET_COUNT
} Setting;
void settings_load(void);
uint16_t settings_get(Setting field);
void settings_edit(Setting field, int8_t direction);
/* Current editable range of a setting, including cross-setting limits. */
void settings_limits(Setting field, uint16_t *low, uint16_t *high);
/* Set a value directly (for cancelling an edit); clamped to its limits. */
void settings_set(Setting field, uint16_t value);
/* Temperature offset is stored biased: value - SETTING_OFFSET_ZERO degrees. */
#define SETTING_OFFSET_ZERO 30
/* Calibration defaults, measured on the author's plate with solder melting
 * points (Sn63Pb37 183 C, Sn42Bi58 138 C). Flashing erases the EEPROM, so
 * these come back after every update; recalibrate other plates from the menu. */
#define SETTING_CAL_DEFAULT 980
#define SETTING_OFFSET_DEFAULT (SETTING_OFFSET_ZERO + 2)
/* Caller must pause realtime before committing and resume afterward. */
uint8_t settings_dirty(void);
void settings_commit(void);
#endif
