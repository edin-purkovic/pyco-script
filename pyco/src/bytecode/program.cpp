// bytecode/program.cpp - a program's block and its builder (bytecode.h). The block is a header and its sections, each
// at an offset a multiple of 8 from the block's start, which the allocator aligns to 8, so every section's elements are
// read in place. Its integers are the host's own byte order, little-endian on every target M3 builds; the M8 file
// format writes the sections as they are (D18).
//
// The sections, in this order: the functions' records; the signatures' types, a byte each; the constant pools, 64-bit
// slots; the code, 32-bit words; the jump tables' directory and the tables; the names' bytes; the callable functions
// by name, for `find`; and the debug entries, empty without debug info.

#include "bytecode.h"

namespace pyco
{
    namespace bytecode
    {
        constexpr uint32_t _MAGIC = 0x42435950; // "PYCB"
        constexpr uint32_t _VERSION = 1;
        constexpr uint32_t _HAS_DEBUG = 1u << 0;

        enum class _section_t : uint32_t
        {
            functions = 0,
            types,
            constants,
            code,
            table_directory,
            tables,
            names,
            name_index,
            debug,
        };

        static_assert(SECTION_COUNT == static_cast<uint32_t>(_section_t::debug) + 1, "a section for each of the block's parts");

        struct _extent_t
        {
            uint32_t offset; // bytes from the block's start
            uint32_t size;   // bytes
        };

        struct _header_t
        {
            uint32_t magic;
            uint32_t version;
            uint32_t flags;
            uint32_t function_count;
            _extent_t sections[SECTION_COUNT];
        };

