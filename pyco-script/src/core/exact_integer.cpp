// core/exact_integer.cpp - the exact integers of constant expressions (scalars.h): a sign and a 128-bit magnitude,
// every value below 2^128 in magnitude (V11). Built on uint128_t and multiply_128 alone, so no target needs a
// compiler's 128-bit type. Speed is no concern: a compilation folds few constants, so division is plain long division.

#include "../internal.h"

namespace pyco_script
{
    namespace core
    {
        // ---- 128-bit magnitudes -------------------------------------------------------------------------------------

        static bool _is_zero(uint128_t value)
        {
            return value.low == 0 && value.high == 0;
        }

        static int32_t _compare(uint128_t first, uint128_t second)
        {
            if (first.high != second.high)
            {
                return first.high < second.high ? -1 : 1;
            }
            if (first.low != second.low)
            {
                return first.low < second.low ? -1 : 1;
            }
            return 0;
        }

        // The sum, and whether it carried out of 128 bits.
        static uint128_t _add(uint128_t first, uint128_t second, bool *carried)
        {
            uint128_t sum = {.low = first.low + second.low, .high = first.high + second.high};
            uint64_t carry = sum.low < first.low ? 1 : 0;
            bool high_carried = sum.high < first.high;
            sum.high += carry;
            *carried = high_carried || (carry && sum.high == 0);
            return sum;
        }

        // `first - second`, modulo 2^128.
        static uint128_t _subtract(uint128_t first, uint128_t second)
        {
            uint128_t difference = {.low = first.low - second.low, .high = first.high - second.high};
            if (first.low < second.low)
            {
                difference.high--;
            }
            return difference;
        }

        static uint128_t _shift_left(uint128_t value, uint32_t count)
        {
            if (count == 0)
            {
                return value;
            }
            if (count >= 128)
            {
                return {};
            }
            if (count >= 64)
            {
                return {.low = 0, .high = value.low << (count - 64)};
            }
            return {.low = value.low << count, .high = (value.high << count) | (value.low >> (64 - count))};
        }

        static uint128_t _shift_right(uint128_t value, uint32_t count)
        {
            if (count == 0)
            {
                return value;
            }
            if (count >= 128)
            {
                return {};
            }
            if (count >= 64)
            {
                return {.low = value.high >> (count - 64), .high = 0};
            }
            return {.low = (value.low >> count) | (value.high << (64 - count)), .high = value.high >> count};
        }

        // The position of the highest set bit, from 0; the value is not zero.
        static uint32_t _top_bit(uint128_t value)
        {
            uint64_t word = value.high ? value.high : value.low;
            uint32_t position = value.high ? 64 : 0;
            for (uint32_t bit = 63;; bit--)
            {
                if ((word >> bit) & 1)
                {
                    return position + bit;
                }
            }
        }

        // The product, or false when it is 2^128 or more.
        static bool _multiply(uint128_t first, uint128_t second, uint128_t *product)
        {
            if (first.high != 0 && second.high != 0)
            {
                return false;
            }
            uint128_t low = multiply_128(first.low, second.low);
            uint128_t cross_first = multiply_128(first.high, second.low);
            uint128_t cross_second = multiply_128(first.low, second.high);
            if (cross_first.high != 0 || cross_second.high != 0)
            {
                return false;
            }
            uint64_t high = low.high + cross_first.low;
            if (high < low.high)
            {
                return false;
            }
            uint64_t total = high + cross_second.low;
            if (total < high)
            {
                return false;
            }
            *product = {.low = low.low, .high = total};
            return true;
        }

        // Long division in binary: the quotient and the remainder of two magnitudes, the divisor not zero.
        static void _divide(uint128_t dividend, uint128_t divisor, uint128_t *quotient, uint128_t *remainder)
        {
            PYCO_SCRIPT_ASSERT(!_is_zero(divisor), "an exact division by a divisor that is not zero");
            uint128_t result = {};
            uint128_t rest = {};
            if (_compare(dividend, divisor) >= 0)
            {
                for (uint32_t bit = _top_bit(dividend) + 1; bit-- > 0;)
                {
                    rest = _shift_left(rest, 1);
                    rest.low |= _shift_right(dividend, bit).low & 1;
                    if (_compare(rest, divisor) >= 0)
                    {
                        rest = _subtract(rest, divisor);
                        result = bit >= 64 ? uint128_t{.low = result.low, .high = result.high | (1ull << (bit - 64))} : uint128_t{.low = result.low | (1ull << bit), .high = result.high};
                    }
                }
            }
            else
            {
                rest = dividend;
            }
            *quotient = result;
            *remainder = rest;
        }

