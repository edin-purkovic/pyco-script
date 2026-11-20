// tools/math_measure.cpp - pyco-script-math-measure: each float64 transcendental's results against the reference
// (plans/005-data 09-3, R10, R22, R24, AQ317), on the inputs tools/math_inputs.h lists and the auditor's lines
// (math_auditor_lines.inc). Each result is judged three ways, and any one failing fails the run:
// - **the bracket:** its bits are the reference's toward zero or away from zero (the exact result's two neighbours, or
//   one value when it is exact), a NaN alike with any NaN;
// - **past the range:** infinity alone where the exact result is 2^1024 or more, read as f - MAX >= 2^971 by the rest;
// - **the bound:** its error, f - result in units of the exact result's ulp (the reference's rest at that ulp's scale,
//   so a subnormal result's is not cut to whole units), under the function's written bound (0.76 for exp and exp2, and
//   0.80 for pow, below 2^-1022).
// It prints each failure, then a line a function with its count and its largest error and input, and last `held` or
// `NOT HELD`; it exits 0 only when held, and a run that judged no input is not held (AQ320).
// `--results=<file>` judges U2's file instead (docs/language/21-math-results.txt): each line's result by the same three
// tests, the float32 atan2 and pow lines by the reference's float32 bracket and infinity alone from 2^128, so every
// line of the file is under one unit in the last place.
// Usage: pyco-script-math-measure [--samples=N] [--near-one=N] [--seed=N] [--function=NAME] [--no-auditor]
//        pyco-script-math-measure --results=<file>
//   --samples=N: N draws a binade, 2048 N over the live range, 2 N next to 1 at each k and sign (2 by default);
//   --near-one=N, after it, sets the last alone.

#include "math_inputs.h"
#include "reference/reference.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

using namespace pyco_script;

namespace
{
    struct math_line_t
    {
        const char *function;
        uint64_t x;
        uint64_t y;
    };

#include "math_auditor_lines.inc"

    struct tally_t
    {
        uint64_t inputs;
        uint64_t failing;
        double largest;
        uint64_t largest_x;
        uint64_t largest_y;
        double largest_subnormal;
        uint64_t subnormal_x;
        uint64_t subnormal_y;
    };

    constexpr uint64_t MAGNITUDE = 0x7FFFFFFFFFFFFFFFull;
    constexpr uint64_t INFINITE = 0x7FF0000000000000ull;

    bool _nan(uint64_t bits)
    {
        return (bits & MAGNITUDE) > INFINITE;
    }

    // The exponent of a finite float64's ulp (the subnormal unit's, -1074, below 2^-1022).
    int32_t _unit_exponent(uint64_t bits)
    {
        int32_t field = static_cast<int32_t>((bits >> 52) & 0x7FF);
        return field == 0 ? -1074 : field - 1075;
    }

    double _library(const math_inputs::function_row_t &row, uint64_t x, uint64_t y)
    {
        double a = math_inputs::value(x);
        double b = math_inputs::value(y);
        if (row.function == core::math_function_t::atan2)
        {
            return core::math_atan2_float64(a, b);
        }
        if (row.function == core::math_function_t::pow)
        {
            return core::math_pow_float64(a, b);
        }
        return core::math_float64(row.function, a);
    }

    void _failed(tally_t *tally, const char *what, const math_inputs::function_row_t &row, uint64_t x, uint64_t y, uint64_t result)
    {
        tally->failing++;
        if (tally->failing <= 20)
        {
            printf("%s %s %016llx %016llx: %016llx\n", what, row.name, static_cast<unsigned long long>(x), static_cast<unsigned long long>(y),
                   static_cast<unsigned long long>(result));
        }
    }

