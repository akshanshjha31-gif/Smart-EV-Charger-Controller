/*
 * charger_hal.h - board I/O for the STM32F103C8 "Blue Pill".
 *
 *   PB12  contactor output   push-pull, high = closed  (LED + resistor on the bench)
 *   PC13  on-board LED       mirrors the contactor; the LED is wired active low
 *   PB13  fault LED          push-pull, high = on
 *   PB14  e-stop button      internal pull-up, button to GND, low = pressed
 *
 * Between reset and charger_hal_early_init() the pins float. On real hardware the
 * contactor driver needs an external pull-down so it stays open during that window.
 */
#ifndef CHARGER_HAL_H
#define CHARGER_HAL_H

#include <stdbool.h>
#include <stdint.h>

/* Call first thing in main(): every output to its safe level. */
void     charger_hal_early_init(void);

void     charger_hal_set_contactor(bool closed);
void     charger_hal_set_fault_led(bool on);
bool     charger_hal_estop_pressed(void);

/* DWT cycle counter, used to measure loop and fault-response times. */
void     charger_hal_cycle_counter_init(void);
uint32_t charger_hal_cycle_count(void);

/* For fault handlers: open the contactor with a direct register write (no HAL). */
void     charger_hal_force_safe(void);

#endif /* CHARGER_HAL_H */
