/*
 * safety_monitor.h - limit checks on sensor readings, and the comm watchdog.
 *
 * The monitor turns one sensor reading into a mask of fault causes that are present
 * right now. It does not latch anything; that is the fault manager's job.
 *
 * Trip rule: value > trip threshold. Overtemperature has hysteresis so it does not
 * chatter around the threshold: it trips above ot_trip and releases only at or below
 * ot_trip - ot_hyst.
 */
#ifndef SAFETY_MONITOR_H
#define SAFETY_MONITOR_H

#include <stdbool.h>
#include <stdint.h>

#include "app_types.h"

/* The causes safety_monitor_evaluate() owns. The comm timeout and config faults are
 * decided elsewhere. */
#define SAFETY_MONITOR_FAULTS                                                       \
    (fault_mask_t)(FAULT_BIT(FAULT_OVERCURRENT) | FAULT_BIT(FAULT_OVERTEMP) |       \
                   FAULT_BIT(FAULT_OVERVOLTAGE) | FAULT_BIT(FAULT_EMERGENCY_STOP) | \
                   FAULT_BIT(FAULT_INTERNAL))

typedef struct {
    bool overtemp;          /* hysteresis memory */
} safety_monitor_t;

void safety_monitor_init(safety_monitor_t *mon);

/* True if the reading is valid and every value is within its plausible range. */
bool sensor_reading_plausible(const sensor_reading_t *reading);

/*
 * An implausible reading reports FAULT_INTERNAL only: its values cannot be trusted
 * for the limit checks, and the overtemperature memory is left as it was.
 */
fault_mask_t safety_monitor_evaluate(safety_monitor_t *mon, const sensor_reading_t *reading,
                                     const safety_limits_t *limits);

/*
 * Comm watchdog: while CHARGING, the host must send HEARTBEAT at least every
 * comm_timeout_ms, otherwise fault 0x05 stops the charge. Outside CHARGING it is
 * disarmed, so an idle charger with no host connected does not fault.
 */
typedef struct {
    bool     armed;
    uint32_t last_refresh_ms;
} comm_watchdog_t;

void comm_wd_init(comm_watchdog_t *wd);
void comm_wd_arm(comm_watchdog_t *wd, uint32_t now_ms);
void comm_wd_disarm(comm_watchdog_t *wd);
void comm_wd_refresh(comm_watchdog_t *wd, uint32_t now_ms);    /* ignored while disarmed */
bool comm_wd_expired(const comm_watchdog_t *wd, uint32_t now_ms, uint32_t timeout_ms);

#endif /* SAFETY_MONITOR_H */
