// tests/core/math_tests.cpp - core's one routine of 21's `math` module (core/math.h, plans/005-data 09 N11, R15): the
// rounding functions exact, a zero result keeping its sign, the routine by the significand's bits held to the target's
// instruction; the formula functions' edge table (09 Q4, R9), every value worked from 21's formula; `radians` and
// `degrees`' constants rounded once (R9); the integer functions' traps (R5) and their identity over every pair of
// `int8` and the edges of each other type (R14); the vector functions by their formulas; and no fused operation.

#include "cases.h"

#include <pyco-script/src/internal.h>

#include <stdio.h>
#include <string.h>

using namespace pyco_script;

using math_function_t = core::math_function_t;
using integer_division_t = core::integer_division_t;
using scalar_trap_t = core::scalar_trap_t;

static float _f(uint32_t bits)
{
    return core::float32_of(bits);
}

static double _d(uint64_t bits)
{
    return core::float64_of(bits);
}

// Bits alike, a NaN alike with any NaN (03), and nothing else alike.
static bool _same(float actual, uint32_t expected)
{
    bool nan = (expected & 0x7F800000u) == 0x7F800000u && (expected & 0x007FFFFFu) != 0;
    return nan ? actual != actual : core::bits_of(actual) == expected;
}

static bool _same64(double actual, uint64_t expected)
{
    bool nan = (expected & 0x7FF0000000000000ull) == 0x7FF0000000000000ull && (expected & 0x000FFFFFFFFFFFFFull) != 0;
    return nan ? actual != actual : core::bits_of(actual) == expected;
}

void the_rounding_functions_are_exact_and_keep_a_zeros_sign(test::context_t *context)
{
    // Each row: the input's bits, then floor's, ceil's, trunc's and round's (09 R9: a zero result has x's sign).
    struct row_t
    {
        uint32_t x, floor, ceil, trunc, round;
    };
    static const row_t ROWS[] = {
        {0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u},  // 0.0
        {0x80000000u, 0x80000000u, 0x80000000u, 0x80000000u, 0x80000000u},  // -0.0
        {0x3F000000u, 0x00000000u, 0x3F800000u, 0x00000000u, 0x3F800000u},  // 0.5
        {0xBF000000u, 0xBF800000u, 0x80000000u, 0x80000000u, 0xBF800000u},  // -0.5: ceil and trunc -0.0
        {0x3EFFFFFFu, 0x00000000u, 0x3F800000u, 0x00000000u, 0x00000000u},  // 0.49999997: round 0, not floor(x + 0.5)
        {0xBE99999Au, 0xBF800000u, 0x80000000u, 0x80000000u, 0x80000000u},  // -0.3
        {0x3FC00000u, 0x3F800000u, 0x40000000u, 0x3F800000u, 0x40000000u},  // 1.5
        {0x40200000u, 0x40000000u, 0x40400000u, 0x40000000u, 0x40400000u},  // 2.5: away from zero
        {0xC0200000u, 0xC0400000u, 0xC0000000u, 0xC0000000u, 0xC0400000u},  // -2.5
        {0x4B000001u, 0x4B000001u, 0x4B000001u, 0x4B000001u, 0x4B000001u},  // 2^23 + 1: whole
        {0x4AFFFFFFu, 0x4AFFFFFEu, 0x4B000000u, 0x4AFFFFFEu, 0x4B000000u},  // 2^23 - 0.5
        {0x00000001u, 0x00000000u, 0x3F800000u, 0x00000000u, 0x00000000u},  // the smallest denormal
        {0x80000001u, 0xBF800000u, 0x80000000u, 0x80000000u, 0x80000000u},  // its negative
        {0x7F7FFFFFu, 0x7F7FFFFFu, 0x7F7FFFFFu, 0x7F7FFFFFu, 0x7F7FFFFFu},  // the largest
        {0x7F800000u, 0x7F800000u, 0x7F800000u, 0x7F800000u, 0x7F800000u},  // inf
        {0xFF800000u, 0xFF800000u, 0xFF800000u, 0xFF800000u, 0xFF800000u},  // -inf
        {0x7FC00000u, 0x7FC00000u, 0x7FC00000u, 0x7FC00000u, 0x7FC00000u},  // NaN
    };
    for (const row_t &row : ROWS)
    {
        float x = _f(row.x);
        bool held = _same(core::math_floor(x), row.floor) && _same(core::math_ceil(x), row.ceil) && _same(core::math_trunc(x), row.trunc) && _same(core::math_round(x), row.round);
        bool by_bits = _same(core::floor_by_bits(x), row.floor) && _same(core::ceil_by_bits(x), row.ceil) && _same(core::truncate_by_bits(x), row.trunc) && _same(core::round_by_bits(x), row.round);
        if (!held || !by_bits)
        {
            printf("    rounding of 0x%08x: the instruction's %s, the bits' %s\n", row.x, held ? "held" : "NOT held", by_bits ? "held" : "NOT held");
        }
        PYCO_SCRIPT_CHECK(context, held && by_bits);
    }
    // float64: a zero's sign, a half, past 2^52, and the bits' routine against the instruction.
    PYCO_SCRIPT_CHECK(context, _same64(core::math_ceil(-0.25), 0x8000000000000000ull) && _same64(core::round_by_bits(-0.25), 0x8000000000000000ull));
    PYCO_SCRIPT_CHECK(context, core::math_round(2.5) == 3.0 && core::round_by_bits(-2.5) == -3.0 && core::floor_by_bits(-1.5) == -2.0);
    PYCO_SCRIPT_CHECK(context, core::truncate_by_bits(4503599627370497.0) == 4503599627370497.0 && core::round_by_bits(0.49999999999999994) == 0.0);
    // The routine by the bits gives the instruction's bits on sampled inputs of each type; the rounding check holds
    // every float32 input (tools/rounding_check.cpp).
    test::random_t random = {test::seed(context)};
    uint32_t differ = 0;
    for (uint32_t sample = 0; sample < (1u << 16); sample++)
    {
        uint64_t bits = test::next(&random);
        float x = _f(static_cast<uint32_t>(bits));
        double y = _d(bits);
        differ += !_same(core::floor_by_bits(x), core::bits_of(core::math_floor(x))) || !_same(core::ceil_by_bits(x), core::bits_of(core::math_ceil(x))) ||
                  !_same(core::truncate_by_bits(x), core::bits_of(core::math_trunc(x))) || !_same(core::round_by_bits(x), core::bits_of(core::math_round(x)));
        differ += !_same64(core::floor_by_bits(y), core::bits_of(core::math_floor(y))) || !_same64(core::ceil_by_bits(y), core::bits_of(core::math_ceil(y))) ||
                  !_same64(core::truncate_by_bits(y), core::bits_of(core::math_trunc(y))) || !_same64(core::round_by_bits(y), core::bits_of(core::math_round(y)));
    }
    PYCO_SCRIPT_CHECK_EQUAL(context, differ, 0u);
}

