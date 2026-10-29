// tests/core/scalar_tests.cpp - 03's scalar operations (core/scalars.h, plans/003 04 K2) and the exact integers of
// constant expressions (core/exact_integer.cpp), each against a reference computed another way: every pair of 8-bit
// operands against wide arithmetic, random 32- and 64-bit operands against exact integers, the float remainder against
// libm's fmod, and the exact integers against the compiler's 128-bit type where it has one.

#include "cases.h"

#include <pyco-script/src/internal.h>

#include <math.h>
#include <string.h>

using namespace pyco_script;

// A trap the reference finds from a wide result: integer_overflow when it is outside [minimum, maximum].
static core::scalar_trap_t _range_trap(int64_t wide, int64_t minimum, int64_t maximum)
{
    return wide < minimum || wide > maximum ? core::scalar_trap_t::integer_overflow : core::scalar_trap_t::none;
}

// Checks one operation's trap and, when there is none, its result, against the reference's.
template <typename T>
static bool _same(core::scalar_trap_t trap, T result, core::scalar_trap_t expected_trap, int64_t expected)
{
    return trap == expected_trap && (trap != core::scalar_trap_t::none || static_cast<int64_t>(result) == expected);
}

// Every pair of operands of one 8-bit type, through each arithmetic operator, against the same arithmetic in int64.
template <typename T>
static uint32_t _eight_bit_arithmetic_mismatches()
{
    using traits = core::scalar_traits_t<T>;
    uint32_t mismatches = 0;
    for (int64_t first = traits::minimum; first <= traits::maximum; first++)
    {
        for (int64_t second = traits::minimum; second <= traits::maximum; second++)
        {
            T a = static_cast<T>(first);
            T b = static_cast<T>(second);
            T result = 0;
            mismatches += _same(core::add(a, b, &result), result, _range_trap(first + second, traits::minimum, traits::maximum), first + second) ? 0 : 1;
            mismatches += _same(core::subtract(a, b, &result), result, _range_trap(first - second, traits::minimum, traits::maximum), first - second) ? 0 : 1;
            mismatches += _same(core::multiply(a, b, &result), result, _range_trap(first * second, traits::minimum, traits::maximum), first * second) ? 0 : 1;
            if (second == 0)
            {
                mismatches += core::divide(a, b, &result) == core::scalar_trap_t::division_by_zero ? 0 : 1;
                mismatches += core::remainder(a, b, &result) == core::scalar_trap_t::division_by_zero ? 0 : 1;
            }
            else
            {
                // C's int64 division truncates toward zero and its remainder takes the dividend's sign, as 03's do.
                mismatches += _same(core::divide(a, b, &result), result, _range_trap(first / second, traits::minimum, traits::maximum), first / second) ? 0 : 1;
                mismatches += _same(core::remainder(a, b, &result), result, core::scalar_trap_t::none, first % second) ? 0 : 1;
            }
            // The wrapping forms are the exact result modulo 2^8, read back as T.
            mismatches += core::wrapping_add(a, b) == static_cast<T>(static_cast<uint8_t>(first + second)) ? 0 : 1;
            mismatches += core::wrapping_subtract(a, b) == static_cast<T>(static_cast<uint8_t>(first - second)) ? 0 : 1;
            mismatches += core::wrapping_multiply(a, b) == static_cast<T>(static_cast<uint8_t>(first * second)) ? 0 : 1;
            // The saturating forms clamp the exact result.
            int64_t sum = first + second < traits::minimum ? traits::minimum : (first + second > traits::maximum ? traits::maximum : first + second);
            int64_t difference = first - second < traits::minimum ? traits::minimum : (first - second > traits::maximum ? traits::maximum : first - second);
            int64_t product = first * second < traits::minimum ? traits::minimum : (first * second > traits::maximum ? traits::maximum : first * second);
            mismatches += core::saturating_add(a, b) == static_cast<T>(sum) ? 0 : 1;
            mismatches += core::saturating_subtract(a, b) == static_cast<T>(difference) ? 0 : 1;
            mismatches += core::saturating_multiply(a, b) == static_cast<T>(product) ? 0 : 1;
            // Shifts by a count of another type, in and out of range; rotations by any count.
            T shifted = 0;
            if (second < 0 || second >= 8)
            {
                mismatches += core::shift_left(a, static_cast<int16_t>(second), &shifted) == core::scalar_trap_t::shift_out_of_range ? 0 : 1;
                mismatches += core::shift_right(a, static_cast<int16_t>(second), &shifted) == core::scalar_trap_t::shift_out_of_range ? 0 : 1;
            }
            else
            {
                uint8_t bits = static_cast<uint8_t>(first);
                T left = static_cast<T>(static_cast<uint8_t>(bits << second));
                // An arithmetic shift is a division rounding toward negative infinity.
                T right = traits::is_signed ? static_cast<T>(first < 0 ? -((-first + (1 << second) - 1) >> second) : first >> second) : static_cast<T>(bits >> second);
                mismatches += core::shift_left(a, static_cast<int16_t>(second), &shifted) == core::scalar_trap_t::none && shifted == left ? 0 : 1;
                mismatches += core::shift_right(a, static_cast<int16_t>(second), &shifted) == core::scalar_trap_t::none && shifted == right ? 0 : 1;
            }
            uint32_t by = static_cast<uint32_t>(((second % 8) + 8) % 8);
            uint8_t bits = static_cast<uint8_t>(first);
            T rotated = static_cast<T>(static_cast<uint8_t>((bits << by) | (bits >> ((8 - by) % 8))));
            mismatches += core::rotate_left(a, static_cast<int16_t>(second)) == rotated ? 0 : 1;
            mismatches += core::rotate_right(a, static_cast<int16_t>(-second)) == rotated ? 0 : 1;
            mismatches += core::minimum(a, b) == static_cast<T>(first < second ? first : second) ? 0 : 1;
            mismatches += core::maximum(a, b) == static_cast<T>(first > second ? first : second) ? 0 : 1;
        }
        T a = static_cast<T>(first);
        T negated = 0;
        if constexpr (traits::is_signed)
        {
            mismatches += _same(core::negate(a, &negated), negated, _range_trap(-first, traits::minimum, traits::maximum), -first) ? 0 : 1;
        }
        mismatches += _same(core::absolute(a, &negated), negated, _range_trap(first < 0 ? -first : first, traits::minimum, traits::maximum), first < 0 ? -first : first) ? 0 : 1;
        mismatches += core::wrapping_negate(a) == static_cast<T>(static_cast<uint8_t>(-first)) ? 0 : 1;
        int64_t saturated = -first < traits::minimum ? traits::minimum : (-first > traits::maximum ? traits::maximum : -first);
        mismatches += core::saturating_negate(a) == static_cast<T>(saturated) ? 0 : 1;
    }
    return mismatches;
}

