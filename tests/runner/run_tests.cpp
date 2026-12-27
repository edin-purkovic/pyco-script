// runner/run_tests.cpp - pyco-script-runner-tests: the test runner (tests/test/) tested on tables of its own. Each case
// runs a small table through pyco_script::test::run with an output that captures the report, then checks the exit code
// and the lines. `pyco-script-runner-tests --deliberate-failure` runs one failing case for real, `--deliberate-hang`
// one that never ends under a limit of 1 s, `--deliberate-nested-hang` a run nested in a case whose own case never ends
// under a limit of 1 s, `--deliberate-slow` one that works 100 ms and sleeps past a limit of 1 s, `--deliberate-wait`
// one that only waits, under a limit of 1 s,
// `--deliberate-hoard` one that allocates without end under a limit of 1 MB, and `--deliberate-seed` one that asks for
// a fresh seed, which ctest entries check end to end (tests/CMakeLists.txt).

#include "test/test.h"

#include <pyco-script/src/core/atomic.h>
#include <pyco-script/src/internal.h>

#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

using namespace pyco_script;

// ---- capturing what a run reports -----------------------------------------------------------------------------------

struct _capture_t
{
    char text[8192];
    uint32_t length;
};

static void _capture_line(void *user_data, const char *line)
{
    _capture_t *capture = static_cast<_capture_t *>(user_data);
    uint32_t line_length = static_cast<uint32_t>(strlen(line));
    if (capture->length + line_length + 2 > sizeof(capture->text))
    {
        return; // the cases' reports are a few lines; a full buffer only drops what no check looks for
    }
    memcpy(capture->text + capture->length, line, line_length);
    capture->length += line_length;
    capture->text[capture->length++] = '\n';
    capture->text[capture->length] = 0;
}

static bool _contains(const _capture_t &capture, const char *text)
{
    return strstr(capture.text, text) != nullptr;
}

// Runs `cases` as the program "nested" with up to two command-line arguments, capturing the report.
static int32_t _run_nested(const test::case_t *cases, uint32_t case_count, _capture_t *capture, const char *first = nullptr, const char *second = nullptr)
{
    const char *arguments[] = {"nested", first, second};
    int32_t argument_count = first ? (second ? 3 : 2) : 1;
    test::run_description_t description = {.output = {.write = _capture_line, .user_data = capture}};
    return test::run(cases, case_count, argument_count, arguments, description);
}

// ---- the cases the nested tables run --------------------------------------------------------------------------------

static void _nested_pass(test::context_t *context)
{
    PYCO_SCRIPT_CHECK(context, true);
    PYCO_SCRIPT_CHECK_EQUAL(context, 2 + 2, 4);
}

// The line of the failing check in the next function, which the report must name.
constexpr int32_t _FAILING_CHECK_LINE = __LINE__ + 3;
static void _nested_fail_then_continue(test::context_t *context)
{
    PYCO_SCRIPT_CHECK(context, false);
    PYCO_SCRIPT_CHECK(context, true);
}

// A failure reported at a place the case names, not at its own line.
static void _nested_fail_at(test::context_t *context)
{
    test::fail_at(context, "docs/language/04-statements.md", 212, "main.pyco 3:5-3:9: tagged error E0411, which is not reported");
    PYCO_SCRIPT_CHECK(context, true);
}

static void _nested_require_stops(test::context_t *context)
{
    PYCO_SCRIPT_REQUIRE(context, false);
    PYCO_SCRIPT_CHECK(context, true); // never reached
}

static void _nested_unequal(test::context_t *context)
{
    int32_t count = 7;
    const char *name = "alpha";
    float32_t ratio = 0.5f;
    PYCO_SCRIPT_CHECK_EQUAL(context, count, 9);
    PYCO_SCRIPT_CHECK_EQUAL(context, name, "beta");
    PYCO_SCRIPT_CHECK_EQUAL(context, ratio, 0.25f);
}

static void _nested_unequal_text(test::context_t *context)
{
    const char *text = "alpha\nbeta\t\"quoted\"\\\x01";
    PYCO_SCRIPT_CHECK_EQUAL(context, text, "plain");
}

static uint32_t _line_count(const _capture_t &capture)
{
    uint32_t lines = 0;
    for (uint32_t index = 0; index < capture.length; index++)
    {
        if (capture.text[index] == '\n')
        {
            lines++;
        }
    }
    return lines;
}

// Each misuse of memory the runner reports, one per nested case. They allocate from the case's own tracker, as any
// case does.
static void _nested_clean(test::context_t *context)
{
    void *block = core::allocate(context->allocator, 24);
    PYCO_SCRIPT_CHECK(context, block != nullptr);
    core::free(context->allocator, block, 24);
}

static void _nested_leak(test::context_t *context)
{
    void *kept = core::allocate(context->allocator, 24);
    PYCO_SCRIPT_CHECK(context, kept != nullptr);
}

static void _nested_double_free(test::context_t *context)
{
    void *block = core::allocate(context->allocator, 16);
    core::free(context->allocator, block, 16);
    core::free(context->allocator, block, 16);
}

static void _nested_foreign_free(test::context_t *context)
{
    uint32_t local = 0;
    core::free(context->allocator, &local, sizeof(local), alignof(uint32_t));
}

static void _nested_wrong_size(test::context_t *context)
{
    void *block = core::allocate(context->allocator, 16);
    core::free(context->allocator, block, 8);
    core::free(context->allocator, block, 16);
}

static void _nested_wrong_alignment(test::context_t *context)
{
    void *block = core::allocate(context->allocator, 16);
    core::free(context->allocator, block, 16, 32);
    core::free(context->allocator, block, 16);
}

static void _nested_overrun(test::context_t *context)
{
    uint8_t *block = static_cast<uint8_t *>(core::allocate(context->allocator, 16));
    core::unpoison(block + 16, 1); // or the address sanitizer stops the write itself (AQ586)
    block[16] = 0;
    core::free(context->allocator, block, 16);
}

static void _nested_overrun_kept(test::context_t *context)
{
    uint8_t *block = static_cast<uint8_t *>(core::allocate(context->allocator, 16));
    core::unpoison(block + 16, 2);
    block[17] = 0;
}

// ---- the cases ------------------------------------------------------------------------------------------------------

// A case that works 600 ms, past half a limit of 1 s, so the nested run says it is nearing its limit (AQ220); with the
// limit at 2 s it is not. By the processor's time, which the limit counts, however long a loaded machine takes to give
// it.
static void _nested_works_600_ms(test::context_t *context)
{
    uint64_t started = test::process_nanoseconds();
    while (test::process_nanoseconds() - started < 600000000)
    {
    }
    PYCO_SCRIPT_CHECK(context, true);
}

// Threads that work and end, one after another, as each case's own does; `*ended` counts them to _THREADS_ENDED.
constexpr uint32_t _THREADS_ENDED = 4000;

static void _work_and_end(void *argument)
{
    uint32_t *worked = static_cast<uint32_t *>(argument);
    for (uint32_t turn = 0; turn < 20000; turn++)
    {
        core::add_relaxed(worked, 1);
    }
}

static void _end_threads(void *argument)
{
    uint32_t *ended = static_cast<uint32_t *>(argument);
    uint32_t worked = 0;
    for (uint32_t index = 0; index < _THREADS_ENDED; index++)
    {
        test::thread_t thread = {};
        if (test::start_thread(&thread, _work_and_end, &worked))
        {
            test::join_thread(&thread);
        }
        core::add_relaxed(ended, 1);
    }
}

