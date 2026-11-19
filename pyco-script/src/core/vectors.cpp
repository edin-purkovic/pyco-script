// core/vectors.cpp - vectors.h's operations named at run time (plans/005-data 08 R10): the checker's folder and the two
// oracles hold a vector as its components' canonical bits (evaluate.h); each operation reads them as the C type of
// the component, runs vectors.h's fixed form for the count, and writes the result's bits back, so it is the VM's
// computation to the bit.

#include "../internal.h"

namespace pyco_script
{
    namespace core
    {
        bool is_vector_count(uint32_t count)
        {
            return (count >= 2 && count <= 4) || count == 9 || count == 16;
        }

        // `operation` on N components of T: the operands read as T, the fixed form run, the result's bits written.
        template <scalar_type T, uint32_t N>
        static scalar_trap_t _evaluate(vector_operation_t operation, const uint64_t *left, const uint64_t *right, const uint64_t *third, uint64_t *result)
        {
            T first[N];
            T second[N] = {};
            T bounds[N] = {};
            T made[N] = {};
            for (uint32_t index = 0; index < N; index++)
            {
                first[index] = from_bits<T>(left[index]);
            }
            bool vector_right = operation == vector_operation_t::add || operation == vector_operation_t::subtract || operation == vector_operation_t::multiply || operation == vector_operation_t::divide ||
                                operation == vector_operation_t::remainder || operation == vector_operation_t::minimum || operation == vector_operation_t::maximum || operation == vector_operation_t::clamp ||
                                operation == vector_operation_t::equal;
            for (uint32_t index = 0; index < N && vector_right; index++)
            {
                second[index] = from_bits<T>(right[index]);
                bounds[index] = operation == vector_operation_t::clamp ? from_bits<T>(third[index]) : T{};
            }
            T scalar = vector_right || right == nullptr ? T{} : from_bits<T>(right[0]);
            scalar_trap_t trap = scalar_trap_t::none;
            switch (operation)
            {
            case vector_operation_t::add:
                trap = vector_binary<T, N, vector_operation_t::add>(first, second, made);
                break;
            case vector_operation_t::subtract:
                trap = vector_binary<T, N, vector_operation_t::subtract>(first, second, made);
                break;
            case vector_operation_t::multiply:
                trap = vector_binary<T, N, vector_operation_t::multiply>(first, second, made);
                break;
            case vector_operation_t::divide:
                trap = vector_binary<T, N, vector_operation_t::divide>(first, second, made);
                break;
            case vector_operation_t::remainder:
                trap = vector_binary<T, N, vector_operation_t::remainder>(first, second, made);
                break;
            case vector_operation_t::minimum:
                trap = vector_binary<T, N, vector_operation_t::minimum>(first, second, made);
                break;
            case vector_operation_t::maximum:
                trap = vector_binary<T, N, vector_operation_t::maximum>(first, second, made);
                break;
            case vector_operation_t::scale:
                trap = vector_scalar<T, N, vector_operation_t::scale>(first, scalar, made);
                break;
            case vector_operation_t::divide_scalar:
                trap = vector_scalar<T, N, vector_operation_t::divide_scalar>(first, scalar, made);
                break;
            case vector_operation_t::scalar_divide:
                trap = vector_scalar<T, N, vector_operation_t::scalar_divide>(first, scalar, made);
                break;
            case vector_operation_t::remainder_scalar:
                trap = vector_scalar<T, N, vector_operation_t::remainder_scalar>(first, scalar, made);
                break;
            case vector_operation_t::scalar_remainder:
                trap = vector_scalar<T, N, vector_operation_t::scalar_remainder>(first, scalar, made);
                break;
            case vector_operation_t::negate:
                trap = vector_unary<T, N, vector_operation_t::negate>(first, made);
                break;
            case vector_operation_t::absolute:
                trap = vector_unary<T, N, vector_operation_t::absolute>(first, made);
                break;
            case vector_operation_t::clamp:
                vector_clamp<T, N>(first, second, bounds, made);
                break;
            case vector_operation_t::equal:
                result[0] = vector_equal<T, N>(first, second) ? 1 : 0;
                return scalar_trap_t::none;
            }
            if (trap != scalar_trap_t::none)
            {
                return trap;
            }
            for (uint32_t index = 0; index < N; index++)
            {
                result[index] = to_bits(made[index]);
            }
            return scalar_trap_t::none;
        }

        template <scalar_type T>
        static scalar_trap_t _by_count(vector_operation_t operation, const uint64_t *left, const uint64_t *right, const uint64_t *third, uint32_t count, uint64_t *result)
        {
            switch (count)
            {
            case 2:
                return _evaluate<T, 2>(operation, left, right, third, result);
            case 3:
                return _evaluate<T, 3>(operation, left, right, third, result);
            case 4:
                return _evaluate<T, 4>(operation, left, right, third, result);
            case 9:
                return _evaluate<T, 9>(operation, left, right, third, result);
            case 16:
                return _evaluate<T, 16>(operation, left, right, third, result);
            default:
                break;
            }
            PYCO_SCRIPT_ASSERT(false, "a vector's count (is_vector_count)");
            return scalar_trap_t::none;
        }

