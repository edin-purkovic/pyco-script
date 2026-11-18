#pragma once
// core/vectors.h - docs/language 15's operations on vectors, each defined once (plans/005-data 08 R10): templates over
// a vector's components, each component's operation core/scalars.h's own, so a component's trap and rounding are the
// scalar's. Each is a template over its component count `N` too, so every length is straight-line code: the VM's
// handler switches on a row's count to the fixed form (R23) and inlines it; the checker's folder and the two oracles
// call `evaluate_vector` (vectors.cpp), which switches the same way on canonical bits, so a folded vector is what the
// row computes. internal.h includes this file after scalars.h and evaluate.h; include internal.h, not this.
//
// Operands are memory, a vector's components in order as 20 lays them out, read by memcpy: a frame's slot, an
// element, a constant's cell. Every operation reads its sources whole before it writes its result (R11), so a
// destination that is one of its sources, or overlaps one, is safe; one whose component traps writes nothing, the
// first trap in component order (x, then y, z and w) its trap (Q4).

namespace pyco_script
{
    namespace core
    {
        // The most components a vector operation takes: a mat4's sixteen, whose component-wise forms are vectors'
        // (08-2).
        constexpr uint32_t VECTOR_COMPONENTS_MAXIMUM = 16;

        // The operations, by their operands: two vectors; a vector and a scalar of its component's type, in that order
        // or the other; one vector; a vector and two bounds; and the comparison, which gives one bool.
        enum class vector_operation_t : uint32_t
        {
            add = 0,
            subtract,
            multiply,
            divide,
            remainder,        // integers alone
            scale,            // v * s, and s * v, which is the same product
            divide_scalar,    // v / s
            scalar_divide,    // s / v
            remainder_scalar, // v % s, integers alone
            scalar_remainder, // s % v, integers alone
            negate,
            absolute,
            minimum,
            maximum,
            clamp, // the value, its low bounds and its high bounds
            equal, // true when every component is equal, by IEEE for floats
        };

        // One component's binary operation, `first op second`, by core/scalars.h.
        template <scalar_type T>
        scalar_trap_t _component(vector_operation_t operation, T first, T second, T *result)
        {
            switch (operation)
            {
            case vector_operation_t::add:
                return add(first, second, result);
            case vector_operation_t::subtract:
                return subtract(first, second, result);
            case vector_operation_t::multiply:
            case vector_operation_t::scale:
                return multiply(first, second, result);
            case vector_operation_t::divide:
            case vector_operation_t::divide_scalar:
            case vector_operation_t::scalar_divide:
                return divide(first, second, result);
            case vector_operation_t::remainder:
            case vector_operation_t::remainder_scalar:
            case vector_operation_t::scalar_remainder:
                return remainder(first, second, result);
            case vector_operation_t::minimum:
                *result = minimum(first, second);
                return scalar_trap_t::none;
            case vector_operation_t::maximum:
                *result = maximum(first, second);
                return scalar_trap_t::none;
            case vector_operation_t::negate:
            case vector_operation_t::absolute:
            case vector_operation_t::clamp:
            case vector_operation_t::equal:
                break;
            }
            PYCO_SCRIPT_ASSERT(false, "a binary vector operation");
            return scalar_trap_t::none;
        }

        // `left op right` component by component, two vectors of N components (add to maximum).
        template <scalar_type T, uint32_t N, vector_operation_t O>
        scalar_trap_t vector_binary(const void *left, const void *right, void *result)
        {
            T first[N];
            T second[N];
            T made[N];
            memcpy(first, left, sizeof(first));
            memcpy(second, right, sizeof(second));
            for (uint32_t index = 0; index < N; index++)
            {
                scalar_trap_t trap = _component(O, first[index], second[index], &made[index]);
                if (trap != scalar_trap_t::none) [[unlikely]]
                {
                    return trap;
                }
            }
            memcpy(result, made, sizeof(made));
            return scalar_trap_t::none;
        }

        // A vector and a scalar of its component's type: `v * s`, `v / s` and `v % s` with the scalar on the right of
        // every component's operation, `s / v` and `s % v` with it on the left.
        template <scalar_type T, uint32_t N, vector_operation_t O>
        scalar_trap_t vector_scalar(const void *vector, T scalar, void *result)
        {
            constexpr bool SCALAR_FIRST = O == vector_operation_t::scalar_divide || O == vector_operation_t::scalar_remainder;
            T first[N];
            T made[N];
            memcpy(first, vector, sizeof(first));
            for (uint32_t index = 0; index < N; index++)
            {
                scalar_trap_t trap = SCALAR_FIRST ? _component(O, scalar, first[index], &made[index]) : _component(O, first[index], scalar, &made[index]);
                if (trap != scalar_trap_t::none) [[unlikely]]
                {
                    return trap;
                }
            }
            memcpy(result, made, sizeof(made));
            return scalar_trap_t::none;
        }

