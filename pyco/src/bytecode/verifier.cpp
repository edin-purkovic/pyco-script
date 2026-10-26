// bytecode/verifier.cpp - verify (bytecode.h, plans/003 08): every rule of rules.inc, in the order rules.inc gives,
// over a block the builder made or a host gave. It reads the block by bounds it checks itself until the block's own
// rules hold, and then through the views those rules make safe. Each function's code is walked with explicit worklists
// (K3): a pass that marks each instruction's first word, one that checks each instruction's operands and lists its
// successors, a walk from the function's first instruction, and Kahn's algorithm over the instruction graph with every
// `step` and `call` taken out (R3), each linear in the function's code.

#include "block.h"

namespace pyco
{
    namespace bytecode
    {
        struct _rule_row_t
        {
            core::string_view_t name;
            core::string_view_t text;
        };

        static const _rule_row_t RULES[] = {
#define PYCO_RULE(name, description) {core::text(#name), core::text(description)},
#include "rules.inc"
#undef PYCO_RULE
        };

        uint32_t rule_count()
        {
            return PYCO_COUNT_OF(RULES);
        }

        core::string_view_t rule_name(rule_t rule)
        {
            return RULES[static_cast<uint32_t>(rule)].name;
        }

        core::string_view_t rule_text(rule_t rule)
        {
            return RULES[static_cast<uint32_t>(rule)].text;
        }

        // Each section's element, in bytes, so its size is a whole number of them.
        static const uint32_t _ELEMENT_SIZES[SECTION_COUNT] = {sizeof(_function_record_t), sizeof(type_t), sizeof(uint64_t), sizeof(uint32_t), sizeof(uint32_t), sizeof(uint32_t), sizeof(char), sizeof(uint32_t), sizeof(debug_entry_t)};

        // A code word's marks while its function is walked.
        constexpr uint8_t _START = 1u << 0;     // an instruction's first word
        constexpr uint8_t _REACHED = 1u << 1;   // reached from the function's first instruction
        constexpr uint8_t _UNCOUNTED = 1u << 2; // a `step` or a `call`, which counts' graph leaves out
        constexpr uint8_t _TRAPS = 1u << 3;     // an instruction that can trap, which has a debug entry
        constexpr uint8_t _SEEN = 1u << 4;      // passed by the walk back that finds a cycle without a step

        struct _verifier_t
        {
            const program_t *program;
            rejection_t *rejection;
            bool refused;
            const _header_t *header;
            // The sections, once the block's own rules hold.
            const _function_record_t *records;
            const uint8_t *types;
            uint32_t types_count;
            const uint64_t *constants;
            uint32_t constants_count;
            const uint32_t *code;
            uint32_t code_count;
            const uint32_t *directory;
            uint32_t directory_count;
            const uint32_t *tables;
            uint32_t tables_count;
            const char *names;
            uint32_t names_count;
            const uint32_t *name_index;
            uint32_t name_index_count;
            const debug_entry_t *entries;
            uint32_t entries_count;
            bool debug;
            // The function being walked: each code word's marks, each instruction's successors from `first_successor`
            // to `end_successor` in `successors`, its in-degree in the graph Kahn's algorithm walks, and the walks'
            // worklist, which a cycle without a step reuses for each instruction's predecessor left on one.
            core::array_t<uint8_t> marks;
            core::array_t<uint32_t> first_successor;
            core::array_t<uint32_t> end_successor;
            core::array_t<uint32_t> successors;
            core::array_t<uint32_t> in_degree;
            core::array_t<uint32_t> work;
        };

        static bool _rejected(_verifier_t *verifier, rule_t rule, uint32_t function, uint32_t offset)
        {
            *verifier->rejection = {.rule = rule, .function = function, .offset = offset};
            return false;
        }

