#include "rtc_clock.h"
#include "stm32l4xx_hal.h"

#define BKP_MAGIC_VAL  0xA55A1234U

static RTC_HandleTypeDef hrtc;
static bool using_lse = false;

static uint8_t calc_weekday(uint16_t y, uint8_t m, uint8_t d)
{
    /* Tomohiko Sakamoto's algorithm -> returns 1(Mon)..7(Sun) */
    static const uint8_t t[] = {0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4};
    if (m < 3U) y--;
    uint8_t w = (uint8_t)((y + y / 4U - y / 100U + y / 400U + t[m - 1U] + d) % 7U);
    return (w == 0U) ? 7U : w;
}

void RTC_Clock_Init(void)
{
    RCC_OscInitTypeDef osc = {0};
    RCC_PeriphCLKInitTypeDef pclk = {0};

    __HAL_RCC_PWR_CLK_ENABLE();
    HAL_PWR_EnableBkUpAccess();

    /* Try LSE (32.768 kHz crystal on PC14/PC15) first */
    osc.OscillatorType = RCC_OSCILLATORTYPE_LSE;
    osc.LSEState = RCC_LSE_ON;
    osc.PLL.PLLState = RCC_PLL_NONE;
    if (HAL_RCC_OscConfig(&osc) == HAL_OK) {
        pclk.PeriphClockSelection = RCC_PERIPHCLK_RTC;
        pclk.RTCClockSelection = RCC_RTCCLKSOURCE_LSE;
        HAL_RCCEx_PeriphCLKConfig(&pclk);
        using_lse = true;
    } else {
        /* Fallback to LSI so firmware never hangs if LSE crystal missing */
        osc.OscillatorType = RCC_OSCILLATORTYPE_LSI;
        osc.LSIState = RCC_LSI_ON;
        HAL_RCC_OscConfig(&osc);
        pclk.PeriphClockSelection = RCC_PERIPHCLK_RTC;
        pclk.RTCClockSelection = RCC_RTCCLKSOURCE_LSI;
        HAL_RCCEx_PeriphCLKConfig(&pclk);
        using_lse = false;
    }

    __HAL_RCC_RTC_ENABLE();

    hrtc.Instance = RTC;
    hrtc.Init.HourFormat = RTC_HOURFORMAT_24;
    hrtc.Init.AsynchPrediv = 127;
    hrtc.Init.SynchPrediv = using_lse ? 255 : 249;
    hrtc.Init.OutPut = RTC_OUTPUT_DISABLE;
    hrtc.Init.OutPutRemap = RTC_OUTPUT_REMAP_NONE;
    hrtc.Init.OutPutPolarity = RTC_OUTPUT_POLARITY_HIGH;
    hrtc.Init.OutPutType = RTC_OUTPUT_TYPE_OPENDRAIN;
    HAL_RTC_Init(&hrtc);

    /* Initialize default date/time if backup domain was reset */
    if (HAL_RTCEx_BKUPRead(&hrtc, RTC_BKP_DR0) != BKP_MAGIC_VAL) {
        DateTime_t def_dt = {2026, 12, 11, 5, 8, 0, 0};
        RTC_Clock_Set(&def_dt);
    }
}

bool RTC_Clock_IsLSE(void)
{
    return using_lse;
}

void RTC_Clock_Get(DateTime_t *dt)
{
    RTC_TimeTypeDef t = {0};
    RTC_DateTypeDef d = {0};
    HAL_RTC_GetTime(&hrtc, &t, RTC_FORMAT_BIN);
    HAL_RTC_GetDate(&hrtc, &d, RTC_FORMAT_BIN);

    dt->hour = t.Hours;
    dt->minute = t.Minutes;
    dt->second = t.Seconds;
    dt->year = (uint16_t)(2000U + d.Year);
    dt->month = d.Month;
    dt->day = d.Date;
    dt->weekday = d.WeekDay;
}

