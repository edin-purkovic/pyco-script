// source/source.cpp - the source registry (source.h): files, their line tables, and locations to positions.

#include "source.h"

#include <string.h>

namespace pyco_script
{
    namespace source
    {
        // The offset of the next `byte` at or after `from`, or the text's length when there is none.
        static uint32_t _find(core::string_view_t text, uint32_t from, char byte)
        {
            if (from >= text.length)
            {
                return text.length;
            }
#if defined(_MSC_VER)
            // The UCRT's <string.h> declares memchr as the C function alone.
            const void *found = memchr(text.data + from, byte, text.length - from);
#else
            // The builtin is C's memchr. libc++'s <string.h> adds a const overload, an inline C++ function that -O0
            // emits into the archive, which D8 rules out (AQ49).
            const void *found = __builtin_memchr(text.data + from, byte, text.length - from);
#endif
            return found ? static_cast<uint32_t>(static_cast<const char *>(found) - text.data) : text.length;
        }

        // Appends the start of every line after the first, in one pass: memchr finds each line feed and each carriage
        // return, and the next of each is kept, so a file of many lines and no carriage return is still one pass.
        static bool _add_line_starts(registry_t *registry, core::string_view_t text)
        {
            uint32_t next_line_feed = _find(text, 0, '\n');
            uint32_t next_carriage_return = _find(text, 0, '\r');
            while (true)
            {
                uint32_t ending = next_line_feed < next_carriage_return ? next_line_feed : next_carriage_return;
                if (ending >= text.length)
                {
                    return true;
                }
                uint32_t start = ending + 1;
                if (ending == next_carriage_return && start < text.length && text.data[start] == '\n')
                {
                    start++; // a carriage return and a line feed end one line
                }
                if (!core::push(&registry->_line_starts, start))
                {
                    return false;
                }
                if (next_line_feed < start)
                {
                    next_line_feed = _find(text, start, '\n');
                }
                if (next_carriage_return < start)
                {
                    next_carriage_return = _find(text, start, '\r');
                }
            }
        }

        // Whether `text` from `at` to `to` is ASCII alone, read eight bytes at a time.
        static bool _ascii(core::string_view_t text, uint32_t at, uint32_t to)
        {
            for (; at + 8 <= to; at += 8)
            {
                uint64_t word = 0;
                memcpy(&word, text.data + at, 8);
                if (word & 0x8080808080808080ull)
                {
                    return false;
                }
            }
            for (; at < to; at++)
            {
                if (static_cast<unsigned char>(text.data[at]) & 0x80)
                {
                    return false;
                }
            }
            return true;
        }

        // A file's column marks (source.h), from the line starts just added: each line's steps of the column count
        // walked from its start, a run of ASCII taken whole, since each of its bytes is a step, and anything else
        // decoded as `position` decodes it.
        static bool _add_column_marks(registry_t *registry, core::string_view_t text, core::view_t<const uint32_t> starts)
        {
            uint32_t first = registry->_column_marks.count;
            uint32_t blocks = text.length / COLUMN_MARK_SPACING + 1;
            // Grown geometrically, the registry's one table over every file (a resize exactly to each file's end copied
            // every earlier file's marks again, quadratic in the files where the allocator moves the block).
            if (!core::reserve_grown(&registry->_column_marks, uint64_t{first} + blocks) || !core::resize(&registry->_column_marks, first + blocks))
            {
                return false;
            }
            column_mark_t *marks = registry->_column_marks.data + first;
            for (uint32_t block = 0; block < blocks; block++)
            {
                marks[block] = {.offset = UINT32_MAX, .column = 0};
            }
            uint32_t block = 0;
            for (uint32_t line = 0; line < starts.count; line++)
            {
                uint32_t at = starts.data[line];
                uint32_t end = line + 1 < starts.count ? starts.data[line + 1] : text.length;
                uint32_t counted = 0;
                // The line's end is the next line's start, whose count starts again, so no mark of this line's is
                // there.
                while (at < end && block < blocks)
                {
                    while (block < blocks && at >= block * COLUMN_MARK_SPACING)
                    {
                        marks[block++] = {.offset = at, .column = counted};
                    }
                    if (block >= blocks)
                    {
                        break;
                    }
                    // To the next multiple, or the line's end: whole when it is ASCII, step by step otherwise.
                    uint32_t next = block * COLUMN_MARK_SPACING < end ? block * COLUMN_MARK_SPACING : end;
                    if (_ascii(text, at, next))
                    {
                        counted += next - at;
                        at = next;
                        continue;
                    }
                    while (at < next)
                    {
                        uint32_t code_point = 0;
                        uint32_t size = core::decode_utf8(text.data + at, text.length - at, &code_point);
                        at += size ? size : 1;
                        counted++;
                    }
                }
            }
            return true;
        }

