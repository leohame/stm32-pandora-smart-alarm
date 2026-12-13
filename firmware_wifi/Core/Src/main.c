#include "main.h"
#include "usart.h"
#include "lcd_st7789.h"
#include "icm20608.h"
#include "actuators.h"
#include "rtc_clock.h"
#include "buttons.h"
#include "alarm_app.h"
#include "pc_remote.h"
#include "wifi_service.h"
#include <rtthread.h>

int main(void)
{
    MX_USART1_UART_Init();
    Buttons_Init();
    Actuators_Init();
    RTC_Clock_Init();
    LCD_Init();
    ICM_Init();
    PcRemote_Init();
    AlarmApp_Init();

    WifiService_Start();

    while (1) {
        uint32_t now_ms = HAL_GetTick();
        AlarmApp_Tick(now_ms);
        PcRemote_Tick(now_ms);
        rt_thread_mdelay(10);
    }
}

void Error_Handler(void)
{
    __disable_irq();
    while (1) {}
}