static void the_processors_clock_never_goes_back(test::context_t *context)
{
    // On macOS the process's clock reads less for a moment as a thread ends. The watchdog takes the difference of two
    // readings for a case's work, so one that went back was past any limit and ended the run.
    uint32_t ended = 0;
    test::thread_t ending = {};
    PYCO_SCRIPT_REQUIRE(context, test::start_thread(&ending, _end_threads, &ended));
    uint32_t back = 0;
    uint64_t last = test::process_nanoseconds();
    while (core::load_relaxed(&ended) < _THREADS_ENDED)
    {
        uint64_t reading = test::process_nanoseconds();
        back += reading < last ? 1 : 0;
        last = reading;
    }
    test::join_thread(&ending);
    PYCO_SCRIPT_CHECK_EQUAL(context, back, 0u);
}

static void a_case_past_half_its_limit_is_said_nearing_it(test::context_t *context)
{
    static const test::case_t nested[] = {{"quick", _nested_pass}, {"slow", _nested_works_600_ms}};
    _capture_t capture = {};
    PYCO_SCRIPT_CHECK_EQUAL(context, _run_nested(nested, PYCO_SCRIPT_COUNT_OF(nested), &capture, "--case-seconds=1", "--case-times"), 0);
    PYCO_SCRIPT_CHECK(context, _contains(capture, "nested: the slowest case slow worked 0."));
    PYCO_SCRIPT_CHECK(context, _contains(capture, " s of its 1 s limit (NEARING ITS LIMIT: past half of it)\n"));
    _capture_t roomy = {};
    PYCO_SCRIPT_CHECK_EQUAL(context, _run_nested(nested, PYCO_SCRIPT_COUNT_OF(nested), &roomy, "--case-seconds=2", "--case-times"), 0);
    PYCO_SCRIPT_CHECK(context, _contains(roomy, " s of its 2 s limit\n"));
    PYCO_SCRIPT_CHECK(context, !_contains(roomy, "NEARING ITS LIMIT"));
}

static void passing_cases_exit_zero(test::context_t *context)
{
    static const test::case_t nested[] = {{"first", _nested_pass}, {"second", _nested_pass}};
    _capture_t capture = {};
    PYCO_SCRIPT_CHECK_EQUAL(context, _run_nested(nested, PYCO_SCRIPT_COUNT_OF(nested), &capture), 0);
    PYCO_SCRIPT_CHECK(context, _contains(capture, "nested: 2 cases, 4 checks, 0 failed\n"));
    PYCO_SCRIPT_CHECK(context, !_contains(capture, "FAIL"));
    // The run's peak memory, on a line of its own right after the summary, never 0 on the platforms built (AQ91).
    PYCO_SCRIPT_CHECK(context, _contains(capture, "nested: 2 cases, 4 checks, 0 failed\nnested: peak memory "));
    PYCO_SCRIPT_CHECK(context, !_contains(capture, "nested: peak memory 0 MB"));
}

static void failing_check_names_case_file_and_line(test::context_t *context)
{
    static const test::case_t nested[] = {{"fail_then_continue", _nested_fail_then_continue}};
    _capture_t capture = {};
    PYCO_SCRIPT_CHECK_EQUAL(context, _run_nested(nested, PYCO_SCRIPT_COUNT_OF(nested), &capture), 1);
    char expected[512];
    snprintf(expected, sizeof(expected), "FAIL fail_then_continue %s:%d: false\n", __FILE__, static_cast<int>(_FAILING_CHECK_LINE));
    PYCO_SCRIPT_CHECK(context, _contains(capture, expected));
}

static void failure_at_a_named_place_is_reported_there(test::context_t *context)
{
    // test::fail_at: the line a failing check's is, with the case's file and line and its message, and one failed
    // check among the case's others.
    static const test::case_t nested[] = {{"fail_at", _nested_fail_at}};
    _capture_t capture = {};
    PYCO_SCRIPT_CHECK_EQUAL(context, _run_nested(nested, PYCO_SCRIPT_COUNT_OF(nested), &capture), 1);
    PYCO_SCRIPT_CHECK(context, _contains(capture, "FAIL fail_at docs/language/04-statements.md:212: main.pyco 3:5-3:9: tagged error E0411, which is not reported\n"));
    PYCO_SCRIPT_CHECK(context, _contains(capture, "nested: 1 cases, 2 checks, 1 failed\n"));
}

static void failing_check_lets_the_case_continue(test::context_t *context)
{
    static const test::case_t nested[] = {{"fail_then_continue", _nested_fail_then_continue}};
    _capture_t capture = {};
    _run_nested(nested, PYCO_SCRIPT_COUNT_OF(nested), &capture);
    PYCO_SCRIPT_CHECK(context, _contains(capture, "nested: 1 cases, 2 checks, 1 failed\n"));
}

static void failing_require_stops_the_case(test::context_t *context)
{
    static const test::case_t nested[] = {{"require_stops", _nested_require_stops}};
    _capture_t capture = {};
    PYCO_SCRIPT_CHECK_EQUAL(context, _run_nested(nested, PYCO_SCRIPT_COUNT_OF(nested), &capture), 1);
    PYCO_SCRIPT_CHECK(context, _contains(capture, "FAIL require_stops "));
    PYCO_SCRIPT_CHECK(context, _contains(capture, "nested: 1 cases, 1 checks, 1 failed\n"));
}

static void check_equal_prints_both_values(test::context_t *context)
{
    static const test::case_t nested[] = {{"unequal", _nested_unequal}};
    _capture_t capture = {};
    PYCO_SCRIPT_CHECK_EQUAL(context, _run_nested(nested, PYCO_SCRIPT_COUNT_OF(nested), &capture), 1);
    PYCO_SCRIPT_CHECK(context, _contains(capture, ": count == 9: 7 is not 9\n"));
    PYCO_SCRIPT_CHECK(context, _contains(capture, ": name == \"beta\": \"alpha\" is not \"beta\"\n"));
    PYCO_SCRIPT_CHECK(context, _contains(capture, ": ratio == 0.25f: 0.5 is not 0.25\n"));
    PYCO_SCRIPT_CHECK(context, _contains(capture, "nested: 1 cases, 3 checks, 1 failed\n")); // three failures, one failed case
}

// A string with control characters in it is written escaped, as the specification writes expectations, so the failure
// stays one line of the report.
static void check_equal_writes_a_string_on_one_line(test::context_t *context)
{
    static const test::case_t nested[] = {{"unequal_text", _nested_unequal_text}};
    _capture_t capture = {};
    PYCO_SCRIPT_CHECK_EQUAL(context, _run_nested(nested, PYCO_SCRIPT_COUNT_OF(nested), &capture), 1);
    PYCO_SCRIPT_CHECK(context, _contains(capture, ": text == \"plain\": \"alpha\\nbeta\\t\\\"quoted\\\"\\\\\\x01\" is not \"plain\"\n"));
    PYCO_SCRIPT_CHECK_EQUAL(context, _line_count(capture), 3); // the FAIL line, the summary and the peak memory
}

