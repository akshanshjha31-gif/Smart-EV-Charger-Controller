/**
 * @file    sensor_backend.h
 * @brief   Simulated electrical sensor backend (FR-04). Portable C99, no HAL.
 *
 * Model:
 *   - voltage    : SIM_NOMINAL_VOLTAGE_MV unless overridden
 *   - temperature: SIM_NOMINAL_TEMP_DC unless overridden
 *   - current    : the active current limit while the contactor is ON, else 0 mA
 *                  (the simulated vehicle draws exactly what it is offered),
 *                  unless overridden
 *   - e-stop     : released unless injected
 * Overrides stay in force until INJECT_CLEAR. A physical ADC/GPIO backend would
 * implement the same read function in a separate file.
 */
#ifndef SENSOR_BACKEND_H
#define SENSOR_BACKEND_H

#include <stdbool.h>
#include <stdint.h>

#include "app_types.h"

void sensor_sim_init(void);

/** Produce one sample. Always returns true unless a sensor failure is simulated. */
bool sensor_sim_read(sensor_reading_t *out, bool contactor_on, uint8_t current_limit_a);

/**
 * Apply an injection. @p value is the override in internal units (mA, mV, 0.1 degC);
 * it is ignored for EMERGENCY_STOP and CLEAR.
 */
bool sensor_sim_inject(inject_kind_t kind, int32_t value);

/** Simulate a failed sensor read (drives fault 0x07). Host simulator / tests only. */
void sensor_sim_set_failed(bool failed);

#endif /* SENSOR_BACKEND_H */
