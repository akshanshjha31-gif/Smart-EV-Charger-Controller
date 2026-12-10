/*
 * charger_app.h - application core.
 *
 * Owns all module instances and runs the control step. The same code runs on the
 * STM32 (from main.c) and in the host simulator; everything board-specific is reached
 * through charger_port_t, which the platform fills in.
 *
 * Control step, run every APP_CONTROL_PERIOD_MS and also for every state-changing
 * command, in this order:
 *   1. read the sensors
 *   2. evaluate limits and the comm watchdog, update fault causes and latches
 *   3. if any fault is latched, feed EV_FAULT to the state machine first
 *   4. then the command's event, if there is one
 *   5. drive the contactor from the resulting state
 * Because of step 3, a command can never close the contactor while a fault is latched.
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

typedef struct {
    /* Queue text for the UART. Must not block; may drop the text if the buffer is full. */
    void (*write)(const char *text);
    void (*set_contactor)(bool closed);
    void (*set_fault_led)(bool on);
    bool (*read_sensors)(sensor_reading_t *out, bool contactor_closed, uint8_t current_limit_a);
    bool (*inject)(inject_kind_t kind, int32_t value);
    uint32_t (*cycle_count)(void);
    uint32_t cycles_per_us;                 /* 0 if cycle_count() is not a real counter */
    const config_storage_t *storage;        /* NULL: no persistent configuration */
} charger_port_t;

/* Timing statistics, reported by STATUS. CPU-cycle values stay 0 on the host. */
typedef struct {
    uint32_t cycles_run;
    uint32_t late_cycles;               /* started more than APP_LATE_CYCLE_LIMIT_MS late */
    uint32_t max_gap_ms;                /* longest time between two control cycles */
    uint32_t exec_last_cycles;
    uint32_t exec_max_cycles;
    uint32_t fault_resp_last_cycles;    /* sensor read to contactor open, new fault */
    uint32_t fault_resp_max_cycles;
} app_timing_t;

typedef struct charger_app {
    const charger_port_t *port;

    charger_sm_t      sm;
    fault_mgr_t       faults;
    safety_monitor_t  monitor;
    comm_watchdog_t   comm_wd;
    session_t         session;
    line_asm_t        line;

    charger_config_t  cfg;
    bool              cfg_valid;
    cfg_status_t      boot_cfg_status;

    sensor_reading_t  last_reading;
    bool              contactor_closed;     /* level last written to the output */
    fault_mask_t      faults_reported;      /* latches already announced on the UART */

    uint32_t          boot_ms;
    uint32_t          last_cycle_ms;
    bool              skip_late_check;      /* set after a blocking Flash operation */
    uint32_t          commands_received;
    uint32_t          commands_rejected;
    app_timing_t      timing;
} charger_app_t;

/*
 * Opens the contactor, initialises all modules and loads the stored configuration.
 * Returns false if the port is missing a required function.
 */
bool charger_app_init(charger_app_t *app, const charger_port_t *port, uint32_t now_ms);

/* Feed one received character. A completed line is executed straight away. */
void charger_app_rx_char(charger_app_t *app, char c, uint32_t now_ms);

void charger_app_execute_line(charger_app_t *app, const char *line, uint32_t now_ms);

/* Call from the main loop as often as possible; runs the control cycle when it is due. */
void charger_app_poll(charger_app_t *app, uint32_t now_ms);

void charger_app_control_cycle(charger_app_t *app, uint32_t now_ms);

/* printf-style output of one line, "\r\n" is appended. Long lines are truncated. */
void charger_app_printf(const charger_app_t *app, const char *fmt, ...)
    __attribute__((format(printf, 2, 3)));

#endif /* CHARGER_APP_H */
