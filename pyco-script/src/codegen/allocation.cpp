// codegen/allocation.cpp - register allocation (plans/003 07 R2, R5, R15, L10): a function's layout in a reverse
// postorder of its own with each loop's blocks contiguous, the plan of each operand (its value's register, an
// immediate, or a constant loaded into a register of its own), live ranges with holes from one backward pass with the
// loop rule as R15 states it, and a linear scan that takes the lowest free register, a hint's when it is free. Nothing
// recurses (R11): the walks, the pass and the scan use explicit worklists. emission.cpp emits by what this decides.

#include "generator.h"

namespace pyco_script
{
    namespace codegen
    {
        static const ir::instruction_t &_instruction(const _function_state_t *state, uint32_t instruction)
        {
            return state->function->instructions.data[instruction];
        }

        static uint32_t _terminator(const _function_state_t *state, uint32_t block)
        {
            const ir::block_t &row = state->function->blocks.data[block];
            return row.first_instruction + row.instruction_count - 1;
        }

        // ---- the layout ---------------------------------------------------------------------------------------------

        // A block's innermost loop region, or _NONE: the first loop of its region chain, up to the function's, which is
        // its own parent.
        static uint32_t _innermost_loop(const ir::function_t *function, uint32_t region)
        {
            while (true)
            {
                const ir::region_t &row = function->regions.data[region];
                if (row.kind == ir::region_kind_t::loop)
                {
                    return region;
                }
                if (row.parent == region)
                {
                    return _NONE;
                }
                region = row.parent;
            }
        }

        // A reverse postorder from the entry, a depth-first walk that takes a terminator's edges last to first, so a
        // block's successors come in its edges' order, as the passes lay a function out (R9 of 06).
        static bool _reverse_postorder(_function_state_t *state)
        {
            const ir::function_t *function = state->function;
            uint32_t blocks = function->blocks.count;
            if (!_fill(&state->rank, blocks, _NONE) || !_fill(&state->order, 0, uint32_t{0}))
            {
                return false;
            }
            core::clear(&state->stack);
            if (!core::push(&state->stack, 0u) || !core::push(&state->stack, 0u))
            {
                return false;
            }
            state->rank.data[0] = 0; // visited; its place is set below
            while (state->stack.count > 0)
            {
                uint32_t block = state->stack.data[state->stack.count - 2];
                uint32_t next = state->stack.data[state->stack.count - 1];
                const ir::instruction_t &terminator = _instruction(state, _terminator(state, block));
                if (next >= terminator.edge_count)
                {
                    state->stack.count -= 2;
                    if (!core::push(&state->order, block))
                    {
                        return false;
                    }
                    continue;
                }
                state->stack.data[state->stack.count - 1]++;
                uint32_t target = function->edges.data[terminator.first_edge + terminator.edge_count - 1 - next].target;
                if (state->rank.data[target] != _NONE)
                {
                    continue;
                }
                state->rank.data[target] = 0;
                if (!core::push(&state->stack, target) || !core::push(&state->stack, 0u))
                {
                    return false;
                }
            }
            for (uint32_t low = 0, high = state->order.count; low + 1 < high; low++, high--)
            {
                uint32_t kept = state->order.data[low];
                state->order.data[low] = state->order.data[high - 1];
                state->order.data[high - 1] = kept;
            }
            return true;
        }

        // Appends an item, a block or past the blocks a loop, to the list of the loop `owner`, or past the regions the
        // function's.
        static void _append_item(_function_state_t *state, uint32_t owner, uint32_t item)
        {
            if (state->list_last.data[owner] == _NONE)
            {
                state->list_first.data[owner] = item;
            }
            else
            {
                state->item_next.data[state->list_last.data[owner]] = item;
            }
            state->list_last.data[owner] = item;
        }

