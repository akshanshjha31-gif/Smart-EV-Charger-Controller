cmake_minimum_required(VERSION 3.20)
project(smart_ev_charger LANGUAGES C)

set(CMAKE_C_STANDARD 99)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

# Strict warnings for project code (applied per target, not to third-party code).
set(APP_WARNINGS -Wall -Wextra -Wpedantic -Wshadow -Wconversion -Wsign-conversion
                 -Wstrict-prototypes -Wmissing-prototypes -Werror)

# Portable application modules: built identically for host tests and for the MCU.
add_library(app STATIC
    firmware/App/charger_sm.c
    firmware/App/fault_manager.c
    firmware/App/safety_monitor.c
    firmware/App/session_manager.c
    firmware/App/command_parser.c
    firmware/App/config_store.c
    firmware/App/diagnostics.c
    firmware/App/charger_app.c
)
target_include_directories(app PUBLIC firmware/App firmware/Inc)
target_compile_options(app PRIVATE ${APP_WARNINGS})

# Simulated sensor backend: portable, shared by the firmware and the host simulator.
add_library(sim_sensors STATIC firmware/Drivers/sensor_backend.c)
target_include_directories(sim_sensors PUBLIC firmware/Drivers)
target_link_libraries(sim_sensors PUBLIC app)
target_compile_options(sim_sensors PRIVATE ${APP_WARNINGS})

if(CMAKE_CROSSCOMPILING)
    # Firmware target is added in Phase 3 (needs arm-none-eabi-gcc and the STM32F1 HAL).
    message(FATAL_ERROR "Firmware build not yet implemented (Phase 3).")
else()
    enable_testing()
    add_subdirectory(tests)
endif()
