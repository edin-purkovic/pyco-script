// bytecode/bytecode_program.cpp - a program's block and its builder (bytecode.h). The block is a header and its
// sections, each at an offset a multiple of 8 from the block's start, which the allocator aligns to 8, so every
// section's elements are read in place. Its integers are the host's own byte order, little-endian on every target M3
// builds; the M8 file format writes the sections as they are (D18).
//
// The sections, in this order: the functions' records; the signatures' types, a byte each; the constant pools, 64-bit
// slots; the code, 32-bit words; the jump tables' directory and the tables; the names' bytes; the callable functions
// by name, for `find`; the debug entries, empty without debug info; the modes and the debug info's paths; and the
// records, each with its kind, their fields, the functions' slots and the struct constants (plans/005-data 01 R17,
// 03 R9), the strings (05 R1), the text forms, their children, formats and names (05 R25, R27), the signatures and
// their slots (plans/006-abstraction 01 R3), and the method tables and their functions (plans/006-abstraction 02 R3).

#include "charges.h"
#include "block.h"

namespace pyco_script
{
    namespace bytecode
    {
        // ---- reading ------------------------------------------------------------------------------------------------

        static const _header_t *_header(const program_t *program)
        {
            return reinterpret_cast<const _header_t *>(program->block);
        }

        template <typename T>
        static const T *_section(const program_t *program, _section_t section)
        {
            return reinterpret_cast<const T *>(program->block + _header(program)->sections[static_cast<uint32_t>(section)].offset);
        }

        static const _function_record_t &_record(const program_t *program, uint32_t index)
        {
            PYCO_SCRIPT_ASSERT(index < _header(program)->function_count, "a function of the program");
            return _section<_function_record_t>(program, _section_t::functions)[index];
        }

        uint32_t function_count(const program_t *program)
        {
            return _header(program)->function_count;
        }

        function_t function(const program_t *program, uint32_t index)
        {
            const _function_record_t &record = _record(program, index);
            const type_t *types = _section<type_t>(program, _section_t::types) + record.types_first;
            return {
                .name = {.data = _section<char>(program, _section_t::names) + record.name_first, .length = record.name_length},
                .parameters = {.data = types, .count = record.parameter_count},
                .modes = {.data = _section<parameter_mode_t>(program, _section_t::modes) + record.modes_first, .count = record.parameter_count},
                .results = {.data = types + record.parameter_count, .count = record.result_count},
                .write_back_count = record.write_back_count,
                .frame_size = record.frame_size,
                .code = {.data = _section<uint32_t>(program, _section_t::code) + record.code_first, .count = record.code_count},
                .constants = {.data = _section<uint64_t>(program, _section_t::constants) + record.constants_first, .count = record.constants_count},
                .table_count = record.tables_count,
                .name_range = {.start = {record.name_start}, .end = {record.name_end}},
                .name_position = record.name_position,
                .entries = {.data = _section<debug_entry_t>(program, _section_t::debug) + record.debug_first, .count = record.debug_count},
                .slots = {.data = _section<slot_t>(program, _section_t::slots) + record.slots_first, .count = record.slots_count},
                .memory_size = record.memory_size,
                .counted_first = record.counted_first,
                .counted_count = record.counted_count,
                .no_source = (record.flags & FUNCTION_NO_SOURCE) != 0,
                .inlined = {.data = _section<inlined_call_t>(program, _section_t::inlined_calls) + record.inlined_first, .count = record.inlined_count},
                .inlined_runs = {.data = _section<inlined_run_t>(program, _section_t::inlined_runs) + record.runs_first, .count = record.runs_count},
            };
        }

        uint32_t inlined_at(const function_t &function, uint32_t offset)
        {
            uint32_t low = 0;
            uint32_t high = function.inlined_runs.count;
            while (low < high)
            {
                const uint32_t middle = low + (high - low) / 2;
                if (function.inlined_runs.data[middle].offset <= offset)
                {
                    low = middle + 1;
                }
                else
                {
                    high = middle;
                }
            }
            return low == 0 ? 0 : function.inlined_runs.data[low - 1].call;
        }

        static uint32_t _words(const program_t *program, _section_t section)
        {
            return _header(program)->sections[static_cast<uint32_t>(section)].size / static_cast<uint32_t>(sizeof(uint32_t));
        }

        uint32_t signature_count(const program_t *program)
        {
            return _words(program, _section_t::signatures) / _SIGNATURE_WORDS;
        }

        // The address parameters among a signature's parameters, each a slot of its run.
        static uint32_t _address_count(const type_t *parameters, uint32_t count)
        {
            uint32_t addresses = 0;
            for (uint32_t index = 0; index < count; index++)
            {
                addresses += parameters[index] == type_t::address ? 1 : 0;
            }
            return addresses;
        }

        uint32_t method_table_count(const program_t *program)
        {
            return _words(program, _section_t::method_tables) / _METHOD_TABLE_WORDS;
        }

        method_table_t method_table(const program_t *program, uint32_t index)
        {
            PYCO_SCRIPT_ASSERT(index < method_table_count(program), "a method table of the program");
            const uint32_t *entry = _section<uint32_t>(program, _section_t::method_tables) + _METHOD_TABLE_WORDS * index;
            uint32_t members = record(program, entry[0]).fields.count;
            return {.interface = entry[0], .held = entry[1], .functions = {.data = _section<uint32_t>(program, _section_t::method_table_functions) + entry[2], .count = members}};
        }

        signature_t signature(const program_t *program, uint32_t index)
        {
            PYCO_SCRIPT_ASSERT(index < signature_count(program), "a signature of the program");
            const uint32_t *entry = _section<uint32_t>(program, _section_t::signatures) + _SIGNATURE_WORDS * index;
            const type_t *types = _section<type_t>(program, _section_t::types) + entry[0];
            return {
                .parameters = {.data = types, .count = entry[1]},
                .modes = {.data = _section<parameter_mode_t>(program, _section_t::modes) + entry[4], .count = entry[1]},
                .results = {.data = types + entry[1], .count = entry[2]},
                .write_back_count = entry[3],
                .slots = {.data = _section<slot_t>(program, _section_t::signature_slots) + entry[5], .count = _address_count(types, entry[1])},
            };
        }

        uint32_t record_count(const program_t *program)
        {
            return _words(program, _section_t::records) / _RECORD_WORDS;
        }

        record_t record(const program_t *program, uint32_t index)
        {
            PYCO_SCRIPT_ASSERT(index < record_count(program), "a record of the program");
            const uint32_t *entry = _section<uint32_t>(program, _section_t::records) + _RECORD_WORDS * index;
            return {.fields = {.data = _section<uint32_t>(program, _section_t::record_fields) + entry[0], .count = entry[1]}, .kind = static_cast<record_kind_t>(entry[2]), .length = entry[3], .first = entry[0]};
        }

        core::view_t<const uint32_t> declared_layout(const program_t *program, const record_t &row)
        {
            if (row.kind != record_kind_t::structure || row.length == 0)
            {
                return {};
            }
            return {.data = _section<uint32_t>(program, _section_t::record_layouts) + row.length - 1, .count = DECLARED_LAYOUT_WORDS + row.fields.count};
        }

        uint32_t declared_layout_words(const program_t *program)
        {
            return _header(program)->sections[static_cast<uint32_t>(_section_t::record_layouts)].size / static_cast<uint32_t>(sizeof(uint32_t));
        }

        uint32_t memory_constant_count(const program_t *program)
        {
            return _words(program, _section_t::memory_constants) / 5;
        }

        memory_constant_t memory_constant(const program_t *program, uint32_t index)
        {
            PYCO_SCRIPT_ASSERT(index < memory_constant_count(program), "a struct constant of the program");
            const uint32_t *entry = _section<uint32_t>(program, _section_t::memory_constants) + 5 * index;
            return {.record = entry[0], .bytes = {.data = _section<uint8_t>(program, _section_t::memory_bytes) + entry[1], .count = entry[2]}, .references = {.data = _section<uint32_t>(program, _section_t::constant_references) + 3 * entry[3], .count = 3 * entry[4]}};
        }

        uint32_t string_count(const program_t *program)
        {
            return _words(program, _section_t::string_directory);
        }

        void constant_tables(const program_t *program, const uint32_t **constant_entries, const uint8_t **constant_bytes, const uint32_t **constant_references, const uint32_t **string_offsets, const uint8_t **strings)
        {
            *constant_entries = _section<uint32_t>(program, _section_t::memory_constants);
            *constant_bytes = _section<uint8_t>(program, _section_t::memory_bytes);
            *constant_references = _section<uint32_t>(program, _section_t::constant_references);
            *string_offsets = _section<uint32_t>(program, _section_t::string_directory);
            *strings = _section<uint8_t>(program, _section_t::strings);
        }

        const string_header_t *string(const program_t *program, uint32_t index)
        {
            PYCO_SCRIPT_ASSERT(index < string_count(program), "a string of the program");
            uint32_t offset = _section<uint32_t>(program, _section_t::string_directory)[index];
            return reinterpret_cast<const string_header_t *>(_section<uint8_t>(program, _section_t::strings) + offset);
        }

        uint32_t array_count(const program_t *program)
        {
            return _words(program, _section_t::array_directory) / 4;
        }

        array_constant_t array_constant(const program_t *program, uint32_t index)
        {
            PYCO_SCRIPT_ASSERT(index < array_count(program), "an array of the program");
            const uint32_t *entry = _section<uint32_t>(program, _section_t::array_directory) + 4 * index;
            return {.element = entry[0], .length = entry[2], .bytes = {.data = _section<uint8_t>(program, _section_t::array_bytes) + entry[1], .count = entry[3]}};
        }

        uint32_t map_count(const program_t *program)
        {
            return _words(program, _section_t::map_directory) / 5;
        }

        map_constant_t map_constant(const program_t *program, uint32_t index)
        {
            PYCO_SCRIPT_ASSERT(index < map_count(program), "a map of the program");
            const uint32_t *entry = _section<uint32_t>(program, _section_t::map_directory) + 5 * index;
            return {.record = entry[0], .length = entry[2], .bytes = {.data = _section<uint8_t>(program, _section_t::map_bytes) + entry[1], .count = entry[3]}, .arrays_before = entry[4]};
        }

        template <typename T>
        static uint32_t _elements(const program_t *program, _section_t section)
        {
            return _header(program)->sections[static_cast<uint32_t>(section)].size / static_cast<uint32_t>(sizeof(T));
        }

        uint32_t text_form_count(const program_t *program)
        {
            return _elements<text_form_t>(program, _section_t::text_forms);
        }

        const text_form_t &text_form(const program_t *program, uint32_t index)
        {
            PYCO_SCRIPT_ASSERT(index < text_form_count(program), "a text form of the program");
            return _section<text_form_t>(program, _section_t::text_forms)[index];
        }

        const text_child_t &text_child(const program_t *program, uint32_t index)
        {
            PYCO_SCRIPT_ASSERT(index < _elements<text_child_t>(program, _section_t::text_children), "a text form's child");
            return _section<text_child_t>(program, _section_t::text_children)[index];
        }

        core::string_view_t text_name(const program_t *program, uint32_t first, uint32_t length)
        {
            PYCO_SCRIPT_ASSERT(uint64_t{first} + length <= _elements<char>(program, _section_t::text_names), "a text name of the program");
            return {.data = _section<char>(program, _section_t::text_names) + first, .length = length};
        }

        uint32_t text_child_count(const program_t *program)
        {
            return _elements<text_child_t>(program, _section_t::text_children);
        }

        uint32_t text_names_size(const program_t *program)
        {
            return _elements<char>(program, _section_t::text_names);
        }

        uint32_t host_type_count(const program_t *program)
        {
            return _elements<uint32_t>(program, _section_t::host_types);
        }

        uint32_t host_type(const program_t *program, uint32_t index)
        {
            PYCO_SCRIPT_ASSERT(index < host_type_count(program), "a type of the program's host");
            return _section<uint32_t>(program, _section_t::host_types)[index];
        }

        uint32_t host_constant_count(const program_t *program)
        {
            return _elements<uint32_t>(program, _section_t::host_constants) / _HOST_CONSTANT_WORDS;
        }

        host_constant_t host_constant(const program_t *program, uint32_t index)
        {
            PYCO_SCRIPT_ASSERT(index < host_constant_count(program), "a constant of the program's host");
            const uint32_t *entry = _section<uint32_t>(program, _section_t::host_constants) + _HOST_CONSTANT_WORDS * index;
            bool named = uint64_t{entry[0]} + entry[1] <= _elements<char>(program, _section_t::host_names);
            return {.name = {.data = _section<char>(program, _section_t::host_names) + (named ? entry[0] : 0), .length = named ? entry[1] : 0}, .form = entry[2], .value = uint64_t{entry[4]} << 32 | entry[3]};
        }

        uint32_t host_function_count(const program_t *program)
        {
            return _elements<uint32_t>(program, _section_t::host_functions) / _HOST_FUNCTION_WORDS;
        }

        // `count` words of a section from `first`, none where they are not all its own.
        static core::view_t<const uint32_t> _words_from(const program_t *program, _section_t section, uint32_t first, uint32_t count)
        {
            bool held = uint64_t{first} + count <= _elements<uint32_t>(program, section);
            return {.data = _section<uint32_t>(program, section) + (held ? first : 0), .count = held ? count : 0};
        }