void eight_bit_arithmetic_matches_wide_arithmetic(test::context_t *context)
{
    PYCO_SCRIPT_CHECK_EQUAL(context, _eight_bit_arithmetic_mismatches<int8_t>(), 0u);
    PYCO_SCRIPT_CHECK_EQUAL(context, _eight_bit_arithmetic_mismatches<uint8_t>(), 0u);
}

// A random value of T, biased toward the edges where the traps are.
template <typename T>
static T _random(test::random_t *random)
{
    using traits = core::scalar_traits_t<T>;
    uint64_t bits = test::next(random);
    switch (test::below(random, 8))
    {
    case 0:
        return traits::minimum;
    case 1:
        return traits::maximum;
    case 2:
        return static_cast<T>(static_cast<int64_t>(bits % 5) - 2);
    case 3:
        return static_cast<T>(static_cast<uint64_t>(traits::maximum) - bits % 4);
    default:
        return static_cast<T>(bits);
    }
}

static core::exact_integer_t _exact(int64_t value)
{
    return core::exact_from_signed(value);
}

template <typename T>
static core::exact_integer_t _exact_of(T value)
{
    if constexpr (core::scalar_traits_t<T>::is_signed)
    {
        return core::exact_from_signed(static_cast<int64_t>(value));
    }
    else
    {
        return core::exact_from_unsigned(static_cast<uint64_t>(value));
    }
}

// The exact result clamped to T's range, as the saturating forms give it.
template <typename T>
static T _saturated(const core::exact_integer_t &exact)
{
    using traits = core::scalar_traits_t<T>;
    uint64_t bits = 0;
    if (core::fits(exact, traits::bits, traits::is_signed, &bits))
    {
        return static_cast<T>(bits);
    }
    return exact.negative ? traits::minimum : traits::maximum;
}

// An operation's trap and result against the exact result: integer_overflow exactly when it does not fit T.
template <typename T>
static bool _matches_exact(core::scalar_trap_t trap, T result, const core::exact_integer_t &exact)
{
    using traits = core::scalar_traits_t<T>;
    uint64_t bits = 0;
    bool fits = core::fits(exact, traits::bits, traits::is_signed, &bits);
    if (!fits)
    {
        return trap == core::scalar_trap_t::integer_overflow;
    }
    return trap == core::scalar_trap_t::none && result == static_cast<T>(bits);
}

template <typename T>
static uint32_t _wide_arithmetic_mismatches(test::random_t *random, uint32_t count)
{
    uint32_t mismatches = 0;
    for (uint32_t iteration = 0; iteration < count; iteration++)
    {
        T a = _random<T>(random);
        T b = _random<T>(random);
        core::exact_integer_t first = _exact_of(a);
        core::exact_integer_t second = _exact_of(b);
        core::exact_integer_t exact = {};
        T result = 0;
        // 64-bit operands never take the exact results near 2^128, so these never refuse.
        mismatches += core::add(first, second, &exact) ? 0 : 1;
        mismatches += _matches_exact(core::add(a, b, &result), result, exact) ? 0 : 1;
        mismatches += core::saturating_add(a, b) == _saturated<T>(exact) ? 0 : 1;
        mismatches += core::wrapping_add(a, b) == static_cast<T>(core::low_bits(exact)) ? 0 : 1;
        mismatches += core::subtract(first, second, &exact) ? 0 : 1;
        mismatches += _matches_exact(core::subtract(a, b, &result), result, exact) ? 0 : 1;
        mismatches += core::saturating_subtract(a, b) == _saturated<T>(exact) ? 0 : 1;
        mismatches += core::wrapping_subtract(a, b) == static_cast<T>(core::low_bits(exact)) ? 0 : 1;
        mismatches += core::multiply(first, second, &exact) ? 0 : 1;
        mismatches += _matches_exact(core::multiply(a, b, &result), result, exact) ? 0 : 1;
        mismatches += core::saturating_multiply(a, b) == _saturated<T>(exact) ? 0 : 1;
        mismatches += core::wrapping_multiply(a, b) == static_cast<T>(core::low_bits(exact)) ? 0 : 1;
        if (b != 0)
        {
            mismatches += _matches_exact(core::divide(a, b, &result), result, core::divide(first, second)) ? 0 : 1;
            mismatches += _matches_exact(core::remainder(a, b, &result), result, core::remainder(first, second)) ? 0 : 1;
        }
    }
    return mismatches;
}

