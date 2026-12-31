#pragma once
// core/vectors.h - docs/language 15's operations on vectors, quaternions and matrices, each defined once
// (plans/005-data 08 R10): templates over a vector's components, each component's operation core/scalars.h's own, so a
// component's trap and rounding are the scalar's. Each is a template over its component count `N` too, so every length
// is straight-line code: the VM's handler switches on a row's count to the fixed form (R23) and inlines it; the
// checker's folder and the two oracles call `evaluate_vector` (vectors.cpp), which switches the same way on canonical
// bits, so a folded vector is what the row computes. internal.h includes this file after scalars.h and evaluate.h;
// include internal.h, not this.
//
// Operands are memory, a vector's components in order as 20 lays them out, read by memcpy: a frame's slot, an
// element, a constant's place. Every operation reads its sources whole before it writes its result (R11), so a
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

        // A component's `minimum`, or its `maximum`: core/scalars.h's bits, for every input, with no branch, so several
        // components are done at once. A NaN second operand is taken, a NaN first one stands, since no comparison with
        // it is true; and equal floats differ at most in the sign of a zero, which the least has where either has it.
        template <vector_operation_t O, scalar_type T>
        T _bound(T first, T second)
        {
            constexpr bool LEAST = O == vector_operation_t::minimum;
            if constexpr (scalar_traits_t<T>::is_integer)
            {
                return LEAST ? minimum(first, second) : maximum(first, second);
            }
            else
            {
                using bits_t = typename scalar_traits_t<T>::bits_t;
                const bits_t one = bits_of(first);
                const bits_t other = bits_of(second);
                const bool past = LEAST ? second < first : second > first;
                const bits_t chosen = (past | (second != second)) ? other : one;
                const bits_t alike = LEAST ? (one | other) : (one & other);
                return from_bits<T>(first == second ? alike : chosen);
            }
        }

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
                *result = _bound<vector_operation_t::minimum>(first, second);
                return scalar_trap_t::none;
            case vector_operation_t::maximum:
                *result = _bound<vector_operation_t::maximum>(first, second);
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
        PYCO_SCRIPT_INLINE scalar_trap_t vector_binary(const void *left, const void *right, void *result)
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
                value[index] = _bound<vector_operation_t::minimum>(_bound<vector_operation_t::maximum>(value[index], lows[index]), highs[index]);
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

        // ---- the products (15, 08-2, R23) ---------------------------------------------------------------------------

        // A quaternion's and a matrix's products, in 15's order: each `+`, `-` and `*` a float32's own
        // (core/scalars.h), rounding alone, left to right, so no engine fuses a product into a sum. Operands are
        // memory as above, each read whole before the result is written (R11): a quaternion four floats, `x y z w`; a
        // matrix its columns.
        inline float _product(float first, float second)
        {
            float made = 0.0f;
            PYCO_SCRIPT_UNUSED(multiply(first, second, &made));
            return made;
        }

        inline float _sum(float first, float second)
        {
            float made = 0.0f;
            PYCO_SCRIPT_UNUSED(add(first, second, &made));
            return made;
        }

        inline float _difference(float first, float second)
        {
            float made = 0.0f;
            PYCO_SCRIPT_UNUSED(subtract(first, second, &made));
            return made;
        }

        // 15's `cross(a, b)`: `vec3(a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x)`.
        inline void _cross(const float *a, const float *b, float *made)
        {
            made[0] = _difference(_product(a[1], b[2]), _product(a[2], b[1]));
            made[1] = _difference(_product(a[2], b[0]), _product(a[0], b[2]));
            made[2] = _difference(_product(a[0], b[1]), _product(a[1], b[0]));
        }

        // `q * r`, the Hamilton product, 15's four sums as written.
        inline void quaternion_multiply(const void *left, const void *right, void *result)
        {
            float q[4];
            float r[4];
            memcpy(q, left, sizeof(q));
            memcpy(r, right, sizeof(r));
            float made[4];
            made[0] = _difference(_sum(_sum(_product(q[3], r[0]), _product(q[0], r[3])), _product(q[1], r[2])), _product(q[2], r[1]));
            made[1] = _sum(_sum(_difference(_product(q[3], r[1]), _product(q[0], r[2])), _product(q[1], r[3])), _product(q[2], r[0]));
            made[2] = _sum(_difference(_sum(_product(q[3], r[2]), _product(q[0], r[1])), _product(q[1], r[0])), _product(q[2], r[3]));
            made[3] = _difference(_difference(_difference(_product(q[3], r[3]), _product(q[0], r[0])), _product(q[1], r[1])), _product(q[2], r[2]));
            memcpy(result, made, sizeof(made));
        }

        // `q * v`, a `vec3` rotated: `t = 2.0 * cross(q.xyz, v)`, then `v + q.w * t + cross(q.xyz, t)`.
        inline void quaternion_rotate(const void *quaternion, const void *vector, void *result)
        {
            float q[4];
            float v[3];
            memcpy(q, quaternion, sizeof(q));
            memcpy(v, vector, sizeof(v));
            float crossed[3];
            _cross(q, v, crossed);
            float t[3] = {_product(2.0f, crossed[0]), _product(2.0f, crossed[1]), _product(2.0f, crossed[2])};
            float turned[3];
            _cross(q, t, turned);
            float made[3];
            for (uint32_t index = 0; index < 3; index++)
            {
                made[index] = _sum(_sum(v[index], _product(q[3], t[index])), turned[index]);
            }
            memcpy(result, made, sizeof(made));
        }

        // `m * v` of a matrix of N columns and a vector of N: `m.c0 * v.x + m.c1 * v.y + m.c2 * v.z`, then `+ m.c3 *
        // v.w` for N 4, summed left to right, each component alone.
        template <uint32_t N>
        void matrix_vector(const void *matrix, const void *vector, void *result)
        {
            float m[N * N];
            float v[N];
            memcpy(m, matrix, sizeof(m));
            memcpy(v, vector, sizeof(v));
            float made[N];
            for (uint32_t row = 0; row < N; row++)
            {
                float sum = _product(m[row], v[0]);
                for (uint32_t column = 1; column < N; column++)
                {
                    sum = _sum(sum, _product(m[column * N + row], v[column]));
                }
                made[row] = sum;
            }
            memcpy(result, made, sizeof(made));
        }

        // `a * b` of two matrices of N columns: column `i` is `a * b.ci`.
        template <uint32_t N>
        void matrix_multiply(const void *left, const void *right, void *result)
        {
            float a[N * N];
            float b[N * N];
            memcpy(a, left, sizeof(a));
            memcpy(b, right, sizeof(b));
            float made[N * N];
            for (uint32_t column = 0; column < N; column++)
            {
                matrix_vector<N>(a, b + column * N, made + column * N);
            }
            memcpy(result, made, sizeof(made));
        }

        // `mat3(m4)` and `mat4(m3)` (U6): copies of components, so nothing rounds. `mat3(m4)` is each column's `xyz`
        // of the first three; `mat4(m3)` is `m3`'s columns each with a fourth component 0.0, and a fourth column
        // `vec4(0.0, 0.0, 0.0, 1.0)`.
        template <uint32_t To, uint32_t From>
        void matrix_resize(const void *matrix, void *result)
        {
            float m[From * From];
            memcpy(m, matrix, sizeof(m));
            float made[To * To];
            for (uint32_t column = 0; column < To; column++)
            {
                for (uint32_t row = 0; row < To; row++)
                {
                    made[column * To + row] = column < From && row < From ? m[column * From + row] : (column == row ? 1.0f : 0.0f);
                }
            }
            memcpy(result, made, sizeof(made));
        }

        // The products by name, for the entry named at run time.
        enum class product_t : uint32_t
        {
            quaternion_multiply = 0, // two `quat`s, a `quat`
            quaternion_rotate,       // a `quat` and a `vec3`, a `vec3`
            matrix3_vector,          // a `mat3` and a `vec3`, a `vec3`
            matrix4_vector,          // a `mat4` and a `vec4`, a `vec4`
            matrix3_multiply,        // two `mat3`s, a `mat3`
            matrix4_multiply,        // two `mat4`s, a `mat4`
            matrix3_from_matrix4,    // `mat3(m4)`
            matrix4_from_matrix3,    // `mat4(m3)`
        };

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
        // A product of 15 on float32 components' canonical bits: `left` the first operand's components (a matrix's
        // columns in order), `right` the second's, null for a resize; `result` gets the result's. Never traps.
        void evaluate_product(product_t product, const uint64_t *left, const uint64_t *right, uint64_t *result);
        // The components a product's result has, and its operands'.
        uint32_t product_result_count(product_t product);
        uint32_t product_left_count(product_t product);
        uint32_t product_right_count(product_t product); // 0 for a resize
    } // namespace core
} // namespace pyco_script
