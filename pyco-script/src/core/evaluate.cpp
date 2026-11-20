// core/evaluate.cpp - 03's operations on scalar values held as bits (evaluate.h): each reads its operands' bits as the
// C types the VM computes in, runs core/scalars.h's one definition of the operation, and writes the result back.

#include "../internal.h"

namespace pyco_script
{
    namespace core
    {
        bool is_integer_kind(scalar_kind_t kind)
        {
            return kind != scalar_kind_t::boolean && kind != scalar_kind_t::float32 && kind != scalar_kind_t::float64;
        }

        bool is_signed_kind(scalar_kind_t kind)
        {
            return kind == scalar_kind_t::int8 || kind == scalar_kind_t::int16 || kind == scalar_kind_t::int32 || kind == scalar_kind_t::int64;
        }

        bool is_float_kind(scalar_kind_t kind)
        {
            return kind == scalar_kind_t::float32 || kind == scalar_kind_t::float64;
        }

        bool is_finite(scalar_kind_t kind, uint64_t bits)
        {
            if (kind == scalar_kind_t::float32)
            {
                return (bits & 0x7F800000u) != 0x7F800000u;
            }
            if (kind == scalar_kind_t::float64)
            {
                return (bits & 0x7FF0000000000000ull) != 0x7FF0000000000000ull;
            }
            return true;
        }

        // Runs F<T>::run for the C type of a scalar kind: the one place a kind named at run time becomes a C type.
        template <template <typename> typename F, typename R, typename... A>
        static R _by_kind(scalar_kind_t kind, R otherwise, A... arguments)
        {
            switch (kind)
            {
            case scalar_kind_t::boolean:
                return F<bool>::run(arguments...);
            case scalar_kind_t::int8:
                return F<int8_t>::run(arguments...);
            case scalar_kind_t::int16:
                return F<int16_t>::run(arguments...);
            case scalar_kind_t::int32:
                return F<int32_t>::run(arguments...);
            case scalar_kind_t::int64:
                return F<int64_t>::run(arguments...);
            case scalar_kind_t::uint8:
                return F<uint8_t>::run(arguments...);
            case scalar_kind_t::uint16:
                return F<uint16_t>::run(arguments...);
            case scalar_kind_t::uint32:
                return F<uint32_t>::run(arguments...);
            case scalar_kind_t::uint64:
                return F<uint64_t>::run(arguments...);
            case scalar_kind_t::float32:
                return F<float32_t>::run(arguments...);
            case scalar_kind_t::float64:
                return F<float64_t>::run(arguments...);
            }
            PYCO_SCRIPT_ASSERT(false, "a scalar kind");
            return otherwise;
        }

        // Runs F<From>::template to<To>::run for both C types.
        template <template <typename> typename F, typename R, typename... A>
        static R _by_kinds(scalar_kind_t to, scalar_kind_t from, R otherwise, A... arguments)
        {
            switch (from)
            {
            case scalar_kind_t::boolean:
                return _by_kind<F<bool>::template to, R>(to, otherwise, arguments...);
            case scalar_kind_t::int8:
                return _by_kind<F<int8_t>::template to, R>(to, otherwise, arguments...);
            case scalar_kind_t::int16:
                return _by_kind<F<int16_t>::template to, R>(to, otherwise, arguments...);
            case scalar_kind_t::int32:
                return _by_kind<F<int32_t>::template to, R>(to, otherwise, arguments...);
            case scalar_kind_t::int64:
                return _by_kind<F<int64_t>::template to, R>(to, otherwise, arguments...);
            case scalar_kind_t::uint8:
                return _by_kind<F<uint8_t>::template to, R>(to, otherwise, arguments...);
            case scalar_kind_t::uint16:
                return _by_kind<F<uint16_t>::template to, R>(to, otherwise, arguments...);
            case scalar_kind_t::uint32:
                return _by_kind<F<uint32_t>::template to, R>(to, otherwise, arguments...);
            case scalar_kind_t::uint64:
                return _by_kind<F<uint64_t>::template to, R>(to, otherwise, arguments...);
            case scalar_kind_t::float32:
                return _by_kind<F<float32_t>::template to, R>(to, otherwise, arguments...);
            case scalar_kind_t::float64:
                return _by_kind<F<float64_t>::template to, R>(to, otherwise, arguments...);
            }
            PYCO_SCRIPT_ASSERT(false, "a conversion from a scalar kind");
            return otherwise;
        }

