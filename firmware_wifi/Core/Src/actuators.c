#include "actuators.h"
#include "board_pins.h"

static TIM_HandleTypeDef htim2;  /* Onboard TC214B Motor PWM (PA0=CH1, PA1=CH2) */
static TIM_HandleTypeDef htim4;  /* Optional External Servo PWM (PD12=CH1) */
static LPTIM_HandleTypeDef hlptim1; /* Optional Passive Buzzer 2.7kHz on PB2 */

static bool alarm_running = false;
static uint32_t preview_until_ms = 0;
static VibLevel_t cur_vib = VIB_MID;
static BeepMode_t cur_beep = BEEP_STD;
static BeepType_t cur_btype = BEEPTYPE_ACTIVE;
static BeepType_t active_hw_btype = BEEPTYPE_ACTIVE;
static bool beep_pin_is_on = false;

static void motor_set_signed_duty(int16_t duty_pct)
{
    if (duty_pct > 100) duty_pct = 100;
    if (duty_pct < -100) duty_pct = -100;

    uint32_t arr = __HAL_TIM_GET_AUTORELOAD(&htim2);
    if (duty_pct > 0) {
        uint32_t ccr = ((uint32_t)duty_pct * (arr + 1U)) / 100U;
        __HAL_TIM_SET_COMPARE(&htim2, TIM_CHANNEL_1, 0U);
        __HAL_TIM_SET_COMPARE(&htim2, TIM_CHANNEL_2, ccr);
    } else if (duty_pct < 0) {
        uint32_t ccr = ((uint32_t)(-duty_pct) * (arr + 1U)) / 100U;
        __HAL_TIM_SET_COMPARE(&htim2, TIM_CHANNEL_1, ccr);
        __HAL_TIM_SET_COMPARE(&htim2, TIM_CHANNEL_2, 0U);
    } else {
        __HAL_TIM_SET_COMPARE(&htim2, TIM_CHANNEL_1, 0U);
        __HAL_TIM_SET_COMPARE(&htim2, TIM_CHANNEL_2, 0U);
    }
}

void Servo_SetAngle(int8_t deg)
{
    if (deg < -90) deg = -90;
    if (deg > 90) deg = 90;
    /* Map -90..+90 to 500..2500 us */
    uint32_t pulse_us = (uint32_t)(1500 + ((int32_t)deg * 1000) / 90);
    __HAL_TIM_SET_COMPARE(&htim4, TIM_CHANNEL_1, pulse_us);
}

static void buzzer_configure_mode(BeepType_t btype)
{
    if (btype == active_hw_btype) return;
    GPIO_InitTypeDef gpio = {0};

    if (btype == BEEPTYPE_PASSIVE) {
        HAL_LPTIM_PWM_Stop(&hlptim1);
        gpio.Pin = BEEP_PIN;
        gpio.Mode = GPIO_MODE_AF_PP;
        gpio.Pull = GPIO_NOPULL;
        gpio.Speed = GPIO_SPEED_FREQ_LOW;
        gpio.Alternate = GPIO_AF1_LPTIM1;
        HAL_GPIO_Init(BEEP_PORT, &gpio);
    } else {
        HAL_LPTIM_PWM_Stop(&hlptim1);
        HAL_GPIO_WritePin(BEEP_PORT, BEEP_PIN, GPIO_PIN_RESET);
        gpio.Pin = BEEP_PIN;
        gpio.Mode = GPIO_MODE_OUTPUT_PP;
        gpio.Pull = GPIO_NOPULL;
        gpio.Speed = GPIO_SPEED_FREQ_LOW;
        HAL_GPIO_Init(BEEP_PORT, &gpio);
    }
    active_hw_btype = btype;
    beep_pin_is_on = false;
}

static void buzzer_set(bool on)
{
    if (on == beep_pin_is_on) return;
    beep_pin_is_on = on;
    if (active_hw_btype == BEEPTYPE_PASSIVE) {
        if (on) {
            HAL_LPTIM_PWM_Start(&hlptim1, 1850U, 925U); /* ~2.7 kHz */
        } else {
            HAL_LPTIM_PWM_Stop(&hlptim1);
        }
    } else {
        HAL_GPIO_WritePin(BEEP_PORT, BEEP_PIN, on ? GPIO_PIN_SET : GPIO_PIN_RESET);
    }
}

void RGB_Set(bool r, bool g, bool b)
{
    HAL_GPIO_WritePin(LED_R_PORT, LED_R_PIN, r ? GPIO_PIN_RESET : GPIO_PIN_SET);
    HAL_GPIO_WritePin(LED_G_PORT, LED_G_PIN, g ? GPIO_PIN_RESET : GPIO_PIN_SET);
    HAL_GPIO_WritePin(LED_B_PORT, LED_B_PIN, b ? GPIO_PIN_RESET : GPIO_PIN_SET);
}

