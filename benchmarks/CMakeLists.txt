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
if(PYCO_VM_SWITCH_DISPATCH OR MSVC)
    set(PYCO_BENCHMARK_DISPATCH "a switch")
else()
    set(PYCO_BENCHMARK_DISPATCH "computed goto")
endif()
# The programs are read where they lie, so a program edited needs no rebuild.
target_compile_definitions(pyco-benchmark-objects PRIVATE
    "PYCO_BENCHMARK_DIRECTORY=\"${CMAKE_CURRENT_SOURCE_DIR}\""
    "PYCO_BENCHMARK_BUILD=\"${CMAKE_BUILD_TYPE}\""
    "PYCO_BENCHMARK_DISPATCH=\"${PYCO_BENCHMARK_DISPATCH}\"")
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
        VERBATIM
        COMMAND_EXPAND_LISTS)
    add_custom_target(pyco-benchmark-check DEPENDS "${PYCO_BENCHMARK_STAMP}")
else()
    # MSVC has no nm: the check is done by hand there, as the dependency check is (docs/claude/verification.md).
    add_custom_target(pyco-benchmark-check)
endif()

add_executable(pyco-benchmark-tests $<TARGET_OBJECTS:pyco-benchmark-objects>)
if(PYCO_SANITIZE AND NOT MSVC)
    target_sources(pyco-benchmark-tests PRIVATE "${PROJECT_SOURCE_DIR}/tests/test/sanitizer_options.cpp")
endif()
target_link_libraries(pyco-benchmark-tests PRIVATE pyco-test pyco)
pyco_configure_target(pyco-benchmark-tests)
add_dependencies(pyco-benchmark-tests pyco-dependency-check pyco-benchmark-check)

# One ctest entry for each benchmark, so a failing one is named by its entry.
foreach(name fib fib_iterative tak loops primes collatz hash mandelbrot)
    add_test(NAME pyco-benchmark-${name} COMMAND pyco-benchmark-tests ${name}_is_benchmarked)
endforeach()
add_test(NAME pyco-benchmark-boundary COMMAND pyco-benchmark-tests the_boundary_is_timed)
add_test(NAME pyco-benchmark-self-test COMMAND pyco-benchmark-tests the_runner_reports_a_wrong_benchmark)
