/**
 * @file    charger_app.h
 * @brief   Application core: owns all module instances and runs the control cycle.
 *
 * The same code runs on the STM32 (called from main.c) and in the host simulator.
 * Everything hardware-specific is reached through charger_port_t, which the platform
 * fills in. Portable C99.
 *
 * Control step order (docs/state_machine.md section 5), used both by the periodic
 * control cycle and by every state-changing command:
 *   1. sample sensors   2. evaluate limits + comm watchdog -> fault causes/latches
 *   3. if any fault latched -> EV_FAULT first   4. the command's event (if any)
 *   5. apply the contactor request through port->set_contactor() (single owner)
 * A command can therefore never switch the contactor on while a fault is latched.
 */
#ifndef CHARGER_APP_H
#define CHARGER_APP_H

#include <stdbool.h>
#include <stdint.h>

#include "app_types.h"
#include "charger_sm.h"
#include "command_parser.h"
#include "config_store.h"
#include "fault_manager.h"
#include "safety_monitor.h"
#include "session_manager.h"

/** Platform services. Members marked optional may be NULL. */
typedef struct {
    /** Queue text for output. Must not block; may drop text when its buffer is full. */
    void (*write)(const char *text);
    /** Drive the (simulated) contactor. Called only from the control step. */
    void (*set_contactor)(bool on);
    /** Optional: fault indicator LED. */
    void (*set_fault_indicator)(bool on);
    /** Sample all sensors. Returns false if no valid sample could be taken. */
    bool (*read_sensors)(sensor_reading_t *out, bool contactor_on, uint8_t current_limit_a);
    /** Optional: simulated fault injection. NULL => INJECT is not supported. */
    bool (*sim_inject)(inject_kind_t kind, int32_t value);
    /** Optional: free-running CPU cycle counter for timing measurement. */
    uint32_t (*cycle_count)(void);
    /** Cycles per microsecond (used with cycle_count); 0 if unavailable. */
    uint32_t cycles_per_us;
    /** Optional: configuration storage. NULL => defaults only, no persistence. */
    const config_storage_t *storage;
} charger_port_t;

/** Timing statistics (NFR-06, NFR-07). Cycle values are 0 if no counter is available. */
typedef struct {
    uint32_t cycles_run;          /**< control cycles executed                         */
    uint32_t late_cycles;         /**< cycles started > APP_LATE_CYCLE_LIMIT_MS late   */
    uint32_t max_gap_ms;          /**< longest interval between control cycle starts  */
    uint32_t exec_last_cyc;       /**< execution time of the last control cycle        */
    uint32_t exec_max_cyc;        /**< worst-case control cycle execution time         */
    uint32_t fault_resp_last_cyc; /**< sensor sample -> contactor OFF, last new fault  */
    uint32_t fault_resp_max_cyc;  /**< worst case of the above                         */
} app_timing_t;

typedef struct charger_app {
    const charger_port_t *port;

    charger_sm_t     sm;
    fault_mgr_t      faults;
    safety_monitor_t monitor;
    comm_watchdog_t  comm_wd;
    session_t        session;
    line_asm_t       line;

    charger_config_t cfg;
    bool             cfg_valid;
    cfg_status_t     boot_cfg_status;

    fault_mask_t     fault_announced; /**< latches already reported with "FAULT code=" */
    sensor_reading_t last_reading;
    bool             contactor_out;  /**< level last written to the output */

    uint32_t         boot_ms;
    uint32_t         last_cycle_ms;
    bool             resync;         /**< skip the late-cycle check once (after Flash ops) */
    uint32_t         cmd_count;
    uint32_t         cmd_errors;
    app_timing_t     timing;
} charger_app_t;

/** Initialise everything with the contactor OFF, then load the configuration. */
void charger_app_init(charger_app_t *app, const charger_port_t *port, uint32_t now_ms);

/** Feed one received character; complete lines are executed immediately. */
void charger_app_rx_char(charger_app_t *app, char c, uint32_t now_ms);

/** Execute one command line (without terminator). */
void charger_app_execute_line(charger_app_t *app, const char *line, uint32_t now_ms);

/** Superloop hook: runs the control cycle when APP_CONTROL_PERIOD_MS has elapsed. */
void charger_app_poll(charger_app_t *app, uint32_t now_ms);

/** One control cycle (normally called through charger_app_poll()). */
void charger_app_control_cycle(charger_app_t *app, uint32_t now_ms);

/** Formatted output of one line; "\r\n" is appended. Long output is truncated safely. */
void charger_app_printf(const charger_app_t *app, const char *fmt, ...)
#if defined(__GNUC__)
    __attribute__((format(printf, 2, 3)))
#endif
    ;

#endif /* CHARGER_APP_H */