        // ---- exact integers -----------------------------------------------------------------------------------------

        exact_integer_t exact_integer(uint128_t magnitude, bool negative)
        {
            return {.magnitude = magnitude, .negative = negative && !_is_zero(magnitude)};
        }

        exact_integer_t exact_from_signed(int64_t value)
        {
            uint64_t magnitude = value < 0 ? 0 - static_cast<uint64_t>(value) : static_cast<uint64_t>(value);
            return exact_integer({.low = magnitude, .high = 0}, value < 0);
        }

        exact_integer_t exact_from_unsigned(uint64_t value)
        {
            return {.magnitude = {.low = value, .high = 0}, .negative = false};
        }

        bool is_zero(const exact_integer_t &value)
        {
            return _is_zero(value.magnitude);
        }

        int32_t compare(const exact_integer_t &first, const exact_integer_t &second)
        {
            if (first.negative != second.negative)
            {
                return first.negative ? -1 : 1;
            }
            int32_t by_magnitude = _compare(first.magnitude, second.magnitude);
            return first.negative ? -by_magnitude : by_magnitude;
        }

        bool add(const exact_integer_t &first, const exact_integer_t &second, exact_integer_t *result)
        {
            if (first.negative == second.negative)
            {
                bool carried = false;
                uint128_t sum = _add(first.magnitude, second.magnitude, &carried);
                if (carried)
                {
                    return false;
                }
                *result = exact_integer(sum, first.negative);
                return true;
            }
            // Different signs: the larger magnitude's sign, and the difference of the magnitudes.
            if (_compare(first.magnitude, second.magnitude) >= 0)
            {
                *result = exact_integer(_subtract(first.magnitude, second.magnitude), first.negative);
            }
            else
            {
                *result = exact_integer(_subtract(second.magnitude, first.magnitude), second.negative);
            }
            return true;
        }

        exact_integer_t negate(const exact_integer_t &value)
        {
            return exact_integer(value.magnitude, !value.negative);
        }

        bool subtract(const exact_integer_t &first, const exact_integer_t &second, exact_integer_t *result)
        {
            return add(first, negate(second), result);
        }

        bool multiply(const exact_integer_t &first, const exact_integer_t &second, exact_integer_t *result)
        {
            uint128_t product = {};
            if (!_multiply(first.magnitude, second.magnitude, &product))
            {
                return false;
            }
            *result = exact_integer(product, first.negative != second.negative);
            return true;
        }

        exact_integer_t divide(const exact_integer_t &dividend, const exact_integer_t &divisor)
        {
            uint128_t quotient = {};
            uint128_t rest = {};
            _divide(dividend.magnitude, divisor.magnitude, &quotient, &rest);
            return exact_integer(quotient, dividend.negative != divisor.negative);
        }

        exact_integer_t remainder(const exact_integer_t &dividend, const exact_integer_t &divisor)
        {
            uint128_t quotient = {};
            uint128_t rest = {};
            _divide(dividend.magnitude, divisor.magnitude, &quotient, &rest);
            return exact_integer(rest, dividend.negative);
        }

        bool shift_left(const exact_integer_t &value, uint64_t count, exact_integer_t *result)
        {
            if (is_zero(value))
            {
                *result = value;
                return true;
            }
            if (count >= 128 || _top_bit(value.magnitude) + count >= 128)
            {
                return false;
            }
            *result = exact_integer(_shift_left(value.magnitude, static_cast<uint32_t>(count)), value.negative);
            return true;
        }

