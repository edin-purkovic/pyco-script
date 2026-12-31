// evaluator/evaluator.cpp - the bytecode evaluator (evaluator.h). A frame is a window of one register file: a call's
// arguments are already its callee's first registers, and a return writes its values back there, where the caller's
// window began. Every instruction is decoded from the code as the VM will read it, and each of R1's twelve assumptions
// it rests on is checked where it is met (_assumed), so a malformed program stops it rather than reading past what it
// holds, and an accepted one that breaks one shows the verifier's gap.

#include "evaluator.h"

namespace pyco_script
{
    namespace evaluator
    {
        using bytecode::format_t;
        using bytecode::instruction_t;
        using bytecode::opcode_t;

        static const char *const ASSUMPTION_NAMES[] = {"none", "structure", "decoding", "falls_off", "targets", "registers", "operands", "immediates", "calls", "types", "traps", "counts", "debug", "memory"};

        core::string_view_t assumption_name(assumption_t assumption)
        {
            uint32_t index = static_cast<uint32_t>(assumption);
            return core::text(index < PYCO_SCRIPT_COUNT_OF(ASSUMPTION_NAMES) ? ASSUMPTION_NAMES[index] : "?");
        }

        struct _frame_t
        {
            uint32_t function;
            uint32_t base;  // its r0 in the register file
            uint32_t at;    // the next instruction's word offset
            uint32_t call;  // the caller's call instruction's offset, for its window and result count; unused for the entry
            uint32_t since; // instructions run since its last step or call, or since it was entered or returned to
            // Its memory (plans/005-data 01 R17): a serial no other frame of the run has, so a reference kept past the
            // frame finds none; its memory's first byte in the machine's, its slots' first written flag, and its
            // result references' first, which its return checks written.
            uint32_t serial;
            uint32_t memory_first;
            uint32_t slot_first;
            uint32_t result_first;
            uint32_t result_count;
            uint32_t field_first; // its field references' first (R22a), given back at its return
            // The span slots its call consumed in its caller's frame (005/07 R27), from this first in the machine's
            // `span_consumed`: each unmade at its return, its first word zero.
            uint32_t consumed_first;
        };

        // A struct the entry's caller holds (an address parameter's), the evaluator's own: its record, its first byte
        // in `areas`, written or not, and whether it is a result.
        // A field reference (plans/005-data 01 R22a): a whole slot's or area's reference, the field's offset in it, and
        // the field's record. A register holds it as _FIELD_SERIAL's index into the machine's `fields`, so a field of a
        // field is one entry, from the slot's start.
        struct _field_t
        {
            uint64_t base;
            uint64_t offset;
            uint32_t record;
        };

        constexpr uint32_t _FIELD_SERIAL = UINT32_MAX; // no frame's: serials count up from 0
        // A program constant read in place (plans/005-data 06 R41, plans/006-abstraction 05 R16): a register holds its
        // reference as this serial's index, the constant's, into the machine's own `places`, read-only.
        constexpr uint32_t _CONSTANT_SERIAL = UINT32_MAX - 1;
        // An element by reference (plans/005-data 06 R4, R43): a register holds it as this serial's index into the
        // machine's `elements`, each its base reference, the element's place in it, and what its binding saw, so that
        // every use finds the element again and holds the evaluator's own pin: the array's word and storage as they
        // were, the element within its length.
        constexpr uint32_t _ELEMENT_SERIAL = UINT32_MAX - 2;

        struct _element_t
        {
            uint64_t base;    // the array's or the fixed array's reference
            uint64_t index;   // the element's
            uint32_t record;  // the element's
            bool fixed;
            uint64_t word;    // a dynamic array's word at the binding
            const uint8_t *storage; // and its elements' first byte then
            bool writable;    // bound for writing: its storage has one count, its own, at every use (AQ209)
            bool map;         // a map's record value at a live position, `index` (005/07 R7); `word` its map's word
            bool optional;    // an optional's value bound for writing (006/05, AQ626): there at every use, `index` 0
            // A span's scalar element (005/07 R23, R28): `record` then the span's record, and `scalar` the element's
            // type, which only a load or a store through it at 0 reads.
            bool scalar_element;
            uint32_t scalar;
            // A case's payload in its enum (008/02 S15): `index` the case, and `word` the enum's tag at the binding,
            // which it has at every use.
            bool payload;
        };

        // A span (005/07 R23, R27, R28), the oracle's own: a view of its source's elements, kept by its source's
        // reference, an array's or a fixed array's (a span made from a span copies its view), its first element there
        // and its length, its element's type word, whether the source is a fixed array, what its make saw of a
        // dynamic array (its word and its elements' first byte), and whether it is writable. A span's slot holds its
        // entry's index plus 1 in its first word, 0 when no span is made there, then the length and the element's size
        // as the VM's; the oracle reads its entry alone, the size from its record (R28's 2). Interned by its fields,
        // so a loop making one span again makes no new entry. An element through it is an element of its source,
        // found and pinned as a binding's.
        struct _span_t
        {
            uint64_t base;
            uint64_t first;
            uint32_t length;
            uint32_t element;
            bool fixed;
            uint64_t word;
            const uint8_t *storage;
            bool writable;
        };

        struct _area_t
        {
            uint32_t record;
            uint32_t first;
            uint8_t written;
            bool result;
        };

        // A string the run holds (plans/005-data 05): its count, _PROGRAMS for a program's, which nothing frees, and
        // its bytes. A string's word in memory is its entry's index plus 1, or 0 for "".
        struct _text_t
        {
            uint32_t count;
            core::array_t<uint8_t> bytes;
        };

        constexpr uint32_t _PROGRAMS = UINT32_MAX;

        // An array the run holds (plans/005-data 06 R1): its count, _PROGRAMS for a program's, 0 for a free entry; its
        // element's type; a slice's owner's word and its first element there, or no owner and its own elements; its
        // length and its capacity, as the VM grows them, so a limit's trap falls where the VM's does. An array's word
        // in memory is its entry's index plus 1, or 0 for the empty array; the program's arrays are the first entries.
        struct _array_t
        {
            uint32_t count;
            uint32_t element;
            uint64_t owner;
            uint32_t first;
            uint32_t length;
            uint64_t capacity;
            core::array_t<uint8_t> bytes; // an array's own elements, `capacity` of them; a slice's none
        };

        // A map the run holds (plans/005-data 07 R1), the oracle's own: its count, _PROGRAMS for a program's, 0 for a
        // free entry; its key's and its value's type words; its entries in insertion order, each its key's bytes then
        // its value's, every one live, a removal shifting the later ones down, so a loop's position is an entry's index
        // among them. Its word in memory is its entry's index plus 1, or 0 for the empty map; the program's maps are
        // the first entries. A key is found by its equality, entry by entry, by no hash, so the VM's index is checked
        // independently.
        struct _map_t
        {
            uint32_t count;
            uint32_t key;
            uint32_t value;
            uint32_t length;
            core::array_t<uint8_t> bytes; // `used` entries in block order, each its key then its value; a dead one's zero
            uint64_t next; // the next map word a release has queued, while this one is queued (07 R12)
            // The VM's block, modelled (AQ255): its entries numbered as the block numbers them, dead ones counted, so a
            // position names the entry the VM's does; `used` of them, `capacity` its room, `dead` each one's mark.
            uint32_t used;
            uint32_t capacity;
            core::array_t<uint8_t> dead;
        };

        // An interface value's block (plans/006-abstraction 02 R1, R2), the oracle's own: its count, 0 for a free
        // entry; the type it holds; the held value's bytes; and the next block a release has queued, while this one is
        // queued (R7). An interface slot in memory is 16 bytes, as the VM's: its block's entry index plus 1, or 0, then
        // its method table's index plus 1, or 0, both 0 in a zero slot; the oracle reads its entries alone, never an
        // address.
        struct _block_t
        {
            uint32_t count;
            uint32_t held;
            core::array_t<uint8_t> bytes;
            uint64_t next;
        };

        // A member call's receiver (R6): a register holds it as this serial's index into the machine's `receivers`,
        // each the block's word and the record the callee's receiver slot lays out (the held one's, or a struct record
        // of the held scalar alone, R5), and whether the member is `mutable`, so every use finds the block live and,
        // for a `mutable` member, its own.
        constexpr uint32_t _RECEIVER_SERIAL = UINT32_MAX - 3;

        struct _receiver_t
        {
            uint64_t block;
            uint32_t record;
            bool writable;
        };

        // The bytes a call's argument names (06 R43.3), and whether the call writes through it.
        struct _taken_t
        {
            const uint8_t *bytes;
            uint64_t size;
            bool writes;
        };

        static bool _live_at(const _map_t *map, uint64_t position);

        struct _machine_t
        {
            const bytecode::program_t *program;
            core::array_t<_frame_t> frames;
            core::array_t<uint64_t> registers;
            core::array_t<uint8_t> shadows; // each register's shadow (_shadow_of), the set it holds or unwritten
            core::array_t<uint8_t> starts;  // each word of the code: an instruction's first (R1's 4)
            const uint32_t *code;           // the code's first word, function 0's
            assumption_t broken;
            // Memory: the records' layouts and fields' offsets, laid out once they hold; the frames' memory, each
            // frame's from its memory_first; each memory slot's written flag; each frame's result references; the
            // entry caller's structs; and the walks' stack, a level of R21's nesting an entry, never allocated.
            core::array_t<bytecode::layout_t> layouts;
            core::array_t<uint64_t> offsets;
            core::array_t<uint32_t> field_first; // each record's first field in `offsets`
            // Each payload record's enum and its case there, as the enums list them, or NO_RECORD (005/03 C6).
            core::array_t<uint32_t> payload_enumerations;
            core::array_t<uint32_t> payload_cases;
            core::array_t<uint8_t> memory;
            core::array_t<uint8_t> written;
            core::array_t<uint64_t> result_references;
            core::array_t<uint8_t> expanded; // a struct constant's record whole, its node expanded (06 R36)
            // The struct constants' places (R41, 006/05 R16), one block, laid out at the run's first `constant_address`
            // for every constant with no reference and never moved: each one's first byte in it, or UINT64_MAX, and
            // whether it is filled, as its own first `constant_address` leaves it.
            core::array_t<uint8_t> places;
            core::array_t<uint64_t> place_first;
            core::array_t<uint8_t> place_filled;
            core::array_t<_element_t> elements;            // each element reference a binding made (06 R4)
            core::hash_map_t<uint64_t, uint32_t> element_index; // a base and an index's latest entry, reused when alike
            core::array_t<_span_t> spans;                   // each span a make or a slice made (005/07 R23)
            core::hash_map_t<uint64_t, uint32_t> span_index; // a span's fields' hash's latest entry, reused when alike
            core::array_t<uint64_t> span_consumed;          // the span slots the running calls consumed (R27)
            core::array_t<_taken_t> taken;                  // the call at hand's arguments' bytes (06 R43.3)
            // 1: an element's, a block's or a program constant's place, written whenever it is reached.
            uint8_t always_written;
            alignas(bytecode::PLACE_ALIGNMENT) uint8_t nothing[bytecode::NOTHING_BYTES]; // another case's payload
            core::array_t<uint8_t> areas;
            core::array_t<_area_t> area_list;
            core::array_t<_field_t> fields;
            uint64_t walk[2 * bytecode::RECORD_DEPTH_MAXIMUM]; // (record << 32 | field) and its offset, two words an entry
            uint32_t walk_count;
            uint32_t serials;
            // Strings (plans/005-data 05): every string of the run, the program's first, one a string; the entries
            // freed, for reuse; and each record's whether it holds a string.
            core::array_t<_text_t> texts;
            core::array_t<uint32_t> free_texts;
            core::array_t<uint8_t> counted;
            core::array_t<uint64_t> counted_bytes; // AQ204: a record's counted leaves' bytes, at most, which `_count` walks
            // Arrays (plans/005-data 06): every array of the run, the program's first; the entries freed, for reuse.
            core::array_t<_array_t> arrays;
            core::array_t<uint32_t> free_arrays;
            // Maps (plans/005-data 07): every map of the run, the program's first; the entries freed, for reuse.
            core::array_t<_map_t> maps;
            core::array_t<uint32_t> free_maps;
            // The storages released to 0 whose elements are still to release (06 R25), a word, each linked through its
            // entry's `owner` to the next; and whether the outermost release is draining it.
            uint64_t release_queue;
            uint64_t map_release_queue; // the maps released to 0 whose entries are still to release (07 R12), likewise
            // Interface values' blocks (006/02): every block of the run, the entries freed for reuse, the blocks
            // released to 0 whose held values are still to release (R7), and the member calls' receivers (R6).
            core::array_t<_block_t> blocks;
            core::array_t<uint32_t> free_blocks;
            uint64_t block_release_queue;
            core::array_t<_receiver_t> receivers;
            core::hash_map_t<uint64_t, uint32_t> receiver_index; // a block, a record and a mode's entry, reused
            bool releasing;
            // The run's steps and budget, which `==`'s walk spends at each pair of a dynamic array's elements, and
            // whether a walk spent past it (R33).
            uint64_t *steps;
            uint64_t step_budget;
            bool exhausted;
            // AQ201: the run's own count of unpaid work, the input's count over its runs and its limit, and whether a
            // row's count would have passed it.
            uint64_t *unpaid_bytes;
            uint64_t *unpaid_by_class;
            uint64_t *unpaid;
            uint64_t unpaid_limit;
            bool unpaid_spent;
            bool ended; // the run over: its teardown's walks are no row's work (AQ204)
        };

        // AQ201: `bytes` of a row's work that no step and no counted allocation pays for, of `kind`, added before the
        // work is done, at the row's upper bound, times its class's weight; false when the input's count would pass
        // its limit, the run then ending `unpaid` with nothing of the row done.
        static bool _pay(_machine_t *machine, unpaid_class_t kind, uint64_t bytes)
        {
            uint64_t weighted = bytes * UNPAID_WEIGHTS[static_cast<uint32_t>(kind)];
            if (machine->unpaid != nullptr && weighted > machine->unpaid_limit - (*machine->unpaid < machine->unpaid_limit ? *machine->unpaid : machine->unpaid_limit))
            {
                machine->unpaid_spent = true;
                return false;
            }
            machine->unpaid_by_class[static_cast<uint32_t>(kind)] += bytes;
            bytes = weighted;
            *machine->unpaid_bytes += bytes;
            if (machine->unpaid != nullptr)
            {
                *machine->unpaid += bytes;
            }
            return true;
        }

        // Whether an assumption holds; when it does not, it is the run's broken one, and the run stops.
        static bool _assumed(_machine_t *machine, assumption_t assumption, bool holds)
        {
            if (!holds && machine->broken == assumption_t::none)
            {
                machine->broken = assumption;
            }
            return holds;
        }

        // Whether `bytes` at `data` lie inside the program's block (R1's 1).
        static bool _inside(const _machine_t *machine, const void *data, uint64_t bytes)
        {
            const uint8_t *block = machine->program->block;
            const uint8_t *start = static_cast<const uint8_t *>(data);
            return bytes == 0 || (start >= block && static_cast<uint64_t>(start - block) + bytes <= machine->program->size);
        }

        static bool _code_inside(const _machine_t *machine, const bytecode::function_t &function)
        {
            return _inside(machine, function.code.data, uint64_t(function.code.count) * sizeof(uint32_t));
        }

        // A function's views inside the block, its frame at most 256 and holding its signature (R1's 1, 5).
        static bool _function_holds(_machine_t *machine, const bytecode::function_t &function)
        {
            bool inside = _code_inside(machine, function) && _inside(machine, function.constants.data, uint64_t(function.constants.count) * sizeof(uint64_t)) &&
                          _inside(machine, function.parameters.data, function.parameters.count) && _inside(machine, function.results.data, function.results.count) &&
                          _inside(machine, function.entries.data, uint64_t(function.entries.count) * sizeof(bytecode::debug_entry_t));
            return _assumed(machine, assumption_t::structure, inside) &&
                   _assumed(machine, assumption_t::registers, function.frame_size <= bytecode::FRAME_REGISTERS_MAXIMUM && function.parameters.count <= function.frame_size && function.results.count <= function.frame_size);
        }

        // Every function's instructions' first words, decoded from each function's start until a word does not decode,
        // which decoding meets again when it runs there (R1's 4), indexed from the lowest function's code. A function
        // whose code is not inside the block is passed over: it is never run (R1's 1). False when the allocator
        // refused.
        static bool _mark_starts(_machine_t *machine)
        {
            uint32_t count = bytecode::function_count(machine->program);
            const uint32_t *end = nullptr;
            for (uint32_t index = 0; index < count; index++)
            {
                bytecode::function_t function = bytecode::function(machine->program, index);
                if (_code_inside(machine, function))
                {
                    machine->code = machine->code == nullptr || function.code.data < machine->code ? function.code.data : machine->code;
                    end = end == nullptr || function.code.data + function.code.count > end ? function.code.data + function.code.count : end;
                }
            }
            if (machine->code == nullptr)
            {
                return true;
            }
            if (!core::resize(&machine->starts, static_cast<uint32_t>(end - machine->code)))
            {
                return false;
            }
            for (uint32_t index = 0; index < count; index++)
            {
                bytecode::function_t function = bytecode::function(machine->program, index);
                if (!_code_inside(machine, function))
                {
                    continue;
                }
                uint64_t first = static_cast<uint64_t>(function.code.data - machine->code);
                instruction_t instruction = {};
                uint32_t length = 0;
                for (uint32_t at = 0; at < function.code.count && bytecode::decode(function.code.data, function.code.count, at, &instruction, &length); at += length)
                {
                    machine->starts.data[first + at] = 1;
                }
            }
            return true;
        }

        // Which inlined call of `function` the row at `offset` is of, from 1, or 0 for its own (plans/008-speed 03 T3):
        // that of the last run that begins at it or before.
        static uint32_t _inlined_row(const bytecode::function_t &function, uint32_t offset)
        {
            uint32_t call = 0;
            for (uint32_t run = 0; run < function.inlined_runs.count && function.inlined_runs.data[run].offset <= offset; run++)
            {
                call = function.inlined_runs.data[run].call;
            }
            return call;
        }

        // A trap at the instruction at `offset` of `function`, or, `at_entry`, at the function's entry, reported at the
        // instruction's debug range, or at the function's name range; or at the function's inlined call `own`, from 1,
        // which that instruction counts, reported where the call was (008/03 T19). With debug info that range is found,
        // and in order, its start at most its end (R1's 12, as amended at 08-2's table).
        static void _trapped(_machine_t *machine, outcome_t *outcome, bytecode::trap_t trap, uint32_t function, uint32_t offset, bool at_entry, uint32_t own = 0)
        {
            const bytecode::program_t *program = machine->program;
            // A trap inside a function with no source is reported at the innermost frame below it that has a place:
            // its caller's call (006/01 R24). A row that an inlined call left is its function's, whose caller is the
            // function around it (008/03 T3). The trapping frame is the top one; the entry is never marked.
            uint32_t top = machine->frames.count;
            const bool stands = !at_entry && top > 0 && machine->frames.data[top - 1].function == function;
            bytecode::function_t running = bytecode::function(program, function);
            uint32_t call = at_entry ? 0 : own != 0 ? running.inlined.data[own - 1].around : _inlined_row(running, offset);
            while (!at_entry && bytecode::function(program, call == 0 ? function : running.inlined.data[call - 1].callee).no_source && (call != 0 || (stands && top > 1)))
            {
                if (call != 0)
                {
                    own = call;
                    call = running.inlined.data[own - 1].around;
                    continue;
                }
                offset = machine->frames.data[top - 1].call;
                function = machine->frames.data[top - 2].function;
                top--;
                running = bytecode::function(program, function);
                own = 0;
                call = _inlined_row(running, offset);
            }
            outcome->trap = trap;
            outcome->function = call == 0 ? function : running.inlined.data[call - 1].callee;
            outcome->offset = own == 0 ? offset : running.inlined.data[own - 1].offset;
            outcome->range = {};
            bool found = true;
            if (at_entry)
            {
                outcome->range = running.name_range;
            }
            else if (own != 0)
            {
                outcome->range = running.inlined.data[own - 1].range;
            }
            else
            {
                found = bytecode::debug_range(program, function, offset, &outcome->range);
            }
            bool ordered = outcome->range.start._value <= outcome->range.end._value;
            PYCO_SCRIPT_UNUSED(_assumed(machine, assumption_t::debug, !bytecode::has_debug(program) || (found && ordered)));
        }

        // Grows the register file to hold a frame of `frame_size` at `base`, the registers past what it held zero and
        // unwritten.
        static bool _hold(_machine_t *machine, uint32_t base, uint32_t frame_size)
        {
            uint32_t count = machine->registers.count;
            if (base + frame_size <= count)
            {
                return true;
            }
            if (!core::resize(&machine->registers, base + frame_size) || !core::resize(&machine->shadows, base + frame_size))
            {
                return false;
            }
            for (uint32_t index = count; index < machine->registers.count; index++)
            {
                machine->registers.data[index] = 0;
                machine->shadows.data[index] = 0;
            }
            return true;
        }

        // Whether each register an instruction names is in its frame (R1's 5).
        static bool _in_frame(const instruction_t &instruction, uint32_t frame_size)
        {
            const bytecode::opcode_info_t &info = bytecode::opcode_info(instruction.opcode);
            switch (info.format)
            {
            case format_t::abc:
            case format_t::abc_count:
            case format_t::narrow_abc:
            case format_t::narrow_abc_count:
                return instruction.a < frame_size && instruction.b < frame_size && instruction.c < frame_size;
            case format_t::abcd:
                return instruction.a < frame_size && instruction.b < frame_size && instruction.c < frame_size && instruction.d < frame_size;
            case format_t::ab:
            case format_t::ab_immediate:
            case format_t::narrow_ab:
            case format_t::narrow_ab_immediate:
            case format_t::branch_registers:
            case format_t::branch_registers_unless:
            case format_t::round_registers:
            case format_t::round_array:
                return instruction.a < frame_size && instruction.b < frame_size;
            case format_t::a_type_immediate:
            case format_t::a_type_constant:
            case format_t::branch_short:
            case format_t::branch_bool:
            case format_t::branch_bool_unless:
            case format_t::round_short:
            case format_t::switch_table:
                return instruction.a < frame_size;
            case format_t::call:
            case format_t::host_call:
                return static_cast<uint32_t>(instruction.a) + (instruction.b > instruction.c ? instruction.b : instruction.c) <= frame_size;
            case format_t::member_call:
                // Its window, the receiver's register a among it, and its interface slot's reference (006/02 R6).
                return static_cast<uint32_t>(instruction.a) + (instruction.b > instruction.c ? instruction.b : instruction.c) <= frame_size && instruction.d < frame_size && instruction.b >= 1;
            case format_t::interface_make:
            case format_t::interface_make_scalar:
            case format_t::case_load:
            case format_t::case_at:
            case format_t::case_make:
                return instruction.a < frame_size && instruction.b < frame_size;
            case format_t::return_values:
                return static_cast<uint32_t>(instruction.a) + instruction.b <= frame_size;
            case format_t::string_pair:
            case format_t::string_join:
            case format_t::string_compare:
            case format_t::string_measure:
            case format_t::string_at:
            case format_t::string_slice:
            case format_t::string_call:
            case format_t::trap_message:
            case format_t::array_measure:
            case format_t::array_at:
            case format_t::array_put:
            case format_t::array_push:
            case format_t::array_pop:
            case format_t::array_slice:
            case format_t::array_record_at:
            case format_t::array_record_put:
            case format_t::array_record_push:
            case format_t::array_record_pop:
            case format_t::array_split:
            case format_t::fixed_at:
            case format_t::fixed_put:
            case format_t::fixed_record_at:
            case format_t::fixed_record_put:
            case format_t::fixed_fill:
            case format_t::fixed_record_fill:
            case format_t::fixed_slice:
            case format_t::array_call:
            case format_t::array_insert:
            case format_t::array_reserve:
            case format_t::fixed_method:
            case format_t::whole_method:
            case format_t::map_at:
            case format_t::map_method:
            case format_t::vector:
            case format_t::math_call:
            case format_t::integer_division:
            {
                // Each register a string's, an array's, a fixed array's, a map's or a vector's row names, its slice's
                // bounds among them (005/05, 06, 07, 08).
                bytecode::registers_t named = {};
                bytecode::registers_of(instruction, &named);
                bool inside = true;
                for (uint32_t read = 0; read < named.read_count; read++)
                {
                    inside = inside && named.reads[read] < frame_size;
                }
                for (uint32_t write = 0; write < named.write_count; write++)
                {
                    inside = inside && named.writes[write] < frame_size;
                }
                return inside;
            }
            default:
                return true;
            }
        }

        // A shadow: a register's set as the verifier's transfer gives it on this run, its type_set_t + 1, or 0 for one
        // unwritten since its frame began (R21, R25).
        static uint8_t _shadow_of(bytecode::type_set_t set)
        {
            return static_cast<uint8_t>(static_cast<uint32_t>(set) + 1);
        }

        static bytecode::type_set_t _set_of(uint8_t shadow)
        {
            return static_cast<bytecode::type_set_t>(shadow - 1);
        }

        // A reference's shadows, past the sets': read-only, and mutable, which a write through it needs.
        constexpr uint8_t _READ_ONLY = bytecode::TYPE_SET_COUNT + 1;
        constexpr uint8_t _MUTABLE = bytecode::TYPE_SET_COUNT + 2;

        static bool _is_reference(uint8_t shadow)
        {
            return shadow == _READ_ONLY || shadow == _MUTABLE;
        }

        static bool _is_set(uint8_t shadow)
        {
            return shadow >= 1 && shadow <= bytecode::TYPE_SET_COUNT;
        }

        static bool _is_string_row(format_t format)
        {
            return format == format_t::string_pair || format == format_t::string_join || format == format_t::string_compare || format == format_t::string_measure || format == format_t::string_at ||
                   format == format_t::string_slice || format == format_t::string_call || format == format_t::trap_message;
        }

        static bool _is_fixed_row(format_t format)
        {
            return format == format_t::fixed_at || format == format_t::fixed_put || format == format_t::fixed_record_at || format == format_t::fixed_record_put || format == format_t::fixed_fill || format == format_t::fixed_record_fill ||
                   format == format_t::fixed_slice || format == format_t::fixed_method;
        }

        static bool _is_array_row(format_t format)
        {
            return format == format_t::array_measure || format == format_t::array_at || format == format_t::array_put || format == format_t::array_push || format == format_t::array_pop || format == format_t::array_slice ||
                   format == format_t::array_record_at || format == format_t::array_record_put || format == format_t::array_record_push || format == format_t::array_record_pop || format == format_t::array_split ||
                   format == format_t::array_call || format == format_t::array_insert || format == format_t::array_reserve;
        }

        static bool _is_memory(format_t format)
        {
            return format == format_t::frame_load || format == format_t::frame_store || format == format_t::through_load || format == format_t::through_store || format == format_t::address_of ||
                   format == format_t::frame_release || format == format_t::memory_copy || format == format_t::memory_constant || format == format_t::memory_zero || format == format_t::memory_compare || format == format_t::memory_field ||
                   format == format_t::memory_case || format == format_t::case_load || format == format_t::case_at || format == format_t::case_make || format == format_t::element_at || format == format_t::optional_at || _is_string_row(format) || _is_array_row(format) || _is_fixed_row(format) || format == format_t::whole_method || format == format_t::map_at ||
                   format == format_t::map_method || format == format_t::vector || format == format_t::function_make || format == format_t::function_make_captures ||
                   format == format_t::interface_make || format == format_t::interface_make_scalar || format == format_t::round_array; // their own checks hold their references (006/02)
        }

        // Every register an instruction reads written on every path to it, so since its frame began, and its set within
        // the type its row reads it as, as the verifier holds them: a call's arguments within its callee's parameters'
        // types, a return's values within its function's results', and every other read within the row's operand
        // class, abc_count's count within `integer` (R1's 9), a narrow row's within the type it names (008/01 L1).
        static bool _reads_hold(_machine_t *machine, const uint8_t *shadows, const instruction_t &instruction, const bytecode::function_t &running)
        {
            bytecode::registers_t reads = {};
            bytecode::registers_of(instruction, &reads);
            bool held = true;
            for (uint32_t read = 0; read < reads.read_count && held; read++)
            {
                held = shadows[reads.reads[read]] != 0;
            }
            const bytecode::opcode_info_t &info = bytecode::opcode_info(instruction.opcode);
            if (info.format == format_t::call)
            {
                // An address parameter takes a reference, which the call's memory rules then hold (R17); a scalar one
                // a set within its type.
                const bytecode::function_t callee = bytecode::function(machine->program, instruction.word);
                for (uint32_t slot = 0; slot < instruction.b && held; slot++)
                {
                    uint8_t shadow = shadows[instruction.a + slot];
                    held = callee.parameters.data[slot] == bytecode::type_t::address ? _is_reference(shadow) : _is_set(shadow) && bytecode::set_within(_set_of(shadow), callee.parameters.data[slot]);
                }
            }
            else if (info.format == format_t::host_call)
            {
                // A call of the host's: its arguments by its signature's parameters (007-boundary 02).
                const bytecode::signature_t taken = bytecode::signature(machine->program, bytecode::host_function(machine->program, instruction.word).signature);
                for (uint32_t slot = 0; slot < instruction.b && held; slot++)
                {
                    uint8_t shadow = shadows[instruction.a + slot];
                    held = taken.parameters.data[slot] == bytecode::type_t::address ? _is_reference(shadow) : _is_set(shadow) && bytecode::set_within(_set_of(shadow), taken.parameters.data[slot]);
                }
            }
            else if (info.format == format_t::call_function)
            {
                // A call through a function value: its arguments by its signature's parameters as a call's by its
                // callee's, and `d` a reference (006/01 R1), whose slot `_called_value` holds.
                const bytecode::signature_t taken = bytecode::signature(machine->program, bytecode::signature_of(instruction));
                for (uint32_t slot = 0; slot < instruction.b && held; slot++)
                {
                    uint8_t shadow = shadows[instruction.a + slot];
                    held = taken.parameters.data[slot] == bytecode::type_t::address ? _is_reference(shadow) : _is_set(shadow) && bytecode::set_within(_set_of(shadow), taken.parameters.data[slot]);
                }
                held = held && _is_reference(shadows[instruction.d]);
            }
            else if (info.format == format_t::member_call)
            {
                // A member call (006/02 R6): its arguments past the receiver's register, which the row writes, by its
                // member's signature, and `d` a reference, whose slot the call's own checks hold.
                const bytecode::signature_t taken = bytecode::signature(machine->program, bytecode::member_signature_of(instruction));
                for (uint32_t slot = 1; slot < instruction.b && held; slot++)
                {
                    uint8_t shadow = shadows[instruction.a + slot];
                    held = taken.parameters.data[slot - 1] == bytecode::type_t::address ? _is_reference(shadow) : _is_set(shadow) && bytecode::set_within(_set_of(shadow), taken.parameters.data[slot - 1]);
                }
                held = held && _is_reference(shadows[instruction.d]);
            }
            else if (info.format == format_t::return_values)
            {
                for (uint32_t slot = 0; slot < instruction.b && held; slot++)
                {
                    uint8_t shadow = shadows[instruction.a + slot];
                    held = _is_set(shadow) && bytecode::set_within(_set_of(shadow), running.results.data[slot]);
                }
            }
            else if (!_is_memory(info.format))
            {
                for (uint32_t read = 0; read < reads.read_count && held; read++)
                {
                    bool counted = (info.format == format_t::abc_count || info.format == format_t::narrow_abc_count) && read == 1;
                    uint8_t shadow = shadows[reads.reads[read]];
                    // A move carries a reference as it is (plans/005-data 01 R17); every other read is a set.
                    held = (instruction.opcode == opcode_t::move && _is_reference(shadow)) || (_is_set(shadow) && bytecode::set_in_class(counted ? bytecode::type_class_t::integer : info.operands, _set_of(shadow)));
                    held = held && (!bytecode::is_narrow(info.format) || counted || bytecode::set_within(_set_of(shadow), static_cast<bytecode::type_t>(bytecode::narrow_type_of(instruction))));
                }
            }
            return _assumed(machine, assumption_t::types, held);
        }

        // An instruction's one written value: its shadow from the verifier's transfer on its joined reads' shadows, and
        // its bits held to that set, so a transfer that is not sound shows on real values (R25).
        static bool _write(_machine_t *machine, uint64_t *registers, uint8_t *shadows, const instruction_t &instruction, uint64_t bits)
        {
            bytecode::registers_t reads = {};
            bytecode::registers_of(instruction, &reads);
            bytecode::type_set_t sets[3] = {};
            uint32_t count = bytecode::joined_reads(instruction);
            for (uint32_t read = 0; read < count; read++)
            {
                sets[read] = _set_of(shadows[reads.reads[read]]);
            }
            bytecode::type_set_t set = bytecode::type_set_t::all;
            if (!_assumed(machine, assumption_t::types, bytecode::result_set(instruction, sets, count, &set) && bytecode::in_set(set, bits)))
            {
                return false;
            }
            registers[instruction.a] = bits;
            shadows[instruction.a] = _shadow_of(set);
            return true;
        }

        // An operation core's evaluator computes, of the row's kinds, on the operands its format reads.
        static core::scalar_trap_t _evaluate(const uint64_t *registers, const instruction_t &instruction, uint64_t *result)
        {
            const bytecode::opcode_info_t &info = bytecode::opcode_info(instruction.opcode);
            uint64_t operands[3] = {};
            uint32_t count = 0;
            switch (info.format)
            {
            case format_t::abc:
            case format_t::abc_count:
                operands[count++] = registers[instruction.b];
                operands[count++] = registers[instruction.c];
                break;
            case format_t::abcd:
                operands[count++] = registers[instruction.b];
                operands[count++] = registers[instruction.c];
                operands[count++] = registers[instruction.d];
                break;
            case format_t::ab:
                operands[count++] = registers[instruction.b];
                break;
            case format_t::ab_immediate:
                operands[count++] = registers[instruction.b];
                // The row's one concrete type extends its immediate.
                operands[count++] = bytecode::extend(static_cast<bytecode::type_t>(static_cast<uint32_t>(info.result) - 1), instruction.word);
                break;
            case format_t::branch_registers:
            case format_t::branch_registers_unless:
                operands[count++] = registers[instruction.a];
                operands[count++] = registers[instruction.b];
                break;
            case format_t::branch_short:
                operands[count++] = registers[instruction.a];
                operands[count++] = bytecode::short_immediate(instruction);
                break;
            case format_t::math_call:
            {
                // 21's formula functions by their code (09 R17), each operand the function takes, core's evaluator.
                uint32_t function = bytecode::math_function_of(instruction);
                uint32_t taken = core::math_operands(static_cast<core::math_function_t>(function));
                const uint8_t named[3] = {instruction.b, instruction.c, bytecode::math_d_of(instruction)};
                for (uint32_t index = 0; index < taken; index++)
                {
                    operands[count++] = registers[named[index]];
                }
                core::operation_t operation = static_cast<core::operation_t>(static_cast<uint32_t>(core::operation_t::math_floor) + function);
                return core::evaluate(operation, info.kind, info.kind, {.data = operands, .count = count}, result);
            }
            case format_t::integer_division:
            {
                // 21's integer divisions by their code and kind (09 R17), trapping as `/` and `%` do.
                operands[count++] = registers[instruction.b];
                operands[count++] = registers[instruction.c];
                core::operation_t operation = static_cast<core::operation_t>(static_cast<uint32_t>(core::operation_t::div_floor) + bytecode::division_function_of(instruction));
                core::scalar_kind_t kind = static_cast<core::scalar_kind_t>(bytecode::division_kind_of(instruction));
                return core::evaluate(operation, kind, kind, {.data = operands, .count = count}, result);
            }
            case format_t::narrow_abc:
            case format_t::narrow_abc_count:
            case format_t::narrow_ab:
            case format_t::narrow_ab_immediate:
            {
                // Of the type it names (plans/008-speed 01 L1): its second operand of that type, or an immediate of
                // it, or a count of any integer type, whose bits an int64 reads.
                const bytecode::type_t type = static_cast<bytecode::type_t>(bytecode::narrow_type_of(instruction));
                const core::scalar_kind_t kind = static_cast<core::scalar_kind_t>(type);
                operands[count++] = registers[instruction.b];
                if (info.format == format_t::narrow_ab_immediate)
                {
                    operands[count++] = bytecode::narrow_immediate(type, instruction.word);
                }
                else if (info.format != format_t::narrow_ab)
                {
                    operands[count++] = registers[instruction.c];
                }
                return core::evaluate(info.evaluation, kind, info.format == format_t::narrow_abc_count ? core::scalar_kind_t::int64 : kind, {.data = operands, .count = count}, result);
            }
            default:
                break;
            }
            return core::evaluate(info.evaluation, info.kind, info.other, {.data = operands, .count = count}, result);
        }

        // A jump by `word`'s offset from the instruction's end, to an instruction's first word of the function's code
        // (R1's 4).
        static bool _jump(_machine_t *machine, _frame_t *frame, const bytecode::function_t &running, uint32_t at, uint32_t words, uint32_t word)
        {
            int64_t target = bytecode::target_of(at, words, word);
            uint64_t first = static_cast<uint64_t>(running.code.data - machine->code);
            if (!_assumed(machine, assumption_t::targets, target >= 0 && target < running.code.count && machine->starts.data[first + static_cast<uint64_t>(target)] != 0))
            {
                return false;
            }
            frame->at = static_cast<uint32_t>(target);
            return true;
        }

        // ---- memory (plans/005-data 01 R17) ------------------------------------------------------------------------

        // Whether a struct's words of its host's layout (plans/007-boundary 01) are the section's and the block's.
        static bool _declared_inside(const _machine_t *machine, const bytecode::record_t &row)
        {
            uint64_t words = bytecode::declared_layout_words(machine->program);
            uint64_t last = uint64_t{row.length} + 1 + row.fields.count; // its size, its alignment, then one a field
            return last <= words && _inside(machine, bytecode::declared_layout(machine->program, row).data, (last - row.length + 1) * sizeof(uint32_t));
        }

        // Whether record `index` is laid out so that every access of it is as C++ makes it, whoever laid it out: each
        // field at a multiple of its own alignment, the struct's a multiple of each field's and of at most 16, the size
        // a multiple of that; and no byte of it two fields', each field ending where the next one starts at the latest.
        // A record a program lays out itself holds this by how it is placed, so it is held for a host's struct alone.
        static bool _declared_held(const _machine_t *machine, uint32_t index)
        {
            bytecode::record_t row = bytecode::record(machine->program, index);
            if (row.kind != bytecode::record_kind_t::structure || row.length == 0)
            {
                return true;
            }
            const bytecode::layout_t &whole = machine->layouts.data[index];
            const uint64_t *places = machine->offsets.data + machine->field_first.data[index];
            bool power = whole.alignment == 1 || whole.alignment == 2 || whole.alignment == 4 || whole.alignment == 8 || whole.alignment == 16;
            bool held = power && whole.size >= whole.alignment && whole.size % whole.alignment == 0;
            for (uint32_t field = row.fields.count; field > 0 && held; field--)
            {
                uint32_t type = row.fields.data[field - 1];
                bytecode::layout_t own = type < bytecode::TYPE_COUNT ? bytecode::scalar_layout(static_cast<bytecode::type_t>(type)) : machine->layouts.data[type - bytecode::RECORD_BASE];
                uint64_t limit = field == row.fields.count ? whole.size : places[field];
                held = own.alignment > 0 && whole.alignment % own.alignment == 0 && places[field - 1] % own.alignment == 0 && places[field - 1] + own.size <= limit;
            }
            return held;
        }

        // The records inside the block, each of a kind, each field a scalar or an earlier record (R1's 1 and the memory
        // assumption), an enum's each an earlier struct record no other case or enum lists, from 1 to CASES_MAXIMUM of
        // them (005/03 C6), then laid out, each below MEMORY_BYTES_MAXIMUM. False when the allocator refused; a broken
        // assumption stops the run.
        static bool _lay_out(_machine_t *machine)
        {
            const bytecode::program_t *program = machine->program;
            uint32_t count = bytecode::record_count(program);
            if (!core::resize(&machine->payload_enumerations, count) || !core::resize(&machine->payload_cases, count) || !core::resize(&machine->counted, count) || !core::resize(&machine->counted_bytes, count))
            {
                return false;
            }
            uint32_t fields = 0;
            for (uint32_t index = 0; index < count; index++)
            {
                machine->payload_enumerations.data[index] = bytecode::NO_RECORD;
                machine->payload_cases.data[index] = 0;
            }
            for (uint32_t index = 0; index < count; index++)
            {
                bytecode::record_t row = bytecode::record(program, index);
                core::view_t<const uint32_t> types = row.fields;
                if (!_assumed(machine, assumption_t::structure, _inside(machine, types.data, uint64_t(types.count) * sizeof(uint32_t))) ||
                    !_assumed(machine, assumption_t::memory, static_cast<uint32_t>(row.kind) < bytecode::RECORD_KIND_COUNT))
                {
                    return true;
                }
                // An enum's cases' payloads, and an optional's one, its value (005/04 R5), each an earlier struct's
                // that no other lists; a string's none (005/05).
                bool enumeration = row.kind == bytecode::record_kind_t::enumeration;
                bool optional = row.kind == bytecode::record_kind_t::optional;
                bool string = row.kind == bytecode::record_kind_t::string;
                bool array = row.kind == bytecode::record_kind_t::array;
                bool map = row.kind == bytecode::record_kind_t::map;
                bool span = row.kind == bytecode::record_kind_t::span;
                // A map's key no float (07 R3): a scalar but a float, or a record.
                if (!_assumed(machine, assumption_t::memory, !map || (types.count == 2 && (types.data[0] >= bytecode::RECORD_BASE || !bytecode::is_float(static_cast<bytecode::type_t>(types.data[0]))))))
                {
                    return true;
                }
                if (!_assumed(machine, assumption_t::memory, !enumeration || (types.count > 0 && types.count <= bytecode::CASES_MAXIMUM)) || !_assumed(machine, assumption_t::memory, !optional || types.count == 1) ||
                    !_assumed(machine, assumption_t::memory, !string || types.count == 0) || !_assumed(machine, assumption_t::memory, !array || types.count == 1) ||
                    !_assumed(machine, assumption_t::memory, row.kind != bytecode::record_kind_t::fixed || types.count == 1) ||
                    !_assumed(machine, assumption_t::memory, row.kind == bytecode::record_kind_t::fixed || row.kind == bytecode::record_kind_t::function || row.kind == bytecode::record_kind_t::structure || row.length == 0) ||
                    // A struct's length says where its host's layout of it is (plans/007-boundary 01): the words inside
                    // the block, before anything reads them. `_declared_held` holds what they say.
                    !_assumed(machine, assumption_t::memory, row.kind != bytecode::record_kind_t::structure || row.length == 0 || _declared_inside(machine, row)) ||
                    !_assumed(machine, assumption_t::memory, !span || types.count == 1) ||
                    // A function value's (006/01 R1): no field, and a signature of the block's in its length.
                    !_assumed(machine, assumption_t::memory, row.kind != bytecode::record_kind_t::function || (types.count == 0 && row.length < bytecode::signature_count(program))))
                {
                    return true;
                }
                // An interface's (006/02 R3): its fields its members, 1 to MEMBERS_MAXIMUM, each a member word naming a
                // signature of the block's that a member call's 16 bits hold; counted, by its slot's block word, and no
                // field a type, so the walk below reads none.
                if (row.kind == bytecode::record_kind_t::interface)
                {
                    bool members = types.count > 0 && types.count <= bytecode::MEMBERS_MAXIMUM;
                    for (uint32_t field = 0; field < types.count && members; field++)
                    {
                        uint32_t signature = types.data[field] & ~bytecode::MEMBER_MUTABLE;
                        members = signature < bytecode::signature_count(program) && signature < bytecode::MEMBER_SIGNATURES_MAXIMUM;
                    }
                    if (!_assumed(machine, assumption_t::memory, members))
                    {
                        return true;
                    }
                    machine->counted.data[index] = 1;
                    machine->counted_bytes.data[index] = sizeof(uint64_t);
                    fields += types.count; // its members laid at 0, as lay_out_records places them
                    continue;
                }
                machine->counted.data[index] = string || array || map ? 1 : 0;
                // Its counted leaves' bytes, an upper bound on `_count`'s walk: a word for a string, an array or a map,
                // a struct's fields' together, a fixed array's element's times its length, an optional's value's, and
                // an enum's largest case's.
                machine->counted_bytes.data[index] = string || array || map ? sizeof(uint64_t) : 0;
                for (uint32_t field = 0; field < types.count; field++)
                {
                    uint32_t type = types.data[field];
                    bool earlier = type >= bytecode::RECORD_BASE && type - bytecode::RECORD_BASE < index;
                    // An array's element names any record, a later one included (06 R25: a type that holds an array of
                    // itself), and so does a map's value (07 R12), its key an earlier one; every other field an earlier
                    // one.
                    bool any = type >= bytecode::RECORD_BASE && type - bytecode::RECORD_BASE < count;
                    if (!_assumed(machine, assumption_t::memory, earlier || ((array || (map && field == 1)) && any) || (!enumeration && !optional && type < bytecode::TYPE_COUNT)))
                    {
                        return true;
                    }
                    // No record holds a span, nor a span another (005/07 R23), nor a function value (006/01 R1).
                    if (!_assumed(machine, assumption_t::memory, type < bytecode::RECORD_BASE || (bytecode::record(program, type - bytecode::RECORD_BASE).kind != bytecode::record_kind_t::span &&
                                                                                                  bytecode::record(program, type - bytecode::RECORD_BASE).kind != bytecode::record_kind_t::function)))
                    {
                        return true;
                    }
                    if (span)
                    {
                        continue; // its element's counting is its source's, never its own: a span is counted nowhere
                    }
                    machine->counted.data[index] = machine->counted.data[index] != 0 || (earlier && machine->counted.data[type - bytecode::RECORD_BASE] != 0) ? 1 : 0;
                    // An array's bound is its word alone: `_count` never enters its storage, whose elements the release
                    // queue walks (06 R25), and its element's record may stand after it.
                    uint64_t inner = earlier && !array && !map ? machine->counted_bytes.data[type - bytecode::RECORD_BASE] : 0;
                    uint64_t &held = machine->counted_bytes.data[index];
                    held = row.kind == bytecode::record_kind_t::fixed ? inner * row.length : enumeration ? (inner > held ? inner : held) : held + inner;
                    // A fixed array of no element holds nothing, whatever its element holds (AQ651).
                    machine->counted.data[index] = row.kind == bytecode::record_kind_t::fixed && row.length == 0 ? 0 : machine->counted.data[index];
                    if (enumeration || optional)
                    {
                        uint32_t payload = type - bytecode::RECORD_BASE;
                        if (!_assumed(machine, assumption_t::memory, bytecode::record(program, payload).kind == bytecode::record_kind_t::structure && bytecode::record(program, payload).length == 0 && machine->payload_enumerations.data[payload] == bytecode::NO_RECORD))
                        {
                            return true;
                        }
                        machine->payload_enumerations.data[payload] = index;
                        machine->payload_cases.data[payload] = optional ? bytecode::OPTIONAL_SOME : field;
                    }
                }
                fields += types.count;
            }
            if (!core::resize(&machine->layouts, count) || !core::resize(&machine->offsets, fields) || !core::resize(&machine->field_first, count))
            {
                return false;
            }
            bytecode::lay_out_records(program, machine->layouts.data, machine->offsets.data);
            uint32_t first = 0;
            for (uint32_t index = 0; index < count; index++)
            {
                machine->field_first.data[index] = first;
                first += bytecode::record(program, index).fields.count;
                const bytecode::layout_t &layout = machine->layouts.data[index];
                PYCO_SCRIPT_UNUSED(_assumed(machine, assumption_t::memory, layout.size <= bytecode::MEMORY_BYTES_MAXIMUM && layout.depth <= bytecode::RECORD_DEPTH_MAXIMUM));
                PYCO_SCRIPT_UNUSED(_assumed(machine, assumption_t::memory, _declared_held(machine, index)));
            }
            return true;
        }

        static uint64_t _record_size(const _machine_t *machine, uint32_t record)
        {
            return machine->layouts.data[record].size;
        }

        static uint64_t _stride_of(const _machine_t *machine, uint32_t element);
        static bool _array_of(_machine_t *machine, uint64_t word, _array_t **array);
        static uint8_t *_elements_of(_machine_t *machine, const _array_t *array);

        // A record's fields as the walks take them: a fixed array's are its length's elements, each its element's type
        // at its multiple of the element's size (005/06 R2); any other's its own, at their offsets.
        static uint32_t _field_count(const _machine_t *machine, uint32_t record)
        {
            bytecode::record_t row = bytecode::record(machine->program, record);
            return row.kind == bytecode::record_kind_t::fixed ? row.length : row.fields.count;
        }

        static uint64_t _field_place(const _machine_t *machine, uint32_t record, uint32_t field, uint32_t *type)
        {
            bytecode::record_t row = bytecode::record(machine->program, record);
            if (row.kind == bytecode::record_kind_t::fixed)
            {
                *type = row.fields.data[0];
                return uint64_t{field} * _stride_of(machine, *type);
            }
            *type = row.fields.data[field];
            return machine->offsets.data[machine->field_first.data[record] + field];
        }

        static bool _is_enumeration(const _machine_t *machine, uint32_t record)
        {
            return bytecode::record(machine->program, record).kind == bytecode::record_kind_t::enumeration;
        }

        static bool _is_optional(const _machine_t *machine, uint32_t record)
        {
            return bytecode::record(machine->program, record).kind == bytecode::record_kind_t::optional;
        }

        // An optional's presence byte, just past its payload (005/04 R5, 20's layout), and its payload record.
        static uint32_t _payload_of(const _machine_t *machine, uint32_t record)
        {
            return bytecode::record(machine->program, record).fields.data[0] - bytecode::RECORD_BASE;
        }

        static uint64_t _presence_of(const _machine_t *machine, uint32_t record)
        {
            return _record_size(machine, _payload_of(machine, record));
        }

        // Whether `offset` in a struct of `record` is a field of `type`, a scalar, at any depth; within an enum only
        // its tag, a uint32 at its start, which a load reads and no store writes (005/03 R9); within an optional any
        // load, its presence a bool's or a uint8's, and no store (005/04 R5).
        static bool _field_at(const _machine_t *machine, uint32_t record, uint64_t offset, uint32_t type, bool store)
        {
            for (;;)
            {
                // A string's word is no scalar's, read or written (005/05 R2); nor an array's, a map's or a span's,
                // whose fields are types, no place in the slot (06 R1, 07 R1, R23; AQ262); nor a function value's or an
                // interface value's pair, an interface's fields its members' words (AQ437). By the shape, every shape
                // named (AQ295).
                if (!bytecode::record_holds_fields(bytecode::record_shape(bytecode::record(machine->program, record).kind)))
                {
                    return false;
                }
                if (_is_enumeration(machine, record))
                {
                    return !store && offset == 0 && type == static_cast<uint32_t>(bytecode::type_t::uint32);
                }
                if (_is_optional(machine, record))
                {
                    if (store)
                    {
                        return false;
                    }
                    if (offset == _presence_of(machine, record))
                    {
                        return type == static_cast<uint32_t>(bytecode::type_t::boolean) || type == static_cast<uint32_t>(bytecode::type_t::uint8);
                    }
                }
                bytecode::record_t row = bytecode::record(machine->program, record);
                core::view_t<const uint32_t> types = row.fields;
                if (row.kind == bytecode::record_kind_t::fixed)
                {
                    // A fixed array's element the offset falls in, by its element's size (005/06 R2).
                    uint64_t stride = _stride_of(machine, types.data[0]);
                    if (offset >= stride * row.length)
                    {
                        return false;
                    }
                    if (types.data[0] < bytecode::TYPE_COUNT)
                    {
                        return offset % stride == 0 && types.data[0] == type;
                    }
                    record = types.data[0] - bytecode::RECORD_BASE;
                    offset %= stride;
                    continue;
                }
                bool descended = false;
                for (uint32_t field = 0; field < types.count; field++)
                {
                    uint64_t at = machine->offsets.data[machine->field_first.data[record] + field];
                    uint32_t held = types.data[field];
                    if (held < bytecode::TYPE_COUNT)
                    {
                        if (at == offset)
                        {
                            return held == type;
                        }
                        continue;
                    }
                    uint32_t inner = held - bytecode::RECORD_BASE;
                    if (offset >= at && offset < at + _record_size(machine, inner))
                    {
                        record = inner;
                        offset -= at;
                        descended = true;
                        break;
                    }
                }
                if (!descended)
                {
                    return false;
                }
            }
        }

        // The function's slots inside the block, each of a record; the memory slots first, each aligned to its
        // record, at or past the previous one's end and inside the memory, so no two share a byte and a field's
        // bytes are only ever its own type's (AQ69).
        static bool _slots_hold(_machine_t *machine, const bytecode::function_t &function)
        {
            if (!_assumed(machine, assumption_t::structure, _inside(machine, function.slots.data, uint64_t(function.slots.count) * sizeof(bytecode::slot_t))))
            {
                return false;
            }
            uint64_t end = 0;
            bool others = false;
            for (uint32_t index = 0; index < function.slots.count; index++)
            {
                const bytecode::slot_t &slot = function.slots.data[index];
                bool held = slot.record < machine->layouts.count && static_cast<uint32_t>(slot.kind) < bytecode::SLOT_KIND_COUNT;
                if (held && slot.kind == bytecode::slot_kind_t::memory)
                {
                    const bytecode::layout_t &layout = machine->layouts.data[slot.record];
                    held = !others && slot.place >= end && slot.place % layout.alignment == 0 && uint64_t(slot.place) + layout.size <= function.memory_size;
                    end = uint64_t(slot.place) + layout.size;
                }
                // A memory slot that holds a string is in the counted run, and none other (005/05 R19).
                bool inside = index >= function.counted_first && index - function.counted_first < function.counted_count;
                held = held && (slot.kind != bytecode::slot_kind_t::memory || (machine->counted.data[slot.record] != 0) == inside);
                others = others || slot.kind != bytecode::slot_kind_t::memory;
                if (!_assumed(machine, assumption_t::memory, held))
                {
                    return false;
                }
            }
            bool run = function.counted_count == 0 ? function.counted_first == 0 : uint64_t(function.counted_first) + function.counted_count <= function.slots.count;
            return _assumed(machine, assumption_t::memory, function.memory_size <= bytecode::MEMORY_BYTES_MAXIMUM && run);
        }

        // The memory slot of `function` whose bytes hold `offset`, or UINT32_MAX.
        static uint32_t _slot_at(const _machine_t *machine, const bytecode::function_t &function, uint64_t offset)
        {
            for (uint32_t index = 0; index < function.slots.count; index++)
            {
                const bytecode::slot_t &slot = function.slots.data[index];
                if (slot.kind == bytecode::slot_kind_t::memory && offset >= slot.place && offset < uint64_t(slot.place) + _record_size(machine, slot.record))
                {
                    return index;
                }
            }
            return UINT32_MAX;
        }

        // The slot of `function` of `kind` at `place`: a struct parameter's or result's, by its ordinal; or UINT32_MAX.
        static uint32_t _slot_of(const bytecode::function_t &function, bytecode::slot_kind_t kind, uint32_t place)
        {
            for (uint32_t index = 0; index < function.slots.count; index++)
            {
                if (function.slots.data[index].kind == kind && function.slots.data[index].place == place)
                {
                    return index;
                }
            }
            return UINT32_MAX;
        }

        // A frame's counted run is written as the frame is made: the evaluator zeroes its memory whole, the zero bytes
        // `zero` writes, as the VM zeroes the callee record's run (plans/005-data 06 R41), so a slot of the run that no
        // instruction has written reads as zero, as the verifier holds it.
        static void _written_at_entry(_machine_t *machine, uint32_t slot_first, const bytecode::function_t &function)
        {
            for (uint32_t slot = function.counted_first; slot < function.counted_first + function.counted_count && slot < function.slots.count; slot++)
            {
                machine->written.data[slot_first + slot] = 1;
            }
        }

        // What a reference names: a frame's memory slot, by the frame's serial and the slot's index, or the entry
        // caller's struct, serial 0 and its index. Its bytes' first index in `memory` or `areas`, its record and its
        // written flag. False when it names no live slot.
        struct _referred_t
        {
            uint8_t *bytes;
            uint32_t record;
            uint8_t *written;
            bool field; // a field's, whose slot's written flag it never sets (R22a)
            // A span's scalar element (005/07 R28): `record` the span's, `scalar` the element's type.
            bool scalar_element;
            uint32_t scalar;
        };

        // What a row that wants a record of `wanted`, or with NO_RECORD one that is no struct, finds through a
        // reference to a struct that begins with it, down the first fields of structs alone (plans/008-speed 06 W9):
        // that record, a field's from then on. A struct that begins with none is left as it is, for the row's own
        // assumption.
        static void _begin_with(const _machine_t *machine, uint32_t wanted, _referred_t *referred)
        {
            uint32_t found = referred->record;
            while (!referred->scalar_element && found != wanted)
            {
                const bytecode::record_t row = bytecode::record(machine->program, found);
                if (row.kind != bytecode::record_kind_t::structure)
                {
                    break;
                }
                uint32_t inner = UINT32_MAX;
                for (uint32_t field = 0; field < row.fields.count; field++)
                {
                    inner = machine->offsets.data[machine->field_first.data[found] + field] == 0 && row.fields.data[field] >= bytecode::RECORD_BASE ? row.fields.data[field] - bytecode::RECORD_BASE : inner;
                }
                if (inner == UINT32_MAX)
                {
                    return;
                }
                found = inner;
            }
            if (found != referred->record && (wanted == bytecode::NO_RECORD || found == wanted))
            {
                referred->record = found;
                referred->field = true;
            }
        }

        // The enum whose tag lies at `offset` in a struct of `record`, or UINT32_MAX: down through the structs, the
        // fixed arrays and the optionals' values that hold the four bytes.
        static uint32_t _enumeration_at(const _machine_t *machine, uint32_t record, uint64_t offset)
        {
            for (uint32_t level = 0; level <= bytecode::RECORD_DEPTH_MAXIMUM; level++)
            {
                if (_is_enumeration(machine, record))
                {
                    return offset == 0 ? record : UINT32_MAX;
                }
                const bytecode::record_t row = bytecode::record(machine->program, record);
                if (!bytecode::record_holds_fields(bytecode::record_shape(row.kind)))
                {
                    return UINT32_MAX;
                }
                uint32_t held = UINT32_MAX;
                if (row.kind == bytecode::record_kind_t::fixed)
                {
                    const uint64_t stride = _stride_of(machine, row.fields.data[0]);
                    held = offset < stride * row.length ? row.fields.data[0] : UINT32_MAX;
                    offset = stride == 0 ? offset : offset % stride;
                }
                for (uint32_t field = 0; field < row.fields.count && held == UINT32_MAX && row.kind != bytecode::record_kind_t::fixed; field++)
                {
                    const uint64_t at = machine->offsets.data[machine->field_first.data[record] + field];
                    if (row.fields.data[field] >= bytecode::RECORD_BASE && offset >= at && offset < at + _record_size(machine, row.fields.data[field] - bytecode::RECORD_BASE))
                    {
                        held = row.fields.data[field];
                        offset -= at;
                    }
                }
                if (held == UINT32_MAX || held < bytecode::RECORD_BASE)
                {
                    return UINT32_MAX;
                }
                record = held - bytecode::RECORD_BASE;
            }
            return UINT32_MAX;
        }

        // The payload's record of an enum's case, or UINT32_MAX where it has none.
        static uint32_t _payload_of(const _machine_t *machine, uint32_t enumeration, uint32_t which)
        {
            const core::view_t<const uint32_t> cases = bytecode::record(machine->program, enumeration).fields;
            return which < cases.count && cases.data[which] >= bytecode::RECORD_BASE ? cases.data[which] - bytecode::RECORD_BASE : UINT32_MAX;
        }

        // The struct constants' places laid out, none filled (R41, 006/05 R16): the constants of no reference side by
        // side, each at a multiple of 8, so together at most the block's own constants and their gaps.
        static bool _lay_places(_machine_t *machine)
        {
            uint32_t count = bytecode::memory_constant_count(machine->program);
            if (!core::resize(&machine->place_first, count) || !core::resize(&machine->place_filled, count))
            {
                return false;
            }
            uint64_t total = 0;
            for (uint32_t index = 0; index < count; index++)
            {
                bytecode::memory_constant_t constant = bytecode::memory_constant(machine->program, index);
                bool placed = constant.references.count == 0;
                machine->place_first.data[index] = placed ? total : UINT64_MAX;
                machine->place_filled.data[index] = 0;
                total += placed ? (uint64_t{constant.bytes.count} + 7) / 8 * 8 : 0;
            }
            return total <= UINT32_MAX && core::resize(&machine->places, static_cast<uint32_t>(total));
        }

        static bool _map_of(_machine_t *machine, uint64_t word, _map_t **map);
        static uint8_t *_entry_of(_machine_t *machine, _map_t *map, uint32_t position);
        static bool _block_of(_machine_t *machine, uint64_t word, _block_t **block);

        static bool _resolve(_machine_t *machine, uint64_t bits, _referred_t *referred)
        {
            uint32_t serial = static_cast<uint32_t>(bits >> 32);
            uint32_t index = static_cast<uint32_t>(bits);
            if (serial == _FIELD_SERIAL)
            {
                if (index >= machine->fields.count)
                {
                    return false;
                }
                const _field_t field = machine->fields.data[index];
                if (!_resolve(machine, field.base, referred))
                {
                    return false;
                }
                referred->bytes += field.offset;
                referred->record = field.record;
                referred->field = true;
                referred->scalar_element = false;
                return true;
            }
            if (serial == _ELEMENT_SERIAL)
            {
                if (index >= machine->elements.count)
                {
                    return false;
                }
                const _element_t element = machine->elements.data[index];
                _referred_t base = {};
                if (!_resolve(machine, element.base, &base))
                {
                    return false;
                }
                uint64_t stride = _stride_of(machine, element.scalar_element ? element.scalar : bytecode::RECORD_BASE + element.record);
                if (element.optional)
                {
                    // An optional's value, where its optional stands, which holds one at every use: nothing written
                    // over the optional since the binding.
                    if (*base.written == 0 || !_is_optional(machine, base.record) || base.bytes[_presence_of(machine, base.record)] == 0)
                    {
                        return false;
                    }
                    *referred = {.bytes = base.bytes, .record = element.record, .written = &machine->always_written, .field = false};
                    return true;
                }
                if (element.payload)
                {
                    // Nothing written over the enum since: its tag is the binding's.
                    uint32_t tag = 0;
                    memcpy(&tag, base.bytes, sizeof(tag));
                    if (*base.written == 0 || !_is_enumeration(machine, base.record) || tag != element.word)
                    {
                        return false;
                    }
                    uint8_t *bytes = element.word == element.index ? base.bytes + machine->offsets.data[machine->field_first.data[base.record] + element.index] : machine->nothing;
                    *referred = {.bytes = bytes, .record = element.record, .written = &machine->always_written, .field = false};
                    return true;
                }
                if (element.map)
                {
                    // A map's value (R7), its pin held as an array's: the map's word and its bytes as the binding saw
                    // them, the position inside its entries, and a writable binding's map with one count.
                    uint64_t word = 0;
                    memcpy(&word, base.bytes, sizeof(word));
                    _map_t *map = nullptr;
                    if (word != element.word || !_map_of(machine, word, &map) || !_live_at(map, element.index) || map->bytes.data != element.storage || (element.writable && map->count != 1))
                    {
                        return false;
                    }
                    *referred = {.bytes = _entry_of(machine, map, static_cast<uint32_t>(element.index)) + _stride_of(machine, map->key), .record = element.record, .written = &machine->always_written, .field = false};
                    return true;
                }
                if (element.fixed)
                {
                    *referred = {.bytes = base.bytes + element.index * stride, .record = element.record, .written = &machine->always_written, .field = false, .scalar_element = element.scalar_element, .scalar = element.scalar};
                    return true;
                }
                // The pin, held here: the array's word and its storage as the binding saw them, the element inside.
                uint64_t word = 0;
                memcpy(&word, base.bytes, sizeof(word));
                _array_t *array = nullptr;
                if (word != element.word || !_array_of(machine, word, &array) || array == nullptr || element.index >= array->length || _elements_of(machine, array) != element.storage)
                {
                    return false;
                }
                // R43's writable pin (AQ209): from a writable binding to its last use, the array's storage has one
                // count and is its own, so a write through the reference is seen through no other value.
                if (element.writable && (array->count != 1 || array->owner != 0))
                {
                    return false;
                }
                *referred = {.bytes = _elements_of(machine, array) + element.index * stride, .record = element.record, .written = &machine->always_written, .field = false, .scalar_element = element.scalar_element, .scalar = element.scalar};
                return true;
            }
            if (serial == _RECEIVER_SERIAL)
            {
                // A member call's receiver (006/02 R6): its block live, and a `mutable` member's its own, its one
                // count, at every use, so a write through it is seen through no other interface value.
                if (index >= machine->receivers.count)
                {
                    return false;
                }
                const _receiver_t receiver = machine->receivers.data[index];
                _block_t *block = nullptr;
                if (!_block_of(machine, receiver.block, &block) || block == nullptr || (receiver.writable && block->count != 1))
                {
                    return false;
                }
                *referred = {.bytes = block->bytes.data, .record = receiver.record, .written = &machine->always_written, .field = false};
                return true;
            }
            if (serial == _CONSTANT_SERIAL)
            {
                // The machine's own copy, which no row writes: the reference is read-only.
                if (index >= machine->place_first.count || machine->place_filled.data[index] == 0)
                {
                    return false;
                }
                *referred = {.bytes = machine->places.data + machine->place_first.data[index], .record = bytecode::memory_constant(machine->program, index).record, .written = &machine->always_written, .field = false};
                return true;
            }
            if (serial == 0)
            {
                if (index >= machine->area_list.count)
                {
                    return false;
                }
                _area_t &area = machine->area_list.data[index];
                *referred = {.bytes = machine->areas.data + area.first, .record = area.record, .written = &area.written, .field = false};
                return true;
            }
            // Frames' serials increase from the entry's up, so the stack is searched by them.
            uint32_t low = 0;
            uint32_t high = machine->frames.count;
            while (low < high)
            {
                uint32_t middle = low + (high - low) / 2;
                if (machine->frames.data[middle].serial < serial)
                {
                    low = middle + 1;
                }
                else
                {
                    high = middle;
                }
            }
            if (low == machine->frames.count || machine->frames.data[low].serial != serial)
            {
                return false;
            }
            const _frame_t &frame = machine->frames.data[low];
            bytecode::function_t function = bytecode::function(machine->program, frame.function);
            if (index >= function.slots.count || function.slots.data[index].kind != bytecode::slot_kind_t::memory)
            {
                return false;
            }
            const bytecode::slot_t &slot = function.slots.data[index];
            *referred = {.bytes = machine->memory.data + frame.memory_first + slot.place, .record = slot.record, .written = machine->written.data + frame.slot_first + index, .field = false};
            return true;
        }

        // A reference resolved, and what a row that wants a record of `wanted` finds through it.
        static bool _resolved_as(_machine_t *machine, uint64_t bits, uint32_t wanted, _referred_t *referred)
        {
            const bool resolved = _resolve(machine, bits, referred);
            if (resolved)
            {
                _begin_with(machine, wanted, referred);
            }
            return resolved;
        }

        // A field's canonical bits as a register holds them, from its bytes.
        static uint64_t _field_bits(const uint8_t *at, uint32_t type)
        {
            bytecode::type_t scalar = static_cast<bytecode::type_t>(type);
            uint32_t width = static_cast<uint32_t>(bytecode::scalar_layout(scalar).size);
            uint64_t bits = 0;
            memcpy(&bits, at, width);
            if (bytecode::is_signed(scalar) && width < 8 && (bits >> (8 * width - 1)) & 1)
            {
                bits |= ~uint64_t{0} << (8 * width);
            }
            return bits;
        }

        // A level of a walk: a record, its next field, and its offset. The memory assumption holds every record at most
        // RECORD_DEPTH_MAXIMUM deep (R21) before a walk, so the stack holds it.
        static void _push_walk(_machine_t *machine, uint64_t entry, uint64_t offset)
        {
            PYCO_SCRIPT_ASSERT(machine->walk_count + 2 <= 2 * bytecode::RECORD_DEPTH_MAXIMUM, "a record's nesting within RECORD_DEPTH_MAXIMUM");
            machine->walk[machine->walk_count++] = entry;
            machine->walk[machine->walk_count++] = offset;
        }

        // ---- strings (plans/005-data 05) ---------------------------------------------------------------------------

        // A string's word's entry: a live one of the run's, or null for "", which the memory assumption holds.
        static bool _text_of(_machine_t *machine, uint64_t word, _text_t **text)
        {
            *text = nullptr;
            if (word == 0)
            {
                return true;
            }
            bool live = word - 1 < machine->texts.count && machine->texts.data[word - 1].count != 0;
            *text = live ? &machine->texts.data[word - 1] : nullptr;
            return _assumed(machine, assumption_t::memory, live);
        }

        static uint32_t _length_of(const _text_t *text)
        {
            return text == nullptr ? 0 : text->bytes.count;
        }

        static const uint8_t *_bytes_of(const _text_t *text)
        {
            return text == nullptr ? nullptr : text->bytes.data;
        }

        // A new string of the run's, counted once, its bytes `length` of them unset: its word, or 0 when refused.
        static uint64_t _new_text(_machine_t *machine, uint32_t length)
        {
            uint32_t index = 0;
            if (machine->free_texts.count > 0)
            {
                index = machine->free_texts.data[--machine->free_texts.count];
            }
            else
            {
                index = machine->texts.count;
                if (!core::push(&machine->texts, _text_t{.count = 0, .bytes = {.allocator = machine->texts.allocator}}))
                {
                    return 0;
                }
                if (!core::reserve(&machine->free_texts, machine->texts.capacity))
                {
                    machine->texts.count = index;
                    return 0;
                }
            }
            _text_t &made = machine->texts.data[index];
            if (!core::resize(&made.bytes, length))
            {
                machine->free_texts.data[machine->free_texts.count++] = index; // its room is still the list's
                return 0;
            }
            made.count = 1;
            return uint64_t{index} + 1;
        }

        static void _retain_text(_machine_t *machine, uint64_t word)
        {
            if (word != 0 && machine->texts.data[word - 1].count != _PROGRAMS)
            {
                machine->texts.data[word - 1].count++;
            }
        }

        static void _release_text(_machine_t *machine, uint64_t word)
        {
            if (word == 0 || machine->texts.data[word - 1].count == _PROGRAMS || --machine->texts.data[word - 1].count != 0)
            {
                return;
            }
            core::destroy(&machine->texts.data[word - 1].bytes);
            machine->texts.data[word - 1].bytes = {.allocator = machine->texts.allocator};
            // The free list has room for every entry: it is reserved with the table, below.
            machine->free_texts.data[machine->free_texts.count++] = static_cast<uint32_t>(word - 1);
        }

        // ---- arrays (plans/005-data 06) ----------------------------------------------------------------------------

        // An array's word's entry: a live one, or null for the empty array, which the memory assumption holds.
        static bool _array_of(_machine_t *machine, uint64_t word, _array_t **array)
        {
            *array = nullptr;
            if (word == 0)
            {
                return true;
            }
            bool live = word - 1 < machine->arrays.count && machine->arrays.data[word - 1].count != 0;
            *array = live ? &machine->arrays.data[word - 1] : nullptr;
            return _assumed(machine, assumption_t::memory, live);
        }

        static uint32_t _length_of(const _array_t *array)
        {
            return array == nullptr ? 0 : array->length;
        }

        // Whether a slice's bound register holds an integer (R24: any integer type; its signedness is the row's flag's,
        // which no set of bits can tell).
        static bool _slice_bound_held(uint8_t shadow)
        {
            return _is_set(shadow) && bytecode::set_in_class(bytecode::type_class_t::integer, _set_of(shadow));
        }

        // Whether a slice's bounds of `length` are in range (05's R20, 06's R24): each register whole as its row's
        // unsigned flag says, exact, so 0 <= first <= end <= length, the end one past `last` for `..=`; then its start
        // and end.
        static bool _slice_within(const uint64_t *registers, const bytecode::instruction_t &instruction, uint32_t length, uint32_t *start, uint32_t *end)
        {
            uint64_t first_bits = registers[bytecode::slice_first(instruction)];
            uint64_t last_bits = registers[bytecode::slice_last(instruction)];
            bool is_unsigned = bytecode::slice_unsigned(instruction);
            core::exact_integer_t first = is_unsigned ? core::exact_from_unsigned(first_bits) : core::exact_from_signed(static_cast<int64_t>(first_bits));
            core::exact_integer_t past = is_unsigned ? core::exact_from_unsigned(last_bits) : core::exact_from_signed(static_cast<int64_t>(last_bits));
            if (bytecode::slice_inclusive(instruction))
            {
                PYCO_SCRIPT_UNUSED(core::add(past, core::exact_from_signed(1), &past));
            }
            if (core::compare(first, core::exact_from_signed(0)) < 0 || core::compare(first, past) > 0 || core::compare(past, core::exact_from_unsigned(length)) > 0)
            {
                return false;
            }
            *start = static_cast<uint32_t>(first.magnitude.low);
            *end = static_cast<uint32_t>(past.magnitude.low);
            return true;
        }

        static uint64_t _stride_of(const _machine_t *machine, uint32_t element)
        {
            return element < bytecode::TYPE_COUNT ? bytecode::scalar_layout(static_cast<bytecode::type_t>(element)).size : machine->layouts.data[element - bytecode::RECORD_BASE].size;
        }

        // An array's first element: its own bytes, or a slice's owner's from its first.
        static uint8_t *_elements_of(_machine_t *machine, const _array_t *array)
        {
            if (array == nullptr)
            {
                return nullptr;
            }
            if (array->owner == 0)
            {
                return array->bytes.data;
            }
            return machine->arrays.data[array->owner - 1].bytes.data + array->first * _stride_of(machine, array->element);
        }

        // A new array of the run's, counted once, of `element`s, `length` of them and room for `capacity`, its bytes
        // zero: its word, or 0 when refused.
        static uint64_t _new_array(_machine_t *machine, uint32_t element, uint32_t length, uint64_t capacity)
        {
            uint32_t index = 0;
            if (machine->free_arrays.count > 0)
            {
                index = machine->free_arrays.data[--machine->free_arrays.count];
            }
            else
            {
                index = machine->arrays.count;
                if (!core::push(&machine->arrays, _array_t{.count = 0, .element = 0, .owner = 0, .first = 0, .length = 0, .capacity = 0, .bytes = {.allocator = machine->arrays.allocator}}))
                {
                    return 0;
                }
                if (!core::reserve(&machine->free_arrays, machine->arrays.capacity))
                {
                    machine->arrays.count = index;
                    return 0;
                }
            }
            _array_t &made = machine->arrays.data[index];
            uint64_t bytes = capacity * _stride_of(machine, element);
            if (bytes > UINT32_MAX || !core::resize(&made.bytes, static_cast<uint32_t>(bytes)))
            {
                machine->free_arrays.data[machine->free_arrays.count++] = index;
                return 0;
            }
            if (bytes > 0)
            {
                memset(made.bytes.data, 0, static_cast<size_t>(bytes));
            }
            made = {.count = 1, .element = element, .owner = 0, .first = 0, .length = length, .capacity = capacity, .bytes = made.bytes};
            return uint64_t{index} + 1;
        }

        static void _free_array(_machine_t *machine, uint64_t word)
        {
            _array_t &held = machine->arrays.data[word - 1];
            core::destroy(&held.bytes);
            held = {.count = 0, .element = 0, .owner = 0, .first = 0, .length = 0, .capacity = 0, .bytes = {.allocator = machine->arrays.allocator}};
            machine->free_arrays.data[machine->free_arrays.count++] = static_cast<uint32_t>(word - 1);
        }

        enum class _counting_t : uint8_t
        {
            retain,
            release,
            translate, // a constant's string and array indexes to the program's entries' words
        };

        static bool _count(_machine_t *machine, uint32_t record, uint8_t *bytes, _counting_t counting);
        static bool _map_of(_machine_t *machine, uint64_t word, _map_t **map);
        static bool _release_map(_machine_t *machine, uint64_t word);
        static bool _drain_releases(_machine_t *machine);
        static bool _block_of(_machine_t *machine, uint64_t word, _block_t **block);
        static bool _release_block(_machine_t *machine, uint64_t word);
        static void _free_block(_machine_t *machine, uint64_t word);
        static uint8_t *_entry_of(_machine_t *machine, _map_t *map, uint32_t position);
        static bool _count_part(_machine_t *machine, uint32_t type, uint8_t *at, _counting_t counting);
        static void _free_map(_machine_t *machine, uint64_t word);
        static bool _equal(_machine_t *machine, uint32_t record, const uint8_t *left, const uint8_t *right, bool *equal);
        static uint64_t _key_text(_machine_t *machine, uint32_t type, const uint8_t *at);

        // An array's word released (R5): its count down, and at 0 a slice's entry freed and its owner released (owners
        // never chain), a storage with no counted elements freed, and one with them queued through its entry's `owner`,
        // free at count 0. The outermost release drains the queue: each storage's elements released as records, which
        // may queue more, then the storage freed (06 R25): so the oracle too releases a tree of any depth flat, in no
        // native recursion, as the VM does. False when a word is no live entry's.
        static bool _release_array(_machine_t *machine, uint64_t word)
        {
            _array_t *array = nullptr;
            if (!_array_of(machine, word, &array))
            {
                return false;
            }
            if (array == nullptr || array->count == _PROGRAMS || --array->count != 0)
            {
                return true;
            }
            if (array->owner != 0)
            {
                uint64_t owner = array->owner;
                _free_array(machine, word);
                if (!_array_of(machine, owner, &array))
                {
                    return false;
                }
                if (array == nullptr || array->count == _PROGRAMS || --array->count != 0)
                {
                    return true;
                }
                word = owner;
            }
            uint32_t element = array->element;
            if (element < bytecode::RECORD_BASE || machine->counted.data[element - bytecode::RECORD_BASE] == 0 || array->length == 0)
            {
                _free_array(machine, word);
                return true;
            }
            array->owner = machine->release_queue;
            machine->release_queue = word;
            // The outermost release's drain takes it.
            return machine->releasing || _drain_releases(machine);
        }

        // R29's order (06 R25), the VM's `_hold_storage`: the array whose element is copied out held, its count up,
        // across the release of a slot that may hold its last count (`tree = tree.children[0]`, `.pop()`,
        // `.remove(0)`, `.last()`), so its elements stand for the copy; then let go by `_release_array`, which frees it
        // when that slot held it last. A program's array, never freed, is not counted. (aefc7c7's blocks_3: the oracle
        // read a freed storage.)
        static void _hold_array(_machine_t *machine, const uint8_t *slot)
        {
            uint64_t word = 0;
            memcpy(&word, slot, sizeof(word));
            _array_t *array = nullptr;
            if (_array_of(machine, word, &array) && array != nullptr && array->count != _PROGRAMS)
            {
                array->count++;
            }
        }

        static bool _let_go_array(_machine_t *machine, uint64_t word)
        {
            return _release_array(machine, word);
        }

        // The queued storages and maps, each one's elements, or keys and values, released as records, which may queue
        // more, then freed, until neither queue holds one (06 R25, 07 R12): so a tree of any depth through arrays and
        // maps is released flat. A release frees entries but never grows a table, so an entry read here stands.
        static bool _drain_releases(_machine_t *machine)
        {
            machine->releasing = true;
            bool held = true;
            while (held && (machine->release_queue != 0 || machine->map_release_queue != 0 || machine->block_release_queue != 0))
            {
                if (machine->block_release_queue != 0)
                {
                    // A block's held value released as a record, which may queue more, then the block freed (R7).
                    uint64_t queued = machine->block_release_queue;
                    machine->block_release_queue = machine->blocks.data[queued - 1].next;
                    machine->blocks.data[queued - 1].next = 0;
                    held = _count(machine, machine->blocks.data[queued - 1].held - bytecode::RECORD_BASE, machine->blocks.data[queued - 1].bytes.data, _counting_t::release);
                    _free_block(machine, queued);
                    continue;
                }
                if (machine->release_queue != 0)
                {
                    uint64_t storage = machine->release_queue;
                    machine->release_queue = machine->arrays.data[storage - 1].owner;
                    machine->arrays.data[storage - 1].owner = 0;
                    uint32_t held_element = machine->arrays.data[storage - 1].element;
                    uint64_t stride = _stride_of(machine, held_element);
                    for (uint32_t which = 0; which < machine->arrays.data[storage - 1].length && held; which++)
                    {
                        held = _count(machine, held_element - bytecode::RECORD_BASE, machine->arrays.data[storage - 1].bytes.data + which * stride, _counting_t::release);
                    }
                    _free_array(machine, storage);
                    continue;
                }
                uint64_t queued = machine->map_release_queue;
                _map_t *map = &machine->maps.data[queued - 1];
                machine->map_release_queue = map->next;
                map->next = 0;
                uint64_t key_size = _stride_of(machine, map->key);
                for (uint32_t position = 0; position < map->used && held; position++)
                {
                    if (map->dead.data[position] != 0)
                    {
                        continue;
                    }
                    uint8_t *entry = _entry_of(machine, map, position);
                    held = _count_part(machine, map->key, entry, _counting_t::release) && _count_part(machine, map->value, entry + key_size, _counting_t::release);
                }
                _free_map(machine, queued);
            }
            machine->releasing = false;
            return held;
        }

        // Each string and array a record at `bytes` holds, counted as `counting` says, on a walk stack of its own, so a
        // release that frees an array's elements may walk them: an optional's value only when present, an empty one's
        // zero, and an enum's case's payload by its tag. Each word is a live entry's, which the memory assumption
        // holds; false when one is not.
        static bool _count(_machine_t *machine, uint32_t record, uint8_t *bytes, _counting_t counting)
        {
            if (machine->counted.data[record] == 0)
            {
                return true;
            }
            uint64_t walk[2 * bytecode::RECORD_DEPTH_MAXIMUM];
            uint32_t walk_count = 0;
            walk[walk_count++] = uint64_t(record) << 32;
            walk[walk_count++] = 0;
            while (walk_count > 0)
            {
                uint64_t &top = walk[walk_count - 2];
                uint64_t base = walk[walk_count - 1];
                uint32_t held = static_cast<uint32_t>(top >> 32);
                uint32_t field = static_cast<uint32_t>(top);
                bytecode::record_t row = bytecode::record(machine->program, held);
                if (row.kind == bytecode::record_kind_t::interface)
                {
                    // An interface slot's block word (006/02 R2, R7): a constant's is zero, an absent optional's
                    // payload of one (AQ429), which the verifier holds and translation passes over; retained, or
                    // released.
                    walk_count -= 2;
                    uint64_t word = 0;
                    memcpy(&word, bytes + base, sizeof(word));
                    if (counting == _counting_t::translate)
                    {
                        if (!_assumed(machine, assumption_t::memory, word == 0))
                        {
                            return false;
                        }
                        continue;
                    }
                    _block_t *block = nullptr;
                    if (!_block_of(machine, word, &block))
                    {
                        return false;
                    }
                    if (counting == _counting_t::retain)
                    {
                        if (block != nullptr)
                        {
                            block->count++;
                        }
                    }
                    else if (!_release_block(machine, word))
                    {
                        return false;
                    }
                    continue;
                }
                if (row.kind == bytecode::record_kind_t::map)
                {
                    // A map's word (005/07): a program's index plus 1 as it stands, translated; retained or released.
                    walk_count -= 2;
                    uint64_t word = 0;
                    memcpy(&word, bytes + base, sizeof(word));
                    if (counting == _counting_t::translate)
                    {
                        if (!_assumed(machine, assumption_t::memory, word == 0 || word - 1 < bytecode::map_count(machine->program)))
                        {
                            return false;
                        }
                        continue;
                    }
                    _map_t *map = nullptr;
                    if (!_map_of(machine, word, &map))
                    {
                        return false;
                    }
                    if (counting == _counting_t::retain)
                    {
                        if (map != nullptr && map->count != _PROGRAMS)
                        {
                            map->count++;
                        }
                    }
                    else if (!_release_map(machine, word))
                    {
                        return false;
                    }
                    continue;
                }
                if (row.kind == bytecode::record_kind_t::string || row.kind == bytecode::record_kind_t::array)
                {
                    walk_count -= 2;
                    uint64_t word = 0;
                    memcpy(&word, bytes + base, sizeof(word));
                    bool string = row.kind == bytecode::record_kind_t::string;
                    if (counting == _counting_t::translate)
                    {
                        // The program's strings and arrays are their tables' first entries, so a constant's word, 0 for
                        // the empty one and else its index plus 1 (rule 1, 06-2b), is the run's word as it stands.
                        if (!string && !_assumed(machine, assumption_t::memory, word == 0 || word - 1 < bytecode::array_count(machine->program)))
                        {
                            return false;
                        }
                        continue;
                    }
                    if (string)
                    {
                        _text_t *text = nullptr;
                        if (!_text_of(machine, word, &text))
                        {
                            return false;
                        }
                        if (counting == _counting_t::retain)
                        {
                            _retain_text(machine, word);
                        }
                        else
                        {
                            _release_text(machine, word);
                        }
                        continue;
                    }
                    _array_t *array = nullptr;
                    if (!_array_of(machine, word, &array))
                    {
                        return false;
                    }
                    if (counting == _counting_t::retain)
                    {
                        if (array != nullptr && array->count != _PROGRAMS)
                        {
                            array->count++;
                        }
                    }
                    else if (!_release_array(machine, word))
                    {
                        return false;
                    }
                    continue;
                }
                if (row.kind == bytecode::record_kind_t::optional)
                {
                    // An empty optional's value is zero, its words the empty ones, which every counting leaves alone
                    // (rule 1, 06-2b: AQ152's skip no longer needed), so it is walked as a full one.
                    top = uint64_t(row.fields.data[0] - bytecode::RECORD_BASE) << 32;
                    continue;
                }
                if (row.kind == bytecode::record_kind_t::enumeration)
                {
                    uint64_t tag = _field_bits(bytes + base, static_cast<uint32_t>(bytecode::type_t::uint32));
                    if (!_assumed(machine, assumption_t::memory, tag < row.fields.count))
                    {
                        return false;
                    }
                    top = uint64_t(row.fields.data[tag] - bytecode::RECORD_BASE) << 32;
                    walk[walk_count - 1] = base + machine->offsets.data[machine->field_first.data[held] + tag];
                    continue;
                }
                if (field == _field_count(machine, held))
                {
                    walk_count -= 2;
                    continue;
                }
                top++;
                uint32_t type = 0;
                uint64_t place = _field_place(machine, held, field, &type);
                if (type >= bytecode::RECORD_BASE && machine->counted.data[type - bytecode::RECORD_BASE] != 0)
                {
                    PYCO_SCRIPT_ASSERT(walk_count + 2 <= 2 * bytecode::RECORD_DEPTH_MAXIMUM, "a record's nesting within RECORD_DEPTH_MAXIMUM");
                    walk[walk_count++] = uint64_t(type - bytecode::RECORD_BASE) << 32;
                    walk[walk_count++] = base + place;
                }
            }
            return true;
        }

        // The most elements of `stride` bytes an array holds, by R1's bounds on its length and its bytes.
        static uint64_t _most_elements(uint64_t stride)
        {
            uint64_t most = stride == 0 ? bytecode::ARRAY_LENGTH_MAXIMUM : (bytecode::ARRAY_BYTES_MAXIMUM - sizeof(bytecode::array_header_t)) / stride;
            return most > bytecode::ARRAY_LENGTH_MAXIMUM ? bytecode::ARRAY_LENGTH_MAXIMUM : most;
        }

        // The array at `slot` made its own with room for `room` elements, as the VM's `_unique` makes it (R5): itself
        // when its count is 1 and it has no owner, grown when its room is short; else a new array of its elements, a
        // counted one retained, the old released; its room by the one rule the VM calls (core::array_room, AQ485):
        // doubling from 4, or `reserving`, the room asked or twice the present room when that is more. Null past R1's
        // limits (`*limited`) or when refused.
        static _array_t *_own_array(_machine_t *machine, uint8_t *slot, uint32_t element, uint64_t room, bool *limited, bool reserving = false)
        {
            // A room past R1's bound refused before the doubling, which `reserve`'s count could overflow (005/06-2c).
            *limited = room > bytecode::ARRAY_LENGTH_MAXIMUM;
            if (*limited)
            {
                return nullptr;
            }
            uint64_t word = 0;
            memcpy(&word, slot, sizeof(word));
            _array_t *array = nullptr;
            if (!_array_of(machine, word, &array))
            {
                return nullptr;
            }
            uint64_t stride = _stride_of(machine, element);
            if (array != nullptr && array->count == 1 && array->owner == 0)
            {
                if (array->capacity >= room)
                {
                    return array;
                }
                uint64_t capacity = core::array_room(array->capacity, room, _most_elements(stride), reserving);
                if (room > bytecode::ARRAY_LENGTH_MAXIMUM || capacity > bytecode::ARRAY_LENGTH_MAXIMUM || sizeof(bytecode::array_header_t) + capacity * stride > bytecode::ARRAY_BYTES_MAXIMUM)
                {
                    *limited = true;
                    return nullptr;
                }
                uint32_t before = array->bytes.count;
                if (!core::resize(&array->bytes, static_cast<uint32_t>(capacity * stride)))
                {
                    return nullptr;
                }
                memset(array->bytes.data + before, 0, array->bytes.count - before);
                array->capacity = capacity;
                return array;
            }
            uint32_t length = _length_of(array);
            uint64_t wanted = room > length ? room : length;
            // A shared array's room, refused above as an owned one's is (AQ242).
            uint64_t capacity = core::array_room(reserving && array != nullptr ? array->capacity : 0, wanted, _most_elements(stride), reserving);
            if (length > bytecode::ARRAY_LENGTH_MAXIMUM || capacity > bytecode::ARRAY_LENGTH_MAXIMUM || sizeof(bytecode::array_header_t) + capacity * stride > bytecode::ARRAY_BYTES_MAXIMUM)
            {
                *limited = true;
                return nullptr;
            }
            uint64_t made = _new_array(machine, element, length, capacity);
            if (made == 0)
            {
                return nullptr;
            }
            // The table may have moved: the old entry is found again by its word.
            _array_t *old = word == 0 ? nullptr : &machine->arrays.data[word - 1];
            if (length > 0)
            {
                memcpy(machine->arrays.data[made - 1].bytes.data, _elements_of(machine, old), length * stride);
                if (element >= bytecode::RECORD_BASE && machine->counted.data[element - bytecode::RECORD_BASE] != 0)
                {
                    for (uint32_t which = 0; which < length; which++)
                    {
                        if (!_count(machine, element - bytecode::RECORD_BASE, machine->arrays.data[made - 1].bytes.data + which * stride, _counting_t::retain))
                        {
                            return nullptr;
                        }
                    }
                }
            }
            memcpy(slot, &made, sizeof(made));
            if (!_release_array(machine, word))
            {
                return nullptr;
            }
            return &machine->arrays.data[made - 1];
        }

        // ---- maps (plans/005-data 07) -------------------------------------------------------------------------------

        // A map's word's entry: a live one, or null for the empty map, which the memory assumption holds.
        static bool _map_of(_machine_t *machine, uint64_t word, _map_t **map)
        {
            *map = nullptr;
            if (word == 0)
            {
                return true;
            }
            bool live = word - 1 < machine->maps.count && machine->maps.data[word - 1].count != 0;
            *map = live ? &machine->maps.data[word - 1] : nullptr;
            return _assumed(machine, assumption_t::memory, live);
        }

        static uint32_t _length_of(const _map_t *map)
        {
            return map == nullptr ? 0 : map->length;
        }

        // An entry's size: its key's, then its value's, packed.
        static uint64_t _entry_size(const _machine_t *machine, const _map_t *map)
        {
            return _stride_of(machine, map->key) + _stride_of(machine, map->value);
        }

        static uint8_t *_entry_of(_machine_t *machine, _map_t *map, uint32_t position)
        {
            return map->bytes.data + uint64_t{position} * _entry_size(machine, map);
        }

        // Whether `position`, an int32's bits, names a live entry of the map's block (AQ255, R22): below its used
        // entries and not dead, as the VM's `_live_entry` decides.
        static bool _live_at(const _map_t *map, uint64_t position)
        {
            return map != nullptr && position < map->used && map->dead.data[position] == 0;
        }

        // The position of the block's first live entry, or its used count when none is.
        static uint32_t _first_live(const _map_t *map)
        {
            uint32_t at = 0;
            while (at < map->used && map->dead.data[at] != 0)
            {
                at++;
            }
            return at;
        }

        // R2's compaction bound on counts alone, the VM's (`_map_compacts`): past it a block of `used` entries,
        // `length` of them live, is compacted.
        static bool _map_compacts(uint32_t used, uint32_t length)
        {
            return used - length > length && used >= 8;
        }

        // A block compacted in place, as the VM's `_compact_map`: its live entries moved down in order, renumbered,
        // its room kept.
        static void _compact_map(_machine_t *machine, _map_t *map)
        {
            uint64_t size = _entry_size(machine, map);
            uint32_t kept = 0;
            for (uint32_t at = 0; at < map->used; at++)
            {
                if (map->dead.data[at] != 0)
                {
                    continue;
                }
                if (kept != at)
                {
                    memmove(_entry_of(machine, map, kept), _entry_of(machine, map, at), static_cast<size_t>(size));
                }
                kept++;
            }
            map->used = kept;
            map->bytes.count = static_cast<uint32_t>(uint64_t{kept} * size);
            map->dead.count = kept;
            if (kept > 0)
            {
                memset(map->dead.data, 0, kept);
            }
        }

        // A key's or a value's counts, a record's alone.
        static bool _count_part(_machine_t *machine, uint32_t type, uint8_t *at, _counting_t counting)
        {
            return type < bytecode::RECORD_BASE || _count(machine, type - bytecode::RECORD_BASE, at, counting);
        }

        // A new empty map of the run's, counted once: its word, or 0 when refused.
        static uint64_t _new_map(_machine_t *machine, uint32_t key, uint32_t value)
        {
            uint32_t index = 0;
            if (machine->free_maps.count > 0)
            {
                index = machine->free_maps.data[--machine->free_maps.count];
            }
            else
            {
                index = machine->maps.count;
                if (!core::push(&machine->maps, _map_t{.count = 0, .key = 0, .value = 0, .length = 0, .bytes = {.allocator = machine->maps.allocator}, .next = 0, .used = 0, .capacity = 0, .dead = {.allocator = machine->maps.allocator}}))
                {
                    return 0;
                }
                if (!core::reserve(&machine->free_maps, machine->maps.capacity))
                {
                    machine->maps.count = index;
                    return 0;
                }
            }
            _map_t &made = machine->maps.data[index];
            made = {.count = 1, .key = key, .value = value, .length = 0, .bytes = {.allocator = machine->maps.allocator}, .next = 0, .used = 0, .capacity = 0, .dead = {.allocator = machine->maps.allocator}};
            return uint64_t{index} + 1;
        }

        static void _free_map(_machine_t *machine, uint64_t word)
        {
            _map_t &held = machine->maps.data[word - 1];
            core::destroy(&held.bytes);
            core::destroy(&held.dead);
            held = {.count = 0, .key = 0, .value = 0, .length = 0, .bytes = {.allocator = machine->maps.allocator}, .next = 0, .used = 0, .capacity = 0, .dead = {.allocator = machine->maps.allocator}};
            machine->free_maps.data[machine->free_maps.count++] = static_cast<uint32_t>(word - 1);
        }

        // An interface slot's block word (006/02): 0, or a live entry's index plus 1, which the memory assumption
        // holds.
        static bool _block_of(_machine_t *machine, uint64_t word, _block_t **block)
        {
            *block = nullptr;
            if (word == 0)
            {
                return true;
            }
            bool live = word - 1 < machine->blocks.count && machine->blocks.data[word - 1].count != 0;
            *block = live ? &machine->blocks.data[word - 1] : nullptr;
            return _assumed(machine, assumption_t::memory, live);
        }

        // A new block holding `held`, its count 1, its bytes zero, `size` of them; 0 when the allocator refused.
        static uint64_t _new_block(_machine_t *machine, uint32_t held, uint64_t size)
        {
            uint32_t index = 0;
            if (machine->free_blocks.count > 0)
            {
                index = machine->free_blocks.data[--machine->free_blocks.count];
            }
            else
            {
                index = machine->blocks.count;
                if (!core::push(&machine->blocks, _block_t{.count = 0, .held = 0, .bytes = {.allocator = machine->blocks.allocator}, .next = 0}))
                {
                    return 0;
                }
                if (!core::reserve(&machine->free_blocks, machine->blocks.capacity))
                {
                    machine->blocks.count = index;
                    return 0;
                }
            }
            _block_t &made = machine->blocks.data[index];
            if (!core::resize(&made.bytes, static_cast<uint32_t>(size)))
            {
                machine->free_blocks.data[machine->free_blocks.count++] = index;
                return 0;
            }
            memset(made.bytes.data, 0, static_cast<size_t>(size));
            made.count = 1;
            made.held = held;
            made.next = 0;
            return uint64_t{index} + 1;
        }

        static void _free_block(_machine_t *machine, uint64_t word)
        {
            _block_t &held = machine->blocks.data[word - 1];
            core::destroy(&held.bytes);
            held = {.count = 0, .held = 0, .bytes = {.allocator = machine->blocks.allocator}, .next = 0};
            machine->free_blocks.data[machine->free_blocks.count++] = static_cast<uint32_t>(word - 1);
        }

        // A block's word released (R7): its count down, and at 0 freed when it holds nothing counted, else queued
        // through its `next` for the outermost release's drain, as a storage is, so a chain of interface values of
        // any depth is released in no native recursion.
        static bool _release_block(_machine_t *machine, uint64_t word)
        {
            _block_t *block = nullptr;
            if (!_block_of(machine, word, &block))
            {
                return false;
            }
            if (block == nullptr || --block->count != 0)
            {
                return true;
            }
            if (block->held < bytecode::RECORD_BASE || machine->counted.data[block->held - bytecode::RECORD_BASE] == 0)
            {
                _free_block(machine, word);
                return true;
            }
            block->next = machine->block_release_queue;
            machine->block_release_queue = word;
            return machine->releasing || _drain_releases(machine);
        }

        // A map's word released (R8): its count down, and at 0 freed when its entries hold nothing counted, else
        // queued through its `next`, as a storage is (07 R12): the outermost release drains the queues
        // (`_drain_releases`), so a type holding a map of itself, a chain of any depth, is released in no native
        // recursion.
        static bool _release_map(_machine_t *machine, uint64_t word)
        {
            _map_t *map = nullptr;
            if (!_map_of(machine, word, &map))
            {
                return false;
            }
            if (map == nullptr || map->count == _PROGRAMS || --map->count != 0)
            {
                return true;
            }
            bool counted = (map->key >= bytecode::RECORD_BASE && machine->counted.data[map->key - bytecode::RECORD_BASE] != 0) ||
                           (map->value >= bytecode::RECORD_BASE && machine->counted.data[map->value - bytecode::RECORD_BASE] != 0);
            if (!counted || map->length == 0)
            {
                _free_map(machine, word);
                return true;
            }
            map->next = machine->map_release_queue;
            machine->map_release_queue = word;
            return machine->releasing || _drain_releases(machine);
        }

        // The map at `slot` made its own (R8), as the VM's `_own_map` (AQ255): itself when its count is 1, an insert's
        // (`growing`) into a full block first compacted in place past R2's bound and then, still full, its room doubled
        // with its entries and their numbers kept; else a copy of its live entries in order, compacted, its room 4
        // doubled until it holds them and, growing, one more, each counted key and value retained, the old released.
        // Null past R1's length when `growing` (`*limited`), or when refused.
        static _map_t *_own_map(_machine_t *machine, uint8_t *slot, uint32_t key, uint32_t value, bool growing, bool *limited)
        {
            uint64_t word = 0;
            memcpy(&word, slot, sizeof(word));
            _map_t *map = nullptr;
            if (!_map_of(machine, word, &map))
            {
                return nullptr;
            }
            *limited = growing && uint64_t{_length_of(map)} + 1 > bytecode::MAP_LENGTH_MAXIMUM;
            if (*limited)
            {
                return nullptr;
            }
            if (map != nullptr && map->count == 1)
            {
                if (growing && map->used == map->capacity && _map_compacts(map->used, map->length))
                {
                    _compact_map(machine, map);
                }
                if (growing && map->used == map->capacity)
                {
                    map->capacity = map->capacity == 0 ? 4 : 2 * map->capacity;
                }
                return map;
            }
            uint64_t made = _new_map(machine, key, value);
            if (made == 0)
            {
                return nullptr;
            }
            // The table may have moved: the old entry is found again by its word.
            _map_t *old = word == 0 ? nullptr : &machine->maps.data[word - 1];
            _map_t *own = &machine->maps.data[made - 1];
            uint32_t length = _length_of(old);
            uint64_t size = _entry_size(machine, own);
            uint64_t bytes = uint64_t{length} * size;
            if (bytes > UINT32_MAX || !core::resize(&own->bytes, static_cast<uint32_t>(bytes)) || !core::resize(&own->dead, length))
            {
                _free_map(machine, made);
                return nullptr;
            }
            uint32_t kept = 0;
            for (uint32_t at = 0; old != nullptr && at < old->used; at++)
            {
                if (old->dead.data[at] == 0)
                {
                    memcpy(own->bytes.data + uint64_t{kept++} * size, old->bytes.data + uint64_t{at} * size, static_cast<size_t>(size));
                }
            }
            if (length > 0)
            {
                memset(own->dead.data, 0, length);
            }
            uint64_t capacity = 4;
            while (capacity < uint64_t{length} + (growing ? 1 : 0))
            {
                capacity *= 2;
            }
            own->length = length;
            own->used = length;
            own->capacity = static_cast<uint32_t>(capacity);
            uint64_t key_size = _stride_of(machine, key);
            for (uint32_t position = 0; position < length; position++)
            {
                uint8_t *entry = _entry_of(machine, &machine->maps.data[made - 1], position);
                if (!_count_part(machine, key, entry, _counting_t::retain) || !_count_part(machine, value, entry + key_size, _counting_t::retain))
                {
                    return nullptr;
                }
            }
            memcpy(slot, &made, sizeof(made));
            if (!_release_map(machine, word))
            {
                return nullptr;
            }
            return &machine->maps.data[made - 1];
        }

        // The position of the live entry whose key equals `key` in `map`, by a scan of its block, or UINT32_MAX when
        // none does (AQ255): a scalar's by its bytes, which hold no float (07 R3), a record's by the oracle's `==`.
        // False when refused.
        static bool _map_find(_machine_t *machine, _map_t *map, const uint8_t *key, uint32_t *position)
        {
            *position = UINT32_MAX;
            if (map == nullptr)
            {
                return true;
            }
            uint64_t key_size = _stride_of(machine, map->key);
            for (uint32_t at = 0; at < map->used; at++)
            {
                if (map->dead.data[at] != 0)
                {
                    continue;
                }
                const uint8_t *held = _entry_of(machine, map, at);
                bool equal = false;
                if (map->key < bytecode::TYPE_COUNT)
                {
                    equal = memcmp(held, key, static_cast<size_t>(key_size)) == 0;
                }
                else if (!_equal(machine, map->key - bytecode::RECORD_BASE, held, key, &equal))
                {
                    return false;
                }
                if (equal)
                {
                    *position = at;
                    return true;
                }
            }
            return true;
        }

        // The program's maps as the run's first entries (R15): each inside the block, its record a map's, its size its
        // keys' rounded up to 8 and its values', its words translated, as the loader's blocks hold them. False when the
        // allocator refused.
        static bool _prepare_maps(_machine_t *machine)
        {
            uint32_t count = bytecode::map_count(machine->program);
            if (!core::reserve(&machine->maps, count) || !core::reserve(&machine->free_maps, count))
            {
                return false;
            }
            for (uint32_t index = 0; index < count; index++)
            {
                bytecode::map_constant_t held = bytecode::map_constant(machine->program, index);
                bool typed = held.record < machine->layouts.count && bytecode::record(machine->program, held.record).kind == bytecode::record_kind_t::map;
                if (!_assumed(machine, assumption_t::structure, _inside(machine, held.bytes.data, held.bytes.count)) || !_assumed(machine, assumption_t::memory, typed))
                {
                    return true;
                }
                core::view_t<const uint32_t> types = bytecode::record(machine->program, held.record).fields;
                uint32_t key = types.data[0];
                uint32_t value = types.data[1];
                uint64_t key_size = _stride_of(machine, key);
                uint64_t value_size = _stride_of(machine, value);
                uint64_t values_at = bytecode::map_values_offset(held.length, key_size);
                if (!_assumed(machine, assumption_t::memory, held.bytes.count == (held.length == 0 ? 0 : values_at + uint64_t{held.length} * value_size)))
                {
                    return true;
                }
                // A program's map with room for its length, none dead (AQ255, the loader's block).
                _map_t made = {.count = _PROGRAMS, .key = key, .value = value, .length = held.length, .bytes = {.allocator = machine->maps.allocator}, .next = 0, .used = held.length, .capacity = held.length,
                               .dead = {.allocator = machine->maps.allocator}};
                uint64_t bytes = uint64_t{held.length} * (key_size + value_size);
                if (bytes > UINT32_MAX || !core::resize(&made.bytes, static_cast<uint32_t>(bytes)) || !core::resize(&made.dead, held.length) || !core::push(&machine->maps, made))
                {
                    core::destroy(&made.bytes);
                    core::destroy(&made.dead);
                    return false;
                }
                if (held.length > 0)
                {
                    memset(machine->maps.data[index].dead.data, 0, held.length);
                }
                for (uint32_t position = 0; position < held.length; position++)
                {
                    uint8_t *entry = _entry_of(machine, &machine->maps.data[index], position);
                    memcpy(entry, held.bytes.data + position * key_size, static_cast<size_t>(key_size));
                    memcpy(entry + key_size, held.bytes.data + values_at + position * value_size, static_cast<size_t>(value_size));
                    if (!_count_part(machine, key, entry, _counting_t::translate) || !_count_part(machine, value, entry + key_size, _counting_t::translate))
                    {
                        return true;
                    }
                }
            }
            return true;
        }

        // The program's arrays as the run's first entries (R1): each inside the block, its element a scalar or a
        // record, its size its length times its element's, its words translated to entries, an array's to an earlier
        // one's, as verify's copy makes them. False when the allocator refused.
        static bool _prepare_arrays(_machine_t *machine)
        {
            uint32_t count = bytecode::array_count(machine->program);
            if (!core::reserve(&machine->arrays, count) || !core::reserve(&machine->free_arrays, count))
            {
                return false;
            }
            for (uint32_t index = 0; index < count; index++)
            {
                bytecode::array_constant_t held = bytecode::array_constant(machine->program, index);
                bool typed = held.element < bytecode::TYPE_COUNT || (held.element >= bytecode::RECORD_BASE && held.element - bytecode::RECORD_BASE < machine->layouts.count);
                if (!_assumed(machine, assumption_t::structure, _inside(machine, held.bytes.data, held.bytes.count)) || !_assumed(machine, assumption_t::memory, typed && uint64_t{held.length} * _stride_of(machine, held.element) == held.bytes.count))
                {
                    return true;
                }
                _array_t made = {.count = _PROGRAMS, .element = held.element, .owner = 0, .first = 0, .length = held.length, .capacity = held.length, .bytes = {.allocator = machine->arrays.allocator}};
                if (!core::resize(&made.bytes, held.bytes.count) || !core::push(&machine->arrays, made))
                {
                    core::destroy(&made.bytes);
                    return false;
                }
                if (held.bytes.count > 0)
                {
                    memcpy(machine->arrays.data[index].bytes.data, held.bytes.data, held.bytes.count);
                }
                if (held.element >= bytecode::RECORD_BASE)
                {
                    uint64_t stride = _stride_of(machine, held.element);
                    for (uint32_t which = 0; which < held.length; which++)
                    {
                        if (!_count(machine, held.element - bytecode::RECORD_BASE, machine->arrays.data[index].bytes.data + which * stride, _counting_t::translate))
                        {
                            return true;
                        }
                    }
                }
            }
            return true;
        }

        // The program's strings as the run's first entries, each inside the block, of the program's count, its
        // capacity its length, below 2^31 bytes and valid UTF-8 (R1, R10, the memory assumption), with the free list's
        // room. False when the allocator refused.
        static bool _prepare_texts(_machine_t *machine)
        {
            uint32_t count = bytecode::string_count(machine->program);
            if (!core::reserve(&machine->texts, count))
            {
                return false;
            }
            for (uint32_t index = 0; index < count; index++)
            {
                const bytecode::string_header_t *header = bytecode::string(machine->program, index);
                if (!_assumed(machine, assumption_t::structure, _inside(machine, header, sizeof(*header)) && _inside(machine, header, sizeof(*header) + uint64_t{header->length})))
                {
                    return true;
                }
                const char *bytes = reinterpret_cast<const char *>(header + 1);
                if (!_assumed(machine, assumption_t::memory, header->count == bytecode::STRING_PROGRAMS && header->capacity == header->length && header->length <= bytecode::STRING_BYTES_MAXIMUM &&
                                                                  core::valid_utf8_length(bytes, header->length) == header->length))
                {
                    return true;
                }
                _text_t made = {.count = _PROGRAMS, .bytes = {.allocator = machine->texts.allocator}};
                bool kept = core::resize(&made.bytes, header->length) && core::push(&machine->texts, made);
                if (!kept)
                {
                    core::destroy(&made.bytes);
                    return false;
                }
                if (header->length > 0)
                {
                    memcpy(machine->texts.data[index].bytes.data, bytes, header->length);
                }
            }
            return true;
        }

        // Room on the free list for every entry the table holds, so a release never allocates.
        static bool _hold_texts(_machine_t *machine)
        {
            return core::reserve(&machine->free_texts, machine->texts.capacity);
        }

        // A frame's strings released, each of its memory slots' (R3); its parameters' and results' are its caller's. A
        // string's or an array's slot is one word, whose 0 holds nothing to release, so it is tested before the walk
        // (plans/005-data 06 R42), as the VM does.
        static bool _release_frame(_machine_t *machine, const _frame_t &frame)
        {
            bytecode::function_t function = bytecode::function(machine->program, frame.function);
            bool held = true;
            for (uint32_t slot = 0; slot < function.slots.count && held; slot++)
            {
                const bytecode::slot_t &row = function.slots.data[slot];
                if (row.kind != bytecode::slot_kind_t::memory)
                {
                    continue;
                }
                uint8_t *at = machine->memory.data + frame.memory_first + row.place;
                bytecode::record_kind_t kind = bytecode::record(machine->program, row.record).kind;
                uint64_t word = 1;
                if (kind == bytecode::record_kind_t::string || kind == bytecode::record_kind_t::array)
                {
                    memcpy(&word, at, sizeof(word));
                }
                held = word == 0 || _count(machine, row.record, at, _counting_t::release);
            }
            return held;
        }

        // AQ204: `times` walks of `record`'s counted leaves paid before a row does any of them, in the `counted`
        // class, so a refusal leaves no walk half done: each row pays every walk it makes up front, a retain and a
        // release together. False when the input's count would pass its limit.
        static bool _pay_walks(_machine_t *machine, uint32_t record, uint64_t times)
        {
            return _pay(machine, unpaid_class_t::counted, times * machine->counted_bytes.data[record]);
        }

        // The counted leaves `_release_frame` walks for `frame`, as it walks them: each memory slot's, a string's or an
        // array's word only when it is not 0 (R42).
        static uint64_t _frame_walks(const _machine_t *machine, const _frame_t &frame)
        {
            bytecode::function_t function = bytecode::function(machine->program, frame.function);
            uint64_t bytes = 0;
            for (uint32_t slot = 0; slot < function.slots.count; slot++)
            {
                const bytecode::slot_t &row = function.slots.data[slot];
                if (row.kind != bytecode::slot_kind_t::memory || machine->counted.data[row.record] == 0)
                {
                    continue;
                }
                const uint8_t *at = machine->memory.data + frame.memory_first + row.place;
                bytecode::record_kind_t kind = bytecode::record(machine->program, row.record).kind;
                uint64_t word = 1;
                if (kind == bytecode::record_kind_t::string || kind == bytecode::record_kind_t::array)
                {
                    memcpy(&word, at, sizeof(word));
                }
                bytes += word == 0 ? 0 : machine->counted_bytes.data[row.record];
            }
            return bytes;
        }

        // Whether a struct constant has one form, into `canonical`: each field canonical for its type, and every byte
        // no field covers zero (AQ67), walked on the walk stack (K3), the fields in increasing offset. Always true: the
        // stack is the machine's own.
        // A struct's scalars in field order from its bytes, appended to `leaves`, each its field's canonical bits. An
        // enum's as the IR holds it (005/03 R9): its tag, then every case's payload, its tag's case from the union and
        // every other zero, walked with no bytes. A string's its bytes into `text`, its leaf their first offset there
        // above its length. An array's as the IR's interpreter gives one (005/06): each element's leaves gathered,
        // its own arrays going to `elements` as they close, then the gathered leaves after them, its leaf their first
        // there above its length (post-order).
        //
        // One loop over a walk of its own (06 R46: a type that holds an array of itself nests as deep as its data, so
        // no walk over a value recurses). An entry is a record at its bytes and its next field, or, at _ARRAY_ENTRY,
        // an open array and its next element. An open array's elements' leaves are gathered in a scratch stack, each
        // array's above its parent's, and its own leaf goes at the place it was met: in the scratch while another
        // array is open, else in `leaves`.
        constexpr uint32_t _ARRAY_ENTRY = UINT32_MAX;

        // A map's entries, gathered as an array's elements are: each key's leaves, then its value's (005/07), as the
        // interpreter's outcome holds them.
        constexpr uint32_t _MAP_ENTRY = UINT32_MAX - 1;

        struct _leaf_entry_t
        {
            uint32_t record;       // _ARRAY_ENTRY for an array, _MAP_ENTRY for a map
            uint32_t field;        // a record's next field, an array's next element, a map's next key or value
            const uint8_t *at;     // a record's bytes, nullptr for an inactive case's (its leaves zero)
            const _array_t *array; // an array's
            uint32_t start;        // an array's or a map's: its gathered leaves' first in the scratch
            uint32_t place;        // an array's or a map's: its own leaf's
            uint64_t map;          // a map's word
        };

        static bool _leaves_of(_machine_t *machine, uint32_t record, const uint8_t *bytes, core::array_t<uint64_t> *leaves, core::array_t<uint8_t> *text, core::array_t<uint64_t> *elements)
        {
            core::array_t<_leaf_entry_t> walk = {.allocator = elements->allocator};
            core::array_t<uint64_t> scratch = {.allocator = elements->allocator};
            uint32_t arrays = 0; // the arrays open, whose leaves go to the scratch
            bool kept = core::push(&walk, _leaf_entry_t{.record = record, .field = 0, .at = bytes, .array = nullptr, .start = 0, .place = 0, .map = 0});
            bool broken = false; // a broken assumption ends the walk; the outcome is the assumption's
            while (kept && !broken && walk.count > 0)
            {
                _leaf_entry_t top = walk.data[walk.count - 1];
                core::array_t<uint64_t> *into = arrays > 0 ? &scratch : leaves;
                if (top.record == _MAP_ENTRY)
                {
                    _map_t *map = &machine->maps.data[top.map - 1];
                    if (top.field % 2 == 0 && top.field < 2 * map->used && map->dead.data[top.field / 2] != 0)
                    {
                        walk.data[walk.count - 1].field += 2; // a dead entry passed over (AQ255)
                        continue;
                    }
                    if (top.field == 2 * map->used)
                    {
                        // Closed as an array is: its gathered leaves to `elements`, its own leaf at its place.
                        uint32_t first = elements->count;
                        for (uint32_t leaf = top.start; leaf < scratch.count && kept; leaf++)
                        {
                            kept = core::push(elements, scratch.data[leaf]);
                        }
                        scratch.count = top.start;
                        walk.count--;
                        arrays--;
                        (arrays > 0 ? &scratch : leaves)->data[top.place] = uint64_t{first} << 32 | map->length;
                        continue;
                    }
                    walk.data[walk.count - 1].field++;
                    bool key = top.field % 2 == 0;
                    uint32_t type = key ? map->key : map->value;
                    const uint8_t *at = _entry_of(machine, map, top.field / 2) + (key ? 0 : _stride_of(machine, map->key));
                    kept = type < bytecode::TYPE_COUNT ? core::push(&scratch, _field_bits(at, type))
                                                       : core::push(&walk, _leaf_entry_t{.record = type - bytecode::RECORD_BASE, .field = 0, .at = at, .array = nullptr, .start = 0, .place = 0, .map = 0});
                    continue;
                }
                if (top.record == _ARRAY_ENTRY)
                {
                    if (top.field == top.array->length)
                    {
                        // Closed: its gathered leaves to `elements`, its own leaf at its place.
                        uint32_t first = elements->count;
                        for (uint32_t leaf = top.start; leaf < scratch.count && kept; leaf++)
                        {
                            kept = core::push(elements, scratch.data[leaf]);
                        }
                        scratch.count = top.start;
                        walk.count--;
                        arrays--;
                        (arrays > 0 ? &scratch : leaves)->data[top.place] = uint64_t{first} << 32 | top.array->length;
                        continue;
                    }
                    walk.data[walk.count - 1].field++;
                    uint32_t type = top.array->element;
                    const uint8_t *at = _elements_of(machine, top.array) + top.field * _stride_of(machine, type);
                    kept = type < bytecode::TYPE_COUNT ? core::push(&scratch, _field_bits(at, type)) : core::push(&walk, _leaf_entry_t{.record = type - bytecode::RECORD_BASE, .field = 0, .at = at, .array = nullptr, .start = 0, .place = 0, .map = 0});
                    continue;
                }
                uint32_t held = top.record;
                uint32_t field = top.field;
                const uint8_t *base = top.at;
                core::view_t<const uint32_t> types = bytecode::record(machine->program, held).fields;
                if (bytecode::record(machine->program, held).kind == bytecode::record_kind_t::string)
                {
                    // An inactive case's string is "".
                    walk.count--;
                    uint64_t word = 0;
                    if (base != nullptr)
                    {
                        memcpy(&word, base, sizeof(word));
                    }
                    _text_t *held_text = nullptr;
                    if (!_text_of(machine, word, &held_text))
                    {
                        broken = true;
                        break;
                    }
                    uint32_t offset = text->count;
                    uint32_t length = _length_of(held_text);
                    kept = core::resize(text, offset + length) && core::push(into, uint64_t{offset} << 32 | length);
                    if (kept && length > 0)
                    {
                        memcpy(text->data + offset, _bytes_of(held_text), length);
                    }
                    continue;
                }
                if (bytecode::record(machine->program, held).kind == bytecode::record_kind_t::map)
                {
                    walk.count--;
                    uint64_t word = 0;
                    if (base != nullptr)
                    {
                        memcpy(&word, base, sizeof(word));
                    }
                    _map_t *map = nullptr;
                    if (!_map_of(machine, word, &map))
                    {
                        broken = true;
                        break;
                    }
                    uint32_t place = into->count;
                    kept = core::push(into, uint64_t{elements->count} << 32); // the empty map's leaf as it stands
                    if (kept && _length_of(map) > 0)
                    {
                        kept = core::push(&walk, _leaf_entry_t{.record = _MAP_ENTRY, .field = 0, .at = nullptr, .array = nullptr, .start = scratch.count, .place = place, .map = word});
                        arrays += kept ? 1 : 0;
                    }
                    continue;
                }
                if (bytecode::record(machine->program, held).kind == bytecode::record_kind_t::array)
                {
                    walk.count--;
                    uint64_t word = 0;
                    if (base != nullptr)
                    {
                        memcpy(&word, base, sizeof(word));
                    }
                    _array_t *array = nullptr;
                    if (!_array_of(machine, word, &array))
                    {
                        broken = true;
                        break;
                    }
                    uint32_t place = into->count;
                    kept = core::push(into, uint64_t{elements->count} << 32); // the empty array's leaf as it stands
                    if (kept && _length_of(array) > 0)
                    {
                        kept = core::push(&walk, _leaf_entry_t{.record = _ARRAY_ENTRY, .field = 0, .at = nullptr, .array = array, .start = scratch.count, .place = place, .map = 0});
                        arrays += kept ? 1 : 0;
                    }
                    continue;
                }
                if (bytecode::record(machine->program, held).kind == bytecode::record_kind_t::interface)
                {
                    // An interface slot (006/02 R2, AQ434), as the IR's interpreter and the VM's walk give it:
                    // whether it holds a value, its table's index plus 1, 0 for a zero slot, then the held value's
                    // leaves. The block's word, an index here and an address in the VM, is no leaf.
                    walk.count--;
                    uint64_t words[2] = {};
                    if (base != nullptr)
                    {
                        memcpy(words, base, sizeof(words));
                    }
                    _block_t *block = nullptr;
                    if (!_block_of(machine, words[0], &block))
                    {
                        broken = true;
                        break;
                    }
                    kept = core::push(into, block == nullptr ? uint64_t{0} : uint64_t{1}) && core::push(into, block == nullptr ? uint64_t{0} : words[1]);
                    if (kept && block != nullptr)
                    {
                        kept = block->held < bytecode::TYPE_COUNT
                                   ? core::push(into, _field_bits(block->bytes.data, block->held))
                                   : core::push(&walk, _leaf_entry_t{.record = block->held - bytecode::RECORD_BASE, .field = 0, .at = block->bytes.data, .array = nullptr, .start = 0, .place = 0, .map = 0});
                    }
                    continue;
                }
                if (field == types.count && _is_optional(machine, held))
                {
                    // An optional as the IR holds it: its payload's leaves, then its presence (005/04 R5).
                    walk.data[walk.count - 1].field++;
                    kept = core::push(into, base == nullptr ? uint64_t{0} : uint64_t{base[_presence_of(machine, held)]});
                    continue;
                }
                if (field >= _field_count(machine, held))
                {
                    walk.count--;
                    continue;
                }
                walk.data[walk.count - 1].field++;
                uint32_t type = 0;
                uint64_t place = _field_place(machine, held, field, &type);
                const uint8_t *at = base == nullptr ? nullptr : base + place;
                if (_is_enumeration(machine, held))
                {
                    uint32_t tag = base == nullptr ? 0 : static_cast<uint32_t>(_field_bits(base, static_cast<uint32_t>(bytecode::type_t::uint32)));
                    kept = (field != 0 || core::push(into, uint64_t{tag})) &&
                           core::push(&walk, _leaf_entry_t{.record = type - bytecode::RECORD_BASE, .field = 0, .at = field == tag ? at : nullptr, .array = nullptr, .start = 0, .place = 0, .map = 0});
                    continue;
                }
                if (type < bytecode::TYPE_COUNT)
                {
                    kept = core::push(into, at == nullptr ? 0 : _field_bits(at, type));
                    continue;
                }
                kept = core::push(&walk, _leaf_entry_t{.record = type - bytecode::RECORD_BASE, .field = 0, .at = at, .array = nullptr, .start = 0, .place = 0, .map = 0});
            }
            core::destroy(&scratch);
            core::destroy(&walk);
            return kept;
        }

        // A struct constant's record whole in `machine->expanded` (plans/005-data 06 R36), written by its own walk: a
        // node's own bytes around its references in offset order, each reference's node expanded in place and each zero
        // run zeroed, on a stack of its own. Each assumption the block's form makes is checked as it is read, so a
        // block the verifier let through wrongly is a gap, not a read outside it: the references inside the section and
        // in order inside their record, a node earlier and of the reference's record, a node's own bytes its record's
        // less its references'. False when refused; `*held` false at a broken assumption.
        static bool _expand_constant(_machine_t *machine, uint32_t index, uint64_t size, bool *held)
        {
            const bytecode::program_t *program = machine->program;
            *held = true;
            if (size > UINT32_MAX || !core::resize(&machine->expanded, static_cast<uint32_t>(size)))
            {
                return false;
            }
            struct open_t
            {
                uint32_t constant;
                uint64_t to;
                uint32_t reference;
                uint64_t own;
                uint64_t at;
            };
            core::array_t<open_t> open = {.allocator = machine->expanded.allocator};
            bool kept = core::push(&open, open_t{.constant = index, .to = 0, .reference = 0, .own = 0, .at = 0});
            while (kept && *held && open.count > 0)
            {
                open_t top = open.data[open.count - 1];
                bytecode::memory_constant_t node = bytecode::memory_constant(program, top.constant);
                uint64_t whole = _record_size(machine, node.record);
                uint64_t referenced = 0;
                for (uint32_t at = 0; at + 2 < node.references.count; at += 3)
                {
                    referenced += node.references.data[at + 1] == bytecode::MEMORY_CONSTANT_ZERO ? node.references.data[at + 2] : (node.references.data[at + 2] < bytecode::record_count(program) ? _record_size(machine, node.references.data[at + 2]) : 0);
                }
                *held = _inside(machine, node.bytes.data, node.bytes.count) && _inside(machine, node.references.data, sizeof(uint32_t) * node.references.count) && node.bytes.count + referenced == whole && top.to + whole <= size;
                if (!*held)
                {
                    break;
                }
                if (3 * top.reference >= node.references.count)
                {
                    memcpy(machine->expanded.data + top.to + top.at, node.bytes.data + top.own, static_cast<size_t>(whole - top.at));
                    open.count--;
                    continue;
                }
                const uint32_t *reference = node.references.data + 3 * top.reference;
                bool zero = reference[1] == bytecode::MEMORY_CONSTANT_ZERO;
                bool named = zero || (reference[1] < top.constant && reference[2] < bytecode::record_count(program) && bytecode::memory_constant(program, reference[1]).record == reference[2]);
                uint64_t bytes = zero ? reference[2] : (named ? _record_size(machine, reference[2]) : 0);
                *held = named && reference[0] >= top.at && reference[0] + bytes <= whole;
                if (!*held)
                {
                    break;
                }
                uint64_t gap = reference[0] - top.at;
                memcpy(machine->expanded.data + top.to + top.at, node.bytes.data + top.own, static_cast<size_t>(gap));
                open.data[open.count - 1].own += gap;
                open.data[open.count - 1].at = reference[0] + bytes;
                open.data[open.count - 1].reference++;
                if (zero)
                {
                    memset(machine->expanded.data + top.to + reference[0], 0, static_cast<size_t>(bytes));
                    continue;
                }
                kept = core::push(&open, open_t{.constant = reference[1], .to = top.to + reference[0], .reference = 0, .own = 0, .at = 0});
            }
            core::destroy(&open);
            return kept;
        }

        static bool _constant_canonical(_machine_t *machine, uint32_t record, const uint8_t *bytes, bool *canonical)
        {
            *canonical = true;
            uint64_t covered = 0; // the end of the last field walked: the bytes between are padding, which is zero
            machine->walk_count = 0;
            _push_walk(machine, uint64_t(record) << 32, 0);
            while (machine->walk_count > 0)
            {
                uint64_t &top = machine->walk[machine->walk_count - 2];
                uint64_t base = machine->walk[machine->walk_count - 1];
                uint32_t held = static_cast<uint32_t>(top >> 32);
                uint32_t field = static_cast<uint32_t>(top);
                core::view_t<const uint32_t> types = bytecode::record(machine->program, held).fields;
                bytecode::record_kind_t kind = bytecode::record(machine->program, held).kind;
                if (kind == bytecode::record_kind_t::string || kind == bytecode::record_kind_t::array || kind == bytecode::record_kind_t::map)
                {
                    // A string's word 0 for "" and else its index among the program's strings plus 1 (005/05 W5),
                    // an array's likewise among the program's arrays (005/06 R1), a map's among its maps, of its record
                    // (005/07 R15), the empty one 0 alone (rule 1, 06-2b).
                    uint64_t word = 0;
                    memcpy(&word, bytes + base, sizeof(word));
                    for (uint64_t padding = covered; padding < base && *canonical; padding++)
                    {
                        *canonical = bytes[padding] == 0;
                    }
                    bool string = kind == bytecode::record_kind_t::string;
                    bool map = kind == bytecode::record_kind_t::map;
                    uint32_t count = string ? bytecode::string_count(machine->program) : map ? bytecode::map_count(machine->program) : bytecode::array_count(machine->program);
                    bool named = word == 0 || (word - 1 < count && (string ? bytecode::string(machine->program, static_cast<uint32_t>(word - 1))->length
                                                                    : map  ? (bytecode::map_constant(machine->program, static_cast<uint32_t>(word - 1)).record == held ? bytecode::map_constant(machine->program, static_cast<uint32_t>(word - 1)).length : 0)
                                                                           : bytecode::array_constant(machine->program, static_cast<uint32_t>(word - 1)).length) > 0);
                    if (!*canonical || !named)
                    {
                        *canonical = false;
                        return true;
                    }
                    covered = base + sizeof(word);
                    machine->walk_count -= 2;
                    continue;
                }
                if (!bytecode::record_holds_fields(bytecode::record_shape(kind)))
                {
                    // A span's, a function value's or an interface value's slot walked: no constant holds one, the one
                    // an absent optional's zero payload holds never walked (record_may_be_constant, AQ429, AQ437's
                    // list), so it is no canonical constant.
                    *canonical = false;
                    return true;
                }
                if (_is_optional(machine, held) && field < 2)
                {
                    // Its presence 0 or 1, its value walked when it is 1, all zero when 0, then the presence byte
                    // itself (005/04 R5).
                    uint64_t presence = base + _presence_of(machine, held);
                    top++;
                    for (uint64_t padding = covered; padding < (field == 0 ? base : presence) && *canonical; padding++)
                    {
                        *canonical = bytes[padding] == 0;
                    }
                    if (!*canonical || bytes[presence] > 1)
                    {
                        *canonical = false;
                        return true;
                    }
                    if (field == 1)
                    {
                        covered = presence + 1;
                        continue;
                    }
                    if (bytes[presence] == 0)
                    {
                        for (uint64_t padding = base; padding < presence && *canonical; padding++)
                        {
                            *canonical = bytes[padding] == 0;
                        }
                        covered = presence;
                        continue;
                    }
                    _push_walk(machine, uint64_t(types.data[0] - bytecode::RECORD_BASE) << 32, base);
                    continue;
                }
                if (field >= _field_count(machine, held))
                {
                    machine->walk_count -= 2;
                    continue;
                }
                if (_is_enumeration(machine, held))
                {
                    // Its tag one of its cases, and that case's payload alone, so the rest of its union is zero by the
                    // next gap (005/03 U4).
                    top = uint64_t(held) << 32 | types.count;
                    for (uint64_t padding = covered; padding < base && *canonical; padding++)
                    {
                        *canonical = bytes[padding] == 0;
                    }
                    uint64_t tag = _field_bits(bytes + base, static_cast<uint32_t>(bytecode::type_t::uint32));
                    if (!*canonical || tag >= types.count)
                    {
                        *canonical = false;
                        return true;
                    }
                    covered = base + sizeof(uint32_t);
                    _push_walk(machine, uint64_t(types.data[tag] - bytecode::RECORD_BASE) << 32, base + machine->offsets.data[machine->field_first.data[held] + tag]);
                    continue;
                }
                top++;
                uint32_t type = 0;
                uint64_t at = base + _field_place(machine, held, field, &type);
                if (type < bytecode::TYPE_COUNT)
                {
                    for (uint64_t padding = covered; padding < at && *canonical; padding++)
                    {
                        *canonical = bytes[padding] == 0;
                    }
                    if (!*canonical || !bytecode::is_canonical(static_cast<bytecode::type_t>(type), _field_bits(bytes + at, type)))
                    {
                        *canonical = false;
                        return true;
                    }
                    covered = at + bytecode::scalar_layout(static_cast<bytecode::type_t>(type)).size;
                    continue;
                }
                _push_walk(machine, uint64_t(type - bytecode::RECORD_BASE) << 32, at);
            }
            for (uint64_t padding = covered; padding < _record_size(machine, record) && *canonical; padding++)
            {
                *canonical = bytes[padding] == 0;
            }
            return true;
        }

        // Two structs of `record` equal field by field, in declaration order, a float by IEEE (11 "Equality"): every
        // field walked, with no shortcut by bytes, so the VM's byte compare of a plain record has an independent check.
        // Two enums equal by their tags, then their case's payloads (005/03 R9), and two optionals by their presence,
        // then their values where both have one (005/04 R6). Below, after the scalars'.

        // ---- spans (plans/005-data 07 R23, R27, R28) ---------------------------------------------------------------

        static bool _is_span_row(opcode_t opcode)
        {
            return opcode == opcode_t::span_make || opcode == opcode_t::span_make_mutable || opcode == opcode_t::span_slice || opcode == opcode_t::span_slice_mutable || opcode == opcode_t::span_element ||
                   opcode == opcode_t::span_element_mutable || opcode == opcode_t::span_length;
        }

        // The entry a span's slot holds at `bytes`: its first word an entry's index plus 1, 0 for no span made there.
        static bool _span_entry_at(const _machine_t *machine, const uint8_t *bytes, uint32_t *entry)
        {
            uint64_t word = 0;
            memcpy(&word, bytes, sizeof(word));
            *entry = static_cast<uint32_t>(word - 1);
            return word != 0 && word - 1 < machine->spans.count;
        }

        // The entry of a span's slot a reference resolved to: written, and a span made there.
        static bool _span_entry(const _machine_t *machine, const _referred_t &referred, uint32_t *entry)
        {
            return *referred.written != 0 && !referred.scalar_element && _span_entry_at(machine, referred.bytes, entry);
        }

        // Whether `bits` refers to one of `frame`'s memory slots of a span's record, whole: a caller's span slot (R27).
        static bool _frame_span_slot(const _machine_t *machine, const _frame_t &frame, uint64_t bits)
        {
            if (static_cast<uint32_t>(bits >> 32) != frame.serial)
            {
                return false;
            }
            bytecode::function_t function = bytecode::function(machine->program, frame.function);
            uint32_t index = static_cast<uint32_t>(bits);
            return index < function.slots.count && function.slots.data[index].kind == bytecode::slot_kind_t::memory &&
                   bytecode::record(machine->program, function.slots.data[index].record).kind == bytecode::record_kind_t::span;
        }

        // Whether `bits` refer to one of `frame`'s memory slots of a function value's record (plans/006-abstraction 01
        // R5): a value the frame made, which a call consumes, unmade at its return.
        static bool _frame_function_slot(const _machine_t *machine, const _frame_t &frame, uint64_t bits)
        {
            if (static_cast<uint32_t>(bits >> 32) != frame.serial)
            {
                return false;
            }
            bytecode::function_t function = bytecode::function(machine->program, frame.function);
            uint32_t index = static_cast<uint32_t>(bits);
            return index < function.slots.count && function.slots.data[index].kind == bytecode::slot_kind_t::memory &&
                   bytecode::record(machine->program, function.slots.data[index].record).kind == bytecode::record_kind_t::function;
        }

        // Whether the function at `index` is of the signature at `signature`, and takes captures of `captures` (a
        // struct record, or UINT32_MAX for none) as its last parameter, read through `&` (006/01 R1, R5): the oracle's
        // own reading of what the verifier's make holds.
        static bool _function_fits(const _machine_t *machine, uint32_t index, uint32_t signature, uint32_t captures)
        {
            const bytecode::program_t *program = machine->program;
            if (index >= bytecode::function_count(program) || signature >= bytecode::signature_count(program))
            {
                return false;
            }
            bytecode::function_t made = bytecode::function(program, index);
            bytecode::signature_t taken = bytecode::signature(program, signature);
            uint32_t extra = captures == UINT32_MAX ? 0 : 1;
            bool held = made.parameters.count == taken.parameters.count + extra && made.results.count == taken.results.count && made.write_back_count == taken.write_back_count;
            for (uint32_t at = 0; at < taken.parameters.count && held; at++)
            {
                held = made.parameters.data[at] == taken.parameters.data[at] && made.modes.data[at] == taken.modes.data[at];
            }
            for (uint32_t at = 0; at < taken.results.count && held; at++)
            {
                held = made.results.data[at] == taken.results.data[at];
            }
            uint32_t addresses = 0;
            for (uint32_t at = 0; at < taken.parameters.count && held; at++)
            {
                if (taken.parameters.data[at] != bytecode::type_t::address)
                {
                    continue;
                }
                const bytecode::slot_t &want = taken.slots.data[addresses++];
                uint32_t own = _slot_of(made, want.kind, want.place);
                held = own != UINT32_MAX && made.slots.data[own].record == want.record;
            }
            uint32_t own = _slot_of(made, bytecode::slot_kind_t::captures, 0);
            if (held && extra != 0)
            {
                held = made.parameters.data[taken.parameters.count] == bytecode::type_t::address && made.modes.data[taken.parameters.count] == bytecode::parameter_mode_t::reference && own != UINT32_MAX &&
                       made.slots.data[own].record == captures;
            }
            else if (held)
            {
                held = own == UINT32_MAX;
            }
            return held;
        }

        // A call through a function value (006/01 R1): `d` a live reference to a whole, written function value's slot
        // of the call's signature; its function one of that signature; its captures, when its function takes some, a
        // live reference to a written slot of their record, written read-only into register a + b; else a + b unset.
        static bool _called_value(_machine_t *machine, uint64_t *registers, uint8_t *shadows, const bytecode::instruction_t &instruction, uint32_t *callee)
        {
            _referred_t value = {};
            bool held = _is_reference(shadows[instruction.d]) && _resolve(machine, registers[instruction.d], &value) && !value.field && *value.written != 0;
            bytecode::record_t row = held ? bytecode::record(machine->program, value.record) : bytecode::record_t{};
            if (!_assumed(machine, assumption_t::memory, held && row.kind == bytecode::record_kind_t::function && row.length == bytecode::signature_of(instruction)))
            {
                return false;
            }
            uint32_t function = 0;
            uint64_t captures = 0;
            memcpy(&function, value.bytes, sizeof(function));
            memcpy(&captures, value.bytes + 8, sizeof(captures));
            uint32_t captures_record = UINT32_MAX;
            if (captures != 0)
            {
                _referred_t held_captures = {};
                if (!_assumed(machine, assumption_t::memory, _resolve(machine, captures, &held_captures) && *held_captures.written != 0))
                {
                    return false;
                }
                captures_record = held_captures.record;
            }
            if (!_assumed(machine, assumption_t::calls, _function_fits(machine, function, bytecode::signature_of(instruction), captures_record)))
            {
                return false;
            }
            registers[instruction.a + instruction.b] = captures;
            shadows[instruction.a + instruction.b] = captures != 0 ? _READ_ONLY : 0;
            *callee = function;
            return true;
        }

        // A span's entry, interned by its fields (`*index`); false when the tables could not grow.
        static bool _intern_span(_machine_t *machine, const _span_t &span, uint32_t *index)
        {
            uint64_t key = ((span.base * 0x9E3779B97F4A7C15ull ^ span.first) * 0x9E3779B97F4A7C15ull ^ span.length) * 0x9E3779B97F4A7C15ull ^ span.word;
            const uint32_t *found = core::find(&machine->span_index, key);
            if (found != nullptr)
            {
                const _span_t &earlier = machine->spans.data[*found];
                if (earlier.base == span.base && earlier.first == span.first && earlier.length == span.length && earlier.element == span.element && earlier.fixed == span.fixed && earlier.word == span.word && earlier.storage == span.storage &&
                    earlier.writable == span.writable)
                {
                    *index = *found;
                    return true;
                }
            }
            *index = machine->spans.count;
            return core::push(&machine->spans, span) && core::insert(&machine->span_index, key, *index);
        }

        // A span's first element's bytes where its source holds them, its pin held as a binding's: a dynamic array's
        // word and its elements' first byte as its make saw them, the view inside its length. False when the source no
        // longer holds the view.
        static bool _span_bytes(_machine_t *machine, const _span_t &span, const uint8_t **bytes)
        {
            _referred_t base = {};
            if (!_resolve(machine, span.base, &base))
            {
                return false;
            }
            uint64_t stride = _stride_of(machine, span.element);
            if (span.fixed)
            {
                *bytes = base.bytes + span.first * stride;
                return true;
            }
            uint64_t word = 0;
            memcpy(&word, base.bytes, sizeof(word));
            _array_t *array = nullptr;
            if (word != span.word || !_array_of(machine, word, &array))
            {
                return false;
            }
            if (span.length == 0)
            {
                *bytes = nullptr;
                return true;
            }
            if (array == nullptr || _elements_of(machine, array) != span.storage || span.first + span.length > array->length)
            {
                return false;
            }
            *bytes = _elements_of(machine, array) + span.first * stride;
            return true;
        }

        // Whether a call's arguments are apart as it runs (06 R43.3, 11's E0511): none it writes through shares a byte
        // with another. The verifier's rule is by places, two elements of one array one place, so it refuses all that
        // this does; what it takes and this doesn't is its gap (AQ623).
        static bool _are_apart(const _machine_t *machine)
        {
            for (uint32_t one = 0; one < machine->taken.count; one++)
            {
                const _taken_t &written = machine->taken.data[one];
                for (uint32_t two = 0; written.writes && two < machine->taken.count; two++)
                {
                    const _taken_t &other = machine->taken.data[two];
                    if (one != two && written.bytes < other.bytes + other.size && other.bytes < written.bytes + written.size)
                    {
                        return false;
                    }
                }
            }
            return true;
        }

        // Two scalars of `type` by core's `==`: a float's by IEEE, so a NaN equals nothing (11 "Equality").
        static bool _scalars_equal(const uint8_t *left, const uint8_t *right, uint32_t type)
        {
            uint64_t operands[2] = {_field_bits(left, type), _field_bits(right, type)};
            uint64_t result = 0;
            core::scalar_kind_t kind = bytecode::scalar_kind(static_cast<bytecode::type_t>(type));
            PYCO_SCRIPT_UNUSED(core::evaluate(core::operation_t::equal, kind, kind, {.data = operands, .count = 2}, &result)); // equality never traps
            return result != 0;
        }

        // An entry of the oracle's equality walk: two records' bytes and the next field, or, `elements` set, two
        // arrays' elements of `type`, `count` of them, `next` the next pair.
        struct _equal_entry_t
        {
            const uint8_t *left;
            const uint8_t *right;
            uint32_t type;
            uint32_t next;
            uint32_t count;
            bool elements;
            bool map; // two maps of one length (07 R9): `left` and `right` their words' entries, `type` the map's record
        };

        // Two records of `record` equal, walked depth first in field and element order on a stack of the oracle's own
        // from the allocator, so a type that holds an array of itself (06 R25) compares at any depth: two arrays by
        // their lengths, then each pair of elements (plans/005-data 06 R10), each pair spending one of the run's
        // steps, the differing pair included, in the VM's order, and past the budget the walk stops unequal,
        // `exhausted` set (R33); never by the words alone, since an element may be a NaN, and two arrays of one storage
        // walked as any two are (11: each pair a step). False when refused.
        static bool _equal(_machine_t *machine, uint32_t record, const uint8_t *left, const uint8_t *right, bool *equal)
        {
            *equal = true;
            // AQ201: the record's own bytes, before its walk; each string pair's below, and a nested array's records
            // at each pair.
            if (!_pay(machine, unpaid_class_t::walked, _record_size(machine, record)))
            {
                return false;
            }
            core::array_t<_equal_entry_t> walk = {.allocator = machine->arrays.allocator};
            bool kept = core::push(&walk, {.left = left, .right = right, .type = record, .next = 0, .count = 0, .elements = false, .map = false});
            while (kept && walk.count > 0 && *equal)
            {
                _equal_entry_t &top = walk.data[walk.count - 1];
                if (top.map)
                {
                    // Each key of the left found in the right, a step a key, the differing one included (R9, R33), in
                    // the left's order; its value compared with the one found, a record's pushed.
                    if (top.next == top.count)
                    {
                        walk.count--;
                        continue;
                    }
                    _map_t *maps[2] = {};
                    PYCO_SCRIPT_UNUSED(_map_of(machine, reinterpret_cast<uintptr_t>(top.left), &maps[0]) && _map_of(machine, reinterpret_cast<uintptr_t>(top.right), &maps[1]));
                    uint32_t position = top.next++;
                    if (maps[0]->dead.data[position] != 0)
                    {
                        continue; // a dead entry of the left's block, no key, no step (AQ255)
                    }
                    if (++*machine->steps > machine->step_budget)
                    {
                        machine->exhausted = true;
                        *equal = false;
                        break;
                    }
                    uint32_t found = 0;
                    const uint8_t *key = _entry_of(machine, maps[0], position);
                    if (!_pay(machine, unpaid_class_t::probed, uint64_t{maps[1]->length} * _stride_of(machine, maps[1]->key)) || !_pay(machine, unpaid_class_t::hashed, _key_text(machine, maps[1]->key, key)) ||
                        !_map_find(machine, maps[1], key, &found))
                    {
                        kept = false;
                        break;
                    }
                    if (found == UINT32_MAX)
                    {
                        *equal = false;
                        continue;
                    }
                    uint64_t key_size = _stride_of(machine, maps[0]->key);
                    const uint8_t *mine = key + key_size;
                    const uint8_t *theirs = _entry_of(machine, maps[1], found) + key_size;
                    uint32_t value = maps[0]->value;
                    if (value < bytecode::TYPE_COUNT)
                    {
                        *equal = _scalars_equal(mine, theirs, value);
                        continue;
                    }
                    kept = _pay(machine, unpaid_class_t::walked, _record_size(machine, value - bytecode::RECORD_BASE)) &&
                           core::push(&walk, {.left = mine, .right = theirs, .type = value - bytecode::RECORD_BASE, .next = 0, .count = 0, .elements = false, .map = false});
                    continue;
                }
                if (top.elements)
                {
                    if (top.next == top.count)
                    {
                        walk.count--;
                        continue;
                    }
                    if (++*machine->steps > machine->step_budget)
                    {
                        machine->exhausted = true;
                        *equal = false;
                        break;
                    }
                    uint32_t element = top.type;
                    uint64_t stride = _stride_of(machine, element);
                    const uint8_t *one = top.left + top.next * stride;
                    const uint8_t *other = top.right + top.next * stride;
                    top.next++;
                    if (element < bytecode::TYPE_COUNT)
                    {
                        *equal = _scalars_equal(one, other, element);
                        continue;
                    }
                    kept = _pay(machine, unpaid_class_t::walked, _record_size(machine, element - bytecode::RECORD_BASE)) &&
                           core::push(&walk, {.left = one, .right = other, .type = element - bytecode::RECORD_BASE, .next = 0, .count = 0, .elements = false, .map = false});
                    continue;
                }
                uint32_t held = top.type;
                uint32_t field = top.next;
                const uint8_t *base_left = top.left;
                const uint8_t *base_right = top.right;
                core::view_t<const uint32_t> types = bytecode::record(machine->program, held).fields;
                bytecode::record_kind_t kind = bytecode::record(machine->program, held).kind;
                // No equality reaches an interface value's pair or a function value's (006/02 R20, AQ435): the
                // verifier's `equatable` keeps them out, so one met is a gap of it.
                if (!_assumed(machine, assumption_t::memory, kind != bytecode::record_kind_t::interface && kind != bytecode::record_kind_t::function))
                {
                    break;
                }
                if (kind == bytecode::record_kind_t::map)
                {
                    // By their lengths, then each key of the left looked up in the right (07 R9), never by their words:
                    // a value may be a NaN. The walk holds their words, which no row run inside it changes.
                    walk.count--;
                    uint64_t words[2] = {};
                    memcpy(&words[0], base_left, sizeof(uint64_t));
                    memcpy(&words[1], base_right, sizeof(uint64_t));
                    _map_t *maps[2] = {};
                    if (!_map_of(machine, words[0], &maps[0]) || !_map_of(machine, words[1], &maps[1]))
                    {
                        break;
                    }
                    *equal = _length_of(maps[0]) == _length_of(maps[1]);
                    if (*equal && _length_of(maps[0]) > 0)
                    {
                        kept = core::push(&walk, {.left = reinterpret_cast<const uint8_t *>(static_cast<uintptr_t>(words[0])), .right = reinterpret_cast<const uint8_t *>(static_cast<uintptr_t>(words[1])), .type = held, .next = 0, .count = maps[0]->used, .elements = false, .map = true});
                    }
                    continue;
                }
                if (kind == bytecode::record_kind_t::span)
                {
                    // Two spans as two arrays (005/07 R23): their lengths, then element by element where their
                    // sources hold them, a step a pair as an array's.
                    walk.count--;
                    uint32_t entries[2] = {};
                    const uint8_t *firsts[2] = {};
                    if (!_assumed(machine, assumption_t::memory, _span_entry_at(machine, base_left, &entries[0]) && _span_entry_at(machine, base_right, &entries[1])))
                    {
                        break;
                    }
                    const _span_t one = machine->spans.data[entries[0]];
                    const _span_t other = machine->spans.data[entries[1]];
                    if (!_assumed(machine, assumption_t::memory, _span_bytes(machine, one, &firsts[0]) && _span_bytes(machine, other, &firsts[1])))
                    {
                        break;
                    }
                    *equal = one.length == other.length;
                    if (*equal && one.length > 0)
                    {
                        kept = core::push(&walk, {.left = firsts[0], .right = firsts[1], .type = types.data[0], .next = 0, .count = one.length, .elements = true, .map = false});
                    }
                    continue;
                }
                if (kind == bytecode::record_kind_t::string || kind == bytecode::record_kind_t::array)
                {
                    // A string by its bytes (005/05 R4), an array by its elements (06 R10).
                    walk.count--;
                    uint64_t words[2] = {};
                    memcpy(&words[0], base_left, sizeof(uint64_t));
                    memcpy(&words[1], base_right, sizeof(uint64_t));
                    if (kind == bytecode::record_kind_t::array)
                    {
                        _array_t *arrays[2] = {};
                        if (!_array_of(machine, words[0], &arrays[0]) || !_array_of(machine, words[1], &arrays[1]))
                        {
                            break; // the memory assumption broken, as `_array_of` says
                        }
                        *equal = _length_of(arrays[0]) == _length_of(arrays[1]);
                        if (*equal && _length_of(arrays[0]) > 0)
                        {
                            kept = core::push(&walk, {.left = _elements_of(machine, arrays[0]), .right = _elements_of(machine, arrays[1]), .type = types.data[0], .next = 0, .count = _length_of(arrays[0]), .elements = true, .map = false});
                        }
                        continue;
                    }
                    _text_t *texts[2] = {};
                    if (!_text_of(machine, words[0], &texts[0]) || !_text_of(machine, words[1], &texts[1]))
                    {
                        break;
                    }
                    uint32_t shorter = _length_of(texts[0]) < _length_of(texts[1]) ? _length_of(texts[0]) : _length_of(texts[1]);
                    if (!_pay(machine, unpaid_class_t::copied, shorter))
                    {
                        kept = false;
                        break;
                    }
                    *equal = _length_of(texts[0]) == _length_of(texts[1]) && (_length_of(texts[0]) == 0 || memcmp(_bytes_of(texts[0]), _bytes_of(texts[1]), _length_of(texts[0])) == 0);
                    continue;
                }
                if (field == _field_count(machine, held))
                {
                    walk.count--;
                    continue;
                }
                if (_is_optional(machine, held))
                {
                    top.next = types.count;
                    uint64_t presence = _presence_of(machine, held);
                    *equal = base_left[presence] == base_right[presence];
                    if (*equal && base_left[presence] != 0)
                    {
                        kept = core::push(&walk, {.left = base_left, .right = base_right, .type = types.data[0] - bytecode::RECORD_BASE, .next = 0, .count = 0, .elements = false, .map = false});
                    }
                    continue;
                }
                if (_is_enumeration(machine, held))
                {
                    top.next = types.count;
                    uint64_t tag = _field_bits(base_left, static_cast<uint32_t>(bytecode::type_t::uint32));
                    *equal = tag == _field_bits(base_right, static_cast<uint32_t>(bytecode::type_t::uint32));
                    if (*equal)
                    {
                        uint64_t at = machine->offsets.data[machine->field_first.data[held] + tag];
                        kept = core::push(&walk, {.left = base_left + at, .right = base_right + at, .type = types.data[tag] - bytecode::RECORD_BASE, .next = 0, .count = 0, .elements = false, .map = false});
                    }
                    continue;
                }
                top.next++;
                uint32_t type = 0;
                uint64_t at = _field_place(machine, held, field, &type);
                if (type < bytecode::TYPE_COUNT)
                {
                    *equal = _scalars_equal(base_left + at, base_right + at, type);
                    continue;
                }
                kept = core::push(&walk, {.left = base_left + at, .right = base_right + at, .type = type - bytecode::RECORD_BASE, .next = 0, .count = 0, .elements = false, .map = false});
            }
            core::destroy(&walk);
            return kept;
        }

        // A string's word written into a slot whose old word is released after, since the new may be made from it.
        static void _store_text(_machine_t *machine, uint8_t *at, uint64_t word)
        {
            uint64_t old = 0;
            memcpy(&old, at, sizeof(old));
            memcpy(at, &word, sizeof(word));
            _release_text(machine, old);
        }

        static bool _inside_character(const _text_t *text, int64_t offset)
        {
            return offset < _length_of(text) && (_bytes_of(text)[offset] & 0xC0) == 0x80;
        }

        // The length of the array that a round goes over (plans/008-speed 04 E), whose reference it reads as an array's
        // row does: live, to a written slot of an array's record; its counter an int32's. False where one doesn't hold.
        static bool _walked_length(_machine_t *machine, const uint64_t *registers, const uint8_t *shadows, const instruction_t &instruction, uint32_t *length)
        {
            _referred_t referred = {};
            _array_t *array = nullptr;
            if (!_assumed(machine, assumption_t::types, _is_set(shadows[instruction.a]) && bytecode::set_within(_set_of(shadows[instruction.a]), bytecode::type_t::int32)))
            {
                return false;
            }
            const bool live = _is_reference(shadows[instruction.b]) && _resolve(machine, registers[instruction.b], &referred) && *referred.written != 0;
            if (!_assumed(machine, assumption_t::memory, live && bytecode::record(machine->program, referred.record).kind == bytecode::record_kind_t::array))
            {
                return false;
            }
            uint64_t word = 0;
            memcpy(&word, referred.bytes, sizeof(word));
            if (!_array_of(machine, word, &array))
            {
                return false;
            }
            *length = _length_of(array);
            return true;
        }

        // A string's row (plans/005-data 05): each reference live, to a slot of a string's record, written but where a
        // join or a slice writes it whole, `a` mutable where it is written through; each offset an int32 (R1's 9, the
        // memory assumption); then the row's work, as the IR's interpreter does it, and its trap where it has one.
        // False when the allocator refused.
        // An array's row (plans/005-data 06): each reference live, to a slot of its record, the array's an array of the
        // row's element type, a record row's element slot of its record, split's two strings; written but where the row
        // writes it whole, mutable where it is written through; each value within its type, an index within an integer
        // type, a slice's bounds within int32 (R1's 9, the memory assumption). Then the row's work as the VM does it,
        // its own trap decided before any copy (R16). False when the allocator refused.
        static bool _array_row(_machine_t *machine, outcome_t *outcome, const _frame_t *frame, uint64_t *registers, uint8_t *shadows, const instruction_t &instruction, uint32_t at)
        {
            format_t format = bytecode::opcode_info(instruction.opcode).format;
            enum class role_t : uint8_t
            {
                array,
                element,
                string,
            };
            struct named_t
            {
                uint8_t reg;
                role_t role;
                bool through; // written through, so mutable
                bool whole;   // written whole, so it need not be written before
            };
            named_t named[3] = {};
            uint32_t count = 0;
            int32_t index_register = -1;
            uint8_t values[2] = {};
            bytecode::type_t value_types[2] = {};
            uint32_t value_count = 0;
            bool scalar = format == format_t::array_at || format == format_t::array_put || format == format_t::array_push || format == format_t::array_pop;
            uint32_t element = scalar ? bytecode::element_type_of(instruction) : bytecode::RECORD_BASE + bytecode::record_of(instruction);
            switch (format)
            {
            case format_t::array_measure:
                named[count++] = {instruction.b, role_t::array, false, false};
                break;
            case format_t::array_at:
                named[count++] = {instruction.b, role_t::array, false, false};
                index_register = instruction.c;
                break;
            case format_t::array_put:
                named[count++] = {instruction.b, role_t::array, true, false};
                index_register = instruction.c;
                values[value_count] = instruction.a;
                value_types[value_count++] = static_cast<bytecode::type_t>(element);
                break;
            case format_t::array_push:
                named[count++] = {instruction.a, role_t::array, true, false};
                values[value_count] = instruction.b;
                value_types[value_count++] = static_cast<bytecode::type_t>(element);
                break;
            case format_t::array_pop:
                named[count++] = {instruction.b, role_t::array, true, false};
                break;
            case format_t::array_slice:
                named[count++] = {instruction.a, role_t::array, true, true};
                named[count++] = {instruction.b, role_t::array, false, false};
                values[value_count] = bytecode::slice_first(instruction);
                value_types[value_count++] = bytecode::type_t::int32;
                values[value_count] = bytecode::slice_last(instruction);
                value_types[value_count++] = bytecode::type_t::int32;
                break;
            case format_t::array_record_at:
                named[count++] = {instruction.a, role_t::element, true, true};
                named[count++] = {instruction.b, role_t::array, false, false};
                index_register = instruction.c;
                break;
            case format_t::array_record_put:
                named[count++] = {instruction.b, role_t::array, true, false};
                named[count++] = {instruction.a, role_t::element, false, false};
                index_register = instruction.c;
                break;
            case format_t::array_record_push:
                named[count++] = {instruction.a, role_t::array, true, false};
                named[count++] = {instruction.b, role_t::element, false, false};
                break;
            case format_t::array_record_pop:
                named[count++] = {instruction.b, role_t::array, true, false};
                named[count++] = {instruction.a, role_t::element, true, true};
                break;
            default: // array_split
                named[count++] = {instruction.a, role_t::array, true, true};
                named[count++] = {instruction.b, role_t::string, false, false};
                named[count++] = {instruction.c, role_t::string, false, false};
                break;
            }
            if (!_assumed(machine, assumption_t::operands, scalar ? element < bytecode::TYPE_COUNT : (format == format_t::array_measure || format == format_t::array_slice || bytecode::record_of(instruction) < machine->layouts.count)))
            {
                return true;
            }
            if (format == format_t::array_split && !_assumed(machine, assumption_t::memory, bytecode::record(machine->program, bytecode::record_of(instruction)).kind == bytecode::record_kind_t::string))
            {
                return true;
            }
            _referred_t referred[3] = {};
            uint64_t words[3] = {};
            for (uint32_t which = 0; which < count; which++)
            {
                uint8_t shadow = shadows[named[which].reg];
                bool live = (named[which].through ? shadow == _MUTABLE : _is_reference(shadow)) && _resolve(machine, registers[named[which].reg], &referred[which]);
                bool written = live && (*referred[which].written != 0 || (named[which].whole && !referred[which].field));
                bytecode::record_t row = live ? bytecode::record(machine->program, referred[which].record) : bytecode::record_t{};
                bool fits = false;
                if (live && named[which].role == role_t::array)
                {
                    bool any = format == format_t::array_measure || format == format_t::array_slice;
                    fits = row.kind == bytecode::record_kind_t::array && (any || row.fields.data[0] == element) && (format != format_t::array_slice || referred[which].record == referred[0].record);
                }
                else if (live && named[which].role == role_t::element)
                {
                    fits = referred[which].record == bytecode::record_of(instruction);
                }
                else if (live)
                {
                    fits = row.kind == bytecode::record_kind_t::string;
                }
                if (!_assumed(machine, assumption_t::memory, live && fits && written))
                {
                    return true;
                }
                if (named[which].role != role_t::element)
                {
                    memcpy(&words[which], referred[which].bytes, sizeof(uint64_t)); // an array's word or a string's; an element may be shorter
                }
            }
            for (uint32_t which = 0; which < value_count; which++)
            {
                // A slice's bounds are of one integer type, any, signed or not as its row says (plans/005-data 06 R24).
                bool typed = format == format_t::array_slice ? _slice_bound_held(shadows[values[which]]) : _is_set(shadows[values[which]]) && bytecode::set_within(_set_of(shadows[values[which]]), value_types[which]);
                if (!_assumed(machine, assumption_t::types, typed))
                {
                    return true;
                }
            }
            if (index_register >= 0)
            {
                uint8_t shadow = shadows[index_register];
                if (!_assumed(machine, assumption_t::types, _is_set(shadow) && bytecode::set_in_class(bytecode::type_class_t::integer, _set_of(shadow))))
                {
                    return true;
                }
            }
            _array_t *array = nullptr;
            if (format != format_t::array_split && format != format_t::array_record_at && !_array_of(machine, words[0], &array))
            {
                return true;
            }
            if (format == format_t::array_record_at && !_array_of(machine, words[1], &array))
            {
                return true;
            }
            uint32_t length = _length_of(array);
            uint64_t index = index_register >= 0 ? registers[index_register] : 0;
            uint8_t *slot = referred[0].bytes;
            bool limited = false;
            switch (format)
            {
            case format_t::array_measure:
                PYCO_SCRIPT_UNUSED(_write(machine, registers, shadows, instruction, length));
                return true;
            case format_t::array_at:
            case format_t::array_record_at:
                if (index >= length)
                {
                    _trapped(machine, outcome, bytecode::trap_t::index_out_of_bounds, frame->function, at, false);
                    return true;
                }
                if (format == format_t::array_at)
                {
                    PYCO_SCRIPT_UNUSED(_write(machine, registers, shadows, instruction, _field_bits(_elements_of(machine, array) + index * _stride_of(machine, element), element)));
                    return true;
                }
                {
                    // A copy out: the element retained before the slot's old value is released.
                    uint32_t record = element - bytecode::RECORD_BASE;
                    if (!_pay(machine, unpaid_class_t::copied, _stride_of(machine, element)))
                    {
                        return false; // AQ201: one element
                    }
                    uint8_t *from = _elements_of(machine, array) + index * _stride_of(machine, element);
                    if (!_pay_walks(machine, record, 2))
                    {
                        return false; // AQ204: the retain and the release
                    }
                    // R29's order: the element retained, the array held, the slot released, the copy, the array let
                    // go, since the slot may have held it last.
                    if (!_count(machine, record, from, _counting_t::retain))
                    {
                        return true;
                    }
                    _hold_array(machine, referred[1].bytes);
                    bool released = _count(machine, record, slot, _counting_t::release);
                    if (released)
                    {
                        memcpy(slot, from, machine->layouts.data[record].size);
                        *referred[0].written = 1;
                    }
                    if (!_let_go_array(machine, words[1]) || !released)
                    {
                        return true;
                    }
                }
                return true;
            case format_t::array_put:
            case format_t::array_record_put:
            {
                if (index >= length)
                {
                    _trapped(machine, outcome, bytecode::trap_t::index_out_of_bounds, frame->function, at, false);
                    return true;
                }
                _array_t *own = _own_array(machine, slot, element, length, &limited);
                if (own == nullptr)
                {
                    if (limited)
                    {
                        _trapped(machine, outcome, bytecode::trap_t::out_of_memory, frame->function, at, false);
                    }
                    return limited || machine->broken != assumption_t::none;
                }
                uint8_t *to = own->bytes.data + index * _stride_of(machine, element);
                if (format == format_t::array_put)
                {
                    uint64_t bits = registers[instruction.a];
                    memcpy(to, &bits, bytecode::scalar_layout(static_cast<bytecode::type_t>(element)).size);
                    return true;
                }
                uint32_t record = element - bytecode::RECORD_BASE;
                if (!_pay(machine, unpaid_class_t::copied, _stride_of(machine, element)))
                {
                    return false; // AQ201: one element
                }
                if (!_pay_walks(machine, record, 2))
                {
                    return false; // AQ204: the retain and the release
                }
                if (!_count(machine, record, referred[1].bytes, _counting_t::retain) || !_count(machine, record, to, _counting_t::release))
                {
                    return true;
                }
                memmove(to, referred[1].bytes, machine->layouts.data[record].size);
                return true;
            }
            case format_t::array_push:
            case format_t::array_record_push:
            {
                _array_t *own = _own_array(machine, slot, element, uint64_t{length} + 1, &limited);
                if (own == nullptr)
                {
                    if (limited)
                    {
                        _trapped(machine, outcome, bytecode::trap_t::out_of_memory, frame->function, at, false);
                    }
                    return limited || machine->broken != assumption_t::none;
                }
                uint8_t *to = own->bytes.data + uint64_t{length} * _stride_of(machine, element);
                if (format == format_t::array_push)
                {
                    uint64_t bits = registers[instruction.b];
                    memcpy(to, &bits, bytecode::scalar_layout(static_cast<bytecode::type_t>(element)).size);
                }
                else
                {
                    uint32_t record = element - bytecode::RECORD_BASE;
                    if (!_pay(machine, unpaid_class_t::copied, _stride_of(machine, element)))
                    {
                        return false; // AQ201: one element
                    }
                    if (!_pay_walks(machine, record, 1))
                    {
                        return false; // AQ204: the retain
                    }
                    if (!_count(machine, record, referred[1].bytes, _counting_t::retain))
                    {
                        return true;
                    }
                    memcpy(to, referred[1].bytes, machine->layouts.data[record].size);
                }
                own->length = length + 1;
                return true;
            }
            case format_t::array_pop:
            case format_t::array_record_pop:
            {
                if (length == 0)
                {
                    _trapped(machine, outcome, bytecode::trap_t::array_empty, frame->function, at, false);
                    return true;
                }
                if (format == format_t::array_record_pop && (!_pay(machine, unpaid_class_t::copied, _stride_of(machine, element)) || !_pay_walks(machine, element - bytecode::RECORD_BASE, 1)))
                {
                    return false; // AQ201: one element moved out; AQ204: the destination's release, before any of the row's work
                }
                _array_t *own = _own_array(machine, slot, element, length, &limited);
                if (own == nullptr)
                {
                    if (limited)
                    {
                        _trapped(machine, outcome, bytecode::trap_t::out_of_memory, frame->function, at, false);
                    }
                    return limited || machine->broken != assumption_t::none;
                }
                own->length = length - 1;
                uint8_t *from = own->bytes.data + uint64_t{own->length} * _stride_of(machine, element);
                if (format == format_t::array_pop)
                {
                    PYCO_SCRIPT_UNUSED(_write(machine, registers, shadows, instruction, _field_bits(from, element)));
                    return true;
                }
                // Moved out, its counts with it; the array held across the destination's release (R29's order).
                uint32_t record = element - bytecode::RECORD_BASE;
                uint64_t held = 0;
                memcpy(&held, slot, sizeof(held));
                _hold_array(machine, slot);
                bool released = _count(machine, record, referred[1].bytes, _counting_t::release);
                if (released)
                {
                    memcpy(referred[1].bytes, from, machine->layouts.data[record].size);
                    *referred[1].written = 1;
                }
                PYCO_SCRIPT_UNUSED(_let_go_array(machine, held));
                return true;
            }
            case format_t::array_slice:
            {
                _array_t *source = nullptr;
                if (!_array_of(machine, words[1], &source))
                {
                    return true;
                }
                uint32_t first = 0;
                uint32_t end = 0;
                if (!_slice_within(registers, instruction, _length_of(source), &first, &end))
                {
                    _trapped(machine, outcome, bytecode::trap_t::index_out_of_bounds, frame->function, at, false);
                    return true;
                }
                uint64_t made = 0;
                if (end > first)
                {
                    uint32_t source_element = source->element;
                    uint64_t owner = source->owner != 0 ? source->owner : words[1];
                    uint32_t start = (source->owner != 0 ? source->first : 0) + static_cast<uint32_t>(first);
                    made = _new_array(machine, source_element, static_cast<uint32_t>(end - first), 0);
                    if (made == 0)
                    {
                        return false;
                    }
                    _array_t &slice = machine->arrays.data[made - 1];
                    slice.owner = owner;
                    slice.first = start;
                    slice.capacity = slice.length;
                    if (machine->arrays.data[owner - 1].count != _PROGRAMS)
                    {
                        machine->arrays.data[owner - 1].count++;
                    }
                }
                memcpy(slot, &made, sizeof(made));
                *referred[0].written = 1;
                PYCO_SCRIPT_UNUSED(_release_array(machine, words[0])); // a broken assumption is the machine's, kept there
                return true;
            }
            default: // array_split
            {
                _text_t *texts[2] = {};
                if (!_text_of(machine, words[1], &texts[0]) || !_text_of(machine, words[2], &texts[1]))
                {
                    return true;
                }
                uint32_t whole = _length_of(texts[0]);
                uint32_t needle = _length_of(texts[1]);
                if (needle == 0)
                {
                    _trapped(machine, outcome, bytecode::trap_t::empty_separator, frame->function, at, false);
                    return true;
                }
                // The pieces' bounds, found by a scan of every start (the oracle's own search, not core's), twice:
                // AQ203, each scan's every start compared at the separator's length, counted before the first.
                if (whole >= needle && !_pay(machine, unpaid_class_t::copied, 2 * (uint64_t{whole} - needle + 1) * needle))
                {
                    return false;
                }
                uint32_t pieces = 1;
                for (uint32_t start = 0; start + needle <= whole;)
                {
                    if (memcmp(_bytes_of(texts[0]) + start, _bytes_of(texts[1]), needle) == 0)
                    {
                        pieces++;
                        start += needle;
                    }
                    else
                    {
                        start++;
                    }
                }
                uint64_t made = _new_array(machine, element, 0, pieces);
                if (made == 0)
                {
                    return false;
                }
                uint32_t begin = 0;
                for (uint32_t start = 0, piece = 0; piece < pieces; piece++)
                {
                    uint32_t end = whole;
                    if (piece + 1 < pieces)
                    {
                        while (memcmp(machine->texts.data[words[1] - 1].bytes.data + start, machine->texts.data[words[2] - 1].bytes.data, needle) != 0)
                        {
                            start++;
                        }
                        end = start;
                    }
                    uint64_t word = end == begin ? 0 : _new_text(machine, end - begin);
                    if (end > begin && word == 0)
                    {
                        PYCO_SCRIPT_UNUSED(_release_array(machine, made));
                        return false;
                    }
                    if (word != 0)
                    {
                        memcpy(machine->texts.data[word - 1].bytes.data, machine->texts.data[words[1] - 1].bytes.data + begin, end - begin);
                    }
                    memcpy(machine->arrays.data[made - 1].bytes.data + uint64_t{piece} * 8, &word, sizeof(word));
                    machine->arrays.data[made - 1].length = piece + 1;
                    begin = end + needle;
                    start = begin;
                }
                memcpy(slot, &made, sizeof(made));
                *referred[0].written = 1;
                PYCO_SCRIPT_UNUSED(_release_array(machine, words[0])); // a broken assumption is the machine's, kept there
                return true;
            }
            }
        }

        // A fixed array's row (005/06 R2, R35): its fixed record the one the row names, of the element type a scalar
        // row names, a record row's of a record element; each reference live, to a slot of its record, the array's that
        // record and a record row's element slot of its element's record; written but where `fixed_load_record` writes
        // its element whole, mutable where it is written through; a value within its type, an index within an integer
        // type (R1's 9, the memory assumption). Then the row's work as the VM does it, the index's trap before any
        // copy, each copy retaining what it writes before it releases what it overwrites. False when the allocator
        // refused.
        static bool _fixed_row(_machine_t *machine, outcome_t *outcome, const _frame_t *frame, uint64_t *registers, uint8_t *shadows, const instruction_t &instruction, uint32_t at)
        {
            format_t format = bytecode::opcode_info(instruction.opcode).format;
            uint32_t fixed = bytecode::record_of(instruction);
            if (!_assumed(machine, assumption_t::operands, fixed < machine->layouts.count) || !_assumed(machine, assumption_t::memory, bytecode::record(machine->program, fixed).kind == bytecode::record_kind_t::fixed))
            {
                return true;
            }
            bytecode::record_t row = bytecode::record(machine->program, fixed);
            uint32_t element = row.fields.data[0];
            bool scalar = format == format_t::fixed_at || format == format_t::fixed_put || format == format_t::fixed_fill;
            if (!_assumed(machine, assumption_t::operands, scalar ? element < bytecode::TYPE_COUNT && bytecode::element_type_of(instruction) == element : element >= bytecode::RECORD_BASE))
            {
                return true;
            }
            struct named_t
            {
                uint8_t reg;
                bool array;   // the fixed array's, else the element's slot
                bool through; // written through, so mutable
                bool whole;   // written whole, so it need not be written before
            };
            named_t named[2] = {};
            uint32_t count = 0;
            bool indexed = format != format_t::fixed_fill && format != format_t::fixed_record_fill;
            switch (format)
            {
            case format_t::fixed_at:
                named[count++] = {instruction.b, true, false, false};
                break;
            case format_t::fixed_put:
                named[count++] = {instruction.b, true, true, false};
                break;
            case format_t::fixed_record_at:
                named[count++] = {instruction.a, false, true, true};
                named[count++] = {instruction.b, true, false, false};
                break;
            case format_t::fixed_record_put:
                named[count++] = {instruction.b, true, true, false};
                named[count++] = {instruction.a, false, false, false};
                break;
            case format_t::fixed_fill:
                named[count++] = {instruction.a, true, true, false};
                break;
            default: // fixed_fill
                named[count++] = {instruction.a, true, true, false};
                named[count++] = {instruction.b, false, false, false};
                break;
            }
            _referred_t referred[2] = {};
            uint8_t *array_bytes = nullptr;
            uint8_t *element_bytes = nullptr;
            uint8_t *element_written = nullptr;
            for (uint32_t which = 0; which < count; which++)
            {
                uint8_t shadow = shadows[named[which].reg];
                bool live = (named[which].through ? shadow == _MUTABLE : _is_reference(shadow)) && _resolve(machine, registers[named[which].reg], &referred[which]);
                bool written = live && (*referred[which].written != 0 || (named[which].whole && !referred[which].field));
                bool fits = live && referred[which].record == (named[which].array ? fixed : element - bytecode::RECORD_BASE);
                if (!_assumed(machine, assumption_t::memory, live && fits && written))
                {
                    return true;
                }
                (named[which].array ? array_bytes : element_bytes) = referred[which].bytes;
                element_written = named[which].array ? element_written : referred[which].written;
            }
            uint8_t value_register = format == format_t::fixed_fill ? instruction.b : instruction.a;
            if ((format == format_t::fixed_put || format == format_t::fixed_fill) &&
                !_assumed(machine, assumption_t::types, _is_set(shadows[value_register]) && bytecode::set_within(_set_of(shadows[value_register]), static_cast<bytecode::type_t>(element))))
            {
                return true;
            }
            if (indexed && !_assumed(machine, assumption_t::types, _is_set(shadows[instruction.c]) && bytecode::set_in_class(bytecode::type_class_t::integer, _set_of(shadows[instruction.c]))))
            {
                return true;
            }
            uint64_t index = indexed ? registers[instruction.c] : 0;
            if (indexed && index >= row.length)
            {
                _trapped(machine, outcome, bytecode::trap_t::index_out_of_bounds, frame->function, at, false);
                return true;
            }
            uint64_t stride = _stride_of(machine, element);
            switch (format)
            {
            case format_t::fixed_at:
                PYCO_SCRIPT_UNUSED(_write(machine, registers, shadows, instruction, _field_bits(array_bytes + index * stride, element)));
                return true;
            case format_t::fixed_put:
            {
                uint64_t bits = registers[instruction.a];
                memcpy(array_bytes + index * stride, &bits, stride);
                return true;
            }
            case format_t::fixed_fill:
            {
                if (!_pay(machine, unpaid_class_t::copied, row.length * stride))
                {
                    return false; // AQ201: every element
                }
                uint64_t bits = registers[instruction.b];
                for (uint64_t place = 0; place < row.length; place++)
                {
                    memcpy(array_bytes + place * stride, &bits, stride);
                }
                return true;
            }
            default:
                break;
            }
            // A record row: from the element at the index to the element's slot, the other way, or the slot to every
            // element.
            uint32_t record = element - bytecode::RECORD_BASE;
            uint64_t first = format == format_t::fixed_record_fill ? 0 : index;
            uint64_t past = format == format_t::fixed_record_fill ? row.length : index + 1;
            if (!_pay(machine, unpaid_class_t::copied, (past - first) * stride) || !_pay_walks(machine, record, 2 * (past - first)))
            {
                return false; // AQ201: one element, or every element for a fill; AQ204: each one's retain and release
            }
            for (uint64_t place = first; place < past; place++)
            {
                uint8_t *in_array = array_bytes + place * stride;
                uint8_t *from = format == format_t::fixed_record_at ? in_array : element_bytes;
                uint8_t *to = format == format_t::fixed_record_at ? element_bytes : in_array;
                if (!_count(machine, record, from, _counting_t::retain) || !_count(machine, record, to, _counting_t::release))
                {
                    return true;
                }
                memmove(to, from, stride);
            }
            if (format == format_t::fixed_record_at)
            {
                *element_written = 1;
            }
            return true;
        }

        // A fixed array's slice (09, AQ184): `a` a mutable reference to an array of the fixed array's element, written
        // whole; `b` a reference to the fixed array the row names, written; its bounds integers, their bits read as
        // uint64s; `first <= end <= length` or `index_out_of_bounds`; then a new array of a copy of the elements kept,
        // each retained, `a`'s old array released after. False when refused.
        static bool _fixed_slice_row(_machine_t *machine, outcome_t *outcome, const _frame_t *frame, uint64_t *registers, uint8_t *shadows, const instruction_t &instruction, uint32_t at)
        {
            uint32_t fixed = bytecode::record_of(instruction);
            if (!_assumed(machine, assumption_t::operands, fixed < machine->layouts.count) || !_assumed(machine, assumption_t::memory, bytecode::record(machine->program, fixed).kind == bytecode::record_kind_t::fixed))
            {
                return true;
            }
            bytecode::record_t row = bytecode::record(machine->program, fixed);
            uint32_t element = row.fields.data[0];
            _referred_t made_place = {};
            _referred_t fixed_place = {};
            bool made_live = shadows[instruction.a] == _MUTABLE && _resolve(machine, registers[instruction.a], &made_place);
            bytecode::record_t made_row = made_live ? bytecode::record(machine->program, made_place.record) : bytecode::record_t{};
            bool made_fits = made_live && made_row.kind == bytecode::record_kind_t::array && made_row.fields.data[0] == element && (*made_place.written != 0 || !made_place.field);
            bool fixed_fits = _is_reference(shadows[instruction.b]) && _resolve(machine, registers[instruction.b], &fixed_place) && fixed_place.record == fixed && *fixed_place.written != 0;
            if (!_assumed(machine, assumption_t::memory, made_fits && fixed_fits))
            {
                return true;
            }
            uint8_t end_register = bytecode::fixed_slice_end(instruction);
            if (!_assumed(machine, assumption_t::types, _slice_bound_held(shadows[instruction.c]) && _slice_bound_held(shadows[end_register])))
            {
                return true;
            }
            uint64_t first = registers[instruction.c];
            uint64_t end = registers[end_register];
            if (first > end || end > row.length)
            {
                _trapped(machine, outcome, bytecode::trap_t::index_out_of_bounds, frame->function, at, false);
                return true;
            }
            uint64_t made = 0;
            if (end > first)
            {
                uint32_t length = static_cast<uint32_t>(end - first);
                made = _new_array(machine, element, length, length);
                if (made == 0)
                {
                    return false;
                }
                uint64_t stride = _stride_of(machine, element);
                uint8_t *to = _elements_of(machine, &machine->arrays.data[made - 1]);
                memcpy(to, fixed_place.bytes + first * stride, static_cast<size_t>(length * stride));
                for (uint32_t index = 0; index < length && element >= bytecode::RECORD_BASE; index++)
                {
                    if (!_count(machine, element - bytecode::RECORD_BASE, to + index * stride, _counting_t::retain))
                    {
                        return true;
                    }
                }
            }
            uint64_t old = 0;
            memcpy(&old, made_place.bytes, sizeof(old));
            memcpy(made_place.bytes, &made, sizeof(made));
            *made_place.written = 1;
            PYCO_SCRIPT_UNUSED(_release_array(machine, old)); // a broken assumption is the machine's, kept there
            return true;
        }

        // ---- 09's other methods (005/06-2c) -------------------------------------------------------------------------

        // A method row's method: an `array_call`'s first nine in its order, then `insert` and `reserve`, rows of their
        // own; a fixed array's five by their opcodes.
        enum class _method_t : uint8_t
        {
            last,
            remove,
            remove_record,
            clear,
            contains,
            index_of,
            sort,
            reversed,
            swap,
            sort_by, // by its keys' array (plans/006-abstraction 01 R13)
            insert,
            reserve,
        };

        static_assert(static_cast<uint32_t>(_method_t::sort_by) == static_cast<uint32_t>(bytecode::array_method_t::sort_by) && static_cast<uint32_t>(_method_t::insert) == bytecode::ARRAY_METHOD_COUNT,
                      "an array_call's methods first, in its order");

        // `sort`'s order (09, 11), the oracle's own: an integer's by its type; a float's by `<`, every NaN after every
        // number and equal to every other NaN, -0.0 equal to 0.0; a string's by its bytes, a prefix first.
        static bool _sorts_before(_machine_t *machine, const uint8_t *first, const uint8_t *second, uint32_t element)
        {
            if (element >= bytecode::RECORD_BASE)
            {
                uint64_t words[2] = {};
                memcpy(&words[0], first, sizeof(uint64_t));
                memcpy(&words[1], second, sizeof(uint64_t));
                _text_t *texts[2] = {};
                if (!_text_of(machine, words[0], &texts[0]) || !_text_of(machine, words[1], &texts[1]))
                {
                    return false; // the broken assumption is the machine's, which ends the run
                }
                uint32_t lengths[2] = {_length_of(texts[0]), _length_of(texts[1])};
                uint32_t common = lengths[0] < lengths[1] ? lengths[0] : lengths[1];
                if (!_pay(machine, unpaid_class_t::copied, common))
                {
                    return false; // AQ201: the shorter string's bytes; the spent count ends the sort (_sort_elements)
                }
                int32_t order = common == 0 ? 0 : memcmp(_bytes_of(texts[0]), _bytes_of(texts[1]), common);
                return order != 0 ? order < 0 : lengths[0] < lengths[1];
            }
            bytecode::type_t type = static_cast<bytecode::type_t>(element);
            uint64_t one = _field_bits(first, element);
            uint64_t other = _field_bits(second, element);
            if (type == bytecode::type_t::float32 || type == bytecode::type_t::float64)
            {
                double a = 0;
                double b = 0;
                if (type == bytecode::type_t::float32)
                {
                    float narrow[2] = {};
                    uint32_t bits[2] = {static_cast<uint32_t>(one), static_cast<uint32_t>(other)};
                    memcpy(narrow, bits, sizeof(narrow));
                    a = static_cast<double>(narrow[0]);
                    b = static_cast<double>(narrow[1]);
                }
                else
                {
                    memcpy(&a, &one, sizeof(a));
                    memcpy(&b, &other, sizeof(b));
                }
                return a == a && (b != b || a < b);
            }
            return bytecode::is_signed(type) ? static_cast<int64_t>(one) < static_cast<int64_t>(other) : one < other;
        }

        // `length` elements of `stride` bytes at `elements` sorted stably by insertion into a scratch run, the oracle's
        // own (not core's merge sort): each element placed after every one not after it. False when refused.
        // `sort_by`'s order, by core's one routine (006/01 R13), its keys compared by the oracle's own `sort` order.
        struct _key_order_t
        {
            _machine_t *machine;
            const uint8_t *keys;
            uint64_t stride;
            uint32_t element;
        };

        static bool _key_before(uint32_t first, uint32_t second, void *user_data)
        {
            const _key_order_t *order = static_cast<const _key_order_t *>(user_data);
            return _sorts_before(order->machine, order->keys + uint64_t{first} * order->stride, order->keys + uint64_t{second} * order->stride, order->element);
        }

        // The elements moved stably by their keys: the order from the keys alone, then the elements copied out in it
        // and back, their counts with them. False when refused or a comparison's bytes passed the input's limit.
        static bool _sort_elements_by(_machine_t *machine, uint8_t *elements, uint32_t length, uint64_t stride, const uint8_t *keys, uint64_t key_stride, uint32_t key)
        {
            core::array_t<uint32_t> order = {.allocator = machine->arrays.allocator};
            core::array_t<uint8_t> moved = {.allocator = machine->arrays.allocator};
            _key_order_t by = {.machine = machine, .keys = keys, .stride = key_stride, .element = key};
            bool kept = core::resize(&order, length) && core::resize(&moved, static_cast<uint32_t>(uint64_t{length} * stride)) &&
                        core::stable_order(order.data, length, _key_before, &by, machine->arrays.allocator) && !machine->unpaid_spent;
            for (uint32_t index = 0; index < length && kept; index++)
            {
                memcpy(moved.data + uint64_t{index} * stride, elements + uint64_t{order.data[index]} * stride, static_cast<size_t>(stride));
            }
            if (kept && length > 0)
            {
                memcpy(elements, moved.data, static_cast<size_t>(uint64_t{length} * stride));
            }
            core::destroy(&order);
            core::destroy(&moved);
            return kept;
        }

        static bool _sort_elements(_machine_t *machine, uint8_t *elements, uint32_t length, uint64_t stride, uint32_t element)
        {
            core::array_t<uint8_t> sorted = {.allocator = machine->arrays.allocator};
            if (!core::resize(&sorted, static_cast<uint32_t>(uint64_t{length} * stride)))
            {
                return false;
            }
            for (uint32_t placed = 0; placed < length; placed++)
            {
                const uint8_t *next = elements + uint64_t{placed} * stride;
                // A binary search for the first sorted element `next` goes before, so equal ones keep their order.
                uint32_t low = 0;
                uint32_t high = placed;
                while (low < high)
                {
                    uint32_t middle = low + (high - low) / 2;
                    if (_sorts_before(machine, next, sorted.data + uint64_t{middle} * stride, element))
                    {
                        high = middle;
                    }
                    else if (machine->unpaid_spent)
                    {
                        core::destroy(&sorted);
                        return false; // AQ201: a comparison's string bytes past the input's limit
                    }
                    else
                    {
                        low = middle + 1;
                    }
                }
                memmove(sorted.data + uint64_t{low + 1} * stride, sorted.data + uint64_t{low} * stride, static_cast<size_t>(uint64_t{placed - low} * stride));
                memcpy(sorted.data + uint64_t{low} * stride, next, static_cast<size_t>(stride));
            }
            if (length > 0)
            {
                memcpy(elements, sorted.data, static_cast<size_t>(uint64_t{length} * stride));
            }
            core::destroy(&sorted);
            return true;
        }

        // Whether `record` is an optional whose value is of `element`'s type word (005/04 R5).
        static bool _optional_of(const _machine_t *machine, uint32_t record, uint32_t element)
        {
            return _is_optional(machine, record) && bytecode::record(machine->program, _payload_of(machine, record)).fields.data[0] == element;
        }

        // The bytes of the strings a key holds, which the VM's hash reads (R13's `hashed`): a string's own, a struct's
        // and an enum's case's strings' together; a scalar's none. A key's nesting bounds the recursion (E9918).
        static uint64_t _key_text(_machine_t *machine, uint32_t type, const uint8_t *at)
        {
            if (type < bytecode::RECORD_BASE)
            {
                return 0;
            }
            uint32_t record = type - bytecode::RECORD_BASE;
            bytecode::record_t row = bytecode::record(machine->program, record);
            if (row.kind == bytecode::record_kind_t::string)
            {
                uint64_t word = 0;
                memcpy(&word, at, sizeof(word));
                _text_t *text = nullptr;
                return _text_of(machine, word, &text) ? _length_of(text) : 0;
            }
            if (row.kind == bytecode::record_kind_t::enumeration)
            {
                uint32_t tag = static_cast<uint32_t>(_field_bits(at, static_cast<uint32_t>(bytecode::type_t::uint32)));
                return tag < row.fields.count ? _key_text(machine, row.fields.data[tag], at + machine->offsets.data[machine->field_first.data[record] + tag]) : 0;
            }
            uint64_t bytes = 0;
            for (uint32_t field = 0; field < row.fields.count; field++)
            {
                uint32_t held = 0;
                uint64_t place = _field_place(machine, record, field, &held);
                bytes += _key_text(machine, held, at + place);
            }
            return bytes;
        }

        // A map's row (plans/005-data 07, opcodes.inc): its record a map's (R1's 9), the low byte the row's (a scalar
        // key's or value's type for `map_key_at` and `map_value_at`, 0 for the other primary rows, a method's `c` or 0
        // where it reads none); its map a live reference to a written slot of that record, mutable where the row
        // changes it; a destination a mutable reference to a slot of its record (a `?V`, an array of the keys or the
        // values, the part's), written or whole; a record key's or value's slot a live reference to a written slot of
        // its record, a scalar's a register within its type; a position an int32 (the memory and type assumptions).
        // Then the row's work as the IR's interpreter does it, its trap decided before anything changes (R4, R8): a
        // writing row makes its map its own, `out_of_memory` past R1's length. A position naming no entry traps with
        // `index_out_of_bounds` (R22). False when the allocator refused.
        static bool _map_row(_machine_t *machine, outcome_t *outcome, const _frame_t *frame, uint64_t *registers, uint8_t *shadows, const instruction_t &instruction, uint32_t at)
        {
            opcode_t opcode = instruction.opcode;
            uint32_t named = bytecode::record_of(instruction);
            bool fits = named < machine->layouts.count && bytecode::record(machine->program, named).kind == bytecode::record_kind_t::map;
            core::view_t<const uint32_t> types = fits ? bytecode::record(machine->program, named).fields : core::view_t<const uint32_t>{};
            uint32_t key = fits ? types.data[0] : 0;
            uint32_t value = fits ? types.data[1] : 0;
            uint8_t low = static_cast<uint8_t>(instruction.word);
            bool scalar_part = opcode == opcode_t::map_key_at || opcode == opcode_t::map_value_at;
            bool record_part = opcode == opcode_t::map_key_at_record || opcode == opcode_t::map_value_at_record;
            uint32_t part = opcode == opcode_t::map_key_at || opcode == opcode_t::map_key_at_record ? key : value;
            if (fits && scalar_part)
            {
                fits = part < bytecode::TYPE_COUNT && low == part;
            }
            else if (fits && (opcode == opcode_t::map_lookup || opcode == opcode_t::map_insert || opcode == opcode_t::map_next))
            {
                fits = low == 0;
            }
            else if (fits && record_part)
            {
                fits = part >= bytecode::RECORD_BASE;
            }
            else if (fits && (opcode == opcode_t::map_length || opcode == opcode_t::map_clear || opcode == opcode_t::map_keys || opcode == opcode_t::map_values || opcode == opcode_t::map_own))
            {
                fits = instruction.c == 0;
            }
            else if (fits && opcode == opcode_t::map_value_store)
            {
                fits = value < bytecode::TYPE_COUNT; // a scalar value written back (R7); a record's is bound
            }
            if (!_assumed(machine, assumption_t::operands, fits))
            {
                return true;
            }
            // The map: `a`'s for an insert, `clear`, `map_own` and `map_value_store` (R7), `b`'s for the rest; mutable
            // where it is changed.
            bool storing = opcode == opcode_t::map_value_store;
            bool map_in_a = opcode == opcode_t::map_insert || opcode == opcode_t::map_clear || opcode == opcode_t::map_own || storing;
            bool changes = map_in_a || opcode == opcode_t::map_remove;
            uint8_t map_register = map_in_a ? instruction.a : instruction.b;
            _referred_t map_place = {};
            bool live = (changes ? shadows[map_register] == _MUTABLE : _is_reference(shadows[map_register])) && _resolve(machine, registers[map_register], &map_place);
            if (!_assumed(machine, assumption_t::memory, live && map_place.record == named && *map_place.written != 0))
            {
                return true;
            }
            // The destination a row writes whole: a lookup's and a removal's `?V`, `keys()`'s and `values()`'s array,
            // an entry's record part.
            bool destination = opcode == opcode_t::map_lookup || opcode == opcode_t::map_remove || opcode == opcode_t::map_keys || opcode == opcode_t::map_values || record_part;
            _referred_t other = {};
            if (destination)
            {
                bool held = shadows[instruction.a] == _MUTABLE && _resolve(machine, registers[instruction.a], &other) && (*other.written != 0 || !other.field);
                if (held && (opcode == opcode_t::map_lookup || opcode == opcode_t::map_remove))
                {
                    held = _optional_of(machine, other.record, value);
                }
                else if (held && (opcode == opcode_t::map_keys || opcode == opcode_t::map_values))
                {
                    bytecode::record_t array = bytecode::record(machine->program, other.record);
                    held = array.kind == bytecode::record_kind_t::array && array.fields.data[0] == (opcode == opcode_t::map_keys ? key : value);
                }
                else if (held)
                {
                    held = other.record == part - bytecode::RECORD_BASE;
                }
                if (!_assumed(machine, assumption_t::memory, held))
                {
                    return true;
                }
            }
            // The key's and the value's places: a record's slot, or a scalar's register.
            uint8_t key_register = opcode == opcode_t::map_insert ? instruction.b : instruction.c;
            bool takes_key = opcode == opcode_t::map_lookup || opcode == opcode_t::map_remove || opcode == opcode_t::map_contains || opcode == opcode_t::map_insert || opcode == opcode_t::map_find;
            bool takes_value = opcode == opcode_t::map_insert || storing;
            uint8_t operands[2] = {key_register, instruction.c};
            uint32_t operand_types[2] = {key, value};
            bool taken[2] = {takes_key, takes_value};
            uint64_t scalars[2] = {};
            const uint8_t *places[2] = {};
            for (uint32_t which = 0; which < 2; which++)
            {
                if (!taken[which])
                {
                    continue;
                }
                uint32_t type = operand_types[which];
                if (type >= bytecode::RECORD_BASE)
                {
                    _referred_t place = {};
                    bool held = _is_reference(shadows[operands[which]]) && _resolve(machine, registers[operands[which]], &place) && place.record == type - bytecode::RECORD_BASE && *place.written != 0;
                    if (!_assumed(machine, assumption_t::memory, held))
                    {
                        return true;
                    }
                    places[which] = place.bytes;
                    continue;
                }
                if (!_assumed(machine, assumption_t::types, _is_set(shadows[operands[which]]) && bytecode::set_within(_set_of(shadows[operands[which]]), static_cast<bytecode::type_t>(type))))
                {
                    return true;
                }
                memcpy(&scalars[which], &registers[operands[which]], sizeof(uint64_t)); // little-endian: its low bytes its value
                places[which] = reinterpret_cast<const uint8_t *>(&scalars[which]);
            }
            // A position: an int32, `c`'s, or a store's `b` (R7).
            bool positioned = opcode == opcode_t::map_next || scalar_part || record_part || storing;
            uint8_t position_register = storing ? instruction.b : instruction.c;
            if (positioned && !_assumed(machine, assumption_t::types, _is_set(shadows[position_register]) && bytecode::set_within(_set_of(shadows[position_register]), bytecode::type_t::int32)))
            {
                return true;
            }
            uint64_t word = 0;
            memcpy(&word, map_place.bytes, sizeof(word));
            _map_t *map = nullptr;
            if (!_map_of(machine, word, &map))
            {
                return true;
            }
            uint32_t length = _length_of(map);
            uint64_t key_size = _stride_of(machine, key);
            uint64_t value_size = _stride_of(machine, value);
            uint64_t entry_size = key_size + value_size;
            // R13, AQ201: a search's keys compared, the VM's probes at most them (`probed`), and its key's strings
            // hashed (`hashed`), before it; a record key's comparisons pay their own walks.
            if (takes_key && (!_pay(machine, unpaid_class_t::probed, uint64_t{length} * key_size) || !_pay(machine, unpaid_class_t::hashed, _key_text(machine, key, places[0]))))
            {
                return false;
            }
            uint32_t found = UINT32_MAX; // a live entry's block position, or none (AQ255)
            if (takes_key && !_map_find(machine, map, places[0], &found))
            {
                return false;
            }
            // The row's work, paid whole before any of it (AQ201, AQ204): a copy on write's entries and their counted
            // parts retained; a removal's later entries moved, an insert's entry appended and its share of the index's
            // growth; a value, a part, the keys or the values copied out; and every counted walk the row makes.
            uint64_t key_walk = key >= bytecode::RECORD_BASE ? machine->counted_bytes.data[key - bytecode::RECORD_BASE] : 0;
            uint64_t value_walk = value >= bytecode::RECORD_BASE ? machine->counted_bytes.data[value - bytecode::RECORD_BASE] : 0;
            uint64_t destination_walk = destination ? machine->counted_bytes.data[other.record] : 0;
            uint64_t copied = 0;
            uint64_t rebuilt = 0;
            uint64_t walks = 0;
            uint64_t rehashed = 0;
            bool present = found != UINT32_MAX;
            if ((opcode == opcode_t::map_insert || (opcode == opcode_t::map_remove && present) || opcode == opcode_t::map_own || storing) && map != nullptr && map->count != 1)
            {
                copied += uint64_t{length} * entry_size;
                walks += uint64_t{length} * (key_walk + value_walk);
                // A program's map is seeded 0 and its copy the run's seed, so the VM hashes each key again (AQ248):
                // their strings paid, whatever the run's seed, which the oracle does not hold.
                for (uint32_t entry = 0; entry < map->used && map->count == _PROGRAMS; entry++)
                {
                    rehashed += map->dead.data[entry] == 0 ? _key_text(machine, key, _entry_of(machine, map, entry)) : 0;
                }
            }
            switch (opcode)
            {
            case opcode_t::map_lookup:
                copied += value_size;
                walks += value_walk + destination_walk;
                break;
            case opcode_t::map_insert:
                copied += present ? value_size : 0;
                rebuilt += present ? 0 : entry_size + 2 * sizeof(uint64_t);
                walks += present ? 2 * value_walk : key_walk + value_walk;
                break;
            case opcode_t::map_remove:
                copied += present ? value_size : 0;
                rebuilt += present ? uint64_t{map->used - found - 1} * entry_size : 0; // the later block entries
                walks += destination_walk + (present ? key_walk : 0);
                break;
            case opcode_t::map_clear:
                walks += map != nullptr && map->count == 1 ? uint64_t{length} * (key_walk + value_walk) : 0;
                break;
            case opcode_t::map_keys:
            case opcode_t::map_values:
                copied += uint64_t{length} * (opcode == opcode_t::map_keys ? key_size : value_size);
                walks += uint64_t{length} * (opcode == opcode_t::map_keys ? key_walk : value_walk) + destination_walk;
                break;
            case opcode_t::map_key_at_record:
            case opcode_t::map_value_at_record:
                copied += _stride_of(machine, part);
                walks += 2 * (opcode == opcode_t::map_key_at_record ? key_walk : value_walk);
                break;
            case opcode_t::map_value_store:
                copied += value_size; // a scalar value (R7)
                break;
            default:
                break;
            }
            if (!_pay(machine, unpaid_class_t::copied, copied) || !_pay(machine, unpaid_class_t::rebuilt, rebuilt) || !_pay(machine, unpaid_class_t::counted, walks) ||
                !_pay(machine, unpaid_class_t::hashed, rehashed))
            {
                return false;
            }
            switch (opcode)
            {
            case opcode_t::map_own:
            case opcode_t::map_value_store:
            {
                // A reference loop's (R7): the map made its own, a shared one copied, an empty one left so; then a
                // store's live position checked in the map it owns, outside its entries `index_out_of_bounds`, and the
                // scalar value written there.
                _map_t *own = map;
                if (map != nullptr && map->count != 1)
                {
                    bool limited = false;
                    own = _own_map(machine, map_place.bytes, key, value, false, &limited);
                    if (own == nullptr)
                    {
                        if (limited)
                        {
                            _trapped(machine, outcome, bytecode::trap_t::out_of_memory, frame->function, at, false);
                            return true;
                        }
                        return false;
                    }
                }
                if (!storing)
                {
                    return true;
                }
                uint64_t position = registers[instruction.b];
                if (!_live_at(own, position))
                {
                    _trapped(machine, outcome, bytecode::trap_t::index_out_of_bounds, frame->function, at, false);
                    return true;
                }
                memmove(_entry_of(machine, own, static_cast<uint32_t>(position)) + key_size, places[1], static_cast<size_t>(value_size));
                return true;
            }
            case opcode_t::map_length:
                PYCO_SCRIPT_UNUSED(_write(machine, registers, shadows, instruction, length));
                return true;
            case opcode_t::map_contains:
                PYCO_SCRIPT_UNUSED(_write(machine, registers, shadows, instruction, present ? 1 : 0));
                return true;
            case opcode_t::map_find:
                // The key's live entry's position in the block, or -1 as an int32's canonical bits (R20, AQ255).
                PYCO_SCRIPT_UNUSED(_write(machine, registers, shadows, instruction, present ? found : UINT64_MAX));
                return true;
            case opcode_t::map_next:
            {
                // The first live entry at or after the position in the block, as the VM's `_map_next` (AQ255): its
                // int32's low bits as a uint32, so a negative one is past every block.
                uint64_t next = UINT64_MAX;
                for (uint64_t position = static_cast<uint32_t>(registers[instruction.c]); map != nullptr && position < map->used && next == UINT64_MAX; position++)
                {
                    next = map->dead.data[position] == 0 ? position : UINT64_MAX;
                }
                PYCO_SCRIPT_UNUSED(_write(machine, registers, shadows, instruction, next));
                return true;
            }
            case opcode_t::map_key_at:
            case opcode_t::map_value_at:
            case opcode_t::map_key_at_record:
            case opcode_t::map_value_at_record:
            {
                uint64_t position = registers[instruction.c];
                if (!_live_at(map, position))
                {
                    _trapped(machine, outcome, bytecode::trap_t::index_out_of_bounds, frame->function, at, false);
                    return true;
                }
                bool is_key = opcode == opcode_t::map_key_at || opcode == opcode_t::map_key_at_record;
                uint8_t *from = _entry_of(machine, map, static_cast<uint32_t>(position)) + (is_key ? 0 : key_size);
                if (scalar_part)
                {
                    PYCO_SCRIPT_UNUSED(_write(machine, registers, shadows, instruction, _field_bits(from, part)));
                    return true;
                }
                // A record part copied whole: retained, then what the slot held released, then the bytes.
                uint32_t record = part - bytecode::RECORD_BASE;
                if (!_count(machine, record, from, _counting_t::retain) || !_count(machine, record, other.bytes, _counting_t::release))
                {
                    return false;
                }
                memcpy(other.bytes, from, static_cast<size_t>(_record_size(machine, record)));
                *other.written = 1;
                return true;
            }
            case opcode_t::map_lookup:
            {
                // The `?V` written whole: the value's copy retained, what it held released, then its bytes and
                // presence.
                uint8_t *from = present ? _entry_of(machine, map, found) + key_size : nullptr;
                if ((from != nullptr && !_count_part(machine, value, from, _counting_t::retain)) || !_count(machine, other.record, other.bytes, _counting_t::release))
                {
                    return false;
                }
                memset(other.bytes, 0, static_cast<size_t>(_record_size(machine, other.record)));
                if (from != nullptr)
                {
                    memcpy(other.bytes, from, static_cast<size_t>(value_size));
                    other.bytes[_presence_of(machine, other.record)] = 1;
                }
                *other.written = 1;
                return true;
            }
            case opcode_t::map_insert:
            {
                bool limited = false;
                _map_t *own = _own_map(machine, map_place.bytes, key, value, !present, &limited);
                if (own == nullptr)
                {
                    if (limited)
                    {
                        _trapped(machine, outcome, bytecode::trap_t::out_of_memory, frame->function, at, false);
                        return true;
                    }
                    return false;
                }
                if (!_count_part(machine, value, const_cast<uint8_t *>(places[1]), _counting_t::retain))
                {
                    return false;
                }
                if (present)
                {
                    // Replaced in its place: the new value retained, the old released, then the bytes. A copy
                    // compacted, so its position is found again in the block it owns, as a removal's is and as the VM's
                    // insert finds it (AQ443: the shared block's position, past a dead entry, wrote past the copy's).
                    if (own != map && !_map_find(machine, own, places[0], &found))
                    {
                        return false;
                    }
                    uint8_t *entry = _entry_of(machine, own, found);
                    if (!_count_part(machine, value, entry + key_size, _counting_t::release))
                    {
                        return false;
                    }
                    memmove(entry + key_size, places[1], static_cast<size_t>(value_size));
                    return true;
                }
                // Appended at the block's end, its key retained too (AQ255: after its dead entries, as the VM's).
                if (!_count_part(machine, key, const_cast<uint8_t *>(places[0]), _counting_t::retain) || own->bytes.count + entry_size > UINT32_MAX || !core::resize(&own->bytes, static_cast<uint32_t>(own->bytes.count + entry_size)) ||
                    !core::push(&own->dead, uint8_t{0}))
                {
                    return false;
                }
                uint8_t *entry = _entry_of(machine, own, own->used);
                memcpy(entry, places[0], static_cast<size_t>(key_size));
                memcpy(entry + key_size, places[1], static_cast<size_t>(value_size));
                own->used++;
                own->length++;
                return true;
            }
            case opcode_t::map_remove:
            {
                if (!present)
                {
                    // None: the map unchanged, made its own by nothing (R8).
                    if (!_count(machine, other.record, other.bytes, _counting_t::release))
                    {
                        return false;
                    }
                    memset(other.bytes, 0, static_cast<size_t>(_record_size(machine, other.record)));
                    *other.written = 1;
                    return true;
                }
                bool limited = false;
                _map_t *own = _own_map(machine, map_place.bytes, key, value, false, &limited);
                if (own == nullptr)
                {
                    return false;
                }
                // The value moved out, its counts with it; the key released; the entry dead, its bytes zero, and the
                // block compacted past R2's bound (AQ255, the VM's removal). A copy compacted, so its position is
                // found again in the block it owns.
                if (own != map && !_map_find(machine, own, places[0], &found))
                {
                    return false;
                }
                uint8_t *entry = _entry_of(machine, own, found);
                if (!_count(machine, other.record, other.bytes, _counting_t::release) || !_count_part(machine, key, entry, _counting_t::release))
                {
                    return false;
                }
                memset(other.bytes, 0, static_cast<size_t>(_record_size(machine, other.record)));
                memcpy(other.bytes, entry + key_size, static_cast<size_t>(value_size));
                other.bytes[_presence_of(machine, other.record)] = 1;
                *other.written = 1;
                memset(entry, 0, static_cast<size_t>(entry_size));
                own->dead.data[found] = 1;
                own->length--;
                if (_map_compacts(own->used, own->length))
                {
                    _compact_map(machine, own);
                }
                return true;
            }
            case opcode_t::map_clear:
            {
                if (map == nullptr)
                {
                    return true;
                }
                if (map->count != 1)
                {
                    uint64_t zero = 0;
                    memcpy(map_place.bytes, &zero, sizeof(zero));
                    return _release_map(machine, word);
                }
                for (uint32_t position = 0; position < map->used; position++)
                {
                    uint8_t *entry = _entry_of(machine, map, position);
                    if (map->dead.data[position] == 0 && (!_count_part(machine, key, entry, _counting_t::release) || !_count_part(machine, value, entry + key_size, _counting_t::release)))
                    {
                        return false;
                    }
                    map = &machine->maps.data[word - 1];
                }
                map = &machine->maps.data[word - 1];
                map->length = 0;
                map->used = 0; // its room kept (the VM's `_map_clear`)
                map->bytes.count = 0;
                map->dead.count = 0;
                return true;
            }
            default: // map_keys, map_values
            {
                bool keys = opcode == opcode_t::map_keys;
                uint32_t element = keys ? key : value;
                uint64_t stride = keys ? key_size : value_size;
                uint64_t made = 0;
                if (length > 0)
                {
                    made = _new_array(machine, element, length, length);
                    if (made == 0)
                    {
                        return false;
                    }
                    map = &machine->maps.data[word - 1]; // the tables apart: an array's push moves no map
                    uint32_t gathered = 0;
                    for (uint32_t position = 0; position < map->used; position++)
                    {
                        if (map->dead.data[position] != 0)
                        {
                            continue;
                        }
                        uint8_t *into = machine->arrays.data[made - 1].bytes.data + uint64_t{gathered++} * stride;
                        memcpy(into, _entry_of(machine, map, position) + (keys ? 0 : key_size), static_cast<size_t>(stride));
                        if (!_count_part(machine, element, into, _counting_t::retain))
                        {
                            return false;
                        }
                    }
                }
                uint64_t old = 0;
                memcpy(&old, other.bytes, sizeof(old));
                memcpy(other.bytes, &made, sizeof(made));
                *other.written = 1;
                return _release_array(machine, old);
            }
            }
        }

        // 09's other methods (005/06-2c): an `array_call` row, `insert`'s and `reserve`'s rows, and a fixed array's
        // five. Every bit the row does not use zero, and the record or type it names in range (R1's 9); each reference
        // live, to a slot of its record: the array an array (a fixed row's the fixed record it names, an `insert`'s or
        // a `reserve`'s of the element it names), a record element's value or destination of its record, `last`'s an
        // optional of the element (the record its row names), `index_of`'s a `?int32`, `reversed`'s destination its
        // source's record; written but where the row writes it whole; mutable where it is written through. Each value
        // within the element's type, an index or a count within an integer type, `sort`'s element ordered (the memory
        // and type assumptions). Then the row's work as the IR's interpreter does it, its trap decided before anything
        // is made or moved (R16): each pair of a dynamic array's own elements compared one step, a fixed array's
        // nothing, and `sort` charged by its length before it starts, either kind's (R33). False when the allocator
        // refused.
        static bool _method_row(_machine_t *machine, outcome_t *outcome, const _frame_t *frame, uint64_t *registers, uint8_t *shadows, const instruction_t &instruction, uint32_t at)
        {
            format_t format = bytecode::opcode_info(instruction.opcode).format;
            bool fixed = format == format_t::fixed_method;
            _method_t method = _method_t::insert;
            uint8_t third = instruction.c;
            bool bits = true;
            uint32_t named_element = UINT32_MAX; // the element an `insert` or a `reserve` names
            switch (format)
            {
            case format_t::array_call:
            {
                uint32_t code = instruction.word & 0xFF;
                bits = code < bytecode::ARRAY_METHOD_COUNT;
                method = static_cast<_method_t>(code);
                third = bytecode::array_method_third(instruction);
                if (bits && method == _method_t::last)
                {
                    bits = bytecode::array_method_record(instruction) < machine->layouts.count;
                }
                else if (bits)
                {
                    bool reads_third = method == _method_t::remove || method == _method_t::remove_record || method == _method_t::contains || method == _method_t::index_of || method == _method_t::swap;
                    bits = (instruction.word >> 24) == 0 && (reads_third || third == 0) &&
                           (method == _method_t::remove ? bytecode::array_method_type(instruction) < bytecode::TYPE_COUNT : bytecode::array_method_type(instruction) == 0);
                }
                break;
            }
            case format_t::fixed_method:
                method = instruction.opcode == opcode_t::fixed_contains   ? _method_t::contains
                         : instruction.opcode == opcode_t::fixed_index_of ? _method_t::index_of
                         : instruction.opcode == opcode_t::fixed_sort     ? _method_t::sort
                         : instruction.opcode == opcode_t::fixed_reversed ? _method_t::reversed
                         : instruction.opcode == opcode_t::fixed_sort_by  ? _method_t::sort_by
                                                                          : _method_t::swap;
                bits = bytecode::record_of(instruction) < machine->layouts.count;
                break;
            default: // array_insert, array_reserve
            {
                bool scalar = instruction.opcode == opcode_t::array_insert || instruction.opcode == opcode_t::array_reserve;
                method = format == format_t::array_insert ? _method_t::insert : _method_t::reserve;
                uint32_t named = bytecode::grown_element_of(instruction);
                bits = scalar ? named < bytecode::TYPE_COUNT : named < machine->layouts.count;
                bits = bits && (format != format_t::array_reserve || (instruction.word & 0xFF & ~bytecode::RESERVE_UNSIGNED) == 0);
                named_element = scalar ? named : bytecode::RECORD_BASE + named;
                break;
            }
            }
            if (!_assumed(machine, assumption_t::operands, bits))
            {
                return true;
            }
            // The array, or the fixed array: `b`'s for the reading ones and `remove`, else `a`'s.
            bool array_in_b = method == _method_t::last || method == _method_t::remove || method == _method_t::remove_record || method == _method_t::contains || method == _method_t::index_of || method == _method_t::reversed;
            bool writes_array = method == _method_t::remove || method == _method_t::remove_record || method == _method_t::clear || method == _method_t::sort || method == _method_t::swap || method == _method_t::insert ||
                                method == _method_t::reserve || method == _method_t::sort_by;
            uint8_t array_register = array_in_b ? instruction.b : instruction.a;
            uint8_t array_shadow = shadows[array_register];
            _referred_t array_place = {};
            bool live = (writes_array ? array_shadow == _MUTABLE : _is_reference(array_shadow)) && _resolve(machine, registers[array_register], &array_place);
            bytecode::record_t array_row = live ? bytecode::record(machine->program, array_place.record) : bytecode::record_t{};
            bool fits = live && (fixed ? array_place.record == bytecode::record_of(instruction) && array_row.kind == bytecode::record_kind_t::fixed : array_row.kind == bytecode::record_kind_t::array);
            uint32_t element = fits ? array_row.fields.data[0] : UINT32_MAX;
            fits = fits && (named_element == UINT32_MAX || element == named_element);
            if (!_assumed(machine, assumption_t::memory, fits && *array_place.written != 0))
            {
                return true;
            }
            bool record_element = element >= bytecode::RECORD_BASE;
            uint32_t element_record = record_element ? element - bytecode::RECORD_BASE : 0;
            // The other slot a row names: `last`'s, `index_of`'s, `reversed`'s and a record `remove`'s destination,
            // written whole and mutable; a record element's value for `contains`, `index_of` and `insert`, written.
            _referred_t other = {};
            bool other_holds = true;
            switch (method)
            {
            case _method_t::last:
                other_holds = shadows[instruction.a] == _MUTABLE && _resolve(machine, registers[instruction.a], &other) && other.record == bytecode::array_method_record(instruction) &&
                              _optional_of(machine, other.record, element) && (*other.written != 0 || !other.field);
                break;
            case _method_t::index_of:
            case _method_t::reversed:
            case _method_t::remove_record:
            {
                bool held = false;
                if (shadows[instruction.a] == _MUTABLE && _resolve(machine, registers[instruction.a], &other))
                {
                    held = method == _method_t::index_of ? _optional_of(machine, other.record, static_cast<uint32_t>(bytecode::type_t::int32))
                           : method == _method_t::reversed ? other.record == array_place.record
                                                           : record_element && other.record == element_record;
                }
                other_holds = held && (*other.written != 0 || !other.field);
                break;
            }
            case _method_t::sort_by:
            {
                // Its keys (006/01 R13): an array of a type `sort` orders, written, read through `b`.
                bool held = _is_reference(shadows[instruction.b]) && _resolve(machine, registers[instruction.b], &other) && *other.written != 0 && !other.field;
                bytecode::record_t keys = held ? bytecode::record(machine->program, other.record) : bytecode::record_t{};
                uint32_t key = held && keys.kind == bytecode::record_kind_t::array ? keys.fields.data[0] : UINT32_MAX;
                other_holds = key != UINT32_MAX && (key >= bytecode::RECORD_BASE ? bytecode::record(machine->program, key - bytecode::RECORD_BASE).kind == bytecode::record_kind_t::string : key != static_cast<uint32_t>(bytecode::type_t::boolean));
                break;
            }
            default:
                break;
            }
            if (!_assumed(machine, assumption_t::memory, other_holds))
            {
                return true;
            }
            // A record element's value slot, or a scalar's value register.
            uint8_t value_register = method == _method_t::insert ? instruction.b : third;
            bool takes_value = method == _method_t::contains || method == _method_t::index_of || method == _method_t::insert;
            _referred_t value_place = {};
            if (takes_value && record_element)
            {
                bool held = _is_reference(shadows[value_register]) && _resolve(machine, registers[value_register], &value_place) && value_place.record == element_record && *value_place.written != 0;
                if (!_assumed(machine, assumption_t::memory, held))
                {
                    return true;
                }
            }
            else if (takes_value && !_assumed(machine, assumption_t::types, _is_set(shadows[value_register]) && bytecode::set_within(_set_of(shadows[value_register]), static_cast<bytecode::type_t>(element))))
            {
                return true;
            }
            // The element a row's form needs: a scalar `remove`'s the type it names, a record `remove`'s a record;
            // `sort`'s ordered.
            bool element_holds = true;
            if (method == _method_t::remove)
            {
                element_holds = element == bytecode::array_method_type(instruction);
            }
            else if (method == _method_t::sort)
            {
                element_holds = record_element ? bytecode::record(machine->program, element_record).kind == bytecode::record_kind_t::string : element != static_cast<uint32_t>(bytecode::type_t::boolean);
            }
            if (!_assumed(machine, assumption_t::memory, element_holds))
            {
                return true;
            }
            // Indexes and a count: integers.
            uint8_t integers[2] = {};
            uint32_t integer_count = 0;
            switch (method)
            {
            case _method_t::remove:
            case _method_t::remove_record:
            case _method_t::insert:
                integers[integer_count++] = third;
                break;
            case _method_t::swap:
                integers[integer_count++] = instruction.b;
                integers[integer_count++] = third;
                break;
            case _method_t::reserve:
                integers[integer_count++] = instruction.b;
                break;
            default:
                break;
            }
            for (uint32_t which = 0; which < integer_count; which++)
            {
                if (!_assumed(machine, assumption_t::types, _is_set(shadows[integers[which]]) && bytecode::set_in_class(bytecode::type_class_t::integer, _set_of(shadows[integers[which]]))))
                {
                    return true;
                }
            }
            // The elements: a fixed array's in its place, a dynamic array's in its entry.
            uint64_t word = 0;
            _array_t *array = nullptr;
            if (!fixed)
            {
                memcpy(&word, array_place.bytes, sizeof(word));
                if (!_array_of(machine, word, &array))
                {
                    return true;
                }
            }
            uint64_t stride = element == UINT32_MAX ? 0 : _stride_of(machine, element);
            uint32_t length = fixed ? array_row.length : _length_of(array);
            uint8_t *elements = fixed ? array_place.bytes : _elements_of(machine, array);
            switch (method)
            {
            case _method_t::contains:
            case _method_t::index_of:
            {
                uint64_t scalar = record_element ? 0 : registers[value_register];
                const uint8_t *value = record_element ? value_place.bytes : reinterpret_cast<const uint8_t *>(&scalar);
                // AQ201: a fixed array's scalar elements, no step each, before the walk; a record element's bytes by
                // `_equal` at each pair, a fixed array's and a dynamic array's alike.
                if (fixed && !record_element && !_pay(machine, unpaid_class_t::walked, uint64_t{length} * stride))
                {
                    return false;
                }
                uint32_t found = length;
                for (uint32_t index = 0; index < length && found == length; index++)
                {
                    if (!fixed && ++*machine->steps > machine->step_budget)
                    {
                        machine->exhausted = true;
                        break;
                    }
                    bool equal = false;
                    const uint8_t *held = elements + uint64_t{index} * stride;
                    if (!record_element)
                    {
                        equal = _scalars_equal(held, value, element);
                    }
                    else if (!_equal(machine, element_record, held, value, &equal))
                    {
                        return false;
                    }
                    if (machine->exhausted)
                    {
                        break;
                    }
                    found = equal ? index : length;
                }
                if (machine->exhausted)
                {
                    _trapped(machine, outcome, bytecode::trap_t::budget_exhausted, frame->function, at, false); // R33: at the row
                    return true;
                }
                if (method == _method_t::contains)
                {
                    PYCO_SCRIPT_UNUSED(_write(machine, registers, shadows, instruction, found < length ? 1 : 0));
                    return true;
                }
                // `?int32`: its value, then its presence; nothing counted in it.
                memset(other.bytes, 0, static_cast<size_t>(_record_size(machine, other.record)));
                if (found < length)
                {
                    int32_t index = static_cast<int32_t>(found);
                    memcpy(other.bytes, &index, sizeof(index));
                    other.bytes[_presence_of(machine, other.record)] = 1;
                }
                *other.written = 1;
                return true;
            }
            case _method_t::last:
            {
                if (!_pay(machine, unpaid_class_t::copied, stride))
                {
                    return false; // AQ201: one element
                }
                uint8_t *last = length > 0 ? elements + uint64_t{length - 1} * stride : nullptr;
                if (!_pay(machine, unpaid_class_t::counted, (last != nullptr && record_element ? machine->counted_bytes.data[element_record] : 0) + machine->counted_bytes.data[other.record]))
                {
                    return false; // AQ204: the element's retain and the destination's release
                }
                if (last != nullptr && record_element && !_count(machine, element_record, last, _counting_t::retain))
                {
                    return true;
                }
                // The array held across the destination's release (R29's order), a dynamic one's.
                uint64_t held = 0;
                if (!fixed)
                {
                    memcpy(&held, array_place.bytes, sizeof(held));
                    _hold_array(machine, array_place.bytes);
                }
                bool released = _count(machine, other.record, other.bytes, _counting_t::release);
                if (released)
                {
                    memset(other.bytes, 0, static_cast<size_t>(_record_size(machine, other.record)));
                    if (last != nullptr)
                    {
                        memcpy(other.bytes, last, static_cast<size_t>(stride));
                        other.bytes[_presence_of(machine, other.record)] = 1;
                    }
                    *other.written = 1;
                }
                if (!fixed)
                {
                    PYCO_SCRIPT_UNUSED(_let_go_array(machine, held));
                }
                return true;
            }
            case _method_t::reversed:
            {
                if (fixed)
                {
                    if (!_pay(machine, unpaid_class_t::copied, uint64_t{length} * stride))
                    {
                        return false; // AQ201: every element; a dynamic array's reversal is an allocation
                    }
                    // In place when the destination is the source; else each element retained, the destination's
                    // old elements released, then the copy.
                    if (other.bytes == elements)
                    {
                        for (uint32_t index = 0; index < length / 2; index++)
                        {
                            for (uint64_t place = 0; place < stride; place++)
                            {
                                uint8_t kept = elements[index * stride + place];
                                elements[index * stride + place] = elements[(length - 1 - index) * stride + place];
                                elements[(length - 1 - index) * stride + place] = kept;
                            }
                        }
                        return true;
                    }
                    if (!_pay(machine, unpaid_class_t::counted, (record_element ? uint64_t{length} * machine->counted_bytes.data[element_record] : 0) + machine->counted_bytes.data[other.record]))
                    {
                        return false; // AQ204: each element's retain and the destination's release
                    }
                    for (uint32_t index = 0; index < length && record_element; index++)
                    {
                        if (!_count(machine, element_record, elements + uint64_t{index} * stride, _counting_t::retain))
                        {
                            return true;
                        }
                    }
                    if (!_count(machine, other.record, other.bytes, _counting_t::release))
                    {
                        return true;
                    }
                    for (uint32_t index = 0; index < length; index++)
                    {
                        memcpy(other.bytes + uint64_t{index} * stride, elements + uint64_t{length - 1 - index} * stride, static_cast<size_t>(stride));
                    }
                    *other.written = 1;
                    return true;
                }
                uint64_t made = 0;
                if (length > 0)
                {
                    made = _new_array(machine, element, length, length);
                    if (made == 0)
                    {
                        return false;
                    }
                    // The table may have moved: the source's elements found again.
                    const uint8_t *from = _elements_of(machine, &machine->arrays.data[word - 1]);
                    uint8_t *to = _elements_of(machine, &machine->arrays.data[made - 1]);
                    for (uint32_t index = 0; index < length; index++)
                    {
                        memcpy(to + uint64_t{index} * stride, from + uint64_t{length - 1 - index} * stride, static_cast<size_t>(stride));
                        if (record_element && !_count(machine, element_record, to + uint64_t{index} * stride, _counting_t::retain))
                        {
                            return true;
                        }
                    }
                }
                uint64_t old = 0;
                memcpy(&old, other.bytes, sizeof(old));
                memcpy(other.bytes, &made, sizeof(made));
                *other.written = 1;
                PYCO_SCRIPT_UNUSED(_release_array(machine, old)); // a broken assumption is the machine's, kept there
                return true;
            }
            default:
                break;
            }
            // The writing ones: each trap first, then the array made its own.
            uint64_t room = length;
            switch (method)
            {
            case _method_t::insert:
                // An index's canonical bits as a uint64, so a negative one of a signed type is past every length.
                if (registers[third] > length)
                {
                    _trapped(machine, outcome, bytecode::trap_t::index_out_of_bounds, frame->function, at, false);
                    return true;
                }
                room = uint64_t{length} + 1;
                break;
            case _method_t::remove:
            case _method_t::remove_record:
                if (registers[third] >= length)
                {
                    _trapped(machine, outcome, bytecode::trap_t::index_out_of_bounds, frame->function, at, false);
                    return true;
                }
                break;
            case _method_t::swap:
                if (registers[instruction.b] >= length || registers[third] >= length)
                {
                    _trapped(machine, outcome, bytecode::trap_t::index_out_of_bounds, frame->function, at, false);
                    return true;
                }
                break;
            case _method_t::reserve:
            {
                // In full, an unsigned count's bits a uint64's (its row's flag): below 0 `negative_count`.
                uint64_t count = registers[instruction.b];
                if (!bytecode::reserve_unsigned(instruction) && static_cast<int64_t>(count) < 0)
                {
                    _trapped(machine, outcome, bytecode::trap_t::negative_count, frame->function, at, false);
                    return true;
                }
                room = count > length ? count : length;
                break;
            }
            case _method_t::sort:
            case _method_t::sort_by:
            {
                // `sort_by`'s keys as many as its elements, which no compiled program misses (006/01 R13).
                if (method == _method_t::sort_by)
                {
                    uint64_t key_word = 0;
                    _array_t *keys = nullptr;
                    memcpy(&key_word, other.bytes, sizeof(key_word));
                    if (!_array_of(machine, key_word, &keys))
                    {
                        return true;
                    }
                    if (_length_of(keys) != length)
                    {
                        _trapped(machine, outcome, bytecode::trap_t::index_out_of_bounds, frame->function, at, false);
                        return true;
                    }
                }
                // Charged before it starts: length x ceil(log2(length)) steps, none under two, a fixed array's too.
                uint64_t levels = 0;
                while ((uint64_t{1} << levels) < length)
                {
                    levels++;
                }
                *machine->steps += length < 2 ? 0 : uint64_t{length} * levels;
                if (*machine->steps > machine->step_budget)
                {
                    _trapped(machine, outcome, bytecode::trap_t::budget_exhausted, frame->function, at, false);
                    return true;
                }
                if (length < 2)
                {
                    return true;
                }
                break;
            }
            case _method_t::clear:
            {
                if (array == nullptr)
                {
                    return true;
                }
                if (array->count != 1 || array->owner != 0)
                {
                    // Shared storage let go of; its own kept, with its capacity (09).
                    uint64_t zero = 0;
                    memcpy(array_place.bytes, &zero, sizeof(zero));
                    PYCO_SCRIPT_UNUSED(_release_array(machine, word));
                    return true;
                }
                // Its own storage's elements released, every walk paid first (AQ204); a scalar's walk none.
                if (record_element && !_pay_walks(machine, element_record, length))
                {
                    return false;
                }
                for (uint32_t index = 0; index < length && record_element; index++)
                {
                    if (!_count(machine, element_record, elements + uint64_t{index} * stride, _counting_t::release))
                    {
                        return true;
                    }
                }
                array->length = 0;
                return true;
            }
            default:
                break;
            }
            // AQ201: the elements an insert or a remove moves by one, a record removed moved out, a swap's two.
            uint64_t moved = 0;
            switch (method)
            {
            case _method_t::insert:
                moved = (uint64_t{length} - registers[third]) * stride;
                break;
            case _method_t::remove:
            case _method_t::remove_record:
                moved = (uint64_t{length} - registers[third] - 1) * stride + (method == _method_t::remove_record ? stride : 0);
                break;
            case _method_t::swap:
                moved = 2 * stride;
                break;
            default:
                break;
            }
            // AQ204: an inserted record's retain, a removed one's destination's release, paid before any of the row's
            // work, its storage made its own among it.
            uint64_t walks = method == _method_t::insert && record_element ? machine->counted_bytes.data[element_record] : method == _method_t::remove_record ? machine->counted_bytes.data[other.record] : 0;
            if (!_pay(machine, unpaid_class_t::copied, moved) || !_pay(machine, unpaid_class_t::counted, walks))
            {
                return false;
            }
            if (!fixed && room > 0)
            {
                bool limited = false;
                _array_t *own = _own_array(machine, array_place.bytes, element, room, &limited, method == _method_t::reserve);
                if (own == nullptr)
                {
                    if (limited)
                    {
                        _trapped(machine, outcome, bytecode::trap_t::out_of_memory, frame->function, at, false);
                    }
                    return limited || machine->broken != assumption_t::none;
                }
                array = own;
                elements = _elements_of(machine, own);
            }
            switch (method)
            {
            case _method_t::insert:
            {
                uint64_t index = registers[third];
                uint8_t *to = elements + index * stride;
                memmove(to + stride, to, static_cast<size_t>((length - index) * stride));
                if (record_element)
                {
                    if (!_count(machine, element_record, value_place.bytes, _counting_t::retain))
                    {
                        return true;
                    }
                    memcpy(to, value_place.bytes, static_cast<size_t>(stride));
                }
                else
                {
                    uint64_t value = registers[value_register];
                    memcpy(to, &value, static_cast<size_t>(stride));
                }
                array->length = length + 1;
                return true;
            }
            case _method_t::remove:
            case _method_t::remove_record:
            {
                uint64_t index = registers[third];
                uint8_t *from = elements + index * stride;
                if (method == _method_t::remove)
                {
                    PYCO_SCRIPT_UNUSED(_write(machine, registers, shadows, instruction, _field_bits(from, element)));
                }
                else
                {
                    // Moved out, its counts with it; the array held across the destination's release and let go once
                    // the rest is closed up (R29's order: `tree = tree.children.remove(0)`).
                    uint64_t held = 0;
                    memcpy(&held, array_place.bytes, sizeof(held));
                    _hold_array(machine, array_place.bytes);
                    bool released = _count(machine, element_record, other.bytes, _counting_t::release);
                    if (released)
                    {
                        memcpy(other.bytes, from, static_cast<size_t>(stride));
                        *other.written = 1;
                        memmove(from, from + stride, static_cast<size_t>((length - index - 1) * stride));
                        array->length = length - 1;
                    }
                    PYCO_SCRIPT_UNUSED(_let_go_array(machine, held));
                    return true;
                }
                memmove(from, from + stride, static_cast<size_t>((length - index - 1) * stride));
                array->length = length - 1;
                return true;
            }
            case _method_t::swap:
            {
                uint8_t *one = elements + registers[instruction.b] * stride;
                uint8_t *two = elements + registers[third] * stride;
                for (uint64_t place = 0; place < stride; place++)
                {
                    uint8_t kept = one[place];
                    one[place] = two[place];
                    two[place] = kept;
                }
                return true;
            }
            case _method_t::sort:
                return _sort_elements(machine, elements, length, stride, element);
            case _method_t::sort_by:
            {
                // Its keys found again, the arrays' table maybe moved by the array's own copy.
                uint64_t key_word = 0;
                _array_t *keys = nullptr;
                memcpy(&key_word, other.bytes, sizeof(key_word));
                if (!_array_of(machine, key_word, &keys))
                {
                    return true;
                }
                uint32_t key = bytecode::record(machine->program, other.record).fields.data[0];
                return _sort_elements_by(machine, elements, length, stride, _elements_of(machine, keys), _stride_of(machine, key), key);
            }
            default: // reserve: its room made above
                return true;
            }
        }

        // Whether a vector row's vectors are of `int` (plans/005-data 08 R23), each trapping per component.
        static bool _vector_row_is_integer(opcode_t opcode)
        {
            switch (opcode)
            {
            case opcode_t::ivector_add:
            case opcode_t::ivector_subtract:
            case opcode_t::ivector_multiply:
            case opcode_t::ivector_divide:
            case opcode_t::ivector_remainder:
            case opcode_t::ivector_scale:
            case opcode_t::ivector_divide_scalar:
            case opcode_t::ivector_scalar_divide:
            case opcode_t::ivector_remainder_scalar:
            case opcode_t::ivector_scalar_remainder:
            case opcode_t::ivector_negate:
            case opcode_t::ivector_absolute:
            case opcode_t::ivector_minimum:
            case opcode_t::ivector_maximum:
            case opcode_t::ivector_clamp:
                return true;
            default:
                return false;
            }
        }

        // The routine's operation (core/vectors.h) a vector row computes (plans/005-data 08 R10).
        static core::vector_operation_t _vector_operation_of(opcode_t opcode)
        {
            switch (opcode)
            {
            case opcode_t::vector_subtract:
            case opcode_t::ivector_subtract:
                return core::vector_operation_t::subtract;
            case opcode_t::vector_multiply:
            case opcode_t::ivector_multiply:
                return core::vector_operation_t::multiply;
            case opcode_t::vector_divide:
            case opcode_t::ivector_divide:
                return core::vector_operation_t::divide;
            case opcode_t::ivector_remainder:
                return core::vector_operation_t::remainder;
            case opcode_t::vector_scale:
            case opcode_t::ivector_scale:
                return core::vector_operation_t::scale;
            case opcode_t::vector_divide_scalar:
            case opcode_t::ivector_divide_scalar:
                return core::vector_operation_t::divide_scalar;
            case opcode_t::vector_scalar_divide:
            case opcode_t::ivector_scalar_divide:
                return core::vector_operation_t::scalar_divide;
            case opcode_t::ivector_remainder_scalar:
                return core::vector_operation_t::remainder_scalar;
            case opcode_t::ivector_scalar_remainder:
                return core::vector_operation_t::scalar_remainder;
            case opcode_t::vector_negate:
            case opcode_t::ivector_negate:
                return core::vector_operation_t::negate;
            case opcode_t::vector_absolute:
            case opcode_t::ivector_absolute:
                return core::vector_operation_t::absolute;
            case opcode_t::vector_minimum:
            case opcode_t::ivector_minimum:
                return core::vector_operation_t::minimum;
            case opcode_t::vector_maximum:
            case opcode_t::ivector_maximum:
                return core::vector_operation_t::maximum;
            case opcode_t::vector_clamp:
            case opcode_t::ivector_clamp:
                return core::vector_operation_t::clamp;
            default:
                return core::vector_operation_t::add;
            }
        }

        // A vector's row (plans/005-data 08 R19, R23): each address resolved, the destination's a mutable reference and
        // every source's a written slot, n the second word's, 2 to 4; the routine on the components' canonical bits
        // (core::evaluate_vector, R10), so this oracle holds no formula of its own; an int vector's first trap in
        // order, nothing written then (Q4). A swizzle moves its lanes by the routine's own swizzles. Each rule the
        // verifier holds is assumed (`memory`, `types`), so a row that breaks one is the verifier's gap.
        // 21's matrices' and quaternions' functions (plans/005-data 09-4, R26), by core/math.h's matrix_math on the
        // places' own bytes, so this oracle holds no formula of its own: the function one the routine has, a
        // determinant's exactly in `matrix_determinant`, n its own; each place resolved, `matrix_math`'s destination a
        // mutable reference and every source written; the angle's or t's register a float32 value. A determinant's
        // float32 written to `a`.
        static bool _matrix_row(_machine_t *machine, uint64_t *registers, uint8_t *shadows, const instruction_t &instruction)
        {
            uint32_t function = bytecode::vector_function_of(instruction);
            bool determinant = instruction.opcode == opcode_t::matrix_determinant;
            core::matrix_function_t math = static_cast<core::matrix_function_t>(function < core::MATRIX_FUNCTION_COUNT ? function : 0);
            bool second = core::matrix_second_count(math) != 0;
            bool scalar = core::matrix_takes_scalar(math);
            uint32_t wanted = determinant ? core::matrix_first_count(math) : core::matrix_result_count(math);
            bool encoded = function < core::MATRIX_FUNCTION_COUNT && determinant == (core::matrix_result_count(math) == 1) && bytecode::vector_count_of(instruction) == wanted &&
                           (second || instruction.c == 0) && (scalar || bytecode::vector_d_of(instruction) == 0);
            if (!_assumed(machine, assumption_t::operands, encoded))
            {
                return true;
            }
            uint8_t addresses[3] = {};
            uint32_t address_count = 0;
            if (!determinant)
            {
                addresses[address_count++] = instruction.a;
            }
            addresses[address_count++] = instruction.b;
            if (second)
            {
                addresses[address_count++] = instruction.c;
            }
            _referred_t referred[3] = {};
            for (uint32_t which = 0; which < address_count; which++)
            {
                bool destination = !determinant && which == 0;
                uint8_t shadow = shadows[addresses[which]];
                bool held = (destination ? shadow == _MUTABLE : _is_reference(shadow)) && _resolve(machine, registers[addresses[which]], &referred[which]) && !referred[which].scalar_element &&
                            (destination || *referred[which].written != 0);
                if (!_assumed(machine, assumption_t::memory, held))
                {
                    return true;
                }
                _begin_with(machine, bytecode::NO_RECORD, &referred[which]);
            }
            uint8_t d = bytecode::vector_d_of(instruction);
            if (scalar && !_assumed(machine, assumption_t::types, _is_set(shadows[d]) && bytecode::set_within(_set_of(shadows[d]), bytecode::type_t::float32)))
            {
                return true;
            }
            float32_t t = scalar ? core::float32_of(static_cast<uint32_t>(registers[d])) : 0.0f;
            uint32_t first = determinant ? 0 : 1;
            if (determinant)
            {
                float32_t made = 0.0f;
                core::matrix_math(math, referred[0].bytes, nullptr, 0.0f, &made);
                PYCO_SCRIPT_UNUSED(_write(machine, registers, shadows, instruction, core::bits_of(made)));
                return true;
            }
            core::matrix_math(math, referred[first].bytes, second ? referred[first + 1].bytes : nullptr, t, referred[0].bytes);
            if (!referred[0].field)
            {
                *referred[0].written = 1;
            }
            return true;
        }

        static bool _vector_row(_machine_t *machine, outcome_t *outcome, const _frame_t *frame, uint64_t *registers, uint8_t *shadows, const instruction_t &instruction, uint32_t at)
        {
            opcode_t opcode = instruction.opcode;
            if (opcode == opcode_t::matrix_math || opcode == opcode_t::matrix_determinant)
            {
                return _matrix_row(machine, registers, shadows, instruction);
            }
            // `vector_equal`'s bool, and 21's `vector_dot`, `vector_length` and `vector_distance`'s float32 (09 R6),
            // written to `a`; every other's `a` is its destination.
            bool equal = bytecode::vector_writes_a(opcode);
            bool swizzle = opcode == opcode_t::swizzle_read || opcode == opcode_t::swizzle_write;
            bool clamp = opcode == opcode_t::vector_clamp || opcode == opcode_t::ivector_clamp;
            bool math = opcode == opcode_t::vector_math || opcode == opcode_t::vector_normalize || opcode == opcode_t::vector_cross || opcode == opcode_t::vector_dot ||
                        opcode == opcode_t::vector_length || opcode == opcode_t::vector_distance;
            uint32_t sources = bytecode::vector_sources_of(instruction);
            bytecode::vector_c_t c_kind = bytecode::vector_c_of(opcode);
            uint32_t count = bytecode::vector_count_of(instruction);
            bool product = opcode == opcode_t::quaternion_multiply || opcode == opcode_t::quaternion_rotate || opcode == opcode_t::matrix_vector || opcode == opcode_t::matrix_multiply ||
                           opcode == opcode_t::matrix_resize;
            // n 2 to 4, or 9 and 16 for a matrix's component-wise rows; a product's 4 or a matrix's 3 or 4 (08-2).
            if (!_assumed(machine, assumption_t::operands, swizzle || (count >= 2 && count <= 4) || (!product && (count == 9 || count == 16))))
            {
                return true;
            }
            // The addresses: `a` (but `vector_equal`'s, a bool written), `b`, `c` when it is one, clamp's `d`.
            uint8_t addresses[4] = {};
            uint32_t address_count = 0;
            if (!equal)
            {
                addresses[address_count++] = instruction.a;
            }
            addresses[address_count++] = instruction.b;
            if (opcode == opcode_t::vector_math ? sources >= 2 : c_kind == bytecode::vector_c_t::address)
            {
                addresses[address_count++] = instruction.c;
            }
            if (clamp || (opcode == opcode_t::vector_math && sources == 3))
            {
                addresses[address_count++] = bytecode::vector_d_of(instruction);
            }
            _referred_t referred[4] = {};
            for (uint32_t which = 0; which < address_count; which++)
            {
                bool destination = !equal && which == 0;
                uint8_t shadow = shadows[addresses[which]];
                bool held = (destination ? shadow == _MUTABLE : _is_reference(shadow)) && _resolve(machine, registers[addresses[which]], &referred[which]) && !referred[which].scalar_element &&
                            (destination && opcode != opcode_t::swizzle_write ? true : *referred[which].written != 0);
                if (!_assumed(machine, assumption_t::memory, held))
                {
                    return true;
                }
                _begin_with(machine, bytecode::NO_RECORD, &referred[which]);
            }
            if (swizzle)
            {
                uint32_t lanes = bytecode::swizzle_lanes_of(instruction);
                uint32_t lanes_count = bytecode::swizzle_count_of(instruction);
                if (opcode == opcode_t::swizzle_read)
                {
                    core::vector_swizzle_read(referred[1].bytes, lanes, lanes_count, referred[0].bytes);
                }
                else
                {
                    core::vector_swizzle_write(referred[0].bytes, lanes, lanes_count, referred[1].bytes);
                }
                if (!referred[0].field)
                {
                    *referred[0].written = 1;
                }
                return true;
            }
            if (math)
            {
                // 21's `math` (09 R6, R17), by core/math.h's routines on the places' own bytes, their components
                // floats.
                const uint8_t *first = referred[equal ? 0 : 1].bytes;
                const uint8_t *second = address_count > (equal ? 1u : 2u) ? referred[equal ? 1 : 2].bytes : nullptr;
                const uint8_t *third = address_count > 3 ? referred[3].bytes : nullptr;
                if (equal)
                {
                    float32_t made = opcode == opcode_t::vector_dot      ? core::vector_dot(count, first, second)
                                     : opcode == opcode_t::vector_length ? core::vector_length(count, first)
                                                                         : core::vector_distance(count, first, second);
                    PYCO_SCRIPT_UNUSED(_write(machine, registers, shadows, instruction, core::bits_of(made)));
                    return true;
                }
                if (opcode == opcode_t::vector_normalize)
                {
                    core::vector_normalize(count, first, referred[0].bytes);
                }
                else if (opcode == opcode_t::vector_cross)
                {
                    core::vector_cross(first, second, referred[0].bytes);
                }
                else
                {
                    core::math_vector(static_cast<core::math_function_t>(bytecode::vector_function_of(instruction)), count, first, second, third, referred[0].bytes);
                }
                if (!referred[0].field)
                {
                    *referred[0].written = 1;
                }
                return true;
            }
            if (product)
            {
                // 15's products and the resize (08-2), by the routine's one formula on canonical bits.
                bool four = count == 4;
                core::product_t computed = opcode == opcode_t::quaternion_multiply ? core::product_t::quaternion_multiply
                                           : opcode == opcode_t::quaternion_rotate ? core::product_t::quaternion_rotate
                                           : opcode == opcode_t::matrix_vector     ? (four ? core::product_t::matrix4_vector : core::product_t::matrix3_vector)
                                           : opcode == opcode_t::matrix_multiply   ? (four ? core::product_t::matrix4_multiply : core::product_t::matrix3_multiply)
                                                                                   : (four ? core::product_t::matrix4_from_matrix3 : core::product_t::matrix3_from_matrix4);
                uint64_t operands[2][core::VECTOR_COMPONENTS_MAXIMUM] = {};
                const uint32_t counts[2] = {core::product_left_count(computed), core::product_right_count(computed)};
                for (uint32_t which = 0; which < 2 && which + 1 < address_count; which++)
                {
                    for (uint32_t index = 0; index < counts[which]; index++)
                    {
                        uint32_t bits = 0;
                        memcpy(&bits, referred[which + 1].bytes + 4 * index, 4);
                        operands[which][index] = bits;
                    }
                }
                uint64_t result[core::VECTOR_COMPONENTS_MAXIMUM] = {};
                core::evaluate_product(computed, operands[0], operands[1], result);
                for (uint32_t index = 0; index < core::product_result_count(computed); index++)
                {
                    uint32_t bits = static_cast<uint32_t>(result[index]);
                    memcpy(referred[0].bytes + 4 * index, &bits, 4);
                }
                if (!referred[0].field)
                {
                    *referred[0].written = 1;
                }
                return true;
            }
            bool integer = _vector_row_is_integer(opcode);
            core::scalar_kind_t kind = integer ? core::scalar_kind_t::int32 : core::scalar_kind_t::float32;
            // Each vector's components as canonical bits: a 4-byte component read, an int's sign-extended; a `quat`'s
            // and a matrix's 4, 9 or 16 (08-2).
            uint64_t components[4][core::VECTOR_COMPONENTS_MAXIMUM] = {};
            for (uint32_t which = equal ? 0 : 1; which < address_count; which++)
            {
                bool from_int = integer || opcode == opcode_t::ivector_to_vector;
                for (uint32_t index = 0; index < count; index++)
                {
                    uint32_t bits = 0;
                    memcpy(&bits, referred[which].bytes + 4 * index, 4);
                    components[which][index] = from_int ? static_cast<uint64_t>(static_cast<int64_t>(static_cast<int32_t>(bits))) : bits;
                }
            }
            uint64_t made[core::VECTOR_COMPONENTS_MAXIMUM] = {};
            core::scalar_trap_t trap = core::scalar_trap_t::none;
            if (equal)
            {
                PYCO_SCRIPT_UNUSED(core::evaluate_vector(core::vector_operation_t::equal, kind, components[0], components[1], nullptr, count, made));
                PYCO_SCRIPT_UNUSED(_write(machine, registers, shadows, instruction, made[0]));
                return true;
            }
            if (opcode == opcode_t::vector_to_ivector || opcode == opcode_t::ivector_to_vector)
            {
                bool to_int = opcode == opcode_t::vector_to_ivector;
                trap = core::evaluate_vector_convert(to_int ? core::scalar_kind_t::int32 : core::scalar_kind_t::float32, to_int ? core::scalar_kind_t::float32 : core::scalar_kind_t::int32, components[1], count, made);
                kind = to_int ? core::scalar_kind_t::int32 : core::scalar_kind_t::float32;
            }
            else if (c_kind == bytecode::vector_c_t::scalar)
            {
                uint8_t shadow = shadows[instruction.c];
                if (!_assumed(machine, assumption_t::types, _is_set(shadow) && bytecode::set_within(_set_of(shadow), integer ? bytecode::type_t::int32 : bytecode::type_t::float32)))
                {
                    return true;
                }
                uint64_t scalar = registers[instruction.c];
                trap = core::evaluate_vector(_vector_operation_of(opcode), kind, components[1], &scalar, nullptr, count, made);
            }
            else
            {
                trap = core::evaluate_vector(_vector_operation_of(opcode), kind, components[1], components[2], clamp ? components[3] : nullptr, count, made);
            }
            if (trap != core::scalar_trap_t::none)
            {
                _trapped(machine, outcome, bytecode::trap_of(trap), frame->function, at, false);
                return true;
            }
            for (uint32_t index = 0; index < count; index++)
            {
                uint32_t bits = static_cast<uint32_t>(made[index]);
                memcpy(referred[0].bytes + 4 * index, &bits, 4);
            }
            if (!referred[0].field)
            {
                *referred[0].written = 1;
            }
            return true;
        }

        // A span's row (R23, R27, R28): a make or a slice into one of the frame's span slots, whole, through a mutable
        // reference, its entry interned and its slot's first word that entry's; a slice reading this frame's span
        // consumes it; a length; an element by reference, an element of its source as a binding's. Each reads a span
        // made, never this frame's own span slot but a slice's source (R27), and a writable span for a writable row.
        static bool _span_row(_machine_t *machine, outcome_t *outcome, const _frame_t *frame, uint64_t *registers, uint8_t *shadows, const instruction_t &instruction, uint32_t at)
        {
            const bytecode::program_t *program = machine->program;
            opcode_t opcode = instruction.opcode;
            bool make = opcode == opcode_t::span_make || opcode == opcode_t::span_make_mutable;
            bool slice = opcode == opcode_t::span_slice || opcode == opcode_t::span_slice_mutable;
            bool writable = opcode == opcode_t::span_make_mutable || opcode == opcode_t::span_slice_mutable || opcode == opcode_t::span_element_mutable;
            _referred_t source = {};
            bool own_slot = _frame_span_slot(machine, *frame, registers[instruction.b]);
            if (!_assumed(machine, assumption_t::memory, (writable ? shadows[instruction.b] == _MUTABLE : _is_reference(shadows[instruction.b])) && _resolve(machine, registers[instruction.b], &source) && *source.written != 0 &&
                                                            !source.scalar_element && (!own_slot || slice)))
            {
                return true;
            }
            bytecode::record_t from = bytecode::record(program, source.record);
            if (make || slice)
            {
                _referred_t target = {};
                if (!_assumed(machine, assumption_t::memory, shadows[instruction.a] == _MUTABLE && _frame_span_slot(machine, *frame, registers[instruction.a]) && _resolve(machine, registers[instruction.a], &target)))
                {
                    return true;
                }
                uint32_t element = bytecode::record(program, target.record).fields.data[0];
                uint32_t named = bytecode::record_of(instruction);
                bool fits = make ? named < machine->layouts.count && source.record == named && from.fields.count > 0 && from.fields.data[0] == element &&
                                       (from.kind == bytecode::record_kind_t::array || from.kind == bytecode::record_kind_t::fixed || from.kind == bytecode::record_kind_t::span)
                                 : source.record == target.record && _slice_bound_held(shadows[bytecode::slice_first(instruction)]) && _slice_bound_held(shadows[bytecode::slice_last(instruction)]);
                if (!_assumed(machine, assumption_t::memory, fits))
                {
                    return true;
                }
                _span_t made = {.base = registers[instruction.b], .first = 0, .length = 0, .element = element, .fixed = false, .word = 0, .storage = nullptr, .writable = writable};
                if (from.kind == bytecode::record_kind_t::span)
                {
                    uint32_t entry = 0;
                    if (!_assumed(machine, assumption_t::memory, _span_entry(machine, source, &entry) && (!writable || machine->spans.data[entry].writable)))
                    {
                        return true;
                    }
                    made = machine->spans.data[entry];
                    made.writable = writable;
                    if (slice)
                    {
                        uint32_t start = 0;
                        uint32_t end = 0;
                        if (!_slice_within(registers, instruction, made.length, &start, &end))
                        {
                            _trapped(machine, outcome, bytecode::trap_t::index_out_of_bounds, frame->function, at, false);
                            return true;
                        }
                        made.first += start;
                        made.length = end - start;
                        if (own_slot)
                        {
                            memset(source.bytes, 0, sizeof(uint64_t)); // consumed by the slice (R27)
                        }
                    }
                }
                else if (from.kind == bytecode::record_kind_t::fixed)
                {
                    made.fixed = true;
                    made.length = from.length;
                }
                else
                {
                    memcpy(&made.word, source.bytes, sizeof(made.word));
                    _array_t *array = nullptr;
                    if (!_assumed(machine, assumption_t::memory, _array_of(machine, made.word, &array)))
                    {
                        return true;
                    }
                    made.length = _length_of(array);
                    if (writable && made.length > 0)
                    {
                        // Made its own first (R5), as a writable element's binding makes it.
                        bool limited = false;
                        array = _own_array(machine, source.bytes, element, made.length, &limited);
                        if (array == nullptr)
                        {
                            if (limited)
                            {
                                _trapped(machine, outcome, bytecode::trap_t::out_of_memory, frame->function, at, false);
                                return true;
                            }
                            return machine->broken != assumption_t::none;
                        }
                        memcpy(&made.word, source.bytes, sizeof(made.word));
                    }
                    made.storage = made.length > 0 ? _elements_of(machine, array) : nullptr;
                }
                uint32_t index = 0;
                if (!_intern_span(machine, made, &index))
                {
                    return false;
                }
                uint64_t word = uint64_t{index} + 1;
                uint32_t size = static_cast<uint32_t>(_stride_of(machine, element));
                memcpy(target.bytes, &word, sizeof(word));
                memcpy(target.bytes + 8, &made.length, sizeof(made.length));
                memcpy(target.bytes + 12, &size, sizeof(size));
                *target.written = 1;
                return true;
            }
            uint32_t entry = 0;
            if (!_assumed(machine, assumption_t::memory, from.kind == bytecode::record_kind_t::span && _span_entry(machine, source, &entry) && (!writable || machine->spans.data[entry].writable)))
            {
                return true;
            }
            const _span_t span = machine->spans.data[entry];
            if (opcode == opcode_t::span_length)
            {
                registers[instruction.a] = span.length;
                shadows[instruction.a] = _shadow_of(bytecode::type_set(bytecode::type_t::int32));
                return true;
            }
            uint32_t named = bytecode::record_of(instruction);
            if (!_assumed(machine, assumption_t::memory, named < machine->layouts.count && source.record == named) ||
                !_assumed(machine, assumption_t::types, _is_set(shadows[instruction.c]) && bytecode::set_in_class(bytecode::type_class_t::integer, _set_of(shadows[instruction.c]))))
            {
                return true;
            }
            uint64_t position = registers[instruction.c];
            if (position >= span.length)
            {
                _trapped(machine, outcome, bytecode::trap_t::index_out_of_bounds, frame->function, at, false);
                return true;
            }
            bool scalar = span.element < bytecode::TYPE_COUNT;
            _element_t made = {.base = span.base, .index = span.first + position, .record = scalar ? named : span.element - bytecode::RECORD_BASE, .fixed = span.fixed, .word = span.word, .storage = span.storage, .writable = writable, .map = false,
                               .scalar_element = scalar, .scalar = scalar ? span.element : 0};
            uint64_t key = made.base * 0x9E3779B97F4A7C15ull ^ made.index;
            const uint32_t *existing = core::find(&machine->element_index, key);
            uint32_t made_at = UINT32_MAX;
            if (existing != nullptr)
            {
                const _element_t &earlier = machine->elements.data[*existing];
                bool alike = earlier.base == made.base && earlier.index == made.index && earlier.record == made.record && earlier.fixed == made.fixed && !earlier.map && !earlier.optional && earlier.word == made.word && earlier.storage == made.storage &&
                             earlier.writable == made.writable && earlier.scalar_element == made.scalar_element && earlier.scalar == made.scalar;
                made_at = alike ? *existing : UINT32_MAX;
            }
            if (made_at == UINT32_MAX)
            {
                made_at = machine->elements.count;
                if (!core::push(&machine->elements, made) || !core::insert(&machine->element_index, key, made_at))
                {
                    return false;
                }
            }
            // Its source holds the view now, as at each use (R27: the caller's pin).
            _referred_t held = {};
            if (!_assumed(machine, assumption_t::memory, _resolve(machine, uint64_t(_ELEMENT_SERIAL) << 32 | made_at, &held)))
            {
                return true;
            }
            registers[instruction.a] = uint64_t(_ELEMENT_SERIAL) << 32 | made_at;
            shadows[instruction.a] = writable ? _MUTABLE : _READ_ONLY;
            return true;
        }

        // A row over a whole array, fixed array or span (09, plans/008-speed 06 V7), the loop that 09 says it is. The
        // collection's record the one the row names, of elements the row takes, a scalar's type named for a sum and a
        // fill of scalars and 0 for the rest; its reference live, written, never this frame's own span slot, mutable
        // where it is filled, a span writable then; a sum's slot, a least's and a greatest's optional written whole
        // through a mutable reference, and a record filled with a slot of the element's record, written, or a scalar
        // within its type. An array is made its own before it is filled. False when the allocator refused.
        static bool _whole_row(_machine_t *machine, outcome_t *outcome, const _frame_t *frame, uint64_t *registers, uint8_t *shadows, const instruction_t &instruction, uint32_t at)
        {
            const bytecode::program_t *program = machine->program;
            const opcode_t opcode = instruction.opcode;
            const bool fills = opcode == opcode_t::whole_fill || opcode == opcode_t::whole_fill_record;
            const bool sums = opcode == opcode_t::whole_sum || opcode == opcode_t::whole_sum_record;
            const uint32_t named = bytecode::record_of(instruction);
            if (!_assumed(machine, assumption_t::operands, named < machine->layouts.count))
            {
                return true;
            }
            const bytecode::record_t row = bytecode::record(program, named);
            const bool dynamic = row.kind == bytecode::record_kind_t::array;
            const uint32_t element = row.fields.count > 0 ? row.fields.data[0] : UINT32_MAX;
            const bool scalar = element < bytecode::TYPE_COUNT;
            const uint32_t element_record = scalar ? 0 : element - bytecode::RECORD_BASE;
            const bytecode::record_kind_t kind = scalar || element_record >= machine->layouts.count ? bytecode::record_kind_t::structure : bytecode::record(program, element_record).kind;
            const bool vector = kind == bytecode::record_kind_t::vector;
            const bool number = scalar && element != static_cast<uint32_t>(bytecode::type_t::boolean);
            const bool typed = opcode == opcode_t::whole_sum || opcode == opcode_t::whole_fill;
            const bool taken = opcode == opcode_t::whole_sum ? number
                               : opcode == opcode_t::whole_sum_record ? vector || kind == bytecode::record_kind_t::quaternion || kind == bytecode::record_kind_t::matrix
                               : opcode == opcode_t::whole_fill       ? scalar
                               : opcode == opcode_t::whole_fill_record ? !scalar
                                                                       : number || vector;
            if (!_assumed(machine, assumption_t::memory, dynamic || row.kind == bytecode::record_kind_t::fixed || row.kind == bytecode::record_kind_t::span) ||
                !_assumed(machine, assumption_t::operands, taken && bytecode::element_type_of(instruction) == (typed ? element : 0u)))
            {
                return true;
            }
            const uint8_t held = fills ? instruction.a : instruction.b;
            _referred_t collection = {};
            if (!_assumed(machine, assumption_t::memory,
                          (fills ? shadows[held] == _MUTABLE : _is_reference(shadows[held])) && _resolve(machine, registers[held], &collection) && collection.record == named && !collection.scalar_element &&
                              *collection.written != 0 && !_frame_span_slot(machine, *frame, registers[held])))
            {
                return true;
            }
            // The other place: the slot written whole, or the record filled with.
            _referred_t other = {};
            if (opcode != opcode_t::whole_sum && opcode != opcode_t::whole_fill)
            {
                const uint8_t reached = fills ? instruction.b : instruction.a;
                bool fits = (fills ? _is_reference(shadows[reached]) : shadows[reached] == _MUTABLE) && _resolve(machine, registers[reached], &other);
                fits = fits && (*other.written != 0 || (!fills && !other.field)) && (sums || fills ? other.record == element_record : _optional_of(machine, other.record, element));
                if (!_assumed(machine, assumption_t::memory, fits))
                {
                    return true;
                }
            }
            if (opcode == opcode_t::whole_fill &&
                !_assumed(machine, assumption_t::types, _is_set(shadows[instruction.b]) && bytecode::set_within(_set_of(shadows[instruction.b]), static_cast<bytecode::type_t>(element))))
            {
                return true;
            }
            // Its elements, where the collection holds them.
            uint64_t length = 0;
            uint8_t *elements = nullptr;
            if (row.kind == bytecode::record_kind_t::fixed)
            {
                length = row.length;
                elements = collection.bytes;
            }
            else if (row.kind == bytecode::record_kind_t::span)
            {
                uint32_t entry = 0;
                const uint8_t *first = nullptr;
                if (!_assumed(machine, assumption_t::memory, _span_entry(machine, collection, &entry) && (!fills || machine->spans.data[entry].writable) && _span_bytes(machine, machine->spans.data[entry], &first)))
                {
                    return true;
                }
                length = machine->spans.data[entry].length;
                elements = const_cast<uint8_t *>(first);
            }
            else
            {
                uint64_t word = 0;
                memcpy(&word, collection.bytes, sizeof(word));
                _array_t *array = nullptr;
                if (!_array_of(machine, word, &array))
                {
                    return true;
                }
                length = _length_of(array);
                if (fills && length > 0)
                {
                    bool limited = false;
                    array = _own_array(machine, collection.bytes, element, length, &limited);
                    if (array == nullptr)
                    {
                        if (limited)
                        {
                            _trapped(machine, outcome, bytecode::trap_t::out_of_memory, frame->function, at, false);
                            return true;
                        }
                        return machine->broken != assumption_t::none;
                    }
                }
                elements = _elements_of(machine, array);
            }
            const uint64_t stride = _stride_of(machine, element);
            if (!_pay(machine, fills ? unpaid_class_t::copied : unpaid_class_t::walked, length * stride) || (fills && !scalar && !_pay_walks(machine, element_record, 2 * length)))
            {
                return false; // AQ201: every element; AQ204: each one's retain and release
            }
            if (fills)
            {
                const uint64_t bits = scalar ? registers[instruction.b] : 0;
                const uint8_t *from = scalar ? reinterpret_cast<const uint8_t *>(&bits) : other.bytes;
                for (uint64_t index = 0; index < length; index++)
                {
                    uint8_t *to = elements + index * stride;
                    if (!scalar && (!_count(machine, element_record, const_cast<uint8_t *>(from), _counting_t::retain) || !_count(machine, element_record, to, _counting_t::release)))
                    {
                        return true;
                    }
                    memcpy(to, from, static_cast<size_t>(stride));
                }
                return true;
            }
            // Each component by itself, a number the one it is.
            const uint32_t component = scalar ? element : vector ? bytecode::record(program, element_record).fields.data[0] : static_cast<uint32_t>(bytecode::type_t::float32);
            const uint64_t size = bytecode::scalar_layout(static_cast<bytecode::type_t>(component)).size;
            const core::scalar_kind_t scalar_kind = bytecode::scalar_kind(static_cast<bytecode::type_t>(component));
            const core::operation_t operation = sums ? core::operation_t::add : opcode == opcode_t::whole_least ? core::operation_t::minimum : core::operation_t::maximum;
            uint64_t made[core::VECTOR_COMPONENTS_MAXIMUM] = {};
            for (uint64_t index = 0; index < length; index++)
            {
                for (uint64_t which = 0; which < stride / size; which++)
                {
                    const uint64_t bits[2] = {made[which], _field_bits(elements + index * stride + which * size, component)};
                    if (!sums && index == 0)
                    {
                        made[which] = bits[1];
                    }
                    else if (core::evaluate(operation, scalar_kind, scalar_kind, {.data = bits, .count = 2}, &made[which]) != core::scalar_trap_t::none)
                    {
                        _trapped(machine, outcome, bytecode::trap_t::integer_overflow, frame->function, at, false);
                        return true;
                    }
                }
            }
            if (opcode == opcode_t::whole_sum)
            {
                PYCO_SCRIPT_UNUSED(_write(machine, registers, shadows, instruction, made[0]));
                return true;
            }
            memset(other.bytes, 0, static_cast<size_t>(_record_size(machine, other.record)));
            for (uint64_t which = 0; which < stride / size && (sums || length > 0); which++)
            {
                memcpy(other.bytes + which * size, &made[which], static_cast<size_t>(size));
            }
            if (!sums && length > 0)
            {
                other.bytes[_presence_of(machine, other.record)] = 1;
            }
            *other.written = 1;
            return true;
        }

        static bool _string_row(_machine_t *machine, outcome_t *outcome, const _frame_t *frame, uint64_t *registers, uint8_t *shadows, const instruction_t &instruction, uint32_t at)
        {
            format_t format = bytecode::opcode_info(instruction.opcode).format;
            bool writes = format == format_t::string_pair || format == format_t::string_join || format == format_t::string_slice;
            bool whole = format == format_t::string_join || format == format_t::string_slice;
            uint8_t references[3] = {};
            uint32_t reference_count = 0;
            uint8_t values[2] = {};
            uint32_t value_count = 0;
            switch (format)
            {
            case format_t::string_pair:
            case format_t::string_slice:
                references[reference_count++] = instruction.a;
                references[reference_count++] = instruction.b;
                break;
            case format_t::string_join:
                references[reference_count++] = instruction.a;
                references[reference_count++] = instruction.b;
                references[reference_count++] = instruction.c;
                break;
            case format_t::string_compare:
                references[reference_count++] = instruction.b;
                references[reference_count++] = instruction.c;
                break;
            default:
                references[reference_count++] = instruction.b;
                break;
            }
            if (format == format_t::string_at)
            {
                values[value_count++] = instruction.c;
            }
            if (format == format_t::string_slice)
            {
                values[value_count++] = bytecode::slice_first(instruction);
                values[value_count++] = bytecode::slice_last(instruction);
            }
            _referred_t referred[3] = {};
            uint64_t words[3] = {};
            for (uint32_t index = 0; index < reference_count; index++)
            {
                uint8_t shadow = shadows[references[index]];
                bool target = index == 0 && writes;
                bool live = (target ? shadow == _MUTABLE : _is_reference(shadow)) && _resolve(machine, registers[references[index]], &referred[index]);
                bool written = live && (*referred[index].written != 0 || (target && whole && !referred[index].field));
                if (!_assumed(machine, assumption_t::memory, live && bytecode::record(machine->program, referred[index].record).kind == bytecode::record_kind_t::string && written))
                {
                    return true;
                }
                memcpy(&words[index], referred[index].bytes, sizeof(uint64_t));
            }
            for (uint32_t index = 0; index < value_count; index++)
            {
                // `byte(i)`'s offset an int32; a slice's offsets of one integer type, any (plans/005-data 06 R24).
                bool typed = format == format_t::string_slice ? _slice_bound_held(shadows[values[index]]) : _is_set(shadows[values[index]]) && bytecode::set_within(_set_of(shadows[values[index]]), bytecode::type_t::int32);
                if (!_assumed(machine, assumption_t::types, typed))
                {
                    return true;
                }
            }
            _text_t *texts[3] = {};
            for (uint32_t index = 0; index < reference_count; index++)
            {
                if (!_text_of(machine, words[index], &texts[index]))
                {
                    return true;
                }
            }
            switch (instruction.opcode)
            {
            case opcode_t::string_append:
            case opcode_t::string_join:
            {
                // An append's left is its own string; a join's, its b. Past R1's bound, `out_of_memory`.
                bool appending = instruction.opcode == opcode_t::string_append;
                uint64_t left = appending ? words[0] : words[1];
                uint64_t right = appending ? words[1] : words[2];
                _text_t *right_text = appending ? texts[1] : texts[2];
                uint64_t length = uint64_t{_length_of(appending ? texts[0] : texts[1])} + _length_of(right_text);
                if (length > bytecode::STRING_BYTES_MAXIMUM)
                {
                    _trapped(machine, outcome, bytecode::trap_t::out_of_memory, frame->function, at, false);
                    return true;
                }
                if (appending && _length_of(right_text) == 0)
                {
                    return true; // "" appended: nothing made, nothing changed
                }
                if (appending && left != 0 && machine->texts.data[left - 1].count == 1)
                {
                    // Its only count: grown in place, doubling (R5), the piece read after, since it may be itself.
                    core::array_t<uint8_t> *bytes = &machine->texts.data[left - 1].bytes;
                    uint32_t before = bytes->count;
                    uint32_t piece = right == 0 ? 0 : machine->texts.data[right - 1].bytes.count;
                    if (!core::reserve_grown(bytes, length) || !core::resize(bytes, static_cast<uint32_t>(length)))
                    {
                        return false;
                    }
                    if (piece > 0)
                    {
                        memcpy(bytes->data + before, machine->texts.data[right - 1].bytes.data, piece);
                    }
                    *referred[0].written = 1;
                    return true;
                }
                uint64_t made = length == 0 ? 0 : _new_text(machine, static_cast<uint32_t>(length));
                if (length > 0 && made == 0)
                {
                    return false;
                }
                uint32_t first_length = left == 0 ? 0 : machine->texts.data[left - 1].bytes.count;
                if (made != 0 && first_length > 0)
                {
                    memcpy(machine->texts.data[made - 1].bytes.data, machine->texts.data[left - 1].bytes.data, first_length);
                }
                if (made != 0 && right != 0 && machine->texts.data[right - 1].bytes.count > 0)
                {
                    memcpy(machine->texts.data[made - 1].bytes.data + first_length, machine->texts.data[right - 1].bytes.data, machine->texts.data[right - 1].bytes.count);
                }
                _store_text(machine, referred[0].bytes, made);
                *referred[0].written = 1;
                return true;
            }
            case opcode_t::string_compare:
            {
                uint32_t condition = static_cast<uint32_t>(bytecode::condition_of(instruction));
                if (!_assumed(machine, assumption_t::operands, condition < bytecode::STRING_CONDITION_COUNT))
                {
                    return true;
                }
                uint32_t lengths[2] = {_length_of(texts[0]), _length_of(texts[1])};
                uint32_t common = lengths[0] < lengths[1] ? lengths[0] : lengths[1];
                if (!_pay(machine, unpaid_class_t::copied, common))
                {
                    return false; // AQ201: the shorter string's bytes
                }
                int32_t order = common == 0 ? 0 : memcmp(_bytes_of(texts[0]), _bytes_of(texts[1]), common);
                order = order != 0 ? order : (lengths[0] < lengths[1] ? -1 : (lengths[0] > lengths[1] ? 1 : 0));
                bool holds = condition == 0 ? order < 0 : condition == 1 ? order <= 0 : condition == 2 ? order > 0 : order >= 0;
                PYCO_SCRIPT_UNUSED(_write(machine, registers, shadows, instruction, holds ? 1 : 0));
                return true;
            }
            case opcode_t::string_length:
                PYCO_SCRIPT_UNUSED(_write(machine, registers, shadows, instruction, _length_of(texts[0])));
                return true;
            case opcode_t::string_byte:
            case opcode_t::string_decode:
            case opcode_t::string_next:
            {
                int64_t offset = static_cast<int32_t>(registers[instruction.c]);
                if (offset < 0 || offset >= _length_of(texts[0]))
                {
                    _trapped(machine, outcome, bytecode::trap_t::index_out_of_bounds, frame->function, at, false);
                    return true;
                }
                const uint8_t *bytes = _bytes_of(texts[0]);
                if (instruction.opcode == opcode_t::string_byte)
                {
                    PYCO_SCRIPT_UNUSED(_write(machine, registers, shadows, instruction, bytes[offset]));
                    return true;
                }
                uint32_t code_point = 0;
                uint32_t taken = core::decode_utf8(reinterpret_cast<const char *>(bytes) + offset, _length_of(texts[0]) - static_cast<uint32_t>(offset), &code_point);
                if (taken == 0)
                {
                    _trapped(machine, outcome, bytecode::trap_t::string_boundary, frame->function, at, false);
                    return true;
                }
                PYCO_SCRIPT_UNUSED(_write(machine, registers, shadows, instruction, instruction.opcode == opcode_t::string_decode ? code_point : static_cast<uint64_t>(offset) + taken));
                return true;
            }
            case opcode_t::string_slice:
            {
                // In range when 0 <= first <= end <= length, the end one past `last` for `..=`, each a character's
                // boundary (R20).
                uint32_t first = 0;
                uint32_t end = 0;
                if (!_slice_within(registers, instruction, _length_of(texts[1]), &first, &end))
                {
                    _trapped(machine, outcome, bytecode::trap_t::index_out_of_bounds, frame->function, at, false);
                    return true;
                }
                if (_inside_character(texts[1], first) || _inside_character(texts[1], end))
                {
                    _trapped(machine, outcome, bytecode::trap_t::string_boundary, frame->function, at, false);
                    return true;
                }
                uint32_t taken = static_cast<uint32_t>(end - first);
                uint64_t made = taken == 0 ? 0 : _new_text(machine, taken);
                if (taken > 0 && made == 0)
                {
                    return false;
                }
                if (taken > 0)
                {
                    memcpy(machine->texts.data[made - 1].bytes.data, machine->texts.data[words[1] - 1].bytes.data + first, taken);
                }
                _store_text(machine, referred[0].bytes, made);
                *referred[0].written = 1;
                return true;
            }
            default:
                PYCO_SCRIPT_ASSERT(false, "a string's row");
                return true;
            }
        }

        // ---- text forms (plans/005-data 05 R25, R27) ----------------------------------------------------------------
        //
        // The evaluator's own writer of a value's text form: the form's names and the value's bytes as this machine
        // holds them, each form held to its record where it is met (the memory assumption), scalars by core's
        // formatter, as the library's writer and the IR interpreter's write them.

        struct _text_writer_t
        {
            _machine_t *machine;
            core::string_builder_t *out;
            uint64_t limit;
            bool too_long;
            bool broken;
        };

        static bool _text_fits(_text_writer_t *writer)
        {
            writer->too_long = writer->too_long || writer->out->bytes.count > writer->limit;
            return !writer->too_long;
        }

        static bool _text_write(_text_writer_t *writer, core::string_view_t text)
        {
            return core::append(writer->out, text) && _text_fits(writer);
        }

        // A form, a child or a name inside its section and the block (R1's 1, the memory assumption).
        static bool _text_form_at(_text_writer_t *writer, uint32_t index, bytecode::text_form_t *form)
        {
            _machine_t *machine = writer->machine;
            bool held = index < bytecode::text_form_count(machine->program) && _inside(machine, &bytecode::text_form(machine->program, index), sizeof(*form));
            writer->broken = writer->broken || !_assumed(machine, assumption_t::memory, held && static_cast<uint32_t>(bytecode::text_form(machine->program, index).kind) < bytecode::TEXT_KIND_COUNT);
            if (!writer->broken)
            {
                *form = bytecode::text_form(machine->program, index);
            }
            return !writer->broken;
        }

        static bool _text_child_at(_text_writer_t *writer, const bytecode::text_form_t &form, uint32_t index, bytecode::text_child_t *child)
        {
            _machine_t *machine = writer->machine;
            uint64_t at = uint64_t{form.first_child} + index;
            bool held = index < form.child_count && at < bytecode::text_child_count(machine->program) &&
                        _inside(machine, &bytecode::text_child(machine->program, static_cast<uint32_t>(at)), sizeof(*child));
            writer->broken = writer->broken || !_assumed(machine, assumption_t::memory, held);
            if (!writer->broken)
            {
                *child = bytecode::text_child(machine->program, static_cast<uint32_t>(at));
            }
            return !writer->broken;
        }

        static bool _text_write_name(_text_writer_t *writer, uint32_t first, uint32_t length)
        {
            _machine_t *machine = writer->machine;
            bool held = uint64_t{first} + length <= bytecode::text_names_size(machine->program) && (length == 0 || _inside(machine, bytecode::text_name(machine->program, first, length).data, length));
            writer->broken = writer->broken || !_assumed(machine, assumption_t::memory, held);
            return !writer->broken && _text_write(writer, bytecode::text_name(machine->program, first, length));
        }

        // What a form's value is in a field or a register: a scalar type, or RECORD_BASE plus a record, through its
        // distinct types, each base an earlier form.
        static bool _text_type(_text_writer_t *writer, uint32_t index, uint32_t *type)
        {
            bytecode::text_form_t form = {};
            while (_text_form_at(writer, index, &form) && form.kind == bytecode::text_kind_t::distinct)
            {
                writer->broken = writer->broken || !_assumed(writer->machine, assumption_t::memory, form.operand < index);
                index = form.operand;
                if (writer->broken)
                {
                    return false;
                }
            }
            if (writer->broken)
            {
                return false;
            }
            bool scalar = form.kind == bytecode::text_kind_t::scalar || form.kind == bytecode::text_kind_t::enumeration || form.kind == bytecode::text_kind_t::handle;
            *type = scalar ? form.operand : bytecode::RECORD_BASE + form.operand;
            return true;
        }

        static bool _text_scalar(_text_writer_t *writer, bytecode::type_t type, uint64_t bits, const core::format_specifier_t *specifier)
        {
            core::string_builder_t *out = writer->out;
            bool written = false;
            if (type == bytecode::type_t::boolean)
            {
                written = core::append(out, bits != 0 ? core::text("true") : core::text("false"));
            }
            else if (type == bytecode::type_t::float32)
            {
                written = core::append_float(out, core::float32_of(static_cast<uint32_t>(bits)), specifier ? core::float_format(*specifier) : core::float_format_t{});
            }
            else if (type == bytecode::type_t::float64)
            {
                written = core::append_float(out, core::float64_of(bits), specifier ? core::float_format(*specifier) : core::float_format_t{});
            }
            else if (bytecode::is_signed(type))
            {
                written = core::append_integer(out, static_cast<int64_t>(bits), specifier ? core::integer_format(*specifier) : core::integer_format_t{});
            }
            else
            {
                written = core::append_unsigned(out, bits, specifier ? core::integer_format(*specifier) : core::integer_format_t{});
            }
            return written && _text_fits(writer);
        }

        static bool _text_string(_text_writer_t *writer, uint64_t word, bool direct)
        {
            _text_t *text = nullptr;
            if (!_text_of(writer->machine, word, &text))
            {
                writer->broken = true;
                return false;
            }
            core::string_view_t bytes = {.data = reinterpret_cast<const char *>(_bytes_of(text)), .length = _length_of(text)};
            if (direct)
            {
                return _text_write(writer, bytes);
            }
            // Escaped a byte at a time, the limit held after each: the evaluator's own order, the same text.
            bool written = _text_write(writer, core::text("\""));
            for (uint32_t at = 0; at < bytes.length && written; at++)
            {
                written = core::append_escaped(writer->out, {.data = bytes.data + at, .length = 1}) && _text_fits(writer);
            }
            return written && _text_write(writer, core::text("\""));
        }

        static uint64_t _text_offset(const _machine_t *machine, uint32_t record, uint32_t field)
        {
            return machine->offsets.data[machine->field_first.data[record] + field];
        }

        // A container of a value's text form left open while its children are written (06 R46: a type that holds an
        // array of itself nests as deep as its data, so the writer keeps its open containers on a stack of its own
        // and never recurses): a fixed array's elements in place, an array's through its word, or a record's fields,
        // by name for a structure's and positionally for a payload's or a vector's. Once its children are written come
        // its closer and the `)`s of what wrapped it, its distinct types and an optional's `some(`.
        enum class _text_open_kind_t : uint8_t
        {
            fixed,
            array,
            fields,
            entries, // a map's (005/07): `count` twice its length, each key then `: ` and its value
        };

        struct _text_open_t
        {
            _text_open_kind_t kind;
            bool named;                 // a structure's fields, each written `.name = `
            uint32_t index;             // its form; a field's form is held below it
            bytecode::text_form_t form; // a record's, its children's forms
            bytecode::record_t record;  // a record's, its fields' types
            uint32_t record_index;      // a record's, its fields' offsets
            uint32_t element;           // an array's or a fixed array's element form, a map's key's
            uint32_t value;             // a map's value's form
            const uint8_t *at;          // a fixed array's or a record's bytes
            uint64_t word;              // an array's
            uint64_t stride;            // an array's or a fixed array's; a map's entries' first live position (AQ255)
            uint32_t next;              // the next child
            uint32_t count;             // its children
            uint32_t closings;          // the `)`s after its closer
        };

        static bool _text_close(_text_writer_t *writer, uint32_t closings)
        {
            bool written = true;
            for (uint32_t closing = 0; closing < closings && written; closing++)
            {
                written = _text_write(writer, core::text(")"));
            }
            return written;
        }

        // Begins a value of form `index`, `closings` the `)`s owed once it is written: its distinct types written as
        // their names and `(`, each base an earlier form, then a leaf written whole with its `)`s, or its container
        // written up to its first child and pushed onto `open`. `at` its bytes, or at the top `bits` its register's:
        // a scalar's, or a record's reference resolved to `at`. An optional's value is begun in the same loop.
        static bool _text_begin(_text_writer_t *writer, core::array_t<_text_open_t> *open, uint32_t index, const uint8_t *at, uint64_t bits, bool top, bool direct, const core::format_specifier_t *specifier, uint32_t closings)
        {
            _machine_t *machine = writer->machine;
            for (;;)
            {
                bytecode::text_form_t form = {};
                while (_text_form_at(writer, index, &form) && form.kind == bytecode::text_kind_t::distinct)
                {
                    writer->broken = writer->broken || !_assumed(machine, assumption_t::memory, form.operand < index);
                    if (writer->broken || !_text_write_name(writer, form.name_first, form.name_length) || !_text_write(writer, core::text("(")))
                    {
                        return false;
                    }
                    closings++;
                    direct = false;
                    specifier = nullptr;
                    index = form.operand;
                }
                if (writer->broken)
                {
                    return false;
                }
                switch (form.kind)
                {
                case bytecode::text_kind_t::scalar:
                case bytecode::text_kind_t::enumeration:
                {
                    bytecode::type_t type = static_cast<bytecode::type_t>(form.operand);
                    writer->broken = writer->broken || !_assumed(machine, assumption_t::memory, form.operand < bytecode::TYPE_COUNT);
                    if (writer->broken)
                    {
                        return false;
                    }
                    uint64_t value = top ? bits : _field_bits(at, form.operand);
                    if (form.kind == bytecode::text_kind_t::scalar)
                    {
                        return _text_scalar(writer, type, value, specifier) && _text_close(writer, closings);
                    }
                    for (uint32_t case_index = 0; case_index < form.child_count; case_index++)
                    {
                        bytecode::text_child_t child = {};
                        if (!_text_child_at(writer, form, case_index, &child))
                        {
                            return false;
                        }
                        if ((uint64_t{child.value_high} << 32 | child.value_low) == value)
                        {
                            return _text_write_name(writer, form.name_first, form.name_length) && _text_write(writer, core::text(".")) && _text_write_name(writer, child.name_first, child.name_length) && _text_close(writer, closings);
                        }
                    }
                    return _text_scalar(writer, type, value, nullptr) && _text_close(writer, closings);
                }
                case bytecode::text_kind_t::handle:
                {
                    // Its name, then its 64 bits, four at a time from the highest, never by a specifier's.
                    bool plain = specifier == nullptr || (specifier->letter == core::specifier_letter_t::none && !specifier->zero_pad && !specifier->has_width && !specifier->has_precision);
                    writer->broken = writer->broken || !_assumed(machine, assumption_t::memory, plain && form.operand == static_cast<uint32_t>(bytecode::type_t::uint64));
                    if (writer->broken)
                    {
                        return false;
                    }
                    uint64_t value = top ? bits : _field_bits(at, form.operand);
                    bool written = _text_write_name(writer, form.name_first, form.name_length) && _text_write(writer, core::text("(0x"));
                    for (uint32_t taken = 0; taken < 64 && written; taken += 4)
                    {
                        const char digit = "0123456789abcdef"[value << taken >> 60];
                        written = _text_write(writer, {.data = &digit, .length = 1});
                    }
                    return written && _text_write(writer, core::text(")")) && _text_close(writer, closings);
                }
                case bytecode::text_kind_t::function:  // no format reaches one (04-3)
                case bytecode::text_kind_t::interface: // nor one (03-2)
                    writer->broken = writer->broken || !_assumed(machine, assumption_t::memory, false);
                    return false;
                case bytecode::text_kind_t::string:
                {
                    uint64_t word = 0;
                    memcpy(&word, at, sizeof(word)); // a string's record's slot: its reference resolved, at the top too
                    return _text_string(writer, word, direct) && _text_close(writer, closings);
                }
                default:
                    break;
                }
                // A record's: its form held to the record's kind and its fields, each child to its field's type.
                bool fits = form.operand < bytecode::record_count(machine->program);
                bytecode::record_t record = fits ? bytecode::record(machine->program, form.operand) : bytecode::record_t{};
                switch (form.kind)
                {
                case bytecode::text_kind_t::structure:
                case bytecode::text_kind_t::payload:
                    fits = fits && record.kind == bytecode::record_kind_t::structure && record.fields.count == form.child_count;
                    break;
                case bytecode::text_kind_t::cases:
                    fits = fits && record.kind == bytecode::record_kind_t::enumeration && record.fields.count == form.child_count;
                    break;
                case bytecode::text_kind_t::result:
                    fits = fits && record.kind == bytecode::record_kind_t::enumeration && record.fields.count == 2 && form.child_count == 2;
                    break;
                case bytecode::text_kind_t::optional:
                    fits = fits && record.kind == bytecode::record_kind_t::optional && form.child_count == 1 && bytecode::record(machine->program, _payload_of(machine, form.operand)).fields.count == 1;
                    break;
                case bytecode::text_kind_t::array:
                    fits = fits && record.kind == bytecode::record_kind_t::array && form.child_count == 1;
                    break;
                case bytecode::text_kind_t::fixed:
                    fits = fits && record.kind == bytecode::record_kind_t::fixed && form.child_count == 1;
                    break;
                case bytecode::text_kind_t::map:
                    fits = fits && record.kind == bytecode::record_kind_t::map && form.child_count == 2;
                    break;
                case bytecode::text_kind_t::span:
                    fits = fits && record.kind == bytecode::record_kind_t::span && form.child_count == 1;
                    break;
                case bytecode::text_kind_t::vector:
                    fits = fits && (record.kind == bytecode::record_kind_t::vector || record.kind == bytecode::record_kind_t::quaternion || record.kind == bytecode::record_kind_t::matrix) &&
                           record.fields.count == form.child_count;
                    break;
                default:
                    fits = false;
                    break;
                }
                if (!_assumed(machine, assumption_t::memory, fits))
                {
                    writer->broken = true;
                    return false;
                }
                if (form.kind == bytecode::text_kind_t::fixed)
                {
                    // `[a, b]` as an array's, its elements in place; of length 0 its type, `[0]int{}` (005/06 R12).
                    bytecode::text_child_t child = {};
                    uint32_t type = 0;
                    if (!_text_child_at(writer, form, 0, &child) || !_text_type(writer, child.form, &type) || !_assumed(machine, assumption_t::memory, child.form < index && type == record.fields.data[0]))
                    {
                        writer->broken = true;
                        return false;
                    }
                    if (record.length == 0)
                    {
                        return _text_write_name(writer, form.name_first, form.name_length) && _text_write(writer, core::text("{}")) && _text_close(writer, closings);
                    }
                    uint64_t stride = _stride_of(machine, record.fields.data[0]);
                    return _text_write(writer, core::text("[")) &&
                           core::push(open, _text_open_t{.kind = _text_open_kind_t::fixed, .named = false, .index = index, .form = form, .record = record, .record_index = form.operand, .element = child.form, .value = 0, .at = at, .word = 0, .stride = stride, .next = 0, .count = record.length, .closings = closings});
                }
                if (form.kind == bytecode::text_kind_t::span)
                {
                    // As an array's, its elements where its source holds them; of length 0 an empty array's, `[]int{}`
                    // (005/07 R23, R26), by its own form's name.
                    bytecode::text_child_t child = {};
                    uint32_t type = 0;
                    uint32_t entry = 0;
                    const uint8_t *first = nullptr;
                    if (!_text_child_at(writer, form, 0, &child) || !_text_type(writer, child.form, &type) || !_assumed(machine, assumption_t::memory, type == record.fields.data[0] && _span_entry_at(machine, at, &entry)) ||
                        !_assumed(machine, assumption_t::memory, _span_bytes(machine, machine->spans.data[entry], &first)))
                    {
                        writer->broken = true;
                        return false;
                    }
                    uint32_t length = machine->spans.data[entry].length;
                    if (length == 0)
                    {
                        return _text_write_name(writer, form.name_first, form.name_length) && _text_write(writer, core::text("{}")) && _text_close(writer, closings);
                    }
                    uint64_t stride = _stride_of(machine, record.fields.data[0]);
                    return _text_write(writer, core::text("[")) &&
                           core::push(open, _text_open_t{.kind = _text_open_kind_t::fixed, .named = false, .index = index, .form = form, .record = record, .record_index = form.operand, .element = child.form, .value = 0, .at = first, .word = 0, .stride = stride, .next = 0, .count = length, .closings = closings});
                }
                if (form.kind == bytecode::text_kind_t::map)
                {
                    // `[k: v, k2: v2]` in insertion order, each key and value by its form; the empty map with its type,
                    // `[string: int]{}` (005/07). Its key's form is an earlier one; its value's may be a later one (07
                    // R12: a type that holds a map of itself), as an array's element's may.
                    bytecode::text_child_t key = {};
                    bytecode::text_child_t value = {};
                    uint32_t key_type = 0;
                    uint32_t value_type = 0;
                    if (!_text_child_at(writer, form, 0, &key) || !_text_child_at(writer, form, 1, &value) || !_text_type(writer, key.form, &key_type) || !_text_type(writer, value.form, &value_type) ||
                        !_assumed(machine, assumption_t::memory, key.form < index && key_type == record.fields.data[0] && value_type == record.fields.data[1]))
                    {
                        writer->broken = true;
                        return false;
                    }
                    uint64_t word = 0;
                    memcpy(&word, at, sizeof(word));
                    _map_t *map = nullptr;
                    if (!_map_of(machine, word, &map))
                    {
                        writer->broken = true;
                        return false;
                    }
                    if (_length_of(map) == 0)
                    {
                        return _text_write_name(writer, form.name_first, form.name_length) && _text_write(writer, core::text("{}")) && _text_close(writer, closings);
                    }
                    return _text_write(writer, core::text("[")) && core::push(open, _text_open_t{.kind = _text_open_kind_t::entries,
                                                                                               .named = false,
                                                                                               .index = index,
                                                                                               .form = form,
                                                                                               .record = record,
                                                                                               .record_index = form.operand,
                                                                                               .element = key.form,
                                                                                               .value = value.form,
                                                                                               .at = nullptr,
                                                                                               .word = word,
                                                                                               .stride = _first_live(map),
                                                                                               .next = 0,
                                                                                               .count = 2 * map->used,
                                                                                               .closings = closings});
                }
                if (form.kind == bytecode::text_kind_t::array)
                {
                    // `[a, b]`, its elements by their form; the empty array with its type, `[]int{}` (005/06 R12). Its
                    // element's form may be a later one (06 R25: a type that holds an array of itself).
                    bytecode::text_child_t child = {};
                    uint32_t type = 0;
                    if (!_text_child_at(writer, form, 0, &child) || !_text_type(writer, child.form, &type) || !_assumed(machine, assumption_t::memory, type == record.fields.data[0]))
                    {
                        writer->broken = true;
                        return false;
                    }
                    uint64_t word = 0;
                    memcpy(&word, at, sizeof(word));
                    _array_t *array = nullptr;
                    if (!_array_of(machine, word, &array))
                    {
                        writer->broken = true;
                        return false;
                    }
                    uint32_t length = _length_of(array);
                    if (length == 0)
                    {
                        return _text_write_name(writer, form.name_first, form.name_length) && _text_write(writer, core::text("{}")) && _text_close(writer, closings);
                    }
                    uint64_t stride = _stride_of(machine, record.fields.data[0]);
                    return _text_write(writer, core::text("[")) &&
                           core::push(open, _text_open_t{.kind = _text_open_kind_t::array, .named = false, .index = index, .form = form, .record = record, .record_index = form.operand, .element = child.form, .value = 0, .at = nullptr, .word = word, .stride = stride, .next = 0, .count = length, .closings = closings});
                }
                if (form.kind == bytecode::text_kind_t::optional)
                {
                    uint32_t payload = _payload_of(machine, form.operand);
                    bytecode::text_child_t child = {};
                    uint32_t type = 0;
                    if (!_text_child_at(writer, form, 0, &child) || !_text_type(writer, child.form, &type) || !_assumed(machine, assumption_t::memory, child.form < index && type == bytecode::record(machine->program, payload).fields.data[0]))
                    {
                        writer->broken = true;
                        return false;
                    }
                    if (at[_presence_of(machine, form.operand)] == 0)
                    {
                        return _text_write(writer, core::text("none")) && _text_close(writer, closings);
                    }
                    bytecode::text_form_t value = {};
                    if (!_text_form_at(writer, child.form, &value))
                    {
                        return false;
                    }
                    if (value.kind == bytecode::text_kind_t::optional)
                    {
                        if (!_text_write(writer, core::text("some(")))
                        {
                            return false;
                        }
                        closings++;
                    }
                    // Its value, begun here.
                    at = at + _text_offset(machine, payload, 0);
                    index = child.form;
                    bits = 0;
                    top = false;
                    direct = false;
                    specifier = nullptr;
                    continue;
                }
                uint32_t record_index = form.operand;
                uint32_t children = form.child_count;
                bool written = true;
                if (form.kind == bytecode::text_kind_t::cases || form.kind == bytecode::text_kind_t::result)
                {
                    uint32_t tag = 0;
                    memcpy(&tag, at, sizeof(tag));
                    if (tag >= form.child_count)
                    {
                        return _text_scalar(writer, bytecode::type_t::uint32, tag, nullptr) && _text_close(writer, closings);
                    }
                    bytecode::text_child_t chosen = {};
                    bytecode::text_form_t payload = {};
                    if (!_text_child_at(writer, form, tag, &chosen) || !_text_form_at(writer, chosen.form, &payload) ||
                        !_assumed(machine, assumption_t::memory, chosen.form < index && payload.kind == bytecode::text_kind_t::payload && payload.operand + bytecode::RECORD_BASE == record.fields.data[tag]))
                    {
                        writer->broken = true;
                        return false;
                    }
                    written = form.kind == bytecode::text_kind_t::result ? _text_write(writer, tag == 0 ? core::text("ok(") : core::text("failed("))
                                                                         : _text_write_name(writer, form.name_first, form.name_length) && _text_write(writer, core::text(".")) && _text_write_name(writer, chosen.name_first, chosen.name_length);
                    if (!written || (form.kind == bytecode::text_kind_t::cases && payload.child_count == 0))
                    {
                        return written && _text_close(writer, closings);
                    }
                    written = form.kind == bytecode::text_kind_t::result || _text_write(writer, core::text("("));
                    // Its payload's fields, positionally.
                    at = at + _text_offset(machine, record_index, tag);
                    index = chosen.form;
                    form = payload;
                    record_index = payload.operand;
                    children = payload.child_count;
                    bytecode::record_t payload_record = bytecode::record(machine->program, record_index);
                    if (!_assumed(machine, assumption_t::memory, payload_record.kind == bytecode::record_kind_t::structure && payload_record.fields.count == children))
                    {
                        writer->broken = true;
                        return false;
                    }
                    record = payload_record;
                }
                else if (form.kind == bytecode::text_kind_t::vector)
                {
                    // `vec3(1.0, 2.0, 3.0)`: its components positionally (005/08 Q11).
                    written = _text_write_name(writer, form.name_first, form.name_length) && _text_write(writer, core::text("("));
                }
                else if (form.kind == bytecode::text_kind_t::structure)
                {
                    written = _text_write_name(writer, form.name_first, form.name_length) && _text_write(writer, children == 0 ? core::text(" {}") : core::text(" { "));
                    if (children == 0)
                    {
                        return written && _text_close(writer, closings);
                    }
                }
                return written &&
                       core::push(open, _text_open_t{.kind = _text_open_kind_t::fields, .named = form.kind == bytecode::text_kind_t::structure, .index = index, .form = form, .record = record, .record_index = record_index, .element = 0, .value = 0, .at = at, .word = 0, .stride = 0, .next = 0, .count = children, .closings = closings});
            }
        }

        // A value of form `index` (see _text_begin), a loop over its open containers: the top one's next child begun
        // above it, or, its children written, its closer and its `)`s. The stack is bounded by the text's limit,
        // since every container but a payload's writes a byte as it opens, and a payload's fields are earlier forms.
        static bool _text_value(_text_writer_t *writer, uint32_t index, const uint8_t *at, uint64_t bits, bool top, bool direct, const core::format_specifier_t *specifier)
        {
            _machine_t *machine = writer->machine;
            core::array_t<_text_open_t> open = {.allocator = machine->arrays.allocator};
            bool written = _text_begin(writer, &open, index, at, bits, top, direct, specifier, 0);
            while (written && open.count > 0)
            {
                _text_open_t container = open.data[open.count - 1];
                if (container.next == container.count)
                {
                    open.count--;
                    core::string_view_t closer = container.kind != _text_open_kind_t::fields ? core::text("]") : (container.named ? core::text(" }") : core::text(")"));
                    written = _text_write(writer, closer) && _text_close(writer, container.closings);
                    continue;
                }
                uint32_t which = container.next;
                open.data[open.count - 1].next++;
                if (container.kind == _text_open_kind_t::fixed)
                {
                    written = (which == 0 || _text_write(writer, core::text(", "))) && _text_begin(writer, &open, container.element, container.at + which * container.stride, 0, false, false, nullptr, 0);
                    continue;
                }
                if (container.kind == _text_open_kind_t::entries)
                {
                    // The table may not move while a text is written: nothing here makes a map.
                    _map_t *map = &machine->maps.data[container.word - 1];
                    bool key = which % 2 == 0;
                    if (key && map->dead.data[which / 2] != 0)
                    {
                        open.data[open.count - 1].next++; // a dead entry passed over, its value with it (AQ255)
                        continue;
                    }
                    const uint8_t *entry = _entry_of(machine, map, which / 2);
                    // A comma before every entry after the first live one, whose position `stride` holds.
                    written = key ? (which / 2 == container.stride || _text_write(writer, core::text(", "))) && _text_begin(writer, &open, container.element, entry, 0, false, false, nullptr, 0)
                                  : _text_write(writer, core::text(": ")) && _text_begin(writer, &open, container.value, entry + _stride_of(machine, map->key), 0, false, false, nullptr, 0);
                    continue;
                }
                if (container.kind == _text_open_kind_t::array)
                {
                    // The table may not move while a text is written: nothing here makes an array.
                    const uint8_t *element = _elements_of(machine, &machine->arrays.data[container.word - 1]) + which * container.stride;
                    written = (which == 0 || _text_write(writer, core::text(", "))) && _text_begin(writer, &open, container.element, element, 0, false, false, nullptr, 0);
                    continue;
                }
                bytecode::text_child_t child = {};
                uint32_t type = 0;
                if (!_text_child_at(writer, container.form, which, &child) || !_text_type(writer, child.form, &type) || !_assumed(machine, assumption_t::memory, child.form < container.index && type == container.record.fields.data[which]))
                {
                    writer->broken = true;
                    written = false;
                    break;
                }
                written = (which == 0 || _text_write(writer, core::text(", "))) && (!container.named || (_text_write(writer, core::text(".")) && _text_write_name(writer, child.name_first, child.name_length) && _text_write(writer, core::text(" = "))));
                written = written && _text_begin(writer, &open, child.form, container.at + _text_offset(machine, container.record_index, which), 0, false, false, nullptr, 0);
            }
            core::destroy(&open);
            return written;
        }

        // A `string_call` (R6, R27): its built-in and format in the program's, `a` a mutable reference to a written
        // string, `b` its form's value, a reference to a written slot of its record or a register within its scalar
        // type; then the text appended as an append does, `out_of_memory` past R1's bound. False when the allocator
        // refused.
        static bool _string_search(_machine_t *machine, uint64_t *registers, uint8_t *shadows, const instruction_t &instruction);
        static bool _strings_row(_machine_t *machine, outcome_t *outcome, const _frame_t *frame, uint64_t *registers, uint8_t *shadows, const instruction_t &instruction, uint32_t at);

        static bool _string_call(_machine_t *machine, outcome_t *outcome, const _frame_t *frame, uint64_t *registers, uint8_t *shadows, const instruction_t &instruction, uint32_t at)
        {
            const bytecode::program_t *program = machine->program;
            uint32_t format_index = bytecode::text_format_of(instruction);
            if (!_assumed(machine, assumption_t::operands, static_cast<uint32_t>(bytecode::built_in_of(instruction)) < bytecode::BUILT_IN_COUNT))
            {
                return true;
            }
            if (bytecode::is_strings_built_in(bytecode::built_in_of(instruction)))
            {
                return _strings_row(machine, outcome, frame, registers, shadows, instruction, at); // 22's (005-data 10)
            }
            if (bytecode::built_in_of(instruction) != bytecode::built_in_t::text)
            {
                return _string_search(machine, registers, shadows, instruction);
            }
            if (!_assumed(machine, assumption_t::operands, format_index < bytecode::text_format_count(program)) ||
                !_assumed(machine, assumption_t::structure, _inside(machine, &bytecode::text_format_at(program, format_index), sizeof(bytecode::text_format_t))))
            {
                return true;
            }
            const bytecode::text_format_t format = bytecode::text_format_at(program, format_index);
            _text_writer_t writer = {.machine = machine, .out = nullptr, .limit = 0, .too_long = false, .broken = false};
            uint32_t type = 0;
            if (!_text_type(&writer, format.form, &type))
            {
                return true;
            }
            _referred_t target = {};
            bool live = shadows[instruction.a] == _MUTABLE && _resolve(machine, registers[instruction.a], &target);
            if (!_assumed(machine, assumption_t::memory, live && bytecode::record(program, target.record).kind == bytecode::record_kind_t::string && *target.written != 0))
            {
                return true;
            }
            const uint8_t *value_at = nullptr;
            uint64_t bits = registers[instruction.b];
            if (type >= bytecode::RECORD_BASE)
            {
                _referred_t value = {};
                bool held = _is_reference(shadows[instruction.b]) && _resolve(machine, registers[instruction.b], &value) && value.record + bytecode::RECORD_BASE == type && *value.written != 0;
                if (!_assumed(machine, assumption_t::memory, held))
                {
                    return true;
                }
                value_at = value.bytes;
            }
            else if (!_assumed(machine, assumption_t::types, _is_set(shadows[instruction.b]) && bytecode::set_within(_set_of(shadows[instruction.b]), static_cast<bytecode::type_t>(type))))
            {
                return true;
            }
            uint64_t word = 0;
            memcpy(&word, target.bytes, sizeof(word));
            _text_t *held_text = nullptr;
            if (!_text_of(machine, word, &held_text))
            {
                return true;
            }
            core::string_builder_t written = {.bytes = {.allocator = machine->texts.allocator}};
            writer.out = &written;
            writer.limit = bytecode::STRING_BYTES_MAXIMUM - _length_of(held_text);
            core::format_specifier_t specifier = bytecode::text_specifier(format);
            // A string's form at the top reads its slot's word: its reference's bytes stand for the register.
            bool made = _text_value(&writer, format.form, value_at, bits, value_at == nullptr, true, &specifier);
            if (writer.broken)
            {
                core::destroy(&written);
                return true;
            }
            if (writer.too_long)
            {
                core::destroy(&written);
                _trapped(machine, outcome, bytecode::trap_t::out_of_memory, frame->function, at, false);
                return true;
            }
            if (!made)
            {
                core::destroy(&written);
                return false;
            }
            uint32_t piece = written.bytes.count;
            uint32_t before = _length_of(held_text);
            bool kept = true;
            if (piece > 0 && word != 0 && machine->texts.data[word - 1].count == 1)
            {
                core::array_t<uint8_t> *bytes = &machine->texts.data[word - 1].bytes;
                kept = core::reserve_grown(bytes, uint64_t{before} + piece) && core::resize(bytes, before + piece);
                if (kept)
                {
                    memcpy(bytes->data + before, written.bytes.data, piece);
                }
            }
            else if (piece > 0)
            {
                uint64_t made_word = _new_text(machine, before + piece);
                kept = made_word != 0;
                if (kept)
                {
                    if (before > 0)
                    {
                        memcpy(machine->texts.data[made_word - 1].bytes.data, machine->texts.data[word - 1].bytes.data, before);
                    }
                    memcpy(machine->texts.data[made_word - 1].bytes.data + before, written.bytes.data, piece);
                    _store_text(machine, target.bytes, made_word);
                }
            }
            core::destroy(&written);
            return kept;
        }

        // 10's methods by a `string_call` (005/05-2): its unused bits zero, its strings live, written references to
        // strings' slots, `find`'s and `trim`'s `a` a mutable one to a `?int32`'s or a string's, then core's routine;
        // a search's bool written as the verifier's transfer gives it. False when the allocator refused.
        static bool _string_search(_machine_t *machine, uint64_t *registers, uint8_t *shadows, const instruction_t &instruction)
        {
            const bytecode::program_t *program = machine->program;
            bytecode::built_in_t built_in = bytecode::built_in_of(instruction);
            bool trim = built_in == bytecode::built_in_t::trim;
            if (!_assumed(machine, assumption_t::operands, trim ? (instruction.word >> 8) == 0 : (instruction.word >> 16) == 0))
            {
                return true;
            }
            uint8_t sources[2] = {instruction.b, bytecode::built_in_third(instruction)};
            uint32_t source_count = trim ? 1 : 2;
            core::string_view_t texts[2] = {};
            for (uint32_t index = 0; index < source_count; index++)
            {
                _referred_t referred = {};
                bool live = _is_reference(shadows[sources[index]]) && _resolve(machine, registers[sources[index]], &referred);
                if (!_assumed(machine, assumption_t::memory, live && bytecode::record(program, referred.record).kind == bytecode::record_kind_t::string && *referred.written != 0))
                {
                    return true;
                }
                uint64_t word = 0;
                memcpy(&word, referred.bytes, sizeof(word));
                _text_t *text = nullptr;
                if (!_text_of(machine, word, &text))
                {
                    return true;
                }
                texts[index] = {.data = reinterpret_cast<const char *>(_bytes_of(text)), .length = _length_of(text)};
            }
            // AQ201, before the search: `contains` and `find` the text and the pattern (two-way, linear),
            // `starts_with` and `ends_with` the pattern, `trim` the text.
            uint64_t searched = built_in == bytecode::built_in_t::contains || built_in == bytecode::built_in_t::find ? uint64_t{texts[0].length} + texts[1].length
                                : built_in == bytecode::built_in_t::trim                                              ? texts[0].length
                                                                                                                      : texts[1].length;
            if (!_pay(machine, built_in == bytecode::built_in_t::starts_with || built_in == bytecode::built_in_t::ends_with ? unpaid_class_t::copied : unpaid_class_t::searched, searched))
            {
                return false;
            }
            if (bytecode::built_in_writes(built_in))
            {
                uint32_t offset = 0;
                bool holds = built_in == bytecode::built_in_t::contains ? core::find_bytes(texts[0], texts[1], &offset) : built_in == bytecode::built_in_t::starts_with ? core::starts_with(texts[0], texts[1]) : core::ends_with(texts[0], texts[1]);
                PYCO_SCRIPT_UNUSED(_write(machine, registers, shadows, instruction, holds ? 1 : 0));
                return true;
            }
            // `find`'s and `trim`'s slot, written whole: a mutable reference, of a `?int32`'s record or a string's.
            _referred_t target = {};
            bool live = shadows[instruction.a] == _MUTABLE && _resolve(machine, registers[instruction.a], &target);
            bytecode::record_t record = live ? bytecode::record(program, target.record) : bytecode::record_t{};
            bool fits = live && (trim ? record.kind == bytecode::record_kind_t::string : record.kind == bytecode::record_kind_t::optional);
            if (fits && !trim)
            {
                bytecode::record_t payload = bytecode::record(program, _payload_of(machine, target.record));
                fits = payload.fields.count == 1 && payload.fields.data[0] == static_cast<uint32_t>(bytecode::type_t::int32);
            }
            if (!_assumed(machine, assumption_t::memory, fits && (*target.written != 0 || !target.field)))
            {
                return true;
            }
            if (!trim)
            {
                uint32_t offset = 0;
                bool found = core::find_bytes(texts[0], texts[1], &offset);
                memset(target.bytes, 0, _record_size(machine, target.record));
                uint32_t value = found ? offset : 0;
                memcpy(target.bytes, &value, sizeof(value));
                target.bytes[_presence_of(machine, target.record)] = found ? 1 : 0;
                *target.written = 1;
                return true;
            }
            uint32_t first = 0;
            uint32_t end = 0;
            core::trim_range(texts[0], &first, &end);
            uint32_t taken = end - first;
            uint64_t made = taken == 0 ? 0 : _new_text(machine, taken);
            if (taken > 0 && made == 0)
            {
                return false;
            }
            if (taken > 0)
            {
                memcpy(machine->texts.data[made - 1].bytes.data, texts[0].data + first, taken);
            }
            _store_text(machine, target.bytes, made);
            *target.written = 1;
            return true;
        }

        // ---- 22's `strings` functions (plans/005-data 10 R4, R5) ----------------------------------------------------

        // A []string's part, by its index, as core's `join` reads it: its elements' words, each a string's entry.
        struct _parts_t
        {
            _machine_t *machine;
            const uint8_t *elements;
        };

        static core::string_view_t _evaluated_part(const void *holder, uint32_t index)
        {
            const auto *parts = static_cast<const _parts_t *>(holder);
            uint64_t word = 0;
            memcpy(&word, parts->elements + uint64_t{index} * sizeof(word), sizeof(word));
            _text_t *text = nullptr;
            PYCO_SCRIPT_UNUSED(_text_of(parts->machine, word, &text)); // each was found live before
            return {.data = reinterpret_cast<const char *>(_bytes_of(text)), .length = _length_of(text)};
        }

        // Whether a record is a string's, by its type word as an element or a field: RECORD_BASE plus its record.
        static bool _is_string_word(const _machine_t *machine, uint32_t word)
        {
            return word >= bytecode::RECORD_BASE && word - bytecode::RECORD_BASE < machine->layouts.count && bytecode::record(machine->program, word - bytecode::RECORD_BASE).kind == bytecode::record_kind_t::string;
        }

        // A `string_call` of one of 22's functions (005-data 10 R5): its unused bits zero; `a` a mutable reference to
        // the slot it writes whole, of its result's record (a string's, a `?string`'s, a []uint8's), `b` a live
        // reference to its source (a string's, `join`'s []string's, `from_bytes`' []uint8's), `join`'s `c` one to a
        // string, `repeat`'s count and a padding's width and fill int32 registers; then core's routine, as every engine
        // runs it (N11), its trap before anything is made, and the slot written whole, what it held released after.
        // False when the allocator refused.
        static bool _strings_row(_machine_t *machine, outcome_t *outcome, const _frame_t *frame, uint64_t *registers, uint8_t *shadows, const instruction_t &instruction, uint32_t at)
        {
            const bytecode::program_t *program = machine->program;
            bytecode::built_in_t built_in = bytecode::built_in_of(instruction);
            core::strings_function_t code = bytecode::strings_function_of(built_in);
            uint32_t bytes = bytecode::built_in_bytes(built_in);
            if (!_assumed(machine, assumption_t::operands, (instruction.word >> (8 * (1 + bytes))) == 0))
            {
                return true;
            }
            // The scalars: `repeat`'s count in c, a padding's width in c and fill in d, each an int32's register.
            uint8_t scalars[2] = {bytecode::built_in_third(instruction), bytecode::built_in_fourth(instruction)};
            uint32_t scalar_count = bytecode::built_in_third_is_reference(built_in) ? 0 : bytecode::built_in_registers(built_in);
            for (uint32_t index = 0; index < scalar_count; index++)
            {
                uint8_t shadow = shadows[scalars[index]];
                if (!_assumed(machine, assumption_t::types, _is_set(shadow) && bytecode::set_within(_set_of(shadow), bytecode::type_t::int32)))
                {
                    return true;
                }
            }
            // The sources: b, and `join`'s separator in c, live and written, of their records.
            uint8_t sources[2] = {instruction.b, bytecode::built_in_third(instruction)};
            uint32_t source_count = code == core::strings_function_t::join ? 2 : 1;
            uint64_t words[2] = {};
            for (uint32_t index = 0; index < source_count; index++)
            {
                _referred_t referred = {};
                bool live = _is_reference(shadows[sources[index]]) && _resolve(machine, registers[sources[index]], &referred);
                bytecode::record_t record = live ? bytecode::record(program, referred.record) : bytecode::record_t{};
                bool fits = record.kind == bytecode::record_kind_t::string;
                if (index == 0 && code == core::strings_function_t::join)
                {
                    fits = record.kind == bytecode::record_kind_t::array && _is_string_word(machine, record.fields.data[0]);
                }
                else if (index == 0 && code == core::strings_function_t::from_bytes)
                {
                    fits = record.kind == bytecode::record_kind_t::array && record.fields.data[0] == static_cast<uint32_t>(bytecode::type_t::uint8);
                }
                if (!_assumed(machine, assumption_t::memory, live && fits && *referred.written != 0))
                {
                    return true;
                }
                memcpy(&words[index], referred.bytes, sizeof(uint64_t));
            }
            // The slot a writes whole: a mutable reference to a string's, a `?string`'s or a []uint8's record.
            _referred_t target = {};
            bool live = shadows[instruction.a] == _MUTABLE && _resolve(machine, registers[instruction.a], &target);
            bytecode::record_t record = live ? bytecode::record(program, target.record) : bytecode::record_t{};
            bool fits = record.kind == bytecode::record_kind_t::string;
            if (code == core::strings_function_t::from_bytes)
            {
                bytecode::record_t payload = record.kind == bytecode::record_kind_t::optional ? bytecode::record(program, _payload_of(machine, target.record)) : bytecode::record_t{};
                fits = record.kind == bytecode::record_kind_t::optional && payload.fields.count == 1 && _is_string_word(machine, payload.fields.data[0]);
            }
            else if (code == core::strings_function_t::to_bytes)
            {
                fits = record.kind == bytecode::record_kind_t::array && record.fields.data[0] == static_cast<uint32_t>(bytecode::type_t::uint8);
            }
            else if (code == core::strings_function_t::parse_int || code == core::strings_function_t::parse_float)
            {
                // A `?T` of its `T`, an integer type for `parse_int`, `float32` or `float64` for `parse_float` (10-2).
                uint32_t type = bytecode::built_in_type_of(instruction);
                bool kind = code == core::strings_function_t::parse_int ? type < bytecode::TYPE_COUNT && bytecode::is_integer(static_cast<bytecode::type_t>(type))
                                                                         : type == static_cast<uint32_t>(bytecode::type_t::float32) || type == static_cast<uint32_t>(bytecode::type_t::float64);
                if (!_assumed(machine, assumption_t::operands, kind))
                {
                    return true;
                }
                bytecode::record_t payload = record.kind == bytecode::record_kind_t::optional ? bytecode::record(program, _payload_of(machine, target.record)) : bytecode::record_t{};
                fits = record.kind == bytecode::record_kind_t::optional && payload.fields.count == 1 && payload.fields.data[0] == type;
            }
            if (!_assumed(machine, assumption_t::memory, live && fits && (*target.written != 0 || !target.field)))
            {
                return true;
            }
            if (code == core::strings_function_t::parse_int || code == core::strings_function_t::parse_float)
            {
                // Core's parser of 22's grammars, paid as a scan of its text (AQ201), and the `?T` written whole: its
                // value's bytes at 0, its presence after, none's value zero.
                _text_t *text = nullptr;
                if (!_text_of(machine, words[0], &text))
                {
                    return true;
                }
                core::string_view_t view = {.data = reinterpret_cast<const char *>(_bytes_of(text)), .length = _length_of(text)};
                if (!_pay(machine, unpaid_class_t::searched, view.length))
                {
                    return false;
                }
                bytecode::type_t type = static_cast<bytecode::type_t>(bytecode::built_in_type_of(instruction));
                bytecode::layout_t scalar = bytecode::scalar_layout(type);
                uint64_t bits = 0;
                bool parsed = false;
                if (type == bytecode::type_t::float32)
                {
                    float32_t value = 0;
                    parsed = core::parse_float32(view, &value);
                    uint32_t narrow = 0;
                    memcpy(&narrow, &value, sizeof(narrow));
                    bits = narrow;
                }
                else if (type == bytecode::type_t::float64)
                {
                    float64_t value = 0;
                    parsed = core::parse_float64(view, &value);
                    memcpy(&bits, &value, sizeof(bits));
                }
                else
                {
                    parsed = core::parse_integer(view, bytecode::is_signed(type), static_cast<uint32_t>(8 * scalar.size), &bits);
                }
                memset(target.bytes, 0, _record_size(machine, target.record));
                if (parsed)
                {
                    memcpy(target.bytes, &bits, static_cast<size_t>(scalar.size));
                }
                target.bytes[_presence_of(machine, target.record)] = parsed ? 1 : 0;
                *target.written = 1;
                return true;
            }
            uint64_t old = 0;
            memcpy(&old, target.bytes, sizeof(old));
            if (code == core::strings_function_t::from_bytes || code == core::strings_function_t::to_bytes)
            {
                // A copy each, paid by its bytes; `from_bytes` none for bytes that are not UTF-8, by 05's one check.
                _array_t *array = nullptr;
                _text_t *text = nullptr;
                if (code == core::strings_function_t::from_bytes ? !_array_of(machine, words[0], &array) : !_text_of(machine, words[0], &text))
                {
                    return true;
                }
                uint32_t length = code == core::strings_function_t::from_bytes ? _length_of(array) : _length_of(text);
                // And `from_bytes`'s check of UTF-8, a byte at a time, as a scan (005/11 AQ354).
                if (!_pay(machine, unpaid_class_t::copied, length) || (code == core::strings_function_t::from_bytes && !_pay(machine, unpaid_class_t::searched, length)))
                {
                    return false;
                }
                if (code == core::strings_function_t::to_bytes)
                {
                    uint64_t made = length == 0 ? 0 : _new_array(machine, static_cast<uint32_t>(bytecode::type_t::uint8), length, length);
                    if (length > 0 && made == 0)
                    {
                        return false;
                    }
                    if (made != 0)
                    {
                        memcpy(machine->arrays.data[made - 1].bytes.data, _bytes_of(text), length);
                    }
                    memcpy(target.bytes, &made, sizeof(made));
                    *target.written = 1;
                    PYCO_SCRIPT_UNUSED(_release_array(machine, old)); // a broken assumption is the machine's, kept there
                    return true;
                }
                const uint8_t *data = _elements_of(machine, array);
                bool valid = length == 0 || core::valid_utf8_length(reinterpret_cast<const char *>(data), length) == length;
                uint64_t made = valid && length > 0 ? _new_text(machine, length) : 0;
                if (valid && length > 0 && made == 0)
                {
                    return false;
                }
                if (made != 0)
                {
                    memcpy(machine->texts.data[made - 1].bytes.data, data, length);
                }
                memset(target.bytes, 0, _record_size(machine, target.record));
                memcpy(target.bytes, &made, sizeof(made));
                target.bytes[_presence_of(machine, target.record)] = valid ? 1 : 0;
                *target.written = 1;
                _release_text(machine, old);
                return true;
            }
            _text_t *source = nullptr;
            _array_t *parts_array = nullptr;
            if (code == core::strings_function_t::join ? !_array_of(machine, words[0], &parts_array) : !_text_of(machine, words[0], &source))
            {
                return true;
            }
            core::string_view_t text = {.data = reinterpret_cast<const char *>(_bytes_of(source)), .length = _length_of(source)};
            _parts_t held = {.machine = machine, .elements = _elements_of(machine, parts_array)};
            core::text_parts_t parts = {.holder = &held, .part = _evaluated_part, .count = _length_of(parts_array)};
            core::string_view_t separator = {};
            if (code == core::strings_function_t::join)
            {
                // Each part and the separator live strings of the run's or the program's.
                _text_t *found = nullptr;
                for (uint32_t index = 0; index < parts.count; index++)
                {
                    uint64_t word = 0;
                    memcpy(&word, held.elements + uint64_t{index} * sizeof(word), sizeof(word));
                    if (!_text_of(machine, word, &found))
                    {
                        return true;
                    }
                }
                if (!_text_of(machine, words[1], &found))
                {
                    return true;
                }
                separator = {.data = reinterpret_cast<const char *>(_bytes_of(found)), .length = _length_of(found)};
            }
            core::text_trap_t trap = core::text_trap_t::none;
            uint64_t size = text.length;
            uint64_t kept = words[0];
            bool same = false;
            int64_t count = 0;
            core::text_pad_t pad = {};
            bool upper = code == core::strings_function_t::to_upper;
            switch (code)
            {
            case core::strings_function_t::to_upper:
            case core::strings_function_t::to_lower:
                same = !core::changes_case(text, upper);
                break;
            case core::strings_function_t::repeat:
                count = static_cast<int32_t>(static_cast<uint32_t>(registers[scalars[0]]));
                trap = core::plan_repeat(text.length, count, bytecode::STRING_BYTES_MAXIMUM, &size);
                same = count == 1;
                break;
            case core::strings_function_t::join:
                trap = core::plan_join(parts, separator, bytecode::STRING_BYTES_MAXIMUM, &size);
                same = parts.count == 1;
                if (same)
                {
                    memcpy(&kept, held.elements, sizeof(kept));
                }
                break;
            case core::strings_function_t::pad_left:
            case core::strings_function_t::pad_right:
                trap = core::plan_pad(text, static_cast<int32_t>(static_cast<uint32_t>(registers[scalars[0]])), static_cast<int32_t>(static_cast<uint32_t>(registers[scalars[1]])), bytecode::STRING_BYTES_MAXIMUM, &pad, &size);
                same = pad.copies == 0;
                break;
            case core::strings_function_t::from_bytes:
            case core::strings_function_t::to_bytes:
            case core::strings_function_t::parse_int:
            case core::strings_function_t::parse_float:
                break; // above
            }
            if (trap != core::text_trap_t::none)
            {
                bytecode::trap_t trapped = trap == core::text_trap_t::negative_count ? bytecode::trap_t::negative_count : trap == core::text_trap_t::conversion_out_of_range ? bytecode::trap_t::conversion_out_of_range : bytecode::trap_t::out_of_memory;
                _trapped(machine, outcome, trapped, frame->function, at, false);
                return true;
            }
            // The text read and the result written, paid by their bytes, and `join`'s parts walked, a word each, and a
            // case's change a byte at a time as a scan (005/11 AQ354: a join of many empty parts writes nothing and
            // reads every part; a case changed is no copy).
            bool scanned = code == core::strings_function_t::to_upper || code == core::strings_function_t::to_lower;
            if (!_pay(machine, unpaid_class_t::copied, uint64_t{text.length} + (same ? 0 : size)) || !_pay(machine, unpaid_class_t::walked, sizeof(uint64_t) * uint64_t{parts.count}) ||
                (scanned && !_pay(machine, unpaid_class_t::searched, text.length)))
            {
                return false;
            }
            uint64_t made = 0;
            if (same)
            {
                made = kept;
                _retain_text(machine, made);
            }
            else if (size > 0)
            {
                made = _new_text(machine, static_cast<uint32_t>(size));
                if (made == 0)
                {
                    return false;
                }
                char *out = reinterpret_cast<char *>(machine->texts.data[made - 1].bytes.data);
                if (code == core::strings_function_t::to_upper || code == core::strings_function_t::to_lower)
                {
                    core::change_case(text, upper, out);
                }
                else if (code == core::strings_function_t::repeat)
                {
                    core::write_repeat(text, static_cast<uint64_t>(count), out);
                }
                else if (code == core::strings_function_t::join)
                {
                    core::write_join(parts, separator, out);
                }
                else
                {
                    core::write_pad(text, pad, code == core::strings_function_t::pad_left, out);
                }
            }
            _store_text(machine, target.bytes, made);
            *target.written = 1;
            return true;
        }

        // ---- the host's functions (plans/007-boundary 02 B9) --------------------------------------------------------

        // A value of `type`, a scalar's or a record's, read from its leaves into the bytes at `to`, each string, array
        // and map made anew and counted once. It recurses as deep as its type nests, which `RECORD_DEPTH_MAXIMUM`
        // bounds, since a host's type is made of types declared before it. False when refused.
        static bool _import(_machine_t *machine, uint32_t type, uint8_t *to, host_caller::reading_t *from)
        {
            if (type < bytecode::TYPE_COUNT)
            {
                uint64_t bits = host_caller::next(from);
                memcpy(to, &bits, bytecode::scalar_layout(static_cast<bytecode::type_t>(type)).size);
                return true;
            }
            uint32_t record = type - bytecode::RECORD_BASE;
            const bytecode::record_t row = bytecode::record(machine->program, record);
            switch (row.kind)
            {
            case bytecode::record_kind_t::string:
            {
                core::string_view_t text = host_caller::text_at(*from, host_caller::next(from));
                uint64_t word = text.length == 0 ? 0 : _new_text(machine, text.length);
                if (word != 0)
                {
                    memcpy(machine->texts.data[word - 1].bytes.data, text.data, text.length);
                }
                memcpy(to, &word, sizeof(word));
                return word != 0 || text.length == 0;
            }
            case bytecode::record_kind_t::array:
            {
                uint32_t count = 0;
                host_caller::reading_t elements = host_caller::elements_at(*from, host_caller::next(from), &count);
                uint32_t element = row.fields.data[0];
                uint64_t stride = _stride_of(machine, element);
                uint64_t word = count == 0 ? 0 : _new_array(machine, element, count, count);
                memcpy(to, &word, sizeof(word));
                core::array_t<uint8_t> bytes = {.allocator = machine->texts.allocator}; // the tables may move as parts are made
                bool kept = (word != 0 || count == 0) && core::resize(&bytes, static_cast<uint32_t>(stride));
                for (uint32_t index = 0; index < count && kept; index++)
                {
                    memset(bytes.data, 0, bytes.count);
                    kept = _import(machine, element, bytes.data, &elements);
                    memcpy(machine->arrays.data[word - 1].bytes.data + index * stride, bytes.data, bytes.count);
                }
                core::destroy(&bytes);
                return kept;
            }
            case bytecode::record_kind_t::map:
            {
                uint32_t count = 0;
                host_caller::reading_t entries = host_caller::elements_at(*from, host_caller::next(from), &count);
                uint32_t key = row.fields.data[0];
                uint32_t value = row.fields.data[1];
                uint64_t word = 0;
                core::array_t<uint8_t> entry = {.allocator = machine->texts.allocator};
                uint64_t key_size = _stride_of(machine, key);
                uint64_t entry_size = key_size + _stride_of(machine, value);
                bool kept = core::resize(&entry, static_cast<uint32_t>(entry_size));
                for (uint32_t index = 0; index < count && kept; index++)
                {
                    // As an insertion of a new key, its room grown as one's is (AQ255).
                    memset(entry.data, 0, entry.count);
                    kept = _import(machine, key, entry.data, &entries) && _import(machine, value, entry.data + key_size, &entries);
                    bool limited = false;
                    _map_t *own = kept ? _own_map(machine, reinterpret_cast<uint8_t *>(&word), key, value, true, &limited) : nullptr;
                    kept = own != nullptr && core::resize(&own->bytes, static_cast<uint32_t>(own->bytes.count + entry_size)) && core::push(&own->dead, uint8_t{0});
                    if (kept)
                    {
                        memcpy(_entry_of(machine, own, own->used), entry.data, entry.count);
                        own->used++;
                        own->length++;
                    }
                }
                core::destroy(&entry);
                memcpy(to, &word, sizeof(word));
                return kept;
            }
            case bytecode::record_kind_t::enumeration:
            {
                uint32_t tag = static_cast<uint32_t>(host_caller::next(from));
                memcpy(to, &tag, sizeof(tag));
                bool kept = true;
                for (uint32_t field = 0; field < row.fields.count && kept; field++)
                {
                    // Every case's leaves stand there, all but its own zero, whose bytes are the union's.
                    uint32_t payload = 0;
                    uint64_t place = _field_place(machine, record, field, &payload);
                    alignas(16) uint8_t passed[16] = {};
                    core::array_t<uint8_t> other = {.allocator = machine->texts.allocator};
                    uint64_t size = _stride_of(machine, payload);
                    bool own = field == tag;
                    kept = own || size <= sizeof(passed) || core::resize(&other, static_cast<uint32_t>(size));
                    kept = kept && _import(machine, payload, own ? to + place : size <= sizeof(passed) ? passed : other.data, from);
                    core::destroy(&other);
                }
                return kept;
            }
            case bytecode::record_kind_t::optional:
            {
                bool kept = _import(machine, row.fields.data[0], to, from);
                to[_presence_of(machine, record)] = static_cast<uint8_t>(host_caller::next(from));
                return kept;
            }
            case bytecode::record_kind_t::structure:
            case bytecode::record_kind_t::fixed:
            case bytecode::record_kind_t::vector:
            case bytecode::record_kind_t::quaternion:
            case bytecode::record_kind_t::matrix:
            {
                bool kept = true;
                for (uint32_t field = 0; field < _field_count(machine, record) && kept; field++)
                {
                    uint32_t part = 0;
                    uint64_t place = _field_place(machine, record, field, &part);
                    kept = _import(machine, part, to + place, from);
                }
                return kept;
            }
            case bytecode::record_kind_t::span:
            case bytecode::record_kind_t::function:
            case bytecode::record_kind_t::interface:
                break;
            }
            return false; // no type a host's value holds
        }

        // The value at `at` of a call's place written over by `value`, what it held released.
        static bool _import_over(_machine_t *machine, uint32_t type, uint8_t *at, const host_caller::value_t *value)
        {
            core::array_t<uint8_t> made = {.allocator = machine->texts.allocator};
            uint64_t size = _stride_of(machine, type);
            host_caller::reading_t from = host_caller::reading(value);
            bool kept = core::resize(&made, static_cast<uint32_t>(size));
            if (kept)
            {
                memcpy(made.data, at, made.count); // a declared struct's unnamed bytes stay
                kept = _import(machine, type, made.data, &from) && _count_part(machine, type, at, _counting_t::release);
                memcpy(at, made.data, made.count);
            }
            core::destroy(&made);
            return kept;
        }

        // A call of the host's function the row at `at` names (R17's rules for its arguments, as a call's): each
        // argument given to the caller as its leaves, and what comes back written where the VM writes it. False when
        // refused.
        static bool _host_call(_machine_t *machine, outcome_t *outcome, const _frame_t &frame, uint64_t *registers, uint8_t *shadows, const instruction_t &instruction, uint32_t at, const limits_t &limits)
        {
            const host_caller::caller_t *host = limits.host;
            const bytecode::program_t *program = machine->program;
            const allocator_t *allocator = machine->texts.allocator;
            const bytecode::host_function_t called = bytecode::host_function(program, instruction.word);
            const bytecode::signature_t taken = bytecode::signature(program, called.signature);
            uint32_t scalars = taken.results.count - taken.write_back_count;
            uint32_t values = called.forms.count;
            uint32_t records = 0;
            for (uint32_t slot = 0; slot < taken.slots.count; slot++)
            {
                records += taken.slots.data[slot].kind == bytecode::slot_kind_t::result ? 1 : 0;
            }
            uint32_t parameters = taken.parameters.count - records;
            if (!_assumed(machine, assumption_t::calls, host != nullptr && values <= host_caller::VALUES_MAXIMUM))
            {
                return true;
            }
            host_caller::value_t passed[host_caller::VALUES_MAXIMUM] = {};
            _referred_t places[host_caller::VALUES_MAXIMUM] = {}; // each record's
            uint32_t spans[host_caller::VALUES_MAXIMUM] = {};     // and a span's entry, 1 past it
            bool held = true;
            bool kept = true;
            core::clear(&machine->taken);
            uint32_t slot = 0;
            uint32_t record_result = parameters;
            for (uint32_t index = 0; index < values; index++)
            {
                passed[index] = {.leaves = {.allocator = allocator}, .text = {.allocator = allocator}, .elements = {.allocator = allocator}};
            }
            for (uint32_t index = 0; index < values && held && kept; index++)
            {
                bool result = index >= parameters;
                uint32_t type = bytecode::form_type(program, called.forms.data[index]);
                if (type < bytecode::TYPE_COUNT)
                {
                    kept = core::push(&passed[index].leaves, result ? uint64_t{0} : registers[instruction.a + index]);
                    continue;
                }
                uint32_t window = instruction.a + (result ? record_result++ : index);
                bool writes = result || taken.modes.data[index] == bytecode::parameter_mode_t::mutable_reference;
                uint32_t record = taken.slots.data[slot++].record;
                uint8_t shadow = shadows[window];
                _referred_t &referred = places[index];
                held = _assumed(machine, assumption_t::memory, _is_reference(shadow) && (!writes || shadow == _MUTABLE) && _resolve(machine, registers[window], &referred) && referred.record == record &&
                                                                   (result || *referred.written != 0) && !(result && referred.field));
                bool span = held && bytecode::record(program, record).kind == bytecode::record_kind_t::span;
                if (span)
                {
                    uint32_t made = 0;
                    const uint8_t *viewed = nullptr;
                    held = _assumed(machine, assumption_t::memory, !referred.scalar_element && _span_entry(machine, referred, &made) && (!writes || machine->spans.data[made].writable)) &&
                           _assumed(machine, assumption_t::memory, _span_bytes(machine, machine->spans.data[made], &viewed));
                    spans[index] = made + 1;
                    // What it views as an array gives its elements: their leaves together, after each one's own
                    // arrays'.
                    uint32_t element = bytecode::record(program, record).fields.data[0];
                    uint32_t length = held ? machine->spans.data[made].length : 0;
                    core::array_t<uint64_t> gathered = {.allocator = allocator};
                    for (uint32_t which = 0; which < length && kept; which++)
                    {
                        const uint8_t *from = viewed + which * _stride_of(machine, element);
                        kept = element < bytecode::TYPE_COUNT ? core::push(&gathered, _field_bits(from, element))
                                                              : _leaves_of(machine, element - bytecode::RECORD_BASE, from, &gathered, &passed[index].text, &passed[index].elements);
                    }
                    kept = kept && core::push(&passed[index].leaves, uint64_t{passed[index].elements.count} << 32 | length);
                    for (uint32_t leaf = 0; leaf < gathered.count && kept; leaf++)
                    {
                        kept = core::push(&passed[index].elements, gathered.data[leaf]);
                    }
                    core::destroy(&gathered);
                    kept = kept && (length == 0 || core::push(&machine->taken, _taken_t{.bytes = viewed, .size = length * _stride_of(machine, element), .writes = writes}));
                    continue;
                }
                if (!held)
                {
                    continue; // broken, not refused
                }
                if (bytecode::record(program, record).kind == bytecode::record_kind_t::function)
                {
                    // Its function, of the signature its type names, and what that captured, a written slot of its own.
                    uint32_t named = 0;
                    uint64_t captures = 0;
                    memcpy(&named, referred.bytes, sizeof(named));
                    memcpy(&captures, referred.bytes + 8, sizeof(captures));
                    _referred_t captured = {};
                    held = captures == 0 || _assumed(machine, assumption_t::memory, _resolve(machine, captures, &captured) && *captured.written != 0);
                    held = held && _assumed(machine, assumption_t::calls, _function_fits(machine, named, bytecode::record(program, record).length, captures == 0 ? UINT32_MAX : captured.record));
                    kept = !held || (core::push(&passed[index].leaves, uint64_t{named}) && (captures == 0 || _leaves_of(machine, captured.record, captured.bytes, &passed[index].leaves, &passed[index].text, &passed[index].elements)));
                    continue;
                }
                kept = core::push(&machine->taken, _taken_t{.bytes = referred.bytes, .size = _record_size(machine, record), .writes = writes}) &&
                       (result || _leaves_of(machine, record, referred.bytes, &passed[index].leaves, &passed[index].text, &passed[index].elements));
            }
            held = held && kept && _assumed(machine, assumption_t::memory, _are_apart(machine));
            bytecode::trap_t trap = bytecode::trap_t::none;
            source::range_t range = {};
            PYCO_SCRIPT_UNUSED(bytecode::debug_range(program, frame.function, at, &range));
            // What crosses is walked leaf by leaf, there and back, which the call's row alone does not pay for.
            uint64_t crossing = 0;
            for (uint32_t index = 0; index < values; index++)
            {
                crossing += sizeof(uint64_t) * (uint64_t{passed[index].leaves.count} + passed[index].elements.count) + passed[index].text.count;
            }
            kept = kept && (!held || _pay(machine, unpaid_class_t::walked, crossing));
            host_caller::standing_t standing = {.depth = machine->frames.count, .recursion_limit = limits.recursion_limit, .deepest = outcome->deepest, .steps = outcome->steps, .step_budget = limits.step_budget};
            kept = kept && (!held || host->call(host->state, frame.function, range, instruction.word, passed, &standing, &trap));
            outcome->steps = standing.steps;
            outcome->deepest = standing.deepest;
            uint32_t scalar = 0;
            uint32_t back = scalars;
            for (uint32_t index = 0; index < values && held && kept && trap == bytecode::trap_t::none; index++)
            {
                bool result = index >= parameters;
                bool writes = result || taken.modes.data[index] == bytecode::parameter_mode_t::mutable_reference;
                uint32_t type = bytecode::form_type(program, called.forms.data[index]);
                if (type >= bytecode::TYPE_COUNT && spans[index] == 0 && writes)
                {
                    // Found again, since what was made may have moved what it names.
                    uint32_t window = instruction.a + index;
                    if (result)
                    {
                        window = instruction.a + parameters;
                        for (uint32_t before = parameters; before < index; before++)
                        {
                            window += bytecode::form_type(program, called.forms.data[before]) >= bytecode::TYPE_COUNT ? 1 : 0;
                        }
                    }
                    _referred_t referred = {};
                    kept = _resolve(machine, registers[window], &referred) && _import_over(machine, type, referred.bytes, &passed[index]);
                    *referred.written = 1;
                }
                else if (spans[index] != 0 && writes)
                {
                    uint32_t element = bytecode::record(program, type - bytecode::RECORD_BASE).fields.data[0];
                    uint32_t count = 0;
                    host_caller::reading_t whole = host_caller::reading(&passed[index]);
                    host_caller::reading_t elements = host_caller::elements_at(whole, whole.leaves[0], &count);
                    core::array_t<uint8_t> made = {.allocator = allocator};
                    kept = core::resize(&made, static_cast<uint32_t>(_stride_of(machine, element)));
                    for (uint32_t which = 0; which < count && kept; which++)
                    {
                        const uint8_t *viewed = nullptr;
                        kept = _span_bytes(machine, machine->spans.data[spans[index] - 1], &viewed);
                        memcpy(made.data, viewed + which * uint64_t{made.count}, made.count);
                        kept = kept && _import(machine, element, made.data, &elements) && _span_bytes(machine, machine->spans.data[spans[index] - 1], &viewed);
                        uint8_t *to = const_cast<uint8_t *>(viewed) + which * uint64_t{made.count};
                        kept = kept && _count_part(machine, element, to, _counting_t::release);
                        memcpy(to, made.data, made.count);
                    }
                    core::destroy(&made);
                }
            }
            // The registers last, since a result stands where an argument did; the window's others are the call's.
            const bytecode::function_t running = bytecode::function(program, frame.function);
            for (uint32_t clobbered = instruction.a; clobbered < running.frame_size && held && kept && trap == bytecode::trap_t::none; clobbered++)
            {
                registers[clobbered] = 0;
                shadows[clobbered] = 0;
            }
            for (uint32_t index = parameters; index < values && held && kept && trap == bytecode::trap_t::none; index++)
            {
                if (bytecode::form_type(program, called.forms.data[index]) < bytecode::TYPE_COUNT)
                {
                    uint32_t to = instruction.a + scalar++;
                    registers[to] = passed[index].leaves.data[0];
                    shadows[to] = _shadow_of(bytecode::type_set(taken.results.data[to - instruction.a]));
                }
            }
            for (uint32_t index = 0; index < parameters && held && kept && trap == bytecode::trap_t::none; index++)
            {
                if (taken.modes.data[index] == bytecode::parameter_mode_t::mutable_reference && taken.parameters.data[index] != bytecode::type_t::address)
                {
                    uint32_t to = instruction.a + back++;
                    registers[to] = passed[index].leaves.data[0];
                    shadows[to] = _shadow_of(bytecode::type_set(taken.results.data[to - instruction.a]));
                }
            }
            for (uint32_t index = 0; index < values; index++)
            {
                host_caller::destroy(&passed[index]);
            }
            if (trap != bytecode::trap_t::none)
            {
                _trapped(machine, outcome, trap, frame.function, at, false);
            }
            return kept;
        }

        ran_t run(const bytecode::program_t *program, uint32_t function, core::view_t<const uint64_t> arguments, const limits_t &limits, outcome_t *outcome, mode_t mode)
        {
            const allocator_t *allocator = outcome->allocator;
            *outcome = {.allocator = allocator,
                        .trap = bytecode::trap_t::none,
                        .range = {},
                        .function = function,
                        .offset = 0,
                        .results = {.allocator = allocator},
                        .types = {.allocator = allocator},
                        .steps = 0,
                        .deepest = 0,
                        .broken = assumption_t::none,
                        .areas = {.allocator = allocator},
                        .area_records = {.allocator = allocator},
                        .area_leaves = {.allocator = allocator},
                        .area_leaf_first = {.allocator = allocator},
                        .text = {.allocator = allocator},
                        .elements = {.allocator = allocator},
                        .message = {.allocator = allocator},
                        .has_message = false,
                        .unpaid_bytes = 0,
                        .unpaid_by_class = {}};
            _machine_t machine = {.program = program,
                                  .frames = {.allocator = allocator},
                                  .registers = {.allocator = allocator},
                                  .shadows = {.allocator = allocator},
                                  .starts = {.allocator = allocator},
                                  .code = nullptr,
                                  .broken = assumption_t::none,
                                  .layouts = {.allocator = allocator},
                                  .payload_enumerations = {.allocator = allocator},
                                  .payload_cases = {.allocator = allocator},
                                  .offsets = {.allocator = allocator},
                                  .field_first = {.allocator = allocator},
                                  .memory = {.allocator = allocator},
                                  .written = {.allocator = allocator},
                                  .result_references = {.allocator = allocator},
                                  .expanded = {.allocator = allocator},
                                  .places = {.allocator = allocator},
                                  .place_first = {.allocator = allocator},
                                  .place_filled = {.allocator = allocator},
                                  .elements = {.allocator = allocator},
                                  .element_index = {.allocator = allocator, .seed = 0},
                                  .spans = {.allocator = allocator},
                                  .span_index = {.allocator = allocator, .seed = 0},
                                  .span_consumed = {.allocator = allocator},
                                  .taken = {.allocator = allocator},
                                  .always_written = 1,
                                  .nothing = {},
                                  .areas = {.allocator = allocator},
                                  .area_list = {.allocator = allocator},
                                  .fields = {.allocator = allocator},
                                  .walk = {},
                                  .walk_count = 0,
                                  .serials = 1,
                                  .texts = {.allocator = allocator},
                                  .free_texts = {.allocator = allocator},
                                  .counted = {.allocator = allocator},
                                  .counted_bytes = {.allocator = allocator},
                                  .arrays = {.allocator = allocator},
                                  .free_arrays = {.allocator = allocator},
                                  .maps = {.allocator = allocator},
                                  .free_maps = {.allocator = allocator},
                                  .release_queue = 0,
                                  .map_release_queue = 0,
                                  .blocks = {.allocator = allocator},
                                  .free_blocks = {.allocator = allocator},
                                  .block_release_queue = 0,
                                  .receivers = {.allocator = allocator},
                                  .receiver_index = {.allocator = allocator, .seed = 0},
                                  .releasing = false,
                                  .steps = &outcome->steps,
                                  .step_budget = limits.step_budget,
                                  .exhausted = false,
                                  .unpaid_bytes = &outcome->unpaid_bytes,
                                  .unpaid_by_class = outcome->unpaid_by_class,
                                  .unpaid = limits.unpaid,
                                  .unpaid_limit = limits.unpaid_limit,
                                  .unpaid_spent = false, .ended = false};
            ran_t ran = ran_t::ran;
            const bytecode::function_t entry = bytecode::function(program, function);
            bool refused = !_mark_starts(&machine) || !_lay_out(&machine) ||
                           (machine.broken == assumption_t::none && (!_prepare_texts(&machine) || !_hold_texts(&machine) || !_prepare_arrays(&machine) || !_prepare_maps(&machine)));
            // The host's call of the entry counts one level, then one step (06 R5), as the IR interpreter does.
            if (refused)
            {
                ran = ran_t::refused;
            }
            else if (machine.broken != assumption_t::none || !_function_holds(&machine, entry) || !_assumed(&machine, assumption_t::calls, arguments.count == entry.parameters.count) || !_slots_hold(&machine, entry))
            {
                ran = ran_t::malformed;
            }
            else if (limits.recursion_limit < 1)
            {
                _trapped(&machine, outcome, bytecode::trap_t::stack_overflow, function, 0, true);
            }
            else if (limits.step_budget < 1)
            {
                _trapped(&machine, outcome, bytecode::trap_t::budget_exhausted, function, 0, true);
            }
            else if (!_hold(&machine, 0, entry.frame_size) || !core::resize(&machine.memory, entry.memory_size) || !core::resize(&machine.written, entry.slots.count) ||
                     !core::push(&machine.frames, _frame_t{.function = function, .base = 0, .at = 0, .call = 0, .since = 0, .serial = machine.serials++, .memory_first = 0, .slot_first = 0, .result_first = 0, .result_count = 0, .field_first = 0,
                                                .consumed_first = 0}))
            {
                ran = ran_t::refused;
            }
            if (ran == ran_t::ran && machine.frames.count == 1)
            {
                memset(machine.memory.data, 0, machine.memory.count);
                memset(machine.written.data, 0, machine.written.count);
                _written_at_entry(&machine, 0, entry);
            }
            // A struct parameter of the entry a zeroed struct of the evaluator's own, written; a struct result an area
            // the run writes, unwritten until it does (R5, R10).
            uint32_t struct_parameters = 0;
            for (uint32_t index = 0; index < entry.slots.count && ran == ran_t::ran && machine.broken == assumption_t::none; index++)
            {
                struct_parameters += entry.slots.data[index].kind == bytecode::slot_kind_t::parameter ? 1 : 0;
            }
            uint32_t addresses = 0;
            for (uint32_t index = 0; ran == ran_t::ran && outcome->trap == bytecode::trap_t::none && machine.broken == assumption_t::none && index < arguments.count; index++)
            {
                bytecode::type_t type = entry.parameters.data[index];
                if (type != bytecode::type_t::address)
                {
                    machine.registers.data[index] = arguments.data[index];
                    machine.shadows.data[index] = _shadow_of(bytecode::type_set(type));
                    continue;
                }
                bool result = addresses >= struct_parameters;
                uint32_t slot = result ? _slot_of(entry, bytecode::slot_kind_t::result, addresses - struct_parameters) : _slot_of(entry, bytecode::slot_kind_t::parameter, addresses);
                addresses++;
                if (!_assumed(&machine, assumption_t::memory, slot != UINT32_MAX))
                {
                    break;
                }
                uint32_t record = entry.slots.data[slot].record;
                uint32_t first = (machine.areas.count + 7) & ~7u;
                uint64_t end = uint64_t(first) + _record_size(&machine, record);
                if (end > UINT32_MAX || !core::resize(&machine.areas, static_cast<uint32_t>(end)) || !core::push(&machine.area_list, _area_t{.record = record, .first = first, .written = static_cast<uint8_t>(result ? 0 : 1), .result = result}))
                {
                    ran = ran_t::refused;
                    break;
                }
                memset(machine.areas.data + first, 0, static_cast<size_t>(end - first));
                machine.registers.data[index] = machine.area_list.count - 1; // serial 0: the entry caller's
                bool writable = result || (index < entry.modes.count && entry.modes.data[index] == bytecode::parameter_mode_t::mutable_reference);
                machine.shadows.data[index] = writable ? _MUTABLE : _READ_ONLY;
                if (result && !core::push(&machine.result_references, machine.registers.data[index]))
                {
                    ran = ran_t::refused;
                    break;
                }
            }
            if (ran == ran_t::ran && machine.frames.count == 1)
            {
                machine.frames.data[0].result_count = machine.result_references.count;
            }
            outcome->steps = 1;
            outcome->deepest = 1;
            while (ran == ran_t::ran && outcome->trap == bytecode::trap_t::none && machine.frames.count > 0 && machine.broken == assumption_t::none)
            {
                _frame_t *frame = &machine.frames.data[machine.frames.count - 1];
                const bytecode::function_t running = bytecode::function(program, frame->function);
                instruction_t instruction = {};
                uint32_t words = 0;
                uint32_t at = frame->at;
                // Past the code's end is falling off it (R1's 3); a word no row has is decoding's (R1's 2).
                if (!_assumed(&machine, assumption_t::falls_off, at < running.code.count) || !_assumed(&machine, assumption_t::decoding, bytecode::decode(running.code.data, running.code.count, at, &instruction, &words)) ||
                    !_assumed(&machine, assumption_t::registers, _in_frame(instruction, running.frame_size)))
                {
                    break;
                }
                // A frame runs at most its code's words of instructions between steps and calls (R1's 11).
                if (!_assumed(&machine, assumption_t::counts, ++frame->since <= running.code.count))
                {
                    break;
                }
                frame->at = at + words;
                uint64_t *registers = machine.registers.data + frame->base;
                uint8_t *shadows = machine.shadows.data + frame->base;
                const bytecode::opcode_info_t &info = bytecode::opcode_info(instruction.opcode);
                bool loads = info.format == format_t::a_type_immediate || info.format == format_t::a_type_constant;
                bool known = !loads || _assumed(&machine, assumption_t::operands, instruction.b < bytecode::TYPE_COUNT && (info.format == format_t::a_type_immediate || instruction.word < running.constants.count));
                // A narrow row's type, one of the row's, and no bit past its fields (008/01 L1).
                if (bytecode::is_narrow(info.format))
                {
                    const uint8_t named = bytecode::narrow_type_of(instruction);
                    known = _assumed(&machine, assumption_t::operands, named < bytecode::TYPE_COUNT && bytecode::in_class(info.operands, static_cast<bytecode::type_t>(named)) && (instruction.word & ~bytecode::narrow_bits(info.format)) == 0);
                }
                // A call's callee and counts, and a return's count, before what they read: R1's 8 before its 9.
                bool callee_known = info.format != format_t::call || _assumed(&machine, assumption_t::calls, instruction.word < bytecode::function_count(program));
                // A call through a function value's signature and counts (006/01 R1, R3); its callee is its value's.
                if (info.format == format_t::call_function)
                {
                    uint32_t named = bytecode::signature_of(instruction);
                    callee_known = _assumed(&machine, assumption_t::calls, named < bytecode::signature_count(program) && bytecode::signature(program, named).parameters.count == instruction.b &&
                                                                               bytecode::signature(program, named).results.count == instruction.c);
                }
                // A member call's signature and counts, the receiver counted (006/02 R6); its callee is its table's.
                if (info.format == format_t::member_call)
                {
                    uint32_t named = bytecode::member_signature_of(instruction);
                    callee_known = _assumed(&machine, assumption_t::calls, instruction.b >= 1 && named < bytecode::signature_count(program) && bytecode::signature(program, named).parameters.count + 1 == instruction.b &&
                                                                               bytecode::signature(program, named).results.count == instruction.c);
                }
                // A host's function's row, and its signature's counts (007-boundary 02 B2).
                if (info.format == format_t::host_call)
                {
                    bool named = instruction.word < bytecode::host_function_count(program) && bytecode::host_function(program, instruction.word).signature < bytecode::signature_count(program);
                    const bytecode::signature_t taken = named ? bytecode::signature(program, bytecode::host_function(program, instruction.word).signature) : bytecode::signature_t{};
                    callee_known = _assumed(&machine, assumption_t::calls, named && taken.parameters.count == instruction.b && taken.results.count == instruction.c);
                }
                if (callee_known && info.format == format_t::call)
                {
                    const bytecode::function_t callee = bytecode::function(program, instruction.word);
                    callee_known = _function_holds(&machine, callee) && _assumed(&machine, assumption_t::calls, callee.parameters.count == instruction.b && callee.results.count == instruction.c);
                }
                bool returns = info.format != format_t::return_values || _assumed(&machine, assumption_t::calls, instruction.b == running.results.count);
                if (!known || !callee_known || !returns || !_reads_hold(&machine, shadows, instruction, running))
                {
                    break;
                }
                if (_is_span_row(instruction.opcode))
                {
                    ran = _span_row(&machine, outcome, frame, registers, shadows, instruction, at) ? ran : ran_t::refused;
                    continue;
                }
                switch (info.format)
                {
                case format_t::abc:
                case format_t::abc_count:
                case format_t::abcd:
                case format_t::ab:
                case format_t::ab_immediate:
                case format_t::math_call:
                case format_t::integer_division:
                case format_t::narrow_abc:
                case format_t::narrow_abc_count:
                case format_t::narrow_ab:
                case format_t::narrow_ab_immediate:
                {
                    if (info.format == format_t::ab_immediate || info.format == format_t::narrow_ab_immediate)
                    {
                        const bool narrow = info.format == format_t::narrow_ab_immediate;
                        bytecode::type_t type = narrow ? static_cast<bytecode::type_t>(bytecode::narrow_type_of(instruction)) : static_cast<bytecode::type_t>(static_cast<uint32_t>(info.result) - 1);
                        if (!_assumed(&machine, assumption_t::immediates, bytecode::takes_immediate(instruction.opcode, instruction.word) && bytecode::is_canonical(type, narrow ? bytecode::narrow_immediate(type, instruction.word) : bytecode::extend(type, instruction.word))))
                        {
                            break;
                        }
                    }
                    if (instruction.opcode == opcode_t::move)
                    {
                        if (_is_reference(shadows[instruction.b]))
                        {
                            registers[instruction.a] = registers[instruction.b];
                            shadows[instruction.a] = shadows[instruction.b];
                            break;
                        }
                        PYCO_SCRIPT_UNUSED(_write(&machine, registers, shadows, instruction, registers[instruction.b]));
                        break;
                    }
                    uint64_t result = 0;
                    core::scalar_trap_t trap = _evaluate(registers, instruction, &result);
                    if (trap != core::scalar_trap_t::none)
                    {
                        _trapped(&machine, outcome, bytecode::trap_of(trap), frame->function, at, false);
                        break;
                    }
                    PYCO_SCRIPT_UNUSED(_write(&machine, registers, shadows, instruction, result));
                    break;
                }
                case format_t::a_type_immediate:
                case format_t::a_type_constant:
                {
                    bytecode::type_t type = static_cast<bytecode::type_t>(instruction.b);
                    uint64_t bits = info.format == format_t::a_type_immediate ? bytecode::extend(type, instruction.word) : running.constants.data[instruction.word];
                    if (!_assumed(&machine, assumption_t::immediates, bytecode::is_canonical(type, bits)))
                    {
                        break;
                    }
                    PYCO_SCRIPT_UNUSED(_write(&machine, registers, shadows, instruction, bits));
                    break;
                }
                case format_t::branch_registers:
                case format_t::branch_registers_unless:
                case format_t::branch_short:
                case format_t::branch_bool:
                case format_t::branch_bool_unless:
                {
                    uint64_t holds = 0;
                    if (info.format == format_t::branch_bool || info.format == format_t::branch_bool_unless)
                    {
                        holds = registers[instruction.a] != 0 ? 1 : 0;
                    }
                    else
                    {
                        PYCO_SCRIPT_UNUSED(_evaluate(registers, instruction, &holds)); // a comparison never traps
                    }
                    bool unless = info.format == format_t::branch_registers_unless || info.format == format_t::branch_bool_unless;
                    if ((holds != 0) != unless)
                    {
                        PYCO_SCRIPT_UNUSED(_jump(&machine, frame, running, at, words, instruction.word));
                    }
                    break;
                }
                case format_t::round_registers:
                case format_t::round_short:
                case format_t::round_array:
                {
                    // A loop's round (plans/008-speed 01 C1): the counter one more, and, where that is below its end,
                    // the `step` at the target spent, where a refusal traps, and gone past. What the counter then holds
                    // is wrapped, which the largest int's one more, below no end, alone is (04 U12).
                    // Its end: its immediate, its register's, or the length of the array it goes over, whose next
                    // element the row after the `step` takes (04 E), which this machine runs as it stands.
                    uint32_t walked = 0;
                    if (info.format == format_t::round_array && !_walked_length(&machine, registers, shadows, instruction, &walked))
                    {
                        break;
                    }
                    const int64_t counted = static_cast<int64_t>(static_cast<int32_t>(static_cast<uint32_t>(registers[instruction.a]))) + 1;
                    if (!_write(&machine, registers, shadows, instruction, static_cast<uint64_t>(static_cast<int64_t>(static_cast<int32_t>(static_cast<uint32_t>(counted))))))
                    {
                        break;
                    }
                    const int32_t end = static_cast<int32_t>(info.format == format_t::round_array ? walked : info.format == format_t::round_short ? static_cast<uint32_t>(bytecode::short_immediate(instruction)) : static_cast<uint32_t>(registers[instruction.b]));
                    // Out of the loop it is an int32 that may have wrapped, whatever it was in it (04 U13).
                    shadows[instruction.a] = counted >= end ? _shadow_of(bytecode::type_set_t::int32) : shadows[instruction.a];
                    if (counted >= end || !_jump(&machine, frame, running, at, words, instruction.word))
                    {
                        break;
                    }
                    const uint32_t step = frame->at;
                    if (!_assumed(&machine, assumption_t::targets, (running.code.data[step] & 0xFF) == bytecode::CODE<opcode_t::step>))
                    {
                        break;
                    }
                    if (info.format == format_t::round_array &&
                        !_assumed(&machine, assumption_t::targets, step + 2 < running.code.count && bytecode::takes_element(instruction.opcode, running.code.data[step + 1], running.code.data[step + 2], instruction.a, instruction.b)))
                    {
                        break;
                    }
                    frame->since = 0;
                    if (++outcome->steps > limits.step_budget)
                    {
                        _trapped(&machine, outcome, bytecode::trap_t::budget_exhausted, frame->function, step, false);
                        break;
                    }
                    frame->at = step + 1;
                    break;
                }
                case format_t::jump:
                    PYCO_SCRIPT_UNUSED(_jump(&machine, frame, running, at, words, instruction.word));
                    break;
                case format_t::switch_table:
                {
                    if (!_assumed(&machine, assumption_t::operands, instruction.word < running.table_count))
                    {
                        break;
                    }
                    bytecode::table_t table = bytecode::table(program, frame->function, instruction.word);
                    if (!_assumed(&machine, assumption_t::structure, _inside(&machine, table.offsets, uint64_t(table.count) * sizeof(int32_t))))
                    {
                        break;
                    }
                    uint64_t index = registers[instruction.a] - table.low;
                    int32_t offset = index < table.count ? table.offsets[index] : table.default_offset;
                    PYCO_SCRIPT_UNUSED(_jump(&machine, frame, running, at, words, static_cast<uint32_t>(offset)));
                    break;
                }
                case format_t::host_call:
                    ran = _host_call(&machine, outcome, *frame, registers, shadows, instruction, at, limits) ? ran : ran_t::refused;
                    break;
                case format_t::call:
                case format_t::call_function:
                case format_t::member_call:
                {
                    // A member call's interface slot first (006/02 R4, R6): a live reference, mutable for a `mutable`
                    // member, to a slot of an interface's record whose member the row names has the row's signature and
                    // `mutable` bit; its table word 0 traps `empty_interface`, no call made and no step counted.
                    uint32_t member_callee = UINT32_MAX;
                    uint64_t member_block = 0;
                    _referred_t interface_slot = {};
                    if (info.format == format_t::member_call)
                    {
                        bool writes_receiver = instruction.opcode == opcode_t::member_call_mutable;
                        uint8_t shadow = shadows[instruction.d];
                        // A program constant's slot too, whose table word is always 0 (006/05 R16). A `mutable` member
                        // writes through a mutable reference.
                        bool slot_held = _is_reference(shadow) && (!writes_receiver || shadow == _MUTABLE) && _resolve(&machine, registers[instruction.d], &interface_slot) &&
                                         *interface_slot.written != 0 && interface_slot.record < bytecode::record_count(program) &&
                                         bytecode::record(program, interface_slot.record).kind == bytecode::record_kind_t::interface;
                        core::view_t<const uint32_t> members = slot_held ? bytecode::record(program, interface_slot.record).fields : core::view_t<const uint32_t>{};
                        uint32_t which = bytecode::member_of(instruction);
                        bool named = which < members.count && (members.data[which] & ~bytecode::MEMBER_MUTABLE) == bytecode::member_signature_of(instruction) &&
                                     ((members.data[which] & bytecode::MEMBER_MUTABLE) != 0) == writes_receiver;
                        if (!_assumed(&machine, assumption_t::calls, slot_held && named))
                        {
                            break;
                        }
                        uint64_t slot_words[2] = {};
                        memcpy(slot_words, interface_slot.bytes, sizeof(slot_words));
                        if (slot_words[1] == 0)
                        {
                            _trapped(&machine, outcome, bytecode::trap_t::empty_interface, frame->function, at, false);
                            break;
                        }
                        _block_t *block = nullptr;
                        bool table_held = slot_words[1] - 1 < bytecode::method_table_count(program) && bytecode::method_table(program, static_cast<uint32_t>(slot_words[1] - 1)).interface == interface_slot.record &&
                                          _block_of(&machine, slot_words[0], &block) && block != nullptr && block->held == bytecode::method_table(program, static_cast<uint32_t>(slot_words[1] - 1)).held;
                        if (!_assumed(&machine, assumption_t::memory, table_held))
                        {
                            break;
                        }
                        member_callee = bytecode::method_table(program, static_cast<uint32_t>(slot_words[1] - 1)).functions.data[which];
                        member_block = slot_words[0];
                    }
                    // The depth first: a call not made is no step.
                    if (machine.frames.count + 1 > limits.recursion_limit)
                    {
                        _trapped(&machine, outcome, bytecode::trap_t::stack_overflow, frame->function, at, false);
                        break;
                    }
                    if (++outcome->steps > limits.step_budget)
                    {
                        _trapped(&machine, outcome, bytecode::trap_t::budget_exhausted, frame->function, at, false);
                        break;
                    }
                    // A `mutable` member's block made its own (R6): one another slot holds too copied, its held value's
                    // counts retained, the copy's count 1, the old one's lowered, the slot's block word the copy's.
                    if (info.format == format_t::member_call && instruction.opcode == opcode_t::member_call_mutable && machine.blocks.data[member_block - 1].count != 1)
                    {
                        uint32_t held_type = machine.blocks.data[member_block - 1].held;
                        uint64_t copy = _new_block(&machine, held_type, machine.blocks.data[member_block - 1].bytes.count);
                        if (copy == 0)
                        {
                            ran = ran_t::refused;
                            break;
                        }
                        _block_t &old = machine.blocks.data[member_block - 1];
                        memcpy(machine.blocks.data[copy - 1].bytes.data, old.bytes.data, old.bytes.count);
                        old.count--;
                        if (held_type >= bytecode::RECORD_BASE && !_count(&machine, held_type - bytecode::RECORD_BASE, machine.blocks.data[copy - 1].bytes.data, _counting_t::retain))
                        {
                            break;
                        }
                        memcpy(interface_slot.bytes, &copy, sizeof(copy));
                        member_block = copy;
                    }
                    // A call through a function value finds its callee in its value, consumed when this frame made it.
                    uint32_t called = info.format == format_t::member_call ? member_callee : instruction.word;
                    bool consumes = false;
                    uint64_t value_reference = 0;
                    if (info.format == format_t::call_function)
                    {
                        // Whether this frame made the value, read before its captures' register, which `d` may be, is
                        // written.
                        consumes = _frame_function_slot(&machine, *frame, registers[instruction.d]);
                        value_reference = registers[instruction.d];
                        if (!_called_value(&machine, registers, shadows, instruction, &called))
                        {
                            break;
                        }
                    }
                    if (!_assumed(&machine, assumption_t::calls, called < bytecode::function_count(program)))
                    {
                        break;
                    }
                    const bytecode::function_t callee = bytecode::function(program, called);
                    if ((info.format == format_t::call_function || info.format == format_t::member_call) && !_function_holds(&machine, callee))
                    {
                        break;
                    }
                    // A member call's receiver into register a (R6): a reference to the block's held value, of the
                    // record the callee's first slot lays out, mutable for a `mutable` member, written, as the VM
                    // writes the held value's address there. Its counts are the member's signature's, the receiver
                    // counted.
                    if (info.format == format_t::member_call)
                    {
                        bytecode::signature_t taken = bytecode::signature(program, bytecode::member_signature_of(instruction));
                        uint32_t receiver_slot = _slot_of(callee, bytecode::slot_kind_t::parameter, 0);
                        bool writes_receiver = instruction.opcode == opcode_t::member_call_mutable;
                        bool fits = callee.parameters.count == instruction.b && callee.results.count == instruction.c && taken.parameters.count + 1 == instruction.b && taken.results.count == instruction.c &&
                                    callee.parameters.count > 0 && callee.parameters.data[0] == bytecode::type_t::address && receiver_slot != UINT32_MAX &&
                                    callee.modes.data[0] == (writes_receiver ? bytecode::parameter_mode_t::mutable_reference : bytecode::parameter_mode_t::reference);
                        if (!_assumed(&machine, assumption_t::calls, fits))
                        {
                            break;
                        }
                        uint32_t record = callee.slots.data[receiver_slot].record;
                        uint64_t key = member_block << 33 | uint64_t{record} << 1 | (writes_receiver ? 1u : 0u);
                        const uint32_t *found = core::find(&machine.receiver_index, key);
                        uint32_t receiver_entry = found ? *found : machine.receivers.count;
                        if (found == nullptr && (!core::push(&machine.receivers, _receiver_t{.block = member_block, .record = record, .writable = writes_receiver}) || !core::insert(&machine.receiver_index, key, receiver_entry)))
                        {
                            ran = ran_t::refused;
                            break;
                        }
                        registers[instruction.a] = uint64_t(_RECEIVER_SERIAL) << 32 | receiver_entry;
                        shadows[instruction.a] = writes_receiver ? _MUTABLE : _READ_ONLY;
                    }
                    uint32_t base = frame->base + instruction.a;
                    frame->since = 0;
                    // Its address arguments (R17): each a live reference to a slot of its parameter's record; mutable
                    // for a `&mutable` parameter and a result; written but for a result's. The callee's register is
                    // then a reference of its parameter's mode, and a result's reference is kept, which its return
                    // finds written.
                    if (!_slots_hold(&machine, callee))
                    {
                        break;
                    }
                    uint32_t callee_structs = 0;
                    for (uint32_t index = 0; index < callee.slots.count; index++)
                    {
                        callee_structs += callee.slots.data[index].kind == bytecode::slot_kind_t::parameter ? 1 : 0;
                    }
                    uint32_t result_first = machine.result_references.count;
                    uint32_t consumed_first = machine.span_consumed.count;
                    if (consumes && !core::push(&machine.span_consumed, value_reference))
                    {
                        ran = ran_t::refused;
                        break;
                    }
                    uint32_t callee_addresses = 0;
                    bool held = true;
                    // The arguments' bytes as they are taken, a span's view's beside its slot's, and a member call's
                    // interface slot, which a `mutable` one's row writes.
                    core::clear(&machine.taken);
                    if (info.format == format_t::member_call &&
                        !core::push(&machine.taken, _taken_t{.bytes = interface_slot.bytes, .size = _stride_of(&machine, bytecode::RECORD_BASE + interface_slot.record), .writes = instruction.opcode == opcode_t::member_call_mutable}))
                    {
                        ran = ran_t::refused;
                        break;
                    }
                    for (uint32_t slot = 0; slot < instruction.b && held; slot++)
                    {
                        if (callee.parameters.data[slot] != bytecode::type_t::address)
                        {
                            continue;
                        }
                        // An inline function's captures, its last parameter, its captures slot (006/01 R17), whose
                        // reference a direct call may pass as any struct reference of its record.
                        bool captured = slot + 1 == callee.parameters.count && _slot_of(callee, bytecode::slot_kind_t::captures, 0) != UINT32_MAX;
                        bool result = !captured && callee_addresses >= callee_structs;
                        uint32_t declared = captured ? _slot_of(callee, bytecode::slot_kind_t::captures, 0)
                                            : result ? _slot_of(callee, bytecode::slot_kind_t::result, callee_addresses - callee_structs)
                                                     : _slot_of(callee, bytecode::slot_kind_t::parameter, callee_addresses);
                        callee_addresses++;
                        bool writes = result || (slot < callee.modes.count && callee.modes.data[slot] == bytecode::parameter_mode_t::mutable_reference);
                        _referred_t referred = {};
                        uint8_t shadow = shadows[instruction.a + slot];
                        // A frame slot's or an area's reference, whole or a field's, or a program constant's, read-only
                        // (006/05 R16).
                        held = _assumed(&machine, assumption_t::memory, declared != UINT32_MAX && (!writes || shadow == _MUTABLE) && _resolve(&machine, registers[instruction.a + slot], &referred) &&
                                                                            referred.record == callee.slots.data[declared].record && (result || *referred.written != 0) && !(result && referred.field));
                        // A span's argument (005/07 R27): a made span's slot, never its scalar element, writable for a
                        // `&mutable` parameter; one of this frame's memory slots is consumed by the call, unmade at its
                        // return. A function value passed on (006/01 R5): one of this frame's memory slots is consumed,
                        // unmade at its return, unless the call through it consumed it already.
                        if (held && bytecode::record(program, referred.record).kind == bytecode::record_kind_t::function && _frame_function_slot(&machine, *frame, registers[instruction.a + slot]) &&
                            !(consumes && registers[instruction.a + slot] == value_reference) && !core::push(&machine.span_consumed, registers[instruction.a + slot]))
                        {
                            ran = ran_t::refused;
                            held = false;
                        }
                        if (held && bytecode::record(program, referred.record).kind == bytecode::record_kind_t::span)
                        {
                            uint32_t made = 0;
                            held = _assumed(&machine, assumption_t::memory, !referred.scalar_element && _span_entry(&machine, referred, &made) && (!writes || machine.spans.data[made].writable));
                            const uint8_t *viewed = nullptr;
                            held = held && _assumed(&machine, assumption_t::memory, _span_bytes(&machine, machine.spans.data[made], &viewed));
                            if (held && machine.spans.data[made].length > 0 && !core::push(&machine.taken, _taken_t{.bytes = viewed, .size = machine.spans.data[made].length * _stride_of(&machine, machine.spans.data[made].element), .writes = writes}))
                            {
                                ran = ran_t::refused;
                                held = false;
                            }
                            if (held && _frame_span_slot(&machine, *frame, registers[instruction.a + slot]) && !core::push(&machine.span_consumed, registers[instruction.a + slot]))
                            {
                                ran = ran_t::refused;
                                held = false;
                            }
                        }
                        if (held)
                        {
                            shadows[instruction.a + slot] = writes ? _MUTABLE : _READ_ONLY;
                            if (!core::push(&machine.taken, _taken_t{.bytes = referred.bytes, .size = _stride_of(&machine, bytecode::RECORD_BASE + referred.record), .writes = writes}) ||
                                (result && !core::push(&machine.result_references, registers[instruction.a + slot])))
                            {
                                ran = ran_t::refused;
                                held = false;
                            }
                        }
                    }
                    if (!held || !_assumed(&machine, assumption_t::memory, _are_apart(&machine)))
                    {
                        break;
                    }
                    // Its arguments are already its first registers; the rest of its frame starts at zero, unwritten.
                    uint32_t count = machine.registers.count;
                    uint32_t memory_first = machine.memory.count;
                    uint32_t slot_first = machine.written.count;
                    if (uint64_t(memory_first) + callee.memory_size > UINT32_MAX || !_hold(&machine, base, callee.frame_size) || !core::resize(&machine.memory, memory_first + callee.memory_size) ||
                        !core::resize(&machine.written, slot_first + callee.slots.count) ||
                        !core::push(&machine.frames, _frame_t{.function = called,
                                                              .base = base,
                                                              .at = 0,
                                                              .call = at,
                                                              .since = 0,
                                                              .serial = machine.serials++,
                                                              .memory_first = memory_first,
                                                              .slot_first = slot_first,
                                                              .result_first = result_first,
                                                              .result_count = machine.result_references.count - result_first,
                                                              .field_first = machine.fields.count,
                                                              .consumed_first = consumed_first}))
                    {
                        ran = ran_t::refused;
                        break;
                    }
                    if (!_pay(&machine, unpaid_class_t::copied, callee.memory_size))
                    {
                        ran = ran_t::refused; // AQ201: the callee's frame memory zeroed
                        break;
                    }
                    memset(machine.memory.data + memory_first, 0, callee.memory_size);
                    memset(machine.written.data + slot_first, 0, callee.slots.count);
                    _written_at_entry(&machine, slot_first, callee);
                    for (uint32_t index = base + callee.parameters.count; index < base + callee.frame_size && index < count; index++)
                    {
                        machine.registers.data[index] = 0;
                        machine.shadows.data[index] = 0;
                    }
                    outcome->deepest = machine.frames.count > outcome->deepest ? machine.frames.count : outcome->deepest;
                    break;
                }
                case format_t::return_values:
                {
                    const _frame_t returning = *frame;
                    // Each struct result written by now (R17), then the frame's memory given back.
                    bool written = true;
                    for (uint32_t index = 0; index < returning.result_count && written; index++)
                    {
                        _referred_t referred = {};
                        written = _resolve(&machine, machine.result_references.data[returning.result_first + index], &referred) && *referred.written != 0;
                    }
                    if (!_assumed(&machine, assumption_t::memory, written))
                    {
                        break;
                    }
                    if (!_pay(&machine, unpaid_class_t::copied, running.memory_size) || !_pay(&machine, unpaid_class_t::counted, _frame_walks(&machine, returning)))
                    {
                        ran = ran_t::refused; // AQ201: the frame's memory walked for its releases; AQ204: its counted leaves
                        break;
                    }
                    if (!_release_frame(&machine, returning))
                    {
                        break;
                    }
                    machine.memory.count = returning.memory_first;
                    machine.written.count = returning.slot_first;
                    machine.result_references.count = returning.result_first;
                    machine.fields.count = returning.field_first;
                    machine.frames.count--;
                    // The spans its call consumed, unmade (R27): their slots' first words zero, the caller's frame
                    // live.
                    for (uint32_t index = returning.consumed_first; index < machine.span_consumed.count; index++)
                    {
                        _referred_t consumed = {};
                        if (_resolve(&machine, machine.span_consumed.data[index], &consumed))
                        {
                            // A function value unmade: its slot unwritten until a make writes it again (006/01 R5).
                            if (bytecode::record(program, consumed.record).kind == bytecode::record_kind_t::function)
                            {
                                *consumed.written = 0;
                                continue;
                            }
                            memset(consumed.bytes, 0, sizeof(uint64_t));
                        }
                    }
                    machine.span_consumed.count = returning.consumed_first;
                    uint64_t *window = machine.registers.data + returning.base;
                    uint8_t *window_shadows = machine.shadows.data + returning.base;
                    if (machine.frames.count == 0)
                    {
                        for (uint32_t index = 0; index < instruction.b && ran == ran_t::ran; index++)
                        {
                            bool kept = core::push(&outcome->results, window[instruction.a + index]) && core::push(&outcome->types, running.results.data[index]);
                            ran = kept ? ran : ran_t::refused;
                        }
                        // The struct results' bytes, each at a multiple of 8, with their records.
                        for (uint32_t index = 0; index < machine.area_list.count && ran == ran_t::ran; index++)
                        {
                            const _area_t &area = machine.area_list.data[index];
                            if (!area.result)
                            {
                                continue;
                            }
                            uint32_t before = outcome->areas.count;
                            uint32_t first = (before + 7) & ~7u;
                            uint64_t size = _record_size(&machine, area.record);
                            bool kept = core::resize(&outcome->areas, static_cast<uint32_t>(first + size)) && core::push(&outcome->area_records, area.record);
                            if (kept)
                            {
                                memset(outcome->areas.data + before, 0, first - before); // the padding between them zero
                                memcpy(outcome->areas.data + first, machine.areas.data + area.first, static_cast<size_t>(size));
                            }
                            kept = kept && core::push(&outcome->area_leaf_first, outcome->area_leaves.count) && _leaves_of(&machine, area.record, machine.areas.data + area.first, &outcome->area_leaves, &outcome->text, &outcome->elements);
                            ran = kept ? ran : ran_t::refused;
                        }
                        break;
                    }
                    // Its values go back to the window's start, in order: the window's start is at or before them.
                    // Every register of the caller's from past them up was the callee's, so unwritten for the caller.
                    for (uint32_t index = 0; index < instruction.b; index++)
                    {
                        window[index] = window[instruction.a + index];
                        window_shadows[index] = _shadow_of(bytecode::type_set(running.results.data[index]));
                    }
                    _frame_t *caller = &machine.frames.data[machine.frames.count - 1];
                    const bytecode::function_t calling = bytecode::function(program, caller->function);
                    uint32_t caller_end = caller->base + calling.frame_size;
                    for (uint32_t index = returning.base + instruction.b; index < caller_end; index++)
                    {
                        machine.shadows.data[index] = 0;
                    }
                    caller->since = 0;
                    break;
                }
                case format_t::step:
                    frame->since = 0;
                    if (++outcome->steps > limits.step_budget)
                    {
                        _trapped(&machine, outcome, bytecode::trap_t::budget_exhausted, frame->function, at, false);
                    }
                    break;
                case format_t::inlined:
                {
                    // Calls whose functions' rows stand here (008/03 T19), one by one as a call each: the level that it
                    // stands at, then its step.
                    if (!_assumed(&machine, assumption_t::calls, instruction.a > 0 && uint64_t{instruction.word} + instruction.a <= running.inlined.count))
                    {
                        break;
                    }
                    frame->since = 0;
                    uint32_t deepest = 0;
                    for (uint32_t call = instruction.word; call < instruction.word + instruction.a && outcome->trap == bytecode::trap_t::none; call++)
                    {
                        const uint32_t level = running.inlined.data[call].level;
                        const uint32_t depth = machine.frames.count + level;
                        deepest = level > deepest ? level : deepest;
                        if (depth > limits.recursion_limit)
                        {
                            _trapped(&machine, outcome, bytecode::trap_t::stack_overflow, frame->function, at, false, call + 1);
                        }
                        else if (++outcome->steps > limits.step_budget)
                        {
                            _trapped(&machine, outcome, bytecode::trap_t::budget_exhausted, frame->function, at, false, call + 1);
                        }
                        else
                        {
                            outcome->deepest = depth > outcome->deepest ? depth : outcome->deepest;
                        }
                    }
                    PYCO_SCRIPT_UNUSED(outcome->trap != bytecode::trap_t::none || _assumed(&machine, assumption_t::calls, deepest == instruction.b));
                    break;
                }
                case format_t::trap:
                    if (!_assumed(&machine, assumption_t::traps, instruction.a != 0 && instruction.a < bytecode::TRAP_COUNT && (info.traps & bytecode::trap_bit(static_cast<bytecode::trap_t>(instruction.a))) != 0))
                    {
                        break;
                    }
                    _trapped(&machine, outcome, static_cast<bytecode::trap_t>(instruction.a), frame->function, at, false);
                    break;
                case format_t::trap_message:
                {
                    // Its trap the row's, its message a written string's, its bytes copied at the trap (R28).
                    _referred_t referred = {};
                    bool live = _is_reference(shadows[instruction.b]) && _resolve(&machine, registers[instruction.b], &referred);
                    if (!_assumed(&machine, assumption_t::traps, instruction.a != 0 && instruction.a < bytecode::TRAP_COUNT && (info.traps & bytecode::trap_bit(static_cast<bytecode::trap_t>(instruction.a))) != 0) ||
                        !_assumed(&machine, assumption_t::memory, live && bytecode::record(program, referred.record).kind == bytecode::record_kind_t::string && *referred.written != 0))
                    {
                        break;
                    }
                    uint64_t word = 0;
                    memcpy(&word, referred.bytes, sizeof(word));
                    _text_t *message = nullptr;
                    if (!_text_of(&machine, word, &message))
                    {
                        break;
                    }
                    if (!core::resize(&outcome->message, _length_of(message)))
                    {
                        ran = ran_t::refused;
                        break;
                    }
                    if (_length_of(message) > 0)
                    {
                        memcpy(outcome->message.data, _bytes_of(message), _length_of(message));
                    }
                    outcome->has_message = true;
                    _trapped(&machine, outcome, static_cast<bytecode::trap_t>(instruction.a), frame->function, at, false);
                    break;
                }
                case format_t::frame_load:
                case format_t::frame_store:
                {
                    // An access of the frame's memory: inside a memory slot, at a field of the access's type, the slot
                    // written, a store's value within the type (R17).
                    uint32_t type = instruction.b;
                    uint32_t slot = _slot_at(&machine, running, instruction.word);
                    if (!_assumed(&machine, assumption_t::operands, type < bytecode::TYPE_COUNT) || !_assumed(&machine, assumption_t::memory, slot != UINT32_MAX))
                    {
                        break;
                    }
                    const bytecode::slot_t &held = running.slots.data[slot];
                    if (!_assumed(&machine, assumption_t::memory, _field_at(&machine, held.record, instruction.word - held.place, type, info.format == format_t::frame_store) && machine.written.data[frame->slot_first + slot] != 0))
                    {
                        break;
                    }
                    uint8_t *bytes = machine.memory.data + frame->memory_first + instruction.word;
                    if (info.format == format_t::frame_load)
                    {
                        // The field's bits canonical for its type, as the VM takes them (AQ69).
                        registers[instruction.a] = _field_bits(bytes, type);
                        if (!_assumed(&machine, assumption_t::memory, bytecode::is_canonical(static_cast<bytecode::type_t>(type), registers[instruction.a])))
                        {
                            break;
                        }
                        shadows[instruction.a] = _shadow_of(bytecode::type_set(static_cast<bytecode::type_t>(type)));
                        break;
                    }
                    if (!_assumed(&machine, assumption_t::types, _is_set(shadows[instruction.a]) && bytecode::set_within(_set_of(shadows[instruction.a]), static_cast<bytecode::type_t>(type))))
                    {
                        break;
                    }
                    memcpy(bytes, &registers[instruction.a], bytecode::scalar_layout(static_cast<bytecode::type_t>(type)).size);
                    break;
                }
                case format_t::through_load:
                case format_t::through_store:
                {
                    // Through a reference, live, to a written slot whose record has a field of the type at the offset;
                    // a store's reference mutable and its value within the type.
                    uint32_t type = instruction.c;
                    bool storing = info.format == format_t::through_store;
                    _referred_t referred = {};
                    if (!_assumed(&machine, assumption_t::operands, type < bytecode::TYPE_COUNT) ||
                        !_assumed(&machine, assumption_t::memory, (storing ? shadows[instruction.b] == _MUTABLE : _is_reference(shadows[instruction.b])) && _resolve(&machine, registers[instruction.b], &referred)) ||
                        !_assumed(&machine, assumption_t::memory, (referred.scalar_element ? instruction.word == 0 && type == referred.scalar : _field_at(&machine, referred.record, instruction.word, type, storing)) && *referred.written != 0))
                    {
                        break;
                    }
                    if (!storing)
                    {
                        registers[instruction.a] = _field_bits(referred.bytes + instruction.word, type);
                        if (!_assumed(&machine, assumption_t::memory, bytecode::is_canonical(static_cast<bytecode::type_t>(type), registers[instruction.a])))
                        {
                            break;
                        }
                        shadows[instruction.a] = _shadow_of(bytecode::type_set(static_cast<bytecode::type_t>(type)));
                        break;
                    }
                    if (!_assumed(&machine, assumption_t::types, _is_set(shadows[instruction.a]) && bytecode::set_within(_set_of(shadows[instruction.a]), static_cast<bytecode::type_t>(type))))
                    {
                        break;
                    }
                    memcpy(referred.bytes + instruction.word, &registers[instruction.a], bytecode::scalar_layout(static_cast<bytecode::type_t>(type)).size);
                    break;
                }
                case format_t::address_of:
                {
                    // A memory slot's address, at its first byte: a mutable reference to it.
                    uint32_t slot = _slot_at(&machine, running, instruction.word);
                    if (!_assumed(&machine, assumption_t::memory, slot != UINT32_MAX && running.slots.data[slot].place == instruction.word))
                    {
                        break;
                    }
                    registers[instruction.a] = uint64_t(frame->serial) << 32 | slot;
                    shadows[instruction.a] = _MUTABLE;
                    break;
                }
                case format_t::element_at:
                {
                    // An element by reference (plans/005-data 06 R4, R43): its base a reference, mutable for a
                    // `_mutable` row, of the array of the record the row names or of the fixed array it names; the
                    // index's bounds first, then a mutable row's dynamic array made its own; a register of an entry the
                    // element is found again through at each use.
                    bool fixed = instruction.opcode == opcode_t::fixed_element || instruction.opcode == opcode_t::fixed_element_mutable;
                    bool map_row = instruction.opcode == opcode_t::map_value_element || instruction.opcode == opcode_t::map_value_element_mutable;
                    bool writable = instruction.opcode == opcode_t::array_element_mutable || instruction.opcode == opcode_t::fixed_element_mutable || instruction.opcode == opcode_t::map_value_element_mutable;
                    uint32_t named = bytecode::record_of(instruction);
                    _referred_t base = {};
                    if (!_assumed(&machine, assumption_t::operands, named < machine.layouts.count) ||
                        !_assumed(&machine, assumption_t::memory, _is_reference(shadows[instruction.b]) && (!writable || shadows[instruction.b] == _MUTABLE) && _resolve(&machine, registers[instruction.b], &base) && *base.written != 0) ||
                        !_assumed(&machine, assumption_t::types, _is_set(shadows[instruction.c]) && bytecode::set_in_class(bytecode::type_class_t::integer, _set_of(shadows[instruction.c]))))
                    {
                        break;
                    }
                    bytecode::record_t container = bytecode::record(program, base.record);
                    uint32_t element_record = fixed ? container.fields.data[0] - bytecode::RECORD_BASE : map_row ? container.fields.data[1] - bytecode::RECORD_BASE : named;
                    bool fits = fixed     ? base.record == named && container.kind == bytecode::record_kind_t::fixed && container.fields.data[0] >= bytecode::RECORD_BASE
                                : map_row ? base.record == named && container.kind == bytecode::record_kind_t::map && container.fields.data[1] >= bytecode::RECORD_BASE
                                          : container.kind == bytecode::record_kind_t::array && container.fields.data[0] == bytecode::RECORD_BASE + named;
                    if (!_assumed(&machine, assumption_t::memory, fits))
                    {
                        break;
                    }
                    if (map_row)
                    {
                        // A map's record value (07 R7): a mutable row's map made its own first, then the position
                        // checked in the map it owns, naming no live entry `index_out_of_bounds`.
                        uint64_t map_word = 0;
                        memcpy(&map_word, base.bytes, sizeof(map_word));
                        _map_t *map = nullptr;
                        if (!_assumed(&machine, assumption_t::memory, _map_of(&machine, map_word, &map)))
                        {
                            break;
                        }
                        if (writable && map != nullptr && map->count != 1)
                        {
                            bool limited = false;
                            map = _own_map(&machine, base.bytes, container.fields.data[0], container.fields.data[1], false, &limited);
                            if (map == nullptr)
                            {
                                if (limited)
                                {
                                    _trapped(&machine, outcome, bytecode::trap_t::out_of_memory, frame->function, at, false);
                                }
                                else if (machine.broken == assumption_t::none)
                                {
                                    ran = ran_t::refused;
                                }
                                break;
                            }
                            memcpy(&map_word, base.bytes, sizeof(map_word));
                        }
                        uint64_t position = registers[instruction.c];
                        if (!_live_at(map, position))
                        {
                            _trapped(&machine, outcome, bytecode::trap_t::index_out_of_bounds, frame->function, at, false);
                            break;
                        }
                        _element_t made_map = {.base = registers[instruction.b], .index = position, .record = element_record, .fixed = false, .word = map_word, .storage = map->bytes.data, .writable = writable, .map = true};
                        uint64_t map_key = made_map.base * 0x9E3779B97F4A7C15ull ^ position;
                        const uint32_t *found = core::find(&machine.element_index, map_key);
                        uint32_t found_at = UINT32_MAX;
                        if (found != nullptr)
                        {
                            const _element_t &earlier = machine.elements.data[*found];
                            bool alike = earlier.base == made_map.base && earlier.index == made_map.index && earlier.record == made_map.record && earlier.map && earlier.word == made_map.word && earlier.storage == made_map.storage &&
                                         earlier.writable == made_map.writable;
                            found_at = alike ? *found : UINT32_MAX;
                        }
                        if (found_at == UINT32_MAX)
                        {
                            found_at = machine.elements.count;
                            if (!core::push(&machine.elements, made_map) || !core::insert(&machine.element_index, map_key, found_at))
                            {
                                ran = ran_t::refused;
                                break;
                            }
                        }
                        registers[instruction.a] = uint64_t(_ELEMENT_SERIAL) << 32 | found_at;
                        shadows[instruction.a] = writable ? _MUTABLE : _READ_ONLY;
                        break;
                    }
                    uint64_t index = registers[instruction.c];
                    uint64_t word = 0;
                    const uint8_t *storage = nullptr;
                    uint64_t length = fixed ? container.length : 0;
                    if (!fixed)
                    {
                        memcpy(&word, base.bytes, sizeof(word));
                        _array_t *array = nullptr;
                        if (!_assumed(&machine, assumption_t::memory, _array_of(&machine, word, &array)))
                        {
                            break;
                        }
                        length = array != nullptr ? array->length : 0;
                    }
                    if (index >= length)
                    {
                        _trapped(&machine, outcome, bytecode::trap_t::index_out_of_bounds, frame->function, at, false);
                        break;
                    }
                    if (!fixed)
                    {
                        _array_t *array = nullptr;
                        if (writable)
                        {
                            bool limited = false;
                            array = _own_array(&machine, base.bytes, bytecode::RECORD_BASE + named, length, &limited);
                            if (array == nullptr)
                            {
                                if (limited)
                                {
                                    _trapped(&machine, outcome, bytecode::trap_t::out_of_memory, frame->function, at, false);
                                }
                                else if (machine.broken == assumption_t::none)
                                {
                                    ran = ran_t::refused;
                                }
                                break;
                            }
                            memcpy(&word, base.bytes, sizeof(word));
                        }
                        else
                        {
                            PYCO_SCRIPT_UNUSED(_array_of(&machine, word, &array));
                        }
                        storage = _elements_of(&machine, array);
                    }
                    _element_t made = {.base = registers[instruction.b], .index = index, .record = element_record, .fixed = fixed, .word = word, .storage = storage, .writable = writable, .map = false};
                    uint64_t key = made.base * 0x9E3779B97F4A7C15ull ^ index;
                    const uint32_t *existing = core::find(&machine.element_index, key);
                    uint32_t made_at = UINT32_MAX;
                    if (existing != nullptr)
                    {
                        const _element_t &earlier = machine.elements.data[*existing];
                        bool alike = earlier.base == made.base && earlier.index == made.index && earlier.record == made.record && earlier.fixed == made.fixed && !earlier.map && !earlier.optional && earlier.word == made.word && earlier.storage == made.storage &&
                                     earlier.writable == made.writable;
                        made_at = alike ? *existing : UINT32_MAX;
                    }
                    if (made_at == UINT32_MAX)
                    {
                        made_at = machine.elements.count;
                        if (!core::push(&machine.elements, made) || !core::insert(&machine.element_index, key, made_at))
                        {
                            ran = ran_t::refused;
                            break;
                        }
                    }
                    registers[instruction.a] = uint64_t(_ELEMENT_SERIAL) << 32 | made_at;
                    shadows[instruction.a] = writable ? _MUTABLE : _READ_ONLY;
                    break;
                }
                case format_t::optional_at:
                {
                    // An optional's value by reference (006/05, AQ626): its base a mutable reference to a written
                    // optional of the record the row names, whose value is a record's; absent it traps.
                    uint32_t named = bytecode::record_of(instruction);
                    _referred_t base = {};
                    if (!_assumed(&machine, assumption_t::operands, named < machine.layouts.count && _is_optional(&machine, named)) ||
                        !_assumed(&machine, assumption_t::memory, shadows[instruction.b] == _MUTABLE && _resolve(&machine, registers[instruction.b], &base) && *base.written != 0 && base.record == named))
                    {
                        break;
                    }
                    uint32_t payload = bytecode::record(program, named).fields.data[0] - bytecode::RECORD_BASE;
                    uint32_t value = bytecode::record(program, payload).fields.data[0];
                    if (!_assumed(&machine, assumption_t::operands, value >= bytecode::RECORD_BASE))
                    {
                        break;
                    }
                    if (base.bytes[_presence_of(&machine, named)] == 0)
                    {
                        _trapped(&machine, outcome, bytecode::trap_t::none_unwrapped, frame->function, at, false);
                        break;
                    }
                    _element_t made = {.base = registers[instruction.b], .index = 0, .record = value - bytecode::RECORD_BASE, .fixed = false, .word = 0, .storage = nullptr, .writable = true, .map = false, .optional = true};
                    uint64_t key = made.base * 0x9E3779B97F4A7C15ull;
                    const uint32_t *existing = core::find(&machine.element_index, key);
                    uint32_t made_at = UINT32_MAX;
                    if (existing != nullptr)
                    {
                        const _element_t &earlier = machine.elements.data[*existing];
                        made_at = earlier.base == made.base && earlier.optional && earlier.record == made.record ? *existing : UINT32_MAX;
                    }
                    if (made_at == UINT32_MAX)
                    {
                        made_at = machine.elements.count;
                        if (!core::push(&machine.elements, made) || !core::insert(&machine.element_index, key, made_at))
                        {
                            ran = ran_t::refused;
                            break;
                        }
                    }
                    registers[instruction.a] = uint64_t(_ELEMENT_SERIAL) << 32 | made_at;
                    shadows[instruction.a] = _MUTABLE;
                    break;
                }
                case format_t::constant_address:
                {
                    // A program constant read in place (plans/005-data 06 R41, plans/006-abstraction 05 R16): one of no
                    // reference, its record's size and at its record's alignment, of a record a constant may be; a
                    // read-only reference to its place, which its first naming fills with what a `copy_constant` of it
                    // leaves in a slot, by that row's own walk.
                    if (!_assumed(&machine, assumption_t::operands, instruction.word < bytecode::memory_constant_count(program)))
                    {
                        break;
                    }
                    bytecode::memory_constant_t constant = bytecode::memory_constant(program, instruction.word);
                    uint64_t size = _record_size(&machine, constant.record);
                    if (!_assumed(&machine, assumption_t::operands,
                                  constant.references.count == 0 && constant.bytes.count == size && reinterpret_cast<uintptr_t>(constant.bytes.data) % machine.layouts.data[constant.record].alignment == 0))
                    {
                        break;
                    }
                    if (machine.place_first.count < bytecode::memory_constant_count(program) && !_lay_places(&machine))
                    {
                        ran = ran_t::refused;
                        break;
                    }
                    if (machine.place_filled.data[instruction.word] == 0)
                    {
                        bool expanded = false;
                        bool canonical = false;
                        if (!_expand_constant(&machine, instruction.word, size, &expanded) || (expanded && !_constant_canonical(&machine, constant.record, machine.expanded.data, &canonical)))
                        {
                            ran = ran_t::refused;
                            break;
                        }
                        if (!_assumed(&machine, assumption_t::immediates, expanded && canonical))
                        {
                            break;
                        }
                        uint8_t *place = machine.places.data + machine.place_first.data[instruction.word];
                        memcpy(place, machine.expanded.data, static_cast<size_t>(size));
                        if (!_count(&machine, constant.record, place, _counting_t::translate))
                        {
                            break;
                        }
                        machine.place_filled.data[instruction.word] = 1;
                    }
                    registers[instruction.a] = uint64_t(_CONSTANT_SERIAL) << 32 | instruction.word;
                    shadows[instruction.a] = _READ_ONLY;
                    break;
                }
                case format_t::function_make:
                case format_t::function_make_captures:
                {
                    // A function value made (006/01 R1, R5): into this frame's memory slot of a function value's
                    // record, whole, through a mutable reference; its function of that record's signature; its captures
                    // this frame's struct slot, whole and written, the function's last parameter's record.
                    _referred_t target = {};
                    bool held = shadows[instruction.a] == _MUTABLE && _resolve(&machine, registers[instruction.a], &target) && !target.field && _frame_function_slot(&machine, *frame, registers[instruction.a]);
                    uint64_t captures = 0;
                    uint32_t captures_record = UINT32_MAX;
                    if (held && info.format == format_t::function_make_captures)
                    {
                        _referred_t taken = {};
                        held = _is_reference(shadows[instruction.b]) && _resolve(&machine, registers[instruction.b], &taken) && !taken.field && *taken.written != 0 &&
                               static_cast<uint32_t>(registers[instruction.b] >> 32) == frame->serial && bytecode::record(program, taken.record).kind == bytecode::record_kind_t::structure;
                        captures = registers[instruction.b];
                        captures_record = held ? taken.record : UINT32_MAX;
                    }
                    if (!_assumed(&machine, assumption_t::memory, held) ||
                        !_assumed(&machine, assumption_t::memory, _function_fits(&machine, instruction.word, bytecode::record(program, target.record).length, captures_record)))
                    {
                        break;
                    }
                    uint32_t zero = 0;
                    memcpy(target.bytes, &instruction.word, sizeof(uint32_t));
                    memcpy(target.bytes + 4, &zero, sizeof(zero));
                    memcpy(target.bytes + 8, &captures, sizeof(captures));
                    *target.written = 1;
                    break;
                }
                case format_t::interface_make:
                case format_t::interface_make_scalar:
                {
                    // An interface value made (006/02 R1, R2): into a slot of the method table's interface, through a
                    // mutable reference; of the table's held value, a record's place whole and written, a program
                    // constant's too (006/05 R16), or a scalar within its type. A block of it, its counts retained, its
                    // count 1; then both words written, and what the slot held released after.
                    bool table_known = instruction.word < bytecode::method_table_count(program);
                    if (!_assumed(&machine, assumption_t::operands, table_known))
                    {
                        break;
                    }
                    bytecode::method_table_t table = bytecode::method_table(program, instruction.word);
                    bool scalar = info.format == format_t::interface_make_scalar;
                    _referred_t target = {};
                    bool held = shadows[instruction.a] == _MUTABLE && _resolve(&machine, registers[instruction.a], &target) && !target.scalar_element && target.record == table.interface &&
                                (scalar ? table.held < bytecode::TYPE_COUNT : table.held >= bytecode::RECORD_BASE);
                    _referred_t source = {};
                    if (held && scalar)
                    {
                        held = _is_set(shadows[instruction.b]) && bytecode::set_within(_set_of(shadows[instruction.b]), static_cast<bytecode::type_t>(table.held));
                    }
                    else if (held)
                    {
                        held = _is_reference(shadows[instruction.b]) && _resolve(&machine, registers[instruction.b], &source) && !source.scalar_element && *source.written != 0 &&
                               source.record == table.held - bytecode::RECORD_BASE;
                    }
                    if (!_assumed(&machine, assumption_t::memory, held))
                    {
                        break;
                    }
                    uint64_t size = _stride_of(&machine, table.held);
                    uint64_t made = _new_block(&machine, table.held, size);
                    if (made == 0)
                    {
                        ran = ran_t::refused;
                        break;
                    }
                    uint8_t *into = machine.blocks.data[made - 1].bytes.data;
                    if (scalar)
                    {
                        memcpy(into, &registers[instruction.b], static_cast<size_t>(size));
                    }
                    else
                    {
                        memcpy(into, source.bytes, static_cast<size_t>(size));
                        if (!_count(&machine, table.held - bytecode::RECORD_BASE, into, _counting_t::retain))
                        {
                            break;
                        }
                    }
                    uint64_t old[2] = {};
                    memcpy(old, target.bytes, sizeof(old));
                    const uint64_t written[2] = {made, uint64_t{instruction.word} + 1};
                    memcpy(target.bytes, written, sizeof(written));
                    if (!target.field)
                    {
                        *target.written = 1; // a field's slot was written before it, which `_resolve` held (R22a)
                    }
                    PYCO_SCRIPT_UNUSED(_release_block(&machine, old[0]));
                    break;
                }
                case format_t::frame_release:
                {
                    // A counted slot let go of (007-boundary 07-8): the slot at its first byte, one of the frame's
                    // counted run and of the record the row names; what it counts released, and the slot zero.
                    uint32_t slot = _slot_at(&machine, running, instruction.word);
                    if (!_assumed(&machine, assumption_t::memory, slot != UINT32_MAX && slot >= running.counted_first && slot - running.counted_first < running.counted_count &&
                                                                       running.slots.data[slot].place == instruction.word && running.slots.data[slot].record == bytecode::released_record(instruction)))
                    {
                        break;
                    }
                    uint32_t record = running.slots.data[slot].record;
                    uint64_t size = _record_size(&machine, record);
                    if (!_pay(&machine, unpaid_class_t::copied, size) || !_pay_walks(&machine, record, 1))
                    {
                        ran = ran_t::refused; // as a zero's (AQ201, AQ204)
                        break;
                    }
                    uint8_t *bytes = machine.memory.data + frame->memory_first + instruction.word;
                    if (_count(&machine, record, bytes, _counting_t::release))
                    {
                        memset(bytes, 0, static_cast<size_t>(size));
                    }
                    break;
                }
                case format_t::memory_copy:
                case format_t::memory_zero:
                case format_t::memory_constant:
                {
                    // A whole write: through a mutable reference, of the record the instruction names (a constant's
                    // own, which is canonical), from a written slot for a copy (R17).
                    _referred_t target = {};
                    if (!_assumed(&machine, assumption_t::memory, shadows[instruction.a] == _MUTABLE && _resolve(&machine, registers[instruction.a], &target)))
                    {
                        break;
                    }
                    const bool named = info.format != format_t::memory_constant || instruction.word < bytecode::memory_constant_count(program);
                    _begin_with(&machine, !named ? target.record : info.format == format_t::memory_constant ? bytecode::memory_constant(program, instruction.word).record : bytecode::record_of(instruction), &target);
                    uint64_t size = _record_size(&machine, target.record);
                    if (info.format == format_t::memory_constant)
                    {
                        if (!_assumed(&machine, assumption_t::operands, instruction.word < bytecode::memory_constant_count(program)))
                        {
                            break;
                        }
                        bytecode::memory_constant_t constant = bytecode::memory_constant(program, instruction.word);
                        bool canonical = false;
                        if (!_assumed(&machine, assumption_t::memory, constant.record == target.record))
                        {
                            break;
                        }
                        // Its node expanded to its record whole (06 R36), then held canonical and copied as one.
                        bool expanded = false;
                        if (!_expand_constant(&machine, instruction.word, size, &expanded))
                        {
                            ran = ran_t::refused;
                            break;
                        }
                        if (!_assumed(&machine, assumption_t::structure, expanded))
                        {
                            break;
                        }
                        if (!_constant_canonical(&machine, constant.record, machine.expanded.data, &canonical))
                        {
                            ran = ran_t::refused;
                            break;
                        }
                        if (!_assumed(&machine, assumption_t::immediates, canonical))
                        {
                            break;
                        }
                        if (!_assumed(&machine, assumption_t::memory, !target.field || *target.written != 0))
                        {
                            break;
                        }
                        // Its strings, the program's, by their indices; what it overwrites released (005/05).
                        if (!_pay(&machine, unpaid_class_t::copied, size) || !_pay_walks(&machine, target.record, 1))
                        {
                            ran = ran_t::refused; // AQ201: the record's bytes; AQ204: what it overwrites released
                            break;
                        }
                        if (!_count(&machine, target.record, target.bytes, _counting_t::release))
                        {
                            break;
                        }
                        memcpy(target.bytes, machine.expanded.data, static_cast<size_t>(size));
                        PYCO_SCRIPT_UNUSED(_count(&machine, target.record, target.bytes, _counting_t::translate));
                        *target.written = 1;
                        break;
                    }
                    if (!_assumed(&machine, assumption_t::memory, bytecode::record_of(instruction) == target.record))
                    {
                        break;
                    }
                    // A whole write through a field's reference writes the field alone, its slot written already
                    // (R22a).
                    if (!_assumed(&machine, assumption_t::memory, !target.field || *target.written != 0))
                    {
                        break;
                    }
                    // AQ204: a zero's and a move's release of what they overwrite, a copy's retain of its source too.
                    if (!_pay(&machine, unpaid_class_t::copied, size) || !_pay_walks(&machine, target.record, info.format == format_t::memory_zero || instruction.opcode == opcode_t::move_record ? 1 : 2))
                    {
                        ran = ran_t::refused; // AQ201: the record's bytes, zeroed, copied or moved
                        break;
                    }
                    if (info.format == format_t::memory_zero)
                    {
                        if (!_count(&machine, target.record, target.bytes, _counting_t::release))
                        {
                            break;
                        }
                        memset(target.bytes, 0, static_cast<size_t>(size));
                        *target.written = 1;
                        break;
                    }
                    // A copy retains what it writes before it releases what it overwrites (005/05 R3); a move, its
                    // source mutable too, leaves its source zero, its counts moved.
                    bool moving = instruction.opcode == opcode_t::move_record;
                    _referred_t source = {};
                    if (!_assumed(&machine, assumption_t::memory, (moving ? shadows[instruction.b] == _MUTABLE : _is_reference(shadows[instruction.b])) && _resolved_as(&machine, registers[instruction.b], target.record, &source) &&
                                                                       source.record == target.record && *source.written != 0))
                    {
                        break;
                    }
                    if (moving)
                    {
                        if (source.bytes != target.bytes && _count(&machine, target.record, target.bytes, _counting_t::release))
                        {
                            memmove(target.bytes, source.bytes, static_cast<size_t>(size));
                            memset(source.bytes, 0, static_cast<size_t>(size));
                        }
                        *target.written = 1;
                        break;
                    }
                    if (!_count(&machine, source.record, source.bytes, _counting_t::retain) || !_count(&machine, target.record, target.bytes, _counting_t::release))
                    {
                        break;
                    }
                    memmove(target.bytes, source.bytes, static_cast<size_t>(size));
                    *target.written = 1;
                    break;
                }
                case format_t::memory_case:
                {
                    // A case named by its payload's record, which one enum lists (005/03 R9, C6): `make_case` writes
                    // a's enum whole from b's payload, its tag the case and the rest of its union zero, and
                    // `unpack_case` a's payload whole from b's enum, or zeros when its tag is another case. `a` is
                    // mutable, its slot written already when it is a field's, and `b` written.
                    uint32_t payload = bytecode::record_of(instruction);
                    if (!_assumed(&machine, assumption_t::memory, payload < machine.payload_enumerations.count && machine.payload_enumerations.data[payload] != bytecode::NO_RECORD))
                    {
                        break;
                    }
                    uint32_t enumeration = machine.payload_enumerations.data[payload];
                    uint32_t which = machine.payload_cases.data[payload];
                    bool making = instruction.opcode == opcode_t::make_case;
                    _referred_t target = {};
                    _referred_t source = {};
                    if (!_assumed(&machine, assumption_t::memory, shadows[instruction.a] == _MUTABLE && _resolve(&machine, registers[instruction.a], &target) && target.record == (making ? enumeration : payload)) ||
                        !_assumed(&machine, assumption_t::memory, !target.field || *target.written != 0) ||
                        !_assumed(&machine, assumption_t::memory,
                                  _is_reference(shadows[instruction.b]) && _resolve(&machine, registers[instruction.b], &source) && source.record == (making ? payload : enumeration) && *source.written != 0))
                    {
                        break;
                    }
                    size_t size = static_cast<size_t>(_record_size(&machine, payload));
                    if (!_pay(&machine, unpaid_class_t::copied, making ? _record_size(&machine, enumeration) : size))
                    {
                        ran = ran_t::refused; // AQ201: the enum's bytes made, or the payload's unpacked
                        break;
                    }
                    // Its counts before its bytes move (005/05 R4): the payload it writes retained, then what it
                    // overwrites released.
                    uint64_t case_offset = _is_optional(&machine, enumeration) ? 0 : machine.offsets.data[machine.field_first.data[enumeration] + which];
                    bool matches = making || _field_bits(source.bytes, static_cast<uint32_t>(bytecode::type_t::uint32)) == which;
                    if (!_pay(&machine, unpaid_class_t::counted, (matches ? machine.counted_bytes.data[payload] : 0) + machine.counted_bytes.data[target.record]))
                    {
                        ran = ran_t::refused; // AQ204: the payload's retain and what it overwrites released
                        break;
                    }
                    if ((matches && !_count(&machine, payload, source.bytes + (making ? 0 : case_offset), _counting_t::retain)) || !_count(&machine, target.record, target.bytes, _counting_t::release))
                    {
                        break;
                    }
                    if (_is_optional(&machine, enumeration))
                    {
                        // `some` (005/04 R5): its value at 0, its presence 1, the rest zero; nothing unpacks one.
                        if (!_assumed(&machine, assumption_t::memory, making))
                        {
                            break;
                        }
                        // Its payload first, then the rest zero (AQ122): the source may be a reference into this
                        // optional's own value.
                        memmove(target.bytes, source.bytes, size);
                        memset(target.bytes + size, 0, static_cast<size_t>(_record_size(&machine, enumeration)) - size);
                        target.bytes[_presence_of(&machine, enumeration)] = 1;
                        *target.written = 1;
                        break;
                    }
                    uint64_t offset = machine.offsets.data[machine.field_first.data[enumeration] + which];
                    if (making)
                    {
                        memset(target.bytes, 0, static_cast<size_t>(_record_size(&machine, enumeration)));
                        memmove(target.bytes + offset, source.bytes, size);
                        memcpy(target.bytes, &which, sizeof(which));
                    }
                    else if (_field_bits(source.bytes, static_cast<uint32_t>(bytecode::type_t::uint32)) == which)
                    {
                        memmove(target.bytes, source.bytes + offset, size);
                    }
                    else
                    {
                        memset(target.bytes, 0, size);
                    }
                    *target.written = 1;
                    break;
                }
                case format_t::case_load:
                {
                    // A scalar of a case's payload where its enum stands in b's record (008/02 S15), or zero where the
                    // tag is another case's.
                    const uint32_t type = instruction.c;
                    const uint32_t which = instruction.word & 0xFF;
                    const uint32_t place = (instruction.word >> 8 & 0xFFF) * 4;
                    const uint32_t field = instruction.word >> 20;
                    _referred_t referred = {};
                    if (!_assumed(&machine, assumption_t::operands, type < bytecode::TYPE_COUNT) ||
                        !_assumed(&machine, assumption_t::memory, _is_reference(shadows[instruction.b]) && _resolve(&machine, registers[instruction.b], &referred) && !referred.scalar_element && *referred.written != 0))
                    {
                        break;
                    }
                    const uint32_t enumeration = _enumeration_at(&machine, referred.record, place);
                    const uint32_t payload = enumeration != UINT32_MAX ? _payload_of(&machine, enumeration, which) : UINT32_MAX;
                    const uint64_t begins = payload != UINT32_MAX ? machine.offsets.data[machine.field_first.data[enumeration] + which] : 0;
                    if (!_assumed(&machine, assumption_t::memory, payload != UINT32_MAX && field >= begins && _field_at(&machine, payload, field - begins, type, false)))
                    {
                        break;
                    }
                    const bool holds = _field_bits(referred.bytes + place, static_cast<uint32_t>(bytecode::type_t::uint32)) == which;
                    registers[instruction.a] = holds ? _field_bits(referred.bytes + place + field, type) : 0;
                    if (!_assumed(&machine, assumption_t::memory, bytecode::is_canonical(static_cast<bytecode::type_t>(type), registers[instruction.a])))
                    {
                        break;
                    }
                    shadows[instruction.a] = _shadow_of(bytecode::type_set(static_cast<bytecode::type_t>(type)));
                    break;
                }
                case format_t::case_at:
                {
                    // A case's payload where its enum stands, for reading, for as long as the enum has the tag it has.
                    const uint32_t payload = bytecode::record_of(instruction);
                    const uint32_t which = instruction.word & 0xFF;
                    _referred_t base = {};
                    if (!_assumed(&machine, assumption_t::memory, _is_reference(shadows[instruction.b]) && _resolve(&machine, registers[instruction.b], &base) && *base.written != 0 && _is_enumeration(&machine, base.record)) ||
                        !_assumed(&machine, assumption_t::memory,
                                  _payload_of(&machine, base.record, which) == payload && instruction.c == machine.offsets.data[machine.field_first.data[base.record] + which] && _record_size(&machine, payload) <= bytecode::NOTHING_BYTES))
                    {
                        break;
                    }
                    const uint64_t tag = _field_bits(base.bytes, static_cast<uint32_t>(bytecode::type_t::uint32));
                    const _element_t made = {.base = registers[instruction.b], .index = which, .record = payload, .word = tag, .payload = true};
                    const uint64_t key = (made.base ^ static_cast<uint64_t>(which) << 40 ^ tag << 20) * 0x9E3779B97F4A7C15ull;
                    const uint32_t *existing = core::find(&machine.element_index, key);
                    uint32_t made_at = UINT32_MAX;
                    if (existing != nullptr)
                    {
                        const _element_t &earlier = machine.elements.data[*existing];
                        // Its base may be a field's reference, whose index a return gave back: another enum's now
                        // (AQ824).
                        made_at = earlier.base == made.base && earlier.payload && earlier.index == made.index && earlier.record == made.record && earlier.word == made.word ? *existing : UINT32_MAX;
                    }
                    if (made_at == UINT32_MAX)
                    {
                        made_at = machine.elements.count;
                        if (!core::push(&machine.elements, made) || !core::insert(&machine.element_index, key, made_at))
                        {
                            ran = ran_t::refused;
                            break;
                        }
                    }
                    registers[instruction.a] = uint64_t(_ELEMENT_SERIAL) << 32 | made_at;
                    shadows[instruction.a] = _READ_ONLY;
                    break;
                }
                case format_t::case_make:
                {
                    // An enum made of a case and its one scalar, whole: what stood there let go of, every other byte
                    // zero.
                    const uint32_t which = instruction.word & 0xFF;
                    _referred_t target = {};
                    if (!_assumed(&machine, assumption_t::memory, shadows[instruction.a] == _MUTABLE && _resolve(&machine, registers[instruction.a], &target) && (_is_enumeration(&machine, target.record) || _is_optional(&machine, target.record))) ||
                        !_assumed(&machine, assumption_t::memory, !target.field || *target.written != 0))
                    {
                        break;
                    }
                    // An optional's `some` is its value and, right after it, its presence.
                    const bool some = _is_optional(&machine, target.record);
                    const uint32_t payload = !some ? _payload_of(&machine, target.record, which) : which == bytecode::OPTIONAL_SOME ? _payload_of(&machine, target.record, 0) : UINT32_MAX;
                    const core::view_t<const uint32_t> held = payload != UINT32_MAX ? bytecode::record(program, payload).fields : core::view_t<const uint32_t>{};
                    if (!_assumed(&machine, assumption_t::memory, held.count == 1 && held.data[0] < bytecode::TYPE_COUNT))
                    {
                        break;
                    }
                    const uint32_t type = held.data[0];
                    const uint64_t begins = some ? 0 : machine.offsets.data[machine.field_first.data[target.record] + which];
                    const uint64_t size = _record_size(&machine, target.record);
                    const bool counts = machine.counted.data[target.record] != 0;
                    if (!_assumed(&machine, assumption_t::operands, instruction.c == (type | begins / 4 << 4 | (counts ? 0x80u : 0u)) && instruction.word >> 8 == (counts ? target.record : size)) ||
                        !_assumed(&machine, assumption_t::types, _is_set(shadows[instruction.b]) && bytecode::set_within(_set_of(shadows[instruction.b]), static_cast<bytecode::type_t>(type))))
                    {
                        break;
                    }
                    if (!_pay(&machine, unpaid_class_t::copied, size) || !_pay(&machine, unpaid_class_t::counted, machine.counted_bytes.data[target.record]))
                    {
                        ran = ran_t::refused;
                        break;
                    }
                    if (!_count(&machine, target.record, target.bytes, _counting_t::release))
                    {
                        break;
                    }
                    memset(target.bytes, 0, static_cast<size_t>(size));
                    if (some)
                    {
                        target.bytes[_presence_of(&machine, target.record)] = 1;
                    }
                    else
                    {
                        memcpy(target.bytes, &which, sizeof(which));
                    }
                    memcpy(target.bytes + begins, &registers[instruction.b], bytecode::scalar_layout(static_cast<bytecode::type_t>(type)).size);
                    *target.written = 1;
                    break;
                }
                case format_t::memory_field:
                {
                    // A field's reference: the shallowest record field of b's record at the offset, mutable as b is
                    // (R22a), from b's slot's start however b was reached.
                    _referred_t referred = {};
                    if (!_assumed(&machine, assumption_t::memory, _is_reference(shadows[instruction.b]) && _resolve(&machine, registers[instruction.b], &referred)))
                    {
                        break;
                    }
                    uint32_t record = referred.record;
                    uint64_t offset = instruction.word;
                    uint32_t found = UINT32_MAX;
                    bool within = false; // an optional's value, read-only (005/04 R5)
                    for (uint32_t level = 0; level <= bytecode::RECORD_DEPTH_MAXIMUM && found == UINT32_MAX && !_is_enumeration(&machine, record); level++)
                    {
                        within = within || _is_optional(&machine, record);
                        bytecode::record_t row = bytecode::record(program, record);
                        if (row.kind == bytecode::record_kind_t::fixed)
                        {
                            // An element of a fixed array, by its element's size: a constant index's (005/06-2b).
                            uint32_t element = row.fields.data[0];
                            uint64_t stride = _stride_of(&machine, element);
                            if (element < bytecode::RECORD_BASE || offset >= stride * row.length)
                            {
                                break;
                            }
                            uint64_t start = offset - offset % stride;
                            found = start == offset ? element - bytecode::RECORD_BASE : UINT32_MAX;
                            record = element - bytecode::RECORD_BASE;
                            offset -= start;
                            continue;
                        }
                        uint32_t field = UINT32_MAX;
                        for (uint32_t index = 0; index < row.fields.count; index++)
                        {
                            field = machine.offsets.data[machine.field_first.data[record] + index] <= offset ? index : field;
                        }
                        if (field == UINT32_MAX || row.fields.data[field] < bytecode::RECORD_BASE)
                        {
                            break;
                        }
                        uint64_t start = machine.offsets.data[machine.field_first.data[record] + field];
                        uint32_t inner = row.fields.data[field] - bytecode::RECORD_BASE;
                        if (offset >= start + _record_size(&machine, inner))
                        {
                            break;
                        }
                        found = start == offset ? inner : UINT32_MAX;
                        record = inner;
                        offset -= start;
                    }
                    if (!_assumed(&machine, assumption_t::memory, found != UINT32_MAX))
                    {
                        break;
                    }
                    uint64_t base = registers[instruction.b];
                    uint64_t from = 0;
                    if (static_cast<uint32_t>(base >> 32) == _FIELD_SERIAL)
                    {
                        const _field_t &held = machine.fields.data[static_cast<uint32_t>(base)];
                        from = held.offset;
                        base = held.base;
                    }
                    if (!core::push(&machine.fields, _field_t{.base = base, .offset = from + instruction.word, .record = found}))
                    {
                        ran = ran_t::refused;
                        break;
                    }
                    registers[instruction.a] = uint64_t(_FIELD_SERIAL) << 32 | (machine.fields.count - 1);
                    shadows[instruction.a] = within ? _READ_ONLY : shadows[instruction.b];
                    break;
                }
                case format_t::memory_compare:
                {
                    // Two written slots of the record the instruction names, field by field (R8).
                    _referred_t left = {};
                    _referred_t right = {};
                    uint32_t record = bytecode::record_of(instruction);
                    if (!_assumed(&machine, assumption_t::memory, _is_reference(shadows[instruction.b]) && _is_reference(shadows[instruction.c]) && _resolved_as(&machine, registers[instruction.b], record, &left) &&
                                                                       _resolved_as(&machine, registers[instruction.c], record, &right) && left.record == record && right.record == record && *left.written != 0 && *right.written != 0))
                    {
                        break;
                    }
                    bool equal = false;
                    if (!_equal(&machine, record, left.bytes, right.bytes, &equal))
                    {
                        ran = ran_t::refused;
                        break;
                    }
                    if (machine.exhausted)
                    {
                        _trapped(&machine, outcome, bytecode::trap_t::budget_exhausted, frame->function, at, false); // R33: at the comparison
                        break;
                    }
                    registers[instruction.a] = equal == (instruction.opcode == opcode_t::equal_records) ? 1 : 0;
                    shadows[instruction.a] = _shadow_of(bytecode::type_set_t::boolean);
                    break;
                }
                case format_t::string_pair:
                case format_t::string_join:
                case format_t::string_compare:
                case format_t::string_measure:
                case format_t::string_at:
                case format_t::string_slice:
                    ran = _string_row(&machine, outcome, frame, registers, shadows, instruction, at) ? ran : ran_t::refused;
                    break;
                case format_t::string_call:
                    ran = _string_call(&machine, outcome, frame, registers, shadows, instruction, at) ? ran : ran_t::refused;
                    break;
                case format_t::array_measure:
                case format_t::array_at:
                case format_t::array_put:
                case format_t::array_push:
                case format_t::array_pop:
                case format_t::array_slice:
                case format_t::array_record_at:
                case format_t::array_record_put:
                case format_t::array_record_push:
                case format_t::array_record_pop:
                case format_t::array_split:
                    ran = _array_row(&machine, outcome, frame, registers, shadows, instruction, at) ? ran : ran_t::refused;
                    break;
                case format_t::fixed_at:
                case format_t::fixed_put:
                case format_t::fixed_record_at:
                case format_t::fixed_record_put:
                case format_t::fixed_fill:
                case format_t::fixed_record_fill:
                    ran = _fixed_row(&machine, outcome, frame, registers, shadows, instruction, at) ? ran : ran_t::refused;
                    break;
                case format_t::fixed_slice:
                    ran = _fixed_slice_row(&machine, outcome, frame, registers, shadows, instruction, at) ? ran : ran_t::refused;
                    break;
                case format_t::array_call:
                case format_t::array_insert:
                case format_t::array_reserve:
                case format_t::fixed_method:
                    ran = _method_row(&machine, outcome, frame, registers, shadows, instruction, at) ? ran : ran_t::refused;
                    break;
                case format_t::whole_method:
                    ran = _whole_row(&machine, outcome, frame, registers, shadows, instruction, at) ? ran : ran_t::refused;
                    break;
                case format_t::map_at:
                case format_t::map_method:
                    ran = _map_row(&machine, outcome, frame, registers, shadows, instruction, at) ? ran : ran_t::refused;
                    break;
                case format_t::vector:
                    ran = _vector_row(&machine, outcome, frame, registers, shadows, instruction, at) ? ran : ran_t::refused;
                    break;
                case format_t::extended:
                    PYCO_SCRIPT_UNUSED(_assumed(&machine, assumption_t::decoding, false)); // decoding gives the row, never `extended`
                    break;
                }
            }
            // What a trap, a refusal or a broken assumption left: every frame's strings, then the entry caller's
            // structs' (005/05 R11). A run that broke no assumption leaves every string of its own released, so one
            // still counted is a count left over, which the case's allocator then finds; a broken one's are freed.
            bool clean = machine.broken == assumption_t::none;
            machine.ended = true;
            while (machine.frames.count > 0)
            {
                clean = _release_frame(&machine, machine.frames.data[--machine.frames.count]) && clean;
            }
            for (uint32_t index = 0; index < machine.area_list.count; index++)
            {
                clean = _count(&machine, machine.area_list.data[index].record, machine.areas.data + machine.area_list.data[index].first, _counting_t::release) && clean;
            }
            for (uint32_t index = 0; index < machine.arrays.count; index++)
            {
                _array_t &held = machine.arrays.data[index];
                if (held.count == _PROGRAMS || !clean)
                {
                    core::destroy(&held.bytes);
                }
            }
            for (uint32_t index = 0; index < machine.texts.count; index++)
            {
                _text_t &held = machine.texts.data[index];
                if (held.count == _PROGRAMS || !clean)
                {
                    core::destroy(&held.bytes);
                }
            }
            for (uint32_t index = 0; index < machine.maps.count; index++)
            {
                _map_t &held = machine.maps.data[index];
                if (held.count == _PROGRAMS || !clean)
                {
                    core::destroy(&held.bytes);
                    core::destroy(&held.dead);
                }
            }
            // A row's unpaid work past the input's limit ended the run before it (AQ201): every payment, a walk's by
            // `_count` among them (AQ204), is made before its row's work, and a refusal ends the row refused.
            if (machine.unpaid_spent && ran == ran_t::refused)
            {
                ran = ran_t::unpaid;
            }
            // A broken assumption, the entry's included, ends the run as its mode says: no refusal follows one.
            if (machine.broken != assumption_t::none && ran != ran_t::refused && ran != ran_t::unpaid)
            {
                outcome->broken = machine.broken;
                ran = mode == mode_t::trusting ? ran_t::gap : ran_t::malformed;
            }
            core::destroy(&machine.frames);
            core::destroy(&machine.registers);
            core::destroy(&machine.shadows);
            core::destroy(&machine.starts);
            core::destroy(&machine.layouts);
            core::destroy(&machine.payload_enumerations);
            core::destroy(&machine.payload_cases);
            core::destroy(&machine.offsets);
            core::destroy(&machine.field_first);
            core::destroy(&machine.memory);
            core::destroy(&machine.written);
            core::destroy(&machine.result_references);
            core::destroy(&machine.expanded);
            core::destroy(&machine.places);
            core::destroy(&machine.place_first);
            core::destroy(&machine.place_filled);
            core::destroy(&machine.elements);
            core::destroy(&machine.element_index);
            core::destroy(&machine.spans);
            core::destroy(&machine.span_index);
            core::destroy(&machine.span_consumed);
            core::destroy(&machine.taken);
            core::destroy(&machine.areas);
            core::destroy(&machine.area_list);
            core::destroy(&machine.fields);
            core::destroy(&machine.texts);
            core::destroy(&machine.free_texts);
            core::destroy(&machine.counted);
            core::destroy(&machine.counted_bytes);
            core::destroy(&machine.arrays);
            core::destroy(&machine.free_arrays);
            core::destroy(&machine.maps);
            core::destroy(&machine.free_maps);
            for (uint32_t index = 0; index < machine.blocks.count; index++)
            {
                core::destroy(&machine.blocks.data[index].bytes);
            }
            core::destroy(&machine.blocks);
            core::destroy(&machine.free_blocks);
            core::destroy(&machine.receivers);
            core::destroy(&machine.receiver_index);
            return ran;
        }

        unpaid_t unpaid_of(bytecode::opcode_t opcode)
        {
            // A span's rows are constant work (005/07 R23): a view made, cut or read, a writable make's own copy an
            // allocation's, as a writable element's binding's is.
            if (_is_span_row(opcode))
            {
                return unpaid_t::constant;
            }
            switch (bytecode::opcode_info(opcode).format)
            {
            case format_t::vector: // at most sixteen components (005/08)
            case format_t::math_call:
            case format_t::integer_division:
            case format_t::narrow_abc:
            case format_t::narrow_abc_count:
            case format_t::narrow_ab:
            case format_t::narrow_ab_immediate:
            case format_t::abc:
            case format_t::abc_count:
            case format_t::abcd:
            case format_t::ab:
            case format_t::ab_immediate:
            case format_t::a_type_immediate:
            case format_t::a_type_constant:
            case format_t::branch_registers:
            case format_t::branch_registers_unless:
            case format_t::branch_short:
            case format_t::branch_bool:
            case format_t::branch_bool_unless:
            case format_t::jump:
            case format_t::switch_table:
            case format_t::trap:
            case format_t::extended:
            case format_t::frame_load:
            case format_t::frame_store:
            case format_t::through_load:
            case format_t::through_store:
            case format_t::address_of:
            case format_t::memory_field:
            case format_t::string_measure:
            case format_t::string_at:
            case format_t::array_measure:
            case format_t::array_at:
            case format_t::array_put:
            case format_t::array_push:
            case format_t::array_pop:
            case format_t::array_slice:
            case format_t::fixed_at:
            case format_t::fixed_put:
            case format_t::constant_address:
            case format_t::element_at: // the bounds, then `_unique`, an allocation (06-3)
            case format_t::optional_at: // one presence byte
            case format_t::case_load:   // a tag and a scalar
            case format_t::case_at:
            case format_t::trap_message: // once a run, at its end
                return unpaid_t::constant;
            case format_t::step:
            case format_t::inlined: // the steps of the calls it counts
            case format_t::round_registers: // the step it goes back to
            case format_t::round_array:
            case format_t::round_short:
                return unpaid_t::step;
            case format_t::string_pair:
            case format_t::string_join:
            case format_t::string_slice:
            case format_t::array_reserve:
            case format_t::fixed_slice: // a new array of the elements kept
                return unpaid_t::allocation;
            case format_t::array_split:
                return unpaid_t::scan;
            case format_t::call:
            case format_t::call_function: // a call's frame, through a value (006/01 R1)
            case format_t::member_call:   // and through an interface value's table (006/02 R6), its block's copy counted
            case format_t::return_values:
                return unpaid_t::frame;
            case format_t::host_call: // the host's own work, which no count of a script's holds (007-boundary 02 T4)
                return unpaid_t::constant;
            case format_t::interface_make: // a block allocated and counted, the held record's bytes copied (006/02 R2)
            case format_t::interface_make_scalar:
                return unpaid_t::record;
            case format_t::function_make:
            case format_t::function_make_captures:
                return unpaid_t::constant; // two words written (006/01 R1)
            case format_t::frame_release:
            case format_t::memory_copy:
            case format_t::memory_constant:
            case format_t::memory_zero:
                return unpaid_t::record;
            case format_t::memory_compare:
                return unpaid_t::compare;
            case format_t::memory_case:
            case format_t::case_make: // its enum's bytes
                return unpaid_t::payload;
            case format_t::string_compare:
                return unpaid_t::text;
            case format_t::string_call:
                return unpaid_t::built_in;
            case format_t::array_record_at:
            case format_t::array_record_put:
            case format_t::array_record_push:
            case format_t::array_record_pop:
            case format_t::fixed_record_at:
            case format_t::fixed_record_put:
                return unpaid_t::element;
            case format_t::fixed_fill:
            case format_t::fixed_record_fill:
            case format_t::whole_method:
                return unpaid_t::elements;
            case format_t::array_insert:
                return unpaid_t::moved;
            case format_t::array_call:
            case format_t::fixed_method:
                return unpaid_t::method;
            case format_t::map_at:
            case format_t::map_method:
                return unpaid_t::map;
            }
            return unpaid_t::unlisted;
        }

        unpaid_t unpaid_of(bytecode::array_method_t method)
        {
            switch (method)
            {
            case bytecode::array_method_t::last:
                return unpaid_t::element;
            case bytecode::array_method_t::remove:
            case bytecode::array_method_t::remove_record:
                return unpaid_t::moved;
            case bytecode::array_method_t::clear:
                return unpaid_t::elements;
            case bytecode::array_method_t::contains:
            case bytecode::array_method_t::index_of:
                return unpaid_t::compare; // a dynamic array's pairs a step, and a fixed array's scalar elements counted
            case bytecode::array_method_t::sort:
            case bytecode::array_method_t::sort_by: // its keys' order, then its elements moved (006/01 R13)
                return unpaid_t::step; // a string pair's bytes counted besides
            case bytecode::array_method_t::reversed:
                return unpaid_t::elements; // a fixed array's; a dynamic array's an allocation
            case bytecode::array_method_t::swap:
                return unpaid_t::element; // two of them
            }
            return unpaid_t::unlisted;
        }

        unpaid_t unpaid_of(bytecode::built_in_t built_in)
        {
            switch (built_in)
            {
            case bytecode::built_in_t::text:
                return unpaid_t::allocation;
            case bytecode::built_in_t::contains:
            case bytecode::built_in_t::find:
                return unpaid_t::search;
            case bytecode::built_in_t::starts_with:
            case bytecode::built_in_t::ends_with:
                return unpaid_t::pattern;
            case bytecode::built_in_t::trim:
                return unpaid_t::text;
            case bytecode::built_in_t::to_upper:
            case bytecode::built_in_t::to_lower:
            case bytecode::built_in_t::repeat:
            case bytecode::built_in_t::join:
            case bytecode::built_in_t::pad_left:
            case bytecode::built_in_t::pad_right:
            case bytecode::built_in_t::from_bytes:
            case bytecode::built_in_t::to_bytes:
                return unpaid_t::allocation; // 22's, paid by their bytes (005-data 10)
            case bytecode::built_in_t::parse_int:
            case bytecode::built_in_t::parse_float:
                return unpaid_t::text; // a scan of the text, no allocation (10-2)
            }
            return unpaid_t::unlisted;
        }

        void destroy(outcome_t *outcome)
        {
            core::destroy(&outcome->results);
            core::destroy(&outcome->types);
            core::destroy(&outcome->areas);
            core::destroy(&outcome->area_records);
            core::destroy(&outcome->area_leaves);
            core::destroy(&outcome->elements);
            core::destroy(&outcome->area_leaf_first);
            core::destroy(&outcome->text);
            core::destroy(&outcome->message);
        }
    } // namespace evaluator
} // namespace pyco_script
