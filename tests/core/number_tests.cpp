// core/number_tests.cpp - pyco-script-core-tests' cases for numbers (pyco-script/src/core/numbers.h).
//
// No verdict here rests on the C library or on the library's own big integers. The oracle is the reference integer
// below: 16-bit limbs, written separately and as plainly as possible. With it the cases check, exactly:
//   - a parsed float is the correctly rounded one: the decimal lies inside its rounding interval, ties to even;
//   - a shortest output reads back to its float, no decimal with fewer digits does, and none of its own length is
//     nearer;
//   - a fixed-precision output is the exact decimal expansion rounded half to even;
//   - every entry of float_tables.inc is what its definition says.
// strtod and strtof cross-check the parses where the platform has them, as a second opinion only.

#include "cases.h"

#include <pyco-script/src/internal.h>

#include <stdlib.h>
#include <stdio.h>
#include <string.h>

using namespace pyco_script;

namespace committed
{
#include <pyco-script/src/core/float_tables.inc>
} // namespace committed

// ---- the reference integer ------------------------------------------------------------------------------------------

// Up to 8192 bits in 16-bit limbs, least significant first, each held in a uint32_t.
struct _reference_t
{
    uint32_t limbs[512];
    uint32_t count;
};

static void _reference_set(_reference_t *value, uint64_t small)
{
    value->count = 0;
    while (small)
    {
        value->limbs[value->count++] = static_cast<uint32_t>(small & 0xFFFF);
        small >>= 16;
    }
}

static void _reference_multiply(_reference_t *value, uint32_t factor) // factor < 65536
{
    uint32_t carry = 0;
    for (uint32_t index = 0; index < value->count; index++)
    {
        uint32_t product = value->limbs[index] * factor + carry;
        value->limbs[index] = product & 0xFFFF;
        carry = product >> 16;
    }
    while (carry)
    {
        value->limbs[value->count++] = carry & 0xFFFF;
        carry >>= 16;
    }
}

static void _reference_add(_reference_t *value, uint32_t addend) // addend < 65536
{
    uint32_t carry = addend;
    for (uint32_t index = 0; index < value->count && carry; index++)
    {
        uint32_t sum = value->limbs[index] + carry;
        value->limbs[index] = sum & 0xFFFF;
        carry = sum >> 16;
    }
    if (carry)
    {
        value->limbs[value->count++] = carry;
    }
}

// value * base^exponent: powers of two by shifting whole limbs, others six factors at a time.
static void _reference_times_power(_reference_t *value, uint32_t base, int64_t exponent)
{
    if (base == 2 && value->count)
    {
        int64_t limbs = exponent / 16;
        memmove(value->limbs + limbs, value->limbs, sizeof(uint32_t) * value->count);
        memset(value->limbs, 0, sizeof(uint32_t) * static_cast<size_t>(limbs));
        value->count += static_cast<uint32_t>(limbs);
        _reference_multiply(value, uint32_t{1} << (exponent % 16));
        return;
    }
    uint32_t six = base * base * base * base * base * base; // 5^6 = 15625 and 10^4 fit a limb's factor; 2^6 too
    if (six >= 65536)
    {
        six = 0;
    }
    int64_t index = 0;
    for (; six && index + 6 <= exponent; index += 6)
    {
        _reference_multiply(value, six);
    }
    for (; index < exponent; index++)
    {
        _reference_multiply(value, base);
    }
}

static int32_t _reference_compare(const _reference_t &first, const _reference_t &second)
{
    if (first.count != second.count)
    {
        return first.count < second.count ? -1 : 1;
    }
    for (uint32_t index = first.count; index-- > 0;)
    {
        if (first.limbs[index] != second.limbs[index])
        {
            return first.limbs[index] < second.limbs[index] ? -1 : 1;
        }
    }
    return 0;
}

static uint32_t _reference_divide(_reference_t *value, uint32_t divisor) // divisor < 65536; returns the remainder
{
    uint32_t remainder = 0;
    for (uint32_t index = value->count; index-- > 0;)
    {
        uint32_t current = (remainder << 16) | value->limbs[index];
        value->limbs[index] = current / divisor;
        remainder = current % divisor;
    }
    while (value->count && !value->limbs[value->count - 1])
    {
        value->count--;
    }
    return remainder;
}

// A number m * 2^twos * 5^fives, kept exactly; comparing two of them scales both to integers.
struct _scaled_t
{
    _reference_t m;
    int64_t twos;
    int64_t fives;
};

static int32_t _compare_scaled(_scaled_t first, _scaled_t second)
{
    int64_t fives = first.fives < second.fives ? first.fives : second.fives;
    _reference_times_power(&first.m, 5, first.fives - fives);
    _reference_times_power(&second.m, 5, second.fives - fives);
    int64_t twos = first.twos < second.twos ? first.twos : second.twos;
    _reference_times_power(&first.m, 2, first.twos - twos);
    _reference_times_power(&second.m, 2, second.twos - twos);
    return _reference_compare(first.m, second.m);
}

// ---- floats as integers ---------------------------------------------------------------------------------------------

struct _format_t
{
    uint32_t fraction_bits; // 52 or 23
    uint32_t exponent_bits; // 11 or 8
    int64_t bias;           // 1023 or 127
};

static const _format_t _FLOAT64 = {52, 11, 1023};
static const _format_t _FLOAT32 = {23, 8, 127};

static uint64_t _infinite_bits(const _format_t &format)
{
    return ((uint64_t{1} << format.exponent_bits) - 1) << format.fraction_bits;
}

// The non-negative float with these bits as m * 2^e.
static void _decompose(const _format_t &format, uint64_t bits, uint64_t *m, int64_t *e)
{
    uint64_t field = bits >> format.fraction_bits;
    *m = bits & ((uint64_t{1} << format.fraction_bits) - 1);
    if (field == 0)
    {
        *e = 1 - format.bias - format.fraction_bits;
    }
    else
    {
        *m |= uint64_t{1} << format.fraction_bits;
        *e = static_cast<int64_t>(field) - format.bias - format.fraction_bits;
    }
}

// The point halfway between the float with `bits` and the next one up.
static _scaled_t _halfway_above(const _format_t &format, uint64_t bits)
{
    uint64_t m = 0;
    int64_t e = 0;
    _decompose(format, bits, &m, &e);
    _scaled_t half = {};
    _reference_set(&half.m, 2 * m + 1);
    half.twos = e - 1;
    return half;
}

// digits * 10^exponent as a scaled number; `digits` a decimal digit string.
static _scaled_t _decimal(const char *digits, uint32_t count, int64_t exponent)
{
    _scaled_t value = {};
    _reference_set(&value.m, 0);
    for (uint32_t index = 0; index < count; index++)
    {
        _reference_multiply(&value.m, 10);
        _reference_add(&value.m, static_cast<uint32_t>(digits[index] - '0'));
    }
    value.twos = exponent;
    value.fives = exponent;
    return value;
}

// Whether `bits` is the correctly rounded float for `value`: inside its interval, a tie going to the even neighbour.
static bool _rounds_to(const _format_t &format, const _scaled_t &value, uint64_t bits)
{
    uint64_t infinite = _infinite_bits(format);
    if (bits > infinite)
    {
        return false;
    }
    if (bits < infinite)
    {
        int32_t above = _compare_scaled(value, _halfway_above(format, bits));
        if (above > 0 || (above == 0 && (bits & 1)))
        {
            return false;
        }
    }
    if (bits > 0)
    {
        int32_t below = _compare_scaled(value, _halfway_above(format, bits - 1));
        if (below < 0 || (below == 0 && (bits & 1)))
        {
            return false;
        }
    }
    return true;
}

