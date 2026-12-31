// ir/inlining.cpp - small functions taken into their callers (plans/008-speed 03 I): a direct call of a function that
// makes no call and has no loop becomes the function's own blocks, between what stood before the call and what stood
// after it. Callees come before their callers (T9), so what a function takes has taken its own already, and has had its
// passes; the caller's run over the whole of it afterwards.
//
// - The call still counts (T1): `call_inlined` stands in its place, after its arguments and before the body, and each
//   row of the body says which call it came from (T3), so what is told of a trap is what the calls would have told.
// - A parameter that is a slot is the place that the call names (T4), and so is a result. A scalar parameter is one of
//   the body's first block, which the jump there passes, and what the body returns the next block's parameters, so the
//   passes that follow read through both as through any other.
// - A function that calls only what it is given (T22) is taken where the call gives it functions made there that would
//   be taken themselves: its calls name them from then on, and are taken next. It may loop, since what is spared is a
//   call a round. What a function captured is read where its caller has it.
// - A span is made right before the call that uses it up, in its block, so no call stands between the two that could be
//   taken and end it.
// - The body's own slots become the caller's (T5): each is written whole before it is read, every time the body runs,
//   and codegen lets go of what one holds where its value is read last.

#include "rewrite.h"

#include <string.h>

namespace pyco_script
{
    namespace ir
    {
        // ---- the order (T9) -----------------------------------------------------------------------------------------

        void destroy(calls_t *calls)
        {
            core::destroy(&calls->order);
            core::destroy(&calls->cyclic);
            core::destroy(&calls->callers);
            core::destroy(&calls->rows);
            core::destroy(&calls->applies);
            core::destroy(&calls->bytes);
        }

        // One function on the walk's stack: the next of its calls to look at.
        struct _called_t
        {
            uint32_t function;
            uint32_t next;
        };

        struct _call_walk_t
        {
            core::array_t<uint32_t> first;  // each function's first in `called`, and one entry past the last
            core::array_t<uint32_t> called; // the functions that each calls straight or gives, in its rows' order
            core::array_t<uint32_t> number; // each function's, from 1 as the walk meets it, or 0
            core::array_t<uint32_t> lowest; // the lowest of a function that stands, which it reaches
            core::array_t<uint8_t> stands;  // on `component`
            core::array_t<uint32_t> component;
            core::array_t<_called_t> open;
        };

        static void _destroy(_call_walk_t *walk)
        {
            core::destroy(&walk->first);
            core::destroy(&walk->called);
            core::destroy(&walk->number);
            core::destroy(&walk->lowest);
            core::destroy(&walk->stands);
            core::destroy(&walk->component);
            core::destroy(&walk->open);
        }

        static bool _read_called(const program_t *program, _call_walk_t *walk, calls_t *calls)
        {
            bool kept = true;
            for (uint32_t function = 0; function < program->functions.count && kept; function++)
            {
                const function_t &row = program->functions.data[function];
                kept = core::push(&walk->first, walk->called.count);
                for (uint32_t instruction = 0; instruction < row.instructions.count && kept; instruction++)
                {
                    if (row.instructions.data[instruction].opcode == opcode_t::call || row.instructions.data[instruction].opcode == opcode_t::function_make)
                    {
                        const uint32_t callee = row.instructions.data[instruction].immediate;
                        kept = core::push(&walk->called, callee);
                        calls->callers.data[callee]++;
                        calls->cyclic.data[callee] |= callee == function ? 1 : 0;
                    }
                }
            }
            return kept && core::push(&walk->first, walk->called.count);
        }

        // A function whose calls have all been looked at: with those of its component above it on the stack, where it
        // is the first of them that the walk met, and told to the function that called it.
        static bool _close(_call_walk_t *walk, calls_t *calls)
        {
            const uint32_t function = walk->open.data[--walk->open.count].function;
            if (walk->open.count > 0)
            {
                uint32_t *lowest = &walk->lowest.data[walk->open.data[walk->open.count - 1].function];
                *lowest = walk->lowest.data[function] < *lowest ? walk->lowest.data[function] : *lowest;
            }
            if (walk->lowest.data[function] != walk->number.data[function])
            {
                return true;
            }
            const bool alone = walk->component.data[walk->component.count - 1] == function;
            uint32_t taken = 0;
            do
            {
                taken = walk->component.data[--walk->component.count];
                walk->stands.data[taken] = 0;
                calls->cyclic.data[taken] |= alone ? 0 : 1;
                if (!core::push(&calls->order, taken))
                {
                    return false;
                }
            } while (taken != function);
            return true;
        }

