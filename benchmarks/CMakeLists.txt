# benchmarks/: the benchmarks against C++ (plans/003 11). Each benchmark is benchmarks/<name>/<name>.pyco and its C++
# references, <name>.cpp; the runner, pyco-script-benchmark-tests, is a suite of the test framework and a host of
# pyco-script/pyco_script.h alone, which pyco_script_benchmark_check.cmake holds it to before it links. ctest runs each
# benchmark at its ctest size, its result checked and never its time; `pyco-script-benchmark-tests --benchmark` runs the
# full sizes and prints the table.

# The preset's case limit, which the runner is built on as every suite is (AQ220, AQ225; tests/CMakeLists.txt).
add_compile_definitions(PYCO_SCRIPT_CASE_SECONDS=${PYCO_SCRIPT_CASE_SECONDS})

# The runner's own objects, its cases and the references, which the check reads; the test framework's are not its.
add_library(pyco-script-benchmark-objects OBJECT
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
    counted/counted.cpp
    arrays/arrays.cpp
    constants/constants.cpp
    particles/particles.cpp
    matrices/matrices.cpp
    nbody/nbody.cpp
    words/words.cpp
    sorted/sorted.cpp
    built/built.cpp
    states/states.cpp
    sorted_by/sorted_by.cpp
    shapes/shapes.cpp
    baked/baked.cpp
    totals/totals.cpp
    chosen/chosen.cpp
    flock/flock.cpp
    turrets/turrets.cpp
    wholes/wholes.cpp
    hosted/hosted.cpp
    boundary/boundary.cpp
    entries/entries.cpp
    batches/batches.cpp)
target_include_directories(pyco-script-benchmark-objects PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}" "${PROJECT_SOURCE_DIR}/tests")
target_link_libraries(pyco-script-benchmark-objects PRIVATE pyco_script)
# The programs are read where they lie, so a program edited needs no rebuild.
target_compile_definitions(pyco-script-benchmark-objects PRIVATE
    "PYCO_SCRIPT_BENCHMARK_DIRECTORY=\"${CMAKE_CURRENT_SOURCE_DIR}\""
    "PYCO_SCRIPT_BENCHMARK_BUILD=\"${CMAKE_BUILD_TYPE}\"")
pyco_script_configure_target(pyco-script-benchmark-objects)

if(CMAKE_NM)
    set(PYCO_SCRIPT_BENCHMARK_STAMP "${CMAKE_CURRENT_BINARY_DIR}/pyco_script_benchmark_check.stamp")
    add_custom_command(
        OUTPUT "${PYCO_SCRIPT_BENCHMARK_STAMP}"
        COMMAND "${CMAKE_COMMAND}"
            "-DNM=${CMAKE_NM}"
            "-DMODULES=${PYCO_SCRIPT_MODULES}"
            "-DOBJECTS=$<TARGET_OBJECTS:pyco-script-benchmark-objects>"
            -P "${PROJECT_SOURCE_DIR}/cmake/pyco_script_benchmark_check.cmake"
        COMMAND "${CMAKE_COMMAND}" -E touch "${PYCO_SCRIPT_BENCHMARK_STAMP}"
        DEPENDS pyco-script-benchmark-objects "$<TARGET_OBJECTS:pyco-script-benchmark-objects>" "${PROJECT_SOURCE_DIR}/cmake/pyco_script_benchmark_check.cmake"
        COMMENT "Checking that the benchmark runner uses pyco-script/pyco_script.h alone"
        VERBATIM)
    add_custom_target(pyco-script-benchmark-check DEPENDS "${PYCO_SCRIPT_BENCHMARK_STAMP}")
else()
    # MSVC has no nm: the check is done by hand there, as the dependency check is (docs/claude/verification.md).
    add_custom_target(pyco-script-benchmark-check)
endif()

