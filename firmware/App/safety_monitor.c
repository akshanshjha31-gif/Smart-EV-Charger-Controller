/*
 * safety_monitor.c - limit checks on sensor readings, and the comm watchdog.
 */
#include "safety_monitor.h"

#include "app_config.h"

void safety_monitor_init(safety_monitor_t *mon)
{
    mon->overtemp = false;
}

bool sensor_reading_plausible(const sensor_reading_t *reading)
{
    if (!reading->valid) {
        return false;
    }
    return (reading->current_ma >= SENSOR_CURRENT_MIN_MA) &&
           (reading->current_ma <= SENSOR_CURRENT_MAX_MA) &&
           (reading->voltage_mv >= SENSOR_VOLTAGE_MIN_MV) &&
           (reading->voltage_mv <= SENSOR_VOLTAGE_MAX_MV) &&
           (reading->temp_deci_c >= SENSOR_TEMP_MIN_DECI_C) &&
           (reading->temp_deci_c <= SENSOR_TEMP_MAX_DECI_C);
}

fault_mask_t safety_monitor_evaluate(safety_monitor_t *mon, const sensor_reading_t *reading,
                                     const safety_limits_t *limits)
{
    if (!sensor_reading_plausible(reading)) {
        return FAULT_BIT(FAULT_INTERNAL);
    }

    fault_mask_t causes = 0u;

    if (reading->current_ma > limits->oc_trip_ma) {
        causes |= FAULT_BIT(FAULT_OVERCURRENT);
    }
    if (reading->voltage_mv > limits->ov_trip_mv) {
        causes |= FAULT_BIT(FAULT_OVERVOLTAGE);
    }
    if (reading->estop_active) {
        causes |= FAULT_BIT(FAULT_EMERGENCY_STOP);
    }

    const int32_t release_deci_c = (int32_t)limits->ot_trip_deci_c - limits->ot_hyst_deci_c;
    if (reading->temp_deci_c > limits->ot_trip_deci_c) {
        mon->overtemp = true;
    } else if (reading->temp_deci_c <= release_deci_c) {
        mon->overtemp = false;
    }
    /* In between, inside the hysteresis band, the previous decision stands. */

    if (mon->overtemp) {
        causes |= FAULT_BIT(FAULT_OVERTEMP);
    }
    return causes;
}

void comm_wd_init(comm_watchdog_t *wd)
{
    wd->armed = false;
    wd->last_refresh_ms = 0u;
}

void comm_wd_arm(comm_watchdog_t *wd, uint32_t now_ms)
{
    wd->armed = true;
    wd->last_refresh_ms = now_ms;
}

void comm_wd_disarm(comm_watchdog_t *wd)
{
    wd->armed = false;
}

void comm_wd_refresh(comm_watchdog_t *wd, uint32_t now_ms)
{
    if (wd->armed) {
        wd->last_refresh_ms = now_ms;
    }
}

bool comm_wd_expired(const comm_watchdog_t *wd, uint32_t now_ms, uint32_t timeout_ms)
{
    return wd->armed && (elapsed_ms(now_ms, wd->last_refresh_ms) >= timeout_ms);
}
