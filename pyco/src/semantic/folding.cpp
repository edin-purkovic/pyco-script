// semantic/folding.cpp - constant values, and 03's operations on them (checker.h). **Every typed operation is core's**
// (core/scalars.h, plans/003 04 K2): a value here is a type's bits, read as the C type the VM computes in, given to the
// same function the VM's handler calls, and written back, so a folded constant is what the operation gives when it
// runs. The checker decides what an operation means and which diagnostic its trap is; this file only computes.

#include "checker.h"

namespace pyco
{
    namespace semantic
    {
        // ---- values -------------------------------------------------------------------------------------------------

        static value_t _add_value(_checker_t *checker, const constant_t &constant, const _float_detail_t &detail)
        {
            model_t *model = checker->model;
            if (!core::push(&model->constants, constant) || !core::push(&checker->floats, detail))
            {
                _refused(checker);
                return {0};
            }
            return {model->constants.count - 1};
        }

        value_t _typed_value(_checker_t *checker, type_t type, uint64_t bits)
        {
            return _add_value(checker, {.type = type, .bits = bits}, {});
        }

        value_t _integer_value(_checker_t *checker, const core::exact_integer_t &integer)
        {
            return _add_value(checker, {.type = TYPE_UNTYPED_INTEGER, .integer = integer}, {});
        }

        value_t _float_value(_checker_t *checker, float32_t as_float32, float64_t as_float64, const _float_detail_t &detail)
        {
            return _add_value(checker, {.type = TYPE_UNTYPED_FLOAT, .as_float32 = as_float32, .as_float64 = as_float64}, detail);
        }

        const constant_t &_constant(const _checker_t *checker, value_t value)
        {
            return core::at(&checker->model->constants, value._value);
        }

        const _float_detail_t &_float_detail(const _checker_t *checker, value_t value)
        {
            return core::at(&checker->floats, value._value);
        }

        uint32_t _computation(_checker_t *checker, diagnostics::code_t code, uint32_t file, source::range_t range)
        {
            if (!core::push(&checker->computations, {.code = code, .file = file, .range = range, .reported = false}))
            {
                _refused(checker);
                return 0;
            }
            return checker->computations.count;
        }

        bool _take_float(_checker_t *checker, value_t value, type_t type, source::range_t use, bool given, uint64_t *bits)
        {
            const constant_t &constant = _constant(checker, value);
            uint32_t slot = same(type, TYPE_FLOAT32) ? 0 : 1;
            const _float_error_t error = _float_detail(checker, value).errors[slot];
            if (error.code == diagnostics::code_t::none)
            {
                *bits = slot == 0 ? core::bits_of(constant.as_float32) : core::bits_of(constant.as_float64);
                return true;
            }
            if (error.computation == 0)
            {
                diagnostics::report(checker->diagnostics, error.code, use);
                return false;
            }
            _computation_t &computation = core::at(&checker->computations, error.computation - 1);
            if (computation.reported)
            {
                return false;
            }
            computation.reported = true;
            diagnostics::report(checker->diagnostics, computation.code, computation.range);
            if (computation.code == diagnostics::code_t::e0304 && given)
            {
                // The operand stands where it was written, so the use that made it this type is shown (AI1).
                core::string_builder_t *label = _scratch(checker);
                if (!core::append(label, core::text("taken as `")) || !append_type_name(label, &checker->model->types, type) || !core::append(label, core::text("` here")))
                {
                    _refused(checker);
                }
                diagnostics::label(checker->diagnostics, use, core::view(label));
            }
            return false;
        }

        _operator_t _operator_of(syntax::token_kind_t kind)
        {
            switch (kind)
            {
            case syntax::token_kind_t::plus:
                return _operator_t::add;
            case syntax::token_kind_t::minus:
                return _operator_t::subtract;
            case syntax::token_kind_t::star:
                return _operator_t::multiply;
            case syntax::token_kind_t::slash:
                return _operator_t::divide;
            case syntax::token_kind_t::percent:
                return _operator_t::remainder;
            case syntax::token_kind_t::ampersand:
                return _operator_t::bit_and;
            case syntax::token_kind_t::bar:
                return _operator_t::bit_or;
            case syntax::token_kind_t::caret:
                return _operator_t::bit_xor;
            case syntax::token_kind_t::shift_left:
                return _operator_t::shift_left;
            case syntax::token_kind_t::shift_right:
                return _operator_t::shift_right;
            case syntax::token_kind_t::and_and:
            case syntax::token_kind_t::keyword_and: // E0313's, which the parser reads as `&&`
                return _operator_t::logic_and;
            case syntax::token_kind_t::bar_bar:
            case syntax::token_kind_t::keyword_or:
                return _operator_t::logic_or;
            case syntax::token_kind_t::equal_equal:
                return _operator_t::equal;
            case syntax::token_kind_t::bang_equal:
                return _operator_t::not_equal;
            case syntax::token_kind_t::less:
                return _operator_t::less;
            case syntax::token_kind_t::less_equal:
                return _operator_t::less_equal;
            case syntax::token_kind_t::greater:
                return _operator_t::greater;
            case syntax::token_kind_t::greater_equal:
                return _operator_t::greater_equal;
            default:
                return _operator_t::none;
            }
        }

