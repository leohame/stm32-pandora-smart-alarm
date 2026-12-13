#include "alarm_app.h"
#include "lcd_st7789.h"
#include "icm20608.h"
#include "actuators.h"
#include "buttons.h"
#include "board_pins.h"
#include <stdio.h>
#include <string.h>
#include <math.h>

#define TILT_THRESHOLD_DEG   26.0f
#define TILT_HOLD_MS         350U
#define STEP_COOLDOWN_MS     450U

static AppState_t app_state = APP_STATE_HOME;
static AlarmConfig_t cfg;
static DateTime_t cur_dt;
static DateTime_t edit_dt;

/* Alarm trigger guard (fires once per minute match) */
static int16_t last_fired_minute = -1;

/* Challenge state */
static TiltDir_t challenge_seq[4];
static uint8_t challenge_total = 3;
static uint8_t challenge_idx = 0;
static uint32_t hold_accum_ms = 0;
static uint32_t step_cooldown_until = 0;
static uint32_t dismissed_until = 0;
static char dismiss_reason[24] = "TILT COMPLETE";

/* Settings UI state */
#define SET_ITEM_COUNT 10
static uint8_t set_cursor = 0;
static bool ui_full_dirty = true;
static uint32_t last_pc_rx_ms = 0;
static uint8_t last_sec_drawn = 99;
static int16_t last_bubble_x = 0, last_bubble_y = 0;
static uint8_t last_pct_drawn = 255;
static uint32_t last_ring_flash_ms = 0;
static uint8_t ring_flash_phase = 0;

/* PRNG */
static uint32_t prng_state = 0x13579BDFU;

static uint32_t prng_next(void)
{
    const IMU_Data_t *imu = ICM_GetData();
    prng_state ^= HAL_GetTick() ^ RTC_Clock_GetSubSecond() ^ imu->entropy;
    prng_state ^= prng_state << 13;
    prng_state ^= prng_state >> 17;
    prng_state ^= prng_state << 5;
    return prng_state;
}

static const char* vib_str(uint8_t v)
{
    static const char *names[] = {"OFF ", "LOW ", "MID ", "HIGH"};
    return names[v & 3U];
}

static const char* beep_str(uint8_t b)
{
    static const char *names[] = {"OFF ", "GNTL", "STD ", "URGT"};
    return names[b & 3U];
}

static const char* wday_str(uint8_t w)
{
    static const char *names[] = {"---", "MON", "TUE", "WED", "THU", "FRI", "SAT", "SUN"};
    return (w >= 1 && w <= 7) ? names[w] : names[0];
}

static const char* dir_label(TiltDir_t d)
{
    switch (d) {
        case TILT_LEFT:  return "TILT LEFT ";
        case TILT_RIGHT: return "TILT RIGHT";
        case TILT_FWD:   return "TILT FWD  ";
        case TILT_BACK:  return "TILT BACK ";
        default:         return "TILT      ";
    }
}

static LCD_ArrowDir dir_to_arrow(TiltDir_t d)
{
    switch (d) {
        case TILT_LEFT:  return ARROW_LEFT;
        case TILT_RIGHT: return ARROW_RIGHT;
        case TILT_FWD:   return ARROW_UP;
        case TILT_BACK:  return ARROW_DOWN;
        default:         return ARROW_UP;
    }
}

static void generate_challenge(void)
{
    challenge_total = cfg.tilt_steps;
    if (challenge_total < 1 || challenge_total > 4) challenge_total = 3;
    TiltDir_t prev = (TiltDir_t)255;
    for (uint8_t i = 0; i < challenge_total; i++) {
        TiltDir_t d;
        do {
            d = (TiltDir_t)(prng_next() % 4U);
        } while (d == prev);
        challenge_seq[i] = d;
        prev = d;
    }
    challenge_idx = 0;
    hold_accum_ms = 0;
    step_cooldown_until = HAL_GetTick() + 250U;
}

static float get_directional_tilt(TiltDir_t target)
{
    const IMU_Data_t *imu = ICM_GetData();
    switch (target) {
        case TILT_LEFT:  return -imu->roll_deg;
        case TILT_RIGHT: return  imu->roll_deg;
        case TILT_FWD:   return -imu->pitch_deg;
        case TILT_BACK:  return  imu->pitch_deg;
        default:         return 0.0f;
    }
}

/* ==================== UI RENDERERS ==================== */