        // What is read in place, as the builder writes it: a record and a debug entry as 32-bit words with no padding,
        // a type a byte, so a change to one of them, or to source::range_t, fails the build, not a loaded file.
        static_assert(sizeof(_function_record_t) == 17 * sizeof(uint32_t) && alignof(_function_record_t) == alignof(uint32_t), "a function's record is 17 words, read in place");
        static_assert(sizeof(debug_entry_t) == 12 && alignof(debug_entry_t) <= 8 && offsetof(debug_entry_t, offset) == 0 && offsetof(debug_entry_t, range) == 4, "a debug entry is its offset and range, three words");
        static_assert(sizeof(source::range_t) == 8 && offsetof(source::range_t, start) == 0 && offsetof(source::range_t, end) == 4, "a range is its start and end, two words");
        static_assert(sizeof(type_t) == 1, "a type is a byte");
        static_assert(sizeof(_extent_t) == 8 && alignof(_header_t) <= 8, "the header is words, read in place at the block's start, which is aligned to 8");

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
            PYCO_ASSERT(index < _header(program)->function_count, "a function of the program");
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
                .results = {.data = types + record.parameter_count, .count = record.result_count},
                .write_back_count = record.write_back_count,
                .frame_size = record.frame_size,
                .code = {.data = _section<uint32_t>(program, _section_t::code) + record.code_first, .count = record.code_count},
                .constants = {.data = _section<uint64_t>(program, _section_t::constants) + record.constants_first, .count = record.constants_count},
                .table_count = record.tables_count,
                .name_range = {.start = {record.name_start}, .end = {record.name_end}},
                .entries = {.data = _section<debug_entry_t>(program, _section_t::debug) + record.debug_first, .count = record.debug_count},
            };
        }

        table_t table(const program_t *program, uint32_t function, uint32_t index)
        {
            const _function_record_t &record = _record(program, function);
            PYCO_ASSERT(index < record.tables_count, "a table of the function");
            uint32_t first = _section<uint32_t>(program, _section_t::table_directory)[record.tables_first + index];
            const uint32_t *words = _section<uint32_t>(program, _section_t::tables) + first;
            return {
                .low = static_cast<uint64_t>(words[0]) | static_cast<uint64_t>(words[1]) << 32,
                .count = words[2],
                .default_offset = static_cast<int32_t>(words[3]),
                .offsets = reinterpret_cast<const int32_t *>(words + 4),
            };
        }

        static int32_t _compare_names(core::string_view_t first, core::string_view_t second)
        {
            uint32_t length = first.length < second.length ? first.length : second.length;
            for (uint32_t index = 0; index < length; index++)
            {
                uint8_t left = static_cast<uint8_t>(first.data[index]);
                uint8_t right = static_cast<uint8_t>(second.data[index]);
                if (left != right)
                {
                    return left < right ? -1 : 1;
                }
            }
            return first.length == second.length ? 0 : (first.length < second.length ? -1 : 1);
        }

        bool find(const program_t *program, core::string_view_t name, uint32_t *index)
        {
            const uint32_t *by_name = _section<uint32_t>(program, _section_t::name_index);
            uint32_t count = _header(program)->sections[static_cast<uint32_t>(_section_t::name_index)].size / sizeof(uint32_t);
            uint32_t low = 0;
            uint32_t high = count;
            // The first name not below `name`, among the callable functions, whose names are unique.
            while (low < high)
            {
                uint32_t middle = low + (high - low) / 2;
                if (_compare_names(function(program, by_name[middle]).name, name) < 0)
                {
                    low = middle + 1;
                }
                else
                {
                    high = middle;
                }
            }
            if (low == count || _compare_names(function(program, by_name[low]).name, name) != 0)
            {
                return false;
            }
            *index = by_name[low];
            return true;
        }

        bool has_debug(const program_t *program)
        {
            return (_header(program)->flags & _HAS_DEBUG) != 0;
        }

        bool debug_range(const program_t *program, uint32_t function_index, uint32_t offset, source::range_t *range)
        {
            if (!has_debug(program))
            {
                return false;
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
            if (low == entries.count || entries.data[low].offset != offset)
            {
                return false;
            }
            *range = entries.data[low].range;
            return true;
        }

        void destroy(program_t *program)
        {
            if (program->block)
            {
                core::free(program->allocator, program->block, program->size, 8);
            }
            *program = {.allocator = program->allocator, .block = nullptr, .size = 0};
        }

        // ---- building -----------------------------------------------------------------------------------------------

        static _function_record_t *_open(builder_t *builder)
        {
            PYCO_ASSERT(builder->_open && builder->functions.count > 0, "a function begun and not ended");
            return &builder->functions.data[builder->functions.count - 1];
        }

        built_t begin_function(builder_t *builder, core::string_view_t name, source::range_t name_range, core::view_t<const type_t> parameters, core::view_t<const type_t> results, uint32_t write_back_count, bool callable)
        {
            PYCO_ASSERT(!builder->_open, "a function ended before the next begins");
            PYCO_ASSERT(write_back_count <= results.count, "the write-backs are results");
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
                .frame_size = 0,
                .code_first = builder->code.count,
                .code_count = 0,
                .constants_first = builder->constants.count,
                .constants_count = 0,
                .tables_first = builder->table_directory.count,
                .tables_count = 0,
                .debug_first = builder->entries.count / 3,
                .debug_count = 0,
                .name_start = builder->debug ? name_range.start._value : 0,
                .name_end = builder->debug ? name_range.end._value : 0,
            };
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
            uint32_t index = builder->functions.count;
            if (!kept || !core::push(&builder->functions, record) || (callable && !core::push(&builder->callable, index)))
            {
                // What was pushed for it is left past the record's counts, which no other record covers.
                builder->names.count = record.name_first;
                builder->types.count = record.types_first;
                builder->functions.count = index;
                return built_t::refused;
            }
            core::clear(&builder->_pool);
            builder->_open = true;
            return built_t::kept;
        }

        uint32_t here(const builder_t *builder)
        {
            PYCO_ASSERT(builder->_open, "a function begun and not ended");
            return builder->code.count - builder->functions.data[builder->functions.count - 1].code_first;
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
            // An entry for each instruction that can trap (R7): `step` and `call` among them, by their budget and depth.
            bool noted = builder->debug && info.traps != 0;
            uint32_t code = builder->code.count;
            uint32_t entries = builder->entries.count;
            bool kept = core::push(&builder->code, words[0]) && (count == 1 || core::push(&builder->code, words[1]));
            kept = kept && (!noted || (core::push(&builder->entries, record->code_count) && core::push(&builder->entries, range.start._value) && core::push(&builder->entries, range.end._value)));
            if (!kept)
            {
                builder->code.count = code;
                builder->entries.count = entries;
                return built_t::refused;
            }
            record->code_count += count;
            record->debug_count += noted ? 1 : 0;
            return built_t::kept;
        }

        void patch(builder_t *builder, uint32_t at, uint32_t word)
        {
            _function_record_t *record = _open(builder);
            PYCO_ASSERT(at + 1 < record->code_count, "an instruction with a second word");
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

        built_t end_function(builder_t *builder, uint32_t frame_size)
        {
            _function_record_t *record = _open(builder);
            if (frame_size > FRAME_REGISTERS_MAXIMUM)
            {
                return built_t::limited;
            }
            record->frame_size = frame_size;
            builder->_open = false;
            return built_t::kept;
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

        static bool _name_less(const uint32_t &first, const uint32_t &second, void *user_data)
        {
            const builder_t *builder = static_cast<const _sorting_t *>(user_data)->builder;
            return _compare_names(_name_of(builder, first), _name_of(builder, second)) < 0;
        }

        static uint64_t _aligned(uint64_t offset)
        {
            return (offset + 7) & ~7ull;
        }

        bool lay_out_block(const uint64_t (&sizes)[SECTION_COUNT], block_layout_t *layout)
        {
            uint64_t offset = _aligned(sizeof(_header_t));
            for (uint32_t section = 0; section < SECTION_COUNT; section++)
            {
                if (sizes[section] > PROGRAM_BYTES_MAXIMUM || offset + sizes[section] > PROGRAM_BYTES_MAXIMUM)
                {
                    return false;
                }
                layout->offsets[section] = static_cast<uint32_t>(offset);
                layout->sizes[section] = static_cast<uint32_t>(sizes[section]);
                offset = _aligned(offset + sizes[section]);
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

        built_t finish(const builder_t *builder, program_t *program)
        {
            PYCO_ASSERT(!builder->_open, "every function ended");
            *program = {.allocator = builder->allocator, .block = nullptr, .size = 0};
            uint32_t count = builder->functions.count;
            const uint64_t sizes[SECTION_COUNT] = {
                static_cast<uint64_t>(count) * sizeof(_function_record_t),
                builder->types.count,
                static_cast<uint64_t>(builder->constants.count) * sizeof(uint64_t),
                static_cast<uint64_t>(builder->code.count) * sizeof(uint32_t),
                static_cast<uint64_t>(builder->table_directory.count) * sizeof(uint32_t),
                static_cast<uint64_t>(builder->tables.count) * sizeof(uint32_t),
                builder->names.count,
                static_cast<uint64_t>(builder->callable.count) * sizeof(uint32_t),
                static_cast<uint64_t>(builder->entries.count) * sizeof(uint32_t),
            };
            block_layout_t layout = {};
            if (!lay_out_block(sizes, &layout) || layout.size > program_bytes_maximum(builder))
            {
                return built_t::limited;
            }
            _header_t header = {.magic = _MAGIC, .version = _VERSION, .flags = builder->debug ? _HAS_DEBUG : 0, .function_count = count, .sections = {}};
            for (uint32_t section = 0; section < SECTION_COUNT; section++)
            {
                header.sections[section] = {.offset = layout.offsets[section], .size = layout.sizes[section]};
            }
            // The callable functions by name, which a host finds them by: a root module's names are unique (E0201).
            uint32_t callable = builder->callable.count;
            core::array_t<uint32_t> by_name = {.allocator = builder->allocator};
            bool kept = core::resize(&by_name, callable);
            for (uint32_t index = 0; index < callable && kept; index++)
            {
                by_name.data[index] = builder->callable.data[index];
            }
            _sorting_t sorting = {.builder = builder};
            kept = kept && core::stable_sort<uint32_t>({.data = by_name.data, .count = callable}, _name_less, &sorting, builder->allocator);
            for (uint32_t index = 1; index < callable && kept; index++)
            {
                PYCO_ASSERT(_compare_names(_name_of(builder, by_name.data[index - 1]), _name_of(builder, by_name.data[index])) < 0, "a callable function's name is unique");
            }
            uint8_t *block = kept ? static_cast<uint8_t *>(core::allocate(builder->allocator, layout.size, 8)) : nullptr;
            if (block)
            {
                // Zeros between the sections, so the same program is the same bytes.
                memset(block, 0, layout.size);
                memcpy(block, &header, sizeof(header));
                _copy(block, header.sections[static_cast<uint32_t>(_section_t::functions)], builder->functions.data);
                _copy(block, header.sections[static_cast<uint32_t>(_section_t::types)], builder->types.data);
                _copy(block, header.sections[static_cast<uint32_t>(_section_t::constants)], builder->constants.data);
                _copy(block, header.sections[static_cast<uint32_t>(_section_t::code)], builder->code.data);
                _copy(block, header.sections[static_cast<uint32_t>(_section_t::table_directory)], builder->table_directory.data);
                _copy(block, header.sections[static_cast<uint32_t>(_section_t::tables)], builder->tables.data);
                _copy(block, header.sections[static_cast<uint32_t>(_section_t::names)], builder->names.data);
                _copy(block, header.sections[static_cast<uint32_t>(_section_t::name_index)], by_name.data);
                _copy(block, header.sections[static_cast<uint32_t>(_section_t::debug)], builder->entries.data);
                *program = {.allocator = builder->allocator, .block = block, .size = layout.size};
            }
            core::destroy(&by_name);
            return block ? built_t::kept : built_t::refused;
        }

        void destroy(builder_t *builder)
        {
            core::destroy(&builder->functions);
            core::destroy(&builder->types);
            core::destroy(&builder->constants);
            core::destroy(&builder->code);
            core::destroy(&builder->table_directory);
            core::destroy(&builder->tables);
            core::destroy(&builder->names);
            core::destroy(&builder->entries);
            core::destroy(&builder->callable);
            core::destroy(&builder->_pool);
            builder->_open = false;
        }
    } // namespace bytecode
} // namespace pyco
