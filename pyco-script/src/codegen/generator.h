#pragma once
// codegen/generator.h - the seams between codegen's files, which no other module sees: one function's state as it is
// generated, and what each file gives the others.
//
//   selection.cpp   the lookup from the IR's operations to the table's rows, free conversions, immediates' fits, and
//                   each instruction's selection, which the plan and the emission share
//   allocation.cpp  the layout, the plan of each operand (a register, an immediate, or a constant loaded into one),
//                   positions, live ranges with holes (R15), and the linear scan
//   emission.cpp    the code: instructions, edges' parallel moves and stubs, terminators, and a note of what each
//                   emitted instruction reads and writes, for the check
//   check.cpp       R5's structural check over the emitted code (07-2's AQ3)
//   codegen.cpp     generate(): every function in turn, the limits, and the program

#include "codegen.h"

namespace pyco_script
{
    namespace codegen
    {
        constexpr uint32_t _NONE = UINT32_MAX;
        // An operand an instruction's form takes as an immediate, so it needs no register.
        constexpr uint32_t _IMMEDIATE = UINT32_MAX - 1;
        // The registers values may have, r0-r254 (R2, R13): the temporary is one past the highest used.
        constexpr uint32_t _VALUE_REGISTERS = bytecode::VALUE_REGISTERS_MAXIMUM;

        // ---- selection (selection.cpp) ------------------------------------------------------------------------------

        // How an instruction is selected.
        enum class _shape_t : uint32_t
        {
            row = 0,   // one row, its operands in order or swapped
            immediate, // `add_immediate` or `subtract_immediate`: the operand at `immediate_slot` is the immediate
            free,      // a free conversion: a move, or nothing when its result shares its operand's register
            fused,     // a comparison fused into its block's branch, emitted there
            step,
            call,
        };

        struct _selection_t
        {
            _shape_t shape;
            bytecode::opcode_t opcode;
            bool swapped;
            uint32_t immediate_slot; // the operand that is the immediate, or _NONE
            uint32_t immediate;      // its 32 bits
        };

        // A fused or plain branch's form, for the sense the emission wants: jump when the condition holds, or when it
        // fails. A fused comparison reads `left` and `right`, `right` an immediate when `immediate` says so.
        struct _branch_form_t
        {
            bytecode::opcode_t opcode;
            uint32_t left;  // a value
            uint32_t right; // a value, or _NONE for a bool branch and for an immediate
            bool immediate;
            uint32_t bits; // the immediate's 16 bits, b low
        };

        // The selection context: the lookup's cache, filled on first use.
        struct _lookup_t
        {
            core::array_t<uint16_t> rows; // (operation, operand type, result type) to the row's index plus 2: 1 is none
        };

        bool _lookup_row(_lookup_t *lookup, ir::opcode_t opcode, ir::type_t operand, ir::type_t result, bytecode::opcode_t *row, bool *swapped, bool *refused);
        // The row of a fused branch's comparison: `evaluation` (equal to greater_equal) on `type`, as `format`.
        bool _branch_row(bytecode::format_t format, core::operation_t evaluation, ir::type_t type, bytecode::opcode_t *row);
        // Whether a constant's canonical bits come from a 32-bit word by the type's extension (R2), and the word.
        bool _fits_word(ir::type_t type, uint64_t bits, uint32_t *word);
        // Whether they come from 16 bits by the class's extension: a branch_short immediate.
        bool _fits_short(ir::type_t type, uint64_t bits, uint32_t *short_bits);

        // ---- one function's state -----------------------------------------------------------------------------------

        // A live range, half-open over the layout's positions (R15): a value's ranges are a list in order from its
        // first, holes between them. An operand's range ends at the instruction that reads it last, so a result there
        // may take its register, and a value live out of a block reaches the next block's start.
        struct _range_t
        {
            uint32_t from;
            uint32_t to;
            uint32_t next;  // the value's next range, or _NONE
            uint32_t value; // whose range it is
        };

        // A constant loaded into a register of its own: before the one use it serves, or, hoisted, on the edges
        // entering a loop's header from outside it, for every use of the constant in that loop (R2, AQ4).
        struct _load_t
        {
            uint32_t constant; // the IR constant value
            uint32_t loop;     // the loop region it is hoisted before, or _NONE: loaded right before `use`
            uint32_t use;      // the instruction it is loaded for, when not hoisted
        };

        // An emitted instruction's note for the check: the registers it reads, with the IR value each must hold, and
        // the registers it writes, with the value each then holds. A call makes every register from its window up
        // unknown before its results are written.
        struct _holding_t
        {
            uint32_t register_index;
            uint32_t value;
        };

