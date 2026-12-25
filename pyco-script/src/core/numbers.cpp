// core/numbers.cpp - integers and floats from text and to text (numbers.h).
//
// Parsing a decimal is Eisel-Lemire's: the first 19 significant digits times a 128-bit power of five from the table,
// which decides almost every input, with an exact comparison in big integers for the rest. The shortest digits of a
// float are Schubfach's (Giulietti): one 126-bit power of ten from the table and three round-to-odd products. Both
// tables are in float_tables.inc, which tools/float_tables.cpp generates. Fixed precision and scientific digits come
// from the float's exact decimal expansion, in big integers, rounded as a string.

#include "../internal.h"
#include "counted_numbers.h"

#include <string.h>

namespace pyco_script
{
    namespace core
    {
#include "float_tables.inc"

        // ---- big integers -------------------------------------------------------------------------------------------

        // A non-negative integer of up to 4096 bits, 32-bit limbs, least significant first. Every use here is bounded
        // well inside that: a float's exact decimal needs about 2550 bits, a parse's exact comparison about 3300.
        struct _big_t
        {
            uint32_t limbs[128];
            uint32_t count;
        };

        static void _big_set(_big_t *big, uint64_t value)
        {
            big->limbs[0] = static_cast<uint32_t>(value);
            big->limbs[1] = static_cast<uint32_t>(value >> 32);
            big->count = big->limbs[1] ? 2 : (big->limbs[0] ? 1 : 0);
        }

        static void _big_multiply_add(_big_t *big, uint32_t factor, uint32_t addend)
        {
            uint64_t carry = addend;
            for (uint32_t index = 0; index < big->count; index++)
            {
                uint64_t product = static_cast<uint64_t>(big->limbs[index]) * factor + carry;
                big->limbs[index] = static_cast<uint32_t>(product);
                carry = product >> 32;
            }
            if (carry)
            {
                PYCO_SCRIPT_ASSERT(big->count < PYCO_SCRIPT_COUNT_OF(big->limbs), "a big integer inside its 4096 bits");
                big->limbs[big->count++] = static_cast<uint32_t>(carry);
            }
        }

        static void _big_multiply_power_of_five(_big_t *big, uint32_t exponent)
        {
            constexpr uint32_t FIVE_TO_THE_13 = 1220703125;
            for (; exponent >= 13; exponent -= 13)
            {
                _big_multiply_add(big, FIVE_TO_THE_13, 0);
            }
            uint32_t factor = 1;
            for (; exponent > 0; exponent--)
            {
                factor *= 5;
            }
            if (factor != 1)
            {
                _big_multiply_add(big, factor, 0);
            }
        }

        static void _big_shift_left(_big_t *big, uint32_t bits)
        {
            if (!big->count || !bits)
            {
                return;
            }
            uint32_t words = bits / 32;
            uint32_t shift = bits % 32;
            PYCO_SCRIPT_ASSERT(big->count + words + 1 <= PYCO_SCRIPT_COUNT_OF(big->limbs), "a big integer inside its 4096 bits");
            if (shift)
            {
                uint32_t carry = 0;
                for (uint32_t index = 0; index < big->count; index++)
                {
                    uint32_t next = big->limbs[index] >> (32 - shift);
                    big->limbs[index] = (big->limbs[index] << shift) | carry;
                    carry = next;
                }
                if (carry)
                {
                    big->limbs[big->count++] = carry;
                }
            }
            if (words)
            {
                memmove(big->limbs + words, big->limbs, sizeof(uint32_t) * big->count);
                memset(big->limbs, 0, sizeof(uint32_t) * words);
                big->count += words;
            }
        }

        static int32_t _big_compare(const _big_t &first, const _big_t &second)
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

        // Divides in place, returning the remainder.
        static uint32_t _big_divide(_big_t *big, uint32_t divisor)
        {
            uint64_t remainder = 0;
            for (uint32_t index = big->count; index-- > 0;)
            {
                uint64_t current = (remainder << 32) | big->limbs[index];
                big->limbs[index] = static_cast<uint32_t>(current / divisor);
                remainder = current % divisor;
            }
            while (big->count && !big->limbs[big->count - 1])
            {
                big->count--;
            }
            return static_cast<uint32_t>(remainder);
        }

        // The decimal digits of `big`, most significant first, into `out`; returns how many. `big` is consumed.
        static uint32_t _big_decimal(_big_t *big, char *out, uint32_t capacity)
        {
            char reversed[1300];
            uint32_t count = 0;
            if (!big->count)
            {
                reversed[count++] = '0';
            }
            while (big->count)
            {
                uint32_t chunk = _big_divide(big, 1000000000);
                for (uint32_t digit = 0; digit < 9 && (big->count || chunk); digit++)
                {
                    reversed[count++] = static_cast<char>('0' + chunk % 10);
                    chunk /= 10;
                }
            }
            PYCO_SCRIPT_ASSERT(count <= capacity && count <= sizeof(reversed), "room for a float's exact digits");
            for (uint32_t index = 0; index < count; index++)
            {
                out[index] = reversed[count - 1 - index];
            }
            return count;
        }

        // ---- integers -----------------------------------------------------------------------------------------------

        static bool _is_digit(char character)
        {
            return character >= '0' && character <= '9';
        }

        static uint32_t _digit_value(char character)
        {
            if (character >= '0' && character <= '9')
            {
                return static_cast<uint32_t>(character - '0');
            }
            if (character >= 'a' && character <= 'f')
            {
                return static_cast<uint32_t>(character - 'a' + 10);
            }
            if (character >= 'A' && character <= 'F')
            {
                return static_cast<uint32_t>(character - 'A' + 10);
            }
            return 99;
        }

        static bool _is_word(char character) // what a number token can run into: letters, digits, `_`
        {
            return _is_digit(character) || (character >= 'a' && character <= 'z') || (character >= 'A' && character <= 'Z') || character == '_';
        }

        // value * base + digit in 128 bits; false on overflow.
        static bool _accumulate(uint128_t *value, uint32_t base, uint32_t digit)
        {
            uint128_t low = multiply_128(value->low, base);
            uint128_t high = multiply_128(value->high, base);
            if (high.high)
            {
                return false;
            }
            uint64_t new_high = high.low + low.high;
            if (new_high < high.low)
            {
                return false;
            }
            uint64_t new_low = low.low + digit;
            if (new_low < low.low && ++new_high == 0)
            {
                return false;
            }
            *value = {.low = new_low, .high = new_high};
            return true;
        }