    // One result judged by the three tests; its error counted toward the largest.
    void _judge(reference::context_t *context, const math_inputs::function_row_t &row, reference::function_t function, uint64_t x, uint64_t y,
                uint64_t result, tally_t *tally)
    {
        uint64_t second = row.pair ? y : 0;
        reference::outcome_t low = reference::evaluate(context, function, reference::format_t::float64, reference::mode_t::toward_zero, x, second);
        reference::outcome_t high = reference::evaluate(context, function, reference::format_t::float64, reference::mode_t::away_from_zero, x, second);
        tally->inputs++;
        if (!low.decided || !high.decided)
        {
            _failed(tally, "UNDECIDED", row, x, y, result);
            return;
        }
        bool nan = _nan(low.bits);
        bool inside = nan ? _nan(result) : (result == low.bits || result == high.bits);
        if (inside && !nan && (low.bits & MAGNITUDE) == 0x7FEFFFFFFFFFFFFFull && (high.bits & MAGNITUDE) == INFINITE && result == low.bits)
        {
            // MAX is within one unit only while f - MAX is under 2^971, one unit of MAX.
            reference::outcome_t past = reference::evaluate_rest(context, function, x, second, low.bits, 0);
            double rest = past.decided ? math_inputs::value(past.bits & MAGNITUDE) : 0.0;
            inside = past.decided && rest < math_inputs::value(0x7CA0000000000000ull); // 2^971, by its bits
        }
        if (!inside)
        {
            _failed(tally, "OUTSIDE", row, x, y, result);
            return;
        }
        if (nan || low.bits == high.bits || (result & MAGNITUDE) == INFINITE)
        {
            return; // exact, or no unit to measure in
        }
        reference::outcome_t rest = reference::evaluate_rest(context, function, x, second, result, -_unit_exponent(low.bits));
        if (!rest.decided)
        {
            _failed(tally, "UNDECIDED REST", row, x, y, result);
            return;
        }
        double error = math_inputs::value(rest.bits & MAGNITUDE);
        bool subnormal = (low.bits & INFINITE) == 0;
        if (error > (subnormal ? row.bound_subnormal : row.bound))
        {
            _failed(tally, "PAST THE BOUND", row, x, y, result);
            printf("  %.4f ulp\n", error);
        }
        double *largest = subnormal ? &tally->largest_subnormal : &tally->largest;
        if (error > *largest)
        {
            *largest = error;
            (subnormal ? tally->subnormal_x : tally->largest_x) = x;
            (subnormal ? tally->subnormal_y : tally->largest_y) = y;
        }
    }

    void _report(const math_inputs::function_row_t &row, const tally_t &tally)
    {
        printf("pyco-script-math-measure: %s: %llu inputs, %llu failing; the largest error %.4f ulp at %016llx %016llx", row.name,
               static_cast<unsigned long long>(tally.inputs), static_cast<unsigned long long>(tally.failing), tally.largest,
               static_cast<unsigned long long>(tally.largest_x), static_cast<unsigned long long>(tally.largest_y));
        if (tally.largest_subnormal > 0)
        {
            printf(", below 2^-1022 %.4f ulp at %016llx %016llx", tally.largest_subnormal, static_cast<unsigned long long>(tally.subnormal_x),
                   static_cast<unsigned long long>(tally.subnormal_y));
        }
        printf("\n");
        fflush(stdout);
    }

    bool _row_named(const char *name, uint32_t *index)
    {
        for (uint32_t candidate = 0; candidate < math_inputs::FUNCTION_COUNT; candidate++)
        {
            if (strcmp(math_inputs::FUNCTIONS[candidate].name, name) == 0)
            {
                *index = candidate;
                return true;
            }
        }
        return false;
    }

