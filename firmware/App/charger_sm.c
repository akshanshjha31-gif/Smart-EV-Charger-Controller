/*
 * charger_sm.c - table-driven charging state machine.
 *
 * Every (state, event) pair has an entry, so there is no "forgot a case" path: an
 * entry is either a transition (optionally guarded) or a specific rejection reason.
 * The table matches docs/state_machine.md line for line.
 */
#include "charger_sm.h"

typedef enum {
    GUARD_NONE = 0,
    GUARD_READY,    /* no fault cause, config valid, sensors valid */
    GUARD_START,    /* GUARD_READY plus a valid current limit */
    GUARD_NO_CAUSE  /* no fault cause: needed to leave FAULT */
} guard_t;

typedef struct {
    charger_state_t next;
    sm_result_t     result;     /* SM_OK for a transition, else the rejection reason */
    guard_t         guard;
} transition_t;

#define GO(next, guard) { (next), SM_OK, (guard) }
#define NO(reason)      { CHARGER_IDLE, (reason), GUARD_NONE }

static const transition_t transitions[CHARGER_STATE_COUNT][CHARGER_EVENT_COUNT] = {
    [CHARGER_IDLE] = {
        [EV_CONNECT]     = GO(CHARGER_CONNECTED, GUARD_NONE),
        [EV_DISCONNECT]  = NO(SM_REJ_NOT_CONNECTED),
        [EV_READY]       = NO(SM_REJ_NOT_CONNECTED),
        [EV_START]       = NO(SM_REJ_NOT_READY),
        [EV_STOP]        = NO(SM_REJ_NOT_CHARGING),
        [EV_CLEAR_FAULT] = NO(SM_REJ_NO_FAULT),
        [EV_FAULT]       = GO(CHARGER_FAULT, GUARD_NONE),
    },
    [CHARGER_CONNECTED] = {
        [EV_CONNECT]     = NO(SM_REJ_ALREADY_CONNECTED),
        [EV_DISCONNECT]  = GO(CHARGER_IDLE, GUARD_NONE),
        [EV_READY]       = GO(CHARGER_READY, GUARD_READY),
        [EV_START]       = NO(SM_REJ_NOT_READY),
        [EV_STOP]        = NO(SM_REJ_NOT_CHARGING),
        [EV_CLEAR_FAULT] = NO(SM_REJ_NO_FAULT),
        [EV_FAULT]       = GO(CHARGER_FAULT, GUARD_NONE),
    },
    [CHARGER_READY] = {
        [EV_CONNECT]     = NO(SM_REJ_ALREADY_CONNECTED),
        [EV_DISCONNECT]  = GO(CHARGER_IDLE, GUARD_NONE),
        [EV_READY]       = NO(SM_REJ_ALREADY_READY),
        [EV_START]       = GO(CHARGER_CHARGING, GUARD_START),
        [EV_STOP]        = NO(SM_REJ_NOT_CHARGING),
        [EV_CLEAR_FAULT] = NO(SM_REJ_NO_FAULT),
        [EV_FAULT]       = GO(CHARGER_FAULT, GUARD_NONE),
    },
    [CHARGER_CHARGING] = {
        [EV_CONNECT]     = NO(SM_REJ_ALREADY_CONNECTED),
        [EV_DISCONNECT]  = GO(CHARGER_IDLE, GUARD_NONE),
        [EV_READY]       = NO(SM_REJ_ALREADY_READY),
        [EV_START]       = NO(SM_REJ_ALREADY_CHARGING),
        [EV_STOP]        = GO(CHARGER_COMPLETED, GUARD_NONE),
        [EV_CLEAR_FAULT] = NO(SM_REJ_NO_FAULT),
        [EV_FAULT]       = GO(CHARGER_FAULT, GUARD_NONE),
    },
    [CHARGER_COMPLETED] = {
        [EV_CONNECT]     = NO(SM_REJ_ALREADY_CONNECTED),
        [EV_DISCONNECT]  = GO(CHARGER_IDLE, GUARD_NONE),
        [EV_READY]       = GO(CHARGER_READY, GUARD_READY),
        [EV_START]       = NO(SM_REJ_NOT_READY),
        [EV_STOP]        = NO(SM_REJ_NOT_CHARGING),
        [EV_CLEAR_FAULT] = NO(SM_REJ_NO_FAULT),
        [EV_FAULT]       = GO(CHARGER_FAULT, GUARD_NONE),
    },
    [CHARGER_FAULT] = {
        [EV_CONNECT]     = NO(SM_REJ_FAULT_ACTIVE),
        [EV_DISCONNECT]  = NO(SM_REJ_FAULT_ACTIVE),
        [EV_READY]       = NO(SM_REJ_FAULT_ACTIVE),
        [EV_START]       = NO(SM_REJ_FAULT_ACTIVE),
        [EV_STOP]        = NO(SM_REJ_FAULT_ACTIVE),
        [EV_CLEAR_FAULT] = GO(CHARGER_IDLE, GUARD_NO_CAUSE),
        [EV_FAULT]       = GO(CHARGER_FAULT, GUARD_NONE),
    },
};

