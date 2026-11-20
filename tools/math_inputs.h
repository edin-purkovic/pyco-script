#pragma once
// tools/math_inputs.h - the float64 transcendentals' inputs, one list for the measure (tools/math_measure.cpp) and U2's
// writer (tools/math_results.cpp) (plans/005-data 09-3, R22, R24, R25). A function's list is a function of its shape
// and seed alone, drawn by a generator of its own, so the measure and the file draw alike whatever else runs. In order:
// - **the specials:** zeros, infinities, NaN, the least and largest, one, pi/4, pi/2, pi, exp's edges, each sign (a
//   two-argument function every pair of them);
// - **the thresholds** the analyses name: the small-argument branches' 2^-27 (AQ317) and 2^-969 and 2^-1022 for the
//   functions that branch there, each with its neighbours and steps of 2^-20 either side; exp2's and exp's edges at
//   whole and 128th parts; atan2's exponent gaps 955 to 965 in each quadrant, either argument the small one; pow's
//   tiny products y log x, its integer exponents past the range and its odd and even exponents of a negative x;
// - **the worst reductions** (sin, cos, tan): math_worst_reductions.inc, each sign;
// - **each binade's draws**, from the least subnormal's to the largest's: a drawn significand, a drawn sign; a
//   two-argument function's other argument a drawn value of a drawn binade (pow's y of exponent -60 to 9);
// - **next to 1** (asin, acos and the logarithms): 1 - m 2^-k and, for the logarithms, 1 + m 2^-k, m drawn in [1, 2),
//   the same count at every k from 1 to 53, each sign (asin's and acos's -x; the logarithms' 1 + m 2^-k);
// - **the live range**, drawn uniformly, where the tables' index varies, so every entry is reached many times (atan's
//   -4 to 4, where |x| under 2 reaches its table's upper half too, AQ320).
// The measure adds the auditor's lines (math_auditor_lines.inc). The literature's hard cases are no input (R25).

#include <pyco-script/src/core/float_environment.h>
#include <pyco-script/src/internal.h>

#include <stdlib.h>

namespace pyco_script
{
    namespace math_inputs
    {
        // A function's written bound (snapshots/005-09-3-progress.md), for a normal result and below 2^-1022, its live
        // range, and which of the inputs above it takes.
        struct function_row_t
        {
            const char *name;
            core::math_function_t function;
            bool pair;
            double bound;
            double bound_subnormal;
            double low;
            double high;
            bool small;    // a branch at 2^-27 (AQ317)
            bool near_one; // asin, acos and the logarithms
            bool reduced;  // sin, cos and tan
        };

        const function_row_t FUNCTIONS[] = {
            {"sin", core::math_function_t::sin, false, 0.5003, 0.5003, -100.0, 100.0, true, false, true},
            {"cos", core::math_function_t::cos, false, 0.5003, 0.5003, -100.0, 100.0, true, false, true},
            {"tan", core::math_function_t::tan, false, 0.5007, 0.5007, -100.0, 100.0, true, false, true},
            {"asin", core::math_function_t::asin, false, 0.5001, 0.5001, -1.0, 1.0, true, true, false},
            {"acos", core::math_function_t::acos, false, 0.5001, 0.5001, -1.0, 1.0, true, true, false},
            {"atan", core::math_function_t::atan, false, 0.5001, 0.5001, -4.0, 4.0, true, false, false},
            {"exp", core::math_function_t::exp, false, 0.5098, 0.76, -745.2, 709.8, false, false, false},
            {"exp2", core::math_function_t::exp2, false, 0.5098, 0.76, -1075.0, 1024.0, false, false, false},
            {"log", core::math_function_t::log, false, 0.5001, 0.5001, 0.25, 4.0, false, true, false},
            {"log2", core::math_function_t::log2, false, 0.5001, 0.5001, 0.25, 4.0, false, true, false},
            {"log10", core::math_function_t::log10, false, 0.5001, 0.5001, 0.25, 4.0, false, true, false},
            {"atan2", core::math_function_t::atan2, true, 0.5001, 0.5001, -70.0, 70.0, false, false, false},
            {"pow", core::math_function_t::pow, true, 0.5483, 0.80, 0.0, 4.0, false, false, false},
        };
        constexpr uint32_t FUNCTION_COUNT = 13;

#include "math_worst_reductions.inc"