        struct _note_t
        {
            uint32_t offset;
            uint32_t first_read;
            uint32_t read_count;
            uint32_t first_write;
            uint32_t write_count;
            uint32_t clobber; // the first register a call's callee may write, or _NONE
        };

        // A branch's offset or a table's entry still to be resolved, to a label: a block's index, or past the blocks a
        // stub's.
        struct _fixup_t
        {
            uint32_t at; // the instruction's offset
            uint32_t label;
        };

        struct _switch_t
        {
            uint32_t at; // the `jump_table` instruction's offset
            uint64_t low;
            uint32_t first_entry; // in `table_labels`
            uint32_t entry_count;
            uint32_t default_label;
        };

        // A stub: an edge's moves on their own, after the function's blocks, then a jump to the edge's target.
        struct _stub_t
        {
            uint32_t block; // the block whose terminator's edge it is
            uint32_t edge;  // the edge's index in the function's edges
        };

        // The renames of a control edge whose arguments share their parameters' registers, so no instruction moves
        // them: on the transfer from the emitted instruction at `at` to the label's offset, each register's holding
        // becomes its parameter (AQ3).
        struct _rename_t
        {
            uint32_t at;
            uint32_t label;
            uint32_t first; // in `rename_pairs`
            uint32_t count;
        };

        struct _moves_t;

        struct _function_state_t
        {
            const allocator_t *allocator;
            const ir::program_t *ir;
            const ir::function_t *function;
            uint32_t index;
            _lookup_t *lookup;
            bytecode::builder_t *builder;
            core::string_builder_t *message;
            bool refused;
            bool hoisting; // the first allocation hoists every loaded constant; the second loads each at its use (AQ4)

            // The layout: the blocks in a reverse postorder, successors in their edges' order (R5), each loop whole at
            // its header's place (R15).
            core::array_t<uint32_t> order;
            core::array_t<uint32_t> rank; // a block's place in `order`
            core::array_t<uint32_t> stack;
            core::array_t<uint32_t> innermost_loop; // a block's innermost loop region, or _NONE; a loop's, its parent's
            core::array_t<uint32_t> list_first;     // the layout's items under a loop, or past the regions the function
            core::array_t<uint32_t> list_last;
            core::array_t<uint32_t> item_next; // an item: a block, or past the blocks a loop at its header's place
            // Positions: a block's start and each instruction, two apart, so the odd one before an instruction is a
            // constant's load and the odd one before a loop's header its hoisted constants'.
            core::array_t<uint32_t> block_start;
            core::array_t<uint32_t> position;
            // Selection.
            core::array_t<uint32_t> uses;  // a value's uses: operands and edges' arguments
            core::array_t<uint8_t> fused;  // an instruction fused into its block's branch
            core::array_t<uint32_t> feeds; // an operand's register's value, an IR value or a load's, or _IMMEDIATE
            // Loops.
            core::array_t<uint32_t> region_last;    // a region's last position, its blocks' terminators' latest
            core::array_t<uint32_t> outermost_loop; // a block's outermost loop region, or _NONE
            core::array_t<uint32_t> loops;          // the loop regions, by their headers' positions
            core::array_t<uint32_t> header_loop;    // the loop region a block heads, or _NONE
            // Loads, each a value past the IR's.
            core::array_t<_load_t> loads;
            core::hash_map_t<uint64_t, uint32_t> hoisted; // (constant, loop) to its load
            core::array_t<uint32_t> loop_loads;           // a loop's first hoisted load, linked by `next_loop_load`
            core::array_t<uint32_t> next_loop_load;
            // Live ranges, for the IR's values and then the loads', from one backward pass over the layout (R15).
            core::array_t<_range_t> ranges;
            core::array_t<uint32_t> first_range; // a value's, or _NONE: a fused comparison's result has none
            core::array_t<uint8_t> live;         // the pass's working set, by value, its values in `live_values`
            core::array_t<uint32_t> live_values;
            core::array_t<uint32_t> live_place; // a value's place in `live_values`
            core::array_t<uint32_t> live_in;    // the blocks' live-in sets, one after another
            core::array_t<uint32_t> live_in_first;
            core::array_t<uint32_t> live_in_count;
            // Registers.
            core::array_t<uint32_t> registers;
            core::array_t<uint32_t> hints;    // a value whose register a value would take, or _NONE
            core::array_t<uint32_t> windows;  // a call's window's first register
            core::array_t<uint32_t> starting; // the first range starting at each position, linked by `next_start`
            core::array_t<uint32_t> next_start;
            core::array_t<uint32_t> ending; // the first range ending at each position, linked by `next_end`
            core::array_t<uint32_t> next_end;
            uint32_t highest;         // the highest register used, a call's window over its counts, or _NONE
            uint32_t positions;       // one past the last position
            bool temporary_used;      // a parallel move's cycle needed the temporary
            uint32_t temporary;       // the temporary's register
            bool out_of_registers;    // the allocation needed a register past r254
            bool live_past_registers; // more IR values than r0-r254 live at a block's start: E9909 whatever is hoisted

