// tests/fuzzer/self_tests.cpp - the engine held as any other code is (plans/003 10 R22): the planted target reached by
// feedback and the compares' operands, and not reached with either taken away; the dictionary held to the lexer's
// table; the merge keeping only what adds coverage; and a failing input reduced. Where the build has no
// instrumentation the cases that need it say so and check nothing more (R23).

#include "cases.h"

#include "fuzzer/fuzzer.h"
#include "fuzzer/planted.h"

#include <pyco-script/src/syntax/syntax.h>

#include <stdio.h>
#include <string.h>

using namespace pyco_script;

namespace
{
    // The seeds the planted target's cases run on, each its own run.
    const uint64_t _SEEDS[] = {1, 2, 3, 4, 5, 6, 7, 8};

    bool _skipped(const char *name)
    {
        if (fuzzer::instrumented())
        {
            return false;
        }
        printf("pyco-script-fuzzer-tests: %s: this build has no coverage instrumentation (the fuzz preset has it), so the case checks nothing more\n", name);
        return true;
    }

    // A planted target, the inputs its cases give each seed, and whether its runs have Pyco Script's dictionary.
    struct _planted_t
    {
        fuzzer::target_t target;
        const char *name;
        uint32_t inputs;
    };

    const _planted_t _MAGIC = {.target = planted::planted_magic, .name = "the planted target", .inputs = PLANTED_INPUTS};
    const _planted_t _KEYWORD = {.target = planted::planted_keyword, .name = "the planted keyword", .inputs = KEYWORD_INPUTS};

    fuzzer::options_t _options(const _planted_t &planted, uint64_t seed, uint32_t inputs, bool feedback, bool compares, bool dictionary)
    {
        uint32_t count = 0;
        const core::string_view_t *words = fuzzer::pyco_dictionary(&count);
        return {.seed = seed,
                .inputs = inputs,
                .maximum_size = 64,
                .feedback = feedback,
                .compares = compares,
                .dictionary = dictionary ? words : nullptr,
                .dictionary_count = dictionary ? count : 0,
                .structured = nullptr,
                .mapped_path = nullptr,
                .input_milliseconds = 0,
                .progress_every = 0,
                .name = planted.name,
                .corpus_path = nullptr};
    }

    // Runs a planted target on each seed: how many reached it, and the most inputs one needed.
    bool _planted_runs(test::context_t *context, const _planted_t &planted, bool feedback, bool compares, bool dictionary, uint32_t *reached, uint32_t *most)
    {
        *reached = 0;
        *most = 0;
        const uint8_t blank[8] = {};
        const fuzzer::seed_t seeds[] = {{.data = blank, .size = sizeof(blank)}};
        for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(_SEEDS); index++)
        {
            fuzzer::result_t result = {};
            planted::planted_reset();
            bool ran = fuzzer::run(context->allocator, planted.target, nullptr, {seeds, 1}, _options(planted, _SEEDS[index], planted.inputs, feedback, compares, dictionary), &result);
            core::destroy(&result.failing);
            if (!ran)
            {
                return false;
            }
            if (result.failed)
            {
                *reached += 1;
                *most = result.found_at + 1 > *most ? result.found_at + 1 : *most;
            }
            printf("pyco-script-fuzzer-tests: %s, seed %llu, feedback %s, compares %s, dictionary %s: %s at input %u, \"Pyco\" reached to %u bytes\n", planted.name, static_cast<unsigned long long>(_SEEDS[index]), feedback ? "on" : "off", compares ? "on" : "off", dictionary ? "on" : "off",
                   result.failed ? "reached" : "not reached", result.failed ? result.found_at : result.inputs, planted::planted_depth());
        }
        return true;
    }
} // namespace

void the_planted_target_is_reached_with_feedback(test::context_t *context)
{
    if (_skipped("the_planted_target_is_reached_with_feedback"))
    {
        return;
    }
    uint32_t reached = 0;
    uint32_t most = 0;
    PYCO_SCRIPT_REQUIRE(context, _planted_runs(context, _MAGIC, true, true, false, &reached, &most));
    printf("pyco-script-fuzzer-tests: with feedback and the compares, %u of %u seeds reached the planted target, the most inputs one needed %u of %u\n", reached, static_cast<uint32_t>(PYCO_SCRIPT_COUNT_OF(_SEEDS)), most, PLANTED_INPUTS);
    PYCO_SCRIPT_CHECK(context, reached == PYCO_SCRIPT_COUNT_OF(_SEEDS));
}

void without_feedback_the_planted_target_is_not(test::context_t *context)
{
    // R22: no input kept for its counters, the compares still traced: the four bytes are never kept one at a time.
    if (_skipped("without_feedback_the_planted_target_is_not"))
    {
        return;
    }
    uint32_t reached = 0;
    uint32_t most = 0;
    PYCO_SCRIPT_REQUIRE(context, _planted_runs(context, _MAGIC, false, true, false, &reached, &most));
    PYCO_SCRIPT_CHECK(context, reached == 0);
}

