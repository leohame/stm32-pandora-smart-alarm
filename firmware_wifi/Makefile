TARGET = pandora_alarm_wifi

CC = D:/aasoftwares/Armtoolchain/bin/arm-none-eabi-gcc.exe
AS = D:/aasoftwares/Armtoolchain/bin/arm-none-eabi-gcc.exe -x assembler-with-cpp
OBJCOPY = D:/aasoftwares/Armtoolchain/bin/arm-none-eabi-objcopy.exe
SIZE = D:/aasoftwares/Armtoolchain/bin/arm-none-eabi-size.exe

BUILD_DIR = build

MCU = -mcpu=cortex-m4 -mthumb -mfpu=fpv4-sp-d16 -mfloat-abi=hard

C_DEFS = \
-DUSE_HAL_DRIVER \
-DSTM32L475xx \
-DRT_USING_NEWLIB \
-DHAVE_SIGVAL \
-DHAVE_SIGEVENT \
-DHAVE_SIGINFO

C_INCLUDES = \
-ICore/Inc \
-Ibsp \
-IDrivers/STM32L4xx_HAL_Driver/Inc \
-IDrivers/STM32L4xx_HAL_Driver/Inc/Legacy \
-IDrivers/CMSIS/Device/ST/STM32L4xx/Include \
-IDrivers/CMSIS/Include \
-Irt-thread/include \
-Irt-thread/include/libc \
-Irt-thread/components/drivers/include \
-Irt-thread/components/drivers/wlan \
-Irt-thread/components/net/netdev/include \
-Irt-thread/components/net/lwip_dhcpd \
-Irt-thread/components/net/lwip-2.0.2/src \
-Irt-thread/components/net/lwip-2.0.2/src/include \
-Irt-thread/components/net/lwip-2.0.2/src/include/ipv4 \
-Irt-thread/components/net/lwip-2.0.2/src/arch/include \
-Irt-thread/components/net/lwip-2.0.2/src/include/netif \
-Irt-thread/components/net/lwip-2.0.2/src/include/posix

CFLAGS = $(MCU) $(C_DEFS) $(C_INCLUDES) -std=gnu11 -Os -Wall -Wno-unused-parameter -Wno-sign-compare -ffunction-sections -fdata-sections -MMD -MP
ASFLAGS = $(MCU) -c -g -Wall -Wa,-mimplicit-it=thumb -fdata-sections -ffunction-sections

LDSCRIPT = stm32l475ve.ld
LIBS = -Lwifi_lib -lwifi_6181_0.2.5_armcm4_gcc -lc -lm
LDFLAGS = $(MCU) -specs=nano.specs -T$(LDSCRIPT) $(LIBS) -Wl,-Map=$(BUILD_DIR)/$(TARGET).map,--cref -Wl,--gc-sections -Wl,-u,Reset_Handler