        number_error_t scan_integer_literal(string_view_t text, uint128_t *value, uint32_t *offset)
        {
            *value = {};
            *offset = 0;
            if (text.length == 0)
            {
                return number_error_t::empty;
            }
            uint32_t base = 10;
            uint32_t at = 0;
            if (text.length >= 2 && text.data[0] == '0' && (text.data[1] == 'x' || text.data[1] == 'b' || text.data[1] == 'X' || text.data[1] == 'B'))
            {
                if (text.data[1] == 'X' || text.data[1] == 'B')
                {
                    *offset = 0;
                    return number_error_t::upper_case;
                }
                base = text.data[1] == 'x' ? 16 : 2;
                at = 2;
                if (at == text.length)
                {
                    return number_error_t::bad_digit; // a prefix with no digit after it
                }
            }
            else if (text.data[0] == '0' && text.length > 1 && (_is_digit(text.data[1]) || text.data[1] == '_'))
            {
                return number_error_t::leading_zero;
            }
            bool previous_was_digit = false;
            for (; at < text.length; at++)
            {
                char character = text.data[at];
                if (character == '_')
                {
                    if (!previous_was_digit || at + 1 == text.length || text.data[at + 1] == '_')
                    {
                        *offset = at;
                        return number_error_t::misplaced_separator;
                    }
                    previous_was_digit = false;
                    continue;
                }
                uint32_t digit = _digit_value(character);
                if (digit >= base)
                {
                    *offset = at;
                    return number_error_t::bad_digit;
                }
                if (!_accumulate(value, base, digit))
                {
                    *offset = 0;
                    return number_error_t::out_of_range;
                }
                previous_was_digit = true;
            }
            return number_error_t::none;
        }

        bool parse_integer(string_view_t text, bool is_signed, uint32_t bit_width, uint64_t *value)
        {
            PYCO_SCRIPT_ASSERT(bit_width == 8 || bit_width == 16 || bit_width == 32 || bit_width == 64, "an integer width of 8, 16, 32 or 64 bits");
            uint32_t at = 0;
            bool negative = false;
            if (at < text.length && (text.data[at] == '+' || text.data[at] == '-'))
            {
                negative = text.data[at] == '-';
                at++;
            }
            if (at == text.length)
            {
                return false;
            }
            uint64_t magnitude = 0;
            for (; at < text.length; at++)
            {
                if (!_is_digit(text.data[at]))
                {
                    return false;
                }
                uint64_t digit = static_cast<uint64_t>(text.data[at] - '0');
                if (magnitude > (UINT64_MAX - digit) / 10)
                {
                    return false;
                }
                magnitude = magnitude * 10 + digit;
            }
            // The largest magnitude each sign allows at this width.
            uint64_t largest = 0;
            if (is_signed)
            {
                uint64_t half = uint64_t{1} << (bit_width - 1);
                largest = negative ? half : half - 1;
            }
            else
            {
                largest = negative ? 0 : (bit_width == 64 ? UINT64_MAX : (uint64_t{1} << bit_width) - 1);
            }
            if (magnitude > largest)
            {
                return false;
            }
            *value = negative ? (~magnitude + 1) : magnitude; // two's complement
            return true;
        }

        // ---- decimals: scanning -------------------------------------------------------------------------------------

        // Fills the significand, exponent and truncation of a scanned decimal from its digits.
        static void _finish_decimal(decimal_number_t *number)
        {
            uint64_t significand = 0;
            uint32_t taken = 0;
            uint32_t after_taken = 0; // significant digits after the 19 taken
            bool nonzero_after = false;
            bool started = false;
            for (uint32_t index = 0; index < number->digits_length; index++)
            {
                char character = number->digits[index];
                if (!_is_digit(character))
                {
                    continue;
                }
                if (!started && character == '0')
                {
                    continue;
                }
                started = true;
                if (taken < 19)
                {
                    significand = significand * 10 + static_cast<uint64_t>(character - '0');
                    taken++;
                }
                else
                {
                    after_taken++;
                    nonzero_after = nonzero_after || character != '0';
                }
            }
            number->significand = significand;
            number->truncated = nonzero_after;
            // Zeros after the taken digits only scale: the significand times 10^exponent is then exact.
            number->exponent = number->written_exponent - static_cast<int64_t>(number->fraction_digits) + after_taken;
        }

        // An exponent's digits, saturating far outside any float's range, so a huge exponent is just huge.
        static int64_t _add_exponent_digit(int64_t exponent, char digit)
        {
            return exponent > 100000000 ? exponent : exponent * 10 + (digit - '0');
        }

        number_error_t scan_float_literal(string_view_t text, decimal_number_t *number, uint32_t *offset)
        {
            *number = {};
            *offset = 0;
            uint32_t at = 0;
            if (text.length == 0 || !_is_digit(text.data[0]))
            {
                return number_error_t::malformed; // `.5`
            }
            if (text.length > 1 && text.data[0] == '0' && (text.data[1] == 'x' || text.data[1] == 'X'))
            {
                return number_error_t::malformed; // a hex float
            }
            if (text.data[0] == '0' && text.length > 1 && (_is_digit(text.data[1]) || text.data[1] == '_'))
            {
                return number_error_t::leading_zero;
            }
            // Digits with `_` only between two digits, up to a `.`, an `e` or the end.
            number->digits = text.data;
            bool previous_was_digit = false;
            bool seen_point = false;
            for (; at < text.length; at++)
            {
                char character = text.data[at];
                if (_is_digit(character))
                {
                    previous_was_digit = true;
                    if (seen_point)
                    {
                        number->fraction_digits++;
                    }
                    continue;
                }
                if (character == '_')
                {
                    if (!previous_was_digit || at + 1 == text.length || !_is_digit(text.data[at + 1]))
                    {
                        *offset = at;
                        return number_error_t::misplaced_separator;
                    }
                    previous_was_digit = false;
                    continue;
                }
                if (character == '.' && !seen_point)
                {
                    if (at + 1 == text.length || !_is_digit(text.data[at + 1]))
                    {
                        // `1._5` is the `_`'s error, at the `_`; `5.` is the point's.
                        bool separator = at + 1 < text.length && text.data[at + 1] == '_';
                        *offset = separator ? at + 1 : at;
                        return separator ? number_error_t::misplaced_separator : number_error_t::malformed;
                    }
                    seen_point = true;
                    previous_was_digit = false;
                    continue;
                }
                break;
            }
            number->digits_length = at;
            if (at < text.length)
            {
                char marker = text.data[at];
                if (marker == 'E')
                {
                    *offset = at;
                    return number_error_t::upper_case;
                }
                if (marker != 'e')
                {
                    *offset = at;
                    return _is_word(marker) ? number_error_t::bad_digit : number_error_t::malformed;
                }
                uint32_t exponent_at = at + 1;
                bool negative = false;
                if (exponent_at < text.length && (text.data[exponent_at] == '+' || text.data[exponent_at] == '-'))
                {
                    negative = text.data[exponent_at] == '-';
                    exponent_at++;
                }
                if (exponent_at == text.length || !_is_digit(text.data[exponent_at]))
                {
                    // `1e_5` is the `_`'s error, at the `_`; `1e` and `1e+` are the exponent's, at its `e`.
                    bool separator = exponent_at < text.length && text.data[exponent_at] == '_';
                    *offset = separator ? exponent_at : at;
                    return separator ? number_error_t::misplaced_separator : number_error_t::malformed;
                }
                int64_t exponent = 0;
                previous_was_digit = false;
                for (; exponent_at < text.length; exponent_at++)
                {
                    char character = text.data[exponent_at];
                    if (_is_digit(character))
                    {
                        exponent = _add_exponent_digit(exponent, character);
                        previous_was_digit = true;
                        continue;
                    }
                    if (character == '_' && previous_was_digit && exponent_at + 1 < text.length && _is_digit(text.data[exponent_at + 1]))
                    {
                        previous_was_digit = false;
                        continue;
                    }
                    *offset = exponent_at;
                    return character == '_' ? number_error_t::misplaced_separator : number_error_t::bad_digit;
                }
                number->written_exponent = negative ? -exponent : exponent;
            }
            else if (!seen_point)
            {
                return number_error_t::malformed; // an integer is not a float literal
            }
            _finish_decimal(number);
            return number_error_t::none;
        }