        // ---- operators ----------------------------------------------------------------------------------------------

        template <typename T>
        struct _binary_t
        {
            static scalar_trap_t run(operation_t operation, uint64_t left_bits, uint64_t right_bits, uint64_t *result)
            {
                if constexpr (__is_same(T, bool))
                {
                    bool left = left_bits != 0;
                    bool right = right_bits != 0;
                    switch (operation)
                    {
                    case operation_t::logic_and:
                        *result = left && right ? 1 : 0;
                        break;
                    case operation_t::logic_or:
                        *result = left || right ? 1 : 0;
                        break;
                    default:
                        PYCO_SCRIPT_ASSERT(false, "`and` or `or` of bools");
                        break;
                    }
                    return scalar_trap_t::none;
                }
                else
                {
                    T left = from_bits<T>(left_bits);
                    T right = from_bits<T>(right_bits);
                    T value = 0;
                    scalar_trap_t trap = scalar_trap_t::none;
                    switch (operation)
                    {
                    case operation_t::add:
                        trap = add(left, right, &value);
                        break;
                    case operation_t::subtract:
                        trap = subtract(left, right, &value);
                        break;
                    case operation_t::multiply:
                        trap = multiply(left, right, &value);
                        break;
                    case operation_t::divide:
                        trap = divide(left, right, &value);
                        break;
                    case operation_t::remainder:
                        trap = remainder(left, right, &value);
                        break;
                    case operation_t::bit_and:
                    case operation_t::bit_or:
                    case operation_t::bit_xor:
                        if constexpr (scalar_traits_t<T>::is_integer)
                        {
                            using unsigned_t = typename scalar_traits_t<T>::unsigned_t;
                            unsigned_t first = static_cast<unsigned_t>(left);
                            unsigned_t second = static_cast<unsigned_t>(right);
                            unsigned_t bits = operation == operation_t::bit_and ? static_cast<unsigned_t>(first & second) : (operation == operation_t::bit_or ? static_cast<unsigned_t>(first | second) : static_cast<unsigned_t>(first ^ second));
                            value = static_cast<T>(bits);
                        }
                        else
                        {
                            PYCO_SCRIPT_ASSERT(false, "a bitwise operator of integers");
                        }
                        break;
                    default:
                        PYCO_SCRIPT_ASSERT(false, "an arithmetic or bitwise operator");
                        break;
                    }
                    if (trap == scalar_trap_t::none)
                    {
                        *result = to_bits(value);
                    }
                    return trap;
                }
            }
        };

        // A shift's or a rotation's count, of any integer kind, read as its own C type.
        template <typename T>
        static scalar_trap_t _shift(operation_t operation, T value, scalar_kind_t count_kind, uint64_t count_bits, T *result)
        {
            switch (count_kind)
            {
            case scalar_kind_t::int8:
                return operation == operation_t::shift_left ? shift_left(value, from_bits<int8_t>(count_bits), result) : shift_right(value, from_bits<int8_t>(count_bits), result);
            case scalar_kind_t::int16:
                return operation == operation_t::shift_left ? shift_left(value, from_bits<int16_t>(count_bits), result) : shift_right(value, from_bits<int16_t>(count_bits), result);
            case scalar_kind_t::int32:
                return operation == operation_t::shift_left ? shift_left(value, from_bits<int32_t>(count_bits), result) : shift_right(value, from_bits<int32_t>(count_bits), result);
            case scalar_kind_t::int64:
                return operation == operation_t::shift_left ? shift_left(value, from_bits<int64_t>(count_bits), result) : shift_right(value, from_bits<int64_t>(count_bits), result);
            case scalar_kind_t::uint8:
                return operation == operation_t::shift_left ? shift_left(value, from_bits<uint8_t>(count_bits), result) : shift_right(value, from_bits<uint8_t>(count_bits), result);
            case scalar_kind_t::uint16:
                return operation == operation_t::shift_left ? shift_left(value, from_bits<uint16_t>(count_bits), result) : shift_right(value, from_bits<uint16_t>(count_bits), result);
            case scalar_kind_t::uint32:
                return operation == operation_t::shift_left ? shift_left(value, from_bits<uint32_t>(count_bits), result) : shift_right(value, from_bits<uint32_t>(count_bits), result);
            case scalar_kind_t::uint64:
                return operation == operation_t::shift_left ? shift_left(value, from_bits<uint64_t>(count_bits), result) : shift_right(value, from_bits<uint64_t>(count_bits), result);
            case scalar_kind_t::boolean:
            case scalar_kind_t::float32:
            case scalar_kind_t::float64:
                break;
            }
            PYCO_SCRIPT_ASSERT(false, "a shift count of an integer kind");
            return scalar_trap_t::none;
        }

