// codegen/expansion.cpp - R7's tests in existing rows (plans/005-data 04 R7, R16: 0 rows). Before a function is laid
// out, each `add_overflows`, `subtract_overflows`, `multiply_overflows` and `convert_fits` is rewritten into IR
// operations that bytecode's rows already compute, in a copy of the function, so every intermediate is an SSA value the
// allocator gives a register as it gives any other, and the test's own result is the last one's. The IR interpreter
// runs the tests themselves, their meaning core's, so the two oracles stay apart. Nothing recurses.
//
// The expansions, each exact for every value of its operands, T's width w:
// - an unsigned add overflows where the wrapped sum is below an operand, and a subtraction where `a < b`;
// - a signed add where `(a ^ r) & (b ^ r)` is negative, `r` the wrapped sum, and a subtraction where
//   `(a ^ b) & (a ^ r)` is, `r` the wrapped difference;
// - a multiply below 64 bits in 64, where the operands' product can't wrap, held to T's range; at 64 bits, the
//   magnitudes' product against the result's limit, 2^63 - 1 or 2^63 for a negative one, by `a > limit / max(b, 1)`,
//   which never divides by zero, `max(x, wrapping_negate(x))` a magnitude, the minimum's 2^63 included;
// - an integer's fit by its distance from T's minimum, as unsigned, no greater than T's span, in its own width, or for
//   a signed one into an unsigned T its bits as unsigned no greater than the smaller of the two maxima; a float's by
//   `x < 2^(w-1)` (or `2^w` unsigned), a power of two each float holds, and `x > MIN - 1` where the float holds that,
//   else `x >= MIN`, since no float lies between, so a NaN fits nowhere, as core's truncation says.

#include "generator.h"

namespace pyco_script
{
    namespace codegen
    {
        // The rewrite's state: the copy being built, and its next instruction's place.
        struct _expansion_t
        {
            const ir::function_t *from;
            ir::function_t *into;
            uint32_t block;
            uint32_t inlined; // the inlined call that the row it replaces is of (008/03 T3)
            bool refused;
        };

        // A test, or 21's `radians` or `degrees` (plans/005-data 09 R17), each rewritten here.
        static bool _is_test(ir::opcode_t opcode)
        {
            ir::form_t form = ir::operation_info(opcode).form;
            return form == ir::form_t::overflow || form == ir::form_t::fits || opcode == ir::opcode_t::math_radians || opcode == ir::opcode_t::math_degrees;
        }

        static ir::value_t _value(_expansion_t *expansion, const ir::value_row_t &row)
        {
            uint32_t value = expansion->into->values.count;
            if (!core::push(&expansion->into->values, row))
            {
                expansion->refused = true;
                return {0};
            }
            return {value};
        }

        static ir::value_t _constant(_expansion_t *expansion, ir::type_t type, uint64_t bits)
        {
            return _value(expansion, {.kind = ir::value_kind_t::constant, .type = type, .owner = 0, .index = 0, .bits = bits});
        }

        // An instruction of `opcode` at the copy's end, of `count` operands and one result of `type`: a new value, or
        // `result` when it is given, the test's own.
        static ir::value_t _emit(_expansion_t *expansion, ir::opcode_t opcode, const ir::value_t *operands, uint32_t count, ir::type_t type, source::range_t range, ir::value_t result = {0}, uint32_t immediate = 0)
        {
            ir::function_t *into = expansion->into;
            uint32_t instruction = into->instructions.count;
            ir::instruction_t row = {.opcode = opcode,
                                     .block = expansion->block,
                                     .first_operand = into->operands.count,
                                     .operand_count = count,
                                     .first_result = 0,
                                     .result_count = 1,
                                     .first_edge = 0,
                                     .edge_count = 0,
                                     .immediate = immediate,
                                     .range = range,
                                     .first_access = 0,
                                     .access_count = 0,
                                     .inlined = expansion->inlined};
            for (uint32_t index = 0; index < count && !expansion->refused; index++)
            {
                expansion->refused = !core::push(&into->operands, operands[index]);
            }
            if (result._value == 0)
            {
                result = _value(expansion, {.kind = ir::value_kind_t::result, .type = type, .owner = instruction, .index = 0, .bits = 0});
            }
            else
            {
                into->values.data[result._value].owner = instruction;
            }
            row.first_result = result._value;
            if (expansion->refused || !core::push(&into->instructions, row))
            {
                expansion->refused = true;
                return {0};
            }
            return result;
        }

