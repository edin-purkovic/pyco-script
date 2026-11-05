// interpreter/interpreter.cpp - the IR interpreter (interpreter.h). Each frame holds a slot per value of its function,
// a constant's read from the function itself; an edge's arguments move to its target's parameters in parallel; and a
// call pushes a frame on the interpreter's own stack, so no recursion of the program's reaches C's.
//
// A struct's slot (005/01 R3) is its scalars in field order, by field index, never the runtime's bytes: a frame's own
// slots in the machine's `leaves` above its caller's, and a parameter's or a result's bound to the place in its
// caller's leaves the call names, which never moves, since leaves are indices. A frame's leaves go when it returns.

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
            uint32_t bindings;    // its function's slots' first leaves, from here on in `bindings`
            uint32_t leaves;      // its own slots' leaves, from here on in `leaves`
        };

        struct _machine_t
        {
            const ir::program_t *program;
            core::array_t<_frame_t> frames;
            core::array_t<uint64_t> values;
            core::array_t<uint64_t> moved; // an edge's arguments, read before any parameter is written
            core::array_t<uint32_t> bindings;
            core::array_t<uint64_t> leaves;
        };

        // The leaf an instruction's access at `index` reaches.
        static uint32_t _leaf(const _machine_t *machine, const _frame_t &frame, const ir::instruction_t &row, uint32_t index)
        {
            const ir::function_t &function = machine->program->functions.data[frame.function];
            const ir::access_t &access = function.accesses.data[row.first_access + index];
            uint32_t leaf = 0;
            ir::access_type(machine->program, &function, access, &leaf);
            return machine->bindings.data[frame.bindings + access.slot] + leaf;
        }

        static ir::type_t _access_type(const _machine_t *machine, const _frame_t &frame, const ir::instruction_t &row, uint32_t index)
        {
            const ir::function_t &function = machine->program->functions.data[frame.function];
            uint32_t leaf = 0;
            return ir::access_type(machine->program, &function, function.accesses.data[row.first_access + index], &leaf);
        }

        // Whether two records of `type` at leaves `left` and `right` are equal (11 "Equality"): field by field in
        // declaration order, each scalar by core's `equal`, so a float is IEEE's, but an optional by its presence and
        // then, when both are present, its value (005/04 R6), so an empty one's value is never read. On a stack of the
        // records open, their next field and their first leaves (K3).
        static bool _equal_records(const ir::program_t *program, ir::type_t type, const uint64_t *left, const uint64_t *right, const allocator_t *allocator, bool *equal)
        {
            struct open_t
            {
                ir::type_t type;
                uint32_t next;
                uint32_t leaf; // its first, from `left` and `right`
            };
            core::array_t<open_t> open = {.allocator = allocator};
            bool kept = core::push(&open, {.type = type, .next = 0, .leaf = 0});
            *equal = true;
            while (kept && open.count > 0 && *equal)
            {
                open_t &top = open.data[open.count - 1];
                const ir::structure_t &row = ir::structure(program, top.type);
                if (top.next == 0 && row.kind == ir::structure_kind_t::optional)
                {
                    // Its presence, then its value only where both have one.
                    uint32_t presence = top.leaf + program->field_leaves.data[row.first_field + ir::OPTIONAL_PRESENCE];
                    *equal = left[presence] == right[presence];
                    if (left[presence] == 0 || !*equal)
                    {
                        open.count--;
                        continue;
                    }
                    top.next = row.field_count - 1; // its value alone, below
                    ir::type_t value = program->fields.data[row.first_field + ir::OPTIONAL_PAYLOAD];
                    uint32_t at = top.leaf + program->field_leaves.data[row.first_field + ir::OPTIONAL_PAYLOAD];
                    if (ir::is_structure(value))
                    {
                        kept = core::push(&open, {.type = value, .next = 0, .leaf = at});
                        continue;
                    }
                    uint64_t bits[2] = {left[at], right[at]};
                    uint64_t result = 0;
                    PYCO_SCRIPT_UNUSED(core::evaluate(core::operation_t::equal, ir::scalar_kind(value), ir::scalar_kind(value), {.data = bits, .count = 2}, &result)); // equality never traps
                    *equal = result != 0;
                    continue;
                }
                if (top.next == row.field_count)
                {
                    open.count--;
                    continue;
                }
                uint32_t field = top.next++;
                ir::type_t field_type = program->fields.data[row.first_field + field];
                uint32_t at = top.leaf + program->field_leaves.data[row.first_field + field];
                if (ir::is_structure(field_type))
                {
                    kept = core::push(&open, {.type = field_type, .next = 0, .leaf = at});
                    continue;
                }
                uint64_t bits[2] = {left[at], right[at]};
                uint64_t result = 0;
                PYCO_SCRIPT_UNUSED(core::evaluate(core::operation_t::equal, ir::scalar_kind(field_type), ir::scalar_kind(field_type), {.data = bits, .count = 2}, &result));
                *equal = result != 0;
            }
            core::destroy(&open);
            return kept;
        }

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

        // A frame for `function`, its entry's parameters given `arguments`, its own slots' leaves zero, and its
        // parameters' and results' slots bound to `places`' leaves, the struct parameters' in order, then the results'.
        static bool _enter(_machine_t *machine, uint32_t function, const uint64_t *arguments, uint32_t count, uint32_t call, const uint32_t *places, uint32_t parameters)
        {
            const ir::program_t *program = machine->program;
            const ir::function_t &callee = program->functions.data[function];
            uint32_t base = machine->values.count;
            uint32_t bindings = machine->bindings.count;
            uint32_t leaves = machine->leaves.count;
            if (!core::resize(&machine->values, base + callee.values.count) || !core::resize(&machine->bindings, bindings + callee.slots.count))
            {
                return false;
            }
            for (uint32_t slot = 1; slot < callee.slots.count; slot++)
            {
                const ir::slot_t &row = callee.slots.data[slot];
                if (row.kind == ir::slot_kind_t::parameter || row.kind == ir::slot_kind_t::result)
                {
                    machine->bindings.data[bindings + slot] = places[row.kind == ir::slot_kind_t::parameter ? row.index : parameters + row.index];
                    continue;
                }
                machine->bindings.data[bindings + slot] = machine->leaves.count;
                if (!core::resize(&machine->leaves, machine->leaves.count + ir::leaf_count(program, row.type)))
                {
                    return false;
                }
            }
            const ir::block_t &entry = callee.blocks.data[0];
            for (uint32_t index = 0; index < count && index < entry.parameter_count; index++)
            {
                machine->values.data[base + entry.first_parameter + index] = arguments[index];
            }
            return core::push(&machine->frames, _frame_t{.function = function, .base = base, .block = 0, .instruction = entry.first_instruction, .call = call, .bindings = bindings, .leaves = leaves});
        }

        // The struct parameters and results of a function's signature.
        static void _structures(const ir::program_t *program, uint32_t function, uint32_t *parameters, uint32_t *results)
        {
            const ir::signature_t &signature = program->functions.data[function].signature;
            const ir::type_t *types = program->types.data + signature.first_type;
            *parameters = 0;
            *results = 0;
            for (uint32_t index = 0; index < signature.parameter_count; index++)
            {
                *parameters += ir::is_structure(types[index]) ? 1 : 0;
            }
            for (uint32_t index = 0; index < signature.result_count - signature.write_back_count; index++)
            {
                *results += ir::is_structure(types[signature.parameter_count + index]) ? 1 : 0;
            }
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
            _machine_t machine = {.program = program,
                                  .frames = {.allocator = allocator},
                                  .values = {.allocator = allocator},
                                  .moved = {.allocator = allocator},
                                  .bindings = {.allocator = allocator},
                                  .leaves = {.allocator = allocator}};
            ran_t ran = ran_t::ran;
            const ir::function_t &entry = program->functions.data[function];
            // The entry's struct parameters and results are the host's: leaves of their own, below every frame's, a
            // parameter's zero (its type's zero), a result's read when the entry returns.
            core::array_t<uint32_t> places = {.allocator = allocator};
            uint32_t structure_parameters = 0;
            uint32_t structure_results = 0;
            _structures(program, function, &structure_parameters, &structure_results);
            const ir::type_t *signature_types = program->types.data + entry.signature.first_type;
            for (uint32_t index = 0; index < entry.signature.parameter_count + entry.signature.result_count && ran == ran_t::ran; index++)
            {
                if (ir::is_structure(signature_types[index]) && index < entry.signature.parameter_count + entry.signature.result_count - entry.signature.write_back_count)
                {
                    bool kept = core::push(&places, machine.leaves.count) && core::resize(&machine.leaves, machine.leaves.count + ir::leaf_count(program, signature_types[index]));
                    ran = kept ? ran : ran_t::refused;
                }
            }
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
            else if (ran == ran_t::ran && !_enter(&machine, function, arguments.data, arguments.count, 0, places.data, structure_parameters))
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
                    // The arguments and the places are copied out, since entering may move the stacks.
                    core::array_t<uint64_t> passed = {.allocator = allocator};
                    core::array_t<uint32_t> named = {.allocator = allocator};
                    bool copied = ran == ran_t::ran && core::resize(&passed, machine.moved.count) && core::resize(&named, row.access_count);
                    for (uint32_t index = 0; copied && index < machine.moved.count; index++)
                    {
                        passed.data[index] = machine.moved.data[index];
                    }
                    for (uint32_t index = 0; copied && index < row.access_count; index++)
                    {
                        named.data[index] = _leaf(&machine, *frame, row, index);
                    }
                    uint32_t parameters = 0;
                    uint32_t results = 0;
                    _structures(program, row.immediate, &parameters, &results);
                    if (!copied || !_enter(&machine, row.immediate, passed.data, passed.count, at, named.data, parameters))
                    {
                        ran = ran_t::refused;
                    }
                    core::destroy(&passed);
                    core::destroy(&named);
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
                    machine.bindings.count = returning.bindings;
                    machine.leaves.count = returning.leaves;
                    if (machine.frames.count == 0)
                    {
                        // Each declared result in order, a struct's scalars from its place, then the write-backs.
                        uint32_t scalar = 0;
                        uint32_t structure = 0;
                        for (uint32_t index = 0; index < entry.signature.result_count && ran == ran_t::ran; index++)
                        {
                            ir::type_t type = signature_types[entry.signature.parameter_count + index];
                            bool kept = core::push(&outcome->types, type);
                            if (ir::is_structure(type) && index < entry.signature.result_count - entry.signature.write_back_count)
                            {
                                uint32_t first = places.data[structure_parameters + structure++];
                                for (uint32_t leaf = 0; leaf < ir::leaf_count(program, type) && kept; leaf++)
                                {
                                    kept = core::push(&outcome->results, machine.leaves.data[first + leaf]);
                                }
                            }
                            else
                            {
                                kept = kept && scalar < machine.moved.count && core::push(&outcome->results, machine.moved.data[scalar++]);
                            }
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
                case ir::form_t::load:
                    machine.values.data[frame->base + row.first_result] = machine.leaves.data[_leaf(&machine, *frame, row, 0)];
                    break;
                case ir::form_t::store:
                    machine.leaves.data[_leaf(&machine, *frame, row, 0)] = _read(&machine, *frame, operands[0]);
                    break;
                case ir::form_t::copy:
                {
                    uint32_t to = _leaf(&machine, *frame, row, 0);
                    uint32_t from = _leaf(&machine, *frame, row, 1);
                    uint32_t count = ir::leaf_count(program, _access_type(&machine, *frame, row, 0));
                    memmove(machine.leaves.data + to, machine.leaves.data + from, sizeof(uint64_t) * count);
                    break;
                }
                case ir::form_t::copy_constant:
                {
                    const ir::structure_constant_t &constant = program->constants.data[row.immediate];
                    uint32_t to = _leaf(&machine, *frame, row, 0);
                    uint32_t count = ir::leaf_count(program, constant.type);
                    memmove(machine.leaves.data + to, program->leaves.data + constant.first_leaf, sizeof(uint64_t) * count);
                    break;
                }
                case ir::form_t::zero:
                {
                    // Every scalar's zero is its canonical bits 0: false, 0 and +0.0.
                    uint32_t to = _leaf(&machine, *frame, row, 0);
                    memset(machine.leaves.data + to, 0, sizeof(uint64_t) * ir::leaf_count(program, _access_type(&machine, *frame, row, 0)));
                    break;
                }
                case ir::form_t::make_case:
                {
                    // The tag, the case's payload into its own field, and every other case's payload zero (R9); an
                    // optional's payload, its value, from the one given, and its presence 1 (005/04 R5).
                    uint32_t to = _leaf(&machine, *frame, row, 0);
                    ir::type_t type = _access_type(&machine, *frame, row, 0);
                    const ir::structure_t &enumeration = ir::structure(program, type);
                    if (enumeration.kind == ir::structure_kind_t::optional)
                    {
                        uint32_t value = to + program->field_leaves.data[enumeration.first_field + ir::OPTIONAL_PAYLOAD];
                        memmove(machine.leaves.data + value, machine.leaves.data + _leaf(&machine, *frame, row, 1), sizeof(uint64_t) * ir::leaf_count(program, _access_type(&machine, *frame, row, 1)));
                        machine.leaves.data[to + program->field_leaves.data[enumeration.first_field + ir::OPTIONAL_PRESENCE]] = 1;
                        break;
                    }
                    memset(machine.leaves.data + to, 0, sizeof(uint64_t) * enumeration.leaves);
                    machine.leaves.data[to] = row.immediate;
                    if (row.access_count == 2)
                    {
                        uint32_t payload = to + program->field_leaves.data[enumeration.first_field + 1 + row.immediate];
                        memmove(machine.leaves.data + payload, machine.leaves.data + _leaf(&machine, *frame, row, 1), sizeof(uint64_t) * ir::leaf_count(program, _access_type(&machine, *frame, row, 1)));
                    }
                    break;
                }
                case ir::form_t::unpack_case:
                {
                    // The case's payload when the tag is that case, and zeros otherwise (R9's (i)).
                    uint32_t to = _leaf(&machine, *frame, row, 0);
                    uint32_t from = _leaf(&machine, *frame, row, 1);
                    const ir::structure_t &enumeration = ir::structure(program, _access_type(&machine, *frame, row, 1));
                    uint32_t count = ir::leaf_count(program, _access_type(&machine, *frame, row, 0));
                    if (machine.leaves.data[from] == row.immediate)
                    {
                        memmove(machine.leaves.data + to, machine.leaves.data + from + program->field_leaves.data[enumeration.first_field + 1 + row.immediate], sizeof(uint64_t) * count);
                    }
                    else
                    {
                        memset(machine.leaves.data + to, 0, sizeof(uint64_t) * count);
                    }
                    break;
                }
                case ir::form_t::compare:
                {
                    uint32_t left = _leaf(&machine, *frame, row, 0);
                    uint32_t right = _leaf(&machine, *frame, row, 1);
                    bool equal = true;
                    if (!_equal_records(program, _access_type(&machine, *frame, row, 0), machine.leaves.data + left, machine.leaves.data + right, allocator, &equal))
                    {
                        ran = ran_t::refused;
                        break;
                    }
                    machine.values.data[frame->base + row.first_result] = (equal == (row.opcode == ir::opcode_t::equal_structures)) ? 1 : 0;
                    break;
                }
                case ir::form_t::overflow:
                case ir::form_t::fits:
                {
                    // Whether its operation traps, as core's evaluator says (005/04 R7): an overflow's is true, a fit's
                    // false, then.
                    uint64_t bits[2] = {_read(&machine, *frame, operands[0]), row.operand_count > 1 ? _read(&machine, *frame, operands[1]) : 0};
                    ir::type_t first = _type(&machine, *frame, operands[0]);
                    core::scalar_kind_t kind = info.form == ir::form_t::fits ? ir::scalar_kind(ir::type_t{row.immediate}) : ir::scalar_kind(first);
                    uint64_t result = 0;
                    bool trapped = core::evaluate(ir::tested_operation(row.opcode), kind, ir::scalar_kind(first), {.data = bits, .count = row.operand_count}, &result) != core::scalar_trap_t::none;
                    machine.values.data[frame->base + row.first_result] = trapped == (info.form == ir::form_t::overflow) ? 1 : 0;
                    break;
                }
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
            core::destroy(&machine.bindings);
            core::destroy(&machine.leaves);
            core::destroy(&places);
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
            // A struct result is its leaves in `results`, so the declared results' types are compared apart, each
            // index within its own array (005/03: a struct result's leaves outnumber the types).
            if (first->types.count != second->types.count)
            {
                PYCO_SCRIPT_UNUSED(_differs(difference, "the result types' counts are", first->types.count, second->types.count));
                return false;
            }
            for (uint32_t index = 0; index < first->types.count; index++)
            {
                if (!ir::same(first->types.data[index], second->types.data[index]))
                {
                    PYCO_SCRIPT_UNUSED(_differs(difference, "a result's types are", first->types.data[index]._value, second->types.data[index]._value));
                    return false;
                }
            }
            for (uint32_t index = 0; index < first->results.count; index++)
            {
                if (first->results.data[index] != second->results.data[index])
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
