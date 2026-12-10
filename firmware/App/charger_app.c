/*
 * charger_app.c - application core: control step, command handling, configuration.
 */
#include "charger_app.h"

#include <stdarg.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

#include "app_config.h"
#include "diagnostics.h"

#define OUTPUT_LINE_MAX 128u

void charger_app_printf(const charger_app_t *app, const char *fmt, ...)
{
    char line[OUTPUT_LINE_MAX];
    va_list args;

    /* Leave room for "\r\n". vsnprintf truncates safely, so strlen gives the real length. */
    va_start(args, fmt);
    (void)vsnprintf(line, sizeof(line) - 2u, fmt, args);
    va_end(args);

    const size_t len = strlen(line);
    line[len]      = '\r';
    line[len + 1u] = '\n';
    line[len + 2u] = '\0';
    app->port->write(line);
}

static void reject(charger_app_t *app, const char *reason)
{
    app->commands_rejected++;
    charger_app_printf(app, "ERR %s", reason);
}

static const char *on_off(bool on)
{
    return on ? "ON" : "OFF";
}

static bool current_limit_valid(const charger_app_t *app)
{
    return (app->cfg.current_limit_a >= CURRENT_LIMIT_MIN_A) &&
           (app->cfg.current_limit_a <= app->cfg.max_current_a);
}

static charger_permissives_t current_permissives(const charger_app_t *app)
{
    charger_permissives_t perm;

    perm.no_fault_cause_active = !fault_mgr_any_cause(&app->faults);
    perm.config_valid          = app->cfg_valid;
    perm.sensors_valid         = sensor_reading_plausible(&app->last_reading);
    perm.current_limit_valid   = current_limit_valid(app);
    return perm;
}

/* Start/stop the session and the comm watchdog when CHARGING is entered or left. */
static void on_state_change(charger_app_t *app, charger_state_t from, charger_state_t to,
                            uint32_t now_ms)
{
    const bool was_charging = (from == CHARGER_CHARGING);
    const bool is_charging  = (to == CHARGER_CHARGING);

    if (!was_charging && is_charging) {
        (void)session_start(&app->session, now_ms);
        comm_wd_arm(&app->comm_wd, now_ms);
    } else if (was_charging && !is_charging) {
        session_end_reason_t reason = SESSION_END_FAULT;
        if (to == CHARGER_COMPLETED) {
            reason = SESSION_END_USER_STOP;
        } else if (to == CHARGER_IDLE) {
            reason = SESSION_END_DISCONNECTED;
        }
        (void)session_stop(&app->session, now_ms, reason);
        comm_wd_disarm(&app->comm_wd);
    }
}

static sm_result_t send_event(charger_app_t *app, charger_event_t ev, uint32_t now_ms)
{
    const charger_permissives_t perm = current_permissives(app);
    const charger_state_t from = charger_sm_state(&app->sm);

    const sm_result_t result = charger_sm_handle(&app->sm, ev, &perm);
    if (result == SM_OK) {
        if (ev == EV_CLEAR_FAULT) {
            /* The state machine only accepts CLEAR_FAULT with no cause present, so
             * this cannot fail. */
            (void)fault_mgr_clear(&app->faults, now_ms);
        }
        on_state_change(app, from, charger_sm_state(&app->sm), now_ms);
    }
    return result;
}

/* The only place the contactor is driven. It is rewritten every step, so the pin
 * cannot stay out of step with the state machine. */
static void drive_outputs(charger_app_t *app)
{
    const bool close = charger_sm_contactor_request(&app->sm);

    app->port->set_contactor(close);
    app->contactor_closed = close;
    app->port->set_fault_led(charger_sm_state(&app->sm) == CHARGER_FAULT);
}

