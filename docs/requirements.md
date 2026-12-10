# Software Requirements — Smart EV Charger Controller (Simulated AC EVSE)

| Item | Value |
|---|---|
| Document status | Draft v0.1 (Phase 1) |
| Target | STM32F103C8T6 (Cortex-M3, 72 MHz, 64 KB Flash, 20 KB SRAM) |
| Scope | Educational / portfolio simulation of an AC EVSE controller |

> **Safety disclaimer.** This is a simulation project. It is not IEC 61851 compliant,
> it is not safety-certified, and its software fault handling does not replace
> independent hardware protection. The "contactor" output drives an LED only.

---

## 1. Conventions

- Requirement IDs: `FR-xx.y` (functional) and `NFR-xx` (non-functional). Test cases
  in `docs/test_plan.md` trace back to these IDs.
- **Shall** marks a mandatory requirement. **Should** marks a goal that is measured and reported.
- Threshold rule: a value **strictly greater than** its trip threshold is a fault.
  A value equal to the threshold is in range.

### 1.1 Units and numeric ranges (integer arithmetic only; the M3 has no FPU)

| Quantity | Internal unit | Type | Plausible range | Out-of-range handling |
|---|---|---|---|---|
| Current | mA | `int32_t` | 0 … 80 000 mA | Fault 0x07 (implausible reading) |
| Voltage | mV | `int32_t` | 0 … 300 000 mV | Fault 0x07 |
| Temperature | 0.1 °C | `int16_t` | −400 … 1500 (−40.0 … 150.0 °C) | Fault 0x07 |
| Time | ms | `uint32_t` | Wraps at 2³² ms (≈ 49.7 days) | Unsigned modular subtraction |
| Current limit (UART) | A (integer) | `uint8_t` | 6 … `max_current_a` | Command rejected |

### 1.2 Default configuration (safe defaults)

| Field | Default | Valid range | Constraint |
|---|---|---|---|
| `version` | 1 | must equal `CONFIG_VERSION` | — |
| `max_current_a` | 32 A | 6 … 63 A | — |
| `current_limit_a` | 16 A | 6 … `max_current_a` | — |
| `oc_trip_ma` | 36 000 mA | `max_current_a`·1000 … 80 000 | must be ≥ max current |
| `ov_trip_mv` | 253 000 mV (230 V + 10 %) | 231 000 … 300 000 | — |
| `ot_trip_deci_c` | 700 (70.0 °C) | 400 … 1200 | — |
| `ot_hyst_deci_c` | 50 (5.0 °C) | 10 … 200 | — |
| `comm_timeout_ms` | 30 000 ms | 1 000 … 60 000 | — |
| `crc32` | computed | CRC-32/IEEE over all preceding bytes | — |

---

## 2. Functional requirements

### FR-01 Charging state machine
- **FR-01.1** The controller shall implement the states IDLE, CONNECTED, READY, CHARGING, COMPLETED and FAULT.
- **FR-01.2** Transitions shall follow the table in `docs/state_machine.md`. Every (state, event) pair not listed as accepted shall be rejected with a diagnostic reason code.
- **FR-01.3** The state machine shall start in IDLE with the contactor request OFF.
- **FR-01.4** READY shall be entered only when the readiness permissives (§ state_machine.md 4.1) are satisfied.
- **FR-01.5** CHARGING shall be entered only from READY, and only when every start permissive is satisfied.
- **FR-01.6** A critical fault shall move any state to FAULT and set the contactor request OFF. It takes priority over every other event processed in the same control cycle.
- **FR-01.7** CLEAR_FAULT shall be rejected while any fault cause remains active.
- **FR-01.8** The state-machine module shall have no dependency on STM32 HAL or hardware headers and shall compile and run on a host PC.

### FR-02 Non-blocking superloop
- **FR-02.1** The main loop shall service: UART RX/command processing, safety monitoring, fault management, the state machine, session management and diagnostics.
- **FR-02.2** Periodic tasks shall be scheduled by elapsed-time checks using `(uint32_t)(now - last) >= period`, which stays correct across tick rollover.
- **FR-02.3** The control period (safety → fault → state machine → output) shall default to 10 ms (`APP_CONTROL_PERIOD_MS`).
- **FR-02.4** `HAL_Delay()` and other busy waits shall not be used in the main loop.