static void draw_home_static(uint32_t now_ms)
{
    char buf[36];
    const IMU_Data_t *imu = ICM_GetData();
    bool pc_ok = (last_pc_rx_ms != 0U) && ((now_ms - last_pc_rx_ms) < 8000U);

    LCD_FillScreen(COL_NAVY);

    /* Header bar */
    LCD_FillRect(0, 0, LCD_WIDTH, 28, COL_CARD);
    LCD_DrawHLine(0, 28, LCD_WIDTH, COL_BORDER);
    LCD_DrawString(8, 6, "SMART ALARM", COL_CYAN, COL_CARD, 1);

    LCD_DrawString(132, 6, pc_ok ? "PC:OK" : "USB  ", pc_ok ? COL_GREEN : COL_GRAY, COL_CARD, 1);
    LCD_DrawString(182, 6, imu->online ? "IMU" : "ERR", imu->online ? COL_GREEN : COL_RED, COL_CARD, 1);
    LCD_FillCircle(222, 14, 5, imu->online ? COL_GREEN : COL_RED);

    /* Clock Card */
    LCD_FillRect(8, 34, 224, 84, COL_CARD);
    LCD_DrawRect(8, 34, 224, 84, COL_BORDER);

    /* Alarm Card */
    LCD_FillRect(8, 124, 224, 42, COL_CARD);
    LCD_DrawRect(8, 124, 224, 42, COL_BORDER);

    snprintf(buf, sizeof(buf), "ALM %02u:%02u", cfg.alarm_hour, cfg.alarm_min);
    LCD_DrawString(16, 130, buf, cfg.alarm_enabled ? COL_YELLOW : COL_GRAY, COL_CARD, 2);

    LCD_FillRect(162, 131, 34, 22, cfg.alarm_enabled ? COL_GREEN : COL_DARK_GRAY);
    LCD_DrawString(167, 134, cfg.alarm_enabled ? "ON" : "OF", cfg.alarm_enabled ? COL_BLACK : COL_WHITE,
                   cfg.alarm_enabled ? COL_GREEN : COL_DARK_GRAY, 1);

    /* Mini tilt bubble frame inside Alarm Card right side */
    LCD_DrawCircle(213, 145, 13, COL_BORDER);
    last_bubble_x = 213;
    last_bubble_y = 145;

    /* Vibration Card */
    LCD_FillRect(8, 172, 108, 44, COL_CARD);
    LCD_DrawRect(8, 172, 108, 44, COL_BORDER);
    snprintf(buf, sizeof(buf), "VIB:%s", vib_str(cfg.vib_level));
    LCD_DrawString(16, 178, buf, COL_ORANGE, COL_CARD, 1);
    for (uint8_t i = 0; i < 3; i++) {
        uint16_t c = (cfg.vib_level > i) ? COL_ORANGE : COL_DARK_GRAY;
        LCD_FillRect(16 + i * 30, 198, 24, 10, c);
    }

    /* Buzzer Card */
    LCD_FillRect(124, 172, 108, 44, COL_CARD);
    LCD_DrawRect(124, 172, 108, 44, COL_BORDER);
    snprintf(buf, sizeof(buf), "BP:%s", beep_str(cfg.beep_mode));
    LCD_DrawString(132, 178, buf, COL_YELLOW, COL_CARD, 1);
    snprintf(buf, sizeof(buf), "%s S:%u", cfg.beep_type ? "TON" : "ACT", cfg.tilt_steps);
    LCD_DrawString(132, 196, buf, COL_GRAY, COL_CARD, 1);

    /* Footer */
    LCD_DrawString(4, 221, "K0:Set K1:Vib K2:Bp WK:Tst", COL_GRAY, COL_NAVY, 1);

    last_sec_drawn = 99;
}

