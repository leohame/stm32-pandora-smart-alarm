#ifndef BUTTONS_H
#define BUTTONS_H

#include <stdint.h>
#include <stdbool.h>

typedef enum {
    BTN_KEY0 = 0,
    BTN_KEY1 = 1,
    BTN_KEY2 = 2,
    BTN_WKUP = 3,
    BTN_COUNT = 4
} ButtonId_t;

typedef enum {
    BTN_EV_NONE = 0,
    BTN_EV_SHORT,
    BTN_EV_LONG
} ButtonEvent_t;

void Buttons_Init(void);
void Buttons_Update(uint32_t now_ms);
ButtonEvent_t Buttons_PopEvent(ButtonId_t id);
bool Buttons_PopComboK1K2(void);
bool Buttons_PopComboK0K1(void);
bool Buttons_IsDown(ButtonId_t id);
bool Buttons_PopRepeat(ButtonId_t id, uint32_t now_ms);

#endif /* BUTTONS_H */
