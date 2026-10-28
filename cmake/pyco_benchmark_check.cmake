# The benchmark runner's check: run as
#   cmake -DNM=<nm> -DMODULES=<the library's modules, ;-separated> -DOBJECTS=<the runner's objects, ;-separated>
#         -P pyco_benchmark_check.cmake
#
# The runner is a host of pyco/pyco.h alone (plans/003 11 R1), so what it measures is what an embedder gets. pyco.h's
# names are in namespace `pyco` itself; every module's are in its own, `pyco::core`, `pyco::vm` and the rest. So no
# symbol of the runner's own objects, needed or defined, names a module's namespace: a call of an internal function is
# a needed one, and an internal header's inline function or template, compiled into the runner, a defined one. The
# test framework's objects are not the runner's and are not read: the framework includes the library's headers, as
# every suite does.

if(NOT NM OR NOT MODULES OR NOT OBJECTS)
    message(FATAL_ERROR "pyco_benchmark_check.cmake needs -DNM=<nm>, -DMODULES=<modules> and -DOBJECTS=<objects>")
endif()

# The Itanium ABI writes a namespace as its length and its name, so `pyco::vm` is `4pyco2vm` inside a mangled name,
# whether the symbol is in the namespace or names one of its types in a template's arguments.
set(patterns "")
foreach(module IN LISTS MODULES)
    string(LENGTH "${module}" length)
    list(APPEND patterns "4pyco${length}${module}")
endforeach()
list(JOIN patterns "|" pattern)

set(report "")
set(count 0)
foreach(object IN LISTS OBJECTS)
    execute_process(
        COMMAND "${NM}" "${object}"
        OUTPUT_VARIABLE listing
        ERROR_VARIABLE errors
        RESULT_VARIABLE result)
    if(NOT result EQUAL 0)
        message(FATAL_ERROR "pyco benchmark check: `${NM} ${object}` failed (${result}): ${errors}")
    endif()
    string(REPLACE "\n" ";" lines "${listing}")
    foreach(line IN LISTS lines)
        if(line MATCHES "(${pattern})")
            get_filename_component(name "${object}" NAME)
            string(STRIP "${line}" line)
            string(APPEND report "\n  ${name}: ${line}")
            math(EXPR count "${count} + 1")
        endif()
    endforeach()
endforeach()

if(count GREATER 0)
    message(FATAL_ERROR "pyco benchmark check: the runner uses ${count} name(s) of the library's modules, where it may use pyco.h's alone:${report}")
endif()
