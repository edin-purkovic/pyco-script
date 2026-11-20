// tests/core/evaluate_tests.cpp - core's one evaluator of 03's operations on bits (core/evaluate.h, plans/003 06 Found
// 3): a table of every operation on bits written out by hand, which also covers every kind, a sign-extended result and
// a trap that leaves the result alone; and random values of every kind through each typed operation against the same
// template of core/scalars.h called on the C type, so each kind reaches its own C type.

#include "cases.h"

#include <pyco-script/src/internal.h>

#include <stdio.h>

using namespace pyco_script;

using kind_t = core::scalar_kind_t;
using operation_t = core::operation_t;
using scalar_trap_t = core::scalar_trap_t;

constexpr uint64_t _MINUS_ONE = 0xFFFFFFFFFFFFFFFFull;
constexpr uint64_t _UNTOUCHED = 0x5A5A5A5A5A5A5A5Aull; // the result's bits before a call, which a trap leaves

struct _row_t
{
    operation_t operation;
    kind_t kind;
    kind_t other;
    uint32_t count;
    uint64_t operands[3];
    scalar_trap_t trap;
    uint64_t bits; // the result's, when nothing traps
};

// Bits as evaluate.h holds them: an integer sign-extended, a float's IEEE bits, a bool's 0 or 1.
static constexpr uint64_t _signed(int64_t value)
{
    return static_cast<uint64_t>(value);
}

