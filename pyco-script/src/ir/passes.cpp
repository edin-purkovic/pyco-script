// ir/passes.cpp - M3's passes (ir.h, plans/003 06 R7), each run once and each linear in the function's IR, and the one
// rebuild every pass ends in (R9).
//
// A pass reads the function and writes what it changes into a rewrite: what each value becomes where it is used, which
// block parameters and instructions go, which terminators become jumps, which blocks no edge reaches, which block is
// merged into the end of its predecessor, and which regions are dissolved into their parents. The rebuild then makes
// the function anew from the rewrite: its blocks in reverse postorder from the entry, a block's successors in its
// edges' order, and its values in that walk, each constant at its first use. It swaps the new arrays in only when
// every allocation succeeded, so an allocator's refusal leaves the function as it was (D8).
//
// - **Constants:** Wegman and Zadeck's sparse conditional constant propagation. Each value is unknown, a constant or
//   varying, and each edge executable or not, so a value is lowered at most twice and an edge marked once. An
//   operation folds through core's evaluator (K2, Found 3) once its operands are constants, and a trapping one only
//   when the evaluator reports no trap: one that would trap is varying and stays, so it traps when it runs, at its
//   place (03). Every constant result and parameter becomes its constant, and an instruction whose results all do
//   goes. Nothing else changes: a branch on a value found constant is then a branch on a constant, for CFG
//   simplification.
// - **Control flow:** R2's rules. A branch or `switch` on a constant becomes a jump, and the blocks no edge then
//   reaches go. A region whose header goes goes with it; a loop whose body's entry goes, and a selection whose header
//   now jumps, are dissolved into their parents. A block of one incoming edge takes that edge's arguments for its
//   parameters, and is merged into its predecessor when the predecessor's only edge is that one, both are in one
//   region, and it is no kept region's header, body entry, continue target or merge. So a loop's body entry, which
//   holds its step, is never merged (R5), and no block moves from one region to another but by a dissolution.
// - **Copies:** a block parameter whose every incoming argument is one value, or the parameter itself, is that value.
//   Each parameter's value is found optimistically, as SCCP finds constants: unknown, one value, or itself, so each is
//   lowered at most twice. The value then dominates every use of the parameter, given what the verifier checks: SSA
//   whose every use its definition dominates, and every block reachable.
// - **Numbering:** numbering.cpp's own header says it.
// - **Dead code:** marking from the roots, every terminator and every instruction the table gives an effect
//   (has_effect: every opcode with a trap kind, `step` and `call`) but a call of a host's function whose own effect
//   lets it go (`_may_go`), with the spans made for it, through what each marked instruction uses and each marked
//   parameter's incoming arguments. What is not marked goes: instructions, and block parameters with their arguments.
//
// Nothing recurses: the worklists, the walks and the resolution of replacements use explicit stacks.

#include "rewrite.h"

namespace pyco_script
{
    namespace ir
    {
        // ---- scratch ------------------------------------------------------------------------------------------------

        void _destroy(_graph_t *graph)
        {
            core::destroy(&graph->owner);
            core::destroy(&graph->first_incoming);
            core::destroy(&graph->incoming);
        }

        bool _read_graph(const function_t *function, _graph_t *graph)
        {
            uint32_t blocks = function->blocks.count;
            if (!_fill(&graph->owner, function->edges.count, UINT32_MAX) || !_fill(&graph->first_incoming, blocks + 1, 0u))
            {
                return false;
            }
            for (uint32_t block = 0; block < blocks; block++)
            {
                uint32_t terminator = _terminator(function, block);
                const instruction_t &row = function->instructions.data[terminator];
                for (uint32_t edge = row.first_edge; edge < row.first_edge + row.edge_count; edge++)
                {
                    graph->owner.data[edge] = terminator;
                    graph->first_incoming.data[function->edges.data[edge].target + 1]++;
                }
            }
            for (uint32_t block = 0; block < blocks; block++)
            {
                graph->first_incoming.data[block + 1] += graph->first_incoming.data[block];
            }
            core::array_t<uint32_t> placed = {.allocator = graph->owner.allocator};
            bool kept = _fill(&graph->incoming, graph->first_incoming.data[blocks], 0u) && _fill(&placed, blocks, 0u);
            for (uint32_t block = 0; block < blocks && kept; block++)
            {
                const instruction_t &row = function->instructions.data[_terminator(function, block)];
                for (uint32_t edge = row.first_edge; edge < row.first_edge + row.edge_count; edge++)
                {
                    uint32_t target = function->edges.data[edge].target;
                    graph->incoming.data[graph->first_incoming.data[target] + placed.data[target]++] = edge;
                }
            }
            core::destroy(&placed);
            return kept;
        }

        void _destroy(_dominance_t *dominance)
        {
            core::destroy(&dominance->order);
            core::destroy(&dominance->above);
            core::destroy(&dominance->entered);
            core::destroy(&dominance->left);
        }

        // Core's Lengauer and Tarjan over a depth-first walk that takes a terminator's edges last to first, as the
        // rebuild's does, then the tree's numbers by a walk of its own (core/dominators.h, plans/005-data 01 R18).
        bool _read_dominance(const function_t *function, const _graph_t *graph, _dominance_t *dominance)
        {
            const allocator_t *allocator = dominance->order.allocator;
            const uint32_t blocks = function->blocks.count;
            // One allocation for the work: thirteen arrays of a block's or an edge's numbers, each of blocks + 1.
            core::array_t<uint32_t> work = {.allocator = allocator};
            core::array_t<uint32_t> predecessors = {.allocator = allocator};
            core::array_t<uint32_t> stack = {.allocator = allocator};
            const uint32_t stride = blocks + 1;
            bool kept = _fill(&work, stride * 13, 0u) && _fill(&predecessors, graph->incoming.count, 0u) && _fill(&dominance->above, blocks, 0u) && _fill(&dominance->entered, blocks, 0u) && _fill(&dominance->left, blocks, 0u) && core::reserve(&stack, 2 * stride) &&
                        core::resize(&dominance->order, blocks);
            if (kept)
            {
                uint32_t *preorder = work.data;
                uint32_t *vertex = work.data + stride;
                uint32_t *parent = work.data + 2 * stride;
                uint32_t *dominator = work.data + 3 * stride;
                uint32_t *first_child = work.data + 4 * stride;
                uint32_t *children = work.data + 5 * stride;
                uint32_t *rest = work.data + 6 * stride;
                for (uint32_t edge = 0; edge < graph->incoming.count; edge++)
                {
                    predecessors.data[edge] = function->instructions.data[graph->owner.data[graph->incoming.data[edge]]].block;
                }
                // Each block pushed once, with the edge it goes along next, so the stack holds what was reserved.
                uint32_t reached = 1;
                uint32_t left = blocks;
                preorder[0] = 1;
                vertex[1] = 0;
                stack.count = 2;
                stack.data[0] = 0;
                stack.data[1] = 0;
                while (stack.count > 0)
                {
                    const uint32_t block = stack.data[stack.count - 2];
                    const uint32_t next = stack.data[stack.count - 1];
                    const instruction_t &terminator = function->instructions.data[_terminator(function, block)];
                    if (next == terminator.edge_count)
                    {
                        dominance->order.data[--left] = block;
                        stack.count -= 2;
                        continue;
                    }
                    stack.data[stack.count - 1]++;
                    const uint32_t target = function->edges.data[terminator.first_edge + terminator.edge_count - 1 - next].target;
                    if (preorder[target] == 0)
                    {
                        preorder[target] = ++reached;
                        vertex[reached] = target;
                        parent[reached] = preorder[block];
                        stack.data[stack.count++] = target;
                        stack.data[stack.count++] = 0;
                    }
                }
                PYCO_SCRIPT_ASSERT(reached == blocks && left == 0, "every block reached, which the verifier holds");
                const core::flow_graph_t flow = {.count = blocks, .first_predecessor = graph->first_incoming.data, .predecessors = predecessors.data, .preorder = preorder, .vertex = vertex, .parent = parent, .reached = reached};
                const core::dominator_work_t used = {.semi = rest, .immediate = rest + stride, .ancestor = rest + 2 * stride, .label = rest + 3 * stride, .bucket = rest + 4 * stride, .bucket_next = rest + 5 * stride, .stack = rest + 6 * stride};
                core::dominators(flow, used, dominator);
                core::dominator_children(blocks, dominator, first_child, children, rest);
                for (uint32_t block = 1; block < blocks; block++)
                {
                    dominance->above.data[block] = dominator[block];
                }
                uint32_t clock = 0;
                stack.count = 2;
                stack.data[0] = 0;
                stack.data[1] = 0;
                dominance->entered.data[0] = clock++;
                while (stack.count > 0)
                {
                    const uint32_t block = stack.data[stack.count - 2];
                    const uint32_t child = first_child[block] + stack.data[stack.count - 1];
                    if (child == first_child[block + 1])
                    {
                        dominance->left.data[block] = clock++;
                        stack.count -= 2;
                        continue;
                    }
                    stack.data[stack.count - 1]++;
                    dominance->entered.data[children[child]] = clock++;
                    stack.data[stack.count++] = children[child];
                    stack.data[stack.count++] = 0;
                }
            }
            core::destroy(&work);
            core::destroy(&predecessors);
            core::destroy(&stack);
            return kept;
        }

        // Where each value is passed as an edge's argument, by the argument's index in the function's arguments, in CSR
        // form, and each argument's edge.
        struct _argument_uses_t
        {
            core::array_t<uint32_t> first_use; // each value's first in `uses`, and one entry past the last
            core::array_t<uint32_t> uses;      // arguments
            core::array_t<uint32_t> edge;      // each argument's edge; UINT32_MAX for one no edge holds
        };

        static void _destroy(_argument_uses_t *uses)
        {
            core::destroy(&uses->first_use);
            core::destroy(&uses->uses);
            core::destroy(&uses->edge);
        }

