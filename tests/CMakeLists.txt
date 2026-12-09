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