// Splits a decimal text in the data grammar into its significant digits and exponent (value = digits * 10^exponent).
static uint32_t _digits_of(const char *text, char *digits, int64_t *exponent)
{
    uint32_t count = 0;
    int64_t fraction = 0;
    bool point = false;
    const char *at = text;
    if (*at == '+' || *at == '-')
    {
        at++;
    }
    for (; *at && *at != 'e' && *at != 'E'; at++)
    {
        if (*at == '.')
        {
            point = true;
            continue;
        }
        if (count > 0 || *at != '0')
        {
            digits[count++] = *at;
        }
        if (point)
        {
            fraction++;
        }
    }
    int64_t written = 0;
    if (*at == 'e' || *at == 'E')
    {
        written = strtoll(at + 1, nullptr, 10);
    }
    *exponent = written - fraction;
    return count;
}

static uint64_t _bits(float64_t value)
{
    uint64_t bits = 0;
    memcpy(&bits, &value, sizeof(bits));
    return bits;
}

static uint32_t _bits(float32_t value)
{
    uint32_t bits = 0;
    memcpy(&bits, &value, sizeof(bits));
    return bits;
}

// Checks the library's parse of `text` against the reference, and against strtod and strtof.
static bool _parse_is_exact(const char *text)
{
    char digits[1200];
    int64_t exponent = 0;
    uint32_t count = _digits_of(text, digits, &exponent);
    _scaled_t value = _decimal(digits, count, exponent);
    float64_t wide = 0;
    float32_t narrow = 0;
    if (!core::parse_float64(core::text(text), &wide) || !core::parse_float32(core::text(text), &narrow))
    {
        return false;
    }
    bool negative = text[0] == '-';
    uint64_t wide_bits = _bits(wide) & ~(uint64_t{1} << 63);
    uint64_t narrow_bits = _bits(narrow) & 0x7FFFFFFFu;
    bool signs = ((_bits(wide) >> 63) != 0) == negative && ((_bits(narrow) >> 31) != 0) == negative;
    bool exact = signs && _rounds_to(_FLOAT64, value, wide_bits) && _rounds_to(_FLOAT32, value, narrow_bits);
    // The second opinion, where the platform has one.
    bool agrees = strtod(text, nullptr) == wide && strtof(text, nullptr) == narrow;
    return exact && agrees;
}

// ---- cases: parsing -------------------------------------------------------------------------------------------------

static const char *const _HARD_CASES[] = {
    "0.1",
    "1e23",
    "9007199254740993",                                // a tie between 2^53 and 2^53 + 2: to the even
    "9007199254740993.0000000000000000000001",         // just above the tie
    "9007199254740992.9999999999999999999999",         // just below it
    "2.2250738585072011e-308",                         // just below the smallest normal
    "2.2250738585072012e-308",                         // the smallest normal, by rounding
    "2.2250738585072014e-308",                         // the smallest normal
    "4.9406564584124654e-324",                         // the smallest denormal
    "2.4703282292062327e-324",                         // just below half of it: zero
    "2.4703282292062328e-324",                         // just above: the smallest denormal
    "1.7976931348623157e308",                          // the largest
    "1.7976931348623158e308",                          // the largest, by rounding
    "1.7976931348623159e308",                          // past the halfway point: infinity
    "1e-400",                                          // zero
    "1e400",                                           // infinity
    "16777217",                                        // float32's tie between 2^24 and 2^24 + 2
    "16777217.000000000001",                           // just above it
    "1.17549435e-38",                                  // float32's smallest normal
    "1.4e-45",                                         // float32's smallest denormal
    "7.0064923216240854e-46",                          // float32's half of the smallest denormal, about
    "3.4028235e38",                                    // float32's largest
    "3.4028236e38",                                    // past float32's halfway point
    "123456789012345678901234567890",                  // more digits than 19
    "0.000000000000000000000000000000000000000000001", // leading zeros
    "7.2057594037927933e16",                           // a tie in float64
    "8.98846567431158e307",                            // 2^1023
    "-0.0",                                            // negative zero
    "-2.5",                                            //
    "007.25",                                          // data: leading zeros
    ".5",                                              // data: no integer digit
    "5.",                                              // data: no fraction digit
    "1E10",                                            // data: upper-case exponent
    "4.940656458412465441765687928682213723651e-324",  // long denormal
    "2.225073858507201136057409796709131975934819546351645e-308",
    "+.5e-3",                                          // data: a `+`, no integer digit, a signed exponent (10 R6)
    // float32's tie between 1 and 1 + 2^-23, 1 + 2^-24, plus 10^-34: through float64 it is the tie, then 1.0; straight
    // from the decimal it is 1 + 2^-23 (10 R6: the double rounding the direct route avoids).
    "1.0000000596046447753906250000000001",
};

void float_parse_hard_cases_are_exact(test::context_t *context)
{
    for (const char *text : _HARD_CASES)
    {
        bool exact = _parse_is_exact(text);
        PYCO_SCRIPT_CHECK(context, exact);
        if (!exact)
        {
            test::fail_at(context, __FILE__, __LINE__, text); // names the failing text
        }
    }
}

void float_parse_long_digit_strings_are_exact(test::context_t *context)
{
    // Halfway points written out in full, then nudged by a last digit far past the 19 the fast path reads: only the
    // exact comparison can decide these.
    char text[1300];
    // 2^53 + 1 exactly is 9007199254740993; with 700 zeros and a 1 after the point it is just above the tie.
    int length = snprintf(text, sizeof(text), "9007199254740993.");
    for (int index = 0; index < 700; index++)
    {
        text[length++] = '0';
    }
    text[length++] = '1';
    text[length] = 0;
    PYCO_SCRIPT_CHECK(context, _parse_is_exact(text));
    text[length - 1] = '0'; // exactly the tie: down to the even
    PYCO_SCRIPT_CHECK(context, _parse_is_exact(text));
    // A denormal's halfway point, 2^-1075 = 2.4703282292062327208828439643411068618252990130716238221279284125033775364
    // 51 ... e-324, written with 760 digits.
    _reference_t half = {};
    _reference_set(&half, 1);
    _reference_times_power(&half, 5, 1075); // 5^1075 * 10^-1075 = 2^-1075
    char digits[1300];
    uint32_t count = 0;
    while (half.count)
    {
        digits[count++] = static_cast<char>('0' + _reference_divide(&half, 10));
    }
    length = snprintf(text, sizeof(text), "0.");
    for (int index = 0; index < 1075 - static_cast<int>(count); index++)
    {
        text[length++] = '0';
    }
    for (uint32_t index = count; index-- > 0;)
    {
        text[length++] = digits[index];
    }
    text[length] = 0;
    PYCO_SCRIPT_CHECK(context, _parse_is_exact(text)); // exactly halfway: down to zero, the even one
    text[length++] = '1';
    text[length] = 0;
    PYCO_SCRIPT_CHECK(context, _parse_is_exact(text)); // just above: the smallest denormal
    // float32's (10 R6): its tie between 2^24 and 2^24 + 2, 16777217, with 400 zeros after the point, then a 0 (the
    // tie: to the even) or a 1 (above it).
    length = snprintf(text, sizeof(text), "16777217.");
    for (int index = 0; index < 400; index++)
    {
        text[length++] = '0';
    }
    text[length++] = '0';
    text[length] = 0;
    PYCO_SCRIPT_CHECK(context, _parse_is_exact(text));
    float32_t narrow = 0;
    PYCO_SCRIPT_CHECK(context, core::parse_float32(core::text(text), &narrow) && narrow == 16777216.0f);
    text[length - 1] = '1';
    PYCO_SCRIPT_CHECK(context, _parse_is_exact(text));
    PYCO_SCRIPT_CHECK(context, core::parse_float32(core::text(text), &narrow) && narrow == 16777218.0f);
    // float32's least subnormal's half, 2^-150 = 5^150 * 10^-150, written out: exactly halfway, down to zero; with a
    // 1 after it, the least subnormal, 2^-149.
    _reference_set(&half, 1);
    _reference_times_power(&half, 5, 150);
    count = 0;
    while (half.count)
    {
        digits[count++] = static_cast<char>('0' + _reference_divide(&half, 10));
    }
    length = snprintf(text, sizeof(text), "0.");
    for (int index = 0; index < 150 - static_cast<int>(count); index++)
    {
        text[length++] = '0';
    }
    for (uint32_t index = count; index-- > 0;)
    {
        text[length++] = digits[index];
    }
    text[length] = 0;
    PYCO_SCRIPT_CHECK(context, _parse_is_exact(text));
    PYCO_SCRIPT_CHECK(context, core::parse_float32(core::text(text), &narrow) && _bits(narrow) == 0);
    text[length++] = '1';
    text[length] = 0;
    PYCO_SCRIPT_CHECK(context, _parse_is_exact(text));
    PYCO_SCRIPT_CHECK(context, core::parse_float32(core::text(text), &narrow) && _bits(narrow) == 1);
    // The double rounding's text (above, in _HARD_CASES), by its bits: 1 + 2^-23, not 1.0.
    PYCO_SCRIPT_CHECK(context, core::parse_float32(core::text("1.0000000596046447753906250000000001"), &narrow) && _bits(narrow) == 0x3F800001u);
}

