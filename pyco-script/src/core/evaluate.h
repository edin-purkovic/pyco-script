#pragma once
// core/evaluate.h - 03's operations on scalar values held as bits (plans/003 06, Found 3), named at run time: a value's
// bits become a C type by scalars.h's from_bits, an operation of core/scalars.h runs on it, and its result becomes bits
// again by to_bits. The checker's constant folder, the IR's folding and the tests' IR interpreter all call `evaluate`,
// so a value folded at compile time is what the same operation gives when it runs (V11). The VM's handlers call
// scalars.h's templates themselves, each knowing its operation and types at compile time (plans/003 09 R1), through the
// same from_bits and to_bits. internal.h includes this file after scalars.h; include internal.h, not this.
//
// A value's bits: an integer's two's complement sign-extended to 64 bits, a float's IEEE bits, a bool's 0 or 1.

namespace pyco_script
{
    namespace core
    {
        // Pyco Script's scalar types, as the evaluator reads their bits.
        enum class scalar_kind_t : uint32_t
        {
            boolean = 0,
            int8,
            int16,
            int32,
            int64,
            uint8,
            uint16,
            uint32,
            uint64,
            float32,
            float64,
        };

        bool is_integer_kind(scalar_kind_t kind);
        bool is_signed_kind(scalar_kind_t kind);
        bool is_float_kind(scalar_kind_t kind);

        // Every operation `evaluate` runs. Each takes operands of one kind, but a shift's or a rotation's count, of any
        // integer kind, and a conversion's operand, of its source's kind, which `evaluate`'s `other` names.
        enum class operation_t : uint32_t
        {
            // 03's operators: `+`, `-`, `*`, `/` and `%`, trapping as 03 says, and the bitwise ones of integers
            add = 0,
            subtract,
            multiply,
            divide,
            remainder,
            bit_and,
            bit_or,
            bit_xor,
            shift_left,  // the count of `other`'s kind
            shift_right, // the count of `other`'s kind
                         // comparisons, giving a bool's bits
            equal,
            not_equal,
            less,
            less_equal,
            greater,
            greater_equal,
            // `and` and `or` of bools, which the IR builds as control flow but constants fold
            logic_and,
            logic_or,
            // unary
            negate,    // a signed integer or a float
            bit_not,   // an integer
            logic_not, // a bool
                       // 03's built-in functions
            minimum,
            maximum,
            clamp,
            absolute,
            wrapping_add,
            wrapping_subtract,
            wrapping_multiply,
            wrapping_negate,
            saturating_add,
            saturating_subtract,
            saturating_multiply,
            saturating_negate,
            rotate_left,  // the count of `other`'s kind
            rotate_right, // the count of `other`'s kind
            // 21's `math` (core/math.h, plans/005-data 09): a float's functions, in math_function_t's order, so
            // `math_floor + code` is that function's; then the integer divisions, trapping as `/` and `%` do (R5)
            math_floor,
            math_ceil,
            math_trunc,
            math_round,
            math_sqrt,
            math_fract,
            math_sign,
            math_radians,
            math_degrees,
            math_mod,
            math_step,
            math_mix,
            math_smoothstep,
            math_sin,
            math_cos,
            math_tan,
            math_asin,
            math_acos,
            math_atan,
            math_exp,
            math_exp2,
            math_log,
            math_log2,
            math_log10,
            math_atan2,
            math_pow,
            div_floor,
            mod_floor,
            div_euclid,
            mod_euclid,
                          // conversions to `kind` from `other`
            convert,
            saturating_convert,
            wrapping_convert,
            bit_cast,
        };

        // Runs `operation` on `operands`' bits, as many as it takes, of `kind`, `other` as each operation's comment
        // says, giving the result's bits in `result`, or the trap the operation names and `result` unchanged. Every
        // operation is defined for every input of the kinds it takes; a kind it does not take is the caller's mistake,
        // which an assert catches.
        scalar_trap_t evaluate(operation_t operation, scalar_kind_t kind, scalar_kind_t other, view_t<const uint64_t> operands, uint64_t *result);

        // Whether a float's bits are finite, of `kind` float32 or float64; any other kind's are.
        bool is_finite(scalar_kind_t kind, uint64_t bits);
    } // namespace core
} // namespace pyco_script