void the_formula_functions_give_their_edge_table(test::context_t *context)
{
    // 09 Q4's table, float32, each value worked from 21's formula, each operation rounded alone (R9).
    const float inf = _f(0x7F800000u);
    const float nan = _f(0x7FC00000u);
    struct row_t
    {
        const char *what;
        float actual;
        uint32_t expected;
    };
    const row_t rows[] = {
        {"fract(-0.0)", core::math_fract(-0.0f), 0x00000000u},
        {"fract(-1e-30)", core::math_fract(-1e-30f), 0x3F800000u}, // rounds to 1.0
        {"fract(16777216.0)", core::math_fract(16777216.0f), 0x00000000u},
        {"fract(inf)", core::math_fract(inf), 0x7FC00000u},
        {"fract(-1.25)", core::math_fract(-1.25f), 0x3F400000u},
        {"sign(-0.0)", core::math_sign(-0.0f), 0x80000000u},
        {"sign(nan)", core::math_sign(nan), 0x7FC00000u},
        {"sign(-3.0)", core::math_sign(-3.0f), 0xBF800000u},
        {"sign(1e-45)", core::math_sign(_f(0x00000001u)), 0x3F800000u},
        {"mod(5.0, 0.0)", core::math_mod(5.0f, 0.0f), 0x7FC00000u},
        {"mod(5.0, inf)", core::math_mod(5.0f, inf), 0x7FC00000u}, // not fmod's 5.0
        {"mod(inf, 2.0)", core::math_mod(inf, 2.0f), 0x7FC00000u},
        {"mod(6.0, -2.0)", core::math_mod(6.0f, -2.0f), 0x00000000u}, // +0.0, not y's sign
        {"mod(-0.0, 2.0)", core::math_mod(-0.0f, 2.0f), 0x00000000u},
        {"mod(1e-30, -1.0)", core::math_mod(1e-30f, -1.0f), 0xBF800000u}, // as large as y
        {"mod(-7.5, 2.0)", core::math_mod(-7.5f, 2.0f), 0x3F000000u},
        {"step(0.0, -0.0)", core::math_step(0.0f, -0.0f), 0x3F800000u},
        {"step(nan, 1.0)", core::math_step(nan, 1.0f), 0x3F800000u},
        {"step(1.0, nan)", core::math_step(1.0f, nan), 0x3F800000u},
        {"step(1.0, 0.5)", core::math_step(1.0f, 0.5f), 0x00000000u},
        {"smoothstep(1.0, 0.0, 0.25)", core::math_smoothstep(1.0f, 0.0f, 0.25f), 0x3F580000u},
        {"smoothstep(1.0, 0.0, 2.0)", core::math_smoothstep(1.0f, 0.0f, 2.0f), 0x00000000u},
        {"smoothstep(0.0, inf, 1.0)", core::math_smoothstep(0.0f, inf, 1.0f), 0x00000000u},
        {"smoothstep(0.0, 1.0, 0.5)", core::math_smoothstep(0.0f, 1.0f, 0.5f), 0x3F000000u},
        {"smoothstep(2.0, 2.0, 1.0)", core::math_smoothstep(2.0f, 2.0f, 1.0f), 0x00000000u},
        {"smoothstep(2.0, 2.0, 2.0)", core::math_smoothstep(2.0f, 2.0f, 2.0f), 0x3F800000u},
        {"smoothstep(0.0, 1.0, nan)", core::math_smoothstep(0.0f, 1.0f, nan), 0x7FC00000u},
        {"mix(-0.0, 5.0, 0.0)", core::math_mix(-0.0f, 5.0f, 0.0f), 0x00000000u},
        {"mix(5.0, -0.0, 1.0)", core::math_mix(5.0f, -0.0f, 1.0f), 0x00000000u},
        {"mix(inf, 1.0, 1.0)", core::math_mix(inf, 1.0f, 1.0f), 0x7FC00000u},
        {"mix(1.0, 3.0, 0.1)", core::math_mix(1.0f, 3.0f, 0.1f), 0x3F99999Au},
        {"mix(1e30, -1e30, 0.5)", core::math_mix(1e30f, -1e30f, 0.5f), 0x00000000u},
        {"mix(10.0, 20.0, 0.25)", core::math_mix(10.0f, 20.0f, 0.25f), 0x41480000u},
        {"radians(180.0)", core::math_radians(180.0f), 0x40490FDBu},
        {"degrees(pi)", core::math_degrees(_f(0x40490FDBu)), 0x43340000u},
    };
    for (const row_t &row : rows)
    {
        if (!_same(row.actual, row.expected))
        {
            printf("    %s: 0x%08x, not 0x%08x\n", row.what, core::bits_of(row.actual), row.expected);
        }
        PYCO_SCRIPT_CHECK(context, _same(row.actual, row.expected));
    }
    // Each function through math_scalar is the function itself.
    PYCO_SCRIPT_CHECK(context, _same(core::math_scalar(math_function_t::mod, -7.5f, 2.0f, 0.0f), 0x3F000000u) && _same(core::math_scalar(math_function_t::smoothstep, 1.0f, 0.0f, 0.25f), 0x3F580000u));
}

void radians_and_degrees_round_their_constants_once(test::context_t *context)
{
    // 09 R9: the exact pi/180 and 180/pi rounded once to each type; 03's untyped arithmetic would give 0x42652ee0.
    PYCO_SCRIPT_CHECK_EQUAL(context, core::bits_of(core::math_radians(1.0f)), 0x3C8EFA35u);
    PYCO_SCRIPT_CHECK_EQUAL(context, core::bits_of(core::math_degrees(1.0f)), 0x42652EE1u);
    PYCO_SCRIPT_CHECK_EQUAL(context, core::bits_of(core::math_radians(1.0)), 0x3F91DF46A2529D39ull);
    PYCO_SCRIPT_CHECK_EQUAL(context, core::bits_of(core::math_degrees(1.0)), 0x404CA5DC1A63C1F8ull);
}