// That this compiles is most of the check: every integer type, whatever the platform names it, against a literal,
// with no overload ambiguous and no conversion warning under -Werror.
static void check_equal_takes_every_value_type(test::context_t *context)
{
    int8_t small_signed = -8;
    int16_t short_signed = -16;
    int32_t signed_value = -32;
    int64_t long_signed = -64;
    uint8_t small_unsigned = 8;
    uint16_t short_unsigned = 16;
    uint32_t unsigned_value = 32;
    uint64_t long_unsigned = 64;
    size_t size = 3;
    uintptr_t address = 0x10;
    char letter = 'a';
    bool flag = true;
    float32_t single = 0.5f;
    float64_t precise = 0.25;
    const char *text = "pyco";
    char buffer[] = "pyco";
    char *mutable_text = buffer;
    const char *nothing = nullptr;
    PYCO_SCRIPT_CHECK_EQUAL(context, small_signed, -8);
    PYCO_SCRIPT_CHECK_EQUAL(context, short_signed, -16);
    PYCO_SCRIPT_CHECK_EQUAL(context, signed_value, -32);
    PYCO_SCRIPT_CHECK_EQUAL(context, long_signed, -64);
    PYCO_SCRIPT_CHECK_EQUAL(context, small_unsigned, 8);
    PYCO_SCRIPT_CHECK_EQUAL(context, short_unsigned, 16);
    PYCO_SCRIPT_CHECK_EQUAL(context, unsigned_value, 32);
    PYCO_SCRIPT_CHECK_EQUAL(context, long_unsigned, 64);
    PYCO_SCRIPT_CHECK_EQUAL(context, size, 3);
    PYCO_SCRIPT_CHECK_EQUAL(context, address, 0x10);
    PYCO_SCRIPT_CHECK_EQUAL(context, letter, 'a');
    PYCO_SCRIPT_CHECK_EQUAL(context, flag, true);
    PYCO_SCRIPT_CHECK_EQUAL(context, single, 0.5f);
    PYCO_SCRIPT_CHECK_EQUAL(context, precise, 0.25);
    PYCO_SCRIPT_CHECK_EQUAL(context, text, "pyco");
    PYCO_SCRIPT_CHECK_EQUAL(context, mutable_text, buffer);
    PYCO_SCRIPT_CHECK_EQUAL(context, text, mutable_text); // by content: the two pointers differ
    PYCO_SCRIPT_CHECK_EQUAL(context, nothing, nullptr);
}

static void exact_filter_runs_one_case(test::context_t *context)
{
    static const test::case_t nested[] = {{"alpha", _nested_pass}, {"alpha_beta", _nested_fail_then_continue}};
    _capture_t capture = {};
    PYCO_SCRIPT_CHECK_EQUAL(context, _run_nested(nested, PYCO_SCRIPT_COUNT_OF(nested), &capture, "alpha"), 0);
    PYCO_SCRIPT_CHECK(context, _contains(capture, "nested: 1 cases, 2 checks, 0 failed\n")); // alpha_beta, which alpha prefixes, did not run
}

static void prefix_filter_runs_every_match(test::context_t *context)
{
    static const test::case_t nested[] = {{"alpha", _nested_pass}, {"alpha_beta", _nested_pass}, {"gamma", _nested_fail_then_continue}};
    _capture_t capture = {};
    PYCO_SCRIPT_CHECK_EQUAL(context, _run_nested(nested, PYCO_SCRIPT_COUNT_OF(nested), &capture, "alpha*"), 0);
    PYCO_SCRIPT_CHECK(context, _contains(capture, "nested: 2 cases, 4 checks, 0 failed\n"));
    _capture_t both = {};
    PYCO_SCRIPT_CHECK_EQUAL(context, _run_nested(nested, PYCO_SCRIPT_COUNT_OF(nested), &both, "alpha_beta", "gamma"), 1);
    PYCO_SCRIPT_CHECK(context, _contains(both, "nested: 2 cases, 4 checks, 1 failed\n"));
}

static void filter_matching_nothing_is_a_usage_error(test::context_t *context)
{
    static const test::case_t nested[] = {{"alpha", _nested_pass}};
    _capture_t exact = {};
    PYCO_SCRIPT_CHECK_EQUAL(context, _run_nested(nested, PYCO_SCRIPT_COUNT_OF(nested), &exact, "alpah"), 2);
    PYCO_SCRIPT_CHECK(context, _contains(exact, "nested: no case matches \"alpah\"\n"));
    PYCO_SCRIPT_CHECK(context, !_contains(exact, "cases,")); // nothing ran
    _capture_t prefix = {};
    PYCO_SCRIPT_CHECK_EQUAL(context, _run_nested(nested, PYCO_SCRIPT_COUNT_OF(nested), &prefix, "beta*"), 2);
    _capture_t one_bad = {};
    PYCO_SCRIPT_CHECK_EQUAL(context, _run_nested(nested, PYCO_SCRIPT_COUNT_OF(nested), &one_bad, "alpha", "missing"), 2); // one good filter does not excuse a bad one
}

static void unknown_option_is_a_usage_error(test::context_t *context)
{
    static const test::case_t nested[] = {{"alpha", _nested_pass}};
    _capture_t capture = {};
    PYCO_SCRIPT_CHECK_EQUAL(context, _run_nested(nested, PYCO_SCRIPT_COUNT_OF(nested), &capture, "--verbose"), 2);
    PYCO_SCRIPT_CHECK(context, _contains(capture, "nested: unknown option --verbose"));
}

static void list_prints_names_and_runs_nothing(test::context_t *context)
{
    static const test::case_t nested[] = {{"alpha", _nested_fail_then_continue}, {"beta", _nested_fail_then_continue}};
    _capture_t capture = {};
    PYCO_SCRIPT_CHECK_EQUAL(context, _run_nested(nested, PYCO_SCRIPT_COUNT_OF(nested), &capture, "--list"), 0);
    PYCO_SCRIPT_CHECK_EQUAL(context, static_cast<const char *>(capture.text), "alpha\nbeta\n"); // no FAIL line: the failing cases did not run
    _capture_t filtered = {};
    PYCO_SCRIPT_CHECK_EQUAL(context, _run_nested(nested, PYCO_SCRIPT_COUNT_OF(nested), &filtered, "--list", "b*"), 0);
    PYCO_SCRIPT_CHECK_EQUAL(context, static_cast<const char *>(filtered.text), "beta\n");
}

static void bad_tables_are_usage_errors(test::context_t *context)
{
    static const test::case_t duplicated[] = {{"alpha", _nested_pass}, {"alpha", _nested_pass}};
    static const test::case_t upper_case[] = {{"Alpha", _nested_pass}};
    static const test::case_t leading_digit[] = {{"1_alpha", _nested_pass}};
    static const test::case_t empty_name[] = {{"", _nested_pass}};
    static const test::case_t no_function[] = {{"alpha", nullptr}};
    _capture_t capture = {};
    PYCO_SCRIPT_CHECK_EQUAL(context, _run_nested(duplicated, PYCO_SCRIPT_COUNT_OF(duplicated), &capture), 2);
    PYCO_SCRIPT_CHECK(context, _contains(capture, "nested: the case name \"alpha\" is in the table twice\n"));
    PYCO_SCRIPT_CHECK(context, !_contains(capture, "cases,")); // a bad table runs nothing
    PYCO_SCRIPT_CHECK_EQUAL(context, _run_nested(upper_case, PYCO_SCRIPT_COUNT_OF(upper_case), &capture), 2);
    PYCO_SCRIPT_CHECK_EQUAL(context, _run_nested(leading_digit, PYCO_SCRIPT_COUNT_OF(leading_digit), &capture), 2);
    PYCO_SCRIPT_CHECK_EQUAL(context, _run_nested(empty_name, PYCO_SCRIPT_COUNT_OF(empty_name), &capture), 2);
    PYCO_SCRIPT_CHECK_EQUAL(context, _run_nested(no_function, PYCO_SCRIPT_COUNT_OF(no_function), &capture), 2);
}

