/*
 * sensor_backend.h - simulated current/voltage/temperature sensors.
 *
 * There is no analog front end on the Blue Pill, so the readings are simulated:
 *   voltage      SIM_NOMINAL_VOLTAGE_MV
 *   temperature  SIM_NOMINAL_TEMP_DECI_C
 *   current      the current limit while the contactor is closed, else 0
 *                (the simulated car draws exactly what it is offered)
 *   e-stop       released
 * INJECT overrides a value until INJECT CLEAR. A real ADC backend would provide the
 * same read function; the application would not change.
 */
#ifndef SENSOR_BACKEND_H
#define SENSOR_BACKEND_H

#include <stdbool.h>
#include <stdint.h>

#include "app_types.h"

void sensor_sim_init(void);

/* Returns false (and valid = false) while a sensor failure is being simulated. */
bool sensor_sim_read(sensor_reading_t *out, bool contactor_closed, uint8_t current_limit_a);

/* value is in internal units (mA, mV, 0.1 degC); ignored for EMERGENCY_STOP and CLEAR. */
bool sensor_sim_inject(inject_kind_t kind, int32_t value);

/* Host simulator only: make reads fail, to exercise fault 0x07. */
void sensor_sim_set_failed(bool failed);

#endif /* SENSOR_BACKEND_H */
