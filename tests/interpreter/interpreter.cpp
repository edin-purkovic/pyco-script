// interpreter/interpreter.cpp - the IR interpreter (interpreter.h). Each frame holds a slot per value of its function,
// a constant's read from the function itself; an edge's arguments move to its target's parameters in parallel; and a
// call pushes a frame on the interpreter's own stack, so no recursion of the program's reaches C's.

#include "interpreter.h"

namespace pyco_script
{
    namespace interpreter
    {
        struct _frame_t
        {
            uint32_t function;
            uint32_t base; // its values' slots in the value stack
            uint32_t block;
            uint32_t instruction; // the next one to run
            uint32_t call;        // the caller's call instruction its results go to; unused for the entry
        };

        struct _machine_t
        {
            const ir::program_t *program;
            core::array_t<_frame_t> frames;
            core::array_t<uint64_t> values;
            core::array_t<uint64_t> moved; // an edge's arguments, read before any parameter is written
        };

        static uint64_t _read(const _machine_t *machine, const _frame_t &frame, ir::value_t value)
        {
            const ir::function_t &function = machine->program->functions.data[frame.function];
            const ir::value_row_t &row = function.values.data[value._value];
            return row.kind == ir::value_kind_t::constant ? row.bits : machine->values.data[frame.base + value._value];
        }

        static ir::type_t _type(const _machine_t *machine, const _frame_t &frame, ir::value_t value)
        {
            return machine->program->functions.data[frame.function].values.data[value._value].type;
        }

        // A frame for `function`, its entry's parameters given `arguments`.
        static bool _enter(_machine_t *machine, uint32_t function, const uint64_t *arguments, uint32_t count, uint32_t call)
        {
            const ir::function_t &callee = machine->program->functions.data[function];
            uint32_t base = machine->values.count;
            if (!core::resize(&machine->values, base + callee.values.count))
            {
                return false;
            }
            const ir::block_t &entry = callee.blocks.data[0];
            for (uint32_t index = 0; index < count && index < entry.parameter_count; index++)
            {
                machine->values.data[base + entry.first_parameter + index] = arguments[index];
            }
            return core::push(&machine->frames, _frame_t{.function = function, .base = base, .block = 0, .instruction = entry.first_instruction, .call = call});
        }

        // Takes the edge: its arguments read first, then written to its target's parameters, so a swap moves right.
        static bool _take(_machine_t *machine, _frame_t *frame, uint32_t edge)
        {
            const ir::function_t &function = machine->program->functions.data[frame->function];
            const ir::edge_t &row = function.edges.data[edge];
            const ir::block_t &target = function.blocks.data[row.target];
            core::clear(&machine->moved);
            for (uint32_t index = 0; index < row.argument_count; index++)
            {
                if (!core::push(&machine->moved, _read(machine, *frame, function.arguments.data[row.first_argument + index])))
                {
                    return false;
                }
            }
            for (uint32_t index = 0; index < row.argument_count; index++)
            {
                machine->values.data[frame->base + target.first_parameter + index] = machine->moved.data[index];
            }
            frame->block = row.target;
            frame->instruction = target.first_instruction;
            return true;
        }

        static void _trapped(outcome_t *outcome, ir::trap_t trap, source::range_t range, uint32_t function)
        {
            outcome->trap = trap;
            outcome->range = range;
            outcome->function = function;
        }

        // An operation core's evaluator computes: its operands' kinds as its form reads them.
        static core::scalar_trap_t _evaluate(const _machine_t *machine, const _frame_t &frame, const ir::instruction_t &row, uint64_t *result)
        {
            const ir::function_t &function = machine->program->functions.data[frame.function];
            const ir::operation_info_t &info = ir::operation_info(row.opcode);
            const ir::value_t *operands = function.operands.data + row.first_operand;
            uint64_t bits[3] = {};
            for (uint32_t index = 0; index < row.operand_count && index < 3; index++)
            {
                bits[index] = _read(machine, frame, operands[index]);
            }
            ir::type_t first = _type(machine, frame, operands[0]);
            core::scalar_kind_t kind = ir::scalar_kind(first);
            core::scalar_kind_t other = kind;
            if (info.form == ir::form_t::shift)
            {
                other = ir::scalar_kind(_type(machine, frame, operands[1]));
            }
            else if (info.form == ir::form_t::conversion)
            {
                kind = ir::scalar_kind(function.values.data[row.first_result].type);
                other = ir::scalar_kind(first);
            }
            return core::evaluate(info.evaluation, kind, other, {.data = bits, .count = row.operand_count}, result);
        }