// One type's integer functions over every pair of `values`: a zero divisor traps with division_by_zero, the smallest
// value by -1 traps with integer_overflow in the two divisions and gives 0 in the two remainders (R5), and every other
// pair keeps `a == div(a, b) * b + mod(a, b)` in wrapping arithmetic, with each remainder in its range: floor's of b's
// sign, Euclid's never negative. Gives how many pairs failed.
template <core::scalar_type T>
static uint32_t _divisions(const T *values, uint32_t count)
{
    using traits = core::scalar_traits_t<T>;
    using unsigned_t = typename traits::unsigned_t;
    uint32_t failed = 0;
    for (uint32_t first = 0; first < count; first++)
    {
        for (uint32_t second = 0; second < count; second++)
        {
            T a = values[first];
            T b = values[second];
            T made[4] = {};
            scalar_trap_t traps[4];
            for (uint32_t function = 0; function < 4; function++)
            {
                traps[function] = core::integer_division(static_cast<integer_division_t>(function), a, b, &made[function]);
            }
            bool overflow = traits::is_signed && a == static_cast<T>(traits::minimum) && b == static_cast<T>(-1);
            if (b == 0)
            {
                failed += traps[0] != scalar_trap_t::division_by_zero || traps[1] != scalar_trap_t::division_by_zero || traps[2] != scalar_trap_t::division_by_zero || traps[3] != scalar_trap_t::division_by_zero;
                continue;
            }
            if (overflow)
            {
                failed += traps[0] != scalar_trap_t::integer_overflow || traps[2] != scalar_trap_t::integer_overflow || traps[1] != scalar_trap_t::none || traps[3] != scalar_trap_t::none || made[1] != 0 || made[3] != 0;
                continue;
            }
            bool none = traps[0] == scalar_trap_t::none && traps[1] == scalar_trap_t::none && traps[2] == scalar_trap_t::none && traps[3] == scalar_trap_t::none;
            // In uint64_t, wrapping, then cut to the type: a narrower unsigned type would be promoted to `int`, whose
            // product overflows (sanitize's UBSan stop on int16).
            uint64_t divisor = static_cast<uint64_t>(static_cast<unsigned_t>(b));
            unsigned_t floor_back = static_cast<unsigned_t>(static_cast<uint64_t>(static_cast<unsigned_t>(made[0])) * divisor + static_cast<uint64_t>(static_cast<unsigned_t>(made[1])));
            unsigned_t euclid_back = static_cast<unsigned_t>(static_cast<uint64_t>(static_cast<unsigned_t>(made[2])) * divisor + static_cast<uint64_t>(static_cast<unsigned_t>(made[3])));
            bool identity = floor_back == static_cast<unsigned_t>(a) && euclid_back == static_cast<unsigned_t>(a);
            bool floor_sign = made[1] == 0 || ((made[1] < 0) == (b < 0));
            bool euclid_sign = !(made[3] < 0);
            if (!none || !identity || !floor_sign || !euclid_sign)
            {
                failed++;
            }
        }
    }
    return failed;
}

void the_integer_functions_trap_as_division_does_and_keep_the_identity(test::context_t *context)
{
    // 21's example.
    int32_t made = 0;
    PYCO_SCRIPT_CHECK(context, core::integer_division(integer_division_t::div_floor, -7, 2, &made) == scalar_trap_t::none && made == -4);
    PYCO_SCRIPT_CHECK(context, core::integer_division(integer_division_t::mod_floor, -7, 2, &made) == scalar_trap_t::none && made == 1);
    PYCO_SCRIPT_CHECK(context, core::integer_division(integer_division_t::mod_floor, 7, -2, &made) == scalar_trap_t::none && made == -1);
    PYCO_SCRIPT_CHECK(context, core::integer_division(integer_division_t::div_euclid, -7, -2, &made) == scalar_trap_t::none && made == 4);
    PYCO_SCRIPT_CHECK(context, core::integer_division(integer_division_t::mod_euclid, -7, -2, &made) == scalar_trap_t::none && made == 1);
    PYCO_SCRIPT_CHECK(context, core::integer_division(integer_division_t::mod_euclid, -7, 2, &made) == scalar_trap_t::none && made == 1);
    PYCO_SCRIPT_CHECK(context, core::integer_division(integer_division_t::div_floor, 5, 0, &made) == scalar_trap_t::division_by_zero);
    // Every pair of int8 (R14).
    int8_t every[256];
    for (uint32_t value = 0; value < 256; value++)
    {
        every[value] = static_cast<int8_t>(value);
    }
    PYCO_SCRIPT_CHECK_EQUAL(context, _divisions<int8_t>(every, 256), 0u);
    uint8_t every_unsigned[256];
    for (uint32_t value = 0; value < 256; value++)
    {
        every_unsigned[value] = static_cast<uint8_t>(value);
    }
    PYCO_SCRIPT_CHECK_EQUAL(context, _divisions<uint8_t>(every_unsigned, 256), 0u);
    // The edges of each other type: min, min + 1, -2, -1, 0, 1, 2, max - 1, max.
    const int16_t i16[] = {INT16_MIN, INT16_MIN + 1, -2, -1, 0, 1, 2, INT16_MAX - 1, INT16_MAX, -7, 7};
    const int32_t i32[] = {INT32_MIN, INT32_MIN + 1, -2, -1, 0, 1, 2, INT32_MAX - 1, INT32_MAX, -7, 7};
    const int64_t i64[] = {INT64_MIN, INT64_MIN + 1, -2, -1, 0, 1, 2, INT64_MAX - 1, INT64_MAX, -7, 7};
    const uint16_t u16[] = {0, 1, 2, 7, UINT16_MAX - 1, UINT16_MAX};
    const uint32_t u32[] = {0, 1, 2, 7, UINT32_MAX - 1, UINT32_MAX};
    const uint64_t u64[] = {0, 1, 2, 7, UINT64_MAX - 1, UINT64_MAX};
    PYCO_SCRIPT_CHECK_EQUAL(context, _divisions<int16_t>(i16, PYCO_SCRIPT_COUNT_OF(i16)), 0u);
    PYCO_SCRIPT_CHECK_EQUAL(context, _divisions<int32_t>(i32, PYCO_SCRIPT_COUNT_OF(i32)), 0u);
    PYCO_SCRIPT_CHECK_EQUAL(context, _divisions<int64_t>(i64, PYCO_SCRIPT_COUNT_OF(i64)), 0u);
    PYCO_SCRIPT_CHECK_EQUAL(context, _divisions<uint16_t>(u16, PYCO_SCRIPT_COUNT_OF(u16)), 0u);
    PYCO_SCRIPT_CHECK_EQUAL(context, _divisions<uint32_t>(u32, PYCO_SCRIPT_COUNT_OF(u32)), 0u);
    PYCO_SCRIPT_CHECK_EQUAL(context, _divisions<uint64_t>(u64, PYCO_SCRIPT_COUNT_OF(u64)), 0u);
    // mod_euclid by the smallest value, where r + |b| would not fit: -1 mod_euclid INT32_MIN is INT32_MAX.
    PYCO_SCRIPT_CHECK(context, core::integer_division(integer_division_t::mod_euclid, -1, INT32_MIN, &made) == scalar_trap_t::none && made == INT32_MAX);
}

