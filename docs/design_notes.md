# Design notes

Why the firmware is built the way it is. Each section names the decision, the reason,
and what was rejected.

## 1. Layering: application vs. platform

`firmware/App` is plain C99 with no HAL include. Everything board-specific (UART, GPIO,
sensors, cycle counter, Flash) is reached through one struct of function pointers,
`charger_port_t`, filled in by `main.c` on the target and by `sim_main.c` on the PC.

- **Why:** the state machine, fault handling, parser and config code are the parts worth
  testing, and they can be tested on a PC in milliseconds (77 unit tests, 56 integration
  tests through the simulator) without a board.
- **Why one struct and not link-time substitution:** all hardware dependencies are
  visible in one place, and `charger_app_init()` checks once that every required function
  is present. The cost is an indirect call per access, a few cycles at 100 Hz.
- **Consequence:** inside the App modules, pointers are never checked for NULL. All
  instances are static and wired at boot; a NULL there is a programming error, not a
  runtime condition. Inputs from outside (UART bytes, stored config, sensor values) are
  validated fully.

## 2. Main loop and timing

Superloop, no RTOS: read UART bytes, run the control cycle when 10 ms have passed, kick
the IWDG, `__WFI()`.

- **Elapsed-time check, not a flag set by a timer ISR:** `elapsed_ms(now, last)` is one
  unsigned subtraction and stays correct when the 32-bit ms tick wraps after 49.7 days.
- **Late-cycle detection:** if a control cycle starts more than 50 ms after the previous
  one, the safety checks did not run on time; that latches fault 0x07. A Flash erase we
  start ourselves (`CONFIG_SAVE`) sets `skip_late_check` so it is not counted.
- **Why no RTOS:** one periodic task plus a command handler. An RTOS would add stacks,
  priorities and locking for no gain.
- **Measured, not assumed:** the DWT cycle counter records the worst-case cycle time and
  the fault-to-contactor-open time; `STATUS` reports both in µs.

## 3. The control step and the single output owner

Every 10 ms, and also for every state-changing command, the same `control_step()` runs:
read sensors → update fault causes → if anything is latched, send `EV_FAULT` first → the
command's event → drive outputs.

- **Fault first:** because `EV_FAULT` is applied before the command's event, a `START`
  arriving together with an overcurrent can never close the contactor.
- **One writer:** `drive_outputs()` is the only code that calls `set_contactor()`, and it
  rewrites the pin every step from the state machine. There is no second path that
  could leave the pin out of step with the state.
- **Commands run a step too:** the reply to `START` reflects the real result, not a guess
  about what the next periodic cycle will do.

## 4. State machine

A 6 × 7 table (`charger_sm.c`): every state/event pair is either a transition, optionally
guarded, or a named rejection reason.

- **Why a table rather than a switch:** the table is complete by construction and can be
  compared line by line with `docs/state_machine.md`; a unit test walks all 42 cells.
- **Guards** take a `charger_permissives_t` snapshot built by the app, so the state
  machine itself never reads sensors.
- **Corrupted state:** if the state variable holds an out-of-range value (e.g. a RAM
  upset), it is forced to `FAULT`, which opens the contactor.

## 5. Faults: cause vs. latch

The fault manager keeps two bitmasks: `causes` (the condition is present now) and
`latched` (it happened and has not been acknowledged).

- A cause going active sets its latch. `CLEAR_FAULT` clears latches **only if no cause is
  active**, so an overtemperature cannot be acknowledged while the charger is still hot.
- A bad stored config at boot latches 0x06 (the operator must acknowledge running on
  defaults). A bad record on `CONFIG_LOAD` is only **logged**: the running config is still
  good, so there is no reason to stop.
- History is a 16-entry ring buffer with an explicit head and count; when full, the
  oldest entry is overwritten.

## 6. Safety monitor

- **Plausibility before limits:** a reading outside its physical range (e.g. −50 A) or a
  failed read gives fault 0x07 only. Comparing garbage against trip limits would give a
  random answer either way.
