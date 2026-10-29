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

        static const char *const ASSUMPTION_NAMES[] = {"none", "structure", "decoding", "falls_off", "targets", "registers", "operands", "immediates", "calls", "types", "traps", "counts", "debug"};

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
                const bytecode::function_t callee = bytecode::function(machine->program, instruction.word);
                for (uint32_t slot = 0; slot < instruction.b && held; slot++)
                {
                    held = bytecode::set_within(_set_of(shadows[instruction.a + slot]), callee.parameters.data[slot]);
                }
            }
            else if (info.format == format_t::return_values)
            {
                for (uint32_t slot = 0; slot < instruction.b && held; slot++)
                {
                    held = bytecode::set_within(_set_of(shadows[instruction.a + slot]), running.results.data[slot]);
                }
            }
            else
            {
                for (uint32_t read = 0; read < reads.read_count && held; read++)
                {
                    bool counted = info.format == format_t::abc_count && read == 1;
                    held = bytecode::set_in_class(counted ? bytecode::type_class_t::integer : info.operands, _set_of(shadows[reads.reads[read]]));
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
                        .broken = assumption_t::none};
            _machine_t machine = {.program = program,
                                  .frames = {.allocator = allocator},
                                  .registers = {.allocator = allocator},
                                  .shadows = {.allocator = allocator},
                                  .starts = {.allocator = allocator},
                                  .code = nullptr,
                                  .broken = assumption_t::none};
            ran_t ran = ran_t::ran;
            const bytecode::function_t entry = bytecode::function(program, function);
            bool refused = !_mark_starts(&machine);
            // The host's call of the entry counts one level, then one step (06 R5), as the IR interpreter does.
            if (refused)
            {
                ran = ran_t::refused;
            }
            else if (!_function_holds(&machine, entry) || !_assumed(&machine, assumption_t::calls, arguments.count == entry.parameters.count))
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
            else if (!_hold(&machine, 0, entry.frame_size) || !core::push(&machine.frames, _frame_t{.function = function, .base = 0, .at = 0, .call = 0, .since = 0}))
            {
                ran = ran_t::refused;
            }
            for (uint32_t index = 0; ran == ran_t::ran && outcome->trap == bytecode::trap_t::none && index < arguments.count; index++)
            {
                machine.registers.data[index] = arguments.data[index];
                machine.shadows.data[index] = _shadow_of(bytecode::type_set(entry.parameters.data[index]));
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
                    // Its arguments are already its first registers; the rest of its frame starts at zero, unwritten.
                    uint32_t count = machine.registers.count;
                    if (!_hold(&machine, base, callee.frame_size) || !core::push(&machine.frames, _frame_t{.function = instruction.word, .base = base, .at = 0, .call = at, .since = 0}))
                    {
                        ran = ran_t::refused;
                        break;
                    }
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
            return ran;
        }

        void destroy(outcome_t *outcome)
        {
            core::destroy(&outcome->results);
            core::destroy(&outcome->types);
        }
    } // namespace evaluator
} // namespace pyco_script
