// core/math_float32.cpp - 21's transcendentals on float32 (plans/005-data 09 R2, R3): the eleven of one argument
// correctly rounded, atan2 and pow under one unit in the last place, each the same bits on every target.
// - **Correctly rounded (R3):** each evaluates f(x) in float64 as y, with |y - f(x)| <= 2^-48 |f(x)| by the bound
//   its comment gives (Taylor's remainder on the reduced interval, each coefficient rounded once, Horner's rounding
//   errors); then rounding y to float32 is decided when y - |y| 2^-47 and y + |y| 2^-47, each rounded to float64 and
//   then to float32, give the same bits, since then every value within 2^-48 |y| of y rounds alike. An input the test
//   leaves undecided takes its row of the function's table, the reference's result, reached through
//   `math_float32_table` alone (core/math_exceptions.cpp, 09 R21), so filling a table leaves this object the same code.
//   The exhaustive run (tools/exhaustive.cpp) checks every one of the 2^32 inputs' decided results against the
//   reference, and its rows run holds each table to exactly the undecided inputs.
// - **atan2 and pow (R2):** the same float64 machinery, rounded to float32 once; their bound under one unit in the last
//   place is the half unit of that rounding plus a float64 error far under the other half.
// - **What makes the bits the same everywhere:** IEEE operations alone, in a fixed order, round to nearest, no fused
//   operation (-ffp-contract=off), no long double; integer arithmetic for the large arguments' reduction (Payne and
//   Hanek's, by 2/pi's bits). The tables are the reference's (math_tables.inc, tools/math_tables.cpp).

#include <pyco-script/src/internal.h>

namespace pyco_script
{
    namespace core
    {
        namespace
        {
#include "math_tables.inc"

            double _d(uint64_t bits)
            {
                return float64_of(bits);
            }

            uint32_t _bits32(float32_t value)
            {
                return static_cast<uint32_t>(to_bits(value));
            }

            // 2^m as a float64, m within float64's normal range.
            double _power_of_two(int64_t m)
            {
                return float64_of(static_cast<uint64_t>(m + 1023) << 52);
            }

            // y scaled by 2^m, m in [-1100, 1100]: two steps, so neither factor leaves the normal range.
            double _scaled(double y, int64_t m)
            {
                int64_t first = m / 2;
                return y * _power_of_two(first) * _power_of_two(m - first);
            }

            // The rounding-decided test (R3), and the function's table for an input it leaves undecided (binary search
            // in input order); `decided` says which.
            float32_t _rounded(double y, uint32_t input, math_function_t function, bool *decided)
            {
                double margin = y * _power_of_two(-47);
                float32_t low = static_cast<float32_t>(y - margin);
                float32_t high = static_cast<float32_t>(y + margin);
                *decided = _bits32(low) == _bits32(high);
                if (*decided)
                {
                    return low;
                }
                uint32_t count = 0;
                const math_exception_t *table = math_float32_table(function, &count);
                uint32_t first = 0;
                uint32_t last = count;
                while (first < last)
                {
                    uint32_t middle = first + (last - first) / 2;
                    if (table[middle].input < input)
                    {
                        first = middle + 1;
                    }
                    else
                    {
                        last = middle;
                    }
                }
                if (first < count && table[first].input == input)
                {
                    return float32_of(table[first].result);
                }
                return static_cast<float32_t>(y); // no row: the rows run refuses the table
            }

            // ---- exp's core: e^s 2^(k/64), |s| <= 0.0055 -------------------------------------------------------
            // The polynomial 1 + s + s^2/2 + ... + s^5/120: its remainder under 1.006 |s|^6 / 720 < 2^-54.6 relative;
            // the table's rounding 2^-53, the coefficients' and Horner's under 2^-51.5, the product's 2^-53.
            double _exp_reduced(int64_t k, double s)
            {
                double h = _d(MATH_EXP_COEFFICIENTS[3]);
                h = _d(MATH_EXP_COEFFICIENTS[2]) + s * h;
                h = _d(MATH_EXP_COEFFICIENTS[1]) + s * h;
                h = _d(MATH_EXP_COEFFICIENTS[0]) + s * h;
                h = 1.0 + s * h;
                h = 1.0 + s * h;
                int64_t j = k & 63;
                int64_t m = (k - j) / 64;
                return _scaled(_d(MATH_EXP2_TABLE[j]) * h, m);
            }

            int64_t _nearest_integer(double t)
            {
                return static_cast<int64_t>(math_round(t));
            }

