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
            immediate, // `add_immediate` and its like: the operand at `immediate_slot` is the immediate
            free,      // a free conversion: a move, or nothing when its result shares its operand's register
            fused,     // a comparison fused into its block's branch, emitted there
            step,
            call,
            memory, // a slot operation (plans/005-data 01 R17), emitted by its form
            coded,  // 21's coded rows (plans/005-data 09 R17): `immediate` a math_float row's function, or an
                    // integer_division's function and, above it, its kind; every operand in a register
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

        // What a register of an allocated value past the IR's holds (plans/005-data 01 R17): a constant loaded for its
        // uses, a memory slot's reference taken for the one instruction that reads it, a struct parameter's or
        // result's address, in its window register from the entry on, or a program constant's read-only reference,
        // `constant_address`, loaded and hoisted as a constant is (plans/005-data 06 R41); a field's of one is a
        // reference of the first kind, made from it.
        enum class _load_kind_t : uint32_t
        {
            constant = 0,
            address,
            parameter,
            constant_address,
            // An element slot's address (plans/005-data 06 R4, R43), written by its `element_reference` row and read by
            // its accesses until its last, never hoisted and never past its binding's region.
            element,
        };

        // A constant loaded into a register of its own: before the one use it serves, or, hoisted, on the edges
        // entering a loop's header from outside it, for every use of the constant in that loop (R2, AQ4). A memory
        // slot's reference, and a field's, is loaded as a constant is, right before its use, or hoisted where every
        // round uses it (plans/008-speed 01 B); a parameter's address is no load at all.
        struct _load_t
        {
            uint32_t constant; // the IR constant value; for an address, its access, or _NONE for its slot's whole; for a
                               // constant's, its bytecode index
            uint32_t loop;     // the loop region it is hoisted before, or _NONE: loaded right before `use`
            uint32_t use;      // the instruction it is loaded for, when not hoisted
            _load_kind_t kind;
            uint32_t slot; // the IR slot an address's is
            uint32_t steps; // of its access's path, those that an address makes: `_made_access`'s
            // For an address, the load that holds the address its path begins at: a constant's own always, or, hoisted,
            // its slot's, or that of the field made last of the slot's (`_share_addresses`); or _NONE, where it begins
            // at a parameter's address or makes its slot's own in its register.
            uint32_t base;
        };

        // A set of registers.
        struct _registers_t
        {
            uint64_t used[4];
        };

        inline bool _is_free(const _registers_t *registers, uint32_t index)
        {
            return (registers->used[index / 64] & (1ull << (index % 64))) == 0;
        }

        inline void _take(_registers_t *registers, uint32_t index)
        {
            registers->used[index / 64] |= 1ull << (index % 64);
        }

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
        // becomes its parameter (AQ3). On the way into a header's rows written again (`_turned`), which have no label,
        // `label` is _NONE and `offset` where they begin.
        struct _rename_t
        {
            uint32_t at;
            uint32_t label;
            uint32_t offset;
            uint32_t first; // in `rename_pairs`
            uint32_t count;
        };

        // A target a function's references are of, past its slots, as the verifier interns it (`_intern_target`, plans/
        // 005-data 01 R22a, 006/05 AQ622): what its root is reached by (`base`), its offset there and its record,
        // marked within an optional a writable reference reached; `next`, another record at the same base and offset.
        struct _target_t
        {
            uint32_t base;
            uint32_t offset;
            uint32_t record;
            uint32_t next;
        };

        // A place a reference is taken of: its target (a slot's index, or past them one of the function's `targets`),
        // that target's base, offset and record as `_target_t` holds them, and whether it is reached for writing.
        struct _place_t
        {
            uint32_t target;
            uint32_t base;
            uint32_t offset;
            uint32_t record;
            bool writable;
        };

        struct _moves_t;

        // A counted frame slot let go of (07-8): after the row of `instruction`, or before it where it leads a block.
        struct _release_t
        {
            uint32_t instruction;
            uint32_t frame; // its place among the frame's counted slots
            bool leads;
        };

        // What an access is to its counted slot: the last of its value, and one that leaves it held for a row that can
        // tell.
        constexpr uint8_t _ENDS_VALUE = 1;
        constexpr uint8_t _ENDS_HELD = 2;

        // The slots a way lets go of as it begins, at most: a way that reads nothing of what was bound before it lets
        // go of it at once, and the rows of many ways beside many slots stay linear in the ways.
        constexpr uint32_t _WAY_RELEASES = 8;

        // R7's tests in existing rows (expansion.cpp, plans/005-data 04 R16): whether a function holds one, and a copy
        // of it with each rewritten, from `allocator`, which ir::_destroy_body frees. False when an allocator refused.
        bool _has_tests(const ir::function_t *function);
        [[nodiscard]] bool _expand_tests(const allocator_t *allocator, const ir::function_t *function, ir::function_t *expanded);

        // What an IR operation does to the memory slots its accesses name, for the entry's zeroing (plans/005-data 06
        // R41): a closed table with every operation listed, which a case holds to operations.inc; `unlisted`, an
        // operation with no entry, is taken to write every slot it names. `_counted_slots` drops a `zero` on its word,
        // so an effect weaker than the operation's is a miscompile, never a cost (AQ291: a map's key read out as
        // `reads` kept a slot's bit clear and dropped the zero of the slot sharing it); it asserts every whole write
        // the IR's verifier counts (ir::writes_slot_whole) to be a write or a zeroing here.
        // - none: it names no slot; reads: it reads each; writes_first: it writes its first and reads the rest;
        // - writes_all: it may write each (a call's, a store's, an array's or a fixed array's change);
        // - zeroes: a whole slot's `zero` leaves it zero, a field's writes it; moves: it writes its first, and its
        //   second, when whole, is left zero (05's R3).
        enum class _slot_effect_t : uint8_t
        {
            unlisted,
            none,
            reads,
            writes_first,
            writes_all,
            zeroes,
            moves,
            binds, // an element's reference: its first access an element slot bound, its second the array, made its
                   // own when it binds for writing, so taken as written (R43)
        };
        _slot_effect_t _slot_effect(ir::opcode_t opcode);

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
            bool faulted; // emission broke a rule of its own, which `message` says (AQ101)
            // The IR instruction being emitted, or _NONE between them, and its rows so far: all of them, and those that
            // retain a place's bytes or move from one (AQ214's hold of `retained_of` against the IR's `touch_of`).
            uint32_t emitting;
            uint32_t emitting_rows;
            uint32_t emitting_kept;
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
            // The entry's zeroing (R41): at the optimized level, a whole counted slot's `zero` that the frame's entry
            // zeroing already did on every path, which emits nothing; the data-flow's bits, a block's words in turn.
            bool drops_entry_zeros;
            core::array_t<uint8_t> dropped;
            core::array_t<uint64_t> unzeroed;
            // The counted slots let go of (plans/007-boundary 07-8): each block's bits at its start, a frame slot of
            // the run live, or `quiet`, written whole or its frame left before a row that could tell it is still held;
            // each access's ends of its slot (`_ENDS_VALUE`, `_ENDS_HELD`); and the releases, in the rows' order.
            core::array_t<uint64_t> counted_live;
            core::array_t<uint64_t> counted_quiet;
            // The slots each block may let go of as it begins, where the ways of a region that reads them meet; and
            // whether it is one of the ways a branch or a switch goes, which may let go of any, WAY_RELEASES at most.
            core::array_t<uint64_t> counted_meets;
            core::array_t<uint8_t> begins_way;
            core::array_t<uint32_t> slot_root; // an element's, a span's or a function value's slot: what it is made of
            core::array_t<uint8_t> access_ends;
            core::array_t<_release_t> releases;
            uint32_t release_next; // the emission's place in `releases`
            core::array_t<uint32_t> quiet_words; // `_counted_lives`' scratch: the words with a bit set since the last cleared
            // Constants read in place (R41, plans/006-abstraction 05 R16), at the optimized level: an IR temporary
            // written once, whole, by a `copy_constant` of a constant with a place, and then only read, is no frame
            // slot, its `copy_constant` emits nothing and each read takes the constant's `constant_address`. A
            // temporary's bytecode constant, or _NONE; the pass's scratch, a temporary's writer, its one
            // `copy_constant`.
            bool reads_constants_in_place;
            core::array_t<uint32_t> slot_constant;
            core::array_t<uint32_t> constant_writer;
            // Each slot: the binding of a case's payload that only loads of scalars read, so no address of it is made
            // and each load asks the enum's tag by itself (plans/008-speed 02 S15), or _NONE.
            core::array_t<uint32_t> slot_case;
            core::array_t<uint32_t> feeds; // an operand's register's value, an IR value or a load's, or _IMMEDIATE
            // Loops.
            core::array_t<uint32_t> region_last;    // a region's last position, its blocks' terminators' latest
            core::array_t<uint32_t> outermost_loop; // a block's outermost loop region, or _NONE
            core::array_t<uint32_t> loops;          // the loop regions, by their headers' positions
            core::array_t<uint32_t> header_loop;    // the loop region a block heads, or _NONE
            // Loads, each a value past the IR's.
            core::array_t<_load_t> loads;
            core::hash_map_t<uint64_t, uint32_t> hoisted; // (constant, loop) to its load
            // The addresses hoisted (plans/008-speed 01 B): a path's number, a slot's own by its bytecode slot or its
            // constant and a field's by its struct's number and its index; and which blocks every round of their
            // innermost loop passes, worked out from which blocks and loops come back to a loop's header, and how far
            // an edge of a loop has reached over the blocks after it.
            core::hash_map_t<uint64_t, uint32_t> path_numbers;
            core::array_t<uint8_t> comes_back;
            core::array_t<uint8_t> loop_comes_back;
            core::array_t<uint8_t> every_round;
            core::array_t<uint32_t> reached_over;
            // A loop is written for its rounds (plans/008-speed 01) in the optimized form alone: an address taken in
            // every round once before it, a counted round in one row, and a jump back to a header that ends in a
            // branch as that header's rows again. Every limit is the plain form's (AQ136), and a constant is worked
            // out at O0, so neither counts by them. The words that headers written again may still take, so that no
            // function passes E9912's that would not without them; and each block's words where it may be one, or 0.
            bool shapes_loops;
            placing_t placing; // `cheaper`, or a test's (`options_t`)
            uint64_t words_left;
            core::array_t<uint32_t> again_words;
            uint32_t round; // the add of the block being emitted that its terminator's round takes in, or _NONE (008/01 C1)
            // Each block's round, known before the first is emitted, and each hoisted load that nothing reads by then:
            // a constant whose every reader is an add that a round takes in (008/02-1).
            core::array_t<uint32_t> rounds;
            // What each value's bits are known to be (`_find_sets`, 008/04 U13), as bytecode::type_set_t; and the adds
            // of counted loops' counters, each one more than what is below an int, by instruction.
            core::array_t<uint8_t> sets;
            core::array_t<uint8_t> counts;
            core::array_t<uint8_t> unread;
            core::array_t<uint8_t> lets_go; // each block that lets go of a slot before its first row
            // Each of the IR function's inlined calls by its number among the bytecode's (03 T3), the one whose rows
            // are emitted, and the `call_inlined` that a next one joins (T19), its offset, or _NONE.
            core::array_t<uint32_t> inlined_calls;
            uint32_t inlined;
            uint32_t joined;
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
            // The values of an optimized function placed in two parts (plans/008-speed 01 D1): whether each is placed
            // first; how many calls stand before each position; a range's next one placed first in its register; the
            // register each of the rest is wanted in, or _NONE; and the registers of a loop's header's parameters.
            core::array_t<uint8_t> placed_first;
            core::array_t<uint32_t> calls_to;
            core::array_t<uint32_t> next_on_register;
            core::array_t<uint32_t> wanted;
            // What the scan in one part gave, while the one in two is made and their moves are compared (AQ811).
            core::array_t<uint32_t> whole_registers;
            core::array_t<uint32_t> whole_windows;
            core::array_t<_registers_t> header_registers;
            // For each edge of a branch that a way back's moves stand before (plans/008-speed 01 D2), that way back,
            // itself or the other edge; or _NONE.
            core::array_t<uint32_t> edge_sunk;
            core::array_t<uint32_t> starting; // the first range starting at each position, linked by `next_start`
            core::array_t<uint32_t> next_start;
            core::array_t<uint32_t> ending; // the first range ending at each position, linked by `next_end`
            core::array_t<uint32_t> next_end;
            uint32_t highest;         // the highest register used, a call's window over its counts, or _NONE
            uint32_t positions;       // one past the last position
            bool temporary_used;      // a parallel move's cycle needed the temporary
            uint32_t temporary;       // the temporary's register
            bool out_of_registers;    // the allocation needed a register past r254
            bool registers_bounded;   // a plain form whose register bound fits: its registers are not allocated (AQ136)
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

            // Slots (plans/005-data 01 R17, R19): each IR local and temporary given a frame slot by its live interval,
            // one free list for each record, so two structs live at once never share one, and a struct parameter's
            // or result's slot its address in its window register.
            core::array_t<uint32_t> access_feeds;   // an access's reference or address value, or _NONE for a frame field
            core::array_t<uint32_t> slot_bytecode;  // an IR slot's index among the bytecode's slots, or _NONE
            core::array_t<uint32_t> slot_offset;    // a memory slot's byte offset in the frame's memory
            core::array_t<uint32_t> slot_address;   // a parameter's or result's slot's address value, or _NONE
            core::array_t<uint32_t> slot_first;     // an IR slot's interval over the layout's positions
            core::array_t<uint32_t> slot_last;
            core::array_t<uint32_t> slot_starting;  // the first IR slot whose interval starts at each position
            core::array_t<uint32_t> slot_next;
            core::array_t<uint32_t> frame_slots;    // each frame slot's record, in the order the scan made them
            core::array_t<uint32_t> frame_offsets;  // each frame slot's byte offset, increasing
            core::array_t<uint32_t> frame_types;    // each frame slot's IR struct type, for its layout
            core::array_t<uint32_t> slot_ending;    // the first IR slot whose interval ends at each position
            core::array_t<uint32_t> slot_end_next;
            core::array_t<uint32_t> parameter_slots; // a struct parameter's IR slot by its place, then a result's
            core::array_t<uint32_t> frame_next;     // a free frame slot's next in its record's free list
            core::array_t<uint32_t> free_head;      // each record's free list
            core::array_t<uint32_t> entry_values;   // the value each parameter register holds at the entry
            uint32_t counted_first; // the frame slots that hold strings, side by side from here (plans/005-data 05 R19)
            uint32_t counted_count;
            core::array_t<_target_t> targets;       // the targets of the references the function takes (AQ622)
            core::array_t<_place_t> element_places; // an element slot's place, by its IR slot, once its binding is met
            uint32_t slots_maximum; // SLOTS_MAXIMUM, or a case's lower limit (`options_t`)
            uint32_t *places;       // null, or where the generated form's count goes, for a case (`options_t`)
            bool slots_past; // more slots and references' targets than `slots_maximum` (E9917)
            bool memory_past; // a frame's memory past MEMORY_BYTES_MAXIMUM (E9916)

            // The program's structs as bytecode records, made once, on demand, in containment order (R6), and its
            // struct constants as the program's, each once.
            core::array_t<uint32_t> structure_records; // an IR struct's record, or _NONE
            // The field a struct's record waits at, those before it made, so its walk goes on from there and a struct
            // written before the many it holds never reads its fields again from the first (AQ522).
            core::array_t<uint32_t> record_waited;
            core::array_t<bytecode::layout_t> structure_layouts;
            core::array_t<uint64_t> field_offsets;     // each IR field's offset in its struct, by the IR's field index
            core::array_t<uint32_t> constant_indices;  // an IR struct constant's index among the program's, or _NONE
            core::array_t<uint32_t> whole_indices;     // its whole form's, for one whose node is not (006/05 R16), or _NONE
            core::array_t<uint32_t> array_indices;     // an IR array's index among the program's arrays, or _NONE (005/06)
            core::array_t<uint32_t> map_indices;       // an IR map's index among the program's maps, or _NONE (005/07)
            core::array_t<uint32_t> string_indices;    // an IR string's index among the block's, or _NONE (AQ252)
            bool records_past;                         // more records than the encoding names (RECORDS_MAXIMUM)
            // The member call's figure for a growth's interfaces (plans/006-abstraction 04 R3 (b)): the encoding's, or
            // a test's bound below it (`grown_options_t`).
            uint32_t member_signatures_maximum;
            core::array_t<uint32_t> record_stack;      // the records' and a constant's walks
            core::array_t<uint64_t> record_fills;      // an array or map record (high, a map's with the top bit) whose element's or value's record (low, an IR struct) comes later (06 R25, 07 R12)
            core::array_t<uint32_t> record_words;
            core::array_t<bytecode::layout_t> record_layouts;
            core::array_t<uint8_t> constant_bytes;
            // The program's text types as bytecode's text forms (005/05 R25, R27), made once, on demand, each after the
            // forms it names, as a record is.
            core::array_t<uint32_t> text_forms; // an IR text type's form, or _NONE
            core::array_t<uint32_t> text_waited; // the child a text type's form waits at, as `record_waited`
            core::array_t<uint32_t> text_stack;
            core::array_t<uint64_t> text_fills; // an array form (high) whose element's form (low, an IR text type) comes later (06 R25)
            core::array_t<bytecode::text_child_input_t> text_children;
            // The program's method tables in bytecode (plans/006-abstraction 02 R3), each made once, at its first make.
            core::array_t<uint32_t> method_tables; // an IR method table's bytecode table, or _NONE
            core::array_t<uint32_t> table_functions;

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

        bool _moves_source(const _function_state_t *state, const ir::instruction_t &row);
        bool _value_is_constant(const _function_state_t *state, uint32_t value);
        // Whether a fixed array's scalar load or store has a constant index inside the array (005/06-2b): it is folded
        // to an offset, `load_through` or `store_through` at the element through the array's reference, the verifier
        // holding the offset inside it; any other keeps its row, which traps when it runs.
        bool _fixed_index_folds(const _function_state_t *state, const ir::instruction_t &row);
        uint32_t _value_count(const _function_state_t *state); // the IR's values and the loads
        _selection_t _select(_function_state_t *state, uint32_t instruction);
        uint32_t _row_word(const _function_state_t *state, const _selection_t &selection, uint32_t result);
        [[nodiscard]] bool _find_sets(_function_state_t *state); // before the first `_select`
        // The form of a block's branch: its fused comparison's, or a bool branch's, jumping when it holds or fails.
        _branch_form_t _branch_form(_function_state_t *state, uint32_t terminator, bool when_holds);

        // Whether a `switch` is a jump table: its cases dense, at most four entries for each, the table from the
        // lowest case's bits (R4). A defer chain's codes, 0, 1, 2 + 2k and 3 + 2k, always are.
        bool _switch_is_dense(const _function_state_t *state, uint32_t terminator, uint64_t *low, uint32_t *count);

        // ---- structs (structures.cpp) -------------------------------------------------------------------------------

        // The bytecode record of an IR struct type, added with every record it holds first; false when the builder
        // refused, and `records_past` when the encoding names no more.
        [[nodiscard]] bool _record_of(_function_state_t *state, ir::type_t type, uint32_t *record);
        // A struct's layout and an access's byte offset in its slot, by the records' layouts.
        bytecode::layout_t _layout_of(const _function_state_t *state, ir::type_t type);
        uint64_t _path_offset(const _function_state_t *state, const ir::access_t &access);
        // Where the payload of an enum's case begins in the enum.
        uint32_t _payload_offset(const _function_state_t *state, ir::type_t enumeration, uint32_t which);
        // What `load_case` says of a payload's scalar: the case that `binding` names, where its enum lies in its slot,
        // and where the scalar does in the enum.
        bytecode::case_load_t _case_load(const _function_state_t *state, uint32_t binding, const ir::access_t &loaded);
        // One `address_field` of a reference's field path from `level` on, its fields' offsets' sum (R22a): the
        // verifier's descent stops at the last level whose field begins past zero, the shallowest record there,
        // `reach`; its struct, `reached`. Each step after it is a level at offset 0. Whether the step goes into an
        // optional's value.
        bool _field_step(const _function_state_t *state, const ir::access_t &access, ir::type_t from, uint32_t level, uint64_t *offset, uint32_t *reach, ir::type_t *reached);
        // `taken` with the steps of its path that an address for `row` makes (plans/008-speed 06 W9): a row that reads
        // or writes a record through a reference takes one to a struct that begins with that record, so the last steps
        // that are a struct's field at its start are left out, and the address with them where its register holds it
        // already.
        ir::access_t _made_access(const _function_state_t *state, const ir::instruction_t &row, const ir::access_t &taken);
        // The bytecode text form of an IR text type (005/05 R25), added with every form it names first; false when the
        // builder refused, or `records_past` when the encoding names no more.
        [[nodiscard]] bool _text_form_of(_function_state_t *state, uint32_t text, uint32_t *form);
        // The types and the constants of its host the program uses, recorded (plans/007-boundary 01 Y3), their forms
        // and values made first, and the functions a host can call (03-2); false as `_text_form_of` is.
        [[nodiscard]] bool _add_host_uses(_function_state_t *state);
        // What the program declares (05-3), its forms and arrays made after every other of the program's.
        [[nodiscard]] bool _add_listing(_function_state_t *state);
        // The functions of its host's from `first` on, in the IR's order, so a call names one by the same index, and
        // the traps not yet added (02 B1): `_add_host_uses` adds every one last, a growth of the compile-time program's
        // its own.
        [[nodiscard]] bool _add_host_functions(_function_state_t *state, uint32_t first);
        // The program's struct constant of an IR one, its bytes laid out by its record; false when refused.
        [[nodiscard]] bool _constant_of(_function_state_t *state, uint32_t constant, uint32_t *index);
        // The same constant held whole, with no reference, so it has a place (plans/006-abstraction 05 R16): its node
        // when that is, else written once more. One the builder judged (CONSTANT_WHOLE), or whose node is whole.
        [[nodiscard]] bool _whole_of(_function_state_t *state, uint32_t constant, uint32_t *index);
        // The bytes of the whole forms the builder allowed and this generation holds none of, each with its row, which
        // the program's limit counts all the same (`builder_t::counted_bytes`).
        constexpr uint64_t _WHOLE_ROW_BYTES = 36; // five words, and the bytes to the next multiple of its alignment, 16 at most
        uint64_t _whole_bytes_left(const _function_state_t *state);
        // The signature's bytecode parameters and results (01-2 design §2): each declared parameter, a struct's an
        // address, then an address for each struct result; the scalar results and the write-backs. Their modes.
        [[nodiscard]] bool _signature_of(const ir::program_t *ir, const ir::signature_t &signature, core::array_t<bytecode::type_t> *parameters, core::array_t<bytecode::parameter_mode_t> *modes, core::array_t<bytecode::type_t> *results);
        // Declares the open function's slots: its frame slots in their offsets' order, then its struct parameters'
        // and its results' (01-2 design, "Changed while building"). False when refused.
        [[nodiscard]] bool _declare_slots(_function_state_t *state);
        // The bytecode signature of the IR's signature at `index` (006/01 R3): its types, modes, write-backs and a slot
        // for each struct parameter and result, by their records, interned by the builder. False when the builder
        // refused, or past its limit (`records_past`).
        [[nodiscard]] bool _bytecode_signature(_function_state_t *state, uint32_t index, uint32_t *signature);
        // The same of any signature of the IR's, a host's function's among them (plans/007-boundary 02).
        [[nodiscard]] bool _signature_made(_function_state_t *state, const ir::signature_t &held, uint32_t *signature);
        // Every interface's record, then every member's signature, in the interfaces' order and each one's member
        // order, before any function's or call's (plans/006-abstraction 02, the member call's encoding), so the
        // member call's 16 bits bound the distinct member signatures alone. False when the builder refused, past a
        // limit (`records_past`), or a signature past the member call's figure (`faulted`). From `first` on, a growth
        // of the compile-time program (plans/006-abstraction 04 R3 (b)): its interfaces' as they come, after the
        // standing program's signatures, a member's past the figure the growth's limit (`records_past`).
        [[nodiscard]] bool _intern_interfaces(_function_state_t *state, uint32_t first = 0);
        // The bytecode table of the IR's method table at `index`, made at its first asking (R3). False as
        // `_intern_interfaces` is.
        [[nodiscard]] bool _method_table(_function_state_t *state, uint32_t index, uint32_t *table);

        // ---- allocation (allocation.cpp) ----------------------------------------------------------------------------

        // Lays the function out, plans its operands and allocates its registers, hoisting constants or not as
        // `state->hoisting` says. False when an allocator refused; `out_of_registers` says the allocation needed r255
        // or past it, and `live_past_registers` that it would however the constants were loaded.
        [[nodiscard]] bool _allocate(_function_state_t *state);
        // What each place of a call's window holds, in its callee's bytecode parameters' order (01-2 design §2), into
        // `values`, which has room for them: each declared parameter, a scalar its operand and a struct its access's
        // reference, then each struct result's slot's.
        void _arguments(const _function_state_t *state, const ir::instruction_t &row, uint32_t *values);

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

        // `value` from the array's count to `count`, grown geometrically, since a compile's growths each add a few
        // (plans/006-abstraction 04 R19).
        template <typename T>
        bool _fill_grown(core::array_t<T> *array, uint32_t count, const T &value)
        {
            if (!core::reserve_grown(array, count))
            {
                return false;
            }
            while (array->count < count)
            {
                array->data[array->count++] = value;
            }
            return true;
        }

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
