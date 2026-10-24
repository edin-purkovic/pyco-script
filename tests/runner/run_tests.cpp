// runner/run_tests.cpp - pyco-runner-tests: the test runner (tests/test/) tested on tables of its own. Each case runs
// a small table through pyco::test::run with an output that captures the report, then checks the exit code and the
// lines. `pyco-runner-tests --deliberate-failure` runs one failing case for real, which a ctest entry checks end to
// end (tests/CMakeLists.txt).

#include "test/test.h"

#include <pyco/src/internal.h>

#include <stdio.h>
#include <string.h>

using namespace pyco;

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
    PYCO_CHECK(context, true);
    PYCO_CHECK_EQUAL(context, 2 + 2, 4);
}

// The line of the failing check in the next function, which the report must name.
constexpr int32_t _FAILING_CHECK_LINE = __LINE__ + 3;
static void _nested_fail_then_continue(test::context_t *context)
{
    PYCO_CHECK(context, false);
    PYCO_CHECK(context, true);
}

// A failure reported at a place the case names, not at its own line.
static void _nested_fail_at(test::context_t *context)
{
    test::fail_at(context, "docs/language/04-statements.md", 212, "main.pyco 3:5-3:9: tagged error E0411, which is not reported");
    PYCO_CHECK(context, true);
}

static void _nested_require_stops(test::context_t *context)
{
    PYCO_REQUIRE(context, false);
    PYCO_CHECK(context, true); // never reached
}

static void _nested_unequal(test::context_t *context)
{
    int32_t count = 7;
    const char *name = "alpha";
    float32_t ratio = 0.5f;
    PYCO_CHECK_EQUAL(context, count, 9);
    PYCO_CHECK_EQUAL(context, name, "beta");
    PYCO_CHECK_EQUAL(context, ratio, 0.25f);
}

static void _nested_unequal_text(test::context_t *context)
{
    const char *text = "alpha\nbeta\t\"quoted\"\\\x01";
    PYCO_CHECK_EQUAL(context, text, "plain");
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
    PYCO_CHECK(context, block != nullptr);
    core::free(context->allocator, block, 24);
}

static void _nested_leak(test::context_t *context)
{
    void *kept = core::allocate(context->allocator, 24);
    PYCO_CHECK(context, kept != nullptr);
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
    block[16] = 0;
    core::free(context->allocator, block, 16);
}

static void _nested_overrun_kept(test::context_t *context)
{
    uint8_t *block = static_cast<uint8_t *>(core::allocate(context->allocator, 16));
    block[17] = 0;
}

// ---- the cases ------------------------------------------------------------------------------------------------------

static void passing_cases_exit_zero(test::context_t *context)
{
    static const test::case_t nested[] = {{"first", _nested_pass}, {"second", _nested_pass}};
    _capture_t capture = {};
    PYCO_CHECK_EQUAL(context, _run_nested(nested, PYCO_COUNT_OF(nested), &capture), 0);
    PYCO_CHECK(context, _contains(capture, "nested: 2 cases, 4 checks, 0 failed\n"));
    PYCO_CHECK(context, !_contains(capture, "FAIL"));
}

static void failing_check_names_case_file_and_line(test::context_t *context)
{
    static const test::case_t nested[] = {{"fail_then_continue", _nested_fail_then_continue}};
    _capture_t capture = {};
    PYCO_CHECK_EQUAL(context, _run_nested(nested, PYCO_COUNT_OF(nested), &capture), 1);
    char expected[512];
    snprintf(expected, sizeof(expected), "FAIL fail_then_continue %s:%d: false\n", __FILE__, static_cast<int>(_FAILING_CHECK_LINE));
    PYCO_CHECK(context, _contains(capture, expected));
}

static void failure_at_a_named_place_is_reported_there(test::context_t *context)
{
    // test::fail_at: the line a failing check's is, with the case's file and line and its message, and one failed
    // check among the case's others.
    static const test::case_t nested[] = {{"fail_at", _nested_fail_at}};
    _capture_t capture = {};
    PYCO_CHECK_EQUAL(context, _run_nested(nested, PYCO_COUNT_OF(nested), &capture), 1);
    PYCO_CHECK(context, _contains(capture, "FAIL fail_at docs/language/04-statements.md:212: main.pyco 3:5-3:9: tagged error E0411, which is not reported\n"));
    PYCO_CHECK(context, _contains(capture, "nested: 1 cases, 2 checks, 1 failed\n"));
}

static void failing_check_lets_the_case_continue(test::context_t *context)
{
    static const test::case_t nested[] = {{"fail_then_continue", _nested_fail_then_continue}};
    _capture_t capture = {};
    _run_nested(nested, PYCO_COUNT_OF(nested), &capture);
    PYCO_CHECK(context, _contains(capture, "nested: 1 cases, 2 checks, 1 failed\n"));
}

