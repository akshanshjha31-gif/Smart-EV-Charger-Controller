/*
 * sensor_backend.c - simulated current/voltage/temperature sensors.
 *
 * Only called from the main loop, so the static state needs no protection.
 */
#include "sensor_backend.h"

#include "app_config.h"

static struct {
    bool    current_overridden;
    int32_t current_ma;
    bool    voltage_overridden;
    int32_t voltage_mv;
    bool    temp_overridden;
    int16_t temp_deci_c;
    bool    estop;
    bool    failed;
} sim;

static void clear_overrides(void)
{
    sim.current_overridden = false;
    sim.voltage_overridden = false;
    sim.temp_overridden    = false;
    sim.estop              = false;
}

void sensor_sim_init(void)
{
    clear_overrides();
    sim.failed = false;
}

bool sensor_sim_read(sensor_reading_t *out, bool contactor_closed, uint8_t current_limit_a)
{
    const int32_t load_ma = contactor_closed ? (int32_t)current_limit_a * 1000 : 0;

    out->current_ma   = sim.current_overridden ? sim.current_ma : load_ma;
    out->voltage_mv   = sim.voltage_overridden ? sim.voltage_mv : SIM_NOMINAL_VOLTAGE_MV;
    out->temp_deci_c  = sim.temp_overridden ? sim.temp_deci_c : (int16_t)SIM_NOMINAL_TEMP_DECI_C;
    out->estop_active = sim.estop;
    out->valid        = !sim.failed;
    return !sim.failed;
}

bool sensor_sim_inject(inject_kind_t kind, int32_t value)
{
    switch (kind) {
    case INJECT_OVERCURRENT:
        sim.current_overridden = true;
        sim.current_ma = value;
        return true;

    case INJECT_OVERTEMP:
        if ((value < INT16_MIN) || (value > INT16_MAX)) {
            return false;
        }
        sim.temp_overridden = true;
        sim.temp_deci_c = (int16_t)value;
        return true;

    case INJECT_OVERVOLTAGE:
        sim.voltage_overridden = true;
        sim.voltage_mv = value;
        return true;

    case INJECT_EMERGENCY_STOP:
        sim.estop = true;
        return true;

    case INJECT_CLEAR:
        clear_overrides();      /* a simulated sensor failure is controlled separately */
        return true;

    default:
        return false;
    }
}

void sensor_sim_set_failed(bool failed)
{
    sim.failed = failed;
}
