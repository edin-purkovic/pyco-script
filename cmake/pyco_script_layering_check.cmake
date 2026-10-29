# The layering check (plans/003 V1, 01 R9): each module of libpyco_script.a builds only on the modules below it. Run as
#
#   cmake -DNM=<nm> -DMODULES=<core;source;...> -DOBJECTS_<module>=<its object files> -P
#   pyco_script_layering_check.cmake
#
# MODULES lists the modules bottom up, each with its namespace `pyco_script::<module>`. For every object of a module,
# `nm -u` lists the symbols it needs from elsewhere, and each one in Pyco Script's namespaces must be its own module's
# or a lower one's. Names are read from their Itanium mangling, so no demangler is needed:
#
#   _ZN11pyco_script11diagnostics6reportE...   pyco_script::diagnostics::report, of the module diagnostics
#   _ZN11pyco_script14_assert_failedE...       pyco_script::_assert_failed, directly in pyco: the core's
#
# A name directly in `pyco_script`, the public API and the assert, is the core's, which every module may use. A
# namespace that is not a module's is refused too, so a new module is listed before anything may use it. Symbols outside
# Pyco Script are the dependency check's (pyco_script_dependency_check.cmake).

if(NOT NM OR NOT MODULES)
    message(FATAL_ERROR "pyco_script_layering_check.cmake needs -DNM=<nm> and -DMODULES=<modules, bottom up>")
endif()

set(rank 0)
foreach(module IN LISTS MODULES)
    set(RANK_${module} ${rank})
    math(EXPR rank "${rank} + 1")
endforeach()

set(report "")
foreach(module IN LISTS MODULES)
    foreach(object IN LISTS OBJECTS_${module})
        execute_process(
            COMMAND "${NM}" -u "${object}"
            OUTPUT_VARIABLE symbols
            ERROR_VARIABLE errors
            RESULT_VARIABLE result)
        if(NOT result EQUAL 0)
            message(FATAL_ERROR "pyco_script layering check: `${NM} -u ${object}` failed (${result}): ${errors}")
        endif()
        string(REPLACE "\n" ";" symbols "${symbols}")
        foreach(symbol IN LISTS symbols)
            # `_ZN`, an optional `K`, then `11pyco_script` and the next name's length.
            if(NOT symbol MATCHES "_ZNK?11pyco_script([0-9]+)")
                continue()
            endif()
            set(length "${CMAKE_MATCH_1}")
            string(FIND "${symbol}" "${CMAKE_MATCH_0}" start)
            string(LENGTH "${CMAKE_MATCH_0}" prefix_length)
            math(EXPR name_start "${start} + ${prefix_length}")
            string(SUBSTRING "${symbol}" ${name_start} ${length} name)
            math(EXPR after "${name_start} + ${length}")
            string(SUBSTRING "${symbol}" ${after} 1 next)
            # Another length after the name means the name was a namespace; anything else means a name of `pyco_script`.
            if(NOT next MATCHES "^[0-9]$")
                set(name core)
            endif()
            if(NOT DEFINED RANK_${name})
                string(APPEND report "  ${object} (${module}) uses pyco_script::${name}, which is no module: ${symbol}\n")
            elseif(RANK_${name} GREATER RANK_${module})
                string(APPEND report "  ${object} (${module}) uses the higher module ${name}: ${symbol}\n")
            endif()
        endforeach()
    endforeach()
endforeach()

if(report)
    message(FATAL_ERROR "pyco_script layering check: a module uses one that is not below it (plans/003 V1):\n${report}")
endif()
message(STATUS "pyco_script layering check: every module uses only itself and the modules below it")
