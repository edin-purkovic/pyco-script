// benchmarks/runner/run_benchmarks.cpp - pyco-script-benchmark-tests: the benchmarks against C++ (plans/003 11), a host
// of pyco-script/pyco_script.h alone, which the build's check holds to that (cmake/pyco_script_benchmark_check.cmake),
// so what it measures is what an embedder gets. Each benchmark is a case: its program, read at run time from
// benchmarks/<name>/<name>.pyco, compiled at O0 and optimized, its entry found once and called at its ctest size and a
// second size, every result held to the plain C++ reference, the checked one and the value checked in, the two sizes'
// results different, so a reference folded on a constant input fails (R7). A result is checked always; a time never
// (V10, D3).
//
// `--benchmark` reruns every case at its full size and prints the table: a header naming the machine, then a line for
// each benchmark with its C++ times, plain and checked, Pyco Script's at O0 and optimized, each the least and the
// median of 5 timed runs after a warm-up, the ratios, and the result; then the boundary's cost of a call through
// pyco_script.h, and an entry's by what it takes and gives. It sets --case-seconds=0, since the full sizes pass the
// per-case limit.

#include "benchmarks.h"
#include "batches/batches.h"
#include "entries/entries.h"
#include "hosted/hosted.h"

#include "test/test.h"

#include <pyco-script/pyco_script.h>

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(__APPLE__)
#include <sys/sysctl.h>
#endif
#if !defined(_WIN32)
#include <sys/utsname.h>
#endif

using namespace pyco_script;

int32_t (*volatile benchmarks::fib_self)(int32_t n) = benchmarks::fib_both_calls_of;

// The VM's dispatch of the library this runner links (runner/dispatch.cpp).
const char *benchmark_dispatch();

namespace
{
    // A benchmark's entry: its signature as a host writes it, how many ints it takes, and what it gives.
    struct _signature_t
    {
        const char *text;
        uint32_t parameter_count;
        value_type_t result;
    };

    // One benchmark: its directory and program under benchmarks/, its entry, the sizes it runs at, the results checked
    // in at the two small ones (from its references at the build that added it, and the auditor's run of them for the
    // ctest size), and its references. A full size is set to give the plain C++ reference 15 ms or more and Pyco Script
    // optimized 1 s at most, on release (Apple M4 Pro), and set again once a baseline's or a window's launch has read
    // the reference under 10.5 ms (006/05 R8). A size set before that rule, for 10 ms, that never read so is kept, so
    // its line stays held against older baselines.
    struct _benchmark_t
    {
        const char *name;
        const char *entry;
        _signature_t signature;
        int32_t full[3];
        int32_t guard[3]; // about an eighth of the full size's work, which R7's growth guard times beside it
        int32_t ctest[3];
        int32_t second[3];
        uint64_t ctest_result; // the result's bits, as benchmarks.h gives them
        uint64_t second_result;
        benchmarks::plain_t plain;
        benchmarks::checked_t checked;
        benchmarks::plain_t both_calls; // fib's, which keeps both its calls; null for the rest
        const char *program;            // its program under benchmarks/: null for <name>/<name>.pyco
    };

    const _benchmark_t _BENCHMARKS[] = {
        {"fib", "fib", {"function(n int) int", 1, value_type_t::int32}, {35}, {31}, {20}, {10}, 6765, 55, benchmarks::fib, benchmarks::fib_checked, benchmarks::fib_both_calls},
        {"fib_iterative", "fib_iterative", {"function(n int) uint64", 1, value_type_t::uint64}, {50000000}, {6250000}, {90}, {45}, 2880067194370816120ull, 1134903170, benchmarks::fib_iterative, benchmarks::fib_iterative_checked, nullptr},
        {"tak", "tak", {"function(a int, b int, c int) int", 3, value_type_t::int32}, {32, 16, 8}, {28, 14, 7}, {12, 8, 4}, {9, 6, 2}, 5, 6, benchmarks::tak, benchmarks::tak_checked, nullptr},
        {"loops", "loops", {"function(n int) int64", 1, value_type_t::int64}, {5000}, {1768}, {100}, {50}, 25581, 6321, benchmarks::loops, benchmarks::loops_checked, nullptr},
        {"primes", "primes", {"function(n int) int", 1, value_type_t::int32}, {400000}, {100000}, {2000}, {1000}, 303, 168, benchmarks::primes, benchmarks::primes_checked, nullptr},
        {"collatz", "collatz", {"function(n int) int", 1, value_type_t::int32}, {200000}, {25000}, {2000}, {1000}, 1161, 871, benchmarks::collatz, benchmarks::collatz_checked, nullptr},
        {"hash", "hash", {"function(n int) uint32", 1, value_type_t::uint32}, {20000000}, {2500000}, {10000}, {5000}, 268611349, 2368165789u, benchmarks::hash, benchmarks::hash_checked, nullptr},
        {"mandelbrot", "mandelbrot", {"function(n int) int", 1, value_type_t::int32}, {500}, {177}, {40}, {20}, 423, 110, benchmarks::mandelbrot, benchmarks::mandelbrot_checked, nullptr},
        // A counted value's costs (plans/005-data 06 R26), sized from the shipped VM's figures
        // (snapshots/005-05-measure/ run_vm.log, 06-1b at 17:57 on 2026-11-13); calls_16 by README's rule from 12-1's
        // first run (C++ 6.70 ms at 9,000,000, Pyco Script 192 ms, 12 R1), so 15,000,000 as the others.
        {"appended", "appended", {"function(n int) int", 1, value_type_t::int32}, {40000000}, {5000000}, {1000}, {500}, 1000, 500, benchmarks::appended, benchmarks::appended_checked, nullptr, "counted/counted.pyco"},
        {"passed", "passed", {"function(n int) int", 1, value_type_t::int32}, {9000000}, {1125000}, {1000}, {500}, 3000, 1500, benchmarks::passed, benchmarks::passed_checked, nullptr, "counted/counted.pyco"},
        {"calls_0", "calls_0", {"function(n int) int", 1, value_type_t::int32}, {24000000}, {3000000}, {1000}, {500}, 1000, 500, benchmarks::calls, benchmarks::calls_checked, nullptr, "counted/counted.pyco"},
        {"calls_1", "calls_1", {"function(n int) int", 1, value_type_t::int32}, {24000000}, {3000000}, {1000}, {500}, 1000, 500, benchmarks::calls, benchmarks::calls_checked, nullptr, "counted/counted.pyco"},
        {"calls_4", "calls_4", {"function(n int) int", 1, value_type_t::int32}, {24000000}, {3000000}, {1000}, {500}, 1000, 500, benchmarks::calls, benchmarks::calls_checked, nullptr, "counted/counted.pyco"},
        {"calls_16", "calls_16", {"function(n int) int", 1, value_type_t::int32}, {24000000}, {3000000}, {1000}, {500}, 1000, 500, benchmarks::calls, benchmarks::calls_checked, nullptr, "counted/counted.pyco"},
        // R7's array kernels (06 R7, R26), sized from R7's design figures (snapshots/005-06-measure/run.log) until the
        // stage's run alone measures the shipped VM's.
        {"sum_index", "sum_index", {"function(n int) int", 1, value_type_t::int32}, {120000}, {15000}, {20}, {10}, 19980, 9990, benchmarks::sum_index, benchmarks::sum_index_checked, nullptr, "arrays/arrays.pyco"},
        {"sum_for", "sum_for", {"function(n int) int", 1, value_type_t::int32}, {120000}, {15000}, {20}, {10}, 19980, 9990, benchmarks::sum_index, benchmarks::sum_index_checked, nullptr, "arrays/arrays.pyco"},
        {"pushed", "pushed", {"function(n int) int", 1, value_type_t::int32}, {32000}, {4000}, {20}, {10}, 20190, 10045, benchmarks::pushed, benchmarks::pushed_checked, nullptr, "arrays/arrays.pyco"},
        {"sieve", "sieve", {"function(n int) int", 1, value_type_t::int32}, {9000000}, {1125000}, {2000}, {1000}, 303, 168, benchmarks::sieve, benchmarks::sieve_checked, nullptr, "arrays/arrays.pyco"},
        // A fixed array's (005/06-2c), sum_index's sizes until the stage's run alone measures them; its reference.
        {"fixed_index", "fixed_index", {"function(n int) int", 1, value_type_t::int32}, {120000}, {15000}, {20}, {10}, 19980, 9990, benchmarks::sum_index, benchmarks::sum_index_checked, nullptr, "arrays/arrays.pyco"},
        {"fixed_for", "fixed_for", {"function(n int) int", 1, value_type_t::int32}, {120000}, {15000}, {20}, {10}, 19980, 9990, benchmarks::sum_index, benchmarks::sum_index_checked, nullptr, "arrays/arrays.pyco"},
        // R36's kernels, sized by README's rule in 06-2a's window (C++ 15.8 and 61.2 ns a copy); n(n+1)/2 mod 65536.
        {"copied_under", "copied_under", {"function(n int) int", 1, value_type_t::int32}, {700000}, {87500}, {20}, {10}, 210, 55, benchmarks::copied_under, benchmarks::copied_under_checked, nullptr, "constants/constants.pyco"},
        {"copied_over", "copied_over", {"function(n int) int", 1, value_type_t::int32}, {200000}, {25000}, {20}, {10}, 210, 55, benchmarks::copied_over, benchmarks::copied_over_checked, nullptr, "constants/constants.pyco"},
        // Q6's kernel on 08-1's rows (plans/005-data 08): 10,000 particles, the full size by README's rule from Q6's
        // C++ figure (2.84 ms for 500 steps, snapshots/005-08-1-plan.md), so 2,000 steps; its results from the C++
        // references.
        {"particles", "particles", {"function(n int) uint32", 1, value_type_t::uint32}, {3100}, {388}, {4}, {2}, 941628277, 2892580877u, benchmarks::particles, benchmarks::particles_checked, nullptr},
        // Q6's matrix kernels on 08-2's rows: `m * v` over 1,000 points and `m * r` over 100 frames, the full sizes by
        // README's rule from 12-1's first run (C++ 3.22 ms at 3,000 and 6.72 ms at 21,000 rounds, 12 R1), so 11,000 and
        // 35,000; their results from the C++ references.
        {"transforms", "transforms", {"function(n int) uint32", 1, value_type_t::uint32}, {11000}, {1375}, {4}, {2}, 2157707845u, 3449553477u, benchmarks::transforms, benchmarks::transforms_checked, nullptr, "matrices/matrices.pyco"},
        {"compositions", "compositions", {"function(n int) uint32", 1, value_type_t::uint32}, {35000}, {4375}, {4}, {2}, 129708389, 1681600869, benchmarks::compositions, benchmarks::compositions_checked, nullptr, "matrices/matrices.pyco"},
        // W13's kernels (plans/005-data 12 R2), their full sizes by README's rule from 12-1's first run (12 R1, the
        // README's set gives each figure), their guard sizes an eighth of that, their results from the C++ references.
        {"nbody", "nbody", {"function(n int) uint32", 1, value_type_t::uint32}, {3500}, {438}, {4}, {2}, 3489524275u, 2534046579u, benchmarks::nbody, benchmarks::nbody_checked, nullptr},
        {"words", "words", {"function(n int) uint32", 1, value_type_t::uint32}, {230000}, {28750}, {100}, {50}, 4130638859u, 333478230, benchmarks::words, benchmarks::words_checked, nullptr},
        {"sorted_structs", "sorted_structs", {"function(n int) uint32", 1, value_type_t::uint32}, {330000}, {41250}, {100}, {50}, 1586736692, 2442673782u, benchmarks::sorted_structs, benchmarks::sorted_structs_checked, nullptr, "sorted/sorted.pyco"},
        {"sorted_keys", "sorted_keys", {"function(n int) uint32", 1, value_type_t::uint32}, {340000}, {42500}, {100}, {50}, 3265865914u, 3521170469u, benchmarks::sorted_keys, benchmarks::sorted_keys_checked, nullptr, "sorted/sorted.pyco"},
        {"built", "built", {"function(n int) uint32", 1, value_type_t::uint32}, {80000}, {10000}, {100}, {50}, 2120311223, 3552820392u, benchmarks::built, benchmarks::built_checked, nullptr},
        {"states", "states", {"function(n int) uint32", 1, value_type_t::uint32}, {4200}, {525}, {4}, {2}, 3458304882u, 806186045, benchmarks::states, benchmarks::states_checked, nullptr},
        // calls_1's loop through a function value (plans/006-abstraction 01 R2), its sizes calls_1's.
        {"calls_through", "calls_through", {"function(n int) int", 1, value_type_t::int32}, {24000000}, {3000000}, {1000}, {500}, 1000, 500, benchmarks::calls_through, benchmarks::calls_through_checked, nullptr, "counted/counted.pyco"},
        // M4b's kernels (plans/006-abstraction 05 X13), their sizes by the same rule, their results from the C++
        // references.
        {"sorted_by", "sorted_by", {"function(n int) uint32", 1, value_type_t::uint32}, {240000}, {30000}, {100}, {50}, 3214509021u, 1437346885, benchmarks::sorted_by, benchmarks::sorted_by_checked, nullptr, "sorted_by/sorted_by.pyco"},
        {"sorted_by_captured", "sorted_by_captured", {"function(n int) uint32", 1, value_type_t::uint32}, {240000}, {30000}, {100}, {50}, 3214509021u, 1437346885, benchmarks::sorted_by_captured, benchmarks::sorted_by_captured_checked, nullptr, "sorted_by/sorted_by.pyco"},
        {"shapes", "shapes", {"function(n int) uint32", 1, value_type_t::uint32}, {20000}, {2500}, {4}, {2}, 1207093320, 1203910816, benchmarks::shapes, benchmarks::shapes_checked, nullptr, "shapes/shapes.pyco"},
        {"shapes_grown", "shapes_grown", {"function(n int) uint32", 1, value_type_t::uint32}, {10000}, {1250}, {4}, {2}, 1215368976, 1212209216, benchmarks::shapes_grown, benchmarks::shapes_grown_checked, nullptr, "shapes/shapes.pyco"},
        {"baked", "baked", {"function(n int) uint32", 1, value_type_t::uint32}, {10000000}, {1250000}, {1000}, {500}, 2834860809u, 2923884457u, benchmarks::baked, benchmarks::baked_checked, nullptr, "baked/baked.pyco"},
        {"unbaked", "unbaked", {"function(n int) uint32", 1, value_type_t::uint32}, {10000000}, {1250000}, {1000}, {500}, 2834860809u, 2923884457u, benchmarks::unbaked, benchmarks::unbaked_checked, nullptr, "baked/baked.pyco"},
        // A host's functions called from a script (plans/007-boundary 02), their sizes by the same rule.
        {"host_numbers", "host_numbers", {"function(n int) int", 1, value_type_t::int32}, {21000000}, {2625000}, {1000}, {500}, 500, 250, benchmarks::host_numbers, benchmarks::host_numbers_checked, nullptr, "hosted/hosted.pyco"},
        {"host_struct", "host_struct", {"function(n int) int", 1, value_type_t::int32}, {21000000}, {2625000}, {1000}, {500}, 999, 499, benchmarks::host_struct, benchmarks::host_struct_checked, nullptr, "hosted/hosted.pyco"},
        {"host_property", "host_property", {"function(n int) int", 1, value_type_t::int32}, {13000000}, {1625000}, {1000}, {500}, 500, 250, benchmarks::host_property, benchmarks::host_property_checked, nullptr, "hosted/hosted.pyco"},
        {"host_interface", "host_interface", {"function(n int) int", 1, value_type_t::int32}, {21000000}, {2625000}, {1000}, {500}, 2500, 1250, benchmarks::host_interface, benchmarks::host_interface_checked, nullptr, "hosted/hosted.pyco"},
        {"host_text", "host_text", {"function(n int) int", 1, value_type_t::int32}, {1000000}, {125000}, {1000}, {500}, 5000, 2500, benchmarks::host_text, benchmarks::host_text_checked, nullptr, "hosted/hosted.pyco"},
        {"host_callback", "host_callback", {"function(n int) int", 1, value_type_t::int32}, {9000000}, {1125000}, {1000}, {500}, 1500, 750, benchmarks::host_callback, benchmarks::host_callback_checked, nullptr, "hosted/hosted.pyco"},
        {"host_emit", "host_emit", {"function(n int) int", 1, value_type_t::int32}, {21000000}, {2625000}, {1000}, {500}, 500, 250, benchmarks::host_emit, benchmarks::host_emit_checked, nullptr, "hosted/hosted.pyco"},
        // M6's kernel (plans/008-speed 02 P), past the floors' ratio, so the ceiling sets its size; its results from
        // the C++ references.
        {"totals", "totals", {"function(n int) uint32", 1, value_type_t::uint32}, {50000}, {6250}, {4}, {2}, 1712127669, 3022541311u, benchmarks::totals, benchmarks::totals_checked, nullptr},
        // calls_1 and calls_through where no caller takes the callee (plans/008-speed 03): their sizes and references.
        {"calls_kept", "calls_kept", {"function(n int) int", 1, value_type_t::int32}, {24000000}, {3000000}, {1000}, {500}, 1000, 500, benchmarks::calls, benchmarks::calls_checked, nullptr, "counted/counted.pyco"},
        {"calls_through_kept", "calls_through_kept", {"function(n int) int", 1, value_type_t::int32}, {24000000}, {3000000}, {1000}, {500}, 1000, 500, benchmarks::calls_through, benchmarks::calls_through_checked, nullptr, "counted/counted.pyco"},
        // Stage 06's kernels (plans/008-speed 06 W3), their sizes by the same rule, their results from the C++
        // references.
        {"chosen", "chosen", {"function(n int) uint32", 1, value_type_t::uint32}, {200000}, {25000}, {200}, {100}, 1447781603, 2498371481u, benchmarks::chosen, benchmarks::chosen_checked, nullptr},
        {"flock", "flock", {"function(n int) uint32", 1, value_type_t::uint32}, {17500}, {2188}, {40}, {20}, 4099831516u, 1737112354, benchmarks::flock, benchmarks::flock_checked, nullptr},
        {"turrets", "turrets", {"function(n int) uint32", 1, value_type_t::uint32}, {18500}, {2313}, {100}, {50}, 4201222197u, 3944832101u, benchmarks::turrets, benchmarks::turrets_checked, nullptr},
        {"wholes", "wholes", {"function(n int) uint32", 1, value_type_t::uint32}, {3500}, {438}, {10}, {5}, 1234943965, 1836760587, benchmarks::wholes, benchmarks::wholes_checked, nullptr},
        {"wholes_called", "wholes_called", {"function(n int) uint32", 1, value_type_t::uint32}, {3500}, {438}, {10}, {5}, 1234943965, 1836760587, benchmarks::wholes, benchmarks::wholes_checked, nullptr, "wholes/wholes.pyco"},
    };

