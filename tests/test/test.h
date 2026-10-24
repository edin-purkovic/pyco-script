#pragma once
// test/test.h - the test runner every suite is built on: a suite's table of cases, the checks a case makes, and the
// run its main hands the command line to.
//
// A suite is tests/<suite>/run_tests.cpp. It writes its cases as functions, lists them in one table, and ends with
//
//     static const pyco::test::case_t CASES[] = {
//         {"count_of_counts_elements", test_count_of_counts_elements},
//     };
//
//     int main(int argument_count, char **arguments)
//     {
//         return pyco::test::run(CASES, PYCO_COUNT_OF(CASES), argument_count, arguments);
//     }
//
// The table is written by hand: no static constructors register cases behind the reader's back. On the command line,
// each argument is a case name, or a prefix ending in `*` (quote it in the shell); with none, every case runs.
// `--list` prints the names. The exit code is 0 when every case passed, 1 when one failed, and 2 for a usage error,
// a filter that matches no case included, so a misspelt name never passes.
//
// Every case runs under a tracking allocator of its own, `context->allocator`, and a case passes only if, when it
// returns, it has freed everything it allocated from it and misused nothing: each leak and each misuse (a double or
// foreign free, a wrong size or alignment, a write past a block's end) is a FAIL line of its own. A leak's line names
// the allocation's number; rerunning that one case with `--break-at=N` traps at allocation N, so a debugger shows
// what made it (docs/claude/verification.md).
//
// A randomized case draws from `random_t`, seeded with `seed(context)`: the run's seed, `--seed=N` or else a fresh one
// from the clock. When such a case fails, the runner prints the seed with it, and `--seed=N` repeats the run exactly.
// `iterations(context, default_count)` is how long it runs: `--iterations=N` when given, else its default.
//
// Checks take the case's context first, like every function of a module takes its context:
//
//     PYCO_CHECK(context, count > 0);              records a failure and goes on
//     PYCO_REQUIRE(context, buffer != nullptr);    records a failure and returns from the case
//     PYCO_CHECK_EQUAL(context, count, 3);         records a failure and prints both values
//
// A failure whose text the case builds, or whose place is a line of some other file the case checks, is reported with
// `test::fail_at(context, file, line, message)`: `__FILE__` and `__LINE__`, or the place in that file.
//
// PYCO_REQUIRE returns from the function it is written in, so it belongs in the case function itself. PYCO_CHECK_EQUAL
// compares integers of any type, floats (with ==, so NaN is never equal to itself: check NaN with PYCO_CHECK), bools
// and strings (by content). The expected value takes the actual value's type.

#include <pyco/pyco.h>

namespace pyco
{
    namespace test
    {
        // Where the runner writes its report: one line per call, without the line ending.
        using write_function_t = void (*)(void *user_data, const char *line);

        struct output_t
        {
            write_function_t write; // 0 = standard output
            void *user_data;
        };

        // What a case receives: the allocator it allocates from, checked when the case ends, and the runner's record of
        // the case.
        struct context_t
        {
            const allocator_t *allocator;
            const char *_case_name;
            uint32_t _check_count;
            uint32_t _failure_count;
            output_t _output;
            uint64_t _seed;
            uint32_t _iterations; // 0 = the case's default
            bool _seed_used;
        };

        // The run's seed, for a case's random_t. A case that asks for it has the seed printed with its failures.
        uint64_t seed(context_t *context);
        // How many iterations a randomized case runs: `--iterations=N`, or `default_count`.
        uint32_t iterations(const context_t *context, uint32_t default_count);
        // A failure at `line` of `file`, with `message` in the place of a check's expression: one failed check, reported
        // as a failing check is. A case gives its own `__FILE__` and `__LINE__` for a message it builds, or the place in
        // a file it checks, as the spec suite does for the examples of docs/language.
        void fail_at(context_t *context, const char *file, int32_t line, const char *message);

        // splitmix64: a small generator that is the same everywhere, so a seed names one sequence on every machine.
        struct random_t
        {
            uint64_t state;
        };