        static bool _read_argument_uses(const function_t *function, const _graph_t *graph, _argument_uses_t *uses)
        {
            uint32_t values = function->values.count;
            if (!_fill(&uses->first_use, values + 1, 0u) || !_fill(&uses->edge, function->arguments.count, UINT32_MAX))
            {
                return false;
            }
            for (uint32_t edge = 0; edge < function->edges.count; edge++)
            {
                const edge_t &row = function->edges.data[edge];
                for (uint32_t argument = row.first_argument; graph->owner.data[edge] != UINT32_MAX && argument < row.first_argument + row.argument_count; argument++)
                {
                    uses->edge.data[argument] = edge;
                    uses->first_use.data[function->arguments.data[argument]._value + 1]++;
                }
            }
            for (uint32_t value = 0; value < values; value++)
            {
                uses->first_use.data[value + 1] += uses->first_use.data[value];
            }
            core::array_t<uint32_t> placed = {.allocator = uses->first_use.allocator};
            bool kept = _fill(&uses->uses, uses->first_use.data[values], 0u) && _fill(&placed, values, 0u);
            for (uint32_t argument = 0; argument < function->arguments.count && kept; argument++)
            {
                if (uses->edge.data[argument] != UINT32_MAX)
                {
                    uint32_t value = function->arguments.data[argument]._value;
                    uses->uses.data[uses->first_use.data[value] + placed.data[value]++] = argument;
                }
            }
            core::destroy(&placed);
            return kept;
        }

        // The parameter an argument is passed to.
        static uint32_t _parameter_of(const function_t *function, const _argument_uses_t *uses, uint32_t argument)
        {
            const edge_t &row = function->edges.data[uses->edge.data[argument]];
            return function->blocks.data[row.target].first_parameter + (argument - row.first_argument);
        }

        // ---- registers ----------------------------------------------------------------------------------------------

        void _destroy(_living_t *living)
        {
            core::destroy(&living->loop_ends);
            core::destroy(&living->depth);
            core::destroy(&living->rows);
        }

        uint32_t _lives_to(const function_t *function, const _living_t *living, uint32_t made, uint32_t block, uint32_t row)
        {
            uint32_t last = row;
            uint32_t region = function->blocks.data[block].region;
            uint32_t around = function->blocks.data[made].region;
            while (region != around)
            {
                if (living->depth.data[region] < living->depth.data[around])
                {
                    around = function->regions.data[around].parent;
                    continue;
                }
                last = living->loop_ends.data[region] > last ? living->loop_ends.data[region] : last;
                region = function->regions.data[region].parent;
            }
            return last;
        }

        static uint32_t _made_in(const function_t *function, uint32_t value)
        {
            const value_row_t &row = function->values.data[value];
            return row.kind == value_kind_t::result ? function->instructions.data[row.owner].block : row.owner;
        }

        uint32_t _made_at(const function_t *function, uint32_t value)
        {
            const value_row_t &row = function->values.data[value];
            return row.kind == value_kind_t::result ? row.owner : function->blocks.data[row.owner].first_instruction;
        }

        // A use of a value at a row, by what stands for it now.
        static void _uses(const function_t *function, const _rewrite_t *rewrite, const _living_t *living, value_t given, uint32_t block, uint32_t row, core::array_t<uint32_t> *last)
        {
            const uint32_t value = rewrite->becomes.data[given._value].value;
            if (function->values.data[value].kind != value_kind_t::constant)
            {
                const uint32_t to = _lives_to(function, living, _made_in(function, value), block, row);
                last->data[value] = to > last->data[value] ? to : last->data[value];
            }
        }

        bool _read_living(const function_t *function, const _rewrite_t *rewrite, _living_t *living)
        {
            const uint32_t rows = function->instructions.count;
            core::array_t<uint32_t> last = {.allocator = rewrite->becomes.allocator}; // each value's last use, or 0
            bool kept = _fill(&living->loop_ends, function->regions.count, 0u) && _fill(&living->depth, function->regions.count, 0u) && _fill(&last, function->values.count, 0u) && _fill(&living->rows, rows + 2, 0u);
            // Each region comes after its parent (R2): the depths from the first on, a block's last row in its own
            // region, and what is in a region in its parent from the last back.
            for (uint32_t region = 1; region < function->regions.count && kept; region++)
            {
                living->depth.data[region] = living->depth.data[function->regions.data[region].parent] + 1;
            }
            for (uint32_t block = 0; block < function->blocks.count && kept; block++)
            {
                uint32_t *end = &living->loop_ends.data[function->blocks.data[block].region];
                *end = _terminator(function, block) > *end ? _terminator(function, block) : *end;
            }
            for (uint32_t region = function->regions.count; region > 1 && kept; region--)
            {
                uint32_t *end = &living->loop_ends.data[function->regions.data[region - 1].parent];
                *end = living->loop_ends.data[region - 1] > *end ? living->loop_ends.data[region - 1] : *end;
            }
            for (uint32_t region = 0; region < function->regions.count && kept; region++)
            {
                living->loop_ends.data[region] = function->regions.data[region].kind == region_kind_t::loop ? living->loop_ends.data[region] : 0;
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
                    _uses(function, rewrite, living, function->operands.data[operand], row.block, instruction, &last);
                }
                for (uint32_t edge = row.first_edge; edge < row.first_edge + row.edge_count; edge++)
                {
                    const edge_t &way = function->edges.data[edge];
                    for (uint32_t argument = way.first_argument; argument < way.first_argument + way.argument_count; argument++)
                    {
                        _uses(function, rewrite, living, function->arguments.data[argument], row.block, instruction, &last);
                    }
                }
            }
            for (uint32_t value = 1; value < function->values.count && kept; value++)
            {
                const uint32_t from = function->values.data[value].kind == value_kind_t::constant ? UINT32_MAX : _made_at(function, value);
                if (from != UINT32_MAX && last.data[value] > from)
                {
                    living->rows.data[from + 1]++;
                    living->rows.data[last.data[value] + 1]--;
                }
            }
            for (uint32_t instruction = 1; instruction <= rows && kept; instruction++)
            {
                living->rows.data[instruction] += living->rows.data[instruction - 1];
            }
            core::destroy(&last);
            return kept;
        }

        // ---- the rewrite --------------------------------------------------------------------------------------------

        static void _destroy(_rewrite_t *rewrite)
        {
            core::destroy(&rewrite->becomes);
            core::destroy(&rewrite->dropped);
            core::destroy(&rewrite->removed);
            core::destroy(&rewrite->taken);
            core::destroy(&rewrite->unreached);
            core::destroy(&rewrite->appended);
            core::destroy(&rewrite->into);
            core::destroy(&rewrite->stands);
            core::destroy(&rewrite->turned);
            core::destroy(&rewrite->elements);
            core::destroy(&rewrite->places);
            core::destroy(&rewrite->steps);
            core::destroy(&rewrite->given);
            core::destroy(&rewrite->first_given);
            core::destroy(&rewrite->passed);
            core::destroy(&rewrite->first_passed);
            core::destroy(&rewrite->moved);
            core::destroy(&rewrite->first_moved);
        }

        // A rewrite that changes nothing.
        static bool _start_rewrite(const function_t *function, _rewrite_t *rewrite)
        {
            bool kept = core::resize(&rewrite->becomes, function->values.count) && _fill(&rewrite->dropped, function->values.count, uint8_t{0}) &&
                        _fill(&rewrite->removed, function->instructions.count, uint8_t{0}) && _fill(&rewrite->taken, function->instructions.count, UINT32_MAX) &&
                        _fill(&rewrite->unreached, function->blocks.count, uint8_t{0}) && _fill(&rewrite->appended, function->blocks.count, NO_BLOCK) &&
                        core::resize(&rewrite->into, function->regions.count) && core::resize(&rewrite->stands, function->slots.count) && core::resize(&rewrite->turned, function->instructions.count) &&
                        _fill(&rewrite->elements, function->slots.count, uint8_t{0});
            for (uint32_t instruction = 0; instruction < function->instructions.count && kept; instruction++)
            {
                rewrite->turned.data[instruction] = {.opcode = function->instructions.data[instruction].opcode, .immediate = function->instructions.data[instruction].immediate};
            }
            for (uint32_t value = 0; value < function->values.count && kept; value++)
            {
                rewrite->becomes.data[value] = {.value = value, .constant = false, .bits = 0};
            }
            for (uint32_t region = 0; region < function->regions.count && kept; region++)
            {
                rewrite->into.data[region] = region;
            }
            for (uint32_t slot = 0; slot < function->slots.count && kept; slot++)
            {
                rewrite->stands.data[slot] = slot;
            }
            core::clear(&rewrite->places);
            core::clear(&rewrite->steps);
            core::clear(&rewrite->given);
            core::clear(&rewrite->passed);
            core::clear(&rewrite->moved);
            return kept;
        }

        // Whether a rewrite leaves its function other than it found it.
        static bool _changes(const function_t *function, const _rewrite_t *rewrite)
        {
            bool changes = false;
            for (uint32_t value = 0; value < function->values.count && !changes; value++)
            {
                changes = rewrite->dropped.data[value] != 0 || rewrite->becomes.data[value].value != value || rewrite->becomes.data[value].constant;
            }
            for (uint32_t instruction = 0; instruction < function->instructions.count && !changes; instruction++)
            {
                changes = rewrite->removed.data[instruction] != 0 || rewrite->taken.data[instruction] != UINT32_MAX || rewrite->turned.data[instruction].opcode != function->instructions.data[instruction].opcode ||
                          rewrite->turned.data[instruction].immediate != function->instructions.data[instruction].immediate;
            }
            for (uint32_t block = 0; block < function->blocks.count && !changes; block++)
            {
                changes = rewrite->unreached.data[block] != 0 || rewrite->appended.data[block] != NO_BLOCK;
            }
            for (uint32_t region = 0; region < function->regions.count && !changes; region++)
            {
                changes = rewrite->into.data[region] != region;
            }
            return changes;
        }

        // A terminator's edges after the rewrite: the one it jumps along, or all of them.
        static uint32_t _edge_count(const _rewrite_t *rewrite, const instruction_t &row, uint32_t terminator)
        {
            return rewrite->taken.data[terminator] != UINT32_MAX ? 1 : row.edge_count;
        }

        static uint32_t _edge_at(const _rewrite_t *rewrite, const instruction_t &row, uint32_t terminator, uint32_t index)
        {
            return row.first_edge + (rewrite->taken.data[terminator] != UINT32_MAX ? rewrite->taken.data[terminator] : index);
        }

        // ---- the rebuild --------------------------------------------------------------------------------------------

        enum class _resolved_t : uint8_t
        {
            no = 0,
            resolving,
            yes,
        };

        struct _rebuild_t
        {
            const function_t *old;
            const _rewrite_t *rewrite;
            function_t made;
            core::array_t<_becomes_t> resolved; // each old value's end: a value that stands for itself, or a constant
            core::array_t<uint8_t> state;       // _resolved_t
            core::array_t<uint32_t> stack;
            core::array_t<uint8_t> merged;  // each old block: merged into the end of another
            core::array_t<uint32_t> last;   // each block heading a merge: its last block, whose terminator ends it
            core::array_t<uint32_t> order;  // the kept blocks that head their merges, in reverse postorder
            core::array_t<uint32_t> block;  // each old block's new one: its merge's head's, or NO_BLOCK
            core::array_t<uint32_t> region; // each old region's new one: its own, or the one it is dissolved into
            core::array_t<uint32_t> value;  // each old parameter's and result's new value; 0 for none
            core::array_t<uint8_t> visited;
            function_t spare; // the body that the last rebuild left, whose memory the next one takes
        };