    bool _benchmarking = false; // --benchmark: the full sizes, timed

    // A value's bits as benchmarks.h gives a reference's: a signed type's sign-extended, an unsigned one's
    // zero-extended.
    uint64_t _bits_of(const value_t &value)
    {
        switch (value.type)
        {
        case value_type_t::int32:
            return static_cast<uint64_t>(static_cast<int64_t>(value.as.int32));
        case value_type_t::int64:
            return static_cast<uint64_t>(value.as.int64);
        case value_type_t::uint32:
            return value.as.uint32;
        case value_type_t::uint64:
            return value.as.uint64;
        default:
            return UINT64_MAX;
        }
    }

    // A program's text, `program` under the directory CMake gives, into what it returns, which the caller frees; null
    // when it can't be read.
    char *_read_program(const char *program, uint32_t *length)
    {
        char path[512];
        snprintf(path, sizeof(path), "%s/%s", PYCO_SCRIPT_BENCHMARK_DIRECTORY, program);
        FILE *file = test::open_input(path, "rb");
        if (!file)
        {
            printf("pyco-script-benchmark-tests: %s can't be opened\n", path);
            return nullptr;
        }
        fseek(file, 0, SEEK_END);
        long size = ftell(file);
        fseek(file, 0, SEEK_SET);
        char *text = size >= 0 ? static_cast<char *>(malloc(static_cast<size_t>(size) + 1)) : nullptr;
        bool read = text && fread(text, 1, static_cast<size_t>(size), file) == static_cast<size_t>(size);
        fclose(file);
        if (!read)
        {
            free(text);
            return nullptr;
        }
        text[size] = 0;
        *length = static_cast<uint32_t>(size);
        return text;
    }

    // A program compiled at one level, its entry found once, and a context to call it in.
    struct _compiled_t
    {
        compiler_t *compiler;
        program_t *program;
        context_t *machine;
        function_t entry;
    };

    bool _compile(test::context_t *context, const char *path, const char *entry, const char *signature, bool unoptimized, _compiled_t *compiled)
    {
        *compiled = {};
        uint32_t length = 0;
        char *text = _read_program(path, &length);
        if (!text)
        {
            return false;
        }
        compiled->compiler = create_compiler({.allocator = context->allocator});
        compiled_t status = compiled->compiler ? compile_text(compiled->compiler, {.data = text, .length = length}, {.root = {}, .files = {}, .unoptimized = unoptimized, .without_debug_info = false, .warnings_as_errors = true, .compile_time_steps = 0, .host = benchmarks::hosted_host()}, &compiled->program) : compiled_t::none;
        free(text);
        if (status != compiled_t::compiled)
        {
            text_t diagnostics = compiled->compiler ? diagnostics_text(compiled->compiler) : text_t{};
            printf("pyco-script-benchmark-tests: %s did not compile (%u): %.*s\n", path, static_cast<uint32_t>(status), static_cast<int>(diagnostics.length), diagnostics.data);
            return false;
        }
        reason_t why = {};
        compiled->entry = find(compiled->program, entry, signature, &why);
        compiled->machine = create_context({.allocator = context->allocator, .recursion_limit = 0, .step_budget = 0, .register_capacity = 0});
        if (!compiled->entry._of || !compiled->machine)
        {
            printf("pyco-script-benchmark-tests: %s: %.*s, or no context\n", path, static_cast<int>(why.length), why.text);
            return false;
        }
        return true;
    }

    void _release(_compiled_t *compiled)
    {
        destroy(compiled->machine);
        destroy(compiled->program);
        destroy(compiled->compiler);
        *compiled = {};
    }

    // A host's value for an entry, by its address.
    template <typename T> argument_t _given(const T *value)
    {
        return {.address = value, .size = sizeof(T), .kind = argument_kind_t::value};
    }

    // The entry called with `arguments`: its result's bits into `bits`; false when it did not return.
    bool _run(const _compiled_t &compiled, const _signature_t &signature, const int32_t *arguments, uint64_t *bits)
    {
        argument_t values[4] = {};
        for (uint32_t index = 0; index < signature.parameter_count; index++)
        {
            values[index] = _given(&arguments[index]);
        }
        value_t result = {.type = signature.result, .as = {}};
        bool wide = signature.result == value_type_t::int64 || signature.result == value_type_t::uint64;
        values[signature.parameter_count] = {.address = &result.as, .size = wide ? 8u : 4u, .kind = argument_kind_t::value};
        call_status_t status = call(compiled.machine, compiled.entry, values, signature.parameter_count + 1);
        *bits = _bits_of(result);
        return status == call_status_t::returned;
    }

    // ---- timing --------------------------------------------------------------------------------------------------

    using _timed_t = void (*)(void *user_data); // one run of what is timed

    struct _times_t
    {
        double least; // nanoseconds a run, on the wall clock
        double median;
        double processor; // the least of the measurements' processor time, nanoseconds a run (R4)
        uint32_t repeats; // the runs in each measurement, so each takes 50 ms at least (R4)
    };

    // One warm-up, which also finds how many runs make a measurement of 50 ms at least, then 5 measurements of that
    // many on the wall clock; the least and the median, a run's.
    _times_t _time(_timed_t timed, void *user_data)
    {
        uint32_t repeats = 1;
        while (true)
        {
            uint64_t started = test::wall_nanoseconds();
            for (uint32_t run = 0; run < repeats; run++)
            {
                timed(user_data);
            }
            uint64_t taken = test::wall_nanoseconds() - started;
            if (taken >= 50000000 || repeats >= (1u << 30))
            {
                break;
            }
            repeats = taken == 0 ? repeats * 16 : (repeats * 2 > static_cast<uint32_t>(50000000ull * repeats / taken + 1) ? repeats * 2 : static_cast<uint32_t>(50000000ull * repeats / taken + 1));
        }
        double measured[5] = {};
        double processor = 0;
        for (uint32_t measurement = 0; measurement < 5; measurement++)
        {
            uint64_t started = test::wall_nanoseconds();
            uint64_t started_processor = test::process_nanoseconds();
            for (uint32_t run = 0; run < repeats; run++)
            {
                timed(user_data);
            }
            measured[measurement] = static_cast<double>(test::wall_nanoseconds() - started) / repeats;
            double used = static_cast<double>(test::process_nanoseconds() - started_processor) / repeats;
            processor = measurement == 0 || used < processor ? used : processor;
        }
        for (uint32_t i = 1; i < 5; i++)
        {
            for (uint32_t j = i; j > 0 && measured[j - 1] > measured[j]; j--)
            {
                double swapped = measured[j];
                measured[j] = measured[j - 1];
                measured[j - 1] = swapped;
            }
        }
        return {.least = measured[0], .median = measured[2], .processor = processor, .repeats = repeats};
    }