        host_function_t host_function(const program_t *program, uint32_t index)
        {
            PYCO_SCRIPT_ASSERT(index < host_function_count(program), "a function of the program's host");
            const uint32_t *entry = _section<uint32_t>(program, _section_t::host_functions) + _HOST_FUNCTION_WORDS * index;
            uint32_t dot = entry[1] == 0 ? 0 : 1;
            bool named = uint64_t{entry[0]} + entry[1] + dot + entry[3] <= _elements<char>(program, _section_t::host_names);
            const char *names = _section<char>(program, _section_t::host_names) + (named ? entry[0] : 0);
            // A form for each parameter and declared result: the signature's, but its write-backs, and its results'
            // slots are among its parameters.
            signature_t taken = entry[4] < signature_count(program) ? signature(program, entry[4]) : signature_t{};
            uint32_t forms = taken.parameters.count + (taken.results.count > taken.write_back_count ? taken.results.count - taken.write_back_count : 0);
            return {.module = {.data = names, .length = named ? entry[1] : 0},
                    .type_form = entry[2] == 0 ? NO_TYPE_FORM : entry[2] - 1,
                    .name = {.data = names + (named ? entry[1] + dot : 0), .length = named ? entry[3] : 0},
                    .signature = entry[4],
                    .effect = static_cast<host_effect_t>(entry[5]),
                    .forms = _words_from(program, _section_t::host_function_forms, entry[6], forms),
                    .traps = _words_from(program, _section_t::host_function_traps, entry[7], entry[8])};
        }

        uint32_t host_trap_count(const program_t *program)
        {
            return _elements<uint32_t>(program, _section_t::host_traps) / _HOST_TRAP_WORDS;
        }

        host_trap_t host_trap(const program_t *program, uint32_t index)
        {
            PYCO_SCRIPT_ASSERT(index < host_trap_count(program), "a trap of the program's host");
            const uint32_t *entry = _section<uint32_t>(program, _section_t::host_traps) + _HOST_TRAP_WORDS * index;
            bool named = uint64_t{entry[0]} + entry[1] + 1 + entry[2] <= _elements<char>(program, _section_t::host_names);
            const char *names = _section<char>(program, _section_t::host_names) + (named ? entry[0] : 0);
            return {.module = {.data = names, .length = named ? entry[1] : 0},
                    .name = {.data = names + (named ? entry[1] + 1 : 0), .length = named ? entry[2] : 0},
                    .whole = {.data = names, .length = named ? entry[1] + 1 + entry[2] : 0}};
        }

        uint32_t text_format_count(const program_t *program)
        {
            return _elements<text_format_t>(program, _section_t::text_formats);
        }

        const text_format_t &text_format_at(const program_t *program, uint32_t index)
        {
            PYCO_SCRIPT_ASSERT(index < text_format_count(program), "a format of the program");
            return _section<text_format_t>(program, _section_t::text_formats)[index];
        }

        text_format_t text_format(uint32_t form, const core::format_specifier_t &specifier)
        {
            PYCO_SCRIPT_ASSERT(specifier.width <= core::FORMAT_FIELD_MAXIMUM && specifier.precision <= core::FORMAT_FIELD_MAXIMUM, "a specifier within E9921's limit");
            uint32_t width = specifier.has_width ? specifier.width : 0;
            uint32_t precision = specifier.has_precision ? specifier.precision : 0;
            uint32_t flags = (specifier.zero_pad ? TEXT_ZERO_PAD : 0) | (specifier.has_precision ? TEXT_PRECISION : 0) | (static_cast<uint32_t>(specifier.letter) << TEXT_LETTER_SHIFT);
            return {.form = form, .fields = width | (precision << 16), .flags = flags};
        }

        core::format_specifier_t text_specifier(const text_format_t &format)
        {
            uint32_t width = format.fields & 0xFFFF;
            return {.zero_pad = (format.flags & TEXT_ZERO_PAD) != 0,
                    .has_width = width != 0,
                    .has_precision = (format.flags & TEXT_PRECISION) != 0,
                    .letter = static_cast<core::specifier_letter_t>(format.flags >> TEXT_LETTER_SHIFT),
                    .width = width,
                    .precision = format.fields >> 16,
                    .padding_end = 0,
                    .precision_end = 0};
        }

        table_t table(const program_t *program, uint32_t function, uint32_t index)
        {
            const _function_record_t &record = _record(program, function);
            PYCO_SCRIPT_ASSERT(index < record.tables_count, "a table of the function");
            uint32_t first = _section<uint32_t>(program, _section_t::table_directory)[record.tables_first + index];
            const uint32_t *words = _section<uint32_t>(program, _section_t::tables) + first;
            return {
                .low = static_cast<uint64_t>(words[0]) | static_cast<uint64_t>(words[1]) << 32,
                .count = words[2],
                .default_offset = static_cast<int32_t>(words[3]),
                .offsets = reinterpret_cast<const int32_t *>(words + 4),
            };
        }

        uint32_t callable_count(const program_t *program)
        {
            return _elements<uint32_t>(program, _section_t::name_index) / _CALLABLE_WORDS;
        }

        callable_t callable(const program_t *program, uint32_t index)
        {
            PYCO_SCRIPT_ASSERT(index < callable_count(program), "a function a host can call");
            const uint32_t *entry = _section<uint32_t>(program, _section_t::name_index) + _CALLABLE_WORDS * index;
            const _function_record_t &record = _section<_function_record_t>(program, _section_t::functions)[entry[0]];
            // A form for each parameter and declared result: its results' slots are among its parameters.
            return {.function = entry[0], .forms = _words_from(program, _section_t::entry_forms, entry[1], record.parameter_count + record.result_count - record.write_back_count)};
        }

        bool find_callable(const program_t *program, core::string_view_t name, uint32_t *index)
        {
            const uint32_t *by_name = _section<uint32_t>(program, _section_t::name_index);
            uint32_t count = callable_count(program);
            uint32_t low = 0;
            uint32_t high = count;
            // The first name not below `name`, among the callable functions, whose names are unique.
            while (low < high)
            {
                uint32_t middle = low + (high - low) / 2;
                if (_compare_names(function(program, by_name[_CALLABLE_WORDS * middle]).name, name) < 0)
                {
                    low = middle + 1;
                }
                else
                {
                    high = middle;
                }
            }
            if (low == count || _compare_names(function(program, by_name[_CALLABLE_WORDS * low]).name, name) != 0)
            {
                return false;
            }
            *index = low;
            return true;
        }

        bool find(const program_t *program, core::string_view_t name, uint32_t *index)
        {
            uint32_t at = 0;
            bool found = find_callable(program, name, &at);
            *index = found ? callable(program, at).function : *index;
            return found;
        }

        core::string_view_t root_path(const program_t *program)
        {
            return {.data = _section<char>(program, _section_t::root_path), .length = _elements<char>(program, _section_t::root_path)};
        }

        uint32_t type_default_count(const program_t *program)
        {
            return _elements<uint32_t>(program, _section_t::type_defaults) / _TYPE_DEFAULT_WORDS;
        }

        type_default_t type_default(const program_t *program, uint32_t index)
        {
            PYCO_SCRIPT_ASSERT(index < type_default_count(program), "a field's default of the program");
            const uint32_t *row = _section<uint32_t>(program, _section_t::type_defaults) + _TYPE_DEFAULT_WORDS * index;
            return {.form = row[0], .field = row[1] & ~_DEFAULT_PAST, .value = uint64_t{row[3]} << 32 | row[2], .past = (row[1] & _DEFAULT_PAST) != 0};
        }

        uint32_t first_type_default(const program_t *program, uint32_t form)
        {
            const uint32_t *rows = _section<uint32_t>(program, _section_t::type_defaults);
            uint32_t low = 0;
            uint32_t high = type_default_count(program);
            while (low < high)
            {
                uint32_t middle = low + (high - low) / 2;
                bool before = rows[_TYPE_DEFAULT_WORDS * middle] < form;
                low = before ? middle + 1 : low;
                high = before ? high : middle;
            }
            return low;
        }

        bool has_debug(const program_t *program)
        {
            return (_header(program)->flags & _HAS_DEBUG) != 0;
        }

        // The debug entry of the instruction at `offset`, by a binary search of its function's entries by offset; null
        // without debug info or an entry there.
        static const debug_entry_t *_entry_at(const program_t *program, uint32_t function_index, uint32_t offset)
        {
            if (!has_debug(program))
            {
                return nullptr;
            }
            core::view_t<const debug_entry_t> entries = function(program, function_index).entries;
            uint32_t low = 0;
            uint32_t high = entries.count;
            while (low < high)
            {
                uint32_t middle = low + (high - low) / 2;
                if (entries.data[middle].offset < offset)
                {
                    low = middle + 1;
                }
                else
                {
                    high = middle;
                }
            }
            return low < entries.count && entries.data[low].offset == offset ? &entries.data[low] : nullptr;
        }

        bool debug_range(const program_t *program, uint32_t function_index, uint32_t offset, source::range_t *range)
        {
            const debug_entry_t *entry = _entry_at(program, function_index, offset);
            if (entry)
            {
                *range = entry->range;
            }
            return entry != nullptr;
        }

        bool debug_position(const program_t *program, uint32_t function_index, uint32_t offset, debug_position_t *position)
        {
            const debug_entry_t *entry = _entry_at(program, function_index, offset);
            if (entry)
            {
                *position = entry->position;
            }
            return entry != nullptr;
        }

        uint32_t debug_path_count(const program_t *program)
        {
            return _header(program)->sections[static_cast<uint32_t>(_section_t::paths)].size == 0 ? 0 : _section<uint32_t>(program, _section_t::paths)[0];
        }

        core::string_view_t debug_path(const program_t *program, uint32_t file)
        {
            PYCO_SCRIPT_ASSERT(file < debug_path_count(program), "a file of the debug info's");
            const uint32_t *words = _section<uint32_t>(program, _section_t::paths);
            const _path_t *paths = reinterpret_cast<const _path_t *>(words + 1);
            const char *bytes = reinterpret_cast<const char *>(paths + words[0]);
            return {.data = bytes + paths[file].first, .length = paths[file].length};
        }

        void destroy(program_t *program)
        {
            if (program->block)
            {
                core::free(program->allocator, program->block, program->size, PLACE_ALIGNMENT);
            }
            *program = {.allocator = program->allocator, .block = nullptr, .size = 0};
        }

        // ---- building -----------------------------------------------------------------------------------------------

        // A range's position in the builder's sources (R15), which a program with debug info keeps for it; zero
        // without.
        debug_position_t position_of(const builder_t *builder, source::range_t range)
        {
            if (!builder->debug || range.start._value == 0)
            {
                return {};
            }
            source::position_t start = source::position(builder->registry, range.start);
            source::position_t end = source::position(builder->registry, range.end);
            return {.file = start.file, .line = start.line, .column = start.column, .end_line = end.line, .end_column = end.column};
        }

        static _function_record_t *_open(builder_t *builder)
        {
            PYCO_SCRIPT_ASSERT(builder->_open && builder->functions.count > 0, "a function begun and not ended");
            return &builder->functions.data[builder->functions.count - 1];
        }

        built_t begin_function(builder_t *builder, core::string_view_t name, source::range_t name_range, core::view_t<const type_t> parameters, core::view_t<const parameter_mode_t> modes, core::view_t<const type_t> results,
                               uint32_t write_back_count)
        {
            PYCO_SCRIPT_ASSERT(builder->_made, "a builder make_builder made, every container on its allocator (005/05 AQ134)");
            PYCO_SCRIPT_ASSERT(!builder->_open, "a function ended before the next begins");
            PYCO_SCRIPT_ASSERT(!builder->debug || builder->registry != nullptr, "the sources a program's debug info is of (09 R15)");
            PYCO_SCRIPT_ASSERT(write_back_count <= results.count && write_back_count <= parameters.count, "the write-backs are results, each a `&mutable` parameter's");
            PYCO_SCRIPT_ASSERT(modes.count == 0 || modes.count == parameters.count, "a mode for each parameter, or none for every parameter by value");
            // A struct's `&mutable` is its slot's address, written in place, with no write-back (plans/005-data 01 R5).
            uint32_t mutable_count = 0;
            for (uint32_t index = 0; index < modes.count; index++)
            {
                mutable_count += modes.data[index] == parameter_mode_t::mutable_reference && parameters.data[index] != type_t::address ? 1 : 0;
            }
            PYCO_SCRIPT_ASSERT(mutable_count == write_back_count, "a write-back for each scalar `&mutable` parameter (09 R14)");
            if (parameters.count > PARAMETERS_MAXIMUM || results.count > RESULTS_MAXIMUM)
            {
                return built_t::limited;
            }
            _function_record_t record = {
                .name_first = builder->names.count,
                .name_length = name.length,
                .types_first = builder->types.count,
                .parameter_count = parameters.count,
                .result_count = results.count,
                .write_back_count = write_back_count,
                .modes_first = builder->modes.count,
                .frame_size = 0,
                .code_first = builder->code.count,
                .code_count = 0,
                .constants_first = builder->constants.count,
                .constants_count = 0,
                .tables_first = builder->table_directory.count,
                .tables_count = 0,
                .debug_first = builder->entries.count / 8,
                .debug_count = 0,
                .name_start = builder->debug ? name_range.start._value : 0,
                .name_end = builder->debug ? name_range.end._value : 0,
                .name_position = position_of(builder, name_range),
                .slots_first = builder->slots.count,
                .slots_count = 0,
                .memory_size = 0,
                .counted_first = 0,
                .counted_count = 0,
                .flags = 0,
                .inlined_first = builder->inlined.count,
                .inlined_count = 0,
                .runs_first = builder->inlined_runs.count,
                .runs_count = 0,
            };
            set_inlined(builder, 0, false);
            bool kept = true;
            for (uint32_t index = 0; index < name.length && kept; index++)
            {
                kept = core::push(&builder->names, name.data[index]);
            }
            for (uint32_t index = 0; index < parameters.count && kept; index++)
            {
                kept = core::push(&builder->types, static_cast<uint8_t>(parameters.data[index]));
            }
            for (uint32_t index = 0; index < results.count && kept; index++)
            {
                kept = core::push(&builder->types, static_cast<uint8_t>(results.data[index]));
            }
            for (uint32_t index = 0; index < parameters.count && kept; index++)
            {
                kept = core::push(&builder->modes, static_cast<uint8_t>(modes.count > 0 ? modes.data[index] : parameter_mode_t::value));
            }
            uint32_t index = builder->functions.count;
            if (!kept || !core::push(&builder->functions, record))
            {
                // What was pushed for it is left past the record's counts, which no other record covers.
                builder->names.count = record.name_first;
                builder->types.count = record.types_first;
                builder->modes.count = record.modes_first;
                builder->functions.count = index;
                return built_t::refused;
            }
            core::clear(&builder->_pool);
            builder->_open = true;
            return built_t::kept;
        }

