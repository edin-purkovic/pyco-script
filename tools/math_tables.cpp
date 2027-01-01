// tools/math_tables.cpp - pyco-script-math-tables: prints pyco-script/src/core/math_tables.inc, the tables and
// constants of core's float32 transcendentals (plans/005-data 09 R3, Q8: each computed by the reference, each written
// as its bits), and given `float64`, math_tables64.inc, the float64 transcendentals' (09-3). Every value is the
// reference's nearest float64, decided by its ball, or a rational rounded exactly; a float64 table's pair is that
// nearest and then the rest past it (evaluate_rest, constant_rest), and a cut constant the nearest multiple of 2^-42,
// then its rest. The ctest entries pyco-script-math-tables-match and -64-match check the committed files are what this
// prints. It fails, printing nothing past the line that could not be decided, if any value is undecided.

#include "reference/reference.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

using namespace pyco_script;

namespace
{
    reference::context_t *_context = nullptr;

    uint64_t _bits_of(double value)
    {
        uint64_t bits = 0;
        memcpy(&bits, &value, sizeof(bits));
        return bits;
    }

    uint64_t _decided(reference::outcome_t outcome, const char *what)
    {
        if (!outcome.decided)
        {
            fprintf(stderr, "pyco-script-math-tables: %s undecided\n", what);
            exit(1);
        }
        return outcome.bits;
    }

    uint64_t _function(reference::function_t function, double x, const char *what)
    {
        return _decided(reference::evaluate(_context, function, reference::format_t::float64, reference::mode_t::nearest, _bits_of(x), 0), what);
    }

    uint64_t _constant(reference::constant_t constant, const char *what)
    {
        return _decided(reference::constant_rounded(_context, constant, reference::format_t::float64, reference::mode_t::nearest), what);
    }

    void _table(const char *name, const char *comment, const uint64_t *values, uint32_t count, uint32_t first)
    {
        printf("\n// %s\nstatic const uint64_t %s[%u] = {\n", comment, name, count);
        for (uint32_t index = 0; index < count; index++)
        {
            printf("    0x%016llXull, // %u\n", static_cast<unsigned long long>(values[index]), first + index);
        }
        printf("};\n");
    }

    uint64_t _inverse(uint64_t denominator)
    {
        return reference::quotient_rounded(reference::format_t::float64, reference::mode_t::nearest, 1, denominator);
    }

    // sin's and cos's coefficients as the quadrant chooses between them: a row each, sin's with a 0 for its eighth.
    void _turn_coefficients(const uint64_t *cosine, const uint64_t *sine)
    {
        printf("\n// cos(r): 1 - r^2/2! + ... + r^16/16!, then sin(r): r - r^3/3! + ... + r^15/15!: the magnitudes from r^2 and r^3.\n"
               "alignas(64) static const uint64_t MATH_TURN_COEFFICIENTS[2][8] = {\n");
        for (uint32_t row = 0; row < 2; row++)
        {
            const uint64_t *denominators = row == 0 ? cosine : sine;
            printf("    {\n");
            for (uint32_t index = 0; index < 8; index++)
            {
                if (denominators[index] == 0)
                {
                    printf("        0x0000000000000000ull, // 0\n");
                    continue;
                }
                printf("        0x%016llXull, // 1/%llu\n", static_cast<unsigned long long>(_inverse(denominators[index])), static_cast<unsigned long long>(denominators[index]));
            }
            printf("    },\n");
        }
        printf("};\n");
    }

