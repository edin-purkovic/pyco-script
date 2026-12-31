// codegen/allocation.cpp - register allocation (plans/003 07 R2, R5, R15, L10): a function's layout in a reverse
// postorder of its own with each loop's blocks contiguous, the plan of each operand (its value's register, an
// immediate, or a constant loaded into a register of its own), live ranges with holes from one backward pass with the
// loop rule as R15 states it, and a linear scan that takes the lowest free register, a hint's when it is free. A
// function's struct slots get frame slots by a linear scan of their intervals, one free list for each record
// (plans/005-data 01 R19), and each instruction that reads a memory slot's reference a register for it, loaded as a
// constant is. Nothing recurses (R11): the walks, the pass and the scan use explicit worklists. emission.cpp emits by
// what this decides.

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

        // The loop an edge from `block` to `target` stays in, or _NONE: the target's innermost, or, where the target
        // heads that one and the edge enters it, the loop around it. `comes_back` is whether what it goes to comes back
        // to that loop's header without leaving it: the header itself, a block that does, or an inner loop that does.
        static uint32_t _edge_loop(const _function_state_t *state, uint32_t block, uint32_t target, bool *comes_back)
        {
            uint32_t loop = state->innermost_loop.data[target];
            bool heads = loop != _NONE && state->header_loop.data[target] == loop;
            if (heads && state->rank.data[block] < state->rank.data[target])
            {
                *comes_back = state->loop_comes_back.data[loop] != 0;
                return state->innermost_loop.data[state->function->blocks.count + loop];
            }
            *comes_back = heads || state->comes_back.data[target] != 0;
            return loop;
        }

        // The blocks that every round of their innermost loop passes: no way from the loop's header back to it goes
        // around one. A loop's blocks are contiguous in the layout and only a back edge goes backward, so a way around
        // a block jumps over its place, by an edge that stays in its loop and comes back; and a round that ends before
        // it, at a `continue`, doesn't pass it either. So each loop keeps how far such an edge reached, in one pass,
        // after one from the last block to the first that finds what comes back.
        static bool _rounds(_function_state_t *state)
        {
            const ir::function_t *function = state->function;
            uint32_t blocks = function->blocks.count;
            uint32_t regions = function->regions.count;
            if (!_fill(&state->comes_back, blocks, uint8_t{0}) || !_fill(&state->loop_comes_back, regions, uint8_t{0}) || !_fill(&state->every_round, blocks, uint8_t{0}) || !_fill(&state->reached_over, regions, uint32_t{0}))
            {
                return false;
            }
            for (uint32_t place = state->order.count; place > 0; place--)
            {
                uint32_t block = state->order.data[place - 1];
                uint32_t innermost = state->innermost_loop.data[block];
                const ir::instruction_t &terminator = _instruction(state, _terminator(state, block));
                for (uint32_t edge = 0; edge < terminator.edge_count && innermost != _NONE; edge++)
                {
                    bool comes_back = false;
                    uint32_t loop = _edge_loop(state, block, function->edges.data[terminator.first_edge + edge].target, &comes_back);
                    if (loop == innermost)
                    {
                        state->comes_back.data[block] = state->comes_back.data[block] | (comes_back ? 1 : 0);
                        continue;
                    }
                    // It leaves the block's loop, and each around that one until the loop it stays in.
                    uint32_t left = innermost;
                    while (left != _NONE && state->innermost_loop.data[blocks + left] != loop)
                    {
                        left = state->innermost_loop.data[blocks + left];
                    }
                    if (left != _NONE && comes_back)
                    {
                        state->loop_comes_back.data[left] = 1;
                    }
                }
            }
            for (uint32_t place = 0; place < state->order.count; place++)
            {
                uint32_t block = state->order.data[place];
                uint32_t innermost = state->innermost_loop.data[block];
                if (innermost == _NONE)
                {
                    continue; // an edge from outside every loop enters one at its header, before all its blocks
                }
                state->every_round.data[block] = state->comes_back.data[block] != 0 && state->reached_over.data[innermost] <= place;
                const ir::instruction_t &terminator = _instruction(state, _terminator(state, block));
                for (uint32_t edge = 0; edge < terminator.edge_count; edge++)
                {
                    uint32_t target = function->edges.data[terminator.first_edge + edge].target;
                    bool comes_back = false;
                    uint32_t loop = _edge_loop(state, block, target, &comes_back);
                    if (loop != _NONE && comes_back)
                    {
                        uint32_t to = state->rank.data[target] <= place ? UINT32_MAX : state->rank.data[target];
                        state->reached_over.data[loop] = state->reached_over.data[loop] > to ? state->reached_over.data[loop] : to;
                    }
                }
            }
            return true;
        }

        // ---- frame slots (plans/005-data 01 R19) --------------------------------------------------------------------

        static bool _is_memory_slot(const ir::function_t *function, uint32_t slot)
        {
            ir::slot_kind_t kind = function->slots.data[slot].kind;
            return kind == ir::slot_kind_t::local || kind == ir::slot_kind_t::temporary;
        }

        // The payloads bound in their enums' places that only loads of scalars read, each of a field that `load_case`
        // has room for, so none needs its address (plans/008-speed 02 S15).
        [[nodiscard]] static bool _find_cases(_function_state_t *state)
        {
            const ir::function_t *function = state->function;
            if (!_fill(&state->slot_case, function->slots.count, _NONE))
            {
                return false;
            }
            for (uint32_t instruction = 0; instruction < function->instructions.count; instruction++)
            {
                const ir::instruction_t &row = _instruction(state, instruction);
                if (row.opcode != ir::opcode_t::case_reference || state->rank.data[row.block] == _NONE)
                {
                    continue;
                }
                state->slot_case.data[function->accesses.data[row.first_access].slot] = instruction;
                // The offsets of what holds the enum, and of the payload in it, are its record's.
                uint32_t record = 0;
                if (!_record_of(state, function->slots.data[function->accesses.data[row.first_access + 1].slot].type, &record))
                {
                    return false;
                }
            }
            for (uint32_t instruction = 0; instruction < function->instructions.count; instruction++)
            {
                const ir::instruction_t &row = _instruction(state, instruction);
                for (uint32_t access = row.opcode == ir::opcode_t::case_reference ? 1 : 0; access < row.access_count; access++)
                {
                    const ir::access_t &taken = function->accesses.data[row.first_access + access];
                    uint32_t *held = &state->slot_case.data[taken.slot];
                    *held = *held != _NONE && (row.opcode != ir::opcode_t::load || !bytecode::has_case_load_word(_case_load(state, *held, taken))) ? _NONE : *held;
                }
            }
            return true;
        }

        // The slot that holds the enum whose payload `slot` is, where its loads ask the tag by themselves, or itself.
        static uint32_t _case_holder(const _function_state_t *state, uint32_t slot)
        {
            const uint32_t binding = state->slot_case.data[slot];
            return binding == _NONE ? slot : state->function->accesses.data[_instruction(state, binding).first_access + 1].slot;
        }

        // Whether an operation reads a memory slot of its accesses by a reference in a register: a copy's, a constant's
        // copy, a zero, a comparison and a call do; a load and a store name a memory slot by its offset.
        static bool _takes_references(ir::form_t form)
        {
            return form == ir::form_t::copy || form == ir::form_t::copy_constant || form == ir::form_t::zero || form == ir::form_t::compare || ir::is_call(form) || form == ir::form_t::make_case || form == ir::form_t::make_case_of ||
                   form == ir::form_t::unpack_case || form == ir::form_t::append || form == ir::form_t::join || form == ir::form_t::measure || form == ir::form_t::byte || form == ir::form_t::slice ||
                   form == ir::form_t::decode || form == ir::form_t::move || form == ir::form_t::text || form == ir::form_t::find || form == ir::form_t::trim || form == ir::form_t::strings_call || form == ir::form_t::trap_message ||
                   form == ir::form_t::array_measure || form == ir::form_t::array_load || form == ir::form_t::array_store || form == ir::form_t::array_push || form == ir::form_t::array_pop || form == ir::form_t::array_slice ||
                   form == ir::form_t::array_record_load || form == ir::form_t::array_record_store || form == ir::form_t::array_record_push || form == ir::form_t::array_record_pop || form == ir::form_t::array_split ||
                   form == ir::form_t::fixed_load || form == ir::form_t::fixed_store || form == ir::form_t::fixed_record_load || form == ir::form_t::fixed_record_store || form == ir::form_t::fixed_fill ||
                   form == ir::form_t::fixed_record_fill || form == ir::form_t::fixed_slice || form == ir::form_t::array_call || form == ir::form_t::element_reference || form == ir::form_t::map_call ||
                   form == ir::form_t::map_measure || form == ir::form_t::span_call || form == ir::form_t::vector_call || form == ir::form_t::function_make || form == ir::form_t::interface_make;
        }

        // Whether access `access` of `row` only reads its place, so a program constant's read-only reference serves it
        // (plans/005-data 06 R41, plans/006-abstraction 05 R16): it reads it or copies out of it, passes it by `&` or
        // by value, whose parameter no callee writes, or binds an element of it for reading. By the IR's one table of
        // what an access does (`ir::touch_of`), which the element pins are held to; the verifier holds each row this
        // lets through to its own (`reference_mutable`, `argument_reference`). A function value's make and a call
        // through one take their value's and their captures' slots, a frame's alone (006/01 R1, R5).
        static bool _reads_in_place(const _function_state_t *state, const ir::instruction_t &row, uint32_t access)
        {
            ir::form_t form = ir::operation_info(row.opcode).form;
            if (form == ir::form_t::function_make || (form == ir::form_t::call_indirect && access == 0))
            {
                return false;
            }
            switch (ir::touch_of(state->ir, state->function, row, access))
            {
            case ir::touch_t::reads:
            case ir::touch_t::copies:
            case ir::touch_t::refers:
            case ir::touch_t::binds:
                return true;
            case ir::touch_t::writes:
            case ir::touch_t::refers_mutable:
            case ir::touch_t::binds_mutable:
                return false;
            }
            return false;
        }

        // Each candidate temporary whose `copy_constant` some read of it is outside the copy's block, and not dominated
        // by it, made `broken` (`_constants_in_place`'s second paragraph). Its scratch: a candidate's number by slot,
        // in `slot_constant`, and the blocks' bits, a block's words in turn, in `unzeroed`, which `_counted_slots`
        // fills afresh. False when an allocator refused.
        [[nodiscard]] static bool _copies_dominate(_function_state_t *state, uint32_t broken)
        {
            const ir::function_t *function = state->function;
            uint32_t slots = function->slots.count;
            uint32_t blocks = function->blocks.count;
            uint32_t candidates = 0;
            for (uint32_t slot = 0; slot < slots; slot++)
            {
                uint32_t writer = state->constant_writer.data[slot];
                state->slot_constant.data[slot] = writer == _NONE || writer == broken ? _NONE : candidates++;
            }
            if (candidates == 0)
            {
                return true;
            }
            uint32_t words = (candidates + 63) / 64;
            if (!_fill(&state->unzeroed, (blocks + 1) * words, ~uint64_t{0}))
            {
                return false;
            }
            uint64_t *walk = state->unzeroed.data + blocks * words;
            for (uint32_t word = 0; word < words; word++)
            {
                state->unzeroed.data[word] = 0; // the entry's: the layout's first block, block 0
            }
            for (uint32_t place = 0; place < state->order.count; place++)
            {
                uint32_t block = state->order.data[place];
                const ir::block_t &row = function->blocks.data[block];
                for (uint32_t word = 0; word < words; word++)
                {
                    walk[word] = state->unzeroed.data[block * words + word];
                }
                for (uint32_t index = 0; index < row.instruction_count; index++)
                {
                    const ir::instruction_t &held = _instruction(state, row.first_instruction + index);
                    for (uint32_t access = 0; access < held.access_count; access++)
                    {
                        uint32_t slot = function->accesses.data[held.first_access + access].slot;
                        uint32_t candidate = state->slot_constant.data[slot];
                        if (candidate != _NONE && state->constant_writer.data[slot] == row.first_instruction + index)
                        {
                            walk[candidate / 64] |= 1ull << (candidate % 64);
                        }
                    }
                }
                const ir::instruction_t &terminator = _instruction(state, row.first_instruction + row.instruction_count - 1);
                for (uint32_t edge = 0; edge < terminator.edge_count; edge++)
                {
                    uint32_t target = function->edges.data[terminator.first_edge + edge].target;
                    if (state->rank.data[target] <= place)
                    {
                        continue; // a back edge
                    }
                    for (uint32_t word = 0; word < words; word++)
                    {
                        state->unzeroed.data[target * words + word] &= walk[word];
                    }
                }
            }
            // Each read outside its copy's block checked against its block's bits.
            for (uint32_t instruction = 0; instruction < function->instructions.count; instruction++)
            {
                const ir::instruction_t &held = _instruction(state, instruction);
                for (uint32_t access = 0; access < held.access_count; access++)
                {
                    uint32_t slot = function->accesses.data[held.first_access + access].slot;
                    uint32_t candidate = state->slot_constant.data[slot];
                    if (candidate == _NONE || _instruction(state, state->constant_writer.data[slot]).block == held.block)
                    {
                        continue;
                    }
                    if ((state->unzeroed.data[held.block * words + candidate / 64] & (1ull << (candidate % 64))) == 0)
                    {
                        state->constant_writer.data[slot] = broken;
                    }
                }
            }
            for (uint32_t slot = 0; slot < slots; slot++)
            {
                state->slot_constant.data[slot] = _NONE;
            }
            return true;
        }

        // The temporaries read in place (R41, 006/05 R16), at the optimized level: each IR temporary whose first access
        // in the layout is a whole `copy_constant`, whose every other access only reads it (`_reads_in_place`), whose
        // every read the copy dominates, and whose constant the block holds whole, in its node or once more
        // (`_whole_of`), so that it has a place (`bytecode::constant_placed`). Nothing else writes it, so the
        // constant's place, which holds what that copy leaves, is what each read finds: the slot takes no frame slot,
        // its `copy_constant` is dropped, and its reads take a `constant_address` load (`_plan_accesses`). False when
        // an allocator refused.
        //
        // Dominance, for a read outside the copy's block: a forward pass over the layout, each block's bits the
        // temporaries copied on every path to its start, the entry's none and a join's the intersection of its forward
        // predecessors'. The layout puts dominators first and only a back edge goes backward (`_lay_out`); a back
        // edge's source is dominated by its target, and nothing clears a bit, so it would add nothing to the
        // intersection, and one pass is exact.
        [[nodiscard]] static bool _constants_in_place(_function_state_t *state)
        {
            const ir::function_t *function = state->function;
            uint32_t slots = function->slots.count;
            constexpr uint32_t broken = UINT32_MAX - 1; // a temporary that is not read in place
            if (!_fill(&state->slot_constant, slots, _NONE) || !_fill(&state->constant_writer, slots, _NONE))
            {
                return false;
            }
            if (!state->reads_constants_in_place)
            {
                return true;
            }
            for (uint32_t place = 0; place < state->order.count; place++)
            {
                const ir::block_t &block = function->blocks.data[state->order.data[place]];
                for (uint32_t index = 0; index < block.instruction_count; index++)
                {
                    uint32_t instruction = block.first_instruction + index;
                    const ir::instruction_t &row = _instruction(state, instruction);
                    for (uint32_t access = 0; access < row.access_count; access++)
                    {
                        const ir::access_t &taken = function->accesses.data[row.first_access + access];
                        uint32_t *writer = &state->constant_writer.data[taken.slot];
                        if (function->slots.data[taken.slot].kind != ir::slot_kind_t::temporary || *writer == broken)
                        {
                            continue;
                        }
                        if (*writer == _NONE)
                        {
                            *writer = row.opcode == ir::opcode_t::copy_constant && taken.index_count == 0 ? instruction : broken;
                            continue;
                        }
                        if (!_reads_in_place(state, row, access))
                        {
                            *writer = broken;
                        }
                    }
                }
            }
            if (!_copies_dominate(state, broken))
            {
                return false;
            }
            for (uint32_t slot = 0; slot < slots; slot++)
            {
                uint32_t writer = state->constant_writer.data[slot];
                if (writer == _NONE || writer == broken)
                {
                    continue;
                }
                uint32_t copied = _instruction(state, writer).immediate;
                const ir::structure_constant_t &held = state->ir->constants.data[copied];
                if (!ir::node_is_whole(state->ir, held) && (held.marks & ir::CONSTANT_WHOLE) == 0)
                {
                    continue; // past what the program may hold whole: copied, once before the loop that reads it
                }
                uint32_t constant = 0;
                if (!_whole_of(state, copied, &constant))
                {
                    return false;
                }
                PYCO_SCRIPT_ASSERT(bytecode::constant_placed(state->builder, constant), "a whole constant has a place");
                state->slot_constant.data[slot] = constant;
                state->dropped.data[writer] = 1;
            }
            return true;
        }

        // ---- the targets of a function's references -----------------------------------------------------------------

        // The marks of a target's words, as the verifier's: an element's base, one read in a place of another
        // element's reached for writing, a record within an optional, and a program constant's base.
        constexpr uint32_t _ELEMENT_BASE = 1u << 31;
        constexpr uint32_t _OUTER_WRITABLE = 1u << 30;
        constexpr uint32_t _WITHIN_OPTIONAL = 1u << 31;
        constexpr uint32_t _CONSTANT_BASE = UINT32_MAX - 1;

        // The target of `record`, its mark with it, at `offset` from `base`, in `place`: one of the function's, made
        // once, `slots` its slots before them. False when an allocator refused.
        [[nodiscard]] static bool _intern_target(_function_state_t *state, uint32_t slots, uint32_t base, uint32_t offset, uint32_t record, _place_t *place)
        {
            uint64_t key = static_cast<uint64_t>(base) << 32 | offset;
            const uint32_t *found = core::find(&state->hoisted, key);
            uint32_t last = _NONE;
            uint32_t target = found != nullptr ? *found : _NONE;
            for (; target != _NONE && state->targets.data[target].record != record; target = state->targets.data[target].next)
            {
                last = target;
            }
            if (target == _NONE)
            {
                target = state->targets.count;
                if (!core::push(&state->targets, _target_t{.base = base, .offset = offset, .record = record, .next = _NONE}) || (last == _NONE && !core::insert(&state->hoisted, key, target)))
                {
                    return false;
                }
                if (last != _NONE)
                {
                    state->targets.data[last].next = target;
                }
            }
            place->target = slots + target;
            place->base = base;
            place->offset = offset;
            place->record = record;
            return true;
        }

        // The place `taken` names, in `place`, each step of its path a target of the function's: a slot of the frame's
        // or its caller's, an element's, or a program constant read in place (R41).
        [[nodiscard]] static bool _place_of(_function_state_t *state, uint32_t slots, const ir::access_t &taken, _place_t *place)
        {
            const ir::function_t *function = state->function;
            const ir::slot_t &slot = function->slots.data[taken.slot];
            // The slot's record first: its fields' offsets are known once it is made, and no slot of the frame's made a
            // parameter's.
            uint32_t root = 0;
            if (!_record_of(state, slot.type, &root))
            {
                return false;
            }
            if (state->slot_constant.data[taken.slot] != _NONE)
            {
                place->writable = false;
                if (!_intern_target(state, slots, _CONSTANT_BASE, 0, root, place)) // its parts are targets beside it
                {
                    return false;
                }
            }
            else if (slot.kind == ir::slot_kind_t::element)
            {
                *place = state->element_places.data[taken.slot];
                PYCO_SCRIPT_ASSERT(place->target != _NONE, "an element slot's binding before its uses in the layout");
            }
            else
            {
                uint32_t index = state->slot_bytecode.data[taken.slot];
                // Writable, whatever a parameter's mode: every place within a slot is reached alike, so the mark an
                // optional's value takes of it is one for them all and changes no count.
                *place = {.target = index, .base = index, .offset = 0, .record = 0, .writable = true};
            }
            ir::type_t type = slot.type;
            for (uint32_t level = 0; level < taken.index_count;)
            {
                uint64_t offset = 0;
                uint32_t reach = level;
                ir::type_t reached = type;
                bool within = _field_step(state, taken, type, level, &offset, &reach, &reached);
                uint32_t record = 0;
                uint32_t marked = (place->record & _WITHIN_OPTIONAL) != 0 || (within && place->writable) ? _WITHIN_OPTIONAL : 0;
                if (!_record_of(state, reached, &record) || !_intern_target(state, slots, place->base, place->offset + static_cast<uint32_t>(offset), record | marked, place))
                {
                    return false;
                }
                place->writable = place->writable && !within;
                type = reached;
                level = reach + 1;
            }
            return true;
        }

        // Makes `place`, the place of a container or a span, the place of an element of it of `record`, bound for
        // writing or for reading. The verifier marks a read one's base in a container reached within an optional too
        // (AQ629), whose own target tells it from every other, so the count is the same without that mark.
        [[nodiscard]] static bool _enter_element(_function_state_t *state, uint32_t slots, uint32_t record, bool writable, _place_t *place)
        {
            bool outer = !writable && place->writable && place->base != _CONSTANT_BASE && (place->base & _ELEMENT_BASE) != 0;
            place->writable = writable && place->writable;
            return _intern_target(state, slots, _ELEMENT_BASE | (outer ? _OUTER_WRITABLE : 0) | place->target, 0, record, place);
        }

        // The targets of the references the emitted rows take, past the function's `slots` slots, in `targets`: what
        // the verifier interns, by its own key, since a function of more of the two together than SLOTS_MAXIMUM is one
        // it cannot name (E9917, AQ622). In the layout's order, so an element's binding comes before its uses. False
        // when an allocator refused.
        [[nodiscard]] static bool _count_targets(_function_state_t *state, uint32_t slots)
        {
            const ir::function_t *function = state->function;
            core::clear(&state->hoisted);
            core::clear(&state->targets);
            if (!_fill(&state->element_places, function->slots.count, _place_t{.target = _NONE, .base = 0, .offset = 0, .record = 0, .writable = false}))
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
                    if (state->dropped.data[instruction])
                    {
                        continue; // a constant's copy whose reads take its place (R41)
                    }
                    bool references = _takes_references(ir::operation_info(row.opcode).form);
                    bool binds = ir::operation_info(row.opcode).form == ir::form_t::element_reference;
                    if (binds && state->slot_case.data[function->accesses.data[row.first_access].slot] != _NONE)
                    {
                        continue; // its loads ask the tag by themselves
                    }
                    _place_t held = {};
                    for (uint32_t access = binds ? 1 : 0; access < row.access_count; access++)
                    {
                        ir::access_t taken = function->accesses.data[row.first_access + access];
                        if (!references && state->slot_constant.data[taken.slot] == _NONE)
                        {
                            continue; // a slot's own offsets, or an element's own address
                        }
                        taken.index_count = references ? taken.index_count : 0; // a constant's part, at its offset
                        // The slot's record first: `_made_access` asks its fields' offsets, which are known once it is
                        // made (AQ839).
                        uint32_t root = 0;
                        if (!_record_of(state, function->slots.data[taken.slot].type, &root))
                        {
                            return false;
                        }
                        const ir::access_t made = references && !binds ? _made_access(state, row, taken) : taken;
                        if (!_place_of(state, slots, made, &held))
                        {
                            return false;
                        }
                        if (made.index_count != taken.index_count)
                        {
                            // The record that the row wants, where the struct that it takes stands.
                            uint32_t ignored = 0;
                            uint32_t wanted = 0;
                            if (!_record_of(state, ir::access_type(state->ir, function, taken, &ignored), &wanted) || !_intern_target(state, slots, held.base, held.offset, wanted | (held.record & _WITHIN_OPTIONAL), &held))
                            {
                                return false;
                            }
                        }
                        bool scalar = access == 0 && (row.opcode == ir::opcode_t::span_load || row.opcode == ir::opcode_t::span_store);
                        if (!binds && !scalar)
                        {
                            continue;
                        }
                        // An element's binding (06 R4), its record its container's element's or a map's value's, or a
                        // span's scalar element (07 R23), whose record is the span's.
                        uint32_t leaf = 0;
                        uint32_t record = 0;
                        ir::type_t type = ir::access_type(state->ir, function, function->accesses.data[row.first_access + access], &leaf);
                        ir::type_t element = scalar ? type : function->slots.data[function->accesses.data[row.first_access].slot].type;
                        if (!_record_of(state, element, &record) || !_enter_element(state, slots, record, scalar ? row.opcode == ir::opcode_t::span_store : ir::binds_writable(row), &held))
                        {
                            return false;
                        }
                        if (binds)
                        {
                            state->element_places.data[function->accesses.data[row.first_access].slot] = held;
                        }
                    }
                }
            }
            core::clear(&state->hoisted);
            return true;
        }

        // Each IR local's and temporary's interval over the layout's positions, from its first access to its last, and
        // to a loop's end when an access is inside a loop its first access is outside, since the back edge brings
        // control round again (R15's loop rule, as R19 states it for slots). The intervals are scanned in their starts'
        // order, each taking a free frame slot of its record or a new one, and freeing it once the starts at its end
        // are served, so a slot read last where another is first written never shares that one's frame slot. The
        // frame slots are laid out in the order the scan made them, each at its record's alignment.
        // A container's interval reaches the last use of whatever is bound in it, an element or a span of it at any
        // depth: its frame slot is read through the reference there, so a call's result of the container's own type
        // may not take it (AQ641).
        static bool _frame_slots(_function_state_t *state)
        {
            const ir::function_t *function = state->function;
            uint32_t slots = function->slots.count;
            uint32_t positions = state->positions;
            state->slots_past = false;
            state->memory_past = false;
            state->memory_size = 0;
            core::clear(&state->frame_slots);
            core::clear(&state->frame_offsets);
            core::clear(&state->frame_types);
            core::clear(&state->frame_next);
            core::clear(&state->parameter_slots);
            if (!_fill(&state->slot_first, slots, _NONE) || !_fill(&state->slot_last, slots, uint32_t{0}) || !_fill(&state->slot_bytecode, slots, _NONE) || !_fill(&state->slot_offset, slots, uint32_t{0}) ||
                !_fill(&state->slot_starting, positions + 1, _NONE) || !_fill(&state->slot_ending, positions + 1, _NONE) || !_fill(&state->slot_next, slots, _NONE) || !_fill(&state->slot_end_next, slots, _NONE))
            {
                return false;
            }
            for (uint32_t place = 0; place < state->order.count; place++)
            {
                const ir::block_t &block = function->blocks.data[state->order.data[place]];
                for (uint32_t index = 0; index < block.instruction_count; index++)
                {
                    const ir::instruction_t &row = _instruction(state, block.first_instruction + index);
                    uint32_t position = state->position.data[block.first_instruction + index];
                    for (uint32_t access = 0; access < row.access_count; access++)
                    {
                        uint32_t slot = function->accesses.data[row.first_access + access].slot;
                        bool element = function->slots.data[slot].kind == ir::slot_kind_t::element;
                        if ((!_is_memory_slot(function, slot) && !element) || state->slot_constant.data[slot] != _NONE)
                        {
                            continue; // a constant read in place is no frame slot (R41); an element slot's interval is its address's
                        }
                        state->slot_first.data[slot] = state->slot_first.data[slot] == _NONE || position < state->slot_first.data[slot] ? position : state->slot_first.data[slot];
                        state->slot_last.data[slot] = position > state->slot_last.data[slot] ? position : state->slot_last.data[slot];
                    }
                }
            }
            // The loop rule: every loop holding an access but not the slot's first, from the access's innermost loop
            // out, its chain at most the nesting's depth.
            for (uint32_t place = 0; place < state->order.count; place++)
            {
                uint32_t block_index = state->order.data[place];
                const ir::block_t &block = function->blocks.data[block_index];
                for (uint32_t index = 0; index < block.instruction_count; index++)
                {
                    const ir::instruction_t &row = _instruction(state, block.first_instruction + index);
                    for (uint32_t access = 0; access < row.access_count; access++)
                    {
                        uint32_t slot = function->accesses.data[row.first_access + access].slot;
                        bool element = function->slots.data[slot].kind == ir::slot_kind_t::element;
                        if ((!_is_memory_slot(function, slot) && !element) || state->slot_constant.data[slot] != _NONE)
                        {
                            continue;
                        }
                        for (uint32_t loop = state->innermost_loop.data[block_index]; loop != _NONE; loop = state->innermost_loop.data[function->blocks.count + loop])
                        {
                            if (state->block_start.data[function->regions.data[loop].header] > state->slot_first.data[slot] && state->region_last.data[loop] > state->slot_last.data[slot])
                            {
                                state->slot_last.data[slot] = state->region_last.data[loop];
                            }
                        }
                    }
                }
            }
            // A binding's container after what is bound in it, the last binding first, so an outer container takes the
            // end an inner one was given (AQ641): a call's result, or a constant's element, which is read where it
            // stands (006/05 R16). An element's own end stays as it is, since its address is read no later: the end
            // goes on through `slot_next`, which the scan below reads for memory slots alone, to what it is bound in.
            for (uint32_t place = state->order.count; place > 0; place--)
            {
                const ir::block_t &block = function->blocks.data[state->order.data[place - 1]];
                for (uint32_t index = block.instruction_count; index > 0; index--)
                {
                    const ir::instruction_t &row = _instruction(state, block.first_instruction + index - 1);
                    if (_slot_effect(row.opcode) != _slot_effect_t::binds || row.access_count < 2)
                    {
                        continue;
                    }
                    uint32_t bound = function->accesses.data[row.first_access].slot;
                    uint32_t base = function->accesses.data[row.first_access + 1].slot;
                    uint32_t through = state->slot_next.data[bound];
                    uint32_t end = through != _NONE && through > state->slot_last.data[bound] ? through : state->slot_last.data[bound];
                    const bool element = function->slots.data[base].kind == ir::slot_kind_t::element;
                    uint32_t *held = element ? &state->slot_next.data[base] : &state->slot_last.data[base];
                    *held = *held == _NONE || end > *held ? end : *held;
                    // A payload whose loads ask the tag by themselves is read through the element's address, which
                    // lasts as long (plans/008-speed 02 S15).
                    if (element && state->slot_case.data[bound] != _NONE && state->slot_last.data[bound] > state->slot_last.data[base])
                    {
                        state->slot_last.data[base] = state->slot_last.data[bound];
                    }
                }
            }
            // The scan, by position: the intervals starting there take a frame slot, then those ending there free
            // theirs.
            uint32_t records = 0;
            for (uint32_t slot = slots; slot > 1; slot--)
            {
                uint32_t at = slot - 1;
                if (state->slot_first.data[at] == _NONE || function->slots.data[at].kind == ir::slot_kind_t::element)
                {
                    continue; // an element slot takes no frame slot: its accesses go through its address (R4)
                }
                uint32_t record = 0;
                if (!_record_of(state, function->slots.data[at].type, &record))
                {
                    return false;
                }
                records = record + 1 > records ? record + 1 : records;
                state->slot_next.data[at] = state->slot_starting.data[state->slot_first.data[at]];
                state->slot_starting.data[state->slot_first.data[at]] = at;
                state->slot_end_next.data[at] = state->slot_ending.data[state->slot_last.data[at]];
                state->slot_ending.data[state->slot_last.data[at]] = at;
            }
            if (!_fill(&state->free_head, records, _NONE))
            {
                return false;
            }
            for (uint32_t position = 0; position <= positions; position++)
            {
                for (uint32_t slot = state->slot_starting.data[position]; slot != _NONE; slot = state->slot_next.data[slot])
                {
                    uint32_t record = state->structure_records.data[function->slots.data[slot].type._value - ir::TYPE_COUNT];
                    uint32_t frame = state->free_head.data[record];
                    if (frame != _NONE)
                    {
                        state->free_head.data[record] = state->frame_next.data[frame];
                    }
                    else
                    {
                        frame = state->frame_slots.count;
                        if (!core::push(&state->frame_slots, record) || !core::push(&state->frame_types, function->slots.data[slot].type._value) || !core::push(&state->frame_next, _NONE))
                        {
                            return false;
                        }
                    }
                    state->slot_bytecode.data[slot] = frame;
                }
                for (uint32_t slot = state->slot_ending.data[position]; slot != _NONE; slot = state->slot_end_next.data[slot])
                {
                    uint32_t record = state->structure_records.data[function->slots.data[slot].type._value - ir::TYPE_COUNT];
                    uint32_t frame = state->slot_bytecode.data[slot];
                    state->frame_next.data[frame] = state->free_head.data[record];
                    state->free_head.data[record] = frame;
                }
            }
            // The frame slots that hold strings first, side by side, so one memset zeroes them all as the function
            // enters (005/05 R19): a stable partition, the IR slots' frame slots renumbered with it.
            state->counted_first = 0;
            state->counted_count = 0;
            uint32_t count = state->frame_slots.count;
            if (!_fill(&state->free_head, count, _NONE))
            {
                return false;
            }
            for (uint32_t pass = 0, placed = 0; pass < 2; pass++)
            {
                for (uint32_t frame = 0; frame < count; frame++)
                {
                    if (ir::holds_strings(state->ir, ir::type_t{state->frame_types.data[frame]}) == (pass == 0))
                    {
                        state->free_head.data[frame] = placed++;
                    }
                }
                state->counted_count = pass == 0 ? placed : state->counted_count;
            }
            if (!_fill(&state->frame_next, count, uint32_t{0}))
            {
                return false;
            }
            for (uint32_t pass = 0; pass < 2; pass++)
            {
                // The records, then the types, each moved to its frame slot's new place.
                core::array_t<uint32_t> *moved = pass == 0 ? &state->frame_slots : &state->frame_types;
                for (uint32_t frame = 0; frame < count; frame++)
                {
                    state->frame_next.data[state->free_head.data[frame]] = moved->data[frame];
                }
                for (uint32_t frame = 0; frame < count; frame++)
                {
                    moved->data[frame] = state->frame_next.data[frame];
                }
            }
            for (uint32_t slot = 1; slot < slots; slot++)
            {
                if (_is_memory_slot(function, slot) && state->slot_bytecode.data[slot] != _NONE)
                {
                    state->slot_bytecode.data[slot] = state->free_head.data[state->slot_bytecode.data[slot]];
                }
            }
            uint64_t cursor = 0;
            for (uint32_t frame = 0; frame < state->frame_slots.count; frame++)
            {
                bytecode::layout_t layout = _layout_of(state, ir::type_t{state->frame_types.data[frame]});
                uint64_t offset = (cursor + layout.alignment - 1) / layout.alignment * layout.alignment;
                cursor = offset + layout.size;
                if (cursor > bytecode::MEMORY_BYTES_MAXIMUM)
                {
                    state->memory_past = true;
                    return true;
                }
                if (!core::push(&state->frame_offsets, static_cast<uint32_t>(offset)))
                {
                    return false;
                }
            }
            state->memory_size = static_cast<uint32_t>(cursor);
            // The bytecode's slots: the frame slots, then the struct parameters' by place, then the results', then an
            // inline function's captures (006/01 R1, R6).
            uint32_t parameters = 0;
            uint32_t results = 0;
            uint32_t captures = 0;
            for (uint32_t slot = 1; slot < slots; slot++)
            {
                parameters += function->slots.data[slot].kind == ir::slot_kind_t::parameter ? 1 : 0;
                results += function->slots.data[slot].kind == ir::slot_kind_t::result ? 1 : 0;
                captures += function->slots.data[slot].kind == ir::slot_kind_t::captures ? 1 : 0;
            }
            if (!_fill(&state->parameter_slots, parameters + results + captures, _NONE))
            {
                return false;
            }
            uint32_t frames = state->frame_slots.count;
            for (uint32_t slot = 1; slot < slots; slot++)
            {
                const ir::slot_t &row = function->slots.data[slot];
                if (_is_memory_slot(function, slot))
                {
                    state->slot_offset.data[slot] = state->slot_bytecode.data[slot] == _NONE ? 0 : state->frame_offsets.data[state->slot_bytecode.data[slot]];
                    continue;
                }
                if (row.kind == ir::slot_kind_t::element)
                {
                    continue; // no bytecode slot: its accesses go through its address (06 R4)
                }
                uint32_t place = row.kind == ir::slot_kind_t::parameter ? row.index : row.kind == ir::slot_kind_t::result ? parameters + row.index : parameters + results;
                state->slot_bytecode.data[slot] = frames + place;
                state->parameter_slots.data[place] = slot;
            }
            // An inline function's captures have a slot too, and each target a reference reaches past the slots.
            uint32_t made = frames + parameters + results + captures;
            if (!_count_targets(state, made))
            {
                return false;
            }
            state->slots_past = static_cast<uint64_t>(made) + state->targets.count > state->slots_maximum;
            if (state->places != nullptr)
            {
                state->places[state->index] = made + state->targets.count;
            }
            return true;
        }

        // ---- the plan of each operand -------------------------------------------------------------------------------

        // The loop before which an instruction's loads are hoisted, or _NONE: its block's outermost, where the first
        // allocation hoists and an edge from outside enters that loop to load them on.
        static uint32_t _hoisting_loop(const _function_state_t *state, uint32_t block)
        {
            uint32_t loop = state->hoisting ? state->outermost_loop.data[block] : _NONE;
            return loop != _NONE && state->rank.data[state->function->regions.data[loop].header] != 0 ? loop : _NONE;
        }

        // A constant's hoisted load's key among `hoisted`'s: an IR constant's, or a program constant's place's.
        static uint64_t _load_key(uint32_t constant, _load_kind_t kind, uint32_t loop)
        {
            return (kind == _load_kind_t::constant_address ? uint64_t{1} << 63 : 0) | static_cast<uint64_t>(constant) << 32 | loop;
        }

        // A constant's load hoisted before `loop`, in `load`: the one there is, or a new one. False when an allocator
        // refused.
        [[nodiscard]] static bool _hoist(_function_state_t *state, uint32_t constant, _load_kind_t kind, uint32_t loop, uint32_t *load)
        {
            uint64_t key = _load_key(constant, kind, loop);
            if (const uint32_t *found = core::find(&state->hoisted, key))
            {
                *load = *found;
                return true;
            }
            *load = state->function->values.count + state->loads.count;
            return core::push(&state->loads, _load_t{.constant = constant, .loop = loop, .use = _NONE, .kind = kind, .slot = _NONE, .steps = 0, .base = _NONE}) && core::insert(&state->hoisted, key, *load);
        }

        // A register of its own for a constant an instruction reads, in `load`: hoisted before its outermost loop when
        // the first allocation hoists (R2, AQ4) and that loop is entered from outside, else loaded right before the
        // instruction. A program constant's reference (`kind` constant_address, R41) is hoisted the same way, under
        // keys of its own. False when an allocator refused.
        [[nodiscard]] static bool _load(_function_state_t *state, uint32_t constant, uint32_t instruction, uint32_t *load, _load_kind_t kind = _load_kind_t::constant)
        {
            uint32_t block = _instruction(state, instruction).block;
            uint32_t loop = _hoisting_loop(state, block);
            if (loop != _NONE)
            {
                return _hoist(state, constant, kind, loop, load);
            }
            *load = state->function->values.count + state->loads.count;
            return core::push(&state->loads, _load_t{.constant = constant, .loop = _NONE, .use = instruction, .kind = kind, .slot = _NONE, .steps = 0, .base = _NONE});
        }

        // The value whose register holds `value`'s bits: its own, or, of a free conversion, its operand's, on from
        // there. What reads the result reads that one, so a value read as both its types stands in one register.
        static uint32_t _held_as(_function_state_t *state, uint32_t value)
        {
            const ir::function_t *function = state->function;
            while (function->values.data[value].kind == ir::value_kind_t::result)
            {
                const uint32_t owner = function->values.data[value].owner;
                const ir::instruction_t &row = _instruction(state, owner);
                const uint32_t operand = ir::operation_info(row.opcode).form == ir::form_t::conversion ? function->operands.data[row.first_operand]._value : _NONE;
                if (operand == _NONE || _value_is_constant(state, operand) || _select(state, owner).shape != _shape_t::free)
                {
                    break;
                }
                value = operand;
            }
            return value;
        }

        // Whether a result is a free conversion's, `_held_as` another's.
        static bool _is_held_as_another(_function_state_t *state, uint32_t value)
        {
            return state->shapes_loops && _held_as(state, value) != value;
        }

        // What feeds an operand that must be in a register, in `feed`: its value, or a constant's load.
        [[nodiscard]] static bool _register_feed(_function_state_t *state, uint32_t value, uint32_t instruction, uint32_t *feed)
        {
            if (_value_is_constant(state, value))
            {
                return _load(state, value, instruction, feed);
            }
            *feed = state->shapes_loops ? _held_as(state, value) : value;
            return true;
        }

        // A slot's own key among `path_numbers`': its constant's, or its bytecode slot's.
        static uint64_t _root_key(const _function_state_t *state, uint32_t slot)
        {
            uint32_t constant = state->slot_constant.data[slot];
            return uint64_t{1} << 63 | (constant != _NONE ? uint64_t{1} << 62 | constant : state->slot_bytecode.data[slot]);
        }

        // The number of an access's path, for `hoisted`'s keys, _NONE where its address may change in a loop, an
        // element's or a span's, or is a register's from the entry on, a parameter's own: by its bytecode slot, which
        // slots that share a place share, or its constant, then a field at a time. With `make` false, _NONE for a path
        // that has no number.
        [[nodiscard]] static bool _path_number(_function_state_t *state, const ir::access_t &access, bool make, uint32_t *number)
        {
            const ir::function_t *function = state->function;
            *number = _NONE;
            uint32_t constant = state->slot_constant.data[access.slot];
            bool memory = _is_memory_slot(function, access.slot);
            if (function->slots.data[access.slot].kind == ir::slot_kind_t::element || (access.index_count == 0 && (constant != _NONE || !memory)))
            {
                return true;
            }
            uint64_t key = _root_key(state, access.slot);
            for (uint32_t level = 0; level <= access.index_count; level++)
            {
                const uint32_t *found = core::find(&state->path_numbers, key);
                uint32_t held = found != nullptr ? *found : state->path_numbers.count;
                if (found == nullptr && !make)
                {
                    return true;
                }
                if (found == nullptr && !core::insert(&state->path_numbers, key, held))
                {
                    return false;
                }
                if (level == access.index_count)
                {
                    *number = held;
                    return true;
                }
                key = uint64_t{held} << 32 | function->path.data[access.first_index + level];
            }
            return true;
        }

        static uint64_t _path_key(uint32_t number, uint32_t loop)
        {
            return uint64_t{1} << 62 | uint64_t{number} << 32 | loop;
        }

        // The addresses hoisted before a loop (plans/008-speed 01 B): each that a block takes which every round of its
        // innermost loop passes, so one that only an arm of an `if` or a `match` takes is loaded in that arm, unless
        // another block's is the same.
        static bool _hoist_addresses(_function_state_t *state)
        {
            const ir::function_t *function = state->function;
            core::clear(&state->path_numbers);
            for (uint32_t place = 0; place < state->order.count; place++)
            {
                uint32_t block = state->order.data[place];
                uint32_t loop = state->shapes_loops ? _hoisting_loop(state, block) : _NONE;
                const ir::block_t &row = function->blocks.data[block];
                for (uint32_t index = 0; index < row.instruction_count && loop != _NONE && state->every_round.data[block] != 0; index++)
                {
                    uint32_t instruction = row.first_instruction + index;
                    const ir::instruction_t &taking = _instruction(state, instruction);
                    const bool cased = taking.opcode == ir::opcode_t::load && state->slot_case.data[function->accesses.data[taking.first_access].slot] != _NONE;
                    if (state->dropped.data[instruction] || (!cased && !_takes_references(ir::operation_info(taking.opcode).form)) ||
                        (taking.opcode == ir::opcode_t::case_reference && state->slot_case.data[function->accesses.data[taking.first_access].slot] != _NONE))
                    {
                        continue;
                    }
                    for (uint32_t access = taking.first_access; access < taking.first_access + taking.access_count; access++)
                    {
                        uint32_t number = _NONE;
                        const ir::access_t taken = cased ? ir::access_t{.slot = _case_holder(state, function->accesses.data[access].slot), .first_index = 0, .index_count = 0} : _made_access(state, taking, function->accesses.data[access]);
                        if (!_path_number(state, taken, true, &number))
                        {
                            return false;
                        }
                        if (number == _NONE || core::find(&state->hoisted, _path_key(number, loop)) != nullptr)
                        {
                            continue;
                        }
                        uint32_t load = function->values.count + state->loads.count;
                        if (!core::push(&state->loads, _load_t{.constant = cased ? _NONE : access, .loop = loop, .use = _NONE, .kind = _load_kind_t::address, .slot = taken.slot, .steps = taken.index_count, .base = _NONE}) ||
                            !core::insert(&state->hoisted, _path_key(number, loop), load))
                        {
                            return false;
                        }
                    }
                }
            }
            return true;
        }

        // One slot's hoisted addresses before one loop share the slot's own (plans/008-speed 01 L12): the load of the
        // slot's address where the loop has it, or else the first of the fields', in whose register the slot's address
        // stands until the others are made from it. So an entry of the loop takes one row for each slot and one for
        // each field, and no register more. A constant's parts share its place, which the loop holds already wherever
        // a round reads one, by its tag, or else holds from here on (AQ809).
        [[nodiscard]] static bool _share_addresses(_function_state_t *state)
        {
            const ir::function_t *function = state->function;
            const uint32_t planned = state->loads.count;
            for (uint32_t load = 0; load < planned; load++)
            {
                const _load_t row = state->loads.data[load];
                if (row.kind != _load_kind_t::address || row.loop == _NONE || row.constant == _NONE || row.steps == 0)
                {
                    continue;
                }
                uint32_t base = _NONE;
                if (state->slot_constant.data[row.slot] != _NONE)
                {
                    if (!_hoist(state, state->slot_constant.data[row.slot], _load_kind_t::constant_address, row.loop, &base))
                    {
                        return false;
                    }
                }
                else if (_is_memory_slot(function, row.slot)) // a parameter's address is in a register from the entry on
                {
                    const uint32_t *root = core::find(&state->path_numbers, _root_key(state, row.slot));
                    PYCO_SCRIPT_ASSERT(root != nullptr, "a hoisted path's slot has its number");
                    const uint64_t key = _path_key(*root, row.loop);
                    const uint32_t *shared = core::find(&state->hoisted, key);
                    base = shared != nullptr ? *shared : _NONE;
                    if (shared == nullptr && !core::insert(&state->hoisted, key, function->values.count + load))
                    {
                        return false;
                    }
                }
                state->loads.data[load].base = base;
            }
            return true;
        }

        // The access of `row` before `access` that names the same place, or `access` itself: `v += w` reads what it
        // writes (plans/008-speed 02 M6), by one reference. A call's go to its window, each by itself.
        static uint32_t _named_before(const ir::function_t *function, const ir::instruction_t &row, uint32_t access)
        {
            const ir::access_t &taken = function->accesses.data[row.first_access + access];
            const core::view_t<const uint32_t> path = {.data = function->path.data + taken.first_index, .count = taken.index_count};
            uint32_t before = ir::is_call(ir::operation_info(row.opcode).form) ? access : 0;
            for (; before < access; before++)
            {
                const ir::access_t &held = function->accesses.data[row.first_access + before];
                if (held.index_count == taken.index_count && ir::paths_meet(held.slot, {.data = function->path.data + held.first_index, .count = held.index_count}, taken.slot, path))
                {
                    break;
                }
            }
            return before;
        }

        // An instruction's accesses' feeds: a memory slot's reference loaded right before it, when its operation takes
        // references, or a parameter's or result's address, or a constant's read in place, which a load of a scalar in
        // it reads through too.
        [[nodiscard]] static bool _plan_accesses(_function_state_t *state, uint32_t instruction)
        {
            const ir::function_t *function = state->function;
            const ir::instruction_t &row = _instruction(state, instruction);
            bool references = _takes_references(ir::operation_info(row.opcode).form);
            uint32_t values = function->values.count;
            for (uint32_t access = 0; access < row.access_count; access++)
            {
                // A scalar of a payload in its enum's place is loaded through a reference to what holds the enum.
                ir::access_t taken = function->accesses.data[row.first_access + access];
                const bool cased = state->slot_case.data[taken.slot] != _NONE;
                const uint32_t named = cased ? _NONE : row.first_access + access;
                taken = cased ? ir::access_t{.slot = _case_holder(state, taken.slot), .first_index = 0, .index_count = 0} : taken;
                references = references || cased;
                uint32_t slot = taken.slot;
                const uint32_t before = references && !cased ? _named_before(function, row, access) : access;
                if (before != access)
                {
                    state->access_feeds.data[row.first_access + access] = state->access_feeds.data[row.first_access + before];
                    continue;
                }
                taken = cased ? taken : _made_access(state, row, taken);
                uint32_t loop = references ? _hoisting_loop(state, row.block) : _NONE;
                uint32_t number = _NONE;
                if (loop != _NONE && !_path_number(state, taken, false, &number))
                {
                    return false;
                }
                const uint32_t *held = number == _NONE ? nullptr : core::find(&state->hoisted, _path_key(number, loop));
                if (held != nullptr)
                {
                    state->access_feeds.data[row.first_access + access] = *held;
                    continue;
                }
                if (state->slot_constant.data[slot] != _NONE)
                {
                    // A constant read in place (R41): its read-only reference, hoisted as a constant is; for a field's
                    // reference, that one and then `address_field` from it, into a register of its own.
                    uint32_t *feed = &state->access_feeds.data[row.first_access + access];
                    uint32_t base = _NONE;
                    if (!_load(state, state->slot_constant.data[slot], instruction, &base, _load_kind_t::constant_address))
                    {
                        return false;
                    }
                    *feed = base;
                    if (references && taken.index_count > 0)
                    {
                        *feed = values + state->loads.count;
                        if (!core::push(&state->loads, _load_t{.constant = row.first_access + access, .loop = _NONE, .use = instruction, .kind = _load_kind_t::address, .slot = slot, .steps = taken.index_count, .base = base}))
                        {
                            return false;
                        }
                    }
                }
                else if (references && (taken.index_count > 0 || (access == 0 && (row.opcode == ir::opcode_t::span_load || row.opcode == ir::opcode_t::span_store))))
                {
                    // A field path's reference (R22): a register of its own, the slot's reference or address and then
                    // `address_field` to the field. A span's scalar element's (005/07 R23) likewise a register of its
                    // own for the instruction, which its element's reference is made into, the span read from the
                    // slot's reference or address.
                    state->access_feeds.data[row.first_access + access] = values + state->loads.count;
                    if (!core::push(&state->loads, _load_t{.constant = row.first_access + access, .loop = _NONE, .use = instruction, .kind = _load_kind_t::address, .slot = slot, .steps = taken.index_count, .base = _NONE}))
                    {
                        return false;
                    }
                }
                else if (!_is_memory_slot(function, slot))
                {
                    state->access_feeds.data[row.first_access + access] = state->slot_address.data[slot];
                }
                else if (references)
                {
                    state->access_feeds.data[row.first_access + access] = values + state->loads.count;
                    if (!core::push(&state->loads, _load_t{.constant = named, .loop = _NONE, .use = instruction, .kind = _load_kind_t::address, .slot = slot, .steps = taken.index_count, .base = _NONE}))
                    {
                        return false;
                    }
                }
            }
            return true;
        }

        // The entry's registers: each bytecode parameter's, in its window place, a scalar parameter the entry block's,
        // a struct parameter's or a result's its address (01-2 design §2).
        static bool _entry_values(_function_state_t *state)
        {
            const ir::function_t *function = state->function;
            const ir::signature_t &signature = function->signature;
            const ir::type_t *types = state->ir->types.data + signature.first_type;
            const ir::block_t &entry = function->blocks.data[0];
            core::clear(&state->entry_values);
            uint32_t scalar = 0;
            uint32_t structure = 0;
            for (uint32_t index = 0; index < signature.parameter_count; index++)
            {
                uint32_t value = ir::is_structure(types[index]) ? state->slot_address.data[state->parameter_slots.data[structure++]] : (scalar < entry.parameter_count ? entry.first_parameter + scalar++ : _NONE);
                if (!core::push(&state->entry_values, value))
                {
                    return false;
                }
            }
            uint32_t declared = signature.result_count - signature.write_back_count;
            for (uint32_t index = 0; index < declared; index++)
            {
                if (ir::is_structure(types[signature.parameter_count + index]) && !core::push(&state->entry_values, state->slot_address.data[state->parameter_slots.data[structure++]]))
                {
                    return false;
                }
            }
            // An inline function's captures' address, its last parameter, where a call through its value writes it
            // (006/01 R1).
            return ir::captures_slot(function) == 0 || core::push(&state->entry_values, state->slot_address.data[state->parameter_slots.data[structure]]);
        }

        static bool _plan(_function_state_t *state)
        {
            const ir::function_t *function = state->function;
            core::clear(&state->loads);
            core::clear(&state->hoisted);
            if (!_fill(&state->feeds, function->operands.count, _NONE) || !_fill(&state->access_feeds, function->accesses.count, _NONE) || !_fill(&state->slot_address, function->slots.count, _NONE))
            {
                return false;
            }
            // Every struct parameter's and result's address, in its window register from the entry on, read or not.
            for (uint32_t place = 0; place < state->parameter_slots.count; place++)
            {
                uint32_t slot = state->parameter_slots.data[place];
                state->slot_address.data[slot] = function->values.count + state->loads.count;
                if (!core::push(&state->loads, _load_t{.constant = _NONE, .loop = _NONE, .use = _NONE, .kind = _load_kind_t::parameter, .slot = slot, .steps = 0, .base = _NONE}))
                {
                    return false;
                }
            }
            if (!_entry_values(state))
            {
                return false;
            }
            // Each element slot's address (06 R4, R43): written by its one `element_reference`, read by its accesses.
            for (uint32_t instruction = 0; instruction < function->instructions.count; instruction++)
            {
                const ir::instruction_t &row = _instruction(state, instruction);
                uint32_t slot = row.access_count > 0 ? function->accesses.data[row.first_access].slot : 0;
                if (ir::operation_info(row.opcode).form != ir::form_t::element_reference || state->slot_case.data[slot] != _NONE || state->rank.data[row.block] == _NONE)
                {
                    continue;
                }
                PYCO_SCRIPT_ASSERT(state->slot_address.data[slot] == _NONE, "an element slot bound by one instruction");
                state->slot_address.data[slot] = function->values.count + state->loads.count;
                if (!core::push(&state->loads, _load_t{.constant = _NONE, .loop = _NONE, .use = instruction, .kind = _load_kind_t::element, .slot = slot, .steps = 0, .base = _NONE}))
                {
                    return false;
                }
            }
            if (!_hoist_addresses(state))
            {
                return false;
            }
            for (uint32_t place = 0; place < state->order.count; place++)
            {
                const ir::block_t &block = function->blocks.data[state->order.data[place]];
                for (uint32_t index = 0; index < block.instruction_count; index++)
                {
                    uint32_t instruction = block.first_instruction + index;
                    if (state->dropped.data[instruction])
                    {
                        continue; // a `zero` the entry already did (R41): no reference loaded for it
                    }
                    if (_instruction(state, instruction).opcode == ir::opcode_t::case_reference && state->slot_case.data[function->accesses.data[_instruction(state, instruction).first_access].slot] != _NONE)
                    {
                        continue; // its loads ask the tag by themselves
                    }
                    const ir::instruction_t &row = _instruction(state, instruction);
                    const ir::operation_info_t &info = ir::operation_info(row.opcode);
                    uint32_t first = row.first_operand;
                    if (!_plan_accesses(state, instruction))
                    {
                        return false;
                    }
                    switch (info.form)
                    {
                    case ir::form_t::call:
                    case ir::form_t::call_indirect:
                    case ir::form_t::member_call:
                    case ir::form_t::host_call:
                    case ir::form_t::return_values:
                        // A constant goes straight into its window's or its return's register.
                        for (uint32_t slot = 0; slot < row.operand_count; slot++)
                        {
                            state->feeds.data[first + slot] = function->operands.data[first + slot]._value;
                        }
                        break;
                    case ir::form_t::store:
                    case ir::form_t::make_case_of:
                        // The stored value in a register, a constant loaded into one.
                        if (!_register_feed(state, function->operands.data[first]._value, instruction, &state->feeds.data[first]))
                        {
                            return false;
                        }
                        break;
                    case ir::form_t::load:
                    case ir::form_t::copy:
                    case ir::form_t::copy_constant:
                    case ir::form_t::zero:
                    case ir::form_t::compare:
                    case ir::form_t::make_case:
                    case ir::form_t::unpack_case:
                    case ir::form_t::append:
                    case ir::form_t::join:
                    case ir::form_t::measure:
                    case ir::form_t::move:
                    case ir::form_t::find:
                    case ir::form_t::trim:
                        break;
                    case ir::form_t::byte:
                    case ir::form_t::decode:
                    case ir::form_t::slice:
                    case ir::form_t::text:
                    // An array's index, value and a slice's bounds in registers, a constant loaded into one (005/06).
                    case ir::form_t::array_measure:
                    case ir::form_t::array_load:
                    case ir::form_t::array_store:
                    case ir::form_t::array_push:
                    case ir::form_t::array_pop:
                    case ir::form_t::array_slice:
                    case ir::form_t::array_record_load:
                    case ir::form_t::array_record_store:
                    case ir::form_t::array_record_push:
                    case ir::form_t::array_record_pop:
                    case ir::form_t::array_split:
                    // A fixed array's index and value likewise (005/06 R2), but a scalar row's constant index inside
                    // it, which emission folds to an offset (`_fixed_index_folds`) and so is no register.
                    case ir::form_t::fixed_load:
                    case ir::form_t::fixed_store:
                    // An element's reference's index likewise (R4).
                    case ir::form_t::element_reference:
                        for (uint32_t slot = 0; slot < row.operand_count; slot++)
                        {
                            state->feeds.data[first + slot] = _IMMEDIATE;
                            if ((slot != 0 || !_fixed_index_folds(state, row)) && !_register_feed(state, function->operands.data[first + slot]._value, instruction, &state->feeds.data[first + slot]))
                            {
                                return false;
                            }
                        }
                        break;
                    case ir::form_t::fixed_record_load:
                    case ir::form_t::fixed_record_store:
                    case ir::form_t::fixed_fill:
                    case ir::form_t::fixed_record_fill:
                    case ir::form_t::fixed_slice:
                    case ir::form_t::array_call:
                    // A map's scalar key and value and a loop's position likewise (005/07), and a span's bounds, index
                    // and scalar value (R23).
                    case ir::form_t::map_call:
                    case ir::form_t::map_measure:
                    case ir::form_t::span_call:
                    case ir::form_t::vector_call:  // a scalar form's value (005/08)
                    case ir::form_t::strings_call: // `repeat`'s count, a padding's width and fill (005-data 10)
                    case ir::form_t::interface_make: // a held scalar (006/02 R2)
                        // A string's offsets in registers, a constant loaded into one (005/05), and a text write's
                        // scalar value (R27).
                        for (uint32_t slot = 0; slot < row.operand_count; slot++)
                        {
                            if (!_register_feed(state, function->operands.data[first + slot]._value, instruction, &state->feeds.data[first + slot]))
                            {
                                return false;
                            }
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
                    case ir::form_t::trap_message:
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
            if (!_share_addresses(state) || !_fill(&state->loop_loads, function->regions.count, _NONE) || !_fill(&state->next_loop_load, state->loads.count, _NONE))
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
                        // A free conversion's result that nothing reads by its own register has none.
                        const uint32_t made = instruction.first_result + result;
                        if (state->first_range.data[made] == _NONE && _is_held_as_another(state, made))
                        {
                            continue;
                        }
                        if (!_define(state, made, position))
                        {
                            return false;
                        }
                        _make_dead(state, made);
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
                // A parameter's address lives from the entry to the function's end, in its window register.
                if (row.kind == _load_kind_t::parameter)
                {
                    if (!_add_range(state, values + load, state->block_start.data[0], state->positions))
                    {
                        return false;
                    }
                    continue;
                }
                // An element slot's address from its binding to its slot's last access, a loop's end when it is used in
                // a loop its binding is outside (the slots' own interval, `_frame_slots`).
                if (row.kind == _load_kind_t::element)
                {
                    uint32_t last = state->slot_last.data[row.slot];
                    uint32_t from = state->position.data[row.use];
                    if (!_add_range(state, values + load, from, last > from ? last : from + 1))
                    {
                        return false;
                    }
                    continue;
                }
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

        // The way out's hints of a branch that goes back or out, by `wanted` as a scratch, given back as it was.
        static void _hint_outside(_function_state_t *state, const ir::instruction_t &branch, uint32_t place)
        {
            const ir::function_t *function = state->function;
            const ir::edge_t *back = &function->edges.data[branch.first_edge];
            const ir::edge_t *out = back + 1;
            if (state->rank.data[out->target] <= place)
            {
                const ir::edge_t *other = back;
                back = out;
                out = other;
            }
            if (state->rank.data[back->target] > place || state->rank.data[out->target] <= place)
            {
                return;
            }
            for (uint32_t argument = 0; argument < back->argument_count; argument++)
            {
                state->wanted.data[function->arguments.data[back->first_argument + argument]._value] = function->blocks.data[back->target].first_parameter + argument;
            }
            for (uint32_t argument = 0; argument < out->argument_count; argument++)
            {
                uint32_t value = function->arguments.data[out->first_argument + argument]._value;
                const ir::value_row_t &row = function->values.data[value];
                if (row.kind == ir::value_kind_t::parameter && row.owner == back->target && state->wanted.data[value] != _NONE)
                {
                    state->hints.data[function->blocks.data[out->target].first_parameter + argument] = state->wanted.data[value];
                }
            }
            for (uint32_t argument = 0; argument < back->argument_count; argument++)
            {
                state->wanted.data[function->arguments.data[back->first_argument + argument]._value] = _NONE;
            }
        }

        // A block's parameter takes its first forward edge's argument's register when it is free, and an argument on a
        // back edge its parameter's, so a loop's carried values stay in place, the back edge first. Where a branch goes
        // back or out, and a parameter of the header is passed on both ways, what takes it outside takes the register
        // of what takes it in the header, where the way back's moves have put it by then (plans/008-speed 01 D2): its
        // own is written over.
        static bool _hints(_function_state_t *state)
        {
            const ir::function_t *function = state->function;
            if (!_fill(&state->hints, _value_count(state), _NONE) || !_fill(&state->wanted, _value_count(state), _NONE))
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
                if (state->shapes_loops && state->hoisting && terminator.edge_count == 2)
                {
                    _hint_outside(state, terminator, place);
                }
                // A free conversion's result takes its operand's register, and is then no instruction.
                const ir::block_t &row = function->blocks.data[block];
                for (uint32_t index = 0; index + 1 < row.instruction_count; index++)
                {
                    const ir::instruction_t &instruction = _instruction(state, row.first_instruction + index);
                    if (ir::operation_info(instruction.opcode).form == ir::form_t::conversion)
                    {
                        uint32_t operand = function->operands.data[instruction.first_operand]._value;
                        if (!_value_is_constant(state, operand) && _select(state, row.first_instruction + index).shape == _shape_t::free)
                        {
                            state->hints.data[instruction.first_result] = operand;
                        }
                    }
                }
            }
            return true;
        }

        // ---- the linear scan (R5) -----------------------------------------------------------------------------------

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
                    uint32_t index = word * 64 + core::trailing_zeros(free);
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
                    return (word - 1) * 64 + 64 - core::leading_zeros(used);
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

        // A value in the register chosen for it; with none, no register is left, where it must have one now.
        static void _hold(_function_state_t *state, _registers_t *registers, uint32_t value, uint32_t chosen, bool now)
        {
            if (chosen == _NONE)
            {
                state->out_of_registers = state->out_of_registers || now;
                return;
            }
            _take(registers, chosen);
            state->registers.data[value] = chosen;
            state->highest = state->highest == _NONE || chosen > state->highest ? chosen : state->highest;
        }

        static void _give(_function_state_t *state, _registers_t *registers, uint32_t value)
        {
            _hold(state, registers, value, _hint_is_free(state, registers, value) ? state->registers.data[state->hints.data[value]] : _lowest_free(registers), true);
        }

        // Which of a function's values a scan places (plans/008-speed 01 D1): all, or those placed first, or the rest.
        enum class _placed_t : uint32_t
        {
            all,
            first,
            rest,
        };

        // The values placed first: each that lives over a call, each result of one, whose window fixes its register,
        // and the entry's, pinned to theirs. So a call's window depends on them alone, and is known before the rest
        // are placed, which end at a call or before it.
        [[nodiscard]] static bool _place_first(_function_state_t *state)
        {
            const ir::function_t *function = state->function;
            if (!_fill(&state->placed_first, _value_count(state), uint8_t{0}) || !_fill(&state->calls_to, state->positions + 2, uint32_t{0}) || !_fill(&state->wanted, _value_count(state), _NONE) ||
                !_fill(&state->next_on_register, state->ranges.count, _NONE) || !_fill(&state->header_registers, function->regions.count, _registers_t{}))
            {
                return false;
            }
            for (uint32_t instruction = 0; instruction < function->instructions.count; instruction++)
            {
                const ir::instruction_t &row = _instruction(state, instruction);
                if (state->rank.data[row.block] == _NONE || !ir::is_call(ir::operation_info(row.opcode).form))
                {
                    continue;
                }
                state->calls_to.data[state->position.data[instruction] + 1]++;
                for (uint32_t result = 0; result < row.result_count; result++)
                {
                    state->placed_first.data[row.first_result + result] = 1;
                }
            }
            for (uint32_t position = 1; position < state->calls_to.count; position++)
            {
                state->calls_to.data[position] += state->calls_to.data[position - 1];
            }
            for (uint32_t range = 0; range < state->ranges.count; range++)
            {
                const _range_t &row = state->ranges.data[range];
                if (row.to > row.from && state->calls_to.data[row.to] > state->calls_to.data[row.from + 1])
                {
                    state->placed_first.data[row.value] = 1; // a call after its range's start and before its end
                }
            }
            for (uint32_t place = 0; place < state->entry_values.count; place++)
            {
                if (state->entry_values.data[place] != _NONE)
                {
                    state->placed_first.data[state->entry_values.data[place]] = 1;
                }
            }
            return true;
        }

        // Whether what a window's place or an edge passes has a register: an IR value but a constant, or a load.
        static bool _has_register(const _function_state_t *state, uint32_t value)
        {
            uint32_t values = state->function->values.count;
            return value < values ? !_value_is_constant(state, value) : value - values < state->loads.count;
        }

        // A call's window, `width` registers from `lowest` or above it: from where the most of its arguments, among the
        // values placed first, stand in their places already (L14), or from `lowest`.
        static uint32_t _window_of(const _function_state_t *state, const ir::instruction_t &row, uint32_t lowest, uint32_t width)
        {
            uint32_t values[_VALUE_REGISTERS];
            uint8_t standing[_VALUE_REGISTERS + 1] = {};
            uint32_t best = lowest;
            _arguments(state, row, values);
            for (uint32_t slot = 0; slot < row.operand_count + row.access_count; slot++)
            {
                uint32_t at = _has_register(state, values[slot]) && state->placed_first.data[values[slot]] != 0 ? state->registers.data[values[slot]] : _NONE;
                if (at != _NONE && at >= lowest + slot && at - slot + width <= _VALUE_REGISTERS)
                {
                    standing[at - slot]++;
                    best = standing[at - slot] > standing[best] ? at - slot : best;
                }
            }
            return best;
        }

        // The registers the rest are wanted in: an argument's place in the window of the call that reads it, and, for
        // what an edge passes, the register of its other end, where that is placed already, or wanted already.
        static void _want(_function_state_t *state)
        {
            const ir::function_t *function = state->function;
            for (uint32_t instruction = 0; instruction < function->instructions.count; instruction++)
            {
                if (state->windows.data[instruction] == _NONE)
                {
                    continue;
                }
                const ir::instruction_t &row = _instruction(state, instruction);
                uint32_t values[_VALUE_REGISTERS];
                _arguments(state, row, values);
                for (uint32_t slot = 0; slot < row.operand_count + row.access_count; slot++)
                {
                    if (_has_register(state, values[slot]) && state->placed_first.data[values[slot]] == 0 && state->wanted.data[values[slot]] == _NONE)
                    {
                        state->wanted.data[values[slot]] = state->windows.data[instruction] + slot;
                    }
                }
            }
            for (uint32_t place = 0; place < state->order.count; place++)
            {
                const ir::instruction_t &terminator = _instruction(state, _terminator(state, state->order.data[place]));
                for (uint32_t edge = 0; edge < terminator.edge_count; edge++)
                {
                    const ir::edge_t &row = function->edges.data[terminator.first_edge + edge];
                    const bool back = state->rank.data[row.target] <= place;
                    for (uint32_t argument = 0; argument < row.argument_count; argument++)
                    {
                        uint32_t value = function->arguments.data[row.first_argument + argument]._value;
                        uint32_t parameter = function->blocks.data[row.target].first_parameter + argument;
                        if (_value_is_constant(state, value))
                        {
                            continue;
                        }
                        const bool passed = state->placed_first.data[value] != 0;
                        const bool taken = state->placed_first.data[parameter] != 0;
                        if (!passed && taken && state->wanted.data[value] == _NONE)
                        {
                            state->wanted.data[value] = state->registers.data[parameter];
                        }
                        else if (passed && !taken && back && state->wanted.data[parameter] == _NONE)
                        {
                            state->wanted.data[parameter] = state->registers.data[value]; // a loop's result comes back there
                        }
                        else if (!passed && !taken && state->wanted.data[parameter] == _NONE)
                        {
                            state->wanted.data[parameter] = state->wanted.data[value];
                        }
                        else if (!passed && !taken && state->wanted.data[value] == _NONE)
                        {
                            state->wanted.data[value] = state->wanted.data[parameter];
                        }
                    }
                }
            }
        }

        // What the rest see of the values placed first: the registers they hold at a position, and in each register the
        // next range of theirs to come.
        struct _held_t
        {
            _registers_t now;
            uint32_t next[_VALUE_REGISTERS];
        };

        // Whether a register is open to one of the rest whose last range ends at `end`: free of the rest now, which is
        // enough of them (`_scan`), and of those placed first until then.
        static bool _is_open(const _function_state_t *state, const _registers_t *registers, const _held_t *held, uint32_t index, uint32_t end)
        {
            return index < _VALUE_REGISTERS && _is_free(registers, index) && _is_free(&held->now, index) && (held->next[index] == _NONE || state->ranges.data[held->next[index]].from >= end);
        }

        // The lowest open register that is not in `apart`, or _NONE.
        static uint32_t _lowest_open(const _function_state_t *state, const _registers_t *registers, const _held_t *held, uint32_t end, const _registers_t &apart)
        {
            for (uint32_t word = 0; word < 4; word++)
            {
                for (uint64_t open = ~(registers->used[word] | held->now.used[word] | apart.used[word]); open != 0; open &= open - 1)
                {
                    uint32_t index = word * 64 + core::trailing_zeros(open);
                    if (_is_open(state, registers, held, index, end))
                    {
                        return index;
                    }
                }
            }
            return _NONE;
        }

        // The registers of a loop's header's parameters where a value's hint is one of them, so a way back passes it
        // there, or none. Those are placed before what a round makes, so each header's set is made once (L17).
        static _registers_t _sisters(_function_state_t *state, uint32_t value)
        {
            const ir::function_t *function = state->function;
            uint32_t hint = state->hints.data[value];
            if (hint == _NONE || hint >= function->values.count || function->values.data[hint].kind != ir::value_kind_t::parameter)
            {
                return {};
            }
            uint32_t header = function->values.data[hint].owner;
            uint32_t loop = state->header_loop.data[header];
            if (loop == _NONE)
            {
                return {};
            }
            _registers_t *made = &state->header_registers.data[loop];
            const ir::block_t &block = function->blocks.data[header];
            const bool first = (made->used[0] | made->used[1] | made->used[2] | made->used[3]) == 0;
            for (uint32_t index = 0; index < block.parameter_count && first; index++)
            {
                if (state->registers.data[block.first_parameter + index] != _NONE)
                {
                    _take(made, state->registers.data[block.first_parameter + index]);
                }
            }
            return *made;
        }

        // The register one of the rest takes, or _NONE: its wanted one, else its hint's; else, but where `hinted`, the
        // lowest open. A value that a way back passes to a parameter whose register is taken takes no sister's, where
        // it can: the way back's moves then form no cycle, which would go through the temporary (D2, L15).
        static uint32_t _open_register(_function_state_t *state, const _registers_t *registers, const _held_t *held, uint32_t value, bool hinted)
        {
            uint32_t range = state->first_range.data[value];
            while (state->ranges.data[range].next != _NONE)
            {
                range = state->ranges.data[range].next;
            }
            uint32_t end = state->ranges.data[range].to;
            uint32_t hint = state->hints.data[value] == _NONE ? _NONE : state->registers.data[state->hints.data[value]];
            if (_is_open(state, registers, held, state->wanted.data[value], end))
            {
                return state->wanted.data[value];
            }
            if (hinted || _is_open(state, registers, held, hint, end))
            {
                return _is_open(state, registers, held, hint, end) ? hint : _NONE;
            }
            uint32_t apart = _lowest_open(state, registers, held, end, _sisters(state, value));
            return apart != _NONE ? apart : _lowest_open(state, registers, held, end, {});
        }

        static void _place(_function_state_t *state, _placed_t which, _held_t *held);
        static bool _place_in_two(_function_state_t *state);

        // How often what is in a loop runs against what stands around it: 1 << _ROUNDS times, for the _ROUNDS_DEEP
        // innermost loops of the function's deepest nest. What stands around those weighs as what stands in none.
        constexpr uint32_t _ROUNDS = 3;
        constexpr uint32_t _ROUNDS_DEEP = 10;

        // How many loops hold what is in `loop`, itself among them.
        static uint32_t _loops_around(const _function_state_t *state, uint32_t loop)
        {
            uint32_t depth = 0;
            for (; loop != _NONE; depth++)
            {
                loop = state->innermost_loop.data[state->function->blocks.count + loop];
            }
            return depth;
        }

        static uint64_t _weight(const _function_state_t *state, uint32_t deepest, uint32_t loop)
        {
            const uint32_t depth = _loops_around(state, loop);
            const uint32_t light = deepest > _ROUNDS_DEEP ? deepest - _ROUNDS_DEEP : 0;
            const uint32_t shift = depth > light ? (depth - light) * _ROUNDS : 0;
            PYCO_SCRIPT_ASSERT(shift <= _ROUNDS_DEEP * _ROUNDS, "a weight that leaves its word room for every move");
            return uint64_t{1} << shift;
        }

        // What an allocation's moves cost, each as often as it runs: one for an argument that does not stand in its
        // place in its call's window, one for a value that an edge passes to another register, and one more for such an
        // edge of a branch, which then needs a stub, or is no round. A constant is loaded whatever its register is.
        static uint64_t _cost_of_moves(const _function_state_t *state)
        {
            const ir::function_t *function = state->function;
            uint64_t cost = 0;
            uint32_t deepest = 0;
            for (uint32_t loop = 0; loop < function->regions.count; loop++)
            {
                const uint32_t depth = function->regions.data[loop].kind == ir::region_kind_t::loop ? _loops_around(state, loop) : 0;
                deepest = depth > deepest ? depth : deepest;
            }
            for (uint32_t instruction = 0; instruction < function->instructions.count; instruction++)
            {
                if (state->windows.data[instruction] == _NONE)
                {
                    continue;
                }
                const ir::instruction_t &row = _instruction(state, instruction);
                uint32_t values[_VALUE_REGISTERS];
                _arguments(state, row, values);
                uint64_t moves = 0;
                for (uint32_t slot = 0; slot < row.operand_count + row.access_count; slot++)
                {
                    moves += _has_register(state, values[slot]) && state->registers.data[values[slot]] != state->windows.data[instruction] + slot ? 1 : 0;
                }
                cost += moves > 0 ? moves * _weight(state, deepest, state->innermost_loop.data[row.block]) : 0;
            }
            for (uint32_t place = 0; place < state->order.count; place++)
            {
                uint32_t block = state->order.data[place];
                const ir::instruction_t &terminator = _instruction(state, _terminator(state, block));
                for (uint32_t edge = 0; edge < terminator.edge_count; edge++)
                {
                    const ir::edge_t &row = function->edges.data[terminator.first_edge + edge];
                    uint64_t moves = 0;
                    for (uint32_t argument = 0; argument < row.argument_count; argument++)
                    {
                        uint32_t value = function->arguments.data[row.first_argument + argument]._value;
                        uint32_t parameter = function->blocks.data[row.target].first_parameter + argument;
                        moves += !_value_is_constant(state, value) && state->registers.data[value] != state->registers.data[parameter] ? 1 : 0;
                    }
                    if (moves > 0)
                    {
                        bool comes_back = false;
                        cost += (moves + (terminator.edge_count > 1 ? 1 : 0)) * _weight(state, deepest, _edge_loop(state, block, row.target, &comes_back));
                    }
                }
            }
            return cost;
        }

        // Has nothing placed but the entry's values, in their window registers, as a caller's window puts them (Q2).
        static bool _place_none(_function_state_t *state)
        {
            if (!_fill(&state->registers, _value_count(state), _NONE) || !_fill(&state->windows, state->function->instructions.count, _NONE))
            {
                return false;
            }
            state->highest = _NONE;
            for (uint32_t place = 0; place < state->entry_values.count; place++)
            {
                if (state->entry_values.data[place] != _NONE)
                {
                    state->registers.data[state->entry_values.data[place]] = place;
                }
            }
            return true;
        }

        // Keeps this allocation aside and takes up the one that was, with `highest`.
        static void _exchange(_function_state_t *state, uint32_t highest)
        {
            const core::array_t<uint32_t> registers = state->registers;
            const core::array_t<uint32_t> windows = state->windows;
            state->registers = state->whole_registers;
            state->windows = state->whole_windows;
            state->whole_registers = registers;
            state->whole_windows = windows;
            state->highest = highest;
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
            if (!_place_none(state) || !_fill(&state->starting, positions + 1, _NONE) || !_fill(&state->ending, positions + 1, _NONE) ||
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
            const bool twice = state->shapes_loops && state->hoisting && state->placing != placing_t::in_one;
            if (!twice || state->placing != placing_t::in_two)
            {
                _place(state, _placed_t::all, nullptr);
            }
            if (!twice)
            {
                return true;
            }
            // The first allocation of an optimized function is made in two parts too (L13), and the one whose moves
            // cost less stands (AQ811): which value gets the lowest register is chance in either, so each has functions
            // that the other does better. The two parts where they cost the same: a cycle's temporary isn't counted,
            // which they avoid (L15).
            const bool whole = state->placing == placing_t::cheaper && !state->out_of_registers;
            const uint64_t cost = whole ? _cost_of_moves(state) : 0;
            const uint32_t highest = state->highest;
            _exchange(state, _NONE);
            state->out_of_registers = false;
            if (!_place_none(state) || !_place_in_two(state))
            {
                return false;
            }
            if (whole && (state->out_of_registers || _cost_of_moves(state) > cost))
            {
                _exchange(state, highest);
                state->out_of_registers = false;
            }
            return true;
        }

        // The values that live over a call, a call's results and the entry's, then the rest, each where it is wanted.
        static bool _place_in_two(_function_state_t *state)
        {
            const uint32_t positions = state->positions;
            if (!_place_first(state))
            {
                return false;
            }
            _place(state, _placed_t::first, nullptr);
            if (state->out_of_registers)
            {
                return true;
            }
            _want(state);
            _held_t held = {};
            for (uint32_t index = 0; index < _VALUE_REGISTERS; index++)
            {
                held.next[index] = _NONE;
            }
            for (uint32_t position = positions + 1; position > 0; position--)
            {
                for (uint32_t range = state->starting.data[position - 1]; range != _NONE; range = state->next_start.data[range])
                {
                    uint32_t value = state->ranges.data[range].value;
                    if (state->placed_first.data[value] != 0)
                    {
                        state->next_on_register.data[range] = held.next[state->registers.data[value]];
                        held.next[state->registers.data[value]] = range;
                    }
                }
            }
            _place(state, _placed_t::rest, &held);
            return true;
        }

        // One scan over the positions, for the values that `which` names: those placed first are in `held` for the
        // rest.
        static void _place(_function_state_t *state, _placed_t which, _held_t *held)
        {
            uint32_t positions = state->positions;
            _registers_t registers = {};
            for (uint32_t position = 0; position <= positions && !state->out_of_registers; position++)
            {
                for (uint32_t range = state->ending.data[position]; range != _NONE; range = state->next_end.data[range])
                {
                    uint32_t value = state->ranges.data[range].value;
                    if (state->registers.data[value] != _NONE)
                    {
                        _release(which == _placed_t::rest && state->placed_first.data[value] != 0 ? &held->now : &registers, state->registers.data[value]);
                    }
                }
                uint32_t instruction = position < positions ? state->stack.data[position] : _NONE;
                ir::form_t called = instruction != _NONE ? ir::operation_info(_instruction(state, instruction).opcode).form : ir::form_t::step;
                if (ir::is_call(called) && which != _placed_t::rest)
                {
                    // The window starts one past the highest register still in use once the arguments the call reads
                    // last are freed: only what lives across the call is below it, and a dying argument's register may
                    // lie in it, since one parallel move puts the arguments in place (Q2, R13).
                    const ir::instruction_t &row = _instruction(state, instruction);
                    uint32_t window = _past_highest(&registers);
                    // The struct arguments' and results' addresses too, and a call through a function value's value's,
                    // last, in the register its captures' address takes (006/01 R1), or a member call's interface
                    // value's, first, in the register its receiver takes (006/02 R6).
                    uint32_t arguments = row.operand_count + row.access_count;
                    uint32_t width = arguments > row.result_count ? arguments : row.result_count;
                    if (window + width > _VALUE_REGISTERS)
                    {
                        state->out_of_registers = true;
                        break;
                    }
                    window = which == _placed_t::first ? _window_of(state, row, window, width) : window;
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
                    if (which == _placed_t::first && state->placed_first.data[value] == 0)
                    {
                        continue;
                    }
                    if (which == _placed_t::rest && state->placed_first.data[value] != 0)
                    {
                        _take(&held->now, state->registers.data[value]);
                        held->next[state->registers.data[value]] = state->next_on_register.data[range];
                        continue;
                    }
                    if (range != state->first_range.data[value])
                    {
                        PYCO_SCRIPT_ASSERT(_is_free(&registers, state->registers.data[value]), "a value's register is free in its hole");
                        _take(&registers, state->registers.data[value]);
                    }
                    else if (position == state->block_start.data[0] && state->registers.data[value] != _NONE)
                    {
                        // An entry value, pinned to its parameter's register.
                        _take(&registers, state->registers.data[value]);
                        state->highest = state->highest == _NONE || state->registers.data[value] > state->highest ? state->registers.data[value] : state->highest;
                    }
                }
                for (uint32_t pass = 0; pass < 2; pass++)
                {
                    for (uint32_t range = state->starting.data[position]; range != _NONE && !state->out_of_registers; range = state->next_start.data[range])
                    {
                        uint32_t value = state->ranges.data[range].value;
                        if (range != state->first_range.data[value] || state->registers.data[value] != _NONE || (which == _placed_t::first && state->placed_first.data[value] == 0))
                        {
                            continue;
                        }
                        if (which == _placed_t::rest)
                        {
                            _hold(state, &registers, value, _open_register(state, &registers, held, value, pass == 0), pass == 1);
                        }
                        else if (pass == 1 || _hint_is_free(state, &registers, value))
                        {
                            _give(state, &registers, value);
                        }
                    }
                }
            }
        }

        // ---- the entry's zeroing (plans/005-data 06 R41) ------------------------------------------------------------

        _slot_effect_t _slot_effect(ir::opcode_t opcode)
        {
            switch (opcode)
            {
            case ir::opcode_t::add:
            case ir::opcode_t::subtract:
            case ir::opcode_t::multiply:
            case ir::opcode_t::divide:
            case ir::opcode_t::remainder:
            case ir::opcode_t::negate:
            case ir::opcode_t::absolute:
            case ir::opcode_t::shift_left:
            case ir::opcode_t::shift_right:
            case ir::opcode_t::convert_checked:
            case ir::opcode_t::add_overflows:
            case ir::opcode_t::subtract_overflows:
            case ir::opcode_t::multiply_overflows:
            case ir::opcode_t::convert_fits:
            case ir::opcode_t::float_add:
            case ir::opcode_t::float_subtract:
            case ir::opcode_t::float_multiply:
            case ir::opcode_t::float_divide:
            case ir::opcode_t::float_remainder:
            case ir::opcode_t::float_negate:
            case ir::opcode_t::float_absolute:
            case ir::opcode_t::bit_and:
            case ir::opcode_t::bit_or:
            case ir::opcode_t::bit_xor:
            case ir::opcode_t::bit_not:
            case ir::opcode_t::logic_not:
            case ir::opcode_t::equal:
            case ir::opcode_t::not_equal:
            case ir::opcode_t::less:
            case ir::opcode_t::less_equal:
            case ir::opcode_t::greater:
            case ir::opcode_t::greater_equal:
            case ir::opcode_t::minimum:
            case ir::opcode_t::maximum:
            case ir::opcode_t::clamp:
            // 21's `math` on scalars (09 R15): values in, a value out.
            case ir::opcode_t::math_floor:
            case ir::opcode_t::math_ceil:
            case ir::opcode_t::math_trunc:
            case ir::opcode_t::math_round:
            case ir::opcode_t::math_sqrt:
            case ir::opcode_t::math_fract:
            case ir::opcode_t::math_sign:
            case ir::opcode_t::math_radians:
            case ir::opcode_t::math_degrees:
            case ir::opcode_t::math_mod:
            case ir::opcode_t::math_step:
            case ir::opcode_t::math_mix:
            case ir::opcode_t::math_smoothstep:
            case ir::opcode_t::math_sin:
            case ir::opcode_t::math_cos:
            case ir::opcode_t::math_tan:
            case ir::opcode_t::math_asin:
            case ir::opcode_t::math_acos:
            case ir::opcode_t::math_atan:
            case ir::opcode_t::math_exp:
            case ir::opcode_t::math_exp2:
            case ir::opcode_t::math_log:
            case ir::opcode_t::math_log2:
            case ir::opcode_t::math_log10:
            case ir::opcode_t::math_atan2:
            case ir::opcode_t::math_pow:
            case ir::opcode_t::div_floor:
            case ir::opcode_t::mod_floor:
            case ir::opcode_t::div_euclid:
            case ir::opcode_t::mod_euclid:
            case ir::opcode_t::wrapping_add:
            case ir::opcode_t::wrapping_subtract:
            case ir::opcode_t::wrapping_multiply:
            case ir::opcode_t::wrapping_negate:
            case ir::opcode_t::saturating_add:
            case ir::opcode_t::saturating_subtract:
            case ir::opcode_t::saturating_multiply:
            case ir::opcode_t::saturating_negate:
            case ir::opcode_t::rotate_left:
            case ir::opcode_t::rotate_right:
            case ir::opcode_t::convert:
            case ir::opcode_t::saturating_convert:
            case ir::opcode_t::wrapping_convert:
            case ir::opcode_t::bit_cast:
            case ir::opcode_t::step:
            case ir::opcode_t::call_inlined:
            case ir::opcode_t::jump:
            case ir::opcode_t::branch:
            case ir::opcode_t::switch_branch:
            case ir::opcode_t::trap:
                return _slot_effect_t::none;
            case ir::opcode_t::load:
            case ir::opcode_t::equal_structures:
            case ir::opcode_t::not_equal_structures:
            case ir::opcode_t::string_less:
            case ir::opcode_t::string_less_equal:
            case ir::opcode_t::string_greater:
            case ir::opcode_t::string_greater_equal:
            case ir::opcode_t::string_contains:
            case ir::opcode_t::string_starts_with:
            case ir::opcode_t::string_ends_with:
            case ir::opcode_t::string_length:
            case ir::opcode_t::string_byte:
            case ir::opcode_t::string_decode:
            case ir::opcode_t::string_next:
            case ir::opcode_t::array_length:
            case ir::opcode_t::array_load:
            case ir::opcode_t::array_contains:
            case ir::opcode_t::fixed_load:
            case ir::opcode_t::return_values:
            case ir::opcode_t::trap_message:
            case ir::opcode_t::map_length:
            case ir::opcode_t::map_contains:
            case ir::opcode_t::map_find:
            case ir::opcode_t::map_next:
                return _slot_effect_t::reads;
            case ir::opcode_t::copy:
            case ir::opcode_t::copy_constant:
            case ir::opcode_t::make_case:
            case ir::opcode_t::make_case_of:
            case ir::opcode_t::unpack_case:
            case ir::opcode_t::string_find:
            case ir::opcode_t::string_trim:
            case ir::opcode_t::string_append:
            case ir::opcode_t::string_join:
            case ir::opcode_t::string_slice:
            case ir::opcode_t::string_text:
            case ir::opcode_t::strings_call:
            case ir::opcode_t::array_slice:
            case ir::opcode_t::array_load_record:
            case ir::opcode_t::array_split:
            case ir::opcode_t::array_last:
            case ir::opcode_t::array_index_of:
            case ir::opcode_t::array_reversed:
            // A vector's sum writes its slot, its first access; a number's writes none, and its array, its first access
            // then, is only read, which errs by a zero more.
            case ir::opcode_t::array_sum:
            case ir::opcode_t::array_least:
            case ir::opcode_t::array_greatest:
            case ir::opcode_t::array_fill: // the array written, a record filled with only read
            case ir::opcode_t::fixed_load_record:
            case ir::opcode_t::fixed_slice:
            // A record stored, pushed or filled is only read: its row writes the array alone (R41's pushed string).
            case ir::opcode_t::array_store_record:
            case ir::opcode_t::array_push_record:
            case ir::opcode_t::fixed_store_record:
            case ir::opcode_t::fixed_fill_record:
            // A map's lookup, keys and values write their destination, its first access, and read the map; an insert
            // writes the map, its first access, and only reads its key's and value's slots.
            case ir::opcode_t::map_lookup:
            case ir::opcode_t::map_keys:
            case ir::opcode_t::map_values:
            case ir::opcode_t::map_insert:
            // A key or a value read out of an entry writes its slot when it is a record, its first access (AQ291: as
            // `reads`, the slot kept a zero bit after it, and a later `zero` of an IR slot sharing it was dropped).
            case ir::opcode_t::map_key_at:
            case ir::opcode_t::map_value_at:
            // A vector's operation writes its destination whole, its first access, and reads its sources (005/08 R11).
            case ir::opcode_t::vector_add:
            case ir::opcode_t::vector_subtract:
            case ir::opcode_t::vector_multiply:
            case ir::opcode_t::vector_divide:
            case ir::opcode_t::vector_scale:
            case ir::opcode_t::vector_divide_scalar:
            case ir::opcode_t::vector_scalar_divide:
            case ir::opcode_t::vector_negate:
            case ir::opcode_t::vector_absolute:
            case ir::opcode_t::vector_minimum:
            case ir::opcode_t::vector_maximum:
            case ir::opcode_t::vector_clamp:
            case ir::opcode_t::ivector_add:
            case ir::opcode_t::ivector_subtract:
            case ir::opcode_t::ivector_multiply:
            case ir::opcode_t::ivector_divide:
            case ir::opcode_t::ivector_remainder:
            case ir::opcode_t::ivector_scale:
            case ir::opcode_t::ivector_divide_scalar:
            case ir::opcode_t::ivector_scalar_divide:
            case ir::opcode_t::ivector_remainder_scalar:
            case ir::opcode_t::ivector_scalar_remainder:
            case ir::opcode_t::ivector_negate:
            case ir::opcode_t::ivector_absolute:
            case ir::opcode_t::ivector_minimum:
            case ir::opcode_t::ivector_maximum:
            case ir::opcode_t::ivector_clamp:
            case ir::opcode_t::vector_to_ivector:
            case ir::opcode_t::ivector_to_vector:
            case ir::opcode_t::swizzle_read:
            // 15's products and the resize (08-2): the destination written whole, the sources read whole first.
            case ir::opcode_t::quaternion_multiply:
            case ir::opcode_t::quaternion_rotate:
            case ir::opcode_t::matrix_vector:
            case ir::opcode_t::matrix_multiply:
            case ir::opcode_t::matrix_resize:
            // 21's `math` on vectors (09 R15): the destination written whole, the sources read whole first.
            case ir::opcode_t::vector_math:
            case ir::opcode_t::vector_normalize:
            case ir::opcode_t::vector_cross:
            case ir::opcode_t::matrix_math: // 09-4 (R26)
            // A function value's make: its value written whole, its captures read (006/01 R14). An interface value's:
            // its value written whole, its held struct read (006/02 R2).
            case ir::opcode_t::function_make:
            case ir::opcode_t::interface_make:
            case ir::opcode_t::interface_make_value:
                return _slot_effect_t::writes_first;
            case ir::opcode_t::call:
            case ir::opcode_t::call_indirect:
            // A member call may write what it passes, and a `mutable` one its interface value's block word (R6).
            case ir::opcode_t::member_call:
            case ir::opcode_t::member_call_mutable:
            // A host's function writes what its signature lends for writing, whatever its effect says of the host (007
            // 02 B6).
            case ir::opcode_t::host_call:
            case ir::opcode_t::store:
            case ir::opcode_t::array_store:
            case ir::opcode_t::array_push:
            case ir::opcode_t::array_pop:
            case ir::opcode_t::array_pop_record:
            case ir::opcode_t::array_insert:
            case ir::opcode_t::array_remove:
            case ir::opcode_t::array_clear:
            case ir::opcode_t::array_reserve:
            case ir::opcode_t::array_sort:
            case ir::opcode_t::array_sort_by:
            case ir::opcode_t::array_swap:
            case ir::opcode_t::fixed_store:
            case ir::opcode_t::fixed_fill:
            case ir::opcode_t::map_remove:
            case ir::opcode_t::map_clear:
            // A reference loop's map made its own, and its scalar value stored at a position (005/07 R7).
            case ir::opcode_t::map_own:
            case ir::opcode_t::map_value_store:
            // A swizzle's target written at its lanes alone, as a field's store (005/08 R5).
            case ir::opcode_t::swizzle_write:
                return _slot_effect_t::writes_all;
            case ir::opcode_t::zero:
                return _slot_effect_t::zeroes;
            case ir::opcode_t::element_reference:
            case ir::opcode_t::case_reference:
            case ir::opcode_t::span_make:
            case ir::opcode_t::span_slice:
                return _slot_effect_t::binds; // a span made in its temporary from its source, made its own when writable
            case ir::opcode_t::span_length:
            case ir::opcode_t::span_load:
            case ir::opcode_t::span_store:
            case ir::opcode_t::vector_equal: // its two vectors read, a bool its result
            case ir::opcode_t::vector_dot:   // its vectors read, a `float` its result (09 R15)
            case ir::opcode_t::vector_length:
            case ir::opcode_t::vector_distance:
            case ir::opcode_t::matrix_determinant: // its matrix read, a `float` its result (09-4)
                return _slot_effect_t::reads; // the span's slot read; a store writes the storage another slot owns
            case ir::opcode_t::move:
                return _slot_effect_t::moves;
            }
            return _slot_effect_t::unlisted;
        }

        // Whether access `access` of an instruction whose operation does `effect` may leave its frame slot holding
        // anything but zero bytes (true), leaves it zero (false, with `*clears` set), or reads it (false).
        static bool _sets_slot(_slot_effect_t effect, uint32_t access, const ir::access_t &taken, bool *clears)
        {
            *clears = false;
            switch (effect)
            {
            case _slot_effect_t::none:
            case _slot_effect_t::reads:
                return false;
            case _slot_effect_t::writes_first:
                return access == 0;
            case _slot_effect_t::zeroes:
                *clears = access == 0 && taken.index_count == 0;
                return access == 0 && taken.index_count > 0;
            case _slot_effect_t::moves:
                // A whole slot moved from is left zero (05's R3); a field moved from, or the destination, is written.
                *clears = access == 1 && taken.index_count == 0;
                return access == 0 || taken.index_count > 0;
            case _slot_effect_t::binds:
                return access == 1; // its array, which a binding for writing makes its own
            case _slot_effect_t::writes_all:
            case _slot_effect_t::unlisted:
                return true;
            }
            return true;
        }

        // Whether a row can tell that a value nothing reads is still held (07-8): it runs other code, a function's or a
        // host's, takes memory that it keeps, or writes storage that has to be its own first. Every other row leaves
        // such a value as it finds it, so one that is written over, or let go of by the frame, before such a row costs
        // no row. A comparison's walk of nested values takes memory too, which is its own and goes as it ends, so it
        // is no row that can tell, and neither is one that only looks for a value.
        static bool _tells_held(const ir::instruction_t &row)
        {
            switch (_slot_effect(row.opcode))
            {
            case _slot_effect_t::none:
            case _slot_effect_t::reads:
            case _slot_effect_t::zeroes:
            case _slot_effect_t::moves:
                return false;
            case _slot_effect_t::binds:
                return row.opcode != ir::opcode_t::case_reference && row.immediate != 0;
            case _slot_effect_t::writes_all:
                return row.opcode != ir::opcode_t::store && row.opcode != ir::opcode_t::fixed_store && row.opcode != ir::opcode_t::fixed_fill && row.opcode != ir::opcode_t::swizzle_write;
            case _slot_effect_t::writes_first:
            {
                ir::form_t form = ir::operation_info(row.opcode).form;
                return !(form == ir::form_t::copy || form == ir::form_t::copy_constant || form == ir::form_t::make_case || form == ir::form_t::make_case_of || form == ir::form_t::unpack_case || form == ir::form_t::vector_call ||
                         row.opcode == ir::opcode_t::array_load_record || row.opcode == ir::opcode_t::fixed_load_record || row.opcode == ir::opcode_t::fixed_store_record ||
                         row.opcode == ir::opcode_t::fixed_fill_record || row.opcode == ir::opcode_t::string_find || row.opcode == ir::opcode_t::map_lookup || row.opcode == ir::opcode_t::map_key_at ||
                         row.opcode == ir::opcode_t::map_value_at || row.opcode == ir::opcode_t::array_last || row.opcode == ir::opcode_t::array_index_of || row.opcode == ir::opcode_t::array_sum || row.opcode == ir::opcode_t::array_least ||
                         row.opcode == ir::opcode_t::array_greatest || row.opcode == ir::opcode_t::function_make);
            }
            case _slot_effect_t::unlisted:
                return true;
            }
            return true;
        }

        // The place in the counted run of the frame slot an access reads or writes, through what its slot is bound in,
        // or _NONE.
        static uint32_t _counted_frame(const _function_state_t *state, uint32_t slot)
        {
            while (state->slot_root.data[slot] != _NONE)
            {
                slot = state->slot_root.data[slot];
            }
            if (!_is_memory_slot(state->function, slot) || state->slot_bytecode.data[slot] == _NONE)
            {
                return _NONE;
            }
            uint32_t frame = state->slot_bytecode.data[slot] - state->counted_first;
            return state->slot_bytecode.data[slot] < state->counted_first || frame >= state->counted_count ? _NONE : frame;
        }

        // Which counted frame slots are live, and which are quiet, at each block's start, and what each access ends: a
        // backward data-flow to its fixed point, a slot live where a read of it may come before a whole write. False
        // when an allocator refused.
        [[nodiscard]] static bool _counted_lives(_function_state_t *state)
        {
            const ir::function_t *function = state->function;
            uint32_t blocks = function->blocks.count;
            uint32_t words = (state->counted_count + 63) / 64;
            if (!_fill(&state->counted_live, (blocks + 1) * words, uint64_t{0}) || !_fill(&state->counted_quiet, (blocks + 1) * words, ~uint64_t{0}))
            {
                return false;
            }
            uint64_t *live = state->counted_live.data + blocks * words;
            uint64_t *quiet = state->counted_quiet.data + blocks * words;
            // A row that can tell clears `quiet` whole: the first in a block each word, every later one the words with
            // a bit set since, so many such rows beside many slots cost their writes alone.
            bool refused = false;
            for (bool changed = true; changed;)
            {
                changed = false;
                for (uint32_t place = state->order.count; place > 0; place--)
                {
                    uint32_t block = state->order.data[place - 1];
                    const ir::block_t &row = function->blocks.data[block];
                    const ir::instruction_t &terminator = _instruction(state, row.first_instruction + row.instruction_count - 1);
                    for (uint32_t word = 0; word < words; word++)
                    {
                        live[word] = 0;
                        quiet[word] = ~uint64_t{0};
                        for (uint32_t edge = 0; edge < terminator.edge_count; edge++)
                        {
                            uint32_t target = function->edges.data[terminator.first_edge + edge].target;
                            live[word] |= state->counted_live.data[target * words + word];
                            quiet[word] &= state->counted_quiet.data[target * words + word];
                        }
                    }
                    bool cleared = false;
                    for (uint32_t index = row.instruction_count; index > 0; index--)
                    {
                        uint32_t instruction = row.first_instruction + index - 1;
                        const ir::instruction_t &held = _instruction(state, instruction);
                        if (state->dropped.data[instruction] != 0)
                        {
                            continue; // a constant's copy whose reads take its place (R41)
                        }
                        for (uint32_t access = held.first_access; access < held.first_access + held.access_count; access++)
                        {
                            uint32_t frame = _counted_frame(state, function->accesses.data[access].slot);
                            bool ends = frame != _NONE && (live[frame / 64] >> (frame % 64) & 1) == 0;
                            state->access_ends.data[access] = !ends ? 0 : (quiet[frame / 64] >> (frame % 64) & 1) == 0 ? _ENDS_VALUE | _ENDS_HELD : _ENDS_VALUE;
                        }
                        bool tells = _tells_held(held);
                        bool calls = ir::is_call(ir::operation_info(held.opcode).form);
                        for (uint32_t word = 0; tells && word < (cleared ? state->quiet_words.count : words); word++)
                        {
                            quiet[cleared ? state->quiet_words.data[word] : word] = 0;
                        }
                        if (tells)
                        {
                            core::clear(&state->quiet_words);
                            cleared = true;
                        }
                        for (uint32_t access = 0; access < held.access_count; access++)
                        {
                            const ir::access_t &taken = function->accesses.data[held.first_access + access];
                            uint32_t frame = _counted_frame(state, taken.slot);
                            if (frame != _NONE && state->slot_root.data[taken.slot] == _NONE && ir::writes_slot_whole(state->ir, function, held, access))
                            {
                                live[frame / 64] &= ~(1ull << (frame % 64));
                                quiet[frame / 64] |= calls ? 0 : 1ull << (frame % 64);
                                refused = refused || (cleared && !calls && !core::push(&state->quiet_words, frame / 64));
                            }
                        }
                        for (uint32_t access = 0; access < held.access_count; access++)
                        {
                            const ir::access_t &taken = function->accesses.data[held.first_access + access];
                            uint32_t frame = _counted_frame(state, taken.slot);
                            if (frame != _NONE && (state->slot_root.data[taken.slot] != _NONE || !ir::writes_slot_whole(state->ir, function, held, access)))
                            {
                                live[frame / 64] |= 1ull << (frame % 64);
                            }
                        }
                    }
                    for (uint32_t word = 0; word < words; word++)
                    {
                        changed = changed || state->counted_live.data[block * words + word] != live[word] || state->counted_quiet.data[block * words + word] != quiet[word];
                        state->counted_live.data[block * words + word] = live[word];
                        state->counted_quiet.data[block * words + word] = quiet[word];
                    }
                    if (refused)
                    {
                        return false;
                    }
                }
            }
            return true;
        }

        // The counted frame slots each block may let go of as it begins: where a selection's or a loop's ways meet, its
        // merge or a loop's continue target, those that something in that region reads or writes. A way that reads a
        // slot no more, beside another that does, lets go of it as it begins, and holds what is past _WAY_RELEASES of
        // them to there. So the rows are linear in the accesses and the ways, however many of each a region has. False
        // when an allocator refused.
        [[nodiscard]] static bool _counted_meetings(_function_state_t *state)
        {
            const ir::function_t *function = state->function;
            uint32_t words = (state->counted_count + 63) / 64;
            uint32_t blocks = function->blocks.count;
            if (!_fill(&state->counted_meets, (blocks + function->regions.count) * words, uint64_t{0}) || !_fill(&state->begins_way, blocks, uint8_t{0}))
            {
                return false;
            }
            // A block one edge leads to, from a branch or a switch: 1; one that more lead to, 2, which begins no way.
            for (uint32_t place = 0; place < state->order.count; place++)
            {
                const ir::block_t &row = function->blocks.data[state->order.data[place]];
                const ir::instruction_t &terminator = _instruction(state, row.first_instruction + row.instruction_count - 1);
                for (uint32_t edge = terminator.first_edge; edge < terminator.first_edge + terminator.edge_count; edge++)
                {
                    uint8_t *way = &state->begins_way.data[function->edges.data[edge].target];
                    *way = *way == 0 && terminator.edge_count > 1 ? 1 : 2;
                }
            }
            uint64_t *held = state->counted_meets.data + blocks * words; // each region's, its regions' among them
            for (uint32_t instruction = 0; instruction < function->instructions.count; instruction++)
            {
                const ir::instruction_t &row = _instruction(state, instruction);
                for (uint32_t access = row.first_access; access < row.first_access + row.access_count; access++)
                {
                    uint32_t frame = _counted_frame(state, function->accesses.data[access].slot);
                    uint64_t bit = 1ull << (frame % 64);
                    for (uint32_t region = function->blocks.data[row.block].region; frame != _NONE && (held[region * words + frame / 64] & bit) == 0; region = function->regions.data[region].parent)
                    {
                        held[region * words + frame / 64] |= bit; // the function's region is its own parent
                    }
                }
            }
            for (uint32_t region = 1; region < function->regions.count; region++)
            {
                const ir::region_t &row = function->regions.data[region];
                const uint32_t meetings[2] = {row.merge, row.kind == ir::region_kind_t::loop ? row.continue_target : ir::NO_BLOCK};
                for (uint32_t block : meetings)
                {
                    for (uint32_t word = 0; word < words && block != ir::NO_BLOCK; word++)
                    {
                        state->counted_meets.data[block * words + word] |= held[region * words + word];
                    }
                }
            }
            return true;
        }

        [[nodiscard]] static bool _let_go(_function_state_t *state, uint32_t instruction, uint32_t frame, bool leads)
        {
            return core::push(&state->releases, _release_t{.instruction = instruction, .frame = frame, .leads = leads});
        }

        // Where each counted slot is let go of (07-8), and, at the optimized level, each whole counted slot's `zero`
        // that every path from the entry reaches with the frame slot still zero (R41): the entry zeroes the counted
        // run whole (`_zero_counted`, the callee record's run), so the row would write what is there. A forward
        // data-flow over the frame slots of the run, since IR slots whose lives do not overlap share one
        // (`_frame_slots`): a bit a frame slot that may hold anything but zero bytes, set by a write of it or of a
        // field (`_slot_effect`, a closed table), cleared by a whole `zero`, a whole `move`'s source and a release;
        // joins are unions, a loop's back edge carries its body's bits, and the passes run until nothing changes, each
        // bit set at most once a block. A slot whose value has ended and which may be held is let go of where it ends,
        // as a way that doesn't read it begins, or where the ways of a region meet (`_counted_meetings`), but for one
        // that is quiet there. The first eight of a way are of what may be held there, which only grows from pass to
        // pass, so what goes past them does too.
        static bool _counted_slots(_function_state_t *state)
        {
            const ir::function_t *function = state->function;
            uint32_t blocks = function->blocks.count;
            uint32_t counted = state->counted_count;
            core::clear(&state->releases);
            if (!_fill(&state->access_ends, function->accesses.count, uint8_t{0}) || !_fill(&state->slot_root, function->slots.count, _NONE))
            {
                return false;
            }
            if (counted == 0)
            {
                return true;
            }
            for (uint32_t instruction = 0; instruction < function->instructions.count; instruction++)
            {
                const ir::instruction_t &row = _instruction(state, instruction);
                if ((_slot_effect(row.opcode) == _slot_effect_t::binds || row.opcode == ir::opcode_t::function_make) && row.access_count > 1)
                {
                    uint32_t *root = &state->slot_root.data[function->accesses.data[row.first_access].slot];
                    const uint32_t bound_in = function->accesses.data[row.first_access + 1].slot;
                    PYCO_SCRIPT_ASSERT(*root == _NONE || *root == bound_in, "a slot bound in one place, whose life its reads are (AQ208)");
                    *root = bound_in;
                }
            }
            if (!_counted_lives(state) || !_counted_meetings(state))
            {
                return false;
            }
            uint32_t words = (counted + 63) / 64;
            // Each block's bits at its start, then one block's as the walk goes.
            if (!_fill(&state->unzeroed, (blocks + 1) * words, uint64_t{0}))
            {
                return false;
            }
            uint64_t *walk = state->unzeroed.data + blocks * words;
            // Each round marks every whole `zero` and every release afresh, so the last, which changes no block's bits,
            // marks them from the fixed point.
            bool changed = true;
            while (changed)
            {
                changed = false;
                core::clear(&state->releases);
                for (uint32_t place = 0; place < state->order.count; place++)
                {
                    uint32_t block = state->order.data[place];
                    const ir::block_t &row = function->blocks.data[block];
                    uint32_t given = state->begins_way.data[block] == 1 ? _WAY_RELEASES : 0;
                    for (uint32_t word = 0; word < words; word++)
                    {
                        walk[word] = state->unzeroed.data[block * words + word];
                        const uint64_t ended = walk[word] & ~state->counted_live.data[block * words + word] & ~state->counted_quiet.data[block * words + word];
                        for (uint32_t bit = 0; bit < 64 && ended >> bit != 0; bit++)
                        {
                            const bool meets = (state->counted_meets.data[block * words + word] >> bit & 1) != 0;
                            if ((ended >> bit & 1) == 0 || (!meets && given == 0))
                            {
                                continue;
                            }
                            given -= meets ? 0 : 1;
                            walk[word] &= ~(1ull << bit);
                            if (!_let_go(state, row.first_instruction, word * 64 + bit, true))
                            {
                                return false;
                            }
                        }
                    }
                    for (uint32_t index = 0; index < row.instruction_count; index++)
                    {
                        uint32_t instruction = row.first_instruction + index;
                        const ir::instruction_t &held = _instruction(state, instruction);
                        _slot_effect_t effect = _slot_effect(held.opcode);
                        bool moved = held.opcode == ir::opcode_t::copy && _moves_source(state, held);
                        for (uint32_t access = 0; access < held.access_count; access++)
                        {
                            const ir::access_t &taken = function->accesses.data[held.first_access + access];
                            uint32_t frame = state->slot_root.data[taken.slot] == _NONE ? _counted_frame(state, taken.slot) : _NONE;
                            if (frame == _NONE)
                            {
                                continue;
                            }
                            bool clears = false;
                            bool sets = _sets_slot(moved ? _slot_effect_t::moves : effect, access, taken, &clears);
                            PYCO_SCRIPT_ASSERT(sets || clears || !ir::writes_slot_whole(state->ir, function, held, access), "a whole write of a slot a write or a zeroing in the table of slot effects (AQ291)");
                            uint64_t bit = 1ull << (frame % 64);
                            if (clears && effect == _slot_effect_t::zeroes && state->drops_entry_zeros)
                            {
                                state->dropped.data[instruction] = (walk[frame / 64] & bit) == 0 ? 1 : 0;
                            }
                            walk[frame / 64] = sets ? walk[frame / 64] | bit : (clears ? walk[frame / 64] & ~bit : walk[frame / 64]);
                        }
                        for (uint32_t access = held.first_access; access < held.first_access + held.access_count && index + 1 < row.instruction_count; access++)
                        {
                            uint32_t frame = (state->access_ends.data[access] & _ENDS_HELD) != 0 ? _counted_frame(state, function->accesses.data[access].slot) : _NONE;
                            if (frame != _NONE && (walk[frame / 64] >> (frame % 64) & 1) != 0)
                            {
                                walk[frame / 64] &= ~(1ull << (frame % 64));
                                if (!_let_go(state, instruction, frame, false))
                                {
                                    return false;
                                }
                            }
                        }
                    }
                    // The block's bits into each successor's start.
                    const ir::instruction_t &terminator = _instruction(state, row.first_instruction + row.instruction_count - 1);
                    for (uint32_t edge = 0; edge < terminator.edge_count; edge++)
                    {
                        uint32_t target = function->edges.data[terminator.first_edge + edge].target;
                        for (uint32_t word = 0; word < words; word++)
                        {
                            uint64_t joined = state->unzeroed.data[target * words + word] | walk[word];
                            changed = changed || joined != state->unzeroed.data[target * words + word];
                            state->unzeroed.data[target * words + word] = joined;
                        }
                    }
                }
            }
            return true;
        }

        // Whether a copy's source is let go of by it, so the row moves it (005/05 R2, R19): a whole local or temporary
        // that holds a count and whose value ends here. A constant read in place is the program's, never moved from
        // (R41).
        bool _moves_source(const _function_state_t *state, const ir::instruction_t &row)
        {
            const ir::access_t &to = state->function->accesses.data[row.first_access];
            const ir::access_t &from = state->function->accesses.data[row.first_access + 1];
            return from.index_count == 0 && from.slot != to.slot && _is_memory_slot(state->function, from.slot) && state->slot_constant.data[from.slot] == _NONE &&
                   (state->access_ends.data[row.first_access + 1] & _ENDS_VALUE) != 0;
        }

        bool _allocate(_function_state_t *state)
        {
            state->out_of_registers = false;
            state->live_past_registers = false;
            state->temporary_used = false;
            // Nothing dropped until _counted_slots says so, whichever way the allocation ends.
            if (!_fill(&state->dropped, state->function->instructions.count, uint8_t{0}))
            {
                return false;
            }
            if (!_lay_out(state) || !_count_uses(state) || !_number(state) || !_loops(state) || !_rounds(state) || !_constants_in_place(state) || !_find_cases(state) || !_frame_slots(state))
            {
                return false;
            }
            if (state->slots_past || state->memory_past)
            {
                return true; // E9917 or E9916, which no register allocation changes
            }
            if (state->registers_bounded)
            {
                return true; // a plain form that can't need past r254, measured for its other limits (AQ136)
            }
            if (!_counted_slots(state) || !_find_sets(state) || !_plan(state) || !_live_ranges(state))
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
