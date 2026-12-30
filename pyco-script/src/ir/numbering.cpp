// ir/numbering.cpp - 008/02's first pass (plans/008-speed 02 N, S1 to S3): what is known already isn't worked out
// again. A value, an element's place, a stored field's next load and an array's length each keep the first row that
// made them, and the later ones go.
//
// - **Values by dominance.** A row that works on values alone gives what the same row on the same values gave, wherever
//   the first one stands before it on every way (S1). One that may trap is no exception: the first has not trapped.
// - **Memory along one way in.** What a place holds, and where an element stands, is carried from a block to the next
//   one only where that is the next one's only way in, and forgotten at a join and at a loop's header (S1). A block's
//   facts are at most `_FACTS`, so a row looks through no more, and the pass costs the function's rows.
// - **What a row writes ends what it may meet** (M1), by `touch_of` and the places' paths: a slot's fields are told
//   apart exactly, two elements of one array by their numbers alone. What the caller lent is forgotten at every call,
//   which may start an entry that is lent it too (S2, M2). A span made for writing ends what is known of its source,
//   and lives for the one call it is made for, so nothing is learnt of the source while it stands.
// - **An array of the function's own** (S3) has one holder always: a local's or a temporary's that no copy reads or
//   writes, no call takes and nothing captures or spans. A writing binding of it moves nothing and asks for no memory,
//   so a reading one before it may stand for it, bound for writing from the start.
// - **Not out of a loop.** What a loop's rows made isn't kept for a row past the loop: the loop would hold a register
//   for it, and give the row back as a move in every round.
// - **Not past the registers** (M7, S7). A value kept for a later row lives until then. Where more than `_LIVE` would
//   live at once, each row that a value was kept over that place for works it out again.
//
// Nothing recurses: the blocks that have one way in are walked as a tree with an explicit stack.

#include "rewrite.h"

namespace pyco_script
{
    namespace ir
    {
        // How much is known of memory in a block at once.
        constexpr uint32_t _FACTS = 64;
        constexpr uint32_t _FACT_OPERANDS = 2;

        // How many values may live at one place, of the 254 that a frame's registers hold: the constants a loop has
        // loaded before it, an address and a call's window take registers too.
        constexpr uint32_t _LIVE = 192;

        // What a row that reads memory gave, or where the element it bound stands.
        struct _fact_t
        {
            opcode_t opcode; // a `load` too, for what a `store` put there
            uint32_t immediate;
            uint32_t access; // its first place: what it reads, or the container it binds an element of
            uint32_t access_count;
            uint32_t operands[_FACT_OPERANDS];
            uint32_t operand_count;
            uint32_t result; // its first result, the value stored, or the element's slot
            bool writable;   // an element bound for writing
            bool crossed;    // an element bound for reading in an array of the function's own, bound for writing since
        };

        // What is known at the end of a block, and which of the blocks after it was walked last.
        struct _known_t
        {
            uint32_t block;
            uint32_t next;
            bool walked;
            uint32_t count;
            _fact_t facts[_FACTS];
        };

        // A row on values alone: its operation, what it takes by their numbers, and its type.
        struct _made_key_t
        {
            uint32_t opcode;
            uint32_t type;
            uint32_t immediate;
            uint32_t operands[3];
        };

        static uint64_t hash(const _made_key_t &key, uint64_t seed)
        {
            uint64_t mixed = core::mix64(seed ^ (static_cast<uint64_t>(key.opcode) << 32 | key.type));
            mixed = core::mix64(mixed ^ (static_cast<uint64_t>(key.immediate) << 32 | key.operands[0]));
            return core::mix64(mixed ^ (static_cast<uint64_t>(key.operands[1]) << 32 | key.operands[2]));
        }

        static bool equal(const _made_key_t &first, const _made_key_t &second)
        {
            return first.opcode == second.opcode && first.type == second.type && first.immediate == second.immediate && first.operands[0] == second.operands[0] && first.operands[1] == second.operands[1] && first.operands[2] == second.operands[2];
        }

        struct _numbering_t
        {
            const program_t *program;
            const function_t *function;
            _rewrite_t *rewrite;
            _graph_t graph;
            _dominance_t dominance;
            core::array_t<uint32_t> loop;         // each region's innermost loop, itself where it is one, or 0
            core::array_t<uint32_t> entered;      // each region's numbers as the regions' tree is entered and left
            core::array_t<uint32_t> left;
            core::array_t<uint32_t> binding;      // each element slot's `element_reference`, or UINT32_MAX
            core::array_t<uint32_t> root;         // each slot's: the slot that holds what it is bound in, itself for none
            core::array_t<uint8_t> own;           // each slot: an array of the function's own
            core::array_t<uint8_t> bound_writing; // each slot: an array of the function's own whose bindings all write now
            core::hash_map_t<_made_key_t, uint32_t> made; // the last row that made each value
            core::array_t<_known_t> known;
            bool refused;
        };

