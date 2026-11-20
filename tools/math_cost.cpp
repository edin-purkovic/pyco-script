// tools/math_cost.cpp - pyco-script-math-cost: each transcendental's cost in nanoseconds a call, float64's and then
// float32's, beside the C library's function of the same name (`sinf` and the rest for float32; plans/005-data 09-3,
// R23: for the half's note and M6's list; float32's added at 3b, the type scripts call most). Each function runs
// over 4,096 inputs drawn uniformly from its live range (tools/math_inputs.h's), the whole list `--rounds=N` times
// (200), each result summed into a value the compiler cannot drop; a time is the least of five such runs, divided by
// the calls. It times, so it runs on `release` alone on the machine (CLAUDE.md), by hand; never in ctest.
// Usage: pyco-script-math-cost [--rounds=N]

#include "math_inputs.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

using namespace pyco_script;

namespace
{
    constexpr uint32_t INPUTS = 4096;
    constexpr uint32_t RUNS = 5;

    uint64_t _now()
    {
        timespec now = {};
        clock_gettime(CLOCK_MONOTONIC, &now);
        return static_cast<uint64_t>(now.tv_sec) * 1000000000ull + static_cast<uint64_t>(now.tv_nsec);
    }

    double _library(core::math_function_t function, double x, double y)
    {
        if (function == core::math_function_t::atan2)
        {
            return core::math_atan2_float64(x, y);
        }
        if (function == core::math_function_t::pow)
        {
            return core::math_pow_float64(x, y);
        }
        return core::math_float64(function, x);
    }

    double _c(core::math_function_t function, double x, double y)
    {
        switch (function)
        {
        case core::math_function_t::sin:
            return sin(x);
        case core::math_function_t::cos:
            return cos(x);
        case core::math_function_t::tan:
            return tan(x);
        case core::math_function_t::asin:
            return asin(x);
        case core::math_function_t::acos:
            return acos(x);
        case core::math_function_t::atan:
            return atan(x);
        case core::math_function_t::exp:
            return exp(x);
        case core::math_function_t::exp2:
            return exp2(x);
        case core::math_function_t::log:
            return log(x);
        case core::math_function_t::log2:
            return log2(x);
        case core::math_function_t::log10:
            return log10(x);
        case core::math_function_t::atan2:
            return atan2(x, y);
        case core::math_function_t::pow:
            return pow(x, y);
        default:
            return 0.0;
        }
    }

    float32_t _library32(core::math_function_t function, float32_t x, float32_t y)
    {
        if (function == core::math_function_t::atan2)
        {
            return core::math_atan2_float32(x, y);
        }
        if (function == core::math_function_t::pow)
        {
            return core::math_pow_float32(x, y);
        }
        bool decided = false;
        return core::math_float32(function, x, &decided);
    }

    float32_t _c32(core::math_function_t function, float32_t x, float32_t y)
    {
        switch (function)
        {
        case core::math_function_t::sin:
            return sinf(x);
        case core::math_function_t::cos:
            return cosf(x);
        case core::math_function_t::tan:
            return tanf(x);
        case core::math_function_t::asin:
            return asinf(x);
        case core::math_function_t::acos:
            return acosf(x);
        case core::math_function_t::atan:
            return atanf(x);
        case core::math_function_t::exp:
            return expf(x);
        case core::math_function_t::exp2:
            return exp2f(x);
        case core::math_function_t::log:
            return logf(x);
        case core::math_function_t::log2:
            return log2f(x);
        case core::math_function_t::log10:
            return log10f(x);
        case core::math_function_t::atan2:
            return atan2f(x, y);
        case core::math_function_t::pow:
            return powf(x, y);
        default:
            return 0.0f;
        }
    }

    // As _time, on float32 inputs.
    double _time32(core::math_function_t function, const float32_t *x, const float32_t *y, uint32_t rounds, bool ours, double *sink)
    {
        double least = 0.0;
        for (uint32_t run = 0; run < RUNS; run++)
        {
            float32_t sum = 0.0f;
            uint64_t start = _now();
            for (uint32_t round = 0; round < rounds; round++)
            {
                for (uint32_t index = 0; index < INPUTS; index++)
                {
                    sum += ours ? _library32(function, x[index], y[index]) : _c32(function, x[index], y[index]);
                }
            }
            double each = static_cast<double>(_now() - start) / (static_cast<double>(rounds) * INPUTS);
            least = run == 0 || each < least ? each : least;
            *sink += static_cast<double>(sum);
        }
        return least;
    }

