// codegen/selection.cpp - instruction selection (plans/003 07 R1, R2, R4): the lookup from an IR operation of its types
// to the one table row that computes it, by the table's own columns, the rule the bytecode suite's table case holds;
// free conversions; which constants an instruction's form takes as immediates; and the forms of a fused
// compare-and-branch. allocation.cpp plans each operand by it, and emission.cpp emits by it, so the two never disagree.

#include "generator.h"

namespace pyco_script
{
    namespace codegen
    {
        bytecode::type_t type_of(ir::type_t type)
        {
            PYCO_SCRIPT_ASSERT(ir::is_scalar(type), "a scalar type");
            return static_cast<bytecode::type_t>(type._value - ir::TYPE_BOOL._value); // both in core's order
        }

        // ---- free conversions (R1) ----------------------------------------------------------------------------------

        // An integer type's range lies within another's: every value of `from` is a value of `to`.
        static bool _within(ir::type_t from, ir::type_t to)
        {
            if (ir::same(from, ir::TYPE_BOOL))
            {
                return ir::is_integer(to);
            }
            if (!ir::is_integer(from) || !ir::is_integer(to))
            {
                return false;
            }
            uint32_t from_width = ir::bit_width(from);
            uint32_t to_width = ir::bit_width(to);
            if (ir::is_signed(from) == ir::is_signed(to))
            {
                return from_width <= to_width;
            }
            return !ir::is_signed(from) && from_width < to_width; // an unsigned type in a wider signed one
        }

        bool conversion_is_free(ir::opcode_t opcode, ir::type_t from, ir::type_t to)
        {
            // Canonical bits are a signed type's sign-extended and anything else's zero-extended (R2), so a conversion
            // is free when it gives every value of `from` back as itself in `to`, or, wrapping and bit-casting, when
            // `to`'s canonical bits for the result are `from`'s for the operand.
            switch (opcode)
            {
            case ir::opcode_t::convert:
            case ir::opcode_t::convert_checked:
            case ir::opcode_t::saturating_convert:
                return _within(from, to);
            case ir::opcode_t::wrapping_convert:
                if (!ir::is_integer(from) || !ir::is_integer(to))
                {
                    return false;
                }
                // Into 64 bits every integer's canonical bits are its wrapped value's: a signed source's sign-extended
                // bits are the two's complement a wrap gives, and an unsigned one's are its value.
                return _within(from, to) || ir::bit_width(to) == 64;
            case ir::opcode_t::bit_cast:
                // A float's bits are never free: a NaN's give the canonical NaN's (03). From an integer, zero-extended
                // bits are a float's canonical ones, and 64-bit ones are any 64-bit type's.
                if (ir::is_float(from))
                {
                    return false;
                }
                if (ir::bit_width(from) == 64)
                {
                    return ir::bit_width(to) == 64;
                }
                return !ir::is_signed(from) && ir::bit_width(from) == ir::bit_width(to) && !ir::is_signed(to) && !ir::is_integer(to);
            default:
                return false;
            }
        }

        // ---- the lookup (R1, R4) ------------------------------------------------------------------------------------

        static bool _value_form(bytecode::format_t format)
        {
            return format == bytecode::format_t::abc || format == bytecode::format_t::abc_count || format == bytecode::format_t::abcd || format == bytecode::format_t::ab ||
                   (bytecode::is_narrow(format) && format != bytecode::format_t::narrow_ab_immediate);
        }

        // The rows of `evaluation` in a value form, for the operand and result types: the first, and how many there
        // are.
        static uint32_t _matching(core::operation_t evaluation, bytecode::type_t operand, bytecode::type_t result, bytecode::opcode_t *first)
        {
            uint32_t found = 0;
            for (uint32_t index = 0; index < bytecode::opcode_count(); index++)
            {
                bytecode::opcode_t opcode = static_cast<bytecode::opcode_t>(index);
                const bytecode::opcode_info_t &info = bytecode::opcode_info(opcode);
                if (!info.evaluated || !_value_form(info.format))
                {
                    continue;
                }
                if (info.evaluation == evaluation && bytecode::in_class(info.result, result) && bytecode::in_class(info.operands, operand))
                {
                    if (found == 0)
                    {
                        *first = opcode;
                    }
                    found++;
                }
            }
            return found;
        }

