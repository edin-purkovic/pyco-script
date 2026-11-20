// reference/reference.cpp - the reference (reference.h): natural numbers of 64-bit words, balls over them, the three
// constants, each function's evaluation and its exact cases, and the rounding of a ball's two ends.

#include "reference.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace pyco_script
{
    namespace reference
    {
        namespace
        {
            __extension__ typedef unsigned __int128 wide_t; // D8: -Wpedantic takes the extension named; MSVC by hand

            // ---- Natural numbers ---------------------------------------------------------------------------------
            // The most words a natural holds: a product of two values of `MOST_FRACTION_BITS` plus a reduction's
            // 1,100 bits of float64's exponent, with room.
            constexpr uint32_t WORDS = 2 * (MOST_FRACTION_BITS + 1280) / 64 + 8;

            // A natural number, words[0] the lowest, `count` the words in use (none for zero, the top one nonzero).
            struct natural_t
            {
                uint32_t count;
                uint64_t words[WORDS];
            };

            [[noreturn]] void _fatal(const char *what)
            {
                fprintf(stderr, "reference: %s\n", what);
                fflush(stderr);
                abort();
            }

            void _trim(natural_t *a)
            {
                while (a->count > 0 && a->words[a->count - 1] == 0)
                {
                    a->count--;
                }
            }

            void _room(uint32_t count)
            {
                if (count > WORDS)
                {
                    _fatal("a natural past its words");
                }
            }

            void _set(natural_t *a, uint64_t value)
            {
                a->count = value == 0 ? 0 : 1;
                a->words[0] = value;
            }

            void _copy(natural_t *to, const natural_t &from)
            {
                to->count = from.count;
                memcpy(to->words, from.words, sizeof(uint64_t) * from.count);
            }

            bool _zero(const natural_t &a)
            {
                return a.count == 0;
            }

            uint32_t _bits(const natural_t &a)
            {
                return a.count == 0 ? 0 : 64 * (a.count - 1) + (64 - static_cast<uint32_t>(__builtin_clzll(a.words[a.count - 1])));
            }

            bool _bit(const natural_t &a, uint32_t index)
            {
                return index / 64 < a.count && ((a.words[index / 64] >> (index % 64)) & 1) != 0;
            }

            int _compare(const natural_t &a, const natural_t &b)
            {
                if (a.count != b.count)
                {
                    return a.count < b.count ? -1 : 1;
                }
                for (uint32_t index = a.count; index-- > 0;)
                {
                    if (a.words[index] != b.words[index])
                    {
                        return a.words[index] < b.words[index] ? -1 : 1;
                    }
                }
                return 0;
            }

            // r = a + b; r may be a or b.
            void _add(natural_t *r, const natural_t &a, const natural_t &b)
            {
                const natural_t &longer = a.count >= b.count ? a : b;
                const natural_t &shorter = a.count >= b.count ? b : a;
                uint32_t count = longer.count;
                _room(count + 1);
                uint64_t carry = 0;
                for (uint32_t index = 0; index < count; index++)
                {
                    wide_t sum = static_cast<wide_t>(longer.words[index]) + (index < shorter.count ? shorter.words[index] : 0) + carry;
                    r->words[index] = static_cast<uint64_t>(sum);
                    carry = static_cast<uint64_t>(sum >> 64);
                }
                r->words[count] = carry;
                r->count = count + 1;
                _trim(r);
            }

            // r = a + b; r may be a.
            void _add_small(natural_t *r, const natural_t &a, uint64_t b)
            {
                _room(a.count + 1);
                uint64_t carry = b;
                uint32_t index = 0;
                for (; index < a.count; index++)
                {
                    wide_t sum = static_cast<wide_t>(a.words[index]) + carry;
                    r->words[index] = static_cast<uint64_t>(sum);
                    carry = static_cast<uint64_t>(sum >> 64);
                }
                r->words[index] = carry;
                r->count = a.count + 1;
                _trim(r);
            }

            // r = a - b, a >= b; r may be a or b.
            void _subtract(natural_t *r, const natural_t &a, const natural_t &b)
            {
                if (_compare(a, b) < 0)
                {
                    _fatal("a subtraction below zero");
                }
                uint64_t borrow = 0;
                for (uint32_t index = 0; index < a.count; index++)
                {
                    uint64_t subtrahend = index < b.count ? b.words[index] : 0;
                    wide_t difference = static_cast<wide_t>(a.words[index]) - subtrahend - borrow;
                    r->words[index] = static_cast<uint64_t>(difference);
                    borrow = (difference >> 64) != 0 ? 1 : 0;
                }
                r->count = a.count;
                _trim(r);
            }

            // r = a * b; r is neither a nor b.
            void _multiply(natural_t *r, const natural_t &a, const natural_t &b)
            {
                if (a.count == 0 || b.count == 0)
                {
                    r->count = 0;
                    return;
                }
                uint32_t count = a.count + b.count;
                _room(count);
                memset(r->words, 0, sizeof(uint64_t) * count);
                for (uint32_t i = 0; i < a.count; i++)
                {
                    uint64_t carry = 0;
                    for (uint32_t j = 0; j < b.count; j++)
                    {
                        wide_t product = static_cast<wide_t>(a.words[i]) * b.words[j] + r->words[i + j] + carry;
                        r->words[i + j] = static_cast<uint64_t>(product);
                        carry = static_cast<uint64_t>(product >> 64);
                    }
                    r->words[i + b.count] = carry;
                }
                r->count = count;
                _trim(r);
            }

            // r = a * k; r may be a.
            void _multiply_small(natural_t *r, const natural_t &a, uint64_t k)
            {
                _room(a.count + 1);
                uint64_t carry = 0;
                for (uint32_t index = 0; index < a.count; index++)
                {
                    wide_t product = static_cast<wide_t>(a.words[index]) * k + carry;
                    r->words[index] = static_cast<uint64_t>(product);
                    carry = static_cast<uint64_t>(product >> 64);
                }
                r->words[a.count] = carry;
                r->count = a.count + 1;
                _trim(r);
            }

            // r = floor(a / k), the remainder returned; r may be a.
            uint64_t _divide_small(natural_t *r, const natural_t &a, uint64_t k)
            {
                wide_t remainder = 0;
                for (uint32_t index = a.count; index-- > 0;)
                {
                    wide_t current = (remainder << 64) | a.words[index];
                    r->words[index] = static_cast<uint64_t>(current / k);
                    remainder = current % k;
                }
                r->count = a.count;
                _trim(r);
                return static_cast<uint64_t>(remainder);
            }

            // r = a * 2^shift; r may be a.
            void _shift_left(natural_t *r, const natural_t &a, uint32_t shift)
            {
                if (a.count == 0)
                {
                    r->count = 0;
                    return;
                }
                uint32_t words = shift / 64;
                uint32_t bits = shift % 64;
                uint32_t count = a.count + words + 1;
                _room(count);
                for (uint32_t index = count; index-- > 0;)
                {
                    uint64_t high = index >= words && index - words < a.count ? a.words[index - words] : 0;
                    uint64_t low = index >= words + 1 && index - words - 1 < a.count ? a.words[index - words - 1] : 0;
                    r->words[index] = bits == 0 ? high : (high << bits) | (low >> (64 - bits));
                }
                r->count = count;
                _trim(r);
            }

            // r = floor(a / 2^shift); true when a bit was lost; r may be a.
            bool _shift_right(natural_t *r, const natural_t &a, uint32_t shift)
            {
                uint32_t words = shift / 64;
                uint32_t bits = shift % 64;
                bool lost = false;
                for (uint32_t index = 0; index < a.count && index < words; index++)
                {
                    lost = lost || a.words[index] != 0;
                }
                if (words < a.count && bits != 0)
                {
                    lost = lost || (a.words[words] & ((uint64_t{1} << bits) - 1)) != 0;
                }
                if (words >= a.count)
                {
                    r->count = 0;
                    return lost;
                }
                uint32_t count = a.count - words;
                for (uint32_t index = 0; index < count; index++)
                {
                    uint64_t low = a.words[index + words];
                    uint64_t high = index + words + 1 < a.count ? a.words[index + words + 1] : 0;
                    r->words[index] = bits == 0 ? low : (low >> bits) | (high << (64 - bits));
                }
                r->count = count;
                _trim(r);
                return lost;
            }

            // quotient = floor(a / b), remainder = a - quotient * b (Knuth's algorithm D); b nonzero; neither output
            // is an input.
            void _divide(natural_t *quotient, natural_t *remainder, const natural_t &a, const natural_t &b)
            {
                if (b.count == 0)
                {
                    _fatal("a division by zero");
                }
                if (_compare(a, b) < 0)
                {
                    quotient->count = 0;
                    _copy(remainder, a);
                    return;
                }
                if (b.count == 1)
                {
                    _set(remainder, _divide_small(quotient, a, b.words[0]));
                    return;
                }
                uint32_t shift = static_cast<uint32_t>(__builtin_clzll(b.words[b.count - 1]));
                static thread_local natural_t u;
                static thread_local natural_t v;
                _shift_left(&v, b, shift);
                _shift_left(&u, a, shift);
                uint32_t n = b.count;
                uint32_t m = a.count - n;
                _room(a.count + 1);
                for (uint32_t index = u.count; index <= a.count; index++)
                {
                    u.words[index] = 0;
                }
                u.count = a.count + 1;
                _room(m + 1);
                for (uint32_t j = m + 1; j-- > 0;)
                {
                    wide_t numerator = (static_cast<wide_t>(u.words[j + n]) << 64) | u.words[j + n - 1];
                    wide_t estimate = numerator / v.words[n - 1];
                    wide_t rest = numerator % v.words[n - 1];
                    while ((estimate >> 64) != 0 || estimate * v.words[n - 2] > ((rest << 64) | u.words[j + n - 2]))
                    {
                        estimate--;
                        rest += v.words[n - 1];
                        if ((rest >> 64) != 0)
                        {
                            break;
                        }
                    }
                    uint64_t borrow = 0;
                    uint64_t carry = 0;
                    for (uint32_t index = 0; index < n; index++)
                    {
                        wide_t product = estimate * v.words[index] + carry;
                        carry = static_cast<uint64_t>(product >> 64);
                        wide_t difference = static_cast<wide_t>(u.words[index + j]) - static_cast<uint64_t>(product) - borrow;
                        u.words[index + j] = static_cast<uint64_t>(difference);
                        borrow = (difference >> 64) != 0 ? 1 : 0;
                    }
                    wide_t top = static_cast<wide_t>(u.words[j + n]) - carry - borrow;
                    u.words[j + n] = static_cast<uint64_t>(top);
                    uint64_t digit = static_cast<uint64_t>(estimate);
                    if ((top >> 64) != 0)
                    {
                        digit--;
                        uint64_t back = 0;
                        for (uint32_t index = 0; index < n; index++)
                        {
                            wide_t sum = static_cast<wide_t>(u.words[index + j]) + v.words[index] + back;
                            u.words[index + j] = static_cast<uint64_t>(sum);
                            back = static_cast<uint64_t>(sum >> 64);
                        }
                        u.words[j + n] += back;
                    }
                    quotient->words[j] = digit;
                }
                quotient->count = m + 1;
                _trim(quotient);
                u.count = n;
                _trim(&u);
                _shift_right(remainder, u, shift);
            }

            // r = floor(sqrt(a)), by Newton's iteration from above; r is not a.
            void _square_root(natural_t *r, const natural_t &a)
            {
                if (a.count == 0)
                {
                    r->count = 0;
                    return;
                }
                static thread_local natural_t next;
                static thread_local natural_t quotient;
                static thread_local natural_t rest;
                _set(r, 1);
                _shift_left(r, *r, (_bits(a) + 1) / 2);
                for (;;)
                {
                    _divide(&quotient, &rest, a, *r);
                    _add(&next, *r, quotient);
                    _shift_right(&next, next, 1);
                    if (_compare(next, *r) >= 0)
                    {
                        return;
                    }
                    _copy(r, next);
                }
            }

            // ---- Balls -------------------------------------------------------------------------------------------
            // A value in [m - radius, m + radius] units of 2^-F, F the operation's fraction bits, m signed.
            struct ball_t
            {
                natural_t magnitude;
                natural_t radius;
                bool negative;
            };

            void _ball_set(ball_t *r, uint64_t integer, uint32_t fraction)
            {
                _set(&r->magnitude, integer);
                _shift_left(&r->magnitude, r->magnitude, fraction);
                r->radius.count = 0;
                r->negative = false;
            }

            void _ball_copy(ball_t *to, const ball_t &from)
            {
                _copy(&to->magnitude, from.magnitude);
                _copy(&to->radius, from.radius);
                to->negative = from.negative;
            }

            // The exact dyadic value ±n * 2^exponent, at F (a truncation adds one unit to the radius).
            void _ball_dyadic(ball_t *r, const natural_t &n, bool negative, int64_t exponent, uint32_t fraction)
            {
                int64_t shift = exponent + fraction;
                r->radius.count = 0;
                if (shift >= 0)
                {
                    _shift_left(&r->magnitude, n, static_cast<uint32_t>(shift));
                }
                else if (_shift_right(&r->magnitude, n, static_cast<uint32_t>(-shift)))
                {
                    _set(&r->radius, 1);
                }
                r->negative = negative && !_zero(r->magnitude);
            }

            // r = a + b (or a - b when `subtract`); r may be a or b.
            void _ball_add(ball_t *r, const ball_t &a, const ball_t &b, bool subtract)
            {
                bool b_negative = b.negative != subtract && !_zero(b.magnitude);
                _add(&r->radius, a.radius, b.radius);
                if (a.negative == b_negative)
                {
                    _add(&r->magnitude, a.magnitude, b.magnitude);
                    r->negative = a.negative;
                }
                else if (_compare(a.magnitude, b.magnitude) >= 0)
                {
                    bool negative = a.negative;
                    _subtract(&r->magnitude, a.magnitude, b.magnitude);
                    r->negative = negative;
                }
                else
                {
                    _subtract(&r->magnitude, b.magnitude, a.magnitude);
                    r->negative = b_negative;
                }
                r->negative = r->negative && !_zero(r->magnitude);
            }

            // ceil(a / 2^shift).
            void _shift_right_up(natural_t *r, const natural_t &a, uint32_t shift)
            {
                if (_shift_right(r, a, shift))
                {
                    _add_small(r, *r, 1);
                }
            }

            // r = a * b at F; r is neither a nor b.
            void _ball_multiply(ball_t *r, const ball_t &a, const ball_t &b, uint32_t fraction)
            {
                static thread_local natural_t product;
                static thread_local natural_t spread;
                _multiply(&product, a.magnitude, b.magnitude);
                bool lost = _shift_right(&r->magnitude, product, fraction);
                // |a||rb| + |b||ra| + ra rb, in units of 2^-2F, then to 2^-F upward, plus the truncation's unit.
                _multiply(&product, a.magnitude, b.radius);
                _multiply(&spread, b.magnitude, a.radius);
                _add(&product, product, spread);
                _multiply(&spread, a.radius, b.radius);
                _add(&product, product, spread);
                _shift_right_up(&r->radius, product, fraction);
                if (lost)
                {
                    _add_small(&r->radius, r->radius, 1);
                }
                r->negative = (a.negative != b.negative) && !_zero(r->magnitude);
            }

            // r = a * k; r may be a.
            void _ball_multiply_small(ball_t *r, const ball_t &a, uint64_t k)
            {
                _multiply_small(&r->magnitude, a.magnitude, k);
                _multiply_small(&r->radius, a.radius, k);
                r->negative = a.negative && !_zero(r->magnitude);
            }

            // r = a / k; r may be a.
            void _ball_divide_small(ball_t *r, const ball_t &a, uint64_t k)
            {
                bool lost = _divide_small(&r->magnitude, a.magnitude, k) != 0;
                if (_divide_small(&r->radius, a.radius, k) != 0 || lost)
                {
                    _add_small(&r->radius, r->radius, lost ? 2 : 1);
                }
                r->negative = a.negative && !_zero(r->magnitude);
            }

            // r = a * 2^shift (shift may be negative); r may be a.
            void _ball_scale(ball_t *r, const ball_t &a, int64_t shift)
            {
                if (shift >= 0)
                {
                    _shift_left(&r->magnitude, a.magnitude, static_cast<uint32_t>(shift));
                    _shift_left(&r->radius, a.radius, static_cast<uint32_t>(shift));
                }
                else
                {
                    bool lost = _shift_right(&r->magnitude, a.magnitude, static_cast<uint32_t>(-shift));
                    _shift_right_up(&r->radius, a.radius, static_cast<uint32_t>(-shift));
                    if (lost)
                    {
                        _add_small(&r->radius, r->radius, 1);
                    }
                }
                r->negative = a.negative && !_zero(r->magnitude);
            }

            // Whether the ball holds no zero: |m| > radius.
            bool _ball_signed(const ball_t &a)
            {
                return _compare(a.magnitude, a.radius) > 0;
            }

            // r = a / b at F; false when b's ball holds zero; r is neither a nor b.
            bool _ball_divide(ball_t *r, const ball_t &a, const ball_t &b, uint32_t fraction)
            {
                if (!_ball_signed(b))
                {
                    return false;
                }
                static thread_local natural_t shifted;
                static thread_local natural_t rest;
                static thread_local natural_t numerator;
                static thread_local natural_t lowest;
                _shift_left(&shifted, a.magnitude, fraction);
                _divide(&r->magnitude, &rest, shifted, b.magnitude);
                // (ra 2^F + (q + 1) rb) / (|b| - rb), upward, plus the truncation's unit.
                _shift_left(&numerator, a.radius, fraction);
                _add_small(&shifted, r->magnitude, 1);
                _multiply(&lowest, shifted, b.radius);
                _add(&numerator, numerator, lowest);
                _subtract(&lowest, b.magnitude, b.radius);
                _divide(&r->radius, &rest, numerator, lowest);
                _add_small(&r->radius, r->radius, _zero(rest) ? 1 : 2);
                r->negative = (a.negative != b.negative) && !_zero(r->magnitude);
                return true;
            }

            // r = sqrt(a) at F; false when a's ball reaches zero or below; r is not a.
            bool _ball_square_root(ball_t *r, const ball_t &a, uint32_t fraction)
            {
                if (a.negative || !_ball_signed(a))
                {
                    return false;
                }
                static thread_local natural_t shifted;
                static thread_local natural_t low;
                static thread_local natural_t numerator;
                static thread_local natural_t rest;
                _shift_left(&shifted, a.magnitude, fraction);
                _square_root(&r->magnitude, shifted);
                // sqrt(a) - sqrt(a - ra) <= ra / (2 sqrt(a - ra)): in units, ra 2^F / (2 s_low), s_low = isqrt((m - ra)
                // 2^F); the floor of the square root adds a unit, and above the root's own floor another.
                _subtract(&low, a.magnitude, a.radius);
                _shift_left(&low, low, fraction);
                _square_root(&shifted, low);
                if (_zero(shifted))
                {
                    return false;
                }
                _shift_left(&numerator, a.radius, fraction);
                _shift_left(&shifted, shifted, 1);
                _divide(&r->radius, &rest, numerator, shifted);
                _add_small(&r->radius, r->radius, 2);
                r->negative = false;
                return true;
            }

            // ---- Formats and rounding ----------------------------------------------------------------------------
            struct layout_t
            {
                uint32_t precision; // significand bits, the hidden one counted
                int32_t lowest;     // the least normal exponent
                int32_t highest;    // the greatest exponent
                uint32_t width;
            };

            layout_t _layout(format_t format)
            {
                return format == format_t::float32 ? layout_t{24, -126, 127, 32} : layout_t{53, -1022, 1023, 64};
            }

            uint64_t _sign_bit(format_t format)
            {
                return uint64_t{1} << (_layout(format).width - 1);
            }

            uint64_t _infinity(format_t format)
            {
                return format == format_t::float32 ? 0x7F800000u : 0x7FF0000000000000u;
            }

            uint64_t _nan(format_t format)
            {
                return format == format_t::float32 ? 0x7FC00000u : 0x7FF8000000000000u;
            }

            // A value of the format, decoded: ±n * 2^exponent, or a NaN, an infinity or a zero.
            struct decoded_t
            {
                bool negative;
                bool nan;
                bool infinite;
                bool zero;
                uint64_t significand; // n, odd or the format's own when exact
                int64_t exponent;
            };

            decoded_t _decode(format_t format, uint64_t bits)
            {
                layout_t layout = _layout(format);
                uint32_t fraction_bits = layout.precision - 1;
                uint32_t exponent_bits = layout.width - layout.precision;
                uint64_t fraction = bits & ((uint64_t{1} << fraction_bits) - 1);
                uint64_t field = (bits >> fraction_bits) & ((uint64_t{1} << exponent_bits) - 1);
                decoded_t value = {};
                value.negative = (bits & _sign_bit(format)) != 0;
                if (field == (uint64_t{1} << exponent_bits) - 1)
                {
                    value.nan = fraction != 0;
                    value.infinite = fraction == 0;
                    return value;
                }
                if (field == 0 && fraction == 0)
                {
                    value.zero = true;
                    return value;
                }
                int64_t bias = layout.highest;
                value.significand = field == 0 ? fraction : fraction | (uint64_t{1} << fraction_bits);
                value.exponent = (field == 0 ? 1 - bias : static_cast<int64_t>(field) - bias) - fraction_bits;
                while ((value.significand & 1) == 0)
                {
                    value.significand >>= 1;
                    value.exponent++;
                }
                return value;
            }

            // The exponent of a decoded nonzero finite value's leading bit: 2^e <= |x| < 2^(e+1).
            int64_t _leading(const decoded_t &value)
            {
                return value.exponent + 63 - __builtin_clzll(value.significand);
            }

            // Whether any of a's lowest `count` bits is set.
            bool _any_below(const natural_t &a, uint32_t count)
            {
                uint32_t words = count / 64;
                for (uint32_t index = 0; index < words && index < a.count; index++)
                {
                    if (a.words[index] != 0)
                    {
                        return true;
                    }
                }
                return words < a.count && count % 64 != 0 && (a.words[words] & ((uint64_t{1} << (count % 64)) - 1)) != 0;
            }

            // The bits of ±n * 2^exponent rounded to the format by `mode` (n zero: the zero of the sign).
            uint64_t _round(format_t format, const natural_t &n, bool negative, int64_t exponent, mode_t mode)
            {
                layout_t layout = _layout(format);
                uint64_t sign = negative ? _sign_bit(format) : 0;
                uint64_t largest = _infinity(format) - 1;
                if (_zero(n))
                {
                    return sign;
                }
                int64_t leading = exponent + static_cast<int64_t>(_bits(n)) - 1;
                if (leading > layout.highest)
                {
                    return sign | (mode == mode_t::toward_zero ? largest : _infinity(format));
                }
                // The unit in the last place kept: 2^(max(leading, lowest) - precision + 1).
                int64_t unit = (leading > layout.lowest ? leading : layout.lowest) - static_cast<int64_t>(layout.precision) + 1;
                uint64_t q = 0;
                bool inexact = false;
                bool above_half = false;
                bool at_half = false;
                if (unit <= exponent)
                {
                    q = n.words[0] << (exponent - unit); // n holds at most `precision` bits here
                }
                else
                {
                    uint64_t shift = static_cast<uint64_t>(unit - exponent);
                    if (shift > _bits(n))
                    {
                        // Below half a unit (the leading bit is under the half's place): q 0, inexact.
                        inexact = true;
                    }
                    else
                    {
                        uint32_t dropped = static_cast<uint32_t>(shift);
                        bool half = _bit(n, dropped - 1);
                        bool below = _any_below(n, dropped - 1);
                        static thread_local natural_t kept;
                        _shift_right(&kept, n, dropped);
                        q = kept.count == 0 ? 0 : kept.words[0];
                        inexact = half || below;
                        at_half = half && !below;
                        above_half = half && below;
                    }
                }
                bool up = false;
                if (inexact)
                {
                    up = mode == mode_t::nearest ? (above_half || (at_half && (q & 1) != 0)) : mode == mode_t::away_from_zero;
                }
                q += up ? 1 : 0;
                if (q == (uint64_t{1} << layout.precision))
                {
                    q >>= 1;
                    unit++;
                }
                uint64_t hidden = uint64_t{1} << (layout.precision - 1);
                int64_t bias = layout.highest;
                if (q >= hidden)
                {
                    int64_t field = unit + static_cast<int64_t>(layout.precision) - 1 + bias;
                    if (field >= 2 * bias + 1)
                    {
                        return sign | (mode == mode_t::toward_zero ? largest : _infinity(format));
                    }
                    return sign | (static_cast<uint64_t>(field) << (layout.precision - 1)) | (q - hidden);
                }
                return sign | q;
            }

            // ---- Series and constants ----------------------------------------------------------------------------
            // A ball's magnitude and radius together at most one unit: a series' term small enough to stop at.
            bool _at_most_unit(const ball_t &a)
            {
                if (a.magnitude.count > 1 || a.radius.count > 1)
                {
                    return false;
                }
                uint64_t m = a.magnitude.count == 0 ? 0 : a.magnitude.words[0];
                uint64_t r = a.radius.count == 0 ? 0 : a.radius.words[0];
                return m <= 1 && r <= 1 && m + r <= 1;
            }

            void _widen(ball_t *a, uint64_t units)
            {
                _add_small(&a->radius, a->radius, units);
            }

            // atan(1/n) (or atanh(1/n) when `hyperbolic`) at F: sum of (∓)1 / ((2k + 1) n^(2k + 1)). The atan series
            // alternates with falling terms, so its tail is under the first term left; atanh's terms fall by n^2 or
            // more, so its tail is under twice it.
            void _arc_of_inverse(ball_t *r, uint64_t n, bool hyperbolic, uint32_t fraction)
            {
                ball_t power;
                ball_t term;
                _ball_set(&power, 1, fraction);
                _ball_divide_small(&power, power, n);
                _ball_set(r, 0, fraction);
                for (uint64_t k = 0;; k++)
                {
                    _ball_divide_small(&term, power, 2 * k + 1);
                    _ball_add(r, *r, term, !hyperbolic && (k % 2) == 1);
                    _ball_divide_small(&power, power, n);
                    _ball_divide_small(&power, power, n);
                    if (_at_most_unit(power))
                    {
                        _widen(r, 3);
                        return;
                    }
                }
            }

            // pi, ln 2 or ln 10 (which 0, 1, 2) at F, by Machin's formula, 2 atanh(1/3), 3 ln 2 + 2 atanh(1/9), each
            // series 16 bits past F and scaled down.
            void _constant_fresh(ball_t *r, uint32_t which, uint32_t fraction)
            {
                uint32_t guarded = fraction + 16;
                ball_t a;
                ball_t b;
                if (which == 0)
                {
                    _arc_of_inverse(&a, 5, false, guarded);
                    _arc_of_inverse(&b, 239, false, guarded);
                    _ball_multiply_small(&a, a, 16);
                    _ball_multiply_small(&b, b, 4);
                    _ball_add(r, a, b, true);
                }
                else
                {
                    _arc_of_inverse(&a, 3, true, guarded);
                    _ball_multiply_small(r, a, 2);
                    if (which == 2)
                    {
                        _ball_multiply_small(r, *r, 3);
                        _arc_of_inverse(&b, 9, true, guarded);
                        _ball_multiply_small(&b, b, 2);
                        _ball_add(r, *r, b, false);
                    }
                }
                _ball_scale(r, *r, -16);
            }
        } // namespace

        struct context_t
        {
            ball_t constants[3];
            uint32_t fractions[3]; // each constant's F, 0 for none yet
            ball_t eighths[9];     // atan(k/8), k 0 to 8, for atan's reduction
            uint32_t eighths_fraction;
        };

        namespace
        {
            // The constant at F: the context's, scaled down, or a fresh one (at twice the last F asked, at least).
            void _constant(context_t *context, ball_t *r, uint32_t which, uint32_t fraction)
            {
                if (context->fractions[which] < fraction)
                {
                    uint32_t at = context->fractions[which] * 2 > fraction ? context->fractions[which] * 2 : fraction;
                    _constant_fresh(&context->constants[which], which, at);
                    context->fractions[which] = at;
                }
                _ball_scale(r, context->constants[which], -static_cast<int64_t>(context->fractions[which] - fraction));
            }

            // ---- The functions' cores, on balls at F -------------------------------------------------------------
            // An approximation of a ball's middle, to choose a reduction's integer.
            double _approximate(const ball_t &a, uint32_t fraction)
            {
                uint32_t bits = _bits(a.magnitude);
                if (bits == 0)
                {
                    return 0.0;
                }
                static thread_local natural_t top;
                uint32_t dropped = bits > 64 ? bits - 64 : 0;
                _shift_right(&top, a.magnitude, dropped);
                double value = static_cast<double>(top.words[0]);
                int64_t exponent = static_cast<int64_t>(dropped) - fraction;
                for (; exponent > 0; exponent--)
                {
                    value *= 2.0;
                }
                for (; exponent < 0; exponent++)
                {
                    value *= 0.5;
                }
                return a.negative ? -value : value;
            }

            // exp(x) = v 2^scale, x's middle under 2^12 in magnitude: k = round(x / ln 2), r = x - k ln 2, Taylor's
            // series of r; the tail, |r| < 1/2 once k is taken, under the last term.
            void _exp(context_t *context, ball_t *v, int64_t *scale, const ball_t &x, uint32_t fraction)
            {
                double approximate = _approximate(x, fraction) / 0.6931471805599453;
                int64_t k = static_cast<int64_t>(approximate < 0 ? approximate - 0.5 : approximate + 0.5);
                ball_t r;
                ball_t ln2;
                _constant(context, &ln2, 1, fraction);
                _ball_multiply_small(&ln2, ln2, static_cast<uint64_t>(k < 0 ? -k : k));
                _ball_add(&r, x, ln2, k > 0);
                ball_t term;
                ball_t next;
                _ball_set(v, 1, fraction);
                _ball_set(&term, 1, fraction);
                for (uint64_t n = 1;; n++)
                {
                    _ball_multiply(&next, term, r, fraction);
                    _ball_divide_small(&term, next, n);
                    _ball_add(v, *v, term, false);
                    if (_at_most_unit(term))
                    {
                        _widen(v, 2);
                        break;
                    }
                }
                *scale = k;
            }

            // log(m 2^e) for m 2^e > 0 given exactly as n 2^exponent: m in [3/4, 3/2), z = (m - 1) / (m + 1),
            // |z| <= 1/5, 2 atanh(z) + e ln 2; the atanh series' terms fall by z^2 <= 1/25, so its tail is under twice
            // the last.
            bool _log(context_t *context, ball_t *v, const natural_t &n, int64_t exponent, uint32_t fraction)
            {
                int64_t e = exponent + static_cast<int64_t>(_bits(n)) - 1;
                // m >= 3/2 when n's two leading bits are set.
                if (_bits(n) >= 2 && _bit(n, _bits(n) - 2))
                {
                    e++;
                }
                ball_t m;
                ball_t one;
                ball_t numerator;
                ball_t denominator;
                ball_t z;
                _ball_dyadic(&m, n, false, exponent - e, fraction);
                _ball_set(&one, 1, fraction);
                _ball_add(&numerator, m, one, true);
                _ball_add(&denominator, m, one, false);
                if (!_ball_divide(&z, numerator, denominator, fraction))
                {
                    return false;
                }
                ball_t square;
                ball_t power;
                ball_t term;
                ball_t next;
                _ball_multiply(&square, z, z, fraction);
                _ball_copy(&power, z);
                _ball_set(v, 0, fraction);
                for (uint64_t k = 0;; k++)
                {
                    _ball_divide_small(&term, power, 2 * k + 1);
                    _ball_add(v, *v, term, false);
                    _ball_multiply(&next, power, square, fraction);
                    _ball_copy(&power, next);
                    if (_at_most_unit(power))
                    {
                        _widen(v, 3);
                        break;
                    }
                }
                _ball_multiply_small(v, *v, 2);
                if (e != 0)
                {
                    ball_t ln2;
                    _constant(context, &ln2, 1, fraction);
                    _ball_multiply_small(&ln2, ln2, static_cast<uint64_t>(e < 0 ? -e : e));
                    _ball_add(v, *v, ln2, e < 0);
                }
                return true;
            }

            // sin(r) or cos(r) by Taylor's series, |r| under 1: alternating with falling terms, its tail under the
            // first term left.
            void _sin_cos(ball_t *v, const ball_t &r, bool cosine, uint32_t fraction)
            {
                ball_t square;
                ball_t term;
                ball_t next;
                _ball_multiply(&square, r, r, fraction);
                if (cosine)
                {
                    _ball_set(&term, 1, fraction);
                }
                else
                {
                    _ball_copy(&term, r);
                }
                _ball_copy(v, term);
                for (uint64_t k = cosine ? 1 : 2;; k += 2)
                {
                    _ball_multiply(&next, term, square, fraction);
                    _ball_divide_small(&term, next, k * (k + 1));
                    _ball_add(v, *v, term, ((k / 2) % 2) == (cosine ? 0u : 1u));
                    if (_at_most_unit(term))
                    {
                        _widen(v, 2);
                        return;
                    }
                }
            }

            // atan's alternating series on u, |u| under 1/4: its tail under the first term left.
            void _atan_series(ball_t *v, const ball_t &u, uint32_t fraction)
            {
                ball_t square;
                ball_t power;
                ball_t term;
                ball_t next;
                _ball_multiply(&square, u, u, fraction);
                _ball_copy(&power, u);
                _ball_set(v, 0, fraction);
                for (uint64_t k = 0;; k++)
                {
                    _ball_divide_small(&term, power, 2 * k + 1);
                    _ball_add(v, *v, term, (k % 2) == 1);
                    _ball_multiply(&next, power, square, fraction);
                    _ball_copy(&power, next);
                    if (_at_most_unit(power))
                    {
                        _widen(v, 2);
                        return;
                    }
                }
            }

            // atan(u) for |u| <= 1 by halving twice, u / (1 + sqrt(1 + u^2)), so |u| <= tan(pi/16) < 0.2, then the
            // series, the result times 4: the table's own way, apart from the reduction it serves.
            bool _atan_halving(ball_t *v, const ball_t &t, uint32_t fraction)
            {
                ball_t one;
                ball_t u;
                ball_t square;
                ball_t root;
                ball_t denominator;
                ball_t halved;
                _ball_set(&one, 1, fraction);
                _ball_copy(&u, t);
                for (uint32_t halving = 0; halving < 2; halving++)
                {
                    _ball_multiply(&square, u, u, fraction);
                    _ball_add(&square, square, one, false);
                    if (!_ball_square_root(&root, square, fraction))
                    {
                        return false;
                    }
                    _ball_add(&denominator, root, one, false);
                    if (!_ball_divide(&halved, u, denominator, fraction))
                    {
                        return false;
                    }
                    _ball_copy(&u, halved);
                }
                _atan_series(v, u, fraction);
                _ball_multiply_small(v, *v, 4);
                return true;
            }

            // atan(k/8) at F from the context's table (made at twice the last F asked, at least, by halving).
            bool _eighth(context_t *context, ball_t *r, uint64_t k, uint32_t fraction)
            {
                if (context->eighths_fraction < fraction)
                {
                    uint32_t at = context->eighths_fraction * 2 > fraction ? context->eighths_fraction * 2 : fraction;
                    for (uint64_t index = 0; index <= 8; index++)
                    {
                        ball_t c;
                        _ball_set(&c, index, at);
                        _ball_scale(&c, c, -3);
                        if (!_atan_halving(&context->eighths[index], c, at))
                        {
                            return false;
                        }
                    }
                    context->eighths_fraction = at;
                }
                _ball_scale(r, context->eighths[k], -static_cast<int64_t>(context->eighths_fraction - fraction));
                return true;
            }

            // atan(t) at F: for |t| > 1, pi/2 - atan(1/t) with t's sign; then with c = k/8 nearest |u|, atan(c) +
            // atan(w), w = (|u| - c) / (1 + |u| c), |w| <= 1/16, by the series; u's sign last.
            bool _atan(context_t *context, ball_t *v, const ball_t &t, uint32_t fraction)
            {
                ball_t one;
                ball_t u;
                _ball_set(&one, 1, fraction);
                bool inverted = _compare(t.magnitude, one.magnitude) > 0;
                if (inverted)
                {
                    if (!_ball_divide(&u, one, t, fraction))
                    {
                        return false;
                    }
                }
                else
                {
                    _ball_copy(&u, t);
                }
                bool negative = u.negative;
                u.negative = false;
                // k = round(8 |u|), at most 8.
                static thread_local natural_t eight_times;
                static thread_local natural_t half;
                _shift_left(&eight_times, u.magnitude, 3);
                _set(&half, 1);
                _shift_left(&half, half, fraction - 1);
                _add(&eight_times, eight_times, half);
                _shift_right(&eight_times, eight_times, fraction);
                uint64_t k = eight_times.count == 0 ? 0 : (eight_times.count > 1 || eight_times.words[0] > 8 ? 8 : eight_times.words[0]);
                if (k == 0)
                {
                    _atan_series(v, u, fraction);
                }
                else
                {
                    ball_t c;
                    ball_t numerator;
                    ball_t denominator;
                    ball_t w;
                    ball_t tail;
                    _ball_set(&c, k, fraction);
                    _ball_scale(&c, c, -3);
                    _ball_add(&numerator, u, c, true);
                    _ball_multiply_small(&denominator, u, k);
                    _ball_scale(&denominator, denominator, -3);
                    _ball_add(&denominator, denominator, one, false);
                    if (!_ball_divide(&w, numerator, denominator, fraction) || !_eighth(context, v, k, fraction))
                    {
                        return false;
                    }
                    _atan_series(&tail, w, fraction);
                    _ball_add(v, *v, tail, false);
                }
                v->negative = negative && !_zero(v->magnitude);
                if (inverted)
                {
                    ball_t half_pi;
                    _constant(context, &half_pi, 0, fraction);
                    _ball_scale(&half_pi, half_pi, -1);
                    half_pi.negative = t.negative;
                    _ball_add(v, half_pi, *v, true);
                }
                return true;
            }

            // ---- Deciding --------------------------------------------------------------------------------------
            // A rest asked (evaluate_rest, constant_rest, 09-3): while active, a decision rounds f - high to the
            // nearest float64 in f's place, and says it answered, so a special value's rest is formed by the caller.
            struct rest_request_t
            {
                bool active;
                bool answered;
                uint64_t high;
                int32_t scale; // the rest given times 2^scale, so a subnormal's is not cut to whole units
            };
            thread_local rest_request_t _rest_request = {false, false, 0, 0};

            bool _decide_value(format_t format, mode_t mode, const ball_t &v, int64_t scale, uint32_t fraction, uint64_t *bits);

            // The rest's decision: the ball of v 2^scale less the float64 `high`, exact (high a dyadic at F's grid or
            // finer is subtracted at a fraction that holds it), rounded to the nearest float64.
            bool _decide_rest(const ball_t &v, int64_t scale, uint32_t fraction, uint64_t *bits)
            {
                decoded_t high = _decode(format_t::float64, _rest_request.high);
                _rest_request.answered = true;
                ball_t part;
                ball_t rest;
                uint32_t at = fraction + 1200; // high's lowest bit is at least 2^-1074; v's scale is under 2^12
                ball_t widened;
                _ball_scale(&widened, v, 1200); // exact: the same value at F + 1200
                if (high.zero)
                {
                    return _decide_value(format_t::float64, mode_t::nearest, widened, scale + _rest_request.scale, at, bits);
                }
                natural_t n;
                _set(&n, high.significand);
                _ball_dyadic(&part, n, high.negative, high.exponent - scale, at);
                _ball_add(&rest, widened, part, true);
                return _decide_value(format_t::float64, mode_t::nearest, rest, scale + _rest_request.scale, at, bits);
            }

            // The bits of v 2^scale (v at F) rounded by `mode` when both ends of its ball round alike; a rest's while
            // one is asked.
            bool _decide(format_t format, mode_t mode, const ball_t &v, int64_t scale, uint32_t fraction, uint64_t *bits)
            {
                if (_rest_request.active)
                {
                    return _decide_rest(v, scale, fraction, bits);
                }
                return _decide_value(format, mode, v, scale, fraction, bits);
            }

            bool _decide_value(format_t format, mode_t mode, const ball_t &v, int64_t scale, uint32_t fraction, uint64_t *bits)
            {
                if (!_ball_signed(v))
                {
                    return false;
                }
                static thread_local natural_t low;
                static thread_local natural_t high;
                _subtract(&low, v.magnitude, v.radius);
                _add(&high, v.magnitude, v.radius);
                int64_t exponent = scale - static_cast<int64_t>(fraction);
                uint64_t low_bits = _round(format, low, v.negative, exponent, mode);
                uint64_t high_bits = _round(format, high, v.negative, exponent, mode);
                *bits = low_bits;
                return low_bits == high_bits;
            }

            outcome_t _exact(uint64_t bits)
            {
                return outcome_t{bits, 0, true};
            }

            // The rounding of an exact ±n 2^exponent; while a rest is asked, the rest of it, exactly.
            outcome_t _exact_dyadic(format_t format, mode_t mode, const natural_t &n, bool negative, int64_t exponent)
            {
                if (_rest_request.active)
                {
                    ball_t value;
                    _ball_dyadic(&value, n, negative, exponent, 2400); // exact: every exponent here is above -2400
                    uint64_t bits = 0;
                    _decide_rest(value, 0, 2400, &bits);
                    return _exact(bits);
                }
                return _exact(_round(format, n, negative, exponent, mode));
            }

            outcome_t _exact_integer(format_t format, mode_t mode, int64_t value)
            {
                natural_t n;
                _set(&n, static_cast<uint64_t>(value < 0 ? -value : value));
                return _exact_dyadic(format, mode, n, value < 0, 0);
            }

            // Whether a decoded finite value is an integer, and whether an odd one.
            bool _integer(const decoded_t &value)
            {
                return value.zero || value.exponent >= 0;
            }

            bool _odd_integer(const decoded_t &value)
            {
                return !value.zero && value.exponent == 0;
            }

            // ---- Each function's ball at F -----------------------------------------------------------------------
            // The ball of a decoded finite value at F (exact once F reaches its fraction bits).
            void _ball_of(ball_t *r, const decoded_t &value, uint32_t fraction)
            {
                natural_t n;
                _set(&n, value.significand);
                _ball_dyadic(r, n, value.negative, value.exponent, fraction);
            }

            // |a| against |b|, each finite and nonzero: -1, 0 or 1.
            int _magnitude_compare(const decoded_t &a, const decoded_t &b)
            {
                int64_t difference = _leading(a) - _leading(b);
                if (difference != 0)
                {
                    return difference < 0 ? -1 : 1;
                }
                uint64_t a_top = a.significand << __builtin_clzll(a.significand);
                uint64_t b_top = b.significand << __builtin_clzll(b.significand);
                return a_top == b_top ? 0 : (a_top < b_top ? -1 : 1);
            }

            // pi/2 times `multiple`, with a sign, at F.
            void _half_pis(context_t *context, ball_t *r, uint64_t multiple, bool negative, uint32_t fraction)
            {
                _constant(context, r, 0, fraction);
                _ball_multiply_small(r, *r, multiple);
                _ball_scale(r, *r, -1);
                r->negative = negative && !_zero(r->magnitude);
            }

            // r = |x| - k pi/2 at F, k = round(|x| / (pi/2)) at F + |x|'s exponent + 8 (any integer near the quotient
            // keeps |r| under 1), and k's quadrant.
            bool _reduce(context_t *context, ball_t *r, uint32_t *quadrant, const decoded_t &positive, int64_t leading, uint32_t fraction)
            {
                uint32_t reduced = fraction + static_cast<uint32_t>(leading > 0 ? leading : 0) + 8;
                ball_t magnitude;
                _ball_of(&magnitude, positive, reduced);
                ball_t half_pi;
                ball_t quotient;
                _half_pis(context, &half_pi, 1, false, reduced);
                if (!_ball_divide(&quotient, magnitude, half_pi, reduced))
                {
                    return false;
                }
                natural_t k;
                static thread_local natural_t half;
                _set(&half, 1);
                _shift_left(&half, half, reduced - 1);
                _add(&k, quotient.magnitude, half);
                _shift_right(&k, k, reduced);
                ball_t multiple;
                _multiply(&multiple.magnitude, k, half_pi.magnitude);
                _multiply(&multiple.radius, k, half_pi.radius);
                multiple.negative = false;
                _ball_add(r, magnitude, multiple, true);
                _ball_scale(r, *r, -static_cast<int64_t>(reduced - fraction));
                *quadrant = k.count == 0 ? 0 : static_cast<uint32_t>(k.words[0] & 3);
                return true;
            }

            // sin, cos or tan of a finite nonzero x: k = round(|x| / (pi/2)) at F + |x|'s exponent + 8, r = |x| -
            // k pi/2 there, then the series at F on r, by k's quadrant.
            bool _trigonometric(context_t *context, function_t function, const decoded_t &x, uint32_t fraction, ball_t *v)
            {
                int64_t leading = _leading(x);
                decoded_t positive = x;
                positive.negative = false;
                ball_t r;
                uint32_t quadrant = 0;
                if (leading < -1)
                {
                    // |x| < 1/2: k is 0, r is |x|.
                    _ball_of(&r, positive, fraction);
                }
                else if (!_reduce(context, &r, &quadrant, positive, leading, fraction))
                {
                    return false;
                }
                ball_t sine;
                ball_t cosine;
                bool sine_of = function == function_t::sin ? (quadrant % 2) == 0 : (quadrant % 2) == 1;
                if (function == function_t::tan || sine_of)
                {
                    _sin_cos(&sine, r, false, fraction);
                }
                if (function == function_t::tan || !sine_of)
                {
                    _sin_cos(&cosine, r, true, fraction);
                }
                if (function == function_t::tan)
                {
                    bool done = (quadrant % 2) == 0 ? _ball_divide(v, sine, cosine, fraction) : _ball_divide(v, cosine, sine, fraction);
                    if (!done)
                    {
                        return false;
                    }
                    if ((quadrant % 2) == 1)
                    {
                        v->negative = !v->negative && !_zero(v->magnitude);
                    }
                    v->negative = (v->negative != x.negative) && !_zero(v->magnitude);
                    return true;
                }
                // sin: q 0 sin r, 1 cos r, 2 -sin r, 3 -cos r; cos: q 0 cos r, 1 -sin r, 2 -cos r, 3 sin r.
                bool negated = function == function_t::sin ? quadrant >= 2 : (quadrant == 1 || quadrant == 2);
                _ball_copy(v, sine_of ? sine : cosine);
                if (negated)
                {
                    v->negative = !v->negative && !_zero(v->magnitude);
                }
                if (function == function_t::sin && x.negative)
                {
                    v->negative = !v->negative && !_zero(v->magnitude);
                }
                return true;
            }

            // A finite nonzero x's function at F as v 2^scale; false when F does not suffice.
            bool _attempt(context_t *context, function_t function, const decoded_t &x, const decoded_t &y, uint32_t fraction,
                          ball_t *v, int64_t *scale)
            {
                *scale = 0;
                ball_t a;
                ball_t b;
                ball_t c;
                natural_t n;
                switch (function)
                {
                case function_t::sqrt:
                {
                    // x = n 2^exponent with the exponent made even, sqrt(n 2^(exponent - 2s)) 2^s, n's ball near 1.
                    int64_t exponent = x.exponent;
                    _set(&n, x.significand);
                    if ((exponent % 2) != 0)
                    {
                        _shift_left(&n, n, 1);
                        exponent--;
                    }
                    int64_t half = (exponent + static_cast<int64_t>(_bits(n))) / 2;
                    _ball_dyadic(&a, n, false, exponent - 2 * half, fraction);
                    *scale = half;
                    return _ball_square_root(v, a, fraction);
                }
                case function_t::sin:
                case function_t::cos:
                case function_t::tan:
                    return _trigonometric(context, function, x, fraction, v);
                case function_t::asin:
                {
                    // atan(x / sqrt(1 - x^2)), |x| < 1; at ±1, ±pi/2.
                    if (x.significand == 1 && x.exponent == 0)
                    {
                        _half_pis(context, v, 1, x.negative, fraction);
                        return true;
                    }
                    _ball_of(&a, x, fraction);
                    _ball_multiply(&b, a, a, fraction);
                    _ball_set(&c, 1, fraction);
                    _ball_add(&c, c, b, true);
                    if (!_ball_square_root(&b, c, fraction) || !_ball_divide(&c, a, b, fraction))
                    {
                        return false;
                    }
                    return _atan(context, v, c, fraction);
                }
                case function_t::acos:
                {
                    // 2 atan(sqrt((1 - x) / (1 + x))), -1 < x < 1; at -1, pi.
                    if (x.negative && x.significand == 1 && x.exponent == 0)
                    {
                        _half_pis(context, v, 2, false, fraction);
                        return true;
                    }
                    _ball_of(&a, x, fraction);
                    _ball_set(&b, 1, fraction);
                    _ball_add(&c, b, a, true);
                    _ball_add(&b, b, a, false);
                    if (!_ball_divide(&a, c, b, fraction) || !_ball_square_root(&b, a, fraction) || !_atan(context, v, b, fraction))
                    {
                        return false;
                    }
                    _ball_multiply_small(v, *v, 2);
                    return true;
                }
                case function_t::atan:
                    _ball_of(&a, x, fraction);
                    return _atan(context, v, a, fraction);
                case function_t::exp:
                    _ball_of(&a, x, fraction);
                    _exp(context, v, scale, a, fraction);
                    return true;
                case function_t::exp2:
                    _ball_of(&a, x, fraction);
                    _constant(context, &b, 1, fraction);
                    _ball_multiply(&c, a, b, fraction);
                    _exp(context, v, scale, c, fraction);
                    return true;
                case function_t::log:
                case function_t::log2:
                case function_t::log10:
                    _set(&n, x.significand);
                    if (!_log(context, &a, n, x.exponent, fraction))
                    {
                        return false;
                    }
                    if (function == function_t::log)
                    {
                        _ball_copy(v, a);
                        return true;
                    }
                    _constant(context, &b, function == function_t::log2 ? 1 : 2, fraction);
                    return _ball_divide(v, a, b, fraction);
                case function_t::atan2:
                {
                    // theta = atan(|x| / |y|) for |x| <= |y| (x the first argument, y the second), else pi/2 -
                    // atan(|y| / |x|); then y > 0 keeps theta, y < 0 takes pi - theta; x's sign last.
                    bool x_smaller = _magnitude_compare(x, y) <= 0;
                    const decoded_t &top = x_smaller ? x : y;
                    const decoded_t &bottom = x_smaller ? y : x;
                    // |top| / |bottom| = (top.n / bottom.n) 2^(top.e - bottom.e), at F.
                    _set(&n, top.significand);
                    _ball_dyadic(&a, n, false, top.exponent - bottom.exponent, fraction);
                    _ball_divide_small(&a, a, bottom.significand);
                    if (!_atan(context, &b, a, fraction))
                    {
                        return false;
                    }
                    if (!x_smaller)
                    {
                        _half_pis(context, &c, 1, false, fraction);
                        _ball_add(&b, c, b, true);
                    }
                    if (y.negative)
                    {
                        _half_pis(context, &c, 2, false, fraction);
                        _ball_add(&b, c, b, true);
                    }
                    _ball_copy(v, b);
                    v->negative = x.negative && !_zero(v->magnitude);
                    return true;
                }
                case function_t::pow:
                {
                    // exp(y log |x|), the sign settled by the caller; y log |x| past 2^12 in magnitude is the
                    // caller's, decided before.
                    _set(&n, x.significand);
                    if (!_log(context, &a, n, x.exponent, fraction))
                    {
                        return false;
                    }
                    _ball_of(&b, y, fraction);
                    _ball_multiply(&c, a, b, fraction);
                    _exp(context, v, scale, c, fraction);
                    return true;
                }
                }
                return false;
            }

            // ---- Exact cases and the raising --------------------------------------------------------------------
            // A result rounded from 2^power with a sign: past 2^±6000 it is an overflow or an underflow alike.
            outcome_t _power_of_two(format_t format, mode_t mode, int64_t power, bool negative)
            {
                natural_t one;
                _set(&one, 1);
                int64_t clamped = power > 6000 ? 6000 : (power < -6000 ? -6000 : power);
                return _exact_dyadic(format, mode, one, negative, clamped);
            }

            // pow's exact results (Lauter and Lefèvre's characterization), |x| finite, nonzero and not 1, y finite,
            // nonzero: true with `out` set when x^y is exact and could be a rounding boundary, false when it is no
            // boundary of the format (left to the evaluation, whose ball then always decides).
            bool _pow_exact(format_t format, mode_t mode, const decoded_t &x, const decoded_t &y, bool negative, outcome_t *out)
            {
                uint64_t n = x.significand;
                int64_t e = x.exponent;
                // y = s 2^t: a root of order 2^-t first when t < 0, x a 2^-t-th power or the result irrational.
                for (int64_t t = y.exponent; t < 0; t++)
                {
                    if ((e % 2) != 0)
                    {
                        return false;
                    }
                    uint64_t root = 0;
                    for (uint64_t bit = uint64_t{1} << 31; bit != 0; bit >>= 1)
                    {
                        if ((root | bit) * (root | bit) <= n)
                        {
                            root |= bit;
                        }
                    }
                    if (root * root != n)
                    {
                        return false;
                    }
                    n = root;
                    e /= 2;
                }
                // Now x^y = (n 2^e)^P, P = s 2^max(t, 0), an integer.
                bool positive_power = !y.negative;
                int64_t shift = y.exponent > 0 ? y.exponent : 0;
                if (n == 1 && e == 0)
                {
                    *out = _power_of_two(format, mode, 0, negative); // |x| 1: x = -1 with an integer y
                    return true;
                }
                if (n == 1)
                {
                    // 2^(e P), e nonzero: past 2^40, P's size decides alone (e is under 2^11 in magnitude).
                    if (64 - static_cast<int64_t>(__builtin_clzll(y.significand)) + shift > 40)
                    {
                        *out = _power_of_two(format, mode, (e > 0) == positive_power ? 6000 : -6000, negative);
                        return true;
                    }
                    int64_t p = static_cast<int64_t>(y.significand << shift);
                    *out = _power_of_two(format, mode, (positive_power ? e : -e) * p, negative);
                    return true;
                }
                // n odd and over 1: n^P has more than P significant bits, so past precision + 1 it is no boundary;
                // a negative P gives no dyadic value at all.
                if (!positive_power || shift > 7 || (y.significand << shift) > _layout(format).precision + 1)
                {
                    return false;
                }
                uint64_t p = y.significand << shift;
                natural_t power;
                natural_t step;
                _set(&power, 1);
                for (uint64_t index = 0; index < p; index++)
                {
                    _multiply_small(&step, power, n);
                    _copy(&power, step);
                }
                if (_bits(power) > _layout(format).precision + 1)
                {
                    return false;
                }
                *out = _exact_dyadic(format, mode, power, negative, e * static_cast<int64_t>(p));
                return true;
            }

            // log |x| for a finite nonzero x, as a double, to judge pow's size.
            double _log_approximately(const decoded_t &x)
            {
                double fraction = static_cast<double>(x.significand); // under 2^53, exact
                while (fraction >= 2.0)
                {
                    fraction *= 0.5;
                }
                return (static_cast<double>(_leading(x)) + log2(fraction)) * 0.6931471805599453;
            }

            // The raising: the attempt at F, then 2F, to the ceiling.
            outcome_t _raise(context_t *context, function_t function, format_t format, mode_t mode, const decoded_t &x,
                             const decoded_t &y, uint32_t fraction, uint32_t quarters, bool negative)
            {
                ball_t v;
                int64_t scale = 0;
                for (uint32_t at = fraction; at <= MOST_FRACTION_BITS; at *= 2)
                {
                    bool made = false;
                    if (quarters != 0)
                    {
                        // A special value that is a multiple of pi/4: k pi/2, halved.
                        _half_pis(context, &v, quarters, negative, at);
                        _ball_scale(&v, v, -1);
                        made = true;
                    }
                    else
                    {
                        made = _attempt(context, function, x, y, at, &v, &scale);
                        if (made && function == function_t::pow && negative)
                        {
                            v.negative = !_zero(v.magnitude);
                        }
                    }
                    uint64_t bits = 0;
                    if (made && _decide(format, mode, v, scale, at, &bits))
                    {
                        return outcome_t{bits, at, true};
                    }
                }
                return outcome_t{_nan(format), MOST_FRACTION_BITS, false};
            }

            // A special or exact float64 result's rest: one IEEE subtraction of two float64 values, rounded once to
            // nearest (the library's float environment); a non-finite result has none.
            outcome_t _rest_of_special(outcome_t outcome, uint64_t high)
            {
                decoded_t value = _decode(format_t::float64, outcome.bits);
                if (!outcome.decided || value.nan || value.infinite)
                {
                    return outcome_t{_nan(format_t::float64), outcome.fraction_bits, false};
                }
                double a = 0.0;
                double b = 0.0;
                memcpy(&a, &outcome.bits, sizeof(a));
                memcpy(&b, &high, sizeof(b));
                double rest = a - b; // exact (Sterbenz) wherever a rest is asked of a value next to its result
                for (int32_t step = 0; step < (_rest_request.scale < 0 ? -_rest_request.scale : _rest_request.scale); step++)
                {
                    rest = _rest_request.scale < 0 ? rest * 0.5 : rest * 2.0;
                }
                uint64_t bits = 0;
                memcpy(&bits, &rest, sizeof(bits));
                return outcome_t{bits, outcome.fraction_bits, true};
            }

            uint32_t _above(int64_t value)
            {
                return value > 0 ? static_cast<uint32_t>(value) : 0;
            }
        } // namespace

        context_t *make_context()
        {
            return static_cast<context_t *>(calloc(1, sizeof(context_t)));
        }

        void free_context(context_t *context)
        {
            free(context);
        }

        outcome_t evaluate(context_t *context, function_t function, format_t format, mode_t mode, uint64_t x_bits, uint64_t y_bits)
        {
            decoded_t x = _decode(format, x_bits);
            decoded_t y = _decode(format, y_bits);
            uint64_t nan = _nan(format);
            uint64_t infinity = _infinity(format);
            uint64_t sign = _sign_bit(format);
            uint32_t base = _layout(format).precision + 40;
            natural_t one;
            _set(&one, 1);
            outcome_t unity = _exact_dyadic(format, mode, one, false, 0);
            if (function != function_t::atan2 && function != function_t::pow && x.nan)
            {
                return _exact(nan);
            }
            switch (function)
            {
            case function_t::sqrt:
            {
                if (x.zero)
                {
                    return _exact(x_bits);
                }
                if (x.negative)
                {
                    return _exact(nan);
                }
                if (x.infinite)
                {
                    return _exact(infinity);
                }
                // Exact when n 2^e, e made even, has a square n.
                uint64_t n = x.significand;
                int64_t e = x.exponent;
                if ((e % 2) != 0)
                {
                    n <<= 1;
                    e--;
                }
                uint64_t root = 0;
                for (uint64_t bit = uint64_t{1} << 31; bit != 0; bit >>= 1)
                {
                    if ((root | bit) * (root | bit) <= n)
                    {
                        root |= bit;
                    }
                }
                if (root * root == n)
                {
                    natural_t r;
                    _set(&r, root);
                    return _exact_dyadic(format, mode, r, false, e / 2);
                }
                return _raise(context, function, format, mode, x, y, base, 0, false);
            }
            case function_t::sin:
            case function_t::tan:
                if (x.infinite)
                {
                    return _exact(nan);
                }
                if (x.zero)
                {
                    return _exact(x_bits);
                }
                return _raise(context, function, format, mode, x, y, base + _above(-_leading(x)), 0, false);
            case function_t::cos:
                if (x.infinite)
                {
                    return _exact(nan);
                }
                if (x.zero)
                {
                    return unity;
                }
                return _raise(context, function, format, mode, x, y, base, 0, false);
            case function_t::asin:
            case function_t::acos:
                if (x.infinite || (!x.zero && (_leading(x) > 0 || (_leading(x) == 0 && x.significand != 1))))
                {
                    return _exact(nan);
                }
                if (function == function_t::asin && x.zero)
                {
                    return _exact(x_bits);
                }
                if (function == function_t::acos && !x.negative && x.significand == 1 && x.exponent == 0)
                {
                    return _exact(0);
                }
                return _raise(context, function, format, mode, x, y, base + (x.zero ? 0 : _above(-_leading(x))), 0, false);
            case function_t::atan:
                if (x.zero)
                {
                    return _exact(x_bits);
                }
                if (x.infinite)
                {
                    return _raise(context, function, format, mode, x, y, base, 2, x.negative);
                }
                return _raise(context, function, format, mode, x, y, base + _above(-_leading(x)), 0, false);
            case function_t::exp:
            case function_t::exp2:
            {
                if (x.infinite)
                {
                    return _exact(x.negative ? 0 : infinity);
                }
                if (x.zero)
                {
                    return unity;
                }
                if (_leading(x) >= 13)
                {
                    return _power_of_two(format, mode, x.negative ? -6000 : 6000, false);
                }
                if (function == function_t::exp2 && _integer(x))
                {
                    int64_t power = static_cast<int64_t>(x.significand << x.exponent);
                    return _power_of_two(format, mode, x.negative ? -power : power, false);
                }
                return _raise(context, function, format, mode, x, y, base + 16, 0, false);
            }
            case function_t::log:
            case function_t::log2:
            case function_t::log10:
            {
                if (x.zero)
                {
                    return _exact(sign | infinity);
                }
                if (x.negative)
                {
                    return _exact(nan);
                }
                if (x.infinite)
                {
                    return _exact(infinity);
                }
                if (x.significand == 1 && x.exponent == 0)
                {
                    return _exact(0);
                }
                if (function == function_t::log2 && x.significand == 1)
                {
                    return _exact_integer(format, mode, x.exponent);
                }
                if (function == function_t::log10 && x.exponent > 0 && x.exponent <= 27)
                {
                    uint64_t power = 1;
                    for (int64_t k = 0; k < x.exponent; k++)
                    {
                        power *= 5;
                    }
                    if (power == x.significand)
                    {
                        return _exact_integer(format, mode, x.exponent);
                    }
                }
                return _raise(context, function, format, mode, x, y, base + 16, 0, false);
            }
            case function_t::atan2:
            {
                // x is the first argument (the ordinate), y the second (IEEE 754-2019 9.2.1).
                if (x.nan || y.nan)
                {
                    return _exact(nan);
                }
                if (x.zero)
                {
                    if (y.negative)
                    {
                        return _raise(context, function, format, mode, x, y, base, 4, x.negative);
                    }
                    return _exact(x_bits);
                }
                if (y.zero)
                {
                    return _raise(context, function, format, mode, x, y, base, 2, x.negative);
                }
                if (x.infinite)
                {
                    return _raise(context, function, format, mode, x, y, base, y.infinite ? (y.negative ? 3 : 1) : 2, x.negative);
                }
                if (y.infinite)
                {
                    if (y.negative)
                    {
                        return _raise(context, function, format, mode, x, y, base, 4, x.negative);
                    }
                    return _exact(x.negative ? sign : 0);
                }
                int64_t gap = _leading(y) - _leading(x);
                return _raise(context, function, format, mode, x, y, base + _above(gap), 0, false);
            }
            case function_t::pow:
            {
                // Annex F (C11 F.10.4.4), as IEEE 754-2019 9.2.1's pow.
                if (y.zero)
                {
                    return unity;
                }
                if (!x.nan && !x.negative && x.significand == 1 && x.exponent == 0)
                {
                    return unity;
                }
                if (x.nan || y.nan)
                {
                    return _exact(nan);
                }
                bool y_integer = !y.infinite && _integer(y);
                bool y_odd = !y.infinite && _odd_integer(y);
                if (x.zero)
                {
                    if (y.negative)
                    {
                        return _exact((y_odd && x.negative ? sign : 0) | infinity);
                    }
                    return _exact(y_odd && x.negative ? sign : 0);
                }
                if (y.infinite)
                {
                    if (x.significand == 1 && x.exponent == 0)
                    {
                        return unity; // x = -1
                    }
                    bool below_one = x.infinite ? false : _leading(x) < 0;
                    return _exact((below_one == y.negative) ? infinity : 0);
                }
                if (x.infinite)
                {
                    uint64_t signed_result = (x.negative && y_odd) ? sign : 0;
                    return _exact(signed_result | (y.negative ? 0 : infinity));
                }
                if (x.negative && !y_integer)
                {
                    return _exact(nan);
                }
                bool negative = x.negative && y_odd;
                decoded_t magnitude = x;
                magnitude.negative = false;
                outcome_t exact = {};
                if (_pow_exact(format, mode, magnitude, y, negative, &exact))
                {
                    return exact;
                }
                double size = _log_approximately(magnitude) * (y.negative ? -1.0 : 1.0);
                double y_size = static_cast<double>(y.significand);
                for (int64_t k = 0; k < y.exponent; k++)
                {
                    y_size *= 2.0;
                }
                for (int64_t k = 0; k > y.exponent; k--)
                {
                    y_size *= 0.5;
                }
                size *= y_size;
                if (size > 6000.0 || size < -6000.0)
                {
                    return _power_of_two(format, mode, size > 0 ? 6000 : -6000, negative);
                }
                return _raise(context, function, format, mode, magnitude, y, base + 16 + _above(_leading(y)), 0, negative);
            }
            }
            return outcome_t{nan, 0, false};
        }

        namespace
        {
            const char *const NAMES[FUNCTION_COUNT] = {"sqrt", "sin", "cos", "tan", "asin", "acos", "atan", "exp", "exp2", "log", "log2", "log10", "atan2", "pow"};
        } // namespace

        const char *name_of(function_t function)
        {
            return NAMES[static_cast<uint32_t>(function)];
        }

        bool function_named(const char *name, function_t *function)
        {
            for (uint32_t index = 0; index < FUNCTION_COUNT; index++)
            {
                if (strcmp(NAMES[index], name) == 0)
                {
                    *function = static_cast<function_t>(index);
                    return true;
                }
            }
            return false;
        }

        outcome_t constant_rounded(context_t *context, constant_t constant, format_t format, mode_t mode)
        {
            if (constant == constant_t::ln2_sixty_fourth_high || constant == constant_t::ln2_sixty_fourth_low)
            {
                outcome_t nearest = constant_rounded(context, constant_t::ln2_sixty_fourth, format, mode_t::nearest);
                uint64_t high = nearest.bits & ~uint64_t{0xFFFF};
                if (constant == constant_t::ln2_sixty_fourth_high || !nearest.decided)
                {
                    return outcome_t{high, nearest.fraction_bits, nearest.decided};
                }
                decoded_t split = _decode(format, high);
                natural_t n;
                _set(&n, split.significand);
                for (uint32_t fraction = _layout(format).precision + 80; fraction <= MOST_FRACTION_BITS; fraction *= 2)
                {
                    ball_t whole;
                    ball_t part;
                    ball_t rest;
                    _constant(context, &whole, 1, fraction);
                    _ball_scale(&whole, whole, -6);
                    _ball_dyadic(&part, n, false, split.exponent, fraction);
                    _ball_add(&rest, whole, part, true);
                    uint64_t bits = 0;
                    if (_decide(format, mode, rest, 0, fraction, &bits))
                    {
                        return outcome_t{bits, fraction, true};
                    }
                }
                return outcome_t{_nan(format), MOST_FRACTION_BITS, false};
            }
            for (uint32_t fraction = _layout(format).precision + 40; fraction <= MOST_FRACTION_BITS; fraction *= 2)
            {
                ball_t v;
                ball_t a;
                ball_t b;
                bool made = true;
                switch (constant)
                {
                case constant_t::pi:
                    _constant(context, &v, 0, fraction);
                    break;
                case constant_t::half_pi:
                    _half_pis(context, &v, 1, false, fraction);
                    break;
                case constant_t::ln2:
                    _constant(context, &v, 1, fraction);
                    break;
                case constant_t::inverse_ln2:
                case constant_t::inverse_ln10:
                    _ball_set(&a, 1, fraction);
                    _constant(context, &b, constant == constant_t::inverse_ln2 ? 1 : 2, fraction);
                    made = _ball_divide(&v, a, b, fraction);
                    break;
                case constant_t::ln2_sixty_fourth:
                case constant_t::ln2_sixty_fourth_high:
                case constant_t::ln2_sixty_fourth_low:
                    _constant(context, &v, 1, fraction + 6);
                    break;
                case constant_t::ln2_over_128:
                    _constant(context, &v, 1, fraction + 7);
                    break;
                case constant_t::inverse_ln2_over_128:
                    _ball_set(&a, 128, fraction);
                    _constant(context, &b, 1, fraction);
                    made = _ball_divide(&v, a, b, fraction);
                    break;
                }
                // ln 2's ball at F + s read at F + 2s is ln 2 / 2^s, exactly.
                uint32_t at = fraction;
                if (constant == constant_t::ln2_sixty_fourth || constant == constant_t::ln2_sixty_fourth_high || constant == constant_t::ln2_sixty_fourth_low)
                {
                    at = fraction + 6 + 6;
                }
                else if (constant == constant_t::ln2_over_128)
                {
                    at = fraction + 7 + 7;
                }
                uint64_t bits = 0;
                if (made && _decide(format, mode, v, 0, at, &bits))
                {
                    return outcome_t{bits, fraction, true};
                }
            }
            return outcome_t{_nan(format), MOST_FRACTION_BITS, false};
        }

        outcome_t evaluate_rest(context_t *context, function_t function, uint64_t x, uint64_t y, uint64_t high, int32_t scale)
        {
            _rest_request = rest_request_t{true, false, high, scale};
            outcome_t outcome = evaluate(context, function, format_t::float64, mode_t::nearest, x, y);
            bool answered = _rest_request.answered;
            outcome = answered ? outcome : _rest_of_special(outcome, high);
            _rest_request = rest_request_t{false, false, 0, 0};
            return outcome;
        }

        outcome_t constant_rest(context_t *context, constant_t constant, uint64_t high, int32_t scale)
        {
            _rest_request = rest_request_t{true, false, high, scale};
            outcome_t outcome = constant_rounded(context, constant, format_t::float64, mode_t::nearest);
            bool answered = _rest_request.answered;
            outcome = answered ? outcome : _rest_of_special(outcome, high);
            _rest_request = rest_request_t{false, false, 0, 0};
            return outcome;
        }

        uint64_t quotient_rounded(format_t format, mode_t mode, uint64_t numerator, uint64_t denominator)
        {
            // numerator 2^200 / denominator, a sticky bit below its last for any remainder: exact past the format's
            // precision + 2 bits, so its rounding is the quotient's.
            natural_t n;
            natural_t d;
            natural_t q;
            natural_t rest;
            _set(&n, numerator);
            _shift_left(&n, n, 200);
            _set(&d, denominator);
            _divide(&q, &rest, n, d);
            _shift_left(&q, q, 1);
            if (!_zero(rest))
            {
                _add_small(&q, q, 1);
            }
            return _round(format, q, false, -201, mode);
        }

        bool two_over_pi_words(context_t *context, uint32_t count, uint64_t *words)
        {
            uint32_t fraction = 64 * count + 64;
            ball_t two;
            ball_t pi;
            ball_t v;
            _ball_set(&two, 2, fraction);
            _constant(context, &pi, 0, fraction);
            if (!_ball_divide(&v, two, pi, fraction))
            {
                return false;
            }
            static thread_local natural_t low;
            static thread_local natural_t high;
            _subtract(&low, v.magnitude, v.radius);
            _add(&high, v.magnitude, v.radius);
            // Both ends' first 64 count bits after the point must agree (2/pi < 1, so nothing above it).
            _shift_right(&low, low, fraction - 64 * count);
            _shift_right(&high, high, fraction - 64 * count);
            if (_compare(low, high) != 0)
            {
                return false;
            }
            for (uint32_t index = 0; index < count; index++)
            {
                uint32_t word = count - 1 - index;
                words[index] = word < low.count ? low.words[word] : 0;
            }
            return true;
        }

        bool constant_digits(context_t *context, uint32_t which, uint32_t digits, char *out)
        {
            uint32_t fraction = digits * 4 + 64;
            ball_t v;
            if (which == 1)
            {
                ball_t one;
                int64_t scale = 0;
                _ball_set(&one, 1, fraction);
                _exp(context, &v, &scale, one, fraction);
                _ball_scale(&v, v, scale);
            }
            else
            {
                _constant(context, &v, which == 0 ? 0 : 1, fraction);
            }
            static thread_local natural_t low;
            static thread_local natural_t high;
            static thread_local natural_t digit;
            _subtract(&low, v.magnitude, v.radius);
            _add(&high, v.magnitude, v.radius);
            for (uint32_t index = 0; index <= digits; index++)
            {
                // Both ends' integer parts must agree; each step keeps the fraction and takes ten times it.
                _shift_right(&digit, low, fraction);
                uint64_t low_digit = digit.count == 0 ? 0 : digit.words[0];
                _shift_right(&digit, high, fraction);
                uint64_t high_digit = digit.count == 0 ? 0 : digit.words[0];
                if (low_digit != high_digit)
                {
                    return false;
                }
                if (index > 0)
                {
                    out[index - 1] = static_cast<char>('0' + low_digit);
                }
                _shift_left(&digit, digit, fraction);
                _subtract(&low, low, digit);
                _subtract(&high, high, digit);
                _multiply_small(&low, low, 10);
                _multiply_small(&high, high, 10);
            }
            out[digits] = '\0';
            return true;
        }
    } // namespace reference
} // namespace pyco_script
