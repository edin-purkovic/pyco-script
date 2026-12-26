// tests/fuzzer/run_tests.cpp - pyco-script-fuzzer-tests: the coverage-guided fuzzer's engine (plans/003 10-3) held to
// its self-tests. Ten options of its own, eight for the ctest entries of the mapped file, the hang bound and the
// reduction (cmake/pyco_script_fuzzer_crash.cmake, cmake/pyco_script_fuzzer_hang.cmake,
// cmake/pyco_script_fuzzer_reduction.cmake), are read before the framework reads the rest:
//   --calibrate-planted=<K>  the planted target run on seeds 1 to K, printing what PLANTED_INPUTS must be (cases.h)
//   --calibrate-keyword=<K>  the planted keyword run so, printing what KEYWORD_INPUTS must be
//   --planted-hang=<file>    the engine run on the planted hang's target under a 200 ms bound, its input mapped to
//                            <file>; the watchdog ends the process with 1
//   --read-mapped=<file>     the mapped <file>'s input printed
//   --planted-crash=<file>   the engine run on the planted crash's target, which traps, its input mapped to <file>
//   --replay-crash=<file>    the planted crash's target run on each entry of the corpus <file>
//   --reduce-crash=<file>    the mapped <file>'s input reduced, each candidate run by --replay-crash in a process of
//                            its own under the debugger --debugger=<lldb> names, so a trap writes no crash report,
//                            and kept only while it fails as the input did (fuzzer::reduce_in_processes)
//   --planted-two-ways=<file>   a mapped file written holding the planted two-way failure's input, 100 bytes
//   --replay-two-ways=<file>    that target run on each entry of the corpus <file>
//   --reduce-two-ways=<file>    the mapped <file>'s input reduced so, by --replay-two-ways
// Each prints its outcome and returns 0, or 1 when it could not run.

#include "cases.h"

#include "fuzzer/fuzzer.h"
#include "fuzzer/planted.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

using namespace pyco_script;

static const test::case_t CASES[] = {
    {"the_planted_target_is_reached_with_feedback", the_planted_target_is_reached_with_feedback, false},
    {"without_feedback_the_planted_target_is_not", without_feedback_the_planted_target_is_not, false},
    {"without_compares_its_magic_is_not", without_compares_its_magic_is_not, false},
    {"each_counter_is_registered_once", each_counter_is_registered_once, false},
    {"the_dictionary_is_the_token_tables", the_dictionary_is_the_token_tables, false},
    {"a_merge_keeps_what_adds_coverage", a_merge_keeps_what_adds_coverage, false},
    {"a_corpus_file_reads_back", a_corpus_file_reads_back, false},
    {"the_slowest_input_is_written_beside_the_corpus", the_slowest_input_is_written_beside_the_corpus, false},
    {"a_run_is_its_seed_whatever_the_clock", a_run_is_its_seed_whatever_the_clock, false},
    {"the_corpus_merges_at_its_bytes", the_corpus_merges_at_its_bytes, false},
    {"the_corpus_merges_past_its_entries_rarely", the_corpus_merges_past_its_entries_rarely, false},
    {"a_failure_signature_names_one_failure", a_failure_signature_names_one_failure, false},
    {"a_sleeping_input_is_not_ended", a_sleeping_input_is_not_ended, false},
    {"an_input_begun_between_the_watchs_reads_is_not_ended", an_input_begun_between_the_watchs_reads_is_not_ended, false},
    {"a_quick_input_is_never_ended", a_quick_input_is_never_ended, false},
    {"a_spinning_input_under_its_bound_is_not_ended", a_spinning_input_under_its_bound_is_not_ended, false},
    {"a_failing_input_is_reduced", a_failing_input_is_reduced, false},
    {"the_planted_keyword_is_reached_with_the_dictionary", the_planted_keyword_is_reached_with_the_dictionary, false},
    {"without_the_dictionary_the_keyword_is_not", without_the_dictionary_the_keyword_is_not, false},
};

namespace
{
    const char *_program = nullptr;
    const char *_debugger = nullptr;

    // The planted crash's seed: the pattern among other bytes, so the first input traps and the mapped file holds it.
    const char _CRASHING_SEED[] = "bytes before the pattern, PYCO! and bytes after it";