void Actuators_Init(void)
{
    GPIO_InitTypeDef gpio = {0};
    TIM_OC_InitTypeDef oc = {0};
    RCC_PeriphCLKInitTypeDef pclk = {0};

    __HAL_RCC_GPIOA_CLK_ENABLE();
    __HAL_RCC_GPIOB_CLK_ENABLE();
    __HAL_RCC_GPIOD_CLK_ENABLE();
    __HAL_RCC_GPIOE_CLK_ENABLE();
    __HAL_RCC_TIM2_CLK_ENABLE();
    __HAL_RCC_TIM4_CLK_ENABLE();
    __HAL_RCC_LPTIM1_CLK_ENABLE();

    /* RGB LEDs (PE7/8/9, active LOW -> init OFF) */
    HAL_GPIO_WritePin(GPIOE, LED_R_PIN | LED_G_PIN | LED_B_PIN, GPIO_PIN_SET);
    gpio.Pin = LED_R_PIN | LED_G_PIN | LED_B_PIN;
    gpio.Mode = GPIO_MODE_OUTPUT_PP;
    gpio.Pull = GPIO_NOPULL;
    gpio.Speed = GPIO_SPEED_FREQ_LOW;
    HAL_GPIO_Init(GPIOE, &gpio);

    /* Buzzer PB2 (init GPIO output OFF) */
    HAL_GPIO_WritePin(BEEP_PORT, BEEP_PIN, GPIO_PIN_RESET);
    gpio.Pin = BEEP_PIN;
    HAL_GPIO_Init(BEEP_PORT, &gpio);

    /* LPTIM1 clocked by PCLK1 (80 MHz / 16 = 5 MHz -> 1850 = 2.70 kHz) */
    pclk.PeriphClockSelection = RCC_PERIPHCLK_LPTIM1;
    pclk.Lptim1ClockSelection = RCC_LPTIM1CLKSOURCE_PCLK1;
    HAL_RCCEx_PeriphCLKConfig(&pclk);

    hlptim1.Instance = LPTIM1;
    hlptim1.Init.Clock.Source = LPTIM_CLOCKSOURCE_APBCLOCK_LPOSC;
    hlptim1.Init.Clock.Prescaler = LPTIM_PRESCALER_DIV16;
    hlptim1.Init.Trigger.Source = LPTIM_TRIGSOURCE_SOFTWARE;
    hlptim1.Init.OutputPolarity = LPTIM_OUTPUTPOLARITY_HIGH;
    hlptim1.Init.UpdateMode = LPTIM_UPDATE_IMMEDIATE;
    hlptim1.Init.CounterSource = LPTIM_COUNTERSOURCE_INTERNAL;
    HAL_LPTIM_Init(&hlptim1);

    /* TIM2: Onboard Motor TC214B PA0(CH1), PA1(CH2) at 20 kHz */
    gpio.Pin = MOTOR_B_PIN | MOTOR_A_PIN;
    gpio.Mode = GPIO_MODE_AF_PP;
    gpio.Pull = GPIO_NOPULL;
    gpio.Speed = GPIO_SPEED_FREQ_HIGH;
    gpio.Alternate = GPIO_AF1_TIM2;
    HAL_GPIO_Init(MOTOR_PORT, &gpio);

    htim2.Instance = TIM2;
    htim2.Init.Prescaler = 0;
    htim2.Init.CounterMode = TIM_COUNTERMODE_UP;
    htim2.Init.Period = 3999; /* 80MHz / 4000 = 20kHz */
    htim2.Init.ClockDivision = TIM_CLOCKDIVISION_DIV1;
    htim2.Init.AutoReloadPreload = TIM_AUTORELOAD_PRELOAD_ENABLE;
    HAL_TIM_PWM_Init(&htim2);

    oc.OCMode = TIM_OCMODE_PWM1;
    oc.Pulse = 0;
    oc.OCPolarity = TIM_OCPOLARITY_HIGH;
    oc.OCFastMode = TIM_OCFAST_DISABLE;
    HAL_TIM_PWM_ConfigChannel(&htim2, &oc, TIM_CHANNEL_1);
    HAL_TIM_PWM_ConfigChannel(&htim2, &oc, TIM_CHANNEL_2);
    HAL_TIM_PWM_Start(&htim2, TIM_CHANNEL_1);
    HAL_TIM_PWM_Start(&htim2, TIM_CHANNEL_2);

    /* TIM4: Optional External Servo PD12(CH1) at 50 Hz */
    gpio.Pin = SERVO_PIN;
    gpio.Mode = GPIO_MODE_AF_PP;
    gpio.Pull = GPIO_NOPULL;
    gpio.Speed = GPIO_SPEED_FREQ_HIGH;
    gpio.Alternate = GPIO_AF2_TIM4;
    HAL_GPIO_Init(SERVO_PORT, &gpio);

    htim4.Instance = TIM4;
    htim4.Init.Prescaler = 79;    /* 80MHz / 80 = 1MHz */
    htim4.Init.CounterMode = TIM_COUNTERMODE_UP;
    htim4.Init.Period = 19999;    /* 20ms = 50Hz */
    htim4.Init.ClockDivision = TIM_CLOCKDIVISION_DIV1;
    htim4.Init.AutoReloadPreload = TIM_AUTORELOAD_PRELOAD_ENABLE;
    HAL_TIM_PWM_Init(&htim4);

    oc.Pulse = 1500; /* Center 0 deg */
    HAL_TIM_PWM_ConfigChannel(&htim4, &oc, TIM_CHANNEL_1);
    HAL_TIM_PWM_Start(&htim4, TIM_CHANNEL_1);
}