### FR-03 UART command interface
- **FR-03.1** The firmware shall support `HELP`, `STATUS`, `CONNECT`, `READY`, `START`, `STOP`, `SET_CURRENT <A>`, `INJECT OVERCURRENT|OVERTEMP|OVERVOLTAGE|EMERGENCY_STOP`, `FAULTS`, `CLEAR_FAULT`, `CONFIG_SAVE` and `CONFIG_LOAD`.
- **FR-03.2** Supporting commands added by this design: `DISCONNECT` (vehicle unplugged; needed to leave COMPLETED), `HEARTBEAT` (refreshes the communication timeout, FR-10), and `INJECT CLEAR` (returns simulated sensors to nominal so that fault recovery can be demonstrated).
- **FR-03.3** Lines end with CR, LF or CRLF. Empty lines are ignored. Commands are case-insensitive.
- **FR-03.4** The maximum command length is `CMD_MAX_LEN` = 48 characters, excluding the terminator. **Overflow policy:** once a line exceeds the limit, the rest of it is discarded up to the next terminator, `ERR line_too_long` is sent, and the command error counter is incremented.
- **FR-03.5** Unknown commands, missing or extra arguments, and non-numeric or out-of-range values shall be rejected with an `ERR <reason>` response and counted.
- **FR-03.6** Commands shall be translated into state-machine events. A command shall never drive the contactor directly or bypass a permissive or an active fault.
- **FR-03.7** UART reception shall be interrupt-driven into a fixed-size ring buffer. Transmission shall be non-blocking (TX ring buffer drained by interrupt); when it is full, output is dropped and counted rather than waited on.

### FR-04 Simulated electrical monitoring
- **FR-04.1** A sensor abstraction shall provide current, voltage, temperature, emergency-stop state and a validity flag.
- **FR-04.2** The simulated backend is selected at build time and is separate from any physical driver (ADC/GPIO).
- **FR-04.3** In the simulation, nominal values are 230 V and 25.0 °C. Current equals the active limit while CHARGING and 0 A otherwise.
- **FR-04.4** Limit checks shall be tested at threshold − 1, threshold and threshold + 1 unit.

### FR-05 Fault detection and recovery
- **FR-05.1** Faults 0x01–0x07 shall behave as defined in § 3 of this document.
- **FR-05.2** Every raised fault shall be recorded in the fault history (FR-09.2).
- **FR-05.3** At startup, an invalid stored configuration shall be replaced with safe defaults, and fault 0x06 shall be raised.

### FR-06 Simulated contactor
- **FR-06.1** The output shall be driven only through `charger_hal_set_contactor(bool)`, and only from one call site in the control task, which applies the state machine's contactor request.
- **FR-06.2** The output shall be configured OFF before the clock tree, UART or any application module is initialised.
- **FR-06.3** The contactor request shall be ON only in CHARGING.

### FR-07 Session management
- **FR-07.1** The controller shall track session start tick, stop tick, elapsed time, number of completed sessions and the end reason (USER_STOP, DISCONNECTED, FAULT). A *completed* session is one ended by USER_STOP. A separate total counts every session.
- **FR-07.2** A session starts only on the READY → CHARGING transition and ends only when CHARGING is left.
- **FR-07.3** Elapsed time shall be computed with unsigned modular arithmetic, so that it is correct across tick rollover.

### FR-08 Persistent configuration
- **FR-08.1** The configuration record shall contain magic, version, the limits from § 1.2 and a CRC-32.
- **FR-08.2** Loading shall reject a record with a bad magic number, version or CRC, or any field out of range. The active configuration is then left unchanged, or set to defaults at boot.
- **FR-08.3** `CONFIG_SAVE` shall be rejected while CHARGING. Flash erase/program shall run from the main loop, never from an ISR.
- **FR-08.4** Storage shall go through an abstraction (`storage_read/erase/write`) with a RAM backend for host tests and an internal-Flash backend for the target.
- **FR-08.5** The target backend shall use only the last 1 KB Flash page (0x0800FC00–0x0800FFFF). The linker script shall exclude that page from the application region.

