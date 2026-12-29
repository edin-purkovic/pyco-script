# tests/c: the C header, pyco-script/pyco_script_c.h (plans/007-boundary 08), held by a host in C99 alone.
#
# - pyco-script-c-host: host.c, which calls every function of the header and holds each answer. host.txt is what it
#   prints, the number of its checks among it, so none is passed over in silence. It is linked by the C compiler, as a C
#   project links it, so the library asks for no C++ runtime (AQ778).
# - pyco-script-c-names: the header held to pyco_script.h by name, the library's symbols and the host's to the header,
#   and its version to version.txt (names.py), with a self-test of planted faults.
# - pyco-script-c-header-alone: the header by itself in each version of C and C++ it is for, with every warning.
# - pyco-script-c-shared: the shared library, on the presets that build it, by what it shows and needs and by a host in
#   Python, which links nothing (shared.py).
# - pyco-script-c-alias and pyco-script-c-alias-cpp: a struct of the C header read by the library's own type, both
#   optimized as one program (alias.c).

# host.c apart from what the sanitizers' preset adds to a program of C++, so names.py reads the host's symbols alone.
add_library(pyco-script-c-host-object OBJECT host.c)
set_target_properties(pyco-script-c-host-object PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
target_link_libraries(pyco-script-c-host-object PRIVATE pyco_script)
if(MSVC)
    target_compile_options(pyco-script-c-host-object PRIVATE /W4 /WX /utf-8)
else()
    target_compile_options(pyco-script-c-host-object PRIVATE -pedantic -Wall -Wextra -Werror -Wshadow -Wstrict-prototypes -Wmissing-prototypes)
endif()
if(PYCO_SCRIPT_SANITIZE AND NOT MSVC)
    pyco_script_sanitize_target(pyco-script-c-host-object)
endif()
add_executable(pyco-script-c-host $<TARGET_OBJECTS:pyco-script-c-host-object>)
pyco_script_link_as_c(pyco-script-c-host)
pyco_script_configure_host(pyco-script-c-host)
add_test(NAME pyco-script-c-host
    COMMAND "${CMAKE_COMMAND}"
        "-DPROGRAM=$<TARGET_FILE:pyco-script-c-host>"
        "-DEXPECTED=${CMAKE_CURRENT_SOURCE_DIR}/host.txt"
        "-DDEBUGGER=${PYCO_SCRIPT_LLDB}"
        -P "${PROJECT_SOURCE_DIR}/cmake/pyco_script_compare_output.cmake")

set(headers "${PROJECT_SOURCE_DIR}/pyco-script/pyco_script.h" "${PROJECT_SOURCE_DIR}/pyco-script/pyco_script_c.h" "${CMAKE_CURRENT_SOURCE_DIR}/version.txt")
find_package(Python3 COMPONENTS Interpreter)
if(Python3_FOUND)
    set(symbols)
    if(CMAKE_NM AND NOT MSVC)
        set(symbols "--nm=${CMAKE_NM}" "--library=$<TARGET_FILE:pyco_script>" "--host=$<TARGET_OBJECTS:pyco-script-c-host-object>")
    endif()
    add_test(NAME pyco-script-c-names COMMAND "${Python3_EXECUTABLE}" -I "${CMAKE_CURRENT_SOURCE_DIR}/names.py" ${headers} ${symbols})
    add_test(NAME pyco-script-c-names-self-test COMMAND "${Python3_EXECUTABLE}" -I "${CMAKE_CURRENT_SOURCE_DIR}/names.py" ${headers} --self-test)
    # A library with an instrument's runtime in it is loaded by no program that hasn't the runtime itself.
    if(TARGET pyco_script_c AND NOT PYCO_SCRIPT_SANITIZE AND NOT PYCO_SCRIPT_COVERAGE)
        set(readers)
        if(CMAKE_NM AND NOT WIN32)
            find_program(PYCO_SCRIPT_NEEDS NAMES otool readelf)
            set(readers "--nm=${CMAKE_NM}" "--needs=$<$<BOOL:${PYCO_SCRIPT_NEEDS}>:${PYCO_SCRIPT_NEEDS}>")
        endif()
        add_test(NAME pyco-script-c-shared
            COMMAND "${Python3_EXECUTABLE}" -I "${CMAKE_CURRENT_SOURCE_DIR}/shared.py" "${PROJECT_SOURCE_DIR}/pyco-script/pyco_script_c.h"
                "$<TARGET_FILE:pyco_script_c>" ${readers} "--lldb=${PYCO_SCRIPT_LLDB}")
    endif()
endif()

add_test(NAME pyco-script-c-header-alone
    COMMAND "${CMAKE_COMMAND}"
        "-DC_COMPILER=${CMAKE_C_COMPILER}"
        "-DCXX_COMPILER=${CMAKE_CXX_COMPILER}"
        "-DMSVC=$<BOOL:${MSVC}>"
        "-DROOT=${PROJECT_SOURCE_DIR}"
        "-DSCRATCH=${CMAKE_CURRENT_BINARY_DIR}"
        -P "${PROJECT_SOURCE_DIR}/cmake/pyco_script_c_header.cmake")

# With link-time optimization, which the sanitizers', the coverage's and the fuzzer's own instruments leave nothing of.
if(CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU" AND NOT PYCO_SCRIPT_SANITIZE AND NOT PYCO_SCRIPT_COVERAGE AND NOT PYCO_SCRIPT_FUZZ)
    foreach(host alias alias_cpp)
        string(REPLACE "_" "-" name "pyco-script-c-${host}")
        if(host STREQUAL "alias")
            add_executable(${name} alias.c alias_library.cpp)
        else()
            add_executable(${name} alias_cpp.cpp alias_library.cpp)
        endif()
        set_target_properties(${name} PROPERTIES C_STANDARD 99 C_EXTENSIONS OFF LINKER_LANGUAGE CXX)
        target_compile_features(${name} PRIVATE cxx_std_20)
        target_include_directories(${name} PRIVATE "${PROJECT_SOURCE_DIR}" "${PYCO_SCRIPT_CONFIG_DIRECTORY}")
        target_compile_options(${name} PRIVATE -O2 -flto)
        target_link_options(${name} PRIVATE -O2 -flto)
        add_test(NAME ${name} COMMAND ${name})
    endforeach()
endif()