    int _planted_crash(const char *path)
    {
        const fuzzer::seed_t seeds[] = {{.data = reinterpret_cast<const uint8_t *>(_CRASHING_SEED), .size = sizeof(_CRASHING_SEED) - 1}};
        fuzzer::options_t options = {.seed = 1, .inputs = 1000, .maximum_size = 256, .feedback = true, .compares = true, .dictionary = nullptr, .dictionary_count = 0, .structured = nullptr, .mapped_path = path, .input_milliseconds = 0, .progress_every = 0, .name = "the planted crash", .corpus_path = nullptr};
        fuzzer::result_t result = {};
        bool ran = fuzzer::run(heap_allocator(), planted::planted_crash, nullptr, {seeds, 1}, options, &result);
        core::destroy(&result.failing);
        printf("pyco-script-fuzzer-tests: the planted crash's run ended without a trap, which it must not (the run %s)\n", ran ? "ran" : "could not run");
        return 1;
    }

    // A failure the target reports, two ways by its input's length: an input ending in 'Z' fails as "A" when it has 20
    // bytes or more, and as "B" when it has fewer. Reduced by any failure, its 100 bytes would go to "Z" alone, failing
    // as "B"; reduced by the same failure, they stop at 20 (cmake/pyco_script_fuzzer_reduction.cmake). Not
    // instrumented: it is never fuzzed, only replayed.
    bool _planted_two_ways(void *user_data, const uint8_t *data, size_t size)
    {
        static_cast<void>(user_data);
        if (size == 0 || data[size - 1] != 'Z')
        {
            return true;
        }
        printf("fuzz failure: the planted two-way target: %s\nits input, %u bytes\n", size >= 20 ? "A" : "B", static_cast<uint32_t>(size));
        return false;
    }

    // The planted hang's seed: the pattern among other bytes, so the first input never returns.
    const char _HANGING_SEED[] = "bytes before the pattern, HANG! and bytes after it";

    int _planted_hang(const char *path)
    {
        const fuzzer::seed_t seeds[] = {{.data = reinterpret_cast<const uint8_t *>(_HANGING_SEED), .size = sizeof(_HANGING_SEED) - 1}};
        fuzzer::options_t options = {.seed = 1, .inputs = 1000, .maximum_size = 256, .feedback = true, .compares = true, .dictionary = nullptr, .dictionary_count = 0, .structured = nullptr, .mapped_path = path, .input_milliseconds = 200, .progress_every = 0, .name = "the planted hang", .corpus_path = nullptr};
        fuzzer::result_t result = {};
        bool ran = fuzzer::run(heap_allocator(), planted::planted_hang, nullptr, {seeds, 1}, options, &result);
        core::destroy(&result.failing);
        printf("pyco-script-fuzzer-tests: the planted hang's run ended without the watchdog, which it must not (the run %s)\n", ran ? "ran" : "could not run");
        return 2;
    }

    int _read_mapped(const char *path)
    {
        core::array_t<uint8_t> input = {.allocator = heap_allocator()};
        bool read = fuzzer::read_mapped(path, &input);
        if (read)
        {
            printf("pyco-script-fuzzer-tests: the mapped file holds %u bytes: %.*s\n", input.count, static_cast<int>(input.count), reinterpret_cast<const char *>(input.data));
        }
        else
        {
            printf("pyco-script-fuzzer-tests: the mapped file %s can't be read\n", path);
        }
        core::destroy(&input);
        return read ? 0 : 1;
    }

    int _replay(fuzzer::target_t target, const char *path)
    {
        bool read = false;
        bool ran = fuzzer::replay(heap_allocator(), target, nullptr, path, &read);
        printf("pyco-script-fuzzer-tests: replayed %s: %s\n", path, !read ? "it can't be read" : ran ? "no failure"
                                                                                                     : "a failure");
        return read ? 0 : 1;
    }

    // The mapped input reduced, each candidate replayed by `replay_option` under the debugger, kept only while it fails
    // as the input did.
    int _reduce(const char *path, const char *replay_option)
    {
        core::array_t<uint8_t> input = {.allocator = heap_allocator()};
        if (!_debugger || !fuzzer::read_mapped(path, &input))
        {
            printf("pyco-script-fuzzer-tests: the mapped file %s can't be read, or no --debugger was given\n", path);
            core::destroy(&input);
            return 1;
        }
        printf("pyco-script-fuzzer-tests: the mapped file holds %u bytes: %.*s\n", input.count, static_cast<int>(input.count), reinterpret_cast<const char *>(input.data));
        char candidate[1024];
        snprintf(candidate, sizeof(candidate), "%s.candidate", path);
        char command[4096];
        snprintf(command, sizeof(command), "'%s' --batch -o 'process launch -X false' -k 'bt 32' -k 'process kill' -k quit -- '%s' %s", _debugger, _program, replay_option);
        core::array_t<uint8_t> reduced = {.allocator = heap_allocator()};
        fuzzer::reduction_result_t result = {};
        bool made = fuzzer::reduce_in_processes(heap_allocator(), input.data, input.count, command, candidate, &reduced, &result);
        printf("pyco-script-fuzzer-tests: the input %s%s\n", result.fails ? "fails: " : "does not fail when replayed", result.original);
        if (made)
        {
            printf("pyco-script-fuzzer-tests: reduced to %u bytes in %u candidates: %.*s\n", reduced.count, result.candidates, static_cast<int>(reduced.count), reinterpret_cast<const char *>(reduced.data));
            printf("pyco-script-fuzzer-tests: the reduced input fails: %s\n", result.reduced);
        }
        else if (result.fails)
        {
            printf("pyco-script-fuzzer-tests: the reduction was refused, or the reduced input fails otherwise: %s\n", result.reduced);
        }
        core::destroy(&input);
        core::destroy(&reduced);
        return made ? 0 : 1;
    }