        template <typename T>
        struct _shift_t
        {
            static scalar_trap_t run(operation_t operation, uint64_t value_bits, scalar_kind_t count_kind, uint64_t count_bits, uint64_t *result)
            {
                if constexpr (scalar_traits_t<T>::is_integer)
                {
                    T shifted = 0;
                    scalar_trap_t trap = _shift(operation, from_bits<T>(value_bits), count_kind, count_bits, &shifted);
                    if (trap == scalar_trap_t::none)
                    {
                        *result = to_bits(shifted);
                    }
                    return trap;
                }
                else
                {
                    PYCO_SCRIPT_UNUSED(operation); // shifts are of integers alone, which their callers have made sure of
                    PYCO_SCRIPT_UNUSED(value_bits);
                    PYCO_SCRIPT_UNUSED(count_kind);
                    PYCO_SCRIPT_UNUSED(count_bits);
                    PYCO_SCRIPT_UNUSED(result);
                    PYCO_SCRIPT_ASSERT(false, "a shift of an integer kind");
                    return scalar_trap_t::none;
                }
            }
        };

        template <typename T>
        struct _comparison_t
        {
            static scalar_trap_t run(operation_t operation, uint64_t left_bits, uint64_t right_bits, uint64_t *result)
            {
                T left = from_bits<T>(left_bits);
                T right = from_bits<T>(right_bits);
                bool holds = false;
                switch (operation)
                {
                case operation_t::equal:
                    holds = left == right;
                    break;
                case operation_t::not_equal:
                    holds = left != right;
                    break;
                case operation_t::less:
                    holds = left < right;
                    break;
                case operation_t::less_equal:
                    holds = left <= right;
                    break;
                case operation_t::greater:
                    holds = left > right;
                    break;
                case operation_t::greater_equal:
                    holds = left >= right;
                    break;
                default:
                    PYCO_SCRIPT_ASSERT(false, "a comparison operator");
                    break;
                }
                *result = holds ? 1 : 0;
                return scalar_trap_t::none;
            }
        };

        template <typename T>
        struct _unary_t
        {
            static scalar_trap_t run(operation_t operation, uint64_t value_bits, uint64_t *result)
            {
                if constexpr (__is_same(T, bool))
                {
                    PYCO_SCRIPT_ASSERT(operation == operation_t::logic_not, "`not` of a bool");
                    *result = value_bits != 0 ? 0 : 1;
                    return scalar_trap_t::none;
                }
                else
                {
                    T value = from_bits<T>(value_bits);
                    if (operation == operation_t::bit_not)
                    {
                        if constexpr (scalar_traits_t<T>::is_integer)
                        {
                            using unsigned_t = typename scalar_traits_t<T>::unsigned_t;
                            *result = to_bits(static_cast<T>(static_cast<unsigned_t>(~static_cast<unsigned_t>(value))));
                        }
                        else
                        {
                            PYCO_SCRIPT_ASSERT(false, "`~` of an integer kind");
                        }
                        return scalar_trap_t::none;
                    }
                    PYCO_SCRIPT_ASSERT(operation == operation_t::negate, "a unary operator");
                    if constexpr (scalar_traits_t<T>::is_signed)
                    {
                        T negated = 0;
                        scalar_trap_t trap = negate(value, &negated);
                        if (trap == scalar_trap_t::none)
                        {
                            *result = to_bits(negated);
                        }
                        return trap;
                    }
                    else
                    {
                        PYCO_SCRIPT_ASSERT(false, "a negation of a signed or float kind"); // E0303 refuses an unsigned one
                        return scalar_trap_t::none;
                    }
                }
            }
        };

        // ---- the built-in functions ---------------------------------------------------------------------------------

