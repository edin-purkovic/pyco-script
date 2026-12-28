// semantic/folding.cpp - constant values, and 03's operations on them (checker.h). **Every typed operation is core's**
// (core/evaluate.h, plans/003 06 Found 3): a value here is a type's bits, which core's one evaluator reads as the C
// type the VM computes in and gives to the same function the VM's handler calls, so a folded constant is what the
// operation gives when it runs. The checker decides what an operation means and which diagnostic its trap is; this file
// only names the operation and its types.

#include "checker.h"

#include <pyco-script/src/vm/vm_compile_time.h>

namespace pyco_script
{
    namespace semantic
    {
        // ---- values -------------------------------------------------------------------------------------------------

        // A value is its constant and its float detail, at one index in both arrays: a refusal of either adds
        // neither, so a later value's detail is never read past the details (plans/003 10 R7).
        static value_t _add_value(_checker_t *checker, const constant_t &constant, const _float_detail_t &detail)
        {
            model_t *model = checker->model;
            const constant_t added = constant; // copied: it may be one of the constants', which the room asked for moves
            const _float_detail_t given = detail;
            if (!core::reserve_each(uint64_t{model->constants.count} + 1, &model->constants, &checker->floats) || !core::push(&model->constants, added) || !core::push(&checker->floats, given))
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

        bool _fold_within(_checker_t *checker, _fold_limit_t limit, uint64_t count, source::range_t range)
        {
            if (checker->fold_limited)
            {
                return false;
            }
            bool memory = limit == _fold_limit_t::memory;
            uint64_t *spent = memory ? &checker->folded_bytes : &checker->folded_pairs;
            uint64_t most = memory ? vm::compile_time::MEMORY : FOLD_STEPS_MOST;
            if (count <= most - *spent)
            {
                *spent += count;
                return true;
            }
            checker->fold_limited = true;
            // An instance's own folds, what its generic's check left unfolded (006/04 R22), are charged as its
            // generic's are, so one may pass the limit its generic did not: at the call that asked for it then (AQ453).
            _limit_passed(checker, diagnostics::code_t::e9903, range, memory ? core::text("memory limit") : core::text("step limit"),
                          memory ? core::text("a constant's computation passes compile-time evaluation's memory limit") : core::text("a constant's computation passes compile-time evaluation's step limit"));
            return false;
        }

        bool _fold_text_within(_checker_t *checker, uint64_t length, source::range_t range)
        {
            return _fold_within(checker, _fold_limit_t::memory, vm::compile_time::kept_text(length), range);
        }

        bool _fold_values_within(_checker_t *checker, uint64_t count, source::range_t range)
        {
            return _fold_within(checker, _fold_limit_t::memory, count * vm::compile_time::KEPT_VALUE, range);
        }

        uint64_t _fold_text_room(const _checker_t *checker)
        {
            uint64_t left = vm::compile_time::MEMORY - checker->folded_bytes;
            uint64_t least = vm::compile_time::kept_text(0);
            return left > least ? (left - least) / 2 : 0; // the longest text whose `kept_text` fits
        }

        bool _fold_compared(_checker_t *checker, uint64_t bytes, source::range_t range)
        {
            uint64_t steps = vm::compile_time::steps_added(&checker->folded_compared, bytes, vm::compile_time::STEPS_PER_1024_BYTE);
            return steps == 0 || _fold_within(checker, _fold_limit_t::steps, steps, range);
        }

        value_t _string_value(_checker_t *checker, core::string_view_t text)
        {
            // Its bytes appended to the model's pool, grown by half again (AQ119, AQ664), its bits their run (005/05
            // R1). A folded string is held to the memory limit by its caller (R38) and a literal below 2^31 bytes by
            // E9904, so the run's length fits its 32 bits; a pool past 2^32 bytes is refused, since its offset no
            // longer fits.
            model_t *model = checker->model;
            PYCO_SCRIPT_ASSERT(text.length < (uint64_t{1} << 31), "a string constant below 2^31 bytes");
            uint64_t first = model->string_bytes.count;
            if (first + text.length > UINT32_MAX || !core::reserve_long(&model->string_bytes, first + text.length))
            {
                _refused(checker);
                return {0};
            }
            if (text.length > 0)
            {
                memcpy(model->string_bytes.data + first, text.data, text.length);
            }
            model->string_bytes.count = static_cast<uint32_t>(first + text.length);
            value_t value = _add_value(checker, {.type = TYPE_STRING, .bits = (first << 32) | text.length}, {});
            if (value._value == 0)
            {
                model->string_bytes.count = static_cast<uint32_t>(first);
            }
            return value;
        }

        value_t _structure_value(_checker_t *checker, type_t type, core::view_t<const value_t> fields)
        {
            model_t *model = checker->model;
            uint32_t first = model->members.count;
            for (uint32_t index = 0; index < fields.count; index++)
            {
                if (!core::push(&model->members, fields.data[index]))
                {
                    model->members.count = first;
                    _refused(checker);
                    return {0};
                }
            }
            value_t value = _add_value(checker, {.type = type, .bits = first}, {});
            if (value._value == 0)
            {
                model->members.count = first;
            }
            return value;
        }

        value_t _array_value(_checker_t *checker, type_t type, core::view_t<const value_t> elements)
        {
            model_t *model = checker->model;
            uint32_t first = model->members.count;
            for (uint32_t index = 0; index < elements.count; index++)
            {
                if (!core::push(&model->members, elements.data[index]))
                {
                    model->members.count = first;
                    _refused(checker);
                    return {0};
                }
            }
            value_t value = _add_value(checker, {.type = type, .bits = first | (uint64_t{elements.count} << 32)}, {});
            if (value._value == 0)
            {
                model->members.count = first;
            }
            return value;
        }

        value_t _map_value(_checker_t *checker, type_t type, core::view_t<const value_t> entries)
        {
            PYCO_SCRIPT_ASSERT(entries.count % 2 == 0, "a key and a value for each entry");
            model_t *model = checker->model;
            uint32_t first = model->members.count;
            for (uint32_t index = 0; index < entries.count; index++)
            {
                if (!core::push(&model->members, entries.data[index]))
                {
                    model->members.count = first;
                    _refused(checker);
                    return {0};
                }
            }
            // Its first member, and its entries' count above it, as an array's length is.
            value_t value = _add_value(checker, {.type = type, .bits = first | (uint64_t{entries.count / 2} << 32)}, {});
            if (value._value == 0)
            {
                model->members.count = first;
            }
            return value;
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

        // ---- core's evaluator ---------------------------------------------------------------------------------------

        // A scalar type's kind, as core's evaluator reads its bits.
        static core::scalar_kind_t _kind(type_t type)
        {
            switch (static_cast<type_kind_t>(type._value))
            {
            case type_kind_t::boolean:
                return core::scalar_kind_t::boolean;
            case type_kind_t::int8:
                return core::scalar_kind_t::int8;
            case type_kind_t::int16:
                return core::scalar_kind_t::int16;
            case type_kind_t::int32:
                return core::scalar_kind_t::int32;
            case type_kind_t::int64:
                return core::scalar_kind_t::int64;
            case type_kind_t::uint8:
                return core::scalar_kind_t::uint8;
            case type_kind_t::uint16:
                return core::scalar_kind_t::uint16;
            case type_kind_t::uint32:
                return core::scalar_kind_t::uint32;
            case type_kind_t::uint64:
                return core::scalar_kind_t::uint64;
            case type_kind_t::float32:
                return core::scalar_kind_t::float32;
            case type_kind_t::float64:
                return core::scalar_kind_t::float64;
            case type_kind_t::none:
            case type_kind_t::error:
            case type_kind_t::untyped_integer:
            case type_kind_t::untyped_float:
            case type_kind_t::string:
            case type_kind_t::signature:
            case type_kind_t::results:
            case type_kind_t::structure:
            case type_kind_t::distinct:
            case type_kind_t::enumeration:
            case type_kind_t::optional:
            case type_kind_t::result:
            case type_kind_t::array:
            case type_kind_t::fixed:
            case type_kind_t::map:
            case type_kind_t::span:
            case type_kind_t::vector:
            case type_kind_t::quaternion:
            case type_kind_t::matrix:
            case type_kind_t::interface:
            case type_kind_t::handle:
            case type_kind_t::parameter: // no value of a parameter's type is constant in its generic (03 R3)
                break;
            }
            PYCO_SCRIPT_ASSERT(false, "folding is of scalar types, a distinct type's on its representation");
            return core::scalar_kind_t::boolean;
        }

        static core::operation_t _operation(_operator_t operation)
        {
            switch (operation)
            {
            case _operator_t::add:
                return core::operation_t::add;
            case _operator_t::subtract:
                return core::operation_t::subtract;
            case _operator_t::multiply:
                return core::operation_t::multiply;
            case _operator_t::divide:
                return core::operation_t::divide;
            case _operator_t::remainder:
                return core::operation_t::remainder;
            case _operator_t::bit_and:
                return core::operation_t::bit_and;
            case _operator_t::bit_or:
                return core::operation_t::bit_or;
            case _operator_t::bit_xor:
                return core::operation_t::bit_xor;
            case _operator_t::shift_left:
                return core::operation_t::shift_left;
            case _operator_t::shift_right:
                return core::operation_t::shift_right;
            case _operator_t::logic_and:
                return core::operation_t::logic_and;
            case _operator_t::logic_or:
                return core::operation_t::logic_or;
            case _operator_t::equal:
                return core::operation_t::equal;
            case _operator_t::not_equal:
                return core::operation_t::not_equal;
            case _operator_t::less:
                return core::operation_t::less;
            case _operator_t::less_equal:
                return core::operation_t::less_equal;
            case _operator_t::greater:
                return core::operation_t::greater;
            case _operator_t::greater_equal:
                return core::operation_t::greater_equal;
            case _operator_t::none:
                break;
            }
            PYCO_SCRIPT_ASSERT(false, "an operator");
            return core::operation_t::add;
        }

        static core::operation_t _operation(built_in_t built_in)
        {
            switch (built_in)
            {
            case built_in_t::min:
                return core::operation_t::minimum;
            case built_in_t::max:
                return core::operation_t::maximum;
            case built_in_t::clamp:
                return core::operation_t::clamp;
            case built_in_t::abs:
                return core::operation_t::absolute;
            case built_in_t::wrapping_add:
                return core::operation_t::wrapping_add;
            case built_in_t::wrapping_sub:
                return core::operation_t::wrapping_subtract;
            case built_in_t::wrapping_mul:
                return core::operation_t::wrapping_multiply;
            case built_in_t::wrapping_neg:
                return core::operation_t::wrapping_negate;
            case built_in_t::checked_add:
                return core::operation_t::add; // its trap is `none`
            case built_in_t::checked_sub:
                return core::operation_t::subtract;
            case built_in_t::checked_mul:
                return core::operation_t::multiply;
            case built_in_t::checked_neg:
                return core::operation_t::negate;
            case built_in_t::saturating_add:
                return core::operation_t::saturating_add;
            case built_in_t::saturating_sub:
                return core::operation_t::saturating_subtract;
            case built_in_t::saturating_mul:
                return core::operation_t::saturating_multiply;
            case built_in_t::saturating_neg:
                return core::operation_t::saturating_negate;
            case built_in_t::rotate_left:
                return core::operation_t::rotate_left;
            case built_in_t::rotate_right:
                return core::operation_t::rotate_right;
            case built_in_t::checked_convert:
                return core::operation_t::convert;
            case built_in_t::saturating_convert:
                return core::operation_t::saturating_convert;
            case built_in_t::wrapping_convert:
                return core::operation_t::wrapping_convert;
            case built_in_t::bit_cast:
                return core::operation_t::bit_cast;
            case built_in_t::none:
            case built_in_t::assertion:
            case built_in_t::must:
#define PYCO_SCRIPT_MATH_FUNCTION(name, shapes, note) case built_in_t::math_##name: // never folded (18)
#define PYCO_SCRIPT_MATH_CONSTANT(name, float32_bits, float64_bits)
#include "math.inc"
#undef PYCO_SCRIPT_MATH_FUNCTION
#undef PYCO_SCRIPT_MATH_CONSTANT
#define PYCO_SCRIPT_STRINGS_FUNCTION(name, kind, parameters, result, signature) case built_in_t::strings_##name: // never folded (18)
#include "strings.inc"
#undef PYCO_SCRIPT_STRINGS_FUNCTION
                break;
            }
            PYCO_SCRIPT_ASSERT(false, "a scalar function");
            return core::operation_t::minimum;
        }

        static core::scalar_trap_t _evaluate(core::operation_t operation, type_t type, type_t other, core::view_t<const uint64_t> operands, uint64_t *result)
        {
            return core::evaluate(operation, _kind(type), _kind(other), operands, result);
        }

        // ---- operators ----------------------------------------------------------------------------------------------

        core::scalar_trap_t _fold_binary(type_t type, _operator_t operation, uint64_t left, uint64_t right, uint64_t *result)
        {
            const uint64_t operands[] = {left, right};
            return _evaluate(_operation(operation), type, type, {.data = operands, .count = 2}, result);
        }

        core::scalar_trap_t _fold_shift(type_t type, _operator_t operation, uint64_t value, type_t count_type, uint64_t count, uint64_t *result)
        {
            const uint64_t operands[] = {value, count};
            return _evaluate(_operation(operation), type, count_type, {.data = operands, .count = 2}, result);
        }

        bool _fold_comparison(type_t type, _operator_t operation, uint64_t left, uint64_t right)
        {
            const uint64_t operands[] = {left, right};
            uint64_t holds = 0;
            PYCO_SCRIPT_UNUSED(_evaluate(_operation(operation), type, type, {.data = operands, .count = 2}, &holds)); // comparisons never trap
            return holds != 0;
        }

        core::scalar_trap_t _fold_negate(type_t type, uint64_t value, uint64_t *result)
        {
            return _evaluate(core::operation_t::negate, type, type, {.data = &value, .count = 1}, result);
        }

        uint64_t _fold_bit_not(type_t type, uint64_t value)
        {
            uint64_t result = 0;
            PYCO_SCRIPT_UNUSED(_evaluate(core::operation_t::bit_not, type, type, {.data = &value, .count = 1}, &result)); // `~` never traps
            return result;
        }

        bool _is_finite(type_t type, uint64_t bits)
        {
            // A constant's type is a built-in: a distinct type's constants fold on its representation (005/02 R4).
            bool floating = same(type, TYPE_FLOAT32) || same(type, TYPE_FLOAT64);
            return !floating || core::is_finite(_kind(type), bits);
        }

        // ---- conversions --------------------------------------------------------------------------------------------

        core::scalar_trap_t _fold_convert(type_t to, type_t from, uint64_t value, uint64_t *result)
        {
            return _evaluate(core::operation_t::convert, to, from, {.data = &value, .count = 1}, result);
        }

        // A conversion that never traps, of `value` to `to` from `from`.
        static uint64_t _fold_total_conversion(core::operation_t operation, type_t to, type_t from, uint64_t value)
        {
            uint64_t result = 0;
            PYCO_SCRIPT_UNUSED(_evaluate(operation, to, from, {.data = &value, .count = 1}, &result));
            return result;
        }

        uint64_t _fold_saturating_convert(type_t to, type_t from, uint64_t value)
        {
            return _fold_total_conversion(core::operation_t::saturating_convert, to, from, value);
        }

        uint64_t _fold_wrapping_convert(type_t to, type_t from, uint64_t value)
        {
            return _fold_total_conversion(core::operation_t::wrapping_convert, to, from, value);
        }

        uint64_t _fold_bit_cast(type_t to, type_t from, uint64_t value)
        {
            return _fold_total_conversion(core::operation_t::bit_cast, to, from, value);
        }

        // ---- the built-in functions ---------------------------------------------------------------------------------

        core::scalar_trap_t _fold_built_in(built_in_t built_in, type_t type, core::view_t<const uint64_t> arguments, type_t second_type, uint64_t *result)
        {
            // Only a rotation has an operand of another type, its count; the others' are all of `type`.
            return _evaluate(_operation(built_in), type, same(second_type, TYPE_NONE) ? type : second_type, arguments, result);
        }
    } // namespace semantic
} // namespace pyco_script