        struct input_t
        {
            uint64_t x;
            uint64_t y;
        };

        struct list_t
        {
            input_t *data;
            uint32_t count;
            uint32_t capacity;
        };

        // How many of each drawn kind a list takes, and its seed.
        struct shape_t
        {
            uint32_t binade_samples; // draws a binade
            uint32_t range_samples;  // uniform draws over the live range
            uint32_t near_one_per_k; // draws next to 1 at each k and sign
            uint64_t seed;
        };

        inline void add(list_t *list, uint64_t x, uint64_t y)
        {
            if (list->count == list->capacity)
            {
                list->capacity = list->capacity == 0 ? 4096 : 2 * list->capacity;
                list->data = static_cast<input_t *>(realloc(list->data, list->capacity * sizeof(input_t)));
                if (list->data == nullptr)
                {
                    abort();
                }
            }
            list->data[list->count++] = {x, y};
        }

        inline void destroy(list_t *list)
        {
            free(list->data);
            *list = {};
        }

        inline uint64_t next(uint64_t *state)
        {
            *state += 0x9E3779B97F4A7C15ull;
            uint64_t z = *state;
            z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
            z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
            return z ^ (z >> 31);
        }

        // A draw in [0, 1), 53 bits.
        inline double unit(uint64_t *state)
        {
            return static_cast<double>(next(state) >> 11) * 1.1102230246251565e-16;
        }

        inline uint64_t bits(double value)
        {
            return core::bits_of(value);
        }

        inline double value(uint64_t bits)
        {
            return core::float64_of(bits);
        }

        // A drawn value of the binade 2^exponent (a subnormal's below 2^-1022), of the sign given.
        inline uint64_t drawn(uint64_t *state, int64_t exponent, bool negative)
        {
            uint64_t significand = next(state) & 0x000FFFFFFFFFFFFFull;
            uint64_t field = exponent < -1022 ? 0 : static_cast<uint64_t>(exponent + 1023);
            if (field == 0)
            {
                significand >>= (-1022 - exponent);
                significand |= uint64_t{1} << (52 - (-1022 - exponent));
            }
            return (negative ? 0x8000000000000000ull : 0) | (field << 52) | significand;
        }

        const uint64_t SPECIALS[] = {
            0x0000000000000000ull, 0x7FF0000000000000ull, 0x7FF8000000000000ull, 0x0000000000000001ull, 0x000FFFFFFFFFFFFFull,
            0x0010000000000000ull, 0x7FEFFFFFFFFFFFFFull, 0x3FF0000000000000ull, 0x3FE921FB54442D18ull, 0x3FE921FB54442D19ull, // pi/4
            0x3FF921FB54442D18ull, 0x400921FB54442D18ull,                                                                       // pi/2, pi
            0x40862E42FEFA39EFull, 0x40862E42FEFA39F0ull, 0x40874910D52D3051ull, 0x40874910D52D3052ull,                         // exp's edges
            0x4090000000000000ull, 0x4090C80000000000ull, 0x4090CC0000000000ull, 0x408FF80000000000ull, // 1024, 1074, 1075, 1023
            0x4000000000000000ull, 0x3FE0000000000000ull, 0x4008000000000000ull,                         // 2, 1/2, 3
        };
        constexpr uint32_t SPECIAL_COUNT = sizeof(SPECIALS) / sizeof(SPECIALS[0]);
        constexpr uint64_t SIGN = 0x8000000000000000ull;

        // A value, its neighbours one unit either side, and steps of 2^-20 of it either side, each sign.
        inline void around(list_t *list, double at)
        {
            uint64_t centre = bits(at);
            for (int64_t step = -4; step <= 4; step++)
            {
                uint64_t stepped = centre + static_cast<uint64_t>(step * (int64_t{1} << 32));
                add(list, stepped, 0);
                add(list, stepped ^ SIGN, 0);
            }
            add(list, centre + 1, 0);
            add(list, (centre + 1) ^ SIGN, 0);
            add(list, centre - 1, 0);
            add(list, (centre - 1) ^ SIGN, 0);
        }

