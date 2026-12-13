#include <rtthread.h>
#include <rtdevice.h>
#include <wlan_mgnt.h>
#include <wlan_prot.h>
#include <wlan_cfg.h>
#include <string.h>

#include "drv_wlan.h"
#include "drv_gpio.h"

#ifdef BSP_USING_WIFI

#define WIFI_INIT_THREAD_STACK_SIZE      (1024 * 4)
#define WIFI_INIT_THREAD_PRIORITY        (RT_THREAD_PRIORITY_MAX / 2)
#define WIFI_INIT_WAIT_TIME              (rt_tick_from_millisecond(100))

extern int wifi_hw_init(void);
extern void wwd_thread_notify_irq(void);

extern const uint8_t ap6181_fw_start[];
extern const uint8_t ap6181_fw_end[];

static rt_uint32_t init_flag = 0;

struct rt_wlan_device *bcm_hw_wlan_dev_alloc(void)
{
    return rt_malloc(sizeof(struct rt_wlan_device));
}

int wiced_platform_resource_size(int resource)
{
    if (resource == 0) {
        return (int)(ap6181_fw_end - ap6181_fw_start);
    }
    return 0;
}

int wiced_platform_resource_read(int resource, uint32_t offset, void *buffer, uint32_t buffer_size)
{
    if (resource != 0 || buffer == RT_NULL) return 0;
    uint32_t total = (uint32_t)(ap6181_fw_end - ap6181_fw_start);
    if (offset >= total) return 0;
    uint32_t avail = total - offset;
    if (buffer_size > avail) buffer_size = avail;
    memcpy(buffer, ap6181_fw_start + offset, buffer_size);
    return (int)buffer_size;
}

int rt_hw_wlan_get_initialize_status(void)
{
    return init_flag;
}

int rt_hw_wlan_wait_init_done(rt_uint32_t time_ms)
{
    rt_uint32_t time_cnt = 0;
    while (time_cnt <= (time_ms / 100)) {
        time_cnt++;
        rt_thread_mdelay(100);
        if (init_flag == 1) return RT_EOK;
    }
    return -RT_ETIMEOUT;
}

static void _wiced_irq_handler(void *param)
{
    wwd_thread_notify_irq();
}

static void wifi_init_thread_entry(void *parameter)
{
    rt_pin_mode(PIN_WIFI_IRQ, PIN_MODE_INPUT_PULLUP);
    rt_pin_attach_irq(PIN_WIFI_IRQ, PIN_IRQ_MODE_RISING_FALLING, _wiced_irq_handler, RT_NULL);
    rt_pin_irq_enable(PIN_WIFI_IRQ, PIN_IRQ_ENABLE);

    wifi_hw_init();
    rt_thread_delay(WIFI_INIT_WAIT_TIME);
    rt_wlan_set_mode(RT_WLAN_DEVICE_STA_NAME, RT_WLAN_STATION);
    init_flag = 1;
}

int rt_hw_wlan_init(void)
{
    if (init_flag == 1) return RT_EOK;
#ifdef BSP_USING_WIFI_THREAD_INIT
    rt_thread_t tid = rt_thread_create("wifi_init", wifi_init_thread_entry, RT_NULL,
                                       WIFI_INIT_THREAD_STACK_SIZE, WIFI_INIT_THREAD_PRIORITY, 20);
    if (tid) {
        rt_thread_startup(tid);
        return RT_EOK;
    }
    return -RT_ERROR;
#else
    wifi_init_thread_entry(RT_NULL);
    return RT_EOK;
#endif
}

#endif