// clang-format off
static const _row_t _ROWS[] = {
    // the arithmetic operators, their traps, and results sign-extended to 64 bits
    {operation_t::add, kind_t::int8, kind_t::int8, 2, {100, 27}, scalar_trap_t::none, 127},
    {operation_t::add, kind_t::int8, kind_t::int8, 2, {100, 28}, scalar_trap_t::integer_overflow, 0},
    {operation_t::add, kind_t::int8, kind_t::int8, 2, {_MINUS_ONE, _MINUS_ONE}, scalar_trap_t::none, _signed(-2)},
    {operation_t::add, kind_t::uint8, kind_t::uint8, 2, {200, 55}, scalar_trap_t::none, 255},
    {operation_t::add, kind_t::uint8, kind_t::uint8, 2, {200, 56}, scalar_trap_t::integer_overflow, 0},
    {operation_t::add, kind_t::float32, kind_t::float32, 2, {0x3F800000, 0x40000000}, scalar_trap_t::none, 0x40400000}, // 1 + 2
    {operation_t::subtract, kind_t::uint16, kind_t::uint16, 2, {0, 1}, scalar_trap_t::integer_overflow, 0},
    {operation_t::subtract, kind_t::int16, kind_t::int16, 2, {_signed(-32768), 1}, scalar_trap_t::integer_overflow, 0},
    {operation_t::subtract, kind_t::int16, kind_t::int16, 2, {5, 7}, scalar_trap_t::none, _signed(-2)},
    {operation_t::multiply, kind_t::int32, kind_t::int32, 2, {65536, 32768}, scalar_trap_t::integer_overflow, 0},
    {operation_t::multiply, kind_t::int32, kind_t::int32, 2, {_signed(-3), 7}, scalar_trap_t::none, _signed(-21)},
    {operation_t::multiply, kind_t::uint32, kind_t::uint32, 2, {65536, 65535}, scalar_trap_t::none, 0xFFFF0000},
    {operation_t::divide, kind_t::int64, kind_t::int64, 2, {0x8000000000000000, _MINUS_ONE}, scalar_trap_t::integer_overflow, 0},
    {operation_t::divide, kind_t::int64, kind_t::int64, 2, {7, _signed(-2)}, scalar_trap_t::none, _signed(-3)},
    {operation_t::divide, kind_t::uint64, kind_t::uint64, 2, {_MINUS_ONE, 2}, scalar_trap_t::none, 0x7FFFFFFFFFFFFFFF},
    {operation_t::divide, kind_t::uint32, kind_t::uint32, 2, {1, 0}, scalar_trap_t::division_by_zero, 0},
    {operation_t::divide, kind_t::float64, kind_t::float64, 2, {0x3FF0000000000000, 0}, scalar_trap_t::none, 0x7FF0000000000000}, // 1 / 0
    {operation_t::remainder, kind_t::int32, kind_t::int32, 2, {_signed(-7), 2}, scalar_trap_t::none, _MINUS_ONE},
    {operation_t::remainder, kind_t::uint16, kind_t::uint16, 2, {7, 0}, scalar_trap_t::division_by_zero, 0},
    {operation_t::remainder, kind_t::float64, kind_t::float64, 2, {0x4016000000000000, 0x4000000000000000}, scalar_trap_t::none, 0x3FF8000000000000}, // 5.5 % 2
    // the bitwise operators
    {operation_t::bit_and, kind_t::int8, kind_t::int8, 2, {_MINUS_ONE, 0x0F}, scalar_trap_t::none, 0x0F},
    {operation_t::bit_or, kind_t::int8, kind_t::int8, 2, {_signed(-128), 0x0F}, scalar_trap_t::none, _signed(-113)},
    {operation_t::bit_xor, kind_t::uint64, kind_t::uint64, 2, {_MINUS_ONE, 1}, scalar_trap_t::none, 0xFFFFFFFFFFFFFFFE},
    // shifts, each count of its own kind
    {operation_t::shift_left, kind_t::int32, kind_t::int8, 2, {1, 31}, scalar_trap_t::none, _signed(INT32_MIN)},
    {operation_t::shift_left, kind_t::int32, kind_t::uint64, 2, {1, 32}, scalar_trap_t::shift_out_of_range, 0},
    {operation_t::shift_left, kind_t::uint8, kind_t::int64, 2, {1, _MINUS_ONE}, scalar_trap_t::shift_out_of_range, 0},
    {operation_t::shift_left, kind_t::uint8, kind_t::uint64, 2, {1, 260}, scalar_trap_t::shift_out_of_range, 0}, // 4 if read as a uint8
    {operation_t::shift_right, kind_t::int8, kind_t::uint16, 2, {_signed(-128), 1}, scalar_trap_t::none, _signed(-64)},
    {operation_t::shift_right, kind_t::uint8, kind_t::int32, 2, {0x80, 7}, scalar_trap_t::none, 1},
    // comparisons, read in each kind
    {operation_t::equal, kind_t::boolean, kind_t::boolean, 2, {1, 1}, scalar_trap_t::none, 1},
    {operation_t::equal, kind_t::float32, kind_t::float32, 2, {0x7FC00000, 0x7FC00000}, scalar_trap_t::none, 0}, // NaN
    {operation_t::not_equal, kind_t::float64, kind_t::float64, 2, {0x8000000000000000, 0}, scalar_trap_t::none, 0}, // -0.0 and 0.0
    {operation_t::less, kind_t::int8, kind_t::int8, 2, {_MINUS_ONE, 1}, scalar_trap_t::none, 1},
    {operation_t::less, kind_t::uint8, kind_t::uint8, 2, {255, 1}, scalar_trap_t::none, 0},
    {operation_t::less_equal, kind_t::int64, kind_t::int64, 2, {0x8000000000000000, 0x8000000000000000}, scalar_trap_t::none, 1},
    {operation_t::greater, kind_t::uint64, kind_t::uint64, 2, {_MINUS_ONE, 0}, scalar_trap_t::none, 1},
    {operation_t::greater_equal, kind_t::int16, kind_t::int16, 2, {_signed(-1), 0}, scalar_trap_t::none, 0},
    {operation_t::logic_and, kind_t::boolean, kind_t::boolean, 2, {1, 0}, scalar_trap_t::none, 0},
    {operation_t::logic_or, kind_t::boolean, kind_t::boolean, 2, {1, 0}, scalar_trap_t::none, 1},
    // unary operators
    {operation_t::negate, kind_t::int8, kind_t::int8, 1, {_signed(-128)}, scalar_trap_t::integer_overflow, 0},
    {operation_t::negate, kind_t::int64, kind_t::int64, 1, {5}, scalar_trap_t::none, _signed(-5)},
    {operation_t::negate, kind_t::float32, kind_t::float32, 1, {0x3F800000}, scalar_trap_t::none, 0xBF800000},
    {operation_t::bit_not, kind_t::uint8, kind_t::uint8, 1, {0}, scalar_trap_t::none, 0xFF},
    {operation_t::bit_not, kind_t::int16, kind_t::int16, 1, {0}, scalar_trap_t::none, _MINUS_ONE},
    {operation_t::logic_not, kind_t::boolean, kind_t::boolean, 1, {0}, scalar_trap_t::none, 1},
    // the built-in functions
    {operation_t::minimum, kind_t::float64, kind_t::float64, 2, {0, 0x8000000000000000}, scalar_trap_t::none, 0x8000000000000000},
    {operation_t::minimum, kind_t::uint32, kind_t::uint32, 2, {0xFFFFFFFF, 3}, scalar_trap_t::none, 3},
    {operation_t::maximum, kind_t::int8, kind_t::int8, 2, {_MINUS_ONE, _signed(-2)}, scalar_trap_t::none, _MINUS_ONE},
    {operation_t::clamp, kind_t::uint16, kind_t::uint16, 3, {9, 2, 5}, scalar_trap_t::none, 5},
    {operation_t::clamp, kind_t::int32, kind_t::int32, 3, {_signed(-9), _signed(-2), 5}, scalar_trap_t::none, _signed(-2)},
    {operation_t::absolute, kind_t::int32, kind_t::int32, 1, {_signed(INT32_MIN)}, scalar_trap_t::integer_overflow, 0},
    {operation_t::absolute, kind_t::float32, kind_t::float32, 1, {0xC0000000}, scalar_trap_t::none, 0x40000000}, // |-2|
    {operation_t::wrapping_add, kind_t::int8, kind_t::int8, 2, {127, 1}, scalar_trap_t::none, _signed(-128)},
    {operation_t::wrapping_subtract, kind_t::uint8, kind_t::uint8, 2, {0, 1}, scalar_trap_t::none, 255},
    {operation_t::wrapping_multiply, kind_t::int16, kind_t::int16, 2, {256, 256}, scalar_trap_t::none, 0},
    {operation_t::wrapping_negate, kind_t::int32, kind_t::int32, 1, {_signed(INT32_MIN)}, scalar_trap_t::none, _signed(INT32_MIN)},
    {operation_t::saturating_add, kind_t::int8, kind_t::int8, 2, {127, 1}, scalar_trap_t::none, 127},
    {operation_t::saturating_subtract, kind_t::uint32, kind_t::uint32, 2, {0, 1}, scalar_trap_t::none, 0},
    {operation_t::saturating_multiply, kind_t::int64, kind_t::int64, 2, {0x4000000000000000, _signed(-4)}, scalar_trap_t::none, 0x8000000000000000},
    {operation_t::saturating_negate, kind_t::int8, kind_t::int8, 1, {_signed(-128)}, scalar_trap_t::none, 127},
    {operation_t::rotate_left, kind_t::uint8, kind_t::int32, 2, {0x81, 1}, scalar_trap_t::none, 0x03},
    {operation_t::rotate_left, kind_t::int16, kind_t::uint64, 2, {0x4000, 2}, scalar_trap_t::none, 1},
    {operation_t::rotate_right, kind_t::uint8, kind_t::int8, 2, {0x81, _MINUS_ONE}, scalar_trap_t::none, 0x03}, // -1 turns it left
    {operation_t::rotate_right, kind_t::int8, kind_t::uint8, 2, {1, 1}, scalar_trap_t::none, _signed(-128)},
    // conversions to `kind` from `other`
    {operation_t::convert, kind_t::int32, kind_t::float64, 1, {0x400F333333333333}, scalar_trap_t::none, 3}, // 3.9
    {operation_t::convert, kind_t::uint8, kind_t::int32, 1, {300}, scalar_trap_t::conversion_out_of_range, 0},
    {operation_t::convert, kind_t::int64, kind_t::uint8, 1, {255}, scalar_trap_t::none, 255},
    {operation_t::convert, kind_t::int16, kind_t::int8, 1, {_MINUS_ONE}, scalar_trap_t::none, _MINUS_ONE},
    {operation_t::convert, kind_t::float32, kind_t::int64, 1, {16777217}, scalar_trap_t::none, 0x4B800000}, // rounds to 2^24
    {operation_t::convert, kind_t::int32, kind_t::boolean, 1, {1}, scalar_trap_t::none, 1},
    {operation_t::convert, kind_t::boolean, kind_t::boolean, 1, {1}, scalar_trap_t::none, 1},
    {operation_t::saturating_convert, kind_t::uint8, kind_t::int32, 1, {_signed(-5)}, scalar_trap_t::none, 0},
    {operation_t::saturating_convert, kind_t::float32, kind_t::float64, 1, {0x7E37E43C8800759C}, scalar_trap_t::none, 0x7F7FFFFF}, // 1e300
    {operation_t::wrapping_convert, kind_t::int8, kind_t::uint32, 1, {200}, scalar_trap_t::none, _signed(-56)},
    {operation_t::wrapping_convert, kind_t::uint16, kind_t::int64, 1, {_MINUS_ONE}, scalar_trap_t::none, 0xFFFF},
    {operation_t::bit_cast, kind_t::uint32, kind_t::float32, 1, {0x3F800000}, scalar_trap_t::none, 0x3F800000},
    {operation_t::bit_cast, kind_t::int32, kind_t::uint32, 1, {0x80000000}, scalar_trap_t::none, _signed(INT32_MIN)},
    {operation_t::bit_cast, kind_t::float64, kind_t::int64, 1, {_MINUS_ONE}, scalar_trap_t::none, _MINUS_ONE},
    // 21's `math` (005/09 R15), each worked from 21's text: floor(-1.5), ceil(-1.5), trunc(-1.5) in float64,
    // round(2.5), sqrt(4.0), fract(-1.25), sign(-0.0) its own bits, radians(180.0) pi rounded, degrees(1.0) in float64
    // the constant, mod(-7.5, 2.0), step(1.0, 0.5), mix(10.0, 20.0, 0.25), smoothstep(0.0, 1.0, 0.5); 21's integer
    // example, and the two traps (R5): the smallest int32 floor-divided by -1, and a remainder by zero.
    {operation_t::math_floor, kind_t::float32, kind_t::float32, 1, {0xBFC00000}, scalar_trap_t::none, 0xC0000000},
    {operation_t::math_ceil, kind_t::float32, kind_t::float32, 1, {0xBFC00000}, scalar_trap_t::none, 0xBF800000},
    {operation_t::math_trunc, kind_t::float64, kind_t::float64, 1, {0xBFF8000000000000}, scalar_trap_t::none, 0xBFF0000000000000},
    {operation_t::math_round, kind_t::float32, kind_t::float32, 1, {0x40200000}, scalar_trap_t::none, 0x40400000},
    {operation_t::math_sqrt, kind_t::float32, kind_t::float32, 1, {0x40800000}, scalar_trap_t::none, 0x40000000},
    {operation_t::math_fract, kind_t::float32, kind_t::float32, 1, {0xBFA00000}, scalar_trap_t::none, 0x3F400000},
    {operation_t::math_sign, kind_t::float32, kind_t::float32, 1, {0x80000000}, scalar_trap_t::none, 0x80000000},
    {operation_t::math_radians, kind_t::float32, kind_t::float32, 1, {0x43340000}, scalar_trap_t::none, 0x40490FDB},
    {operation_t::math_degrees, kind_t::float64, kind_t::float64, 1, {0x3FF0000000000000}, scalar_trap_t::none, 0x404CA5DC1A63C1F8},
    {operation_t::math_mod, kind_t::float32, kind_t::float32, 2, {0xC0F00000, 0x40000000}, scalar_trap_t::none, 0x3F000000},
    {operation_t::math_step, kind_t::float32, kind_t::float32, 2, {0x3F800000, 0x3F000000}, scalar_trap_t::none, 0x00000000},
    {operation_t::math_mix, kind_t::float32, kind_t::float32, 3, {0x41200000, 0x41A00000, 0x3E800000}, scalar_trap_t::none, 0x41480000},
    {operation_t::math_smoothstep, kind_t::float32, kind_t::float32, 3, {0x00000000, 0x3F800000, 0x3F000000}, scalar_trap_t::none, 0x3F000000},
    // 09-2's, float32 alone: each value the reference's (the auditor's files agree), pi/2 by acos(0), 3 pi/4 by
    // atan2(1, -1), and pow(2, 3) exact.
    {operation_t::math_sin, kind_t::float32, kind_t::float32, 1, {0x3F800000}, scalar_trap_t::none, 0x3F576AA4},
    {operation_t::math_cos, kind_t::float32, kind_t::float32, 1, {0x3F800000}, scalar_trap_t::none, 0x3F0A5140},
    {operation_t::math_tan, kind_t::float32, kind_t::float32, 1, {0x3F800000}, scalar_trap_t::none, 0x3FC75923},
    {operation_t::math_asin, kind_t::float32, kind_t::float32, 1, {0x3F800000}, scalar_trap_t::none, 0x3FC90FDB},
    {operation_t::math_acos, kind_t::float32, kind_t::float32, 1, {0x00000000}, scalar_trap_t::none, 0x3FC90FDB},
    {operation_t::math_atan, kind_t::float32, kind_t::float32, 1, {0x3F800000}, scalar_trap_t::none, 0x3F490FDB},
    {operation_t::math_exp, kind_t::float32, kind_t::float32, 1, {0x3F800000}, scalar_trap_t::none, 0x402DF854},
    {operation_t::math_exp2, kind_t::float32, kind_t::float32, 1, {0x40000000}, scalar_trap_t::none, 0x40800000},
    {operation_t::math_log, kind_t::float32, kind_t::float32, 1, {0x40000000}, scalar_trap_t::none, 0x3F317218},
    {operation_t::math_log2, kind_t::float32, kind_t::float32, 1, {0x40000000}, scalar_trap_t::none, 0x3F800000},
    {operation_t::math_log10, kind_t::float32, kind_t::float32, 1, {0x40000000}, scalar_trap_t::none, 0x3E9A209B},
    {operation_t::math_atan2, kind_t::float32, kind_t::float32, 2, {0x3F800000, 0xBF800000}, scalar_trap_t::none, 0x4016CBE4},
    {operation_t::math_pow, kind_t::float32, kind_t::float32, 2, {0x40000000, 0x40400000}, scalar_trap_t::none, 0x41000000},
    {operation_t::div_floor, kind_t::int32, kind_t::int32, 2, {_signed(-7), 2}, scalar_trap_t::none, _signed(-4)},
    {operation_t::mod_floor, kind_t::int32, kind_t::int32, 2, {_signed(-7), 2}, scalar_trap_t::none, 1},
    {operation_t::div_euclid, kind_t::int32, kind_t::int32, 2, {_signed(-7), _signed(-2)}, scalar_trap_t::none, 4},
    {operation_t::mod_euclid, kind_t::int32, kind_t::int32, 2, {_signed(-7), _signed(-2)}, scalar_trap_t::none, 1},
    {operation_t::div_floor, kind_t::int32, kind_t::int32, 2, {_signed(INT32_MIN), _MINUS_ONE}, scalar_trap_t::integer_overflow, 0},
    {operation_t::mod_euclid, kind_t::int32, kind_t::int32, 2, {5, 0}, scalar_trap_t::division_by_zero, 0},
};
// clang-format on

