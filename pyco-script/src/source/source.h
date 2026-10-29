#pragma once
// source/source.h - the source files of one compilation and the locations in them. This module is the bottom of the
// compiler's layers: diagnostics/ and syntax/ build on it (plans/003 V1). It holds the files and answers where a
// location is; it reports nothing, since reporting is the layer above.
//
// A module's sources include this header as "../source/source.h"; it includes internal.h.

#include "../internal.h"

namespace pyco_script
{
    namespace source
    {
        // A place in a compilation's sources. Every file of a compilation shares one 32-bit space: a file of `length`
        // bytes takes the `length + 1` values from its base, the last of them its end, where "at end" points (an
        // empty range after the last character, docs/language README). 0 is no location.
        struct location_t
        {
            uint32_t _value;
        };

        // The text from `start` up to `end`, the end excluded, in one file.
        struct range_t
        {
            location_t start;
            location_t end;
        };

        // A compilation's sources together hold fewer than this many bytes, each file counting one more for its end
        // (E9904). Then every offset in a file is below 2^31, and every difference of two is a non-negative int32_t.
        // A file refused for the limit is kept with no text and so takes one location, its end, past it.
        constexpr uint32_t SOURCES_MAXIMUM_SIZE = 1u << 31;

        struct file_t
        {
            core::string_view_t path; // as the resolver named it
            core::string_view_t text; // the registry's view; empty when it was refused (E9904)
            uint32_t module;          // the module it belongs to, an identity the caller gives, shared by a module's files
            uint32_t base;            // the location of the first byte
            uint32_t line_count;      // at least 1: an empty file has one empty line
            uint32_t _first_line;     // where its line starts begin in the registry's table
            uint32_t _first_mark;     // where its column marks begin in the registry's table
        };

        // `position` counts a column's code points from a mark, never from the line's start, so it costs a spacing's
        // bytes at most, whatever the line's length (plans/003, 003-05-2's AL5). A file has a mark for each multiple
        // of the spacing in its text: the first step of the count at or past it, and the code points before that step
        // on its line. The registry builds them with the line table.
        constexpr uint32_t COLUMN_MARK_SPACING = 512;

        struct column_mark_t
        {
            uint32_t offset; // UINT32_MAX for none: no step starts at or past the multiple
            uint32_t column; // the code points before it on its line
        };

        // Where a location is, as people count: the byte offset from the file's start (from 0), the line (from 1) and
        // the column (from 1, in code points, with a tab and each byte of invalid UTF-8 counting one).
        struct position_t
        {
            uint32_t file; // the registry's index of the file, in registration order
            uint32_t offset;
            uint32_t line;
            uint32_t column;
        };

        // The files of one compilation, in registration order. **The registry keeps views, not copies:** the path and
        // text given to add_file must stay unchanged until the registry is destroyed, which is what lets the
        // compilation own its sources once. Line tables are the registry's own. `registry_t registry = {}` is an empty
        // registry over the heap.
        struct registry_t
        {
            const allocator_t *allocator; // 0 = the heap
            core::array_t<file_t> _files;
            core::array_t<uint32_t> _line_starts;       // every file's, one after another
            core::array_t<column_mark_t> _column_marks; // every file's, one after another
            uint32_t _used;                             // locations given out, the 0 included once a file is added
        };

        enum class add_result_t : uint32_t
        {
            added = 0,
            too_large, // registered with empty text, so a diagnostic (E9904) has its file to point at
            refused,   // the allocator refused; nothing changed
        };

        // Registers a file of the module `module` and builds its line table, in one pass over its bytes, then its
        // column marks. A line ends with a line feed, a carriage return and a line feed, or a carriage return alone
        // (docs/language 01: E0103's lone carriage return is read as a line ending). The module is what diagnostics'
        // rules about a module, such as "a module that has an error reports no warnings", go by: the files of a module
        // of several share it.
        [[nodiscard]] add_result_t add_file(registry_t *registry, core::string_view_t path, core::string_view_t text, uint32_t module, uint32_t *file);
        // Gives a registered file to another module. A resolver knows a file's module only once its program is
        // assembled, after the file was read and parsed; diagnostics read the module when they finish.
        void set_module(registry_t *registry, uint32_t file, uint32_t module);
        uint32_t file_count(const registry_t *registry);
        const file_t &file(const registry_t *registry, uint32_t index);
        // The offset of each line's first byte, line 1's at 0; valid until the next add_file.
        core::view_t<const uint32_t> line_starts(const registry_t *registry, uint32_t file);

        // The location of a byte offset in a file, from 0 to its length, the length being its end.
        location_t location(const registry_t *registry, uint32_t file, uint32_t offset);
        location_t end_of(const registry_t *registry, uint32_t file);
        // The file a location is in; false for 0 or a location no file has.
        bool file_of(const registry_t *registry, location_t location, uint32_t *file);
        position_t position(const registry_t *registry, location_t location);
        // The line a location is on, from 1, as `position` gives it but without counting the column, so it costs a
        // search of the line starts whatever the line's length (plans/003, 003-05-2's AL2 sweep).
        uint32_t line_of(const registry_t *registry, location_t location);
        // A line's text without its line ending, line from 1.
        core::string_view_t line_text(const registry_t *registry, uint32_t file, uint32_t line);
        // The text a range covers, in one file.
        core::string_view_t text(const registry_t *registry, range_t range);
        void destroy(registry_t *registry);
    } // namespace source
} // namespace pyco_script
