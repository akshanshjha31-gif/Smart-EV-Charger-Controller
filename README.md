# STM32-Based Smart EV Charger Controller — Bare-Metal Firmware

A simulated AC EVSE (Electric Vehicle Supply Equipment) controller for the STM32F103C8
("Blue Pill"), written in bare-metal Embedded C with no RTOS. It demonstrates a charging
state machine, a non-blocking superloop, interrupt-driven UART, fault detection and latching,
session tracking, CRC-protected configuration in internal Flash, and host-side automated testing.

## Safety disclaimer

This is an educational/portfolio simulation. It is **not** IEC 61851 compliant, **not**
safety-certified, and its software fault handling does **not** replace independent hardware
protection. The "contactor" output drives an LED. Do not connect this project to mains voltage,
a vehicle or a charging power stage.

## Verification status

| What | Status |
|---|---|
| Application logic (state machine, faults, safety, sessions, parser, config/CRC, diagnostics) | Built with `-Wall -Wextra -Wconversion -Werror`; **77 unit tests + 56 integration tests pass on the host** |
| Firmware image (`firmware.elf/.hex/.bin`) | **Builds** with arm-none-eabi-gcc 12.3.1 (xPack, via PlatformIO), MinSizeRel, no compiler warnings: FLASH 15 356 B / 63 KB (23.8 %), RAM 4 184 B / 20 KB (20.4 %, incl. 2 KB stack reserve) |
| Flashing, behaviour on the board | **Not yet done**: no board / ST-Link attached so far |
| Timing (10 ms loop, ≤ 20 ms fault response) | Instrumented (DWT cycle counter, reported by `STATUS`); **not yet measured on hardware** |

## Architecture

```
            ┌──────────────── firmware/App (portable C99, no HAL) ────────────────┐
 UART bytes │ command_parser ─► charger_app ─► charger_sm (transition table)      │
 ──────────►│  (line assembly,   │  control step every 10 ms and per command:     │
            │   overflow policy) │   1 sample sensors                             │
            │                    │   2 safety_monitor + comm watchdog ─► fault_mgr│
            │                    │   3 latched fault ⇒ EV_FAULT first             │
            │                    │   4 command event                              │
            │                    │   5 contactor = sm request (single owner)      │
            │ session_manager · config_store (CRC-32) · diagnostics              │
            └───────────────────────────┬─────────────────────────────────────────┘
                                        │ charger_port_t (function pointers)
          ┌─────────────────────────────┴───────────────────────────┐
  firmware/Drivers + Core (STM32 HAL)                  tests/host_simulator
  comms_uart (IRQ ring buffers) · charger_hal (GPIO,   stdin/stdout "UART", virtual
  DWT) · flash_storage (last 1 KB page) ·              time, file-backed "Flash"
  sensor_backend (simulated) · main.c superloop
```

The same `charger_app` code runs on the MCU and in the host simulator, so the integration
tests exercise the real application logic.

Design documents: [requirements](docs/requirements.md) · [state machine](docs/state_machine.md) · [design notes](docs/design_notes.md)

## Hardware

| Pin | Function |
|---|---|
| PA9 / PA10 | USART1 TX / RX, 115200 8N1 (USB-serial adapter, 3.3 V) |
| PB12 | Simulated contactor output, active high → LED + 330 Ω |
| PC13 | On-board LED, mirrors the contactor |
| PB13 | Fault LED, active high → LED + 330 Ω |
| PB14 | Optional e-stop push-button to GND (internal pull-up) |

Flash layout: application 0x08000000–0x0800FBFF (63 KB); configuration page 0x0800FC00–0x0800FFFF (1 KB).

## Build

Prerequisites: CMake ≥ 3.20, Ninja, Python 3 with `pytest` (and `pyserial` for hardware tests),
host GCC (e.g. WinLibs on Windows) and the Arm GNU Toolchain (`arm-none-eabi-gcc`) for the firmware.

```bash
git clone --recurse-submodules <repo-url>     # or: git submodule update --init
# Host: unit tests + simulator + integration tests
cmake --preset host && cmake --build --preset host && ctest --preset host
# Firmware image (build/firmware/firmware/firmware.elf/.hex/.bin)
cmake --preset firmware && cmake --build --preset firmware
```