static void draw_home_dynamic(uint32_t now_ms)
{
    char buf[32];
    const IMU_Data_t *imu = ICM_GetData();

    if (cur_dt.second != last_sec_drawn) {
        last_sec_drawn = cur_dt.second;
        snprintf(buf, sizeof(buf), "%02u:%02u:%02u", cur_dt.hour, cur_dt.minute, cur_dt.second);
        LCD_DrawString(24, 44, buf, COL_WHITE, COL_CARD, 3);

        snprintf(buf, sizeof(buf), "%04u-%02u-%02u  %s  %2dC",
                 cur_dt.year, cur_dt.month, cur_dt.day, wday_str(cur_dt.weekday), (int)imu->temp_c);
        LCD_DrawStringCentered(96, buf, COL_CYAN, COL_CARD, 1);

        bool pc_ok = (last_pc_rx_ms != 0U) && ((now_ms - last_pc_rx_ms) < 8000U);
        LCD_DrawString(132, 6, pc_ok ? "PC:OK" : "USB  ", pc_ok ? COL_GREEN : COL_GRAY, COL_CARD, 1);
    }

    /* Update live tilt bubble inside circle (213, 145, r=13) */
    if (imu->online) {
        int16_t dx = (int16_t)(imu->roll_deg / 4.5f);
        int16_t dy = (int16_t)(imu->pitch_deg / 4.5f);
        if (dx > 8) dx = 8;
        if (dx < -8) dx = -8;
        if (dy > 8) dy = 8;
        if (dy < -8) dy = -8;
        int16_t nx = 213 + dx;
        int16_t ny = 145 + dy;
        if (nx != last_bubble_x || ny != last_bubble_y) {
            LCD_FillCircle(last_bubble_x, last_bubble_y, 3, COL_CARD);
            LCD_DrawCircle(213, 145, 13, COL_BORDER);
            LCD_FillCircle(nx, ny, 3, COL_CYAN);
            last_bubble_x = nx;
            last_bubble_y = ny;
        }
    }
}

static void draw_settings_screen(void)
{
    char line[32];
    if (ui_full_dirty) {
        LCD_FillScreen(COL_NAVY);
        LCD_FillRect(0, 0, LCD_WIDTH, 26, COL_CARD);
        LCD_DrawString(8, 5, "SETTINGS", COL_CYAN, COL_CARD, 1);
        LCD_DrawString(104, 5, "WK:Save K0:Next", COL_GRAY, COL_CARD, 1);
        LCD_DrawHLine(0, 26, LCD_WIDTH, COL_BORDER);
        ui_full_dirty = false;
    }

    for (uint8_t i = 0; i < SET_ITEM_COUNT; i++) {
        uint16_t y = 30U + i * 19U;
        uint16_t bg = (i == set_cursor) ? COL_CARD_HI : COL_NAVY;
        uint16_t fg = (i == set_cursor) ? COL_YELLOW : COL_WHITE;
        LCD_FillRect(4, y, 232, 18, bg);

        switch (i) {
            case 0: snprintf(line, sizeof(line), "%c Time Hour   : %02u", (i == set_cursor) ? '>' : ' ', edit_dt.hour); break;
            case 1: snprintf(line, sizeof(line), "%c Time Minute : %02u", (i == set_cursor) ? '>' : ' ', edit_dt.minute); break;
            case 2: snprintf(line, sizeof(line), "%c Alarm State : %s", (i == set_cursor) ? '>' : ' ', cfg.alarm_enabled ? "ON " : "OFF"); break;
            case 3: snprintf(line, sizeof(line), "%c Alarm Hour  : %02u", (i == set_cursor) ? '>' : ' ', cfg.alarm_hour); break;
            case 4: snprintf(line, sizeof(line), "%c Alarm Min   : %02u", (i == set_cursor) ? '>' : ' ', cfg.alarm_min); break;
            case 5: snprintf(line, sizeof(line), "%c Motor Vib   : %s", (i == set_cursor) ? '>' : ' ', vib_str(cfg.vib_level)); break;
            case 6: snprintf(line, sizeof(line), "%c Buzzer Mode : %s", (i == set_cursor) ? '>' : ' ', beep_str(cfg.beep_mode)); break;
            case 7: snprintf(line, sizeof(line), "%c Buzzer Type : %s", (i == set_cursor) ? '>' : ' ', cfg.beep_type ? "PASSIVE" : "ACTIVE "); break;
            case 8: snprintf(line, sizeof(line), "%c Tilt Steps  : %u", (i == set_cursor) ? '>' : ' ', cfg.tilt_steps); break;
            case 9: snprintf(line, sizeof(line), "%c Btn Dismiss : %s", (i == set_cursor) ? '>' : ' ', cfg.btn_dismiss_en ? "ON " : "OFF"); break;
            default: line[0] = '\0'; break;
        }
        LCD_DrawString(8, y + 1U, line, fg, bg, 1);
    }

    LCD_DrawString(8, 222, "K1:+  K2:-  K0(Hold):Exit", COL_GRAY, COL_NAVY, 1);
}