        bool row_of(ir::opcode_t opcode, ir::type_t operand, ir::type_t result, bytecode::opcode_t *row, bool *swapped)
        {
            const ir::operation_info_t &info = ir::operation_info(opcode);
            *swapped = false;
            if (!info.evaluated || !ir::is_scalar(operand) || !ir::is_scalar(result))
            {
                return false;
            }
            if (info.form == ir::form_t::conversion)
            {
                if (conversion_is_free(opcode, operand, result))
                {
                    return false;
                }
                // The row of the conversion's own evaluation. A bit_cast between two integer types of one width gives
                // the bits a wrap to the target does (03), so the wrap's row computes it: the bytecode has no integer
                // bit_cast rows, and the codegen suite's selection case holds this to the table's samples.
                core::operation_t evaluation = info.evaluation;
                if (opcode == ir::opcode_t::bit_cast && ir::is_integer(operand) && ir::is_integer(result))
                {
                    evaluation = core::operation_t::wrapping_convert;
                }
                return _matching(evaluation, type_of(operand), type_of(result), row) > 0;
            }
            // 21's operations of no row of their own evaluation (plans/005-data 09 R17): a formula function its type's
            // coded row, a division `integer_division`, `radians` and `degrees` the multiply the expansion makes.
            bool single = ir::same(operand, ir::TYPE_FLOAT32);
            if (opcode == ir::opcode_t::math_radians || opcode == ir::opcode_t::math_degrees)
            {
                *row = single ? bytecode::opcode_t::multiply_float32 : bytecode::opcode_t::multiply_float64;
                return true;
            }
            if (opcode >= ir::opcode_t::math_fract && opcode <= ir::opcode_t::math_pow)
            {
                *row = single ? bytecode::opcode_t::math_float32 : bytecode::opcode_t::math_float64;
                return true;
            }
            if (opcode >= ir::opcode_t::div_floor && opcode <= ir::opcode_t::mod_euclid)
            {
                *row = bytecode::opcode_t::integer_division;
                return true;
            }
            // `>` and `>=` are `<` and `<=` swapped.
            core::operation_t evaluation = info.evaluation;
            if (evaluation == core::operation_t::greater || evaluation == core::operation_t::greater_equal)
            {
                evaluation = evaluation == core::operation_t::greater ? core::operation_t::less : core::operation_t::less_equal;
                *swapped = true;
            }
            return _matching(evaluation, type_of(operand), type_of(result), row) > 0;
        }

        bool _lookup_row(_lookup_t *lookup, ir::opcode_t opcode, ir::type_t operand, ir::type_t result, bytecode::opcode_t *row, bool *swapped, bool *refused)
        {
            // Two bits per entry beside the row: 0 not looked up, 1 none, and otherwise the row plus 2, swapped in the
            // top bit.
            uint32_t entry = (static_cast<uint32_t>(opcode) * ir::TYPE_COUNT + operand._value) * ir::TYPE_COUNT + result._value;
            if (lookup->rows.count == 0 && !_fill(&lookup->rows, ir::opcode_count() * ir::TYPE_COUNT * ir::TYPE_COUNT, uint16_t{0}))
            {
                *refused = true;
                return false;
            }
            uint16_t cached = lookup->rows.data[entry];
            if (cached == 0)
            {
                bytecode::opcode_t found = bytecode::opcode_t::extended;
                bool found_swapped = false;
                cached = row_of(opcode, operand, result, &found, &found_swapped) ? static_cast<uint16_t>((static_cast<uint32_t>(found) + 2) | (found_swapped ? 0x8000u : 0u)) : uint16_t{1};
                lookup->rows.data[entry] = cached;
            }
            if (cached == 1)
            {
                return false;
            }
            *row = static_cast<bytecode::opcode_t>((cached & 0x7FFFu) - 2);
            *swapped = (cached & 0x8000u) != 0;
            return true;
        }

        bool _branch_row(bytecode::format_t format, core::operation_t evaluation, ir::type_t type, bytecode::opcode_t *row)
        {
            for (uint32_t index = 0; index < bytecode::opcode_count(); index++)
            {
                bytecode::opcode_t opcode = static_cast<bytecode::opcode_t>(index);
                const bytecode::opcode_info_t &info = bytecode::opcode_info(opcode);
                if (info.format == format && info.evaluation == evaluation && bytecode::in_class(info.operands, type_of(type)))
                {
                    *row = opcode;
                    return true;
                }
            }
            return false;
        }

