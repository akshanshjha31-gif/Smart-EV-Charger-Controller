/**
 * @file    charger_app.c
 * @brief   Application core: control step, command execution, configuration handling.
 */
#include "charger_app.h"

#include <stdarg.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

#include "app_config.h"
#include "diagnostics.h"

#define OUT_LINE_MAX 128u

/* ================================================================ output helpers */

void charger_app_printf(const charger_app_t *app, const char *fmt, ...)
{
    if ((app == NULL) || (app->port == NULL) || (app->port->write == NULL) || (fmt == NULL)) {
        return;
    }
    char buf[OUT_LINE_MAX];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(buf, sizeof buf - 2u, fmt, ap); /* leave room for "\r\n" */
    va_end(ap);
    if (n < 0) {
        return;
    }
    size_t len = strlen(buf); /* vsnprintf truncates safely; use the real length */
    buf[len]      = '\r';
    buf[len + 1u] = '\n';
    buf[len + 2u] = '\0';
    app->port->write(buf);
}

static void reply_err(charger_app_t *app, const char *fmt, const char *detail)
{
    app->cmd_errors++;
    charger_app_printf(app, fmt, detail);
}

/* ================================================================ helpers */

static uint32_t now_cycles(const charger_app_t *app)
{
    return (app->port->cycle_count != NULL) ? app->port->cycle_count() : 0u;
}

static bool current_limit_valid(const charger_app_t *app)
{
    return (app->cfg.current_limit_a >= CURRENT_LIMIT_MIN_A) &&
           (app->cfg.current_limit_a <= app->cfg.max_current_a);
}

static charger_permissives_t build_permissives(const charger_app_t *app)
{
    charger_permissives_t p;
    p.no_fault_cause_active = !fault_mgr_any_cause(&app->faults);
    p.config_valid          = app->cfg_valid;
    p.sensors_valid         = safety_reading_plausible(&app->last_reading);
    p.current_limit_valid   = current_limit_valid(app);
    return p;
}

static void on_transition(charger_app_t *app, charger_state_t from, charger_state_t to,
                          uint32_t now_ms)
{
    if ((from != CHARGER_CHARGING) && (to == CHARGER_CHARGING)) {
        (void)session_start(&app->session, now_ms);
        comm_wd_arm(&app->comm_wd, now_ms);           /* FR-10.2: (re)start on entry */
    } else if ((from == CHARGER_CHARGING) && (to != CHARGER_CHARGING)) {
        session_end_reason_t reason = SESSION_END_FAULT;
        if (to == CHARGER_COMPLETED) {
            reason = SESSION_END_USER_STOP;
        } else if (to == CHARGER_IDLE) {
            reason = SESSION_END_DISCONNECTED;
        } else {
            /* FAULT */
        }
        (void)session_stop(&app->session, now_ms, reason);
        comm_wd_disarm(&app->comm_wd);
    } else {
        /* no session change */
    }
}

static sm_result_t dispatch(charger_app_t *app, charger_event_t ev, uint32_t now_ms)
{
    const charger_permissives_t p = build_permissives(app);
    const charger_state_t from = charger_sm_state(&app->sm);
    const sm_result_t r = charger_sm_handle(&app->sm, ev, &p);
    if (r == SM_OK) {
        if (ev == EV_CLEAR_FAULT) {
            /* The SM guard already confirmed that no cause is active. */
            (void)fault_mgr_clear(&app->faults, now_ms);
        }
        on_transition(app, from, charger_sm_state(&app->sm), now_ms);
    }
    return r;
}

static void apply_output(charger_app_t *app)
{
    /* FR-06.1: the only place that drives the contactor. Rewritten every step so that
     * the pin always reflects the state machine, even after a glitch. */
    const bool on = charger_sm_contactor_request(&app->sm);
    app->port->set_contactor(on);
    app->contactor_out = on;
    if (app->port->set_fault_indicator != NULL) {
        app->port->set_fault_indicator(charger_sm_state(&app->sm) == CHARGER_FAULT);
    }
}