        uint64_t next(random_t *random);
        uint32_t below(random_t *random, uint32_t bound); // in [0, bound), bound at least 1

        using case_function_t = void (*)(context_t *context);

        struct case_t
        {
            const char *name; // snake_case, unique in its table
            case_function_t run;
        };

        struct run_description_t
        {
            output_t output; // .write = 0: standard output
        };

        // Runs the cases `arguments` select and returns the process's exit code (0, 1 or 2, as above). `arguments[0]`
        // is the program, as in main; its file name begins the summary line and every usage error, and each failure is
        // a line of its own beginning with FAIL.
        int32_t run(const case_t *cases, uint32_t case_count, int32_t argument_count, const char *const *arguments, const run_description_t &description = {});

        // ---- what the macros call ---------------------------------------------------------------------------------

        bool _check(context_t *context, bool passed, const char *file, int32_t line, const char *expression);
        void _report_unequal(context_t *context, const char *file, int32_t line, const char *actual_text, const char *expected_text, const char *actual_value, const char *expected_value);

        constexpr uint32_t _VALUE_TEXT_SIZE = 128;

        // Equality and text, by kind of value. Strings compare by content, and two null strings are equal.
        bool _equal(const char *actual, const char *expected);
        bool _equal(char *actual, char *expected);
        template <typename T>
        bool _equal(T actual, T expected)
        {
            return actual == expected;
        }

        void _format(char *text, uint32_t size, bool value);
        void _format(char *text, uint32_t size, float32_t value);
        void _format(char *text, uint32_t size, float64_t value);
        void _format(char *text, uint32_t size, const char *value);
        void _format(char *text, uint32_t size, char *value);
        void _format_signed(char *text, uint32_t size, int64_t value);
        void _format_unsigned(char *text, uint32_t size, uint64_t value);

        // Every integer type, whatever the platform calls it: int64_t is `long long` on one and `long` on another,
        // and size_t is a third type on macOS. Overloads named after the fixed-width types would miss some of these
        // and make others ambiguous, so the integer case is one template that asks the type whether it is signed.
        template <typename T>
        void _format(char *text, uint32_t size, T value)
        {
            static_assert(static_cast<T>(1) / static_cast<T>(2) == static_cast<T>(0), "PYCO_CHECK_EQUAL compares integers, floats, bools and strings");
            if constexpr (static_cast<T>(-1) < static_cast<T>(1))
            {
                _format_signed(text, size, static_cast<int64_t>(value));
            }
            else
            {
                _format_unsigned(text, size, static_cast<uint64_t>(value));
            }
        }

        // The expected value's parameter is not deduced, so it converts to the actual value's type: comparing a
        // uint32_t with the literal 3 is one comparison of two uint32_t values, never an ambiguous overload.
        template <typename T>
        struct _same
        {
            using type = T;
        };

        template <typename T>
        bool _check_equal(context_t *context, const char *file, int32_t line, const char *actual_text, const char *expected_text, T actual, typename _same<T>::type expected)
        {
            if (_equal(actual, expected))
            {
                return _check(context, true, file, line, actual_text);
            }
            char actual_value[_VALUE_TEXT_SIZE];
            char expected_value[_VALUE_TEXT_SIZE];
            _format(actual_value, _VALUE_TEXT_SIZE, actual);
            _format(expected_value, _VALUE_TEXT_SIZE, expected);
            _report_unequal(context, file, line, actual_text, expected_text, actual_value, expected_value);
            return false;
        }
    } // namespace test
} // namespace pyco

#define PYCO_CHECK(context, expression) static_cast<void>(::pyco::test::_check((context), (expression), __FILE__, __LINE__, #expression))

#define PYCO_REQUIRE(context, expression)                                                    \
    do                                                                                       \
    {                                                                                        \
        if (!::pyco::test::_check((context), (expression), __FILE__, __LINE__, #expression)) \
        {                                                                                    \
            return;                                                                          \
        }                                                                                    \
    } while (0)

#define PYCO_CHECK_EQUAL(context, actual, expected) static_cast<void>(::pyco::test::_check_equal((context), __FILE__, __LINE__, #actual, #expected, (actual), (expected)))
