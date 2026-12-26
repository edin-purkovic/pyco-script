#pragma once
// test/test.h - the test runner every suite is built on: a suite's table of cases, the checks a case makes, and the
// run its main hands the command line to.
//
// A suite is tests/<suite>/run_tests.cpp. It writes its cases as functions, lists them in one table, and ends with
//
//     static const pyco_script::test::case_t CASES[] = {
//         {"count_of_counts_elements", test_count_of_counts_elements},
//     };
//
//     int main(int argument_count, char **arguments)
//     {
//         return pyco_script::test::run(CASES, PYCO_SCRIPT_COUNT_OF(CASES), argument_count, arguments);
//     }
//
// The table is written by hand: no static constructors register cases behind the reader's back. On the command line,
// each argument is a case name, or a prefix ending in `*` (quote it in the shell); with none, every case runs.
// `--list` prints the names. `--without-growth` leaves out the long-input cases, marked `growth` in the table, which a
// reversion table's first pass skips (CLAUDE.md, "Test time goes only where it can tell something"). The exit code is
// 0 when every case passed, 1 when one failed, and 2 for a usage error, a filter that matches no case included, so a
// misspelt name never passes.
//
// Each case has `--case-seconds=N` of the processor's time, CASE_SECONDS unless given, and 0 is no limit; a case that
// waits and does not work has four times as long of the wall clock. A case past it can't be stopped inside its own
// process, so a watchdog thread writes `FAIL <case>: past its N s limit` and ends the process at once with exit code 1,
// the cases after it not run. It never calls abort(), which writes a crash report outside a debugger. `--case-times`
// prints each case's wall-clock time after it, the most it held at once of its allocator, and the processor time it
// took, which the limits are chosen from.
//
// Each case may hold `--case-bytes=N` of its allocator at once, CASE_BYTES unless given, and 0 is no limit. An
// allocation past it returns 0, as one the system refused, so a runaway ends at its case's budget and never takes the
// machine's memory (AQ101: a codegen loop reached 11 GB), and the case fails with `FAIL <case>: past its N bytes`.
//
// A long-input case times its phases at growing sizes with `grows_linearly`, which times each whole run beside them,
// and its row is `{"renames_scale_linearly", renames_scale_linearly, true}`.
//
// Every case runs under a tracking allocator of its own, `context->allocator`, and a case passes only if, when it
// returns, it has freed everything it allocated from it and misused nothing: each leak and each misuse (a double or
// foreign free, a wrong size or alignment, a write past a block's end) is a FAIL line of its own. A leak's line names
// the allocation's number; rerunning that one case with `--break-at=N` traps at allocation N, so a debugger shows
// what made it (docs/claude/verification.md).
//
// A randomized case draws from `random_t`, seeded with `seed(context)`: the run's seed, `--seed=N` or else a fresh one
// from the system's entropy. When such a case fails, the runner prints the seed with it, and `--seed=N` repeats the run
// exactly. `iterations(context, default_count)` is how long it runs: `--iterations=N` when given, else its default. A
// fuzz that prints the index of a failing input takes `--input=K` (`input(context)`) to run that input alone, after
// drawing the ones before it, so `--seed=N --input=K` repeats one failure without the run around it. `--input=K` caps
// the count at K + 1, whatever `--iterations` or the default: the inputs before K are drawn, K is run, and nothing
// after it, so the line repeats a failure past the default count as printed (AQ53). A case that counts something else
// by `iterations` gets K + 1 as well; `--input` is given with the fuzz's case name.
//
// Checks take the case's context first, like every function of a module takes its context:
//
//     PYCO_SCRIPT_CHECK(context, count > 0);              records a failure and goes on
//     PYCO_SCRIPT_REQUIRE(context, buffer != nullptr);    records a failure and returns from the case
//     PYCO_SCRIPT_CHECK_EQUAL(context, count, 3);         records a failure and prints both values
//
// A failure whose text the case builds, or whose place is a line of some other file the case checks, is reported with
// `test::fail_at(context, file, line, message)`: `__FILE__` and `__LINE__`, or the place in that file.
//
// PYCO_SCRIPT_REQUIRE returns from the function it is written in, so it belongs in the case function itself.
// PYCO_SCRIPT_CHECK_EQUAL compares integers of any type, floats (with ==, so NaN is never equal to itself: check NaN
// with PYCO_SCRIPT_CHECK), bools and strings (by content). The expected value takes the actual value's type.

#include <pyco-script/pyco_script.h>

#include <stdio.h>