        // The reverse postorder with each loop laid out whole at its header's place (R15): a header comes first of its
        // loop's blocks, and what the order put among them from outside the loop, its exits, after them all. So a
        // loop's blocks are contiguous, dominators still come first, and only a back edge goes backward. Each loop's
        // items, its blocks and its inner loops in the order's order, are a list under it, walked with an explicit
        // stack.
        static bool _lay_out(_function_state_t *state)
        {
            const ir::function_t *function = state->function;
            uint32_t blocks = function->blocks.count;
            uint32_t regions = function->regions.count;
            if (!_reverse_postorder(state) || !_fill(&state->innermost_loop, blocks + regions, _NONE) || !_fill(&state->list_first, regions + 1, _NONE) || !_fill(&state->list_last, regions + 1, _NONE) ||
                !_fill(&state->item_next, blocks + regions, _NONE))
            {
                return false;
            }
            for (uint32_t block = 0; block < blocks; block++)
            {
                state->innermost_loop.data[block] = _innermost_loop(function, function->blocks.data[block].region);
            }
            for (uint32_t region = 0; region < regions; region++)
            {
                const ir::region_t &row = function->regions.data[region];
                state->innermost_loop.data[blocks + region] = row.kind == ir::region_kind_t::loop && row.parent != region ? _innermost_loop(function, row.parent) : _NONE;
            }
            for (uint32_t place = 0; place < state->order.count; place++)
            {
                uint32_t block = state->order.data[place];
                uint32_t loop = state->innermost_loop.data[block];
                if (loop != _NONE && function->regions.data[loop].header == block)
                {
                    uint32_t parent = state->innermost_loop.data[blocks + loop];
                    _append_item(state, parent == _NONE ? regions : parent, blocks + loop);
                }
                _append_item(state, loop == _NONE ? regions : loop, block);
            }
            uint32_t reached = state->order.count;
            core::clear(&state->order);
            core::clear(&state->stack);
            if (!core::push(&state->stack, state->list_first.data[regions]))
            {
                return false;
            }
            while (state->stack.count > 0)
            {
                uint32_t item = state->stack.data[state->stack.count - 1];
                if (item == _NONE)
                {
                    state->stack.count--;
                    continue;
                }
                state->stack.data[state->stack.count - 1] = state->item_next.data[item];
                if (item < blocks ? !core::push(&state->order, item) : !core::push(&state->stack, state->list_first.data[item - blocks]))
                {
                    return false;
                }
            }
            PYCO_SCRIPT_ASSERT(state->order.count == reached, "every block the order reached is laid out, under its loop's header");
            PYCO_SCRIPT_UNUSED(reached); // asserted
            for (uint32_t place = 0; place < state->order.count; place++)
            {
                state->rank.data[state->order.data[place]] = place;
            }
            return true;
        }

        // ---- uses, fusion and positions -----------------------------------------------------------------------------

        static bool _count_uses(_function_state_t *state)
        {
            const ir::function_t *function = state->function;
            if (!_fill(&state->uses, function->values.count, uint32_t{0}) || !_fill(&state->fused, function->instructions.count, uint8_t{0}))
            {
                return false;
            }
            for (uint32_t index = 0; index < function->operands.count; index++)
            {
                state->uses.data[function->operands.data[index]._value]++;
            }
            for (uint32_t index = 0; index < function->arguments.count; index++)
            {
                state->uses.data[function->arguments.data[index]._value]++;
            }
            // A comparison whose one use is its block's branch is fused into it (R4).
            for (uint32_t block = 0; block < function->blocks.count; block++)
            {
                const ir::instruction_t &terminator = _instruction(state, _terminator(state, block));
                if (terminator.opcode != ir::opcode_t::branch)
                {
                    continue;
                }
                uint32_t condition = function->operands.data[terminator.first_operand]._value;
                const ir::value_row_t &row = function->values.data[condition];
                if (row.kind == ir::value_kind_t::result && state->uses.data[condition] == 1 && _instruction(state, row.owner).block == block && ir::operation_info(_instruction(state, row.owner).opcode).form == ir::form_t::comparison)
                {
                    state->fused.data[row.owner] = 1;
                }
            }
            return true;
        }

        static bool _number(_function_state_t *state)
        {
            const ir::function_t *function = state->function;
            if (!_fill(&state->block_start, function->blocks.count, uint32_t{0}) || !_fill(&state->position, function->instructions.count, uint32_t{0}))
            {
                return false;
            }
            uint32_t position = 2;
            for (uint32_t place = 0; place < state->order.count; place++)
            {
                uint32_t block = state->order.data[place];
                const ir::block_t &row = function->blocks.data[block];
                state->block_start.data[block] = position;
                position += 2;
                for (uint32_t index = 0; index < row.instruction_count; index++)
                {
                    state->position.data[row.first_instruction + index] = position;
                    position += 2;
                }
            }
            state->positions = position;
            return true;
        }