            // ---- the logarithms' core: log of a positive finite float32's value, as e ln 2 + log(m) parts --------
            // m in [3/4, 3/2) with x = m 2^e; c = j/256 nearest m; z = (m - c) / c, |z| <= 1/384 (m - c exact,
            // Sterbenz); log(m) = log(c) + log1p(z), log1p's polynomial to z^6: remainder under |z|^7 / 7 / (1 - |z|),
            // under 2^-54 relative to log1p(z). A result near zero only for x near 1, where c is 1 and log(c) 0.
            void _log_parts(float32_t x, int64_t *e, double *log_m)
            {
                double value = static_cast<double>(x);
                uint64_t bits = to_bits(value);
                int64_t exponent = static_cast<int64_t>((bits >> 52) & 0x7FF) - 1023;
                double m = float64_of((bits & 0x000FFFFFFFFFFFFFull) | 0x3FF0000000000000ull);
                if (m >= 1.5)
                {
                    m *= 0.5;
                    exponent++;
                }
                int64_t j = _nearest_integer(m * 256.0);
                double c = static_cast<double>(j) * (1.0 / 256.0);
                double z = (m - c) / c;
                double h = _d(MATH_LOG1P_COEFFICIENTS[4]);
                h = _d(MATH_LOG1P_COEFFICIENTS[3]) - z * h;
                h = _d(MATH_LOG1P_COEFFICIENTS[2]) - z * h;
                h = _d(MATH_LOG1P_COEFFICIENTS[1]) - z * h;
                h = _d(MATH_LOG1P_COEFFICIENTS[0]) - z * h;
                double log1p = z - (z * z) * h;
                *e = exponent;
                *log_m = _d(MATH_LOG_TABLE[j - 192]) + log1p;
            }

            // ---- atan's core on a nonnegative float64 t ------------------------------------------------------------
            // t > 1: pi/2 - atan(1/t). Then c = k/16 nearest t, u = (t - c) / (1 + t c), |u| <= 1/32; atan(u) to u^9:
            // remainder under |u|^11 / 11, 2^-53.5 relative; atan(c) from the table.
            double _atan(double t)
            {
                bool inverted = t > 1.0;
                if (inverted)
                {
                    t = 1.0 / t;
                }
                int64_t k = _nearest_integer(t * 16.0);
                double c = static_cast<double>(k) * (1.0 / 16.0);
                double u = (t - c) / (1.0 + t * c);
                double square = u * u;
                double h = _d(MATH_ATAN_COEFFICIENTS[3]);
                h = _d(MATH_ATAN_COEFFICIENTS[2]) - square * h;
                h = _d(MATH_ATAN_COEFFICIENTS[1]) - square * h;
                h = _d(MATH_ATAN_COEFFICIENTS[0]) - square * h;
                double result = _d(MATH_ATAN_TABLE[k]) + (u - (u * square) * h);
                return inverted ? _d(MATH_HALF_PI) - result : result;
            }

            // ---- sin and cos on the reduced r, |r| <= pi/4 ---------------------------------------------------------
            // sin to r^15: remainder under r^16 / 17! < 2^-54 relative; cos to r^16: under r^18 / 18! < 2^-58.
            double _sin_reduced(double r)
            {
                double square = r * r;
                double h = _d(MATH_SIN_COEFFICIENTS[6]);
                for (int32_t index = 5; index >= 0; index--)
                {
                    h = _d(MATH_SIN_COEFFICIENTS[index]) - square * h;
                }
                return r - (r * square) * h;
            }

            double _cos_reduced(double r)
            {
                double square = r * r;
                double h = _d(MATH_COS_COEFFICIENTS[7]);
                for (int32_t index = 6; index >= 0; index--)
                {
                    h = _d(MATH_COS_COEFFICIENTS[index]) - square * h;
                }
                return 1.0 - square * h;
            }

            // The 64 bits of a `count`-word number (its first word the highest) that start `start` bits below its top;
            // zeros past its end.
            uint64_t _window(const uint64_t *words, uint32_t count, uint64_t start)
            {
                uint64_t word = start / 64;
                uint64_t offset = start % 64;
                uint64_t high = word < count ? words[word] : 0;
                uint64_t low = word + 1 < count ? words[word + 1] : 0;
                return offset == 0 ? high : (high << offset) | (low >> (64 - offset));
            }

