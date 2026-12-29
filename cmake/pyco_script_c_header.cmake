# The C header by itself (tests/c/CMakeLists.txt, plans/007-boundary 08):
#
#   cmake -DC_COMPILER=<cc> -DCXX_COMPILER=<c++> -DMSVC=<0|1> -DROOT=<the source tree> -DSCRATCH=<a directory>
#         -P pyco_script_c_header.cmake
#
# A file that includes nothing before pyco-script/pyco_script_c.h, and uses its one macro and a struct made of zeros,
# compiled in each version of C and of C++ that the header is for, with every warning an error; and one that gives the
# macro a pointer, which must not compile.

if(NOT C_COMPILER OR NOT CXX_COMPILER OR NOT ROOT OR NOT SCRATCH)
    message(FATAL_ERROR "pyco_script_c_header.cmake needs -DC_COMPILER, -DCXX_COMPILER, -DROOT and -DSCRATCH")
endif()
set(use "#include <pyco-script/pyco_script_c.h>\nstatic pyco_script_text_t root = PYCO_SCRIPT_TEXT(\"main.pyco\");\nuint32_t header_alone(void);\n")
set(c_use "${use}uint32_t header_alone(void)\n{\n    const pyco_script_call_options_t options = {0};\n    return root.length + (uint32_t)options.step_budget;\n}\n")
string(REPLACE "{0}" "{}" cxx_use "${c_use}")
string(REPLACE "(uint32_t)options.step_budget" "static_cast<uint32_t>(options.step_budget)" cxx_use "${cxx_use}")
string(REPLACE "PYCO_SCRIPT_TEXT(\"main.pyco\")" "PYCO_SCRIPT_TEXT(name)" wrong_use "${c_use}")
string(REPLACE "static pyco" "extern const char *const name;\nstatic pyco" wrong_use "${wrong_use}")
file(WRITE "${SCRATCH}/header_alone.c" "${c_use}")
file(WRITE "${SCRATCH}/header_alone.cpp" "${cxx_use}")
file(WRITE "${SCRATCH}/header_wrong.c" "${wrong_use}")

function(compile compiler file result said)
    if(MSVC)
        execute_process(COMMAND "${compiler}" /nologo /Zs /W4 /WX ${ARGN} "/I${ROOT}" "${SCRATCH}/${file}" RESULT_VARIABLE ended OUTPUT_VARIABLE output ERROR_VARIABLE output)
    else()
        execute_process(COMMAND "${compiler}" -fsyntax-only -pedantic -Wall -Wextra -Werror ${ARGN} "-I${ROOT}" "${SCRATCH}/${file}" RESULT_VARIABLE ended OUTPUT_VARIABLE output ERROR_VARIABLE output)
    endif()
    set(${result} "${ended}" PARENT_SCOPE)
    set(${said} "${output}" PARENT_SCOPE)
endfunction()

if(MSVC)
    set(c_versions /std:c11 /std:c17)
    set(cxx_versions /std:c++14 /std:c++20)
else()
    set(c_versions -std=c99 -std=c11 -std=c17)
    set(cxx_versions -std=c++11 -std=c++20)
endif()
foreach(version IN LISTS c_versions)
    compile("${C_COMPILER}" header_alone.c ended output ${version})
    if(NOT ended STREQUAL "0")
        message(FATAL_ERROR "pyco_script_c.h alone doesn't compile as C with ${version}:\n${output}")
    endif()
endforeach()
foreach(version IN LISTS cxx_versions)
    compile("${CXX_COMPILER}" header_alone.cpp ended output ${version})
    if(NOT ended STREQUAL "0")
        message(FATAL_ERROR "pyco_script_c.h alone doesn't compile as C++ with ${version}:\n${output}")
    endif()
endforeach()
list(GET c_versions 0 version)
compile("${C_COMPILER}" header_wrong.c ended output ${version})
if(ended STREQUAL "0")
    message(FATAL_ERROR "PYCO_SCRIPT_TEXT takes a pointer, whose size it would give for a text's length")
endif()
message(STATUS "pyco_script_c.h compiles alone in every version it is for")
