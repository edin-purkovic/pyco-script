# Fresh seeds, each process its own (AQ48): run as
#   cmake -DBINARY=<pyco-script-runner-tests> -P pyco_script_fresh_seeds.cmake
#
# Four processes of the runner's seeded case, one after another within milliseconds, as a long fuzz starts its four at
# once: each prints the fresh seed it drew, and no two may be the same. A seed of the clock's second would be one seed
# four times.

if(NOT BINARY)
    message(FATAL_ERROR "pyco_script_fresh_seeds.cmake needs -DBINARY")
endif()
include("${CMAKE_CURRENT_LIST_DIR}/pyco_script_lldb.cmake")

set(seeds "")
foreach(run 1 2 3 4)
    # Under lldb, as every run goes (AQ118); its seed is drawn from the system's entropy all the same.
    pyco_script_lldb_run(run TIMEOUT 60 COMMAND "${BINARY}" --deliberate-seed)
    set(output "${run_OUTPUT}")
    set(result "${run_RESULT}")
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