            // |x| reduced by pi/2 for a finite |x| > pi/4 (Payne and Hanek): x = n 2^E, n 24 bits; x 2/pi mod 4 is n
            // times 2/pi's bits from 2^-(E - 1) on (the earlier ones give multiples of 4), a 192-bit window W:
            // n W 2^-F, F = i0 + 191 - E fraction bits. Its integer part mod 4 is the quadrant; its fraction,
            // rounded to the nearest integer (the quadrant then one more), gives r = fraction pi/2 from its top 128
            // bits. The window's truncation is under 2^-165 absolute; r's relative error under 2^-51.4. The products
            // are 64-bit words through multiply_128 (D8: no __int128 where MSVC or -Wpedantic would refuse it, AQ316).
            double _reduce(float32_t magnitude, uint32_t *quadrant)
            {
                uint32_t bits = _bits32(magnitude);
                uint64_t n = (bits & 0x007FFFFFu) | 0x00800000u;
                int64_t e = static_cast<int64_t>(bits >> 23) - 127 - 23;
                int64_t i0 = e - 1 > 1 ? e - 1 : 1;
                // W: 2/pi's bits i0 to i0 + 191 (bit i is 2^-i, the table's top bit bit 1).
                uint64_t window[3];
                for (uint32_t word = 0; word < 3; word++)
                {
                    window[word] = _window(MATH_TWO_OVER_PI, 6, static_cast<uint64_t>(i0 - 1 + 64 * word));
                }
                // n W, 256 bits, product[0] the highest word; n < 2^24 keeps every high half under 2^24, so no carry
                // past a word.
                uint128_t low_product = multiply_128(window[2], n);
                uint128_t middle_product = multiply_128(window[1], n);
                uint128_t high_product = multiply_128(window[0], n);
                uint64_t product[4];
                product[3] = low_product.low;
                product[2] = low_product.high + middle_product.low;
                uint64_t carry = product[2] < low_product.high ? 1 : 0;
                uint64_t middle_high = middle_product.high + carry;
                product[1] = middle_high + high_product.low;
                carry = product[1] < middle_high ? 1 : 0;
                product[0] = high_product.high + carry;
                // F = i0 + 191 - e fraction bits; the integer part's bits are the top 256 - F (40 to 66).
                uint64_t integer_bits = static_cast<uint64_t>(256 - (i0 + 191 - e));
                uint32_t q = static_cast<uint32_t>(_window(product, 4, integer_bits - 2) >> 62) & 3;
                uint64_t high = _window(product, 4, integer_bits);
                uint64_t low = _window(product, 4, integer_bits + 64);
                bool negative = (high >> 63) != 0;
                if (negative)
                {
                    q = (q + 1) & 3;
                    low = ~low + 1; // 1 - the fraction, in the same 128 bits
                    high = ~high + (low == 0 ? 1 : 0);
                }
                *quadrant = q;
                if (high == 0 && low == 0)
                {
                    return 0.0;
                }
                uint32_t leading = high != 0 ? leading_zeros(high) : 64 + leading_zeros(low);
                uint64_t top = leading >= 64 ? low << (leading - 64) : (leading == 0 ? high : (high << leading) | (low >> (64 - leading)));
                double value = static_cast<double>(top); // 64 bits rounded to 53
                double r = _scaled(value, -64 - static_cast<int64_t>(leading)) * _d(MATH_HALF_PI);
                return negative ? -r : r;
            }

            uint32_t _sign(float32_t x)
            {
                return _bits32(x) & 0x80000000u;
            }

            float32_t _with_sign(float32_t value, uint32_t sign)
            {
                return float32_of(_bits32(value) | sign);
            }

            bool _nan(float32_t x)
            {
                return (_bits32(x) & 0x7FFFFFFFu) > 0x7F800000u;
            }

            bool _infinite(float32_t x)
            {
                return (_bits32(x) & 0x7FFFFFFFu) == 0x7F800000u;
            }

            const float32_t NAN32 = float32_of(0x7FC00000u);
            const float32_t INFINITY32 = float32_of(0x7F800000u);

            // sin, cos or tan of a finite x.
            double _trigonometric(math_function_t function, float32_t x)
            {
                float32_t magnitude = float32_of(_bits32(x) & 0x7FFFFFFFu);
                uint32_t quadrant = 0;
                double r = static_cast<double>(magnitude) <= 0.78539816339744828 ? static_cast<double>(magnitude) : _reduce(magnitude, &quadrant);
                double result = 0.0;
                if (function == math_function_t::tan)
                {
                    result = (quadrant % 2) == 0 ? _sin_reduced(r) / _cos_reduced(r) : -_cos_reduced(r) / _sin_reduced(r);
                    return _sign(x) != 0 ? -result : result;
                }
                bool sine = function == math_function_t::sin ? (quadrant % 2) == 0 : (quadrant % 2) == 1;
                bool negated = function == math_function_t::sin ? quadrant >= 2 : (quadrant == 1 || quadrant == 2);
                result = sine ? _sin_reduced(r) : _cos_reduced(r);
                result = negated ? -result : result;
                if (function == math_function_t::sin && _sign(x) != 0)
                {
                    result = -result;
                }
                return result;
            }
        } // namespace

