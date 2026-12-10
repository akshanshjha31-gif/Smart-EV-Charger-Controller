/*
 * session_manager.h - charging session bookkeeping.
 *
 * A session runs from entering CHARGING until leaving it. completed_count only counts
 * sessions the user ended with STOP; total_count counts all of them.
 */
#ifndef SESSION_MANAGER_H
#define SESSION_MANAGER_H

#include <stdbool.h>
#include <stdint.h>

typedef enum {
    SESSION_END_NONE = 0,       /* no session has ended yet */
    SESSION_END_USER_STOP,
    SESSION_END_DISCONNECTED,
    SESSION_END_FAULT
} session_end_reason_t;

typedef struct {
    bool                 active;
    uint32_t             start_ms;
    uint32_t             stop_ms;
    uint32_t             completed_count;
    uint32_t             total_count;
    session_end_reason_t last_end_reason;
} session_t;

void session_init(session_t *s);

/* Returns false if a session is already running. */
bool session_start(session_t *s, uint32_t now_ms);

/* Returns false if no session is running or the reason is not a real end reason. */
bool session_stop(session_t *s, uint32_t now_ms, session_end_reason_t reason);

/* Running: time since start. Ended: length of the last session. None yet: 0. */
uint32_t session_elapsed_ms(const session_t *s, uint32_t now_ms);

const char *session_end_reason_name(session_end_reason_t reason);

#endif /* SESSION_MANAGER_H */