void float_parse_matches_the_reference_at_random(test::context_t *context)
{
    test::random_t random = {.state = test::seed(context)};
    uint32_t count = test::iterations(context, 2000);
    bool exact = true;
    char text[64];
    for (uint32_t step = 0; step < count && exact; step++)
    {
        // Random digits, 1 to 24 of them, at a random exponent around the whole range of float64.
        int length = 0;
        uint32_t digits = 1 + test::below(&random, 24);
        for (uint32_t index = 0; index < digits; index++)
        {
            text[length++] = static_cast<char>('0' + test::below(&random, 10));
            if (index == 0 && digits > 1)
            {
                text[length++] = '.';
            }
        }
        snprintf(text + length, sizeof(text) - static_cast<size_t>(length), "e%d", static_cast<int>(test::below(&random, 660)) - 340);
        exact = _parse_is_exact(text);
        if (!exact)
        {
            test::fail_at(context, __FILE__, __LINE__, text);
        }
    }
    PYCO_SCRIPT_CHECK(context, exact);
}

void float_parse_refuses_what_is_not_a_number(test::context_t *context)
{
    const char *const refused[] = {"", "+", "-", ".", "e5", "1e", "1e+", "1_000.0", "0x1p3", " 1", "1 ", "1.2.3", "infinity", "NaN", "1e5x", "1.0f", "INF", "Infinity", "1\n", "+-1"};
    bool all = true;
    for (const char *text : refused)
    {
        float64_t value = 7.0;
        all = all && !core::parse_float64(core::text(text), &value) && value == 7.0;
    }
    PYCO_SCRIPT_CHECK(context, all);
    float64_t value = 0;
    PYCO_SCRIPT_CHECK(context, core::parse_float64(core::text("-inf"), &value) && value < 0 && value * 0.0 != value * 0.0);
    PYCO_SCRIPT_CHECK(context, core::parse_float64(core::text("nan"), &value) && value != value);
    float32_t narrow = 0;
    PYCO_SCRIPT_CHECK(context, core::parse_float32(core::text("+inf"), &narrow) && narrow > 3.4e38f);
    // 10 R6: under half the least subnormal is a zero with the text's sign, in both types.
    PYCO_SCRIPT_CHECK(context, core::parse_float64(core::text("-1e-400"), &value) && _bits(value) == (uint64_t{1} << 63));
    PYCO_SCRIPT_CHECK(context, core::parse_float32(core::text("-1e-50"), &narrow) && _bits(narrow) == 0x80000000u);
    PYCO_SCRIPT_CHECK(context, core::parse_float32(core::text("1e-50"), &narrow) && _bits(narrow) == 0);
    // An exponent of thousands of digits saturates: an infinity above, a zero below, each with the text's sign.
    char text[2100];
    int length = snprintf(text, sizeof(text), "1e");
    for (int index = 0; index < 2000; index++)
    {
        text[length++] = index == 0 ? '1' : '0';
    }
    text[length] = 0;
    PYCO_SCRIPT_CHECK(context, core::parse_float64(core::text(text), &value) && value > 1.7976931348623157e308);
    PYCO_SCRIPT_CHECK(context, core::parse_float32(core::text(text), &narrow) && narrow > 3.4e38f);
    length = snprintf(text, sizeof(text), "-1e-");
    for (int index = 0; index < 2000; index++)
    {
        text[length++] = index == 0 ? '1' : '0';
    }
    text[length] = 0;
    PYCO_SCRIPT_CHECK(context, core::parse_float64(core::text(text), &value) && _bits(value) == (uint64_t{1} << 63));
    PYCO_SCRIPT_CHECK(context, core::parse_float32(core::text(text), &narrow) && _bits(narrow) == 0x80000000u);
}

// ---- cases: shortest digits -----------------------------------------------------------------------------------------

// Whether the shortest digits of the float with these bits are right, exactly: they read back to it, no decimal
// with fewer digits does, and no other one of their length is nearer (ties to an even last digit).
static bool _shortest_is_exact(const _format_t &format, uint64_t bits, core::shortest_t shortest)
{
    char digits[32];
    uint32_t count = static_cast<uint32_t>(snprintf(digits, sizeof(digits), "%llu", static_cast<unsigned long long>(shortest.digits)));
    if (shortest.digits % 10 == 0)
    {
        return false; // trailing zeros belong in the exponent
    }
    _scaled_t value = _decimal(digits, count, shortest.exponent);
    if (!_rounds_to(format, value, bits))
    {
        return false;
    }
    uint64_t m = 0;
    int64_t e = 0;
    _decompose(format, bits, &m, &e);
    _scaled_t exact = {};
    _reference_set(&exact.m, m);
    exact.twos = e;
    // Fewer digits: the multiples of 10^(exponent + 1) on either side of the float.
    {
        _scaled_t unit = {};
        _reference_set(&unit.m, 1);
        unit.twos = shortest.exponent + 1;
        unit.fives = shortest.exponent + 1;
        // floor(float / unit), found by counting up from the digits' own leading part: it is digits / 10 or that + 1.
        uint64_t below = shortest.digits / 10;
        for (uint64_t candidate = below > 0 ? below - 1 : 0; candidate <= below + 2; candidate++)
        {
            _scaled_t shorter = {};
            _reference_set(&shorter.m, candidate);
            shorter.twos = unit.twos;
            shorter.fives = unit.fives;
            if (candidate > 0 && _rounds_to(format, shorter, bits))
            {
                return false;
            }
        }
    }
    // The same length: the neighbours at 10^exponent, if they read back too, must not be nearer.
    for (int64_t step = -1; step <= 1; step += 2)
    {
        uint64_t neighbour = shortest.digits + static_cast<uint64_t>(step);
        _scaled_t other = {};
        _reference_set(&other.m, neighbour);
        other.twos = shortest.exponent;
        other.fives = shortest.exponent;
        if (neighbour == 0 || !_rounds_to(format, other, bits))
        {
            continue;
        }
        // |digits - float| against |neighbour - float|: compare 2 * float with digits + neighbour.
        _scaled_t sum = {};
        _reference_set(&sum.m, shortest.digits + neighbour);
        sum.twos = shortest.exponent;
        sum.fives = shortest.exponent;
        _scaled_t twice = exact;
        twice.twos += 1;
        int32_t side = _compare_scaled(twice, sum); // > 0: the float is above the midpoint of the two
        bool neighbour_nearer = step > 0 ? side > 0 : side < 0;
        bool tie_to_neighbour = side == 0 && (neighbour % 2 == 0);
        if (neighbour_nearer || tie_to_neighbour)
        {
            return false;
        }
    }
    return true;
}

