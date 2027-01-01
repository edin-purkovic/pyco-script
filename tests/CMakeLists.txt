# Pyco Script's test suites. Each folder is one suite, built as build/<preset>/bin/pyco-script-<suite>-tests, registered
# with ctest, and built only after the dependency check has passed. How to run them: docs/claude/verification.md.

# The preset's case limit, compiled into the test runner and everything built on test.h in this directory (AQ220): a
# test's setting, so it is defined here and in benchmarks/, never on the library's compile line (AQ225). test.h refuses
# to build without it.
add_compile_definitions(PYCO_SCRIPT_CASE_SECONDS=${PYCO_SCRIPT_CASE_SECONDS})

# pyco-script-test: the runner every suite is built on (test/test.h).
add_library(pyco-script-test STATIC test/test.cpp)
target_include_directories(pyco-script-test PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(pyco-script-test PUBLIC pyco_script)
# A fresh seed from the system's entropy (AQ48): BCryptGenRandom is bcrypt's on Windows.
if(WIN32)
    target_link_libraries(pyco-script-test PRIVATE bcrypt)
endif()
pyco_script_configure_target(pyco-script-test)

# pyco-script-interpreter: the IR interpreter (plans/003 06 R10), a test oracle the spec and IR suites share, never part
# of the library: the dependency check refuses its namespace in libpyco_script.a.
add_library(pyco-script-interpreter STATIC interpreter/interpreter.cpp)
target_include_directories(pyco-script-interpreter PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(pyco-script-interpreter PUBLIC pyco_script)
pyco_script_configure_target(pyco-script-interpreter)

# pyco-script-evaluator: the bytecode evaluator (plans/003 07 R10), a test oracle as the interpreter is, never part of
# the library: the dependency check refuses its namespace in libpyco_script.a too.
add_library(pyco-script-evaluator STATIC evaluator/evaluator.cpp)
target_include_directories(pyco-script-evaluator PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(pyco-script-evaluator PUBLIC pyco_script)
pyco_script_configure_target(pyco-script-evaluator)

# pyco-script-reference: the reference (plans/005-data 09 Q6, R15, R19), each transcendental rounded exactly from
# multiple-precision balls, the judge of core/math's functions; refused in libpyco_script.a as the oracles are. It
# needs no part of the library.
add_library(pyco-script-reference STATIC reference/reference.cpp)
target_include_directories(pyco-script-reference PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
pyco_script_configure_target(pyco-script-reference)

# pyco-script-test-host: the runner's test host (docs/language/README, plans/007-boundary Y7), the module `test` offered
# through pyco_script.h, which every suite that compiles a program gives it; refused in libpyco_script.a as the oracles
# are.
add_library(pyco-script-test-host STATIC test_host/test_host.cpp)
target_include_directories(pyco-script-test-host PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(pyco-script-test-host PUBLIC pyco_script)
pyco_script_configure_target(pyco-script-test-host)

# pyco-script-drawn-module: a host's module drawn with a program (plans/007-boundary 07-4), offered and served as a game
# does its own: over pyco_script.h alone, which its ctest entry below holds its objects to as the benchmark runner's
# are; refused in libpyco_script.a as the oracles are.
add_library(pyco-script-drawn-module STATIC drawn_module/offer.cpp drawn_module/serve.cpp)
target_include_directories(pyco-script-drawn-module PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(pyco-script-drawn-module PUBLIC pyco_script)
pyco_script_configure_target(pyco-script-drawn-module)
if(CMAKE_NM)
    add_test(NAME pyco-script-drawn-module-is-a-host
        COMMAND "${CMAKE_COMMAND}" "-DNM=${CMAKE_NM}" "-DMODULES=${PYCO_SCRIPT_MODULES}" "-DOBJECTS=$<TARGET_OBJECTS:pyco-script-drawn-module>"
            -P "${PROJECT_SOURCE_DIR}/cmake/pyco_script_benchmark_check.cmake")
endif()

# pyco-script-differential: bytecode held to the IR (plans/003 07 R7, R8, R10), codegen's output run by the evaluator
# against the interpreter, which the spec and codegen suites share; refused in libpyco_script.a as the oracles are.
add_library(pyco-script-differential STATIC differential/differential.cpp differential/drawn_layouts.cpp differential/refusals.cpp differential/host_bridge.cpp differential/drawn_host.cpp differential/tested_host.cpp differential/offered_module.cpp differential/each_row.cpp differential/host_walk.cpp)
target_include_directories(pyco-script-differential PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(pyco-script-differential PUBLIC pyco-script-interpreter pyco-script-evaluator pyco-script-test-host pyco-script-drawn-module)
pyco_script_configure_target(pyco-script-differential)

# pyco-script-generator: the program generator (plans/003 10 R1) and its reducer (R4), random programs of M3's subset as
# source text for the generator's suite and the spec suite's mutators; refused in libpyco_script.a as the oracles are.
add_library(pyco-script-generator STATIC generator/generator.cpp generator/instances.cpp generator/places.cpp generator/host_module.cpp generator/reducer.cpp)
target_include_directories(pyco-script-generator PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(pyco-script-generator PUBLIC pyco-script-test pyco-script-drawn-module pyco_script)
pyco_script_configure_target(pyco-script-generator)

# pyco-script-fuzzer-callbacks: the coverage instrumentation's callbacks (fuzzer/callbacks.cpp, plans/003 10 R16). On
# the fuzz preset the library's modules are instrumented, so every binary that links libpyco_script.a needs them: they
# are an interface dependency of `pyco_script` there, outside the archive, which holds no test's code.
add_library(pyco-script-fuzzer-callbacks STATIC fuzzer/callbacks.cpp)
target_include_directories(pyco-script-fuzzer-callbacks PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_include_directories(pyco-script-fuzzer-callbacks PRIVATE "${PROJECT_SOURCE_DIR}" "${PYCO_SCRIPT_CONFIG_DIRECTORY}")
pyco_script_configure_target(pyco-script-fuzzer-callbacks)
if(PYCO_SCRIPT_FUZZ)
    target_link_libraries(pyco_script INTERFACE pyco-script-fuzzer-callbacks)
endif()
# pyco-script-fuzzer: the coverage-guided fuzzer's engine and Pyco Script's dictionary (fuzzer/fuzzer.h, plans/003
# 10-3), outside libpyco_script.a as the oracles are; built uninstrumented on every preset, a plain mutator where
# nothing is instrumented.
add_library(pyco-script-fuzzer STATIC fuzzer/engine.cpp fuzzer/dictionary.cpp fuzzer/reduction.cpp)
target_include_directories(pyco-script-fuzzer PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(pyco-script-fuzzer PUBLIC pyco-script-fuzzer-callbacks pyco-script-test pyco_script)
# The library's modules, by which a reduction's signature finds a trap's first frame in the library (fuzzer.h).
list(JOIN PYCO_SCRIPT_MODULES " " PYCO_SCRIPT_MODULES_SPACED)
target_compile_definitions(pyco-script-fuzzer PRIVATE "PYCO_SCRIPT_LIBRARY_MODULES=\"${PYCO_SCRIPT_MODULES_SPACED}\"")
pyco_script_configure_target(pyco-script-fuzzer)
# The self-tests' planted targets, the one test file built with the coverage flags on the fuzz preset, since feedback
# reads instrumented code's counters alone (fuzzer/planted.cpp, R22).
add_library(pyco-script-fuzzer-planted OBJECT fuzzer/planted.cpp)
pyco_script_configure_target(pyco-script-fuzzer-planted)
if(PYCO_SCRIPT_FUZZ)
    target_compile_options(pyco-script-fuzzer-planted PRIVATE -fsanitize-coverage=inline-8bit-counters,pc-table,trace-cmp)
endif()

# pyco_script_add_suite(<suite> [more sources] [LIBRARIES <libraries>]): tests/<suite>/run_tests.cpp, which holds the
# suite's table and main, and the suite's other source files, named relative to its folder, linked with the test
# libraries it names before pyco-script-test and pyco_script, so libpyco_script.a comes once and last. With the
# sanitizers on, every suite also gets their options (test/sanitizer_options.cpp) as a source of its own: Apple's linker
# does not let a definition from an archive member replace the sanitizer runtime's weak default, so in pyco-script-test
# it would be ignored.
function(pyco_script_add_suite suite)
    cmake_parse_arguments(PARSE_ARGV 1 suite "" "" "LIBRARIES")
    set(target pyco-script-${suite}-tests)
    list(TRANSFORM suite_UNPARSED_ARGUMENTS PREPEND "${suite}/" OUTPUT_VARIABLE sources)
    add_executable(${target} ${suite}/run_tests.cpp ${sources})
    if(PYCO_SCRIPT_SANITIZE AND NOT MSVC)
        target_sources(${target} PRIVATE test/sanitizer_options.cpp)
    endif()
    target_link_libraries(${target} PRIVATE ${suite_LIBRARIES} pyco-script-test pyco_script)
    # The linker's map beside the suite, `<suite>.map`: the archive members it loaded, which a suite's carry
    # compares rather than every member on the link line (AQ85). It changes no byte of the suite.
    if(APPLE)
        target_link_options(${target} PRIVATE "LINKER:-map,$<TARGET_FILE:${target}>.map")
    elseif(NOT MSVC)
        target_link_options(${target} PRIVATE "LINKER:-Map=$<TARGET_FILE:${target}>.map")
    endif()
    pyco_script_configure_target(${target})
    add_dependencies(${target} pyco-script-dependency-check)
    add_test(NAME ${target} COMMAND ${target})
endfunction()

pyco_script_add_suite(runner)
# test::list_files's case lists two directories of the build's, one with a directory inside named like a file it wants
# and one left empty; the case writes and removes its own files there.
file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/listing/sub.block" "${CMAKE_CURRENT_BINARY_DIR}/listing_empty")
target_compile_definitions(pyco-script-runner-tests PRIVATE "PYCO_SCRIPT_RUNNER_SCRATCH=\"${CMAKE_CURRENT_BINARY_DIR}\"")
# The reference's own suite (plans/005-data 09 Q6, R19): the literature's digits, a sample of the auditor's results, the
# exact cases, pi, the modes' brackets and the symmetries.
pyco_script_add_suite(reference LIBRARIES pyco-script-reference)
pyco_script_add_suite(core allocation_tests.cpp container_tests.cpp text_tests.cpp number_tests.cpp scalar_tests.cpp evaluate_tests.cpp vector_tests.cpp element_tests.cpp math_tests.cpp lane_tests.cpp narrow_tests.cpp dominator_tests.cpp)
# AQ300: two seeds whose 9- and 16-component float vectors meet two NaN operands, where release's vectorized routine
# commutes add and multiply and gives the other NaN's payload; the case holds a NaN alike with any NaN (03).
add_test(NAME pyco-script-core-vectors-nan-seed-a COMMAND pyco-script-core-tests vectors_compute_as_their_components_do --seed=13794758618500078039)
add_test(NAME pyco-script-core-vectors-nan-seed-b COMMAND pyco-script-core-tests vectors_compute_as_their_components_do --seed=1)
pyco_script_add_suite(source)
pyco_script_add_suite(diagnostics)
pyco_script_add_suite(syntax parser_tests.cpp)
pyco_script_add_suite(semantic checker_tests.cpp programs.cpp accounting.cpp conversion_tests.cpp module_tests.cpp body_tests.cpp scale_tests.cpp struct_tests.cpp method_tests.cpp type_definition_tests.cpp enum_tests.cpp optional_tests.cpp string_tests.cpp array_tests.cpp whole_array_tests.cpp map_tests.cpp span_tests.cpp vector_tests.cpp math_tests.cpp strings_module_tests.cpp function_value_tests.cpp interface_tests.cpp generic_tests.cpp generic_argument_tests.cpp waiting_tests.cpp compile_time_tests.cpp kind_limit_tests.cpp host_tests.cpp annotation_tests.cpp LIBRARIES pyco-script-test-host)
pyco_script_add_suite(bytecode programs.cpp pairs.cpp table_tests.cpp case_tests.cpp begun_tests.cpp written_tests.cpp inlined_tests.cpp encoding_tests.cpp program_tests.cpp disassembler_tests.cpp evaluator_tests.cpp verifier_tests.cpp layout_tests.cpp span_tests.cpp whole_tests.cpp function_tests.cpp interface_tests.cpp host_tests.cpp LIBRARIES pyco-script-evaluator)
pyco_script_add_suite(ir programs.cpp dump_tests.cpp promotion_tests.cpp case_tests.cpp structure_tests.cpp conversion_tests.cpp optional_tests.cpp string_tests.cpp compound_tests.cpp waiting_tests.cpp array_tests.cpp map_tests.cpp constant_tests.cpp vector_tests.cpp interpreter_tests.cpp verifier_tests.cpp pass_tests.cpp forwarding_tests.cpp numbering_tests.cpp table_tests.cpp capability_tests.cpp limit_tests.cpp refusal_tests.cpp scale_tests.cpp LIBRARIES pyco-script-interpreter pyco-script-test-host)
pyco_script_add_suite(codegen programs.cpp ../ir/programs.cpp ../bytecode/pairs.cpp differential_tests.cpp vector_tests.cpp whole_array_tests.cpp math_tests.cpp strings_tests.cpp dispatch_tests.cpp constant_tests.cpp golden_tests.cpp selection_tests.cpp check_tests.cpp allocation_tests.cpp inlining_tests.cpp limit_tests.cpp refusal_tests.cpp scale_tests.cpp function_value_tests.cpp interface_tests.cpp generic_tests.cpp host_tests.cpp host_twin_tests.cpp LIBRARIES pyco-script-differential pyco-script-interpreter pyco-script-evaluator)
# The VM's suite (plans/003 09) holds it to the evaluator on the bytecode suite's hand-built programs and the codegen
# suite's generated ones, so it builds both suites' helpers.
pyco_script_add_suite(vm programs.cpp row_tests.cpp case_tests.cpp memory_tests.cpp destination_tests.cpp optional_step_tests.cpp value_form_tests.cpp step_tests.cpp map_tests.cpp charge_tests.cpp limit_tests.cpp stack_tests.cpp float_tests.cpp host_tests.cpp assert_tests.cpp ../bytecode/programs.cpp ../bytecode/pairs.cpp ../ir/programs.cpp LIBRARIES pyco-script-differential pyco-script-interpreter pyco-script-evaluator)
# The public API's suite (plans/003 09 R6): a host's compile, lookups, calls and traps, through
# pyco-script/pyco_script.h.
pyco_script_add_suite(api programs.cpp compile_tests.cpp limit_tests.cpp inlined_tests.cpp call_tests.cpp host_tests.cpp function_tests.cpp typed_tests.cpp word_tests.cpp nested_tests.cpp taken_tests.cpp work_tests.cpp loop_tests.cpp entry_tests.cpp scalar_tests.cpp keeping_tests.cpp crossing_tests.cpp program_tests.cpp range_tests.cpp own_tests.cpp bare_tests.cpp seed_tests.cpp holder_tests.cpp expected_tests.cpp scripted_tests.cpp batch_tests.cpp given_tests.cpp each_tests.cpp event_tests.cpp annotation_tests.cpp reflection_tests.cpp across_tests.cpp host_layout_tests.cpp fuzz_tests.cpp LIBRARIES pyco-script-evaluator pyco-script-test-host)
# The generator's suite (plans/003 10): its oracle compiles through the IR suite's in-memory resolver and runs through
# the differential library. The corpus of past failures, tests/corpus/generator/*.pyco, globbed again at each build,
# is read where it lies, so a new entry needs no rebuild but the glob's.
pyco_script_add_suite(generator oracle.cpp generator_tests.cpp twin_tests.cpp walk_tests.cpp module_tests.cpp ../ir/programs.cpp LIBRARIES pyco-script-generator pyco-script-differential pyco-script-interpreter pyco-script-evaluator)
# The fuzzer's suite (plans/003 10-3): its engine held to the planted targets, the dictionary, the merge and the
# reducer. The mapped file's case is a ctest entry (pyco-script-fuzzer-crash-leaves-its-input, below, beside the other
# entries that trap), since its target ends the process.
pyco_script_add_suite(fuzzer self_tests.cpp LIBRARIES pyco-script-fuzzer)
target_sources(pyco-script-fuzzer-tests PRIVATE $<TARGET_OBJECTS:pyco-script-fuzzer-planted>)
# Where a case writes the files it reads back: the build's tests directory.
target_compile_definitions(pyco-script-fuzzer-tests PRIVATE "PYCO_SCRIPT_FUZZER_SCRATCH=\"${CMAKE_CURRENT_BINARY_DIR}\"")

# The generator's corpus, its files listed at run time (test::list_files), so a file added changes no binary.
target_compile_definitions(pyco-script-generator-tests PRIVATE "PYCO_SCRIPT_CORPUS_DIRECTORY=\"${CMAKE_CURRENT_SOURCE_DIR}/corpus/generator\"")
# Every fuzz on its standing seed (plans/003 10 R3), beside each suite's own run on a fresh one: the lexer's and the
# parser's, the spec suite's mutators, the bytecode fuzz and the coverage-guided targets (10-3, R20; a plain mutator
# off the fuzz preset), the generator's, and the API's (R9). A failure on one is the same every time, and its line
# names the seed and the input.
add_test(NAME pyco-script-syntax-fuzzes-standing-seed COMMAND pyco-script-syntax-tests lexer_survives_random_input parser_survives_random_expressions --seed=20261027)
add_test(NAME pyco-script-spec-fuzzes-standing-seed COMMAND pyco-script-spec-tests parser_survives_mutated_examples checker_survives_mutated_examples ir_survives_mutated_programs bytecode_survives_mutated_programs sources_fuzzed_by_coverage blocks_fuzzed_by_coverage --seed=20261027)
add_test(NAME pyco-script-generator-standing-seed COMMAND pyco-script-generator-tests generated_programs_run_alike a_program_with_generics_ends_as_its_twin a_program_ends_alike_in_any_order --seed=20261027)
# The kernels whose constants' steps the_kernels_constants_keep_their_margin counts, read where they lie.
target_compile_definitions(pyco-script-api-tests PRIVATE "PYCO_SCRIPT_BENCHMARK_DIRECTORY=\"${PROJECT_SOURCE_DIR}/benchmarks\"")
add_test(NAME pyco-script-api-fuzz-standing-seed COMMAND pyco-script-api-tests api_operations_fuzzed --seed=20261027)
# One input alone, as a failure's line says to repeat it (R3): at 003-10-1, input 404 of seed 20261025 traps with
# integer_overflow, planted, so the fuzz's mix of returns is not held to one program.
add_test(NAME pyco-script-generator-one-input COMMAND pyco-script-generator-tests generated_programs_run_alike --seed=20261025 --input=404)
# AQ292's rare production is the_drawn_seeds_write_every_production's, in the suite's own run (AQ321): it finds the
# seed that needs most among its 40 and compiles that seed's programs, so no ctest entry holds a seed of its own.
# The generator's hang bound (R10) held: input 3, made to spin past it on the processor, must fail as V3's hang
# (`--planted-slow-input`, tests/generator/cases.h).
add_test(NAME pyco-script-generator-hang-is-bounded
    COMMAND "${CMAKE_COMMAND}"
        "-DBINARY=$<TARGET_FILE:pyco-script-generator-tests>"
        -DARGUMENT=--planted-slow-input=3
        -DEXPECTED_EXIT=1
        "-DEXPECTED_OUTPUT_1=input 3 \\(--seed=[0-9]+ --input=3\\): [0-9]+ ms of processor time, past the bound of [0-9]+ ms \\(a hang, V3\\)"
        "-DDEBUGGER=${PYCO_SCRIPT_LLDB}"
        -P "${PROJECT_SOURCE_DIR}/cmake/pyco_script_expect_run.cmake")
pyco_script_add_suite(spec reader.cpp expectations.cpp manifest.cpp structure.cpp reader_tests.cpp accounting_tests.cpp structure_tests.cpp library_tests.cpp bytecode_fuzz.cpp coverage_runs.cpp ../bytecode/programs.cpp ../semantic/accounting.cpp LIBRARIES pyco-script-generator pyco-script-differential pyco-script-interpreter pyco-script-evaluator pyco-script-fuzzer)
# The spec suite is the one reader of docs/language (plans/003 03 R6): it holds every example to its tags, and the
# library's code table and JSON to the normative text, not a copy of it. It reads the files at run time, so a docs edit
# needs no rebuild (R1). The directory's .md files, globbed again at each build, are checked against the README's
# chapter table, so a file the table misses is found; the manifest is tests/spec/unsupported.txt (R2).
file(GLOB PYCO_SCRIPT_DOCS_PATHS CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/docs/language/*.md")
set(PYCO_SCRIPT_DOCS_FILES "")
foreach(path IN LISTS PYCO_SCRIPT_DOCS_PATHS)
    get_filename_component(name "${path}" NAME)
    string(APPEND PYCO_SCRIPT_DOCS_FILES " ${name}")
endforeach()
string(STRIP "${PYCO_SCRIPT_DOCS_FILES}" PYCO_SCRIPT_DOCS_FILES)
target_compile_definitions(pyco-script-spec-tests PRIVATE
    "PYCO_SCRIPT_DOCS_DIRECTORY=\"${PROJECT_SOURCE_DIR}/docs/language\""
    "PYCO_SCRIPT_DOCS_FILES=\"${PYCO_SCRIPT_DOCS_FILES}\""
    "PYCO_SCRIPT_SPEC_MANIFEST=\"${CMAKE_CURRENT_SOURCE_DIR}/spec/unsupported.txt\""
    # The generator's corpus, which seeds the source target (plans/003 10 Q17), and the coverage-guided targets'
    # corpora of past findings (R4, R20): directories only, their files listed at run time (test::list_files), so a
    # finding added is data and changes no binary (pyco-62's ruling at 10-3-2).
    "PYCO_SCRIPT_GENERATOR_CORPUS_DIRECTORY=\"${CMAKE_CURRENT_SOURCE_DIR}/corpus/generator\""
    "PYCO_SCRIPT_BLOCK_CORPUS_DIRECTORY=\"${CMAKE_CURRENT_SOURCE_DIR}/corpus/block\""
    "PYCO_SCRIPT_SOURCE_CORPUS_DIRECTORY=\"${CMAKE_CURRENT_SOURCE_DIR}/corpus/source\"")

# The assert setting a build type implies, worked out here independently of the PYCO_SCRIPT_ASSERTS option, so the core
# suite can tell when a preset sets that option wrongly.
target_compile_definitions(pyco-script-core-tests PRIVATE PYCO_SCRIPT_TEST_EXPECTS_ASSERTS=$<IF:$<CONFIG:Release,MinSizeRel>,0,1>)

# The computed-goto VM's dispatch as the optimized object holds it (AQ194, tools/verification/dispatch_check.py): each
# primary row's handler ends in a dispatch of its own, and the step row keeps the step count in a register; it prints
# the dispatches through a copy of pc (AQ195) beside them. Only an optimized build's object says how the dispatch runs,
# so it is the release and dev presets' entry; on an object it cannot read it fails, never passes unchecked.
if(NOT PYCO_SCRIPT_VM_SWITCH_DISPATCH AND NOT MSVC AND CMAKE_BUILD_TYPE MATCHES "^(Release|RelWithDebInfo)$")
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    # The object's stamp, made each time the object is, so the check reads no object its files no longer make (08's
    # R20 trial).
    set(PYCO_SCRIPT_VM_STAMP "${CMAKE_CURRENT_BINARY_DIR}/pyco_script_vm_object.stamp")
    add_custom_command(
        OUTPUT "${PYCO_SCRIPT_VM_STAMP}"
        COMMAND "${Python3_EXECUTABLE}" -I "${PROJECT_SOURCE_DIR}/tools/verification/dispatch_check.py" --write-stamp
            "$<TARGET_OBJECTS:pyco-script-vm>" "${PYCO_SCRIPT_VM_STAMP}"
        DEPENDS pyco-script-vm "$<TARGET_OBJECTS:pyco-script-vm>" "${PROJECT_SOURCE_DIR}/tools/verification/dispatch_check.py"
        COMMENT "Stamping the VM's object for the dispatch check"
        VERBATIM)
    # The VM that charges is held alike (plans/007-boundary 06), its count apart, which its charges keep in the frame.
    set(PYCO_SCRIPT_CHARGING_STAMP "${CMAKE_CURRENT_BINARY_DIR}/pyco_script_vm_charging_object.stamp")
    add_custom_command(
        OUTPUT "${PYCO_SCRIPT_CHARGING_STAMP}"
        COMMAND "${Python3_EXECUTABLE}" -I "${PROJECT_SOURCE_DIR}/tools/verification/dispatch_check.py" --write-stamp
            "$<TARGET_OBJECTS:pyco-script-vm-charging>" "${PYCO_SCRIPT_CHARGING_STAMP}"
        DEPENDS pyco-script-vm-charging "$<TARGET_OBJECTS:pyco-script-vm-charging>" "${PROJECT_SOURCE_DIR}/tools/verification/dispatch_check.py"
        COMMENT "Stamping the charging VM's object for the dispatch check"
        VERBATIM)
    add_custom_target(pyco-script-vm-stamp ALL DEPENDS "${PYCO_SCRIPT_VM_STAMP}" "${PYCO_SCRIPT_CHARGING_STAMP}")
    # On release the dispatches through a copy of pc are bounded (08 R20, AQ272): 9 at dd85112 and at 08-1, 245 when a
    # handler's edge moved the register allocator; 24 holds the first and refuses the second by a wide margin.
    # The charging VM's are bounded on each, ten past its figures of 007/06-3: 4 on dev and 13 on release, where the
    # run's VM has 12 and 14. They moved there once, from 2 on release, when its steps went to a register, as the run's
    # are held, and its work stayed in the counter: a design ruled and measured (1.17 of the run's VM at the median).
    # A later rise is read again for its cause, and not given ten more.
    set(PYCO_SCRIPT_COPIED_MOST "")
    set(PYCO_SCRIPT_CHARGING_COPIED_MOST "--copied-most=14")
    if(CMAKE_BUILD_TYPE STREQUAL "Release")
        set(PYCO_SCRIPT_COPIED_MOST "--copied-most=24")
        set(PYCO_SCRIPT_CHARGING_COPIED_MOST "--copied-most=23")
    endif()
    add_test(NAME pyco-script-dispatch-check
        COMMAND "${Python3_EXECUTABLE}" -I "${PROJECT_SOURCE_DIR}/tools/verification/dispatch_check.py"
            "--stamp=${PYCO_SCRIPT_VM_STAMP}" ${PYCO_SCRIPT_COPIED_MOST} "$<TARGET_OBJECTS:pyco-script-vm>" "${PROJECT_SOURCE_DIR}/pyco-script/src/bytecode/opcodes.inc")
    add_test(NAME pyco-script-charging-dispatch-check
        COMMAND "${Python3_EXECUTABLE}" -I "${PROJECT_SOURCE_DIR}/tools/verification/dispatch_check.py"
            "--stamp=${PYCO_SCRIPT_CHARGING_STAMP}" ${PYCO_SCRIPT_CHARGING_COPIED_MOST} "$<TARGET_OBJECTS:pyco-script-vm-charging>" "${PROJECT_SOURCE_DIR}/pyco-script/src/bytecode/opcodes.inc")
    # The hot handlers' calls, stack accesses and adrps held to dd85112's figures (AQ301,
    # tools/verification/handler_check.py, its table handler_table.txt). Release alone: dev's handlers hold its asserts'
    # code, whose figures move with any assert added.
    if(CMAKE_BUILD_TYPE STREQUAL "Release")
        add_test(NAME pyco-script-handler-check
            COMMAND "${Python3_EXECUTABLE}" -I "${PROJECT_SOURCE_DIR}/tools/verification/handler_check.py"
                "--stamp=${PYCO_SCRIPT_VM_STAMP}" "$<TARGET_OBJECTS:pyco-script-vm>" "${PROJECT_SOURCE_DIR}/pyco-script/src/bytecode/opcodes.inc"
                "${PROJECT_SOURCE_DIR}/tools/verification/handler_table.txt")
    endif()
endif()

# Every rule of the bytecode verifier held (005/11 R5, tools/verification/rule_check.py): expected by an aimed kind of
# the bytecode fuzz or named by a case of the bytecode suite, read from the sources at each run, so a rule added with
# neither fails here; and the tool's self-test, a planted rule held by neither refused. Where Python is found.
find_package(Python3 COMPONENTS Interpreter)
if(Python3_FOUND AND PYCO_SCRIPT_LLDB)
    # Every row a benchmark kernel's inner loop runs is in the hot handlers' table, with the kernels that run it (AQ303,
    # tools/verification/handler_rows.py over tools/kernel_listing.cpp's listing), so a kernel added or changed brings
    # its rows into the table in the same cut. The listing is the optimized bytecode, the same in every build, so every
    # preset holds it (006/05-2: on release alone, two kernels' new bytecode was found by the cut).
    add_test(NAME pyco-script-handler-rows
        COMMAND "${Python3_EXECUTABLE}" -I "${PROJECT_SOURCE_DIR}/tools/verification/handler_rows.py"
            "--lldb=${PYCO_SCRIPT_LLDB}" "$<TARGET_FILE:pyco-script-kernel-listing>" "${PROJECT_SOURCE_DIR}/benchmarks"
            "${PROJECT_SOURCE_DIR}/tools/verification/handler_table.txt")
endif()
# The library names no directory of the machine that built it (AQ759), where no debug information does: read on a build
# without any, beside a test's own program, which does name it.
if(CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU" AND CMAKE_BUILD_TYPE MATCHES "^(Release|MinSizeRel)$")
    add_test(NAME pyco-script-library-names-no-directory
        COMMAND "${CMAKE_COMMAND}"
            "-DLIBRARY=$<TARGET_FILE:pyco_script>"
            "-DROOT=${PROJECT_SOURCE_DIR}"
            "-DCONTROL=$<TARGET_FILE:pyco-script-core-tests>"
            -P "${PROJECT_SOURCE_DIR}/cmake/pyco_script_path_check.cmake")
endif()

# The C header, by a host in C (plans/007-boundary 08). C is asked for here, where the tests are built, so a project
# that embeds the library alone needs no C compiler of CMake's.
enable_language(C)

# A host in C is linked as a C project links one: by the C compiler, over the library's file alone, so a symbol of a C++
# runtime that slipped into the library fails the build (AQ778). The library by its target would not do, since CMake
# then adds the C++ runtime by itself. What the sanitizers, the coverage and the fuzzer add is C++, and links as that.
function(pyco_script_link_as_c target)
    target_include_directories(${target} PRIVATE "$<TARGET_PROPERTY:pyco_script,INTERFACE_INCLUDE_DIRECTORIES>")
    if(PYCO_SCRIPT_SANITIZE OR PYCO_SCRIPT_COVERAGE OR PYCO_SCRIPT_FUZZ OR MSVC)
        set_target_properties(${target} PROPERTIES LINKER_LANGUAGE CXX)
        target_link_libraries(${target} PRIVATE pyco_script)
    else()
        set_target_properties(${target} PROPERTIES LINKER_LANGUAGE C)
        target_link_libraries(${target} PRIVATE "$<TARGET_FILE:pyco_script>")
        add_dependencies(${target} pyco_script)
    endif()
endfunction()
add_subdirectory(c)

# The README held to the library (plans/007-boundary 07-2): each program of the language in it compiled and run, with
# what its last line says it returns, and its two reports, by tests/readme/readme.cpp; its C++ program, cut out of it at
# every build and built as a host's own, with the block under it for what it prints; and a README with each of those
# broken once, which the check refuses by its lines.
add_executable(pyco-script-readme-check readme/readme.cpp)
target_link_libraries(pyco-script-readme-check PRIVATE pyco_script)
pyco_script_configure_target(pyco-script-readme-check)
add_test(NAME pyco-script-readme-modules
    COMMAND "${CMAKE_COMMAND}" "-DREADME=${PROJECT_SOURCE_DIR}/README.md" "-DMODULES=${PYCO_SCRIPT_MODULES}"
        -P "${PROJECT_SOURCE_DIR}/cmake/pyco_script_readme_modules.cmake")
add_test(NAME pyco-script-readme-programs
    COMMAND pyco-script-readme-check "${PROJECT_SOURCE_DIR}/README.md" "${CMAKE_CURRENT_SOURCE_DIR}/readme/type_error.pyco" "${CMAKE_CURRENT_SOURCE_DIR}/readme/division.pyco")
set(readme_host "${CMAKE_CURRENT_BINARY_DIR}/readme/readme_host.cpp")
set(readme_prints "${CMAKE_CURRENT_BINARY_DIR}/readme/readme_host.txt")
add_custom_command(
    OUTPUT "${readme_host}" "${readme_prints}"
    COMMAND "${CMAKE_COMMAND}" "-DREADME=${PROJECT_SOURCE_DIR}/README.md" "-DHOST=${readme_host}" "-DPRINTS=${readme_prints}"
        -P "${PROJECT_SOURCE_DIR}/cmake/pyco_script_readme_host.cmake"
    DEPENDS "${PROJECT_SOURCE_DIR}/README.md" "${PROJECT_SOURCE_DIR}/cmake/pyco_script_readme_host.cmake"
    COMMENT "Cutting the README's C++ program out of it"
    VERBATIM)
# And its C program, which prints what the C++ one does.
set(readme_c_host "${CMAKE_CURRENT_BINARY_DIR}/readme/readme_c_host.c")
set(readme_c_prints "${CMAKE_CURRENT_BINARY_DIR}/readme/readme_c_host.txt")
add_custom_command(
    OUTPUT "${readme_c_host}" "${readme_c_prints}"
    COMMAND "${CMAKE_COMMAND}" "-DREADME=${PROJECT_SOURCE_DIR}/README.md" "-DHOST=${readme_c_host}" "-DPRINTS=${readme_c_prints}" -DKIND=c
        -P "${PROJECT_SOURCE_DIR}/cmake/pyco_script_readme_host.cmake"
    DEPENDS "${PROJECT_SOURCE_DIR}/README.md" "${PROJECT_SOURCE_DIR}/cmake/pyco_script_readme_host.cmake"
    COMMENT "Cutting the README's C program out of it"
    VERBATIM)
add_executable(pyco-script-readme-c-host "${readme_c_host}")
set_target_properties(pyco-script-readme-c-host PROPERTIES C_STANDARD 99 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
pyco_script_link_as_c(pyco-script-readme-c-host)
pyco_script_configure_host(pyco-script-readme-c-host)
add_test(NAME pyco-script-readme-c-host
    COMMAND "${CMAKE_COMMAND}"
        "-DPROGRAM=$<TARGET_FILE:pyco-script-readme-c-host>"
        "-DEXPECTED=${readme_c_prints}"
        "-DDEBUGGER=${PYCO_SCRIPT_LLDB}"
        -P "${PROJECT_SOURCE_DIR}/cmake/pyco_script_compare_output.cmake")
add_executable(pyco-script-readme-host "${readme_host}")
target_link_libraries(pyco-script-readme-host PRIVATE pyco_script)
pyco_script_configure_host(pyco-script-readme-host)
add_test(NAME pyco-script-readme-host
    COMMAND "${CMAKE_COMMAND}"
        "-DPROGRAM=$<TARGET_FILE:pyco-script-readme-host>"
        "-DEXPECTED=${readme_prints}"
        "-DDEBUGGER=${PYCO_SCRIPT_LLDB}"
        -P "${PROJECT_SOURCE_DIR}/cmake/pyco_script_compare_output.cmake")
add_test(NAME pyco-script-readme-refuses-what-differs
    COMMAND "${CMAKE_COMMAND}"
        "-DPROGRAM=$<TARGET_FILE:pyco-script-readme-check>"
        "-DARGUMENTS=${CMAKE_CURRENT_SOURCE_DIR}/readme/planted.md;${CMAKE_CURRENT_SOURCE_DIR}/readme/division.pyco"
        "-DEXPECTED=${CMAKE_CURRENT_SOURCE_DIR}/readme/planted.txt"
        -DEXPECTED_EXIT=1
        "-DDEBUGGER=${PYCO_SCRIPT_LLDB}"
        -P "${PROJECT_SOURCE_DIR}/cmake/pyco_script_compare_output.cmake")
# The sets of programs whose answers were worked out apart from the compiler (tests/answers/answers.py,
# plans/007-boundary 07-1): the host that compiles and runs them, over pyco_script.h alone, and an entry for each set, a
# file of the folder that isn't the runner's own, named by its path, which ctest_carry.py reads with what it imports. A
# set added to the folder gets its entry at the next build.
add_executable(pyco-script-answers-host answers/host.cpp)
if(PYCO_SCRIPT_SANITIZE AND NOT MSVC)
    target_sources(pyco-script-answers-host PRIVATE test/sanitizer_options.cpp)
endif()
target_link_libraries(pyco-script-answers-host PRIVATE pyco_script)
pyco_script_configure_target(pyco-script-answers-host)
if(Python3_FOUND)
    set(answers_run "${Python3_EXECUTABLE}" -I "${CMAKE_CURRENT_SOURCE_DIR}/answers/answers.py")
    set(answers_host "--host=$<TARGET_FILE:pyco-script-answers-host>")
    if(PYCO_SCRIPT_LLDB)
        list(APPEND answers_host "--lldb=${PYCO_SCRIPT_LLDB}")
    endif()
    file(GLOB answers_sets CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/answers/*.py" "${CMAKE_CURRENT_SOURCE_DIR}/answers/*.txt")
    foreach(set_file IN LISTS answers_sets)
        get_filename_component(name "${set_file}" NAME_WE)
        if(NOT name MATCHES "^(answers|program)$")
            string(REPLACE "_" "-" entry "pyco-script-answers-${name}")
            add_test(NAME ${entry} COMMAND ${answers_run} "${set_file}" ${answers_host} "--into=${CMAKE_CURRENT_BINARY_DIR}/answers/${name}")
            set_tests_properties(${entry} PROPERTIES TIMEOUT 1800)
        endif()
    endforeach()
    add_test(NAME pyco-script-answers-self-test COMMAND ${answers_run} --self-test ${answers_host} "--into=${CMAKE_CURRENT_BINARY_DIR}/answers/self-test")
    set_tests_properties(pyco-script-answers-self-test PROPERTIES TIMEOUT 120)
endif()
if(Python3_FOUND)
    add_test(NAME pyco-script-rules-held COMMAND "${Python3_EXECUTABLE}" -I "${PROJECT_SOURCE_DIR}/tools/verification/rule_check.py" "${PROJECT_SOURCE_DIR}")
    add_test(NAME pyco-script-rules-held-self-test COMMAND "${Python3_EXECUTABLE}" -I "${PROJECT_SOURCE_DIR}/tools/verification/rule_check.py" --self-test)
    # Every label and note the diagnostics' catalogue promises, held by a case (006/05 R13, label_check.py): read from
    # the cases' expected texts at each run, what they can't show listed in tests/diagnostics/labels_unread.txt; and the
    # tool's self-test, each way to fail planted.
    add_test(NAME pyco-script-labels-held COMMAND "${Python3_EXECUTABLE}" -I "${PROJECT_SOURCE_DIR}/tools/verification/label_check.py" "${PROJECT_SOURCE_DIR}")
    add_test(NAME pyco-script-labels-held-self-test COMMAND "${Python3_EXECUTABLE}" -I "${PROJECT_SOURCE_DIR}/tools/verification/label_check.py" --self-test)
    # The work charge's measure (006/05 R15, charge_measure.py), which is run by hand: its reader, its final check and
    # its driver on written output and a planted machine, and its trace's edits and its recorder on the tree's own
    # files, so a change to the VM's charges that the tool can't follow fails here, not when they are next recorded.
    add_test(NAME pyco-script-charge-measure-self-test COMMAND "${Python3_EXECUTABLE}" -I "${PROJECT_SOURCE_DIR}/tools/verification/charge_measure.py" self-test "${PROJECT_SOURCE_DIR}")
    # The charging VM's second list (plans/006-abstraction 04 R25, R26, R28): every line the two objects of vm.cpp
    # differ by is a form where it may stand, a helper that only reads, or a block R25 names; and the tool's self-test,
    # a misuse of each form and each rule planted and refused.
    add_test(NAME pyco-script-charging-lines COMMAND "${Python3_EXECUTABLE}" -I "${PROJECT_SOURCE_DIR}/tools/verification/charging_lines.py"
             "${PROJECT_SOURCE_DIR}/pyco-script/src/vm/vm.cpp" "${PROJECT_SOURCE_DIR}/pyco-script/src/vm/vm.h")
    add_test(NAME pyco-script-charging-lines-self-test COMMAND "${Python3_EXECUTABLE}" -I "${PROJECT_SOURCE_DIR}/tools/verification/charging_lines.py" --self-test)
    # The cut tool's run-token comparison (R25, R28): its plants held or refused, in copies of the tree's vm.cpp.
    add_test(NAME pyco-script-run-tokens-self-test COMMAND "${Python3_EXECUTABLE}" -I "${PROJECT_SOURCE_DIR}/tools/verification/run_tokens.py" --self-test
             "${PROJECT_SOURCE_DIR}" "${CMAKE_CURRENT_BINARY_DIR}/run_tokens_self_test")
    # The scratch link's self-test (scratch_link.py, 007/01): nothing written in the tree a link line came from, and
    # every option of it that may write there refused.
    add_test(NAME pyco-script-scratch-link-self-test COMMAND "${Python3_EXECUTABLE}" -I "${PROJECT_SOURCE_DIR}/tools/verification/scratch_link.py" self-test)
endif()

# The runner's failure path, end to end: a deliberately failing case must end the real process with exit code 1 and
# report the case, the file and the line. A script checks it rather than WILL_FAIL, which would pass on any nonzero
# exit, a usage error or a crash included.
add_test(NAME pyco-script-runner-reports-a-failure
    COMMAND "${CMAKE_COMMAND}"
        "-DBINARY=$<TARGET_FILE:pyco-script-runner-tests>"
        -DARGUMENT=--deliberate-failure
        -DEXPECTED_EXIT=1
        "-DEXPECTED_OUTPUT_1=FAIL deliberate_failure .*run_tests.cpp:[0-9]+: false"
        "-DEXPECTED_OUTPUT_2=pyco-script-runner-tests: 1 cases, 1 checks, 1 failed"
        "-DDEBUGGER=${PYCO_SCRIPT_LLDB}"
        -P "${PROJECT_SOURCE_DIR}/cmake/pyco_script_expect_run.cmake")

# The per-case limit, end to end: a case that never ends, under `--case-seconds=1`, must end the real process with exit
# code 1 and its FAIL line, the summary line never reached.
add_test(NAME pyco-script-runner-ends-a-case-past-its-limit
    COMMAND "${CMAKE_COMMAND}"
        "-DBINARY=$<TARGET_FILE:pyco-script-runner-tests>"
        -DARGUMENT=--deliberate-hang
        -DEXPECTED_EXIT=1
        "-DEXPECTED_OUTPUT_1=FAIL deliberate_hang: past its 1 s limit"
        "-DEXPECTED_OUTPUT_2=pyco-script-runner-tests: case deliberate_hang passed its time limit, so the run ends"
        "-DFORBIDDEN_OUTPUT=cases, [0-9]+ checks"
        "-DDEBUGGER=${PYCO_SCRIPT_LLDB}"
        -P "${PROJECT_SOURCE_DIR}/cmake/pyco_script_expect_run.cmake")

# The per-case allocation limit, end to end (AQ101): a case allocating without end, under `--case-bytes=1048576`, must
# have its allocations refused there, and fail with its FAIL line and exit code 1, the summary reached.
add_test(NAME pyco-script-runner-refuses-a-case-past-its-bytes
    COMMAND "${CMAKE_COMMAND}"
        "-DBINARY=$<TARGET_FILE:pyco-script-runner-tests>"
        -DARGUMENT=--deliberate-hoard
        -DEXPECTED_EXIT=1
        "-DEXPECTED_OUTPUT_1=FAIL deliberate_hoard: past its 1048576 bytes .--case-bytes=N., [0-9]+ allocations refused"
        "-DEXPECTED_OUTPUT_2=pyco-script-runner-tests: 1 cases, 1 checks, 1 failed"
        "-DDEBUGGER=${PYCO_SCRIPT_LLDB}"
        -P "${PROJECT_SOURCE_DIR}/cmake/pyco_script_expect_run.cmake")

# A run nested in a case, its output captured, ending the process past its own limit (AQ54): the end said on the real
# standard output, which a nested run's capture would otherwise swallow, so the process never ends silently.
add_test(NAME pyco-script-runner-ends-a-nested-run-aloud
    COMMAND "${CMAKE_COMMAND}"
        "-DBINARY=$<TARGET_FILE:pyco-script-runner-tests>"
        -DARGUMENT=--deliberate-nested-hang
        -DEXPECTED_EXIT=1
        "-DEXPECTED_OUTPUT_1=FAIL nested_hang: past its 1 s limit"
        "-DEXPECTED_OUTPUT_2=nested: case nested_hang passed its time limit, so the run ends"
        "-DFORBIDDEN_OUTPUT=cases, [0-9]+ checks"
        "-DDEBUGGER=${PYCO_SCRIPT_LLDB}"
        -P "${PROJECT_SOURCE_DIR}/cmake/pyco_script_expect_run.cmake")

# A case that only waits, under the same limit: it uses no processor time, so the wall clock's bound ends it, 4 s in.
add_test(NAME pyco-script-runner-ends-a-case-that-only-waits
    COMMAND "${CMAKE_COMMAND}"
        "-DBINARY=$<TARGET_FILE:pyco-script-runner-tests>"
        -DARGUMENT=--deliberate-wait
        -DEXPECTED_EXIT=1
        "-DEXPECTED_OUTPUT_1=FAIL deliberate_wait: past its 1 s limit, after 0[.][0-9] s of the processor and [0-9]+[.][0-9] s of the clock"
        "-DEXPECTED_OUTPUT_2=pyco-script-runner-tests: case deliberate_wait passed its time limit, so the run ends"
        "-DFORBIDDEN_OUTPUT=cases, [0-9]+ checks"
        "-DDEBUGGER=${PYCO_SCRIPT_LLDB}"
        -P "${PROJECT_SOURCE_DIR}/cmake/pyco_script_expect_run.cmake")

# The per-case limit's unit and what it counts, held from outside the run (AQ54): a case that works 100 ms and sleeps
# until 1.5 s of the clock have passed, under `--case-seconds=1`, passes, its summary reached.
add_test(NAME pyco-script-runner-keeps-a-case-inside-its-limit
    COMMAND "${CMAKE_COMMAND}"
        "-DBINARY=$<TARGET_FILE:pyco-script-runner-tests>"
        -DARGUMENT=--deliberate-slow
        -DEXPECTED_EXIT=0
        "-DEXPECTED_OUTPUT_1=pyco-script-runner-tests: 1 cases, 1 checks, 0 failed"
        "-DFORBIDDEN_OUTPUT=past its|FAIL"
        "-DDEBUGGER=${PYCO_SCRIPT_LLDB}"
        -P "${PROJECT_SOURCE_DIR}/cmake/pyco_script_expect_run.cmake")

# lldb (PYCO_SCRIPT_LLDB) is found at the top level, which sets the launcher for the entries that run a target.
# The launcher itself (AQ118): it ends as its program ended, 0, 1, or 134 for a trap, and leaves no copy and no process
# behind (cmake/pyco_script_launcher_check.cmake).
if(PYCO_SCRIPT_LLDB)
    add_test(NAME pyco-script-launcher-ends-as-its-program-did
        COMMAND "${CMAKE_COMMAND}"
            "-DLAUNCHER=${PROJECT_SOURCE_DIR}/cmake/pyco_script_test_launcher.cmake"
            "-DDEBUGGER=${PYCO_SCRIPT_LLDB}"
            "-DRUNNER=$<TARGET_FILE:pyco-script-runner-tests>"
            "-DCORE=$<TARGET_FILE:pyco-script-core-tests>"
            "-DASSERTS=${PYCO_SCRIPT_ASSERTS}"
            -P "${PROJECT_SOURCE_DIR}/cmake/pyco_script_launcher_check.cmake")
    set_tests_properties(pyco-script-launcher-ends-as-its-program-did PROPERTIES TIMEOUT 240)
endif()
# The fuzzer's hang bound (plans/003 10 R19): the planted hang never returns, the watchdog ends the process past its
# bound, and the mapped file holds the input (cmake/pyco_script_fuzzer_hang.cmake). Nothing traps, so it runs on every
# preset.
add_test(NAME pyco-script-fuzzer-hang-ends-its-input
    COMMAND "${CMAKE_COMMAND}"
        "-DBINARY=$<TARGET_FILE:pyco-script-fuzzer-tests>"
        "-DWORK=${CMAKE_CURRENT_BINARY_DIR}/fuzzer-hang"
        "-DDEBUGGER=${PYCO_SCRIPT_LLDB}"
        -P "${PROJECT_SOURCE_DIR}/cmake/pyco_script_fuzzer_hang.cmake")
# R17: a run is a function of its seed and the binary alone, three processes printing alike input for input, one under
# lldb where there is one, whose layout is unrandomized: the planted targets, and the spec suite's two over the library
# (cmake/pyco_script_fuzzer_seeded.cmake). Only the fuzz preset's engine has the feedback a load address could steer.
# The long runs' modes end to end (R21): two short runs writing their corpora, merged across them and replayed
# (cmake/pyco_script_fuzz_long_runs.cmake). On the fuzz preset, where the merge has the coverage to keep by.
if(PYCO_SCRIPT_FUZZ)
    add_test(NAME pyco-script-spec-long-run-modes
        COMMAND "${CMAKE_COMMAND}"
            "-DBINARY=$<TARGET_FILE:pyco-script-spec-tests>"
            "-DWORK=${CMAKE_CURRENT_BINARY_DIR}/long-run-modes"
            "-DDEBUGGER=${PYCO_SCRIPT_LLDB}"
            -P "${PROJECT_SOURCE_DIR}/cmake/pyco_script_fuzz_long_runs.cmake")
endif()
if(PYCO_SCRIPT_FUZZ)
    foreach(target planted keyword blocks sources)
        set(program pyco-script-spec-tests)
        if(target MATCHES "^(planted|keyword)$")
            set(program pyco-script-fuzzer-tests)
        endif()
        add_test(NAME pyco-script-fuzzer-runs-are-the-seeds-${target}
            COMMAND "${CMAKE_COMMAND}" "-DSEEDED=${target}" "-DBINARY=$<TARGET_FILE:${program}>" "-DDEBUGGER=${PYCO_SCRIPT_LLDB}" -P "${PROJECT_SOURCE_DIR}/cmake/pyco_script_fuzzer_seeded.cmake")
        set_tests_properties(pyco-script-fuzzer-runs-are-the-seeds-${target} PROPERTIES TIMEOUT 330)
    endforeach()
    # Each a hang guard past the script's own, three runs' limits: the sources' three times the 1,045 s all four took
    # together on 006-05-3's bytes, beside two other runs; the others take under half a minute each.
    set_tests_properties(pyco-script-fuzzer-runs-are-the-seeds-sources PROPERTIES TIMEOUT 3180)
endif()
# The reducer keeps a failure's own signature: the planted two-way target's input, which fails as A, reduced to the 20
# bytes that still fail as A, not to the one that fails as B (cmake/pyco_script_fuzzer_reduction.cmake).
if(PYCO_SCRIPT_LLDB)
    add_test(NAME pyco-script-fuzzer-reduction-keeps-its-failure
        COMMAND "${CMAKE_COMMAND}"
            "-DBINARY=$<TARGET_FILE:pyco-script-fuzzer-tests>"
            "-DWORK=${CMAKE_CURRENT_BINARY_DIR}/fuzzer-reduction"
            "-DDEBUGGER=${PYCO_SCRIPT_LLDB}"
            -P "${PROJECT_SOURCE_DIR}/cmake/pyco_script_fuzzer_reduction.cmake")
endif()
# The fuzzer's mapped file, end to end (R19): the planted crash's target traps on its first input under lldb, the
# mapped file holds that input, and the reducer, each candidate replayed under lldb in a process of its own, shrinks it
# to the pattern alone (cmake/pyco_script_fuzzer_crash.cmake).
if(PYCO_SCRIPT_LLDB)
    add_test(NAME pyco-script-fuzzer-crash-leaves-its-input
        COMMAND "${CMAKE_COMMAND}"
            "-DBINARY=$<TARGET_FILE:pyco-script-fuzzer-tests>"
            "-DWORK=${CMAKE_CURRENT_BINARY_DIR}/fuzzer-crash"
            "-DDEBUGGER=${PYCO_SCRIPT_LLDB}"
            -P "${PROJECT_SOURCE_DIR}/cmake/pyco_script_fuzzer_crash.cmake")
endif()
# The runner's fresh seeds, end to end (AQ48): four processes started one after another within milliseconds each draw a
# seed of their own (cmake/pyco_script_fresh_seeds.cmake).
add_test(NAME pyco-script-runner-draws-fresh-seeds
    COMMAND "${CMAKE_COMMAND}" "-DBINARY=$<TARGET_FILE:pyco-script-runner-tests>" "-DDEBUGGER=${PYCO_SCRIPT_LLDB}" -P "${PROJECT_SOURCE_DIR}/cmake/pyco_script_fresh_seeds.cmake")

# The configurations whose builds compile asserts in, where a multi-configuration generator decides them by
# configuration (AQ509): every entry that expects an assert's report runs there alone. Empty otherwise, so the entries
# run in the build's one.
set(PYCO_SCRIPT_ASSERT_CONFIGURATIONS)
if(PYCO_SCRIPT_ASSERTS_BY_CONFIGURATION)
    set(PYCO_SCRIPT_ASSERT_CONFIGURATIONS CONFIGURATIONS Debug RelWithDebInfo)
endif()
# A failing PYCO_SCRIPT_ASSERT, end to end, in the builds that compile asserts in: one line naming the file, the line,
# the condition and the message, then a trap, with the backtrace lldb prints after it reaching the assert's caller.
if(PYCO_SCRIPT_ASSERTS AND PYCO_SCRIPT_LLDB)
    add_test(NAME pyco-script-assert-reports-and-traps ${PYCO_SCRIPT_ASSERT_CONFIGURATIONS}
        COMMAND "${CMAKE_COMMAND}"
            "-DBINARY=$<TARGET_FILE:pyco-script-core-tests>"
            -DARGUMENT=--deliberate-assert
            "-DDEBUGGER=${PYCO_SCRIPT_LLDB}"
            "-DEXPECTED_OUTPUT_1=PYCO_SCRIPT_ASSERT failed: [^:]*run_tests.cpp:[0-9]+: argument_count < 0: this assert fails on purpose"
            "-DEXPECTED_OUTPUT_2=stop reason = "
            "-DEXPECTED_OUTPUT_3=frame #1: .*_deliberate_assert" # frame #1 exists only once the backtrace has run
            -DEXPECTED_EXIT=stopped
            -P "${PROJECT_SOURCE_DIR}/cmake/pyco_script_expect_run.cmake")
    set_tests_properties(pyco-script-assert-reports-and-traps PROPERTIES TIMEOUT 120)
endif()

# The containers' asserts, end to end, as the row above: `--deliberate-<what>` must report `report` and trap, with
# `caller` on the stack. The frame is not #0, so it shows only once lldb's backtrace has run.
function(pyco_script_add_container_assert_row name what report caller)
    add_test(NAME ${name} ${PYCO_SCRIPT_ASSERT_CONFIGURATIONS}
        COMMAND "${CMAKE_COMMAND}"
            "-DBINARY=$<TARGET_FILE:pyco-script-core-tests>"
            -DARGUMENT=--deliberate-${what}
            "-DDEBUGGER=${PYCO_SCRIPT_LLDB}"
            "-DEXPECTED_OUTPUT_1=${report}"
            "-DEXPECTED_OUTPUT_2=stop reason = "
            "-DEXPECTED_OUTPUT_3=frame #[1-9][0-9]*: .*${caller}"
            -DEXPECTED_EXIT=stopped
            -P "${PROJECT_SOURCE_DIR}/cmake/pyco_script_expect_run.cmake")
    set_tests_properties(${name} PROPERTIES TIMEOUT 120)
endfunction()
if(PYCO_SCRIPT_ASSERTS AND PYCO_SCRIPT_LLDB)
    # The diagnostics builder's assert that one fix's edits never overlap (plans/003 01 R2), the same way.
    add_test(NAME pyco-script-fix-edits-never-overlap ${PYCO_SCRIPT_ASSERT_CONFIGURATIONS}
        COMMAND "${CMAKE_COMMAND}"
            "-DBINARY=$<TARGET_FILE:pyco-script-diagnostics-tests>"
            -DARGUMENT=--deliberate-overlapping-edits
            "-DDEBUGGER=${PYCO_SCRIPT_LLDB}"
            "-DEXPECTED_OUTPUT_1=PYCO_SCRIPT_ASSERT failed: [^:]*list.cpp:[0-9]+: .*: the edits of one fix never overlap"
            "-DEXPECTED_OUTPUT_2=stop reason = "
            "-DEXPECTED_OUTPUT_3=frame #[1-9][0-9]*: .*_deliberate_overlapping_edits"
            -DEXPECTED_EXIT=stopped
            -P "${PROJECT_SOURCE_DIR}/cmake/pyco_script_expect_run.cmake")
    set_tests_properties(pyco-script-fix-edits-never-overlap PROPERTIES TIMEOUT 120)
    # The IR builder's assert that a suffix another follows has its type recorded (AQ294): a construction read through
    # a selector, its record cleared, reports and traps; without asserts, an_unrecorded_suffix_is_refused holds the
    # refusal.
    add_test(NAME pyco-script-builder-asserts-a-recorded-suffix ${PYCO_SCRIPT_ASSERT_CONFIGURATIONS}
        COMMAND "${CMAKE_COMMAND}"
            "-DBINARY=$<TARGET_FILE:pyco-script-ir-tests>"
            -DARGUMENT=--deliberate-unrecorded-suffix
            "-DDEBUGGER=${PYCO_SCRIPT_LLDB}"
            "-DEXPECTED_OUTPUT_1=PYCO_SCRIPT_ASSERT failed: [^:]*builder.cpp:[0-9]+: last: a suffix another follows has its type recorded at its arguments \\(AQ294\\)"
            "-DEXPECTED_OUTPUT_2=stop reason = "
            "-DEXPECTED_OUTPUT_3=frame #[1-9][0-9]*: .*_vector_made_values"
            -DEXPECTED_EXIT=stopped
            -P "${PROJECT_SOURCE_DIR}/cmake/pyco_script_expect_run.cmake")
    set_tests_properties(pyco-script-builder-asserts-a-recorded-suffix PROPERTIES TIMEOUT 120)
    pyco_script_add_container_assert_row(pyco-script-at-checks-bounds out-of-bounds
        "PYCO_SCRIPT_ASSERT failed: [^:]*containers.h:[0-9]+: index < array->count: an index inside the array" _deliberate_out_of_bounds)
    # The VM's debug net (plans/003 09 R12, AQ15): a verified block changed in place, so the assert for what changed
    # reports and traps in the VM's run, an impossible code in either dispatch, whichever the build has. A handler's
    # assert is reported where its macro expands, in vm.cpp or opcodes.inc. The run has that one argument, so `_execute`
    # under the assert, or under the check it called, says where it stopped; a debugger's walk past it is another
    # matter (AQ796).
    function(pyco_script_add_vm_assert_row name what report)
        add_test(NAME ${name} ${PYCO_SCRIPT_ASSERT_CONFIGURATIONS}
            COMMAND "${CMAKE_COMMAND}"
                "-DBINARY=$<TARGET_FILE:pyco-script-vm-tests>"
                -DARGUMENT=--deliberate-${what}
                "-DDEBUGGER=${PYCO_SCRIPT_LLDB}"
                "-DEXPECTED_OUTPUT_1=PYCO_SCRIPT_ASSERT failed: [^:]*(vm.cpp|opcodes.inc):[0-9]+: .*: ${report}"
                "-DEXPECTED_OUTPUT_2=stop reason = "
                "-DEXPECTED_OUTPUT_3=frame #[12]: .*vm::_execute"
                -DEXPECTED_EXIT=stopped
                -P "${PROJECT_SOURCE_DIR}/cmake/pyco_script_expect_run.cmake")
        set_tests_properties(${name} PROPERTIES TIMEOUT 120)
    endfunction()
    pyco_script_add_vm_assert_row(pyco-script-vm-asserts-a-code-of-its-page unknown-code "a code of a row of its page")
    pyco_script_add_vm_assert_row(pyco-script-vm-asserts-an-extended-code-of-its-page unknown-extended-code "a code of a row of its page")
    pyco_script_add_vm_assert_row(pyco-script-vm-asserts-a-canonical-immediate noncanonical-immediate "an immediate canonical for its row's type")
    pyco_script_add_vm_assert_row(pyco-script-vm-asserts-a-canonical-result noncanonical-result "a returned value canonical for its result")
    pyco_script_add_container_assert_row(pyco-script-iteration-checks-changes change-during-iteration
        "PYCO_SCRIPT_ASSERT failed: [^:]*containers.h:[0-9]+: cursor->_modifications == map->_modifications: a hash map unchanged during its iteration"
        _deliberate_change_during_iteration)
    # The allocation wrappers' assert that a host's allocator keeps its half of the contract (AQ673).
    pyco_script_add_container_assert_row(pyco-script-allocation-checks-alignment misaligned-block
        "PYCO_SCRIPT_ASSERT failed: [^:]*allocator.cpp:[0-9]+: .*: an allocator gives a block aligned as it was asked to" _deliberate_misaligned_block)
endif()

# The tracking allocator's break_at, end to end: allocation 2 of `pyco-script-core-tests --deliberate-break-at` must
# report itself and trap with the allocation's caller on the stack, which is how a leak's allocation is found again. It
# traps, so it runs under lldb, as the assert row does.
# Without debug info (Release, MinSizeRel) the caller is inlined into main and has no name in the backtrace, so there
# the row only requires that the backtrace ran. Read by configuration, so a multi-configuration generator's builds each
# get their own (AQ509).
set(PYCO_SCRIPT_BREAK_AT_FRAME "$<IF:$<CONFIG:Release,MinSizeRel>,frame #1: ,frame #[0-9]+: .*_deliberate_break_at>")
if(PYCO_SCRIPT_LLDB)
    add_test(NAME pyco-script-break-at-traps
        COMMAND "${CMAKE_COMMAND}"
            "-DBINARY=$<TARGET_FILE:pyco-script-core-tests>"
            -DARGUMENT=--deliberate-break-at
            "-DDEBUGGER=${PYCO_SCRIPT_LLDB}"
            "-DEXPECTED_OUTPUT_1=pyco_script tracking allocator: break_at 2 reached"
            "-DEXPECTED_OUTPUT_2=stop reason = "
            "-DEXPECTED_OUTPUT_3=${PYCO_SCRIPT_BREAK_AT_FRAME}"
            -DEXPECTED_EXIT=stopped
            -P "${PROJECT_SOURCE_DIR}/cmake/pyco_script_expect_run.cmake")
    set_tests_properties(pyco-script-break-at-traps PROPERTIES TIMEOUT 120)
endif()

# The sanitizers' options as every suite sets them (test/sanitizer_options.cpp): help=1 makes each runtime print every
# option with its current value, and abort_on_error must read false, so a finding exits with status 1 rather than
# calling abort(), which on macOS would write a crash report. The description between the name and the value has no `C`.
if(PYCO_SCRIPT_SANITIZE AND NOT MSVC)
    foreach(sanitizer IN ITEMS ASAN UBSAN)
        add_test(NAME pyco-script-sanitizer-options-${sanitizer}
            COMMAND "${CMAKE_COMMAND}" -E env ${sanitizer}_OPTIONS=help=1
                "${CMAKE_COMMAND}"
                "-DBINARY=$<TARGET_FILE:pyco-script-core-tests>"
                -DARGUMENT=--list
                -DEXPECTED_EXIT=0
                "-DEXPECTED_OUTPUT_1=abort_on_error[^C]*Current Value: false"
                "-DFORBIDDEN_OUTPUT=abort_on_error[^C]*Current Value: true"
                "-DDEBUGGER=${PYCO_SCRIPT_LLDB}"
                -P "${PROJECT_SOURCE_DIR}/cmake/pyco_script_expect_run.cmake")
    endforeach()
    # The memory no block of ours holds, poisoned (pyco-script/src/internal.h, AQ586): the byte after a tracker's block,
    # after an arena's and after a frame's memory is read, each inside a block of malloc's, and the sanitizer stops
    # there. So is the one after a struct constant's place, which is a copy's in such a build (plans/006-abstraction 05
    # R16), and the one after an array's count where storage moves, which is where that room is closed (AQ592).
    set(pasts a-block an-arenas-block a-frame a-constants-place)
    if(PYCO_SCRIPT_MOVED_BELOW)
        list(APPEND pasts an-arrays-count)
    endif()
    foreach(past IN LISTS pasts)
        string(REPLACE "-" "_" past_function "${past}")
        set(past_suite pyco-script-core-tests)
        set(past_reported "AddressSanitizer: (use-after-poison|unknown-crash)") # the second beside a part in use
        if(past STREQUAL "a-frame" OR past STREQUAL "a-constants-place")
            set(past_suite pyco-script-vm-tests)
        elseif(past STREQUAL "an-arrays-count") # named by the redzone after the block, though it is inside
            set(past_reported "AddressSanitizer: .*is located 2 bytes inside of 8-byte region")
        endif()
        add_test(NAME pyco-script-a-read-past-${past}-is-stopped-on
            COMMAND "${CMAKE_COMMAND}"
                "-DBINARY=$<TARGET_FILE:${past_suite}>"
                -DARGUMENT=--deliberate-past-${past}
                "-DDEBUGGER=${PYCO_SCRIPT_LLDB}"
                "-DEXPECTED_OUTPUT_1=${past_reported}"
                "-DEXPECTED_OUTPUT_2=READ of size 1"
                "-DEXPECTED_OUTPUT_3=deliberate_past_${past_function}"
                "-DFORBIDDEN_OUTPUT=exited with status = 3"
                -P "${PROJECT_SOURCE_DIR}/cmake/pyco_script_expect_run.cmake")
        set_tests_properties(pyco-script-a-read-past-${past}-is-stopped-on PROPERTIES TIMEOUT 120)
    endforeach()
    if(PYCO_SCRIPT_MOVED_BELOW)
        # The preset's moving storage (core/containers.h, AQ561): a reference and a map's value held across a growth
        # each had room for are read freed, and the sanitizer stops there.
        foreach(held IN ITEMS reference value)
            add_test(NAME pyco-script-a-held-${held}-is-stopped-on
                COMMAND "${CMAKE_COMMAND}"
                    "-DBINARY=$<TARGET_FILE:pyco-script-core-tests>"
                    -DARGUMENT=--deliberate-held-${held}
                    "-DDEBUGGER=${PYCO_SCRIPT_LLDB}"
                    "-DEXPECTED_OUTPUT_1=AddressSanitizer: heap-use-after-free"
                    "-DEXPECTED_OUTPUT_2=READ of size 4"
                    "-DEXPECTED_OUTPUT_3=_deliberate_held_${held}"
                    "-DFORBIDDEN_OUTPUT=exited with status = 3"
                    -P "${PROJECT_SOURCE_DIR}/cmake/pyco_script_expect_run.cmake")
            set_tests_properties(pyco-script-a-held-${held}-is-stopped-on PROPERTIES TIMEOUT 120)
        endforeach()
    endif()
endif()

# The float tables' generator (tools/float_tables.cpp), built so it keeps compiling, and run to check that the committed
# pyco-script/src/core/float_tables.inc is exactly what it prints. The core suite recomputes every entry independently
# too.
add_executable(pyco-script-float-tables "${PROJECT_SOURCE_DIR}/tools/float_tables.cpp")
pyco_script_configure_target(pyco-script-float-tables)

# Each benchmark kernel's optimized bytecode as the runner compiles it (tools/kernel_listing.cpp), which
# tools/verification/handler_rows.py reads for the rows the kernels' inner loops run (AQ303). Built on every preset, so
# it keeps compiling; its ctest entry, pyco-script-handler-rows, is release's.
add_executable(pyco-script-kernel-listing "${PROJECT_SOURCE_DIR}/tools/kernel_listing.cpp" "${PROJECT_SOURCE_DIR}/benchmarks/hosted/hosted.cpp")
target_include_directories(pyco-script-kernel-listing PRIVATE "${PROJECT_SOURCE_DIR}/benchmarks")
target_link_libraries(pyco-script-kernel-listing PRIVATE pyco_script)
pyco_script_configure_target(pyco-script-kernel-listing)

# R7's measure for R24 (tools/constant_measure.cpp, plans/006-abstraction 04): a byte's and an element's rates against
# a loop's iteration, and the slowest constant of each candidate step limit. It times, so it runs alone at pressure
# level 1, by hand, through tools/verification/charge_measure.py (006/05 R15); never in ctest.
add_executable(pyco-script-constant-measure "${PROJECT_SOURCE_DIR}/tools/constant_measure.cpp")
target_link_libraries(pyco-script-constant-measure PRIVATE pyco_script)
# The file whose rates it holds each to a kind, by its text (AQ516).
target_compile_definitions(pyco-script-constant-measure PRIVATE "PYCO_SCRIPT_RATES_FILE=\"${PROJECT_SOURCE_DIR}/pyco-script/src/bytecode/charges.cpp\"")
pyco_script_configure_target(pyco-script-constant-measure)

# pyco-script-reference-check: the reference held to a file of results written apart from it, the auditor's format
# (tools/reference_check.cpp, plans/005-data 09 R19), run by hand on each cut over the auditor's files.
add_executable(pyco-script-reference-check "${PROJECT_SOURCE_DIR}/tools/reference_check.cpp")
target_link_libraries(pyco-script-reference-check PRIVATE pyco-script-reference)
pyco_script_configure_target(pyco-script-reference-check)

# The math tables' generator (tools/math_tables.cpp, plans/005-data 09 R3): core's float32 transcendentals' tables and
# constants, each from the reference; run to check the committed pyco-script/src/core/math_tables.inc is what it prints,
# and math_tables64.inc, the float64 transcendentals' (09-3), what it prints given `float64`.
add_executable(pyco-script-math-tables "${PROJECT_SOURCE_DIR}/tools/math_tables.cpp")
target_link_libraries(pyco-script-math-tables PRIVATE pyco-script-reference)
pyco_script_configure_target(pyco-script-math-tables)
add_test(NAME pyco-script-math-tables-match
    COMMAND "${CMAKE_COMMAND}"
        "-DPROGRAM=$<TARGET_FILE:pyco-script-math-tables>"
        "-DEXPECTED=${PROJECT_SOURCE_DIR}/pyco-script/src/core/math_tables.inc"
        "-DDEBUGGER=${PYCO_SCRIPT_LLDB}"
        -P "${PROJECT_SOURCE_DIR}/cmake/pyco_script_compare_output.cmake")
add_test(NAME pyco-script-math-tables-64-match
    COMMAND "${CMAKE_COMMAND}"
        "-DPROGRAM=$<TARGET_FILE:pyco-script-math-tables>"
        "-DARGUMENTS=float64"
        "-DEXPECTED=${PROJECT_SOURCE_DIR}/pyco-script/src/core/math_tables64.inc"
        "-DDEBUGGER=${PYCO_SCRIPT_LLDB}"
        -P "${PROJECT_SOURCE_DIR}/cmake/pyco_script_compare_output.cmake")

# The exhaustive run (tools/exhaustive.cpp, plans/005-data 09 R3, Q7, R21): a correctly rounded float32 function of
# core against the reference over every float32 input (the full run, the evaluation alone), and its rows run, which
# holds the function's table to exactly the undecided inputs. Run by tools/verification/exhaustive.py on release, in a
# gate group of its own, which builds this target first and keeps the record each cut is held by (R20).
add_executable(pyco-script-exhaustive "${PROJECT_SOURCE_DIR}/tools/exhaustive.cpp")
target_link_libraries(pyco-script-exhaustive PRIVATE pyco-script-reference pyco_script)
pyco_script_configure_target(pyco-script-exhaustive)
# On every preset (AQ312), so the evaluation and the tables' search run on debug and sanitize too, seconds each: the
# rows run of every function (the count is exhaustive.py's to judge); every function over every 16381st input (a prime,
# so each sign, exponent and significand spread is met), each decided input the reference's; atan2 and pow over every
# exponent pair and sign at 8 samples and the specials, each within the reference's two brackets.
add_test(NAME pyco-script-exhaustive-rows COMMAND pyco-script-exhaustive all --rows)
add_test(NAME pyco-script-exhaustive-strided COMMAND pyco-script-exhaustive all --step=16381)
add_test(NAME pyco-script-exhaustive-atan2 COMMAND pyco-script-exhaustive atan2 --samples=8)
add_test(NAME pyco-script-exhaustive-pow COMMAND pyco-script-exhaustive pow --samples=8)

# The float64 transcendentals' measure (tools/math_measure.cpp, plans/005-data 09-3, R22, R24): each function on the
# inputs tools/math_inputs.h lists and the auditor's lines, each result within the reference's bracket, infinity alone
# past the range, and its error under the function's written bound; on every preset at the sample count below, where
# each table's entries and next to 1 every k are met (the measure's rules): 512 next to 1 at each k and sign, where DP9
# (asin's and acos's w unnormalized) fails 7 or 8 inputs on each of four seeds, 1 at 128. U2's file
# (tools/math_results.cpp, docs/language/21-math-results.txt, R10): on every preset, the committed file is what the
# library prints there, and every line is within the measure's tests.
add_executable(pyco-script-math-measure "${PROJECT_SOURCE_DIR}/tools/math_measure.cpp")
target_link_libraries(pyco-script-math-measure PRIVATE pyco-script-reference pyco_script)
pyco_script_configure_target(pyco-script-math-measure)
add_test(NAME pyco-script-math-measure COMMAND pyco-script-math-measure --samples=1 --near-one=512)
add_executable(pyco-script-math-results "${PROJECT_SOURCE_DIR}/tools/math_results.cpp")
target_link_libraries(pyco-script-math-results PRIVATE pyco_script)
pyco_script_configure_target(pyco-script-math-results)
add_test(NAME pyco-script-math-results-match
    COMMAND "${CMAKE_COMMAND}"
        "-DPROGRAM=$<TARGET_FILE:pyco-script-math-results>"
        "-DEXPECTED=${PROJECT_SOURCE_DIR}/docs/language/21-math-results.txt"
        "-DDEBUGGER=${PYCO_SCRIPT_LLDB}"
        -P "${PROJECT_SOURCE_DIR}/cmake/pyco_script_compare_output.cmake")
add_test(NAME pyco-script-math-results-measured COMMAND pyco-script-math-measure "--results=${PROJECT_SOURCE_DIR}/docs/language/21-math-results.txt")
# R23's cost (tools/math_cost.cpp): each float64 transcendental in ns a call beside the C library's, by hand on release
# alone, never in ctest; built on every preset so it keeps compiling.
add_executable(pyco-script-math-cost "${PROJECT_SOURCE_DIR}/tools/math_cost.cpp")
target_link_libraries(pyco-script-math-cost PRIVATE pyco_script)
pyco_script_configure_target(pyco-script-math-cost)

# core's own `floor`, `ceil`, `trunc` and `round` held to the instructions over every float32 input
# (tools/rounding_check.cpp, plans/005-data 09 R15). Built on every preset, so it keeps compiling; its ctest entry is
# release's, where four threads run the 2^32 inputs in seconds.
add_executable(pyco-script-rounding-check "${PROJECT_SOURCE_DIR}/tools/rounding_check.cpp")
target_link_libraries(pyco-script-rounding-check PRIVATE pyco_script)
pyco_script_configure_target(pyco-script-rounding-check)
if(CMAKE_BUILD_TYPE STREQUAL "Release")
    add_test(NAME pyco-script-rounding-check
        COMMAND "${CMAKE_COMMAND}"
            "-DBINARY=$<TARGET_FILE:pyco-script-rounding-check>"
            -DEXPECTED_EXIT=0
            "-DEXPECTED_OUTPUT_1=pyco-script-rounding-check: 4294967296 float32 inputs, 4 functions: held"
            "-DDEBUGGER=${PYCO_SCRIPT_LLDB}"
            -P "${PROJECT_SOURCE_DIR}/cmake/pyco_script_expect_run.cmake")
endif()
# Compile-time evaluation's step limit at the language's own value (plans/006-abstraction 04 R30's test mode), where
# every other case runs at the tests' lowered limit: the minimal loop's last count compiles and one more is E9903. Built
# on every preset, so it keeps compiling; its ctest entry is release's, where each of its two long compiles takes a
# few seconds (25 times that on debug). Its time limit is the hang guard's, twice its time at least.
add_executable(pyco-script-step-limit-edge api/step_limit_edge.cpp)
target_include_directories(pyco-script-step-limit-edge PRIVATE "${PROJECT_SOURCE_DIR}")
target_link_libraries(pyco-script-step-limit-edge PRIVATE pyco_script)
pyco_script_configure_target(pyco-script-step-limit-edge)
if(CMAKE_BUILD_TYPE STREQUAL "Release")
    add_test(NAME pyco-script-step-limit-edge
        COMMAND "${CMAKE_COMMAND}"
            "-DBINARY=$<TARGET_FILE:pyco-script-step-limit-edge>"
            -DEXPECTED_EXIT=0
            "-DEXPECTED_OUTPUT_1=pyco-script-step-limit-edge: the limit [0-9]+, .*: held"
            "-DDEBUGGER=${PYCO_SCRIPT_LLDB}"
            -P "${PROJECT_SOURCE_DIR}/cmake/pyco_script_expect_run.cmake")
    set_tests_properties(pyco-script-step-limit-edge PROPERTIES TIMEOUT 120)
endif()
add_test(NAME pyco-script-float-tables-match
    COMMAND "${CMAKE_COMMAND}"
        "-DPROGRAM=$<TARGET_FILE:pyco-script-float-tables>"
        "-DEXPECTED=${PROJECT_SOURCE_DIR}/pyco-script/src/core/float_tables.inc"
        "-DDEBUGGER=${PYCO_SCRIPT_LLDB}"
        -P "${PROJECT_SOURCE_DIR}/cmake/pyco_script_compare_output.cmake")

# The configuration override: this builds only if <pyco-script/pyco_script.h> found config/override/pyco_script_config.h
# through the include path. It does not link pyco_script, so the library's own configuration directory is not on its
# path.
add_executable(pyco-script-config-override-check config/override_check.cpp)
target_include_directories(pyco-script-config-override-check PRIVATE "${PROJECT_SOURCE_DIR}" "${CMAKE_CURRENT_SOURCE_DIR}/config/override")
pyco_script_configure_target(pyco-script-config-override-check)
add_test(NAME pyco-script-config-override-check COMMAND pyco-script-config-override-check)

# The memory limit's edge under a second host's configuration (plans/006-abstraction 04 R6, AQ476): the library's
# objects, its VM's built against config/override's VM sizes, which the VM alone reads, and a constant's run held to the
# same edge there as the semantic suite holds under the library's own.
add_library(pyco-script-vm-override OBJECT "${PROJECT_SOURCE_DIR}/pyco-script/src/vm/vm.cpp")
target_include_directories(pyco-script-vm-override PRIVATE "${PROJECT_SOURCE_DIR}" "${CMAKE_CURRENT_SOURCE_DIR}/config/override")
pyco_script_configure_target(pyco-script-vm-override)
# Built as the library's VM is, its dispatch and its own options the VM target's.
target_compile_definitions(pyco-script-vm-override PRIVATE $<TARGET_PROPERTY:pyco-script-vm,COMPILE_DEFINITIONS>)
target_compile_options(pyco-script-vm-override PRIVATE $<TARGET_PROPERTY:pyco-script-vm,COMPILE_OPTIONS>)
# And its charging twin (R25), from the wrapper with the same configuration, as the library's is built: a
# constant's run is the charging VM's, so the edge it holds is that one's.
add_library(pyco-script-vm-override-charging OBJECT "${PROJECT_SOURCE_DIR}/pyco-script/src/vm/vm_charging.cpp")
target_include_directories(pyco-script-vm-override-charging PRIVATE "${PROJECT_SOURCE_DIR}" "${CMAKE_CURRENT_SOURCE_DIR}/config/override")
pyco_script_configure_target(pyco-script-vm-override-charging)
target_compile_definitions(pyco-script-vm-override-charging PRIVATE $<TARGET_PROPERTY:pyco-script-vm-charging,COMPILE_DEFINITIONS>)
target_compile_options(pyco-script-vm-override-charging PRIVATE $<TARGET_PROPERTY:pyco-script-vm-charging,COMPILE_OPTIONS>)
set(PYCO_SCRIPT_OVERRIDE_OBJECTS "$<TARGET_OBJECTS:pyco-script-vm-override>" "$<TARGET_OBJECTS:pyco-script-vm-override-charging>")
foreach(module IN LISTS PYCO_SCRIPT_MODULES)
    if(NOT module STREQUAL "vm")
        list(APPEND PYCO_SCRIPT_OVERRIDE_OBJECTS "$<TARGET_OBJECTS:pyco-script-${module}>")
    endif()
endforeach()
add_executable(pyco-script-config-override-edge config/override_edge.cpp ${PYCO_SCRIPT_OVERRIDE_OBJECTS})
target_include_directories(pyco-script-config-override-edge PRIVATE "${PROJECT_SOURCE_DIR}" "${CMAKE_CURRENT_SOURCE_DIR}/config/override")
pyco_script_configure_target(pyco-script-config-override-edge)
add_test(NAME pyco-script-config-override-edge
    COMMAND "${CMAKE_COMMAND}"
        "-DBINARY=$<TARGET_FILE:pyco-script-config-override-edge>"
        -DEXPECTED_EXIT=0
        "-DEXPECTED_OUTPUT_1=pyco-script-config-override-edge: the memory limit's edge under a second host's configuration: held"
        "-DDEBUGGER=${PYCO_SCRIPT_LLDB}"
        -P "${PROJECT_SOURCE_DIR}/cmake/pyco_script_expect_run.cmake")

# The coverage run (plans/003 10 R5), in the coverage preset alone: its tool, which sums the VM's count per row that
# each process writes at exit and names the rows never dispatched, and `pyco-script-coverage`, which runs every fuzz on
# its standing seed with the library instrumented and prints a line per module (cmake/pyco_script_coverage.cmake).
# Apple's own llvm-profdata and llvm-cov do the merging and the report, found through xcrun; elsewhere on the path.
if(PYCO_SCRIPT_COVERAGE)
    add_executable(pyco-script-coverage-codes coverage/codes.cpp)
    target_link_libraries(pyco-script-coverage-codes PRIVATE pyco_script)
    pyco_script_configure_target(pyco-script-coverage-codes)
    foreach(tool IN ITEMS llvm-profdata llvm-cov)
        string(MAKE_C_IDENTIFIER "PYCO_SCRIPT_${tool}" variable)
        string(TOUPPER "${variable}" variable)
        if(APPLE)
            execute_process(COMMAND xcrun --find ${tool} OUTPUT_VARIABLE found OUTPUT_STRIP_TRAILING_WHITESPACE RESULT_VARIABLE result)
            if(result EQUAL 0)
                set(${variable} "${found}")
            endif()
        else()
            find_program(${variable} ${tool})
        endif()
        if(NOT ${variable})
            message(FATAL_ERROR "pyco: the coverage preset needs ${tool}")
        endif()
    endforeach()
    find_program(PYCO_SCRIPT_LLDB lldb)
    # The charge sites' coverage is charging_lines.py's (006/05 R2).
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    add_test(NAME pyco-script-coverage
        COMMAND "${CMAKE_COMMAND}"
            "-DBIN=$<TARGET_FILE_DIR:pyco-script-spec-tests>"
            "-DWORK=${CMAKE_BINARY_DIR}/coverage"
            "-DROOT=${PROJECT_SOURCE_DIR}"
            -DSEED=20261027
            "-DPROFDATA=${PYCO_SCRIPT_LLVM_PROFDATA}"
            "-DCOV=${PYCO_SCRIPT_LLVM_COV}"
            "-DCODES=$<TARGET_FILE:pyco-script-coverage-codes>"
            "-DPYTHON=${Python3_EXECUTABLE}"
            "-DDEBUGGER=${PYCO_SCRIPT_LLDB}"
            -P "${PROJECT_SOURCE_DIR}/cmake/pyco_script_coverage.cmake")
    set_tests_properties(pyco-script-coverage PROPERTIES TIMEOUT 7200)
    # R4's (005/11) and R1's (006/05) checks on files it plants, each rule broken once and refused.
    add_test(NAME pyco-script-coverage-codes-self-test COMMAND pyco-script-coverage-codes --self-test)
    set_tests_properties(pyco-script-coverage-codes-self-test PROPERTIES ENVIRONMENT "LLVM_PROFILE_FILE=${CMAKE_BINARY_DIR}/coverage-codes-self-test.profraw")
endif()
