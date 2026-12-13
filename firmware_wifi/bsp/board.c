/*
 * Copyright (c) 2006-2018, RT-Thread Development Team
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Change Logs:
 * Date           Author       Notes
 * 2009-01-05     Bernard      first implementation
 */

#include <stdint.h>
#include <rthw.h>
#include <rtthread.h>

#include <stm32l4xx_hal.h>

#include "board.h"
#ifdef RT_USING_SERIAL
#include "drv_usart.h"
#endif
#ifdef BSP_USING_GPIO
#include "drv_gpio.h"
#endif

#if defined(RT_USING_MEMHEAP) && defined(RT_USING_MEMHEAP_AS_HEAP)
static struct rt_memheap system_heap;
#endif

/**
 *  HAL adaptation
 */
HAL_StatusTypeDef HAL_InitTick(uint32_t TickPriority)
{
    /* Return function status */
    return HAL_OK;
}

uint32_t HAL_GetTick(void)
{
    if (rt_thread_self() != RT_NULL && __get_PRIMASK() == 0U) {
        return rt_tick_get() * 1000U / RT_TICK_PER_SECOND;
    }
    static volatile uint32_t pre_tick = 0U;
    static volatile uint32_t sub = 0U;
    if (++sub >= 400U) {
        sub = 0U;
        pre_tick++;
    }
    return pre_tick;
}

void HAL_SuspendTick(void)
{
    return ;
}

void HAL_ResumeTick(void)
{
    return ;
}

void HAL_Delay(__IO uint32_t Delay)
{
    if (rt_thread_self() != RT_NULL) {
        rt_thread_mdelay(Delay);
    } else {
        volatile uint32_t cnt = Delay * 10000U;
        while (cnt--) {}
    }
}

static char klog_buf[1024];
static volatile uint16_t klog_len = 0;

void rt_hw_console_output(const char *str)
{
    while (*str) {
        if (klog_len < sizeof(klog_buf) - 1U) {
            klog_buf[klog_len++] = *str;
            klog_buf[klog_len] = '\0';
        }
        str++;
    }
}

const char* Board_GetLog(void)
{
    return klog_buf;
}

/*===================================================*/

/**
 * This is the timer interrupt service routine.
 *
 */
void SysTick_Handler(void)
{
    /* enter interrupt */
    rt_interrupt_enter();

    rt_tick_increase();

    /* leave interrupt */
    rt_interrupt_leave();
}

/**
 * This function will initial STM32 board.
 */
void rt_hw_board_init()
{
    /* NVIC Configuration */
#define NVIC_VTOR_MASK              0x3FFFFF80
#ifdef  VECT_TAB_RAM
    /* Set the Vector Table base location at 0x10000000 */
    SCB->VTOR  = (0x10000000 & NVIC_VTOR_MASK);
#else  /* VECT_TAB_FLASH  */
    /* Set the Vector Table base location at 0x08000000 */
    SCB->VTOR  = (0x08000000 & NVIC_VTOR_MASK);
#endif

    /* HAL_Init() function is called at the beginning of program after reset and before
     * the clock configuration.
     */
    HAL_Init();

    SystemClock_Config();
		
    /* First initialize pin port,so we can use pin driver in other bsp driver */
#ifdef BSP_USING_GPIO
    rt_hw_pin_init();
#endif

    /* Second initialize the serial port, so we can use rt_kprintf right away */
#ifdef RT_USING_SERIAL
    stm32_hw_usart_init();
#endif

#if defined(RT_USING_CONSOLE) && defined(RT_CONSOLE_DEVICE_NAME)
    rt_console_set_device(RT_CONSOLE_DEVICE_NAME);
#endif

#if defined(RT_USING_MEMHEAP) && defined(RT_USING_MEMHEAP_AS_HEAP)
    rt_system_heap_init((void *)HEAP_BEGIN, (void *)HEAP_END);
    rt_memheap_init(&system_heap, "sram2", (void *)STM32_SRAM2_BEGIN, STM32_SRAM2_HEAP_SIZE);
#else
    rt_system_heap_init((void *)HEAP_BEGIN, (void *)HEAP_END);
#endif

#ifdef RT_USING_COMPONENTS_INIT
    rt_components_board_init();
#endif
}

/**
 * This function will get STM32 uid.
 */
void rt_get_cpu_id(rt_uint32_t cpuid[3])
{
    /* get stm32 uid */
    cpuid[0] = *(volatile rt_uint32_t *)(0x1FFF7590);
    cpuid[1] = *(volatile rt_uint32_t *)(0x1FFF7590 + 4);
    cpuid[2] = *(volatile rt_uint32_t *)(0x1FFF7590 + 8);
}

#ifdef RT_USING_FINSH
#include <finsh.h>
static void reboot(uint8_t argc, char **argv)
{
    rt_hw_cpu_reset();
}
FINSH_FUNCTION_EXPORT_ALIAS(reboot, __cmd_reboot, Reboot System);
#endif /* RT_USING_FINSH */
