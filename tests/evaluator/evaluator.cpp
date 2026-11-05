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

        struct _area_t
        {
            uint32_t record;
            uint32_t first;
            uint8_t written;
            bool result;
        };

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
            core::array_t<uint8_t> areas;
            core::array_t<_area_t> area_list;
            core::array_t<_field_t> fields;
            uint64_t walk[2 * bytecode::RECORD_DEPTH_MAXIMUM]; // (record << 32 | field) and its offset, two words an entry
            uint32_t walk_count;
            uint32_t serials;
        };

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

        // A trap at the instruction at `offset` of `function`, or, `at_entry`, at the function's entry, reported at the
        // instruction's debug range, or at the function's name range. With debug info that range is found, and in
        // order, its start at most its end (R1's 12, as amended at 08-2's table).
        static void _trapped(_machine_t *machine, outcome_t *outcome, bytecode::trap_t trap, uint32_t function, uint32_t offset, bool at_entry)
        {
            const bytecode::program_t *program = machine->program;
            outcome->trap = trap;
            outcome->function = function;
            outcome->offset = offset;
            outcome->range = {};
            bool found = true;
            if (at_entry)
            {
                outcome->range = bytecode::function(program, function).name_range;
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
                return instruction.a < frame_size && instruction.b < frame_size && instruction.c < frame_size;
            case format_t::abcd:
                return instruction.a < frame_size && instruction.b < frame_size && instruction.c < frame_size && instruction.d < frame_size;
            case format_t::ab:
            case format_t::ab_immediate:
            case format_t::branch_registers:
            case format_t::branch_registers_unless:
                return instruction.a < frame_size && instruction.b < frame_size;
            case format_t::a_type_immediate:
            case format_t::a_type_constant:
            case format_t::branch_short:
            case format_t::branch_bool:
            case format_t::branch_bool_unless:
            case format_t::switch_table:
                return instruction.a < frame_size;
            case format_t::call:
                return static_cast<uint32_t>(instruction.a) + (instruction.b > instruction.c ? instruction.b : instruction.c) <= frame_size;
            case format_t::return_values:
                return static_cast<uint32_t>(instruction.a) + instruction.b <= frame_size;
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

        static bool _is_memory(format_t format)
        {
            return format == format_t::frame_load || format == format_t::frame_store || format == format_t::through_load || format == format_t::through_store || format == format_t::address_of ||
                   format == format_t::memory_copy || format == format_t::memory_constant || format == format_t::memory_zero || format == format_t::memory_compare || format == format_t::memory_field ||
                   format == format_t::memory_case;
        }

        // Every register an instruction reads written on every path to it, so since its frame began, and its set within
        // the type its row reads it as, as the verifier holds them: a call's arguments within its callee's parameters'
        // types, a return's values within its function's results', and every other read within the row's operand
        // class, abc_count's count within `integer` (R1's 9).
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
                    bool counted = info.format == format_t::abc_count && read == 1;
                    uint8_t shadow = shadows[reads.reads[read]];
                    // A move carries a reference as it is (plans/005-data 01 R17); every other read is a set.
                    held = (instruction.opcode == opcode_t::move && _is_reference(shadow)) || (_is_set(shadow) && bytecode::set_in_class(counted ? bytecode::type_class_t::integer : info.operands, _set_of(shadow)));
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

        // The records inside the block, each of a kind, each field a scalar or an earlier record (R1's 1 and the memory
        // assumption), an enum's each an earlier struct record no other case or enum lists, from 1 to CASES_MAXIMUM of
        // them (005/03 C6), then laid out, each below MEMORY_BYTES_MAXIMUM. False when the allocator refused; a broken
        // assumption stops the run.
        static bool _lay_out(_machine_t *machine)
        {
            const bytecode::program_t *program = machine->program;
            uint32_t count = bytecode::record_count(program);
            if (!core::resize(&machine->payload_enumerations, count) || !core::resize(&machine->payload_cases, count))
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
                // that no other lists.
                bool enumeration = row.kind == bytecode::record_kind_t::enumeration;
                bool optional = row.kind == bytecode::record_kind_t::optional;
                if (!_assumed(machine, assumption_t::memory, !enumeration || (types.count > 0 && types.count <= bytecode::CASES_MAXIMUM)) || !_assumed(machine, assumption_t::memory, !optional || types.count == 1))
                {
                    return true;
                }
                for (uint32_t field = 0; field < types.count; field++)
                {
                    uint32_t type = types.data[field];
                    bool earlier = type >= bytecode::RECORD_BASE && type - bytecode::RECORD_BASE < index;
                    if (!_assumed(machine, assumption_t::memory, earlier || (!enumeration && !optional && type < bytecode::TYPE_COUNT)))
                    {
                        return true;
                    }
                    if (enumeration || optional)
                    {
                        uint32_t payload = type - bytecode::RECORD_BASE;
                        if (!_assumed(machine, assumption_t::memory, bytecode::record(program, payload).kind == bytecode::record_kind_t::structure && machine->payload_enumerations.data[payload] == bytecode::NO_RECORD))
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
            }
            return true;
        }

        static uint64_t _record_size(const _machine_t *machine, uint32_t record)
        {
            return machine->layouts.data[record].size;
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
                core::view_t<const uint32_t> types = bytecode::record(machine->program, record).fields;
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
                others = others || slot.kind != bytecode::slot_kind_t::memory;
                if (!_assumed(machine, assumption_t::memory, held))
                {
                    return false;
                }
            }
            return _assumed(machine, assumption_t::memory, function.memory_size <= bytecode::MEMORY_BYTES_MAXIMUM);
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

        // What a reference names: a frame's memory slot, by the frame's serial and the slot's index, or the entry
        // caller's struct, serial 0 and its index. Its bytes' first index in `memory` or `areas`, its record and its
        // written flag. False when it names no live slot.
        struct _referred_t
        {
            uint8_t *bytes;
            uint32_t record;
            uint8_t *written;
            bool field; // a field's, whose slot's written flag it never sets (R22a)
        };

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

        // Whether a struct constant has one form, into `canonical`: each field canonical for its type, and every byte
        // no field covers zero (AQ67), walked on the walk stack (K3), the fields in increasing offset. Always true: the
        // stack is the machine's own.
        // A struct's scalars in field order from its bytes, appended to `leaves`, each its field's canonical bits: the
        // records' walk on the machine's stack, at most RECORD_DEPTH_MAXIMUM deep (R21). An enum's as the IR holds it
        // (005/03 R9): its tag, then every case's payload, its tag's case from the union and every other zero, an
        // entry at _ZEROS.
        constexpr uint64_t _ZEROS = UINT64_MAX;

        static bool _leaves_of(_machine_t *machine, uint32_t record, const uint8_t *bytes, core::array_t<uint64_t> *leaves)
        {
            machine->walk_count = 0;
            _push_walk(machine, uint64_t(record) << 32, 0);
            while (machine->walk_count > 0)
            {
                uint64_t &top = machine->walk[machine->walk_count - 2];
                uint64_t base = machine->walk[machine->walk_count - 1];
                uint32_t held = static_cast<uint32_t>(top >> 32);
                uint32_t field = static_cast<uint32_t>(top);
                core::view_t<const uint32_t> types = bytecode::record(machine->program, held).fields;
                if (field == types.count && _is_optional(machine, held))
                {
                    // An optional as the IR holds it: its payload's leaves, then its presence (005/04 R5).
                    top++;
                    if (!core::push(leaves, base == _ZEROS ? uint64_t{0} : uint64_t{bytes[base + _presence_of(machine, held)]}))
                    {
                        return false;
                    }
                    continue;
                }
                if (field >= types.count)
                {
                    machine->walk_count -= 2;
                    continue;
                }
                top++;
                uint64_t at = base == _ZEROS ? _ZEROS : base + machine->offsets.data[machine->field_first.data[held] + field];
                uint32_t type = types.data[field];
                if (_is_enumeration(machine, held))
                {
                    uint32_t tag = base == _ZEROS ? 0 : static_cast<uint32_t>(_field_bits(bytes + base, static_cast<uint32_t>(bytecode::type_t::uint32)));
                    if (field == 0 && !core::push(leaves, uint64_t{tag}))
                    {
                        return false;
                    }
                    _push_walk(machine, uint64_t(type - bytecode::RECORD_BASE) << 32, field == tag ? at : _ZEROS);
                    continue;
                }
                if (type < bytecode::TYPE_COUNT)
                {
                    if (!core::push(leaves, at == _ZEROS ? 0 : _field_bits(bytes + at, type)))
                    {
                        return false;
                    }
                    continue;
                }
                _push_walk(machine, uint64_t(type - bytecode::RECORD_BASE) << 32, at);
            }
            return true;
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
                if (field >= types.count)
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
                uint64_t at = base + machine->offsets.data[machine->field_first.data[held] + field];
                uint32_t type = types.data[field];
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
        // then their values where both have one (005/04 R6).
        static bool _equal(_machine_t *machine, uint32_t record, const uint8_t *left, const uint8_t *right, bool *equal)
        {
            *equal = true;
            machine->walk_count = 0;
            _push_walk(machine, uint64_t(record) << 32, 0);
            while (machine->walk_count > 0 && *equal)
            {
                uint64_t &top = machine->walk[machine->walk_count - 2];
                uint64_t base = machine->walk[machine->walk_count - 1];
                uint32_t held = static_cast<uint32_t>(top >> 32);
                uint32_t field = static_cast<uint32_t>(top);
                core::view_t<const uint32_t> types = bytecode::record(machine->program, held).fields;
                if (field == types.count)
                {
                    machine->walk_count -= 2;
                    continue;
                }
                if (_is_optional(machine, held))
                {
                    top = uint64_t(held) << 32 | types.count;
                    uint64_t presence = base + _presence_of(machine, held);
                    *equal = left[presence] == right[presence];
                    if (*equal && left[presence] != 0)
                    {
                        _push_walk(machine, uint64_t(types.data[0] - bytecode::RECORD_BASE) << 32, base);
                    }
                    continue;
                }
                if (_is_enumeration(machine, held))
                {
                    top = uint64_t(held) << 32 | types.count;
                    uint64_t tag = _field_bits(left + base, static_cast<uint32_t>(bytecode::type_t::uint32));
                    *equal = tag == _field_bits(right + base, static_cast<uint32_t>(bytecode::type_t::uint32));
                    if (*equal)
                    {
                        _push_walk(machine, uint64_t(types.data[tag] - bytecode::RECORD_BASE) << 32, base + machine->offsets.data[machine->field_first.data[held] + tag]);
                    }
                    continue;
                }
                top++;
                uint64_t at = base + machine->offsets.data[machine->field_first.data[held] + field];
                uint32_t type = types.data[field];
                if (type < bytecode::TYPE_COUNT)
                {
                    uint64_t operands[2] = {_field_bits(left + at, type), _field_bits(right + at, type)};
                    uint64_t result = 0;
                    core::scalar_kind_t kind = bytecode::scalar_kind(static_cast<bytecode::type_t>(type));
                    PYCO_SCRIPT_UNUSED(core::evaluate(core::operation_t::equal, kind, kind, {.data = operands, .count = 2}, &result)); // equality never traps
                    *equal = result != 0;
                    continue;
                }
                _push_walk(machine, uint64_t(type - bytecode::RECORD_BASE) << 32, at);
            }
            return true;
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
                        .area_leaf_first = {.allocator = allocator}};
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
                                  .areas = {.allocator = allocator},
                                  .area_list = {.allocator = allocator},
                                  .fields = {.allocator = allocator},
                                  .walk = {},
                                  .walk_count = 0,
                                  .serials = 1};
            ran_t ran = ran_t::ran;
            const bytecode::function_t entry = bytecode::function(program, function);
            bool refused = !_mark_starts(&machine) || !_lay_out(&machine);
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
                     !core::push(&machine.frames, _frame_t{.function = function, .base = 0, .at = 0, .call = 0, .since = 0, .serial = machine.serials++, .memory_first = 0, .slot_first = 0, .result_first = 0, .result_count = 0, .field_first = 0}))
            {
                ran = ran_t::refused;
            }
            if (ran == ran_t::ran && machine.frames.count == 1)
            {
                memset(machine.memory.data, 0, machine.memory.count);
                memset(machine.written.data, 0, machine.written.count);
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
                // A call's callee and counts, and a return's count, before what they read: R1's 8 before its 9.
                bool callee_known = info.format != format_t::call || _assumed(&machine, assumption_t::calls, instruction.word < bytecode::function_count(program));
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
                switch (info.format)
                {
                case format_t::abc:
                case format_t::abc_count:
                case format_t::abcd:
                case format_t::ab:
                case format_t::ab_immediate:
                {
                    if (info.format == format_t::ab_immediate)
                    {
                        bytecode::type_t type = static_cast<bytecode::type_t>(static_cast<uint32_t>(info.result) - 1);
                        if (!_assumed(&machine, assumption_t::immediates, bytecode::is_canonical(type, bytecode::extend(type, instruction.word))))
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
                case format_t::call:
                {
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
                    const bytecode::function_t callee = bytecode::function(program, instruction.word);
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
                    uint32_t callee_addresses = 0;
                    bool held = true;
                    for (uint32_t slot = 0; slot < instruction.b && held; slot++)
                    {
                        if (callee.parameters.data[slot] != bytecode::type_t::address)
                        {
                            continue;
                        }
                        bool result = callee_addresses >= callee_structs;
                        uint32_t declared = result ? _slot_of(callee, bytecode::slot_kind_t::result, callee_addresses - callee_structs) : _slot_of(callee, bytecode::slot_kind_t::parameter, callee_addresses);
                        callee_addresses++;
                        bool writes = result || (slot < callee.modes.count && callee.modes.data[slot] == bytecode::parameter_mode_t::mutable_reference);
                        _referred_t referred = {};
                        uint8_t shadow = shadows[instruction.a + slot];
                        held = _assumed(&machine, assumption_t::memory, declared != UINT32_MAX && (!writes || shadow == _MUTABLE) && _resolve(&machine, registers[instruction.a + slot], &referred) &&
                                                                            referred.record == callee.slots.data[declared].record && (result || *referred.written != 0) && !(result && referred.field));
                        if (held)
                        {
                            shadows[instruction.a + slot] = writes ? _MUTABLE : _READ_ONLY;
                            if (result && !core::push(&machine.result_references, registers[instruction.a + slot]))
                            {
                                ran = ran_t::refused;
                                held = false;
                            }
                        }
                    }
                    if (!held)
                    {
                        break;
                    }
                    // Its arguments are already its first registers; the rest of its frame starts at zero, unwritten.
                    uint32_t count = machine.registers.count;
                    uint32_t memory_first = machine.memory.count;
                    uint32_t slot_first = machine.written.count;
                    if (uint64_t(memory_first) + callee.memory_size > UINT32_MAX || !_hold(&machine, base, callee.frame_size) || !core::resize(&machine.memory, memory_first + callee.memory_size) ||
                        !core::resize(&machine.written, slot_first + callee.slots.count) ||
                        !core::push(&machine.frames, _frame_t{.function = instruction.word,
                                                              .base = base,
                                                              .at = 0,
                                                              .call = at,
                                                              .since = 0,
                                                              .serial = machine.serials++,
                                                              .memory_first = memory_first,
                                                              .slot_first = slot_first,
                                                              .result_first = result_first,
                                                              .result_count = machine.result_references.count - result_first,
                                                              .field_first = machine.fields.count}))
                    {
                        ran = ran_t::refused;
                        break;
                    }
                    memset(machine.memory.data + memory_first, 0, callee.memory_size);
                    memset(machine.written.data + slot_first, 0, callee.slots.count);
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
                    machine.memory.count = returning.memory_first;
                    machine.written.count = returning.slot_first;
                    machine.result_references.count = returning.result_first;
                    machine.fields.count = returning.field_first;
                    machine.frames.count--;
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
                            kept = kept && core::push(&outcome->area_leaf_first, outcome->area_leaves.count) && _leaves_of(&machine, area.record, machine.areas.data + area.first, &outcome->area_leaves);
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
                case format_t::trap:
                    if (!_assumed(&machine, assumption_t::traps, instruction.a != 0 && instruction.a < bytecode::TRAP_COUNT && (info.traps & bytecode::trap_bit(static_cast<bytecode::trap_t>(instruction.a))) != 0))
                    {
                        break;
                    }
                    _trapped(&machine, outcome, static_cast<bytecode::trap_t>(instruction.a), frame->function, at, false);
                    break;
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
                        !_assumed(&machine, assumption_t::memory, _field_at(&machine, referred.record, instruction.word, type, storing) && *referred.written != 0))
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
                    uint64_t size = _record_size(&machine, target.record);
                    if (info.format == format_t::memory_constant)
                    {
                        if (!_assumed(&machine, assumption_t::operands, instruction.word < bytecode::memory_constant_count(program)))
                        {
                            break;
                        }
                        bytecode::memory_constant_t constant = bytecode::memory_constant(program, instruction.word);
                        bool canonical = false;
                        if (!_assumed(&machine, assumption_t::structure, _inside(&machine, constant.bytes.data, constant.bytes.count)) ||
                            !_assumed(&machine, assumption_t::memory, constant.record == target.record && constant.bytes.count == size))
                        {
                            break;
                        }
                        if (!_constant_canonical(&machine, constant.record, constant.bytes.data, &canonical))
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
                        memcpy(target.bytes, constant.bytes.data, static_cast<size_t>(size));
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
                    if (info.format == format_t::memory_zero)
                    {
                        memset(target.bytes, 0, static_cast<size_t>(size));
                        *target.written = 1;
                        break;
                    }
                    _referred_t source = {};
                    if (!_assumed(&machine, assumption_t::memory, _is_reference(shadows[instruction.b]) && _resolve(&machine, registers[instruction.b], &source) && source.record == target.record && *source.written != 0))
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
                        from = machine.fields.data[static_cast<uint32_t>(base)].offset;
                        base = machine.fields.data[static_cast<uint32_t>(base)].base;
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
                    if (!_assumed(&machine, assumption_t::memory, _is_reference(shadows[instruction.b]) && _is_reference(shadows[instruction.c]) && _resolve(&machine, registers[instruction.b], &left) &&
                                                                       _resolve(&machine, registers[instruction.c], &right) && left.record == record && right.record == record && *left.written != 0 && *right.written != 0))
                    {
                        break;
                    }
                    bool equal = false;
                    if (!_equal(&machine, record, left.bytes, right.bytes, &equal))
                    {
                        ran = ran_t::refused;
                        break;
                    }
                    registers[instruction.a] = equal == (instruction.opcode == opcode_t::equal_records) ? 1 : 0;
                    shadows[instruction.a] = _shadow_of(bytecode::type_set_t::boolean);
                    break;
                }
                case format_t::extended:
                    PYCO_SCRIPT_UNUSED(_assumed(&machine, assumption_t::decoding, false)); // decoding gives the row, never `extended`
                    break;
                }
            }
            // A broken assumption, the entry's included, ends the run as its mode says: no refusal follows one.
            if (machine.broken != assumption_t::none && ran != ran_t::refused)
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
            core::destroy(&machine.areas);
            core::destroy(&machine.area_list);
            core::destroy(&machine.fields);
            return ran;
        }

        void destroy(outcome_t *outcome)
        {
            core::destroy(&outcome->results);
            core::destroy(&outcome->types);
            core::destroy(&outcome->areas);
            core::destroy(&outcome->area_records);
            core::destroy(&outcome->area_leaves);
            core::destroy(&outcome->area_leaf_first);
        }
    } // namespace evaluator
} // namespace pyco_script