        uint32_t here(const builder_t *builder)
        {
            PYCO_SCRIPT_ASSERT(builder->_open, "a function begun and not ended");
            return builder->code.count - builder->functions.data[builder->functions.count - 1].code_first;
        }

        void mark_no_source(builder_t *builder)
        {
            _function_record_t *record = _open(builder);
            PYCO_SCRIPT_ASSERT(record->code_count == 0, "a function marked before its first instruction");
            record->flags |= FUNCTION_NO_SOURCE;
            record->name_start = 0;
            record->name_end = 0;
            record->name_position = {};
        }

        bool may_end(const builder_t *builder, opcode_t opcode)
        {
            return opcode_info(opcode).traps != 0 || (builder->work_rows && ends_by_work(opcode));
        }

        built_t emit(builder_t *builder, const instruction_t &instruction, source::range_t range)
        {
            _function_record_t *record = _open(builder);
            uint32_t words[2] = {};
            uint32_t count = encode(instruction, words);
            if (!function_fits(static_cast<uint64_t>(record->code_count) + count) || record->code_count + count > function_words_maximum(builder))
            {
                return built_t::limited;
            }
            const opcode_info_t &info = opcode_info(instruction.opcode);
            // An entry for each instruction that can trap (R7): `step` and `call` among them, by budget and depth; for
            // a program with work budgets each that one can end a run at (007/06); and in the compile-time program
            // every instruction (006/04 R30).
            const bool ends = builder->every_row || may_end(builder, instruction.opcode);
            const bool noted = builder->debug && ends;
            const bool no_source = builder->inlined_call != 0 ? builder->inlined_no_source : (record->flags & FUNCTION_NO_SOURCE) != 0;
            uint32_t code = builder->code.count;
            uint32_t entries = builder->entries.count;
            // A run begins at a row that a run can end at, the one place that asks whose it is.
            const uint32_t runs = builder->inlined_runs.count;
            const bool begins = ends && builder->inlined_call != (record->runs_count == 0 ? 0 : builder->inlined_runs.data[runs - 1].call);
            bool kept = !begins || core::push(&builder->inlined_runs, inlined_run_t{.offset = record->code_count, .call = builder->inlined_call});
            kept = kept && core::push(&builder->code, words[0]) && (count == 1 || core::push(&builder->code, words[1]));
            if (noted)
            {
                // A function with no source gives each entry the no-place form (006/01 R24). A row that has no trap of
                // its own and that the IR gives no range stands at its function's name, so every entry is placed
                // (006/04 R30); one that can trap keeps its own range, and with none is refused, so a trap's place
                // (E1802) is never the name's.
                bool unplaced = range.start._value == 0 && range.end._value == 0;
                range = unplaced && info.traps == 0 ? source::range_t{.start = {record->name_start}, .end = {record->name_end}} : range;
                range = no_source ? source::range_t{} : range;
                debug_position_t position = no_source ? debug_position_t{} : position_of(builder, range);
                const uint32_t entry[8] = {record->code_count, range.start._value, range.end._value, position.file, position.line, position.column, position.end_line, position.end_column};
                for (uint32_t word = 0; word < 8 && kept; word++)
                {
                    kept = core::push(&builder->entries, entry[word]);
                }
            }
            if (!kept)
            {
                builder->code.count = code;
                builder->entries.count = entries;
                builder->inlined_runs.count = runs;
                return built_t::refused;
            }
            record->code_count += count;
            record->debug_count += noted ? 1 : 0;
            record->runs_count += begins ? 1 : 0;
            return built_t::kept;
        }

        // The word at `at` of the open function's code.
        static uint32_t *_word_at(const builder_t *builder, uint32_t at)
        {
            return &builder->code.data[builder->code.count - builder->functions.data[builder->functions.count - 1].code_count + at];
        }

        built_t add_inlined(builder_t *builder, uint32_t callee, uint32_t around, source::range_t range, uint32_t at)
        {
            _function_record_t *record = _open(builder);
            PYCO_SCRIPT_ASSERT(around <= record->inlined_count && at <= record->code_count, "an inlined call in an earlier one, counted by a row that stands or by the next");
            const inlined_call_t *calls = builder->inlined.data + record->inlined_first;
            const uint32_t level = around == 0 ? 1 : calls[around - 1].level + 1;
            const bool placed = builder->debug && (range.start._value != 0 || range.end._value != 0); // none where the function around it has no source
            const inlined_call_t call = {.callee = callee, .level = level, .around = around, .offset = at, .range = placed ? range : source::range_t{}, .position = placed ? position_of(builder, range) : debug_position_t{}};
            if (!core::push(&builder->inlined, call))
            {
                return built_t::refused;
            }
            record->inlined_count++;
            if (at < record->code_count)
            {
                uint32_t *word = _word_at(builder, at);
                const uint32_t count = (*word >> 8 & 0xFF) + 1;
                const uint32_t deepest = *word >> 16 & 0xFF;
                PYCO_SCRIPT_ASSERT((*word & 0xFF) == CODE<opcode_t::call_inlined> && count <= UINT8_MAX, "a row that counts inlined calls");
                *word = CODE<opcode_t::call_inlined> | count << 8 | (level > deepest ? level : deepest) << 16;
            }
            return built_t::kept;
        }

        uint32_t inlined_count(const builder_t *builder)
        {
            return builder->functions.data[builder->functions.count - 1].inlined_count;
        }

        uint32_t inlined_level(const builder_t *builder, uint32_t index)
        {
            return builder->inlined.data[builder->functions.data[builder->functions.count - 1].inlined_first + index].level;
        }

        uint32_t counted_inlined(const builder_t *builder, uint32_t at)
        {
            return *_word_at(builder, at) >> 8 & 0xFF;
        }

        bool counts_after_step(const builder_t *builder, uint32_t at)
        {
            return at + 1 < here(builder) && (*_word_at(builder, at) & 0xFF) == CODE<opcode_t::step> && (*_word_at(builder, at + 1) & 0xFF) == CODE<opcode_t::call_inlined>;
        }

        opcode_t round_after_step(const builder_t *builder, uint32_t at, uint8_t index, uint8_t array)
        {
            for (opcode_t round : ROUNDS_OVER_AN_ARRAY)
            {
                if (at + 2 < here(builder) && (*_word_at(builder, at) & 0xFF) == CODE<opcode_t::step> && takes_element(round, *_word_at(builder, at + 1), *_word_at(builder, at + 2), index, array))
                {
                    return round;
                }
            }
            return opcode_t::round_less_int32;
        }

        void set_inlined(builder_t *builder, uint32_t call, bool no_source)
        {
            builder->inlined_call = call;
            builder->inlined_no_source = no_source;
        }

        void patch(builder_t *builder, uint32_t at, uint32_t word)
        {
            _function_record_t *record = _open(builder);
            PYCO_SCRIPT_ASSERT(at + 1 < record->code_count, "an instruction with a second word");
            builder->code.data[record->code_first + at + 1] = word;
        }

        bool add_constant(builder_t *builder, uint64_t bits, uint32_t *index)
        {
            _function_record_t *record = _open(builder);
            if (const uint32_t *found = core::find(&builder->_pool, bits))
            {
                *index = *found;
                return true;
            }
            if (!core::push(&builder->constants, bits))
            {
                return false;
            }
            if (!core::insert(&builder->_pool, bits, record->constants_count))
            {
                builder->constants.count--;
                return false;
            }
            *index = record->constants_count++;
            return true;
        }

        bool add_table(builder_t *builder, uint64_t low, core::view_t<const int32_t> offsets, int32_t default_offset, uint32_t *index)
        {
            _function_record_t *record = _open(builder);
            uint32_t directory = builder->table_directory.count;
            uint32_t first = builder->tables.count;
            bool kept = core::push(&builder->table_directory, first) && core::push(&builder->tables, static_cast<uint32_t>(low)) && core::push(&builder->tables, static_cast<uint32_t>(low >> 32)) &&
                        core::push(&builder->tables, offsets.count) && core::push(&builder->tables, static_cast<uint32_t>(default_offset));
            for (uint32_t entry = 0; entry < offsets.count && kept; entry++)
            {
                kept = core::push(&builder->tables, static_cast<uint32_t>(offsets.data[entry]));
            }
            if (!kept)
            {
                builder->table_directory.count = directory;
                builder->tables.count = first;
                return false;
            }
            *index = record->tables_count++;
            return true;
        }

        static built_t _add_record(builder_t *builder, record_kind_t kind, core::view_t<const uint32_t> fields, uint32_t length, uint32_t *index)
        {
            uint32_t count = builder->records.count / _RECORD_WORDS;
            for (uint32_t field = 0; field < fields.count; field++)
            {
                PYCO_SCRIPT_ASSERT(kind == record_kind_t::interface || (fields.data[field] < TYPE_COUNT && (kind == record_kind_t::structure || kind == record_kind_t::array || kind == record_kind_t::fixed || kind == record_kind_t::map ||
                                                                       kind == record_kind_t::span || kind == record_kind_t::vector || kind == record_kind_t::quaternion)) ||
                                       (fields.data[field] >= RECORD_BASE && fields.data[field] - RECORD_BASE < count),
                                   "a field's type a scalar, a struct's, an array's element or a map's key or value, or an earlier record's; an interface's a member word");
            }
            if (count >= RECORDS_MAXIMUM)
            {
                return built_t::limited;
            }
            // Its alignment, as lay_out_records finds it: its fields' largest where it holds them in place, or what its
            // host declares.
            uint32_t alignment = 8;
            for (uint32_t field = 0; field < fields.count && record_holds_fields(record_shape(kind)); field++)
            {
                uint32_t own = fields.data[field] >= RECORD_BASE ? builder->record_alignments.data[fields.data[field] - RECORD_BASE] : 8;
                alignment = own > alignment ? own : alignment;
            }
            if (kind == record_kind_t::structure && length != 0 && builder->record_layouts.data[length] > alignment)
            {
                alignment = builder->record_layouts.data[length];
            }
            uint32_t first = builder->record_fields.count;
            bool kept = core::push(&builder->records, first) && core::push(&builder->records, fields.count) && core::push(&builder->records, static_cast<uint32_t>(kind)) && core::push(&builder->records, length) &&
                        core::push(&builder->record_alignments, alignment);
            for (uint32_t field = 0; field < fields.count && kept; field++)
            {
                kept = core::push(&builder->record_fields, fields.data[field]);
            }
            if (!kept)
            {
                builder->records.count = _RECORD_WORDS * count;
                builder->record_fields.count = first;
                builder->record_alignments.count = count;
                return built_t::refused;
            }
            *index = count;
            return built_t::kept;
        }

        built_t add_record(builder_t *builder, record_kind_t kind, core::view_t<const uint32_t> fields, uint32_t *index)
        {
            PYCO_SCRIPT_ASSERT(kind != record_kind_t::fixed, "a fixed array's record by add_fixed_record");
            return _add_record(builder, kind, fields, 0, index);
        }

        built_t add_declared_record(builder_t *builder, core::view_t<const uint32_t> fields, core::view_t<const uint32_t> layout, uint32_t *index)
        {
            PYCO_SCRIPT_ASSERT(layout.count == DECLARED_LAYOUT_WORDS + fields.count, "a size, an alignment and an offset for each field");
            uint32_t first = builder->record_layouts.count;
            bool kept = true;
            for (uint32_t word = 0; word < layout.count && kept; word++)
            {
                kept = core::push(&builder->record_layouts, layout.data[word]);
            }
            built_t built = kept ? _add_record(builder, record_kind_t::structure, fields, first + 1, index) : built_t::refused;
            if (built != built_t::kept)
            {
                builder->record_layouts.count = first;
            }
            return built;
        }

        built_t add_fixed_record(builder_t *builder, uint32_t element, uint32_t length, uint32_t *index)
        {
            return _add_record(builder, record_kind_t::fixed, {.data = &element, .count = 1}, length, index);
        }

        void set_array_element(builder_t *builder, uint32_t record, uint32_t element)
        {
            uint32_t count = builder->records.count / _RECORD_WORDS;
            PYCO_SCRIPT_ASSERT(record < count && static_cast<record_kind_t>(builder->records.data[_RECORD_WORDS * record + 2]) == record_kind_t::array, "an array record of the program");
            PYCO_SCRIPT_ASSERT(element < TYPE_COUNT || (element >= RECORD_BASE && element - RECORD_BASE < count), "an array's element a scalar type or a record of the program");
            builder->record_fields.data[builder->records.data[_RECORD_WORDS * record]] = element;
        }

        void set_map_value(builder_t *builder, uint32_t record, uint32_t value)
        {
            uint32_t count = builder->records.count / _RECORD_WORDS;
            PYCO_SCRIPT_ASSERT(record < count && static_cast<record_kind_t>(builder->records.data[_RECORD_WORDS * record + 2]) == record_kind_t::map, "a map record of the program");
            PYCO_SCRIPT_ASSERT(value < TYPE_COUNT || (value >= RECORD_BASE && value - RECORD_BASE < count), "a map's value a scalar type or a record of the program");
            builder->record_fields.data[builder->records.data[_RECORD_WORDS * record] + 1] = value;
        }

