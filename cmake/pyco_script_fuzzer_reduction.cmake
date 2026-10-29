# The reducer keeps a failure's own signature (pyco-62's ruling at 10-3-2): run as
#   cmake -DBINARY=<pyco-script-fuzzer-tests> -DWORK=<a directory> -DDEBUGGER=<lldb> -P
#   pyco_script_fuzzer_reduction.cmake
#
# The planted two-way target fails on an input ending in 'Z', as "A" at 20 bytes or more and as "B" below. Its
# 100-byte input fails as "A". Reduced by any failure it would go to "Z" alone, which fails as "B", and the bug it
# pinned would be the wrong one; reduced as the reducer must, each candidate kept only while it fails as "A", it stops
# at 20 bytes, the reduced input's signature the input's. And in at most 42 candidates: since 10-3-2 a pass steps on by
# its run where a candidate keeps no failure, and the reduction is the same on every run, so more than the 42 it takes
# now is the stepping by a byte back, which took 83 here and some 4,000 on a 448-byte block.

if(NOT BINARY OR NOT WORK OR NOT DEBUGGER)
    message(FATAL_ERROR "pyco_script_fuzzer_reduction.cmake needs -DBINARY, -DWORK and -DDEBUGGER")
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
    COMMAND "${BINARY}" "--planted-two-ways=${mapped}"
    INPUT_FILE "${no_input}"
    OUTPUT_VARIABLE output
    ERROR_VARIABLE output
    RESULT_VARIABLE result
    TIMEOUT 60)
if(NOT result EQUAL 0)
    message(FATAL_ERROR "pyco_script fuzzer reduction: the planted input was not written:\n${output}")
endif()

execute_process(
    COMMAND "${BINARY}" "--reduce-two-ways=${mapped}" "--debugger=${DEBUGGER}"
    INPUT_FILE "${no_input}"
    OUTPUT_VARIABLE reduction
    ERROR_VARIABLE reduction
    RESULT_VARIABLE result
    TIMEOUT 600)
if(NOT result EQUAL 0 OR NOT reduction MATCHES "the input fails: reported: the planted two-way target: A\n")
    message(FATAL_ERROR "pyco_script fuzzer reduction: the planted input did not fail as A:\n${reduction}")
endif()
if(NOT reduction MATCHES "reduced to 20 bytes in [0-9]+ candidates: a*Z\n" OR NOT reduction MATCHES "the reduced input fails: reported: the planted two-way target: A\n")
    message(FATAL_ERROR "pyco_script fuzzer reduction: the input was not reduced to the 20 bytes that fail as it did:\n${reduction}")
endif()
string(REGEX MATCH "reduced to 20 bytes in ([0-9]+) candidates" ignored "${reduction}")
set(candidates "${CMAKE_MATCH_1}")
if(candidates GREATER 42)
    message(FATAL_ERROR "pyco_script fuzzer reduction: ${candidates} candidates, past the 42 a run-by-run pass takes:\n${reduction}")
endif()
string(REGEX MATCH "reduced to [^\n]*" line "${reduction}")
message(STATUS "pyco_script fuzzer reduction: the input failing as A ${line}, failing as A still")
