/**
 * @file    charger_sm.c
 * @brief   Table-driven charging state machine (FR-01).
 *
 * Each (state, event) cell holds either an accepted transition (result SM_OK, with a
 * target state and an optional guard) or a rejection reason. The table is the single
 * source of truth and mirrors docs/state_machine.md section 3 one to one.
 */
#include "charger_sm.h"

#include <stddef.h>

typedef enum {
    GUARD_NONE = 0,
    GUARD_READINESS, /* no fault cause, config valid, sensors valid            */
    GUARD_START,     /* readiness + current limit valid                       */
    GUARD_NO_CAUSE   /* no fault cause active (fault recovery)                */
} guard_t;

typedef struct {
    charger_state_t next;   /* target state when accepted                        */
    sm_result_t     result; /* SM_OK = accepted, otherwise the rejection reason   */
    guard_t         guard;  /* extra condition checked only for accepted cells    */
} transition_t;

/* Shorthands that keep the table readable. */
#define GO(next_, guard_) { (next_), SM_OK, (guard_) }
#define NO(reason_)       { CHARGER_IDLE, (reason_), GUARD_NONE } /* next unused */

static const transition_t k_table[CHARGER_STATE_COUNT][CHARGER_EVENT_COUNT] = {
    /*                     CONNECT                          DISCONNECT                       READY                                START                                STOP                             CLEAR_FAULT                          FAULT                         */
    [CHARGER_IDLE]      = { GO(CHARGER_CONNECTED, GUARD_NONE), NO(SM_REJ_NOT_CONNECTED),       NO(SM_REJ_NOT_CONNECTED),             NO(SM_REJ_NOT_READY),                NO(SM_REJ_NOT_CHARGING),         NO(SM_REJ_NO_FAULT),                 GO(CHARGER_FAULT, GUARD_NONE) },
    [CHARGER_CONNECTED] = { NO(SM_REJ_ALREADY_CONNECTED),      GO(CHARGER_IDLE, GUARD_NONE),   GO(CHARGER_READY, GUARD_READINESS),   NO(SM_REJ_NOT_READY),                NO(SM_REJ_NOT_CHARGING),         NO(SM_REJ_NO_FAULT),                 GO(CHARGER_FAULT, GUARD_NONE) },
    [CHARGER_READY]     = { NO(SM_REJ_ALREADY_CONNECTED),      GO(CHARGER_IDLE, GUARD_NONE),   NO(SM_REJ_ALREADY_READY),             GO(CHARGER_CHARGING, GUARD_START),   NO(SM_REJ_NOT_CHARGING),         NO(SM_REJ_NO_FAULT),                 GO(CHARGER_FAULT, GUARD_NONE) },
    [CHARGER_CHARGING]  = { NO(SM_REJ_ALREADY_CONNECTED),      GO(CHARGER_IDLE, GUARD_NONE),   NO(SM_REJ_ALREADY_READY),             NO(SM_REJ_ALREADY_CHARGING),         GO(CHARGER_COMPLETED, GUARD_NONE), NO(SM_REJ_NO_FAULT),               GO(CHARGER_FAULT, GUARD_NONE) },
    [CHARGER_COMPLETED] = { NO(SM_REJ_ALREADY_CONNECTED),      GO(CHARGER_IDLE, GUARD_NONE),   GO(CHARGER_READY, GUARD_READINESS),   NO(SM_REJ_NOT_READY),                NO(SM_REJ_NOT_CHARGING),         NO(SM_REJ_NO_FAULT),                 GO(CHARGER_FAULT, GUARD_NONE) },
    [CHARGER_FAULT]     = { NO(SM_REJ_FAULT_ACTIVE),           NO(SM_REJ_FAULT_ACTIVE),        NO(SM_REJ_FAULT_ACTIVE),              NO(SM_REJ_FAULT_ACTIVE),             NO(SM_REJ_FAULT_ACTIVE),         GO(CHARGER_IDLE, GUARD_NO_CAUSE),    GO(CHARGER_FAULT, GUARD_NONE) },
};

#undef GO
#undef NO

static bool guard_passes(guard_t g, const charger_permissives_t *p)
{
    if (g == GUARD_NONE) {
        return true;
    }
    if (p == NULL) {
        return false; /* fail-safe: missing information never permits a guarded transition */
    }

    const bool readiness = p->no_fault_cause_active && p->config_valid && p->sensors_valid;

    switch (g) {
    case GUARD_READINESS: return readiness;
    case GUARD_START:     return readiness && p->current_limit_valid;
    case GUARD_NO_CAUSE:  return p->no_fault_cause_active;
    case GUARD_NONE:      /* handled above */
    default:              return false;
    }
}

void charger_sm_init(charger_sm_t *sm)
{
    if (sm != NULL) {
        sm->state = CHARGER_IDLE;
    }
}

sm_result_t charger_sm_handle(charger_sm_t *sm, charger_event_t ev,
                              const charger_permissives_t *p)
{
    if (sm == NULL) {
        return SM_REJ_INVALID_STATE;
    }
    /* Defensive: a corrupted state variable must fail safe (FAULT => contactor OFF). */
    if ((unsigned)sm->state >= (unsigned)CHARGER_STATE_COUNT) {
        sm->state = CHARGER_FAULT;
        return SM_REJ_INVALID_STATE;
    }
    if ((unsigned)ev >= (unsigned)CHARGER_EVENT_COUNT) {
        return SM_REJ_INVALID_EVENT;
    }

    const transition_t *t = &k_table[sm->state][ev];

    if (t->result != SM_OK) {
        return t->result;
    }
    if (!guard_passes(t->guard, p)) {
        return (t->guard == GUARD_NO_CAUSE) ? SM_REJ_FAULT_CAUSE_ACTIVE
                                            : SM_REJ_PERMISSIVE_FAILED;
    }

    sm->state = t->next;
    return SM_OK;
}

charger_state_t charger_sm_state(const charger_sm_t *sm)
{
    if ((sm == NULL) || ((unsigned)sm->state >= (unsigned)CHARGER_STATE_COUNT)) {
        return CHARGER_FAULT;
    }
    return sm->state;
}

bool charger_sm_contactor_request(const charger_sm_t *sm)
{
    return (sm != NULL) && (sm->state == CHARGER_CHARGING);
}

const char *charger_sm_state_name(charger_state_t s)
{
    static const char *const names[CHARGER_STATE_COUNT] = {
        "IDLE", "CONNECTED", "READY", "CHARGING", "COMPLETED", "FAULT"
    };
    return ((unsigned)s < (unsigned)CHARGER_STATE_COUNT) ? names[s] : "INVALID";
}

const char *charger_sm_event_name(charger_event_t ev)
{
    static const char *const names[CHARGER_EVENT_COUNT] = {
        "CONNECT", "DISCONNECT", "READY", "START", "STOP", "CLEAR_FAULT", "FAULT"
    };
    return ((unsigned)ev < (unsigned)CHARGER_EVENT_COUNT) ? names[ev] : "INVALID";
}

const char *charger_sm_result_name(sm_result_t r)
{
    static const char *const names[SM_RESULT_COUNT] = {
        "ok", "not_connected", "already_connected", "not_ready", "already_ready",
        "not_charging", "already_charging", "no_fault", "fault_active",
        "fault_cause_active", "permissive_failed", "invalid_event", "invalid_state"
    };
    return ((unsigned)r < (unsigned)SM_RESULT_COUNT) ? names[r] : "unknown";
}