void wide_arithmetic_matches_exact_integers(test::context_t *context)
{
    test::random_t random = {.state = test::seed(context)};
    uint32_t count = test::iterations(context, 20000);
    PYCO_SCRIPT_CHECK_EQUAL(context, _wide_arithmetic_mismatches<int16_t>(&random, count), 0u);
    PYCO_SCRIPT_CHECK_EQUAL(context, _wide_arithmetic_mismatches<int32_t>(&random, count), 0u);
    PYCO_SCRIPT_CHECK_EQUAL(context, _wide_arithmetic_mismatches<int64_t>(&random, count), 0u);
    PYCO_SCRIPT_CHECK_EQUAL(context, _wide_arithmetic_mismatches<uint16_t>(&random, count), 0u);
    PYCO_SCRIPT_CHECK_EQUAL(context, _wide_arithmetic_mismatches<uint32_t>(&random, count), 0u);
    PYCO_SCRIPT_CHECK_EQUAL(context, _wide_arithmetic_mismatches<uint64_t>(&random, count), 0u);
}

void division_edges_trap_as_03_says(test::context_t *context)
{
    int32_t result = 0;
    PYCO_SCRIPT_CHECK(context, core::divide(INT32_MIN, -1, &result) == core::scalar_trap_t::integer_overflow);
    PYCO_SCRIPT_CHECK(context, core::remainder(INT32_MIN, -1, &result) == core::scalar_trap_t::none && result == 0);
    int64_t wide = 0;
    PYCO_SCRIPT_CHECK(context, core::divide(INT64_MIN, static_cast<int64_t>(-1), &wide) == core::scalar_trap_t::integer_overflow);
    PYCO_SCRIPT_CHECK(context, core::remainder(INT64_MIN, static_cast<int64_t>(-1), &wide) == core::scalar_trap_t::none && wide == 0);
    PYCO_SCRIPT_CHECK(context, core::divide(-7, 2, &result) == core::scalar_trap_t::none && result == -3);
    PYCO_SCRIPT_CHECK(context, core::remainder(-7, 2, &result) == core::scalar_trap_t::none && result == -1);
    PYCO_SCRIPT_CHECK(context, core::remainder(7, -2, &result) == core::scalar_trap_t::none && result == 1);
    uint32_t count = 0;
    PYCO_SCRIPT_CHECK(context, core::subtract(0u, 1u, &count) == core::scalar_trap_t::integer_overflow);
    PYCO_SCRIPT_CHECK(context, core::shift_left(1, 31, &result) == core::scalar_trap_t::none && result == INT32_MIN);
    PYCO_SCRIPT_CHECK(context, core::shift_right(-16, 2, &result) == core::scalar_trap_t::none && result == -4);
    PYCO_SCRIPT_CHECK(context, core::shift_left(1, 32, &result) == core::scalar_trap_t::shift_out_of_range);
    PYCO_SCRIPT_CHECK(context, core::shift_left(1, static_cast<uint64_t>(1) << 40, &result) == core::scalar_trap_t::shift_out_of_range);
    PYCO_SCRIPT_CHECK(context, core::shift_right(1, -1, &result) == core::scalar_trap_t::shift_out_of_range);
    PYCO_SCRIPT_CHECK_EQUAL(context, core::rotate_left(0x80000001u, 1), 3u);
    PYCO_SCRIPT_CHECK_EQUAL(context, core::wrapping_multiply(2654435769u, 3u), 3668340011u);
    PYCO_SCRIPT_CHECK_EQUAL(context, core::wrapping_subtract(static_cast<int8_t>(-128), static_cast<int8_t>(1)), static_cast<int8_t>(127));
}

