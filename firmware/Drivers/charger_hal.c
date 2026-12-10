/*
 * charger_hal.c - board I/O for the STM32F103C8 "Blue Pill".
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

    /* Write the output latches before switching the pins to output mode, so they
     * come up at the safe level instead of glitching to whatever ODR held. */
    HAL_GPIO_WritePin(CONTACTOR_PORT, CONTACTOR_PIN, GPIO_PIN_RESET);
    HAL_GPIO_WritePin(FAULT_LED_PORT, FAULT_LED_PIN, GPIO_PIN_RESET);
    HAL_GPIO_WritePin(BOARD_LED_PORT, BOARD_LED_PIN, GPIO_PIN_SET);    /* active low: off */

    GPIO_InitTypeDef gpio = {0};
    gpio.Mode  = GPIO_MODE_OUTPUT_PP;
    gpio.Pull  = GPIO_NOPULL;
    gpio.Speed = GPIO_SPEED_FREQ_LOW;
    gpio.Pin   = CONTACTOR_PIN | FAULT_LED_PIN;
    HAL_GPIO_Init(GPIOB, &gpio);

    gpio.Pin   = BOARD_LED_PIN;
    HAL_GPIO_Init(BOARD_LED_PORT, &gpio);

    gpio.Mode  = GPIO_MODE_INPUT;
    gpio.Pull  = GPIO_PULLUP;
    gpio.Pin   = ESTOP_PIN;
    HAL_GPIO_Init(ESTOP_PORT, &gpio);
}

void charger_hal_set_contactor(bool closed)
{
    HAL_GPIO_WritePin(CONTACTOR_PORT, CONTACTOR_PIN, closed ? GPIO_PIN_SET : GPIO_PIN_RESET);
    HAL_GPIO_WritePin(BOARD_LED_PORT, BOARD_LED_PIN, closed ? GPIO_PIN_RESET : GPIO_PIN_SET);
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
    CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
    DWT->CYCCNT = 0u;
    DWT->CTRL  |= DWT_CTRL_CYCCNTENA_Msk;
}

uint32_t charger_hal_cycle_count(void)
{
    /* Wraps every ~60 s at 72 MHz; differences of a few ms are still correct. */
    return DWT->CYCCNT;
}

void charger_hal_force_safe(void)
{
    /* BSRR: the upper half resets pins, the lower half sets them, in one atomic write. */
    CONTACTOR_PORT->BSRR = (uint32_t)CONTACTOR_PIN << 16u;     /* contactor open */
    BOARD_LED_PORT->BSRR = (uint32_t)BOARD_LED_PIN;            /* board LED off  */
    FAULT_LED_PORT->BSRR = (uint32_t)FAULT_LED_PIN;            /* fault LED on   */
}
