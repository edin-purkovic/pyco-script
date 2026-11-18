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
        // R1, R19); 6 from 005/05-2: the text forms and formats (plans/005-data 05 R25, R27); 7 from 005/06-1: the
        // program's arrays (plans/005-data 06 R1); 8 from 005/06-2a: a struct constant's nodes and their references
        // (plans/005-data 06 R36); 9 from 005/06-2b: a record's fourth word, a fixed array's length (06 R2); 10 from
        // 005/06-2c: the extended page's codes, moved by the methods' rows; 11 from 005/06-2f: `constant_address` and
        // the program constants' cells (plans/005-data 06 R41); 12 from 005/06-3: an element's reference rows, before
        // `constant_address` on the extended page (06 R4, R43); 13 from 005/07-1: maps, their records, rows and the
        // program's maps (plans/005-data 07 R1, R15).
        constexpr uint32_t _VERSION = 13;
        constexpr uint32_t _HAS_DEBUG = 1u << 0;
        // A record's words in the `records` section.
        constexpr uint32_t _RECORD_WORDS = 4;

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
            records,          // four words a record: its first field in record_fields, its field count, its kind and its
                              // length, a fixed array's and 0 for any other (06 R2)
            record_fields,    // a word a field: its type, a scalar or RECORD_BASE plus a record's index
            slots,            // slot_t's three words a slot, each function's from its record's slots_first
            memory_constants, // five words a struct constant, a node (06 R36): its record, its first byte in memory_bytes,
                              // its own bytes' count, its first reference in constant_references and their count
            memory_bytes,     // the struct constants' own bytes, each its record's in offset order with every
                              // referenced range left out, each at a multiple of 8
            string_directory, // a word a string: its header's offset in `strings`
            strings,          // each string's header and then its bytes, each header at a multiple of 8
            text_forms,       // text_form_t's six words a form, in containment order
            text_children,    // text_child_t's five words a child, each form's a run in the forms' order
            text_formats,     // text_format_t's three words a format
            text_names,       // the forms' names and then their children's, in the forms' order, each after the previous
            array_directory,  // four words an array: its element's type, its first byte in array_bytes, its length, its size
            array_bytes,      // the arrays' elements, each array's at the multiple of 8 after the previous one's, zeros between
            constant_references, // three words a reference of a struct constant (06 R36): its offset in the constant's
                                 // record, its node (an earlier struct constant) or MEMORY_CONSTANT_ZERO, and its
                                 // record
            map_directory,       // five words a map (plans/005-data 07 R15, R22): its record, its first byte in map_bytes,
                                 // its length, its size, and the arrays made before it
            map_bytes,           // the maps' keys and then their values, each map's at the multiple of 8 after the
                                 // previous one's, zeros between
            count,               // not a section: how many there are, which a section added moves (AQ249)
        };

        static_assert(SECTION_COUNT == static_cast<uint32_t>(_section_t::count), "a section for each of the block's parts");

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
        static_assert(sizeof(text_form_t) == 6 * sizeof(uint32_t) && sizeof(text_child_t) == 5 * sizeof(uint32_t) && sizeof(text_format_t) == 3 * sizeof(uint32_t) && alignof(text_form_t) == alignof(uint32_t),
                      "a text form is six words, a child five and a format three, read in place");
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
