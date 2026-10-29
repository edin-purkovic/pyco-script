# The name check: run as
#   cmake -DROOT=<the source tree> -DFILES=<a file listing the files to check, each from ROOT, one a line>
#         -P pyco_script_name_check.cmake
# or, to check a tree as the build would, without FILES: the list is then pyco_script_column_files.cmake's, the same
# definition the build's check and the column check read.
#
# The library is Pyco Script's, and its names were Pyco's (plans/004 R1, R5): Pyco Engine holds a namespace of that
# name and macros of that prefix, so a library embedded in it under them fails to compile at best, and at worst links
# two functions under one name. Every file the build compiles, the library's, the tests' and the benchmarks', and every
# CMake file, is refused each old name: a namespace of the old name, the old namespace's qualifier, a macro of the old
# prefix not followed by `SCRIPT_`, and an include of the old public or configuration header. The patterns write each
# old name with one letter in brackets, so this file holds none of them itself. Every line refused is named by its file
# and line, so an old name breaks the build where it is written. The built library has a check of its own, in
# pyco_script_dependency_check.cmake, for a name no line spells out.

if(NOT ROOT)
    message(FATAL_ERROR "pyco_script_name_check.cmake needs -DROOT=<the source tree>, and -DFILES=<the files to check> or none")
endif()

if(FILES)
    file(STRINGS "${FILES}" paths)
else()
    include("${CMAKE_CURRENT_LIST_DIR}/pyco_script_column_files.cmake")
    pyco_script_column_files("${ROOT}" paths)
endif()

# Each pattern is matched against a line with a space put before it, so a name at a line's start has a character
# before it too. A namespace or a macro is read whole, then refused unless it is the new one.
set(namespace_pattern "namespace[ \t]+pyc[o][A-Za-z0-9_]*")
set(qualifier_pattern "[^A-Za-z0-9_]pyc[o]::")
set(macro_pattern "[^A-Za-z0-9_]PYC[O]_[A-Za-z0-9_]*")
set(include_pattern "#[ \t]*include[ \t]*[<\"]([^>\"]*/)?pyc[o](_config)?\\.h[>\"]")
set(report "")
set(count 0)
foreach(path IN LISTS paths)
    file(READ "${ROOT}/${path}" text)
    # One list element a line, as the column check reads them: the characters CMake's lists treat specially swapped
    # first for others of one byte, so no line is split or joined.
    string(REPLACE ";" "," text "${text}")
    string(REPLACE "[" "(" text "${text}")
    string(REPLACE "]" ")" text "${text}")
    string(REPLACE "\\" "/" text "${text}")
    string(REPLACE "\n" ";" lines "${text}")
    set(number 0)
    foreach(line IN LISTS lines)
        math(EXPR number "${number} + 1")
        set(padded " ${line}")
        set(found "")
        string(REGEX MATCHALL "${namespace_pattern}" namespaces "${padded}")
        foreach(name IN LISTS namespaces)
            if(NOT name MATCHES "^namespace[ \t]+pyc[o]_script$")
                list(APPEND found "${name}")
            endif()
        endforeach()
        if(padded MATCHES "${qualifier_pattern}")
            string(STRIP "${CMAKE_MATCH_0}" qualifier)
            list(APPEND found "${qualifier}")
        endif()
        string(REGEX MATCHALL "${macro_pattern}" macros "${padded}")
        foreach(name IN LISTS macros)
            string(SUBSTRING "${name}" 1 -1 name)
            if(NOT name MATCHES "^PYC[O]_SCRIPT_")
                list(APPEND found "${name}")
            endif()
        endforeach()
        if(padded MATCHES "${include_pattern}")
            list(APPEND found "${CMAKE_MATCH_0}")
        endif()
        if(found)
            list(JOIN found ", " names)
            string(APPEND report "\n  ${path}:${number}: ${names}")
            math(EXPR count "${count} + 1")
        endif()
    endforeach()
endforeach()

if(count GREATER 0)
    message(FATAL_ERROR "pyco_script name check: ${count} line(s) holding an old name (cmake/pyco_script_name_check.cmake):${report}")
endif()
