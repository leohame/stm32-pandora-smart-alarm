#include "pc_remote.h"
#include "alarm_app.h"
#include "rtc_clock.h"
#include "icm20608.h"
#include "actuators.h"
#include "wifi_service.h"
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
static char uart_tx_out[640];
static volatile uint8_t pending_uart_status = 0;
static bool uart_quiet = false;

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

void PcRemote_FormatStatusJson(char *out, size_t max_len)
{
    DateTime_t dt;
    RTC_Clock_Get(&dt);
    const AlarmConfig_t *cfg = AlarmApp_GetConfig();
    const IMU_Data_t *imu = ICM_GetData();
    uint8_t act = (cfg->active_alarm < ALARM_MAX_COUNT) ? cfg->active_alarm : 0U;
    const AlarmSlot_t *as = &cfg->alarms[act];

    int roll_x10 = (int)(imu->roll_deg * 10.0f);
    int pitch_x10 = (int)(imu->pitch_deg * 10.0f);
    int temp_x10 = (int)(imu->temp_c * 10.0f);

    snprintf(out, max_len,
        "{\"time\":\"%04u-%02u-%02u %02u:%02u:%02u\",\"active_alm\":%u,"
        "\"alarm\":\"%02u:%02u\",\"alm_en\":%u,\"rmode\":%u,\"wmask\":%u,\"idays\":%u,"
        "\"alarms\":[[%u,%u,%u,%u,%u,%u],[%u,%u,%u,%u,%u,%u],[%u,%u,%u,%u,%u,%u],[%u,%u,%u,%u,%u,%u]],"
        "\"vib\":%u,\"beep\":%u,\"btype\":%u,\"steps\":%u,\"btn_en\":%u,"
        "\"cd_st\":%u,\"cd_rem\":%lu,\"cd_set\":%lu,\"sw_st\":%u,\"sw_ms\":%lu,"
        "\"state\":%u,\"step\":%u,\"total\":%u,\"dir\":%u,"
        "\"roll\":%d.%d,\"pitch\":%d.%d,\"temp\":%d.%d,\"imu\":%u,\"lse\":%u,"
        "\"wifi_st\":%u,\"wifi_ip\":\"%s\",\"wifi_ssid\":\"%s\"}",
        dt.year, dt.month, dt.day, dt.hour, dt.minute, dt.second, (unsigned)act,
        as->hour, as->min, as->enabled, as->repeat_mode, as->weekday_mask, as->interval_days,
        cfg->alarms[0].hour, cfg->alarms[0].min, cfg->alarms[0].enabled, cfg->alarms[0].repeat_mode, cfg->alarms[0].weekday_mask, cfg->alarms[0].interval_days,
        cfg->alarms[1].hour, cfg->alarms[1].min, cfg->alarms[1].enabled, cfg->alarms[1].repeat_mode, cfg->alarms[1].weekday_mask, cfg->alarms[1].interval_days,
        cfg->alarms[2].hour, cfg->alarms[2].min, cfg->alarms[2].enabled, cfg->alarms[2].repeat_mode, cfg->alarms[2].weekday_mask, cfg->alarms[2].interval_days,
        cfg->alarms[3].hour, cfg->alarms[3].min, cfg->alarms[3].enabled, cfg->alarms[3].repeat_mode, cfg->alarms[3].weekday_mask, cfg->alarms[3].interval_days,
        cfg->vib_level, cfg->beep_mode, cfg->beep_type, cfg->tilt_steps, cfg->btn_dismiss_en,
        (unsigned)AlarmApp_GetCdState(), (unsigned long)AlarmApp_GetCdRemSec(), (unsigned long)AlarmApp_GetCdSetSec(),
        (unsigned)AlarmApp_GetSwState(), (unsigned long)AlarmApp_GetSwElapsedMs(),
        (unsigned)AlarmApp_GetState(), (unsigned)AlarmApp_GetChallengeStep(),
        (unsigned)AlarmApp_GetChallengeTotal(), (unsigned)AlarmApp_GetCurrentTargetDir(),
        roll_x10 / 10, abs(roll_x10 % 10),
        pitch_x10 / 10, abs(pitch_x10 % 10),
        temp_x10 / 10, abs(temp_x10 % 10),
        imu->online ? 1U : 0U, RTC_Clock_IsLSE() ? 1U : 0U,
        (unsigned)WifiService_GetState(), WifiService_GetIpStr(), WifiService_GetSsidStr());
}