        template <typename T>
        static const T *_view(const _verifier_t *verifier, _section_t section, uint32_t *count)
        {
            const _extent_t &extent = verifier->header->sections[static_cast<uint32_t>(section)];
            *count = extent.size / static_cast<uint32_t>(sizeof(T));
            return reinterpret_cast<const T *>(verifier->program->block + extent.offset);
        }

        // ---- the block ----------------------------------------------------------------------------------------------

        static bool _check_block(_verifier_t *verifier)
        {
            const program_t *program = verifier->program;
            if (program->block == nullptr || program->size < sizeof(_header_t) || (reinterpret_cast<uintptr_t>(program->block) & 7u) != 0)
            {
                return _rejected(verifier, rule_t::block_size, NO_FUNCTION, NO_OFFSET);
            }
            const _header_t *header = reinterpret_cast<const _header_t *>(program->block);
            verifier->header = header;
            if (header->magic != _MAGIC)
            {
                return _rejected(verifier, rule_t::magic, NO_FUNCTION, NO_OFFSET);
            }
            if (header->version != _VERSION)
            {
                return _rejected(verifier, rule_t::version, NO_FUNCTION, NO_OFFSET);
            }
            if ((header->flags & ~_HAS_DEBUG) != 0)
            {
                return _rejected(verifier, rule_t::flags, NO_FUNCTION, NO_OFFSET);
            }
            uint64_t sizes[SECTION_COUNT] = {};
            for (uint32_t section = 0; section < SECTION_COUNT; section++)
            {
                sizes[section] = header->sections[section].size;
                if (sizes[section] % _ELEMENT_SIZES[section] != 0)
                {
                    return _rejected(verifier, rule_t::section_size, NO_FUNCTION, NO_OFFSET);
                }
            }
            if (sizes[static_cast<uint32_t>(_section_t::functions)] / sizeof(_function_record_t) != header->function_count)
            {
                return _rejected(verifier, rule_t::section_size, NO_FUNCTION, NO_OFFSET);
            }
            // Exactly the builder's layout of these sizes (R5), so the sections neither overlap nor leave a gap but the
            // padding to 8, and the block ends where the last does.
            block_layout_t layout = {};
            bool laid_out = lay_out_block(sizes, &layout) && layout.size == program->size;
            for (uint32_t section = 0; section < SECTION_COUNT && laid_out; section++)
            {
                laid_out = header->sections[section].offset == layout.offsets[section];
            }
            if (!laid_out)
            {
                return _rejected(verifier, rule_t::layout, NO_FUNCTION, NO_OFFSET);
            }
            uint32_t at = sizeof(_header_t);
            for (uint32_t section = 0; section <= SECTION_COUNT; section++)
            {
                uint32_t end = section < SECTION_COUNT ? layout.offsets[section] : layout.size;
                for (; at < end; at++)
                {
                    if (program->block[at] != 0)
                    {
                        return _rejected(verifier, rule_t::padding, NO_FUNCTION, NO_OFFSET);
                    }
                }
                at = section < SECTION_COUNT ? layout.offsets[section] + layout.sizes[section] : at;
            }
            uint32_t record_count = 0;
            verifier->records = _view<_function_record_t>(verifier, _section_t::functions, &record_count);
            verifier->types = _view<uint8_t>(verifier, _section_t::types, &verifier->types_count);
            verifier->constants = _view<uint64_t>(verifier, _section_t::constants, &verifier->constants_count);
            verifier->code = _view<uint32_t>(verifier, _section_t::code, &verifier->code_count);
            verifier->directory = _view<uint32_t>(verifier, _section_t::table_directory, &verifier->directory_count);
            verifier->tables = _view<uint32_t>(verifier, _section_t::tables, &verifier->tables_count);
            verifier->names = _view<char>(verifier, _section_t::names, &verifier->names_count);
            verifier->name_index = _view<uint32_t>(verifier, _section_t::name_index, &verifier->name_index_count);
            verifier->entries = _view<debug_entry_t>(verifier, _section_t::debug, &verifier->entries_count);
            verifier->debug = (header->flags & _HAS_DEBUG) != 0;
            return true;
        }