void without_compares_its_magic_is_not(test::context_t *context)
{
    // The compares' operands taken away, feedback kept: the four bytes are found, and the 32-bit magic is not.
    if (_skipped("without_compares_its_magic_is_not"))
    {
        return;
    }
    uint32_t reached = 0;
    uint32_t most = 0;
    PYCO_SCRIPT_REQUIRE(context, _planted_runs(context, _MAGIC, true, false, false, &reached, &most));
    PYCO_SCRIPT_CHECK(context, reached == 0);
}

void the_planted_keyword_is_reached_with_the_dictionary(test::context_t *context)
{
    // Q21: a target behind a keyword, which no compare's constant and no counter leads to, reached by the dictionary.
    if (_skipped("the_planted_keyword_is_reached_with_the_dictionary"))
    {
        return;
    }
    uint32_t reached = 0;
    uint32_t most = 0;
    PYCO_SCRIPT_REQUIRE(context, _planted_runs(context, _KEYWORD, true, true, true, &reached, &most));
    printf("pyco-script-fuzzer-tests: with the dictionary, %u of %u seeds reached the planted keyword, the most inputs one needed %u of %u\n", reached, static_cast<uint32_t>(PYCO_SCRIPT_COUNT_OF(_SEEDS)), most, KEYWORD_INPUTS);
    PYCO_SCRIPT_CHECK(context, reached == PYCO_SCRIPT_COUNT_OF(_SEEDS));
}

void without_the_dictionary_the_keyword_is_not(test::context_t *context)
{
    // The dictionary emptied, feedback and the compares kept: nine bytes at random, about 2^-72 a place.
    if (_skipped("without_the_dictionary_the_keyword_is_not"))
    {
        return;
    }
    uint32_t reached = 0;
    uint32_t most = 0;
    PYCO_SCRIPT_REQUIRE(context, _planted_runs(context, _KEYWORD, true, true, false, &reached, &most));
    PYCO_SCRIPT_CHECK(context, reached == 0);
}

void each_counter_is_registered_once(test::context_t *context)
{
    // The counters' regions are disjoint: on Mach-O each object's constructor registers the one merged section, and a
    // region held twice would count each counter as often, scoring and scanning it so (callbacks.cpp).
    if (_skipped("each_counter_is_registered_once"))
    {
        return;
    }
    uint32_t total = 0;
    for (uint32_t first = 0; first < fuzzer::region_count(); first++)
    {
        uint32_t size = 0;
        const uint8_t *start = fuzzer::region(first, &size);
        total += size;
        for (uint32_t second = first + 1; second < fuzzer::region_count(); second++)
        {
            uint32_t other_size = 0;
            const uint8_t *other = fuzzer::region(second, &other_size);
            PYCO_SCRIPT_CHECK(context, start + size <= other || other + other_size <= start);
        }
    }
    printf("pyco-script-fuzzer-tests: %u regions of counters, %u counters\n", fuzzer::region_count(), total);
    PYCO_SCRIPT_CHECK(context, total == fuzzer::counter_count());
}

void the_dictionary_is_the_token_tables(test::context_t *context)
{
    // R18: every token the lexer spells in backquotes is a word, without them, and then the universe's names a stage
    // adds (005/04 R10: `must` and the `checked_*` functions) and a raw string's fences (005/05 R22), and nothing else
    // is.
    const char *const NAMES[] = {"must", "checked_add", "checked_sub", "checked_mul", "checked_neg", "checked_convert", "r\"", "r#\"", "\"#", "r##\"", "\"##"};
    uint32_t count = 0;
    const core::string_view_t *words = fuzzer::pyco_dictionary(&count);
    uint32_t spelled = 0;
    for (uint32_t kind = 0; kind < syntax::token_kind_count(); kind++)
    {
        core::string_view_t spelling = syntax::token_spelling(static_cast<syntax::token_kind_t>(kind));
        if (spelling.length < 3 || spelling.data[0] != '`' || spelling.data[spelling.length - 1] != '`')
        {
            continue;
        }
        core::string_view_t word = {.data = spelling.data + 1, .length = spelling.length - 2};
        bool found = false;
        for (uint32_t index = 0; index < count && !found; index++)
        {
            found = core::equal(words[index], word);
        }
        PYCO_SCRIPT_CHECK(context, found);
        spelled++;
    }
    for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(NAMES) && count >= PYCO_SCRIPT_COUNT_OF(NAMES); index++)
    {
        PYCO_SCRIPT_CHECK(context, core::equal(words[count - PYCO_SCRIPT_COUNT_OF(NAMES) + index], core::text(NAMES[index])));
    }
    PYCO_SCRIPT_CHECK(context, count == spelled + PYCO_SCRIPT_COUNT_OF(NAMES) && spelled > 40);
}