        // Each region's last position, each block's outermost loop, and the loop each block heads.
        static bool _loops(_function_state_t *state)
        {
            const ir::function_t *function = state->function;
            uint32_t regions = function->regions.count;
            if (!_fill(&state->region_last, regions, uint32_t{0}) || !_fill(&state->outermost_loop, function->blocks.count, _NONE) || !_fill(&state->header_loop, function->blocks.count, _NONE))
            {
                return false;
            }
            for (uint32_t block = 0; block < function->blocks.count; block++)
            {
                uint32_t last = state->position.data[_terminator(state, block)];
                uint32_t region = function->blocks.data[block].region;
                // The region chain, up to the function's, which is its own parent: at most the nesting's depth.
                while (true)
                {
                    const ir::region_t &row = function->regions.data[region];
                    state->region_last.data[region] = state->region_last.data[region] > last ? state->region_last.data[region] : last;
                    if (row.kind == ir::region_kind_t::loop)
                    {
                        state->outermost_loop.data[block] = region;
                    }
                    if (row.parent == region)
                    {
                        break;
                    }
                    region = row.parent;
                }
            }
            for (uint32_t region = 0; region < regions; region++)
            {
                const ir::region_t &row = function->regions.data[region];
                if (row.kind == ir::region_kind_t::loop)
                {
                    state->header_loop.data[row.header] = region;
                }
            }
            return true;
        }

        // ---- the plan of each operand -------------------------------------------------------------------------------

        // A register of its own for a constant an instruction reads, in `load`: hoisted before its outermost loop when
        // the first allocation hoists (R2, AQ4) and that loop is entered from outside, else loaded right before the
        // instruction. False when an allocator refused.
        [[nodiscard]] static bool _load(_function_state_t *state, uint32_t constant, uint32_t instruction, uint32_t *load)
        {
            uint32_t block = _instruction(state, instruction).block;
            uint32_t loop = state->hoisting ? state->outermost_loop.data[block] : _NONE;
            if (loop != _NONE && state->rank.data[state->function->regions.data[loop].header] == 0)
            {
                loop = _NONE; // a loop the entry heads has no edge from outside to load it on
            }
            uint32_t values = state->function->values.count;
            if (loop != _NONE)
            {
                uint64_t key = static_cast<uint64_t>(constant) << 32 | loop;
                if (const uint32_t *found = core::find(&state->hoisted, key))
                {
                    *load = *found;
                    return true;
                }
                *load = values + state->loads.count;
                return core::push(&state->loads, _load_t{.constant = constant, .loop = loop, .use = _NONE}) && core::insert(&state->hoisted, key, *load);
            }
            *load = values + state->loads.count;
            return core::push(&state->loads, _load_t{.constant = constant, .loop = _NONE, .use = instruction});
        }

        // What feeds an operand that must be in a register, in `feed`: its value, or a constant's load.
        [[nodiscard]] static bool _register_feed(_function_state_t *state, uint32_t value, uint32_t instruction, uint32_t *feed)
        {
            if (_value_is_constant(state, value))
            {
                return _load(state, value, instruction, feed);
            }
            *feed = value;
            return true;
        }