void float64_shortest_is_exact_at_random(test::context_t *context)
{
    test::random_t random = {.state = test::seed(context)};
    uint32_t count = test::iterations(context, 1000);
    bool exact = true;
    // The edges first, then random bit patterns across the whole range.
    const uint64_t edges[] = {1, 2, 3, 4, 10, 0x000FFFFFFFFFFFFFull, 0x0010000000000000ull, 0x7FEFFFFFFFFFFFFFull, 0x3FF0000000000000ull, 0x3FB999999999999Aull, 0x4340000000000000ull, 0x44B52D02C7E14AF6ull};
    for (uint64_t bits : edges)
    {
        float64_t value = 0;
        memcpy(&value, &bits, sizeof(value));
        exact = exact && _shortest_is_exact(_FLOAT64, bits, core::shortest(value));
    }
    PYCO_SCRIPT_CHECK(context, exact);
    for (uint32_t step = 0; step < count && exact; step++)
    {
        uint64_t bits = test::next(&random) & 0x7FFFFFFFFFFFFFFFull;
        if ((bits >> 52) == 0x7FF || bits == 0)
        {
            continue;
        }
        float64_t value = 0;
        memcpy(&value, &bits, sizeof(value));
        exact = _shortest_is_exact(_FLOAT64, bits, core::shortest(value));
    }
    PYCO_SCRIPT_CHECK(context, exact);
}

void float32_shortest_is_exact_at_random(test::context_t *context)
{
    test::random_t random = {.state = test::seed(context)};
    uint32_t count = test::iterations(context, 2000);
    bool exact = true;
    // Every one of the smallest 2000 denormals, where the decimal interval is widest, then random patterns.
    for (uint32_t bits = 1; bits <= 2000 && exact; bits++)
    {
        float32_t value = 0;
        memcpy(&value, &bits, sizeof(value));
        exact = _shortest_is_exact(_FLOAT32, bits, core::shortest(value));
    }
    PYCO_SCRIPT_CHECK(context, exact);
    for (uint32_t step = 0; step < count && exact; step++)
    {
        uint32_t bits = static_cast<uint32_t>(test::next(&random)) & 0x7FFFFFFFu;
        if ((bits >> 23) == 0xFF || bits == 0)
        {
            continue;
        }
        float32_t value = 0;
        memcpy(&value, &bits, sizeof(value));
        exact = _shortest_is_exact(_FLOAT32, bits, core::shortest(value));
    }
    PYCO_SCRIPT_CHECK(context, exact);
}

void float32_round_trips(test::context_t *context)
{
    // Every float32's text form reads back to the same bits. By default a stride through all 2^32 patterns (and
    // every denormal below 2^14); `--iterations=4294967295` makes it exhaustive, a run of minutes on release.
    uint32_t iterations = test::iterations(context, 1u << 18);
    uint64_t stride = iterations == UINT32_MAX ? 1 : (uint64_t{1} << 32) / iterations;
    core::string_builder_t text = {.bytes = {.allocator = context->allocator}};
    bool all = true;
    uint64_t checked = 0;
    for (uint64_t pattern = 0; pattern < (uint64_t{1} << 32) && all; pattern += (pattern < (1u << 14) ? 1 : stride))
    {
        uint32_t bits = static_cast<uint32_t>(pattern);
        float32_t value = 0;
        memcpy(&value, &bits, sizeof(value));
        if (value != value)
        {
            continue;
        }
        core::clear(&text);
        PYCO_SCRIPT_REQUIRE(context, core::append_float(&text, value));
        float32_t back = 0;
        all = core::parse_float32(core::view(&text), &back) && _bits(back) == bits;
        checked++;
    }
    PYCO_SCRIPT_CHECK(context, all && checked > iterations / 2);
    core::destroy(&text);
}

void float64_round_trips_at_random(test::context_t *context)
{
    test::random_t random = {.state = test::seed(context)};
    uint32_t count = test::iterations(context, 50000);
    core::string_builder_t text = {.bytes = {.allocator = context->allocator}};
    bool all = true;
    for (uint32_t step = 0; step < count && all; step++)
    {
        uint64_t bits = test::next(&random);
        float64_t value = 0;
        memcpy(&value, &bits, sizeof(value));
        if (value != value)
        {
            continue;
        }
        core::clear(&text);
        PYCO_SCRIPT_REQUIRE(context, core::append_float(&text, value));
        float64_t back = 0;
        all = core::parse_float64(core::view(&text), &back) && _bits(back) == bits;
    }
    PYCO_SCRIPT_CHECK(context, all);
    core::destroy(&text);
}

// ---- cases: formatting ----------------------------------------------------------------------------------------------

static float64_t _infinity()
{
    volatile float64_t zero = 0.0;
    return 1.0 / zero;
}

static bool _formats_as(test::context_t *context, float64_t value, const core::float_format_t &format, const char *expected)
{
    core::string_builder_t text = {.bytes = {.allocator = context->allocator}};
    bool done = core::append_float(&text, value, format);
    bool same = done && core::equal(core::view(&text), core::text(expected));
    if (!same)
    {
        core::string_view_t got = core::view(&text);
        char line[256];
        snprintf(line, sizeof(line), "%.*s is not %s", static_cast<int>(got.length), got.data, expected);
        test::fail_at(context, __FILE__, __LINE__, line);
    }
    core::destroy(&text);
    return same;
}

void float_text_forms_are_03s(test::context_t *context)
{
    // 03's formatting examples, and the edges of its positional range.
    core::float_format_t shortest = {};
    PYCO_SCRIPT_CHECK(context, _formats_as(context, 1.5, shortest, "1.5"));
    PYCO_SCRIPT_CHECK(context, _formats_as(context, 100.0, shortest, "100.0"));
    PYCO_SCRIPT_CHECK(context, _formats_as(context, 0.0001, shortest, "0.0001"));
    PYCO_SCRIPT_CHECK(context, _formats_as(context, 0.00001, shortest, "1e-05"));
    PYCO_SCRIPT_CHECK(context, _formats_as(context, 1e16, shortest, "1e+16"));
    PYCO_SCRIPT_CHECK(context, _formats_as(context, -0.0, shortest, "-0.0"));
    PYCO_SCRIPT_CHECK(context, _formats_as(context, 16777216.0, shortest, "16777216.0"));
    PYCO_SCRIPT_CHECK(context, _formats_as(context, 0.1, shortest, "0.1"));
    PYCO_SCRIPT_CHECK(context, _formats_as(context, 0.1 + 0.2, shortest, "0.30000000000000004"));
    PYCO_SCRIPT_CHECK(context, _formats_as(context, _infinity(), shortest, "inf"));
    PYCO_SCRIPT_CHECK(context, _formats_as(context, 5e-324, shortest, "5e-324"));
    PYCO_SCRIPT_CHECK(context, _formats_as(context, 5e-323, shortest, "5e-323")); // ten denormal steps: one digit, not 4.9e-323
    PYCO_SCRIPT_CHECK(context, _formats_as(context, 1.7976931348623157e308, shortest, "1.7976931348623157e+308"));
    PYCO_SCRIPT_CHECK(context, _formats_as(context, 123456789012345.6, shortest, "123456789012345.6"));
    // 2^50 + 1/4 and 2^50 + 3/4 lie exactly halfway between two shortest candidates, both of which read back: the
    // nearest is a tie, so the even last digit wins, once below and once above.
    PYCO_SCRIPT_CHECK(context, _formats_as(context, 1125899906842624.25, shortest, "1125899906842624.2"));
    PYCO_SCRIPT_CHECK(context, _formats_as(context, 1125899906842624.75, shortest, "1125899906842624.8"));
    core::string_builder_t text = {.bytes = {.allocator = context->allocator}};
    PYCO_SCRIPT_REQUIRE(context, core::append_float(&text, 3.4028235e38f));
    PYCO_SCRIPT_CHECK(context, core::equal(core::view(&text), core::text("3.4028235e+38")));
    core::clear(&text);
    PYCO_SCRIPT_REQUIRE(context, core::append_float(&text, 0.1f + 0.2f));
    PYCO_SCRIPT_CHECK(context, core::equal(core::view(&text), core::text("0.3")));
    core::clear(&text);
    PYCO_SCRIPT_REQUIRE(context, core::append_float(&text, 2097152.25f)); // float32's ties, at 2^21 + 1/4 and 2^21 + 3/4
    PYCO_SCRIPT_REQUIRE(context, core::append_byte(&text, ' '));
    PYCO_SCRIPT_REQUIRE(context, core::append_float(&text, 2097152.75f));
    PYCO_SCRIPT_REQUIRE(context, core::append_byte(&text, ' '));
    PYCO_SCRIPT_REQUIRE(context, core::append_float(&text, 3e-44f)); // 21 denormal steps: one digit, not 2.9e-44
    PYCO_SCRIPT_CHECK(context, core::equal(core::view(&text), core::text("2097152.2 2097152.8 3e-44")));
    core::destroy(&text);
}