        static void _destroy(_numbering_t *pass)
        {
            _destroy(&pass->graph);
            _destroy(&pass->dominance);
            core::destroy(&pass->loop);
            core::destroy(&pass->entered);
            core::destroy(&pass->left);
            core::destroy(&pass->binding);
            core::destroy(&pass->root);
            core::destroy(&pass->own);
            core::destroy(&pass->bound_writing);
            core::destroy(&pass->made);
            core::destroy(&pass->known);
        }

        // A value as the rows before have it.
        static uint32_t _numbered(const _numbering_t *pass, uint32_t value)
        {
            return pass->rewrite->becomes.data[value].value;
        }

        // The slot an access names, the element slot that stands for it where one does.
        static uint32_t _slot_of(const _numbering_t *pass, uint32_t access)
        {
            return pass->rewrite->stands.data[pass->function->accesses.data[access].slot];
        }

        static core::view_t<const uint32_t> _path_of(const _numbering_t *pass, uint32_t access)
        {
            const access_t &row = pass->function->accesses.data[access];
            return {.data = pass->function->path.data + row.first_index, .count = row.index_count};
        }

        static bool _is_place(const _numbering_t *pass, uint32_t first, uint32_t second)
        {
            const core::view_t<const uint32_t> one = _path_of(pass, first);
            const core::view_t<const uint32_t> other = _path_of(pass, second);
            bool same = _slot_of(pass, first) == _slot_of(pass, second) && one.count == other.count;
            for (uint32_t step = 0; step < one.count && same; step++)
            {
                same = one.data[step] == other.data[step];
            }
            return same;
        }

        static bool _paths_meet(const _numbering_t *pass, uint32_t first, uint32_t second)
        {
            return paths_meet(0, _path_of(pass, first), 0, _path_of(pass, second));
        }

        // The access that binds an element slot: its container's place.
        static uint32_t _container(const _numbering_t *pass, uint32_t slot)
        {
            return pass->function->instructions.data[pass->binding.data[slot]].first_access + 1;
        }

        // How what a row does to one place bears on another.
        enum class _bears_t : uint32_t
        {
            nothing = 0,
            within, // it is in an element that the other place, a container's or one that holds it, leads to
            meets,
        };

        // Whether what is done to the place of `access` bears on the place of `kept`. Places in different slots meet
        // through elements alone: the one is in an element that is bound in the other, or both are in elements that
        // may be one, whatever their numbers.
        static _bears_t _bears(const _numbering_t *pass, uint32_t access, uint32_t kept)
        {
            const uint32_t slot = _slot_of(pass, access);
            const uint32_t other = _slot_of(pass, kept);
            if (pass->root.data[slot] != pass->root.data[other])
            {
                return _bears_t::nothing;
            }
            if (slot == other)
            {
                return _paths_meet(pass, access, kept) ? _bears_t::meets : _bears_t::nothing;
            }
            // `kept` in an element, however deep, that is bound in the slot of `access`.
            for (uint32_t at = other; pass->binding.data[at] != UINT32_MAX;)
            {
                const uint32_t container = _container(pass, at);
                at = _slot_of(pass, container);
                if (at == slot)
                {
                    return _paths_meet(pass, access, container) ? _bears_t::meets : _bears_t::nothing;
                }
            }
            for (uint32_t at = slot; pass->binding.data[at] != UINT32_MAX;)
            {
                const uint32_t container = _container(pass, at);
                at = _slot_of(pass, container);
                if (at == other)
                {
                    return _paths_meet(pass, container, kept) ? _bears_t::within : _bears_t::nothing;
                }
            }
            // Two elements of one place, which may be one element: by the paths in them. Any others by nothing.
            const uint32_t first = pass->binding.data[slot] != UINT32_MAX ? _container(pass, slot) : UINT32_MAX;
            const uint32_t second = pass->binding.data[other] != UINT32_MAX ? _container(pass, other) : UINT32_MAX;
            return first == UINT32_MAX || second == UINT32_MAX || !_is_place(pass, first, second) || _paths_meet(pass, access, kept) ? _bears_t::meets : _bears_t::nothing;
        }

