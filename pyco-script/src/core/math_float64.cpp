// core/math_float64.cpp - 21's transcendentals on float64 (plans/005-data 09 R1, R10, R22, R23): Pyco Script's own
// fixed algorithm, each under one unit in the last place of the exact result, the same bits on every target. Its
// written analysis is 09-3's reading (snapshots/005-09-3-progress.md); in short:
// - **One lemma:** each function forms a pair hi + lo within delta |f| of f and rounds it once, so its error is under
//   1/2 + 2^53 delta units; delta is at most 2^-57.37 (pow) and 2^53 delta under 1/2 everywhere, so a result that is
//   a float64 comes back exactly. Below 2^-1022 exp, exp2 and pow round twice, under 3/4 + 2^53 delta.
// - **Four cores:** exp_core (2^(j/128) and Taylor to r^6), log_dd (Tang's exact z = m R_j - 1, log1p to z^8),
//   atan_ratio (atan(k/64) and Taylor to u^9), and sin and cos on |r| <= pi/4 (sin(k/64), cos(k/64), Taylor to s^7
//   and s^6), the large arguments reduced by Payne and Hanek over a 192-bit window of 2/pi.
// - **Pairs:** TwoSum, Fast2Sum and TwoProduct (Veltkamp's split, no fused operation); every pair a core returns is
//   normalized by Fast2Sum, which a pair division and exp_core's first-order use of r_lo assume.
// - **The same bits everywhere:** IEEE operations alone in a fixed order, round to nearest, no fused operation, no
//   long double; the reduction in integers through uint128_t and multiply_128. The tables are the reference's
//   (math_tables.inc, tools/math_tables.cpp). U2's file (docs/language/21-math-results.txt) holds the bits on every
//   preset.

#include <pyco-script/src/internal.h>

namespace pyco_script
{
    namespace core
    {
        namespace
        {
#include "math_tables64.inc"

            struct pair_t
            {
                double hi;
                double lo;
            };

            double _d(uint64_t bits)
            {
                return float64_of(bits);
            }

            pair_t _pair(const uint64_t *table, int64_t index)
            {
                pair_t pair;
                pair.hi = _d(table[2 * index]);
                pair.lo = _d(table[2 * index + 1]);
                return pair;
            }

            const double NAN64 = float64_of(0x7FF8000000000000ull);
            const double INFINITY64 = float64_of(0x7FF0000000000000ull);
            const double SMALL = 7.450580596923828125e-09; // 2^-27, the small-argument branches' threshold (AQ317)

            // ---- the exact pieces -----------------------------------------------------------------------------------
            pair_t _two_sum(double a, double b)
            {
                pair_t sum;
                sum.hi = a + b;
                double b_virtual = sum.hi - a;
                sum.lo = (a - (sum.hi - b_virtual)) + (b - b_virtual);
                return sum;
            }

            pair_t _fast_two_sum(double a, double b) // |a| >= |b|, or a = 0
            {
                pair_t sum;
                sum.hi = a + b;
                sum.lo = b - (sum.hi - a);
                return sum;
            }

            // Exact for |a|, |b| < 2^995 and |a b| >= 2^-969 (Dekker; Veltkamp's split by 2^27 + 1).
            pair_t _two_product(double a, double b)
            {
                double a_split = 134217729.0 * a;
                double a_high = a_split - (a_split - a);
                double a_low = a - a_high;
                double b_split = 134217729.0 * b;
                double b_high = b_split - (b_split - b);
                double b_low = b - b_high;
                pair_t product;
                product.hi = a * b;
                product.lo = ((a_high * b_high - product.hi) + a_high * b_low + a_low * b_high) + a_low * b_low;
                return product;
            }

            // n / d as a pair, n and d normalized pairs: the remainder exact by TwoProduct, divided once.
            pair_t _divide(pair_t n, pair_t d)
            {
                pair_t quotient;
                quotient.hi = n.hi / d.hi;
                pair_t product = _two_product(quotient.hi, d.hi);
                double remainder = ((n.hi - product.hi) - product.lo) + n.lo - quotient.hi * d.lo;
                quotient.lo = remainder / d.hi;
                return quotient;
            }