// Floats: the remainder is exact, so it equals libm's fmod bit for bit; specials included.
template <typename F>
static uint32_t _remainder_mismatches(test::random_t *random, uint32_t count)
{
    using bits_t = typename core::scalar_traits_t<F>::bits_t;
    uint32_t mismatches = 0;
    for (uint32_t iteration = 0; iteration < count; iteration++)
    {
        bits_t first_bits = static_cast<bits_t>(test::next(random));
        bits_t second_bits = static_cast<bits_t>(test::next(random));
        // Half the time the two exponents are near each other, where the remainder's long division is short.
        if (test::below(random, 2))
        {
            constexpr uint32_t shift = sizeof(F) == 4 ? 23 : 52;
            bits_t exponent_mask = static_cast<bits_t>(static_cast<bits_t>(sizeof(F) == 4 ? 0xFF : 0x7FF) << shift);
            second_bits = static_cast<bits_t>((second_bits & ~exponent_mask) | (first_bits & exponent_mask));
            second_bits = static_cast<bits_t>(second_bits - (static_cast<bits_t>(test::below(random, 4)) << shift));
        }
        F first = 0;
        F second = 0;
        memcpy(&first, &first_bits, sizeof(F));
        memcpy(&second, &second_bits, sizeof(F));
        F ours = core::float_remainder(first, second);
        F theirs = 0;
        if constexpr (sizeof(F) == 4)
        {
            theirs = fmodf(first, second);
        }
        else
        {
            theirs = fmod(first, second);
        }
        bool both_nan = ours != ours && theirs != theirs;
        mismatches += both_nan || core::bits_of(ours) == core::bits_of(theirs) ? 0 : 1;
    }
    return mismatches;
}

void float_remainder_is_fmod(test::context_t *context)
{
    test::random_t random = {.state = test::seed(context)};
    uint32_t count = test::iterations(context, 200000);
    PYCO_SCRIPT_CHECK_EQUAL(context, _remainder_mismatches<float32_t>(&random, count), 0u);
    PYCO_SCRIPT_CHECK_EQUAL(context, _remainder_mismatches<float64_t>(&random, count), 0u);
    float64_t zero = 0.0;
    float64_t infinity = 1.0 / zero;
    PYCO_SCRIPT_CHECK_EQUAL(context, core::float_remainder(-7.5, 2.0), -1.5);
    PYCO_SCRIPT_CHECK(context, core::float_remainder(1.0, zero) != core::float_remainder(1.0, zero));
    PYCO_SCRIPT_CHECK(context, core::float_remainder(infinity, 2.0) != core::float_remainder(infinity, 2.0));
    PYCO_SCRIPT_CHECK_EQUAL(context, core::float_remainder(3.0, infinity), 3.0);
    PYCO_SCRIPT_CHECK(context, core::bits_of(core::float_remainder(-4.0, 2.0)) == core::bits_of(-0.0));
    PYCO_SCRIPT_CHECK_EQUAL(context, core::float_remainder(5.0e-324, 3.0), 5.0e-324);
}

void float_functions_follow_ieee_2019(test::context_t *context)
{
    float64_t zero = 0.0;
    float64_t nan = zero / zero;
    float64_t result = 0;
    PYCO_SCRIPT_CHECK(context, core::minimum(nan, 1.0) != core::minimum(nan, 1.0));
    PYCO_SCRIPT_CHECK(context, core::minimum(1.0, nan) != core::minimum(1.0, nan));
    PYCO_SCRIPT_CHECK(context, core::maximum(nan, 1.0) != core::maximum(nan, 1.0));
    PYCO_SCRIPT_CHECK(context, core::maximum(1.0, nan) != core::maximum(1.0, nan));
    PYCO_SCRIPT_CHECK(context, core::bits_of(core::minimum(-zero, zero)) == core::bits_of(-zero));
    PYCO_SCRIPT_CHECK(context, core::bits_of(core::minimum(zero, -zero)) == core::bits_of(-zero));
    PYCO_SCRIPT_CHECK(context, core::bits_of(core::maximum(-zero, zero)) == core::bits_of(zero));
    PYCO_SCRIPT_CHECK(context, core::bits_of(core::maximum(zero, -zero)) == core::bits_of(zero));
    PYCO_SCRIPT_CHECK_EQUAL(context, core::clamp(150, 0, 100), 100);
    PYCO_SCRIPT_CHECK_EQUAL(context, core::clamp(5, 10, 3), 3); // low above high gives high
    PYCO_SCRIPT_CHECK(context, core::absolute(-zero, &result) == core::scalar_trap_t::none && core::bits_of(result) == core::bits_of(zero));
    PYCO_SCRIPT_CHECK(context, core::absolute(-2.5, &result) == core::scalar_trap_t::none && result == 2.5);
    int32_t magnitude = 0;
    PYCO_SCRIPT_CHECK(context, core::absolute(INT32_MIN, &magnitude) == core::scalar_trap_t::integer_overflow);
    PYCO_SCRIPT_CHECK(context, core::negate(-zero, &result) == core::scalar_trap_t::none && core::bits_of(result) == core::bits_of(zero));
}