            // Emission.
            core::array_t<uint32_t> labels; // a label's offset
            core::array_t<_fixup_t> fixups;
            core::array_t<uint32_t> table_labels;
            core::array_t<_switch_t> switches;
            core::array_t<_stub_t> stubs;
            core::array_t<uint32_t> edge_stub; // an edge's stub's label, or _NONE when it goes straight to its target
            core::array_t<_rename_t> renames;
            core::array_t<_holding_t> rename_pairs;
            core::array_t<int32_t> table_offsets;
            _moves_t *moves; // one parallel move's scratch, from `allocator`
            core::array_t<_note_t> notes;
            core::array_t<_holding_t> note_reads;
            core::array_t<_holding_t> note_writes;
            core::array_t<uint32_t> aliases; // a value whose register a free conversion's result shares, or itself
            uint32_t frame_size;
            uint32_t memory_size; // the frame's memory, bytes: its slots laid out (plans/005-data 01 R17)
            bool limited;         // the builder limited the function's code (E9912)

            // The check's scratch.
            core::array_t<bytecode::instruction_t> decoded;
            core::array_t<uint32_t> decoded_offsets;
            core::array_t<uint32_t> leaders;
            core::array_t<uint32_t> holdings;
            core::array_t<uint32_t> state;
            core::array_t<uint8_t> reached;
            core::array_t<uint32_t> rename_at; // an offset's first rename
        };

        // One function's state, every array empty and from `allocator`, and its release (codegen.cpp). generate() runs
        // each function through it, and the codegen suite's check case drives one through the same steps.
        _function_state_t _make_state(const allocator_t *allocator, uint64_t map_seed);
        void _destroy_state(_function_state_t *state);

        bool _value_is_constant(const _function_state_t *state, uint32_t value);
        uint32_t _value_count(const _function_state_t *state); // the IR's values and the loads
        _selection_t _select(_function_state_t *state, uint32_t instruction);
        // The form of a block's branch: its fused comparison's, or a bool branch's, jumping when it holds or fails.
        _branch_form_t _branch_form(_function_state_t *state, uint32_t terminator, bool when_holds);

        // Whether a `switch` is a jump table: its cases dense, at most four entries for each, the table from the
        // lowest case's bits (R4). A defer chain's codes, 0, 1, 2 + 2k and 3 + 2k, always are.
        bool _switch_is_dense(const _function_state_t *state, uint32_t terminator, uint64_t *low, uint32_t *count);

        // ---- allocation (allocation.cpp) ----------------------------------------------------------------------------

        // Lays the function out, plans its operands and allocates its registers, hoisting constants or not as
        // `state->hoisting` says. False when an allocator refused; `out_of_registers` says the allocation needed r255
        // or past it, and `live_past_registers` that it would however the constants were loaded.
        [[nodiscard]] bool _allocate(_function_state_t *state);

        // ---- emission (emission.cpp) --------------------------------------------------------------------------------

        // Emits the allocated function into the builder's open function. False when an allocator refused or the
        // builder limited it (`state->limited`).
        [[nodiscard]] bool _emit(_function_state_t *state);
        // The scratch a parallel move needs, made once for a whole program.
        _moves_t *_make_moves(const allocator_t *allocator);
        void _destroy_moves(const allocator_t *allocator, _moves_t *moves);

        // ---- the check (check.cpp) ----------------------------------------------------------------------------------

        // R5's structural check of the emitted function (AQ3): held, violated with its text in `state->message`, or
        // refused.
        [[nodiscard]] ir::verified_t _check(_function_state_t *state);

        template <typename T>
        bool _fill(core::array_t<T> *array, uint32_t count, const T &value)
        {
            if (!core::resize(array, count))
            {
                return false;
            }
            for (uint32_t index = 0; index < count; index++)
            {
                array->data[index] = value;
            }
            return true;
        }
    } // namespace codegen
} // namespace pyco_script
