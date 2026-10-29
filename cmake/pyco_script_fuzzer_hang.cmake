# The fuzzer's hang bound, end to end (plans/003 10 R19): run as
#   cmake -DBINARY=<pyco-script-fuzzer-tests> -DWORK=<a directory> -P pyco_script_fuzzer_hang.cmake
#
# The planted hang's target never returns on its first input, spinning. The engine's watchdog must end the process with
# 1 past the 200 ms bound of the input thread's processor time, saying so and naming the input (input 0, the first),
# and the mapped file must then hold that input. Nothing traps, so no debugger is needed. (An input that sleeps past
# the bound is not ended: a_sleeping_input_is_not_ended.)

if(NOT BINARY OR NOT WORK)
    message(FATAL_ERROR "pyco_script_fuzzer_hang.cmake needs -DBINARY and -DWORK")
endif()
file(REMOVE_RECURSE "${WORK}")
file(MAKE_DIRECTORY "${WORK}")
set(mapped "${WORK}/mapped")
if(WIN32)
    set(no_input NUL)
else()
    set(no_input /dev/null)
endif()

execute_process(
    COMMAND "${BINARY}" "--planted-hang=${mapped}"
    INPUT_FILE "${no_input}"
    OUTPUT_VARIABLE output
    ERROR_VARIABLE output
    RESULT_VARIABLE result
    TIMEOUT 60)
if(NOT result EQUAL 1 OR NOT output MATCHES "input 0 passed its 200 ms bound of processor time, so the process ends")
    message(FATAL_ERROR "pyco_script fuzzer hang: the watchdog did not end the planted hang (${result}):\n${output}")
endif()

execute_process(
    COMMAND "${BINARY}" "--read-mapped=${mapped}"
    INPUT_FILE "${no_input}"
    OUTPUT_VARIABLE reading
    ERROR_VARIABLE reading
    RESULT_VARIABLE result
    TIMEOUT 60)
if(NOT result EQUAL 0 OR NOT reading MATCHES "the mapped file holds [0-9]+ bytes: .*HANG!")
    message(FATAL_ERROR "pyco_script fuzzer hang: the mapped file did not hold the input that hung:\n${reading}")
endif()
string(REGEX MATCH "the mapped file holds [^\n]*" line "${reading}")
message(STATUS "pyco_script fuzzer hang: the watchdog ended it, and ${line}")
