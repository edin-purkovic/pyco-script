// bytecode/charges.cpp - CHARGES (charges.h): every figure of what a constant's work is charged. charge_measure.py
// (tools/verification) records them, each from the kinds of tools/constant_kinds.inc that measure it.
#include "charges.h"

namespace pyco_script
{
    namespace bytecode
    {
        // Each row's fixed charge that its opcode alone decides.
        static constexpr uint32_t _fixed_row(opcode_t opcode)
        {
            switch (opcode)
            {
            case opcode_t::multiply_int8:
            case opcode_t::multiply_int16:
            case opcode_t::multiply_int32:
            case opcode_t::multiply_uint8:
            case opcode_t::multiply_uint16:
            case opcode_t::multiply_uint32:
            case opcode_t::multiply_uint64:
            case opcode_t::divide_int8:
            case opcode_t::divide_int16:
            case opcode_t::divide_int32:
            case opcode_t::divide_int64:
            case opcode_t::divide_uint64:
            case opcode_t::remainder_uint64:
            case opcode_t::absolute_int8:
            case opcode_t::absolute_int16:
            case opcode_t::absolute_int32:
            case opcode_t::absolute_int64:
            case opcode_t::saturating_add_int64:
            case opcode_t::saturating_add_uint8:
            case opcode_t::saturating_add_uint16:
            case opcode_t::saturating_add_uint32:
            case opcode_t::saturating_add_uint64:
            case opcode_t::saturating_subtract_uint32:
            case opcode_t::saturating_subtract_uint64:
            case opcode_t::saturating_multiply_int8:
            case opcode_t::saturating_multiply_int16:
            case opcode_t::saturating_multiply_int64:
            case opcode_t::saturating_multiply_uint16:
            case opcode_t::saturating_multiply_uint32:
            case opcode_t::saturating_negate_int8:
            case opcode_t::saturating_negate_uint8:
            case opcode_t::saturating_negate_uint16:
            case opcode_t::saturating_negate_uint64:
            case opcode_t::bit_and:
            case opcode_t::bit_or:
            case opcode_t::bit_xor:
            case opcode_t::shift_left_int8:
            case opcode_t::shift_left_int16:
            case opcode_t::shift_left_int32:
            case opcode_t::shift_left_uint8:
            case opcode_t::shift_left_uint16:
            case opcode_t::shift_right_int8:
            case opcode_t::shift_right_int16:
            case opcode_t::shift_right_int32:
            case opcode_t::shift_right_uint8:
            case opcode_t::shift_right_uint16:
            case opcode_t::shift_right_uint64:
            case opcode_t::divide_float64:
            case opcode_t::absolute_float64:
            case opcode_t::minimum_unsigned:
            case opcode_t::maximum_signed:
            case opcode_t::maximum_unsigned:
            case opcode_t::clamp_signed:
            case opcode_t::equal_float32:
            case opcode_t::not_equal_float32:
            case opcode_t::less_equal_float32:
            case opcode_t::equal_float64:
            case opcode_t::not_equal_float64:
            case opcode_t::less_equal_float64:
            case opcode_t::convert_checked_signed_to_int8:
            case opcode_t::convert_checked_signed_to_int16:
            case opcode_t::convert_checked_signed_to_int32:
            case opcode_t::convert_checked_signed_to_uint8:
            case opcode_t::convert_checked_signed_to_uint16:
            case opcode_t::convert_checked_signed_to_uint32:
            case opcode_t::convert_checked_signed_to_uint64:
            case opcode_t::convert_checked_unsigned_to_int64:
            case opcode_t::convert_checked_unsigned_to_uint8:
            case opcode_t::convert_checked_unsigned_to_uint16:
            case opcode_t::convert_checked_unsigned_to_uint32:
            case opcode_t::convert_checked_float32_to_uint64:
            case opcode_t::saturating_signed_to_int8:
            case opcode_t::saturating_signed_to_int16:
            case opcode_t::saturating_signed_to_int32:
            case opcode_t::saturating_signed_to_uint8:
            case opcode_t::saturating_signed_to_uint16:
            case opcode_t::saturating_signed_to_uint32:
            case opcode_t::saturating_unsigned_to_uint8:
            case opcode_t::saturating_unsigned_to_uint16:
            case opcode_t::saturating_unsigned_to_uint32:
            case opcode_t::saturating_float32_to_int8:
            case opcode_t::saturating_float32_to_int64:
            case opcode_t::wrap_to_int8:
            case opcode_t::wrap_to_int16:
            case opcode_t::wrap_to_int32:
            case opcode_t::wrap_to_uint8:
            case opcode_t::wrap_to_uint16:
            case opcode_t::wrap_to_uint32:
            case opcode_t::bit_cast_float32_to_uint32:
            case opcode_t::string_byte:
            case opcode_t::fixed_contains:
            case opcode_t::vector_add:
            case opcode_t::floor_float32:
            case opcode_t::ceil_float32:
            case opcode_t::trunc_float32:
            case opcode_t::round_float32:
                return 2;
            case opcode_t::divide_uint16:
            case opcode_t::divide_uint32:
            case opcode_t::saturating_add_int8:
            case opcode_t::saturating_add_int16:
            case opcode_t::saturating_add_int32:
            case opcode_t::saturating_subtract_int8:
            case opcode_t::saturating_subtract_int16:
            case opcode_t::saturating_subtract_int32:
            case opcode_t::rotate_left_int16:
            case opcode_t::rotate_left_uint16:
            case opcode_t::rotate_right_int8:
            case opcode_t::rotate_right_uint8:
            case opcode_t::add_float32:
            case opcode_t::subtract_float32:
            case opcode_t::multiply_float32:
            case opcode_t::minimum_float32:
            case opcode_t::maximum_float32:
            case opcode_t::less_float64:
            case opcode_t::convert_float32_to_float64:
            case opcode_t::convert_float64_to_float32:
            case opcode_t::convert_checked_float32_to_int64:
            case opcode_t::convert_checked_float64_to_int16:
            case opcode_t::convert_checked_float64_to_int64:
            case opcode_t::convert_checked_float64_to_uint8:
            case opcode_t::convert_checked_float64_to_uint16:
            case opcode_t::convert_checked_float64_to_uint32:
            case opcode_t::convert_checked_float64_to_uint64:
            case opcode_t::saturating_float64_to_int16:
            case opcode_t::fixed_store_record:
            case opcode_t::map_length:
            case opcode_t::vector_minimum:
            case opcode_t::ivector_multiply:
            case opcode_t::ivector_scalar_divide:
            case opcode_t::ivector_negate:
            case opcode_t::sqrt_float64:
            case opcode_t::function_make_captures:
            case opcode_t::member_call_mutable:
                return 3;
            case opcode_t::divide_uint8:
            case opcode_t::remainder_int32:
            case opcode_t::remainder_int64:
            case opcode_t::remainder_uint8:
            case opcode_t::remainder_uint16:
            case opcode_t::remainder_uint32:
            case opcode_t::divide_float32:
            case opcode_t::convert_signed_to_float32:
            case opcode_t::convert_checked_float64_to_int8:
            case opcode_t::convert_checked_float64_to_int32:
            case opcode_t::saturating_float64_to_int8:
            case opcode_t::saturating_float64_to_int32:
            case opcode_t::saturating_float64_to_int64:
            case opcode_t::saturating_float64_to_uint8:
            case opcode_t::saturating_float64_to_uint16:
            case opcode_t::saturating_float64_to_uint32:
            case opcode_t::saturating_float64_to_uint64:
            case opcode_t::bit_cast_float32_to_int32:
            case opcode_t::bit_cast_int32_to_float32:
            case opcode_t::load_frame:
            case opcode_t::store_frame:
            case opcode_t::load_through:
            case opcode_t::store_through:
            case opcode_t::release:
            case opcode_t::copy:
            case opcode_t::zero:
            case opcode_t::string_compare:
            case opcode_t::array_load_record:
            case opcode_t::fixed_store:
            case opcode_t::array_element:
            case opcode_t::fixed_element:
            case opcode_t::vector_maximum:
            case opcode_t::ivector_subtract:
            case opcode_t::ivector_scale:
            case opcode_t::ivector_divide_scalar:
            case opcode_t::ivector_absolute:
            case opcode_t::sqrt_float32:
                return 4;
            case opcode_t::remainder_int8:
            case opcode_t::remainder_int16:
            case opcode_t::minimum_float64:
            case opcode_t::maximum_float64:
            case opcode_t::clamp_float32:
            case opcode_t::branch_equal:
            case opcode_t::branch_not_equal:
            case opcode_t::branch_less_signed:
            case opcode_t::branch_less_equal_signed:
            case opcode_t::branch_less_equal_unsigned:
            case opcode_t::branch_equal_signed_short:
            case opcode_t::branch_not_equal_signed_short:
            case opcode_t::branch_equal_unsigned_short:
            case opcode_t::branch_not_equal_unsigned_short:
            case opcode_t::branch_less_signed_short:
            case opcode_t::branch_less_equal_signed_short:
            case opcode_t::branch_greater_signed_short:
            case opcode_t::branch_greater_equal_signed_short:
            case opcode_t::branch_less_unsigned_short:
            case opcode_t::branch_less_equal_unsigned_short:
            case opcode_t::branch_greater_unsigned_short:
            case opcode_t::branch_greater_equal_unsigned_short:
            case opcode_t::branch_true:
            case opcode_t::branch_false:
            case opcode_t::convert_bool_to_float32:
            case opcode_t::copy_constant:
            case opcode_t::equal_records:
            case opcode_t::not_equal_records:
            case opcode_t::array_load:
            case opcode_t::fixed_load:
            case opcode_t::fixed_load_record:
            case opcode_t::fixed_index_of:
            case opcode_t::fixed_reversed:
            case opcode_t::fixed_swap:
            case opcode_t::map_value_at_record:
            case opcode_t::span_make:
            case opcode_t::span_element:
            case opcode_t::span_element_mutable:
            case opcode_t::ivector_divide:
            case opcode_t::ivector_remainder_scalar:
            case opcode_t::ivector_scalar_remainder:
                return 5;
            case opcode_t::branch_less_unsigned:
            case opcode_t::branch_equal_float64:
            case opcode_t::branch_not_equal_float64:
            case opcode_t::branch_unless_less_float64:
            case opcode_t::branch_unless_less_equal_float64:
            case opcode_t::bit_cast_float64_to_int64:
            case opcode_t::bit_cast_float64_to_uint64:
            case opcode_t::ivector_add:
            case opcode_t::ivector_remainder:
            case opcode_t::ivector_minimum:
            case opcode_t::swizzle_read:
            case opcode_t::swizzle_write:
            case opcode_t::quaternion_multiply:
            case opcode_t::quaternion_rotate:
            case opcode_t::matrix_vector:
            case opcode_t::matrix_multiply:
                return 6;
            case opcode_t::clamp_float64:
            case opcode_t::branch_equal_float32:
            case opcode_t::branch_not_equal_float32:
            case opcode_t::branch_less_float32:
            case opcode_t::branch_less_equal_float32:
            case opcode_t::branch_unless_less_float32:
            case opcode_t::branch_unless_less_equal_float32:
            case opcode_t::branch_less_float64:
            case opcode_t::branch_less_equal_float64:
            case opcode_t::convert_unsigned_to_float32:
            case opcode_t::array_store_record:
            case opcode_t::array_push_record:
            case opcode_t::map_key_at_record:
            case opcode_t::ivector_maximum:
            case opcode_t::matrix_resize:
            case opcode_t::call_function:
                return 7;
            case opcode_t::fixed_element_mutable:
            case opcode_t::vector_clamp:
            case opcode_t::integer_division:
                return 8;
            case opcode_t::array_store:
            case opcode_t::array_pop_record:
            case opcode_t::array_insert_record:
            case opcode_t::vector_to_ivector:
            case opcode_t::ivector_to_vector:
            case opcode_t::call:
            case opcode_t::member_call:
                return 9;
            case opcode_t::span_slice:
            case opcode_t::vector_divide:
            case opcode_t::vector_equal:
            case opcode_t::vector_length:
            case opcode_t::jump_table:
                return 10;
            case opcode_t::array_insert:
            case opcode_t::ivector_clamp:
                return 11;
            case opcode_t::make_case:
            case opcode_t::unpack_case:
                return 12;
            case opcode_t::array_element_mutable:
                return 13;
            case opcode_t::remainder_float32:
            case opcode_t::span_make_mutable:
                return 14;
            case opcode_t::array_push:
            case opcode_t::array_pop:
            case opcode_t::vector_dot:
                return 16;
            case opcode_t::map_value_element_mutable:
            case opcode_t::vector_cross:
                return 18;
            case opcode_t::vector_normalize:
                return 19;
            case opcode_t::map_own:
            case opcode_t::map_value_store:
                return 20;
            case opcode_t::vector_distance:
                return 21;
            case opcode_t::map_contains:
                return 28;
            case opcode_t::map_find:
                return 30;
            case opcode_t::map_lookup:
                return 37;
            case opcode_t::map_insert:
                return 51;
            case opcode_t::map_remove:
                return 54;
            case opcode_t::remainder_float64:
                return 2229;
            default:
                return 0;
            }
        }