        // ---- the records, the tables and the names ------------------------------------------------------------------

        // Whether a run of `count` elements at `first` starts at `expected`, the previous function's end, and fits
        // the section's `size`; its end is then the next function's start.
        static bool _next_run(uint32_t first, uint64_t count, uint64_t *expected, uint32_t size)
        {
            if (first != *expected || *expected + count > size)
            {
                return false;
            }
            *expected += count;
            return true;
        }

        static bool _check_records(_verifier_t *verifier)
        {
            uint64_t name = 0;
            uint64_t types = 0;
            uint64_t code = 0;
            uint64_t constants = 0;
            uint64_t tables = 0;
            uint64_t entries = 0;
            uint32_t function_count = verifier->header->function_count;
            for (uint32_t index = 0; index < function_count; index++)
            {
                const _function_record_t &record = verifier->records[index];
                if (record.name_length == 0 || !_next_run(record.name_first, record.name_length, &name, verifier->names_count))
                {
                    return _rejected(verifier, rule_t::record_name, index, NO_OFFSET);
                }
                uint64_t first_type = types;
                if (!_next_run(record.types_first, static_cast<uint64_t>(record.parameter_count) + record.result_count, &types, verifier->types_count))
                {
                    return _rejected(verifier, rule_t::record_types, index, NO_OFFSET);
                }
                for (uint64_t type = first_type; type < types; type++)
                {
                    if (verifier->types[type] >= TYPE_COUNT)
                    {
                        return _rejected(verifier, rule_t::record_type, index, NO_OFFSET);
                    }
                }
                // A write-back is a result, and a `&mutable` parameter's (AQ12).
                if (record.parameter_count > PARAMETERS_MAXIMUM || record.result_count > RESULTS_MAXIMUM || record.write_back_count > record.result_count || record.write_back_count > record.parameter_count)
                {
                    return _rejected(verifier, rule_t::record_counts, index, NO_OFFSET);
                }
                if (record.frame_size > FRAME_REGISTERS_MAXIMUM || record.frame_size < record.parameter_count || record.frame_size < record.result_count)
                {
                    return _rejected(verifier, rule_t::record_frame, index, NO_OFFSET);
                }
                if (record.code_count == 0 || !_next_run(record.code_first, record.code_count, &code, verifier->code_count))
                {
                    return _rejected(verifier, rule_t::record_code, index, NO_OFFSET);
                }
                if (!_next_run(record.constants_first, record.constants_count, &constants, verifier->constants_count))
                {
                    return _rejected(verifier, rule_t::record_constants, index, NO_OFFSET);
                }
                if (!_next_run(record.tables_first, record.tables_count, &tables, verifier->directory_count))
                {
                    return _rejected(verifier, rule_t::record_tables, index, NO_OFFSET);
                }
                // With debug info, its name's range in order, as an entry's is (AQ12); without, none.
                bool debugged = verifier->debug ? record.name_start <= record.name_end : record.debug_count == 0 && record.name_start == 0 && record.name_end == 0;
                if (!debugged || !_next_run(record.debug_first, record.debug_count, &entries, verifier->entries_count))
                {
                    return _rejected(verifier, rule_t::record_debug, index, NO_OFFSET);
                }
            }
            // Every element belongs to a function: one past the last function's is no function's.
            if (name != verifier->names_count)
            {
                return _rejected(verifier, rule_t::record_name, NO_FUNCTION, NO_OFFSET);
            }
            if (types != verifier->types_count)
            {
                return _rejected(verifier, rule_t::record_types, NO_FUNCTION, NO_OFFSET);
            }
            if (code != verifier->code_count)
            {
                return _rejected(verifier, rule_t::record_code, NO_FUNCTION, NO_OFFSET);
            }
            if (constants != verifier->constants_count)
            {
                return _rejected(verifier, rule_t::record_constants, NO_FUNCTION, NO_OFFSET);
            }
            if (tables != verifier->directory_count)
            {
                return _rejected(verifier, rule_t::record_tables, NO_FUNCTION, NO_OFFSET);
            }
            if (entries != verifier->entries_count)
            {
                return _rejected(verifier, rule_t::record_debug, NO_FUNCTION, NO_OFFSET);
            }
            return true;
        }