        // Whether a row's fact stands however an element of its container changes: an array's or a map's length, and
        // where an element stands.
        static bool _is_of_the_container(const _fact_t &fact)
        {
            const form_t form = operation_info(fact.opcode).form;
            return form == form_t::array_measure || form == form_t::map_measure || form == form_t::element_reference;
        }

        static void _forget(_known_t *known, uint32_t index)
        {
            known->count--;
            for (uint32_t at = index; at < known->count; at++)
            {
                known->facts[at] = known->facts[at + 1];
            }
        }

        // The oldest goes where no more fit.
        static void _keep(_known_t *known, const _fact_t &fact)
        {
            if (known->count == _FACTS)
            {
                _forget(known, 0);
            }
            known->facts[known->count++] = fact;
        }

        // What is written at the place of `access` ends what is known of it.
        static void _written(const _numbering_t *pass, _known_t *known, uint32_t access)
        {
            for (uint32_t index = known->count; index > 0; index--)
            {
                const _fact_t &fact = known->facts[index - 1];
                bool ends = false;
                for (uint32_t place = fact.access; place < fact.access + fact.access_count && !ends; place++)
                {
                    const _bears_t bears = _bears(pass, access, place);
                    ends = bears == _bears_t::meets || (bears == _bears_t::within && !_is_of_the_container(fact));
                }
                if (ends)
                {
                    _forget(known, index - 1);
                }
            }
        }

        // A copy of the place of `access` gives each storage in it another holder: an element of one, bound for
        // writing, isn't written through after it (R43's writable pin). What is copied out of an element gives its
        // container's storage none.
        static void _copied(const _numbering_t *pass, _known_t *known, uint32_t access)
        {
            for (uint32_t index = known->count; index > 0; index--)
            {
                const _fact_t &fact = known->facts[index - 1];
                if (fact.writable && _bears(pass, access, fact.access) == _bears_t::meets)
                {
                    _forget(known, index - 1);
                }
            }
        }

        // An element bound for writing in the container at `access`, whose storage may move for it: no other element
        // bound for reading in what may be that container stands where it did, but in an array of the function's own,
        // whose storage stays (S3).
        static void _bound_for_writing(const _numbering_t *pass, _known_t *known, uint32_t access, bool own)
        {
            for (uint32_t index = known->count; index > 0; index--)
            {
                _fact_t *fact = &known->facts[index - 1];
                if (operation_info(fact->opcode).form != form_t::element_reference || fact->writable || _bears(pass, access, fact->access) != _bears_t::meets)
                {
                    continue;
                }
                if (own)
                {
                    fact->crossed = true;
                }
                else
                {
                    _forget(known, index - 1);
                }
            }
        }

        // A call may start an entry that is lent what this function was (S2): nothing is known of it after.
        static void _forget_lent(const _numbering_t *pass, _known_t *known)
        {
            for (uint32_t index = known->count; index > 0; index--)
            {
                const _fact_t &fact = known->facts[index - 1];
                bool lent = false;
                for (uint32_t place = fact.access; place < fact.access + fact.access_count; place++)
                {
                    const slot_kind_t kind = pass->function->slots.data[pass->root.data[_slot_of(pass, place)]].kind;
                    lent = lent || (kind != slot_kind_t::local && kind != slot_kind_t::temporary);
                }
                if (lent)
                {
                    _forget(known, index - 1);
                }
            }
        }

        // ---- rows ---------------------------------------------------------------------------------------------------

        // Whether a row works on values alone, so what it gives is its operands' and its trap theirs. A comparison does
        // too, and is left out: a branch makes its own in its one row, where a bool kept for two would be read by both.
        static bool _is_of_values(form_t form)
        {
            switch (form)
            {
            case form_t::unary:
            case form_t::binary:
            case form_t::ternary:
            case form_t::shift:
            case form_t::overflow:
            case form_t::fits:
            case form_t::conversion:
                return true;
            default:
                return false;
            }
        }

        // Whether two operands may stand either way round: an integer's and a bool's, but no float's, since which
        // NaN an operation gives may be its first operand's.
        static bool _is_turned(opcode_t opcode)
        {
            return opcode == opcode_t::add || opcode == opcode_t::multiply || opcode == opcode_t::wrapping_add || opcode == opcode_t::wrapping_multiply || opcode == opcode_t::bit_and || opcode == opcode_t::bit_or || opcode == opcode_t::bit_xor;
        }

