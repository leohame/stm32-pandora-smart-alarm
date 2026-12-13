#include "alarm_app.h"
#include "lcd_st7789.h"
#include "icm20608.h"
#include "actuators.h"
#include "buttons.h"
#include "wifi_service.h"
#include "board_pins.h"
#include <stdio.h>
#include <string.h>
#include <math.h>

#define TILT_THRESHOLD_DEG       26.0f
#define TILT_WRONG_THRESHOLD_DEG 26.0f
#define TILT_WRONG_UNLATCH_DEG   14.0f
#define TILT_HOLD_MS             350U
#define STEP_COOLDOWN_MS         450U
#define CHALLENGE_MAX_STEPS      20U

static AppState_t app_state = APP_STATE_HOME;
static AlarmConfig_t cfg;
static DateTime_t cur_dt;
static DateTime_t edit_dt;

/* Alarm trigger guard (fires once per minute match) */
static int16_t last_fired_minute = -1;

/* Challenge state */
static TiltDir_t challenge_seq[CHALLENGE_MAX_STEPS];
static uint8_t challenge_total = 3;
static uint8_t challenge_idx = 0;
static uint32_t hold_accum_ms = 0;
static uint32_t step_cooldown_until = 0;
static bool wrong_latched = true;
static uint32_t wrong_banner_until = 0;
static bool wrong_banner_drawn = false;
static uint32_t dismissed_until = 0;
static char dismiss_reason[24] = "TILT COMPLETE";

/* Settings UI state */
#define SET_VISIBLE_ROWS 9U
#define SET_MAX_ITEMS    24U
static uint8_t set_cursor = 0;
static uint8_t set_scroll = 0;
static bool set_sched_dirty = false;
static bool ui_full_dirty = true;
static uint32_t last_pc_rx_ms = 0;
static uint8_t last_sec_drawn = 99;
static int16_t last_bubble_x = 0, last_bubble_y = 0;
static uint8_t last_pct_drawn = 255;
static uint32_t last_ring_flash_ms = 0;
static uint8_t ring_flash_phase = 0;

/* Countdown & Stopwatch state */
static bool ring_is_countdown = false;

static CdState_t cd_state = CD_IDLE;
static uint32_t cd_set_sec = 300U;
static uint32_t cd_rem_ms = 300000U;
static uint32_t cd_last_ms = 0;
static uint32_t last_cd_sec_drawn = 0xFFFFFFFFU;

static SwState_t sw_state = SW_IDLE;
static uint32_t sw_elapsed_ms = 0;
static uint32_t sw_last_ms = 0;
static uint32_t sw_laps[3] = {0, 0, 0};
static uint8_t sw_lap_cnt = 0;
static uint32_t last_sw_ds_drawn = 0xFFFFFFFFU;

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