        add_result_t add_file(registry_t *registry, core::string_view_t path, core::string_view_t text, uint32_t module, uint32_t *file)
        {
            registry->_files.allocator = registry->allocator;
            registry->_line_starts.allocator = registry->allocator;
            add_result_t result = add_result_t::added;
            // Location 0 is no location, so the first file starts at 1. `_used` counts the locations given out.
            uint64_t used = registry->_used ? registry->_used : 1;
            if (used - 1 + static_cast<uint64_t>(text.length) + 1 >= SOURCES_MAXIMUM_SIZE)
            {
                // Too large: the file is kept with no text, one location for its end, so E9904 can name it. Only a
                // host that keeps adding refused files could run the space out, and that is refused instead.
                if (used + 1 > UINT32_MAX)
                {
                    return add_result_t::refused;
                }
                text = {.data = text.data, .length = 0};
                result = add_result_t::too_large;
            }
            uint32_t first_line = registry->_line_starts.count;
            uint32_t first_mark = registry->_column_marks.count;
            registry->_column_marks.allocator = registry->allocator;
            bool kept = core::push(&registry->_line_starts, 0u) && _add_line_starts(registry, text) &&
                        _add_column_marks(registry, text, {.data = registry->_line_starts.data + first_line, .count = registry->_line_starts.count - first_line});
            file_t added = {
                .path = path,
                .text = text,
                .module = module,
                .base = static_cast<uint32_t>(used),
                .line_count = registry->_line_starts.count - first_line,
                ._first_line = first_line,
                ._first_mark = first_mark,
            };
            if (!kept || !core::push(&registry->_files, added))
            {
                registry->_line_starts.count = first_line;
                registry->_column_marks.count = first_mark;
                return add_result_t::refused;
            }
            registry->_used = static_cast<uint32_t>(used + text.length + 1);
            *file = registry->_files.count - 1;
            return result;
        }

        void set_module(registry_t *registry, uint32_t file, uint32_t module)
        {
            core::at(&registry->_files, file).module = module;
        }

        uint32_t file_count(const registry_t *registry)
        {
            return registry->_files.count;
        }

        const file_t &file(const registry_t *registry, uint32_t index)
        {
            return core::at(&registry->_files, index);
        }

        core::view_t<const uint32_t> line_starts(const registry_t *registry, uint32_t file_index)
        {
            const file_t &found = file(registry, file_index);
            return {.data = registry->_line_starts.data + found._first_line, .count = found.line_count};
        }

        location_t location(const registry_t *registry, uint32_t file_index, uint32_t offset)
        {
            const file_t &found = file(registry, file_index);
            PYCO_SCRIPT_ASSERT(offset <= found.text.length, "an offset in the file or at its end");
            return {._value = found.base + offset};
        }

        location_t end_of(const registry_t *registry, uint32_t file_index)
        {
            const file_t &found = file(registry, file_index);
            return {._value = found.base + found.text.length};
        }

        bool file_of(const registry_t *registry, location_t location, uint32_t *file_index)
        {
            // The files' bases rise in registration order: the last file whose base is at or below the location.
            uint32_t low = 0;
            uint32_t high = registry->_files.count;
            while (low < high)
            {
                uint32_t middle = low + (high - low) / 2;
                if (registry->_files.data[middle].base <= location._value)
                {
                    low = middle + 1;
                }
                else
                {
                    high = middle;
                }
            }
            if (low == 0 || location._value == 0)
            {
                return false;
            }
            const file_t &found = registry->_files.data[low - 1];
            if (location._value > found.base + found.text.length)
            {
                return false;
            }
            *file_index = low - 1;
            return true;
        }