        // Whether every loop around the block `made` is around the block `used` too.
        static bool _is_in_its_loops(const _numbering_t *pass, uint32_t made, uint32_t used)
        {
            const uint32_t loop = pass->loop.data[pass->function->blocks.data[made].region];
            const uint32_t region = pass->function->blocks.data[used].region;
            return pass->entered.data[loop] <= pass->entered.data[region] && pass->left.data[region] <= pass->left.data[loop];
        }

        static void _give(_numbering_t *pass, uint32_t instruction, uint32_t from)
        {
            const instruction_t &row = pass->function->instructions.data[instruction];
            for (uint32_t result = 0; result < row.result_count; result++)
            {
                pass->rewrite->becomes.data[row.first_result + result] = {.value = from + result, .constant = false, .bits = 0};
            }
            pass->rewrite->removed.data[instruction] = 1;
        }

        static void _number_value(_numbering_t *pass, uint32_t instruction)
        {
            const function_t *function = pass->function;
            const instruction_t &row = function->instructions.data[instruction];
            _made_key_t key = {.opcode = static_cast<uint32_t>(row.opcode), .type = function->values.data[row.first_result].type._value, .immediate = row.immediate, .operands = {}};
            for (uint32_t operand = 0; operand < row.operand_count; operand++)
            {
                key.operands[operand] = _numbered(pass, function->operands.data[row.first_operand + operand]._value);
            }
            if (_is_turned(row.opcode) && key.operands[1] < key.operands[0])
            {
                const uint32_t first = key.operands[0];
                key.operands[0] = key.operands[1];
                key.operands[1] = first;
            }
            uint32_t *found = core::find(&pass->made, key);
            if (found != nullptr && _dominates(&pass->dominance, function->instructions.data[*found].block, row.block) && _is_in_its_loops(pass, function->instructions.data[*found].block, row.block))
            {
                _give(pass, instruction, function->instructions.data[*found].first_result);
                return;
            }
            // One that doesn't stand before this one stands before none that this one does, in the walk's order.
            if (found != nullptr)
            {
                *found = instruction;
            }
            else
            {
                pass->refused = pass->refused || !core::insert(&pass->made, key, instruction);
            }
        }

        // Whether a row reads memory alone and gives what it read, and counts no step for it (M10).
        static bool _is_of_memory(const instruction_t &row)
        {
            switch (operation_info(row.opcode).form)
            {
            case form_t::load:
            case form_t::measure:
            case form_t::byte:
            case form_t::decode:
            case form_t::array_measure:
            case form_t::array_load:
            case form_t::fixed_load:
            case form_t::map_measure:
                return true;
            case form_t::vector_call:
                return row.result_count > 0;
            default:
                return false;
            }
        }

        static _fact_t _fact_of(const _numbering_t *pass, const instruction_t &row, uint32_t first_access, uint32_t result)
        {
            _fact_t fact = {.opcode = row.opcode, .immediate = row.immediate, .access = first_access, .access_count = row.first_access + row.access_count - first_access, .operands = {}, .operand_count = row.operand_count, .result = result, .writable = false, .crossed = false};
            PYCO_SCRIPT_ASSERT(row.operand_count <= _FACT_OPERANDS, "an index, or a store's value, or an optional's value's none");
            for (uint32_t operand = 0; operand < row.operand_count; operand++)
            {
                fact.operands[operand] = _numbered(pass, pass->function->operands.data[row.first_operand + operand]._value);
            }
            return fact;
        }

        static _fact_t *_known_as(const _numbering_t *pass, _known_t *known, const _fact_t &fact)
        {
            for (uint32_t index = known->count; index > 0; index--)
            {
                _fact_t *held = &known->facts[index - 1];
                bool same = held->opcode == fact.opcode && held->access_count == fact.access_count && held->operand_count == fact.operand_count && (held->immediate == fact.immediate || fact.opcode == opcode_t::element_reference);
                for (uint32_t operand = 0; operand < fact.operand_count && same; operand++)
                {
                    same = held->operands[operand] == fact.operands[operand];
                }
                for (uint32_t place = 0; place < fact.access_count && same; place++)
                {
                    same = _is_place(pass, held->access + place, fact.access + place);
                }
                if (same)
                {
                    return held;
                }
            }
            return nullptr;
        }

