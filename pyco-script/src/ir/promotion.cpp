// ir/promotion.cpp - 008/02's third pass (plans/008-speed 02 P, S6, S15, S17): a small struct's fields kept as values.
// A slot of the function's own, whose every access is a scalar's load or store, a zero, a constant's copy or an
// optional made of its one scalar, needs no memory: nobody else sees it, and nothing is left of it once a trap ends the
// run. Each field that is read becomes a value: what was stored there last, zero, or the constant's own.
//
// - **Which slots:** at most `_READ` of whose fields are read, by S6's count, `_FIELDS` in all in a function, so what
//   is read later is one word a block. A field that nothing reads isn't kept at all.
// - **Where ways meet** a field that is still read has a parameter, which each edge passes the field's value. One that
//   gets a single value on every way, itself aside, is that value. So a `break`, a `continue` and a cleanup's block are
//   ways like any other, and nothing is asked of the regions.
// - **Not past the registers** (M7, S7): a slot whose fields would have more than `REGISTERS_LIVE` values live at one
//   place stays where it is.
//
// The cost is the function's rows, and the fields at each block where ways meet.

#include "rewrite.h"

namespace pyco_script
{
    namespace ir
    {
        constexpr uint32_t _READ = 4;
        constexpr uint32_t _FIELDS = 64;

        // How many of a constant's fields held apart are looked through for one leaf.
        constexpr uint32_t _APART = 64;

        // One field of a slot, by where its scalar stands among the slot's leaves.
        struct _field_t
        {
            uint32_t slot;
            uint32_t leaf;
            type_t type;
        };

        // A slot as its accesses have it.
        struct _candidate_t
        {
            uint32_t first; // the first of its fields, or how many are read while they are counted
            uint32_t count;
            uint32_t leaves[_READ];
            type_t types[_READ];
            uint32_t from; // the first row that names it, and the last that one of its reads keeps it to
            uint32_t to;
            bool stays; // in memory
        };

        struct _promotion_t
        {
            const program_t *program;
            const function_t *function;
            _rewrite_t *rewrite;
            _graph_t graph;
            _dominance_t dominance;
            _living_t living;
            core::array_t<_candidate_t> candidates; // each slot's
            _field_t fields[_FIELDS];
            uint32_t field_count;
            core::array_t<uint64_t> read;       // each block: the fields it reads before it writes them, a bit each
            core::array_t<uint64_t> written;    // and those that it writes
            core::array_t<uint64_t> needed;     // and those that it, or a block after it, reads as it begins
            core::array_t<_becomes_t> held;     // each block's fields as it ends
            _becomes_t now[_FIELDS];            // the block's in hand
        };

        static void _destroy(_promotion_t *pass)
        {
            _destroy(&pass->graph);
            _destroy(&pass->dominance);
            _destroy(&pass->living);
            core::destroy(&pass->candidates);
            core::destroy(&pass->read);
            core::destroy(&pass->written);
            core::destroy(&pass->needed);
            core::destroy(&pass->held);
        }

        // ---- a constant's field -------------------------------------------------------------------------------------

        // The scalar at a leaf of a struct constant, by its own leaves or those of a field held apart (005/06 R36).
        // False for one that is not looked for: a repeated one's, or past `_APART` fields held apart.
        static bool _constant_leaf(const program_t *program, uint32_t constant, uint32_t leaf, uint64_t *bits)
        {
            for (uint32_t depth = 0; depth < _APART; depth++)
            {
                const structure_constant_t &node = program->constants.data[constant];
                *bits = 0;
                if ((node.marks & CONSTANT_ZEROS) != 0)
                {
                    return true;
                }
                if ((node.marks & CONSTANT_REPEATED) != 0 || node.reference_count > _APART)
                {
                    return false;
                }
                uint32_t apart = 0; // the leaves before it that its node hasn't
                uint32_t next = CONSTANT_ZERO;
                bool within = false;
                for (uint32_t index = 0; index < node.reference_count && !within; index++)
                {
                    const constant_reference_t &reference = program->constant_references.data[node.first_reference + index];
                    const uint32_t leaves = leaf_count(program, reference.type);
                    within = leaf >= reference.leaf && leaf - reference.leaf < leaves;
                    next = within ? reference.constant : next;
                    apart += !within && reference.leaf < leaf ? leaves : 0;
                    leaf = within ? leaf - reference.leaf : leaf;
                }
                if (!within)
                {
                    *bits = program->leaves.data[node.first_leaf + leaf - apart];
                    return true;
                }
                if (next == CONSTANT_ZERO)
                {
                    return true;
                }
                constant = next;
            }
            return false;
        }