static void failing_require_stops_the_case(test::context_t *context)
{
    static const test::case_t nested[] = {{"require_stops", _nested_require_stops}};
    _capture_t capture = {};
    PYCO_CHECK_EQUAL(context, _run_nested(nested, PYCO_COUNT_OF(nested), &capture), 1);
    PYCO_CHECK(context, _contains(capture, "FAIL require_stops "));
    PYCO_CHECK(context, _contains(capture, "nested: 1 cases, 1 checks, 1 failed\n"));
}

static void check_equal_prints_both_values(test::context_t *context)
{
    static const test::case_t nested[] = {{"unequal", _nested_unequal}};
    _capture_t capture = {};
    PYCO_CHECK_EQUAL(context, _run_nested(nested, PYCO_COUNT_OF(nested), &capture), 1);
    PYCO_CHECK(context, _contains(capture, ": count == 9: 7 is not 9\n"));
    PYCO_CHECK(context, _contains(capture, ": name == \"beta\": \"alpha\" is not \"beta\"\n"));
    PYCO_CHECK(context, _contains(capture, ": ratio == 0.25f: 0.5 is not 0.25\n"));
    PYCO_CHECK(context, _contains(capture, "nested: 1 cases, 3 checks, 1 failed\n")); // three failures, one failed case
}

// A string with control characters in it is written escaped, as the specification writes expectations, so the failure
// stays one line of the report.
static void check_equal_writes_a_string_on_one_line(test::context_t *context)
{
    static const test::case_t nested[] = {{"unequal_text", _nested_unequal_text}};
    _capture_t capture = {};
    PYCO_CHECK_EQUAL(context, _run_nested(nested, PYCO_COUNT_OF(nested), &capture), 1);
    PYCO_CHECK(context, _contains(capture, ": text == \"plain\": \"alpha\\nbeta\\t\\\"quoted\\\"\\\\\\x01\" is not \"plain\"\n"));
    PYCO_CHECK_EQUAL(context, _line_count(capture), 2); // the FAIL line and the summary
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
    PYCO_CHECK_EQUAL(context, small_signed, -8);
    PYCO_CHECK_EQUAL(context, short_signed, -16);
    PYCO_CHECK_EQUAL(context, signed_value, -32);
    PYCO_CHECK_EQUAL(context, long_signed, -64);
    PYCO_CHECK_EQUAL(context, small_unsigned, 8);
    PYCO_CHECK_EQUAL(context, short_unsigned, 16);
    PYCO_CHECK_EQUAL(context, unsigned_value, 32);
    PYCO_CHECK_EQUAL(context, long_unsigned, 64);
    PYCO_CHECK_EQUAL(context, size, 3);
    PYCO_CHECK_EQUAL(context, address, 0x10);
    PYCO_CHECK_EQUAL(context, letter, 'a');
    PYCO_CHECK_EQUAL(context, flag, true);
    PYCO_CHECK_EQUAL(context, single, 0.5f);
    PYCO_CHECK_EQUAL(context, precise, 0.25);
    PYCO_CHECK_EQUAL(context, text, "pyco");
    PYCO_CHECK_EQUAL(context, mutable_text, buffer);
    PYCO_CHECK_EQUAL(context, text, mutable_text); // by content: the two pointers differ
    PYCO_CHECK_EQUAL(context, nothing, nullptr);
}

static void exact_filter_runs_one_case(test::context_t *context)
{
    static const test::case_t nested[] = {{"alpha", _nested_pass}, {"alpha_beta", _nested_fail_then_continue}};
    _capture_t capture = {};
    PYCO_CHECK_EQUAL(context, _run_nested(nested, PYCO_COUNT_OF(nested), &capture, "alpha"), 0);
    PYCO_CHECK(context, _contains(capture, "nested: 1 cases, 2 checks, 0 failed\n")); // alpha_beta, which alpha prefixes, did not run
}

static void prefix_filter_runs_every_match(test::context_t *context)
{
    static const test::case_t nested[] = {{"alpha", _nested_pass}, {"alpha_beta", _nested_pass}, {"gamma", _nested_fail_then_continue}};
    _capture_t capture = {};
    PYCO_CHECK_EQUAL(context, _run_nested(nested, PYCO_COUNT_OF(nested), &capture, "alpha*"), 0);
    PYCO_CHECK(context, _contains(capture, "nested: 2 cases, 4 checks, 0 failed\n"));
    _capture_t both = {};
    PYCO_CHECK_EQUAL(context, _run_nested(nested, PYCO_COUNT_OF(nested), &both, "alpha_beta", "gamma"), 1);
    PYCO_CHECK(context, _contains(both, "nested: 2 cases, 4 checks, 1 failed\n"));
}

