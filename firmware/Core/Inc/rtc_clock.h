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

typedef struct {
    uint8_t  alarm_hour;
    uint8_t  alarm_min;
    uint8_t  alarm_enabled;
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

void Config_Load(AlarmConfig_t *cfg);
void Config_Save(const AlarmConfig_t *cfg);

#endif /* RTC_CLOCK_H */
