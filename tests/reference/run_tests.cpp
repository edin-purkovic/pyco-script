// reference/run_tests.cpp - pyco-script-reference-tests: the reference (reference/reference.h, plans/005-data 09 Q6,
// R15, R19) held to what is known apart from it: the literature's digits of pi, e and ln 2; a sample of the auditor's
// results (samples.inc), every mode; the exact cases, the same in every mode; pi where the literature rounds it; each
// result's three modes bracketing it within one unit in the last place; the functions' symmetries; and the rest past a
// value (09-3), by the literature's low parts and by half a unit on its side. The auditor's
// whole files are run by tools/reference_check.cpp at each cut (R19).

#include "reference/reference.h"

#include <pyco-script/src/internal.h>
#include "test/test.h"

#include <string.h>

using namespace pyco_script;

namespace
{
    struct sample_t
    {
        const char *function;
        uint64_t x;
        uint64_t y;
        uint64_t expected[3]; // nearest, toward zero, away from zero
    };

#include "samples.inc"

    const reference::mode_t MODES[3] = {reference::mode_t::nearest, reference::mode_t::toward_zero, reference::mode_t::away_from_zero};

    bool _nan(reference::format_t format, uint64_t bits)
    {
        return format == reference::format_t::float32 ? (bits & 0x7FFFFFFFu) > 0x7F800000u : (bits & 0x7FFFFFFFFFFFFFFFu) > 0x7FF0000000000000u;
    }

    uint64_t _sign(reference::format_t format)
    {
        return format == reference::format_t::float32 ? 0x80000000u : 0x8000000000000000u;
    }

    // The result in every mode, each decided.
    void _results(test::context_t *context, reference::context_t *reference_context, reference::function_t function, reference::format_t format,
                  uint64_t x, uint64_t y, uint64_t *results)
    {
        for (uint32_t index = 0; index < 3; index++)
        {
            reference::outcome_t outcome = reference::evaluate(reference_context, function, format, MODES[index], x, y);
            PYCO_SCRIPT_CHECK(context, outcome.decided);
            results[index] = outcome.bits;
        }
    }

    void _samples(test::context_t *context, reference::context_t *reference_context, reference::format_t format, const sample_t *samples,
                  uint32_t count)
    {
        for (uint32_t index = 0; index < count; index++)
        {
            reference::function_t function = reference::function_t::sqrt;
            PYCO_SCRIPT_CHECK(context, reference::function_named(samples[index].function, &function));
            uint64_t results[3] = {};
            _results(context, reference_context, function, format, samples[index].x, samples[index].y, results);
            for (uint32_t mode = 0; mode < 3; mode++)
            {
                bool alike = results[mode] == samples[index].expected[mode] || (_nan(format, results[mode]) && _nan(format, samples[index].expected[mode]));
                if (!alike)
                {
                    char message[160];
                    snprintf(message, sizeof(message), "%s(%llx, %llx) in mode %u: %llx, the auditor's %llx", samples[index].function,
                             static_cast<unsigned long long>(samples[index].x), static_cast<unsigned long long>(samples[index].y), mode,
                             static_cast<unsigned long long>(results[mode]), static_cast<unsigned long long>(samples[index].expected[mode]));
                    test::fail_at(context, __FILE__, __LINE__, message);
                }
            }
        }
    }
} // namespace

// pi, e and ln 2 to 100 places, as the literature gives them (each checked against Python's decimal module when
// written).
static void the_constants_have_the_literatures_digits(test::context_t *context)
{
    static const char *const DIGITS[3] = {
        "1415926535897932384626433832795028841971693993751058209749445923078164062862089986280348253421170679",
        "7182818284590452353602874713526624977572470936999595749669676277240766303535475945713821785251664274",
        "6931471805599453094172321214581765680755001343602552541206800094933936219696947156058633269964186875",
    };
    reference::context_t *reference_context = reference::make_context();
    for (uint32_t which = 0; which < 3; which++)
    {
        char digits[101] = {};
        PYCO_SCRIPT_CHECK(context, reference::constant_digits(reference_context, which, 100, digits));
        PYCO_SCRIPT_CHECK(context, strcmp(digits, DIGITS[which]) == 0);
    }
    reference::free_context(reference_context);
}

