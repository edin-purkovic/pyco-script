# benchmarks/: the benchmarks against C++ (plans/003 11). Each benchmark is benchmarks/<name>/<name>.pyco and its C++
# references, <name>.cpp; the runner, pyco-benchmark-tests, is a suite of the test framework and a host of pyco/pyco.h
# alone, which pyco_benchmark_check.cmake holds it to before it links. ctest runs each benchmark at its ctest size,
# its result checked and never its time; `pyco-benchmark-tests --benchmark` runs the full sizes and prints the table.

# The runner's own objects, its cases and the references, which the check reads; the test framework's are not its.
add_library(pyco-benchmark-objects OBJECT
    runner/run_benchmarks.cpp
    runner/fixtures.cpp
    fib/fib.cpp
    fib_iterative/fib_iterative.cpp
    tak/tak.cpp
    loops/loops.cpp
    primes/primes.cpp
    collatz/collatz.cpp
    hash/hash.cpp
    mandelbrot/mandelbrot.cpp
    boundary/boundary.cpp)
target_include_directories(pyco-benchmark-objects PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}" "${PROJECT_SOURCE_DIR}/tests")
target_link_libraries(pyco-benchmark-objects PRIVATE pyco)
# The programs are read where they lie, so a program edited needs no rebuild.
target_compile_definitions(pyco-benchmark-objects PRIVATE
    "PYCO_BENCHMARK_DIRECTORY=\"${CMAKE_CURRENT_SOURCE_DIR}\""
    "PYCO_BENCHMARK_BUILD=\"${CMAKE_BUILD_TYPE}\"")
pyco_configure_target(pyco-benchmark-objects)

if(CMAKE_NM)
    set(PYCO_BENCHMARK_STAMP "${CMAKE_CURRENT_BINARY_DIR}/pyco_benchmark_check.stamp")
    add_custom_command(
        OUTPUT "${PYCO_BENCHMARK_STAMP}"
        COMMAND "${CMAKE_COMMAND}"
            "-DNM=${CMAKE_NM}"
            "-DMODULES=${PYCO_MODULES}"
            "-DOBJECTS=$<TARGET_OBJECTS:pyco-benchmark-objects>"
            -P "${PROJECT_SOURCE_DIR}/cmake/pyco_benchmark_check.cmake"
        COMMAND "${CMAKE_COMMAND}" -E touch "${PYCO_BENCHMARK_STAMP}"
        DEPENDS pyco-benchmark-objects "$<TARGET_OBJECTS:pyco-benchmark-objects>" "${PROJECT_SOURCE_DIR}/cmake/pyco_benchmark_check.cmake"
        COMMENT "Checking that the benchmark runner uses pyco/pyco.h alone"
        VERBATIM)
    add_custom_target(pyco-benchmark-check DEPENDS "${PYCO_BENCHMARK_STAMP}")
else()
    # MSVC has no nm: the check is done by hand there, as the dependency check is (docs/claude/verification.md).
    add_custom_target(pyco-benchmark-check)
endif()

# pyco_add_benchmark_runner(<target> <library> <dispatch>): the runner's objects linked to one library, the VM's
# dispatch its header names given by runner/dispatch.cpp, compiled into this executable alone, since the objects are
# shared.
function(pyco_add_benchmark_runner target library dispatch)
    add_executable(${target} $<TARGET_OBJECTS:pyco-benchmark-objects> runner/dispatch.cpp)
    target_compile_definitions(${target} PRIVATE "PYCO_BENCHMARK_DISPATCH=\"${dispatch}\"")
    if(PYCO_SANITIZE AND NOT MSVC)
        target_sources(${target} PRIVATE "${PROJECT_SOURCE_DIR}/tests/test/sanitizer_options.cpp")
    endif()
    # pyco-test brings libpyco.a. Another library goes first, so the linker takes every member from it before
    # libpyco.a comes after; libpyco.a itself is not named twice.
    if(library STREQUAL "pyco")
        target_link_libraries(${target} PRIVATE pyco-test)
    else()
        target_link_libraries(${target} PRIVATE ${library} pyco-test)
    endif()
    pyco_configure_target(${target})
    add_dependencies(${target} pyco-dependency-check pyco-benchmark-check)
endfunction()

if(PYCO_VM_SWITCH_DISPATCH OR MSVC)
    pyco_add_benchmark_runner(pyco-benchmark-tests pyco "a switch")
else()
    pyco_add_benchmark_runner(pyco-benchmark-tests pyco "computed goto")
endif()
# On release, the runner of the switch's library too (plans/003 11 R6), each benchmark's ctest entry run on it as well.
if(TARGET pyco-switch)
    pyco_add_benchmark_runner(pyco-benchmark-tests-switch pyco-switch "a switch, the switch's library")
endif()

# One ctest entry for each benchmark, so a failing one is named by its entry.
foreach(name fib fib_iterative tak loops primes collatz hash mandelbrot)
    add_test(NAME pyco-benchmark-${name} COMMAND pyco-benchmark-tests ${name}_is_benchmarked)
    if(TARGET pyco-switch)
        add_test(NAME pyco-benchmark-switch-${name} COMMAND pyco-benchmark-tests-switch ${name}_is_benchmarked)
    endif()
endforeach()
add_test(NAME pyco-benchmark-boundary COMMAND pyco-benchmark-tests the_boundary_is_timed)
add_test(NAME pyco-benchmark-self-test COMMAND pyco-benchmark-tests the_runner_reports_a_wrong_benchmark)
