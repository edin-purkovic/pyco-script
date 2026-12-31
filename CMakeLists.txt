# Pyco Script: one static library, `pyco_script`, with one public header, <pyco-script/pyco_script.h>, and the same for
# C and what can call it, <pyco-script/pyco_script_c.h>. Where it is asked for (PYCO_SCRIPT_BUILD_C_LIBRARY), a shared
# library of the C functions too, `pyco_script_c`. When Pyco Script is the top-level project it also builds its test
# suites; a host that adds it with add_subdirectory gets the library alone.
#
#   cmake --preset debug && cmake --build --preset debug && ctest --preset debug
#
# The presets are in CMakePresets.json and what each is for is in docs/claude/verification.md.

cmake_minimum_required(VERSION 3.25)
project(pyco_script LANGUAGES CXX)

if(CMAKE_CURRENT_SOURCE_DIR STREQUAL CMAKE_SOURCE_DIR)
    set(PYCO_SCRIPT_MAIN_PROJECT ON)
else()
    set(PYCO_SCRIPT_MAIN_PROJECT OFF)
endif()

# Asserts follow the build type unless a preset or a host says otherwise: on, except in Release and MinSizeRel. A
# multi-configuration generator (Xcode, Visual Studio, Ninja Multi-Config) leaves CMAKE_BUILD_TYPE empty, so there an
# option no one set follows each configuration instead, through PYCO_SCRIPT_ASSERTS_BY_CONFIGURATION, which the flags
# (cmake/pyco_script_flags.cmake) and the assert tests read (AQ509).
get_property(PYCO_SCRIPT_MULTI_CONFIGURATION GLOBAL PROPERTY GENERATOR_IS_MULTI_CONFIG)
if(PYCO_SCRIPT_MULTI_CONFIGURATION AND NOT DEFINED CACHE{PYCO_SCRIPT_ASSERTS})
    set(PYCO_SCRIPT_ASSERTS_BY_CONFIGURATION ON)
else()
    set(PYCO_SCRIPT_ASSERTS_BY_CONFIGURATION OFF)
endif()
if(CMAKE_BUILD_TYPE MATCHES "^(Release|MinSizeRel)$")
    set(PYCO_SCRIPT_ASSERTS_DEFAULT OFF)
else()
    set(PYCO_SCRIPT_ASSERTS_DEFAULT ON)
endif()

option(PYCO_SCRIPT_BUILD_TESTS "Build Pyco Script's test suites" ${PYCO_SCRIPT_MAIN_PROJECT})
option(PYCO_SCRIPT_BUILD_C_LIBRARY "Build pyco_script_c, a shared library of pyco_script_c.h's functions alone, for languages that can't link a static one" OFF)
if(PYCO_SCRIPT_ASSERTS_BY_CONFIGURATION)
    # Never cached here, so every later configure still finds it unset and stays by configuration; a host's
    # -DPYCO_SCRIPT_ASSERTS=ON or OFF caches it, and then it holds in every configuration. ON here says that some
    # configurations compile them in, which the assert tests read.
    set(PYCO_SCRIPT_ASSERTS ON)
else()
    option(PYCO_SCRIPT_ASSERTS "Compile PYCO_SCRIPT_ASSERT's checks in (they always type-check)" ${PYCO_SCRIPT_ASSERTS_DEFAULT})
endif()
option(PYCO_SCRIPT_SANITIZE "Build with the address and undefined-behavior sanitizers, at -O1 (the sanitize preset)" OFF)
# Below this many elements the containers' storage moves at each growth of its count, so a reference held across one is
# the address sanitizer's on every program that takes that path (AQ561): the sanitize preset's setting, 0 elsewhere.
set(PYCO_SCRIPT_MOVED_BELOW 0 CACHE STRING "Move an array's or a hash map's storage at each growth while it has room for fewer elements than this (the sanitize preset; 0 = when full)")
option(PYCO_SCRIPT_VM_SWITCH_DISPATCH "Dispatch the VM by a switch, not computed goto (the debug-switch preset; always on MSVC)" OFF)
option(PYCO_SCRIPT_COVERAGE "Instrument the library for coverage and count the VM's dispatches by code (the coverage preset)" OFF)
option(PYCO_SCRIPT_FUZZ "Instrument the library's modules for the fuzzer of Pyco Script's own: 8-bit counters, the PC table and compares (the fuzz preset)" OFF)
# A test case's limit in seconds of the processor's time when `--case-seconds=N` is not given: the preset's, compiled
# into the test runner by tests/CMakeLists.txt and benchmarks/CMakeLists.txt (a test's setting, never on the library's
# compile line: AQ225), at least three times its slowest case's on that preset (docs/claude/verification.md, "The case
# limit by preset"; AQ220). The presets set it; 150 is dev's.
set(PYCO_SCRIPT_CASE_SECONDS 150 CACHE STRING "A test case's limit in seconds of processor time without --case-seconds=N: the preset's, at least three times its slowest case's (docs/claude/verification.md)")
set(PYCO_SCRIPT_CONFIG_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/pyco-script/config" CACHE PATH
    "The directory holding pyco_script_config.h: point it at a copy of your own to change Pyco Script's constants")