static void memory_misuse_fails_the_case(test::context_t *context)
{
    static const test::case_t nested[] = {
        {"clean", _nested_clean},
        {"leak", _nested_leak},
        {"double_free", _nested_double_free},
        {"foreign_free", _nested_foreign_free},
        {"wrong_size", _nested_wrong_size},
        {"wrong_alignment", _nested_wrong_alignment},
        {"overrun", _nested_overrun},
        {"overrun_kept", _nested_overrun_kept},
    };
    _capture_t capture = {};
    PYCO_SCRIPT_CHECK_EQUAL(context, _run_nested(nested, PYCO_SCRIPT_COUNT_OF(nested), &capture), 1);
    PYCO_SCRIPT_CHECK(context, !_contains(capture, "FAIL clean "));
    PYCO_SCRIPT_CHECK(context, _contains(capture, "FAIL leak leak: allocation #1, 24 bytes\n"));
    PYCO_SCRIPT_CHECK(context, _contains(capture, "FAIL double_free memory: free of a pointer that is not allocated here (freed twice, or never allocated)\n"));
    PYCO_SCRIPT_CHECK(context, _contains(capture, "FAIL foreign_free memory: free of a pointer that is not allocated here"));
    PYCO_SCRIPT_CHECK(context, _contains(capture, "FAIL wrong_size memory: allocation #1 (16 bytes) freed or reallocated with size 8\n"));
    PYCO_SCRIPT_CHECK(context, _contains(capture, "FAIL wrong_alignment memory: allocation #1 (16 bytes, alignment 16) freed or reallocated with alignment 32\n"));
    PYCO_SCRIPT_CHECK(context, _contains(capture, "FAIL overrun memory: allocation #1 (16 bytes) written past its end\n"));
    PYCO_SCRIPT_CHECK(context, _contains(capture, "FAIL overrun_kept memory: allocation #1 (16 bytes) written past its end\n"));
    PYCO_SCRIPT_CHECK(context, _contains(capture, "FAIL overrun_kept leak: allocation #1, 16 bytes\n"));
    PYCO_SCRIPT_CHECK(context, _contains(capture, "nested: 8 cases, "));
    PYCO_SCRIPT_CHECK(context, _contains(capture, ", 7 failed\n"));
}

static void break_at_needs_a_number(test::context_t *context)
{
    static const test::case_t nested[] = {{"alpha", _nested_pass}};
    _capture_t capture = {};
    PYCO_SCRIPT_CHECK_EQUAL(context, _run_nested(nested, PYCO_SCRIPT_COUNT_OF(nested), &capture, "--break-at=0"), 2);
    PYCO_SCRIPT_CHECK_EQUAL(context, _run_nested(nested, PYCO_SCRIPT_COUNT_OF(nested), &capture, "--break-at=x"), 2);
    PYCO_SCRIPT_CHECK_EQUAL(context, _run_nested(nested, PYCO_SCRIPT_COUNT_OF(nested), &capture, "--break-at=99999"), 0); // no allocation reaches it
}

static void _nested_seed_and_iterations(test::context_t *context)
{
    PYCO_SCRIPT_CHECK_EQUAL(context, test::seed(context), 5u);
    PYCO_SCRIPT_CHECK_EQUAL(context, test::iterations(context, 100), 3u);
}

static void _nested_default_iterations(test::context_t *context)
{
    PYCO_SCRIPT_CHECK_EQUAL(context, test::iterations(context, 100), 100u);
    PYCO_SCRIPT_CHECK_EQUAL(context, test::input(context), test::NO_INPUT);
}

static void _nested_input(test::context_t *context)
{
    PYCO_SCRIPT_CHECK_EQUAL(context, test::input(context), 7u);
}

static void _nested_seeded_failure(test::context_t *context)
{
    test::random_t random = {.state = test::seed(context)};
    PYCO_SCRIPT_CHECK(context, test::next(&random) == 0); // fails for every seed but a vanishing few
}

static void _nested_unseeded_failure(test::context_t *context)
{
    PYCO_SCRIPT_CHECK(context, false);
}

static void seed_and_iterations_reach_the_case(test::context_t *context)
{
    static const test::case_t given[] = {{"given", _nested_seed_and_iterations}};
    static const test::case_t defaulted[] = {{"defaulted", _nested_default_iterations}};
    static const test::case_t one_input[] = {{"one_input", _nested_input}};
    _capture_t capture = {};
    PYCO_SCRIPT_CHECK_EQUAL(context, _run_nested(given, PYCO_SCRIPT_COUNT_OF(given), &capture, "--seed=5", "--iterations=3"), 0);
    PYCO_SCRIPT_CHECK_EQUAL(context, _run_nested(defaulted, PYCO_SCRIPT_COUNT_OF(defaulted), &capture), 0);
    PYCO_SCRIPT_CHECK_EQUAL(context, _run_nested(one_input, PYCO_SCRIPT_COUNT_OF(one_input), &capture, "--input=7"), 0);
}

static void seed_and_iterations_need_numbers(test::context_t *context)
{
    static const test::case_t nested[] = {{"alpha", _nested_pass}};
    _capture_t capture = {};
    PYCO_SCRIPT_CHECK_EQUAL(context, _run_nested(nested, PYCO_SCRIPT_COUNT_OF(nested), &capture, "--seed=x"), 2);
    PYCO_SCRIPT_CHECK_EQUAL(context, _run_nested(nested, PYCO_SCRIPT_COUNT_OF(nested), &capture, "--seed="), 2);
    PYCO_SCRIPT_CHECK_EQUAL(context, _run_nested(nested, PYCO_SCRIPT_COUNT_OF(nested), &capture, "--iterations=0"), 2);
    PYCO_SCRIPT_CHECK_EQUAL(context, _run_nested(nested, PYCO_SCRIPT_COUNT_OF(nested), &capture, "--iterations=4294967296"), 2);
    PYCO_SCRIPT_CHECK_EQUAL(context, _run_nested(nested, PYCO_SCRIPT_COUNT_OF(nested), &capture, "--seed=0"), 0);
    // An input is an index from 0; UINT32_MAX is NO_INPUT, so the largest given is one less.
    PYCO_SCRIPT_CHECK_EQUAL(context, _run_nested(nested, PYCO_SCRIPT_COUNT_OF(nested), &capture, "--input=x"), 2);
    PYCO_SCRIPT_CHECK_EQUAL(context, _run_nested(nested, PYCO_SCRIPT_COUNT_OF(nested), &capture, "--input=4294967295"), 2);
    PYCO_SCRIPT_CHECK_EQUAL(context, _run_nested(nested, PYCO_SCRIPT_COUNT_OF(nested), &capture, "--input=0"), 0);
}

// A fuzz of the shape the suites' fuzzes have: inputs drawn from the run's seed, input K alone under `--input=K`, and a
// failure reported with the line that repeats it. Input 6 fails, past the default count of 4, so a run reaches it only
// when given more iterations, or that line.
static void _nested_fuzz_failing_past_its_count(test::context_t *context)
{
    uint64_t seed = test::seed(context);
    test::random_t random = {.state = seed};
    uint32_t count = test::iterations(context, 4);
    uint32_t only = test::input(context);
    for (uint32_t input = 0; input < count; input++)
    {
        uint64_t word = test::next(&random);
        if (only != test::NO_INPUT && input != only)
        {
            continue;
        }
        PYCO_SCRIPT_CHECK(context, true); // one check an input run
        if (input == 6)
        {
            char message[160];
            snprintf(message, sizeof(message), "input %u, drawn %016llx, fails (--seed=%llu --input=%u)", input, static_cast<unsigned long long>(word), static_cast<unsigned long long>(seed), input);
            test::fail_at(context, __FILE__, __LINE__, message);
        }
    }
}

