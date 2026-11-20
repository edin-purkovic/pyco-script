// tools/exhaustive.cpp - pyco-script-exhaustive: a correctly rounded float32 function of core (core/math_float32.cpp)
// against the reference (tests/reference) over every float32 input, or a range of them, every `--step=N`th (plans/005-
// data 09 R3, Q7, R21). `all` in a function's place runs each of the eleven in turn.
// - **The full run** judges the float64 evaluation alone (R21): each input it decides must give the reference's
//   nearest, a NaN alike with any NaN and nothing else alike, and the reference must decide every input. It prints each
//   differing input, a `row` line for each undecided input with the reference's result (exhaustive.py's `tables` writes
//   math_exceptions.inc from them), a progress line for each sixteenth of the range, and last a verdict with the
//   undecided count; it does not judge the table, so filling one leaves its result standing.
// - **The rows run** (`--rows`, milliseconds) holds the table: strictly ascending by input; each row's input left
//   undecided by the evaluation; `core::math_float32` of it the reference's nearest (the search through the table);
//   with `--undecided=N`, the full run's count (exhaustive.py's run), its rows exactly N.
// Each exits 0 only when held. ctest runs the rows run of `all` and a step through every function on every preset, so
// the search and the evaluation run on debug and sanitize too (AQ312).
// atan2 and pow (R2: under one unit in the last place, not correctly rounded) take the sampled form in place of every
// input: every pair of the two arguments' biased exponents (0 to 255) and signs, `--samples=N` significand pairs each
// (16), and every pair of a set of special values (zeros, ones, halves, twos, threes, infinities, NaN, the largest and
// least, each sign) whole; each result must be the reference's toward zero or away from zero, which bracket every value
// under one unit (an exact result's three alike), a NaN alike with any NaN, and infinity alone where the exact result
// is 2^128 or more.
// Usage: pyco-script-exhaustive <function>|all [--threads=N] [--first=HEX] [--last=HEX] [--step=N]
//        pyco-script-exhaustive <function>|all --rows [--undecided=N]
//        pyco-script-exhaustive atan2|pow [--threads=N] [--samples=N]

#include "reference/reference.h"

#include <pyco-script/src/core/float_environment.h>
#include <pyco-script/src/internal.h>

#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

using namespace pyco_script;

namespace
{
    struct part_t
    {
        core::math_function_t function;
        reference::function_t reference_function;
        uint64_t first; // the part's first input
        uint64_t count; // its inputs, `step` apart
        uint64_t step;
        uint32_t index;
        // Results.
        uint64_t inputs;
        uint64_t differing;
        uint64_t undecided;
        uint32_t highest_fraction;
        bool reference_undecided;
    };

    time_t _began = 0;

    bool _nan32(uint32_t bits)
    {
        return (bits & 0x7FFFFFFFu) > 0x7F800000u;
    }

    void *_run(void *argument)
    {
        part_t *part = static_cast<part_t *>(argument);
        core::float_environment_t entered = core::enter_float_environment();
        reference::context_t *context = reference::make_context();
        uint64_t sixteenth = part->count / 16 + 1;
        for (uint64_t taken = 0; taken < part->count; taken++)
        {
            uint32_t input = static_cast<uint32_t>(part->first + taken * part->step);
            bool decided = false;
            uint32_t library = static_cast<uint32_t>(core::to_bits(core::math_float32(part->function, core::float32_of(input), &decided)));
            reference::outcome_t outcome =
                reference::evaluate(context, part->reference_function, reference::format_t::float32, reference::mode_t::nearest, input, 0);
            part->inputs++;
            part->highest_fraction = outcome.fraction_bits > part->highest_fraction ? outcome.fraction_bits : part->highest_fraction;
            if (!outcome.decided)
            {
                part->reference_undecided = true;
                printf("reference undecided at 0x%08X\n", input);
                continue;
            }
            uint32_t expected = static_cast<uint32_t>(outcome.bits);
            if (!decided)
            {
                part->undecided++;
                printf("row 0x%08Xu 0x%08Xu\n", input, expected);
            }
            else if (library != expected && !(_nan32(library) && _nan32(expected)))
            {
                part->differing++;
                if (part->differing <= 50)
                {
                    printf("differs at 0x%08X: 0x%08X, the reference's 0x%08X\n", input, library, expected);
                }
            }
            if ((taken + 1) % sixteenth == 0)
            {
                printf("progress: part %u, %llu of %llu inputs, %ld s\n", part->index, static_cast<unsigned long long>(taken + 1),
                       static_cast<unsigned long long>(part->count), static_cast<long>(time(nullptr) - _began));
                fflush(stdout);
            }
        }
        reference::free_context(context);
        core::leave_float_environment(entered);
        return nullptr;
    }

