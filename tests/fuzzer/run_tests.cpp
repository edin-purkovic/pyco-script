// tests/fuzzer/run_tests.cpp - pyco-fuzzer-tests: the coverage-guided fuzzer's engine (plans/003 10-3) held to its
// self-tests. Seven options of its own, five for the mapped file's and the hang bound's ctest entries
// (cmake/pyco_fuzzer_crash.cmake, cmake/pyco_fuzzer_hang.cmake), are read before the framework reads the rest:
//   --calibrate-planted=<K>  the planted target run on seeds 1 to K, printing what PLANTED_INPUTS must be (cases.h)
//   --calibrate-keyword=<K>  the planted keyword run so, printing what KEYWORD_INPUTS must be
//   --planted-hang=<file>    the engine run on the planted hang's target under a 200 ms bound, its input mapped to
//                            <file>; the watchdog ends the process with 1
//   --read-mapped=<file>     the mapped <file>'s input printed
//   --planted-crash=<file>   the engine run on the planted crash's target, which traps, its input mapped to <file>
//   --replay-crash=<file>    the planted crash's target run once on <file>'s bytes
//   --reduce-crash=<file>    the mapped <file>'s input reduced, each candidate run by --replay-crash in a process of
//                            its own under the debugger --debugger=<lldb> names, so a trap writes no crash report
// Each prints its outcome and returns 0, or 1 when it could not run.

#include "cases.h"

#include "fuzzer/fuzzer.h"
#include "fuzzer/planted.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

using namespace pyco;