        static bool _walk(const program_t *program, _call_walk_t *walk, calls_t *calls)
        {
            uint32_t met = 0;
            bool kept = true;
            for (uint32_t root = 0; root < program->functions.count && kept; root++)
            {
                uint32_t entered = walk->number.data[root] == 0 ? root : UINT32_MAX;
                while (kept && (entered != UINT32_MAX || walk->open.count > 0))
                {
                    if (entered != UINT32_MAX)
                    {
                        walk->number.data[entered] = ++met;
                        walk->lowest.data[entered] = met;
                        walk->stands.data[entered] = 1;
                        kept = core::push(&walk->component, entered) && core::push(&walk->open, _called_t{.function = entered, .next = walk->first.data[entered]});
                        entered = UINT32_MAX;
                        continue;
                    }
                    _called_t *open = &walk->open.data[walk->open.count - 1];
                    if (open->next == walk->first.data[open->function + 1])
                    {
                        kept = _close(walk, calls);
                        continue;
                    }
                    const uint32_t callee = walk->called.data[open->next++];
                    uint32_t *lowest = &walk->lowest.data[open->function];
                    if (walk->number.data[callee] == 0)
                    {
                        entered = callee;
                    }
                    else if (walk->stands.data[callee] != 0 && walk->number.data[callee] < *lowest)
                    {
                        *lowest = walk->number.data[callee];
                    }
                }
            }
            return kept;
        }

        bool read_calls(const program_t *program, calls_t *calls)
        {
            const allocator_t *allocator = program->allocator;
            const uint32_t count = program->functions.count;
            *calls = {.order = {.allocator = allocator}, .cyclic = {.allocator = allocator}, .callers = {.allocator = allocator}, .rows = {.allocator = allocator}, .applies = {.allocator = allocator}, .bytes = {.allocator = allocator}};
            _call_walk_t walk = {.first = {.allocator = allocator}, .called = {.allocator = allocator}, .number = {.allocator = allocator}, .lowest = {.allocator = allocator}, .stands = {.allocator = allocator}, .component = {.allocator = allocator}, .open = {.allocator = allocator}};
            bool kept = _fill(&calls->cyclic, count, uint8_t{0}) && _fill(&calls->callers, count, uint32_t{0}) && _fill(&calls->rows, count, uint32_t{0}) && _fill(&calls->applies, count, uint32_t{0}) && _fill(&calls->bytes, count, uint64_t{0}) && _fill(&walk.number, count, uint32_t{0}) &&
                        _fill(&walk.lowest, count, uint32_t{0}) && _fill(&walk.stands, count, uint8_t{0}) && _read_called(program, &walk, calls) && _walk(program, &walk, calls);
            _destroy(&walk);
            return kept;
        }

        // ---- which calls --------------------------------------------------------------------------------------------

        // The rows that taking a function costs, or 0 for one that isn't taken (T2, T6, T10): it calls something, it
        // loops, it never returns, or it is in a cycle of calls; or it takes a span (T21), which the call alone uses
        // up. One whose every call goes through a parameter of its own has them in `applies`, whether it loops or not
        // (T22).
        void read_callee(const program_t *program, calls_t *calls, uint32_t function)
        {
            const function_t &row = program->functions.data[function];
            uint32_t rows = 0;
            uint64_t bytes = 0;
            bool taken = row.built && calls->cyclic.data[function] == 0;
            bool returns = false; // one that always traps leaves no way on to what follows its call (AQ830)
            bool loops = false;
            uint32_t given = 0; // the parameters that are functions
            uint32_t applied = 0;
            for (uint32_t region = 0; region < row.regions.count; region++)
            {
                loops = loops || row.regions.data[region].kind == region_kind_t::loop;
            }
            for (uint32_t slot = 0; slot < row.slots.count; slot++)
            {
                const slot_t &held = row.slots.data[slot];
                taken = taken && (held.kind != slot_kind_t::parameter || !is_span(program, held.type));
                given += held.kind == slot_kind_t::parameter && is_function_value(program, held.type) ? 1 : 0;
                bytes += held.kind == slot_kind_t::local || held.kind == slot_kind_t::temporary ? structure(program, held.type).bytes : 0;
            }
            for (uint32_t instruction = 0; instruction < row.instructions.count; instruction++)
            {
                const opcode_t opcode = row.instructions.data[instruction].opcode;
                taken = taken && (!is_call(operation_info(opcode).form) || opcode == opcode_t::call_indirect) && opcode != opcode_t::function_make;
                applied += opcode == opcode_t::call_indirect ? 1 : 0;
                rows += opcode == opcode_t::jump ? 0 : 1; // a call counted is one, so what is taken bounds how deep it stands
                returns = returns || opcode == opcode_t::return_values;
            }
            taken = taken && returns;
            calls->rows.data[function] = taken && !loops && given == 0 ? rows : 0;
            calls->applies.data[function] = taken && applied > 0 ? rows : 0;
            calls->bytes.data[function] = bytes;
        }