static void filter_matching_nothing_is_a_usage_error(test::context_t *context)
{
    static const test::case_t nested[] = {{"alpha", _nested_pass}};
    _capture_t exact = {};
    PYCO_CHECK_EQUAL(context, _run_nested(nested, PYCO_COUNT_OF(nested), &exact, "alpah"), 2);
    PYCO_CHECK(context, _contains(exact, "nested: no case matches \"alpah\"\n"));
    PYCO_CHECK(context, !_contains(exact, "cases,")); // nothing ran
    _capture_t prefix = {};
    PYCO_CHECK_EQUAL(context, _run_nested(nested, PYCO_COUNT_OF(nested), &prefix, "beta*"), 2);
    _capture_t one_bad = {};
    PYCO_CHECK_EQUAL(context, _run_nested(nested, PYCO_COUNT_OF(nested), &one_bad, "alpha", "missing"), 2); // one good filter does not excuse a bad one
}

static void unknown_option_is_a_usage_error(test::context_t *context)
{
    static const test::case_t nested[] = {{"alpha", _nested_pass}};
    _capture_t capture = {};
    PYCO_CHECK_EQUAL(context, _run_nested(nested, PYCO_COUNT_OF(nested), &capture, "--verbose"), 2);
    PYCO_CHECK(context, _contains(capture, "nested: unknown option --verbose"));
}

static void list_prints_names_and_runs_nothing(test::context_t *context)
{
    static const test::case_t nested[] = {{"alpha", _nested_fail_then_continue}, {"beta", _nested_fail_then_continue}};
    _capture_t capture = {};
    PYCO_CHECK_EQUAL(context, _run_nested(nested, PYCO_COUNT_OF(nested), &capture, "--list"), 0);
    PYCO_CHECK_EQUAL(context, static_cast<const char *>(capture.text), "alpha\nbeta\n"); // no FAIL line: the failing cases did not run
    _capture_t filtered = {};
    PYCO_CHECK_EQUAL(context, _run_nested(nested, PYCO_COUNT_OF(nested), &filtered, "--list", "b*"), 0);
    PYCO_CHECK_EQUAL(context, static_cast<const char *>(filtered.text), "beta\n");
}

static void bad_tables_are_usage_errors(test::context_t *context)
{
    static const test::case_t duplicated[] = {{"alpha", _nested_pass}, {"alpha", _nested_pass}};
    static const test::case_t upper_case[] = {{"Alpha", _nested_pass}};
    static const test::case_t leading_digit[] = {{"1_alpha", _nested_pass}};
    static const test::case_t empty_name[] = {{"", _nested_pass}};
    static const test::case_t no_function[] = {{"alpha", nullptr}};
    _capture_t capture = {};
    PYCO_CHECK_EQUAL(context, _run_nested(duplicated, PYCO_COUNT_OF(duplicated), &capture), 2);
    PYCO_CHECK(context, _contains(capture, "nested: the case name \"alpha\" is in the table twice\n"));
    PYCO_CHECK(context, !_contains(capture, "cases,")); // a bad table runs nothing
    PYCO_CHECK_EQUAL(context, _run_nested(upper_case, PYCO_COUNT_OF(upper_case), &capture), 2);
    PYCO_CHECK_EQUAL(context, _run_nested(leading_digit, PYCO_COUNT_OF(leading_digit), &capture), 2);
    PYCO_CHECK_EQUAL(context, _run_nested(empty_name, PYCO_COUNT_OF(empty_name), &capture), 2);
    PYCO_CHECK_EQUAL(context, _run_nested(no_function, PYCO_COUNT_OF(no_function), &capture), 2);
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
    PYCO_CHECK_EQUAL(context, _run_nested(nested, PYCO_COUNT_OF(nested), &capture), 1);
    PYCO_CHECK(context, !_contains(capture, "FAIL clean "));
    PYCO_CHECK(context, _contains(capture, "FAIL leak leak: allocation #1, 24 bytes\n"));
    PYCO_CHECK(context, _contains(capture, "FAIL double_free memory: free of a pointer that is not allocated here (freed twice, or never allocated)\n"));
    PYCO_CHECK(context, _contains(capture, "FAIL foreign_free memory: free of a pointer that is not allocated here"));
    PYCO_CHECK(context, _contains(capture, "FAIL wrong_size memory: allocation #1 (16 bytes) freed or reallocated with size 8\n"));
    PYCO_CHECK(context, _contains(capture, "FAIL wrong_alignment memory: allocation #1 (16 bytes, alignment 16) freed or reallocated with alignment 32\n"));
    PYCO_CHECK(context, _contains(capture, "FAIL overrun memory: allocation #1 (16 bytes) written past its end\n"));
    PYCO_CHECK(context, _contains(capture, "FAIL overrun_kept memory: allocation #1 (16 bytes) written past its end\n"));
    PYCO_CHECK(context, _contains(capture, "FAIL overrun_kept leak: allocation #1, 16 bytes\n"));
    PYCO_CHECK(context, _contains(capture, "nested: 8 cases, "));
    PYCO_CHECK(context, _contains(capture, ", 7 failed\n"));
}

