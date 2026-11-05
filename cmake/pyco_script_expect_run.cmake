# Runs one program and checks how it ended, for the ctest entries that test failure paths (tests/CMakeLists.txt):
#
#   cmake -DBINARY=<program> [-DARGUMENT=<argument>] [-DDEBUGGER=<lldb>] [-DEXPECTED_EXIT=<code>]
#         [-DEXPECTED_OUTPUT_1=<regex>] [-DEXPECTED_OUTPUT_2=<regex>] [-DEXPECTED_OUTPUT_3=<regex>]
#         [-DFORBIDDEN_OUTPUT=<regex>]
#         -P pyco_script_expect_run.cmake
#
# DEBUGGER runs the program under lldb, as every run of a test binary goes (AQ118): with no stdin, a time limit, and the
# debugger catching a trap so no crash report is written (pyco_script_lldb.cmake). EXPECTED_EXIT is then the program's
# own exit status, as lldb printed it, or `stopped` for one stopped by a trap or a crash. The output checked is stdout
# and stderr together.

if(NOT BINARY)
    message(FATAL_ERROR "pyco_script_expect_run.cmake needs -DBINARY=<program>")
endif()
include("${CMAKE_CURRENT_LIST_DIR}/pyco_script_lldb.cmake")

set(arguments "")
if(DEFINED ARGUMENT AND NOT ARGUMENT STREQUAL "")
    list(APPEND arguments "${ARGUMENT}")
endif()
pyco_script_lldb_run(run TIMEOUT 60 COMMAND "${BINARY}" ${arguments})
set(output "${run_OUTPUT}")
set(result "${run_RESULT}")
if(run_KILLED GREATER 0)
    string(APPEND output "\npyco_script expect run: killed ${run_KILLED} process(es) the run left\n")
endif()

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