    // The least of RUNS runs' nanoseconds a call, over the inputs `rounds` times; `ours` the library's, else C's.
    double _time(core::math_function_t function, const double *x, const double *y, uint32_t rounds, bool ours, double *sink)
    {
        double least = 0.0;
        for (uint32_t run = 0; run < RUNS; run++)
        {
            double sum = 0.0;
            uint64_t start = _now();
            for (uint32_t round = 0; round < rounds; round++)
            {
                for (uint32_t index = 0; index < INPUTS; index++)
                {
                    sum += ours ? _library(function, x[index], y[index]) : _c(function, x[index], y[index]);
                }
            }
            double each = static_cast<double>(_now() - start) / (static_cast<double>(rounds) * INPUTS);
            least = run == 0 || each < least ? each : least;
            *sink += sum;
        }
        return least;
    }
} // namespace

int main(int argument_count, char **arguments)
{
    uint32_t rounds = 200;
    for (int index = 1; index < argument_count; index++)
    {
        if (strncmp(arguments[index], "--rounds=", 9) == 0)
        {
            rounds = static_cast<uint32_t>(strtoul(arguments[index] + 9, nullptr, 10));
        }
        else
        {
            printf("usage: pyco-script-math-cost [--rounds=N]\n");
            return 2;
        }
    }
    core::float_environment_t entered = core::enter_float_environment();
    static double x[INPUTS];
    static double y[INPUTS];
    double sink = 0.0;
    printf("pyco-script-math-cost: %u inputs over each live range, %u rounds, the least of %u runs, ns a call\n", INPUTS, rounds, RUNS);
    printf("float64\n%-8s %10s %10s %8s\n", "function", "pyco", "C library", "ratio");
    for (uint32_t index = 0; index < math_inputs::FUNCTION_COUNT; index++)
    {
        const math_inputs::function_row_t &row = math_inputs::FUNCTIONS[index];
        uint64_t state = 0x5EED0000ull + index;
        for (uint32_t input = 0; input < INPUTS; input++)
        {
            x[input] = row.low + (row.high - row.low) * math_inputs::unit(&state);
            y[input] = row.function == core::math_function_t::pow ? -300.0 + 600.0 * math_inputs::unit(&state)
                                                                  : row.low + (row.high - row.low) * math_inputs::unit(&state);
        }
        double ours = _time(row.function, x, y, rounds, true, &sink);
        double theirs = _time(row.function, x, y, rounds, false, &sink);
        printf("%-8s %10.2f %10.2f %8.2f\n", row.name, ours, theirs, ours / theirs);
        fflush(stdout);
    }
    static float32_t x32[INPUTS];
    static float32_t y32[INPUTS];
    printf("float32\n%-8s %10s %10s %8s\n", "function", "pyco", "C library", "ratio");
    for (uint32_t index = 0; index < math_inputs::FUNCTION_COUNT; index++)
    {
        const math_inputs::function_row_t &row = math_inputs::FUNCTIONS[index];
        uint64_t state = 0x5EED3200ull + index;
        // float64's live ranges, but exp's and exp2's to float32's finite results' and pow's y to +-30, where float64's
        // would put most inputs past float32's range, on its edge's path.
        double low = row.function == core::math_function_t::exp ? -103.0 : (row.function == core::math_function_t::exp2 ? -150.0 : row.low);
        double high = row.function == core::math_function_t::exp ? 88.7 : (row.function == core::math_function_t::exp2 ? 128.0 : row.high);
        for (uint32_t input = 0; input < INPUTS; input++)
        {
            x32[input] = static_cast<float32_t>(low + (high - low) * math_inputs::unit(&state));
            y32[input] = static_cast<float32_t>(row.function == core::math_function_t::pow ? -30.0 + 60.0 * math_inputs::unit(&state)
                                                                                            : low + (high - low) * math_inputs::unit(&state));
        }
        double ours = _time32(row.function, x32, y32, rounds, true, &sink);
        double theirs = _time32(row.function, x32, y32, rounds, false, &sink);
        printf("%-8s %10.2f %10.2f %8.2f\n", row.name, ours, theirs, ours / theirs);
        fflush(stdout);
    }
    printf("pyco-script-math-cost: the sums' total %g (kept so no call is dropped)\n", sink);
    core::leave_float_environment(entered);
    return 0;
}