        static bool _plan(_function_state_t *state)
        {
            const ir::function_t *function = state->function;
            core::clear(&state->loads);
            core::clear(&state->hoisted);
            if (!_fill(&state->feeds, function->operands.count, _NONE))
            {
                return false;
            }
            for (uint32_t place = 0; place < state->order.count; place++)
            {
                const ir::block_t &block = function->blocks.data[state->order.data[place]];
                for (uint32_t index = 0; index < block.instruction_count; index++)
                {
                    uint32_t instruction = block.first_instruction + index;
                    const ir::instruction_t &row = _instruction(state, instruction);
                    const ir::operation_info_t &info = ir::operation_info(row.opcode);
                    uint32_t first = row.first_operand;
                    switch (info.form)
                    {
                    case ir::form_t::call:
                    case ir::form_t::return_values:
                        // A constant goes straight into its window's or its return's register.
                        for (uint32_t slot = 0; slot < row.operand_count; slot++)
                        {
                            state->feeds.data[first + slot] = function->operands.data[first + slot]._value;
                        }
                        break;
                    case ir::form_t::branch:
                    {
                        uint32_t condition = function->operands.data[first]._value;
                        const ir::value_row_t &condition_row = function->values.data[condition];
                        if (condition_row.kind == ir::value_kind_t::result && state->fused.data[condition_row.owner])
                        {
                            // The fused comparison's operands are read here: a `_short` form's right one is an
                            // immediate.
                            const ir::instruction_t &comparison = _instruction(state, condition_row.owner);
                            _branch_form_t form = _branch_form(state, instruction, true);
                            for (uint32_t slot = 0; slot < 2; slot++)
                            {
                                uint32_t value = function->operands.data[comparison.first_operand + slot]._value;
                                bool immediate = form.immediate && value != form.left;
                                state->feeds.data[comparison.first_operand + slot] = _IMMEDIATE;
                                if (!immediate && !_register_feed(state, value, instruction, &state->feeds.data[comparison.first_operand + slot]))
                                {
                                    return false;
                                }
                            }
                            // Both operands one constant: only one of them the immediate.
                            if (form.immediate && function->operands.data[comparison.first_operand]._value == function->operands.data[comparison.first_operand + 1]._value &&
                                !_register_feed(state, form.left, instruction, &state->feeds.data[comparison.first_operand]))
                            {
                                return false;
                            }
                        }
                        else if (!_register_feed(state, condition, instruction, &state->feeds.data[first]))
                        {
                            return false;
                        }
                        break;
                    }
                    case ir::form_t::switch_branch:
                    {
                        // The selector in a register; the cases a table's keys, or a chain's immediates and loads.
                        if (!_register_feed(state, function->operands.data[first]._value, instruction, &state->feeds.data[first]))
                        {
                            return false;
                        }
                        uint64_t low = 0;
                        uint32_t count = 0;
                        bool dense = _switch_is_dense(state, instruction, &low, &count);
                        ir::type_t type = function->values.data[function->operands.data[first]._value].type;
                        for (uint32_t slot = 1; slot < row.operand_count; slot++)
                        {
                            uint32_t constant = function->operands.data[first + slot]._value;
                            uint32_t bits = 0;
                            bool immediate = dense || _fits_short(type, function->values.data[constant].bits, &bits);
                            state->feeds.data[first + slot] = _IMMEDIATE;
                            if (!immediate && !_load(state, constant, instruction, &state->feeds.data[first + slot]))
                            {
                                return false;
                            }
                        }
                        break;
                    }
                    case ir::form_t::jump:
                    case ir::form_t::trap:
                    case ir::form_t::step:
                        break;
                    default:
                    {
                        if (state->fused.data[instruction])
                        {
                            break; // planned at its branch
                        }
                        _selection_t selection = _select(state, instruction);
                        if (state->refused)
                        {
                            return false; // the selection's row lookup was refused, so the selection is not read
                        }
                        for (uint32_t slot = 0; slot < row.operand_count; slot++)
                        {
                            uint32_t value = function->operands.data[first + slot]._value;
                            state->feeds.data[first + slot] = _IMMEDIATE;
                            if (slot != selection.immediate_slot && !_register_feed(state, value, instruction, &state->feeds.data[first + slot]))
                            {
                                return false;
                            }
                        }
                        break;
                    }
                    }
                }
            }
            // Each loop's hoisted loads, linked under it for the edges entering it.
            if (!_fill(&state->loop_loads, function->regions.count, _NONE) || !_fill(&state->next_loop_load, state->loads.count, _NONE))
            {
                return false;
            }
            for (uint32_t load = state->loads.count; load > 0; load--)
            {
                uint32_t loop = state->loads.data[load - 1].loop;
                if (loop != _NONE)
                {
                    state->next_loop_load.data[load - 1] = state->loop_loads.data[loop];
                    state->loop_loads.data[loop] = load - 1;
                }
            }
            return true;
        }

        // ---- live ranges (R15) --------------------------------------------------------------------------------------

        // A range at or before the value's first, as the backward pass makes them: merged into the first when they
        // touch, else put before it.
        [[nodiscard]] static bool _add_range(_function_state_t *state, uint32_t value, uint32_t from, uint32_t to)
        {
            uint32_t first = state->first_range.data[value];
            if (first != _NONE && state->ranges.data[first].from <= to)
            {
                _range_t *range = &state->ranges.data[first];
                range->from = from < range->from ? from : range->from;
                range->to = to > range->to ? to : range->to;
                return true;
            }
            if (!core::push(&state->ranges, _range_t{.from = from, .to = to, .next = first, .value = value}))
            {
                return false;
            }
            state->first_range.data[value] = state->ranges.count - 1;
            return true;
        }