static void a_failure_repeats_from_its_printed_line(test::context_t *context)
{
    // AQ53, R4: a fuzz's failure line, `--seed=S --input=K`, repeats the failure alone though K is past the case's
    // default count. Run with those two options and nothing else, the line read back from the first run's report, it
    // fails at the same input with the same word drawn, after running that one input alone.
    static const test::case_t nested[] = {{"fuzz", _nested_fuzz_failing_past_its_count}};
    _capture_t first = {};
    PYCO_SCRIPT_CHECK_EQUAL(context, _run_nested(nested, PYCO_SCRIPT_COUNT_OF(nested), &first, "--seed=5", "--iterations=8"), 1);
    PYCO_SCRIPT_CHECK(context, _contains(first, "nested: 1 cases, 9 checks, 1 failed"));
    const char *failure = strstr(first.text, "input 6, drawn ");
    const char *line = strstr(first.text, "(--seed=");
    PYCO_SCRIPT_REQUIRE(context, failure != nullptr && line != nullptr && line > failure);
    unsigned long long seed = 0;
    uint32_t input = 0;
    PYCO_SCRIPT_REQUIRE(context, sscanf(line, "(--seed=%llu --input=%u)", &seed, &input) == 2);
    PYCO_SCRIPT_CHECK(context, seed == 5 && input == 6);
    char seed_option[40];
    char input_option[40];
    snprintf(seed_option, sizeof(seed_option), "--seed=%llu", seed);
    snprintf(input_option, sizeof(input_option), "--input=%u", input);
    // The failure's text, from "input 6" to the line's end, the same in the repeat.
    char expected[160];
    const char *end = strchr(line, ')');
    PYCO_SCRIPT_REQUIRE(context, end != nullptr && static_cast<size_t>(end + 1 - failure) < sizeof(expected));
    memcpy(expected, failure, static_cast<size_t>(end + 1 - failure));
    expected[end + 1 - failure] = 0;
    _capture_t repeated = {};
    PYCO_SCRIPT_CHECK_EQUAL(context, _run_nested(nested, PYCO_SCRIPT_COUNT_OF(nested), &repeated, seed_option, input_option), 1);
    PYCO_SCRIPT_CHECK(context, _contains(repeated, expected));
    PYCO_SCRIPT_CHECK(context, _contains(repeated, "nested: 1 cases, 2 checks, 1 failed"));
}

// Cases inside their limit pass with the watchdog running, `--case-times` prints each one's time, and the limit takes
// a number from 0, which is none, to UINT32_MAX. A case past its limit ends the real process, which a ctest entry
// checks (`--deliberate-hang`).
static void case_seconds_and_case_times_are_read(test::context_t *context)
{
    static const test::case_t nested[] = {{"alpha", _nested_pass}, {"beta", _nested_pass}};
    _capture_t timed = {};
    PYCO_SCRIPT_CHECK_EQUAL(context, _run_nested(nested, PYCO_SCRIPT_COUNT_OF(nested), &timed, "--case-seconds=5", "--case-times"), 0);
    PYCO_SCRIPT_CHECK(context, _contains(timed, "nested: case alpha took ") && _contains(timed, "nested: case beta took ") && _contains(timed, " s of the processor"));
    _capture_t untimed = {};
    PYCO_SCRIPT_CHECK_EQUAL(context, _run_nested(nested, PYCO_SCRIPT_COUNT_OF(nested), &untimed, "--case-seconds=0"), 0);
    PYCO_SCRIPT_CHECK(context, !_contains(untimed, " took "));
    _capture_t bad = {};
    PYCO_SCRIPT_CHECK_EQUAL(context, _run_nested(nested, PYCO_SCRIPT_COUNT_OF(nested), &bad, "--case-seconds=x"), 2);
    PYCO_SCRIPT_CHECK_EQUAL(context, _run_nested(nested, PYCO_SCRIPT_COUNT_OF(nested), &bad, "--case-seconds="), 2);
    PYCO_SCRIPT_CHECK_EQUAL(context, _run_nested(nested, PYCO_SCRIPT_COUNT_OF(nested), &bad, "--case-seconds=4294967296"), 2);
    PYCO_SCRIPT_CHECK(context, _contains(bad, "nested: unknown option --case-seconds=x"));
}

static void failing_case_prints_the_seed_it_used(test::context_t *context)
{
    // AQ28: a case says its seed when it first takes it, before anything it checks, so a crash later leaves the seed
    // said; a failing one says it again at its end. A case that never takes it says neither.
    static const test::case_t nested[] = {{"seeded", _nested_seeded_failure}, {"unseeded", _nested_unseeded_failure}};
    _capture_t capture = {};
    PYCO_SCRIPT_CHECK_EQUAL(context, _run_nested(nested, PYCO_SCRIPT_COUNT_OF(nested), &capture, "--seed=77"), 1);
    const char *taken = strstr(capture.text, "nested: case seeded uses seed 77; --seed=77 repeats it\n");
    const char *failed = strstr(capture.text, "FAIL seeded");
    PYCO_SCRIPT_CHECK(context, taken != nullptr && failed != nullptr && taken < failed);
    PYCO_SCRIPT_CHECK(context, _contains(capture, "nested: case seeded used seed 77; --seed=77 repeats it\n"));
    PYCO_SCRIPT_CHECK(context, !_contains(capture, "case unseeded used seed") && !_contains(capture, "case unseeded uses seed"));
}

// ---- long-input cases -----------------------------------------------------------------------------------------------

static void without_growth_leaves_out_long_input_cases(test::context_t *context)
{
    // A reversion table's first pass runs every case but the long-input ones (CLAUDE.md, "Test time goes only where it
    // can tell something"), and a filter that names only those matches nothing.
    static const test::case_t nested[] = {{"alpha", _nested_pass}, {"slow", _nested_fail_then_continue, true}, {"alpha_slow", _nested_pass, true}};
    _capture_t every = {};
    PYCO_SCRIPT_CHECK_EQUAL(context, _run_nested(nested, PYCO_SCRIPT_COUNT_OF(nested), &every), 1);
    PYCO_SCRIPT_CHECK(context, _contains(every, "nested: 3 cases, "));
    _capture_t without = {};
    PYCO_SCRIPT_CHECK_EQUAL(context, _run_nested(nested, PYCO_SCRIPT_COUNT_OF(nested), &without, "--without-growth"), 0);
    PYCO_SCRIPT_CHECK(context, _contains(without, "nested: 1 cases, 2 checks, 0 failed\n"));
    _capture_t prefixed = {};
    PYCO_SCRIPT_CHECK_EQUAL(context, _run_nested(nested, PYCO_SCRIPT_COUNT_OF(nested), &prefixed, "--without-growth", "alpha*"), 0);
    PYCO_SCRIPT_CHECK(context, _contains(prefixed, "nested: 1 cases, 2 checks, 0 failed\n"));
    _capture_t listed = {};
    PYCO_SCRIPT_CHECK_EQUAL(context, _run_nested(nested, PYCO_SCRIPT_COUNT_OF(nested), &listed, "--list", "--without-growth"), 0);
    PYCO_SCRIPT_CHECK_EQUAL(context, static_cast<const char *>(listed.text), "alpha\n");
    _capture_t named = {};
    PYCO_SCRIPT_CHECK_EQUAL(context, _run_nested(nested, PYCO_SCRIPT_COUNT_OF(nested), &named, "--without-growth", "slow"), 2);
    PYCO_SCRIPT_CHECK(context, _contains(named, "nested: no case matches \"slow\"\n"));
}

// The sizes a fake measure was asked for, and the times it gives: linear, quadratic in its second phase, linear with
// one run of each larger size fifty times slower, as a run that load slowed, linear phases in a whole run that spends
// processor time quadratic in its items, as a cost in a phase no name times, or quadratic with a share so small that
// only the last size shows it.
enum class _fake_t
{
    linear,
    quadratic,
    slowed,
    whole_quadratic,
    slight,
};

static uint32_t _measured_sizes[24];
static uint32_t _measured_count;

static bool _fake_measure(test::context_t *context, void *user_data, uint32_t count, double *seconds)
{
    PYCO_SCRIPT_UNUSED(context);
    _fake_t fake = *static_cast<const _fake_t *>(user_data);
    uint32_t run = _measured_count;
    _measured_sizes[run < 24 ? run : 23] = count;
    _measured_count++;
    double linear = static_cast<double>(count) * 1e-6;
    seconds[0] = linear;
    seconds[1] = fake == _fake_t::quadratic ? static_cast<double>(count) * static_cast<double>(count) * 1e-8 : linear;
    if (fake == _fake_t::slight)
    {
        seconds[1] += static_cast<double>(count) * static_cast<double>(count) * 1e-10;
    }
    if (fake == _fake_t::slowed && run % 6 == 3)
    {
        seconds[0] *= 50.0;
        seconds[1] *= 50.0;
    }
    if (fake == _fake_t::whole_quadratic)
    {
        // 1.6e-9 s per pair of items: 2.5 ms at 1250, past the floor, and 0.16 s at 10000.
        clock_t until = clock() + static_cast<clock_t>(static_cast<double>(count) * static_cast<double>(count) * 1.6e-9 * CLOCKS_PER_SEC);
        while (clock() < until)
        {
        }
    }
    return true;
}