    // What a timed run reads and where it leaves its result, so nothing it computes is unused.
    struct _timing_t
    {
        const _benchmark_t *benchmark;
        const int32_t *arguments; // the size timed: the full one, or the guard's
        const _compiled_t *compiled;
        benchmarks::plain_t plain;
        benchmarks::checked_t checked;
        uint64_t result;
        bool returned;
    };

    void _time_plain(void *user_data)
    {
        _timing_t *timing = static_cast<_timing_t *>(user_data);
        timing->result = timing->plain(timing->arguments);
    }

    void _time_checked(void *user_data)
    {
        _timing_t *timing = static_cast<_timing_t *>(user_data);
        timing->returned = timing->checked(timing->arguments, &timing->result);
    }

    void _time_pyco(void *user_data)
    {
        _timing_t *timing = static_cast<_timing_t *>(user_data);
        timing->returned = _run(*timing->compiled, timing->benchmark->signature, timing->arguments, &timing->result);
    }

    void _print_times(const char *what, const _times_t &times)
    {
        printf(" %s %.2f/%.2f ms (processor %.2f, %u a measurement)", what, times.least / 1e6, times.median / 1e6, times.processor / 1e6, times.repeats);
    }

    // ---- R7's guards, printed and never failing on time (D3, V10) --------------------------------------------------

    // Whether the plain reference's time grew from its guard size to its full size by a quarter of Pyco Script's growth
    // at least, Pyco Script's at O0: with the passes left out, every loop and call runs as the source has it, so its
    // time measures the work, and a reference the C++ compiler folded, closing a loop into a formula, grows by far
    // less. O0 and not the optimized build, whose passes M3 leaves loops alone with but M6's optimizer may fold or
    // reduce too, and then the guard would set one optimizer against another (pyco-62, at 11-2).
    bool _grows_alike(double plain_guard, double plain_full, double pyco_guard, double pyco_full)
    {
        return plain_guard > 0 && pyco_guard > 0 && plain_full / plain_guard >= pyco_full / pyco_guard / 4;
    }

    // What a full size gives the plain reference at least when it is set, and what Pyco Script optimized takes at most
    // (006/05 R8, R2), both in nanoseconds. Past their ratio no size meets both, and the ceiling alone sets it.
    constexpr double _SIZING_FLOOR = 15e6;
    constexpr double _CEILING = 1e9;
    constexpr double _CEILING_RATIO = _CEILING / _SIZING_FLOOR;

    // Whether Pyco Script optimized takes that many times its reference's time or more (005/06 R32).
    bool _past_the_ratio(double plain_least, double pyco_least)
    {
        return plain_least > 0 && pyco_least >= _CEILING_RATIO * plain_least;
    }

    // Whether a size times well: the plain reference 10 ms at least, so the clock is no part of it, and Pyco Script
    // optimized its ceiling at most (R2); past the ratio, the ceiling alone, the reference 1 ms at least, since a
    // measurement repeats it until 50 ms have passed (005/06 R32).
    bool _within_floors(double plain_least, double pyco_least)
    {
        return plain_least >= (_past_the_ratio(plain_least, pyco_least) ? 1e6 : 10e6) && pyco_least <= _CEILING;
    }

    // Whether the boundary's cost of one call is under 1% of a benchmark's time, so the call is no part of it.
    bool _boundary_negligible(double boundary, double pyco_least)
    {
        return boundary <= pyco_least / 100;
    }

    // Each benchmark's full size's least times, for the boundary's guard and `--against`.
    struct _measured_t
    {
        const char *name;
        double plain; // the least
        double pyco;  // optimized's least
        double plain_median;
        double pyco_median;
        bool timed;
    };

    _measured_t _measured[sizeof(_BENCHMARKS) / sizeof(_BENCHMARKS[0])] = {};
    uint32_t _measured_count = 0;
    const char *_against = nullptr; // --against=<file>: a table this run's is set beside

    // The full size's line (`--benchmark`): every time and ratio, every result held to the plain reference's.
    void _benchmark(test::context_t *context, const _benchmark_t &benchmark, const _compiled_t &at_o0, const _compiled_t &optimized)
    {
        _timing_t timing = {.benchmark = &benchmark, .arguments = benchmark.full, .compiled = nullptr, .plain = benchmark.plain, .checked = benchmark.checked, .result = 0, .returned = true};
        _times_t plain = _time(_time_plain, &timing);
        uint64_t expected = timing.result;
        _times_t checked = _time(_time_checked, &timing);
        PYCO_SCRIPT_CHECK(context, timing.returned && timing.result == expected);
        _times_t both = {};
        if (benchmark.both_calls)
        {
            timing.plain = benchmark.both_calls;
            both = _time(_time_plain, &timing);
            PYCO_SCRIPT_CHECK(context, timing.result == expected);
        }
        timing.compiled = &at_o0;
        _times_t o0 = _time(_time_pyco, &timing);
        PYCO_SCRIPT_CHECK(context, timing.returned && timing.result == expected);
        timing.compiled = &optimized;
        _times_t best = _time(_time_pyco, &timing);
        PYCO_SCRIPT_CHECK(context, timing.returned && timing.result == expected);
        printf("pyco-script-benchmark-tests: %s(%d", benchmark.name, benchmark.full[0]);
        for (uint32_t index = 1; index < benchmark.signature.parameter_count; index++)
        {
            printf(", %d", benchmark.full[index]);
        }
        printf("):");
        _print_times("C++", plain);
        _print_times("C++ checked", checked);
        if (benchmark.both_calls)
        {
            _print_times("C++ both calls", both);
        }
        _print_times("Pyco Script O0", o0);
        _print_times("Pyco Script optimized", best);
        printf("; optimized / C++ %.1fx, / C++ checked %.1fx", best.least / plain.least, best.least / checked.least);
        if (benchmark.both_calls)
        {
            printf(", / C++ both calls %.1fx", best.least / both.least);
        }
        printf("; result %llu\n", static_cast<unsigned long long>(expected));
        // The guards: the plain reference and Pyco Script at O0 again at the guard size.
        timing.arguments = benchmark.guard;
        timing.plain = benchmark.plain;
        _times_t plain_guard = _time(_time_plain, &timing);
        timing.compiled = &at_o0;
        _times_t pyco_guard = _time(_time_pyco, &timing);
        PYCO_SCRIPT_CHECK(context, timing.returned);
        bool grows = _grows_alike(plain_guard.least, plain.least, pyco_guard.least, o0.least);
        bool floors = _within_floors(plain.least, best.least);
        char outside[128];
        snprintf(outside, sizeof(outside), ", WARNING: outside the floors, C++ 10 ms at least (1 ms past %.0fx) and Pyco Script 1 s at most", _CEILING_RATIO);
        char past[64];
        snprintf(past, sizeof(past), ", past %.0fx: the ceiling alone sets its size (R32)", _CEILING_RATIO);
        printf("pyco-script-benchmark-tests: %s's guards: from its guard size to its full, C++ grew %.1fx and Pyco Script at O0 %.1fx%s; C++ %.2f ms, Pyco Script %.2f ms%s\n", benchmark.name, plain.least / plain_guard.least, o0.least / pyco_guard.least,
               grows ? "" : ", WARNING: the reference grew by less than a quarter of Pyco Script's growth, as one the compiler folded would", plain.least / 1e6, best.least / 1e6,
               !floors ? outside : _past_the_ratio(plain.least, best.least) ? past : "");
        if (_measured_count < sizeof(_measured) / sizeof(_measured[0]))
        {
            _measured[_measured_count++] = {.name = benchmark.name, .plain = plain.least, .pyco = best.least, .plain_median = plain.median, .pyco_median = best.median, .timed = true};
        }
    }

    // What _verify finds wrong with a benchmark, the first of these.
    const char *const _CHECKED_IN = "its reference disagrees with the values checked in";
    const char *const _CHECKED = "its checked reference disagrees with its plain one";
    const char *const _BOTH_CALLS = "its reference of both calls disagrees with its plain one";
    const char *const _FOLDED = "its reference gives one result at both sizes, as one folded on a constant input would";
    const char *const _UNCOMPILED = "its program did not compile, or its entry was not found";
    const char *const _WRONG_AT_O0 = "Pyco Script's result at O0 disagrees with its reference's";
    const char *const _WRONG_OPTIMIZED = "Pyco Script's optimized result disagrees with its reference's";

    // The program a benchmark reads, under benchmarks/.
    void _program_of(const _benchmark_t &benchmark, char *path, size_t size)
    {
        if (benchmark.program)
        {
            snprintf(path, size, "%s", benchmark.program);
        }
        else
        {
            snprintf(path, size, "%s/%s.pyco", benchmark.name, benchmark.name);
        }
    }

    // Whether a benchmark is right at its two small sizes: each reference gives the value checked in, the checked one
    // the plain one's, the two sizes different results, so a reference folded on a constant input is found (R7), and
    // Pyco Script's program at O0 and optimized the references' result at both. Null when it is, or the first
    // disagreement, which the self-test holds a planted wrong benchmark to. The compiled programs go to `levels`, which
    // the caller releases, so a benchmark's case times them after.
    const char *_verify(test::context_t *context, const _benchmark_t &benchmark, _compiled_t *levels)
    {
        uint64_t ctest_plain = benchmark.plain(benchmark.ctest);
        uint64_t second_plain = benchmark.plain(benchmark.second);
        uint64_t ctest_checked = 0;
        uint64_t second_checked = 0;
        const char *wrong = nullptr;
        if (ctest_plain != benchmark.ctest_result || second_plain != benchmark.second_result)
        {
            wrong = _CHECKED_IN;
        }
        else if (!benchmark.checked(benchmark.ctest, &ctest_checked) || ctest_checked != ctest_plain || !benchmark.checked(benchmark.second, &second_checked) || second_checked != second_plain)
        {
            wrong = _CHECKED;
        }
        else if (benchmark.both_calls && benchmark.both_calls(benchmark.ctest) != ctest_plain)
        {
            wrong = _BOTH_CALLS;
        }
        else if (ctest_plain == second_plain)
        {
            wrong = _FOLDED;
        }
        char program[256];
        _program_of(benchmark, program, sizeof(program));
        for (uint32_t level = 0; level < 2 && !wrong; level++)
        {
            uint64_t ctest_result = 0;
            uint64_t second_result = 0;
            if (!_compile(context, program, benchmark.entry, benchmark.signature.text, level == 0, &levels[level]))
            {
                wrong = _UNCOMPILED;
            }
            else if (!_run(levels[level], benchmark.signature, benchmark.ctest, &ctest_result) || ctest_result != ctest_plain || !_run(levels[level], benchmark.signature, benchmark.second, &second_result) || second_result != second_plain)
            {
                wrong = level == 0 ? _WRONG_AT_O0 : _WRONG_OPTIMIZED;
            }
        }
        if (wrong)
        {
            printf("pyco-script-benchmark-tests: %s: %s\n", benchmark.name, wrong);
        }
        if (wrong == _CHECKED_IN)
        {
            // What the reference gives, so a kernel's results are checked in from its reference's output.
            printf("pyco-script-benchmark-tests: %s: its plain reference gives %llu at its ctest size and %llu at its second, the values checked in %llu and %llu\n", benchmark.name, static_cast<unsigned long long>(ctest_plain), static_cast<unsigned long long>(second_plain),
                   static_cast<unsigned long long>(benchmark.ctest_result), static_cast<unsigned long long>(benchmark.second_result));
        }
        return wrong;
    }

    // A benchmark's case: right at the small sizes always, and timed at its full size with `--benchmark`.
    void _run_benchmark(test::context_t *context, const _benchmark_t &benchmark)
    {
        _compiled_t levels[2] = {};
        bool verified = _verify(context, benchmark, levels) == nullptr;
        PYCO_SCRIPT_CHECK(context, verified);
        if (_benchmarking && verified)
        {
            _benchmark(context, benchmark, levels[0], levels[1]);
        }
        _release(&levels[0]);
        _release(&levels[1]);
    }

    // ---- the boundary's cost ---------------------------------------------------------------------------------------

    constexpr uint32_t _BOUNDARY_CALLS = 1000000;

    struct _boundary_t
    {
        const _compiled_t *compiled;
        function_t nothing;
        function_t four;
        int64_t sum;
        bool returned;
    };