        // A value defined at `position`: its first range begins there, or, never read, it holds a register there alone.
        [[nodiscard]] static bool _define(_function_state_t *state, uint32_t value, uint32_t position)
        {
            uint32_t first = state->first_range.data[value];
            if (first == _NONE)
            {
                return _add_range(state, value, position, position + 1);
            }
            state->ranges.data[first].from = position;
            return true;
        }

        // A value live at a loop's header, defined before it, lives over the loop's whole span, since the back edge
        // brings control round again (AQ1, as R15 states it): its first range, which begins at the header, takes in
        // every range of it the span holds.
        static void _extend(_function_state_t *state, uint32_t value, uint32_t from, uint32_t to)
        {
            _range_t *first = &state->ranges.data[state->first_range.data[value]];
            while (first->next != _NONE && state->ranges.data[first->next].from <= to)
            {
                const _range_t &next = state->ranges.data[first->next];
                first->to = next.to > first->to ? next.to : first->to;
                first->next = next.next;
            }
            first->from = from < first->from ? from : first->from;
            first->to = to > first->to ? to : first->to;
        }

        [[nodiscard]] static bool _make_live(_function_state_t *state, uint32_t value)
        {
            if (state->live.data[value])
            {
                return true;
            }
            if (!core::push(&state->live_values, value))
            {
                return false;
            }
            state->live.data[value] = 1;
            state->live_place.data[value] = state->live_values.count - 1;
            return true;
        }

        static void _make_dead(_function_state_t *state, uint32_t value)
        {
            if (!state->live.data[value])
            {
                return;
            }
            uint32_t place = state->live_place.data[value];
            uint32_t last = state->live_values.data[state->live_values.count - 1];
            state->live_values.data[place] = last;
            state->live_place.data[last] = place;
            state->live_values.count--;
            state->live.data[value] = 0;
        }

        // An instruction's reads at `position`, in a block from `from`: each operand fed by an IR value that is no
        // constant. Immediates and loads read no IR value, and a load's range is its own; a call's and a return's
        // constants go straight into their registers.
        [[nodiscard]] static bool _read(_function_state_t *state, const ir::instruction_t &instruction, uint32_t from, uint32_t position)
        {
            uint32_t values = state->function->values.count;
            for (uint32_t slot = 0; slot < instruction.operand_count; slot++)
            {
                uint32_t feed = state->feeds.data[instruction.first_operand + slot];
                if (feed == _IMMEDIATE || feed == _NONE || feed >= values || _value_is_constant(state, feed))
                {
                    continue;
                }
                if (!_add_range(state, feed, from, position) || !_make_live(state, feed))
                {
                    return false;
                }
            }
            return true;
        }

