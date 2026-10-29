# Runs a program and requires its standard output to equal a file byte for byte, for generated files that are
# committed (tests/CMakeLists.txt):
#
#   cmake -DPROGRAM=<program> -DEXPECTED=<file> -P pyco_script_compare_output.cmake

if(NOT PROGRAM OR NOT EXPECTED)
    message(FATAL_ERROR "pyco_script_compare_output.cmake needs -DPROGRAM=<program> and -DEXPECTED=<file>")
endif()

execute_process(
    COMMAND "${PROGRAM}"
    INPUT_FILE /dev/null
    OUTPUT_VARIABLE output
    RESULT_VARIABLE result
    TIMEOUT 60)
if(NOT result EQUAL 0)
    message(FATAL_ERROR "${PROGRAM} ended with \"${result}\"")
endif()
file(READ "${EXPECTED}" expected)
if(NOT output STREQUAL expected)
    message(FATAL_ERROR "${EXPECTED} is not what ${PROGRAM} prints: regenerate it, then review the difference")
endif()
message(STATUS "${EXPECTED} is what ${PROGRAM} prints")