void RTC_Clock_Set(const DateTime_t *dt)
{
    RTC_TimeTypeDef t = {0};
    RTC_DateTypeDef d = {0};

    t.Hours = dt->hour % 24U;
    t.Minutes = dt->minute % 60U;
    t.Seconds = dt->second % 60U;
    t.DayLightSaving = RTC_DAYLIGHTSAVING_NONE;
    t.StoreOperation = RTC_STOREOPERATION_RESET;
    HAL_RTC_SetTime(&hrtc, &t, RTC_FORMAT_BIN);

    d.Year = (uint8_t)((dt->year >= 2000U) ? (dt->year - 2000U) : 26U);
    d.Month = (dt->month >= 1U && dt->month <= 12U) ? dt->month : 1U;
    d.Date = (dt->day >= 1U && dt->day <= 31U) ? dt->day : 1U;
    d.WeekDay = calc_weekday(2000U + d.Year, d.Month, d.Date);
    HAL_RTC_SetDate(&hrtc, &d, RTC_FORMAT_BIN);
}

uint32_t RTC_Clock_GetSubSecond(void)
{
    return (uint32_t)(RTC->SSR);
}

void Config_Load(AlarmConfig_t *cfg)
{
    if (HAL_RTCEx_BKUPRead(&hrtc, RTC_BKP_DR0) != BKP_MAGIC_VAL) {
        cfg->alarm_hour = 8;
        cfg->alarm_min = 30;
        cfg->alarm_enabled = 1;
        cfg->vib_level = 2;       /* MID */
        cfg->beep_mode = 2;       /* STD */
        cfg->beep_type = 0;       /* ACTIVE */
        cfg->tilt_steps = 3;      /* 3 random directions */
        cfg->btn_dismiss_en = 1;  /* Test button dismiss enabled */
        Config_Save(cfg);
        return;
    }

    uint32_t r1 = HAL_RTCEx_BKUPRead(&hrtc, RTC_BKP_DR1);
    uint32_t r2 = HAL_RTCEx_BKUPRead(&hrtc, RTC_BKP_DR2);

    cfg->alarm_hour     = (uint8_t)(r1 & 0xFFU);
    cfg->alarm_min      = (uint8_t)((r1 >> 8) & 0xFFU);
    cfg->alarm_enabled  = (uint8_t)((r1 >> 16) & 0xFFU);
    cfg->vib_level      = (uint8_t)((r1 >> 24) & 0xFFU);
    cfg->beep_mode      = (uint8_t)(r2 & 0xFFU);
    cfg->beep_type      = (uint8_t)((r2 >> 8) & 0xFFU);
    cfg->tilt_steps     = (uint8_t)((r2 >> 16) & 0xFFU);
    cfg->btn_dismiss_en = (uint8_t)((r2 >> 24) & 0xFFU);

    if (cfg->alarm_hour > 23) cfg->alarm_hour = 8;
    if (cfg->alarm_min > 59) cfg->alarm_min = 30;
    if (cfg->vib_level > 3) cfg->vib_level = 2;
    if (cfg->beep_mode > 3) cfg->beep_mode = 2;
    if (cfg->beep_type > 1) cfg->beep_type = 0;
    if (cfg->tilt_steps < 1 || cfg->tilt_steps > 4) cfg->tilt_steps = 3;
    cfg->alarm_enabled = cfg->alarm_enabled ? 1U : 0U;
    cfg->btn_dismiss_en = cfg->btn_dismiss_en ? 1U : 0U;
}

void Config_Save(const AlarmConfig_t *cfg)
{
    uint32_t r1 = ((uint32_t)cfg->alarm_hour)
                | ((uint32_t)cfg->alarm_min << 8)
                | ((uint32_t)cfg->alarm_enabled << 16)
                | ((uint32_t)cfg->vib_level << 24);
    uint32_t r2 = ((uint32_t)cfg->beep_mode)
                | ((uint32_t)cfg->beep_type << 8)
                | ((uint32_t)cfg->tilt_steps << 16)
                | ((uint32_t)cfg->btn_dismiss_en << 24);

    HAL_RTCEx_BKUPWrite(&hrtc, RTC_BKP_DR0, BKP_MAGIC_VAL);
    HAL_RTCEx_BKUPWrite(&hrtc, RTC_BKP_DR1, r1);
    HAL_RTCEx_BKUPWrite(&hrtc, RTC_BKP_DR2, r2);
}