        // What a function may take still.
        struct _share_t
        {
            uint64_t rows;
            uint64_t bytes;
            uint32_t ways; // of the slots that more than one way writes, which the verifiers take so many of (AQ837)
        };

        // How a call, or what one uses up, is taken.
        constexpr uint8_t _TAKEN = 1;
        constexpr uint8_t _USED_UP = 2; // a function value's make whose call is taken with what it gives

        // Whether a function that is taken as `rows` rows, or as none, is small enough: by them, and by the memory of
        // its own slots (T26).
        static bool _is_small(const program_t *program, const calls_t *calls, const inline_limits_t &limits, uint32_t callee, uint32_t rows)
        {
            const bool alone = calls->callers.data[callee] == 1 && !program->functions.data[callee].callable;
            return rows != 0 && rows <= (alone ? limits.rows_of_one : limits.rows) && calls->bytes.data[callee] <= limits.bytes;
        }

        // Which of a function's calls are taken, a mark an instruction, in its rows' order, until what they add is past
        // the function's share; `*count` how many. A call in a body taken already is one that its caller gave, whose
        // rows have been paid.
        static bool _choose(const program_t *program, const calls_t *calls, const inline_limits_t &limits, uint32_t index, _share_t *share, core::array_t<uint8_t> *taken, uint32_t *count)
        {
            const function_t &function = program->functions.data[index];
            *count = 0;
            if (!_fill(taken, function.instructions.count, uint8_t{0}))
            {
                return false;
            }
            for (uint32_t instruction = 0; instruction < function.instructions.count; instruction++)
            {
                const instruction_t &row = function.instructions.data[instruction];
                if (row.opcode != opcode_t::call)
                {
                    continue;
                }
                const bool paid = row.inlined != 0;
                const uint32_t rows = calls->rows.data[row.immediate];
                PYCO_SCRIPT_ASSERT(!paid || rows != 0, "a body's call is one of a function that is taken (T22)");
                if (!paid && (!_is_small(program, calls, limits, row.immediate, rows) || rows > share->rows || calls->bytes.data[row.immediate] > share->bytes || program->functions.data[row.immediate].ways > share->ways))
                {
                    continue;
                }
                share->rows -= paid ? 0 : rows;
                share->bytes -= paid ? 0 : calls->bytes.data[row.immediate];
                share->ways -= paid ? 0 : program->functions.data[row.immediate].ways;
                taken->data[instruction] = _TAKEN;
                (*count)++;
            }
            return true;
        }

        // The slots of a function's that hold a function value: each one's one `function_make`, and how many other
        // accesses it has.
        struct _given_functions_t
        {
            core::array_t<uint32_t> maker; // UINT32_MAX for none, or for more than one
            core::array_t<uint32_t> uses;
        };

        static void _destroy(_given_functions_t *given)
        {
            core::destroy(&given->maker);
            core::destroy(&given->uses);
        }

        static bool _read_given(const function_t &function, _given_functions_t *given)
        {
            bool kept = _fill(&given->maker, function.slots.count, UINT32_MAX) && _fill(&given->uses, function.slots.count, 0u);
            for (uint32_t instruction = 0; instruction < function.instructions.count && kept; instruction++)
            {
                const instruction_t &row = function.instructions.data[instruction];
                for (uint32_t access = 0; access < row.access_count; access++)
                {
                    const uint32_t slot = function.accesses.data[row.first_access + access].slot;
                    const bool makes = row.opcode == opcode_t::function_make && access == 0;
                    given->uses.data[slot] += makes && given->maker.data[slot] == UINT32_MAX ? 0 : 1; // a second make is a use
                    given->maker.data[slot] = makes && given->maker.data[slot] == UINT32_MAX ? instruction : given->maker.data[slot];
                }
            }
            return kept;
        }

        // The function that a call gives as one of its callee's parameters, by the parameter's slot, made for this call
        // alone; or UINT32_MAX.
        static uint32_t _given_as(const function_t &function, const _given_functions_t &given, const instruction_t &call, const slot_t &parameter)
        {
            const access_t &access = function.accesses.data[call.first_access + parameter.index];
            uint32_t named = 0;
            for (uint32_t index = 0; index < call.access_count; index++)
            {
                named += function.accesses.data[call.first_access + index].slot == access.slot ? 1 : 0;
            }
            return given.uses.data[access.slot] == named ? given.maker.data[access.slot] : UINT32_MAX;
        }

