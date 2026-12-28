# Runs a program and requires its standard output to equal a file byte for byte, for generated files that are
# committed (tests/CMakeLists.txt):
#
#   cmake -DPROGRAM=<program> -DEXPECTED=<file> [-DARGUMENTS=<argument>;...] [-DEXPECTED_EXIT=<status>]
#         -P pyco_script_compare_output.cmake
#
# EXPECTED_EXIT is the status it ends by, 0 unless given: a check's that refuses what it is given is not 0.

if(NOT PROGRAM OR NOT EXPECTED)
    message(FATAL_ERROR "pyco_script_compare_output.cmake needs -DPROGRAM=<program> and -DEXPECTED=<file>")
endif()

# Under lldb when -DDEBUGGER gives it (AQ118), its standard output alone sent to a file, which lldb's lines never reach.
include("${CMAKE_CURRENT_LIST_DIR}/pyco_script_lldb.cmake")
get_filename_component(name "${EXPECTED}" NAME)
set(printed "${CMAKE_CURRENT_BINARY_DIR}/compare-output-${name}")
pyco_script_lldb_run(run TIMEOUT 60 STDOUT "${printed}" COMMAND "${PROGRAM}" ${ARGUMENTS})
if(NOT DEFINED EXPECTED_EXIT)
    set(EXPECTED_EXIT 0)
endif()
if(NOT run_RESULT STREQUAL "${EXPECTED_EXIT}")
    message(FATAL_ERROR "${PROGRAM} ended with \"${run_RESULT}\", not \"${EXPECTED_EXIT}\"\n${run_OUTPUT}")
endif()
file(READ "${printed}" output)
file(REMOVE "${printed}")
file(READ "${EXPECTED}" expected)
if(NOT output STREQUAL expected)
    message(FATAL_ERROR "${EXPECTED} is not what ${PROGRAM} prints: regenerate it, then review the difference")
endif()
message(STATUS "${EXPECTED} is what ${PROGRAM} prints")