### FR-09 Diagnostics
- **FR-09.1** `STATUS` shall report the state, contactor state, active fault code, current limit, session state and elapsed time, uptime, command error count and fault event count.
- **FR-09.2** Fault history shall be a fixed ring of `FAULT_HISTORY_LEN` = 16 entries (`code`, `uptime_ms`, `type` = RAISED/CLEARED). When it is full, the oldest entry is overwritten and a total-events counter keeps counting.

### FR-10 Communication timeout
- **FR-10.1** The communication supervisor shall be armed only while CHARGING. This simulates a supervised session with a backend or vehicle link.
- **FR-10.2** The timer is (re)started on entry to CHARGING and refreshed **only** by a valid `HEARTBEAT` command. Other commands do not refresh it.
- **FR-10.3** If `comm_timeout_ms` elapses without a refresh while CHARGING, fault 0x05 shall be raised (critical: contactor OFF, state FAULT).

---

## 3. Fault definitions

| Code | Name | Detection | Severity | State / output | Latched | Recovery (CLEAR_FAULT accepted when…) | Before the next session |
|---|---|---|---|---|---|---|---|
| 0x01 | Overcurrent | `current_ma > oc_trip_ma` | Critical | → FAULT, contactor OFF | Yes | `current_ma ≤ oc_trip_ma` | CLEAR_FAULT → IDLE, then the full CONNECT → READY → START sequence |
| 0x02 | Overtemperature | `temp_deci_c > ot_trip_deci_c` | Critical | → FAULT, contactor OFF | Yes | `temp_deci_c ≤ ot_trip_deci_c − ot_hyst_deci_c` | Same as above |
| 0x03 | Overvoltage | `voltage_mv > ov_trip_mv` | Critical | → FAULT, contactor OFF | Yes | `voltage_mv ≤ ov_trip_mv` | Same as above |
| 0x04 | Emergency stop | E-stop input asserted | Critical | → FAULT, contactor OFF | Yes | E-stop input released | Same as above |
| 0x05 | Communication timeout | No `HEARTBEAT` for `comm_timeout_ms` while CHARGING | Critical | → FAULT, contactor OFF | Yes | Supervisor disarmed (always true once out of CHARGING) | Same as above |
| 0x06 | Configuration CRC failure | Stored record fails magic, version, CRC or range check at boot or on `CONFIG_LOAD` | Error | At boot: defaults loaded, → FAULT. On `CONFIG_LOAD`: command rejected, active config kept, event logged, state unchanged | Yes at boot (operator must acknowledge) | Active configuration is valid (defaults satisfy this) | Same as above |
| 0x07 | Internal monitoring failure | Sensor reading invalid or implausible (§ 1.1), or a control cycle late by > 5 × period | Critical | → FAULT, contactor OFF | Yes | Sensor readings valid and plausible | Same as above |

Fault priority when several are active: the lowest code is reported as `active fault`. All active
causes are listed by `FAULTS`.

---

## 4. Non-functional requirements

| ID | Requirement |
|---|---|
| NFR-01 | No RTOS. Bare-metal superloop plus interrupts. |
| NFR-02 | No dynamic memory allocation (`malloc`/`free` are not used). All buffers have a fixed size. |
| NFR-03 | ISRs only move bytes or increment the tick. No parsing, blocking or Flash access in ISRs. |
| NFR-04 | Data shared with ISRs is `volatile`. Ring buffers are single-producer/single-consumer, and each index is written by only one context. Any multi-word shared access uses a short PRIMASK critical section. |
| NFR-05 | Application modules (`App/`) do not include STM32 headers. Hardware access goes through `Drivers/`. |
| NFR-06 | Control-update period target: 10 ms (should; measured and reported). |
| NFR-07 | Software fault-response target: ≤ 20 ms from a condition becoming visible to the safety monitor to the contactor output OFF (should; measured on target with the DWT cycle counter). |
| NFR-08 | The build is reproducible from documented commands (CMake + Ninja, arm-none-eabi-gcc; host tests with GCC). |
| NFR-09 | Integer-only arithmetic in the application. |
