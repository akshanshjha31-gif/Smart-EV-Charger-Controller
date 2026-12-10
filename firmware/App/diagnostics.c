/*
 * diagnostics.c - HELP, STATUS and FAULTS reports.
 */
#include "diagnostics.h"

#include "app_config.h"
#include "charger_app.h"

void diag_print_help(const charger_app_t *app)
{
    static const char *const lines[] = {
        "Commands (case-insensitive):",
        "  HELP | STATUS | FAULTS",
        "  CONNECT | DISCONNECT | READY | START | STOP",
        "  SET_CURRENT <amps>          6..max_current",
        "  INJECT OVERCURRENT|OVERTEMP|OVERVOLTAGE|EMERGENCY_STOP|CLEAR",
        "  CLEAR_FAULT                 only when no fault cause is present",
        "  HEARTBEAT                   refreshes comm timeout while CHARGING",
        "  CONFIG_SAVE | CONFIG_LOAD   not allowed while CHARGING",
    };

    for (unsigned i = 0u; i < sizeof(lines) / sizeof(lines[0]); i++) {
        charger_app_printf(app, "%s", lines[i]);
    }
    charger_app_printf(app, "OK");
}

static unsigned long cycles_to_us(const charger_app_t *app, uint32_t cycles)
{
    const uint32_t per_us = app->port->cycles_per_us;
    return (per_us != 0u) ? (unsigned long)(cycles / per_us) : 0ul;
}

void diag_print_status(const charger_app_t *app, uint32_t now_ms)
{
    const charger_state_t state = charger_sm_state(&app->sm);
    const fault_code_t fault = fault_mgr_active_code(&app->faults);
    const sensor_reading_t *r = &app->last_reading;
    const app_timing_t *t = &app->timing;
    const session_t *s = &app->session;
    const charger_config_t *cfg = &app->cfg;

    if (fault == FAULT_NONE) {
        charger_app_printf(app, "state=%s contactor=%s current_limit=%uA fault=NONE",
                           charger_sm_state_name(state), app->contactor_closed ? "ON" : "OFF",
                           (unsigned)cfg->current_limit_a);
    } else {
        charger_app_printf(app, "state=%s contactor=%s current_limit=%uA fault=0x%02X(%s)",
                           charger_sm_state_name(state), app->contactor_closed ? "ON" : "OFF",
                           (unsigned)cfg->current_limit_a, (unsigned)fault, fault_code_name(fault));
    }

    charger_app_printf(app, "session=%s elapsed_ms=%lu completed=%lu total=%lu last_end=%s",
                       s->active ? "ACTIVE" : "NONE",
                       (unsigned long)session_elapsed_ms(s, now_ms),
                       (unsigned long)s->completed_count, (unsigned long)s->total_count,
                       session_end_reason_name(s->last_end_reason));

    charger_app_printf(app, "sensors current_ma=%ld voltage_mv=%ld temp_deci_c=%d estop=%u valid=%u",
                       (long)r->current_ma, (long)r->voltage_mv, (int)r->temp_deci_c,
                       r->estop_active ? 1u : 0u, r->valid ? 1u : 0u);

    charger_app_printf(app, "uptime_ms=%lu commands=%lu cmd_errors=%lu fault_events=%lu comm_wd=%s",
                       (unsigned long)elapsed_ms(now_ms, app->boot_ms),
                       (unsigned long)app->commands_received, (unsigned long)app->commands_rejected,
                       (unsigned long)app->faults.raised_count,
                       app->comm_wd.armed ? "ARMED" : "OFF");

    charger_app_printf(app, "timing cycles=%lu late=%lu max_gap_ms=%lu exec_max_us=%lu fault_resp_max_us=%lu",
                       (unsigned long)t->cycles_run, (unsigned long)t->late_cycles,
                       (unsigned long)t->max_gap_ms, cycles_to_us(app, t->exec_max_cycles),
                       cycles_to_us(app, t->fault_resp_max_cycles));

    charger_app_printf(app, "config max=%uA oc_trip_ma=%ld ov_trip_mv=%ld ot_trip_deci_c=%d ot_hyst_deci_c=%d comm_timeout_ms=%lu",
                       (unsigned)cfg->max_current_a, (long)cfg->oc_trip_ma, (long)cfg->ov_trip_mv,
                       (int)cfg->ot_trip_deci_c, (int)cfg->ot_hyst_deci_c,
                       (unsigned long)cfg->comm_timeout_ms);

    charger_app_printf(app, "OK fw=%s", APP_FW_VERSION);
}

void diag_print_faults(const charger_app_t *app)
{
    static const char *const event_names[] = { "RAISED", "CLEARED", "LOGGED" };
    const fault_mgr_t *fm = &app->faults;
    const fault_code_t active = fault_mgr_active_code(fm);

    charger_app_printf(app, "faults active=0x%02X(%s) latched=0x%04X causes=0x%04X events=%lu history=%lu/%u",
                       (unsigned)active, fault_code_name(active), (unsigned)fm->latched,
                       (unsigned)fm->causes, (unsigned long)fm->raised_count,
                       (unsigned long)fm->history_count, FAULT_HISTORY_LEN);

    for (uint32_t i = 0u; i < fm->history_count; i++) {
        fault_record_t rec;
        if (!fault_mgr_history_get(fm, i, &rec)) {
            break;
        }
        const unsigned type = (unsigned)rec.type;
        charger_app_printf(app, "  [%lu] t=%lu code=0x%02X %s %s", (unsigned long)i,
                           (unsigned long)rec.uptime_ms, (unsigned)rec.code, fault_code_name(rec.code),
                           (type < 3u) ? event_names[type] : "?");
    }
    charger_app_printf(app, "OK");
}