    // A float32 atan2 or pow line of U2's file: within the reference's float32 bracket, and infinity alone from 2^128
    // (the float64 reference toward zero decides it exactly, 2^128 being a float64).
    bool _judge32(reference::context_t *context, bool pow, uint32_t x, uint32_t y, uint32_t result)
    {
        reference::function_t function = pow ? reference::function_t::pow : reference::function_t::atan2;
        reference::outcome_t low = reference::evaluate(context, function, reference::format_t::float32, reference::mode_t::toward_zero, x, y);
        reference::outcome_t high = reference::evaluate(context, function, reference::format_t::float32, reference::mode_t::away_from_zero, x, y);
        if (!low.decided || !high.decided)
        {
            return false;
        }
        bool nan = (low.bits & 0x7FFFFFFFu) > 0x7F800000u;
        if (nan)
        {
            return (result & 0x7FFFFFFFu) > 0x7F800000u;
        }
        if (result != low.bits && result != high.bits)
        {
            return false;
        }
        if ((result & 0x7FFFFFFFu) == 0x7F7FFFFFu && (high.bits & 0x7FFFFFFFu) == 0x7F800000u)
        {
            uint64_t wide_x = core::bits_of(static_cast<float64_t>(core::float32_of(x)));
            uint64_t wide_y = core::bits_of(static_cast<float64_t>(core::float32_of(y)));
            reference::outcome_t wide = reference::evaluate(context, function, reference::format_t::float64, reference::mode_t::toward_zero, wide_x, wide_y);
            return wide.decided && (wide.bits & MAGNITUDE) < 0x47F0000000000000ull;
        }
        return true;
    }

    // U2's file, each line judged: `<function> <x> [<y>] <result>`, `#` a comment.
    int _results(reference::context_t *context, const char *path)
    {
        FILE *file = fopen(path, "r");
        if (file == nullptr)
        {
            printf("pyco-script-math-measure: %s cannot be read\n", path);
            return 1;
        }
        tally_t tallies[math_inputs::FUNCTION_COUNT] = {};
        uint64_t lines32 = 0;
        uint64_t failing32 = 0;
        uint64_t malformed = 0;
        char line[256];
        while (fgets(line, sizeof(line), file) != nullptr)
        {
            if (line[0] == '#' || line[0] == '\n')
            {
                continue;
            }
            char name[32] = {};
            unsigned long long values[3] = {};
            int read = sscanf(line, "%31s %llx %llx %llx", name, &values[0], &values[1], &values[2]);
            bool float32 = strcmp(name, "atan2_float32") == 0 || strcmp(name, "pow_float32") == 0;
            uint32_t index = 0;
            if (float32 && read == 4)
            {
                lines32++;
                if (!_judge32(context, name[0] == 'p', static_cast<uint32_t>(values[0]), static_cast<uint32_t>(values[1]), static_cast<uint32_t>(values[2])))
                {
                    failing32++;
                    printf("OUTSIDE %s", line);
                }
                continue;
            }
            if (!_row_named(name, &index) || read != (math_inputs::FUNCTIONS[index].pair ? 4 : 3))
            {
                malformed++;
                printf("MALFORMED %s", line);
                continue;
            }
            const math_inputs::function_row_t &row = math_inputs::FUNCTIONS[index];
            reference::function_t function = reference::function_t::sqrt;
            reference::function_named(row.name, &function);
            _judge(context, row, function, values[0], row.pair ? values[1] : 0, row.pair ? values[2] : values[1], &tallies[index]);
        }
        fclose(file);
        uint64_t failing = failing32 + malformed;
        for (uint32_t index = 0; index < math_inputs::FUNCTION_COUNT; index++)
        {
            _report(math_inputs::FUNCTIONS[index], tallies[index]);
            failing += tallies[index].failing;
        }
        printf("pyco-script-math-measure: float32 atan2 and pow: %llu lines, %llu outside the bracket\n", static_cast<unsigned long long>(lines32),
               static_cast<unsigned long long>(failing32));
        uint64_t judged = lines32;
        for (uint32_t index = 0; index < math_inputs::FUNCTION_COUNT; index++)
        {
            judged += tallies[index].inputs;
        }
        bool held = failing == 0 && judged > 0; // AQ320: a file of no line judged nothing
        printf("pyco-script-math-measure: %s: %llu lines judged, %llu malformed; %s\n", path, static_cast<unsigned long long>(judged),
               static_cast<unsigned long long>(malformed), held ? "held" : "NOT HELD");
        return held ? 0 : 1;
    }
} // namespace