        static void _destroy(_rebuild_t *rebuild)
        {
            core::destroy(&rebuild->resolved);
            core::destroy(&rebuild->state);
            core::destroy(&rebuild->stack);
            core::destroy(&rebuild->merged);
            core::destroy(&rebuild->last);
            core::destroy(&rebuild->order);
            core::destroy(&rebuild->block);
            core::destroy(&rebuild->region);
            core::destroy(&rebuild->value);
            core::destroy(&rebuild->visited);
            _destroy_body(&rebuild->spare);
        }

        // `to` is all that it was, with the body of `from`.
        static void _take_body(function_t *to, const function_t &from)
        {
            to->values = from.values;
            to->blocks = from.blocks;
            to->instructions = from.instructions;
            to->operands = from.operands;
            to->edges = from.edges;
            to->arguments = from.arguments;
            to->regions = from.regions;
            to->slots = from.slots;
            to->accesses = from.accesses;
            to->path = from.path;
            to->inlined = from.inlined;
            to->_constants = from._constants;
        }

        static void _clear_body(function_t *function)
        {
            core::clear(&function->values);
            core::clear(&function->blocks);
            core::clear(&function->instructions);
            core::clear(&function->operands);
            core::clear(&function->edges);
            core::clear(&function->arguments);
            core::clear(&function->regions);
            core::clear(&function->slots);
            core::clear(&function->accesses);
            core::clear(&function->path);
            core::clear(&function->inlined);
            core::clear(&function->_constants);
        }

        // Each value's end, through what each replacement is replaced by. A pass replaces a value only by one whose
        // definition dominates it, so no chain returns to where it began; one that did would end at its first repeat.
        static bool _resolve(_rebuild_t *rebuild)
        {
            const function_t *old = rebuild->old;
            const uint32_t values = old->values.count + rebuild->rewrite->given.count;
            if (!core::resize(&rebuild->resolved, values) || !_fill(&rebuild->state, values, static_cast<uint8_t>(_resolved_t::no)))
            {
                return false;
            }
            uint8_t *state = rebuild->state.data;
            for (uint32_t value = 0; value < values; value++)
            {
                core::clear(&rebuild->stack);
                uint32_t at = value;
                _becomes_t end = {};
                while (true)
                {
                    if (state[at] == static_cast<uint8_t>(_resolved_t::yes))
                    {
                        end = rebuild->resolved.data[at];
                        break;
                    }
                    const _becomes_t &becomes = rebuild->rewrite->becomes.data[at];
                    if (at < old->values.count && old->values.data[at].kind == value_kind_t::constant)
                    {
                        end = {.value = at, .constant = true, .bits = old->values.data[at].bits};
                        break;
                    }
                    if (becomes.constant)
                    {
                        end = {.value = at, .constant = true, .bits = becomes.bits};
                        break;
                    }
                    if (becomes.value == at || state[at] == static_cast<uint8_t>(_resolved_t::resolving))
                    {
                        end = {.value = at, .constant = false, .bits = 0};
                        break;
                    }
                    state[at] = static_cast<uint8_t>(_resolved_t::resolving);
                    if (!core::push(&rebuild->stack, at))
                    {
                        return false;
                    }
                    at = becomes.value;
                }
                rebuild->resolved.data[at] = state[at] == static_cast<uint8_t>(_resolved_t::yes) ? rebuild->resolved.data[at] : end;
                state[at] = static_cast<uint8_t>(_resolved_t::yes);
                for (uint32_t index = 0; index < rebuild->stack.count; index++)
                {
                    rebuild->resolved.data[rebuild->stack.data[index]] = end;
                    state[rebuild->stack.data[index]] = static_cast<uint8_t>(_resolved_t::yes);
                }
            }
            return true;
        }

        // The blocks that head merges, in reverse postorder from the entry: a depth-first walk that takes a
        // terminator's edges last to first, so a block's successors come in its edges' order.
        static bool _order(_rebuild_t *rebuild)
        {
            const function_t *old = rebuild->old;
            const _rewrite_t *rewrite = rebuild->rewrite;
            uint32_t blocks = old->blocks.count;
            if (!_fill(&rebuild->merged, blocks, uint8_t{0}) || !_fill(&rebuild->last, blocks, NO_BLOCK) || !_fill(&rebuild->visited, blocks, uint8_t{0}) || !_fill(&rebuild->block, blocks, NO_BLOCK))
            {
                return false;
            }
            for (uint32_t block = 0; block < blocks; block++)
            {
                if (rewrite->appended.data[block] != NO_BLOCK)
                {
                    rebuild->merged.data[rewrite->appended.data[block]] = 1;
                }
            }
            // Each merge's last block, each block walked once, in the one merge it is in.
            for (uint32_t head = 0; head < blocks; head++)
            {
                uint32_t last = head;
                while (!rebuild->merged.data[head] && rewrite->appended.data[last] != NO_BLOCK)
                {
                    last = rewrite->appended.data[last];
                }
                rebuild->last.data[head] = rebuild->merged.data[head] ? NO_BLOCK : last;
            }
            core::array_t<uint32_t> *postorder = &rebuild->order;
            core::clear(postorder);
            core::clear(&rebuild->stack);
            if (!core::push(&rebuild->stack, 0u) || !core::push(&rebuild->stack, 0u))
            {
                return false;
            }
            rebuild->visited.data[0] = 1;
            while (rebuild->stack.count > 0)
            {
                uint32_t head = rebuild->stack.data[rebuild->stack.count - 2];
                uint32_t next = rebuild->stack.data[rebuild->stack.count - 1];
                uint32_t terminator = _terminator(old, rebuild->last.data[head]);
                const instruction_t &row = old->instructions.data[terminator];
                uint32_t count = _edge_count(rewrite, row, terminator);
                if (next >= count)
                {
                    rebuild->stack.count -= 2;
                    if (!core::push(postorder, head))
                    {
                        return false;
                    }
                    continue;
                }
                rebuild->stack.data[rebuild->stack.count - 1]++;
                uint32_t target = old->edges.data[_edge_at(rewrite, row, terminator, count - 1 - next)].target;
                if (rebuild->visited.data[target] || rebuild->merged.data[target] || rewrite->unreached.data[target])
                {
                    continue;
                }
                rebuild->visited.data[target] = 1;
                if (!core::push(&rebuild->stack, target) || !core::push(&rebuild->stack, 0u))
                {
                    return false;
                }
            }
            for (uint32_t low = 0, high = postorder->count; low + 1 < high; low++, high--)
            {
                uint32_t kept = postorder->data[low];
                postorder->data[low] = postorder->data[high - 1];
                postorder->data[high - 1] = kept;
            }
            for (uint32_t position = 0; position < postorder->count; position++)
            {
                for (uint32_t block = postorder->data[position]; block != NO_BLOCK; block = rewrite->appended.data[block])
                {
                    rebuild->block.data[block] = position;
                }
            }
            return true;
        }

        // Whether an instruction of a merge's block is kept: not removed, and not the terminator of a block another is
        // merged into.
        static bool _kept(const _rebuild_t *rebuild, uint32_t block, uint32_t instruction)
        {
            return !rebuild->rewrite->removed.data[instruction] && !(rebuild->rewrite->appended.data[block] != NO_BLOCK && instruction == _terminator(rebuild->old, block));
        }

        // The rows of a block of the old function, as the new one has them: those moved to its start, then its own.
        static uint32_t _moved_to(const _rewrite_t *rewrite, uint32_t block)
        {
            return rewrite->moved.count == 0 ? 0 : rewrite->first_moved.data[block + 1] - rewrite->first_moved.data[block];
        }

        static uint32_t _rows_in(const _rebuild_t *rebuild, uint32_t block)
        {
            return _moved_to(rebuild->rewrite, block) + rebuild->old->blocks.data[block].instruction_count;
        }

        // The row at a place among those, or UINT32_MAX for one that isn't kept.
        static uint32_t _row_in(const _rebuild_t *rebuild, uint32_t block, uint32_t place)
        {
            const uint32_t moved = _moved_to(rebuild->rewrite, block);
            if (place < moved)
            {
                return rebuild->rewrite->moved.data[rebuild->rewrite->first_moved.data[block] + place];
            }
            const uint32_t instruction = rebuild->old->blocks.data[block].first_instruction + place - moved;
            return _kept(rebuild, block, instruction) ? instruction : UINT32_MAX;
        }

        static value_t _constant(_rebuild_t *rebuild, type_t type, uint64_t bits)
        {
            constant_key_t key = {.bits = bits, .type = type._value};
            if (const uint32_t *found = core::find(&rebuild->made._constants, key))
            {
                return {*found};
            }
            uint32_t value = rebuild->made.values.count;
            if (!core::push(&rebuild->made.values, value_row_t{.kind = value_kind_t::constant, .type = type, .owner = 0, .index = 0, .bits = bits}) || !core::insert(&rebuild->made._constants, key, value))
            {
                return {0};
            }
            return {value};
        }

        // An old value as the new function holds it: its end's new value, or its constant, interned at its first use.
        // 0 when the allocator refused, or for a value whose definition went, which the verifier then reports.
        static value_t _new_value(_rebuild_t *rebuild, value_t value)
        {
            const _becomes_t &end = rebuild->resolved.data[value._value];
            if (end.constant)
            {
                const uint32_t own = rebuild->old->values.count;
                return _constant(rebuild, end.value < own ? rebuild->old->values.data[end.value].type : rebuild->rewrite->given.data[end.value - own].type, end.bits);
            }
            return {rebuild->value.data[end.value]};
        }

        static bool _new_values(_rebuild_t *rebuild, const value_t *values, uint32_t count, bool number)
        {
            for (uint32_t index = 0; index < count; index++)
            {
                value_t value = _new_value(rebuild, values[index]);
                if (value._value == 0 && rebuild->resolved.data[values[index]._value].constant)
                {
                    return false;
                }
                if (!number && !core::push(&rebuild->made.operands, value))
                {
                    return false;
                }
            }
            return true;
        }