        // An element bound again is the one bound before, where that may be written if this one is. In an array of the
        // function's own it may be made so, and then every binding of the array's: one for reading may not live over
        // one for writing (R43), whose storage it could be left in, though here it moves nothing.
        static void _number_element(_numbering_t *pass, _known_t *known, uint32_t instruction)
        {
            const instruction_t &row = pass->function->instructions.data[instruction];
            const uint32_t slot = pass->function->accesses.data[row.first_access].slot;
            const uint32_t container = row.first_access + 1;
            const bool writing = row.immediate != 0;
            const bool own = pass->own.data[_slot_of(pass, container)] != 0;
            _fact_t fact = _fact_of(pass, row, container, slot);
            _fact_t *held = _known_as(pass, known, fact);
            if (held != nullptr && (held->writable || !writing || own))
            {
                if (own && (held->crossed || (writing && !held->writable)))
                {
                    pass->bound_writing.data[_slot_of(pass, container)] = 1;
                }
                held->writable = held->writable || writing;
                pass->rewrite->stands.data[slot] = held->result;
                pass->rewrite->removed.data[instruction] = 1;
                return;
            }
            if (writing)
            {
                _bound_for_writing(pass, known, container, own);
            }
            fact.writable = writing;
            _keep(known, fact);
        }

        static void _row(_numbering_t *pass, _known_t *known, uint32_t instruction)
        {
            const instruction_t &row = pass->function->instructions.data[instruction];
            const form_t form = operation_info(row.opcode).form;
            if (_is_of_values(form))
            {
                _number_value(pass, instruction);
                return;
            }
            if (form == form_t::element_reference)
            {
                _number_element(pass, known, instruction);
                return;
            }
            if (_is_of_memory(row))
            {
                const _fact_t fact = _fact_of(pass, row, row.first_access, row.first_result);
                const _fact_t *held = _known_as(pass, known, fact);
                if (held != nullptr)
                {
                    _give(pass, instruction, held->result);
                }
                else
                {
                    _keep(known, fact);
                }
                return;
            }
            for (uint32_t index = 0; index < row.access_count; index++)
            {
                switch (touch_of(pass->program, pass->function, row, index))
                {
                case touch_t::writes:
                case touch_t::refers_mutable:
                case touch_t::binds_mutable:
                    _written(pass, known, row.first_access + index);
                    break;
                case touch_t::copies:
                case touch_t::refers:
                    _copied(pass, known, row.first_access + index);
                    break;
                case touch_t::reads:
                case touch_t::binds:
                    break;
                }
            }
            if (is_call(form))
            {
                _forget_lent(pass, known);
            }
            // What a store puts is the next load's.
            if (form == form_t::store)
            {
                _fact_t fact = _fact_of(pass, row, row.first_access, _numbered(pass, pass->function->operands.data[row.first_operand]._value));
                fact.opcode = opcode_t::load;
                fact.operand_count = 0;
                _keep(known, fact);
            }
        }

        // ---- the pass -----------------------------------------------------------------------------------------------

        // Each element slot's binding and what holds it, and the arrays that are the function's own (S3).
        static bool _read_slots(_numbering_t *pass)
        {
            const function_t *function = pass->function;
            const uint32_t slots = function->slots.count;
            if (!_fill(&pass->binding, slots, UINT32_MAX) || !core::resize(&pass->root, slots) || !_fill(&pass->own, slots, uint8_t{0}) || !_fill(&pass->bound_writing, slots, uint8_t{0}))
            {
                return false;
            }
            for (uint32_t slot = 0; slot < slots; slot++)
            {
                const slot_t &row = function->slots.data[slot];
                pass->root.data[slot] = slot;
                pass->own.data[slot] = (row.kind == slot_kind_t::local || row.kind == slot_kind_t::temporary) && (is_array(pass->program, row.type) || is_fixed(pass->program, row.type)) ? 1 : 0;
            }
            // A binding stands before what is bound in it in the blocks' order, so its container's root is known.
            for (uint32_t instruction = 0; instruction < function->instructions.count; instruction++)
            {
                const instruction_t &row = function->instructions.data[instruction];
                const form_t form = operation_info(row.opcode).form;
                if (form == form_t::element_reference)
                {
                    const uint32_t slot = function->accesses.data[row.first_access].slot;
                    pass->binding.data[slot] = instruction;
                    pass->root.data[slot] = pass->root.data[function->accesses.data[row.first_access + 1].slot];
                }
                for (uint32_t index = 0; index < row.access_count; index++)
                {
                    const access_t &access = function->accesses.data[row.first_access + index];
                    const touch_t touch = touch_of(pass->program, function, row, index);
                    const bool stays = touch == touch_t::reads || form == form_t::zero || ((touch == touch_t::binds || touch == touch_t::binds_mutable) && form == form_t::element_reference) ||
                                       (touch == touch_t::writes && (form == form_t::array_store || form == form_t::array_push || form == form_t::array_pop || form == form_t::array_record_store || form == form_t::array_record_push ||
                                                                     form == form_t::fixed_store || form == form_t::fixed_fill || form == form_t::fixed_record_store || form == form_t::fixed_record_fill || row.opcode == opcode_t::array_swap ||
                                                                     row.opcode == opcode_t::array_sort || row.opcode == opcode_t::array_reserve || row.opcode == opcode_t::array_remove || row.opcode == opcode_t::array_clear));
                    if (!stays)
                    {
                        pass->own.data[access.slot] = 0;
                    }
                }
            }
            return true;
        }