    void _call_nothing(void *user_data)
    {
        _boundary_t *boundary = static_cast<_boundary_t *>(user_data);
        for (uint32_t index = 0; index < _BOUNDARY_CALLS; index++)
        {
            int32_t result = 0;
            const argument_t values[] = {_given(&result)};
            boundary->returned = call(boundary->compiled->machine, boundary->nothing, values, 1) == call_status_t::returned && boundary->returned;
            boundary->sum += result;
        }
    }

    void _call_four(void *user_data)
    {
        _boundary_t *boundary = static_cast<_boundary_t *>(user_data);
        for (uint32_t index = 0; index < _BOUNDARY_CALLS; index++)
        {
            int32_t first = static_cast<int32_t>(index & 0xFFFF);
            const int32_t arguments[4] = {first, 1, 2, 3};
            int32_t results[2] = {};
            const argument_t values[] = {_given(&arguments[0]), _given(&arguments[1]), _given(&arguments[2]), _given(&arguments[3]), _given(&results[0]), _given(&results[1])};
            boundary->returned = call(boundary->compiled->machine, boundary->four, values, 6) == call_status_t::returned && boundary->returned;
            boundary->sum += results[0] + results[1];
        }
    }

    // The C++ counterparts, through pointers, so the calls stay calls.
    int32_t (*volatile _cpp_nothing)() = benchmarks::nothing;
    void (*volatile _cpp_four)(int32_t, int32_t, int32_t, int32_t, int32_t *, int32_t *) = benchmarks::four;

    void _call_cpp_nothing(void *user_data)
    {
        _boundary_t *boundary = static_cast<_boundary_t *>(user_data);
        for (uint32_t index = 0; index < _BOUNDARY_CALLS; index++)
        {
            boundary->sum += _cpp_nothing();
        }
    }

    void _call_cpp_four(void *user_data)
    {
        _boundary_t *boundary = static_cast<_boundary_t *>(user_data);
        for (uint32_t index = 0; index < _BOUNDARY_CALLS; index++)
        {
            int32_t first = 0;
            int32_t second = 0;
            _cpp_four(static_cast<int32_t>(index & 0xFFFF), 1, 2, 3, &first, &second);
            boundary->sum += first + second;
        }
    }
} // namespace

// The boundary's cost (plans/003 11): a call through pyco_script.h of a function of no parameters, and of one of four
// parameters and two results, each against a C++ call across translation units. Checked always; timed with
// `--benchmark`, in nanoseconds a call.
void the_boundary_is_timed(test::context_t *context)
{
    _compiled_t compiled = {};
    bool made = _compile(context, "boundary/boundary.pyco", "nothing", "function() int", false, &compiled);
    PYCO_SCRIPT_CHECK(context, made);
    if (!made)
    {
        _release(&compiled);
        return;
    }
    _boundary_t boundary = {.compiled = &compiled, .nothing = compiled.entry, .four = find(compiled.program, "four", "function(a int, b int, c int, d int) (int, int)"), .sum = 0, .returned = true};
    PYCO_SCRIPT_CHECK(context, boundary.four._of != nullptr);
    const int32_t arguments[4] = {5, 6, 7, 8};
    int32_t results[2] = {};
    const argument_t values[] = {_given(&arguments[0]), _given(&arguments[1]), _given(&arguments[2]), _given(&arguments[3]), _given(&results[0]), _given(&results[1])};
    PYCO_SCRIPT_CHECK(context, boundary.four._of && call(compiled.machine, boundary.four, values, 6) == call_status_t::returned && results[0] == 11 && results[1] == 15);
    if (_benchmarking && boundary.four._of)
    {
        _times_t nothing = _time(_call_nothing, &boundary);
        _times_t four = _time(_call_four, &boundary);
        _times_t cpp_nothing = _time(_call_cpp_nothing, &boundary);
        _times_t cpp_four = _time(_call_cpp_four, &boundary);
        PYCO_SCRIPT_CHECK(context, boundary.returned);
        printf("pyco-script-benchmark-tests: the boundary, ns a call (least/median of 5, %u calls each): through pyco_script.h, no parameters %.1f/%.1f, four and two results %.1f/%.1f; C++ across translation units %.1f/%.1f and %.1f/%.1f (sum %lld)\n", _BOUNDARY_CALLS,
               nothing.least / _BOUNDARY_CALLS, nothing.median / _BOUNDARY_CALLS, four.least / _BOUNDARY_CALLS, four.median / _BOUNDARY_CALLS, cpp_nothing.least / _BOUNDARY_CALLS, cpp_nothing.median / _BOUNDARY_CALLS, cpp_four.least / _BOUNDARY_CALLS,
               cpp_four.median / _BOUNDARY_CALLS, static_cast<long long>(boundary.sum));
        // R7's third guard: each benchmark's time against one call's cost.
        uint32_t heavy = 0;
        for (uint32_t index = 0; index < _measured_count; index++)
        {
            if (!_boundary_negligible(nothing.least / _BOUNDARY_CALLS, _measured[index].pyco))
            {
                printf("pyco-script-benchmark-tests: %s's guard: WARNING: a call's %.1f ns is 1%% or more of its %.2f ms\n", _measured[index].name, nothing.least / _BOUNDARY_CALLS, _measured[index].pyco / 1e6);
                heavy++;
            }
        }
        printf("pyco-script-benchmark-tests: the boundary's guard: a call is under 1%% of %u of the %u benchmarks' times\n", _measured_count - heavy, _measured_count);
    }
    _release(&compiled);
}

// ---- what an entry costs
// ------------------------------------------------------------------------------------------------

namespace
{
    constexpr uint32_t _ENTRY_CALLS = 100000; // in one run of what is timed

    struct _entries_t
    {
        context_t *machine;
        entry_t<void()> nothing;
        entry_t<int32_t(int32_t, int32_t)> added;
        entry_t<void(benchmarks::body_t &, float32_t)> pushed;
        entry_t<string_t(text_t)> greeted;
        entry_t<int32_t(string_t)> measured;
        entry_t<void(benchmarks::state_t &, float32_t)> updated;
        entry_t<void()> bounced;
        benchmarks::body_t body;
        benchmarks::state_t state;
        owned_t<string_t> name;
        int64_t sum;
        bool returned;
    };

    constexpr char _NAME[] = "a name of a length";

    void _keep(_entries_t *entries, call_status_t status)
    {
        entries->returned = entries->returned && status == call_status_t::returned;
    }

    // One kind of entry, called `_ENTRY_CALLS` times by the script's function and by C++'s.
    void _enter_nothing(void *user_data)
    {
        _entries_t *entries = static_cast<_entries_t *>(user_data);
        for (uint32_t index = 0; index < _ENTRY_CALLS; index++)
        {
            _keep(entries, call(entries->machine, entries->nothing));
        }
    }
    void _enter_added(void *user_data)
    {
        _entries_t *entries = static_cast<_entries_t *>(user_data);
        for (uint32_t index = 0; index < _ENTRY_CALLS; index++)
        {
            int32_t given = 0;
            _keep(entries, call(entries->machine, entries->added, &given, static_cast<int32_t>(index), 1));
            entries->sum += given;
        }
    }
    void _enter_pushed(void *user_data)
    {
        _entries_t *entries = static_cast<_entries_t *>(user_data);
        for (uint32_t index = 0; index < _ENTRY_CALLS; index++)
        {
            _keep(entries, call(entries->machine, entries->pushed, entries->body, 1.0f));
        }
    }
    void _enter_greeted(void *user_data)
    {
        _entries_t *entries = static_cast<_entries_t *>(user_data);
        for (uint32_t index = 0; index < _ENTRY_CALLS; index++)
        {
            string_t given = {};
            _keep(entries, call(entries->machine, entries->greeted, &given, _NAME));
            entries->sum += text_of(given).length;
        }
    }
    void _enter_measured_text(void *user_data)
    {
        _entries_t *entries = static_cast<_entries_t *>(user_data);
        const text_t name = text_of(entries->name.value());
        for (uint32_t index = 0; index < _ENTRY_CALLS; index++)
        {
            int32_t given = 0;
            const argument_t values[] = {{.address = &name, .size = sizeof(name), .kind = argument_kind_t::text}, _given(&given)};
            _keep(entries, call(entries->machine, entries->measured.function, values, 2));
            entries->sum += given;
        }
    }
    void _enter_measured(void *user_data)
    {
        _entries_t *entries = static_cast<_entries_t *>(user_data);
        for (uint32_t index = 0; index < _ENTRY_CALLS; index++)
        {
            int32_t given = 0;
            _keep(entries, call(entries->machine, entries->measured, &given, entries->name));
            entries->sum += given;
        }
    }
    void _enter_updated(void *user_data)
    {
        _entries_t *entries = static_cast<_entries_t *>(user_data);
        for (uint32_t index = 0; index < _ENTRY_CALLS; index++)
        {
            _keep(entries, call(entries->machine, entries->updated, entries->state, 1.0f));
        }
    }
    void _enter_bounced(void *user_data)
    {
        _entries_t *entries = static_cast<_entries_t *>(user_data);
        for (uint32_t index = 0; index < _ENTRY_CALLS; index++)
        {
            _keep(entries, call(entries->machine, entries->bounced));
        }
    }

    // The C++ counterparts, through pointers, so the calls stay calls.
    void (*volatile _cpp_entry_nothing)() = benchmarks::entry_nothing;
    int32_t (*volatile _cpp_added)(int32_t, int32_t) = benchmarks::entry_added;
    void (*volatile _cpp_pushed)(benchmarks::body_t &, float32_t) = benchmarks::entry_pushed;
    char *(*volatile _cpp_greeted)(const char *, uint32_t) = benchmarks::entry_greeted;
    int32_t (*volatile _cpp_measured)(const char *, uint32_t) = benchmarks::entry_measured;
    void (*volatile _cpp_updated)(benchmarks::state_t &, float32_t) = benchmarks::entry_updated;
    void (*volatile _cpp_bounced)(void (*)()) = benchmarks::entry_bounced;

    void _plain_nothing(void *)
    {
        for (uint32_t index = 0; index < _ENTRY_CALLS; index++)
        {
            _cpp_entry_nothing();
        }
    }
    void _plain_added(void *user_data)
    {
        _entries_t *entries = static_cast<_entries_t *>(user_data);
        for (uint32_t index = 0; index < _ENTRY_CALLS; index++)
        {
            entries->sum += _cpp_added(static_cast<int32_t>(index), 1);
        }
    }
    void _plain_pushed(void *user_data)
    {
        _entries_t *entries = static_cast<_entries_t *>(user_data);
        for (uint32_t index = 0; index < _ENTRY_CALLS; index++)
        {
            _cpp_pushed(entries->body, 1.0f);
        }
    }
    void _plain_greeted(void *user_data)
    {
        _entries_t *entries = static_cast<_entries_t *>(user_data);
        for (uint32_t index = 0; index < _ENTRY_CALLS; index++)
        {
            char *made = _cpp_greeted(_NAME, sizeof(_NAME) - 1);
            entries->sum += made != nullptr ? 1 : 0;
            free(made);
        }
    }
    void _plain_measured(void *user_data)
    {
        _entries_t *entries = static_cast<_entries_t *>(user_data);
        for (uint32_t index = 0; index < _ENTRY_CALLS; index++)
        {
            entries->sum += _cpp_measured(_NAME, sizeof(_NAME) - 1);
        }
    }
    void _plain_updated(void *user_data)
    {
        _entries_t *entries = static_cast<_entries_t *>(user_data);
        for (uint32_t index = 0; index < _ENTRY_CALLS; index++)
        {
            _cpp_updated(entries->state, 1.0f);
        }
    }
    void _plain_bounced(void *)
    {
        for (uint32_t index = 0; index < _ENTRY_CALLS; index++)
        {
            _cpp_bounced(_cpp_entry_nothing);
        }
    }

    struct _entry_kind_t
    {
        const char *name;
        _timed_t entered;
        _timed_t plain;
    };
    const _entry_kind_t _ENTRY_KINDS[] = {
        {"nothing", _enter_nothing, _plain_nothing},
        {"two numbers and a result", _enter_added, _plain_added},
        {"64 bytes by `&mutable`", _enter_pushed, _plain_pushed},
        {"a text in, a string out", _enter_greeted, _plain_greeted},
        {"a text in", _enter_measured_text, _plain_measured},
        {"a string of the host's own in", _enter_measured, _plain_measured},
        {"a state of the host's own", _enter_updated, _plain_updated},
        {"out to the host and in again", _enter_bounced, _plain_bounced},
    };
} // namespace