        ran_t run(const ir::program_t *program, uint32_t function, core::view_t<const uint64_t> arguments, const limits_t &limits, outcome_t *outcome)
        {
            const allocator_t *allocator = outcome->allocator;
            outcome->trap = ir::trap_t::none;
            outcome->range = {};
            outcome->function = function;
            outcome->results = {.allocator = allocator};
            outcome->types = {.allocator = allocator};
            outcome->steps = 0;
            outcome->deepest = 0;
            _machine_t machine = {.program = program, .frames = {.allocator = allocator}, .values = {.allocator = allocator}, .moved = {.allocator = allocator}};
            ran_t ran = ran_t::ran;
            const ir::function_t &entry = program->functions.data[function];
            // The host's call of the entry counts one level, then one step (R5).
            if (!entry.built)
            {
                ran = ran_t::unbuilt;
            }
            else if (limits.recursion_limit < 1)
            {
                _trapped(outcome, ir::trap_t::stack_overflow, entry.name, function);
            }
            else if (limits.step_budget < 1)
            {
                _trapped(outcome, ir::trap_t::budget_exhausted, entry.name, function);
            }
            else if (!_enter(&machine, function, arguments.data, arguments.count, 0))
            {
                ran = ran_t::refused;
            }
            outcome->steps = 1;
            outcome->deepest = 1;
            while (ran == ran_t::ran && outcome->trap == ir::trap_t::none && machine.frames.count > 0)
            {
                _frame_t *frame = &machine.frames.data[machine.frames.count - 1];
                const ir::function_t &running = program->functions.data[frame->function];
                uint32_t at = frame->instruction++;
                const ir::instruction_t &row = running.instructions.data[at];
                const ir::operation_info_t &info = ir::operation_info(row.opcode);
                const ir::value_t *operands = running.operands.data + row.first_operand;
                switch (info.form)
                {
                case ir::form_t::step:
                    if (++outcome->steps > limits.step_budget)
                    {
                        _trapped(outcome, ir::trap_t::budget_exhausted, row.range, frame->function);
                    }
                    break;
                case ir::form_t::call:
                {
                    // The depth first: a call not made is no step.
                    if (machine.frames.count + 1 > limits.recursion_limit)
                    {
                        _trapped(outcome, ir::trap_t::stack_overflow, row.range, frame->function);
                        break;
                    }
                    if (++outcome->steps > limits.step_budget)
                    {
                        _trapped(outcome, ir::trap_t::budget_exhausted, row.range, frame->function);
                        break;
                    }
                    if (!program->functions.data[row.immediate].built)
                    {
                        ran = ran_t::unbuilt;
                        break;
                    }
                    core::clear(&machine.moved);
                    for (uint32_t index = 0; index < row.operand_count && ran == ran_t::ran; index++)
                    {
                        ran = core::push(&machine.moved, _read(&machine, *frame, operands[index])) ? ran : ran_t::refused;
                    }
                    // The arguments are copied out, since entering may move the value stack.
                    core::array_t<uint64_t> passed = {.allocator = allocator};
                    bool copied = ran == ran_t::ran && core::resize(&passed, machine.moved.count);
                    for (uint32_t index = 0; copied && index < machine.moved.count; index++)
                    {
                        passed.data[index] = machine.moved.data[index];
                    }
                    if (!copied || !_enter(&machine, row.immediate, passed.data, passed.count, at))
                    {
                        ran = ran_t::refused;
                    }
                    core::destroy(&passed);
                    outcome->deepest = machine.frames.count > outcome->deepest ? machine.frames.count : outcome->deepest;
                    break;
                }
                case ir::form_t::jump:
                    ran = _take(&machine, frame, row.first_edge) ? ran : ran_t::refused;
                    break;
                case ir::form_t::branch:
                    ran = _take(&machine, frame, row.first_edge + (_read(&machine, *frame, operands[0]) != 0 ? 0 : 1)) ? ran : ran_t::refused;
                    break;
                case ir::form_t::switch_branch:
                {
                    uint64_t selector = _read(&machine, *frame, operands[0]);
                    uint32_t taken = row.edge_count - 1;
                    for (uint32_t index = 0; index + 1 < row.edge_count && taken == row.edge_count - 1; index++)
                    {
                        taken = _read(&machine, *frame, operands[1 + index]) == selector ? index : taken;
                    }
                    ran = _take(&machine, frame, row.first_edge + taken) ? ran : ran_t::refused;
                    break;
                }
                case ir::form_t::return_values:
                {
                    const _frame_t returning = *frame;
                    core::clear(&machine.moved);
                    for (uint32_t index = 0; index < row.operand_count && ran == ran_t::ran; index++)
                    {
                        ran = core::push(&machine.moved, _read(&machine, returning, operands[index])) ? ran : ran_t::refused;
                    }
                    machine.frames.count--;
                    machine.values.count = returning.base;
                    if (machine.frames.count == 0)
                    {
                        for (uint32_t index = 0; index < row.operand_count && ran == ran_t::ran; index++)
                        {
                            bool kept = core::push(&outcome->results, machine.moved.data[index]) && core::push(&outcome->types, _type(&machine, returning, operands[index]));
                            ran = kept ? ran : ran_t::refused;
                        }
                        break;
                    }
                    const _frame_t &caller = machine.frames.data[machine.frames.count - 1];
                    const ir::instruction_t &call = program->functions.data[caller.function].instructions.data[returning.call];
                    for (uint32_t index = 0; index < call.result_count && index < row.operand_count; index++)
                    {
                        machine.values.data[caller.base + call.first_result + index] = machine.moved.data[index];
                    }
                    break;
                }
                case ir::form_t::trap:
                    _trapped(outcome, static_cast<ir::trap_t>(row.immediate), row.range, frame->function);
                    break;
                default:
                {
                    uint64_t result = 0;
                    core::scalar_trap_t trap = _evaluate(&machine, *frame, row, &result);
                    if (trap != core::scalar_trap_t::none)
                    {
                        _trapped(outcome, ir::trap_of(trap), row.range, frame->function);
                        break;
                    }
                    machine.values.data[frame->base + row.first_result] = result;
                    break;
                }
                }
            }
            core::destroy(&machine.frames);
            core::destroy(&machine.values);
            core::destroy(&machine.moved);
            return ran;
        }