        // Liveness per block in one backward pass over the layout (R15, Wimmer and Franz 2010): a block's live set is
        // its successors' live-in sets, a back edge's header's not yet known, with its edges' arguments; it lives over
        // the whole block, and each instruction, last to first, ends its results' ranges at their definitions and reads
        // its operands. At a loop's header, what is live is extended over the loop, so the pass needs no fixpoint. More
        // IR values than r0-r254 needing registers at a block's start, its live-in set and its parameters, is E9909
        // whatever the loads do (`live_past_registers`). Each set holds at most 255 values, so the pass costs the
        // instructions and the blocks times 255.
        static bool _live_ranges(_function_state_t *state)
        {
            const ir::function_t *function = state->function;
            uint32_t values = function->values.count;
            uint32_t blocks = function->blocks.count;
            core::clear(&state->ranges);
            core::clear(&state->live_values);
            core::clear(&state->live_in);
            if (!_fill(&state->first_range, _value_count(state), _NONE) || !_fill(&state->live, values, uint8_t{0}) || !_fill(&state->live_place, values, uint32_t{0}) || !_fill(&state->live_in_first, blocks, uint32_t{0}) ||
                !_fill(&state->live_in_count, blocks, uint32_t{0}))
            {
                return false;
            }
            for (uint32_t place = state->order.count; place > 0; place--)
            {
                uint32_t block = state->order.data[place - 1];
                const ir::block_t &row = function->blocks.data[block];
                uint32_t terminator = _terminator(state, block);
                uint32_t from = state->block_start.data[block];
                uint32_t to = state->position.data[terminator] + 2; // the next block's start
                for (uint32_t index = 0; index < state->live_values.count; index++)
                {
                    state->live.data[state->live_values.data[index]] = 0;
                }
                core::clear(&state->live_values);
                const ir::instruction_t &last = _instruction(state, terminator);
                for (uint32_t edge = 0; edge < last.edge_count; edge++)
                {
                    const ir::edge_t &row_edge = function->edges.data[last.first_edge + edge];
                    if (state->rank.data[row_edge.target] >= place)
                    {
                        uint32_t first = state->live_in_first.data[row_edge.target];
                        for (uint32_t index = 0; index < state->live_in_count.data[row_edge.target]; index++)
                        {
                            if (!_make_live(state, state->live_in.data[first + index]))
                            {
                                return false;
                            }
                        }
                    }
                    for (uint32_t argument = 0; argument < row_edge.argument_count; argument++)
                    {
                        uint32_t value = function->arguments.data[row_edge.first_argument + argument]._value;
                        if (!_value_is_constant(state, value) && !_make_live(state, value))
                        {
                            return false;
                        }
                    }
                }
                for (uint32_t index = 0; index < state->live_values.count; index++)
                {
                    if (!_add_range(state, state->live_values.data[index], from, to))
                    {
                        return false;
                    }
                }
                for (uint32_t index = row.instruction_count; index > 0; index--)
                {
                    uint32_t at = row.first_instruction + index - 1;
                    const ir::instruction_t &instruction = _instruction(state, at);
                    // A fused comparison writes nothing, and its operands are read at its branch.
                    if (state->fused.data[at])
                    {
                        if (!_read(state, instruction, from, state->position.data[terminator]))
                        {
                            return false;
                        }
                        continue;
                    }
                    uint32_t position = state->position.data[at];
                    for (uint32_t result = 0; result < instruction.result_count; result++)
                    {
                        if (!_define(state, instruction.first_result + result, position))
                        {
                            return false;
                        }
                        _make_dead(state, instruction.first_result + result);
                    }
                    if (!_read(state, instruction, from, position))
                    {
                        return false;
                    }
                }
                // The registers the block's start needs: its live-in set and its parameters, each read or not.
                uint32_t live_parameters = 0;
                for (uint32_t index = 0; index < row.parameter_count; index++)
                {
                    live_parameters += state->live.data[row.first_parameter + index];
                }
                if (state->live_values.count - live_parameters + row.parameter_count > _VALUE_REGISTERS)
                {
                    state->out_of_registers = true;
                    state->live_past_registers = true;
                    return true;
                }
                for (uint32_t index = 0; index < row.parameter_count; index++)
                {
                    if (!_define(state, row.first_parameter + index, from))
                    {
                        return false;
                    }
                    _make_dead(state, row.first_parameter + index);
                }
                uint32_t loop = state->header_loop.data[block];
                if (loop != _NONE)
                {
                    uint32_t end = state->region_last.data[loop] + 2;
                    for (uint32_t index = 0; index < state->live_values.count; index++)
                    {
                        _extend(state, state->live_values.data[index], from, end);
                    }
                }
                state->live_in_first.data[block] = state->live_in.count;
                state->live_in_count.data[block] = state->live_values.count;
                for (uint32_t index = 0; index < state->live_values.count; index++)
                {
                    if (!core::push(&state->live_in, state->live_values.data[index]))
                    {
                        return false;
                    }
                }
            }
            // The loads: one before the instruction it serves, read there; a hoisted one from its loop's header to the
            // loop's end, as a parameter of the header that its back edges pass to itself, since only the edges
            // entering the loop load it.
            for (uint32_t load = 0; load < state->loads.count; load++)
            {
                const _load_t &row = state->loads.data[load];
                uint32_t from = row.loop == _NONE ? state->position.data[row.use] - 1 : state->block_start.data[function->regions.data[row.loop].header];
                uint32_t to = row.loop == _NONE ? state->position.data[row.use] : state->region_last.data[row.loop] + 2;
                if (!_add_range(state, values + load, from, to))
                {
                    return false;
                }
            }
            return true;
        }

        // ---- hints (L10) --------------------------------------------------------------------------------------------