static void the_auditors_samples_agree_in_every_mode(test::context_t *context)
{
    reference::context_t *reference_context = reference::make_context();
    _samples(context, reference_context, reference::format_t::float32, FLOAT32_SAMPLES, PYCO_SCRIPT_COUNT_OF(FLOAT32_SAMPLES));
    _samples(context, reference_context, reference::format_t::float64, FLOAT64_SAMPLES, PYCO_SCRIPT_COUNT_OF(FLOAT64_SAMPLES));
    reference::free_context(reference_context);
}

// Each exact result is found before any evaluation and is the same in every mode.
static void exact_results_are_exact_in_every_mode(test::context_t *context)
{
    struct exact_t
    {
        reference::function_t function;
        uint32_t x;
        uint32_t y;
        uint32_t result;
    };
    using f = reference::function_t;
    static const exact_t EXACT[] = {
        {f::sqrt, 0x40800000u, 0, 0x40000000u},      // sqrt(4) = 2
        {f::sqrt, 0x3E800000u, 0, 0x3F000000u},      // sqrt(0.25) = 0.5
        {f::sqrt, 0x41100000u, 0, 0x40400000u},      // sqrt(9) = 3
        {f::exp, 0x00000000u, 0, 0x3F800000u},       // exp(0) = 1
        {f::exp2, 0x41200000u, 0, 0x44800000u},      // exp2(10) = 1024
        {f::exp2, 0xC0400000u, 0, 0x3E000000u},      // exp2(-3) = 0.125
        {f::log, 0x3F800000u, 0, 0x00000000u},       // log(1) = 0
        {f::log2, 0x44800000u, 0, 0x41200000u},      // log2(1024) = 10
        {f::log2, 0x3E000000u, 0, 0xC0400000u},      // log2(0.125) = -3
        {f::log10, 0x447A0000u, 0, 0x40400000u},     // log10(1000) = 3
        {f::log10, 0x501502F9u, 0, 0x41200000u},     // log10(1e10) = 10
        {f::cos, 0x80000000u, 0, 0x3F800000u},       // cos(-0) = 1
        {f::acos, 0x3F800000u, 0, 0x00000000u},      // acos(1) = +0
        {f::pow, 0x40000000u, 0x41200000u, 0x44800000u}, // pow(2, 10) = 1024
        {f::pow, 0x41100000u, 0x3F000000u, 0x40400000u}, // pow(9, 0.5) = 3
        {f::pow, 0x40800000u, 0x3FC00000u, 0x41000000u}, // pow(4, 1.5) = 8
        {f::pow, 0xC0000000u, 0x40400000u, 0xC1000000u}, // pow(-2, 3) = -8
        {f::pow, 0x40400000u, 0x40000000u, 0x41100000u}, // pow(3, 2) = 9
        {f::pow, 0xBF800000u, 0x7F7FFFFFu, 0x3F800000u}, // pow(-1, an even integer) = 1
        {f::pow, 0x7FC00000u, 0x00000000u, 0x3F800000u}, // pow(NaN, 0) = 1
        {f::pow, 0x3F800000u, 0x7FC00000u, 0x3F800000u}, // pow(1, NaN) = 1
    };
    reference::context_t *reference_context = reference::make_context();
    for (const exact_t &exact : EXACT)
    {
        uint64_t results[3] = {};
        _results(context, reference_context, exact.function, reference::format_t::float32, exact.x, exact.y, results);
        for (uint32_t mode = 0; mode < 3; mode++)
        {
            PYCO_SCRIPT_CHECK_EQUAL(context, results[mode], uint64_t{exact.result});
        }
    }
    // float64: log10(1e22) = 22 and sqrt(2^-1074 * 4) = 2^-536.
    uint64_t results[3] = {};
    _results(context, reference_context, f::log10, reference::format_t::float64, 0x4480F0CF064DD592u, 0, results);
    PYCO_SCRIPT_CHECK(context, results[0] == 0x4036000000000000u && results[1] == results[0] && results[2] == results[0]);
    _results(context, reference_context, f::sqrt, reference::format_t::float64, 0x0000000000000004u, 0, results);
    PYCO_SCRIPT_CHECK(context, results[0] == 0x1E70000000000000u && results[1] == results[0] && results[2] == results[0]);
    reference::free_context(reference_context);
}

