#pragma once
// vm/vm_compile_time.h - the compile-time VM (plans/006-abstraction 04 R25): vm.cpp built a second time, by
// vm_compile_time.cpp, with PYCO_SCRIPT_VM_COMPILE_TIME 1, so every definition of the file is in `vm::compile_time`
// and the run's VM, `vm.cpp.o`, keeps its code and its names. It runs a constant's program, which compile_time alone
// calls, and charges as steps the work that grows with a run's data (R24), each charge under one of the second
// list's forms (vm.cpp). It takes vm.h's types as they are: one context type serves both VMs, and the compile-time VM
// reads the same counter (R6). Each function here is vm.h's of the same name; `interrupt` and `dispatch_name` are the
// run's VM's alone, since no host reaches a constant's run.

#include <pyco-script/src/vm/vm.h>
// The parsers whose exact path counts its work (AQ510), which only this object calls.
#include <pyco-script/src/core/counted_numbers.h>

namespace pyco_script
{
    namespace vm
    {
        namespace compile_time
        {
            // R24's rates (R27, from 006-04-3's measure of the charges built): each unit's cost in steps, as a
            // numerator over 1024, a step an instruction executed (R30), so a run's steps bound its time whatever its
            // work. An operation's units, summed over its whole work (a lookup's probes, a walk's pairs), cost
            // floor(units x rate / 1024) steps besides the instruction's own (R26). The auditor rules them with the
            // step limit and the depth (compile_time.h's STEPS and DEPTH).
            constexpr uint64_t STEPS_PER_1024_BYTE = 46;          // a byte copied, made, moved, compared or hashed
            constexpr uint64_t STEPS_PER_1024_ROOM_BYTE = 3;      // a byte of room `reserve` takes
            constexpr uint64_t STEPS_PER_1024_SEARCHED_BYTE = 700; // a byte of a search's text or pattern (find_bytes)
            constexpr uint64_t STEPS_PER_1024_WRITTEN_BYTE = 4136; // a byte a text form writes
            constexpr uint64_t STEPS_PER_1024_ELEMENT = 4797;      // an element retained or released, a part joined,
                                                                   // or a fixed array's element compared in a search
            constexpr uint64_t STEPS_PER_1024_ENTRY = 6933;        // a map's entry copied or rehashed
            constexpr uint64_t STEPS_PER_1024_PROBE = 1396;         // a map's slot probed
            constexpr uint64_t STEPS_PER_1024_DEAD_ENTRY = 581;    // a removed entry a walk passes
            constexpr uint64_t STEPS_PER_1024_FRAME_WORD = 1233;   // a word of a callee's counted run
            // Units the auditor's premises found apart (R28's measure kinds): an element moved by a copy of its own
            // (`reversed`, `sort_by`'s order); a block made (R30), every allocation of a run's storage, a string's, an
            // array's, a map's, an interface value's or a scratch's, new or grown, counted by the allocator and charged
            // at the next instruction's dispatch; a byte exchanged one at a time.
            constexpr uint64_t STEPS_PER_1024_MOVED_ELEMENT = 2590;
            constexpr uint64_t STEPS_PER_1024_BLOCK_MADE = 66359;
            constexpr uint64_t STEPS_PER_1024_SWAPPED_BYTE = 20; // a byte exchanged by `swap` or an in-place reversal
            // The units AQ510 found charged at another's rate or not at all: a byte a parse, `trim`, `from_bytes` or a
            // case's change reads one at a time with work of its own; a binary place of a float's exact expansion (its
            // exponent's size and its mantissa's 64), which a precision's text form and a decimal near a halfway point
            // work within.
            constexpr uint64_t STEPS_PER_1024_SCANNED_BYTE = 1371;
            constexpr uint64_t STEPS_PER_1024_EXACT_PLACE = 8834;
            // The units AQ517 found, work that follows a type's shape or a pair's own cost:
            // two scalars compared by a search or a sort, past the step R33 counts them; a turn of an equality walk, a
            // field, an element or a record; a turn of a struct key's walk, hashed or compared; and a turn of a
            // counting walk, a field passed as a record's strings and arrays are retained or released.
            constexpr uint64_t STEPS_PER_1024_PAIR = 3793;
            constexpr uint64_t STEPS_PER_1024_VISIT = 5187;
            constexpr uint64_t STEPS_PER_1024_KEY_VISIT = 7784;
            constexpr uint64_t STEPS_PER_1024_COUNTED_VISIT = 9603;