static void draw_ringing_static(void)
{
    char buf[32];
    TiltDir_t tgt = challenge_seq[challenge_idx];

    LCD_FillScreen(COL_NAVY);
    LCD_FillRect(0, 0, LCD_WIDTH, 30, COL_RED);
    LCD_DrawString(10, 7, "ALARM!", COL_WHITE, COL_RED, 1);
    snprintf(buf, sizeof(buf), "STEP %u/%u", challenge_idx + 1U, challenge_total);
    LCD_DrawString(154, 7, buf, COL_YELLOW, COL_RED, 1);

    /* Center Challenge Box */
    LCD_FillRect(16, 36, 208, 138, COL_CARD);
    LCD_DrawRect(16, 36, 208, 138, COL_YELLOW);

    LCD_DrawArrow(120, 86, 76, dir_to_arrow(tgt), COL_YELLOW, COL_CARD);
    LCD_DrawStringCentered(136, dir_label(tgt), COL_CYAN, COL_CARD, 2);

    /* Bottom instructions */
    if (cfg.btn_dismiss_en) {
        LCD_DrawStringCentered(218, "[TEST] WK_UP: Dismiss", COL_CYAN, COL_NAVY, 1);
    } else {
        LCD_DrawStringCentered(218, "Tilt board to dismiss!", COL_GRAY, COL_NAVY, 1);
    }

    last_pct_drawn = 255;
}

static void draw_ringing_dynamic(uint32_t now_ms, float angle_deg, uint8_t pct)
{
    char buf[32];

    if ((now_ms - last_ring_flash_ms) >= 350U) {
        last_ring_flash_ms = now_ms;
        ring_flash_phase ^= 1U;
        uint16_t hbg = ring_flash_phase ? COL_RED : COL_DARK_RED;
        LCD_FillRect(0, 0, LCD_WIDTH, 30, hbg);
        LCD_DrawString(10, 7, "WAKE UP!", COL_WHITE, hbg, 1);
        snprintf(buf, sizeof(buf), "STEP %u/%u", challenge_idx + 1U, challenge_total);
        LCD_DrawString(154, 7, buf, COL_YELLOW, hbg, 1);
    }

    if (pct != last_pct_drawn) {
        last_pct_drawn = pct;
        uint16_t bar_col = (pct >= 99U) ? COL_GREEN : ((angle_deg >= TILT_THRESHOLD_DEG) ? COL_GREEN : COL_CYAN);
        LCD_DrawProgressBar(20, 182, 200, 18, pct, bar_col, COL_CARD, COL_BORDER);
    }

    snprintf(buf, sizeof(buf), "Angle:%3d/%d deg", (int)angle_deg, (int)TILT_THRESHOLD_DEG);
    LCD_DrawStringCentered(202, buf, (angle_deg >= TILT_THRESHOLD_DEG) ? COL_GREEN : COL_GRAY, COL_NAVY, 1);
}

/* ==================== STATE TRANSITIONS ==================== */

static void enter_home(void)
{
    app_state = APP_STATE_HOME;
    Actuators_StopAll();
    ui_full_dirty = true;
}

static void enter_settings(void)
{
    app_state = APP_STATE_SET;
    edit_dt = cur_dt;
    set_cursor = 0;
    ui_full_dirty = true;
}

void AlarmApp_TriggerAlarm(bool is_test)
{
    (void)is_test;
    generate_challenge();
    app_state = APP_STATE_RINGING;
    Actuators_SetAlarmActive(true, (VibLevel_t)cfg.vib_level, (BeepMode_t)cfg.beep_mode, (BeepType_t)cfg.beep_type);
    ui_full_dirty = true;
}

void AlarmApp_DismissAlarm(const char *reason)
{
    Actuators_StopAll();
    RGB_Set(false, true, false); /* Green confirmation LED */
    snprintf(dismiss_reason, sizeof(dismiss_reason), "%s", reason ? reason : "DISMISSED");
    dismissed_until = HAL_GetTick() + 1200U;
    app_state = APP_STATE_DISMISSED_MSG;

    LCD_FillScreen(COL_GREEN);
    LCD_DrawStringCentered(76, "ALARM OFF", COL_BLACK, COL_GREEN, 2);
    LCD_DrawStringCentered(120, dismiss_reason, COL_NAVY, COL_GREEN, 1);
    LCD_DrawStringCentered(152, "Good Morning!", COL_NAVY, COL_GREEN, 2);
}

