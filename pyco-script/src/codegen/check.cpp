// codegen/check.cpp - R5's structural check of a generated function (plans/003 07, 07-2's AQ3): it reads the emitted
// code itself, decoded from the builder's words, and holds every register an instruction reads to the IR value the read
// must see, on every path into it. A forward pass over the code's blocks tracks which value each register holds: a move
// carries its source's, a load its constant's, a call makes every register from its window up unknown before its
// results, and a control edge whose arguments share their parameters' registers renames them. Joins keep what every
// path agrees on, iterated to a fixed point, which a reverse postorder layout reaches in a few passes; a read of an
// unknown register is a violation, never skipped. It shares nothing with the allocator but the notes emission.cpp wrote
// of which IR value each register an instruction reads or writes holds, each held first to the registers the decoded
// instruction itself reads and writes (bytecode::registers_of), so a wrong encoding, a wrong move order, a clobbered
// source, a misused temporary or a range too short shows here.

#include "generator.h"

#include "../core/text.h"

namespace pyco_script
{
    namespace codegen
    {
        constexpr uint32_t _TOP = UINT32_MAX;         // not yet reached
        constexpr uint32_t _UNKNOWN = UINT32_MAX - 1; // reached with different values, or with none

        static uint32_t _canonical(const _function_state_t *state, uint32_t value)
        {
            return state->aliases.data[value];
        }

        static void _describe(core::string_builder_t *out, uint32_t holding, uint32_t values)
        {
            if (holding == _UNKNOWN || holding == _TOP)
            {
                PYCO_SCRIPT_UNUSED(core::append(out, core::text("nothing known")));
            }
            else if (holding < values)
            {
                PYCO_SCRIPT_UNUSED(core::append(out, core::text("value ")) && core::append_unsigned(out, holding));
            }
            else
            {
                PYCO_SCRIPT_UNUSED(core::append(out, core::text("constant load ")) && core::append_unsigned(out, holding - values));
            }
        }

        static void _violation(_function_state_t *state, uint32_t offset, uint32_t register_index, uint32_t holding, uint32_t expected, const char *what)
        {
            core::string_builder_t *out = state->message;
            uint32_t values = state->function->values.count;
            PYCO_SCRIPT_UNUSED(core::append(out, core::text("function ")) && core::append_unsigned(out, state->index) && core::append(out, core::text(": at offset ")) && core::append_unsigned(out, offset) &&
                               core::append(out, core::text(", ")) && core::append(out, core::text(what)) && core::append(out, core::text(" r")) && core::append_unsigned(out, register_index) &&
                               core::append(out, core::text(" holds ")));
            _describe(out, holding, values);
            PYCO_SCRIPT_UNUSED(core::append(out, core::text(" where ")));
            _describe(out, expected, values);
            PYCO_SCRIPT_UNUSED(core::append(out, core::text(" is read")));
        }

        static void _fault(_function_state_t *state, const char *text, uint32_t offset)
        {
            PYCO_SCRIPT_UNUSED(core::append(state->message, core::text("function ")) && core::append_unsigned(state->message, state->index) && core::append(state->message, core::text(": at offset ")) &&
                               core::append_unsigned(state->message, offset) && core::append(state->message, core::text(", ")) && core::append(state->message, core::text(text)));
        }

        // A successor of an emitted block: its offset, and whether it is a control edge renames may be recorded for.
        struct _successors_t
        {
            uint32_t offsets[2];
            uint32_t count;
            uint32_t table; // a jump table's index, or _NONE
        };

