# The fuzzer's mapped file, end to end (plans/003 10 R19): run as
#   cmake -DBINARY=<pyco-script-fuzzer-tests> -DWORK=<a directory> -DDEBUGGER=<lldb> -P pyco_script_fuzzer_crash.cmake
#
# The planted crash's target traps on its first input, under lldb, so no crash report is written. The mapped file must
# then hold that input, whatever ended the process. The reducer reads it and shrinks it, each candidate replayed under
# lldb in a process of its own and kept only while it traps as the input did, to "PYCO!" alone, the five bytes the
# target traps on, whose signature is the input's.

if(NOT BINARY OR NOT WORK OR NOT DEBUGGER)
    message(FATAL_ERROR "pyco_script_fuzzer_crash.cmake needs -DBINARY, -DWORK and -DDEBUGGER")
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
    COMMAND "${DEBUGGER}" --batch -o "process launch -X false" -k "bt 4" -k quit -- "${BINARY}" "--planted-crash=${mapped}"
    INPUT_FILE "${no_input}"
    OUTPUT_VARIABLE output
    ERROR_VARIABLE output
    TIMEOUT 120)
if(NOT output MATCHES "stop reason")
    message(FATAL_ERROR "pyco_script fuzzer crash: the planted crash did not trap:\n${output}")
endif()
if(NOT EXISTS "${mapped}")
    message(FATAL_ERROR "pyco_script fuzzer crash: no mapped file was left")
endif()

execute_process(
    COMMAND "${BINARY}" "--reduce-crash=${mapped}" "--debugger=${DEBUGGER}"
    INPUT_FILE "${no_input}"
    OUTPUT_VARIABLE reduction
    ERROR_VARIABLE reduction
    RESULT_VARIABLE result
    TIMEOUT 600)
if(NOT result EQUAL 0 OR NOT reduction MATCHES "the mapped file holds [0-9]+ bytes: .*PYCO!")
    message(FATAL_ERROR "pyco_script fuzzer crash: the mapped file did not hold the input that trapped:\n${reduction}")
endif()
if(NOT reduction MATCHES "reduced to 5 bytes in [0-9]+ candidates: PYCO!")
    message(FATAL_ERROR "pyco_script fuzzer crash: the input was not reduced to the pattern alone:\n${reduction}")
endif()
# In at most the 17 candidates a pass stepping on by its run takes here (10-3-2), the reduction being the same on every
# run (pyco_script_fuzzer_reduction.cmake says why).
string(REGEX MATCH "reduced to 5 bytes in ([0-9]+) candidates" ignored "${reduction}")
set(candidates "${CMAKE_MATCH_1}")
if(candidates GREATER 17)
    message(FATAL_ERROR "pyco_script fuzzer crash: ${candidates} candidates, past the 17 a run-by-run pass takes:\n${reduction}")
endif()
string(REGEX MATCH "the input fails: ([^\n]*)" ignored "${reduction}")
set(original "${CMAKE_MATCH_1}")
string(REGEX MATCH "the reduced input fails: ([^\n]*)" ignored "${reduction}")
set(reduced "${CMAKE_MATCH_1}")
if(NOT original MATCHES "^a trap: " OR NOT original STREQUAL reduced)
    message(FATAL_ERROR "pyco_script fuzzer crash: the input and the reduced input do not trap alike:\n${reduction}")
endif()
string(REGEX MATCH "reduced to [^\n]*" line "${reduction}")
message(STATUS "pyco_script fuzzer crash: the mapped file held the trapping input, ${line}")