        // Which calls are taken with the functions that they give (T22): each of those one that would be taken itself,
        // and all their rows and slots, a body for each place that calls one, within the function's share.
        static bool _choose_known(const program_t *program, const calls_t *calls, const inline_limits_t &limits, uint32_t index, _share_t *share, _given_functions_t *given, core::array_t<uint8_t> *taken, uint32_t *count)
        {
            const function_t &function = program->functions.data[index];
            *count = 0;
            for (uint32_t instruction = 0; instruction < function.instructions.count; instruction++)
            {
                const instruction_t &row = function.instructions.data[instruction];
                if (row.opcode != opcode_t::call || !_is_small(program, calls, limits, row.immediate, calls->applies.data[row.immediate]))
                {
                    continue;
                }
                if (given->maker.count == 0 && (!_read_given(function, given) || !_fill(taken, function.instructions.count, uint8_t{0})))
                {
                    return false;
                }
                const function_t &callee = program->functions.data[row.immediate];
                uint64_t rows = calls->applies.data[row.immediate];
                uint64_t bytes = calls->bytes.data[row.immediate];
                uint64_t ways = callee.ways;
                bool known = true;
                for (uint32_t slot = 0; slot < callee.slots.count && known; slot++)
                {
                    const slot_t &parameter = callee.slots.data[slot];
                    if (parameter.kind == slot_kind_t::parameter && is_function_value(program, parameter.type))
                    {
                        const uint32_t maker = _given_as(function, *given, row, parameter);
                        const uint32_t made = maker == UINT32_MAX ? 0 : function.instructions.data[maker].immediate;
                        known = maker != UINT32_MAX && _is_small(program, calls, limits, made, calls->rows.data[made]);
                    }
                }
                for (uint32_t inner = 0; inner < callee.instructions.count && known; inner++)
                {
                    const instruction_t &applied = callee.instructions.data[inner];
                    if (applied.opcode == opcode_t::call_indirect)
                    {
                        const slot_t &parameter = callee.slots.data[callee.accesses.data[applied.first_access].slot];
                        const uint32_t made = function.instructions.data[_given_as(function, *given, row, parameter)].immediate;
                        rows += calls->rows.data[made] - 1;
                        bytes += calls->bytes.data[made];
                        ways += program->functions.data[made].ways;
                    }
                }
                if (!known || rows > share->rows || bytes > share->bytes || ways > share->ways)
                {
                    continue;
                }
                share->rows -= rows;
                share->bytes -= bytes;
                share->ways -= static_cast<uint32_t>(ways);
                taken->data[instruction] = _TAKEN;
                (*count)++;
                for (uint32_t slot = 0; slot < callee.slots.count; slot++)
                {
                    const slot_t &parameter = callee.slots.data[slot];
                    if (parameter.kind == slot_kind_t::parameter && is_function_value(program, parameter.type))
                    {
                        taken->data[_given_as(function, *given, row, parameter)] = _USED_UP;
                    }
                }
            }
            return true;
        }

        // ---- the function made anew ---------------------------------------------------------------------------------

        template <typename T>
        static bool _copied(core::array_t<T> *to, const core::array_t<T> &from)
        {
            if (!core::resize(to, from.count))
            {
                return false;
            }
            memcpy(to->data, from.data, sizeof(T) * from.count);
            return true;
        }

        // What a callee's numbers are in the function that takes it.
        struct _callee_t
        {
            const function_t *callee;
            const instruction_t *call;
            uint32_t first_value; // what is added to one of its values
            uint32_t first_block; // and to a block
            uint32_t next;        // the block after it, whose parameters are the call's results
            uint32_t region;      // the region that its own is
            uint32_t first_region;
            uint32_t first_slot;  // in `slots`
            uint32_t first_result; // the call's first access that is a result's
            uint32_t inlined;      // the call's place among the function's
        };

        struct _body_t
        {
            const function_t *old;
            const _given_functions_t *given; // where what is taken is given functions (T22), else null
            function_t body;
            core::array_t<uint32_t> starts; // each old block's first part, and one entry past the last
            core::array_t<uint32_t> ends;   // its last part
            core::array_t<access_t> slots;  // each callee's slot's place in the function: a slot, and the path to it
            uint32_t block;                 // in the making
            _share_t *share;                // of whose `ways` the calls taken have theirs already
        };

        static void _destroy(_body_t *made)
        {
            core::destroy(&made->starts);
            core::destroy(&made->ends);
            core::destroy(&made->slots);
            _destroy_body(&made->body);
        }