            // A pair constant less a pair, normalized: the results here are at least pi/4, so nothing cancels.
            pair_t _minus(pair_t constant, pair_t pair)
            {
                pair_t difference = _two_sum(constant.hi, -pair.hi);
                return _fast_two_sum(difference.hi, difference.lo + constant.lo - pair.lo);
            }

            int64_t _nearest(double t)
            {
                double shifted = t + 0.5;
                int64_t floor = static_cast<int64_t>(shifted);
                return static_cast<double>(floor) > shifted ? floor - 1 : floor;
            }

            uint64_t _bits(double value)
            {
                return to_bits(value);
            }

            int64_t _exponent(double value) // a finite nonzero value's unbiased exponent, a subnormal's included
            {
                int64_t field = static_cast<int64_t>((_bits(value) >> 52) & 0x7FF);
                if (field == 0)
                {
                    return static_cast<int64_t>((_bits(value * 18014398509481984.0) >> 52) & 0x7FF) - 1023 - 54;
                }
                return field - 1023;
            }

            double _power_of_two(int64_t m) // m within the normal range
            {
                return float64_of(static_cast<uint64_t>(m + 1023) << 52);
            }

            // y 2^m, m in [-1100, 1100]: two steps, the first exact, the second rounding once.
            double _scaled(double y, int64_t m)
            {
                int64_t first = m / 2;
                return y * _power_of_two(first) * _power_of_two(m - first);
            }

            bool _nan(double x)
            {
                return (_bits(x) & 0x7FFFFFFFFFFFFFFFull) > 0x7FF0000000000000ull;
            }

            bool _infinite(double x)
            {
                return (_bits(x) & 0x7FFFFFFFFFFFFFFFull) == 0x7FF0000000000000ull;
            }

            double _magnitude(double x)
            {
                return float64_of(_bits(x) & 0x7FFFFFFFFFFFFFFFull);
            }

            double _with_sign_of(double value, double sign)
            {
                return float64_of((_bits(value) & 0x7FFFFFFFFFFFFFFFull) | (_bits(sign) & 0x8000000000000000ull));
            }

            double _horner(const uint64_t *coefficients, int32_t count, double x)
            {
                double h = _d(coefficients[count - 1]);
                for (int32_t index = count - 2; index >= 0; index--)
                {
                    h = _d(coefficients[index]) + x * h;
                }
                return h;
            }

            // ---- exp_core: 2^m 2^(j/128) e^(r_hi + r_lo), k = 128 m + j, |r| <= 2^-8.53, |r_lo| <= 2^-43.9 ----------
            // e^r - 1 from r_hi as r_hi + r_hi^2 q(r_hi), q to r^4/720 (remainder 2^-71.99); r_lo at first order,
            // e^(r_hi + r_lo) = e^(r_hi) (1 + r_lo), its square under 2^-88.8.
            double _exp_core(int64_t k, double r_hi, double r_lo)
            {
                int64_t j = k & 127;
                int64_t m = (k - j) / 128;
                double q = _horner(MATH64_EXP_COEFFICIENTS, 5, r_hi);
                double t = (r_hi * r_hi) * q;
                double p = r_hi + (t + r_lo + r_lo * (r_hi + t));
                pair_t table = _pair(MATH64_EXP2_TABLE, j);
                double y = table.hi + ((table.hi * p) + (table.lo + table.lo * p));
                return _scaled(y, m);
            }

            // e^(a_hi + a_lo) for a normalized pair: k by 128/ln 2; a_hi - k L1 exact (both multiples of 2^-61 once
            // k != 0, L1 35 bits by |k| < 2^18), k L2 rounded under 2^-78.
            double _exp_of(double a_hi, double a_lo)
            {
                if (a_hi > 709.79)
                {
                    return INFINITY64;
                }
                if (a_hi < -745.2)
                {
                    return 0.0;
                }
                int64_t k = _nearest(a_hi * _d(MATH64_INVERSE_LN2_128));
                double kd = static_cast<double>(k);
                double r1 = a_hi - kd * _d(MATH64_LN2_128_HIGH);
                pair_t r = _two_sum(r1, -(kd * _d(MATH64_LN2_128_LOW)));
                return _exp_core(k, r.hi, r.lo + a_lo);
            }