        exact_integer_t shift_right(const exact_integer_t &value, uint64_t count)
        {
            uint32_t by = count >= 128 ? 128 : static_cast<uint32_t>(count);
            uint128_t shifted = _shift_right(value.magnitude, by);
            if (!value.negative)
            {
                return exact_integer(shifted, false);
            }
            // Toward negative infinity: a negative value that lost set bits rounds down by one more.
            bool lost = _compare(_shift_left(shifted, by), value.magnitude) != 0 || (by == 128 && !_is_zero(value.magnitude));
            if (lost)
            {
                bool carried = false;
                shifted = _add(shifted, {.low = 1, .high = 0}, &carried);
                PYCO_SCRIPT_ASSERT(!carried, "a shifted magnitude below 2^128 rounds down inside 2^128");
            }
            return exact_integer(shifted, true);
        }

        // A value in 129-bit two's complement: the low 128 bits and the sign bit above them.
        struct _twos_complement_t
        {
            uint128_t bits;
            bool sign;
        };

        static _twos_complement_t _twos_complement(const exact_integer_t &value)
        {
            if (!value.negative)
            {
                return {.bits = value.magnitude, .sign = false};
            }
            // -m is ~(m - 1); m is at least 1, so m - 1 does not wrap.
            uint128_t less = _subtract(value.magnitude, {.low = 1, .high = 0});
            return {.bits = {.low = ~less.low, .high = ~less.high}, .sign = true};
        }

        // Back to sign and magnitude; -2^128 is the one value of 129 bits that leaves the bound.
        static bool _from_twos_complement(_twos_complement_t value, exact_integer_t *result)
        {
            if (!value.sign)
            {
                *result = exact_integer(value.bits, false);
                return true;
            }
            uint128_t less = {.low = ~value.bits.low, .high = ~value.bits.high};
            bool carried = false;
            uint128_t magnitude = _add(less, {.low = 1, .high = 0}, &carried);
            if (carried)
            {
                return false;
            }
            *result = exact_integer(magnitude, true);
            return true;
        }

        bool bit_and(const exact_integer_t &first, const exact_integer_t &second, exact_integer_t *result)
        {
            _twos_complement_t left = _twos_complement(first);
            _twos_complement_t right = _twos_complement(second);
            return _from_twos_complement({.bits = {.low = left.bits.low & right.bits.low, .high = left.bits.high & right.bits.high}, .sign = left.sign && right.sign}, result);
        }

        bool bit_or(const exact_integer_t &first, const exact_integer_t &second, exact_integer_t *result)
        {
            _twos_complement_t left = _twos_complement(first);
            _twos_complement_t right = _twos_complement(second);
            return _from_twos_complement({.bits = {.low = left.bits.low | right.bits.low, .high = left.bits.high | right.bits.high}, .sign = left.sign || right.sign}, result);
        }

        bool bit_xor(const exact_integer_t &first, const exact_integer_t &second, exact_integer_t *result)
        {
            _twos_complement_t left = _twos_complement(first);
            _twos_complement_t right = _twos_complement(second);
            return _from_twos_complement({.bits = {.low = left.bits.low ^ right.bits.low, .high = left.bits.high ^ right.bits.high}, .sign = left.sign != right.sign}, result);
        }

        bool bit_not(const exact_integer_t &value, exact_integer_t *result)
        {
            _twos_complement_t bits = _twos_complement(value);
            return _from_twos_complement({.bits = {.low = ~bits.bits.low, .high = ~bits.bits.high}, .sign = !bits.sign}, result);
        }

        bool fits(const exact_integer_t &value, uint32_t bits, bool is_signed, uint64_t *bits_out)
        {
            PYCO_SCRIPT_ASSERT(bits == 8 || bits == 16 || bits == 32 || bits == 64, "an integer type's width");
            if (value.magnitude.high != 0)
            {
                return false;
            }
            uint64_t magnitude = value.magnitude.low;
            if (is_signed)
            {
                uint64_t limit = 1ull << (bits - 1); // the smallest value's magnitude; the largest is one less
                if (value.negative ? magnitude > limit : magnitude >= limit)
                {
                    return false;
                }
            }
            else if (value.negative || (bits < 64 && magnitude >= (1ull << bits)))
            {
                return false;
            }
            *bits_out = value.negative ? 0 - magnitude : magnitude;
            return true;
        }

        uint64_t low_bits(const exact_integer_t &value)
        {
            return value.negative ? 0 - value.magnitude.low : value.magnitude.low;
        }

