// tests/fuzzer/self_tests.cpp - the engine held as any other code is (plans/003 10 R22): the planted target reached by
// feedback and the compares' operands, and not reached with either taken away; the dictionary held to the lexer's
// table; the merge keeping only what adds coverage; and a failing input reduced. Where the build has no
// instrumentation the cases that need it say so and check nothing more (R23).

#include "cases.h"

#include "fuzzer/fuzzer.h"
#include "fuzzer/planted.h"

#include <pyco/src/syntax/syntax.h>

#include <stdio.h>
#include <string.h>

using namespace pyco;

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
        printf("pyco-fuzzer-tests: %s: this build has no coverage instrumentation (the fuzz preset has it), so the case checks nothing more\n", name);
        return true;
    }

    // A planted target, the inputs its cases give each seed, and whether its runs have Pyco's dictionary.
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
                .name = planted.name};
    }

    // Runs a planted target on each seed: how many reached it, and the most inputs one needed.
    bool _planted_runs(test::context_t *context, const _planted_t &planted, bool feedback, bool compares, bool dictionary, uint32_t *reached, uint32_t *most)
    {
        *reached = 0;
        *most = 0;
        const uint8_t blank[8] = {};
        const fuzzer::seed_t seeds[] = {{.data = blank, .size = sizeof(blank)}};
        for (uint32_t index = 0; index < PYCO_COUNT_OF(_SEEDS); index++)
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
            printf("pyco-fuzzer-tests: %s, seed %llu, feedback %s, compares %s, dictionary %s: %s at input %u, \"Pyco\" reached to %u bytes\n", planted.name, static_cast<unsigned long long>(_SEEDS[index]), feedback ? "on" : "off", compares ? "on" : "off", dictionary ? "on" : "off",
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
    PYCO_REQUIRE(context, _planted_runs(context, _MAGIC, true, true, false, &reached, &most));
    printf("pyco-fuzzer-tests: with feedback and the compares, %u of %u seeds reached the planted target, the most inputs one needed %u of %u\n", reached, static_cast<uint32_t>(PYCO_COUNT_OF(_SEEDS)), most, PLANTED_INPUTS);
    PYCO_CHECK(context, reached == PYCO_COUNT_OF(_SEEDS));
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
    PYCO_REQUIRE(context, _planted_runs(context, _MAGIC, false, true, false, &reached, &most));
    PYCO_CHECK(context, reached == 0);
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
    PYCO_REQUIRE(context, _planted_runs(context, _MAGIC, true, false, false, &reached, &most));
    PYCO_CHECK(context, reached == 0);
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
    PYCO_REQUIRE(context, _planted_runs(context, _KEYWORD, true, true, true, &reached, &most));
    printf("pyco-fuzzer-tests: with the dictionary, %u of %u seeds reached the planted keyword, the most inputs one needed %u of %u\n", reached, static_cast<uint32_t>(PYCO_COUNT_OF(_SEEDS)), most, KEYWORD_INPUTS);
    PYCO_CHECK(context, reached == PYCO_COUNT_OF(_SEEDS));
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
    PYCO_REQUIRE(context, _planted_runs(context, _KEYWORD, true, true, false, &reached, &most));
    PYCO_CHECK(context, reached == 0);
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
            PYCO_CHECK(context, start + size <= other || other + other_size <= start);
        }
    }
    printf("pyco-fuzzer-tests: %u regions of counters, %u counters\n", fuzzer::region_count(), total);
    PYCO_CHECK(context, total == fuzzer::counter_count());
}

void the_dictionary_is_the_token_tables(test::context_t *context)
{
    // R18: every token the lexer spells in backquotes is a word, without them, and nothing else is.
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
        PYCO_CHECK(context, found);
        spelled++;
    }
    PYCO_CHECK(context, count == spelled && count > 40);
}

void a_merge_keeps_what_adds_coverage(test::context_t *context)
{
    // Three entries of the planted target, the second a copy of the first: the merge keeps the first and the third,
    // which reaches a byte further, and drops the copy, which adds nothing once the first is in.
    if (_skipped("a_merge_keeps_what_adds_coverage"))
    {
        return;
    }
    const uint8_t first[8] = {'P', 0, 0, 0, 0, 0, 0, 0};
    const uint8_t copy[8] = {'P', 0, 0, 0, 0, 0, 0, 0};
    const uint8_t further[9] = {'P', 'y', 0, 0, 0, 0, 0, 0, 0};
    const fuzzer::seed_t entries[] = {{.data = first, .size = sizeof(first)}, {.data = copy, .size = sizeof(copy)}, {.data = further, .size = sizeof(further)}};
    core::array_t<uint32_t> kept = {.allocator = context->allocator};
    PYCO_REQUIRE(context, fuzzer::merge(context->allocator, planted::planted_magic, nullptr, {entries, 3}, &kept));
    PYCO_CHECK(context, kept.count == 2 && kept.data[0] == 0 && kept.data[1] == 2);
    core::destroy(&kept);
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
    PYCO_REQUIRE(context, fuzzer::reduce(context->allocator, reinterpret_cast<const uint8_t *>(input), sizeof(input) - 1, _holds_pattern, nullptr, &reduced));
    PYCO_CHECK(context, reduced.count == 5 && memcmp(reduced.data, "PYCO!", 5) == 0);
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
            printf("pyco-fuzzer-tests: calibration: seed %u %s in %u inputs\n", seed, ran ? "did not reach its target" : "could not run", CALIBRATION_INPUTS);
            core::destroy(&needed);
            return 1;
        }
        printf("pyco-fuzzer-tests: calibration: seed %u needed %u inputs\n", seed, result.found_at + 1);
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
    printf("pyco-fuzzer-tests: calibration of %s over %u seeds: median %u, most %u, so %s = 5 * %u = %u (now %u)\n", planted.name, seeds, median, most, constant, most, 5 * most, planted.inputs);
    core::destroy(&needed);
    return 0;
}