static void update_fault_causes(charger_app_t *app, uint32_t now_ms)
{
    sensor_reading_t r;
    memset(&r, 0, sizeof r);
    if (!app->port->read_sensors(&r, app->contactor_out, app->cfg.current_limit_a)) {
        r.valid = false;
    }
    app->last_reading = r;

    const safety_limits_t lim = {
        app->cfg.oc_trip_ma, app->cfg.ov_trip_mv, app->cfg.ot_trip_dc, app->cfg.ot_hyst_dc
    };
    const fault_mask_t causes = safety_monitor_evaluate(&app->monitor, &r, &lim);

    for (unsigned c = 1u; c <= (unsigned)FAULT_CODE_MAX; c++) {
        if ((SAFETY_SENSOR_FAULTS & FAULT_BIT(c)) != 0u) {
            fault_mgr_set_cause(&app->faults, (fault_code_t)c,
                                (causes & FAULT_BIT(c)) != 0u, now_ms);
        }
    }
    fault_mgr_set_cause(&app->faults, FAULT_COMM_TIMEOUT,
                        comm_wd_expired(&app->comm_wd, now_ms, app->cfg.comm_timeout_ms), now_ms);
}

/**
 * One control step (see header). @p ev is processed after the fault override when
 * @p has_ev is true. Returns the result of @p ev (SM_OK if there was none).
 */
static sm_result_t control_step(charger_app_t *app, uint32_t now_ms, bool has_ev,
                                charger_event_t ev)
{
    const uint32_t t0 = now_cycles(app);
    const charger_state_t state_before = charger_sm_state(&app->sm);

    update_fault_causes(app, now_ms);                          /* steps 1-2 */

    if (fault_mgr_any_latched(&app->faults)) {                  /* step 3    */
        (void)dispatch(app, EV_FAULT, now_ms);
    }
    sm_result_t r = SM_OK;
    if (has_ev) {                                               /* step 4    */
        r = dispatch(app, ev, now_ms);
    }
    apply_output(app);                                          /* step 5    */

    const charger_state_t state_after = charger_sm_state(&app->sm);
    if ((state_before != CHARGER_FAULT) && (state_after == CHARGER_FAULT)) {
        const uint32_t dt = now_cycles(app) - t0;
        app->timing.fault_resp_last_cyc = dt;
        if (dt > app->timing.fault_resp_max_cyc) {
            app->timing.fault_resp_max_cyc = dt;
        }
    }

    /* Notifications are printed after the output has been switched. Comparing with the
     * set already announced (not with the set at step entry) also reports latches made
     * outside a step, e.g. the late-cycle check or the boot-time configuration check. */
    const fault_mask_t latched_now = fault_mgr_latched(&app->faults);
    const fault_mask_t new_latches = (fault_mask_t)(latched_now & (fault_mask_t)~app->fault_announced);
    app->fault_announced = latched_now; /* cleared latches can be announced again later */
    for (unsigned c = 1u; c <= (unsigned)FAULT_CODE_MAX; c++) {
        if ((new_latches & FAULT_BIT(c)) != 0u) {
            charger_app_printf(app, "FAULT code=0x%02X name=%s", c, fault_code_name((fault_code_t)c));
        }
    }
    if ((state_before != CHARGER_FAULT) && (state_after == CHARGER_FAULT)) {
        charger_app_printf(app, "state=FAULT contactor=%s", app->contactor_out ? "ON" : "OFF");
    }
    return r;
}

/* ================================================================ init */

void charger_app_init(charger_app_t *app, const charger_port_t *port, uint32_t now_ms)
{
    if ((app == NULL) || (port == NULL) || (port->write == NULL) ||
        (port->set_contactor == NULL) || (port->read_sensors == NULL)) {
        return;
    }
    memset(app, 0, sizeof *app);
    app->port = port;

    /* Outputs safe first (FR-06.2; the platform has already forced the pin OFF). */
    port->set_contactor(false);
    app->contactor_out = false;
    if (port->set_fault_indicator != NULL) {
        port->set_fault_indicator(false);
    }

    charger_sm_init(&app->sm);
    fault_mgr_init(&app->faults);
    safety_monitor_init(&app->monitor);
    comm_wd_init(&app->comm_wd);
    session_init(&app->session);
    line_asm_init(&app->line);
    app->boot_ms = now_ms;
    app->last_cycle_ms = now_ms;

    /* Configuration (FR-05.3, FR-08.2): invalid stored record => defaults + fault 0x06. */
    config_set_defaults(&app->cfg);
    app->boot_cfg_status = CFG_EMPTY;
    if (port->storage != NULL) {
        charger_config_t loaded;
        app->boot_cfg_status = config_load(port->storage, &loaded);
        if (app->boot_cfg_status == CFG_OK) {
            app->cfg = loaded;
        } else if (app->boot_cfg_status != CFG_EMPTY) {
            fault_mgr_latch(&app->faults, FAULT_CONFIG_CRC, now_ms);
        } else {
            /* nothing stored yet: defaults, no fault */
        }
    }
    app->cfg_valid = (config_validate(&app->cfg) == CFG_OK);

    charger_app_printf(app, "INFO smart-ev-charger-sim fw=%s", APP_FW_VERSION);
    charger_app_printf(app, "INFO config=%s source=%s",
                       config_status_name(app->boot_cfg_status),
                       (app->boot_cfg_status == CFG_OK) ? "stored" : "defaults");
    if (fault_mgr_any_latched(&app->faults)) {
        charger_app_printf(app, "WARN stored configuration invalid, defaults loaded; CLEAR_FAULT to acknowledge");
    }

    /* First safety evaluation before any command is accepted. */
    (void)control_step(app, now_ms, false, EV_FAULT);
    charger_app_printf(app, "INFO ready, type HELP");
}