void a_merge_keeps_what_adds_coverage(test::context_t *context)
{
    // Three entries of the planted target, the second a copy of the first: the merge keeps the first and the third,
    // which reaches a byte further, and drops the copy, which adds nothing once the first is in; and the counters it
    // says they reach are more than the first's alone, which reaches some (R21's merge across processes reports them).
    if (_skipped("a_merge_keeps_what_adds_coverage"))
    {
        return;
    }
    const uint8_t first[8] = {'P', 0, 0, 0, 0, 0, 0, 0};
    const uint8_t copy[8] = {'P', 0, 0, 0, 0, 0, 0, 0};
    const uint8_t further[9] = {'P', 'y', 0, 0, 0, 0, 0, 0, 0};
    const fuzzer::seed_t entries[] = {{.data = first, .size = sizeof(first)}, {.data = copy, .size = sizeof(copy)}, {.data = further, .size = sizeof(further)}};
    core::array_t<uint32_t> kept = {.allocator = context->allocator};
    uint32_t reached = 0;
    PYCO_SCRIPT_REQUIRE(context, fuzzer::merge(context->allocator, planted::planted_magic, nullptr, {entries, 3}, &kept, &reached));
    PYCO_SCRIPT_CHECK(context, kept.count == 2 && kept.data[0] == 0 && kept.data[1] == 2);
    core::array_t<uint32_t> alone = {.allocator = context->allocator};
    uint32_t reached_alone = 0;
    PYCO_SCRIPT_REQUIRE(context, fuzzer::merge(context->allocator, planted::planted_magic, nullptr, {entries, 1}, &alone, &reached_alone));
    PYCO_SCRIPT_CHECK(context, reached_alone > 0 && reached > reached_alone);
    core::destroy(&alone);
    core::destroy(&kept);
}

void a_corpus_file_reads_back(test::context_t *context)
{
    // A corpus written as a file (R21) reads back entry for entry, an empty entry among them; a file cut inside a
    // length or inside an entry is refused, not read short. No instrumentation needed, so on every preset.
    // The path joined at run time, so the build root's length is the string's alone and no array of the code is sized
    // by it (AQ55).
    char path[4096];
    int joined = snprintf(path, sizeof(path), "%s/%s", PYCO_SCRIPT_FUZZER_SCRATCH, "a_corpus_file_reads_back.corpus");
    PYCO_SCRIPT_REQUIRE(context, joined > 0 && static_cast<uint32_t>(joined) < sizeof(path));
    const uint8_t first[3] = {1, 2, 3};
    const uint8_t last[5] = {'P', 'y', 'c', 'o', 0};
    const fuzzer::seed_t entries[] = {{.data = first, .size = sizeof(first)}, {.data = nullptr, .size = 0}, {.data = last, .size = sizeof(last)}};
    PYCO_SCRIPT_REQUIRE(context, fuzzer::write_corpus(path, {entries, 3}));
    core::array_t<uint8_t> bytes = {.allocator = context->allocator};
    core::array_t<uint32_t> sizes = {.allocator = context->allocator};
    PYCO_SCRIPT_CHECK(context, fuzzer::read_corpus(path, &bytes, &sizes));
    PYCO_SCRIPT_CHECK(context, sizes.count == 3 && sizes.data[0] == 3 && sizes.data[1] == 0 && sizes.data[2] == 5);
    PYCO_SCRIPT_CHECK(context, bytes.count == 8 && memcmp(bytes.data, first, 3) == 0 && memcmp(bytes.data + 3, last, 5) == 0);
    // Cut: of the file's 20 bytes (4 + 3, 4 + 0, 4 + 5), the first 6 kept, inside the first entry, then the first 2,
    // inside its length.
    const uint32_t cuts[] = {6, 2};
    for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(cuts); index++)
    {
        FILE *file = fopen(path, "rb");
        PYCO_SCRIPT_REQUIRE(context, file != nullptr);
        uint8_t whole[20] = {};
        bool read = fread(whole, 1, sizeof(whole), file) == sizeof(whole);
        fclose(file);
        PYCO_SCRIPT_REQUIRE(context, read);
        file = fopen(path, "wb");
        PYCO_SCRIPT_REQUIRE(context, file != nullptr);
        bool written = fwrite(whole, 1, cuts[index], file) == cuts[index];
        fclose(file);
        PYCO_SCRIPT_REQUIRE(context, written);
        core::clear(&bytes);
        core::clear(&sizes);
        PYCO_SCRIPT_CHECK(context, !fuzzer::read_corpus(path, &bytes, &sizes));
        PYCO_SCRIPT_REQUIRE(context, fuzzer::write_corpus(path, {entries, 3}));
    }
    remove(path);
    core::destroy(&bytes);
    core::destroy(&sizes);
}

namespace
{
    // A failure the target reports itself, for the reducer's case: an input holding "PYCO!".
    bool _holds_pattern(void *user_data, const uint8_t *data, size_t size)
    {
        static_cast<void>(user_data);
        for (size_t at = 0; at + 5 <= size; at++)
        {
            if (memcmp(data + at, "PYCO!", 5) == 0)
            {
                return true;
            }
        }
        return false;
    }
} // namespace

void a_failing_input_is_reduced(test::context_t *context)
{
    // R19: the reducer takes runs and then bytes out while the input still fails, down to the pattern alone.
    const char input[] = "a long input, PYCO! in its middle, and more after it";
    core::array_t<uint8_t> reduced = {.allocator = context->allocator};
    PYCO_SCRIPT_REQUIRE(context, fuzzer::reduce(context->allocator, reinterpret_cast<const uint8_t *>(input), sizeof(input) - 1, _holds_pattern, nullptr, &reduced));
    PYCO_SCRIPT_CHECK(context, reduced.count == 5 && memcmp(reduced.data, "PYCO!", 5) == 0);
    core::destroy(&reduced);
}