        static ir::value_t _unary(_expansion_t *expansion, ir::opcode_t opcode, ir::value_t operand, ir::type_t type, source::range_t range, ir::value_t result = {0})
        {
            return _emit(expansion, opcode, &operand, 1, type, range, result);
        }

        static ir::value_t _binary(_expansion_t *expansion, ir::opcode_t opcode, ir::value_t left, ir::value_t right, ir::type_t type, source::range_t range, ir::value_t result = {0})
        {
            const ir::value_t operands[2] = {left, right};
            return _emit(expansion, opcode, operands, 2, type, range, result);
        }

        static ir::type_t _unsigned_of(ir::type_t type)
        {
            return ir::is_signed(type) ? ir::type_t{type._value + (ir::TYPE_UINT8._value - ir::TYPE_INT8._value)} : type;
        }

        static ir::type_t _wide(ir::type_t type)
        {
            return ir::is_signed(type) ? ir::TYPE_INT64 : ir::TYPE_UINT64;
        }

        static uint64_t _mask(ir::type_t type)
        {
            uint32_t width = ir::bit_width(type);
            return width == 64 ? UINT64_MAX : (uint64_t{1} << width) - 1;
        }

        // An integer type's maximum and minimum, as the type's canonical bits: a signed one's sign-extended, so a
        // narrower type's are a wider one's of its signedness too.
        static uint64_t _maximum(ir::type_t type)
        {
            return ir::is_signed(type) ? _mask(type) >> 1 : _mask(type);
        }

        static uint64_t _minimum(ir::type_t type)
        {
            return ir::is_signed(type) ? static_cast<uint64_t>(-static_cast<int64_t>(_maximum(type)) - 1) : 0;
        }

        // `value`, of the integer `type`, in `low ..= high` (bits of its type), as one bool: its distance from `low`,
        // as unsigned of its width, no greater than the span.
        static ir::value_t _within(_expansion_t *expansion, ir::value_t value, ir::type_t type, uint64_t low, uint64_t high, source::range_t range, ir::value_t result)
        {
            ir::type_t unsigned_type = _unsigned_of(type);
            ir::value_t distance = _binary(expansion, ir::opcode_t::wrapping_subtract, value, _constant(expansion, type, low), type, range);
            if (!ir::same(unsigned_type, type))
            {
                distance = _unary(expansion, ir::opcode_t::wrapping_convert, distance, unsigned_type, range);
            }
            return _binary(expansion, ir::opcode_t::less_equal, distance, _constant(expansion, unsigned_type, (high - low) & _mask(type)), ir::TYPE_BOOL, range, result);
        }

        // A 64-bit integer's magnitude, as uint64: `max(x, wrapping_negate(x))`, the minimum's 2^63.
        static ir::value_t _magnitude(_expansion_t *expansion, ir::value_t value, source::range_t range)
        {
            ir::value_t negated = _unary(expansion, ir::opcode_t::wrapping_negate, value, ir::TYPE_INT64, range);
            ir::value_t larger = _binary(expansion, ir::opcode_t::maximum, value, negated, ir::TYPE_INT64, range);
            return _unary(expansion, ir::opcode_t::wrapping_convert, larger, ir::TYPE_UINT64, range);
        }