include(cmake/pyco_script_flags.cmake)

if(PYCO_SCRIPT_MAIN_PROJECT)
    set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")
    set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
endif()

# ---- pyco: the library ----------------------------------------------------------------------------------------------
# Each module is an object library of its own, so the layering check below can read every module's objects, and the
# library is all of them. PYCO_SCRIPT_MODULES lists the modules bottom up: a module builds only on those before it
# (plans/003 V1). bytecode/ and vm/ are the runtime's and build on core and source alone, so a runtime-only library can
# hold them without the compiler's (plans/003 07, 09). host/, a host's declarations and the routine that holds a program
# to them, builds on bytecode/ and, for a type written as text, on syntax/, and on nothing above them, so a library
# without the checker holds it too (plans/007-boundary 01). compile_time/ runs a
# constant's expression for the checker, through the builder, codegen and the VM (plans/006-abstraction 04 R18): the
# checker asks through the runner its options carry, so nothing below names it. api/ is the public header's, on every
# module, and on nothing above it (plans/003 09 R6).
set(PYCO_SCRIPT_MODULES core source diagnostics syntax bytecode host vm semantic ir codegen compile_time api)

# pyco_script_add_module(<module> <sources>): pyco-script/src/<module>/'s object library, built as the library is.
function(pyco_script_add_module module)
    add_library(pyco-script-${module} OBJECT ${ARGN})
    # The repository root, so the library's own headers are <pyco-script/...>; and the configuration directory, so
    # <pyco_script_config.h> is the host's copy when PYCO_SCRIPT_CONFIG_DIRECTORY points at one.
    target_include_directories(pyco-script-${module} PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}"
        "${PYCO_SCRIPT_CONFIG_DIRECTORY}")
    set_target_properties(pyco-script-${module} PROPERTIES
        CXX_VISIBILITY_PRESET hidden
        VISIBILITY_INLINES_HIDDEN ON)
    pyco_script_configure_target(pyco-script-${module})
    # `__FILE__`, which an assert's text names, begins at the repository's root: the library holds no directory of the
    # machine that built it, and two builds of one source at two places are alike (AQ759).
    if(CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
        target_compile_options(pyco-script-${module} PRIVATE "-fmacro-prefix-map=${CMAKE_CURRENT_SOURCE_DIR}/=")
    endif()
    # The shared library is made of the same objects, which must then run wherever they are loaded.
    if(PYCO_SCRIPT_BUILD_C_LIBRARY)
        set_target_properties(pyco-script-${module} PROPERTIES POSITION_INDEPENDENT_CODE ON)
    endif()
    # The library alone is measured (plans/003 10 R5): its modules carry the profile's counters and the coverage
    # mapping, and the tests, built without them, are not counted.
    if(PYCO_SCRIPT_COVERAGE)
        target_compile_options(pyco-script-${module} PRIVATE -fprofile-instr-generate -fcoverage-mapping)
    endif()
    # The fuzzer's feedback, the library alone (plans/003 10 R16): the tests, the engine and its harnesses are built
    # without it, so the coverage is Pyco Script's. The callbacks are the fuzzer's library's
    # (tests/fuzzer/callbacks.cpp).
    if(PYCO_SCRIPT_FUZZ)
        target_compile_options(pyco-script-${module} PRIVATE -fsanitize-coverage=inline-8bit-counters,pc-table,trace-cmp)
    endif()
endfunction()

pyco_script_add_module(core
    pyco-script/src/core/allocator.cpp
    pyco-script/src/core/arena.cpp
    pyco-script/src/core/assert.cpp
    pyco-script/src/core/dominators.cpp
    pyco-script/src/core/elements.cpp
    pyco-script/src/core/evaluate.cpp
    pyco-script/src/core/heap_allocator.cpp
    pyco-script/src/core/arena_allocator.cpp
    pyco-script/src/core/exact_integer.cpp
    pyco-script/src/core/float_environment.cpp
    pyco-script/src/core/math_exceptions.cpp
    pyco-script/src/core/math_float32.cpp
    pyco-script/src/core/math_float64.cpp
    pyco-script/src/core/numbers.cpp
    pyco-script/src/core/scalars.cpp
    pyco-script/src/core/vectors.cpp
    pyco-script/src/core/text.cpp
    pyco-script/src/core/tracking_allocator.cpp)
# The count of allocations that took the heap by a null allocator, which a case holds unchanged (AQ128), is a static
# counter, so it is compiled in only where the tests are built: a host's build holds no static mutable state (the
# public header's promise, AQ507).
target_compile_definitions(pyco-script-core PRIVATE PYCO_SCRIPT_TEST_HOOKS=$<BOOL:${PYCO_SCRIPT_BUILD_TESTS}>)
# The tracking allocator, which the tests' allocations go through, finds a block by hashing its address, which the
# load address moves, so its probe loops' counters would differ between two runs of one seed and make a fuzz run
# depend on more than its seed and binary (plans/003 10 R17, AQ50). It is the harnesses' bookkeeping, not a
# target's behavior, so it is built without the feedback.
if(PYCO_SCRIPT_FUZZ)
    set_source_files_properties(pyco-script/src/core/tracking_allocator.cpp PROPERTIES
        COMPILE_OPTIONS -fno-sanitize-coverage=inline-8bit-counters,pc-table,trace-cmp)
endif()
pyco_script_add_module(source
    pyco-script/src/source/source.cpp)
pyco_script_add_module(diagnostics
    pyco-script/src/diagnostics/codes.cpp
    pyco-script/src/diagnostics/list.cpp
    pyco-script/src/diagnostics/render_json.cpp
    pyco-script/src/diagnostics/render_text.cpp)
pyco_script_add_module(bytecode
    pyco-script/src/bytecode/opcodes.cpp
    pyco-script/src/bytecode/layout.cpp
    pyco-script/src/bytecode/maps.cpp
    pyco-script/src/bytecode/bytecode_program.cpp
    pyco-script/src/bytecode/disassembler.cpp
    pyco-script/src/bytecode/text_writer.cpp
    pyco-script/src/bytecode/host_values.cpp
    pyco-script/src/bytecode/declared.cpp
    pyco-script/src/bytecode/charges.cpp
    pyco-script/src/bytecode/bytecode_verifier.cpp)
pyco_script_add_module(host
    pyco-script/src/host/host.cpp
    pyco-script/src/host/registry.cpp
    pyco-script/src/host/entries.cpp
    pyco-script/src/host/type_text.cpp)
pyco_script_add_module(vm
    pyco-script/src/vm/vm.cpp)
# The charging VM (plans/006-abstraction 04 R25): vm.cpp built a second time by its wrapper,
# every definition in `vm::charging`, which compile_time alone calls. It is the vm module's second part, its symbols
# in `vm::`, so every list of the modules' objects (both archives, the layering check) takes it with vm's. It dispatches
# as the run's does (plans/007-boundary 06): each dispatch check reads its object, and the handler check the run's
# alone, whose rows the kernels run. One object serves both archives on release.
pyco_script_add_module(vm-charging
    pyco-script/src/vm/vm_charging.cpp)
set(PYCO_SCRIPT_PARTS_vm vm-charging)
# Each of the two dispatches by computed goto, labels as values being a GNU extension that clang and gcc have and MSVC
# lacks; the switch is D8's fallback, which MSVC always builds and the debug-switch preset builds here (plans/003 09
# R1).
# vm.cpp marks each use of the extension with `__extension__`, so it builds under -Wpedantic as every file does.
# Computed goto's one flag (AQ194): each row's handler ends in a dispatch of its own, an indirect branch the predictor
# learns per row. The compiler's tail merging folds those identical tails into one shared branch when the interpreter's
# size crosses its threshold, which no source change controls: 06-1c's and 06-2c's VMs lost their per-row dispatch so,
# hash 25 to 35% slower, and 06-2b's had it back. Tail merging is off for this file, clang's and gcc's spelling alike.
if(PYCO_SCRIPT_VM_SWITCH_DISPATCH OR MSVC)
    target_compile_definitions(pyco-script-vm PRIVATE PYCO_SCRIPT_VM_SWITCH_DISPATCH=1)
    target_compile_definitions(pyco-script-vm-charging PRIVATE PYCO_SCRIPT_VM_SWITCH_DISPATCH=1)
else()
    target_compile_definitions(pyco-script-vm PRIVATE PYCO_SCRIPT_VM_SWITCH_DISPATCH=0)
    target_compile_definitions(pyco-script-vm-charging PRIVATE PYCO_SCRIPT_VM_SWITCH_DISPATCH=0)
    # Every function of the VM's object on a 64-byte boundary, a cache line (006-01-2c), so its code's place by 64 is
    # fixed by the code alone, whatever is added before it. `_execute`'s handlers were 6 to 13% slower with their
    # instructions unchanged once the code linked ahead of it had grown by 56 bytes (005/10, AQ340), and calls_16 10%
    # by `_release_counted`'s start alone (8 to 52 mod 64). dispatch_check.py holds the starts, `_execute`'s and the
    # helpers', in the object and in the benchmark runner.
    target_compile_options(pyco-script-vm PRIVATE -falign-functions=64)
    target_compile_options(pyco-script-vm-charging PRIVATE -falign-functions=64)
    # The option is the compiler's own (clang's an internal LLVM one), so the configure step asks whether the compiler
    # takes it; where it does not, nothing is applied and the dispatch guard is what fails (tests/CMakeLists.txt).
    include(CheckCXXCompilerFlag)
    if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
        set(PYCO_SCRIPT_NO_TAIL_MERGE "-mllvm -enable-tail-merge=false")
    elseif(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
        set(PYCO_SCRIPT_NO_TAIL_MERGE "-fno-crossjumping")
    else()
        set(PYCO_SCRIPT_NO_TAIL_MERGE "")
    endif()
    if(PYCO_SCRIPT_NO_TAIL_MERGE)
        check_cxx_compiler_flag("${PYCO_SCRIPT_NO_TAIL_MERGE}" PYCO_SCRIPT_TAKES_NO_TAIL_MERGE)
    endif()
    if(PYCO_SCRIPT_TAKES_NO_TAIL_MERGE)
        target_compile_options(pyco-script-vm PRIVATE "SHELL:${PYCO_SCRIPT_NO_TAIL_MERGE}")
        target_compile_options(pyco-script-vm-charging PRIVATE "SHELL:${PYCO_SCRIPT_NO_TAIL_MERGE}")
    else()
        message(STATUS "pyco-script: the compiler takes no option against tail merging, so the dispatch guard will fail")
    endif()
endif()
pyco_script_add_module(syntax
    pyco-script/src/syntax/lexer.cpp
    pyco-script/src/syntax/tree.cpp
    pyco-script/src/syntax/parser.cpp
    pyco-script/src/syntax/syntax_dump.cpp)
pyco_script_add_module(semantic
    pyco-script/src/semantic/types.cpp
    pyco-script/src/semantic/semantic_program.cpp
    pyco-script/src/semantic/resolver.cpp
    pyco-script/src/semantic/universe.cpp
    pyco-script/src/semantic/host_modules.cpp
    pyco-script/src/semantic/annotations.cpp
    pyco-script/src/semantic/listing.cpp
    pyco-script/src/semantic/declarations.cpp
    pyco-script/src/semantic/bodies.cpp
    pyco-script/src/semantic/uses.cpp
    pyco-script/src/semantic/constants.cpp
    pyco-script/src/semantic/expressions.cpp
    pyco-script/src/semantic/semantic_calls.cpp
    pyco-script/src/semantic/patterns.cpp
    pyco-script/src/semantic/waiting.cpp
    pyco-script/src/semantic/folding.cpp
    pyco-script/src/semantic/text_forms.cpp
    pyco-script/src/semantic/type_names.cpp
    pyco-script/src/semantic/generics.cpp
    pyco-script/src/semantic/semantic_dump.cpp)
pyco_script_add_module(ir
    pyco-script/src/ir/ir.cpp
    pyco-script/src/ir/builder.cpp
    pyco-script/src/ir/ir_verifier.cpp
    pyco-script/src/ir/passes.cpp
    pyco-script/src/ir/forwarding.cpp
    pyco-script/src/ir/numbering.cpp
    pyco-script/src/ir/promotion.cpp
    pyco-script/src/ir/inlining.cpp
    pyco-script/src/ir/places.cpp
    pyco-script/src/ir/capabilities.cpp
    pyco-script/src/ir/ir_dump.cpp)
pyco_script_add_module(codegen
    pyco-script/src/codegen/selection.cpp
    pyco-script/src/codegen/allocation.cpp
    pyco-script/src/codegen/emission.cpp
    pyco-script/src/codegen/check.cpp
    pyco-script/src/codegen/structures.cpp
    pyco-script/src/codegen/expansion.cpp
    pyco-script/src/codegen/codegen.cpp)
pyco_script_add_module(compile_time
    pyco-script/src/compile_time/compile_time.cpp)
pyco_script_add_module(api
    pyco-script/src/api/host_calls.cpp
    pyco-script/src/api/compiler.cpp
    pyco-script/src/api/api_calls.cpp
    pyco-script/src/api/c_header.cpp
    pyco-script/src/api/entry_calls.cpp
    pyco-script/src/api/lent.cpp
    pyco-script/src/api/own_values.cpp
    pyco-script/src/api/reflection.cpp
    pyco-script/src/api/copy_across.cpp)

set(PYCO_SCRIPT_MODULE_OBJECTS)
foreach(module IN LISTS PYCO_SCRIPT_MODULES)
    list(APPEND PYCO_SCRIPT_MODULE_OBJECTS "$<TARGET_OBJECTS:pyco-script-${module}>")
    foreach(part IN LISTS PYCO_SCRIPT_PARTS_${module})
        list(APPEND PYCO_SCRIPT_MODULE_OBJECTS "$<TARGET_OBJECTS:pyco-script-${part}>")
    endforeach()
endforeach()
add_library(pyco_script STATIC ${PYCO_SCRIPT_MODULE_OBJECTS})
# Both directories are PUBLIC: a host must see the configuration the library was built with.
target_include_directories(pyco_script PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}"
    "${PYCO_SCRIPT_CONFIG_DIRECTORY}")
# The header is C++20, so what links the library is compiled as that, whatever its compiler's default is (AQ758).
target_compile_features(pyco_script PUBLIC cxx_std_20)
set_target_properties(pyco_script PROPERTIES LINKER_LANGUAGE CXX)
pyco_script_configure_target(pyco_script)

# The C functions as a shared library, `pyco_script_c`, only where it is asked for.
if(PYCO_SCRIPT_BUILD_C_LIBRARY)
    include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/pyco_script_c_library.cmake")
endif()

# The switch's library (plans/003 11 R6): on `release`, a second VM object library compiled with the switch, D8's
# fallback, which MSVC always builds, and a second archive of it and every other module's objects, so the benchmarks
# time a host's switch too. The dependency and member checks hold both archives. Not on MSVC, whose one library is the
# switch's already, nor where the preset builds the switch itself, nor where the tests and the benchmarks are not built,
# so a host's Release build makes its one archive alone (AQ506).
if(CMAKE_BUILD_TYPE STREQUAL "Release" AND PYCO_SCRIPT_BUILD_TESTS AND NOT PYCO_SCRIPT_VM_SWITCH_DISPATCH AND NOT MSVC)
    pyco_script_add_module(vm-switch pyco-script/src/vm/vm.cpp)
    target_compile_definitions(pyco-script-vm-switch PRIVATE PYCO_SCRIPT_VM_SWITCH_DISPATCH=1)
    set(PYCO_SCRIPT_SWITCH_OBJECTS)
    foreach(module IN LISTS PYCO_SCRIPT_MODULES)
        if(module STREQUAL "vm")
            list(APPEND PYCO_SCRIPT_SWITCH_OBJECTS "$<TARGET_OBJECTS:pyco-script-vm-switch>")
        else()
            list(APPEND PYCO_SCRIPT_SWITCH_OBJECTS "$<TARGET_OBJECTS:pyco-script-${module}>")
        endif()
        foreach(part IN LISTS PYCO_SCRIPT_PARTS_${module})
            list(APPEND PYCO_SCRIPT_SWITCH_OBJECTS "$<TARGET_OBJECTS:pyco-script-${part}>")
        endforeach()
    endforeach()
    add_library(pyco-script-switch STATIC ${PYCO_SCRIPT_SWITCH_OBJECTS})
    target_include_directories(pyco-script-switch PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}"
        "${PYCO_SCRIPT_CONFIG_DIRECTORY}")
    target_compile_features(pyco-script-switch PUBLIC cxx_std_20)
    set_target_properties(pyco-script-switch PROPERTIES LINKER_LANGUAGE CXX)
    pyco_script_configure_target(pyco-script-switch)