/* ================================================================ scheduling */

void charger_app_poll(charger_app_t *app, uint32_t now_ms)
{
    if ((app != NULL) && (app->port != NULL) &&
        (elapsed_ms(now_ms, app->last_cycle_ms) >= APP_CONTROL_PERIOD_MS)) {
        charger_app_control_cycle(app, now_ms);
    }
}

void charger_app_control_cycle(charger_app_t *app, uint32_t now_ms)
{
    if ((app == NULL) || (app->port == NULL)) {
        return;
    }
    const uint32_t t0 = now_cycles(app);
    const uint32_t gap = elapsed_ms(now_ms, app->last_cycle_ms);
    app->last_cycle_ms = now_ms;

    if (app->resync) {
        app->resync = false;            /* gap caused by a deliberate blocking Flash op */
    } else {
        if (gap > app->timing.max_gap_ms) {
            app->timing.max_gap_ms = gap;
        }
        if (gap > APP_LATE_CYCLE_LIMIT_MS) {
            app->timing.late_cycles++;  /* monitoring could not run on time: fault 0x07 */
            fault_mgr_latch(&app->faults, FAULT_INTERNAL, now_ms);
        }
    }

    (void)control_step(app, now_ms, false, EV_FAULT);
    app->timing.cycles_run++;

    const uint32_t dt = now_cycles(app) - t0;
    app->timing.exec_last_cyc = dt;
    if (dt > app->timing.exec_max_cyc) {
        app->timing.exec_max_cyc = dt;
    }
}

/* ================================================================ commands */

static void cmd_state_event(charger_app_t *app, charger_event_t ev, uint32_t now_ms)
{
    const sm_result_t r = control_step(app, now_ms, true, ev);
    const charger_state_t s = charger_sm_state(&app->sm);
    if (r == SM_OK) {
        charger_app_printf(app, "OK state=%s contactor=%s", charger_sm_state_name(s),
                           app->contactor_out ? "ON" : "OFF");
    } else {
        app->cmd_errors++;
        charger_app_printf(app, "ERR rejected reason=%s state=%s", charger_sm_result_name(r),
                           charger_sm_state_name(s));
    }
}

static void cmd_set_current(charger_app_t *app, uint32_t amps)
{
    if ((amps < CURRENT_LIMIT_MIN_A) || (amps > app->cfg.max_current_a)) {
        app->cmd_errors++;
        charger_app_printf(app, "ERR out_of_range min=%uA max=%uA",
                           (unsigned)CURRENT_LIMIT_MIN_A, (unsigned)app->cfg.max_current_a);
        return;
    }
    app->cfg.current_limit_a = (uint8_t)amps; /* applies immediately; the sim load follows */
    charger_app_printf(app, "OK current_limit=%uA", (unsigned)amps);
}

static void cmd_inject(charger_app_t *app, inject_kind_t kind)
{
    if (app->port->sim_inject == NULL) {
        reply_err(app, "ERR %s", "not_supported");
        return;
    }
    int32_t value = 0;
    switch (kind) {
    case INJECT_OVERCURRENT: value = app->cfg.oc_trip_ma + 1000; break;        /* +1 A    */
    case INJECT_OVERTEMP:    value = (int32_t)app->cfg.ot_trip_dc + 100; break; /* +10 degC */
    case INJECT_OVERVOLTAGE: value = app->cfg.ov_trip_mv + 10000; break;       /* +10 V   */
    case INJECT_EMERGENCY_STOP:
    case INJECT_CLEAR:
    case INJECT_COUNT:
    default:                 value = 0; break;
    }
    if (!app->port->sim_inject(kind, value)) {
        reply_err(app, "ERR %s", "inject_failed");
        return;
    }
    /* Detection happens in the next control cycle (<= APP_CONTROL_PERIOD_MS). */
    charger_app_printf(app, "OK injected=%s", cmd_inject_name(kind));
}