        // The last line whose start is at or before `offset`, from 1.
        static uint32_t _line(core::view_t<const uint32_t> starts, uint32_t offset)
        {
            uint32_t low = 0;
            uint32_t high = starts.count;
            while (low < high)
            {
                uint32_t middle = low + (high - low) / 2;
                if (starts.data[middle] <= offset)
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

        uint32_t line_of(const registry_t *registry, location_t location)
        {
            uint32_t file_index = 0;
            bool found = file_of(registry, location, &file_index);
            PYCO_SCRIPT_ASSERT(found, "a location some file of the registry has");
            PYCO_SCRIPT_UNUSED(found); // checked by the assert only
            return _line(line_starts(registry, file_index), location._value - file(registry, file_index).base);
        }

        position_t position(const registry_t *registry, location_t location)
        {
            uint32_t file_index = 0;
            bool found = file_of(registry, location, &file_index);
            PYCO_SCRIPT_ASSERT(found, "a location some file of the registry has");
            PYCO_SCRIPT_UNUSED(found); // checked by the assert only
            const file_t &in = file(registry, file_index);
            uint32_t offset = location._value - in.base;
            core::view_t<const uint32_t> starts = line_starts(registry, file_index);
            uint32_t low = _line(starts, offset);
            uint32_t line_start = starts.data[low - 1];
            // Columns count code points; a byte that does not begin valid UTF-8 counts as one, as a tab does. The count
            // starts at the mark at or before the offset when it is on the offset's line, and else at the line's start,
            // which is then within two spacings of the offset.
            const column_mark_t *marks = registry->_column_marks.data + in._first_mark;
            uint32_t block = offset / COLUMN_MARK_SPACING;
            if (marks[block].offset > offset && block > 0)
            {
                block--;
            }
            const column_mark_t &mark = marks[block];
            bool marked = mark.offset <= offset && mark.offset >= line_start;
            uint32_t column = marked ? mark.column + 1 : 1;
            for (uint32_t at = marked ? mark.offset : line_start; at < offset; column++)
            {
                uint32_t code_point = 0;
                uint32_t size = core::decode_utf8(in.text.data + at, in.text.length - at, &code_point);
                at += size ? size : 1;
            }
            return {.file = file_index, .offset = offset, .line = low, .column = column};
        }

        core::string_view_t line_text(const registry_t *registry, uint32_t file_index, uint32_t line)
        {
            const file_t &in = file(registry, file_index);
            core::view_t<const uint32_t> starts = line_starts(registry, file_index);
            PYCO_SCRIPT_ASSERT(line >= 1 && line <= starts.count, "a line of the file");
            uint32_t start = starts.data[line - 1];
            uint32_t end = line < starts.count ? starts.data[line] : in.text.length;
            // The next line's start is just past this one's ending: a line feed, a carriage return, or both.
            if (end > start && in.text.data[end - 1] == '\n')
            {
                end--;
            }
            if (end > start && in.text.data[end - 1] == '\r' && line < starts.count)
            {
                end--;
            }
            return {.data = in.text.data + start, .length = end - start};
        }

        core::string_view_t text(const registry_t *registry, range_t range)
        {
            uint32_t file_index = 0;
            bool found = file_of(registry, range.start, &file_index);
            PYCO_SCRIPT_ASSERT(found, "a range some file of the registry has");
            PYCO_SCRIPT_UNUSED(found); // checked by the assert only
            const file_t &in = file(registry, file_index);
            PYCO_SCRIPT_ASSERT(range.end._value >= range.start._value && range.end._value <= in.base + in.text.length, "a range in one file");
            return {.data = in.text.data + (range.start._value - in.base), .length = range.end._value - range.start._value};
        }

        void destroy(registry_t *registry)
        {
            core::destroy(&registry->_files);
            core::destroy(&registry->_line_starts);
            core::destroy(&registry->_column_marks);
            *registry = {.allocator = registry->allocator};
        }
    } // namespace source
} // namespace pyco_script
