/**
 * @file    fault_manager.h
 * @brief   Fault latching, recovery and bounded fault history (FR-05, FR-09.2).
 *
 * Two pieces of state per fault code:
 *   - cause  : the condition is present right now (level, refreshed every control cycle)
 *   - latch  : the fault has occurred and not yet been acknowledged with CLEAR_FAULT
 * A latch is set on the rising edge of its cause (or by fault_mgr_latch()) and can only
 * be cleared when *no* cause is active. Portable C99, no hardware dependencies.
 */
#ifndef FAULT_MANAGER_H
#define FAULT_MANAGER_H

#include <stdbool.h>
#include <stdint.h>

#include "app_config.h"
#include "app_types.h"

typedef enum {
    FAULT_EVT_RAISED = 0,  /**< fault latched                                       */
    FAULT_EVT_CLEARED,     /**< latch cleared by CLEAR_FAULT                         */
    FAULT_EVT_LOGGED       /**< non-latching event (e.g. CONFIG_LOAD rejected)       */
} fault_event_type_t;

typedef struct {
    uint32_t           uptime_ms;
    fault_code_t       code;
    fault_event_type_t type;
} fault_record_t;

typedef struct {
    fault_mask_t   causes;    /**< conditions present now  */
    fault_mask_t   latched;   /**< unacknowledged faults   */
    fault_record_t history[FAULT_HISTORY_LEN];
    uint32_t       history_head;   /**< next slot to write, always < FAULT_HISTORY_LEN    */
    uint32_t       history_count;  /**< records held, saturates at FAULT_HISTORY_LEN       */
    uint32_t       history_total;  /**< records ever written (statistic only; may wrap)    */
    uint32_t       fault_count;    /**< number of RAISED events                        */
} fault_mgr_t;

void fault_mgr_init(fault_mgr_t *fm);

/** Update the level of one cause. A rising edge latches the fault and logs RAISED. */
void fault_mgr_set_cause(fault_mgr_t *fm, fault_code_t code, bool active, uint32_t now_ms);

/** Latch a fault that has no persistent cause (e.g. config CRC failure at boot). */
void fault_mgr_latch(fault_mgr_t *fm, fault_code_t code, uint32_t now_ms);

/** Record a non-latching event in the history only. */
void fault_mgr_log(fault_mgr_t *fm, fault_code_t code, uint32_t now_ms);

/**
 * Clear every latch if, and only if, no cause is active. Logs CLEARED per latch.
 * @return true if cleared (or nothing was latched); false if a cause is still active.
 */
bool fault_mgr_clear(fault_mgr_t *fm, uint32_t now_ms);

bool         fault_mgr_any_cause(const fault_mgr_t *fm);
bool         fault_mgr_any_latched(const fault_mgr_t *fm);
fault_mask_t fault_mgr_causes(const fault_mgr_t *fm);
fault_mask_t fault_mgr_latched(const fault_mgr_t *fm);

/** Lowest-numbered latched fault, or FAULT_NONE. */
fault_code_t fault_mgr_active_code(const fault_mgr_t *fm);

/** Number of records currently held (<= FAULT_HISTORY_LEN). */
uint32_t fault_mgr_history_count(const fault_mgr_t *fm);

/** Record @p index, 0 = oldest held. @return false if index is out of range. */
bool fault_mgr_history_get(const fault_mgr_t *fm, uint32_t index, fault_record_t *out);

const char *fault_code_name(fault_code_t code);

#endif /* FAULT_MANAGER_H */
