# Runs one program and checks how it ended, for the ctest entries that test failure paths (tests/CMakeLists.txt):
#
#   cmake -DBINARY=<program> [-DARGUMENT=<argument>] [-DDEBUGGER=<lldb>] [-DEXPECTED_EXIT=<code>]
#         [-DEXPECTED_OUTPUT_1=<regex>] [-DEXPECTED_OUTPUT_2=<regex>] [-DEXPECTED_OUTPUT_3=<regex>]
#         [-DFORBIDDEN_OUTPUT=<regex>]
#         -P pyco_script_expect_run.cmake
#
# DEBUGGER runs the program under lldb, as a run expected to crash must be run: with no stdin, a time limit, and the
# debugger catching the trap so no crash report is written. The output checked is stdout and stderr together.

if(NOT BINARY)
    message(FATAL_ERROR "pyco_script_expect_run.cmake needs -DBINARY=<program>")
endif()

if(DEBUGGER)
    # -k commands run only once the program has crashed or trapped; with -o nothing would run after the stop.
    set(command "${DEBUGGER}" --batch -o run -k "bt 6" -k quit -- "${BINARY}")
else()
    set(command "${BINARY}")
endif()
if(DEFINED ARGUMENT AND NOT ARGUMENT STREQUAL "")
    list(APPEND command "${ARGUMENT}")
endif()
if(WIN32)
    set(no_input NUL)
else()
    set(no_input /dev/null)
endif()

execute_process(
    COMMAND ${command}
    INPUT_FILE "${no_input}"
    OUTPUT_VARIABLE output
    ERROR_VARIABLE output
    RESULT_VARIABLE result
    TIMEOUT 60)

set(failures "")
if(DEFINED EXPECTED_EXIT AND NOT "${result}" STREQUAL "${EXPECTED_EXIT}")
    list(APPEND failures "it ended with \"${result}\", not exit code ${EXPECTED_EXIT}")
endif()
foreach(name IN ITEMS EXPECTED_OUTPUT_1 EXPECTED_OUTPUT_2 EXPECTED_OUTPUT_3)
    if(DEFINED ${name} AND NOT output MATCHES "${${name}}")
        list(APPEND failures "its output does not match \"${${name}}\"")
    endif()
endforeach()
if(DEFINED FORBIDDEN_OUTPUT AND output MATCHES "${FORBIDDEN_OUTPUT}")
    list(APPEND failures "its output matches \"${FORBIDDEN_OUTPUT}\"")
endif()

if(failures)
    list(JOIN failures "; " report)
    message(FATAL_ERROR "${BINARY} ${ARGUMENT}: ${report}\n--- output ---\n${output}")
endif()
message(STATUS "${BINARY} ${ARGUMENT}: ended as expected\n--- output ---\n${output}")
