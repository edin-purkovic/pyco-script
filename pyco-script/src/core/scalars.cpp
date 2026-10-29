// core/scalars.cpp - the float remainder (scalars.h), which every other scalar operation leaves to C's own operators.
//
// The library has no libm (cmake/pyco_script_dependency_check.cmake), so fmod is Pyco Script's own: the dividend's
// significand is reduced by the divisor's one bit at a time, exactly, as a long division in binary that keeps only the
// remainder. The result is exact in every case, so there is no rounding to get wrong; this is the algorithm of musl's
// fmod.

#include "../internal.h"

namespace pyco_script
{
    namespace core
    {
        // One routine for both widths: `F` the float, `B` its bits, with `significand_bits` stored after the implicit
        // bit and `exponent_bits` of exponent.
        template <typename F, typename B, uint32_t stored_bits, uint32_t exponent_bits>
        static F _remainder(F dividend, F divisor)
        {
            constexpr uint32_t width = sizeof(B) * 8;
            constexpr B exponent_mask = static_cast<B>((static_cast<B>(1) << exponent_bits) - 1);
            constexpr B implicit_bit = static_cast<B>(static_cast<B>(1) << stored_bits);
            B dividend_bits = 0;
            B divisor_bits = 0;
            memcpy(&dividend_bits, &dividend, sizeof(B));
            memcpy(&divisor_bits, &divisor, sizeof(B));
            int32_t dividend_exponent = static_cast<int32_t>((dividend_bits >> stored_bits) & exponent_mask);
            int32_t divisor_exponent = static_cast<int32_t>((divisor_bits >> stored_bits) & exponent_mask);
            B sign = static_cast<B>(dividend_bits >> (width - 1));
            bool divisor_is_nan = divisor != divisor;
            // `x % 0.0`, `inf % y` and anything with a NaN divisor: NaN, computed so a NaN dividend stays one.
            if (static_cast<B>(divisor_bits << 1) == 0 || divisor_is_nan || static_cast<B>(dividend_exponent) == exponent_mask)
            {
                F product = dividend * divisor;
                return product / product;
            }
            // |x| below |y| is x itself, and |x| equal to |y| is a zero of x's sign. This covers `x % inf` too.
            if (static_cast<B>(dividend_bits << 1) <= static_cast<B>(divisor_bits << 1))
            {
                if (static_cast<B>(dividend_bits << 1) == static_cast<B>(divisor_bits << 1))
                {
                    return static_cast<F>(0) * dividend;
                }
                return dividend;
            }
            // The significands with their implicit bit, denormals shifted up to it with their exponents below 1.
            B dividend_significand = 0;
            B divisor_significand = 0;
            if (dividend_exponent == 0)
            {
                for (B probe = static_cast<B>(dividend_bits << (exponent_bits + 1)); (probe >> (width - 1)) == 0; probe = static_cast<B>(probe << 1))
                {
                    dividend_exponent--;
                }
                dividend_significand = static_cast<B>(dividend_bits << static_cast<uint32_t>(1 - dividend_exponent));
            }
            else
            {
                dividend_significand = static_cast<B>((dividend_bits & (implicit_bit - 1)) | implicit_bit);
            }
            if (divisor_exponent == 0)
            {
                for (B probe = static_cast<B>(divisor_bits << (exponent_bits + 1)); (probe >> (width - 1)) == 0; probe = static_cast<B>(probe << 1))
                {
                    divisor_exponent--;
                }
                divisor_significand = static_cast<B>(divisor_bits << static_cast<uint32_t>(1 - divisor_exponent));
            }
            else
            {
                divisor_significand = static_cast<B>((divisor_bits & (implicit_bit - 1)) | implicit_bit);
            }
            // The long division: subtract where it fits, then bring the next bit down.
            for (; dividend_exponent > divisor_exponent; dividend_exponent--)
            {
                B difference = static_cast<B>(dividend_significand - divisor_significand);
                if ((difference >> (width - 1)) == 0)
                {
                    if (difference == 0)
                    {
                        return static_cast<F>(0) * dividend;
                    }
                    dividend_significand = difference;
                }
                dividend_significand = static_cast<B>(dividend_significand << 1);
            }
            B difference = static_cast<B>(dividend_significand - divisor_significand);
            if ((difference >> (width - 1)) == 0)
            {
                if (difference == 0)
                {
                    return static_cast<F>(0) * dividend;
                }
                dividend_significand = difference;
            }
            for (; (dividend_significand >> stored_bits) == 0; dividend_significand = static_cast<B>(dividend_significand << 1))
            {
                dividend_exponent--;
            }
            // Back to a float: normal with its exponent, or denormal shifted down.
            B result_bits = 0;
            if (dividend_exponent > 0)
            {
                result_bits = static_cast<B>((dividend_significand - implicit_bit) | (static_cast<B>(dividend_exponent) << stored_bits));
            }
            else
            {
                result_bits = static_cast<B>(dividend_significand >> static_cast<uint32_t>(1 - dividend_exponent));
            }
            result_bits = static_cast<B>(result_bits | static_cast<B>(sign << (width - 1)));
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