        // The row of an immediate form: `evaluation` (add or subtract) of `type`.
        static bool _immediate_row(core::operation_t evaluation, ir::type_t type, bytecode::opcode_t *row)
        {
            for (uint32_t index = 0; index < bytecode::opcode_count(); index++)
            {
                bytecode::opcode_t opcode = static_cast<bytecode::opcode_t>(index);
                const bytecode::opcode_info_t &info = bytecode::opcode_info(opcode);
                if ((info.format == bytecode::format_t::ab_immediate || info.format == bytecode::format_t::narrow_ab_immediate) && info.evaluation == evaluation && bytecode::in_class(info.result, type_of(type)))
                {
                    *row = opcode;
                    return true;
                }
            }
            return false;
        }

        // ---- immediates (R2) ----------------------------------------------------------------------------------------

        bool _fits_word(ir::type_t type, uint64_t bits, uint32_t *word)
        {
            if (ir::same(type, ir::TYPE_FLOAT64))
            {
                return false; // a float64 is always the pool's
            }
            *word = static_cast<uint32_t>(bits);
            return bytecode::extend(type_of(type), *word) == bits;
        }

        bool _fits_short(ir::type_t type, uint64_t bits, uint32_t *short_bits)
        {
            if (!ir::is_integer(type) && !ir::same(type, ir::TYPE_BOOL))
            {
                return false;
            }
            *short_bits = static_cast<uint32_t>(bits & 0xFFFFu);
            uint64_t extended = ir::is_signed(type) ? static_cast<uint64_t>(static_cast<int64_t>(static_cast<int16_t>(*short_bits))) : *short_bits;
            return extended == bits;
        }

        // ---- values -------------------------------------------------------------------------------------------------

        uint32_t _value_count(const _function_state_t *state)
        {
            return state->function->values.count + state->loads.count;
        }

        bool _value_is_constant(const _function_state_t *state, uint32_t value)
        {
            return value < state->function->values.count && state->function->values.data[value].kind == ir::value_kind_t::constant;
        }

        static const ir::value_row_t &_row(const _function_state_t *state, uint32_t value)
        {
            return state->function->values.data[value];
        }

        bool _fixed_index_folds(const _function_state_t *state, const ir::instruction_t &row)
        {
            ir::form_t form = ir::operation_info(row.opcode).form;
            if (form != ir::form_t::fixed_load && form != ir::form_t::fixed_store)
            {
                return false; // before any operand is read: another row may have none, nor its function (AQ591)
            }
            uint32_t index = state->function->operands.data[row.first_operand]._value;
            if (!_value_is_constant(state, index))
            {
                return false;
            }
            uint32_t leaf = 0;
            ir::type_t fixed = ir::access_type(state->ir, state->function, state->function->accesses.data[row.first_access], &leaf);
            // Its canonical bits as a uint64, as the row reads them: a negative one of a signed type is past every
            // length.
            return _row(state, index).bits < ir::structure(state->ir, fixed).length;
        }

        // ---- an instruction's selection -----------------------------------------------------------------------------

