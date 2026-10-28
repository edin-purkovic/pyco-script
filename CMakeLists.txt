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
option(PYCO_VM_SWITCH_DISPATCH "Dispatch the VM by a switch, not computed goto (the debug-switch preset; always on MSVC)" OFF)
option(PYCO_COVERAGE "Instrument the library for coverage and count the VM's dispatches by code (the coverage preset)" OFF)
option(PYCO_FUZZ "Instrument the library's modules for the fuzzer of Pyco's own: 8-bit counters, the PC table and compares (the fuzz preset)" OFF)
set(PYCO_CONFIG_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/pyco/config" CACHE PATH
    "The directory holding pyco_config.h: point it at a copy of your own to change Pyco's constants")

include(cmake/pyco_flags.cmake)

if(PYCO_MAIN_PROJECT)
    set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")
    set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
endif()

# ---- pyco: the library ----------------------------------------------------------------------------------------------
# Each module is an object library of its own, so the layering check below can read every module's objects, and the
# library is all of them. PYCO_MODULES lists the modules bottom up: a module builds only on those before it
# (plans/003 V1). bytecode/ and vm/ are the runtime's, below everything of the compiler's, so they build on core and
# source alone and a runtime-only library can hold them without them (plans/003 07, 09). api/ is the public header's,
# on every module, and on nothing above it (plans/003 09 R6).
set(PYCO_MODULES core source diagnostics bytecode vm syntax semantic ir codegen api)

# pyco_add_module(<module> <sources>): pyco/src/<module>/'s object library, built as the library is.
function(pyco_add_module module)
    add_library(pyco-${module} OBJECT ${ARGN})
    # The repository root, so the library's own headers are <pyco/...>; and the configuration directory, so
    # <pyco_config.h> is the host's copy when PYCO_CONFIG_DIRECTORY points at one.
    target_include_directories(pyco-${module} PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}"
        "${PYCO_CONFIG_DIRECTORY}")
    set_target_properties(pyco-${module} PROPERTIES
        CXX_VISIBILITY_PRESET hidden
        VISIBILITY_INLINES_HIDDEN ON)
    pyco_configure_target(pyco-${module})
    # The library alone is measured (plans/003 10 R5): its modules carry the profile's counters and the coverage
    # mapping, and the tests, built without them, are not counted.
    if(PYCO_COVERAGE)
        target_compile_options(pyco-${module} PRIVATE -fprofile-instr-generate -fcoverage-mapping)
    endif()
    # The fuzzer's feedback, the library alone (plans/003 10 R16): the tests, the engine and its harnesses are built
    # without it, so the coverage is Pyco's. The callbacks are the fuzzer's library's (tests/fuzzer/callbacks.cpp).
    if(PYCO_FUZZ)
        target_compile_options(pyco-${module} PRIVATE -fsanitize-coverage=inline-8bit-counters,pc-table,trace-cmp)
    endif()
endfunction()

pyco_add_module(core
    pyco/src/core/allocator.cpp
    pyco/src/core/arena.cpp
    pyco/src/core/assert.cpp
    pyco/src/core/evaluate.cpp
    pyco/src/core/heap_allocator.cpp
    pyco/src/core/exact_integer.cpp
    pyco/src/core/float_environment.cpp
    pyco/src/core/numbers.cpp
    pyco/src/core/scalars.cpp
    pyco/src/core/text.cpp
    pyco/src/core/tracking_allocator.cpp)
# The tracking allocator, which the tests' allocations go through, finds a block by hashing its address, which the
# load address moves, so its probe loops' counters would differ between two runs of one seed and make a fuzz run
# depend on more than its seed and binary (plans/003 10 R17, AQ50). It is the harnesses' bookkeeping, not a
# target's behavior, so it is built without the feedback.
if(PYCO_FUZZ)
    set_source_files_properties(pyco/src/core/tracking_allocator.cpp PROPERTIES
        COMPILE_OPTIONS -fno-sanitize-coverage=inline-8bit-counters,pc-table,trace-cmp)
endif()
pyco_add_module(source
    pyco/src/source/source.cpp)
pyco_add_module(diagnostics
    pyco/src/diagnostics/codes.cpp
    pyco/src/diagnostics/list.cpp
    pyco/src/diagnostics/render_json.cpp
    pyco/src/diagnostics/render_text.cpp)
pyco_add_module(bytecode
    pyco/src/bytecode/opcodes.cpp
    pyco/src/bytecode/bytecode_program.cpp
    pyco/src/bytecode/disassembler.cpp
    pyco/src/bytecode/bytecode_verifier.cpp)
pyco_add_module(vm
    pyco/src/vm/vm.cpp)