static _fake_t _fake = _fake_t::linear;

static void _nested_growth(test::context_t *context)
{
    const char *const names[2] = {"first", "second"};
    PYCO_SCRIPT_UNUSED(test::grows_linearly(context, names, 2, _fake_measure, &_fake, 80000));
}

static void growth_fails_at_the_first_size_past_linear(test::context_t *context)
{
    // The ladder: a 512th against a 64th, the 64th against an eighth, then the eighth against the whole, each pair run
    // three times, interleaved, each size's least time compared, the smaller counting as 2 ms at least.
    static const test::case_t nested[] = {{"growth", _nested_growth, true}};
    // Linear phases pass, each ratio printed at the whole size.
    _fake = _fake_t::linear;
    _capture_t passed = {};
    _measured_count = 0;
    PYCO_SCRIPT_CHECK_EQUAL(context, _run_nested(nested, PYCO_SCRIPT_COUNT_OF(nested), &passed), 0);
    const uint32_t order[18] = {156, 1250, 156, 1250, 156, 1250, 1250, 10000, 1250, 10000, 1250, 10000, 10000, 80000, 10000, 80000, 10000, 80000};
    bool interleaved = _measured_count == 18;
    for (uint32_t index = 0; index < 18 && interleaved; index++)
    {
        interleaved = _measured_sizes[index] == order[index];
    }
    PYCO_SCRIPT_CHECK(context, interleaved);
    PYCO_SCRIPT_CHECK(context, _contains(passed, "nested: first grew 8.0 times for 8 times the items (0.080 s)\n") && _contains(passed, "nested: second grew 8.0 times for 8 times the items (0.080 s)\n"));
    // One run of each larger size slowed fifty times decides nothing: the least of three is measured.
    _fake = _fake_t::slowed;
    _capture_t slowed = {};
    _measured_count = 0;
    PYCO_SCRIPT_CHECK_EQUAL(context, _run_nested(nested, PYCO_SCRIPT_COUNT_OF(nested), &slowed), 0);
    PYCO_SCRIPT_CHECK(context, _contains(slowed, "nested: first grew 8.0 times for 8 times the items (0.080 s)\n"));
    // A quadratic phase passes the 64th, its 512th under the floor, and fails at the eighth, 64 times its 64th's least
    // time; the whole size is never measured.
    _fake = _fake_t::quadratic;
    _capture_t failed = {};
    _measured_count = 0;
    PYCO_SCRIPT_CHECK_EQUAL(context, _run_nested(nested, PYCO_SCRIPT_COUNT_OF(nested), &failed), 1);
    PYCO_SCRIPT_CHECK(context, _measured_count == 12);
    PYCO_SCRIPT_CHECK(context, _contains(failed, "nested: second grew 64.0 times for 8 times the items (1.000 s)\n"));
    PYCO_SCRIPT_CHECK(context, _contains(failed, "second: 10000 items took 1.000 s, and 1250 took 0.016 s: 64.0 times, not linear"));
    PYCO_SCRIPT_CHECK(context, !_contains(failed, "nested: first grew")); // the linear phase prints only at the whole size
    // Each whole run is timed as well, on the same ladder: linear phases in a quadratic run fail at the eighth, on the
    // whole run's own line.
    _fake = _fake_t::whole_quadratic;
    _capture_t whole = {};
    _measured_count = 0;
    PYCO_SCRIPT_CHECK_EQUAL(context, _run_nested(nested, PYCO_SCRIPT_COUNT_OF(nested), &whole), 1);
    PYCO_SCRIPT_CHECK(context, _measured_count == 12);
    PYCO_SCRIPT_CHECK(context, _contains(whole, "nested: the whole run grew ") && _contains(whole, "the whole run: 10000 items took ") && _contains(whole, "times, not linear"));
    PYCO_SCRIPT_CHECK(context, !_contains(whole, "nested: first grew") && !_contains(whole, "nested: second grew"));
    // A share only the last size shows fails there, 0.720 s against 0.020 s, and the line says it was the last.
    _fake = _fake_t::slight;
    _capture_t slight = {};
    _measured_count = 0;
    PYCO_SCRIPT_CHECK_EQUAL(context, _run_nested(nested, PYCO_SCRIPT_COUNT_OF(nested), &slight), 1);
    PYCO_SCRIPT_CHECK(context, _measured_count == 18);
    PYCO_SCRIPT_CHECK(context, _contains(slight, "second: 80000 items, the last size, took 0.720 s, and 10000 took 0.020 s: 36.0 times, not linear"));
    // A linear whole run passes, its ratio printed at the whole size beside the phases'.
    PYCO_SCRIPT_CHECK(context, _contains(passed, "nested: the whole run grew "));
}

// ---- a directory's files --------------------------------------------------------------------------------------------

static bool _write_file(const char *directory, const char *name)
{
    char path[1024];
    snprintf(path, sizeof(path), "%s/%s", directory, name);
    FILE *opened = fopen(path, "wb");
    bool written = opened != nullptr && fputs("x", opened) >= 0;
    return opened != nullptr && fclose(opened) == 0 && written;
}

static void _remove_file(const char *directory, const char *name)
{
    char path[1024];
    snprintf(path, sizeof(path), "%s/%s", directory, name);
    PYCO_SCRIPT_UNUSED(remove(path));
}

static void a_directory_is_listed_by_extension_in_order(test::context_t *context)
{
    // test::list_files, which the corpora are read by (pyco-62's ruling at 10-3-2): only names ending in the extension,
    // so not README.md, a longer extension, a dot file or the directory sub.block; in byte order whatever the order
    // they were made in; an empty directory lists none; a missing one can't be listed.
    const char *directory = PYCO_SCRIPT_RUNNER_SCRATCH "/listing";
    const char *files[] = {"b.block", "a.block", "c.pyco", "README.md", "a.blockx", ".hidden.block", "Z.block"};
    for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(files); index++)
    {
        PYCO_SCRIPT_REQUIRE(context, _write_file(directory, files[index]));
    }
    test::file_names_t names = {};
    PYCO_SCRIPT_CHECK(context, test::list_files(context->allocator, directory, ".block", &names));
    const char blocks[] = "Z.block\0a.block\0b.block";
    PYCO_SCRIPT_CHECK_EQUAL(context, names.count, 3u);
    PYCO_SCRIPT_CHECK(context, names.size == sizeof(blocks) && memcmp(names.bytes, blocks, sizeof(blocks)) == 0);
    test::destroy(&names);
    PYCO_SCRIPT_CHECK(context, test::list_files(context->allocator, directory, ".pyco", &names));
    PYCO_SCRIPT_CHECK(context, names.count == 1 && strcmp(names.bytes, "c.pyco") == 0);
    test::destroy(&names);
    PYCO_SCRIPT_CHECK(context, test::list_files(context->allocator, PYCO_SCRIPT_RUNNER_SCRATCH "/listing_empty", ".block", &names));
    PYCO_SCRIPT_CHECK_EQUAL(context, names.count, 0u);
    test::destroy(&names);
    PYCO_SCRIPT_CHECK(context, !test::list_files(context->allocator, PYCO_SCRIPT_RUNNER_SCRATCH "/listing_missing", ".block", &names));
    PYCO_SCRIPT_CHECK_EQUAL(context, names.count, 0u);
    for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(files); index++)
    {
        _remove_file(directory, files[index]);
    }
}

