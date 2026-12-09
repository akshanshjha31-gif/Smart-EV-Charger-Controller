/**
 * @file    session_manager.c
 * @brief   Charging session bookkeeping.
 */
#include "session_manager.h"

#include <stddef.h>
#include <string.h>

#include "app_types.h"

void session_init(session_t *s)
{
    if (s != NULL) {
        memset(s, 0, sizeof *s);
        s->last_reason = SESSION_END_NONE;
    }
}

bool session_start(session_t *s, uint32_t now_ms)
{
    if ((s == NULL) || s->active) {
        return false;
    }
    s->active   = true;
    s->start_ms = now_ms;
    s->stop_ms  = now_ms;
    return true;
}

bool session_stop(session_t *s, uint32_t now_ms, session_end_reason_t reason)
{
    if ((s == NULL) || !s->active ||
        (reason != SESSION_END_USER_STOP && reason != SESSION_END_DISCONNECTED &&
         reason != SESSION_END_FAULT)) {
        return false;
    }
    s->active      = false;
    s->stop_ms     = now_ms;
    s->last_reason = reason;
    s->total_count++;
    if (reason == SESSION_END_USER_STOP) {
        s->completed_count++;
    }
    return true;
}

bool session_active(const session_t *s)
{
    return (s != NULL) && s->active;
}

uint32_t session_elapsed_ms(const session_t *s, uint32_t now_ms)
{
    if (s == NULL) {
        return 0u;
    }
    return s->active ? elapsed_ms(now_ms, s->start_ms) : elapsed_ms(s->stop_ms, s->start_ms);
}

const char *session_end_reason_name(session_end_reason_t r)
{
    switch (r) {
    case SESSION_END_NONE:         return "NONE";
    case SESSION_END_USER_STOP:    return "USER_STOP";
    case SESSION_END_DISCONNECTED: return "DISCONNECTED";
    case SESSION_END_FAULT:        return "FAULT";
    default:                       return "UNKNOWN";
    }
}