    // pi/2 in three parts that a quarter turn's count multiplies: its nearest float64 cut in two, so that the first two
    // products are exact, then the rest.
    void _half_pi_parts()
    {
        const uint64_t nearest = _constant(reference::constant_t::half_pi, "pi/2");
        const uint64_t first = nearest & ~((uint64_t{1} << 26) - 1);
        double parts[2] = {};
        memcpy(&parts[0], &nearest, sizeof(nearest));
        memcpy(&parts[1], &first, sizeof(first));
        const uint64_t second = _bits_of(parts[0] - parts[1]); // exact: the low 26 bits
        const uint64_t rest = _decided(reference::constant_rest(_context, reference::constant_t::half_pi, nearest, 0), "pi/2's rest");
        printf("// pi/2 in three parts, sin, cos and tan's short reduction: its nearest's high 27 bits, its low 26, then the rest.\n");
        printf("static const uint64_t MATH_HALF_PI_PARTS[3] = {0x%016llXull, 0x%016llXull, 0x%016llXull};\n", static_cast<unsigned long long>(first), static_cast<unsigned long long>(second), static_cast<unsigned long long>(rest));
    }

    void _coefficients(const char *name, const char *comment, const uint64_t *denominators, uint32_t count)
    {
        printf("\n// %s\nstatic const uint64_t %s[%u] = {\n", comment, name, count);
        for (uint32_t index = 0; index < count; index++)
        {
            printf("    0x%016llXull, // 1/%llu\n", static_cast<unsigned long long>(_inverse(denominators[index])), static_cast<unsigned long long>(denominators[index]));
        }
        printf("};\n");
    }
} // namespace

