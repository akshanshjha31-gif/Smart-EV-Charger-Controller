# STM32F103C8 firmware image. Configured only when cross-compiling (preset "firmware").

set(HAL_DIR    ${CMAKE_CURRENT_SOURCE_DIR}/third_party/stm32f1xx_hal_driver)
set(DEVICE_DIR ${CMAKE_CURRENT_SOURCE_DIR}/third_party/cmsis_device_f1)
set(CORE_DIR   ${CMAKE_CURRENT_SOURCE_DIR}/third_party/cmsis_core)

if(NOT EXISTS ${HAL_DIR}/Src/stm32f1xx_hal.c)
    message(FATAL_ERROR "STM32 HAL missing. Run: git submodule update --init --recursive")
endif()

set(MCU_DEFINES STM32F103xB USE_HAL_DRIVER)
set(MCU_INCLUDES
    ${CMAKE_CURRENT_SOURCE_DIR}/Core/Inc
    ${HAL_DIR}/Inc
    ${DEVICE_DIR}/Include
    ${CORE_DIR}/Include)

# --- ST HAL + CMSIS startup: third-party code, built without -Werror -------------------
add_library(stm32_hal STATIC
    ${HAL_DIR}/Src/stm32f1xx_hal.c
    ${HAL_DIR}/Src/stm32f1xx_hal_cortex.c
    ${HAL_DIR}/Src/stm32f1xx_hal_dma.c
    ${HAL_DIR}/Src/stm32f1xx_hal_flash.c
    ${HAL_DIR}/Src/stm32f1xx_hal_flash_ex.c
    ${HAL_DIR}/Src/stm32f1xx_hal_gpio.c
    ${HAL_DIR}/Src/stm32f1xx_hal_gpio_ex.c
    ${HAL_DIR}/Src/stm32f1xx_hal_iwdg.c
    ${HAL_DIR}/Src/stm32f1xx_hal_pwr.c
    ${HAL_DIR}/Src/stm32f1xx_hal_rcc.c
    ${HAL_DIR}/Src/stm32f1xx_hal_rcc_ex.c
    ${HAL_DIR}/Src/stm32f1xx_hal_uart.c
    ${DEVICE_DIR}/Source/Templates/system_stm32f1xx.c)
target_compile_definitions(stm32_hal PUBLIC ${MCU_DEFINES})
target_include_directories(stm32_hal PUBLIC ${MCU_INCLUDES})
target_compile_options(stm32_hal PRIVATE -Wall -Wno-unused-parameter)

# --- Firmware image ----------------------------------------------------------------------
add_executable(firmware
    Core/Src/main.c
    Core/Src/stm32f1xx_it.c
    Core/Src/syscalls.c
    Drivers/charger_hal.c
    Drivers/comms_uart.c
    Drivers/flash_storage.c
    ${DEVICE_DIR}/Source/Templates/gcc/startup_stm32f103xb.s)
set_target_properties(firmware PROPERTIES SUFFIX ".elf")
target_include_directories(firmware PRIVATE Drivers)
target_link_libraries(firmware PRIVATE app sim_sensors stm32_hal)
target_compile_options(firmware PRIVATE $<$<COMPILE_LANGUAGE:C>:${APP_WARNINGS}>)
target_link_options(firmware PRIVATE
    -T${CMAKE_CURRENT_SOURCE_DIR}/Core/STM32F103C8Tx_FLASH.ld
    -Wl,-Map=$<TARGET_FILE_DIR:firmware>/firmware.map,--cref)
set_property(TARGET firmware APPEND PROPERTY LINK_DEPENDS
    ${CMAKE_CURRENT_SOURCE_DIR}/Core/STM32F103C8Tx_FLASH.ld)

add_custom_command(TARGET firmware POST_BUILD
    COMMAND ${CMAKE_OBJCOPY} -O ihex   $<TARGET_FILE:firmware> $<TARGET_FILE_DIR:firmware>/firmware.hex
    COMMAND ${CMAKE_OBJCOPY} -O binary $<TARGET_FILE:firmware> $<TARGET_FILE_DIR:firmware>/firmware.bin
    COMMAND ${CMAKE_SIZE} --format=berkeley $<TARGET_FILE:firmware>
    COMMENT "Generating firmware.hex / firmware.bin and size report")