        _selection_t _select(_function_state_t *state, uint32_t instruction)
        {
            const ir::function_t *function = state->function;
            const ir::instruction_t &row = function->instructions.data[instruction];
            const ir::operation_info_t &info = ir::operation_info(row.opcode);
            _selection_t selection = {.shape = _shape_t::row, .opcode = bytecode::opcode_t::extended, .swapped = false, .immediate_slot = _NONE, .immediate = 0};
            if (info.form == ir::form_t::step)
            {
                selection.shape = _shape_t::step;
                return selection;
            }
            if (ir::is_call(info.form))
            {
                selection.shape = _shape_t::call;
                return selection;
            }
            // A function value's make (006/01 R14): its slot and its captures by reference, as a slot operation's; an
            // interface value's (006/02 R2) its slot and its held struct, or its held scalar's register.
            if (info.form == ir::form_t::function_make || info.form == ir::form_t::interface_make)
            {
                selection.shape = _shape_t::memory;
                return selection;
            }
            if (state->fused.data[instruction])
            {
                selection.shape = _shape_t::fused;
                return selection;
            }
            if (info.form == ir::form_t::load || info.form == ir::form_t::store || info.form == ir::form_t::copy || info.form == ir::form_t::copy_constant || info.form == ir::form_t::zero || info.form == ir::form_t::compare ||
                info.form == ir::form_t::make_case || info.form == ir::form_t::make_case_of || info.form == ir::form_t::unpack_case || info.form == ir::form_t::append || info.form == ir::form_t::join || info.form == ir::form_t::measure ||
                info.form == ir::form_t::byte || info.form == ir::form_t::slice || info.form == ir::form_t::decode || info.form == ir::form_t::move || info.form == ir::form_t::text || info.form == ir::form_t::find || info.form == ir::form_t::trim || info.form == ir::form_t::strings_call ||
                info.form == ir::form_t::array_measure || info.form == ir::form_t::array_load || info.form == ir::form_t::array_store || info.form == ir::form_t::array_push || info.form == ir::form_t::array_pop ||
                info.form == ir::form_t::array_slice || info.form == ir::form_t::array_record_load || info.form == ir::form_t::array_record_store || info.form == ir::form_t::array_record_push ||
                info.form == ir::form_t::array_record_pop || info.form == ir::form_t::array_split || info.form == ir::form_t::fixed_load || info.form == ir::form_t::fixed_store ||
                info.form == ir::form_t::fixed_record_load || info.form == ir::form_t::fixed_record_store || info.form == ir::form_t::fixed_fill || info.form == ir::form_t::fixed_record_fill ||
                info.form == ir::form_t::fixed_slice || info.form == ir::form_t::array_call || info.form == ir::form_t::element_reference || info.form == ir::form_t::map_call || info.form == ir::form_t::map_measure ||
                info.form == ir::form_t::span_call || info.form == ir::form_t::vector_call)
            {
                selection.shape = _shape_t::memory;
                return selection;
            }
            PYCO_SCRIPT_ASSERT(info.evaluated && row.operand_count > 0 && row.result_count == 1, "an operation with operands and one result");
            uint32_t first = function->operands.data[row.first_operand]._value;
            ir::type_t operand = _row(state, first).type;
            ir::type_t result = function->values.data[row.first_result].type;
            // 21's formula functions and integer divisions (09 R17): a coded row each, by the function's code, a
            // division's kind beside it; `floor` to `sqrt` are rows of their own, found below by the table.
            bool formula = row.opcode >= ir::opcode_t::math_fract && row.opcode <= ir::opcode_t::math_pow;
            bool division = row.opcode >= ir::opcode_t::div_floor && row.opcode <= ir::opcode_t::mod_euclid;
            if (formula || division)
            {
                selection.shape = _shape_t::coded;
                selection.immediate_slot = _NONE;
                // The IR's math operations are core::math_function_t's, in its order, and its divisions
                // core::integer_division_t's; bytecode's types are core's kinds (opcodes.cpp), which the VM reads.
                static_assert(static_cast<uint32_t>(ir::opcode_t::math_smoothstep) - static_cast<uint32_t>(ir::opcode_t::math_floor) == static_cast<uint32_t>(core::math_function_t::smoothstep) &&
                                  static_cast<uint32_t>(ir::opcode_t::math_fract) - static_cast<uint32_t>(ir::opcode_t::math_floor) == static_cast<uint32_t>(core::math_function_t::fract) &&
                                  static_cast<uint32_t>(ir::opcode_t::math_mod) - static_cast<uint32_t>(ir::opcode_t::math_floor) == static_cast<uint32_t>(core::math_function_t::mod) &&
                                  static_cast<uint32_t>(ir::opcode_t::math_sin) - static_cast<uint32_t>(ir::opcode_t::math_floor) == static_cast<uint32_t>(core::math_function_t::sin) &&
                                  static_cast<uint32_t>(ir::opcode_t::math_pow) - static_cast<uint32_t>(ir::opcode_t::math_floor) == static_cast<uint32_t>(core::math_function_t::pow),
                              "the IR's math operations are core::math_function_t's, in order");
                static_assert(static_cast<uint32_t>(ir::opcode_t::mod_euclid) - static_cast<uint32_t>(ir::opcode_t::div_floor) == static_cast<uint32_t>(core::integer_division_t::mod_euclid) &&
                                  static_cast<uint32_t>(ir::opcode_t::mod_floor) - static_cast<uint32_t>(ir::opcode_t::div_floor) == static_cast<uint32_t>(core::integer_division_t::mod_floor),
                              "the IR's divisions are core::integer_division_t's, in order");
                static_assert(static_cast<uint32_t>(bytecode::type_t::int8) == static_cast<uint32_t>(core::scalar_kind_t::int8) && static_cast<uint32_t>(bytecode::type_t::uint64) == static_cast<uint32_t>(core::scalar_kind_t::uint64),
                              "a division's kind byte is a core kind");
                if (formula)
                {
                    selection.opcode = ir::same(operand, ir::TYPE_FLOAT32) ? bytecode::opcode_t::math_float32 : bytecode::opcode_t::math_float64;
                    selection.immediate = static_cast<uint32_t>(row.opcode) - static_cast<uint32_t>(ir::opcode_t::math_floor);
                }
                else
                {
                    selection.opcode = bytecode::opcode_t::integer_division;
                    selection.immediate = (static_cast<uint32_t>(row.opcode) - static_cast<uint32_t>(ir::opcode_t::div_floor)) | static_cast<uint32_t>(type_of(operand)) << 8;
                }
                return selection;
            }
            if (info.form == ir::form_t::conversion && conversion_is_free(row.opcode, operand, result))
            {
                selection.shape = _shape_t::free;
                return selection;
            }
            // `add` and `subtract` of an integer and a constant that a word holds by the type's extension, `add`'s
            // constant on either side (R2), and a remainder by one that is neither 0 nor -1 (plans/008-speed 04 U12).
            const bool remainder = row.opcode == ir::opcode_t::remainder;
            if ((row.opcode == ir::opcode_t::add || row.opcode == ir::opcode_t::subtract || remainder) && ir::is_integer(operand))
            {
                uint32_t second = function->operands.data[row.first_operand + 1]._value;
                uint32_t word = 0;
                uint32_t slot = _NONE;
                if (_value_is_constant(state, second) && _fits_word(operand, _row(state, second).bits, &word))
                {
                    slot = remainder && !bytecode::takes_immediate(bytecode::opcode_t::remainder_immediate_int32, word) ? _NONE : 1;
                }
                else if (row.opcode == ir::opcode_t::add && _value_is_constant(state, first) && _fits_word(operand, _row(state, first).bits, &word))
                {
                    slot = 0;
                }
                core::operation_t evaluation = remainder ? core::operation_t::remainder : row.opcode == ir::opcode_t::add ? core::operation_t::add : core::operation_t::subtract;
                if (slot != _NONE && _immediate_row(evaluation, operand, &selection.opcode))
                {
                    selection.shape = _shape_t::immediate;
                    selection.immediate_slot = slot;
                    // A narrow type's constant is held whole by 16 bits, beside the type (008/01 L1).
                    selection.immediate = bytecode::is_narrow(bytecode::opcode_info(selection.opcode).format) ? (word & 0xFFFF) | bytecode::narrow_word(type_of(operand)) : word;
                    return selection;
                }
            }
            bool refused = false;
            bool found = _lookup_row(state->lookup, row.opcode, operand, result, &selection.opcode, &selection.swapped, &refused);
            state->refused = state->refused || refused;
            PYCO_SCRIPT_ASSERT(found || refused, "every operation at every type it takes has its row (the table case)");
            return selection;
        }