            // ---- log_dd: log x as a normalized pair within 2^-67.24 |log x|, x finite and positive ------------------
            pair_t _log_dd(double x)
            {
                int64_t adjust = 0;
                if (x < 2.2250738585072014e-308)
                {
                    x *= 18014398509481984.0; // 2^54, exact
                    adjust = -54;
                }
                uint64_t bits = _bits(x);
                int64_t e = static_cast<int64_t>((bits >> 52) & 0x7FF) - 1023 + adjust;
                double m = float64_of((bits & 0x000FFFFFFFFFFFFFull) | 0x3FF0000000000000ull);
                if (m >= 1.5)
                {
                    m *= 0.5;
                    e++;
                }
                int64_t j = _nearest(m * 256.0);
                // z = m R_j - 1 exactly as a pair (Tang): TwoProduct, then z_hi = P_hi - 1 by Sterbenz.
                pair_t product = _two_product(m, _d(MATH64_LOG_RECIPROCAL[j - 192]));
                double z_hi = product.hi - 1.0;
                double z_lo = product.lo;
                pair_t square = _two_product(z_hi, z_hi);
                pair_t v = _two_sum(z_hi, -square.hi * 0.5);
                double cubic = ((z_hi * z_hi) * z_hi) * _horner(MATH64_LOG1P_COEFFICIENTS, 6, z_hi);
                double low = v.lo + z_lo / (1.0 + z_hi) - square.lo * 0.5 + cubic;
                pair_t table = _pair(MATH64_LOG_TABLE, j - 192);
                double ed = static_cast<double>(e);
                double a = ed * _d(MATH64_LN2_HIGH42) + table.hi; // exact: multiples of 2^-42 under 2^10
                pair_t sum = _two_sum(a, v.hi);
                return _fast_two_sum(sum.hi, sum.lo + (ed * _d(MATH64_LN2_LOW42) + table.lo + low));
            }

            double _times(pair_t pair, const uint64_t *constant)
            {
                pair_t product = _two_product(pair.hi, _d(constant[0]));
                return product.hi + (product.lo + (pair.hi * _d(constant[1]) + pair.lo * _d(constant[0])));
            }

            // ---- atan_ratio: atan(n/d) as a normalized pair, 0 <= n <= d (1 + 2^-52), each in TwoProduct's range ----
            pair_t _atan_ratio(pair_t n, pair_t d)
            {
                pair_t q = _divide(n, d);
                int64_t k = _nearest(64.0 * q.hi);
                double c = static_cast<double>(k) * 0.015625;
                pair_t product = _two_product(q.hi, c);
                pair_t denominator = _fast_two_sum(1.0, product.hi);
                denominator.lo = denominator.lo + product.lo + q.lo * c;
                denominator = _fast_two_sum(denominator.hi, denominator.lo);
                pair_t numerator;
                numerator.hi = q.hi - c; // exact: Sterbenz for k >= 1
                numerator.lo = q.lo;
                numerator = _fast_two_sum(numerator.hi, numerator.lo);
                pair_t u = _divide(numerator, denominator);
                double square = u.hi * u.hi;
                double cubic = (u.hi * square) * _horner(MATH64_ATAN_COEFFICIENTS, 4, square);
                pair_t table = _pair(MATH64_ATAN_TABLE, k);
                pair_t sum = _two_sum(table.hi, u.hi);
                return _fast_two_sum(sum.hi, sum.lo + table.lo + u.lo - cubic);
            }

            pair_t _constant(const uint64_t *pair)
            {
                return _pair(pair, 0);
            }

            // 1 - x^2's root as a normalized pair, |x| <= 1: x^2 exact by TwoProduct, 1 - S_hi exact by Sterbenz past
            // 2^-0.5, the pair normalized, the root's remainder exact.
            pair_t _root_of_one_minus_square(double x)
            {
                pair_t square = _two_product(x, x);
                pair_t w = _two_sum(1.0, -square.hi);
                w = _fast_two_sum(w.hi, w.lo - square.lo);
                pair_t root;
                root.hi = math_sqrt(w.hi);
                pair_t root_square = _two_product(root.hi, root.hi);
                root.lo = (((w.hi - root_square.hi) - root_square.lo) + w.lo) / (2.0 * root.hi);
                return _fast_two_sum(root.hi, root.lo);
            }