void evaluate_runs_each_operation_on_bits(test::context_t *context)
{
    for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(_ROWS); index++)
    {
        const _row_t &row = _ROWS[index];
        uint64_t result = _UNTOUCHED;
        scalar_trap_t trap = core::evaluate(row.operation, row.kind, row.other, {.data = row.operands, .count = row.count}, &result);
        uint64_t expected = row.trap == scalar_trap_t::none ? row.bits : _UNTOUCHED;
        if (trap != row.trap || result != expected)
        {
            char text[160];
            snprintf(text, sizeof(text), "row %u: trap %u, expected %u; bits 0x%llx, expected 0x%llx", index, static_cast<uint32_t>(trap), static_cast<uint32_t>(row.trap), static_cast<unsigned long long>(result), static_cast<unsigned long long>(expected));
            test::fail_at(context, __FILE__, __LINE__, text);
        }
    }
    // Every operation and every kind has a row, so a new one cannot go untested.
    for (uint32_t operation = 0; operation <= static_cast<uint32_t>(operation_t::bit_cast); operation++)
    {
        bool found = false;
        for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(_ROWS); index++)
        {
            found = found || static_cast<uint32_t>(_ROWS[index].operation) == operation;
        }
        if (!found)
        {
            char text[64];
            snprintf(text, sizeof(text), "operation %u has no row", operation);
            test::fail_at(context, __FILE__, __LINE__, text);
        }
    }
    for (uint32_t kind = 0; kind <= static_cast<uint32_t>(kind_t::float64); kind++)
    {
        bool found = false;
        for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(_ROWS); index++)
        {
            found = found || static_cast<uint32_t>(_ROWS[index].kind) == kind;
        }
        if (!found)
        {
            char text[64];
            snprintf(text, sizeof(text), "kind %u has no row", kind);
            test::fail_at(context, __FILE__, __LINE__, text);
        }
    }
}