            // 18's memory limit over a compile, in bytes, and what each thing counts toward it (AQ664): by the
            // language's layout of its type (06, 20) and a fixed number for what its block holds besides, never an
            // allocator's sizes, so the count is the same on every machine. What a run holds from its allocator is at
            // most twice its count, but for its frames and stacks, which the depth bounds. A run's block goes through
            // these at each site that makes or frees it (vm.cpp), a fold's through the checker's (folding.cpp), and a
            // value the compile keeps through KEPT_VALUE (compile_time.cpp).
            constexpr uint64_t MEMORY = uint64_t{1} << 26;
            // Each value inside a constant's value: an element, a field, a key, an entry's value, an optional's
            // presence and a case's tag.
            constexpr uint64_t KEPT_VALUE = 64;

            // A string the compile keeps: its bytes stand in the checker's model, in the IR and in the bytecode at
            // once.
            constexpr uint64_t kept_text(uint64_t length)
            {
                return 2 * length + 32;
            }

            constexpr uint64_t string_counted(uint64_t room)
            {
                return room + 16;
            }

            // An array's block with room for `room` elements of `size` bytes; a slice's own has none.
            constexpr uint64_t array_counted(uint64_t room, uint64_t size)
            {
                return room * size + 32;
            }

            // A map's, an entry's hash and its places in the index counted with its key and its value.
            constexpr uint64_t map_counted(uint64_t room, uint64_t key, uint64_t value)
            {
                return room * (key + value + 24) + 32;
            }

            // An operation's `units` at `per_1024` steps a 1024 of them: floor(units x per_1024 / 1024), exactly, and
            // the most a count holds where that passes it, so a charge past every budget traps rather than wraps.
            constexpr uint64_t steps_of(uint64_t units, uint64_t per_1024)
            {
                uint64_t whole = units / 1024;
                if (per_1024 != 0 && whole > UINT64_MAX / per_1024)
                {
                    return UINT64_MAX;
                }
                return whole * per_1024 + (units % 1024) * per_1024 / 1024;
            }

            // A sum of two counts, the most a count holds where it passes it, so a charge past every budget traps
            // rather than wraps.
            constexpr uint64_t saturated_sum(uint64_t count, uint64_t added)
            {
                return added > UINT64_MAX - count ? UINT64_MAX : count + added;
            }

            // The steps an operation's running count of one unit owes for `units` more, `counted` before them: the
            // steps its sum makes whole, so a count charged as it goes pays floor(sum x rate / 1024) at its end, as one
            // charge of its whole would (R26 (b)). Adds the units to `counted`.
            constexpr uint64_t steps_added(uint64_t *counted, uint64_t units, uint64_t per_1024)
            {
                uint64_t before = *counted;
                *counted = saturated_sum(before, units);
                return steps_of(*counted, per_1024) - steps_of(before, per_1024);
            }