        // Each region's innermost loop, and its numbers in the regions' tree: those that it holds have the numbers from
        // its own on.
        static bool _read_loops(_numbering_t *pass)
        {
            const core::array_t<region_t> &regions = pass->function->regions;
            core::array_t<uint32_t> held = {.allocator = pass->loop.allocator}; // how many regions one holds, itself one of them
            core::array_t<uint32_t> next = {.allocator = pass->loop.allocator}; // the number of the next one entered in it
            const bool kept = _fill(&pass->loop, regions.count, 0u) && _fill(&pass->entered, regions.count, 0u) && _fill(&pass->left, regions.count, 0u) && _fill(&held, regions.count, 1u) && _fill(&next, regions.count, 1u);
            // Each region comes after its parent (R2).
            for (uint32_t region = regions.count; region > 1 && kept; region--)
            {
                held.data[regions.data[region - 1].parent] += held.data[region - 1];
            }
            for (uint32_t region = 0; region < regions.count && kept; region++)
            {
                const uint32_t parent = regions.data[region].parent;
                pass->loop.data[region] = regions.data[region].kind == region_kind_t::loop ? region : region == 0 ? 0 : pass->loop.data[parent];
                pass->entered.data[region] = region == 0 ? 0 : next.data[parent];
                pass->left.data[region] = pass->entered.data[region] + held.data[region] - 1;
                next.data[parent] += region == 0 ? 0 : held.data[region];
                next.data[region] = pass->entered.data[region] + 1;
            }
            core::destroy(&held);
            core::destroy(&next);
            return kept;
        }

        // The blocks with one way in, walked after the block they come from with what is known at its end; every other
        // begins with nothing known. A block's last one takes its place in the stack, so the stack is no deeper than
        // the blocks still to be walked beside it.
        static bool _walk(_numbering_t *pass, uint32_t root)
        {
            const function_t *function = pass->function;
            core::clear(&pass->known);
            if (!core::resize(&pass->known, 1))
            {
                return false;
            }
            pass->known.data[0].block = root;
            pass->known.data[0].next = 0;
            pass->known.data[0].walked = false;
            pass->known.data[0].count = 0;
            while (pass->known.count > 0 && !pass->refused)
            {
                _known_t *known = &pass->known.data[pass->known.count - 1];
                const block_t &block = function->blocks.data[known->block];
                if (!known->walked)
                {
                    for (uint32_t instruction = block.first_instruction; instruction + 1 < block.first_instruction + block.instruction_count; instruction++)
                    {
                        _row(pass, known, instruction);
                    }
                    known->walked = true;
                }
                // The next block that this one alone leads to, and whether one more comes after it.
                const instruction_t &terminator = function->instructions.data[_terminator(function, known->block)];
                uint32_t after = NO_BLOCK;
                bool more = false;
                for (uint32_t edge = known->next; edge < terminator.edge_count && !more; edge++)
                {
                    const uint32_t target = function->edges.data[terminator.first_edge + edge].target;
                    const bool alone = target != 0 && pass->graph.first_incoming.data[target + 1] - pass->graph.first_incoming.data[target] == 1;
                    more = alone && after != NO_BLOCK;
                    if (alone && after == NO_BLOCK)
                    {
                        after = target;
                        known->next = edge + 1;
                    }
                }
                if (after == NO_BLOCK)
                {
                    pass->known.count--;
                    continue;
                }
                if (more)
                {
                    const uint32_t from = pass->known.count - 1;
                    if (!core::reserve_grown(&pass->known, pass->known.count + 1) || !core::resize(&pass->known, pass->known.count + 1))
                    {
                        return false;
                    }
                    _known_t *next = &pass->known.data[from + 1];
                    const _known_t &held = pass->known.data[from];
                    next->count = held.count;
                    for (uint32_t index = 0; index < held.count; index++)
                    {
                        next->facts[index] = held.facts[index];
                    }
                    known = next;
                }
                // What was known in a loop stays there.
                const uint32_t loop = pass->loop.data[block.region];
                known->count = loop == pass->loop.data[function->blocks.data[after].region] ? known->count : 0;
                known->block = after;
                known->next = 0;
                known->walked = false;
            }
            return !pass->refused;
        }

