// evaluator/evaluator.cpp - the bytecode evaluator (evaluator.h). A frame is a window of one register file: a call's
// arguments are already its callee's first registers, and a return writes its values back there, where the caller's
// window began. Every instruction is decoded from the code as the VM will read it, and its operands checked against its
// frame, so a malformed program stops it rather than reading past what it holds.

#include "evaluator.h"

namespace pyco
{
    namespace evaluator
    {
        using bytecode::format_t;
        using bytecode::instruction_t;
        using bytecode::opcode_t;

        struct _frame_t
        {
            uint32_t function;
            uint32_t base; // its r0 in the register file
            uint32_t at;   // the next instruction's word offset
            uint32_t call; // the caller's call instruction's offset, for its window and result count; unused for the entry
        };

        struct _machine_t
        {
            const bytecode::program_t *program;
            core::array_t<_frame_t> frames;
            core::array_t<uint64_t> registers;
        };

        static void _trapped(const bytecode::program_t *program, outcome_t *outcome, bytecode::trap_t trap, uint32_t function, uint32_t offset)
        {
            outcome->trap = trap;
            outcome->function = function;
            outcome->offset = offset;
            outcome->range = {};
            PYCO_UNUSED(bytecode::debug_range(program, function, offset, &outcome->range));
        }

        // Grows the register file to hold a frame of `frame_size` at `base`, the registers past what it held zero.
        static bool _hold(_machine_t *machine, uint32_t base, uint32_t frame_size)
        {
            uint32_t count = machine->registers.count;
            if (base + frame_size <= count)
            {
                return true;
            }
            if (!core::resize(&machine->registers, base + frame_size))
            {
                return false;
            }
            for (uint32_t index = count; index < machine->registers.count; index++)
            {
                machine->registers.data[index] = 0;
            }
            return true;
        }

        // Whether each register an instruction names is in its frame.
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

        // A jump by `word`'s offset from the instruction's end, within the function's code.
        static bool _jump(_frame_t *frame, uint32_t at, uint32_t words, uint32_t word, uint32_t code_count)
        {
            int64_t target = bytecode::target_of(at, words, word);
            if (target < 0 || target >= code_count)
            {
                return false;
            }
            frame->at = static_cast<uint32_t>(target);
            return true;
        }