# pyco_script_add_benchmark_runner(<target> <library> <dispatch>): the runner's objects linked to one library, the VM's
# dispatch its header names given by runner/dispatch.cpp, compiled into this executable alone, since the objects are
# shared.
function(pyco_script_add_benchmark_runner target library dispatch)
    add_executable(${target} $<TARGET_OBJECTS:pyco-script-benchmark-objects> runner/dispatch.cpp)
    target_compile_definitions(${target} PRIVATE "PYCO_SCRIPT_BENCHMARK_DISPATCH=\"${dispatch}\"")
    if(PYCO_SCRIPT_SANITIZE AND NOT MSVC)
        target_sources(${target} PRIVATE "${PROJECT_SOURCE_DIR}/tests/test/sanitizer_options.cpp")
    endif()
    # pyco-script-test brings libpyco_script.a. Another library goes first, so the linker takes every member from it
    # before libpyco_script.a comes after; libpyco_script.a itself is not named twice.
    if(library STREQUAL "pyco_script")
        target_link_libraries(${target} PRIVATE pyco-script-test)
    else()
        target_link_libraries(${target} PRIVATE ${library} pyco-script-test)
    endif()
    pyco_script_configure_target(${target})
    add_dependencies(${target} pyco-script-dependency-check pyco-script-benchmark-check)
endfunction()

if(PYCO_SCRIPT_VM_SWITCH_DISPATCH OR MSVC)
    pyco_script_add_benchmark_runner(pyco-script-benchmark-tests pyco_script "a switch")
else()
    pyco_script_add_benchmark_runner(pyco-script-benchmark-tests pyco_script "computed goto")
endif()
# On release, the runner of the switch's library too (plans/003 11 R6), each benchmark's ctest entry run on it as well.
if(TARGET pyco-script-switch)
    pyco_script_add_benchmark_runner(pyco-script-benchmark-tests-switch pyco-script-switch "a switch, the switch's library")
endif()

# One ctest entry for each benchmark, so a failing one is named by its entry.
foreach(name fib fib_iterative tak loops primes collatz hash mandelbrot appended passed calls_0 calls_1 calls_4 calls_16 sum_index sum_for pushed sieve fixed_index fixed_for copied_under copied_over particles transforms compositions
        nbody words sorted_structs sorted_keys built states calls_through host_numbers host_struct host_property host_interface host_text host_callback host_emit totals calls_kept calls_through_kept
        chosen flock turrets wholes wholes_called)
    add_test(NAME pyco-script-benchmark-${name} COMMAND pyco-script-benchmark-tests ${name}_is_benchmarked)
    if(TARGET pyco-script-switch)
        add_test(NAME pyco-script-benchmark-switch-${name} COMMAND pyco-script-benchmark-tests-switch ${name}_is_benchmarked)
    endif()
endforeach()
add_test(NAME pyco-script-benchmark-boundary COMMAND pyco-script-benchmark-tests the_boundary_is_timed)
add_test(NAME pyco-script-benchmark-entries COMMAND pyco-script-benchmark-tests the_entries_are_timed)
add_test(NAME pyco-script-benchmark-batches COMMAND pyco-script-benchmark-tests the_batches_are_timed)
add_test(NAME pyco-script-benchmark-compile COMMAND pyco-script-benchmark-tests the_compile_is_timed)
add_test(NAME pyco-script-benchmark-self-test COMMAND pyco-script-benchmark-tests the_runner_reports_a_wrong_benchmark)

# _execute on its 64-byte boundary in the runner the windows time (AQ340, tools/verification/dispatch_check.py
# --linked): the object's start is held by the dispatch check, and this holds that the link kept it. dev and release,
# as the dispatch check's entry.
if(NOT PYCO_SCRIPT_VM_SWITCH_DISPATCH AND NOT MSVC AND CMAKE_BUILD_TYPE MATCHES "^(Release|RelWithDebInfo)$")
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    add_test(NAME pyco-script-execute-aligned
        COMMAND "${Python3_EXECUTABLE}" -I "${PROJECT_SOURCE_DIR}/tools/verification/dispatch_check.py" --linked
            "$<TARGET_FILE:pyco-script-benchmark-tests>")
endif()