static const test::case_t CASES[] = {
    {"the_planted_target_is_reached_with_feedback", the_planted_target_is_reached_with_feedback, false},
    {"without_feedback_the_planted_target_is_not", without_feedback_the_planted_target_is_not, false},
    {"without_compares_its_magic_is_not", without_compares_its_magic_is_not, false},
    {"each_counter_is_registered_once", each_counter_is_registered_once, false},
    {"the_dictionary_is_the_token_tables", the_dictionary_is_the_token_tables, false},
    {"a_merge_keeps_what_adds_coverage", a_merge_keeps_what_adds_coverage, false},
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
        fuzzer::options_t options = {.seed = 1, .inputs = 1000, .maximum_size = 256, .feedback = true, .compares = true, .dictionary = nullptr, .dictionary_count = 0, .structured = nullptr, .mapped_path = path, .input_milliseconds = 0, .progress_every = 0, .name = "the planted crash"};
        fuzzer::result_t result = {};
        bool ran = fuzzer::run(heap_allocator(), planted::planted_crash, nullptr, {seeds, 1}, options, &result);
        core::destroy(&result.failing);
        printf("pyco-fuzzer-tests: the planted crash's run ended without a trap, which it must not (the run %s)\n", ran ? "ran" : "could not run");
        return 1;
    }

    // Whether a candidate still traps: written to a file beside the mapped one and replayed in a process of its own
    // under the debugger, whose output says "stop reason" when it trapped.
    struct _reduction_t
    {
        const char *candidate_path;
        uint32_t candidates;
    };

    bool _still_traps(void *user_data, const uint8_t *data, size_t size)
    {
        _reduction_t *reduction = static_cast<_reduction_t *>(user_data);
        reduction->candidates++;
        FILE *file = fopen(reduction->candidate_path, "wb");
        if (!file)
        {
            return false;
        }
        bool written = size == 0 || fwrite(data, 1, size, file) == size;
        fclose(file);
        if (!written)
        {
            return false;
        }
        char command[2048];
        snprintf(command, sizeof(command), "'%s' --batch -o 'process launch -X false' -k quit -- '%s' '--replay-crash=%s' < /dev/null 2>&1", _debugger, _program, reduction->candidate_path);
        FILE *output = popen(command, "r");
        if (!output)
        {
            return false;
        }
        char line[1024];
        bool trapped = false;
        while (fgets(line, sizeof(line), output))
        {
            trapped = trapped || strstr(line, "stop reason") != nullptr;
        }
        pclose(output);
        return trapped;
    }

    // The planted hang's seed: the pattern among other bytes, so the first input never returns.
    const char _HANGING_SEED[] = "bytes before the pattern, HANG! and bytes after it";

    int _planted_hang(const char *path)
    {
        const fuzzer::seed_t seeds[] = {{.data = reinterpret_cast<const uint8_t *>(_HANGING_SEED), .size = sizeof(_HANGING_SEED) - 1}};
        fuzzer::options_t options = {.seed = 1, .inputs = 1000, .maximum_size = 256, .feedback = true, .compares = true, .dictionary = nullptr, .dictionary_count = 0, .structured = nullptr, .mapped_path = path, .input_milliseconds = 200, .progress_every = 0, .name = "the planted hang"};
        fuzzer::result_t result = {};
        bool ran = fuzzer::run(heap_allocator(), planted::planted_hang, nullptr, {seeds, 1}, options, &result);
        core::destroy(&result.failing);
        printf("pyco-fuzzer-tests: the planted hang's run ended without the watchdog, which it must not (the run %s)\n", ran ? "ran" : "could not run");
        return 2;
    }

    int _read_mapped(const char *path)
    {
        core::array_t<uint8_t> input = {.allocator = heap_allocator()};
        bool read = fuzzer::read_mapped(path, &input);
        if (read)
        {
            printf("pyco-fuzzer-tests: the mapped file holds %u bytes: %.*s\n", input.count, static_cast<int>(input.count), reinterpret_cast<const char *>(input.data));
        }
        else
        {
            printf("pyco-fuzzer-tests: the mapped file %s can't be read\n", path);
        }
        core::destroy(&input);
        return read ? 0 : 1;
    }

    int _reduce_crash(const char *path)
    {
        core::array_t<uint8_t> input = {.allocator = heap_allocator()};
        if (!_debugger || !fuzzer::read_mapped(path, &input))
        {
            printf("pyco-fuzzer-tests: the mapped file %s can't be read, or no --debugger was given\n", path);
            core::destroy(&input);
            return 1;
        }
        printf("pyco-fuzzer-tests: the mapped file holds %u bytes: %.*s\n", input.count, static_cast<int>(input.count), reinterpret_cast<const char *>(input.data));
        char candidate[1024];
        snprintf(candidate, sizeof(candidate), "%s.candidate", path);
        _reduction_t reduction = {.candidate_path = candidate, .candidates = 0};
        core::array_t<uint8_t> reduced = {.allocator = heap_allocator()};
        bool made = _still_traps(&reduction, input.data, input.count) && fuzzer::reduce(heap_allocator(), input.data, input.count, _still_traps, &reduction, &reduced);
        if (made)
        {
            printf("pyco-fuzzer-tests: reduced to %u bytes in %u candidates: %.*s\n", reduced.count, reduction.candidates, static_cast<int>(reduced.count), reinterpret_cast<const char *>(reduced.data));
        }
        else
        {
            printf("pyco-fuzzer-tests: the mapped input does not trap when replayed, or the reduction was refused\n");
        }
        core::destroy(&input);
        core::destroy(&reduced);
        return made ? 0 : 1;
    }
} // namespace

int main(int argument_count, char **arguments)
{
    _program = arguments[0];
    const char *planted_crash = nullptr;
    const char *replay_crash = nullptr;
    const char *reduce_crash = nullptr;
    const char *planted_hang = nullptr;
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
        bool read = false;
        bool ran = fuzzer::replay(heap_allocator(), planted::planted_crash, nullptr, replay_crash, &read);
        printf("pyco-fuzzer-tests: replayed %s: %s\n", replay_crash, !read ? "it can't be read" : ran ? "no trap"
                                                                                                      : "a failure");
        return read ? 0 : 1;
    }
    if (reduce_crash)
    {
        return _reduce_crash(reduce_crash);
    }
    return test::run(CASES, PYCO_COUNT_OF(CASES), count, passed);
}