void float_specifiers_are_10s(test::context_t *context)
{
    // 10's format-specifier example: {ratio:.2} {1234.5:e} {ratio:8.3}, and the zero-padded sign.
    float64_t ratio = 2.0 / 3.0;
    PYCO_SCRIPT_CHECK(context, _formats_as(context, ratio, {.form = core::float_form_t::fixed, .precision = 2}, "0.67"));
    PYCO_SCRIPT_CHECK(context, _formats_as(context, 1234.5, {.form = core::float_form_t::scientific}, "1.2345e+03"));
    PYCO_SCRIPT_CHECK(context, _formats_as(context, ratio, {.form = core::float_form_t::fixed, .precision = 3, .width = 8}, "   0.667"));
    PYCO_SCRIPT_CHECK(context, _formats_as(context, -2.5, {.form = core::float_form_t::fixed, .precision = 1, .width = 6, .zero_pad = true}, "-002.5"));
    PYCO_SCRIPT_CHECK(context, _formats_as(context, 0.125, {.form = core::float_form_t::fixed, .precision = 2}, "0.12")); // a tie, to even
    PYCO_SCRIPT_CHECK(context, _formats_as(context, 0.375, {.form = core::float_form_t::fixed, .precision = 2}, "0.38"));
    PYCO_SCRIPT_CHECK(context, _formats_as(context, 9.995, {.form = core::float_form_t::fixed, .precision = 2}, "9.99")); // 9.995 is below 9.995 in binary
    PYCO_SCRIPT_CHECK(context, _formats_as(context, 99.5, {.form = core::float_form_t::fixed, .precision = 0}, "100"));
    PYCO_SCRIPT_CHECK(context, _formats_as(context, 1234.5, {.form = core::float_form_t::scientific, .precision = 2, .has_precision = true}, "1.23e+03"));
    PYCO_SCRIPT_CHECK(context, _formats_as(context, 9.96, {.form = core::float_form_t::scientific, .precision = 1, .has_precision = true}, "1.0e+01"));
    PYCO_SCRIPT_CHECK(context, _formats_as(context, 0.0, {.form = core::float_form_t::fixed, .precision = 3}, "0.000"));
    PYCO_SCRIPT_CHECK(context, _formats_as(context, _infinity(), {.form = core::float_form_t::fixed, .precision = 2, .width = 6, .zero_pad = true}, "   inf"));
}

void float_fixed_precision_is_exact_at_random(test::context_t *context)
{
    // The library's fixed digits against the reference: the float's exact decimal, rounded half to even.
    test::random_t random = {.state = test::seed(context)};
    uint32_t count = test::iterations(context, 300);
    core::string_builder_t text = {.bytes = {.allocator = context->allocator}};
    bool all = true;
    for (uint32_t step = 0; step < count && all; step++)
    {
        // Values from about 1e-30 to 1e30, so the expansions are long but the output stays readable.
        uint64_t bits = (test::next(&random) & 0x000FFFFFFFFFFFFFull) | (static_cast<uint64_t>(924 + test::below(&random, 200)) << 52);
        float64_t value = 0;
        memcpy(&value, &bits, sizeof(value));
        uint32_t precision = test::below(&random, 200); // past the exact digits, often, so zeros follow them
        core::clear(&text);
        PYCO_SCRIPT_REQUIRE(context, core::append_float(&text, value, {.form = core::float_form_t::fixed, .precision = precision}));
        // The reference: m * 2^e = m * 5^-e / 10^-e when e < 0.
        uint64_t m = 0;
        int64_t e = 0;
        _decompose(_FLOAT64, bits, &m, &e);
        _reference_t exact = {};
        _reference_set(&exact, m);
        uint32_t after = 0;
        if (e >= 0)
        {
            _reference_times_power(&exact, 2, e);
        }
        else
        {
            _reference_times_power(&exact, 5, -e);
            after = static_cast<uint32_t>(-e);
        }
        // Drop `after - precision` digits, rounding half to even, then write `precision` digits after the point.
        char reversed[1400];
        uint32_t length = 0;
        while (exact.count)
        {
            reversed[length++] = static_cast<char>('0' + _reference_divide(&exact, 10));
        }
        while (length <= after)
        {
            reversed[length++] = '0';
        }
        char expected[1400];
        uint32_t expected_length = 0;
        for (uint32_t index = length; index-- > 0;)
        {
            expected[expected_length++] = reversed[index];
        }
        uint32_t keep = expected_length - after + precision; // digits kept, the whole part included
        if (keep < expected_length)
        {
            bool up = expected[keep] > '5';
            if (expected[keep] == '5')
            {
                bool more = false;
                for (uint32_t index = keep + 1; index < expected_length; index++)
                {
                    more = more || expected[index] != '0';
                }
                up = more || ((expected[keep - 1] - '0') % 2 == 1);
            }
            expected_length = keep;
            for (uint32_t index = keep; up && index-- > 0;)
            {
                if (expected[index] == '9')
                {
                    expected[index] = '0';
                }
                else
                {
                    expected[index]++;
                    up = false;
                }
            }
            if (up)
            {
                memmove(expected + 1, expected, expected_length++);
                expected[0] = '1';
            }
        }
        while (expected_length < keep)
        {
            expected[expected_length++] = '0';
        }
        // Into text: the whole part without leading zeros (but one), the point, the rest.
        char written[1500];
        uint32_t written_length = 0;
        uint32_t whole = expected_length - precision;
        uint32_t first = 0;
        while (first + 1 < whole && expected[first] == '0')
        {
            first++;
        }
        for (uint32_t index = first; index < whole; index++)
        {
            written[written_length++] = expected[index];
        }
        if (precision)
        {
            written[written_length++] = '.';
            memcpy(written + written_length, expected + whole, precision);
            written_length += precision;
        }
        all = core::equal(core::view(&text), {.data = written, .length = written_length});
    }
    PYCO_SCRIPT_CHECK(context, all);
    core::destroy(&text);
}

// The decimal digits of a reference integer, most significant first.
static uint32_t _reference_digits(_reference_t value, char *digits)
{
    char reversed[1300];
    uint32_t count = 0;
    while (value.count)
    {
        reversed[count++] = static_cast<char>('0' + _reference_divide(&value, 10));
    }
    for (uint32_t index = 0; index < count; index++)
    {
        digits[index] = reversed[count - 1 - index];
    }
    return count;
}

// Appends `count` bytes of `text`, then `zeros` zeros, to an expectation.
static void _expect(char *expected, uint32_t *length, const char *text, uint32_t count, uint32_t zeros)
{
    memcpy(expected + *length, text, count);
    *length += count;
    memset(expected + *length, '0', zeros);
    *length += zeros;
}

// Whether `value` in `format` is exactly `expected`.
static bool _formats_long(core::string_builder_t *text, float64_t value, const core::float_format_t &format, const char *expected, uint32_t length)
{
    core::clear(text);
    return core::append_float(text, value, format) && core::equal(core::view(text), {.data = expected, .length = length});
}