        // A block's parameter takes its first forward edge's argument's register when it is free, and an argument on a
        // back edge its parameter's, so a loop's carried values stay in place, the back edge first.
        static bool _hints(_function_state_t *state)
        {
            const ir::function_t *function = state->function;
            if (!_fill(&state->hints, _value_count(state), _NONE))
            {
                return false;
            }
            for (uint32_t place = 0; place < state->order.count; place++)
            {
                uint32_t block = state->order.data[place];
                const ir::instruction_t &terminator = _instruction(state, _terminator(state, block));
                for (uint32_t edge = 0; edge < terminator.edge_count; edge++)
                {
                    const ir::edge_t &row = function->edges.data[terminator.first_edge + edge];
                    const ir::block_t &target = function->blocks.data[row.target];
                    bool back = state->rank.data[row.target] <= place;
                    for (uint32_t argument = 0; argument < row.argument_count; argument++)
                    {
                        uint32_t value = function->arguments.data[row.first_argument + argument]._value;
                        uint32_t parameter = target.first_parameter + argument;
                        if (_value_is_constant(state, value))
                        {
                            continue;
                        }
                        if (back)
                        {
                            state->hints.data[value] = parameter;
                        }
                        else if (state->hints.data[parameter] == _NONE)
                        {
                            state->hints.data[parameter] = value;
                        }
                    }
                }
                // A free conversion's result takes its operand's register, and is then no instruction.
                const ir::block_t &row = function->blocks.data[block];
                for (uint32_t index = 0; index + 1 < row.instruction_count; index++)
                {
                    const ir::instruction_t &instruction = _instruction(state, row.first_instruction + index);
                    if (ir::operation_info(instruction.opcode).form == ir::form_t::conversion)
                    {
                        uint32_t operand = function->operands.data[instruction.first_operand]._value;
                        if (!_value_is_constant(state, operand) && conversion_is_free(instruction.opcode, function->values.data[operand].type, function->values.data[instruction.first_result].type))
                        {
                            state->hints.data[instruction.first_result] = operand;
                        }
                    }
                }
            }
            return true;
        }

        // ---- the linear scan (R5) -----------------------------------------------------------------------------------

        struct _registers_t
        {
            uint64_t used[4];
        };

        static bool _is_free(const _registers_t *registers, uint32_t index)
        {
            return (registers->used[index / 64] & (1ull << (index % 64))) == 0;
        }

        static void _take(_registers_t *registers, uint32_t index)
        {
            registers->used[index / 64] |= 1ull << (index % 64);
        }

        static void _release(_registers_t *registers, uint32_t index)
        {
            registers->used[index / 64] &= ~(1ull << (index % 64));
        }

        // The lowest free value register, or _NONE past r254.
        static uint32_t _lowest_free(const _registers_t *registers)
        {
            for (uint32_t word = 0; word < 4; word++)
            {
                uint64_t free = ~registers->used[word];
                if (free != 0)
                {
                    uint32_t index = word * 64 + static_cast<uint32_t>(__builtin_ctzll(free));
                    return index < _VALUE_REGISTERS ? index : _NONE;
                }
            }
            return _NONE;
        }

        // One past the highest register in use, 0 for none: a call's window's first register.
        static uint32_t _past_highest(const _registers_t *registers)
        {
            for (uint32_t word = 4; word > 0; word--)
            {
                uint64_t used = registers->used[word - 1];
                if (used != 0)
                {
                    return (word - 1) * 64 + 64 - static_cast<uint32_t>(__builtin_clzll(used));
                }
            }
            return 0;
        }

        // Whether a value's hint names a register, and it is free.
        static bool _hint_is_free(const _function_state_t *state, const _registers_t *registers, uint32_t value)
        {
            uint32_t hint = state->hints.data[value];
            return hint != _NONE && state->registers.data[hint] != _NONE && _is_free(registers, state->registers.data[hint]);
        }

        static void _give(_function_state_t *state, _registers_t *registers, uint32_t value)
        {
            uint32_t chosen = _hint_is_free(state, registers, value) ? state->registers.data[state->hints.data[value]] : _lowest_free(registers);
            if (chosen == _NONE)
            {
                state->out_of_registers = true;
                return;
            }
            _take(registers, chosen);
            state->registers.data[value] = chosen;
            state->highest = state->highest == _NONE || chosen > state->highest ? chosen : state->highest;
        }

