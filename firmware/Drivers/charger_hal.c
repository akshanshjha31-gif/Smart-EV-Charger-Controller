/**
 * @file    charger_hal.c
 * @brief   Board I/O for the STM32F103C8 "Blue Pill".
 */
#include "charger_hal.h"

#include "stm32f1xx_hal.h"

#define CONTACTOR_PORT   GPIOB
#define CONTACTOR_PIN    GPIO_PIN_12
#define BOARD_LED_PORT   GPIOC
#define BOARD_LED_PIN    GPIO_PIN_13
#define FAULT_LED_PORT   GPIOB
#define FAULT_LED_PIN    GPIO_PIN_13
#define ESTOP_PORT       GPIOB
#define ESTOP_PIN        GPIO_PIN_14

void charger_hal_early_init(void)
{
    __HAL_RCC_GPIOB_CLK_ENABLE();
    __HAL_RCC_GPIOC_CLK_ENABLE();

    /* Set the output latches to the safe level BEFORE switching the pins to outputs,
     * so they never drive the active level, not even for one instruction. */
    HAL_GPIO_WritePin(CONTACTOR_PORT, CONTACTOR_PIN, GPIO_PIN_RESET);   /* OFF */
    HAL_GPIO_WritePin(FAULT_LED_PORT, FAULT_LED_PIN, GPIO_PIN_RESET);   /* OFF */
    HAL_GPIO_WritePin(BOARD_LED_PORT, BOARD_LED_PIN, GPIO_PIN_SET);     /* OFF (active low) */

    GPIO_InitTypeDef g = {0};
    g.Mode  = GPIO_MODE_OUTPUT_PP;
    g.Pull  = GPIO_NOPULL;
    g.Speed = GPIO_SPEED_FREQ_LOW;
    g.Pin   = CONTACTOR_PIN | FAULT_LED_PIN;
    HAL_GPIO_Init(GPIOB, &g);
    g.Pin   = BOARD_LED_PIN;
    HAL_GPIO_Init(BOARD_LED_PORT, &g);

    g.Mode  = GPIO_MODE_INPUT;
    g.Pull  = GPIO_PULLUP;
    g.Pin   = ESTOP_PIN;
    HAL_GPIO_Init(ESTOP_PORT, &g);
}

void charger_hal_set_contactor(bool enabled)
{
    HAL_GPIO_WritePin(CONTACTOR_PORT, CONTACTOR_PIN, enabled ? GPIO_PIN_SET : GPIO_PIN_RESET);
    HAL_GPIO_WritePin(BOARD_LED_PORT, BOARD_LED_PIN, enabled ? GPIO_PIN_RESET : GPIO_PIN_SET);
}

void charger_hal_set_fault_led(bool on)
{
    HAL_GPIO_WritePin(FAULT_LED_PORT, FAULT_LED_PIN, on ? GPIO_PIN_SET : GPIO_PIN_RESET);
}

bool charger_hal_estop_pressed(void)
{
    return HAL_GPIO_ReadPin(ESTOP_PORT, ESTOP_PIN) == GPIO_PIN_RESET;
}

void charger_hal_cycle_counter_init(void)
{
    CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;  /* enable the DWT unit */
    DWT->CYCCNT = 0u;
    DWT->CTRL  |= DWT_CTRL_CYCCNTENA_Msk;
}

uint32_t charger_hal_cycle_count(void)
{
    return DWT->CYCCNT; /* wraps every 2^32 / 72 MHz = 59.6 s; differences stay valid */
}

void charger_hal_force_safe(void)
{
    /* BSRR writes are atomic: upper half resets, lower half sets. */
    CONTACTOR_PORT->BSRR = (uint32_t)CONTACTOR_PIN << 16u;  /* contactor OFF */
    BOARD_LED_PORT->BSRR = (uint32_t)BOARD_LED_PIN;          /* board LED OFF */
    FAULT_LED_PORT->BSRR = (uint32_t)FAULT_LED_PIN;          /* fault LED ON  */
}