void Actuators_SetAlarmActive(bool active, VibLevel_t vib, BeepMode_t beep, BeepType_t btype)
{
    alarm_running = active;
    cur_vib = vib;
    cur_beep = beep;
    cur_btype = btype;
    buzzer_configure_mode(btype);
    if (!active && preview_until_ms == 0) {
        Actuators_StopAll();
    }
}

void Actuators_TriggerPreview(VibLevel_t vib, BeepMode_t beep, BeepType_t btype, uint32_t duration_ms)
{
    cur_vib = vib;
    cur_beep = beep;
    cur_btype = btype;
    buzzer_configure_mode(btype);
    preview_until_ms = HAL_GetTick() + duration_ms;
}

void Actuators_StopAll(void)
{
    alarm_running = false;
    preview_until_ms = 0;
    motor_set_signed_duty(0);
    Servo_SetAngle(0);
    buzzer_set(false);
    RGB_Set(false, false, false);
}

void Actuators_Update(uint32_t now_ms)
{
    bool running = alarm_running;
    if (!running && preview_until_ms != 0) {
        if ((int32_t)(preview_until_ms - now_ms) > 0) {
            running = true;
        } else {
            preview_until_ms = 0;
            Actuators_StopAll();
            return;
        }
    }

    if (!running) {
        return;
    }

    /* 1. Motor vibration & servo sweep pattern */
    if (cur_vib == VIB_OFF) {
        motor_set_signed_duty(0);
        Servo_SetAngle(0);
    } else if (cur_vib == VIB_LOW) {
        uint32_t p = now_ms % 600U;
        if (p < 180U) {
            motor_set_signed_duty(50);
            Servo_SetAngle(25);
        } else {
            motor_set_signed_duty(0);
            Servo_SetAngle(-25);
        }
    } else if (cur_vib == VIB_MID) {
        uint32_t p = now_ms % 600U;
        if (p < 180U) {
            motor_set_signed_duty(75);
            Servo_SetAngle(50);
        } else if (p < 220U) {
            motor_set_signed_duty(0);
        } else if (p < 400U) {
            motor_set_signed_duty(-75);
            Servo_SetAngle(-50);
        } else {
            motor_set_signed_duty(0);
        }
    } else { /* VIB_HIGH */
        uint32_t p = now_ms % 320U;
        if (p < 130U) {
            motor_set_signed_duty(100);
            Servo_SetAngle(85);
        } else if (p < 160U) {
            motor_set_signed_duty(0);
        } else if (p < 290U) {
            motor_set_signed_duty(-100);
            Servo_SetAngle(-85);
        } else {
            motor_set_signed_duty(0);
        }
    }

    /* 2. Buzzer cadence */
    bool beep_on = false;
    if (cur_beep == BEEP_GENTLE) {
        beep_on = ((now_ms % 1000U) < 120U);
    } else if (cur_beep == BEEP_STD) {
        uint32_t p = now_ms % 1000U;
        beep_on = (p < 110U) || (p >= 220U && p < 330U);
    } else if (cur_beep == BEEP_URGENT) {
        beep_on = ((now_ms % 220U) < 110U);
    }
    buzzer_set(beep_on);

    /* 3. RGB Strobe during alarm */
    if (alarm_running) {
        uint32_t s = (now_ms / 180U) % 2U;
        if (s == 0U) RGB_Set(true, false, false);
        else         RGB_Set(false, false, true);
    }
}
