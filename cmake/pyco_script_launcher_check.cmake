# The test launcher's self-test (AQ118, tests/CMakeLists.txt), the `pyco-script-launcher-ends-as-its-program-did` entry:
#
#   cmake -DLAUNCHER=<pyco_script_test_launcher.cmake> -DDEBUGGER=<lldb> -DRUNNER=<pyco-script-runner-tests>
#         -DCORE=<pyco-script-core-tests> [-DASSERTS=ON] -P pyco_script_launcher_check.cmake
#
# The launcher, run as ctest runs it, ends as its program ended: 0 for a run that passes, 1 for one whose case fails,
# and, where asserts are compiled in, 134 for one that traps, with lldb's backtrace in its output; and 1 for a program
# that is not there. No copy is left beside the programs afterwards, nor the directory of one (AQ598), and no process.

foreach(name IN ITEMS LAUNCHER DEBUGGER RUNNER CORE)
    if(NOT ${name})
        message(FATAL_ERROR "pyco_script_launcher_check.cmake needs -D${name}")
    endif()
endforeach()

set(runs "passes;0;${RUNNER};--list" "fails;1;${RUNNER};--deliberate-failure" "has no program;1;${RUNNER}-missing;--list")
if(ASSERTS)
    list(APPEND runs "traps;134;${CORE};--deliberate-assert")
endif()
set(failures "")
list(LENGTH runs count)
math(EXPR last "${count} - 1")
foreach(index RANGE 0 ${last} 4)
    math(EXPR at_status "${index} + 1")
    math(EXPR at_program "${index} + 2")
    math(EXPR at_argument "${index} + 3")
    list(GET runs ${index} what)
    list(GET runs ${at_status} expected)
    list(GET runs ${at_program} program)
    list(GET runs ${at_argument} argument)
    execute_process(COMMAND "${CMAKE_COMMAND}" "-DDEBUGGER=${DEBUGGER}" -DSECONDS=60 -P "${LAUNCHER}" -- "${program}" "${argument}" INPUT_FILE /dev/null
                    OUTPUT_VARIABLE output ERROR_VARIABLE output RESULT_VARIABLE result TIMEOUT 120)
    if(NOT result STREQUAL expected)
        list(APPEND failures "the run that ${what} ended the launcher with ${result}, not ${expected}:\n${output}")
    elseif(what STREQUAL "traps" AND NOT output MATCHES "stop reason = ")
        list(APPEND failures "the run that traps printed no stop:\n${output}")
    endif()
    get_filename_component(directory "${program}" DIRECTORY)
    file(GLOB left "${directory}/lldb-runs/*")
    if(left)
        list(APPEND failures "the run that ${what} left ${left}")
    endif()
    execute_process(COMMAND pgrep -f "^${directory}/lldb-runs/" OUTPUT_VARIABLE running RESULT_VARIABLE none_running)
    if(none_running EQUAL 0)
        list(APPEND failures "the run that ${what} left processes ${running}")
    endif()
endforeach()
if(failures)
    list(JOIN failures "\n" report)
    message(FATAL_ERROR "pyco_script launcher check:\n${report}")
endif()
math(EXPR checked "${count} / 4")
message(STATUS "pyco_script launcher check: ${checked} runs, each ending the launcher as its program ended, nothing left")