        // The math operations are math_function_t's, in its order.
        static_assert(static_cast<uint32_t>(operation_t::math_floor) - static_cast<uint32_t>(operation_t::math_floor) == static_cast<uint32_t>(math_function_t::floor), "math_floor is math_function_t's floor");
        static_assert(static_cast<uint32_t>(operation_t::math_ceil) - static_cast<uint32_t>(operation_t::math_floor) == static_cast<uint32_t>(math_function_t::ceil), "math_ceil is math_function_t's ceil");
        static_assert(static_cast<uint32_t>(operation_t::math_trunc) - static_cast<uint32_t>(operation_t::math_floor) == static_cast<uint32_t>(math_function_t::trunc), "math_trunc is math_function_t's trunc");
        static_assert(static_cast<uint32_t>(operation_t::math_round) - static_cast<uint32_t>(operation_t::math_floor) == static_cast<uint32_t>(math_function_t::round), "math_round is math_function_t's round");
        static_assert(static_cast<uint32_t>(operation_t::math_sqrt) - static_cast<uint32_t>(operation_t::math_floor) == static_cast<uint32_t>(math_function_t::sqrt), "math_sqrt is math_function_t's sqrt");
        static_assert(static_cast<uint32_t>(operation_t::math_fract) - static_cast<uint32_t>(operation_t::math_floor) == static_cast<uint32_t>(math_function_t::fract), "math_fract is math_function_t's fract");
        static_assert(static_cast<uint32_t>(operation_t::math_sign) - static_cast<uint32_t>(operation_t::math_floor) == static_cast<uint32_t>(math_function_t::sign), "math_sign is math_function_t's sign");
        static_assert(static_cast<uint32_t>(operation_t::math_radians) - static_cast<uint32_t>(operation_t::math_floor) == static_cast<uint32_t>(math_function_t::radians), "math_radians is math_function_t's radians");
        static_assert(static_cast<uint32_t>(operation_t::math_degrees) - static_cast<uint32_t>(operation_t::math_floor) == static_cast<uint32_t>(math_function_t::degrees), "math_degrees is math_function_t's degrees");
        static_assert(static_cast<uint32_t>(operation_t::math_mod) - static_cast<uint32_t>(operation_t::math_floor) == static_cast<uint32_t>(math_function_t::mod), "math_mod is math_function_t's mod");
        static_assert(static_cast<uint32_t>(operation_t::math_step) - static_cast<uint32_t>(operation_t::math_floor) == static_cast<uint32_t>(math_function_t::step), "math_step is math_function_t's step");
        static_assert(static_cast<uint32_t>(operation_t::math_mix) - static_cast<uint32_t>(operation_t::math_floor) == static_cast<uint32_t>(math_function_t::mix), "math_mix is math_function_t's mix");
        static_assert(static_cast<uint32_t>(operation_t::math_smoothstep) - static_cast<uint32_t>(operation_t::math_floor) == static_cast<uint32_t>(math_function_t::smoothstep), "math_smoothstep is math_function_t's smoothstep");
        static_assert(static_cast<uint32_t>(operation_t::math_sin) - static_cast<uint32_t>(operation_t::math_floor) == static_cast<uint32_t>(math_function_t::sin), "math_sin is math_function_t's sin");
        static_assert(static_cast<uint32_t>(operation_t::math_cos) - static_cast<uint32_t>(operation_t::math_floor) == static_cast<uint32_t>(math_function_t::cos), "math_cos is math_function_t's cos");
        static_assert(static_cast<uint32_t>(operation_t::math_tan) - static_cast<uint32_t>(operation_t::math_floor) == static_cast<uint32_t>(math_function_t::tan), "math_tan is math_function_t's tan");
        static_assert(static_cast<uint32_t>(operation_t::math_asin) - static_cast<uint32_t>(operation_t::math_floor) == static_cast<uint32_t>(math_function_t::asin), "math_asin is math_function_t's asin");
        static_assert(static_cast<uint32_t>(operation_t::math_acos) - static_cast<uint32_t>(operation_t::math_floor) == static_cast<uint32_t>(math_function_t::acos), "math_acos is math_function_t's acos");
        static_assert(static_cast<uint32_t>(operation_t::math_atan) - static_cast<uint32_t>(operation_t::math_floor) == static_cast<uint32_t>(math_function_t::atan), "math_atan is math_function_t's atan");
        static_assert(static_cast<uint32_t>(operation_t::math_exp) - static_cast<uint32_t>(operation_t::math_floor) == static_cast<uint32_t>(math_function_t::exp), "math_exp is math_function_t's exp");
        static_assert(static_cast<uint32_t>(operation_t::math_exp2) - static_cast<uint32_t>(operation_t::math_floor) == static_cast<uint32_t>(math_function_t::exp2), "math_exp2 is math_function_t's exp2");
        static_assert(static_cast<uint32_t>(operation_t::math_log) - static_cast<uint32_t>(operation_t::math_floor) == static_cast<uint32_t>(math_function_t::log), "math_log is math_function_t's log");
        static_assert(static_cast<uint32_t>(operation_t::math_log2) - static_cast<uint32_t>(operation_t::math_floor) == static_cast<uint32_t>(math_function_t::log2), "math_log2 is math_function_t's log2");
        static_assert(static_cast<uint32_t>(operation_t::math_log10) - static_cast<uint32_t>(operation_t::math_floor) == static_cast<uint32_t>(math_function_t::log10), "math_log10 is math_function_t's log10");
        static_assert(static_cast<uint32_t>(operation_t::math_atan2) - static_cast<uint32_t>(operation_t::math_floor) == static_cast<uint32_t>(math_function_t::atan2), "math_atan2 is math_function_t's atan2");
        static_assert(static_cast<uint32_t>(operation_t::math_pow) - static_cast<uint32_t>(operation_t::math_floor) == static_cast<uint32_t>(math_function_t::pow), "math_pow is math_function_t's pow");

