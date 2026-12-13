#include "pc_remote.h"
#include "alarm_app.h"
#include "rtc_clock.h"
#include "icm20608.h"
#include "actuators.h"
#include "usart.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

#define RX_BUF_SIZE 256U

static volatile uint8_t rx_ring[RX_BUF_SIZE];
static volatile uint16_t rx_head = 0;
static volatile uint16_t rx_tail = 0;

static char cmd_line[128];
static uint8_t cmd_len = 0;
static uint32_t last_telemetry_ms = 0;

void PcRemote_Init(void)
{
    __HAL_UART_ENABLE_IT(&huart1, UART_IT_RXNE);
}

void PcRemote_RxByteISR(uint8_t byte)
{
    uint16_t next = (uint16_t)((rx_head + 1U) % RX_BUF_SIZE);
    if (next != rx_tail) {
        rx_ring[rx_head] = byte;
        rx_head = next;
    }
}

void PcRemote_SendStatus(void)
{
    DateTime_t dt;
    RTC_Clock_Get(&dt);
    const AlarmConfig_t *cfg = AlarmApp_GetConfig();
    const IMU_Data_t *imu = ICM_GetData();

    int roll_x10 = (int)(imu->roll_deg * 10.0f);
    int pitch_x10 = (int)(imu->pitch_deg * 10.0f);
    int temp_x10 = (int)(imu->temp_c * 10.0f);

    char out[240];
    int n = snprintf(out, sizeof(out),
        "{\"time\":\"%04u-%02u-%02u %02u:%02u:%02u\",\"alarm\":\"%02u:%02u\",\"alm_en\":%u,"
        "\"vib\":%u,\"beep\":%u,\"btype\":%u,\"steps\":%u,\"btn_en\":%u,"
        "\"state\":%u,\"step\":%u,\"total\":%u,\"dir\":%u,"
        "\"roll\":%d.%d,\"pitch\":%d.%d,\"temp\":%d.%d,\"imu\":%u,\"lse\":%u}\r\n",
        dt.year, dt.month, dt.day, dt.hour, dt.minute, dt.second,
        cfg->alarm_hour, cfg->alarm_min, cfg->alarm_enabled,
        cfg->vib_level, cfg->beep_mode, cfg->beep_type, cfg->tilt_steps, cfg->btn_dismiss_en,
        (unsigned)AlarmApp_GetState(), (unsigned)AlarmApp_GetChallengeStep(),
        (unsigned)AlarmApp_GetChallengeTotal(), (unsigned)AlarmApp_GetCurrentTargetDir(),
        roll_x10 / 10, abs(roll_x10 % 10),
        pitch_x10 / 10, abs(pitch_x10 % 10),
        temp_x10 / 10, abs(temp_x10 % 10),
        imu->online ? 1U : 0U, RTC_Clock_IsLSE() ? 1U : 0U);
    if (n > 0) {
        HAL_UART_Transmit(&huart1, (uint8_t *)out, (uint16_t)n, 100);
    }
}

static void send_reply(const char *msg)
{
    HAL_UART_Transmit(&huart1, (uint8_t *)msg, (uint16_t)strlen(msg), 100);
}