// What an entry costs its host (plans/007-boundary 03-4), by what it takes and gives, through the typed lines, against
// C++ calls across translation units that do the same. Checked always; timed with `--benchmark`, in nanoseconds an
// entry.
void the_entries_are_timed(test::context_t *context)
{
    _compiled_t compiled = {};
    bool made = _compile(context, "entries/entries.pyco", "nothing", "function()", false, &compiled);
    PYCO_SCRIPT_CHECK(context, made);
    if (!made)
    {
        _release(&compiled);
        return;
    }
    reason_t why = {};
    _entries_t entries = {};
    entries.machine = compiled.machine;
    entries.returned = true;
    entries.nothing = find_entry<void()>(compiled.program, "nothing", &why);
    entries.added = find_entry<int32_t(int32_t, int32_t)>(compiled.program, "added", &why);
    entries.pushed = find_entry<void(benchmarks::body_t &, float32_t)>(compiled.program, "pushed", &why);
    entries.greeted = find_entry<string_t(text_t)>(compiled.program, "greeted", &why);
    entries.measured = find_entry<int32_t(string_t)>(compiled.program, "measured", &why);
    entries.updated = find_entry<void(benchmarks::state_t &, float32_t)>(compiled.program, "updated", &why);
    entries.bounced = find_entry<void()>(compiled.program, "bounced", &why);
    bool found = entries.nothing && entries.added && entries.pushed && entries.greeted && entries.measured && entries.updated && entries.bounced;
    const host_type_t body = type_of<benchmarks::body_t>(compiled.program);
    const host_type_t state = type_of<benchmarks::state_t>(compiled.program);
    bool ready = found && initialize(compiled.program, body, &entries.body, sizeof(entries.body), &why) && initialize(compiled.program, state, &entries.state, sizeof(entries.state), &why) &&
                 assign(entries.machine, &entries.name, {.data = _NAME, .length = sizeof(_NAME) - 1}, &why);
    PYCO_SCRIPT_CHECK(context, ready);
    if (!ready)
    {
        printf("pyco-script-benchmark-tests: entries.pyco: %.*s\n", static_cast<int>(why.length), why.text);
        _release(&compiled);
        return;
    }
    benchmarks::set_bounced(entries.nothing);
    // Each entry once, for what it gives and writes.
    int32_t sum = 0;
    int32_t length = 0;
    string_t greeting = {};
    const benchmarks::body_t before = entries.body;
    PYCO_SCRIPT_CHECK(context, call(entries.machine, entries.added, &sum, 40, 2) == call_status_t::returned && sum == 42);
    PYCO_SCRIPT_CHECK(context, call(entries.machine, entries.greeted, &greeting, "ana") == call_status_t::returned && text_of(greeting).length == 4 && memcmp(text_of(greeting).data, "ana!", 4) == 0);
    PYCO_SCRIPT_CHECK(context, call(entries.machine, entries.measured, &length, entries.name) == call_status_t::returned && length == static_cast<int32_t>(sizeof(_NAME) - 1));
    PYCO_SCRIPT_CHECK(context, call(entries.machine, entries.pushed, entries.body, 1.0f) == call_status_t::returned && memcmp(&before, &entries.body, sizeof(before)) == 0);
    PYCO_SCRIPT_CHECK(context, call(entries.machine, entries.updated, entries.state, 1.5f) == call_status_t::returned && entries.state.travelled == 1.5f);
    PYCO_SCRIPT_CHECK(context, call(entries.machine, entries.bounced) == call_status_t::returned && benchmarks::bounces() == 1);
    for (const _entry_kind_t &kind : _ENTRY_KINDS)
    {
        if (!_benchmarking)
        {
            break;
        }
        const _times_t entered = _time(kind.entered, &entries);
        const _times_t plain = _time(kind.plain, &entries);
        printf("pyco-script-benchmark-tests: an entry, %s, ns (least/median of 5, %u entries each): through pyco_script.h %.1f/%.1f, C++ across translation units %.1f/%.1f\n", kind.name, _ENTRY_CALLS, entered.least / _ENTRY_CALLS, entered.median / _ENTRY_CALLS, plain.least / _ENTRY_CALLS,
               plain.median / _ENTRY_CALLS);
    }
    PYCO_SCRIPT_CHECK(context, entries.returned && entries.sum >= 0);
    PYCO_SCRIPT_CHECK(context, destroy(entries.machine, compiled.program, state, &entries.state, sizeof(entries.state)) && assign(entries.machine, &entries.name, {}));
    _release(&compiled);
}

namespace
{
    constexpr uint32_t _EMPTY_ELEMENTS = 100000;
    constexpr float32_t _STEP = 0.015625f;

    // The memory of each kind twice, the script's first and C++'s second.
    benchmarks::particle_t _particles[2][benchmarks::PARTICLE_COUNT];
    benchmarks::chunk_t _chunks[2][benchmarks::CHUNK_COUNT];
    benchmarks::mover_t _movers[2][benchmarks::MOVER_COUNT];

    struct _batches_t
    {
        context_t *machine;
        function_t nothing;
        entry_t<void(vector3_t &, const vector3_t &, float32_t)> moved;
        entry_t<void(vector3_t &, const vector3_t &, const float32_t &, float32_t)> pushed;
        entry_t<void(benchmarks::mover_t &, float32_t)> updated;
        entry_t<int32_t(int32_t, int32_t)> added;
        entry_t<string_t(int32_t)> named;
        int64_t sum;
        bool returned;
    };

    void _keep(_batches_t *batches, call_status_t status)
    {
        batches->returned = batches->returned && status == call_status_t::returned;
    }

    void _run_nothing(void *user_data)
    {
        _batches_t *batches = static_cast<_batches_t *>(user_data);
        _keep(batches, run_batch(batches->machine, batches->nothing, _EMPTY_ELEMENTS, nullptr, 0));
    }
    void _run_moved(void *user_data)
    {
        _batches_t *batches = static_cast<_batches_t *>(user_data);
        benchmarks::particle_t *particles = _particles[0];
        _keep(batches, run_batch(batches->machine, batches->moved, each(&particles->position, benchmarks::PARTICLE_COUNT, sizeof(*particles)), each(&particles->velocity, benchmarks::PARTICLE_COUNT, sizeof(*particles)), _STEP));
    }
    void _run_pushed(void *user_data)
    {
        _batches_t *batches = static_cast<_batches_t *>(user_data);
        for (benchmarks::chunk_t &chunk : _chunks[0])
        {
            _keep(batches, run_batch(batches->machine, batches->pushed, each(chunk.velocities), each(chunk.forces), each(chunk.masses), _STEP));
        }
    }
    void _run_updated(void *user_data)
    {
        _batches_t *batches = static_cast<_batches_t *>(user_data);
        _keep(batches, run_batch(batches->machine, batches->updated, each(_movers[0]), _STEP));
    }
    // The same while the context holds a result, so each state's string is held to its list.
    void _run_updated_held(void *user_data)
    {
        _batches_t *batches = static_cast<_batches_t *>(user_data);
        string_t standing = {};
        _keep(batches, call(batches->machine, batches->named, &standing, 7));
        _run_updated(user_data);
    }
    void _run_one(void *user_data)
    {
        _batches_t *batches = static_cast<_batches_t *>(user_data);
        for (int32_t index = 0; index < 1000; index++)
        {
            int32_t given[1] = {};
            const int32_t taken[1] = {index};
            _keep(batches, run_batch(batches->machine, batches->added, each(given), each(taken), 1));
            batches->sum += given[0];
        }
    }

    void (*volatile _cpp_batch_nothing)(uint32_t) = benchmarks::batch_nothing;
    void (*volatile _cpp_moved)(benchmarks::particle_t *, uint32_t, float32_t) = benchmarks::batch_moved;
    void (*volatile _cpp_batch_pushed)(benchmarks::chunk_t *, uint32_t, float32_t) = benchmarks::batch_pushed;
    void (*volatile _cpp_batch_updated)(benchmarks::mover_t *, uint32_t, float32_t) = benchmarks::batch_updated;

    void _loop_nothing(void *)
    {
        _cpp_batch_nothing(_EMPTY_ELEMENTS);
    }
    void _loop_moved(void *)
    {
        _cpp_moved(_particles[1], benchmarks::PARTICLE_COUNT, _STEP);
    }
    void _loop_pushed(void *)
    {
        for (benchmarks::chunk_t &chunk : _chunks[1])
        {
            _cpp_batch_pushed(&chunk, benchmarks::CHUNK_ENTITIES, _STEP);
        }
    }
    void _loop_updated(void *)
    {
        _cpp_batch_updated(_movers[1], benchmarks::MOVER_COUNT, _STEP);
    }
    void _loop_one(void *user_data)
    {
        _batches_t *batches = static_cast<_batches_t *>(user_data);
        for (int32_t index = 0; index < 1000; index++)
        {
            batches->sum += _cpp_added(index, 1);
        }
    }

    struct _batch_kind_t
    {
        const char *name;
        _timed_t batch;
        _timed_t loop;
        uint32_t elements;
    };
    const _batch_kind_t _BATCH_KINDS[] = {
        {"nothing", _run_nothing, _loop_nothing, _EMPTY_ELEMENTS},
        {"10,000 particles", _run_moved, _loop_moved, benchmarks::PARTICLE_COUNT},
        {"64 chunks of 256 entities", _run_pushed, _loop_pushed, benchmarks::CHUNK_COUNT * benchmarks::CHUNK_ENTITIES},
        {"1,024 states of the host's own", _run_updated, _loop_updated, benchmarks::MOVER_COUNT},
        {"the same beside a result that stands", _run_updated_held, _loop_updated, benchmarks::MOVER_COUNT},
        {"a batch of one", _run_one, _loop_one, 1000},
    };
} // namespace

// What a batch costs its host an element (plans/007-boundary 04-2), through the typed lines, against C++'s loop over
// the same memory. Checked always, to the bits; timed with `--benchmark`, in nanoseconds an element.
void the_batches_are_timed(test::context_t *context)
{
    _compiled_t compiled = {};
    bool made = _compile(context, "batches/batches.pyco", "nothing", "function()", false, &compiled);
    PYCO_SCRIPT_CHECK(context, made);
    if (!made)
    {
        _release(&compiled);
        return;
    }
    reason_t why = {};
    _batches_t batches = {.machine = compiled.machine,
                          .nothing = find(compiled.program, "nothing", "function()", &why),
                          .moved = find_entry<void(vector3_t &, const vector3_t &, float32_t)>(compiled.program, "moved", &why),
                          .pushed = find_entry<void(vector3_t &, const vector3_t &, const float32_t &, float32_t)>(compiled.program, "pushed", &why),
                          .updated = find_entry<void(benchmarks::mover_t &, float32_t)>(compiled.program, "mover.update", &why),
                          .added = find_entry<int32_t(int32_t, int32_t)>(compiled.program, "added", &why),
                          .named = find_entry<string_t(int32_t)>(compiled.program, "named", &why),
                          .sum = 0,
                          .returned = true};
    bool ready = batches.moved && batches.pushed && batches.updated && batches.added && batches.named;
    for (uint32_t which = 0; which < 2 && ready; which++)
    {
        benchmarks::make_particles(_particles[which]);
        benchmarks::make_chunks(_chunks[which]);
        for (uint32_t index = 0; index < benchmarks::MOVER_COUNT && ready; index++)
        {
            benchmarks::mover_t *mover = &_movers[which][index];
            ready = initialize(compiled.program, mover, &why) && (which == 1 || assign(batches.machine, &mover->name, {.data = _NAME, .length = sizeof(_NAME) - 1}, &why));
            mover->speed = static_cast<float32_t>(index % 11);
        }
    }
    PYCO_SCRIPT_CHECK(context, ready);
    if (!ready)
    {
        printf("pyco-script-benchmark-tests: batches.pyco: %.*s\n", static_cast<int>(why.length), why.text);
        _release(&compiled);
        return;
    }
    // Four steps of each kind, which leave the two memories alike; the particles' as `particles` leaves its own (4,
    // README).
    for (uint32_t step = 0; step < 4; step++)
    {
        for (const _batch_kind_t &kind : _BATCH_KINDS)
        {
            kind.batch(&batches);
            kind.loop(&batches);
        }
    }
    bool alike = memcmp(_chunks[0], _chunks[1], sizeof(_chunks[0])) == 0;
    for (uint32_t index = 0; index < benchmarks::MOVER_COUNT; index++)
    {
        alike = alike && _movers[0][index].travelled == _movers[1][index].travelled;
    }
    PYCO_SCRIPT_CHECK(context, batches.returned && alike && benchmarks::hash_particles(_particles[0]) == 941628277u && benchmarks::hash_particles(_particles[1]) == 941628277u);
    PYCO_SCRIPT_CHECK(context, batches.sum == 8 * 500500); // 1 to 1,000, of each side
    for (const _batch_kind_t &kind : _BATCH_KINDS)
    {
        if (!_benchmarking)
        {
            break;
        }
        const _times_t batch = _time(kind.batch, &batches);
        const _times_t loop = _time(kind.loop, &batches);
        printf("pyco-script-benchmark-tests: a batch, %s, ns an element (least/median of 5): through pyco_script.h %.2f/%.2f, C++'s loop %.2f/%.2f, %.1f times\n", kind.name, batch.least / kind.elements, batch.median / kind.elements, loop.least / kind.elements,
               loop.median / kind.elements, batch.least / loop.least);
    }
    PYCO_SCRIPT_CHECK(context, batches.returned);
    bool given_back = true;
    for (benchmarks::mover_t (&movers)[benchmarks::MOVER_COUNT] : _movers)
    {
        for (benchmarks::mover_t &mover : movers)
        {
            given_back = destroy(batches.machine, compiled.program, &mover) && given_back;
        }
    }
    PYCO_SCRIPT_CHECK(context, given_back);
    _release(&compiled);
}