        static void _overflow(_expansion_t *expansion, const ir::instruction_t &row)
        {
            const ir::value_t *operands = expansion->from->operands.data + row.first_operand;
            ir::value_t a = operands[0];
            ir::value_t b = operands[1];
            ir::type_t type = expansion->from->values.data[a._value].type;
            ir::value_t result = {row.first_result};
            source::range_t range = row.range;
            bool signed_type = ir::is_signed(type);
            ir::value_t zero = _constant(expansion, type, 0);
            switch (row.opcode)
            {
            case ir::opcode_t::add_overflows:
            {
                ir::value_t sum = _binary(expansion, ir::opcode_t::wrapping_add, a, b, type, range);
                if (!signed_type)
                {
                    _binary(expansion, ir::opcode_t::less, sum, a, ir::TYPE_BOOL, range, result);
                    return;
                }
                ir::value_t first = _binary(expansion, ir::opcode_t::bit_xor, a, sum, type, range);
                ir::value_t second = _binary(expansion, ir::opcode_t::bit_xor, b, sum, type, range);
                _binary(expansion, ir::opcode_t::less, _binary(expansion, ir::opcode_t::bit_and, first, second, type, range), zero, ir::TYPE_BOOL, range, result);
                return;
            }
            case ir::opcode_t::subtract_overflows:
            {
                if (!signed_type)
                {
                    _binary(expansion, ir::opcode_t::less, a, b, ir::TYPE_BOOL, range, result);
                    return;
                }
                ir::value_t difference = _binary(expansion, ir::opcode_t::wrapping_subtract, a, b, type, range);
                ir::value_t first = _binary(expansion, ir::opcode_t::bit_xor, a, b, type, range);
                ir::value_t second = _binary(expansion, ir::opcode_t::bit_xor, a, difference, type, range);
                _binary(expansion, ir::opcode_t::less, _binary(expansion, ir::opcode_t::bit_and, first, second, type, range), zero, ir::TYPE_BOOL, range, result);
                return;
            }
            default:
                break;
            }
            if (ir::bit_width(type) < 64)
            {
                // In 64 bits, where the product of two operands of 32 bits or fewer can't wrap, then T's range.
                ir::type_t wide = _wide(type);
                ir::value_t product = _binary(expansion, ir::opcode_t::wrapping_multiply, _unary(expansion, ir::opcode_t::convert, a, wide, range), _unary(expansion, ir::opcode_t::convert, b, wide, range), wide, range);
                ir::value_t fits = _within(expansion, product, wide, _minimum(type), _maximum(type), range, {0});
                _unary(expansion, ir::opcode_t::logic_not, fits, ir::TYPE_BOOL, range, result);
                return;
            }
            // At 64 bits: the magnitudes' product past the result's limit, `a > limit / max(b, 1)`.
            ir::value_t one = _constant(expansion, ir::TYPE_UINT64, 1);
            ir::value_t left = signed_type ? _magnitude(expansion, a, range) : a;
            ir::value_t right = signed_type ? _magnitude(expansion, b, range) : b;
            ir::value_t limit = _constant(expansion, ir::TYPE_UINT64, UINT64_MAX);
            if (signed_type)
            {
                ir::value_t negative = _binary(expansion, ir::opcode_t::less, _binary(expansion, ir::opcode_t::bit_xor, a, b, type, range), zero, ir::TYPE_BOOL, range);
                limit = _binary(expansion, ir::opcode_t::wrapping_add, _constant(expansion, ir::TYPE_UINT64, uint64_t{INT64_MAX}), _unary(expansion, ir::opcode_t::convert, negative, ir::TYPE_UINT64, range), ir::TYPE_UINT64, range);
            }
            ir::value_t quotient = _binary(expansion, ir::opcode_t::divide, limit, _binary(expansion, ir::opcode_t::maximum, right, one, ir::TYPE_UINT64, range), ir::TYPE_UINT64, range);
            _binary(expansion, ir::opcode_t::greater, left, quotient, ir::TYPE_BOOL, range, result);
        }

        // Whether an `n`-bit integer's bits 2^(n-1) + 1 are a float's exactly: its significand holds n bits.
        static bool _holds_below_minimum(ir::type_t from, uint32_t width)
        {
            return width <= (ir::same(from, ir::TYPE_FLOAT32) ? 24u : 53u);
        }