static void modify_setting(int8_t delta)
{
    switch (set_cursor) {
        case 0: edit_dt.hour   = (uint8_t)((edit_dt.hour   + 24 + delta) % 24); break;
        case 1: edit_dt.minute = (uint8_t)((edit_dt.minute + 60 + delta) % 60); break;
        case 2: cfg.alarm_enabled ^= 1U; break;
        case 3: cfg.alarm_hour = (uint8_t)((cfg.alarm_hour + 24 + delta) % 24); break;
        case 4: cfg.alarm_min  = (uint8_t)((cfg.alarm_min  + 60 + delta) % 60); break;
        case 5:
            cfg.vib_level = (uint8_t)((cfg.vib_level + 4 + delta) % 4);
            Actuators_TriggerPreview((VibLevel_t)cfg.vib_level, BEEP_OFF, (BeepType_t)cfg.beep_type, 350U);
            break;
        case 6:
            cfg.beep_mode = (uint8_t)((cfg.beep_mode + 4 + delta) % 4);
            Actuators_TriggerPreview(VIB_OFF, (BeepMode_t)cfg.beep_mode, (BeepType_t)cfg.beep_type, 450U);
            break;
        case 7:
            cfg.beep_type ^= 1U;
            Actuators_TriggerPreview(VIB_OFF, BEEP_URGENT, (BeepType_t)cfg.beep_type, 250U);
            break;
        case 8:
            cfg.tilt_steps = (uint8_t)(((cfg.tilt_steps - 1 + 4 + delta) % 4) + 1);
            break;
        case 9:
            cfg.btn_dismiss_en ^= 1U;
            break;
        default: break;
    }
    draw_settings_screen();
}

void AlarmApp_Init(void)
{
    Config_Load(&cfg);
    RTC_Clock_Get(&cur_dt);
    enter_home();
}