        void set_interface_member(builder_t *builder, uint32_t record, uint32_t member, uint32_t word)
        {
            uint32_t count = builder->records.count / _RECORD_WORDS;
            PYCO_SCRIPT_ASSERT(record < count && static_cast<record_kind_t>(builder->records.data[_RECORD_WORDS * record + 2]) == record_kind_t::interface && member < builder->records.data[_RECORD_WORDS * record + 1],
                               "a member of an interface record of the program");
            builder->record_fields.data[builder->records.data[_RECORD_WORDS * record] + member] = word;
        }

        bool add_slot(builder_t *builder, const slot_t &slot)
        {
            _function_record_t *record = _open(builder);
            PYCO_SCRIPT_ASSERT(slot.record < builder->records.count / _RECORD_WORDS, "a slot's record is the program's");
            if (!core::push(&builder->slots, slot))
            {
                return false;
            }
            record->slots_count++;
            return true;
        }

        // ---- signatures (plans/006-abstraction 01 R3) ---------------------------------------------------------------

        // FNV-1a of a word into `hash`.
        static uint64_t _hash_word(uint64_t hash, uint32_t word)
        {
            for (uint32_t byte = 0; byte < 4; byte++)
            {
                hash = (hash ^ ((word >> (8 * byte)) & 0xFF)) * 1099511628211ull;
            }
            return hash;
        }

        // A signature's content as the builder interns it by: every type, mode and count, and every slot's three words.
        static uint64_t _signature_key(const signature_t &signature)
        {
            uint64_t hash = _hash_word(_hash_word(_hash_word(14695981039346656037ull, signature.parameters.count), signature.results.count), signature.write_back_count);
            for (uint32_t index = 0; index < signature.parameters.count; index++)
            {
                hash = _hash_word(hash, static_cast<uint32_t>(signature.parameters.data[index]) | static_cast<uint32_t>(signature.modes.data[index]) << 8);
            }
            for (uint32_t index = 0; index < signature.results.count; index++)
            {
                hash = _hash_word(hash, static_cast<uint32_t>(signature.results.data[index]));
            }
            for (uint32_t index = 0; index < signature.slots.count; index++)
            {
                hash = _hash_word(_hash_word(_hash_word(hash, static_cast<uint32_t>(signature.slots.data[index].kind)), signature.slots.data[index].record), signature.slots.data[index].place);
            }
            return hash;
        }

        // Whether the builder's signature at `index` is `signature`, word for word.
        static bool _same_signature(const builder_t *builder, uint32_t index, const signature_t &signature)
        {
            const uint32_t *entry = builder->signatures.data + _SIGNATURE_WORDS * index;
            if (entry[1] != signature.parameters.count || entry[2] != signature.results.count || entry[3] != signature.write_back_count)
            {
                return false;
            }
            for (uint32_t at = 0; at < signature.parameters.count; at++)
            {
                if (builder->signature_types.data[entry[0] + at] != static_cast<uint8_t>(signature.parameters.data[at]) || builder->signature_modes.data[entry[4] + at] != static_cast<uint8_t>(signature.modes.data[at]))
                {
                    return false;
                }
            }
            for (uint32_t at = 0; at < signature.results.count; at++)
            {
                if (builder->signature_types.data[entry[0] + signature.parameters.count + at] != static_cast<uint8_t>(signature.results.data[at]))
                {
                    return false;
                }
            }
            for (uint32_t at = 0; at < signature.slots.count; at++)
            {
                const slot_t &held = builder->signature_slots.data[entry[5] + at];
                const slot_t &given = signature.slots.data[at];
                if (held.kind != given.kind || held.record != given.record || held.place != given.place)
                {
                    return false;
                }
            }
            return true;
        }

        built_t add_signature(builder_t *builder, const signature_t &signature, uint32_t *index)
        {
            PYCO_SCRIPT_ASSERT(signature.modes.count == signature.parameters.count, "a mode for each parameter");
            PYCO_SCRIPT_ASSERT(_address_count(signature.parameters.data, signature.parameters.count) == signature.slots.count, "a slot for each address parameter");
            uint64_t key = _signature_key(signature);
            uint32_t count = builder->signatures.count / _SIGNATURE_WORDS;
            const uint32_t *first = core::find(&builder->_signature_pool, key);
            uint32_t last = UINT32_MAX;
            for (uint32_t at = first ? *first : UINT32_MAX; at != UINT32_MAX; at = builder->_signature_chain.data[at])
            {
                if (_same_signature(builder, at, signature))
                {
                    *index = at;
                    return built_t::kept;
                }
                last = at;
            }
            if (count >= RECORDS_MAXIMUM)
            {
                return built_t::limited;
            }
            uint32_t types_before = builder->signature_types.count;
            uint32_t modes_before = builder->signature_modes.count;
            uint32_t slots_before = builder->signature_slots.count;
            bool kept = core::push(&builder->signatures, types_before) && core::push(&builder->signatures, signature.parameters.count) && core::push(&builder->signatures, signature.results.count) &&
                        core::push(&builder->signatures, signature.write_back_count) && core::push(&builder->signatures, modes_before) && core::push(&builder->signatures, slots_before) &&
                        core::push(&builder->_signature_chain, UINT32_MAX);
            for (uint32_t at = 0; at < signature.parameters.count && kept; at++)
            {
                kept = core::push(&builder->signature_types, static_cast<uint8_t>(signature.parameters.data[at])) && core::push(&builder->signature_modes, static_cast<uint8_t>(signature.modes.data[at]));
            }
            for (uint32_t at = 0; at < signature.results.count && kept; at++)
            {
                kept = core::push(&builder->signature_types, static_cast<uint8_t>(signature.results.data[at]));
            }
            for (uint32_t at = 0; at < signature.slots.count && kept; at++)
            {
                kept = core::push(&builder->signature_slots, signature.slots.data[at]);
            }
            kept = kept && (first != nullptr || core::insert(&builder->_signature_pool, key, count));
            if (!kept)
            {
                builder->signatures.count = _SIGNATURE_WORDS * count;
                builder->_signature_chain.count = count;
                builder->signature_types.count = types_before;
                builder->signature_modes.count = modes_before;
                builder->signature_slots.count = slots_before;
                return built_t::refused;
            }
            if (last != UINT32_MAX)
            {
                builder->_signature_chain.data[last] = count;
            }
            *index = count;
            return built_t::kept;
        }

        built_t add_function_record(builder_t *builder, uint32_t signature, uint32_t *index)
        {
            PYCO_SCRIPT_ASSERT(signature < builder->signatures.count / _SIGNATURE_WORDS, "a signature of the program's");
            if (const uint32_t *found = core::find(&builder->_function_records, signature))
            {
                *index = *found;
                return built_t::kept;
            }
            uint32_t made = 0;
            built_t built = _add_record(builder, record_kind_t::function, {}, signature, &made);
            if (built != built_t::kept)
            {
                return built;
            }
            if (!core::insert(&builder->_function_records, signature, made))
            {
                builder->records.count = _RECORD_WORDS * made; // the record pushed last, which nothing names yet
                builder->record_alignments.count = made;
                return built_t::refused;
            }
            *index = made;
            return built_t::kept;
        }

        built_t add_interface_record(builder_t *builder, core::view_t<const uint32_t> members, uint32_t *index)
        {
            return _add_record(builder, record_kind_t::interface, members, 0, index);
        }

        built_t add_method_table(builder_t *builder, uint32_t record, uint32_t held, core::view_t<const uint32_t> functions, uint32_t *index)
        {
            PYCO_SCRIPT_ASSERT(record < builder->records.count / _RECORD_WORDS, "an interface's record of the program's");
            // No pool by the interface and the held type: two pairs of one record and one held type, two distinct
            // scalars of one base each with its own methods, are two tables (AQ442: the second took the first's). Its
            // caller adds a table once a pair.
            uint32_t count = builder->method_tables.count / _METHOD_TABLE_WORDS;
            if (count >= RECORDS_MAXIMUM)
            {
                return built_t::limited;
            }
            uint32_t first = builder->method_table_functions.count;
            bool kept = core::push(&builder->method_tables, record) && core::push(&builder->method_tables, held) && core::push(&builder->method_tables, first);
            for (uint32_t at = 0; at < functions.count && kept; at++)
            {
                kept = core::push(&builder->method_table_functions, functions.data[at]);
            }
            if (!kept)
            {
                builder->method_tables.count = _METHOD_TABLE_WORDS * count;
                builder->method_table_functions.count = first;
                return built_t::refused;
            }
            *index = count;
            return built_t::kept;
        }

        // FNV-1a of a struct constant's record, bytes and references, which the builder interns it by.
        static uint64_t _memory_key(uint32_t record, core::view_t<const uint8_t> bytes, core::view_t<const uint32_t> references)
        {
            uint64_t hash = 14695981039346656037ull;
            for (uint32_t index = 0; index < 4; index++)
            {
                hash = (hash ^ ((record >> (8 * index)) & 0xFF)) * 1099511628211ull;
            }
            for (uint32_t index = 0; index < bytes.count; index++)
            {
                hash = (hash ^ bytes.data[index]) * 1099511628211ull;
            }
            for (uint32_t index = 0; index < references.count; index++)
            {
                for (uint32_t byte = 0; byte < 4; byte++)
                {
                    hash = (hash ^ ((references.data[index] >> (8 * byte)) & 0xFF)) * 1099511628211ull;
                }
            }
            return hash;
        }

        bool add_memory_constant(builder_t *builder, uint32_t record, core::view_t<const uint8_t> bytes, core::view_t<const uint32_t> references, uint32_t *index)
        {
            PYCO_SCRIPT_ASSERT(record < builder->records.count / _RECORD_WORDS, "a constant's record is the program's");
            PYCO_SCRIPT_ASSERT(references.count % 3 == 0, "a reference is three words");
            uint64_t key = _memory_key(record, bytes, references);
            uint32_t count = builder->memory_constants.count / 5;
            if (const uint32_t *found = core::find(&builder->_memory_pool, key))
            {
                // The same hash: the same constant when its record, bytes and references are, else one of its own.
                const uint32_t *entry = builder->memory_constants.data + 5 * *found;
                bool alike = entry[0] == record && entry[2] == bytes.count && (bytes.count == 0 || memcmp(builder->memory_bytes.data + entry[1], bytes.data, bytes.count) == 0) && 3 * entry[4] == references.count;
                if (alike && references.count > 0 && memcmp(builder->constant_references.data + 3 * entry[3], references.data, sizeof(uint32_t) * references.count) != 0)
                {
                    alike = false;
                }
                if (alike)
                {
                    *index = *found;
                    return true;
                }
            }
            uint32_t bytes_before = builder->memory_bytes.count;
            uint32_t alignment = builder->record_alignments.data[record];
            uint32_t first = (bytes_before + alignment - 1) & ~(alignment - 1);
            bool kept = true;
            while (builder->memory_bytes.count < first && kept)
            {
                kept = core::push(&builder->memory_bytes, uint8_t{0});
            }
            for (uint32_t byte = 0; byte < bytes.count && kept; byte++)
            {
                kept = core::push(&builder->memory_bytes, bytes.data[byte]);
            }
            uint32_t references_before = builder->constant_references.count;
            for (uint32_t word = 0; word < references.count && kept; word++)
            {
                kept = core::push(&builder->constant_references, references.data[word]);
            }
            kept = kept && core::push(&builder->memory_constants, record) && core::push(&builder->memory_constants, first) && core::push(&builder->memory_constants, bytes.count) &&
                   core::push(&builder->memory_constants, references_before / 3) && core::push(&builder->memory_constants, references.count / 3);
            if (kept && !core::find(&builder->_memory_pool, key))
            {
                kept = core::insert(&builder->_memory_pool, key, count);
            }
            if (!kept)
            {
                builder->memory_bytes.count = bytes_before;
                builder->memory_constants.count = 5 * count;
                builder->constant_references.count = references_before;
                return false;
            }
            *index = count;
            return true;
        }

        bool constant_placed(const builder_t *builder, uint32_t index)
        {
            PYCO_SCRIPT_ASSERT(index < builder->memory_constants.count / 5, "a struct constant added");
            return builder->memory_constants.data[5 * index + 4] == 0;
        }