    // ---- atan2 and pow, sampled (R2) --------------------------------------------------------------------------------
    struct pairs_t
    {
        bool pow;
        uint32_t first_exponent; // the first argument's biased exponents this part takes
        uint32_t last_exponent;
        uint32_t samples;
        uint64_t seed;
        uint64_t pairs;
        uint64_t outside;
        uint64_t not_nearest;
        bool reference_undecided;
    };

    const uint32_t SPECIALS[] = {0x00000000u, 0x3F800000u, 0x3F000000u, 0x40000000u, 0x40400000u, 0x7F800000u, 0x7FC00000u, 0x7F7FFFFFu,
                                 0x00000001u, 0x00800000u, 0x3F7FFFFFu, 0x3F800001u, 0x4B000001u, 0x4B800000u};

    uint64_t _next(uint64_t *state)
    {
        *state += 0x9E3779B97F4A7C15ull;
        uint64_t z = *state;
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
        return z ^ (z >> 31);
    }

    void _pair(reference::context_t *context, pairs_t *part, uint32_t x, uint32_t y)
    {
        float32_t a = core::float32_of(x);
        float32_t b = core::float32_of(y);
        uint32_t library = static_cast<uint32_t>(core::to_bits(part->pow ? core::math_pow_float32(a, b) : core::math_atan2_float32(a, b)));
        reference::function_t function = part->pow ? reference::function_t::pow : reference::function_t::atan2;
        reference::outcome_t low = reference::evaluate(context, function, reference::format_t::float32, reference::mode_t::toward_zero, x, y);
        reference::outcome_t high = reference::evaluate(context, function, reference::format_t::float32, reference::mode_t::away_from_zero, x, y);
        reference::outcome_t nearest = reference::evaluate(context, function, reference::format_t::float32, reference::mode_t::nearest, x, y);
        part->pairs++;
        if (!low.decided || !high.decided || !nearest.decided)
        {
            part->reference_undecided = true;
            printf("reference undecided at (0x%08X, 0x%08X)\n", x, y);
            return;
        }
        bool nan = _nan32(library);
        bool within = nan ? _nan32(static_cast<uint32_t>(nearest.bits)) : (library == low.bits || library == high.bits);
        // The largest finite value is within one unit only while the exact result is under 2^128, a unit past it;
        // from there infinity alone is (09-2's open item, the auditor's bracket). The reference in float64 toward zero
        // decides it exactly, 2^128 being a float64: its result is 2^128 or more exactly when the exact one is.
        if (within && (library & 0x7FFFFFFFu) == 0x7F7FFFFFu && (high.bits & 0x7FFFFFFFu) == 0x7F800000u)
        {
            uint64_t wide_x = core::to_bits(static_cast<float64_t>(a));
            uint64_t wide_y = core::to_bits(static_cast<float64_t>(b));
            reference::outcome_t wide = reference::evaluate(context, function, reference::format_t::float64, reference::mode_t::toward_zero, wide_x, wide_y);
            if (!wide.decided)
            {
                part->reference_undecided = true;
                printf("reference undecided at (0x%08X, 0x%08X) in float64\n", x, y);
                return;
            }
            within = (wide.bits & 0x7FFFFFFFFFFFFFFFull) < 0x47F0000000000000ull; // 2^128
        }
        if (!within)
        {
            part->outside++;
            if (part->outside <= 50)
            {
                printf("outside one unit at (0x%08X, 0x%08X): 0x%08X, the reference's 0x%08llX to 0x%08llX\n", x, y, library,
                       static_cast<unsigned long long>(low.bits), static_cast<unsigned long long>(high.bits));
            }
        }
        else if (!nan && library != nearest.bits)
        {
            part->not_nearest++;
        }
    }

