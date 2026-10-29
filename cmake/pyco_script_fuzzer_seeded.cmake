# The fuzzer's runs, a function of the seed and the binary alone (plans/003 10 R17): run as
#   cmake -DBINARY=<pyco-script-fuzzer-tests> -DSPEC=<pyco-script-spec-tests> [-DDEBUGGER=<lldb>] -P
#   pyco_script_fuzzer_seeded.cmake
#
# Each planted target's calibration over 32 seeds, run three times, each run a process of its own: the three must print
# the same, input for input. A value the run takes from where it was loaded, an address in the compare ring, say,
# differs between them. Two processes are not always loaded far enough apart to show it (10-3-1's probe of row FT1), so
# where a debugger is given one run is under it, which turns address randomization off: that run's layout is the
# unrandomized one, and the others' are random.
#
# Then the spec suite's two targets the same way, each on one seed, its seeds and then inputs past them, the end lines
# alike but for the slowest input's time: the corpus's sizes and its digest, which tells two corpora apart when their
# counts agree. The library's code a target reaches is instrumented and the planted targets' is not, so this is where
# a branch on an address in the library shows, as the tracking allocator's probe loops did (AQ50): at 10-3-1b's
# measure, with them instrumented, three processes were not all alike in 10 of 10 runs of each, blocks at 10,000
# inputs and sources at 1,200 (its 938 seeds first), and alike in 10 of 10 with them not.

if(NOT BINARY OR NOT SPEC)
    message(FATAL_ERROR "pyco_script_fuzzer_seeded.cmake needs -DBINARY and -DSPEC")
endif()
if(WIN32)
    set(no_input NUL)
else()
    set(no_input /dev/null)
endif()

foreach(target planted keyword)
    set(outputs "")
    foreach(run 1 2 3)
        if(run EQUAL 1 AND DEBUGGER)
            set(command "${DEBUGGER}" --batch -o "process launch -X false" -k quit -- "${BINARY}" "--calibrate-${target}=32")
        else()
            set(command "${BINARY}" "--calibrate-${target}=32")
        endif()
        execute_process(
            COMMAND ${command}
            INPUT_FILE "${no_input}"
            OUTPUT_VARIABLE output
            ERROR_VARIABLE output
            RESULT_VARIABLE result
            TIMEOUT 300)
        # The calibration's own lines alone: the debugger adds its own and ends lines with a carriage return too.
        string(REPLACE "\r" "" output "${output}")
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
        if(run EQUAL 1 AND DEBUGGER)
            set(command "${DEBUGGER}" --batch -o "process launch -X false" -k quit -- "${SPEC}" ${arguments})
        else()
            set(command "${SPEC}" ${arguments})
        endif()
        execute_process(
            COMMAND ${command}
            INPUT_FILE "${no_input}"
            OUTPUT_VARIABLE output
            ERROR_VARIABLE output
            RESULT_VARIABLE result
            TIMEOUT 600)
        string(REPLACE "\r" "" output "${output}")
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
