# Charging State Machine Design

Implements FR-01. Module: `firmware/App/charger_sm.{c,h}`. The module is pure C99 with
no HAL includes, so it can be unit-tested on a host PC.

## 1. States

| State | Meaning | Contactor request |
|---|---|---|
| `CHARGER_IDLE` | No vehicle connected | OFF |
| `CHARGER_CONNECTED` | Vehicle plugged in, not yet ready | OFF |
| `CHARGER_READY` | Vehicle ready, readiness permissives satisfied, waiting for START | OFF |
| `CHARGER_CHARGING` | Session active, energy transfer permitted | **ON** |
| `CHARGER_COMPLETED` | Session ended normally; vehicle still plugged in | OFF |
| `CHARGER_FAULT` | Fault latched; only CLEAR_FAULT is accepted | OFF |

## 2. Events

| Event | Source |
|---|---|
| `EV_CONNECT`, `EV_DISCONNECT`, `EV_READY`, `EV_START`, `EV_STOP`, `EV_CLEAR_FAULT` | UART commands (via command parser) |
| `EV_FAULT` | Fault manager, when one or more critical/latched faults are active |

## 3. Transition table

`→ X` = accepted, next state X. `✗ reason` = rejected, state unchanged, reason returned.

| State \ Event | CONNECT | DISCONNECT | READY | START | STOP | CLEAR_FAULT | FAULT |
|---|---|---|---|---|---|---|---|
| **IDLE** | → CONNECTED | ✗ NOT_CONNECTED | ✗ NOT_CONNECTED | ✗ NOT_READY | ✗ NOT_CHARGING | ✗ NO_FAULT | → FAULT |
| **CONNECTED** | ✗ ALREADY_CONNECTED | → IDLE | → READY ¹ | ✗ NOT_READY | ✗ NOT_CHARGING | ✗ NO_FAULT | → FAULT |
| **READY** | ✗ ALREADY_CONNECTED | → IDLE | ✗ ALREADY_READY | → CHARGING ² | ✗ NOT_CHARGING | ✗ NO_FAULT | → FAULT |
| **CHARGING** | ✗ ALREADY_CONNECTED | → IDLE ³ | ✗ ALREADY_READY | ✗ ALREADY_CHARGING | → COMPLETED ³ | ✗ NO_FAULT | → FAULT ³ |
| **COMPLETED** | ✗ ALREADY_CONNECTED | → IDLE | → READY ¹ | ✗ NOT_READY | ✗ NOT_CHARGING | ✗ NO_FAULT | → FAULT |
| **FAULT** | ✗ FAULT_ACTIVE | ✗ FAULT_ACTIVE | ✗ FAULT_ACTIVE | ✗ FAULT_ACTIVE | ✗ FAULT_ACTIVE | → IDLE ⁴ | → FAULT (stays) |

¹ Guard: readiness permissives (§ 4.1). If any one fails → `✗ PERMISSIVE_FAILED`.
² Guard: start permissives (§ 4.2). If any one fails → `✗ PERMISSIVE_FAILED`. Action: contactor request ON, session start.
³ Action: contactor request OFF, session end. Reason: DISCONNECTED / USER_STOP / FAULT respectively.
⁴ Guard: no fault cause active. Otherwise → `✗ FAULT_CAUSE_ACTIVE`. Recovery always returns to IDLE,
so the full CONNECT → READY → START sequence is required before the next session.

## 4. Permissives (guards)

The state machine does not read sensors itself. The caller (the control task) passes a
`charger_permissives_t` snapshot built by the safety monitor and fault manager. This keeps
the module deterministic and host-testable.

### 4.1 Readiness permissives (CONNECTED/COMPLETED → READY)
- No fault cause active.
- Active configuration valid.
- Sensor readings valid and plausible.

### 4.2 Start permissives (READY → CHARGING)
- All readiness permissives.
- Current limit within `[6 A, max_current_a]`.

## 5. Fault priority within a control cycle

Each 10 ms control cycle runs in this fixed order:

1. Safety monitor samples sensors → fault manager updates active causes.
2. If any critical fault is active → `EV_FAULT` is processed **first**.
3. Queued command events are processed next. In FAULT, every event other than CLEAR_FAULT is rejected.
4. The output stage applies `charger_sm_contactor_request()` through `charger_hal_set_contactor()` (the single owner).

As a result, a UART command queued in the same cycle as a fault can never switch the contactor on.

## 6. Diagram

```mermaid
stateDiagram-v2
    [*] --> IDLE
    IDLE --> CONNECTED: CONNECT
    CONNECTED --> READY: READY [readiness OK]
    CONNECTED --> IDLE: DISCONNECT
    READY --> CHARGING: START [start permissives OK] / contactor ON
    READY --> IDLE: DISCONNECT
    CHARGING --> COMPLETED: STOP / contactor OFF
    CHARGING --> IDLE: DISCONNECT / contactor OFF
    COMPLETED --> READY: READY [readiness OK]
    COMPLETED --> IDLE: DISCONNECT
    IDLE --> FAULT: FAULT
    CONNECTED --> FAULT: FAULT
    READY --> FAULT: FAULT
    CHARGING --> FAULT: FAULT / contactor OFF
    COMPLETED --> FAULT: FAULT
    FAULT --> IDLE: CLEAR_FAULT [no cause active]
```

## 7. Planned public interface

```c
typedef enum { CHARGER_IDLE, CHARGER_CONNECTED, CHARGER_READY,
               CHARGER_CHARGING, CHARGER_COMPLETED, CHARGER_FAULT } charger_state_t;

typedef enum { EV_CONNECT, EV_DISCONNECT, EV_READY, EV_START,
               EV_STOP, EV_CLEAR_FAULT, EV_FAULT } charger_event_t;

typedef enum { SM_OK, SM_REJ_NOT_CONNECTED, SM_REJ_ALREADY_CONNECTED, SM_REJ_NOT_READY,
               SM_REJ_ALREADY_READY, SM_REJ_NOT_CHARGING, SM_REJ_ALREADY_CHARGING,
               SM_REJ_NO_FAULT, SM_REJ_FAULT_ACTIVE, SM_REJ_FAULT_CAUSE_ACTIVE,
               SM_REJ_PERMISSIVE_FAILED, SM_REJ_INVALID_EVENT } sm_result_t;

typedef struct {
    bool no_fault_active;
    bool config_valid;
    bool sensors_valid;
    bool current_limit_valid;
} charger_permissives_t;

void            charger_sm_init(charger_sm_t *sm);
sm_result_t     charger_sm_handle(charger_sm_t *sm, charger_event_t ev,
                                  const charger_permissives_t *p);
charger_state_t charger_sm_state(const charger_sm_t *sm);
bool            charger_sm_contactor_request(const charger_sm_t *sm);
const char     *charger_sm_state_name(charger_state_t s);
const char     *charger_sm_result_name(sm_result_t r);
```