        // ---- decimals: rounding -------------------------------------------------------------------------------------

        // What distinguishes float64 and float32 here.
        struct _binary_t
        {
            int32_t mantissa_bits;         // explicit: 52 or 23
            int32_t minimum_exponent;      // -1023 or -127
            int32_t infinite_power;        // 0x7FF or 0xFF
            int32_t smallest_power_of_ten; // below this any significand gives zero
            int32_t largest_power_of_ten;  // above it, infinity
            int32_t smallest_round_to_even;
            int32_t largest_round_to_even;
            uint32_t maximum_digits; // significant digits that can decide a rounding; more only make a sticky bit
        };

        constexpr _binary_t _BINARY64 = {52, -1023, 0x7FF, -342, 308, -4, 23, 769};
        constexpr _binary_t _BINARY32 = {23, -127, 0xFF, -65, 38, -17, 10, 114};

        // A float as Eisel-Lemire builds it: the explicit mantissa bits and the biased exponent.
        struct _adjusted_t
        {
            uint64_t mantissa;
            int32_t power2;
            bool decided; // false when the 128-bit product can't settle the last bit
        };

        static int32_t _power_of_two_for(int32_t q) // floor(q * log2(10)) + 63
        {
            return (((152170 + 65536) * q) >> 16) + 63;
        }

        static uint128_t _product_approximation(int64_t q, uint64_t w, int32_t precision)
        {
            uint32_t index = static_cast<uint32_t>(2 * (q - POWERS_OF_FIVE_SMALLEST));
            uint128_t first = multiply_128(w, POWERS_OF_FIVE[index]);
            uint64_t mask = precision < 64 ? (UINT64_MAX >> precision) : UINT64_MAX;
            if ((first.high & mask) == mask)
            {
                uint128_t second = multiply_128(w, POWERS_OF_FIVE[index + 1]);
                first.low += second.high;
                if (second.high > first.low)
                {
                    first.high++;
                }
            }
            return first;
        }

        static _adjusted_t _compute_float(const _binary_t &binary, int64_t q, uint64_t w)
        {
            _adjusted_t answer = {.mantissa = 0, .power2 = 0, .decided = true};
            if (w == 0 || q < binary.smallest_power_of_ten)
            {
                return answer;
            }
            if (q > binary.largest_power_of_ten)
            {
                answer.power2 = binary.infinite_power;
                return answer;
            }
            uint32_t zeros = leading_zeros(w);
            w <<= zeros;
            int32_t shift_base = 64 - binary.mantissa_bits - 3;
            uint128_t product = _product_approximation(q, w, binary.mantissa_bits + 3);
            if (product.low == UINT64_MAX && !(q >= -27 && q <= 55))
            {
                answer.decided = false; // the approximation can't tell; the exact comparison will
            }
            int32_t upper_bit = static_cast<int32_t>(product.high >> 63);
            answer.mantissa = product.high >> (upper_bit + shift_base);
            answer.power2 = _power_of_two_for(static_cast<int32_t>(q)) + upper_bit - static_cast<int32_t>(zeros) - binary.minimum_exponent;
            if (answer.power2 <= 0)
            {
                // A denormal: shift the extra bits out, rounding half up. Ties to even can't arise this far down.
                if (-answer.power2 + 1 >= 64)
                {
                    answer.mantissa = 0;
                    answer.power2 = 0;
                    return answer;
                }
                answer.mantissa >>= -answer.power2 + 1;
                answer.mantissa += answer.mantissa & 1;
                answer.mantissa >>= 1;
                answer.power2 = answer.mantissa < (uint64_t{1} << binary.mantissa_bits) ? 0 : 1;
                return answer;
            }
            // Halfway between two floats only when the dropped bits are all zero: then round to even.
            if (product.low <= 1 && q >= binary.smallest_round_to_even && q <= binary.largest_round_to_even && (answer.mantissa & 3) == 1)
            {
                if ((answer.mantissa << (upper_bit + shift_base)) == product.high)
                {
                    answer.mantissa &= ~uint64_t{1};
                }
            }
            answer.mantissa += answer.mantissa & 1;
            answer.mantissa >>= 1;
            if (answer.mantissa >= (uint64_t{2} << binary.mantissa_bits))
            {
                answer.mantissa = uint64_t{1} << binary.mantissa_bits;
                answer.power2++;
            }
            answer.mantissa &= ~(uint64_t{1} << binary.mantissa_bits);
            if (answer.power2 >= binary.infinite_power)
            {
                answer.power2 = binary.infinite_power;
                answer.mantissa = 0;
            }
            return answer;
        }

        // The bits of a non-negative float, with the sign left out: the biased exponent and the mantissa together.
        static uint64_t _bits_of(const _binary_t &binary, const _adjusted_t &adjusted)
        {
            return (static_cast<uint64_t>(adjusted.power2) << binary.mantissa_bits) | adjusted.mantissa;
        }

