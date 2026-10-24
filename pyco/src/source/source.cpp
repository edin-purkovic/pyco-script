// source/source.cpp - the source registry (source.h): files, their line tables, and locations to positions.

#include "source.h"

#include <string.h>

namespace pyco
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
            const void *found = memchr(text.data + from, byte, text.length - from);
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
            if (!core::push(&registry->_line_starts, 0u) || !_add_line_starts(registry, text))
            {
                registry->_line_starts.count = first_line;
                return add_result_t::refused;
            }
            file_t added = {
                .path = path,
                .text = text,
                .module = module,
                .base = static_cast<uint32_t>(used),
                .line_count = registry->_line_starts.count - first_line,
                ._first_line = first_line,
            };
            if (!core::push(&registry->_files, added))
            {
                registry->_line_starts.count = first_line;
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
            PYCO_ASSERT(offset <= found.text.length, "an offset in the file or at its end");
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

        position_t position(const registry_t *registry, location_t location)
        {
            uint32_t file_index = 0;
            bool found = file_of(registry, location, &file_index);
            PYCO_ASSERT(found, "a location some file of the registry has");
            PYCO_UNUSED(found); // checked by the assert only
            const file_t &in = file(registry, file_index);
            uint32_t offset = location._value - in.base;
            core::view_t<const uint32_t> starts = line_starts(registry, file_index);
            // The last line whose start is at or before the offset.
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
            uint32_t line_start = starts.data[low - 1];
            // Columns count code points; a byte that does not begin valid UTF-8 counts as one, as a tab does.
            uint32_t column = 1;
            for (uint32_t at = line_start; at < offset; column++)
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
            PYCO_ASSERT(line >= 1 && line <= starts.count, "a line of the file");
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
            PYCO_ASSERT(found, "a range some file of the registry has");
            PYCO_UNUSED(found); // checked by the assert only
            const file_t &in = file(registry, file_index);
            PYCO_ASSERT(range.end._value >= range.start._value && range.end._value <= in.base + in.text.length, "a range in one file");
            return {.data = in.text.data + (range.start._value - in.base), .length = range.end._value - range.start._value};
        }

        void destroy(registry_t *registry)
        {
            core::destroy(&registry->_files);
            core::destroy(&registry->_line_starts);
            *registry = {.allocator = registry->allocator};
        }
    } // namespace source
} // namespace pyco