CORE_SRCS = $(wildcard Core/Src/*.c)
BSP_SRCS  = \
bsp/board.c \
bsp/drv_clock.c \
bsp/drv_gpio.c \
bsp/drv_sdio_adapter.c \
bsp/drv_wlan.c \
bsp/stm32_sdio.c

RTT_KERNEL_SRCS = $(wildcard rt-thread/src/*.c) \
rt-thread/libcpu/arm/cortex-m4/cpuport.c

RTT_DRV_SRCS = \
rt-thread/components/drivers/pin.c \
$(wildcard rt-thread/components/drivers/src/*.c) \
rt-thread/components/drivers/sdio/mmcsd_core.c \
rt-thread/components/drivers/sdio/sd.c \
rt-thread/components/drivers/sdio/sdio.c \
rt-thread/components/drivers/sdio/mmc.c \
$(wildcard rt-thread/components/drivers/wlan/*.c)

LWIP_SRCS = \
rt-thread/components/net/lwip-2.0.2/src/arch/sys_arch.c \
rt-thread/components/net/lwip-2.0.2/src/api/api_lib.c \
rt-thread/components/net/lwip-2.0.2/src/api/api_msg.c \
rt-thread/components/net/lwip-2.0.2/src/api/err.c \
rt-thread/components/net/lwip-2.0.2/src/api/netbuf.c \
rt-thread/components/net/lwip-2.0.2/src/api/netdb.c \
rt-thread/components/net/lwip-2.0.2/src/api/netifapi.c \
rt-thread/components/net/lwip-2.0.2/src/api/sockets.c \
rt-thread/components/net/lwip-2.0.2/src/api/tcpip.c \
rt-thread/components/net/lwip-2.0.2/src/core/def.c \
rt-thread/components/net/lwip-2.0.2/src/core/dns.c \
rt-thread/components/net/lwip-2.0.2/src/core/inet_chksum.c \
rt-thread/components/net/lwip-2.0.2/src/core/init.c \
rt-thread/components/net/lwip-2.0.2/src/core/ip.c \
rt-thread/components/net/lwip-2.0.2/src/core/memp.c \
rt-thread/components/net/lwip-2.0.2/src/core/netif.c \
rt-thread/components/net/lwip-2.0.2/src/core/pbuf.c \
rt-thread/components/net/lwip-2.0.2/src/core/raw.c \
rt-thread/components/net/lwip-2.0.2/src/core/stats.c \
rt-thread/components/net/lwip-2.0.2/src/core/sys.c \
rt-thread/components/net/lwip-2.0.2/src/core/tcp.c \
rt-thread/components/net/lwip-2.0.2/src/core/tcp_in.c \
rt-thread/components/net/lwip-2.0.2/src/core/tcp_out.c \
rt-thread/components/net/lwip-2.0.2/src/core/timeouts.c \
rt-thread/components/net/lwip-2.0.2/src/core/udp.c \
rt-thread/components/net/lwip-2.0.2/src/core/ipv4/autoip.c \
rt-thread/components/net/lwip-2.0.2/src/core/ipv4/dhcp.c \
rt-thread/components/net/lwip-2.0.2/src/core/ipv4/etharp.c \
rt-thread/components/net/lwip-2.0.2/src/core/ipv4/icmp.c \
rt-thread/components/net/lwip-2.0.2/src/core/ipv4/igmp.c \
rt-thread/components/net/lwip-2.0.2/src/core/ipv4/ip4.c \
rt-thread/components/net/lwip-2.0.2/src/core/ipv4/ip4_addr.c \
rt-thread/components/net/lwip-2.0.2/src/core/ipv4/ip4_frag.c \
rt-thread/components/net/lwip-2.0.2/src/netif/ethernet.c \
rt-thread/components/net/lwip-2.0.2/src/netif/ethernetif.c \
rt-thread/components/net/lwip-2.0.2/src/netif/lowpan6.c \
rt-thread/components/net/lwip_dhcpd/dhcp_server.c \
$(wildcard rt-thread/components/net/netdev/src/*.c)

HAL_SRCS = \
Drivers/STM32L4xx_HAL_Driver/Src/stm32l4xx_hal.c \
Drivers/STM32L4xx_HAL_Driver/Src/stm32l4xx_hal_cortex.c \
Drivers/STM32L4xx_HAL_Driver/Src/stm32l4xx_hal_dma.c \
Drivers/STM32L4xx_HAL_Driver/Src/stm32l4xx_hal_dma_ex.c \
Drivers/STM32L4xx_HAL_Driver/Src/stm32l4xx_hal_exti.c \
Drivers/STM32L4xx_HAL_Driver/Src/stm32l4xx_hal_flash.c \
Drivers/STM32L4xx_HAL_Driver/Src/stm32l4xx_hal_flash_ex.c \
Drivers/STM32L4xx_HAL_Driver/Src/stm32l4xx_hal_flash_ramfunc.c \
Drivers/STM32L4xx_HAL_Driver/Src/stm32l4xx_hal_gpio.c \
Drivers/STM32L4xx_HAL_Driver/Src/stm32l4xx_hal_i2c.c \
Drivers/STM32L4xx_HAL_Driver/Src/stm32l4xx_hal_i2c_ex.c \
Drivers/STM32L4xx_HAL_Driver/Src/stm32l4xx_hal_lptim.c \
Drivers/STM32L4xx_HAL_Driver/Src/stm32l4xx_hal_pwr.c \
Drivers/STM32L4xx_HAL_Driver/Src/stm32l4xx_hal_pwr_ex.c \
Drivers/STM32L4xx_HAL_Driver/Src/stm32l4xx_hal_rcc.c \
Drivers/STM32L4xx_HAL_Driver/Src/stm32l4xx_hal_rcc_ex.c \
Drivers/STM32L4xx_HAL_Driver/Src/stm32l4xx_hal_rtc.c \
Drivers/STM32L4xx_HAL_Driver/Src/stm32l4xx_hal_rtc_ex.c \
Drivers/STM32L4xx_HAL_Driver/Src/stm32l4xx_hal_sd.c \
Drivers/STM32L4xx_HAL_Driver/Src/stm32l4xx_hal_sd_ex.c \
Drivers/STM32L4xx_HAL_Driver/Src/stm32l4xx_hal_spi.c \
Drivers/STM32L4xx_HAL_Driver/Src/stm32l4xx_hal_spi_ex.c \
Drivers/STM32L4xx_HAL_Driver/Src/stm32l4xx_hal_tim.c \
Drivers/STM32L4xx_HAL_Driver/Src/stm32l4xx_hal_tim_ex.c \
Drivers/STM32L4xx_HAL_Driver/Src/stm32l4xx_hal_uart.c \
Drivers/STM32L4xx_HAL_Driver/Src/stm32l4xx_hal_uart_ex.c

ASM_SRCS = \
Core/startup_stm32l475xx.s \
rt-thread/libcpu/arm/cortex-m4/context_gcc.S \
wifi_lib/ap6181_fw.S

C_SRCS = $(CORE_SRCS) $(BSP_SRCS) $(RTT_KERNEL_SRCS) $(RTT_DRV_SRCS) $(LWIP_SRCS) $(HAL_SRCS)

OBJS = $(addprefix $(BUILD_DIR)/,$(C_SRCS:.c=.o)) \
       $(addprefix $(BUILD_DIR)/,$(ASM_SRCS:.s=.o))
OBJS := $(OBJS:.S=.o)

DEPS = $(OBJS:.o=.d)

all: $(BUILD_DIR)/$(TARGET).elf $(BUILD_DIR)/$(TARGET).bin $(BUILD_DIR)/$(TARGET).hex

$(BUILD_DIR)/%.o: %.c Makefile | $(BUILD_DIR)
	@if not exist "$(subst /,\,$(dir $@))" mkdir "$(subst /,\,$(dir $@))"
	$(CC) -c $(CFLAGS) $< -o $@

$(BUILD_DIR)/%.o: %.s Makefile | $(BUILD_DIR)
	@if not exist "$(subst /,\,$(dir $@))" mkdir "$(subst /,\,$(dir $@))"
	$(AS) -c $(ASFLAGS) $< -o $@

$(BUILD_DIR)/%.o: %.S Makefile | $(BUILD_DIR)
	@if not exist "$(subst /,\,$(dir $@))" mkdir "$(subst /,\,$(dir $@))"
	$(AS) -c $(ASFLAGS) $< -o $@

$(BUILD_DIR)/$(TARGET).elf: $(OBJS)
	$(CC) $(OBJS) $(LDFLAGS) -o $@
	$(SIZE) $@

$(BUILD_DIR)/$(TARGET).bin: $(BUILD_DIR)/$(TARGET).elf
	$(OBJCOPY) -O binary -S $< $@

$(BUILD_DIR)/$(TARGET).hex: $(BUILD_DIR)/$(TARGET).elf
	$(OBJCOPY) -O ihex $< $@

$(BUILD_DIR):
	@if not exist $(BUILD_DIR) mkdir $(BUILD_DIR)

clean:
	@if exist $(BUILD_DIR) rmdir /s /q $(BUILD_DIR)

flash: all
	"C:/Program Files/STMicroelectronics/STM32Cube/STM32CubeProgrammer/bin/STM32_Programmer_CLI.exe" -c port=SWD -w $(BUILD_DIR)/$(TARGET).bin 0x08000000 -v -rst

-include $(DEPS)