        builder_t make_builder(const allocator_t *allocator, bool debug, const source::registry_t *registry, uint32_t function_words_maximum, uint64_t program_bytes_maximum, uint64_t map_seed)
        {
            return {.allocator = allocator,
                    .debug = debug,
                    .every_row = false,
                    .work_rows = false,
                    .inlined_call = 0,
                    .inlined_no_source = false,
                    .registry = registry,
                    .function_words_maximum = function_words_maximum,
                    .program_bytes_maximum = program_bytes_maximum,
                    .counted_bytes = 0,
                    .functions = {.allocator = allocator},
                    .types = {.allocator = allocator},
                    .modes = {.allocator = allocator},
                    .constants = {.allocator = allocator},
                    .code = {.allocator = allocator},
                    .table_directory = {.allocator = allocator},
                    .tables = {.allocator = allocator},
                    .names = {.allocator = allocator},
                    .entries = {.allocator = allocator},
                    .callable = {.allocator = allocator},
                    .entry_forms = {.allocator = allocator},
                    .root_path = {.allocator = allocator},
                    .type_defaults = {.allocator = allocator},
                    .modules = {.allocator = allocator},
                    .declarations = {.allocator = allocator},
                    .members = {.allocator = allocator},
                    .documentation = {.allocator = allocator},
                    .annotations = {.allocator = allocator},
                    .declaration_places = {.allocator = allocator},
                    .declared_text = {.allocator = allocator},
                    .records = {.allocator = allocator},
                    .record_fields = {.allocator = allocator},
                    .record_alignments = {.allocator = allocator},
                    .record_layouts = {.allocator = allocator},
                    .slots = {.allocator = allocator},
                    .inlined = {.allocator = allocator},
                    .inlined_runs = {.allocator = allocator},
                    .memory_constants = {.allocator = allocator},
                    .constant_references = {.allocator = allocator},
                    .memory_bytes = {.allocator = allocator},
                    .string_directory = {.allocator = allocator},
                    .strings = {.allocator = allocator},
                    .array_directory = {.allocator = allocator},
                    .array_bytes = {.allocator = allocator},
                    .map_directory = {.allocator = allocator},
                    .map_bytes = {.allocator = allocator},
                    .text_forms = {.allocator = allocator},
                    .text_children = {.allocator = allocator},
                    .text_formats = {.allocator = allocator},
                    .text_names = {.allocator = allocator},
                    .host_types = {.allocator = allocator},
                    .host_constants = {.allocator = allocator},
                    .host_functions = {.allocator = allocator},
                    .host_function_forms = {.allocator = allocator},
                    .host_function_traps = {.allocator = allocator},
                    .host_traps = {.allocator = allocator},
                    .host_names = {.allocator = allocator},
                    .signatures = {.allocator = allocator},
                    .signature_types = {.allocator = allocator},
                    .signature_modes = {.allocator = allocator},
                    .signature_slots = {.allocator = allocator},
                    ._signature_chain = {.allocator = allocator},
                    ._signature_pool = {.allocator = allocator, .seed = map_seed},
                    ._function_records = {.allocator = allocator, .seed = map_seed},
                    .method_tables = {.allocator = allocator},
                    .method_table_functions = {.allocator = allocator},
                    ._pool = {.allocator = allocator, .seed = map_seed},
                    ._memory_pool = {.allocator = allocator, .seed = map_seed},
                    ._string_pool = {.allocator = allocator, .seed = map_seed},
                    ._array_pool = {.allocator = allocator, .seed = map_seed},
                    ._map_pool = {.allocator = allocator, .seed = map_seed},
                    ._format_pool = {.allocator = allocator, .seed = map_seed},
                    ._open = false,
                    ._made = true,
                    ._limited = false};
        }

        bool add_map(builder_t *builder, uint32_t record, uint32_t length, core::view_t<const uint8_t> bytes, uint32_t *index)
        {
            PYCO_SCRIPT_ASSERT(record < builder->records.count / _RECORD_WORDS && static_cast<record_kind_t>(builder->records.data[_RECORD_WORDS * record + 2]) == record_kind_t::map && length <= MAP_LENGTH_MAXIMUM &&
                                   (length == 0) == (bytes.count == 0),
                               "a map's record is a map's of the program");
            uint64_t key = _memory_key(record, bytes, {});
            uint32_t count = builder->map_directory.count / 5;
            if (const uint32_t *found = core::find(&builder->_map_pool, key))
            {
                // The same hash: the same map when its record, length and bytes are, else a map of its own.
                const uint32_t *entry = builder->map_directory.data + 5 * *found;
                if (entry[0] == record && entry[2] == length && entry[3] == bytes.count && (bytes.count == 0 || memcmp(builder->map_bytes.data + entry[1], bytes.data, bytes.count) == 0))
                {
                    *index = *found;
                    return true;
                }
            }
            uint32_t bytes_before = builder->map_bytes.count;
            uint32_t first = (bytes_before + 7) & ~7u;
            bool kept = true;
            while (builder->map_bytes.count < first && kept)
            {
                kept = core::push(&builder->map_bytes, uint8_t{0});
            }
            for (uint32_t byte = 0; byte < bytes.count && kept; byte++)
            {
                kept = core::push(&builder->map_bytes, bytes.data[byte]);
            }
            kept = kept && core::push(&builder->map_directory, record) && core::push(&builder->map_directory, first) && core::push(&builder->map_directory, length) && core::push(&builder->map_directory, bytes.count) &&
                   core::push(&builder->map_directory, builder->array_directory.count / 4);
            if (kept && !core::find(&builder->_map_pool, key))
            {
                kept = core::insert(&builder->_map_pool, key, count);
            }
            if (!kept)
            {
                builder->map_bytes.count = bytes_before;
                builder->map_directory.count = 5 * count;
                return false;
            }
            *index = count;
            return true;
        }

        bool add_array(builder_t *builder, uint32_t element, uint32_t length, core::view_t<const uint8_t> bytes, uint32_t *index)
        {
            PYCO_SCRIPT_ASSERT((element < TYPE_COUNT || element - RECORD_BASE < builder->records.count / _RECORD_WORDS) && length <= ARRAY_LENGTH_MAXIMUM && (length == 0) == (bytes.count == 0), "an array's element is a type of the program's");
            uint64_t key = _memory_key(element, bytes, {});
            uint32_t count = builder->array_directory.count / 4;
            if (const uint32_t *found = core::find(&builder->_array_pool, key))
            {
                // The same hash: the same array when its element type, length and bytes are, else an array of its own.
                const uint32_t *entry = builder->array_directory.data + 4 * *found;
                if (entry[0] == element && entry[2] == length && entry[3] == bytes.count && (bytes.count == 0 || memcmp(builder->array_bytes.data + entry[1], bytes.data, bytes.count) == 0))
                {
                    *index = *found;
                    return true;
                }
            }
            uint32_t bytes_before = builder->array_bytes.count;
            uint32_t first = (bytes_before + 7) & ~7u;
            bool kept = true;
            while (builder->array_bytes.count < first && kept)
            {
                kept = core::push(&builder->array_bytes, uint8_t{0});
            }
            for (uint32_t byte = 0; byte < bytes.count && kept; byte++)
            {
                kept = core::push(&builder->array_bytes, bytes.data[byte]);
            }
            kept = kept && core::push(&builder->array_directory, element) && core::push(&builder->array_directory, first) && core::push(&builder->array_directory, length) && core::push(&builder->array_directory, bytes.count);
            if (kept && !core::find(&builder->_array_pool, key))
            {
                kept = core::insert(&builder->_array_pool, key, count);
            }
            if (!kept)
            {
                builder->array_bytes.count = bytes_before;
                builder->array_directory.count = 4 * count;
                return false;
            }
            *index = count;
            return true;
        }

        bool add_string(builder_t *builder, core::string_view_t bytes, uint32_t *index)
        {
            PYCO_SCRIPT_ASSERT(bytes.length <= STRING_BYTES_MAXIMUM && core::valid_utf8_length(bytes.data, bytes.length) == bytes.length, "a program's string is valid UTF-8 within its bound");
            uint64_t key = _memory_key(UINT32_MAX, {.data = reinterpret_cast<const uint8_t *>(bytes.data), .count = bytes.length}, {});
            uint32_t count = builder->string_directory.count;
            if (const uint32_t *found = core::find(&builder->_string_pool, key))
            {
                // The same hash: the same string when its bytes are, else a string of its own.
                const string_header_t *held = reinterpret_cast<const string_header_t *>(builder->strings.data + builder->string_directory.data[*found]);
                if (held->length == bytes.length && (bytes.length == 0 || memcmp(held + 1, bytes.data, bytes.length) == 0))
                {
                    *index = *found;
                    return true;
                }
            }
            uint32_t before = builder->strings.count;
            uint32_t first = (before + 7) & ~7u;
            const string_header_t header = {.count = STRING_PROGRAMS, .length = bytes.length, .capacity = bytes.length};
            // Its room taken at once, half again of the pool's when that is more, so a long string costs its own bytes
            // and many short ones linear time in all (AQ664); the bytes before it, to its alignment, zero.
            uint64_t end = uint64_t{first} + sizeof(header) + bytes.length;
            bool kept = core::reserve_long(&builder->strings, end) && core::resize(&builder->strings, static_cast<uint32_t>(end));
            if (kept)
            {
                memcpy(builder->strings.data + first, &header, sizeof(header));
                if (bytes.length > 0)
                {
                    memcpy(builder->strings.data + first + sizeof(header), bytes.data, bytes.length);
                }
            }
            kept = kept && core::push(&builder->string_directory, first);
            if (kept && !core::find(&builder->_string_pool, key))
            {
                kept = core::insert(&builder->_string_pool, key, count);
            }
            if (!kept)
            {
                builder->strings.count = before;
                builder->string_directory.count = count;
                return false;
            }
            *index = count;
            return true;
        }

        static bool _push_name(builder_t *builder, core::string_view_t name, uint32_t *first)
        {
            *first = builder->text_names.count;
            bool kept = true;
            for (uint32_t at = 0; at < name.length && kept; at++)
            {
                kept = core::push(&builder->text_names, name.data[at]);
            }
            return kept;
        }

        built_t add_text_form(builder_t *builder, text_kind_t kind, core::string_view_t name, uint32_t operand, core::view_t<const text_child_input_t> children, uint32_t *index)
        {
            uint32_t count = builder->text_forms.count;
            if (count >= TEXT_FORMS_MAXIMUM)
            {
                return built_t::limited;
            }
            uint32_t names_before = builder->text_names.count;
            uint32_t children_before = builder->text_children.count;
            text_form_t form = {.kind = kind, .name_first = 0, .name_length = name.length, .operand = operand, .first_child = children_before, .child_count = children.count};
            bool kept = _push_name(builder, name, &form.name_first);
            for (uint32_t child = 0; child < children.count && kept; child++)
            {
                const text_child_input_t &given = children.data[child];
                PYCO_SCRIPT_ASSERT(kind == text_kind_t::enumeration ? given.form == 0 : given.value == 0 || kind == text_kind_t::function, "a case's value, or a child's form and how a function is passed it");
                text_child_t made = {.name_first = 0, .name_length = given.name.length, .form = given.form, .value_low = static_cast<uint32_t>(given.value), .value_high = static_cast<uint32_t>(given.value >> 32)};
                kept = _push_name(builder, given.name, &made.name_first) && core::push(&builder->text_children, made);
            }
            // A name the form has not is empty, and so is a word its kind does not use (R27).
            form.name_first = form.name_length == 0 ? 0 : form.name_first;
            form.first_child = children.count == 0 ? 0 : form.first_child;
            for (uint32_t child = children_before; child < builder->text_children.count && kept; child++)
            {
                text_child_t &made = builder->text_children.data[child];
                made.name_first = made.name_length == 0 ? 0 : made.name_first;
            }
            kept = kept && core::push(&builder->text_forms, form);
            if (!kept)
            {
                builder->text_names.count = names_before;
                builder->text_children.count = children_before;
                return built_t::refused;
            }
            *index = count;
            return built_t::kept;
        }

        void set_text_child_form(builder_t *builder, uint32_t form, uint32_t child, uint32_t child_form)
        {
            PYCO_SCRIPT_ASSERT(form < builder->text_forms.count && child < builder->text_forms.data[form].child_count && child_form < builder->text_forms.count, "a text form's child, and a form of the program");
            builder->text_children.data[builder->text_forms.data[form].first_child + child].form = child_form;
        }

        bool add_host_type(builder_t *builder, uint32_t form)
        {
            PYCO_SCRIPT_ASSERT(form < builder->text_forms.count && (builder->host_types.count == 0 || builder->host_types.data[builder->host_types.count - 1] < form), "a form of the program, after the one before it");
            return core::push(&builder->host_types, form);
        }

        bool add_host_constant(builder_t *builder, const host_constant_t &constant)
        {
            PYCO_SCRIPT_ASSERT(constant.form < builder->text_forms.count, "a constant's type a form of the program");
            uint32_t names = builder->host_names.count;
            uint32_t words = builder->host_constants.count;
            const uint32_t entry[_HOST_CONSTANT_WORDS] = {names, constant.name.length, constant.form, static_cast<uint32_t>(constant.value), static_cast<uint32_t>(constant.value >> 32)};
            bool kept = true;
            for (uint32_t at = 0; at < constant.name.length && kept; at++)
            {
                kept = core::push(&builder->host_names, constant.name.data[at]);
            }
            for (uint32_t word = 0; word < _HOST_CONSTANT_WORDS && kept; word++)
            {
                kept = core::push(&builder->host_constants, entry[word]);
            }
            if (!kept)
            {
                builder->host_names.count = names;
                builder->host_constants.count = words;
            }
            return kept;
        }

        // A host's declaration's module and own name, a dot between them, or a method's name alone, at the names' end.
        static bool _push_host_names(builder_t *builder, core::string_view_t module, core::string_view_t name)
        {
            bool kept = true;
            for (uint32_t at = 0; at < module.length && kept; at++)
            {
                kept = core::push(&builder->host_names, module.data[at]);
            }
            kept = kept && (module.length == 0 || core::push(&builder->host_names, '.'));
            for (uint32_t at = 0; at < name.length && kept; at++)
            {
                kept = core::push(&builder->host_names, name.data[at]);
            }
            return kept;
        }

        template <uint32_t count>
        static bool _push_words(core::array_t<uint32_t> *array, const uint32_t (&words)[count])
        {
            bool kept = true;
            for (uint32_t word = 0; word < count && kept; word++)
            {
                kept = core::push(array, words[word]);
            }
            return kept;
        }

