# Host-side tests. Built only when not cross-compiling.

add_library(unity STATIC third_party/unity/unity.c)
target_include_directories(unity PUBLIC third_party/unity)

function(add_unit_test name)
    add_executable(${name} unit/${name}.c)
    target_link_libraries(${name} PRIVATE app unity)
    target_compile_options(${name} PRIVATE -Wall -Wextra -Werror)
    add_test(NAME ${name} COMMAND ${name})
endfunction()

add_unit_test(test_charger_sm)
add_unit_test(test_fault_manager)
add_unit_test(test_safety_monitor)
add_unit_test(test_session_manager)
add_unit_test(test_command_parser)
add_unit_test(test_config_store)

# Host simulator: the real application core with a stdin/stdout "UART" and virtual time.
add_executable(host_sim host_simulator/sim_main.c)
target_link_libraries(host_sim PRIVATE app sim_sensors)
target_compile_options(host_sim PRIVATE -Wall -Wextra -Werror)

# Integration tests (pytest) drive host_sim. Registered with CTest when Python is available.
find_package(Python3 COMPONENTS Interpreter)
if(Python3_FOUND)
    add_test(NAME integration_pytest
             COMMAND ${Python3_EXECUTABLE} -m pytest -q ${CMAKE_CURRENT_SOURCE_DIR}/integration
             WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/..)
    set_tests_properties(integration_pytest PROPERTIES
             ENVIRONMENT "HOST_SIM=$<TARGET_FILE:host_sim>")
endif()