// `first op second` of two floats by the scalar evaluator.
static float _applied(core::operation_t operation, float first, float second)
{
    const uint64_t operands[2] = {core::bits_of(first), core::bits_of(second)};
    uint64_t bits = 0;
    PYCO_SCRIPT_UNUSED(core::evaluate(operation, core::scalar_kind_t::float32, core::scalar_kind_t::float32, {operands, 2}, &bits));
    return _f(static_cast<uint32_t>(bits));
}

// `math.dot`, `math.length`, `math.distance` and `math.normalize` of N components, each its formula's operations one
// after another in 21's order, by the form that knows N as it compiles and by the one that is given a count.
template <uint32_t N>
static bool _follows_its_formula(const float *a, const float *b)
{
    float dot = 0.0f;
    float squares = 0.0f;
    float between = 0.0f;
    for (uint32_t component = 0; component < N; component++)
    {
        const float apart = _applied(core::operation_t::subtract, a[component], b[component]);
        const float products[3] = {_applied(core::operation_t::multiply, a[component], b[component]), _applied(core::operation_t::multiply, a[component], a[component]), _applied(core::operation_t::multiply, apart, apart)};
        dot = component == 0 ? products[0] : _applied(core::operation_t::add, dot, products[0]);
        squares = component == 0 ? products[1] : _applied(core::operation_t::add, squares, products[1]);
        between = component == 0 ? products[2] : _applied(core::operation_t::add, between, products[2]);
    }
    const float length = core::math_sqrt(squares);
    float made[2][5] = {{7.0f, 7.0f, 7.0f, 7.0f, 7.0f}, {7.0f, 7.0f, 7.0f, 7.0f, 7.0f}};
    core::vector_normalize<N>(a, made[0]);
    core::vector_normalize(N, a, made[1]);
    bool held = _same(core::vector_dot<N>(a, b), core::bits_of(dot)) && _same(core::vector_dot(N, a, b), core::bits_of(dot)) && _same(core::vector_length<N>(a), core::bits_of(length)) && _same(core::vector_length(N, a), core::bits_of(length)) &&
                _same(core::vector_distance<N>(a, b), core::bits_of(core::math_sqrt(between))) && _same(core::vector_distance(N, a, b), core::bits_of(core::math_sqrt(between)));
    for (uint32_t component = 0; component < 5; component++)
    {
        // A vector of length 0 is its own direction, and nothing past N is written.
        const float expected = component >= N ? 7.0f : length == 0.0f ? a[component] : _applied(core::operation_t::divide, a[component], length);
        held = held && _same(made[0][component], core::bits_of(expected)) && _same(made[1][component], core::bits_of(expected));
    }
    return held;
}

void the_vector_functions_follow_their_formulas(test::context_t *context)
{
    // Of each size over drawn components, some of them edges, and small enough or large enough that a square runs out.
    static const uint32_t EDGES[] = {0x00000000u, 0x80000000u, 0x7FC00000u, 0x7F800000u, 0xFF800000u, 0x7F7FFFFFu, 0x00000001u, 0x3F800000u, 0xBF800000u};
    test::random_t random = {test::seed(context)};
    uint32_t apart = 0;
    for (uint32_t round = 0; round < test::iterations(context, 4000); round++)
    {
        float drawn[2][4];
        for (uint32_t at = 0; at < 8; at++)
        {
            const uint32_t bits = static_cast<uint32_t>(test::next(&random));
            const uint32_t way = test::below(&random, 8);
            // Half of them near 1, so that sums round.
            drawn[at / 4][at % 4] = _f(way == 0 ? EDGES[test::below(&random, PYCO_SCRIPT_COUNT_OF(EDGES))] : way < 5 ? (bits & 0x81FFFFFFu) | 0x3E000000u : bits);
        }
        apart += _follows_its_formula<2>(drawn[0], drawn[1]) && _follows_its_formula<3>(drawn[0], drawn[1]) && _follows_its_formula<4>(drawn[0], drawn[1]) ? 0 : 1;
    }
    PYCO_SCRIPT_CHECK_EQUAL(context, apart, 0u);
    // 21's first example: dot, length, normalize of zero and of (3, 0, 4), distance.
    const float a[3] = {1.0f, 2.0f, 2.0f};
    PYCO_SCRIPT_CHECK(context, core::vector_dot(3, a, a) == 9.0f && core::vector_length(3, a) == 3.0f);
    float zero[3] = {0.0f, 0.0f, 0.0f};
    float made[4] = {7.0f, 7.0f, 7.0f, 7.0f};
    core::vector_normalize(3, zero, made);
    PYCO_SCRIPT_CHECK(context, made[0] == 0.0f && made[1] == 0.0f && made[2] == 0.0f);
    const float b[3] = {3.0f, 0.0f, 4.0f};
    core::vector_normalize(3, b, made);
    PYCO_SCRIPT_CHECK(context, made[0] == 0.6f && made[1] == 0.0f && made[2] == 0.8f);
    const float p[2] = {1.0f, 1.0f};
    const float q[2] = {4.0f, 5.0f};
    PYCO_SCRIPT_CHECK(context, core::vector_distance(2, p, q) == 5.0f);
    // A vector whose dot underflows is its own normalization (R9); one whose dot overflows has an infinite length.
    const float tiny[2] = {1e-30f, 0.0f};
    core::vector_normalize(2, tiny, made);
    PYCO_SCRIPT_CHECK(context, core::bits_of(made[0]) == core::bits_of(1e-30f) && made[1] == 0.0f);
    const float huge[2] = {2e19f, 0.0f};
    PYCO_SCRIPT_CHECK(context, core::bits_of(core::vector_length(2, huge)) == 0x7F800000u);
    // cross, 15's order, and in place.
    float x[3] = {1.0f, 0.0f, 0.0f};
    const float y[3] = {0.0f, 1.0f, 0.0f};
    core::vector_cross(x, y, x);
    PYCO_SCRIPT_CHECK(context, x[0] == 0.0f && x[1] == 0.0f && x[2] == 1.0f);
    // math_vector is the scalar per component, in place too, with each operand count.
    float v[4] = {-1.5f, 2.5f, -0.0f, 0.49999997f};
    float w[4] = {2.0f, -2.0f, 2.0f, 2.0f};
    float t[4] = {0.5f, 0.5f, 0.0f, 1.0f};
    for (uint32_t code = 0; code < core::MATH_FUNCTION_COUNT; code++)
    {
        math_function_t function = static_cast<math_function_t>(code);
        float into[4];
        core::math_vector(function, 4, v, w, t, into);
        bool held = true;
        for (uint32_t component = 0; component < 4; component++)
        {
            held = held && _same(into[component], core::bits_of(core::math_scalar(function, v[component], w[component], t[component])));
        }
        float in_place[4];
        memcpy(in_place, v, sizeof(in_place));
        core::math_vector(function, 4, in_place, w, t, in_place);
        held = held && memcmp(in_place, into, sizeof(into)) == 0;
        if (!held)
        {
            printf("    math_vector of function %u is not its scalar per component\n", code);
        }
        PYCO_SCRIPT_CHECK(context, held);
    }
}