        static uint64_t _float_bits(ir::type_t type, double value)
        {
            return ir::same(type, ir::TYPE_FLOAT32) ? core::bits_of(static_cast<float>(value)) : core::bits_of(value);
        }

        static void _fits(_expansion_t *expansion, const ir::instruction_t &row)
        {
            ir::value_t value = expansion->from->operands.data[row.first_operand];
            ir::type_t from = expansion->from->values.data[value._value].type;
            ir::type_t to = {row.immediate};
            ir::value_t result = {row.first_result};
            source::range_t range = row.range;
            uint32_t width = ir::bit_width(to);
            if (ir::is_integer(from))
            {
                if (!ir::is_signed(from))
                {
                    // An unsigned value fits where it is no more than T's maximum, which its type holds, since T
                    // can't hold it all.
                    _binary(expansion, ir::opcode_t::less_equal, value, _constant(expansion, from, _maximum(to)), ir::TYPE_BOOL, range, result);
                    return;
                }
                if (ir::is_signed(to))
                {
                    _within(expansion, value, from, _minimum(to), _maximum(to), range, result);
                    return;
                }
                uint64_t bound = _maximum(to) < _maximum(from) ? _maximum(to) : _maximum(from);
                ir::type_t unsigned_type = _unsigned_of(from);
                _binary(expansion, ir::opcode_t::less_equal, _unary(expansion, ir::opcode_t::wrapping_convert, value, unsigned_type, range), _constant(expansion, unsigned_type, bound), ir::TYPE_BOOL, range, result);
                return;
            }
            // A float: below T's maximum plus one, a power of two, and above its minimum less one, or at its minimum
            // where the float can't hold that; both, as one bool by their bits' `and`.
            bool signed_to = ir::is_signed(to);
            double high = signed_to ? static_cast<double>(uint64_t{1} << (width - 1)) : (width == 64 ? 18446744073709551616.0 : static_cast<double>(uint64_t{1} << width));
            ir::value_t below = _binary(expansion, ir::opcode_t::less, value, _constant(expansion, from, _float_bits(from, high)), ir::TYPE_BOOL, range);
            ir::value_t above = {0};
            if (!signed_to)
            {
                above = _binary(expansion, ir::opcode_t::greater, value, _constant(expansion, from, _float_bits(from, -1.0)), ir::TYPE_BOOL, range);
            }
            else if (_holds_below_minimum(from, width))
            {
                above = _binary(expansion, ir::opcode_t::greater, value, _constant(expansion, from, _float_bits(from, -high - 1.0)), ir::TYPE_BOOL, range);
            }
            else
            {
                above = _binary(expansion, ir::opcode_t::greater_equal, value, _constant(expansion, from, _float_bits(from, -high)), ir::TYPE_BOOL, range);
            }
            ir::value_t both = _binary(expansion, ir::opcode_t::bit_and, _unary(expansion, ir::opcode_t::convert, below, ir::TYPE_UINT8, range), _unary(expansion, ir::opcode_t::convert, above, ir::TYPE_UINT8, range), ir::TYPE_UINT8, range);
            _binary(expansion, ir::opcode_t::not_equal, both, _constant(expansion, ir::TYPE_UINT8, 0), ir::TYPE_BOOL, range, result);
        }

        // `radians` and `degrees` (21, 09 R17): one `float_multiply` of x by core's constant, the exact pi/180 or
        // 180/pi rounded once to x's type, read from core/math.h's own bits so the constant has one source.
        static void _scaled(_expansion_t *expansion, const ir::instruction_t &row)
        {
            ir::value_t operand = expansion->from->operands.data[row.first_operand];
            ir::type_t type = expansion->from->values.data[row.first_result].type;
            bool radians = row.opcode == ir::opcode_t::math_radians;
            uint64_t bits = ir::same(type, ir::TYPE_FLOAT32) ? (radians ? core::RADIANS_PER_DEGREE_FLOAT32 : core::DEGREES_PER_RADIAN_FLOAT32)
                                                             : (radians ? core::RADIANS_PER_DEGREE_FLOAT64 : core::DEGREES_PER_RADIAN_FLOAT64);
            _binary(expansion, ir::opcode_t::float_multiply, operand, _constant(expansion, type, bits), type, row.range, ir::value_t{row.first_result});
        }

