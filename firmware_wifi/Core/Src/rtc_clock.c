#include "rtc_clock.h"
#include "stm32l4xx_hal.h"

#define BKP_MAGIC_VAL  0xA55C1234U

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

uint16_t RTC_DaysSince2000(uint16_t y, uint8_t m, uint8_t d)
{
    int yy = (int)y - (m <= 2U ? 1 : 0);
    int era = (yy >= 0 ? yy : yy - 399) / 400;
    int yoe = yy - era * 400;
    int doy = (153 * ((int)m + (m > 2U ? -3 : 9)) + 2) / 5 + (int)d - 1;
    int doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    int days = era * 146097 + doe - 719468;
    int d2k = days - 10957;
    return (d2k > 0) ? (uint16_t)d2k : 0U;
}

void Config_PrepareSlotAnchor(AlarmSlot_t *slot, const DateTime_t *now)
{
    if (slot->interval_days < 1U || slot->interval_days > 30U) slot->interval_days = 2U;
    uint16_t today = RTC_DaysSince2000(now->year, now->month, now->day);
    uint16_t cur_m = (uint16_t)(now->hour * 60U + now->minute);
    uint16_t alm_m = (uint16_t)(slot->hour * 60U + slot->min);
    slot->anchor_day = (cur_m < alm_m) ? today : (uint16_t)(today + 1U);
}

void Config_Load(AlarmConfig_t *cfg)
{
    if (HAL_RTCEx_BKUPRead(&hrtc, RTC_BKP_DR0) != BKP_MAGIC_VAL) {
        DateTime_t now;
        RTC_Clock_Get(&now);
        static const uint8_t def_h[ALARM_MAX_COUNT]  = {8, 12, 18, 22};
        static const uint8_t def_m[ALARM_MAX_COUNT]  = {30, 30, 30, 0};
        static const uint8_t def_en[ALARM_MAX_COUNT] = {1, 0, 0, 0};
        static const uint8_t def_rm[ALARM_MAX_COUNT] = {ALM_MODE_DAILY, ALM_MODE_DAILY, ALM_MODE_WEEKDAYS, ALM_MODE_INTERVAL};
        for (uint8_t i = 0; i < ALARM_MAX_COUNT; i++) {
            cfg->alarms[i].hour = def_h[i];
            cfg->alarms[i].min = def_m[i];
            cfg->alarms[i].enabled = def_en[i];
            cfg->alarms[i].repeat_mode = def_rm[i];
            cfg->alarms[i].weekday_mask = 0x1FU;
            cfg->alarms[i].interval_days = 2U;
            Config_PrepareSlotAnchor(&cfg->alarms[i], &now);
        }
        cfg->active_alarm = 0U;
        cfg->vib_level = 2U;       /* MID */
        cfg->beep_mode = 2U;       /* STD */
        cfg->beep_type = 0U;       /* ACTIVE */
        cfg->tilt_steps = 3U;      /* 3 random directions */
        cfg->btn_dismiss_en = 1U;  /* Test button dismiss enabled */
        Config_Save(cfg);
        return;
    }

    uint32_t r1 = HAL_RTCEx_BKUPRead(&hrtc, RTC_BKP_DR1);
    uint32_t r2 = HAL_RTCEx_BKUPRead(&hrtc, RTC_BKP_DR2);
    cfg->vib_level      = (uint8_t)(r1 & 0xFFU);
    cfg->beep_mode      = (uint8_t)((r1 >> 8) & 0xFFU);
    cfg->beep_type      = (uint8_t)((r1 >> 16) & 0xFFU);
    cfg->tilt_steps     = (uint8_t)((r1 >> 24) & 0xFFU);
    cfg->btn_dismiss_en = (uint8_t)(r2 & 0xFFU) ? 1U : 0U;
    cfg->active_alarm   = (uint8_t)((r2 >> 8) & 0xFFU);

    if (cfg->vib_level > 3U) cfg->vib_level = 2U;
    if (cfg->beep_mode > 3U) cfg->beep_mode = 2U;
    if (cfg->beep_type > 1U) cfg->beep_type = 0U;
    if (cfg->tilt_steps < 1U || cfg->tilt_steps > 4U) cfg->tilt_steps = 3U;
    if (cfg->active_alarm >= ALARM_MAX_COUNT) cfg->active_alarm = 0U;

    for (uint32_t i = 0; i < ALARM_MAX_COUNT; i++) {
        uint32_t ra = HAL_RTCEx_BKUPRead(&hrtc, RTC_BKP_DR3 + 2U * i);
        uint32_t rb = HAL_RTCEx_BKUPRead(&hrtc, RTC_BKP_DR4 + 2U * i);
        AlarmSlot_t *s = &cfg->alarms[i];
        s->hour          = (uint8_t)(ra & 0xFFU);
        s->min           = (uint8_t)((ra >> 8) & 0xFFU);
        s->enabled       = ((ra >> 16) & 0xFFU) ? 1U : 0U;
        s->repeat_mode   = (uint8_t)((ra >> 24) & 0xFFU);
        s->weekday_mask  = (uint8_t)(rb & 0x7FU);
        s->interval_days = (uint8_t)((rb >> 8) & 0xFFU);
        s->anchor_day    = (uint16_t)((rb >> 16) & 0xFFFFU);

        if (s->hour > 23U) s->hour = 8U;
        if (s->min > 59U) s->min = 30U;
        if (s->repeat_mode > ALM_MODE_INTERVAL) s->repeat_mode = ALM_MODE_DAILY;
        if (s->weekday_mask == 0U) s->weekday_mask = 0x1FU;
        if (s->interval_days < 1U || s->interval_days > 30U) s->interval_days = 2U;
    }
}

void Config_Save(const AlarmConfig_t *cfg)
{
    uint32_t r1 = ((uint32_t)cfg->vib_level)
                | ((uint32_t)cfg->beep_mode << 8)
                | ((uint32_t)cfg->beep_type << 16)
                | ((uint32_t)cfg->tilt_steps << 24);
    uint32_t r2 = ((uint32_t)(cfg->btn_dismiss_en ? 1U : 0U))
                | ((uint32_t)cfg->active_alarm << 8);

    HAL_RTCEx_BKUPWrite(&hrtc, RTC_BKP_DR0, BKP_MAGIC_VAL);
    HAL_RTCEx_BKUPWrite(&hrtc, RTC_BKP_DR1, r1);
    HAL_RTCEx_BKUPWrite(&hrtc, RTC_BKP_DR2, r2);

    for (uint32_t i = 0; i < ALARM_MAX_COUNT; i++) {
        const AlarmSlot_t *s = &cfg->alarms[i];
        uint32_t ra = ((uint32_t)s->hour)
                    | ((uint32_t)s->min << 8)
                    | ((uint32_t)(s->enabled ? 1U : 0U) << 16)
                    | ((uint32_t)s->repeat_mode << 24);
        uint32_t rb = ((uint32_t)(s->weekday_mask & 0x7FU))
                    | ((uint32_t)s->interval_days << 8)
                    | ((uint32_t)s->anchor_day << 16);
        HAL_RTCEx_BKUPWrite(&hrtc, RTC_BKP_DR3 + 2U * i, ra);
        HAL_RTCEx_BKUPWrite(&hrtc, RTC_BKP_DR4 + 2U * i, rb);
    }
}