        // Each region's last row where it is a loop, or 0, and how many regions are around it.
        struct _regions_t
        {
            core::array_t<uint32_t> loop_ends;
            core::array_t<uint32_t> depth;
        };

        // The last row that a value made in `made` lives to for a use at `row` of `block`: the use itself, or the end
        // of the outermost loop that holds the use and not the value.
        static uint32_t _lives_to(const function_t *function, const _regions_t &regions, uint32_t made, uint32_t block, uint32_t row)
        {
            uint32_t last = row;
            uint32_t region = function->blocks.data[block].region;
            uint32_t around = function->blocks.data[made].region;
            while (region != around)
            {
                if (regions.depth.data[region] < regions.depth.data[around])
                {
                    around = function->regions.data[around].parent;
                    continue;
                }
                last = regions.loop_ends.data[region] > last ? regions.loop_ends.data[region] : last;
                region = function->regions.data[region].parent;
            }
            return last;
        }

        static uint32_t _made_in(const function_t *function, uint32_t value)
        {
            const value_row_t &row = function->values.data[value];
            return row.kind == value_kind_t::result ? function->instructions.data[row.owner].block : row.owner;
        }

        // The row a value lives from: its own, or its block's first.
        static uint32_t _made_at(const function_t *function, uint32_t value)
        {
            const value_row_t &row = function->values.data[value];
            return row.kind == value_kind_t::result ? row.owner : function->blocks.data[row.owner].first_instruction;
        }

        // A use of a value at a row, by what stands for it now.
        static void _uses(const _numbering_t *pass, const _regions_t &regions, value_t given, uint32_t block, uint32_t row, core::array_t<uint32_t> *last)
        {
            const uint32_t value = _numbered(pass, given._value);
            if (pass->function->values.data[value].kind != value_kind_t::constant)
            {
                const uint32_t to = _lives_to(pass->function, regions, _made_in(pass->function, value), block, row);
                last->data[value] = to > last->data[value] ? to : last->data[value];
            }
        }

