#pragma once
// core/scalars.h - docs/language 03's operations on scalars, each defined once (plans/003 04 K2), and the exact
// integers constant expressions compute with (V11, 04 R4). internal.h includes this file after numbers.h; include
// internal.h, not this.
//
// **The constant folder, the IR's folding and the VM's handlers all call these,** so a folded constant is the value the
// same operation gives when it runs, by construction. The typed operations are templates over the C types of Pyco
// Script's scalars (int8_t to uint64_t, float32_t, float64_t and bool) and are defined here, so a handler inlines them.
// Each is defined for every input: it gives 03's result or names its trap, and never relies on behavior C leaves
// undefined. Comparisons, `&`, `|`, `^` and `~` are C's own operators on these types, which already give 03's results
// (IEEE 754 comparisons for floats), so they have no function here.
//
// The exact integers are the untyped integer constants of 02 and 03: every value below 2^128 in magnitude, which a
// sign and a 128-bit magnitude hold without a compiler's 128-bit type (MSVC has none). Their operations are in
// core/exact_integer.cpp, and the float remainder in core/scalars.cpp.

#include <string.h>

namespace pyco_script
{
    namespace core
    {
        // ---- the typed operations -----------------------------------------------------------------------------------

        // The traps 03's operations can raise; the VM names them as 20's catalogue does.
        enum class scalar_trap_t : uint32_t
        {
            none = 0,
            integer_overflow,
            division_by_zero,
            shift_out_of_range,
            conversion_out_of_range,
        };

        // What the operations need to know of a scalar type. Only Pyco Script's own scalar types have one; any other
        // type is not a scalar_type, so the templates below never compete with exact_integer_t's overloads of the same
        // names.
        template <typename T>
        struct scalar_traits_t
        {
            static constexpr bool is_scalar = false;
        };

        template <typename T>
        concept scalar_type = scalar_traits_t<T>::is_scalar;

        template <>
        struct scalar_traits_t<int8_t>
        {
            static constexpr bool is_scalar = true;
            static constexpr bool is_integer = true;
            static constexpr bool is_signed = true;
            static constexpr uint32_t bits = 8;
            static constexpr int8_t minimum = -128;
            static constexpr int8_t maximum = 127;
            using unsigned_t = uint8_t;
        };

        template <>
        struct scalar_traits_t<int16_t>
        {
            static constexpr bool is_scalar = true;
            static constexpr bool is_integer = true;
            static constexpr bool is_signed = true;
            static constexpr uint32_t bits = 16;
            static constexpr int16_t minimum = -32768;
            static constexpr int16_t maximum = 32767;
            using unsigned_t = uint16_t;
        };

        template <>
        struct scalar_traits_t<int32_t>
        {
            static constexpr bool is_scalar = true;
            static constexpr bool is_integer = true;
            static constexpr bool is_signed = true;
            static constexpr uint32_t bits = 32;
            static constexpr int32_t minimum = INT32_MIN;
            static constexpr int32_t maximum = INT32_MAX;
            using unsigned_t = uint32_t;
        };

        template <>
        struct scalar_traits_t<int64_t>
        {
            static constexpr bool is_scalar = true;
            static constexpr bool is_integer = true;
            static constexpr bool is_signed = true;
            static constexpr uint32_t bits = 64;
            static constexpr int64_t minimum = INT64_MIN;
            static constexpr int64_t maximum = INT64_MAX;
            using unsigned_t = uint64_t;
        };

        template <>
        struct scalar_traits_t<uint8_t>
        {
            static constexpr bool is_scalar = true;
            static constexpr bool is_integer = true;
            static constexpr bool is_signed = false;
            static constexpr uint32_t bits = 8;
            static constexpr uint8_t minimum = 0;
            static constexpr uint8_t maximum = UINT8_MAX;
            using unsigned_t = uint8_t;
        };

        template <>
        struct scalar_traits_t<uint16_t>
        {
            static constexpr bool is_scalar = true;
            static constexpr bool is_integer = true;
            static constexpr bool is_signed = false;
            static constexpr uint32_t bits = 16;
            static constexpr uint16_t minimum = 0;
            static constexpr uint16_t maximum = UINT16_MAX;
            using unsigned_t = uint16_t;
        };