namespace pyco_script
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
            uint32_t _input;      // --input=K, or NO_INPUT
            bool _seed_used;
            const char *_program; // the suite's file name, which begins its lines
        };

        // The run's seed, for a case's random_t. A case that asks for it has the seed printed when it first asks, and
        // again with its failures.
        uint64_t seed(context_t *context);
        // How many iterations a randomized case runs: K + 1 under `--input=K`, else `--iterations=N`, or
        // `default_count`.
        uint32_t iterations(const context_t *context, uint32_t default_count);
        // The one input a fuzz runs, `--input=K`, or NO_INPUT for every one.
        constexpr uint32_t NO_INPUT = UINT32_MAX;
        uint32_t input(const context_t *context);
        // A failure at `line` of `file`, with `message` in the place of a check's expression: one failed check,
        // reported as a failing check is. A case gives its own `__FILE__` and `__LINE__` for a message it builds, or
        // the place in a file it checks, as the spec suite does for the examples of docs/language.
        void fail_at(context_t *context, const char *file, int32_t line, const char *message);

        // splitmix64: a small generator that is the same everywhere, so a seed names one sequence on every machine.
        struct random_t
        {
            uint64_t state;
        };

        uint64_t next(random_t *random);
        uint32_t below(random_t *random, uint32_t bound); // in [0, bound), bound at least 1

        // Threads for a case that runs something beside its own run or on a stack of its own (AQ38), on POSIX threads
        // or Win32's, whose branch is unbuilt here (docs/claude/verification.md, by hand), so no suite names either.
        using thread_function_t = void (*)(void *argument);

        // A thread started and not yet joined. It stays where it is until joined, since the thread reads it.
        struct thread_t
        {
            thread_function_t _function;
            void *_argument;
            uintptr_t _handle; // a pthread_t or a HANDLE
        };

        // Starts `function(argument)` on a thread of its own; false when the platform gives none.
        bool start_thread(thread_t *thread, thread_function_t function, void *argument);
        void join_thread(thread_t *thread); // waits for it to end
        // How many bytes of stack `function(argument)` takes: it runs on a thread whose stack, `size` bytes, is painted
        // first, and what it wrote over is what it used, the thread's own start included. The stack grows downward, as
        // on every platform Pyco Script runs on. 0 when no thread or stack could be had.
        size_t stack_used(thread_function_t function, void *argument, size_t size);
        // At least that long, a signal in between or not (AQ550); on Windows, to the millisecond above.
        void sleep_microseconds(uint32_t microseconds);
        // The next line of a child's output (`popen`), with its newline when it has one and `size` leaves room, as
        // fgets reads it; false at the output's end. A signal that interrupts the wait for it, as each stop of a
        // debugger's does, is waited past: fgets alone gives that as the end, so the child's line is lost (AQ550).
        [[nodiscard]] bool read_line(FILE *child, char *line, uint32_t size);
        // Clocks, POSIX's or Win32's (unbuilt here, by hand), in nanoseconds from an origin of each clock's own, so
        // only the difference of two readings means anything (plans/003 11 R4): the wall clock, monotonic and not
        // stopped or slewed by the system's time (CLOCK_UPTIME_RAW on macOS, CLOCK_MONOTONIC elsewhere, the
        // performance counter on Windows), and the process's processor time, every thread's, never less than it gave.
        uint64_t wall_nanoseconds();
        uint64_t process_nanoseconds();
        // One thread's processor time, user and system, which another thread can read: a hang bound measured so ends
        // an input that spins, as every hang in Pyco Script's code does, and never one the machine stalled, paging or
        // not scheduling it (pyco-62's ruling at 10-3-2, after long runs sharing the machine lost three processes so).
        // On macOS the thread's Mach port and thread_info, on Linux its processor clock, on Windows its handle and
        // GetThreadTimes (unbuilt here, by hand). Released when no longer read. 0 when it can't be read.
        struct thread_clock_t
        {
            uintptr_t _handle; // a mach_port_t, a clockid_t or a HANDLE
        };
        thread_clock_t this_thread_clock();
        uint64_t thread_nanoseconds(thread_clock_t clock);
        void release_thread_clock(thread_clock_t clock);
        // Asks that this thread run on the performance cores, for a run that times itself: under load, macOS moves a
        // process between performance and efficiency cores, and a time taken on each compares with nothing (003-06-2's
        // false failure). Nothing elsewhere.
        void prefer_performance_cores();

        // How many of `size` bytes at `memory`, from the first on, may be accessed before one the address sanitizer
        // stops at (core::poison, AQ586). In a build without it nothing is poisoned, and it is `expected`, so a case
        // that holds a block to its last byte runs on every preset and judges on the sanitizer's.
        size_t open_bytes(const void *memory, size_t size, size_t expected);
        // Whether an access of any of `size` bytes at `memory` stops there; true in a build without the sanitizer.
        bool closed(const void *memory, size_t size);

        // The files of `directory` whose names end in `extension` (".block", ".pyco"), so a README.md is never one, in
        // the byte order of their names, the same on every filesystem: a corpus is read so at run time (pyco-62's
        // ruling at 10-3-2), and a finding added to it is data, changing no binary. Each name is in `bytes` with its
        // terminator, one after another, `count` of them; directories and names that begin with a dot are left out.
        // False when the directory can't be read or memory runs out; an empty directory gives none. On POSIX opendir
        // and readdir, on Windows FindFirstFileA (unbuilt here, by hand). Destroyed by destroy().
        struct file_names_t
        {
            const allocator_t *allocator;
            char *bytes;
            uint32_t size;     // the bytes the names take, terminators included
            uint32_t capacity; // the bytes held
            uint32_t count;
        };
        [[nodiscard]] bool list_files(const allocator_t *allocator, const char *directory, const char *extension, file_names_t *names);
        void destroy(file_names_t *names);

        // fopen of a file a run reads as its input (a corpus's file, a benchmark's program, the spec's chapters),
        // recorded first. A run records every input it opens and every directory it lists (list_files) in
        // `<program>.inputs` beside its binary, a line each, then `complete` once its summary is written, so the
        // reversion carry keys a row on what its last run read (AQ95, tools/verification/carry.py). The preflight holds
        // every open of an input to this, list_files or a reader built on them.
        FILE *open_input(const char *path, const char *mode);

        using case_function_t = void (*)(context_t *context);

        struct case_t
        {
            const char *name; // snake_case, unique in its table
            case_function_t run;
            bool growth; // a long-input case, timing a phase at growing sizes: `--without-growth` leaves it out
        };

        // A case's limit when `--case-seconds=N` is not given: the preset's, compiled in by CMake
        // (PYCO_SCRIPT_CASE_SECONDS, CMakePresets.json), at least thrice the slowest case's processor time on it, as
        // docs/claude/verification.md sizes it (AQ220; from 003-09-2 one 60 served every preset, three times the
        // slowest case then, until two fuzz-preset cases passed it at 005-06-3d).