        // A magnitude rounded to a significand of `significand_bits` bits, to nearest with ties to even: the
        // significand, with its top bit set, and its exponent, value = significand * 2^exponent.
        static void _round(uint128_t magnitude, uint32_t significand_bits, uint64_t *significand, uint32_t *exponent, bool *exact)
        {
            uint32_t top = _top_bit(magnitude);
            if (top < significand_bits)
            {
                *significand = magnitude.low;
                *exponent = 0;
                *exact = true;
                return;
            }
            uint32_t shift = top + 1 - significand_bits;
            uint128_t kept = _shift_right(magnitude, shift);
            uint128_t dropped = _subtract(magnitude, _shift_left(kept, shift));
            uint128_t half = _shift_left({.low = 1, .high = 0}, shift - 1);
            int32_t against_half = _compare(dropped, half);
            uint64_t rounded = kept.low;
            if (against_half > 0 || (against_half == 0 && (rounded & 1)))
            {
                rounded++;
                if (rounded >> significand_bits)
                {
                    rounded >>= 1;
                    shift++;
                }
            }
            *significand = rounded;
            *exponent = shift;
            *exact = _is_zero(dropped);
        }

        float64_t to_float64(const exact_integer_t &value, bool *exact)
        {
            if (is_zero(value))
            {
                *exact = true;
                return 0.0;
            }
            uint64_t significand = 0;
            uint32_t exponent = 0;
            _round(value.magnitude, 53, &significand, &exponent, exact);
            // significand * 2^exponent: the significand's top bit is at 52 or below, and the whole value below 2^129.
            uint32_t top = 63;
            while (!((significand >> top) & 1))
            {
                top--;
            }
            uint64_t biased = static_cast<uint64_t>(top + exponent) + 1023;
            uint64_t stored = (significand << (52 - top)) & ((1ull << 52) - 1);
            return float64_of((value.negative ? 1ull << 63 : 0) | (biased << 52) | stored);
        }

        float32_t to_float32(const exact_integer_t &value, bool *exact, bool *finite)
        {
            *finite = true;
            if (is_zero(value))
            {
                *exact = true;
                return 0.0f;
            }
            uint64_t significand = 0;
            uint32_t exponent = 0;
            _round(value.magnitude, 24, &significand, &exponent, exact);
            uint32_t top = 63;
            while (!((significand >> top) & 1))
            {
                top--;
            }
            uint32_t sign = value.negative ? 1u << 31 : 0;
            uint32_t biased = top + exponent + 127;
            if (biased >= 255)
            {
                *finite = false;
                *exact = false;
                return float32_of(sign | 0x7F800000u);
            }
            uint32_t stored = static_cast<uint32_t>((significand << (23 - top)) & ((1u << 23) - 1));
            return float32_of(sign | (biased << 23) | stored);
        }

        bool truncate(const decimal_number_t &number, exact_integer_t *result)
        {
            // The digits as written, `.` and `_` skipped, spell an integer D, and the value is D * 10^shift.
            int64_t shift = number.written_exponent - static_cast<int64_t>(number.fraction_digits);
            uint32_t digit_count = 0;
            for (uint32_t at = 0; at < number.digits_length; at++)
            {
                char digit = number.digits[at];
                digit_count += digit >= '0' && digit <= '9' ? 1 : 0;
            }
            // A negative shift drops that many of the last digits; the rest are the truncated value.
            int64_t kept_digits = static_cast<int64_t>(digit_count) + (shift < 0 ? shift : 0);
            uint128_t value = {};
            int64_t taken = 0;
            uint128_t ten = {.low = 10, .high = 0};
            for (uint32_t at = 0; at < number.digits_length && taken < kept_digits; at++)
            {
                char digit = number.digits[at];
                if (digit < '0' || digit > '9')
                {
                    continue;
                }
                taken++;
                bool carried = false;
                if (!_multiply(value, ten, &value))
                {
                    return false;
                }
                value = _add(value, {.low = static_cast<uint64_t>(digit - '0'), .high = 0}, &carried);
                if (carried)
                {
                    return false;
                }
            }
            for (int64_t power = 0; power < shift; power++)
            {
                if (_is_zero(value))
                {
                    break;
                }
                if (!_multiply(value, ten, &value))
                {
                    return false;
                }
            }
            *result = exact_integer(value, number.negative);
            return true;
        }
    } // namespace core
} // namespace pyco_script