If `arm-none-eabi-gcc` is not on PATH, set `ARM_TOOLCHAIN_DIR` to its `bin` folder. PlatformIO's
toolchain works: `pio pkg install -g -t platformio/toolchain-gccarmnoneeabi@~1.120301.0`, then
`ARM_TOOLCHAIN_DIR=%USERPROFILE%/.platformio/packages/toolchain-gccarmnoneeabi/bin`.

The link prints newlib's "`_write`/`_read` is not implemented" warnings: they come from libc's exit-time
stdio cleanup, which never runs because `main()` does not return.

## Flash and run

With an ST-Link V2 on SWDIO/SWCLK/GND/3.3V, using PlatformIO's tools
(`pio pkg install -g -t platformio/tool-stlink -t platformio/tool-openocd`):

```powershell
powershell -ExecutionPolicy Bypass -File tools\flash.ps1 -Probe            # is the ST-Link seen?
powershell -ExecutionPolicy Bypass -File tools\flash.ps1 -Build            # build + st-flash
powershell -ExecutionPolicy Bypass -File tools\flash.ps1 -Method openocd   # alternative (accepts CKS32 clones)
python tools/uart_test.py COM5        # scripted hardware smoke test
```

STM32CubeProgrammer works too: `STM32_Programmer_CLI -c port=SWD -w build/firmware/firmware/firmware.hex -v -rst`.

## Try it without hardware

```bash
build/host/tests/host_sim            # type commands; '#TICK 100' advances 100 ms
```

## UART commands

| Command | Effect |
|---|---|
| `HELP`, `STATUS`, `FAULTS` | Help, full status report, fault state + history |
| `CONNECT`, `DISCONNECT`, `READY`, `START`, `STOP` | Charging state-machine events |
| `SET_CURRENT <A>` | Current limit, 6 … max_current (32 A default) |
| `INJECT OVERCURRENT\|OVERTEMP\|OVERVOLTAGE\|EMERGENCY_STOP\|CLEAR` | Simulated fault injection / return to nominal |
| `CLEAR_FAULT` | Recover to IDLE, only when no fault cause is present |
| `HEARTBEAT` | Refreshes the 30 s communication watchdog (armed only while CHARGING) |
| `CONFIG_SAVE`, `CONFIG_LOAD` | Persist / reload configuration (not while CHARGING) |

Every response ends with a line starting with `OK` or `ERR`. Example:

```
> CONNECT
OK state=CONNECTED contactor=OFF
> READY
OK state=READY contactor=OFF
> START
OK state=CHARGING contactor=ON
> INJECT OVERCURRENT
OK injected=OVERCURRENT
FAULT code=0x01 name=OVERCURRENT
state=FAULT contactor=OFF
```

(That transcript was produced by the host simulator, not by hardware.)

## Fault codes

| Code | Fault | Recovery condition |
|---|---|---|
| 0x01 | Overcurrent (> 36 A) | current ≤ trip, then CLEAR_FAULT |
| 0x02 | Overtemperature (> 70.0 °C) | temperature ≤ 65.0 °C (5 °C hysteresis) |
| 0x03 | Overvoltage (> 253 V) | voltage ≤ trip |
| 0x04 | Emergency stop | e-stop released |
| 0x05 | Communication timeout (no HEARTBEAT for 30 s while charging) | automatic once out of CHARGING |
| 0x06 | Stored configuration invalid at boot | defaults loaded; acknowledge with CLEAR_FAULT |
| 0x07 | Internal monitoring failure (sensor invalid, or control cycle > 50 ms late) | sensors valid again |

All faults latch, force the contactor OFF and require `CLEAR_FAULT` followed by a new
CONNECT → READY → START sequence.

## Known limitations

- Simulated sensors only (no ADC). The physical e-stop input is optional and normally-open (not fail-safe wiring).
- Output pins float during reset until `main()` runs; a real design needs an external pull-down.
- Flash erase (≤ 40 ms) stalls the CPU; UART bytes received during `CONFIG_SAVE` can be lost.
- Single configuration record without wear levelling (~10 000 erase cycles per page).
- No IEC 61851 control-pilot (PWM/CP state) handling; connection and readiness are UART commands.