// pi, rounded: float32's 0x40490FDB and float64's 0x400921FB54442D18 to nearest, by atan2(+0, -0) and acos(-1); pi/4 by
// atan(1).
static void pi_rounds_where_the_literature_puts_it(test::context_t *context)
{
    reference::context_t *reference_context = reference::make_context();
    uint64_t results[3] = {};
    _results(context, reference_context, reference::function_t::atan2, reference::format_t::float32, 0, 0x80000000u, results);
    PYCO_SCRIPT_CHECK(context, results[0] == 0x40490FDBu && results[1] == 0x40490FDAu && results[2] == 0x40490FDBu);
    _results(context, reference_context, reference::function_t::acos, reference::format_t::float32, 0xBF800000u, 0, results);
    PYCO_SCRIPT_CHECK_EQUAL(context, results[0], uint64_t{0x40490FDBu});
    _results(context, reference_context, reference::function_t::atan, reference::format_t::float32, 0x3F800000u, 0, results);
    PYCO_SCRIPT_CHECK_EQUAL(context, results[0], uint64_t{0x3F490FDBu});
    _results(context, reference_context, reference::function_t::atan2, reference::format_t::float64, 0, 0x8000000000000000u, results);
    PYCO_SCRIPT_CHECK(context, results[0] == 0x400921FB54442D18u && results[1] == 0x400921FB54442D18u && results[2] == 0x400921FB54442D19u);
    reference::free_context(reference_context);
}

// Over random inputs of every function in float32: nearest is toward zero's or away from zero's; the two are one unit
// in the last place apart, or alike for an exact result; and the odd functions are odd, the even ones even, bit for
// bit.
static void the_modes_bracket_each_result_and_the_symmetries_hold(test::context_t *context)
{
    test::random_t random = {test::seed(context)};
    reference::context_t *reference_context = reference::make_context();
    uint32_t count = test::iterations(context, 400);
    for (uint32_t index = 0; index < count; index++)
    {
        reference::function_t function = static_cast<reference::function_t>(test::below(&random, reference::FUNCTION_COUNT));
        uint32_t x = static_cast<uint32_t>(test::next(&random));
        uint32_t y = static_cast<uint32_t>(test::next(&random));
        if (test::below(&random, 2) == 0)
        {
            // Half near 1 in magnitude, where most results are finite and inexact.
            x = (x & 0x807FFFFFu) | ((127u - 8u + test::below(&random, 16)) << 23);
            y = (y & 0x807FFFFFu) | ((127u - 8u + test::below(&random, 16)) << 23);
        }
        uint64_t results[3] = {};
        _results(context, reference_context, function, reference::format_t::float32, x, y, results);
        bool nan = _nan(reference::format_t::float32, results[0]);
        PYCO_SCRIPT_CHECK(context, nan == _nan(reference::format_t::float32, results[1]) && nan == _nan(reference::format_t::float32, results[2]));
        if (!nan)
        {
            PYCO_SCRIPT_CHECK(context, results[0] == results[1] || results[0] == results[2]);
            PYCO_SCRIPT_CHECK(context, (results[1] & 0x80000000u) == (results[2] & 0x80000000u));
            uint64_t gap = (results[2] & 0x7FFFFFFFu) - (results[1] & 0x7FFFFFFFu);
            PYCO_SCRIPT_CHECK(context, gap <= 1); // unsigned: away from zero under toward zero wraps past 1
        }
        bool odd = function == reference::function_t::sin || function == reference::function_t::tan || function == reference::function_t::asin ||
                   function == reference::function_t::atan;
        bool even = function == reference::function_t::cos;
        if (odd || even)
        {
            uint64_t mirrored[3] = {};
            _results(context, reference_context, function, reference::format_t::float32, x ^ 0x80000000u, 0, mirrored);
            for (uint32_t mode = 0; mode < 3 && !nan; mode++)
            {
                PYCO_SCRIPT_CHECK_EQUAL(context, mirrored[mode], odd ? (results[mode] ^ _sign(reference::format_t::float32)) : results[mode]);
            }
        }
    }
    reference::free_context(reference_context);
}