endif()

# ---- the dependency check -------------------------------------------------------------------------------------------
# Every symbol libpyco_script.a needs and does not define itself must be on the allowlist in
# cmake/pyco_script_dependency_check.cmake (roadmap D8: no dependencies, no C++ standard library). It runs whenever the
# archive changes and leaves a stamp only when it passes, so a failing check fails every build until it is fixed, and
# the test suites are built only after it has passed.
#
# The layering check runs beside it: each module's objects may reference only their own namespace and those of the
# modules below them (cmake/pyco_script_layering_check.cmake, plans/003 01 R9). So does the member check: every member
# of the archive has a name of its own (cmake/pyco_script_member_check.cmake, plans/003 11 AQ40).
if(CMAKE_NM)
    set(PYCO_SCRIPT_DEPENDENCY_STAMP "${CMAKE_CURRENT_BINARY_DIR}/pyco_script_dependency_check.stamp")
    add_custom_command(
        OUTPUT "${PYCO_SCRIPT_DEPENDENCY_STAMP}"
        COMMAND "${CMAKE_COMMAND}"
            "-DNM=${CMAKE_NM}"
            "-DARCHIVE=$<TARGET_FILE:pyco_script>"
            "-DMODULES=${PYCO_SCRIPT_MODULES}"
            "-DSANITIZE=${PYCO_SCRIPT_SANITIZE}"
            "-DCOVERAGE=${PYCO_SCRIPT_COVERAGE}"
            "-DFUZZ=${PYCO_SCRIPT_FUZZ}"
            "-DMACHO=$<BOOL:${APPLE}>"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/pyco_script_dependency_check.cmake"
        COMMAND "${CMAKE_COMMAND}" -E touch "${PYCO_SCRIPT_DEPENDENCY_STAMP}"
        DEPENDS pyco_script "${CMAKE_CURRENT_SOURCE_DIR}/cmake/pyco_script_dependency_check.cmake"
        COMMENT "Checking the symbols libpyco_script.a needs from outside itself against the dependency allowlist"
        VERBATIM)
    set(PYCO_SCRIPT_LAYERING_STAMP "${CMAKE_CURRENT_BINARY_DIR}/pyco_script_layering_check.stamp")
    set(PYCO_SCRIPT_LAYERING_ARGUMENTS)
    set(PYCO_SCRIPT_LAYERING_DEPENDS)
    # The check depends on the object files themselves: a dependency on an object library's target orders the build
    # but does not rerun the check when an object changes.
    foreach(module IN LISTS PYCO_SCRIPT_MODULES)
        set(objects "$<TARGET_OBJECTS:pyco-script-${module}>")
        list(APPEND PYCO_SCRIPT_LAYERING_DEPENDS pyco-script-${module} "$<TARGET_OBJECTS:pyco-script-${module}>")
        foreach(part IN LISTS PYCO_SCRIPT_PARTS_${module})
            string(APPEND objects ";$<TARGET_OBJECTS:pyco-script-${part}>")
            list(APPEND PYCO_SCRIPT_LAYERING_DEPENDS pyco-script-${part} "$<TARGET_OBJECTS:pyco-script-${part}>")
        endforeach()
        list(APPEND PYCO_SCRIPT_LAYERING_ARGUMENTS "-DOBJECTS_${module}=${objects}")
    endforeach()
    add_custom_command(
        OUTPUT "${PYCO_SCRIPT_LAYERING_STAMP}"
        COMMAND "${CMAKE_COMMAND}"
            "-DNM=${CMAKE_NM}"
            "-DMODULES=${PYCO_SCRIPT_MODULES}"
            ${PYCO_SCRIPT_LAYERING_ARGUMENTS}
            -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/pyco_script_layering_check.cmake"
        COMMAND "${CMAKE_COMMAND}" -E touch "${PYCO_SCRIPT_LAYERING_STAMP}"
        DEPENDS ${PYCO_SCRIPT_LAYERING_DEPENDS} "${CMAKE_CURRENT_SOURCE_DIR}/cmake/pyco_script_layering_check.cmake"
        COMMENT "Checking that each module of libpyco_script.a uses only the modules below it"
        VERBATIM)
    # The member check (AQ40): every member of the archive a name of its own, so a host that unpacks it loses none.
    set(PYCO_SCRIPT_MEMBER_STAMP "${CMAKE_CURRENT_BINARY_DIR}/pyco_script_member_check.stamp")
    add_custom_command(
        OUTPUT "${PYCO_SCRIPT_MEMBER_STAMP}"
        COMMAND "${CMAKE_COMMAND}"
            "-DAR=${CMAKE_AR}"
            "-DARCHIVE=$<TARGET_FILE:pyco_script>"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/pyco_script_member_check.cmake"
        COMMAND "${CMAKE_COMMAND}" -E touch "${PYCO_SCRIPT_MEMBER_STAMP}"
        DEPENDS pyco_script "${CMAKE_CURRENT_SOURCE_DIR}/cmake/pyco_script_member_check.cmake"
        COMMENT "Checking that every member of libpyco_script.a has a name of its own"
        VERBATIM)
    set(PYCO_SCRIPT_CHECK_STAMPS "${PYCO_SCRIPT_DEPENDENCY_STAMP}" "${PYCO_SCRIPT_LAYERING_STAMP}" "${PYCO_SCRIPT_MEMBER_STAMP}")
    # The switch's archive, where there is one (R6), held to the same dependency and member checks.
    if(TARGET pyco-script-switch)
        set(PYCO_SCRIPT_SWITCH_DEPENDENCY_STAMP "${CMAKE_CURRENT_BINARY_DIR}/pyco_script_switch_dependency_check.stamp")
        add_custom_command(
            OUTPUT "${PYCO_SCRIPT_SWITCH_DEPENDENCY_STAMP}"
            COMMAND "${CMAKE_COMMAND}"
                "-DNM=${CMAKE_NM}"
                "-DARCHIVE=$<TARGET_FILE:pyco-script-switch>"
                "-DMODULES=${PYCO_SCRIPT_MODULES}"
                "-DSANITIZE=${PYCO_SCRIPT_SANITIZE}"
                "-DCOVERAGE=${PYCO_SCRIPT_COVERAGE}"
                "-DFUZZ=${PYCO_SCRIPT_FUZZ}"
                "-DMACHO=$<BOOL:${APPLE}>"
                -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/pyco_script_dependency_check.cmake"
            COMMAND "${CMAKE_COMMAND}" -E touch "${PYCO_SCRIPT_SWITCH_DEPENDENCY_STAMP}"
            DEPENDS pyco-script-switch "${CMAKE_CURRENT_SOURCE_DIR}/cmake/pyco_script_dependency_check.cmake"
            COMMENT "Checking the symbols the switch's libpyco-script-switch.a needs from outside itself"
            VERBATIM)
        set(PYCO_SCRIPT_SWITCH_MEMBER_STAMP "${CMAKE_CURRENT_BINARY_DIR}/pyco_script_switch_member_check.stamp")
        add_custom_command(
            OUTPUT "${PYCO_SCRIPT_SWITCH_MEMBER_STAMP}"
            COMMAND "${CMAKE_COMMAND}"
                "-DAR=${CMAKE_AR}"
                "-DARCHIVE=$<TARGET_FILE:pyco-script-switch>"
                -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/pyco_script_member_check.cmake"
            COMMAND "${CMAKE_COMMAND}" -E touch "${PYCO_SCRIPT_SWITCH_MEMBER_STAMP}"
            DEPENDS pyco-script-switch "${CMAKE_CURRENT_SOURCE_DIR}/cmake/pyco_script_member_check.cmake"
            COMMENT "Checking that every member of libpyco-script-switch.a has a name of its own"
            VERBATIM)
        list(APPEND PYCO_SCRIPT_CHECK_STAMPS "${PYCO_SCRIPT_SWITCH_DEPENDENCY_STAMP}" "${PYCO_SCRIPT_SWITCH_MEMBER_STAMP}")
    endif()
    add_custom_target(pyco-script-dependency-check ALL DEPENDS ${PYCO_SCRIPT_CHECK_STAMPS})