        // Each table its header's four words, the low bound's two, its count and its default, then its offsets, where
        // the previous table ended, and the last ending with the section.
        static bool _check_tables(_verifier_t *verifier)
        {
            uint64_t next = 0;
            for (uint32_t index = 0; index < verifier->directory_count; index++)
            {
                uint32_t first = verifier->directory[index];
                if (first != next || next + 4 > verifier->tables_count || next + 4 + verifier->tables[first + 2] > verifier->tables_count)
                {
                    return _rejected(verifier, rule_t::table_extent, NO_FUNCTION, NO_OFFSET);
                }
                next += 4 + verifier->tables[first + 2];
            }
            if (next != verifier->tables_count)
            {
                return _rejected(verifier, rule_t::table_extent, NO_FUNCTION, NO_OFFSET);
            }
            return true;
        }

        static core::string_view_t _name(const _verifier_t *verifier, uint32_t function)
        {
            const _function_record_t &record = verifier->records[function];
            return {.data = verifier->names + record.name_first, .length = record.name_length};
        }

        // The callable functions' names strictly increasing, so sorted for `find` and each unique (R5, AQ8).
        static bool _check_names(_verifier_t *verifier)
        {
            for (uint32_t index = 0; index < verifier->name_index_count; index++)
            {
                uint32_t function = verifier->name_index[index];
                if (function >= verifier->header->function_count)
                {
                    return _rejected(verifier, rule_t::name_index, NO_FUNCTION, NO_OFFSET);
                }
                if (index > 0 && _compare_names(_name(verifier, verifier->name_index[index - 1]), _name(verifier, function)) >= 0)
                {
                    return _rejected(verifier, rule_t::name_index, function, NO_OFFSET);
                }
            }
            return true;
        }

        // ---- a function's code --------------------------------------------------------------------------------------

        static bool _resized(_verifier_t *verifier, uint32_t count)
        {
            bool kept = core::resize(&verifier->marks, count) && core::resize(&verifier->first_successor, count) && core::resize(&verifier->end_successor, count) && core::resize(&verifier->in_degree, count);
            for (uint32_t at = 0; at < count && kept; at++)
            {
                verifier->marks.data[at] = 0;
                verifier->in_degree.data[at] = 0;
            }
            core::clear(&verifier->successors);
            core::clear(&verifier->work);
            verifier->refused = verifier->refused || !kept;
            return kept;
        }

        // Whether `target` is an instruction's first word of the function's `count` words.
        static bool _is_start(const _verifier_t *verifier, int64_t target, uint32_t count)
        {
            return target >= 0 && target < count && (verifier->marks.data[target] & _START) != 0;
        }

        // A run of control from the instruction at `at` to `target`, an instruction's first word.
        static bool _add_successor(_verifier_t *verifier, int64_t target)
        {
            bool kept = core::push(&verifier->successors, static_cast<uint32_t>(target));
            verifier->refused = verifier->refused || !kept;
            return kept;
        }

        static bool _decoded(const _verifier_t *verifier, uint32_t index, uint32_t at, instruction_t *instruction, uint32_t *words)
        {
            const _function_record_t &record = verifier->records[index];
            return decode(verifier->code + record.code_first, record.code_count, at, instruction, words);
        }

        // Whether an instruction of `format` never goes on to the next.
        static bool _ends(format_t format)
        {
            return format == format_t::jump || format == format_t::switch_table || format == format_t::return_values || format == format_t::trap;
        }

