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
//   place is the half unit of that rounding plus a float64 error far under the other half. So a float64 operation of
//   theirs made another would change some results: pow's logarithm and exponential are its own, apart from log's and
//   exp's (plans/008-speed 06 W11).
// - **The bounds** are worked out in units of u = 2^-53, a rounded operation's relative error, each operation counted;
//   an operation without its error is exact, for the reason beside it.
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

            // The row of an input that the rounding-decided test leaves undecided (binary search in input order).
            PYCO_SCRIPT_NOINLINE float32_t _from_row(double y, uint32_t input, math_function_t function)
            {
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

            // y rounded, by the rounding-decided test (R3): where both ends round to one float32, y between them rounds
            // to it too, so the result waits for y and not for the test. `decided` says what the test said.
            PYCO_SCRIPT_INLINE float32_t _rounded(double y, uint32_t input, math_function_t function, bool *decided)
            {
                const double margin = y * _power_of_two(-47);
                *decided = static_cast<float32_t>(y - margin) == static_cast<float32_t>(y + margin);
                return *decided ? static_cast<float32_t>(y) : _from_row(y, input, function);
            }

            // ---- pow's exponential: e^s 2^(k/64), |s| <= 0.0055 --------------------------------------------------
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

            // ---- pow's logarithm: log of a positive finite float32's value, as e ln 2 + log(m) parts -------------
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

            // ---- sin, cos and tan --------------------------------------------------------------------------------
            // sin or cos of r, |r| <= pi/4 (1 + 2^-31), as first (1 - r^2 h), first r or 1, h = c0 - r^2 c1 + ... -
            // r^14 c7 in pairs, by the row of coefficients that the quadrant chooses, so no branch waits for it. sin to
            // r^15, its remainder under r^16 / 17! < 2^-54 relative; cos to r^16, under r^18 / 18! < 2^-58. Rounded:
            // r^2 1 u; in h, which its first term makes all but 5.2% of, that coefficient (cos's 1/2 is exact), its
            // difference and the two sums after it 1 u each and r^2 c1 3 u of its 5.2%, the rest under 0.01 u: under
            // 4.2 u for sin and 3.4 u for cos; first r^2 h so 7.2 u and 5.4 u, of a term that is at most 0.111 of sin
            // and 0.415 of cos; and the last difference 1 u: under 1.9 u for sin and 3.3 u for cos. r's own error adds
            // itself to sin's and 0.79 of itself to cos's; tan's is the two's and 1 u: under 8.4 u, and by the long
            // reduction under 12 u.
            PYCO_SCRIPT_INLINE double _sine_or_cosine(double r, bool sine)
            {
                const uint64_t *c = MATH_TURN_COEFFICIENTS[sine ? 1 : 0];
                const double second = r * r;
                const double fourth = second * second;
                const double low = (_d(c[0]) - second * _d(c[1])) + fourth * (_d(c[2]) - second * _d(c[3]));
                const double high = (_d(c[4]) - second * _d(c[5])) + fourth * (_d(c[6]) - second * _d(c[7]));
                const double h = low + (fourth * fourth) * high;
                const double first = sine ? r : 1.0;
                return first - (first * second) * h;
            }

            // sin, cos or tan of x, whose bits are `input`, by |x|'s r and quadrant; the sign, a zero's too, comes
            // last.
            template <math_function_t F>
            PYCO_SCRIPT_INLINE float32_t _of_quadrant(double r, uint32_t quadrant, uint32_t input, bool *decided)
            {
                double y = 0.0;
                uint32_t negated = 0; // its lowest bit
                if constexpr (F == math_function_t::tan)
                {
                    const double sine = _sine_or_cosine(r, true);
                    const double cosine = _sine_or_cosine(r, false);
                    y = (quadrant & 1) == 0 ? sine / cosine : -cosine / sine;
                    negated = input >> 31;
                }
                else if constexpr (F == math_function_t::sin)
                {
                    y = _sine_or_cosine(r, (quadrant & 1) == 0);
                    negated = (input >> 31) ^ (quadrant >> 1);
                }
                else
                {
                    y = _sine_or_cosine(r, (quadrant & 1) != 0);
                    negated = (quadrant >> 1) ^ quadrant;
                }
                return _rounded((negated & 1) != 0 ? -y : y, input, F, decided);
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

            // |x| reduced by pi/2 for a finite |x| > _NEAR_MOST (Payne and Hanek): x = n 2^E, n 24 bits; x 2/pi mod 4
            // is n times 2/pi's bits from 2^-(E - 1) on (the earlier ones give multiples of 4), a 192-bit window W:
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

            // The largest |x| that the short reduction takes, by its bits: 2^20 pi/2, cut.
            constexpr uint32_t _NEAR_MOST = 0x49C90FDAu;

            // Past it: an infinity's and a NaN's NaN, and every other's by the long reduction.
            template <math_function_t F>
            PYCO_SCRIPT_NOINLINE float32_t _turned_far(uint32_t input, bool *decided)
            {
                const uint32_t magnitude = input & 0x7FFFFFFFu;
                if (magnitude >= 0x7F800000u)
                {
                    *decided = true;
                    return NAN32;
                }
                uint32_t quadrant = 0;
                const double r = _reduce(float32_of(magnitude), &quadrant);
                return _of_quadrant<F>(r, quadrant, input, decided);
            }

            // |x| reduced by pi/2 for |x| <= _NEAR_MOST: k = round(|x| 2/pi), at most 2^20, and pi/2 as P1 + P2 + P3,
            // of 27 bits, of 26 and the rest, under 2^-107 from it. k P1 and k P2 are exact, of 48 bits at most. |x| -
            // k P1 is a multiple of 2^-26 under 1, and that less k P2 one of 2^-52 under 1, so both are exact. k P3,
            // under 2^-33, is rounded once, 2^-86, what the parts leave out is under 2^-87, and the last difference is
            // rounded once: r's error is under 1 u and 2^-85.4 absolute. The least |r| that a float32 here has is
            // 2^-27.83, x = 252.898209 at k = 161 (each k's two nearest float32s, exactly), so it is under 1.1 u. |x|
            // under pi/4 has a k of 0 and is r itself.
            template <math_function_t F>
            PYCO_SCRIPT_INLINE float32_t _turned(uint32_t input, bool *decided)
            {
                const uint32_t magnitude = input & 0x7FFFFFFFu;
                if (magnitude > _NEAR_MOST) [[unlikely]]
                {
                    return _turned_far<F>(input, decided);
                }
                const double wide = static_cast<double>(float32_of(magnitude));
                const double k = math_round(wide * _d(MATH_TWO_OVER_PI_CUT));
                const double r = ((wide - k * _d(MATH_HALF_PI_PARTS[0])) - k * _d(MATH_HALF_PI_PARTS[1])) - k * _d(MATH_HALF_PI_PARTS[2]);
                return _of_quadrant<F>(r, static_cast<uint32_t>(static_cast<int64_t>(k)), input, decided);
            }

            // ---- exp and exp2 ------------------------------------------------------------------------------------
            // 2^(k/64) e^s, |s| <= 0.00542: e^s - 1 = s + s^2 (1/2 + s/6 + s^2 (1/24 + s/120)), its remainder under
            // 1.006 |s|^6 / 720 < 2^-54.6. s's own error is under 0.012 u absolute (exp: k ln2/64's high part and its
            // difference from x exact, the low part's product under 2^-31 rounded and the last difference; exp2: x -
            // k/64 exact, ln 2 and its product rounded). The sum past 1, under 0.00545, is rounded once and s^2's term
            // adds under 0.001 u: 0.019 u; its product with the table's value 0.006 u; the table's value 1 u, 2^m
            // exact, and the last sum 1 u: under 2.1 u.
            template <math_function_t F>
            PYCO_SCRIPT_INLINE float32_t _raised(float32_t x, uint32_t input, bool *decided)
            {
                // Past these every result overflows or rounds to zero: e^89 and 2^128 are past float32's largest by
                // more than its half unit; e^-104 and 2^-151 are under half the least subnormal.
                constexpr float32_t OVERFLOWS = F == math_function_t::exp ? 89.0f : 128.0f;
                constexpr float32_t UNDERFLOWS = F == math_function_t::exp ? -104.0f : -151.0f;
                if (!(x < OVERFLOWS && x >= UNDERFLOWS)) [[unlikely]]
                {
                    *decided = true;
                    return x != x ? NAN32 : x < 0.0f ? 0.0f : INFINITY32;
                }
                const double value = static_cast<double>(x);
                double k = 0.0;
                double s = 0.0;
                if constexpr (F == math_function_t::exp)
                {
                    // k = round(64 x / ln 2), |k| < 2^14; s = (x - k ln2/64's high part) - k its low part, the first
                    // product exact (37 bits by 14) and its difference exact (Sterbenz).
                    k = math_round(value * (64.0 * _d(MATH_INVERSE_LN2)));
                    s = (value - k * _d(MATH_LN2_64_HIGH)) - k * _d(MATH_LN2_64_LOW);
                }
                else
                {
                    // k = round(64 x), x - k/64 exact; s = (x - k/64) ln 2.
                    k = math_round(value * 64.0);
                    s = (value - k * (1.0 / 64.0)) * _d(MATH_LN2);
                }
                const int64_t whole = static_cast<int64_t>(k);
                const double second = s * s;
                const double rest = (_d(MATH_EXP_COEFFICIENTS[0]) + s * _d(MATH_EXP_COEFFICIENTS[1])) + second * (_d(MATH_EXP_COEFFICIENTS[2]) + s * _d(MATH_EXP_COEFFICIENTS[3]));
                // 2^(k/64) = 2^(j/64) 2^m, m put into the table's value's exponent: from -152 to 128, so it stays one.
                const double scale = _d(MATH_EXP2_TABLE[whole & 63] + (static_cast<uint64_t>(whole >> 6) << 52));
                return _rounded(scale + scale * (s + second * rest), input, F, decided);
            }

            // ---- log, log2 and log10 -----------------------------------------------------------------------------
            // x = m 2^e with m in [3/4, 3/2), by the bits of x less 3/4's; c = j/256 nearest m; z = (m - c) / c, m - c
            // exact (Sterbenz) and 1/c from a table, so 2 u, and none where c is 1; |z| <= 1/384. log(m) = log(c) +
            // log1p(z), log1p's polynomial to z^6 in pairs: remainder under |z|^7 / 7 / (1 - |z|), under 2^-54 relative
            // to log1p(z). Where e is 0 and c 1, z is exact and log(c) 0, so the result is z - z^2 h, z h under 0.0014
            // with 4.1 u, and the difference 1 u: under 1.1 u. Else, with e 0, the least result is 0.00195 at m = 1 +
            // 1/512, where log(c) is twice it with 1 u, z once with 2 u, and log1p(z) and the sum 1 u each: under 6.1
            // u. With e -1 the least is log(4/3), 0.2877, of ln 2 with 1 u (e times it exact) and log(m) at 0.405 with
            // 2 u absolute 0.82: under 6.4 u with the last sum; with any other e less. log2 and log10 have two rounded
            // operations more, the constant and its product: under 8.4 u.
            template <math_function_t F>
            PYCO_SCRIPT_INLINE float32_t _logarithm(float32_t x, uint32_t input, bool *decided)
            {
                if (input - 1u >= 0x7F7FFFFFu) [[unlikely]] // a zero, a negative one, an infinity or a NaN
                {
                    *decided = true;
                    return (input & 0x7FFFFFFFu) == 0 ? -INFINITY32 : input == 0x7F800000u ? INFINITY32 : NAN32;
                }
                const uint64_t wide = bits_of(static_cast<double>(x));
                const uint64_t above = wide - 0x3FE8000000000000ull; // the exponent field counts from 3/4 up
                const double e = static_cast<double>(static_cast<int64_t>(above) >> 52);
                const double m = float64_of(wide - (above & 0xFFF0000000000000ull));
                const double near = math_round(m * 256.0);
                const uint32_t j = static_cast<uint32_t>(near) - 192;
                const double z = (m - near * (1.0 / 256.0)) * _d(MATH_LOG_INVERSES[j]);
                const double second = z * z;
                const double h = (_d(MATH_LOG1P_COEFFICIENTS[0]) - z * _d(MATH_LOG1P_COEFFICIENTS[1])) + second * ((_d(MATH_LOG1P_COEFFICIENTS[2]) - z * _d(MATH_LOG1P_COEFFICIENTS[3])) + second * _d(MATH_LOG1P_COEFFICIENTS[4]));
                const double log_m = _d(MATH_LOG_TABLE[j]) + (z - second * h);
                const double y = F == math_function_t::log    ? e * _d(MATH_LN2) + log_m
                                 : F == math_function_t::log2 ? e + log_m * _d(MATH_INVERSE_LN2)
                                                              : (e * _d(MATH_LN2) + log_m) * _d(MATH_INVERSE_LN10);
                return _rounded(y, input, F, decided);
            }

            // ---- asin, acos and atan, by atan's core -------------------------------------------------------------
            PYCO_SCRIPT_NOINLINE float32_t _arc(math_function_t function, float32_t x, uint32_t input, bool *decided)
            {
                *decided = true;
                if (_nan(x))
                {
                    return NAN32;
                }
                const double value = static_cast<double>(x);
                double y = 0.0;
                if (function == math_function_t::atan)
                {
                    if ((input & 0x7FFFFFFFu) == 0)
                    {
                        return x;
                    }
                    y = _infinite(x) ? _d(MATH_HALF_PI) : _atan(static_cast<double>(float32_of(input & 0x7FFFFFFFu)));
                    y = _sign(x) != 0 ? -y : y;
                }
                else if (value > 1.0 || value < -1.0)
                {
                    return NAN32;
                }
                else if (function == math_function_t::asin)
                {
                    if ((input & 0x7FFFFFFFu) == 0)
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
                return _rounded(y, input, function, decided);
            }
        } // namespace

        float32_t math_float32(math_function_t function, float32_t x, bool *decided)
        {
            const uint32_t bits = _bits32(x);
            switch (function)
            {
            case math_function_t::sin:
                return _turned<math_function_t::sin>(bits, decided);
            case math_function_t::cos:
                return _turned<math_function_t::cos>(bits, decided);
            case math_function_t::tan:
                return _turned<math_function_t::tan>(bits, decided);
            case math_function_t::asin:
            case math_function_t::acos:
            case math_function_t::atan:
                return _arc(function, x, bits, decided);
            case math_function_t::exp:
                return _raised<math_function_t::exp>(x, bits, decided);
            case math_function_t::exp2:
                return _raised<math_function_t::exp2>(x, bits, decided);
            case math_function_t::log:
                return _logarithm<math_function_t::log>(x, bits, decided);
            case math_function_t::log2:
                return _logarithm<math_function_t::log2>(x, bits, decided);
            case math_function_t::log10:
                return _logarithm<math_function_t::log10>(x, bits, decided);
            default:
                *decided = true;
                return NAN32;
            }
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