void float_precision_has_no_bound(test::context_t *context)
{
    // Precisions far past every digit a float has, in both forms, against exact expansions worked with the reference
    // integer: the digits the value has, then zeros.
    core::string_builder_t text = {.bytes = {.allocator = context->allocator}};
    static char expected[4200];
    uint32_t length = 0;
    core::float_format_t fixed = {.form = core::float_form_t::fixed, .precision = 2000};
    _expect(expected, &length, "1.", 2, 2000);
    PYCO_SCRIPT_CHECK(context, _formats_long(&text, 1.0, fixed, expected, length));
    // The largest float64, (2^53 - 1) * 2^971: its 309 whole digits, then 1500 zeros.
    _reference_t largest = {};
    _reference_set(&largest, (uint64_t{1} << 53) - 1);
    _reference_times_power(&largest, 2, 971);
    char digits[1300];
    uint32_t count = _reference_digits(largest, digits);
    PYCO_SCRIPT_CHECK(context, count == 309);
    length = 0;
    _expect(expected, &length, digits, count, 0);
    _expect(expected, &length, ".", 1, 1500);
    fixed.precision = 1500;
    PYCO_SCRIPT_CHECK(context, _formats_long(&text, 1.7976931348623157e308, fixed, expected, length));
    // The smallest denormal, 2^-1074 = 5^1074 / 10^1074: 1074 exact places, then zeros.
    _reference_t smallest = {};
    _reference_set(&smallest, 1);
    _reference_times_power(&smallest, 5, 1074);
    count = _reference_digits(smallest, digits);
    length = 0;
    _expect(expected, &length, "0.", 2, 1074 - count);
    _expect(expected, &length, digits, count, 1500 - 1074);
    PYCO_SCRIPT_CHECK(context, _formats_long(&text, 5e-324, fixed, expected, length));
    // The same in scientific form to 2000 places: every significant digit, zeros, then the exponent.
    core::float_format_t scientific = {.form = core::float_form_t::scientific, .precision = 2000, .has_precision = true};
    length = 0;
    _expect(expected, &length, digits, 1, 0);
    _expect(expected, &length, ".", 1, 0);
    _expect(expected, &length, digits + 1, count - 1, 2000 - (count - 1));
    _expect(expected, &length, "e-324", 5, 0);
    PYCO_SCRIPT_CHECK(context, _formats_long(&text, 5e-324, scientific, expected, length));
    length = 0;
    _expect(expected, &length, "1.", 2, 2000);
    _expect(expected, &length, "e+00", 4, 0);
    PYCO_SCRIPT_CHECK(context, _formats_long(&text, 1.0, scientific, expected, length));
    // A sign and zero padding around a long precision: 2003 characters padded to 2010.
    length = 0;
    _expect(expected, &length, "-", 1, 7);
    _expect(expected, &length, "1.", 2, 2000);
    PYCO_SCRIPT_CHECK(context, _formats_long(&text, -1.0, {.form = core::float_form_t::fixed, .precision = 2000, .width = 2010, .zero_pad = true}, expected, length));
    // float32 too.
    core::clear(&text);
    PYCO_SCRIPT_REQUIRE(context, core::append_float(&text, 1.5f, {.form = core::float_form_t::fixed, .precision = 1500}));
    length = 0;
    _expect(expected, &length, "1.5", 3, 1499);
    PYCO_SCRIPT_CHECK(context, core::equal(core::view(&text), {.data = expected, .length = length}));
    core::destroy(&text);
}

// ---- cases: integers ------------------------------------------------------------------------------------------------

void integer_parse_holds_every_width(test::context_t *context)
{
    uint64_t value = 0;
    // The limits of each width, and one past them.
    PYCO_SCRIPT_CHECK(context, core::parse_integer(core::text("127"), true, 8, &value) && value == 127);
    PYCO_SCRIPT_CHECK(context, !core::parse_integer(core::text("128"), true, 8, &value));
    PYCO_SCRIPT_CHECK(context, core::parse_integer(core::text("-128"), true, 8, &value) && static_cast<int8_t>(value) == -128);
    PYCO_SCRIPT_CHECK(context, !core::parse_integer(core::text("-129"), true, 8, &value));
    PYCO_SCRIPT_CHECK(context, core::parse_integer(core::text("255"), false, 8, &value) && value == 255);
    PYCO_SCRIPT_CHECK(context, !core::parse_integer(core::text("256"), false, 8, &value));
    PYCO_SCRIPT_CHECK(context, core::parse_integer(core::text("-0"), false, 8, &value) && value == 0);
    PYCO_SCRIPT_CHECK(context, !core::parse_integer(core::text("-1"), false, 32, &value));
    PYCO_SCRIPT_CHECK(context, core::parse_integer(core::text("2147483647"), true, 32, &value) && value == 2147483647u);
    PYCO_SCRIPT_CHECK(context, !core::parse_integer(core::text("2147483648"), true, 32, &value));
    PYCO_SCRIPT_CHECK(context, core::parse_integer(core::text("-9223372036854775808"), true, 64, &value) && value == (uint64_t{1} << 63));
    PYCO_SCRIPT_CHECK(context, !core::parse_integer(core::text("9223372036854775808"), true, 64, &value));
    PYCO_SCRIPT_CHECK(context, core::parse_integer(core::text("18446744073709551615"), false, 64, &value) && value == UINT64_MAX);
    PYCO_SCRIPT_CHECK(context, !core::parse_integer(core::text("18446744073709551616"), false, 64, &value));
    PYCO_SCRIPT_CHECK(context, !core::parse_integer(core::text("99999999999999999999999"), false, 64, &value));
    // Data, not source: leading zeros and a `+`; no `_`, prefixes or spaces.
    PYCO_SCRIPT_CHECK(context, core::parse_integer(core::text("007"), true, 32, &value) && value == 7);
    PYCO_SCRIPT_CHECK(context, core::parse_integer(core::text("+42"), true, 32, &value) && value == 42);
    // 10 R6: a newline, two signs, and digits that are not ASCII's: an Arabic-Indic one (U+0661) and a full-width
    // one (U+FF11).
    const char *const refused[] = {"", "-", "+", "1_000", "0x10", " 1", "1 ", "1.0", "--1", "1\n", "+-1", "1.", "\xD9\xA1", "\xEF\xBC\x91"};
    bool none = true;
    for (const char *text : refused)
    {
        none = none && !core::parse_integer(core::text(text), true, 64, &value) && !core::parse_integer(core::text(text), false, 8, &value);
    }
    PYCO_SCRIPT_CHECK(context, none);
    // `-0` and `+0` are 0 in every width, signed and unsigned (U1).
    bool zeros = true;
    const uint32_t widths[] = {8, 16, 32, 64};
    for (uint32_t width : widths)
    {
        for (uint32_t is_signed = 0; is_signed < 2; is_signed++)
        {
            value = 9;
            zeros = zeros && core::parse_integer(core::text("-0"), is_signed == 1, width, &value) && value == 0;
            value = 9;
            zeros = zeros && core::parse_integer(core::text("+0"), is_signed == 1, width, &value) && value == 0;
        }
    }
    PYCO_SCRIPT_CHECK(context, zeros);
}