# The VM dispatches by computed goto, labels as values being a GNU extension that clang and gcc have and MSVC lacks;
# the switch is D8's fallback, which MSVC always builds and the debug-switch preset builds here (plans/003 09 R1).
# vm.cpp marks each use of the extension with `__extension__`, so it builds under -Wpedantic as every file does, with
# no flag of its own.
if(PYCO_VM_SWITCH_DISPATCH OR MSVC)
    target_compile_definitions(pyco-vm PRIVATE PYCO_VM_SWITCH_DISPATCH=1)
else()
    target_compile_definitions(pyco-vm PRIVATE PYCO_VM_SWITCH_DISPATCH=0)
endif()
pyco_add_module(syntax
    pyco/src/syntax/lexer.cpp
    pyco/src/syntax/tree.cpp
    pyco/src/syntax/parser.cpp
    pyco/src/syntax/syntax_dump.cpp)
pyco_add_module(semantic
    pyco/src/semantic/types.cpp
    pyco/src/semantic/semantic_program.cpp
    pyco/src/semantic/resolver.cpp
    pyco/src/semantic/universe.cpp
    pyco/src/semantic/declarations.cpp
    pyco/src/semantic/bodies.cpp
    pyco/src/semantic/uses.cpp
    pyco/src/semantic/constants.cpp
    pyco/src/semantic/expressions.cpp
    pyco/src/semantic/semantic_calls.cpp
    pyco/src/semantic/folding.cpp
    pyco/src/semantic/semantic_dump.cpp)
pyco_add_module(ir
    pyco/src/ir/ir.cpp
    pyco/src/ir/builder.cpp
    pyco/src/ir/ir_verifier.cpp
    pyco/src/ir/passes.cpp
    pyco/src/ir/capabilities.cpp
    pyco/src/ir/ir_dump.cpp)
pyco_add_module(codegen
    pyco/src/codegen/selection.cpp
    pyco/src/codegen/allocation.cpp
    pyco/src/codegen/emission.cpp
    pyco/src/codegen/check.cpp
    pyco/src/codegen/codegen.cpp)
pyco_add_module(api
    pyco/src/api/compiler.cpp
    pyco/src/api/api_calls.cpp)

set(PYCO_MODULE_OBJECTS)
foreach(module IN LISTS PYCO_MODULES)
    list(APPEND PYCO_MODULE_OBJECTS "$<TARGET_OBJECTS:pyco-${module}>")
endforeach()
add_library(pyco STATIC ${PYCO_MODULE_OBJECTS})
# Both directories are PUBLIC: a host must see the configuration the library was built with.
target_include_directories(pyco PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}"
    "${PYCO_CONFIG_DIRECTORY}")
set_target_properties(pyco PROPERTIES LINKER_LANGUAGE CXX)
pyco_configure_target(pyco)

# The switch's library (plans/003 11 R6): on `release`, a second VM object library compiled with the switch, D8's
# fallback, which MSVC always builds, and a second archive of it and every other module's objects, so the benchmarks
# time a host's switch too. The dependency and member checks hold both archives. Not on MSVC, whose one library is the
# switch's already, nor where the preset builds the switch itself.
if(CMAKE_BUILD_TYPE STREQUAL "Release" AND NOT PYCO_VM_SWITCH_DISPATCH AND NOT MSVC)
    pyco_add_module(vm-switch pyco/src/vm/vm.cpp)
    target_compile_definitions(pyco-vm-switch PRIVATE PYCO_VM_SWITCH_DISPATCH=1)
    set(PYCO_SWITCH_OBJECTS)
    foreach(module IN LISTS PYCO_MODULES)
        if(module STREQUAL "vm")
            list(APPEND PYCO_SWITCH_OBJECTS "$<TARGET_OBJECTS:pyco-vm-switch>")
        else()
            list(APPEND PYCO_SWITCH_OBJECTS "$<TARGET_OBJECTS:pyco-${module}>")
        endif()
    endforeach()
    add_library(pyco-switch STATIC ${PYCO_SWITCH_OBJECTS})
    target_include_directories(pyco-switch PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}"
        "${PYCO_CONFIG_DIRECTORY}")
    set_target_properties(pyco-switch PROPERTIES LINKER_LANGUAGE CXX)
    pyco_configure_target(pyco-switch)
endif()