        // ---- switch
        // --------------------------------------------------------------------------------------------------

        bool _switch_is_dense(const _function_state_t *state, uint32_t terminator, uint64_t *low, uint32_t *count)
        {
            const ir::function_t *function = state->function;
            const ir::instruction_t &row = function->instructions.data[terminator];
            uint32_t cases = row.operand_count - 1;
            if (cases == 0)
            {
                return false;
            }
            ir::type_t type = function->values.data[function->operands.data[row.first_operand]._value].type;
            bool is_signed = ir::is_signed(type);
            uint64_t lowest = 0;
            uint64_t highest = 0;
            for (uint32_t index = 0; index < cases; index++)
            {
                uint64_t bits = function->values.data[function->operands.data[row.first_operand + 1 + index]._value].bits;
                bool lower = index == 0 || (is_signed ? static_cast<int64_t>(bits) < static_cast<int64_t>(lowest) : bits < lowest);
                bool higher = index == 0 || (is_signed ? static_cast<int64_t>(bits) > static_cast<int64_t>(highest) : bits > highest);
                lowest = lower ? bits : lowest;
                highest = higher ? bits : highest;
            }
            // The span as a count, in 64 bits so a wide one stays wide; at most four entries a case.
            uint64_t span = highest - lowest + 1;
            if (span == 0 || span > 4ull * cases)
            {
                return false;
            }
            *low = lowest;
            *count = static_cast<uint32_t>(span);
            return true;
        }