        bool add_host_function(builder_t *builder, const host_function_t &function)
        {
            uint32_t names = builder->host_names.count;
            uint32_t words = builder->host_functions.count;
            uint32_t forms = builder->host_function_forms.count;
            uint32_t traps = builder->host_function_traps.count;
            const uint32_t entry[] = {names, function.module.length, function.type_form == NO_TYPE_FORM ? 0 : function.type_form + 1, function.name.length, function.signature, static_cast<uint32_t>(function.effect),
                                      forms, traps, function.traps.count};
            static_assert(PYCO_SCRIPT_COUNT_OF(entry) == _HOST_FUNCTION_WORDS, "a called function's words");
            bool kept = _push_host_names(builder, function.module, function.name) && _push_words(&builder->host_functions, entry);
            for (uint32_t at = 0; at < function.forms.count && kept; at++)
            {
                kept = core::push(&builder->host_function_forms, function.forms.data[at]);
            }
            for (uint32_t at = 0; at < function.traps.count && kept; at++)
            {
                kept = core::push(&builder->host_function_traps, function.traps.data[at]);
            }
            if (!kept)
            {
                builder->host_names.count = names;
                builder->host_functions.count = words;
                builder->host_function_forms.count = forms;
                builder->host_function_traps.count = traps;
            }
            return kept;
        }

        // The builder's words for a function a host can call: its index, its first form and their count.
        constexpr uint32_t _LISTED_WORDS = 3;

        bool add_callable(builder_t *builder, uint32_t function, core::view_t<const uint32_t> forms)
        {
            PYCO_SCRIPT_ASSERT(!builder->_open && function < builder->functions.count, "a function ended already");
            uint32_t listed = builder->callable.count;
            uint32_t first = builder->entry_forms.count;
            const uint32_t entry[] = {function, first, forms.count};
            static_assert(PYCO_SCRIPT_COUNT_OF(entry) == _LISTED_WORDS, "a callable function's words");
            bool kept = _push_words(&builder->callable, entry);
            for (uint32_t index = 0; index < forms.count && kept; index++)
            {
                kept = core::push(&builder->entry_forms, forms.data[index]);
            }
            if (!kept)
            {
                builder->callable.count = listed;
                builder->entry_forms.count = first;
            }
            return kept;
        }

        bool set_root_path(builder_t *builder, core::string_view_t path)
        {
            PYCO_SCRIPT_ASSERT(builder->root_path.count == 0, "the root module's path given once");
            bool kept = true;
            for (uint32_t at = 0; at < path.length && kept; at++)
            {
                kept = core::push(&builder->root_path, path.data[at]);
            }
            return kept;
        }

        bool add_type_default(builder_t *builder, const type_default_t &row)
        {
            uint32_t words = builder->type_defaults.count;
            const uint32_t *last = words == 0 ? nullptr : &builder->type_defaults.data[words - _TYPE_DEFAULT_WORDS];
            PYCO_SCRIPT_ASSERT(row.form < builder->text_forms.count && (last == nullptr || last[0] < row.form || (last[0] == row.form && (last[1] & ~_DEFAULT_PAST) < row.field)), "a form of the program and its field, after the one before");
            const uint32_t entry[_TYPE_DEFAULT_WORDS] = {row.form, row.field | (row.past ? _DEFAULT_PAST : 0u), static_cast<uint32_t>(row.value), static_cast<uint32_t>(row.value >> 32)};
            bool kept = true;
            for (uint32_t word = 0; word < _TYPE_DEFAULT_WORDS && kept; word++)
            {
                kept = core::push(&builder->type_defaults, entry[word]);
            }
            builder->type_defaults.count = kept ? builder->type_defaults.count : words;
            return kept;
        }

        bool add_host_trap(builder_t *builder, const host_trap_t &trap)
        {
            uint32_t names = builder->host_names.count;
            uint32_t words = builder->host_traps.count;
            const uint32_t entry[] = {names, trap.module.length, trap.name.length};
            static_assert(PYCO_SCRIPT_COUNT_OF(entry) == _HOST_TRAP_WORDS, "a trap's words");
            bool kept = _push_host_names(builder, trap.module, trap.name) && _push_words(&builder->host_traps, entry);
            if (!kept)
            {
                builder->host_names.count = names;
                builder->host_traps.count = words;
            }
            return kept;
        }

        built_t add_text_format(builder_t *builder, uint32_t form, const core::format_specifier_t &specifier, uint32_t *index)
        {
            text_format_t format = text_format(form, specifier);
            uint64_t key = core::mix64((uint64_t{format.form} << 32 | format.flags) ^ core::mix64(format.fields));
            uint32_t count = builder->text_formats.count;
            if (const uint32_t *found = core::find(&builder->_format_pool, key))
            {
                const text_format_t &held = builder->text_formats.data[*found];
                if (held.form == format.form && held.fields == format.fields && held.flags == format.flags)
                {
                    *index = *found;
                    return built_t::kept;
                }
            }
            if (count >= TEXT_FORMS_MAXIMUM)
            {
                return built_t::limited;
            }
            bool kept = core::push(&builder->text_formats, format);
            if (kept && !core::find(&builder->_format_pool, key))
            {
                kept = core::insert(&builder->_format_pool, key, count);
            }
            if (!kept)
            {
                builder->text_formats.count = count;
                return built_t::refused;
            }
            *index = count;
            return built_t::kept;
        }

        built_t end_function(builder_t *builder, uint32_t frame_size, uint32_t memory_size, uint32_t counted_first, uint32_t counted_count)
        {
            _function_record_t *record = _open(builder);
            if (frame_size > FRAME_REGISTERS_MAXIMUM || memory_size > MEMORY_BYTES_MAXIMUM)
            {
                return built_t::limited;
            }
            record->frame_size = frame_size;
            record->memory_size = memory_size;
            record->counted_first = counted_first;
            record->counted_count = counted_count;
            builder->_open = false;
            return built_t::kept;
        }

        void abandon_function(builder_t *builder)
        {
            PYCO_SCRIPT_ASSERT(builder->functions.count > 0, "a function to abandon");
            uint32_t index = builder->functions.count - 1;
            const _function_record_t record = builder->functions.data[index];
            builder->names.count = record.name_first;
            builder->types.count = record.types_first;
            builder->modes.count = record.modes_first;
            builder->code.count = record.code_first;
            builder->constants.count = record.constants_first;
            builder->tables.count = record.tables_first < builder->table_directory.count ? builder->table_directory.data[record.tables_first] : builder->tables.count;
            builder->table_directory.count = record.tables_first;
            builder->entries.count = record.debug_first * 8;
            builder->slots.count = record.slots_first;
            builder->inlined.count = record.inlined_first;
            builder->inlined_runs.count = record.runs_first;
            builder->functions.count = index;
            core::clear(&builder->_pool);
            builder->_open = false;
        }

        // ---- laying out ---------------------------------------------------------------------------------------------

        struct _sorting_t
        {
            const builder_t *builder;
        };

        static core::string_view_t _name_of(const builder_t *builder, uint32_t function)
        {
            const _function_record_t &record = builder->functions.data[function];
            return {.data = builder->names.data + record.name_first, .length = record.name_length};
        }

        // A function a host can call, as the builder's words have it.
        struct _listed_t
        {
            uint32_t function;
            uint32_t first_form;
            uint32_t form_count;
        };

        static bool _name_less(const _listed_t &first, const _listed_t &second, void *user_data)
        {
            const builder_t *builder = static_cast<const _sorting_t *>(user_data)->builder;
            return _compare_names(_name_of(builder, first.function), _name_of(builder, second.function)) < 0;
        }

        bool lay_out_block(const uint64_t (&sizes)[SECTION_COUNT], block_layout_t *layout)
        {
            uint64_t offset = place_aligned(sizeof(_header_t));
            for (uint32_t section = 0; section < SECTION_COUNT; section++)
            {
                if (sizes[section] > PROGRAM_BYTES_MAXIMUM || offset + sizes[section] > PROGRAM_BYTES_MAXIMUM)
                {
                    return false;
                }
                layout->offsets[section] = static_cast<uint32_t>(offset);
                layout->sizes[section] = static_cast<uint32_t>(sizes[section]);
                offset = place_aligned(offset + sizes[section]);
            }
            if (offset > PROGRAM_BYTES_MAXIMUM)
            {
                return false;
            }
            layout->size = static_cast<uint32_t>(offset);
            return true;
        }

        static void _copy(uint8_t *block, const _extent_t &extent, const void *data)
        {
            if (extent.size > 0)
            {
                memcpy(block + extent.offset, data, extent.size);
            }
        }

        uint32_t function_words_maximum(const builder_t *builder)
        {
            uint32_t maximum = builder->function_words_maximum;
            return maximum == 0 || maximum > FUNCTION_WORDS_MAXIMUM ? FUNCTION_WORDS_MAXIMUM : maximum;
        }

        uint64_t program_bytes_maximum(const builder_t *builder)
        {
            uint64_t maximum = builder->program_bytes_maximum;
            return maximum == 0 || maximum > PROGRAM_BYTES_MAXIMUM ? PROGRAM_BYTES_MAXIMUM : maximum;
        }

        static bool _push_word(core::array_t<uint8_t> *bytes, uint32_t word)
        {
            uint8_t written[sizeof(word)];
            memcpy(written, &word, sizeof(word));
            bool kept = true;
            for (uint32_t index = 0; index < sizeof(word) && kept; index++)
            {
                kept = core::push(bytes, written[index]);
            }
            return kept;
        }

        // The debug info's paths (R15): every file of the builder's sources, in the order positions name them, as
        // block.h lays them out. False when the allocator refused.
        static bool _write_paths(const builder_t *builder, core::array_t<uint8_t> *paths)
        {
            uint32_t count = source::file_count(builder->registry);
            uint32_t first = 0;
            bool kept = _push_word(paths, count);
            for (uint32_t file = 0; file < count && kept; file++)
            {
                uint32_t length = source::file(builder->registry, file).path.length;
                kept = _push_word(paths, first) && _push_word(paths, length);
                first += length;
            }
            for (uint32_t file = 0; file < count && kept; file++)
            {
                core::string_view_t path = source::file(builder->registry, file).path;
                for (uint32_t index = 0; index < path.length && kept; index++)
                {
                    kept = core::push(paths, static_cast<uint8_t>(path.data[index]));
                }
            }
            return kept;
        }

        void limit_program(builder_t *builder)
        {
            builder->_limited = true;
        }

