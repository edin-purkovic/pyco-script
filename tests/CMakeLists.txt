# Pyco's test suites. Each folder is one suite, built as build/<preset>/bin/pyco-<suite>-tests, registered with ctest,
# and built only after the dependency check has passed. How to run them: docs/claude/verification.md.

# pyco-test: the runner every suite is built on (test/test.h).
add_library(pyco-test STATIC test/test.cpp)
target_include_directories(pyco-test PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(pyco-test PUBLIC pyco)
pyco_configure_target(pyco-test)

function(pyco_add_suite suite)
    set(target pyco-${suite}-tests)
    add_executable(${target} ${suite}/run_tests.cpp)
    target_link_libraries(${target} PRIVATE pyco-test pyco)
    pyco_configure_target(${target})
    add_dependencies(${target} pyco-dependency-check)
    add_test(NAME ${target} COMMAND ${target})
endfunction()

pyco_add_suite(runner)
pyco_add_suite(core)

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

# A failing PYCO_ASSERT, end to end, in the builds that compile asserts in: one line naming the file, the line, the
# condition and the message, then a trap, with the backtrace lldb prints after it reaching the assert's caller. It
# traps, so it runs under lldb (CLAUDE.md), which macOS has; elsewhere this row is done by hand
# (docs/claude/verification.md).
if(PYCO_ASSERTS AND APPLE)
    find_program(PYCO_LLDB lldb)
    if(PYCO_LLDB)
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
endif()

# The configuration override: this builds only if <pyco/pyco.h> found config/override/pyco_config.h through the include
# path. It does not link pyco, so the library's own configuration directory is not on its path.
add_executable(pyco-config-override-check config/override_check.cpp)
target_include_directories(pyco-config-override-check PRIVATE "${PROJECT_SOURCE_DIR}" "${CMAKE_CURRENT_SOURCE_DIR}/config/override")
pyco_configure_target(pyco-config-override-check)
add_test(NAME pyco-config-override-check COMMAND pyco-config-override-check)
