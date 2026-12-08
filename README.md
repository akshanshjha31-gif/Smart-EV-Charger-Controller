# STM32-Based Smart EV Charger Controller — Bare-Metal Firmware

> **Status: in development (Phase 1 — requirements and design).** Nothing below has been
> built or tested yet. Results will be added to this README only after they have been measured.

A simulated AC EVSE (Electric Vehicle Supply Equipment) controller for the STM32F103C8T6
("Blue Pill"), written in bare-metal Embedded C with no RTOS. It demonstrates a charging
state machine, a non-blocking superloop, interrupt-driven UART, fault detection and latching,
session tracking, CRC-protected configuration and host-side automated testing.

## Safety disclaimer

This is an educational/portfolio simulation. It is **not** IEC 61851 compliant, **not**
safety-certified, and its software fault handling does **not** replace independent hardware
protection. The "contactor" output drives an LED. Do not connect this project to mains voltage,
a vehicle or a charging power stage.

## Documents

- [Requirements](docs/requirements.md)
- [State machine design](docs/state_machine.md)

## Planned repository layout

```
firmware/
  App/        portable application logic (no HAL includes): state machine, safety,
              faults, sessions, command parser, config store, diagnostics
  Drivers/    hardware abstraction: contactor/LED GPIO, UART ring buffers, sensor backend,
              Flash storage backend
  Core/       main.c, STM32 startup, system clock, linker script, interrupt handlers
  Inc/        app_config.h (timing constants, limits), app_types.h, app_events.h
  third_party/ STM32F1 HAL + CMSIS (pinned git submodules)
tests/
  unit/       Unity-based C unit tests, built for the host PC
  integration/ pytest tests driving the host simulator (and the board over serial)
  host_simulator/ the App modules linked against a host HAL (stdin/stdout, simulated time)
tools/        uart_test.py, run_tests.sh
docs/         requirements, architecture, ICD, fault codes, test plan/report, timing, traceability
```

## Toolchain (planned)

| Tool | Purpose |
|---|---|
| Arm GNU Toolchain (`arm-none-eabi-gcc`) | Firmware cross-compiler |
| GCC for Windows (WinLibs/MinGW-w64) | Host build of unit tests and simulator |
| CMake ≥ 3.20 + Ninja | Build system (separate firmware and host presets) |
| Python 3 + pytest + pyserial | Integration tests, serial test tool |
| STM32CubeProgrammer / ST-Link | Flashing (installed) |
| VS Code + CMake Tools + Cortex-Debug | Editing, building, SWD debugging (installed) |