int calibrate_planted(uint32_t seeds, bool keyword)
{
    // Seeds 1 to `seeds` (ctest's eight among them), each given CALIBRATION_INPUTS with feedback and the compares, and
    // the dictionary for the keyword: the inputs each needed, their median and the most, from which PLANTED_INPUTS or
    // KEYWORD_INPUTS is set (cases.h).
    const _planted_t &planted = keyword ? _KEYWORD : _MAGIC;
    const char *constant = keyword ? "KEYWORD_INPUTS" : "PLANTED_INPUTS";
    core::array_t<uint32_t> needed = {.allocator = heap_allocator()};
    const uint8_t blank[8] = {};
    const fuzzer::seed_t seed_list[] = {{.data = blank, .size = sizeof(blank)}};
    for (uint32_t seed = 1; seed <= seeds; seed++)
    {
        fuzzer::result_t result = {};
        bool ran = fuzzer::run(heap_allocator(), planted.target, nullptr, {seed_list, 1}, _options(planted, seed, CALIBRATION_INPUTS, true, true, keyword), &result);
        core::destroy(&result.failing);
        if (!ran || !result.failed || !core::push(&needed, result.found_at + 1))
        {
            printf("pyco-script-fuzzer-tests: calibration: seed %u %s in %u inputs\n", seed, ran ? "did not reach its target" : "could not run", CALIBRATION_INPUTS);
            core::destroy(&needed);
            return 1;
        }
        printf("pyco-script-fuzzer-tests: calibration: seed %u needed %u inputs\n", seed, result.found_at + 1);
    }
    for (uint32_t index = 1; index < needed.count; index++)
    {
        for (uint32_t at = index; at > 0 && needed.data[at - 1] > needed.data[at]; at--)
        {
            uint32_t swapped = needed.data[at];
            needed.data[at] = needed.data[at - 1];
            needed.data[at - 1] = swapped;
        }
    }
    uint32_t median = needed.count % 2 == 1 ? needed.data[needed.count / 2] : (needed.data[needed.count / 2 - 1] + needed.data[needed.count / 2]) / 2;
    uint32_t most = needed.data[needed.count - 1];
    printf("pyco-script-fuzzer-tests: calibration of %s over %u seeds: median %u, most %u, so %s = 5 * %u = %u (now %u)\n", planted.name, seeds, median, most, constant, most, 5 * most, planted.inputs);
    core::destroy(&needed);
    return 0;
}

namespace
{
    // The signature of `output`, lines a replay printed, as reduce_in_processes reads them.
    void _signature_of(const char *output, char *signature)
    {
        fuzzer::signature_reader_t reader = {};
        char line[1024];
        for (const char *at = output; *at != '\0';)
        {
            size_t length = strcspn(at, "\n");
            snprintf(line, sizeof(line), "%.*s\n", static_cast<int>(length), at);
            fuzzer::read_signature_line(&reader, line);
            at += length + (at[length] == '\n' ? 1 : 0);
        }
        fuzzer::failure_signature(&reader, signature, fuzzer::SIGNATURE_CAPACITY);
    }
} // namespace

