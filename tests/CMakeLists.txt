# Pyco's test suites. Each folder is one suite, built as build/<preset>/bin/pyco-<suite>-tests, registered with ctest,
# and built only after the dependency check has passed. How to run them: docs/claude/verification.md.

# pyco-test: the runner every suite is built on (test/test.h).
add_library(pyco-test STATIC test/test.cpp)
target_include_directories(pyco-test PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(pyco-test PUBLIC pyco)
# A fresh seed from the system's entropy (AQ48): BCryptGenRandom is bcrypt's on Windows.
if(WIN32)
    target_link_libraries(pyco-test PRIVATE bcrypt)
endif()
pyco_configure_target(pyco-test)

# pyco-interpreter: the IR interpreter (plans/003 06 R10), a test oracle the spec and IR suites share, never part of the
# library: the dependency check refuses its namespace in libpyco.a.
add_library(pyco-interpreter STATIC interpreter/interpreter.cpp)
target_include_directories(pyco-interpreter PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(pyco-interpreter PUBLIC pyco)
pyco_configure_target(pyco-interpreter)

# pyco-evaluator: the bytecode evaluator (plans/003 07 R10), a test oracle as the interpreter is, never part of the
# library: the dependency check refuses its namespace in libpyco.a too.
add_library(pyco-evaluator STATIC evaluator/evaluator.cpp)
target_include_directories(pyco-evaluator PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(pyco-evaluator PUBLIC pyco)
pyco_configure_target(pyco-evaluator)

# pyco-differential: bytecode held to the IR (plans/003 07 R7, R8, R10), codegen's output run by the evaluator against
# the interpreter, which the spec and codegen suites share; refused in libpyco.a as the oracles are.
add_library(pyco-differential STATIC differential/differential.cpp differential/refusals.cpp)
target_include_directories(pyco-differential PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(pyco-differential PUBLIC pyco-interpreter pyco-evaluator)
pyco_configure_target(pyco-differential)

# pyco-generator: the program generator (plans/003 10 R1) and its reducer (R4), random programs of M3's subset as source
# text for the generator's suite and the spec suite's mutators; refused in libpyco.a as the oracles are.
add_library(pyco-generator STATIC generator/generator.cpp generator/reducer.cpp)
target_include_directories(pyco-generator PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(pyco-generator PUBLIC pyco-test pyco)
pyco_configure_target(pyco-generator)

# pyco-fuzzer-callbacks: the coverage instrumentation's callbacks (fuzzer/callbacks.cpp, plans/003 10 R16). On the
# fuzz preset the library's modules are instrumented, so every binary that links libpyco.a needs them: they are an
# interface dependency of `pyco` there, outside the archive, which holds no test's code.
add_library(pyco-fuzzer-callbacks STATIC fuzzer/callbacks.cpp)
target_include_directories(pyco-fuzzer-callbacks PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_include_directories(pyco-fuzzer-callbacks PRIVATE "${PROJECT_SOURCE_DIR}" "${PYCO_CONFIG_DIRECTORY}")
pyco_configure_target(pyco-fuzzer-callbacks)
if(PYCO_FUZZ)
    target_link_libraries(pyco INTERFACE pyco-fuzzer-callbacks)
endif()
# pyco-fuzzer: the coverage-guided fuzzer's engine and Pyco's dictionary (fuzzer/fuzzer.h, plans/003 10-3), outside
# libpyco.a as the oracles are; built uninstrumented on every preset, a plain mutator where nothing is instrumented.
add_library(pyco-fuzzer STATIC fuzzer/engine.cpp fuzzer/dictionary.cpp fuzzer/reduction.cpp)
target_include_directories(pyco-fuzzer PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(pyco-fuzzer PUBLIC pyco-fuzzer-callbacks pyco-test pyco)
# The library's modules, by which a reduction's signature finds a trap's first frame in the library (fuzzer.h).
list(JOIN PYCO_MODULES " " PYCO_MODULES_SPACED)
target_compile_definitions(pyco-fuzzer PRIVATE "PYCO_LIBRARY_MODULES=\"${PYCO_MODULES_SPACED}\"")
pyco_configure_target(pyco-fuzzer)
# The self-tests' planted targets, the one test file built with the coverage flags on the fuzz preset, since feedback
# reads instrumented code's counters alone (fuzzer/planted.cpp, R22).
add_library(pyco-fuzzer-planted OBJECT fuzzer/planted.cpp)
pyco_configure_target(pyco-fuzzer-planted)
if(PYCO_FUZZ)
    target_compile_options(pyco-fuzzer-planted PRIVATE -fsanitize-coverage=inline-8bit-counters,pc-table,trace-cmp)
endif()

# pyco_add_suite(<suite> [more sources] [LIBRARIES <libraries>]): tests/<suite>/run_tests.cpp, which holds the
# suite's table and main, and the suite's other source files, named relative to its folder, linked with the test
# libraries it names before pyco-test and pyco, so libpyco.a comes once and last. With the sanitizers on, every suite
# also gets their options (test/sanitizer_options.cpp) as a source of its own: Apple's linker does not let a definition
# from an archive member replace the sanitizer runtime's weak default, so in pyco-test it would be ignored.
function(pyco_add_suite suite)
    cmake_parse_arguments(PARSE_ARGV 1 suite "" "" "LIBRARIES")
    set(target pyco-${suite}-tests)
    list(TRANSFORM suite_UNPARSED_ARGUMENTS PREPEND "${suite}/" OUTPUT_VARIABLE sources)
    add_executable(${target} ${suite}/run_tests.cpp ${sources})
    if(PYCO_SANITIZE AND NOT MSVC)
        target_sources(${target} PRIVATE test/sanitizer_options.cpp)
    endif()
    target_link_libraries(${target} PRIVATE ${suite_LIBRARIES} pyco-test pyco)
    pyco_configure_target(${target})
    add_dependencies(${target} pyco-dependency-check)
    add_test(NAME ${target} COMMAND ${target})
endfunction()

pyco_add_suite(runner)
# test::list_files's case lists two directories of the build's, one with a directory inside named like a file it wants
# and one left empty; the case writes and removes its own files there.
file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/listing/sub.block" "${CMAKE_CURRENT_BINARY_DIR}/listing_empty")
target_compile_definitions(pyco-runner-tests PRIVATE "PYCO_RUNNER_SCRATCH=\"${CMAKE_CURRENT_BINARY_DIR}\"")
pyco_add_suite(core allocation_tests.cpp container_tests.cpp text_tests.cpp number_tests.cpp scalar_tests.cpp evaluate_tests.cpp)
pyco_add_suite(source)
pyco_add_suite(diagnostics)
pyco_add_suite(syntax parser_tests.cpp)
pyco_add_suite(semantic checker_tests.cpp programs.cpp module_tests.cpp body_tests.cpp scale_tests.cpp)
pyco_add_suite(bytecode programs.cpp pairs.cpp table_tests.cpp encoding_tests.cpp program_tests.cpp disassembler_tests.cpp evaluator_tests.cpp verifier_tests.cpp LIBRARIES pyco-evaluator)
pyco_add_suite(ir programs.cpp dump_tests.cpp interpreter_tests.cpp verifier_tests.cpp pass_tests.cpp table_tests.cpp capability_tests.cpp limit_tests.cpp refusal_tests.cpp scale_tests.cpp LIBRARIES pyco-interpreter)
pyco_add_suite(codegen programs.cpp ../ir/programs.cpp ../bytecode/pairs.cpp differential_tests.cpp golden_tests.cpp selection_tests.cpp check_tests.cpp allocation_tests.cpp limit_tests.cpp refusal_tests.cpp scale_tests.cpp LIBRARIES pyco-differential pyco-interpreter pyco-evaluator)
# The VM's suite (plans/003 09) holds it to the evaluator on the bytecode suite's hand-built programs and the codegen
# suite's generated ones, so it builds both suites' helpers.
pyco_add_suite(vm programs.cpp row_tests.cpp limit_tests.cpp stack_tests.cpp float_tests.cpp assert_tests.cpp ../bytecode/programs.cpp ../bytecode/pairs.cpp ../ir/programs.cpp LIBRARIES pyco-differential pyco-interpreter pyco-evaluator)
# The public API's suite (plans/003 09 R6): a host's compile, lookups, calls and traps, through pyco/pyco.h.
pyco_add_suite(api programs.cpp compile_tests.cpp call_tests.cpp fuzz_tests.cpp)
# The generator's suite (plans/003 10): its oracle compiles through the IR suite's in-memory resolver and runs through
# the differential library. The corpus of past failures, tests/corpus/generator/*.pyco, globbed again at each build,
# is read where it lies, so a new entry needs no rebuild but the glob's.
pyco_add_suite(generator oracle.cpp generator_tests.cpp ../ir/programs.cpp LIBRARIES pyco-generator pyco-differential pyco-interpreter pyco-evaluator)
# The fuzzer's suite (plans/003 10-3): its engine held to the planted targets, the dictionary, the merge and the
# reducer. The mapped file's case is a ctest entry (pyco-fuzzer-crash-leaves-its-input, below, beside the other entries
# that trap), since its target ends the process.
pyco_add_suite(fuzzer self_tests.cpp LIBRARIES pyco-fuzzer)
target_sources(pyco-fuzzer-tests PRIVATE $<TARGET_OBJECTS:pyco-fuzzer-planted>)
# Where a case writes the files it reads back: the build's tests directory.
target_compile_definitions(pyco-fuzzer-tests PRIVATE "PYCO_FUZZER_SCRATCH=\"${CMAKE_CURRENT_BINARY_DIR}\"")

# The generator's corpus, its files listed at run time (test::list_files), so a file added changes no binary.
target_compile_definitions(pyco-generator-tests PRIVATE "PYCO_CORPUS_DIRECTORY=\"${CMAKE_CURRENT_SOURCE_DIR}/corpus/generator\"")
# Every fuzz on its standing seed (plans/003 10 R3), beside each suite's own run on a fresh one: the lexer's and the
# parser's, the spec suite's mutators, the bytecode fuzz and the coverage-guided targets (10-3, R20; a plain mutator
# off the fuzz preset), the generator's, and the API's (R9). A failure on one is the same every time, and its line
# names the seed and the input.
add_test(NAME pyco-syntax-fuzzes-standing-seed COMMAND pyco-syntax-tests lexer_survives_random_input parser_survives_random_expressions --seed=20261027)
add_test(NAME pyco-spec-fuzzes-standing-seed COMMAND pyco-spec-tests parser_survives_mutated_examples checker_survives_mutated_examples ir_survives_mutated_programs bytecode_survives_mutated_programs sources_fuzzed_by_coverage blocks_fuzzed_by_coverage --seed=20261027)
add_test(NAME pyco-generator-standing-seed COMMAND pyco-generator-tests generated_programs_run_alike --seed=20261027)
add_test(NAME pyco-api-fuzz-standing-seed COMMAND pyco-api-tests api_operations_fuzzed --seed=20261027)
# One input alone, as a failure's line says to repeat it (R3): at 003-10-1, input 404 of seed 20261025 traps with
# integer_overflow, planted, so the fuzz's mix of returns is not held to one program.
add_test(NAME pyco-generator-one-input COMMAND pyco-generator-tests generated_programs_run_alike --seed=20261025 --input=404)
# The generator's hang bound (R10) held: input 3, made to spin past it on the processor, must fail as V3's hang
# (`--planted-slow-input`, tests/generator/cases.h).
add_test(NAME pyco-generator-hang-is-bounded
    COMMAND "${CMAKE_COMMAND}"
        "-DBINARY=$<TARGET_FILE:pyco-generator-tests>"
        -DARGUMENT=--planted-slow-input=3
        -DEXPECTED_EXIT=1
        "-DEXPECTED_OUTPUT_1=input 3 \\(--seed=[0-9]+ --input=3\\): [0-9]+ ms of processor time, past the bound of 10000 ms \\(a hang, V3\\)"
        -P "${PROJECT_SOURCE_DIR}/cmake/pyco_expect_run.cmake")
pyco_add_suite(spec reader.cpp expectations.cpp manifest.cpp structure.cpp reader_tests.cpp accounting_tests.cpp structure_tests.cpp library_tests.cpp bytecode_fuzz.cpp coverage_runs.cpp LIBRARIES pyco-generator pyco-differential pyco-interpreter pyco-evaluator pyco-fuzzer)
# The spec suite is the one reader of docs/language (plans/003 03 R6): it holds every example to its tags, and the
# library's code table and JSON to the normative text, not a copy of it. It reads the files at run time, so a docs edit
# needs no rebuild (R1). The directory's .md files, globbed again at each build, are checked against the README's
# chapter table, so a file the table misses is found; the manifest is tests/spec/unsupported.txt (R2).
file(GLOB PYCO_DOCS_PATHS CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/docs/language/*.md")
set(PYCO_DOCS_FILES "")
foreach(path IN LISTS PYCO_DOCS_PATHS)
    get_filename_component(name "${path}" NAME)
    string(APPEND PYCO_DOCS_FILES " ${name}")
endforeach()
string(STRIP "${PYCO_DOCS_FILES}" PYCO_DOCS_FILES)
target_compile_definitions(pyco-spec-tests PRIVATE
    "PYCO_DOCS_DIRECTORY=\"${PROJECT_SOURCE_DIR}/docs/language\""
    "PYCO_DOCS_FILES=\"${PYCO_DOCS_FILES}\""
    "PYCO_SPEC_MANIFEST=\"${CMAKE_CURRENT_SOURCE_DIR}/spec/unsupported.txt\""
    # The generator's corpus, which seeds the source target (plans/003 10 Q17), and the coverage-guided targets'
    # corpora of past findings (R4, R20): directories only, their files listed at run time (test::list_files), so a
    # finding added is data and changes no binary (pyco-62's ruling at 10-3-2).
    "PYCO_GENERATOR_CORPUS_DIRECTORY=\"${CMAKE_CURRENT_SOURCE_DIR}/corpus/generator\""
    "PYCO_BLOCK_CORPUS_DIRECTORY=\"${CMAKE_CURRENT_SOURCE_DIR}/corpus/block\""
    "PYCO_SOURCE_CORPUS_DIRECTORY=\"${CMAKE_CURRENT_SOURCE_DIR}/corpus/source\"")

# The assert setting a build type implies, worked out here independently of the PYCO_ASSERTS option, so the core suite
# can tell when a preset sets that option wrongly.
target_compile_definitions(pyco-core-tests PRIVATE PYCO_TEST_EXPECTS_ASSERTS=$<IF:$<CONFIG:Release,MinSizeRel>,0,1>)

# The runner's failure path, end to end: a deliberately failing case must end the real process with exit code 1 and
# report the case, the file and the line. A script checks it rather than WILL_FAIL, which would pass on any nonzero
# exit, a usage error or a crash included.
add_test(NAME pyco-runner-reports-a-failure
    COMMAND "${CMAKE_COMMAND}"
        "-DBINARY=$<TARGET_FILE:pyco-runner-tests>"
        -DARGUMENT=--deliberate-failure
        -DEXPECTED_EXIT=1
        "-DEXPECTED_OUTPUT_1=FAIL deliberate_failure .*run_tests.cpp:[0-9]+: false"
        "-DEXPECTED_OUTPUT_2=pyco-runner-tests: 1 cases, 1 checks, 1 failed"
        -P "${PROJECT_SOURCE_DIR}/cmake/pyco_expect_run.cmake")

# The per-case limit, end to end: a case that never ends, under `--case-seconds=1`, must end the real process with exit
# code 1 and its FAIL line, the summary line never reached.
add_test(NAME pyco-runner-ends-a-case-past-its-limit
    COMMAND "${CMAKE_COMMAND}"
        "-DBINARY=$<TARGET_FILE:pyco-runner-tests>"
        -DARGUMENT=--deliberate-hang
        -DEXPECTED_EXIT=1
        "-DEXPECTED_OUTPUT_1=FAIL deliberate_hang: past its 1 s limit"
        "-DEXPECTED_OUTPUT_2=pyco-runner-tests: case deliberate_hang passed its time limit, so the run ends"
        "-DFORBIDDEN_OUTPUT=cases, [0-9]+ checks"
        -P "${PROJECT_SOURCE_DIR}/cmake/pyco_expect_run.cmake")

# A run nested in a case, its output captured, ending the process past its own limit (AQ54): the end said on the real
# standard output, which a nested run's capture would otherwise swallow, so the process never ends silently.
add_test(NAME pyco-runner-ends-a-nested-run-aloud
    COMMAND "${CMAKE_COMMAND}"
        "-DBINARY=$<TARGET_FILE:pyco-runner-tests>"
        -DARGUMENT=--deliberate-nested-hang
        -DEXPECTED_EXIT=1
        "-DEXPECTED_OUTPUT_1=FAIL nested_hang: past its 1 s limit"
        "-DEXPECTED_OUTPUT_2=nested: case nested_hang passed its time limit, so the run ends"
        "-DFORBIDDEN_OUTPUT=cases, [0-9]+ checks"
        -P "${PROJECT_SOURCE_DIR}/cmake/pyco_expect_run.cmake")

# The per-case limit's unit, held from outside the run (AQ54): a case of 100 ms of processor time under
# `--case-seconds=1` passes, its summary reached.
add_test(NAME pyco-runner-keeps-a-case-inside-its-limit
    COMMAND "${CMAKE_COMMAND}"
        "-DBINARY=$<TARGET_FILE:pyco-runner-tests>"
        -DARGUMENT=--deliberate-slow
        -DEXPECTED_EXIT=0
        "-DEXPECTED_OUTPUT_1=pyco-runner-tests: 1 cases, 1 checks, 0 failed"
        "-DFORBIDDEN_OUTPUT=past its|FAIL"
        -P "${PROJECT_SOURCE_DIR}/cmake/pyco_expect_run.cmake")

# lldb, for the entries whose program traps: it runs them (CLAUDE.md), which macOS has; elsewhere they are done by hand
# (docs/claude/verification.md).
if(APPLE)
    find_program(PYCO_LLDB lldb)
endif()
# The fuzzer's hang bound (plans/003 10 R19): the planted hang never returns, the watchdog ends the process past its
# bound, and the mapped file holds the input (cmake/pyco_fuzzer_hang.cmake). Nothing traps, so it runs on every preset.
add_test(NAME pyco-fuzzer-hang-ends-its-input
    COMMAND "${CMAKE_COMMAND}"
        "-DBINARY=$<TARGET_FILE:pyco-fuzzer-tests>"
        "-DWORK=${CMAKE_CURRENT_BINARY_DIR}/fuzzer-hang"
        -P "${PROJECT_SOURCE_DIR}/cmake/pyco_fuzzer_hang.cmake")
# R17: a run is a function of its seed and the binary alone, three processes printing alike input for input, one under
# lldb where there is one, whose layout is unrandomized: the planted targets, and the spec suite's two over the library
# (cmake/pyco_fuzzer_seeded.cmake). Only the fuzz preset's engine has the feedback a load address could steer.
# The long runs' modes end to end (R21): two short runs writing their corpora, merged across them and replayed
# (cmake/pyco_fuzz_long_runs.cmake). On the fuzz preset, where the merge has the coverage to keep by.
if(PYCO_FUZZ)
    add_test(NAME pyco-spec-long-run-modes
        COMMAND "${CMAKE_COMMAND}"
            "-DBINARY=$<TARGET_FILE:pyco-spec-tests>"
            "-DWORK=${CMAKE_CURRENT_BINARY_DIR}/long-run-modes"
            -P "${PROJECT_SOURCE_DIR}/cmake/pyco_fuzz_long_runs.cmake")
endif()
if(PYCO_FUZZ)
    add_test(NAME pyco-fuzzer-runs-are-the-seeds
        COMMAND "${CMAKE_COMMAND}" "-DBINARY=$<TARGET_FILE:pyco-fuzzer-tests>" "-DSPEC=$<TARGET_FILE:pyco-spec-tests>" "-DDEBUGGER=${PYCO_LLDB}" -P "${PROJECT_SOURCE_DIR}/cmake/pyco_fuzzer_seeded.cmake")
endif()
# The reducer keeps a failure's own signature: the planted two-way target's input, which fails as A, reduced to the 20
# bytes that still fail as A, not to the one that fails as B (cmake/pyco_fuzzer_reduction.cmake).
if(PYCO_LLDB)
    add_test(NAME pyco-fuzzer-reduction-keeps-its-failure
        COMMAND "${CMAKE_COMMAND}"
            "-DBINARY=$<TARGET_FILE:pyco-fuzzer-tests>"
            "-DWORK=${CMAKE_CURRENT_BINARY_DIR}/fuzzer-reduction"
            "-DDEBUGGER=${PYCO_LLDB}"
            -P "${PROJECT_SOURCE_DIR}/cmake/pyco_fuzzer_reduction.cmake")
endif()
# The fuzzer's mapped file, end to end (R19): the planted crash's target traps on its first input under lldb, the
# mapped file holds that input, and the reducer, each candidate replayed under lldb in a process of its own, shrinks it
# to the pattern alone (cmake/pyco_fuzzer_crash.cmake).
if(PYCO_LLDB)
    add_test(NAME pyco-fuzzer-crash-leaves-its-input
        COMMAND "${CMAKE_COMMAND}"
            "-DBINARY=$<TARGET_FILE:pyco-fuzzer-tests>"
            "-DWORK=${CMAKE_CURRENT_BINARY_DIR}/fuzzer-crash"
            "-DDEBUGGER=${PYCO_LLDB}"
            -P "${PROJECT_SOURCE_DIR}/cmake/pyco_fuzzer_crash.cmake")
endif()
# The runner's fresh seeds, end to end (AQ48): four processes started one after another within milliseconds each draw a
# seed of their own (cmake/pyco_fresh_seeds.cmake).
add_test(NAME pyco-runner-draws-fresh-seeds
    COMMAND "${CMAKE_COMMAND}" "-DBINARY=$<TARGET_FILE:pyco-runner-tests>" -P "${PROJECT_SOURCE_DIR}/cmake/pyco_fresh_seeds.cmake")

# A failing PYCO_ASSERT, end to end, in the builds that compile asserts in: one line naming the file, the line, the
# condition and the message, then a trap, with the backtrace lldb prints after it reaching the assert's caller.
if(PYCO_ASSERTS AND PYCO_LLDB)
    add_test(NAME pyco-assert-reports-and-traps
        COMMAND "${CMAKE_COMMAND}"
            "-DBINARY=$<TARGET_FILE:pyco-core-tests>"
            -DARGUMENT=--deliberate-assert
            "-DDEBUGGER=${PYCO_LLDB}"
            "-DEXPECTED_OUTPUT_1=PYCO_ASSERT failed: [^:]*run_tests.cpp:[0-9]+: argument_count < 0: this assert fails on purpose"
            "-DEXPECTED_OUTPUT_2=stop reason = "
            "-DEXPECTED_OUTPUT_3=frame #1: .*_deliberate_assert" # frame #1 exists only once the backtrace has run
            "-DFORBIDDEN_OUTPUT=exited with status"
            -P "${PROJECT_SOURCE_DIR}/cmake/pyco_expect_run.cmake")
    set_tests_properties(pyco-assert-reports-and-traps PROPERTIES TIMEOUT 120)
endif()

# The containers' asserts, end to end, as the row above: `--deliberate-<what>` must report `report` and trap, with
# `caller` on the stack. The frame is not #0, so it shows only once lldb's backtrace has run.
function(pyco_add_container_assert_row name what report caller)
    add_test(NAME ${name}
        COMMAND "${CMAKE_COMMAND}"
            "-DBINARY=$<TARGET_FILE:pyco-core-tests>"
            -DARGUMENT=--deliberate-${what}
            "-DDEBUGGER=${PYCO_LLDB}"
            "-DEXPECTED_OUTPUT_1=${report}"
            "-DEXPECTED_OUTPUT_2=stop reason = "
            "-DEXPECTED_OUTPUT_3=frame #[1-9][0-9]*: .*${caller}"
            "-DFORBIDDEN_OUTPUT=exited with status"
            -P "${PROJECT_SOURCE_DIR}/cmake/pyco_expect_run.cmake")
    set_tests_properties(${name} PROPERTIES TIMEOUT 120)
endfunction()
if(PYCO_ASSERTS AND PYCO_LLDB)
    # The diagnostics builder's assert that one fix's edits never overlap (plans/003 01 R2), the same way.
    add_test(NAME pyco-fix-edits-never-overlap
        COMMAND "${CMAKE_COMMAND}"
            "-DBINARY=$<TARGET_FILE:pyco-diagnostics-tests>"
            -DARGUMENT=--deliberate-overlapping-edits
            "-DDEBUGGER=${PYCO_LLDB}"
            "-DEXPECTED_OUTPUT_1=PYCO_ASSERT failed: [^:]*list.cpp:[0-9]+: .*: the edits of one fix never overlap"
            "-DEXPECTED_OUTPUT_2=stop reason = "
            "-DEXPECTED_OUTPUT_3=frame #[1-9][0-9]*: .*_deliberate_overlapping_edits"
            "-DFORBIDDEN_OUTPUT=exited with status"
            -P "${PROJECT_SOURCE_DIR}/cmake/pyco_expect_run.cmake")
    set_tests_properties(pyco-fix-edits-never-overlap PROPERTIES TIMEOUT 120)
    pyco_add_container_assert_row(pyco-at-checks-bounds out-of-bounds
        "PYCO_ASSERT failed: [^:]*containers.h:[0-9]+: index < array->count: an index inside the array" _deliberate_out_of_bounds)
    # The VM's debug net (plans/003 09 R12, AQ15): a verified block changed in place, so the assert for what changed
    # reports and traps in the VM's run, an impossible code in either dispatch, whichever the build has. A handler's
    # assert is reported where its macro expands, in vm.cpp or opcodes.inc.
    function(pyco_add_vm_assert_row name what report)
        add_test(NAME ${name}
            COMMAND "${CMAKE_COMMAND}"
                "-DBINARY=$<TARGET_FILE:pyco-vm-tests>"
                -DARGUMENT=--deliberate-${what}
                "-DDEBUGGER=${PYCO_LLDB}"
                "-DEXPECTED_OUTPUT_1=PYCO_ASSERT failed: [^:]*(vm.cpp|opcodes.inc):[0-9]+: .*: ${report}"
                "-DEXPECTED_OUTPUT_2=stop reason = "
                "-DEXPECTED_OUTPUT_3=frame #[1-9][0-9]*: .*deliberate_vm_assert"
                "-DFORBIDDEN_OUTPUT=exited with status"
                -P "${PROJECT_SOURCE_DIR}/cmake/pyco_expect_run.cmake")
        set_tests_properties(${name} PROPERTIES TIMEOUT 120)
    endfunction()
    pyco_add_vm_assert_row(pyco-vm-asserts-a-code-of-its-page unknown-code "a code of a row of its page")
    pyco_add_vm_assert_row(pyco-vm-asserts-an-extended-code-of-its-page unknown-extended-code "a code of a row of its page")
    pyco_add_vm_assert_row(pyco-vm-asserts-a-canonical-immediate noncanonical-immediate "an immediate canonical for its row's type")
    pyco_add_vm_assert_row(pyco-vm-asserts-a-canonical-result noncanonical-result "a returned value canonical for its result")
    pyco_add_container_assert_row(pyco-iteration-checks-changes change-during-iteration
        "PYCO_ASSERT failed: [^:]*containers.h:[0-9]+: cursor->_modifications == map->_modifications: a hash map unchanged during its iteration"
        _deliberate_change_during_iteration)
endif()

# The tracking allocator's break_at, end to end: allocation 2 of `pyco-core-tests --deliberate-break-at` must report
# itself and trap with the allocation's caller on the stack, which is how a leak's allocation is found again. It traps,
# so it runs under lldb, as the assert row does.
# Without debug info (Release, MinSizeRel) the caller is inlined into main and has no name in the backtrace, so there
# the row only requires that the backtrace ran.
if(CMAKE_BUILD_TYPE MATCHES "^(Release|MinSizeRel)$")
    set(PYCO_BREAK_AT_FRAME "frame #1: ")
else()
    set(PYCO_BREAK_AT_FRAME "frame #[0-9]+: .*_deliberate_break_at")
endif()
if(PYCO_LLDB)
    add_test(NAME pyco-break-at-traps
        COMMAND "${CMAKE_COMMAND}"
            "-DBINARY=$<TARGET_FILE:pyco-core-tests>"
            -DARGUMENT=--deliberate-break-at
            "-DDEBUGGER=${PYCO_LLDB}"
            "-DEXPECTED_OUTPUT_1=pyco tracking allocator: break_at 2 reached"
            "-DEXPECTED_OUTPUT_2=stop reason = "
            "-DEXPECTED_OUTPUT_3=${PYCO_BREAK_AT_FRAME}"
            "-DFORBIDDEN_OUTPUT=exited with status"
            -P "${PROJECT_SOURCE_DIR}/cmake/pyco_expect_run.cmake")
    set_tests_properties(pyco-break-at-traps PROPERTIES TIMEOUT 120)
endif()

# The sanitizers' options as every suite sets them (test/sanitizer_options.cpp): help=1 makes each runtime print every
# option with its current value, and abort_on_error must read false, so a finding exits with status 1 rather than
# calling abort(), which on macOS would write a crash report. The description between the name and the value has no `C`.
if(PYCO_SANITIZE AND NOT MSVC)
    foreach(sanitizer IN ITEMS ASAN UBSAN)
        add_test(NAME pyco-sanitizer-options-${sanitizer}
            COMMAND "${CMAKE_COMMAND}" -E env ${sanitizer}_OPTIONS=help=1
                "${CMAKE_COMMAND}"
                "-DBINARY=$<TARGET_FILE:pyco-core-tests>"
                -DARGUMENT=--list
                -DEXPECTED_EXIT=0
                "-DEXPECTED_OUTPUT_1=abort_on_error[^C]*Current Value: false"
                "-DFORBIDDEN_OUTPUT=abort_on_error[^C]*Current Value: true"
                -P "${PROJECT_SOURCE_DIR}/cmake/pyco_expect_run.cmake")
    endforeach()
endif()

# The float tables' generator (tools/float_tables.cpp), built so it keeps compiling, and run to check that the committed
# pyco/src/core/float_tables.inc is exactly what it prints. The core suite recomputes every entry independently too.
add_executable(pyco-float-tables "${PROJECT_SOURCE_DIR}/tools/float_tables.cpp")
pyco_configure_target(pyco-float-tables)
add_test(NAME pyco-float-tables-match
    COMMAND "${CMAKE_COMMAND}"
        "-DPROGRAM=$<TARGET_FILE:pyco-float-tables>"
        "-DEXPECTED=${PROJECT_SOURCE_DIR}/pyco/src/core/float_tables.inc"
        -P "${PROJECT_SOURCE_DIR}/cmake/pyco_compare_output.cmake")

# The configuration override: this builds only if <pyco/pyco.h> found config/override/pyco_config.h through the include
# path. It does not link pyco, so the library's own configuration directory is not on its path.
add_executable(pyco-config-override-check config/override_check.cpp)
target_include_directories(pyco-config-override-check PRIVATE "${PROJECT_SOURCE_DIR}" "${CMAKE_CURRENT_SOURCE_DIR}/config/override")
pyco_configure_target(pyco-config-override-check)
add_test(NAME pyco-config-override-check COMMAND pyco-config-override-check)

# The coverage run (plans/003 10 R5), in the coverage preset alone: its tool, which sums the VM's count per row that
# each process writes at exit and names the rows never dispatched, and `pyco-coverage`, which runs every fuzz on its
# standing seed with the library instrumented and prints a line per module (cmake/pyco_coverage.cmake). Apple's own
# llvm-profdata and llvm-cov do the merging and the report, found through xcrun; elsewhere on the path.
if(PYCO_COVERAGE)
    add_executable(pyco-coverage-codes coverage/codes.cpp)
    target_link_libraries(pyco-coverage-codes PRIVATE pyco)
    pyco_configure_target(pyco-coverage-codes)
    foreach(tool IN ITEMS llvm-profdata llvm-cov)
        string(MAKE_C_IDENTIFIER "PYCO_${tool}" variable)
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
    find_program(PYCO_LLDB lldb)
    add_test(NAME pyco-coverage
        COMMAND "${CMAKE_COMMAND}"
            "-DBIN=$<TARGET_FILE_DIR:pyco-spec-tests>"
            "-DWORK=${CMAKE_BINARY_DIR}/coverage"
            "-DROOT=${PROJECT_SOURCE_DIR}"
            -DSEED=20261027
            "-DPROFDATA=${PYCO_LLVM_PROFDATA}"
            "-DCOV=${PYCO_LLVM_COV}"
            "-DCODES=$<TARGET_FILE:pyco-coverage-codes>"
            "-DDEBUGGER=${PYCO_LLDB}"
            -P "${PROJECT_SOURCE_DIR}/cmake/pyco_coverage.cmake")
    set_tests_properties(pyco-coverage PROPERTIES TIMEOUT 7200)
endif()
