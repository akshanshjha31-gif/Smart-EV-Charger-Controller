/**
 * @file    charger_sm.h
 * @brief   Charging state machine (FR-01). Portable C99: no HAL or hardware includes.
 *
 * The state machine decides *what* the charger should do. It does not read sensors
 * or drive outputs. The caller passes a permissive snapshot with each event and
 * applies charger_sm_contactor_request() to the hardware (the single output owner).
 *
 * Transition table: docs/state_machine.md section 3.
 */
#ifndef CHARGER_SM_H
#define CHARGER_SM_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    CHARGER_IDLE = 0,
    CHARGER_CONNECTED,
    CHARGER_READY,
    CHARGER_CHARGING,
    CHARGER_COMPLETED,
    CHARGER_FAULT,
    CHARGER_STATE_COUNT
} charger_state_t;

typedef enum {
    EV_CONNECT = 0,
    EV_DISCONNECT,
    EV_READY,
    EV_START,
    EV_STOP,
    EV_CLEAR_FAULT,
    EV_FAULT,
    CHARGER_EVENT_COUNT
} charger_event_t;

/** Outcome of charger_sm_handle(). SM_OK means accepted; everything else is a rejection. */
typedef enum {
    SM_OK = 0,
    SM_REJ_NOT_CONNECTED,
    SM_REJ_ALREADY_CONNECTED,
    SM_REJ_NOT_READY,
    SM_REJ_ALREADY_READY,
    SM_REJ_NOT_CHARGING,
    SM_REJ_ALREADY_CHARGING,
    SM_REJ_NO_FAULT,
    SM_REJ_FAULT_ACTIVE,
    SM_REJ_FAULT_CAUSE_ACTIVE,
    SM_REJ_PERMISSIVE_FAILED,
    SM_REJ_INVALID_EVENT,
    SM_REJ_INVALID_STATE,
    SM_RESULT_COUNT
} sm_result_t;

/**
 * Snapshot of the guard conditions, built by the caller each control cycle.
 * A NULL pointer is treated as "all false" (fail-safe).
 */
typedef struct {
    bool no_fault_cause_active; /**< No fault condition currently present (fault manager). */
    bool config_valid;          /**< Active configuration passed range/CRC validation.  */
    bool sensors_valid;         /**< Latest sensor readings valid and plausible.          */
    bool current_limit_valid;   /**< Current limit within [min, configured max].          */
} charger_permissives_t;

/** State-machine instance. Treat as opaque; use the accessor functions. */
typedef struct {
    charger_state_t state;
} charger_sm_t;

/** Initialise to IDLE (contactor request OFF). FR-01.3 */
void charger_sm_init(charger_sm_t *sm);

/**
 * Process one event.
 * @return SM_OK if the transition was accepted (state may be unchanged, e.g. FAULT->FAULT),
 *         otherwise the rejection reason; on rejection the state is unchanged, except
 *         SM_REJ_INVALID_STATE, where a corrupted state is forced to FAULT.
 */
sm_result_t charger_sm_handle(charger_sm_t *sm, charger_event_t ev,
                              const charger_permissives_t *p);

charger_state_t charger_sm_state(const charger_sm_t *sm);

/** True only in CHARGING. Derived from the state, so it can never disagree with it. */
bool charger_sm_contactor_request(const charger_sm_t *sm);

const char *charger_sm_state_name(charger_state_t s);
const char *charger_sm_event_name(charger_event_t ev);
const char *charger_sm_result_name(sm_result_t r);

#ifdef __cplusplus
}
#endif

#endif /* CHARGER_SM_H */
