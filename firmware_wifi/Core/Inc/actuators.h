#ifndef ACTUATORS_H
#define ACTUATORS_H

#include <stdint.h>
#include <stdbool.h>

typedef enum {
    VIB_OFF = 0,
    VIB_LOW = 1,
    VIB_MID = 2,
    VIB_HIGH = 3
} VibLevel_t;

typedef enum {
    BEEP_OFF = 0,
    BEEP_GENTLE = 1,
    BEEP_STD = 2,
    BEEP_URGENT = 3
} BeepMode_t;

typedef enum {
    BEEPTYPE_ACTIVE = 0,  /* DC HIGH/LOW on PB2 */
    BEEPTYPE_PASSIVE = 1  /* 2.7 kHz LPTIM1 PWM on PB2 */
} BeepType_t;

void Actuators_Init(void);
void Actuators_SetAlarmActive(bool active, VibLevel_t vib, BeepMode_t beep, BeepType_t btype);
void Actuators_TriggerPreview(VibLevel_t vib, BeepMode_t beep, BeepType_t btype, uint32_t duration_ms);
void Actuators_StopAll(void);
void Actuators_Update(uint32_t now_ms);

/* Direct RGB LED control (active LOW internally) */
void RGB_Set(bool r, bool g, bool b);

/* Direct servo angle helper (-90..+90 deg on PD12) */
void Servo_SetAngle(int8_t deg);

#endif /* ACTUATORS_H */