        // The sign of v - h, where v is the decimal and h the point halfway between the float with bits `bits` and
        // the next one up, in exact big-integer arithmetic. With `places`, its work added there: the digits it reads
        // into the big integer and the power of five it multiplies by, saturating (counted_numbers.h).
        static int32_t _compare_with_halfway(const _binary_t &binary, const decimal_number_t &number, uint64_t bits, uint64_t *places)
        {
            // The float as m * 2^e, and the halfway point as (2m + 1) * 2^(e - 1).
            uint64_t biased = bits >> binary.mantissa_bits;
            uint64_t mantissa = bits & ((uint64_t{1} << binary.mantissa_bits) - 1);
            int64_t exponent = 0;
            if (biased == 0)
            {
                exponent = 1 + binary.minimum_exponent - binary.mantissa_bits;
            }
            else
            {
                mantissa |= uint64_t{1} << binary.mantissa_bits;
                exponent = static_cast<int64_t>(biased) + binary.minimum_exponent - binary.mantissa_bits;
            }
            // The decimal's significant digits, as many as can matter, and whether any nonzero digit is left over.
            _big_t digits;
            _big_set(&digits, 0);
            uint32_t used = 0;
            uint32_t total = 0;
            bool sticky = false;
            bool started = false;
            uint32_t chunk = 0;
            uint32_t chunk_digits = 0;
            for (uint32_t index = 0; index < number.digits_length; index++)
            {
                char character = number.digits[index];
                if (!_is_digit(character) || (!started && character == '0'))
                {
                    continue;
                }
                started = true;
                total++;
                if (used < binary.maximum_digits)
                {
                    chunk = chunk * 10 + static_cast<uint32_t>(character - '0');
                    used++;
                    if (++chunk_digits == 9)
                    {
                        _big_multiply_add(&digits, 1000000000, chunk);
                        chunk = 0;
                        chunk_digits = 0;
                    }
                }
                else
                {
                    sticky = sticky || character != '0';
                }
            }
            if (chunk_digits)
            {
                uint32_t scale = 1;
                for (uint32_t index = 0; index < chunk_digits; index++)
                {
                    scale *= 10;
                }
                _big_multiply_add(&digits, scale, chunk);
            }
            // v = digits * 10^power (and a little more when sticky).
            int64_t power = number.written_exponent - static_cast<int64_t>(number.fraction_digits) + (total - used);
            if (places != nullptr)
            {
                uint64_t work = uint64_t{used} + static_cast<uint64_t>(power >= 0 ? power : -power);
                *places = *places > UINT64_MAX - work ? UINT64_MAX : *places + work;
            }
            _big_t halfway;
            _big_set(&halfway, 2 * mantissa + 1);
            int64_t digits_twos = 0;
            int64_t halfway_twos = exponent - 1;
            if (power >= 0)
            {
                _big_multiply_power_of_five(&digits, static_cast<uint32_t>(power));
                digits_twos += power;
            }
            else
            {
                _big_multiply_power_of_five(&halfway, static_cast<uint32_t>(-power));
                halfway_twos -= power;
            }
            if (digits_twos >= halfway_twos)
            {
                _big_shift_left(&digits, static_cast<uint32_t>(digits_twos - halfway_twos));
            }
            else
            {
                _big_shift_left(&halfway, static_cast<uint32_t>(halfway_twos - digits_twos));
            }
            int32_t comparison = _big_compare(digits, halfway);
            return comparison == 0 && sticky ? 1 : comparison;
        }

        // The correctly rounded bits for `number`, from a candidate within an ulp or two of them.
        static uint64_t _exact_bits(const _binary_t &binary, const decimal_number_t &number, uint64_t candidate, uint64_t *places)
        {
            // Far outside the range there is nothing to compare: the decimal's magnitude settles it.
            uint64_t infinite = static_cast<uint64_t>(binary.infinite_power) << binary.mantissa_bits;
            uint32_t significant = 0;
            bool started = false;
            for (uint32_t index = 0; index < number.digits_length; index++)
            {
                char character = number.digits[index];
                started = started || (_is_digit(character) && character != '0');
                if (started && _is_digit(character))
                {
                    significant++;
                }
            }
            int64_t magnitude = number.written_exponent - static_cast<int64_t>(number.fraction_digits) + significant; // v < 10^magnitude
            if (magnitude > binary.largest_power_of_ten + 2)
            {
                return infinite;
            }
            if (magnitude < binary.smallest_power_of_ten - 20)
            {
                return 0;
            }
            uint64_t bits = candidate > infinite ? infinite : candidate;
            for (uint32_t step = 0; step < 8; step++)
            {
                if (bits < infinite)
                {
                    int32_t above = _compare_with_halfway(binary, number, bits, places);
                    if (above > 0 || (above == 0 && (bits & 1)))
                    {
                        bits++;
                        continue;
                    }
                }
                if (bits > 0)
                {
                    int32_t below = _compare_with_halfway(binary, number, bits - 1, places);
                    if (below < 0 || (below == 0 && !((bits - 1) & 1)))
                    {
                        bits--;
                        continue;
                    }
                }
                return bits;
            }
            PYCO_SCRIPT_ASSERT(false, "an exact rounding settles within a few ulps of its candidate");
            return bits;
        }

        static uint64_t _round(const _binary_t &binary, const decimal_number_t &number, uint64_t *places)
        {
            if (number.significand == 0)
            {
                return 0;
            }
            _adjusted_t answer = _compute_float(binary, number.exponent, number.significand);
            if (answer.decided && number.truncated)
            {
                // The value lies in [w, w + 1) * 10^q: one answer for both ends settles it.
                _adjusted_t above = _compute_float(binary, number.exponent, number.significand + 1);
                answer.decided = above.decided && above.mantissa == answer.mantissa && above.power2 == answer.power2;
            }
            uint64_t bits = _bits_of(binary, answer);
            return answer.decided ? bits : _exact_bits(binary, number, bits, places);
        }

        float64_t round_to_float64(const decimal_number_t &number)
        {
            uint64_t bits = _round(_BINARY64, number, nullptr) | (number.negative ? uint64_t{1} << 63 : 0);
            float64_t value = 0;
            memcpy(&value, &bits, sizeof(value));
            return value;
        }

        float32_t round_to_float32(const decimal_number_t &number)
        {
            uint32_t bits = static_cast<uint32_t>(_round(_BINARY32, number, nullptr)) | (number.negative ? uint32_t{1} << 31 : 0);
            float32_t value = 0;
            memcpy(&value, &bits, sizeof(value));
            return value;
        }

