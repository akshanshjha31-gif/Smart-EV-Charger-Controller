/*
 * charger_sm.h - charging state machine.
 *
 * The state machine only decides what the charger should be doing. It does not read
 * sensors or touch pins: the caller passes in the current permissives with every event
 * and drives the contactor from charger_sm_contactor_request().
 *
 * Transition table and diagram: docs/state_machine.md.
 */
#ifndef CHARGER_SM_H
#define CHARGER_SM_H

#include <stdbool.h>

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

/* SM_OK = accepted. Everything else is the reason the event was rejected; the
 * names are sent back to the operator, so they are kept specific. */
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

/* Conditions that guarded transitions (READY, START, CLEAR_FAULT) depend on. */
typedef struct {
    bool no_fault_cause_active;
    bool config_valid;
    bool sensors_valid;
    bool current_limit_valid;
} charger_permissives_t;

typedef struct {
    charger_state_t state;
} charger_sm_t;

void charger_sm_init(charger_sm_t *sm);

/*
 * Apply one event. On rejection the state is unchanged, with one exception: if the
 * state variable holds an invalid value (RAM corruption), it is forced to FAULT and
 * SM_REJ_INVALID_STATE is returned.
 */
sm_result_t charger_sm_handle(charger_sm_t *sm, charger_event_t ev,
                              const charger_permissives_t *perm);

/* Returns FAULT for a corrupted state value, so callers always see a safe state. */
charger_state_t charger_sm_state(const charger_sm_t *sm);

/* The contactor may only be closed in CHARGING. */
bool charger_sm_contactor_request(const charger_sm_t *sm);

const char *charger_sm_state_name(charger_state_t state);
const char *charger_sm_event_name(charger_event_t ev);
const char *charger_sm_result_name(sm_result_t result);

#endif /* CHARGER_SM_H */
