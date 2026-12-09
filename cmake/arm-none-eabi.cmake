# CMake toolchain file: Arm GNU Toolchain (arm-none-eabi-gcc) for Cortex-M3.
#
# The toolchain is found on PATH, or set ARM_TOOLCHAIN_DIR to its "bin" directory:
#   cmake --preset firmware -DARM_TOOLCHAIN_DIR="C:/Program Files (x86)/Arm GNU Toolchain arm-none-eabi/14.3 rel1/bin"

set(CMAKE_SYSTEM_NAME Generic)
set(CMAKE_SYSTEM_PROCESSOR arm)
set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)  # no linker script needed for checks

set(ARM_TOOLCHAIN_DIR "$ENV{ARM_TOOLCHAIN_DIR}" CACHE PATH "Arm GNU Toolchain bin directory (optional)")
if(ARM_TOOLCHAIN_DIR)
    set(_p "${ARM_TOOLCHAIN_DIR}/")
else()
    set(_p "")
endif()
if(CMAKE_HOST_WIN32)
    set(_e ".exe")
else()
    set(_e "")
endif()

set(CMAKE_C_COMPILER   "${_p}arm-none-eabi-gcc${_e}")
set(CMAKE_ASM_COMPILER "${_p}arm-none-eabi-gcc${_e}")
set(CMAKE_OBJCOPY      "${_p}arm-none-eabi-objcopy${_e}" CACHE FILEPATH "objcopy")
set(CMAKE_SIZE         "${_p}arm-none-eabi-size${_e}"    CACHE FILEPATH "size")

set(MCU_FLAGS "-mcpu=cortex-m3 -mthumb -mfloat-abi=soft")
set(CMAKE_C_FLAGS_INIT   "${MCU_FLAGS} -ffunction-sections -fdata-sections -fno-common -fstack-usage")
set(CMAKE_ASM_FLAGS_INIT "${MCU_FLAGS} -x assembler-with-cpp")
set(CMAKE_EXE_LINKER_FLAGS_INIT
    "${MCU_FLAGS} --specs=nano.specs --specs=nosys.specs -Wl,--gc-sections -Wl,--print-memory-usage")

set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