        // The data grammar of strings.parse_float. False when the text is anything else.
        static bool _scan_float_data(string_view_t text, decimal_number_t *number, float_special_t *special)
        {
            *number = {};
            *special = float_special_t::none;
            uint32_t at = 0;
            if (at < text.length && (text.data[at] == '+' || text.data[at] == '-'))
            {
                number->negative = text.data[at] == '-';
                at++;
            }
            string_view_t rest = {.data = text.data + at, .length = text.length - at};
            if (equal(rest, core::text("inf")))
            {
                *special = float_special_t::infinity;
                return true;
            }
            if (equal(rest, core::text("nan")))
            {
                *special = float_special_t::nan;
                return true;
            }
            number->digits = text.data + at;
            uint32_t digit_count = 0;
            bool seen_point = false;
            for (; at < text.length; at++)
            {
                char character = text.data[at];
                if (_is_digit(character))
                {
                    digit_count++;
                    if (seen_point)
                    {
                        number->fraction_digits++;
                    }
                    continue;
                }
                if (character == '.' && !seen_point)
                {
                    seen_point = true;
                    continue;
                }
                break;
            }
            if (digit_count == 0)
            {
                return false;
            }
            number->digits_length = static_cast<uint32_t>(text.data + at - number->digits);
            if (at < text.length)
            {
                if (text.data[at] != 'e' && text.data[at] != 'E')
                {
                    return false;
                }
                at++;
                bool negative = false;
                if (at < text.length && (text.data[at] == '+' || text.data[at] == '-'))
                {
                    negative = text.data[at] == '-';
                    at++;
                }
                if (at == text.length)
                {
                    return false;
                }
                int64_t exponent = 0;
                for (; at < text.length; at++)
                {
                    if (!_is_digit(text.data[at]))
                    {
                        return false;
                    }
                    exponent = _add_exponent_digit(exponent, text.data[at]);
                }
                number->written_exponent = negative ? -exponent : exponent;
            }
            _finish_decimal(number);
            return true;
        }

        bool parse_float64(string_view_t text, float64_t *value, uint64_t *places)
        {
            decimal_number_t number = {};
            float_special_t special = float_special_t::none;
            if (!_scan_float_data(text, &number, &special))
            {
                return false;
            }
            if (special == float_special_t::none)
            {
                uint64_t rounded = _round(_BINARY64, number, places) | (number.negative ? uint64_t{1} << 63 : 0);
                memcpy(value, &rounded, sizeof(*value));
                return true;
            }
            uint64_t bits = special == float_special_t::infinity ? 0x7FF0000000000000ull : 0x7FF8000000000000ull;
            bits |= special == float_special_t::infinity && number.negative ? uint64_t{1} << 63 : 0;
            memcpy(value, &bits, sizeof(*value));
            return true;
        }

        bool parse_float64(string_view_t text, float64_t *value)
        {
            return parse_float64(text, value, nullptr);
        }

        bool parse_float32(string_view_t text, float32_t *value, uint64_t *places)
        {
            decimal_number_t number = {};
            float_special_t special = float_special_t::none;
            if (!_scan_float_data(text, &number, &special))
            {
                return false;
            }
            if (special == float_special_t::none)
            {
                uint32_t rounded = static_cast<uint32_t>(_round(_BINARY32, number, places)) | (number.negative ? uint32_t{1} << 31 : 0);
                memcpy(value, &rounded, sizeof(*value));
                return true;
            }
            uint32_t bits = special == float_special_t::infinity ? 0x7F800000u : 0x7FC00000u;
            bits |= special == float_special_t::infinity && number.negative ? uint32_t{1} << 31 : 0;
            memcpy(value, &bits, sizeof(*value));
            return true;
        }

        bool parse_float32(string_view_t text, float32_t *value)
        {
            return parse_float32(text, value, nullptr);
        }

        // ---- shortest digits (Schubfach) ----------------------------------------------------------------------------

        constexpr uint64_t _MASK_63 = (uint64_t{1} << 63) - 1;

        static int32_t _floor_log10_pow2(int32_t exponent)
        {
            return static_cast<int32_t>((exponent * 661971961083ll) >> 41);
        }

        static int32_t _floor_log10_three_quarters_pow2(int32_t exponent)
        {
            return static_cast<int32_t>((exponent * 661971961083ll - 274743187321ll) >> 41);
        }

        static int32_t _floor_log2_pow10(int32_t exponent)
        {
            return static_cast<int32_t>((exponent * 913124641741ll) >> 38);
        }

        // floor(g * cp / 2^127), with its lowest bit set when anything was dropped: the product rounded to odd.
        static uint64_t _round_to_odd(uint64_t g1, uint64_t g0, uint64_t cp)
        {
            uint128_t low = multiply_128(g0, cp);
            uint128_t high = multiply_128(g1, cp);
            uint64_t z = (high.low >> 1) + low.high;
            uint64_t result = high.high + (z >> 63);
            return result | (((z & _MASK_63) + _MASK_63) >> 63);
        }

        static shortest_t _without_trailing_zeros(uint64_t digits, int32_t exponent)
        {
            while (digits % 10 == 0)
            {
                digits /= 10;
                exponent++;
            }
            return {.digits = digits, .exponent = exponent};
        }