        static bool _push_values(core::array_t<value_t> *to, const value_t *values, uint32_t count, uint32_t first)
        {
            bool kept = true;
            for (uint32_t index = 0; index < count && kept; index++)
            {
                kept = core::push(to, value_t{values[index]._value + (values[index]._value == 0 ? 0 : first)});
            }
            return kept;
        }

        static bool _push_path(_body_t *made, const uint32_t *path, uint32_t count)
        {
            bool kept = true;
            for (uint32_t index = 0; index < count && kept; index++)
            {
                kept = core::push(&made->body.path, path[index]);
            }
            return kept;
        }

        // A row as it stands in `from`, its values, blocks and slots those of the function made: `taken` is null for
        // one of the caller's own, whose blocks are their first parts.
        static bool _push_row(_body_t *made, const function_t *from, const instruction_t &row, const _callee_t *taken)
        {
            function_t *body = &made->body;
            const uint32_t first = taken != nullptr ? taken->first_value : 0;
            const bool leaves = taken != nullptr && row.opcode == opcode_t::return_values;
            // A call through a parameter is one of the function given, by the row that made its value (T22).
            const bool known = taken != nullptr && row.opcode == opcode_t::call_indirect;
            const uint32_t value = known ? made->slots.data[taken->first_slot + from->accesses.data[row.first_access].slot].slot : 0;
            const instruction_t *maker = known ? &made->old->instructions.data[made->given->maker.data[value]] : nullptr;
            instruction_t pushed = row;
            pushed.opcode = leaves ? opcode_t::jump : known ? opcode_t::call : row.opcode;
            pushed.block = made->block;
            pushed.first_operand = body->operands.count;
            pushed.operand_count = leaves ? 0 : row.operand_count;
            pushed.first_result = row.result_count > 0 ? row.first_result + first : 0;
            pushed.first_edge = body->edges.count;
            pushed.edge_count = leaves ? 1 : row.edge_count;
            pushed.immediate = row.opcode == opcode_t::call_inlined && taken != nullptr ? row.immediate + taken->inlined : known ? maker->immediate : row.immediate;
            pushed.inlined = taken != nullptr ? taken->inlined + row.inlined : row.inlined;
            pushed.first_access = body->accesses.count;
            pushed.access_count = known ? row.access_count + maker->access_count - 2 : row.access_count; // its value's gone, and its captures' last
            bool kept = leaves || _push_values(&body->operands, from->operands.data + row.first_operand, row.operand_count, first);
            for (uint32_t index = known ? 1 : 0; index < row.access_count && kept; index++)
            {
                const access_t &access = from->accesses.data[row.first_access + index];
                access_t place = {.slot = access.slot, .first_index = body->path.count, .index_count = access.index_count};
                if (taken != nullptr)
                {
                    const access_t &stands = made->slots.data[taken->first_slot + access.slot];
                    place.slot = stands.slot;
                    place.index_count += stands.index_count;
                    kept = _push_path(made, made->old->path.data + stands.first_index, stands.index_count);
                }
                kept = kept && _push_path(made, from->path.data + access.first_index, access.index_count) && core::push(&body->accesses, place);
            }
            if (known && maker->access_count > 1)
            {
                kept = kept && core::push(&body->accesses, access_t{.slot = made->old->accesses.data[maker->first_access + 1].slot, .first_index = body->path.count, .index_count = 0});
            }
            for (uint32_t index = 0; index < row.edge_count && kept; index++)
            {
                const edge_t &edge = from->edges.data[row.first_edge + index];
                const uint32_t target = taken != nullptr ? taken->first_block + edge.target : made->starts.data[edge.target];
                kept = core::push(&body->edges, edge_t{.target = target, .first_argument = body->arguments.count, .argument_count = edge.argument_count}) &&
                       _push_values(&body->arguments, from->arguments.data + edge.first_argument, edge.argument_count, first);
            }
            if (leaves)
            {
                kept = kept && core::push(&body->edges, edge_t{.target = taken->next, .first_argument = body->arguments.count, .argument_count = row.operand_count}) &&
                       _push_values(&body->arguments, from->operands.data + row.first_operand, row.operand_count, first);
            }
            return kept && core::push(&body->instructions, pushed);
        }

        static bool _begin_block(_body_t *made, uint32_t first_parameter, uint32_t parameter_count, uint32_t region, uint32_t flags)
        {
            made->block = made->body.blocks.count;
            return core::push(&made->body.blocks, block_t{.first_parameter = first_parameter, .parameter_count = parameter_count, .first_instruction = made->body.instructions.count, .instruction_count = 0, .region = region, .flags = flags});
        }

        static void _end_block(_body_t *made)
        {
            block_t *block = &made->body.blocks.data[made->block];
            block->instruction_count = made->body.instructions.count - block->first_instruction;
        }