    int _plant_two_ways(const char *path)
    {
        uint8_t input[100];
        memset(input, 'a', sizeof(input));
        input[sizeof(input) - 1] = 'Z';
        const fuzzer::seed_t entry = {.data = input, .size = sizeof(input)};
        bool written = fuzzer::write_corpus(path, {&entry, 1});
        printf("pyco-script-fuzzer-tests: the planted two-way input %s %s\n", written ? "written to" : "can't be written to", path);
        return written ? 0 : 1;
    }
} // namespace

int main(int argument_count, char **arguments)
{
    _program = arguments[0];
    const char *planted_crash = nullptr;
    const char *replay_crash = nullptr;
    const char *reduce_crash = nullptr;
    const char *planted_hang = nullptr;
    const char *planted_two_ways = nullptr;
    const char *replay_two_ways = nullptr;
    const char *reduce_two_ways = nullptr;
    const char *read_mapped = nullptr;
    uint32_t calibrate = 0;
    uint32_t calibrate_keyword = 0;
    const char *passed[64] = {};
    int32_t count = 0;
    for (int32_t index = 0; index < argument_count && count < 63; index++)
    {
        const char *argument = arguments[index];
        if (index > 0 && strncmp(argument, "--planted-crash=", 16) == 0)
        {
            planted_crash = argument + 16;
        }
        else if (index > 0 && strncmp(argument, "--replay-crash=", 15) == 0)
        {
            replay_crash = argument + 15;
        }
        else if (index > 0 && strncmp(argument, "--reduce-crash=", 15) == 0)
        {
            reduce_crash = argument + 15;
        }
        else if (index > 0 && strncmp(argument, "--planted-two-ways=", 19) == 0)
        {
            planted_two_ways = argument + 19;
        }
        else if (index > 0 && strncmp(argument, "--replay-two-ways=", 18) == 0)
        {
            replay_two_ways = argument + 18;
        }
        else if (index > 0 && strncmp(argument, "--reduce-two-ways=", 18) == 0)
        {
            reduce_two_ways = argument + 18;
        }
        else if (index > 0 && strncmp(argument, "--planted-hang=", 15) == 0)
        {
            planted_hang = argument + 15;
        }
        else if (index > 0 && strncmp(argument, "--read-mapped=", 14) == 0)
        {
            read_mapped = argument + 14;
        }
        else if (index > 0 && strncmp(argument, "--calibrate-keyword=", 20) == 0)
        {
            calibrate_keyword = static_cast<uint32_t>(strtoul(argument + 20, nullptr, 10));
        }
        else if (index > 0 && strncmp(argument, "--calibrate-planted=", 20) == 0)
        {
            calibrate = static_cast<uint32_t>(strtoul(argument + 20, nullptr, 10));
        }
        else if (index > 0 && strncmp(argument, "--debugger=", 11) == 0)
        {
            _debugger = argument + 11;
        }
        else
        {
            passed[count++] = argument;
        }
    }
    if (calibrate > 0)
    {
        return calibrate_planted(calibrate, false);
    }
    if (calibrate_keyword > 0)
    {
        return calibrate_planted(calibrate_keyword, true);
    }
    if (planted_crash)
    {
        return _planted_crash(planted_crash);
    }
    if (planted_hang)
    {
        return _planted_hang(planted_hang);
    }
    if (read_mapped)
    {
        return _read_mapped(read_mapped);
    }
    if (replay_crash)
    {
        return _replay(planted::planted_crash, replay_crash);
    }
    if (reduce_crash)
    {
        return _reduce(reduce_crash, "--replay-crash=");
    }
    if (planted_two_ways)
    {
        return _plant_two_ways(planted_two_ways);
    }
    if (replay_two_ways)
    {
        return _replay(_planted_two_ways, replay_two_ways);
    }
    if (reduce_two_ways)
    {
        return _reduce(reduce_two_ways, "--replay-two-ways=");
    }
    return test::run(CASES, PYCO_SCRIPT_COUNT_OF(CASES), count, passed);
}
