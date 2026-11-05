# ctest's launcher for an entry that runs a target of ours (CMAKE_TEST_LAUNCHER, tests/CMakeLists.txt; AQ118): the
# program under lldb, as every run of a test binary goes (pyco_script_lldb.cmake), ending as the program ended. ctest
# runs it as
#
#   cmake -DDEBUGGER=<lldb> -DSECONDS=<limit> -P pyco_script_test_launcher.cmake -- <program> [<argument>...]
#
# Its output is the program's, with lldb's lines. Its exit status is the program's own; 134 when anything stopped it,
# as an abort's would be; 124 when it passed SECONDS, as `timeout`'s is. SECONDS is under ctest's own limit, so the
# launcher, not ctest, ends a run that hangs, and kills what it leaves.

include("${CMAKE_CURRENT_LIST_DIR}/pyco_script_lldb.cmake")

if(NOT SECONDS)
    message(FATAL_ERROR "pyco_script_test_launcher.cmake needs -DSECONDS=<limit>")
endif()
set(command "")
set(after_marker FALSE)
math(EXPR last "${CMAKE_ARGC} - 1")
foreach(index RANGE ${last})
    if(after_marker)
        list(APPEND command "${CMAKE_ARGV${index}}")
    elseif(CMAKE_ARGV${index} STREQUAL "--")
        set(after_marker TRUE)
    endif()
endforeach()
if(NOT command)
    message(FATAL_ERROR "pyco_script_test_launcher.cmake needs `-- <program> [<argument>...]`")
endif()

pyco_script_lldb_run(run TIMEOUT ${SECONDS} COMMAND ${command})
message(NOTICE "${run_OUTPUT}")
if(run_KILLED GREATER 0)
    message(NOTICE "pyco_script test launcher: killed ${run_KILLED} process(es) the run left")
endif()
if(run_RESULT STREQUAL "stopped")
    cmake_language(EXIT 134)
elseif(run_RESULT MATCHES "^[0-9]+$" AND run_RESULT LESS 256)
    cmake_language(EXIT ${run_RESULT})
elseif(run_RESULT MATCHES "^-?[0-9]+$")
    cmake_language(EXIT 1)
else()
    message(NOTICE "pyco_script test launcher: ${run_RESULT}")
    cmake_language(EXIT 124)
endif()