        // Each operand rule of the instruction at `at` of the function at `index`, in rules.inc's order, then its
        // successors: where it goes on to, its fall-through and its targets. `needed` grows to the registers it names:
        // one past the highest, a call's whole window, a return's values.
        static bool _check_operands(_verifier_t *verifier, uint32_t index, uint32_t at, const instruction_t &instruction, uint32_t words, uint32_t *needed)
        {
            const _function_record_t &record = verifier->records[index];
            const opcode_info_t &info = opcode_info(instruction.opcode);
            uint32_t count = record.code_count;
            uint32_t frame = record.frame_size;
            // A call's window and a return's values as whole ranges: registers_of gives them a byte each.
            registers_t registers = {};
            registers_of(instruction, &registers);
            uint32_t extent = 0;
            for (uint32_t read = 0; read < registers.read_count; read++)
            {
                extent = registers.reads[read] + 1u > extent ? registers.reads[read] + 1u : extent;
            }
            for (uint32_t written = 0; written < registers.write_count; written++)
            {
                extent = registers.writes[written] + 1u > extent ? registers.writes[written] + 1u : extent;
            }
            if (info.format == format_t::call)
            {
                extent = static_cast<uint32_t>(instruction.a) + (instruction.b > instruction.c ? instruction.b : instruction.c);
            }
            if (info.format == format_t::return_values)
            {
                extent = static_cast<uint32_t>(instruction.a) + instruction.b;
            }
            if (extent > frame)
            {
                return _rejected(verifier, rule_t::frame_register, index, at);
            }
            *needed = extent > *needed ? extent : *needed;
            switch (info.format)
            {
            case format_t::a_type_immediate:
            case format_t::a_type_constant:
            {
                if (instruction.b >= TYPE_COUNT)
                {
                    return _rejected(verifier, rule_t::load_type, index, at);
                }
                type_t type = static_cast<type_t>(instruction.b);
                if (info.format == format_t::a_type_immediate && !is_canonical(type, extend(type, instruction.word)))
                {
                    return _rejected(verifier, rule_t::immediate, index, at);
                }
                if (info.format == format_t::a_type_constant && instruction.word >= record.constants_count)
                {
                    return _rejected(verifier, rule_t::constant_index, index, at);
                }
                if (info.format == format_t::a_type_constant && !is_canonical(type, verifier->constants[record.constants_first + instruction.word]))
                {
                    return _rejected(verifier, rule_t::constant_bits, index, at);
                }
                break;
            }
            case format_t::ab_immediate:
            {
                // The row's one concrete type, which extends its immediate.
                PYCO_ASSERT(info.result >= type_class_t::boolean && info.result <= type_class_t::float64, "an immediate's row has one type");
                type_t type = static_cast<type_t>(static_cast<uint32_t>(info.result) - static_cast<uint32_t>(type_class_t::boolean));
                if (!is_canonical(type, extend(type, instruction.word)))
                {
                    return _rejected(verifier, rule_t::immediate, index, at);
                }
                break;
            }
            case format_t::branch_registers:
            case format_t::branch_registers_unless:
            case format_t::branch_short:
            case format_t::branch_bool:
            case format_t::branch_bool_unless:
            case format_t::jump:
            {
                int64_t target = target_of(at, words, instruction.word);
                if (!_is_start(verifier, target, count))
                {
                    return _rejected(verifier, rule_t::target, index, at);
                }
                if (!_add_successor(verifier, target))
                {
                    return false;
                }
                break;
            }
            case format_t::switch_table:
            {
                if (instruction.word >= record.tables_count)
                {
                    return _rejected(verifier, rule_t::table_index, index, at);
                }
                const uint32_t *table = verifier->tables + verifier->directory[record.tables_first + instruction.word];
                uint32_t entries = table[2];
                for (uint32_t entry = 0; entry <= entries; entry++)
                {
                    int64_t target = target_of(at, words, entry < entries ? table[4 + entry] : table[3]);
                    if (!_is_start(verifier, target, count))
                    {
                        return _rejected(verifier, rule_t::table_target, index, at);
                    }
                    if (!_add_successor(verifier, target))
                    {
                        return false;
                    }
                }
                break;
            }
            case format_t::call:
            {
                if (instruction.word >= verifier->header->function_count)
                {
                    return _rejected(verifier, rule_t::callee, index, at);
                }
                const _function_record_t &callee = verifier->records[instruction.word];
                if (instruction.b != callee.parameter_count || instruction.c != callee.result_count)
                {
                    return _rejected(verifier, rule_t::call_counts, index, at);
                }
                break;
            }
            case format_t::return_values:
                if (instruction.b != record.result_count)
                {
                    return _rejected(verifier, rule_t::return_count, index, at);
                }
                break;
            case format_t::trap:
                if (instruction.a == 0 || instruction.a >= TRAP_COUNT || (info.traps & trap_bit(static_cast<trap_t>(instruction.a))) == 0)
                {
                    return _rejected(verifier, rule_t::trap_code, index, at);
                }
                break;
            default:
                break;
            }
            // What goes on to the next instruction: all but a jump, a switch, a return and a trap, which falls_off
            // holds to leave a next.
            return _ends(info.format) || _add_successor(verifier, at + words);
        }