// ---- against core/scalars.h -----------------------------------------------------------------------------------------

template <typename T>
static uint64_t _bits(T value)
{
    if constexpr (__is_same(T, float32_t) || __is_same(T, float64_t))
    {
        return core::bits_of(value);
    }
    else if constexpr (core::scalar_traits_t<T>::is_signed)
    {
        return static_cast<uint64_t>(static_cast<int64_t>(value));
    }
    else
    {
        return static_cast<uint64_t>(value);
    }
}

// A random value of T: often an edge or a small number, else any bits of T.
template <typename T>
static T _random(test::random_t *random)
{
    uint64_t bits = test::next(random);
    uint32_t choice = test::below(random, 6);
    if constexpr (__is_same(T, float32_t) || __is_same(T, float64_t))
    {
        const float64_t edges[] = {0.0, -0.0, 1.0, -1.0, 1e300, -1e300, 1.0 / 0.0, -1.0 / 0.0, 0.0 / 0.0};
        if (choice < 3)
        {
            return static_cast<T>(edges[bits % PYCO_SCRIPT_COUNT_OF(edges)]);
        }
        if constexpr (__is_same(T, float32_t))
        {
            return core::float32_of(static_cast<uint32_t>(bits));
        }
        else
        {
            return core::float64_of(bits);
        }
    }
    else
    {
        using traits = core::scalar_traits_t<T>;
        switch (choice)
        {
        case 0:
            return traits::minimum;
        case 1:
            return traits::maximum;
        case 2:
            return static_cast<T>(static_cast<int64_t>(bits % 7) - 3);
        default:
            return static_cast<T>(bits);
        }
    }
}

