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
            constexpr uint64_t STEPS_PER_1024_BYTE = 59;          // a byte copied, made, moved, compared or hashed
            constexpr uint64_t STEPS_PER_1024_ROOM_BYTE = 3;      // a byte of room `reserve` takes
            constexpr uint64_t STEPS_PER_1024_SEARCHED_BYTE = 710; // a byte of a search's text or pattern (find_bytes)
            constexpr uint64_t STEPS_PER_1024_WRITTEN_BYTE = 4202; // a byte a text form writes
            constexpr uint64_t STEPS_PER_1024_ELEMENT = 5446;      // an element retained or released, a part joined,
                                                                   // or a fixed array's element compared in a search
            constexpr uint64_t STEPS_PER_1024_ENTRY = 5997;        // a map's entry copied or rehashed
            constexpr uint64_t STEPS_PER_1024_PROBE = 1411;         // a map's slot probed
            constexpr uint64_t STEPS_PER_1024_DEAD_ENTRY = 612;    // a removed entry a walk passes
            constexpr uint64_t STEPS_PER_1024_FRAME_WORD = 3040;   // a word of a callee's counted run
            // Units the auditor's premises found apart (R28's measure kinds): an element moved by a copy of its own
            // (`reversed`, `sort_by`'s order); a block made (R30), every allocation of a run's storage, a string's, an
            // array's, a map's, an interface value's or a scratch's, new or grown, counted by the allocator and charged
            // at the next instruction's dispatch; a byte exchanged one at a time.
            constexpr uint64_t STEPS_PER_1024_MOVED_ELEMENT = 2446;
            constexpr uint64_t STEPS_PER_1024_BLOCK_MADE = 69901;
            constexpr uint64_t STEPS_PER_1024_SWAPPED_BYTE = 23; // a byte exchanged by `swap` or an in-place reversal
            // The units AQ510 found charged at another's rate or not at all: a byte a parse, `trim`, `from_bytes` or a
            // case's change reads one at a time with work of its own; a binary place of a float's exact expansion (its
            // exponent's size and its mantissa's 64), which a precision's text form and a decimal near a halfway point
            // work within.
            constexpr uint64_t STEPS_PER_1024_SCANNED_BYTE = 1455;
            constexpr uint64_t STEPS_PER_1024_EXACT_PLACE = 9494;
            // The units AQ517 found, work that follows a type's shape or a pair's own cost:
            // two scalars compared by a search or a sort, past the step R33 counts them; a turn of an equality walk, a
            // field, an element or a record; a turn of a struct key's walk, hashed or compared; and a turn of a
            // counting walk, a field passed as a record's strings and arrays are retained or released.
            constexpr uint64_t STEPS_PER_1024_PAIR = 4193;
            constexpr uint64_t STEPS_PER_1024_VISIT = 5145;
            constexpr uint64_t STEPS_PER_1024_KEY_VISIT = 7572;
            constexpr uint64_t STEPS_PER_1024_COUNTED_VISIT = 5205;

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

            // R30's fixed charges: a row whose own work costs more than 4 instructions at its worst argument pays
            // ceil(cost / instruction) - 1 steps at its dispatch, beside its instruction's one, by every operand that
            // selects the work. Each entry's kind, the program the measure times it by, is in 006-04-3's reading, and
            // the measure refuses an entry under what its kind's time asks. Zero until the fourth measure, which sets
            // them all; a row not named costs at most 4 instructions, each such row's reason in the same reading.
            // The scalar functions (`math_float32`, `math_float64`), by core::math_function_t.
            constexpr uint32_t FIXED_MATH_FLOAT32[core::MATH_FUNCTION_COUNT] = {
                0,     // floor
                0,     // ceil
                0,     // trunc
                0,     // round
                0,     // sqrt
                7,     // fract
                7,     // sign
                0,     // radians
                0,     // degrees
                10,    // mod
                10,    // step
                13,    // mix
                14,    // smoothstep
                18,    // sin
                18,    // cos
                19,    // tan
                15,    // asin
                14,    // acos
                13,    // atan
                14,    // exp
                11,    // exp2
                15,    // log
                13,    // log2
                13,    // log10
                15,    // atan2
                22,    // pow
            };
            constexpr uint32_t FIXED_MATH_FLOAT64[core::MATH_FUNCTION_COUNT] = {
                0,     // floor
                0,     // ceil
                0,     // trunc
                0,     // round
                0,     // sqrt
                7,     // fract
                7,     // sign
                0,     // radians
                0,     // degrees
                10,    // mod
                10,    // step
                13,    // mix
                13,    // smoothstep
                27,    // sin
                25,    // cos
                35,    // tan
                24,    // asin
                25,    // acos
                17,    // atan
                12,    // exp
                14,    // exp2
                12,    // log
                13,    // log2
                13,    // log10
                23,    // atan2
                22,    // pow
            };
            // A vector's component-wise functions (`vector_math`, four float32 components at most), by the same.
            constexpr uint32_t FIXED_VECTOR_MATH[core::MATH_FUNCTION_COUNT] = {
                41,    // floor
                42,    // ceil
                42,    // trunc
                41,    // round
                42,    // sqrt
                42,    // fract
                40,    // sign
                41,    // radians
                41,    // degrees
                76,    // mod
                77,    // step
                100,   // mix
                105,   // smoothstep
                75,    // sin
                75,    // cos
                79,    // tan
                65,    // asin
                62,    // acos
                62,    // atan
                72,    // exp
                62,    // exp2
                74,    // log
                60,    // log2
                62,    // log10
                93,    // atan2
                111,   // pow
            };
            // The matrices' and quaternions' functions (`matrix_math`, `matrix_determinant`), by
            // core::matrix_function_t.
            constexpr uint32_t FIXED_MATRIX[core::MATRIX_FUNCTION_COUNT] = {
                8,     // transpose3
                6,     // transpose4
                5,     // determinant3
                5,     // determinant4
                9,     // inverse3
                20,    // inverse4
                9,     // inverse_quaternion
                5,     // translation
                6,     // scaling
                9,     // rotation3
                6,     // rotation4
                41,    // quat_axis_angle
                9,     // conjugate
                48,    // slerp
            };
            // The strings functions (`string_call`), by bytecode::built_in_t: what each costs before its bytes, which
            // their units charge.
            constexpr uint32_t FIXED_STRINGS[bytecode::BUILT_IN_COUNT] = {
                0,     // text
                14,    // contains
                17,    // starts_with
                16,    // ends_with
                18,    // find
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
                26,    // parse_float
            };
            // A dynamic array's other methods (`array_call`), by bytecode::array_method_t, the same way.
            constexpr uint32_t FIXED_ARRAY[bytecode::ARRAY_METHOD_COUNT] = {
                12,    // last
                22,    // remove
                34,    // remove_record
                14,    // clear
                0,     // contains
                9,     // index_of
                0,     // sort
                0,     // reversed
                13,    // swap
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
                case bytecode::opcode_t::fixed_element:
                case bytecode::opcode_t::span_slice:
                    return 3;
                case bytecode::opcode_t::copy_constant:
                case bytecode::opcode_t::zero:
                case bytecode::opcode_t::not_equal_records:
                case bytecode::opcode_t::string_compare:
                case bytecode::opcode_t::fixed_store:
                case bytecode::opcode_t::array_element:
                case bytecode::opcode_t::vector_to_ivector:
                    return 4;
                case bytecode::opcode_t::copy:
                case bytecode::opcode_t::equal_records:
                case bytecode::opcode_t::string_decode:
                case bytecode::opcode_t::string_next:
                case bytecode::opcode_t::move_record:
                case bytecode::opcode_t::fixed_load:
                case bytecode::opcode_t::fixed_swap:
                case bytecode::opcode_t::span_make:
                case bytecode::opcode_t::span_slice_mutable:
                case bytecode::opcode_t::span_element:
                case bytecode::opcode_t::ivector_divide:
                case bytecode::opcode_t::ivector_remainder:
                case bytecode::opcode_t::quaternion_multiply:
                case bytecode::opcode_t::quaternion_rotate:
                case bytecode::opcode_t::matrix_vector:
                case bytecode::opcode_t::matrix_resize:
                case bytecode::opcode_t::function_make_captures:
                case bytecode::opcode_t::call_function:
                    return 5;
                case bytecode::opcode_t::fixed_load_record:
                case bytecode::opcode_t::fixed_store_record:
                case bytecode::opcode_t::matrix_multiply:
                    return 6;
                case bytecode::opcode_t::array_load_record:
                case bytecode::opcode_t::fixed_reversed:
                case bytecode::opcode_t::map_next:
                case bytecode::opcode_t::map_key_at:
                case bytecode::opcode_t::map_value_at:
                case bytecode::opcode_t::fixed_element_mutable:
                case bytecode::opcode_t::span_element_mutable:
                    return 7;
                case bytecode::opcode_t::array_push:
                case bytecode::opcode_t::array_push_record:
                case bytecode::opcode_t::integer_division:
                    return 8;
                case bytecode::opcode_t::array_store:
                case bytecode::opcode_t::array_store_record:
                case bytecode::opcode_t::span_make_mutable:
                case bytecode::opcode_t::vector_divide:
                case bytecode::opcode_t::vector_equal:
                case bytecode::opcode_t::vector_length:
                case bytecode::opcode_t::call:
                case bytecode::opcode_t::member_call:
                    return 9;
                case bytecode::opcode_t::array_pop:
                case bytecode::opcode_t::array_pop_record:
                case bytecode::opcode_t::array_insert:
                case bytecode::opcode_t::array_insert_record:
                    return 11;
                case bytecode::opcode_t::array_element_mutable:
                    return 13;
                case bytecode::opcode_t::remainder_float32:
                case bytecode::opcode_t::make_case:
                case bytecode::opcode_t::unpack_case:
                    return 14;
                case bytecode::opcode_t::map_value_element:
                case bytecode::opcode_t::vector_cross:
                case bytecode::opcode_t::vector_dot:
                case bytecode::opcode_t::member_call_mutable:
                    return 16;
                case bytecode::opcode_t::map_value_element_mutable:
                case bytecode::opcode_t::vector_normalize:
                    return 18;
                case bytecode::opcode_t::map_own:
                case bytecode::opcode_t::map_value_store:
                case bytecode::opcode_t::vector_distance:
                    return 20;
                case bytecode::opcode_t::map_value_at_record:
                    return 25;
                case bytecode::opcode_t::map_contains:
                case bytecode::opcode_t::map_key_at_record:
                    return 28;
                case bytecode::opcode_t::map_find:
                    return 29;
                case bytecode::opcode_t::map_lookup:
                    return 40;
                case bytecode::opcode_t::map_insert:
                    return 50;
                case bytecode::opcode_t::map_remove:
                    return 51;
                case bytecode::opcode_t::remainder_float64:
                    return 2364;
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
            [[nodiscard]] ran_t run(context_t *context, const bytecode::verified_program_t *program, uint32_t function, core::view_t<const uint64_t> arguments, uint64_t *results, const allocator_t *run_allocator = nullptr);
            void release_area(const context_t *context, uint32_t record, uint8_t *area);
            uint32_t call_offset(const context_t *context, uint32_t frame);
            trap_place_t trap_place(const context_t *context);
        } // namespace compile_time
    } // namespace vm
} // namespace pyco_script