        static bool _check_code(_verifier_t *verifier, uint32_t index)
        {
            const _function_record_t &record = verifier->records[index];
            uint32_t count = record.code_count;
            if (!_resized(verifier, count))
            {
                return false;
            }
            // Decoding: each instruction's first word, from the function's first, marked with what the later passes
            // read of it.
            instruction_t instruction = {};
            uint32_t words = 0;
            uint32_t last = 0;
            for (uint32_t at = 0; at < count; at += words)
            {
                if (!_decoded(verifier, index, at, &instruction, &words))
                {
                    return _rejected(verifier, rule_t::decode, index, at);
                }
                const opcode_info_t &info = opcode_info(instruction.opcode);
                bool uncounted = info.format == format_t::step || info.format == format_t::call;
                verifier->marks.data[at] = static_cast<uint8_t>(_START | (uncounted ? _UNCOUNTED : 0) | (info.traps != 0 ? _TRAPS : 0));
                last = at;
            }
            PYCO_UNUSED(_decoded(verifier, index, last, &instruction, &words));
            if (!_ends(opcode_info(instruction.opcode).format))
            {
                return _rejected(verifier, rule_t::falls_off, index, last);
            }
            // The operands, and each instruction's successors.
            uint32_t needed = record.parameter_count > record.result_count ? record.parameter_count : record.result_count;
            for (uint32_t at = 0; at < count; at += words)
            {
                PYCO_UNUSED(_decoded(verifier, index, at, &instruction, &words));
                verifier->first_successor.data[at] = verifier->successors.count;
                if (!_check_operands(verifier, index, at, instruction, words, &needed))
                {
                    return false;
                }
                verifier->end_successor.data[at] = verifier->successors.count;
            }
            // The frame exactly what the code and the signature need, so one program has one frame (AQ12).
            if (record.frame_size != needed)
            {
                return _rejected(verifier, rule_t::frame_exact, index, NO_OFFSET);
            }
            // Every instruction reached from the first (R14), by an explicit worklist.
            verifier->marks.data[0] |= _REACHED;
            bool kept = core::push(&verifier->work, 0u);
            while (kept && verifier->work.count > 0)
            {
                uint32_t at = verifier->work.data[--verifier->work.count];
                for (uint32_t edge = verifier->first_successor.data[at]; edge < verifier->end_successor.data[at] && kept; edge++)
                {
                    uint32_t next = verifier->successors.data[edge];
                    if ((verifier->marks.data[next] & _REACHED) == 0)
                    {
                        verifier->marks.data[next] |= _REACHED;
                        kept = core::push(&verifier->work, next);
                    }
                }
            }
            if (!kept)
            {
                verifier->refused = true;
                return false;
            }
            for (uint32_t at = 0; at < count; at++)
            {
                if ((verifier->marks.data[at] & (_START | _REACHED)) == _START)
                {
                    return _rejected(verifier, rule_t::unreachable, index, at);
                }
            }
            return true;
        }