        built_t finish(const builder_t *builder, program_t *program)
        {
            PYCO_SCRIPT_ASSERT(!builder->_open, "every function ended");
            *program = {.allocator = builder->allocator, .block = nullptr, .size = 0};
            if (builder->_limited)
            {
                return built_t::limited;
            }
            uint32_t count = builder->functions.count;
            core::array_t<uint8_t> paths = {.allocator = builder->allocator};
            if (builder->debug && !_write_paths(builder, &paths))
            {
                core::destroy(&paths);
                return built_t::refused;
            }
            // Unsized, so a section's size left out fails the build at `lay_out_block`, whose array is SECTION_COUNT's
            // (AQ249), not zero.
            const uint64_t sizes[] = {
                static_cast<uint64_t>(count) * sizeof(_function_record_t),
                // The functions' types, then the signatures' (R3).
                static_cast<uint64_t>(builder->types.count) + builder->signature_types.count,
                static_cast<uint64_t>(builder->constants.count) * sizeof(uint64_t),
                static_cast<uint64_t>(builder->code.count) * sizeof(uint32_t),
                static_cast<uint64_t>(builder->table_directory.count) * sizeof(uint32_t),
                static_cast<uint64_t>(builder->tables.count) * sizeof(uint32_t),
                builder->names.count,
                static_cast<uint64_t>(builder->callable.count / _LISTED_WORDS) * _CALLABLE_WORDS * sizeof(uint32_t),
                static_cast<uint64_t>(builder->entries.count) * sizeof(uint32_t),
                static_cast<uint64_t>(builder->modes.count) + builder->signature_modes.count,
                paths.count,
                static_cast<uint64_t>(builder->records.count) * sizeof(uint32_t),
                static_cast<uint64_t>(builder->record_fields.count) * sizeof(uint32_t),
                static_cast<uint64_t>(builder->slots.count) * sizeof(slot_t),
                static_cast<uint64_t>(builder->inlined.count) * sizeof(inlined_call_t),
                static_cast<uint64_t>(builder->inlined_runs.count) * sizeof(inlined_run_t),
                static_cast<uint64_t>(builder->memory_constants.count) * sizeof(uint32_t),
                builder->memory_bytes.count,
                static_cast<uint64_t>(builder->string_directory.count) * sizeof(uint32_t),
                builder->strings.count,
                static_cast<uint64_t>(builder->text_forms.count) * sizeof(text_form_t),
                static_cast<uint64_t>(builder->text_children.count) * sizeof(text_child_t),
                static_cast<uint64_t>(builder->text_formats.count) * sizeof(text_format_t),
                builder->text_names.count,
                static_cast<uint64_t>(builder->array_directory.count) * sizeof(uint32_t),
                // The arrays' bytes to the multiple of 8 past the last one's, so each array's range ends where the
                // next one's begins or at the section's end, and the verifier holds the ranges to that (canonical).
                (static_cast<uint64_t>(builder->array_bytes.count) + 7) & ~uint64_t{7},
                static_cast<uint64_t>(builder->constant_references.count) * sizeof(uint32_t),
                static_cast<uint64_t>(builder->map_directory.count) * sizeof(uint32_t),
                // The maps' bytes to the multiple of 8 past the last one's, as the arrays' are.
                (static_cast<uint64_t>(builder->map_bytes.count) + 7) & ~uint64_t{7},
                static_cast<uint64_t>(builder->signatures.count) * sizeof(uint32_t),
                static_cast<uint64_t>(builder->signature_slots.count) * sizeof(slot_t),
                static_cast<uint64_t>(builder->method_tables.count) * sizeof(uint32_t),
                static_cast<uint64_t>(builder->method_table_functions.count) * sizeof(uint32_t),
                static_cast<uint64_t>(builder->record_layouts.count) * sizeof(uint32_t),
                static_cast<uint64_t>(builder->host_types.count) * sizeof(uint32_t),
                static_cast<uint64_t>(builder->host_constants.count) * sizeof(uint32_t),
                static_cast<uint64_t>(builder->host_functions.count) * sizeof(uint32_t),
                static_cast<uint64_t>(builder->host_function_forms.count) * sizeof(uint32_t),
                static_cast<uint64_t>(builder->host_function_traps.count) * sizeof(uint32_t),
                static_cast<uint64_t>(builder->host_traps.count) * sizeof(uint32_t),
                builder->host_names.count,
                static_cast<uint64_t>(builder->entry_forms.count) * sizeof(uint32_t),
                builder->root_path.count,
                static_cast<uint64_t>(builder->type_defaults.count) * sizeof(uint32_t),
                static_cast<uint64_t>(builder->modules.count) * sizeof(uint32_t),
                static_cast<uint64_t>(builder->declarations.count) * sizeof(uint32_t),
                static_cast<uint64_t>(builder->members.count) * sizeof(uint32_t),
                static_cast<uint64_t>(builder->documentation.count) * sizeof(uint32_t),
                static_cast<uint64_t>(builder->annotations.count) * sizeof(uint32_t),
                static_cast<uint64_t>(builder->declaration_places.count) * sizeof(uint32_t),
                builder->declared_text.count,
            };
            block_layout_t layout = {};
            if (!lay_out_block(sizes, &layout) || layout.size + builder->counted_bytes > program_bytes_maximum(builder))
            {
                core::destroy(&paths);
                return built_t::limited;
            }
            _header_t header = {.magic = _MAGIC, .version = _VERSION, .flags = builder->debug ? _HAS_DEBUG : 0, .function_count = count, .sections = {}};
            for (uint32_t section = 0; section < SECTION_COUNT; section++)
            {
                header.sections[section] = {.offset = layout.offsets[section], .size = layout.sizes[section]};
            }
            // The callable functions by name, which a host finds them by: a root module's names are unique (E0201).
            // Each one's forms follow in that order.
            uint32_t callable = builder->callable.count / _LISTED_WORDS;
            core::array_t<_listed_t> listed = {.allocator = builder->allocator};
            core::array_t<uint32_t> by_name = {.allocator = builder->allocator};
            core::array_t<uint32_t> entry_forms = {.allocator = builder->allocator};
            bool kept = core::resize(&listed, callable) && core::resize(&by_name, _CALLABLE_WORDS * callable) && core::resize(&entry_forms, builder->entry_forms.count);
            for (uint32_t index = 0; index < callable && kept; index++)
            {
                const uint32_t *words = builder->callable.data + _LISTED_WORDS * index;
                listed.data[index] = {.function = words[0], .first_form = words[1], .form_count = words[2]};
            }
            _sorting_t sorting = {.builder = builder};
            kept = kept && core::stable_sort<_listed_t>({.data = listed.data, .count = callable}, _name_less, &sorting, builder->allocator);
            for (uint32_t index = 0, forms = 0; index < callable && kept; index++)
            {
                const _listed_t &row = listed.data[index];
                PYCO_SCRIPT_ASSERT(index == 0 || _name_less(listed.data[index - 1], row, &sorting), "a callable function's name is unique");
                by_name.data[_CALLABLE_WORDS * index] = row.function;
                by_name.data[_CALLABLE_WORDS * index + 1] = forms;
                for (uint32_t form = 0; form < row.form_count; form++)
                {
                    entry_forms.data[forms++] = builder->entry_forms.data[row.first_form + form];
                }
            }
            uint8_t *block = kept ? static_cast<uint8_t *>(core::allocate(builder->allocator, layout.size, PLACE_ALIGNMENT)) : nullptr;
            if (block)
            {
                // Zeros between the sections, so the same program is the same bytes.
                memset(block, 0, layout.size);
                memcpy(block, &header, sizeof(header));
                _copy(block, header.sections[static_cast<uint32_t>(_section_t::functions)], builder->functions.data);
                _copy(block, {.offset = header.sections[static_cast<uint32_t>(_section_t::types)].offset, .size = builder->types.count}, builder->types.data);
                _copy(block, {.offset = header.sections[static_cast<uint32_t>(_section_t::types)].offset + builder->types.count, .size = builder->signature_types.count}, builder->signature_types.data);
                _copy(block, header.sections[static_cast<uint32_t>(_section_t::constants)], builder->constants.data);
                _copy(block, header.sections[static_cast<uint32_t>(_section_t::code)], builder->code.data);
                _copy(block, header.sections[static_cast<uint32_t>(_section_t::table_directory)], builder->table_directory.data);
                _copy(block, header.sections[static_cast<uint32_t>(_section_t::tables)], builder->tables.data);
                _copy(block, header.sections[static_cast<uint32_t>(_section_t::names)], builder->names.data);
                _copy(block, header.sections[static_cast<uint32_t>(_section_t::name_index)], by_name.data);
                _copy(block, header.sections[static_cast<uint32_t>(_section_t::debug)], builder->entries.data);
                _copy(block, {.offset = header.sections[static_cast<uint32_t>(_section_t::modes)].offset, .size = builder->modes.count}, builder->modes.data);
                _copy(block, {.offset = header.sections[static_cast<uint32_t>(_section_t::modes)].offset + builder->modes.count, .size = builder->signature_modes.count}, builder->signature_modes.data);
                _copy(block, header.sections[static_cast<uint32_t>(_section_t::paths)], paths.data);
                _copy(block, header.sections[static_cast<uint32_t>(_section_t::records)], builder->records.data);
                _copy(block, header.sections[static_cast<uint32_t>(_section_t::record_fields)], builder->record_fields.data);
                _copy(block, header.sections[static_cast<uint32_t>(_section_t::slots)], builder->slots.data);
                _copy(block, header.sections[static_cast<uint32_t>(_section_t::inlined_calls)], builder->inlined.data);
                _copy(block, header.sections[static_cast<uint32_t>(_section_t::inlined_runs)], builder->inlined_runs.data);
                _copy(block, header.sections[static_cast<uint32_t>(_section_t::memory_constants)], builder->memory_constants.data);
                _copy(block, header.sections[static_cast<uint32_t>(_section_t::memory_bytes)], builder->memory_bytes.data);
                _copy(block, header.sections[static_cast<uint32_t>(_section_t::string_directory)], builder->string_directory.data);
                _copy(block, header.sections[static_cast<uint32_t>(_section_t::strings)], builder->strings.data);
                _copy(block, header.sections[static_cast<uint32_t>(_section_t::text_forms)], builder->text_forms.data);
                _copy(block, header.sections[static_cast<uint32_t>(_section_t::text_children)], builder->text_children.data);
                _copy(block, header.sections[static_cast<uint32_t>(_section_t::text_formats)], builder->text_formats.data);
                _copy(block, header.sections[static_cast<uint32_t>(_section_t::text_names)], builder->text_names.data);
                _copy(block, header.sections[static_cast<uint32_t>(_section_t::array_directory)], builder->array_directory.data);
                _copy(block, {.offset = header.sections[static_cast<uint32_t>(_section_t::array_bytes)].offset, .size = builder->array_bytes.count}, builder->array_bytes.data);
                _copy(block, header.sections[static_cast<uint32_t>(_section_t::constant_references)], builder->constant_references.data);
                _copy(block, header.sections[static_cast<uint32_t>(_section_t::map_directory)], builder->map_directory.data);
                _copy(block, {.offset = header.sections[static_cast<uint32_t>(_section_t::map_bytes)].offset, .size = builder->map_bytes.count}, builder->map_bytes.data);
                // Each signature's first type and first mode counted from the sections' starts, past every function's.
                uint32_t *signatures = reinterpret_cast<uint32_t *>(block + header.sections[static_cast<uint32_t>(_section_t::signatures)].offset);
                _copy(block, header.sections[static_cast<uint32_t>(_section_t::signatures)], builder->signatures.data);
                for (uint32_t entry = 0; entry < builder->signatures.count / _SIGNATURE_WORDS; entry++)
                {
                    signatures[_SIGNATURE_WORDS * entry] += builder->types.count;
                    signatures[_SIGNATURE_WORDS * entry + 4] += builder->modes.count;
                }
                _copy(block, header.sections[static_cast<uint32_t>(_section_t::signature_slots)], builder->signature_slots.data);
                _copy(block, header.sections[static_cast<uint32_t>(_section_t::method_tables)], builder->method_tables.data);
                _copy(block, header.sections[static_cast<uint32_t>(_section_t::method_table_functions)], builder->method_table_functions.data);
                _copy(block, header.sections[static_cast<uint32_t>(_section_t::record_layouts)], builder->record_layouts.data);
                _copy(block, header.sections[static_cast<uint32_t>(_section_t::host_types)], builder->host_types.data);
                _copy(block, header.sections[static_cast<uint32_t>(_section_t::host_constants)], builder->host_constants.data);
                _copy(block, header.sections[static_cast<uint32_t>(_section_t::host_functions)], builder->host_functions.data);
                _copy(block, header.sections[static_cast<uint32_t>(_section_t::host_function_forms)], builder->host_function_forms.data);
                _copy(block, header.sections[static_cast<uint32_t>(_section_t::host_function_traps)], builder->host_function_traps.data);
                _copy(block, header.sections[static_cast<uint32_t>(_section_t::host_traps)], builder->host_traps.data);
                _copy(block, header.sections[static_cast<uint32_t>(_section_t::host_names)], builder->host_names.data);
                _copy(block, header.sections[static_cast<uint32_t>(_section_t::entry_forms)], entry_forms.data);
                _copy(block, header.sections[static_cast<uint32_t>(_section_t::root_path)], builder->root_path.data);
                _copy(block, header.sections[static_cast<uint32_t>(_section_t::type_defaults)], builder->type_defaults.data);
                _copy(block, header.sections[static_cast<uint32_t>(_section_t::modules)], builder->modules.data);
                _copy(block, header.sections[static_cast<uint32_t>(_section_t::declarations)], builder->declarations.data);
                _copy(block, header.sections[static_cast<uint32_t>(_section_t::members)], builder->members.data);
                _copy(block, header.sections[static_cast<uint32_t>(_section_t::documentation)], builder->documentation.data);
                _copy(block, header.sections[static_cast<uint32_t>(_section_t::annotations)], builder->annotations.data);
                _copy(block, header.sections[static_cast<uint32_t>(_section_t::declaration_places)], builder->declaration_places.data);
                _copy(block, header.sections[static_cast<uint32_t>(_section_t::declared_text)], builder->declared_text.data);
                *program = {.allocator = builder->allocator, .block = block, .size = layout.size};
            }
            core::destroy(&by_name);
            core::destroy(&listed);
            core::destroy(&entry_forms);
            core::destroy(&paths);
            return block ? built_t::kept : built_t::refused;
        }

        template <typename T>
        static core::view_t<const uint8_t> _bytes_of(const core::array_t<T> &array)
        {
            return {.data = reinterpret_cast<const uint8_t *>(array.data), .count = static_cast<uint32_t>(sizeof(T) * array.count)};
        }

        // A section's entries in the builder, as `finish` copies them, for each section but those `finish_room` and
        // `extend` write by rules of their own: the types and the modes (two parts each), the name index (empty), the
        // paths (written once) and the signatures (their first type and mode counted from their parts).
        static core::view_t<const uint8_t> _section_entries(const builder_t *builder, _section_t section)
        {
            switch (section)
            {
            case _section_t::functions:
                return _bytes_of(builder->functions);
            case _section_t::constants:
                return _bytes_of(builder->constants);
            case _section_t::code:
                return _bytes_of(builder->code);
            case _section_t::table_directory:
                return _bytes_of(builder->table_directory);
            case _section_t::tables:
                return _bytes_of(builder->tables);
            case _section_t::names:
                return _bytes_of(builder->names);
            case _section_t::debug:
                return _bytes_of(builder->entries);
            case _section_t::records:
                return _bytes_of(builder->records);
            case _section_t::record_fields:
                return _bytes_of(builder->record_fields);
            case _section_t::slots:
                return _bytes_of(builder->slots);
            case _section_t::inlined_calls:
                return _bytes_of(builder->inlined);
            case _section_t::inlined_runs:
                return _bytes_of(builder->inlined_runs);
            case _section_t::memory_constants:
                return _bytes_of(builder->memory_constants);
            case _section_t::memory_bytes:
                return _bytes_of(builder->memory_bytes);
            case _section_t::string_directory:
                return _bytes_of(builder->string_directory);
            case _section_t::strings:
                return _bytes_of(builder->strings);
            case _section_t::text_forms:
                return _bytes_of(builder->text_forms);
            case _section_t::text_children:
                return _bytes_of(builder->text_children);
            case _section_t::text_formats:
                return _bytes_of(builder->text_formats);
            case _section_t::text_names:
                return _bytes_of(builder->text_names);
            case _section_t::array_directory:
                return _bytes_of(builder->array_directory);
            case _section_t::array_bytes:
                return _bytes_of(builder->array_bytes);
            case _section_t::constant_references:
                return _bytes_of(builder->constant_references);
            case _section_t::map_directory:
                return _bytes_of(builder->map_directory);
            case _section_t::map_bytes:
                return _bytes_of(builder->map_bytes);
            case _section_t::signature_slots:
                return _bytes_of(builder->signature_slots);
            case _section_t::method_tables:
                return _bytes_of(builder->method_tables);
            case _section_t::method_table_functions:
                return _bytes_of(builder->method_table_functions);
            case _section_t::record_layouts:
                return _bytes_of(builder->record_layouts);
            case _section_t::host_types:
                return _bytes_of(builder->host_types);
            case _section_t::host_constants:
                return _bytes_of(builder->host_constants);
            case _section_t::host_functions:
                return _bytes_of(builder->host_functions);
            case _section_t::host_function_forms:
                return _bytes_of(builder->host_function_forms);
            case _section_t::host_function_traps:
                return _bytes_of(builder->host_function_traps);
            case _section_t::host_traps:
                return _bytes_of(builder->host_traps);
            case _section_t::host_names:
                return _bytes_of(builder->host_names);
            case _section_t::entry_forms:
                return _bytes_of(builder->entry_forms);
            case _section_t::root_path:
                return _bytes_of(builder->root_path);
            case _section_t::type_defaults:
                return _bytes_of(builder->type_defaults);
            case _section_t::modules:
                return _bytes_of(builder->modules);
            case _section_t::declarations:
                return _bytes_of(builder->declarations);
            case _section_t::members:
                return _bytes_of(builder->members);
            case _section_t::documentation:
                return _bytes_of(builder->documentation);
            case _section_t::annotations:
                return _bytes_of(builder->annotations);
            case _section_t::declaration_places:
                return _bytes_of(builder->declaration_places);
            case _section_t::declared_text:
                return _bytes_of(builder->declared_text);
            case _section_t::types:
            case _section_t::modes:
            case _section_t::name_index:
            case _section_t::paths:
            case _section_t::signatures:
            case _section_t::count:
                break;
            }
            return {};
        }