namespace
{
    double _double(uint64_t bits)
    {
        double value = 0.0;
        memcpy(&value, &bits, sizeof(value));
        return value;
    }

    uint64_t _bits(double value)
    {
        uint64_t bits = 0;
        memcpy(&bits, &value, sizeof(bits));
        return bits;
    }

    // 2^exponent, exactly, for an exponent in float64's range.
    double _power_of_two(int64_t exponent)
    {
        double value = 1.0;
        for (int64_t step = 0; step < (exponent < 0 ? -exponent : exponent); step++)
        {
            value = exponent < 0 ? value * 0.5 : value * 2.0;
        }
        return value;
    }
} // namespace

// The rest (09-3: evaluate_rest, constant_rest) where the literature gives it: the low parts of pi, pi/2 and ln 2 past
// their nearest float64; ln 2/128's nearest and rest, each 2^-7 of ln 2's; and an exact result's rest, zero.
static void the_rests_have_the_literatures_low_parts(test::context_t *context)
{
    reference::context_t *reference_context = reference::make_context();
    reference::outcome_t rest = reference::constant_rest(reference_context, reference::constant_t::pi, 0x400921FB54442D18u, 0);
    PYCO_SCRIPT_CHECK(context, rest.decided && rest.bits == 0x3CA1A62633145C07u);
    rest = reference::constant_rest(reference_context, reference::constant_t::half_pi, 0x3FF921FB54442D18u, 0);
    PYCO_SCRIPT_CHECK(context, rest.decided && rest.bits == 0x3C91A62633145C07u);
    rest = reference::constant_rest(reference_context, reference::constant_t::ln2, 0x3FE62E42FEFA39EFu, 0);
    PYCO_SCRIPT_CHECK(context, rest.decided && rest.bits == 0x3C7ABC9E3B39803Fu);
    reference::outcome_t nearest =
        reference::constant_rounded(reference_context, reference::constant_t::ln2_over_128, reference::format_t::float64, reference::mode_t::nearest);
    PYCO_SCRIPT_CHECK(context, nearest.decided && _double(nearest.bits) == _double(0x3FE62E42FEFA39EFu) / 128.0);
    rest = reference::constant_rest(reference_context, reference::constant_t::ln2_over_128, nearest.bits, 0);
    PYCO_SCRIPT_CHECK(context, rest.decided && _double(rest.bits) == _double(0x3C7ABC9E3B39803Fu) / 128.0);
    nearest = reference::constant_rounded(reference_context, reference::constant_t::inverse_ln2_over_128, reference::format_t::float64,
                                          reference::mode_t::nearest);
    rest = reference::constant_rounded(reference_context, reference::constant_t::inverse_ln2, reference::format_t::float64, reference::mode_t::nearest);
    PYCO_SCRIPT_CHECK(context, nearest.decided && rest.decided && _double(nearest.bits) == _double(rest.bits) * 128.0);
    rest = reference::evaluate_rest(reference_context, reference::function_t::exp2, _bits(10.0), 0, _bits(1024.0), 0);
    PYCO_SCRIPT_CHECK(context, rest.decided && _double(rest.bits) == 0.0);
    rest = reference::evaluate_rest(reference_context, reference::function_t::sqrt, _bits(4.0), 0, _bits(2.0), 0);
    PYCO_SCRIPT_CHECK(context, rest.decided && _double(rest.bits) == 0.0);
    rest = reference::evaluate_rest(reference_context, reference::function_t::log2, _bits(8.0), 0, _bits(3.0), 0);
    PYCO_SCRIPT_CHECK(context, rest.decided && _double(rest.bits) == 0.0);
    reference::free_context(reference_context);
}

