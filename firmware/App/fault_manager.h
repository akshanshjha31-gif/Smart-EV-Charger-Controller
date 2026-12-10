/*
 * fault_manager.h - fault latching and fault history.
 *
 * Each fault code has two bits of state:
 *   cause  - the condition is present right now (re-evaluated every control cycle)
 *   latch  - the fault happened and has not been acknowledged yet
 *
 * A cause going active sets its latch. Latches are only cleared by CLEAR_FAULT, and
 * only when no cause is active any more, so a fault cannot be acknowledged while the
 * condition is still there.
 */
#ifndef FAULT_MANAGER_H
#define FAULT_MANAGER_H

#include <stdbool.h>
#include <stdint.h>

#include "app_config.h"
#include "app_types.h"

typedef enum {
    FAULT_EVT_RAISED = 0,
    FAULT_EVT_CLEARED,
    FAULT_EVT_LOGGED        /* recorded only, nothing latched (e.g. bad CONFIG_LOAD) */
} fault_event_type_t;

typedef struct {
    uint32_t           uptime_ms;
    fault_code_t       code;
    fault_event_type_t type;
} fault_record_t;

typedef struct {
    fault_mask_t   causes;
    fault_mask_t   latched;
    uint32_t       raised_count;    /* total RAISED events since boot */

    /* Ring buffer, oldest entry overwritten when full */
    fault_record_t history[FAULT_HISTORY_LEN];
    uint32_t       history_head;    /* next slot to write */
    uint32_t       history_count;   /* entries held, up to FAULT_HISTORY_LEN */
} fault_mgr_t;

void fault_mgr_init(fault_mgr_t *fm);

/* Update whether a condition is present. Going active latches the fault. */
void fault_mgr_set_cause(fault_mgr_t *fm, fault_code_t code, bool active, uint32_t now_ms);

/* Latch a fault that has no ongoing cause, e.g. a bad config CRC at boot. */
void fault_mgr_latch(fault_mgr_t *fm, fault_code_t code, uint32_t now_ms);

/* Add a history entry without latching anything. */
void fault_mgr_log(fault_mgr_t *fm, fault_code_t code, uint32_t now_ms);

/* Clear all latches. Fails (returns false, nothing cleared) while any cause is active. */
bool fault_mgr_clear(fault_mgr_t *fm, uint32_t now_ms);

static inline bool fault_mgr_any_cause(const fault_mgr_t *fm)   { return fm->causes != 0u; }
static inline bool fault_mgr_any_latched(const fault_mgr_t *fm) { return fm->latched != 0u; }

/* Lowest-numbered latched fault, or FAULT_NONE. */
fault_code_t fault_mgr_active_code(const fault_mgr_t *fm);

/* History entry by age, 0 = oldest. Returns false if index >= history_count. */
bool fault_mgr_history_get(const fault_mgr_t *fm, uint32_t index, fault_record_t *out);

const char *fault_code_name(fault_code_t code);

#endif /* FAULT_MANAGER_H */