// A function of a float32 beside the float64 routine's result, which is within an ulp of the exact one and shares no
// line with it: where every float64 within 2^-49 of that rounds to one float32, that is the correctly rounded result.
// 1 where they agree, 0 where they don't, 2 where the float64 can't tell.
static uint32_t _rounds_its_float64(math_function_t function, uint32_t bits)
{
    const float x = _f(bits);
    const double wide = core::math_scalar(function, static_cast<double>(x), 0.0, 0.0);
    const float made = core::math_scalar(function, x, 0.0f, 0.0f);
    const float low = static_cast<float>(wide * (1.0 - 0x1p-49));
    const float high = static_cast<float>(wide * (1.0 + 0x1p-49));
    if (wide != wide)
    {
        return made != made ? 1 : 0;
    }
    return core::bits_of(low) != core::bits_of(high) ? 2 : core::bits_of(made) == core::bits_of(low) ? 1 : 0;
}

void float32_functions_round_their_float64s(test::context_t *context)
{
    // plans/008-speed 06 W11: the float32 cores at their seams, 40 float32s to either side of each: where the short
    // reduction by pi/2 begins to count and where the long one takes over, multiples of pi/2, near, and the one that a
    // float32 comes nearest to; exp's and exp2's ends and a subnormal result's; and the logarithms' at 3/4, 1 and 3/2
    // of a power of two, a subnormal among them. Then drawn: any bits, and values that a program takes.
    static const math_function_t FUNCTIONS[] = {math_function_t::sin, math_function_t::cos, math_function_t::tan, math_function_t::asin, math_function_t::acos, math_function_t::atan,
                                                math_function_t::exp, math_function_t::exp2, math_function_t::log, math_function_t::log2, math_function_t::log10};
    static const uint32_t SEAMS[] = {0x3F490FDBu, 0x49C90FDAu, 0x3FC90FDBu, 0x40490FDBu, 0x4096CBE4u, 0x437CE5F1u, 0x42B20000u, 0x42B17218u, 0xC2D00000u, 0xC2AEAC50u, 0x43000000u, 0xC3170000u, 0xC2FC0000u,
                                     0x3F400000u, 0x3F800000u, 0x3FC00000u, 0x3F7F0000u, 0x3F808000u, 0x40400000u, 0x00400000u, 0x00800000u, 0x7F7FFFD7u, 0x3F000000u};
    test::random_t random = {test::seed(context)};
    uint32_t told = 0;
    uint32_t untold = 0;
    for (const math_function_t function : FUNCTIONS)
    {
        uint32_t apart = 0;
        const uint32_t seams = PYCO_SCRIPT_COUNT_OF(SEAMS) * 81;
        for (uint32_t at = 0; at < seams * 2 + test::iterations(context, 20000); at++)
        {
            uint32_t bits = static_cast<uint32_t>(test::next(&random));
            if (at < seams * 2)
            {
                bits = (SEAMS[at / 2 / 81] + at / 2 % 81 - 40) ^ (at % 2 << 31);
            }
            else if (at % 4 != 0)
            {
                // From 2^-12 to 2^12, of either sign.
                bits = (bits & 0x807FFFFFu) | (115u + test::below(&random, 24)) << 23;
            }
            const uint32_t said = _rounds_its_float64(function, bits);
            apart += said == 0 ? 1 : 0;
            told += said == 1 ? 1 : 0;
            untold += said == 2 ? 1 : 0;
            if (said == 0 && apart < 4)
            {
                printf("    function %u of 0x%08X isn't its float64 rounded\n", static_cast<uint32_t>(function), bits);
            }
        }
        // And its table's rows, the inputs that its rounding test leaves undecided, each by its row.
        uint32_t rows = 0;
        const core::math_exception_t *table = core::math_float32_table(function, &rows);
        for (uint32_t at = 0; at < rows; at++)
        {
            apart += core::bits_of(core::math_scalar(function, _f(table[at].input), 0.0f, 0.0f)) == table[at].result ? 0 : 1;
        }
        PYCO_SCRIPT_CHECK(context, apart == 0 && rows > 0);
    }
    PYCO_SCRIPT_CHECK(context, untold < 100 && told > 200000);
    // Zeros, infinities and NaNs, by the formula functions' table: -0.0 stays itself, and no other result has its sign.
    PYCO_SCRIPT_CHECK(context, _same(core::math_scalar(math_function_t::sin, _f(0x80000000u), 0.0f, 0.0f), 0x80000000u) && _same(core::math_scalar(math_function_t::tan, _f(0x80000000u), 0.0f, 0.0f), 0x80000000u) &&
                                   _same(core::math_scalar(math_function_t::cos, _f(0x80000000u), 0.0f, 0.0f), 0x3F800000u) && _same(core::math_scalar(math_function_t::log, 1.0f, 0.0f, 0.0f), 0x00000000u));
    PYCO_SCRIPT_CHECK(context, _same(core::math_scalar(math_function_t::log2, _f(0x80000000u), 0.0f, 0.0f), 0xFF800000u) && _same(core::math_scalar(math_function_t::log, _f(0x80000001u), 0.0f, 0.0f), 0x7FC00000u) &&
                                   _same(core::math_scalar(math_function_t::exp, _f(0xFF800000u), 0.0f, 0.0f), 0x00000000u) && _same(core::math_scalar(math_function_t::sin, _f(0x7F800000u), 0.0f, 0.0f), 0x7FC00000u));
}