static const char* dir_label_cn(TiltDir_t d)
{
    switch (d) {
        case TILT_LEFT:  return "向左倾斜";
        case TILT_RIGHT: return "向右倾斜";
        case TILT_FWD:   return "向前倾斜";
        case TILT_BACK:  return "向后倾斜";
        default:         return "请倾斜  ";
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
    wrong_latched = true;
    wrong_banner_until = 0;
    wrong_banner_drawn = false;
    step_cooldown_until = HAL_GetTick() + 250U;
}

static void add_wrong_tilt_penalty(uint32_t now_ms)
{
    if (challenge_total < CHALLENGE_MAX_STEPS) {
        TiltDir_t prev = challenge_seq[challenge_total - 1U];
        TiltDir_t d;
        do {
            d = (TiltDir_t)(prng_next() % 4U);
        } while (d == prev);
        challenge_seq[challenge_total++] = d;
    }
    hold_accum_ms = 0;
    wrong_latched = true;
    wrong_banner_until = now_ms + 1300U;
    wrong_banner_drawn = false; /* Force redraw of wrong banner and header */
    last_ring_flash_ms = 0;     /* Refresh header step count immediately */
    RGB_Set(true, false, false);
    LCD_DrawRect(16, 36, 208, 138, COL_RED);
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
    WifiState_t ws = WifiService_GetState();
    if (ws == WIFI_STATE_AP_UP || ws == WIFI_STATE_STA_UP) {
        LCD_DrawString(6, 6, WifiService_GetIpStr(), COL_GREEN, COL_CARD, 1);
    } else if (ws == WIFI_STATE_ERR) {
        LCD_DrawString(6, 6, "WIFI:ERR", COL_RED, COL_CARD, 1);
    } else {
        LCD_DrawString(6, 6, "WIFI:INIT", COL_CYAN, COL_CARD, 1);
    }

    LCD_DrawString(138, 6, pc_ok ? "PC:OK" : "USB  ", pc_ok ? COL_GREEN : COL_GRAY, COL_CARD, 1);
    LCD_DrawString(186, 6, imu->online ? "IMU" : "ERR", imu->online ? COL_GREEN : COL_RED, COL_CARD, 1);
    LCD_FillCircle(224, 14, 5, imu->online ? COL_GREEN : COL_RED);

    /* Clock Card */
    LCD_FillRect(8, 34, 224, 84, COL_CARD);
    LCD_DrawRect(8, 34, 224, 84, COL_BORDER);

    /* Alarm Card */
    LCD_FillRect(8, 124, 224, 42, COL_CARD);
    LCD_DrawRect(8, 124, 224, 42, COL_BORDER);

    uint8_t idx = (cfg.active_alarm < ALARM_MAX_COUNT) ? cfg.active_alarm : 0U;
    const AlarmSlot_t *as = &cfg.alarms[idx];
    snprintf(buf, sizeof(buf), "闹%u %02u:%02u", idx + 1U, as->hour, as->min);
    LCD_DrawTextUtf8(14, 128, buf, as->enabled ? COL_YELLOW : COL_GRAY, COL_CARD, 16);

    LCD_FillRect(104, 127, 24, 18, as->enabled ? COL_GREEN : COL_DARK_GRAY);
    LCD_DrawTextUtf8(108, 128, as->enabled ? "开" : "关",
                     as->enabled ? COL_BLACK : COL_WHITE,
                     as->enabled ? COL_GREEN : COL_DARK_GRAY, 16);

    if (as->repeat_mode == ALM_MODE_WEEKDAYS) {
        char wbuf[16] = "周:";
        for (uint8_t d = 0; d < 7U; d++) {
            wbuf[3U + d] = (as->weekday_mask & (1U << d)) ? (char)('1' + d) : '-';
        }
        wbuf[10] = '\0';
        LCD_DrawTextUtf8(14, 147, wbuf, COL_CYAN, COL_CARD, 16);
    } else if (as->repeat_mode == ALM_MODE_INTERVAL) {
        snprintf(buf, sizeof(buf), "每%u天响一次", as->interval_days);
        LCD_DrawTextUtf8(14, 147, buf, COL_CYAN, COL_CARD, 16);
    } else {
        LCD_DrawTextUtf8(14, 147, "每天响铃", COL_GRAY, COL_CARD, 16);
    }

    /* Mini status badges for all 4 alarm slots (1..4) */
    for (uint8_t k = 0; k < ALARM_MAX_COUNT; k++) {
        uint16_t bx = (uint16_t)(122U + k * 18U);
        bool en = cfg.alarms[k].enabled != 0U;
        uint16_t bgc = en ? COL_GREEN : COL_DARK_GRAY;
        uint16_t fgc = en ? COL_BLACK : COL_GRAY;
        LCD_FillRect(bx, 148, 15, 14, bgc);
        LCD_DrawChar(bx + 4U, 147, (char)('1' + k), fgc, bgc, 1);
        if (k == idx) LCD_DrawHLine(bx, 163, 15, COL_YELLOW);
    }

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
    LCD_DrawTextUtf8Centered(220, "K1+K2:设置 K0+K1:计时", COL_GRAY, COL_NAVY, 16);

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

        if (cd_state == CD_RUN || cd_state == CD_PAUSE) {
            uint32_t rs = (cd_rem_ms + 999U) / 1000U;
            snprintf(buf, sizeof(buf), "倒%02lu:%02lu", (unsigned long)(rs / 60U), (unsigned long)(rs % 60U));
            LCD_DrawTextUtf8(142, 128, buf, (cd_state == CD_RUN) ? COL_ORANGE : COL_GRAY, COL_CARD, 16);
        } else if (sw_state == SW_RUN) {
            uint32_t s = sw_elapsed_ms / 1000U;
            snprintf(buf, sizeof(buf), "计%02lu:%02lu", (unsigned long)(s / 60U), (unsigned long)(s % 60U));
            LCD_DrawTextUtf8(142, 128, buf, COL_CYAN, COL_CARD, 16);
        } else {
            LCD_FillRect(142, 128, 56, 18, COL_CARD);
        }

        bool pc_ok = (last_pc_rx_ms != 0U) && ((now_ms - last_pc_rx_ms) < 8000U);
        LCD_DrawString(138, 6, pc_ok ? "PC:OK" : "USB  ", pc_ok ? COL_GREEN : COL_GRAY, COL_CARD, 1);

        WifiState_t ws = WifiService_GetState();
        if (ws == WIFI_STATE_AP_UP || ws == WIFI_STATE_STA_UP) {
            LCD_DrawString(6, 6, WifiService_GetIpStr(), COL_GREEN, COL_CARD, 1);
        } else if (ws == WIFI_STATE_ERR) {
            LCD_DrawString(6, 6, "WIFI:ERR       ", COL_RED, COL_CARD, 1);
        } else {
            LCD_DrawString(6, 6, "WIFI:INIT      ", COL_CYAN, COL_CARD, 1);
        }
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

static uint8_t days_in_month(uint16_t year, uint8_t month)
{
    static const uint8_t md[12] = {31,28,31,30,31,30,31,31,30,31,30,31};
    if (month < 1U || month > 12U) return 31U;
    uint8_t d = md[month - 1U];
    if (month == 2U && ((year % 4U == 0U && year % 100U != 0U) || (year % 400U == 0U))) d = 29U;
    return d;
}

typedef enum {
    SET_YEAR = 0, SET_MONTH, SET_DAY, SET_HOUR, SET_MIN,
    SET_ALM_SEL, SET_ALM_EN, SET_ALM_HOUR, SET_ALM_MIN, SET_RMODE,
    SET_WD_MON, SET_WD_TUE, SET_WD_WED, SET_WD_THU, SET_WD_FRI, SET_WD_SAT, SET_WD_SUN,
    SET_IDAYS,
    SET_VIB, SET_BEEP, SET_BTYPE, SET_STEPS, SET_BTN_EN
} SetItemId_t;

static uint8_t get_set_items(SetItemId_t *items)
{
    uint8_t n = 0;
    uint8_t idx = (cfg.active_alarm < ALARM_MAX_COUNT) ? cfg.active_alarm : 0U;
    const AlarmSlot_t *as = &cfg.alarms[idx];
    items[n++] = SET_YEAR; items[n++] = SET_MONTH; items[n++] = SET_DAY;
    items[n++] = SET_HOUR; items[n++] = SET_MIN;
    items[n++] = SET_ALM_SEL; items[n++] = SET_ALM_EN;
    items[n++] = SET_ALM_HOUR; items[n++] = SET_ALM_MIN;
    items[n++] = SET_RMODE;
    if (as->repeat_mode == ALM_MODE_WEEKDAYS) {
        for (uint8_t d = 0; d < 7U; d++) items[n++] = (SetItemId_t)(SET_WD_MON + d);
    } else if (as->repeat_mode == ALM_MODE_INTERVAL) {
        items[n++] = SET_IDAYS;
    }
    items[n++] = SET_VIB; items[n++] = SET_BEEP; items[n++] = SET_BTYPE;
    items[n++] = SET_STEPS; items[n++] = SET_BTN_EN;
    return n;
}

static void draw_settings_screen(void)
{
    static const char *wd_cn[7] = {"周一","周二","周三","周四","周五","周六","周日"};
    static const char *rm_cn[3] = {"每天","固定星期","每隔X天"};
    static const char *vn[4] = {"关","弱","中","强"};
    static const char *bn[4] = {"静","柔","标","急"};
    uint8_t idx = (cfg.active_alarm < ALARM_MAX_COUNT) ? cfg.active_alarm : 0U;
    const AlarmSlot_t *as = &cfg.alarms[idx];
    SetItemId_t items[SET_MAX_ITEMS];
    uint8_t total = get_set_items(items);
    if (set_cursor >= total) set_cursor = (uint8_t)(total - 1U);

    char label[24];
    char val[24];
    if (ui_full_dirty) {
        LCD_FillScreen(COL_NAVY);
        LCD_FillRect(0, 0, LCD_WIDTH, 26, COL_CARD);
        LCD_DrawTextUtf8(8, 5, "系统设置", COL_CYAN, COL_CARD, 16);
        LCD_DrawTextUtf8(144, 5, "WK:保存退出", COL_GRAY, COL_CARD, 16);
        LCD_DrawHLine(0, 26, LCD_WIDTH, COL_BORDER);
        LCD_DrawTextUtf8Centered(220, "K0:下项 K1:加 K2:减 K1+K2:退", COL_GRAY, COL_NAVY, 16);
        ui_full_dirty = false;
    }

    if (set_cursor < set_scroll) set_scroll = set_cursor;
    if (set_cursor >= set_scroll + SET_VISIBLE_ROWS) set_scroll = (uint8_t)(set_cursor - SET_VISIBLE_ROWS + 1U);
    if (total > SET_VISIBLE_ROWS && set_scroll > total - SET_VISIBLE_ROWS) {
        set_scroll = (uint8_t)(total - SET_VISIBLE_ROWS);
    }

    for (uint8_t row = 0; row < SET_VISIBLE_ROWS; row++) {
        uint8_t i = (uint8_t)(set_scroll + row);
        uint16_t y = (uint16_t)(28U + row * 21U);
        bool sel = (i < total) && (i == set_cursor);
        uint16_t bg = sel ? COL_CARD_HI : COL_NAVY;
        uint16_t fg = sel ? COL_YELLOW : COL_WHITE;
        LCD_FillRect(4, y, 232, 20, bg);
        if (i >= total) continue;

        SetItemId_t id = items[i];
        char pfx = sel ? '>' : ' ';
        if (id >= SET_WD_MON && id <= SET_WD_SUN) {
            uint8_t d = (uint8_t)(id - SET_WD_MON);
            snprintf(label, sizeof(label), "%c%s", pfx, wd_cn[d]);
            snprintf(val, sizeof(val), "%s", (as->weekday_mask & (1U << d)) ? "开启" : "关闭");
        } else {
            switch (id) {
                case SET_YEAR:     snprintf(label, sizeof(label), "%c日期年", pfx);   snprintf(val, sizeof(val), "%04u", edit_dt.year); break;
                case SET_MONTH:    snprintf(label, sizeof(label), "%c日期月", pfx);   snprintf(val, sizeof(val), "%02u", edit_dt.month); break;
                case SET_DAY:      snprintf(label, sizeof(label), "%c日期日", pfx);   snprintf(val, sizeof(val), "%02u", edit_dt.day); break;
                case SET_HOUR:     snprintf(label, sizeof(label), "%c时间时", pfx);   snprintf(val, sizeof(val), "%02u", edit_dt.hour); break;
                case SET_MIN:      snprintf(label, sizeof(label), "%c时间分", pfx);   snprintf(val, sizeof(val), "%02u", edit_dt.minute); break;
                case SET_ALM_SEL:  snprintf(label, sizeof(label), "%c闹钟编号", pfx); snprintf(val, sizeof(val), "闹钟%u", idx + 1U); break;
                case SET_ALM_EN:   snprintf(label, sizeof(label), "%c闹钟状态", pfx); snprintf(val, sizeof(val), "%s", as->enabled ? "开启" : "关闭"); break;
                case SET_ALM_HOUR: snprintf(label, sizeof(label), "%c闹钟时", pfx);   snprintf(val, sizeof(val), "%02u", as->hour); break;
                case SET_ALM_MIN:  snprintf(label, sizeof(label), "%c闹钟分", pfx);   snprintf(val, sizeof(val), "%02u", as->min); break;
                case SET_RMODE:    snprintf(label, sizeof(label), "%c循环模式", pfx); snprintf(val, sizeof(val), "%s", rm_cn[as->repeat_mode % 3U]); break;
                case SET_IDAYS:    snprintf(label, sizeof(label), "%c间隔天数", pfx); snprintf(val, sizeof(val), "每%u天", as->interval_days); break;
                case SET_VIB:      snprintf(label, sizeof(label), "%c震动档位", pfx); snprintf(val, sizeof(val), "%s", vn[cfg.vib_level & 3U]); break;
                case SET_BEEP:     snprintf(label, sizeof(label), "%c蜂鸣模式", pfx); snprintf(val, sizeof(val), "%s", bn[cfg.beep_mode & 3U]); break;
                case SET_BTYPE:    snprintf(label, sizeof(label), "%c蜂鸣类型", pfx); snprintf(val, sizeof(val), "%s", cfg.beep_type ? "无源音调" : "有源"); break;
                case SET_STEPS:    snprintf(label, sizeof(label), "%c倾斜次数", pfx); snprintf(val, sizeof(val), "%u次", cfg.tilt_steps); break;
                case SET_BTN_EN:   snprintf(label, sizeof(label), "%c按键关闭", pfx); snprintf(val, sizeof(val), "%s", cfg.btn_dismiss_en ? "允许" : "禁止"); break;
                default:           label[0] = '\0'; val[0] = '\0'; break;
            }
        }
        LCD_DrawTextUtf8(8, y + 2U, label, fg, bg, 16);
        LCD_DrawTextUtf8(146, y + 2U, val, sel ? COL_CYAN : COL_GREEN, bg, 16);
    }
}

static void draw_countdown_screen(void)
{
    char buf[32];
    uint32_t sec = (cd_rem_ms + 999U) / 1000U;
    if (ui_full_dirty) {
        LCD_FillScreen(COL_NAVY);
        LCD_FillRect(0, 0, LCD_WIDTH, 28, COL_CARD);
        LCD_DrawTextUtf8(10, 6, "倒计时", COL_CYAN, COL_CARD, 16);
        LCD_DrawTextUtf8(138, 6, "K0:秒表计时", COL_GRAY, COL_CARD, 16);
        LCD_DrawHLine(0, 28, LCD_WIDTH, COL_BORDER);
        LCD_FillRect(12, 42, 216, 134, COL_CARD);
        LCD_DrawRect(12, 42, 216, 134, COL_BORDER);
        LCD_DrawTextUtf8Centered(190, "WK:启停  K1:+1分  K2:-1分", COL_GRAY, COL_NAVY, 16);
        LCD_DrawTextUtf8Centered(214, "K2长按:复位   K0+K1:返回", COL_GRAY, COL_NAVY, 16);
        last_cd_sec_drawn = 0xFFFFFFFFU;
        ui_full_dirty = false;
    }

    if (sec != last_cd_sec_drawn) {
        last_cd_sec_drawn = sec;
        const char *st_cn = (cd_state == CD_RUN) ? "运行中" : ((cd_state == CD_PAUSE) ? "已暂停" : "待机中");
        uint16_t st_col = (cd_state == CD_RUN) ? COL_GREEN : COL_YELLOW;
        LCD_FillRect(60, 50, 120, 18, COL_CARD);
        LCD_DrawTextUtf8Centered(50, st_cn, st_col, COL_CARD, 16);

        LCD_FillRect(18, 78, 204, 52, COL_CARD);
        if (sec >= 3600U) {
            snprintf(buf, sizeof(buf), "%02lu:%02lu:%02lu",
                     (unsigned long)(sec / 3600U), (unsigned long)((sec % 3600U) / 60U), (unsigned long)(sec % 60U));
        } else {
            snprintf(buf, sizeof(buf), "%02lu:%02lu", (unsigned long)(sec / 60U), (unsigned long)(sec % 60U));
        }
        LCD_DrawStringCentered(82, buf, (cd_state == CD_RUN) ? COL_CYAN : COL_WHITE, COL_CARD, 3);

        uint8_t pct = (cd_set_sec > 0U) ? (uint8_t)(((sec * 100U) + cd_set_sec / 2U) / cd_set_sec) : 0U;
        LCD_DrawProgressBar(24, 146, 192, 16, pct, (cd_state == CD_RUN) ? COL_CYAN : COL_BLUE, COL_NAVY, COL_BORDER);
    }
}

static void draw_stopwatch_screen(void)
{
    char buf[32];
    uint32_t ds = sw_elapsed_ms / 100U;
    if (ui_full_dirty) {
        LCD_FillScreen(COL_NAVY);
        LCD_FillRect(0, 0, LCD_WIDTH, 28, COL_CARD);
        LCD_DrawTextUtf8(10, 6, "秒表计时", COL_CYAN, COL_CARD, 16);
        LCD_DrawTextUtf8(148, 6, "K0:倒计时", COL_GRAY, COL_CARD, 16);
        LCD_DrawHLine(0, 28, LCD_WIDTH, COL_BORDER);
        LCD_FillRect(12, 38, 216, 144, COL_CARD);
        LCD_DrawRect(12, 38, 216, 144, COL_BORDER);
        LCD_DrawTextUtf8Centered(190, "WK:启停  K1:计次  K2:清零", COL_GRAY, COL_NAVY, 16);
        LCD_DrawTextUtf8Centered(214, "K0+K1:返回主页", COL_GRAY, COL_NAVY, 16);
        last_sw_ds_drawn = 0xFFFFFFFFU;
        ui_full_dirty = false;
    }

    if (ds != last_sw_ds_drawn) {
        last_sw_ds_drawn = ds;
        const char *st_cn = (sw_state == SW_RUN) ? "计时中" : ((sw_state == SW_PAUSE) ? "已暂停" : "待机中");
        uint16_t st_col = (sw_state == SW_RUN) ? COL_GREEN : COL_YELLOW;
        LCD_FillRect(60, 44, 120, 18, COL_CARD);
        LCD_DrawTextUtf8Centered(44, st_cn, st_col, COL_CARD, 16);

        uint32_t total_s = ds / 10U;
        uint32_t tenth = ds % 10U;
        snprintf(buf, sizeof(buf), "%02lu:%02lu.%lu",
                 (unsigned long)(total_s / 60U), (unsigned long)(total_s % 60U), (unsigned long)tenth);
        LCD_FillRect(18, 66, 204, 52, COL_CARD);
        LCD_DrawStringCentered(68, buf, (sw_state == SW_RUN) ? COL_CYAN : COL_WHITE, COL_CARD, 3);

        for (uint8_t i = 0; i < 3U; i++) {
            uint16_t ly = (uint16_t)(122U + i * 19U);
            LCD_FillRect(20, ly, 200, 18, COL_CARD);
            if (i < sw_lap_cnt) {
                uint32_t lds = sw_laps[i] / 100U;
                snprintf(buf, sizeof(buf), "计次%u  %02lu:%02lu.%lu",
                         (unsigned)(sw_lap_cnt - i),
                         (unsigned long)((lds / 10U) / 60U),
                         (unsigned long)((lds / 10U) % 60U),
                         (unsigned long)(lds % 10U));
                LCD_DrawTextUtf8(34, ly + 1U, buf, (i == 0U) ? COL_YELLOW : COL_GRAY, COL_CARD, 16);
            }
        }
    }
}

static void draw_ringing_header(uint16_t hbg)
{
    char buf[32];
    LCD_FillRect(0, 0, LCD_WIDTH, 30, hbg);
    LCD_DrawTextUtf8(10, 7, ring_is_countdown ? "倒计时到" : "闹钟响铃", COL_WHITE, hbg, 16);
    snprintf(buf, sizeof(buf), "第%u/%u次", challenge_idx + 1U, challenge_total);
    LCD_DrawTextUtf8(152, 7, buf, COL_YELLOW, hbg, 16);
}

static void draw_ringing_static(void)
{
    TiltDir_t tgt = challenge_seq[challenge_idx];

    LCD_FillScreen(COL_NAVY);
    draw_ringing_header(COL_RED);

    /* Center Challenge Box */
    LCD_FillRect(16, 36, 208, 138, COL_CARD);
    LCD_DrawRect(16, 36, 208, 138, COL_YELLOW);

    LCD_DrawArrow(120, 84, 74, dir_to_arrow(tgt), COL_YELLOW, COL_CARD);
    LCD_DrawTextUtf8Centered(134, dir_label_cn(tgt), COL_CYAN, COL_CARD, 24);

    /* Bottom instructions */
    if (cfg.btn_dismiss_en) {
        LCD_DrawTextUtf8Centered(220, "[测试] 按WK_UP关闭", COL_CYAN, COL_NAVY, 16);
    } else {
        LCD_DrawTextUtf8Centered(220, "请按箭头方向倾斜", COL_GRAY, COL_NAVY, 16);
    }

    last_pct_drawn = 255;
    wrong_banner_drawn = false;
}

static void draw_ringing_dynamic(uint32_t now_ms, float angle_deg, uint8_t pct)
{
    char buf[32];
    bool wrong_active = (wrong_banner_until != 0U) && ((int32_t)(wrong_banner_until - now_ms) > 0);

    if (last_ring_flash_ms == 0U || (now_ms - last_ring_flash_ms) >= 350U) {
        last_ring_flash_ms = now_ms;
        ring_flash_phase ^= 1U;
        uint16_t hbg = ring_flash_phase ? COL_RED : COL_DARK_RED;
        draw_ringing_header(hbg);
    }

    if (pct != last_pct_drawn) {
        last_pct_drawn = pct;
        uint16_t bar_col = (pct >= 99U) ? COL_GREEN : ((angle_deg >= TILT_THRESHOLD_DEG) ? COL_GREEN : COL_CYAN);
        LCD_DrawProgressBar(20, 179, 200, 16, pct, bar_col, COL_CARD, COL_BORDER);
    }

    if (wrong_active) {
        if (!wrong_banner_drawn) {
            wrong_banner_drawn = true;
            LCD_FillRect(0, 199, LCD_WIDTH, 18, COL_NAVY);
            LCD_DrawTextUtf8Centered(200, "方向错误! 次数+1", COL_RED, COL_NAVY, 16);
        }
    } else {
        if (wrong_banner_drawn) {
            wrong_banner_drawn = false;
            LCD_FillRect(0, 199, LCD_WIDTH, 18, COL_NAVY);
            LCD_DrawRect(16, 36, 208, 138, COL_YELLOW);
        }
        snprintf(buf, sizeof(buf), "倾角:%3d/%d度", (int)angle_deg, (int)TILT_THRESHOLD_DEG);
        LCD_DrawTextUtf8Centered(200, buf, (angle_deg >= TILT_THRESHOLD_DEG) ? COL_GREEN : COL_GRAY, COL_NAVY, 16);
    }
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
    set_scroll = 0;
    set_sched_dirty = false;
    ui_full_dirty = true;
}

static void enter_countdown(void)
{
    app_state = APP_STATE_COUNTDOWN;
    ui_full_dirty = true;
}

static void enter_stopwatch(void)
{
    app_state = APP_STATE_STOPWATCH;
    ui_full_dirty = true;
}

void AlarmApp_TriggerAlarm(bool is_test)
{
    (void)is_test;
    ring_is_countdown = false;
    generate_challenge();
    app_state = APP_STATE_RINGING;
    Actuators_SetAlarmActive(true, (VibLevel_t)cfg.vib_level, (BeepMode_t)cfg.beep_mode, (BeepType_t)cfg.beep_type);
    ui_full_dirty = true;
}

static const char* time_greeting_cn(uint8_t hour)
{
    if (hour >= 5U && hour <= 10U)  return "早安!";
    if (hour >= 11U && hour <= 13U) return "中午好!";
    if (hour >= 14U && hour <= 17U) return "下午好!";
    if (hour >= 18U && hour <= 21U) return "晚上好!";
    return "晚安!";
}

void AlarmApp_DismissAlarm(const char *reason)
{
    Actuators_StopAll();
    RGB_Set(false, true, false); /* Green confirmation LED */
    RTC_Clock_Get(&cur_dt);
    bool was_cd = ring_is_countdown;
    ring_is_countdown = false;
    if (was_cd || cd_state == CD_DONE) {
        cd_state = CD_IDLE;
        cd_rem_ms = cd_set_sec * 1000U;
    }
    snprintf(dismiss_reason, sizeof(dismiss_reason), "%s", reason ? reason : "DISMISSED");
    dismissed_until = HAL_GetTick() + 1200U;
    app_state = APP_STATE_DISMISSED_MSG;

    const char *cn_reason = "挑战已完成";
    if (reason) {
        if (strstr(reason, "TILT")) cn_reason = "倾斜挑战完成";
        else if (strstr(reason, "BUTTON")) cn_reason = "按键已关闭";
        else if (strstr(reason, "REMOTE")) cn_reason = "远程已停止";
    }

    LCD_FillScreen(COL_GREEN);
    LCD_DrawTextUtf8Centered(72, was_cd ? "倒计时结束!" : "闹钟已关闭", COL_BLACK, COL_GREEN, 24);
    LCD_DrawTextUtf8Centered(118, cn_reason, COL_NAVY, COL_GREEN, 16);
    LCD_DrawTextUtf8Centered(152, time_greeting_cn(cur_dt.hour), COL_NAVY, COL_GREEN, 24);
}

static void modify_setting(int8_t delta)
{
    uint8_t idx = (cfg.active_alarm < ALARM_MAX_COUNT) ? cfg.active_alarm : 0U;
    AlarmSlot_t *as = &cfg.alarms[idx];
    SetItemId_t items[SET_MAX_ITEMS];
    uint8_t total = get_set_items(items);
    if (set_cursor >= total) set_cursor = (uint8_t)(total - 1U);
    SetItemId_t id = items[set_cursor];

    if (id >= SET_WD_MON && id <= SET_WD_SUN) {
        uint8_t d = (uint8_t)(id - SET_WD_MON);
        as->weekday_mask ^= (uint8_t)(1U << d);
        if (as->weekday_mask == 0U) as->weekday_mask = (uint8_t)(1U << d);
    } else {
        switch (id) {
            case SET_YEAR: {
                int y = (int)edit_dt.year + delta;
                if (y < 2020) y = 2099;
                if (y > 2099) y = 2020;
                edit_dt.year = (uint16_t)y;
                uint8_t mx = days_in_month(edit_dt.year, edit_dt.month);
                if (edit_dt.day > mx) edit_dt.day = mx;
            } break;
            case SET_MONTH: {
                edit_dt.month = (uint8_t)(((edit_dt.month - 1 + 12 + delta) % 12) + 1);
                uint8_t mx = days_in_month(edit_dt.year, edit_dt.month);
                if (edit_dt.day > mx) edit_dt.day = mx;
            } break;
            case SET_DAY: {
                uint8_t mx = days_in_month(edit_dt.year, edit_dt.month);
                edit_dt.day = (uint8_t)(((edit_dt.day - 1 + mx + delta) % mx) + 1);
            } break;
            case SET_HOUR:     edit_dt.hour   = (uint8_t)((edit_dt.hour   + 24 + delta) % 24); break;
            case SET_MIN:      edit_dt.minute = (uint8_t)((edit_dt.minute + 60 + delta) % 60); break;
            case SET_ALM_SEL:
                if (set_sched_dirty && as->repeat_mode == ALM_MODE_INTERVAL) {
                    Config_PrepareSlotAnchor(as, &edit_dt);
                    set_sched_dirty = false;
                }
                cfg.active_alarm = (uint8_t)((cfg.active_alarm + ALARM_MAX_COUNT + delta) % ALARM_MAX_COUNT);
                break;
            case SET_ALM_EN:
                as->enabled ^= 1U;
                if (as->enabled && as->repeat_mode == ALM_MODE_INTERVAL) set_sched_dirty = true;
                break;
            case SET_ALM_HOUR:
                as->hour = (uint8_t)((as->hour + 24 + delta) % 24);
                if (as->repeat_mode == ALM_MODE_INTERVAL) set_sched_dirty = true;
                break;
            case SET_ALM_MIN:
                as->min = (uint8_t)((as->min + 60 + delta) % 60);
                if (as->repeat_mode == ALM_MODE_INTERVAL) set_sched_dirty = true;
                break;
            case SET_RMODE:
                as->repeat_mode = (uint8_t)((as->repeat_mode + 3 + delta) % 3);
                if (as->repeat_mode == ALM_MODE_WEEKDAYS && as->weekday_mask == 0U) as->weekday_mask = 0x1FU;
                if (as->repeat_mode == ALM_MODE_INTERVAL) set_sched_dirty = true;
                break;
            case SET_IDAYS:
                as->interval_days = (uint8_t)(((as->interval_days - 1 + 30 + delta) % 30) + 1);
                set_sched_dirty = true;
                break;
            case SET_VIB:
                cfg.vib_level = (uint8_t)((cfg.vib_level + 4 + delta) % 4);
                Actuators_TriggerPreview((VibLevel_t)cfg.vib_level, BEEP_OFF, (BeepType_t)cfg.beep_type, 350U);
                break;
            case SET_BEEP:
                cfg.beep_mode = (uint8_t)((cfg.beep_mode + 4 + delta) % 4);
                Actuators_TriggerPreview(VIB_OFF, (BeepMode_t)cfg.beep_mode, (BeepType_t)cfg.beep_type, 450U);
                break;
            case SET_BTYPE:
                cfg.beep_type ^= 1U;
                Actuators_TriggerPreview(VIB_OFF, BEEP_URGENT, (BeepType_t)cfg.beep_type, 250U);
                break;
            case SET_STEPS:
                cfg.tilt_steps = (uint8_t)(((cfg.tilt_steps - 1 + 4 + delta) % 4) + 1);
                break;
            case SET_BTN_EN:
                cfg.btn_dismiss_en ^= 1U;
                break;
            default: break;
        }
    }
    draw_settings_screen();
}

static bool slot_should_fire_today(const AlarmSlot_t *s, const DateTime_t *dt)
{
    if (!s->enabled) return false;
    switch (s->repeat_mode) {
        case ALM_MODE_DAILY:
            return true;
        case ALM_MODE_WEEKDAYS: {
            uint8_t bit = (uint8_t)((dt->weekday >= 1U && dt->weekday <= 7U) ? (dt->weekday - 1U) : 0U);
            return (s->weekday_mask & (1U << bit)) != 0U;
        }
        case ALM_MODE_INTERVAL: {
            uint16_t today = RTC_DaysSince2000(dt->year, dt->month, dt->day);
            if (today < s->anchor_day) return false;
            uint16_t period = (s->interval_days >= 1U) ? s->interval_days : 1U;
            return ((today - s->anchor_day) % period) == 0U;
        }
        default:
            return true;
    }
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

    /* Update background Countdown & Stopwatch */
    if (cd_state == CD_RUN) {
        uint32_t dt_cd = now_ms - cd_last_ms;
        cd_last_ms = now_ms;
        if (dt_cd >= cd_rem_ms) {
            cd_rem_ms = 0U;
            cd_state = CD_DONE;
            if (app_state != APP_STATE_RINGING) {
                ring_is_countdown = true;
                generate_challenge();
                app_state = APP_STATE_RINGING;
                Actuators_SetAlarmActive(true, (VibLevel_t)cfg.vib_level, (BeepMode_t)cfg.beep_mode, (BeepType_t)cfg.beep_type);
                ui_full_dirty = true;
            }
        } else {
            cd_rem_ms -= dt_cd;
        }
    }

    if (sw_state == SW_RUN) {
        sw_elapsed_ms += (now_ms - sw_last_ms);
        sw_last_ms = now_ms;
    }

    RTC_Clock_Get(&cur_dt);

    /* Check scheduled alarms (all 4 slots) once per minute */
    if (app_state != APP_STATE_RINGING && app_state != APP_STATE_SET) {
        int16_t cur_min_of_day = (int16_t)(cur_dt.hour * 60U + cur_dt.minute);
        if (cur_dt.second == 0U) {
            if (last_fired_minute != cur_min_of_day) {
                for (uint8_t k = 0; k < ALARM_MAX_COUNT; k++) {
                    const AlarmSlot_t *s = &cfg.alarms[k];
                    if (s->enabled && cur_dt.hour == s->hour && cur_dt.minute == s->min && slot_should_fire_today(s, &cur_dt)) {
                        last_fired_minute = cur_min_of_day;
                        AlarmApp_TriggerAlarm(false);
                        break;
                    }
                }
            }
        } else if (cur_min_of_day != last_fired_minute) {
            last_fired_minute = -1;
        }
    }

    ButtonEvent_t ev_k0 = Buttons_PopEvent(BTN_KEY0);
    ButtonEvent_t ev_k1 = Buttons_PopEvent(BTN_KEY1);
    ButtonEvent_t ev_k2 = Buttons_PopEvent(BTN_KEY2);
    ButtonEvent_t ev_wk = Buttons_PopEvent(BTN_WKUP);
    bool combo_k1k2 = Buttons_PopComboK1K2();
    bool combo_k0k1 = Buttons_PopComboK0K1();

    switch (app_state) {
        case APP_STATE_HOME:
            if (ui_full_dirty) {
                draw_home_static(now_ms);
                ui_full_dirty = false;
            }
            draw_home_dynamic(now_ms);

            if (combo_k1k2 || ev_k0 == BTN_EV_LONG) {
                enter_settings();
            } else if (combo_k0k1) {
                enter_countdown();
            } else if (ev_k0 == BTN_EV_SHORT) {
                uint8_t idx = (cfg.active_alarm < ALARM_MAX_COUNT) ? cfg.active_alarm : 0U;
                cfg.alarms[idx].enabled ^= 1U;
                if (cfg.alarms[idx].enabled && cfg.alarms[idx].repeat_mode == ALM_MODE_INTERVAL) {
                    Config_PrepareSlotAnchor(&cfg.alarms[idx], &cur_dt);
                }
                Config_Save(&cfg);
                ui_full_dirty = true;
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

        case APP_STATE_SET: {
            SetItemId_t sitems[SET_MAX_ITEMS];
            uint8_t scnt = get_set_items(sitems);
            if (ui_full_dirty) {
                draw_settings_screen();
            }
            if (combo_k1k2 || ev_wk == BTN_EV_SHORT || ev_k0 == BTN_EV_LONG) {
                uint8_t idx = (cfg.active_alarm < ALARM_MAX_COUNT) ? cfg.active_alarm : 0U;
                edit_dt.second = 0;
                RTC_Clock_Set(&edit_dt);
                if (set_sched_dirty && cfg.alarms[idx].repeat_mode == ALM_MODE_INTERVAL) {
                    Config_PrepareSlotAnchor(&cfg.alarms[idx], &edit_dt);
                }
                Config_Save(&cfg);
                enter_home();
            } else if (ev_k0 == BTN_EV_SHORT) {
                set_cursor = (uint8_t)((set_cursor + 1U) % scnt);
                draw_settings_screen();
            } else if (ev_k1 == BTN_EV_SHORT || Buttons_PopRepeat(BTN_KEY1, now_ms)) {
                modify_setting(+1);
            } else if (ev_k2 == BTN_EV_SHORT || Buttons_PopRepeat(BTN_KEY2, now_ms)) {
                modify_setting(-1);
            }
            break;
        }

        case APP_STATE_COUNTDOWN:
            draw_countdown_screen();
            if (combo_k0k1 || ev_k0 == BTN_EV_LONG) {
                enter_home();
            } else if (ev_k0 == BTN_EV_SHORT) {
                enter_stopwatch();
            } else if (ev_wk == BTN_EV_SHORT) {
                if (cd_state == CD_RUN) AlarmApp_CdPause();
                else AlarmApp_CdStart();
            } else if (ev_k2 == BTN_EV_LONG) {
                AlarmApp_CdReset();
            } else if (cd_state != CD_RUN) {
                if (ev_k1 == BTN_EV_SHORT || Buttons_PopRepeat(BTN_KEY1, now_ms)) {
                    uint32_t s = cd_set_sec + 60U;
                    if (s > 359940U) s = 359940U;
                    AlarmApp_CdSet(s);
                } else if (ev_k2 == BTN_EV_SHORT || Buttons_PopRepeat(BTN_KEY2, now_ms)) {
                    uint32_t s = (cd_set_sec > 60U) ? (cd_set_sec - 60U) : ((cd_set_sec > 10U) ? (cd_set_sec - 10U) : 10U);
                    AlarmApp_CdSet(s);
                }
            }
            break;

        case APP_STATE_STOPWATCH:
            draw_stopwatch_screen();
            if (combo_k0k1 || ev_k0 == BTN_EV_LONG) {
                enter_home();
            } else if (ev_k0 == BTN_EV_SHORT) {
                enter_countdown();
            } else if (ev_wk == BTN_EV_SHORT) {
                if (sw_state == SW_RUN) AlarmApp_SwPause();
                else AlarmApp_SwStart();
            } else if (ev_k1 == BTN_EV_SHORT) {
                if (sw_state == SW_RUN) AlarmApp_SwLap();
            } else if (ev_k2 == BTN_EV_SHORT || ev_k2 == BTN_EV_LONG) {
                if (sw_state != SW_RUN) AlarmApp_SwReset();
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
            float max_wrong_ang = 0.0f;
            TiltDir_t tgt = challenge_seq[challenge_idx];
            if (imu->online && (int32_t)(now_ms - step_cooldown_until) >= 0) {
                ang = get_directional_tilt(tgt);
                for (uint8_t d = 0; d < 4U; d++) {
                    if ((TiltDir_t)d == tgt) continue;
                    float wa = get_directional_tilt((TiltDir_t)d);
                    if (wa > max_wrong_ang) max_wrong_ang = wa;
                }

                if (max_wrong_ang < TILT_WRONG_UNLATCH_DEG) {
                    wrong_latched = false;
                }

                if (!wrong_latched && max_wrong_ang >= TILT_WRONG_THRESHOLD_DEG && ang < 18.0f) {
                    add_wrong_tilt_penalty(now_ms);
                }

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
                wrong_latched = true;
                wrong_banner_until = 0;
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

void AlarmApp_CdSet(uint32_t sec)
{
    if (sec < 1U) sec = 1U;
    if (sec > 359999U) sec = 359999U;
    cd_set_sec = sec;
    if (cd_state != CD_RUN) {
        cd_rem_ms = sec * 1000U;
        cd_state = CD_IDLE;
    }
    last_cd_sec_drawn = 0xFFFFFFFFU;
    last_sec_drawn = 99;
}

void AlarmApp_CdStart(void)
{
    if (cd_rem_ms == 0U || cd_state == CD_DONE) {
        cd_rem_ms = cd_set_sec * 1000U;
    }
    cd_last_ms = HAL_GetTick();
    cd_state = CD_RUN;
    last_cd_sec_drawn = 0xFFFFFFFFU;
    last_sec_drawn = 99;
}

void AlarmApp_CdPause(void)
{
    if (cd_state == CD_RUN) {
        cd_state = CD_PAUSE;
        last_cd_sec_drawn = 0xFFFFFFFFU;
        last_sec_drawn = 99;
    }
}

void AlarmApp_CdReset(void)
{
    if (ring_is_countdown && app_state == APP_STATE_RINGING) {
        AlarmApp_DismissAlarm("REMOTE STOP");
        return;
    }
    cd_state = CD_IDLE;
    cd_rem_ms = cd_set_sec * 1000U;
    last_cd_sec_drawn = 0xFFFFFFFFU;
}

void AlarmApp_CdStopAlert(void)
{
    if (app_state == APP_STATE_RINGING) {
        AlarmApp_DismissAlarm("REMOTE STOP");
    } else {
        Actuators_StopAll();
        cd_state = CD_IDLE;
        cd_rem_ms = cd_set_sec * 1000U;
    }
}

CdState_t AlarmApp_GetCdState(void) { return cd_state; }
uint32_t AlarmApp_GetCdRemSec(void) { return (cd_rem_ms + 999U) / 1000U; }
uint32_t AlarmApp_GetCdSetSec(void) { return cd_set_sec; }

void AlarmApp_SwStart(void)
{
    sw_last_ms = HAL_GetTick();
    sw_state = SW_RUN;
    last_sw_ds_drawn = 0xFFFFFFFFU;
    last_sec_drawn = 99;
}

void AlarmApp_SwPause(void)
{
    if (sw_state == SW_RUN) {
        sw_state = SW_PAUSE;
        last_sw_ds_drawn = 0xFFFFFFFFU;
        last_sec_drawn = 99;
    }
}

void AlarmApp_SwReset(void)
{
    sw_state = SW_IDLE;
    sw_elapsed_ms = 0U;
    sw_lap_cnt = 0U;
    last_sw_ds_drawn = 0xFFFFFFFFU;
    last_sec_drawn = 99;
}

void AlarmApp_SwLap(void)
{
    if (sw_state != SW_RUN) return;
    sw_laps[2] = sw_laps[1];
    sw_laps[1] = sw_laps[0];
    sw_laps[0] = sw_elapsed_ms;
    if (sw_lap_cnt < 99U) sw_lap_cnt++;
    last_sw_ds_drawn = 0xFFFFFFFFU;
}

SwState_t AlarmApp_GetSwState(void) { return sw_state; }
uint32_t AlarmApp_GetSwElapsedMs(void) { return sw_elapsed_ms; }