static void break_at_needs_a_number(test::context_t *context)
{
    static const test::case_t nested[] = {{"alpha", _nested_pass}};
    _capture_t capture = {};
    PYCO_CHECK_EQUAL(context, _run_nested(nested, PYCO_COUNT_OF(nested), &capture, "--break-at=0"), 2);
    PYCO_CHECK_EQUAL(context, _run_nested(nested, PYCO_COUNT_OF(nested), &capture, "--break-at=x"), 2);
    PYCO_CHECK_EQUAL(context, _run_nested(nested, PYCO_COUNT_OF(nested), &capture, "--break-at=99999"), 0); // no allocation reaches it
}

static void _nested_seed_and_iterations(test::context_t *context)
{
    PYCO_CHECK_EQUAL(context, test::seed(context), 5u);
    PYCO_CHECK_EQUAL(context, test::iterations(context, 100), 3u);
}

static void _nested_default_iterations(test::context_t *context)
{
    PYCO_CHECK_EQUAL(context, test::iterations(context, 100), 100u);
}

static void _nested_seeded_failure(test::context_t *context)
{
    test::random_t random = {.state = test::seed(context)};
    PYCO_CHECK(context, test::next(&random) == 0); // fails for every seed but a vanishing few
}

static void _nested_unseeded_failure(test::context_t *context)
{
    PYCO_CHECK(context, false);
}

static void seed_and_iterations_reach_the_case(test::context_t *context)
{
    static const test::case_t given[] = {{"given", _nested_seed_and_iterations}};
    static const test::case_t defaulted[] = {{"defaulted", _nested_default_iterations}};
    _capture_t capture = {};
    PYCO_CHECK_EQUAL(context, _run_nested(given, PYCO_COUNT_OF(given), &capture, "--seed=5", "--iterations=3"), 0);
    PYCO_CHECK_EQUAL(context, _run_nested(defaulted, PYCO_COUNT_OF(defaulted), &capture), 0);
}

static void seed_and_iterations_need_numbers(test::context_t *context)
{
    static const test::case_t nested[] = {{"alpha", _nested_pass}};
    _capture_t capture = {};
    PYCO_CHECK_EQUAL(context, _run_nested(nested, PYCO_COUNT_OF(nested), &capture, "--seed=x"), 2);
    PYCO_CHECK_EQUAL(context, _run_nested(nested, PYCO_COUNT_OF(nested), &capture, "--seed="), 2);
    PYCO_CHECK_EQUAL(context, _run_nested(nested, PYCO_COUNT_OF(nested), &capture, "--iterations=0"), 2);
    PYCO_CHECK_EQUAL(context, _run_nested(nested, PYCO_COUNT_OF(nested), &capture, "--iterations=4294967296"), 2);
    PYCO_CHECK_EQUAL(context, _run_nested(nested, PYCO_COUNT_OF(nested), &capture, "--seed=0"), 0);
}

static void failing_case_prints_the_seed_it_used(test::context_t *context)
{
    static const test::case_t nested[] = {{"seeded", _nested_seeded_failure}, {"unseeded", _nested_unseeded_failure}};
    _capture_t capture = {};
    PYCO_CHECK_EQUAL(context, _run_nested(nested, PYCO_COUNT_OF(nested), &capture, "--seed=77"), 1);
    PYCO_CHECK(context, _contains(capture, "nested: case seeded used seed 77; --seed=77 repeats it\n"));
    PYCO_CHECK(context, !_contains(capture, "case unseeded used seed"));
}

// ---- the table ------------------------------------------------------------------------------------------------------

static const test::case_t CASES[] = {
    {"passing_cases_exit_zero", passing_cases_exit_zero},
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
    {"failing_case_prints_the_seed_it_used", failing_case_prints_the_seed_it_used},
};

// What `--deliberate-failure` runs: one check that fails, so the real process's exit code and report can be checked.
static void deliberate_failure(test::context_t *context)
{
    PYCO_CHECK(context, false);
}

int main(int argument_count, char **arguments)
{
    if (argument_count == 2 && strcmp(arguments[1], "--deliberate-failure") == 0)
    {
        static const test::case_t deliberate[] = {{"deliberate_failure", deliberate_failure}};
        return test::run(deliberate, PYCO_COUNT_OF(deliberate), 1, arguments);
    }
    return test::run(CASES, PYCO_COUNT_OF(CASES), argument_count, arguments);
}