        // The linear scan over the ranges' ends and starts in the layout's order (R15). At each position the ranges
        // ending there free their registers, the arguments a call reads last among them, so its window is one past what
        // is still in use; a range after a hole takes its value's register back; and the values starting there take
        // one, those whose hint's register is free first. A register free at a value's start stays free for all of it:
        // in strict SSA, laid out with dominators first, two values whose ranges meet are both live where the later one
        // is defined, so a value in a hole there never meets it. No register past r254 is `out_of_registers`.
        static bool _scan(_function_state_t *state)
        {
            const ir::function_t *function = state->function;
            uint32_t count = _value_count(state);
            uint32_t positions = state->positions;
            uint32_t ranges = state->ranges.count;
            if (!_fill(&state->registers, count, _NONE) || !_fill(&state->windows, function->instructions.count, _NONE) || !_fill(&state->starting, positions + 1, _NONE) || !_fill(&state->ending, positions + 1, _NONE) ||
                !_fill(&state->next_start, ranges, _NONE) || !_fill(&state->next_end, ranges, _NONE))
            {
                return false;
            }
            // The events, each position's ranges in their values' order.
            for (uint32_t value = count; value > 0; value--)
            {
                for (uint32_t range = state->first_range.data[value - 1]; range != _NONE; range = state->ranges.data[range].next)
                {
                    const _range_t &row = state->ranges.data[range];
                    state->next_start.data[range] = state->starting.data[row.from];
                    state->starting.data[row.from] = range;
                    state->next_end.data[range] = state->ending.data[row.to];
                    state->ending.data[row.to] = range;
                }
            }
            // Which instruction is at each even position, for a call's window.
            core::clear(&state->stack);
            if (!_fill(&state->stack, positions, _NONE))
            {
                return false;
            }
            for (uint32_t instruction = 0; instruction < function->instructions.count; instruction++)
            {
                state->stack.data[state->position.data[instruction]] = instruction;
            }
            _registers_t registers = {};
            state->highest = _NONE;
            for (uint32_t position = 0; position <= positions && !state->out_of_registers; position++)
            {
                for (uint32_t range = state->ending.data[position]; range != _NONE; range = state->next_end.data[range])
                {
                    uint32_t value = state->ranges.data[range].value;
                    if (state->registers.data[value] != _NONE)
                    {
                        _release(&registers, state->registers.data[value]);
                    }
                }
                uint32_t instruction = position < positions ? state->stack.data[position] : _NONE;
                if (instruction != _NONE && _instruction(state, instruction).opcode == ir::opcode_t::call)
                {
                    // The window starts one past the highest register still in use once the arguments the call reads
                    // last are freed: only what lives across the call is below it, and a dying argument's register may
                    // lie in it, since one parallel move puts the arguments in place (Q2, R13).
                    const ir::instruction_t &row = _instruction(state, instruction);
                    uint32_t window = _past_highest(&registers);
                    uint32_t width = row.operand_count > row.result_count ? row.operand_count : row.result_count;
                    if (window + width > _VALUE_REGISTERS)
                    {
                        state->out_of_registers = true;
                        break;
                    }
                    state->windows.data[instruction] = window;
                    if (width > 0)
                    {
                        uint32_t top = window + width - 1;
                        state->highest = state->highest == _NONE || top > state->highest ? top : state->highest;
                    }
                    for (uint32_t result = 0; result < row.result_count; result++)
                    {
                        state->registers.data[row.first_result + result] = window + result;
                        _take(&registers, window + result);
                    }
                }
                for (uint32_t range = state->starting.data[position]; range != _NONE; range = state->next_start.data[range])
                {
                    uint32_t value = state->ranges.data[range].value;
                    if (range != state->first_range.data[value])
                    {
                        PYCO_SCRIPT_ASSERT(_is_free(&registers, state->registers.data[value]), "a value's register is free in its hole");
                        _take(&registers, state->registers.data[value]);
                    }
                }
                for (uint32_t pass = 0; pass < 2; pass++)
                {
                    for (uint32_t range = state->starting.data[position]; range != _NONE && !state->out_of_registers; range = state->next_start.data[range])
                    {
                        uint32_t value = state->ranges.data[range].value;
                        if (range == state->first_range.data[value] && state->registers.data[value] == _NONE && (pass == 1 || _hint_is_free(state, &registers, value)))
                        {
                            _give(state, &registers, value);
                        }
                    }
                }
            }
            return true;
        }

        bool _allocate(_function_state_t *state)
        {
            state->out_of_registers = false;
            state->live_past_registers = false;
            state->temporary_used = false;
            if (!_lay_out(state) || !_count_uses(state) || !_number(state) || !_loops(state) || !_plan(state) || !_live_ranges(state))
            {
                return false;
            }
            if (state->out_of_registers)
            {
                return true;
            }
            return _hints(state) && _scan(state);
        }
    } // namespace codegen
} // namespace pyco_script