        static constexpr charges_t _charges()
        {
            charges_t charges = {
                .rows = {},
                .math_float32 = {
                    0,     // floor
                    0,     // ceil
                    0,     // trunc
                    0,     // round
                    0,     // sqrt
                    8,     // fract
                    8,     // sign
                    0,     // radians
                    0,     // degrees
                    11,    // mod
                    11,    // step
                    13,    // mix
                    14,    // smoothstep
                    20,    // sin
                    33,    // cos
                    35,    // tan
                    38,    // asin
                    34,    // acos
                    28,    // atan
                    23,    // exp
                    24,    // exp2
                    28,    // log
                    29,    // log2
                    28,    // log10
                    32,    // atan2
                    49,    // pow
                },
                .math_float64 = {
                    0,     // floor
                    0,     // ceil
                    0,     // trunc
                    0,     // round
                    0,     // sqrt
                    8,     // fract
                    8,     // sign
                    0,     // radians
                    0,     // degrees
                    11,    // mod
                    11,    // step
                    13,    // mix
                    14,    // smoothstep
                    27,    // sin
                    51,    // cos
                    53,    // tan
                    58,    // asin
                    60,    // acos
                    37,    // atan
                    24,    // exp
                    30,    // exp2
                    28,    // log
                    33,    // log2
                    32,    // log10
                    46,    // atan2
                    55,    // pow
                },
                .vector_math = {
                    38,    // floor
                    36,    // ceil
                    38,    // trunc
                    37,    // round
                    36,    // sqrt
                    36,    // fract
                    36,    // sign
                    36,    // radians
                    35,    // degrees
                    67,    // mod
                    62,    // step
                    78,    // mix
                    83,    // smoothstep
                    68,    // sin
                    70,    // cos
                    71,    // tan
                    58,    // asin
                    56,    // acos
                    55,    // atan
                    65,    // exp
                    55,    // exp2
                    67,    // log
                    54,    // log2
                    54,    // log10
                    79,    // atan2
                    92,    // pow
                },
                .matrix = {
                    10,    // transpose3
                    7,     // transpose4
                    6,     // determinant3
                    6,     // determinant4
                    11,    // inverse3
                    22,    // inverse4
                    10,    // inverse_quaternion
                    7,     // translation
                    7,     // scaling
                    12,    // rotation3
                    8,     // rotation4
                    49,    // quat_axis_angle
                    9,     // conjugate
                    83,    // slerp
                },
                .strings = {
                    0,     // text
                    7,     // contains
                    9,     // starts_with
                    10,    // ends_with
                    11,    // find
                    0,     // trim
                    0,     // to_upper
                    0,     // to_lower
                    0,     // repeat
                    0,     // join
                    0,     // pad_left
                    0,     // pad_right
                    0,     // from_bytes
                    0,     // to_bytes
                    13,    // parse_int
                    25,    // parse_float
                },
                .array = {
                    9,     // last
                    22,    // remove
                    17,    // remove_record
                    0,     // clear
                    5,     // contains
                    10,    // index_of
                    0,     // sort
                    0,     // reversed
                    12,    // swap
                    0,     // sort_by
                },
                .byte = 46,
                .room_byte = 3,
                .searched_byte = 700,
                .written_byte = 4136,
                .element = 4797,
                .entry = 6933,
                .probe = 1396,
                .dead_entry = 581,
                .frame_word = 1233,
                .moved_element = 2590,
                .block_made = 66359,
                .swapped_byte = 20,
                .scanned_byte = 1371,
                .exact_place = 8834,
                .pair = 3793,
                .visit = 5187,
                .key_visit = 7784,
                .counted_visit = 9603,
                .far_page = 0,
                .host_called = 51200,
                .host_entered = 204800,
            };
            for (uint32_t row = 0; row < PYCO_SCRIPT_COUNT_OF(charges.rows); row++)
            {
                charges.rows[row] = _fixed_row(static_cast<opcode_t>(row));
            }
            return charges;
        }