            // ---- sin and cos: Payne and Hanek's reduction, then the core on |r| <= pi/4 -----------------------------
            // The 64 bits of a `count`-word number (its first word the highest) from `start` bits below its top.
            uint64_t _window(const uint64_t *words, uint32_t count, uint64_t start)
            {
                uint64_t word = start / 64;
                uint64_t offset = start % 64;
                uint64_t high = word < count ? words[word] : 0;
                uint64_t low = word + 1 < count ? words[word + 1] : 0;
                return offset == 0 ? high : (high << offset) | (low >> (64 - offset));
            }

            // |x| > pi/4, finite: x = n 2^e, n 53 bits; x 2/pi mod 4 is n times a 192-bit window of 2/pi from bit
            // max(e - 1, 1) (the earlier bits give multiples of 4), its truncation under 2^-137 against a fraction of
            // at least 2^-61.54. The quadrant is the integer part mod 4; the fraction, rounded to the nearest integer,
            // 128 bits from its leading one, times pi/2 as a normalized pair.
            pair_t _reduce(double magnitude, uint32_t *quadrant)
            {
                uint64_t bits = _bits(magnitude);
                uint64_t n = (bits & 0x000FFFFFFFFFFFFFull) | 0x0010000000000000ull;
                int64_t e = static_cast<int64_t>(bits >> 52) - 1075;
                int64_t i0 = e - 1 > 1 ? e - 1 : 1;
                uint64_t window[3];
                for (uint32_t word = 0; word < 3; word++)
                {
                    window[word] = _window(MATH64_TWO_OVER_PI, 20, static_cast<uint64_t>(i0 - 1 + 64 * word));
                }
                // n W, 245 bits in four words, product[0] the highest; n < 2^53 keeps every high half under 2^53.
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
                uint64_t integer_bits = static_cast<uint64_t>(256 - (i0 + 191 - e)); // 66 at most, 11 at least
                uint32_t q = static_cast<uint32_t>(_window(product, 4, integer_bits - 2) >> 62) & 3;
                uint64_t fraction[3];
                for (uint32_t word = 0; word < 3; word++)
                {
                    fraction[word] = _window(product, 4, integer_bits + 64 * word);
                }
                bool negative = (fraction[0] >> 63) != 0;
                if (negative)
                {
                    q = (q + 1) & 3; // 1 - the fraction, in the same 192 bits
                    fraction[2] = ~fraction[2] + 1;
                    uint64_t borrow = fraction[2] == 0 ? 1 : 0;
                    fraction[1] = ~fraction[1] + borrow;
                    borrow = borrow != 0 && fraction[1] == 0 ? 1 : 0;
                    fraction[0] = ~fraction[0] + borrow;
                }
                *quadrant = q;
                uint32_t zeros = fraction[0] != 0 ? leading_zeros(fraction[0])
                                                  : (fraction[1] != 0 ? 64 + leading_zeros(fraction[1]) : 128 + leading_zeros(fraction[2]));
                pair_t r;
                r.hi = 0.0;
                r.lo = 0.0;
                if (zeros >= 192)
                {
                    return r;
                }
                uint64_t top = _window(fraction, 3, zeros);
                uint64_t next = _window(fraction, 3, zeros + 64);
                int64_t scale = -64 - static_cast<int64_t>(zeros);
                double f_hi = _scaled(static_cast<double>(top & ~0x7FFull), scale); // 53 bits, exact
                double f_lo = _scaled(static_cast<double>(top & 0x7FFull) * 18446744073709551616.0 + static_cast<double>(next), scale - 64);
                pair_t half_pi = _constant(MATH64_HALF_PI);
                pair_t product_hi = _two_product(f_hi, half_pi.hi);
                r = _fast_two_sum(product_hi.hi, product_hi.lo + (f_hi * half_pi.lo + f_lo * half_pi.hi));
                if (negative)
                {
                    r.hi = -r.hi;
                    r.lo = -r.lo;
                }
                return r;
            }