// Float to integer: in range exactly when the truncated value is, against libm's trunc; NaN and the infinities trap.
template <typename To, typename From>
static uint32_t _truncation_mismatches(test::random_t *random, uint32_t count)
{
    using traits = core::scalar_traits_t<To>;
    uint32_t mismatches = 0;
    for (uint32_t iteration = 0; iteration < count; iteration++)
    {
        From value = 0;
        switch (test::below(random, 4))
        {
        case 0:
        {
            // Near the bounds, where the comparisons are decided.
            float64_t edge = test::below(random, 2) ? static_cast<float64_t>(traits::maximum) : static_cast<float64_t>(traits::minimum);
            value = static_cast<From>(edge + (static_cast<float64_t>(test::below(random, 2001)) - 1000.0) / 256.0 * (edge == 0 ? 1.0 : fabs(edge) / 1e6 + 1.0));
            break;
        }
        case 1:
            value = static_cast<From>(static_cast<float64_t>(static_cast<int64_t>(test::next(random))) / static_cast<float64_t>(1ull << test::below(random, 63)));
            break;
        default:
        {
            typename core::scalar_traits_t<From>::bits_t bits = static_cast<typename core::scalar_traits_t<From>::bits_t>(test::next(random));
            memcpy(&value, &bits, sizeof(value));
            break;
        }
        }
        To result = 0;
        core::scalar_trap_t trap = core::convert(value, &result);
        float64_t truncated = trunc(static_cast<float64_t>(value));
        bool in_range = value == value && truncated >= static_cast<float64_t>(traits::minimum) && truncated <= static_cast<float64_t>(traits::maximum);
        // float64 can't hold every int64 and uint64 bound: 2^63 and 2^64 are just past the largest values.
        if constexpr (traits::bits == 64)
        {
            in_range = value == value && truncated >= static_cast<float64_t>(traits::minimum) && truncated < (traits::is_signed ? 9223372036854775808.0 : 18446744073709551616.0);
        }
        if (in_range)
        {
            mismatches += trap == core::scalar_trap_t::none && static_cast<float64_t>(result) == truncated ? 0 : 1;
        }
        else
        {
            mismatches += trap == core::scalar_trap_t::conversion_out_of_range ? 0 : 1;
        }
    }
    return mismatches;
}

void float_to_integer_traps_exactly_outside_the_range(test::context_t *context)
{
    test::random_t random = {.state = test::seed(context)};
    uint32_t count = test::iterations(context, 20000);
    PYCO_SCRIPT_CHECK_EQUAL(context, (_truncation_mismatches<int8_t, float32_t>(&random, count)), 0u);
    PYCO_SCRIPT_CHECK_EQUAL(context, (_truncation_mismatches<int16_t, float32_t>(&random, count)), 0u);
    PYCO_SCRIPT_CHECK_EQUAL(context, (_truncation_mismatches<int32_t, float32_t>(&random, count)), 0u);
    PYCO_SCRIPT_CHECK_EQUAL(context, (_truncation_mismatches<int64_t, float32_t>(&random, count)), 0u);
    PYCO_SCRIPT_CHECK_EQUAL(context, (_truncation_mismatches<uint8_t, float32_t>(&random, count)), 0u);
    PYCO_SCRIPT_CHECK_EQUAL(context, (_truncation_mismatches<uint32_t, float32_t>(&random, count)), 0u);
    PYCO_SCRIPT_CHECK_EQUAL(context, (_truncation_mismatches<uint64_t, float32_t>(&random, count)), 0u);
    PYCO_SCRIPT_CHECK_EQUAL(context, (_truncation_mismatches<int8_t, float64_t>(&random, count)), 0u);
    PYCO_SCRIPT_CHECK_EQUAL(context, (_truncation_mismatches<int32_t, float64_t>(&random, count)), 0u);
    PYCO_SCRIPT_CHECK_EQUAL(context, (_truncation_mismatches<int64_t, float64_t>(&random, count)), 0u);
    PYCO_SCRIPT_CHECK_EQUAL(context, (_truncation_mismatches<uint16_t, float64_t>(&random, count)), 0u);
    PYCO_SCRIPT_CHECK_EQUAL(context, (_truncation_mismatches<uint64_t, float64_t>(&random, count)), 0u);
    int32_t result = 0;
    PYCO_SCRIPT_CHECK(context, core::convert(-2147483648.75, &result) == core::scalar_trap_t::none && result == INT32_MIN);
    PYCO_SCRIPT_CHECK(context, core::convert(-2147483649.0, &result) == core::scalar_trap_t::conversion_out_of_range);
    PYCO_SCRIPT_CHECK(context, core::convert(2147483647.99, &result) == core::scalar_trap_t::none && result == INT32_MAX);
    PYCO_SCRIPT_CHECK(context, core::convert(2147483648.0, &result) == core::scalar_trap_t::conversion_out_of_range);
    uint8_t small = 0;
    PYCO_SCRIPT_CHECK(context, core::convert(-0.75f, &small) == core::scalar_trap_t::none && small == 0);
    PYCO_SCRIPT_CHECK(context, core::convert(-1.0f, &small) == core::scalar_trap_t::conversion_out_of_range);
}