        // The arguments an edge passes to its target's kept parameters, and to those that it was given.
        static bool _new_arguments(_rebuild_t *rebuild, uint32_t way, bool number, uint32_t *count)
        {
            const function_t *old = rebuild->old;
            const _rewrite_t *rewrite = rebuild->rewrite;
            const edge_t &edge = old->edges.data[way];
            const block_t &target = old->blocks.data[edge.target];
            *count = 0;
            for (uint32_t index = 0; index < edge.argument_count; index++)
            {
                if (rebuild->rewrite->dropped.data[target.first_parameter + index])
                {
                    continue;
                }
                value_t value = _new_value(rebuild, old->arguments.data[edge.first_argument + index]);
                if (value._value == 0 && rebuild->resolved.data[old->arguments.data[edge.first_argument + index]._value].constant)
                {
                    return false;
                }
                if (!number && !core::push(&rebuild->made.arguments, value))
                {
                    return false;
                }
                (*count)++;
            }
            for (uint32_t given = rewrite->given.count == 0 ? 0 : rewrite->first_given.data[edge.target]; rewrite->given.count > 0 && given < rewrite->first_given.data[edge.target + 1]; given++)
            {
                if (rewrite->dropped.data[old->values.count + given])
                {
                    continue;
                }
                const _becomes_t &passed = rewrite->passed.data[rewrite->first_passed.data[way] + given - rewrite->first_given.data[edge.target]];
                const value_t value = passed.constant ? _constant(rebuild, rewrite->given.data[given].type, passed.bits) : _new_value(rebuild, {passed.value});
                if ((value._value == 0 && (passed.constant || rebuild->resolved.data[passed.value].constant)) || (!number && !core::push(&rebuild->made.arguments, value)))
                {
                    return false;
                }
                (*count)++;
            }
            return true;
        }

        // The first walk, in the new order: each kept parameter and result its new value, and each constant at its
        // first use, so the second walk finds every value its uses name.
        static bool _number(_rebuild_t *rebuild)
        {
            const function_t *old = rebuild->old;
            const _rewrite_t *rewrite = rebuild->rewrite;
            if (!_fill(&rebuild->value, old->values.count + rewrite->given.count, 0u) || !core::push(&rebuild->made.values, value_row_t{}))
            {
                return false;
            }
            uint32_t instructions = 0;
            for (uint32_t position = 0; position < rebuild->order.count; position++)
            {
                uint32_t head = rebuild->order.data[position];
                const block_t &row = old->blocks.data[head];
                uint32_t parameters = 0;
                for (uint32_t index = 0; index < row.parameter_count; index++)
                {
                    uint32_t parameter = row.first_parameter + index;
                    if (rewrite->dropped.data[parameter])
                    {
                        continue;
                    }
                    rebuild->value.data[parameter] = rebuild->made.values.count;
                    if (!core::push(&rebuild->made.values, value_row_t{.kind = value_kind_t::parameter, .type = old->values.data[parameter].type, .owner = position, .index = parameters++, .bits = 0}))
                    {
                        return false;
                    }
                }
                for (uint32_t given = rewrite->given.count == 0 ? 0 : rewrite->first_given.data[head]; rewrite->given.count > 0 && given < rewrite->first_given.data[head + 1]; given++)
                {
                    if (rewrite->dropped.data[old->values.count + given])
                    {
                        continue;
                    }
                    rebuild->value.data[old->values.count + given] = rebuild->made.values.count;
                    if (!core::push(&rebuild->made.values, value_row_t{.kind = value_kind_t::parameter, .type = rewrite->given.data[given].type, .owner = position, .index = parameters++, .bits = 0}))
                    {
                        return false;
                    }
                }
                for (uint32_t block = head; block != NO_BLOCK; block = rewrite->appended.data[block])
                {
                    for (uint32_t place = 0; place < _rows_in(rebuild, block); place++)
                    {
                        const uint32_t instruction = _row_in(rebuild, block, place);
                        if (instruction == UINT32_MAX)
                        {
                            continue;
                        }
                        const instruction_t &kept = old->instructions.data[instruction];
                        if (rewrite->taken.data[instruction] == UINT32_MAX && !_new_values(rebuild, old->operands.data + kept.first_operand, kept.operand_count, true))
                        {
                            return false;
                        }
                        for (uint32_t index = 0; index < kept.result_count; index++)
                        {
                            uint32_t result = kept.first_result + index;
                            rebuild->value.data[result] = rebuild->made.values.count;
                            if (!core::push(&rebuild->made.values, value_row_t{.kind = value_kind_t::result, .type = old->values.data[result].type, .owner = instructions, .index = index, .bits = 0}))
                            {
                                return false;
                            }
                        }
                        uint32_t edges = is_terminator(kept.opcode) ? _edge_count(rewrite, kept, instruction) : 0;
                        for (uint32_t edge = 0; edge < edges; edge++)
                        {
                            uint32_t count = 0;
                            if (!_new_arguments(rebuild, _edge_at(rewrite, kept, instruction, edge), true, &count))
                            {
                                return false;
                            }
                        }
                        instructions++;
                    }
                }
            }
            return true;
        }

        static uint32_t _new_block(const _rebuild_t *rebuild, uint32_t block)
        {
            return block == NO_BLOCK ? NO_BLOCK : rebuild->block.data[block];
        }

        // The second walk: the blocks, instructions, operands, edges and arguments, then the regions kept.
        static bool _emit(_rebuild_t *rebuild)
        {
            const function_t *old = rebuild->old;
            const _rewrite_t *rewrite = rebuild->rewrite;
            function_t *made = &rebuild->made;
            for (uint32_t position = 0; position < rebuild->order.count; position++)
            {
                uint32_t head = rebuild->order.data[position];
                const block_t &row = old->blocks.data[head];
                block_t block = {.first_parameter = 0, .parameter_count = 0, .first_instruction = made->instructions.count, .instruction_count = 0, .region = 0, .flags = 0};
                for (uint32_t index = 0; index < row.parameter_count; index++)
                {
                    uint32_t parameter = row.first_parameter + index;
                    if (!rewrite->dropped.data[parameter])
                    {
                        block.first_parameter = block.parameter_count == 0 ? rebuild->value.data[parameter] : block.first_parameter;
                        block.parameter_count++;
                    }
                }
                for (uint32_t given = rewrite->given.count == 0 ? 0 : rewrite->first_given.data[head]; rewrite->given.count > 0 && given < rewrite->first_given.data[head + 1]; given++)
                {
                    if (!rewrite->dropped.data[old->values.count + given])
                    {
                        block.first_parameter = block.parameter_count == 0 ? rebuild->value.data[old->values.count + given] : block.first_parameter;
                        block.parameter_count++;
                    }
                }
                uint32_t last = rebuild->last.data[head];
                block.region = rebuild->region.data[row.region];
                block.flags = (row.flags & BLOCK_CLEANUP) | (old->blocks.data[last].flags & BLOCK_DISPATCH);
                for (uint32_t held = head; held != NO_BLOCK; held = rewrite->appended.data[held])
                {
                    for (uint32_t place = 0; place < _rows_in(rebuild, held); place++)
                    {
                        const uint32_t instruction = _row_in(rebuild, held, place);
                        if (instruction == UINT32_MAX)
                        {
                            continue;
                        }
                        const instruction_t &kept = old->instructions.data[instruction];
                        bool folded = rewrite->taken.data[instruction] != UINT32_MAX;
                        instruction_t emitted = {
                            .opcode = folded ? opcode_t::jump : rewrite->turned.data[instruction].opcode,
                            .block = position,
                            .first_operand = made->operands.count,
                            .operand_count = folded ? 0 : kept.operand_count,
                            .first_result = kept.result_count > 0 ? rebuild->value.data[kept.first_result] : 0,
                            .result_count = kept.result_count,
                            .first_edge = made->edges.count,
                            .edge_count = 0,
                            .immediate = folded ? 0 : rewrite->turned.data[instruction].immediate,
                            .range = kept.range,
                            .first_access = made->accesses.count,
                            .access_count = folded ? 0 : kept.access_count,
                            .specifier = folded ? 0 : kept.specifier,
                            .inlined = kept.inlined,
                        };
                        // Its slot accesses, each with its path: slots are the function's, kept whole (005/01 R3).
                        for (uint32_t index = 0; index < emitted.access_count; index++)
                        {
                            const access_t access = _place_of(old, rewrite, kept.first_access + index);
                            if (!core::push(&made->accesses, access_t{.slot = access.slot, .first_index = made->path.count, .index_count = access.index_count}))
                            {
                                return false;
                            }
                            for (uint32_t at = 0; at < access.index_count; at++)
                            {
                                if (!core::push(&made->path, _steps_of(old, rewrite, access).data[at]))
                                {
                                    return false;
                                }
                            }
                        }
                        if (!folded && !_new_values(rebuild, old->operands.data + kept.first_operand, kept.operand_count, false))
                        {
                            return false;
                        }
                        uint32_t edges = is_terminator(kept.opcode) ? _edge_count(rewrite, kept, instruction) : 0;
                        for (uint32_t index = 0; index < edges; index++)
                        {
                            const uint32_t way = _edge_at(rewrite, kept, instruction, index);
                            edge_t made_edge = {.target = _new_block(rebuild, old->edges.data[way].target), .first_argument = made->arguments.count, .argument_count = 0};
                            if (!_new_arguments(rebuild, way, false, &made_edge.argument_count) || !core::push(&made->edges, made_edge))
                            {
                                return false;
                            }
                        }
                        emitted.edge_count = edges;
                        if (!core::push(&made->instructions, emitted))
                        {
                            return false;
                        }
                    }
                }
                block.instruction_count = made->instructions.count - block.first_instruction;
                if (!core::push(&made->blocks, block))
                {
                    return false;
                }
            }
            for (uint32_t region = 0; region < old->regions.count; region++)
            {
                if (rewrite->into.data[region] != region)
                {
                    continue;
                }
                const region_t &row = old->regions.data[region];
                region_t kept = {
                    .kind = row.kind,
                    .parent = rebuild->region.data[row.parent],
                    .header = _new_block(rebuild, row.header),
                    .merge = _new_block(rebuild, row.merge),
                    .body = _new_block(rebuild, row.body),
                    .continue_target = _new_block(rebuild, row.continue_target),
                    .exits = row.exits,
                };
                if (!core::push(&made->regions, kept))
                {
                    return false;
                }
            }
            return true;
        }

