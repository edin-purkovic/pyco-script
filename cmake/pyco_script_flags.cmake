# pyco_script_configure_target(<target>): the language level, the warnings and the code generation every Pyco Script
# target is built with, the library, the test runner and the suites alike. This is the one place they are set.
#
# Two of them are about results, not hygiene:
#   -ffp-contract=off  no fused multiply-add anywhere: the specification promises the same float results on every
#                      machine (docs/language/03), and clang fuses a*b+c by default on arm64.
#   PYCO_SCRIPT_ASSERTS       0 or 1, the build's assert setting, which PYCO_SCRIPT_ASSERT (pyco-script/src/internal.h)
#   compiles against; on a multi-configuration generator with the option unset, each configuration's (AQ509).
#
# PYCO_SCRIPT_MOVED_BELOW, the sanitize preset's: the containers' storage moves at each growth while it has room for
# fewer elements than that (core/containers.h), 0 elsewhere.
# And PYCO_SCRIPT_COVERAGE, 0 or 1: the coverage preset's VM counts its dispatches by code and the test runner writes
# them out (plans/003 10 R5); every program it links takes the profile runtime, which the library's instrumented modules
# need.

# The sanitizers on a target, as the library has them.
function(pyco_script_sanitize_target target)
    target_compile_options(${target} PRIVATE
        -O1 -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer)
    target_link_options(${target} PRIVATE -fsanitize=address,undefined)
endfunction()

# A target built as a host builds its own, on the preset's library: none of our warnings and definitions, and what the
# library's build makes every program that links it need, the sanitizers' and the coverage profile's runtimes.
function(pyco_script_configure_host target)
    if(PYCO_SCRIPT_SANITIZE AND NOT MSVC)
        pyco_script_sanitize_target(${target})
        target_sources(${target} PRIVATE "${PROJECT_SOURCE_DIR}/tests/test/sanitizer_options.cpp")
    endif()
    if(PYCO_SCRIPT_COVERAGE)
        target_link_options(${target} PRIVATE -fprofile-instr-generate)
    endif()
endfunction()

function(pyco_script_configure_target target)
    set_target_properties(${target} PROPERTIES
        CXX_STANDARD 20
        CXX_STANDARD_REQUIRED ON
        CXX_EXTENSIONS OFF)
    if(MSVC)
        # Written from the reading of 002/01 and not yet built: no Windows machine has run them (verification.md).
        # `/fp:precise` contracts a multiply and an add in some MSVC versions (VS2019 and earlier), so it is unproven
        # as `-ffp-contract=off`'s counterpart: the IR and codegen suites' "no multiply and add fused" case (005/08
        # R17) is its proof on the first Windows build, beside core's `float_arithmetic_is_not_contracted`.
        target_compile_options(${target} PRIVATE
            /W4 /WX /permissive- /Zc:__cplusplus /Zc:preprocessor /utf-8 /GR- /EHs-c- /fp:precise
            /w14062  # an enumerator a switch does not handle
            /w14365) # a conversion that changes signedness
        target_compile_definitions(${target} PRIVATE _HAS_EXCEPTIONS=0)
    else()
        target_compile_options(${target} PRIVATE
            -fno-exceptions -fno-rtti
            -Werror -Wall -Wextra -Wpedantic
            -Wshadow -Wconversion -Wsign-conversion -Wdouble-promotion
            -Wimplicit-fallthrough -Wundef -Wmissing-declarations -Wvla -Wformat=2 -Wnull-dereference
            -Wno-missing-field-initializers # designated initializers leave fields at their zero default on purpose
            -ffp-contract=off -fno-math-errno)
        if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
            # A `default:` in a switch that names every enumerator: the conventions' "no default" rule, so the next
            # enumerator added is reported where it is not handled.
            target_compile_options(${target} PRIVATE -Wcovered-switch-default)
        endif()
        if(PYCO_SCRIPT_SANITIZE)
            pyco_script_sanitize_target(${target})
        endif()
    endif()
    if(PYCO_SCRIPT_ASSERTS_BY_CONFIGURATION)
        # A multi-configuration generator's, the option unset: each configuration's own (AQ509).
        target_compile_definitions(${target} PRIVATE PYCO_SCRIPT_ASSERTS=$<IF:$<CONFIG:Release,MinSizeRel>,0,1>)
    else()
        target_compile_definitions(${target} PRIVATE PYCO_SCRIPT_ASSERTS=$<BOOL:${PYCO_SCRIPT_ASSERTS}>)
    endif()
    target_compile_definitions(${target} PRIVATE PYCO_SCRIPT_MOVED_BELOW=${PYCO_SCRIPT_MOVED_BELOW})
    target_compile_definitions(${target} PRIVATE PYCO_SCRIPT_COVERAGE=$<BOOL:${PYCO_SCRIPT_COVERAGE}>)
    if(PYCO_SCRIPT_COVERAGE)
        target_link_options(${target} PRIVATE -fprofile-instr-generate)
    endif()
endfunction()