// One operation through `evaluate` against the template's own trap and result.
static bool _agrees(operation_t operation, kind_t kind, uint64_t first, uint64_t second, scalar_trap_t expected_trap, uint64_t expected)
{
    const uint64_t operands[] = {first, second};
    uint64_t result = _UNTOUCHED;
    scalar_trap_t trap = core::evaluate(operation, kind, kind, {.data = operands, .count = 2}, &result);
    return trap == expected_trap && result == (expected_trap == scalar_trap_t::none ? expected : _UNTOUCHED);
}

// Random pairs of T through the arithmetic operators, the comparisons, `min` and `max`, against the templates on T.
template <typename T>
static uint32_t _disagreements(kind_t kind, test::random_t *random, uint32_t count)
{
    uint32_t disagreements = 0;
    for (uint32_t iteration = 0; iteration < count; iteration++)
    {
        T first = _random<T>(random);
        T second = _random<T>(random);
        uint64_t a = _bits(first);
        uint64_t b = _bits(second);
        T value = 0;
        scalar_trap_t trap = core::add(first, second, &value);
        disagreements += _agrees(operation_t::add, kind, a, b, trap, _bits(value)) ? 0 : 1;
        trap = core::subtract(first, second, &value);
        disagreements += _agrees(operation_t::subtract, kind, a, b, trap, _bits(value)) ? 0 : 1;
        trap = core::multiply(first, second, &value);
        disagreements += _agrees(operation_t::multiply, kind, a, b, trap, _bits(value)) ? 0 : 1;
        trap = core::divide(first, second, &value);
        disagreements += _agrees(operation_t::divide, kind, a, b, trap, _bits(value)) ? 0 : 1;
        trap = core::remainder(first, second, &value);
        disagreements += _agrees(operation_t::remainder, kind, a, b, trap, _bits(value)) ? 0 : 1;
        disagreements += _agrees(operation_t::less, kind, a, b, scalar_trap_t::none, first < second ? 1 : 0) ? 0 : 1;
        disagreements += _agrees(operation_t::equal, kind, a, b, scalar_trap_t::none, first == second ? 1 : 0) ? 0 : 1;
        disagreements += _agrees(operation_t::minimum, kind, a, b, scalar_trap_t::none, _bits(core::minimum(first, second))) ? 0 : 1;
        disagreements += _agrees(operation_t::maximum, kind, a, b, scalar_trap_t::none, _bits(core::maximum(first, second))) ? 0 : 1;
    }
    return disagreements;
}