        template <>
        struct scalar_traits_t<uint32_t>
        {
            static constexpr bool is_scalar = true;
            static constexpr bool is_integer = true;
            static constexpr bool is_signed = false;
            static constexpr uint32_t bits = 32;
            static constexpr uint32_t minimum = 0;
            static constexpr uint32_t maximum = UINT32_MAX;
            using unsigned_t = uint32_t;
        };

        template <>
        struct scalar_traits_t<uint64_t>
        {
            static constexpr bool is_scalar = true;
            static constexpr bool is_integer = true;
            static constexpr bool is_signed = false;
            static constexpr uint32_t bits = 64;
            static constexpr uint64_t minimum = 0;
            static constexpr uint64_t maximum = UINT64_MAX;
            using unsigned_t = uint64_t;
        };

        template <>
        struct scalar_traits_t<float32_t>
        {
            static constexpr bool is_scalar = true;
            static constexpr bool is_integer = false;
            static constexpr bool is_signed = true;
            static constexpr uint32_t bits = 32;
            static constexpr uint32_t significand_bits = 24; // with the implicit bit
            using bits_t = uint32_t;
            static constexpr uint32_t CANONICAL_NAN = 0x7FC00000u;
        };

        template <>
        struct scalar_traits_t<float64_t>
        {
            static constexpr bool is_scalar = true;
            static constexpr bool is_integer = false;
            static constexpr bool is_signed = true;
            static constexpr uint32_t bits = 64;
            static constexpr uint32_t significand_bits = 53;
            using bits_t = uint64_t;
            static constexpr uint64_t CANONICAL_NAN = 0x7FF8000000000000ull;
        };

        // `bool` is a scalar for the conversions from it alone (03: 1 for `true`, 0 for `false`); no other operation
        // here takes it.
        template <>
        struct scalar_traits_t<bool>
        {
            static constexpr bool is_scalar = true;
            static constexpr bool is_integer = false;
            static constexpr bool is_signed = false;
            static constexpr uint32_t bits = 8;
        };

        // A float's bits, and the float of some bits.
        inline uint32_t bits_of(float32_t value)
        {
            uint32_t bits = 0;
            memcpy(&bits, &value, sizeof(bits));
            return bits;
        }

        inline uint64_t bits_of(float64_t value)
        {
            uint64_t bits = 0;
            memcpy(&bits, &value, sizeof(bits));
            return bits;
        }

        inline float32_t float32_of(uint32_t bits)
        {
            float32_t value = 0;
            memcpy(&value, &bits, sizeof(value));
            return value;
        }

        inline float64_t float64_of(uint64_t bits)
        {
            float64_t value = 0;
            memcpy(&value, &bits, sizeof(value));
            return value;
        }

        // A value as a register holds its bits (evaluate.h), and the value of such bits: an integer's sign-extended or
        // zero-extended by its type, a float's IEEE bits, a bool's 0 or 1, which reads any bits but 0 as true. The
        // evaluator and the VM's handlers both read and write values through these, so the two hold bits alike.
        template <scalar_type T>
        T from_bits(uint64_t bits)
        {
            if constexpr (__is_same(T, float32_t))
            {
                return float32_of(static_cast<uint32_t>(bits));
            }
            else if constexpr (__is_same(T, float64_t))
            {
                return float64_of(bits);
            }
            else if constexpr (__is_same(T, bool))
            {
                return bits != 0;
            }
            else
            {
                return static_cast<T>(bits);
            }
        }

        template <scalar_type T>
        uint64_t to_bits(T value)
        {
            if constexpr (__is_same(T, float32_t) || __is_same(T, float64_t))
            {
                return bits_of(value);
            }
            else if constexpr (__is_same(T, bool))
            {
                return value ? 1 : 0;
            }
            else if constexpr (scalar_traits_t<T>::is_signed)
            {
                return static_cast<uint64_t>(static_cast<int64_t>(value));
            }
            else
            {
                return static_cast<uint64_t>(value);
            }
        }

        // The truncated remainder of floats, C's fmod: exact, with the sign of the dividend; `x % 0.0` and `inf % y`
        // are NaN, and `x % inf` is `x` for a finite `x` (03 "Floats"). The library has no libm, so it is Pyco Script's
        // own.
        float32_t float_remainder(float32_t dividend, float32_t divisor);
        float64_t float_remainder(float64_t dividend, float64_t divisor);