        float32_t math_float32(math_function_t function, float32_t x, bool *decided)
        {
            *decided = true;
            uint32_t bits = _bits32(x);
            if (_nan(x))
            {
                return NAN32;
            }
            double y = 0.0;
            switch (function)
            {
            case math_function_t::sin:
            case math_function_t::cos:
            case math_function_t::tan:
                if (_infinite(x))
                {
                    return NAN32;
                }
                if ((bits & 0x7FFFFFFFu) == 0)
                {
                    return function == math_function_t::cos ? 1.0f : x;
                }
                y = _trigonometric(function, x);
                break;
            case math_function_t::asin:
            case math_function_t::acos:
            {
                double value = static_cast<double>(x);
                if (value > 1.0 || value < -1.0 || _infinite(x))
                {
                    return NAN32;
                }
                if (function == math_function_t::asin)
                {
                    if ((bits & 0x7FFFFFFFu) == 0)
                    {
                        return x;
                    }
                    // atan(|x| / sqrt(1 - x^2)): 1 - x^2 exact for |x| >= 1/2, rounded once below.
                    double magnitude = value < 0 ? -value : value;
                    y = magnitude == 1.0 ? _d(MATH_HALF_PI) : _atan(magnitude / math_sqrt(1.0 - magnitude * magnitude));
                    y = value < 0 ? -y : y;
                }
                else
                {
                    if (value == 1.0)
                    {
                        return 0.0f;
                    }
                    // 2 atan(sqrt((1 - x) / (1 + x))); at -1, pi.
                    y = value == -1.0 ? _d(MATH_PI) : 2.0 * _atan(math_sqrt((1.0 - value) / (1.0 + value)));
                }
                break;
            }
            case math_function_t::atan:
                if ((bits & 0x7FFFFFFFu) == 0)
                {
                    return x;
                }
                y = _infinite(x) ? _d(MATH_HALF_PI) : _atan(static_cast<double>(float32_of(bits & 0x7FFFFFFFu)));
                y = _sign(x) != 0 ? -y : y;
                break;
            case math_function_t::exp:
            case math_function_t::exp2:
            {
                if (_infinite(x))
                {
                    return _sign(x) != 0 ? 0.0f : INFINITY32;
                }
                double value = static_cast<double>(x);
                bool exp = function == math_function_t::exp;
                // Past these every result overflows or rounds to zero: e^89 and 2^128 are past float32's largest by
                // more than its half unit; e^-104 and 2^-151 are under half the least subnormal.
                double overflow = exp ? 89.0 : 128.0;
                double underflow = exp ? -104.0 : -151.0;
                if (value >= overflow)
                {
                    return INFINITY32;
                }
                if (value < underflow)
                {
                    return 0.0f;
                }
                int64_t k = 0;
                double s = 0.0;
                if (exp)
                {
                    // k = round(64 x / ln 2), |k| < 2^14; s = (x - k ln2/64's high part) - k its low part, the first
                    // product exact (37 bits by 14) and its difference exact (Sterbenz).
                    k = _nearest_integer(value * (64.0 * _d(MATH_INVERSE_LN2)));
                    double kd = static_cast<double>(k);
                    s = (value - kd * _d(MATH_LN2_64_HIGH)) - kd * _d(MATH_LN2_64_LOW);
                }
                else
                {
                    // k = round(64 x), x - k/64 exact; s = (x - k/64) ln 2.
                    k = _nearest_integer(value * 64.0);
                    s = (value - static_cast<double>(k) * (1.0 / 64.0)) * _d(MATH_LN2);
                }
                y = _exp_reduced(k, s);
                break;
            }
            case math_function_t::log:
            case math_function_t::log2:
            case math_function_t::log10:
            {
                if ((bits & 0x7FFFFFFFu) == 0)
                {
                    return float32_of(0xFF800000u);
                }
                if (_sign(x) != 0)
                {
                    return NAN32;
                }
                if (_infinite(x))
                {
                    return INFINITY32;
                }
                if (bits == 0x3F800000u)
                {
                    return 0.0f;
                }
                int64_t e = 0;
                double log_m = 0.0;
                _log_parts(x, &e, &log_m);
                double ed = static_cast<double>(e);
                if (function == math_function_t::log)
                {
                    y = ed * _d(MATH_LN2) + log_m;
                }
                else if (function == math_function_t::log2)
                {
                    y = ed + log_m * _d(MATH_INVERSE_LN2);
                }
                else
                {
                    y = (ed * _d(MATH_LN2) + log_m) * _d(MATH_INVERSE_LN10);
                }
                break;
            }
            default:
                return NAN32;
            }
            return _rounded(y, bits, function, decided);
        }

