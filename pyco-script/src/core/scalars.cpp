// core/scalars.cpp - the float remainder (scalars.h), which every other scalar operation leaves to C's own operators.
//
// The library has no libm (cmake/pyco_script_dependency_check.cmake), so fmod is Pyco Script's own, from its definition
// in IEEE 754 and C (7.12.10.1): x - n * y, n the quotient x / y truncated, which is always exact. With x = mx * 2^ex
// and y = my * 2^ey, their significands mx and my integers with the implicit bit at one place, and ex >= ey, the
// remainder is 2^ey * ((mx * 2^(ex - ey)) mod my). That modulus is reached by doubling: start from mx mod my, then
// ex - ey times double the remainder and take my off when it fits, each step exact in the significands' width.

#include "../internal.h"

namespace pyco_script
{
    namespace core
    {
        // A float's parts as an integer significand with its implicit bit at `stored_bits` and the exponent of its
        // last bit: a subnormal's shifted up to the implicit bit, its exponent going below 1 by as much.
        template <typename B>
        struct _unpacked_t
        {
            B significand;
            int32_t exponent;
        };

        template <typename B, uint32_t stored_bits, uint32_t exponent_bits>
        static _unpacked_t<B> _unpack(B magnitude)
        {
            constexpr B implicit_bit = static_cast<B>(static_cast<B>(1) << stored_bits);
            _unpacked_t<B> parts = {.significand = static_cast<B>(magnitude & (implicit_bit - 1)), .exponent = static_cast<int32_t>(magnitude >> stored_bits)};
            if (parts.exponent != 0)
            {
                parts.significand = static_cast<B>(parts.significand | implicit_bit);
                return parts;
            }
            parts.exponent = 1;
            while ((parts.significand & implicit_bit) == 0)
            {
                parts.significand = static_cast<B>(parts.significand << 1);
                parts.exponent--;
            }
            return parts;
        }

        // A magnitude from a significand below 2^(stored_bits + 1) and its exponent: normalized while the exponent
        // allows, a subnormal's shifted down past it. Exact, since a remainder never has more bits than its divisor.
        template <typename B, uint32_t stored_bits>
        static B _pack(B significand, int32_t exponent)
        {
            constexpr B implicit_bit = static_cast<B>(static_cast<B>(1) << stored_bits);
            while ((significand & implicit_bit) == 0 && exponent > 1)
            {
                significand = static_cast<B>(significand << 1);
                exponent--;
            }
            if (exponent >= 1 && (significand & implicit_bit) != 0)
            {
                return static_cast<B>((significand - implicit_bit) | (static_cast<B>(exponent) << stored_bits));
            }
            return static_cast<B>(significand >> static_cast<uint32_t>(1 - exponent));
        }

        // One routine for both widths: `F` the float, `B` its bits, with `stored_bits` stored after the implicit bit
        // and `exponent_bits` of exponent.
        template <typename F, typename B, uint32_t stored_bits, uint32_t exponent_bits>
        static F _remainder(F dividend, F divisor)
        {
            constexpr uint32_t width = sizeof(B) * 8;
            constexpr B sign_bit = static_cast<B>(static_cast<B>(1) << (width - 1));
            constexpr B infinity_bits = static_cast<B>(((static_cast<B>(1) << exponent_bits) - 1) << stored_bits);
            B dividend_bits = 0;
            B divisor_bits = 0;
            memcpy(&dividend_bits, &dividend, sizeof(B));
            memcpy(&divisor_bits, &divisor, sizeof(B));
            B dividend_magnitude = static_cast<B>(dividend_bits & ~sign_bit);
            B divisor_magnitude = static_cast<B>(divisor_bits & ~sign_bit);
            // An invalid operation, `x % 0`, `inf % y` or either a NaN: the NaN the hardware gives for one.
            if (divisor_magnitude == 0 || divisor_magnitude > infinity_bits || dividend_magnitude >= infinity_bits)
            {
                F product = dividend * divisor;
                return product / product;
            }
            // Below the divisor the dividend is its own remainder, `x % inf` included; equal to it, a zero of its sign.
            if (dividend_magnitude < divisor_magnitude)
            {
                return dividend;
            }
            if (dividend_magnitude == divisor_magnitude)
            {
                return static_cast<F>(0) * dividend;
            }
            _unpacked_t<B> numerator = _unpack<B, stored_bits, exponent_bits>(dividend_magnitude);
            _unpacked_t<B> denominator = _unpack<B, stored_bits, exponent_bits>(divisor_magnitude);
            // Both significands lie in [2^stored_bits, 2^(stored_bits + 1)), so one subtraction makes the first
            // remainder, and each doubling stays below 2^(stored_bits + 2), within the width.
            B remainder = numerator.significand >= denominator.significand ? static_cast<B>(numerator.significand - denominator.significand) : numerator.significand;
            for (int32_t doublings = numerator.exponent - denominator.exponent; doublings > 0 && remainder != 0; doublings--)
            {
                remainder = static_cast<B>(remainder << 1);
                if (remainder >= denominator.significand)
                {
                    remainder = static_cast<B>(remainder - denominator.significand);
                }
            }
            if (remainder == 0)
            {
                return static_cast<F>(0) * dividend;
            }
            B result_bits = static_cast<B>(_pack<B, stored_bits>(remainder, denominator.exponent) | (dividend_bits & sign_bit));
            F result = 0;
            memcpy(&result, &result_bits, sizeof(B));
            return result;
        }

        float32_t float_remainder(float32_t dividend, float32_t divisor)
        {
            return _remainder<float32_t, uint32_t, 23, 8>(dividend, divisor);
        }

        float64_t float_remainder(float64_t dividend, float64_t divisor)
        {
            return _remainder<float64_t, uint64_t, 52, 11>(dividend, divisor);
        }
    } // namespace core
} // namespace pyco_script