        ir::verified_t _check(_function_state_t *state)
        {
            const bytecode::builder_t *builder = state->builder;
            const bytecode::_function_record_t &record = builder->functions.data[builder->functions.count - 1];
            const uint32_t *code = builder->code.data + record.code_first;
            uint32_t words = record.code_count;
            uint32_t frame = state->frame_size;
            // Decode every instruction; one note was written for each.
            core::clear(&state->decoded);
            core::clear(&state->decoded_offsets);
            for (uint32_t at = 0; at < words;)
            {
                bytecode::instruction_t instruction = {};
                uint32_t length = 0;
                if (!bytecode::decode(code, words, at, &instruction, &length))
                {
                    _fault(state, "a word that decodes to no instruction", at);
                    return ir::verified_t::violated;
                }
                if (!core::push(&state->decoded, instruction) || !core::push(&state->decoded_offsets, at))
                {
                    return ir::verified_t::refused;
                }
                at += length;
            }
            if (state->decoded.count != state->notes.count)
            {
                _fault(state, "a note for each instruction, and not as many", 0);
                return ir::verified_t::violated;
            }
            // Where each instruction starts, and the leaders: the entry, every label, every target, and whatever
            // follows a transfer of control.
            if (!_fill(&state->leaders, words + 1, _NONE) || !_fill(&state->stack, words + 1, uint32_t{0}))
            {
                return ir::verified_t::refused;
            }
            uint32_t *instruction_at = state->leaders.data; // offset to instruction, or _NONE
            uint32_t *leader = state->stack.data;           // 1 where an emitted block starts
            // Each note is held to the registers its decoded instruction reads and writes, as the table's formats say,
            // so the pass below reads the code itself, not only what emission meant to write.
            bytecode::registers_t registers = {};
            for (uint32_t index = 0; index < state->decoded.count; index++)
            {
                const _note_t &note = state->notes.data[index];
                if (note.offset != state->decoded_offsets.data[index])
                {
                    _fault(state, "a note at another instruction's offset", state->decoded_offsets.data[index]);
                    return ir::verified_t::violated;
                }
                bytecode::registers_of(state->decoded.data[index], &registers);
                bool same = note.read_count == registers.read_count && note.write_count == registers.write_count && (note.clobber == _NONE ? -1 : static_cast<int32_t>(note.clobber)) == registers.clobber;
                for (uint32_t read = 0; read < note.read_count && same; read++)
                {
                    same = state->note_reads.data[note.first_read + read].register_index == registers.reads[read];
                }
                for (uint32_t write = 0; write < note.write_count && same; write++)
                {
                    same = state->note_writes.data[note.first_write + write].register_index == registers.writes[write];
                }
                if (!same)
                {
                    _fault(state, "an instruction that reads or writes other registers than its note says", note.offset);
                    return ir::verified_t::violated;
                }
                instruction_at[state->decoded_offsets.data[index]] = index;
            }
            leader[0] = 1;
            for (uint32_t label = 0; label < state->labels.count; label++)
            {
                if (state->labels.data[label] < words)
                {
                    leader[state->labels.data[label]] = 1;
                }
            }
            for (uint32_t rename = 0; rename < state->renames.count; rename++)
            {
                if (state->renames.data[rename].label == _NONE)
                {
                    leader[state->renames.data[rename].offset] = 1;
                }
            }
            for (uint32_t index = 0; index < state->decoded.count; index++)
            {
                const bytecode::instruction_t &instruction = state->decoded.data[index];
                uint32_t at = state->decoded_offsets.data[index];
                uint32_t length = bytecode::instruction_words(instruction.opcode);
                bytecode::format_t format = bytecode::opcode_info(instruction.opcode).format;
                bool control = format == bytecode::format_t::jump || format == bytecode::format_t::branch_registers || format == bytecode::format_t::branch_registers_unless || format == bytecode::format_t::branch_short ||
                               format == bytecode::format_t::branch_bool || format == bytecode::format_t::branch_bool_unless || format == bytecode::format_t::round_registers || format == bytecode::format_t::round_short || format == bytecode::format_t::round_array || format == bytecode::format_t::switch_table || format == bytecode::format_t::return_values ||
                               format == bytecode::format_t::trap || format == bytecode::format_t::trap_message;
                if (control && at + length < words)
                {
                    leader[at + length] = 1;
                }
                if (format != bytecode::format_t::switch_table && format != bytecode::format_t::return_values && format != bytecode::format_t::trap && format != bytecode::format_t::trap_message && control)
                {
                    int64_t target = bytecode::target_of(at, length, instruction.word);
                    if (target < 0 || target >= words || instruction_at[target] == _NONE)
                    {
                        _fault(state, "a branch to no instruction", at);
                        return ir::verified_t::violated;
                    }
                    leader[target] = 1;
                }
                if (format == bytecode::format_t::switch_table)
                {
                    if (instruction.word >= record.tables_count)
                    {
                        _fault(state, "a table the function lacks", at);
                        return ir::verified_t::violated;
                    }
                    const uint32_t *table = builder->tables.data + builder->table_directory.data[record.tables_first + instruction.word];
                    uint32_t entries = table[2];
                    for (uint32_t entry = 0; entry <= entries; entry++)
                    {
                        int64_t target = bytecode::target_of(at, length, entry == entries ? table[3] : table[4 + entry]);
                        if (target < 0 || target >= words || instruction_at[target] == _NONE)
                        {
                            _fault(state, "a table's entry to no instruction", at);
                            return ir::verified_t::violated;
                        }
                        leader[target] = 1;
                    }
                }
            }
            // The blocks: each leader's first instruction, numbered in the code's order.
            core::array_t<uint32_t> *starts = &state->order; // reused: the allocation's layout is no longer read
            core::clear(starts);
            for (uint32_t index = 0; index < state->decoded.count; index++)
            {
                if (leader[state->decoded_offsets.data[index]] && !core::push(starts, index))
                {
                    return ir::verified_t::refused;
                }
            }
            uint32_t blocks = starts->count;
            // The block an offset starts, as an index into `starts`, in the leader array.
            for (uint32_t block = 0; block < blocks; block++)
            {
                leader[state->decoded_offsets.data[starts->data[block]]] = block + 1;
            }
            if (!_fill(&state->state, blocks * frame, _TOP) || !_fill(&state->holdings, frame * 2, _UNKNOWN) || !_fill(&state->reached, blocks, uint8_t{0}) || !_fill(&state->rename_at, words + 1, _NONE))
            {
                return ir::verified_t::refused;
            }
            // The renames by the offset of the transfer's last instruction, recorded in the code's order.
            for (uint32_t rename = state->renames.count; rename > 0; rename--)
            {
                state->rename_at.data[state->renames.data[rename - 1].at] = rename - 1;
            }
            // The entry: the parameters in r0 up, as a caller's window puts them (Q2), a struct parameter's or result's
            // address among them (plans/005-data 01 R17).
            for (uint32_t index = 0; index < frame; index++)
            {
                uint32_t value = index < state->entry_values.count ? state->entry_values.data[index] : _NONE;
                state->state.data[index] = value != _NONE ? _canonical(state, value) : _UNKNOWN;
            }
            state->reached.data[0] = 1;
            uint32_t *holdings = state->holdings.data;
            uint32_t *edge = state->holdings.data + frame;
            bool changed = true;
            bool checking = false;
            while (changed || !checking)
            {
                checking = !changed; // once nothing changes, a last pass holds every read to its value
                changed = false;
                for (uint32_t block = 0; block < blocks; block++)
                {
                    if (!state->reached.data[block])
                    {
                        continue;
                    }
                    const uint32_t *in = state->state.data + block * frame;
                    for (uint32_t index = 0; index < frame; index++)
                    {
                        holdings[index] = in[index] == _TOP ? _UNKNOWN : in[index];
                    }
                    uint32_t first = starts->data[block];
                    uint32_t end = block + 1 < blocks ? starts->data[block + 1] : state->decoded.count;
                    for (uint32_t index = first; index < end; index++)
                    {
                        const _note_t &note = state->notes.data[index];
                        for (uint32_t read = 0; read < note.read_count; read++)
                        {
                            const _holding_t &holding = state->note_reads.data[note.first_read + read];
                            uint32_t expected = _canonical(state, holding.value);
                            if (holding.register_index >= frame)
                            {
                                _fault(state, "a register past the frame", note.offset);
                                return ir::verified_t::violated;
                            }
                            if (checking && holdings[holding.register_index] != expected)
                            {
                                _violation(state, note.offset, holding.register_index, holdings[holding.register_index], expected, "the instruction reads");
                                return ir::verified_t::violated;
                            }
                        }
                        for (uint32_t index_register = note.clobber; note.clobber != _NONE && index_register < frame; index_register++)
                        {
                            holdings[index_register] = _UNKNOWN;
                        }
                        for (uint32_t write = 0; write < note.write_count; write++)
                        {
                            const _holding_t &holding = state->note_writes.data[note.first_write + write];
                            if (holding.register_index >= frame)
                            {
                                _fault(state, "a register past the frame", note.offset);
                                return ir::verified_t::violated;
                            }
                            holdings[holding.register_index] = _canonical(state, holding.value);
                        }
                    }
                    if (checking)
                    {
                        continue; // the fixed point is reached: nothing more to carry
                    }
                    // The successors: a transfer's targets, a table's entries, and the next block unless the last
                    // instruction leaves.
                    const bytecode::instruction_t &last = state->decoded.data[end - 1];
                    uint32_t last_at = state->decoded_offsets.data[end - 1];
                    uint32_t length = bytecode::instruction_words(last.opcode);
                    bytecode::format_t format = bytecode::opcode_info(last.opcode).format;
                    uint32_t successors[2] = {_NONE, _NONE};
                    uint32_t successor_count = 0;
                    const uint32_t *table = nullptr;
                    bool branches = format == bytecode::format_t::branch_registers || format == bytecode::format_t::branch_registers_unless || format == bytecode::format_t::branch_short || format == bytecode::format_t::branch_bool ||
                                    format == bytecode::format_t::branch_bool_unless || format == bytecode::format_t::round_registers || format == bytecode::format_t::round_short || format == bytecode::format_t::round_array;
                    if (format == bytecode::format_t::switch_table)
                    {
                        table = builder->tables.data + builder->table_directory.data[record.tables_first + last.word];
                    }
                    else if (format == bytecode::format_t::jump || branches)
                    {
                        successors[successor_count++] = static_cast<uint32_t>(bytecode::target_of(last_at, length, last.word));
                    }
                    if (format != bytecode::format_t::jump && format != bytecode::format_t::switch_table && format != bytecode::format_t::return_values && format != bytecode::format_t::trap && format != bytecode::format_t::trap_message &&
                        last_at + length < words)
                    {
                        successors[successor_count++] = last_at + length;
                    }
                    uint32_t table_count = table != nullptr ? table[2] + 1 : 0;
                    for (uint32_t successor = 0; successor < successor_count + table_count; successor++)
                    {
                        uint32_t target = successor < successor_count ? successors[successor] : static_cast<uint32_t>(bytecode::target_of(last_at, length, successor - successor_count == table[2] ? table[3] : table[4 + successor - successor_count]));
                        for (uint32_t index = 0; index < frame; index++)
                        {
                            edge[index] = holdings[index];
                        }
                        // The renames of this transfer: its arguments now its parameters, in their registers.
                        for (uint32_t rename = state->rename_at.data[last_at]; rename != _NONE && rename < state->renames.count && state->renames.data[rename].at == last_at; rename++)
                        {
                            const _rename_t &row = state->renames.data[rename];
                            const uint32_t to_offset = row.label == _NONE ? row.offset : state->labels.data[row.label];
                            for (uint32_t pair = 0; pair < row.count && to_offset == target; pair++)
                            {
                                const _holding_t &holding = state->rename_pairs.data[row.first + pair];
                                edge[holding.register_index] = _canonical(state, holding.value);
                            }
                        }
                        uint32_t to_block = leader[target] - 1;
                        uint32_t *to = state->state.data + to_block * frame;
                        bool first_visit = !state->reached.data[to_block];
                        state->reached.data[to_block] = 1;
                        changed = changed || first_visit;
                        for (uint32_t index = 0; index < frame; index++)
                        {
                            uint32_t merged = to[index] == _TOP || first_visit ? edge[index] : (to[index] == edge[index] ? to[index] : _UNKNOWN);
                            changed = changed || merged != to[index];
                            to[index] = merged;
                        }
                    }
                }
            }
            return ir::verified_t::held;
        }
    } // namespace codegen
} // namespace pyco_script
