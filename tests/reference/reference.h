#pragma once
// reference/reference.h - the reference (plans/005-data 09 Q6, R15): each of 21's transcendentals, and `sqrt`, rounded
// exactly to `float32` or `float64` from multiple-precision arithmetic, the judge of core/math's functions. A test
// library, never in the library (the dependency check refuses its namespace in libpyco_script.a).
//
// - **Its numbers are balls:** a signed fixed-point value of `F` fraction bits (a natural number of 64-bit words) with
//   a radius in the same unit, holding the exact value. Every operation's result holds every exact result its operands'
//   balls allow: a truncation adds one unit, a product adds each operand's magnitude times the other's radius.
// - **A result is decided only when both ends of its ball round to the same bits** in the mode asked; otherwise `F`
//   doubles and the work is redone (Ziv's strategy), up to `MOST_FRACTION_BITS`.
// - **Why the raising ends:** an exact result is recognized before any evaluation (`sqrt` of a square, `exp2` of an
//   integer, `log2` of a power of two, `log10` of 10^k, `pow`'s exact cases, each function's exact zeros and ones);
//   every other result is irrational (Lindemann and Weierstrass, Gelfond and Schneider), so no rounding boundary, and
//   its ball eventually excludes every boundary.
// - **Its constants by series:** pi by Machin's formula, ln 2 as 2 atanh(1/3), ln 10 as 3 ln 2 + 2 atanh(1/9), each
//   series' tail bounded, each at the precision asked, cached in the caller's context.
// - **What it is held to:** the literature's digits of pi, e and ln 2, identities inside its balls, and the auditor's
//   reference, written apart (tools/reference_check.cpp over the auditor's files; a sample of them in the suite).
//
// Its special values are IEEE 754-2019's 9.2 (and its `pow`, Annex F's): a NaN result is the default quiet NaN, and is
// alike with any NaN where compared.

#include <stdint.h>

namespace pyco_script
{
    namespace reference
    {
        enum class format_t : uint8_t
        {
            float32,
            float64,
        };

        // 21's functions the reference evaluates, `atan2` and `pow` of two arguments.
        enum class function_t : uint8_t
        {
            sqrt,
            sin,
            cos,
            tan,
            asin,
            acos,
            atan,
            exp,
            exp2,
            log,
            log2,
            log10,
            atan2,
            pow,
        };
        constexpr uint32_t FUNCTION_COUNT = 14;

        // The rounding asked: to nearest, ties to even; or in magnitude, toward zero or away from it (the auditor's
        // files give all three, which bracket any result under one ulp).
        enum class mode_t : uint8_t
        {
            nearest,
            toward_zero,
            away_from_zero,
        };

        // The raising's ceiling: past it a result is undecided, which only a defect can cause (each run logs it).
        constexpr uint32_t MOST_FRACTION_BITS = 1u << 13;

        // A result: its bits in the format, the fraction bits that decided it (0 for a special or exact result), and
        // whether it was decided at all.
        struct outcome_t
        {
            uint64_t bits;
            uint32_t fraction_bits;
            bool decided;
        };

        struct context_t;

        // A context holds the constants computed so far, so a run computes each once a precision. One a thread; made
        // by `make_context`, freed by `free_context`.
        context_t *make_context();
        void free_context(context_t *context);

        // `function` at `x` (and `y` for `atan2(x, y)`, `pow(x, y)`), each the bits of a value of `format`, rounded by
        // `mode`.
        outcome_t evaluate(context_t *context, function_t function, format_t format, mode_t mode, uint64_t x, uint64_t y);

        // Each function's name as 21 spells it, and the function of a name (false for none).
        const char *name_of(function_t function);
        bool function_named(const char *name, function_t *function);

        // The constants core/math's tables are built from, each rounded once by the reference: pi, pi/2, ln 2, 1/ln 2,
        // 1/ln 10 and ln 2/64; and ln 2/64 split for a reduction: its nearest with the significand's low 16 bits
        // cleared (37 bits, so k times it is exact for |k| under 2^16), and the rest, rounded.
        enum class constant_t : uint8_t
        {
            pi,
            half_pi,
            ln2,
            inverse_ln2,
            inverse_ln10,
            ln2_sixty_fourth,
            ln2_sixty_fourth_high,
            ln2_sixty_fourth_low,
            ln2_over_128,     // float64's exp reduction (09-3), split by the table tool through constant_rest
            inverse_ln2_over_128,
        };
        outcome_t constant_rounded(context_t *context, constant_t constant, format_t format, mode_t mode);

        // The rest of a float64 function's or constant's exact value past `high`, a float64's bits: (f - high) 2^scale
        // rounded to the nearest float64, decided by the same raising as `evaluate` (09-3: a table's pair, high then
        // the rest at scale 0; the measure's error in units of the result's ulp, at scale minus that ulp's exponent, so
        // a subnormal result's rest is not cut to whole units). Its inputs are float64's bits; a float32 value is given
        // widened, which is exact. A non-finite result has no rest (undecided). Not for ln2_sixty_fourth_high or _low.
        outcome_t evaluate_rest(context_t *context, function_t function, uint64_t x, uint64_t y, uint64_t high, int32_t scale);
        outcome_t constant_rest(context_t *context, constant_t constant, uint64_t high, int32_t scale);

        // `numerator` / `denominator` rounded to the format by `mode`, exactly (a polynomial's rational coefficient).
        uint64_t quotient_rounded(format_t format, mode_t mode, uint64_t numerator, uint64_t denominator);

        // The first `count` 64-bit words of 2/pi's binary fraction (its bits after the point, the first word's top bit
        // 2^-1), each bit decided by the reference's ball; false when one is not at the precision tried.
        bool two_over_pi_words(context_t *context, uint32_t count, uint64_t *words);

        // The first `digits` decimal digits after the point of pi, e or ln 2 (`which` 0, 1 or 2), each decided by its
        // ball, written to `out` (`digits` + 1 bytes); false when a digit is undecided at the precision asked.
        bool constant_digits(context_t *context, uint32_t which, uint32_t digits, char *out);
    } // namespace reference
} // namespace pyco_script