// Over random float64 inputs of every function but sqrt, near 1 in magnitude: the rest past the nearest is within half
// its unit; its sign names the side (the nearest is toward zero's exactly when the rest has the result's sign); and at
// scale 64 it is the same rest times 2^64, exactly.
static void each_rest_is_within_half_a_unit_on_its_side(test::context_t *context)
{
    static const reference::function_t FUNCTIONS[] = {
        reference::function_t::sin,  reference::function_t::cos,  reference::function_t::tan,   reference::function_t::asin, reference::function_t::acos,
        reference::function_t::atan, reference::function_t::exp,  reference::function_t::exp2,  reference::function_t::log,  reference::function_t::log2,
        reference::function_t::log10, reference::function_t::atan2, reference::function_t::pow,
    };
    test::random_t random = {test::seed(context)};
    reference::context_t *reference_context = reference::make_context();
    uint32_t count = test::iterations(context, 600);
    uint32_t judged = 0;
    for (uint32_t index = 0; index < count; index++)
    {
        reference::function_t function = FUNCTIONS[test::below(&random, PYCO_SCRIPT_COUNT_OF(FUNCTIONS))];
        uint64_t x = (test::next(&random) & 0x800FFFFFFFFFFFFFu) | ((uint64_t{1023 - 6} + test::below(&random, 12)) << 52);
        uint64_t y = (test::next(&random) & 0x800FFFFFFFFFFFFFu) | ((uint64_t{1023 - 6} + test::below(&random, 12)) << 52);
        if (function == reference::function_t::pow)
        {
            x &= 0x7FFFFFFFFFFFFFFFu;
        }
        uint64_t results[3] = {};
        _results(context, reference_context, function, reference::format_t::float64, x, y, results);
        double value = _double(results[0]);
        if (value != value || value == 0.0 || value - value != 0.0 || results[1] == results[2])
        {
            continue; // NaN, zero, infinite or exact: no side to judge
        }
        judged++;
        reference::outcome_t rest = reference::evaluate_rest(reference_context, function, x, y, results[0], 0);
        int64_t field = static_cast<int64_t>((results[0] >> 52) & 0x7FF);
        double half_unit = _power_of_two((field == 0 ? 1 : field) - 1076);
        double magnitude = _double(rest.bits) < 0 ? -_double(rest.bits) : _double(rest.bits);
        PYCO_SCRIPT_CHECK(context, rest.decided && magnitude <= half_unit);
        PYCO_SCRIPT_CHECK(context, (results[0] == results[1]) == ((rest.bits >> 63) == (results[0] >> 63)));
        reference::outcome_t scaled = reference::evaluate_rest(reference_context, function, x, y, results[0], 64);
        PYCO_SCRIPT_CHECK(context, scaled.decided && _double(scaled.bits) == _double(rest.bits) * 18446744073709551616.0);
    }
    PYCO_SCRIPT_CHECK(context, judged > count / 2);
    reference::free_context(reference_context);
}

static const test::case_t CASES[] = {
    {"the_constants_have_the_literatures_digits", the_constants_have_the_literatures_digits},
    {"the_auditors_samples_agree_in_every_mode", the_auditors_samples_agree_in_every_mode},
    {"exact_results_are_exact_in_every_mode", exact_results_are_exact_in_every_mode},
    {"pi_rounds_where_the_literature_puts_it", pi_rounds_where_the_literature_puts_it},
    {"the_modes_bracket_each_result_and_the_symmetries_hold", the_modes_bracket_each_result_and_the_symmetries_hold},
    {"the_rests_have_the_literatures_low_parts", the_rests_have_the_literatures_low_parts},
    {"each_rest_is_within_half_a_unit_on_its_side", each_rest_is_within_half_a_unit_on_its_side},
};

int main(int argument_count, char **arguments)
{
    return test::run(CASES, PYCO_SCRIPT_COUNT_OF(CASES), argument_count, arguments);
}