namespace
{
    // One program's text and a compiler, which a timed run compiles at one level and releases.
    struct _compiling_t
    {
        compiler_t *compiler;
        const char *text;
        uint32_t length;
        bool unoptimized;
        bool compiled;
    };

    void _compile_once(void *user_data)
    {
        _compiling_t *compiling = static_cast<_compiling_t *>(user_data);
        program_t *program = nullptr;
        compiled_t status = compile_text(compiling->compiler, {.data = compiling->text, .length = compiling->length}, {.root = {}, .files = {}, .unoptimized = compiling->unoptimized, .without_debug_info = false, .warnings_as_errors = true, .compile_time_steps = 0, .host = benchmarks::hosted_host()}, &program);
        compiling->compiled = status == compiled_t::compiled && compiling->compiled;
        destroy(program);
    }
} // namespace

// The compile entry's own programs (006/05 Q4 as amended), beside the set's. Each is written here at a count, since
// what it measures is how a compile grows with it: a constant's run is a growth of the compile-time program, and a run
// that did work anew over every instance or struct so far would make n of them quadratic (AQ477, AQ483, AQ487). A
// growth case holds each already; a line here shows a slowdown that keeps its ratio.

enum struct _shape_kind_t
{
    runs,      // n constants, each a run of a function of its own
    structs,   // the same, each function making a struct of its own
    instances, // the same, each making an instance of one generic struct at a struct of its own
    chain,     // one constant whose function asks for a chain of n instances, each of the one before
    shared,    // n constants whose functions each name one struct of n fields
};

struct _compiled_shape_t
{
    const char *name;
    _shape_kind_t kind;
    uint32_t count;
};

// `chain`'s count is under E9923's 64.
static const _compiled_shape_t _COMPILED_SHAPES[] = {
    {"500 constants, a run each", _shape_kind_t::runs, 500},
    {"500 constants, a struct each", _shape_kind_t::structs, 500},
    {"500 constants, an instance each", _shape_kind_t::instances, 500},
    {"a chain of 60 instances", _shape_kind_t::chain, 60},
    {"a struct of 500 fields named by 500 bodies", _shape_kind_t::shared, 500},
};

// A program's text, written into a buffer of its size, which the first pass over it counts.
struct _text_out_t
{
    char *data;
    size_t room;
    size_t length;
};

// Its format is checked against its arguments as printf's is, at every call.
__attribute__((format(printf, 2, 3))) static void _out(_text_out_t *out, const char *format, ...)
{
    va_list arguments;
    va_start(arguments, format);
    size_t left = out->length < out->room ? out->room - out->length : 0;
    int wrote = vsnprintf(left > 0 ? out->data + out->length : nullptr, left, format, arguments);
    va_end(arguments);
    out->length += wrote > 0 ? static_cast<size_t>(wrote) : 0;
}

static void _write_shape(_text_out_t *out, const _compiled_shape_t &shape)
{
    uint32_t count = shape.count;
    switch (shape.kind)
    {
        case _shape_kind_t::runs:
            for (uint32_t index = 0; index < count; index++)
            {
                _out(out, "f%u :: function() int {\n    return %u + 1\n}\nK%u :: f%u()\n", index, index, index, index);
            }
            break;
        case _shape_kind_t::structs:
            for (uint32_t index = 0; index < count; index++)
            {
                _out(out, "s%u :: struct { a int }\nf%u :: function() int {\n    made := s%u{ .a = %u }\n    return made.a + 1\n}\nK%u :: f%u()\n", index, index, index, index, index, index);
            }
            break;
        case _shape_kind_t::instances:
            _out(out, "box[T] :: struct { held T }\n");
            for (uint32_t index = 0; index < count; index++)
            {
                _out(out, "s%u :: struct { a int }\nf%u :: function() int {\n    made := box[s%u]{ .held = s%u{ .a = %u } }\n    return made.held.a + 1\n}\nK%u :: f%u()\n", index, index, index, index, index, index, index);
            }
            break;
        case _shape_kind_t::chain:
            // Each function's result is an instance of the generic at the one before's.
            _out(out, "box[T] :: struct { held T }\nwrap :: function[T](value T) box[T] {\n    return box[T]{ .held = value }\n}\nf0 :: function() int {\n    v0 := 1\n");
            for (uint32_t index = 0; index < count; index++)
            {
                _out(out, "    v%u := wrap(v%u)\n", index + 1, index);
            }
            _out(out, "    return v%u", count);
            for (uint32_t index = 0; index < count; index++)
            {
                _out(out, ".held");
            }
            _out(out, "\n}\nK0 :: f0()\n");
            count = 1;
            break;
        case _shape_kind_t::shared:
            _out(out, "big :: struct {");
            for (uint32_t index = 0; index < count; index++)
            {
                _out(out, "%s f%u int", index == 0 ? "" : ",", index);
            }
            _out(out, " }\n");
            for (uint32_t index = 0; index < count; index++)
            {
                _out(out, "g%u :: function() int {\n    items := []big{}\n    return items.length() + %u\n}\nK%u :: g%u()\n", index, index, index, index);
            }
            break;
    }
    // Every constant read, so none is reported unused (W0203).
    _out(out, "export main :: function() int {\n    total := 0\n");
    for (uint32_t index = 0; index < count; index++)
    {
        _out(out, "    total += K%u\n", index);
    }
    _out(out, "    return total\n}\n");
}

// One program compiled at both levels, checked always and timed with `--benchmark`: a line of its own, and each level's
// least added to `least`.
static void _compile_is_timed(test::context_t *context, const char *name, const char *text, uint32_t length, double least[2])
{
    compiler_t *compiler = create_compiler({.allocator = context->allocator});
    PYCO_SCRIPT_CHECK(context, compiler != nullptr);
    _compiling_t compiling = {.compiler = compiler, .text = text, .length = length, .unoptimized = false, .compiled = compiler != nullptr};
    _times_t times[2] = {};
    for (uint32_t level = 0; level < 2 && compiler; level++)
    {
        compiling.unoptimized = level == 0;
        _compile_once(&compiling);
        if (_benchmarking && compiling.compiled)
        {
            times[level] = _time(_compile_once, &compiling);
            least[level] += times[level].least;
        }
    }
    PYCO_SCRIPT_CHECK(context, compiling.compiled);
    if (!compiling.compiled)
    {
        printf("pyco-script-benchmark-tests: %s did not compile at both levels\n", name);
    }
    if (_benchmarking && compiling.compiled)
    {
        printf("pyco-script-benchmark-tests: the compile of %s (%u bytes):", name, length);
        _print_times("O0", times[0]);
        _print_times("optimized", times[1]);
        printf("\n");
    }
    destroy(compiler);
}

// The compile time (plans/005-data 12 R7): each program of the set, read once, compiled at O0 and optimized as the
// runner compiles it, a compiler made once for it as a host keeps one; then the set's bytes a millisecond at each
// level; then the entry's own programs, each at its count, and the constant of charged work, which the set's figure
// leaves out. Checked always, every program compiling at both levels; timed with `--benchmark`, a line each, the
// least and the median of 5 measurements of 50 ms at least, a compile's.
void the_compile_is_timed(test::context_t *context)
{
    char paths[sizeof(_BENCHMARKS) / sizeof(_BENCHMARKS[0]) + 1][256] = {};
    uint32_t count = 0;
    for (uint32_t index = 0; index <= sizeof(_BENCHMARKS) / sizeof(_BENCHMARKS[0]); index++)
    {
        char path[256];
        if (index < sizeof(_BENCHMARKS) / sizeof(_BENCHMARKS[0]))
        {
            _program_of(_BENCHMARKS[index], path, sizeof(path));
        }
        else
        {
            snprintf(path, sizeof(path), "boundary/boundary.pyco");
        }
        bool seen = false;
        for (uint32_t earlier = 0; earlier < count && !seen; earlier++)
        {
            seen = strcmp(paths[earlier], path) == 0;
        }
        if (!seen)
        {
            snprintf(paths[count], sizeof(paths[count]), "%s", path);
            count++;
        }
    }
    uint64_t bytes = 0;
    double least[2] = {};
    for (uint32_t index = 0; index < count; index++)
    {
        uint32_t length = 0;
        char *text = _read_program(paths[index], &length);
        PYCO_SCRIPT_CHECK(context, text != nullptr);
        if (text)
        {
            _compile_is_timed(context, paths[index], text, length, least);
        }
        bytes += length;
        free(text);
    }
    if (_benchmarking && least[0] > 0 && least[1] > 0)
    {
        printf("pyco-script-benchmark-tests: the compile of the set's %u programs, %llu bytes: O0 %.0f bytes a ms, optimized %.0f bytes a ms (each program's least)\n", count, static_cast<unsigned long long>(bytes), static_cast<double>(bytes) / (least[0] / 1e6),
               static_cast<double>(bytes) / (least[1] / 1e6));
    }
    double apart[2] = {}; // these programs' times, which are no part of the set's
    uint32_t length = 0;
    char *charged = _read_program("compiled/charged.pyco", &length);
    PYCO_SCRIPT_CHECK(context, charged != nullptr);
    if (charged)
    {
        _compile_is_timed(context, "a constant copying 4 MiB 1,020 times", charged, length, apart);
    }
    free(charged);
    for (const _compiled_shape_t &shape : _COMPILED_SHAPES)
    {
        _text_out_t out = {};
        _write_shape(&out, shape);
        out = {.data = static_cast<char *>(malloc(out.length + 1)), .room = out.length + 1, .length = 0};
        PYCO_SCRIPT_CHECK(context, out.data != nullptr);
        if (out.data)
        {
            _write_shape(&out, shape);
            _compile_is_timed(context, shape.name, out.data, static_cast<uint32_t>(out.length), apart);
        }
        free(out.data);
    }
}

// The runner's self-test (plans/003 11 R9): each of _verify's checks found on a benchmark planted to break it alone,
// beside one that keeps them all, so a check taken out of _verify fails here, whatever the real benchmarks give. The
// fixtures are benchmarks/runner/fixtures/ and fixtures.cpp.
void the_runner_reports_a_wrong_benchmark(test::context_t *context)
{
    const _signature_t one_int = {"function(n int) int", 1, value_type_t::int32};
    const _benchmark_t right = {"identity", "identity", one_int, {5}, {5}, {5}, {6}, 5, 6, benchmarks::identity, benchmarks::identity_checked, nullptr, "runner/fixtures/identity.pyco"};
    const _benchmark_t wrong_result = {"off_by_one", "off_by_one", one_int, {5}, {5}, {5}, {6}, 5, 6, benchmarks::identity, benchmarks::identity_checked, nullptr, "runner/fixtures/off_by_one.pyco"};
    const _benchmark_t wrong_checked_in = {"identity", "identity", one_int, {5}, {5}, {5}, {6}, 5, 7, benchmarks::identity, benchmarks::identity_checked, nullptr, "runner/fixtures/identity.pyco"};
    const _benchmark_t folded = {"constant", "constant", one_int, {5}, {5}, {5}, {6}, 7, 7, benchmarks::constant, benchmarks::constant_checked, nullptr, "runner/fixtures/constant.pyco"};
    struct planted_t
    {
        const _benchmark_t *benchmark;
        const char *expected; // what _verify must find, or null
    };
    const planted_t planted[] = {{&right, nullptr}, {&wrong_result, _WRONG_AT_O0}, {&wrong_checked_in, _CHECKED_IN}, {&folded, _FOLDED}};
    for (uint32_t index = 0; index < sizeof(planted) / sizeof(planted[0]); index++)
    {
        _compiled_t levels[2] = {};
        const char *found = _verify(context, *planted[index].benchmark, levels);
        PYCO_SCRIPT_CHECK(context, found == planted[index].expected);
        _release(&levels[0]);
        _release(&levels[1]);
    }
    // R7's guards on times given, so they need no clock: a reference that grew as Pyco Script did, and one folded,
    // which grew not at all where Pyco Script grew 8 times; the floors' four sides; a call's cost against a long and a
    // short benchmark.
    PYCO_SCRIPT_CHECK(context, _grows_alike(1e6, 8e6, 1e7, 8e7));
    PYCO_SCRIPT_CHECK(context, !_grows_alike(1e6, 1.1e6, 1e7, 8e7));
    PYCO_SCRIPT_CHECK(context, _within_floors(2e7, 5e8) && !_within_floors(5e6, 3e8) && !_within_floors(2e7, 2e9)); // under the ratio
    // R32: past the ratio the reference's floor is 1 ms, the ceiling unchanged; under it, 10 ms still. The ratio is met
    // at 500 ms to 7.5 ms, held a hundredth of a millisecond to each side.
    PYCO_SCRIPT_CHECK(context, _past_the_ratio(2e6, 5e8) && _within_floors(2e6, 5e8) && !_within_floors(5e5, 5e8) && !_within_floors(2e6, 2e9));
    PYCO_SCRIPT_CHECK(context, _past_the_ratio(7.49e6, 5e8) && _within_floors(7.49e6, 5e8) && !_past_the_ratio(7.51e6, 5e8) && !_within_floors(7.51e6, 5e8));
    PYCO_SCRIPT_CHECK(context, _boundary_negligible(50, 1e7) && !_boundary_negligible(50, 1e3));
}