- **Overtemperature hysteresis:** trips above 70.0 °C, releases at 65.0 °C, so it does not
  chatter around the threshold.
- **Integer units only** (mA, mV, 0.1 °C): no FPU on the Cortex-M3, and integer comparisons
  are exact.

## 7. Comm watchdog

While `CHARGING`, the host must send `HEARTBEAT` within `comm_timeout_ms` (default 30 s),
otherwise fault 0x05. It is armed only on entry to `CHARGING`, so a charger sitting idle
with no host attached does not fault. Only `HEARTBEAT` refreshes it, not any command,
so a stuck host that keeps repeating `STATUS` is still detected.

## 8. UART driver

Interrupt-driven, register-level ISR, two single-producer/single-consumer ring buffers
(RX 128 B, TX 1 KB).

- Each index is written by exactly one context (ISR or main), and indices are 16-bit, so
  every load/store is a single instruction on the M3: no lock needed. Buffers and indices
  are `volatile` so the data byte is stored before the index that publishes it.
- `USART1->CR1` is modified by both contexts (TXEIE), so main does that read-modify-write
  with interrupts masked (PRIMASK save/restore).
- **TX is all-or-nothing:** a line that does not fit is dropped whole and counted, never
  half-sent, and the main loop never blocks waiting for the UART.
- **Why not `HAL_UART_Receive_IT`:** it is built for fixed-length transfers. For a byte
  stream it has to be re-armed from the callback after every byte, and its error
  handling aborts the transfer. A ten-line RXNE handler is simpler and easier to reason
  about.

## 9. Configuration in Flash

- **Explicit byte layout** (`config_store.h`) instead of `memcpy` of the struct: padding
  and field order cannot silently change the stored format.
- **Check order on load:** erased → magic → CRC → version → ranges. An erased page is a
  normal "first boot", not a fault.
- **CRC-32, bitwise:** a lookup table would cost 1 KB of Flash to speed up a 24-byte
  calculation that runs only on load and save.
- **Flash wear:** `CONFIG_SAVE` reads the stored record first and skips the erase if it is
  identical. After writing, it reads back and compares.
- **Reserved page:** the linker script gives the last 1 KB page its own `CONFIG` region,
  so code can never be placed there, and the driver refuses to erase anything that is not
  exactly that one aligned page.
- **Not while charging:** a page erase stalls the CPU (the code runs from the same Flash)
  for up to ~40 ms.

## 10. Start-up and failure behaviour

- `charger_hal_early_init()` runs before `HAL_Init()`: it writes the output latches low
  **before** switching the pins to output mode, so the contactor pin never drives high,
  not even for one instruction.
- HardFault and the other fault handlers open the contactor with a direct BSRR write (the
  HAL state may be corrupt by then) and spin until the IWDG resets the MCU.
- IWDG ~500 ms nominal (333–667 ms with LSI tolerance); the longest legitimate stall is a
  ~40 ms page erase.
- Clock: 72 MHz from the crystal, falling back to 64 MHz from the internal oscillator if
  the crystal does not start. The boot banner reports which clock is in use.

## 11. Memory

No heap: `_sbrk` always fails, so an accidental `malloc` returns NULL instead of growing
into the stack. Everything is statically allocated. Current image: about 15 KB Flash, 4 KB RAM
including a 2 KB stack reserve.

## 12. Known limitations

- Sensors are simulated; there is no ADC front end yet.
- Not tested on hardware yet; timing figures are instrumented but not measured.
- Between reset and `charger_hal_early_init()` the pins float; real hardware needs a
  pull-down on the contactor driver input.
- No claim of IEC 61851 conformance or functional-safety certification.

## Debugging tips

- `build/host/tests/host_sim` runs the real application on the PC. Type commands;
  `#TICK 100` advances time by 100 ms, `#SENSOR_FAIL 1` breaks the sensors, `#CONTACTOR`
  shows the simulated pin.
- `STATUS` shows state, sensors, counters and timing; `FAULTS` shows the latched/cause
  masks and the history with timestamps.