int main(int argument_count, char **arguments)
{
    math_inputs::shape_t shape = {.binade_samples = 2, .range_samples = 4096, .near_one_per_k = 4, .seed = 9033};
    const char *only = nullptr;
    const char *results = nullptr;
    bool auditor = true;
    for (int index = 1; index < argument_count; index++)
    {
        const char *argument = arguments[index];
        if (strncmp(argument, "--samples=", 10) == 0)
        {
            uint32_t samples = static_cast<uint32_t>(strtoul(argument + 10, nullptr, 10));
            shape.binade_samples = samples;
            shape.range_samples = 2048 * samples;
            shape.near_one_per_k = 2 * samples;
        }
        else if (strncmp(argument, "--near-one=", 11) == 0)
        {
            shape.near_one_per_k = static_cast<uint32_t>(strtoul(argument + 11, nullptr, 10));
        }
        else if (strncmp(argument, "--seed=", 7) == 0)
        {
            shape.seed = strtoull(argument + 7, nullptr, 10);
        }
        else if (strncmp(argument, "--function=", 11) == 0)
        {
            only = argument + 11;
        }
        else if (strncmp(argument, "--results=", 10) == 0)
        {
            results = argument + 10;
        }
        else if (strcmp(argument, "--no-auditor") == 0)
        {
            auditor = false;
        }
        else
        {
            printf("usage: pyco-script-math-measure [--samples=N] [--near-one=N] [--seed=N] [--function=NAME] [--no-auditor] | --results=<file>\n");
            return 2;
        }
    }
    core::float_environment_t entered = core::enter_float_environment();
    reference::context_t *context = reference::make_context();
    int status = 0;
    if (results != nullptr)
    {
        status = _results(context, results);
    }
    else
    {
        printf("pyco-script-math-measure: %u draws a binade, %u over the live range, %u next to 1 at each k and sign, seed %llu\n", shape.binade_samples,
               shape.range_samples, shape.near_one_per_k, static_cast<unsigned long long>(shape.seed));
        uint64_t failing = 0;
        uint64_t judged = 0;
        uint32_t unknown = 0;
        if (only != nullptr && !_row_named(only, &unknown))
        {
            printf("pyco-script-math-measure: no function %s (AQ320: a name no row has is a usage error)\n", only);
            reference::free_context(context);
            core::leave_float_environment(entered);
            return 2;
        }
        for (uint32_t index = 0; index < math_inputs::FUNCTION_COUNT; index++)
        {
            const math_inputs::function_row_t &row = math_inputs::FUNCTIONS[index];
            if (only != nullptr && strcmp(only, row.name) != 0)
            {
                continue;
            }
            reference::function_t function = reference::function_t::sqrt;
            reference::function_named(row.name, &function);
            math_inputs::list_t list = {};
            math_inputs::build(index, shape, &list);
            for (uint32_t line = 0; auditor && line < sizeof(MATH64_AUDITOR_LINES) / sizeof(MATH64_AUDITOR_LINES[0]); line++)
            {
                if (strcmp(MATH64_AUDITOR_LINES[line].function, row.name) == 0)
                {
                    math_inputs::add(&list, MATH64_AUDITOR_LINES[line].x, MATH64_AUDITOR_LINES[line].y);
                }
            }
            tally_t tally = {};
            for (uint32_t input = 0; input < list.count; input++)
            {
                uint64_t x = list.data[input].x;
                uint64_t y = list.data[input].y;
                _judge(context, row, function, x, y, core::bits_of(_library(row, x, y)), &tally);
            }
            _report(row, tally);
            failing += tally.failing;
            judged += tally.inputs;
            math_inputs::destroy(&list);
        }
        bool held = failing == 0 && judged > 0; // AQ320: a run that judged no input holds nothing
        printf("pyco-script-math-measure: %llu inputs judged; %s\n", static_cast<unsigned long long>(judged), held ? "held" : "NOT HELD");
        status = held ? 0 : 1;
    }
    reference::free_context(context);
    core::leave_float_environment(entered);
    return status;
}