        ran_t run(const bytecode::program_t *program, uint32_t function, core::view_t<const uint64_t> arguments, const limits_t &limits, outcome_t *outcome)
        {
            const allocator_t *allocator = outcome->allocator;
            *outcome = {.allocator = allocator, .trap = bytecode::trap_t::none, .range = {}, .function = function, .offset = 0, .results = {.allocator = allocator}, .types = {.allocator = allocator}, .steps = 0, .deepest = 0};
            _machine_t machine = {.program = program, .frames = {.allocator = allocator}, .registers = {.allocator = allocator}};
            const bytecode::function_t entry = bytecode::function(program, function);
            ran_t ran = ran_t::ran;
            // The host's call of the entry counts one level, then one step (06 R5), as the IR interpreter does.
            if (limits.recursion_limit < 1)
            {
                outcome->trap = bytecode::trap_t::stack_overflow;
                outcome->range = entry.name_range;
            }
            else if (limits.step_budget < 1)
            {
                outcome->trap = bytecode::trap_t::budget_exhausted;
                outcome->range = entry.name_range;
            }
            else if (arguments.count != entry.parameters.count || entry.parameters.count > entry.frame_size)
            {
                ran = ran_t::malformed;
            }
            else if (!_hold(&machine, 0, entry.frame_size) || !core::push(&machine.frames, _frame_t{.function = function, .base = 0, .at = 0, .call = 0}))
            {
                ran = ran_t::refused;
            }
            for (uint32_t index = 0; ran == ran_t::ran && outcome->trap == bytecode::trap_t::none && index < arguments.count; index++)
            {
                machine.registers.data[index] = arguments.data[index];
            }
            outcome->steps = 1;
            outcome->deepest = 1;
            while (ran == ran_t::ran && outcome->trap == bytecode::trap_t::none && machine.frames.count > 0)
            {
                _frame_t *frame = &machine.frames.data[machine.frames.count - 1];
                const bytecode::function_t running = bytecode::function(program, frame->function);
                instruction_t instruction = {};
                uint32_t words = 0;
                uint32_t at = frame->at;
                if (!bytecode::decode(running.code.data, running.code.count, at, &instruction, &words) || !_in_frame(instruction, running.frame_size))
                {
                    ran = ran_t::malformed;
                    break;
                }
                frame->at = at + words;
                uint64_t *registers = machine.registers.data + frame->base;
                const bytecode::opcode_info_t &info = bytecode::opcode_info(instruction.opcode);
                switch (info.format)
                {
                case format_t::abc:
                case format_t::abc_count:
                case format_t::abcd:
                case format_t::ab:
                case format_t::ab_immediate:
                {
                    if (instruction.opcode == opcode_t::move)
                    {
                        registers[instruction.a] = registers[instruction.b];
                        break;
                    }
                    uint64_t result = 0;
                    core::scalar_trap_t trap = _evaluate(registers, instruction, &result);
                    if (trap != core::scalar_trap_t::none)
                    {
                        _trapped(program, outcome, bytecode::trap_of(trap), frame->function, at);
                        break;
                    }
                    registers[instruction.a] = result;
                    break;
                }
                case format_t::a_type_immediate:
                case format_t::a_type_constant:
                {
                    if (instruction.b >= bytecode::TYPE_COUNT || (info.format == format_t::a_type_constant && instruction.word >= running.constants.count))
                    {
                        ran = ran_t::malformed;
                        break;
                    }
                    bytecode::type_t type = static_cast<bytecode::type_t>(instruction.b);
                    registers[instruction.a] = info.format == format_t::a_type_immediate ? bytecode::extend(type, instruction.word) : running.constants.data[instruction.word];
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
                        PYCO_UNUSED(_evaluate(registers, instruction, &holds)); // a comparison never traps
                    }
                    bool unless = info.format == format_t::branch_registers_unless || info.format == format_t::branch_bool_unless;
                    if ((holds != 0) != unless && !_jump(frame, at, words, instruction.word, running.code.count))
                    {
                        ran = ran_t::malformed;
                    }
                    break;
                }
                case format_t::jump:
                    ran = _jump(frame, at, words, instruction.word, running.code.count) ? ran : ran_t::malformed;
                    break;
                case format_t::switch_table:
                {
                    if (instruction.word >= running.table_count)
                    {
                        ran = ran_t::malformed;
                        break;
                    }
                    bytecode::table_t table = bytecode::table(program, frame->function, instruction.word);
                    uint64_t index = registers[instruction.a] - table.low;
                    int32_t offset = index < table.count ? table.offsets[index] : table.default_offset;
                    ran = _jump(frame, at, words, static_cast<uint32_t>(offset), running.code.count) ? ran : ran_t::malformed;
                    break;
                }
                case format_t::call:
                {
                    // The depth first: a call not made is no step.
                    if (machine.frames.count + 1 > limits.recursion_limit)
                    {
                        _trapped(program, outcome, bytecode::trap_t::stack_overflow, frame->function, at);
                        break;
                    }
                    if (++outcome->steps > limits.step_budget)
                    {
                        _trapped(program, outcome, bytecode::trap_t::budget_exhausted, frame->function, at);
                        break;
                    }
                    if (instruction.word >= bytecode::function_count(program))
                    {
                        ran = ran_t::malformed;
                        break;
                    }
                    const bytecode::function_t callee = bytecode::function(program, instruction.word);
                    uint32_t base = frame->base + instruction.a;
                    if (callee.parameters.count != instruction.b || callee.results.count != instruction.c || callee.parameters.count > callee.frame_size || callee.results.count > callee.frame_size)
                    {
                        ran = ran_t::malformed;
                        break;
                    }
                    // Its arguments are already its first registers; the rest of its frame starts at zero.
                    uint32_t count = machine.registers.count;
                    if (!_hold(&machine, base, callee.frame_size) || !core::push(&machine.frames, _frame_t{.function = instruction.word, .base = base, .at = 0, .call = at}))
                    {
                        ran = ran_t::refused;
                        break;
                    }
                    for (uint32_t index = base + callee.parameters.count; index < base + callee.frame_size && index < count; index++)
                    {
                        machine.registers.data[index] = 0;
                    }
                    outcome->deepest = machine.frames.count > outcome->deepest ? machine.frames.count : outcome->deepest;
                    break;
                }
                case format_t::return_values:
                {
                    const _frame_t returning = *frame;
                    if (instruction.b != running.results.count)
                    {
                        ran = ran_t::malformed;
                        break;
                    }
                    machine.frames.count--;
                    uint64_t *window = machine.registers.data + returning.base;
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
                    for (uint32_t index = 0; index < instruction.b; index++)
                    {
                        window[index] = window[instruction.a + index];
                    }
                    break;
                }
                case format_t::step:
                    if (++outcome->steps > limits.step_budget)
                    {
                        _trapped(program, outcome, bytecode::trap_t::budget_exhausted, frame->function, at);
                    }
                    break;
                case format_t::trap:
                    if (instruction.a >= bytecode::TRAP_COUNT || instruction.a == 0)
                    {
                        ran = ran_t::malformed;
                        break;
                    }
                    _trapped(program, outcome, static_cast<bytecode::trap_t>(instruction.a), frame->function, at);
                    break;
                case format_t::extended:
                    ran = ran_t::malformed; // decoding gives the row, never `extended` itself
                    break;
                }
            }
            core::destroy(&machine.frames);
            core::destroy(&machine.registers);
            return ran;
        }

        void destroy(outcome_t *outcome)
        {
            core::destroy(&outcome->results);
            core::destroy(&outcome->types);
        }
    } // namespace evaluator
} // namespace pyco