        void destroy(outcome_t *outcome)
        {
            core::destroy(&outcome->results);
            core::destroy(&outcome->types);
        }

        static bool _differs(core::string_builder_t *difference, const char *what, uint64_t first, uint64_t second)
        {
            return core::append(difference, core::text(what)) && core::append(difference, core::text(" ")) && core::append_unsigned(difference, first) && core::append(difference, core::text(" and ")) &&
                   core::append_unsigned(difference, second);
        }

        bool same(const outcome_t *first, const outcome_t *second, core::string_builder_t *difference)
        {
            if (first->trap != second->trap)
            {
                PYCO_SCRIPT_UNUSED(core::append(difference, core::text("one ")) && core::append(difference, first->trap == ir::trap_t::none ? core::text("returned") : ir::trap_name(first->trap)) &&
                                   core::append(difference, core::text(", the other ")) && core::append(difference, second->trap == ir::trap_t::none ? core::text("returned") : ir::trap_name(second->trap)));
                return false;
            }
            if (first->trap != ir::trap_t::none && (first->function != second->function || first->range.start._value != second->range.start._value || first->range.end._value != second->range.end._value))
            {
                PYCO_SCRIPT_UNUSED(core::append(difference, core::text("the trap is in function ")) && core::append_unsigned(difference, first->function) && core::append(difference, core::text(" at location ")) &&
                                   core::append_unsigned(difference, first->range.start._value) && core::append(difference, core::text(", and in function ")) && core::append_unsigned(difference, second->function) &&
                                   core::append(difference, core::text(" at location ")) && core::append_unsigned(difference, second->range.start._value));
                return false;
            }
            if (first->results.count != second->results.count)
            {
                PYCO_SCRIPT_UNUSED(_differs(difference, "the result counts are", first->results.count, second->results.count));
                return false;
            }
            for (uint32_t index = 0; index < first->results.count; index++)
            {
                if (first->results.data[index] != second->results.data[index] || !ir::same(first->types.data[index], second->types.data[index]))
                {
                    PYCO_SCRIPT_UNUSED(_differs(difference, "a result's bits are", first->results.data[index], second->results.data[index]));
                    return false;
                }
            }
            if (first->steps != second->steps)
            {
                PYCO_SCRIPT_UNUSED(_differs(difference, "the steps are", first->steps, second->steps));
                return false;
            }
            if (first->deepest != second->deepest)
            {
                PYCO_SCRIPT_UNUSED(_differs(difference, "the deepest levels are", first->deepest, second->deepest));
                return false;
            }
            return true;
        }
    } // namespace interpreter
} // namespace pyco_script
