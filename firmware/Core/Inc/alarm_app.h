#ifndef ALARM_APP_H
#define ALARM_APP_H

#include <stdint.h>
#include <stdbool.h>
#include "rtc_clock.h"

typedef enum {
    APP_STATE_HOME = 0,
    APP_STATE_SET,
    APP_STATE_RINGING,
    APP_STATE_DISMISSED_MSG
} AppState_t;

typedef enum {
    TILT_LEFT = 0,
    TILT_RIGHT = 1,
    TILT_FWD = 2,
    TILT_BACK = 3
} TiltDir_t;

void AlarmApp_Init(void);
void AlarmApp_Tick(uint32_t now_ms);

/* Remote PC control hooks */
AppState_t AlarmApp_GetState(void);
const AlarmConfig_t* AlarmApp_GetConfig(void);
void AlarmApp_ApplyConfig(const AlarmConfig_t *new_cfg, bool preview_actuators);
void AlarmApp_TriggerAlarm(bool is_test);
void AlarmApp_DismissAlarm(const char *reason);
uint8_t AlarmApp_GetChallengeStep(void);
uint8_t AlarmApp_GetChallengeTotal(void);
TiltDir_t AlarmApp_GetCurrentTargetDir(void);
void AlarmApp_NotifyPcActivity(uint32_t now_ms);

#endif /* ALARM_APP_H */