# ---- the dependency check -------------------------------------------------------------------------------------------
# Every symbol libpyco.a needs and does not define itself must be on the allowlist in
# cmake/pyco_dependency_check.cmake (roadmap D8: no dependencies, no C++ standard library). It runs whenever the
# archive changes and leaves a stamp only when it passes, so a failing check fails every build until it is fixed, and
# the test suites are built only after it has passed.
#
# The layering check runs beside it: each module's objects may reference only their own namespace and those of the
# modules below them (cmake/pyco_layering_check.cmake, plans/003 01 R9). So does the member check: every member of the
# archive has a name of its own (cmake/pyco_member_check.cmake, plans/003 11 AQ40).
if(CMAKE_NM)
    set(PYCO_DEPENDENCY_STAMP "${CMAKE_CURRENT_BINARY_DIR}/pyco_dependency_check.stamp")
    add_custom_command(
        OUTPUT "${PYCO_DEPENDENCY_STAMP}"
        COMMAND "${CMAKE_COMMAND}"
            "-DNM=${CMAKE_NM}"
            "-DARCHIVE=$<TARGET_FILE:pyco>"
            "-DMODULES=${PYCO_MODULES}"
            "-DSANITIZE=${PYCO_SANITIZE}"
            "-DCOVERAGE=${PYCO_COVERAGE}"
            "-DFUZZ=${PYCO_FUZZ}"
            "-DMACHO=$<BOOL:${APPLE}>"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/pyco_dependency_check.cmake"
        COMMAND "${CMAKE_COMMAND}" -E touch "${PYCO_DEPENDENCY_STAMP}"
        DEPENDS pyco "${CMAKE_CURRENT_SOURCE_DIR}/cmake/pyco_dependency_check.cmake"
        COMMENT "Checking the symbols libpyco.a needs from outside itself against the dependency allowlist"
        VERBATIM)
    set(PYCO_LAYERING_STAMP "${CMAKE_CURRENT_BINARY_DIR}/pyco_layering_check.stamp")
    set(PYCO_LAYERING_ARGUMENTS)
    set(PYCO_LAYERING_DEPENDS)
    # The check depends on the object files themselves: a dependency on an object library's target orders the build
    # but does not rerun the check when an object changes.
    foreach(module IN LISTS PYCO_MODULES)
        list(APPEND PYCO_LAYERING_ARGUMENTS "-DOBJECTS_${module}=$<TARGET_OBJECTS:pyco-${module}>")
        list(APPEND PYCO_LAYERING_DEPENDS pyco-${module} "$<TARGET_OBJECTS:pyco-${module}>")
    endforeach()
    add_custom_command(
        OUTPUT "${PYCO_LAYERING_STAMP}"
        COMMAND "${CMAKE_COMMAND}"
            "-DNM=${CMAKE_NM}"
            "-DMODULES=${PYCO_MODULES}"
            ${PYCO_LAYERING_ARGUMENTS}
            -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/pyco_layering_check.cmake"
        COMMAND "${CMAKE_COMMAND}" -E touch "${PYCO_LAYERING_STAMP}"
        DEPENDS ${PYCO_LAYERING_DEPENDS} "${CMAKE_CURRENT_SOURCE_DIR}/cmake/pyco_layering_check.cmake"
        COMMENT "Checking that each module of libpyco.a uses only the modules below it"
        VERBATIM)
    # The member check (AQ40): every member of the archive a name of its own, so a host that unpacks it loses none.
    set(PYCO_MEMBER_STAMP "${CMAKE_CURRENT_BINARY_DIR}/pyco_member_check.stamp")
    add_custom_command(
        OUTPUT "${PYCO_MEMBER_STAMP}"
        COMMAND "${CMAKE_COMMAND}"
            "-DAR=${CMAKE_AR}"
            "-DARCHIVE=$<TARGET_FILE:pyco>"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/pyco_member_check.cmake"
        COMMAND "${CMAKE_COMMAND}" -E touch "${PYCO_MEMBER_STAMP}"
        DEPENDS pyco "${CMAKE_CURRENT_SOURCE_DIR}/cmake/pyco_member_check.cmake"
        COMMENT "Checking that every member of libpyco.a has a name of its own"
        VERBATIM)
    set(PYCO_CHECK_STAMPS "${PYCO_DEPENDENCY_STAMP}" "${PYCO_LAYERING_STAMP}" "${PYCO_MEMBER_STAMP}")
    # The switch's archive, where there is one (R6), held to the same dependency and member checks.
    if(TARGET pyco-switch)
        set(PYCO_SWITCH_DEPENDENCY_STAMP "${CMAKE_CURRENT_BINARY_DIR}/pyco_switch_dependency_check.stamp")
        add_custom_command(
            OUTPUT "${PYCO_SWITCH_DEPENDENCY_STAMP}"
            COMMAND "${CMAKE_COMMAND}"
                "-DNM=${CMAKE_NM}"
                "-DARCHIVE=$<TARGET_FILE:pyco-switch>"
                "-DMODULES=${PYCO_MODULES}"
                "-DSANITIZE=${PYCO_SANITIZE}"
                "-DCOVERAGE=${PYCO_COVERAGE}"
                "-DFUZZ=${PYCO_FUZZ}"
                "-DMACHO=$<BOOL:${APPLE}>"
                -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/pyco_dependency_check.cmake"
            COMMAND "${CMAKE_COMMAND}" -E touch "${PYCO_SWITCH_DEPENDENCY_STAMP}"
            DEPENDS pyco-switch "${CMAKE_CURRENT_SOURCE_DIR}/cmake/pyco_dependency_check.cmake"
            COMMENT "Checking the symbols the switch's libpyco-switch.a needs from outside itself"
            VERBATIM)
        set(PYCO_SWITCH_MEMBER_STAMP "${CMAKE_CURRENT_BINARY_DIR}/pyco_switch_member_check.stamp")
        add_custom_command(
            OUTPUT "${PYCO_SWITCH_MEMBER_STAMP}"
            COMMAND "${CMAKE_COMMAND}"
                "-DAR=${CMAKE_AR}"
                "-DARCHIVE=$<TARGET_FILE:pyco-switch>"
                -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/pyco_member_check.cmake"
            COMMAND "${CMAKE_COMMAND}" -E touch "${PYCO_SWITCH_MEMBER_STAMP}"
            DEPENDS pyco-switch "${CMAKE_CURRENT_SOURCE_DIR}/cmake/pyco_member_check.cmake"
            COMMENT "Checking that every member of libpyco-switch.a has a name of its own"
            VERBATIM)
        list(APPEND PYCO_CHECK_STAMPS "${PYCO_SWITCH_DEPENDENCY_STAMP}" "${PYCO_SWITCH_MEMBER_STAMP}")
    endif()
    add_custom_target(pyco-dependency-check ALL DEPENDS ${PYCO_CHECK_STAMPS})