        inline void thresholds(const function_row_t &row, uint64_t *state, list_t *list)
        {
            if (row.small)
            {
                around(list, 7.450580596923828125e-09); // 2^-27
                around(list, value(0x0360000000000000ull)); // 2^-969: a product's error term stops being exact (AQ317)
                around(list, value(0x0010000000000000ull)); // 2^-1022
            }
            if (row.function == core::math_function_t::exp2)
            {
                const double WHOLE[] = {-1075.0, -1074.0, -1023.0, -1022.0, -1.0, 0.0, 1.0, 1023.0};
                const double PART[] = {0.0, 1.0 / 128.0, 0.5, 127.0 / 128.0};
                for (double whole : WHOLE)
                {
                    for (double part : PART)
                    {
                        uint64_t at = bits(whole + part);
                        add(list, at, 0);
                        add(list, at + 1, 0);
                        add(list, at - 1, 0);
                    }
                }
            }
            if (row.function == core::math_function_t::exp)
            {
                const double MULTIPLE[] = {-1075.0, -1074.0, -1022.0, -1.0, 1.0, 1023.0, 1024.0};
                for (double multiple : MULTIPLE)
                {
                    for (int32_t part = 0; part < 128; part += 37)
                    {
                        uint64_t at = bits((multiple + part / 128.0) * 0.6931471805599453);
                        add(list, at, 0);
                        add(list, at + 1, 0);
                        add(list, at - 1, 0);
                    }
                }
            }
            if (row.function == core::math_function_t::atan2)
            {
                for (int64_t gap = 955; gap <= 965; gap++)
                {
                    for (uint32_t quadrant = 0; quadrant < 4; quadrant++)
                    {
                        uint64_t large = drawn(state, 40, (quadrant & 1) != 0);
                        uint64_t small = drawn(state, 40 - gap, (quadrant & 2) != 0);
                        add(list, small, large);
                        add(list, large, small);
                    }
                }
            }
            if (row.function == core::math_function_t::pow)
            {
                const double NEAR_ONE[] = {1.0 + 9.094947017729282e-13, 1.0 - 1.1102230246251565e-16, 1.0 + 2.220446049250313e-16};
                const double TINY[] = {9.5367431640625e-07, 9.313225746154785e-10, 8.673617379884035e-19, 1.152921504606847e18, -1.152921504606847e18};
                for (double x : NEAR_ONE)
                {
                    for (double y : TINY)
                    {
                        add(list, bits(x), bits(y));
                    }
                }
                const double WHOLE[] = {-1076.0, -1075.0, -1074.0, -1023.0, 1023.0, 1024.0, 1025.0, 3.0, 4.0, -3.0, -4.0};
                const double BASE[] = {2.0, 0.5, -2.0, -0.5, 3.0, -3.0};
                for (double x : BASE)
                {
                    for (double y : WHOLE)
                    {
                        add(list, bits(x), bits(y));
                    }
                }
            }
        }

        // `row`'s list by `shape`: the kinds the header names, in its order.
        inline void build(uint32_t index, const shape_t &shape, list_t *list)
        {
            const function_row_t &row = FUNCTIONS[index];
            uint64_t state = shape.seed ^ (0xD1B54A32D192ED03ull * (index + 1));
            for (uint32_t first = 0; first < SPECIAL_COUNT; first++)
            {
                if (!row.pair)
                {
                    add(list, SPECIALS[first], 0);
                    add(list, SPECIALS[first] ^ SIGN, 0);
                    continue;
                }
                for (uint32_t second = 0; second < SPECIAL_COUNT; second++)
                {
                    for (uint32_t signs = 0; signs < 4; signs++)
                    {
                        add(list, SPECIALS[first] ^ ((signs & 1) != 0 ? SIGN : 0), SPECIALS[second] ^ ((signs & 2) != 0 ? SIGN : 0));
                    }
                }
            }
            thresholds(row, &state, list);
            if (row.reduced)
            {
                for (uint64_t x : MATH64_WORST_REDUCTIONS)
                {
                    add(list, x, 0);
                    add(list, x ^ SIGN, 0);
                }
            }
            for (int64_t exponent = -1074; exponent <= 1023; exponent++)
            {
                for (uint32_t sample = 0; sample < shape.binade_samples; sample++)
                {
                    uint64_t x = drawn(&state, exponent, (next(&state) & 1) != 0);
                    if (!row.pair)
                    {
                        add(list, x, 0);
                        continue;
                    }
                    int64_t other = row.function == core::math_function_t::pow ? static_cast<int64_t>(next(&state) % 70) - 60
                                                                               : static_cast<int64_t>(next(&state) % 2098) - 1074;
                    add(list, x, drawn(&state, other, (next(&state) & 1) != 0));
                }
            }
            if (row.near_one)
            {
                bool arc = row.function == core::math_function_t::asin || row.function == core::math_function_t::acos;
                for (uint32_t k = 1; k <= 53; k++)
                {
                    double scale = 1.0;
                    for (uint32_t step = 0; step < k; step++)
                    {
                        scale *= 0.5;
                    }
                    for (uint32_t sample = 0; sample < 2 * shape.near_one_per_k; sample++)
                    {
                        double offset = (1.0 + unit(&state)) * scale; // exact: m 2^-k
                        bool other = sample % 2 == 1;
                        double x = arc ? (other ? -(1.0 - offset) : 1.0 - offset) : (other ? 1.0 + offset : 1.0 - offset);
                        add(list, bits(x), 0);
                    }
                }
            }
            for (uint32_t sample = 0; sample < shape.range_samples; sample++)
            {
                double x = row.low + (row.high - row.low) * unit(&state);
                if (!row.pair)
                {
                    add(list, bits(x), 0);
                }
                else if (row.function == core::math_function_t::atan2)
                {
                    add(list, bits(x), bits(row.low + (row.high - row.low) * unit(&state)));
                }
                else
                {
                    add(list, bits(x), bits(-300.0 + 600.0 * unit(&state)));
                }
            }
        }