        // `+`, `-` and `*`: the exact result, or integer_overflow when it does not fit the type, signed and unsigned
        // alike. On floats, IEEE 754's rounded result, which never traps.
        template <scalar_type T>
        scalar_trap_t add(T first, T second, T *result)
        {
            using traits = scalar_traits_t<T>;
            if constexpr (!traits::is_integer)
            {
                *result = first + second;
                return scalar_trap_t::none;
            }
            else if constexpr (traits::is_signed && traits::bits < 64)
            {
                int64_t sum = static_cast<int64_t>(first) + static_cast<int64_t>(second);
                if (sum < traits::minimum || sum > traits::maximum)
                {
                    return scalar_trap_t::integer_overflow;
                }
                *result = static_cast<T>(sum);
                return scalar_trap_t::none;
            }
            else if constexpr (traits::is_signed)
            {
                uint64_t sum = static_cast<uint64_t>(first) + static_cast<uint64_t>(second);
                // Overflow is two operands of one sign giving the other.
                if (static_cast<int64_t>((static_cast<uint64_t>(first) ^ sum) & (static_cast<uint64_t>(second) ^ sum)) < 0)
                {
                    return scalar_trap_t::integer_overflow;
                }
                *result = static_cast<T>(sum);
                return scalar_trap_t::none;
            }
            else
            {
                uint64_t sum = static_cast<uint64_t>(first) + static_cast<uint64_t>(second);
                if ((traits::bits < 64 && sum > traits::maximum) || sum < static_cast<uint64_t>(first))
                {
                    return scalar_trap_t::integer_overflow;
                }
                *result = static_cast<T>(sum);
                return scalar_trap_t::none;
            }
        }

        template <scalar_type T>
        scalar_trap_t subtract(T first, T second, T *result)
        {
            using traits = scalar_traits_t<T>;
            if constexpr (!traits::is_integer)
            {
                *result = first - second;
                return scalar_trap_t::none;
            }
            else if constexpr (traits::is_signed && traits::bits < 64)
            {
                int64_t difference = static_cast<int64_t>(first) - static_cast<int64_t>(second);
                if (difference < traits::minimum || difference > traits::maximum)
                {
                    return scalar_trap_t::integer_overflow;
                }
                *result = static_cast<T>(difference);
                return scalar_trap_t::none;
            }
            else if constexpr (traits::is_signed)
            {
                uint64_t difference = static_cast<uint64_t>(first) - static_cast<uint64_t>(second);
                // Overflow is operands of different signs giving a result of the second's sign.
                if (static_cast<int64_t>((static_cast<uint64_t>(first) ^ static_cast<uint64_t>(second)) & (static_cast<uint64_t>(first) ^ difference)) < 0)
                {
                    return scalar_trap_t::integer_overflow;
                }
                *result = static_cast<T>(difference);
                return scalar_trap_t::none;
            }
            else
            {
                if (second > first)
                {
                    return scalar_trap_t::integer_overflow;
                }
                *result = static_cast<T>(first - second);
                return scalar_trap_t::none;
            }
        }

        template <scalar_type T>
        scalar_trap_t multiply(T first, T second, T *result)
        {
            using traits = scalar_traits_t<T>;
            if constexpr (!traits::is_integer)
            {
                *result = first * second;
                return scalar_trap_t::none;
            }
            else if constexpr (traits::is_signed && traits::bits <= 32)
            {
                int64_t product = static_cast<int64_t>(first) * static_cast<int64_t>(second);
                if (product < traits::minimum || product > traits::maximum)
                {
                    return scalar_trap_t::integer_overflow;
                }
                *result = static_cast<T>(product);
                return scalar_trap_t::none;
            }
            else if constexpr (traits::is_signed)
            {
                bool negative = (first < 0) != (second < 0);
                uint64_t first_magnitude = first < 0 ? 0 - static_cast<uint64_t>(first) : static_cast<uint64_t>(first);
                uint64_t second_magnitude = second < 0 ? 0 - static_cast<uint64_t>(second) : static_cast<uint64_t>(second);
                uint128_t product = multiply_128(first_magnitude, second_magnitude);
                uint64_t limit = negative ? (1ull << 63) : static_cast<uint64_t>(INT64_MAX);
                if (product.high != 0 || product.low > limit)
                {
                    return scalar_trap_t::integer_overflow;
                }
                *result = static_cast<T>(negative ? 0 - product.low : product.low);
                return scalar_trap_t::none;
            }
            else if constexpr (traits::bits <= 32)
            {
                uint64_t product = static_cast<uint64_t>(first) * static_cast<uint64_t>(second);
                if (product > traits::maximum)
                {
                    return scalar_trap_t::integer_overflow;
                }
                *result = static_cast<T>(product);
                return scalar_trap_t::none;
            }
            else
            {
                uint128_t product = multiply_128(first, second);
                if (product.high != 0)
                {
                    return scalar_trap_t::integer_overflow;
                }
                *result = product.low;
                return scalar_trap_t::none;
            }
        }