static void update_fault_causes(charger_app_t *app, uint32_t now_ms)
{
    sensor_reading_t reading;
    memset(&reading, 0, sizeof(reading));
    if (!app->port->read_sensors(&reading, app->contactor_closed, app->cfg.current_limit_a)) {
        reading.valid = false;
    }
    app->last_reading = reading;

    const safety_limits_t limits = {
        .oc_trip_ma     = app->cfg.oc_trip_ma,
        .ov_trip_mv     = app->cfg.ov_trip_mv,
        .ot_trip_deci_c = app->cfg.ot_trip_deci_c,
        .ot_hyst_deci_c = app->cfg.ot_hyst_deci_c,
    };
    const fault_mask_t causes = safety_monitor_evaluate(&app->monitor, &reading, &limits);

    for (unsigned code = 1u; code <= FAULT_CODE_MAX; code++) {
        if ((SAFETY_MONITOR_FAULTS & FAULT_BIT(code)) != 0u) {
            fault_mgr_set_cause(&app->faults, (fault_code_t)code,
                                (causes & FAULT_BIT(code)) != 0u, now_ms);
        }
    }

    const bool comm_lost = comm_wd_expired(&app->comm_wd, now_ms, app->cfg.comm_timeout_ms);
    fault_mgr_set_cause(&app->faults, FAULT_COMM_TIMEOUT, comm_lost, now_ms);
}

/*
 * Print a FAULT line for every latch not reported yet. Comparing against what was
 * already reported, rather than against the latches at the start of the step, also
 * catches latches set outside a step (late cycle, bad config at boot).
 */
static void report_new_faults(charger_app_t *app)
{
    const fault_mask_t latched = app->faults.latched;
    const fault_mask_t fresh = latched & (fault_mask_t)~app->faults_reported;

    app->faults_reported = latched;     /* a cleared fault will be reported again next time */

    for (unsigned code = 1u; code <= FAULT_CODE_MAX; code++) {
        if ((fresh & FAULT_BIT(code)) != 0u) {
            charger_app_printf(app, "FAULT code=0x%02X name=%s", code, fault_code_name((fault_code_t)code));
        }
    }
}

static uint32_t cycles_now(const charger_app_t *app)
{
    return app->port->cycle_count();
}

/*
 * One control step (see charger_app.h). cmd_event is NULL for a plain periodic step.
 * Returns the state machine's answer to cmd_event, or SM_OK if there was none.
 */
static sm_result_t control_step(charger_app_t *app, uint32_t now_ms, const charger_event_t *cmd_event)
{
    const uint32_t start_cycles = cycles_now(app);
    const bool was_faulted = (charger_sm_state(&app->sm) == CHARGER_FAULT);

    update_fault_causes(app, now_ms);

    if (fault_mgr_any_latched(&app->faults)) {
        (void)send_event(app, EV_FAULT, now_ms);
    }

    sm_result_t result = SM_OK;
    if (cmd_event != NULL) {
        result = send_event(app, *cmd_event, now_ms);
    }

    drive_outputs(app);

    /* Messages go out only after the output has been switched. */
    const bool entered_fault = !was_faulted && (charger_sm_state(&app->sm) == CHARGER_FAULT);
    if (entered_fault) {
        const uint32_t response = cycles_now(app) - start_cycles;
        app->timing.fault_resp_last_cycles = response;
        if (response > app->timing.fault_resp_max_cycles) {
            app->timing.fault_resp_max_cycles = response;
        }
    }

    report_new_faults(app);
    if (entered_fault) {
        charger_app_printf(app, "state=FAULT contactor=%s", on_off(app->contactor_closed));
    }
    return result;
}

static void load_boot_config(charger_app_t *app, uint32_t now_ms)
{
    config_set_defaults(&app->cfg);
    app->boot_cfg_status = CFG_EMPTY;

    if (app->port->storage != NULL) {
        charger_config_t stored;
        app->boot_cfg_status = config_load(app->port->storage, &stored);

        if (app->boot_cfg_status == CFG_OK) {
            app->cfg = stored;
        } else if (app->boot_cfg_status != CFG_EMPTY) {
            /* Something was stored but it is corrupt: run on defaults, and latch a fault
             * so the operator has to acknowledge it. An empty page is normal on a new
             * board and is not a fault. */
            fault_mgr_latch(&app->faults, FAULT_CONFIG_CRC, now_ms);
        }
    }
    app->cfg_valid = (config_validate(&app->cfg) == CFG_OK);
}