        // ---- which slots --------------------------------------------------------------------------------------------

        static access_t _access(const _promotion_t *pass, const instruction_t &row)
        {
            return pass->function->accesses.data[row.first_access];
        }

        // Whether a row that names a slot is one that promotion does without.
        static bool _is_plain(const _promotion_t *pass, const instruction_t &row)
        {
            uint32_t first = 0;
            switch (row.opcode)
            {
            case opcode_t::load:
            case opcode_t::store:
            case opcode_t::zero:
            case opcode_t::copy_constant:
                return true;
            case opcode_t::make_case_of:
                return structure(pass->program, access_type(pass->program, pass->function, _access(pass, row), &first)).kind == structure_kind_t::optional;
            default:
                return false;
            }
        }

        static uint32_t _field_of(const _promotion_t *pass, uint32_t slot, uint32_t leaf)
        {
            const _candidate_t &candidate = pass->candidates.data[slot];
            for (uint32_t index = candidate.first; index < candidate.first + candidate.count; index++)
            {
                if (pass->fields[index].leaf == leaf)
                {
                    return index;
                }
            }
            return UINT32_MAX;
        }

        // Each slot's rows: what they read of it, and whether one of them is more than a field's.
        static void _read_slots(_promotion_t *pass)
        {
            const function_t *function = pass->function;
            for (uint32_t slot = 0; slot < function->slots.count; slot++)
            {
                const slot_kind_t kind = function->slots.data[slot].kind;
                pass->candidates.data[slot] = {.first = 0, .count = 0, .leaves = {}, .types = {}, .from = UINT32_MAX, .to = 0, .stays = kind != slot_kind_t::local && kind != slot_kind_t::temporary};
            }
            for (uint32_t instruction = 0; instruction < function->instructions.count; instruction++)
            {
                const instruction_t &row = function->instructions.data[instruction];
                for (uint32_t index = 0; index < row.access_count; index++)
                {
                    _candidate_t *candidate = &pass->candidates.data[function->accesses.data[row.first_access + index].slot];
                    candidate->stays = candidate->stays || index > 0 || !_is_plain(pass, row);
                }
                if (row.access_count != 1)
                {
                    continue;
                }
                _candidate_t *candidate = &pass->candidates.data[_access(pass, row).slot];
                candidate->from = candidate->from == UINT32_MAX ? instruction : candidate->from;
                uint32_t leaf = 0;
                const type_t type = access_type(pass->program, function, _access(pass, row), &leaf);
                if (candidate->stays || (row.opcode != opcode_t::load && row.opcode != opcode_t::copy_constant))
                {
                    continue;
                }
                if (row.opcode == opcode_t::copy_constant)
                {
                    candidate->stays = (pass->program->constants.data[row.immediate].marks & CONSTANT_REPEATED) != 0;
                    continue;
                }
                const uint32_t to = _lives_to(function, &pass->living, function->instructions.data[candidate->from].block, row.block, instruction);
                candidate->to = to > candidate->to ? to : candidate->to;
                uint32_t found = 0;
                while (found < candidate->count && candidate->leaves[found] != leaf)
                {
                    found++;
                }
                if (found == _READ)
                {
                    candidate->stays = true;
                }
                else if (found == candidate->count)
                {
                    candidate->leaves[found] = leaf;
                    candidate->types[found] = type;
                    candidate->count++;
                }
            }
        }

