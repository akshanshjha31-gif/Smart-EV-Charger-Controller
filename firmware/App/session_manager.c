/*
 * session_manager.c - charging session bookkeeping.
 */
#include "session_manager.h"

#include <string.h>

#include "app_types.h"

void session_init(session_t *s)
{
    memset(s, 0, sizeof(*s));
    s->last_end_reason = SESSION_END_NONE;
}

bool session_start(session_t *s, uint32_t now_ms)
{
    if (s->active) {
        return false;
    }
    s->active   = true;
    s->start_ms = now_ms;
    s->stop_ms  = now_ms;
    return true;
}

bool session_stop(session_t *s, uint32_t now_ms, session_end_reason_t reason)
{
    const bool reason_ok = (reason == SESSION_END_USER_STOP) ||
                           (reason == SESSION_END_DISCONNECTED) ||
                           (reason == SESSION_END_FAULT);
    if (!s->active || !reason_ok) {
        return false;
    }

    s->active          = false;
    s->stop_ms         = now_ms;
    s->last_end_reason = reason;
    s->total_count++;
    if (reason == SESSION_END_USER_STOP) {
        s->completed_count++;
    }
    return true;
}

uint32_t session_elapsed_ms(const session_t *s, uint32_t now_ms)
{
    const uint32_t end_ms = s->active ? now_ms : s->stop_ms;
    return elapsed_ms(end_ms, s->start_ms);
}

const char *session_end_reason_name(session_end_reason_t reason)
{
    switch (reason) {
    case SESSION_END_NONE:         return "NONE";
    case SESSION_END_USER_STOP:    return "USER_STOP";
    case SESSION_END_DISCONNECTED: return "DISCONNECTED";
    case SESSION_END_FAULT:        return "FAULT";
    default:                       return "UNKNOWN";
    }
}
