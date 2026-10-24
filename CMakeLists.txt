# Pyco: one static library, `pyco`, with one public header, <pyco/pyco.h>. When Pyco is the top-level project it also
# builds its test suites; a host that adds it with add_subdirectory gets the library alone.
#
#   cmake --preset debug && cmake --build --preset debug && ctest --preset debug
#
# The presets are in CMakePresets.json and what each is for is in docs/claude/verification.md.

cmake_minimum_required(VERSION 3.25)
project(pyco LANGUAGES CXX)

if(CMAKE_CURRENT_SOURCE_DIR STREQUAL CMAKE_SOURCE_DIR)
    set(PYCO_MAIN_PROJECT ON)
else()
    set(PYCO_MAIN_PROJECT OFF)
endif()

# Asserts follow the build type unless a preset or a host says otherwise: on, except in Release and MinSizeRel.
if(CMAKE_BUILD_TYPE MATCHES "^(Release|MinSizeRel)$")
    set(PYCO_ASSERTS_DEFAULT OFF)
else()
    set(PYCO_ASSERTS_DEFAULT ON)
endif()

option(PYCO_BUILD_TESTS "Build Pyco's test suites" ${PYCO_MAIN_PROJECT})
option(PYCO_ASSERTS "Compile PYCO_ASSERT's checks in (they always type-check)" ${PYCO_ASSERTS_DEFAULT})
option(PYCO_SANITIZE "Build with the address and undefined-behavior sanitizers, at -O1 (the sanitize preset)" OFF)
set(PYCO_CONFIG_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/pyco/config" CACHE PATH
    "The directory holding pyco_config.h: point it at a copy of your own to change Pyco's constants")

include(cmake/pyco_flags.cmake)

if(PYCO_MAIN_PROJECT)
    set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")
    set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
endif()

# ---- pyco: the library ----------------------------------------------------------------------------------------------
add_library(pyco STATIC
    pyco/src/core/allocator.cpp
    pyco/src/core/arena.cpp
    pyco/src/core/assert.cpp
    pyco/src/core/heap_allocator.cpp
    pyco/src/core/numbers.cpp
    pyco/src/core/text.cpp
    pyco/src/core/tracking_allocator.cpp)
# The repository root, so hosts write <pyco/pyco.h>; and the configuration directory, so <pyco_config.h> is the host's
# copy when PYCO_CONFIG_DIRECTORY points at one. Both are PUBLIC: a host must see the configuration the library was
# built with.
target_include_directories(pyco PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}"
    "${PYCO_CONFIG_DIRECTORY}")
set_target_properties(pyco PROPERTIES
    CXX_VISIBILITY_PRESET hidden
    VISIBILITY_INLINES_HIDDEN ON)
pyco_configure_target(pyco)

# ---- the dependency check -------------------------------------------------------------------------------------------
# Every symbol libpyco.a needs and does not define itself must be on the allowlist in
# cmake/pyco_dependency_check.cmake (roadmap D8: no dependencies, no C++ standard library). It runs whenever the archive changes and leaves a stamp only when it passes,
# so a failing check fails every build until it is fixed, and the test suites are built only after it has passed.
if(CMAKE_NM)
    set(PYCO_DEPENDENCY_STAMP "${CMAKE_CURRENT_BINARY_DIR}/pyco_dependency_check.stamp")
    add_custom_command(
        OUTPUT "${PYCO_DEPENDENCY_STAMP}"
        COMMAND "${CMAKE_COMMAND}"
            "-DNM=${CMAKE_NM}"
            "-DARCHIVE=$<TARGET_FILE:pyco>"
            "-DSANITIZE=${PYCO_SANITIZE}"
            "-DMACHO=$<BOOL:${APPLE}>"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/pyco_dependency_check.cmake"
        COMMAND "${CMAKE_COMMAND}" -E touch "${PYCO_DEPENDENCY_STAMP}"
        DEPENDS pyco "${CMAKE_CURRENT_SOURCE_DIR}/cmake/pyco_dependency_check.cmake"
        COMMENT "Checking the symbols libpyco.a needs from outside itself against the dependency allowlist"
        VERBATIM)
    add_custom_target(pyco-dependency-check ALL DEPENDS "${PYCO_DEPENDENCY_STAMP}")
else()
    # MSVC has no nm; the check is done by hand there with dumpbin (docs/claude/verification.md).
    message(STATUS "pyco: no nm, so the dependency check is not built; run it by hand")
    add_custom_target(pyco-dependency-check)
endif()

# ---- tests ----------------------------------------------------------------------------------------------------------
if(PYCO_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