void fib_is_benchmarked(test::context_t *context)
{
    _run_benchmark(context, _BENCHMARKS[0]);
}

void fib_iterative_is_benchmarked(test::context_t *context)
{
    _run_benchmark(context, _BENCHMARKS[1]);
}

void tak_is_benchmarked(test::context_t *context)
{
    _run_benchmark(context, _BENCHMARKS[2]);
}

void loops_is_benchmarked(test::context_t *context)
{
    _run_benchmark(context, _BENCHMARKS[3]);
}

void primes_is_benchmarked(test::context_t *context)
{
    _run_benchmark(context, _BENCHMARKS[4]);
}

void collatz_is_benchmarked(test::context_t *context)
{
    _run_benchmark(context, _BENCHMARKS[5]);
}

void hash_is_benchmarked(test::context_t *context)
{
    _run_benchmark(context, _BENCHMARKS[6]);
}

void mandelbrot_is_benchmarked(test::context_t *context)
{
    _run_benchmark(context, _BENCHMARKS[7]);
}

void appended_is_benchmarked(test::context_t *context)
{
    _run_benchmark(context, _BENCHMARKS[8]);
}

void passed_is_benchmarked(test::context_t *context)
{
    _run_benchmark(context, _BENCHMARKS[9]);
}

void calls_0_is_benchmarked(test::context_t *context)
{
    _run_benchmark(context, _BENCHMARKS[10]);
}

void calls_1_is_benchmarked(test::context_t *context)
{
    _run_benchmark(context, _BENCHMARKS[11]);
}

void calls_4_is_benchmarked(test::context_t *context)
{
    _run_benchmark(context, _BENCHMARKS[12]);
}

void calls_16_is_benchmarked(test::context_t *context)
{
    _run_benchmark(context, _BENCHMARKS[13]);
}

void sum_index_is_benchmarked(test::context_t *context)
{
    _run_benchmark(context, _BENCHMARKS[14]);
}

void sum_for_is_benchmarked(test::context_t *context)
{
    _run_benchmark(context, _BENCHMARKS[15]);
}

void pushed_is_benchmarked(test::context_t *context)
{
    _run_benchmark(context, _BENCHMARKS[16]);
}

void sieve_is_benchmarked(test::context_t *context)
{
    _run_benchmark(context, _BENCHMARKS[17]);
}

void fixed_index_is_benchmarked(test::context_t *context)
{
    _run_benchmark(context, _BENCHMARKS[18]);
}

void fixed_for_is_benchmarked(test::context_t *context)
{
    _run_benchmark(context, _BENCHMARKS[19]);
}

void copied_under_is_benchmarked(test::context_t *context)
{
    _run_benchmark(context, _BENCHMARKS[20]);
}

void copied_over_is_benchmarked(test::context_t *context)
{
    _run_benchmark(context, _BENCHMARKS[21]);
}

void particles_is_benchmarked(test::context_t *context)
{
    _run_benchmark(context, _BENCHMARKS[22]);
}

void transforms_is_benchmarked(test::context_t *context)
{
    _run_benchmark(context, _BENCHMARKS[23]);
}

void compositions_is_benchmarked(test::context_t *context)
{
    _run_benchmark(context, _BENCHMARKS[24]);
}

void nbody_is_benchmarked(test::context_t *context)
{
    _run_benchmark(context, _BENCHMARKS[25]);
}

void words_is_benchmarked(test::context_t *context)
{
    _run_benchmark(context, _BENCHMARKS[26]);
}

void sorted_structs_is_benchmarked(test::context_t *context)
{
    _run_benchmark(context, _BENCHMARKS[27]);
}

void sorted_keys_is_benchmarked(test::context_t *context)
{
    _run_benchmark(context, _BENCHMARKS[28]);
}

void built_is_benchmarked(test::context_t *context)
{
    _run_benchmark(context, _BENCHMARKS[29]);
}

void states_is_benchmarked(test::context_t *context)
{
    _run_benchmark(context, _BENCHMARKS[30]);
}

void calls_through_is_benchmarked(test::context_t *context)
{
    _run_benchmark(context, _BENCHMARKS[31]);
}

void sorted_by_is_benchmarked(test::context_t *context)
{
    _run_benchmark(context, _BENCHMARKS[32]);
}

void sorted_by_captured_is_benchmarked(test::context_t *context)
{
    _run_benchmark(context, _BENCHMARKS[33]);
}

void shapes_is_benchmarked(test::context_t *context)
{
    _run_benchmark(context, _BENCHMARKS[34]);
}

void shapes_grown_is_benchmarked(test::context_t *context)
{
    _run_benchmark(context, _BENCHMARKS[35]);
}

void baked_is_benchmarked(test::context_t *context)
{
    _run_benchmark(context, _BENCHMARKS[36]);
}

void unbaked_is_benchmarked(test::context_t *context)
{
    _run_benchmark(context, _BENCHMARKS[37]);
}

void host_numbers_is_benchmarked(test::context_t *context)
{
    _run_benchmark(context, _BENCHMARKS[38]);
}

void host_struct_is_benchmarked(test::context_t *context)
{
    _run_benchmark(context, _BENCHMARKS[39]);
}

void host_property_is_benchmarked(test::context_t *context)
{
    _run_benchmark(context, _BENCHMARKS[40]);
}

void host_interface_is_benchmarked(test::context_t *context)
{
    _run_benchmark(context, _BENCHMARKS[41]);
}

void host_text_is_benchmarked(test::context_t *context)
{
    _run_benchmark(context, _BENCHMARKS[42]);
}

void host_callback_is_benchmarked(test::context_t *context)
{
    _run_benchmark(context, _BENCHMARKS[43]);
}

void host_emit_is_benchmarked(test::context_t *context)
{
    _run_benchmark(context, _BENCHMARKS[44]);
}

void totals_is_benchmarked(test::context_t *context)
{
    _run_benchmark(context, _BENCHMARKS[45]);
}

void calls_kept_is_benchmarked(test::context_t *context)
{
    _run_benchmark(context, _BENCHMARKS[46]);
}

void calls_through_kept_is_benchmarked(test::context_t *context)
{
    _run_benchmark(context, _BENCHMARKS[47]);
}

void chosen_is_benchmarked(test::context_t *context)
{
    _run_benchmark(context, _BENCHMARKS[48]);
}

void flock_is_benchmarked(test::context_t *context)
{
    _run_benchmark(context, _BENCHMARKS[49]);
}

void turrets_is_benchmarked(test::context_t *context)
{
    _run_benchmark(context, _BENCHMARKS[50]);
}

void wholes_is_benchmarked(test::context_t *context)
{
    _run_benchmark(context, _BENCHMARKS[51]);
}

void wholes_called_is_benchmarked(test::context_t *context)
{
    _run_benchmark(context, _BENCHMARKS[52]);
}

void against_compares_every_benchmark_it_measured(test::context_t *context);

static const test::case_t CASES[] = {
    {"fib_is_benchmarked", fib_is_benchmarked, false},
    {"fib_iterative_is_benchmarked", fib_iterative_is_benchmarked, false},
    {"tak_is_benchmarked", tak_is_benchmarked, false},
    {"loops_is_benchmarked", loops_is_benchmarked, false},
    {"primes_is_benchmarked", primes_is_benchmarked, false},
    {"collatz_is_benchmarked", collatz_is_benchmarked, false},
    {"hash_is_benchmarked", hash_is_benchmarked, false},
    {"mandelbrot_is_benchmarked", mandelbrot_is_benchmarked, false},
    {"appended_is_benchmarked", appended_is_benchmarked, false},
    {"passed_is_benchmarked", passed_is_benchmarked, false},
    {"calls_0_is_benchmarked", calls_0_is_benchmarked, false},
    {"calls_1_is_benchmarked", calls_1_is_benchmarked, false},
    {"calls_4_is_benchmarked", calls_4_is_benchmarked, false},
    {"calls_16_is_benchmarked", calls_16_is_benchmarked, false},
    {"sum_index_is_benchmarked", sum_index_is_benchmarked, false},
    {"sum_for_is_benchmarked", sum_for_is_benchmarked, false},
    {"pushed_is_benchmarked", pushed_is_benchmarked, false},
    {"sieve_is_benchmarked", sieve_is_benchmarked, false},
    {"fixed_index_is_benchmarked", fixed_index_is_benchmarked, false},
    {"fixed_for_is_benchmarked", fixed_for_is_benchmarked, false},
    {"copied_under_is_benchmarked", copied_under_is_benchmarked, false},
    {"copied_over_is_benchmarked", copied_over_is_benchmarked, false},
    {"particles_is_benchmarked", particles_is_benchmarked, false},
    {"transforms_is_benchmarked", transforms_is_benchmarked, false},
    {"compositions_is_benchmarked", compositions_is_benchmarked, false},
    {"nbody_is_benchmarked", nbody_is_benchmarked, false},
    {"words_is_benchmarked", words_is_benchmarked, false},
    {"sorted_structs_is_benchmarked", sorted_structs_is_benchmarked, false},
    {"sorted_keys_is_benchmarked", sorted_keys_is_benchmarked, false},
    {"built_is_benchmarked", built_is_benchmarked, false},
    {"states_is_benchmarked", states_is_benchmarked, false},
    {"calls_through_is_benchmarked", calls_through_is_benchmarked, false},
    {"sorted_by_is_benchmarked", sorted_by_is_benchmarked, false},
    {"sorted_by_captured_is_benchmarked", sorted_by_captured_is_benchmarked, false},
    {"shapes_is_benchmarked", shapes_is_benchmarked, false},
    {"shapes_grown_is_benchmarked", shapes_grown_is_benchmarked, false},
    {"baked_is_benchmarked", baked_is_benchmarked, false},
    {"unbaked_is_benchmarked", unbaked_is_benchmarked, false},
    {"host_numbers_is_benchmarked", host_numbers_is_benchmarked, false},
    {"host_struct_is_benchmarked", host_struct_is_benchmarked, false},
    {"host_property_is_benchmarked", host_property_is_benchmarked, false},
    {"host_interface_is_benchmarked", host_interface_is_benchmarked, false},
    {"host_text_is_benchmarked", host_text_is_benchmarked, false},
    {"host_callback_is_benchmarked", host_callback_is_benchmarked, false},
    {"host_emit_is_benchmarked", host_emit_is_benchmarked, false},
    {"totals_is_benchmarked", totals_is_benchmarked, false},
    {"calls_kept_is_benchmarked", calls_kept_is_benchmarked, false},
    {"calls_through_kept_is_benchmarked", calls_through_kept_is_benchmarked, false},
    {"chosen_is_benchmarked", chosen_is_benchmarked, false},
    {"flock_is_benchmarked", flock_is_benchmarked, false},
    {"turrets_is_benchmarked", turrets_is_benchmarked, false},
    {"wholes_is_benchmarked", wholes_is_benchmarked, false},
    {"wholes_called_is_benchmarked", wholes_called_is_benchmarked, false},
    {"the_boundary_is_timed", the_boundary_is_timed, false},
    {"the_entries_are_timed", the_entries_are_timed, false},
    {"the_batches_are_timed", the_batches_are_timed, false},
    {"the_compile_is_timed", the_compile_is_timed, false},
    {"the_runner_reports_a_wrong_benchmark", the_runner_reports_a_wrong_benchmark, false},
    {"against_compares_every_benchmark_it_measured", against_compares_every_benchmark_it_measured, false},
};
// Counted by sizeof: PYCO_SCRIPT_COUNT_OF is the library's, from an internal header, which this host does not include.
constexpr uint32_t CASE_COUNT = sizeof(CASES) / sizeof(CASES[0]);
static_assert(CASE_COUNT == sizeof(_BENCHMARKS) / sizeof(_BENCHMARKS[0]) + 6, "a case for each benchmark, the boundary's, the entries', the batches', the compile's and the two self-tests");