bool charger_app_init(charger_app_t *app, const charger_port_t *port, uint32_t now_ms)
{
    if ((port->write == NULL) || (port->set_contactor == NULL) || (port->set_fault_led == NULL) ||
        (port->read_sensors == NULL) || (port->inject == NULL) || (port->cycle_count == NULL)) {
        return false;
    }

    memset(app, 0, sizeof(*app));
    app->port = port;

    port->set_contactor(false);
    port->set_fault_led(false);

    charger_sm_init(&app->sm);
    fault_mgr_init(&app->faults);
    safety_monitor_init(&app->monitor);
    comm_wd_init(&app->comm_wd);
    session_init(&app->session);
    line_asm_init(&app->line);
    app->boot_ms = now_ms;
    app->last_cycle_ms = now_ms;

    load_boot_config(app, now_ms);

    charger_app_printf(app, "INFO smart-ev-charger-sim fw=%s", APP_FW_VERSION);
    charger_app_printf(app, "INFO config=%s source=%s", config_status_name(app->boot_cfg_status),
                       (app->boot_cfg_status == CFG_OK) ? "stored" : "defaults");
    if (fault_mgr_any_latched(&app->faults)) {
        charger_app_printf(app, "WARN stored configuration invalid, defaults loaded; CLEAR_FAULT to acknowledge");
    }

    /* Evaluate the sensors once before the first command can be accepted. */
    (void)control_step(app, now_ms, NULL);
    charger_app_printf(app, "INFO ready, type HELP");
    return true;
}

void charger_app_poll(charger_app_t *app, uint32_t now_ms)
{
    if (elapsed_ms(now_ms, app->last_cycle_ms) >= APP_CONTROL_PERIOD_MS) {
        charger_app_control_cycle(app, now_ms);
    }
}

void charger_app_control_cycle(charger_app_t *app, uint32_t now_ms)
{
    const uint32_t start_cycles = cycles_now(app);
    const uint32_t gap_ms = elapsed_ms(now_ms, app->last_cycle_ms);

    app->last_cycle_ms = now_ms;

    if (app->skip_late_check) {
        /* The gap was a Flash erase we started ourselves, not a hang. */
        app->skip_late_check = false;
    } else {
        if (gap_ms > app->timing.max_gap_ms) {
            app->timing.max_gap_ms = gap_ms;
        }
        if (gap_ms > APP_LATE_CYCLE_LIMIT_MS) {
            /* The safety checks did not run on time; treat that as an internal fault. */
            app->timing.late_cycles++;
            fault_mgr_latch(&app->faults, FAULT_INTERNAL, now_ms);
        }
    }

    (void)control_step(app, now_ms, NULL);
    app->timing.cycles_run++;

    const uint32_t exec_cycles = cycles_now(app) - start_cycles;
    app->timing.exec_last_cycles = exec_cycles;
    if (exec_cycles > app->timing.exec_max_cycles) {
        app->timing.exec_max_cycles = exec_cycles;
    }
}

static void cmd_state_event(charger_app_t *app, charger_event_t ev, uint32_t now_ms)
{
    const sm_result_t result = control_step(app, now_ms, &ev);
    const charger_state_t state = charger_sm_state(&app->sm);

    if (result == SM_OK) {
        charger_app_printf(app, "OK state=%s contactor=%s", charger_sm_state_name(state),
                           on_off(app->contactor_closed));
    } else {
        app->commands_rejected++;
        charger_app_printf(app, "ERR rejected reason=%s state=%s", charger_sm_result_name(result),
                           charger_sm_state_name(state));
    }
}

static void cmd_set_current(charger_app_t *app, uint32_t amps)
{
    if ((amps < CURRENT_LIMIT_MIN_A) || (amps > app->cfg.max_current_a)) {
        app->commands_rejected++;
        charger_app_printf(app, "ERR out_of_range min=%uA max=%uA",
                           CURRENT_LIMIT_MIN_A, (unsigned)app->cfg.max_current_a);
        return;
    }
    /* Takes effect immediately; the simulated load follows the new limit. */
    app->cfg.current_limit_a = (uint8_t)amps;
    charger_app_printf(app, "OK current_limit=%uA", (unsigned)amps);
}

static void cmd_inject(charger_app_t *app, inject_kind_t kind)
{
    /* Inject a value just past the configured trip point. */
    int32_t value = 0;
    switch (kind) {
    case INJECT_OVERCURRENT: value = app->cfg.oc_trip_ma + 1000;            break;  /* +1 A */
    case INJECT_OVERTEMP:    value = (int32_t)app->cfg.ot_trip_deci_c + 100; break; /* +10 degC */
    case INJECT_OVERVOLTAGE: value = app->cfg.ov_trip_mv + 10000;           break;  /* +10 V */
    default:                 value = 0;                                     break;
    }

    if (!app->port->inject(kind, value)) {
        reject(app, "inject_failed");
        return;
    }
    /* The next control cycle (within APP_CONTROL_PERIOD_MS) picks it up. */
    charger_app_printf(app, "OK injected=%s", cmd_inject_name(kind));
}