        // ---- fused compare-and-branch (R4) --------------------------------------------------------------------------

        static core::operation_t _reversed(core::operation_t operation)
        {
            switch (operation)
            {
            case core::operation_t::less:
                return core::operation_t::greater;
            case core::operation_t::less_equal:
                return core::operation_t::greater_equal;
            case core::operation_t::greater:
                return core::operation_t::less;
            case core::operation_t::greater_equal:
                return core::operation_t::less_equal;
            default:
                return operation; // `==` and `!=` read alike both ways
            }
        }

        static core::operation_t _negated(core::operation_t operation)
        {
            switch (operation)
            {
            case core::operation_t::equal:
                return core::operation_t::not_equal;
            case core::operation_t::not_equal:
                return core::operation_t::equal;
            case core::operation_t::less:
                return core::operation_t::greater_equal;
            case core::operation_t::less_equal:
                return core::operation_t::greater;
            case core::operation_t::greater:
                return core::operation_t::less_equal;
            default:
                return core::operation_t::less; // `>=`
            }
        }

        _branch_form_t _branch_form(_function_state_t *state, uint32_t terminator, bool when_holds)
        {
            const ir::function_t *function = state->function;
            const ir::instruction_t &branch = function->instructions.data[terminator];
            uint32_t condition = function->operands.data[branch.first_operand]._value;
            const ir::value_row_t &condition_row = _row(state, condition);
            _branch_form_t form = {.opcode = when_holds ? bytecode::opcode_t::branch_true : bytecode::opcode_t::branch_false, .left = condition, .right = _NONE, .immediate = false, .bits = 0};
            if (condition_row.kind != ir::value_kind_t::result || !state->fused.data[condition_row.owner])
            {
                return form;
            }
            const ir::instruction_t &comparison = function->instructions.data[condition_row.owner];
            uint32_t left = function->operands.data[comparison.first_operand]._value;
            uint32_t right = function->operands.data[comparison.first_operand + 1]._value;
            ir::type_t type = _row(state, left).type;
            core::operation_t operation = ir::operation_info(comparison.opcode).evaluation;
            // A constant on the left goes to the right, where a `_short` form takes it.
            if (_value_is_constant(state, left) && !_value_is_constant(state, right))
            {
                uint32_t kept = left;
                left = right;
                right = kept;
                operation = _reversed(operation);
            }
            bool unless = false;
            if (!when_holds)
            {
                // An integer's or a bool's negation is a comparison of its own; a float's `<` and `<=` are not, for
                // NaN, so they take the `unless` forms (R4).
                if (ir::is_float(type) && operation != core::operation_t::equal && operation != core::operation_t::not_equal)
                {
                    unless = true;
                }
                else
                {
                    operation = _negated(operation);
                }
            }
            uint32_t bits = 0;
            if (!unless && !ir::is_float(type) && _value_is_constant(state, right) && _fits_short(type, _row(state, right).bits, &bits))
            {
                form.left = left;
                form.immediate = true;
                form.bits = bits;
                bool found = _branch_row(bytecode::format_t::branch_short, operation, type, &form.opcode);
                PYCO_SCRIPT_ASSERT(found, "every comparison has its short branch");
                PYCO_SCRIPT_UNUSED(found); // asserted
                return form;
            }
            // Registers: `>` and `>=` are `<` and `<=` swapped.
            if (operation == core::operation_t::greater || operation == core::operation_t::greater_equal)
            {
                uint32_t kept = left;
                left = right;
                right = kept;
                operation = operation == core::operation_t::greater ? core::operation_t::less : core::operation_t::less_equal;
            }
            form.left = left;
            form.right = right;
            bool found = _branch_row(unless ? bytecode::format_t::branch_registers_unless : bytecode::format_t::branch_registers, operation, type, &form.opcode);
            PYCO_SCRIPT_ASSERT(found, "every comparison has its register branch");
            PYCO_SCRIPT_UNUSED(found); // asserted
            return form;
        }
    } // namespace codegen
} // namespace pyco_script
