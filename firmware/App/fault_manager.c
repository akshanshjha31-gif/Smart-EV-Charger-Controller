/*
 * fault_manager.c - fault latching and fault history.
 */
#include "fault_manager.h"

#include <string.h>

static bool is_real_fault(fault_code_t code)
{
    return (code > FAULT_NONE) && (code <= FAULT_CODE_MAX);
}

static void history_add(fault_mgr_t *fm, fault_code_t code, fault_event_type_t type,
                        uint32_t now_ms)
{
    fault_record_t *rec = &fm->history[fm->history_head];
    rec->uptime_ms = now_ms;
    rec->code      = code;
    rec->type      = type;

    fm->history_head = (fm->history_head + 1u) % FAULT_HISTORY_LEN;
    if (fm->history_count < FAULT_HISTORY_LEN) {
        fm->history_count++;
    }
}

static void latch(fault_mgr_t *fm, fault_code_t code, uint32_t now_ms)
{
    const fault_mask_t bit = FAULT_BIT(code);

    if ((fm->latched & bit) == 0u) {
        fm->latched |= bit;
        fm->raised_count++;
        history_add(fm, code, FAULT_EVT_RAISED, now_ms);
    }
}

void fault_mgr_init(fault_mgr_t *fm)
{
    memset(fm, 0, sizeof(*fm));
}

void fault_mgr_set_cause(fault_mgr_t *fm, fault_code_t code, bool active, uint32_t now_ms)
{
    if (!is_real_fault(code)) {
        return;
    }

    if (active) {
        fm->causes |= FAULT_BIT(code);
        latch(fm, code, now_ms);
    } else {
        fm->causes &= (fault_mask_t)~FAULT_BIT(code);
    }
}

void fault_mgr_latch(fault_mgr_t *fm, fault_code_t code, uint32_t now_ms)
{
    if (is_real_fault(code)) {
        latch(fm, code, now_ms);
    }
}

void fault_mgr_log(fault_mgr_t *fm, fault_code_t code, uint32_t now_ms)
{
    if (is_real_fault(code)) {
        history_add(fm, code, FAULT_EVT_LOGGED, now_ms);
    }
}

bool fault_mgr_clear(fault_mgr_t *fm, uint32_t now_ms)
{
    if (fm->causes != 0u) {
        return false;
    }

    for (unsigned code = 1u; code <= FAULT_CODE_MAX; code++) {
        if ((fm->latched & FAULT_BIT(code)) != 0u) {
            history_add(fm, (fault_code_t)code, FAULT_EVT_CLEARED, now_ms);
        }
    }
    fm->latched = 0u;
    return true;
}

fault_code_t fault_mgr_active_code(const fault_mgr_t *fm)
{
    for (unsigned code = 1u; code <= FAULT_CODE_MAX; code++) {
        if ((fm->latched & FAULT_BIT(code)) != 0u) {
            return (fault_code_t)code;
        }
    }
    return FAULT_NONE;
}

bool fault_mgr_history_get(const fault_mgr_t *fm, uint32_t index, fault_record_t *out)
{
    if (index >= fm->history_count) {
        return false;
    }

    /* The oldest entry is history_count slots behind the head. Adding the buffer
     * length first keeps the unsigned arithmetic from going negative. */
    const uint32_t oldest = (fm->history_head + FAULT_HISTORY_LEN - fm->history_count) % FAULT_HISTORY_LEN;
    *out = fm->history[(oldest + index) % FAULT_HISTORY_LEN];
    return true;
}

const char *fault_code_name(fault_code_t code)
{
    switch (code) {
    case FAULT_NONE:           return "NONE";
    case FAULT_OVERCURRENT:    return "OVERCURRENT";
    case FAULT_OVERTEMP:       return "OVERTEMP";
    case FAULT_OVERVOLTAGE:    return "OVERVOLTAGE";
    case FAULT_EMERGENCY_STOP: return "EMERGENCY_STOP";
    case FAULT_COMM_TIMEOUT:   return "COMM_TIMEOUT";
    case FAULT_CONFIG_CRC:     return "CONFIG_CRC";
    case FAULT_INTERNAL:       return "INTERNAL";
    default:                   return "UNKNOWN";
    }
}