// core/math_tables.inc: the float32 transcendentals' tables.
static int _float32()
{
    printf("// core/math_tables.inc - generated by tools/math_tables.cpp: do not edit. core/math_float32.cpp includes it,\n"
           "// and the ctest entry pyco-script-math-tables-match checks it is what the generator prints. Each value is a\n"
           "// float64's bits: the reference's nearest (tests/reference, decided by its ball) or a rational rounded exactly.\n");
    printf("\nconstexpr uint64_t MATH_PI = 0x%016llXull;\n", static_cast<unsigned long long>(_constant(reference::constant_t::pi, "pi")));
    printf("constexpr uint64_t MATH_HALF_PI = 0x%016llXull;\n", static_cast<unsigned long long>(_constant(reference::constant_t::half_pi, "pi/2")));
    printf("constexpr uint64_t MATH_LN2 = 0x%016llXull;\n", static_cast<unsigned long long>(_constant(reference::constant_t::ln2, "ln 2")));
    printf("constexpr uint64_t MATH_INVERSE_LN2 = 0x%016llXull;\n", static_cast<unsigned long long>(_constant(reference::constant_t::inverse_ln2, "1/ln 2")));
    printf("constexpr uint64_t MATH_INVERSE_LN10 = 0x%016llXull;\n",
           static_cast<unsigned long long>(_constant(reference::constant_t::inverse_ln10, "1/ln 10")));
    printf("// ln 2/64 split: its nearest with the low 16 significand bits cleared, then the rest rounded (Cody and Waite).\n");
    printf("constexpr uint64_t MATH_LN2_64_HIGH = 0x%016llXull;\n",
           static_cast<unsigned long long>(_constant(reference::constant_t::ln2_sixty_fourth_high, "ln 2/64's high part")));
    printf("constexpr uint64_t MATH_LN2_64_LOW = 0x%016llXull;\n",
           static_cast<unsigned long long>(_constant(reference::constant_t::ln2_sixty_fourth_low, "ln 2/64's low part")));

    _half_pi_parts();

    uint64_t values[200];
    char what[64];
    for (uint32_t j = 0; j < 64; j++)
    {
        snprintf(what, sizeof(what), "2^(%u/64)", j);
        values[j] = _function(reference::function_t::exp2, j / 64.0, what);
    }
    _table("MATH_EXP2_TABLE", "2^(j/64), j 0 to 63: exp's and exp2's reduction.", values, 64, 0);
    for (uint32_t j = 192; j <= 384; j++)
    {
        snprintf(what, sizeof(what), "log(%u/256)", j);
        values[j - 192] = _function(reference::function_t::log, j / 256.0, what);
    }
    _table("MATH_LOG_TABLE", "log(j/256), j 192 to 384: the logarithms' reduction, m in [3/4, 3/2] near c = j/256.", values, 193, 192);
    for (uint32_t j = 192; j <= 384; j++)
    {
        values[j - 192] = reference::quotient_rounded(reference::format_t::float64, reference::mode_t::nearest, 256, j);
    }
    _table("MATH_LOG_INVERSES", "256/j, j 192 to 384: 1/c, by which what m is past c is multiplied.", values, 193, 192);
    for (uint32_t k = 0; k <= 16; k++)
    {
        snprintf(what, sizeof(what), "atan(%u/16)", k);
        values[k] = _function(reference::function_t::atan, k / 16.0, what);
    }
    _table("MATH_ATAN_TABLE", "atan(k/16), k 0 to 16: atan's reduction.", values, 17, 0);
    if (!reference::two_over_pi_words(_context, 6, values))
    {
        fprintf(stderr, "pyco-script-math-tables: 2/pi's bits undecided\n");
        return 1;
    }
    printf("\n// 2/pi, its first 53 bits: a quarter turn's count for the short reduction.\n");
    printf("constexpr uint64_t MATH_TWO_OVER_PI_CUT = 0x%016llXull;\n", static_cast<unsigned long long>(_bits_of(static_cast<double>(values[0] >> 11) / 9007199254740992.0))); // 2^53
    printf("\n// 2/pi's binary fraction, 384 bits, the first word's top bit 2^-1: sin, cos and tan's reduction (Payne and Hanek).\n");
    printf("static const uint64_t MATH_TWO_OVER_PI[6] = {\n");
    for (uint32_t index = 0; index < 6; index++)
    {
        printf("    0x%016llXull,\n", static_cast<unsigned long long>(values[index]));
    }
    printf("};\n");
    static const uint64_t EXP[] = {2, 6, 24, 120};
    static const uint64_t LOG1P[] = {2, 3, 4, 5, 6};
    static const uint64_t SIN[] = {6, 120, 5040, 362880, 39916800, 6227020800, 1307674368000, 0};
    static const uint64_t COS[] = {2, 24, 720, 40320, 3628800, 479001600, 87178291200, 20922789888000};
    static const uint64_t ATAN[] = {3, 5, 7, 9};
    _coefficients("MATH_EXP_COEFFICIENTS", "exp(s): 1 + s + s^2/2! + ... + s^5/5!, the coefficients of s^2 to s^5.", EXP, 4);
    _coefficients("MATH_LOG1P_COEFFICIENTS", "log1p(z): z - z^2/2 + z^3/3 - ... - z^6/6, the coefficients' magnitudes from z^2.", LOG1P, 5);
    _turn_coefficients(COS, SIN);
    _coefficients("MATH_ATAN_COEFFICIENTS", "atan(u): u - u^3/3 + ... + u^9/9, the magnitudes from u^3.", ATAN, 4);
    return 0;
}

namespace
{
    double _value_of(uint64_t bits)
    {
        double value = 0.0;
        memcpy(&value, &bits, sizeof(value));
        return value;
    }

    // A rest's bits, a zero rest written +0 whatever its sign (an exact entry's, R_j = 1's).
    uint64_t _rest(reference::outcome_t outcome, const char *what)
    {
        uint64_t bits = _decided(outcome, what);
        return bits == 0x8000000000000000ull ? 0 : bits;
    }

    // f(x)'s pair: its nearest float64, then the rest past it rounded to the nearest.
    void _function_pair(reference::function_t function, double x, const char *what, uint64_t *pair)
    {
        pair[0] = _function(function, x, what);
        pair[1] = _rest(reference::evaluate_rest(_context, function, _bits_of(x), 0, pair[0], 0), what);
    }

    void _constant_pair(reference::constant_t constant, const char *what, uint64_t *pair)
    {
        pair[0] = _constant(constant, what);
        pair[1] = _rest(reference::constant_rest(_context, constant, pair[0], 0), what);
    }

