// benchmarks/runner/run_benchmarks.cpp - pyco-benchmark-tests: the benchmarks against C++ (plans/003 11), a host of
// pyco/pyco.h alone, which the build's check holds to that (cmake/pyco_benchmark_check.cmake), so what it measures is
// what an embedder gets. Each benchmark is a case: its program, read at run time from benchmarks/<name>/<name>.pyco,
// compiled at O0 and optimized, its entry found once and called at its ctest size and a second size, every result
// held to the plain C++ reference, the checked one and the value checked in, the two sizes' results different, so a
// reference folded on a constant input fails (R7). A result is checked always; a time never (V10, D3).
//
// `--benchmark` reruns every case at its full size and prints the table: a header naming the machine, then a line for
// each benchmark with its C++ times, plain and checked, Pyco's at O0 and optimized, each the least and the median of
// 5 timed runs after a warm-up, the ratios, and the result; then the boundary's cost of a call through pyco.h. It sets
// --case-seconds=0, since the full sizes pass the per-case limit.

#include "benchmarks.h"

#include "test/test.h"

#include <pyco/pyco.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(__APPLE__)
#include <sys/sysctl.h>
#endif
#if !defined(_WIN32)
#include <sys/utsname.h>
#endif

using namespace pyco;

int32_t (*volatile benchmarks::fib_self)(int32_t n) = benchmarks::fib_both_calls_of;

namespace
{
    const parameter_t _INT = {.type = value_type_t::int32, .mode = parameter_mode_t::value};
    const parameter_t _ONE_INT[] = {_INT};
    const parameter_t _THREE_INTS[] = {_INT, _INT, _INT};
    const parameter_t _FOUR_INTS[] = {_INT, _INT, _INT, _INT};
    const value_type_t _INT32_RESULT[] = {value_type_t::int32};
    const value_type_t _TWO_INT32_RESULTS[] = {value_type_t::int32, value_type_t::int32};
    const value_type_t _INT64_RESULT[] = {value_type_t::int64};
    const value_type_t _UINT32_RESULT[] = {value_type_t::uint32};
    const value_type_t _UINT64_RESULT[] = {value_type_t::uint64};

    // One benchmark: its directory and program under benchmarks/, its entry, the sizes it runs at, the results checked
    // in at the two small ones (from its references at the build that added it, and the auditor's run of them for the
    // ctest size), and its references. A full size is the least at which the plain C++ reference takes 10 ms at
    // least and Pyco optimized 1 s at most, on release at 11-1 (Apple M4 Pro): tak's 24, 16, 8 took 1.54 ms, so it
    // runs at 32, 16, 8 (30.8 ms); loops, primes, hash and mandelbrot were raised the same way from the preview's.
    struct _benchmark_t
    {
        const char *name;
        const char *entry;
        signature_t signature;
        int32_t full[3];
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
        {"fib", "fib", {_ONE_INT, 1, _INT32_RESULT, 1}, {35}, {20}, {10}, 6765, 55, benchmarks::fib, benchmarks::fib_checked, benchmarks::fib_both_calls},
        {"fib_iterative", "fib_iterative", {_ONE_INT, 1, _UINT64_RESULT, 1}, {50000000}, {90}, {45}, 2880067194370816120ull, 1134903170, benchmarks::fib_iterative, benchmarks::fib_iterative_checked, nullptr},
        {"tak", "tak", {_THREE_INTS, 3, _INT32_RESULT, 1}, {32, 16, 8}, {12, 8, 4}, {9, 6, 2}, 5, 6, benchmarks::tak, benchmarks::tak_checked, nullptr},
        {"loops", "loops", {_ONE_INT, 1, _INT64_RESULT, 1}, {5000}, {100}, {50}, 25581, 6321, benchmarks::loops, benchmarks::loops_checked, nullptr},
        {"primes", "primes", {_ONE_INT, 1, _INT32_RESULT, 1}, {400000}, {2000}, {1000}, 303, 168, benchmarks::primes, benchmarks::primes_checked, nullptr},
        {"collatz", "collatz", {_ONE_INT, 1, _INT32_RESULT, 1}, {200000}, {2000}, {1000}, 1161, 871, benchmarks::collatz, benchmarks::collatz_checked, nullptr},
        {"hash", "hash", {_ONE_INT, 1, _UINT32_RESULT, 1}, {20000000}, {10000}, {5000}, 268611349, 2368165789u, benchmarks::hash, benchmarks::hash_checked, nullptr},
        {"mandelbrot", "mandelbrot", {_ONE_INT, 1, _INT32_RESULT, 1}, {500}, {40}, {20}, 423, 110, benchmarks::mandelbrot, benchmarks::mandelbrot_checked, nullptr},
    };