void math_runs_with_no_fused_operation(test::context_t *context)
{
    // x * x rounds to 1 + 2^-11 (the exact 1 + 2^-11 + 2^-24 is a tie to even), so dot((x, 1), (x, -(1 + 2^-11)))
    // is 0.0 with each operation rounded alone, and 2^-24 were the product fused into the sum.
    const float x = _f(0x3F800800u); // 1 + 2^-12
    const float first[2] = {x, 1.0f};
    const float second[2] = {x, -_f(0x3F801000u)};
    PYCO_SCRIPT_CHECK_EQUAL(context, core::bits_of(core::vector_dot(2, first, second)), 0x00000000u);
    // The same in mix: a * (1 - t) + b * t with t = 0 is a * 1 + b * 0, and in mod's product and difference.
    PYCO_SCRIPT_CHECK(context, core::math_mix(x, 1.0f, 0.0f) == x);
}

// 09-2's float32 transcendentals (R2, R3) against the auditor's sample of its reference's results (written apart from
// the library; tests/reference/samples.inc, the lines the reference's suite holds the reference to): each correctly
// rounded function's result its nearest, bit for bit; atan2's and pow's its toward-zero or away-from-zero result
// (under one unit); a NaN alike with any NaN. The exhaustive run (tools/exhaustive.cpp) checks every input; this
// keeps a sample in the suite every preset runs.
namespace
{
    struct sample_t
    {
        const char *function;
        uint64_t x;
        uint64_t y;
        uint64_t expected[3]; // nearest, toward zero, away from zero
    };

#include "reference/samples.inc"

    bool _nan32(uint64_t bits)
    {
        return (bits & 0x7FFFFFFFu) > 0x7F800000u;
    }
} // namespace

void the_float32_transcendentals_agree_with_the_auditors_sample(test::context_t *context)
{
    static const char *const NAMES[] = {"sin", "cos", "tan", "asin", "acos", "atan", "exp", "exp2", "log", "log2", "log10"};
    static const math_function_t FUNCTIONS[] = {math_function_t::sin,  math_function_t::cos, math_function_t::tan, math_function_t::asin,
                                                math_function_t::acos, math_function_t::atan, math_function_t::exp, math_function_t::exp2,
                                                math_function_t::log,  math_function_t::log2, math_function_t::log10};
    uint32_t checked = 0;
    for (const sample_t &sample : FLOAT32_SAMPLES)
    {
        float32_t x = core::float32_of(static_cast<uint32_t>(sample.x));
        float32_t y = core::float32_of(static_cast<uint32_t>(sample.y));
        uint64_t result = 0;
        bool bracket = false;
        if (strcmp(sample.function, "atan2") == 0 || strcmp(sample.function, "pow") == 0)
        {
            result = core::to_bits(strcmp(sample.function, "pow") == 0 ? core::math_pow_float32(x, y) : core::math_atan2_float32(x, y));
            bracket = true;
        }
        else
        {
            bool found = false;
            for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(NAMES); index++)
            {
                if (strcmp(sample.function, NAMES[index]) == 0)
                {
                    bool decided = false;
                    result = core::to_bits(core::math_float32(FUNCTIONS[index], x, &decided));
                    found = true;
                }
            }
            if (!found)
            {
                continue; // sqrt: 09-1's, held by its own cases
            }
        }
        bool alike = _nan32(result) ? _nan32(sample.expected[0])
                                    : (result == sample.expected[0] || (bracket && (result == sample.expected[1] || result == sample.expected[2])));
        if (!alike)
        {
            printf("    %s(%08llx, %08llx): %08llx, the auditor's %08llx (%08llx to %08llx)\n", sample.function, static_cast<unsigned long long>(sample.x),
                   static_cast<unsigned long long>(sample.y), static_cast<unsigned long long>(result), static_cast<unsigned long long>(sample.expected[0]),
                   static_cast<unsigned long long>(sample.expected[1]), static_cast<unsigned long long>(sample.expected[2]));
        }
        PYCO_SCRIPT_CHECK(context, alike);
        checked++;
    }
    PYCO_SCRIPT_CHECK_EQUAL(context, checked, uint32_t{182});
}

// ---- the matrices' and quaternions' functions (09-4, Q13) ---------------------------------------------------------

using matrix_function_t = core::matrix_function_t;

static void _matrix(matrix_function_t function, const float *first, const float *second, float scalar, float *result)
{
    core::matrix_math(function, first, second, scalar, result);
}