        template <typename T>
        struct _function_t
        {
            static scalar_trap_t run(operation_t operation, view_t<const uint64_t> operands, scalar_kind_t other, uint64_t *result)
            {
                if constexpr (__is_same(T, bool))
                {
                    PYCO_SCRIPT_UNUSED(operation); // no built-in function takes a bool, which the checker refuses first
                    PYCO_SCRIPT_UNUSED(operands);
                    PYCO_SCRIPT_UNUSED(other);
                    PYCO_SCRIPT_UNUSED(result);
                    PYCO_SCRIPT_ASSERT(false, "a built-in function of a numeric kind");
                    return scalar_trap_t::none;
                }
                else
                {
                    T first = from_bits<T>(operands.data[0]);
                    T value = 0;
                    scalar_trap_t trap = scalar_trap_t::none;
                    switch (operation)
                    {
                    case operation_t::minimum:
                        value = minimum(first, from_bits<T>(operands.data[1]));
                        break;
                    case operation_t::maximum:
                        value = maximum(first, from_bits<T>(operands.data[1]));
                        break;
                    case operation_t::clamp:
                        value = clamp(first, from_bits<T>(operands.data[1]), from_bits<T>(operands.data[2]));
                        break;
                    case operation_t::absolute:
                        trap = absolute(first, &value);
                        break;
                    case operation_t::div_floor:
                    case operation_t::mod_floor:
                    case operation_t::div_euclid:
                    case operation_t::mod_euclid:
                        if constexpr (scalar_traits_t<T>::is_integer)
                        {
                            uint32_t function = static_cast<uint32_t>(operation) - static_cast<uint32_t>(operation_t::div_floor);
                            trap = integer_division(static_cast<integer_division_t>(function), first, from_bits<T>(operands.data[1]), &value);
                        }
                        else
                        {
                            PYCO_SCRIPT_ASSERT(false, "an integer division of integers");
                        }
                        break;
                    default:
                        if (operation >= operation_t::math_floor && operation <= operation_t::math_pow)
                        {
                            if constexpr (!scalar_traits_t<T>::is_integer)
                            {
                                math_function_t function = static_cast<math_function_t>(static_cast<uint32_t>(operation) - static_cast<uint32_t>(operation_t::math_floor));
                                uint32_t count = math_operands(function);
                                T second = count >= 2 ? from_bits<T>(operands.data[1]) : T(0);
                                T third = count >= 3 ? from_bits<T>(operands.data[2]) : T(0);
                                value = math_scalar(function, first, second, third);
                            }
                            else
                            {
                                PYCO_SCRIPT_ASSERT(false, "a math function of floats");
                            }
                        }
                        else if constexpr (scalar_traits_t<T>::is_integer)
                        {
                            value = _integer_function(operation, first, operands, other);
                        }
                        else
                        {
                            PYCO_SCRIPT_ASSERT(false, "a function of integers");
                        }
                        break;
                    }
                    if (trap == scalar_trap_t::none)
                    {
                        *result = to_bits(value);
                    }
                    return trap;
                }
            }