void conversions_are_03s_table(test::context_t *context)
{
    uint8_t small = 0;
    PYCO_SCRIPT_CHECK(context, core::convert(300, &small) == core::scalar_trap_t::conversion_out_of_range);
    PYCO_SCRIPT_CHECK(context, core::convert(200, &small) == core::scalar_trap_t::none && small == 200);
    PYCO_SCRIPT_CHECK(context, core::convert(-1, &small) == core::scalar_trap_t::conversion_out_of_range);
    int64_t wide = 0;
    PYCO_SCRIPT_CHECK(context, core::convert(UINT64_MAX, &wide) == core::scalar_trap_t::conversion_out_of_range);
    PYCO_SCRIPT_CHECK(context, core::convert(static_cast<uint64_t>(INT64_MAX), &wide) == core::scalar_trap_t::none && wide == INT64_MAX);
    float32_t single = 0;
    PYCO_SCRIPT_CHECK(context, core::convert(16777217, &single) == core::scalar_trap_t::none && single == 16777216.0f);
    PYCO_SCRIPT_CHECK(context, core::convert(1e300, &single) == core::scalar_trap_t::none && single == static_cast<float32_t>(1e300));
    int32_t flag = 0;
    PYCO_SCRIPT_CHECK(context, core::convert(true, &flag) == core::scalar_trap_t::none && flag == 1);
    float64_t ratio = 0;
    PYCO_SCRIPT_CHECK(context, core::convert(false, &ratio) == core::scalar_trap_t::none && ratio == 0.0);
    // The deliberate conversions of 03's examples.
    float64_t zero = 0.0;
    PYCO_SCRIPT_CHECK_EQUAL(context, (core::saturating_convert<uint8_t>(-5)), static_cast<uint8_t>(0));
    PYCO_SCRIPT_CHECK_EQUAL(context, (core::saturating_convert<int32_t>(zero / zero)), 0);
    PYCO_SCRIPT_CHECK_EQUAL(context, (core::saturating_convert<int32_t>(1e20)), INT32_MAX);
    PYCO_SCRIPT_CHECK_EQUAL(context, (core::saturating_convert<int32_t>(-1e20)), INT32_MIN);
    PYCO_SCRIPT_CHECK_EQUAL(context, (core::saturating_convert<float32_t>(1e300)), 3.4028235e+38f);
    PYCO_SCRIPT_CHECK_EQUAL(context, (core::saturating_convert<float32_t>(-1.0 / zero)), -3.4028235e+38f);
    PYCO_SCRIPT_CHECK_EQUAL(context, (core::saturating_convert<uint64_t>(-1)), static_cast<uint64_t>(0));
    PYCO_SCRIPT_CHECK_EQUAL(context, (core::wrapping_convert<int8_t>(200)), static_cast<int8_t>(-56));
    PYCO_SCRIPT_CHECK_EQUAL(context, (core::wrapping_convert<uint16_t>(static_cast<int64_t>(-1))), static_cast<uint16_t>(65535));
    PYCO_SCRIPT_CHECK_EQUAL(context, (core::bit_cast<uint32_t>(1.0f)), 1065353216u);
    PYCO_SCRIPT_CHECK_EQUAL(context, (core::bit_cast<int32_t>(static_cast<float32_t>(zero / zero))), 2143289344);
    PYCO_SCRIPT_CHECK_EQUAL(context, (core::bit_cast<uint64_t>(-(zero / zero))), 0x7FF8000000000000ull);
    PYCO_SCRIPT_CHECK_EQUAL(context, (core::bit_cast<float32_t>(0x3F800000u)), 1.0f);
}

// ---- exact integers -------------------------------------------------------------------------------------------------

static core::exact_integer_t _exact_of_parts(uint64_t high, uint64_t low, bool negative)
{
    return core::exact_integer({.low = low, .high = high}, negative);
}

static bool _equal(const core::exact_integer_t &first, const core::exact_integer_t &second)
{
    return first.negative == second.negative && first.magnitude.low == second.magnitude.low && first.magnitude.high == second.magnitude.high;
}

void exact_integers_keep_the_2_128_bound(test::context_t *context)
{
    core::exact_integer_t largest = _exact_of_parts(UINT64_MAX, UINT64_MAX, false);
    core::exact_integer_t one = _exact(1);
    core::exact_integer_t result = {};
    PYCO_SCRIPT_CHECK(context, !core::add(largest, one, &result));
    PYCO_SCRIPT_CHECK(context, !core::subtract(core::negate(largest), one, &result));
    PYCO_SCRIPT_CHECK(context, core::add(largest, core::negate(one), &result) && _equal(result, _exact_of_parts(UINT64_MAX, UINT64_MAX - 1, false)));
    // 02's example: (1 << 127) * 2 is 2^128, the first value past the bound.
    core::exact_integer_t top = {};
    PYCO_SCRIPT_CHECK(context, core::shift_left(one, 127, &top) && _equal(top, _exact_of_parts(1ull << 63, 0, false)));
    PYCO_SCRIPT_CHECK(context, !core::multiply(top, _exact(2), &result));
    PYCO_SCRIPT_CHECK(context, !core::shift_left(one, 128, &result));
    PYCO_SCRIPT_CHECK(context, !core::shift_left(one, UINT64_MAX, &result));
    PYCO_SCRIPT_CHECK(context, core::shift_left(_exact(0), UINT64_MAX, &result) && core::is_zero(result));
    PYCO_SCRIPT_CHECK(context, core::multiply(top, _exact(-1), &result) && result.negative);
    // ~(2^128 - 1) is -2^128, the one value of two's complement past the bound.
    PYCO_SCRIPT_CHECK(context, !core::bit_not(largest, &result));
    PYCO_SCRIPT_CHECK(context, core::bit_not(_exact(5), &result) && _equal(result, _exact(-6)));
    PYCO_SCRIPT_CHECK(context, core::bit_not(_exact(-1), &result) && core::is_zero(result) && !result.negative);
    // Zero is never negative.
    PYCO_SCRIPT_CHECK(context, !core::negate(_exact(0)).negative);
    PYCO_SCRIPT_CHECK(context, core::multiply(_exact(-3), _exact(0), &result) && !result.negative);
    PYCO_SCRIPT_CHECK(context, !core::remainder(_exact(-4), _exact(2)).negative);
    // 02's BIG: (1 << 100) >> 70 is 2^30.
    core::exact_integer_t big = {};
    PYCO_SCRIPT_CHECK(context, core::shift_left(one, 100, &big) && _equal(core::shift_right(big, 70), _exact(1073741824)));
    PYCO_SCRIPT_CHECK(context, _equal(core::shift_right(_exact(-1), 200), _exact(-1)));
    PYCO_SCRIPT_CHECK(context, _equal(core::shift_right(_exact(-5), 1), _exact(-3)));
    PYCO_SCRIPT_CHECK(context, _equal(core::shift_right(_exact(5), 200), _exact(0)));
}