void integer_literals_scan_as_01_writes_them(test::context_t *context)
{
    core::uint128_t value = {};
    uint32_t offset = 0;
    PYCO_SCRIPT_CHECK(context, core::scan_integer_literal(core::text("1_000_000"), &value, &offset) == core::number_error_t::none && value.low == 1000000);
    PYCO_SCRIPT_CHECK(context, core::scan_integer_literal(core::text("0xFF_ff"), &value, &offset) == core::number_error_t::none && value.low == 0xFFFF);
    PYCO_SCRIPT_CHECK(context, core::scan_integer_literal(core::text("0b1010"), &value, &offset) == core::number_error_t::none && value.low == 10);
    PYCO_SCRIPT_CHECK(context, core::scan_integer_literal(core::text("0"), &value, &offset) == core::number_error_t::none && value.low == 0);
    PYCO_SCRIPT_CHECK(context, core::scan_integer_literal(core::text("340282366920938463463374607431768211455"), &value, &offset) == core::number_error_t::none && value.low == UINT64_MAX && value.high == UINT64_MAX);
    PYCO_SCRIPT_CHECK(context, core::scan_integer_literal(core::text("340282366920938463463374607431768211456"), &value, &offset) == core::number_error_t::out_of_range);
    // 2^128 in hex: the last digit's multiply carries out of the high word itself, where decimal only carries into it.
    PYCO_SCRIPT_CHECK(context, core::scan_integer_literal(core::text("0xffffffffffffffffffffffffffffffff"), &value, &offset) == core::number_error_t::none && value.low == UINT64_MAX && value.high == UINT64_MAX);
    PYCO_SCRIPT_CHECK(context, core::scan_integer_literal(core::text("0x100000000000000000000000000000000"), &value, &offset) == core::number_error_t::out_of_range);
    PYCO_SCRIPT_CHECK(context, core::scan_integer_literal(core::text("017"), &value, &offset) == core::number_error_t::leading_zero);
    PYCO_SCRIPT_CHECK(context, core::scan_integer_literal(core::text("1_000_"), &value, &offset) == core::number_error_t::misplaced_separator && offset == 5);
    PYCO_SCRIPT_CHECK(context, core::scan_integer_literal(core::text("1__0"), &value, &offset) == core::number_error_t::misplaced_separator && offset == 1);
    PYCO_SCRIPT_CHECK(context, core::scan_integer_literal(core::text("0x_1"), &value, &offset) == core::number_error_t::misplaced_separator && offset == 2);
    PYCO_SCRIPT_CHECK(context, core::scan_integer_literal(core::text("0b102"), &value, &offset) == core::number_error_t::bad_digit && offset == 4);
    PYCO_SCRIPT_CHECK(context, core::scan_integer_literal(core::text("12px"), &value, &offset) == core::number_error_t::bad_digit && offset == 2);
    PYCO_SCRIPT_CHECK(context, core::scan_integer_literal(core::text("0x"), &value, &offset) == core::number_error_t::bad_digit);
    PYCO_SCRIPT_CHECK(context, core::scan_integer_literal(core::text("0XFF"), &value, &offset) == core::number_error_t::upper_case);
}

void float_literals_scan_as_01_writes_them(test::context_t *context)
{
    core::decimal_number_t number = {};
    uint32_t offset = 0;
    PYCO_SCRIPT_CHECK(context, core::scan_float_literal(core::text("1.5e-3"), &number, &offset) == core::number_error_t::none && core::round_to_float64(number) == 1.5e-3);
    PYCO_SCRIPT_CHECK(context, core::scan_float_literal(core::text("2_000.0"), &number, &offset) == core::number_error_t::none && core::round_to_float64(number) == 2000.0);
    PYCO_SCRIPT_CHECK(context, core::scan_float_literal(core::text("1e9"), &number, &offset) == core::number_error_t::none && core::round_to_float32(number) == 1e9f);
    PYCO_SCRIPT_CHECK(context, core::scan_float_literal(core::text("0.1"), &number, &offset) == core::number_error_t::none && core::round_to_float32(number) == 0.1f && core::round_to_float64(number) == 0.1);
    PYCO_SCRIPT_CHECK(context, core::scan_float_literal(core::text("01.5"), &number, &offset) == core::number_error_t::leading_zero);
    PYCO_SCRIPT_CHECK(context, core::scan_float_literal(core::text("5."), &number, &offset) == core::number_error_t::malformed);
    PYCO_SCRIPT_CHECK(context, core::scan_float_literal(core::text("1e"), &number, &offset) == core::number_error_t::malformed);
    PYCO_SCRIPT_CHECK(context, core::scan_float_literal(core::text("1e+"), &number, &offset) == core::number_error_t::malformed);
    PYCO_SCRIPT_CHECK(context, core::scan_float_literal(core::text("0x1.8p1"), &number, &offset) == core::number_error_t::malformed);
    PYCO_SCRIPT_CHECK(context, core::scan_float_literal(core::text("1.5E3"), &number, &offset) == core::number_error_t::upper_case);
    PYCO_SCRIPT_CHECK(context, core::scan_float_literal(core::text("1._5"), &number, &offset) == core::number_error_t::misplaced_separator && offset == 2);
    PYCO_SCRIPT_CHECK(context, core::scan_float_literal(core::text("1.5_e3"), &number, &offset) == core::number_error_t::misplaced_separator && offset == 3);
    PYCO_SCRIPT_CHECK(context, core::scan_float_literal(core::text("1e_5"), &number, &offset) == core::number_error_t::misplaced_separator && offset == 2);
    PYCO_SCRIPT_CHECK(context, core::scan_float_literal(core::text("1e+_5"), &number, &offset) == core::number_error_t::misplaced_separator && offset == 3);
    PYCO_SCRIPT_CHECK(context, core::scan_float_literal(core::text("1.5f"), &number, &offset) == core::number_error_t::bad_digit && offset == 3);
}

void integers_format_in_every_base(test::context_t *context)
{
    core::string_builder_t text = {.bytes = {.allocator = context->allocator}};
    PYCO_SCRIPT_REQUIRE(context, core::append_integer(&text, 255, {.base = 16}));
    PYCO_SCRIPT_REQUIRE(context, core::append_byte(&text, ' '));
    PYCO_SCRIPT_REQUIRE(context, core::append_integer(&text, 5, {.base = 2}));
    PYCO_SCRIPT_REQUIRE(context, core::append_byte(&text, ' '));
    PYCO_SCRIPT_REQUIRE(context, core::append_integer(&text, 7, {.width = 3, .zero_pad = true}));
    PYCO_SCRIPT_REQUIRE(context, core::append_byte(&text, ' '));
    PYCO_SCRIPT_REQUIRE(context, core::append_integer(&text, -5, {.width = 3, .zero_pad = true}));
    PYCO_SCRIPT_REQUIRE(context, core::append_byte(&text, ' '));
    PYCO_SCRIPT_REQUIRE(context, core::append_integer(&text, INT64_MIN));
    PYCO_SCRIPT_REQUIRE(context, core::append_byte(&text, ' '));
    PYCO_SCRIPT_REQUIRE(context, core::append_unsigned(&text, UINT64_MAX, {.base = 16}));
    PYCO_SCRIPT_REQUIRE(context, core::append_byte(&text, ' '));
    PYCO_SCRIPT_REQUIRE(context, core::append_integer(&text, -10, {.base = 16, .width = 5}));
    // 10's example "{255:x} {5:b} {7:03} {-5:03}", then the extremes.
    PYCO_SCRIPT_CHECK(context, core::equal(core::view(&text), core::text("ff 101 007 -05 -9223372036854775808 ffffffffffffffff    -a")));
    core::destroy(&text);
}

// ---- cases: tables and the 128-bit product --------------------------------------------------------------------------