        // The shortest decimal in the rounding interval of c * 2^q, nearest it, ties to even (Giulietti's toDecimal).
        // `smallest_significand` and `smallest_exponent` are the format's normal 2^(P-1) and its denormal exponent.
        static shortest_t _to_decimal(int32_t q, uint64_t c, int32_t decimal_shift, uint64_t smallest_significand, int32_t smallest_exponent)
        {
            uint64_t odd = c & 1;
            uint64_t scaled = c << 2;
            uint64_t scaled_right = scaled + 2;
            uint64_t scaled_left = 0;
            int32_t k = 0;
            if (c != smallest_significand || q == smallest_exponent)
            {
                scaled_left = scaled - 2;
                k = _floor_log10_pow2(q);
            }
            else
            {
                scaled_left = scaled - 1; // at a power of two the gap below is half the gap above
                k = _floor_log10_three_quarters_pow2(q);
            }
            int32_t h = q + _floor_log2_pow10(-k) + 2;
            uint32_t index = static_cast<uint32_t>(2 * (k - SCHUBFACH_K_SMALLEST));
            uint64_t g1 = SCHUBFACH_G[index];
            uint64_t g0 = SCHUBFACH_G[index + 1];
            uint64_t value = _round_to_odd(g1, g0, scaled << h);
            uint64_t left = _round_to_odd(g1, g0, scaled_left << h);
            uint64_t right = _round_to_odd(g1, g0, scaled_right << h);
            uint64_t s = value >> 2;
            // One digit fewer: the multiples of ten either side of s. Java's toDecimal tries them only from s >= 100,
            // since its output keeps at least two digits; the shortest digits need them from s >= 10, which only
            // the smallest denormals reach. The interval spans less than ten units, so at most one can be in it.
            if (s >= 10)
            {
                uint64_t down = 10 * multiply_128(s, 115292150460684698ull << 4).high;
                uint64_t up = down + 10;
                bool down_in = left + odd <= down << 2;
                bool up_in = (up << 2) + odd <= right;
                if (down_in != up_in)
                {
                    return _without_trailing_zeros(down_in ? down : up, k);
                }
            }
            uint64_t t = s + 1;
            bool s_in = left + odd <= s << 2;
            bool t_in = (t << 2) + odd <= right;
            if (s_in != t_in)
            {
                return _without_trailing_zeros(s_in ? s : t, k + decimal_shift);
            }
            int64_t comparison = static_cast<int64_t>(value - ((s + t) << 1));
            return _without_trailing_zeros(comparison < 0 || (comparison == 0 && (s & 1) == 0) ? s : t, k + decimal_shift);
        }

        // Shared by both widths: a positive finite nonzero float as its stored exponent field and fraction field.
        static shortest_t _shortest(uint64_t exponent_field, uint64_t fraction, int32_t precision, int32_t smallest_exponent)
        {
            uint64_t smallest_significand = uint64_t{1} << (precision - 1);
            if (exponent_field != 0)
            {
                int32_t shift = -smallest_exponent + 1 - static_cast<int32_t>(exponent_field);
                uint64_t c = smallest_significand | fraction;
                // An integer below 2^P: its own digits.
                if (shift > 0 && shift < precision)
                {
                    uint64_t integer = c >> shift;
                    if (integer << shift == c)
                    {
                        return _without_trailing_zeros(integer, 0);
                    }
                }
                return _to_decimal(-shift, c, 0, smallest_significand, smallest_exponent);
            }
            // A denormal. Java's toDecimal renders the smallest few with an extra digit for its own output rules; the
            // shortest digits come from the regular path.
            return _to_decimal(smallest_exponent, fraction, 0, smallest_significand, smallest_exponent);
        }

        shortest_t shortest(float64_t value)
        {
            uint64_t bits = 0;
            memcpy(&bits, &value, sizeof(bits));
            PYCO_SCRIPT_ASSERT((bits & _MASK_63) != 0 && ((bits >> 52) & 0x7FF) != 0x7FF, "a finite nonzero float");
            return _shortest((bits >> 52) & 0x7FF, bits & ((uint64_t{1} << 52) - 1), 53, -1074);
        }

        shortest_t shortest(float32_t value)
        {
            uint32_t bits = 0;
            memcpy(&bits, &value, sizeof(bits));
            PYCO_SCRIPT_ASSERT((bits & 0x7FFFFFFFu) != 0 && ((bits >> 23) & 0xFF) != 0xFF, "a finite nonzero float");
            return _shortest((bits >> 23) & 0xFF, bits & ((uint32_t{1} << 23) - 1), 24, -149);
        }

        // ---- formatting ---------------------------------------------------------------------------------------------

        static uint32_t _unsigned_digits(uint64_t value, uint32_t base, char *out) // most significant first
        {
            char reversed[64];
            uint32_t count = 0;
            do
            {
                uint32_t digit = static_cast<uint32_t>(value % base);
                reversed[count++] = static_cast<char>(digit < 10 ? '0' + digit : 'a' + digit - 10);
                value /= base;
            } while (value);
            for (uint32_t index = 0; index < count; index++)
            {
                out[index] = reversed[count - 1 - index];
            }
            return count;
        }

        // A number's text without its sign, in pieces written straight into the builder, so a precision of any size
        // needs no buffer: the leading digits, a `.` and the fraction digits the value has, zeros to fill the
        // precision, then an exponent.
        struct _number_text_t
        {
            string_view_t lead;
            bool point;
            string_view_t fraction;
            uint32_t zeros;
            string_view_t exponent;
        };

        // The sign and the text, padded to `width`: zeros between them, or spaces before both. Refused with the
        // builder as it was.
        static bool _append_padded(string_builder_t *builder, bool negative, const _number_text_t &text, uint32_t width, bool zero_pad)
        {
            uint64_t used = static_cast<uint64_t>(text.lead.length) + (text.point ? 1 : 0) + text.fraction.length + text.zeros + text.exponent.length + (negative ? 1 : 0);
            uint32_t padding = width > used ? static_cast<uint32_t>(width - used) : 0;
            uint32_t count_before = builder->bytes.count;
            bool done = zero_pad || append_repeated(builder, ' ', padding);
            done = done && (!negative || append_byte(builder, '-'));
            done = done && (!zero_pad || append_repeated(builder, '0', padding));
            done = done && append(builder, text.lead);
            done = done && (!text.point || append_byte(builder, '.'));
            done = done && append(builder, text.fraction);
            done = done && append_repeated(builder, '0', text.zeros);
            done = done && append(builder, text.exponent);
            if (!done)
            {
                builder->bytes.count = count_before; // as it was
            }
            return done;
        }

        static bool _append_padded(string_builder_t *builder, bool negative, string_view_t body, uint32_t width, bool zero_pad)
        {
            return _append_padded(builder, negative, {.lead = body}, width, zero_pad);
        }

        bool append_unsigned(string_builder_t *builder, uint64_t value, const integer_format_t &format)
        {
            char digits[64];
            uint32_t base = format.base ? format.base : 10;
            PYCO_SCRIPT_ASSERT(base == 10 || base == 16 || base == 2, "base 10, 16 or 2");
            uint32_t count = _unsigned_digits(value, base, digits);
            return _append_padded(builder, false, {.data = digits, .length = count}, format.width, format.zero_pad);
        }

        bool append_integer(string_builder_t *builder, int64_t value, const integer_format_t &format)
        {
            char digits[64];
            uint32_t base = format.base ? format.base : 10;
            PYCO_SCRIPT_ASSERT(base == 10 || base == 16 || base == 2, "base 10, 16 or 2");
            uint64_t magnitude = value < 0 ? ~static_cast<uint64_t>(value) + 1 : static_cast<uint64_t>(value);
            uint32_t count = _unsigned_digits(magnitude, base, digits);
            return _append_padded(builder, value < 0, {.data = digits, .length = count}, format.width, format.zero_pad);
        }