void exact_integers_fit_types_exactly(test::context_t *context)
{
    uint64_t bits = 0;
    PYCO_SCRIPT_CHECK(context, core::fits(_exact(-128), 8, true, &bits) && static_cast<int8_t>(bits) == -128);
    PYCO_SCRIPT_CHECK(context, !core::fits(_exact(-129), 8, true, &bits));
    PYCO_SCRIPT_CHECK(context, !core::fits(_exact(128), 8, true, &bits));
    PYCO_SCRIPT_CHECK(context, core::fits(_exact(255), 8, false, &bits) && bits == 255);
    PYCO_SCRIPT_CHECK(context, !core::fits(_exact(-1), 64, false, &bits));
    PYCO_SCRIPT_CHECK(context, core::fits(core::exact_from_unsigned(UINT64_MAX), 64, false, &bits) && bits == UINT64_MAX);
    PYCO_SCRIPT_CHECK(context, !core::fits(core::exact_from_unsigned(UINT64_MAX), 64, true, &bits));
    PYCO_SCRIPT_CHECK(context, core::fits(_exact(INT64_MIN), 64, true, &bits) && static_cast<int64_t>(bits) == INT64_MIN);
    PYCO_SCRIPT_CHECK(context, !core::fits(_exact(3000000000), 32, true, &bits));
    PYCO_SCRIPT_CHECK(context, !core::fits(_exact_of_parts(1, 0, false), 64, false, &bits));
    PYCO_SCRIPT_CHECK_EQUAL(context, core::low_bits(_exact(-1)), UINT64_MAX);
    PYCO_SCRIPT_CHECK_EQUAL(context, core::low_bits(_exact_of_parts(7, 200, false)), static_cast<uint64_t>(200));
}

void exact_integers_round_to_floats(test::context_t *context)
{
    bool exact = false;
    bool finite = false;
    PYCO_SCRIPT_CHECK(context, core::to_float32(_exact(16777217), &exact, &finite) == 16777216.0f && !exact && finite);
    PYCO_SCRIPT_CHECK(context, core::to_float32(_exact(16777216), &exact, &finite) == 16777216.0f && exact);
    PYCO_SCRIPT_CHECK(context, core::to_float32(_exact(16777219), &exact, &finite) == 16777220.0f && !exact); // a tie, to even
    PYCO_SCRIPT_CHECK(context, core::to_float64(_exact(-9007199254740993), &exact) == -9007199254740992.0 && !exact);
    PYCO_SCRIPT_CHECK(context, core::to_float64(_exact(2147483647), &exact) == 2147483647.0 && exact);
    core::exact_integer_t largest = _exact_of_parts(UINT64_MAX, UINT64_MAX, false);
    PYCO_SCRIPT_CHECK(context, core::to_float64(largest, &exact) == 340282366920938463463374607431768211456.0 && !exact);
    float32_t infinite = core::to_float32(largest, &exact, &finite);
    PYCO_SCRIPT_CHECK(context, !finite && infinite > 3.4028235e+38f);
    // float32's largest finite value is 2^128 - 2^104; halfway to 2^128 rounds up, to an infinity.
    PYCO_SCRIPT_CHECK(context, core::to_float32(_exact_of_parts(UINT64_MAX << 40, 0, false), &exact, &finite) == 3.4028235e+38f && exact && finite);
    core::to_float32(_exact_of_parts((UINT64_MAX << 40) | (1ull << 39), 0, false), &exact, &finite);
    PYCO_SCRIPT_CHECK(context, !finite);
}