else()
    # MSVC has no nm; the check is done by hand there with dumpbin (docs/claude/verification.md).
    message(STATUS "pyco: no nm, so the dependency check is not built; run it by hand")
    add_custom_target(pyco-script-dependency-check)
endif()

# ---- the column check -----------------------------------------------------------------------------------------------
# Every whole-line comment of the sources holds to 120 characters, its indentation counted
# (cmake/pyco_script_column_check.cmake, plans/003 08-1b), so the rule docs/claude/verification.md gives is the build's
# to keep, not the eye's. It reads the repository's own files, so it runs only when Pyco Script is the top-level
# project; it reruns whenever one of them changes, and leaves a stamp only when it passes, as the dependency check does.
# The library depends on it, and every target on the library, so a long comment fails the build of any target.
if(PYCO_SCRIPT_MAIN_PROJECT)
    # The list is cmake/pyco_script_column_files.cmake's, which the check run by itself on a tree reads too.
    include(cmake/pyco_script_column_files.cmake)
    pyco_script_column_files("${CMAKE_CURRENT_SOURCE_DIR}" PYCO_SCRIPT_COLUMN_FILES)
    set(PYCO_SCRIPT_COLUMN_LIST "${CMAKE_CURRENT_BINARY_DIR}/pyco_script_column_files.txt")
    list(JOIN PYCO_SCRIPT_COLUMN_FILES "\n" PYCO_SCRIPT_COLUMN_TEXT)
    file(WRITE "${PYCO_SCRIPT_COLUMN_LIST}" "${PYCO_SCRIPT_COLUMN_TEXT}\n")
    set(PYCO_SCRIPT_COLUMN_DEPENDS)
    foreach(path IN LISTS PYCO_SCRIPT_COLUMN_FILES)
        list(APPEND PYCO_SCRIPT_COLUMN_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/${path}")
    endforeach()
    set(PYCO_SCRIPT_COLUMN_STAMP "${CMAKE_CURRENT_BINARY_DIR}/pyco_script_column_check.stamp")
    add_custom_command(
        OUTPUT "${PYCO_SCRIPT_COLUMN_STAMP}"
        COMMAND "${CMAKE_COMMAND}" "-DROOT=${CMAKE_CURRENT_SOURCE_DIR}" "-DFILES=${PYCO_SCRIPT_COLUMN_LIST}"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/pyco_script_column_check.cmake"
        COMMAND "${CMAKE_COMMAND}" -E touch "${PYCO_SCRIPT_COLUMN_STAMP}"
        DEPENDS ${PYCO_SCRIPT_COLUMN_DEPENDS} "${PYCO_SCRIPT_COLUMN_LIST}"
        COMMENT "Checking that every comment line of the sources holds to 120 characters"
        VERBATIM)
    add_custom_target(pyco-script-column-check ALL DEPENDS "${PYCO_SCRIPT_COLUMN_STAMP}")
    add_dependencies(pyco_script pyco-script-column-check)

    # The name check: no file the build compiles, and no CMake file, holds one of the library's old names
    # (cmake/pyco_script_name_check.cmake, plans/004 R5), which a host may hold already, so a library embedded there
    # under them would clash. It reads the column check's list, every source of the library, the tests and the
    # benchmarks, and runs as the column check does.
    set(PYCO_SCRIPT_NAME_STAMP "${CMAKE_CURRENT_BINARY_DIR}/pyco_script_name_check.stamp")
    add_custom_command(
        OUTPUT "${PYCO_SCRIPT_NAME_STAMP}"
        COMMAND "${CMAKE_COMMAND}" "-DROOT=${CMAKE_CURRENT_SOURCE_DIR}" "-DFILES=${PYCO_SCRIPT_COLUMN_LIST}"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/pyco_script_name_check.cmake"
        COMMAND "${CMAKE_COMMAND}" -E touch "${PYCO_SCRIPT_NAME_STAMP}"
        DEPENDS ${PYCO_SCRIPT_COLUMN_DEPENDS} "${PYCO_SCRIPT_COLUMN_LIST}" "${CMAKE_CURRENT_SOURCE_DIR}/cmake/pyco_script_name_check.cmake"
        COMMENT "Checking that no source holds one of the library's old names"
        VERBATIM)
    add_custom_target(pyco-script-name-check ALL DEPENDS "${PYCO_SCRIPT_NAME_STAMP}")
    add_dependencies(pyco_script pyco-script-name-check)
endif()

# ---- tests ----------------------------------------------------------------------------------------------------------
if(PYCO_SCRIPT_BUILD_TESTS)
    enable_testing()
    # lldb, which every run of a test binary goes under (CLAUDE.md, AQ118), where macOS has it; elsewhere the runs are
    # plain and the entries that need a debugger are done by hand (docs/claude/verification.md). An entry that runs a
    # target of ours, a suite or a benchmark, runs it through the launcher, set before the targets are made, since it
    # initializes their TEST_LAUNCHER; its seconds, of the wall clock, are the four times its limit that a case which
    # only waits has (tests/test/test.cpp) and 40 more, 280 at least (AQ220), a minute under the presets' ctest limits,
    # so a hang is the case's own watchdog's to end, then the launcher's, which cleans up after it. An entry run by a
    # script passes lldb to the script (tests/CMakeLists.txt).
    if(APPLE)
        find_program(PYCO_SCRIPT_LLDB lldb)
    endif()
    math(EXPR PYCO_SCRIPT_SUITE_SECONDS "4 * ${PYCO_SCRIPT_CASE_SECONDS} + 40")
    if(PYCO_SCRIPT_SUITE_SECONDS LESS 280)
        set(PYCO_SCRIPT_SUITE_SECONDS 280)
    endif()
    if(PYCO_SCRIPT_LLDB)
        set(CMAKE_TEST_LAUNCHER "${CMAKE_COMMAND}" "-DDEBUGGER=${PYCO_SCRIPT_LLDB}" -DSECONDS=${PYCO_SCRIPT_SUITE_SECONDS} -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/pyco_script_test_launcher.cmake" --)
    endif()
    add_subdirectory(tests)
    # The benchmarks against C++ (plans/003 11), whose runner is a suite of the test framework.
    add_subdirectory(benchmarks)
    # The example hosts, each held to what it prints (plans/007-boundary 07-3).
    add_subdirectory(examples)
endif()
