# The coverage-guided targets' long-run modes end to end (plans/003 10 R21): run as
#   cmake -DBINARY=<pyco-script-spec-tests> -DWORK=<directory> -P pyco_script_fuzz_long_runs.cmake
#
# Two short runs of the block target on two seeds, each writing its corpus (--fuzz-corpus); their merge across the two
# (--fuzz-merge), which must read every entry of both, keep some of them, reach at least the counters either run's
# corpus reached, and write the kept; and a replay of what it kept (--fuzz-replay), every entry run and passing, and
# nothing else: with feedback off a replay keeps every input it runs, so its corpus's digest is the merge's. A long
# run's processes are joined so; this holds the joining to what each process wrote.

if(NOT BINARY OR NOT WORK)
    message(FATAL_ERROR "pyco_script_fuzz_long_runs.cmake needs -DBINARY and -DWORK")
endif()
file(REMOVE_RECURSE "${WORK}")
file(MAKE_DIRECTORY "${WORK}")
include("${CMAKE_CURRENT_LIST_DIR}/pyco_script_lldb.cmake")

function(pyco_script_run_spec result_variable)
    # Under lldb, as every run goes (AQ118), when -DDEBUGGER gives it.
    pyco_script_lldb_run(run TIMEOUT 300 COMMAND "${BINARY}" blocks_fuzzed_by_coverage --case-seconds=0 ${ARGN})
    set(output "${run_OUTPUT}")
    set(result "${run_RESULT}")
    if(NOT result EQUAL 0 OR NOT output MATCHES "1 cases, [0-9]+ checks, 0 failed")
        message(FATAL_ERROR "pyco_script fuzz long runs: `blocks_fuzzed_by_coverage ${ARGN}` failed (${result}):\n${output}")
    endif()
    set(${result_variable} "${output}" PARENT_SCOPE)
endfunction()

set(entries 0)
set(most 0)
foreach(seed 1 2)
    pyco_script_run_spec(output --iterations=2000 --seed=${seed} "--fuzz-corpus=${WORK}/${seed}.corpus")
    if(NOT output MATCHES "ended after 2000 inputs on seed ${seed}: corpus ([0-9]+) \\(merged from [0-9]+\\), digest [0-9a-f]+, counters reached ([0-9]+) of")
        message(FATAL_ERROR "pyco_script fuzz long runs: seed ${seed}'s run printed no end line:\n${output}")
    endif()
    math(EXPR entries "${entries} + ${CMAKE_MATCH_1}")
    if(CMAKE_MATCH_2 GREATER most)
        set(most ${CMAKE_MATCH_2})
    endif()
endforeach()

pyco_script_run_spec(output "--fuzz-merge=${WORK}/1.corpus,${WORK}/2.corpus" "--fuzz-corpus=${WORK}/merged.corpus")
if(NOT output MATCHES "the merge kept ([0-9]+) of ([0-9]+) entries, digest ([0-9a-f]+), counters reached ([0-9]+) of")
    message(FATAL_ERROR "pyco_script fuzz long runs: the merge printed no line:\n${output}")
endif()
set(kept ${CMAKE_MATCH_1})
set(read ${CMAKE_MATCH_2})
set(digest ${CMAKE_MATCH_3})
set(reached ${CMAKE_MATCH_4})
if(NOT read EQUAL entries OR kept EQUAL 0 OR kept GREATER entries OR reached LESS most)
    message(FATAL_ERROR "pyco_script fuzz long runs: the merge read ${read} entries of the runs' ${entries}, kept ${kept}, and reached ${reached} counters against a run's ${most}")
endif()

pyco_script_run_spec(output "--fuzz-replay=${WORK}/merged.corpus")
if(NOT output MATCHES "ended after ${kept} inputs on seed [0-9]+: corpus ${kept} \\(merged from ${kept}\\), digest ${digest}," OR NOT output MATCHES "replayed ${kept} entries of [^\n]*: each passed")
    message(FATAL_ERROR "pyco_script fuzz long runs: the replay did not run the ${kept} kept, digest ${digest}, and nothing else, each passing:\n${output}")
endif()
message(STATUS "pyco_script fuzz long runs: two runs' ${entries} entries merged to ${kept}, reaching at least the ${most} counters of either, and replayed")