        bool _has_tests(const ir::function_t *function)
        {
            for (uint32_t index = 0; index < function->instructions.count; index++)
            {
                if (_is_test(function->instructions.data[index].opcode))
                {
                    return true;
                }
            }
            return false;
        }

        bool _expand_tests(const allocator_t *allocator, const ir::function_t *function, ir::function_t *expanded)
        {
            *expanded = *function;
            ir::_empty_body(expanded, allocator, 0);
            _expansion_t expansion = {.from = function, .into = expanded, .block = 0, .inlined = 0, .refused = false};
            bool kept = core::resize(&expanded->values, function->values.count) && core::resize(&expanded->operands, function->operands.count) && core::resize(&expanded->edges, function->edges.count) &&
                        core::resize(&expanded->arguments, function->arguments.count) && core::resize(&expanded->regions, function->regions.count) && core::resize(&expanded->slots, function->slots.count) &&
                        core::resize(&expanded->accesses, function->accesses.count) && core::resize(&expanded->path, function->path.count) && core::resize(&expanded->inlined, function->inlined.count) && core::resize(&expanded->blocks, function->blocks.count);
            if (!kept)
            {
                ir::_destroy_body(expanded);
                return false;
            }
            // The arrays the rewrite keeps as they are, then each block's instructions again, a test's in its place.
            memcpy(expanded->values.data, function->values.data, sizeof(ir::value_row_t) * function->values.count);
            memcpy(expanded->operands.data, function->operands.data, sizeof(ir::value_t) * function->operands.count);
            memcpy(expanded->edges.data, function->edges.data, sizeof(ir::edge_t) * function->edges.count);
            memcpy(expanded->arguments.data, function->arguments.data, sizeof(ir::value_t) * function->arguments.count);
            memcpy(expanded->regions.data, function->regions.data, sizeof(ir::region_t) * function->regions.count);
            memcpy(expanded->slots.data, function->slots.data, sizeof(ir::slot_t) * function->slots.count);
            memcpy(expanded->accesses.data, function->accesses.data, sizeof(ir::access_t) * function->accesses.count);
            memcpy(expanded->path.data, function->path.data, sizeof(uint32_t) * function->path.count);
            memcpy(expanded->inlined.data, function->inlined.data, sizeof(ir::inlined_t) * function->inlined.count);
            for (uint32_t block = 0; block < function->blocks.count && !expansion.refused; block++)
            {
                const ir::block_t &from = function->blocks.data[block];
                ir::block_t &into = expanded->blocks.data[block];
                into = from;
                into.first_instruction = expanded->instructions.count;
                expansion.block = block;
                for (uint32_t index = from.first_instruction; index < from.first_instruction + from.instruction_count && !expansion.refused; index++)
                {
                    const ir::instruction_t &row = function->instructions.data[index];
                    if (_is_test(row.opcode))
                    {
                        expansion.inlined = row.inlined;
                        if (row.opcode == ir::opcode_t::math_radians || row.opcode == ir::opcode_t::math_degrees)
                        {
                            _scaled(&expansion, row);
                        }
                        else if (ir::operation_info(row.opcode).form == ir::form_t::overflow)
                        {
                            _overflow(&expansion, row);
                        }
                        else
                        {
                            _fits(&expansion, row);
                        }
                        continue;
                    }
                    uint32_t moved = expanded->instructions.count;
                    ir::instruction_t copy = row;
                    copy.block = block;
                    expansion.refused = !core::push(&expanded->instructions, copy);
                    for (uint32_t result = 0; result < row.result_count && !expansion.refused; result++)
                    {
                        expanded->values.data[row.first_result + result].owner = moved;
                    }
                }
                into.instruction_count = expanded->instructions.count - into.first_instruction;
            }
            if (expansion.refused)
            {
                ir::_destroy_body(expanded);
                return false;
            }
            return true;
        }
    } // namespace codegen
} // namespace pyco_script