        // `/` truncates toward zero; an integer divisor of zero traps with division_by_zero, and the smallest signed
        // value divided by -1 with integer_overflow. On floats, IEEE 754 division, an infinity or NaN for a zero.
        template <scalar_type T>
        scalar_trap_t divide(T dividend, T divisor, T *result)
        {
            using traits = scalar_traits_t<T>;
            if constexpr (!traits::is_integer)
            {
                *result = dividend / divisor;
                return scalar_trap_t::none;
            }
            else
            {
                if (divisor == 0)
                {
                    return scalar_trap_t::division_by_zero;
                }
                if constexpr (traits::is_signed)
                {
                    if (dividend == traits::minimum && divisor == -1)
                    {
                        return scalar_trap_t::integer_overflow;
                    }
                }
                *result = static_cast<T>(dividend / divisor);
                return scalar_trap_t::none;
            }
        }

        // `%` takes the sign of the dividend, so `a == (a / b) * b + a % b`; the smallest signed value's remainder by
        // -1 is 0, which fits, and C leaves undefined. On floats, float_remainder.
        template <scalar_type T>
        scalar_trap_t remainder(T dividend, T divisor, T *result)
        {
            using traits = scalar_traits_t<T>;
            if constexpr (!traits::is_integer)
            {
                *result = float_remainder(dividend, divisor);
                return scalar_trap_t::none;
            }
            else
            {
                if (divisor == 0)
                {
                    return scalar_trap_t::division_by_zero;
                }
                if constexpr (traits::is_signed)
                {
                    if (divisor == -1)
                    {
                        *result = 0;
                        return scalar_trap_t::none;
                    }
                }
                *result = static_cast<T>(dividend % divisor);
                return scalar_trap_t::none;
            }
        }

        // Unary `-`: the smallest signed value traps with integer_overflow; a float's sign flips. Unsigned types have
        // none (E0303): wrapping_negate is theirs.
        template <scalar_type T>
        scalar_trap_t negate(T value, T *result)
        {
            using traits = scalar_traits_t<T>;
            static_assert(traits::is_signed, "unary `-` on an unsigned type is E0303, not an operation");
            if constexpr (traits::is_integer)
            {
                if (value == traits::minimum)
                {
                    return scalar_trap_t::integer_overflow;
                }
                *result = static_cast<T>(-value);
            }
            else
            {
                *result = -value;
            }
            return scalar_trap_t::none;
        }

        // Whether a shift count of any integer type is inside `0` to `width - 1`.
        template <scalar_type T, scalar_type C>
        bool _shift_count_in_range(C count)
        {
            if constexpr (scalar_traits_t<C>::is_signed)
            {
                if (count < 0)
                {
                    return false;
                }
            }
            return static_cast<uint64_t>(count) < scalar_traits_t<T>::bits;
        }

        // `<<` discards the bits shifted out, the sign bit included; `>>` is arithmetic on signed types and logical on
        // unsigned ones. The count may be of any integer type, and outside `0` to `width - 1` it traps with
        // shift_out_of_range.
        template <scalar_type T, scalar_type C>
        scalar_trap_t shift_left(T value, C count, T *result)
        {
            using unsigned_t = typename scalar_traits_t<T>::unsigned_t;
            if (!_shift_count_in_range<T>(count))
            {
                return scalar_trap_t::shift_out_of_range;
            }
            *result = static_cast<T>(static_cast<unsigned_t>(static_cast<unsigned_t>(value) << static_cast<uint32_t>(count)));
            return scalar_trap_t::none;
        }