            // R30's fixed charges: a row whose own work costs more than 2 instructions at its worst argument, by the
            // kind that measures it, pays ceil(cost / instruction) - 1 steps at its dispatch, beside its instruction's
            // one, by every operand that selects the work (AQ660; past 4 until then, and eight such rows a turn took
            // longer than the step limit allows). The measure refuses an entry under what its kind's time asks. A row
            // no kind measures costs at most 2, each such row's reason in tools/constant_rows.inc beside the kinds. A
            // row's cost is its time in a chain of itself, each on the last one's result, where that is the longer.
            // The scalar functions (`math_float32`, `math_float64`), by core::math_function_t.
            constexpr uint32_t FIXED_MATH_FLOAT32[core::MATH_FUNCTION_COUNT] = {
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
            };
            constexpr uint32_t FIXED_MATH_FLOAT64[core::MATH_FUNCTION_COUNT] = {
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
            };
            // A vector's component-wise functions (`vector_math`, four float32 components at most), by the same.
            constexpr uint32_t FIXED_VECTOR_MATH[core::MATH_FUNCTION_COUNT] = {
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
            };
            // The matrices' and quaternions' functions (`matrix_math`, `matrix_determinant`), by
            // core::matrix_function_t.
            constexpr uint32_t FIXED_MATRIX[core::MATRIX_FUNCTION_COUNT] = {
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
            };
            // The strings functions (`string_call`), by bytecode::built_in_t: what each costs before its bytes, which
            // their units charge.
            constexpr uint32_t FIXED_STRINGS[bytecode::BUILT_IN_COUNT] = {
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
            };
            // A dynamic array's other methods (`array_call`), by bytecode::array_method_t, the same way.
            constexpr uint32_t FIXED_ARRAY[bytecode::ARRAY_METHOD_COUNT] = {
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
            };
            // Every other row's, by its opcode alone: none but where 006-04-3's reading names its kind. A call's covers
            // its return's work too, since each frame's return pairs with its call; a lookup's is every row that
            // hashes a key and probes for it but the insert, `map_find`'s a key's of a map's equality too (AQ517); an
            // `equal_records`' is each record pair's of a search as well.
            constexpr uint32_t fixed_row(bytecode::opcode_t opcode)
            {
                switch (opcode)
                {
                case bytecode::opcode_t::multiply_int8:
                case bytecode::opcode_t::multiply_int16:
                case bytecode::opcode_t::multiply_int32:
                case bytecode::opcode_t::multiply_uint8:
                case bytecode::opcode_t::multiply_uint16:
                case bytecode::opcode_t::multiply_uint32:
                case bytecode::opcode_t::multiply_uint64:
                case bytecode::opcode_t::divide_int8:
                case bytecode::opcode_t::divide_int16:
                case bytecode::opcode_t::divide_int32:
                case bytecode::opcode_t::divide_int64:
                case bytecode::opcode_t::divide_uint64:
                case bytecode::opcode_t::remainder_uint64:
                case bytecode::opcode_t::absolute_int8:
                case bytecode::opcode_t::absolute_int16:
                case bytecode::opcode_t::absolute_int32:
                case bytecode::opcode_t::absolute_int64:
                case bytecode::opcode_t::saturating_add_int64:
                case bytecode::opcode_t::saturating_add_uint8:
                case bytecode::opcode_t::saturating_add_uint16:
                case bytecode::opcode_t::saturating_add_uint32:
                case bytecode::opcode_t::saturating_add_uint64:
                case bytecode::opcode_t::saturating_subtract_uint32:
                case bytecode::opcode_t::saturating_subtract_uint64:
                case bytecode::opcode_t::saturating_multiply_int8:
                case bytecode::opcode_t::saturating_multiply_int16:
                case bytecode::opcode_t::saturating_multiply_int64:
                case bytecode::opcode_t::saturating_multiply_uint16:
                case bytecode::opcode_t::saturating_multiply_uint32:
                case bytecode::opcode_t::saturating_negate_int8:
                case bytecode::opcode_t::saturating_negate_uint8:
                case bytecode::opcode_t::saturating_negate_uint16:
                case bytecode::opcode_t::saturating_negate_uint64:
                case bytecode::opcode_t::bit_and:
                case bytecode::opcode_t::bit_or:
                case bytecode::opcode_t::bit_xor:
                case bytecode::opcode_t::shift_left_int8:
                case bytecode::opcode_t::shift_left_int16:
                case bytecode::opcode_t::shift_left_int32:
                case bytecode::opcode_t::shift_left_uint8:
                case bytecode::opcode_t::shift_left_uint16:
                case bytecode::opcode_t::shift_right_int8:
                case bytecode::opcode_t::shift_right_int16:
                case bytecode::opcode_t::shift_right_int32:
                case bytecode::opcode_t::shift_right_uint8:
                case bytecode::opcode_t::shift_right_uint16:
                case bytecode::opcode_t::shift_right_uint64:
                case bytecode::opcode_t::divide_float64:
                case bytecode::opcode_t::absolute_float64:
                case bytecode::opcode_t::minimum_unsigned:
                case bytecode::opcode_t::maximum_signed:
                case bytecode::opcode_t::maximum_unsigned:
                case bytecode::opcode_t::clamp_signed:
                case bytecode::opcode_t::equal_float32:
                case bytecode::opcode_t::not_equal_float32:
                case bytecode::opcode_t::less_equal_float32:
                case bytecode::opcode_t::equal_float64:
                case bytecode::opcode_t::not_equal_float64:
                case bytecode::opcode_t::less_equal_float64:
                case bytecode::opcode_t::convert_checked_signed_to_int8:
                case bytecode::opcode_t::convert_checked_signed_to_int16:
                case bytecode::opcode_t::convert_checked_signed_to_int32:
                case bytecode::opcode_t::convert_checked_signed_to_uint8:
                case bytecode::opcode_t::convert_checked_signed_to_uint16:
                case bytecode::opcode_t::convert_checked_signed_to_uint32:
                case bytecode::opcode_t::convert_checked_signed_to_uint64:
                case bytecode::opcode_t::convert_checked_unsigned_to_int64:
                case bytecode::opcode_t::convert_checked_unsigned_to_uint8:
                case bytecode::opcode_t::convert_checked_unsigned_to_uint16:
                case bytecode::opcode_t::convert_checked_unsigned_to_uint32:
                case bytecode::opcode_t::convert_checked_float32_to_uint64:
                case bytecode::opcode_t::saturating_signed_to_int8:
                case bytecode::opcode_t::saturating_signed_to_int16:
                case bytecode::opcode_t::saturating_signed_to_int32:
                case bytecode::opcode_t::saturating_signed_to_uint8:
                case bytecode::opcode_t::saturating_signed_to_uint16:
                case bytecode::opcode_t::saturating_signed_to_uint32:
                case bytecode::opcode_t::saturating_unsigned_to_uint8:
                case bytecode::opcode_t::saturating_unsigned_to_uint16:
                case bytecode::opcode_t::saturating_unsigned_to_uint32:
                case bytecode::opcode_t::saturating_float32_to_int8:
                case bytecode::opcode_t::saturating_float32_to_int64:
                case bytecode::opcode_t::wrap_to_int8:
                case bytecode::opcode_t::wrap_to_int16:
                case bytecode::opcode_t::wrap_to_int32:
                case bytecode::opcode_t::wrap_to_uint8:
                case bytecode::opcode_t::wrap_to_uint16:
                case bytecode::opcode_t::wrap_to_uint32:
                case bytecode::opcode_t::bit_cast_float32_to_uint32:
                case bytecode::opcode_t::string_byte:
                case bytecode::opcode_t::fixed_contains:
                case bytecode::opcode_t::vector_add:
                case bytecode::opcode_t::floor_float32:
                case bytecode::opcode_t::ceil_float32:
                case bytecode::opcode_t::trunc_float32:
                case bytecode::opcode_t::round_float32:
                    return 2;
                case bytecode::opcode_t::divide_uint16:
                case bytecode::opcode_t::divide_uint32:
                case bytecode::opcode_t::saturating_add_int8:
                case bytecode::opcode_t::saturating_add_int16:
                case bytecode::opcode_t::saturating_add_int32:
                case bytecode::opcode_t::saturating_subtract_int8:
                case bytecode::opcode_t::saturating_subtract_int16:
                case bytecode::opcode_t::saturating_subtract_int32:
                case bytecode::opcode_t::rotate_left_int16:
                case bytecode::opcode_t::rotate_left_uint16:
                case bytecode::opcode_t::rotate_right_int8:
                case bytecode::opcode_t::rotate_right_uint8:
                case bytecode::opcode_t::add_float32:
                case bytecode::opcode_t::subtract_float32:
                case bytecode::opcode_t::multiply_float32:
                case bytecode::opcode_t::minimum_float32:
                case bytecode::opcode_t::maximum_float32:
                case bytecode::opcode_t::less_float64:
                case bytecode::opcode_t::convert_float32_to_float64:
                case bytecode::opcode_t::convert_float64_to_float32:
                case bytecode::opcode_t::convert_checked_float32_to_int64:
                case bytecode::opcode_t::convert_checked_float64_to_int16:
                case bytecode::opcode_t::convert_checked_float64_to_int64:
                case bytecode::opcode_t::convert_checked_float64_to_uint8:
                case bytecode::opcode_t::convert_checked_float64_to_uint16:
                case bytecode::opcode_t::convert_checked_float64_to_uint32:
                case bytecode::opcode_t::convert_checked_float64_to_uint64:
                case bytecode::opcode_t::saturating_float64_to_int16:
                case bytecode::opcode_t::fixed_store_record:
                case bytecode::opcode_t::map_length:
                case bytecode::opcode_t::vector_minimum:
                case bytecode::opcode_t::ivector_multiply:
                case bytecode::opcode_t::ivector_scalar_divide:
                case bytecode::opcode_t::ivector_negate:
                case bytecode::opcode_t::sqrt_float64:
                case bytecode::opcode_t::function_make_captures:
                case bytecode::opcode_t::member_call_mutable:
                    return 3;
                case bytecode::opcode_t::divide_uint8:
                case bytecode::opcode_t::remainder_int32:
                case bytecode::opcode_t::remainder_int64:
                case bytecode::opcode_t::remainder_uint8:
                case bytecode::opcode_t::remainder_uint16:
                case bytecode::opcode_t::remainder_uint32:
                case bytecode::opcode_t::divide_float32:
                case bytecode::opcode_t::convert_signed_to_float32:
                case bytecode::opcode_t::convert_checked_float64_to_int8:
                case bytecode::opcode_t::convert_checked_float64_to_int32:
                case bytecode::opcode_t::saturating_float64_to_int8:
                case bytecode::opcode_t::saturating_float64_to_int32:
                case bytecode::opcode_t::saturating_float64_to_int64:
                case bytecode::opcode_t::saturating_float64_to_uint8:
                case bytecode::opcode_t::saturating_float64_to_uint16:
                case bytecode::opcode_t::saturating_float64_to_uint32:
                case bytecode::opcode_t::saturating_float64_to_uint64:
                case bytecode::opcode_t::bit_cast_float32_to_int32:
                case bytecode::opcode_t::bit_cast_int32_to_float32:
                case bytecode::opcode_t::load_frame:
                case bytecode::opcode_t::store_frame:
                case bytecode::opcode_t::load_through:
                case bytecode::opcode_t::store_through:
                case bytecode::opcode_t::copy:
                case bytecode::opcode_t::zero:
                case bytecode::opcode_t::string_compare:
                case bytecode::opcode_t::array_load_record:
                case bytecode::opcode_t::fixed_store:
                case bytecode::opcode_t::array_element:
                case bytecode::opcode_t::fixed_element:
                case bytecode::opcode_t::vector_maximum:
                case bytecode::opcode_t::ivector_subtract:
                case bytecode::opcode_t::ivector_scale:
                case bytecode::opcode_t::ivector_divide_scalar:
                case bytecode::opcode_t::ivector_absolute:
                case bytecode::opcode_t::sqrt_float32:
                    return 4;
                case bytecode::opcode_t::remainder_int8:
                case bytecode::opcode_t::remainder_int16:
                case bytecode::opcode_t::minimum_float64:
                case bytecode::opcode_t::maximum_float64:
                case bytecode::opcode_t::clamp_float32:
                case bytecode::opcode_t::branch_equal:
                case bytecode::opcode_t::branch_not_equal:
                case bytecode::opcode_t::branch_less_signed:
                case bytecode::opcode_t::branch_less_equal_signed:
                case bytecode::opcode_t::branch_less_equal_unsigned:
                case bytecode::opcode_t::branch_equal_signed_short:
                case bytecode::opcode_t::branch_not_equal_signed_short:
                case bytecode::opcode_t::branch_equal_unsigned_short:
                case bytecode::opcode_t::branch_not_equal_unsigned_short:
                case bytecode::opcode_t::branch_less_signed_short:
                case bytecode::opcode_t::branch_less_equal_signed_short:
                case bytecode::opcode_t::branch_greater_signed_short:
                case bytecode::opcode_t::branch_greater_equal_signed_short:
                case bytecode::opcode_t::branch_less_unsigned_short:
                case bytecode::opcode_t::branch_less_equal_unsigned_short:
                case bytecode::opcode_t::branch_greater_unsigned_short:
                case bytecode::opcode_t::branch_greater_equal_unsigned_short:
                case bytecode::opcode_t::branch_true:
                case bytecode::opcode_t::branch_false:
                case bytecode::opcode_t::convert_bool_to_float32:
                case bytecode::opcode_t::copy_constant:
                case bytecode::opcode_t::equal_records:
                case bytecode::opcode_t::not_equal_records:
                case bytecode::opcode_t::array_load:
                case bytecode::opcode_t::fixed_load:
                case bytecode::opcode_t::fixed_load_record:
                case bytecode::opcode_t::fixed_index_of:
                case bytecode::opcode_t::fixed_reversed:
                case bytecode::opcode_t::fixed_swap:
                case bytecode::opcode_t::map_value_at_record:
                case bytecode::opcode_t::span_make:
                case bytecode::opcode_t::span_element:
                case bytecode::opcode_t::span_element_mutable:
                case bytecode::opcode_t::ivector_divide:
                case bytecode::opcode_t::ivector_remainder_scalar:
                case bytecode::opcode_t::ivector_scalar_remainder:
                    return 5;
                case bytecode::opcode_t::branch_less_unsigned:
                case bytecode::opcode_t::branch_equal_float64:
                case bytecode::opcode_t::branch_not_equal_float64:
                case bytecode::opcode_t::branch_unless_less_float64:
                case bytecode::opcode_t::branch_unless_less_equal_float64:
                case bytecode::opcode_t::bit_cast_float64_to_int64:
                case bytecode::opcode_t::bit_cast_float64_to_uint64:
                case bytecode::opcode_t::ivector_add:
                case bytecode::opcode_t::ivector_remainder:
                case bytecode::opcode_t::ivector_minimum:
                case bytecode::opcode_t::swizzle_read:
                case bytecode::opcode_t::swizzle_write:
                case bytecode::opcode_t::quaternion_multiply:
                case bytecode::opcode_t::quaternion_rotate:
                case bytecode::opcode_t::matrix_vector:
                case bytecode::opcode_t::matrix_multiply:
                    return 6;
                case bytecode::opcode_t::clamp_float64:
                case bytecode::opcode_t::branch_equal_float32:
                case bytecode::opcode_t::branch_not_equal_float32:
                case bytecode::opcode_t::branch_less_float32:
                case bytecode::opcode_t::branch_less_equal_float32:
                case bytecode::opcode_t::branch_unless_less_float32:
                case bytecode::opcode_t::branch_unless_less_equal_float32:
                case bytecode::opcode_t::branch_less_float64:
                case bytecode::opcode_t::branch_less_equal_float64:
                case bytecode::opcode_t::convert_unsigned_to_float32:
                case bytecode::opcode_t::array_store_record:
                case bytecode::opcode_t::array_push_record:
                case bytecode::opcode_t::map_key_at_record:
                case bytecode::opcode_t::ivector_maximum:
                case bytecode::opcode_t::matrix_resize:
                case bytecode::opcode_t::call_function:
                    return 7;
                case bytecode::opcode_t::fixed_element_mutable:
                case bytecode::opcode_t::vector_clamp:
                case bytecode::opcode_t::integer_division:
                    return 8;
                case bytecode::opcode_t::array_store:
                case bytecode::opcode_t::array_pop_record:
                case bytecode::opcode_t::array_insert_record:
                case bytecode::opcode_t::vector_to_ivector:
                case bytecode::opcode_t::ivector_to_vector:
                case bytecode::opcode_t::call:
                case bytecode::opcode_t::member_call:
                    return 9;
                case bytecode::opcode_t::span_slice:
                case bytecode::opcode_t::vector_divide:
                case bytecode::opcode_t::vector_equal:
                case bytecode::opcode_t::vector_length:
                case bytecode::opcode_t::jump_table:
                    return 10;
                case bytecode::opcode_t::array_insert:
                case bytecode::opcode_t::ivector_clamp:
                    return 11;
                case bytecode::opcode_t::make_case:
                case bytecode::opcode_t::unpack_case:
                    return 12;
                case bytecode::opcode_t::array_element_mutable:
                    return 13;
                case bytecode::opcode_t::remainder_float32:
                case bytecode::opcode_t::span_make_mutable:
                    return 14;
                case bytecode::opcode_t::array_push:
                case bytecode::opcode_t::array_pop:
                case bytecode::opcode_t::vector_dot:
                    return 16;
                case bytecode::opcode_t::map_value_element_mutable:
                case bytecode::opcode_t::vector_cross:
                    return 18;
                case bytecode::opcode_t::vector_normalize:
                    return 19;
                case bytecode::opcode_t::map_own:
                case bytecode::opcode_t::map_value_store:
                    return 20;
                case bytecode::opcode_t::vector_distance:
                    return 21;
                case bytecode::opcode_t::map_contains:
                    return 28;
                case bytecode::opcode_t::map_find:
                    return 30;
                case bytecode::opcode_t::map_lookup:
                    return 37;
                case bytecode::opcode_t::map_insert:
                    return 51;
                case bytecode::opcode_t::map_remove:
                    return 54;
                case bytecode::opcode_t::remainder_float64:
                    return 2229;
                default:
                    return 0;
                }
            }

            [[nodiscard]] bool create(const options_t &options, context_t *context);
            void destroy(context_t *context);
            void set_limits(context_t *context, uint32_t recursion_limit, uint64_t step_budget);
            [[nodiscard]] bool shrink(context_t *context);
#if PYCO_SCRIPT_COVERAGE
            // The compile-time VM's own counts, by the same indexes as vm.h's: a row it dispatched is counted here
            // and not in the run's VM's.
            core::view_t<const uint64_t> code_counts();
            core::view_t<const uint64_t> built_in_counts();
            core::view_t<const uint64_t> parse_counts();
#endif
            [[nodiscard]] ran_t run(context_t *context, const bytecode::verified_program_t *program, uint32_t function, core::view_t<const uint64_t> arguments, uint64_t *results, const allocator_t *run_allocator = nullptr, uint64_t step_budget = 0);
            void release_area(const context_t *context, uint32_t record, uint8_t *area);
            uint32_t call_offset(const context_t *context, const bytecode::verified_program_t *program, uint32_t frame);
            trap_place_t trap_place(const context_t *context);
        } // namespace compile_time
    } // namespace vm
} // namespace pyco_script