        // The exponent of scientific forms: `e`, its sign and at least two digits.
        static uint32_t _exponent_text(int32_t exponent, char *out)
        {
            uint32_t count = 0;
            out[count++] = 'e';
            out[count++] = exponent < 0 ? '-' : '+';
            uint32_t magnitude = static_cast<uint32_t>(exponent < 0 ? -exponent : exponent);
            if (magnitude < 10)
            {
                out[count++] = '0';
            }
            count += _unsigned_digits(magnitude, 10, out + count);
            return count;
        }

        // 03's text form of digits * 10^exponent: positional for a scientific exponent from -4 below 16, else
        // scientific.
        static uint32_t _shortest_text(shortest_t value, char *out)
        {
            char digits[24];
            uint32_t count = _unsigned_digits(value.digits, 10, digits);
            int32_t scientific = value.exponent + static_cast<int32_t>(count) - 1;
            uint32_t length = 0;
            if (scientific >= -4 && scientific < 16)
            {
                if (scientific >= 0)
                {
                    uint32_t whole = static_cast<uint32_t>(scientific) + 1;
                    for (uint32_t index = 0; index < whole; index++)
                    {
                        out[length++] = index < count ? digits[index] : '0';
                    }
                    out[length++] = '.';
                    if (count > whole)
                    {
                        for (uint32_t index = whole; index < count; index++)
                        {
                            out[length++] = digits[index];
                        }
                    }
                    else
                    {
                        out[length++] = '0';
                    }
                }
                else
                {
                    out[length++] = '0';
                    out[length++] = '.';
                    for (int32_t zero = 0; zero < -scientific - 1; zero++)
                    {
                        out[length++] = '0';
                    }
                    for (uint32_t index = 0; index < count; index++)
                    {
                        out[length++] = digits[index];
                    }
                }
                return length;
            }
            out[length++] = digits[0];
            if (count > 1)
            {
                out[length++] = '.';
                for (uint32_t index = 1; index < count; index++)
                {
                    out[length++] = digits[index];
                }
            }
            return length + _exponent_text(scientific, out + length);
        }

        // A float's exact decimal value as digits and the count of them after the point: value = digits * 10^-after.
        struct _exact_t
        {
            char digits[1300];
            uint32_t count;
            uint32_t after; // digits after the point
        };

        static void _exact(uint64_t mantissa, int64_t exponent, _exact_t *exact)
        {
            _big_t value;
            _big_set(&value, mantissa);
            if (exponent >= 0)
            {
                _big_shift_left(&value, static_cast<uint32_t>(exponent));
                exact->after = 0;
            }
            else
            {
                // m / 2^n = m * 5^n / 10^n
                _big_multiply_power_of_five(&value, static_cast<uint32_t>(-exponent));
                exact->after = static_cast<uint32_t>(-exponent);
            }
            exact->count = _big_decimal(&value, exact->digits, sizeof(exact->digits));
        }

        // Rounds the digit string to keep `keep` digits from the left, half to even on what is dropped. Returns
        // whether a carry added a digit in front ("999" kept to 2 becomes "100").
        static bool _round_digits(char *digits, uint32_t count, uint32_t keep)
        {
            if (keep >= count)
            {
                return false;
            }
            bool up = false;
            char first_dropped = digits[keep];
            if (first_dropped > '5')
            {
                up = true;
            }
            else if (first_dropped == '5')
            {
                bool more = false;
                for (uint32_t index = keep + 1; index < count && !more; index++)
                {
                    more = digits[index] != '0';
                }
                up = more || (keep > 0 && ((digits[keep - 1] - '0') & 1)); // a tie goes to the even last digit
            }
            if (!up)
            {
                return false;
            }
            for (uint32_t index = keep; index-- > 0;)
            {
                if (digits[index] != '9')
                {
                    digits[index]++;
                    return false;
                }
                digits[index] = '0';
            }
            return true; // every kept digit was 9: a 1 goes in front
        }

        struct _float_parts_t
        {
            bool negative;
            bool nan;
            bool infinite;
            bool zero;
            uint64_t mantissa; // with the implicit bit
            int64_t exponent;  // value = mantissa * 2^exponent
        };

        static bool _append_float(string_builder_t *builder, const _float_parts_t &parts, bool is_float32, float64_t as64, float32_t as32, const float_format_t &format)
        {
            // What the format bounds, never the precision: a shortest form, an exponent, or a fixed form's whole part.
            char text[320];
            uint32_t length = 0;
            if (parts.nan || parts.infinite)
            {
                const char *word = parts.nan ? "nan" : "inf";
                return _append_padded(builder, parts.negative && !parts.nan, core::text(word), format.width, false);
            }
            if (format.form == float_form_t::shortest || (format.form == float_form_t::scientific && !format.has_precision))
            {
                if (parts.zero)
                {
                    if (format.form == float_form_t::shortest)
                    {
                        memcpy(text, "0.0", 3);
                        length = 3;
                    }
                    else
                    {
                        memcpy(text, "0e+00", 5);
                        length = 5;
                    }
                }
                else
                {
                    shortest_t digits = is_float32 ? shortest(as32 < 0 ? -as32 : as32) : shortest(as64 < 0 ? -as64 : as64);
                    if (format.form == float_form_t::shortest)
                    {
                        length = _shortest_text(digits, text);
                    }
                    else
                    {
                        char raw[24];
                        uint32_t count = _unsigned_digits(digits.digits, 10, raw);
                        text[length++] = raw[0];
                        if (count > 1)
                        {
                            text[length++] = '.';
                            memcpy(text + length, raw + 1, count - 1);
                            length += count - 1;
                        }
                        length += _exponent_text(digits.exponent + static_cast<int32_t>(count) - 1, text + length);
                    }
                }
                return _append_padded(builder, parts.negative, {.data = text, .length = length}, format.width, format.zero_pad);
            }
            // Fixed and scientific with a precision: the exact digits, rounded as a string.
            _exact_t exact = {};
            if (parts.zero)
            {
                exact.digits[0] = '0';
                exact.count = 1;
                exact.after = 0;
            }
            else
            {
                _exact(parts.mantissa, parts.exponent, &exact);
            }
            // The digits the value has are at most the exact expansion's; the rest of the precision is zeros, which go
            // straight into the builder.
            _number_text_t number = {.point = format.precision > 0};
            if (format.form == float_form_t::fixed)
            {
                // Make sure there is a digit before the point.
                if (exact.count <= exact.after)
                {
                    uint32_t missing = exact.after + 1 - exact.count;
                    memmove(exact.digits + missing, exact.digits, exact.count);
                    memset(exact.digits, '0', missing);
                    exact.count += missing;
                }
                uint32_t whole = exact.count - exact.after;
                bool carried = static_cast<uint64_t>(whole) + format.precision < exact.count && _round_digits(exact.digits, exact.count, whole + format.precision);
                // The whole part, with a carry's 1 in front and its leading zeros dropped but one. It is at most a
                // float's largest whole part and a carry, 310 digits.
                PYCO_SCRIPT_ASSERT(whole + 1 <= sizeof(text), "a float's whole part fits");
                if (carried)
                {
                    text[length++] = '1';
                }
                memcpy(text + length, exact.digits, whole);
                length += whole;
                uint32_t start = 0;
                while (start + 1 < length && text[start] == '0')
                {
                    start++;
                }
                number.lead = {.data = text + start, .length = length - start};
                uint32_t available = exact.count - whole;
                uint32_t shown = format.precision < available ? format.precision : available;
                number.fraction = {.data = exact.digits + whole, .length = shown};
                number.zeros = format.precision - shown;
            }
            else
            {
                // Scientific: precision + 1 significant digits.
                uint32_t first = 0;
                while (first + 1 < exact.count && exact.digits[first] == '0')
                {
                    first++;
                }
                char *significant = exact.digits + first;
                uint32_t count = exact.count - first;
                int32_t scientific = static_cast<int32_t>(count) - 1 - static_cast<int32_t>(exact.after);
                if (parts.zero)
                {
                    scientific = 0;
                }
                if (static_cast<uint64_t>(format.precision) + 1 < count && _round_digits(significant, count, format.precision + 1))
                {
                    significant[0] = '1'; // every kept digit was 9 and is now 0
                    scientific++;
                }
                number.lead = {.data = significant, .length = 1};
                uint32_t available = count - 1;
                uint32_t shown = format.precision < available ? format.precision : available;
                number.fraction = {.data = significant + 1, .length = shown};
                number.zeros = format.precision - shown;
                length = _exponent_text(scientific, text);
                number.exponent = {.data = text, .length = length};
            }
            return _append_padded(builder, parts.negative, number, format.width, format.zero_pad);
        }

