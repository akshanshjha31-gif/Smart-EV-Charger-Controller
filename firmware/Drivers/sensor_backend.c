/**
 * @file    sensor_backend.c
 * @brief   Simulated electrical sensor backend.
 *
 * Only the main loop calls these functions, so the static state needs no protection.
 */
#include "sensor_backend.h"

#include <stddef.h>

#include "app_config.h"

typedef struct {
    bool    current_override;
    int32_t current_ma;
    bool    voltage_override;
    int32_t voltage_mv;
    bool    temp_override;
    int16_t temp_dc;
    bool    estop;
    bool    failed;
} sim_state_t;

static sim_state_t s_sim;

void sensor_sim_init(void)
{
    s_sim.current_override = false;
    s_sim.current_ma       = 0;
    s_sim.voltage_override = false;
    s_sim.voltage_mv       = SIM_NOMINAL_VOLTAGE_MV;
    s_sim.temp_override    = false;
    s_sim.temp_dc          = SIM_NOMINAL_TEMP_DC;
    s_sim.estop            = false;
    s_sim.failed           = false;
}

bool sensor_sim_read(sensor_reading_t *out, bool contactor_on, uint8_t current_limit_a)
{
    if (out == NULL) {
        return false;
    }
    out->current_ma = s_sim.current_override ? s_sim.current_ma
                    : (contactor_on ? (int32_t)current_limit_a * 1000 : 0);
    out->voltage_mv   = s_sim.voltage_override ? s_sim.voltage_mv : SIM_NOMINAL_VOLTAGE_MV;
    out->temp_dc      = s_sim.temp_override ? s_sim.temp_dc : (int16_t)SIM_NOMINAL_TEMP_DC;
    out->estop_active = s_sim.estop;
    out->valid        = !s_sim.failed;
    return !s_sim.failed;
}

bool sensor_sim_inject(inject_kind_t kind, int32_t value)
{
    switch (kind) {
    case INJECT_OVERCURRENT:
        s_sim.current_override = true;
        s_sim.current_ma = value;
        return true;
    case INJECT_OVERTEMP:
        if ((value < INT16_MIN) || (value > INT16_MAX)) {
            return false;
        }
        s_sim.temp_override = true;
        s_sim.temp_dc = (int16_t)value;
        return true;
    case INJECT_OVERVOLTAGE:
        s_sim.voltage_override = true;
        s_sim.voltage_mv = value;
        return true;
    case INJECT_EMERGENCY_STOP:
        s_sim.estop = true;
        return true;
    case INJECT_CLEAR: {
        const bool failed = s_sim.failed; /* sensor-failure simulation is separate */
        sensor_sim_init();
        s_sim.failed = failed;
        return true;
    }
    case INJECT_COUNT:
    default:
        return false;
    }
}

void sensor_sim_set_failed(bool failed)
{
    s_sim.failed = failed;
}