void a_failure_signature_names_one_failure(test::context_t *context)
{
    // A reduction keeps a candidate only when its replay fails as the input's did (fuzzer.h): the signature names a
    // trap by its reason and its first frame in the library, past the sanitizer's frames and the tests', and never by
    // an address; a reported failure by its line, the lines after it no part of it; a hang by the watchdog's line;
    // and nothing when the replay passed.
    const char *trapped = "Process 7 stopped\n"
                          "* thread #1, queue = 'com.apple.main-thread', stop reason = EXC_BAD_ACCESS (code=1, address=0x10)\n"
                          "  * frame #0: 0x0000000100a01000 libclang_rt.asan_osx_dynamic.dylib`__asan::ReportGenericError(unsigned long) + 120\n"
                          "    frame #1: 0x0000000100002000 pyco-script-spec-tests`pyco_script::test::check(pyco_script::test::context_t*, bool) at test.cpp:40\n"
                          "    frame #2: 0x0000000100003000 pyco-script-spec-tests`pyco_script::vm::run(pyco_script::vm::context_t*, unsigned int) at vm.cpp:812\n"
                          "    frame #3: 0x0000000100004000 pyco-script-spec-tests`pyco_script::bytecode::verify(pyco_script::allocator_t const*) at bytecode_verifier.cpp:10\n";
    const char *elsewhere = "* thread #1, queue = 'com.apple.main-thread', stop reason = EXC_BAD_ACCESS (code=1, address=0x7ff0)\n"
                            "  * frame #0: 0x0000000100003100 pyco-script-spec-tests`pyco_script::vm::run(pyco_script::vm::context_t*, unsigned int) at vm.cpp:812\n";
    const char *another_frame = "* thread #1, queue = 'com.apple.main-thread', stop reason = EXC_BAD_ACCESS (code=1, address=0x10)\n"
                                "  * frame #0: 0x0000000100004000 pyco-script-spec-tests`pyco_script::bytecode::verify(pyco_script::allocator_t const*) at bytecode_verifier.cpp:10\n";
    const char *outside = "* thread #1, queue = 'com.apple.main-thread', stop reason = Heap buffer overflow\n"
                          "  * frame #0: 0x0000000100005000 pyco-script-spec-tests`fuzz_block(void*, unsigned char const*, unsigned long) at bytecode_fuzz.cpp:1750\n"
                          "    frame #1: 0x0000000100006000 pyco-script-spec-tests`pyco_script::fuzzer::run(pyco_script::allocator_t const*) at engine.cpp:700\n";
    const char *reported = "pyco-script-spec-tests: the block target's seeds: 144 blocks, the largest 6016 bytes\n"
                           "fuzz failure: the block target: the evaluator and the VM ended unlike\n"
                           "the block, 120 bytes\n";
    const char *reported_shorter = "fuzz failure: the block target: the evaluator and the VM ended unlike\nthe block, 12 bytes\n";
    const char *reported_other = "fuzz failure: the block target: its copy was refused on the heap\nthe block, 12 bytes\n";
    const char *hang = "pyco-script-fuzzer: the block target: input 1793837 passed its 1000 ms bound of processor time, so the process ends; the mapped file holds it\n";
    const char *passed = "pyco-script-spec-tests: the block target: replayed 1 entries of x.corpus: each passed\npyco-script-spec-tests: 1 cases, 148 checks, 0 failed\n";
    char first[fuzzer::SIGNATURE_CAPACITY];
    char second[fuzzer::SIGNATURE_CAPACITY];
    _signature_of(trapped, first);
    PYCO_SCRIPT_CHECK(context, strcmp(first, "a trap: EXC_BAD_ACCESS, in pyco_script::vm::run") == 0);
    _signature_of(elsewhere, second);
    PYCO_SCRIPT_CHECK(context, strcmp(first, second) == 0);
    _signature_of(another_frame, second);
    PYCO_SCRIPT_CHECK(context, strcmp(second, "a trap: EXC_BAD_ACCESS, in pyco_script::bytecode::verify") == 0);
    _signature_of(outside, second);
    PYCO_SCRIPT_CHECK(context, strcmp(second, "a trap: Heap buffer overflow, in no frame of the library") == 0);
    _signature_of(reported, first);
    PYCO_SCRIPT_CHECK(context, strcmp(first, "reported: the block target: the evaluator and the VM ended unlike") == 0);
    _signature_of(reported_shorter, second);
    PYCO_SCRIPT_CHECK(context, strcmp(first, second) == 0);
    _signature_of(reported_other, second);
    PYCO_SCRIPT_CHECK(context, strcmp(second, "reported: the block target: its copy was refused on the heap") == 0);
    _signature_of(hang, second);
    PYCO_SCRIPT_CHECK(context, strcmp(second, "a hang: the watchdog ended it") == 0);
    _signature_of(passed, second);
    PYCO_SCRIPT_CHECK(context, second[0] == '\0');
}

namespace
{
    // An input that sleeps twice the bound and spins not at all, as a process the machine stalls does.
    bool _sleeps(void *user_data, const uint8_t *data, size_t size)
    {
        static_cast<void>(user_data);
        static_cast<void>(data);
        static_cast<void>(size);
        test::sleep_microseconds(400000);
        return true;
    }

    // An input that returns at once, so a run of them begins an input every few microseconds.
    bool _returns(void *user_data, const uint8_t *data, size_t size)
    {
        static_cast<void>(user_data);
        static_cast<void>(data);
        static_cast<void>(size);
        return true;
    }

    // An input that spins 50 microseconds of its thread's processor time and returns: a run of 20,000 is a second of
    // it, many of the watch's polls however loaded the machine, each input short beside any bound.
    bool _spins_briefly(void *user_data, const uint8_t *data, size_t size)
    {
        static_cast<void>(user_data);
        static_cast<void>(data);
        static_cast<void>(size);
        test::thread_clock_t clock = test::this_thread_clock();
        uint64_t started = test::thread_nanoseconds(clock);
        volatile uint64_t spun = 0;
        while (test::thread_nanoseconds(clock) - started < 50000)
        {
            spun = spun + 1;
        }
        test::release_thread_clock(clock);
        return true;
    }

    // An input that spins 100 ms of its thread's processor time, as read on that thread, and returns.
    bool _spins_a_while(void *user_data, const uint8_t *data, size_t size)
    {
        static_cast<void>(user_data);
        static_cast<void>(data);
        static_cast<void>(size);
        test::thread_clock_t clock = test::this_thread_clock();
        uint64_t started = test::thread_nanoseconds(clock);
        volatile uint64_t spun = 0;
        while (test::thread_nanoseconds(clock) - started < 100000000)
        {
            spun = spun + 1;
        }
        test::release_thread_clock(clock);
        return true;
    }