#ifndef PYCO_SCRIPT_CASE_SECONDS
#error "PYCO_SCRIPT_CASE_SECONDS, the preset's case limit, must be defined (CMakeLists.txt, the tests)"
#endif
        constexpr uint32_t CASE_SECONDS = PYCO_SCRIPT_CASE_SECONDS;

        // A case's allocation limit when `--case-bytes=N` is not given: half again the highest resident peak of any
        // suite on any preset at 005-02-2b (1,991 MB, codegen's on sanitize), which bounds what a case holds of its
        // allocator, and under the 4 GB at which a reversion table's guard ends a process.
        constexpr uint64_t CASE_BYTES = 3ull << 30;

        // The processor time, in seconds, each of a case's phases takes on `count` items, each timed alone, into
        // `seconds`, one for each name the case gives; false when they could not be measured. A call is the whole run
        // the case makes of `count` items, which `grows_linearly` times as well.
        using measure_function_t = bool (*)(context_t *context, void *user_data, uint32_t count, double *seconds);

        constexpr uint32_t GROWTH_PHASES = 8; // the most phases one measure times
        constexpr uint32_t GROWTH_RUNS = 3;   // the runs of each size of a comparison, the least of which counts

        // Whether each phase's time grows linearly in its items (V3), measured up a ladder: `count` / 512 against
        // `count` / 64, `count` / 64 against `count` / 8, then `count` / 8 against `count`, each pair's two sizes run
        // three times, interleaved, and each size's least time compared, the smaller counting as 2 ms at least, so a
        // fast build's small run is no noise.
        // Linear work takes about 8 times as long for 8 times the items, and a walk per item up to 64 times, so 24 or
        // more fails, on any machine and in any build, at the first size already past it: a cost put back fails in
        // seconds, not at the suite's time limit. The least of three is measurement, not a retry: a scan per item is
        // slower in every run, and a run that load slowed decides nothing. On macOS the growth cases ask for the
        // performance cores. Each phase's ratio at `count` is printed for the stage to record, and a failing one with
        // both sizes' times. False when the case failed.
        // Each call of `measure`, the whole run, is timed too, as one more phase, "the whole run", held to the same
        // ladder: a cost put back in a phase the case does not time fails as early as one in a phase it does
        // (003-06-2's known gap, N9). The phases stay timed alone, so the rest of a run's linear work does not dilute
        // them.
        bool grows_linearly(context_t *context, const char *const *names, uint32_t phase_count, measure_function_t measure, void *user_data, uint32_t count);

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
            static_assert(static_cast<T>(1) / static_cast<T>(2) == static_cast<T>(0), "PYCO_SCRIPT_CHECK_EQUAL compares integers, floats, bools and strings");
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
} // namespace pyco_script

#define PYCO_SCRIPT_CHECK(context, expression) static_cast<void>(::pyco_script::test::_check((context), (expression), __FILE__, __LINE__, #expression))

#define PYCO_SCRIPT_REQUIRE(context, expression)                                                    \
    do                                                                                              \
    {                                                                                               \
        if (!::pyco_script::test::_check((context), (expression), __FILE__, __LINE__, #expression)) \
        {                                                                                           \
            return;                                                                                 \
        }                                                                                           \
    } while (0)

#define PYCO_SCRIPT_CHECK_EQUAL(context, actual, expected) static_cast<void>(::pyco_script::test::_check_equal((context), __FILE__, __LINE__, #actual, #expected, (actual), (expected)))