        scalar_trap_t evaluate_vector(vector_operation_t operation, scalar_kind_t kind, const uint64_t *left, const uint64_t *right, const uint64_t *third, uint32_t count, uint64_t *result)
        {
            PYCO_SCRIPT_ASSERT(kind == scalar_kind_t::int32 || kind == scalar_kind_t::float32, "a vector's component an int32 or a float32");
            PYCO_SCRIPT_ASSERT((operation != vector_operation_t::remainder && operation != vector_operation_t::remainder_scalar && operation != vector_operation_t::scalar_remainder) || kind == scalar_kind_t::int32,
                               "`%` on integer vectors alone (R6)");
            return kind == scalar_kind_t::int32 ? _by_count<int32_t>(operation, left, right, third, count, result) : _by_count<float32_t>(operation, left, right, third, count, result);
        }

        template <scalar_type To, scalar_type From, uint32_t N>
        static scalar_trap_t _converted(const uint64_t *vector, uint64_t *result)
        {
            From first[N];
            To made[N];
            for (uint32_t index = 0; index < N; index++)
            {
                first[index] = from_bits<From>(vector[index]);
            }
            scalar_trap_t trap = vector_convert<To, From, N>(first, made);
            for (uint32_t index = 0; index < N && trap == scalar_trap_t::none; index++)
            {
                result[index] = to_bits(made[index]);
            }
            return trap;
        }

        template <scalar_type To, scalar_type From>
        static scalar_trap_t _convert_by_count(const uint64_t *vector, uint32_t count, uint64_t *result)
        {
            switch (count)
            {
            case 2:
                return _converted<To, From, 2>(vector, result);
            case 3:
                return _converted<To, From, 3>(vector, result);
            case 4:
                return _converted<To, From, 4>(vector, result);
            default:
                break;
            }
            PYCO_SCRIPT_ASSERT(false, "a converted vector's count: 2 to 4");
            return scalar_trap_t::none;
        }

        scalar_trap_t evaluate_vector_convert(scalar_kind_t to, scalar_kind_t from, const uint64_t *vector, uint32_t count, uint64_t *result)
        {
            PYCO_SCRIPT_ASSERT((to == scalar_kind_t::int32 && from == scalar_kind_t::float32) || (to == scalar_kind_t::float32 && from == scalar_kind_t::int32), "a conversion between vec and ivec");
            return to == scalar_kind_t::int32 ? _convert_by_count<int32_t, float32_t>(vector, count, result) : _convert_by_count<float32_t, int32_t>(vector, count, result);
        }

        uint32_t product_left_count(product_t product)
        {
            switch (product)
            {
            case product_t::quaternion_multiply:
            case product_t::quaternion_rotate:
                return 4;
            case product_t::matrix3_vector:
            case product_t::matrix3_multiply:
            case product_t::matrix3_from_matrix4:
                return product == product_t::matrix3_from_matrix4 ? 16 : 9;
            case product_t::matrix4_vector:
            case product_t::matrix4_multiply:
            case product_t::matrix4_from_matrix3:
                return product == product_t::matrix4_from_matrix3 ? 9 : 16;
            }
            return 0;
        }

        uint32_t product_right_count(product_t product)
        {
            switch (product)
            {
            case product_t::quaternion_multiply:
                return 4;
            case product_t::quaternion_rotate:
            case product_t::matrix3_vector:
                return 3;
            case product_t::matrix4_vector:
                return 4;
            case product_t::matrix3_multiply:
                return 9;
            case product_t::matrix4_multiply:
                return 16;
            case product_t::matrix3_from_matrix4:
            case product_t::matrix4_from_matrix3:
                return 0;
            }
            return 0;
        }

        uint32_t product_result_count(product_t product)
        {
            switch (product)
            {
            case product_t::quaternion_multiply:
                return 4;
            case product_t::quaternion_rotate:
            case product_t::matrix3_vector:
                return 3;
            case product_t::matrix4_vector:
                return 4;
            case product_t::matrix3_multiply:
            case product_t::matrix3_from_matrix4:
                return 9;
            case product_t::matrix4_multiply:
            case product_t::matrix4_from_matrix3:
                return 16;
            }
            return 0;
        }

        void evaluate_product(product_t product, const uint64_t *left, const uint64_t *right, uint64_t *result)
        {
            float first[VECTOR_COMPONENTS_MAXIMUM] = {};
            float second[VECTOR_COMPONENTS_MAXIMUM] = {};
            float made[VECTOR_COMPONENTS_MAXIMUM] = {};
            for (uint32_t index = 0; index < product_left_count(product); index++)
            {
                first[index] = from_bits<float>(left[index]);
            }
            for (uint32_t index = 0; index < product_right_count(product); index++)
            {
                second[index] = from_bits<float>(right[index]);
            }
            switch (product)
            {
            case product_t::quaternion_multiply:
                quaternion_multiply(first, second, made);
                break;
            case product_t::quaternion_rotate:
                quaternion_rotate(first, second, made);
                break;
            case product_t::matrix3_vector:
                matrix_vector<3>(first, second, made);
                break;
            case product_t::matrix4_vector:
                matrix_vector<4>(first, second, made);
                break;
            case product_t::matrix3_multiply:
                matrix_multiply<3>(first, second, made);
                break;
            case product_t::matrix4_multiply:
                matrix_multiply<4>(first, second, made);
                break;
            case product_t::matrix3_from_matrix4:
                matrix_resize<3, 4>(first, made);
                break;
            case product_t::matrix4_from_matrix3:
                matrix_resize<4, 3>(first, made);
                break;
            }
            for (uint32_t index = 0; index < product_result_count(product); index++)
            {
                result[index] = to_bits(made[index]);
            }
        }
    } // namespace core
} // namespace pyco_script