        // The function made anew from the rewrite (R9), then swapped in: the old one copied whole, with a body of its
        // own, so it keeps all that the old one is (AQ10). False when an allocator refused, the function as it was.
        static bool _rebuild(function_t *function, const _rewrite_t *rewrite, _rebuild_t *rebuild)
        {
            rebuild->old = function;
            rebuild->rewrite = rewrite;
            rebuild->made = *function;
            _clear_body(&rebuild->spare);
            _take_body(&rebuild->made, rebuild->spare);
            // The regions kept, in their order, so each still comes after its parent; a dissolved one's blocks and
            // children are its kept ancestor's.
            bool kept = core::resize(&rebuild->region, function->regions.count);
            uint32_t regions = 0;
            for (uint32_t region = 0; region < function->regions.count && kept; region++)
            {
                rebuild->region.data[region] = rewrite->into.data[region] == region ? regions++ : rebuild->region.data[rewrite->into.data[region]];
            }
            for (uint32_t slot = 0; slot < function->slots.count && kept; slot++)
            {
                slot_t held = function->slots.data[slot];
                held.kind = rewrite->elements.data[slot] != 0 ? slot_kind_t::element : held.kind;
                kept = core::push(&rebuild->made.slots, held);
            }
            for (uint32_t call = 0; call < function->inlined.count && kept; call++)
            {
                kept = core::push(&rebuild->made.inlined, function->inlined.data[call]);
            }
            kept = kept && _resolve(rebuild) && _order(rebuild) && _number(rebuild) && _emit(rebuild);
            _take_body(&rebuild->spare, kept ? *function : rebuild->made);
            if (kept)
            {
                *function = rebuild->made;
            }
            return kept;
        }

        // ---- constants ----------------------------------------------------------------------------------------------

        enum class _lattice_t : uint8_t
        {
            unknown = 0,
            constant,
            varying,
        };

        struct _constants_t
        {
            const function_t *function;
            _graph_t graph;
            _argument_uses_t arguments;
            core::array_t<uint32_t> first_use; // each value's first in `uses`, and one entry past the last
            core::array_t<uint32_t> uses;      // the instructions it is an operand of
            core::array_t<uint8_t> state;      // each value's _lattice_t
            core::array_t<uint64_t> bits;      // a constant's
            core::array_t<uint8_t> executable_edge;
            core::array_t<uint8_t> executable_block;
            core::array_t<uint32_t> blocks; // blocks newly executable
            core::array_t<uint32_t> values; // values newly lowered
            bool refused;
        };

        static void _destroy(_constants_t *pass)
        {
            _destroy(&pass->graph);
            _destroy(&pass->arguments);
            core::destroy(&pass->first_use);
            core::destroy(&pass->uses);
            core::destroy(&pass->state);
            core::destroy(&pass->bits);
            core::destroy(&pass->executable_edge);
            core::destroy(&pass->executable_block);
            core::destroy(&pass->blocks);
            core::destroy(&pass->values);
        }

        static bool _read_operand_uses(_constants_t *pass)
        {
            const function_t *function = pass->function;
            uint32_t values = function->values.count;
            if (!_fill(&pass->first_use, values + 1, 0u))
            {
                return false;
            }
            for (uint32_t block = 0; block < function->blocks.count; block++)
            {
                const block_t &row = function->blocks.data[block];
                for (uint32_t instruction = row.first_instruction; instruction < row.first_instruction + row.instruction_count; instruction++)
                {
                    const instruction_t &held = function->instructions.data[instruction];
                    for (uint32_t operand = held.first_operand; operand < held.first_operand + held.operand_count; operand++)
                    {
                        pass->first_use.data[function->operands.data[operand]._value + 1]++;
                    }
                }
            }
            for (uint32_t value = 0; value < values; value++)
            {
                pass->first_use.data[value + 1] += pass->first_use.data[value];
            }
            core::array_t<uint32_t> placed = {.allocator = pass->first_use.allocator};
            bool kept = _fill(&pass->uses, pass->first_use.data[values], 0u) && _fill(&placed, values, 0u);
            for (uint32_t block = 0; block < function->blocks.count && kept; block++)
            {
                const block_t &row = function->blocks.data[block];
                for (uint32_t instruction = row.first_instruction; instruction < row.first_instruction + row.instruction_count; instruction++)
                {
                    const instruction_t &held = function->instructions.data[instruction];
                    for (uint32_t operand = held.first_operand; operand < held.first_operand + held.operand_count; operand++)
                    {
                        uint32_t value = function->operands.data[operand]._value;
                        pass->uses.data[pass->first_use.data[value] + placed.data[value]++] = instruction;
                    }
                }
            }
            core::destroy(&placed);
            return kept;
        }

        // Lowers a value to `state` from what it holds, if that is lower: unknown, then a constant, then varying.
        static void _lower(_constants_t *pass, uint32_t value, _lattice_t state, uint64_t bits)
        {
            uint8_t *current = pass->state.data + value;
            if (state == _lattice_t::unknown || *current == static_cast<uint8_t>(_lattice_t::varying))
            {
                return;
            }
            if (state == _lattice_t::constant && *current == static_cast<uint8_t>(_lattice_t::constant) && pass->bits.data[value] == bits)
            {
                return;
            }
            if (state == _lattice_t::constant && *current == static_cast<uint8_t>(_lattice_t::unknown))
            {
                *current = static_cast<uint8_t>(_lattice_t::constant);
                pass->bits.data[value] = bits;
            }
            else
            {
                *current = static_cast<uint8_t>(_lattice_t::varying);
            }
            pass->refused = pass->refused || !core::push(&pass->values, value);
        }

        static _lattice_t _state(const _constants_t *pass, value_t value)
        {
            return static_cast<_lattice_t>(pass->state.data[value._value]);
        }

        // An edge newly executable: its target's parameters meet its arguments, and its target is executable.
        static void _mark(_constants_t *pass, uint32_t edge)
        {
            if (pass->executable_edge.data[edge])
            {
                return;
            }
            pass->executable_edge.data[edge] = 1;
            const function_t *function = pass->function;
            const edge_t &row = function->edges.data[edge];
            const block_t &target = function->blocks.data[row.target];
            for (uint32_t index = 0; index < row.argument_count; index++)
            {
                value_t argument = function->arguments.data[row.first_argument + index];
                _lower(pass, target.first_parameter + index, _state(pass, argument), pass->bits.data[argument._value]);
            }
            if (!pass->executable_block.data[row.target])
            {
                pass->executable_block.data[row.target] = 1;
                pass->refused = pass->refused || !core::push(&pass->blocks, row.target);
            }
        }

        // An operation's result from its operands' states: varying if any is, unknown if any is, and otherwise what
        // core's evaluator computes, varying when it reports a trap (03: an operation that would trap runs, and traps).
        // An overflow or fit test's is whether its operation traps (005/04 R7).
        static void _fold(_constants_t *pass, const instruction_t &row)
        {
            const function_t *function = pass->function;
            const operation_info_t &info = operation_info(row.opcode);
            bool tested = info.form == form_t::overflow || info.form == form_t::fits;
            if ((!info.evaluated && !tested) || row.result_count != 1 || row.operand_count > 3)
            {
                for (uint32_t index = 0; index < row.result_count; index++)
                {
                    _lower(pass, row.first_result + index, _lattice_t::varying, 0);
                }
                return;
            }
            const value_t *operands = function->operands.data + row.first_operand;
            uint64_t bits[3] = {};
            bool unknown = false;
            for (uint32_t index = 0; index < row.operand_count; index++)
            {
                _lattice_t state = _state(pass, operands[index]);
                if (state == _lattice_t::varying)
                {
                    _lower(pass, row.first_result, _lattice_t::varying, 0);
                    return;
                }
                unknown = unknown || state == _lattice_t::unknown;
                bits[index] = pass->bits.data[operands[index]._value];
            }
            if (unknown)
            {
                return;
            }
            // The kinds as core's evaluator takes them: a shift's count's own, and a conversion's to and from.
            type_t first = function->values.data[operands[0]._value].type;
            core::scalar_kind_t kind = scalar_kind(first);
            core::scalar_kind_t other = kind;
            if (info.form == form_t::shift)
            {
                other = scalar_kind(function->values.data[operands[1]._value].type);
            }
            else if (info.form == form_t::conversion)
            {
                kind = scalar_kind(function->values.data[row.first_result].type);
                other = scalar_kind(first);
            }
            else if (info.form == form_t::fits)
            {
                kind = scalar_kind(type_t{row.immediate});
                other = scalar_kind(first);
            }
            uint64_t result = 0;
            core::scalar_trap_t trap = core::evaluate(tested ? tested_operation(row.opcode) : info.evaluation, kind, other, {.data = bits, .count = row.operand_count}, &result);
            if (tested)
            {
                _lower(pass, row.first_result, _lattice_t::constant, (trap != core::scalar_trap_t::none) == (info.form == form_t::overflow) ? 1 : 0);
                return;
            }
            if (trap != core::scalar_trap_t::none)
            {
                _lower(pass, row.first_result, _lattice_t::varying, 0);
                return;
            }
            _lower(pass, row.first_result, _lattice_t::constant, result);
        }

        // An instruction of an executable block, again whenever an operand is lowered.
        static void _visit(_constants_t *pass, uint32_t instruction)
        {
            const function_t *function = pass->function;
            const instruction_t &row = function->instructions.data[instruction];
            const value_t *operands = function->operands.data + row.first_operand;
            switch (operation_info(row.opcode).form)
            {
            case form_t::jump:
                _mark(pass, row.first_edge);
                return;
            case form_t::branch:
            {
                _lattice_t state = _state(pass, operands[0]);
                if (state == _lattice_t::constant)
                {
                    _mark(pass, row.first_edge + (pass->bits.data[operands[0]._value] != 0 ? 0 : 1));
                }
                else if (state == _lattice_t::varying)
                {
                    _mark(pass, row.first_edge);
                    _mark(pass, row.first_edge + 1);
                }
                return;
            }
            case form_t::switch_branch:
            {
                _lattice_t state = _state(pass, operands[0]);
                if (state == _lattice_t::constant)
                {
                    // The edge of the first case equal to the selector, or else the last.
                    uint32_t taken = row.edge_count - 1;
                    for (uint32_t index = 1; index < row.operand_count && taken == row.edge_count - 1; index++)
                    {
                        taken = function->values.data[operands[index]._value].bits == pass->bits.data[operands[0]._value] ? index - 1 : taken;
                    }
                    _mark(pass, row.first_edge + taken);
                }
                else if (state == _lattice_t::varying)
                {
                    for (uint32_t edge = 0; edge < row.edge_count; edge++)
                    {
                        _mark(pass, row.first_edge + edge);
                    }
                }
                return;
            }
            case form_t::return_values:
            case form_t::trap:
            case form_t::trap_message:
            case form_t::step:
                return;
            default:
                _fold(pass, row);
                return;
            }
        }