// R4: the machine's load waited on before timing, 5 minutes at most:
// under 3 for a minute, on a machine of 14 cores where this run holds one. Printed either way.
static void _wait_for_quiet()
{
#if !defined(_WIN32)
    double load[3] = {};
    uint32_t waited = 0;
    while (getloadavg(load, 3) > 0 && load[0] >= 3.0 && waited < 300)
    {
        test::sleep_microseconds(10000000);
        waited += 10;
    }
    printf("pyco-script-benchmark-tests: waited %u s for a quiet machine, load %.2f\n", waited, load[0]);
#endif
}

// The machine's and the compiler's names, which the header prints and `--against` compares.
static void _machine_of(char *machine, size_t size)
{
    snprintf(machine, size, "unknown");
#if defined(__APPLE__)
    size_t length = size;
    if (sysctlbyname("machdep.cpu.brand_string", machine, &length, nullptr, 0) != 0)
    {
        snprintf(machine, size, "unknown");
    }
#endif
}

#if defined(__clang__)
static const char *const _COMPILER = "clang " __clang_version__;
#elif defined(_MSC_VER)
static const char *const _COMPILER = "MSVC";
#else
static const char *const _COMPILER = "gcc " __VERSION__;
#endif

// How much Pyco Script's time may grow against the recorded table before `--against` warns (AQ137).
constexpr double _AGAINST_WARNING = 0.10;

// What `--against` found: the benchmarks compared, of those measured, the warnings, and whether the recorded file's
// machine and compiler are this run's, without which the figures don't compare.
struct _comparison_t
{
    uint32_t compared;
    uint32_t warnings;
    bool comparable;
};

// R8: this run's table beside a recorded one, `--against=<file>` (benchmarks/005-05-baseline.txt, the runner's own
// output): each benchmark's Pyco Script optimized and C++ times then and now, the least and the median, since a least
// alone can mislead where a run spreads (fib_iterative on computed goto, plan 11's audit; AQ47). The recorded header's
// machine and compiler are compared first, and a difference said, since the figures then don't compare. A benchmark
// measured now whose line the file lacks, or holds unreadably, is a warning of its own (AQ151): a guard that compares
// nothing must not read as one that passed.
static _comparison_t _compare_file(FILE *file, const char *path, const _measured_t *measured, uint32_t measured_count, const char *machine, const char *compiler)
{
    char line[4096];
    _comparison_t comparison = {.compared = 0, .warnings = 0, .comparable = false};
    bool same_machine = false;
    bool same_compiler = false;
    bool found[sizeof(_measured) / sizeof(_measured[0])] = {};
    while (fgets(line, sizeof(line), file))
    {
        if (strstr(line, "pyco-script-benchmark-tests: --benchmark on "))
        {
            same_machine = strstr(line, machine) != nullptr;
            same_compiler = strstr(line, compiler) != nullptr;
            continue;
        }
        for (uint32_t index = 0; index < measured_count; index++)
        {
            char start[64];
            snprintf(start, sizeof(start), "pyco-script-benchmark-tests: %s(", measured[index].name);
            const char *plain = strstr(line, " C++ ");
            const char *pyco = strstr(line, " Pyco Script optimized ");
            if (strncmp(line, start, strlen(start)) != 0 || !plain || !pyco)
            {
                continue;
            }
            // Each is "least/median ms".
            char *after = nullptr;
            double plain_then = strtod(plain + strlen(" C++ "), &after) * 1e6;
            double plain_median_then = after && *after == '/' ? strtod(after + 1, nullptr) * 1e6 : 0;
            double pyco_then = strtod(pyco + strlen(" Pyco Script optimized "), &after) * 1e6;
            double pyco_median_then = after && *after == '/' ? strtod(after + 1, nullptr) * 1e6 : 0;
            if (!(pyco_then > 0) || found[index])
            {
                continue;
            }
            found[index] = true;
            comparison.compared++;
            const _measured_t &now = measured[index];
            printf("pyco-script-benchmark-tests: against %s: %s Pyco Script optimized least %.2f ms then, %.2f now (%+.1f%%), median %.2f then, %.2f now (%+.1f%%); C++ least %.2f then, %.2f now, median %.2f then, %.2f now\n", path, now.name, pyco_then / 1e6,
                   now.pyco / 1e6, (now.pyco / pyco_then - 1) * 100, pyco_median_then / 1e6, now.pyco_median / 1e6, pyco_median_then > 0 ? (now.pyco_median / pyco_median_then - 1) * 100 : 0.0, plain_then / 1e6, now.plain / 1e6, plain_median_then / 1e6,
                   now.plain_median / 1e6);
            // AQ137's guard: Pyco Script's least time, now against then, on the same machine and compiler; printed,
            // never failing on a time (D3, V10). Not over C++'s, whose own spread (5-7% between quiet runs, 10:34 on
            // 2026-11-10) would add to Pyco Script's.
            double grown = now.pyco / pyco_then;
            if (same_machine && same_compiler && grown > 1 + _AGAINST_WARNING)
            {
                comparison.warnings++;
                printf("pyco-script-benchmark-tests: against %s: WARNING: %s's Pyco Script optimized time grew %.1f%%, past %.0f%%\n", path, now.name, (grown - 1) * 100, _AGAINST_WARNING * 100);
            }
        }
    }
    for (uint32_t index = 0; index < measured_count; index++)
    {
        if (!found[index])
        {
            comparison.warnings++;
            printf("pyco-script-benchmark-tests: against %s: WARNING: %s was measured, and the recorded file holds no line of it to compare\n", path, measured[index].name);
        }
    }
    comparison.comparable = same_machine && same_compiler;
    if (!comparison.comparable)
    {
        printf("pyco-script-benchmark-tests: against %s: the recorded %s differs from this one's, so the figures don't compare\n", path, !same_machine ? "machine" : "compiler");
    }
    printf("pyco-script-benchmark-tests: against %s: %u of %u benchmarks compared, %u warnings\n", path, comparison.compared, measured_count, comparison.warnings);
    return comparison;
}

static void _compare_against(const char *path)
{
    FILE *file = fopen(path, "rb");
    if (!file)
    {
        printf("pyco-script-benchmark-tests: --against: %s can't be opened\n", path);
        return;
    }
    char machine[256];
    _machine_of(machine, sizeof(machine));
    _compare_file(file, path, _measured, _measured_count, machine, _COMPILER);
    fclose(file);
}

// AQ151: `--against` on a recorded file, written here, beside a measured table given, so it needs no clock. A benchmark
// the file lacks, or holds without a readable time, is a warning and is not compared; a time grown past the bound is a
// warning; a machine not this one's compares nothing as comparable.
void against_compares_every_benchmark_it_measured(test::context_t *context)
{
    const _measured_t measured[3] = {
        {.name = "fib", .plain = 1e7, .pyco = 1.5e8, .plain_median = 1e7, .pyco_median = 1.5e8, .timed = true},
        {.name = "tak", .plain = 1e7, .pyco = 3.5e8, .plain_median = 1e7, .pyco_median = 3.5e8, .timed = true},
        {.name = "loops", .plain = 1e7, .pyco = 9e7, .plain_median = 1e7, .pyco_median = 9e7, .timed = true},
    };
    const char *header = "pyco-script-benchmark-tests: --benchmark on the machine, clang 1; the Release build\n";
    const char *fib = "pyco-script-benchmark-tests: fib(35): C++ 10.00/10.00 ms (processor 10.00) Pyco Script optimized 150.00/150.00 ms (processor 150.00); result 1\n";
    const char *tak = "pyco-script-benchmark-tests: tak(18, 12, 6): C++ 10.00/10.00 ms (processor 10.00) Pyco Script optimized 300.00/300.00 ms (processor 300.00); result 1\n";
    const char *unreadable = "pyco-script-benchmark-tests: loops(1): C++ 10.00/10.00 ms Pyco Script optimized ?/? ms; result 1\n";
    struct trial_t
    {
        const char *lines[4];
        const char *machine;
        uint32_t compared;
        uint32_t warnings;
        bool comparable;
    };
    // tak grew 300 to 350 ms, past 10%; loops is missing, then unreadable.
    const trial_t trials[] = {
        {{header, fib, tak, nullptr}, "the machine", 2, 2, true},
        {{header, fib, tak, unreadable}, "the machine", 2, 2, true},
        {{header, fib, nullptr, nullptr}, "the machine", 1, 2, true},
        {{header, nullptr, nullptr, nullptr}, "the machine", 0, 3, true},
        {{header, fib, tak, nullptr}, "another machine", 2, 1, false},
    };
    for (uint32_t index = 0; index < sizeof(trials) / sizeof(trials[0]); index++)
    {
        FILE *file = tmpfile();
        PYCO_SCRIPT_CHECK(context, file != nullptr);
        if (file == nullptr)
        {
            return;
        }
        for (uint32_t line = 0; line < 4 && trials[index].lines[line] != nullptr; line++)
        {
            fputs(trials[index].lines[line], file);
        }
        rewind(file);
        _comparison_t comparison = _compare_file(file, "the recorded file", measured, 3, trials[index].machine, "clang 1");
        fclose(file);
        PYCO_SCRIPT_CHECK_EQUAL(context, comparison.compared, trials[index].compared);
        PYCO_SCRIPT_CHECK_EQUAL(context, comparison.warnings, trials[index].warnings);
        PYCO_SCRIPT_CHECK(context, comparison.comparable == trials[index].comparable);
    }
}

// The header of `--benchmark`'s table: the machine, the OS, the compiler, the build, the VM's dispatch and the load.
static void _print_header()
{
    char machine[256];
    _machine_of(machine, sizeof(machine));
    char system[256] = "unknown";
#if !defined(_WIN32)
    struct utsname name = {};
    if (uname(&name) == 0)
    {
        snprintf(system, sizeof(system), "%s %s %s", name.sysname, name.release, name.machine);
    }
#endif
    double load[3] = {};
#if !defined(_WIN32)
    getloadavg(load, 3);
#endif
    printf("pyco-script-benchmark-tests: --benchmark on %s, %s, %s; the %s build, the VM dispatching by %s; 5 timed runs after a warm-up, each of 50 ms at least; load %.2f %.2f %.2f\n", machine, system, _COMPILER, PYCO_SCRIPT_BENCHMARK_BUILD, benchmark_dispatch(), load[0], load[1], load[2]);
    if (strcmp(PYCO_SCRIPT_BENCHMARK_BUILD, "Release") != 0)
    {
        printf("pyco-script-benchmark-tests: this is not the release build, so its times are not comparable\n");
    }
}

int main(int argument_count, char **arguments)
{
    // `--benchmark` is the runner's, taken out before the framework reads the rest, which gain --case-seconds=0.
    const char *passed[64] = {};
    int32_t count = 0;
    for (int32_t index = 0; index < argument_count && count < 62; index++)
    {
        if (index > 0 && strcmp(arguments[index], "--benchmark") == 0)
        {
            _benchmarking = true;
            continue;
        }
        if (index > 0 && strncmp(arguments[index], "--against=", strlen("--against=")) == 0)
        {
            _against = arguments[index] + strlen("--against=");
            continue;
        }
        passed[count++] = arguments[index];
    }
    if (_benchmarking)
    {
        passed[count++] = "--case-seconds=0";
        test::prefer_performance_cores();
        _wait_for_quiet();
        _print_header();
    }
    int32_t status = test::run(CASES, CASE_COUNT, count, passed);
    if (_benchmarking)
    {
        double load[3] = {};
#if !defined(_WIN32)
        getloadavg(load, 3);
#endif
        printf("pyco-script-benchmark-tests: load at the end %.2f %.2f %.2f\n", load[0], load[1], load[2]);
        if (_against)
        {
            _compare_against(_against);
        }
    }
    return status;
}