void exact_integers_truncate_decimals(test::context_t *context)
{
    struct row_t
    {
        const char *literal;
        int64_t truncated;
    };
    const row_t ROWS[] = {
        {"2147483647.0", 2147483647},
        {"2.75", 2},
        {"0.5", 0},
        {"1.5e1", 15},
        {"1e18", 1000000000000000000},
        {"16777217.0", 16777217},
        {"1_000.999_9", 1000},
        {"12.5e-1", 1},
        {"0.0", 0},
    };
    for (uint32_t row = 0; row < PYCO_SCRIPT_COUNT_OF(ROWS); row++)
    {
        core::decimal_number_t number = {};
        uint32_t offset = 0;
        core::exact_integer_t result = {};
        bool scanned = core::scan_float_literal(core::text(ROWS[row].literal), &number, &offset) == core::number_error_t::none;
        PYCO_SCRIPT_CHECK(context, scanned && core::truncate(number, &result) && _equal(result, _exact(ROWS[row].truncated)));
    }
    core::decimal_number_t number = {};
    uint32_t offset = 0;
    core::exact_integer_t result = {};
    PYCO_SCRIPT_CHECK(context, core::scan_float_literal(core::text("1e300"), &number, &offset) == core::number_error_t::none && !core::truncate(number, &result));
    PYCO_SCRIPT_CHECK(context, core::scan_float_literal(core::text("1e38"), &number, &offset) == core::number_error_t::none && core::truncate(number, &result) && result.magnitude.high != 0);
    PYCO_SCRIPT_CHECK(context, core::scan_float_literal(core::text("1e39"), &number, &offset) == core::number_error_t::none && !core::truncate(number, &result));
}

#if defined(__SIZEOF_INT128__)
__extension__ typedef __int128 _native_t;
__extension__ typedef unsigned __int128 _native_unsigned_t;

static core::exact_integer_t _from_native(_native_t value)
{
    _native_unsigned_t magnitude = value < 0 ? static_cast<_native_unsigned_t>(0) - static_cast<_native_unsigned_t>(value) : static_cast<_native_unsigned_t>(value);
    return core::exact_integer({.low = static_cast<uint64_t>(magnitude), .high = static_cast<uint64_t>(magnitude >> 64)}, value < 0);
}

// A random value below 2^126 in magnitude, of a random width, so sums and differences stay inside the native type.
static _native_t _random_native(test::random_t *random)
{
    uint32_t width = test::below(random, 127);
    _native_unsigned_t bits = (static_cast<_native_unsigned_t>(test::next(random)) << 64) | test::next(random);
    _native_unsigned_t magnitude = width == 0 ? 0 : bits >> (128 - width);
    _native_t value = static_cast<_native_t>(magnitude);
    return test::below(random, 2) ? -value : value;
}
#endif

void exact_integers_match_the_native_128_bit_type(test::context_t *context)
{
#if defined(__SIZEOF_INT128__)
    test::random_t random = {.state = test::seed(context)};
    uint32_t count = test::iterations(context, 100000);
    uint32_t mismatches = 0;
    for (uint32_t iteration = 0; iteration < count; iteration++)
    {
        _native_t first = _random_native(&random);
        _native_t second = _random_native(&random);
        core::exact_integer_t a = _from_native(first);
        core::exact_integer_t b = _from_native(second);
        core::exact_integer_t result = {};
        mismatches += core::add(a, b, &result) && _equal(result, _from_native(first + second)) ? 0 : 1;
        mismatches += core::subtract(a, b, &result) && _equal(result, _from_native(first - second)) ? 0 : 1;
        mismatches += core::compare(a, b) == (first < second ? -1 : (first > second ? 1 : 0)) ? 0 : 1;
        // A product inside 2^127 matches; one past 2^128 is refused.
        _native_unsigned_t first_magnitude = static_cast<_native_unsigned_t>(first < 0 ? -first : first);
        _native_unsigned_t second_magnitude = static_cast<_native_unsigned_t>(second < 0 ? -second : second);
        bool product_fits = first_magnitude == 0 || second_magnitude <= (static_cast<_native_unsigned_t>(1) << 126) / first_magnitude;
        if (product_fits)
        {
            mismatches += core::multiply(a, b, &result) && _equal(result, _from_native(first * second)) ? 0 : 1;
        }
        if (second != 0)
        {
            mismatches += _equal(core::divide(a, b), _from_native(first / second)) ? 0 : 1;
            mismatches += _equal(core::remainder(a, b), _from_native(first % second)) ? 0 : 1;
        }
        mismatches += core::bit_and(a, b, &result) && _equal(result, _from_native(first & second)) ? 0 : 1;
        mismatches += core::bit_or(a, b, &result) && _equal(result, _from_native(first | second)) ? 0 : 1;
        mismatches += core::bit_xor(a, b, &result) && _equal(result, _from_native(first ^ second)) ? 0 : 1;
        mismatches += core::bit_not(a, &result) && _equal(result, _from_native(~first)) ? 0 : 1;
        uint32_t count_bits = test::below(&random, 130);
        mismatches += _equal(core::shift_right(a, count_bits), _from_native(count_bits >= 127 ? (first < 0 ? -1 : 0) : first >> count_bits)) ? 0 : 1;
        bool exact = false;
        bool finite = false;
        mismatches += core::bits_of(core::to_float64(a, &exact)) == core::bits_of(static_cast<float64_t>(first)) && exact == (static_cast<_native_t>(static_cast<float64_t>(first)) == first) ? 0 : 1;
        float32_t single = core::to_float32(a, &exact, &finite);
        mismatches += core::bits_of(single) == core::bits_of(static_cast<float32_t>(first)) && finite ? 0 : 1;
    }
    PYCO_SCRIPT_CHECK_EQUAL(context, mismatches, 0u);
#else
    PYCO_SCRIPT_UNUSED(context); // no native 128-bit type to compare against on this compiler
#endif
}