void evaluate_reads_each_kind_as_its_c_type(test::context_t *context)
{
    test::random_t random = {.state = test::seed(context)};
    uint32_t count = test::iterations(context, 4000);
    PYCO_SCRIPT_CHECK_EQUAL(context, _disagreements<int8_t>(kind_t::int8, &random, count), 0u);
    PYCO_SCRIPT_CHECK_EQUAL(context, _disagreements<int16_t>(kind_t::int16, &random, count), 0u);
    PYCO_SCRIPT_CHECK_EQUAL(context, _disagreements<int32_t>(kind_t::int32, &random, count), 0u);
    PYCO_SCRIPT_CHECK_EQUAL(context, _disagreements<int64_t>(kind_t::int64, &random, count), 0u);
    PYCO_SCRIPT_CHECK_EQUAL(context, _disagreements<uint8_t>(kind_t::uint8, &random, count), 0u);
    PYCO_SCRIPT_CHECK_EQUAL(context, _disagreements<uint16_t>(kind_t::uint16, &random, count), 0u);
    PYCO_SCRIPT_CHECK_EQUAL(context, _disagreements<uint32_t>(kind_t::uint32, &random, count), 0u);
    PYCO_SCRIPT_CHECK_EQUAL(context, _disagreements<uint64_t>(kind_t::uint64, &random, count), 0u);
    PYCO_SCRIPT_CHECK_EQUAL(context, _disagreements<float32_t>(kind_t::float32, &random, count), 0u);
    PYCO_SCRIPT_CHECK_EQUAL(context, _disagreements<float64_t>(kind_t::float64, &random, count), 0u);
    // The finite test, on each float kind's own bits and on another kind's.
    PYCO_SCRIPT_CHECK(context, core::is_finite(kind_t::float32, 0x7F7FFFFF) && !core::is_finite(kind_t::float32, 0x7F800000) && !core::is_finite(kind_t::float32, 0xFFC00000));
    PYCO_SCRIPT_CHECK(context, core::is_finite(kind_t::float64, 0x7FEFFFFFFFFFFFFF) && !core::is_finite(kind_t::float64, 0xFFF0000000000000));
    PYCO_SCRIPT_CHECK(context, core::is_finite(kind_t::float64, 0x7F800000) && core::is_finite(kind_t::uint64, _MINUS_ONE));
}
