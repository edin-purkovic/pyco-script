// core/text.cpp - string views, UTF-8, the builder, the interner and the byte hash (text.h).

#include "../internal.h"

#include <string.h>

namespace pyco_script
{
    namespace core
    {
        // ---- the byte hash ------------------------------------------------------------------------------------------

        // rapidhash's three secrets: odd 64-bit constants with about half their bits set.
        constexpr uint64_t _SECRET_0 = 0x2D358DCCAA6C78A5ull;
        constexpr uint64_t _SECRET_1 = 0x8BB84B93962EACC9ull;
        constexpr uint64_t _SECRET_2 = 0x4B33A62ED433D4A3ull;

        // The 128-bit product of two words, folded to 64 bits.
        static uint64_t _mix(uint64_t first, uint64_t second)
        {
            uint128_t product = multiply_128(first, second);
            return product.low ^ product.high;
        }

        // Words are read little-endian on every machine, so the hash is the same everywhere.
        static uint64_t _read64(const uint8_t *bytes)
        {
            uint64_t value = 0;
            for (uint32_t index = 0; index < 8; index++)
            {
                value |= static_cast<uint64_t>(bytes[index]) << (8 * index);
            }
            return value;
        }

        static uint64_t _read32(const uint8_t *bytes)
        {
            return static_cast<uint64_t>(bytes[0]) | static_cast<uint64_t>(bytes[1]) << 8 | static_cast<uint64_t>(bytes[2]) << 16 | static_cast<uint64_t>(bytes[3]) << 24;
        }

        uint64_t hash_bytes(const void *bytes, size_t length, uint64_t seed)
        {
            const uint8_t *at = static_cast<const uint8_t *>(bytes);
            seed ^= _mix(seed ^ _SECRET_0, _SECRET_1) ^ length;
            uint64_t first = 0;
            uint64_t second = 0;
            if (length <= 16)
            {
                if (length >= 4)
                {
                    // Two overlapping pairs of 32-bit words cover every byte of 4 to 16.
                    const uint8_t *last = at + length - 4;
                    size_t step = (length & 24) >> (length >> 3);
                    first = (_read32(at) << 32) | _read32(last);
                    second = (_read32(at + step) << 32) | _read32(last - step);
                }
                else if (length > 0)
                {
                    first = (static_cast<uint64_t>(at[0]) << 56) | (static_cast<uint64_t>(at[length >> 1]) << 32) | at[length - 1];
                }
            }
            else
            {
                size_t left = length;
                if (left > 48)
                {
                    uint64_t lane_1 = seed;
                    uint64_t lane_2 = seed;
                    while (left > 48)
                    {
                        seed = _mix(_read64(at) ^ _SECRET_0, _read64(at + 8) ^ seed);
                        lane_1 = _mix(_read64(at + 16) ^ _SECRET_1, _read64(at + 24) ^ lane_1);
                        lane_2 = _mix(_read64(at + 32) ^ _SECRET_2, _read64(at + 40) ^ lane_2);
                        at += 48;
                        left -= 48;
                    }
                    seed ^= lane_1 ^ lane_2;
                }
                if (left > 16)
                {
                    seed = _mix(_read64(at) ^ _SECRET_2, _read64(at + 8) ^ seed ^ _SECRET_1);
                    if (left > 32)
                    {
                        seed = _mix(_read64(at + 16) ^ _SECRET_2, _read64(at + 24) ^ seed);
                    }
                }
                // The last 16 bytes, which may overlap the ones just mixed.
                first = _read64(at + left - 16);
                second = _read64(at + left - 8);
            }
            first ^= _SECRET_1;
            second ^= seed;
            uint128_t product = multiply_128(first, second);
            return _mix(product.low ^ _SECRET_0 ^ length, product.high ^ _SECRET_1);
        }

        // ---- string views -------------------------------------------------------------------------------------------

        bool equal(const string_view_t &first, const string_view_t &second)
        {
            return first.length == second.length && (first.length == 0 || memcmp(first.data, second.data, first.length) == 0);
        }

        int32_t compare(string_view_t first, string_view_t second)
        {
            uint32_t shorter = first.length < second.length ? first.length : second.length;
            int result = shorter ? memcmp(first.data, second.data, shorter) : 0;
            if (result != 0)
            {
                return result < 0 ? -1 : 1;
            }
            return first.length == second.length ? 0 : (first.length < second.length ? -1 : 1);
        }

        bool starts_with(string_view_t text, string_view_t prefix)
        {
            return prefix.length <= text.length && (prefix.length == 0 || memcmp(text.data, prefix.data, prefix.length) == 0);
        }

        bool ends_with(string_view_t text, string_view_t suffix)
        {
            return suffix.length <= text.length && (suffix.length == 0 || memcmp(text.data + text.length - suffix.length, suffix.data, suffix.length) == 0);
        }