        // Whether the word at `at` is an instruction of the graph whose cycles counts looks for: all but a step and a
        // call.
        static bool _counted(const _verifier_t *verifier, uint32_t at)
        {
            return (verifier->marks.data[at] & (_START | _UNCOUNTED)) == _START;
        }

        // Whether the word at `at` is left by Kahn's algorithm: an instruction of a cycle without a step, or one that
        // only such a cycle reaches.
        static bool _left(const _verifier_t *verifier, uint32_t at)
        {
            return _counted(verifier, at) && verifier->in_degree.data[at] != 0;
        }

        // Rejects the function at `index`, which Kahn's algorithm left instructions of, at an instruction of a cycle
        // without a step (AQ13): each instruction left has a predecessor left, so a walk back from the lowest one left
        // repeats, and the instruction it repeats at is on a cycle, reported at that cycle's lowest. Linear: one pass
        // over the edges keeps a predecessor of each, and each walk passes an instruction at most once.
        static bool _reject_cycle(_verifier_t *verifier, uint32_t index)
        {
            uint32_t count = verifier->records[index].code_count;
            if (!core::resize(&verifier->work, count))
            {
                verifier->refused = true;
                return false;
            }
            uint32_t lowest = count;
            for (uint32_t at = 0; at < count; at++)
            {
                lowest = lowest == count && _left(verifier, at) ? at : lowest;
                for (uint32_t edge = verifier->first_successor.data[at]; _left(verifier, at) && edge < verifier->end_successor.data[at]; edge++)
                {
                    uint32_t next = verifier->successors.data[edge];
                    if (_left(verifier, next))
                    {
                        verifier->work.data[next] = at;
                    }
                }
            }
            uint32_t at = lowest;
            while ((verifier->marks.data[at] & _SEEN) == 0)
            {
                verifier->marks.data[at] |= _SEEN;
                at = verifier->work.data[at];
            }
            uint32_t on_cycle = at;
            for (uint32_t back = verifier->work.data[at]; back != at; back = verifier->work.data[back])
            {
                on_cycle = back < on_cycle ? back : on_cycle;
            }
            return _rejected(verifier, rule_t::no_step, index, on_cycle);
        }

        // Every cycle passes a step or a call (V14, R3): Kahn's algorithm leaves no instruction of the graph without
        // them, which a cycle would.
        static bool _check_counts(_verifier_t *verifier, uint32_t index)
        {
            uint32_t count = verifier->records[index].code_count;
            uint32_t nodes = 0;
            for (uint32_t at = 0; at < count; at++)
            {
                if (!_counted(verifier, at))
                {
                    continue;
                }
                nodes++;
                for (uint32_t edge = verifier->first_successor.data[at]; edge < verifier->end_successor.data[at]; edge++)
                {
                    uint32_t next = verifier->successors.data[edge];
                    verifier->in_degree.data[next] += _counted(verifier, next) ? 1 : 0;
                }
            }
            core::clear(&verifier->work);
            bool kept = true;
            for (uint32_t at = 0; at < count && kept; at++)
            {
                kept = !_counted(verifier, at) || verifier->in_degree.data[at] != 0 || core::push(&verifier->work, at);
            }
            uint32_t done = 0;
            while (kept && verifier->work.count > 0)
            {
                uint32_t at = verifier->work.data[--verifier->work.count];
                done++;
                for (uint32_t edge = verifier->first_successor.data[at]; edge < verifier->end_successor.data[at] && kept; edge++)
                {
                    uint32_t next = verifier->successors.data[edge];
                    if (_counted(verifier, next) && --verifier->in_degree.data[next] == 0)
                    {
                        kept = core::push(&verifier->work, next);
                    }
                }
            }
            if (!kept)
            {
                verifier->refused = true;
                return false;
            }
            return done == nodes || _reject_cycle(verifier, index);
        }