        // Where each of a callee's slots stands: a parameter's and a result's the place that the call names, its
        // captures' the last of those, any other one of the function's from now on.
        static bool _take_slots(_body_t *made, const program_t *program, _callee_t *taken)
        {
            const signature_t &signature = taken->callee->signature;
            uint32_t parameters = 0; // that are slots, which the call's accesses name first
            for (uint32_t index = 0; index < signature.parameter_count; index++)
            {
                parameters += is_structure(program->types.data[signature.first_type + index]) ? 1 : 0;
            }
            taken->first_slot = made->slots.count;
            taken->first_result = taken->call->first_access + parameters;
            bool kept = true;
            for (uint32_t slot = 0; slot < taken->callee->slots.count && kept; slot++)
            {
                const slot_t &row = taken->callee->slots.data[slot];
                access_t place = {.slot = 0, .first_index = 0, .index_count = 0};
                if (row.kind == slot_kind_t::parameter || row.kind == slot_kind_t::result)
                {
                    place = made->old->accesses.data[taken->call->first_access + row.index + (row.kind == slot_kind_t::result ? parameters : 0)];
                }
                else if (row.kind == slot_kind_t::captures)
                {
                    place = made->old->accesses.data[taken->call->first_access + taken->call->access_count - 1];
                }
                else if (row.kind != slot_kind_t::none)
                {
                    place.slot = made->body.slots.count;
                    kept = core::push(&made->body.slots, row);
                }
                kept = kept && core::push(&made->slots, place);
            }
            return kept;
        }

        // A callee's regions, in the one the call stands in. One that returns from more places than its last has a
        // region around it that they leave, whose merge is the block after it, so what they let go of is asked there.
        static bool _take_regions(_body_t *made, _callee_t *taken, uint32_t before)
        {
            const function_t *callee = taken->callee;
            uint32_t returns = 0;
            for (uint32_t instruction = 0; instruction < callee->instructions.count; instruction++)
            {
                returns += callee->instructions.data[instruction].opcode == opcode_t::return_values ? 1 : 0;
            }
            core::array_t<region_t> *regions = &made->body.regions;
            const uint32_t around = made->body.blocks.data[before].region;
            taken->region = returns > 1 ? regions->count : around;
            const uint32_t leaves = REGION_EXIT_JUMP | REGION_EXIT_DEFER;
            if (returns > 1 && !core::push(regions, region_t{.kind = region_kind_t::selection, .parent = around, .header = before, .merge = taken->next, .body = 0, .continue_target = 0, .exits = leaves}))
            {
                return false;
            }
            taken->first_region = regions->count - 1; // its region 0 is none of these
            bool kept = true;
            for (uint32_t region = 1; region < callee->regions.count && kept; region++)
            {
                region_t row = callee->regions.data[region];
                row.parent = row.parent == 0 ? taken->region : taken->first_region + row.parent;
                row.header += taken->first_block;
                row.merge = row.merge == NO_BLOCK ? NO_BLOCK : row.merge + taken->first_block;
                if (row.kind == region_kind_t::loop)
                {
                    row.body += taken->first_block;
                    row.continue_target = row.continue_target == NO_BLOCK ? NO_BLOCK : row.continue_target + taken->first_block;
                }
                row.exits = (row.exits & REGION_EXIT_RETURN) != 0 ? (row.exits & ~REGION_EXIT_RETURN) | leaves : row.exits;
                kept = core::push(regions, row);
            }
            return kept;
        }