        static bool _constants(const function_t *function, _rewrite_t *rewrite)
        {
            const allocator_t *allocator = rewrite->becomes.allocator;
            _constants_t pass = {
                .function = function,
                .graph = {.owner = {.allocator = allocator}, .first_incoming = {.allocator = allocator}, .incoming = {.allocator = allocator}},
                .arguments = {.first_use = {.allocator = allocator}, .uses = {.allocator = allocator}, .edge = {.allocator = allocator}},
                .first_use = {.allocator = allocator},
                .uses = {.allocator = allocator},
                .state = {.allocator = allocator},
                .bits = {.allocator = allocator},
                .executable_edge = {.allocator = allocator},
                .executable_block = {.allocator = allocator},
                .blocks = {.allocator = allocator},
                .values = {.allocator = allocator},
                .refused = false,
            };
            uint32_t values = function->values.count;
            bool kept = _read_graph(function, &pass.graph) && _read_argument_uses(function, &pass.graph, &pass.arguments) && _read_operand_uses(&pass) &&
                        _fill(&pass.state, values, static_cast<uint8_t>(_lattice_t::unknown)) && _fill(&pass.bits, values, uint64_t{0}) &&
                        _fill(&pass.executable_edge, function->edges.count, uint8_t{0}) && _fill(&pass.executable_block, function->blocks.count, uint8_t{0});
            for (uint32_t value = 1; value < values && kept; value++)
            {
                const value_row_t &row = function->values.data[value];
                if (row.kind == value_kind_t::constant)
                {
                    pass.state.data[value] = static_cast<uint8_t>(_lattice_t::constant);
                    pass.bits.data[value] = row.bits;
                }
            }
            // The entry runs, with the function's parameters, which any call may pass.
            if (kept)
            {
                const block_t &entry = function->blocks.data[0];
                for (uint32_t index = 0; index < entry.parameter_count; index++)
                {
                    pass.state.data[entry.first_parameter + index] = static_cast<uint8_t>(_lattice_t::varying);
                }
                pass.executable_block.data[0] = 1;
                kept = core::push(&pass.blocks, 0u);
            }
            while (kept && !pass.refused && (pass.values.count > 0 || pass.blocks.count > 0))
            {
                if (pass.values.count > 0)
                {
                    uint32_t value = pass.values.data[--pass.values.count];
                    for (uint32_t use = pass.first_use.data[value]; use < pass.first_use.data[value + 1]; use++)
                    {
                        uint32_t instruction = pass.uses.data[use];
                        if (pass.executable_block.data[function->instructions.data[instruction].block])
                        {
                            _visit(&pass, instruction);
                        }
                    }
                    for (uint32_t use = pass.arguments.first_use.data[value]; use < pass.arguments.first_use.data[value + 1]; use++)
                    {
                        uint32_t argument = pass.arguments.uses.data[use];
                        if (pass.executable_edge.data[pass.arguments.edge.data[argument]])
                        {
                            _lower(&pass, _parameter_of(function, &pass.arguments, argument), _state(&pass, value_t{value}), pass.bits.data[value]);
                        }
                    }
                    continue;
                }
                const block_t &row = function->blocks.data[pass.blocks.data[--pass.blocks.count]];
                for (uint32_t instruction = row.first_instruction; instruction < row.first_instruction + row.instruction_count; instruction++)
                {
                    _visit(&pass, instruction);
                }
            }
            kept = kept && !pass.refused;
            // Every parameter and result found constant becomes its constant, and an instruction whose results all
            // are goes: its operands are those constants wherever it runs, and the evaluator found it does not trap on
            // them.
            for (uint32_t value = 1; value < values && kept; value++)
            {
                const value_row_t &row = function->values.data[value];
                if (row.kind != value_kind_t::constant && pass.state.data[value] == static_cast<uint8_t>(_lattice_t::constant))
                {
                    rewrite->becomes.data[value] = {.value = value, .constant = true, .bits = pass.bits.data[value]};
                }
            }
            for (uint32_t instruction = 0; instruction < function->instructions.count && kept; instruction++)
            {
                const instruction_t &row = function->instructions.data[instruction];
                bool folded = row.result_count > 0;
                for (uint32_t index = 0; index < row.result_count && folded; index++)
                {
                    folded = pass.state.data[row.first_result + index] == static_cast<uint8_t>(_lattice_t::constant);
                }
                rewrite->removed.data[instruction] = folded ? 1 : 0;
            }
            _destroy(&pass);
            return kept;
        }

        // ---- control flow -------------------------------------------------------------------------------------------

        struct _control_flow_t
        {
            core::array_t<uint8_t> reached;
            core::array_t<uint32_t> stack;
            core::array_t<uint32_t> incoming; // each block's edges from reached blocks after folding
            core::array_t<uint32_t> single;   // its one such edge, when it has one
            core::array_t<uint32_t> from;     // and that edge's block
            core::array_t<uint8_t> special;   // a kept region's header, body entry, continue target or merge
        };

        static void _destroy(_control_flow_t *pass)
        {
            core::destroy(&pass->reached);
            core::destroy(&pass->stack);
            core::destroy(&pass->incoming);
            core::destroy(&pass->single);
            core::destroy(&pass->from);
            core::destroy(&pass->special);
        }

        static bool _is_constant(const function_t *function, value_t value)
        {
            return function->values.data[value._value].kind == value_kind_t::constant;
        }

        static bool _control_flow(const function_t *function, _rewrite_t *rewrite)
        {
            const allocator_t *allocator = rewrite->becomes.allocator;
            _control_flow_t pass = {
                .reached = {.allocator = allocator},
                .stack = {.allocator = allocator},
                .incoming = {.allocator = allocator},
                .single = {.allocator = allocator},
                .from = {.allocator = allocator},
                .special = {.allocator = allocator},
            };
            uint32_t blocks = function->blocks.count;
            // A branch or switch on a constant becomes a jump along the edge it takes.
            for (uint32_t block = 0; block < blocks; block++)
            {
                uint32_t terminator = _terminator(function, block);
                const instruction_t &row = function->instructions.data[terminator];
                const value_t *operands = function->operands.data + row.first_operand;
                if (row.opcode == opcode_t::branch && _is_constant(function, operands[0]))
                {
                    rewrite->taken.data[terminator] = function->values.data[operands[0]._value].bits != 0 ? 0 : 1;
                }
                else if (row.opcode == opcode_t::switch_branch && _is_constant(function, operands[0]))
                {
                    uint32_t taken = row.edge_count - 1;
                    for (uint32_t index = 1; index < row.operand_count && taken == row.edge_count - 1; index++)
                    {
                        taken = function->values.data[operands[index]._value].bits == function->values.data[operands[0]._value].bits ? index - 1 : taken;
                    }
                    rewrite->taken.data[terminator] = taken;
                }
            }
            // The blocks the entry still reaches; the rest go.
            bool kept = _fill(&pass.reached, blocks, uint8_t{0}) && core::push(&pass.stack, 0u);
            if (kept)
            {
                pass.reached.data[0] = 1;
            }
            while (kept && pass.stack.count > 0)
            {
                uint32_t block = pass.stack.data[--pass.stack.count];
                uint32_t terminator = _terminator(function, block);
                const instruction_t &row = function->instructions.data[terminator];
                for (uint32_t index = 0; index < _edge_count(rewrite, row, terminator) && kept; index++)
                {
                    uint32_t target = function->edges.data[_edge_at(rewrite, row, terminator, index)].target;
                    if (!pass.reached.data[target])
                    {
                        pass.reached.data[target] = 1;
                        kept = core::push(&pass.stack, target);
                    }
                }
            }
            for (uint32_t block = 0; block < blocks && kept; block++)
            {
                rewrite->unreached.data[block] = pass.reached.data[block] ? 0 : 1;
            }
            // The regions, parents first: one whose header went goes; a loop whose body's entry went, and a selection
            // whose header now jumps, are dissolved; each into its nearest kept ancestor.
            for (uint32_t region = 1; region < function->regions.count && kept; region++)
            {
                const region_t &row = function->regions.data[region];
                bool dissolved = !pass.reached.data[row.header];
                if (row.kind == region_kind_t::loop)
                {
                    dissolved = dissolved || !pass.reached.data[row.body];
                }
                else if (row.kind == region_kind_t::selection)
                {
                    uint32_t terminator = _terminator(function, row.header);
                    dissolved = dissolved || rewrite->taken.data[terminator] != UINT32_MAX || function->instructions.data[terminator].opcode == opcode_t::jump;
                }
                rewrite->into.data[region] = dissolved ? rewrite->into.data[row.parent] : region;
            }
            kept = kept && _fill(&pass.incoming, blocks, 0u) && _fill(&pass.single, blocks, UINT32_MAX) && _fill(&pass.from, blocks, NO_BLOCK) && _fill(&pass.special, blocks, uint8_t{0});
            for (uint32_t block = 0; block < blocks && kept; block++)
            {
                if (!pass.reached.data[block])
                {
                    continue;
                }
                uint32_t terminator = _terminator(function, block);
                const instruction_t &row = function->instructions.data[terminator];
                for (uint32_t index = 0; index < _edge_count(rewrite, row, terminator); index++)
                {
                    uint32_t edge = _edge_at(rewrite, row, terminator, index);
                    uint32_t target = function->edges.data[edge].target;
                    pass.incoming.data[target]++;
                    pass.single.data[target] = edge;
                    pass.from.data[target] = block;
                }
            }
            for (uint32_t region = 0; region < function->regions.count && kept; region++)
            {
                if (rewrite->into.data[region] != region)
                {
                    continue;
                }
                const region_t &row = function->regions.data[region];
                const uint32_t marked[4] = {row.header, row.body, row.continue_target, row.merge};
                for (uint32_t index = 0; index < 4; index++)
                {
                    if (marked[index] != NO_BLOCK)
                    {
                        pass.special.data[marked[index]] = 1;
                    }
                }
            }
            // A block of one incoming edge takes its arguments for its parameters, and is merged into its predecessor
            // by R2's rule.
            for (uint32_t block = 1; block < blocks && kept; block++)
            {
                if (!pass.reached.data[block] || pass.incoming.data[block] != 1)
                {
                    continue;
                }
                uint32_t edge = pass.single.data[block];
                const edge_t &row = function->edges.data[edge];
                const block_t &target = function->blocks.data[block];
                for (uint32_t index = 0; index < target.parameter_count; index++)
                {
                    uint32_t parameter = target.first_parameter + index;
                    rewrite->becomes.data[parameter] = {.value = function->arguments.data[row.first_argument + index]._value, .constant = false, .bits = 0};
                    rewrite->dropped.data[parameter] = 1;
                }
                // Merged when the edge is its predecessor's only one, both are in one region, and the block is none of
                // a kept region's header, body entry, continue target or merge. The entry is no block's successor here,
                // so no merge is a cycle.
                uint32_t predecessor = pass.from.data[block];
                uint32_t terminator = _terminator(function, predecessor);
                bool alone = _edge_count(rewrite, function->instructions.data[terminator], terminator) == 1;
                bool together = rewrite->into.data[function->blocks.data[predecessor].region] == rewrite->into.data[target.region];
                if (alone && together && predecessor != block && !pass.special.data[block])
                {
                    rewrite->appended.data[predecessor] = block;
                }
            }
            _destroy(&pass);
            return kept;
        }