// The lines of `path` equal to `line`, or -1 when it can't be read.
static int32_t _lines_alike(const char *path, const char *line)
{
    FILE *opened = fopen(path, "rb");
    if (!opened)
    {
        return -1;
    }
    int32_t found = 0;
    char read[4096];
    while (fgets(read, sizeof(read), opened))
    {
        found += strcmp(read, line) == 0 ? 1 : 0;
    }
    fclose(opened);
    return found;
}

// A child whose output this process reads: this binary again, or a shell's own words that open no file.
static FILE *_child_of(const char *command)
{
    return popen(command, "r");
}

static void a_child_adds_to_its_parents_record(test::context_t *context)
{
    // AQ98: the run's inputs record (test.h's open_input) is named in PYCO_SCRIPT_INPUTS for its children, so a child
    // that runs the binary again, as a reduction's replays do, adds its reads to the record and never truncates it, and
    // only the run that made it ends it with `complete`. The record's path is the binary's with `.inputs` after it.
    const char *record = getenv("PYCO_SCRIPT_INPUTS");
    size_t length = record ? strlen(record) : 0;
    PYCO_SCRIPT_REQUIRE(context, length > 7 && strcmp(record + length - 7, ".inputs") == 0 && length < 900);
    test::file_names_t names = {};
    PYCO_SCRIPT_REQUIRE(context, test::list_files(context->allocator, PYCO_SCRIPT_RUNNER_SCRATCH "/listing_empty", ".parent", &names));
    test::destroy(&names);
    char parents[1024];
    snprintf(parents, sizeof(parents), "listing\t%s\t.parent\n", PYCO_SCRIPT_RUNNER_SCRATCH "/listing_empty");
    char childs[1024];
    snprintf(childs, sizeof(childs), "listing\t%s\t.pyco\n", PYCO_SCRIPT_RUNNER_SCRATCH "/listing");
    int32_t before = _lines_alike(record, childs);
    PYCO_SCRIPT_REQUIRE(context, _lines_alike(record, parents) >= 1 && before >= 0);
    char command[1024];
    snprintf(command, sizeof(command), "'%.*s' a_directory_is_listed_by_extension_in_order 2>&1", static_cast<int>(length - 7), record);
    FILE *child = _child_of(command);
    PYCO_SCRIPT_REQUIRE(context, child != nullptr);
    char line[1024];
    char said[4096] = "";
    bool passed = false;
    while (test::read_line(child, line, sizeof(line)))
    {
        passed = passed || (strstr(line, ": 1 cases, ") != nullptr && strstr(line, " 0 failed") != nullptr);
        strncat(said, line, sizeof(said) - strlen(said) - 1);
    }
    int ended = pclose(child);
    if (ended != 0 || !passed)
    {
        // The child's own words: a child the system refused or ended says nothing of the record.
        printf("the child ended %d and said:\n%s", ended, said);
    }
    PYCO_SCRIPT_CHECK(context, ended == 0 && passed);
    PYCO_SCRIPT_CHECK(context, _lines_alike(record, parents) >= 1);
    PYCO_SCRIPT_CHECK_EQUAL(context, _lines_alike(record, childs), before + 1);
    PYCO_SCRIPT_CHECK_EQUAL(context, _lines_alike(record, "complete\n"), 0);
}

// How many signals `_count_signal` took.
static volatile sig_atomic_t _signals = 0;

static void _count_signal(int)
{
    _signals = _signals + 1;
}

static void a_childs_output_is_read_past_a_signal(test::context_t *context)
{
    // AQ550: a debugger's stop interrupts the wait for a child's line, and fgets gives that as the output's end, so
    // a_child_adds_to_its_parents_record failed now and then under lldb, its child's summary unread. The child here
    // signals its parent before each line, whose handler lets the wait end early; SIGURG, which lldb passes on without
    // a stop. A signal that comes while no line is waited for interrupts nothing, so each line gives it another chance.
    struct sigaction counted = {};
    struct sigaction before = {};
    counted.sa_handler = _count_signal;
    PYCO_SCRIPT_REQUIRE(context, sigaction(SIGURG, &counted, &before) == 0);
    _signals = 0;
    char command[256];
    snprintf(command, sizeof(command), "for at in 1 2 3 4 5 6; do sleep 0.02; kill -URG %d; sleep 0.02; echo line $at; done; printf last", static_cast<int>(getpid()));
    FILE *child = _child_of(command);
    PYCO_SCRIPT_REQUIRE(context, child != nullptr);
    char line[64];
    char said[256] = "";
    uint32_t lines = 0;
    while (test::read_line(child, line, sizeof(line)))
    {
        strncat(said, line, sizeof(said) - strlen(said) - 1);
        lines++;
    }
    PYCO_SCRIPT_CHECK_EQUAL(context, pclose(child), 0);
    // A sleep's time is slept whole, the signals in between waited past.
    snprintf(command, sizeof(command), "for at in 1 2 3 4 5; do sleep 0.02; kill -URG %d; done", static_cast<int>(getpid()));
    child = _child_of(command);
    PYCO_SCRIPT_REQUIRE(context, child != nullptr);
    uint64_t started = test::wall_nanoseconds();
    test::sleep_microseconds(300000);
    PYCO_SCRIPT_CHECK(context, test::wall_nanoseconds() - started >= 299000000);
    PYCO_SCRIPT_CHECK_EQUAL(context, pclose(child), 0);
    PYCO_SCRIPT_CHECK_EQUAL(context, sigaction(SIGURG, &before, nullptr), 0);
    PYCO_SCRIPT_CHECK_EQUAL(context, static_cast<const char *>(said), "line 1\nline 2\nline 3\nline 4\nline 5\nline 6\nlast");
    PYCO_SCRIPT_CHECK_EQUAL(context, lines, 7u);
    PYCO_SCRIPT_CHECK(context, _signals > 0);
    // A line longer than the room for it comes in parts, none of it lost.
    child = _child_of("printf 'abcdefgh\\nij\\n'");
    PYCO_SCRIPT_REQUIRE(context, child != nullptr);
    char part[5];
    const char *PARTS[] = {"abcd", "efgh", "\n", "ij\n"};
    for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(PARTS); index++)
    {
        PYCO_SCRIPT_CHECK(context, test::read_line(child, part, sizeof(part)));
        PYCO_SCRIPT_CHECK_EQUAL(context, static_cast<const char *>(part), PARTS[index]);
    }
    PYCO_SCRIPT_CHECK(context, !test::read_line(child, part, sizeof(part)));
    PYCO_SCRIPT_CHECK_EQUAL(context, pclose(child), 0);
}

// ---- the table ------------------------------------------------------------------------------------------------------

static const test::case_t CASES[] = {
    {"passing_cases_exit_zero", passing_cases_exit_zero},
    {"a_case_past_half_its_limit_is_said_nearing_it", a_case_past_half_its_limit_is_said_nearing_it},
    {"failing_check_names_case_file_and_line", failing_check_names_case_file_and_line},
    {"failure_at_a_named_place_is_reported_there", failure_at_a_named_place_is_reported_there},
    {"failing_check_lets_the_case_continue", failing_check_lets_the_case_continue},
    {"failing_require_stops_the_case", failing_require_stops_the_case},
    {"check_equal_prints_both_values", check_equal_prints_both_values},
    {"check_equal_writes_a_string_on_one_line", check_equal_writes_a_string_on_one_line},
    {"check_equal_takes_every_value_type", check_equal_takes_every_value_type},
    {"exact_filter_runs_one_case", exact_filter_runs_one_case},
    {"prefix_filter_runs_every_match", prefix_filter_runs_every_match},
    {"filter_matching_nothing_is_a_usage_error", filter_matching_nothing_is_a_usage_error},
    {"unknown_option_is_a_usage_error", unknown_option_is_a_usage_error},
    {"list_prints_names_and_runs_nothing", list_prints_names_and_runs_nothing},
    {"bad_tables_are_usage_errors", bad_tables_are_usage_errors},
    {"memory_misuse_fails_the_case", memory_misuse_fails_the_case},
    {"break_at_needs_a_number", break_at_needs_a_number},
    {"seed_and_iterations_reach_the_case", seed_and_iterations_reach_the_case},
    {"seed_and_iterations_need_numbers", seed_and_iterations_need_numbers},
    {"a_failure_repeats_from_its_printed_line", a_failure_repeats_from_its_printed_line},
    {"failing_case_prints_the_seed_it_used", failing_case_prints_the_seed_it_used},
    {"case_seconds_and_case_times_are_read", case_seconds_and_case_times_are_read},
    {"without_growth_leaves_out_long_input_cases", without_growth_leaves_out_long_input_cases},
    {"growth_fails_at_the_first_size_past_linear", growth_fails_at_the_first_size_past_linear},
    {"a_directory_is_listed_by_extension_in_order", a_directory_is_listed_by_extension_in_order},
    {"a_child_adds_to_its_parents_record", a_child_adds_to_its_parents_record},
    {"a_childs_output_is_read_past_a_signal", a_childs_output_is_read_past_a_signal},
    {"the_processors_clock_never_goes_back", the_processors_clock_never_goes_back},
};