    void *_run_pairs(void *argument)
    {
        pairs_t *part = static_cast<pairs_t *>(argument);
        core::float_environment_t entered = core::enter_float_environment();
        reference::context_t *context = reference::make_context();
        uint64_t state = part->seed;
        for (uint32_t first = part->first_exponent; first <= part->last_exponent; first++)
        {
            for (uint32_t second = 0; second < 256; second++)
            {
                for (uint32_t sample = 0; sample < part->samples; sample++)
                {
                    uint64_t random = _next(&state);
                    uint32_t x = (static_cast<uint32_t>(random & 1) << 31) | (first << 23) | static_cast<uint32_t>((random >> 1) & 0x7FFFFF);
                    uint32_t y = (static_cast<uint32_t>((random >> 24) & 1) << 31) | (second << 23) | static_cast<uint32_t>((random >> 25) & 0x7FFFFF);
                    _pair(context, part, x, y);
                }
            }
        }
        if (part->first_exponent == 0)
        {
            for (uint32_t x : SPECIALS)
            {
                for (uint32_t y : SPECIALS)
                {
                    for (uint32_t signs = 0; signs < 4; signs++)
                    {
                        _pair(context, part, x | ((signs & 1) << 31), y | ((signs >> 1) << 31));
                    }
                }
            }
        }
        reference::free_context(context);
        core::leave_float_environment(entered);
        return nullptr;
    }

    int _sampled(bool pow, uint32_t threads, uint32_t samples)
    {
        pairs_t parts[16] = {};
        pthread_t handles[16];
        pthread_attr_t attributes;
        pthread_attr_init(&attributes);
        pthread_attr_setstacksize(&attributes, 16u << 20);
        for (uint32_t index = 0; index < threads; index++)
        {
            parts[index].pow = pow;
            parts[index].first_exponent = 256 * index / threads;
            parts[index].last_exponent = 256 * (index + 1) / threads - 1;
            parts[index].samples = samples;
            parts[index].seed = 0x5059434F00000000ull + index;
            if (pthread_create(&handles[index], &attributes, _run_pairs, &parts[index]) != 0)
            {
                printf("pyco-script-exhaustive: a thread could not start\n");
                return 1;
            }
        }
        pairs_t sum = {};
        for (uint32_t index = 0; index < threads; index++)
        {
            pthread_join(handles[index], nullptr);
            sum.pairs += parts[index].pairs;
            sum.outside += parts[index].outside;
            sum.not_nearest += parts[index].not_nearest;
            sum.reference_undecided = sum.reference_undecided || parts[index].reference_undecided;
        }
        bool held = sum.outside == 0 && !sum.reference_undecided;
        printf("pyco-script-exhaustive: %s: %llu pairs (every exponent pair and sign, %u samples each, and the specials), %llu outside one unit, "
               "%llu not the nearest; %ld s: %s\n",
               pow ? "pow" : "atan2", static_cast<unsigned long long>(sum.pairs), samples, static_cast<unsigned long long>(sum.outside),
               static_cast<unsigned long long>(sum.not_nearest), static_cast<long>(time(nullptr) - _began), held ? "held" : "NOT HELD");
        return held ? 0 : 1;
    }

