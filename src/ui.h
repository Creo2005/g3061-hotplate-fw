#ifndef UI_H
#define UI_H
#include <stdint.h>
uint8_t ui_home(void);
void ui_input(uint8_t events);
void ui_render(uint8_t graph_tick);
/* An edit is open: settings must not be committed until it is confirmed. */
uint8_t ui_editing(void);
void ui_fault(uint8_t reason);
#endif