static void handle_command(char *line, uint32_t now_ms)
{
    while (*line == ' ' || *line == '\t') line++;
    if (*line == '\0') return;

    AlarmApp_NotifyPcActivity(now_ms);
    AlarmConfig_t cfg = *AlarmApp_GetConfig();

    if (strncmp(line, "PING", 4) == 0) {
        send_reply("{\"ok\":true,\"msg\":\"PONG\"}\r\n");
    } else if (strncmp(line, "STATUS", 6) == 0) {
        PcRemote_SendStatus();
    } else if (strncmp(line, "TIME ", 5) == 0) {
        unsigned y, mo, d, h, mi, s;
        if (sscanf(line + 5, "%u-%u-%u %u:%u:%u", &y, &mo, &d, &h, &mi, &s) == 6) {
            DateTime_t dt = {(uint16_t)y, (uint8_t)mo, (uint8_t)d, 1, (uint8_t)h, (uint8_t)mi, (uint8_t)s};
            RTC_Clock_Set(&dt);
            send_reply("{\"ok\":true,\"msg\":\"TIME_SET\"}\r\n");
            PcRemote_SendStatus();
        } else {
            send_reply("{\"ok\":false,\"msg\":\"BAD_TIME_FMT\"}\r\n");
        }
    } else if (strncmp(line, "ALARM ", 6) == 0) {
        unsigned h, m, en;
        if (sscanf(line + 6, "%u:%u %u", &h, &m, &en) == 3) {
            cfg.alarm_hour = (uint8_t)(h % 24U);
            cfg.alarm_min = (uint8_t)(m % 60U);
            cfg.alarm_enabled = en ? 1U : 0U;
            AlarmApp_ApplyConfig(&cfg, false);
            send_reply("{\"ok\":true,\"msg\":\"ALARM_SET\"}\r\n");
            PcRemote_SendStatus();
        } else {
            send_reply("{\"ok\":false,\"msg\":\"BAD_ALARM_FMT\"}\r\n");
        }
    } else if (strncmp(line, "VIB ", 4) == 0) {
        int v = atoi(line + 4);
        if (v >= 0 && v <= 3) {
            cfg.vib_level = (uint8_t)v;
            AlarmApp_ApplyConfig(&cfg, true);
            send_reply("{\"ok\":true,\"msg\":\"VIB_SET\"}\r\n");
            PcRemote_SendStatus();
        }
    } else if (strncmp(line, "BEEP ", 5) == 0) {
        int b = atoi(line + 5);
        if (b >= 0 && b <= 3) {
            cfg.beep_mode = (uint8_t)b;
            AlarmApp_ApplyConfig(&cfg, true);
            send_reply("{\"ok\":true,\"msg\":\"BEEP_SET\"}\r\n");
            PcRemote_SendStatus();
        }
    } else if (strncmp(line, "BEEPTYPE ", 9) == 0) {
        int t = atoi(line + 9);
        cfg.beep_type = t ? 1U : 0U;
        AlarmApp_ApplyConfig(&cfg, true);
        send_reply("{\"ok\":true,\"msg\":\"BEEPTYPE_SET\"}\r\n");
        PcRemote_SendStatus();
    } else if (strncmp(line, "STEPS ", 6) == 0) {
        int s = atoi(line + 6);
        if (s >= 1 && s <= 4) {
            cfg.tilt_steps = (uint8_t)s;
            AlarmApp_ApplyConfig(&cfg, false);
            send_reply("{\"ok\":true,\"msg\":\"STEPS_SET\"}\r\n");
            PcRemote_SendStatus();
        }
    } else if (strncmp(line, "BTNDISMISS ", 11) == 0) {
        int en = atoi(line + 11);
        cfg.btn_dismiss_en = en ? 1U : 0U;
        AlarmApp_ApplyConfig(&cfg, false);
        send_reply("{\"ok\":true,\"msg\":\"BTNDISMISS_SET\"}\r\n");
        PcRemote_SendStatus();
    } else if (strncmp(line, "TEST", 4) == 0) {
        AlarmApp_TriggerAlarm(true);
        send_reply("{\"ok\":true,\"msg\":\"TEST_ALARM\"}\r\n");
        PcRemote_SendStatus();
    } else if (strncmp(line, "STOP", 4) == 0) {
        if (AlarmApp_GetState() == APP_STATE_RINGING) {
            AlarmApp_DismissAlarm("PC REMOTE STOP");
        } else {
            Actuators_StopAll();
        }
        send_reply("{\"ok\":true,\"msg\":\"STOPPED\"}\r\n");
        PcRemote_SendStatus();
    } else if (strncmp(line, "CAL", 3) == 0) {
        ICM_CalibrateZero();
        send_reply("{\"ok\":true,\"msg\":\"IMU_ZEROED\"}\r\n");
        PcRemote_SendStatus();
    } else if (strncmp(line, "SERVO ", 6) == 0) {
        int deg = atoi(line + 6);
        Servo_SetAngle((int8_t)deg);
        send_reply("{\"ok\":true,\"msg\":\"SERVO_MOVED\"}\r\n");
    } else {
        send_reply("{\"ok\":false,\"msg\":\"UNKNOWN_CMD\"}\r\n");
    }
}

void PcRemote_Tick(uint32_t now_ms)
{
    while (rx_tail != rx_head) {
        uint8_t b = rx_ring[rx_tail];
        rx_tail = (uint16_t)((rx_tail + 1U) % RX_BUF_SIZE);

        if (b == '\r' || b == '\n') {
            if (cmd_len > 0U) {
                cmd_line[cmd_len] = '\0';
                handle_command(cmd_line, now_ms);
                cmd_len = 0U;
            }
        } else if (cmd_len < sizeof(cmd_line) - 1U) {
            cmd_line[cmd_len++] = (char)b;
        }
    }

    if ((now_ms - last_telemetry_ms) >= 500U) {
        last_telemetry_ms = now_ms;
        PcRemote_SendStatus();
    }
}