    // ---- the rows run (R21) ------------------------------------------------------------------------------------
    int _rows(core::math_function_t function, reference::function_t reference_function, const char *name, int64_t undecided)
    {
        core::float_environment_t entered = core::enter_float_environment();
        reference::context_t *context = reference::make_context();
        uint32_t count = 0;
        const core::math_exception_t *table = core::math_float32_table(function, &count);
        uint32_t not_ascending = 0;
        uint32_t decided_rows = 0;
        uint32_t wrong = 0;
        bool reference_undecided = false;
        for (uint32_t index = 0; index < count; index++)
        {
            uint32_t input = table[index].input;
            if (index > 0 && table[index - 1].input >= input)
            {
                not_ascending++;
                printf("not ascending at row %u: 0x%08X after 0x%08X\n", index, input, table[index - 1].input);
            }
            bool decided = false;
            uint32_t library = static_cast<uint32_t>(core::to_bits(core::math_float32(function, core::float32_of(input), &decided)));
            if (decided)
            {
                decided_rows++;
                printf("decided by the evaluation at row %u: 0x%08X\n", index, input);
            }
            reference::outcome_t outcome = reference::evaluate(context, reference_function, reference::format_t::float32, reference::mode_t::nearest, input, 0);
            if (!outcome.decided)
            {
                reference_undecided = true;
                printf("reference undecided at 0x%08X\n", input);
                continue;
            }
            if (library != static_cast<uint32_t>(outcome.bits) || table[index].result != static_cast<uint32_t>(outcome.bits))
            {
                wrong++;
                printf("not the reference's at row %u: 0x%08X gives 0x%08X, its row 0x%08X, the reference's 0x%08llX\n", index, input, library,
                       table[index].result, static_cast<unsigned long long>(outcome.bits));
            }
        }
        reference::free_context(context);
        core::leave_float_environment(entered);
        bool held = not_ascending == 0 && decided_rows == 0 && wrong == 0 && !reference_undecided && (undecided < 0 || count == undecided);
        char counted[64];
        snprintf(counted, sizeof(counted), undecided < 0 ? "the count not judged" : "%lld undecided by the full run", static_cast<long long>(undecided));
        printf("pyco-script-exhaustive: %s rows: %u rows, %s; %u not ascending, %u decided by the evaluation, %u not the reference's; %ld s: %s\n", name,
               count, counted, not_ascending, decided_rows, wrong, static_cast<long>(time(nullptr) - _began), held ? "held" : "NOT HELD");
        return held ? 0 : 1;
    }

    // ---- the full run (R21): the evaluation alone ---------------------------------------------------------------
    int _full(core::math_function_t function, reference::function_t reference_function, const char *name, uint32_t threads, uint64_t first,
              uint64_t last, uint64_t step)
    {
        part_t parts[16] = {};
        pthread_t handles[16];
        uint64_t total = (last - first) / step + 1;
        // A thread's stack holds the reference's balls (some tens of kilobytes deep): 16 MB each.
        pthread_attr_t attributes;
        pthread_attr_init(&attributes);
        pthread_attr_setstacksize(&attributes, 16u << 20);
        for (uint32_t index = 0; index < threads; index++)
        {
            uint64_t low = total * index / threads;
            parts[index].function = function;
            parts[index].reference_function = reference_function;
            parts[index].first = first + low * step;
            parts[index].count = total * (index + 1) / threads - low;
            parts[index].step = step;
            parts[index].index = index;
            if (pthread_create(&handles[index], &attributes, _run, &parts[index]) != 0)
            {
                printf("pyco-script-exhaustive: a thread could not start\n");
                return 1;
            }
        }
        part_t sum = {};
        for (uint32_t index = 0; index < threads; index++)
        {
            pthread_join(handles[index], nullptr);
            sum.inputs += parts[index].inputs;
            sum.differing += parts[index].differing;
            sum.undecided += parts[index].undecided;
            sum.highest_fraction = parts[index].highest_fraction > sum.highest_fraction ? parts[index].highest_fraction : sum.highest_fraction;
            sum.reference_undecided = sum.reference_undecided || parts[index].reference_undecided;
        }
        char what[64];
        snprintf(what, sizeof(what), first == 0 && last == 0xFFFFFFFFull && step == 1 ? "every float32" : "a range, every %llu",
                 static_cast<unsigned long long>(step));
        bool held = sum.differing == 0 && !sum.reference_undecided;
        printf("pyco-script-exhaustive: %s: %llu inputs (%s), %llu differing where decided, %llu undecided; the reference at most %u fraction bits; "
               "%ld s: %s\n",
               name, static_cast<unsigned long long>(sum.inputs), what, static_cast<unsigned long long>(sum.differing),
               static_cast<unsigned long long>(sum.undecided), sum.highest_fraction, static_cast<long>(time(nullptr) - _began), held ? "held" : "NOT HELD");
        fflush(stdout);
        return held ? 0 : 1;
    }

    struct named_t
    {
        const char *name;
        core::math_function_t function;
        reference::function_t reference_function;
    };