void float_tables_are_what_they_say(test::context_t *context)
{
    // Every entry recomputed with the reference integer, from the definitions float_tables.inc states.
    bool all = true;
    for (int32_t q = committed::POWERS_OF_FIVE_SMALLEST; q <= committed::POWERS_OF_FIVE_LARGEST && all; q++)
    {
        uint32_t index = static_cast<uint32_t>(2 * (q - committed::POWERS_OF_FIVE_SMALLEST));
        _reference_t power = {};
        _reference_set(&power, 1);
        _reference_times_power(&power, 5, q < 0 ? -q : q);
        uint32_t power_bits = 0;
        for (uint32_t top = power.limbs[power.count - 1]; top; top >>= 1)
        {
            power_bits++;
        }
        power_bits += (power.count - 1) * 16;
        _scaled_t entry = {};
        _reference_set(&entry.m, committed::POWERS_OF_FIVE[index]);
        _reference_times_power(&entry.m, 2, 64);
        _reference_t low = {};
        _reference_set(&low, committed::POWERS_OF_FIVE[index + 1]);
        // entry = high * 2^64 + low
        for (uint32_t limb = 0; limb < low.count; limb++)
        {
            uint32_t carry = low.limbs[limb];
            for (uint32_t at = limb; carry; at++)
            {
                uint32_t sum = (at < entry.m.count ? entry.m.limbs[at] : 0) + carry;
                if (at >= entry.m.count)
                {
                    entry.m.count = at + 1;
                }
                entry.m.limbs[at] = sum & 0xFFFF;
                carry = sum >> 16;
            }
        }
        bool top_bit = (committed::POWERS_OF_FIVE[index] >> 63) == 1;
        if (q >= 0)
        {
            // floor(5^q * 2^(128 - bits)): entry * 2^(bits - 128) <= 5^q < (entry + 1) * 2^(bits - 128)
            _scaled_t exact = {};
            _reference_set(&exact.m, 1);
            exact.fives = q;
            entry.twos = static_cast<int64_t>(power_bits) - 128;
            _scaled_t next = entry;
            _reference_add(&next.m, 1);
            all = top_bit && _compare_scaled(entry, exact) <= 0 && _compare_scaled(next, exact) > 0;
        }
        else
        {
            // ceil(2^(127 + bits) / 5^-q): (entry - 1) * 5^-q < 2^(127 + bits) <= entry * 5^-q
            _scaled_t scaled = entry;
            scaled.fives = -q;
            _scaled_t target = {};
            _reference_set(&target.m, 1);
            target.twos = 127 + power_bits;
            _scaled_t previous = scaled;
            uint32_t borrow = 1;
            for (uint32_t at = 0; borrow; at++)
            {
                if (previous.m.limbs[at] >= borrow)
                {
                    previous.m.limbs[at] -= borrow;
                    borrow = 0;
                }
                else
                {
                    previous.m.limbs[at] = 0xFFFF;
                }
            }
            all = top_bit && _compare_scaled(scaled, target) >= 0 && _compare_scaled(previous, target) < 0;
        }
    }
    PYCO_SCRIPT_CHECK(context, all);
    for (int32_t k = committed::SCHUBFACH_K_SMALLEST; k <= committed::SCHUBFACH_K_LARGEST && all; k++)
    {
        uint32_t index = static_cast<uint32_t>(2 * (k - committed::SCHUBFACH_K_SMALLEST));
        uint64_t g1 = committed::SCHUBFACH_G[index];
        uint64_t g0 = committed::SCHUBFACH_G[index + 1];
        // g = g1 * 2^63 + g0, with 2^125 < g <= 2^126 and g - 1 <= 10^-k * 2^r < g for the r that puts g there.
        _scaled_t g = {};
        _reference_set(&g.m, g1);
        _reference_times_power(&g.m, 2, 63);
        _reference_t low = {};
        _reference_set(&low, g0);
        for (uint32_t limb = 0; limb < low.count; limb++)
        {
            uint32_t carry = low.limbs[limb];
            for (uint32_t at = limb; carry; at++)
            {
                uint32_t sum = (at < g.m.count ? g.m.limbs[at] : 0) + carry;
                if (at >= g.m.count)
                {
                    g.m.count = at + 1;
                }
                g.m.limbs[at] = sum & 0xFFFF;
                carry = sum >> 16;
            }
        }
        // r = 125 - floor(log2(10^-k)), with floor(log2(10^-k)) worked out exactly from the bits of 10^|k|.
        _reference_t power = {};
        _reference_set(&power, 1);
        _reference_times_power(&power, 10, k < 0 ? -k : k);
        int64_t bits = 0;
        for (uint32_t top = power.limbs[power.count - 1]; top; top >>= 1)
        {
            bits++;
        }
        bits += (power.count - 1) * 16;
        int64_t floor_log2 = k <= 0 ? bits - 1 : -bits; // 10^k is never a power of two for k > 0
        int64_t r = 125 - floor_log2;
        _scaled_t beta = {};
        _reference_set(&beta.m, 1);
        beta.twos = r - k;
        beta.fives = -k;
        _scaled_t below = g;
        uint32_t borrow = 1;
        for (uint32_t at = 0; borrow; at++)
        {
            if (below.m.limbs[at] >= borrow)
            {
                below.m.limbs[at] -= borrow;
                borrow = 0;
            }
            else
            {
                below.m.limbs[at] = 0xFFFF;
            }
        }
        all = g1 < (uint64_t{1} << 63) && g0 < (uint64_t{1} << 63) && _compare_scaled(below, beta) <= 0 && _compare_scaled(g, beta) > 0;
    }
    PYCO_SCRIPT_CHECK(context, all);
}

void multiply_128_is_the_same_everywhere(test::context_t *context)
{
    test::random_t random = {.state = test::seed(context)};
    bool same = true;
    const uint64_t edges[] = {0, 1, UINT64_MAX, uint64_t{1} << 63, 0xFFFFFFFFull, 0x100000000ull};
    for (uint64_t first : edges)
    {
        for (uint64_t second : edges)
        {
            core::uint128_t native = core::multiply_128(first, second);
            core::uint128_t portable = core::multiply_128_portable(first, second);
            same = same && native.low == portable.low && native.high == portable.high;
        }
    }
    for (uint32_t step = 0; step < 10000 && same; step++)
    {
        uint64_t first = test::next(&random);
        uint64_t second = test::next(&random);
        core::uint128_t native = core::multiply_128(first, second);
        core::uint128_t portable = core::multiply_128_portable(first, second);
        same = native.low == portable.low && native.high == portable.high;
    }
    PYCO_SCRIPT_CHECK(context, same);
    core::uint128_t square = core::multiply_128(UINT64_MAX, UINT64_MAX); // (2^64 - 1)^2 = 2^128 - 2^65 + 1
    PYCO_SCRIPT_CHECK(context, square.low == 1 && square.high == UINT64_MAX - 1);
}

// AQ316: the native count and the portable one agree on zero, every single bit, every run of low ones, and drawn values
// with a drawn number of leading zeros.
void leading_zeros_is_the_same_everywhere(test::context_t *context)
{
    test::random_t random = {.state = test::seed(context)};
    bool same = core::leading_zeros(0) == 64 && core::leading_zeros_portable(0) == 64;
    for (uint32_t shift = 0; shift < 64; shift++)
    {
        uint64_t bit = uint64_t{1} << shift;
        same = same && core::leading_zeros(bit) == 63 - shift && core::leading_zeros_portable(bit) == 63 - shift;
        same = same && core::leading_zeros(bit | (bit - 1)) == core::leading_zeros_portable(bit | (bit - 1));
    }
    for (uint32_t step = 0; step < 10000 && same; step++)
    {
        uint64_t value = test::next(&random) >> (test::next(&random) % 64);
        same = core::leading_zeros(value) == core::leading_zeros_portable(value);
    }
    PYCO_SCRIPT_CHECK(context, same);
}

// AQ319: the native trailing count and the portable one agree on zero, every single bit, every run of high ones, and
// drawn values with a drawn number of trailing zeros.
void trailing_zeros_is_the_same_everywhere(test::context_t *context)
{
    test::random_t random = {.state = test::seed(context)};
    bool same = core::trailing_zeros(0) == 64 && core::trailing_zeros_portable(0) == 64;
    for (uint32_t shift = 0; shift < 64; shift++)
    {
        uint64_t bit = uint64_t{1} << shift;
        same = same && core::trailing_zeros(bit) == shift && core::trailing_zeros_portable(bit) == shift;
        same = same && core::trailing_zeros(~(bit - 1)) == core::trailing_zeros_portable(~(bit - 1));
    }
    for (uint32_t step = 0; step < 10000 && same; step++)
    {
        uint64_t value = test::next(&random) << (test::next(&random) % 64);
        same = core::trailing_zeros(value) == core::trailing_zeros_portable(value);
    }
    PYCO_SCRIPT_CHECK(context, same);
}
