# The fuzzer's runs, a function of the seed and the binary alone (plans/003 10 R17): run as
#   cmake -DBINARY=<pyco-script-fuzzer-tests> -DSPEC=<pyco-script-spec-tests> [-DDEBUGGER=<lldb>] -P
#   pyco_script_fuzzer_seeded.cmake
#
# Each planted target's calibration over 32 seeds, run three times, each run a process of its own: the three must print
# the same, input for input. A value the run takes from where it was loaded, an address in the compare ring, say,
# differs between them. Two processes are not always loaded far enough apart to show it (10-3-1's probe of row FT1), so
# where a debugger is given every run is under it (AQ118), the first with address randomization off, as lldb has it, so
# its layout is the unrandomized one, and the others with it on, so theirs are random.
#
# Then the spec suite's two targets the same way, each on one seed, its seeds and then inputs past them, the end lines
# alike but for the slowest input's time: the corpus's sizes and its digest, which tells two corpora apart when their
# counts agree. The library's code a target reaches is instrumented and the planted targets' is not, so this is where
# a branch on an address in the library shows, as the tracking allocator's probe loops did (AQ50): at 10-3-1b's
# measure, with them instrumented, three processes were not all alike in 10 of 10 runs of each, blocks at 10,000
# inputs and sources at 1,200 (its 938 seeds first), and alike in 10 of 10 with them not.
#
# Each run's wall time is printed in a line of its own, so a question of where the entry's time goes needs no run
# (006-02-2d: the entry's growth from 466 s to 614 s, which its lines could not split).

if(NOT BINARY OR NOT SPEC)
    message(FATAL_ERROR "pyco_script_fuzzer_seeded.cmake needs -DBINARY and -DSPEC")
endif()
include("${CMAKE_CURRENT_LIST_DIR}/pyco_script_lldb.cmake")

foreach(target planted keyword)
    set(outputs "")
    foreach(run 1 2 3)
        set(randomized "")
        if(run GREATER 1)
            set(randomized RANDOMIZED)
        endif()
        string(TIMESTAMP started "%s")
        pyco_script_lldb_run(seeded TIMEOUT 300 ${randomized} COMMAND "${BINARY}" "--calibrate-${target}=32")
        string(TIMESTAMP ended "%s")
        math(EXPR elapsed "${ended} - ${started}")
        message(STATUS "pyco_script fuzzer seeded: the ${target} calibration's run ${run} took ${elapsed} s")
        set(output "${seeded_OUTPUT}")
        set(result "${seeded_RESULT}")
        # The calibration's own lines alone: the debugger adds its own (its carriage returns already removed).
        string(REGEX MATCHALL "pyco-script-fuzzer-tests: calibration[^\n]*" lines "${output}")
        list(LENGTH lines count)
        if(NOT result EQUAL 0 OR NOT count EQUAL 33)
            message(FATAL_ERROR "pyco_script fuzzer seeded: run ${run} of the ${target} calibration failed (${result}, ${count} lines):\n${output}")
        endif()
        list(JOIN lines "\n" joined)
        list(APPEND outputs "${joined}")
    endforeach()
    list(GET outputs 0 first)
    foreach(index 1 2)
        list(GET outputs ${index} other)
        if(NOT first STREQUAL other)
            math(EXPR shown "${index} + 1")
            message(FATAL_ERROR "pyco_script fuzzer seeded: runs 1 and ${shown} of the ${target} calibration differ:\n${first}\n---\n${other}")
        endif()
    endforeach()
    string(REGEX MATCH "calibration of [^\n]*" line "${first}")
    message(STATUS "pyco_script fuzzer seeded: three processes alike, ${line}")
endforeach()

foreach(target "blocks_fuzzed_by_coverage;10000" "sources_fuzzed_by_coverage;1200")
    list(GET target 0 case)
    list(GET target 1 inputs)
    set(outputs "")
    foreach(run 1 2 3)
        set(arguments "${case}" "--iterations=${inputs}" "--case-seconds=0" "--seed=4242")
        set(randomized "")
        if(run GREATER 1)
            set(randomized RANDOMIZED)
        endif()
        string(TIMESTAMP started "%s")
        pyco_script_lldb_run(seeded TIMEOUT 600 ${randomized} COMMAND "${SPEC}" ${arguments})
        string(TIMESTAMP ended "%s")
        math(EXPR elapsed "${ended} - ${started}")
        message(STATUS "pyco_script fuzzer seeded: ${case}'s run ${run} took ${elapsed} s")
        set(output "${seeded_OUTPUT}")
        set(result "${seeded_RESULT}")
        string(REGEX MATCH "pyco-script-fuzzer: [^\n]* ended after [^\n]*" line "${output}")
        if(NOT result EQUAL 0 OR NOT line OR NOT output MATCHES "1 cases, [0-9]+ checks, 0 failed")
            message(FATAL_ERROR "pyco_script fuzzer seeded: run ${run} of ${case} failed (${result}):\n${output}")
        endif()
        string(REGEX REPLACE ", the slowest input [0-9.]+ ms \\([0-9.]+ ms of processor time\\)" "" line "${line}")
        list(APPEND outputs "${line}")
    endforeach()
    list(GET outputs 0 first)
    foreach(index 1 2)
        list(GET outputs ${index} other)
        if(NOT first STREQUAL other)
            math(EXPR shown "${index} + 1")
            message(FATAL_ERROR "pyco_script fuzzer seeded: runs 1 and ${shown} of ${case} differ:\n${first}\n---\n${other}")
        endif()
    endforeach()
    message(STATUS "pyco_script fuzzer seeded: three processes alike, ${first}")
endforeach()
