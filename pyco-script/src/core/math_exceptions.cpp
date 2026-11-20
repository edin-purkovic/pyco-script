// core/math_exceptions.cpp - the correctly rounded float32 functions' tables of undecided inputs (plans/005-data 09
// R3, R21): an object of their own, so that filling a table (math_exceptions.inc, written by exhaustive.py's `tables`)
// leaves core/math_float32.cpp's object, the evaluation the exhaustive full run judges, the same code.
// math_float32.cpp reaches the tables through `math_float32_table` alone.

#include <pyco-script/src/internal.h>

namespace pyco_script
{
    namespace core
    {
        namespace
        {
            using exception_t = math_exception_t;

#include "math_exceptions.inc"
        } // namespace

        const math_exception_t *math_float32_table(math_function_t function, uint32_t *count)
        {
            switch (function)
            {
            case math_function_t::sin:
                *count = SIN_EXCEPTION_COUNT;
                return SIN_EXCEPTIONS;
            case math_function_t::cos:
                *count = COS_EXCEPTION_COUNT;
                return COS_EXCEPTIONS;
            case math_function_t::tan:
                *count = TAN_EXCEPTION_COUNT;
                return TAN_EXCEPTIONS;
            case math_function_t::asin:
                *count = ASIN_EXCEPTION_COUNT;
                return ASIN_EXCEPTIONS;
            case math_function_t::acos:
                *count = ACOS_EXCEPTION_COUNT;
                return ACOS_EXCEPTIONS;
            case math_function_t::atan:
                *count = ATAN_EXCEPTION_COUNT;
                return ATAN_EXCEPTIONS;
            case math_function_t::exp:
                *count = EXP_EXCEPTION_COUNT;
                return EXP_EXCEPTIONS;
            case math_function_t::exp2:
                *count = EXP2_EXCEPTION_COUNT;
                return EXP2_EXCEPTIONS;
            case math_function_t::log:
                *count = LOG_EXCEPTION_COUNT;
                return LOG_EXCEPTIONS;
            case math_function_t::log2:
                *count = LOG2_EXCEPTION_COUNT;
                return LOG2_EXCEPTIONS;
            case math_function_t::log10:
                *count = LOG10_EXCEPTION_COUNT;
                return LOG10_EXCEPTIONS;
            default:
                *count = 0;
                return nullptr;
            }
        }
    } // namespace core
} // namespace pyco_script