        // The debug entries, with the block's flag: strictly increasing, each at an instruction's first word, one for
        // each instruction that can trap and none for another (R7, R12), each range in order.
        static bool _check_debug(_verifier_t *verifier, uint32_t index)
        {
            if (!verifier->debug)
            {
                return true;
            }
            const _function_record_t &record = verifier->records[index];
            const debug_entry_t *entries = verifier->entries + record.debug_first;
            uint32_t count = record.code_count;
            for (uint32_t entry = 1; entry < record.debug_count; entry++)
            {
                if (entries[entry].offset <= entries[entry - 1].offset)
                {
                    return _rejected(verifier, rule_t::debug_order, index, entries[entry].offset);
                }
            }
            for (uint32_t entry = 0; entry < record.debug_count; entry++)
            {
                if (!_is_start(verifier, entries[entry].offset, count))
                {
                    return _rejected(verifier, rule_t::debug_offset, index, entries[entry].offset);
                }
            }
            uint32_t next = 0;
            for (uint32_t at = 0; at < count; at++)
            {
                if ((verifier->marks.data[at] & _START) == 0)
                {
                    continue;
                }
                bool noted = next < record.debug_count && entries[next].offset == at;
                next += noted ? 1 : 0;
                if (noted != ((verifier->marks.data[at] & _TRAPS) != 0))
                {
                    return _rejected(verifier, rule_t::debug_missing, index, at);
                }
            }
            for (uint32_t entry = 0; entry < record.debug_count; entry++)
            {
                if (entries[entry].range.start._value > entries[entry].range.end._value)
                {
                    return _rejected(verifier, rule_t::debug_range, index, entries[entry].offset);
                }
            }
            return true;
        }

        verified_t verify(const allocator_t *allocator, const program_t *program, rejection_t *rejection)
        {
            _verifier_t verifier = {
                .program = program,
                .rejection = rejection,
                .refused = false,
                .header = nullptr,
                .records = nullptr,
                .types = nullptr,
                .types_count = 0,
                .constants = nullptr,
                .constants_count = 0,
                .code = nullptr,
                .code_count = 0,
                .directory = nullptr,
                .directory_count = 0,
                .tables = nullptr,
                .tables_count = 0,
                .names = nullptr,
                .names_count = 0,
                .name_index = nullptr,
                .name_index_count = 0,
                .entries = nullptr,
                .entries_count = 0,
                .debug = false,
                .marks = {.allocator = allocator},
                .first_successor = {.allocator = allocator},
                .end_successor = {.allocator = allocator},
                .successors = {.allocator = allocator},
                .in_degree = {.allocator = allocator},
                .work = {.allocator = allocator},
            };
            bool held = _check_block(&verifier) && _check_records(&verifier) && _check_tables(&verifier) && _check_names(&verifier);
            for (uint32_t index = 0; held && index < verifier.header->function_count; index++)
            {
                held = _check_code(&verifier, index) && _check_counts(&verifier, index) && _check_debug(&verifier, index);
            }
            core::destroy(&verifier.marks);
            core::destroy(&verifier.first_successor);
            core::destroy(&verifier.end_successor);
            core::destroy(&verifier.successors);
            core::destroy(&verifier.in_degree);
            core::destroy(&verifier.work);
            if (verifier.refused)
            {
                return verified_t::refused;
            }
            return held ? verified_t::accepted : verified_t::rejected;
        }
    } // namespace bytecode
} // namespace pyco