        // The float32 atan2 and pow lines of U2's file (R2): float32's specials every pair and sign, one draw a binade
        // with a drawn other argument, and the live range; each a float32's bits widened into the input's 64.
        const uint32_t SPECIALS32[] = {0x00000000u, 0x3F800000u, 0x3F000000u, 0x40000000u, 0x40400000u, 0x7F800000u, 0x7FC00000u,
                                       0x7F7FFFFFu, 0x00000001u, 0x00800000u, 0x3F7FFFFFu, 0x3F800001u, 0x4B000001u, 0x4B800000u};

        inline uint32_t drawn32(uint64_t *state, int32_t exponent, bool negative)
        {
            uint32_t significand = static_cast<uint32_t>(next(state)) & 0x007FFFFFu;
            uint32_t field = exponent < -126 ? 0 : static_cast<uint32_t>(exponent + 127);
            if (field == 0)
            {
                significand >>= (-126 - exponent);
                significand |= 1u << (23 - (-126 - exponent));
            }
            return (negative ? 0x80000000u : 0) | (field << 23) | significand;
        }

        inline void build32(bool pow, const shape_t &shape, list_t *list)
        {
            uint64_t state = shape.seed ^ (pow ? 0x2545F4914F6CDD1Dull : 0x9E6C63D0676A9A99ull);
            const uint32_t count = sizeof(SPECIALS32) / sizeof(SPECIALS32[0]);
            for (uint32_t first = 0; first < count; first++)
            {
                for (uint32_t second = 0; second < count; second++)
                {
                    for (uint32_t signs = 0; signs < 4; signs++)
                    {
                        add(list, SPECIALS32[first] ^ ((signs & 1) != 0 ? 0x80000000u : 0), SPECIALS32[second] ^ ((signs & 2) != 0 ? 0x80000000u : 0));
                    }
                }
            }
            for (int32_t exponent = -149; exponent <= 127; exponent++)
            {
                for (uint32_t sample = 0; sample < shape.binade_samples; sample++)
                {
                    int32_t other = pow ? static_cast<int32_t>(next(&state) % 14) - 8 : static_cast<int32_t>(next(&state) % 277) - 149;
                    add(list, drawn32(&state, exponent, (next(&state) & 1) != 0), drawn32(&state, other, (next(&state) & 1) != 0));
                }
            }
            for (uint32_t sample = 0; sample < shape.range_samples; sample++)
            {
                float32_t x = pow ? static_cast<float32_t>(4.0 * unit(&state)) : static_cast<float32_t>(-70.0 + 140.0 * unit(&state));
                float32_t y = pow ? static_cast<float32_t>(-40.0 + 80.0 * unit(&state)) : static_cast<float32_t>(-70.0 + 140.0 * unit(&state));
                add(list, core::bits_of(x), core::bits_of(y));
            }
        }
    } // namespace math_inputs
} // namespace pyco_script