            // The functions of integers alone; a rotation's count is of its own integer kind, `other`.
            static T _integer_function(operation_t operation, T first, view_t<const uint64_t> operands, scalar_kind_t other)
            {
                switch (operation)
                {
                case operation_t::wrapping_add:
                    return wrapping_add(first, from_bits<T>(operands.data[1]));
                case operation_t::wrapping_subtract:
                    return wrapping_subtract(first, from_bits<T>(operands.data[1]));
                case operation_t::wrapping_multiply:
                    return wrapping_multiply(first, from_bits<T>(operands.data[1]));
                case operation_t::wrapping_negate:
                    return wrapping_negate(first);
                case operation_t::saturating_add:
                    return saturating_add(first, from_bits<T>(operands.data[1]));
                case operation_t::saturating_subtract:
                    return saturating_subtract(first, from_bits<T>(operands.data[1]));
                case operation_t::saturating_multiply:
                    return saturating_multiply(first, from_bits<T>(operands.data[1]));
                case operation_t::saturating_negate:
                    return saturating_negate(first);
                case operation_t::rotate_left:
                case operation_t::rotate_right:
                    // The count's own value, sign-extended in its bits, so -1 rotates the other way by one.
                    if (is_signed_kind(other))
                    {
                        int64_t count = static_cast<int64_t>(operands.data[1]);
                        return operation == operation_t::rotate_left ? rotate_left(first, count) : rotate_right(first, count);
                    }
                    return operation == operation_t::rotate_left ? rotate_left(first, operands.data[1]) : rotate_right(first, operands.data[1]);
                default:
                    PYCO_SCRIPT_ASSERT(false, "a function of integers");
                    return first;
                }
            }
        };

        // ---- conversions --------------------------------------------------------------------------------------------

        // `T(x)`: convert, for every pair but to `bool`, which is no conversion (E0310) and is refused first.
        template <typename From>
        struct _convert_t
        {
            template <typename To>
            struct to
            {
                static scalar_trap_t run(operation_t operation, uint64_t value, uint64_t *result)
                {
                    switch (operation)
                    {
                    case operation_t::convert:
                        if constexpr (__is_same(To, bool))
                        {
                            PYCO_SCRIPT_ASSERT(__is_same(From, bool), "only a bool converts to bool");
                            *result = value;
                            return scalar_trap_t::none;
                        }
                        else
                        {
                            To converted = 0;
                            scalar_trap_t trap = core::convert(from_bits<From>(value), &converted);
                            if (trap == scalar_trap_t::none)
                            {
                                *result = to_bits(converted);
                            }
                            return trap;
                        }
                    case operation_t::saturating_convert:
                        if constexpr ((scalar_traits_t<To>::is_integer && !__is_same(From, bool)) || (__is_same(To, float32_t) && __is_same(From, float64_t)))
                        {
                            *result = to_bits(core::saturating_convert<To>(from_bits<From>(value)));
                        }
                        else
                        {
                            PYCO_SCRIPT_ASSERT(false, "a saturating conversion its table covers");
                        }
                        return scalar_trap_t::none;
                    case operation_t::wrapping_convert:
                        if constexpr (scalar_traits_t<To>::is_integer && scalar_traits_t<From>::is_integer)
                        {
                            *result = to_bits(core::wrapping_convert<To>(from_bits<From>(value)));
                        }
                        else
                        {
                            PYCO_SCRIPT_ASSERT(false, "a wrapping conversion between integer kinds");
                        }
                        return scalar_trap_t::none;
                    case operation_t::bit_cast:
                        if constexpr (sizeof(To) == sizeof(From) && !__is_same(To, bool) && !__is_same(From, bool))
                        {
                            *result = to_bits(core::bit_cast<To>(from_bits<From>(value)));
                        }
                        else
                        {
                            PYCO_SCRIPT_ASSERT(false, "a bit_cast between scalar kinds of one size");
                        }
                        return scalar_trap_t::none;
                    default:
                        PYCO_SCRIPT_ASSERT(false, "a conversion");
                        return scalar_trap_t::none;
                    }
                }
            };
        };

