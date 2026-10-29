# The benchmark runner's check: run as
#   cmake -DNM=<nm> -DMODULES=<the library's modules, ;-separated> -DOBJECTS=<the runner's objects, ;-separated>
#         -P pyco_script_benchmark_check.cmake
#
# The runner is a host of pyco-script/pyco_script.h alone (plans/003 11 R1), so what it measures is what an embedder
# gets. pyco_script.h's names are in namespace `pyco_script` itself; every module's are in its own, `pyco_script::core`,
# `pyco_script::vm` and the rest. So no symbol of the runner's own objects, needed or defined, names a module's
# namespace anywhere in it: a call of an internal function is a needed one, an internal header's inline function or
# template compiled into the runner a defined one, and a module's type in a framework template's arguments either. The
# test framework's objects are not the runner's and are not read: the framework includes the library's headers, as every
# suite does.

if(NOT NM OR NOT MODULES OR NOT OBJECTS)
    message(FATAL_ERROR "pyco_script_benchmark_check.cmake needs -DNM=<nm>, -DMODULES=<modules> and -DOBJECTS=<objects>")
endif()

# Read demangled (`nm -C`), so a module's name is found however the Itanium ABI wrote it: a second `pyco_script` in one
# symbol is a substitution, so `pyco_script::test::probe<pyco_script::vm::context_t>` mangles with no `11pyco_script2vm`
# in it, and a runner that reached a module through a framework function or template passed a search of mangled names
# (AQ43, the auditor's probe at 11-1). A demangled name writes every namespace out, `pyco_script::vm::` among them.
set(patterns "")
foreach(module IN LISTS MODULES)
    list(APPEND patterns "pyco_script::${module}::")
endforeach()
list(JOIN patterns "|" pattern)

set(report "")
set(count 0)
foreach(object IN LISTS OBJECTS)
    execute_process(
        COMMAND "${NM}" -C "${object}"
        OUTPUT_VARIABLE listing
        ERROR_VARIABLE errors
        RESULT_VARIABLE result)
    if(NOT result EQUAL 0)
        message(FATAL_ERROR "pyco_script benchmark check: `${NM} ${object}` failed (${result}): ${errors}")
    endif()
    # One list element a line: a demangled name's brackets (`[abi:...]`) would keep CMake from splitting at `;`.
    string(REPLACE "[" "(" listing "${listing}")
    string(REPLACE "]" ")" listing "${listing}")
    string(REPLACE ";" "," listing "${listing}")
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
    message(FATAL_ERROR "pyco_script benchmark check: the runner uses ${count} name(s) of the library's modules, where it may use pyco_script.h's alone:${report}")
endif()