        // The slots that go, in their order: each one's fields, while there is room for them among the pass's own and
        // in the registers. A row that had no room for so many fields has none later on, so a slot over the last such
        // row stays without a walk: slots come by their first rows, so what the others walk adds up to the function.
        static void _choose(_promotion_t *pass)
        {
            uint32_t crowded[_READ + 1] = {}; // by the fields, a row each
            for (uint32_t fields = 0; fields <= _READ; fields++)
            {
                crowded[fields] = UINT32_MAX;
            }
            for (uint32_t slot = 1; slot < pass->function->slots.count; slot++)
            {
                _candidate_t *candidate = &pass->candidates.data[slot];
                bool goes = !candidate->stays && candidate->from != UINT32_MAX && pass->field_count + candidate->count <= _FIELDS;
                for (uint32_t fields = 1; goes && fields <= candidate->count; fields++)
                {
                    goes = crowded[fields] < candidate->from || crowded[fields] > candidate->to;
                }
                for (uint32_t row = candidate->from; goes && candidate->count > 0 && row <= candidate->to; row++)
                {
                    goes = pass->living.rows.data[row] + candidate->count <= REGISTERS_LIVE;
                    crowded[candidate->count] = goes ? crowded[candidate->count] : row;
                }
                candidate->stays = !goes;
                if (!goes)
                {
                    continue;
                }
                for (uint32_t row = candidate->from; candidate->count > 0 && row <= candidate->to; row++)
                {
                    pass->living.rows.data[row] += candidate->count;
                }
                candidate->first = pass->field_count;
                for (uint32_t index = 0; index < candidate->count; index++)
                {
                    pass->fields[pass->field_count++] = {.slot = slot, .leaf = candidate->leaves[index], .type = candidate->types[index]};
                }
            }
        }

        // A constant's fields that a row would give, each found, or the slot stays: asked before any slot is chosen.
        static void _read_constants(_promotion_t *pass)
        {
            const function_t *function = pass->function;
            for (uint32_t instruction = 0; instruction < function->instructions.count; instruction++)
            {
                const instruction_t &row = function->instructions.data[instruction];
                if (row.opcode != opcode_t::copy_constant || pass->candidates.data[_access(pass, row).slot].stays)
                {
                    continue;
                }
                _candidate_t *candidate = &pass->candidates.data[_access(pass, row).slot];
                uint32_t first = 0;
                const uint32_t leaves = leaf_count(pass->program, access_type(pass->program, function, _access(pass, row), &first));
                for (uint32_t index = 0; index < candidate->count && !candidate->stays; index++)
                {
                    uint64_t bits = 0;
                    const uint32_t leaf = candidate->leaves[index];
                    candidate->stays = leaf >= first && leaf - first < leaves && !_constant_leaf(pass->program, static_cast<uint32_t>(row.immediate), leaf - first, &bits);
                }
            }
        }

        // ---- what each block needs ----------------------------------------------------------------------------------

        // The fields that a row writes, a bit each: those among the leaves it writes.
        static uint64_t _writes(const _promotion_t *pass, const instruction_t &row)
        {
            const access_t access = _access(pass, row);
            const _candidate_t &candidate = pass->candidates.data[access.slot];
            uint32_t first = 0;
            const uint32_t leaves = leaf_count(pass->program, access_type(pass->program, pass->function, access, &first));
            uint64_t writes = 0;
            for (uint32_t index = candidate.first; index < candidate.first + candidate.count; index++)
            {
                const uint32_t leaf = pass->fields[index].leaf;
                writes |= leaf >= first && leaf - first < leaves ? uint64_t{1} << index : 0;
            }
            return writes;
        }

        // Whether a row is one of a slot that goes.
        static bool _goes(const _promotion_t *pass, const instruction_t &row)
        {
            return row.access_count == 1 && !pass->candidates.data[_access(pass, row).slot].stays;
        }