            // sin(|r|) and cos(|r|) as normalized pairs, r a normalized pair with r.hi >= 0, |r| <= pi/4.
            void _sin_cos(pair_t r, pair_t *sine, pair_t *cosine)
            {
                int64_t k = _nearest(64.0 * r.hi);
                pair_t s = _two_sum(r.hi - static_cast<double>(k) * 0.015625, r.lo);
                double square = s.hi * s.hi;
                double sin_s_low = s.lo - (s.lo * square) * 0.5 - (s.hi * square) * _horner(MATH64_SIN_COEFFICIENTS, 3, square);
                double cos_s_minus_1 = -(square * _horner(MATH64_COS_COEFFICIENTS, 3, square)) - s.hi * s.lo;
                pair_t sin_c = _pair(MATH64_SIN_TABLE, k);
                pair_t cos_c = _pair(MATH64_COS_TABLE, k);
                pair_t c_s = _two_product(cos_c.hi, s.hi);
                pair_t head = _two_sum(sin_c.hi, c_s.hi);
                *sine = _fast_two_sum(head.hi, head.lo + sin_c.lo + c_s.lo + cos_c.hi * sin_s_low + cos_c.lo * s.hi + sin_c.hi * cos_s_minus_1);
                pair_t s_s = _two_product(sin_c.hi, s.hi);
                head = _two_sum(cos_c.hi, -s_s.hi);
                *cosine = _fast_two_sum(head.hi, head.lo + cos_c.lo - s_s.lo - sin_c.hi * sin_s_low - sin_c.lo * s.hi + cos_c.hi * cos_s_minus_1);
            }

            pair_t _negated(pair_t pair)
            {
                pair.hi = -pair.hi;
                pair.lo = -pair.lo;
                return pair;
            }

            double _trigonometric(math_function_t function, double x)
            {
                double magnitude = _magnitude(x);
                if (magnitude < SMALL) // AQ317: sin and tan give x (0.084 and 0.167 ulp), cos 1
                {
                    return function == math_function_t::cos ? 1.0 - (x * x) * 0.5 : x;
                }
                uint32_t quadrant = 0;
                pair_t r;
                r.hi = magnitude;
                r.lo = 0.0;
                if (magnitude > 0.78539816339744828)
                {
                    r = _reduce(magnitude, &quadrant);
                }
                bool r_negative = r.hi < 0.0;
                pair_t sine;
                pair_t cosine;
                _sin_cos(r_negative ? _negated(r) : r, &sine, &cosine);
                if (r_negative)
                {
                    sine = _negated(sine);
                }
                pair_t result;
                if (function == math_function_t::tan)
                {
                    result = (quadrant % 2) == 0 ? _divide(sine, cosine) : _negated(_divide(cosine, sine));
                    double value = result.hi + result.lo;
                    return (_bits(x) >> 63) != 0 ? -value : value;
                }
                if (function == math_function_t::sin)
                {
                    result = quadrant == 0 ? sine : (quadrant == 1 ? cosine : (quadrant == 2 ? _negated(sine) : _negated(cosine)));
                    double value = result.hi + result.lo;
                    return (_bits(x) >> 63) != 0 ? -value : value;
                }
                result = quadrant == 0 ? cosine : (quadrant == 1 ? _negated(sine) : (quadrant == 2 ? _negated(cosine) : sine));
                return result.hi + result.lo;
            }

            double _atan2_finite(double y, double x) // y and x finite and nonzero
            {
                double a = _magnitude(y);
                double b = _magnitude(x);
                bool swapped = a > b;
                double n = swapped ? b : a;
                double d = swapped ? a : b;
                bool x_negative = (_bits(x) >> 63) != 0;
                pair_t pair;
                int64_t exponent = _exponent(d);
                if (exponent - _exponent(n) > 960)
                {
                    // atan(t) = t (1 - t^2/3), t < 2^-960: the quotient of the given values, rounded once by IEEE, or a
                    // constant less it, which rounds to the constant's float64.
                    if (!swapped && !x_negative)
                    {
                        return _with_sign_of(a / b, y);
                    }
                    return _with_sign_of(swapped ? _d(MATH64_HALF_PI[0]) : _d(MATH64_PI[0]), y);
                }
                // Both scaled by 2^-exponent, exactly: d into [1, 2), n at least 2^-960, in TwoProduct's range.
                pair_t numerator;
                numerator.hi = _scaled(n, -exponent);
                numerator.lo = 0.0;
                pair_t denominator;
                denominator.hi = _scaled(d, -exponent);
                denominator.lo = 0.0;
                pair = _atan_ratio(numerator, denominator);
                if (swapped)
                {
                    pair = _minus(_constant(MATH64_HALF_PI), pair);
                }
                if (x_negative)
                {
                    pair = _minus(_constant(MATH64_PI), pair);
                }
                return _with_sign_of(pair.hi + pair.lo, y);
            }
        } // namespace