        template <scalar_type T, scalar_type C>
        scalar_trap_t shift_right(T value, C count, T *result)
        {
            if (!_shift_count_in_range<T>(count))
            {
                return scalar_trap_t::shift_out_of_range;
            }
            // C++20 defines `>>` of a negative value as arithmetic.
            *result = static_cast<T>(value >> static_cast<uint32_t>(count));
            return scalar_trap_t::none;
        }

        // ---- the scalar built-in functions (03 "Built-in functions") ------------------------------------------------

        // The exact result reduced modulo 2^width, as two's complement hardware gives it.
        template <scalar_type T>
        T wrapping_add(T first, T second)
        {
            using unsigned_t = typename scalar_traits_t<T>::unsigned_t;
            return static_cast<T>(static_cast<unsigned_t>(static_cast<unsigned_t>(first) + static_cast<unsigned_t>(second)));
        }

        template <scalar_type T>
        T wrapping_subtract(T first, T second)
        {
            using unsigned_t = typename scalar_traits_t<T>::unsigned_t;
            return static_cast<T>(static_cast<unsigned_t>(static_cast<unsigned_t>(first) - static_cast<unsigned_t>(second)));
        }

        template <scalar_type T>
        T wrapping_multiply(T first, T second)
        {
            using unsigned_t = typename scalar_traits_t<T>::unsigned_t;
            // In 64 bits, so two uint16_t operands are never promoted to an int that their product overflows.
            return static_cast<T>(static_cast<unsigned_t>(static_cast<uint64_t>(static_cast<unsigned_t>(first)) * static_cast<uint64_t>(static_cast<unsigned_t>(second))));
        }

        template <scalar_type T>
        T wrapping_negate(T value)
        {
            return wrapping_subtract(static_cast<T>(0), value);
        }

        // The exact result clamped to the type's range.
        template <scalar_type T>
        T saturating_add(T first, T second)
        {
            using traits = scalar_traits_t<T>;
            T result = 0;
            if (add(first, second, &result) == scalar_trap_t::none)
            {
                return result;
            }
            if constexpr (traits::is_signed)
            {
                return second > 0 ? traits::maximum : traits::minimum;
            }
            else
            {
                return traits::maximum;
            }
        }

        template <scalar_type T>
        T saturating_subtract(T first, T second)
        {
            using traits = scalar_traits_t<T>;
            T result = 0;
            if (subtract(first, second, &result) == scalar_trap_t::none)
            {
                return result;
            }
            if constexpr (traits::is_signed)
            {
                return second < 0 ? traits::maximum : traits::minimum;
            }
            else
            {
                return traits::minimum;
            }
        }

        template <scalar_type T>
        T saturating_multiply(T first, T second)
        {
            using traits = scalar_traits_t<T>;
            T result = 0;
            if (multiply(first, second, &result) == scalar_trap_t::none)
            {
                return result;
            }
            if constexpr (traits::is_signed)
            {
                return (first < 0) != (second < 0) ? traits::minimum : traits::maximum;
            }
            else
            {
                return traits::maximum;
            }
        }

        // -value clamped: the smallest signed value gives the largest, and every unsigned value gives 0.
        template <scalar_type T>
        T saturating_negate(T value)
        {
            using traits = scalar_traits_t<T>;
            if constexpr (traits::is_signed)
            {
                return value == traits::minimum ? traits::maximum : static_cast<T>(-value);
            }
            else
            {
                PYCO_SCRIPT_UNUSED(value); // every unsigned value's negation is at most 0
                return 0;
            }
        }

        // `value`'s bits rotated by `count` modulo the width; a negative count rotates the other way. Never traps.
        template <scalar_type T, scalar_type C>
        T rotate_left(T value, C count)
        {
            using traits = scalar_traits_t<T>;
            using unsigned_t = typename traits::unsigned_t;
            uint32_t by = 0;
            if constexpr (scalar_traits_t<C>::is_signed)
            {
                int64_t modulo = static_cast<int64_t>(count) % static_cast<int64_t>(traits::bits);
                by = static_cast<uint32_t>(modulo < 0 ? modulo + traits::bits : modulo);
            }
            else
            {
                by = static_cast<uint32_t>(static_cast<uint64_t>(count) % traits::bits);
            }
            unsigned_t bits = static_cast<unsigned_t>(value);
            if (by == 0)
            {
                return value;
            }
            return static_cast<T>(static_cast<unsigned_t>(static_cast<unsigned_t>(bits << by) | static_cast<unsigned_t>(bits >> (traits::bits - by))));
        }