        // A section's size in the header: its entries' bytes, the arrays' and the maps' to the multiple of 8 past the
        // last one's, as `finish` lays them out.
        static uint64_t _entries_size(_section_t section, uint64_t bytes)
        {
            return section == _section_t::array_bytes || section == _section_t::map_bytes ? (bytes + 7) & ~uint64_t{7} : bytes;
        }

        // A part's room: as many bytes again as it holds, at least 64, a multiple of 8.
        static uint64_t _room_for(uint64_t bytes)
        {
            uint64_t room = 2 * bytes < 64 ? 64 : 2 * bytes;
            return (room + 7) & ~uint64_t{7};
        }

        // The signatures' entries from `first` on written at `at`, each one's first type and first mode counted from
        // its part's start.
        static void _write_signatures(const builder_t *builder, uint32_t *at, uint32_t first, uint32_t types_split, uint32_t modes_split)
        {
            for (uint32_t word = first * _SIGNATURE_WORDS; word < builder->signatures.count; word++)
            {
                uint32_t place = word % _SIGNATURE_WORDS;
                at[word] = builder->signatures.data[word] + (place == 0 ? types_split : place == 4 ? modes_split : 0);
            }
        }

        built_t finish_room(const builder_t *builder, program_t *program, block_room_t *room)
        {
            PYCO_SCRIPT_ASSERT(!builder->_open, "every function ended");
            PYCO_SCRIPT_ASSERT(builder->callable.count == 0, "no function of the compile-time program is a host's to call");
            *program = {.allocator = builder->allocator, .block = nullptr, .size = 0};
            *room = {};
            if (builder->_limited)
            {
                return built_t::limited;
            }
            core::array_t<uint8_t> paths = {.allocator = builder->allocator};
            if (builder->debug && !_write_paths(builder, &paths))
            {
                core::destroy(&paths);
                return built_t::refused;
            }
            room->types_split = static_cast<uint32_t>(_room_for(builder->types.count));
            room->modes_split = static_cast<uint32_t>(_room_for(builder->modes.count));
            uint64_t sizes[SECTION_COUNT] = {};
            uint64_t capacities[SECTION_COUNT] = {};
            for (uint32_t section = 0; section < SECTION_COUNT; section++)
            {
                _section_t named = static_cast<_section_t>(section);
                uint64_t bytes = _section_entries(builder, named).count;
                switch (named)
                {
                case _section_t::types:
                    bytes = builder->signatures.count > 0 ? uint64_t{room->types_split} + builder->signature_types.count : builder->types.count;
                    capacities[section] = room->types_split + _room_for(builder->signature_types.count);
                    break;
                case _section_t::modes:
                    bytes = builder->signatures.count > 0 ? uint64_t{room->modes_split} + builder->signature_modes.count : builder->modes.count;
                    capacities[section] = room->modes_split + _room_for(builder->signature_modes.count);
                    break;
                case _section_t::signatures:
                    bytes = uint64_t{builder->signatures.count} * sizeof(uint32_t);
                    capacities[section] = _room_for(bytes);
                    break;
                case _section_t::paths:
                    bytes = paths.count;
                    capacities[section] = bytes; // written once, the registry's files
                    break;
                case _section_t::name_index:
                    capacities[section] = 0;
                    break;
                default:
                    bytes = _entries_size(named, bytes);
                    capacities[section] = _room_for(bytes);
                    break;
                }
                sizes[section] = bytes;
            }
            block_layout_t layout = {};
            if (!lay_out_block(capacities, &layout) || layout.size > program_bytes_maximum(builder))
            {
                core::destroy(&paths);
                return built_t::limited;
            }
            uint8_t *block = static_cast<uint8_t *>(core::allocate(builder->allocator, layout.size, PLACE_ALIGNMENT));
            if (block == nullptr)
            {
                core::destroy(&paths);
                return built_t::refused;
            }
            memset(block, 0, layout.size);
            _header_t header = {.magic = _MAGIC, .version = _VERSION, .flags = builder->debug ? _HAS_DEBUG : 0, .function_count = builder->functions.count, .sections = {}};
            for (uint32_t section = 0; section < SECTION_COUNT; section++)
            {
                header.sections[section] = {.offset = layout.offsets[section], .size = static_cast<uint32_t>(sizes[section])};
                room->capacities[section] = capacities[section];
                core::view_t<const uint8_t> entries = _section_entries(builder, static_cast<_section_t>(section));
                _copy(block, {.offset = layout.offsets[section], .size = entries.count}, entries.data);
            }
            memcpy(block, &header, sizeof(header));
            uint32_t types = header.sections[static_cast<uint32_t>(_section_t::types)].offset;
            uint32_t modes = header.sections[static_cast<uint32_t>(_section_t::modes)].offset;
            _copy(block, {.offset = types, .size = builder->types.count}, builder->types.data);
            _copy(block, {.offset = types + room->types_split, .size = builder->signature_types.count}, builder->signature_types.data);
            _copy(block, {.offset = modes, .size = builder->modes.count}, builder->modes.data);
            _copy(block, {.offset = modes + room->modes_split, .size = builder->signature_modes.count}, builder->signature_modes.data);
            _copy(block, header.sections[static_cast<uint32_t>(_section_t::paths)], paths.data);
            _write_signatures(builder, reinterpret_cast<uint32_t *>(block + header.sections[static_cast<uint32_t>(_section_t::signatures)].offset), 0, room->types_split, room->modes_split);
            room->function_types = builder->types.count;
            room->function_modes = builder->modes.count;
            room->array_bytes = builder->array_bytes.count;
            room->map_bytes = builder->map_bytes.count;
            core::destroy(&paths);
            *program = {.allocator = builder->allocator, .block = block, .size = layout.size};
            return built_t::kept;
        }

        extended_t extend(const builder_t *builder, uint8_t *block, block_room_t *room)
        {
            PYCO_SCRIPT_ASSERT(!builder->_open, "every function ended");
            PYCO_SCRIPT_ASSERT(builder->callable.count == 0, "no function of the compile-time program is a host's to call");
            if (builder->_limited)
            {
                return extended_t::limited;
            }
            _header_t *header = reinterpret_cast<_header_t *>(block);
            uint64_t sizes[SECTION_COUNT] = {};
            bool fits = builder->types.count <= room->types_split && builder->modes.count <= room->modes_split;
            for (uint32_t section = 0; section < SECTION_COUNT && fits; section++)
            {
                _section_t named = static_cast<_section_t>(section);
                uint64_t bytes = _entries_size(named, _section_entries(builder, named).count);
                switch (named)
                {
                case _section_t::types:
                    bytes = builder->signatures.count > 0 ? uint64_t{room->types_split} + builder->signature_types.count : builder->types.count;
                    break;
                case _section_t::modes:
                    bytes = builder->signatures.count > 0 ? uint64_t{room->modes_split} + builder->signature_modes.count : builder->modes.count;
                    break;
                case _section_t::signatures:
                    bytes = uint64_t{builder->signatures.count} * sizeof(uint32_t);
                    break;
                case _section_t::paths:
                case _section_t::name_index:
                    bytes = header->sections[section].size;
                    break;
                default:
                    break;
                }
                fits = bytes <= room->capacities[section];
                sizes[section] = bytes;
            }
            if (!fits)
            {
                return extended_t::no_room;
            }
            // Each section's new entries after its standing ones, which stay as they are.
            for (uint32_t section = 0; section < SECTION_COUNT; section++)
            {
                _section_t named = static_cast<_section_t>(section);
                core::view_t<const uint8_t> entries = _section_entries(builder, named);
                uint32_t written = named == _section_t::array_bytes ? room->array_bytes : named == _section_t::map_bytes ? room->map_bytes : header->sections[section].size;
                if (entries.count > written)
                {
                    memcpy(block + header->sections[section].offset + written, entries.data + written, entries.count - written);
                }
            }
            uint32_t types = header->sections[static_cast<uint32_t>(_section_t::types)].offset;
            uint32_t modes = header->sections[static_cast<uint32_t>(_section_t::modes)].offset;
            uint32_t signature_types = header->sections[static_cast<uint32_t>(_section_t::types)].size > room->types_split ? header->sections[static_cast<uint32_t>(_section_t::types)].size - room->types_split : 0;
            uint32_t signature_modes = header->sections[static_cast<uint32_t>(_section_t::modes)].size > room->modes_split ? header->sections[static_cast<uint32_t>(_section_t::modes)].size - room->modes_split : 0;
            _copy(block, {.offset = types + room->function_types, .size = builder->types.count - room->function_types}, builder->types.data + room->function_types);
            _copy(block, {.offset = types + room->types_split + signature_types, .size = builder->signature_types.count - signature_types}, builder->signature_types.data + signature_types);
            _copy(block, {.offset = modes + room->function_modes, .size = builder->modes.count - room->function_modes}, builder->modes.data + room->function_modes);
            _copy(block, {.offset = modes + room->modes_split + signature_modes, .size = builder->signature_modes.count - signature_modes}, builder->signature_modes.data + signature_modes);
            uint32_t signatures = header->sections[static_cast<uint32_t>(_section_t::signatures)].size / (_SIGNATURE_WORDS * sizeof(uint32_t));
            _write_signatures(builder, reinterpret_cast<uint32_t *>(block + header->sections[static_cast<uint32_t>(_section_t::signatures)].offset), signatures, room->types_split, room->modes_split);
            for (uint32_t section = 0; section < SECTION_COUNT; section++)
            {
                header->sections[section].size = static_cast<uint32_t>(sizes[section]);
            }
            header->function_count = builder->functions.count;
            room->function_types = builder->types.count;
            room->function_modes = builder->modes.count;
            room->array_bytes = builder->array_bytes.count;
            room->map_bytes = builder->map_bytes.count;
            return extended_t::kept;
        }

        void destroy(builder_t *builder)
        {
            core::destroy(&builder->functions);
            core::destroy(&builder->types);
            core::destroy(&builder->modes);
            core::destroy(&builder->constants);
            core::destroy(&builder->code);
            core::destroy(&builder->table_directory);
            core::destroy(&builder->tables);
            core::destroy(&builder->names);
            core::destroy(&builder->entries);
            core::destroy(&builder->inlined);
            core::destroy(&builder->inlined_runs);
            core::destroy(&builder->callable);
            core::destroy(&builder->entry_forms);
            core::destroy(&builder->root_path);
            core::destroy(&builder->type_defaults);
            core::destroy(&builder->modules);
            core::destroy(&builder->declarations);
            core::destroy(&builder->members);
            core::destroy(&builder->documentation);
            core::destroy(&builder->annotations);
            core::destroy(&builder->declaration_places);
            core::destroy(&builder->declared_text);
            core::destroy(&builder->records);
            core::destroy(&builder->record_fields);
            core::destroy(&builder->record_alignments);
            core::destroy(&builder->record_layouts);
            core::destroy(&builder->slots);
            core::destroy(&builder->memory_constants);
            core::destroy(&builder->constant_references);
            core::destroy(&builder->memory_bytes);
            core::destroy(&builder->string_directory);
            core::destroy(&builder->strings);
            core::destroy(&builder->_pool);
            core::destroy(&builder->_memory_pool);
            core::destroy(&builder->text_forms);
            core::destroy(&builder->text_children);
            core::destroy(&builder->text_formats);
            core::destroy(&builder->text_names);
            core::destroy(&builder->host_types);
            core::destroy(&builder->host_constants);
            core::destroy(&builder->host_functions);
            core::destroy(&builder->host_function_forms);
            core::destroy(&builder->host_function_traps);
            core::destroy(&builder->host_traps);
            core::destroy(&builder->host_names);
            core::destroy(&builder->signatures);
            core::destroy(&builder->signature_types);
            core::destroy(&builder->signature_modes);
            core::destroy(&builder->signature_slots);
            core::destroy(&builder->_signature_chain);
            core::destroy(&builder->_signature_pool);
            core::destroy(&builder->_function_records);
            core::destroy(&builder->method_tables);
            core::destroy(&builder->method_table_functions);
            core::destroy(&builder->_string_pool);
            core::destroy(&builder->array_directory);
            core::destroy(&builder->array_bytes);
            core::destroy(&builder->_array_pool);
            core::destroy(&builder->map_directory);
            core::destroy(&builder->map_bytes);
            core::destroy(&builder->_map_pool);
            core::destroy(&builder->_format_pool);
            builder->_open = false;
        }
    } // namespace bytecode
} // namespace pyco_script