        // ---- copies -------------------------------------------------------------------------------------------------

        enum class _copy_t : uint8_t
        {
            unknown = 0,
            one,    // every incoming argument so far is `value`, or the parameter itself
            itself, // it stands for itself
        };

        struct _copies_t
        {
            const function_t *function;
            _graph_t graph;
            _argument_uses_t arguments;
            core::array_t<uint8_t> state; // each value's _copy_t
            core::array_t<uint32_t> value;
            core::array_t<uint32_t> values; // parameters newly lowered
            bool refused;
        };

        static void _destroy(_copies_t *pass)
        {
            _destroy(&pass->graph);
            _destroy(&pass->arguments);
            core::destroy(&pass->state);
            core::destroy(&pass->value);
            core::destroy(&pass->values);
        }

        static bool _is_copy_candidate(const function_t *function, uint32_t value)
        {
            const value_row_t &row = function->values.data[value];
            return row.kind == value_kind_t::parameter && row.owner != 0;
        }

        // What an argument passes, as far as copies go: a parameter's one value, or itself; nothing while unknown.
        static uint32_t _passed(const _copies_t *pass, uint32_t argument)
        {
            if (!_is_copy_candidate(pass->function, argument))
            {
                return argument;
            }
            switch (static_cast<_copy_t>(pass->state.data[argument]))
            {
            case _copy_t::unknown:
                return 0;
            case _copy_t::one:
                return pass->value.data[argument];
            case _copy_t::itself:
                return argument;
            }
            return argument;
        }

        // A parameter meets one more value an edge passes it: the first is its one value, and a second, other one makes
        // it stand for itself. The parameter passed back to itself passes nothing while unknown and its one value
        // after, so it is never another value.
        static void _meet(_copies_t *pass, uint32_t parameter, uint32_t passed)
        {
            uint8_t *state = pass->state.data + parameter;
            if (passed == 0 || *state == static_cast<uint8_t>(_copy_t::itself))
            {
                return;
            }
            if (*state == static_cast<uint8_t>(_copy_t::one) && pass->value.data[parameter] == passed)
            {
                return;
            }
            if (*state == static_cast<uint8_t>(_copy_t::unknown))
            {
                *state = static_cast<uint8_t>(_copy_t::one);
                pass->value.data[parameter] = passed;
            }
            else
            {
                *state = static_cast<uint8_t>(_copy_t::itself);
            }
            pass->refused = pass->refused || !core::push(&pass->values, parameter);
        }

        static bool _copies(const function_t *function, _rewrite_t *rewrite)
        {
            const allocator_t *allocator = rewrite->becomes.allocator;
            _copies_t pass = {
                .function = function,
                .graph = {.owner = {.allocator = allocator}, .first_incoming = {.allocator = allocator}, .incoming = {.allocator = allocator}},
                .arguments = {.first_use = {.allocator = allocator}, .uses = {.allocator = allocator}, .edge = {.allocator = allocator}},
                .state = {.allocator = allocator},
                .value = {.allocator = allocator},
                .values = {.allocator = allocator},
                .refused = false,
            };
            uint32_t values = function->values.count;
            bool kept = _read_graph(function, &pass.graph) && _read_argument_uses(function, &pass.graph, &pass.arguments) && _fill(&pass.state, values, static_cast<uint8_t>(_copy_t::unknown)) &&
                        _fill(&pass.value, values, 0u);
            // The entry's parameters are the function's, which stand for themselves; every edge's arguments meet their
            // parameters once, and then again as what they pass is lowered.
            for (uint32_t argument = 0; argument < function->arguments.count && kept; argument++)
            {
                if (pass.arguments.edge.data[argument] != UINT32_MAX)
                {
                    _meet(&pass, _parameter_of(function, &pass.arguments, argument), _passed(&pass, function->arguments.data[argument]._value));
                }
            }
            while (kept && !pass.refused && pass.values.count > 0)
            {
                uint32_t value = pass.values.data[--pass.values.count];
                for (uint32_t use = pass.arguments.first_use.data[value]; use < pass.arguments.first_use.data[value + 1]; use++)
                {
                    _meet(&pass, _parameter_of(function, &pass.arguments, pass.arguments.uses.data[use]), _passed(&pass, value));
                }
            }
            kept = kept && !pass.refused;
            for (uint32_t value = 1; value < values && kept; value++)
            {
                if (_is_copy_candidate(function, value) && pass.state.data[value] == static_cast<uint8_t>(_copy_t::one))
                {
                    rewrite->becomes.data[value] = {.value = pass.value.data[value], .constant = false, .bits = 0};
                    rewrite->dropped.data[value] = 1;
                }
            }
            _destroy(&pass);
            return kept;
        }

        // ---- dead code ----------------------------------------------------------------------------------------------

        struct _dead_code_t
        {
            const function_t *function;
            _graph_t graph;
            core::array_t<uint8_t> live_value;
            core::array_t<uint8_t> live_instruction;
            core::array_t<uint32_t> makers; // for each access, the `span_make` that goes with its call; UINT32_MAX for none
            core::array_t<uint32_t> values; // values found used
            bool refused;
        };

        static void _destroy(_dead_code_t *pass)
        {
            _destroy(&pass->graph);
            core::destroy(&pass->live_value);
            core::destroy(&pass->live_instruction);
            core::destroy(&pass->makers);
            core::destroy(&pass->values);
        }

        // An instruction is live: each value it uses is, and each span made for it, which it alone consumes.
        static void _live(_dead_code_t *pass, uint32_t instruction)
        {
            const function_t *function = pass->function;
            if (pass->live_instruction.data[instruction])
            {
                return;
            }
            pass->live_instruction.data[instruction] = 1;
            const instruction_t &row = function->instructions.data[instruction];
            for (uint32_t operand = row.first_operand; operand < row.first_operand + row.operand_count; operand++)
            {
                pass->refused = pass->refused || !core::push(&pass->values, function->operands.data[operand]._value);
            }
            for (uint32_t access = row.first_access; access < row.first_access + row.access_count; access++)
            {
                uint32_t maker = pass->makers.data[access];
                if (maker != UINT32_MAX && !pass->live_instruction.data[maker])
                {
                    pass->live_instruction.data[maker] = 1; // which uses no value: its accesses alone
                }
            }
        }

        // Whether a call of a host's function may go where nothing uses what it gives (20 "Effects", plans/007-boundary
        // 02 T1, N2): its function only reads, names no trap, and gives scalars alone. One that names a trap keeps its
        // place among all that may be seen.
        static bool _may_go(const program_t *program, const instruction_t &row)
        {
            if (row.opcode != opcode_t::host_call)
            {
                return false;
            }
            const host_function_t &called = core::at(&program->host_functions, row.immediate);
            bool goes = (called.effect == bytecode::host_effect_t::reads || called.effect == bytecode::host_effect_t::pure) && called.trap_count == 0;
            uint32_t first = called.signature.first_type + called.signature.parameter_count;
            for (uint32_t index = 0; index < called.signature.result_count && goes; index++)
            {
                goes = !is_structure(core::at(&program->types, first + index));
            }
            return goes;
        }

        // The roots of a block: every terminator, and every instruction the table gives an effect, whether or not its
        // results are used. That is every operation that may trap, by its trap kinds, and `step` and `call` (R7), but
        // the calls of a host's that may go, each with the spans made for it alone (AQ718): a call that takes one
        // sliced stays, since the slice may trap. `made` is each slot's last maker, and `goes` whether an instruction
        // may go.
        static void _roots(_dead_code_t *pass, const program_t *program, uint32_t block, core::array_t<uint32_t> *made, core::array_t<uint8_t> *goes)
        {
            const function_t *function = pass->function;
            const block_t &row = function->blocks.data[block];
            for (uint32_t index = row.first_instruction; index < row.first_instruction + row.instruction_count; index++)
            {
                const instruction_t &held = function->instructions.data[index];
                if (held.opcode == opcode_t::span_make || held.opcode == opcode_t::span_slice)
                {
                    made->data[function->accesses.data[held.first_access].slot] = index;
                    continue;
                }
                bool may = _may_go(program, held);
                for (uint32_t access = held.first_access; access < held.first_access + held.access_count && may; access++)
                {
                    uint32_t maker = made->data[function->accesses.data[access].slot];
                    may = maker == UINT32_MAX || function->instructions.data[maker].opcode == opcode_t::span_make;
                }
                for (uint32_t access = held.first_access; access < held.first_access + held.access_count && may; access++)
                {
                    uint32_t maker = made->data[function->accesses.data[access].slot];
                    pass->makers.data[access] = maker;
                    goes->data[maker == UINT32_MAX ? index : maker] = 1;
                }
                goes->data[index] = may ? 1 : 0;
            }
            for (uint32_t index = row.first_instruction; index < row.first_instruction + row.instruction_count; index++)
            {
                opcode_t opcode = function->instructions.data[index].opcode;
                if (goes->data[index] == 0 && (is_terminator(opcode) || has_effect(opcode)))
                {
                    _live(pass, index);
                }
            }
        }