        float32_t math_atan2_float32(float32_t y, float32_t x)
        {
            if (_nan(x) || _nan(y))
            {
                return NAN32;
            }
            uint32_t sign = _sign(y);
            bool y_zero = (_bits32(y) & 0x7FFFFFFFu) == 0;
            bool x_zero = (_bits32(x) & 0x7FFFFFFFu) == 0;
            bool x_negative = _sign(x) != 0;
            double pi = _d(MATH_PI);
            double result = 0.0;
            if (y_zero)
            {
                result = x_negative ? pi : 0.0;
            }
            else if (x_zero)
            {
                result = _d(MATH_HALF_PI);
            }
            else if (_infinite(y))
            {
                result = _infinite(x) ? (x_negative ? 3.0 * pi * 0.25 : pi * 0.25) : _d(MATH_HALF_PI);
            }
            else if (_infinite(x))
            {
                result = x_negative ? pi : 0.0;
            }
            else
            {
                double ratio = static_cast<double>(float32_of(_bits32(y) & 0x7FFFFFFFu)) / static_cast<double>(float32_of(_bits32(x) & 0x7FFFFFFFu));
                result = _atan(ratio);
                result = x_negative ? pi - result : result;
            }
            return _with_sign(static_cast<float32_t>(result), sign);
        }

        float32_t math_pow_float32(float32_t x, float32_t y)
        {
            uint32_t x_bits = _bits32(x);
            uint32_t y_bits = _bits32(y);
            // Annex F (C11 F.10.4.4), as IEEE 754-2019 9.2.1's pow.
            if ((y_bits & 0x7FFFFFFFu) == 0 || x_bits == 0x3F800000u)
            {
                return 1.0f;
            }
            if (_nan(x) || _nan(y))
            {
                return NAN32;
            }
            double yd = static_cast<double>(y);
            bool y_infinite = _infinite(y);
            bool y_integer = !y_infinite && math_trunc(yd) == yd;
            bool y_odd = y_integer && yd > -16777216.0 && yd < 16777216.0 && (static_cast<int64_t>(yd) & 1) != 0;
            bool x_negative = _sign(x) != 0;
            float32_t magnitude = float32_of(x_bits & 0x7FFFFFFFu);
            uint32_t sign = x_negative && y_odd ? 0x80000000u : 0;
            if ((x_bits & 0x7FFFFFFFu) == 0)
            {
                return _with_sign(yd < 0 ? INFINITY32 : 0.0f, sign);
            }
            if (y_infinite)
            {
                if (x_bits == 0xBF800000u)
                {
                    return 1.0f;
                }
                bool below_one = static_cast<double>(magnitude) < 1.0;
                return below_one == (yd < 0) ? INFINITY32 : 0.0f;
            }
            if (_infinite(x))
            {
                return _with_sign(yd < 0 ? 0.0f : INFINITY32, sign);
            }
            if (x_negative && !y_integer)
            {
                return NAN32;
            }
            // 2^(y log2 |x|): log2 |x| = e + log(m) / ln 2, relative error under 2^-50; its product with y, and exp2's
            // own error, leave a float64 result within 2^-41 relative, so one rounding stays under one unit.
            int64_t e = 0;
            double log_m = 0.0;
            _log_parts(magnitude, &e, &log_m);
            double power = yd * (static_cast<double>(e) + log_m * _d(MATH_INVERSE_LN2));
            if (power >= 128.0)
            {
                return _with_sign(INFINITY32, sign);
            }
            if (power < -151.0)
            {
                return _with_sign(0.0f, sign);
            }
            int64_t k = _nearest_integer(power * 64.0);
            double s = (power - static_cast<double>(k) * (1.0 / 64.0)) * _d(MATH_LN2);
            return _with_sign(static_cast<float32_t>(_exp_reduced(k, s)), sign);
        }
    } // namespace core
} // namespace pyco_script
