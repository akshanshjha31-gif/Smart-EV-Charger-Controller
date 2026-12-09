/**
 * @file    safety_monitor.h
 * @brief   Sensor limit checks (FR-04, FR-05) and the communication watchdog (FR-10).
 *
 * The monitor converts one sensor sample into a mask of *present* fault causes.
 * Latching is the fault manager's job. Threshold rule: value > trip => cause present.
 * Overtemperature uses hysteresis: once present, it stays present until
 * temp <= trip - hysteresis. Portable C99, no hardware dependencies.
 */
#ifndef SAFETY_MONITOR_H
#define SAFETY_MONITOR_H

#include <stdbool.h>
#include <stdint.h>

#include "app_types.h"

typedef struct {
    bool ot_present; /**< overtemperature hysteresis memory */
} safety_monitor_t;

/** Causes this monitor is responsible for (everything it can set or clear). */
#define SAFETY_SENSOR_FAULTS                                                     \
    (fault_mask_t)(FAULT_BIT(FAULT_OVERCURRENT) | FAULT_BIT(FAULT_OVERTEMP) |    \
                   FAULT_BIT(FAULT_OVERVOLTAGE) | FAULT_BIT(FAULT_EMERGENCY_STOP) | \
                   FAULT_BIT(FAULT_INTERNAL))

void safety_monitor_init(safety_monitor_t *sm);

/** True if every value is inside the plausible range of docs/requirements.md 1.1. */
bool safety_reading_plausible(const sensor_reading_t *r);

/**
 * Evaluate one sample.
 * An invalid or implausible sample yields FAULT_INTERNAL only: its values cannot be trusted
 * for limit checks. The overtemperature memory is kept unchanged in that case.
 * A NULL argument yields FAULT_INTERNAL (fail-safe).
 * @return mask of fault causes present in this sample.
 */
fault_mask_t safety_monitor_evaluate(safety_monitor_t *sm, const sensor_reading_t *r,
                                     const safety_limits_t *lim);

/* ---------------------------------------------------------------- comm watchdog (FR-10) */

typedef struct {
    bool     armed;
    uint32_t last_refresh_ms;
} comm_watchdog_t;

void comm_wd_init(comm_watchdog_t *wd);
/** Arm and restart the timer (called on entry to CHARGING). */
void comm_wd_arm(comm_watchdog_t *wd, uint32_t now_ms);
/** Disarm (called whenever CHARGING is left). */
void comm_wd_disarm(comm_watchdog_t *wd);
/** Refresh; only the HEARTBEAT command calls this. Ignored while disarmed. */
void comm_wd_refresh(comm_watchdog_t *wd, uint32_t now_ms);
/** True if armed and at least @p timeout_ms have elapsed since the last refresh. */
bool comm_wd_expired(const comm_watchdog_t *wd, uint32_t now_ms, uint32_t timeout_ms);

#endif /* SAFETY_MONITOR_H */
