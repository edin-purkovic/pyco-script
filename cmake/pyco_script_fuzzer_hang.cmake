# The fuzzer's hang bound, end to end (plans/003 10 R19): run as
#   cmake -DBINARY=<pyco-script-fuzzer-tests> -DWORK=<a directory> -P pyco_script_fuzzer_hang.cmake
#
# The planted hang's target never returns on its first input, spinning. The engine's watchdog must end the process with
# 1 past the 200 ms bound of the input thread's processor time, saying so and naming the input (input 0, the first),
# and the mapped file must then hold that input. Nothing traps, and each run is under lldb all the same (-DDEBUGGER),
# as every run goes (AQ118). (An input that sleeps past the bound is not ended: a_sleeping_input_is_not_ended.)

if(NOT BINARY OR NOT WORK)
    message(FATAL_ERROR "pyco_script_fuzzer_hang.cmake needs -DBINARY and -DWORK")
endif()
file(REMOVE_RECURSE "${WORK}")
file(MAKE_DIRECTORY "${WORK}")
set(mapped "${WORK}/mapped")
include("${CMAKE_CURRENT_LIST_DIR}/pyco_script_lldb.cmake")

pyco_script_lldb_run(run TIMEOUT 60 COMMAND "${BINARY}" "--planted-hang=${mapped}")
set(output "${run_OUTPUT}")
set(result "${run_RESULT}")
if(NOT result EQUAL 1 OR NOT output MATCHES "input 0 passed its 200 ms bound of processor time, so the process ends")
    message(FATAL_ERROR "pyco_script fuzzer hang: the watchdog did not end the planted hang (${result}):\n${output}")
endif()

pyco_script_lldb_run(run TIMEOUT 60 COMMAND "${BINARY}" "--read-mapped=${mapped}")
set(reading "${run_OUTPUT}")
set(result "${run_RESULT}")
if(NOT result EQUAL 0 OR NOT reading MATCHES "the mapped file holds [0-9]+ bytes: .*HANG!")
    message(FATAL_ERROR "pyco_script fuzzer hang: the mapped file did not hold the input that hung:\n${reading}")
endif()
string(REGEX MATCH "the mapped file holds [^\n]*" line "${reading}")
message(STATUS "pyco_script fuzzer hang: the watchdog ended it, and ${line}")