        template <scalar_type T, scalar_type C>
        T rotate_right(T value, C count)
        {
            using traits = scalar_traits_t<T>;
            uint32_t by = 0;
            if constexpr (scalar_traits_t<C>::is_signed)
            {
                int64_t modulo = static_cast<int64_t>(count) % static_cast<int64_t>(traits::bits);
                by = static_cast<uint32_t>(modulo < 0 ? modulo + traits::bits : modulo);
            }
            else
            {
                by = static_cast<uint32_t>(static_cast<uint64_t>(count) % traits::bits);
            }
            return rotate_left(value, static_cast<uint32_t>((traits::bits - by) % traits::bits));
        }

        // `min` and `max`. On floats they are IEEE 754-2019's minimum and maximum: NaN if either value is NaN, and -0.0
        // counts as less than 0.0. A NaN first operand needs no test: every comparison with it is false, so the last
        // line returns it.
        template <scalar_type T>
        T minimum(T first, T second)
        {
            if constexpr (!scalar_traits_t<T>::is_integer)
            {
                if (second != second)
                {
                    return second;
                }
                if (first == second)
                {
                    // Equal floats differ at most in the sign of a zero; the minimum takes the negative one.
                    return (bits_of(first) >> (scalar_traits_t<T>::bits - 1)) ? first : second;
                }
            }
            return second < first ? second : first;
        }

        template <scalar_type T>
        T maximum(T first, T second)
        {
            if constexpr (!scalar_traits_t<T>::is_integer)
            {
                if (second != second)
                {
                    return second;
                }
                if (first == second)
                {
                    return (bits_of(first) >> (scalar_traits_t<T>::bits - 1)) ? second : first;
                }
            }
            return second > first ? second : first;
        }

        // `min(max(value, low), high)`, for every input: when `low > high` that is `high`.
        template <scalar_type T>
        T clamp(T value, T low, T high)
        {
            return minimum(maximum(value, low), high);
        }

        // `abs`: the smallest signed value traps with integer_overflow; an unsigned value is itself; a float has its
        // sign cleared, so abs(-0.0) is 0.0 and a NaN stays a NaN.
        template <scalar_type T>
        scalar_trap_t absolute(T value, T *result)
        {
            using traits = scalar_traits_t<T>;
            if constexpr (!traits::is_integer)
            {
                using bits_t = typename traits::bits_t;
                bits_t cleared = static_cast<bits_t>(bits_of(value) & ~(static_cast<bits_t>(1) << (traits::bits - 1)));
                if constexpr (traits::bits == 32)
                {
                    *result = float32_of(cleared);
                }
                else
                {
                    *result = float64_of(cleared);
                }
                return scalar_trap_t::none;
            }
            else if constexpr (traits::is_signed)
            {
                if (value == traits::minimum)
                {
                    return scalar_trap_t::integer_overflow;
                }
                *result = static_cast<T>(value < 0 ? -value : value);
                return scalar_trap_t::none;
            }
            else
            {
                *result = value;
                return scalar_trap_t::none;
            }
        }

        // ---- conversions (03 "Conversions") ------------------------------------------------------------------------

        // Whether an integer, read as a signed or an unsigned 64-bit value, is inside the integer type `To`.
        template <scalar_type To>
        constexpr bool _signed_fits(int64_t value)
        {
            using traits = scalar_traits_t<To>;
            if constexpr (traits::is_signed)
            {
                return value >= static_cast<int64_t>(traits::minimum) && value <= static_cast<int64_t>(traits::maximum);
            }
            else
            {
                return value >= 0 && static_cast<uint64_t>(value) <= static_cast<uint64_t>(traits::maximum);
            }
        }

        template <scalar_type To>
        constexpr bool _unsigned_fits(uint64_t value)
        {
            return value <= static_cast<uint64_t>(scalar_traits_t<To>::maximum);
        }

