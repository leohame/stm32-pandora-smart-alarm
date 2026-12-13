#ifndef RTC_CLOCK_H
#define RTC_CLOCK_H

#include <stdint.h>
#include <stdbool.h>

typedef struct {
    uint16_t year;   /* e.g. 2026 */
    uint8_t  month;  /* 1..12 */
    uint8_t  day;    /* 1..31 */
    uint8_t  weekday;/* 1=Mon..7=Sun */
    uint8_t  hour;   /* 0..23 */
    uint8_t  minute; /* 0..59 */
    uint8_t  second; /* 0..59 */
} DateTime_t;

#define ALARM_MAX_COUNT 4U

typedef enum {
    ALM_MODE_DAILY = 0,
    ALM_MODE_WEEKDAYS = 1,
    ALM_MODE_INTERVAL = 2
} AlarmRepeatMode_t;

typedef struct {
    uint8_t  hour;          /* 0..23 */
    uint8_t  min;           /* 0..59 */
    uint8_t  enabled;       /* 0/1 */
    uint8_t  repeat_mode;   /* AlarmRepeatMode_t */
    uint8_t  weekday_mask;  /* bit0=Mon .. bit6=Sun */
    uint8_t  interval_days; /* 1..30: ring every X days */
    uint16_t anchor_day;    /* days since 2000-01-01 */
} AlarmSlot_t;

typedef struct {
    AlarmSlot_t alarms[ALARM_MAX_COUNT];
    uint8_t  active_alarm;   /* 0..ALARM_MAX_COUNT-1 (for quick UI edit) */
    uint8_t  vib_level;      /* 0..3 */
    uint8_t  beep_mode;      /* 0..3 */
    uint8_t  beep_type;      /* 0=Active, 1=Passive */
    uint8_t  tilt_steps;     /* 1..4 */
    uint8_t  btn_dismiss_en; /* 1=allow WK_UP dismiss in test */
} AlarmConfig_t;

void RTC_Clock_Init(void);
bool RTC_Clock_IsLSE(void);
void RTC_Clock_Get(DateTime_t *dt);
void RTC_Clock_Set(const DateTime_t *dt);
uint32_t RTC_Clock_GetSubSecond(void);
uint16_t RTC_DaysSince2000(uint16_t y, uint8_t m, uint8_t d);

void Config_Load(AlarmConfig_t *cfg);
void Config_Save(const AlarmConfig_t *cfg);
void Config_PrepareSlotAnchor(AlarmSlot_t *slot, const DateTime_t *now);

#endif /* RTC_CLOCK_H */