        static bool _read_blocks(_promotion_t *pass)
        {
            const function_t *function = pass->function;
            const uint32_t blocks = function->blocks.count;
            if (!_fill(&pass->read, blocks, uint64_t{0}) || !_fill(&pass->written, blocks, uint64_t{0}) || !_fill(&pass->needed, blocks, uint64_t{0}) || !core::resize(&pass->held, blocks * pass->field_count))
            {
                return false;
            }
            for (uint32_t instruction = 0; instruction < function->instructions.count; instruction++)
            {
                const instruction_t &row = function->instructions.data[instruction];
                if (!_goes(pass, row))
                {
                    continue;
                }
                if (row.opcode == opcode_t::load)
                {
                    uint32_t leaf = 0;
                    PYCO_SCRIPT_UNUSED(access_type(pass->program, function, _access(pass, row), &leaf));
                    pass->read.data[row.block] |= (uint64_t{1} << _field_of(pass, _access(pass, row).slot, leaf)) & ~pass->written.data[row.block];
                }
                else
                {
                    pass->written.data[row.block] |= _writes(pass, row);
                }
            }
            // Backward over the blocks until nothing changes: once more than the loops are deep.
            for (bool changed = true; changed;)
            {
                changed = false;
                for (uint32_t place = pass->dominance.order.count; place > 0; place--)
                {
                    const uint32_t block = pass->dominance.order.data[place - 1];
                    const instruction_t &terminator = function->instructions.data[_terminator(function, block)];
                    uint64_t after = 0;
                    for (uint32_t edge = terminator.first_edge; edge < terminator.first_edge + terminator.edge_count; edge++)
                    {
                        after |= pass->needed.data[function->edges.data[edge].target];
                    }
                    const uint64_t needed = pass->read.data[block] | (after & ~pass->written.data[block]);
                    changed = changed || needed != pass->needed.data[block];
                    pass->needed.data[block] = needed;
                }
            }
            return true;
        }

        // ---- the values ---------------------------------------------------------------------------------------------

        static uint32_t _ways_into(const _promotion_t *pass, uint32_t block)
        {
            return pass->graph.first_incoming.data[block + 1] - pass->graph.first_incoming.data[block];
        }

        // A parameter for each field that a block where ways meet needs, in the blocks' order.
        static bool _add_parameters(_promotion_t *pass)
        {
            const function_t *function = pass->function;
            _rewrite_t *rewrite = pass->rewrite;
            if (!core::resize(&rewrite->first_given, function->blocks.count + 1))
            {
                return false;
            }
            for (uint32_t block = 0; block < function->blocks.count; block++)
            {
                rewrite->first_given.data[block] = rewrite->given.count;
                for (uint32_t field = 0; field < pass->field_count && block != 0 && _ways_into(pass, block) > 1; field++)
                {
                    if ((pass->needed.data[block] >> field & 1) != 0 && !core::push(&rewrite->given, _given_t{.block = block, .type = pass->fields[field].type, .field = field}))
                    {
                        return false;
                    }
                }
            }
            rewrite->first_given.data[function->blocks.count] = rewrite->given.count;
            const uint32_t values = function->values.count;
            if (!core::resize(&rewrite->becomes, values + rewrite->given.count) || !core::resize(&rewrite->dropped, values + rewrite->given.count))
            {
                return false;
            }
            for (uint32_t given = values; given < values + rewrite->given.count; given++)
            {
                rewrite->becomes.data[given] = {.value = given, .constant = false, .bits = 0};
                rewrite->dropped.data[given] = 0;
            }
            return true;
        }