        // Whether a float truncated toward zero is inside the integer type `To`: false for NaN and the infinities.
        // The bounds are exclusive: just below 2^(width-1), or 2^width unsigned, and just above the smallest value
        // minus 1, which is the smallest value itself where the float can't hold the one below it.
        template <scalar_type To, scalar_type From>
        bool _truncation_fits(From value)
        {
            using traits = scalar_traits_t<To>;
            constexpr uint32_t magnitude_bits = traits::is_signed ? traits::bits - 1 : traits::bits;
            From high = static_cast<From>(1);
            for (uint32_t bit = 0; bit < magnitude_bits; bit++)
            {
                high = high * static_cast<From>(2);
            }
            if constexpr (!traits::is_signed)
            {
                return value > static_cast<From>(-1) && value < high;
            }
            else if constexpr (traits::bits < scalar_traits_t<From>::significand_bits)
            {
                return value > -high - static_cast<From>(1) && value < high;
            }
            else
            {
                return value >= -high && value < high;
            }
        }

        // `T(x)` between scalar types other than to `bool`, which is no conversion (E0310): the exact value, or
        // conversion_out_of_range when `To` can't hold it; a float truncates toward zero, and NaN and the infinities
        // trap. To a float it rounds to nearest, ties to even, and never traps. `bool` gives 0 or 1.
        template <scalar_type To, scalar_type From>
        scalar_trap_t convert(From value, To *result)
        {
            if constexpr (__is_same(From, bool))
            {
                *result = static_cast<To>(value ? 1 : 0);
                return scalar_trap_t::none;
            }
            else
            {
                using to_traits = scalar_traits_t<To>;
                using from_traits = scalar_traits_t<From>;
                if constexpr (to_traits::is_integer && from_traits::is_integer)
                {
                    bool fits = false;
                    if constexpr (from_traits::is_signed)
                    {
                        fits = _signed_fits<To>(static_cast<int64_t>(value));
                    }
                    else
                    {
                        fits = _unsigned_fits<To>(static_cast<uint64_t>(value));
                    }
                    if (!fits)
                    {
                        return scalar_trap_t::conversion_out_of_range;
                    }
                    *result = static_cast<To>(value);
                    return scalar_trap_t::none;
                }
                else if constexpr (to_traits::is_integer)
                {
                    if (!_truncation_fits<To>(value))
                    {
                        return scalar_trap_t::conversion_out_of_range;
                    }
                    *result = static_cast<To>(value);
                    return scalar_trap_t::none;
                }
                else
                {
                    *result = static_cast<To>(value);
                    return scalar_trap_t::none;
                }
            }
        }

        // ---- the deliberate conversions (03 "Deliberate conversions") -----------------------------------------------

        // `saturating_convert[T](x)`: an integer or a float to an integer type, the value clamped to T's range, a float
        // first truncated toward zero, and NaN 0; or float64 to float32, clamped to float32's finite range first.
        template <scalar_type To, scalar_type From>
        To saturating_convert(From value)
        {
            using to_traits = scalar_traits_t<To>;
            using from_traits = scalar_traits_t<From>;
            if constexpr (to_traits::is_integer && from_traits::is_integer)
            {
                To result = 0;
                if (convert(value, &result) == scalar_trap_t::none)
                {
                    return result;
                }
                if constexpr (from_traits::is_signed)
                {
                    return value < 0 ? to_traits::minimum : to_traits::maximum;
                }
                else
                {
                    return to_traits::maximum;
                }
            }
            else if constexpr (to_traits::is_integer)
            {
                if (value != value)
                {
                    return 0;
                }
                To result = 0;
                if (convert(value, &result) == scalar_trap_t::none)
                {
                    return result;
                }
                return value < 0 ? to_traits::minimum : to_traits::maximum;
            }
            else
            {
                static_assert(__is_same(To, float32_t) && __is_same(From, float64_t), "saturating_convert to a float is float64 to float32");
                constexpr float64_t largest = 3.4028234663852886e+38; // float32's largest finite value
                if (value != value)
                {
                    return 0;
                }
                if (value > largest)
                {
                    return static_cast<float32_t>(largest);
                }
                if (value < -largest)
                {
                    return static_cast<float32_t>(-largest);
                }
                return static_cast<float32_t>(value);
            }
        }

        // `wrapping_convert[T](x)`, from an integer type to another: the low bits, the value modulo 2^width read as
        // two's complement.
        template <scalar_type To, scalar_type From>
        To wrapping_convert(From value)
        {
            static_assert(scalar_traits_t<To>::is_integer && scalar_traits_t<From>::is_integer, "wrapping_convert is between integer types");
            return static_cast<To>(static_cast<typename scalar_traits_t<To>::unsigned_t>(static_cast<uint64_t>(value)));
        }

