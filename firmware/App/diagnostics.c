/**
 * @file    diagnostics.c
 * @brief   HELP, STATUS and FAULTS reports.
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
    for (unsigned i = 0u; i < sizeof lines / sizeof lines[0]; i++) {
        charger_app_printf(app, "%s", lines[i]);
    }
    charger_app_printf(app, "OK");
}

static unsigned long cyc_to_us(const charger_app_t *app, uint32_t cyc)
{
    const uint32_t div = app->port->cycles_per_us;
    return (div != 0u) ? (unsigned long)(cyc / div) : 0ul;
}

void diag_print_status(const charger_app_t *app, uint32_t now_ms)
{
    const charger_state_t st = charger_sm_state(&app->sm);
    const fault_code_t fc = fault_mgr_active_code(&app->faults);
    const sensor_reading_t *r = &app->last_reading;
    const app_timing_t *t = &app->timing;

    if (fc == FAULT_NONE) {
        charger_app_printf(app, "state=%s contactor=%s current_limit=%uA fault=NONE",
                           charger_sm_state_name(st), app->contactor_out ? "ON" : "OFF",
                           (unsigned)app->cfg.current_limit_a);
    } else {
        charger_app_printf(app, "state=%s contactor=%s current_limit=%uA fault=0x%02X(%s)",
                           charger_sm_state_name(st), app->contactor_out ? "ON" : "OFF",
                           (unsigned)app->cfg.current_limit_a, (unsigned)fc, fault_code_name(fc));
    }
    charger_app_printf(app, "session=%s elapsed_ms=%lu completed=%lu total=%lu last_end=%s",
                       session_active(&app->session) ? "ACTIVE" : "NONE",
                       (unsigned long)session_elapsed_ms(&app->session, now_ms),
                       (unsigned long)app->session.completed_count,
                       (unsigned long)app->session.total_count,
                       session_end_reason_name(app->session.last_reason));
    charger_app_printf(app, "sensors current_ma=%ld voltage_mv=%ld temp_dc=%d estop=%u valid=%u",
                       (long)r->current_ma, (long)r->voltage_mv, (int)r->temp_dc,
                       r->estop_active ? 1u : 0u, r->valid ? 1u : 0u);
    charger_app_printf(app, "uptime_ms=%lu commands=%lu cmd_errors=%lu fault_events=%lu comm_wd=%s",
                       (unsigned long)elapsed_ms(now_ms, app->boot_ms),
                       (unsigned long)app->cmd_count, (unsigned long)app->cmd_errors,
                       (unsigned long)app->faults.fault_count,
                       app->comm_wd.armed ? "ARMED" : "OFF");
    charger_app_printf(app, "timing cycles=%lu late=%lu max_gap_ms=%lu exec_max_us=%lu fault_resp_max_us=%lu",
                       (unsigned long)t->cycles_run, (unsigned long)t->late_cycles,
                       (unsigned long)t->max_gap_ms, cyc_to_us(app, t->exec_max_cyc),
                       cyc_to_us(app, t->fault_resp_max_cyc));
    charger_app_printf(app, "config max=%uA oc_trip_ma=%ld ov_trip_mv=%ld ot_trip_dc=%d ot_hyst_dc=%d comm_timeout_ms=%lu",
                       (unsigned)app->cfg.max_current_a, (long)app->cfg.oc_trip_ma,
                       (long)app->cfg.ov_trip_mv, (int)app->cfg.ot_trip_dc,
                       (int)app->cfg.ot_hyst_dc, (unsigned long)app->cfg.comm_timeout_ms);
    charger_app_printf(app, "OK fw=%s", APP_FW_VERSION);
}

void diag_print_faults(const charger_app_t *app)
{
    static const char *const type_names[] = { "RAISED", "CLEARED", "LOGGED" };
    const fault_mgr_t *fm = &app->faults;
    const fault_code_t fc = fault_mgr_active_code(fm);

    charger_app_printf(app, "faults active=0x%02X(%s) latched=0x%04X causes=0x%04X events=%lu history=%lu/%u",
                       (unsigned)fc, fault_code_name(fc), (unsigned)fault_mgr_latched(fm),
                       (unsigned)fault_mgr_causes(fm), (unsigned long)fm->fault_count,
                       (unsigned long)fault_mgr_history_count(fm), (unsigned)FAULT_HISTORY_LEN);

    const uint32_t n = fault_mgr_history_count(fm);
    for (uint32_t i = 0u; i < n; i++) {
        fault_record_t rec;
        if (fault_mgr_history_get(fm, i, &rec)) {
            const unsigned ti = (unsigned)rec.type;
            charger_app_printf(app, "  [%lu] t=%lu code=0x%02X %s %s", (unsigned long)i,
                               (unsigned long)rec.uptime_ms, (unsigned)rec.code,
                               fault_code_name(rec.code),
                               (ti < 3u) ? type_names[ti] : "?");
        }
    }
    charger_app_printf(app, "OK");
}
