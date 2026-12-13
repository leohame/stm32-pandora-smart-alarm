#include "main.h"
#include "stm32l4xx_it.h"
#include "pc_remote.h"

void NMI_Handler(void)
{
    while (1) {}
}

void MemManage_Handler(void)
{
    while (1) {}
}

void BusFault_Handler(void)
{
    while (1) {}
}

void UsageFault_Handler(void)
{
    while (1) {}
}

void SVC_Handler(void)
{
}

void DebugMon_Handler(void)
{
}

/* PendSV_Handler and HardFault_Handler are defined in RT-Thread context_gcc.S */
/* SysTick_Handler is defined in bsp/board.c */

void USART1_IRQHandler(void)
{
    uint32_t isr = USART1->ISR;
    if ((isr & USART_ISR_RXNE) != 0U) {
        uint8_t ch = (uint8_t)(USART1->RDR & 0xFFU);
        PcRemote_RxByteISR(ch);
    }
    if ((isr & (USART_ISR_ORE | USART_ISR_FE | USART_ISR_NE | USART_ISR_PE)) != 0U) {
        USART1->ICR = USART_ICR_ORECF | USART_ICR_FECF | USART_ICR_NECF | USART_ICR_PECF;
    }
}