        constexpr charges_t CHARGES = _charges();

        bool ends_by_work(opcode_t opcode)
        {
            switch (opcode)
            {
            case opcode_t::copy:
            case opcode_t::copy_constant:
            case opcode_t::move_record:
            case opcode_t::zero:
            case opcode_t::release:
            case opcode_t::make_case:
            case opcode_t::unpack_case:
            case opcode_t::string_compare:
            case opcode_t::fixed_fill:
            case opcode_t::fixed_fill_record:
            case opcode_t::fixed_reversed:
            case opcode_t::map_lookup:
            case opcode_t::map_next:
            case opcode_t::map_contains:
            case opcode_t::map_clear:
            case opcode_t::map_find:
            case opcode_t::span_make:
            case opcode_t::return_values:
                return true;
            default:
                return false;
            }
        }

        bool ends_by_work_at(const uint32_t *code)
        {
            instruction_t row = {};
            uint32_t words = 0;
            return decode(code, 2, 0, &row, &words) && ends_by_work(row.opcode);
        }

        const uint32_t *fixed_charge(opcode_t opcode, const uint32_t *code)
        {
            uint32_t at = 0;
            const uint32_t *table = nullptr;
            uint32_t count = 0;
            switch (opcode)
            {
            case opcode_t::extended:
                return nullptr;
            case opcode_t::math_float32:
            case opcode_t::math_float64:
                at = (code[1] >> 16) & 0xFF;
                table = opcode == opcode_t::math_float32 ? CHARGES.math_float32 : CHARGES.math_float64;
                count = core::MATH_FUNCTION_COUNT;
                break;
            case opcode_t::vector_math:
                at = code[1] >> 24;
                table = CHARGES.vector_math;
                count = core::MATH_FUNCTION_COUNT;
                break;
            case opcode_t::matrix_math:
            case opcode_t::matrix_determinant:
                at = code[1] >> 24;
                table = CHARGES.matrix;
                count = core::MATRIX_FUNCTION_COUNT;
                break;
            case opcode_t::string_call:
                at = code[1] & 0xFF;
                table = CHARGES.strings;
                count = BUILT_IN_COUNT;
                break;
            case opcode_t::array_call:
                at = code[1] & 0xFF;
                table = CHARGES.array;
                count = ARRAY_METHOD_COUNT;
                break;
            default:
                return CHARGES.rows + static_cast<uint32_t>(opcode);
            }
            PYCO_SCRIPT_ASSERT(at < count, "a selecting operand in its table's range (the verifier's, by the row's format)");
            PYCO_SCRIPT_UNUSED(count);
            return table + at;
        }
    } // namespace bytecode
} // namespace pyco_script