/* Config load/save is refused while charging: a Flash erase stalls the CPU for up to
 * ~40 ms, and swapping trip limits in the middle of a charge is not wanted either. */
static bool config_access_allowed(charger_app_t *app)
{
    if (charger_sm_state(&app->sm) == CHARGER_CHARGING) {
        reject(app, "busy_charging");
        return false;
    }
    if (app->port->storage == NULL) {
        reject(app, "no_storage");
        return false;
    }
    return true;
}

static void cmd_config_save(charger_app_t *app)
{
    if (!config_access_allowed(app)) {
        return;
    }

    const cfg_status_t status = config_save(app->port->storage, &app->cfg);
    app->skip_late_check = true;

    if ((status == CFG_OK) || (status == CFG_UNCHANGED)) {
        charger_app_printf(app, "OK config_saved=%s", config_status_name(status));
    } else {
        app->commands_rejected++;
        charger_app_printf(app, "ERR config_save=%s", config_status_name(status));
    }
}

static void cmd_config_load(charger_app_t *app, uint32_t now_ms)
{
    if (!config_access_allowed(app)) {
        return;
    }

    charger_config_t stored;
    const cfg_status_t status = config_load(app->port->storage, &stored);

    if (status == CFG_OK) {
        app->cfg = stored;
        app->cfg_valid = true;
        charger_app_printf(app, "OK config_loaded current_limit=%uA max=%uA",
                           (unsigned)stored.current_limit_a, (unsigned)stored.max_current_a);
        return;
    }

    /* A corrupt record is logged but not latched: the running configuration is still
     * good, so there is no reason to stop the charger. */
    if (status != CFG_EMPTY) {
        fault_mgr_log(&app->faults, FAULT_CONFIG_CRC, now_ms);
    }
    app->commands_rejected++;
    charger_app_printf(app, "ERR config_load=%s", config_status_name(status));
}

void charger_app_execute_line(charger_app_t *app, const char *line, uint32_t now_ms)
{
    command_t cmd;
    const parse_result_t parsed = cmd_parse(line, &cmd);

    if (parsed == PARSE_EMPTY) {
        return;
    }
    app->commands_received++;
    if (parsed != PARSE_OK) {
        reject(app, cmd_parse_result_name(parsed));
        return;
    }

    switch (cmd.id) {
    case CMD_HELP:        diag_print_help(app);                          break;
    case CMD_STATUS:      diag_print_status(app, now_ms);                break;
    case CMD_FAULTS:      diag_print_faults(app);                        break;
    case CMD_CONNECT:     cmd_state_event(app, EV_CONNECT, now_ms);      break;
    case CMD_DISCONNECT:  cmd_state_event(app, EV_DISCONNECT, now_ms);   break;
    case CMD_READY:       cmd_state_event(app, EV_READY, now_ms);        break;
    case CMD_START:       cmd_state_event(app, EV_START, now_ms);        break;
    case CMD_STOP:        cmd_state_event(app, EV_STOP, now_ms);         break;
    case CMD_CLEAR_FAULT: cmd_state_event(app, EV_CLEAR_FAULT, now_ms);  break;
    case CMD_SET_CURRENT: cmd_set_current(app, cmd.value);               break;
    case CMD_INJECT:      cmd_inject(app, cmd.inject);                   break;
    case CMD_CONFIG_SAVE: cmd_config_save(app);                          break;
    case CMD_CONFIG_LOAD: cmd_config_load(app, now_ms);                  break;
    case CMD_HEARTBEAT:
        /* HEARTBEAT is the only thing that keeps the comm watchdog alive. */
        comm_wd_refresh(&app->comm_wd, now_ms);
        charger_app_printf(app, "OK heartbeat armed=%u", app->comm_wd.armed ? 1u : 0u);
        break;
    default:
        reject(app, "internal");
        break;
    }
}

void charger_app_rx_char(charger_app_t *app, char c, uint32_t now_ms)
{
    const line_status_t status = line_asm_push(&app->line, c);

    if (status == LINE_READY) {
        charger_app_execute_line(app, line_asm_line(&app->line), now_ms);
    } else if (status == LINE_OVERFLOW) {
        app->commands_received++;
        reject(app, "line_too_long");
    }
}