        // A row of a slot that goes: what it writes is what its fields are from there on, and what it reads is that.
        static void _take(_promotion_t *pass, const instruction_t &row)
        {
            const access_t access = _access(pass, row);
            uint32_t first = 0;
            PYCO_SCRIPT_UNUSED(access_type(pass->program, pass->function, access, &first));
            if (row.opcode == opcode_t::load)
            {
                const _becomes_t &held = pass->now[_field_of(pass, access.slot, first)];
                pass->rewrite->becomes.data[row.first_result] = {.value = held.constant ? row.first_result : held.value, .constant = held.constant, .bits = held.bits};
                return;
            }
            const uint64_t writes = _writes(pass, row);
            for (uint32_t field = 0; field < pass->field_count; field++)
            {
                if ((writes >> field & 1) == 0)
                {
                    continue;
                }
                const uint32_t leaf = pass->fields[field].leaf - first;
                _becomes_t held = {.value = 0, .constant = true, .bits = 0};
                if (row.opcode == opcode_t::store || (row.opcode == opcode_t::make_case_of && leaf == 0))
                {
                    held = {.value = pass->function->operands.data[row.first_operand]._value, .constant = false, .bits = 0};
                }
                else if (row.opcode == opcode_t::make_case_of)
                {
                    held.bits = 1; // its presence
                }
                else if (row.opcode == opcode_t::copy_constant)
                {
                    const bool found = _constant_leaf(pass->program, static_cast<uint32_t>(row.immediate), leaf, &held.bits);
                    PYCO_SCRIPT_ASSERT(found, "a constant whose field was found before");
                    PYCO_SCRIPT_UNUSED(found);
                }
                pass->now[field] = held;
            }
        }

        static void _take_blocks(_promotion_t *pass)
        {
            const function_t *function = pass->function;
            _rewrite_t *rewrite = pass->rewrite;
            for (uint32_t place = 0; place < pass->dominance.order.count; place++)
            {
                const uint32_t block = pass->dominance.order.data[place];
                const block_t &row = function->blocks.data[block];
                const uint32_t ways = _ways_into(pass, block);
                const uint32_t before = block != 0 && ways == 1 ? function->instructions.data[pass->graph.owner.data[pass->graph.incoming.data[pass->graph.first_incoming.data[block]]]].block : NO_BLOCK;
                for (uint32_t field = 0; field < pass->field_count; field++)
                {
                    pass->now[field] = before != NO_BLOCK ? pass->held.data[before * pass->field_count + field] : _becomes_t{.value = 0, .constant = true, .bits = 0};
                }
                for (uint32_t given = rewrite->first_given.data[block]; given < rewrite->first_given.data[block + 1]; given++)
                {
                    pass->now[rewrite->given.data[given].field] = {.value = function->values.count + given, .constant = false, .bits = 0};
                }
                for (uint32_t instruction = row.first_instruction; instruction < row.first_instruction + row.instruction_count; instruction++)
                {
                    if (_goes(pass, function->instructions.data[instruction]))
                    {
                        _take(pass, function->instructions.data[instruction]);
                        rewrite->removed.data[instruction] = 1;
                    }
                }
                for (uint32_t field = 0; field < pass->field_count; field++)
                {
                    pass->held.data[block * pass->field_count + field] = pass->now[field];
                }
            }
        }

        // What each edge passes to the parameters that its target was given.
        static bool _pass_values(_promotion_t *pass)
        {
            const function_t *function = pass->function;
            _rewrite_t *rewrite = pass->rewrite;
            if (!core::resize(&rewrite->first_passed, function->edges.count))
            {
                return false;
            }
            for (uint32_t edge = 0; edge < function->edges.count; edge++)
            {
                rewrite->first_passed.data[edge] = rewrite->passed.count;
                const uint32_t target = function->edges.data[edge].target;
                const uint32_t owner = pass->graph.owner.data[edge];
                for (uint32_t given = rewrite->first_given.data[target]; owner != UINT32_MAX && given < rewrite->first_given.data[target + 1]; given++)
                {
                    if (!core::push(&rewrite->passed, pass->held.data[function->instructions.data[owner].block * pass->field_count + rewrite->given.data[given].field]))
                    {
                        return false;
                    }
                }
            }
            return true;
        }

