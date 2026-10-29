# Fresh seeds, each process its own (AQ48): run as
#   cmake -DBINARY=<pyco-script-runner-tests> -P pyco_script_fresh_seeds.cmake
#
# Four processes of the runner's seeded case, one after another within milliseconds, as a long fuzz starts its four at
# once: each prints the fresh seed it drew, and no two may be the same. A seed of the clock's second would be one seed
# four times.

if(NOT BINARY)
    message(FATAL_ERROR "pyco_script_fresh_seeds.cmake needs -DBINARY")
endif()
if(WIN32)
    set(no_input NUL)
else()
    set(no_input /dev/null)
endif()

set(seeds "")
foreach(run 1 2 3 4)
    execute_process(
        COMMAND "${BINARY}" --deliberate-seed
        INPUT_FILE "${no_input}"
        OUTPUT_VARIABLE output
        ERROR_VARIABLE output
        RESULT_VARIABLE result
        TIMEOUT 60)
    string(REGEX MATCH "uses seed ([0-9]+)" ignored "${output}")
    if(NOT result EQUAL 0 OR NOT CMAKE_MATCH_1)
        message(FATAL_ERROR "pyco_script fresh seeds: run ${run} printed no seed (${result}):\n${output}")
    endif()
    if(CMAKE_MATCH_1 IN_LIST seeds)
        message(FATAL_ERROR "pyco_script fresh seeds: run ${run} drew seed ${CMAKE_MATCH_1}, which an earlier run drew too: ${seeds}")
    endif()
    list(APPEND seeds "${CMAKE_MATCH_1}")
endforeach()
list(JOIN seeds ", " shown)
message(STATUS "pyco_script fresh seeds: four processes, four seeds: ${shown}")
