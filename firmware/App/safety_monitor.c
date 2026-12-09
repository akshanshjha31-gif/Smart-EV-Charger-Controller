/**
 * @file    safety_monitor.c
 * @brief   Sensor limit checks and communication watchdog.
 */
#include "safety_monitor.h"

#include <stddef.h>

#include "app_config.h"

void safety_monitor_init(safety_monitor_t *sm)
{
    if (sm != NULL) {
        sm->ot_present = false;
    }
}

bool safety_reading_plausible(const sensor_reading_t *r)
{
    if ((r == NULL) || !r->valid) {
        return false;
    }
    return (r->current_ma >= SENSOR_CURRENT_MIN_MA) && (r->current_ma <= SENSOR_CURRENT_MAX_MA) &&
           (r->voltage_mv >= SENSOR_VOLTAGE_MIN_MV) && (r->voltage_mv <= SENSOR_VOLTAGE_MAX_MV) &&
           (r->temp_dc >= SENSOR_TEMP_MIN_DC) && (r->temp_dc <= SENSOR_TEMP_MAX_DC);
}

fault_mask_t safety_monitor_evaluate(safety_monitor_t *sm, const sensor_reading_t *r,
                                     const safety_limits_t *lim)
{
    if ((sm == NULL) || (lim == NULL) || !safety_reading_plausible(r)) {
        return FAULT_BIT(FAULT_INTERNAL);
    }

    fault_mask_t m = 0u;

    if (r->current_ma > lim->oc_trip_ma) {
        m = (fault_mask_t)(m | FAULT_BIT(FAULT_OVERCURRENT));
    }
    if (r->voltage_mv > lim->ov_trip_mv) {
        m = (fault_mask_t)(m | FAULT_BIT(FAULT_OVERVOLTAGE));
    }
    if (r->estop_active) {
        m = (fault_mask_t)(m | FAULT_BIT(FAULT_EMERGENCY_STOP));
    }

    /* Overtemperature with hysteresis: set above trip, release at or below trip - hyst. */
    const int32_t release_dc = (int32_t)lim->ot_trip_dc - (int32_t)lim->ot_hyst_dc;
    if (r->temp_dc > lim->ot_trip_dc) {
        sm->ot_present = true;
    } else if ((int32_t)r->temp_dc <= release_dc) {
        sm->ot_present = false;
    } else {
        /* inside the hysteresis band: keep the previous decision */
    }
    if (sm->ot_present) {
        m = (fault_mask_t)(m | FAULT_BIT(FAULT_OVERTEMP));
    }

    return m;
}

/* ---------------------------------------------------------------- comm watchdog */

void comm_wd_init(comm_watchdog_t *wd)
{
    if (wd != NULL) {
        wd->armed = false;
        wd->last_refresh_ms = 0u;
    }
}

void comm_wd_arm(comm_watchdog_t *wd, uint32_t now_ms)
{
    if (wd != NULL) {
        wd->armed = true;
        wd->last_refresh_ms = now_ms;
    }
}

void comm_wd_disarm(comm_watchdog_t *wd)
{
    if (wd != NULL) {
        wd->armed = false;
    }
}

void comm_wd_refresh(comm_watchdog_t *wd, uint32_t now_ms)
{
    if ((wd != NULL) && wd->armed) {
        wd->last_refresh_ms = now_ms;
    }
}

bool comm_wd_expired(const comm_watchdog_t *wd, uint32_t now_ms, uint32_t timeout_ms)
{
    return (wd != NULL) && wd->armed && (elapsed_ms(now_ms, wd->last_refresh_ms) >= timeout_ms);
}
