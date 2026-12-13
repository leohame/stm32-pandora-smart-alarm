#include "buttons.h"
#include "board_pins.h"

#define DEBOUNCE_MS      25U
#define LONG_PRESS_MS    750U
#define REPEAT_START_MS  450U
#define REPEAT_PERIOD_MS 120U

typedef struct {
    GPIO_TypeDef *port;
    uint16_t pin;
    GPIO_PinState active;
    uint8_t stable_down;
    uint8_t last_raw_down;
    uint8_t long_fired;
    uint32_t change_ms;
    uint32_t down_ms;
    uint32_t last_rep_ms;
    ButtonEvent_t pending;
} BtnState_t;

typedef struct {
    ButtonId_t a;
    ButtonId_t b;
    bool latched;
    bool pending;
} ComboState_t;

static BtnState_t btns[BTN_COUNT];
static ComboState_t combos[2] = {
    {BTN_KEY1, BTN_KEY2, false, false}, /* 0: K1+K2 (Settings) */
    {BTN_KEY0, BTN_KEY1, false, false}, /* 1: K0+K1 (Countdown/Stopwatch) */
};

void Buttons_Init(void)
{
    GPIO_InitTypeDef gpio = {0};
    __HAL_RCC_GPIOC_CLK_ENABLE();
    __HAL_RCC_GPIOD_CLK_ENABLE();

    gpio.Pin = KEY0_PIN | KEY1_PIN | KEY2_PIN;
    gpio.Mode = GPIO_MODE_INPUT;
    gpio.Pull = GPIO_PULLUP;
    HAL_GPIO_Init(GPIOD, &gpio);

    gpio.Pin = WKUP_PIN;
    gpio.Mode = GPIO_MODE_INPUT;
    gpio.Pull = GPIO_PULLDOWN;
    HAL_GPIO_Init(WKUP_PORT, &gpio);

    btns[BTN_KEY0] = (BtnState_t){KEY0_PORT, KEY0_PIN, GPIO_PIN_RESET, 0, 0, 0, 0, 0, 0, BTN_EV_NONE};
    btns[BTN_KEY1] = (BtnState_t){KEY1_PORT, KEY1_PIN, GPIO_PIN_RESET, 0, 0, 0, 0, 0, 0, BTN_EV_NONE};
    btns[BTN_KEY2] = (BtnState_t){KEY2_PORT, KEY2_PIN, GPIO_PIN_RESET, 0, 0, 0, 0, 0, 0, BTN_EV_NONE};
    btns[BTN_WKUP] = (BtnState_t){WKUP_PORT, WKUP_PIN, GPIO_PIN_SET,   0, 0, 0, 0, 0, 0, BTN_EV_NONE};
}

void Buttons_Update(uint32_t now_ms)
{
    for (int i = 0; i < BTN_COUNT; i++) {
        BtnState_t *b = &btns[i];
        uint8_t raw = (HAL_GPIO_ReadPin(b->port, b->pin) == b->active) ? 1U : 0U;

        if (raw != b->last_raw_down) {
            b->last_raw_down = raw;
            b->change_ms = now_ms;
        }

        if ((now_ms - b->change_ms) >= DEBOUNCE_MS && raw != b->stable_down) {
            b->stable_down = raw;
            if (raw) {
                b->down_ms = now_ms;
                b->last_rep_ms = now_ms;
                b->long_fired = 0;
            } else {
                if (!b->long_fired) {
                    b->pending = BTN_EV_SHORT;
                }
            }
        }

        if (b->stable_down && !b->long_fired && (now_ms - b->down_ms) >= LONG_PRESS_MS) {
            b->long_fired = 1;
            b->pending = BTN_EV_LONG;
        }
    }

    for (int i = 0; i < 2; i++) {
        ComboState_t *c = &combos[i];
        if (btns[c->a].stable_down && btns[c->b].stable_down) {
            if (!c->latched) {
                c->latched = true;
                c->pending = true;
                btns[c->a].long_fired = 1;
                btns[c->a].pending = BTN_EV_NONE;
                btns[c->b].long_fired = 1;
                btns[c->b].pending = BTN_EV_NONE;
            }
        } else if (!btns[c->a].stable_down && !btns[c->b].stable_down) {
            c->latched = false;
        }
    }
}

ButtonEvent_t Buttons_PopEvent(ButtonId_t id)
{
    if (id >= BTN_COUNT) return BTN_EV_NONE;
    ButtonEvent_t ev = btns[id].pending;
    btns[id].pending = BTN_EV_NONE;
    return ev;
}

static bool pop_combo_idx(int idx)
{
    bool v = combos[idx].pending;
    combos[idx].pending = false;
    return v;
}

bool Buttons_PopComboK1K2(void) { return pop_combo_idx(0); }
bool Buttons_PopComboK0K1(void) { return pop_combo_idx(1); }

bool Buttons_IsDown(ButtonId_t id)
{
    if (id >= BTN_COUNT) return false;
    return btns[id].stable_down != 0U;
}

bool Buttons_PopRepeat(ButtonId_t id, uint32_t now_ms)
{
    if (id >= BTN_COUNT || combos[0].latched || combos[1].latched) return false;
    BtnState_t *b = &btns[id];
    if (!b->stable_down) return false;
    if ((now_ms - b->down_ms) < REPEAT_START_MS) return false;
    if ((now_ms - b->last_rep_ms) >= REPEAT_PERIOD_MS) {
        b->last_rep_ms = now_ms;
        return true;
    }
    return false;
}
