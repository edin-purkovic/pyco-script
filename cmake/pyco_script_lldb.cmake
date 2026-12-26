# One run of a program of ours for a ctest entry's script (AQ118: every run of a test binary goes under lldb, so a trap
# or a crash stops in the debugger and writes no crash report):
#
#   include(pyco_script_lldb.cmake)
#   pyco_script_lldb_run(<prefix> TIMEOUT <seconds> [RANDOMIZED] [STDOUT <file>] [ENVIRONMENT <name>=<value>...]
#                        COMMAND <program> [<argument>...])
#
# With DEBUGGER set (the script's -DDEBUGGER=<lldb>) the program runs as `lldb --batch -o run -k "bt 6" -k "process
# kill" -k quit`, with no stdin and the time limit: after a stop the program is ended first, and has ended before lldb
# and its server do, so a trap isn't left to the system's crash reporter. It runs from a copy of its own beside it, so
# the processes a run leaves (lldb's debugserver starts the program in a process group of its own, which the time
# limit's kill does not reach) are killed afterwards by that copy's path, which no other run shares (CLAUDE.md). lldb
# turns address randomization off, and RANDOMIZED turns it back on, for a run that must be loaded as a plain one is.
# STDOUT sends the program's standard output alone to a file, which lldb's own lines never reach, for a run whose
# output is compared byte for byte. ENVIRONMENT sets variables for the run, which the program inherits through lldb.
# Without DEBUGGER the program runs as it is, for a platform without lldb.
#
# It sets, in the caller's scope:
#   <prefix>_OUTPUT  stdout and stderr together, with lldb's carriage returns removed (with STDOUT, stderr and lldb's
#                    lines alone);
#   <prefix>_RESULT  the program's exit status as lldb printed it, `stopped` when anything stopped it (a trap, a crash,
#                    a signal), or execute_process's own result when lldb printed neither (its time limit, say);
#   <prefix>_KILLED  how many processes of the copy were left and killed, 0 for none.

function(pyco_script_lldb_run prefix)
    cmake_parse_arguments(PARSE_ARGV 1 run "RANDOMIZED" "TIMEOUT;STDOUT" "COMMAND;ENVIRONMENT")
    if(NOT run_TIMEOUT OR NOT run_COMMAND)
        message(FATAL_ERROR "pyco_script_lldb_run needs TIMEOUT and COMMAND")
    endif()
    list(POP_FRONT run_COMMAND program)
    if(WIN32)
        set(no_input NUL)
    else()
        set(no_input /dev/null)
    endif()
    set(killed 0)
    set(environment "")
    if(run_ENVIRONMENT)
        set(environment "${CMAKE_COMMAND}" -E env ${run_ENVIRONMENT})
    endif()
    if(NOT DEBUGGER)
        if(run_STDOUT)
            execute_process(COMMAND ${environment} "${program}" ${run_COMMAND} INPUT_FILE "${no_input}" OUTPUT_FILE "${run_STDOUT}" ERROR_VARIABLE output
                            RESULT_VARIABLE result TIMEOUT ${run_TIMEOUT})
        else()
            execute_process(COMMAND ${environment} "${program}" ${run_COMMAND} INPUT_FILE "${no_input}" OUTPUT_VARIABLE output ERROR_VARIABLE output
                            RESULT_VARIABLE result TIMEOUT ${run_TIMEOUT})
        endif()
    else()
        # The copy's directory is named by the time to the microsecond and a random token, so two runs never share it.
        get_filename_component(directory "${program}" DIRECTORY)
        get_filename_component(name "${program}" NAME)
        string(TIMESTAMP now "%s%f")
        string(RANDOM LENGTH 8 ALPHABET 0123456789abcdef token)
        set(own "${directory}/lldb-runs/${name}-${now}-${token}")
        file(MAKE_DIRECTORY "${own}")
        file(COPY_FILE "${program}" "${own}/${name}" RESULT copied)
        if(NOT copied STREQUAL "0")
            file(REMOVE_RECURSE "${own}") # else every later check of what a run left finds it (AQ598)
            message(FATAL_ERROR "pyco_script_lldb_run: ${program} could not be copied: ${copied}")
        endif()
        set(copy "${own}/${name}")
        set(settings "")
        if(run_RANDOMIZED)
            set(settings -o "settings set target.disable-aslr false")
        endif()
        set(launch run)
        if(run_STDOUT)
            set(launch "process launch -o '${run_STDOUT}'") # lldb refuses `-X` beside `-o`
        endif()
        execute_process(COMMAND ${environment} "${DEBUGGER}" --batch ${settings} -o "${launch}" -k "bt 6" -k "process kill" -k quit -- "${copy}" ${run_COMMAND} INPUT_FILE "${no_input}"
                        OUTPUT_VARIABLE output ERROR_VARIABLE output RESULT_VARIABLE lldb_result TIMEOUT ${run_TIMEOUT})
        execute_process(COMMAND pgrep -f "^${copy}" OUTPUT_VARIABLE left RESULT_VARIABLE none_left)
        if(none_left EQUAL 0)
            string(REGEX MATCHALL "[0-9]+" pids "${left}")
            list(LENGTH pids killed)
            execute_process(COMMAND pkill -9 -f "^${copy}")
        endif()
        file(REMOVE_RECURSE "${own}")
        string(REPLACE "\r" "" output "${output}")
        if(output MATCHES "stop reason = ")
            set(result stopped)
        elseif(output MATCHES "exited with status = (-?[0-9]+)")
            set(result "${CMAKE_MATCH_1}")
        else()
            set(result "${lldb_result}")
        endif()
    endif()
    set(${prefix}_OUTPUT "${output}" PARENT_SCOPE)
    set(${prefix}_RESULT "${result}" PARENT_SCOPE)
    set(${prefix}_KILLED "${killed}" PARENT_SCOPE)
endfunction()
