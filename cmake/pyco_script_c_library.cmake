# cmake/pyco_script_c_library.cmake: pyco_script_c, a shared library of Pyco Script's C functions alone
# (PYCO_SCRIPT_BUILD_C_LIBRARY), for a language that loads a library and can't link a static one: C#, Python, Java, Lua
# (plans/007-boundary 08, U9).
#
# - **It is the static library's objects,** but for the one that defines the C functions, which is compiled a second
#   time with them visible: a symbol hidden in its object can't be shown by a linker. So what a host links statically
#   stays as it is, and shows nothing.
# - **What it shows is a list read from the header,** pyco_script_c.h, when CMake configures, and again whenever the
#   header changes: an exported symbols list, a version script or a .def file, whichever the platform's linker takes.
#   Everything else stays inside. tests/c/shared.py holds the library to its own reading of the header.
# - **Its version is the header's,** PYCO_SCRIPT_C_VERSION, by which a host built with another is told apart.
# - **It needs no C++ runtime,** as the static library needs none, where the compiler can leave it out of a link
#   (clang, and GCC from 13 on).

set(PYCO_SCRIPT_C_HEADER "${CMAKE_CURRENT_SOURCE_DIR}/pyco-script/pyco_script_c.h")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${PYCO_SCRIPT_C_HEADER}")
file(STRINGS "${PYCO_SCRIPT_C_HEADER}" version REGEX "^#define PYCO_SCRIPT_C_VERSION [0-9]+$")
string(REGEX REPLACE "^.* " "" version "${version}")
# A declaration begins a line of its own, four spaces in, and its name stands before its first parenthesis.
file(STRINGS "${PYCO_SCRIPT_C_HEADER}" lines REGEX "^    [a-z][a-z0-9_ ]*[ *]pyco_script_[a-z0-9_]+\\(")
set(names)
foreach(line IN LISTS lines)
    string(REGEX REPLACE "^[^(]*[ *](pyco_script_[a-z0-9_]+)\\(.*$" "\\1" name "${line}")
    list(APPEND names "${name}")
endforeach()
list(LENGTH names count)
if(count LESS 100 OR NOT version MATCHES "^[0-9]+$")
    message(FATAL_ERROR "pyco-script: pyco_script_c.h was read as ${count} functions of version `${version}`: it is written in another way than cmake/pyco_script_c_library.cmake reads")
endif()

pyco_script_add_module(c-functions pyco-script/src/api/c_header.cpp)
set_target_properties(pyco-script-c-functions PROPERTIES CXX_VISIBILITY_PRESET default)
set(objects "$<TARGET_OBJECTS:pyco-script-c-functions>")
foreach(each IN LISTS PYCO_SCRIPT_MODULE_OBJECTS)
    if(each STREQUAL "$<TARGET_OBJECTS:pyco-script-api>")
        set(each "$<FILTER:${each},EXCLUDE,/c_header\\.cpp\\.(o|obj)$>")
    endif()
    list(APPEND objects "${each}")
endforeach()

set(shown "${CMAKE_CURRENT_BINARY_DIR}/pyco_script_c_functions")
if(WIN32)
    string(APPEND shown ".def")
    list(JOIN names "\n    " written)
    file(CONFIGURE OUTPUT "${shown}" CONTENT "LIBRARY pyco_script_c\nEXPORTS\n    ${written}\n")
    list(APPEND objects "${shown}")
elseif(APPLE)
    string(APPEND shown ".txt")
    list(JOIN names "\n_" written)
    file(CONFIGURE OUTPUT "${shown}" CONTENT "_${written}\n")
else()
    string(APPEND shown ".map")
    list(JOIN names ";\n    " written)
    file(CONFIGURE OUTPUT "${shown}" CONTENT "{\nglobal:\n    ${written};\nlocal:\n    *;\n};\n")
endif()

add_library(pyco_script_c SHARED ${objects})
set_target_properties(pyco_script_c PROPERTIES
    LINKER_LANGUAGE CXX
    VERSION ${version}
    SOVERSION ${version}
    LINK_DEPENDS "${shown}")
if(PYCO_SCRIPT_MAIN_PROJECT)
    set_target_properties(pyco_script_c PROPERTIES LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")
endif()
target_include_directories(pyco_script_c INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}")
if(APPLE)
    target_link_options(pyco_script_c PRIVATE "LINKER:-exported_symbols_list,${shown}")
elseif(NOT WIN32)
    target_link_options(pyco_script_c PRIVATE "LINKER:--version-script=${shown}" "LINKER:--no-undefined")
    target_link_libraries(pyco_script_c PRIVATE m)
endif()
if(CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU" AND NOT MSVC)
    include(CheckLinkerFlag)
    check_linker_flag(CXX "-nostdlib++" PYCO_SCRIPT_TAKES_NO_CXX_RUNTIME)
    if(PYCO_SCRIPT_TAKES_NO_CXX_RUNTIME)
        target_link_options(pyco_script_c PRIVATE -nostdlib++)
    else()
        message(STATUS "pyco-script: the compiler can't leave its C++ runtime out, so pyco_script_c names one it doesn't use")
    endif()
endif()
# The instruments' runtimes, where a preset asks for both.
if(PYCO_SCRIPT_SANITIZE AND NOT MSVC)
    target_link_options(pyco_script_c PRIVATE -fsanitize=address,undefined)
endif()
if(PYCO_SCRIPT_COVERAGE)
    target_link_options(pyco_script_c PRIVATE -fprofile-instr-generate)
endif()