        float64_t math_float64(math_function_t function, float64_t x)
        {
            if (_nan(x))
            {
                return NAN64;
            }
            switch (function)
            {
            case math_function_t::sin:
            case math_function_t::cos:
            case math_function_t::tan:
                if (_infinite(x))
                {
                    return NAN64;
                }
                return _trigonometric(function, x);
            case math_function_t::asin:
            case math_function_t::acos:
            {
                double magnitude = _magnitude(x);
                if (magnitude > 1.0)
                {
                    return NAN64;
                }
                if (function == math_function_t::asin)
                {
                    if (magnitude < SMALL) // AQ317: within 0.084 ulp, a zero included
                    {
                        return x;
                    }
                    if (magnitude == 1.0)
                    {
                        return _with_sign_of(_d(MATH64_HALF_PI[0]), x);
                    }
                    pair_t root = _root_of_one_minus_square(magnitude);
                    pair_t value;
                    value.hi = magnitude;
                    value.lo = 0.0;
                    pair_t pair = magnitude <= root.hi ? _atan_ratio(value, root) : _minus(_constant(MATH64_HALF_PI), _atan_ratio(root, value));
                    return _with_sign_of(pair.hi + pair.lo, x);
                }
                if (x == 1.0)
                {
                    return 0.0;
                }
                if (x == -1.0)
                {
                    return _d(MATH64_PI[0]);
                }
                pair_t root = _root_of_one_minus_square(magnitude);
                pair_t value;
                value.hi = magnitude;
                value.lo = 0.0;
                pair_t pair = root.hi <= magnitude ? _atan_ratio(root, value) : _minus(_constant(MATH64_HALF_PI), _atan_ratio(value, root));
                if ((_bits(x) >> 63) != 0)
                {
                    pair = _minus(_constant(MATH64_PI), pair);
                }
                return pair.hi + pair.lo;
            }
            case math_function_t::atan:
            {
                double magnitude = _magnitude(x);
                if (magnitude < SMALL) // AQ317: within 0.167 ulp; a subnormal x and a zero included
                {
                    return x;
                }
                if (magnitude > _power_of_two(960)) // past 2^960 the result is pi/2's float64 (1/x < 2^-960)
                {
                    return _with_sign_of(_d(MATH64_HALF_PI[0]), x);
                }
                pair_t value;
                value.hi = magnitude;
                value.lo = 0.0;
                pair_t one;
                one.hi = 1.0;
                one.lo = 0.0;
                pair_t pair = magnitude <= 1.0 ? _atan_ratio(value, one) : _minus(_constant(MATH64_HALF_PI), _atan_ratio(one, value));
                return _with_sign_of(pair.hi + pair.lo, x);
            }
            case math_function_t::exp:
                if (_infinite(x))
                {
                    return (_bits(x) >> 63) != 0 ? 0.0 : INFINITY64;
                }
                return _exp_of(x, 0.0);
            case math_function_t::exp2:
            {
                if (_infinite(x))
                {
                    return (_bits(x) >> 63) != 0 ? 0.0 : INFINITY64;
                }
                if (x >= 1024.0)
                {
                    return INFINITY64;
                }
                if (x < -1075.0)
                {
                    return 0.0;
                }
                // k = round(128 x), 128 x exact; r' = x - k/128 exact; r' ln 2 as a pair (a tiny r' leaves an absolute
                // error under 2^-1000 against a result at least 1, AQ317).
                int64_t k = _nearest(128.0 * x);
                double reduced = x - static_cast<double>(k) * 0.0078125;
                pair_t ln2 = _constant(MATH64_LN2);
                pair_t r = _two_product(reduced, ln2.hi);
                r = _fast_two_sum(r.hi, r.lo + reduced * ln2.lo);
                return _exp_core(k, r.hi, r.lo);
            }
            case math_function_t::log:
            case math_function_t::log2:
            case math_function_t::log10:
            {
                if (_magnitude(x) == 0.0)
                {
                    return float64_of(0xFFF0000000000000ull);
                }
                if ((_bits(x) >> 63) != 0)
                {
                    return NAN64;
                }
                if (_infinite(x))
                {
                    return INFINITY64;
                }
                if (x == 1.0)
                {
                    return 0.0;
                }
                pair_t pair = _log_dd(x);
                if (function == math_function_t::log)
                {
                    return pair.hi + pair.lo;
                }
                return _times(pair, function == math_function_t::log2 ? MATH64_INVERSE_LN2 : MATH64_INVERSE_LN10);
            }
            default:
                return NAN64;
            }
        }