// What `--deliberate-failure` runs: one check that fails, so the real process's exit code and report can be checked.
static void deliberate_failure(test::context_t *context)
{
    PYCO_SCRIPT_CHECK(context, false);
}

// What `--deliberate-hang` runs, under a limit of 1 s: a case that never ends, so the watchdog's report and the real
// process's exit code can be checked.
static void deliberate_hang(test::context_t *context)
{
    PYCO_SCRIPT_UNUSED(context);
    volatile uint64_t turns = 0;
    for (;;)
    {
        turns = turns + 1;
    }
}

// What `--deliberate-nested-hang` runs, under a limit of 30 s: a case nesting a run, its output captured and dropped,
// whose one case never ends under a limit of 1 s. The nested watchdog ends the process, and must say so on standard
// output, not only in the capture no one reads (AQ54).
static void _drop_line(void *user_data, const char *line)
{
    PYCO_SCRIPT_UNUSED(user_data);
    PYCO_SCRIPT_UNUSED(line);
}

static void deliberate_nested_hang(test::context_t *context)
{
    static const test::case_t nested[] = {{"nested_hang", deliberate_hang}};
    const char *limited[] = {"nested", "--case-seconds=1"};
    test::run_description_t description = {.output = {.write = _drop_line, .user_data = nullptr}};
    PYCO_SCRIPT_CHECK_EQUAL(context, test::run(nested, PYCO_SCRIPT_COUNT_OF(nested), 2, limited, description), 0); // never returns
}

// What `--deliberate-slow` runs, under a limit of 1 s: a case spinning 100 ms of its thread's processor time and
// asleep until 1.5 s of the clock have passed, which must pass. So the limit is held to its unit, seconds, from outside
// the run (AQ54: WD2, the limit read as milliseconds, ends it at once), and to what it counts, the processor's time: a
// loaded machine keeps a case waiting as the sleep does. A tenth of the limit's work, and under half of what it may
// wait, so a loaded machine still runs it inside.
static void deliberate_slow(test::context_t *context)
{
    uint64_t began = test::wall_nanoseconds();
    test::thread_clock_t clock = test::this_thread_clock();
    uint64_t started = test::thread_nanoseconds(clock);
    while (test::thread_nanoseconds(clock) - started < 100000000)
    {
    }
    test::release_thread_clock(clock);
    while (test::wall_nanoseconds() - began < 1500000000)
    {
        test::sleep_microseconds(50000);
    }
    PYCO_SCRIPT_CHECK(context, true);
}

// What `--deliberate-wait` runs, under a limit of 1 s: a case that waits and never works, as one on a lock no one
// gives back does, so the wall clock's bound must end it, 4 s in.
static void deliberate_wait(test::context_t *context)
{
    PYCO_SCRIPT_UNUSED(context);
    for (;;)
    {
        test::sleep_microseconds(50000);
    }
}

// What `--deliberate-hoard` runs, under a limit of 1 MB: a case allocating 64 KB blocks until one is refused, as a
// runaway does, which must end there and fail with its budget's line (AQ101), with no leak, since it frees them all.
static void deliberate_hoard(test::context_t *context)
{
    constexpr uint32_t BLOCKS = 1024; // 64 MB, far past the limit
    constexpr size_t BLOCK_BYTES = 64u << 10;
    void *blocks[BLOCKS] = {};
    uint32_t count = 0;
    while (count < BLOCKS && (blocks[count] = core::allocate(context->allocator, BLOCK_BYTES, 16)) != nullptr)
    {
        count++;
    }
    for (uint32_t index = 0; index < count; index++)
    {
        core::free(context->allocator, blocks[index], BLOCK_BYTES, 16);
    }
    PYCO_SCRIPT_CHECK(context, count < BLOCKS);
}

// What `--deliberate-seed` runs: a case that asks for the run's seed, so the runner prints the fresh seed it drew and
// processes started at once can be held to drawing their own (AQ48).
static void deliberate_seed(test::context_t *context)
{
    PYCO_SCRIPT_CHECK(context, test::seed(context) == test::seed(context));
}

int main(int argument_count, char **arguments)
{
    if (argument_count == 2 && strcmp(arguments[1], "--deliberate-failure") == 0)
    {
        static const test::case_t deliberate[] = {{"deliberate_failure", deliberate_failure}};
        return test::run(deliberate, PYCO_SCRIPT_COUNT_OF(deliberate), 1, arguments);
    }
    if (argument_count == 2 && strcmp(arguments[1], "--deliberate-seed") == 0)
    {
        static const test::case_t deliberate[] = {{"deliberate_seed", deliberate_seed}};
        return test::run(deliberate, PYCO_SCRIPT_COUNT_OF(deliberate), 1, arguments);
    }
    if (argument_count == 2 && strcmp(arguments[1], "--deliberate-hang") == 0)
    {
        static const test::case_t deliberate[] = {{"deliberate_hang", deliberate_hang}};
        const char *limited[] = {arguments[0], "--case-seconds=1"};
        return test::run(deliberate, PYCO_SCRIPT_COUNT_OF(deliberate), 2, limited);
    }
    if (argument_count == 2 && strcmp(arguments[1], "--deliberate-hoard") == 0)
    {
        static const test::case_t deliberate[] = {{"deliberate_hoard", deliberate_hoard}};
        const char *limited[] = {arguments[0], "--case-bytes=1048576"};
        return test::run(deliberate, PYCO_SCRIPT_COUNT_OF(deliberate), 2, limited);
    }
    if (argument_count == 2 && strcmp(arguments[1], "--deliberate-nested-hang") == 0)
    {
        static const test::case_t deliberate[] = {{"deliberate_nested_hang", deliberate_nested_hang}};
        const char *limited[] = {arguments[0], "--case-seconds=30"};
        return test::run(deliberate, PYCO_SCRIPT_COUNT_OF(deliberate), 2, limited);
    }
    if (argument_count == 2 && strcmp(arguments[1], "--deliberate-slow") == 0)
    {
        static const test::case_t deliberate[] = {{"deliberate_slow", deliberate_slow}};
        const char *limited[] = {arguments[0], "--case-seconds=1"};
        return test::run(deliberate, PYCO_SCRIPT_COUNT_OF(deliberate), 2, limited);
    }
    if (argument_count == 2 && strcmp(arguments[1], "--deliberate-wait") == 0)
    {
        static const test::case_t deliberate[] = {{"deliberate_wait", deliberate_wait}};
        const char *limited[] = {arguments[0], "--case-seconds=1"};
        return test::run(deliberate, PYCO_SCRIPT_COUNT_OF(deliberate), 2, limited);
    }
    return test::run(CASES, PYCO_SCRIPT_COUNT_OF(CASES), argument_count, arguments);
}