    // An input that spins 30 ms of its thread's processor time when it is exactly "slow!", and returns at once
    // otherwise, so the run's slowest input is that one.
    bool _spins_on_one_input(void *user_data, const uint8_t *data, size_t size)
    {
        static_cast<void>(user_data);
        if (size != 5 || memcmp(data, "slow!", 5) != 0)
        {
            return true;
        }
        test::thread_clock_t clock = test::this_thread_clock();
        uint64_t started = test::thread_nanoseconds(clock);
        volatile uint64_t spun = 0;
        while (test::thread_nanoseconds(clock) - started < 30000000)
        {
            spun = spun + 1;
        }
        test::release_thread_clock(clock);
        return true;
    }
} // namespace

// A planted processor clock (AQ235): read twice an input, as it starts and ends. Steady, every input takes one unit,
// so none after the first is the slowest; rising, each input takes one unit more than the one before, so every one is
// the slowest so far.
struct _schedule_t
{
    uint64_t now;
    uint32_t reads;
    bool rising;
};

static uint64_t _planted_clock(void *data)
{
    _schedule_t *schedule = static_cast<_schedule_t *>(data);
    uint32_t input = schedule->reads / 2;
    bool ending = schedule->reads % 2 == 1;
    schedule->reads++;
    schedule->now += !ending ? 0 : (schedule->rising ? 1 + uint64_t{input} : 1);
    return schedule->now;
}

void a_run_is_its_seed_whatever_the_clock(test::context_t *context)
{
    // AQ235: a run is a function of its seed and its binary (R17), not of which inputs the clock makes the slowest.
    // The planted target on one seed under the two planted clocks above ends with the same inputs, the same corpus
    // and the same digest. The slowest input's copy reaches the library's allocator; made before the input's coverage
    // was read, under the rising clock it counted as coverage the steady one never saw, on the fuzz preset, whose
    // library is instrumented. Elsewhere there is no coverage, and the two runs are alike by construction.
    const uint8_t blank[8] = {};
    const fuzzer::seed_t seed_list[] = {{.data = blank, .size = sizeof(blank)}};
    fuzzer::result_t results[2] = {};
    for (uint32_t which = 0; which < 2; which++)
    {
        _schedule_t schedule = {.now = 1, .reads = 0, .rising = which == 1};
        fuzzer::options_t options = _options(_MAGIC, 2, _MAGIC.inputs, true, true, false);
        options.processor_nanoseconds = _planted_clock;
        options.clock_data = &schedule;
        PYCO_SCRIPT_REQUIRE(context, fuzzer::run(context->allocator, _MAGIC.target, nullptr, {seed_list, 1}, options, &results[which]));
    }
    bool alike = results[0].inputs == results[1].inputs && results[0].corpus == results[1].corpus && results[0].failed == results[1].failed && results[0].found_at == results[1].found_at && results[0].digest == results[1].digest;
    printf("pyco-script-fuzzer-tests: a run of seed 2 under a steady clock and a rising one: found at %u and %u, %u and %u inputs, corpora %u and %u, digests %llu and %llu\n", results[0].found_at, results[1].found_at, results[0].inputs,
           results[1].inputs, results[0].corpus, results[1].corpus, static_cast<unsigned long long>(results[0].digest), static_cast<unsigned long long>(results[1].digest));
    PYCO_SCRIPT_CHECK(context, alike);
    core::destroy(&results[0].failing);
    core::destroy(&results[1].failing);
}

void the_slowest_input_is_written_beside_the_corpus(test::context_t *context)
{
    // AQ177: the corpus keeps only what adds coverage, so a run's slowest input is written beside it as
    // `<corpus>.slowest`, a corpus of one that --fuzz-replay reads. Of a quick seed and one that spins 30 ms, the
    // file holds the spinning one's bytes alone, after 200 inputs more. No instrumentation needed, so on every preset.
    char path[4096];
    int joined = snprintf(path, sizeof(path), "%s/%s", PYCO_SCRIPT_FUZZER_SCRATCH, "the_slowest_input.corpus");
    PYCO_SCRIPT_REQUIRE(context, joined > 0 && static_cast<uint32_t>(joined) < sizeof(path) - 8);
    char slowest_path[4096];
    snprintf(slowest_path, sizeof(slowest_path), "%s.slowest", path);
    remove(slowest_path);
    const uint8_t quick[4] = {'q', 'u', 'i', 'k'};
    const uint8_t slow[5] = {'s', 'l', 'o', 'w', '!'};
    const fuzzer::seed_t seeds[] = {{.data = quick, .size = sizeof(quick)}, {.data = slow, .size = sizeof(slow)}};
    fuzzer::options_t options = {.seed = 1,
                                 .inputs = 200,
                                 .maximum_size = 16,
                                 .feedback = true,
                                 .compares = true,
                                 .dictionary = nullptr,
                                 .dictionary_count = 0,
                                 .structured = nullptr,
                                 .mapped_path = nullptr,
                                 .input_milliseconds = 0,
                                 .progress_every = 0,
                                 .name = "the slowest input's target",
                                 .corpus_path = path};
    fuzzer::result_t result = {};
    PYCO_SCRIPT_REQUIRE(context, fuzzer::run(context->allocator, _spins_on_one_input, nullptr, {seeds, 2}, options, &result));
    PYCO_SCRIPT_CHECK(context, !result.failed && result.slowest_processor_nanoseconds >= 30000000);
    core::array_t<uint8_t> bytes = {.allocator = context->allocator};
    core::array_t<uint32_t> sizes = {.allocator = context->allocator};
    PYCO_SCRIPT_CHECK(context, fuzzer::read_corpus(slowest_path, &bytes, &sizes));
    PYCO_SCRIPT_CHECK(context, sizes.count == 1 && bytes.count == 5 && memcmp(bytes.data, slow, 5) == 0);
    remove(slowest_path);
    remove(path);
    core::destroy(&bytes);
    core::destroy(&sizes);
    core::destroy(&result.failing);
}