#undef GO
#undef NO

static bool guard_ok(guard_t guard, const charger_permissives_t *perm)
{
    const bool ready = perm->no_fault_cause_active && perm->config_valid && perm->sensors_valid;

    switch (guard) {
    case GUARD_NONE:     return true;
    case GUARD_READY:    return ready;
    case GUARD_START:    return ready && perm->current_limit_valid;
    case GUARD_NO_CAUSE: return perm->no_fault_cause_active;
    default:             return false;
    }
}

void charger_sm_init(charger_sm_t *sm)
{
    sm->state = CHARGER_IDLE;
}

sm_result_t charger_sm_handle(charger_sm_t *sm, charger_event_t ev,
                              const charger_permissives_t *perm)
{
    if ((unsigned)sm->state >= CHARGER_STATE_COUNT) {
        sm->state = CHARGER_FAULT;
        return SM_REJ_INVALID_STATE;
    }
    if ((unsigned)ev >= CHARGER_EVENT_COUNT) {
        return SM_REJ_INVALID_EVENT;
    }

    const transition_t *t = &transitions[sm->state][ev];
    if (t->result != SM_OK) {
        return t->result;
    }
    if (!guard_ok(t->guard, perm)) {
        return (t->guard == GUARD_NO_CAUSE) ? SM_REJ_FAULT_CAUSE_ACTIVE : SM_REJ_PERMISSIVE_FAILED;
    }

    sm->state = t->next;
    return SM_OK;
}

charger_state_t charger_sm_state(const charger_sm_t *sm)
{
    if ((unsigned)sm->state >= CHARGER_STATE_COUNT) {
        return CHARGER_FAULT;
    }
    return sm->state;
}

bool charger_sm_contactor_request(const charger_sm_t *sm)
{
    return sm->state == CHARGER_CHARGING;
}

const char *charger_sm_state_name(charger_state_t state)
{
    static const char *const names[CHARGER_STATE_COUNT] = {
        "IDLE", "CONNECTED", "READY", "CHARGING", "COMPLETED", "FAULT"
    };
    return ((unsigned)state < CHARGER_STATE_COUNT) ? names[state] : "INVALID";
}

const char *charger_sm_event_name(charger_event_t ev)
{
    static const char *const names[CHARGER_EVENT_COUNT] = {
        "CONNECT", "DISCONNECT", "READY", "START", "STOP", "CLEAR_FAULT", "FAULT"
    };
    return ((unsigned)ev < CHARGER_EVENT_COUNT) ? names[ev] : "INVALID";
}

const char *charger_sm_result_name(sm_result_t result)
{
    static const char *const names[SM_RESULT_COUNT] = {
        "ok", "not_connected", "already_connected", "not_ready", "already_ready",
        "not_charging", "already_charging", "no_fault", "fault_active",
        "fault_cause_active", "permissive_failed", "invalid_event", "invalid_state"
    };
    return ((unsigned)result < SM_RESULT_COUNT) ? names[result] : "unknown";
}
