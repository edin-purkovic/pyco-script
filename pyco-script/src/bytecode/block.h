#pragma once
// bytecode/block.h - a program's block as it lies in memory (plans/003 07 R6, 08 R11): the header and the sections in
// their order, which bytecode_program.cpp builds and reads in place and bytecode_verifier.cpp checks, and M8's loader
// will share. It is the bytecode module's own: no other module includes it.

#include "bytecode.h"

#include <stddef.h>

namespace pyco_script
{
    namespace bytecode
    {
        constexpr uint32_t _MAGIC = 0x42435950; // "PYCB"
        // 3 from 005/01-2: records, slots and struct constants (plans/005-data 01 R17); 4 from 005/03-2: a record's
        // kind (plans/005-data 03 R9); 5 from 005/05-1: strings and each function's counted slots (plans/005-data 05
        // R1, R19).
        constexpr uint32_t _VERSION = 5;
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
            modes,
            paths,
            records,          // three words a record: its first field in record_fields, its field count and its kind
            record_fields,    // a word a field: its type, a scalar or RECORD_BASE plus a record's index
            slots,            // slot_t's three words a slot, each function's from its record's slots_first
            memory_constants, // three words a struct constant: its record, its first byte in memory_bytes and its size
            memory_bytes,     // the struct constants' bytes, each laid out by its record, each at a multiple of 8
            string_directory, // a word a string: its header's offset in `strings`
            strings,          // each string's header and then its bytes, each header at a multiple of 8
        };

        static_assert(SECTION_COUNT == static_cast<uint32_t>(_section_t::strings) + 1, "a section for each of the block's parts");

        // The `paths` section, with debug info (plans/003 09 R15): a word holding the files' count, then each file's
        // path as its first byte and its length, from the bytes' start, then the bytes, each path where the previous
        // ended, none empty. Without debug info it is empty.
        struct _path_t
        {
            uint32_t first;
            uint32_t length;
        };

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
        // a type and a mode a byte, so a change to one of them, or to source::range_t, fails the build, not a loaded
        // file.
        static_assert(sizeof(_function_record_t) == 28 * sizeof(uint32_t) && alignof(_function_record_t) == alignof(uint32_t), "a function's record is 28 words, read in place");
        static_assert(sizeof(string_header_t) == 12 && alignof(string_header_t) == alignof(uint32_t), "a string's header is three words, read in place");
        static_assert(sizeof(slot_t) == 3 * sizeof(uint32_t) && alignof(slot_t) == alignof(uint32_t), "a slot is three words, read in place");
        static_assert(sizeof(debug_position_t) == 20 && alignof(debug_position_t) == alignof(uint32_t), "a position is five words");
        static_assert(sizeof(debug_entry_t) == 32 && alignof(debug_entry_t) <= 8 && offsetof(debug_entry_t, offset) == 0 && offsetof(debug_entry_t, range) == 4 && offsetof(debug_entry_t, position) == 12,
                      "a debug entry is its offset, range and position, eight words");
        static_assert(sizeof(_path_t) == 8, "a path's place is two words");
        static_assert(sizeof(source::range_t) == 8 && offsetof(source::range_t, start) == 0 && offsetof(source::range_t, end) == 4, "a range is its start and end, two words");
        static_assert(sizeof(type_t) == 1 && sizeof(parameter_mode_t) == 1, "a type and a mode are a byte each");
        static_assert(sizeof(_extent_t) == 8 && alignof(_header_t) <= 8, "the header is words, read in place at the block's start, which is aligned to 8");

        // Names in the order the name index keeps and `find` searches: byte by byte, a prefix before what it begins.
        inline int32_t _compare_names(core::string_view_t first, core::string_view_t second)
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
    } // namespace bytecode
} // namespace pyco_script