void the_corpus_merges_at_its_bytes(test::context_t *context)
{
    // AQ174: the corpus is merged when its inputs' bytes reach the cap, as at its entries' cap. With a cap of 8 bytes
    // the planted target's corpus, its 4-byte seed and the few entries the magic bytes add, grows past it and is
    // merged during the run (at 64 bytes it never was: 5 entries in all); at the default, 1.5 GB, it never is in so
    // short a run. Feedback needs the instrumentation, so on the fuzz preset alone.
    if (_skipped("the_corpus_merges_at_its_bytes"))
    {
        return;
    }
    fuzzer::result_t result = {};
    const fuzzer::seed_t seeds[] = {{.data = reinterpret_cast<const uint8_t *>("seed"), .size = 4}};
    fuzzer::set_corpus_bytes_cap(8);
    bool ran = fuzzer::run(context->allocator, _MAGIC.target, nullptr, {seeds, 1}, _options(_MAGIC, 7, 2000, true, true, false), &result);
    fuzzer::set_corpus_bytes_cap(0);
    PYCO_SCRIPT_REQUIRE(context, ran);
    uint32_t capped = result.merges;
    core::destroy(&result.failing);
    result = {};
    PYCO_SCRIPT_REQUIRE(context, fuzzer::run(context->allocator, _MAGIC.target, nullptr, {seeds, 1}, _options(_MAGIC, 7, 2000, true, true, false), &result));
    printf("pyco-script-fuzzer-tests: the corpus merged %u times under an 8-byte cap, %u under the default\n", capped, result.merges);
    PYCO_SCRIPT_CHECK(context, capped > 0 && result.merges == 0);
    core::destroy(&result.failing);
}

void the_corpus_merges_past_its_entries_rarely(test::context_t *context)
{
    // AQ322: past its entries' cap the corpus is merged again only once it has grown by half, as at its bytes. With a
    // cap of 8 entries, planted_spread's 64 cases each add an entry a merge keeps: merged at 8, 12, 18, 27, 40 and 60
    // entries, at most 6 merges, where a cap with no such growth merges at every entry past 8, over 40 times. A count,
    // not a time. Feedback needs the instrumentation, so on the fuzz preset alone.
    if (_skipped("the_corpus_merges_past_its_entries_rarely"))
    {
        return;
    }
    const _planted_t spread = {.target = planted::planted_spread, .name = "the planted spread", .inputs = 20000};
    const uint8_t blank[1] = {};
    const fuzzer::seed_t seeds[] = {{.data = blank, .size = sizeof(blank)}};
    fuzzer::result_t result = {};
    fuzzer::set_corpus_entries_cap(8);
    bool ran = fuzzer::run(context->allocator, spread.target, nullptr, {seeds, 1}, _options(spread, 7, spread.inputs, true, true, false), &result);
    fuzzer::set_corpus_entries_cap(0);
    PYCO_SCRIPT_REQUIRE(context, ran);
    printf("pyco-script-fuzzer-tests: the planted spread's corpus: %u entries, merged %u times past an 8-entry cap\n", result.corpus, result.merges);
    PYCO_SCRIPT_CHECK(context, !result.failed && result.corpus >= 40 && result.merges >= 1 && result.merges <= 6);
    core::destroy(&result.failing);
}

void a_sleeping_input_is_not_ended(test::context_t *context)
{
    // The hang bound is the input thread's processor time (fuzzer.h, pyco-62's ruling at 10-3-2): two inputs that each
    // sleep 400 ms under a 200 ms bound run to their end, where the wall clock would have ended the process, as it
    // ended three of 10-3-2's first long runs on a machine that stalled them. The planted hang, which spins, is still
    // ended (pyco-script-fuzzer-hang-ends-its-input). No instrumentation needed, so on every preset.
    const uint8_t napping[4] = {'n', 'a', 'p', '!'};
    const fuzzer::seed_t seeds[] = {{.data = napping, .size = sizeof(napping)}};
    fuzzer::options_t options = {.seed = 1,
                                 .inputs = 2,
                                 .maximum_size = 16,
                                 .feedback = true,
                                 .compares = true,
                                 .dictionary = nullptr,
                                 .dictionary_count = 0,
                                 .structured = nullptr,
                                 .mapped_path = nullptr,
                                 .input_milliseconds = 200,
                                 .progress_every = 0,
                                 .name = "the sleeping target",
                                 .corpus_path = nullptr};
    fuzzer::result_t result = {};
    PYCO_SCRIPT_REQUIRE(context, fuzzer::run(context->allocator, _sleeps, nullptr, {seeds, 1}, options, &result));
    PYCO_SCRIPT_CHECK(context, result.inputs == 2 && !result.failed);
    core::destroy(&result.failing);
}