    // The nearest multiple of 2^quantum to a value given as its nearest float64 and the sign of its rest: the float64's
    // two neighbours on the quantum's grid, the nearer, a tie (the float64 on a half quantum) decided by the rest's
    // sign, so the rounding is the exact value's. Exact: the float64 is on a finer grid.
    double _on_grid(double nearest, double rest, int32_t quantum)
    {
        double unit = 1.0;
        for (int32_t step = 0; step < (quantum < 0 ? -quantum : quantum); step++)
        {
            unit = quantum < 0 ? unit * 0.5 : unit * 2.0;
        }
        double scaled = nearest / unit; // exact: a power of two
        double down = static_cast<double>(static_cast<int64_t>(scaled));
        if (down > scaled)
        {
            down -= 1.0;
        }
        double below = scaled - down; // exact, in [0, 1)
        bool up = below > 0.5 || (below == 0.5 && rest > 0);
        return (up ? down + 1.0 : down) * unit;
    }

    uint64_t _quotient(uint64_t numerator, uint64_t denominator)
    {
        return reference::quotient_rounded(reference::format_t::float64, reference::mode_t::nearest, numerator, denominator);
    }

    void _pairs(const char *name, const char *comment, const uint64_t *values, uint32_t count, uint32_t first)
    {
        printf("\n// %s\nstatic const uint64_t %s[%u] = {\n", comment, name, 2 * count);
        for (uint32_t index = 0; index < count; index++)
        {
            printf("    0x%016llXull, 0x%016llXull, // %u\n", static_cast<unsigned long long>(values[2 * index]),
                   static_cast<unsigned long long>(values[2 * index + 1]), first + index);
        }
        printf("};\n");
    }

    void _constant_line(const char *name, const char *comment, const uint64_t *pair)
    {
        printf("static const uint64_t %s[2] = {0x%016llXull, 0x%016llXull}; // %s\n", name, static_cast<unsigned long long>(pair[0]),
               static_cast<unsigned long long>(pair[1]), comment);
    }

    void _scalar(const char *name, const char *comment, uint64_t bits)
    {
        printf("constexpr uint64_t %s = 0x%016llXull; // %s\n", name, static_cast<unsigned long long>(bits), comment);
    }

    // Each 1/n rounded, its sign + where `negative` says so, written with n.
    void _signed_coefficients(const char *name, const char *comment, const uint64_t *denominators, const bool *negative, uint32_t count)
    {
        printf("\n// %s\nstatic const uint64_t %s[%u] = {\n", comment, name, count);
        for (uint32_t index = 0; index < count; index++)
        {
            uint64_t bits = _quotient(1, denominators[index]) | (negative[index] ? 0x8000000000000000ull : 0);
            printf("    0x%016llXull, // %s1/%llu\n", static_cast<unsigned long long>(bits), negative[index] ? "-" : "",
                   static_cast<unsigned long long>(denominators[index]));
        }
        printf("};\n");
    }
} // namespace