        // `bit_cast[T](x)`, between scalar types of one size: the same bits read as `To`, a NaN giving the canonical
        // quiet NaN's bits, so NaN bits stay unobservable.
        template <scalar_type To, scalar_type From>
        To bit_cast(From value)
        {
            static_assert(sizeof(To) == sizeof(From), "bit_cast is between types of one size (E0318)");
            if constexpr (!scalar_traits_t<From>::is_integer)
            {
                if (value != value)
                {
                    using bits_t = typename scalar_traits_t<From>::bits_t;
                    bits_t canonical = scalar_traits_t<From>::CANONICAL_NAN;
                    To result = 0;
                    memcpy(&result, &canonical, sizeof(result));
                    return result;
                }
            }
            To result = 0;
            memcpy(&result, &value, sizeof(result));
            return result;
        }

        // ---- exact integers (core/exact_integer.cpp) ----------------------------------------------------------------

        // An untyped integer constant: a sign and a magnitude below 2^128 (V11). Zero is never negative, so two equal
        // values have equal fields. Every operation that could leave the bound returns false, with `result` unchanged:
        // that is E9902's "an intermediate value is 2^128 or more", for the checker to report.
        struct exact_integer_t
        {
            uint128_t magnitude;
            bool negative;
        };

        exact_integer_t exact_integer(uint128_t magnitude, bool negative);
        exact_integer_t exact_from_signed(int64_t value);
        exact_integer_t exact_from_unsigned(uint64_t value);
        bool is_zero(const exact_integer_t &value);

        // Negative, zero or positive, by value.
        int32_t compare(const exact_integer_t &first, const exact_integer_t &second);

        bool add(const exact_integer_t &first, const exact_integer_t &second, exact_integer_t *result);
        bool subtract(const exact_integer_t &first, const exact_integer_t &second, exact_integer_t *result);
        bool multiply(const exact_integer_t &first, const exact_integer_t &second, exact_integer_t *result);
        // Truncating toward zero, and the remainder with the dividend's sign, as 03's `/` and `%`. The divisor is not
        // zero: a constant zero divisor is E0306, which the checker reports first.
        exact_integer_t divide(const exact_integer_t &dividend, const exact_integer_t &divisor);
        exact_integer_t remainder(const exact_integer_t &dividend, const exact_integer_t &divisor);
        exact_integer_t negate(const exact_integer_t &value);
        // Shifts are exact (03: `1 << 100` is 2^100). `>>` rounds toward negative infinity, which is what an arithmetic
        // shift of the value's infinite two's complement gives.
        bool shift_left(const exact_integer_t &value, uint64_t count, exact_integer_t *result);
        exact_integer_t shift_right(const exact_integer_t &value, uint64_t count);
        // `&`, `|`, `^` and `~` on the value's infinite two's complement. Each result is between -2^128 and 2^128 - 1,
        // so only -2^128 leaves the bound.
        bool bit_and(const exact_integer_t &first, const exact_integer_t &second, exact_integer_t *result);
        bool bit_or(const exact_integer_t &first, const exact_integer_t &second, exact_integer_t *result);
        bool bit_xor(const exact_integer_t &first, const exact_integer_t &second, exact_integer_t *result);
        bool bit_not(const exact_integer_t &value, exact_integer_t *result);

        // The value as an integer of `bits` bits (8, 16, 32 or 64), signed or not: its two's-complement bits, a
        // negative value's sign-extended to 64, or false when it is outside that type's range.
        bool fits(const exact_integer_t &value, uint32_t bits, bool is_signed, uint64_t *bits_out);
        // The low 64 bits of the value's two's complement, which wrapping_convert and the like keep.
        uint64_t low_bits(const exact_integer_t &value);
        // The value rounded to nearest, ties to even, and whether that was exact. Every value rounds to a finite
        // float64; a float32 of 2^128 - 2^103 or more in magnitude rounds to an infinity, which `finite` says.
        float64_t to_float64(const exact_integer_t &value, bool *exact);
        float32_t to_float32(const exact_integer_t &value, bool *exact, bool *finite);
        // A decimal's exact value truncated toward zero (03: `int(2147483647.0)` is 2147483647), or false when that is
        // 2^128 or more in magnitude.
        bool truncate(const decimal_number_t &number, exact_integer_t *result);
    } // namespace core
} // namespace pyco_script