void a_quick_input_is_never_ended(test::context_t *context)
{
    // 300,000 inputs that return at once, under a 200 ms bound, all run to their end. The watch once read the input
    // thread's clock and then the start the input thread had stored: an input begun between the two had stored a later
    // start, the difference wrapped, and the input was ended at once, as five of 10-3-2's redo's eight processes were
    // within 35 s. A new input every few microseconds gives each of the watch's polls that chance. If the watch ends
    // one, the process ends with its line and the suite fails.
    const uint8_t quick[4] = {'q', 'u', 'i', 'k'};
    const fuzzer::seed_t seeds[] = {{.data = quick, .size = sizeof(quick)}};
    fuzzer::options_t options = {.seed = 1,
                                 .inputs = 300000,
                                 .maximum_size = 16,
                                 .feedback = true,
                                 .compares = true,
                                 .dictionary = nullptr,
                                 .dictionary_count = 0,
                                 .structured = nullptr,
                                 .mapped_path = nullptr,
                                 .input_milliseconds = 200,
                                 .progress_every = 0,
                                 .name = "the quick target",
                                 .corpus_path = nullptr};
    fuzzer::result_t result = {};
    PYCO_SCRIPT_REQUIRE(context, fuzzer::run(context->allocator, _returns, nullptr, {seeds, 1}, options, &result));
    PYCO_SCRIPT_CHECK(context, result.inputs == 300000 && !result.failed);
    core::destroy(&result.failing);
}

void an_input_begun_between_the_watchs_reads_is_not_ended(test::context_t *context)
{
    // AQ61: a_quick_input_is_never_ended met the old watch's race only when an input happened to begin between its two
    // reads. Here the seam makes that order on every poll (fuzzer.h), so a watch that subtracts a start the input
    // thread stored wraps at its first poll and ends the process. A run in which the seam arranged no race proves
    // nothing, and fails: its inputs spin a second of processor time in all, so the watch polls many times even on a
    // loaded machine (inputs that return at once once ended before its first race, under three of a table's workers).
    const uint8_t quick[4] = {'q', 'u', 'i', 'k'};
    const fuzzer::seed_t seeds[] = {{.data = quick, .size = sizeof(quick)}};
    fuzzer::options_t options = {.seed = 1,
                                 .inputs = 20000,
                                 .maximum_size = 16,
                                 .feedback = true,
                                 .compares = true,
                                 .dictionary = nullptr,
                                 .dictionary_count = 0,
                                 .structured = nullptr,
                                 .mapped_path = nullptr,
                                 .input_milliseconds = 200,
                                 .progress_every = 0,
                                 .name = "the raced target",
                                 .corpus_path = nullptr};
    fuzzer::result_t result = {};
    fuzzer::race_the_watch(true);
    bool ran = fuzzer::run(context->allocator, _spins_briefly, nullptr, {seeds, 1}, options, &result);
    uint32_t races = fuzzer::races_arranged();
    fuzzer::race_the_watch(false);
    PYCO_SCRIPT_REQUIRE(context, ran);
    printf("the raced target: %u races arranged\n", races);
    if (races == 0)
    {
        test::fail_at(context, __FILE__, __LINE__, "the seam arranged no race");
    }
    PYCO_SCRIPT_CHECK(context, result.inputs == 20000 && !result.failed);
    core::destroy(&result.failing);
}

void a_spinning_input_under_its_bound_is_not_ended(test::context_t *context)
{
    // Ten inputs that each spin 100 ms of processor time under a 400 ms bound, each across some ten of the watch's
    // polls, all run to their end: the watch's time for an input is its own reads' difference within that input, never
    // the input before it (engine.cpp). If the watch ends one, the process ends with its line and the suite fails.
    const uint8_t spinning[4] = {'s', 'p', 'i', 'n'};
    const fuzzer::seed_t seeds[] = {{.data = spinning, .size = sizeof(spinning)}};
    fuzzer::options_t options = {.seed = 1,
                                 .inputs = 10,
                                 .maximum_size = 16,
                                 .feedback = true,
                                 .compares = true,
                                 .dictionary = nullptr,
                                 .dictionary_count = 0,
                                 .structured = nullptr,
                                 .mapped_path = nullptr,
                                 .input_milliseconds = 400,
                                 .progress_every = 0,
                                 .name = "the spinning target",
                                 .corpus_path = nullptr};
    fuzzer::result_t result = {};
    PYCO_SCRIPT_REQUIRE(context, fuzzer::run(context->allocator, _spins_a_while, nullptr, {seeds, 1}, options, &result));
    PYCO_SCRIPT_CHECK(context, result.inputs == 10 && !result.failed);
    PYCO_SCRIPT_CHECK(context, result.slowest_processor_nanoseconds >= 100000000 && result.slowest_processor_nanoseconds < 400000000);
    core::destroy(&result.failing);
}