        // `-v` and `abs(v)`: an integer's minimum traps with integer_overflow, by its component's operation.
        template <scalar_type T, uint32_t N, vector_operation_t O>
        scalar_trap_t vector_unary(const void *vector, void *result)
        {
            T first[N];
            T made[N];
            memcpy(first, vector, sizeof(first));
            for (uint32_t index = 0; index < N; index++)
            {
                scalar_trap_t trap = O == vector_operation_t::negate ? negate(first[index], &made[index]) : absolute(first[index], &made[index]);
                if (trap != scalar_trap_t::none) [[unlikely]]
                {
                    return trap;
                }
            }
            memcpy(result, made, sizeof(made));
            return scalar_trap_t::none;
        }

        // `clamp(v, low, high)` component by component; a scalar bound is a vector made of it first (R23).
        template <scalar_type T, uint32_t N>
        void vector_clamp(const void *vector, const void *low, const void *high, void *result)
        {
            T value[N];
            T lows[N];
            T highs[N];
            memcpy(value, vector, sizeof(value));
            memcpy(lows, low, sizeof(lows));
            memcpy(highs, high, sizeof(highs));
            for (uint32_t index = 0; index < N; index++)
            {
                value[index] = clamp(value[index], lows[index], highs[index]);
            }
            memcpy(result, value, sizeof(value));
        }

        // `==`: every component equal, by IEEE 754 for floats, so a NaN component makes it false and -0.0 equals 0.0
        // (R1: a float vector is never compared by its bytes).
        template <scalar_type T, uint32_t N>
        bool vector_equal(const void *left, const void *right)
        {
            T first[N];
            T second[N];
            memcpy(first, left, sizeof(first));
            memcpy(second, right, sizeof(second));
            bool equal = true;
            for (uint32_t index = 0; index < N; index++)
            {
                equal = equal && first[index] == second[index];
            }
            return equal;
        }

        // A vector of one component type made from another's, `ivec3(v)` and `vec3(i)` (R3): each component converted
        // in order, the first that traps the trap, nothing written then.
        template <scalar_type To, scalar_type From, uint32_t N>
        scalar_trap_t vector_convert(const void *vector, void *result)
        {
            From first[N];
            To made[N];
            memcpy(first, vector, sizeof(first));
            for (uint32_t index = 0; index < N; index++)
            {
                scalar_trap_t trap = convert(first[index], &made[index]);
                if (trap != scalar_trap_t::none) [[unlikely]]
                {
                    return trap;
                }
            }
            memcpy(result, made, sizeof(made));
            return scalar_trap_t::none;
        }

        // A swizzle (15, R5), on 4-byte components of either type, which it moves and computes nothing with: `lanes`
        // two bits each from the low ones, `count` of them. A read gives the source's components at the lanes in
        // order; a write puts the source's in order at the target's lanes, the others kept; each reads its source whole
        // first.
        inline void vector_swizzle_read(const void *vector, uint32_t lanes, uint32_t count, void *result)
        {
            uint32_t made[4] = {};
            for (uint32_t index = 0; index < count; index++)
            {
                memcpy(&made[index], static_cast<const uint8_t *>(vector) + 4 * ((lanes >> (2 * index)) & 3), 4);
            }
            memcpy(result, made, 4 * count);
        }

        inline void vector_swizzle_write(void *vector, uint32_t lanes, uint32_t count, const void *source)
        {
            uint32_t given[4] = {};
            memcpy(given, source, 4 * count);
            for (uint32_t index = 0; index < count; index++)
            {
                memcpy(static_cast<uint8_t *>(vector) + 4 * ((lanes >> (2 * index)) & 3), &given[index], 4);
            }
        }

        // ---- the entry named at run time (vectors.cpp) --------------------------------------------------------------

        // The component counts a vector operation takes: 2 to 4, and 9 and 16 for the matrices' component-wise forms
        // (08-2).
        bool is_vector_count(uint32_t count);
        // `operation` on vectors of `count` components of `kind` (int32 or float32), each a component's canonical bits
        // (evaluate.h): `left` the (first) vector; `right` the second vector, a scalar form's one scalar on whichever
        // side its operation names, or clamp's low bounds; `third` clamp's high bounds, null for every other.
        // `result` gets `count` components' bits, or one bool's for `equal`; nothing when it traps.
        scalar_trap_t evaluate_vector(vector_operation_t operation, scalar_kind_t kind, const uint64_t *left, const uint64_t *right, const uint64_t *third, uint32_t count, uint64_t *result);
        // A vector's components converted from `from` to `to` (int32 and float32 either way), on canonical bits.
        scalar_trap_t evaluate_vector_convert(scalar_kind_t to, scalar_kind_t from, const uint64_t *vector, uint32_t count, uint64_t *result);
    } // namespace core
} // namespace pyco_script