else()
    # MSVC has no nm; the check is done by hand there with dumpbin (docs/claude/verification.md).
    message(STATUS "pyco: no nm, so the dependency check is not built; run it by hand")
    add_custom_target(pyco-dependency-check)
endif()

# ---- the column check -----------------------------------------------------------------------------------------------
# Every whole-line comment of the sources holds to 120 characters, its indentation counted
# (cmake/pyco_column_check.cmake, plans/003 08-1b), so the rule docs/claude/verification.md gives is the build's to
# keep, not the eye's. It reads the repository's own files, so it runs only when Pyco is the top-level project; it
# reruns whenever one of them changes, and leaves a stamp only when it passes, as the dependency check does. The
# library depends on it, and every target on the library, so a long comment fails the build of any target.
if(PYCO_MAIN_PROJECT)
    # The list is cmake/pyco_column_files.cmake's, which the check run by itself on a tree reads too.
    include(cmake/pyco_column_files.cmake)
    pyco_column_files("${CMAKE_CURRENT_SOURCE_DIR}" PYCO_COLUMN_FILES)
    set(PYCO_COLUMN_LIST "${CMAKE_CURRENT_BINARY_DIR}/pyco_column_files.txt")
    list(JOIN PYCO_COLUMN_FILES "\n" PYCO_COLUMN_TEXT)
    file(WRITE "${PYCO_COLUMN_LIST}" "${PYCO_COLUMN_TEXT}\n")
    set(PYCO_COLUMN_DEPENDS)
    foreach(path IN LISTS PYCO_COLUMN_FILES)
        list(APPEND PYCO_COLUMN_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/${path}")
    endforeach()
    set(PYCO_COLUMN_STAMP "${CMAKE_CURRENT_BINARY_DIR}/pyco_column_check.stamp")
    add_custom_command(
        OUTPUT "${PYCO_COLUMN_STAMP}"
        COMMAND "${CMAKE_COMMAND}" "-DROOT=${CMAKE_CURRENT_SOURCE_DIR}" "-DFILES=${PYCO_COLUMN_LIST}"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/pyco_column_check.cmake"
        COMMAND "${CMAKE_COMMAND}" -E touch "${PYCO_COLUMN_STAMP}"
        DEPENDS ${PYCO_COLUMN_DEPENDS} "${PYCO_COLUMN_LIST}"
        COMMENT "Checking that every comment line of the sources holds to 120 characters"
        VERBATIM)
    add_custom_target(pyco-column-check ALL DEPENDS "${PYCO_COLUMN_STAMP}")
    add_dependencies(pyco pyco-column-check)
endif()

# ---- tests ----------------------------------------------------------------------------------------------------------
if(PYCO_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
    # The benchmarks against C++ (plans/003 11), whose runner is a suite of the test framework.
    add_subdirectory(benchmarks)
endif()
