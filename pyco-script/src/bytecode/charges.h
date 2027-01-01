#pragma once
// bytecode/charges.h - what a constant's work is charged, in steps (18; plans/006-abstraction 04 R24, R30), as data the
// library reads (plans/007-boundary 06 G11): recording the figures again changes charges.cpp's one table and no code,
// so the program that was timed is the program recorded. No other object holds a figure of it.
//
// A step is an instruction executed. A charge is what an operation costs besides: a fixed one, by the row and the
// operand that selects its work, and one by each unit of work that grows with a run's data, at the unit's rate. So a
// run's steps bound its time whatever its work. The first two are summed ahead of a run, over each straight stretch of
// a program's code (06 G5, `verified_program_t`); the charging VM charges the third as a run comes to it.

#include "bytecode.h"

#include <pyco-script/src/core/math.h>

namespace pyco_script
{
    namespace bytecode
    {
        // The rows of 8 and 16 bits (plans/008-speed 01 L1), one after another in the opcode table, each with four
        // entries of `CHARGES.narrow`, by the type it names: int8, int16, uint8, uint16.
        constexpr uint32_t NARROW_ROWS = static_cast<uint32_t>(opcode_t::shift_right_narrow) - static_cast<uint32_t>(opcode_t::add_narrow) + 1;
        constexpr uint32_t NARROW_ENTRIES = 4 * NARROW_ROWS;
        static_assert(NARROW_ROWS == 16, "the narrow rows stand together, `add_narrow` first and `shift_right_narrow` last");

        constexpr uint32_t narrow_entry(opcode_t row, type_t type)
        {
            return 4 * (static_cast<uint32_t>(row) - static_cast<uint32_t>(opcode_t::add_narrow)) + (is_signed(type) ? 0u : 2u) + (type == type_t::int16 || type == type_t::uint16 ? 1u : 0u);
        }

        struct charges_t
        {
            // The fixed charges (R30), in steps: a row whose own work costs more than 2 instructions at its worst
            // argument, by the kind that measures it, pays ceil(cost / instruction) - 1 beside its instruction's one,
            // by every operand that selects the work (AQ660; past 4 until then, and eight such rows a turn took longer
            // than the step limit allows). The measure refuses an entry under what its kind's time asks. A row no kind
            // measures costs at most 2, each such row's reason in tools/constant_rows.inc beside the kinds. A row's
            // cost is its time in a chain of itself, each on the last one's result, where that is the longer.
            //
            // By its opcode alone: none but where 006-04-3's reading names its kind. A call's covers its return's work
            // too, since each frame's return pairs with its call; a lookup's is every row that hashes a key and probes
            // for it but the insert, `map_find`'s a key's of a map's equality too (AQ517); an `equal_records`' is each
            // record pair's of a search as well.
            uint32_t rows[PYCO_SCRIPT_COUNT_OF(_PAGES)];
            uint32_t narrow[NARROW_ENTRIES];                  // a row of 8 and 16 bits, by narrow_entry
            uint32_t math_float32[core::MATH_FUNCTION_COUNT]; // `math_float32`, by core::math_function_t
            uint32_t math_float64[core::MATH_FUNCTION_COUNT]; // `math_float64`, the same way
            uint32_t vector_math[core::MATH_FUNCTION_COUNT];  // `vector_math`, the same way
            uint32_t matrix[core::MATRIX_FUNCTION_COUNT];     // `matrix_math` and `matrix_determinant`
            uint32_t strings[BUILT_IN_COUNT];                 // `string_call`, by built_in_t: before its bytes' units
            uint32_t array[ARRAY_METHOD_COUNT];               // `array_call`, by array_method_t, the same way