    const named_t FUNCTIONS[] = {
        {"sin", core::math_function_t::sin, reference::function_t::sin},       {"cos", core::math_function_t::cos, reference::function_t::cos},
        {"tan", core::math_function_t::tan, reference::function_t::tan},       {"asin", core::math_function_t::asin, reference::function_t::asin},
        {"acos", core::math_function_t::acos, reference::function_t::acos},    {"atan", core::math_function_t::atan, reference::function_t::atan},
        {"exp", core::math_function_t::exp, reference::function_t::exp},       {"exp2", core::math_function_t::exp2, reference::function_t::exp2},
        {"log", core::math_function_t::log, reference::function_t::log},       {"log2", core::math_function_t::log2, reference::function_t::log2},
        {"log10", core::math_function_t::log10, reference::function_t::log10},
    };
} // namespace

int main(int argument_count, char **arguments)
{
    if (argument_count < 2)
    {
        fprintf(stderr, "usage: pyco-script-exhaustive <function>|all [--threads=N] [--first=HEX] [--last=HEX] [--step=N] [--samples=N] "
                        "[--rows [--undecided=N]]\n");
        return 2;
    }
    bool sampled = strcmp(arguments[1], "atan2") == 0 || strcmp(arguments[1], "pow") == 0;
    bool all = strcmp(arguments[1], "all") == 0;
    const named_t *named = nullptr;
    for (const named_t &candidate : FUNCTIONS)
    {
        if (strcmp(candidate.name, arguments[1]) == 0)
        {
            named = &candidate;
        }
    }
    if (named == nullptr && !sampled && !all)
    {
        fprintf(stderr, "pyco-script-exhaustive: no correctly rounded function `%s`\n", arguments[1]);
        return 2;
    }
    uint32_t threads = 4;
    uint64_t first = 0;
    uint64_t last = 0xFFFFFFFFull;
    uint64_t step = 1;
    uint32_t samples = 16;
    bool rows = false;
    int64_t undecided = -1;
    for (int index = 2; index < argument_count; index++)
    {
        if (strncmp(arguments[index], "--threads=", 10) == 0)
        {
            threads = static_cast<uint32_t>(strtoul(arguments[index] + 10, nullptr, 10));
        }
        else if (strncmp(arguments[index], "--first=", 8) == 0)
        {
            first = strtoull(arguments[index] + 8, nullptr, 16);
        }
        else if (strncmp(arguments[index], "--last=", 7) == 0)
        {
            last = strtoull(arguments[index] + 7, nullptr, 16);
        }
        else if (strncmp(arguments[index], "--step=", 7) == 0)
        {
            step = strtoull(arguments[index] + 7, nullptr, 10);
        }
        else if (strcmp(arguments[index], "--rows") == 0)
        {
            rows = true;
        }
        else if (strncmp(arguments[index], "--undecided=", 12) == 0)
        {
            undecided = static_cast<int64_t>(strtoull(arguments[index] + 12, nullptr, 10));
        }
        else if (strncmp(arguments[index], "--samples=", 10) == 0)
        {
            samples = static_cast<uint32_t>(strtoul(arguments[index] + 10, nullptr, 10));
        }
        else
        {
            fprintf(stderr, "pyco-script-exhaustive: unknown argument %s\n", arguments[index]);
            return 2;
        }
    }
    if (threads == 0 || threads > 16 || first > last || last > 0xFFFFFFFFull || step == 0 || samples == 0)
    {
        fprintf(stderr, "pyco-script-exhaustive: 1 to 16 threads, first <= last <= FFFFFFFF, a step and samples above 0\n");
        return 2;
    }
    if ((undecided >= 0 && (!rows || all)) || (rows && sampled))
    {
        fprintf(stderr, "pyco-script-exhaustive: --undecided=N (the full run's count) takes --rows and one correctly rounded function\n");
        return 2;
    }
    _began = time(nullptr);
    if (sampled)
    {
        return _sampled(strcmp(arguments[1], "pow") == 0, threads, samples);
    }
    int status = 0;
    for (const named_t &candidate : FUNCTIONS)
    {
        if (all || &candidate == named)
        {
            int ran = rows ? _rows(candidate.function, candidate.reference_function, candidate.name, undecided)
                           : _full(candidate.function, candidate.reference_function, candidate.name, threads, first, last, step);
            status = ran != 0 ? ran : status;
        }
    }
    return status;
}