        static bool _dead_code(const program_t *program, const function_t *function, _rewrite_t *rewrite)
        {
            const allocator_t *allocator = rewrite->becomes.allocator;
            _dead_code_t pass = {
                .function = function,
                .graph = {.owner = {.allocator = allocator}, .first_incoming = {.allocator = allocator}, .incoming = {.allocator = allocator}},
                .live_value = {.allocator = allocator},
                .live_instruction = {.allocator = allocator},
                .makers = {.allocator = allocator},
                .values = {.allocator = allocator},
                .refused = false,
            };
            bool kept = _read_graph(function, &pass.graph) && _fill(&pass.live_value, function->values.count, uint8_t{0}) && _fill(&pass.live_instruction, function->instructions.count, uint8_t{0});
            core::array_t<uint32_t> made = {.allocator = allocator};
            core::array_t<uint8_t> goes = {.allocator = allocator};
            kept = kept && _fill(&pass.makers, function->accesses.count, UINT32_MAX) && _fill(&made, function->slots.count, UINT32_MAX) && _fill(&goes, function->instructions.count, uint8_t{0});
            for (uint32_t block = 0; block < function->blocks.count && kept; block++)
            {
                _roots(&pass, program, block, &made, &goes);
            }
            core::destroy(&made);
            core::destroy(&goes);
            // A used result makes its instruction live; a used parameter makes the argument each edge passes it used.
            while (kept && !pass.refused && pass.values.count > 0)
            {
                uint32_t value = pass.values.data[--pass.values.count];
                if (pass.live_value.data[value])
                {
                    continue;
                }
                pass.live_value.data[value] = 1;
                const value_row_t &row = function->values.data[value];
                if (row.kind == value_kind_t::result)
                {
                    _live(&pass, row.owner);
                }
                else if (row.kind == value_kind_t::parameter)
                {
                    for (uint32_t incoming = pass.graph.first_incoming.data[row.owner]; incoming < pass.graph.first_incoming.data[row.owner + 1]; incoming++)
                    {
                        const edge_t &edge = function->edges.data[pass.graph.incoming.data[incoming]];
                        pass.refused = pass.refused || !core::push(&pass.values, function->arguments.data[edge.first_argument + row.index]._value);
                    }
                }
            }
            kept = kept && !pass.refused;
            for (uint32_t instruction = 0; instruction < function->instructions.count && kept; instruction++)
            {
                rewrite->removed.data[instruction] = pass.live_instruction.data[instruction] ? 0 : 1;
            }
            // The entry's parameters are the function's, which its signature keeps.
            for (uint32_t value = 1; value < function->values.count && kept; value++)
            {
                const value_row_t &row = function->values.data[value];
                rewrite->dropped.data[value] = row.kind == value_kind_t::parameter && row.owner != 0 && !pass.live_value.data[value] ? 1 : 0;
            }
            _destroy(&pass);
            return kept;
        }

        // ---- running ------------------------------------------------------------------------------------------------

        static const char *const PASS_NAMES[] = {"constants", "control_flow", "copies", "numbering", "forwarding", "promotion", "dead_code"};
        static_assert(PYCO_SCRIPT_COUNT_OF(PASS_NAMES) == PASS_COUNT, "a name for each pass (AQ470's class)");

        core::string_view_t pass_name(pass_t pass)
        {
            uint32_t index = static_cast<uint32_t>(pass);
            return core::text(index < PASS_COUNT ? PASS_NAMES[index] : "?");
        }

        // What the passes over one function share: the rewrite each leaves, and the rebuild's scratch.
        struct _optimizer_t
        {
            _rewrite_t rewrite;
            _rebuild_t rebuild;
        };

        static void _destroy(_optimizer_t *optimizer)
        {
            _destroy(&optimizer->rewrite);
            _destroy(&optimizer->rebuild);
        }

        static void _begin(_optimizer_t *optimizer, const allocator_t *allocator, uint64_t map_seed)
        {
            optimizer->rewrite = {
                .becomes = {.allocator = allocator},
                .dropped = {.allocator = allocator},
                .removed = {.allocator = allocator},
                .taken = {.allocator = allocator},
                .unreached = {.allocator = allocator},
                .appended = {.allocator = allocator},
                .into = {.allocator = allocator},
                .stands = {.allocator = allocator},
                .turned = {.allocator = allocator},
                .elements = {.allocator = allocator},
                .places = {.allocator = allocator},
                .steps = {.allocator = allocator},
                .given = {.allocator = allocator},
                .first_given = {.allocator = allocator},
                .passed = {.allocator = allocator},
                .moved = {.allocator = allocator},
                .first_moved = {.allocator = allocator},
                .first_passed = {.allocator = allocator},
            };
            optimizer->rebuild = {
                .old = nullptr,
                .rewrite = nullptr,
                .made = {},
                .resolved = {.allocator = allocator},
                .state = {.allocator = allocator},
                .stack = {.allocator = allocator},
                .merged = {.allocator = allocator},
                .last = {.allocator = allocator},
                .order = {.allocator = allocator},
                .block = {.allocator = allocator},
                .region = {.allocator = allocator},
                .value = {.allocator = allocator},
                .visited = {.allocator = allocator},
                .spare = {},
            };
            _empty_body(&optimizer->rebuild.spare, allocator, map_seed);
        }

        // One pass, and the function made anew where it `anew` is or the pass changes it, which `anew` then says.
        static bool _run(program_t *program, uint32_t index, pass_t pass, _optimizer_t *optimizer, bool *anew)
        {
            function_t *function = &program->functions.data[index];
            _rewrite_t *rewrite = &optimizer->rewrite;
            bool kept = _start_rewrite(function, rewrite);
            switch (pass)
            {
            case pass_t::constants:
                kept = kept && _constants(function, rewrite);
                break;
            case pass_t::control_flow:
                kept = kept && _control_flow(function, rewrite);
                break;
            case pass_t::copies:
                kept = kept && _copies(function, rewrite);
                break;
            case pass_t::numbering:
                kept = kept && _numbering(program, function, rewrite);
                break;
            case pass_t::forwarding:
                kept = kept && _forwarding(program, function, rewrite);
                break;
            case pass_t::promotion:
                kept = kept && _promotion(program, function, rewrite);
                break;
            case pass_t::dead_code:
                kept = kept && _dead_code(program, function, rewrite);
                break;
            }
            *anew = kept && (*anew || _changes(function, rewrite));
            return kept && (!*anew || _rebuild(function, rewrite, &optimizer->rebuild));
        }

        bool run_pass(program_t *program, uint32_t function, pass_t pass)
        {
            _optimizer_t optimizer;
            _begin(&optimizer, program->allocator, program->functions.data[function]._constants.seed);
            bool anew = true;
            const bool kept = _run(program, function, pass, &optimizer, &anew);
            _destroy(&optimizer);
            return kept;
        }

        // The passes in the order they run. Three of them run once more over a function that promotion changed, and
        // over no other: what a field held is folded now, its branches decided and its copies read through, as any
        // value's are (plans/008-speed 02 S17).
        struct _turn_t
        {
            pass_t pass;
            bool again;
        };
        static constexpr _turn_t _TURNS[] = {
            {pass_t::constants, false}, {pass_t::control_flow, false}, {pass_t::copies, false}, {pass_t::numbering, false}, {pass_t::forwarding, false}, {pass_t::promotion, false},
            {pass_t::constants, true}, {pass_t::control_flow, true}, {pass_t::copies, true}, {pass_t::dead_code, false},
        };

        verified_t optimize(program_t *program, uint32_t function, core::string_builder_t *message, uint32_t without)
        {
            if (!program->functions.data[function].built)
            {
                PYCO_SCRIPT_UNUSED(core::append(message, core::text("function ")) && core::append_unsigned(message, function) && core::append(message, core::text(" was not built")));
                return verified_t::violated;
            }
            _optimizer_t optimizer;
            _begin(&optimizer, program->allocator, program->functions.data[function]._constants.seed);
            verified_t held = verified_t::held;
            bool anew = true; // the first pass's, whose function is compacted by it (R9)
            bool promoted = false;
            for (uint32_t turn = 0; turn < PYCO_SCRIPT_COUNT_OF(_TURNS) && held == verified_t::held; turn++)
            {
                const pass_t pass = _TURNS[turn].pass;
                if ((without & 1u << static_cast<uint32_t>(pass)) != 0 || (_TURNS[turn].again && !promoted))
                {
                    continue;
                }
                if (!_run(program, function, pass, &optimizer, &anew))
                {
                    held = verified_t::refused;
                    break;
                }
                // One that a pass leaves as it was held already, so it is checked again only where asserts are on,
                // which holds the pass to its word (008/02 S11).
                const bool checked = anew || PYCO_SCRIPT_ASSERTS != 0;
                promoted = promoted || (anew && pass == pass_t::promotion);
                anew = false;
                if (!checked)
                {
                    continue;
                }
                // The verifier after the pass (R6), its text after the pass's name when it finds a violation. The text
                // goes to a builder of its own, which allocates only for a violation, so a sound function's check
                // writes nothing a refusal could be lost in.
                core::string_builder_t found = {.bytes = {.allocator = message->bytes.allocator}};
                verified_t verified = verify(program, function, &found);
                if (verified == verified_t::violated)
                {
                    PYCO_SCRIPT_UNUSED(core::append(message, core::text("after the ")) && core::append(message, pass_name(pass)) && core::append(message, core::text(" pass: ")) &&
                                       core::append(message, core::view(&found)));
                }
                core::destroy(&found);
                held = verified;
            }
            _destroy(&optimizer);
            return held;
        }

        verified_t optimize_program(program_t *program, core::array_t<function_t> *plain, uint32_t *plain_count, core::string_builder_t *message, uint32_t without)
        {
            calls_t calls = {};
            bool kept = read_calls(program, &calls) && core::resize(plain, program->functions.count);
            verified_t held = verified_t::held;
            const inline_limits_t limits = {};
            // Each as it was built is copied by its number, so the copies made are always the first so many.
            for (uint32_t function = 0; function < program->functions.count && kept && held == verified_t::held; function++)
            {
                held = program->functions.data[function].built ? verify(program, function, message) : held;
                kept = held == verified_t::held && copy_function(&plain->data[function], &program->functions.data[function], plain->allocator);
                *plain_count += kept ? 1 : 0;
            }
            for (uint32_t place = 0; place < calls.order.count && kept && held == verified_t::held; place++)
            {
                const uint32_t function = calls.order.data[place];
                bool changed = false;
                if (!program->functions.data[function].built)
                {
                    continue;
                }
                kept = (without & WITHOUT_INLINING) != 0 || inline_calls(program, function, &calls, limits, &changed);
                held = kept && changed && PYCO_SCRIPT_ASSERTS != 0 ? verify(program, function, message) : held;
                held = kept && held == verified_t::held ? optimize(program, function, message, without & ~WITHOUT_INLINING) : held;
                if (kept && held == verified_t::held)
                {
                    read_callee(program, &calls, function);
                }
            }
            destroy(&calls);
            return held == verified_t::held && !kept ? verified_t::refused : held;
        }
    } // namespace ir
} // namespace pyco_script
