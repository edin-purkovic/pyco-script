// bytecode/bytecode_verifier.cpp - verify (bytecode.h, plans/003 08): every rule of rules.inc, in the order rules.inc
// gives, over a block the builder made or a host gave. It reads the block by bounds it checks itself until the block's
// own rules hold, and then through the views those rules make safe. Each function's code is walked with explicit
// worklists (K3): a pass that marks each instruction's first word, one that checks each instruction's operands and
// lists its successors, a walk from the function's first instruction, Kahn's algorithm over the instruction graph with
// every `step` and `call` taken out (R3), each linear in the function's code, and the type dataflow over its blocks
// (R17-R19). Every array is sized exactly before it is filled, never grown by doubling, so `verify`'s scratch has the
// bound bytecode.h gives (R19).

#include "block.h"
#include "charges.h"

namespace pyco_script
{
    namespace bytecode
    {
        // A register's state in the type dataflow (R17, R25): 16 bits, since a reference names its slot (plans/005-data
        // 01 R17).
        using _state_t = uint16_t;

        struct _rule_row_t
        {
            core::string_view_t name;
            core::string_view_t text;
        };

        static const _rule_row_t RULES[] = {
#define PYCO_SCRIPT_RULE(name, description) {core::text(#name), core::text(description)},
#include "rules.inc"
#undef PYCO_SCRIPT_RULE
        };

        uint32_t rule_count()
        {
            return PYCO_SCRIPT_COUNT_OF(RULES);
        }

        core::string_view_t rule_name(rule_t rule)
        {
            return RULES[static_cast<uint32_t>(rule)].name;
        }

        core::string_view_t rule_text(rule_t rule)
        {
            return RULES[static_cast<uint32_t>(rule)].text;
        }

        // Each section's element, in bytes, so its size is a whole number of them. The records' sections are a record's
        // four words (06 R2), a field's one, a slot's three and a struct constant's five (plans/005-data 01 R17, 06
        // R36); the strings' a directory's word and a byte (05 R1); a constant's reference three words (06 R36); the
        // maps' a directory's five words and a byte (07 R15, R22); the signatures' six words and their slots' three
        // (plans/006-abstraction 01 R3); the method tables' three words and their functions' one (02 R3); an inlined
        // call and a run of its rows as they are read (plans/008-speed 03 T3); a declared
        // layout's one, a host's type's one and a host's constant's five (plans/007-boundary 01); a callable function's
        // two (03-2); what a program declares by its rows (05-3). Listed in full, so a section added without its
        // element fails the build, not a block.
        static const uint32_t _ELEMENT_SIZES[] = {sizeof(_function_record_t), sizeof(type_t), sizeof(uint64_t), sizeof(uint32_t), sizeof(uint32_t), sizeof(uint32_t), sizeof(char), _CALLABLE_WORDS * sizeof(uint32_t), sizeof(debug_entry_t), sizeof(parameter_mode_t), sizeof(uint8_t),
                                                  _RECORD_WORDS * sizeof(uint32_t), sizeof(uint32_t), sizeof(slot_t), sizeof(inlined_call_t), sizeof(inlined_run_t), 5 * sizeof(uint32_t), sizeof(uint8_t), sizeof(uint32_t), sizeof(uint8_t),
                                                  sizeof(text_form_t), sizeof(text_child_t), sizeof(text_format_t), sizeof(char), 4 * sizeof(uint32_t), sizeof(uint8_t), 3 * sizeof(uint32_t),
                                                  5 * sizeof(uint32_t), sizeof(uint8_t), _SIGNATURE_WORDS * sizeof(uint32_t), sizeof(slot_t),
                                                  _METHOD_TABLE_WORDS * sizeof(uint32_t), sizeof(uint32_t), sizeof(uint32_t), sizeof(uint32_t), _HOST_CONSTANT_WORDS * sizeof(uint32_t),
                                                  _HOST_FUNCTION_WORDS * sizeof(uint32_t), sizeof(uint32_t), sizeof(uint32_t), _HOST_TRAP_WORDS * sizeof(uint32_t), sizeof(char), sizeof(uint32_t), sizeof(char), _TYPE_DEFAULT_WORDS * sizeof(uint32_t), _MODULE_WORDS * sizeof(uint32_t), _DECLARATION_WORDS * sizeof(uint32_t), _MEMBER_WORDS * sizeof(uint32_t), _DOCUMENTATION_WORDS * sizeof(uint32_t), _ANNOTATION_WORDS * sizeof(uint32_t),
                                                  sizeof(debug_position_t), sizeof(uint8_t)};
        static_assert(PYCO_SCRIPT_COUNT_OF(_ELEMENT_SIZES) == SECTION_COUNT, "an element size for each section");

        // A code word's marks while its function is walked.
        constexpr uint8_t _START = 1u << 0;     // an instruction's first word
        constexpr uint8_t _REACHED = 1u << 1;   // reached from the function's first instruction
        constexpr uint8_t _UNCOUNTED = 1u << 2; // a `step` or a `call`, which counts' graph leaves out
        constexpr uint8_t _TRAPS = 1u << 3;     // an instruction that can trap, with a debug entry (all: every_row)
        constexpr uint8_t _SEEN = 1u << 4;      // passed by the walk back that finds a cycle without a step
        constexpr uint8_t _LEADER = 1u << 5;    // a block's first word, for the type dataflow
        constexpr uint8_t _QUEUED = 1u << 6;    // a block's first word, the block waiting in the dataflow's worklist
        constexpr uint8_t _PROCESSED = 1u << 7; // a block's first word, the block's call carried to its successors

        // A read of a register as its block entered, by the write at `node` of that block: what a rise in that state
        // reaches first.
        struct _read_t
        {
            uint32_t node;
            uint32_t register_index;
        };

        // A place in a root's layout, a record at an offset in it, and its pins (06 R43): those on it and those on it
        // or inside it, each bound for reading and for writing apart; `next` another record's place at the same offset.
        // One place is one node, by whatever targets the function's references reach it (AQ623).
        struct _place_node_t
        {
            uint32_t record;
            uint32_t next;
            uint32_t self_read;
            uint32_t self_writable;
            uint32_t below_read;
            uint32_t below_writable;
        };

        // The pins on a target's place that come by that target (AQ623), by how they were bound (`_pin_t`).
        struct _pin_count_t
        {
            uint32_t bound[3];
        };

        // What a verification held, so the next resumes past it (plans/006-abstraction 04 R3 (b), R19): the header's
        // sections, each check's count of its entries, and the running end of each section's runs there. All zero for
        // a verification from nothing.
        struct _resume_t
        {
            _extent_t sections[SECTION_COUNT];
            uint32_t functions;
            uint32_t records;
            uint32_t signatures;
            uint32_t method_tables;
            uint32_t memory_constants;
            uint32_t strings;
            uint32_t arrays;
            uint32_t maps;
            uint32_t text_forms;
            uint32_t text_formats;
            uint32_t directory;
            uint32_t map_floor;
            uint64_t record_fields;
            uint64_t record_layouts;
            uint64_t memory_bytes;
            uint64_t constant_references;
            uint64_t strings_end;
            uint64_t arrays_end;
            uint64_t maps_end;
            uint64_t map_shapes_end;
            uint64_t text_names;
            uint64_t text_children;
            uint64_t names;
            uint64_t types;
            uint64_t modes;
            uint64_t code;
            uint64_t constants;
            uint64_t tables;
            uint64_t entries;
            uint64_t slots;
            uint64_t inlined;
            uint64_t inlined_runs;
            uint64_t signature_types;
            uint64_t signature_modes;
            uint64_t signature_slots;
            uint64_t table_words;
            uint64_t table_functions;
        };

        struct _verifier_t
        {
            const program_t *program;
            rejection_t *rejection;
            bool refused;
            // The compile-time program's block, laid out with room (`verify_options_t::room`), and a verification that
            // resumes past `from` (`resuming`), the block's own rules held when it was laid out; `resume` what this one
            // holds, each check's ends as it passes, the next one's `from`.
            bool room;
            bool every_row; // every instruction a debug entry (`verify_options_t::every_row`, 006/04 R30)
            bool resuming;
            _resume_t from;
            _resume_t resume;
            const _header_t *header;
            // The sections, once the block's own rules hold.
            const _function_record_t *records;
            const uint8_t *types;
            uint32_t types_count;
            const uint8_t *modes;
            uint32_t modes_count;
            const uint8_t *paths;
            uint32_t paths_size;
            uint32_t path_count; // once _check_paths has read them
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
            // The records and the struct constants (plans/005-data 01 R17), once their sections hold: each record's
            // layout, each field's offset in record_fields' order, and the walk a constant's fields take (K3).
            const uint32_t *record_words; // three a record: its first field, its field count and its kind
            uint32_t record_count;
            // The signatures (plans/006-abstraction 01 R3): six words each, and their slots; and where the functions'
            // runs end in the types and the modes, where the signatures' begin.
            const uint32_t *signatures;
            uint32_t signature_count;
            const slot_t *signature_slots;
            uint32_t signature_slot_count;
            // The method tables (plans/006-abstraction 02 R3): three words each, and their functions.
            const uint32_t *method_tables;
            uint32_t method_table_count;
            const uint32_t *method_table_functions;
            uint32_t method_table_function_count;
            uint64_t types_end;
            uint64_t modes_end;
            const uint32_t *record_fields;
            uint32_t record_field_count;
            uint32_t record_layout_count; // the declared layouts' words
            const slot_t *slots;
            uint32_t slots_count;
            const inlined_call_t *inlined; // the functions' inlined calls and the runs of their rows (008/03 T3)
            uint32_t inlined_count;
            const inlined_run_t *inlined_runs;
            uint32_t runs_count;
            const uint32_t *memory_constants; // five a constant, a node (06 R36)
            uint32_t memory_constant_count;
            const uint8_t *memory_bytes;
            uint32_t memory_bytes_size;
            const uint32_t *constant_references; // three a reference (06 R36)
            uint32_t constant_reference_count;
            const uint32_t *string_directory; // each string's header's offset in `strings` (plans/005-data 05 R1)
            uint32_t string_count;
            const uint8_t *strings;
            uint32_t strings_size;
            // The program's arrays (plans/005-data 06 R1): four words an array, its element's type, its first byte, its
            // length and its size; and while a constant's fields are walked, how many of them its array words may name,
            // the arrays before it (an array's own walk) or every one (a struct constant's).
            const uint32_t *array_directory;
            uint32_t array_count;
            const uint8_t *array_bytes;
            uint32_t array_bytes_size;
            uint32_t arrays_named;
            // The program's maps (plans/005-data 07 R15), four words a map as an array's, its record first; and how
            // many of them a constant's map words may name: none in an array's walk, the maps before it in a map's, or
            // every one in a struct constant's.
            const uint32_t *map_directory;
            uint32_t map_count;
            const uint8_t *map_bytes;
            uint32_t map_bytes_size;
            uint32_t maps_named;
            // The text forms and the formats (plans/005-data 05 R25, R27), and what each form's value is in a record's
            // field or a register: a scalar type, or RECORD_BASE plus a record (a distinct type's its base's).
            const text_form_t *text_forms;
            uint32_t text_form_count;
            const text_child_t *text_children;
            uint32_t text_child_count;
            const text_format_t *text_formats;
            uint32_t text_format_count;
            const char *text_names;
            uint32_t text_names_size;
            core::array_t<uint32_t> text_types;
            // What the program uses of its host (plans/007-boundary 01), and, made where it uses a type: each record's
            // mark, once a type of the host's names it; each form's marks (_HOST_LISTED, _HOST_REACHED); and the forms
            // the walk from the listed ones has reached.
            const uint32_t *host_types;
            uint32_t host_type_count;
            const uint32_t *host_constants;
            uint32_t host_constant_count;
            uint64_t host_constant_names; // where the constants' names end
            const uint32_t *host_functions;
            uint32_t host_function_count;
            const uint32_t *host_function_forms;
            uint32_t host_function_form_count;
            const uint32_t *host_function_traps;
            uint32_t host_function_trap_count;
            const uint32_t *host_traps;
            uint32_t host_trap_count;
            const char *host_names;
            uint32_t host_names_size;
            const uint32_t *entry_forms;
            uint32_t entry_form_count;
            core::array_t<bool> host_records;
            core::array_t<uint8_t> host_marks;
            core::array_t<uint32_t> host_walk;
            core::array_t<layout_t> layouts;
            // Each record's: whether it is a string or holds one (plans/005-data 05 R4).
            core::array_t<bool> counted;
            core::array_t<bool> hashable; // a record a map's key may be (plans/005-data 07 R3)
            // A record an equality's walk may compare: none that is or holds an interface value or a function value by
            // any path the walk takes, an array's element and a map's key and value included (006/02 R20, AQ435).
            core::array_t<bool> equatable;
            // Each array record's mark on the walk of the chains of array records (06 R25): 0 not reached, 1 on the
            // chain being followed, 2 followed to its end.
            core::array_t<uint8_t> chain_marks;
            core::array_t<uint64_t> offsets;
            // Each record's enum, the one record of that kind listing it as a case's payload, or NO_RECORD (C6).
            core::array_t<uint32_t> payload_enumerations;
            core::array_t<uint64_t> walk;
            // A constant map's keys' order as they are sorted, sized to the longest map (plans/005-data 07 R22), and
            // the strings' order as `map_rank_strings` sorts them; with each string's hash under seed 0 and its rank,
            // by its word, so no string is hashed or compared twice (AQ247). Made only where the block has a map.
            core::array_t<uint32_t> map_order;
            core::array_t<uint64_t> string_hashes;
            core::array_t<uint32_t> string_ranks;
            // A node's references' bytes before each, the canonical walk's map from its record into its own bytes (06
            // R36): sized to the most references a constant has.
            core::array_t<uint64_t> reference_before;
            // Each struct constant's mark, 1 when no reference may name it: it is all zero, its own bytes and every
            // node it names, a zero run's form (R35's lowering, (c)); or flat, whose form as a part is a node's
            // (plans/006-abstraction 05 R16). So a part past CONSTANT_INLINE_BYTES has one form beside a reference.
            core::array_t<uint8_t> no_nodes;
            // Each struct constant's mark, 1 once a `constant_address` names it, and those it was set for since the
            // verification began, the list the verified program's places are made from (`_make_places`).
            core::array_t<uint8_t> constant_named;
            core::array_t<uint32_t> named_constants;
            // The function's field targets (plans/005-data 01 R22a, 06 R43): each its root word (a frame slot, a
            // program constant, an element's storage by its array's place), the record of a field in it, that field's
            // offset in the root, its base word, which names an element's array by the target its row bound it in
            // (AQ623), and its place's node, five words, so a reference's state names its record and its place's bytes
            // as well as its slot. Interned by (base, offset), the records at one offset chained in
            // `field_target_next`, since nested records share their first byte.
            core::array_t<uint32_t> field_targets;
            core::array_t<uint32_t> field_target_next;
            core::hash_map_t<uint64_t, uint32_t> field_target_index;
            // The function being walked: each code word's marks, each instruction's successors from `first_successor`
            // to `end_successor` in `successors`, its in-degree in the graph Kahn's algorithm walks, which the type
            // dataflow then reuses for each leader's block, and the walks' worklist, which a cycle without a step
            // reuses for each instruction's predecessor left on one, and the dataflow for its blocks.
            // `instruction_count` is the function's instructions, and `table_named` each of its tables named by a
            // switch (AQ14).
            core::array_t<uint8_t> marks;
            core::array_t<uint32_t> first_successor;
            core::array_t<uint32_t> end_successor;
            core::array_t<uint32_t> successors;
            core::array_t<uint32_t> in_degree;
            core::array_t<uint32_t> work;
            uint32_t instruction_count;
            core::array_t<uint8_t> table_named;
            // The type dataflow's (R19, R25). Each block's first word, then the code's end; the word of its call, the
            // last instruction of a block that calls, or NO_OFFSET; its reads of registers as it entered, by register,
            // from `entering_first`; and for each register of the frame, its state on entering, whether that rose since
            // the block was last walked, and whether the block writes it, two bits in words of 64. Each instruction
            // that writes one value is a node of its block's write graph, kept at its first word: the state it writes,
            // the state last carried to the block's successors when it is its register's last write, its flags, its
            // register, the definitions it reads (an earlier node's word, or _ENTERING and a register), and its users,
            // the nodes reading it, from `users_first`; `stack` holds the nodes waiting to be worked out again.
            core::array_t<uint32_t> block_first;
            // The element references' pins (06 R43): each block's live-in and live-out registers, a bit a register in
            // words of 64, then a block's rows' first words and each row's live-after set.
            core::array_t<uint64_t> pin_live;
            core::array_t<uint32_t> pin_starts;
            core::array_t<uint64_t> pin_after;
            // The function's places (R43, as ruled): a node for each (root, offset, record) that is a field target's or
            // lies on a pinned place's path, with the pins on it and inside it, interned by (root, offset), the records
            // at one offset chained; and each target's own pins, sized as they are asked for.
            core::array_t<_place_node_t> place_nodes;
            core::hash_map_t<uint64_t, uint32_t> place_index;
            core::array_t<_pin_count_t> pin_counts;
            bool audit_pins; // the tests' audit of the pins' counts (`verify_options_t`)
            bool rounds_counted; // whether the function in hand has a round that goes past a `call_inlined` (008/04 U3)
            uint32_t *places; // null, or each function's slots and targets, for a case (`verify_options_t`)
            core::array_t<uint32_t> block_call;
            core::array_t<uint32_t> entering_first;
            core::array_t<_read_t> entering;
            core::array_t<_state_t> in_states;
            core::array_t<uint64_t> dirty;
            core::array_t<uint64_t> written;
            core::array_t<_state_t> node_state;
            core::array_t<_state_t> node_carried;
            core::array_t<uint8_t> node_flags;
            core::array_t<uint8_t> node_register;
            core::array_t<uint32_t> node_reads;
            core::array_t<uint32_t> users_first;
            core::array_t<uint32_t> users;
            core::array_t<uint32_t> stack;
            // The slots' dominance (plans/005-data 01 R18), one array carved exactly: the blocks' graph and its walk,
            // core's dominator work, the tree, and for each slot the tree depth it became written at on the walk's
            // path, with the log that undoes it.
            core::array_t<uint32_t> dominance;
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
            if (program->block == nullptr || program->size < sizeof(_header_t) || reinterpret_cast<uintptr_t>(program->block) % PLACE_ALIGNMENT != 0)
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
            // padding to 16, and the block ends where the last does. The compile-time program's (`room`, 04 R19): each
            // section at a multiple of 16 past the previous one's end, its room after it, the block ending at or past
            // the last's end; a growth's, each at its offset as laid out, no section shrunk, none past the next's
            // offset.
            block_layout_t layout = {};
            bool laid_out = verifier->room || (lay_out_block(sizes, &layout) && layout.size == program->size);
            uint64_t previous = sizeof(_header_t);
            for (uint32_t section = 0; section < SECTION_COUNT && laid_out; section++)
            {
                const _extent_t &extent = header->sections[section];
                if (verifier->room)
                {
                    laid_out = extent.offset % PLACE_ALIGNMENT == 0 && extent.offset >= place_aligned(previous) && uint64_t{extent.offset} + extent.size <= program->size;
                    laid_out = laid_out && (!verifier->resuming || (extent.offset == verifier->from.sections[section].offset && extent.size >= verifier->from.sections[section].size));
                    previous = uint64_t{extent.offset} + extent.size;
                    layout.offsets[section] = extent.offset;
                    layout.sizes[section] = extent.size;
                    continue;
                }
                laid_out = extent.offset == layout.offsets[section];
            }
            if (!laid_out)
            {
                return _rejected(verifier, rule_t::layout, NO_FUNCTION, NO_OFFSET);
            }
            layout.size = verifier->room ? program->size : layout.size;
            // Zeros between the sections, and in the room: read whole at a layout, where a growth's room was read
            // already, its writes only where its sections grew (the equality option reads it whole after each).
            uint32_t at = sizeof(_header_t);
            for (uint32_t section = 0; section <= SECTION_COUNT && !verifier->resuming; section++)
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
            verifier->modes = _view<uint8_t>(verifier, _section_t::modes, &verifier->modes_count);
            verifier->paths = _view<uint8_t>(verifier, _section_t::paths, &verifier->paths_size);
            uint32_t words = 0;
            verifier->record_words = _view<uint32_t>(verifier, _section_t::records, &words);
            verifier->record_count = words / _RECORD_WORDS;
            verifier->record_fields = _view<uint32_t>(verifier, _section_t::record_fields, &verifier->record_field_count);
            PYCO_SCRIPT_UNUSED(_view<uint32_t>(verifier, _section_t::record_layouts, &verifier->record_layout_count));
            verifier->slots = _view<slot_t>(verifier, _section_t::slots, &verifier->slots_count);
            verifier->inlined = _view<inlined_call_t>(verifier, _section_t::inlined_calls, &verifier->inlined_count);
            verifier->inlined_runs = _view<inlined_run_t>(verifier, _section_t::inlined_runs, &verifier->runs_count);
            verifier->memory_constants = _view<uint32_t>(verifier, _section_t::memory_constants, &words);
            verifier->memory_constant_count = words / 5;
            verifier->constant_references = _view<uint32_t>(verifier, _section_t::constant_references, &words);
            verifier->constant_reference_count = words / 3;
            verifier->memory_bytes = _view<uint8_t>(verifier, _section_t::memory_bytes, &verifier->memory_bytes_size);
            verifier->string_directory = _view<uint32_t>(verifier, _section_t::string_directory, &verifier->string_count);
            verifier->strings = _view<uint8_t>(verifier, _section_t::strings, &verifier->strings_size);
            verifier->array_directory = _view<uint32_t>(verifier, _section_t::array_directory, &words);
            verifier->array_count = words / 4;
            verifier->array_bytes = _view<uint8_t>(verifier, _section_t::array_bytes, &verifier->array_bytes_size);
            verifier->map_directory = _view<uint32_t>(verifier, _section_t::map_directory, &words);
            verifier->map_count = words / 5;
            verifier->map_bytes = _view<uint8_t>(verifier, _section_t::map_bytes, &verifier->map_bytes_size);
            verifier->signatures = _view<uint32_t>(verifier, _section_t::signatures, &words);
            verifier->signature_count = words / _SIGNATURE_WORDS;
            verifier->signature_slots = _view<slot_t>(verifier, _section_t::signature_slots, &verifier->signature_slot_count);
            verifier->method_tables = _view<uint32_t>(verifier, _section_t::method_tables, &words);
            verifier->method_table_count = words / _METHOD_TABLE_WORDS;
            verifier->method_table_functions = _view<uint32_t>(verifier, _section_t::method_table_functions, &verifier->method_table_function_count);
            verifier->text_forms = _view<text_form_t>(verifier, _section_t::text_forms, &verifier->text_form_count);
            verifier->text_children = _view<text_child_t>(verifier, _section_t::text_children, &verifier->text_child_count);
            verifier->text_formats = _view<text_format_t>(verifier, _section_t::text_formats, &verifier->text_format_count);
            verifier->text_names = _view<char>(verifier, _section_t::text_names, &verifier->text_names_size);
            verifier->host_types = _view<uint32_t>(verifier, _section_t::host_types, &verifier->host_type_count);
            verifier->host_constants = _view<uint32_t>(verifier, _section_t::host_constants, &words);
            verifier->host_constant_count = words / _HOST_CONSTANT_WORDS;
            verifier->host_functions = _view<uint32_t>(verifier, _section_t::host_functions, &words);
            verifier->host_function_count = words / _HOST_FUNCTION_WORDS;
            verifier->host_function_forms = _view<uint32_t>(verifier, _section_t::host_function_forms, &verifier->host_function_form_count);
            verifier->host_function_traps = _view<uint32_t>(verifier, _section_t::host_function_traps, &verifier->host_function_trap_count);
            verifier->host_traps = _view<uint32_t>(verifier, _section_t::host_traps, &words);
            verifier->host_trap_count = words / _HOST_TRAP_WORDS;
            verifier->host_names = _view<char>(verifier, _section_t::host_names, &verifier->host_names_size);
            verifier->entry_forms = _view<uint32_t>(verifier, _section_t::entry_forms, &verifier->entry_form_count);
            verifier->debug = (header->flags & _HAS_DEBUG) != 0;
            for (uint32_t section = 0; section < SECTION_COUNT; section++)
            {
                verifier->resume.sections[section] = header->sections[section];
            }
            return true;
        }

        // An array of the verifier's state sized to `count`, grown geometrically, since a compile's growths each add a
        // few (04 R19); its new elements zero. False when refused, `refused` set.
        template <typename T>
        static bool _grown_to(_verifier_t *verifier, core::array_t<T> *array, uint32_t count)
        {
            if (!core::reserve_grown(array, count) || !core::resize(array, count))
            {
                verifier->refused = true;
                return false;
            }
            return true;
        }

        // ---- the records and the struct constants (plans/005-data 01 R6, R12, R17) ---------------------------------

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


        // A record's fields, its layout, and a field's offset, once _check_memory_records holds.
        static core::view_t<const uint32_t> _fields_of(const _verifier_t *verifier, uint32_t record)
        {
            return {.data = verifier->record_fields + verifier->record_words[_RECORD_WORDS * record], .count = verifier->record_words[_RECORD_WORDS * record + 1]};
        }

        static bool _is_enumeration(const _verifier_t *verifier, uint32_t record)
        {
            return verifier->record_words[_RECORD_WORDS * record + 2] == static_cast<uint32_t>(record_kind_t::enumeration);
        }

        static bool _is_structure(const _verifier_t *verifier, uint32_t record)
        {
            return verifier->record_words[_RECORD_WORDS * record + 2] == static_cast<uint32_t>(record_kind_t::structure);
        }

        static bool _is_optional(const _verifier_t *verifier, uint32_t record)
        {
            return verifier->record_words[_RECORD_WORDS * record + 2] == static_cast<uint32_t>(record_kind_t::optional);
        }

        static bool _is_string(const _verifier_t *verifier, uint32_t record)
        {
            return verifier->record_words[_RECORD_WORDS * record + 2] == static_cast<uint32_t>(record_kind_t::string);
        }

        static bool _is_array(const _verifier_t *verifier, uint32_t record)
        {
            return verifier->record_words[_RECORD_WORDS * record + 2] == static_cast<uint32_t>(record_kind_t::array);
        }

        static bool _is_fixed(const _verifier_t *verifier, uint32_t record)
        {
            return verifier->record_words[_RECORD_WORDS * record + 2] == static_cast<uint32_t>(record_kind_t::fixed);
        }

        static bool _is_span(const _verifier_t *verifier, uint32_t record)
        {
            return verifier->record_words[_RECORD_WORDS * record + 2] == static_cast<uint32_t>(record_kind_t::span);
        }

        // A function value's record (plans/006-abstraction 01 R1), its signature in its length word.
        static bool _is_function_value(const _verifier_t *verifier, uint32_t record)
        {
            return verifier->record_words[_RECORD_WORDS * record + 2] == static_cast<uint32_t>(record_kind_t::function);
        }

        static uint32_t _signature_of(const _verifier_t *verifier, uint32_t record)
        {
            return verifier->record_words[_RECORD_WORDS * record + 3];
        }

        // A record no field, element, key, value, payload or result may be, and no constant: a span's or a function
        // value's, each a caller's slot of its own (005/07 R23, 006/01 R1).
        static bool _is_interface(const _verifier_t *verifier, uint32_t record)
        {
            return verifier->record_words[_RECORD_WORDS * record + 2] == static_cast<uint32_t>(record_kind_t::interface);
        }

        static bool _is_view(const _verifier_t *verifier, uint32_t record)
        {
            return _is_span(verifier, record) || _is_function_value(verifier, record);
        }

        static bool _is_quaternion(const _verifier_t *verifier, uint32_t record)
        {
            return verifier->record_words[_RECORD_WORDS * record + 2] == static_cast<uint32_t>(record_kind_t::quaternion);
        }

        static bool _is_matrix(const _verifier_t *verifier, uint32_t record)
        {
            return verifier->record_words[_RECORD_WORDS * record + 2] == static_cast<uint32_t>(record_kind_t::matrix);
        }

        static bool _is_map(const _verifier_t *verifier, uint32_t record)
        {
            return verifier->record_words[_RECORD_WORDS * record + 2] == static_cast<uint32_t>(record_kind_t::map);
        }

        static bool _is_vector(const _verifier_t *verifier, uint32_t record)
        {
            return verifier->record_words[_RECORD_WORDS * record + 2] == static_cast<uint32_t>(record_kind_t::vector);
        }

        // Whether a record's bytes hold its fields, each at its offset, so a search by offset may descend into it: a
        // struct's, a vector's, an enum's, an optional's, a fixed array's, by its shape with every shape named
        // (AQ295). A word's, a span's, a function value's and an interface value's fields are types or member words,
        // no place in the slot (AQ262, AQ437).
        static bool _holds_fields(const _verifier_t *verifier, uint32_t record)
        {
            return record_holds_fields(record_shape(static_cast<record_kind_t>(verifier->record_words[_RECORD_WORDS * record + 2])));
        }

        static uint32_t _components_of(const _verifier_t *verifier, uint32_t record, uint32_t *component);

        // Whether a row over a whole collection names one, an array's, a fixed array's or a span's record, of elements
        // that it takes (plans/008-speed 06 V7): a sum of numbers and a fill of scalars their type in the second word's
        // low byte; and 0 there for a sum of vectors, quaternions or matrices, a least and a greatest of numbers or
        // vectors, and a fill of records.
        static bool _takes_the_whole(const _verifier_t *verifier, const instruction_t &instruction)
        {
            const uint32_t named = record_of(instruction);
            if (named >= verifier->record_count || !(_is_array(verifier, named) || _is_fixed(verifier, named) || _is_span(verifier, named)))
            {
                return false;
            }
            const uint32_t element = _fields_of(verifier, named).data[0];
            const uint8_t type = element_type_of(instruction);
            const bool scalar = element < TYPE_COUNT;
            const bool number = scalar && element != static_cast<uint32_t>(type_t::boolean);
            uint32_t component = 0;
            switch (instruction.opcode)
            {
            case opcode_t::whole_sum:
                return number && type == element;
            case opcode_t::whole_fill:
                return scalar && type == element;
            case opcode_t::whole_sum_record:
                return type == 0 && !scalar && _components_of(verifier, element - RECORD_BASE, &component) > 0;
            case opcode_t::whole_least:
            case opcode_t::whole_greatest:
                return type == 0 && (number || (!scalar && _is_vector(verifier, element - RECORD_BASE)));
            default: // whole_fill_record
                return type == 0 && !scalar;
            }
        }

        // Whether a row is a span's (07 R23, R28): its make, its slice, its element's reference or its length.
        static bool _is_span_row(opcode_t opcode)
        {
            return opcode == opcode_t::span_make || opcode == opcode_t::span_make_mutable || opcode == opcode_t::span_slice || opcode == opcode_t::span_slice_mutable || opcode == opcode_t::span_element ||
                   opcode == opcode_t::span_element_mutable || opcode == opcode_t::span_length;
        }

        // A fixed array's length, its record's fourth word (06 R2).
        static uint32_t _fixed_length(const _verifier_t *verifier, uint32_t record)
        {
            return verifier->record_words[_RECORD_WORDS * record + 3];
        }

        // Whether a struct's layout is its host's (plans/007-boundary 01 H5), its fourth word 1 plus its layout's
        // place.
        static bool _is_declared(const _verifier_t *verifier, uint32_t record)
        {
            return _is_structure(verifier, record) && verifier->record_words[_RECORD_WORDS * record + 3] != 0;
        }

        // A field's size: a scalar's or a record's, once the records are laid out.
        static layout_t _type_layout(const _verifier_t *verifier, uint32_t type)
        {
            return type < TYPE_COUNT ? scalar_layout(static_cast<type_t>(type)) : verifier->layouts.data[type - RECORD_BASE];
        }

        static uint64_t _type_size(const _verifier_t *verifier, uint32_t type)
        {
            return _type_layout(verifier, type).size;
        }

        // An optional's presence byte: just past its payload, whose alignment's 1 places it there (plans/005-data 04
        // R5, 20's layout).
        static uint64_t _presence_offset(const _verifier_t *verifier, uint32_t record)
        {
            return verifier->layouts.data[_fields_of(verifier, record).data[0] - RECORD_BASE].size;
        }

        // An optional's value's record, UINT32_MAX for a scalar: its payload's one field (plans/005-data 04 R5).
        static uint32_t _optional_value_record(const _verifier_t *verifier, uint32_t record)
        {
            uint32_t value = _fields_of(verifier, _fields_of(verifier, record).data[0] - RECORD_BASE).data[0];
            return value < TYPE_COUNT ? UINT32_MAX : value - RECORD_BASE;
        }

        static uint64_t _offset_of(const _verifier_t *verifier, uint32_t record, uint32_t field)
        {
            return verifier->offsets.data[verifier->record_words[_RECORD_WORDS * record] + field];
        }

        // Whether `offset` in a struct of `record` is a field of `type`, a scalar, at any depth: a descent through the
        // record holding it, one a level, each level's field found by a binary search, since a record's fields'
        // offsets increase, each field a byte at least (an empty record's one). The descent stops at an enum, whose
        // tag alone, a uint32 at its offset 0, a load reads, and a store nothing (plans/005-data 03 R9, U3); and at an
        // optional for a store, which only a whole write writes, while a load reads its presence, a bool or a uint8, or
        // goes on into its value (plans/005-data 04 R5).
        static bool _field_at(const _verifier_t *verifier, uint32_t record, uint64_t offset, uint32_t type, bool store)
        {
            for (;;)
            {
                // A string's word is no scalar's: read as one, an owned address would be a register's bits (plans/
                // 005-data 05 R2), and written as one, a count unkept; nor an array's, a map's or a span's, whose
                // fields are types, no place in the slot (06 R1, R4; AQ262: a map's int32 key was read and written
                // at 0 through a reference to the map's own slot); nor a function value's or an interface value's
                // pair, an interface's fields its members' words (AQ437: the last member's word was read as the type
                // at 0, so a scalar store into the block's word was admitted). By the shape, every shape named.
                if (!_holds_fields(verifier, record))
                {
                    return false;
                }
                if (_is_enumeration(verifier, record))
                {
                    return !store && offset == 0 && type == static_cast<uint32_t>(type_t::uint32);
                }
                if (_is_optional(verifier, record))
                {
                    if (store)
                    {
                        return false;
                    }
                    if (offset == _presence_offset(verifier, record))
                    {
                        return type == static_cast<uint32_t>(type_t::boolean) || type == static_cast<uint32_t>(type_t::uint8);
                    }
                    record = _fields_of(verifier, record).data[0] - RECORD_BASE; // its value, at 0
                    continue;
                }
                if (_is_fixed(verifier, record))
                {
                    // The element the offset falls in, by a division (06 R2): a constant index folded to an offset.
                    uint32_t element = _fields_of(verifier, record).data[0];
                    uint64_t size = _type_size(verifier, element);
                    if (offset >= size * _fixed_length(verifier, record))
                    {
                        return false;
                    }
                    if (element < TYPE_COUNT)
                    {
                        return offset % size == 0 && element == type;
                    }
                    record = element - RECORD_BASE;
                    offset %= size;
                    continue;
                }
                core::view_t<const uint32_t> fields = _fields_of(verifier, record);
                // The last field starting at or before `offset`.
                uint32_t low = 0;
                uint32_t high = fields.count;
                while (low < high)
                {
                    uint32_t middle = low + (high - low) / 2;
                    if (_offset_of(verifier, record, middle) <= offset)
                    {
                        low = middle + 1;
                    }
                    else
                    {
                        high = middle;
                    }
                }
                if (low == 0)
                {
                    return false;
                }
                uint64_t at = _offset_of(verifier, record, low - 1);
                uint32_t held = fields.data[low - 1];
                if (held < TYPE_COUNT)
                {
                    return at == offset && held == type;
                }
                uint32_t inner = held - RECORD_BASE;
                if (offset >= at + verifier->layouts.data[inner].size)
                {
                    return false;
                }
                record = inner;
                offset -= at;
            }
        }

        // A field's bits as a register holds them, from its bytes: a signed type's sign-extended.
        static uint64_t _field_bits(const uint8_t *at, type_t type)
        {
            uint32_t width = static_cast<uint32_t>(scalar_layout(type).size);
            uint64_t bits = 0;
            memcpy(&bits, at, width);
            if (is_signed(type) && width < 8 && ((bits >> (8 * width - 1)) & 1) != 0)
            {
                bits |= ~uint64_t{0} << (8 * width);
            }
            return bits;
        }

        // Whether the bytes from `first` to `end` are all zero.
        static bool _zero_between(const uint8_t *bytes, uint64_t first, uint64_t end)
        {
            for (uint64_t at = first; at < end; at++)
            {
                if (bytes[at] != 0)
                {
                    return false;
                }
            }
            return true;
        }

        // A struct constant's node as the canonical walk reads it (plans/005-data 06 R36): its own bytes, its record's
        // in offset order with every referenced range left out, and its references, three words each in offset order
        // and apart (held before the walk); `next` the first reference the walk has not passed. A constant of no
        // reference, and an array's or a map's element, are their bytes whole, every one of them read here: a flat
        // constant (plans/006-abstraction 05 R16), whose parts past CONSTANT_INLINE_BYTES are its own bytes too, which
        // the walk marks `flat` where it meets one. So a value has two forms at most, told apart by the references
        // alone (AQ67), and a node is never flat (`_check_memory_records`), or it would have a third.
        struct _node_t
        {
            const uint8_t *bytes;
            const uint32_t *references;
            uint32_t count;
            uint32_t next;
            bool flat;
        };

        // A reference's bytes in its record: its node's record's size, or a zero run's count.
        static uint64_t _reference_size(const _verifier_t *verifier, const uint32_t *reference)
        {
            return reference[1] == MEMORY_CONSTANT_ZERO ? reference[2] : verifier->layouts.data[reference[2]].size;
        }

        // How many of the node's references start at or before `offset`, by halving.
        static uint32_t _references_from(const _node_t &node, uint64_t offset)
        {
            uint32_t low = 0;
            uint32_t high = node.count;
            while (low < high)
            {
                uint32_t middle = low + (high - low) / 2;
                if (node.references[3 * middle] <= offset)
                {
                    low = middle + 1;
                }
                else
                {
                    high = middle;
                }
            }
            return low;
        }

        // A program string's length, from its header, once `_check_strings` holds (rule 1, 06-2b: a constant names no
        // empty string).
        static uint32_t _string_length(const _verifier_t *verifier, uint32_t index)
        {
            string_header_t header = {};
            memcpy(&header, verifier->strings + verifier->string_directory[index], sizeof(header));
            return header.length;
        }

        // The node's record's byte at `offset` into `*byte`: its own byte past the references before it, found by
        // halving, so a read costs the log of the references; false inside any reference, which no field's read
        // enters (AQ180: a zero run stands only where no field is).
        static bool _node_byte(const _verifier_t *verifier, const _node_t &node, uint64_t offset, uint8_t *byte)
        {
            uint32_t low = _references_from(node, offset);
            // `low` references start at or before it; those wholly before it are skipped, and the last may hold it.
            if (low > 0)
            {
                const uint32_t *last = node.references + 3 * (low - 1);
                if (offset < last[0] + _reference_size(verifier, last))
                {
                    return false;
                }
            }
            *byte = node.bytes[offset - (low == 0 ? 0 : verifier->reference_before.data[low])];
            return true;
        }

        // `size` bytes of the node's record from `offset`, little-endian, into `out`; false inside a node reference.
        static bool _node_read(const _verifier_t *verifier, const _node_t &node, uint64_t offset, uint32_t size, void *out)
        {
            uint8_t *into = static_cast<uint8_t *>(out);
            for (uint32_t at = 0; at < size; at++)
            {
                if (!_node_byte(verifier, node, offset + at, into + at))
                {
                    return false;
                }
            }
            return true;
        }

        // Whether the node's own bytes are zero from `first` to `end`, with no reference in the range (AQ180): a zero
        // run is taken whole where the walk meets it, at an enum's union tail, never byte by byte, so a gap costs its
        // own bytes and one search, and the walk's gaps, apart and in increasing order, read each own byte once.
        static bool _node_zero(const _verifier_t *verifier, const _node_t &node, uint64_t first, uint64_t end)
        {
            if (first >= end)
            {
                return true;
            }
            uint32_t low = _references_from(node, first);
            // The reference that starts at or before `first` must end by it, and the next must start at `end` or
            // after.
            if (low > 0 && first < node.references[3 * (low - 1)] + _reference_size(verifier, node.references + 3 * (low - 1)))
            {
                return false;
            }
            if (low < node.count && node.references[3 * low] < end)
            {
                return false;
            }
            const uint8_t *own = node.bytes + (first - (low == 0 ? 0 : verifier->reference_before.data[low]));
            for (uint64_t at = 0; at < end - first; at++)
            {
                if (own[at] != 0)
                {
                    return false;
                }
            }
            return true;
        }

        // The walk at a record field of `record` at `at` (plans/005-data 06 R36): true when the next reference is a
        // node of that record starting there, which it steps over.
        static bool _steps_over(_node_t *node, uint64_t at, uint32_t record)
        {
            if (node->next < node->count && node->references[3 * node->next] == at && node->references[3 * node->next + 1] != MEMORY_CONSTANT_ZERO && node->references[3 * node->next + 2] == record)
            {
                node->next++;
                return true;
            }
            return false;
        }

        // The walk at a span of zeros no field covers, an enum's union tail from its case's payload's end to the enum's
        // (AQ180) or an empty optional's value before its presence (AQ181), in AQ67's one form: past
        // CONSTANT_INLINE_BYTES it is the next reference, a zero run covering it exactly, taken whole, or in a node of
        // no reference its own bytes; else its own bytes. Its own bytes are read here, every one of them zero. False
        // when the span is not its form.
        static bool _zero_span(const _verifier_t *verifier, _node_t *node, uint64_t first, uint64_t end)
        {
            if (end - first <= CONSTANT_INLINE_BYTES || node->count == 0)
            {
                node->flat = node->flat || end - first > CONSTANT_INLINE_BYTES;
                return _node_zero(verifier, *node, first, end);
            }
            const uint32_t *reference = node->references + 3 * node->next;
            if (node->next < node->count && reference[0] == first && reference[1] == MEMORY_CONSTANT_ZERO && reference[2] == end - first)
            {
                node->next++;
                return true;
            }
            return false;
        }

        // Whether a struct constant of `record` at `bytes` has one form (AQ67): every field canonical for its type, and
        // every byte no field covers, its padding and an empty record's byte, zero; an enum's tag one of its cases, and
        // every byte its case's payload does not cover zero (plans/005-data 03 U4). The walk takes the fields in
        // increasing offset, on the walk's stack, a level an entry (K3, R21), and reads each byte once, so the whole
        // is linear in the section.
        static bool _canonical_fields(_verifier_t *verifier, uint32_t record, _node_t *node)
        {
            uint64_t covered = 0; // the bytes read: to the last field's end, or to where the last record starts
            verifier->walk.count = 0;
            verifier->walk.data[verifier->walk.count++] = uint64_t(record) << 32;
            verifier->walk.data[verifier->walk.count++] = 0;
            while (verifier->walk.count > 0)
            {
                uint64_t &top = verifier->walk.data[verifier->walk.count - 2];
                uint64_t base = verifier->walk.data[verifier->walk.count - 1];
                uint32_t held = static_cast<uint32_t>(top >> 32);
                uint32_t field = static_cast<uint32_t>(top);
                core::view_t<const uint32_t> fields = _fields_of(verifier, held);
                // Every shape a constant may hold named, a span's refused (AQ295): word, enum, optional and fixed
                // below, the fields' last.
                if (!record_may_be_constant(record_shape(static_cast<record_kind_t>(verifier->record_words[_RECORD_WORDS * held + 2]))))
                {
                    return false;
                }
                if (_is_string(verifier, held) || _is_array(verifier, held) || _is_map(verifier, held))
                {
                    // A string's word is its string's index among the program's (plans/005-data 05 W5); an array's, an
                    // array's index among those this walk may name, whose element's type is the record's (06 R1); a
                    // map's, a map's index among those this walk may name, of the record's own (07 R15).
                    uint64_t word = 0;
                    if (!_node_read(verifier, *node, base, sizeof(word), &word))
                    {
                        return false;
                    }
                    // 0 the empty one, else its index plus 1 naming one that is not empty, so the empty one has one
                    // form (rule 1, 06-2b; AQ67).
                    bool named = word == 0 || (_is_string(verifier, held)  ? word - 1 < verifier->string_count && _string_length(verifier, static_cast<uint32_t>(word - 1)) > 0
                                               : _is_array(verifier, held) ? word - 1 < verifier->arrays_named && verifier->array_directory[4 * (word - 1)] == fields.data[0] && verifier->array_directory[4 * (word - 1) + 2] > 0
                                               : _is_map(verifier, held)   ? word - 1 < verifier->maps_named && verifier->map_directory[5 * (word - 1)] == held && verifier->map_directory[5 * (word - 1) + 2] > 0
                                                                           : false); // a word's three kinds named (AQ295)
                    if (!_node_zero(verifier, *node, covered, base) || !named)
                    {
                        return false;
                    }
                    covered = base + sizeof(word);
                    verifier->walk.count -= 2;
                    continue;
                }
                // A fixed array's fields are its elements, each its element's type at its multiple of the element's
                // size (06 R2): the walk reads them as a struct's, within the node's own bytes, which its record's size
                // bounds (a field holding a fixed array past CONSTANT_INLINE_BYTES is a reference, never entered).
                bool fixed = _is_fixed(verifier, held);
                if (field == (fixed ? _fixed_length(verifier, held) : fields.count) && !_is_optional(verifier, held))
                {
                    if (_is_enumeration(verifier, held))
                    {
                        // Its case's payload walked: the union's tail after it, its own bytes or a zero run whole.
                        uint32_t tag = 0;
                        PYCO_SCRIPT_UNUSED(_node_read(verifier, *node, base, sizeof(tag), &tag)); // read when it was entered
                        uint64_t payload_end = base + _offset_of(verifier, held, tag) + verifier->layouts.data[fields.data[tag] - RECORD_BASE].size;
                        uint64_t end = base + verifier->layouts.data[held].size;
                        if (!_node_zero(verifier, *node, covered, payload_end) || !_zero_span(verifier, node, payload_end, end))
                        {
                            return false;
                        }
                        covered = end;
                    }
                    verifier->walk.count -= 2;
                    continue;
                }
                if (_is_optional(verifier, held))
                {
                    // An optional's presence 0 or 1, its value walked when it is 1 and all zero when it is 0, then the
                    // presence byte itself (plans/005-data 04 R5): its next field 0, 1 once its value is walked, and
                    // `fields.count` (1) never, since it is ended here.
                    uint64_t presence = base + _presence_offset(verifier, held);
                    uint8_t present = 0;
                    if (!_node_byte(verifier, *node, presence, &present))
                    {
                        return false;
                    }
                    if (field == 0)
                    {
                        top = uint64_t(held) << 32 | 1;
                        if (present > 1 || !_node_zero(verifier, *node, covered, base))
                        {
                            return false;
                        }
                        if (present == 0)
                        {
                            // Its value all zero, whatever its type, an interface's among them: a zero run past the
                            // inline bytes, else its own bytes (AQ181).
                            if (!_zero_span(verifier, node, base, presence))
                            {
                                return false;
                            }
                            covered = presence;
                            continue;
                        }
                        PYCO_SCRIPT_ASSERT(verifier->walk.count + 2 <= verifier->walk.capacity, "a record's nesting within RECORD_DEPTH_MAXIMUM (record_depth)");
                        verifier->walk.data[verifier->walk.count++] = uint64_t(fields.data[0] - RECORD_BASE) << 32;
                        verifier->walk.data[verifier->walk.count++] = base;
                        continue;
                    }
                    if (!_node_zero(verifier, *node, covered, presence))
                    {
                        return false;
                    }
                    covered = presence + 1;
                    verifier->walk.count -= 2;
                    continue;
                }
                if (_is_enumeration(verifier, held))
                {
                    // An enum's tag of one of its cases, then that case's payload alone, so every other byte of the
                    // union is zero by the walk's next gap (U4).
                    top = uint64_t(held) << 32 | fields.count;
                    uint32_t tag = 0;
                    if (!_node_read(verifier, *node, base, sizeof(tag), &tag))
                    {
                        return false;
                    }
                    if (!_node_zero(verifier, *node, covered, base) || tag >= fields.count)
                    {
                        return false;
                    }
                    covered = base + sizeof(tag);
                    PYCO_SCRIPT_ASSERT(verifier->walk.count + 2 <= verifier->walk.capacity, "a record's nesting within RECORD_DEPTH_MAXIMUM (record_depth)");
                    verifier->walk.data[verifier->walk.count++] = uint64_t(fields.data[tag] - RECORD_BASE) << 32;
                    verifier->walk.data[verifier->walk.count++] = base + _offset_of(verifier, held, tag);
                    continue;
                }
                top++;
                uint64_t at = fixed ? base + uint64_t{field} * _type_size(verifier, fields.data[0]) : base + _offset_of(verifier, held, field);
                uint32_t type = fields.data[fixed ? 0 : field];
                if (type < TYPE_COUNT)
                {
                    uint8_t scalar[8] = {};
                    if (!_node_zero(verifier, *node, covered, at) || !_node_read(verifier, *node, at, static_cast<uint32_t>(scalar_layout(static_cast<type_t>(type)).size), scalar) ||
                        !is_canonical(static_cast<type_t>(type), _field_bits(scalar, static_cast<type_t>(type))))
                    {
                        return false;
                    }
                    covered = at + scalar_layout(static_cast<type_t>(type)).size;
                    continue;
                }
                // A record field past CONSTANT_INLINE_BYTES is a node reference of its record starting there, held as a
                // node, stepped over (06 R36); one at most that is its own bytes, walked (AQ67's one form, AQ180).
                if (!_node_zero(verifier, *node, covered, at))
                {
                    return false;
                }
                covered = at; // read, though a record of no field moves it no further (AQ654: each read them all again)
                // Or, all zero, a zero run covering it exactly (R35's lowering, (c)), never a node, which is never all
                // zero. In a node of no reference it is walked too, whatever its size (006/05 R16).
                bool past = verifier->layouts.data[type - RECORD_BASE].size > CONSTANT_INLINE_BYTES;
                node->flat = node->flat || (past && node->count == 0);
                if (past && node->count > 0)
                {
                    if (!_steps_over(node, at, type - RECORD_BASE) && !_zero_span(verifier, node, at, at + verifier->layouts.data[type - RECORD_BASE].size))
                    {
                        return false;
                    }
                    covered = at + verifier->layouts.data[type - RECORD_BASE].size;
                    continue;
                }
                PYCO_SCRIPT_ASSERT(verifier->walk.count + 2 <= verifier->walk.capacity, "a record's nesting within RECORD_DEPTH_MAXIMUM (record_depth)");
                verifier->walk.data[verifier->walk.count++] = uint64_t(type - RECORD_BASE) << 32;
                verifier->walk.data[verifier->walk.count++] = at;
            }
            // Every reference taken, and every byte past the last field zero.
            return _node_zero(verifier, *node, covered, verifier->layouts.data[record].size) && node->next == node->count;
        }

        // The strings (plans/005-data 05 R1, R10), each where the directory says, at the next multiple of 8 after the
        // previous with zeros between: a header of the program's count, its capacity its length, below 2^31 bytes,
        // then its bytes, valid UTF-8 (the one scalar check, its walk linear in the section), the last ending it.
        static bool _check_strings(_verifier_t *verifier)
        {
            uint64_t end = verifier->from.strings_end;
            for (uint32_t index = verifier->from.strings; index < verifier->string_count; index++)
            {
                uint64_t first = (end + 7) & ~uint64_t{7};
                bool held = verifier->string_directory[index] == first && first + sizeof(string_header_t) <= verifier->strings_size;
                for (uint64_t at = end; at < first && held; at++)
                {
                    held = verifier->strings[at] == 0;
                }
                string_header_t header = {};
                if (held)
                {
                    memcpy(&header, verifier->strings + first, sizeof(header));
                }
                const char *bytes = reinterpret_cast<const char *>(verifier->strings + first + sizeof(header));
                held = held && header.count == STRING_PROGRAMS && header.capacity == header.length && header.length <= STRING_BYTES_MAXIMUM && first + sizeof(header) + header.length <= verifier->strings_size &&
                       core::valid_utf8_length(bytes, header.length) == header.length;
                if (!held)
                {
                    return _rejected(verifier, rule_t::string_pool, NO_FUNCTION, NO_OFFSET);
                }
                end = first + sizeof(header) + header.length;
            }
            if (end != verifier->strings_size)
            {
                return _rejected(verifier, rule_t::string_pool, NO_FUNCTION, NO_OFFSET);
            }
            verifier->resume.strings = verifier->string_count;
            verifier->resume.strings_end = end;
            return true;
        }

        // A program's array (plans/005-data 06 R1), where the directory says: its element's type a scalar or a record,
        // its length at most ARRAY_LENGTH_MAXIMUM, its size its length times its element's size, both in 64 bits before
        // the check, empty exactly when its length is 0; its bytes at the next multiple of 8 after the previous array's
        // `*end`, zeros between, so the ranges are disjoint, in order and cover the section (with `_check_constants`'
        // tail), and the copy `verify` makes is bounded by the block (canonical, the auditor's addition at 06-1's
        // design). Each element is canonical for its type, a record's as a struct constant's fields are, its words
        // naming the arrays and maps made before it alone (`arrays_named`, `maps_named`; 07 R22), so none holds itself.
        static bool _check_array(_verifier_t *verifier, uint32_t index, uint64_t *end)
        {
            const uint32_t *entry = verifier->array_directory + 4 * index;
            uint32_t element = entry[0];
            bool scalar = element < TYPE_COUNT;
            bool typed = scalar || (element >= RECORD_BASE && element - RECORD_BASE < verifier->record_count);
            uint64_t stride = !typed ? 0 : (scalar ? scalar_layout(static_cast<type_t>(element)).size : verifier->layouts.data[element - RECORD_BASE].size);
            uint64_t first = (*end + 7) & ~uint64_t{7};
            bool held = typed && entry[2] <= ARRAY_LENGTH_MAXIMUM && uint64_t{entry[3]} == uint64_t{entry[2]} * stride && entry[1] == first && first + entry[3] <= verifier->array_bytes_size;
            held = held && _zero_between(verifier->array_bytes, *end, first);
            for (uint32_t at = 0; at < entry[2] && held; at++)
            {
                const uint8_t *bytes = verifier->array_bytes + first + at * stride;
                _node_t whole = {.bytes = bytes, .references = nullptr, .count = 0, .next = 0, .flat = false};
                held = scalar ? is_canonical(static_cast<type_t>(element), _field_bits(bytes, static_cast<type_t>(element))) : _canonical_fields(verifier, element - RECORD_BASE, &whole);
            }
            if (!held)
            {
                return _rejected(verifier, rule_t::array_pool, NO_FUNCTION, NO_OFFSET);
            }
            *end = first + entry[3];
            return true;
        }

        // Whether `count` values of `type` from `bytes` are each canonical, a record's as a struct constant's fields
        // are.
        static bool _canonical_run(_verifier_t *verifier, uint32_t type, const uint8_t *bytes, uint32_t count)
        {
            uint64_t stride = _type_size(verifier, type);
            for (uint32_t at = 0; at < count; at++)
            {
                const uint8_t *value = bytes + at * stride;
                _node_t whole = {.bytes = value, .references = nullptr, .count = 0, .next = 0, .flat = false};
                if (type < TYPE_COUNT ? !is_canonical(static_cast<type_t>(type), _field_bits(value, static_cast<type_t>(type))) : !_canonical_fields(verifier, type - RECORD_BASE, &whole))
                {
                    return false;
                }
            }
            return true;
        }

        // Whether key `left` of a constant map sorts before key `right`, in the loader's order: by its stored hash
        // under seed 0, then the key order (`map_keys_order`) between keys of one hash; on the block's own bytes, its
        // strings named by index and ranked, so a comparison reads no string's bytes (R22's one verdict, AQ247).
        struct _key_sort_t
        {
            map_keys_t keys;
            uint32_t type;
            const uint8_t *first;
            uint64_t size;
            uint32_t *order;
        };

        static int32_t _key_order(const _key_sort_t &sort, uint32_t left, uint32_t right)
        {
            const uint8_t *one = sort.first + left * sort.size;
            const uint8_t *other = sort.first + right * sort.size;
            uint64_t one_hash = map_hash(sort.keys, sort.type, one, 0) | 1;
            uint64_t other_hash = map_hash(sort.keys, sort.type, other, 0) | 1;
            if (one_hash != other_hash)
            {
                return one_hash < other_hash ? -1 : 1;
            }
            return map_keys_order(sort.keys, sort.type, one, other);
        }

        static void _sift_keys(const _key_sort_t &sort, uint32_t root, uint32_t count)
        {
            uint32_t *order = sort.order;
            for (;;)
            {
                uint64_t child = 2 * uint64_t{root} + 1;
                if (child >= count)
                {
                    return;
                }
                if (child + 1 < count && _key_order(sort, order[child], order[child + 1]) < 0)
                {
                    child++;
                }
                if (_key_order(sort, order[root], order[child]) >= 0)
                {
                    return;
                }
                uint32_t swapped = order[root];
                order[root] = order[child];
                order[child] = swapped;
                root = static_cast<uint32_t>(child);
            }
        }

        // A constant map's directory entry, held to the section before any of its bytes is read or any scratch is sized
        // by its length (AQ246): its record a map's, its length at most MAP_LENGTH_MAXIMUM, its size its keys' size
        // rounded up to 8 and then its values', both in 64 bits, and its range at the next multiple of 8 after `end`,
        // within the section; and the block the loader builds of it within MAP_BYTES_MAXIMUM, as the run's are. Every
        // key and value is at least a byte (an empty record's one), so a held length is at most the section's bytes.
        struct _map_shape_t
        {
            bool held;
            uint32_t key;
            uint32_t value;
            uint64_t first;
            uint64_t key_size;
            uint64_t values_at;
            uint64_t size;
        };

        static _map_shape_t _map_shape(const _verifier_t *verifier, uint32_t index, uint64_t end)
        {
            const uint32_t *entry = verifier->map_directory + 5 * index;
            _map_shape_t shape = {.first = (end + 7) & ~uint64_t{7}};
            shape.held = entry[0] < verifier->record_count && _is_map(verifier, entry[0]) && entry[1] == shape.first && entry[2] <= MAP_LENGTH_MAXIMUM;
            shape.key = shape.held ? _fields_of(verifier, entry[0]).data[0] : 0;
            shape.value = shape.held ? _fields_of(verifier, entry[0]).data[1] : 0;
            shape.key_size = shape.held ? _type_size(verifier, shape.key) : 0;
            shape.values_at = map_values_offset(entry[2], shape.key_size);
            shape.size = entry[2] == 0 ? 0 : shape.values_at + uint64_t{entry[2]} * (shape.held ? _type_size(verifier, shape.value) : 0);
            shape.held = shape.held && uint64_t{entry[3]} == shape.size && shape.first + shape.size <= verifier->map_bytes_size;
            if (shape.held && entry[2] > 0)
            {
                uint64_t entry_bytes = 0;
                uint64_t value_offset = 0;
                map_entry_layout_of(_type_layout(verifier, shape.key), _type_layout(verifier, shape.value), &entry_bytes, &value_offset);
                shape.held = map_block_bytes(entry[2], entry_bytes, map_index_bits(entry[2])) <= MAP_BYTES_MAXIMUM;
            }
            return shape;
        }

        // A program's map (plans/005-data 07 R15), where the directory says, as an array is: its record a map's, its
        // length at most MAP_LENGTH_MAXIMUM, empty exactly when its length is 0, its size its keys' size rounded up to
        // 8 and then its values', both in 64 bits before the check; its bytes at the next multiple of 8 after the
        // previous map's `*end`, zeros between and after its keys. Each key and value is canonical for its type, its
        // words naming the arrays and maps made before it alone (R22). No two of its keys are equal: its keys sorted in
        // the loader's order (`_key_order`), a heap's sort in `map_order`, n log n whatever they hash to, its strings'
        // hashes and ranks looked up (AQ247), and each held unequal to the next, so the check-only verifier and the
        // loader give one verdict (R22).
        static bool _check_map(_verifier_t *verifier, uint32_t index, uint64_t *end)
        {
            const uint32_t *entry = verifier->map_directory + 5 * index;
            _map_shape_t shape = _map_shape(verifier, index, *end);
            uint32_t key = shape.key;
            uint32_t value = shape.value;
            uint64_t first = shape.first;
            uint64_t key_size = shape.key_size;
            uint64_t keys_end = uint64_t{entry[2]} * key_size;
            uint64_t values_at = shape.values_at;
            uint64_t size = shape.size;
            bool held = shape.held && _zero_between(verifier->map_bytes, *end, first) && _zero_between(verifier->map_bytes, first + keys_end, first + values_at);
            held = held && _canonical_run(verifier, key, verifier->map_bytes + first, entry[2]) && _canonical_run(verifier, value, verifier->map_bytes + first + values_at, entry[2]);
            if (held && entry[2] > 1)
            {
                uint32_t *order = verifier->map_order.data;
                _key_sort_t sort = {.keys = {.program = verifier->program,
                                             .wide = verifier->offsets.data,
                                             .narrow = nullptr,
                                             .indexed = true,
                                             .string_hashes = verifier->string_hashes.data,
                                             .string_ranks = verifier->resuming ? nullptr : verifier->string_ranks.data},
                                    .type = key,
                                    .first = verifier->map_bytes + first,
                                    .size = key_size,
                                    .order = order};
                for (uint32_t at = 0; at < entry[2]; at++)
                {
                    order[at] = at;
                }
                for (uint32_t root = entry[2] / 2; root > 0; root--)
                {
                    _sift_keys(sort, root - 1, entry[2]);
                }
                for (uint32_t count = entry[2]; count > 1; count--)
                {
                    uint32_t largest = order[0];
                    order[0] = order[count - 1];
                    order[count - 1] = largest;
                    _sift_keys(sort, 0, count - 1);
                }
                for (uint32_t at = 1; at < entry[2] && held; at++)
                {
                    held = _key_order(sort, order[at - 1], order[at]) != 0;
                }
            }
            if (!held)
            {
                return _rejected(verifier, rule_t::map_pool, NO_FUNCTION, NO_OFFSET);
            }
            *end = first + size;
            return true;
        }

        // The program's arrays and maps in the one order they are made in (plans/005-data 07 R22): each map after the
        // arrays its directory's fifth word counts, which never falls from one map to the next nor passes the arrays'
        // count; so a map is checked once that many arrays are, and each constant names those checked before it. Each
        // section's last end rounded up to 8 is its end, zeros between.
        static bool _check_constants(_verifier_t *verifier)
        {
            // Every map's directory entry held to the section first, so the keys' order is sized by a length the
            // block's bytes hold (AQ246).
            uint32_t longest = 0;
            uint32_t floor = verifier->from.map_floor;
            uint64_t shape_end = verifier->from.map_shapes_end;
            for (uint32_t map = verifier->from.maps; map < verifier->map_count; map++)
            {
                const uint32_t *entry = verifier->map_directory + 5 * map;
                _map_shape_t shape = _map_shape(verifier, map, shape_end);
                if (entry[4] < floor || entry[4] > verifier->array_count || !shape.held)
                {
                    return _rejected(verifier, rule_t::map_pool, NO_FUNCTION, NO_OFFSET);
                }
                floor = entry[4];
                shape_end = shape.first + shape.size;
                longest = entry[2] > longest ? entry[2] : longest;
            }
            // The strings ranked once for every map's keys (AQ247), the order's room the larger of the two sorts'. The
            // compile-time program keeps every string's hash, a growth's hashed as it comes, and a growth's maps order
            // their strings by hash, length and bytes, the ranks' order, with no ranks (04 R3 (b)).
            uint32_t words = verifier->map_count > 0 || verifier->room ? verifier->string_count + 1 : 0;
            uint32_t ranked = verifier->map_count > 0 && !verifier->resuming ? words : 0;
            if (!core::resize(&verifier->map_order, longest > ranked ? longest : ranked) || !_grown_to(verifier, &verifier->string_hashes, words) || !core::resize(&verifier->string_ranks, ranked))
            {
                verifier->refused = true;
                return false;
            }
            if (ranked > 0)
            {
                map_rank_strings(verifier->program, verifier->string_hashes.data, verifier->string_ranks.data, verifier->map_order.data);
            }
            for (uint32_t word = verifier->resuming ? verifier->from.strings + 1 : 0; ranked == 0 && word < words; word++)
            {
                const string_header_t *held = word == 0 ? nullptr : string(verifier->program, word - 1);
                verifier->string_hashes.data[word] = held == nullptr ? core::hash_bytes(nullptr, 0, 0) : core::hash_bytes(reinterpret_cast<const uint8_t *>(held + 1), held->length, 0);
            }
            uint64_t array_end = verifier->from.arrays_end;
            uint64_t map_end = verifier->from.maps_end;
            uint32_t array = verifier->from.arrays;
            uint32_t map = verifier->from.maps;
            while (array < verifier->array_count || map < verifier->map_count)
            {
                verifier->arrays_named = array;
                verifier->maps_named = map;
                if (map < verifier->map_count && verifier->map_directory[5 * map + 4] <= array)
                {
                    if (!_check_map(verifier, map++, &map_end))
                    {
                        return false;
                    }
                    continue;
                }
                if (!_check_array(verifier, array++, &array_end))
                {
                    return false;
                }
            }
            uint64_t array_last = (array_end + 7) & ~uint64_t{7};
            if (array_last != verifier->array_bytes_size || !_zero_between(verifier->array_bytes, array_end, array_last))
            {
                return _rejected(verifier, rule_t::array_pool, NO_FUNCTION, NO_OFFSET);
            }
            uint64_t map_last = (map_end + 7) & ~uint64_t{7};
            if (map_last != verifier->map_bytes_size || !_zero_between(verifier->map_bytes, map_end, map_last))
            {
                return _rejected(verifier, rule_t::map_pool, NO_FUNCTION, NO_OFFSET);
            }
            verifier->arrays_named = verifier->array_count;
            verifier->maps_named = verifier->map_count;
            verifier->resume.arrays = verifier->array_count;
            verifier->resume.maps = verifier->map_count;
            verifier->resume.arrays_end = array_end;
            verifier->resume.maps_end = map_end;
            verifier->resume.map_floor = floor;
            verifier->resume.map_shapes_end = shape_end;
            return true;
        }

        // The record an array's element or a map's value names, the next on a chain of records held by a word (06
        // R25, 07 R12), or NO_RECORD for any other record or a scalar.
        static uint32_t _record_chain_next(const _verifier_t *verifier, uint32_t record)
        {
            bool array = _is_array(verifier, record);
            if (!array && !_is_map(verifier, record))
            {
                return NO_RECORD;
            }
            uint32_t held = _fields_of(verifier, record).data[array ? 0 : 1];
            return held >= RECORD_BASE ? held - RECORD_BASE : NO_RECORD;
        }

        // The records, each where the previous ended, of a kind, each field a scalar or an earlier record, but an
        // array's element and a map's value any record, a later one included, with no cycle of array and map records
        // alone (06 R25, 07 R12), an enum's
        // each an earlier struct's, its cases' payloads, from 1 to CASES_MAXIMUM, none listed by another case or enum
        // (plans/005-data 03 C6), an optional's one such payload, its value, listed by no other (plans/005-data 04 R5);
        // laid out below 2^31 bytes and nested at most RECORD_DEPTH_MAXIMUM deep (R21), each record's depth its
        // fields' and one, an array's one whatever its element; then the struct constants, each of a record, its size,
        // at the next multiple of 8 with zeros between, its fields canonical and its padding zero (AQ67).
        // Each record's `equatable` (006/02 R20, AQ435): false for an interface's and a function value's record, then
        // for every record whose fields, an array's element, a fixed array's, a map's key and value, an optional's and
        // an enum's payloads included, name a record that is false, by a worklist over the fields' reverse edges, so
        // a chain through later records (an array's element may be one) costs its length once. An interface's fields
        // are its members' words, no types, so it names none. False when refused.
        static bool _mark_equatable(_verifier_t *verifier, uint32_t base)
        {
            // From `base` on, a growth's records (04 R3 (b)): one naming a standing record takes its mark, made.
            const allocator_t *allocator = verifier->hashable.allocator;
            uint32_t count = verifier->record_count - base;
            core::array_t<uint32_t> first = {.allocator = allocator}; // each record's first dependent in `dependents`
            core::array_t<uint32_t> dependents = {.allocator = allocator};
            core::array_t<uint32_t> queue = {.allocator = allocator};
            bool kept = _grown_to(verifier, &verifier->equatable, verifier->record_count) && core::resize(&first, count + 1) && core::reserve(&queue, count);
            for (uint32_t record = 0; record <= count && kept; record++)
            {
                first.data[record] = 0;
            }
            // Counted by the record named, then placed: `first` the run's start of each named record's dependents.
            for (uint32_t pass = 0; pass < 2 && kept; pass++)
            {
                for (uint32_t record = 0; record < count; record++)
                {
                    if (_is_interface(verifier, base + record))
                    {
                        continue;
                    }
                    core::view_t<const uint32_t> fields = _fields_of(verifier, base + record);
                    for (uint32_t field = 0; field < fields.count; field++)
                    {
                        uint32_t type = fields.data[field];
                        if (type < RECORD_BASE || type - RECORD_BASE < base || type - RECORD_BASE >= verifier->record_count)
                        {
                            continue;
                        }
                        uint32_t named = type - RECORD_BASE - base;
                        if (pass == 0)
                        {
                            first.data[named + 1]++;
                        }
                        else
                        {
                            dependents.data[first.data[named]++] = record;
                        }
                    }
                }
                if (pass == 0)
                {
                    for (uint32_t record = 0; record < count; record++)
                    {
                        first.data[record + 1] += first.data[record];
                    }
                    kept = core::resize(&dependents, first.data[count]);
                }
                else
                {
                    // Each run's start moved to its end by the placing: shifted back by one record.
                    for (uint32_t record = count; record > 0; record--)
                    {
                        first.data[record] = first.data[record - 1];
                    }
                    first.data[0] = 0;
                }
            }
            for (uint32_t record = 0; record < count && kept; record++)
            {
                bool own = !_is_interface(verifier, base + record) && !_is_function_value(verifier, base + record);
                core::view_t<const uint32_t> fields = _fields_of(verifier, base + record);
                for (uint32_t field = 0; field < fields.count && own && !_is_interface(verifier, base + record); field++)
                {
                    uint32_t type = fields.data[field];
                    own = type < RECORD_BASE || type - RECORD_BASE >= base || verifier->equatable.data[type - RECORD_BASE];
                }
                verifier->equatable.data[base + record] = own;
                if (!own)
                {
                    queue.data[queue.count++] = record;
                }
            }
            for (uint32_t at = 0; at < queue.count && kept; at++)
            {
                uint32_t named = queue.data[at];
                for (uint32_t dependent = first.data[named]; dependent < first.data[named + 1]; dependent++)
                {
                    uint32_t record = dependents.data[dependent];
                    if (verifier->equatable.data[base + record])
                    {
                        verifier->equatable.data[base + record] = false;
                        queue.data[queue.count++] = record;
                    }
                }
            }
            core::destroy(&first);
            core::destroy(&dependents);
            core::destroy(&queue);
            if (!kept)
            {
                verifier->refused = true;
            }
            return kept;
        }

        // Whether an equality may compare a value of `type`: a scalar's, or an equatable record's (AQ435).
        static bool _equatable(const _verifier_t *verifier, uint32_t type)
        {
            return type < TYPE_COUNT || (type >= RECORD_BASE && type - RECORD_BASE < verifier->record_count && verifier->equatable.data[type - RECORD_BASE]);
        }

        // Whether a host's struct's layout, laid out by `lay_out_records` with its fields' own before it, keeps the
        // rules every other record's keeps by how it is made (plans/007-boundary 01 H5, H6, H11): its alignment a power
        // of two no larger than a block's, and no less than any field's; its size a multiple of it and none of its
        // fields' ends past it; its fields in rising order, each at its own alignment and past the end of the one
        // before it. The searches for a field by its offset, the canonical walk of a constant's bytes and every access
        // rest on these.
        static bool _declared_layout_held(const _verifier_t *verifier, uint32_t record)
        {
            const layout_t &own = verifier->layouts.data[record];
            if (own.alignment == 0 || own.alignment > PLACE_ALIGNMENT || (own.alignment & (own.alignment - 1)) != 0 || own.size == 0 || own.size % own.alignment != 0)
            {
                return false;
            }
            core::view_t<const uint32_t> fields = _fields_of(verifier, record);
            uint64_t end = 0;
            for (uint32_t field = 0; field < fields.count; field++)
            {
                layout_t held = _type_layout(verifier, fields.data[field]);
                uint64_t offset = _offset_of(verifier, record, field);
                if (offset < end || offset % held.alignment != 0 || held.alignment > own.alignment || offset + held.size > own.size)
                {
                    return false;
                }
                end = offset + held.size;
            }
            return true;
        }

        static bool _check_memory_records(_verifier_t *verifier)
        {
            // From the records a verification before held (04 R3 (b)): a growth's records name only earlier ones, and
            // its fields, constants, strings, arrays and maps run on from where the standing ones end.
            if (!_grown_to(verifier, &verifier->payload_enumerations, verifier->record_count) || !_grown_to(verifier, &verifier->counted, verifier->record_count) ||
                !_grown_to(verifier, &verifier->hashable, verifier->record_count) || !_grown_to(verifier, &verifier->chain_marks, verifier->record_count))
            {
                return false;
            }
            uint32_t first_record = verifier->from.records;
            uint64_t expected = verifier->from.record_fields;
            uint64_t declared = verifier->from.record_layouts;
            for (uint32_t record = first_record; record < verifier->record_count; record++)
            {
                verifier->payload_enumerations.data[record] = NO_RECORD;
                if (!_next_run(verifier->record_words[_RECORD_WORDS * record], verifier->record_words[_RECORD_WORDS * record + 1], &expected, verifier->record_field_count))
                {
                    return _rejected(verifier, rule_t::record_extent, NO_FUNCTION, NO_OFFSET);
                }
                // A kind of the block's, and a fourth word only a fixed array's, its length (06 R2), whose own may be
                // 0, a function value's, its signature (006/01 R1), and a struct's, its declared layout's place.
                if (verifier->record_words[_RECORD_WORDS * record + 2] >= RECORD_KIND_COUNT ||
                    (!_is_fixed(verifier, record) && !_is_function_value(verifier, record) && !_is_structure(verifier, record) && _fixed_length(verifier, record) != 0))
                {
                    return _rejected(verifier, rule_t::record_kind, NO_FUNCTION, NO_OFFSET);
                }
                // A declared layout, its words the next run of theirs, read once every field's record is known to be
                // one.
                if (_is_declared(verifier, record) && !_next_run(verifier->record_words[_RECORD_WORDS * record + 3] - 1, uint64_t{DECLARED_LAYOUT_WORDS} + verifier->record_words[_RECORD_WORDS * record + 1], &declared, verifier->record_layout_count))
                {
                    return _rejected(verifier, rule_t::record_layout, NO_FUNCTION, NO_OFFSET);
                }
                // A function value's record names a signature of the block's, and has no field (006/01 R1, R3).
                if (_is_function_value(verifier, record) && _signature_of(verifier, record) >= verifier->signature_count)
                {
                    return _rejected(verifier, rule_t::record_signature, NO_FUNCTION, NO_OFFSET);
                }
                bool enumeration = _is_enumeration(verifier, record);
                bool optional = _is_optional(verifier, record);
                core::view_t<const uint32_t> fields = _fields_of(verifier, record);
                // An interface's record (006/02 R3): a member at least (13's grammar), each a signature of the block's
                // with its `mutable` bit, no type, so no field check below reads one; counted, since its slot's first
                // word is a block's, and no key (13: no `==`).
                if (_is_interface(verifier, record))
                {
                    // At most MEMBERS_MAXIMUM, each a signature a member call's 16 bits name (the ruling of
                    // 2026-11-23: the members' signatures are the table's first).
                    bool members = fields.count > 0 && fields.count <= MEMBERS_MAXIMUM;
                    for (uint32_t field = 0; field < fields.count && members; field++)
                    {
                        uint32_t signature = fields.data[field] & ~MEMBER_MUTABLE;
                        members = signature < verifier->signature_count && signature < MEMBER_SIGNATURES_MAXIMUM;
                    }
                    if (!members)
                    {
                        return _rejected(verifier, rule_t::record_member, NO_FUNCTION, NO_OFFSET);
                    }
                    verifier->counted.data[record] = true;
                    verifier->hashable.data[record] = false;
                    verifier->chain_marks.data[record] = 0;
                    continue;
                }
                bool map = _is_map(verifier, record);
                bool span = _is_span(verifier, record);
                if (((_is_string(verifier, record) || _is_function_value(verifier, record)) && fields.count != 0) || ((_is_array(verifier, record) || _is_fixed(verifier, record) || span) && fields.count != 1) || (map && fields.count != 2))
                {
                    return _rejected(verifier, rule_t::record_field, NO_FUNCTION, NO_OFFSET);
                }
                // A vector (005/08 R2): 2 to 4 components of one type, float32 or int32.
                bool vector = _is_vector(verifier, record);
                bool components = fields.count >= 2 && fields.count <= 4 && (fields.data[0] == static_cast<uint32_t>(type_t::float32) || fields.data[0] == static_cast<uint32_t>(type_t::int32));
                for (uint32_t field = 1; field < fields.count && vector && components; field++)
                {
                    components = fields.data[field] == fields.data[0];
                }
                if (vector && !components)
                {
                    return _rejected(verifier, rule_t::record_field, NO_FUNCTION, NO_OFFSET);
                }
                // A `quat` (08-2): four float32 components. A matrix: three or four columns, each an earlier float32
                // vector record of that count.
                bool quaternion = _is_quaternion(verifier, record);
                bool shaped = fields.count == 4;
                for (uint32_t field = 0; field < fields.count && quaternion && shaped; field++)
                {
                    shaped = fields.data[field] == static_cast<uint32_t>(type_t::float32);
                }
                bool matrix = _is_matrix(verifier, record);
                bool columns = fields.count == 3 || fields.count == 4;
                for (uint32_t field = 0; field < fields.count && matrix && columns; field++)
                {
                    uint32_t column = fields.data[field] - RECORD_BASE;
                    columns = fields.data[field] >= RECORD_BASE && column < record && _is_vector(verifier, column) && _fields_of(verifier, column).count == fields.count &&
                              _fields_of(verifier, column).data[0] == static_cast<uint32_t>(type_t::float32);
                }
                if ((quaternion && !shaped) || (matrix && !columns))
                {
                    return _rejected(verifier, rule_t::record_field, NO_FUNCTION, NO_OFFSET);
                }
                bool array = _is_array(verifier, record);
                verifier->counted.data[record] = _is_string(verifier, record) || array || map;
                verifier->chain_marks.data[record] = 0;
                // A map's key (plans/005-data 07 R3, E0904): an integer, a `bool`, or an earlier record a key may be: a
                // string, or a struct or an enum whose fields and payloads are each such a scalar or record. A struct's
                // and an enum's own say so as their fields are read; a payload is a struct, before its enum.
                bool structure = _is_structure(verifier, record);
                verifier->hashable.data[record] = _is_string(verifier, record) || structure || vector || (_is_enumeration(verifier, record) && fields.count > 0); // an int vector's alone, by its fields (005/08)
                if (map && !(fields.data[0] < TYPE_COUNT ? !is_float(static_cast<type_t>(fields.data[0])) : fields.data[0] >= RECORD_BASE && fields.data[0] - RECORD_BASE < record && verifier->hashable.data[fields.data[0] - RECORD_BASE]))
                {
                    return _rejected(verifier, rule_t::record_field, NO_FUNCTION, NO_OFFSET);
                }
                for (uint32_t field = 0; field < fields.count; field++)
                {
                    uint32_t type = fields.data[field];
                    // A struct's, an enum's and an optional's field names a scalar or an earlier record; an array's
                    // element names any record, a later one included (06 R25), and so does a map's value (07 R12), its
                    // key earlier as above: each one's layout is its word whatever it holds, so the layouts stay one
                    // pass in record order, and a type that holds an array or a map of itself is a cycle of records
                    // through it. An array and a map are counted whatever they hold.
                    uint32_t limit = array || (map && field == 1) ? verifier->record_count : record;
                    if ((type >= TYPE_COUNT || enumeration || optional) && (type < RECORD_BASE || type - RECORD_BASE >= limit))
                    {
                        return _rejected(verifier, rule_t::record_field, NO_FUNCTION, NO_OFFSET);
                    }
                    // No record holds a span, a span's element none (07 R23): a span is a caller's temporary or a
                    // parameter's slot alone; and none a function value, which never leaves a call's arguments (006/01
                    // R1).
                    if (type >= RECORD_BASE && _is_view(verifier, type - RECORD_BASE))
                    {
                        return _rejected(verifier, rule_t::record_field, NO_FUNCTION, NO_OFFSET);
                    }
                    // A span owns nothing, so it is never counted, whatever its element (07 R23, AQ264).
                    verifier->counted.data[record] = verifier->counted.data[record] || (type >= RECORD_BASE && record_holds_fields(record_shape(static_cast<record_kind_t>(verifier->record_words[_RECORD_WORDS * record + 2]))) && verifier->counted.data[type - RECORD_BASE]);
                    verifier->hashable.data[record] = verifier->hashable.data[record] && (type < TYPE_COUNT ? !is_float(static_cast<type_t>(type)) : verifier->hashable.data[type - RECORD_BASE]);
                }
                // A fixed array of no element holds nothing, whatever its element holds (AQ651): it is one byte, so a
                // counted slot of one would be a run of no whole word.
                verifier->counted.data[record] = verifier->counted.data[record] && !(_is_fixed(verifier, record) && _fixed_length(verifier, record) == 0);
                if (!enumeration && !optional)
                {
                    continue;
                }
                if (fields.count == 0 || fields.count > (optional ? 1 : CASES_MAXIMUM))
                {
                    return _rejected(verifier, rule_t::record_case, NO_FUNCTION, NO_OFFSET);
                }
                for (uint32_t field = 0; field < fields.count; field++)
                {
                    // A payload is a structure record, named by the one kind it may be, so a later kind is refused and
                    // never falls through a list of what it may not be (AQ295: `vector`, `quaternion` and `matrix`
                    // did); and one enum's or optional's alone. Its fields are placed by the language, never declared:
                    // an optional's value stands at 0, where its rows read it.
                    uint32_t payload = fields.data[field] - RECORD_BASE;
                    if (payload >= record || !_is_structure(verifier, payload) || _is_declared(verifier, payload) || verifier->payload_enumerations.data[payload] != NO_RECORD)
                    {
                        return _rejected(verifier, rule_t::record_case, NO_FUNCTION, NO_OFFSET);
                    }
                    verifier->payload_enumerations.data[payload] = record;
                }
            }
            if (expected != verifier->record_field_count)
            {
                return _rejected(verifier, rule_t::record_extent, NO_FUNCTION, NO_OFFSET);
            }
            if (declared != verifier->record_layout_count)
            {
                return _rejected(verifier, rule_t::record_layout, NO_FUNCTION, NO_OFFSET);
            }
            verifier->resume.records = verifier->record_count;
            verifier->resume.record_fields = expected;
            verifier->resume.record_layouts = declared;
            // Every cycle of records passes a struct's, an enum's or an optional's record (06 R25, 07 R12): no source
            // type makes an array or a map of itself with no record between, and such a record would have no value to
            // lay out. From each array or map record the chain of array and map records through their elements and
            // values (a map's key is earlier, so no chain runs through it) is followed once, a mark a record (on the
            // chain being followed, or followed before), so the check is linear in the records: a chain that meets its
            // own mark is a cycle of arrays and maps alone.
            for (uint32_t record = first_record; record < verifier->record_count; record++)
            {
                uint32_t at = record;
                while (verifier->chain_marks.data[at] == 0 && _record_chain_next(verifier, at) != NO_RECORD)
                {
                    verifier->chain_marks.data[at] = 1;
                    at = _record_chain_next(verifier, at);
                }
                if (verifier->chain_marks.data[at] == 1)
                {
                    return _rejected(verifier, rule_t::record_field, NO_FUNCTION, NO_OFFSET);
                }
                for (at = record; verifier->chain_marks.data[at] == 1; at = _record_chain_next(verifier, at))
                {
                    verifier->chain_marks.data[at] = 2; // an array or a map record holding a record, by the mark's rule
                }
            }
            if (!_mark_equatable(verifier, first_record))
            {
                return false;
            }
            // A layout a record, an offset a field, and two words a nesting level, which record_depth bounds.
            if (!_grown_to(verifier, &verifier->layouts, verifier->record_count) || !_grown_to(verifier, &verifier->offsets, verifier->record_field_count) ||
                (verifier->record_count > 0 && !core::reserve(&verifier->walk, 2 * (RECORD_DEPTH_MAXIMUM + 1))))
            {
                verifier->refused = true;
                return false;
            }
            uint32_t first_field = first_record < verifier->record_count ? verifier->record_words[_RECORD_WORDS * first_record] : verifier->record_field_count;
            lay_out_records(verifier->program, verifier->layouts.data, verifier->offsets.data + first_field, first_record);
            for (uint32_t record = first_record; record < verifier->record_count; record++)
            {
                if (verifier->layouts.data[record].size > MEMORY_BYTES_MAXIMUM)
                {
                    return _rejected(verifier, rule_t::record_size, NO_FUNCTION, NO_OFFSET);
                }
                if (verifier->layouts.data[record].depth > RECORD_DEPTH_MAXIMUM)
                {
                    return _rejected(verifier, rule_t::record_depth, NO_FUNCTION, NO_OFFSET);
                }
                if (_is_declared(verifier, record) && !_declared_layout_held(verifier, record))
                {
                    return _rejected(verifier, rule_t::record_layout, NO_FUNCTION, NO_OFFSET);
                }
            }
            if (!_check_strings(verifier) || !_check_constants(verifier))
            {
                return false;
            }
            uint64_t end = verifier->from.memory_bytes;
            uint32_t references_end = static_cast<uint32_t>(verifier->from.constant_references);
            if (!_grown_to(verifier, &verifier->no_nodes, verifier->memory_constant_count) || !_grown_to(verifier, &verifier->constant_named, verifier->memory_constant_count))
            {
                return false;
            }
            for (uint32_t constant = verifier->from.memory_constants; constant < verifier->memory_constant_count; constant++)
            {
                const uint32_t *entry = verifier->memory_constants + 5 * constant;
                // At its record's alignment, 8 at least: a reference reads it where it lies (006/05 R16).
                uint64_t alignment = entry[0] < verifier->record_count && verifier->layouts.data[entry[0]].alignment > 8 ? verifier->layouts.data[entry[0]].alignment : 8;
                uint64_t first = (end + alignment - 1) & ~(alignment - 1);
                // A node (06 R36): its references the next run of the section, in offset order and apart, each inside
                // its record, a node an earlier constant of the reference's record, a zero run of some bytes; its own
                // bytes its record's size less theirs. Where each may stand is the canonical walk's (AQ180): a node at
                // a field past CONSTANT_INLINE_BYTES, a zero run as an enum's union tail past it, nothing else. So the
                // cover is exact: a node's expansion writes its record's bytes and no more, however many places name
                // it, and no block can make a copy pass its destination. The canonical walk below steps over a node
                // only at a field of the node's record, which is strictly shallower than its holder, so a chain of
                // nodes steps down a level of record depth each, at most RECORD_DEPTH_MAXIMUM, the VM's copy's stack.
                // Of no span's record (07 R23): a span is a caller's temporary or a parameter's slot alone.
                bool held = entry[0] < verifier->record_count && record_may_be_constant(record_shape(static_cast<record_kind_t>(verifier->record_words[_RECORD_WORDS * entry[0] + 2]))) && entry[3] == references_end && uint64_t{entry[3]} + entry[4] <= verifier->constant_reference_count;
                uint64_t size = held ? verifier->layouts.data[entry[0]].size : 0;
                uint64_t referenced = 0;
                uint64_t after = 0;
                if (held && !core::resize(&verifier->reference_before, entry[4] + 1))
                {
                    verifier->refused = true;
                    return false;
                }
                for (uint32_t index = 0; index < entry[4] && held; index++)
                {
                    const uint32_t *reference = verifier->constant_references + 3 * (uint64_t{entry[3]} + index);
                    bool node = reference[1] != MEMORY_CONSTANT_ZERO;
                    // A node names one that is not all zero, whose form would be a zero run (R35's lowering, (c)), and
                    // not flat, whose form as a part is a node's (006/05 R16).
                    held = node ? reference[1] < constant && reference[2] < verifier->record_count && verifier->memory_constants[5 * reference[1]] == reference[2] && verifier->no_nodes.data[reference[1]] == 0
                                : reference[2] > 0;
                    uint64_t bytes = held ? _reference_size(verifier, reference) : 0;
                    held = held && reference[0] >= after && uint64_t{reference[0]} + bytes <= size;
                    verifier->reference_before.data[index] = referenced;
                    referenced += bytes;
                    after = uint64_t{reference[0]} + bytes;
                }
                if (held)
                {
                    verifier->reference_before.data[entry[4]] = referenced;
                }
                held = held && entry[2] == size - referenced && entry[1] == first && first + entry[2] <= verifier->memory_bytes_size;
                for (uint64_t at = end; at < first && held; at++)
                {
                    held = verifier->memory_bytes[at] == 0;
                }
                _node_t node = {.bytes = verifier->memory_bytes + first, .references = verifier->constant_references + 3 * uint64_t{entry[3]}, .count = entry[4], .next = 0, .flat = false};
                if (!held || !_canonical_fields(verifier, entry[0], &node))
                {
                    return _rejected(verifier, rule_t::memory_constant, NO_FUNCTION, NO_OFFSET);
                }
                // Its mark, 1 when no node may name it (phase A): it is flat, or its own bytes are all zero and every
                // reference a zero run, since a node it names is marked not all zero above. Its own bytes read once
                // more, so linear in the section.
                bool zero = true;
                for (uint64_t at = first; at < first + entry[2] && zero; at++)
                {
                    zero = verifier->memory_bytes[at] == 0;
                }
                for (uint32_t index = 0; index < entry[4] && zero; index++)
                {
                    zero = verifier->constant_references[3 * (uint64_t{entry[3]} + index) + 1] == MEMORY_CONSTANT_ZERO;
                }
                verifier->no_nodes.data[constant] = zero || node.flat ? 1 : 0;
                verifier->constant_named.data[constant] = 0;
                end = first + entry[2];
                references_end = entry[3] + entry[4];
            }
            if (end != verifier->memory_bytes_size || references_end != verifier->constant_reference_count)
            {
                return _rejected(verifier, rule_t::memory_constant, NO_FUNCTION, NO_OFFSET);
            }
            verifier->resume.memory_constants = verifier->memory_constant_count;
            verifier->resume.memory_bytes = end;
            verifier->resume.constant_references = references_end;
            return true;
        }

        // ---- the text forms and the formats (plans/005-data 05 R25, R27) --------------------------------------------

        static bool _named(text_kind_t kind)
        {
            return kind == text_kind_t::structure || kind == text_kind_t::enumeration || kind == text_kind_t::cases || kind == text_kind_t::distinct || kind == text_kind_t::array || kind == text_kind_t::fixed ||
                   kind == text_kind_t::map || kind == text_kind_t::span || // a span's, for its empty text, `[]int{}` (005/07 R26)
                   kind == text_kind_t::vector ||                           // `vec3(...)` (005/08 Q11)
                   kind == text_kind_t::handle || kind == text_kind_t::interface;
        }

        // The next name in the names, at `*end` when it has one, and then valid UTF-8; empty and at 0 when it has none.
        static bool _next_name(const _verifier_t *verifier, uint32_t first, uint32_t length, bool named, uint64_t *end)
        {
            if (!named)
            {
                return first == 0 && length == 0;
            }
            if (length == 0 || first != *end || *end + length > verifier->text_names_size || core::valid_utf8_length(verifier->text_names + first, length) != length)
            {
                return false;
            }
            *end += length;
            return true;
        }

        // A record of `kind` among the program's.
        static bool _record_of_kind(const _verifier_t *verifier, uint32_t record, record_kind_t kind)
        {
            return record < verifier->record_count && verifier->record_words[_RECORD_WORDS * record + 2] == static_cast<uint32_t>(kind);
        }

        static bool _check_text_operand(const _verifier_t *verifier, uint32_t index, const text_form_t &form)
        {
            switch (form.kind)
            {
            case text_kind_t::scalar:
                return form.operand < TYPE_COUNT;
            case text_kind_t::enumeration:
                return form.operand < TYPE_COUNT && is_integer(static_cast<type_t>(form.operand));
            case text_kind_t::handle:
                return form.operand == static_cast<uint32_t>(type_t::uint64);
            case text_kind_t::string:
                return _record_of_kind(verifier, form.operand, record_kind_t::string);
            case text_kind_t::structure:
            case text_kind_t::payload:
                return _record_of_kind(verifier, form.operand, record_kind_t::structure);
            case text_kind_t::cases:
                return _record_of_kind(verifier, form.operand, record_kind_t::enumeration);
            case text_kind_t::result:
                return _record_of_kind(verifier, form.operand, record_kind_t::enumeration) && verifier->record_words[_RECORD_WORDS * form.operand + 1] == 2;
            case text_kind_t::optional:
                return _record_of_kind(verifier, form.operand, record_kind_t::optional);
            case text_kind_t::distinct:
                return form.operand < index && verifier->text_forms[form.operand].kind != text_kind_t::payload && verifier->text_forms[form.operand].kind != text_kind_t::function;
            case text_kind_t::function:
                return _record_of_kind(verifier, form.operand, record_kind_t::function);
            case text_kind_t::array:
                return _record_of_kind(verifier, form.operand, record_kind_t::array);
            case text_kind_t::fixed:
                return _record_of_kind(verifier, form.operand, record_kind_t::fixed);
            case text_kind_t::map:
                return _record_of_kind(verifier, form.operand, record_kind_t::map);
            case text_kind_t::span:
                return _record_of_kind(verifier, form.operand, record_kind_t::span);
            case text_kind_t::vector:
                return _record_of_kind(verifier, form.operand, record_kind_t::vector) || _record_of_kind(verifier, form.operand, record_kind_t::quaternion) ||
                       _record_of_kind(verifier, form.operand, record_kind_t::matrix); // 08-2
            case text_kind_t::interface:
                return _record_of_kind(verifier, form.operand, record_kind_t::interface);
            }
            return false;
        }

        // How many children a form of a checked operand has: its record's fields or cases, or its kind's.
        static bool _children_count_holds(const _verifier_t *verifier, const text_form_t &form)
        {
            switch (form.kind)
            {
            case text_kind_t::scalar:
            case text_kind_t::string:
            case text_kind_t::distinct:
            case text_kind_t::handle:
            case text_kind_t::interface:
                return form.child_count == 0;
            case text_kind_t::enumeration:
                return form.child_count <= CASES_MAXIMUM;
            case text_kind_t::structure:
            case text_kind_t::payload:
            case text_kind_t::cases:
            case text_kind_t::vector: // a component's form each (005/08 Q11)
                return form.child_count == verifier->record_words[_RECORD_WORDS * form.operand + 1];
            case text_kind_t::optional:
            case text_kind_t::array:
            case text_kind_t::fixed:
            case text_kind_t::span:
                return form.child_count == 1;
            case text_kind_t::result:
            case text_kind_t::map: // its key's form, then its value's
                return form.child_count == 2;
            case text_kind_t::function: // its signature's, held once that is (`_function_form_holds`)
                return form.child_count <= PARAMETERS_MAXIMUM + RESULTS_MAXIMUM;
            }
            return false;
        }

        // A child of a checked form, its `field`th: of its field's type, its case's payload, or its optional's value.
        // An array form's element and a map form's value may be any form, a later one included (06 R25, 07 R12); its
        // type is held to its record's element or value once every form's type is known (`_check_text_forms`).
        static bool _check_text_child(const _verifier_t *verifier, uint32_t index, const text_form_t &form, const text_child_t &child, uint32_t field)
        {
            if (form.kind == text_kind_t::enumeration)
            {
                uint64_t bits = uint64_t{child.value_high} << 32 | child.value_low;
                return child.form == 0 && is_canonical(static_cast<type_t>(form.operand), bits);
            }
            if (form.kind == text_kind_t::function)
            {
                // Its type is held to its place in the signature once that is known.
                bool named = child.form < index && verifier->text_forms[child.form].kind != text_kind_t::payload;
                return named && child.value_low <= FUNCTION_RESULT && child.value_high == 0;
            }
            if (child.value_low != 0 || child.value_high != 0)
            {
                return false;
            }
            if (form.kind == text_kind_t::array || (form.kind == text_kind_t::map && field == 1))
            {
                return child.form < verifier->text_form_count && verifier->text_forms[child.form].kind != text_kind_t::payload; // and of the record's element, below
            }
            if (child.form >= index)
            {
                return false;
            }
            const text_form_t &named = verifier->text_forms[child.form];
            uint32_t first = verifier->record_words[_RECORD_WORDS * form.operand];
            if (form.kind == text_kind_t::cases || form.kind == text_kind_t::result)
            {
                return named.kind == text_kind_t::payload && named.operand + RECORD_BASE == verifier->record_fields[first + field];
            }
            if (named.kind == text_kind_t::payload)
            {
                return false;
            }
            uint32_t type = verifier->text_types.data[child.form];
            if (form.kind == text_kind_t::optional)
            {
                // Its payload, a struct of its value alone (plans/005-data 04 R5).
                uint32_t payload = verifier->record_fields[first] - RECORD_BASE;
                return verifier->record_words[_RECORD_WORDS * payload + 1] == 1 && type == verifier->record_fields[verifier->record_words[_RECORD_WORDS * payload]];
            }
            return type == verifier->record_fields[first + field];
        }

        // A format's parts suit its form's kind (10's table): padding and a width an integer's or a float's scalar
        // form, a precision and `e` a float's, `x` and `b` an integer's.
        static bool _check_format(const _verifier_t *verifier, const text_format_t &format)
        {
            // The letter's two bits name every letter, so no flag outside TEXT_FLAGS is one the format lacks.
            if (format.form >= verifier->text_form_count || (format.flags & ~TEXT_FLAGS) != 0 || ((format.flags & TEXT_PRECISION) == 0 && (format.fields >> 16) != 0))
            {
                return false;
            }
            const text_form_t &form = verifier->text_forms[format.form];
            if (form.kind == text_kind_t::payload || form.kind == text_kind_t::function)
            {
                return false; // a case's alone, never a value's; and a function is no text (10)
            }
            bool scalar = form.kind == text_kind_t::scalar;
            bool integer = scalar && is_integer(static_cast<type_t>(form.operand));
            bool floating = scalar && is_float(static_cast<type_t>(form.operand));
            core::format_specifier_t specifier = text_specifier(format);
            bool padded = specifier.zero_pad || specifier.width != 0;
            switch (specifier.letter)
            {
            case core::specifier_letter_t::none:
                break;
            case core::specifier_letter_t::hexadecimal:
            case core::specifier_letter_t::binary:
                if (!integer)
                {
                    return false;
                }
                break;
            case core::specifier_letter_t::scientific:
                if (!floating)
                {
                    return false;
                }
                break;
            }
            return (!padded || integer || floating) && (!specifier.has_precision || floating);
        }

        // A form's marks: a type of the host's, and reached by the walk from those.
        constexpr uint8_t _HOST_LISTED = 1;
        constexpr uint8_t _HOST_REACHED = 2;

        // One form reached by the walk, once.
        static void _reach_form(_verifier_t *verifier, uint32_t form, uint32_t *waiting)
        {
            if ((verifier->host_marks.data[form] & _HOST_REACHED) == 0)
            {
                verifier->host_marks.data[form] |= _HOST_REACHED;
                verifier->host_walk.data[(*waiting)++] = form;
            }
        }

        // Whether no format reaches an interface's form, through any form: 10 writes no value of one as text, so such a
        // form is an entry's values' alone (plans/007-boundary 03-2). Each form is reached at most once.
        static bool _formats_hold(_verifier_t *verifier)
        {
            bool any = false;
            for (uint32_t form = 0; form < verifier->text_form_count && !any; form++)
            {
                any = verifier->text_forms[form].kind == text_kind_t::interface || verifier->text_forms[form].kind == text_kind_t::function;
            }
            if (!any)
            {
                return true;
            }
            if (!_grown_to(verifier, &verifier->host_marks, verifier->text_form_count) || !_grown_to(verifier, &verifier->host_walk, verifier->text_form_count))
            {
                return false;
            }
            memset(verifier->host_marks.data, 0, verifier->host_marks.count);
            uint32_t waiting = 0;
            for (uint32_t index = 0; index < verifier->text_format_count; index++)
            {
                _reach_form(verifier, verifier->text_formats[index].form, &waiting);
            }
            while (waiting > 0)
            {
                const text_form_t &form = verifier->text_forms[verifier->host_walk.data[--waiting]];
                if (form.kind == text_kind_t::interface || form.kind == text_kind_t::function)
                {
                    return _rejected(verifier, rule_t::text_format, NO_FUNCTION, NO_OFFSET);
                }
                if (form.kind == text_kind_t::distinct)
                {
                    _reach_form(verifier, form.operand, &waiting);
                }
                for (uint32_t child = 0; child < form.child_count && form.kind != text_kind_t::enumeration; child++)
                {
                    _reach_form(verifier, verifier->text_children[form.first_child + child].form, &waiting);
                }
            }
            return true;
        }

        // Each text form in containment order, its kind, its name and its children's where the previous ended, its
        // operand of its kind, and its children one for each field or case of its record, each of its field's type;
        // what its value is in a field or a register kept for its users; then the formats.
        static bool _check_text_forms(_verifier_t *verifier)
        {
            if (!_grown_to(verifier, &verifier->text_types, verifier->text_form_count))
            {
                return false;
            }
            // From the forms and formats a verification before held (04 R3 (b)): a growth's forms name earlier ones.
            uint64_t names = verifier->from.text_names;
            uint64_t children = verifier->from.text_children;
            for (uint32_t index = verifier->from.text_forms; index < verifier->text_form_count; index++)
            {
                const text_form_t &form = verifier->text_forms[index];
                if (static_cast<uint32_t>(form.kind) >= TEXT_KIND_COUNT)
                {
                    return _rejected(verifier, rule_t::text_form_kind, NO_FUNCTION, NO_OFFSET);
                }
                if (!_next_name(verifier, form.name_first, form.name_length, _named(form.kind), &names))
                {
                    return _rejected(verifier, rule_t::text_form_name, NO_FUNCTION, NO_OFFSET);
                }
                if (!_check_text_operand(verifier, index, form))
                {
                    return _rejected(verifier, rule_t::text_form_operand, NO_FUNCTION, NO_OFFSET);
                }
                bool placed = form.child_count == 0 ? form.first_child == 0 : form.first_child == children && children + form.child_count <= verifier->text_child_count;
                if (!placed || !_children_count_holds(verifier, form))
                {
                    return _rejected(verifier, rule_t::text_form_children, NO_FUNCTION, NO_OFFSET);
                }
                children += form.child_count;
                // A field's and a case's children are named, a payload's, an optional's and a result's not.
                bool named_children = form.kind == text_kind_t::structure || form.kind == text_kind_t::enumeration || form.kind == text_kind_t::cases;
                for (uint32_t child = 0; child < form.child_count; child++)
                {
                    const text_child_t &row = verifier->text_children[form.first_child + child];
                    if (!_next_name(verifier, row.name_first, row.name_length, named_children, &names))
                    {
                        return _rejected(verifier, rule_t::text_form_name, NO_FUNCTION, NO_OFFSET);
                    }
                    if (!_check_text_child(verifier, index, form, row, child))
                    {
                        return _rejected(verifier, rule_t::text_form_child, NO_FUNCTION, NO_OFFSET);
                    }
                }
                bool scalar = form.kind == text_kind_t::scalar || form.kind == text_kind_t::enumeration || form.kind == text_kind_t::handle;
                verifier->text_types.data[index] = scalar ? form.operand : (form.kind == text_kind_t::distinct ? verifier->text_types.data[form.operand] : RECORD_BASE + form.operand);
            }
            if (children != verifier->text_child_count)
            {
                return _rejected(verifier, rule_t::text_form_children, NO_FUNCTION, NO_OFFSET);
            }
            if (names != verifier->text_names_size)
            {
                return _rejected(verifier, rule_t::text_form_name, NO_FUNCTION, NO_OFFSET);
            }
            // An array form's element's type and a map form's value's, held to its record's element or value now that
            // every form's type is known, since the child may be a later form (06 R25, 07 R12).
            for (uint32_t index = verifier->from.text_forms; index < verifier->text_form_count; index++)
            {
                const text_form_t &form = verifier->text_forms[index];
                uint32_t held = form.kind == text_kind_t::map ? 1 : 0;
                if ((form.kind == text_kind_t::array || form.kind == text_kind_t::map) &&
                    verifier->text_types.data[verifier->text_children[form.first_child + held].form] != verifier->record_fields[verifier->record_words[_RECORD_WORDS * form.operand] + held])
                {
                    return _rejected(verifier, rule_t::text_form_child, NO_FUNCTION, NO_OFFSET);
                }
            }
            for (uint32_t index = verifier->from.text_formats; index < verifier->text_format_count; index++)
            {
                if (!_check_format(verifier, verifier->text_formats[index]))
                {
                    return _rejected(verifier, rule_t::text_format, NO_FUNCTION, NO_OFFSET);
                }
            }
            if (!_formats_hold(verifier))
            {
                return false;
            }
            verifier->resume.text_forms = verifier->text_form_count;
            verifier->resume.text_formats = verifier->text_format_count;
            verifier->resume.text_names = names;
            verifier->resume.text_children = children;
            return true;
        }

        // ---- what the program uses of its host (plans/007-boundary 01 Y3, D18) --------------------------------------

        // A form only a host's type has: a handle's, and a struct's whose record's layout is declared.
        static bool _is_hosts_alone(const _verifier_t *verifier, const text_form_t &form)
        {
            return form.kind == text_kind_t::handle || (form.kind == text_kind_t::structure && _is_declared(verifier, form.operand));
        }

        // The host's types the program uses, by their forms, rising: enums without payloads, handles and structs of
        // declared layouts. Every handle's form is one, and every struct's of a declared layout, each such record named
        // by exactly one of them, so no block holds a host's layout that it doesn't say is a host's; and every enum's
        // that a listed struct holds, through its optionals, its arrays, its maps and its distinct types, is one too.
        // An enum the program uses and no listed struct holds may go unlisted: nothing in a block tells a host's enum
        // from a script's, the compiler lists it, and no access of memory rests on it.
        static bool _host_types_hold(_verifier_t *verifier)
        {
            if (!core::resize(&verifier->host_records, verifier->record_count) || !core::resize(&verifier->host_marks, verifier->text_form_count) || !core::resize(&verifier->host_walk, verifier->text_form_count))
            {
                verifier->refused = true;
                return false;
            }
            for (uint32_t record = 0; record < verifier->record_count; record++)
            {
                verifier->host_records.data[record] = false;
            }
            for (uint32_t form = 0; form < verifier->text_form_count; form++)
            {
                verifier->host_marks.data[form] = 0;
            }
            uint32_t waiting = 0;
            for (uint32_t index = 0; index < verifier->host_type_count; index++)
            {
                uint32_t listed = verifier->host_types[index];
                if (listed >= verifier->text_form_count || (index > 0 && listed <= verifier->host_types[index - 1]))
                {
                    return false;
                }
                const text_form_t &form = verifier->text_forms[listed];
                if (form.kind != text_kind_t::enumeration && !_is_hosts_alone(verifier, form))
                {
                    return false;
                }
                verifier->host_marks.data[listed] = _HOST_LISTED;
                if (form.kind == text_kind_t::structure)
                {
                    if (verifier->host_records.data[form.operand])
                    {
                        return false;
                    }
                    verifier->host_records.data[form.operand] = true;
                    _reach_form(verifier, listed, &waiting);
                }
            }
            for (uint32_t form = 0; form < verifier->text_form_count; form++)
            {
                if (_is_hosts_alone(verifier, verifier->text_forms[form]) && (verifier->host_marks.data[form] & _HOST_LISTED) == 0)
                {
                    return false;
                }
            }
            for (uint32_t record = 0; record < verifier->record_count; record++)
            {
                if (_is_declared(verifier, record) && !verifier->host_records.data[record])
                {
                    return false;
                }
            }
            // What the host's functions take and give is the host's too (02 N1): an enum there is listed, so the host
            // the program is given is held to its cases, which T6's walk tests by.
            for (uint32_t at = 0; at < verifier->host_function_form_count; at++)
            {
                if (verifier->host_function_forms[at] < verifier->text_form_count) // else `_forms_hold` refuses it
                {
                    _reach_form(verifier, verifier->host_function_forms[at], &waiting);
                }
            }
            // Each form is reached at most once, so the walk is no longer than the forms and their children.
            while (waiting > 0)
            {
                uint32_t reached = verifier->host_walk.data[--waiting];
                const text_form_t &form = verifier->text_forms[reached];
                bool listed = (verifier->host_marks.data[reached] & _HOST_LISTED) != 0;
                switch (form.kind)
                {
                case text_kind_t::scalar:
                case text_kind_t::string:
                case text_kind_t::vector:
                case text_kind_t::handle:
                case text_kind_t::interface: // a script's too
                case text_kind_t::cases:     // a script's, which holds what it holds as a script does
                    break;
                case text_kind_t::enumeration:
                    if (!listed)
                    {
                        return false;
                    }
                    break;
                case text_kind_t::distinct:
                    _reach_form(verifier, form.operand, &waiting);
                    break;
                case text_kind_t::structure:
                    if (!listed)
                    {
                        break; // a script's
                    }
                    [[fallthrough]];
                case text_kind_t::optional:
                case text_kind_t::array:
                case text_kind_t::fixed:
                case text_kind_t::map:
                case text_kind_t::span:
                case text_kind_t::result: // `T or E`, a host's function's (02 N6), its payloads each a value's or none's
                case text_kind_t::payload:
                case text_kind_t::function: // what a function that is given takes and gives (04-3)
                    for (uint32_t child = 0; child < form.child_count; child++)
                    {
                        _reach_form(verifier, verifier->text_children[form.first_child + child].form, &waiting);
                    }
                    break;
                }
            }
            return true;
        }

        // A used constant's value, of its form's type: a scalar's canonical bits, an enum's one of its cases, a
        // string's one of the program's, and any other's a struct constant of its record. A handle is no constant (20),
        // nor is a value of a kind only a script declares.
        static bool _host_value_holds(const _verifier_t *verifier, const text_form_t &form, uint64_t value)
        {
            switch (form.kind)
            {
            case text_kind_t::scalar:
                return is_canonical(static_cast<type_t>(form.operand), value);
            case text_kind_t::enumeration:
                return value < form.child_count;
            case text_kind_t::string:
                return value < verifier->string_count;
            case text_kind_t::structure:
            case text_kind_t::optional:
            case text_kind_t::array:
            case text_kind_t::fixed:
            case text_kind_t::map:
            case text_kind_t::vector:
                return value < verifier->memory_constant_count && verifier->memory_constants[5 * value] == form.operand;
            case text_kind_t::handle:
            case text_kind_t::cases:
            case text_kind_t::result:
            case text_kind_t::payload:
            case text_kind_t::distinct:
            case text_kind_t::span:
            case text_kind_t::interface:
            case text_kind_t::function:
                return false;
            }
            return false;
        }

        // Whether a field's default may be more than a program holds: one with a list, a map or a struct's memory in
        // it.
        static bool _may_be_past(const _verifier_t *verifier, uint32_t form)
        {
            const text_form_t *held = &verifier->text_forms[form];
            while (held->kind == text_kind_t::distinct)
            {
                held = &verifier->text_forms[held->operand];
            }
            return held->kind == text_kind_t::structure || held->kind == text_kind_t::optional || held->kind == text_kind_t::array || held->kind == text_kind_t::fixed || held->kind == text_kind_t::map || held->kind == text_kind_t::cases ||
                   held->kind == text_kind_t::result;
        }

        // The same of a field's default (03-3), which a script gives: of its distinct type's own type, one of a case's
        // or a result's record, and of a handle the zero alone.
        static bool _default_holds(const _verifier_t *verifier, uint32_t form, uint64_t value)
        {
            const text_form_t *held = &verifier->text_forms[form];
            while (held->kind == text_kind_t::distinct)
            {
                held = &verifier->text_forms[held->operand];
            }
            if (held->kind == text_kind_t::handle)
            {
                return value == 0;
            }
            if (held->kind == text_kind_t::cases || held->kind == text_kind_t::result)
            {
                return value < verifier->memory_constant_count && verifier->memory_constants[5 * value] == held->operand;
            }
            return _host_value_holds(verifier, *held, value);
        }

        // The host's constants the program uses, by their names, rising, each name where the previous one ended.
        static bool _host_constants_hold(_verifier_t *verifier)
        {
            uint64_t end = 0;
            core::string_view_t previous = {.data = verifier->host_names, .length = 0};
            for (uint32_t index = 0; index < verifier->host_constant_count; index++)
            {
                const uint32_t *entry = verifier->host_constants + _HOST_CONSTANT_WORDS * index;
                if (entry[1] == 0 || entry[0] != end || end + entry[1] > verifier->host_names_size || entry[2] >= verifier->text_form_count)
                {
                    return false;
                }
                core::string_view_t name = {.data = verifier->host_names + entry[0], .length = entry[1]};
                if (core::valid_utf8_length(name.data, name.length) != name.length || core::compare(previous, name) >= 0 || !_host_value_holds(verifier, verifier->text_forms[entry[2]], uint64_t{entry[4]} << 32 | entry[3]))
                {
                    return false;
                }
                previous = name;
                end += entry[1];
            }
            verifier->host_constant_names = end;
            return true;
        }

        // The compile-time program (`room`, its caller's word and nothing in the block) is run by the compiler alone,
        // never given to a host, and lists no type or constant of one. A function of the host's that a constant's run
        // would call it does hold, since the call ends that run where it stands (02 B8).
        static bool _check_host(_verifier_t *verifier)
        {
            if (verifier->room)
            {
                bool nothing = verifier->host_type_count == 0 && verifier->host_constant_count == 0;
                return nothing || _rejected(verifier, rule_t::host_type, NO_FUNCTION, NO_OFFSET);
            }
            // With no form that is a host's alone and no such record, there is nothing to mark.
            bool any = verifier->host_type_count > 0 || verifier->record_layout_count > 0 || verifier->host_function_form_count > 0;
            for (uint32_t form = 0; form < verifier->text_form_count && !any; form++)
            {
                any = verifier->text_forms[form].kind == text_kind_t::handle;
            }
            if (any && !_host_types_hold(verifier))
            {
                return !verifier->refused && _rejected(verifier, rule_t::host_type, NO_FUNCTION, NO_OFFSET);
            }
            return _host_constants_hold(verifier) || _rejected(verifier, rule_t::host_constant, NO_FUNCTION, NO_OFFSET);
        }

        // ---- the records, the tables and the names ------------------------------------------------------------------

        // A function's slots (plans/005-data 01 R17): each of a kind and a record; its memory slots first, in
        // increasing order, each aligned to its record and after the previous one's end, `memory` their last's end, so
        // an offset's slot is found by a binary search; then the struct parameters' slots, places 0 up, and the
        // results', so P + R addresses, and the k-th address parameter's slot is the k-th after the memory slots.
        static bool _slots_hold(const _verifier_t *verifier, const _function_record_t &record, uint64_t *memory, uint32_t referable)
        {
            if (record.slots_count > referable)
            {
                return false;
            }
            uint32_t parameters = 0;
            uint32_t results = 0;
            uint32_t captures = 0;
            for (uint32_t index = 0; index < record.slots_count; index++)
            {
                const slot_t &slot = verifier->slots[record.slots_first + index];
                // An inline function's captures slot is its last, after its results' (006/01 R1, R5).
                if (captures > 0)
                {
                    return false;
                }
                if (static_cast<uint32_t>(slot.kind) >= SLOT_KIND_COUNT || slot.record >= verifier->record_count)
                {
                    return false;
                }
                const layout_t &layout = verifier->layouts.data[slot.record];
                switch (slot.kind)
                {
                case slot_kind_t::memory:
                    if (parameters + results > 0 || slot.place < *memory || slot.place % layout.alignment != 0)
                    {
                        return false;
                    }
                    *memory = uint64_t(slot.place) + layout.size;
                    break;
                case slot_kind_t::parameter:
                    if (results > 0 || slot.place != parameters++)
                    {
                        return false;
                    }
                    break;
                case slot_kind_t::result:
                    // No span is a result (07 R23): its elements are its caller's; nor a function value, which never
                    // leaves a call's arguments (006/01 R1).
                    if (slot.place != results++ || _is_view(verifier, slot.record))
                    {
                        return false;
                    }
                    break;
                case slot_kind_t::captures:
                    // Its function's last parameter, an address read through `&`, of a record that holds its fields
                    // (a struct's), placed 0 (006/01 R1, R6).
                    if (slot.place != 0 || record.parameter_count == 0 || verifier->types[record.types_first + record.parameter_count - 1] != static_cast<uint8_t>(type_t::address) ||
                        verifier->modes[record.modes_first + record.parameter_count - 1] != static_cast<uint8_t>(parameter_mode_t::reference) ||
                        verifier->record_words[_RECORD_WORDS * slot.record + 2] != static_cast<uint32_t>(record_kind_t::structure))
                    {
                        return false;
                    }
                    captures++;
                    break;
                }
            }
            uint32_t addresses = 0;
            for (uint32_t parameter = 0; parameter < record.parameter_count; parameter++)
            {
                addresses += verifier->types[record.types_first + parameter] == static_cast<uint8_t>(type_t::address) ? 1 : 0;
            }
            return addresses == parameters + results + captures;
        }

        // A function's memory slots' count: the first slot that is not one, by a binary search, since they lead
        // (_slots_hold).
        static uint32_t _memory_slot_count(const _verifier_t *verifier, const _function_record_t &record)
        {
            const slot_t *slots = verifier->slots + record.slots_first;
            uint32_t low = 0;
            uint32_t high = record.slots_count;
            while (low < high)
            {
                uint32_t middle = low + (high - low) / 2;
                if (slots[middle].kind == slot_kind_t::memory)
                {
                    low = middle + 1;
                }
                else
                {
                    high = middle;
                }
            }
            return low;
        }

        // The memory slot of the function at `index` whose bytes hold `offset`, by a binary search of its memory slots,
        // which lead its slots in increasing order (_slots_hold), or UINT32_MAX.
        static uint32_t _memory_slot_at(const _verifier_t *verifier, const _function_record_t &record, uint64_t offset)
        {
            const slot_t *slots = verifier->slots + record.slots_first;
            uint32_t count = _memory_slot_count(verifier, record);
            uint32_t low = 0;
            uint32_t high = count;
            // The last memory slot starting at or before `offset`.
            while (low < high)
            {
                uint32_t middle = low + (high - low) / 2;
                if (slots[middle].place <= offset)
                {
                    low = middle + 1;
                }
                else
                {
                    high = middle;
                }
            }
            if (low == 0)
            {
                return UINT32_MAX;
            }
            const slot_t &slot = slots[low - 1];
            return offset < uint64_t(slot.place) + verifier->layouts.data[slot.record].size ? low - 1 : UINT32_MAX;
        }

        static bool _check_records(_verifier_t *verifier)
        {
            // From the functions a verification before held (04 R3 (b)), each run on from where theirs end.
            uint64_t name = verifier->from.names;
            uint64_t types = verifier->from.types;
            uint64_t modes = verifier->from.modes;
            uint64_t code = verifier->from.code;
            uint64_t constants = verifier->from.constants;
            uint64_t tables = verifier->from.tables;
            uint64_t entries = verifier->from.entries;
            uint64_t slots = verifier->from.slots;
            uint64_t inlined = verifier->from.inlined;
            uint64_t inlined_runs = verifier->from.inlined_runs;
            uint32_t function_count = verifier->header->function_count;
            for (uint32_t index = verifier->from.functions; index < function_count; index++)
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
                    // An address is a struct parameter's or result's, which are parameters (plans/005-data 01 R17).
                    bool parameter = type < first_type + record.parameter_count;
                    if (verifier->types[type] >= TYPE_COUNT && !(parameter && verifier->types[type] == static_cast<uint8_t>(type_t::address)))
                    {
                        return _rejected(verifier, rule_t::record_type, index, NO_OFFSET);
                    }
                }
                // A write-back is a result, and a `&mutable` parameter's (AQ12).
                if (record.parameter_count > PARAMETERS_MAXIMUM || record.result_count > RESULTS_MAXIMUM || record.write_back_count > record.result_count || record.write_back_count > record.parameter_count)
                {
                    return _rejected(verifier, rule_t::record_counts, index, NO_OFFSET);
                }
                // A mode for each parameter (09 R14), and a write-back for each `&mutable` one, which the VM and the
                // evaluator count by `write_back_count` alone.
                uint64_t first_mode = modes;
                if (!_next_run(record.modes_first, record.parameter_count, &modes, verifier->modes_count))
                {
                    return _rejected(verifier, rule_t::record_modes, index, NO_OFFSET);
                }
                // A struct's `&mutable` is an address, written in place, with no write-back (plans/005-data 01 R5).
                uint32_t mutable_count = 0;
                for (uint64_t mode = first_mode; mode < modes; mode++)
                {
                    if (verifier->modes[mode] >= PARAMETER_MODE_COUNT)
                    {
                        return _rejected(verifier, rule_t::record_mode, index, NO_OFFSET);
                    }
                    bool address = verifier->types[first_type + (mode - first_mode)] == static_cast<uint8_t>(type_t::address);
                    mutable_count += verifier->modes[mode] == static_cast<uint8_t>(parameter_mode_t::mutable_reference) && !address ? 1 : 0;
                }
                if (mutable_count != record.write_back_count)
                {
                    return _rejected(verifier, rule_t::record_write_backs, index, NO_OFFSET);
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
                // With debug info, its name's range in order, as an entry's is (AQ12); without, none, and no position
                // (plans/003 09 R15), which _check_debug holds with debug info.
                const debug_position_t &named = record.name_position;
                bool unplaced = named.file == 0 && named.line == 0 && named.column == 0 && named.end_line == 0 && named.end_column == 0;
                bool debugged = verifier->debug ? record.name_start <= record.name_end : record.debug_count == 0 && record.name_start == 0 && record.name_end == 0 && unplaced;
                if (!debugged || !_next_run(record.debug_first, record.debug_count, &entries, verifier->entries_count))
                {
                    return _rejected(verifier, rule_t::record_debug, index, NO_OFFSET);
                }
                if (!_next_run(record.slots_first, record.slots_count, &slots, verifier->slots_count))
                {
                    return _rejected(verifier, rule_t::record_slots, index, NO_OFFSET);
                }
                if (!_next_run(record.inlined_first, record.inlined_count, &inlined, verifier->inlined_count) || !_next_run(record.runs_first, record.runs_count, &inlined_runs, verifier->runs_count))
                {
                    return _rejected(verifier, rule_t::record_inlined, index, NO_OFFSET);
                }
                uint64_t memory = 0;
                if (!_slots_hold(verifier, record, &memory, SLOTS_MAXIMUM))
                {
                    return _rejected(verifier, rule_t::record_slot, index, NO_OFFSET);
                }
                if (record.memory_size > MEMORY_BYTES_MAXIMUM || record.memory_size != memory)
                {
                    return _rejected(verifier, rule_t::record_memory, index, NO_OFFSET);
                }
                // Its counted slots a run of its memory slots, each holding a string, and no other memory slot one
                // (plans/005-data 05 R19), so the VM zeroes and releases exactly the run.
                uint32_t memory_slots = _memory_slot_count(verifier, record);
                bool run = record.counted_count == 0 ? record.counted_first == 0 : uint64_t(record.counted_first) + record.counted_count <= memory_slots;
                for (uint32_t slot = 0; slot < memory_slots && run; slot++)
                {
                    bool inside = slot >= record.counted_first && slot - record.counted_first < record.counted_count;
                    run = verifier->counted.data[verifier->slots[record.slots_first + slot].record] == inside;
                }
                if (!run)
                {
                    return _rejected(verifier, rule_t::record_counted, index, NO_OFFSET);
                }
            }
            if (slots != verifier->slots_count)
            {
                return _rejected(verifier, rule_t::record_slots, NO_FUNCTION, NO_OFFSET);
            }
            if (inlined != verifier->inlined_count || inlined_runs != verifier->runs_count)
            {
                return _rejected(verifier, rule_t::record_inlined, NO_FUNCTION, NO_OFFSET);
            }
            // Every element belongs to a function: one past the last function's is no function's.
            if (name != verifier->names_count)
            {
                return _rejected(verifier, rule_t::record_name, NO_FUNCTION, NO_OFFSET);
            }
            // The types and the modes past the functions' are the signatures' (006/01 R3), whose check holds them
            // whole.
            verifier->types_end = types;
            verifier->modes_end = modes;
            verifier->resume.functions = function_count;
            verifier->resume.names = name;
            verifier->resume.types = types;
            verifier->resume.modes = modes;
            verifier->resume.code = code;
            verifier->resume.constants = constants;
            verifier->resume.tables = tables;
            verifier->resume.entries = entries;
            verifier->resume.slots = slots;
            verifier->resume.inlined = inlined;
            verifier->resume.inlined_runs = inlined_runs;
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

        // ---- the signatures (plans/006-abstraction 01 R3) -----------------------------------------------------------

        // Each signature's types and modes the runs after the previous one's, past the functions', as a function's are;
        // its counts within a function's; its modes modes and its write-backs its scalar `&mutable` parameters; and a
        // slot for each address parameter, a run after the previous signature's, each a parameter's or a result's of a
        // record of the block's numbered among its kind in order, the parameters' first, no result a span's or a
        // function value's, and a parameter's function value naming an earlier signature, so no signature holds
        // itself. Every signature is checked here, before any instruction reads one against its arguments.
        static bool _check_signatures(_verifier_t *verifier)
        {
            uint64_t types = verifier->types_end;
            uint64_t modes = verifier->modes_end;
            uint64_t slots = 0;
            if (verifier->from.signatures > 0)
            {
                // Past the signatures a verification before held (04 R3 (b)), where theirs end.
                types = verifier->from.signature_types;
                modes = verifier->from.signature_modes;
                slots = verifier->from.signature_slots;
            }
            else if (verifier->room && verifier->signature_count > 0)
            {
                // The compile-time program's signatures' parts start past the functions' parts' room (04 R19), zeros
                // between.
                const uint32_t *entry = verifier->signatures;
                bool held = entry[0] >= types && entry[0] <= verifier->types_count && entry[4] >= modes && entry[4] <= verifier->modes_count;
                for (uint64_t at = types; at < entry[0] && held; at++)
                {
                    held = verifier->types[at] == 0;
                }
                for (uint64_t at = modes; at < entry[4] && held; at++)
                {
                    held = verifier->modes[at] == 0;
                }
                if (!held)
                {
                    return _rejected(verifier, rule_t::signature_types, NO_FUNCTION, NO_OFFSET);
                }
                types = entry[0];
                modes = entry[4];
            }
            for (uint32_t index = verifier->from.signatures; index < verifier->signature_count; index++)
            {
                const uint32_t *entry = verifier->signatures + _SIGNATURE_WORDS * index;
                uint32_t parameters = entry[1];
                uint32_t results = entry[2];
                uint32_t write_backs = entry[3];
                uint64_t first_type = types;
                if (!_next_run(entry[0], static_cast<uint64_t>(parameters) + results, &types, verifier->types_count))
                {
                    return _rejected(verifier, rule_t::signature_types, NO_FUNCTION, NO_OFFSET);
                }
                uint32_t addresses = 0;
                for (uint64_t type = first_type; type < types; type++)
                {
                    bool parameter = type < first_type + parameters;
                    bool address = verifier->types[type] == static_cast<uint8_t>(type_t::address);
                    if (verifier->types[type] >= TYPE_COUNT && !(parameter && address))
                    {
                        return _rejected(verifier, rule_t::signature_types, NO_FUNCTION, NO_OFFSET);
                    }
                    addresses += parameter && address ? 1 : 0;
                }
                if (parameters > PARAMETERS_MAXIMUM || results > RESULTS_MAXIMUM || write_backs > results || write_backs > parameters)
                {
                    return _rejected(verifier, rule_t::signature_counts, NO_FUNCTION, NO_OFFSET);
                }
                uint64_t first_mode = modes;
                if (!_next_run(entry[4], parameters, &modes, verifier->modes_count))
                {
                    return _rejected(verifier, rule_t::signature_modes, NO_FUNCTION, NO_OFFSET);
                }
                uint32_t mutable_count = 0;
                for (uint64_t mode = first_mode; mode < modes; mode++)
                {
                    if (verifier->modes[mode] >= PARAMETER_MODE_COUNT)
                    {
                        return _rejected(verifier, rule_t::signature_modes, NO_FUNCTION, NO_OFFSET);
                    }
                    bool address = verifier->types[first_type + (mode - first_mode)] == static_cast<uint8_t>(type_t::address);
                    mutable_count += verifier->modes[mode] == static_cast<uint8_t>(parameter_mode_t::mutable_reference) && !address ? 1 : 0;
                }
                if (mutable_count != write_backs)
                {
                    return _rejected(verifier, rule_t::signature_modes, NO_FUNCTION, NO_OFFSET);
                }
                uint64_t first_slot = slots;
                if (!_next_run(entry[5], addresses, &slots, verifier->signature_slot_count))
                {
                    return _rejected(verifier, rule_t::signature_slots, NO_FUNCTION, NO_OFFSET);
                }
                uint32_t parameter_slots = 0;
                uint32_t result_slots = 0;
                for (uint64_t at = first_slot; at < slots; at++)
                {
                    const slot_t &slot = verifier->signature_slots[at];
                    bool held = slot.record < verifier->record_count &&
                                (slot.kind == slot_kind_t::parameter ? result_slots == 0 && slot.place == parameter_slots++ && (!_is_function_value(verifier, slot.record) || _signature_of(verifier, slot.record) < index)
                                 : slot.kind == slot_kind_t::result  ? slot.place == result_slots++ && !_is_view(verifier, slot.record)
                                                                     : false);
                    if (!held)
                    {
                        return _rejected(verifier, rule_t::signature_slots, NO_FUNCTION, NO_OFFSET);
                    }
                }
            }
            // Every type, mode and slot past the functions' is a signature's.
            if (types != verifier->types_count)
            {
                return _rejected(verifier, rule_t::signature_types, NO_FUNCTION, NO_OFFSET);
            }
            if (modes != verifier->modes_count)
            {
                return _rejected(verifier, rule_t::signature_modes, NO_FUNCTION, NO_OFFSET);
            }
            if (slots != verifier->signature_slot_count)
            {
                return _rejected(verifier, rule_t::signature_slots, NO_FUNCTION, NO_OFFSET);
            }
            verifier->resume.signatures = verifier->signature_count;
            verifier->resume.signature_types = types;
            verifier->resume.signature_modes = modes;
            verifier->resume.signature_slots = slots;
            return true;
        }

        // ---- the host's functions and their traps (plans/007-boundary 02 B1, N1, N9) --------------------------------

        // A declaration's module and own name, a dot between them, where the one before's ended; `*end` is past them.
        static bool _host_names_next(const _verifier_t *verifier, uint32_t first, uint32_t module, uint32_t own, uint64_t *end)
        {
            uint32_t dot = module == 0 ? 0 : 1;
            uint64_t length = uint64_t{module} + dot + own;
            if ((first != *end && !verifier->room) || uint64_t{first} + length > verifier->host_names_size || own == 0)
            {
                return false;
            }
            *end = verifier->room ? *end + length : uint64_t{first} + length;
            const char *names = verifier->host_names + first;
            return core::valid_utf8_length(names, module) == module && (dot == 0 || names[module] == '.') && core::valid_utf8_length(names + module + dot, own) == own;
        }

        // `first` before `second` by its module and then its name.
        static int32_t _compare_host_names(const _verifier_t *verifier, const uint32_t *first, uint32_t first_own, const uint32_t *second, uint32_t second_own)
        {
            const char *names = verifier->host_names;
            int32_t module = core::compare({.data = names + first[0], .length = first[1]}, {.data = names + second[0], .length = second[1]});
            uint32_t dot = first[1] == 0 ? 0 : 1; // both have a module or neither has, once the modules are equal
            return module != 0 ? module : core::compare({.data = names + first[0] + first[1] + dot, .length = first_own}, {.data = names + second[0] + second[1] + dot, .length = second_own});
        }

        static core::string_view_t _form_name(const _verifier_t *verifier, uint32_t form)
        {
            return {.data = verifier->text_names + verifier->text_forms[form].name_first, .length = verifier->text_forms[form].name_length};
        }

        // Whether `form` is a type of the host's a method may be of: a handle's, or a struct's it declares, which each
        // block but the compile-time program's lists.
        static bool _is_method_type(const _verifier_t *verifier, uint32_t form)
        {
            return form < verifier->text_form_count && _is_hosts_alone(verifier, verifier->text_forms[form]);
        }

        // A signature as a function's record or the signatures' section has it: its parameters' types and then its
        // results', and the slots of its address parameters, in their order.
        struct _signature_view_t
        {
            const uint8_t *types;
            uint32_t parameters;
            uint32_t scalars; // its results that are no write-back
            const slot_t *slots;
            uint32_t slot_count;
        };

        static bool _values_hold(const _verifier_t *verifier, const _signature_view_t &taken, const uint32_t *given_forms, uint32_t stride);

        // A signature of the signatures' section, as `_forms_hold` reads one.
        static _signature_view_t _signature_view(const _verifier_t *verifier, uint32_t signature)
        {
            const uint32_t *taken = verifier->signatures + _SIGNATURE_WORDS * signature;
            uint32_t addresses = 0;
            for (uint32_t parameter = 0; parameter < taken[1]; parameter++)
            {
                addresses += verifier->types[taken[0] + parameter] == static_cast<uint8_t>(type_t::address) ? 1 : 0;
            }
            return {.types = verifier->types + taken[0], .parameters = taken[1], .scalars = taken[2] - taken[3], .slots = verifier->signature_slots + taken[5], .slot_count = addresses};
        }

        // The forms of a signature's values, `forms` from `*next`, where `first` says they are: one for each parameter
        // but its struct results' addresses, which are its last, then one for each declared result, a scalar's of the
        // next type it gives back and a record's of the next result's slot; `*next` past them.
        static bool _forms_hold(const _verifier_t *verifier, const _signature_view_t &taken, core::view_t<const uint32_t> forms, uint32_t first, uint64_t *next)
        {
            uint32_t parameters = taken.parameters;
            uint64_t from = *next;
            if (!_next_run(first, uint64_t{parameters} + taken.scalars, next, forms.count))
            {
                return false;
            }
            return _values_hold(verifier, taken, forms.data + from, 1);
        }

        // The same of forms that stand `stride` words from one another.
        static bool _values_hold(const _verifier_t *verifier, const _signature_view_t &taken, const uint32_t *given_forms, uint32_t stride)
        {
            const uint32_t parameters = taken.parameters;
            for (uint32_t at = 0; at < parameters + taken.scalars; at++)
            {
                if (given_forms[at * stride] >= verifier->text_form_count)
                {
                    return false;
                }
            }
            uint32_t slot = 0;
            uint32_t given = 0;
            for (; given < parameters; given++)
            {
                bool address = taken.types[given] == static_cast<uint8_t>(type_t::address);
                if (address && (slot >= taken.slot_count || taken.slots[slot].kind == slot_kind_t::result))
                {
                    break;
                }
                if (verifier->text_types.data[given_forms[given * stride]] != (address ? RECORD_BASE + taken.slots[slot].record : uint32_t{taken.types[given]}))
                {
                    return false;
                }
                slot += address ? 1 : 0;
            }
            for (uint32_t last = given; last < parameters; last++)
            {
                if (taken.types[last] != static_cast<uint8_t>(type_t::address))
                {
                    return false;
                }
            }
            uint32_t records = parameters - given;
            if (slot + records != taken.slot_count)
            {
                return false;
            }
            uint32_t scalar = 0;
            uint32_t record = 0;
            for (uint32_t at = given; at < parameters + taken.scalars; at++)
            {
                uint32_t type = verifier->text_types.data[given_forms[at * stride]];
                bool held = type < TYPE_COUNT ? scalar < taken.scalars && taken.types[parameters + scalar] == type : record < records && RECORD_BASE + taken.slots[slot + record].record == type;
                if (!held)
                {
                    return false;
                }
                scalar += type < TYPE_COUNT ? 1 : 0;
                record += type < TYPE_COUNT ? 0 : 1;
            }
            return true;
        }

        // Whether a signature takes a value: its first parameter is no address of a result's.
        static bool _takes_a_value(const _verifier_t *verifier, uint32_t signature)
        {
            const uint32_t *taken = verifier->signatures + _SIGNATURE_WORDS * signature;
            return taken[1] > 0 && (verifier->types[taken[0]] != static_cast<uint8_t>(type_t::address) || verifier->signature_slots[taken[5]].kind == slot_kind_t::parameter);
        }

        // Whether a signature writes nothing a parameter lends (T2).
        static bool _lends_nothing(const _verifier_t *verifier, uint32_t signature)
        {
            const uint32_t *taken = verifier->signatures + _SIGNATURE_WORDS * signature;
            for (uint32_t parameter = 0; parameter < taken[1]; parameter++)
            {
                if (verifier->modes[taken[4] + parameter] == static_cast<uint8_t>(parameter_mode_t::mutable_reference))
                {
                    return false;
                }
            }
            return true;
        }

        // Whether an event's signature takes values alone, no span and no function among them, and gives nothing back
        // (20, "Events and emit").
        static bool _takes_values_alone(const _verifier_t *verifier, uint32_t signature)
        {
            const uint32_t *taken = verifier->signatures + _SIGNATURE_WORDS * signature;
            const _signature_view_t view = _signature_view(verifier, signature);
            bool held = taken[2] == 0;
            for (uint32_t parameter = 0; parameter < taken[1] && held; parameter++)
            {
                held = verifier->modes[taken[4] + parameter] == static_cast<uint8_t>(parameter_mode_t::value);
            }
            for (uint32_t slot = 0; slot < view.slot_count && held; slot++)
            {
                held = view.slots[slot].kind == slot_kind_t::parameter && !_is_view(verifier, view.slots[slot].record);
            }
            return held;
        }

        // Whether a function form's children are the values of its record's signature: each parameter's of its type and
        // passed as it is, then each declared result's (04-3).
        static bool _function_form_holds(const _verifier_t *verifier, const text_form_t &form)
        {
            const uint32_t signature = _signature_of(verifier, form.operand);
            if (signature >= verifier->signature_count)
            {
                return false;
            }
            const _signature_view_t taken = _signature_view(verifier, signature);
            const text_child_t *children = verifier->text_children + form.first_child;
            static_assert(sizeof(text_child_t) % sizeof(uint32_t) == 0 && alignof(text_child_t) == alignof(uint32_t), "a child's form is a word among words");
            if (form.child_count != taken.parameters + taken.scalars || (form.child_count > 0 && !_values_hold(verifier, taken, &children->form, sizeof(text_child_t) / sizeof(uint32_t))))
            {
                return false;
            }
            const uint8_t *modes = verifier->modes + verifier->signatures[_SIGNATURE_WORDS * signature + 4];
            uint32_t results = 0; // the struct results' addresses, the last parameters
            for (uint32_t slot = 0; slot < taken.slot_count; slot++)
            {
                results += taken.slots[slot].kind == slot_kind_t::result ? 1 : 0;
            }
            bool held = true;
            for (uint32_t at = 0; at < form.child_count && held; at++)
            {
                held = children[at].value_low == (at < taken.parameters - results ? uint32_t{modes[at]} : FUNCTION_RESULT);
            }
            return held;
        }

        // Whether a function's form takes a function, which a script's may and no function a host is given does (20).
        static bool _takes_function(const _verifier_t *verifier, const text_form_t &form)
        {
            bool takes = false;
            for (uint32_t child = 0; child < form.child_count && !takes; child++)
            {
                takes = verifier->text_forms[verifier->text_children[form.first_child + child].form].kind == text_kind_t::function;
            }
            return takes;
        }

        // Whether each function form among a host's function's, `first` to `last`, is a parameter's by value and takes
        // no function, and its function is one that may call script; none other takes one (20).
        static bool _functions_given(const _verifier_t *verifier, const uint32_t *entry, uint64_t first, uint64_t last)
        {
            const uint8_t *modes = verifier->modes + verifier->signatures[_SIGNATURE_WORDS * entry[4] + 4];
            const uint32_t parameters = verifier->signatures[_SIGNATURE_WORDS * entry[4] + 1];
            bool held = true;
            for (uint64_t at = first; at < last && held; at++)
            {
                const uint32_t parameter = static_cast<uint32_t>(at - first);
                const text_form_t &form = verifier->text_forms[verifier->host_function_forms[at]];
                const bool function = form.kind == text_kind_t::function;
                held = !function || (!_takes_function(verifier, form) && parameter < parameters && modes[parameter] == static_cast<uint8_t>(parameter_mode_t::value) && entry[5] == static_cast<uint32_t>(host_effect_t::may_call_script));
            }
            return held;
        }

        // The functions of its host's the program calls, by their modules, their types and their names, rising, and
        // then their traps, by their modules and names: each name where the one before's ended, and nothing past the
        // last. A compile-time program's grow with it, so they stand in any order and their names among each other.
        static bool _check_host_functions(_verifier_t *verifier)
        {
            for (uint32_t index = verifier->from.text_forms; index < verifier->text_form_count; index++)
            {
                if (verifier->text_forms[index].kind == text_kind_t::function && !_function_form_holds(verifier, verifier->text_forms[index]))
                {
                    return _rejected(verifier, rule_t::function_form, NO_FUNCTION, NO_OFFSET);
                }
            }
            uint64_t end = verifier->room ? 0 : verifier->host_constant_names;
            uint64_t forms = 0;
            uint64_t traps = 0;
            for (uint32_t index = 0; index < verifier->host_function_count; index++)
            {
                const uint32_t *entry = verifier->host_functions + _HOST_FUNCTION_WORDS * index;
                const uint32_t *before = index == 0 || verifier->room ? nullptr : entry - _HOST_FUNCTION_WORDS;
                bool typed = entry[2] != 0;
                bool held = _host_names_next(verifier, entry[0], entry[1], entry[3], &end) && typed == (entry[1] == 0) && (!typed || _is_method_type(verifier, entry[2] - 1)) &&
                            entry[4] < verifier->signature_count && entry[5] < HOST_EFFECT_COUNT;
                if (held && before != nullptr)
                {
                    // By the module, then the type, then the name, so no two rows are one function.
                    core::string_view_t module = {.data = verifier->host_names + entry[0], .length = entry[1]};
                    int32_t order = core::compare({.data = verifier->host_names + before[0], .length = before[1]}, module);
                    order = order != 0 || !typed ? order : core::compare(_form_name(verifier, before[2] - 1), _form_name(verifier, entry[2] - 1));
                    order = order != 0 ? order : _compare_host_names(verifier, before, before[3], entry, entry[3]);
                    held = order < 0;
                }
                bool quiet = held && (entry[5] == static_cast<uint32_t>(host_effect_t::pure) || entry[5] == static_cast<uint32_t>(host_effect_t::reads));
                // An event is its module's own, and names no trap.
                bool event = held && entry[5] == static_cast<uint32_t>(host_effect_t::event);
                if (!held || (quiet && !_lends_nothing(verifier, entry[4])) || (event && (typed || entry[8] != 0 || !_takes_values_alone(verifier, entry[4]))))
                {
                    return _rejected(verifier, rule_t::host_function, NO_FUNCTION, NO_OFFSET);
                }
                uint64_t first = forms;
                if (!_forms_hold(verifier, _signature_view(verifier, entry[4]), {.data = verifier->host_function_forms, .count = verifier->host_function_form_count}, entry[6], &forms) || !_functions_given(verifier, entry, first, forms))
                {
                    return _rejected(verifier, rule_t::host_function_form, NO_FUNCTION, NO_OFFSET);
                }
                // A method's type is its first parameter's, the receiver's.
                if (typed && (!_takes_a_value(verifier, entry[4]) || verifier->host_function_forms[first] != entry[2] - 1))
                {
                    return _rejected(verifier, rule_t::host_function, NO_FUNCTION, NO_OFFSET);
                }
                uint64_t raised = traps;
                held = _next_run(entry[7], entry[8], &traps, verifier->host_function_trap_count);
                for (uint64_t at = raised; at < traps && held; at++)
                {
                    held = verifier->host_function_traps[at] < verifier->host_trap_count && (at == raised || verifier->host_function_traps[at - 1] < verifier->host_function_traps[at]);
                }
                if (!held)
                {
                    return _rejected(verifier, rule_t::host_trap, NO_FUNCTION, NO_OFFSET);
                }
            }
            if (forms != verifier->host_function_form_count)
            {
                return _rejected(verifier, rule_t::host_function_form, NO_FUNCTION, NO_OFFSET);
            }
            bool held = traps == verifier->host_function_trap_count;
            for (uint32_t index = 0; index < verifier->host_trap_count && held; index++)
            {
                const uint32_t *entry = verifier->host_traps + _HOST_TRAP_WORDS * index;
                const uint32_t *before = index == 0 || verifier->room ? nullptr : entry - _HOST_TRAP_WORDS;
                held = _host_names_next(verifier, entry[0], entry[1], entry[2], &end) && entry[1] != 0 && (before == nullptr || _compare_host_names(verifier, before, before[2], entry, entry[2]) < 0);
            }
            return (held && end == verifier->host_names_size) || _rejected(verifier, rule_t::host_trap, NO_FUNCTION, NO_OFFSET);
        }

        // Each table its header's four words, the low bound's two, its count and its default, then its offsets, where
        // the previous table ended, and the last ending with the section.
        static bool _check_tables(_verifier_t *verifier)
        {
            uint64_t next = verifier->from.table_words;
            for (uint32_t index = verifier->from.directory; index < verifier->directory_count; index++)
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
            verifier->resume.directory = verifier->directory_count;
            verifier->resume.table_words = next;
            return true;
        }

        static core::string_view_t _name(const _verifier_t *verifier, uint32_t function)
        {
            const _function_record_t &record = verifier->records[function];
            return {.data = verifier->names + record.name_first, .length = record.name_length};
        }

        // The callable functions' names strictly increasing, so sorted for `find` and each unique (R5, AQ8), and their
        // values' forms, each function's where the one before's ended and nothing past the last's (03-2).
        static bool _check_names(_verifier_t *verifier)
        {
            uint64_t forms = 0;
            for (uint32_t index = 0; index < verifier->name_index_count / _CALLABLE_WORDS; index++)
            {
                const uint32_t *entry = verifier->name_index + _CALLABLE_WORDS * index;
                uint32_t function = entry[0];
                if (function >= verifier->header->function_count)
                {
                    return _rejected(verifier, rule_t::name_index, NO_FUNCTION, NO_OFFSET);
                }
                if (index > 0 && _compare_names(_name(verifier, entry[-static_cast<int32_t>(_CALLABLE_WORDS)]), _name(verifier, function)) >= 0)
                {
                    return _rejected(verifier, rule_t::name_index, function, NO_OFFSET);
                }
                // A function with no source is no host's to call, so a run's first frame always has a place (006/01
                // R24).
                const _function_record_t &record = verifier->records[function];
                if ((record.flags & FUNCTION_NO_SOURCE) != 0)
                {
                    return _rejected(verifier, rule_t::function_source, function, NO_OFFSET);
                }
                // Its address parameters' slots stand past its memory's, and one of captures is no part of what it
                // takes.
                const slot_t *slots = verifier->slots + record.slots_first;
                uint32_t memory = 0;
                while (memory < record.slots_count && slots[memory].kind == slot_kind_t::memory)
                {
                    memory++;
                }
                const _signature_view_t taken = {.types = verifier->types + record.types_first, .parameters = record.parameter_count, .scalars = record.result_count - record.write_back_count, .slots = slots + memory, .slot_count = record.slots_count - memory};
                const uint64_t first = forms;
                bool held = _forms_hold(verifier, taken, {.data = verifier->entry_forms, .count = verifier->entry_form_count}, entry[1], &forms);
                for (uint64_t at = first; at < forms && held; at++)
                {
                    held = verifier->text_forms[verifier->entry_forms[at]].kind != text_kind_t::function; // which no host gives (04 Q5)
                }
                if (!held)
                {
                    return _rejected(verifier, rule_t::entry_form, function, NO_OFFSET);
                }
            }
            // Each default a struct's field's, of its type, by the forms and then the fields, rising (03-3).
            uint32_t words = 0;
            const uint32_t *defaults = _view<uint32_t>(verifier, _section_t::type_defaults, &words);
            for (uint32_t index = 0; index < words / _TYPE_DEFAULT_WORDS; index++)
            {
                const uint32_t *row = defaults + _TYPE_DEFAULT_WORDS * index;
                const uint32_t *last = index == 0 ? nullptr : row - _TYPE_DEFAULT_WORDS;
                const uint32_t place = row[1] & ~_DEFAULT_PAST;
                bool rising = last == nullptr || last[0] < row[0] || (last[0] == row[0] && (last[1] & ~_DEFAULT_PAST) < place);
                bool field = rising && row[0] < verifier->text_form_count && verifier->text_forms[row[0]].kind == text_kind_t::structure && place < verifier->text_forms[row[0]].child_count;
                const uint32_t type = !field ? 0 : verifier->text_children[verifier->text_forms[row[0]].first_child + place].form;
                const uint64_t value = uint64_t{row[3]} << 32 | row[2];
                if (!field || !((row[1] & _DEFAULT_PAST) != 0 ? value == 0 && _may_be_past(verifier, type) : _default_holds(verifier, type, value)))
                {
                    return _rejected(verifier, rule_t::type_default, NO_FUNCTION, NO_OFFSET);
                }
            }
            uint32_t length = 0;
            const char *path = _view<char>(verifier, _section_t::root_path, &length);
            if (core::valid_utf8_length(path, length) != length)
            {
                return _rejected(verifier, rule_t::root_path, NO_FUNCTION, NO_OFFSET);
            }
            return forms == verifier->entry_form_count || _rejected(verifier, rule_t::entry_form, NO_FUNCTION, NO_OFFSET);
        }

        // The debug info's paths (plans/003 09 R15), as block.h lays them out: their count, each one's place, each
        // where the previous ended and none empty, then their bytes, which end the section. A block without debug info
        // has none.
        static bool _check_paths(_verifier_t *verifier)
        {
            uint32_t size = verifier->paths_size;
            if (!verifier->debug || size == 0)
            {
                return verifier->debug || size == 0 ? true : _rejected(verifier, rule_t::debug_paths, NO_FUNCTION, NO_OFFSET);
            }
            uint32_t count = 0;
            if (size >= sizeof(uint32_t))
            {
                memcpy(&count, verifier->paths, sizeof(count));
            }
            uint64_t bytes = sizeof(uint32_t) + static_cast<uint64_t>(count) * sizeof(_path_t);
            if (size < sizeof(uint32_t) || bytes > size)
            {
                return _rejected(verifier, rule_t::debug_paths, NO_FUNCTION, NO_OFFSET);
            }
            uint64_t next = 0;
            for (uint32_t file = 0; file < count; file++)
            {
                _path_t path = {};
                memcpy(&path, verifier->paths + sizeof(uint32_t) + file * sizeof(_path_t), sizeof(path));
                if (path.first != next || path.length == 0 || bytes + next + path.length > size)
                {
                    return _rejected(verifier, rule_t::debug_paths, NO_FUNCTION, NO_OFFSET);
                }
                next += path.length;
            }
            if (bytes + next != size)
            {
                return _rejected(verifier, rule_t::debug_paths, NO_FUNCTION, NO_OFFSET);
            }
            verifier->path_count = count;
            return true;
        }

        // A position of the debug info's, a function's name's or an entry's: a file of the paths, lines and columns
        // from 1, and its start no later than its end.
        static bool _placed(const _verifier_t *verifier, const debug_position_t &position, rule_t *broken)
        {
            bool counted = position.line > 0 && position.column > 0 && position.end_line > 0 && position.end_column > 0;
            bool ordered = position.line < position.end_line || (position.line == position.end_line && position.column <= position.end_column);
            *broken = position.file >= verifier->path_count ? rule_t::debug_file : rule_t::debug_position;
            return position.file < verifier->path_count && counted && ordered;
        }

        // ---- what the program declares (007-boundary 05-3) ----------------------------------------------------------

        // The walk over the listing: its texts, how many the rows so far have named, and how many members are the
        // declarations' own, before the first of a member's.
        struct _listed_walk_t
        {
            const uint32_t *text; // the texts' count, then their ends
            const char *bytes;
            uint32_t text_count;
            uint32_t named;
            const uint32_t *declarations;
            const uint32_t *members;
            const uint32_t *annotations;
            const uint32_t *documentation;
            uint32_t declaration_count;
            uint32_t member_count;
            uint32_t outer_count;
            uint32_t annotation_count;
            uint32_t documentation_count;
        };

        // Where a declaration's members begin, and a member's own: a run ends where the next one's begins.
        static uint32_t _members_of(const _listed_walk_t &walk, uint32_t declaration)
        {
            return declaration < walk.declaration_count ? walk.declarations[_DECLARATION_WORDS * declaration + 3] : walk.outer_count;
        }

        static uint32_t _inner_of(const _listed_walk_t &walk, uint32_t member)
        {
            return member < walk.member_count ? walk.members[_MEMBER_WORDS * member + 4] : walk.member_count;
        }

        static bool _is_case(const uint32_t *row)
        {
            return (row[1] & 0xFF) == static_cast<uint32_t>(member_kind_t::enum_case);
        }

        // A member's form; a case has none, its value standing there.
        static uint32_t _member_form(const uint32_t *row)
        {
            return _is_case(row) ? NOT_LISTED : row[2];
        }

        static core::string_view_t _listed_text(const _listed_walk_t &walk, uint32_t number)
        {
            const uint32_t from = number == 0 ? 0 : walk.text[number];
            return {.data = walk.bytes + from, .length = walk.text[1 + number] - from};
        }

        // Whether a row's text is one of the listing's, the next one when no row before names it, so each has one
        // place.
        static bool _text_listed(_listed_walk_t *walk, uint32_t number, bool needed)
        {
            if (number == NOT_LISTED)
            {
                return !needed;
            }
            const bool next = number == walk->named && number < walk->text_count;
            walk->named += next ? 1 : 0;
            return next || number < walk->named;
        }

        // The texts: a count, where each ends, rising and none empty, then their bytes, each valid UTF-8 and no two
        // one.
        static bool _check_listed_texts(_verifier_t *verifier, _listed_walk_t *walk)
        {
            uint32_t size = 0;
            walk->text = reinterpret_cast<const uint32_t *>(_view<uint8_t>(verifier, _section_t::declared_text, &size));
            if (size == 0)
            {
                return true;
            }
            const uint64_t count = size < sizeof(uint32_t) ? 0 : walk->text[0];
            const uint64_t words = (1 + count) * sizeof(uint32_t);
            if (count == 0 || words > size)
            {
                return false;
            }
            walk->text_count = static_cast<uint32_t>(count);
            walk->bytes = reinterpret_cast<const char *>(walk->text + 1 + count);
            core::hash_map_t<core::string_view_t, uint32_t> met = {.allocator = verifier->hashable.allocator};
            bool held = walk->text[count] == size - words;
            for (uint32_t index = 0; index < count && held; index++)
            {
                held = walk->text[1 + index] > (index == 0 ? 0 : walk->text[index]) && walk->text[1 + index] <= size - words;
                if (held)
                {
                    const core::string_view_t text = _listed_text(*walk, index);
                    held = core::valid_utf8_length(text.data, text.length) == text.length && core::find(&met, text) == nullptr;
                    if (held && !core::insert(&met, text, index))
                    {
                        verifier->refused = true;
                        held = false;
                    }
                }
            }
            core::destroy(&met);
            return held;
        }

        // What a run of members holds, by the kind of what they are in: a generic's type parameters, then its fields or
        // cases; a function's, then its parameters and its results; an interface's member's the last two.
        static bool _member_stands(declared_kind_t in, member_kind_t kind, member_kind_t before)
        {
            const bool first = static_cast<uint32_t>(before) == MEMBER_KIND_COUNT || before == member_kind_t::type_parameter; // nothing before it, or a type parameter alone
            switch (in)
            {
            case declared_kind_t::function:
            case declared_kind_t::method:
                return (kind == member_kind_t::type_parameter && first && in == declared_kind_t::function) || (kind == member_kind_t::parameter && (first || before == kind)) || kind == member_kind_t::result;
            case declared_kind_t::structure:
                return (kind == member_kind_t::type_parameter && first) || kind == member_kind_t::field;
            case declared_kind_t::enumeration:
                return (kind == member_kind_t::type_parameter && first) || kind == member_kind_t::enum_case;
            case declared_kind_t::interface:
                return kind == member_kind_t::member;
            case declared_kind_t::constant:
            case declared_kind_t::type:
                return false;
            }
            return false;
        }

        // A name of a text form's or one of its children, against a row's text.
        static bool _same_text(const _verifier_t *verifier, const _listed_walk_t &walk, uint32_t number, uint32_t first, uint32_t length)
        {
            return core::equal(_listed_text(walk, number), {.data = verifier->text_names + first, .length = length});
        }

        // One row of the members in `in`, `before` the one before it there. Its own members are held where their run
        // is.
        static bool _member_row_holds(const _verifier_t *verifier, _listed_walk_t *walk, uint32_t index, declared_kind_t in, member_kind_t before)
        {
            const uint32_t *row = walk->members + _MEMBER_WORDS * index;
            const uint32_t kind = row[1] & 0xFF;
            const uint32_t mode = row[1] >> 8;
            if (kind >= MEMBER_KIND_COUNT || mode >= PARAMETER_MODE_COUNT || (mode != 0 && static_cast<member_kind_t>(kind) != member_kind_t::parameter))
            {
                return false;
            }
            const member_kind_t made = static_cast<member_kind_t>(kind);
            const bool typeless = made == member_kind_t::member || made == member_kind_t::type_parameter;
            const bool stands = made == member_kind_t::payload_field ? before == made || static_cast<uint32_t>(before) == MEMBER_KIND_COUNT : _member_stands(in, made, before);
            const bool named = _text_listed(walk, row[0], made != member_kind_t::result) && (made != member_kind_t::result || row[0] == NOT_LISTED);
            const bool holds = made == member_kind_t::enum_case || made == member_kind_t::member || _inner_of(*walk, index + 1) == row[4];
            // A case's value may be any here: its enum's form says which are its own (_members_match).
            const bool typed = made == member_kind_t::enum_case || (_text_listed(walk, row[3], false) && (typeless ? row[2] == NOT_LISTED : row[2] == NOT_LISTED || row[2] < verifier->text_form_count));
            return stands && named && holds && typed;
        }

        // A declaration's members against its type's form: a struct's fields and an enum's cases by number, name, type
        // and value; and an interface's members' receivers, which are of it.
        static bool _members_match(const _verifier_t *verifier, const _listed_walk_t &walk, uint32_t declaration)
        {
            const uint32_t own_form = walk.declarations[_DECLARATION_WORDS * declaration + 2];
            const text_form_t &form = verifier->text_forms[own_form];
            const uint32_t first = _members_of(walk, declaration);
            const uint32_t count = _members_of(walk, declaration + 1) - first;
            bool held = form.kind == text_kind_t::interface || form.child_count == count;
            for (uint32_t index = 0; index < count && held; index++)
            {
                const uint32_t *row = walk.members + _MEMBER_WORDS * (first + index);
                const uint32_t *own = walk.members + _MEMBER_WORDS * row[4];
                const uint32_t own_count = _inner_of(walk, first + index + 1) - row[4];
                if (form.kind == text_kind_t::interface)
                {
                    held = own_count > 0 && own[2] == own_form && (own[1] & 0xFF) == static_cast<uint32_t>(member_kind_t::parameter);
                    continue;
                }
                const text_child_t &child = verifier->text_children[form.first_child + index];
                held = _same_text(verifier, walk, row[0], child.name_first, child.name_length);
                if (form.kind == text_kind_t::structure)
                {
                    held = held && row[2] == child.form;
                    continue;
                }
                if (form.kind == text_kind_t::enumeration)
                {
                    held = held && row[2] == child.value_low && row[3] == child.value_high && own_count == 0;
                    continue;
                }
                const text_form_t &payload = verifier->text_forms[child.form];
                held = held && row[2] == index && row[3] == 0 && own_count == payload.child_count;
                for (uint32_t field = 0; field < own_count && held; field++)
                {
                    held = own[_MEMBER_WORDS * field + 2] == verifier->text_children[payload.first_child + field].form;
                }
            }
            return held;
        }

        // A function a host can call, by the name it is found by, its values' forms the ones it is called with.
        static bool _callable_matches(const _verifier_t *verifier, const _listed_walk_t &walk, uint32_t index_of)
        {
            const uint32_t *declaration = walk.declarations + _DECLARATION_WORDS * index_of;
            const uint32_t first = _members_of(walk, index_of);
            const uint32_t count = _members_of(walk, index_of + 1) - first;
            uint32_t place = 0;
            if (!find_callable(verifier->program, _listed_text(walk, declaration[0]), &place))
            {
                return false;
            }
            const callable_t called = callable(verifier->program, place);
            bool held = called.function == declaration[4] && called.forms.count == count;
            for (uint32_t index = 0; index < count && held; index++)
            {
                held = _member_form(walk.members + _MEMBER_WORDS * (first + index)) == called.forms.data[index];
            }
            return held;
        }

        // One row of the declarations, its members' rows held: its kind, its flags, its type and what it holds, in the
        // module whose declarations are `first` to `end`.
        static bool _declaration_row_holds(const _verifier_t *verifier, _listed_walk_t *walk, uint32_t index, uint32_t first)
        {
            const uint32_t *row = walk->declarations + _DECLARATION_WORDS * index;
            const declared_kind_t kind = static_cast<declared_kind_t>(row[1] & 0xFF);
            const uint32_t flags = row[1] >> 8;
            const bool generic = (flags & DECLARED_GENERIC) != 0;
            const bool instance = (flags & DECLARED_INSTANCE) != 0;
            const bool called = kind == declared_kind_t::function || kind == declared_kind_t::method;
            const bool typed = kind == declared_kind_t::structure || kind == declared_kind_t::enumeration;
            if ((flags & ~DECLARED_FLAGS) != 0 || (generic && instance) || (instance && !typed) || (generic && !typed && !called) || (row[2] == NOT_LISTED ? !called && !generic && kind != declared_kind_t::constant : called || generic) ||
                (row[2] != NOT_LISTED && row[2] >= verifier->text_form_count))
            {
                return false;
            }
            for (uint32_t member = _members_of(*walk, index); member < _members_of(*walk, index + 1) && generic; member++)
            {
                const uint32_t *held = walk->members + _MEMBER_WORDS * member;
                bool told = _is_case(held) ? held[2] != 0 || held[3] != 0 : held[2] != NOT_LISTED; // its instances tell theirs
                for (uint32_t own = _inner_of(*walk, member); own < _inner_of(*walk, member + 1) && !told; own++)
                {
                    told = walk->members[_MEMBER_WORDS * own + 2] != NOT_LISTED;
                }
                if (told)
                {
                    return false;
                }
            }
            if (called)
            {
                return row[4] == NOT_LISTED || (!generic && _callable_matches(verifier, *walk, index));
            }
            if (kind == declared_kind_t::constant)
            {
                const uint32_t *array = row[4] < verifier->array_count ? verifier->array_directory + 4 * row[4] : nullptr;
                return row[4] == NOT_LISTED || (array != nullptr && row[2] != NOT_LISTED && array[2] == 1 && array[0] == verifier->text_types.data[row[2]]);
            }
            // An instance's generic, before it in its module; nothing else of a type's is there.
            const uint32_t *origin = instance && row[4] >= first && row[4] < index ? walk->declarations + _DECLARATION_WORDS * row[4] : nullptr;
            if (instance ? origin == nullptr || (origin[1] & 0xFF) != (row[1] & 0xFF) || (origin[1] >> 8 & DECLARED_GENERIC) == 0 : row[4] != NOT_LISTED)
            {
                return false;
            }
            if (generic || kind == declared_kind_t::type)
            {
                return true;
            }
            const text_kind_t form = verifier->text_forms[row[2]].kind;
            const bool right = kind == declared_kind_t::structure ? form == text_kind_t::structure : kind == declared_kind_t::interface ? form == text_kind_t::interface : form == text_kind_t::enumeration || form == text_kind_t::cases;
            return right && _members_match(verifier, *walk, index);
        }

        // The rows that name their holder, a declaration or, past the last, a member: none before the one before it,
        // and where a holder has one row alone, each after it.
        static bool _holders_rise(const _listed_walk_t &walk, const uint32_t *rows, uint32_t count, uint32_t words, bool once)
        {
            bool held = true;
            for (uint32_t index = 0; index < count && held; index++)
            {
                const uint32_t holder = rows[words * index];
                const uint32_t before = index == 0 ? 0 : rows[words * (index - 1)];
                held = holder < uint64_t{walk.declaration_count} + walk.member_count && (index == 0 || (once ? holder > before : holder >= before));
            }
            return held;
        }

        // Every annotation, of one name an element each, in their order, of the one array that holds them all.
        static bool _check_annotation_rows(_verifier_t *verifier, _listed_walk_t *walk)
        {
            core::array_t<uint32_t> uses = {.allocator = verifier->hashable.allocator};   // by its name's text
            core::array_t<uint32_t> arrays = {.allocator = verifier->hashable.allocator}; // the same
            bool held = _holders_rise(*walk, walk->annotations, walk->annotation_count, _ANNOTATION_WORDS, false);
            for (uint32_t index = 0; index < walk->annotation_count && held; index++)
            {
                held = _text_listed(walk, walk->annotations[_ANNOTATION_WORDS * index + 1], true);
            }
            if (held && (!core::resize(&uses, walk->text_count) || !core::resize(&arrays, walk->text_count)))
            {
                verifier->refused = true;
                held = false;
            }
            for (uint32_t index = 0; index < walk->annotation_count && held; index++)
            {
                const uint32_t *row = walk->annotations + _ANNOTATION_WORDS * index + 1;
                uint32_t *used = &uses.data[row[0]];
                held = *used == 0 || arrays.data[row[0]] == row[1];
                arrays.data[row[0]] = row[1];
                if (row[1] == NOT_LISTED)
                {
                    held = held && row[2] == NOT_LISTED;
                }
                else
                {
                    const uint32_t *array = row[1] < verifier->array_count ? verifier->array_directory + 4 * row[1] : nullptr;
                    const uint32_t record = array == nullptr || array[0] < RECORD_BASE ? UINT32_MAX : array[0] - RECORD_BASE;
                    held = held && record < verifier->record_count && _is_structure(verifier, record) && row[2] == *used && row[2] < array[2];
                }
                (*used)++;
            }
            for (uint32_t name = 0; name < uses.count && held; name++)
            {
                held = uses.data[name] == 0 || arrays.data[name] == NOT_LISTED || verifier->array_directory[4 * arrays.data[name] + 2] == uses.data[name];
            }
            core::destroy(&uses);
            core::destroy(&arrays);
            return held;
        }

        // What the program declares: the modules' runs, each declaration's row and its members', each member's own
        // members, the documentation and the annotations of them all, and the texts they name, every run where the one
        // before it ended.
        static bool _check_listing(_verifier_t *verifier)
        {
            _listed_walk_t walk = {};
            uint32_t words = 0;
            const uint32_t *modules = _view<uint32_t>(verifier, _section_t::modules, &words);
            const uint32_t module_count = words / _MODULE_WORDS;
            walk.declarations = _view<uint32_t>(verifier, _section_t::declarations, &words);
            walk.declaration_count = words / _DECLARATION_WORDS;
            walk.members = _view<uint32_t>(verifier, _section_t::members, &words);
            walk.member_count = words / _MEMBER_WORDS;
            walk.outer_count = walk.member_count == 0 ? 0 : walk.members[4]; // its own begin where the declarations' end
            walk.annotations = _view<uint32_t>(verifier, _section_t::annotations, &words);
            walk.annotation_count = words / _ANNOTATION_WORDS;
            walk.documentation = _view<uint32_t>(verifier, _section_t::documentation, &words);
            walk.documentation_count = words / _DOCUMENTATION_WORDS;
            if (!_check_listed_texts(verifier, &walk))
            {
                return !verifier->refused && _rejected(verifier, rule_t::declared_text, NO_FUNCTION, NO_OFFSET);
            }
            for (uint32_t index = 0; index < module_count; index++)
            {
                const uint32_t *row = modules + _MODULE_WORDS * index;
                if (!_text_listed(&walk, row[0], true) || row[1] < (index == 0 ? 0 : row[1 - static_cast<int32_t>(_MODULE_WORDS)]) || (index == 0 && row[1] != 0) || row[1] > walk.declaration_count)
                {
                    return _rejected(verifier, rule_t::module_row, NO_FUNCTION, NO_OFFSET);
                }
            }
            if (module_count == 0 && walk.declaration_count > 0)
            {
                return _rejected(verifier, rule_t::module_row, NO_FUNCTION, NO_OFFSET);
            }
            // The declarations' runs and texts first, since the members' rows are read through them.
            for (uint32_t index = 0; index < walk.declaration_count; index++)
            {
                const uint32_t *row = walk.declarations + _DECLARATION_WORDS * index;
                if ((row[1] & 0xFF) >= DECLARED_KIND_COUNT || !_text_listed(&walk, row[0], true) || (index == 0 && row[3] != 0) || row[3] > _members_of(walk, index + 1))
                {
                    return _rejected(verifier, rule_t::declaration_row, NO_FUNCTION, NO_OFFSET);
                }
            }
            bool runs = walk.outer_count <= walk.member_count && (walk.declaration_count > 0 || walk.member_count == 0);
            for (uint32_t index = 0; index < walk.member_count && runs; index++)
            {
                runs = _inner_of(walk, index) <= _inner_of(walk, index + 1) && (index < walk.outer_count || _inner_of(walk, index) == walk.member_count);
            }
            // Each member's row in its declaration, then the members of members in theirs, which hold none.
            for (uint32_t index = 0; index < walk.declaration_count && runs; index++)
            {
                member_kind_t before = static_cast<member_kind_t>(MEMBER_KIND_COUNT);
                for (uint32_t at = _members_of(walk, index); at < _members_of(walk, index + 1) && runs; at++)
                {
                    const member_kind_t kind = static_cast<member_kind_t>(walk.members[_MEMBER_WORDS * at + 1] & 0xFF);
                    runs = kind != member_kind_t::payload_field && _member_row_holds(verifier, &walk, at, static_cast<declared_kind_t>(walk.declarations[_DECLARATION_WORDS * index + 1] & 0xFF), before);
                    before = kind;
                }
            }
            for (uint32_t holder = 0; holder < walk.outer_count && runs; holder++)
            {
                const bool payload = _is_case(walk.members + _MEMBER_WORDS * holder);
                member_kind_t before = static_cast<member_kind_t>(MEMBER_KIND_COUNT);
                for (uint32_t at = _inner_of(walk, holder); at < _inner_of(walk, holder + 1) && runs; at++)
                {
                    const member_kind_t kind = static_cast<member_kind_t>(walk.members[_MEMBER_WORDS * at + 1] & 0xFF);
                    runs = (kind == member_kind_t::payload_field) == payload && _member_row_holds(verifier, &walk, at, declared_kind_t::method, before);
                    before = kind;
                }
            }
            if (!runs)
            {
                return _rejected(verifier, rule_t::member_row, NO_FUNCTION, NO_OFFSET);
            }
            for (uint32_t index = 0, module = 0; index < walk.declaration_count; index++)
            {
                while (module + 1 < module_count && modules[_MODULE_WORDS * (module + 1) + 1] <= index)
                {
                    module++;
                }
                if (!_declaration_row_holds(verifier, &walk, index, modules[_MODULE_WORDS * module + 1]))
                {
                    return _rejected(verifier, rule_t::declaration_row, NO_FUNCTION, NO_OFFSET);
                }
            }
            bool documented = _holders_rise(walk, walk.documentation, walk.documentation_count, _DOCUMENTATION_WORDS, true);
            for (uint32_t index = 0; index < walk.documentation_count && documented; index++)
            {
                documented = _text_listed(&walk, walk.documentation[_DOCUMENTATION_WORDS * index + 1], true);
            }
            if (!documented)
            {
                return _rejected(verifier, rule_t::documentation_row, NO_FUNCTION, NO_OFFSET);
            }
            if (!_check_annotation_rows(verifier, &walk))
            {
                return !verifier->refused && _rejected(verifier, rule_t::annotation_row, NO_FUNCTION, NO_OFFSET);
            }
            if (walk.named != walk.text_count)
            {
                return _rejected(verifier, rule_t::declared_text, NO_FUNCTION, NO_OFFSET);
            }
            const debug_position_t *places = _view<debug_position_t>(verifier, _section_t::declaration_places, &words);
            bool held = words == (verifier->debug ? walk.declaration_count : 0);
            for (uint32_t index = 0; index < words && held; index++)
            {
                rule_t broken = rule_t::declaration_place;
                held = _placed(verifier, places[index], &broken);
            }
            return held || _rejected(verifier, rule_t::declaration_place, NO_FUNCTION, NO_OFFSET);
        }

        // ---- a function's code --------------------------------------------------------------------------------------

        // `array` of `count` elements, every one zero, its capacity grown to exactly that when it is short.
        template <typename T>
        static bool _zeroed(_verifier_t *verifier, core::array_t<T> *array, uint64_t count)
        {
            core::clear(array);
            bool kept = count <= core::CONTAINER_MAXIMUM_COUNT && core::resize(array, static_cast<uint32_t>(count));
            verifier->refused = verifier->refused || !kept;
            return kept;
        }

        // The arrays a function's walks index by word, zero, and the worklist's room for one entry a word.
        static bool _resized(_verifier_t *verifier, uint32_t count)
        {
            bool kept = _zeroed(verifier, &verifier->marks, count) && _zeroed(verifier, &verifier->first_successor, count) && _zeroed(verifier, &verifier->end_successor, count) &&
                        _zeroed(verifier, &verifier->in_degree, count) && _zeroed(verifier, &verifier->work, count);
            core::clear(&verifier->successors);
            core::clear(&verifier->work);
            return kept;
        }

        // Whether `target` is an instruction's first word of the function's `count` words.
        static bool _is_start(const _verifier_t *verifier, int64_t target, uint32_t count)
        {
            return target >= 0 && target < count && (verifier->marks.data[target] & _START) != 0;
        }

        // A run of control from the instruction at `at` to `target`, an instruction's first word, into the room
        // decoding reserved, which table_use keeps enough (AQ14).
        static bool _add_successor(_verifier_t *verifier, int64_t target)
        {
            PYCO_SCRIPT_ASSERT(verifier->successors.count < verifier->successors.capacity, "decoding reserved every successor");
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
            return format == format_t::jump || format == format_t::switch_table || format == format_t::return_values || format == format_t::trap || format == format_t::trap_message;
        }

        // Whether an instruction of `format` has a target of its own in its second word: a branch or a jump.
        static bool _targets(format_t format)
        {
            switch (format)
            {
            case format_t::branch_registers:
            case format_t::branch_registers_unless:
            case format_t::branch_short:
            case format_t::branch_bool:
            case format_t::branch_bool_unless:
            case format_t::round_registers:
            case format_t::round_short:
            case format_t::round_array:
            case format_t::jump:
                return true;
            default:
                return false;
            }
        }

        static bool _is_round(format_t format)
        {
            return format == format_t::round_registers || format == format_t::round_short || format == format_t::round_array;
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
            if (info.format == format_t::call || info.format == format_t::host_call)
            {
                extent = static_cast<uint32_t>(instruction.a) + (instruction.b > instruction.c ? instruction.b : instruction.c);
            }
            // A call through a function value writes its captures' address into register a + b (006/01 R1), so its
            // window is one past its arguments, whatever its results; and `d` is read.
            if (info.format == format_t::call_function)
            {
                uint32_t window = static_cast<uint32_t>(instruction.a) + (instruction.b + 1u > instruction.c ? instruction.b + 1u : instruction.c);
                extent = window > instruction.d + 1u ? window : instruction.d + 1u;
            }
            // A member call's window holds its receiver's register a and its arguments, b in all, at least the
            // receiver's (006/02 R6); and `d` is read.
            if (info.format == format_t::member_call)
            {
                uint32_t parameters = instruction.b > 0 ? instruction.b : 1u;
                uint32_t window = static_cast<uint32_t>(instruction.a) + (parameters > instruction.c ? parameters : instruction.c);
                extent = window > instruction.d + 1u ? window : instruction.d + 1u;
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
            case format_t::math_call:
            {
                // A function the routine has (every row's type takes every code since 09-3), and every operand it does
                // not take register 0 (09 R17).
                uint32_t function = math_function_of(instruction);
                uint32_t operands = function < core::MATH_FUNCTION_COUNT ? core::math_operands(static_cast<core::math_function_t>(function)) : 0;
                if (operands == 0 || (operands < 2 && instruction.c != 0) || (operands < 3 && math_d_of(instruction) != 0))
                {
                    return _rejected(verifier, rule_t::math_code, index, at);
                }
                break;
            }
            case format_t::narrow_abc:
            case format_t::narrow_abc_count:
            case format_t::narrow_ab:
            case format_t::narrow_ab_immediate:
            {
                // A type of the row's, no other bit, and an immediate that is one of the type's (008/01 L1).
                uint8_t named = narrow_type_of(instruction);
                if (named >= TYPE_COUNT || !in_class(info.operands, static_cast<type_t>(named)))
                {
                    return _rejected(verifier, rule_t::narrow_type, index, at);
                }
                if ((instruction.word & ~narrow_bits(info.format)) != 0)
                {
                    return _rejected(verifier, rule_t::narrow_bits, index, at);
                }
                type_t type = static_cast<type_t>(named);
                if (info.format == format_t::narrow_ab_immediate && !is_canonical(type, narrow_immediate(type, instruction.word)))
                {
                    return _rejected(verifier, rule_t::immediate, index, at);
                }
                break;
            }
            case format_t::integer_division:
            {
                // One of the four functions, of an integer kind (09 R17).
                uint32_t kind = division_kind_of(instruction);
                if (division_function_of(instruction) > static_cast<uint32_t>(core::integer_division_t::mod_euclid) || kind < static_cast<uint32_t>(type_t::int8) ||
                    kind > static_cast<uint32_t>(type_t::uint64))
                {
                    return _rejected(verifier, rule_t::math_code, index, at);
                }
                break;
            }
            case format_t::frame_load:
            case format_t::frame_store:
            {
                // A field of its type in a memory slot (plans/005-data 01 R17).
                if (instruction.b >= TYPE_COUNT)
                {
                    return _rejected(verifier, rule_t::load_type, index, at);
                }
                uint32_t slot = _memory_slot_at(verifier, record, instruction.word);
                const slot_t *held = slot == UINT32_MAX ? nullptr : verifier->slots + record.slots_first + slot;
                if (!held || !_field_at(verifier, held->record, instruction.word - held->place, instruction.b, info.format == format_t::frame_store))
                {
                    return _rejected(verifier, rule_t::memory_access, index, at);
                }
                break;
            }
            case format_t::through_load:
            case format_t::through_store:
                if (instruction.c >= TYPE_COUNT)
                {
                    return _rejected(verifier, rule_t::load_type, index, at);
                }
                break;
            case format_t::address_of:
            {
                uint32_t slot = _memory_slot_at(verifier, record, instruction.word);
                if (slot == UINT32_MAX || verifier->slots[record.slots_first + slot].place != instruction.word)
                {
                    return _rejected(verifier, rule_t::address_slot, index, at);
                }
                break;
            }
            case format_t::frame_release:
            {
                // A counted slot whole, of its own record (07-8).
                uint32_t slot = _memory_slot_at(verifier, record, instruction.word);
                const slot_t *held = slot == UINT32_MAX ? nullptr : verifier->slots + record.slots_first + slot;
                if (!held || held->place != instruction.word || held->record != released_record(instruction) || slot < record.counted_first || slot - record.counted_first >= record.counted_count)
                {
                    return _rejected(verifier, rule_t::release_slot, index, at);
                }
                break;
            }
            case format_t::memory_copy:
            case format_t::memory_zero:
            case format_t::memory_compare:
            {
                // A span's record named by a comparison alone (07 R23: a span is never copied, moved or zeroed); a
                // span's make names its source's, an array's, a fixed array's or a span's (R28). A function value's by
                // none (006/01 R1): it is made by its own rows and read by `call_function` alone. A comparison's record
                // one an equality's walk may compare, none that is or holds an interface value (AQ435).
                uint32_t named = record_of(instruction);
                bool make = instruction.opcode == opcode_t::span_make || instruction.opcode == opcode_t::span_make_mutable;
                if (named >= verifier->record_count || _is_function_value(verifier, named) || (info.format == format_t::memory_compare && !verifier->equatable.data[named]) ||
                    (make ? !(_is_array(verifier, named) || _is_fixed(verifier, named) || _is_span(verifier, named)) : info.format != format_t::memory_compare && _is_span(verifier, named)))
                {
                    return _rejected(verifier, rule_t::record_index, index, at);
                }
                break;
            }
            case format_t::memory_case:
                // A payload record, which one enum lists (C6), or an optional's, which only `make_case` names: an
                // optional has one case to read, its value, in place (plans/005-data 04 R5).
                if (record_of(instruction) >= verifier->record_count || verifier->payload_enumerations.data[record_of(instruction)] == NO_RECORD ||
                    (instruction.opcode == opcode_t::unpack_case && _is_optional(verifier, verifier->payload_enumerations.data[record_of(instruction)])))
                {
                    return _rejected(verifier, rule_t::record_index, index, at);
                }
                break;
            case format_t::case_load:
                if (instruction.c >= TYPE_COUNT)
                {
                    return _rejected(verifier, rule_t::load_type, index, at);
                }
                break;
            case format_t::case_at:
            {
                // A payload's record and its case, as its enum lists them, where it lies there, and no larger than the
                // zeros that stand for another case's (plans/008-speed 02 S15).
                const uint32_t payload = record_of(instruction);
                const uint32_t enumeration = payload < verifier->record_count ? verifier->payload_enumerations.data[payload] : NO_RECORD;
                const uint32_t which = instruction.word & 0xFF;
                if (enumeration == NO_RECORD || _is_optional(verifier, enumeration) || which >= _fields_of(verifier, enumeration).count || _fields_of(verifier, enumeration).data[which] != RECORD_BASE + payload ||
                    instruction.c != _offset_of(verifier, enumeration, which) || verifier->layouts.data[payload].size > NOTHING_BYTES)
                {
                    return _rejected(verifier, rule_t::record_index, index, at);
                }
                break;
            }
            case format_t::case_make:
                break; // by its enum's record, which its reference gives (`_check_memory_reads`)
            case format_t::memory_constant:
                if (instruction.word >= verifier->memory_constant_count)
                {
                    return _rejected(verifier, rule_t::record_index, index, at);
                }
                break;
            case format_t::element_at:
                // An array row's element record, or a fixed one's fixed array record, whose element is a record
                // (plans/005-data 06 R4): `_check_memory_reads` holds it to the array's or the fixed array's reference.
                if (record_of(instruction) >= verifier->record_count)
                {
                    return _rejected(verifier, rule_t::record_index, index, at);
                }
                break;
            case format_t::optional_at:
                // An optional whose value is a record (006/05, AQ626): `_check_memory_reads` holds it to b's reference.
                if (record_of(instruction) >= verifier->record_count || !_is_optional(verifier, record_of(instruction)) || _optional_value_record(verifier, record_of(instruction)) == UINT32_MAX)
                {
                    return _rejected(verifier, rule_t::record_index, index, at);
                }
                break;
            case format_t::constant_address:
                // A constant with a place (plans/006-abstraction 05 R16), which the verified program gives each one
                // named here; one with a reference has none.
                if (instruction.word >= verifier->memory_constant_count)
                {
                    return _rejected(verifier, rule_t::record_index, index, at);
                }
                if (!constant_placed(memory_constant(verifier->program, instruction.word)))
                {
                    return _rejected(verifier, rule_t::constant_place, index, at);
                }
                if (verifier->constant_named.data[instruction.word] == 0)
                {
                    verifier->constant_named.data[instruction.word] = 1;
                    if (!core::push(&verifier->named_constants, instruction.word))
                    {
                        verifier->refused = true;
                        return false;
                    }
                }
                break;
            case format_t::string_compare:
                if (static_cast<uint32_t>(condition_of(instruction)) >= STRING_CONDITION_COUNT)
                {
                    return _rejected(verifier, rule_t::string_condition, index, at);
                }
                break;
            case format_t::string_call:
            {
                // A built-in of the table, and the bits it reads: `text` a format's index (R27), a search, `find`,
                // `repeat` and `join` their third register, a padding its third and fourth (005-data 10 R5), a parser
                // its `T`, an integer type for `parse_int` and `float32` or `float64` for `parse_float` (10-2), and
                // every other bit zero.
                built_in_t built_in = built_in_of(instruction);
                bool held = static_cast<uint32_t>(built_in) < BUILT_IN_COUNT;
                if (held && built_in == built_in_t::text)
                {
                    held = text_format_of(instruction) < verifier->text_format_count;
                }
                else if (held)
                {
                    held = (instruction.word >> (8 * (1 + built_in_bytes(built_in)))) == 0;
                }
                if (held && (built_in == built_in_t::parse_int || built_in == built_in_t::parse_float))
                {
                    type_t parsed = static_cast<type_t>(built_in_type_of(instruction));
                    held = built_in == built_in_t::parse_int ? is_scalar(parsed) && is_integer(parsed) : parsed == type_t::float32 || parsed == type_t::float64;
                }
                if (!held)
                {
                    return _rejected(verifier, rule_t::built_in, index, at);
                }
                break;
            }
            case format_t::array_call:
            {
                // A method of the table (005/06-2c), `last` naming a record above it, a scalar `remove` a scalar type,
                // and every other bit zero: `c` where the method reads none, the type byte past `remove`'s.
                array_method_t method = array_method_of(instruction);
                bool held = static_cast<uint32_t>(method) < ARRAY_METHOD_COUNT;
                if (held && method == array_method_t::last)
                {
                    held = array_method_record(instruction) < verifier->record_count;
                }
                else if (held)
                {
                    bool third = method == array_method_t::remove || method == array_method_t::remove_record || method == array_method_t::contains || method == array_method_t::index_of || method == array_method_t::swap;
                    held = (instruction.word >> 24) == 0 && (third || array_method_third(instruction) == 0) &&
                           (method == array_method_t::remove ? array_method_type(instruction) < TYPE_COUNT : array_method_type(instruction) == 0);
                }
                if (!held)
                {
                    return _rejected(verifier, rule_t::built_in, index, at);
                }
                break;
            }
            case format_t::whole_method:
                // A collection's record whose elements the row takes, a scalar element's type in the low byte for a sum
                // or a fill of scalars, 0 for the rest (plans/008-speed 06 V7).
                if (!_takes_the_whole(verifier, instruction))
                {
                    return _rejected(verifier, rule_t::record_index, index, at);
                }
                break;
            case format_t::map_at:
            case format_t::map_method:
            {
                // A map's record above the low byte (plans/005-data 07 R1); the low byte `map_key_at`'s or
                // `map_value_at`'s type, its map's key's or value's scalar, a method's `c` where it reads one, and zero
                // where it reads none; an entry's record row's part a record.
                uint32_t named = record_of(instruction);
                if (named >= verifier->record_count || !_is_map(verifier, named))
                {
                    return _rejected(verifier, rule_t::record_index, index, at);
                }
                core::view_t<const uint32_t> parts = _fields_of(verifier, named);
                bool held = true;
                switch (instruction.opcode)
                {
                case opcode_t::map_key_at:
                case opcode_t::map_value_at:
                {
                    uint32_t part = parts.data[instruction.opcode == opcode_t::map_key_at ? 0 : 1];
                    held = part < TYPE_COUNT && map_part_type(instruction) == part;
                    break;
                }
                case opcode_t::map_lookup:
                case opcode_t::map_insert:
                case opcode_t::map_next:
                    held = map_part_type(instruction) == 0;
                    break;
                case opcode_t::map_key_at_record:
                case opcode_t::map_value_at_record:
                    held = parts.data[instruction.opcode == opcode_t::map_key_at_record ? 0 : 1] >= RECORD_BASE;
                    break;
                case opcode_t::map_length:
                case opcode_t::map_clear:
                case opcode_t::map_keys:
                case opcode_t::map_values:
                case opcode_t::map_own:
                    held = instruction.c == 0;
                    break;
                case opcode_t::map_value_store:
                    held = parts.data[1] < TYPE_COUNT; // a scalar value, written back (R7); a record's is bound
                    break;
                default:
                    break;
                }
                if (!held)
                {
                    return _rejected(verifier, rule_t::built_in, index, at);
                }
                break;
            }
            case format_t::array_insert:
            case format_t::array_reserve:
            {
                // The element a scalar row's type or a record row's record (005/06-2c), every other bit zero: a
                // scalar's type one byte, `reserve`'s low byte its flag alone.
                bool scalar = instruction.opcode == opcode_t::array_insert || instruction.opcode == opcode_t::array_reserve;
                uint32_t element = grown_element_of(instruction);
                bool held = scalar ? element < TYPE_COUNT : element < verifier->record_count;
                if (info.format == format_t::array_reserve)
                {
                    held = held && (instruction.word & 0xFF & ~RESERVE_UNSIGNED) == 0;
                }
                if (!held)
                {
                    return _rejected(verifier, rule_t::built_in, index, at);
                }
                break;
            }
            case format_t::ab_immediate:
            {
                if (!takes_immediate(instruction.opcode, instruction.word))
                {
                    return _rejected(verifier, rule_t::immediate, index, at);
                }
                // The row's one concrete type, which extends its immediate.
                PYCO_SCRIPT_ASSERT(info.result >= type_class_t::boolean && info.result <= type_class_t::float64, "an immediate's row has one type");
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
            case format_t::round_registers:
            case format_t::round_short:
            case format_t::round_array:
            case format_t::jump:
            {
                int64_t target = target_of(at, words, instruction.word);
                if (!_is_start(verifier, target, count))
                {
                    return _rejected(verifier, rule_t::target, index, at);
                }
                // A round goes past the `step` it goes back to, having spent it (plans/008-speed 01 L8). Its edge ends
                // at that `step` here, whose state is the next instruction's, so every cycle by it passes one
                // (`_check_counts`).
                bool rounds = _is_round(info.format);
                if (rounds && (verifier->code[record.code_first + static_cast<uint64_t>(target)] & 0xFF) != CODE<opcode_t::step>)
                {
                    return _rejected(verifier, rule_t::round_step, index, at);
                }
                // One over an array does the row after it that takes an element, by that row's own words: of the same
                // array by the same counter, which the round itself has held to the array's length (008/04 E).
                if (info.format == format_t::round_array)
                {
                    const uint64_t takes = record.code_first + static_cast<uint64_t>(target) + 1;
                    if (takes + 1 >= record.code_first + uint64_t{count} || !takes_element(instruction.opcode, verifier->code[takes], verifier->code[takes + 1], instruction.a, instruction.b))
                    {
                        return _rejected(verifier, rule_t::round_loaded, index, at);
                    }
                }
                // One that goes past the `call_inlined` after it too asks no level, so that row is one that every way
                // here has passed (`_check_written`), where it was asked (plans/008-speed 04 U3).
                if (instruction.opcode == opcode_t::round_less_int32_counted)
                {
                    const uint64_t counted = record.code_first + static_cast<uint64_t>(target) + 1;
                    if (counted >= record.code_first + uint64_t{count} || (verifier->code[counted] & 0xFF) != CODE<opcode_t::call_inlined>)
                    {
                        return _rejected(verifier, rule_t::round_counted, index, at);
                    }
                    verifier->rounds_counted = true;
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
                // A table named by a second switch is rejected here, before its entries are listed again, so no pass
                // walks one table twice and the successors stay within the function's tables (AQ14).
                if (verifier->table_named.data[instruction.word] != 0)
                {
                    return _rejected(verifier, rule_t::table_use, index, at);
                }
                verifier->table_named.data[instruction.word] = 1;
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
            case format_t::host_call:
            {
                // A function of the host's the block names, whose signature's counts it passes and takes (007 02 B2).
                if (instruction.word >= verifier->host_function_count)
                {
                    return _rejected(verifier, rule_t::host_callee, index, at);
                }
                const uint32_t *taken = verifier->signatures + _SIGNATURE_WORDS * verifier->host_functions[_HOST_FUNCTION_WORDS * instruction.word + 4];
                if (instruction.b != taken[1] || instruction.c != taken[2])
                {
                    return _rejected(verifier, rule_t::call_counts, index, at);
                }
                break;
            }
            case format_t::call_function:
            {
                // A signature of the block's, whose counts it passes and takes (006/01 R1, R3).
                uint32_t named = signature_of(instruction);
                if (named >= verifier->signature_count || instruction.b != verifier->signatures[_SIGNATURE_WORDS * named + 1] || instruction.c != verifier->signatures[_SIGNATURE_WORDS * named + 2])
                {
                    return _rejected(verifier, rule_t::call_signature, index, at);
                }
                break;
            }
            case format_t::function_make:
            case format_t::function_make_captures:
                if (instruction.word >= verifier->header->function_count)
                {
                    return _rejected(verifier, rule_t::make_function, index, at);
                }
                break;
            case format_t::member_call:
            {
                // A signature of the block's, whose counts it takes, its receiver's register counted among the
                // parameters (006/02 R6); that it is the member's of `d`'s interface the walk checks.
                uint32_t named = member_signature_of(instruction);
                if (named >= verifier->signature_count || instruction.b != verifier->signatures[_SIGNATURE_WORDS * named + 1] + 1u || instruction.c != verifier->signatures[_SIGNATURE_WORDS * named + 2])
                {
                    return _rejected(verifier, rule_t::call_signature, index, at);
                }
                break;
            }
            case format_t::interface_make:
            case format_t::interface_make_scalar:
                if (instruction.word >= verifier->method_table_count)
                {
                    return _rejected(verifier, rule_t::make_table, index, at);
                }
                break;
            case format_t::return_values:
                // A return of none names r0, so it has one form (08-1b's audit); the rows for one and for none say so.
                if (instruction.b != record.result_count || (instruction.b == 0 && instruction.a != 0) || (instruction.opcode == opcode_t::return_value && instruction.b != 1) || (instruction.opcode == opcode_t::return_none && instruction.b != 0))
                {
                    return _rejected(verifier, rule_t::return_count, index, at);
                }
                break;
            case format_t::trap:
            case format_t::trap_message:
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

        // ---- inlined calls (plans/008-speed 03 T3, T19) -------------------------------------------------------------

        // The place of what stands nowhere in the source.
        static bool _is_nowhere(source::range_t range, const debug_position_t &position)
        {
            return range.start._value == 0 && range.end._value == 0 && position.file == 0 && position.line == 0 && position.column == 0 && position.end_line == 0 && position.end_column == 0;
        }

        // Whether the function of a function's inlined call `call`, counted from 1, has no source (006/01 R24).
        static bool _is_sourceless(const _verifier_t *verifier, const _function_record_t &record, uint32_t call)
        {
            return (verifier->records[verifier->inlined[record.inlined_first + call - 1].callee].flags & FUNCTION_NO_SOURCE) != 0;
        }

        // A function's inlined calls (plans/008-speed 03 T3): each of a function of the program's, in an earlier one or
        // in none and one level past it, and placed as a call there is: with debug info, but where the function around
        // it has no source, and else nowhere. A function without a source has none.
        static bool _check_inlined_calls(_verifier_t *verifier, uint32_t index)
        {
            const _function_record_t &record = verifier->records[index];
            const inlined_call_t *calls = verifier->inlined + record.inlined_first;
            for (uint32_t call = 0; call < record.inlined_count; call++)
            {
                const inlined_call_t &row = calls[call];
                bool held = row.callee < verifier->header->function_count && row.around <= call && row.level == (row.around == 0 ? 1 : calls[row.around - 1].level + 1) && (record.flags & FUNCTION_NO_SOURCE) == 0;
                rule_t broken = rule_t::inlined_call;
                const bool placed = held && verifier->debug && (row.around == 0 || !_is_sourceless(verifier, record, row.around));
                held = held && (placed ? _placed(verifier, row.position, &broken) && row.range.start._value <= row.range.end._value : _is_nowhere(row.range, row.position));
                if (!held)
                {
                    return _rejected(verifier, rule_t::inlined_call, index, NO_OFFSET);
                }
            }
            return true;
        }

        // Whether the `call_inlined` at `at` counts one call or more, the next of the function's after `*counted`, each
        // of which names this row, and says the deepest one's level (T19).
        static bool _counts_inlined(_verifier_t *verifier, uint32_t index, uint32_t at, const instruction_t &instruction, uint32_t *counted)
        {
            const _function_record_t &record = verifier->records[index];
            const inlined_call_t *calls = verifier->inlined + record.inlined_first;
            bool held = instruction.a > 0 && instruction.word == *counted && instruction.a <= record.inlined_count - *counted;
            uint32_t deepest = 0;
            for (uint32_t call = 0; call < instruction.a && held; call++)
            {
                const inlined_call_t &row = calls[*counted + call];
                held = row.offset == at;
                deepest = row.level > deepest ? row.level : deepest;
            }
            *counted += instruction.a;
            return (held && deepest == instruction.b) || _rejected(verifier, rule_t::inlined_count, index, at);
        }

        // The runs of a function's rows (T3): each from an instruction's first word on, past the one before it, and of
        // another inlined call than that one, or of the function's own rows after one.
        static bool _check_inlined_runs(_verifier_t *verifier, uint32_t index)
        {
            const _function_record_t &record = verifier->records[index];
            const inlined_run_t *runs = verifier->inlined_runs + record.runs_first;
            for (uint32_t run = 0; run < record.runs_count; run++)
            {
                const uint32_t before = run == 0 ? 0 : runs[run - 1].call;
                if (runs[run].call > record.inlined_count || runs[run].call == before || (run > 0 && runs[run].offset <= runs[run - 1].offset) || !_is_start(verifier, runs[run].offset, record.code_count))
                {
                    return _rejected(verifier, rule_t::inlined_run, index, runs[run].offset);
                }
            }
            return true;
        }

        // ---- a function's instructions ------------------------------------------------------------------------------

        static bool _check_code(_verifier_t *verifier, uint32_t index)
        {
            verifier->rounds_counted = false;
            const _function_record_t &record = verifier->records[index];
            uint32_t count = record.code_count;
            if (!_resized(verifier, count))
            {
                return false;
            }
            // Decoding: each instruction's first word, from the function's first, marked with what the later passes
            // read of it, and the successors counted: at most a fall-through and a target an instruction, and each of
            // the function's tables' entries and default once, since table_use lets no switch name a table again.
            instruction_t instruction = {};
            uint32_t words = 0;
            uint32_t last = 0;
            uint64_t successors = 0;
            verifier->instruction_count = 0;
            uint32_t counted = 0; // the function's inlined calls that a row so far counts
            for (uint32_t at = 0; at < count; at += words)
            {
                if (!_decoded(verifier, index, at, &instruction, &words))
                {
                    return _rejected(verifier, rule_t::decode, index, at);
                }
                const opcode_info_t &info = opcode_info(instruction.opcode);
                if (info.format == format_t::inlined && !_counts_inlined(verifier, index, at, instruction, &counted))
                {
                    return false;
                }
                bool uncounted = info.format == format_t::step || info.format == format_t::inlined || info.format == format_t::call || info.format == format_t::call_function || info.format == format_t::member_call;
                verifier->marks.data[at] = static_cast<uint8_t>(_START | (uncounted ? _UNCOUNTED : 0) | (info.traps != 0 || verifier->every_row ? _TRAPS : 0));
                verifier->instruction_count++;
                successors += (_ends(info.format) ? 0 : 1) + (_targets(info.format) ? 1 : 0);
                last = at;
            }
            if (counted != verifier->records[index].inlined_count)
            {
                return _rejected(verifier, rule_t::inlined_count, index, NO_OFFSET);
            }
            PYCO_SCRIPT_UNUSED(_decoded(verifier, index, last, &instruction, &words));
            if (!_ends(opcode_info(instruction.opcode).format))
            {
                return _rejected(verifier, rule_t::falls_off, index, last);
            }
            for (uint32_t table = 0; table < record.tables_count; table++)
            {
                successors += static_cast<uint64_t>(verifier->tables[verifier->directory[record.tables_first + table] + 2]) + 1;
            }
            if (!_zeroed(verifier, &verifier->table_named, record.tables_count) || successors > core::CONTAINER_MAXIMUM_COUNT || !core::reserve(&verifier->successors, static_cast<uint32_t>(successors)))
            {
                verifier->refused = true;
                return false;
            }
            // The operands, and each instruction's successors.
            uint32_t needed = record.parameter_count > record.result_count ? record.parameter_count : record.result_count;
            for (uint32_t at = 0; at < count; at += words)
            {
                PYCO_SCRIPT_UNUSED(_decoded(verifier, index, at, &instruction, &words));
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
            // Every table named by a switch, so none is a second form's (AQ14).
            for (uint32_t table = 0; table < record.tables_count; table++)
            {
                if (verifier->table_named.data[table] == 0)
                {
                    return _rejected(verifier, rule_t::table_use, index, NO_OFFSET);
                }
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

        // ---- types as canonical sets (R2, R17, R25) -----------------------------------------------------------------
        //
        // The lattice. A register's state is what the verifier knows of its bits: not reached yet; one of the nine
        // sets of bits (type_set_t), which hold one another as their values do,
        //
        //     boolean < uint8 < uint16 < natural < uint32 < all        boolean < int8 < int16 < int32 < all
        //     uint8 < int16                                            natural < int32
        //
        // `natural` being no type's own but every value that an int32 and a uint32 have alike, 0 to 2^31 - 1, so a
        // register in it is read as either (plans/008-speed 04 U13),
        // float32's set being uint32's and `all` every 64 bits; or unset, some path to it having written none, which is
        // above every set. The join of two states is the least that holds both: not reached is none, unset absorbs, and
        // two sets join in the least set holding both, int8 and uint8 in int16. So a state only rises, at most
        // seven times (from not reached by bool, uint8, uint16, natural, int32 and all to unset), the height h the
        // dataflow's bound has. M4's strings, arrays, maps, handles, function references and optionals' tags will enter
        // as states of their own, not sets, whose join with anything else is unusable: _ABOVE takes them as more bits.
        //
        // A register can be read as a type when its set is within the type's (set_within): the very relation that makes
        // 07's free conversions free, so a conversion needs no instruction. A row of one result type writes that type's
        // set; a load the set of the type its `b` names; a call its callee's results' sets, every register past them
        // unset; and a class row, whose operation the table keeps closed on canonical bits of each type of its class,
        // the greatest lower bound of the sets of its class's types that hold its operands' join (_lift): the least of
        // them for a chain such as the signed types, so `bit_not_signed` on a uint8 writes int16, and the join itself
        // for `integer` and `scalar`, bool's included. A larger set has fewer members holding it, so the lift only
        // rises with its operands, as a dataflow needs.

        // Each set's up-set: bit s of _ABOVE[t] when set s holds set t.
        static const uint16_t _ABOVE[] = {
            0x1FF, // boolean: every set
            0x1FA, // uint8: uint8, uint16, int16, natural, uint32, int32 and all
            0x194, // int8: int8, int16, int32 and all
            0x1E8, // uint16: uint16, natural, uint32, int32 and all
            0x190, // int16: int16, int32 and all
            0x1E0, // natural: natural, uint32, int32 and all
            0x140, // uint32: uint32 and all
            0x180, // int32: int32 and all
            0x100, // all
        };
        static_assert(PYCO_SCRIPT_COUNT_OF(_ABOVE) == TYPE_SET_COUNT, "an up-set for each type set (AQ470's class)");

        // Each type's set, in type_t's order, and each set's one type whose canonical bits it is, or whose non-negative
        // values they are.
        static const type_set_t _TYPE_SETS[] = {type_set_t::boolean, type_set_t::int8, type_set_t::int16, type_set_t::int32, type_set_t::all, type_set_t::uint8, type_set_t::uint16, type_set_t::uint32, type_set_t::all, type_set_t::uint32, type_set_t::all};
        static_assert(PYCO_SCRIPT_COUNT_OF(_TYPE_SETS) == TYPE_COUNT, "a set for each type (AQ470's class)");
        static const type_t _SET_TYPES[] = {type_t::boolean, type_t::uint8, type_t::int8, type_t::uint16, type_t::int16, type_t::int32, type_t::uint32, type_t::int32, type_t::int64};
        static_assert(PYCO_SCRIPT_COUNT_OF(_SET_TYPES) == TYPE_SET_COUNT, "a type for each type set (AQ470's class)");

        static uint32_t _bit(type_set_t set)
        {
            return 1u << static_cast<uint32_t>(set);
        }

        type_set_t type_set(type_t type)
        {
            return _TYPE_SETS[static_cast<uint32_t>(type)];
        }

        bool set_within(type_set_t set, type_t type)
        {
            return (_ABOVE[static_cast<uint32_t>(set)] & _bit(type_set(type))) != 0;
        }

        // The sets of the class's types, as bits.
        static uint32_t _members(type_class_t type_class)
        {
            uint32_t members = 0;
            for (uint32_t type = 0; type < TYPE_COUNT; type++)
            {
                members |= in_class(type_class, static_cast<type_t>(type)) ? _bit(_TYPE_SETS[type]) : 0;
            }
            return members;
        }

        bool set_in_class(type_class_t type_class, type_set_t set)
        {
            return (_members(type_class) & _ABOVE[static_cast<uint32_t>(set)]) != 0;
        }

        type_set_t join_sets(type_set_t first, type_set_t second)
        {
            uint32_t both = _ABOVE[static_cast<uint32_t>(first)] & _ABOVE[static_cast<uint32_t>(second)];
            for (uint32_t set = 0; set < TYPE_SET_COUNT; set++)
            {
                if (_ABOVE[set] == both)
                {
                    return static_cast<type_set_t>(set);
                }
            }
            PYCO_SCRIPT_ASSERT(false, "two sets join in a set: the sets are a lattice");
            return type_set_t::all;
        }

        bool in_set(type_set_t set, uint64_t bits)
        {
            return is_canonical(_SET_TYPES[static_cast<uint32_t>(set)], bits) && (set != type_set_t::natural || bits <= INT32_MAX);
        }

        // The greatest set that holds none outside `candidates` but is held by them all, where `candidates` is a set's
        // members of a class, nonempty: their greatest lower bound. Bool is below every set, and every lower bound
        // below the greatest, so a walk that climbs to each lower bound above where it stands ends there.
        static type_set_t _greatest_below(uint32_t candidates)
        {
            type_set_t greatest = type_set_t::boolean;
            for (uint32_t set = 0; set < TYPE_SET_COUNT; set++)
            {
                bool below = (_ABOVE[set] & candidates) == candidates;
                if (below && (_ABOVE[static_cast<uint32_t>(greatest)] & (1u << set)) != 0)
                {
                    greatest = static_cast<type_set_t>(set);
                }
            }
            return greatest;
        }

        // A class row's result set: the greatest lower bound of its class's sets that hold `set`; false when none does.
        static bool _lift(type_class_t type_class, type_set_t set, type_set_t *lifted)
        {
            uint32_t candidates = _members(type_class) & _ABOVE[static_cast<uint32_t>(set)];
            if (candidates == 0)
            {
                return false;
            }
            *lifted = _greatest_below(candidates);
            return true;
        }

        // Whether a row writes one value: a value row's result, or a load's, or a built-in call's search, or the
        // counter of a loop's round, the one row that writes a value and ends its block (008/01 C1).
        static bool _writes_value(format_t format);

        static bool _writes_value(const instruction_t &instruction)
        {
            format_t format = opcode_info(instruction.opcode).format;
            if (format == format_t::array_call)
            {
                // A scalar `remove`'s element and `contains`' bool (005/06-2c).
                return array_method_of(instruction) == array_method_t::remove || array_method_of(instruction) == array_method_t::contains;
            }
            if (format == format_t::fixed_method)
            {
                return instruction.opcode == opcode_t::fixed_contains;
            }
            if (format == format_t::whole_method)
            {
                return instruction.opcode == opcode_t::whole_sum; // a number's; every other writes through `a`
            }
            if (format == format_t::vector)
            {
                // `vector_equal`'s bool, `vector_dot`'s, `vector_length`'s, `vector_distance`'s and
                // `matrix_determinant`'s float32; every other writes through `a` (005/08, 09 R6, 09-4).
                return vector_writes_a(instruction.opcode);
            }
            if (format == format_t::map_at || format == format_t::map_method)
            {
                // A position, a length, `contains`' bool, `map_find`'s position (R20), a scalar key or value (005/07).
                opcode_t opcode = instruction.opcode;
                return opcode == opcode_t::map_next || opcode == opcode_t::map_length || opcode == opcode_t::map_contains || opcode == opcode_t::map_find || opcode == opcode_t::map_key_at ||
                       opcode == opcode_t::map_value_at;
            }
            return format == format_t::string_call ? built_in_writes(built_in_of(instruction)) : _writes_value(format);
        }

        static bool _writes_value(format_t format)
        {
            switch (format)
            {
            case format_t::abc:
            case format_t::abc_count:
            case format_t::abcd:
            case format_t::ab:
            case format_t::ab_immediate:
            case format_t::a_type_immediate:
            case format_t::a_type_constant:
            case format_t::frame_load:
            case format_t::through_load:
            case format_t::address_of:
            case format_t::constant_address:
            case format_t::element_at:
            case format_t::optional_at:
            case format_t::case_load:
            case format_t::case_at:
            case format_t::memory_compare:
            case format_t::memory_field:
            case format_t::string_compare:
            case format_t::string_measure:
            case format_t::string_at:
            case format_t::array_measure:
            case format_t::array_at:
            case format_t::array_pop:
            case format_t::fixed_at:
            case format_t::math_call:
            case format_t::integer_division:
            case format_t::narrow_abc:
            case format_t::narrow_abc_count:
            case format_t::narrow_ab:
            case format_t::narrow_ab_immediate:
            case format_t::round_registers:
            case format_t::round_short:
            case format_t::round_array:
                return true;
            case format_t::branch_registers:
            case format_t::branch_registers_unless:
            case format_t::branch_short:
            case format_t::branch_bool:
            case format_t::branch_bool_unless:
            case format_t::jump:
            case format_t::switch_table:
            case format_t::call:
            case format_t::call_function:
            case format_t::host_call:
            case format_t::function_make:
            case format_t::function_make_captures:
            case format_t::member_call:
            case format_t::interface_make:
            case format_t::interface_make_scalar:
            case format_t::return_values:
            case format_t::step:
            case format_t::inlined:
            case format_t::trap:
            case format_t::extended:
            case format_t::frame_store:
            case format_t::through_store:
            case format_t::frame_release:
            case format_t::memory_copy:
            case format_t::memory_constant:
            case format_t::memory_zero:
            case format_t::memory_case:
            case format_t::case_make:
            case format_t::string_pair:
            case format_t::string_join:
            case format_t::string_slice:
            case format_t::string_call:
            case format_t::trap_message:
            case format_t::array_put:
            case format_t::array_push:
            case format_t::array_slice:
            case format_t::array_record_at:
            case format_t::array_record_put:
            case format_t::array_record_push:
            case format_t::array_record_pop:
            case format_t::array_split:
            case format_t::fixed_put:
            case format_t::fixed_record_at:
            case format_t::fixed_record_put:
            case format_t::fixed_fill:
            case format_t::fixed_record_fill:
            case format_t::array_call:
            case format_t::array_insert:
            case format_t::array_reserve:
            case format_t::fixed_method:
            case format_t::whole_method:
            case format_t::fixed_slice:
            case format_t::map_at:
            case format_t::map_method:
            case format_t::vector:
                return false;
            }
            return false;
        }

        // The type of a class of one type, which a row of one result type writes.
        static bool _one_type(type_class_t type_class, type_t *type)
        {
            if (type_class < type_class_t::boolean || type_class > type_class_t::float64)
            {
                return false;
            }
            *type = static_cast<type_t>(static_cast<uint32_t>(type_class) - static_cast<uint32_t>(type_class_t::boolean));
            return true;
        }

        // What a row of one type needs to give a value of `natural` (plans/008-speed 04 U13): nothing; its first
        // operand in it, or both, or either; or its first an int32's, of which a conversion lets no value below 0 by.
        enum class _natural_when_t : uint8_t
        {
            never = 0,
            always,
            first,
            both,
            either,
            first_an_int,
        };

        // Each is a rule of its own, of the values: a sum and a product of two in it, and a quotient, is under neither
        // and traps past the largest int; a remainder has its dividend's sign, and one of a uint32 is no more than
        // either operand; a uint32 shifted right loses its highest bit; a round's counter goes back one more, less than
        // an int.
        static _natural_when_t _natural_when(const instruction_t &instruction)
        {
            switch (instruction.opcode)
            {
            case opcode_t::array_length:
            case opcode_t::string_length:
            case opcode_t::span_length:
            case opcode_t::map_length:
            case opcode_t::convert_checked_unsigned_to_int32:
            case opcode_t::bit_and_immediate:
                return _natural_when_t::always;
            case opcode_t::convert_checked_signed_to_uint32:
                return _natural_when_t::first_an_int;
            case opcode_t::add_int32:
            case opcode_t::multiply_int32:
            case opcode_t::divide_int32:
                return _natural_when_t::both;
            case opcode_t::add_immediate_int32:
                return instruction.word <= INT32_MAX ? _natural_when_t::first : _natural_when_t::never;
            case opcode_t::remainder_int32:
            case opcode_t::remainder_immediate_int32:
            case opcode_t::round_less_int32:
            case opcode_t::round_less_int32_short:
            case opcode_t::round_less_int32_counted:
            case opcode_t::round_array_load:
            case opcode_t::round_array_element:
            case opcode_t::round_array_element_mutable:
                return _natural_when_t::first;
            case opcode_t::remainder_uint32:
                return _natural_when_t::either;
            case opcode_t::shift_right_immediate_uint32:
                return instruction.word != 0 ? _natural_when_t::always : _natural_when_t::first;
            default:
                return _natural_when_t::never;
            }
        }

        static bool _is_natural(type_set_t set)
        {
            return (_ABOVE[static_cast<uint32_t>(set)] & _bit(type_set_t::natural)) != 0;
        }

        static bool _gives_natural(const instruction_t &instruction, const type_set_t *operands)
        {
            switch (_natural_when(instruction))
            {
            case _natural_when_t::never:
                return false;
            case _natural_when_t::always:
                return true;
            case _natural_when_t::first:
                return _is_natural(operands[0]);
            case _natural_when_t::both:
                return _is_natural(operands[0]) && _is_natural(operands[1]);
            case _natural_when_t::either:
                return _is_natural(operands[0]) || _is_natural(operands[1]);
            case _natural_when_t::first_an_int:
                return set_within(operands[0], type_t::int32);
            }
            return false;
        }

        uint32_t joined_reads(const instruction_t &instruction)
        {
            const _natural_when_t natural = _natural_when(instruction);
            if (natural != _natural_when_t::never)
            {
                return natural == _natural_when_t::always ? 0 : natural == _natural_when_t::both || natural == _natural_when_t::either ? 2 : 1;
            }
            const opcode_info_t &info = opcode_info(instruction.opcode);
            type_t type = type_t::boolean;
            // A load's type is its own, and an address its slot's (plans/005-data 01 R17): none joins its reads.
            if (info.format == format_t::memory_field || info.format == format_t::element_at || info.format == format_t::optional_at || info.format == format_t::case_at)
            {
                return 1; // its reference's, whose target it reaches (R22a), or whose element or value it names (06 R4)
            }
            if (!_writes_value(instruction) || info.format == format_t::string_call || info.format == format_t::a_type_immediate || info.format == format_t::a_type_constant || info.format == format_t::frame_load || info.format == format_t::through_load || info.format == format_t::case_load ||
                info.format == format_t::address_of || info.format == format_t::constant_address || info.format == format_t::array_at || info.format == format_t::array_pop || info.format == format_t::fixed_at ||
                info.format == format_t::array_call || info.format == format_t::fixed_method || info.format == format_t::whole_method || info.format == format_t::map_at || info.format == format_t::map_method ||
                info.format == format_t::integer_division || is_narrow(info.format) || _one_type(info.result, &type))
            {
                return 0;
            }
            switch (info.format)
            {
            case format_t::abc:
                return 2;
            case format_t::abcd:
                return 3;
            default:
                return 1; // ab and ab_immediate's operand, and abc_count's value, not its count
            }
        }

        // The one transfer of an instruction writing one value (R18, R25).
        bool result_set(const instruction_t &instruction, const type_set_t *operands, uint32_t count, type_set_t *result)
        {
            const opcode_info_t &info = opcode_info(instruction.opcode);
            type_t type = type_t::boolean;
            if (info.format == format_t::a_type_immediate || info.format == format_t::a_type_constant || info.format == format_t::frame_load || info.format == format_t::through_load || info.format == format_t::case_load)
            {
                // The type a load names: `b`, or a load through a reference's `c` (plans/005-data 01 R17).
                uint8_t named = info.format == format_t::through_load || info.format == format_t::case_load ? instruction.c : instruction.b;
                if (named >= TYPE_COUNT)
                {
                    return false;
                }
                *result = type_set(static_cast<type_t>(named));
                // An immediate is known whole: an int32's or a uint32's from 0 to the largest int is the other's too.
                const bool whole = named == static_cast<uint8_t>(type_t::int32) || named == static_cast<uint8_t>(type_t::uint32);
                *result = info.format == format_t::a_type_immediate && whole && instruction.word <= INT32_MAX ? type_set_t::natural : *result;
                return true;
            }
            if (info.format == format_t::address_of || info.format == format_t::constant_address || info.format == format_t::element_at || info.format == format_t::optional_at || info.format == format_t::case_at)
            {
                return false; // a reference, which is no set: the dataflow gives its state
            }
            if (info.format == format_t::array_at || info.format == format_t::array_pop || info.format == format_t::fixed_at)
            {
                // An element's type, which the row names and the memory rules hold to its array's (plans/005-data 06).
                uint8_t named = element_type_of(instruction);
                if (named >= TYPE_COUNT)
                {
                    return false;
                }
                *result = type_set(static_cast<type_t>(named));
                return true;
            }
            if (info.format == format_t::string_call)
            {
                // A search's bool (R6); no other built-in writes a register.
                *result = type_set(type_t::boolean);
                return built_in_writes(built_in_of(instruction));
            }
            if (info.format == format_t::array_call || info.format == format_t::fixed_method)
            {
                // `contains`' bool, and a scalar `remove`'s element, the type it names, which the memory rules hold to
                // its array's (005/06-2c).
                bool removes = info.format == format_t::array_call && array_method_of(instruction) == array_method_t::remove;
                if (removes && array_method_type(instruction) >= TYPE_COUNT)
                {
                    return false;
                }
                *result = type_set(removes ? static_cast<type_t>(array_method_type(instruction)) : type_t::boolean);
                return _writes_value(instruction);
            }
            if (info.format == format_t::whole_method)
            {
                // `whole_sum`'s, its element's, which the row names (plans/008-speed 06 V7).
                const uint8_t named = element_type_of(instruction);
                if (named >= TYPE_COUNT)
                {
                    return false;
                }
                *result = type_set(static_cast<type_t>(named));
                return _writes_value(instruction);
            }
            if (info.format == format_t::integer_division)
            {
                // Its kind's, which its reads are held to (09 R17).
                uint32_t kind = division_kind_of(instruction);
                if (kind < static_cast<uint32_t>(type_t::int8) || kind > static_cast<uint32_t>(type_t::uint64))
                {
                    return false;
                }
                *result = type_set(static_cast<type_t>(kind));
                return true;
            }
            if (is_narrow(info.format))
            {
                // The type it names, which its reads are held to (008/01 L1).
                uint8_t named = narrow_type_of(instruction);
                if (named >= TYPE_COUNT)
                {
                    return false;
                }
                *result = type_set(static_cast<type_t>(named));
                return true;
            }
            if (instruction.opcode == opcode_t::map_key_at || instruction.opcode == opcode_t::map_value_at)
            {
                // A scalar key's or value's type, which the row names and its own check holds to its map's (005/07).
                uint8_t named = map_part_type(instruction);
                if (named >= TYPE_COUNT)
                {
                    return false;
                }
                *result = type_set(static_cast<type_t>(named));
                return true;
            }
            if (_one_type(info.result, &type))
            {
                *result = _gives_natural(instruction, operands) ? type_set_t::natural : type_set(type);
                return true;
            }
            // Of two integers' bits both set none is above either's, so a mask's are the values under it.
            if (instruction.opcode == opcode_t::bit_and && count == 2 && (_is_natural(operands[0]) || _is_natural(operands[1])))
            {
                const uint32_t first = _is_natural(operands[0]) ? static_cast<uint32_t>(operands[0]) : TYPE_SET_COUNT;
                const uint32_t second = _is_natural(operands[1]) ? static_cast<uint32_t>(operands[1]) : TYPE_SET_COUNT;
                *result = static_cast<type_set_t>(first < second ? first : second); // each of these sets holds those before it
                return true;
            }
            if (count == 0)
            {
                return false;
            }
            type_set_t joined = operands[0];
            for (uint32_t operand = 1; operand < count; operand++)
            {
                joined = join_sets(joined, operands[operand]);
            }
            return _lift(info.result, joined, result);
        }

        // A state: not reached, a set (its type_set_t + 1), unset, or a reference to the function's target `t`,
        // _REFERENCE_BASE + 2t, + 1 when it is mutable (plans/005-data 01 R17, R22a). A target below the function's
        // slots' count is that slot, whole; past it, a field target: a slot and the record of a field in it.
        constexpr _state_t _NOT_REACHED = 0;
        constexpr _state_t _UNSET = TYPE_SET_COUNT + 1;
        constexpr _state_t _REFERENCE_BASE = _UNSET + 1;
        static_assert(_REFERENCE_BASE == TYPE_SET_COUNT + 2, "the references' states past unset");
        static_assert(_REFERENCE_BASE + 2 * (SLOTS_MAXIMUM - 1) + 1 <= UINT16_MAX && _REFERENCE_BASE + 2 * SLOTS_MAXIMUM + 1 > UINT16_MAX, "the last slot's mutable reference a state, and no other's after it");

        static _state_t _reference(uint32_t slot, bool writable)
        {
            PYCO_SCRIPT_ASSERT(slot < SLOTS_MAXIMUM, "a slot a reference can name");
            return static_cast<_state_t>(_REFERENCE_BASE + 2 * slot + (writable ? 1 : 0));
        }

        static bool _is_reference(_state_t state)
        {
            return state >= _REFERENCE_BASE;
        }

        static uint32_t _target_of(_state_t state)
        {
            return (static_cast<uint32_t>(state) - _REFERENCE_BASE) / 2;
        }

        static bool _is_field_target(const _function_record_t &record, _state_t state)
        {
            return _target_of(state) >= record.slots_count;
        }

        // A field target's five words (R43, AQ623): its root, its record, its offset in the root, its base and its
        // place's node. The record's word is marked within an optional reached from a mutable reference: a reference
        // there is read-only, as every one into an optional by an offset is, but every array on its way was bound for
        // writing, which its pins keep (AQ629).
        constexpr uint32_t _FIELD_WORDS = 5;
        constexpr uint32_t _REACHED_WRITABLE = 1u << 31;
        static_assert(RECORDS_MAXIMUM <= _REACHED_WRITABLE, "a record's index leaves the mark's bit");

        static uint32_t _field_target_record(const _verifier_t *verifier, uint32_t at)
        {
            return verifier->field_targets.data[_FIELD_WORDS * at + 1] & ~_REACHED_WRITABLE;
        }

                // A reference's slot, whole or the one its field is in, and the record it refers to (R22a).
        static uint32_t _target_slot(const _verifier_t *verifier, const _function_record_t &record, _state_t state)
        {
            uint32_t target = _target_of(state);
            return target < record.slots_count ? target : verifier->field_targets.data[_FIELD_WORDS * (target - record.slots_count)];
        }

        static uint32_t _target_record(const _verifier_t *verifier, const _function_record_t &record, _state_t state)
        {
            uint32_t target = _target_of(state);
            return target < record.slots_count ? verifier->slots[record.slots_first + target].record : _field_target_record(verifier, target - record.slots_count);
        }

        static bool _is_mutable(_state_t state)
        {
            return ((static_cast<uint32_t>(state) - _REFERENCE_BASE) & 1) != 0;
        }

        static _state_t _state_of(type_set_t set)
        {
            return static_cast<_state_t>(static_cast<uint32_t>(set) + 1);
        }

        static type_set_t _set_of(_state_t state)
        {
            return static_cast<type_set_t>(state - 1);
        }

        static _state_t _join(_state_t first, _state_t second)
        {
            if (first == _NOT_REACHED || first == second)
            {
                return second;
            }
            if (second == _NOT_REACHED)
            {
                return first;
            }
            // Two references that are not one, or a reference and a set, are no one thing a read can rely on.
            if (first == _UNSET || second == _UNSET || _is_reference(first) || _is_reference(second))
            {
                return _UNSET;
            }
            return _state_of(join_sets(_set_of(first), _set_of(second)));
        }

        // The record of the shallowest field of `record` that begins at `offset` and is a record itself, by the search
        // of _field_at at each level, or UINT32_MAX for none: an offset inside a field, or at a scalar's (R22a). The
        // descent stops where a level's field begins at the offset, so a deeper record beginning there takes another
        // address_field at offset 0, and at an enum, within which nothing is addressed (plans/005-data 03 R9). It goes
        // on into an optional's value, `*within` then true, since a reference into one is read-only (plans/005-data 04
        // R5).
        static uint32_t _field_record(const _verifier_t *verifier, uint32_t record, uint64_t offset, bool *within)
        {
            *within = false;
            for (uint32_t level = 0; level <= RECORD_DEPTH_MAXIMUM; level++)
            {
                // No field reference into an enum, nor into an array, a map or a span, whose word is no struct's
                // (plans/005-data 06 R4, AQ262), nor into a function value's or an interface value's pair (AQ437).
                if (_is_enumeration(verifier, record) || !_holds_fields(verifier, record))
                {
                    return UINT32_MAX;
                }
                *within = *within || _is_optional(verifier, record);
                if (_is_fixed(verifier, record))
                {
                    // An element of a fixed array, which lies in its holder's place as a field does (06 R2), by a
                    // division: a constant index's element.
                    uint32_t element = _fields_of(verifier, record).data[0];
                    uint64_t size = _type_size(verifier, element);
                    if (element < TYPE_COUNT || offset >= size * _fixed_length(verifier, record))
                    {
                        return UINT32_MAX;
                    }
                    if (offset % size == 0)
                    {
                        return element - RECORD_BASE;
                    }
                    record = element - RECORD_BASE;
                    offset %= size;
                    continue;
                }
                core::view_t<const uint32_t> fields = _fields_of(verifier, record);
                uint32_t low = 0;
                uint32_t high = fields.count;
                while (low < high)
                {
                    uint32_t middle = low + (high - low) / 2;
                    if (_offset_of(verifier, record, middle) <= offset)
                    {
                        low = middle + 1;
                    }
                    else
                    {
                        high = middle;
                    }
                }
                if (low == 0 || fields.data[low - 1] < TYPE_COUNT)
                {
                    return UINT32_MAX;
                }
                uint64_t at = _offset_of(verifier, record, low - 1);
                uint32_t inner = fields.data[low - 1] - RECORD_BASE;
                if (offset >= at + verifier->layouts.data[inner].size)
                {
                    return UINT32_MAX;
                }
                if (at == offset)
                {
                    return inner;
                }
                record = inner;
                offset -= at;
            }
            return UINT32_MAX;
        }

        // The node of the place (root, offset, record), found, or made when `make`; UINT32_MAX when there is none, or
        // when making it was refused (`refused`).
        static uint32_t _place_node(_verifier_t *verifier, uint32_t root, uint64_t offset, uint32_t holder, bool make)
        {
            uint64_t key = static_cast<uint64_t>(root) << 32 | offset;
            const uint32_t *found = core::find(&verifier->place_index, key);
            uint32_t last = UINT32_MAX;
            for (uint32_t at = found != nullptr ? *found : UINT32_MAX; at != UINT32_MAX; at = verifier->place_nodes.data[at].next)
            {
                if (verifier->place_nodes.data[at].record == holder)
                {
                    return at;
                }
                last = at;
            }
            if (!make)
            {
                return UINT32_MAX;
            }
            uint32_t made = verifier->place_nodes.count;
            if (!core::push(&verifier->place_nodes, _place_node_t{.record = holder, .next = UINT32_MAX, .self_read = 0, .self_writable = 0, .below_read = 0, .below_writable = 0}) ||
                (last == UINT32_MAX && !core::insert(&verifier->place_index, key, made)))
            {
                verifier->place_nodes.count = made;
                verifier->refused = true;
                return UINT32_MAX;
            }
            if (last != UINT32_MAX)
            {
                verifier->place_nodes.data[last].next = made;
            }
            return made;
        }

        // The field target of `inner` at `offset` in the root `root`, reached by `base`, interned once (R22a, R43).
        // UINT32_MAX when the slots and the field targets would pass SLOTS_MAXIMUM (`*full`), or when interning was
        // refused (`refused`).
        static uint32_t _intern_target(_verifier_t *verifier, uint32_t index, uint32_t root, uint32_t base, uint32_t inner, uint32_t offset, bool *full)
        {
            const _function_record_t &record = verifier->records[index];
            uint64_t key = static_cast<uint64_t>(base) << 32 | offset;
            const uint32_t *found = core::find(&verifier->field_target_index, key);
            uint32_t last = UINT32_MAX;
            for (uint32_t at = found != nullptr ? *found : UINT32_MAX; at != UINT32_MAX; at = verifier->field_target_next.data[at])
            {
                if (verifier->field_targets.data[_FIELD_WORDS * at + 1] == inner)
                {
                    return record.slots_count + at;
                }
                last = at;
            }
            uint32_t made = verifier->field_targets.count / _FIELD_WORDS;
            if (record.slots_count + made >= SLOTS_MAXIMUM)
            {
                *full = true;
                return UINT32_MAX;
            }
            uint32_t node = _place_node(verifier, root, offset, inner & ~_REACHED_WRITABLE, true);
            if (node == UINT32_MAX)
            {
                return UINT32_MAX;
            }
            const uint32_t words[_FIELD_WORDS] = {root, inner, offset, base, node};
            bool kept = true;
            for (uint32_t word = 0; word < _FIELD_WORDS && kept; word++)
            {
                kept = core::push(&verifier->field_targets, words[word]);
            }
            if (!kept || !core::push(&verifier->field_target_next, UINT32_MAX) || (last == UINT32_MAX && !core::insert(&verifier->field_target_index, key, made)))
            {
                // The tables left as they were, so a later look-up still finds them in step.
                verifier->field_targets.count = _FIELD_WORDS * made;
                verifier->field_target_next.count = made;
                verifier->refused = true;
                return UINT32_MAX;
            }
            if (last != UINT32_MAX)
            {
                verifier->field_target_next.data[last] = made; // another record at this offset, chained at the end
            }
            return record.slots_count + made;
        }

        // A reference's place's offset in its root: 0 for a whole slot (R43).
        static uint32_t _target_offset(const _verifier_t *verifier, const _function_record_t &record, _state_t state)
        {
            uint32_t target = _target_of(state);
            return target < record.slots_count ? 0 : verifier->field_targets.data[_FIELD_WORDS * (target - record.slots_count) + 2];
        }

        // Whether a reference's target is marked: within an optional reached from a mutable reference (AQ629).
        static bool _is_marked(const _verifier_t *verifier, const _function_record_t &record, _state_t state)
        {
            uint32_t target = _target_of(state);
            return target >= record.slots_count && (verifier->field_targets.data[_FIELD_WORDS * (target - record.slots_count) + 1] & _REACHED_WRITABLE) != 0;
        }

        // Whether a reference was reached for writing: a mutable one, or a read-only one within an optional a mutable
        // one reached. Every array of its chain was then bound for writing, so what its pins refuse, and the pins of
        // what is bound through it, ask this and never whether the reference itself is mutable (AQ629): a call that
        // reads `xs[0].o?.at(1)` beside `&mutable xs[0].n` binds `xs` for writing twice (AQ623).
        static bool _is_reached_writable(const _verifier_t *verifier, const _function_record_t &record, _state_t state)
        {
            return _is_mutable(state) || _is_marked(verifier, record, state);
        }

        // A target's base word (AQ623): what its root is reached by, its root itself but for an element's.
        static uint32_t _target_base(const _verifier_t *verifier, const _function_record_t &record, uint32_t target)
        {
            return target < record.slots_count ? target : verifier->field_targets.data[_FIELD_WORDS * (target - record.slots_count) + 3];
        }

        // The target an address_field reaches from the reference `from` (R22a): its slot and the field's record,
        // interned once per pair. UINT32_MAX for an offset that begins no record field (`*full` false), or when the
        // slots and the field targets would pass SLOTS_MAXIMUM (`*full` true). Interning a new pair needs room, which
        // a refusal leaves `refused`.
        static uint32_t _field_target(_verifier_t *verifier, uint32_t index, _state_t from, uint32_t offset, bool *full, bool *within)
        {
            const _function_record_t &record = verifier->records[index];
            *full = false;
            uint32_t inner = _field_record(verifier, _target_record(verifier, record, from), offset, within);
            if (inner == UINT32_MAX)
            {
                return UINT32_MAX;
            }
            bool marked = _is_marked(verifier, record, from) || (*within && _is_mutable(from));
            return _intern_target(verifier, index, _target_slot(verifier, record, from), _target_base(verifier, record, _target_of(from)), marked ? inner | _REACHED_WRITABLE : inner,
                                  _target_offset(verifier, record, from) + offset, full);
        }

        // A reference to a struct serves a row that reads or writes through it a record that the struct begins with,
        // down the first fields of structs alone (plans/008-speed 06 W9), as the one that `address_field` makes at 0
        // does, so no program needs that row for its type. While the row is asked about its register holds that
        // reference's state, the same place's with the record that the row wants, and then its own again. Never a
        // call's argument, a return's or what a join meets, whose records are one exactly.
        constexpr uint32_t _SERVED_MOST = 4; // a vector's row's destination and three sources

        struct _served_t
        {
            uint8_t registers[_SERVED_MOST];
            _state_t states[_SERVED_MOST];
            uint32_t count;
        };

        static void _unserve(_state_t *frame, const _served_t &served)
        {
            for (uint32_t at = served.count; at-- > 0;)
            {
                frame[served.registers[at]] = served.states[at];
            }
        }

        // False where the row is rejected, its targets past a function's, or an allocator refused.
        static bool _serve(_verifier_t *verifier, uint32_t index, uint32_t at, const instruction_t &instruction, _state_t *frame, _served_t *served)
        {
            served->count = 0;
            uint32_t wanted = NO_RECORD; // a vector's row's: the first that is no struct
            switch (opcode_info(instruction.opcode).format)
            {
            case format_t::vector:
                break;
            case format_t::memory_copy:
                if (_is_span_row(instruction.opcode))
                {
                    return true;
                }
                wanted = record_of(instruction);
                break;
            case format_t::memory_zero:
            case format_t::memory_compare:
                wanted = record_of(instruction);
                break;
            case format_t::memory_constant:
                if (instruction.word >= verifier->memory_constant_count)
                {
                    return true; // rejected as the row is read
                }
                wanted = verifier->memory_constants[5 * instruction.word];
                break;
            default:
                return true;
            }
            registers_t registers = {};
            registers_of(instruction, &registers);
            for (uint32_t read = 0; read < registers.read_count; read++)
            {
                const uint8_t held = registers.reads[read];
                const _state_t state = frame[held];
                if (!_is_reference(state))
                {
                    continue;
                }
                const _function_record_t &record = verifier->records[index];
                uint32_t found = _target_record(verifier, record, state);
                bool within = false; // never: no step is into an optional's value
                while (found != UINT32_MAX && found != wanted && _is_structure(verifier, found))
                {
                    found = _field_record(verifier, found, 0, &within);
                }
                if (found == UINT32_MAX || found == _target_record(verifier, record, state) || (wanted != NO_RECORD && found != wanted))
                {
                    continue; // its own record, or none that the row takes
                }
                bool full = false;
                const uint32_t target = _intern_target(verifier, index, _target_slot(verifier, record, state), _target_base(verifier, record, _target_of(state)), _is_marked(verifier, record, state) ? found | _REACHED_WRITABLE : found,
                                                       _target_offset(verifier, record, state), &full);
                if (target == UINT32_MAX)
                {
                    _unserve(frame, *served);
                    served->count = 0;
                    return !verifier->refused && _rejected(verifier, rule_t::reference_targets, index, at);
                }
                PYCO_SCRIPT_ASSERT(served->count < _SERVED_MOST, "a row's registers that hold references");
                served->registers[served->count] = held;
                served->states[served->count++] = state;
                frame[held] = _reference(target, _is_mutable(state));
            }
            return true;
        }

        // A program constant's target (005/06 R41): a field target whose slot is _CONSTANT_SLOT, which no frame has,
        // and whose record is the constant's; a field of it is one too, at its offset, and an element of it an
        // element's target whose chain ends there (plans/006-abstraction 05 R16). Its reference is read-only, and so is
        // every one made from it, so every row that writes through one, or moves from it, is `reference_mutable`; a
        // call takes one for a `&` parameter alone (`argument_reference`); nothing pins it, since nothing writes it
        // (`_raise`); and the written rule takes it as written, since the program holds it. UINT32_MAX when the
        // function's targets are full (`*full`) or refused.
        constexpr uint32_t _CONSTANT_SLOT = UINT32_MAX - 1;

        static uint32_t _constant_target(_verifier_t *verifier, uint32_t index, uint32_t constant_record, bool *full)
        {
            *full = false;
            return _intern_target(verifier, index, _CONSTANT_SLOT, _CONSTANT_SLOT, constant_record, 0, full);
        }

        // An element's target (plans/005-data 06 R4, R43): a field target whose record is the element's, whose root
        // word is _ELEMENT_TARGET with its array's or its fixed array's place's node, and whose base word is
        // _ELEMENT_TARGET with the target its row bound it in. Every element of one array is one place, whatever its
        // index and whatever the targets its array is reached by, since the root names the place (AQ623). An element in
        // storage is always written, so the written rule passes over it, as over a constant's. UINT32_MAX when the
        // function's targets are full (`*full`) or refused. The base is marked _OUTER_WRITABLE when a reading row binds
        // the element in a place of another element's that a mutable reference reached: every array past its own was
        // bound for writing, which its pins keep (`_pin_t`).
        constexpr uint32_t _ELEMENT_TARGET = 1u << 31;
        constexpr uint32_t _OUTER_WRITABLE = 1u << 30;
        static_assert(SLOTS_MAXIMUM <= _OUTER_WRITABLE, "a target's index leaves the mark's bit");

        // The array's target an element's place was bound in: a place's chain's next. UINT32_MAX for a place in the
        // frame or in a constant's cell.
        static uint32_t _chain_next(const _verifier_t *verifier, const _function_record_t &record, uint32_t target)
        {
            uint32_t base = _target_base(verifier, record, target);
            return base != _CONSTANT_SLOT && (base & _ELEMENT_TARGET) != 0 ? base & ~(_ELEMENT_TARGET | _OUTER_WRITABLE) : UINT32_MAX;
        }

        static uint32_t _element_target(_verifier_t *verifier, uint32_t index, _state_t base, bool writable, uint32_t element_record, bool *full)
        {
            const _function_record_t &record = verifier->records[index];
            *full = false;
            uint32_t target = _target_of(base);
            uint32_t node = target < record.slots_count ? _place_node(verifier, target, 0, verifier->slots[record.slots_first + target].record, true)
                                                        : verifier->field_targets.data[_FIELD_WORDS * (target - record.slots_count) + 4];
            if (node == UINT32_MAX)
            {
                return UINT32_MAX;
            }
            bool outer = !writable && _is_reached_writable(verifier, record, base) && _chain_next(verifier, record, target) != UINT32_MAX;
            return _intern_target(verifier, index, _ELEMENT_TARGET | node, _ELEMENT_TARGET | (outer ? _OUTER_WRITABLE : 0) | target, element_record, 0, full);
        }

        // A payload's target (plans/008-speed 02 S15): an element's, of the enum's place as a container of its one
        // case, so whatever holds an array while an element of it is bound holds the enum. The place that it stands in
        // is told by the payload's record, since two cases of one enum are two records at one offset.
        static uint32_t _payload_target(_verifier_t *verifier, uint32_t index, _state_t base, uint32_t payload, bool *full)
        {
            const _function_record_t &record = verifier->records[index];
            *full = false;
            const uint32_t target = _target_of(base);
            const bool slot = target < record.slots_count;
            const uint32_t root = slot ? target : verifier->field_targets.data[_FIELD_WORDS * (target - record.slots_count)];
            const uint32_t node = _place_node(verifier, root, slot ? 0 : _target_offset(verifier, record, base), payload, true);
            if (node == UINT32_MAX)
            {
                return UINT32_MAX;
            }
            const bool outer = _is_reached_writable(verifier, record, base) && _chain_next(verifier, record, target) != UINT32_MAX;
            return _intern_target(verifier, index, _ELEMENT_TARGET | node, _ELEMENT_TARGET | (outer ? _OUTER_WRITABLE : 0) | target, payload, 0, full);
        }

        // The enum that lies at `offset` in `record`, at any depth, as `_field_at` finds a scalar; UINT32_MAX for none.
        static uint32_t _enumeration_at(const _verifier_t *verifier, uint32_t record, uint64_t offset)
        {
            for (uint32_t level = 0; level <= RECORD_DEPTH_MAXIMUM && record != UINT32_MAX && !(offset == 0 && _is_enumeration(verifier, record)); level++)
            {
                bool within = false;
                record = _field_record(verifier, record, offset, &within);
                offset = 0;
            }
            return record != UINT32_MAX && offset == 0 && _is_enumeration(verifier, record) ? record : UINT32_MAX;
        }

        // The payload of an enum's case, a struct's record, or UINT32_MAX where the enum has no such case or it none.
        static uint32_t _payload_of(const _verifier_t *verifier, uint32_t enumeration, uint32_t which)
        {
            core::view_t<const uint32_t> cases = _fields_of(verifier, enumeration);
            return which < cases.count && cases.data[which] >= RECORD_BASE ? cases.data[which] - RECORD_BASE : UINT32_MAX;
        }

        // The type of the one scalar that a case's payload is, or an optional's value, which `make_case_of` makes, or
        // TYPE_COUNT for no such case.
        static uint32_t _scalar_payload(const _verifier_t *verifier, uint32_t enumeration, uint32_t which)
        {
            const uint32_t payload = _is_enumeration(verifier, enumeration)                                  ? _payload_of(verifier, enumeration, which)
                                     : _is_optional(verifier, enumeration) && which == OPTIONAL_SOME ? _payload_of(verifier, enumeration, 0)
                                                                                                     : UINT32_MAX;
            return payload != UINT32_MAX && _fields_of(verifier, payload).count == 1 && _fields_of(verifier, payload).data[0] < TYPE_COUNT ? _fields_of(verifier, payload).data[0] : TYPE_COUNT;
        }

        static bool _is_constant_target(const _verifier_t *verifier, const _function_record_t &record, _state_t state)
        {
            return _is_reference(state) && _target_slot(verifier, record, state) == _CONSTANT_SLOT;
        }

        // The state an instruction writing one value writes, from the states of its joined reads: result_set on their
        // sets, and unset from an unset read, or a class none of whose sets holds its operands. Each read has a state:
        // the entry's registers all have theirs, and a block is first walked once a predecessor's walk has carried it
        // every register, its last writes, those it left as they entered and its call's range.
        static _state_t _written(_verifier_t *verifier, uint32_t index, const instruction_t &instruction, const _state_t *states, uint32_t count)
        {
            type_set_t sets[3] = {};
            // An address_field's reference: its source's slot and the field's record, mutable as its source is but
            // within an optional, which only a whole write writes (plans/005-data 04 R5); a source that is no
            // reference, or an offset that begins no record field, writes nothing a read can rely on, and the memory
            // rules reject it at the instruction.
            if (opcode_info(instruction.opcode).format == format_t::memory_field)
            {
                bool full = false;
                bool within = false;
                uint32_t target = count == 1 && _is_reference(states[0]) ? _field_target(verifier, index, states[0], instruction.word, &full, &within) : UINT32_MAX;
                return target == UINT32_MAX ? _UNSET : _reference(target, _is_mutable(states[0]) && !within);
            }
            // An element's reference (06 R4): a reference to the element target of its array's or its fixed array's
            // place, mutable for a `_mutable` row from a mutable reference; anything else writes nothing a read can
            // rely on, and the memory rules reject it at the instruction.
            if (opcode_info(instruction.opcode).format == format_t::element_at)
            {
                bool full = false;
                bool mutable_row = instruction.opcode == opcode_t::array_element_mutable || instruction.opcode == opcode_t::fixed_element_mutable || instruction.opcode == opcode_t::map_value_element_mutable ||
                                   instruction.opcode == opcode_t::span_element_mutable;
                bool fixed = instruction.opcode == opcode_t::fixed_element || instruction.opcode == opcode_t::fixed_element_mutable;
                // A map's row names its map's record (07 R7), its element the map's record value. A span's row names
                // its span's record (R23, R28), its element a record's or a scalar's, whose target is the span's
                // record: an element target of a span's record is a scalar element, which only a load or a store
                // through it at 0 reads (`_check_memory_reads`), and no element target of an array's can be one.
                bool map = instruction.opcode == opcode_t::map_value_element || instruction.opcode == opcode_t::map_value_element_mutable;
                bool span = _is_span_row(instruction.opcode);
                uint32_t named = record_of(instruction);
                uint32_t element = named >= verifier->record_count ? UINT32_MAX
                                   : fixed ? (_is_fixed(verifier, named) && _fields_of(verifier, named).data[0] >= RECORD_BASE ? _fields_of(verifier, named).data[0] - RECORD_BASE : UINT32_MAX)
                                   : map   ? (_is_map(verifier, named) && _fields_of(verifier, named).data[1] >= RECORD_BASE ? _fields_of(verifier, named).data[1] - RECORD_BASE : UINT32_MAX)
                                   : span  ? (!_is_span(verifier, named) ? UINT32_MAX : _fields_of(verifier, named).data[0] >= RECORD_BASE ? _fields_of(verifier, named).data[0] - RECORD_BASE : named)
                                           : named;
                uint32_t target = count == 1 && _is_reference(states[0]) && element != UINT32_MAX ? _element_target(verifier, index, states[0], mutable_row, element, &full) : UINT32_MAX;
                return target == UINT32_MAX ? _UNSET : _reference(target, mutable_row && _is_mutable(states[0]));
            }
            // An optional's value (006/05, AQ626): the one element of a container of one at most, so an element target
            // of the optional's place, whose pins hold the optional as an array's hold the array (R43).
            if (opcode_info(instruction.opcode).format == format_t::optional_at)
            {
                bool full = false;
                uint32_t value = record_of(instruction) < verifier->record_count ? _optional_value_record(verifier, record_of(instruction)) : UINT32_MAX;
                uint32_t target = count == 1 && _is_reference(states[0]) && value != UINT32_MAX ? _element_target(verifier, index, states[0], true, value, &full) : UINT32_MAX;
                return target == UINT32_MAX ? _UNSET : _reference(target, _is_mutable(states[0]));
            }
            // A case's payload in its enum's place (plans/008-speed 02 S15): for reading alone.
            if (opcode_info(instruction.opcode).format == format_t::case_at)
            {
                bool full = false;
                const uint32_t payload = record_of(instruction);
                const uint32_t enumeration = payload < verifier->record_count ? verifier->payload_enumerations.data[payload] : NO_RECORD;
                const bool held = count == 1 && _is_reference(states[0]) && enumeration != NO_RECORD && _target_record(verifier, verifier->records[index], states[0]) == enumeration;
                const uint32_t target = held ? _payload_target(verifier, index, states[0], payload, &full) : UINT32_MAX;
                return target == UINT32_MAX ? _UNSET : _reference(target, false);
            }
            // A program constant read in place (R41): a read-only reference to its target; a constant the row may not
            // name writes nothing a read can rely on, and `constant_place` rejects it at the instruction.
            if (opcode_info(instruction.opcode).format == format_t::constant_address)
            {
                bool full = false;
                uint32_t target = instruction.word < verifier->memory_constant_count ? _constant_target(verifier, index, verifier->memory_constants[5 * instruction.word], &full) : UINT32_MAX;
                return target == UINT32_MAX ? _UNSET : _reference(target, false);
            }
            // A move carries a reference as it is; any other row reading one writes nothing a read can rely on, and the
            // reference rule rejects it at the read.
            if (instruction.opcode == opcode_t::move && count == 1 && _is_reference(states[0]))
            {
                return states[0];
            }
            for (uint32_t read = 0; read < count; read++)
            {
                PYCO_SCRIPT_ASSERT(states[read] != _NOT_REACHED, "every register a walk reads has a state");
                if (states[read] == _UNSET || _is_reference(states[read]))
                {
                    return _UNSET;
                }
                sets[read] = _set_of(states[read]);
            }
            type_set_t result = type_set_t::boolean;
            return result_set(instruction, sets, count, &result) ? _state_of(result) : _UNSET;
        }

        // A parameter's state at its function's entry: its type's set, or for an address its slot's reference, the
        // address parameters' slots following the `memory_slots` memory slots in order, the struct parameters' and
        // then the results' (_slots_hold), mutable for a `&mutable` parameter and a result (plans/005-data 01 R17).
        // `*ordinal` counts the address parameters before this one, and the caller asks in order, so a call's check
        // is linear in its arguments.
        static _state_t _parameter_state(const _verifier_t *verifier, const _function_record_t &record, uint32_t parameter, uint32_t memory_slots, uint32_t *ordinal)
        {
            type_t type = static_cast<type_t>(verifier->types[record.types_first + parameter]);
            if (type != type_t::address)
            {
                return _state_of(type_set(type));
            }
            uint32_t slot = memory_slots + (*ordinal)++;
            PYCO_SCRIPT_ASSERT(slot < record.slots_count, "an address parameter's slot (record_slot)");
            bool result = verifier->slots[record.slots_first + slot].kind == slot_kind_t::result;
            bool writable = result || verifier->modes[record.modes_first + parameter] == static_cast<uint8_t>(parameter_mode_t::mutable_reference);
            return _reference(slot, writable);
        }

        // An address_of's state: a mutable reference to the memory slot at its offset, which the operand rules found.
        static _state_t _address_state(const _verifier_t *verifier, uint32_t index, const instruction_t &instruction)
        {
            uint32_t slot = _memory_slot_at(verifier, verifier->records[index], instruction.word);
            PYCO_SCRIPT_ASSERT(slot != UINT32_MAX, "an address_of's slot (address_slot)");
            return _reference(slot, true);
        }

        // What a call's checks read of what it calls (006/01 R3): a `call`'s callee's record, or a `call_function`'s or
        // a `host_call`'s signature, each its parameters' and results' types, its modes, and a slot for each address
        // parameter in parameter order, so the two calls are checked by one code.
        struct _call_view_t
        {
            const uint8_t *types; // its parameters', then its results'
            const uint8_t *modes;
            uint32_t parameter_count;
            uint32_t result_count;
            const slot_t *address_slots;
        };

        static _call_view_t _call_view(const _verifier_t *verifier, const instruction_t &call)
        {
            format_t format = opcode_info(call.opcode).format;
            if (format == format_t::call_function || format == format_t::member_call || format == format_t::host_call)
            {
                // A member call's is its member's, the receiver left out (02 R6): its arguments follow register a. A
                // host's function's is its row's (007-boundary 02 B1).
                uint32_t signature = format == format_t::member_call ? member_signature_of(call) : format == format_t::call_function ? signature_of(call) : verifier->host_functions[_HOST_FUNCTION_WORDS * call.word + 4];
                const uint32_t *entry = verifier->signatures + _SIGNATURE_WORDS * signature;
                return {.types = verifier->types + entry[0], .modes = verifier->modes + entry[4], .parameter_count = entry[1], .result_count = entry[2], .address_slots = verifier->signature_slots + entry[5]};
            }
            const _function_record_t &callee = verifier->records[call.word];
            return {.types = verifier->types + callee.types_first, .modes = verifier->modes + callee.modes_first, .parameter_count = callee.parameter_count, .result_count = callee.result_count,
                    .address_slots = verifier->slots + callee.slots_first + _memory_slot_count(verifier, callee)};
        }

        // Whether a call's address parameter, its `ordinal`th, is written: a result's slot, or a `&mutable` one.
        static bool _view_writable(const _call_view_t &view, uint32_t parameter, uint32_t ordinal)
        {
            return view.address_slots[ordinal].kind == slot_kind_t::result || view.modes[parameter] == static_cast<uint8_t>(parameter_mode_t::mutable_reference);
        }

        // A call's write to the register `index` of its window: its callee's result there, every register past them
        // unset, a call through a function value's captures' register a + b among them (006/01 R1).
        static _state_t _called(const _verifier_t *verifier, const instruction_t &call, uint32_t index)
        {
            _call_view_t view = _call_view(verifier, call);
            uint32_t slot = index - call.a;
            return slot < call.c ? _state_of(type_set(static_cast<type_t>(view.types[view.parameter_count + slot]))) : _UNSET;
        }

        // ---- the dataflow over a function's blocks (R19) ------------------------------------------------------------
        //
        // A forward dataflow gives each register's state wherever an instruction reads it. It is sparse. A block's
        // writes are the nodes of a graph, each fed by the definitions it reads: an earlier node of the block, or a
        // register as the block entered. A block that calls ends at its call, whose writes, from its window up, are one
        // range. When a block's state of a register on entering rises, the rise reaches only the nodes that read it, by
        // a binary search of the block's reads of entering registers, and their users after them, each node at most h
        // times; a register a block leaves as it entered goes on as it is. The last write of each register, and those,
        // reach the block's successors. Once nothing rises, each block is walked again from the states it enters with,
        // and its instructions checked, the one transfer applied to the walk as to the nodes. So the work is
        // O(h × (N log N + F × E)), and the memory two bytes of each register's state, and two bits, for each block,
        // and the nodes' few words for each instruction (bytecode.h, VERIFY_SCRATCH_PER_WORD).

        constexpr uint32_t _ENTERING = 0x80000000u; // with a register in the low bits: a read of it as its block entered
        constexpr uint32_t _NO_READ = UINT32_MAX;   // a node's read past those it joins

        constexpr uint8_t _NODE = 1u << 0;     // the instruction writes one value
        constexpr uint8_t _COMPUTED = 1u << 1; // which follows what it reads
        constexpr uint8_t _FINAL = 1u << 2;    // the block's last write of its register, carried to its successors
        constexpr uint8_t _STACKED = 1u << 3;  // waiting to be worked out again
        constexpr uint8_t _COUNTS = 1u << 4;   // a round's, whose counter is one more, wrapped, where the loop ends

        // Whether an instruction of `format` is a call, the host's functions' included.
        static bool _is_call(format_t format)
        {
            return format == format_t::call || format == format_t::call_function || format == format_t::member_call || format == format_t::host_call;
        }

        // Whether an instruction of `format` ends a block: it branches, jumps, switches or calls, so a block's one call
        // is its last instruction.
        static bool _ends_block(format_t format)
        {
            return _targets(format) || format == format_t::switch_table || _is_call(format);
        }

        // The function's blocks, in code order, each beginning at a leader: the first instruction, every successor of
        // an instruction that ends a block, and every instruction after one that ends the function's control. Each
        // leader's block goes in in_degree, which Kahn's algorithm left zero, and every array of the dataflow is sized
        // exactly and zeroed (R19).
        static bool _find_blocks(_verifier_t *verifier, uint32_t index, uint32_t *block_count)
        {
            const _function_record_t &record = verifier->records[index];
            uint32_t count = record.code_count;
            instruction_t instruction = {};
            uint32_t words = 0;
            verifier->marks.data[0] |= _LEADER;
            for (uint32_t at = 0; at < count; at += words)
            {
                PYCO_SCRIPT_UNUSED(_decoded(verifier, index, at, &instruction, &words));
                format_t format = opcode_info(instruction.opcode).format;
                for (uint32_t edge = verifier->first_successor.data[at]; _ends_block(format) && edge < verifier->end_successor.data[at]; edge++)
                {
                    verifier->marks.data[verifier->successors.data[edge]] |= _LEADER;
                }
                if (_ends(format) && at + words < count)
                {
                    verifier->marks.data[at + words] |= _LEADER;
                }
            }
            uint32_t blocks = 0;
            for (uint32_t at = 0; at < count; at++)
            {
                blocks += (verifier->marks.data[at] & _LEADER) != 0 ? 1 : 0;
            }
            uint64_t words_64 = (record.frame_size + 63u) / 64u;
            uint64_t reads = 3ull * verifier->instruction_count;
            bool kept = _zeroed(verifier, &verifier->block_first, static_cast<uint64_t>(blocks) + 1) && _zeroed(verifier, &verifier->block_call, blocks) &&
                        _zeroed(verifier, &verifier->entering_first, static_cast<uint64_t>(blocks) + 1) && _zeroed(verifier, &verifier->entering, reads) &&
                        _zeroed(verifier, &verifier->in_states, static_cast<uint64_t>(blocks) * record.frame_size) && _zeroed(verifier, &verifier->dirty, blocks * words_64) &&
                        _zeroed(verifier, &verifier->written, blocks * words_64) && _zeroed(verifier, &verifier->node_state, count) && _zeroed(verifier, &verifier->node_carried, count) &&
                        _zeroed(verifier, &verifier->node_flags, count) && _zeroed(verifier, &verifier->node_register, count) && _zeroed(verifier, &verifier->node_reads, 3ull * count) &&
                        _zeroed(verifier, &verifier->users_first, static_cast<uint64_t>(count) + 1) && _zeroed(verifier, &verifier->users, reads) && _zeroed(verifier, &verifier->stack, verifier->instruction_count);
            if (!kept)
            {
                return false;
            }
            core::clear(&verifier->stack);
            uint32_t block = 0;
            for (uint32_t at = 0; at < count; at++)
            {
                if ((verifier->marks.data[at] & _LEADER) != 0)
                {
                    verifier->block_first.data[block] = at;
                    verifier->in_degree.data[at] = block++;
                }
            }
            verifier->block_first.data[blocks] = count;
            *block_count = blocks;
            return true;
        }

        // Each block's write graph (R19): its nodes, the definitions each reads, the users of each node, the reads of
        // entering registers sorted by register, each block's last writes, and the word of its call. Every register is
        // its own definition as the block enters.
        static void _build_graphs(_verifier_t *verifier, uint32_t index, uint32_t blocks)
        {
            const _function_record_t &record = verifier->records[index];
            uint32_t frame_size = record.frame_size;
            uint32_t words_64 = (frame_size + 63u) / 64u;
            uint32_t definitions[FRAME_REGISTERS_MAXIMUM] = {};
            uint32_t by_register[FRAME_REGISTERS_MAXIMUM + 1] = {};
            instruction_t instruction = {};
            uint32_t words = 0;
            uint32_t entering = 0;
            for (uint32_t block = 0; block < blocks; block++)
            {
                for (uint32_t register_index = 0; register_index < frame_size; register_index++)
                {
                    definitions[register_index] = _ENTERING | register_index;
                    by_register[register_index] = 0;
                }
                uint32_t window = frame_size;
                verifier->block_call.data[block] = NO_OFFSET;
                uint32_t first = verifier->block_first.data[block];
                uint32_t end = verifier->block_first.data[block + 1];
                for (uint32_t at = first; at < end; at += words)
                {
                    PYCO_SCRIPT_UNUSED(_decoded(verifier, index, at, &instruction, &words));
                    format_t format = opcode_info(instruction.opcode).format;
                    if (_is_call(format))
                    {
                        verifier->block_call.data[block] = at;
                        window = instruction.a;
                        continue;
                    }
                    if (!_writes_value(instruction))
                    {
                        continue;
                    }
                    registers_t registers = {};
                    registers_of(instruction, &registers);
                    uint32_t joined = joined_reads(instruction);
                    for (uint32_t read = 0; read < 3; read++)
                    {
                        uint32_t definition = read < joined ? definitions[registers.reads[read]] : _NO_READ;
                        verifier->node_reads.data[3 * at + read] = definition;
                        if (read < joined && (definition & _ENTERING) != 0)
                        {
                            by_register[definition & ~_ENTERING]++;
                        }
                        else if (read < joined)
                        {
                            verifier->users_first.data[definition + 1]++;
                        }
                    }
                    verifier->node_flags.data[at] = static_cast<uint8_t>(_NODE | (joined > 0 ? _COMPUTED : 0) | (_is_round(format) ? _COUNTS : 0));
                    verifier->node_register.data[at] = instruction.a;
                    verifier->node_state.data[at] = joined > 0 ? _NOT_REACHED : (format == format_t::address_of ? _address_state(verifier, index, instruction) : _written(verifier, index, instruction, nullptr, 0));
                    definitions[instruction.a] = at;
                }
                // The block's reads of entering registers, by register: a count for each, then each placed after the
                // reads of the registers below it.
                verifier->entering_first.data[block] = entering;
                uint32_t place = entering;
                for (uint32_t register_index = 0; register_index < frame_size; register_index++)
                {
                    uint32_t reads = by_register[register_index];
                    by_register[register_index] = place;
                    place += reads;
                }
                for (uint32_t at = first; at < end; at++)
                {
                    for (uint32_t read = 0; (verifier->node_flags.data[at] & _COMPUTED) != 0 && read < 3; read++)
                    {
                        uint32_t definition = verifier->node_reads.data[3 * at + read];
                        if (definition != _NO_READ && (definition & _ENTERING) != 0)
                        {
                            uint32_t register_index = definition & ~_ENTERING;
                            verifier->entering.data[by_register[register_index]++] = _read_t{.node = at, .register_index = register_index};
                        }
                    }
                }
                entering = place;
                // Its last writes below its call's window, if it calls; the call's range is its own.
                for (uint32_t register_index = 0; register_index < window; register_index++)
                {
                    if ((definitions[register_index] & _ENTERING) == 0)
                    {
                        verifier->node_flags.data[definitions[register_index]] |= _FINAL;
                        verifier->written.data[block * words_64 + register_index / 64] |= 1ull << (register_index % 64);
                    }
                }
            }
            verifier->entering_first.data[blocks] = entering;
            // Each node's users, after those of the nodes before it: `work`, a word's room each, holds where each
            // node's next user goes.
            uint32_t count = record.code_count;
            for (uint32_t at = 0; at < count; at++)
            {
                verifier->users_first.data[at + 1] += verifier->users_first.data[at];
                verifier->work.data[at] = verifier->users_first.data[at];
            }
            for (uint32_t at = 0; at < count; at++)
            {
                for (uint32_t read = 0; (verifier->node_flags.data[at] & _COMPUTED) != 0 && read < 3; read++)
                {
                    uint32_t definition = verifier->node_reads.data[3 * at + read];
                    if (definition != _NO_READ && (definition & _ENTERING) == 0)
                    {
                        verifier->users.data[verifier->work.data[definition]++] = at;
                    }
                }
            }
        }

        // The word of a block's last instruction, whose successors are the block's.
        static uint32_t _block_last(const _verifier_t *verifier, uint32_t block)
        {
            uint32_t at = verifier->block_first.data[block + 1] - 1;
            while ((verifier->marks.data[at] & _START) == 0)
            {
                at--;
            }
            return at;
        }

        // A node's state where its block goes on to the next: its own, but a round's counter that went back a natural
        // comes out an int32, since the largest int's one more is wrapped there (plans/008-speed 04 U13).
        static _state_t _going_on(const _verifier_t *verifier, uint32_t at)
        {
            const _state_t state = verifier->node_state.data[at];
            return (verifier->node_flags.data[at] & _COUNTS) != 0 && state == _state_of(type_set_t::natural) ? _state_of(type_set_t::int32) : state;
        }

        // A register's state leaving `block` joined into each successor's on entering, `on` into that of the block
        // after it; a rise marks it there and queues the successor, once.
        static void _carry(_verifier_t *verifier, uint32_t block, uint32_t register_index, _state_t state, _state_t on, uint32_t frame_size)
        {
            uint32_t words_64 = (frame_size + 63u) / 64u;
            uint32_t last = _block_last(verifier, block);
            for (uint32_t edge = verifier->first_successor.data[last]; edge < verifier->end_successor.data[last]; edge++)
            {
                uint32_t next = verifier->in_degree.data[verifier->successors.data[edge]];
                _state_t *held = &verifier->in_states.data[static_cast<uint64_t>(next) * frame_size + register_index];
                _state_t joined = _join(*held, next == block + 1 ? on : state);
                if (joined == *held)
                {
                    continue;
                }
                *held = joined;
                verifier->dirty.data[next * words_64 + register_index / 64] |= 1ull << (register_index % 64);
                uint8_t *leader = &verifier->marks.data[verifier->block_first.data[next]];
                if ((*leader & _QUEUED) == 0)
                {
                    *leader |= _QUEUED;
                    // Within the worklist's room for one entry a word: a block waits there once at a time.
                    verifier->work.data[verifier->work.count++] = next;
                }
            }
        }

        // The state the node at `at` of `block` writes, from its reads' states now.
        static _state_t _node_state(_verifier_t *verifier, uint32_t index, uint32_t block, uint32_t at)
        {
            uint32_t frame_size = verifier->records[index].frame_size;
            instruction_t instruction = {};
            uint32_t words = 0;
            PYCO_SCRIPT_UNUSED(_decoded(verifier, index, at, &instruction, &words));
            _state_t states[3] = {};
            uint32_t count = 0;
            for (; count < 3 && verifier->node_reads.data[3 * at + count] != _NO_READ; count++)
            {
                uint32_t definition = verifier->node_reads.data[3 * at + count];
                states[count] = (definition & _ENTERING) != 0 ? verifier->in_states.data[static_cast<uint64_t>(block) * frame_size + (definition & ~_ENTERING)] : verifier->node_state.data[definition];
            }
            return _written(verifier, index, instruction, states, count);
        }

        static void _push_node(_verifier_t *verifier, uint32_t at)
        {
            if ((verifier->node_flags.data[at] & _STACKED) == 0)
            {
                verifier->node_flags.data[at] |= _STACKED;
                // Within the stack's room for one entry an instruction: a node waits there once at a time.
                verifier->stack.data[verifier->stack.count++] = at;
            }
        }

        // A node's state worked out again, and a rise carried on: to its block's successors when it is its register's
        // last write, and to its users.
        static void _drain_nodes(_verifier_t *verifier, uint32_t index, uint32_t block)
        {
            uint32_t frame_size = verifier->records[index].frame_size;
            while (verifier->stack.count > 0)
            {
                uint32_t at = verifier->stack.data[--verifier->stack.count];
                verifier->node_flags.data[at] = static_cast<uint8_t>(verifier->node_flags.data[at] & ~_STACKED);
                _state_t state = _node_state(verifier, index, block, at);
                if (state == verifier->node_state.data[at])
                {
                    continue;
                }
                verifier->node_state.data[at] = state;
                if ((verifier->node_flags.data[at] & _FINAL) != 0 && state != verifier->node_carried.data[at])
                {
                    verifier->node_carried.data[at] = state;
                    _carry(verifier, block, verifier->node_register.data[at], state, _going_on(verifier, at), frame_size);
                }
                for (uint32_t user = verifier->users_first.data[at]; user < verifier->users_first.data[at + 1]; user++)
                {
                    _push_node(verifier, verifier->users.data[user]);
                }
            }
        }

        // The states every block enters with, from the entry's, its parameters' types' sets and every other register
        // unset, by a worklist of blocks until nothing rises.
        static void _propagate(_verifier_t *verifier, uint32_t index)
        {
            const _function_record_t &record = verifier->records[index];
            uint32_t frame_size = record.frame_size;
            uint32_t words_64 = (frame_size + 63u) / 64u;
            uint32_t memory_slots = _memory_slot_count(verifier, record);
            uint32_t ordinal = 0;
            for (uint32_t register_index = 0; register_index < frame_size; register_index++)
            {
                verifier->in_states.data[register_index] = register_index < record.parameter_count ? _parameter_state(verifier, record, register_index, memory_slots, &ordinal) : _UNSET;
                verifier->dirty.data[register_index / 64] |= 1ull << (register_index % 64);
            }
            core::clear(&verifier->work);
            verifier->marks.data[0] |= _QUEUED;
            verifier->work.data[verifier->work.count++] = 0;
            instruction_t call = {};
            uint32_t words = 0;
            while (verifier->work.count > 0)
            {
                uint32_t block = verifier->work.data[--verifier->work.count];
                uint32_t first = verifier->block_first.data[block];
                uint32_t end = verifier->block_first.data[block + 1];
                uint8_t *leader = &verifier->marks.data[first];
                *leader = static_cast<uint8_t>(*leader & ~_QUEUED);
                uint32_t window = frame_size;
                bool calls = verifier->block_call.data[block] != NO_OFFSET;
                if (calls)
                {
                    PYCO_SCRIPT_UNUSED(_decoded(verifier, index, verifier->block_call.data[block], &call, &words));
                    window = call.a;
                }
                // Its first walk: every node worked out in code order, and its last writes and its call's range
                // carried.
                if ((*leader & _PROCESSED) == 0)
                {
                    for (uint32_t at = first; at < end; at++)
                    {
                        uint8_t flags = verifier->node_flags.data[at];
                        if ((flags & _COMPUTED) != 0)
                        {
                            verifier->node_state.data[at] = _node_state(verifier, index, block, at);
                        }
                        if ((flags & _FINAL) != 0)
                        {
                            verifier->node_carried.data[at] = verifier->node_state.data[at];
                            _carry(verifier, block, verifier->node_register.data[at], verifier->node_state.data[at], _going_on(verifier, at), frame_size);
                        }
                    }
                    for (uint32_t register_index = calls ? call.a : frame_size; register_index < frame_size; register_index++)
                    {
                        const _state_t called = _called(verifier, call, register_index);
                        _carry(verifier, block, register_index, called, called, frame_size);
                    }
                    *leader |= _PROCESSED;
                }
                // The registers whose state on entering rose since its last walk: those it leaves as they entered go
                // on, and the nodes that read them are worked out again.
                const _state_t *entering = &verifier->in_states.data[static_cast<uint64_t>(block) * frame_size];
                uint32_t low = verifier->entering_first.data[block];
                uint32_t high = verifier->entering_first.data[block + 1];
                for (uint32_t word = 0; word < words_64; word++)
                {
                    uint64_t risen = verifier->dirty.data[block * words_64 + word];
                    verifier->dirty.data[block * words_64 + word] = 0;
                    for (uint64_t bits = risen; bits != 0; bits &= bits - 1)
                    {
                        uint32_t register_index = word * 64 + core::trailing_zeros(bits);
                        bool kept = (verifier->written.data[block * words_64 + word] & (1ull << (register_index % 64))) == 0;
                        if (kept && register_index < window)
                        {
                            _carry(verifier, block, register_index, entering[register_index], entering[register_index], frame_size);
                        }
                        // The block's reads of it, by a binary search of its reads sorted by register.
                        uint32_t from = low;
                        uint32_t to = high;
                        while (from < to)
                        {
                            uint32_t middle = from + (to - from) / 2;
                            if (verifier->entering.data[middle].register_index < register_index)
                            {
                                from = middle + 1;
                            }
                            else
                            {
                                to = middle;
                            }
                        }
                        for (; from < high && verifier->entering.data[from].register_index == register_index; from++)
                        {
                            _push_node(verifier, verifier->entering.data[from].node);
                        }
                    }
                }
                _drain_nodes(verifier, index, block);
            }
        }

        static bool _is_string_row(format_t format)
        {
            return format == format_t::string_pair || format == format_t::string_join || format == format_t::string_compare || format == format_t::string_measure || format == format_t::string_at ||
                   format == format_t::string_slice || format == format_t::string_call || format == format_t::trap_message;
        }

        // Whether a record is a `?T`'s of a scalar `type`, which a parser writes (10-2): an optional whose payload is
        // a struct of one field of that type.
        static bool _is_scalar_optional(const _verifier_t *verifier, uint32_t record, uint32_t type)
        {
            if (record >= verifier->record_count || !_is_optional(verifier, record))
            {
                return false;
            }
            uint32_t payload = verifier->record_fields[verifier->record_words[_RECORD_WORDS * record]] - RECORD_BASE;
            return verifier->record_words[_RECORD_WORDS * payload + 1] == 1 && verifier->record_fields[verifier->record_words[_RECORD_WORDS * payload]] == type;
        }

        // Whether a record is a `?int32`'s, which `find` writes.
        static bool _is_int32_optional(const _verifier_t *verifier, uint32_t record)
        {
            return _is_scalar_optional(verifier, record, static_cast<uint32_t>(type_t::int32));
        }

        // What a `text` write's value is (R27): its format's form's scalar type, or RECORD_BASE plus its record.
        static uint32_t _text_value_type(const _verifier_t *verifier, const instruction_t &instruction)
        {
            return verifier->text_types.data[verifier->text_formats[text_format_of(instruction)].form];
        }

        static bool _is_array_row(format_t format)
        {
            return format == format_t::array_measure || format == format_t::round_array || format == format_t::array_at || format == format_t::array_put || format == format_t::array_push || format == format_t::array_pop || format == format_t::array_slice ||
                   format == format_t::array_record_at || format == format_t::array_record_put || format == format_t::array_record_push || format == format_t::array_record_pop || format == format_t::array_split ||
                   format == format_t::array_call || format == format_t::array_insert || format == format_t::array_reserve;
        }

        static bool _is_fixed_row(format_t format)
        {
            return format == format_t::fixed_at || format == format_t::fixed_put || format == format_t::fixed_record_at || format == format_t::fixed_record_put || format == format_t::fixed_fill || format == format_t::fixed_record_fill ||
                   format == format_t::fixed_slice || format == format_t::fixed_method;
        }

        // Whether a record is an optional's whose value is of `element`'s type word: its payload a struct of one field
        // (005/04 R5), `last`'s `?T` (005/06-2c).
        static bool _is_optional_of(const _verifier_t *verifier, uint32_t record, uint32_t element)
        {
            if (record >= verifier->record_count || !_is_optional(verifier, record))
            {
                return false;
            }
            uint32_t payload = verifier->record_fields[verifier->record_words[_RECORD_WORDS * record]] - RECORD_BASE;
            return verifier->record_words[_RECORD_WORDS * payload + 1] == 1 && verifier->record_fields[verifier->record_words[_RECORD_WORDS * payload]] == element;
        }

        // Whether `record` is a fixed array's of the record the row names, whose element's type word is `element`
        // (005/06 R2).
        static bool _is_fixed_of(const _verifier_t *verifier, uint32_t held, uint32_t named, uint32_t element)
        {
            return named < verifier->record_count && held == named && _is_fixed(verifier, named) && _fields_of(verifier, named).data[0] == element;
        }

        // Whether `record` is an array's whose element's type word is `element` (plans/005-data 06 R1).
        static bool _is_array_of(const _verifier_t *verifier, uint32_t record, uint32_t element)
        {
            return _is_array(verifier, record) && _fields_of(verifier, record).data[0] == element;
        }

        // Whether `record` is a []string's, `join`'s parts (005-data 10 R5): an array whose element is a string's
        // record.
        static bool _is_string_array(const _verifier_t *verifier, uint32_t record)
        {
            if (!_is_array(verifier, record))
            {
                return false;
            }
            uint32_t element = _fields_of(verifier, record).data[0];
            return element >= RECORD_BASE && element - RECORD_BASE < verifier->record_count && _is_string(verifier, element - RECORD_BASE);
        }

        // Whether `record` is a `?string`'s, `from_bytes`' result: an optional whose payload is one string's field.
        static bool _is_string_optional(const _verifier_t *verifier, uint32_t record)
        {
            if (record >= verifier->record_count || !_is_optional(verifier, record))
            {
                return false;
            }
            uint32_t payload = verifier->record_fields[verifier->record_words[_RECORD_WORDS * record]] - RECORD_BASE;
            uint32_t field = verifier->record_fields[verifier->record_words[_RECORD_WORDS * payload]];
            return verifier->record_words[_RECORD_WORDS * payload + 1] == 1 && field >= RECORD_BASE && field - RECORD_BASE < verifier->record_count && _is_string(verifier, field - RECORD_BASE);
        }

        // A fixed array row's method, as a dynamic array's `array_call` names it (005/06-2c, R7; 006/01 R13).
        static array_method_t _fixed_method(opcode_t opcode)
        {
            return opcode == opcode_t::fixed_contains   ? array_method_t::contains
                   : opcode == opcode_t::fixed_index_of ? array_method_t::index_of
                   : opcode == opcode_t::fixed_reversed ? array_method_t::reversed
                   : opcode == opcode_t::fixed_swap     ? array_method_t::swap
                   : opcode == opcode_t::fixed_sort_by  ? array_method_t::sort_by
                                                        : array_method_t::sort;
        }

        static bool _is_memory_row(format_t format)
        {
            return format == format_t::frame_load || format == format_t::frame_store || format == format_t::through_load || format == format_t::through_store || format == format_t::address_of ||
                   format == format_t::memory_copy || format == format_t::memory_constant || format == format_t::memory_zero || format == format_t::memory_compare || format == format_t::memory_field ||
                   format == format_t::memory_case || format == format_t::case_load || format == format_t::case_at || format == format_t::case_make || format == format_t::element_at || format == format_t::optional_at || _is_string_row(format) || _is_array_row(format) || _is_fixed_row(format) || format == format_t::whole_method || format == format_t::map_at ||
                   format == format_t::map_method || format == format_t::function_make || format == format_t::function_make_captures || format == format_t::interface_make ||
                   format == format_t::interface_make_scalar;
        }

        // An index's value type in a memory row's list: any integer type, one of them, as a class reads it
        // (plans/005-data 06 R8: an index is compared in full in its own type). A slice's bounds are one too (R24). A
        // type set holds bits, and every 64-bit value is canonical for int64 and uint64 alike, so no set tells a
        // slice's unsigned flag right or wrong: the flag decides only whether an all-ones `last` with `..=` traps,
        // which the runs of programs hold, never a memory access.
        constexpr uint8_t _ANY_INTEGER = 0xFF;

        static bool _within_an_integer(type_set_t set)
        {
            static const type_t INTEGERS[] = {type_t::int8, type_t::int16, type_t::int32, type_t::int64, type_t::uint8, type_t::uint16, type_t::uint32, type_t::uint64};
            for (type_t type : INTEGERS)
            {
                if (set_within(set, type))
                {
                    return true;
                }
            }
            return false;
        }

        // A memory row's reads (plans/005-data 01 R17), in this order: each reference a reference, and each value a
        // value (reference_read); each reference's slot of the record the instruction names, or of a struct that begins
        // with it where `_serve` says so (plans/008-speed 06 W9), or with a field of its
        // type at its offset, or a string row's a string's (reference_record); a reference written through mutable
        // (reference_mutable), a move's source too; then each value within its type (operand_type).
        // An array method's element (005/06-2c): its array register's target's element type word, or UINT32_MAX when it
        // holds no reference to an array; for a fixed array's row, the record it names.
        static uint32_t _method_element(const _verifier_t *verifier, const _function_record_t &record, const instruction_t &instruction, const _state_t *frame)
        {
            if (opcode_info(instruction.opcode).format == format_t::fixed_method)
            {
                uint32_t named = record_of(instruction);
                return named < verifier->record_count && _is_fixed(verifier, named) ? _fields_of(verifier, named).data[0] : UINT32_MAX;
            }
            array_method_t method = array_method_of(instruction);
            bool in_b = method != array_method_t::clear && method != array_method_t::sort && method != array_method_t::swap && method != array_method_t::sort_by;
            _state_t state = frame[in_b ? instruction.b : instruction.a];
            if (!_is_reference(state))
            {
                return UINT32_MAX;
            }
            uint32_t held = _target_record(verifier, record, state);
            return held < verifier->record_count && _is_array(verifier, held) ? _fields_of(verifier, held).data[0] : UINT32_MAX;
        }

        // Whether `sort` orders an element (11): a scalar but `bool`, or a string's record.
        static bool _sorts(const _verifier_t *verifier, uint32_t element)
        {
            return element < TYPE_COUNT ? element != static_cast<uint32_t>(type_t::boolean) : element != UINT32_MAX && element - RECORD_BASE < verifier->record_count && _is_string(verifier, element - RECORD_BASE);
        }

        // What a map row's reference holds (005/07): its map's record, a slot of a key's or a value's record, a `?V` of
        // its value, or an array of its keys or its values.
        enum class _map_place_t : uint8_t
        {
            record,
            optional_of,
            array_of,
        };

        struct _map_expected_t
        {
            _map_place_t place;
            uint32_t type; // the record, or the type word the optional or the array holds
        };

        // A map row's key or value, `type` its type word, in register `operand`: a record's slot, a reference read, or
        // a scalar's register of its type.
        static void _map_part_read(uint32_t type, uint8_t operand, uint8_t *references, _map_expected_t *expected, uint32_t *reference_count, uint8_t *values, uint8_t *value_types, uint32_t *value_count)
        {
            if (type >= RECORD_BASE)
            {
                expected[*reference_count] = {.place = _map_place_t::record, .type = type - RECORD_BASE};
                references[(*reference_count)++] = operand;
                return;
            }
            values[*value_count] = operand;
            value_types[(*value_count)++] = static_cast<uint8_t>(type);
        }

        // A map row's reads in its operands' order: the slot written whole or the map written first, then the map
        // read, then the key, then the value; a position an int32. The record is a map's (the row's own check).
        static void _map_reads(const _verifier_t *verifier, const instruction_t &instruction, uint8_t *references, _map_expected_t *expected, uint32_t *reference_count, uint8_t *values, uint8_t *value_types, uint32_t *value_count)
        {
            uint32_t named = record_of(instruction);
            core::view_t<const uint32_t> parts = _fields_of(verifier, named);
            uint32_t key = parts.data[0];
            uint32_t value = parts.data[1];
            const _map_expected_t map = {.place = _map_place_t::record, .type = named};
            opcode_t opcode = instruction.opcode;
            switch (opcode)
            {
            case opcode_t::map_lookup:
            case opcode_t::map_remove:
                expected[*reference_count] = {.place = _map_place_t::optional_of, .type = value};
                references[(*reference_count)++] = instruction.a;
                expected[*reference_count] = map;
                references[(*reference_count)++] = instruction.b;
                _map_part_read(key, instruction.c, references, expected, reference_count, values, value_types, value_count);
                return;
            case opcode_t::map_insert:
                expected[*reference_count] = map;
                references[(*reference_count)++] = instruction.a;
                _map_part_read(key, instruction.b, references, expected, reference_count, values, value_types, value_count);
                _map_part_read(value, instruction.c, references, expected, reference_count, values, value_types, value_count);
                return;
            case opcode_t::map_contains:
            case opcode_t::map_find:
                expected[*reference_count] = map;
                references[(*reference_count)++] = instruction.b;
                _map_part_read(key, instruction.c, references, expected, reference_count, values, value_types, value_count);
                return;
            case opcode_t::map_clear:
            case opcode_t::map_own:
                expected[*reference_count] = map;
                references[(*reference_count)++] = instruction.a;
                return;
            case opcode_t::map_value_store:
                // Its map, a live position, an int32, and a scalar value of its value's type (R7).
                expected[*reference_count] = map;
                references[(*reference_count)++] = instruction.a;
                values[*value_count] = instruction.b;
                value_types[(*value_count)++] = static_cast<uint8_t>(type_t::int32);
                _map_part_read(value, instruction.c, references, expected, reference_count, values, value_types, value_count);
                return;
            case opcode_t::map_length:
                expected[*reference_count] = map;
                references[(*reference_count)++] = instruction.b;
                return;
            case opcode_t::map_keys:
            case opcode_t::map_values:
                expected[*reference_count] = {.place = _map_place_t::array_of, .type = opcode == opcode_t::map_keys ? key : value};
                references[(*reference_count)++] = instruction.a;
                expected[*reference_count] = map;
                references[(*reference_count)++] = instruction.b;
                return;
            case opcode_t::map_key_at_record:
            case opcode_t::map_value_at_record:
                expected[*reference_count] = {.place = _map_place_t::record, .type = (opcode == opcode_t::map_key_at_record ? key : value) - RECORD_BASE};
                references[(*reference_count)++] = instruction.a;
                break;
            default: // map_next, map_key_at, map_value_at: a written, a register
                break;
            }
            expected[*reference_count] = map;
            references[(*reference_count)++] = instruction.b;
            values[*value_count] = instruction.c;
            value_types[(*value_count)++] = static_cast<uint8_t>(type_t::int32);
        }

        // Whether the function at `function` is of `signature`, and takes `captures` (a struct record, or NO_RECORD for
        // none) as its last parameter (006/01 R1, R5): its parameters, modes, results and write-backs the signature's,
        // its address parameters' slots past its memory slots the signature's, then its captures slot alone. So a value
        // made of it is called with the arguments its signature checks, and with the captures its body reads.
        static bool _makes_fit(const _verifier_t *verifier, uint32_t function, uint32_t signature, uint32_t captures)
        {
            const _function_record_t &made = verifier->records[function];
            const uint32_t *entry = verifier->signatures + _SIGNATURE_WORDS * signature;
            uint32_t parameters = entry[1];
            uint32_t extra = captures == NO_RECORD ? 0 : 1;
            if (made.parameter_count != parameters + extra || made.result_count != entry[2] || made.write_back_count != entry[3])
            {
                return false;
            }
            for (uint32_t at = 0; at < parameters; at++)
            {
                if (verifier->types[made.types_first + at] != verifier->types[entry[0] + at] || verifier->modes[made.modes_first + at] != verifier->modes[entry[4] + at])
                {
                    return false;
                }
            }
            for (uint32_t at = 0; at < entry[2]; at++)
            {
                if (verifier->types[made.types_first + made.parameter_count + at] != verifier->types[entry[0] + parameters + at])
                {
                    return false;
                }
            }
            uint32_t addresses = 0;
            for (uint32_t at = 0; at < parameters; at++)
            {
                addresses += verifier->types[entry[0] + at] == static_cast<uint8_t>(type_t::address) ? 1 : 0;
            }
            uint32_t memory = _memory_slot_count(verifier, made);
            if (made.slots_count != memory + addresses + extra)
            {
                return false;
            }
            for (uint32_t at = 0; at < addresses; at++)
            {
                const slot_t &own = verifier->slots[made.slots_first + memory + at];
                const slot_t &taken = verifier->signature_slots[entry[5] + at];
                if (own.kind != taken.kind || own.record != taken.record || own.place != taken.place)
                {
                    return false;
                }
            }
            return extra == 0 || (verifier->slots[made.slots_first + memory + addresses].kind == slot_kind_t::captures && verifier->slots[made.slots_first + memory + addresses].record == captures);
        }

        // ---- the method tables (plans/006-abstraction 02 R3, R4, R5) ---------------------------------------------

        // Whether the function at `function` is the member `member` (a member word) of a table for the value its
        // receiver slot's record lays out, `receiver`: the held value's address first, by `&` or, for a `mutable`
        // member, `&mutable`, its slot the first past its memory slots, a parameter's at place 0 of `receiver`; then
        // the member's signature's parameters, modes, results and write-backs, its address parameters' slots one place
        // on; and no captures. So a member call passes the receiver and the arguments its signature checks.
        static bool _entry_fits(const _verifier_t *verifier, uint32_t function, uint32_t member, uint32_t receiver)
        {
            const _function_record_t &made = verifier->records[function];
            const uint32_t *entry = verifier->signatures + _SIGNATURE_WORDS * (member & ~MEMBER_MUTABLE);
            uint32_t parameters = entry[1];
            parameter_mode_t taken = (member & MEMBER_MUTABLE) ? parameter_mode_t::mutable_reference : parameter_mode_t::reference;
            if (made.parameter_count != parameters + 1 || made.result_count != entry[2] || made.write_back_count != entry[3] || verifier->types[made.types_first] != static_cast<uint8_t>(type_t::address) ||
                verifier->modes[made.modes_first] != static_cast<uint8_t>(taken))
            {
                return false;
            }
            for (uint32_t at = 0; at < parameters; at++)
            {
                if (verifier->types[made.types_first + 1 + at] != verifier->types[entry[0] + at] || verifier->modes[made.modes_first + 1 + at] != verifier->modes[entry[4] + at])
                {
                    return false;
                }
            }
            for (uint32_t at = 0; at < entry[2]; at++)
            {
                if (verifier->types[made.types_first + made.parameter_count + at] != verifier->types[entry[0] + parameters + at])
                {
                    return false;
                }
            }
            uint32_t addresses = 0;
            for (uint32_t at = 0; at < parameters; at++)
            {
                addresses += verifier->types[entry[0] + at] == static_cast<uint8_t>(type_t::address) ? 1 : 0;
            }
            uint32_t memory = _memory_slot_count(verifier, made);
            const slot_t &own = verifier->slots[made.slots_first + memory];
            if (made.slots_count != memory + 1 + addresses || own.kind != slot_kind_t::parameter || own.place != 0 || own.record != receiver)
            {
                return false;
            }
            for (uint32_t at = 0; at < addresses; at++)
            {
                const slot_t &mine = verifier->slots[made.slots_first + memory + 1 + at];
                const slot_t &wanted = verifier->signature_slots[entry[5] + at];
                uint32_t place = wanted.kind == slot_kind_t::parameter ? wanted.place + 1 : wanted.place;
                if (mine.kind != wanted.kind || mine.record != wanted.record || mine.place != place)
                {
                    return false;
                }
            }
            return true;
        }

        // Each method table (R3): its interface's record, a type an interface value may hold, a scalar or a record
        // that is neither a view nor an interface's, its functions where the previous table's ended, one a member, and
        // each the member's (`_entry_fits`) for the held value: a record's own, or a scalar's in a struct record of it
        // alone, which a made function that takes its receiver by value is given (R5). The functions hold every
        // table's and nothing more.
        static bool _check_method_tables(_verifier_t *verifier)
        {
            uint64_t functions = verifier->from.table_functions;
            for (uint32_t index = verifier->from.method_tables; index < verifier->method_table_count; index++)
            {
                const uint32_t *entry = verifier->method_tables + _METHOD_TABLE_WORDS * index;
                uint32_t interface_record = entry[0];
                uint32_t held = entry[1];
                bool scalar = held < TYPE_COUNT && held != static_cast<uint32_t>(type_t::address);
                bool record = held >= RECORD_BASE && held - RECORD_BASE < verifier->record_count && !_is_view(verifier, held - RECORD_BASE) && !_is_interface(verifier, held - RECORD_BASE);
                if (interface_record >= verifier->record_count || !_is_interface(verifier, interface_record) || !(scalar || record))
                {
                    return _rejected(verifier, rule_t::method_table, NO_FUNCTION, NO_OFFSET);
                }
                core::view_t<const uint32_t> members = _fields_of(verifier, interface_record);
                uint64_t first = functions;
                if (!_next_run(entry[2], members.count, &functions, verifier->method_table_function_count))
                {
                    return _rejected(verifier, rule_t::method_table, NO_FUNCTION, NO_OFFSET);
                }
                for (uint32_t member = 0; member < members.count; member++)
                {
                    uint32_t function = verifier->method_table_functions[first + member];
                    if (function >= verifier->header->function_count)
                    {
                        return _rejected(verifier, rule_t::method_table_function, NO_FUNCTION, NO_OFFSET);
                    }
                    const _function_record_t &made = verifier->records[function];
                    uint32_t memory = _memory_slot_count(verifier, made);
                    uint32_t receiver = made.slots_count > memory ? verifier->slots[made.slots_first + memory].record : NO_RECORD;
                    bool wraps = scalar && receiver < verifier->record_count && verifier->record_words[_RECORD_WORDS * receiver + 2] == static_cast<uint32_t>(record_kind_t::structure) &&
                                 _fields_of(verifier, receiver).count == 1 && _fields_of(verifier, receiver).data[0] == held;
                    if (!(record ? receiver == held - RECORD_BASE : wraps) || !_entry_fits(verifier, function, members.data[member], receiver))
                    {
                        return _rejected(verifier, rule_t::method_table_function, function, NO_OFFSET);
                    }
                }
            }
            if (functions != verifier->method_table_function_count)
            {
                return _rejected(verifier, rule_t::method_table, NO_FUNCTION, NO_OFFSET);
            }
            verifier->resume.method_tables = verifier->method_table_count;
            verifier->resume.table_functions = functions;
            return true;
        }

        static bool _check_memory_reads(_verifier_t *verifier, uint32_t index, uint32_t at, const instruction_t &instruction, const _state_t *frame)
        {
            const _function_record_t &record = verifier->records[index];
            format_t format = opcode_info(instruction.opcode).format;
            // The registers read as references, the one written through first, and the values read, a store's or a
            // string row's offsets, each with its type.
            uint8_t references[3] = {};
            uint32_t reference_count = 0;
            uint8_t values[3] = {};
            uint8_t value_types[3] = {};
            uint32_t value_count = 0;
            int32_t index_register = -1; // an array row's index, of any integer type (plans/005-data 06 R8)
            _map_expected_t map_expected[3] = {};
            switch (format)
            {
            case format_t::map_at:
            case format_t::map_method:
                _map_reads(verifier, instruction, references, map_expected, &reference_count, values, value_types, &value_count);
                break;
            case format_t::frame_store:
                values[value_count] = instruction.a;
                value_types[value_count++] = instruction.b;
                break;
            case format_t::through_load:
            case format_t::case_load:
            case format_t::case_at:
                references[reference_count++] = instruction.b;
                break;
            case format_t::case_make:
                // Its payload's scalar, of the type that its enum's case has.
                references[reference_count++] = instruction.a;
                values[value_count] = instruction.b;
                value_types[value_count++] = static_cast<uint8_t>(_is_reference(frame[instruction.a]) ? _scalar_payload(verifier, _target_record(verifier, record, frame[instruction.a]), instruction.word & 0xFF) : TYPE_COUNT);
                break;
            case format_t::through_store:
                references[reference_count++] = instruction.b;
                values[value_count] = instruction.a;
                value_types[value_count++] = instruction.c;
                break;
            case format_t::memory_copy:
            case format_t::memory_case:
            case format_t::string_pair:
                references[reference_count++] = instruction.a;
                references[reference_count++] = instruction.b;
                break;
            case format_t::memory_zero:
            case format_t::memory_constant:
            case format_t::function_make:
                references[reference_count++] = instruction.a;
                break;
            case format_t::function_make_captures:
            case format_t::interface_make:
                references[reference_count++] = instruction.a;
                references[reference_count++] = instruction.b;
                break;
            case format_t::interface_make_scalar:
                // Its held scalar, of the method table's held type (006/02 R2); a table named past the block's is
                // refused before (make_table).
                references[reference_count++] = instruction.a;
                values[value_count] = instruction.b;
                value_types[value_count++] = static_cast<uint8_t>(verifier->method_tables[_METHOD_TABLE_WORDS * instruction.word + 1]);
                break;
            case format_t::memory_compare:
            case format_t::string_compare:
                references[reference_count++] = instruction.b;
                references[reference_count++] = instruction.c;
                break;
            case format_t::memory_field:
            case format_t::string_measure:
            case format_t::trap_message:
                references[reference_count++] = instruction.b;
                break;
            case format_t::string_join:
                references[reference_count++] = instruction.a;
                references[reference_count++] = instruction.b;
                references[reference_count++] = instruction.c;
                break;
            case format_t::string_at:
                references[reference_count++] = instruction.b;
                values[value_count] = instruction.c;
                value_types[value_count++] = static_cast<uint8_t>(type_t::int32);
                break;
            case format_t::string_slice:
                references[reference_count++] = instruction.a;
                references[reference_count++] = instruction.b;
                values[value_count] = slice_first(instruction);
                value_types[value_count++] = _ANY_INTEGER;
                values[value_count] = slice_last(instruction);
                value_types[value_count++] = _ANY_INTEGER;
                break;
            case format_t::string_call:
            {
                // `text`: the string it appends to, then its value, a reference to a record or a scalar's register; a
                // search its two strings; `find` and `trim` the slot they write, then theirs.
                // A `strings` function the slot it writes and its sources, `repeat`'s count and a padding's width and
                // fill an `int32`'s register each (005-data 10 R5).
                built_in_t built_in = built_in_of(instruction);
                if (!built_in_writes(built_in))
                {
                    references[reference_count++] = instruction.a;
                }
                if (built_in != built_in_t::text)
                {
                    references[reference_count++] = instruction.b;
                    if (built_in_third_is_reference(built_in))
                    {
                        references[reference_count++] = built_in_third(instruction);
                    }
                    else if (built_in_registers(built_in) >= 1)
                    {
                        values[value_count] = built_in_third(instruction);
                        value_types[value_count++] = static_cast<uint8_t>(type_t::int32);
                    }
                    if (built_in_registers(built_in) == 2)
                    {
                        values[value_count] = built_in_fourth(instruction);
                        value_types[value_count++] = static_cast<uint8_t>(type_t::int32);
                    }
                    break;
                }
                uint32_t type = _text_value_type(verifier, instruction);
                if (type >= RECORD_BASE)
                {
                    references[reference_count++] = instruction.b;
                }
                else
                {
                    values[value_count] = instruction.b;
                    value_types[value_count++] = static_cast<uint8_t>(type);
                }
                break;
            }
            // Arrays (plans/005-data 06): the array's reference first, the one a write goes through, then an
            // element's slot; an element's value of the type the row names, an index of any integer type, a slice's
            // bounds int32s.
            case format_t::array_measure:
                references[reference_count++] = instruction.b;
                break;
            case format_t::round_array: // and its counter
                references[reference_count++] = instruction.b;
                values[value_count] = instruction.a;
                value_types[value_count++] = static_cast<uint8_t>(type_t::int32);
                break;
            case format_t::array_at:
                references[reference_count++] = instruction.b;
                index_register = instruction.c;
                break;
            case format_t::array_put:
                references[reference_count++] = instruction.b;
                values[value_count] = instruction.a;
                value_types[value_count++] = element_type_of(instruction);
                index_register = instruction.c;
                break;
            case format_t::array_push:
                references[reference_count++] = instruction.a;
                values[value_count] = instruction.b;
                value_types[value_count++] = element_type_of(instruction);
                break;
            case format_t::array_pop:
                references[reference_count++] = instruction.b;
                break;
            case format_t::array_slice:
                references[reference_count++] = instruction.a;
                references[reference_count++] = instruction.b;
                values[value_count] = slice_first(instruction);
                value_types[value_count++] = _ANY_INTEGER;
                values[value_count] = slice_last(instruction);
                value_types[value_count++] = _ANY_INTEGER;
                break;
            case format_t::array_record_at:
                references[reference_count++] = instruction.a;
                references[reference_count++] = instruction.b;
                index_register = instruction.c;
                break;
            case format_t::array_record_put:
                references[reference_count++] = instruction.b;
                references[reference_count++] = instruction.a;
                index_register = instruction.c;
                break;
            case format_t::array_record_push:
                references[reference_count++] = instruction.a;
                references[reference_count++] = instruction.b;
                break;
            case format_t::array_record_pop:
                references[reference_count++] = instruction.b;
                references[reference_count++] = instruction.a;
                break;
            case format_t::array_split:
                references[reference_count++] = instruction.a;
                references[reference_count++] = instruction.b;
                references[reference_count++] = instruction.c;
                break;
            // Fixed arrays (005/06 R2): as the array rows, the one written first; fill's array, then its element.
            case format_t::fixed_at:
                references[reference_count++] = instruction.b;
                index_register = instruction.c;
                break;
            case format_t::fixed_put:
                references[reference_count++] = instruction.b;
                values[value_count] = instruction.a;
                value_types[value_count++] = element_type_of(instruction);
                index_register = instruction.c;
                break;
            case format_t::fixed_record_at:
                references[reference_count++] = instruction.a;
                references[reference_count++] = instruction.b;
                index_register = instruction.c;
                break;
            case format_t::element_at:
                // Its array's, fixed array's or map's reference, and an index or a position (06 R4, 07 R7); `a` is
                // written, a reference.
                references[reference_count++] = instruction.b;
                index_register = instruction.c;
                break;
            case format_t::optional_at: // its optional's reference; `a` is written, a reference
                references[reference_count++] = instruction.b;
                break;
            case format_t::fixed_record_put:
                references[reference_count++] = instruction.b;
                references[reference_count++] = instruction.a;
                index_register = instruction.c;
                break;
            case format_t::fixed_fill:
                references[reference_count++] = instruction.a;
                values[value_count] = instruction.b;
                value_types[value_count++] = element_type_of(instruction);
                break;
            case format_t::fixed_record_fill:
                references[reference_count++] = instruction.a;
                references[reference_count++] = instruction.b;
                break;
            case format_t::fixed_slice:
                references[reference_count++] = instruction.a;
                references[reference_count++] = instruction.b;
                values[value_count] = instruction.c;
                value_types[value_count++] = _ANY_INTEGER;
                values[value_count] = fixed_slice_end(instruction);
                value_types[value_count++] = _ANY_INTEGER;
                break;
            // 09's other methods (005/06-2c): the array, or the slot written whole, first; a record element's value a
            // slot, a scalar's a register of its type; an index or a count of any integer type.
            case format_t::array_call:
            case format_t::fixed_method:
            {
                bool fixed = format == format_t::fixed_method;
                uint32_t element = _method_element(verifier, record, instruction, frame);
                bool slot = element != UINT32_MAX && element >= RECORD_BASE;
                uint8_t scalar = element < TYPE_COUNT ? static_cast<uint8_t>(element) : static_cast<uint8_t>(TYPE_COUNT);
                array_method_t method = array_method_t::sort;
                if (fixed)
                {
                    method = _fixed_method(instruction.opcode);
                }
                else
                {
                    method = array_method_of(instruction);
                }
                uint8_t third = fixed ? instruction.c : array_method_third(instruction);
                switch (method)
                {
                case array_method_t::last:
                case array_method_t::reversed:
                    references[reference_count++] = instruction.a;
                    references[reference_count++] = instruction.b;
                    break;
                case array_method_t::remove:
                    references[reference_count++] = instruction.b;
                    index_register = third;
                    break;
                case array_method_t::remove_record:
                    references[reference_count++] = instruction.b;
                    references[reference_count++] = instruction.a;
                    index_register = third;
                    break;
                case array_method_t::contains:
                case array_method_t::index_of:
                    if (method == array_method_t::index_of)
                    {
                        references[reference_count++] = instruction.a;
                    }
                    references[reference_count++] = instruction.b;
                    if (slot)
                    {
                        references[reference_count++] = third;
                    }
                    else
                    {
                        values[value_count] = third;
                        value_types[value_count++] = scalar;
                    }
                    break;
                case array_method_t::swap:
                    references[reference_count++] = instruction.a;
                    values[value_count] = instruction.b;
                    value_types[value_count++] = _ANY_INTEGER;
                    values[value_count] = third;
                    value_types[value_count++] = _ANY_INTEGER;
                    break;
                case array_method_t::sort_by:
                    // The array sorted, then its keys' array (006/01 R13).
                    references[reference_count++] = instruction.a;
                    references[reference_count++] = instruction.b;
                    break;
                default: // clear, sort
                    references[reference_count++] = instruction.a;
                    break;
                }
                break;
            }
            // Over a whole array, fixed array or span (plans/008-speed 06 V7): the slot written whole or the collection
            // filled first, then the collection read, a record's slot, or a scalar's register of the row's type.
            case format_t::whole_method:
                if (instruction.opcode != opcode_t::whole_sum)
                {
                    references[reference_count++] = instruction.a;
                }
                if (instruction.opcode == opcode_t::whole_fill)
                {
                    values[value_count] = instruction.b;
                    value_types[value_count++] = element_type_of(instruction);
                }
                else
                {
                    references[reference_count++] = instruction.b;
                }
                break;
            // `insert` and `reserve` (005/06-2c): the array first; a record's value its slot, a scalar's a register of
            // the row's type; `insert`'s index and `reserve`'s count of any integer type.
            case format_t::array_insert:
                references[reference_count++] = instruction.a;
                if (instruction.opcode == opcode_t::array_insert_record)
                {
                    references[reference_count++] = instruction.b;
                }
                else
                {
                    values[value_count] = instruction.b;
                    value_types[value_count++] = static_cast<uint8_t>(grown_element_of(instruction));
                }
                index_register = instruction.c;
                break;
            case format_t::array_reserve:
                references[reference_count++] = instruction.a;
                values[value_count] = instruction.b;
                value_types[value_count++] = _ANY_INTEGER;
                break;
            default:
                break;
            }
            if (index_register >= 0)
            {
                values[value_count] = static_cast<uint8_t>(index_register);
                value_types[value_count++] = _ANY_INTEGER;
            }
            for (uint32_t reference = 0; reference < reference_count; reference++)
            {
                if (!_is_reference(frame[references[reference]]))
                {
                    return _rejected(verifier, rule_t::reference_read, index, at);
                }
            }
            // An address_field's offset begins a record field of its reference's record, and its target has room
            // (R22a); it writes through nothing.
            if (format == format_t::memory_field)
            {
                bool full = false;
                bool within = false;
                if (_field_target(verifier, index, frame[instruction.b], instruction.word, &full, &within) == UINT32_MAX)
                {
                    return !verifier->refused && _rejected(verifier, full ? rule_t::reference_targets : rule_t::field_offset, index, at);
                }
                return true;
            }
            for (uint32_t value = 0; value < value_count; value++)
            {
                if (_is_reference(frame[values[value]]))
                {
                    return _rejected(verifier, rule_t::reference_read, index, at);
                }
            }
            bool span_row = _is_span_row(instruction.opcode);
            for (uint32_t reference = 0; reference < reference_count; reference++)
            {
                uint32_t held = _target_record(verifier, record, frame[references[reference]]);
                // A span's record is a span's slot's alone, a frame's or a parameter's, or a scalar element's of a span
                // (`_written`), which only a load or a store through it reads (07 R23, R28).
                bool span_element = _is_span(verifier, held) && _is_field_target(record, frame[references[reference]]);
                bool fits = false;
                switch (format)
                {
                case format_t::string_measure:
                case format_t::string_slice:
                    // A span's length of its span; a slice made into a span's memory slot from a span of its record
                    // (R28).
                    fits = !span_row                                   ? _is_string(verifier, held)
                           : format == format_t::string_measure || reference == 1 ? _is_span(verifier, held) && held == _target_record(verifier, record, frame[references[0]])
                                                                       : _is_span(verifier, held) && _target_of(frame[references[0]]) < _memory_slot_count(verifier, record);
                    break;
                case format_t::string_pair:
                case format_t::string_join:
                case format_t::string_compare:
                case format_t::string_at:
                case format_t::trap_message:
                    fits = _is_string(verifier, held);
                    break;
                case format_t::string_call:
                {
                    // `find`'s first a `?int32`'s, `text`'s second its form's record, `join`'s second a []string's,
                    // `from_bytes`' a `?string`'s and a []uint8's, `to_bytes`' a []uint8's and a string's, a parser's
                    // first a `?T`'s of its `T` (10-2), and every other a string's (005-data 10 R5).
                    built_in_t built_in = built_in_of(instruction);
                    if (built_in == built_in_t::find && reference == 0)
                    {
                        fits = _is_int32_optional(verifier, held);
                    }
                    else if ((built_in == built_in_t::parse_int || built_in == built_in_t::parse_float) && reference == 0)
                    {
                        fits = _is_scalar_optional(verifier, held, built_in_type_of(instruction));
                    }
                    else if (built_in == built_in_t::join && reference == 1)
                    {
                        fits = _is_string_array(verifier, held);
                    }
                    else if (built_in == built_in_t::from_bytes)
                    {
                        fits = reference == 0 ? _is_string_optional(verifier, held) : _is_array_of(verifier, held, static_cast<uint32_t>(type_t::uint8));
                    }
                    else if (built_in == built_in_t::to_bytes)
                    {
                        fits = reference == 0 ? _is_array_of(verifier, held, static_cast<uint32_t>(type_t::uint8)) : _is_string(verifier, held);
                    }
                    else if (built_in == built_in_t::text && reference == 1)
                    {
                        fits = held + RECORD_BASE == _text_value_type(verifier, instruction);
                    }
                    else
                    {
                        fits = _is_string(verifier, held);
                    }
                    break;
                }
                case format_t::case_load:
                {
                    // The enum there, a payload of the case, and a field of it that the row's type is.
                    const case_load_t loads = case_load_of(instruction.word);
                    const uint32_t enumeration = _enumeration_at(verifier, held, loads.place);
                    const uint32_t payload = enumeration != UINT32_MAX ? _payload_of(verifier, enumeration, loads.which) : UINT32_MAX;
                    fits = payload != UINT32_MAX && loads.field >= _offset_of(verifier, enumeration, loads.which) && _field_at(verifier, payload, loads.field - _offset_of(verifier, enumeration, loads.which), instruction.c, false);
                    break;
                }
                case format_t::case_at:
                    fits = held == verifier->payload_enumerations.data[record_of(instruction)];
                    break;
                case format_t::case_make:
                {
                    const uint32_t which = instruction.word & 0xFF;
                    const uint32_t scalar = _scalar_payload(verifier, held, which);
                    const bool counts = scalar < TYPE_COUNT && verifier->counted.data[held] != 0;
                    fits = scalar < TYPE_COUNT && instruction.c == case_make_layout(_is_optional(verifier, held) ? 0 : static_cast<uint32_t>(_offset_of(verifier, held, which)), static_cast<type_t>(scalar), counts) &&
                           instruction.word >> 8 == (counts ? held : static_cast<uint32_t>(verifier->layouts.data[held].size));
                    break;
                }
                case format_t::through_load:
                case format_t::through_store:
                    // A span's scalar element at 0 of its own type (R28); a span's slot is no scalar's.
                    fits = span_element ? instruction.word == 0 && instruction.c == _fields_of(verifier, held).data[0] : _field_at(verifier, held, instruction.word, instruction.c, format == format_t::through_store);
                    break;
                // An array row's array of its element's type; a record row's element slot of its record; split's
                // []string and its two strings.
                case format_t::array_measure:
                case format_t::round_array:
                    fits = _is_array(verifier, held);
                    break;
                case format_t::array_at:
                case format_t::array_put:
                case format_t::array_push:
                case format_t::array_pop:
                    fits = element_type_of(instruction) < TYPE_COUNT && _is_array_of(verifier, held, element_type_of(instruction));
                    break;
                case format_t::array_slice:
                    fits = _is_array(verifier, held) && held == _target_record(verifier, record, frame[references[0]]);
                    break;
                case format_t::array_record_at:
                case format_t::array_record_put:
                case format_t::array_record_push:
                case format_t::array_record_pop:
                {
                    // The array is the second reference of at's list (its element's slot, written, first) and the
                    // first of put's, push's and pop's; the other is the element's slot.
                    bool array_here = format == format_t::array_record_at ? reference == 1 : reference == 0;
                    fits = record_of(instruction) < verifier->record_count && (array_here ? _is_array_of(verifier, held, RECORD_BASE + record_of(instruction)) : held == record_of(instruction));
                    break;
                }
                // A fixed row's array the record it names, of the element's type it names or of a record; a record
                // row's element slot of that record (005/06 R2): the array is the second reference of at's list and the
                // first of put's and fill's.
                case format_t::fixed_at:
                case format_t::fixed_put:
                case format_t::fixed_fill:
                    fits = element_type_of(instruction) < TYPE_COUNT && _is_fixed_of(verifier, held, record_of(instruction), element_type_of(instruction));
                    break;
                case format_t::element_at:
                {
                    // An array row's array of the record it names, or a fixed one's fixed array of that record, whose
                    // element is a record (06 R4).
                    uint32_t named = record_of(instruction);
                    bool fixed = instruction.opcode == opcode_t::fixed_element || instruction.opcode == opcode_t::fixed_element_mutable;
                    // A map row's map of the record it names, whose value is a record (07 R7); a span row's span of the
                    // record it names, its element a scalar or a record (R23, R28).
                    bool map = instruction.opcode == opcode_t::map_value_element || instruction.opcode == opcode_t::map_value_element_mutable;
                    fits = fixed      ? named < verifier->record_count && held == named && _is_fixed(verifier, named) && _fields_of(verifier, named).data[0] >= RECORD_BASE
                           : map      ? named < verifier->record_count && held == named && _is_map(verifier, named) && _fields_of(verifier, named).data[1] >= RECORD_BASE
                           : span_row ? named < verifier->record_count && held == named && _is_span(verifier, named)
                                      : _is_array_of(verifier, held, RECORD_BASE + named);
                    break;
                }
                case format_t::optional_at:
                    fits = record_of(instruction) == held; // the optional it names, whose value is a record (record_index)
                    break;
                case format_t::fixed_record_at:
                case format_t::fixed_record_put:
                case format_t::fixed_record_fill:
                {
                    uint32_t named = record_of(instruction);
                    bool fixed_record = named < verifier->record_count && _is_fixed(verifier, named) && _fields_of(verifier, named).data[0] >= RECORD_BASE;
                    bool array_here = format == format_t::fixed_record_at ? reference == 1 : reference == 0;
                    fits = fixed_record && (array_here ? held == named : held == _fields_of(verifier, named).data[0] - RECORD_BASE);
                    break;
                }
                case format_t::array_call:
                case format_t::fixed_method:
                {
                    // Each reference by its method (005/06-2c): the array an array, or the fixed array the row names; a
                    // record element's slot of its record; `last`'s an optional of the element, `index_of`'s a
                    // `?int32`, `reversed`'s destination its source's record; `sort`'s element ordered, a scalar
                    // `remove`'s the type it names.
                    bool fixed = format == format_t::fixed_method;
                    uint32_t element = _method_element(verifier, record, instruction, frame);
                    uint32_t named = record_of(instruction);
                    bool collection = element != UINT32_MAX && (fixed ? held == named : _is_array(verifier, held));
                    array_method_t method = fixed ? _fixed_method(instruction.opcode) : array_method_of(instruction);
                    bool element_slot = element != UINT32_MAX && element >= RECORD_BASE && held == element - RECORD_BASE;
                    switch (method)
                    {
                    case array_method_t::last:
                        fits = reference == 0 ? held == array_method_record(instruction) && _is_optional_of(verifier, held, element) : collection;
                        break;
                    case array_method_t::index_of:
                        // Elements an equality may compare (AQ435), as `contains`'s.
                        fits = _equatable(verifier, element) && (reference == 0 ? _is_int32_optional(verifier, held) : (reference == 1 ? collection : element_slot));
                        break;
                    case array_method_t::reversed:
                        fits = reference == 0 ? element != UINT32_MAX && held == _target_record(verifier, record, frame[instruction.b]) : collection;
                        break;
                    case array_method_t::contains:
                        fits = _equatable(verifier, element) && (reference == 0 ? collection : element_slot);
                        break;
                    case array_method_t::remove_record:
                        fits = reference == 0 ? collection : element_slot;
                        break;
                    case array_method_t::remove:
                        fits = collection && element == array_method_type(instruction);
                        break;
                    case array_method_t::sort:
                        fits = collection && _sorts(verifier, element);
                        break;
                    case array_method_t::sort_by:
                        // Any array sorted by an array of keys `sort` orders (006/01 R13), whose length the row
                        // compares to the array's.
                        fits = reference == 0 ? collection : _is_array(verifier, held) && _sorts(verifier, _fields_of(verifier, held).data[0]);
                        break;
                    default: // clear, swap
                        fits = collection;
                        break;
                    }
                    break;
                }
                case format_t::whole_method:
                {
                    // The collection of the record the row names, whose elements the row takes (record_index); a sum's
                    // slot and a fill's value of its element's record, a least's and a greatest's an optional of it.
                    const uint32_t named = record_of(instruction);
                    const uint32_t element = _fields_of(verifier, named).data[0];
                    const bool fills = instruction.opcode == opcode_t::whole_fill || instruction.opcode == opcode_t::whole_fill_record;
                    const bool collection = instruction.opcode == opcode_t::whole_sum || (reference == 0) == fills;
                    const bool optional = instruction.opcode == opcode_t::whole_least || instruction.opcode == opcode_t::whole_greatest;
                    fits = collection ? held == named : optional ? _is_optional_of(verifier, held, element) : held == element - RECORD_BASE;
                    break;
                }
                // `insert`'s and `reserve`'s array of the element the row names, a record's value slot of its record
                // (005/06-2c).
                case format_t::array_insert:
                case format_t::array_reserve:
                {
                    bool scalar = instruction.opcode == opcode_t::array_insert || instruction.opcode == opcode_t::array_reserve;
                    uint32_t element = grown_element_of(instruction);
                    fits = reference == 0 ? _is_array_of(verifier, held, scalar ? element : RECORD_BASE + element) : held == element;
                    break;
                }
                case format_t::map_at:
                case format_t::map_method:
                {
                    const _map_expected_t &expected = map_expected[reference];
                    fits = expected.place == _map_place_t::record      ? held == expected.type
                           : expected.place == _map_place_t::optional_of ? _is_optional_of(verifier, held, expected.type)
                                                                         : _is_array_of(verifier, held, expected.type);
                    break;
                }
                case format_t::fixed_slice:
                {
                    // The `[]T` made first, of the fixed array's element, then the fixed array the row names.
                    uint32_t named = record_of(instruction);
                    bool fixed_record = named < verifier->record_count && _is_fixed(verifier, named);
                    fits = fixed_record && (reference == 0 ? _is_array_of(verifier, held, _fields_of(verifier, named).data[0]) : held == named);
                    break;
                }
                case format_t::array_split:
                    // The pieces' string record the row names, a []string of it, split from two strings.
                    fits = record_of(instruction) < verifier->record_count && _is_string(verifier, record_of(instruction)) && (reference == 0 ? _is_array_of(verifier, held, RECORD_BASE + record_of(instruction)) : _is_string(verifier, held));
                    break;
                case format_t::memory_constant:
                    fits = held == verifier->memory_constants[5 * instruction.word];
                    break;
                case format_t::interface_make:
                case format_t::interface_make_scalar:
                {
                    // An interface slot of the method table's interface, a frame's, a field's or an element's; then the
                    // held record's place, of the table's held type, for `interface_make`, whose table holds a record
                    // (006/02 R2), and which only reads it, so a constant's too (006/05 R16);
                    // `interface_make_scalar`'s table holds a scalar.
                    const uint32_t *table = verifier->method_tables + _METHOD_TABLE_WORDS * instruction.word;
                    bool scalar = format == format_t::interface_make_scalar;
                    fits = reference == 0 ? held == table[0] && (scalar ? table[1] < TYPE_COUNT : table[1] >= RECORD_BASE) : held == table[1] - RECORD_BASE;
                    break;
                }
                case format_t::function_make:
                case format_t::function_make_captures:
                    // A function value's memory slot whole, then its captures' slot whole, a frame's memory slot of a
                    // struct record, neither a constant's (006/01 R1, R5): what the make writes and what it pins.
                    fits = !_is_field_target(record, frame[references[reference]]) && !_is_constant_target(verifier, record, frame[references[reference]]) &&
                           _target_of(frame[references[reference]]) < _memory_slot_count(verifier, record) &&
                           (reference == 0 ? _is_function_value(verifier, held) : verifier->record_words[_RECORD_WORDS * held + 2] == static_cast<uint32_t>(record_kind_t::structure));
                    break;
                case format_t::memory_case:
                {
                    // `make_case` writes the enum from the payload, `unpack_case` the payload from the enum.
                    uint32_t payload = record_of(instruction);
                    bool enumeration_first = instruction.opcode == opcode_t::make_case;
                    fits = held == ((reference == 0) == enumeration_first ? verifier->payload_enumerations.data[payload] : payload);
                    break;
                }
                case format_t::memory_copy:
                {
                    // A span's make (R28): a span's memory slot whole, of the element of the source the row names.
                    uint32_t named = record_of(instruction);
                    fits = !span_row       ? held == named
                           : reference == 1 ? held == named
                                            : _is_span(verifier, held) && _target_of(frame[references[0]]) < _memory_slot_count(verifier, record) && _fields_of(verifier, held).data[0] == _fields_of(verifier, named).data[0];
                    break;
                }
                default:
                    fits = held == record_of(instruction);
                    break;
                }
                if (!fits || (span_element && format != format_t::through_load && format != format_t::through_store))
                {
                    return _rejected(verifier, rule_t::reference_record, index, at);
                }
            }
            // A function value's make names a function of its slot's signature, with one parameter more, its captures,
            // where it makes one with captures, of the captures slot's record (006/01 R1, R5).
            if (format == format_t::function_make || format == format_t::function_make_captures)
            {
                uint32_t captures = format == format_t::function_make_captures ? _target_record(verifier, record, frame[instruction.b]) : NO_RECORD;
                if (!_makes_fit(verifier, instruction.word, _signature_of(verifier, _target_record(verifier, record, frame[instruction.a])), captures))
                {
                    return _rejected(verifier, rule_t::make_signature, index, at);
                }
            }
            // Each reference the row writes through or moves from, by the opcode table's `writes` (plans/005-data 06
            // R41; a move leaves its source zero, 05's R3), is a mutable one; through every other it only reads, so a
            // read-only reference serves it, a program constant's among them. No list here: a row states its own.
            uint8_t written[2] = {};
            uint32_t written_count = written_references(instruction, written);
            for (uint32_t write = 0; write < written_count; write++)
            {
                if (!_is_mutable(frame[written[write]]))
                {
                    return _rejected(verifier, rule_t::reference_mutable, index, at);
                }
            }
            for (uint32_t value = 0; value < value_count; value++)
            {
                bool within = value_types[value] == _ANY_INTEGER ? _within_an_integer(_set_of(frame[values[value]])) : value_types[value] < TYPE_COUNT && set_within(_set_of(frame[values[value]]), static_cast<type_t>(value_types[value]));
                if (!within)
                {
                    return _rejected(verifier, rule_t::operand_type, index, at);
                }
            }
            return true;
        }

        static bool _targets_meet(const _verifier_t *verifier, const _function_record_t &record, uint32_t first, uint32_t second);
        static bool _arguments_meet(_verifier_t *verifier, uint32_t index, const uint32_t *targets, const uint8_t *writable, uint32_t count, bool *overlap);
        static bool _source_meets_destination(const _verifier_t *verifier, const _function_record_t &record, _state_t array, _state_t source);

        // An instruction's reads held to the states the dataflow reached (R17, R25): each read's unset rule first, in
        // its operands' order, then its type rules, a read's set within the type its row reads it as.
        // A record's scalar components, as a vector row reads them (08-2): a vector's own, a `quat`'s four float32s,
        // a matrix's columns' in order; 0 for any other record.
        static uint32_t _components_of(const _verifier_t *verifier, uint32_t record, uint32_t *component)
        {
            core::view_t<const uint32_t> fields = _fields_of(verifier, record);
            *component = static_cast<uint32_t>(type_t::float32);
            if (_is_vector(verifier, record))
            {
                *component = fields.data[0];
                return fields.count;
            }
            if (_is_quaternion(verifier, record))
            {
                return 4;
            }
            return _is_matrix(verifier, record) ? fields.count * fields.count : 0;
        }

        // A product's or a resize's records (15, 08-2, R23): `quaternion_multiply` three `quat`s, `quaternion_rotate`
        // a float32 `vec3`, a `quat` and a `vec3`; `matrix_vector` a float32 vector of n, a matrix of n and a vector of
        // n; `matrix_multiply` three matrices of n; `matrix_resize` a matrix of n and one of the other size; n 4 for a
        // `quat`'s, 3 or 4 for a matrix's.
        static bool _product_records(const _verifier_t *verifier, opcode_t opcode, uint32_t count, const uint32_t *held)
        {
            uint32_t component = 0;
            bool column = _is_vector(verifier, held[0]) && _components_of(verifier, held[0], &component) == count && component == static_cast<uint32_t>(type_t::float32);
            bool same_c = held[2] == held[0];
            switch (opcode)
            {
            case opcode_t::quaternion_multiply:
                return count == 4 && _is_quaternion(verifier, held[0]) && held[1] == held[0] && same_c;
            case opcode_t::quaternion_rotate:
                return count == 4 && _is_vector(verifier, held[0]) && _components_of(verifier, held[0], &component) == 3 && component == static_cast<uint32_t>(type_t::float32) && _is_quaternion(verifier, held[1]) &&
                       same_c;
            case opcode_t::matrix_vector:
                return column && _is_matrix(verifier, held[1]) && _fields_of(verifier, held[1]).count == count && same_c;
            case opcode_t::matrix_multiply:
                return _is_matrix(verifier, held[0]) && _fields_of(verifier, held[0]).count == count && held[1] == held[0] && same_c;
            case opcode_t::matrix_resize:
                return _is_matrix(verifier, held[0]) && _fields_of(verifier, held[0]).count == count && _is_matrix(verifier, held[1]) && _fields_of(verifier, held[1]).count == 7 - count;
            default:
                return false;
            }
        }

        // A vector's row (plans/005-data 08 R12, R23): each address a reference, to a slot of a vector record, the
        // destination's mutable and no program constant's; a row's vectors of its component (float32 for a `vector_`
        // row, int32 for an `ivector_` one; a conversion's source the other) and its count n, 2 to 4; a swizzle's
        // lanes inside its source (a read) or its target (a write, each once), its other vector of their count; a
        // scalar form's `c` a value within the component's type; every bit the row does not read zero. A `quat`'s and
        // a matrix's records in the rows that take them, `+ -`, a scalar's `*` and `/`, `-` and `==`, of 4, 9 or 16
        // components, and a `quat` as a swizzle's lanes, a read's source or a write's target (AQ288); a product's and
        // a resize's by `_product_records` (08-2).
        // 21's `math` on vectors (plans/005-data 09 R6, R17): `vector_math`'s function one the routine has, its sources
        // b, then c and the third byte's d as the function takes them, each it does not take register 0; `vector_dot`,
        // `vector_length` and `vector_distance` a float32 written to `a`, their sources b and c as they take them;
        // `vector_normalize` and `vector_cross` a destination; n 2 to 4, `vector_cross`'s 3, a `quat`'s 4 where the
        // row takes one (`vector_math`'s `mix`, `vector_normalize`, `vector_dot`); every place a reference to a record
        // of float32 components of that count, the destination's mutable and no program constant's.
        static bool _check_vector_math_reads(_verifier_t *verifier, uint32_t index, uint32_t at, const instruction_t &instruction, const _state_t *frame)
        {
            const _function_record_t &record = verifier->records[index];
            opcode_t opcode = instruction.opcode;
            bool math = opcode == opcode_t::vector_math;
            uint32_t function = vector_function_of(instruction);
            uint32_t sources = vector_sources_of(instruction);
            bool uses_c = math ? sources >= 2 : vector_c_of(opcode) == vector_c_t::address;
            bool uses_d = math && sources == 3;
            uint32_t count = vector_count_of(instruction);
            if (math ? function >= core::MATH_FUNCTION_COUNT : function != 0)
            {
                return _rejected(verifier, rule_t::math_code, index, at);
            }
            if ((!uses_c && instruction.c != 0) || (!uses_d && vector_d_of(instruction) != 0) || count < 2 || count > 4 || (opcode == opcode_t::vector_cross && count != 3))
            {
                return _rejected(verifier, rule_t::vector_row, index, at);
            }
            bool writes = vector_writes_a(opcode);
            uint8_t addresses[4] = {};
            uint32_t address_count = 0;
            if (!writes)
            {
                addresses[address_count++] = instruction.a;
            }
            addresses[address_count++] = instruction.b;
            if (uses_c)
            {
                addresses[address_count++] = instruction.c;
            }
            if (uses_d)
            {
                addresses[address_count++] = vector_d_of(instruction);
            }
            bool quaternion_row = (math && function == static_cast<uint32_t>(core::math_function_t::mix)) || opcode == opcode_t::vector_normalize || opcode == opcode_t::vector_dot;
            for (uint32_t which = 0; which < address_count; which++)
            {
                _state_t state = frame[addresses[which]];
                bool destination = !writes && which == 0;
                if (!_is_reference(state) || (destination && (!_is_mutable(state) || _is_constant_target(verifier, record, state))))
                {
                    return _rejected(verifier, rule_t::reference_read, index, at);
                }
                uint32_t held = _target_record(verifier, record, state);
                uint32_t component = 0;
                uint32_t components = _components_of(verifier, held, &component);
                bool kind = _is_vector(verifier, held) || (quaternion_row && _is_quaternion(verifier, held));
                if (!kind || components != count || component != static_cast<uint32_t>(type_t::float32))
                {
                    return _rejected(verifier, rule_t::reference_record, index, at);
                }
            }
            return true;
        }

        // A matrix function's place of `count` float32 components (09-4): 9 a `mat3`, 16 a `mat4`, 4 a `quat`, 3 a
        // `vec3`.
        static bool _matrix_place_record(const _verifier_t *verifier, uint32_t held, uint32_t count)
        {
            uint32_t component = 0;
            uint32_t components = _components_of(verifier, held, &component);
            bool kind = count == 4 ? _is_quaternion(verifier, held) : count == 3 ? _is_vector(verifier, held) : _is_matrix(verifier, held);
            return kind && components == count && component == static_cast<uint32_t>(type_t::float32);
        }

        // 21's matrices' and quaternions' functions (plans/005-data 09-4, R26): the function one the routine has, a
        // determinant's exactly in `matrix_determinant`; n its destination's components, a determinant's its matrix's;
        // its places a (`matrix_math`'s destination, mutable and no program constant's), b and (`slerp`'s) c, each a
        // reference to the record the function takes; the third byte's `d` a float32 value where the function takes
        // one (`quat_axis_angle`'s angle, `slerp`'s t); `c` and `d` register 0 where it takes none.
        static bool _check_matrix_reads(_verifier_t *verifier, uint32_t index, uint32_t at, const instruction_t &instruction, const _state_t *frame)
        {
            const _function_record_t &record = verifier->records[index];
            uint32_t function = vector_function_of(instruction);
            if (function >= core::MATRIX_FUNCTION_COUNT)
            {
                return _rejected(verifier, rule_t::math_code, index, at);
            }
            core::matrix_function_t math = static_cast<core::matrix_function_t>(function);
            bool determinant = core::matrix_result_count(math) == 1;
            if (determinant != (instruction.opcode == opcode_t::matrix_determinant))
            {
                return _rejected(verifier, rule_t::math_code, index, at);
            }
            bool second = core::matrix_second_count(math) != 0;
            bool scalar = core::matrix_takes_scalar(math);
            uint32_t wanted = determinant ? core::matrix_first_count(math) : core::matrix_result_count(math);
            if ((!second && instruction.c != 0) || (!scalar && vector_d_of(instruction) != 0) || vector_count_of(instruction) != wanted)
            {
                return _rejected(verifier, rule_t::vector_row, index, at);
            }
            uint8_t addresses[3] = {};
            uint32_t counts[3] = {};
            uint32_t address_count = 0;
            if (!determinant)
            {
                addresses[address_count] = instruction.a;
                counts[address_count++] = core::matrix_result_count(math);
            }
            addresses[address_count] = instruction.b;
            counts[address_count++] = core::matrix_first_count(math);
            if (second)
            {
                addresses[address_count] = instruction.c;
                counts[address_count++] = core::matrix_second_count(math);
            }
            for (uint32_t which = 0; which < address_count; which++)
            {
                _state_t state = frame[addresses[which]];
                bool destination = !determinant && which == 0;
                if (!_is_reference(state) || (destination && (!_is_mutable(state) || _is_constant_target(verifier, record, state))))
                {
                    return _rejected(verifier, rule_t::reference_read, index, at);
                }
                if (!_matrix_place_record(verifier, _target_record(verifier, record, state), counts[which]))
                {
                    return _rejected(verifier, rule_t::reference_record, index, at);
                }
            }
            uint8_t d = vector_d_of(instruction);
            if (scalar && (_is_reference(frame[d]) || !set_within(_set_of(frame[d]), type_t::float32)))
            {
                return _rejected(verifier, rule_t::operand_type, index, at);
            }
            return true;
        }

        static bool _check_vector_reads(_verifier_t *verifier, uint32_t index, uint32_t at, const instruction_t &instruction, const _state_t *frame)
        {
            if (instruction.opcode == opcode_t::matrix_math || instruction.opcode == opcode_t::matrix_determinant)
            {
                return _check_matrix_reads(verifier, index, at, instruction, frame);
            }
            if (instruction.opcode == opcode_t::vector_math || instruction.opcode == opcode_t::vector_normalize || instruction.opcode == opcode_t::vector_cross ||
                instruction.opcode == opcode_t::vector_dot || instruction.opcode == opcode_t::vector_length || instruction.opcode == opcode_t::vector_distance)
            {
                return _check_vector_math_reads(verifier, index, at, instruction, frame);
            }
            const _function_record_t &record = verifier->records[index];
            opcode_t opcode = instruction.opcode;
            bool equal = opcode == opcode_t::vector_equal;
            bool clamp = opcode == opcode_t::vector_clamp || opcode == opcode_t::ivector_clamp;
            bool swizzle = opcode == opcode_t::swizzle_read || opcode == opcode_t::swizzle_write;
            bool product = opcode == opcode_t::quaternion_multiply || opcode == opcode_t::quaternion_rotate || opcode == opcode_t::matrix_vector || opcode == opcode_t::matrix_multiply ||
                           opcode == opcode_t::matrix_resize;
            bool composite = opcode == opcode_t::vector_add || opcode == opcode_t::vector_subtract || opcode == opcode_t::vector_scale || opcode == opcode_t::vector_divide_scalar ||
                             opcode == opcode_t::vector_negate || opcode == opcode_t::vector_equal; // a `quat`'s and a matrix's rows
            vector_c_t c_kind = vector_c_of(opcode);
            uint32_t count = vector_count_of(instruction);
            bool integer = opcode == opcode_t::ivector_add || opcode == opcode_t::ivector_subtract || opcode == opcode_t::ivector_multiply || opcode == opcode_t::ivector_divide ||
                           opcode == opcode_t::ivector_remainder || opcode == opcode_t::ivector_scale || opcode == opcode_t::ivector_divide_scalar || opcode == opcode_t::ivector_scalar_divide ||
                           opcode == opcode_t::ivector_remainder_scalar || opcode == opcode_t::ivector_scalar_remainder || opcode == opcode_t::ivector_negate || opcode == opcode_t::ivector_absolute ||
                           opcode == opcode_t::ivector_minimum || opcode == opcode_t::ivector_maximum || opcode == opcode_t::ivector_clamp || opcode == opcode_t::ivector_to_vector;
            uint32_t component = static_cast<uint32_t>(integer ? type_t::int32 : type_t::float32);
            // The encoding: `c` zero where the row takes none; the third byte clamp's `d` or a swizzle's lanes, the
            // fourth a swizzle's count, each zero otherwise; n 2 to 4, a swizzle's zero.
            uint32_t lanes_count = swizzle ? swizzle_count_of(instruction) : 0;
            bool encoded = (c_kind != vector_c_t::none || instruction.c == 0) && (clamp || swizzle || vector_d_of(instruction) == 0) && (swizzle || swizzle_count_of(instruction) == 0) &&
                           (swizzle ? count == 0 && lanes_count >= 2 && lanes_count <= 4 && (swizzle_lanes_of(instruction) >> (2 * lanes_count)) == 0
                                    : product ? (opcode == opcode_t::quaternion_multiply || opcode == opcode_t::quaternion_rotate ? count == 4 : count == 3 || count == 4)
                                              : (count >= 2 && count <= 4) || (composite && (count == 9 || count == 16)));
            if (!encoded)
            {
                return _rejected(verifier, rule_t::vector_row, index, at);
            }
            uint8_t addresses[4] = {};
            uint32_t address_count = 0;
            if (!equal)
            {
                addresses[address_count++] = instruction.a;
            }
            addresses[address_count++] = instruction.b;
            if (c_kind == vector_c_t::address)
            {
                addresses[address_count++] = instruction.c;
            }
            if (clamp)
            {
                addresses[address_count++] = vector_d_of(instruction);
            }
            // Every address held to a reference of a vector's record first, so nothing below reads a record of an
            // address not yet held (AQ276: a swizzle's other address's record was read while it was a scalar's state).
            uint32_t held[4] = {};
            for (uint32_t which = 0; which < address_count; which++)
            {
                _state_t state = frame[addresses[which]];
                bool destination = !equal && which == 0;
                if (!_is_reference(state) || (destination && (!_is_mutable(state) || _is_constant_target(verifier, record, state))))
                {
                    return _rejected(verifier, rule_t::reference_read, index, at);
                }
                held[which] = _target_record(verifier, record, state);
                uint32_t ignored = 0;
                if (_components_of(verifier, held[which], &ignored) == 0)
                {
                    return _rejected(verifier, rule_t::reference_record, index, at);
                }
            }
            if (product)
            {
                return _product_records(verifier, opcode, count, held) ? true : _rejected(verifier, rule_t::reference_record, index, at);
            }
            // Then each vector's component, count and lanes, by the records held.
            for (uint32_t which = 0; which < address_count; which++)
            {
                bool destination = !equal && which == 0;
                core::view_t<const uint32_t> fields = _fields_of(verifier, held[which]);
                uint32_t held_component = 0;
                uint32_t held_count = _components_of(verifier, held[which], &held_component);
                bool other = (opcode == opcode_t::vector_to_ivector || opcode == opcode_t::ivector_to_vector) && destination;
                uint32_t wanted = other ? static_cast<uint32_t>(integer ? type_t::float32 : type_t::int32) : component;
                // A `quat` or a matrix in a row that takes one, or a `quat` as a swizzle's lanes, a read's source or
                // a write's target (AQ288); any other row's every record a vector.
                bool lanes_record = swizzle && (opcode == opcode_t::swizzle_read) == (which == 1);
                bool kind = _is_vector(verifier, held[which]) || (composite && !swizzle) || (lanes_record && _is_quaternion(verifier, held[which]));
                bool fits = kind && (swizzle || held_component == wanted);
                if (swizzle)
                {
                    // The lanes' vector (a read's source, a write's target) holds every lane; the other has their
                    // count; both one component.
                    uint32_t seen = 0;
                    uint32_t other_component = 0;
                    PYCO_SCRIPT_UNUSED(_components_of(verifier, held[1 - which], &other_component));
                    fits = kind && held_component == other_component;
                    for (uint32_t lane = 0; lane < lanes_count && fits; lane++)
                    {
                        uint32_t at_lane = (swizzle_lanes_of(instruction) >> (2 * lane)) & 3;
                        fits = !lanes_record || (at_lane < held_count && (opcode == opcode_t::swizzle_read || (seen & (1u << at_lane)) == 0));
                        seen |= 1u << at_lane;
                    }
                    fits = fits && (lanes_record || held_count == lanes_count);
                }
                else
                {
                    fits = fits && held_count == count;
                }
                PYCO_SCRIPT_UNUSED(fields);
                if (!fits)
                {
                    return _rejected(verifier, rule_t::reference_record, index, at);
                }
            }
            if (c_kind == vector_c_t::scalar && (_is_reference(frame[instruction.c]) || !set_within(_set_of(frame[instruction.c]), static_cast<type_t>(component))))
            {
                return _rejected(verifier, rule_t::operand_type, index, at);
            }
            return true;
        }

        static bool _check_reads(_verifier_t *verifier, uint32_t index, uint32_t at, const instruction_t &instruction, const _state_t *frame)
        {
            registers_t registers = {};
            registers_of(instruction, &registers);
            for (uint32_t read = 0; read < registers.read_count; read++)
            {
                _state_t state = frame[registers.reads[read]];
                PYCO_SCRIPT_ASSERT(state != _NOT_REACHED, "every register of a reached block has a state");
                if (state == _UNSET)
                {
                    return _rejected(verifier, rule_t::read_unset, index, at);
                }
            }
            const opcode_info_t &info = opcode_info(instruction.opcode);
            const _function_record_t &record = verifier->records[index];
            if (_is_call(info.format))
            {
                // A member call reads `d`, a reference to an interface slot, a frame's, a parameter's or a field's or
                // an element's of one, a constant's too, always an optional's and absent, whose zero slot traps (006/05
                // R16); written for a `mutable` member (02 R6), so a mutable reference, an optional's value's by
                // `optional_value_mutable` (006/05, AQ626): its record an interface's, whose member the row names has
                // exactly the row's signature, its `mutable` bit the row's. Its arguments follow the
                // receiver's register a, which the row writes, and are checked by the member's signature.
                bool member = info.format == format_t::member_call;
                bool writes_receiver = instruction.opcode == opcode_t::member_call_mutable;
                if (member)
                {
                    _state_t held = frame[instruction.d];
                    if (!_is_reference(held))
                    {
                        return _rejected(verifier, rule_t::reference_read, index, at);
                    }
                    uint32_t named = _target_record(verifier, record, held);
                    bool interface_slot = named < verifier->record_count && _is_interface(verifier, named);
                    core::view_t<const uint32_t> members = interface_slot ? _fields_of(verifier, named) : core::view_t<const uint32_t>{};
                    uint32_t which = member_of(instruction);
                    bool meets = which < members.count && (members.data[which] & ~MEMBER_MUTABLE) == member_signature_of(instruction) && ((members.data[which] & MEMBER_MUTABLE) != 0) == writes_receiver;
                    if (!meets)
                    {
                        return _rejected(verifier, rule_t::call_member, index, at);
                    }
                    if (writes_receiver && !_is_mutable(held))
                    {
                        return _rejected(verifier, rule_t::reference_mutable, index, at);
                    }
                }
                // A call through a function value reads `d`, a reference to a function value's slot of its signature,
                // a frame's or a parameter's, mutable or not (006/01 R1); its arguments as a call's, by its signature.
                if (info.format == format_t::call_function)
                {
                    _state_t held = frame[instruction.d];
                    if (!_is_reference(held))
                    {
                        return _rejected(verifier, rule_t::reference_read, index, at);
                    }
                    uint32_t named = _target_record(verifier, record, held);
                    if (_is_field_target(record, held) || _is_constant_target(verifier, record, held) || !_is_function_value(verifier, named) || _signature_of(verifier, named) != signature_of(instruction))
                    {
                        return _rejected(verifier, rule_t::call_value, index, at);
                    }
                }
                // An address parameter takes a reference, of its parameter's slot's record, mutable for a `&mutable`
                // parameter and a result (R17); a scalar one a set within its type.
                _call_view_t view = _call_view(verifier, instruction);
                uint32_t first = member ? 1 : 0; // the member's arguments past its receiver's register
                uint32_t arguments = instruction.b - first;
                uint32_t ordinal = 0;
                for (uint32_t slot = 0; slot < arguments; slot++)
                {
                    _state_t state = frame[instruction.a + first + slot];
                    bool address = view.types[slot] == static_cast<uint8_t>(type_t::address);
                    if (address != _is_reference(state))
                    {
                        return _rejected(verifier, rule_t::reference_read, index, at);
                    }
                    if (address)
                    {
                        bool writable = _view_writable(view, slot, ordinal);
                        const slot_t &taken = view.address_slots[ordinal++];
                        // A frame slot's reference, whole or a field's, or a program constant's, read-only, so for a
                        // `&` parameter alone (006/05 R16); a span's a whole slot's, never a span's scalar element,
                        // whose target has the span's record (005/07 R28).
                        if (_target_record(verifier, record, state) != taken.record || (writable && !_is_mutable(state)) ||
                            (_is_view(verifier, taken.record) && _is_field_target(record, state)))
                        {
                            return _rejected(verifier, rule_t::argument_reference, index, at);
                        }
                        // A result's address writes its whole slot, so a field's would mark the rest of it written
                        // too (R22a).
                        if (taken.kind == slot_kind_t::result && _is_field_target(record, state))
                        {
                            return _rejected(verifier, rule_t::field_result, index, at);
                        }
                        continue;
                    }
                    if (!set_within(_set_of(state), static_cast<type_t>(view.types[slot])))
                    {
                        return _rejected(verifier, rule_t::argument_type, index, at);
                    }
                }
                // A writable reference argument overlaps no other reference argument (06 R43.3, 11's E0511): one
                // place, or one inside the other, two elements of one array one place. Here their own places, in one
                // storage; a place that holds an array another argument reaches into, at any level, is the pins' to
                // refuse, since each argument is live into its call (`_check_pins`, AQ623). A struct result's address
                // is a place the callee writes, so it is writable here as a `&mutable` parameter's is, apart from every
                // argument and every other result: the callee is verified with them apart.
                ordinal = 0;
                uint32_t targets[FRAME_REGISTERS_MAXIMUM];
                uint8_t writable[FRAME_REGISTERS_MAXIMUM];
                uint32_t references = 0;
                for (uint32_t slot = 0; slot < arguments; slot++)
                {
                    if (view.types[slot] != static_cast<uint8_t>(type_t::address))
                    {
                        continue;
                    }
                    writable[references] = _view_writable(view, slot, ordinal++) ? 1 : 0; // a result's too
                    targets[references++] = _target_of(frame[instruction.a + first + slot]);
                }
                // A member call's interface slot is a place among its arguments', written by a `mutable` member's,
                // whose block it makes its own: so no argument reaches the slot a `mutable` member changes (R6).
                if (member)
                {
                    writable[references] = writes_receiver ? 1 : 0;
                    targets[references++] = _target_of(frame[instruction.d]);
                }
                bool overlap = false;
                if (!_arguments_meet(verifier, index, targets, writable, references, &overlap))
                {
                    return false;
                }
                // The tests' audit: the pairs walked, either writable, each pair once since `_places_meet` is
                // symmetric.
                bool walked = false;
                for (uint32_t one = 0; verifier->audit_pins && one < references && !walked; one++)
                {
                    for (uint32_t other = one + 1; other < references && !walked; other++)
                    {
                        walked = (writable[one] != 0 || writable[other] != 0) && _targets_meet(verifier, record, targets[one], targets[other]);
                    }
                }
                if (verifier->audit_pins && walked != overlap)
                {
                    ::pyco_script::_assert_failed(__FILE__, __LINE__, "walked == overlap", "a call's arguments meet by their places' nodes as their pairs walked do");
                }
                if (overlap)
                {
                    return _rejected(verifier, rule_t::argument_overlap, index, at);
                }
                return true;
            }
            if (info.format == format_t::return_values)
            {
                for (uint32_t slot = 0; slot < instruction.b; slot++)
                {
                    if (_is_reference(frame[instruction.a + slot]))
                    {
                        return _rejected(verifier, rule_t::reference_read, index, at);
                    }
                    if (!set_within(_set_of(frame[instruction.a + slot]), static_cast<type_t>(verifier->types[record.types_first + record.parameter_count + slot])))
                    {
                        return _rejected(verifier, rule_t::return_type, index, at);
                    }
                }
                return true;
            }
            if (info.format == format_t::vector)
            {
                return _check_vector_reads(verifier, index, at, instruction, frame);
            }
            if (_is_memory_row(info.format))
            {
                return _check_memory_reads(verifier, index, at, instruction, frame);
            }
            // Every other read is a value, of the row's operand type or class, abc_count's count, its second, of any
            // integer type; a move's may be a reference, which it carries.
            for (uint32_t read = 0; read < registers.read_count; read++)
            {
                _state_t state = frame[registers.reads[read]];
                if (_is_reference(state))
                {
                    if (instruction.opcode == opcode_t::move)
                    {
                        continue;
                    }
                    return _rejected(verifier, rule_t::reference_read, index, at);
                }
                type_set_t set = _set_of(state);
                bool counts = (info.format == format_t::abc_count || info.format == format_t::narrow_abc_count) && read == 1;
                type_class_t type_class = counts ? type_class_t::integer : info.operands;
                if (!set_in_class(type_class, set))
                {
                    return _rejected(verifier, rule_t::operand_type, index, at);
                }
                // An integer division's operands are of its kind (09 R17).
                if (info.format == format_t::integer_division && !set_within(set, static_cast<type_t>(division_kind_of(instruction))))
                {
                    return _rejected(verifier, rule_t::operand_type, index, at);
                }
                // A narrow row's are of the type it names, a shift's count but (008/01 L1).
                if (is_narrow(info.format) && !counts && !set_within(set, static_cast<type_t>(narrow_type_of(instruction))))
                {
                    return _rejected(verifier, rule_t::operand_type, index, at);
                }
            }
            return true;
        }

        // The one transfer applied to a block's walk: a write's state from its joined reads'. A call ends its block, so
        // its range is the propagation's alone: nothing the walk checks follows it.
        static void _walk(_verifier_t *verifier, uint32_t index, const instruction_t &instruction, _state_t *frame)
        {
            format_t format = opcode_info(instruction.opcode).format;
            if (!_writes_value(instruction))
            {
                return;
            }
            if (format == format_t::address_of)
            {
                frame[instruction.a] = _address_state(verifier, index, instruction);
                return;
            }
            registers_t registers = {};
            registers_of(instruction, &registers);
            _state_t states[3] = {};
            uint32_t count = joined_reads(instruction);
            for (uint32_t read = 0; read < count; read++)
            {
                states[read] = frame[registers.reads[read]];
            }
            frame[instruction.a] = _written(verifier, index, instruction, states, count);
        }

        // ---- the slots' dominance (plans/005-data 01 R18) ----------------------------------------------------------
        //
        // A slot is written at an instruction only where a whole write of it dominates the instruction: earlier in its
        // block, or in a block that dominates its block. So the blocks' dominator tree, by core's routine, is walked in
        // preorder with an explicit stack, each slot holding the depth on the walk's path where it became written, and
        // a log of those it set, undone when the block's subtree is left. Each block is walked from the states it
        // enters with, so a reference's slot is known. Linear memory, a few words a block and two a slot (R19), and
        // O(m log n) time; the first violation in code order is the one rejected, as every other rule's is.
        //
        // Where a read has no such write, each way to it may have one of its own (plans/008-speed 03 T18): a result
        // that a function returns from two places, whose body stands in its caller. Those slots are asked about once
        // more when the walk has ended (`_check_joined`), and a function without one pays nothing for it.

        constexpr uint32_t _UNWRITTEN = UINT32_MAX;
        constexpr uint32_t _ASKED = UINT32_MAX - 1; // read where it was unwritten, and to be asked about

        struct _dominance_t
        {
            uint32_t *first_predecessor;
            uint32_t *predecessors;
            uint32_t *preorder;
            uint32_t *vertex;
            uint32_t *parent;
            core::dominator_work_t work;
            uint32_t *dominator;
            uint32_t *first_child;
            uint32_t *children;
            uint32_t *placed;
            uint32_t *stack;   // the tree walk's: a block, its next child and its log's start, three a level
            uint32_t *written; // each slot's depth, or _UNWRITTEN
            uint32_t *log;     // the slots set on the path, in order
        };

        // The slot a reference state names, whole or the one its field is in (R22a).
        static uint32_t _state_slot(const _verifier_t *verifier, const _function_record_t &record, _state_t state)
        {
            return _target_slot(verifier, record, state);
        }

        // Records a violation at `at` when it is the first in code order so far.
        static void _note(uint32_t at, rule_t rule, uint32_t *first, rule_t *first_rule)
        {
            if (at < *first)
            {
                *first = at;
                *first_rule = rule;
            }
        }

        // The slots that an instruction reads, which must be written, and those that it writes whole after.
        struct _slot_uses_t
        {
            uint32_t reads[FRAME_REGISTERS_MAXIMUM];
            uint32_t writes[FRAME_REGISTERS_MAXIMUM];
            uint32_t read_count;
            uint32_t write_count;
        };

        // The same as the registers stand before it; a return's results aren't among them. False where it is rejected.
        static bool _slot_uses(_verifier_t *verifier, const _function_record_t &record, uint32_t index, uint32_t at, const instruction_t &instruction, const _state_t *frame, _slot_uses_t *uses)
        {
            const format_t format = opcode_info(instruction.opcode).format;
            uses->read_count = 0;
            uses->write_count = 0;
            switch (format)
            {
            case format_t::frame_load:
            case format_t::frame_store:
                uses->reads[uses->read_count++] = _memory_slot_at(verifier, record, instruction.word);
                break;
            case format_t::through_load:
            case format_t::through_store:
            case format_t::case_load:
            case format_t::case_at: // its payload's target is written as its enum is, as an element's
                uses->reads[uses->read_count++] = _state_slot(verifier, record, frame[instruction.b]);
                break;
            case format_t::memory_copy:
            case format_t::memory_case:
                // A whole write through a field target writes only the field: its slot must be written
                // already, and stays as it was (R22a).
                uses->reads[uses->read_count++] = _state_slot(verifier, record, frame[instruction.b]);
                if (_is_field_target(record, frame[instruction.a]))
                {
                    uses->reads[uses->read_count++] = _state_slot(verifier, record, frame[instruction.a]);
                }
                else
                {
                    uses->writes[uses->write_count++] = _state_slot(verifier, record, frame[instruction.a]);
                }
                break;
            case format_t::memory_zero:
            case format_t::memory_constant:
            case format_t::case_make:
                if (_is_field_target(record, frame[instruction.a]))
                {
                    uses->reads[uses->read_count++] = _state_slot(verifier, record, frame[instruction.a]);
                }
                else
                {
                    uses->writes[uses->write_count++] = _state_slot(verifier, record, frame[instruction.a]);
                }
                break;
            // A function value's make writes its slot whole and reads its captures (006/01 R1), filled
            // before.
            case format_t::function_make:
            case format_t::function_make_captures:
                uses->writes[uses->write_count++] = _state_slot(verifier, record, frame[instruction.a]);
                if (format == format_t::function_make_captures)
                {
                    uses->reads[uses->read_count++] = _state_slot(verifier, record, frame[instruction.b]);
                }
                break;
            // An interface value's make writes its slot whole, a field's in a place filled before, and
            // reads the held record's place (006/02 R2); it releases what the slot held, so the slot is
            // read as a whole write of a counted value is.
            case format_t::interface_make:
            case format_t::interface_make_scalar:
                if (_is_field_target(record, frame[instruction.a]))
                {
                    uses->reads[uses->read_count++] = _state_slot(verifier, record, frame[instruction.a]);
                }
                else
                {
                    uses->writes[uses->write_count++] = _state_slot(verifier, record, frame[instruction.a]);
                }
                if (format == format_t::interface_make)
                {
                    uses->reads[uses->read_count++] = _state_slot(verifier, record, frame[instruction.b]);
                }
                break;
            case format_t::memory_compare:
            case format_t::string_compare:
                uses->reads[uses->read_count++] = _state_slot(verifier, record, frame[instruction.b]);
                uses->reads[uses->read_count++] = _state_slot(verifier, record, frame[instruction.c]);
                break;
            // A string's rows (plans/005-data 05): an append reads the string it grows; a join and a slice
            // write theirs whole, as a copy does.
            case format_t::string_pair:
                uses->reads[uses->read_count++] = _state_slot(verifier, record, frame[instruction.a]);
                uses->reads[uses->read_count++] = _state_slot(verifier, record, frame[instruction.b]);
                break;
            case format_t::string_measure:
            case format_t::string_at:
            case format_t::trap_message:
                uses->reads[uses->read_count++] = _state_slot(verifier, record, frame[instruction.b]);
                break;
            case format_t::string_call:
            {
                // `text` appends to its string, and reads its value's slot when its value is a record's; a
                // search reads its two strings; `find` and `trim` read theirs and write their slot whole.
                built_in_t built_in = built_in_of(instruction);
                if (built_in == built_in_t::text)
                {
                    uses->reads[uses->read_count++] = _state_slot(verifier, record, frame[instruction.a]);
                    if (_text_value_type(verifier, instruction) >= RECORD_BASE)
                    {
                        uses->reads[uses->read_count++] = _state_slot(verifier, record, frame[instruction.b]);
                    }
                    break;
                }
                uses->reads[uses->read_count++] = _state_slot(verifier, record, frame[instruction.b]);
                if (built_in_third_is_reference(built_in))
                {
                    uses->reads[uses->read_count++] = _state_slot(verifier, record, frame[built_in_third(instruction)]);
                }
                if (built_in_writes(built_in))
                {
                    break;
                }
                if (_is_field_target(record, frame[instruction.a]))
                {
                    uses->reads[uses->read_count++] = _state_slot(verifier, record, frame[instruction.a]);
                }
                else
                {
                    uses->writes[uses->write_count++] = _state_slot(verifier, record, frame[instruction.a]);
                }
                break;
            }
            case format_t::string_join:
            case format_t::string_slice:
                uses->reads[uses->read_count++] = _state_slot(verifier, record, frame[instruction.b]);
                if (format == format_t::string_join)
                {
                    uses->reads[uses->read_count++] = _state_slot(verifier, record, frame[instruction.c]);
                }
                if (_is_field_target(record, frame[instruction.a]))
                {
                    uses->reads[uses->read_count++] = _state_slot(verifier, record, frame[instruction.a]);
                }
                else
                {
                    uses->writes[uses->write_count++] = _state_slot(verifier, record, frame[instruction.a]);
                }
                break;
            // An array's rows (plans/005-data 06): each reads the array it reads or grows, which stays
            // written; a slice, a record's load or pop and a split write their slot whole, as a copy does.
            case format_t::array_measure:
            case format_t::round_array:
            case format_t::array_at:
            case format_t::array_put:
            case format_t::array_pop:
                uses->reads[uses->read_count++] = _state_slot(verifier, record, frame[instruction.b]);
                break;
            case format_t::array_push:
                uses->reads[uses->read_count++] = _state_slot(verifier, record, frame[instruction.a]);
                break;
            // An element row (06 R4, 07 R7, R23) reads its array's, fixed array's, map's or span's slot:
            // the element target it makes is written as its holder is, so its holder is checked here
            // (AQ265: a map's value found through a result slot before the result was written).
            case format_t::element_at:
            case format_t::optional_at:
                uses->reads[uses->read_count++] = _state_slot(verifier, record, frame[instruction.b]);
                break;
            case format_t::array_record_put:
            case format_t::array_record_push:
            case format_t::fixed_record_put:
            case format_t::fixed_record_fill:
                // A fill writes every element whole, releasing what each held, so its array is read too
                // (005/06 R35): written first, by the frame's zeroing or a `zero`.
                // A push's array is `a` and its source `b`; a store's array is `b` and its source `a`.
                if ((format == format_t::array_record_push && _source_meets_destination(verifier, record, frame[instruction.a], frame[instruction.b])) ||
                    (format == format_t::array_record_put && _source_meets_destination(verifier, record, frame[instruction.b], frame[instruction.a])))
                {
                    return _rejected(verifier, rule_t::record_source_meets_destination, index, at);
                }
                uses->reads[uses->read_count++] = _state_slot(verifier, record, frame[instruction.a]);
                uses->reads[uses->read_count++] = _state_slot(verifier, record, frame[instruction.b]);
                break;
            case format_t::fixed_at:
            case format_t::fixed_put:
                uses->reads[uses->read_count++] = _state_slot(verifier, record, frame[instruction.b]);
                break;
            case format_t::fixed_fill:
                uses->reads[uses->read_count++] = _state_slot(verifier, record, frame[instruction.a]);
                break;
            case format_t::whole_method:
            {
                // The collection is read, a filled one too, whose elements let go of what they held; a sum's, a least's
                // and a greatest's slot is written whole; a record filled with is read, and meets no place of the
                // collection's chain, since each element is written while it is read (plans/008-speed 06 V7).
                const bool fills = instruction.opcode == opcode_t::whole_fill || instruction.opcode == opcode_t::whole_fill_record;
                uses->reads[uses->read_count++] = _state_slot(verifier, record, frame[fills ? instruction.a : instruction.b]);
                if (instruction.opcode == opcode_t::whole_fill_record)
                {
                    if (_source_meets_destination(verifier, record, frame[instruction.a], frame[instruction.b]))
                    {
                        return _rejected(verifier, rule_t::record_source_meets_destination, index, at);
                    }
                    uses->reads[uses->read_count++] = _state_slot(verifier, record, frame[instruction.b]);
                }
                if (!fills && instruction.opcode != opcode_t::whole_sum)
                {
                    if (_is_field_target(record, frame[instruction.a]))
                    {
                        uses->reads[uses->read_count++] = _state_slot(verifier, record, frame[instruction.a]);
                    }
                    else
                    {
                        uses->writes[uses->write_count++] = _state_slot(verifier, record, frame[instruction.a]);
                    }
                }
                break;
            }
            case format_t::array_call:
            case format_t::fixed_method:
            {
                // A method's array is read (a writing one changes what it holds); `last`'s, `index_of`'s
                // and `reversed`'s destination, and a record `remove`'s, written whole; a record's value
                // read (005/06-2c).
                bool fixed = format == format_t::fixed_method;
                array_method_t method = fixed ? _fixed_method(instruction.opcode) : array_method_of(instruction);
                uint8_t third = fixed ? instruction.c : array_method_third(instruction);
                bool whole = method == array_method_t::last || method == array_method_t::index_of || method == array_method_t::reversed || method == array_method_t::remove_record;
                bool array_in_b = whole || method == array_method_t::remove || method == array_method_t::contains;
                uses->reads[uses->read_count++] = _state_slot(verifier, record, frame[array_in_b ? instruction.b : instruction.a]);
                if (method == array_method_t::sort_by)
                {
                    uses->reads[uses->read_count++] = _state_slot(verifier, record, frame[instruction.b]); // its keys
                }
                if (whole)
                {
                    if (_is_field_target(record, frame[instruction.a]))
                    {
                        uses->reads[uses->read_count++] = _state_slot(verifier, record, frame[instruction.a]);
                    }
                    else
                    {
                        uses->writes[uses->write_count++] = _state_slot(verifier, record, frame[instruction.a]);
                    }
                }
                bool slot_value = (method == array_method_t::contains || method == array_method_t::index_of) && _is_reference(frame[third]);
                if (slot_value)
                {
                    uses->reads[uses->read_count++] = _state_slot(verifier, record, frame[third]);
                }
                break;
            }
            case format_t::vector:
            {
                // A vector's row (005/08 R12): each source's slot read, a swizzle's written target too (a
                // part of it written); the destination written whole, but a field's, whose slot is read.
                // A row that writes a value to `a` (`vector_equal`'s, and 09's `vector_dot`'s,
                // `vector_length`'s and `vector_distance`'s) has no destination; its sources, and every
                // row's, by vector_source_registers, `vector_math`'s by its code (AQ306).
                opcode_t opcode = instruction.opcode;
                if (!vector_writes_a(opcode))
                {
                    bool whole = opcode != opcode_t::swizzle_write && !_is_field_target(record, frame[instruction.a]);
                    if (whole)
                    {
                        uses->writes[uses->write_count++] = _state_slot(verifier, record, frame[instruction.a]);
                    }
                    else
                    {
                        uses->reads[uses->read_count++] = _state_slot(verifier, record, frame[instruction.a]);
                    }
                }
                uint8_t sources[3] = {};
                uint32_t source_count = vector_source_registers(instruction, sources);
                for (uint32_t source = 0; source < source_count; source++)
                {
                    uses->reads[uses->read_count++] = _state_slot(verifier, record, frame[sources[source]]);
                }
                break;
            }
            case format_t::map_at:
            case format_t::map_method:
            {
                // A map's rows (005/07): each reads its map, which a writing one changes, and a key's or a
                // value's slot; a lookup's and a removal's `?V`, `keys()`'s and `values()`'s array and an
                // entry's record part written whole.
                opcode_t opcode = instruction.opcode;
                bool whole = opcode == opcode_t::map_lookup || opcode == opcode_t::map_remove || opcode == opcode_t::map_keys || opcode == opcode_t::map_values || opcode == opcode_t::map_key_at_record ||
                             opcode == opcode_t::map_value_at_record;
                bool map_in_a = opcode == opcode_t::map_insert || opcode == opcode_t::map_clear || opcode == opcode_t::map_own || opcode == opcode_t::map_value_store;
                // A record value inserted from a place that meets the map's chain (07 R12, 06 R47): the
                // map's storage would hold itself, as an array's would.
                if (opcode == opcode_t::map_insert && _source_meets_destination(verifier, record, frame[instruction.a], frame[instruction.c]))
                {
                    return _rejected(verifier, rule_t::record_source_meets_destination, index, at);
                }
                uses->reads[uses->read_count++] = _state_slot(verifier, record, frame[map_in_a ? instruction.a : instruction.b]);
                if (opcode == opcode_t::map_insert && _is_reference(frame[instruction.b]))
                {
                    uses->reads[uses->read_count++] = _state_slot(verifier, record, frame[instruction.b]);
                }
                bool slot_in_c = opcode == opcode_t::map_insert || opcode == opcode_t::map_lookup || opcode == opcode_t::map_remove || opcode == opcode_t::map_contains || opcode == opcode_t::map_find;
                if (slot_in_c && _is_reference(frame[instruction.c]))
                {
                    uses->reads[uses->read_count++] = _state_slot(verifier, record, frame[instruction.c]);
                }
                if (whole)
                {
                    if (_is_field_target(record, frame[instruction.a]))
                    {
                        uses->reads[uses->read_count++] = _state_slot(verifier, record, frame[instruction.a]);
                    }
                    else
                    {
                        uses->writes[uses->write_count++] = _state_slot(verifier, record, frame[instruction.a]);
                    }
                }
                break;
            }
            case format_t::array_insert:
            case format_t::array_reserve:
                // `insert`'s and `reserve`'s array read (it grows what it holds), a record's value read
                // (005/06-2c).
                uses->reads[uses->read_count++] = _state_slot(verifier, record, frame[instruction.a]);
                if (instruction.opcode == opcode_t::array_insert_record)
                {
                    if (_source_meets_destination(verifier, record, frame[instruction.a], frame[instruction.b]))
                    {
                        return _rejected(verifier, rule_t::record_source_meets_destination, index, at);
                    }
                    uses->reads[uses->read_count++] = _state_slot(verifier, record, frame[instruction.b]);
                }
                break;
            case format_t::array_slice:
            case format_t::array_record_at:
            case format_t::array_record_pop:
            case format_t::array_split:
            case format_t::fixed_record_at:
            case format_t::fixed_slice:
                uses->reads[uses->read_count++] = _state_slot(verifier, record, frame[instruction.b]);
                if (format == format_t::array_split)
                {
                    uses->reads[uses->read_count++] = _state_slot(verifier, record, frame[instruction.c]);
                }
                if (_is_field_target(record, frame[instruction.a]))
                {
                    uses->reads[uses->read_count++] = _state_slot(verifier, record, frame[instruction.a]);
                }
                else
                {
                    uses->writes[uses->write_count++] = _state_slot(verifier, record, frame[instruction.a]);
                }
                break;
            case format_t::call:
            case format_t::call_function:
            case format_t::member_call:
            case format_t::host_call:
            {
                // A call through a function value reads its value's slot, made before it (006/01 R1); a
                // member call its interface slot (006/02 R6), its arguments past its receiver's register.
                if (format == format_t::call_function || format == format_t::member_call)
                {
                    uses->reads[uses->read_count++] = _state_slot(verifier, record, frame[instruction.d]);
                }
                _call_view_t view = _call_view(verifier, instruction);
                uint32_t first = format == format_t::member_call ? 1 : 0;
                uint32_t ordinal = 0;
                for (uint32_t slot = 0; slot + first < instruction.b; slot++)
                {
                    if (view.types[slot] != static_cast<uint8_t>(type_t::address))
                    {
                        continue;
                    }
                    bool result = view.address_slots[ordinal++].kind == slot_kind_t::result;
                    uint32_t given = _state_slot(verifier, record, frame[instruction.a + first + slot]);
                    if (result)
                    {
                        uses->writes[uses->write_count++] = given;
                    }
                    else
                    {
                        uses->reads[uses->read_count++] = given;
                    }
                }
                break;
            }
            default:
                break;
            }
            return true;
        }

        // A read of a slot at `at`: where no whole write of it dominates the read, the slot is asked once more when the
        // walk has ended, whose every way to the read may have one (plans/008-speed 03 T18). A span's and a function
        // value's is refused here, since what it pins is told by the one row that made it.
        static void _read_slot(const _verifier_t *verifier, const _function_record_t &record, _dominance_t *d, uint32_t slot, uint32_t at, rule_t rule, uint32_t *first, rule_t *first_rule)
        {
            if (d->written[slot] != _UNWRITTEN)
            {
                return;
            }
            if (_is_view(verifier, verifier->slots[record.slots_first + slot].record))
            {
                _note(at, rule, first, first_rule);
                return;
            }
            d->written[slot] = _ASKED; // which no level is, so it stays until the walk has ended
        }

        // A block walked from the states that it enters with, for the slots with a bit: `*held` those that are written
        // as it begins, and once it has been walked those written by its end. With `first`, a read of a slot asked
        // about that isn't written there is noted, one without a bit too.
        static void _walk_joined(_verifier_t *verifier, uint32_t index, uint32_t block, const _dominance_t &d, uint32_t first_result, uint64_t *held, uint32_t *first, rule_t *first_rule)
        {
            const _function_record_t &record = verifier->records[index];
            const uint32_t slots = record.slots_count;
            const _state_t *in = &verifier->in_states.data[static_cast<uint64_t>(block) * record.frame_size];
            _state_t frame[FRAME_REGISTERS_MAXIMUM] = {};
            for (uint32_t register_index = 0; register_index < record.frame_size; register_index++)
            {
                frame[register_index] = in[register_index];
            }
            instruction_t instruction = {};
            uint32_t words = 0;
            _slot_uses_t uses;
            for (uint32_t at = verifier->block_first.data[block]; at < verifier->block_first.data[block + 1]; at += words)
            {
                PYCO_SCRIPT_UNUSED(_decoded(verifier, index, at, &instruction, &words));
                _served_t served;
                PYCO_SCRIPT_UNUSED(_serve(verifier, index, at, instruction, frame, &served)); // its targets made before
                PYCO_SCRIPT_UNUSED(_slot_uses(verifier, record, index, at, instruction, frame, &uses)); // rejected before, if it is
                _unserve(frame, served);
                for (uint32_t slot = first_result; slot < slots && first != nullptr && opcode_info(instruction.opcode).format == format_t::return_values; slot++)
                {
                    if (d.written[slot] == _ASKED && (d.log[slot] == 0 || (*held >> (d.log[slot] - 1) & 1) == 0))
                    {
                        _note(at, rule_t::result_unwritten, first, first_rule);
                    }
                }
                for (uint32_t read = 0; read < uses.read_count && first != nullptr; read++)
                {
                    const uint32_t slot = uses.reads[read];
                    if (slot < slots && d.written[slot] == _ASKED && (d.log[slot] == 0 || (*held >> (d.log[slot] - 1) & 1) == 0))
                    {
                        _note(at, rule_t::slot_unwritten, first, first_rule);
                    }
                }
                for (uint32_t write = 0; write < uses.write_count; write++)
                {
                    const uint32_t slot = uses.writes[write];
                    *held |= slot < slots && d.written[slot] == _ASKED && d.log[slot] != 0 ? 1ull << (d.log[slot] - 1) : 0;
                }
                _walk(verifier, index, instruction, frame);
            }
        }

        // The slots asked about once more: at most 64 of a function, a bit each, and any past them unwritten. What each
        // block writes whole, what every way to it has written by then (core's `done_before`), and each block's reads
        // held to that. Nothing ends a whole write: a move leaves its source zero, a value of its type, a release's row
        // too, and every other row reads what a slot holds, writes a part of it or writes it whole. The walk's arrays
        // are free by now, and so are the dataflow's two sets, of a word a block or more, so it takes no scratch.
        static void _check_joined(_verifier_t *verifier, uint32_t index, uint32_t blocks, _dominance_t *d, uint32_t first_result, uint32_t *first, rule_t *first_rule)
        {
            constexpr uint32_t JOINED = 64;
            uint32_t joined = 0;
            for (uint32_t slot = 0; slot < verifier->records[index].slots_count; slot++)
            {
                const bool asked = d->written[slot] == _ASKED;
                d->log[slot] = asked && joined < JOINED ? ++joined : 0;
            }
            if (joined == 0)
            {
                return;
            }
            uint64_t *done = verifier->dirty.data;
            uint64_t *before = verifier->written.data;
            PYCO_SCRIPT_ASSERT(verifier->dirty.count >= blocks && verifier->written.count >= blocks, "a word a block in each of the dataflow's sets");
            for (uint32_t block = 0; block < blocks; block++)
            {
                done[block] = 0;
                _walk_joined(verifier, index, block, *d, first_result, &done[block], nullptr, nullptr);
            }
            // The blocks' edges the other way about, in the room of their predecessors', which the tree was made of.
            uint32_t *first_successor = d->first_predecessor;
            uint32_t *successors = d->predecessors;
            uint32_t edges = 0;
            for (uint32_t block = 0; block < blocks; block++)
            {
                const uint32_t last = _block_last(verifier, block);
                first_successor[block] = edges;
                for (uint32_t edge = verifier->first_successor.data[last]; edge < verifier->end_successor.data[last]; edge++)
                {
                    successors[edges++] = verifier->in_degree.data[verifier->successors.data[edge]];
                }
            }
            first_successor[blocks] = edges;
            core::done_before(blocks, first_successor, successors, done, before, d->work.semi, d->work.immediate);
            for (uint32_t block = 0; block < blocks; block++)
            {
                _walk_joined(verifier, index, block, *d, first_result, &before[block], first, first_rule);
            }
        }

        // `count` words carved from `*carve`, which moves past them.
        static uint32_t *_take(uint32_t **carve, uint64_t count)
        {
            uint32_t *taken = *carve;
            *carve += count;
            return taken;
        }

        static bool _check_written(_verifier_t *verifier, uint32_t index, uint32_t blocks)
        {
            const _function_record_t &record = verifier->records[index];
            uint32_t frame_size = record.frame_size;
            uint32_t slots = record.slots_count;
            // The blocks' edges: each block's last instruction's successors, by the block of each target's word.
            uint64_t edges = 0;
            for (uint32_t block = 0; block < blocks; block++)
            {
                uint32_t last = _block_last(verifier, block);
                edges += verifier->end_successor.data[last] - verifier->first_successor.data[last];
            }
            uint64_t size = 3ull * (blocks + 1) + edges + 2ull * (blocks + 1) + 7ull * (blocks + 1) + blocks + (blocks + 1) + blocks + blocks + 3ull * blocks + 2ull * slots;
            if (!_zeroed(verifier, &verifier->dominance, size))
            {
                return false;
            }
            uint32_t *carve = verifier->dominance.data;
            _dominance_t d = {};
            d.first_predecessor = _take(&carve, blocks + 1);
            d.predecessors = _take(&carve, edges);
            d.preorder = _take(&carve, blocks + 1);
            d.vertex = _take(&carve, blocks + 1);
            d.parent = _take(&carve, blocks + 1);
            d.work = {.semi = _take(&carve, blocks + 1), .immediate = _take(&carve, blocks + 1), .ancestor = _take(&carve, blocks + 1), .label = _take(&carve, blocks + 1), .bucket = _take(&carve, blocks + 1), .bucket_next = _take(&carve, blocks + 1), .stack = _take(&carve, blocks + 1)};
            d.dominator = _take(&carve, blocks);
            d.first_child = _take(&carve, blocks + 1);
            d.children = _take(&carve, blocks);
            d.placed = _take(&carve, blocks);
            d.stack = _take(&carve, 3ull * blocks);
            d.written = _take(&carve, slots);
            d.log = _take(&carve, slots);
            PYCO_SCRIPT_ASSERT(static_cast<uint64_t>(carve - verifier->dominance.data) <= size, "the dominance's arrays carved exactly");
            // Predecessors in CSR form.
            for (uint32_t block = 0; block < blocks; block++)
            {
                uint32_t last = _block_last(verifier, block);
                for (uint32_t edge = verifier->first_successor.data[last]; edge < verifier->end_successor.data[last]; edge++)
                {
                    d.first_predecessor[verifier->in_degree.data[verifier->successors.data[edge]] + 1]++;
                }
            }
            for (uint32_t block = 0; block < blocks; block++)
            {
                d.first_predecessor[block + 1] += d.first_predecessor[block];
            }
            for (uint32_t block = 0; block < blocks; block++)
            {
                uint32_t last = _block_last(verifier, block);
                for (uint32_t edge = verifier->first_successor.data[last]; edge < verifier->end_successor.data[last]; edge++)
                {
                    uint32_t next = verifier->in_degree.data[verifier->successors.data[edge]];
                    d.predecessors[d.first_predecessor[next] + d.placed[next]++] = block;
                }
            }
            // A depth-first preorder from the entry block, each block's successors in order, on the tree stack's room.
            uint32_t number = 1;
            uint32_t depth = 0;
            d.preorder[0] = number;
            d.vertex[number] = 0;
            d.stack[depth++] = 0;
            d.stack[depth++] = 0;
            while (depth > 0)
            {
                uint32_t block = d.stack[depth - 2];
                uint32_t next = d.stack[depth - 1];
                uint32_t last = _block_last(verifier, block);
                uint32_t first = verifier->first_successor.data[last];
                if (first + next >= verifier->end_successor.data[last])
                {
                    depth -= 2;
                    continue;
                }
                d.stack[depth - 1]++;
                uint32_t target = verifier->in_degree.data[verifier->successors.data[first + next]];
                if (d.preorder[target] != 0)
                {
                    continue;
                }
                d.preorder[target] = ++number;
                d.vertex[number] = target;
                d.parent[number] = d.preorder[block];
                d.stack[depth++] = target;
                d.stack[depth++] = 0;
            }
            PYCO_SCRIPT_ASSERT(number == blocks, "every block reached (unreachable)");
            core::dominators({.count = blocks, .first_predecessor = d.first_predecessor, .predecessors = d.predecessors, .preorder = d.preorder, .vertex = d.vertex, .parent = d.parent, .reached = number}, d.work,
                             d.dominator);
            core::dominator_children(blocks, d.dominator, d.first_child, d.children, d.placed);
            // The walk: a parameter's slot is written at the entry, and so is each slot of the counted run, which every
            // entry zeroes whole, the zero bytes `zero` writes (plans/005-data 06 R41; the callee record's run, made
            // below from these same fields, is what the VM zeroes); every other unwritten. The results' slots end the
            // list but for an inline function's captures, written (_slots_hold), so a return checks those alone; none
            // is in the run.
            uint32_t first_result = slots;
            for (uint32_t slot = 0; slot < slots; slot++)
            {
                slot_kind_t kind = verifier->slots[record.slots_first + slot].kind;
                bool counted = slot >= record.counted_first && slot - record.counted_first < record.counted_count;
                // A parameter's slot and an inline function's captures are their caller's, written before the call (a
                // make's captures are read whole, 006/01 R5); a result's is the function's to write.
                d.written[slot] = kind == slot_kind_t::parameter || kind == slot_kind_t::captures || counted ? 0 : _UNWRITTEN;
                first_result = kind == slot_kind_t::result && first_result == slots ? slot : first_result;
            }
            uint32_t logged = 0;
            uint32_t first_violation = UINT32_MAX;
            rule_t first_rule = rule_t::slot_unwritten;
            // The blocks on the walk's way down, which every way to the one in hand passes.
            memset(d.placed, 0, sizeof(uint32_t) * blocks);
            _state_t frame[FRAME_REGISTERS_MAXIMUM] = {};
            instruction_t instruction = {};
            uint32_t words = 0;
            _slot_uses_t uses;
            depth = 0;
            d.stack[depth++] = 0;
            d.stack[depth++] = 0;
            d.stack[depth++] = 0;
            bool entering = true;
            while (depth > 0)
            {
                uint32_t block = d.stack[depth - 3];
                uint32_t level = depth / 3;
                if (entering)
                {
                    // The block's own walk: its reads checked, its whole writes set at this level.
                    d.placed[block] = 1;
                    const _state_t *in = &verifier->in_states.data[static_cast<uint64_t>(block) * frame_size];
                    for (uint32_t register_index = 0; register_index < frame_size; register_index++)
                    {
                        frame[register_index] = in[register_index];
                    }
                    for (uint32_t at = verifier->block_first.data[block]; at < verifier->block_first.data[block + 1]; at += words)
                    {
                        PYCO_SCRIPT_UNUSED(_decoded(verifier, index, at, &instruction, &words));
                        _served_t served;
                        const bool used = _serve(verifier, index, at, instruction, frame, &served) && _slot_uses(verifier, record, index, at, instruction, frame, &uses);
                        _unserve(frame, served);
                        if (!used)
                        {
                            return false;
                        }
                        if (instruction.opcode == opcode_t::round_less_int32_counted && d.placed[verifier->in_degree.data[target_of(at, words, instruction.word)]] == 0)
                        {
                            _note(at, rule_t::round_counted, &first_violation, &first_rule);
                        }
                        for (uint32_t slot = first_result; slot < slots && opcode_info(instruction.opcode).format == format_t::return_values; slot++)
                        {
                            _read_slot(verifier, record, &d, slot, at, rule_t::result_unwritten, &first_violation, &first_rule);
                        }
                        // A program constant is written (R41); a write to one is `reference_mutable`, at the
                        // instruction.
                        for (uint32_t read = 0; read < uses.read_count; read++)
                        {
                            if (uses.reads[read] >= _ELEMENT_TARGET)
                            {
                                continue; // a constant's or an element's, each written (R41, 06 R4)
                            }
                            PYCO_SCRIPT_ASSERT(uses.reads[read] < slots, "a slot the walk reads is the function's");
                            _read_slot(verifier, record, &d, uses.reads[read], at, rule_t::slot_unwritten, &first_violation, &first_rule);
                        }
                        for (uint32_t write = 0; write < uses.write_count; write++)
                        {
                            if (uses.writes[write] >= _ELEMENT_TARGET)
                            {
                                continue;
                            }
                            PYCO_SCRIPT_ASSERT(uses.writes[write] < slots, "a slot the walk writes is the function's");
                            if (d.written[uses.writes[write]] == _UNWRITTEN)
                            {
                                d.written[uses.writes[write]] = level;
                                d.log[logged++] = uses.writes[write];
                            }
                        }
                        _walk(verifier, index, instruction, frame);
                    }
                    entering = false;
                    continue;
                }
                // Its next child, or its subtree left: the slots its level set unwritten again.
                uint32_t next = d.stack[depth - 2];
                if (d.first_child[block] + next < d.first_child[block + 1])
                {
                    d.stack[depth - 2]++;
                    d.stack[depth++] = d.children[d.first_child[block] + next];
                    d.stack[depth++] = 0;
                    d.stack[depth++] = logged; // the child's log starts here
                    entering = true;
                    continue;
                }
                while (logged > 0 && d.written[d.log[logged - 1]] == level)
                {
                    d.written[d.log[--logged]] = _UNWRITTEN;
                }
                d.placed[block] = 0;
                depth -= 3;
            }
            _check_joined(verifier, index, blocks, &d, first_result, &first_violation, &first_rule);
            if (first_violation != UINT32_MAX)
            {
                return _rejected(verifier, first_rule, index, first_violation);
            }
            return true;
        }

        // ---- the element references' pins (plans/005-data 06 R4, R43) ----------------------------------------------

        // A target's place, exact to its bytes (R43): its root word (a frame slot, a program constant, an element's
        // storage), its offset in the root and its size. The program's constants are all one root, which nothing
        // writes.
        struct _place_t
        {
            uint32_t root;
            uint64_t offset;
            uint64_t size;
        };

        static _place_t _place_of(const _verifier_t *verifier, const _function_record_t &record, uint32_t target)
        {
            if (target < record.slots_count)
            {
                return {.root = target, .offset = 0, .size = verifier->layouts.data[verifier->slots[record.slots_first + target].record].size};
            }
            const uint32_t *words = verifier->field_targets.data + _FIELD_WORDS * (target - record.slots_count);
            return {.root = words[0], .offset = words[2], .size = verifier->layouts.data[_field_target_record(verifier, target - record.slots_count)].size};
        }

        // Two places overlap when their roots are one and their bytes meet; an element's storage meets nothing in the
        // frame, and every element of one array is one place.
        static bool _places_meet(const _place_t &first, const _place_t &second)
        {
            return first.root == second.root && first.offset < second.offset + second.size && second.offset < first.offset + first.size;
        }

        // Whether two references' own places meet.
        static bool _targets_meet(const _verifier_t *verifier, const _function_record_t &record, uint32_t first, uint32_t second)
        {
            return _places_meet(_place_of(verifier, record, first), _place_of(verifier, record, second));
        }

        // A record pushed, stored or inserted into an array from a place that holds the array's word, or a word of a
        // storage the array lies in (06 R25, AQ227): the row makes the array's storage its own first, so such a source
        // is the storage's one holder, and the copy would put a word naming the storage inside it, a storage reaching
        // itself. Any other source is apart from the chain, or shares a storage the row copies first, so nothing it
        // holds is the destination. The array's chain is walked place by place, each against the source's bytes.
        static bool _source_meets_destination(const _verifier_t *verifier, const _function_record_t &record, _state_t array, _state_t source)
        {
            if (!_is_reference(array) || !_is_reference(source))
            {
                return false;
            }
            _place_t from = _place_of(verifier, record, _target_of(source));
            if (from.root == _CONSTANT_SLOT)
            {
                return false;
            }
            for (uint32_t at = _target_of(array); at != UINT32_MAX; at = _chain_next(verifier, record, at))
            {
                if (_places_meet(from, _place_of(verifier, record, at)))
                {
                    return true;
                }
            }
            return false;
        }

        // What a row does to a place one of its references names (R43.2): writes or moves through it, or passes it by
        // `&mutable` (refused under either pin); binds an element of it for writing (refused under a pin bound for
        // reading alone, AQ623); copies or retains it, or passes it by `&` (refused under a writable pin alone, AQ209's
        // invariant).
        enum class _pin_touch_t : uint8_t
        {
            writes,
            binds_mutable,
            refers_mutable,
            copies,
            refers,
        };

        struct _pin_use_t
        {
            uint8_t register_index;
            _pin_touch_t touch;
            // A scalar's store through a reference (`store_through`) writes its own bytes alone, at `offset` in the
            // reference's place, `size` of them: a scalar beside a pinned array in one struct is no write of it (R43).
            bool narrowed;
            uint64_t offset;
            uint64_t size;
        };

        // A row's uses of the places its references name, at most a call's FRAME_REGISTERS_MAXIMUM; their count. A
        // call's address arguments by their parameters' modes; every other row by its `writes` (written_references) and
        // the source it retains (`retained_of`'s closed table: AQ209's invariant, AQ214).
        static uint32_t _pin_uses(const _verifier_t *verifier, const instruction_t &instruction, _pin_use_t *uses)
        {
            const opcode_info_t &info = opcode_info(instruction.opcode);
            uint32_t count = 0;
            if (_is_call(info.format))
            {
                // A call through a function value reads its value's slot, which no pin bars (006/01 R1): a function
                // value is no element's place. A member call's interface slot may be an element's, referred to as a `&`
                // argument is, or as a `&mutable` one by a `mutable` member, which makes its block its own (006/02 R6);
                // its arguments follow its receiver's register.
                _call_view_t view = _call_view(verifier, instruction);
                uint32_t first = info.format == format_t::member_call ? 1 : 0;
                uint32_t ordinal = 0;
                for (uint32_t slot = 0; slot + first < instruction.b; slot++)
                {
                    if (view.types[slot] != static_cast<uint8_t>(type_t::address))
                    {
                        continue;
                    }
                    bool mutable_parameter = _view_writable(view, slot, ordinal++);
                    uses[count++] = {.register_index = static_cast<uint8_t>(instruction.a + first + slot), .touch = mutable_parameter ? _pin_touch_t::refers_mutable : _pin_touch_t::refers, .narrowed = false, .offset = 0, .size = 0};
                }
                if (info.format == format_t::member_call)
                {
                    bool writes_receiver = instruction.opcode == opcode_t::member_call_mutable;
                    uses[count++] = {.register_index = instruction.d, .touch = writes_receiver ? _pin_touch_t::refers_mutable : _pin_touch_t::refers, .narrowed = false, .offset = 0, .size = 0};
                }
                return count;
            }
            if (info.format == format_t::frame_release)
            {
                // The one use of a place no register refers to, which the walk finds by the row's own offset (07-8).
                uses[count++] = {.register_index = 0, .touch = _pin_touch_t::writes, .narrowed = false, .offset = 0, .size = 0};
                return count;
            }
            uint8_t written[2] = {};
            uint32_t written_count = written_references(instruction, written);
            // A writable span's make binds its source for writing as a writable element's reference does its array
            // (005/07 R23, R27), and a read one refers to it as a `&` argument does.
            bool binding = instruction.opcode == opcode_t::array_element_mutable || instruction.opcode == opcode_t::fixed_element_mutable || instruction.opcode == opcode_t::map_value_element_mutable ||
                           instruction.opcode == opcode_t::span_element_mutable || instruction.opcode == opcode_t::span_make_mutable || instruction.opcode == opcode_t::span_slice_mutable ||
                           instruction.opcode == opcode_t::optional_value_mutable;
            bool scalar_store = instruction.opcode == opcode_t::store_through;
            // A function value's make refers to its captures as a `&` argument does (006/01 R5).
            if (instruction.opcode == opcode_t::span_make || instruction.opcode == opcode_t::span_slice || instruction.opcode == opcode_t::function_make_captures)
            {
                uses[count++] = {.register_index = instruction.b, .touch = _pin_touch_t::refers, .narrowed = false, .offset = 0, .size = 0};
            }
            for (uint32_t which = 0; which < written_count; which++)
            {
                uses[count++] = {.register_index = written[which],
                                 .touch = binding ? _pin_touch_t::binds_mutable : _pin_touch_t::writes,
                                 .narrowed = scalar_store,
                                 .offset = scalar_store ? instruction.word : 0,
                                 .size = scalar_store && instruction.c < TYPE_COUNT ? scalar_layout(static_cast<type_t>(instruction.c)).size : 0};
            }
            // The source a row retains, by the closed table (`retained_of`, AQ214).
            retains_t retained = retained_of(instruction);
            if (retained == retains_t::a || retained == retains_t::b || retained == retains_t::b_and_c)
            {
                uses[count++] = {.register_index = retained == retains_t::a ? instruction.a : instruction.b, .touch = _pin_touch_t::copies, .narrowed = false, .offset = 0, .size = 0};
            }
            if (retained == retains_t::b_and_c)
            {
                uses[count++] = {.register_index = instruction.c, .touch = _pin_touch_t::copies, .narrowed = false, .offset = 0, .size = 0};
            }
            return count;
        }

        // A register's liveness bit in a set of `words` 64-bit words.
        static bool _live(const uint64_t *set, uint32_t register_index)
        {
            return (set[register_index / 64] >> (register_index % 64) & 1) != 0;
        }

        // `set` taken back over one row, from after it to before it: what it writes, and a call's clobbered window,
        // dead; what it reads live.
        static void _live_before(const instruction_t &instruction, uint32_t frame_size, uint64_t *set)
        {
            registers_t registers = {};
            registers_of(instruction, &registers);
            for (uint32_t write = 0; write < registers.write_count; write++)
            {
                set[registers.writes[write] / 64] &= ~(1ull << (registers.writes[write] % 64));
            }
            for (uint32_t clobbered = registers.clobber < 0 ? frame_size : static_cast<uint32_t>(registers.clobber); clobbered < frame_size; clobbered++)
            {
                set[clobbered / 64] &= ~(1ull << (clobbered % 64));
            }
            for (uint32_t read = 0; read < registers.read_count; read++)
            {
                set[registers.reads[read] / 64] |= 1ull << (registers.reads[read] % 64);
            }
        }

        // A block's rows' first words, in `pin_starts`; their count.
        static uint32_t _block_rows(_verifier_t *verifier, uint32_t index, uint32_t block)
        {
            core::clear(&verifier->pin_starts);
            instruction_t instruction = {};
            uint32_t words = 0;
            for (uint32_t at = verifier->block_first.data[block]; at < verifier->block_first.data[block + 1]; at += words)
            {
                PYCO_SCRIPT_UNUSED(_decoded(verifier, index, at, &instruction, &words));
                if (!core::push(&verifier->pin_starts, at))
                {
                    verifier->refused = true;
                    return 0;
                }
            }
            return verifier->pin_starts.count;
        }

        // The record a root holds: a frame slot's, or an element's storage's, its array's or fixed array's element, its
        // map's value (07 R7) or its optional's (006/05, AQ626); a program constant is never pinned, UINT32_MAX.
        static uint32_t _root_record(const _verifier_t *verifier, const _function_record_t &record, uint32_t root)
        {
            if (root == _CONSTANT_SLOT)
            {
                return UINT32_MAX;
            }
            if ((root & _ELEMENT_TARGET) != 0)
            {
                uint32_t holder = verifier->place_nodes.data[root & ~_ELEMENT_TARGET].record;
                if (_is_optional(verifier, holder))
                {
                    return _optional_value_record(verifier, holder);
                }
                if (verifier->payload_enumerations.data[holder] != NO_RECORD)
                {
                    return holder; // a case's payload, in the place that its own record names (`_payload_target`)
                }
                uint32_t element = _fields_of(verifier, holder).data[_is_map(verifier, holder) ? 1 : 0];
                return element >= RECORD_BASE ? element - RECORD_BASE : UINT32_MAX;
            }
            return verifier->slots[record.slots_first + root].record;
        }

        static uint32_t _target_record_of(const _verifier_t *verifier, const _function_record_t &record, uint32_t target)
        {
            return target < record.slots_count ? verifier->slots[record.slots_first + target].record : _field_target_record(verifier, target - record.slots_count);
        }

        // The field of `holder` holding `size` bytes from `offset` in it, one level down, when it is a record: its
        // offset in `holder` and its record, by a binary search over a struct's fields or a division over a fixed
        // array's elements. False at a leaf: a scalar's bytes, an array's word, an enum's union, or bytes no one field
        // holds; and at every record whose bytes hold no fields by its shape, a word's, a view's, a function value's or
        // an interface value's pair, whose fields are no places (AQ437, AQ441: the third search by offset).
        static bool _holding_field(const _verifier_t *verifier, uint32_t holder, uint64_t offset, uint64_t size, uint64_t *at, uint32_t *inner)
        {
            if (_is_enumeration(verifier, holder) || !_holds_fields(verifier, holder))
            {
                return false;
            }
            core::view_t<const uint32_t> fields = _fields_of(verifier, holder);
            if (_is_fixed(verifier, holder))
            {
                uint32_t element = fields.data[0];
                uint64_t stride = _type_size(verifier, element);
                uint64_t index = stride == 0 ? 0 : offset / stride;
                if (element < TYPE_COUNT || stride == 0 || index >= _fixed_length(verifier, holder) || offset % stride + size > stride)
                {
                    return false;
                }
                *at = index * stride;
                *inner = element - RECORD_BASE;
                return true;
            }
            uint32_t low = 0;
            uint32_t high = fields.count;
            while (low < high)
            {
                uint32_t middle = low + (high - low) / 2;
                if (_offset_of(verifier, holder, middle) <= offset)
                {
                    low = middle + 1;
                }
                else
                {
                    high = middle;
                }
            }
            if (low == 0 || fields.data[low - 1] < TYPE_COUNT)
            {
                return false;
            }
            *at = _offset_of(verifier, holder, low - 1);
            *inner = fields.data[low - 1] - RECORD_BASE;
            return offset + size <= *at + verifier->layouts.data[*inner].size;
        }

        // How the row that made an element's reference bound it, for its array's pin (R43, AQ623). The array it was
        // bound in and every place past it are pinned: a writable row's reference was reached by writable rows alone,
        // so all of them for writing; a reading row's pins its array for reading, and past it each array as its own row
        // bound it, `outer_writable` when all of those bound for writing. So an array's storage bound for writing,
        // which that binding made the array's own, is never told as one that may be shared.
        enum class _pin_t : uint8_t
        {
            read,
            outer_writable,
            writable,
        };

        // Which pins a use is refused under.
        enum class _under_t : uint8_t
        {
            read,
            writable,
            either,
        };

        static bool _is_outer_writable(const _verifier_t *verifier, const _function_record_t &record, uint32_t target)
        {
            uint32_t base = _target_base(verifier, record, target);
            return base != _CONSTANT_SLOT && (base & _ELEMENT_TARGET) != 0 && (base & _OUTER_WRITABLE) != 0;
        }

        // A reference's own pin, on its chain's next place.
        static _pin_t _pin_of(const _verifier_t *verifier, const _function_record_t &record, _state_t state)
        {
            return _is_reached_writable(verifier, record, state) ? _pin_t::writable : _is_outer_writable(verifier, record, _target_of(state)) ? _pin_t::outer_writable : _pin_t::read;
        }

        // The pin a place pinned by `pin` puts on its own chain's next.
        static _pin_t _pin_past(const _verifier_t *verifier, const _function_record_t &record, uint32_t target, _pin_t pin)
        {
            return pin != _pin_t::read ? _pin_t::writable : _is_outer_writable(verifier, record, target) ? _pin_t::outer_writable : _pin_t::read;
        }

        static bool _is_under(_pin_t pin, _under_t under)
        {
            return under == _under_t::either || (pin == _pin_t::writable) == (under == _under_t::writable);
        }

        // `read` pins and `writable` ones (each 1, 0 or -1) counted at the place `target` names and at each place of
        // its root's layout it lies in, down from the root: at most RECORD_DEPTH_MAXIMUM nodes, each by a binary
        // search. False when a node was refused.
        static bool _count_place(_verifier_t *verifier, const _function_record_t &record, uint32_t target, int32_t read, int32_t writable)
        {
            _place_t place = _place_of(verifier, record, target);
            uint32_t place_record = _target_record_of(verifier, record, target);
            uint32_t holder = _root_record(verifier, record, place.root);
            uint64_t at = 0;
            bool found = false;
            for (uint32_t level = 0; level <= RECORD_DEPTH_MAXIMUM && holder != UINT32_MAX && !found; level++)
            {
                uint32_t node = _place_node(verifier, place.root, at, holder, true);
                if (node == UINT32_MAX)
                {
                    return false;
                }
                _place_node_t &counted = verifier->place_nodes.data[node];
                counted.below_read = static_cast<uint32_t>(static_cast<int32_t>(counted.below_read) + read);
                counted.below_writable = static_cast<uint32_t>(static_cast<int32_t>(counted.below_writable) + writable);
                found = at == place.offset && holder == place_record;
                if (found)
                {
                    counted.self_read = static_cast<uint32_t>(static_cast<int32_t>(counted.self_read) + read);
                    counted.self_writable = static_cast<uint32_t>(static_cast<int32_t>(counted.self_writable) + writable);
                    break;
                }
                uint64_t inner_at = 0;
                uint32_t inner = 0;
                if (!_holding_field(verifier, holder, place.offset - at, place.size, &inner_at, &inner))
                {
                    break;
                }
                at += inner_at;
                holder = inner;
            }
            PYCO_SCRIPT_ASSERT(found, "a pinned place lies in its root's layout");
            return true;
        }

        // A pin put on the place `target` names (`sign` 1) or taken off it (-1), and carried down its chain. A target's
        // counts are the pins that come by it, a reference's and one from each pinned target whose chain's next it is.
        // Its place is counted for reading while a read or an outer-writable one stands, for writing while a writable
        // one does; and it pins its own next (`_pin_past`) for writing while an outer-writable or a writable one
        // stands, and as its own row bound it while a read one does. So a change goes on only where a count moves
        // between zero and not, one kind of it alone, and a chain built a level at a time costs each level once. A
        // chain that comes to a program constant ends there with nothing counted: no row writes one, so no pin on it
        // would refuse any (006/05 R16).
        static bool _raise(_verifier_t *verifier, const _function_record_t &record, uint32_t target, _pin_t pin, int32_t sign)
        {
            for (uint32_t pinned = target; pinned != UINT32_MAX && _place_of(verifier, record, pinned).root != _CONSTANT_SLOT;)
            {
                uint32_t had = verifier->pin_counts.count;
                if (pinned >= had)
                {
                    if (!core::reserve_grown(&verifier->pin_counts, pinned + 1) || !core::resize(&verifier->pin_counts, pinned + 1))
                    {
                        verifier->refused = true;
                        return false;
                    }
                    for (uint32_t at = had; at < verifier->pin_counts.count; at++)
                    {
                        verifier->pin_counts.data[at] = {};
                    }
                }
                uint32_t(&bound)[3] = verifier->pin_counts.data[pinned].bound;
                uint32_t &moved = bound[static_cast<uint32_t>(pin)];
                bool read_was = bound[0] + bound[1] > 0;
                bool past_was = pin == _pin_t::read ? bound[0] > 0 : bound[1] + bound[2] > 0;
                moved = static_cast<uint32_t>(static_cast<int32_t>(moved) + sign);
                bool read = bound[0] + bound[1] > 0;
                bool past = pin == _pin_t::read ? bound[0] > 0 : bound[1] + bound[2] > 0;
                bool writable = pin == _pin_t::writable && moved == (sign > 0 ? 1u : 0u);
                if ((read != read_was || writable) && !_count_place(verifier, record, pinned, read != read_was ? sign : 0, writable ? sign : 0))
                {
                    return false;
                }
                if (past == past_was)
                {
                    return true;
                }
                pin = _pin_past(verifier, record, pinned, pin);
                pinned = _chain_next(verifier, record, pinned);
            }
            return true;
        }

        // Whether a use of `size` bytes at `offset` in `root` meets a pin it is refused under: a pinned place holding
        // the use, found down the use's path from its root by the node's own count, or one inside a node whose bytes
        // the use covers whole. A dynamic array's word is a leaf, which a use reaching it covers whole, but a fixed
        // array's place is not: codegen reads, writes and refers to an element at a constant index as a field of the
        // fixed array's place (opcodes.inc, 06 R2), so a use narrower than the place is inside it, and only the node's
        // own count answers it. The bytes meet exactly where `_places_meet` says they do. The walk stops where nothing
        // below is pinned.
        static bool _meets_pin(_verifier_t *verifier, const _function_record_t &record, uint32_t root, uint64_t offset, uint64_t size, _under_t under)
        {
            uint32_t holder = _root_record(verifier, record, root);
            uint64_t at = 0;
            for (uint32_t level = 0; level <= RECORD_DEPTH_MAXIMUM && holder != UINT32_MAX; level++)
            {
                uint32_t node = _place_node(verifier, root, at, holder, false);
                if (node == UINT32_MAX)
                {
                    return false;
                }
                const _place_node_t &counted = verifier->place_nodes.data[node];
                uint32_t below = (under != _under_t::writable ? counted.below_read : 0) + (under != _under_t::read ? counted.below_writable : 0);
                uint32_t self = (under != _under_t::writable ? counted.self_read : 0) + (under != _under_t::read ? counted.self_writable : 0);
                if (self > 0)
                {
                    return true; // a pinned place holds the use
                }
                if (size > 0 && at == offset && size == verifier->layouts.data[holder].size)
                {
                    return below > 0; // one inside it
                }
                uint64_t inner_at = 0;
                uint32_t inner = 0;
                if (below == 0 || !_holding_field(verifier, holder, offset - at, size, &inner_at, &inner))
                {
                    return false;
                }
                at += inner_at;
                holder = inner;
            }
            return false;
        }

        // A chain whose pins wait to be lowered: a register's old one, once its new one is raised.
        struct _pin_lowered_t
        {
            uint32_t target;
            _pin_t pin;
        };

        // Register `index`'s pins made `target`'s (an element storage's reference; UINT32_MAX for none), when they
        // differ: the new chain's first place raised now, carried down its chain by `_raise`, and the old chain kept in
        // `lowered` to be lowered once every register a resync moves is raised (`_lower`). A raise before a lower stops
        // where the old chain still holds a place, so a chain built a level at a time, its last level read as the next
        // is written, moves one place a level, whichever register or order the resync takes.
        static bool _hold(_verifier_t *verifier, const _function_record_t &record, uint32_t *held, _pin_t *held_pin, uint32_t index, uint32_t target, _pin_t pin, _pin_lowered_t *lowered, uint32_t *lowered_count)
        {
            if (held[index] == target && (target == UINT32_MAX || held_pin[index] == pin))
            {
                return true;
            }
            if (held[index] != UINT32_MAX)
            {
                lowered[(*lowered_count)++] = {.target = held[index], .pin = held_pin[index]};
            }
            held[index] = target;
            held_pin[index] = pin;
            return target == UINT32_MAX || _raise(verifier, record, _chain_next(verifier, record, target), pin, 1);
        }

        // The chains `_hold` kept, lowered, and the list emptied.
        static bool _lower(_verifier_t *verifier, const _function_record_t &record, _pin_lowered_t *lowered, uint32_t *lowered_count)
        {
            bool kept = true;
            for (uint32_t at = 0; at < *lowered_count && kept; at++)
            {
                kept = _raise(verifier, record, _chain_next(verifier, record, lowered[at].target), lowered[at].pin, -1);
            }
            *lowered_count = 0;
            return kept;
        }

        // The tests' audit (AQ216): no place counts a pin, as at a function's checks' start and end.
        static void _audit_nothing_counted(const _verifier_t *verifier)
        {
            for (uint32_t node = 0; verifier->audit_pins && node < verifier->place_nodes.count; node++)
            {
                const _place_node_t &counted = verifier->place_nodes.data[node];
                if (counted.self_read != 0 || counted.self_writable != 0 || counted.below_read != 0 || counted.below_writable != 0)
                {
                    ::pyco_script::_assert_failed(__FILE__, __LINE__, "nothing counted", "the places hold no count of another function's or of a walk ended");
                }
            }
        }

        // A call's reference arguments held apart (06 R43.3, 11's E0511), each place against every other's own: each is
        // asked of the places' counts (`_meets_pin`) for those of the arguments before it, any of them when it is
        // writable and a writable one's when it is not, then counted there (`_count_place`), and every one taken off
        // after, the counts as they were. A call costs its arguments, each a path's steps; the tests' audit holds the
        // answer to every pair walked (`_places_meet`). A program constant is never written, so it overlaps nothing a
        // writable argument names; it is passed over. False when a node was refused (`refused`), `*overlap` whether two
        // meet.
        static bool _arguments_meet(_verifier_t *verifier, uint32_t index, const uint32_t *targets, const uint8_t *writable, uint32_t count, bool *overlap)
        {
            const _function_record_t &record = verifier->records[index];
            *overlap = false;
            uint32_t counted = 0;
            bool kept = true;
            for (; counted < count && kept && !*overlap; counted++)
            {
                _place_t place = _place_of(verifier, record, targets[counted]);
                if (place.root == _CONSTANT_SLOT)
                {
                    continue;
                }
                *overlap = _meets_pin(verifier, record, place.root, place.offset, place.size, writable[counted] != 0 ? _under_t::either : _under_t::writable);
                kept = *overlap || _count_place(verifier, record, targets[counted], writable[counted] != 0 ? 0 : 1, writable[counted] != 0 ? 1 : 0);
            }
            // Each place counted taken off, the last argument's only when it was counted.
            uint32_t taken = *overlap || !kept ? counted - 1 : counted;
            for (uint32_t at = 0; at < taken && kept; at++)
            {
                kept = _place_of(verifier, record, targets[at]).root == _CONSTANT_SLOT || _count_place(verifier, record, targets[at], writable[at] != 0 ? 0 : -1, writable[at] != 0 ? -1 : 0);
            }
            return kept;
        }

        // What register `index` pins with `set` live and `frame` its states: a live reference into an element's
        // storage.
        static uint32_t _pinning(const _verifier_t *verifier, const _function_record_t &record, const uint64_t *set, const _state_t *frame, uint32_t index)
        {
            _state_t held = frame[index];
            if (!_live(set, index) || !_is_reference(held))
            {
                return UINT32_MAX;
            }
            uint32_t target = _target_of(held);
            return _chain_next(verifier, record, target) != UINT32_MAX ? target : UINT32_MAX;
        }

        // A caller's span slot (005/07 R27, R28) and a caller's function value's (plans/006-abstraction 01 R1, R5): a
        // memory slot of a span's or a function value's record, made by a make (a span's slice too) into it and
        // consumed by the first call passing it (a call through it among them) or the first slice made from it, in one
        // block. A span's source is pinned from its make to its consumer, read or writable as the span is; a function
        // value's captures slot is pinned read-only, so no write refills it while a value made from it may still be
        // called, and a value with no captures pins nothing. A block's made values are at most a call's arguments,
        // since one call ends the block and a slice consumes one as it makes one; one more is refused at once, so the
        // list is a frame's and its searches bounded.
        struct _span_made_t
        {
            uint32_t slot;
            uint32_t source; // the target the span views, or the function value's captures; UINT32_MAX for none
            bool writable;
            _pin_t pin; // its source's
            bool function; // a function value's, else a span's
        };

        constexpr uint32_t _SPANS_MADE_MAXIMUM = PARAMETERS_MAXIMUM;

        // The span's or function value's memory slot register `register_index` refers to, or UINT32_MAX.
        static uint32_t _span_slot(const _verifier_t *verifier, const _function_record_t &record, const _state_t *frame, uint32_t register_index)
        {
            _state_t state = frame[register_index];
            if (!_is_reference(state))
            {
                return UINT32_MAX;
            }
            uint32_t target = _target_of(state);
            return target < _memory_slot_count(verifier, record) && _is_view(verifier, verifier->slots[record.slots_first + target].record) ? target : UINT32_MAX;
        }

        // Whether a made slot is a function value's: its record's kind.
        static bool _function_slot(const _verifier_t *verifier, const _function_record_t &record, uint32_t slot)
        {
            return _is_function_value(verifier, verifier->slots[record.slots_first + slot].record);
        }

        // A made value's pin on its source raised (`sign` 1) or lowered (-1); a function value with no captures has
        // none.
        static bool _pin_span(_verifier_t *verifier, const _function_record_t &record, const _span_made_t &made, int32_t sign)
        {
            return made.source == UINT32_MAX || _place_of(verifier, record, made.source).root == _CONSTANT_SLOT || _raise(verifier, record, made.source, made.pin, sign);
        }

        static uint32_t _span_made_at(const _span_made_t *made, uint32_t count, uint32_t slot)
        {
            for (uint32_t at = 0; at < count; at++)
            {
                if (made[at].slot == slot)
                {
                    return at;
                }
            }
            return UINT32_MAX;
        }

        // A made slot consumed by a call: refused when no make of the block made it, a span made read-only for a
        // `&mutable` parameter; its pin lowered and its entry taken out.
        static bool _consume(_verifier_t *verifier, uint32_t index, uint32_t at, const _function_record_t &record, uint32_t passed, bool writable, _span_made_t *made, uint32_t *made_count)
        {
            uint32_t consumed = _span_made_at(made, *made_count, passed);
            if (consumed == UINT32_MAX)
            {
                return _rejected(verifier, _function_slot(verifier, record, passed) ? rule_t::function_unmade : rule_t::span_unmade, index, at);
            }
            if (!made[consumed].function && writable && !made[consumed].writable)
            {
                return _rejected(verifier, rule_t::span_writable, index, at);
            }
            if (!_pin_span(verifier, record, made[consumed], -1))
            {
                return false;
            }
            made[consumed] = made[--*made_count];
            return true;
        }

        // Whether `place` meets a pin of the chain from `target`, pinned by `pin`, that a use is refused under, each
        // place walked with the pin that reaches it.
        static bool _chain_meets(const _verifier_t *verifier, const _function_record_t &record, const _place_t &place, uint32_t target, _pin_t pin, _under_t under)
        {
            for (uint32_t pinned = target; pinned != UINT32_MAX; pinned = _chain_next(verifier, record, pinned))
            {
                if (_is_under(pin, under) && _places_meet(place, _place_of(verifier, record, pinned)))
                {
                    return true;
                }
                pin = _pin_past(verifier, record, pinned, pin);
            }
            return false;
        }

        // The audit's oracle, the walk the counts replaced: whether `place` meets a pin of a live register, read whole,
        // or of a made span (R27) but `left_out`, UINT32_MAX for none.
        static bool _walk_meets(const _verifier_t *verifier, const _function_record_t &record, const uint64_t *set, const _state_t *frame, uint32_t frame_size, const _place_t &place, _under_t under, const _span_made_t *made,
                                uint32_t made_count, uint32_t left_out)
        {
            for (uint32_t span = 0; span < made_count; span++)
            {
                bool asked = span != left_out && made[span].source != UINT32_MAX && _place_of(verifier, record, made[span].source).root != _CONSTANT_SLOT;
                if (asked && _chain_meets(verifier, record, place, made[span].source, made[span].pin, under))
                {
                    return true;
                }
            }
            for (uint32_t index = 0; index < frame_size; index++)
            {
                _state_t held = frame[index];
                if (_live(set, index) && _is_reference(held) && _chain_meets(verifier, record, place, _chain_next(verifier, record, _target_of(held)), _pin_of(verifier, record, held), under))
                {
                    return true;
                }
            }
            return false;
        }

        // Whether the source of a made value a call passes, held as a use of its parameter's kind, meets a pin (AQ624):
        // a live reference's into it, at any level, or another made value's, its own left out while it is asked. The
        // reference's own place is held to the value's pins as every use is; this is the other way, a writable span of
        // an array beside a reference to one of its elements, which a read binding under the span's pin makes.
        static bool _source_meets(_verifier_t *verifier, const _function_record_t &record, const uint64_t *set, const _state_t *frame, uint32_t frame_size, const _span_made_t *made, uint32_t made_count, uint32_t which,
                                  bool writable, bool *meets)
        {
            *meets = false;
            if (made[which].source == UINT32_MAX)
            {
                return true;
            }
            _place_t place = _place_of(verifier, record, made[which].source);
            if (!_pin_span(verifier, record, made[which], -1))
            {
                return false;
            }
            _under_t under = writable ? _under_t::either : _under_t::writable;
            *meets = _meets_pin(verifier, record, place.root, place.offset, place.size, under);
            if (verifier->audit_pins && *meets != _walk_meets(verifier, record, set, frame, frame_size, place, under, made, made_count, which))
            {
                ::pyco_script::_assert_failed(__FILE__, __LINE__, "*meets == _walk_meets(...)", "the pins' counts answer for a made value's source as the live references read whole");
            }
            return _pin_span(verifier, record, made[which], 1);
        }

        // A row's part in its block's made values (R27, 006/01 R5), once its uses are held to the pins: a make or a
        // slice makes its slot, a slice from a made span consuming it and taking over its pin; a call consumes each
        // made value it passes, each source apart from every reference and every other made value first (AQ624),
        // lowering its pin, a `&mutable` parameter taking a writable span alone, and a call through a function value
        // the one it calls when that is made; a move carries a reference as it is; and no other row reads a span's or
        // a function value's memory slot. Every row that could read a function value's slot is refused by its record
        // first (`reference_record`, `record_index`), so the walk's own refusal of one names that rule, and no rule of
        // its own is left that no program reaches.
        static bool _check_span_slots(_verifier_t *verifier, uint32_t index, uint32_t at, const instruction_t &instruction, const uint64_t *set, const _state_t *frame, uint32_t frame_size, _span_made_t *made,
                                      uint32_t *made_count)
        {
            const _function_record_t &record = verifier->records[index];
            opcode_t opcode = instruction.opcode;
            bool make = opcode == opcode_t::span_make || opcode == opcode_t::span_make_mutable;
            bool slice = opcode == opcode_t::span_slice || opcode == opcode_t::span_slice_mutable;
            bool function = opcode == opcode_t::function_make || opcode == opcode_t::function_make_captures;
            if (make || slice || function)
            {
                // `reference_record` held `a` to a span's or a function value's memory slot whole, and a function
                // value's captures to a struct's memory slot whole.
                bool captures = opcode == opcode_t::function_make_captures;
                _span_made_t making = {.slot = _span_slot(verifier, record, frame, instruction.a),
                                       .source = function && !captures ? UINT32_MAX : _target_of(frame[instruction.b]),
                                       .writable = opcode == opcode_t::span_make_mutable || opcode == opcode_t::span_slice_mutable,
                                       .pin = _pin_t::read,
                                       .function = function};
                PYCO_SCRIPT_ASSERT(making.slot != UINT32_MAX, "a span or a function value is made into a memory slot of its own (reference_record)");
                uint32_t from = function && !captures ? UINT32_MAX : _span_slot(verifier, record, frame, instruction.b);
                uint32_t consumed = UINT32_MAX;
                if (from != UINT32_MAX)
                {
                    if (make || function)
                    {
                        return _rejected(verifier, function ? rule_t::reference_record : rule_t::span_touched, index, at);
                    }
                    consumed = _span_made_at(made, *made_count, from);
                    if (consumed == UINT32_MAX)
                    {
                        return _rejected(verifier, _function_slot(verifier, record, from) ? rule_t::reference_record : rule_t::span_unmade, index, at);
                    }
                    if (made[consumed].function)
                    {
                        return _rejected(verifier, rule_t::reference_record, index, at);
                    }
                    if (making.writable && !made[consumed].writable)
                    {
                        return _rejected(verifier, rule_t::span_writable, index, at);
                    }
                    making.source = made[consumed].source;
                }
                // Its source's pin: for writing as it is; for reading, as the reference or the span it was made from
                // reached the places past it.
                bool reached = consumed != UINT32_MAX ? made[consumed].pin != _pin_t::read : making.source != UINT32_MAX && _is_reached_writable(verifier, record, frame[instruction.b]);
                making.pin = making.writable ? _pin_t::writable : reached ? _pin_t::outer_writable : _pin_t::read;
                if (_span_made_at(made, *made_count, making.slot) != UINT32_MAX)
                {
                    return _rejected(verifier, function ? rule_t::function_remade : rule_t::span_remade, index, at);
                }
                if (consumed == UINT32_MAX && *made_count == _SPANS_MADE_MAXIMUM)
                {
                    return _rejected(verifier, function ? rule_t::function_unconsumed : rule_t::span_unconsumed, index, at);
                }
                if (!_pin_span(verifier, record, making, 1))
                {
                    return false;
                }
                if (consumed != UINT32_MAX)
                {
                    if (!_pin_span(verifier, record, made[consumed], -1))
                    {
                        return false;
                    }
                    made[consumed] = made[--*made_count];
                }
                made[(*made_count)++] = making;
                return true;
            }
            format_t format = opcode_info(opcode).format;
            if (_is_call(format))
            {
                // A member call's arguments follow its receiver's register (006/02 R6); its interface slot is an
                // interface's record, no span's or function value's (call_member), so nothing made is consumed by it.
                _call_view_t view = _call_view(verifier, instruction);
                uint32_t first = format == format_t::member_call ? 1 : 0;
                uint32_t ordinal = 0;
                for (uint32_t slot = 0; slot + first < instruction.b && *made_count > 0; slot++)
                {
                    if (view.types[slot] != static_cast<uint8_t>(type_t::address))
                    {
                        continue;
                    }
                    bool writable = _view_writable(view, slot, ordinal++);
                    uint32_t passed = _span_slot(verifier, record, frame, instruction.a + first + slot);
                    uint32_t which = passed == UINT32_MAX ? UINT32_MAX : _span_made_at(made, *made_count, passed);
                    bool meets = false;
                    if (which != UINT32_MAX && !_source_meets(verifier, record, set, frame, frame_size, made, *made_count, which, writable, &meets))
                    {
                        return false;
                    }
                    if (meets)
                    {
                        return _rejected(verifier, rule_t::argument_overlap, index, at);
                    }
                }
                ordinal = 0;
                for (uint32_t slot = 0; slot + first < instruction.b; slot++)
                {
                    if (view.types[slot] != static_cast<uint8_t>(type_t::address))
                    {
                        continue;
                    }
                    bool writable = _view_writable(view, slot, ordinal++);
                    uint32_t passed = _span_slot(verifier, record, frame, instruction.a + first + slot);
                    if (passed != UINT32_MAX && !_consume(verifier, index, at, record, passed, writable, made, made_count))
                    {
                        return false;
                    }
                }
                // The value it calls, when the caller made it: consumed as an argument's is. No argument is that value,
                // since an argument's record is its signature's slot's, a function value of an earlier signature, and
                // the value called is of this call's own (call_value), so `argument_reference` refused it first.
                if (format == format_t::call_function)
                {
                    uint32_t called = _span_slot(verifier, record, frame, instruction.d);
                    for (uint32_t slot = 0; slot < instruction.b && called != UINT32_MAX; slot++)
                    {
                        PYCO_SCRIPT_ASSERT(_span_slot(verifier, record, frame, instruction.a + slot) != called, "no argument is the value a call through a value calls (argument_reference)");
                    }
                    if (called != UINT32_MAX && !_consume(verifier, index, at, record, called, false, made, made_count))
                    {
                        return false;
                    }
                }
                return true;
            }
            if (opcode == opcode_t::move)
            {
                return true;
            }
            registers_t registers = {};
            registers_of(instruction, &registers);
            for (uint32_t read = 0; read < registers.read_count; read++)
            {
                uint32_t touched = _span_slot(verifier, record, frame, registers.reads[read]);
                if (touched != UINT32_MAX)
                {
                    return _rejected(verifier, _function_slot(verifier, record, touched) ? rule_t::reference_record : rule_t::span_touched, index, at);
                }
            }
            return true;
        }

        // The element references' pins (R43.2, by counts as ruled): the registers live into each row, by a backward
        // liveness over the blocks to a fixed point; each live register holding a reference into an element's storage
        // pins its chain's places, the array's and every one past it, read or writable as the reference is. The pins
        // are counts on the places' layout paths (`_raise`), kept as the walk goes: each register's resynced at a
        // block's start to its live-in state and after each row that reads, writes or clobbers it, so no count is
        // kept that the live sets do not give, which the tests' audit holds at every row. Each row's uses of the places
        // its references name are then held to the pins (`element_pinned`, `element_writable`), each by one path, and
        // its part in its block's spans to R27 (`_check_span_slots`). Run only for a function with an element row whose
        // element is no program constant's (`_in_constant`), a span's row or a span's memory slot. Nothing writes a
        // constant, so nothing pins it and the walk could refuse nothing: every reference into one is read-only, which
        // `_check_reads` holds each mutable row to before the walk. The tests' audit walks such a function too, where a
        // refusal is an assert. A call's reference arguments are held apart in `_check_reads`.
        static bool _check_pins(_verifier_t *verifier, uint32_t index, uint32_t blocks)
        {
            const _function_record_t &record = verifier->records[index];
            uint32_t frame_size = record.frame_size;
            uint32_t words = (frame_size + 63u) / 64u;
            if (!_zeroed(verifier, &verifier->pin_live, 2ull * blocks * words))
            {
                return false;
            }
            uint64_t *live_in = verifier->pin_live.data;
            uint64_t *live_out = verifier->pin_live.data + static_cast<uint64_t>(blocks) * words;
            instruction_t instruction = {};
            uint32_t decoded_words = 0;
            uint64_t set[FRAME_REGISTERS_MAXIMUM / 64] = {};
            for (bool changed = true; changed && !verifier->refused;)
            {
                changed = false;
                for (uint32_t block = blocks; block-- > 0;)
                {
                    uint32_t last = _block_last(verifier, block);
                    for (uint32_t word = 0; word < words; word++)
                    {
                        set[word] = 0;
                    }
                    for (uint32_t edge = verifier->first_successor.data[last]; edge < verifier->end_successor.data[last]; edge++)
                    {
                        uint32_t next = verifier->in_degree.data[verifier->successors.data[edge]];
                        for (uint32_t word = 0; word < words; word++)
                        {
                            set[word] |= live_in[static_cast<uint64_t>(next) * words + word];
                        }
                    }
                    for (uint32_t word = 0; word < words; word++)
                    {
                        live_out[static_cast<uint64_t>(block) * words + word] = set[word];
                    }
                    uint32_t rows = _block_rows(verifier, index, block);
                    for (uint32_t row = rows; row-- > 0;)
                    {
                        PYCO_SCRIPT_UNUSED(_decoded(verifier, index, verifier->pin_starts.data[row], &instruction, &decoded_words));
                        _live_before(instruction, frame_size, set);
                    }
                    for (uint32_t word = 0; word < words; word++)
                    {
                        changed = changed || live_in[static_cast<uint64_t>(block) * words + word] != set[word];
                        live_in[static_cast<uint64_t>(block) * words + word] = set[word];
                    }
                }
            }
            _state_t frame[FRAME_REGISTERS_MAXIMUM] = {};
            _pin_use_t uses[FRAME_REGISTERS_MAXIMUM + 3] = {};
            uint32_t held[FRAME_REGISTERS_MAXIMUM];
            _pin_t held_pin[FRAME_REGISTERS_MAXIMUM] = {};
            _pin_lowered_t lowered[FRAME_REGISTERS_MAXIMUM]; // each register's old chain at most once a resync
            uint32_t lowered_count = 0;
            _span_made_t made[_SPANS_MADE_MAXIMUM]; // the block's made spans (R27), none as a block enters
            uint32_t made_count = 0;
            for (uint32_t &none : held)
            {
                none = UINT32_MAX;
            }
            const uint64_t nothing_live[FRAME_REGISTERS_MAXIMUM / 64] = {};
            const uint64_t *ended = nothing_live; // the live set where the walk's counts stand: none before the first block
            for (uint32_t block = 0; block < blocks && !verifier->refused; block++)
            {
                // Each row's live-after set, from the block's live-out back, then the rows walked forward from the
                // block's entering states.
                uint32_t rows = _block_rows(verifier, index, block);
                if (!_zeroed(verifier, &verifier->pin_after, static_cast<uint64_t>(rows) * words))
                {
                    return false;
                }
                for (uint32_t word = 0; word < words; word++)
                {
                    set[word] = live_out[static_cast<uint64_t>(block) * words + word];
                }
                for (uint32_t row = rows; row-- > 0;)
                {
                    for (uint32_t word = 0; word < words; word++)
                    {
                        verifier->pin_after.data[static_cast<uint64_t>(row) * words + word] = set[word];
                    }
                    PYCO_SCRIPT_UNUSED(_decoded(verifier, index, verifier->pin_starts.data[row], &instruction, &decoded_words));
                    _live_before(instruction, frame_size, set);
                }
                // The pins as the block enters: a register resynced to its live-in state only where its state or its
                // liveness differs from the previous block's end, where the walk's counts stand, so a block that
                // follows another with the same live references costs a comparison a register.
                const _state_t *entering = &verifier->in_states.data[static_cast<uint64_t>(block) * frame_size];
                const uint64_t *entered = &live_in[static_cast<uint64_t>(block) * words];
                bool unmoved = memcmp(frame, entering, sizeof(_state_t) * frame_size) == 0 && memcmp(entered, ended, sizeof(uint64_t) * words) == 0;
                for (uint32_t register_index = 0; register_index < frame_size && !unmoved; register_index++)
                {
                    bool same = frame[register_index] == entering[register_index] && _live(entered, register_index) == _live(ended, register_index);
                    frame[register_index] = entering[register_index];
                    uint32_t target = same ? held[register_index] : _pinning(verifier, record, entered, frame, register_index);
                    if (!same && !_hold(verifier, record, held, held_pin, register_index, target, target != UINT32_MAX ? _pin_of(verifier, record, frame[register_index]) : _pin_t::read, lowered, &lowered_count))
                    {
                        return false;
                    }
                }
                if (!_lower(verifier, record, lowered, &lowered_count))
                {
                    return false;
                }
                ended = &live_out[static_cast<uint64_t>(block) * words];
                for (uint32_t row = 0; row < rows; row++)
                {
                    uint32_t at = verifier->pin_starts.data[row];
                    PYCO_SCRIPT_UNUSED(_decoded(verifier, index, at, &instruction, &decoded_words));
                    for (uint32_t word = 0; word < words; word++)
                    {
                        set[word] = verifier->pin_after.data[static_cast<uint64_t>(row) * words + word];
                    }
                    _live_before(instruction, frame_size, set);
                    // The audit holds on every preset, asserts on or off: it is the tests' switch, never a program's.
                    for (uint32_t register_index = 0; verifier->audit_pins && register_index < frame_size; register_index++)
                    {
                        if (held[register_index] != _pinning(verifier, record, set, frame, register_index))
                        {
                            ::pyco_script::_assert_failed(__FILE__, __LINE__, "held[register_index] == _pinning(...)", "the pins' counts are the live references'");
                        }
                    }
                    uint32_t count = _pin_uses(verifier, instruction, uses);
                    // What a row reads through a struct's reference is the record that it wants, not the struct (W9).
                    _served_t served;
                    if (!_serve(verifier, index, at, instruction, frame, &served))
                    {
                        return false;
                    }
                    for (uint32_t use = 0; use < count; use++)
                    {
                        _state_t used = frame[uses[use].register_index];
                        bool released = instruction.opcode == opcode_t::release;
                        if (!released && !_is_reference(used))
                        {
                            continue;
                        }
                        _place_t place = _place_of(verifier, record, released ? _memory_slot_at(verifier, record, instruction.word) : _target_of(used));
                        if (uses[use].narrowed)
                        {
                            place.offset += uses[use].offset;
                            place.size = uses[use].size;
                        }
                        _pin_touch_t touch = uses[use].touch;
                        _under_t under = touch == _pin_touch_t::binds_mutable ? _under_t::read : touch == _pin_touch_t::writes || touch == _pin_touch_t::refers_mutable ? _under_t::either : _under_t::writable;
                        bool meets = _meets_pin(verifier, record, place.root, place.offset, place.size, under);
                        if (verifier->audit_pins && meets != _walk_meets(verifier, record, set, frame, frame_size, place, under, made, made_count, UINT32_MAX))
                        {
                            ::pyco_script::_assert_failed(__FILE__, __LINE__, "meets == _walk_meets(...)", "the pins' counts answer as the live references read whole");
                        }
                        if (meets)
                        {
                            return _rejected(verifier, touch == _pin_touch_t::binds_mutable ? rule_t::element_writable : rule_t::element_pinned, index, at);
                        }
                    }
                    _unserve(frame, served);
                    if (!_check_span_slots(verifier, index, at, instruction, set, frame, frame_size, made, &made_count))
                    {
                        return false;
                    }
                    // No span or function value made and not consumed when its block ends (R27, 006/01 R5): no state
                    // crosses a block.
                    if (row + 1 == rows && made_count > 0)
                    {
                        return _rejected(verifier, made[0].function ? rule_t::function_unconsumed : rule_t::span_unconsumed, index, at);
                    }
                    _walk(verifier, index, instruction, frame);
                    // Its registers resynced to the live set after it: those it read (a last read among them) or wrote;
                    // every other's liveness and state are as they were. A call's clobbered window needs none: a call
                    // ends its block, so no row of it follows, and the next block's entry finds the window's states
                    // moved.
                    for (uint32_t word = 0; word < words; word++)
                    {
                        set[word] = verifier->pin_after.data[static_cast<uint64_t>(row) * words + word];
                    }
                    registers_t touched = {};
                    registers_of(instruction, &touched);
                    bool kept = true;
                    for (uint32_t read = 0; read < touched.read_count && kept; read++)
                    {
                        uint32_t target = _pinning(verifier, record, set, frame, touched.reads[read]);
                        kept = _hold(verifier, record, held, held_pin, touched.reads[read], target, target != UINT32_MAX ? _pin_of(verifier, record, frame[touched.reads[read]]) : _pin_t::read, lowered, &lowered_count);
                    }
                    for (uint32_t write = 0; write < touched.write_count && kept; write++)
                    {
                        uint32_t target = _pinning(verifier, record, set, frame, touched.writes[write]);
                        kept = _hold(verifier, record, held, held_pin, touched.writes[write], target, target != UINT32_MAX ? _pin_of(verifier, record, frame[touched.writes[write]]) : _pin_t::read, lowered, &lowered_count);
                    }
                    if (!kept || !_lower(verifier, record, lowered, &lowered_count))
                    {
                        return false;
                    }
                }
            }
            // The index is the function's (AQ216): every register's chain lowered at the walk's end, so nothing is
            // counted when the function's checks end, which the tests' audit holds.
            for (uint32_t register_index = 0; register_index < frame_size && !verifier->refused; register_index++)
            {
                if (!_hold(verifier, record, held, held_pin, register_index, UINT32_MAX, _pin_t::read, lowered, &lowered_count) || !_lower(verifier, record, lowered, &lowered_count))
                {
                    return false;
                }
            }
            _audit_nothing_counted(verifier);
            return !verifier->refused;
        }

        // Whether a reference names a place in a program constant, an element of one at any depth among them: its chain
        // ends at the constant.
        static bool _in_constant(const _verifier_t *verifier, const _function_record_t &record, _state_t state)
        {
            for (uint32_t at = _is_reference(state) ? _target_of(state) : UINT32_MAX; at != UINT32_MAX; at = _chain_next(verifier, record, at))
            {
                if (_place_of(verifier, record, at).root == _CONSTANT_SLOT)
                {
                    return true;
                }
            }
            return false;
        }

        // The type rules, by the dataflow: the blocks, their write graphs and the states they enter with, then each
        // block walked from those states, its instructions checked in code order before the one transfer applies to
        // them.
        static bool _check_types(_verifier_t *verifier, uint32_t index)
        {
            core::clear(&verifier->field_targets);
            core::clear(&verifier->field_target_next);
            core::clear(&verifier->field_target_index);
            // The pins' index is the function's, as its targets are (AQ216): empty when its checks begin, its calls'
            // arguments (`_arguments_meet`) and its pins (`_check_pins`) counted against its own places alone.
            _audit_nothing_counted(verifier);
            core::clear(&verifier->place_nodes);
            core::clear(&verifier->place_index);
            core::clear(&verifier->pin_counts);
            uint32_t blocks = 0;
            if (!_find_blocks(verifier, index, &blocks))
            {
                return false;
            }
            _build_graphs(verifier, index, blocks);
            _propagate(verifier, index);
            uint32_t frame_size = verifier->records[index].frame_size;
            _state_t frame[FRAME_REGISTERS_MAXIMUM] = {};
            instruction_t instruction = {};
            uint32_t words = 0;
            bool elements = false; // a row or a slot whose pins are walked
            bool constants = false; // an element row of a program constant's, which has none
            for (uint32_t block = 0; block < blocks; block++)
            {
                const _state_t *entering = &verifier->in_states.data[static_cast<uint64_t>(block) * frame_size];
                for (uint32_t register_index = 0; register_index < frame_size; register_index++)
                {
                    frame[register_index] = entering[register_index];
                }
                for (uint32_t at = verifier->block_first.data[block]; at < verifier->block_first.data[block + 1]; at += words)
                {
                    PYCO_SCRIPT_UNUSED(_decoded(verifier, index, at, &instruction, &words));
                    _served_t served;
                    const bool read = _serve(verifier, index, at, instruction, frame, &served) && _check_reads(verifier, index, at, instruction, frame);
                    _unserve(frame, served);
                    if (!read)
                    {
                        return false;
                    }
                    bool element = opcode_info(instruction.opcode).format == format_t::element_at;
                    bool constant = element && _in_constant(verifier, verifier->records[index], frame[instruction.b]);
                    constants = constants || constant;
                    elements = elements || (element && !constant) || instruction.opcode == opcode_t::optional_value_mutable || instruction.opcode == opcode_t::case_address || _is_span_row(instruction.opcode) || instruction.opcode == opcode_t::function_make ||
                               instruction.opcode == opcode_t::function_make_captures;
                    _walk(verifier, index, instruction, frame);
                }
            }
            // The element references' pins once every read holds (R43), and a span's slots (005/07 R27) and a function
            // value's (006/01 R5), wherever a memory slot is one's, so a call passing one no make made is refused; then
            // the slots' written rule.
            const _function_record_t &checked = verifier->records[index];
            uint32_t memory_slots = _memory_slot_count(verifier, checked);
            for (uint32_t slot = 0; slot < memory_slots && !elements; slot++)
            {
                elements = _is_view(verifier, verifier->slots[checked.slots_first + slot].record);
            }
            if (elements && !_check_pins(verifier, index, blocks))
            {
                return false;
            }
            if (verifier->audit_pins && constants && !elements && !_check_pins(verifier, index, blocks))
            {
                if (!verifier->refused)
                {
                    ::pyco_script::_assert_failed(__FILE__, __LINE__, "_check_pins(...)", "a function whose elements are all of constants has nothing to refuse");
                }
                return false;
            }
            return (verifier->records[index].slots_count == 0 && !verifier->rounds_counted) || _check_written(verifier, index, blocks);
        }

        // The debug entries, with the block's flag: strictly increasing, each at an instruction's first word, one for
        // each instruction that can trap and none for another (R7, R12) but those a work budget can end a run at, which
        // a program compiled for one has and no other (007/06); each range in order.
        static bool _check_debug(_verifier_t *verifier, uint32_t index)
        {
            // A function's mark (006/01 R24): no bit but FUNCTION_FLAGS'.
            if ((verifier->records[index].flags & ~FUNCTION_FLAGS) != 0)
            {
                return _rejected(verifier, rule_t::function_source, index, NO_OFFSET);
            }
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
                    if (!noted || !ends_by_work_at(verifier->code + record.code_first + at))
                    {
                        return _rejected(verifier, rule_t::debug_missing, index, at);
                    }
                }
            }
            for (uint32_t entry = 0; entry < record.debug_count; entry++)
            {
                if (entries[entry].range.start._value > entries[entry].range.end._value)
                {
                    return _rejected(verifier, rule_t::debug_range, index, entries[entry].offset);
                }
            }
            // A function with no source (006/01 R24): its name and every entry placed nowhere, each all zero; any
            // other function's are placed, as below.
            if ((record.flags & FUNCTION_NO_SOURCE) != 0)
            {
                bool nowhere = record.name_start == 0 && record.name_end == 0 && record.name_position.file == 0 && record.name_position.line == 0 && record.name_position.column == 0 &&
                               record.name_position.end_line == 0 && record.name_position.end_column == 0;
                for (uint32_t entry = 0; entry < record.debug_count && nowhere; entry++)
                {
                    nowhere = _is_nowhere(entries[entry].range, entries[entry].position);
                }
                return nowhere || _rejected(verifier, rule_t::function_source, index, NO_OFFSET);
            }
            // Its name's position, then each entry's (R15).
            rule_t broken = rule_t::debug_position;
            if (!_placed(verifier, record.name_position, &broken))
            {
                return _rejected(verifier, broken, index, NO_OFFSET);
            }
            // A row of an inlined call is placed as its own function's is (008/03 T3).
            uint32_t run = 0;
            for (uint32_t entry = 0; entry < record.debug_count; entry++)
            {
                for (; run < record.runs_count && verifier->inlined_runs[record.runs_first + run].offset <= entries[entry].offset; run++)
                {
                }
                const uint32_t call = run == 0 ? 0 : verifier->inlined_runs[record.runs_first + run - 1].call;
                if (call != 0 && _is_sourceless(verifier, record, call))
                {
                    if (!_is_nowhere(entries[entry].range, entries[entry].position))
                    {
                        return _rejected(verifier, rule_t::function_source, index, entries[entry].offset);
                    }
                    continue;
                }
                if (!_placed(verifier, entries[entry].position, &broken))
                {
                    return _rejected(verifier, broken, index, entries[entry].offset);
                }
            }
            return true;
        }

        verified_t verify(const allocator_t *allocator, const program_t *program, rejection_t *rejection)
        {
            return verify(allocator, program, rejection, verify_options_t{.audit_pins = false});
        }

        static _verifier_t _make_verifier(const allocator_t *allocator, const program_t *program, rejection_t *rejection, const verify_options_t &options)
        {
            return {
                .program = program,
                .rejection = rejection,
                .refused = false,
                .room = options.room,
                .every_row = options.every_row,
                .resuming = false,
                .from = {},
                .resume = {},
                .header = nullptr,
                .records = nullptr,
                .types = nullptr,
                .types_count = 0,
                .modes = nullptr,
                .modes_count = 0,
                .paths = nullptr,
                .paths_size = 0,
                .path_count = 0,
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
                .record_words = nullptr,
                .record_count = 0,
                .signatures = nullptr,
                .signature_count = 0,
                .signature_slots = nullptr,
                .signature_slot_count = 0,
                .types_end = 0,
                .modes_end = 0,
                .record_fields = nullptr,
                .record_field_count = 0,
                .record_layout_count = 0,
                .slots = nullptr,
                .slots_count = 0,
                .memory_constants = nullptr,
                .memory_constant_count = 0,
                .memory_bytes = nullptr,
                .memory_bytes_size = 0,
                .constant_references = nullptr,
                .constant_reference_count = 0,
                .string_directory = nullptr,
                .string_count = 0,
                .strings = nullptr,
                .strings_size = 0,
                .text_forms = nullptr,
                .text_form_count = 0,
                .text_children = nullptr,
                .text_child_count = 0,
                .text_formats = nullptr,
                .text_format_count = 0,
                .text_names = nullptr,
                .text_names_size = 0,
                .text_types = {.allocator = allocator},
                .host_records = {.allocator = allocator},
                .host_marks = {.allocator = allocator},
                .host_walk = {.allocator = allocator},
                .layouts = {.allocator = allocator},
                .counted = {.allocator = allocator},
                .hashable = {.allocator = allocator},
                .equatable = {.allocator = allocator},
                .chain_marks = {.allocator = allocator},
                .payload_enumerations = {.allocator = allocator},
                .offsets = {.allocator = allocator},
                .walk = {.allocator = allocator},
                .map_order = {.allocator = allocator},
                .string_hashes = {.allocator = allocator},
                .string_ranks = {.allocator = allocator},
                .reference_before = {.allocator = allocator},
                .no_nodes = {.allocator = allocator},
                .constant_named = {.allocator = allocator},
                .named_constants = {.allocator = allocator},
                .field_targets = {.allocator = allocator},
                .field_target_next = {.allocator = allocator},
                .field_target_index = {.allocator = allocator, .seed = 0},
                .marks = {.allocator = allocator},
                .first_successor = {.allocator = allocator},
                .end_successor = {.allocator = allocator},
                .successors = {.allocator = allocator},
                .in_degree = {.allocator = allocator},
                .work = {.allocator = allocator},
                .instruction_count = 0,
                .table_named = {.allocator = allocator},
                .block_first = {.allocator = allocator},
                .pin_live = {.allocator = allocator},
                .pin_starts = {.allocator = allocator},
                .pin_after = {.allocator = allocator},
                .place_nodes = {.allocator = allocator},
                .place_index = {.allocator = allocator, .seed = 0},
                .pin_counts = {.allocator = allocator},
                .audit_pins = options.audit_pins,
                .places = options.places,
                .block_call = {.allocator = allocator},
                .entering_first = {.allocator = allocator},
                .entering = {.allocator = allocator},
                .in_states = {.allocator = allocator},
                .dirty = {.allocator = allocator},
                .written = {.allocator = allocator},
                .node_state = {.allocator = allocator},
                .node_carried = {.allocator = allocator},
                .node_flags = {.allocator = allocator},
                .node_register = {.allocator = allocator},
                .node_reads = {.allocator = allocator},
                .users_first = {.allocator = allocator},
                .users = {.allocator = allocator},
                .stack = {.allocator = allocator},
                .dominance = {.allocator = allocator},
            };
        }

        static void _destroy_verifier(_verifier_t *verifier)
        {
            core::destroy(&verifier->text_types);
            core::destroy(&verifier->host_records);
            core::destroy(&verifier->host_marks);
            core::destroy(&verifier->host_walk);
            core::destroy(&verifier->layouts);
            core::destroy(&verifier->counted);
            core::destroy(&verifier->hashable);
            core::destroy(&verifier->equatable);
            core::destroy(&verifier->chain_marks);
            core::destroy(&verifier->payload_enumerations);
            core::destroy(&verifier->offsets);
            core::destroy(&verifier->walk);
            core::destroy(&verifier->map_order);
            core::destroy(&verifier->string_hashes);
            core::destroy(&verifier->string_ranks);
            core::destroy(&verifier->reference_before);
            core::destroy(&verifier->no_nodes);
            core::destroy(&verifier->constant_named);
            core::destroy(&verifier->named_constants);
            core::destroy(&verifier->field_targets);
            core::destroy(&verifier->field_target_next);
            core::destroy(&verifier->field_target_index);
            core::destroy(&verifier->marks);
            core::destroy(&verifier->first_successor);
            core::destroy(&verifier->end_successor);
            core::destroy(&verifier->successors);
            core::destroy(&verifier->in_degree);
            core::destroy(&verifier->work);
            core::destroy(&verifier->table_named);
            core::destroy(&verifier->block_first);
            core::destroy(&verifier->pin_live);
            core::destroy(&verifier->pin_starts);
            core::destroy(&verifier->pin_after);
            core::destroy(&verifier->place_nodes);
            core::destroy(&verifier->place_index);
            core::destroy(&verifier->pin_counts);
            core::destroy(&verifier->block_call);
            core::destroy(&verifier->entering_first);
            core::destroy(&verifier->entering);
            core::destroy(&verifier->in_states);
            core::destroy(&verifier->dirty);
            core::destroy(&verifier->written);
            core::destroy(&verifier->node_state);
            core::destroy(&verifier->node_carried);
            core::destroy(&verifier->node_flags);
            core::destroy(&verifier->node_register);
            core::destroy(&verifier->node_reads);
            core::destroy(&verifier->users_first);
            core::destroy(&verifier->users);
            core::destroy(&verifier->stack);
            core::destroy(&verifier->dominance);
        }

        // One verification: the block's rules, then each check from where the verification before held (`from`, zero
        // from nothing), each new function's code, counts, types and debug info. Its outcome; a rejection spends the
        // verifier.
        static verified_t _verify_pass(_verifier_t *verifier)
        {
            bool held = _check_block(verifier) && _check_memory_records(verifier) && _check_text_forms(verifier) && _check_host(verifier) && _check_records(verifier) && _check_signatures(verifier) && _check_host_functions(verifier) && _check_method_tables(verifier) && _check_tables(verifier) &&
                        _check_names(verifier) && (verifier->resuming || _check_paths(verifier)) && _check_listing(verifier);
            for (uint32_t index = verifier->from.functions; held && index < verifier->header->function_count; index++)
            {
                held = _check_inlined_calls(verifier, index) && _check_code(verifier, index) && _check_inlined_runs(verifier, index) && _check_counts(verifier, index) && _check_types(verifier, index) && _check_debug(verifier, index);
                if (held && verifier->places != nullptr)
                {
                    verifier->places[index] = verifier->records[index].slots_count + verifier->field_targets.count / _FIELD_WORDS;
                }
            }
            if (verifier->refused)
            {
                return verified_t::refused;
            }
            return held ? verified_t::accepted : verified_t::rejected;
        }

        // A program verified from nothing, and in `*named` the struct constants its `constant_address`es name.
        static verified_t _verify_once(const allocator_t *allocator, const program_t *program, rejection_t *rejection, const verify_options_t &options, core::array_t<uint32_t> *named)
        {
            _verifier_t verifier = _make_verifier(allocator, program, rejection, options);
            verified_t outcome = _verify_pass(&verifier);
            *named = verifier.named_constants;
            verifier.named_constants = {.allocator = allocator};
            _destroy_verifier(&verifier);
            return outcome;
        }

        verified_t verify(const allocator_t *allocator, const program_t *program, rejection_t *rejection, const verify_options_t &options)
        {
            core::array_t<uint32_t> named = {};
            verified_t outcome = _verify_once(allocator, program, rejection, options, &named);
            core::destroy(&named);
            return outcome;
        }

        // Each string's and array's word a counted record at `bytes` holds, a program's index there, made the address
        // the run reads (plans/005-data 05 W5, 06 R1): a string's its header in the block, an array's the verified
        // program's own copy's, or 0 for an empty one. An optional's value is walked only when present, since an
        // empty one's is zero (AQ152), and an enum's case's payload by its tag; on a walk of RECORD_DEPTH_MAXIMUM
        // entries (R21), never allocated.
        // The equality's way from the whole program's words to the grown one's (04 R19): each array's and each map's
        // place in the whole program's one allocation of them (`_standing_made`) to its index.
        struct _standing_t
        {
            const verified_program_t *grown;
            core::hash_map_t<uint64_t, uint32_t> arrays;
            core::hash_map_t<uint64_t, uint32_t> maps;
        };

        // With `standing`, `bytes` are translated already, and each array's and map's word is made the grown program's.
        static void _translate_words(const verified_program_t *verified, uint32_t record, uint8_t *bytes, const _standing_t *standing = nullptr)
        {
            const program_t *program = &verified->_program;
            if (!record_counted(verified, record))
            {
                return;
            }
            struct entry_t
            {
                uint32_t record;
                uint32_t field;
                uint64_t offset;
            };
            entry_t walk[RECORD_DEPTH_MAXIMUM];
            uint32_t depth = 0;
            walk[depth++] = {.record = record, .field = 0, .offset = 0};
            while (depth > 0)
            {
                entry_t &top = walk[depth - 1];
                record_t row = bytecode::record(program, top.record);
                record_shape_t shape = record_shape(row.kind);
                if (!record_may_be_constant(shape))
                {
                    // A span's, counted nowhere and no constant's, so no constant's walk enters one (AQ295).
                    depth--;
                    continue;
                }
                if (shape == record_shape_t::word)
                {
                    uint64_t word = 0;
                    memcpy(&word, bytes + top.offset, sizeof(word));
                    if (standing != nullptr)
                    {
                        // UINT64_MAX, no program's word, for one that is none of the whole program's.
                        bool alike = word == 0 || row.kind == record_kind_t::string;
                        bool array = row.kind == record_kind_t::array;
                        uint64_t place = word - reinterpret_cast<uintptr_t>(array ? verified->_arrays : verified->_maps);
                        const uint32_t *found = alike ? nullptr : core::find(array ? &standing->arrays : &standing->maps, place);
                        word = alike ? word : found == nullptr ? UINT64_MAX : array ? array_word(standing->grown, *found) : map_word(standing->grown, *found);
                        memcpy(bytes + top.offset, &word, sizeof(word));
                        depth--;
                        continue;
                    }
                    // 0 the empty one, as a run's word is, else its index plus 1 (rule 1, 06-2b).
                    word = word == 0                         ? 0
                           : row.kind == record_kind_t::string ? reinterpret_cast<uintptr_t>(string(program, static_cast<uint32_t>(word - 1)))
                           : row.kind == record_kind_t::array  ? array_word(verified, static_cast<uint32_t>(word - 1))
                                                               : map_word(verified, static_cast<uint32_t>(word - 1));
                    memcpy(bytes + top.offset, &word, sizeof(word));
                    depth--;
                    continue;
                }
                if (shape == record_shape_t::optional)
                {
                    // An empty one's value is zero, its words the empty ones (rule 1, 06-2b), walked as a full one's.
                    top = {.record = row.fields.data[0] - RECORD_BASE, .field = 0, .offset = top.offset};
                    continue;
                }
                if (shape == record_shape_t::enumeration)
                {
                    uint32_t tag = 0;
                    memcpy(&tag, bytes + top.offset, sizeof(tag));
                    top = {.record = row.fields.data[tag] - RECORD_BASE, .field = 0, .offset = top.offset + field_offset(verified, top.record, tag)};
                    continue;
                }
                // The shapes left, fields and fixed: a fixed array's elements are its fields, each at its multiple of
                // the element's size (06 R2), in the array's own bytes, which it walks once.
                bool fixed = shape == record_shape_t::fixed;
                if (top.field == (fixed ? row.length : row.fields.count))
                {
                    depth--;
                    continue;
                }
                uint32_t field = top.field++;
                uint32_t type = row.fields.data[fixed ? 0 : field];
                if (type < TYPE_COUNT || !record_counted(verified, type - RECORD_BASE))
                {
                    continue;
                }
                uint64_t at = fixed ? top.offset + uint64_t{field} * record_layout(verified, type - RECORD_BASE).size : top.offset + field_offset(verified, top.record, field);
                PYCO_SCRIPT_ASSERT(depth < RECORD_DEPTH_MAXIMUM, "a record's nesting within RECORD_DEPTH_MAXIMUM (record_depth)");
                walk[depth++] = {.record = type - RECORD_BASE, .field = 0, .offset = at};
            }
        }

        // A record's own counting as a leaf, every kind named (AQ295): a string's, an array's or a map's word, an
        // interface slot's block word; none for any other, whose fields are walked.
        static counting_t _leaf_counting(record_kind_t kind)
        {
            switch (kind)
            {
            case record_kind_t::string:
                return counting_t::string;
            case record_kind_t::array:
                return counting_t::array;
            case record_kind_t::map:
                return counting_t::map;
            case record_kind_t::interface:
                return counting_t::interface;
            case record_kind_t::structure:
            case record_kind_t::enumeration:
            case record_kind_t::optional:
            case record_kind_t::fixed:
            case record_kind_t::span:
            case record_kind_t::vector:
            case record_kind_t::quaternion:
            case record_kind_t::matrix:
            case record_kind_t::function:
                return counting_t::none;
            }
            return counting_t::none;
        }

        // The program's arrays as the run reads them (plans/005-data 06 R1): in one allocation, each non-empty one's
        // header, count ARRAY_PROGRAMS, capacity its length and no owner, then its elements, each at a multiple of 16,
        // their words translated, in index order so an array's earlier arrays are made first. The directory is
        // canonical (array_pool), so the copy is at most the block's arrays and 32 bytes an array more. False when the
        // allocator refused, with nothing kept.
        // A table of the verified program's grown to `count` entries, those below `kept` kept: exact at its first
        // allocation, a program verified once, and geometrically after it, the compile-time program's growths (04 R19).
        // False when refused, the table as it was.
        template <typename T>
        static bool _table_grown(const allocator_t *allocator, T **table, uint32_t *room, uint32_t kept, uint32_t count)
        {
            if (count <= *room)
            {
                return true;
            }
            uint32_t grown = *room == 0 ? count : core::grown_capacity(*room, count);
            T *made = grown >= count ? static_cast<T *>(core::allocate(allocator, sizeof(T) * grown, alignof(T))) : nullptr;
            if (made == nullptr)
            {
                return false;
            }
            if (kept > 0)
            {
                memcpy(static_cast<void *>(made), static_cast<const void *>(*table), sizeof(T) * kept);
            }
            if (*room > 0)
            {
                core::free(allocator, *table, sizeof(T) * *room, alignof(T));
            }
            *table = made;
            *room = grown;
            return true;
        }

        // A growth's arrays' or maps' allocation, apart from every standing one's (04 R3 (b)), kept for `destroy`.
        static uint8_t *_grown_block(verified_program_t *verified, uint64_t size, uint64_t alignment)
        {
            uint8_t *made = static_cast<uint8_t *>(core::allocate(verified->_allocator, static_cast<size_t>(size), static_cast<size_t>(alignment)));
            if (made == nullptr)
            {
                return nullptr;
            }
            uint32_t kept = verified->_grown_blocks.count;
            if (!core::push(&verified->_grown_blocks, static_cast<uint64_t>(reinterpret_cast<uintptr_t>(made))) || !core::push(&verified->_grown_blocks, size) || !core::push(&verified->_grown_blocks, alignment))
            {
                verified->_grown_blocks.count = kept;
                core::free(verified->_allocator, made, static_cast<size_t>(size), static_cast<size_t>(alignment));
                return nullptr;
            }
            return made;
        }

        // The program's arrays from `first` on (the whole program's from 0): each one's header and elements, its words
        // translated once the maps are made (`_make_maps`). A growth's go in an allocation of their own.
        static bool _make_arrays(verified_program_t *verified, uint32_t first)
        {
            const program_t *program = &verified->_program;
            uint32_t count = array_count(program);
            if (count == first)
            {
                return true;
            }
            uint64_t total = 0;
            for (uint32_t index = first; index < count; index++)
            {
                array_constant_t held = array_constant(program, index);
                total += held.length == 0 ? 0 : place_aligned(sizeof(array_header_t) + held.bytes.count);
            }
            if (!_table_grown(verified->_allocator, &verified->_array_headers, &verified->_array_room, first, count))
            {
                return false;
            }
            uint8_t *arrays = nullptr;
            if (total > 0)
            {
                arrays = first == 0 ? static_cast<uint8_t *>(core::allocate(verified->_allocator, static_cast<size_t>(total), PLACE_ALIGNMENT)) : _grown_block(verified, total, PLACE_ALIGNMENT);
                if (arrays == nullptr)
                {
                    return false;
                }
                if (first == 0)
                {
                    verified->_arrays = arrays;
                    verified->_array_bytes = total;
                }
            }
            verified->_array_count = count;
            array_header_t **headers = verified->_array_headers;
            uint64_t at = 0;
            for (uint32_t index = first; index < count; index++)
            {
                array_constant_t held = array_constant(program, index);
                if (held.length == 0)
                {
                    headers[index] = nullptr;
                    continue;
                }
                array_header_t *header = reinterpret_cast<array_header_t *>(arrays + at);
                uint8_t *elements = arrays + at + sizeof(array_header_t);
                *header = {.count = ARRAY_PROGRAMS, .length = held.length, .capacity = held.length, .element = held.element, .elements = elements, .owner = nullptr};
                memcpy(elements, held.bytes.data, held.bytes.count);
                headers[index] = header;
                at += place_aligned(sizeof(array_header_t) + held.bytes.count);
            }
            return true;
        }

        // An array's words translated (06 R1), in the one order the arrays and maps are made in (07 R22): each names an
        // array or a map made before it.
        static void _translate_array(verified_program_t *verified, uint32_t index)
        {
            array_header_t *header = verified->_array_headers[index];
            if (header == nullptr || header->element < RECORD_BASE)
            {
                return;
            }
            uint32_t element = header->element - RECORD_BASE;
            uint64_t stride = record_layout(verified, element).size;
            for (uint32_t which = 0; which < header->length; which++)
            {
                _translate_words(verified, element, header->elements + which * stride);
            }
        }

        // The program's maps as the run reads them (plans/005-data 07 R15, R22): in one allocation, each one's block,
        // count MAP_PROGRAMS, seed 0, room for its length and its index twice that (bytecode::map_index_bits); its
        // entries in insertion order, each its stored hash, key and value, their words translated, each naming an array
        // or a map made before it. Its index is built in one pass: its entries sorted by home slot, then stored hash,
        // then key order (`map_keys_order`), the verifier having held no two keys equal, then each placed at the first
        // free slot from its home by a forward cursor, any past the last slot wrapping once to the first free slots
        // from 0, which a walk from 0 finds, each slot passed once. The sort is a heap's, in place, so the build is n
        // log n whatever the keys hash to (R15), and its one scratch is the order, a word an entry of the longest map.
        struct _map_sort_t
        {
            map_keys_t keys; // indexed and ranked: the entries' words not yet translated (AQ247)
            map_header_t *header;
            uint32_t *order;
        };

        // Whether entry `left` sorts before entry `right`: by home slot, stored hash, then key order.
        static int32_t _entry_order(const _map_sort_t &sort, uint32_t left, uint32_t right)
        {
            map_header_t *header = sort.header;
            uint8_t *entries = reinterpret_cast<uint8_t *>(header + 1);
            uint64_t one = 0;
            uint64_t other = 0;
            memcpy(&one, entries + uint64_t{left} * header->entry_bytes, sizeof(one));
            memcpy(&other, entries + uint64_t{right} * header->entry_bytes, sizeof(other));
            uint32_t shift = 64 - header->index_bits;
            if ((one >> shift) != (other >> shift))
            {
                return (one >> shift) < (other >> shift) ? -1 : 1;
            }
            if (one != other)
            {
                return one < other ? -1 : 1;
            }
            return map_keys_order(sort.keys, header->key, entries + uint64_t{left} * header->entry_bytes + MAP_KEY_OFFSET, entries + uint64_t{right} * header->entry_bytes + MAP_KEY_OFFSET);
        }

        static void _sift_down(const _map_sort_t &sort, uint32_t root, uint32_t count)
        {
            uint32_t *order = sort.order;
            for (;;)
            {
                uint64_t child = 2 * uint64_t{root} + 1;
                if (child >= count)
                {
                    return;
                }
                if (child + 1 < count && _entry_order(sort, order[child], order[child + 1]) < 0)
                {
                    child++;
                }
                if (_entry_order(sort, order[root], order[child]) >= 0)
                {
                    return;
                }
                uint32_t swapped = order[root];
                order[root] = order[child];
                order[child] = swapped;
                root = static_cast<uint32_t>(child);
            }
        }

        // The map constant at `held` built into `header` (its room `length`), its words translated. Its keys are hashed
        // and sorted while their words are still the block's, the strings' hashes and ranks from `ranked` (AQ247), so
        // no key's string is read; then the words are translated, and the index placed from the stored hashes alone.
        static void _build_map(verified_program_t *verified, const map_constant_t &held, map_header_t *header, uint32_t *order, const map_keys_t &ranked)
        {
            const verified_program_t *view = verified;
            record_t row = record(&verified->_program, held.record);
            uint32_t key = row.fields.data[0];
            uint32_t value = row.fields.data[1];
            uint32_t entry_bytes = 0;
            uint32_t value_offset = 0;
            map_entry_layout(view, key, value, &entry_bytes, &value_offset);
            uint32_t bits = map_index_bits(held.length);
            *header = {.count = MAP_PROGRAMS, .length = held.length, .used = held.length, .capacity = held.length, .index_bits = bits, .key = key, .value = value, .entry_bytes = entry_bytes, .value_offset = value_offset, .reserved = {}, .seed = 0};
            uint8_t *entries = reinterpret_cast<uint8_t *>(header + 1);
            uint64_t *index = reinterpret_cast<uint64_t *>(entries + uint64_t{held.length} * entry_bytes);
            memset(entries, 0, static_cast<size_t>(uint64_t{held.length} * entry_bytes + (sizeof(uint64_t) << bits)));
            uint64_t key_size = key < TYPE_COUNT ? scalar_layout(static_cast<type_t>(key)).size : record_layout(view, key - RECORD_BASE).size;
            uint64_t value_size = value < TYPE_COUNT ? scalar_layout(static_cast<type_t>(value)).size : record_layout(view, value - RECORD_BASE).size;
            const uint8_t *keys = held.bytes.data;
            const uint8_t *values = held.bytes.data + map_values_offset(held.length, key_size);
            for (uint32_t at = 0; at < held.length; at++)
            {
                uint8_t *entry = entries + uint64_t{at} * entry_bytes;
                memcpy(entry + MAP_KEY_OFFSET, keys + at * key_size, static_cast<size_t>(key_size));
                memcpy(entry + value_offset, values + at * value_size, static_cast<size_t>(value_size));
                uint64_t stored = map_hash(ranked, key, entry + MAP_KEY_OFFSET, 0) | 1;
                memcpy(entry, &stored, sizeof(stored));
                order[at] = at;
            }
            _map_sort_t sort = {.keys = ranked, .header = header, .order = order};
            for (uint32_t root = held.length / 2; root > 0; root--)
            {
                _sift_down(sort, root - 1, held.length);
            }
            for (uint32_t count = held.length; count > 1; count--)
            {
                uint32_t largest = order[0];
                order[0] = order[count - 1];
                order[count - 1] = largest;
                _sift_down(sort, 0, count - 1);
            }
            for (uint32_t at = 1; at < held.length; at++)
            {
                PYCO_SCRIPT_ASSERT(_entry_order(sort, order[at - 1], order[at]) != 0, "a constant map's keys unequal (the verifier's `map_pool`)");
            }
            for (uint32_t at = 0; at < held.length; at++)
            {
                uint8_t *entry = entries + uint64_t{at} * entry_bytes;
                if (key >= RECORD_BASE)
                {
                    _translate_words(verified, key - RECORD_BASE, entry + MAP_KEY_OFFSET);
                }
                if (value >= RECORD_BASE)
                {
                    _translate_words(verified, value - RECORD_BASE, entry + value_offset);
                }
            }
            uint64_t slots = uint64_t{1} << bits;
            uint64_t cursor = 0;
            uint64_t wrap = 0;
            for (uint32_t at = 0; at < held.length; at++)
            {
                uint8_t *entry = entries + uint64_t{order[at]} * entry_bytes;
                uint64_t stored = 0;
                memcpy(&stored, entry, sizeof(stored));
                uint64_t home = stored >> (64 - bits);
                uint64_t place = cursor > home ? cursor : home;
                if (place < slots)
                {
                    cursor = place + 1;
                }
                else
                {
                    // Past the last slot: the first free from 0, every entry before it placed already.
                    while (index[wrap] != 0)
                    {
                        wrap++;
                    }
                    PYCO_SCRIPT_ASSERT(wrap < slots, "an index at least half free");
                    place = wrap++;
                }
                index[place] = (stored & 0xFFFFFFFF00000000ull) | (uint64_t{order[at]} + 1);
            }
        }

        // A map's block's bytes: its header, its entries' room, its index.
        static uint64_t _map_block_size(const verified_program_t *verified, const map_constant_t &held)
        {
            record_t row = record(&verified->_program, held.record);
            uint32_t entry_bytes = 0;
            uint32_t value_offset = 0;
            map_entry_layout(verified, row.fields.data[0], row.fields.data[1], &entry_bytes, &value_offset);
            return map_block_bytes(held.length, entry_bytes, map_index_bits(held.length));
        }

        // The maps' blocks allocated, then the arrays' words translated and the maps built in the one order they are
        // made in (R22): a map once the arrays its fifth word counts are. False when the allocator refused.
        static bool _make_maps(verified_program_t *verified, uint32_t first_array, uint32_t first_map, const uint64_t *hashes)
        {
            // From the first array and map a growth adds (04 R3 (b)), its strings ordered by `hashes`, the ranks'
            // order unranked; the whole program's from 0, ranked.
            const program_t *program = &verified->_program;
            uint32_t count = map_count(program);
            uint64_t total = 0;
            uint32_t longest = 0;
            for (uint32_t index = first_map; index < count; index++)
            {
                map_constant_t held = map_constant(program, index);
                total += held.length == 0 ? 0 : place_aligned(_map_block_size(verified, held));
                longest = held.length > longest ? held.length : longest;
            }
            // The strings ranked once for every map's keys (AQ247), where a map has a block to build; the order's room
            // the larger of the two sorts'.
            uint32_t ranked_words = total > 0 && hashes == nullptr ? string_count(program) + 1 : 0;
            uint32_t order_room = longest > ranked_words ? longest : ranked_words;
            bool grown = _table_grown(verified->_allocator, &verified->_map_words, &verified->_map_room, first_map, count);
            uint8_t *maps = total > 0 && grown ? (first_map == 0 ? static_cast<uint8_t *>(core::allocate(verified->_allocator, static_cast<size_t>(total), PLACE_ALIGNMENT)) : _grown_block(verified, total, PLACE_ALIGNMENT)) : nullptr;
            uint32_t *order = order_room > 0 && maps ? static_cast<uint32_t *>(core::allocate(verified->_allocator, sizeof(uint32_t) * order_room, alignof(uint32_t))) : nullptr;
            uint64_t *string_hashes = ranked_words > 0 && order ? static_cast<uint64_t *>(core::allocate(verified->_allocator, sizeof(uint64_t) * ranked_words, alignof(uint64_t))) : nullptr;
            uint32_t *string_ranks = ranked_words > 0 && string_hashes ? static_cast<uint32_t *>(core::allocate(verified->_allocator, sizeof(uint32_t) * ranked_words, alignof(uint32_t))) : nullptr;
            if (!grown || (total > 0 && !maps) || (order_room > 0 && !order) || (ranked_words > 0 && !string_ranks))
            {
                core::free(verified->_allocator, string_hashes, sizeof(uint64_t) * ranked_words, alignof(uint64_t));
                core::free(verified->_allocator, order, sizeof(uint32_t) * order_room, alignof(uint32_t));
                if (first_map == 0)
                {
                    core::free(verified->_allocator, maps, static_cast<size_t>(total), PLACE_ALIGNMENT);
                }
                return false;
            }
            if (ranked_words > 0)
            {
                map_rank_strings(program, string_hashes, string_ranks, order);
            }
            map_keys_t ranked = {.program = program,
                                 .wide = nullptr,
                                 .narrow = verified->_offsets,
                                 .indexed = true,
                                 .string_hashes = hashes != nullptr ? hashes : string_hashes,
                                 .string_ranks = hashes != nullptr ? nullptr : string_ranks};
            uint64_t *words = verified->_map_words;
            if (first_map == 0)
            {
                verified->_maps = maps;
                verified->_map_bytes = total;
            }
            verified->_map_count = count;
            for (uint32_t index = first_map; index < count; index++)
            {
                words[index] = 0;
            }
            uint64_t at = 0;
            uint32_t array = first_array;
            uint32_t map = first_map;
            while (array < verified->_array_count || map < count)
            {
                map_constant_t held = map < count ? map_constant(program, map) : map_constant_t{};
                if (map < count && held.arrays_before <= array)
                {
                    if (held.length > 0)
                    {
                        map_header_t *header = reinterpret_cast<map_header_t *>(maps + at);
                        _build_map(verified, held, header, order, ranked);
                        words[map] = reinterpret_cast<uintptr_t>(header);
                        at += place_aligned(_map_block_size(verified, held));
                    }
                    map++;
                    continue;
                }
                _translate_array(verified, array++);
            }
            core::free(verified->_allocator, string_ranks, sizeof(uint32_t) * ranked_words, alignof(uint32_t));
            core::free(verified->_allocator, string_hashes, sizeof(uint64_t) * ranked_words, alignof(uint64_t));
            core::free(verified->_allocator, order, sizeof(uint32_t) * order_room, alignof(uint32_t));
            return true;
        }

        // With the address sanitizer every constant that has a place is read from a copy, none from the block (R16's
        // ruling 9): the bytes after one there are the next one's, so a read past its end would find memory it may use.
        // A copy is followed by poisoned bytes, as many as it holds but at least and at most these, and the first has
        // some before it, so such a read stops the program (AQ586).
        constexpr bool _PLACES_APART = PYCO_SCRIPT_ADDRESS_SANITIZED != 0;
        constexpr uint64_t _COPY_ROOM_MINIMUM = 8;
        constexpr uint64_t _COPY_ROOM_MAXIMUM = 4096;
        constexpr uint64_t _COPY_LEAD = _PLACES_APART ? 64 : 0;

        // The bytes a copy of `size` takes, the room after it included: up to the next one's start, a multiple of 16.
        static uint64_t _copy_stride(uint64_t size)
        {
            uint64_t room = size < _COPY_ROOM_MINIMUM ? _COPY_ROOM_MINIMUM : size > _COPY_ROOM_MAXIMUM ? _COPY_ROOM_MAXIMUM : size;
            return place_aligned(_PLACES_APART ? size + room : size);
        }

        // Whether a place the program reads a constant at holds the constant's bytes whole inside `held`, its own in
        // the block or its copy's, and begins where its record does.
        [[maybe_unused]] static bool _place_held(const verified_program_t *verified, uint32_t index, core::view_t<const uint8_t> held)
        {
            const layout_t layout = record_layout(verified, memory_constant(verified, index).record);
            uint64_t from = reinterpret_cast<uintptr_t>(verified->_constant_places[index]);
            uint64_t first = reinterpret_cast<uintptr_t>(held.data);
            return from >= first && from + layout.size <= first + held.count && from % layout.alignment == 0;
        }

        // Constant `index`'s bytes copied to `copies`, a counted one's words translated as `copy_constant` leaves them
        // in a slot (`_translate_words`), its place made there, and `copies` moved past it.
        static void _copy_place(verified_program_t *verified, uint32_t index, uint8_t **copies)
        {
            memory_constant_t constant = memory_constant(verified, index);
            uint64_t size = constant.bytes.count;
            memcpy(*copies, constant.bytes.data, static_cast<size_t>(size));
            if (record_counted(verified, constant.record))
            {
                PYCO_SCRIPT_ASSERT(size % 8 == 0, "a counted record holds a word, so its size is a multiple of 8");
                _translate_words(verified, constant.record, *copies);
            }
            verified->_constant_places[index] = *copies;
            PYCO_SCRIPT_ASSERT(_place_held(verified, index, {.data = *copies, .count = constant.bytes.count}), "a constant's place inside its copy, at its record's alignment");
            uint64_t stride = _copy_stride(size);
            core::poison(*copies + size, static_cast<size_t>(stride - size));
            *copies += stride;
        }

        // Each struct constant's place, what `constant_address` gives (AQ286, plans/006-abstraction 05 R16), from the
        // first constant a growth adds (04 R3 (b)): its own bytes in the block when nothing in it is counted, and null
        // for one with a reference. A counted one's words are indexes there, so each one in `named`, those a
        // `constant_address` of the verified code names, an earlier growth's among them, has a copy of its bytes with
        // its words translated, so after the arrays and the maps, whose words it may hold. With the address sanitizer
        // one with nothing counted has a copy too, named or not (`_PLACES_APART`). One allocation holds the copies made
        // here, each once, so they are at most the block's constants and the room between them; a later growth's are in
        // another, and no place moves.
        static bool _make_places(verified_program_t *verified, uint32_t first, core::view_t<const uint32_t> named)
        {
            uint32_t count = verified->_constant_count;
            if (!_table_grown(verified->_allocator, &verified->_constant_places, &verified->_constant_room, first, count))
            {
                return false;
            }
            const uint8_t **places = verified->_constant_places;
            uint64_t total = 0;
            for (uint32_t index = first; index < count; index++)
            {
                memory_constant_t constant = memory_constant(verified, index);
                bool own = constant_placed(constant) && !record_counted(verified, constant.record);
                places[index] = own ? constant.bytes.data : nullptr;
                PYCO_SCRIPT_ASSERT(!own || (constant.bytes.count == record_layout(verified, constant.record).size && _place_held(verified, index, constant.bytes)), "a constant's place its bytes whole, at its record's alignment (_check_constants)");
                total += own && _PLACES_APART ? _copy_stride(constant.bytes.count) : 0;
            }
            for (uint32_t at = 0; at < named.count; at++)
            {
                total += places[named.data[at]] == nullptr ? _copy_stride(memory_constant(verified, named.data[at]).bytes.count) : 0;
            }
            if (total == 0)
            {
                return true;
            }
            total += _COPY_LEAD;
            uint8_t *copies = verified->_constant_copies == nullptr ? static_cast<uint8_t *>(core::allocate(verified->_allocator, static_cast<size_t>(total), PLACE_ALIGNMENT)) : _grown_block(verified, total, PLACE_ALIGNMENT);
            if (copies == nullptr)
            {
                return false;
            }
            if (verified->_constant_copies == nullptr)
            {
                verified->_constant_copies = copies;
                verified->_constant_copy_bytes = total;
            }
            [[maybe_unused]] const uint8_t *end = copies + total;
            core::poison(copies, static_cast<size_t>(_COPY_LEAD));
            copies += _COPY_LEAD;
            for (uint32_t index = first; index < count && _PLACES_APART; index++)
            {
                if (places[index] != nullptr)
                {
                    _copy_place(verified, index, &copies);
                }
            }
            for (uint32_t at = 0; at < named.count; at++)
            {
                if (places[named.data[at]] == nullptr)
                {
                    _copy_place(verified, named.data[at], &copies);
                }
            }
            PYCO_SCRIPT_ASSERT(copies == end, "the copies' room is what they take");
            return true;
        }

        verified_t verify(const allocator_t *allocator, program_t *program, rejection_t *rejection, verified_program_t *verified)
        {
            return verify(allocator, program, rejection, verified, verify_options_t{.audit_pins = false});
        }

        // A table of `room` entries, the first `kept` of `old`'s copied, or null when refused (`count` at most `room`).
        template <typename T>
        static T *_made_table(const allocator_t *allocator, const T *old, uint32_t kept, uint32_t room, uint32_t count)
        {
            PYCO_SCRIPT_ASSERT(count <= room && kept <= count, "a table's room for its count");
            T *made = room > 0 ? static_cast<T *>(core::allocate(allocator, sizeof(T) * room, alignof(T))) : nullptr;
            if (made != nullptr && kept > 0)
            {
                memcpy(static_cast<void *>(made), static_cast<const void *>(old), sizeof(T) * kept);
            }
            return made;
        }

        // ---- the host's functions as the run calls them (plans/007-boundary 02)
        // --------------------------------------

        static void _free_host_callees(verified_program_t *verified)
        {
            core::free(verified->_allocator, verified->_host_callees, sizeof(host_callee_t) * verified->_host_callee_count, alignof(host_callee_t));
            core::free(verified->_allocator, verified->_host_places, sizeof(host_place_t) * verified->_host_place_count, alignof(host_place_t));
            core::free(verified->_allocator, verified->_entry_callees, sizeof(entry_callee_t) * verified->_entry_callee_count, alignof(entry_callee_t));
            core::free(verified->_allocator, verified->_entry_places, sizeof(host_place_t) * verified->_entry_place_count, alignof(host_place_t));
            core::free(verified->_allocator, verified->_checked_forms, sizeof(bool) * verified->_checked_form_count, alignof(bool));
            core::free(verified->_allocator, verified->_case_values, sizeof(uint64_t) * verified->_case_value_count, alignof(uint64_t));
            core::free(verified->_allocator, verified->_given_traps, sizeof(uint64_t) * verified->_given_trap_count, alignof(uint64_t));
            verified->_host_callees = nullptr;
            verified->_host_places = nullptr;
            verified->_entry_callees = nullptr;
            verified->_entry_places = nullptr;
            verified->_checked_forms = nullptr;
            verified->_case_values = nullptr;
            verified->_given_traps = nullptr;
            core::destroy(&verified->_form_types);
            core::destroy(&verified->_form_names);
            core::destroy(&verified->_given_types);
            core::destroy(&verified->_asked_types);
            core::destroy(&verified->_given_names);
            core::destroy(&verified->_given_name_ends);
            verified->_host_callee_count = 0;
            verified->_host_place_count = 0;
            verified->_entry_callee_count = 0;
            verified->_entry_place_count = 0;
            verified->_checked_form_count = 0;
            verified->_case_value_count = 0;
            verified->_given_trap_count = 0;
        }

        // Whether each form holds what T6's walk tests, by its bytes where it stands: a `bool`, a presence, a tag, an
        // enum's value. An array, a map and a string are words the run made, which the walk leaves alone.
        static void _mark_checked(const program_t *program, bool *checked)
        {
            uint32_t count = text_form_count(program);
            for (uint32_t index = 0; index < count; index++)
            {
                const text_form_t &form = text_form(program, index);
                bool held = false;
                switch (form.kind)
                {
                case text_kind_t::scalar:
                    held = form.operand == static_cast<uint32_t>(type_t::boolean);
                    break;
                case text_kind_t::enumeration:
                case text_kind_t::optional:
                case text_kind_t::cases:
                case text_kind_t::result:
                case text_kind_t::interface: // its table is one of the program's or none (03 T4)
                    held = true;
                    break;
                case text_kind_t::string:
                case text_kind_t::vector:
                case text_kind_t::handle:
                case text_kind_t::array:
                case text_kind_t::map:
                case text_kind_t::function: // no value a host lends
                    break;
                case text_kind_t::distinct:
                    held = checked[form.operand];
                    break;
                case text_kind_t::structure:
                case text_kind_t::payload:
                case text_kind_t::fixed:
                case text_kind_t::span:
                    for (uint32_t child = 0; child < form.child_count && !held; child++)
                    {
                        held = checked[text_child(program, form.first_child + child).form]; // an earlier form
                    }
                    break;
                }
                checked[index] = held;
            }
        }

        static bool _value_before(const uint64_t &first, const uint64_t &second, void *)
        {
            return first < second;
        }

        // Each enum's cases' values, rising, in the places of its children. False when refused.
        static bool _order_cases(const verified_program_t *verified)
        {
            const program_t *program = &verified->_program;
            bool kept = true;
            for (uint32_t child = 0; child < verified->_case_value_count; child++)
            {
                const text_child_t &named = text_child(program, child);
                verified->_case_values[child] = uint64_t{named.value_high} << 32 | named.value_low;
            }
            for (uint32_t index = 0; index < text_form_count(program) && kept; index++)
            {
                const text_form_t &form = text_form(program, index);
                kept = form.kind != text_kind_t::enumeration || core::stable_sort(core::view_t<uint64_t>{.data = verified->_case_values + form.first_child, .count = form.child_count}, _value_before, nullptr, verified->_allocator);
            }
            return kept;
        }

        // What the places of a call's values are made of: a signature's, or a function's record's.
        struct _taken_t
        {
            core::view_t<const type_t> parameters;
            core::view_t<const parameter_mode_t> modes;
            const slot_t *slots; // its address parameters', in their order
            uint32_t slot_count;
            uint32_t scalars; // its declared results among the registers it gives back
            core::view_t<const uint32_t> forms;
        };

        // A signature's parameters that are no struct result's address, which are its last.
        static uint32_t _declared_parameters(const _taken_t &taken)
        {
            uint32_t records = 0;
            for (uint32_t slot = 0; slot < taken.slot_count; slot++)
            {
                records += taken.slots[slot].kind == slot_kind_t::result ? 1 : 0;
            }
            return taken.parameters.count - records;
        }

        // The places of a call's values, one for each form, into `places`.
        static void _place_values(const verified_program_t *verified, const _taken_t &taken, host_place_t *places)
        {
            const program_t *program = &verified->_program;
            uint32_t parameters = _declared_parameters(taken);
            uint32_t slot = 0;
            uint32_t back = taken.scalars;
            uint32_t scalar = 0;
            uint32_t record = parameters;
            for (uint32_t at = 0; at < taken.forms.count; at++)
            {
                uint32_t form = taken.forms.data[at];
                host_place_t place = {.size = 0, .alignment = 1, .form = form, .record = NO_RECORD, .type = type_t::address, .mode = at < parameters ? taken.modes.data[at] : parameter_mode_t::value, .result = at >= parameters, .writes = at >= parameters, .checked = verified->_checked_forms[form], .counted = false, .at = static_cast<uint8_t>(at), .back = 0};
                if (at < parameters)
                {
                    place.type = taken.parameters.data[at];
                    place.writes = taken.modes.data[at] == parameter_mode_t::mutable_reference;
                    if (place.type == type_t::address)
                    {
                        place.record = taken.slots[slot++].record;
                    }
                    else if (place.writes)
                    {
                        place.back = static_cast<uint8_t>(back++);
                    }
                }
                else
                {
                    const text_form_t *held = &text_form(program, form);
                    while (held->kind == text_kind_t::distinct)
                    {
                        held = &text_form(program, held->operand);
                    }
                    if (held->kind == text_kind_t::scalar || held->kind == text_kind_t::enumeration || held->kind == text_kind_t::handle)
                    {
                        place.type = static_cast<type_t>(held->operand);
                        place.at = static_cast<uint8_t>(scalar++);
                    }
                    else
                    {
                        place.record = held->operand;
                        place.at = static_cast<uint8_t>(record++);
                    }
                }
                if (place.record != NO_RECORD)
                {
                    const record_t shown = bytecode::record(program, place.record);
                    uint32_t held = shown.kind == record_kind_t::span ? shown.fields.data[0] : RECORD_BASE + place.record;
                    place.counted = held >= RECORD_BASE && record_counted(verified, held - RECORD_BASE);
                }
                const layout_t layout = place.record == NO_RECORD ? scalar_layout(place.type) : record_layout(verified, place.record);
                place.size = layout.size;
                place.alignment = layout.alignment;
                places[at] = place;
            }
        }

        // One function a host may enter, or every function of a type: its values' places at `next`, and what a call
        // reads of them all.
        static entry_callee_t _placed(const verified_program_t *verified, const _taken_t &taken, uint32_t function, uint32_t form, host_place_t *next)
        {
            const program_t *program = &verified->_program;
            const uint32_t parameters = _declared_parameters(taken);
            _place_values(verified, taken, next);
            entry_callee_t made = {.function = function, .parameter_count = parameters, .declared_count = taken.forms.count - parameters, .places = next, .written_count = 0, .lent_count = 0, .form = form, .captures = taken.parameters.count, .plain = true, .writes = false, .counted = false, .holds = false, .own_size = 0};
            for (uint32_t at = 0; at < taken.forms.count; at++)
            {
                host_place_t &place = next[at];
                bool record = place.record != NO_RECORD;
                record_kind_t kind = record ? bytecode::record(program, place.record).kind : record_kind_t::structure;
                bool text = kind == record_kind_t::string && !place.writes; // which may be given as one, by `&` too
                place.own = record && !place.result && (place.mode == parameter_mode_t::value || kind == record_kind_t::span || text);
                made.own_size += place.own ? place_aligned(record_layout(verified, place.record).size) : 0;
                made.plain = made.plain && (place.result || !place.checked);
                made.written_count += place.writes ? 1 : 0;
                made.lent_count += record || place.writes ? 1 : 0;
                made.writes = made.writes || (record && place.writes);
                made.counted = made.counted || (place.counted && place.writes);
                made.holds = made.holds || (place.counted && !place.result);
            }
            return made;
        }

        // The functions a host can call, each with its values' places (03-2), and then the types of those it is given
        // (04-3), whose signatures are their records'. `forms` has room for one type's values.
        static void _place_entries(verified_program_t *verified, core::array_t<uint32_t> *forms)
        {
            const program_t *program = &verified->_program;
            const uint32_t callables = callable_count(program);
            host_place_t *next = verified->_entry_places;
            for (uint32_t index = 0; index < callables; index++)
            {
                const callable_t entry = callable(program, index);
                const function_t function = bytecode::function(program, entry.function);
                uint32_t memory = 0;
                while (memory < function.slots.count && function.slots.data[memory].kind == slot_kind_t::memory)
                {
                    memory++;
                }
                const _taken_t taken = {.parameters = function.parameters, .modes = function.modes, .slots = function.slots.data + memory, .slot_count = function.slots.count - memory, .scalars = function.results.count - function.write_back_count, .forms = entry.forms};
                verified->_entry_callees[index] = _placed(verified, taken, entry.function, NO_TYPE_FORM, next);
                next += entry.forms.count;
            }
            uint32_t given = callables;
            for (uint32_t index = 0; index < text_form_count(program); index++)
            {
                const text_form_t &form = text_form(program, index);
                if (form.kind != text_kind_t::function)
                {
                    continue;
                }
                for (uint32_t child = 0; child < form.child_count; child++)
                {
                    forms->data[child] = text_child(program, form.first_child + child).form;
                }
                const signature_t signed_as = signature(program, record(program, form.operand).length);
                const _taken_t taken = {.parameters = signed_as.parameters, .modes = signed_as.modes, .slots = signed_as.slots.data, .slot_count = signed_as.slots.count, .scalars = signed_as.results.count - signed_as.write_back_count, .forms = {.data = forms->data, .count = form.child_count}};
                verified->_entry_callees[given++] = _placed(verified, taken, UINT32_MAX, index, next);
                next += form.child_count;
            }
        }

        // Room for `count` of a kind, `*made` how many there are; false when the allocator refuses.
        template <typename T>
        static bool _room(const allocator_t *allocator, uint32_t count, T **rows, uint32_t *made)
        {
            *rows = count > 0 ? static_cast<T *>(core::allocate(allocator, sizeof(T) * count, alignof(T))) : nullptr;
            *made = *rows != nullptr ? count : 0;
            return *made == count;
        }

        // Every host's function's places and what a call reads of it, from the block, its address not yet given; and
        // the functions a host can call.
        static bool _make_host_callees(verified_program_t *verified)
        {
            const program_t *program = &verified->_program;
            uint32_t count = host_function_count(program);
            uint32_t entries = callable_count(program);
            uint32_t given_places = 0;
            uint32_t most = 0;
            for (uint32_t index = 0; index < text_form_count(program); index++)
            {
                const text_form_t &form = text_form(program, index);
                bool function = form.kind == text_kind_t::function;
                entries += function ? 1 : 0;
                given_places += function ? form.child_count : 0;
                most = function && form.child_count > most ? form.child_count : most;
            }
            // The tables stand for as many of each as the program has. A root of types alone has no function of either
            // kind, and a host asks for its types' values all the same (AQ762).
            const bool functions = count == verified->_host_callee_count && entries == verified->_entry_callee_count;
            if (functions && text_form_count(program) == verified->_checked_form_count && text_child_count(program) == verified->_case_value_count && host_trap_count(program) == verified->_given_trap_count)
            {
                return true;
            }
            _free_host_callees(verified); // the compile-time program's, grown
            uint32_t places = 0;
            for (uint32_t index = 0; index < count; index++)
            {
                places += host_function(program, index).forms.count;
            }
            uint32_t entry_places = given_places;
            for (uint32_t index = 0; index < callable_count(program); index++)
            {
                entry_places += callable(program, index).forms.count;
            }
            const allocator_t *allocator = verified->_allocator;
            uint32_t traps = host_trap_count(program);
            bool kept = _room(allocator, count, &verified->_host_callees, &verified->_host_callee_count) && _room(allocator, places, &verified->_host_places, &verified->_host_place_count) && _room(allocator, entries, &verified->_entry_callees, &verified->_entry_callee_count) &&
                        _room(allocator, entry_places, &verified->_entry_places, &verified->_entry_place_count) && _room(allocator, text_form_count(program), &verified->_checked_forms, &verified->_checked_form_count) &&
                        _room(allocator, text_child_count(program), &verified->_case_values, &verified->_case_value_count) && _room(allocator, traps, &verified->_given_traps, &verified->_given_trap_count) && _order_cases(verified);
            if (!kept)
            {
                return false; // `destroy` gives back what was made
            }
            for (uint32_t trap = 0; trap < traps; trap++)
            {
                verified->_given_traps[trap] = name_hash(host_trap(program, trap).whole);
            }
            _mark_checked(program, verified->_checked_forms);
            core::array_t<uint32_t> forms = {.allocator = allocator};
            kept = core::resize(&forms, most);
            if (kept)
            {
                _place_entries(verified, &forms);
            }
            core::destroy(&forms);
            if (!kept)
            {
                return false;
            }
            host_place_t *next = verified->_host_places;
            for (uint32_t index = 0; index < count; index++)
            {
                const host_function_t called = host_function(program, index);
                const signature_t signed_as = signature(program, called.signature);
                const _taken_t taken = {.parameters = signed_as.parameters, .modes = signed_as.modes, .slots = signed_as.slots.data, .slot_count = signed_as.slots.count, .scalars = signed_as.results.count - signed_as.write_back_count, .forms = called.forms};
                uint32_t parameters = _declared_parameters(taken);
                _place_values(verified, taken, next);
                host_callee_t &made = verified->_host_callees[index];
                made = {.called = nullptr, .function_data = nullptr, .results = signed_as.results.data, .places = next, .parameter_count = parameters, .declared_count = called.forms.count - parameters,
                        .argument_count = signed_as.parameters.count, .result_count = signed_as.results.count, .scalar_count = taken.scalars, .scalars = 0, .all = 0, .settled = called.forms.count - parameters <= 64, .walked = false, .nests = called.effect == host_effect_t::may_call_script, .takes_function = false, .traps = called.traps};
                for (uint32_t at = 0; at < parameters; at++)
                {
                    made.walked = made.walked || (next[at].writes && next[at].record != NO_RECORD && next[at].checked);
                    made.takes_function = made.takes_function || text_form(program, next[at].form).kind == text_kind_t::function;
                    made.scalars |= at < 64 && next[at].record == NO_RECORD ? uint64_t{1} << at : 0;
                }
                for (uint32_t at = 0; at < called.forms.count; at++)
                {
                    const bool declared = at >= parameters;
                    made.all |= declared && at - parameters < 64 ? uint64_t{1} << (at - parameters) : 0;
                    made.settled = made.settled && !(next[at].checked && next[at].writes && (!declared || next[at].record == NO_RECORD));
                }
                next += called.forms.count;
            }
            return true;
        }

        const entry_callee_t &given_callee(const verified_program_t *verified, uint32_t form)
        {
            uint32_t index = callable_count(&verified->_program);
            while (index + 1 < verified->_entry_callee_count && verified->_entry_callees[index].form != form)
            {
                index++;
            }
            PYCO_SCRIPT_ASSERT(index < verified->_entry_callee_count && verified->_entry_callees[index].form == form, "a function's type that a host's function takes");
            return verified->_entry_callees[index];
        }

        void set_host_function(verified_program_t *verified, uint32_t index, void (*called)(host_call_t *call, void *function_data), void *function_data)
        {
            PYCO_SCRIPT_ASSERT(index < verified->_host_callee_count && called != nullptr, "a function of the program's host, given its address");
            verified->_host_callees[index].called = called;
            verified->_host_callees[index].function_data = function_data;
        }

        uint64_t name_hash(core::string_view_t name)
        {
            return core::hash_bytes(name.data, name.length, 0);
        }

        uint64_t host_trap_hash(const verified_program_t *verified, uint32_t index)
        {
            PYCO_SCRIPT_ASSERT(index < verified->_given_trap_count, "a trap of the program's host");
            return verified->_given_traps[index];
        }

        void forget_host(verified_program_t *verified)
        {
            core::destroy(&verified->_form_types);
            core::destroy(&verified->_form_names);
            verified->_form_types.allocator = verified->_allocator;
            verified->_form_names.allocator = verified->_allocator;
            core::destroy(&verified->_given_types);
            core::destroy(&verified->_given_names);
            core::destroy(&verified->_given_name_ends);
            core::destroy(&verified->_asked_types);
            verified->_given_types.allocator = verified->_allocator;
            verified->_given_names.allocator = verified->_allocator;
            verified->_given_name_ends.allocator = verified->_allocator;
            verified->_asked_types.allocator = verified->_allocator;
        }

        bool set_host_type_form(verified_program_t *verified, uint64_t type, uint32_t form)
        {
            PYCO_SCRIPT_ASSERT(type != 0 && (form < text_form_count(&verified->_program) || form == TWO_TYPE_FORMS), "a type of the program's host, and its form");
            return core::insert(&verified->_given_types, type, form);
        }

        uint32_t host_type_form(const verified_program_t *verified, uint64_t type)
        {
            const uint32_t *form = core::find(&verified->_given_types, type);
            return form != nullptr ? *form : NO_TYPE_FORM;
        }

        bool keep_form_type(verified_program_t *verified, uint32_t form, uint64_t type, core::string_view_t name)
        {
            const uint32_t first = verified->_form_names.count;
            bool kept = verified->_form_types.count == 0 ? core::resize(&verified->_form_types, text_form_count(&verified->_program)) : true;
            kept = kept && core::reserve_grown(&verified->_form_names, uint64_t{first} + name.length);
            for (uint32_t at = 0; at < name.length && kept; at++)
            {
                kept = core::push(&verified->_form_names, name.data[at]);
            }
            if (kept)
            {
                verified->_form_types.data[form] = {.type = type, .name_first = first, .name_length = name.length, .declaration = NOT_LISTED};
            }
            return kept;
        }

        void set_form_declaration(verified_program_t *verified, uint32_t form, uint32_t declaration)
        {
            PYCO_SCRIPT_ASSERT(form < verified->_form_types.count, "a form named before its declaration is kept");
            form_type_t *kept = &verified->_form_types.data[form];
            kept->declaration = kept->declaration == NOT_LISTED ? declaration : kept->declaration;
        }

        form_type_t form_type_kept(const verified_program_t *verified, uint32_t form)
        {
            return form < verified->_form_types.count ? verified->_form_types.data[form] : form_type_t{.type = 0, .name_first = 0, .name_length = 0, .declaration = NOT_LISTED};
        }

        core::string_view_t form_type_name(const verified_program_t *verified, uint32_t form)
        {
            const form_type_t kept = form_type_kept(verified, form);
            return {.data = verified->_form_names.data + kept.name_first, .length = kept.name_length};
        }

        const uint8_t *array_elements(const verified_program_t *verified, uint32_t index)
        {
            PYCO_SCRIPT_ASSERT(index < verified->_array_count, "an array of the program's");
            const array_header_t *header = verified->_array_headers[index];
            return header == nullptr ? nullptr : header->elements;
        }

        bool keep_host_name(verified_program_t *verified, core::string_view_t name)
        {
            bool kept = core::reserve_grown(&verified->_given_names, uint64_t{verified->_given_names.count} + name.length);
            for (uint32_t at = 0; at < name.length && kept; at++)
            {
                kept = core::push(&verified->_given_names, name.data[at]);
            }
            return kept && core::push(&verified->_given_name_ends, verified->_given_names.count);
        }

        static core::string_view_t _given_name(const verified_program_t *verified, uint32_t place)
        {
            if (place >= verified->_given_name_ends.count)
            {
                return {};
            }
            uint32_t first = place == 0 ? 0 : verified->_given_name_ends.data[place - 1];
            return {.data = verified->_given_names.data + first, .length = verified->_given_name_ends.data[place] - first};
        }

        core::string_view_t host_value_name(const verified_program_t *verified, uint32_t index, uint32_t at)
        {
            return _given_name(verified, static_cast<uint32_t>(host_callee(verified, index).places - verified->_host_places) + at);
        }

        bool keep_asked_type(verified_program_t *verified, uint64_t type, core::string_view_t name)
        {
            PYCO_SCRIPT_ASSERT(verified->_given_name_ends.count == verified->_host_place_count + verified->_asked_types.count, "every value's name kept before a type's");
            return core::push(&verified->_asked_types, type) && keep_host_name(verified, name);
        }

        uint32_t asked_type(const verified_program_t *verified, uint64_t type)
        {
            for (uint32_t at = 0; at < verified->_asked_types.count; at++)
            {
                if (verified->_asked_types.data[at] == type)
                {
                    return at;
                }
            }
            return UINT32_MAX;
        }

        core::string_view_t asked_type_name(const verified_program_t *verified, uint32_t at)
        {
            return at < verified->_asked_types.count ? _given_name(verified, verified->_host_place_count + at) : core::string_view_t{};
        }

        bool form_checked(const verified_program_t *verified, uint32_t form)
        {
            PYCO_SCRIPT_ASSERT(form < verified->_checked_form_count, "a form of a program that calls its host's functions");
            return verified->_checked_forms[form];
        }

        bool host_functions_given(const verified_program_t *verified)
        {
            for (uint32_t index = 0; index < verified->_host_callee_count; index++)
            {
                if (verified->_host_callees[index].called == nullptr)
                {
                    return false;
                }
            }
            return true;
        }

        // The record tables given back, each by the room they share.
        static void _free_records(verified_program_t *verified)
        {
            uint32_t room = verified->_record_room;
            if (room == 0)
            {
                return;
            }
            core::free(verified->_allocator, verified->_layouts, sizeof(layout_t) * room, alignof(layout_t));
            core::free(verified->_allocator, verified->_plain, sizeof(bool) * room, alignof(bool));
            core::free(verified->_allocator, verified->_counting, sizeof(counting_t) * room, alignof(counting_t));
            core::free(verified->_allocator, verified->_payload_enumerations, sizeof(uint32_t) * room, alignof(uint32_t));
            core::free(verified->_allocator, verified->_payload_cases, sizeof(uint32_t) * room, alignof(uint32_t));
            core::free(verified->_allocator, verified->_fixed_shapes, sizeof(fixed_shape_t) * room, alignof(fixed_shape_t));
        }

        // What a verified program's tables held before a growth (04 R3 (b)): each table's count, all zero for a
        // program verified from nothing.
        struct _derived_t
        {
            uint32_t records;
            uint32_t fields;
            uint32_t functions;
            uint32_t constants;
            uint32_t arrays;
            uint32_t maps;
        };

        // Whether the straight line of a function's code ends with a row of `format`: a run goes on from it at an
        // arrival, whose own stretch is counted there, or not at all.
        static bool _ends_stretch(format_t format)
        {
            return (_ends_block(format) && format != format_t::host_call) || format == format_t::return_values || format == format_t::trap || format == format_t::trap_message;
        }

        // The stretches of the functions from `from` on (`verified_program_t`), after those before it. Two passes over
        // each function's words: each instruction's own steps at its first word, marked where a stretch ends with it,
        // and then from the last word back, each instruction's sum. A word that begins none holds 0, and every
        // instruction is one step at least. False when refused.
        static bool _sum_stretches(verified_program_t *verified, uint32_t from)
        {
            constexpr uint32_t ENDS = 1u << 31;
            const program_t *program = &verified->_program;
            const uint32_t functions = verified->_function_count;
            if (functions == from)
            {
                return true;
            }
            const uint32_t *code = function(program, 0).code.data;
            const function_t last = function(program, functions - 1);
            const uint32_t kept = static_cast<uint32_t>(function(program, from).code.data - code);
            const uint32_t words = static_cast<uint32_t>(last.code.data + last.code.count - code);
            if (!_table_grown(verified->_allocator, &verified->_stretch_steps, &verified->_stretch_room, kept, words))
            {
                return false;
            }
            verified->_stretch_code = code;
            for (uint32_t index = from; index < functions; index++)
            {
                const core::view_t<const uint32_t> own = function(program, index).code;
                uint32_t *steps = verified->_stretch_steps + (own.data - code);
                memset(steps, 0, sizeof(uint32_t) * own.count);
                uint32_t length = 0;
                for (uint32_t at = 0; at < own.count; at += length)
                {
                    instruction_t row = {};
                    PYCO_SCRIPT_UNUSED(decode(own.data, own.count, at, &row, &length));
                    steps[at] = instruction_steps(row.opcode, own.data + at) | (_ends_stretch(opcode_info(row.opcode).format) ? ENDS : 0);
                }
                uint64_t standing = 0;
                for (uint32_t at = own.count; at-- > 0;)
                {
                    if (steps[at] != 0)
                    {
                        standing = (steps[at] & ~ENDS) + ((steps[at] & ENDS) != 0 ? 0 : standing);
                        standing = standing > UINT32_MAX ? UINT32_MAX : standing;
                        steps[at] = static_cast<uint32_t>(standing);
                    }
                }
            }
            return true;
        }

        // The verified program's own tables, from what they held (`from`) to the block's counts (R6): each record's
        // layout, offsets, shape, marks and payloads, each function's call record, then the arrays, the maps and the
        // constants' places as the run reads them. `hashes` the strings' hashes a growth's maps order their keys by, or
        // null for the ranks; `named` the constants whose places the code verified reads (`_make_places`). False when
        // refused, the verified program then to be destroyed.
        static bool _derive(const allocator_t *allocator, verified_program_t *verified, const _derived_t &from, const uint64_t *hashes, core::view_t<const uint32_t> named, bool stretches)
        {
            program_t *program = &verified->_program;
            uint32_t records = record_count(program);
            uint32_t fields = records > 0 ? record(program, records - 1).first + record(program, records - 1).fields.count : 0;
            uint32_t functions = function_count(program);
            const allocator_t *owner = verified->_allocator;
            // The record tables share one room, grown together: each new table made first, then the old ones given
            // back, so a refusal leaves every table as it was.
            uint32_t room = verified->_record_room;
            if (records > room)
            {
                uint32_t grown = room == 0 ? records : core::grown_capacity(room, records);
                layout_t *layouts = _made_table(owner, verified->_layouts, from.records, grown, records);
                bool *plain = layouts ? _made_table(owner, verified->_plain, from.records, grown, records) : nullptr;
                counting_t *counting = plain ? _made_table(owner, verified->_counting, from.records, grown, records) : nullptr;
                uint32_t *enumerations = counting ? _made_table(owner, verified->_payload_enumerations, from.records, grown, records) : nullptr;
                uint32_t *cases = enumerations ? _made_table(owner, verified->_payload_cases, from.records, grown, records) : nullptr;
                fixed_shape_t *shapes = cases ? _made_table(owner, verified->_fixed_shapes, from.records, grown, records) : nullptr;
                if (shapes == nullptr)
                {
                    core::free(owner, layouts, sizeof(layout_t) * grown, alignof(layout_t));
                    core::free(owner, plain, sizeof(bool) * grown, alignof(bool));
                    core::free(owner, counting, sizeof(counting_t) * grown, alignof(counting_t));
                    core::free(owner, enumerations, sizeof(uint32_t) * grown, alignof(uint32_t));
                    core::free(owner, cases, sizeof(uint32_t) * grown, alignof(uint32_t));
                    return false;
                }
                _free_records(verified);
                verified->_layouts = layouts;
                verified->_plain = plain;
                verified->_counting = counting;
                verified->_payload_enumerations = enumerations;
                verified->_payload_cases = cases;
                verified->_fixed_shapes = shapes;
                room = grown;
            }
            verified->_record_room = room;
            verified->_record_count = records;
            uint64_t *wide = fields > from.fields ? static_cast<uint64_t *>(core::allocate(allocator, sizeof(uint64_t) * (fields - from.fields), alignof(uint64_t))) : nullptr;
            if ((fields > from.fields && wide == nullptr) || !_table_grown(owner, &verified->_offsets, &verified->_field_room, from.fields, fields) ||
                !_table_grown(owner, &verified->_callees, &verified->_function_room, from.functions, functions))
            {
                core::free(allocator, wide, sizeof(uint64_t) * (fields - from.fields), alignof(uint64_t));
                return false;
            }
            verified->_field_count = fields;
            verified->_function_count = functions;
            layout_t *layouts = verified->_layouts;
            bool *plain = verified->_plain;
            counting_t *counting = verified->_counting;
            uint32_t *enumerations = verified->_payload_enumerations;
            uint32_t *cases = verified->_payload_cases;
            fixed_shape_t *shapes = verified->_fixed_shapes;
            uint32_t *offsets = verified->_offsets;
            lay_out_records(program, layouts, wide, from.records);
            for (uint32_t index = from.records; index < records; index++)
            {
                enumerations[index] = NO_RECORD;
                cases[index] = 0;
                // A fixed array's shape, read by the run at every element (AQ187); UINT32_MAX for another kind's.
                record_t row = record(program, index);
                bool fixed = record_shape(row.kind) == record_shape_t::fixed;
                uint32_t element = fixed ? row.fields.data[0] : UINT32_MAX;
                uint64_t stride = !fixed ? 0 : (element < TYPE_COUNT ? scalar_layout(static_cast<type_t>(element)).size : layouts[element - RECORD_BASE].size);
                shapes[index] = {.length = fixed ? row.length : 0, .element = element, .stride = static_cast<uint32_t>(stride)};
            }
            uint32_t at = from.fields;
            for (uint32_t index = from.records; index < records; index++)
            {
                // Plain when its fields' bytes are its own, with no gap, and each field is plain: no float, whose
                // bytes don't tell its equality (-0.0, NaN), and a struct field plain itself (R8). An enum is when its
                // tag and its union fill it and each payload is plain and as large as the union: past a smaller one's
                // end, and in an empty optional's value, a program leaves zeros and a host whatever stood there, which
                // is no part of the value (AQ750), so neither type is plain. A fixed array's elements fill it, of
                // length 1 and more (06 R2).
                record_t row = record(program, index);
                record_shape_t shape = record_shape(row.kind);
                bool enumeration = shape == record_shape_t::enumeration;
                bool optional = shape == record_shape_t::optional;
                // Counted when it is a string or an array or holds one (plans/005-data 05 R4, 06 R3), so never plain:
                // its bytes are its strings' and arrays' addresses, not their equality. A string or an array is a leaf,
                // counted where it stands; a record holding one is walked (R26).
                counting[index] = _leaf_counting(row.kind);
                // A span owns nothing: it is counted nowhere, whatever its element (005/07 R23, AQ264).
                for (uint32_t field = 0; field < row.fields.count && counting[index] == counting_t::none && record_holds_fields(shape); field++)
                {
                    counting[index] = row.fields.data[field] >= RECORD_BASE && counting[row.fields.data[field] - RECORD_BASE] != counting_t::none ? counting_t::walked : counting_t::none;
                }
                // Nor is a fixed array of no element, as `_check_memory_records` reads it (AQ651).
                counting[index] = shape == record_shape_t::fixed && row.length == 0 ? counting_t::none : counting[index];
                uint64_t total = enumeration ? scalar_layout(type_t::uint32).size : 0;
                uint64_t largest = 0;
                uint64_t smallest = UINT64_MAX;
                bool all_plain = true;
                for (uint32_t field = 0; field < row.fields.count; field++, at++)
                {
                    offsets[at] = static_cast<uint32_t>(wide[at - from.fields]);
                    // An array's element may name a later record (06 R25, AQ228), whose entries this pass has not
                    // written yet; an array is a word, never plain, so nothing of its element is read, as the layout
                    // pass reads nothing of it. An interface's fields are its members' words, no types (006/02 R3): a
                    // pair is counted and never plain, so nothing of them is read either.
                    if (shape == record_shape_t::word || shape == record_shape_t::pair)
                    {
                        continue;
                    }
                    uint32_t type = row.fields.data[field];
                    bool scalar = type < TYPE_COUNT;
                    all_plain = all_plain && (scalar ? !is_float(static_cast<type_t>(type)) : plain[type - RECORD_BASE]);
                    uint64_t size = scalar ? scalar_layout(static_cast<type_t>(type)).size : layouts[type - RECORD_BASE].size;
                    // A fixed array's one field stands for its length's elements, packed by its element's size (06 R2).
                    total += enumeration ? 0 : (shape == record_shape_t::fixed ? size * row.length : size);
                    largest = size > largest ? size : largest;
                    smallest = size < smallest ? size : smallest;
                    if (enumeration || optional)
                    {
                        enumerations[type - RECORD_BASE] = index;
                        cases[type - RECORD_BASE] = optional ? OPTIONAL_SOME : field;
                    }
                }
                bool filled = enumeration ? smallest == largest && wide[at - 1 - from.fields] == total && total + largest == layouts[index].size : !optional && total == layouts[index].size;
                // A span is never plain (07 R23): its bytes are its view's address, length and size, not its elements.
                plain[index] = all_plain && row.fields.count > 0 && filled && counting[index] == counting_t::none && record_holds_fields(shape);
            }
            core::free(allocator, wide, sizeof(uint64_t) * (fields - from.fields), alignof(uint64_t));
            for (uint32_t index = from.functions; index < functions; index++)
            {
                function_t shown = function(program, index);
                const slot_t *counted = shown.slots.data + shown.counted_first;
                uint32_t place = shown.counted_count > 0 ? counted[0].place : 0;
                uint64_t end = shown.counted_count > 0 ? counted[shown.counted_count - 1].place + layouts[counted[shown.counted_count - 1].record].size : 0;
                // A counted record holds a word, so its size and its place are whole words, and a call zeroes the run a
                // word at a time (AQ651: a record of one byte was called counted, and the zeroing wrote past it).
                PYCO_SCRIPT_ASSERT((shown.counted_count == 0 || end > place) && place % sizeof(uint64_t) == 0 && end % sizeof(uint64_t) == 0, "a function's counted slots are whole words");
                verified->_callees[index] = {.code = shown.code.data,
                                             .constants = shown.constants.data,
                                             .frame_size = shown.frame_size,
                                             .memory_size = shown.memory_size,
                                             .parameter_count = shown.parameters.count,
                                             .counted_count = shown.counted_count,
                                             .counted_slots = counted,
                                             .counted_place = place,
                                             .counted_bytes = static_cast<uint32_t>(end - place)};
            }
            if (!_make_host_callees(verified) || (stretches && !_sum_stretches(verified, from.functions)))
            {
                return false;
            }
            constant_tables(program, &verified->_constant_entries, &verified->_constant_bytes, &verified->_constant_references, &verified->_string_offsets, &verified->_strings);
            verified->_constant_count = memory_constant_count(program);
            verified->_string_count = string_count(program);
            return _make_arrays(verified, from.arrays) && _make_maps(verified, from.arrays, from.maps, hashes) && _make_places(verified, from.constants, named);
        }

        verified_t verify(const allocator_t *allocator, program_t *program, rejection_t *rejection, verified_program_t *verified, const verify_options_t &options)
        {
            *verified = {};
            core::array_t<uint32_t> named = {};
            verified_t outcome = _verify_once(allocator, program, rejection, options, &named);
            if (outcome != verified_t::accepted)
            {
                core::destroy(&named);
                return outcome;
            }
            // The program's own tables (R6), from the program's allocator, which owns its block: the verifier has held
            // every size below 2^31, so each offset is 32 bits.
            *verified = {._program = *program, ._allocator = program->allocator, ._grown_blocks = {.allocator = program->allocator}};
            bool derived = _derive(allocator, verified, {}, nullptr, {.data = named.data, .count = named.count}, options.stretches);
            core::destroy(&named);
            if (!derived)
            {
                // Refused: everything made here is freed, the block stays the caller's and `verified` is empty.
                verified->_program = {};
                destroy(verified);
                return verified_t::refused;
            }
            *program = {};
            return outcome;
        }

        // The compile-time program's verifier, kept between its growths (04 R3 (b), R19): its state, and the block's
        // program it reads, the verified program's own.
        struct resumable_t
        {
            _verifier_t verifier;
            const allocator_t *allocator;
            _derived_t derived;
        };

        static _derived_t _derived_counts(const verified_program_t *verified)
        {
            return {.records = verified->_record_count,
                    .fields = verified->_field_count,
                    .functions = verified->_function_count,
                    .constants = verified->_constant_count,
                    .arrays = verified->_array_count,
                    .maps = verified->_map_count};
        }

        verified_t verify_resumable(const allocator_t *allocator, program_t *program, rejection_t *rejection, verified_program_t *verified, resumable_t **resumable)
        {
            *verified = {};
            *resumable = static_cast<resumable_t *>(core::allocate(allocator, sizeof(resumable_t), alignof(resumable_t)));
            if (*resumable == nullptr)
            {
                return verified_t::refused;
            }
            // Its state reads the verified program's block, which the block moves into first.
            *verified = {._program = *program, ._allocator = program->allocator, ._grown_blocks = {.allocator = program->allocator}};
            *program = {};
            resumable_t *held = *resumable;
            held->allocator = allocator;
            held->derived = {};
            held->verifier = _make_verifier(allocator, &verified->_program, rejection, {.audit_pins = false, .room = true, .every_row = true});
            verified_t outcome = _verify_pass(&held->verifier);
            const core::array_t<uint32_t> &named = held->verifier.named_constants;
            if (outcome == verified_t::accepted && !_derive(allocator, verified, {}, nullptr, {.data = named.data, .count = named.count}, true))
            {
                outcome = verified_t::refused;
            }
            held->derived = _derived_counts(verified);
            return outcome;
        }

        verified_t verify_more(resumable_t *resumable, verified_program_t *verified, rejection_t *rejection)
        {
            _verifier_t *verifier = &resumable->verifier;
            verifier->rejection = rejection;
            verifier->from = verifier->resume;
            verifier->resuming = true;
            core::clear(&verifier->named_constants);
            verified_t outcome = _verify_pass(verifier);
            if (outcome == verified_t::accepted && !_derive(resumable->allocator, verified, resumable->derived, verifier->string_hashes.data, {.data = verifier->named_constants.data, .count = verifier->named_constants.count}, true))
            {
                outcome = verified_t::refused;
            }
            resumable->derived = _derived_counts(verified);
            return outcome;
        }

        void destroy(resumable_t *resumable)
        {
            if (resumable != nullptr)
            {
                _destroy_verifier(&resumable->verifier);
                core::free(resumable->allocator, resumable, sizeof(resumable_t), alignof(resumable_t));
            }
        }

        uint8_t *grown_block(verified_program_t *verified)
        {
            return verified->_program.block;
        }

        const program_t *program(const verified_program_t *verified)
        {
            return &verified->_program;
        }

        uint64_t map_word(const verified_program_t *verified, uint32_t index)
        {
            PYCO_SCRIPT_ASSERT(index < verified->_map_count, "a map of the program");
            return verified->_map_words[index];
        }

        uint64_t array_word(const verified_program_t *verified, uint32_t index)
        {
            PYCO_SCRIPT_ASSERT(index < verified->_array_count, "an array of the program");
            return reinterpret_cast<uintptr_t>(verified->_array_headers[index]);
        }

        uint32_t field_offset(const verified_program_t *verified, uint32_t index, uint32_t field)
        {
            const uint32_t *entry = reinterpret_cast<const uint32_t *>(verified->_program.block + reinterpret_cast<const _header_t *>(verified->_program.block)->sections[static_cast<uint32_t>(_section_t::records)].offset) + _RECORD_WORDS * index;
            PYCO_SCRIPT_ASSERT(index < verified->_record_count && field < entry[1], "a field of a record of the program");
            return verified->_offsets[entry[0] + field];
        }

        bool record_plain(const verified_program_t *verified, uint32_t index)
        {
            PYCO_SCRIPT_ASSERT(index < verified->_record_count, "a record of the program");
            return verified->_plain[index];
        }

        uint32_t presence_offset(const verified_program_t *verified, uint32_t index)
        {
            record_t row = record(&verified->_program, index);
            PYCO_SCRIPT_ASSERT(row.kind == record_kind_t::optional, "an optional record of the program");
            return static_cast<uint32_t>(record_layout(verified, row.fields.data[0] - RECORD_BASE).size);
        }

        uint32_t payload_enumeration(const verified_program_t *verified, uint32_t index)
        {
            PYCO_SCRIPT_ASSERT(index < verified->_record_count && verified->_payload_enumerations[index] != NO_RECORD, "a payload record of the program");
            return verified->_payload_enumerations[index];
        }

        uint32_t payload_case(const verified_program_t *verified, uint32_t index)
        {
            PYCO_SCRIPT_ASSERT(index < verified->_record_count && verified->_payload_enumerations[index] != NO_RECORD, "a payload record of the program");
            return verified->_payload_cases[index];
        }

        void destroy(verified_program_t *verified)
        {
            // Each table by its room, which a program verified once has as its count.
            _free_records(verified);
            core::free(verified->_allocator, verified->_constant_places, sizeof(const uint8_t *) * verified->_constant_room, alignof(const uint8_t *));
            core::unpoison(verified->_constant_copies, static_cast<size_t>(verified->_constant_copy_bytes)); // the room between the copies (`_copy_place`)
            core::free(verified->_allocator, verified->_constant_copies, static_cast<size_t>(verified->_constant_copy_bytes), PLACE_ALIGNMENT);
            core::free(verified->_allocator, verified->_offsets, sizeof(uint32_t) * verified->_field_room, alignof(uint32_t));
            core::free(verified->_allocator, verified->_callees, sizeof(callee_t) * verified->_function_room, alignof(callee_t));
            _free_host_callees(verified);
            core::free(verified->_allocator, verified->_stretch_steps, sizeof(uint32_t) * verified->_stretch_room, alignof(uint32_t));
            core::free(verified->_allocator, verified->_array_headers, sizeof(array_header_t *) * verified->_array_room, alignof(array_header_t *));
            core::free(verified->_allocator, verified->_arrays, static_cast<size_t>(verified->_array_bytes), PLACE_ALIGNMENT);
            core::free(verified->_allocator, verified->_map_words, sizeof(uint64_t) * verified->_map_room, alignof(uint64_t));
            core::free(verified->_allocator, verified->_maps, static_cast<size_t>(verified->_map_bytes), PLACE_ALIGNMENT);
            for (uint32_t at = 0; at + 2 < verified->_grown_blocks.count; at += 3)
            {
                core::unpoison(reinterpret_cast<const uint8_t *>(static_cast<uintptr_t>(verified->_grown_blocks.data[at])), static_cast<size_t>(verified->_grown_blocks.data[at + 1])); // a growth's copies'
                core::free(verified->_allocator, reinterpret_cast<uint8_t *>(static_cast<uintptr_t>(verified->_grown_blocks.data[at])), static_cast<size_t>(verified->_grown_blocks.data[at + 1]),
                           static_cast<size_t>(verified->_grown_blocks.data[at + 2]));
            }
            core::destroy(&verified->_grown_blocks);
            destroy(&verified->_program);
            *verified = {};
        }

        // ---- the compile-time program's equality (plans/006-abstraction 04 R19) -------------------------------------

        // Where the whole program's arrays and maps stand, each kind in its one allocation, since it was verified from
        // nothing (`_make_arrays`, `_make_maps`). By their places, never their addresses: an address's probes differ
        // from one process to the next, and the fuzzer's coverage counts them, so its run would not be its seed's
        // alone (AQ674). A string's word needs no place, both programs standing on one block.
        static bool _standing_made(const verified_program_t *whole, _standing_t *standing)
        {
            bool kept = true;
            for (uint32_t index = 0; index < whole->_array_count && kept; index++)
            {
                uint64_t word = array_word(whole, index);
                kept = word == 0 || core::insert(&standing->arrays, word - reinterpret_cast<uintptr_t>(whole->_arrays), index);
            }
            for (uint32_t index = 0; index < whole->_map_count && kept; index++)
            {
                uint64_t word = map_word(whole, index);
                kept = word == 0 || core::insert(&standing->maps, word - reinterpret_cast<uintptr_t>(whole->_maps), index);
            }
            return kept;
        }

        // `count` values of `type` alike, the whole program's at `one` and the grown one's at `other`: the first's
        // bytes, each word in them made the grown program's in `scratch`, are the second's.
        static bool _values_alike(const verified_program_t *whole, const _standing_t *standing, const uint8_t *one, const uint8_t *other, uint32_t type, uint64_t count, core::array_t<uint8_t> *scratch)
        {
            uint64_t size = type < TYPE_COUNT ? scalar_layout(static_cast<type_t>(type)).size : whole->_layouts[type - RECORD_BASE].size;
            if (count * size == 0)
            {
                return true;
            }
            if (!core::resize(scratch, static_cast<uint32_t>(count * size)))
            {
                return false;
            }
            memcpy(scratch->data, one, static_cast<size_t>(count * size));
            for (uint64_t at = 0; type >= RECORD_BASE && at < count; at++)
            {
                _translate_words(whole, type - RECORD_BASE, scratch->data + at * size, standing);
            }
            return memcmp(scratch->data, other, static_cast<size_t>(count * size)) == 0;
        }

        static bool _unlike(core::string_builder_t *message, const char *what, uint32_t index)
        {
            PYCO_SCRIPT_UNUSED(core::append(message, core::text("the grown program's ")) && core::append(message, core::text(what)) && core::append(message, core::text(" ")) && core::append_unsigned(message, index) &&
                               core::append(message, core::text(" is not the program's verified from nothing")));
            return false;
        }

        bool verified_alike(const verified_program_t *whole, const verified_program_t *grown, core::string_builder_t *message)
        {
            if (whole->_program.block != grown->_program.block || whole->_record_count != grown->_record_count || whole->_field_count != grown->_field_count || whole->_function_count != grown->_function_count ||
                whole->_constant_count != grown->_constant_count || whole->_string_count != grown->_string_count || whole->_array_count != grown->_array_count || whole->_map_count != grown->_map_count ||
                (whole->_stretch_steps == nullptr) != (grown->_stretch_steps == nullptr))
            {
                return _unlike(message, "count of a table", 0);
            }
            for (uint32_t index = 0; index < whole->_record_count; index++)
            {
                const layout_t &one = whole->_layouts[index];
                const layout_t &other = grown->_layouts[index];
                const fixed_shape_t &shape = whole->_fixed_shapes[index];
                const fixed_shape_t &grown_shape = grown->_fixed_shapes[index];
                if (one.size != other.size || one.alignment != other.alignment || one.depth != other.depth || whole->_plain[index] != grown->_plain[index] || whole->_counting[index] != grown->_counting[index] ||
                    whole->_payload_enumerations[index] != grown->_payload_enumerations[index] || whole->_payload_cases[index] != grown->_payload_cases[index] || shape.length != grown_shape.length ||
                    shape.element != grown_shape.element || shape.stride != grown_shape.stride)
                {
                    return _unlike(message, "record", index);
                }
            }
            for (uint32_t index = 0; index < whole->_field_count; index++)
            {
                if (whole->_offsets[index] != grown->_offsets[index])
                {
                    return _unlike(message, "field", index);
                }
            }
            for (uint32_t index = 0; index < whole->_function_count; index++)
            {
                const callee_t &one = whole->_callees[index];
                const callee_t &other = grown->_callees[index];
                if (one.code != other.code || one.constants != other.constants || one.frame_size != other.frame_size || one.memory_size != other.memory_size || one.parameter_count != other.parameter_count ||
                    one.counted_count != other.counted_count || one.counted_slots != other.counted_slots || one.counted_place != other.counted_place || one.counted_bytes != other.counted_bytes)
                {
                    return _unlike(message, "function", index);
                }
                const uint64_t first = whole->_stretch_steps != nullptr ? static_cast<uint64_t>(one.code - whole->_stretch_code) : 0;
                for (uint32_t word = 0; whole->_stretch_steps != nullptr && word < function(&whole->_program, index).code.count; word++)
                {
                    if (whole->_stretch_steps[first + word] != grown->_stretch_steps[first + word])
                    {
                        return _unlike(message, "stretch of a function", index);
                    }
                }
            }
            const allocator_t *allocator = whole->_allocator;
            _standing_t standing = {.grown = grown, .arrays = {.allocator = allocator, .seed = 0}, .maps = {.allocator = allocator, .seed = 0}};
            core::array_t<uint8_t> scratch = {.allocator = allocator};
            bool alike = _standing_made(whole, &standing);
            for (uint32_t index = 0; index < whole->_array_count && alike; index++)
            {
                const array_header_t *one = whole->_array_headers[index];
                const array_header_t *other = grown->_array_headers[index];
                alike = (one == nullptr) == (other == nullptr);
                alike = alike && (one == nullptr || (one->count == other->count && one->length == other->length && one->capacity == other->capacity && one->element == other->element && one->owner == other->owner &&
                                                     _values_alike(whole, &standing, one->elements, other->elements, one->element, one->length, &scratch)));
                alike = alike || _unlike(message, "array", index);
            }
            for (uint32_t index = 0; index < whole->_map_count && alike; index++)
            {
                // Its header, then each entry's stored hash, key and value, then its index, where the key order placed
                // each entry: the grown program's strings ordered by hash, length and bytes, the ranks' order (D).
                const map_header_t *one = reinterpret_cast<const map_header_t *>(static_cast<uintptr_t>(whole->_map_words[index]));
                const map_header_t *other = reinterpret_cast<const map_header_t *>(static_cast<uintptr_t>(grown->_map_words[index]));
                alike = (one == nullptr) == (other == nullptr);
                alike = alike && (one == nullptr || memcmp(one, other, sizeof(map_header_t)) == 0);
                for (uint32_t entry = 0; one != nullptr && entry < one->length && alike; entry++)
                {
                    const uint8_t *first = reinterpret_cast<const uint8_t *>(one + 1) + uint64_t{entry} * one->entry_bytes;
                    const uint8_t *second = reinterpret_cast<const uint8_t *>(other + 1) + uint64_t{entry} * one->entry_bytes;
                    alike = memcmp(first, second, MAP_KEY_OFFSET) == 0 && _values_alike(whole, &standing, first + MAP_KEY_OFFSET, second + MAP_KEY_OFFSET, one->key, 1, &scratch) &&
                            _values_alike(whole, &standing, first + one->value_offset, second + one->value_offset, one->value, 1, &scratch);
                }
                uint64_t index_at = one != nullptr ? uint64_t{one->capacity} * one->entry_bytes : 0;
                alike = alike && (one == nullptr || memcmp(reinterpret_cast<const uint8_t *>(one + 1) + index_at, reinterpret_cast<const uint8_t *>(other + 1) + index_at, sizeof(uint64_t) << one->index_bits) == 0);
                alike = alike || _unlike(message, "map", index);
            }
            for (uint32_t index = 0; index < whole->_constant_count && alike; index++)
            {
                // Its place: the same bytes of the block, or in both a copy, its words the grown program's, or in
                // neither one. With the address sanitizer every place is a copy (`_PLACES_APART`).
                uint32_t held = whole->_constant_entries[5 * index];
                const uint8_t *one = whole->_constant_places[index];
                const uint8_t *other = grown->_constant_places[index];
                bool copied = one != nullptr && other != nullptr && (_PLACES_APART || record_counted(whole, held));
                alike = copied ? _values_alike(whole, &standing, one, other, RECORD_BASE + held, 1, &scratch) : one == other;
                alike = alike || _unlike(message, "struct constant", index);
            }
            core::destroy(&standing.arrays);
            core::destroy(&standing.maps);
            core::destroy(&scratch);
            return alike;
        }
    } // namespace bytecode
} // namespace pyco_script