        float64_t math_atan2_float64(float64_t y, float64_t x)
        {
            if (_nan(x) || _nan(y))
            {
                return NAN64;
            }
            bool y_zero = _magnitude(y) == 0.0;
            bool x_zero = _magnitude(x) == 0.0;
            bool x_negative = (_bits(x) >> 63) != 0;
            double pi = _d(MATH64_PI[0]);
            double half_pi = _d(MATH64_HALF_PI[0]);
            double result = 0.0;
            if (y_zero)
            {
                result = x_negative ? pi : 0.0;
            }
            else if (x_zero)
            {
                result = half_pi;
            }
            else if (_infinite(y))
            {
                if (_infinite(x))
                {
                    // pi/4 exactly scaled; 3 pi/4 from pi's pair times 3/4 by TwoProduct, rounded once.
                    pair_t three = _two_product(pi, 0.75);
                    result = x_negative ? three.hi + (three.lo + _d(MATH64_PI[1]) * 0.75) : pi * 0.25;
                }
                else
                {
                    result = half_pi;
                }
            }
            else if (_infinite(x))
            {
                result = x_negative ? pi : 0.0;
            }
            else
            {
                return _atan2_finite(y, x);
            }
            return _with_sign_of(result, y);
        }

        float64_t math_pow_float64(float64_t x, float64_t y)
        {
            uint64_t x_bits = _bits(x);
            // Annex F (C11 F.10.4.4), as IEEE 754-2019 9.2.1's pow; the branches are math_pow_float32's.
            if (_magnitude(y) == 0.0 || x_bits == 0x3FF0000000000000ull)
            {
                return 1.0;
            }
            if (_nan(x) || _nan(y))
            {
                return NAN64;
            }
            bool y_infinite = _infinite(y);
            bool y_integer = !y_infinite && math_trunc(y) == y; // core's, as math_pow_float32 (AQ319: no libm call)
            bool y_odd = y_integer && y > -9007199254740992.0 && y < 9007199254740992.0 && (static_cast<int64_t>(y) & 1) != 0;
            bool x_negative = (x_bits >> 63) != 0;
            double magnitude = _magnitude(x);
            double sign = x_negative && y_odd ? -1.0 : 1.0;
            if (magnitude == 0.0)
            {
                return _with_sign_of(y < 0 ? INFINITY64 : 0.0, sign);
            }
            if (y_infinite)
            {
                if (x_bits == 0xBFF0000000000000ull)
                {
                    return 1.0;
                }
                return (magnitude < 1.0) == (y < 0) ? INFINITY64 : 0.0;
            }
            if (_infinite(x))
            {
                return _with_sign_of(y < 0 ? 0.0 : INFINITY64, sign);
            }
            if (x_negative && !y_integer)
            {
                return NAN64;
            }
            if (magnitude == 1.0)
            {
                return sign; // -1 to an integer power
            }
            // |log x| >= 2^-53 for x != 1, so |y| >= 2^64 puts |y log x| past 2^11: decided by the side of 1.
            if (_magnitude(y) >= 18446744073709551616.0)
            {
                return _with_sign_of((magnitude < 1.0) == (y < 0) ? INFINITY64 : 0.0, sign);
            }
            // a = y log |x| as a pair: log_dd's is normalized, so |a_lo| <= ulp(a_hi) <= 2^-43 (a tiny product: an
            // absolute error under 2^-1000).
            pair_t logarithm = _log_dd(magnitude);
            pair_t a = _two_product(y, logarithm.hi);
            return _with_sign_of(_exp_of(a.hi, a.lo + y * logarithm.lo), sign);
        }
    } // namespace core
} // namespace pyco_script
