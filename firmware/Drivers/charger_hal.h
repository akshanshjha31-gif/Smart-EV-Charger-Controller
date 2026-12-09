/**
 * @file    charger_hal.h
 * @brief   Board I/O for the STM32F103C8 "Blue Pill": simulated contactor, LEDs,
 *          e-stop button and the DWT cycle counter (FR-06).
 *
 * Pin map (low-voltage indicators only, never connect to mains switching hardware):
 *   PB12  contactor output      push-pull, active HIGH  -> external LED + resistor
 *   PC13  on-board LED          mirrors the contactor, active LOW (board wiring)
 *   PB13  fault LED             push-pull, active HIGH  -> external LED + resistor
 *   PB14  e-stop button input   pull-up, button to GND => pressed = LOW
 *
 * During reset and until charger_hal_early_init() runs, the pins are floating inputs.
 * A real design needs an external pull-down on the contactor driver input so that
 * this window is also OFF (documented limitation).
 */
#ifndef CHARGER_HAL_H
#define CHARGER_HAL_H

#include <stdbool.h>
#include <stdint.h>

/** First call in main(): drive every output to its safe level (contactor OFF). */
void     charger_hal_early_init(void);

/** The only function that drives the contactor pin (called from the control step). */
void     charger_hal_set_contactor(bool enabled);
void     charger_hal_set_fault_led(bool on);
/** true while the (optional) physical e-stop button is pressed. */
bool     charger_hal_estop_pressed(void);

/** Enable the DWT cycle counter (Cortex-M3). */
void     charger_hal_cycle_counter_init(void);
uint32_t charger_hal_cycle_count(void);

/** Fail-safe for fault handlers: contactor OFF with direct register access (no HAL). */
void     charger_hal_force_safe(void);

#endif /* CHARGER_HAL_H */