// core/math_tables64.inc: the float64 transcendentals' tables (09-3), each entry a pair, hi then lo.
static int _float64()
{
    printf("// core/math_tables64.inc - generated by tools/math_tables.cpp float64: do not edit. core/math_float64.cpp\n"
           "// includes it, and the ctest entry pyco-script-math-tables-64-match checks it is what the generator prints. Each\n"
           "// value is a float64's bits from the reference (tests/reference, decided by its ball): a pair is the nearest, then\n"
           "// the rest past it rounded to the nearest; a cut constant is the nearest multiple of 2^-42, then its rest.\n\n");
    uint64_t values[512];
    uint64_t pair[2];
    char what[64];
    _constant_pair(reference::constant_t::pi, "pi", pair);
    _constant_line("MATH64_PI", "pi: nearest, then the rest", pair);
    _constant_pair(reference::constant_t::half_pi, "pi/2", pair);
    _constant_line("MATH64_HALF_PI", "pi/2: nearest, then the rest", pair);
    _constant_pair(reference::constant_t::ln2, "ln 2", pair);
    _constant_line("MATH64_LN2", "ln 2: nearest, then the rest", pair);
    double ln2_42 = _on_grid(_value_of(pair[0]), _value_of(pair[1]), -42);
    _scalar("MATH64_LN2_HIGH42", "ln 2 to 2^-42: k ln 2 exact for |k| < 2^11", _bits_of(ln2_42));
    _scalar("MATH64_LN2_LOW42", "ln 2's rest past it",
            _rest(reference::constant_rest(_context, reference::constant_t::ln2, _bits_of(ln2_42), 0), "ln 2's rest past 2^-42"));
    _constant_pair(reference::constant_t::ln2_over_128, "ln 2/128", pair);
    double l1 = _on_grid(_value_of(pair[0]), _value_of(pair[1]), -42); // 35 significant bits: ln 2/128 in [2^-8, 2^-7)
    _scalar("MATH64_LN2_128_HIGH", "ln 2/128 to 2^-42, 35 bits: k L1 exact for |k| < 2^18", _bits_of(l1));
    _scalar("MATH64_LN2_128_LOW", "ln 2/128's rest past it",
            _rest(reference::constant_rest(_context, reference::constant_t::ln2_over_128, _bits_of(l1), 0), "ln 2/128's rest past 2^-42"));
    _scalar("MATH64_INVERSE_LN2_128", "128/ln 2, nearest", _constant(reference::constant_t::inverse_ln2_over_128, "128/ln 2"));
    _constant_pair(reference::constant_t::inverse_ln2, "1/ln 2", pair);
    _constant_line("MATH64_INVERSE_LN2", "1/ln 2: nearest, then the rest", pair);
    _constant_pair(reference::constant_t::inverse_ln10, "1/ln 10", pair);
    _constant_line("MATH64_INVERSE_LN10", "1/ln 10: nearest, then the rest", pair);
    for (uint32_t j = 0; j < 128; j++)
    {
        snprintf(what, sizeof(what), "2^(%u/128)", j);
        _function_pair(reference::function_t::exp2, j / 128.0, what, values + 2 * j);
    }
    _pairs("MATH64_EXP2_TABLE", "2^(j/128), j 0 to 127: exp_core's table.", values, 128, 0);
    for (uint32_t j = 192; j <= 384; j++)
    {
        values[j - 192] = _quotient(256, j);
    }
    printf("\n// R_j = 256/j rounded, j 192 to 384: log_dd's reciprocal, z = m R_j - 1 exact (Tang).\n");
    printf("static const uint64_t MATH64_LOG_RECIPROCAL[193] = {\n");
    for (uint32_t j = 192; j <= 384; j++)
    {
        printf("    0x%016llXull, // %u\n", static_cast<unsigned long long>(values[j - 192]), j);
    }
    printf("};\n");
    for (uint32_t j = 192; j <= 384; j++)
    {
        // T_j = -log(R_j): its nearest multiple of 2^-42, then the rest, -(log R_j - (-T_hi)).
        snprintf(what, sizeof(what), "-log(R_%u)", j);
        double r = _value_of(_quotient(256, j));
        _function_pair(reference::function_t::log, r, what, pair);
        double t_hi = _on_grid(-_value_of(pair[0]), -_value_of(pair[1]), -42);
        uint64_t rest = _rest(reference::evaluate_rest(_context, reference::function_t::log, _bits_of(r), 0, _bits_of(-t_hi), 0), what);
        values[2 * (j - 192)] = _bits_of(t_hi);
        values[2 * (j - 192) + 1] = rest == 0 ? 0 : rest ^ 0x8000000000000000ull;
    }
    _pairs("MATH64_LOG_TABLE", "-log(R_j) to 2^-42, then the rest, j 192 to 384: log_dd's table.", values, 193, 192);
    for (uint32_t k = 0; k <= 64; k++)
    {
        snprintf(what, sizeof(what), "atan(%u/64)", k);
        _function_pair(reference::function_t::atan, k / 64.0, what, values + 2 * k);
    }
    _pairs("MATH64_ATAN_TABLE", "atan(k/64), k 0 to 64: atan_ratio's table.", values, 65, 0);
    for (uint32_t k = 0; k <= 50; k++)
    {
        snprintf(what, sizeof(what), "sin(%u/64)", k);
        _function_pair(reference::function_t::sin, k / 64.0, what, values + 2 * k);
    }
    _pairs("MATH64_SIN_TABLE", "sin(k/64), k 0 to 50: sin and cos on |r| <= pi/4.", values, 51, 0);
    for (uint32_t k = 0; k <= 50; k++)
    {
        snprintf(what, sizeof(what), "cos(%u/64)", k);
        _function_pair(reference::function_t::cos, k / 64.0, what, values + 2 * k);
    }
    _pairs("MATH64_COS_TABLE", "cos(k/64), k 0 to 50.", values, 51, 0);
    if (!reference::two_over_pi_words(_context, 20, values))
    {
        fprintf(stderr, "pyco-script-math-tables: 2/pi's bits undecided\n");
        return 1;
    }
    printf("\n// 2/pi's binary fraction, 1280 bits, the first word's top bit 2^-1: the reduction's 192-bit window.\n");
    printf("static const uint64_t MATH64_TWO_OVER_PI[20] = {\n");
    for (uint32_t index = 0; index < 20; index++)
    {
        printf("    0x%016llXull,\n", static_cast<unsigned long long>(values[index]));
    }
    printf("};\n");
    static const uint64_t EXP[] = {2, 6, 24, 120, 720};
    static const bool EXP_SIGNS[] = {false, false, false, false, false};
    static const uint64_t LOG1P[] = {3, 4, 5, 6, 7, 8};
    static const bool LOG1P_SIGNS[] = {false, true, false, true, false, true};
    static const uint64_t ATAN[] = {3, 5, 7, 9};
    static const bool ATAN_SIGNS[] = {false, true, false, true};
    static const uint64_t SIN[] = {6, 120, 5040};
    static const uint64_t COS[] = {2, 24, 720};
    static const bool TRIG_SIGNS[] = {false, true, false};
    _signed_coefficients("MATH64_EXP_COEFFICIENTS", "exp_core: r^2/2! to r^6/6!.", EXP, EXP_SIGNS, 5);
    _signed_coefficients("MATH64_LOG1P_COEFFICIENTS", "log1p(z) past z - z^2/2: z^3/3 to -z^8/8.", LOG1P, LOG1P_SIGNS, 6);
    _signed_coefficients("MATH64_ATAN_COEFFICIENTS", "atan_ratio's g: 1/3 - u^2/5 + u^4/7 - u^6/9, atan(u) = u - u^3 g.", ATAN, ATAN_SIGNS, 4);
    _signed_coefficients("MATH64_SIN_COEFFICIENTS", "sin's gs: 1/6 - s^2/120 + s^4/5040, sin(s) = s - s^3 gs.", SIN, TRIG_SIGNS, 3);
    _signed_coefficients("MATH64_COS_COEFFICIENTS", "cos's gc: 1/2 - s^2/24 + s^4/720, cos(s) - 1 = -s^2 gc.", COS, TRIG_SIGNS, 3);
    return 0;
}

int main(int argument_count, char **arguments)
{
    _context = reference::make_context();
    int status = 1;
    if (argument_count == 1)
    {
        status = _float32();
    }
    else if (argument_count == 2 && strcmp(arguments[1], "float64") == 0)
    {
        status = _float64();
    }
    else
    {
        fprintf(stderr, "usage: pyco-script-math-tables [float64]\n");
    }
    reference::free_context(_context);
    return status;
}
