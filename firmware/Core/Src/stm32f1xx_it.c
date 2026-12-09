/**
 * @file    stm32f1xx_it.c
 * @brief   Cortex-M3 exception and peripheral interrupt handlers.
 *
 * Every handler is short (NFR-03). Fault exceptions force the outputs safe with direct
 * register writes (the HAL state may be corrupt) and wait for the watchdog reset.
 */
#include "stm32f1xx_hal.h"

#include "charger_hal.h"
#include "comms_uart.h"

void NMI_Handler(void);
void HardFault_Handler(void);
void MemManage_Handler(void);
void BusFault_Handler(void);
void UsageFault_Handler(void);
void SVC_Handler(void);
void DebugMon_Handler(void);
void PendSV_Handler(void);
void SysTick_Handler(void);
void USART1_IRQHandler(void);

static void fatal(void)
{
    charger_hal_force_safe();
    for (;;) {
        /* The IWDG resets the MCU. */
    }
}

void NMI_Handler(void)        { fatal(); }
void HardFault_Handler(void)  { fatal(); }
void MemManage_Handler(void)  { fatal(); }
void BusFault_Handler(void)   { fatal(); }
void UsageFault_Handler(void) { fatal(); }
void SVC_Handler(void)        {}
void DebugMon_Handler(void)   {}
void PendSV_Handler(void)     {}

void SysTick_Handler(void)
{
    HAL_IncTick();              /* uwTick++ : a single 32-bit store */
}

void USART1_IRQHandler(void)
{
    comms_uart_irq_handler();
}