// 21's example, line for line: `determinant(stretch)` 24.0; `translation(vec3(1, 2, 3)) * vec4(0, 0, 0, 1)` the point
// moved; `transpose(mat3 { .c0 = vec3(1, 2, 3) })`; `quat_axis_angle(vec3(0, 0, 2), PI)` its float32 bits
// (0x3F800000 for z, 0xB33BBD2E for w, -4.371139e-08, 0.483 ulp from the exact value, R10); `slerp` of the identity
// with itself. Then conjugate's and scaling's layouts.
void the_matrix_functions_give_21s_examples(test::context_t *context)
{
    const float stretch[9] = {2.0f, 0.0f, 0.0f, 0.0f, 3.0f, 0.0f, 0.0f, 0.0f, 4.0f};
    float made[16] = {};
    _matrix(matrix_function_t::determinant3, stretch, nullptr, 0.0f, made);
    PYCO_SCRIPT_CHECK(context, _same(made[0], 0x41C00000u));
    const float place[3] = {1.0f, 2.0f, 3.0f};
    _matrix(matrix_function_t::translation, place, nullptr, 0.0f, made);
    const float origin[4] = {0.0f, 0.0f, 0.0f, 1.0f};
    float moved[4] = {};
    core::matrix_vector<4>(made, origin, moved);
    PYCO_SCRIPT_CHECK(context, moved[0] == 1.0f && moved[1] == 2.0f && moved[2] == 3.0f && moved[3] == 1.0f);
    const float identity_with_c0[9] = {1.0f, 2.0f, 3.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f};
    _matrix(matrix_function_t::transpose3, identity_with_c0, nullptr, 0.0f, made);
    const float transposed[9] = {1.0f, 0.0f, 0.0f, 2.0f, 1.0f, 0.0f, 3.0f, 0.0f, 1.0f};
    PYCO_SCRIPT_CHECK(context, memcmp(made, transposed, sizeof(transposed)) == 0);
    const float axis[3] = {0.0f, 0.0f, 2.0f};
    _matrix(matrix_function_t::quat_axis_angle, axis, nullptr, _f(0x40490FDBu), made);
    PYCO_SCRIPT_CHECK(context, _same(made[0], 0x00000000u) && _same(made[1], 0x00000000u) && _same(made[2], 0x3F800000u) && _same(made[3], 0xB33BBD2Eu));
    const float identity[4] = {0.0f, 0.0f, 0.0f, 1.0f};
    _matrix(matrix_function_t::slerp, identity, identity, 0.5f, made);
    PYCO_SCRIPT_CHECK(context, memcmp(made, identity, sizeof(identity)) == 0);
    const float q[4] = {1.0f, -2.0f, 0.0f, 4.0f};
    _matrix(matrix_function_t::conjugate, q, nullptr, 0.0f, made);
    PYCO_SCRIPT_CHECK(context, _same(made[0], 0xBF800000u) && _same(made[1], 0x40000000u) && _same(made[2], 0x80000000u) && _same(made[3], 0x40800000u));
    _matrix(matrix_function_t::scaling, place, nullptr, 0.0f, made);
    const float scaled[16] = {1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 2.0f, 0.0f, 0.0f, 0.0f, 0.0f, 3.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f};
    PYCO_SCRIPT_CHECK(context, memcmp(made, scaled, sizeof(scaled)) == 0);
}

// A determinant by Leibniz's sum over permutations, in exact integers: a second statement of what a determinant is,
// apart from 21's order, which agrees with it bit for bit wherever every product and sum is exact.
static int64_t _leibniz(const int64_t *m, uint32_t n)
{
    uint32_t permutation[4] = {0, 1, 2, 3};
    int64_t total = 0;
    // Heap's algorithm would do; n is 3 or 4, so every arrangement is listed by brute force.
    for (uint32_t code = 0; code < 256; code++)
    {
        uint32_t used = 0;
        bool distinct = true;
        for (uint32_t row = 0; row < n; row++)
        {
            permutation[row] = (code >> (2 * row)) & 3;
            distinct = distinct && permutation[row] < n && (used & (1u << permutation[row])) == 0;
            used |= 1u << (permutation[row] & 3);
        }
        if (!distinct || (n == 3 && (code >> 6) != 0))
        {
            continue;
        }
        int64_t product = 1;
        uint32_t inversions = 0;
        for (uint32_t row = 0; row < n; row++)
        {
            product *= m[permutation[row] * n + row]; // column permutation[row], component row
            for (uint32_t later = row + 1; later < n; later++)
            {
                inversions += permutation[row] > permutation[later] ? 1 : 0;
            }
        }
        total += inversions % 2 == 0 ? product : -product;
    }
    return total;
}

// A random integer matrix of determinant 1 or -1, entries small: the identity, then elementary column operations
// (a column plus or minus another) and swaps, so every entry stays under 2^12 and every product and sum of 21's
// formulas is exact in float32.
static void _unimodular(test::random_t *random, uint32_t n, int64_t *m)
{
    for (uint32_t index = 0; index < n * n; index++)
    {
        m[index] = index % (n + 1) == 0 ? 1 : 0;
    }
    for (uint32_t step = 0; step < 6; step++)
    {
        uint32_t to = static_cast<uint32_t>(test::below(random, n));
        uint32_t from = static_cast<uint32_t>(test::below(random, n));
        if (to == from)
        {
            for (uint32_t row = 0; row < n; row++)
            {
                int64_t kept = m[to * n + row];
                m[to * n + row] = m[((to + 1) % n) * n + row];
                m[((to + 1) % n) * n + row] = kept;
            }
            continue;
        }
        int64_t sign = test::below(random, 2) == 0 ? 1 : -1;
        bool small = true;
        for (uint32_t row = 0; row < n; row++)
        {
            int64_t next = m[to * n + row] + sign * m[from * n + row];
            small = small && next < 2048 && next > -2048;
        }
        for (uint32_t row = 0; row < n && small; row++)
        {
            m[to * n + row] += sign * m[from * n + row];
        }
    }
}

// Q13's exact cases: a determinant agrees with Leibniz's in exact integers; an integer matrix of determinant 1 or -1
// inverts exactly, its inverse times it the identity to the bit, which holds each of the sixteen cofactors' place and
// sign; a singular one's inverse is infinities and NaN, no trap.
void an_integer_matrix_of_determinant_one_inverts_exactly(test::context_t *context)
{
    test::random_t random = {test::seed(context)};
    uint32_t count = test::iterations(context, 200);
    bool all = true;
    for (uint32_t index = 0; index < count && all; index++)
    {
        uint32_t n = index % 2 == 0 ? 3 : 4;
        int64_t exact[16] = {};
        _unimodular(&random, n, exact);
        float m[16] = {};
        for (uint32_t at = 0; at < n * n; at++)
        {
            m[at] = static_cast<float>(exact[at]);
        }
        float determinant = 0.0f;
        _matrix(n == 3 ? matrix_function_t::determinant3 : matrix_function_t::determinant4, m, nullptr, 0.0f, &determinant);
        all = determinant == static_cast<float>(_leibniz(exact, n)) && (determinant == 1.0f || determinant == -1.0f);
        float inverse[16] = {};
        float product[16] = {};
        _matrix(n == 3 ? matrix_function_t::inverse3 : matrix_function_t::inverse4, m, nullptr, 0.0f, inverse);
        if (n == 3)
        {
            core::matrix_multiply<3>(inverse, m, product);
        }
        else
        {
            core::matrix_multiply<4>(inverse, m, product);
        }
        for (uint32_t at = 0; at < n * n && all; at++)
        {
            all = product[at] == (at % (n + 1) == 0 ? 1.0f : 0.0f);
        }
        if (!all)
        {
            printf("matrix %u of %u (n %u): determinant %g, Leibniz %lld\n", index, count, n, static_cast<double>(determinant), static_cast<long long>(_leibniz(exact, n)));
        }
    }
    PYCO_SCRIPT_CHECK(context, all);
    // A singular matrix: r = 1 / 0 = inf, each component a cofactor times inf, infinite or NaN; and no trap.
    const float singular[16] = {1.0f, 2.0f, 3.0f, 4.0f, 2.0f, 4.0f, 6.0f, 8.0f, 0.0f, 1.0f, 0.0f, 1.0f, 1.0f, 0.0f, 1.0f, 0.0f};
    float made[16] = {};
    _matrix(matrix_function_t::inverse4, singular, nullptr, 0.0f, made);
    bool unbounded = true;
    for (uint32_t at = 0; at < 16; at++)
    {
        unbounded = unbounded && (made[at] != made[at] || made[at] - made[at] != 0.0f);
    }
    PYCO_SCRIPT_CHECK(context, unbounded);
}