        // ---- evaluate -----------------------------------------------------------------------------------------------

        scalar_trap_t evaluate(operation_t operation, scalar_kind_t kind, scalar_kind_t other, view_t<const uint64_t> operands, uint64_t *result)
        {
            switch (operation)
            {
            case operation_t::add:
            case operation_t::subtract:
            case operation_t::multiply:
            case operation_t::divide:
            case operation_t::remainder:
            case operation_t::bit_and:
            case operation_t::bit_or:
            case operation_t::bit_xor:
            case operation_t::logic_and:
            case operation_t::logic_or:
                PYCO_SCRIPT_ASSERT(operands.count == 2, "a binary operator's two operands");
                return _by_kind<_binary_t>(kind, scalar_trap_t::none, operation, operands.data[0], operands.data[1], result);
            case operation_t::shift_left:
            case operation_t::shift_right:
                PYCO_SCRIPT_ASSERT(operands.count == 2, "a shift's value and count");
                return _by_kind<_shift_t>(kind, scalar_trap_t::none, operation, operands.data[0], other, operands.data[1], result);
            case operation_t::equal:
            case operation_t::not_equal:
            case operation_t::less:
            case operation_t::less_equal:
            case operation_t::greater:
            case operation_t::greater_equal:
                PYCO_SCRIPT_ASSERT(operands.count == 2, "a comparison's two operands");
                return _by_kind<_comparison_t>(kind, scalar_trap_t::none, operation, operands.data[0], operands.data[1], result);
            case operation_t::negate:
            case operation_t::bit_not:
            case operation_t::logic_not:
                PYCO_SCRIPT_ASSERT(operands.count == 1, "a unary operator's operand");
                return _by_kind<_unary_t>(kind, scalar_trap_t::none, operation, operands.data[0], result);
            case operation_t::minimum:
            case operation_t::maximum:
            case operation_t::clamp:
            case operation_t::absolute:
            case operation_t::wrapping_add:
            case operation_t::wrapping_subtract:
            case operation_t::wrapping_multiply:
            case operation_t::wrapping_negate:
            case operation_t::saturating_add:
            case operation_t::saturating_subtract:
            case operation_t::saturating_multiply:
            case operation_t::saturating_negate:
            case operation_t::rotate_left:
            case operation_t::rotate_right:
            case operation_t::math_floor:
            case operation_t::math_ceil:
            case operation_t::math_trunc:
            case operation_t::math_round:
            case operation_t::math_sqrt:
            case operation_t::math_fract:
            case operation_t::math_sign:
            case operation_t::math_radians:
            case operation_t::math_degrees:
            case operation_t::math_mod:
            case operation_t::math_step:
            case operation_t::math_mix:
            case operation_t::math_smoothstep:
            case operation_t::math_sin:
            case operation_t::math_cos:
            case operation_t::math_tan:
            case operation_t::math_asin:
            case operation_t::math_acos:
            case operation_t::math_atan:
            case operation_t::math_exp:
            case operation_t::math_exp2:
            case operation_t::math_log:
            case operation_t::math_log2:
            case operation_t::math_log10:
            case operation_t::math_atan2:
            case operation_t::math_pow:
            case operation_t::div_floor:
            case operation_t::mod_floor:
            case operation_t::div_euclid:
            case operation_t::mod_euclid:
                PYCO_SCRIPT_ASSERT(operands.count >= 1, "a function's operands");
                return _by_kind<_function_t>(kind, scalar_trap_t::none, operation, operands, other, result);
            case operation_t::convert:
            case operation_t::saturating_convert:
            case operation_t::wrapping_convert:
            case operation_t::bit_cast:
                PYCO_SCRIPT_ASSERT(operands.count == 1, "a conversion's operand");
                return _by_kinds<_convert_t, scalar_trap_t>(kind, other, scalar_trap_t::none, operation, operands.data[0], result);
            }
            PYCO_SCRIPT_ASSERT(false, "an operation");
            return scalar_trap_t::none;
        }
    } // namespace core
} // namespace pyco_script