    bool _benchmarking = false; // --benchmark: the full sizes, timed

    text_t _text(const char *text)
    {
        return {.data = text, .length = static_cast<uint32_t>(strlen(text))};
    }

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
        snprintf(path, sizeof(path), "%s/%s", PYCO_BENCHMARK_DIRECTORY, program);
        FILE *file = fopen(path, "rb");
        if (!file)
        {
            printf("pyco-benchmark-tests: %s can't be opened\n", path);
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

    bool _compile(test::context_t *context, const char *path, const char *entry, const signature_t &signature, bool unoptimized, _compiled_t *compiled)
    {
        *compiled = {};
        uint32_t length = 0;
        char *text = _read_program(path, &length);
        if (!text)
        {
            return false;
        }
        compiled->compiler = create_compiler({.allocator = context->allocator});
        compiled_t status = compiled->compiler ? compile_text(compiled->compiler, {.data = text, .length = length}, {.root = {}, .files = {}, .required_entry = {}, .unoptimized = unoptimized, .without_debug_info = false, .warnings_as_errors = true}, &compiled->program) : compiled_t::none;
        free(text);
        if (status != compiled_t::compiled)
        {
            text_t diagnostics = compiled->compiler ? diagnostics_text(compiled->compiler) : text_t{};
            printf("pyco-benchmark-tests: %s did not compile (%u): %.*s\n", path, static_cast<uint32_t>(status), static_cast<int>(diagnostics.length), diagnostics.data);
            return false;
        }
        compiled->entry = find(compiled->program, _text(entry), signature);
        compiled->machine = create_context({.allocator = context->allocator, .recursion_limit = 0, .step_budget = 0, .register_capacity = 0});
        if (!compiled->entry._program || !compiled->machine)
        {
            printf("pyco-benchmark-tests: %s's entry %s not found with its signature, or no context\n", path, entry);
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

    // The entry called with `arguments`: its result's bits into `bits`; false when it did not return.
    bool _run(const _compiled_t &compiled, const signature_t &signature, const int32_t *arguments, uint64_t *bits)
    {
        value_t values[3] = {};
        for (uint32_t index = 0; index < signature.parameter_count; index++)
        {
            values[index] = {.type = value_type_t::int32, .as = {.int32 = arguments[index]}};
        }
        value_t result = {};
        call_status_t status = call(compiled.machine, compiled.entry, values, signature.parameter_count, &result, 1);
        *bits = _bits_of(result);
        return status == call_status_t::returned;
    }

    // ---- timing --------------------------------------------------------------------------------------------------

    using _timed_t = void (*)(void *user_data); // one run of what is timed

    struct _times_t
    {
        double least; // nanoseconds a run
        double median;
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
        for (uint32_t measurement = 0; measurement < 5; measurement++)
        {
            uint64_t started = test::wall_nanoseconds();
            for (uint32_t run = 0; run < repeats; run++)
            {
                timed(user_data);
            }
            measured[measurement] = static_cast<double>(test::wall_nanoseconds() - started) / repeats;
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
        return {.least = measured[0], .median = measured[2], .repeats = repeats};
    }

    // What a timed run reads and where it leaves its result, so nothing it computes is unused.
    struct _timing_t
    {
        const _benchmark_t *benchmark;
        const _compiled_t *compiled;
        benchmarks::plain_t plain;
        benchmarks::checked_t checked;
        uint64_t result;
        bool returned;
    };

    void _time_plain(void *user_data)
    {
        _timing_t *timing = static_cast<_timing_t *>(user_data);
        timing->result = timing->plain(timing->benchmark->full);
    }

    void _time_checked(void *user_data)
    {
        _timing_t *timing = static_cast<_timing_t *>(user_data);
        timing->returned = timing->checked(timing->benchmark->full, &timing->result);
    }

    void _time_pyco(void *user_data)
    {
        _timing_t *timing = static_cast<_timing_t *>(user_data);
        timing->returned = _run(*timing->compiled, timing->benchmark->signature, timing->benchmark->full, &timing->result);
    }

    void _print_times(const char *what, const _times_t &times)
    {
        printf(" %s %.2f/%.2f ms", what, times.least / 1e6, times.median / 1e6);
    }

    // The full size's line (`--benchmark`): every time and ratio, every result held to the plain reference's.
    void _benchmark(test::context_t *context, const _benchmark_t &benchmark, const _compiled_t &at_o0, const _compiled_t &optimized)
    {
        _timing_t timing = {.benchmark = &benchmark, .compiled = nullptr, .plain = benchmark.plain, .checked = benchmark.checked, .result = 0, .returned = true};
        _times_t plain = _time(_time_plain, &timing);
        uint64_t expected = timing.result;
        _times_t checked = _time(_time_checked, &timing);
        PYCO_CHECK(context, timing.returned && timing.result == expected);
        _times_t both = {};
        if (benchmark.both_calls)
        {
            timing.plain = benchmark.both_calls;
            both = _time(_time_plain, &timing);
            PYCO_CHECK(context, timing.result == expected);
        }
        timing.compiled = &at_o0;
        _times_t o0 = _time(_time_pyco, &timing);
        PYCO_CHECK(context, timing.returned && timing.result == expected);
        timing.compiled = &optimized;
        _times_t best = _time(_time_pyco, &timing);
        PYCO_CHECK(context, timing.returned && timing.result == expected);
        printf("pyco-benchmark-tests: %s(%d", benchmark.name, benchmark.full[0]);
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
        _print_times("Pyco O0", o0);
        _print_times("Pyco optimized", best);
        printf("; optimized / C++ %.1fx, / C++ checked %.1fx", best.least / plain.least, best.least / checked.least);
        if (benchmark.both_calls)
        {
            printf(", / C++ both calls %.1fx", best.least / both.least);
        }
        printf("; result %llu\n", static_cast<unsigned long long>(expected));
    }

    // What _verify finds wrong with a benchmark, the first of these.
    const char *const _CHECKED_IN = "its reference disagrees with the values checked in";
    const char *const _CHECKED = "its checked reference disagrees with its plain one";
    const char *const _BOTH_CALLS = "its reference of both calls disagrees with its plain one";
    const char *const _FOLDED = "its reference gives one result at both sizes, as one folded on a constant input would";
    const char *const _UNCOMPILED = "its program did not compile, or its entry was not found";
    const char *const _WRONG_AT_O0 = "Pyco's result at O0 disagrees with its reference's";
    const char *const _WRONG_OPTIMIZED = "Pyco's optimized result disagrees with its reference's";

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
    // Pyco's program at O0 and optimized the references' result at both. Null when it is, or the first disagreement,
    // which the self-test holds a planted wrong benchmark to. The compiled programs go to `levels`, which the caller
    // releases, so a benchmark's case times them after.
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
            if (!_compile(context, program, benchmark.entry, benchmark.signature, level == 0, &levels[level]))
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
            printf("pyco-benchmark-tests: %s: %s\n", benchmark.name, wrong);
        }
        return wrong;
    }

    // A benchmark's case: right at the small sizes always, and timed at its full size with `--benchmark`.
    void _run_benchmark(test::context_t *context, const _benchmark_t &benchmark)
    {
        _compiled_t levels[2] = {};
        bool verified = _verify(context, benchmark, levels) == nullptr;
        PYCO_CHECK(context, verified);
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
            value_t result = {};
            boundary->returned = call(boundary->compiled->machine, boundary->nothing, nullptr, 0, &result, 1) == call_status_t::returned && boundary->returned;
            boundary->sum += result.as.int32;
        }
    }

    void _call_four(void *user_data)
    {
        _boundary_t *boundary = static_cast<_boundary_t *>(user_data);
        for (uint32_t index = 0; index < _BOUNDARY_CALLS; index++)
        {
            int32_t first = static_cast<int32_t>(index & 0xFFFF);
            value_t arguments[4] = {{.type = value_type_t::int32, .as = {.int32 = first}}, {.type = value_type_t::int32, .as = {.int32 = 1}}, {.type = value_type_t::int32, .as = {.int32 = 2}}, {.type = value_type_t::int32, .as = {.int32 = 3}}};
            value_t results[2] = {};
            boundary->returned = call(boundary->compiled->machine, boundary->four, arguments, 4, results, 2) == call_status_t::returned && boundary->returned;
            boundary->sum += results[0].as.int32 + results[1].as.int32;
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

// The boundary's cost (plans/003 11): a call through pyco.h of a function of no parameters, and of one of four
// parameters and two results, each against a C++ call across translation units. Checked always; timed with
// `--benchmark`, in nanoseconds a call.
void the_boundary_is_timed(test::context_t *context)
{
    const parameter_t *no_parameters = nullptr;
    const signature_t nothing_signature = {no_parameters, 0, _INT32_RESULT, 1};
    const signature_t four_signature = {_FOUR_INTS, 4, _TWO_INT32_RESULTS, 2};
    _compiled_t compiled = {};
    bool made = _compile(context, "boundary/boundary.pyco", "nothing", nothing_signature, false, &compiled);
    PYCO_CHECK(context, made);
    if (!made)
    {
        _release(&compiled);
        return;
    }
    _boundary_t boundary = {.compiled = &compiled, .nothing = compiled.entry, .four = find(compiled.program, _text("four"), four_signature), .sum = 0, .returned = true};
    PYCO_CHECK(context, boundary.four._program != nullptr);
    value_t arguments[4] = {{.type = value_type_t::int32, .as = {.int32 = 5}}, {.type = value_type_t::int32, .as = {.int32 = 6}}, {.type = value_type_t::int32, .as = {.int32 = 7}}, {.type = value_type_t::int32, .as = {.int32 = 8}}};
    value_t results[2] = {};
    PYCO_CHECK(context, boundary.four._program && call(compiled.machine, boundary.four, arguments, 4, results, 2) == call_status_t::returned && results[0].as.int32 == 11 && results[1].as.int32 == 15);
    if (_benchmarking && boundary.four._program)
    {
        _times_t nothing = _time(_call_nothing, &boundary);
        _times_t four = _time(_call_four, &boundary);
        _times_t cpp_nothing = _time(_call_cpp_nothing, &boundary);
        _times_t cpp_four = _time(_call_cpp_four, &boundary);
        PYCO_CHECK(context, boundary.returned);
        printf("pyco-benchmark-tests: the boundary, ns a call (least/median of 5, %u calls each): through pyco.h, no parameters %.1f/%.1f, four and two results %.1f/%.1f; C++ across translation units %.1f/%.1f and %.1f/%.1f (sum %lld)\n", _BOUNDARY_CALLS,
               nothing.least / _BOUNDARY_CALLS, nothing.median / _BOUNDARY_CALLS, four.least / _BOUNDARY_CALLS, four.median / _BOUNDARY_CALLS, cpp_nothing.least / _BOUNDARY_CALLS, cpp_nothing.median / _BOUNDARY_CALLS, cpp_four.least / _BOUNDARY_CALLS,
               cpp_four.median / _BOUNDARY_CALLS, static_cast<long long>(boundary.sum));
    }
    _release(&compiled);
}

// The runner's self-test (plans/003 11 R9): each of _verify's checks found on a benchmark planted to break it alone,
// beside one that keeps them all, so a check taken out of _verify fails here, whatever the real benchmarks give. The
// fixtures are benchmarks/runner/fixtures/ and fixtures.cpp.
void the_runner_reports_a_wrong_benchmark(test::context_t *context)
{
    const signature_t one_int = {_ONE_INT, 1, _INT32_RESULT, 1};
    const _benchmark_t right = {"identity", "identity", one_int, {5}, {5}, {6}, 5, 6, benchmarks::identity, benchmarks::identity_checked, nullptr, "runner/fixtures/identity.pyco"};
    const _benchmark_t wrong_result = {"off_by_one", "off_by_one", one_int, {5}, {5}, {6}, 5, 6, benchmarks::identity, benchmarks::identity_checked, nullptr, "runner/fixtures/off_by_one.pyco"};
    const _benchmark_t wrong_checked_in = {"identity", "identity", one_int, {5}, {5}, {6}, 5, 7, benchmarks::identity, benchmarks::identity_checked, nullptr, "runner/fixtures/identity.pyco"};
    const _benchmark_t folded = {"constant", "constant", one_int, {5}, {5}, {6}, 7, 7, benchmarks::constant, benchmarks::constant_checked, nullptr, "runner/fixtures/constant.pyco"};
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
        PYCO_CHECK(context, found == planted[index].expected);
        _release(&levels[0]);
        _release(&levels[1]);
    }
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

static const test::case_t CASES[] = {
    {"fib_is_benchmarked", fib_is_benchmarked, false},
    {"fib_iterative_is_benchmarked", fib_iterative_is_benchmarked, false},
    {"tak_is_benchmarked", tak_is_benchmarked, false},
    {"loops_is_benchmarked", loops_is_benchmarked, false},
    {"primes_is_benchmarked", primes_is_benchmarked, false},
    {"collatz_is_benchmarked", collatz_is_benchmarked, false},
    {"hash_is_benchmarked", hash_is_benchmarked, false},
    {"mandelbrot_is_benchmarked", mandelbrot_is_benchmarked, false},
    {"the_boundary_is_timed", the_boundary_is_timed, false},
    {"the_runner_reports_a_wrong_benchmark", the_runner_reports_a_wrong_benchmark, false},
};
// Counted by sizeof: PYCO_COUNT_OF is the library's, from an internal header, which this host does not include.
constexpr uint32_t CASE_COUNT = sizeof(CASES) / sizeof(CASES[0]);
static_assert(CASE_COUNT == sizeof(_BENCHMARKS) / sizeof(_BENCHMARKS[0]) + 2, "a case for each benchmark, the boundary's and the self-test");

// The header of `--benchmark`'s table: the machine, the OS, the compiler, the build, the VM's dispatch and the load.
static void _print_header()
{
    char machine[256] = "unknown";
#if defined(__APPLE__)
    size_t size = sizeof(machine);
    if (sysctlbyname("machdep.cpu.brand_string", machine, &size, nullptr, 0) != 0)
    {
        snprintf(machine, sizeof(machine), "unknown");
    }
#endif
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
#if defined(__clang__)
    const char *compiler = "clang " __clang_version__;
#elif defined(_MSC_VER)
    const char *compiler = "MSVC";
#else
    const char *compiler = "gcc " __VERSION__;
#endif
    printf("pyco-benchmark-tests: --benchmark on %s, %s, %s; the %s build, the VM dispatching by %s; 5 timed runs after a warm-up, each of 50 ms at least; load %.2f %.2f %.2f\n", machine, system, compiler, PYCO_BENCHMARK_BUILD, PYCO_BENCHMARK_DISPATCH, load[0], load[1], load[2]);
    if (strcmp(PYCO_BENCHMARK_BUILD, "Release") != 0)
    {
        printf("pyco-benchmark-tests: this is not the release build, so its times are not comparable\n");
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
        passed[count++] = arguments[index];
    }
    if (_benchmarking)
    {
        passed[count++] = "--case-seconds=0";
        test::prefer_performance_cores();
        _print_header();
    }
    int32_t status = test::run(CASES, CASE_COUNT, count, passed);
    if (_benchmarking)
    {
        double load[3] = {};
#if !defined(_WIN32)
        getloadavg(load, 3);
#endif
        printf("pyco-benchmark-tests: load at the end %.2f %.2f %.2f\n", load[0], load[1], load[2]);
    }
    return status;
}