            // R24's rates (R27): each unit's cost in steps, as a numerator over 1024. An operation's units, summed over
            // its whole work (a lookup's probes, a walk's pairs), cost floor(units x rate / 1024) steps besides the
            // instruction's own (R26). The auditor rules them with the step limit and the depth (compile_time.h's STEPS
            // and DEPTH).
            uint32_t byte;          // a byte copied, made, moved, compared or hashed
            uint32_t room_byte;     // a byte of room `reserve` takes
            uint32_t searched_byte; // a byte of a search's text or pattern (find_bytes)
            uint32_t written_byte;  // a byte a text form writes
            uint32_t piece;         // a piece `split` finds, empty or not: its search begun, twice, and its place
            // An element retained or released, a part joined, or a fixed array's element compared in a search.
            uint32_t element;
            uint32_t entry;      // a map's entry copied or rehashed
            uint32_t probe;      // a map's slot probed
            uint32_t dead_entry; // a removed entry a walk passes
            uint32_t frame_word; // a word of a callee's counted run
            // Units the auditor's premises found apart (R28's measure kinds): an element moved by a copy of its own
            // (`reversed`, `sort_by`'s order); a block made (R30), every allocation of a run's storage, a string's, an
            // array's, a map's, an interface value's or a scratch's, new or grown, counted by the allocator and charged
            // where the count is next held to its budget; a byte exchanged one at a time.
            uint32_t moved_element;
            // A number that a row over a whole array adds or compares (008/06 W13): each component of an integer
            // element, since a sum whose parts could pass their type goes one by one, and a float's element whole,
            // whose components go side by side. A fill is charged by its bytes alone.
            uint32_t whole_number;
            uint32_t block_made;
            uint32_t swapped_byte; // a byte exchanged by `swap` or an in-place reversal
            // The units AQ510 found charged at another's rate or not at all: a byte a parse, `trim`, `from_bytes` or a
            // case's change reads one at a time with work of its own; a binary place of a float's exact expansion (its
            // exponent's size and its mantissa's 64), which a precision's text form and a decimal near a halfway point
            // work within.
            uint32_t scanned_byte;
            uint32_t exact_place;
            // The units AQ517 found, work that follows a type's shape or a pair's own cost: two scalars compared by a
            // search or a sort, past the step R33 counts them; a turn of an equality walk, a field, an element or a
            // record; a turn of a struct key's walk, hashed or compared; and a turn of a counting walk, a field passed
            // as a record's strings and arrays are retained or released.
            uint32_t pair;
            uint32_t visit;
            uint32_t key_visit;
            uint32_t counted_visit;
            // A page of a large block read that the run hasn't read lately (plans/007-boundary 06 G7): what a read
            // costs that the near caches don't hold, by one in 2^28 bytes. In a block just past FAR_BLOCK it is about
            // twice what a read costs there, which errs on the side of the budget.
            uint32_t far_page;
            // A call of a host's function past its row's step (06 G9): what the library does around it, by a function
            // that does nothing; what crosses it is charged by its bytes.
            uint32_t host_called;
            // An entry of a host's past the call it is charged (06 B5, AQ786): what the library does around it, by a
            // function that does nothing. A batch has one for all its elements.
            uint32_t host_entered;
        };

        extern const charges_t CHARGES;

        // The entry of CHARGES that is the fixed charge of the instruction of `opcode` whose first word is at `code`,
        // by the operand that selects its work, which the verifier holds in its table's range by the row's format.
        // Null for `extended`, the first word of an instruction whose own opcode is the page's.
        const uint32_t *fixed_charge(opcode_t opcode, const uint32_t *code);
        // Whether a run held to a work budget can end at a row that has no trap of its own (plans/007-boundary 06 B6):
        // one whose work follows its data, and an entry's return. Such a row has a place in the debug info of a program
        // compiled for it; every row that traps has one anyway.
        bool ends_by_work(opcode_t opcode);
        // The same of the instruction whose first word is at `code`, one of two words at most (R5).
        bool ends_by_work_at(const uint32_t *code);
        // What that instruction costs before its data's units: the one step an instruction is, and its fixed charge.
        inline uint32_t instruction_steps(opcode_t opcode, const uint32_t *code)
        {
            const uint32_t *fixed = fixed_charge(opcode, code);
            return fixed == nullptr ? 0 : 1 + *fixed;
        }

        // An operation's `units` at `per_1024` steps a 1024 of them: floor(units x per_1024 / 1024), exactly, and the
        // most a count holds where that passes it, so a charge past every budget traps rather than wraps. Two counts
        // under 2^32 need no test of their product, which a rate read from the table would pay for with a division.
        constexpr uint64_t steps_of(uint64_t units, uint64_t per_1024)
        {
            if (units <= UINT32_MAX && per_1024 <= UINT32_MAX) [[likely]]
            {
                return units * per_1024 / 1024;
            }
            uint64_t whole = units / 1024;
            if (per_1024 != 0 && whole > UINT64_MAX / per_1024)
            {
                return UINT64_MAX;
            }
            return whole * per_1024 + (units % 1024) * per_1024 / 1024;
        }

        // `units` at `per_1024`, in 1024ths of a step, the most a count holds where that passes it, by the same quick
        // way.
        constexpr uint64_t saturated_product(uint64_t units, uint64_t per_1024)
        {
            if (units <= UINT32_MAX && per_1024 <= UINT32_MAX) [[likely]]
            {
                return units * per_1024;
            }
            return per_1024 != 0 && units > UINT64_MAX / per_1024 ? UINT64_MAX : units * per_1024;
        }

        // A sum of two counts, the most a count holds where it passes it, so a charge past every budget traps rather
        // than wraps.
        constexpr uint64_t saturated_sum(uint64_t count, uint64_t added)
        {
            return added > UINT64_MAX - count ? UINT64_MAX : count + added;
        }

        // The steps an operation's running count of one unit owes for `units` more, `counted` before them: the steps
        // its sum makes whole, so a count charged as it goes pays floor(sum x rate / 1024) at its end, as one charge of
        // its whole would (R26 (b)). Adds the units to `counted`.
        constexpr uint64_t steps_added(uint64_t *counted, uint64_t units, uint64_t per_1024)
        {
            uint64_t before = *counted;
            *counted = saturated_sum(before, units);
            return steps_of(*counted, per_1024) - steps_of(before, per_1024);
        }
    } // namespace bytecode
} // namespace pyco_script