        // The call at `call` made its callee's blocks: the block it stands in ends in the count of it and a jump into
        // them, and the block after them goes on, its parameters the call's results.
        static bool _take(_body_t *made, const program_t *program, const instruction_t &call)
        {
            function_t *body = &made->body;
            const function_t *callee = &program->functions.data[call.immediate];
            const uint32_t before = made->block;
            const uint32_t region = body->blocks.data[before].region;
            _callee_t taken = {.callee = callee, .call = &call, .first_value = body->values.count - 1, .first_block = before + 1, .next = before + 1 + callee->blocks.count, .region = 0, .first_region = 0, .first_slot = 0, .first_result = 0, .inlined = made->body.inlined.count};
            bool kept = _take_slots(made, program, &taken) && _take_regions(made, &taken, before) && core::push(&body->inlined, inlined_t{.callee = call.immediate, .range = call.range, .around = call.inlined});
            // And the calls that the callee took itself, each in the one that it stood in.
            for (uint32_t inner = 1; inner < callee->inlined.count && kept; inner++)
            {
                inlined_t row = callee->inlined.data[inner];
                row.around += taken.inlined;
                kept = core::push(&body->inlined, row);
            }
            for (uint32_t value = 1; value < callee->values.count && kept; value++)
            {
                kept = core::push(&body->values, callee->values.data[value]);
            }
            const instruction_t counted = {.opcode = opcode_t::call_inlined, .block = before, .first_operand = body->operands.count, .operand_count = 0, .first_result = 0, .result_count = 0, .first_edge = body->edges.count, .edge_count = 0, .immediate = taken.inlined, .range = call.range, .first_access = body->accesses.count, .access_count = 0, .specifier = 0, .inlined = call.inlined};
            instruction_t enters = counted;
            enters.opcode = opcode_t::jump;
            enters.edge_count = 1;
            enters.immediate = 0;
            kept = kept && core::push(&body->instructions, counted);
            // A result that is a slot is written by each way that the body returns on: one past what the function may
            // have of them still is written once before the ways part.
            const uint32_t past = call.first_access + call.access_count - (captures_slot(callee) != 0 ? 1 : 0);
            for (uint32_t access = taken.first_result; access < past && taken.region != region && kept; access++)
            {
                if (made->share->ways > 0)
                {
                    made->share->ways--;
                    continue;
                }
                instruction_t zeroes = counted;
                zeroes.opcode = opcode_t::zero;
                zeroes.immediate = 0;
                zeroes.first_access = body->accesses.count;
                zeroes.access_count = 1;
                kept = core::push(&body->accesses, access_t{.slot = made->old->accesses.data[access].slot, .first_index = 0, .index_count = 0}) && core::push(&body->instructions, zeroes);
            }
            enters.first_access = body->accesses.count;
            kept = kept && core::push(&body->instructions, enters) &&
                   core::push(&body->edges, edge_t{.target = taken.first_block, .first_argument = body->arguments.count, .argument_count = call.operand_count}) && _push_values(&body->arguments, made->old->operands.data + call.first_operand, call.operand_count, 0);
            _end_block(made);
            for (uint32_t block = 0; block < callee->blocks.count && kept; block++)
            {
                const block_t &row = callee->blocks.data[block];
                kept = _begin_block(made, row.parameter_count > 0 ? row.first_parameter + taken.first_value : 0, row.parameter_count, row.region == 0 ? taken.region : taken.first_region + row.region, row.flags);
                for (uint32_t instruction = row.first_instruction; instruction < row.first_instruction + row.instruction_count && kept; instruction++)
                {
                    kept = _push_row(made, callee, callee->instructions.data[instruction], &taken);
                }
                if (kept)
                {
                    _end_block(made); // refused, the block may not be there (AQ832)
                }
            }
            return kept && _begin_block(made, call.result_count > 0 ? call.first_result : 0, call.result_count, region, 0);
        }

        // The blocks of the function, each in as many parts as it has calls taken and one more.
        static bool _make_blocks(_body_t *made, const program_t *program, const core::array_t<uint8_t> &taken)
        {
            const function_t *old = made->old;
            bool kept = true;
            for (uint32_t block = 0; block < old->blocks.count && kept; block++)
            {
                const block_t &row = old->blocks.data[block];
                kept = _begin_block(made, row.first_parameter, row.parameter_count, row.region, row.flags & BLOCK_CLEANUP);
                PYCO_SCRIPT_ASSERT(!kept || made->block == made->starts.data[block], "a block's first part where it was told");
                for (uint32_t instruction = row.first_instruction; instruction < row.first_instruction + row.instruction_count && kept; instruction++)
                {
                    const instruction_t &held = old->instructions.data[instruction];
                    kept = taken.data[instruction] == _USED_UP || (taken.data[instruction] == _TAKEN ? _take(made, program, held) : _push_row(made, old, held, nullptr));
                }
                if (kept)
                {
                    _end_block(made);
                    made->body.blocks.data[made->block].flags |= row.flags & BLOCK_DISPATCH;
                    made->ends.data[block] = made->block;
                }
            }
            return kept;
        }

        // Each block's first part, known before any is made: a call taken adds its callee's blocks and one.
        static bool _place_blocks(_body_t *made, const program_t *program, const core::array_t<uint8_t> &taken)
        {
            const function_t *old = made->old;
            uint32_t at = 0;
            bool kept = _fill(&made->ends, old->blocks.count, uint32_t{0});
            for (uint32_t block = 0; block < old->blocks.count && kept; block++)
            {
                const block_t &row = old->blocks.data[block];
                kept = core::push(&made->starts, at);
                at++;
                for (uint32_t instruction = row.first_instruction; instruction < row.first_instruction + row.instruction_count; instruction++)
                {
                    at += taken.data[instruction] == _TAKEN ? program->functions.data[old->instructions.data[instruction].immediate].blocks.count + 1 : 0;
                }
            }
            return kept && core::push(&made->starts, at);
        }