        // ---- bits and C types ---------------------------------------------------------------------------------------

        template <typename T>
        static T _from_bits(uint64_t bits)
        {
            if constexpr (__is_same(T, float32_t))
            {
                return core::float32_of(static_cast<uint32_t>(bits));
            }
            else if constexpr (__is_same(T, float64_t))
            {
                return core::float64_of(bits);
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

        // An integer's two's complement sign-extended to 64 bits, a float's bits, a bool's 0 or 1.
        template <typename T>
        static uint64_t _to_bits(T value)
        {
            if constexpr (__is_same(T, float32_t) || __is_same(T, float64_t))
            {
                return core::bits_of(value);
            }
            else if constexpr (__is_same(T, bool))
            {
                return value ? 1 : 0;
            }
            else if constexpr (core::scalar_traits_t<T>::is_signed)
            {
                return static_cast<uint64_t>(static_cast<int64_t>(value));
            }
            else
            {
                return static_cast<uint64_t>(value);
            }
        }

        // Runs F<T>::run for the C type of a scalar type: the one place a type's handle becomes a C type.
        template <template <typename> typename F, typename R, typename... A>
        static R _by_type(type_t type, R otherwise, A... arguments)
        {
            switch (static_cast<type_kind_t>(type._value))
            {
            case type_kind_t::boolean:
                return F<bool>::run(arguments...);
            case type_kind_t::int8:
                return F<int8_t>::run(arguments...);
            case type_kind_t::int16:
                return F<int16_t>::run(arguments...);
            case type_kind_t::int32:
                return F<int32_t>::run(arguments...);
            case type_kind_t::int64:
                return F<int64_t>::run(arguments...);
            case type_kind_t::uint8:
                return F<uint8_t>::run(arguments...);
            case type_kind_t::uint16:
                return F<uint16_t>::run(arguments...);
            case type_kind_t::uint32:
                return F<uint32_t>::run(arguments...);
            case type_kind_t::uint64:
                return F<uint64_t>::run(arguments...);
            case type_kind_t::float32:
                return F<float32_t>::run(arguments...);
            case type_kind_t::float64:
                return F<float64_t>::run(arguments...);
            case type_kind_t::none:
            case type_kind_t::error:
            case type_kind_t::untyped_integer:
            case type_kind_t::untyped_float:
            case type_kind_t::signature:
            case type_kind_t::results:
                break;
            }
            PYCO_ASSERT(false, "folding is of scalar types");
            return otherwise;
        }

        // ---- operators ----------------------------------------------------------------------------------------------

        template <typename T>
        struct _binary_t
        {
            static core::scalar_trap_t run(_operator_t operation, uint64_t left_bits, uint64_t right_bits, uint64_t *result)
            {
                if constexpr (__is_same(T, bool))
                {
                    bool left = left_bits != 0;
                    bool right = right_bits != 0;
                    *result = operation == _operator_t::logic_and ? (left && right ? 1 : 0) : (left || right ? 1 : 0);
                    return core::scalar_trap_t::none;
                }
                else
                {
                    T left = _from_bits<T>(left_bits);
                    T right = _from_bits<T>(right_bits);
                    T value = 0;
                    core::scalar_trap_t trap = core::scalar_trap_t::none;
                    switch (operation)
                    {
                    case _operator_t::add:
                        trap = core::add(left, right, &value);
                        break;
                    case _operator_t::subtract:
                        trap = core::subtract(left, right, &value);
                        break;
                    case _operator_t::multiply:
                        trap = core::multiply(left, right, &value);
                        break;
                    case _operator_t::divide:
                        trap = core::divide(left, right, &value);
                        break;
                    case _operator_t::remainder:
                        trap = core::remainder(left, right, &value);
                        break;
                    case _operator_t::bit_and:
                    case _operator_t::bit_or:
                    case _operator_t::bit_xor:
                        if constexpr (core::scalar_traits_t<T>::is_integer)
                        {
                            using unsigned_t = typename core::scalar_traits_t<T>::unsigned_t;
                            unsigned_t first = static_cast<unsigned_t>(left);
                            unsigned_t second = static_cast<unsigned_t>(right);
                            unsigned_t bits = operation == _operator_t::bit_and ? static_cast<unsigned_t>(first & second) : (operation == _operator_t::bit_or ? static_cast<unsigned_t>(first | second) : static_cast<unsigned_t>(first ^ second));
                            value = static_cast<T>(bits);
                        }
                        break;
                    case _operator_t::none:
                    case _operator_t::shift_left:
                    case _operator_t::shift_right:
                    case _operator_t::logic_and:
                    case _operator_t::logic_or:
                    case _operator_t::equal:
                    case _operator_t::not_equal:
                    case _operator_t::less:
                    case _operator_t::less_equal:
                    case _operator_t::greater:
                    case _operator_t::greater_equal:
                        PYCO_ASSERT(false, "an arithmetic or bitwise operator");
                        break;
                    }
                    if (trap == core::scalar_trap_t::none)
                    {
                        *result = _to_bits(value);
                    }
                    return trap;
                }
            }
        };

        core::scalar_trap_t _fold_binary(type_t type, _operator_t operation, uint64_t left, uint64_t right, uint64_t *result)
        {
            return _by_type<_binary_t>(type, core::scalar_trap_t::none, operation, left, right, result);
        }

        // A shift's count, of any integer type, read as its own C type.
        template <typename C>
        struct _shift_count_t
        {
            template <typename T>
            static core::scalar_trap_t shift(_operator_t operation, T value, uint64_t count_bits, T *result)
            {
                C count = _from_bits<C>(count_bits);
                return operation == _operator_t::shift_left ? core::shift_left(value, count, result) : core::shift_right(value, count, result);
            }
        };

        template <typename T>
        struct _shift_t
        {
            static core::scalar_trap_t run(_operator_t operation, uint64_t value_bits, type_t count_type, uint64_t count_bits, uint64_t *result)
            {
                if constexpr (core::scalar_traits_t<T>::is_integer)
                {
                    T value = _from_bits<T>(value_bits);
                    T shifted = 0;
                    core::scalar_trap_t trap = core::scalar_trap_t::none;
                    switch (static_cast<type_kind_t>(count_type._value))
                    {
                    case type_kind_t::int8:
                        trap = _shift_count_t<int8_t>::shift(operation, value, count_bits, &shifted);
                        break;
                    case type_kind_t::int16:
                        trap = _shift_count_t<int16_t>::shift(operation, value, count_bits, &shifted);
                        break;
                    case type_kind_t::int32:
                        trap = _shift_count_t<int32_t>::shift(operation, value, count_bits, &shifted);
                        break;
                    case type_kind_t::int64:
                        trap = _shift_count_t<int64_t>::shift(operation, value, count_bits, &shifted);
                        break;
                    case type_kind_t::uint8:
                        trap = _shift_count_t<uint8_t>::shift(operation, value, count_bits, &shifted);
                        break;
                    case type_kind_t::uint16:
                        trap = _shift_count_t<uint16_t>::shift(operation, value, count_bits, &shifted);
                        break;
                    case type_kind_t::uint32:
                        trap = _shift_count_t<uint32_t>::shift(operation, value, count_bits, &shifted);
                        break;
                    case type_kind_t::uint64:
                        trap = _shift_count_t<uint64_t>::shift(operation, value, count_bits, &shifted);
                        break;
                    case type_kind_t::none:
                    case type_kind_t::error:
                    case type_kind_t::boolean:
                    case type_kind_t::float32:
                    case type_kind_t::float64:
                    case type_kind_t::untyped_integer:
                    case type_kind_t::untyped_float:
                    case type_kind_t::signature:
                    case type_kind_t::results:
                        PYCO_ASSERT(false, "a shift count of an integer type");
                        break;
                    }
                    if (trap == core::scalar_trap_t::none)
                    {
                        *result = _to_bits(shifted);
                    }
                    return trap;
                }
                else
                {
                    PYCO_UNUSED(operation); // shifts are of integers alone, which the checker has made sure of
                    PYCO_UNUSED(value_bits);
                    PYCO_UNUSED(count_type);
                    PYCO_UNUSED(count_bits);
                    PYCO_UNUSED(result);
                    PYCO_ASSERT(false, "a shift of an integer type");
                    return core::scalar_trap_t::none;
                }
            }
        };

        core::scalar_trap_t _fold_shift(type_t type, _operator_t operation, uint64_t value, type_t count_type, uint64_t count, uint64_t *result)
        {
            return _by_type<_shift_t>(type, core::scalar_trap_t::none, operation, value, count_type, count, result);
        }

        template <typename T>
        struct _comparison_t
        {
            static bool run(_operator_t operation, uint64_t left_bits, uint64_t right_bits)
            {
                T left = _from_bits<T>(left_bits);
                T right = _from_bits<T>(right_bits);
                switch (operation)
                {
                case _operator_t::equal:
                    return left == right;
                case _operator_t::not_equal:
                    return left != right;
                case _operator_t::less:
                    return left < right;
                case _operator_t::less_equal:
                    return left <= right;
                case _operator_t::greater:
                    return left > right;
                case _operator_t::greater_equal:
                    return left >= right;
                default:
                    PYCO_ASSERT(false, "a comparison operator");
                    return false;
                }
            }
        };

        bool _fold_comparison(type_t type, _operator_t operation, uint64_t left, uint64_t right)
        {
            return _by_type<_comparison_t>(type, false, operation, left, right);
        }

        template <typename T>
        struct _negate_t
        {
            static core::scalar_trap_t run(uint64_t value_bits, uint64_t *result)
            {
                if constexpr (core::scalar_traits_t<T>::is_signed && !__is_same(T, bool))
                {
                    T value = 0;
                    core::scalar_trap_t trap = core::negate(_from_bits<T>(value_bits), &value);
                    if (trap == core::scalar_trap_t::none)
                    {
                        *result = _to_bits(value);
                    }
                    return trap;
                }
                else
                {
                    PYCO_UNUSED(value_bits); // unary `-` on an unsigned type or `bool` is refused before it folds
                    PYCO_UNUSED(result);
                    PYCO_ASSERT(false, "a negation of a signed or float type");
                    return core::scalar_trap_t::none;
                }
            }
        };

        core::scalar_trap_t _fold_negate(type_t type, uint64_t value, uint64_t *result)
        {
            return _by_type<_negate_t>(type, core::scalar_trap_t::none, value, result);
        }

        template <typename T>
        struct _bit_not_t
        {
            static uint64_t run(uint64_t value_bits)
            {
                if constexpr (core::scalar_traits_t<T>::is_integer)
                {
                    using unsigned_t = typename core::scalar_traits_t<T>::unsigned_t;
                    return _to_bits(static_cast<T>(static_cast<unsigned_t>(~static_cast<unsigned_t>(_from_bits<T>(value_bits)))));
                }
                else
                {
                    PYCO_ASSERT(false, "`~` on an integer type");
                    return value_bits;
                }
            }
        };

        uint64_t _fold_bit_not(type_t type, uint64_t value)
        {
            return _by_type<_bit_not_t>(type, uint64_t{0}, value);
        }

        bool _is_finite(type_t type, uint64_t bits)
        {
            if (same(type, TYPE_FLOAT32))
            {
                return (bits & 0x7F800000u) != 0x7F800000u;
            }
            if (same(type, TYPE_FLOAT64))
            {
                return (bits & 0x7FF0000000000000ull) != 0x7FF0000000000000ull;
            }
            return true;
        }

        // ---- conversions --------------------------------------------------------------------------------------------

        // Runs F<To>::template from<From> for both C types.
        template <template <typename> typename F, typename R, typename... A>
        static R _by_types(type_t to, type_t from, R otherwise, A... arguments)
        {
            switch (static_cast<type_kind_t>(from._value))
            {
            case type_kind_t::boolean:
                return _by_type<F<bool>::template to, R>(to, otherwise, arguments...);
            case type_kind_t::int8:
                return _by_type<F<int8_t>::template to, R>(to, otherwise, arguments...);
            case type_kind_t::int16:
                return _by_type<F<int16_t>::template to, R>(to, otherwise, arguments...);
            case type_kind_t::int32:
                return _by_type<F<int32_t>::template to, R>(to, otherwise, arguments...);
            case type_kind_t::int64:
                return _by_type<F<int64_t>::template to, R>(to, otherwise, arguments...);
            case type_kind_t::uint8:
                return _by_type<F<uint8_t>::template to, R>(to, otherwise, arguments...);
            case type_kind_t::uint16:
                return _by_type<F<uint16_t>::template to, R>(to, otherwise, arguments...);
            case type_kind_t::uint32:
                return _by_type<F<uint32_t>::template to, R>(to, otherwise, arguments...);
            case type_kind_t::uint64:
                return _by_type<F<uint64_t>::template to, R>(to, otherwise, arguments...);
            case type_kind_t::float32:
                return _by_type<F<float32_t>::template to, R>(to, otherwise, arguments...);
            case type_kind_t::float64:
                return _by_type<F<float64_t>::template to, R>(to, otherwise, arguments...);
            case type_kind_t::none:
            case type_kind_t::error:
            case type_kind_t::untyped_integer:
            case type_kind_t::untyped_float:
            case type_kind_t::signature:
            case type_kind_t::results:
                break;
            }
            PYCO_ASSERT(false, "a conversion from a scalar type");
            return otherwise;
        }

        // `T(x)`: core::convert, for every pair but to `bool`, which is no conversion (E0310) and is refused first.
        template <typename From>
        struct _convert_t
        {
            template <typename To>
            struct to
            {
                static core::scalar_trap_t run(uint64_t value, uint64_t *result)
                {
                    if constexpr (__is_same(To, bool))
                    {
                        PYCO_ASSERT(__is_same(From, bool), "only a bool converts to bool");
                        *result = value;
                        return core::scalar_trap_t::none;
                    }
                    else
                    {
                        To converted = 0;
                        core::scalar_trap_t trap = core::convert(_from_bits<From>(value), &converted);
                        if (trap == core::scalar_trap_t::none)
                        {
                            *result = _to_bits(converted);
                        }
                        return trap;
                    }
                }
            };
        };

        core::scalar_trap_t _fold_convert(type_t to, type_t from, uint64_t value, uint64_t *result)
        {
            return _by_types<_convert_t, core::scalar_trap_t>(to, from, core::scalar_trap_t::none, value, result);
        }

        template <typename From>
        struct _saturating_convert_t
        {
            template <typename To>
            struct to
            {
                static uint64_t run(uint64_t value)
                {
                    constexpr bool covered = (core::scalar_traits_t<To>::is_integer && !__is_same(From, bool)) || (__is_same(To, float32_t) && __is_same(From, float64_t));
                    if constexpr (covered)
                    {
                        return _to_bits(core::saturating_convert<To>(_from_bits<From>(value)));
                    }
                    else
                    {
                        PYCO_ASSERT(false, "a saturating conversion its table covers");
                        return value;
                    }
                }
            };
        };

        uint64_t _fold_saturating_convert(type_t to, type_t from, uint64_t value)
        {
            return _by_types<_saturating_convert_t, uint64_t>(to, from, uint64_t{0}, value);
        }

        template <typename From>
        struct _wrapping_convert_t
        {
            template <typename To>
            struct to
            {
                static uint64_t run(uint64_t value)
                {
                    if constexpr (core::scalar_traits_t<To>::is_integer && core::scalar_traits_t<From>::is_integer)
                    {
                        return _to_bits(core::wrapping_convert<To>(_from_bits<From>(value)));
                    }
                    else
                    {
                        PYCO_ASSERT(false, "a wrapping conversion between integer types");
                        return value;
                    }
                }
            };
        };

        uint64_t _fold_wrapping_convert(type_t to, type_t from, uint64_t value)
        {
            return _by_types<_wrapping_convert_t, uint64_t>(to, from, uint64_t{0}, value);
        }

        template <typename From>
        struct _bit_cast_t
        {
            template <typename To>
            struct to
            {
                static uint64_t run(uint64_t value)
                {
                    if constexpr (sizeof(To) == sizeof(From) && !__is_same(To, bool) && !__is_same(From, bool))
                    {
                        return _to_bits(core::bit_cast<To>(_from_bits<From>(value)));
                    }
                    else
                    {
                        PYCO_ASSERT(false, "a bit_cast between scalar types of one size");
                        return value;
                    }
                }
            };
        };

        uint64_t _fold_bit_cast(type_t to, type_t from, uint64_t value)
        {
            return _by_types<_bit_cast_t, uint64_t>(to, from, uint64_t{0}, value);
        }

        // ---- the built-in functions ---------------------------------------------------------------------------------

        template <typename T>
        struct _built_in_t
        {
            static core::scalar_trap_t run(built_in_t built_in, core::view_t<const uint64_t> arguments, type_t second_type, uint64_t *result)
            {
                if constexpr (__is_same(T, bool))
                {
                    PYCO_UNUSED(built_in); // no built-in function takes a bool, which the checker refuses first
                    PYCO_UNUSED(arguments);
                    PYCO_UNUSED(second_type);
                    PYCO_UNUSED(result);
                    PYCO_ASSERT(false, "a built-in function of a numeric type");
                    return core::scalar_trap_t::none;
                }
                else
                {
                    T first = _from_bits<T>(arguments.data[0]);
                    T value = 0;
                    core::scalar_trap_t trap = core::scalar_trap_t::none;
                    switch (built_in)
                    {
                    case built_in_t::min:
                        value = core::minimum(first, _from_bits<T>(arguments.data[1]));
                        break;
                    case built_in_t::max:
                        value = core::maximum(first, _from_bits<T>(arguments.data[1]));
                        break;
                    case built_in_t::clamp:
                        value = core::clamp(first, _from_bits<T>(arguments.data[1]), _from_bits<T>(arguments.data[2]));
                        break;
                    case built_in_t::abs:
                        trap = core::absolute(first, &value);
                        break;
                    case built_in_t::wrapping_add:
                    case built_in_t::wrapping_sub:
                    case built_in_t::wrapping_mul:
                    case built_in_t::wrapping_neg:
                    case built_in_t::saturating_add:
                    case built_in_t::saturating_sub:
                    case built_in_t::saturating_mul:
                    case built_in_t::saturating_neg:
                    case built_in_t::rotate_left:
                    case built_in_t::rotate_right:
                        if constexpr (core::scalar_traits_t<T>::is_integer)
                        {
                            value = _integer_function(built_in, first, arguments, second_type);
                        }
                        break;
                    case built_in_t::none:
                    case built_in_t::saturating_convert:
                    case built_in_t::wrapping_convert:
                    case built_in_t::bit_cast:
                    case built_in_t::assertion:
                        PYCO_ASSERT(false, "a scalar function");
                        break;
                    }
                    if (trap == core::scalar_trap_t::none)
                    {
                        *result = _to_bits(value);
                    }
                    return trap;
                }
            }

            // The functions of integers alone; a rotation's count is of its own integer type.
            static T _integer_function(built_in_t built_in, T first, core::view_t<const uint64_t> arguments, type_t second_type)
            {
                switch (built_in)
                {
                case built_in_t::wrapping_add:
                    return core::wrapping_add(first, _from_bits<T>(arguments.data[1]));
                case built_in_t::wrapping_sub:
                    return core::wrapping_subtract(first, _from_bits<T>(arguments.data[1]));
                case built_in_t::wrapping_mul:
                    return core::wrapping_multiply(first, _from_bits<T>(arguments.data[1]));
                case built_in_t::wrapping_neg:
                    return core::wrapping_negate(first);
                case built_in_t::saturating_add:
                    return core::saturating_add(first, _from_bits<T>(arguments.data[1]));
                case built_in_t::saturating_sub:
                    return core::saturating_subtract(first, _from_bits<T>(arguments.data[1]));
                case built_in_t::saturating_mul:
                    return core::saturating_multiply(first, _from_bits<T>(arguments.data[1]));
                case built_in_t::saturating_neg:
                    return core::saturating_negate(first);
                case built_in_t::rotate_left:
                case built_in_t::rotate_right:
                {
                    // The count's own value, sign-extended in its bits, so -1 rotates the other way by one.
                    int64_t count = is_signed(second_type) ? static_cast<int64_t>(arguments.data[1]) : 0;
                    if (is_signed(second_type))
                    {
                        return built_in == built_in_t::rotate_left ? core::rotate_left(first, count) : core::rotate_right(first, count);
                    }
                    uint64_t unsigned_count = arguments.data[1];
                    return built_in == built_in_t::rotate_left ? core::rotate_left(first, unsigned_count) : core::rotate_right(first, unsigned_count);
                }
                default:
                    PYCO_ASSERT(false, "an integer function");
                    return first;
                }
            }
        };

        core::scalar_trap_t _fold_built_in(built_in_t built_in, type_t type, core::view_t<const uint64_t> arguments, type_t second_type, uint64_t *result)
        {
            return _by_type<_built_in_t>(type, core::scalar_trap_t::none, built_in, arguments, second_type, result);
        }
    } // namespace semantic
} // namespace pyco