void AlarmApp_Tick(uint32_t now_ms)
{
    static uint32_t last_imu_ms = 0;

    Buttons_Update(now_ms);
    Actuators_Update(now_ms);

    if ((now_ms - last_imu_ms) >= 20U) {
        float dt = (float)(now_ms - last_imu_ms) * 0.001f;
        last_imu_ms = now_ms;
        ICM_Update(dt);
    }

    RTC_Clock_Get(&cur_dt);

    /* Check scheduled alarm match once per minute */
    if (cfg.alarm_enabled && app_state == APP_STATE_HOME) {
        int16_t cur_min_of_day = (int16_t)(cur_dt.hour * 60U + cur_dt.minute);
        if (cur_dt.hour == cfg.alarm_hour && cur_dt.minute == cfg.alarm_min && cur_dt.second == 0) {
            if (last_fired_minute != cur_min_of_day) {
                last_fired_minute = cur_min_of_day;
                AlarmApp_TriggerAlarm(false);
            }
        } else if (cur_min_of_day != last_fired_minute) {
            last_fired_minute = -1;
        }
    }

    ButtonEvent_t ev_k0 = Buttons_PopEvent(BTN_KEY0);
    ButtonEvent_t ev_k1 = Buttons_PopEvent(BTN_KEY1);
    ButtonEvent_t ev_k2 = Buttons_PopEvent(BTN_KEY2);
    ButtonEvent_t ev_wk = Buttons_PopEvent(BTN_WKUP);

    switch (app_state) {
        case APP_STATE_HOME:
            if (ui_full_dirty) {
                draw_home_static(now_ms);
                ui_full_dirty = false;
            }
            draw_home_dynamic(now_ms);

            if (ev_k0 == BTN_EV_SHORT) {
                cfg.alarm_enabled ^= 1U;
                Config_Save(&cfg);
                ui_full_dirty = true;
            } else if (ev_k0 == BTN_EV_LONG) {
                enter_settings();
            } else if (ev_k1 == BTN_EV_SHORT) {
                cfg.vib_level = (uint8_t)((cfg.vib_level + 1U) % 4U);
                Config_Save(&cfg);
                Actuators_TriggerPreview((VibLevel_t)cfg.vib_level, BEEP_OFF, (BeepType_t)cfg.beep_type, 350U);
                ui_full_dirty = true;
            } else if (ev_k2 == BTN_EV_SHORT) {
                cfg.beep_mode = (uint8_t)((cfg.beep_mode + 1U) % 4U);
                Config_Save(&cfg);
                Actuators_TriggerPreview(VIB_OFF, (BeepMode_t)cfg.beep_mode, (BeepType_t)cfg.beep_type, 450U);
                ui_full_dirty = true;
            } else if (ev_k2 == BTN_EV_LONG) {
                ICM_CalibrateZero();
                RGB_Set(false, true, false);
                HAL_Delay(120);
                RGB_Set(false, false, false);
            } else if (ev_wk == BTN_EV_SHORT) {
                /* Trigger test alarm immediately */
                AlarmApp_TriggerAlarm(true);
            }
            break;

        case APP_STATE_SET:
            if (ui_full_dirty) {
                draw_settings_screen();
            }
            if (ev_k0 == BTN_EV_SHORT) {
                set_cursor = (uint8_t)((set_cursor + 1U) % SET_ITEM_COUNT);
                draw_settings_screen();
            } else if (ev_k1 == BTN_EV_SHORT) {
                modify_setting(+1);
            } else if (ev_k2 == BTN_EV_SHORT) {
                modify_setting(-1);
            } else if (ev_wk == BTN_EV_SHORT || ev_k0 == BTN_EV_LONG) {
                edit_dt.second = 0;
                RTC_Clock_Set(&edit_dt);
                Config_Save(&cfg);
                enter_home();
            }
            break;

        case APP_STATE_RINGING: {
            if (ui_full_dirty) {
                draw_ringing_static();
                ui_full_dirty = false;
            }

            /* Test-phase button dismiss */
            if (cfg.btn_dismiss_en && (ev_wk == BTN_EV_SHORT || ev_wk == BTN_EV_LONG)) {
                AlarmApp_DismissAlarm("BUTTON DISMISSED");
                break;
            }

            /* Random tilt challenge check */
            static uint32_t last_tilt_tick = 0;
            uint32_t dt_ms = (last_tilt_tick == 0) ? 20U : (now_ms - last_tilt_tick);
            if (dt_ms > 100U) dt_ms = 100U;
            last_tilt_tick = now_ms;

            const IMU_Data_t *imu = ICM_GetData();
            float ang = 0.0f;
            if (imu->online && (int32_t)(now_ms - step_cooldown_until) >= 0) {
                ang = get_directional_tilt(challenge_seq[challenge_idx]);
                if (ang >= TILT_THRESHOLD_DEG) {
                    hold_accum_ms += dt_ms;
                } else {
                    if (hold_accum_ms > dt_ms * 2U) hold_accum_ms -= dt_ms * 2U;
                    else hold_accum_ms = 0;
                }
            }

            uint8_t pct = (uint8_t)((hold_accum_ms * 100U) / TILT_HOLD_MS);
            if (pct > 100U) pct = 100U;
            draw_ringing_dynamic(now_ms, ang, pct);

            if (hold_accum_ms >= TILT_HOLD_MS) {
                challenge_idx++;
                hold_accum_ms = 0;
                if (challenge_idx >= challenge_total) {
                    AlarmApp_DismissAlarm("TILT CHALLENGE OK");
                } else {
                    /* Short green flash for step success */
                    RGB_Set(false, true, false);
                    step_cooldown_until = now_ms + STEP_COOLDOWN_MS;
                    ui_full_dirty = true;
                }
            }
            break;
        }

        case APP_STATE_DISMISSED_MSG:
            if ((int32_t)(now_ms - dismissed_until) >= 0) {
                enter_home();
            }
            break;
    }
}

AppState_t AlarmApp_GetState(void) { return app_state; }
const AlarmConfig_t* AlarmApp_GetConfig(void) { return &cfg; }

void AlarmApp_ApplyConfig(const AlarmConfig_t *new_cfg, bool preview_actuators)
{
    cfg = *new_cfg;
    Config_Save(&cfg);
    if (app_state == APP_STATE_RINGING) {
        Actuators_SetAlarmActive(true, (VibLevel_t)cfg.vib_level, (BeepMode_t)cfg.beep_mode, (BeepType_t)cfg.beep_type);
    } else if (preview_actuators) {
        Actuators_TriggerPreview((VibLevel_t)cfg.vib_level, (BeepMode_t)cfg.beep_mode, (BeepType_t)cfg.beep_type, 350U);
    }
    ui_full_dirty = true;
}

uint8_t AlarmApp_GetChallengeStep(void) { return challenge_idx + 1U; }
uint8_t AlarmApp_GetChallengeTotal(void) { return challenge_total; }
TiltDir_t AlarmApp_GetCurrentTargetDir(void) { return challenge_seq[challenge_idx]; }
void AlarmApp_NotifyPcActivity(uint32_t now_ms) { last_pc_rx_ms = now_ms; }