        // What each value is made by, from the blocks and the rows as they stand now.
        static void _own_values(function_t *body)
        {
            for (uint32_t block = 0; block < body->blocks.count; block++)
            {
                const block_t &row = body->blocks.data[block];
                for (uint32_t index = 0; index < row.parameter_count; index++)
                {
                    value_row_t *value = &body->values.data[row.first_parameter + index];
                    value->kind = value_kind_t::parameter;
                    value->owner = block;
                    value->index = index;
                }
            }
            for (uint32_t instruction = 0; instruction < body->instructions.count; instruction++)
            {
                const instruction_t &row = body->instructions.data[instruction];
                for (uint32_t index = 0; index < row.result_count; index++)
                {
                    body->values.data[row.first_result + index].owner = instruction;
                }
            }
        }

        static bool _make(_body_t *made, const program_t *program, const core::array_t<uint8_t> &taken)
        {
            const function_t *old = made->old;
            function_t *body = &made->body;
            bool kept = _copied(&body->values, old->values) && _copied(&body->slots, old->slots) && _copied(&body->regions, old->regions) && (old->inlined.count > 0 ? _copied(&body->inlined, old->inlined) : core::push(&body->inlined, inlined_t{})) &&
                        _place_blocks(made, program, taken) && _make_blocks(made, program, taken);
            for (uint32_t region = 0; region < old->regions.count && kept; region++)
            {
                // A loop begins where its header does, and a selection where its header chooses, its last part.
                region_t *row = &body->regions.data[region];
                const bool chooses = row->kind == region_kind_t::selection;
                row->header = chooses ? made->ends.data[row->header] : made->starts.data[row->header];
                row->merge = row->merge == NO_BLOCK ? NO_BLOCK : made->starts.data[row->merge];
                if (row->kind == region_kind_t::loop)
                {
                    row->body = made->starts.data[row->body];
                    row->continue_target = row->continue_target == NO_BLOCK ? NO_BLOCK : made->starts.data[row->continue_target];
                }
            }
            if (kept)
            {
                _own_values(body);
            }
            return kept;
        }

        // The function made anew with the calls marked taken in it.
        static bool _take_marked(program_t *program, uint32_t function, const _given_functions_t *given, const core::array_t<uint8_t> &taken, _share_t *share)
        {
            const allocator_t *allocator = program->allocator;
            function_t *row = &program->functions.data[function];
            _body_t made = {.old = row, .given = given, .body = *row, .starts = {.allocator = allocator}, .ends = {.allocator = allocator}, .slots = {.allocator = allocator}, .block = 0, .share = share};
            _empty_body(&made.body, allocator, row->_constants.seed);
            const bool kept = _make(&made, program, taken);
            made.body.ways = SLOTS_BY_WAYS - share->ways;
            if (kept)
            {
                const function_t old = *row;
                *row = made.body;
                made.body = old;
            }
            _destroy(&made); // the body that isn't kept with it
            return kept;
        }

        bool inline_calls(program_t *program, uint32_t function, calls_t *calls, const inline_limits_t &limits, bool *changed)
        {
            const allocator_t *allocator = program->allocator;
            const function_t &row = program->functions.data[function];
            core::array_t<uint8_t> taken = {.allocator = allocator};
            _given_functions_t given = {.maker = {.allocator = allocator}, .uses = {.allocator = allocator}};
            const uint64_t grown = uint64_t{row.instructions.count} * limits.growth;
            _share_t share = {.rows = grown > limits.least_growth ? grown : limits.least_growth, .bytes = calls->cyclic.data[function] != 0 ? limits.cyclic_bytes : limits.caller_bytes, .ways = SLOTS_BY_WAYS - row.ways};
            *changed = false;
            uint32_t count = 0;
            // One without a source has no place to tell a trap's of (Q3). What is given goes first, since its calls
            // are then the function's own, taken with the others.
            bool kept = row.no_source || _choose_known(program, calls, limits, function, &share, &given, &taken, &count);
            if (kept && count > 0)
            {
                *changed = true;
                kept = _take_marked(program, function, &given, taken, &share);
            }
            kept = kept && (row.no_source || _choose(program, calls, limits, function, &share, &taken, &count));
            if (kept && count > 0)
            {
                *changed = true;
                kept = _take_marked(program, function, nullptr, taken, &share);
            }
            _destroy(&given);
            core::destroy(&taken);
            return kept;
        }
    } // namespace ir
} // namespace pyco_script
