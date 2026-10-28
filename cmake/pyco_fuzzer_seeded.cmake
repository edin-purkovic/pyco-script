# The fuzzer's runs, a function of the seed and the binary alone (plans/003 10 R17): run as
#   cmake -DBINARY=<pyco-fuzzer-tests> [-DDEBUGGER=<lldb>] -P pyco_fuzzer_seeded.cmake
#
# Each planted target's calibration over 32 seeds, run three times, each run a process of its own: the three must print
# the same, input for input. A value the run takes from where it was loaded, an address in the compare ring, say,
# differs between them. Two processes are not always loaded far enough apart to show it (10-3-1's probe of row FT1), so
# where a debugger is given one run is under it, which turns address randomization off: that run's layout is the
# unrandomized one, and the others' are random.

if(NOT BINARY)
    message(FATAL_ERROR "pyco_fuzzer_seeded.cmake needs -DBINARY")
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
        string(REGEX MATCHALL "pyco-fuzzer-tests: calibration[^\n]*" lines "${output}")
        list(LENGTH lines count)
        if(NOT result EQUAL 0 OR NOT count EQUAL 33)
            message(FATAL_ERROR "pyco fuzzer seeded: run ${run} of the ${target} calibration failed (${result}, ${count} lines):\n${output}")
        endif()
        list(JOIN lines "\n" joined)
        list(APPEND outputs "${joined}")
    endforeach()
    list(GET outputs 0 first)
    foreach(index 1 2)
        list(GET outputs ${index} other)
        if(NOT first STREQUAL other)
            math(EXPR shown "${index} + 1")
            message(FATAL_ERROR "pyco fuzzer seeded: runs 1 and ${shown} of the ${target} calibration differ:\n${first}\n---\n${other}")
        endif()
    endforeach()
    string(REGEX MATCH "calibration of [^\n]*" line "${first}")
    message(STATUS "pyco fuzzer seeded: three processes alike, ${line}")
endforeach()