// slerp's three branches (Q13): d exactly 0.9995's float32 takes the acos branch, d one float past it the normalized
// mix; a NaN d makes every component NaN; opposite ends give `a`; t = 0 on the acos branch gives `a` exactly. And a
// quaternion's inverse: of a zero one every component NaN, of a unit one its conjugate.
void slerp_takes_its_three_branches(test::context_t *context)
{
    const float a[4] = {0.0f, 0.0f, 0.0f, 1.0f};
    float threshold = _f(core::SLERP_THRESHOLD_FLOAT32);
    float past = _f(core::SLERP_THRESHOLD_FLOAT32 + 1);
    float made[4] = {};
    for (uint32_t which = 0; which < 2; which++)
    {
        float d = which == 0 ? threshold : past;
        const float b[4] = {0.03162f, 0.0f, 0.0f, d}; // dot(a, b) is d exactly: every other product is a zero
        float t = 0.25f;
        _matrix(matrix_function_t::slerp, a, b, t, made);
        float expected[4] = {};
        if (which == 0)
        {
            bool decided = false;
            float angle = core::math_float32(core::math_function_t::acos, d, &decided);
            float share = core::math_float32(core::math_function_t::sin, angle * t, &decided) / core::math_float32(core::math_function_t::sin, angle, &decided);
            float rest = core::math_float32(core::math_function_t::cos, angle * t, &decided) - d * share;
            for (uint32_t index = 0; index < 4; index++)
            {
                expected[index] = a[index] * rest + b[index] * share;
            }
        }
        else
        {
            for (uint32_t index = 0; index < 4; index++)
            {
                expected[index] = core::math_mix(a[index], b[index], t);
            }
            core::vector_normalize(4, expected, expected);
        }
        PYCO_SCRIPT_CHECK(context, memcmp(made, expected, sizeof(expected)) == 0);
    }
    const float nan_b[4] = {0.0f, 0.0f, 0.0f, _f(0x7FC00000u)};
    _matrix(matrix_function_t::slerp, a, nan_b, 0.5f, made);
    PYCO_SCRIPT_CHECK(context, made[0] != made[0] && made[1] != made[1] && made[2] != made[2] && made[3] != made[3]);
    const float opposite[4] = {0.0f, 0.0f, 0.0f, -1.0f};
    _matrix(matrix_function_t::slerp, a, opposite, 0.75f, made);
    PYCO_SCRIPT_CHECK(context, memcmp(made, a, sizeof(a)) == 0);
    const float half_turn[4] = {0.0f, 0.70710677f, 0.0f, 0.70710677f};
    _matrix(matrix_function_t::slerp, a, half_turn, 0.0f, made);
    PYCO_SCRIPT_CHECK(context, memcmp(made, a, sizeof(a)) == 0);
    const float zero[4] = {};
    _matrix(matrix_function_t::inverse_quaternion, zero, nullptr, 0.0f, made);
    PYCO_SCRIPT_CHECK(context, made[0] != made[0] && made[1] != made[1] && made[2] != made[2] && made[3] != made[3]);
    const float unit[4] = {0.0f, 0.6f, 0.0f, 0.8f}; // dot 1 exactly? 0.36 + 0.64 rounds to 1 in float32
    float inverse[4] = {};
    float conjugate[4] = {};
    _matrix(matrix_function_t::inverse_quaternion, unit, nullptr, 0.0f, inverse);
    _matrix(matrix_function_t::conjugate, unit, nullptr, 0.0f, conjugate);
    float dot = core::vector_dot(4, unit, unit);
    PYCO_SCRIPT_CHECK(context, dot != 1.0f || memcmp(inverse, conjugate, sizeof(inverse)) == 0);
}

// rotation3 and rotation rotate as 15's `q * v` does, to within a few units in the last place (two formulas, not one
// bit pattern), over random unit quaternions; rotation's fourth row and column are the identity's.
void a_rotation_matrix_rotates_as_its_quaternion(test::context_t *context)
{
    test::random_t random = {test::seed(context)};
    bool all = true;
    for (uint32_t index = 0; index < test::iterations(context, 500) && all; index++)
    {
        float q[4];
        for (uint32_t at = 0; at < 4; at++)
        {
            q[at] = static_cast<float>(static_cast<int64_t>(test::below(&random, 2001)) - 1000) / 1000.0f;
        }
        core::vector_normalize(4, q, q);
        float v[3] = {1.5f, -0.25f, 2.0f};
        float by_quaternion[3] = {};
        core::quaternion_rotate(q, v, by_quaternion);
        float m3[9] = {};
        float m4[16] = {};
        _matrix(matrix_function_t::rotation3, q, nullptr, 0.0f, m3);
        _matrix(matrix_function_t::rotation4, q, nullptr, 0.0f, m4);
        float by_matrix[3] = {};
        core::matrix_vector<3>(m3, v, by_matrix);
        for (uint32_t at = 0; at < 3; at++)
        {
            float difference = by_matrix[at] - by_quaternion[at];
            all = all && (difference < 1e-5f && difference > -1e-5f);
            all = all && m4[at * 4 + 3] == 0.0f && m4[12 + at] == 0.0f;
            for (uint32_t row = 0; row < 3; row++)
            {
                all = all && core::bits_of(m4[at * 4 + row]) == core::bits_of(m3[at * 3 + row]);
            }
        }
        all = all && m4[15] == 1.0f;
    }
    PYCO_SCRIPT_CHECK(context, all);
}