        bool find(string_view_t text, string_view_t needle, uint32_t *offset)
        {
            if (needle.length > text.length)
            {
                return false;
            }
            for (uint32_t start = 0; start + needle.length <= text.length; start++)
            {
                if (needle.length == 0 || memcmp(text.data + start, needle.data, needle.length) == 0)
                {
                    *offset = start;
                    return true;
                }
            }
            return false;
        }

        string_view_t slice(string_view_t text, uint32_t start, uint32_t end)
        {
            PYCO_SCRIPT_ASSERT(start <= end && end <= text.length, "a slice inside the view");
            return {.data = text.data + start, .length = end - start};
        }

        uint64_t hash(const string_view_t &text, uint64_t seed)
        {
            return hash_bytes(text.data, text.length, seed);
        }

        // ---- UTF-8 --------------------------------------------------------------------------------------------------

        uint32_t decode_utf8(const char *bytes, uint32_t length, uint32_t *code_point)
        {
            if (length == 0)
            {
                return 0;
            }
            const uint8_t *at = reinterpret_cast<const uint8_t *>(bytes);
            uint8_t lead = at[0];
            if (lead < 0x80)
            {
                *code_point = lead;
                return 1;
            }
            uint32_t size = 0;
            uint32_t value = 0;
            uint32_t smallest = 0; // below this the form is overlong
            if (lead >= 0xC2 && lead <= 0xDF)
            {
                size = 2;
                value = lead & 0x1F;
                smallest = 0x80;
            }
            else if (lead >= 0xE0 && lead <= 0xEF)
            {
                size = 3;
                value = lead & 0x0F;
                smallest = 0x800;
            }
            else if (lead >= 0xF0 && lead <= 0xF4)
            {
                size = 4;
                value = lead & 0x07;
                smallest = 0x10000;
            }
            else
            {
                return 0; // a continuation byte, an overlong 2-byte lead (C0, C1), or F5 to FF
            }
            if (length < size)
            {
                return 0;
            }
            for (uint32_t index = 1; index < size; index++)
            {
                if ((at[index] & 0xC0) != 0x80)
                {
                    return 0;
                }
                value = (value << 6) | (at[index] & 0x3F);
            }
            if (value < smallest || value > 0x10FFFF || (value >= 0xD800 && value <= 0xDFFF))
            {
                return 0;
            }
            *code_point = value;
            return size;
        }

        uint32_t valid_utf8_length(const char *bytes, uint32_t length)
        {
            uint32_t offset = 0;
            while (offset < length)
            {
                uint32_t code_point = 0;
                uint32_t size = decode_utf8(bytes + offset, length - offset, &code_point);
                if (size == 0)
                {
                    return offset;
                }
                offset += size;
            }
            return length;
        }

        uint32_t encode_utf8(uint32_t code_point, char bytes[4])
        {
            if (code_point < 0x80)
            {
                bytes[0] = static_cast<char>(code_point);
                return 1;
            }
            if (code_point < 0x800)
            {
                bytes[0] = static_cast<char>(0xC0 | (code_point >> 6));
                bytes[1] = static_cast<char>(0x80 | (code_point & 0x3F));
                return 2;
            }
            if (code_point >= 0xD800 && code_point <= 0xDFFF)
            {
                return 0;
            }
            if (code_point < 0x10000)
            {
                bytes[0] = static_cast<char>(0xE0 | (code_point >> 12));
                bytes[1] = static_cast<char>(0x80 | ((code_point >> 6) & 0x3F));
                bytes[2] = static_cast<char>(0x80 | (code_point & 0x3F));
                return 3;
            }
            if (code_point <= 0x10FFFF)
            {
                bytes[0] = static_cast<char>(0xF0 | (code_point >> 18));
                bytes[1] = static_cast<char>(0x80 | ((code_point >> 12) & 0x3F));
                bytes[2] = static_cast<char>(0x80 | ((code_point >> 6) & 0x3F));
                bytes[3] = static_cast<char>(0x80 | (code_point & 0x3F));
                return 4;
            }
            return 0;
        }

        uint32_t count_code_points(string_view_t valid_utf8)
        {
            // Every byte but a continuation byte starts a code point.
            uint32_t count = 0;
            for (uint32_t index = 0; index < valid_utf8.length; index++)
            {
                count += (static_cast<uint8_t>(valid_utf8.data[index]) & 0xC0) != 0x80;
            }
            return count;
        }

        // ---- the builder --------------------------------------------------------------------------------------------

