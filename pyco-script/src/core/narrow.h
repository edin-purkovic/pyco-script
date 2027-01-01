#pragma once
// core/narrow.h - `int8`, `int16`, `uint8` and `uint16` as the VM's rows work on them (plans/008-speed 06 W23). A
// register holds each as the 64 bits that `to_bits` gives, in which every exact result of two fits. So the four types
// are one piece of work, with no question which of them it is: the operation on 64 bits, and its result brought to the
// type, whose own bits then say whether it was in range. scalars.h's operations are what it is held against. internal.h
// includes this file after evaluate.h; include internal.h, not this.

namespace pyco_script
{
    namespace core
    {
        // One of the four.
        struct narrow_t
        {
            uint32_t above;   // the bits of a register over its own: 56 or 48
            bool is_unsigned; // and whether those are zeros, not its sign
        };

        // The lower bits of `exact` that are the type's, extended as its register holds them.
        PYCO_SCRIPT_INLINE uint64_t narrowed(narrow_t type, uint64_t exact)
        {
            const uint64_t raised = exact << type.above;
            return type.is_unsigned ? raised >> type.above : static_cast<uint64_t>(static_cast<int64_t>(raised) >> type.above);
        }

        // `first op other` of the type, `other` a shift's count of 64 bits or nothing for an operation of one value:
        // its result's register, or the trap it ends with and `result` unchanged.
        template <operation_t E>
        PYCO_SCRIPT_INLINE scalar_trap_t narrow(narrow_t type, int64_t first, int64_t other, uint64_t *result)
        {
            using enum operation_t;
            int64_t exact = 0;
            if constexpr (E == add || E == wrapping_add)
            {
                exact = first + other;
            }
            else if constexpr (E == subtract || E == wrapping_subtract)
            {
                exact = first - other;
            }
            else if constexpr (E == multiply || E == wrapping_multiply)
            {
                exact = first * other;
            }
            else if constexpr (E == divide || E == remainder)
            {
                if (other == 0)
                {
                    return scalar_trap_t::division_by_zero;
                }
                exact = E == divide ? first / other : first % other;
            }
            else if constexpr (E == negate || E == wrapping_negate)
            {
                exact = -first;
            }
            else if constexpr (E == absolute)
            {
                exact = first < 0 ? -first : first;
            }
            else if constexpr (E == bit_not)
            {
                exact = ~first;
            }
            else
            {
                static_assert(E == shift_left || E == shift_right, "an operation of a narrow row");
                if (static_cast<uint64_t>(other) >= 64 - type.above)
                {
                    return scalar_trap_t::shift_out_of_range;
                }
                exact = E == shift_left ? static_cast<int64_t>(static_cast<uint64_t>(first) << other) : first >> other;
            }
            // A value shifted right is the type's as it is.
            const uint64_t made = E == shift_right ? static_cast<uint64_t>(exact) : narrowed(type, static_cast<uint64_t>(exact));
            constexpr bool CHECKED = E == add || E == subtract || E == multiply || E == divide || E == negate || E == absolute;
            if (CHECKED && made != static_cast<uint64_t>(exact))
            {
                return scalar_trap_t::integer_overflow;
            }
            *result = made;
            return scalar_trap_t::none;
        }
    } // namespace core
} // namespace pyco_script
