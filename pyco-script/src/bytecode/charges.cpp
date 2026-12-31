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
            case opcode_t::add_int32:
            case opcode_t::subtract_int32:
            case opcode_t::divide_uint32:
            case opcode_t::add_immediate_int32:
            case opcode_t::add_immediate_int64:
            case opcode_t::add_immediate_uint32:
            case opcode_t::subtract_immediate_int32:
            case opcode_t::subtract_immediate_int64:
            case opcode_t::wrapping_multiply_int32:
            case opcode_t::wrapping_multiply_int64:
            case opcode_t::wrapping_multiply_uint32:
            case opcode_t::wrapping_multiply_uint64:
            case opcode_t::saturating_add_uint64:
            case opcode_t::saturating_subtract_uint8:
            case opcode_t::saturating_subtract_uint16:
            case opcode_t::saturating_subtract_uint32:
            case opcode_t::saturating_subtract_uint64:
            case opcode_t::saturating_negate_int32:
            case opcode_t::rotate_left_int8:
            case opcode_t::rotate_left_int16:
            case opcode_t::rotate_left_uint8:
            case opcode_t::rotate_left_uint16:
            case opcode_t::absolute_float64:
            case opcode_t::minimum_unsigned:
            case opcode_t::maximum_unsigned:
            case opcode_t::clamp_unsigned:
            case opcode_t::equal:
            case opcode_t::not_equal:
            case opcode_t::less_signed:
            case opcode_t::less_unsigned:
            case opcode_t::less_equal_signed:
            case opcode_t::less_equal_unsigned:
            case opcode_t::equal_float64:
            case opcode_t::not_equal_float64:
            case opcode_t::less_float64:
            case opcode_t::less_equal_float64:
            case opcode_t::convert_checked_float32_to_uint8:
            case opcode_t::convert_checked_float32_to_uint32:
            case opcode_t::saturating_signed_to_uint32:
            case opcode_t::saturating_float32_to_uint8:
            case opcode_t::saturating_float32_to_uint16:
            case opcode_t::saturating_float32_to_uint32:
            case opcode_t::saturating_float32_to_uint64:
            case opcode_t::wrap_to_uint8:
            case opcode_t::wrap_to_uint16:
            case opcode_t::wrap_to_uint32:
            case opcode_t::zero:
            case opcode_t::string_byte:
            case opcode_t::fixed_contains:
            case opcode_t::fixed_element:
            case opcode_t::vector_multiply:
            case opcode_t::ivector_minimum:
            case opcode_t::ivector_maximum:
                return 2;
            case opcode_t::add_uint32:
            case opcode_t::multiply_uint64:
            case opcode_t::divide_int32:
            case opcode_t::divide_int64:
            case opcode_t::divide_uint64:
            case opcode_t::saturating_add_int64:
            case opcode_t::saturating_subtract_int64:
            case opcode_t::saturating_multiply_int8:
            case opcode_t::saturating_multiply_int16:
            case opcode_t::saturating_multiply_uint8:
            case opcode_t::saturating_multiply_uint16:
            case opcode_t::saturating_multiply_uint64:
            case opcode_t::rotate_left_uint64:
            case opcode_t::add_float64:
            case opcode_t::multiply_float64:
            case opcode_t::negate_float64:
            case opcode_t::minimum_signed:
            case opcode_t::maximum_signed:
            case opcode_t::clamp_signed:
            case opcode_t::convert_checked_unsigned_to_int8:
            case opcode_t::convert_checked_unsigned_to_int16:
            case opcode_t::convert_checked_unsigned_to_int32:
            case opcode_t::convert_checked_float64_to_uint8:
            case opcode_t::convert_checked_float64_to_uint16:
            case opcode_t::convert_checked_float64_to_uint32:
            case opcode_t::convert_checked_float64_to_uint64:
            case opcode_t::saturating_signed_to_uint64:
            case opcode_t::saturating_unsigned_to_int8:
            case opcode_t::saturating_unsigned_to_int16:
            case opcode_t::saturating_unsigned_to_int32:
            case opcode_t::saturating_unsigned_to_int64:
            case opcode_t::saturating_float64_to_uint64:
            case opcode_t::wrap_to_int8:
            case opcode_t::wrap_to_int16:
            case opcode_t::wrap_to_int32:
            case opcode_t::copy:
            case opcode_t::array_load_record:
            case opcode_t::fixed_load_record:
            case opcode_t::fixed_store_record:
            case opcode_t::map_next:
            case opcode_t::map_key_at:
            case opcode_t::map_value_at:
            case opcode_t::array_element:
            case opcode_t::vector_divide_scalar:
            case opcode_t::vector_scalar_divide:
            case opcode_t::ivector_add:
            case opcode_t::ivector_remainder_scalar:
            case opcode_t::ivector_absolute:
                return 3;
            case opcode_t::multiply_int32:
            case opcode_t::multiply_int64:
            case opcode_t::multiply_uint32:
            case opcode_t::remainder_int64:
            case opcode_t::remainder_uint32:
            case opcode_t::remainder_uint64:
            case opcode_t::saturating_add_int8:
            case opcode_t::saturating_add_int16:
            case opcode_t::saturating_add_uint32:
            case opcode_t::saturating_subtract_int8:
            case opcode_t::saturating_subtract_int16:
            case opcode_t::saturating_multiply_int32:
            case opcode_t::not_equal_float32:
            case opcode_t::less_float32:
            case opcode_t::less_equal_float32:
            case opcode_t::convert_unsigned_to_float64:
            case opcode_t::saturating_float32_to_int32:
            case opcode_t::saturating_float32_to_int64:
            case opcode_t::saturating_float64_to_uint8:
            case opcode_t::saturating_float64_to_uint16:
            case opcode_t::saturating_float64_to_uint32:
            case opcode_t::copy_constant:
            case opcode_t::fixed_reversed:
            case opcode_t::map_length:
            case opcode_t::vector_add:
            case opcode_t::ivector_scalar_remainder:
                return 4;
            case opcode_t::remainder_int32:
            case opcode_t::remainder_immediate_int32:
            case opcode_t::saturating_add_int32:
            case opcode_t::saturating_add_uint8:
            case opcode_t::saturating_add_uint16:
            case opcode_t::saturating_multiply_int64:
            case opcode_t::saturating_multiply_uint32:
            case opcode_t::subtract_float32:
            case opcode_t::minimum_float32:
            case opcode_t::maximum_float32:
            case opcode_t::equal_float32:
            case opcode_t::convert_bool_to_float32:
            case opcode_t::convert_bool_to_float64:
            case opcode_t::convert_checked_float32_to_int8:
            case opcode_t::convert_checked_float32_to_int16:
            case opcode_t::convert_checked_float32_to_int32:
            case opcode_t::saturating_float32_to_int8:
            case opcode_t::bit_cast_float32_to_uint32:
            case opcode_t::load_through:
            case opcode_t::store_through:
            case opcode_t::string_compare:
            case opcode_t::fixed_store:
            case opcode_t::fixed_swap:
            case opcode_t::fixed_element_mutable:
            case opcode_t::vector_absolute:
            case opcode_t::ivector_subtract:
            case opcode_t::ivector_scale:
            case opcode_t::ivector_scalar_divide:
            case opcode_t::ivector_negate:
            case opcode_t::swizzle_write:
            case opcode_t::matrix_resize:
            case opcode_t::sqrt_float64:
            case opcode_t::floor_float32:
            case opcode_t::ceil_float32:
            case opcode_t::trunc_float32:
            case opcode_t::round_float32:
                return 5;
            case opcode_t::saturating_subtract_int32:
            case opcode_t::add_float32:
            case opcode_t::multiply_float32:
            case opcode_t::divide_float64:
            case opcode_t::convert_signed_to_float32:
            case opcode_t::convert_signed_to_float64:
            case opcode_t::convert_checked_float32_to_int64:
            case opcode_t::saturating_float32_to_int16:
            case opcode_t::load_frame:
            case opcode_t::store_frame:
            case opcode_t::ivector_multiply:
            case opcode_t::ivector_divide:
            case opcode_t::ivector_divide_scalar:
            case opcode_t::matrix_vector:
            case opcode_t::matrix_multiply:
            case opcode_t::function_make_captures:
                return 6;
            case opcode_t::minimum_float64:
            case opcode_t::maximum_float64:
            case opcode_t::branch_equal_unsigned_short:
            case opcode_t::bit_cast_float32_to_int32:
            case opcode_t::bit_cast_int32_to_float32:
            case opcode_t::equal_records:
            case opcode_t::map_key_at_record:
            case opcode_t::map_value_at_record:
            case opcode_t::span_make:
            case opcode_t::span_element:
            case opcode_t::span_element_mutable:
            case opcode_t::vector_clamp:
                return 7;
            case opcode_t::divide_float32:
            case opcode_t::branch_equal:
            case opcode_t::branch_not_equal:
            case opcode_t::branch_less_signed:
            case opcode_t::branch_less_unsigned:
            case opcode_t::branch_less_equal_signed:
            case opcode_t::branch_less_equal_unsigned:
            case opcode_t::branch_equal_signed_short:
            case opcode_t::branch_not_equal_unsigned_short:
            case opcode_t::branch_less_signed_short:
            case opcode_t::branch_greater_signed_short:
            case opcode_t::branch_less_unsigned_short:
            case opcode_t::branch_less_equal_unsigned_short:
            case opcode_t::branch_greater_unsigned_short:
            case opcode_t::branch_greater_equal_unsigned_short:
            case opcode_t::branch_false:
            case opcode_t::convert_unsigned_to_float32:
            case opcode_t::convert_float32_to_float64:
            case opcode_t::convert_float64_to_float32:
            case opcode_t::array_store_record:
            case opcode_t::fixed_load:
            case opcode_t::vector_maximum:
            case opcode_t::sqrt_float32:
            case opcode_t::whole_sum:
                return 8;
            case opcode_t::branch_not_equal_signed_short:
            case opcode_t::branch_less_equal_signed_short:
            case opcode_t::branch_greater_equal_signed_short:
            case opcode_t::branch_unless_less_float64:
            case opcode_t::branch_unless_less_equal_float64:
            case opcode_t::bit_cast_float64_to_int64:
            case opcode_t::bit_cast_float64_to_uint64:
            case opcode_t::array_load:
            case opcode_t::array_push_record:
            case opcode_t::vector_minimum:
            case opcode_t::ivector_remainder:
            case opcode_t::swizzle_read:
                return 9;
            case opcode_t::clamp_float32:
            case opcode_t::clamp_float64:
            case opcode_t::branch_equal_float64:
            case opcode_t::branch_not_equal_float64:
            case opcode_t::branch_true:
            case opcode_t::vector_equal:
            case opcode_t::vector_to_ivector:
            case opcode_t::ivector_to_vector:
            case opcode_t::quaternion_multiply:
            case opcode_t::integer_division:
            case opcode_t::member_call_mutable:
                return 10;
            case opcode_t::branch_equal_float32:
            case opcode_t::branch_not_equal_float32:
            case opcode_t::branch_unless_less_float32:
            case opcode_t::branch_unless_less_equal_float32:
            case opcode_t::branch_less_float64:
            case opcode_t::branch_less_equal_float64:
            case opcode_t::vector_divide:
            case opcode_t::call:
                return 11;
            case opcode_t::branch_less_float32:
            case opcode_t::quaternion_rotate:
                return 12;
            case opcode_t::branch_less_equal_float32:
            case opcode_t::array_pop_record:
            case opcode_t::array_insert_record:
            case opcode_t::whole_sum_record:
                return 13;
            case opcode_t::array_store:
            case opcode_t::array_element_mutable:
            case opcode_t::vector_length:
            case opcode_t::whole_fill:
            case opcode_t::whole_fill_record:
                return 14;
            case opcode_t::make_case:
            case opcode_t::unpack_case:
            case opcode_t::vector_cross:
                return 15;
            case opcode_t::array_insert:
                return 16;
            case opcode_t::member_call:
                return 17;
            case opcode_t::jump_table:
            case opcode_t::call_function:
                return 18;
            case opcode_t::span_slice:
            case opcode_t::vector_dot:
            case opcode_t::whole_least:
            case opcode_t::whole_greatest:
                return 19;
            case opcode_t::span_make_mutable:
                return 20;
            case opcode_t::array_push:
            case opcode_t::array_pop:
                return 22;
            case opcode_t::remainder_float32:
                return 23;
            case opcode_t::vector_normalize:
                return 25;
            case opcode_t::vector_distance:
                return 28;
            case opcode_t::map_value_element_mutable:
                return 31;
            case opcode_t::map_own:
            case opcode_t::map_value_store:
                return 33;
            case opcode_t::map_contains:
                return 46;
            case opcode_t::map_find:
                return 49;
            case opcode_t::map_lookup:
                return 57;
            case opcode_t::map_insert:
                return 85;
            case opcode_t::map_remove:
                return 88;
            case opcode_t::remainder_float64:
                return 3713;
            default:
                return 0;
            }
        }

        static constexpr charges_t _charges()
        {
            charges_t charges = {
                .rows = {},
                .narrow = {
                    2,     // add_int8
                    2,     // add_int16
                    3,     // add_uint8
                    3,     // add_uint16
                    3,     // subtract_int8
                    2,     // subtract_int16
                    0,     // subtract_uint8
                    0,     // subtract_uint16
                    4,     // multiply_int8
                    4,     // multiply_int16
                    4,     // multiply_uint8
                    4,     // multiply_uint16
                    4,     // divide_int8
                    4,     // divide_int16
                    4,     // divide_uint8
                    4,     // divide_uint16
                    4,     // remainder_int8
                    5,     // remainder_int16
                    5,     // remainder_uint8
                    5,     // remainder_uint16
                    2,     // negate_int8
                    2,     // negate_int16
                    0,     // negate_uint8
                    0,     // negate_uint16
                    0,     // absolute_int8
                    2,     // absolute_int16
                    0,     // absolute_uint8
                    0,     // absolute_uint16
                    2,     // add_immediate_int8
                    2,     // add_immediate_int16
                    2,     // add_immediate_uint8
                    3,     // add_immediate_uint16
                    2,     // subtract_immediate_int8
                    2,     // subtract_immediate_int16
                    0,     // subtract_immediate_uint8
                    2,     // subtract_immediate_uint16
                    0,     // wrapping_add_int8
                    0,     // wrapping_add_int16
                    0,     // wrapping_add_uint8
                    0,     // wrapping_add_uint16
                    0,     // wrapping_subtract_int8
                    0,     // wrapping_subtract_int16
                    0,     // wrapping_subtract_uint8
                    0,     // wrapping_subtract_uint16
                    2,     // wrapping_multiply_int8
                    2,     // wrapping_multiply_int16
                    2,     // wrapping_multiply_uint8
                    2,     // wrapping_multiply_uint16
                    0,     // wrapping_negate_int8
                    0,     // wrapping_negate_int16
                    0,     // wrapping_negate_uint8
                    0,     // wrapping_negate_uint16
                    0,     // bit_not_int8
                    0,     // bit_not_int16
                    0,     // bit_not_uint8
                    0,     // bit_not_uint16
                    0,     // shift_left_int8
                    0,     // shift_left_int16
                    0,     // shift_left_uint8
                    0,     // shift_left_uint16
                    0,     // shift_right_int8
                    0,     // shift_right_int16
                    0,     // shift_right_uint8
                    0,     // shift_right_uint16
                },
                .math_float32 = {
                    0,     // floor
                    0,     // ceil
                    0,     // trunc
                    0,     // round
                    0,     // sqrt
                    9,     // fract
                    9,     // sign
                    0,     // radians
                    0,     // degrees
                    12,    // mod
                    11,    // step
                    17,    // mix
                    17,    // smoothstep
                    34,    // sin
                    55,    // cos
                    56,    // tan
                    64,    // asin
                    58,    // acos
                    48,    // atan
                    41,    // exp
                    40,    // exp2
                    47,    // log
                    49,    // log2
                    49,    // log10
                    54,    // atan2
                    84,    // pow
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
                    16,    // mix
                    17,    // smoothstep
                    47,    // sin
                    87,    // cos
                    88,    // tan
                    98,    // asin
                    102,   // acos
                    64,    // atan
                    40,    // exp
                    51,    // exp2
                    48,    // log
                    55,    // log2
                    54,    // log10
                    78,    // atan2
                    92,    // pow
                },
                .vector_math = {
                    54,    // floor
                    55,    // ceil
                    56,    // trunc
                    54,    // round
                    56,    // sqrt
                    55,    // fract
                    55,    // sign
                    55,    // radians
                    57,    // degrees
                    81,    // mod
                    80,    // step
                    117,   // mix
                    127,   // smoothstep
                    108,   // sin
                    109,   // cos
                    112,   // tan
                    87,    // asin
                    84,    // acos
                    84,    // atan
                    97,    // exp
                    82,    // exp2
                    98,    // log
                    77,    // log2
                    80,    // log10
                    101,   // atan2
                    128,   // pow
                },
                .matrix = {
                    9,     // transpose3
                    4,     // transpose4
                    8,     // determinant3
                    10,    // determinant4
                    18,    // inverse3
                    45,    // inverse4
                    11,    // inverse_quaternion
                    5,     // translation
                    3,     // scaling
                    11,    // rotation3
                    5,     // rotation4
                    79,    // quat_axis_angle
                    12,    // conjugate
                    145,   // slerp
                },
                .strings = {
                    0,     // text
                    5,     // contains
                    10,    // starts_with
                    9,     // ends_with
                    9,     // find
                    0,     // trim
                    0,     // to_upper
                    0,     // to_lower
                    0,     // repeat
                    0,     // join
                    0,     // pad_left
                    0,     // pad_right
                    0,     // from_bytes
                    0,     // to_bytes
                    15,    // parse_int
                    31,    // parse_float
                },
                .array = {
                    11,    // last
                    32,    // remove
                    26,    // remove_record
                    0,     // clear
                    5,     // contains
                    10,    // index_of
                    0,     // sort
                    0,     // reversed
                    19,    // swap
                    0,     // sort_by
                },
                .byte = 94,
                .room_byte = 5,
                .searched_byte = 1166,
                .written_byte = 7139,
                .piece = 13895,
                .element = 8164,
                .entry = 10190,
                .probe = 2825,
                .dead_entry = 972,
                .frame_word = 2073,
                .moved_element = 4128,
                .block_made = 104056,
                .swapped_byte = 32,
                .scanned_byte = 2281,
                .exact_place = 14660,
                .pair = 6387,
                .visit = 9159,
                .key_visit = 12641,
                .counted_visit = 13430,
                .far_page = 252928,
                .host_called = 48128,
                .host_entered = 180224,
            };
            for (uint32_t row = 0; row < PYCO_SCRIPT_COUNT_OF(charges.rows); row++)
            {
                charges.rows[row] = _fixed_row(static_cast<opcode_t>(row));
            }
            charges.rows[static_cast<uint32_t>(opcode_t::shift_right_immediate_uint32)] = _fixed_row(opcode_t::shift_right_uint32);
            charges.rows[static_cast<uint32_t>(opcode_t::bit_and_immediate)] = _fixed_row(opcode_t::bit_and);
            // A round is its add's unit and the compare it takes in, whatever that one is recorded at; the `step`
            // it goes past is counted by that one's own stretch (008/01 L9).
            charges.rows[static_cast<uint32_t>(opcode_t::round_less_int32)] = 1 + _fixed_row(opcode_t::branch_less_signed);
            charges.rows[static_cast<uint32_t>(opcode_t::round_less_int32_counted)] = charges.rows[static_cast<uint32_t>(opcode_t::round_less_int32)];
            for (opcode_t round : ROUNDS_OVER_AN_ARRAY)
            {
                charges.rows[static_cast<uint32_t>(round)] = charges.rows[static_cast<uint32_t>(opcode_t::round_less_int32)];
            }
            charges.rows[static_cast<uint32_t>(opcode_t::round_less_int32_short)] = 1 + _fixed_row(opcode_t::branch_less_signed_short);
            // A field of a case's payload, and the payload's address, are a load and a compare; a case made of a scalar
            // is one made of its slot (008/02 S15).
            charges.rows[static_cast<uint32_t>(opcode_t::load_case)] = 1 + _fixed_row(opcode_t::load_through);
            charges.rows[static_cast<uint32_t>(opcode_t::case_address)] = 1 + _fixed_row(opcode_t::load_through);
            charges.rows[static_cast<uint32_t>(opcode_t::make_case_of)] = _fixed_row(opcode_t::make_case);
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
            case opcode_t::make_case_of:
            case opcode_t::string_compare:
            case opcode_t::fixed_fill:
            case opcode_t::fixed_fill_record:
            case opcode_t::fixed_reversed:
            case opcode_t::whole_least:
            case opcode_t::whole_greatest:
            case opcode_t::map_lookup:
            case opcode_t::map_next:
            case opcode_t::map_contains:
            case opcode_t::map_clear:
            case opcode_t::map_find:
            case opcode_t::span_make:
            case opcode_t::return_values:
            case opcode_t::return_value:
            case opcode_t::return_none:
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
            case opcode_t::add_narrow:
            case opcode_t::subtract_narrow:
            case opcode_t::multiply_narrow:
            case opcode_t::divide_narrow:
            case opcode_t::remainder_narrow:
            case opcode_t::negate_narrow:
            case opcode_t::absolute_narrow:
            case opcode_t::add_immediate_narrow:
            case opcode_t::subtract_immediate_narrow:
            case opcode_t::wrapping_add_narrow:
            case opcode_t::wrapping_subtract_narrow:
            case opcode_t::wrapping_multiply_narrow:
            case opcode_t::wrapping_negate_narrow:
            case opcode_t::bit_not_narrow:
            case opcode_t::shift_left_narrow:
            case opcode_t::shift_right_narrow:
                at = narrow_entry(opcode, static_cast<type_t>((code[1] >> 16) & 0xFF));
                table = CHARGES.narrow;
                count = NARROW_ENTRIES;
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