        // Room for `length` more bytes, growing by doubling; false, with nothing changed, when that can't be had.
        static bool _make_room(string_builder_t *builder, uint32_t length)
        {
            uint64_t needed = static_cast<uint64_t>(builder->bytes.count) + length;
            if (needed > CONTAINER_MAXIMUM_COUNT)
            {
                return false;
            }
            if (needed > builder->bytes.capacity)
            {
                uint32_t capacity = grown_capacity(builder->bytes.capacity, needed);
                if (!capacity || !reserve(&builder->bytes, capacity))
                {
                    return false;
                }
            }
            return true;
        }

        bool append(string_builder_t *builder, string_view_t text)
        {
            if (text.length == 0)
            {
                return true;
            }
            if (!_make_room(builder, text.length))
            {
                return false;
            }
            memcpy(builder->bytes.data + builder->bytes.count, text.data, text.length);
            builder->bytes.count += text.length;
            return true;
        }

        bool append_repeated(string_builder_t *builder, char byte, uint32_t count)
        {
            if (count == 0)
            {
                return true;
            }
            if (!_make_room(builder, count))
            {
                return false;
            }
            memset(builder->bytes.data + builder->bytes.count, byte, count);
            builder->bytes.count += count;
            return true;
        }

        bool append_byte(string_builder_t *builder, char byte)
        {
            return push(&builder->bytes, byte);
        }

        bool append_code_point(string_builder_t *builder, uint32_t code_point)
        {
            char bytes[4] = {};
            uint32_t size = encode_utf8(code_point, bytes);
            return size != 0 && append(builder, {.data = bytes, .length = size});
        }

        string_view_t view(const string_builder_t *builder)
        {
            return {.data = builder->bytes.data, .length = builder->bytes.count};
        }

        const char *c_string(string_builder_t *builder)
        {
            // The NUL goes past the count, so it is never part of the text.
            if (!push(&builder->bytes, '\0'))
            {
                return nullptr;
            }
            builder->bytes.count--;
            return builder->bytes.data;
        }

        void clear(string_builder_t *builder)
        {
            clear(&builder->bytes);
        }

        void destroy(string_builder_t *builder)
        {
            destroy(&builder->bytes);
        }

        // ---- the interner -------------------------------------------------------------------------------------------

        bool intern(interner_t *interner, string_view_t text, name_t *name)
        {
            if (text.length == 0)
            {
                *name = {};
                return true;
            }
            // The parts allocate from the interner's allocator, whatever it was when they began.
            interner->_bytes.parent = interner->_bytes.parent ? interner->_bytes.parent : interner->allocator;
            interner->_ids.allocator = interner->allocator;
            interner->_ids.seed = interner->_ids._capacity == 0 ? interner->map_seed : interner->_ids.seed;
            interner->_texts.allocator = interner->allocator;
            if (const name_t *found = find(&interner->_ids, text))
            {
                *name = *found;
                return true;
            }
            if (interner->_texts.count >= CONTAINER_MAXIMUM_COUNT - 1)
            {
                return false;
            }
            // Room in all three before any is changed, so a refusal leaves the interner as it was.
            arena_marker_t before = mark(&interner->_bytes);
            char *copy = static_cast<char *>(allocate(&interner->_bytes, static_cast<size_t>(text.length) + 1, 1));
            // The texts grow by doubling, as a push would; the map by its own rule.
            uint32_t texts_needed = interner->_texts.count + 1;
            uint32_t texts_capacity = texts_needed <= interner->_texts.capacity ? interner->_texts.capacity : grown_capacity(interner->_texts.capacity, texts_needed);
            if (!copy || !texts_capacity || !reserve(&interner->_texts, texts_capacity) || !reserve(&interner->_ids, interner->_ids.count + 1))
            {
                if (copy)
                {
                    rewind(&interner->_bytes, before);
                }
                return false;
            }
            memcpy(copy, text.data, text.length);
            copy[text.length] = '\0';
            string_view_t stored = {.data = copy, .length = text.length};
            name_t made = {._value = interner->_texts.count + 1};
            bool pushed = push(&interner->_texts, stored);
            bool inserted = insert(&interner->_ids, stored, made);
            PYCO_SCRIPT_ASSERT(pushed && inserted, "room was reserved for both");
            PYCO_SCRIPT_UNUSED(pushed); // checked by the assert only
            PYCO_SCRIPT_UNUSED(inserted);
            *name = made;
            return true;
        }

        string_view_t text_of(const interner_t *interner, name_t name)
        {
            if (name._value == 0)
            {
                return {.data = "", .length = 0};
            }
            return at(&interner->_texts, name._value - 1);
        }

        uint32_t name_count(const interner_t *interner)
        {
            return interner->_texts.count;
        }

        void destroy(interner_t *interner)
        {
            destroy(&interner->_ids);
            destroy(&interner->_texts);
            destroy(&interner->_bytes);
            *interner = {.allocator = interner->allocator};
        }
    } // namespace core
} // namespace pyco_script