        // Works out again what is kept over a place where more values than `_LIVE` would live. How many live at a row
        // is counted by each value's first and last, so one that is dead between counts too: an upper bound, and
        // linear.
        static bool _spare_registers(_numbering_t *pass)
        {
            const function_t *function = pass->function;
            const _rewrite_t *rewrite = pass->rewrite;
            const allocator_t *allocator = rewrite->becomes.allocator;
            const uint32_t rows = function->instructions.count;
            _regions_t regions = {.loop_ends = {.allocator = allocator}, .depth = {.allocator = allocator}};
            core::array_t<uint32_t> last = {.allocator = allocator}; // each value's last use, or 0
            core::array_t<uint32_t> live = {.allocator = allocator}; // how many live at a row, and then how many rows up to it have too many
            bool kept = _fill(&regions.loop_ends, function->regions.count, 0u) && _fill(&regions.depth, function->regions.count, 0u) && _fill(&last, function->values.count, 0u) && _fill(&live, rows + 2, 0u);
            // Each region comes after its parent (R2): the depths from the first on, a block's last row in its own
            // region, and what is in a region in its parent from the last back.
            for (uint32_t region = 1; region < function->regions.count && kept; region++)
            {
                regions.depth.data[region] = regions.depth.data[function->regions.data[region].parent] + 1;
            }
            for (uint32_t block = 0; block < function->blocks.count && kept; block++)
            {
                uint32_t *end = &regions.loop_ends.data[function->blocks.data[block].region];
                *end = _terminator(function, block) > *end ? _terminator(function, block) : *end;
            }
            for (uint32_t region = function->regions.count; region > 1 && kept; region--)
            {
                uint32_t *end = &regions.loop_ends.data[function->regions.data[region - 1].parent];
                *end = regions.loop_ends.data[region - 1] > *end ? regions.loop_ends.data[region - 1] : *end;
            }
            for (uint32_t region = 0; region < function->regions.count && kept; region++)
            {
                regions.loop_ends.data[region] = function->regions.data[region].kind == region_kind_t::loop ? regions.loop_ends.data[region] : 0;
            }
            for (uint32_t instruction = 0; instruction < rows && kept; instruction++)
            {
                const instruction_t &row = function->instructions.data[instruction];
                if (rewrite->removed.data[instruction] != 0)
                {
                    continue;
                }
                for (uint32_t operand = row.first_operand; operand < row.first_operand + row.operand_count; operand++)
                {
                    _uses(pass, regions, function->operands.data[operand], row.block, instruction, &last);
                }
                for (uint32_t edge = row.first_edge; edge < row.first_edge + row.edge_count; edge++)
                {
                    const edge_t &way = function->edges.data[edge];
                    for (uint32_t argument = way.first_argument; argument < way.first_argument + way.argument_count; argument++)
                    {
                        _uses(pass, regions, function->arguments.data[argument], row.block, instruction, &last);
                    }
                }
            }
            for (uint32_t value = 1; value < function->values.count && kept; value++)
            {
                const uint32_t from = function->values.data[value].kind == value_kind_t::constant ? UINT32_MAX : _made_at(function, value);
                if (from != UINT32_MAX && last.data[value] > from)
                {
                    live.data[from + 1]++;
                    live.data[last.data[value] + 1]--;
                }
            }
            uint32_t now = 0;
            uint32_t crowded = 0;
            for (uint32_t instruction = 0; instruction <= rows && kept; instruction++)
            {
                now += live.data[instruction];
                crowded += now > _LIVE ? 1 : 0;
                live.data[instruction] = crowded;
            }
            for (uint32_t instruction = 0; instruction < rows && kept && crowded > 0; instruction++)
            {
                const instruction_t &row = function->instructions.data[instruction];
                if (rewrite->removed.data[instruction] == 0 || row.result_count == 0)
                {
                    continue;
                }
                const uint32_t from = _made_at(function, _numbered(pass, row.first_result));
                if (from < instruction && live.data[instruction] == live.data[from])
                {
                    continue;
                }
                pass->rewrite->removed.data[instruction] = 0;
                for (uint32_t result = row.first_result; result < row.first_result + row.result_count; result++)
                {
                    pass->rewrite->becomes.data[result] = {.value = result, .constant = false, .bits = 0};
                }
            }
            core::destroy(&regions.loop_ends);
            core::destroy(&regions.depth);
            core::destroy(&last);
            core::destroy(&live);
            return kept;
        }

        bool _numbering(const program_t *program, const function_t *function, _rewrite_t *rewrite)
        {
            const allocator_t *allocator = rewrite->becomes.allocator;
            _numbering_t pass = {
                .program = program,
                .function = function,
                .rewrite = rewrite,
                .graph = {.owner = {.allocator = allocator}, .first_incoming = {.allocator = allocator}, .incoming = {.allocator = allocator}},
                .dominance = {.order = {.allocator = allocator}, .entered = {.allocator = allocator}, .left = {.allocator = allocator}},
                .loop = {.allocator = allocator},
                .entered = {.allocator = allocator},
                .left = {.allocator = allocator},
                .binding = {.allocator = allocator},
                .root = {.allocator = allocator},
                .own = {.allocator = allocator},
                .bound_writing = {.allocator = allocator},
                .made = {.allocator = allocator, .seed = function->_constants.seed},
                .known = {.allocator = allocator},
                .refused = false,
            };
            bool kept = _read_graph(function, &pass.graph) && _read_dominance(function, &pass.graph, &pass.dominance) && _read_loops(&pass) && _read_slots(&pass);
            for (uint32_t place = 0; place < pass.dominance.order.count && kept; place++)
            {
                const uint32_t block = pass.dominance.order.data[place];
                if (block == 0 || pass.graph.first_incoming.data[block + 1] - pass.graph.first_incoming.data[block] != 1)
                {
                    kept = _walk(&pass, block);
                }
            }
            kept = kept && _spare_registers(&pass);
            for (uint32_t instruction = 0; instruction < function->instructions.count && kept; instruction++)
            {
                const instruction_t &row = function->instructions.data[instruction];
                rewrite->writes.data[instruction] = row.opcode == opcode_t::element_reference && function->accesses.data[row.first_access + 1].index_count == 0 && pass.bound_writing.data[function->accesses.data[row.first_access + 1].slot] != 0 ? 1 : 0;
            }
            _destroy(&pass);
            return kept;
        }
    } // namespace ir
} // namespace pyco_script