static void cmd_config_save(charger_app_t *app)
{
    if (charger_sm_state(&app->sm) == CHARGER_CHARGING) {
        reply_err(app, "ERR %s", "busy_charging");
        return;
    }
    if (app->port->storage == NULL) {
        reply_err(app, "ERR %s", "no_storage");
        return;
    }
    const cfg_status_t st = config_save(app->port->storage, &app->cfg);
    app->resync = true; /* Flash erase/program blocks the loop; do not count it as late */
    if ((st == CFG_OK) || (st == CFG_UNCHANGED)) {
        charger_app_printf(app, "OK config_saved=%s", config_status_name(st));
    } else {
        reply_err(app, "ERR config_save=%s", config_status_name(st));
    }
}

static void cmd_config_load(charger_app_t *app, uint32_t now_ms)
{
    if (charger_sm_state(&app->sm) == CHARGER_CHARGING) {
        reply_err(app, "ERR %s", "busy_charging");
        return;
    }
    if (app->port->storage == NULL) {
        reply_err(app, "ERR %s", "no_storage");
        return;
    }
    charger_config_t loaded;
    const cfg_status_t st = config_load(app->port->storage, &loaded);
    if (st == CFG_OK) {
        app->cfg = loaded;
        app->cfg_valid = true;
        charger_app_printf(app, "OK config_loaded current_limit=%uA max=%uA",
                           (unsigned)loaded.current_limit_a, (unsigned)loaded.max_current_a);
    } else if (st == CFG_EMPTY) {
        reply_err(app, "ERR config_load=%s", config_status_name(st));
    } else {
        /* Requirements section 3, fault 0x06 on CONFIG_LOAD: logged, active config kept. */
        fault_mgr_log(&app->faults, FAULT_CONFIG_CRC, now_ms);
        reply_err(app, "ERR config_load=%s", config_status_name(st));
    }
}

void charger_app_execute_line(charger_app_t *app, const char *line, uint32_t now_ms)
{
    if ((app == NULL) || (app->port == NULL) || (line == NULL)) {
        return;
    }
    command_t cmd;
    const parse_result_t pr = cmd_parse(line, &cmd);
    if (pr == PARSE_EMPTY) {
        return; /* FR-03.3: blank lines are ignored */
    }
    app->cmd_count++;
    if (pr != PARSE_OK) {
        reply_err(app, "ERR %s", cmd_parse_result_name(pr));
        return;
    }

    switch (cmd.id) {
    case CMD_HELP:        diag_print_help(app); break;
    case CMD_STATUS:      diag_print_status(app, now_ms); break;
    case CMD_FAULTS:      diag_print_faults(app); break;
    case CMD_CONNECT:     cmd_state_event(app, EV_CONNECT, now_ms); break;
    case CMD_DISCONNECT:  cmd_state_event(app, EV_DISCONNECT, now_ms); break;
    case CMD_READY:       cmd_state_event(app, EV_READY, now_ms); break;
    case CMD_START:       cmd_state_event(app, EV_START, now_ms); break;
    case CMD_STOP:        cmd_state_event(app, EV_STOP, now_ms); break;
    case CMD_CLEAR_FAULT: cmd_state_event(app, EV_CLEAR_FAULT, now_ms); break;
    case CMD_SET_CURRENT: cmd_set_current(app, cmd.value); break;
    case CMD_INJECT:      cmd_inject(app, cmd.inject); break;
    case CMD_CONFIG_SAVE: cmd_config_save(app); break;
    case CMD_CONFIG_LOAD: cmd_config_load(app, now_ms); break;
    case CMD_HEARTBEAT:
        comm_wd_refresh(&app->comm_wd, now_ms); /* FR-10.2: the only refresh source */
        charger_app_printf(app, "OK heartbeat armed=%u", app->comm_wd.armed ? 1u : 0u);
        break;
    case CMD_COUNT:
    default:
        reply_err(app, "ERR %s", "internal");
        break;
    }
}

void charger_app_rx_char(charger_app_t *app, char c, uint32_t now_ms)
{
    if (app == NULL) {
        return;
    }
    const line_status_t st = line_asm_push(&app->line, c);
    if (st == LINE_READY) {
        charger_app_execute_line(app, line_asm_line(&app->line), now_ms);
    } else if (st == LINE_OVERFLOW) {
        app->cmd_count++;
        reply_err(app, "ERR %s", "line_too_long"); /* FR-03.4 overflow policy */
    } else {
        /* still assembling */
    }
}