        // What a value stands for by now: itself, a parameter that was given, or a constant.
        static _becomes_t _end_of(const _promotion_t *pass, _becomes_t value)
        {
            while (!value.constant)
            {
                const value_row_t *row = value.value < pass->function->values.count ? &pass->function->values.data[value.value] : nullptr;
                const _becomes_t &next = pass->rewrite->becomes.data[value.value];
                if (row != nullptr && row->kind == value_kind_t::constant)
                {
                    return {.value = value.value, .constant = true, .bits = row->bits};
                }
                if (!next.constant && next.value == value.value)
                {
                    break;
                }
                value = next;
            }
            return value;
        }

        // A given parameter that every edge passes one value, or itself, is that value: over the blocks in their order
        // until none is, since one that goes may leave another with one value.
        static void _drop_parameters(_promotion_t *pass)
        {
            _rewrite_t *rewrite = pass->rewrite;
            const uint32_t values = pass->function->values.count;
            for (bool changed = true; changed;)
            {
                changed = false;
                for (uint32_t given = 0; given < rewrite->given.count; given++)
                {
                    if (rewrite->dropped.data[values + given] != 0)
                    {
                        continue;
                    }
                    const uint32_t block = rewrite->given.data[given].block;
                    const uint32_t place = given - rewrite->first_given.data[block];
                    _becomes_t only = {.value = values + given, .constant = false, .bits = 0};
                    bool one = true;
                    for (uint32_t incoming = pass->graph.first_incoming.data[block]; incoming < pass->graph.first_incoming.data[block + 1] && one; incoming++)
                    {
                        const _becomes_t end = _end_of(pass, rewrite->passed.data[rewrite->first_passed.data[pass->graph.incoming.data[incoming]] + place]);
                        const bool itself = !end.constant && end.value == values + given;
                        const bool first = !only.constant && only.value == values + given;
                        one = itself || first || (end.constant == only.constant && (end.constant ? end.bits == only.bits : end.value == only.value));
                        only = first && !itself ? end : only;
                    }
                    if (one)
                    {
                        rewrite->becomes.data[values + given] = only.constant ? _becomes_t{.value = values + given, .constant = true, .bits = only.bits} : only;
                        rewrite->dropped.data[values + given] = 1;
                        changed = true;
                    }
                }
            }
        }

        // ---- the pass -----------------------------------------------------------------------------------------------

        bool _promotion(const program_t *program, const function_t *function, _rewrite_t *rewrite)
        {
            const allocator_t *allocator = rewrite->becomes.allocator;
            _promotion_t pass = {
                .program = program,
                .function = function,
                .rewrite = rewrite,
                .graph = {.owner = {.allocator = allocator}, .first_incoming = {.allocator = allocator}, .incoming = {.allocator = allocator}},
                .dominance = {.order = {.allocator = allocator}, .above = {.allocator = allocator}, .entered = {.allocator = allocator}, .left = {.allocator = allocator}},
                .living = {.loop_ends = {.allocator = allocator}, .depth = {.allocator = allocator}, .rows = {.allocator = allocator}},
                .candidates = {.allocator = allocator},
                .fields = {},
                .field_count = 0,
                .read = {.allocator = allocator},
                .written = {.allocator = allocator},
                .needed = {.allocator = allocator},
                .held = {.allocator = allocator},
                .now = {},
            };
            bool kept = _read_graph(function, &pass.graph) && _read_living(function, rewrite, &pass.living) && core::resize(&pass.candidates, function->slots.count);
            bool goes = false;
            if (kept)
            {
                _read_slots(&pass);
                _read_constants(&pass);
                _choose(&pass);
                for (uint32_t slot = 1; slot < function->slots.count && !goes; slot++)
                {
                    goes = !pass.candidates.data[slot].stays;
                }
            }
            if (goes)
            {
                kept = _read_dominance(function, &pass.graph, &pass.dominance) && _read_blocks(&pass) && _add_parameters(&pass);
                if (kept)
                {
                    _take_blocks(&pass);
                    kept = _pass_values(&pass);
                }
                if (kept)
                {
                    _drop_parameters(&pass);
                }
            }
            _destroy(&pass);
            return kept;
        }
    } // namespace ir
} // namespace pyco_script