        bool append_float(string_builder_t *builder, float64_t value, const float_format_t &format)
        {
            uint64_t bits = 0;
            memcpy(&bits, &value, sizeof(bits));
            uint64_t field = (bits >> 52) & 0x7FF;
            uint64_t fraction = bits & ((uint64_t{1} << 52) - 1);
            _float_parts_t parts = {.negative = (bits >> 63) != 0, .nan = field == 0x7FF && fraction, .infinite = field == 0x7FF && !fraction, .zero = !field && !fraction};
            parts.mantissa = field ? fraction | (uint64_t{1} << 52) : fraction;
            parts.exponent = (field ? static_cast<int64_t>(field) : 1) - 1075;
            return _append_float(builder, parts, false, value, 0.0f, format);
        }

        bool append_float(string_builder_t *builder, float32_t value, const float_format_t &format)
        {
            uint32_t bits = 0;
            memcpy(&bits, &value, sizeof(bits));
            uint32_t field = (bits >> 23) & 0xFF;
            uint32_t fraction = bits & ((uint32_t{1} << 23) - 1);
            _float_parts_t parts = {.negative = (bits >> 31) != 0, .nan = field == 0xFF && fraction, .infinite = field == 0xFF && !fraction, .zero = !field && !fraction};
            parts.mantissa = field ? fraction | (uint32_t{1} << 23) : fraction;
            parts.exponent = (field ? static_cast<int64_t>(field) : 1) - 150;
            return _append_float(builder, parts, true, 0.0, value, format);
        }

        // ---- format specifiers --------------------------------------------------------------------------------------

        // The decimal digits at `*at`, their value held at one past FORMAT_FIELD_MAXIMUM; false when there are none.
        static bool _specifier_digits(string_view_t text, uint32_t *at, uint32_t *value)
        {
            uint64_t read = 0;
            uint32_t first = *at;
            while (*at < text.length && text.data[*at] >= '0' && text.data[*at] <= '9')
            {
                read = read * 10 + static_cast<uint64_t>(text.data[*at] - '0');
                read = read <= FORMAT_FIELD_MAXIMUM ? read : uint64_t{FORMAT_FIELD_MAXIMUM} + 1;
                (*at)++;
            }
            *value = static_cast<uint32_t>(read);
            return *at > first;
        }

        specifier_error_t parse_format_specifier(string_view_t text, format_specifier_t *specifier)
        {
            *specifier = {};
            uint32_t at = 0;
            if (at < text.length && text.data[at] == '0')
            {
                specifier->zero_pad = true;
                at++;
            }
            specifier->has_width = _specifier_digits(text, &at, &specifier->width);
            specifier->padding_end = at;
            if (at < text.length && text.data[at] == '.')
            {
                at++;
                if (!_specifier_digits(text, &at, &specifier->precision))
                {
                    return specifier_error_t::unknown;
                }
                specifier->has_precision = true;
            }
            specifier->precision_end = at;
            if (at < text.length)
            {
                char letter = text.data[at];
                specifier->letter = letter == 'x' ? specifier_letter_t::hexadecimal : letter == 'b' ? specifier_letter_t::binary : letter == 'e' ? specifier_letter_t::scientific : specifier_letter_t::none;
                if (specifier->letter != specifier_letter_t::none)
                {
                    at++;
                }
                else if ((letter == 'f' || letter == 'd') && at + 1 == text.length)
                {
                    return specifier_error_t::python_form;
                }
            }
            return at == text.length ? specifier_error_t::none : specifier_error_t::unknown;
        }

        integer_format_t integer_format(const format_specifier_t &specifier)
        {
            uint32_t base = specifier.letter == specifier_letter_t::hexadecimal ? 16 : specifier.letter == specifier_letter_t::binary ? 2 : 10;
            return {.base = base, .width = specifier.width, .zero_pad = specifier.zero_pad};
        }

        float_format_t float_format(const format_specifier_t &specifier)
        {
            float_form_t form = specifier.letter == specifier_letter_t::scientific ? float_form_t::scientific : specifier.has_precision ? float_form_t::fixed : float_form_t::shortest;
            return {.form = form, .precision = specifier.precision, .has_precision = specifier.has_precision, .width = specifier.width, .zero_pad = specifier.zero_pad};
        }
    } // namespace core
} // namespace pyco_script
