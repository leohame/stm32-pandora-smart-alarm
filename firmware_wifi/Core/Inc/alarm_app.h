#ifndef ALARM_APP_H
#define ALARM_APP_H

#include <stdint.h>
#include <stdbool.h>
#include "rtc_clock.h"

typedef enum {
    APP_STATE_HOME = 0,
    APP_STATE_SET,
    APP_STATE_RINGING,
    APP_STATE_DISMISSED_MSG,
    APP_STATE_COUNTDOWN,
    APP_STATE_STOPWATCH
} AppState_t;

typedef enum {
    CD_IDLE = 0,
    CD_RUN = 1,
    CD_PAUSE = 2,
    CD_DONE = 3
} CdState_t;

typedef enum {
    SW_IDLE = 0,
    SW_RUN = 1,
    SW_PAUSE = 2
} SwState_t;

typedef enum {
    TILT_LEFT = 0,
    TILT_RIGHT = 1,
    TILT_FWD = 2,
    TILT_BACK = 3
} TiltDir_t;

void AlarmApp_Init(void);
void AlarmApp_Tick(uint32_t now_ms);

/* Remote PC & Wi-Fi control hooks */
AppState_t AlarmApp_GetState(void);
const AlarmConfig_t* AlarmApp_GetConfig(void);
void AlarmApp_ApplyConfig(const AlarmConfig_t *new_cfg, bool preview_actuators);
void AlarmApp_TriggerAlarm(bool is_test);
void AlarmApp_DismissAlarm(const char *reason);
uint8_t AlarmApp_GetChallengeStep(void);
uint8_t AlarmApp_GetChallengeTotal(void);
TiltDir_t AlarmApp_GetCurrentTargetDir(void);
void AlarmApp_NotifyPcActivity(uint32_t now_ms);

void AlarmApp_CdSet(uint32_t sec);
void AlarmApp_CdStart(void);
void AlarmApp_CdPause(void);
void AlarmApp_CdReset(void);
void AlarmApp_CdStopAlert(void);
CdState_t AlarmApp_GetCdState(void);
uint32_t AlarmApp_GetCdRemSec(void);
uint32_t AlarmApp_GetCdSetSec(void);

void AlarmApp_SwStart(void);
void AlarmApp_SwPause(void);
void AlarmApp_SwReset(void);
void AlarmApp_SwLap(void);
SwState_t AlarmApp_GetSwState(void);
uint32_t AlarmApp_GetSwElapsedMs(void);

#endif /* ALARM_APP_H */