void PcRemote_SendStatus(void)
{
    if (uart_quiet) {
        pending_uart_status = 1U;
        return;
    }
    PcRemote_FormatStatusJson(uart_tx_out, sizeof(uart_tx_out) - 3U);
    strcat(uart_tx_out, "\r\n");
    HAL_UART_Transmit(&huart1, (uint8_t *)uart_tx_out, (uint16_t)strlen(uart_tx_out), 100);
}

static void send_reply(const char *msg)
{
    if (uart_quiet) return;
    HAL_UART_Transmit(&huart1, (uint8_t *)msg, (uint16_t)strlen(msg), 100);
}

void PcRemote_ExecuteLine(char *line, uint32_t now_ms)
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
    } else if (strncmp(line, "SELALM ", 7) == 0) {
        int s = atoi(line + 7);
        if (s >= 0 && s < (int)ALARM_MAX_COUNT) {
            cfg.active_alarm = (uint8_t)s;
            AlarmApp_ApplyConfig(&cfg, false);
            send_reply("{\"ok\":true,\"msg\":\"SELALM_SET\"}\r\n");
            PcRemote_SendStatus();
        }
    } else if (strncmp(line, "ALM ", 4) == 0) {
        unsigned idx = 0, h = 0, m = 0, en = 0;
        if (sscanf(line + 4, "%u %u:%u %u", &idx, &h, &m, &en) == 4 && idx < ALARM_MAX_COUNT) {
            AlarmSlot_t *as = &cfg.alarms[idx];
            as->hour = (uint8_t)(h % 24U);
            as->min = (uint8_t)(m % 60U);
            as->enabled = en ? 1U : 0U;
            if (as->enabled && as->repeat_mode == ALM_MODE_INTERVAL) {
                DateTime_t now_dt; RTC_Clock_Get(&now_dt);
                Config_PrepareSlotAnchor(as, &now_dt);
            }
            cfg.active_alarm = (uint8_t)idx;
            AlarmApp_ApplyConfig(&cfg, false);
            send_reply("{\"ok\":true,\"msg\":\"ALARM_SET\"}\r\n");
            PcRemote_SendStatus();
        } else {
            send_reply("{\"ok\":false,\"msg\":\"BAD_ALARM_FMT\"}\r\n");
        }
    } else if (strncmp(line, "ALARM ", 6) == 0) {
        unsigned h, m, en;
        if (sscanf(line + 6, "%u:%u %u", &h, &m, &en) == 3) {
            uint8_t idx = (cfg.active_alarm < ALARM_MAX_COUNT) ? cfg.active_alarm : 0U;
            AlarmSlot_t *as = &cfg.alarms[idx];
            as->hour = (uint8_t)(h % 24U);
            as->min = (uint8_t)(m % 60U);
            as->enabled = en ? 1U : 0U;
            if (as->enabled && as->repeat_mode == ALM_MODE_INTERVAL) {
                DateTime_t now_dt; RTC_Clock_Get(&now_dt);
                Config_PrepareSlotAnchor(as, &now_dt);
            }
            AlarmApp_ApplyConfig(&cfg, false);
            send_reply("{\"ok\":true,\"msg\":\"ALARM_SET\"}\r\n");
            PcRemote_SendStatus();
        } else {
            send_reply("{\"ok\":false,\"msg\":\"BAD_ALARM_FMT\"}\r\n");
        }
    } else if (strncmp(line, "RMODE ", 6) == 0) {
        unsigned a = 0, m = 0;
        int parsed = sscanf(line + 6, "%u %u", &a, &m);
        uint8_t idx = (parsed == 2 && a < ALARM_MAX_COUNT) ? (uint8_t)a : ((cfg.active_alarm < ALARM_MAX_COUNT) ? cfg.active_alarm : 0U);
        uint8_t mode = (parsed == 2) ? (uint8_t)m : (uint8_t)a;
        if (mode <= 2U) {
            AlarmSlot_t *as = &cfg.alarms[idx];
            as->repeat_mode = mode;
            if (as->repeat_mode == ALM_MODE_WEEKDAYS && as->weekday_mask == 0U) as->weekday_mask = 0x1FU;
            if (as->repeat_mode == ALM_MODE_INTERVAL) {
                DateTime_t now_dt; RTC_Clock_Get(&now_dt);
                Config_PrepareSlotAnchor(as, &now_dt);
            }
            cfg.active_alarm = idx;
            AlarmApp_ApplyConfig(&cfg, false);
            send_reply("{\"ok\":true,\"msg\":\"RMODE_SET\"}\r\n");
            PcRemote_SendStatus();
        }
    } else if (strncmp(line, "WEEKDAYS ", 9) == 0) {
        unsigned a = 0, mask = 0;
        int parsed = sscanf(line + 9, "%u %u", &a, &mask);
        uint8_t idx = (parsed == 2 && a < ALARM_MAX_COUNT) ? (uint8_t)a : ((cfg.active_alarm < ALARM_MAX_COUNT) ? cfg.active_alarm : 0U);
        uint8_t wm = (parsed == 2) ? (uint8_t)mask : (uint8_t)a;
        if (wm >= 1U && wm <= 127U) {
            cfg.alarms[idx].weekday_mask = wm;
            cfg.alarms[idx].repeat_mode = ALM_MODE_WEEKDAYS;
            cfg.active_alarm = idx;
            AlarmApp_ApplyConfig(&cfg, false);
            send_reply("{\"ok\":true,\"msg\":\"WEEKDAYS_SET\"}\r\n");
            PcRemote_SendStatus();
        }
    } else if (strncmp(line, "INTERVAL ", 9) == 0) {
        unsigned a = 0, days = 0;
        int parsed = sscanf(line + 9, "%u %u", &a, &days);
        uint8_t idx = (parsed == 2 && a < ALARM_MAX_COUNT) ? (uint8_t)a : ((cfg.active_alarm < ALARM_MAX_COUNT) ? cfg.active_alarm : 0U);
        uint8_t iv = (parsed == 2) ? (uint8_t)days : (uint8_t)a;
        if (iv >= 1U && iv <= 30U) {
            DateTime_t now_dt; RTC_Clock_Get(&now_dt);
            AlarmSlot_t *as = &cfg.alarms[idx];
            as->interval_days = iv;
            as->repeat_mode = ALM_MODE_INTERVAL;
            as->enabled = 1U;
            Config_PrepareSlotAnchor(as, &now_dt);
            cfg.active_alarm = idx;
            AlarmApp_ApplyConfig(&cfg, false);
            send_reply("{\"ok\":true,\"msg\":\"INTERVAL_SET\"}\r\n");
            PcRemote_SendStatus();
        }
    } else if (strncmp(line, "CD SET ", 7) == 0) {
        unsigned long sec = strtoul(line + 7, NULL, 10);
        if (sec >= 1UL) {
            AlarmApp_CdSet((uint32_t)sec);
            send_reply("{\"ok\":true,\"msg\":\"CD_SET\"}\r\n");
            PcRemote_SendStatus();
        }
    } else if (strncmp(line, "CD START", 8) == 0) {
        AlarmApp_CdStart();
        send_reply("{\"ok\":true,\"msg\":\"CD_START\"}\r\n");
        PcRemote_SendStatus();
    } else if (strncmp(line, "CD PAUSE", 8) == 0) {
        AlarmApp_CdPause();
        send_reply("{\"ok\":true,\"msg\":\"CD_PAUSE\"}\r\n");
        PcRemote_SendStatus();
    } else if (strncmp(line, "CD RESET", 8) == 0) {
        AlarmApp_CdReset();
        send_reply("{\"ok\":true,\"msg\":\"CD_RESET\"}\r\n");
        PcRemote_SendStatus();
    } else if (strncmp(line, "CD STOP", 7) == 0) {
        AlarmApp_CdStopAlert();
        send_reply("{\"ok\":true,\"msg\":\"CD_STOP\"}\r\n");
        PcRemote_SendStatus();
    } else if (strncmp(line, "SW START", 8) == 0) {
        AlarmApp_SwStart();
        send_reply("{\"ok\":true,\"msg\":\"SW_START\"}\r\n");
        PcRemote_SendStatus();
    } else if (strncmp(line, "SW PAUSE", 8) == 0) {
        AlarmApp_SwPause();
        send_reply("{\"ok\":true,\"msg\":\"SW_PAUSE\"}\r\n");
        PcRemote_SendStatus();
    } else if (strncmp(line, "SW RESET", 8) == 0) {
        AlarmApp_SwReset();
        send_reply("{\"ok\":true,\"msg\":\"SW_RESET\"}\r\n");
        PcRemote_SendStatus();
    } else if (strncmp(line, "SW LAP", 6) == 0) {
        AlarmApp_SwLap();
        send_reply("{\"ok\":true,\"msg\":\"SW_LAP\"}\r\n");
        PcRemote_SendStatus();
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
    } else if (strncmp(line, "WIFILOG", 7) == 0) {
        extern const char* Board_GetLog(void);
        const char *lg = Board_GetLog();
        send_reply(lg && lg[0] ? lg : "(empty)\r\n");
    } else if (strncmp(line, "WIFIAP", 6) == 0) {
        WifiService_StartAp();
        send_reply("{\"ok\":true,\"msg\":\"WIFI_AP_STARTING\"}\r\n");
    } else if (strncmp(line, "WIFI ", 5) == 0) {
        char ssid[33] = {0}, pass[65] = {0};
        if (sscanf(line + 5, "%32s %64s", ssid, pass) >= 1) {
            WifiService_ConnectSta(ssid, pass);
            send_reply("{\"ok\":true,\"msg\":\"WIFI_STA_CONNECTING\"}\r\n");
        }
    } else if (strncmp(line, "TEST", 4) == 0) {
        AlarmApp_TriggerAlarm(true);
        send_reply("{\"ok\":true,\"msg\":\"TEST_ALARM\"}\r\n");
        PcRemote_SendStatus();
    } else if (strncmp(line, "STOP", 4) == 0) {
        if (AlarmApp_GetState() == APP_STATE_RINGING) {
            AlarmApp_DismissAlarm("REMOTE STOP");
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

void PcRemote_ExecuteRemote(char *line, uint32_t now_ms)
{
    uart_quiet = true;
    PcRemote_ExecuteLine(line, now_ms);
    uart_quiet = false;
    pending_uart_status = 1U;
}

void PcRemote_Tick(uint32_t now_ms)
{
    while (rx_tail != rx_head) {
        uint8_t b = rx_ring[rx_tail];
        rx_tail = (uint16_t)((rx_tail + 1U) % RX_BUF_SIZE);

        if (b == '\r' || b == '\n') {
            if (cmd_len > 0U) {
                cmd_line[cmd_len] = '\0';
                uart_quiet = false;
                PcRemote_ExecuteLine(cmd_line, now_ms);
                cmd_len = 0U;
            }
        } else if (cmd_len < sizeof(cmd_line) - 1U) {
            cmd_line[cmd_len++] = (char)b;
        }
    }

    if (pending_uart_status || (now_ms - last_telemetry_ms) >= 500U) {
        pending_uart_status = 0U;
        last_telemetry_ms = now_ms;
        uart_quiet = false;
        PcRemote_SendStatus();
    }
}
