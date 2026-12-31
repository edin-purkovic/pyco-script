// core/text.cpp - string views, UTF-8, the builder, the interner and the byte hash (text.h).

#include "../internal.h"

#include <string.h>

namespace pyco_script
{
    namespace core
    {
        // ---- the byte hash ------------------------------------------------------------------------------------------

        // rapidhash's three secrets (text.h).
        constexpr uint64_t _SECRET_0 = HASH_SECRETS[0];
        constexpr uint64_t _SECRET_1 = HASH_SECRETS[1];
        constexpr uint64_t _SECRET_2 = HASH_SECRETS[2];

        // The 128-bit product of two words, folded to 64 bits.
        static uint64_t _mix(uint64_t first, uint64_t second)
        {
            uint128_t product = multiply_128(first, second);
            return product.low ^ product.high;
        }

        // Words are read as they lie: every target is little-endian (D18), so the hash is the same everywhere. By one
        // load, which clang makes of eight bytes joined only where all of them are asked for at once.
        static PYCO_SCRIPT_INLINE uint64_t _read64(const uint8_t *bytes)
        {
            uint64_t value = 0;
            memcpy(&value, bytes, sizeof(value));
            return value;
        }

        static PYCO_SCRIPT_INLINE uint64_t _read32(const uint8_t *bytes)
        {
            uint32_t value = 0;
            memcpy(&value, bytes, sizeof(value));
            return value;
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

        // The size of the code point past ASCII that `word`, a text's next four bytes with zeros past its end, begins
        // with; 0 when none does. One mask asks for the lead byte and its continuation bytes, another for the bits that
        // tell what is refused all the same.
        static PYCO_SCRIPT_INLINE uint32_t _sequence_size(uint32_t word)
        {
            if ((word & 0xC0E0) == 0x80C0)
            {
                return (word & 0x1E) != 0 ? 2 : 0; // C0 and C1 are overlong
            }
            if ((word & 0xC0C0F0) == 0x8080E0)
            {
                const uint32_t highest = word & 0x200F;           // the value's highest five bits
                return highest != 0 && highest != 0x200D ? 3 : 0; // overlong; a surrogate
            }
            if ((word & 0xC0C0C0F8) == 0x808080F0)
            {
                const uint32_t plane = (word & 7) << 2 | (word >> 12 & 3);
                return plane != 0 && plane <= 16 ? 4 : 0; // overlong; above U+10FFFF
            }
            return 0;
        }

        // A text's last `left` bytes, 1 to 7 and all of a text shorter than eight, as a word with zeros above them.
        static PYCO_SCRIPT_INLINE uint64_t _last_bytes(const uint8_t *at, uint32_t length, uint32_t left)
        {
            if (length >= 8)
            {
                return _read64(at + length - 8) >> (64 - 8 * left);
            }
            if (length >= 4)
            {
                return _read32(at) | _read32(at + length - 4) << (8 * (length - 4));
            }
            const uint32_t middle = length / 2;
            return static_cast<uint64_t>(at[0]) | static_cast<uint64_t>(at[middle]) << (8 * middle) | static_cast<uint64_t>(at[length - 1]) << (8 * (length - 1));
        }

        uint32_t decode_utf8(const char *bytes, uint32_t length, uint32_t *code_point)
        {
            if (length == 0)
            {
                return 0;
            }
            const uint8_t *at = reinterpret_cast<const uint8_t *>(bytes);
            if (at[0] < 0x80)
            {
                *code_point = at[0];
                return 1;
            }
            const uint32_t word = static_cast<uint32_t>(length >= 4 ? _read32(at) : _last_bytes(at, length, length));
            const uint32_t size = _sequence_size(word);
            // The lead byte's own bits, then six of each byte after it.
            const uint32_t second = word >> 8 & 0x3F;
            const uint32_t third = word >> 16 & 0x3F;
            const uint32_t fourth = word >> 24 & 0x3F;
            if (size == 2)
            {
                *code_point = (word & 0x1F) << 6 | second;
            }
            else if (size == 3)
            {
                *code_point = (word & 0xF) << 12 | second << 6 | third;
            }
            else if (size == 4)
            {
                *code_point = (word & 7) << 18 | second << 12 | third << 6 | fourth;
            }
            return size;
        }

        uint32_t valid_utf8_length(const char *bytes, uint32_t length)
        {
            constexpr uint64_t HIGH_BITS = 0x8080808080808080ull; // set in no byte of ASCII
            const uint8_t *at = reinterpret_cast<const uint8_t *>(bytes);
            uint32_t offset = 0;
            while (length - offset >= 8)
            {
                const uint64_t word = _read64(at + offset);
                if ((word & 0x80) != 0)
                {
                    const uint32_t size = _sequence_size(static_cast<uint32_t>(word));
                    if (size == 0)
                    {
                        return offset;
                    }
                    offset += size;
                    continue;
                }
                const uint64_t high = word & HIGH_BITS;
                if (high != 0)
                {
                    offset += trailing_zeros(high) / 8; // the ASCII before the first byte past it
                    continue;
                }
                offset += 8;
                while (length - offset >= 16 && ((_read64(at + offset) | _read64(at + offset + 8)) & HIGH_BITS) == 0)
                {
                    offset += 16;
                }
            }
            if (offset == length)
            {
                return length;
            }

            // The last bytes, fewer than eight, the same way out of one word.
            uint64_t word = _last_bytes(at, length, length - offset);
            for (uint64_t high = word & HIGH_BITS; high != 0; high = word & HIGH_BITS)
            {
                const uint32_t ascii = trailing_zeros(high) / 8;
                word >>= 8 * ascii;
                offset += ascii;
                const uint32_t size = _sequence_size(static_cast<uint32_t>(word));
                if (size == 0)
                {
                    return offset;
                }
                word >>= 8 * size;
                offset += size;
            }
            return length;
        }

        uint64_t spell_utf8(string_view_t text, char *out)
        {
            static const char DIGITS[] = "0123456789ABCDEF";
            uint64_t written = 0;
            uint32_t at = 0;
            while (at < text.length)
            {
                uint32_t valid = valid_utf8_length(text.data + at, text.length - at);
                if (out && valid > 0)
                {
                    memcpy(out + written, text.data + at, valid);
                }
                written += valid;
                at += valid;
                if (at < text.length)
                {
                    uint8_t byte = static_cast<uint8_t>(text.data[at]);
                    if (out)
                    {
                        out[written] = '\\';
                        out[written + 1] = 'x';
                        out[written + 2] = DIGITS[byte >> 4];
                        out[written + 3] = DIGITS[byte & 15];
                    }
                    written += 4;
                    at++;
                }
            }
            return written;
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

        // ---- 22's `strings` module ----------------------------------------------------------------------------------

        static bool _changes(char byte, bool upper)
        {
            return upper ? (byte >= 'a' && byte <= 'z') : (byte >= 'A' && byte <= 'Z');
        }

        bool changes_case(string_view_t text, bool upper)
        {
            for (uint32_t index = 0; index < text.length; index++)
            {
                if (_changes(text.data[index], upper))
                {
                    return true;
                }
            }
            return false;
        }

        void change_case(string_view_t text, bool upper, char *out)
        {
            // ASCII's letters differ from their other case by 0x20 alone; a multi-byte character's bytes are 0x80 and
            // above, so none of them is a letter here.
            for (uint32_t index = 0; index < text.length; index++)
            {
                char byte = text.data[index];
                out[index] = _changes(byte, upper) ? static_cast<char>(byte ^ 0x20) : byte;
            }
        }

        text_trap_t plan_repeat(uint64_t length, int64_t count, uint64_t limit, uint64_t *size)
        {
            if (count < 0)
            {
                return text_trap_t::negative_count;
            }
            uint64_t copies = static_cast<uint64_t>(count);
            if (length != 0 && copies > limit / length)
            {
                return text_trap_t::out_of_memory;
            }
            *size = length * copies;
            return text_trap_t::none;
        }

        // `count` copies of `piece`, each `bytes` long, at `out`: the first written, then the run doubled by copying
        // what is written, so a run costs its bytes in a few copies, never a call a piece (005/11 AQ354: a pad of a
        // million one-byte fills made a million calls).
        static void _write_copies(const char *piece, uint64_t bytes, uint64_t count, char *out)
        {
            uint64_t total = bytes * count;
            if (total == 0)
            {
                return;
            }
            memcpy(out, piece, bytes);
            for (uint64_t written = bytes; written < total;)
            {
                uint64_t next = written < total - written ? written : total - written;
                memcpy(out + written, out, next);
                written += next;
            }
        }

        void write_repeat(string_view_t text, uint64_t count, char *out)
        {
            _write_copies(text.data, text.length, count, out);
        }

        text_trap_t plan_join(const text_parts_t &parts, string_view_t separator, uint64_t limit, uint64_t *size)
        {
            // At most 2^31 parts, each and the separator under 2^31 bytes: the sum stays under 2^63.
            uint64_t total = 0;
            for (uint32_t index = 0; index < parts.count; index++)
            {
                total += parts.part(parts.holder, index).length + (index > 0 ? separator.length : 0);
            }
            if (total > limit)
            {
                return text_trap_t::out_of_memory;
            }
            *size = total;
            return text_trap_t::none;
        }

        void write_join(const text_parts_t &parts, string_view_t separator, char *out)
        {
            uint64_t at = 0;
            for (uint32_t index = 0; index < parts.count; index++)
            {
                if (index > 0 && separator.length != 0)
                {
                    memcpy(out + at, separator.data, separator.length);
                    at += separator.length;
                }
                string_view_t part = parts.part(parts.holder, index);
                if (part.length != 0)
                {
                    memcpy(out + at, part.data, part.length);
                    at += part.length;
                }
            }
        }

        text_trap_t plan_pad(string_view_t text, int64_t width, int64_t fill, uint64_t limit, text_pad_t *pad, uint64_t *size)
        {
            *pad = {};
            // The fill first (R4): a scalar value, U+0000 to U+10FFFF but the surrogates, which encode_utf8 refuses.
            pad->fill_bytes = fill >= 0 && fill <= 0x10FFFF ? encode_utf8(static_cast<uint32_t>(fill), pad->fill) : 0;
            if (pad->fill_bytes == 0)
            {
                return text_trap_t::conversion_out_of_range;
            }
            uint64_t points = count_code_points(text);
            pad->copies = width > 0 && static_cast<uint64_t>(width) > points ? static_cast<uint64_t>(width) - points : 0;
            if (text.length > limit || pad->copies > (limit - text.length) / pad->fill_bytes)
            {
                return text_trap_t::out_of_memory;
            }
            *size = text.length + pad->copies * pad->fill_bytes;
            return text_trap_t::none;
        }

        void write_pad(string_view_t text, const text_pad_t &pad, bool left, char *out)
        {
            uint64_t at = 0;
            if (!left && text.length != 0)
            {
                memcpy(out, text.data, text.length);
                at = text.length;
            }
            _write_copies(pad.fill, pad.fill_bytes, pad.copies, out + at);
            at += pad.copies * pad.fill_bytes;
            if (left && text.length != 0)
            {
                memcpy(out + at, text.data, text.length);
            }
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
            return reserve_grown(&builder->bytes, needed);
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

        bool append_escaped(string_builder_t *builder, string_view_t text)
        {
            static const char HEX[] = "0123456789abcdef";
            uint32_t count_before = builder->bytes.count;
            uint32_t plain = 0; // the start of the run of bytes written as they are
            bool done = true;
            for (uint32_t at = 0; done && at <= text.length; at++)
            {
                unsigned char byte = at < text.length ? static_cast<unsigned char>(text.data[at]) : 0;
                bool special = at < text.length && (byte < 0x20 || byte == 0x7F || byte == '\\' || byte == '"');
                if (!special && at < text.length)
                {
                    continue;
                }
                done = append(builder, {.data = text.data + plain, .length = at - plain});
                plain = at + 1;
                if (!done || at == text.length)
                {
                    break;
                }
                char escape = byte == '\\' ? '\\' : byte == '"' ? '"' : byte == '\n' ? 'n' : byte == '\t' ? 't' : byte == '\r' ? 'r' : byte == 0 ? '0' : 0;
                char written[4] = {'\\', escape, 0, 0};
                uint32_t length = 2;
                if (escape == 0)
                {
                    written[1] = 'x';
                    written[2] = HEX[byte >> 4];
                    written[3] = HEX[byte & 15];
                    length = 4;
                }
                done = append(builder, {.data = written, .length = length});
            }
            if (!done)
            {
                builder->bytes.count = count_before; // as it was
            }
            return done;
        }

        // ---- a string's methods -------------------------------------------------------------------------------------

        static bool _blank(char byte)
        {
            return byte == ' ' || byte == '\t' || byte == '\n' || byte == '\r';
        }

        void trim_range(string_view_t text, uint32_t *first, uint32_t *end)
        {
            uint32_t start = 0;
            while (start < text.length && _blank(text.data[start]))
            {
                start++;
            }
            uint32_t stop = text.length;
            while (stop > start && _blank(text.data[stop - 1]))
            {
                stop--;
            }
            *first = start == stop ? 0 : start;
            *end = start == stop ? 0 : stop;
        }

        // Crochemore and Perrin's two-way search (1991). The needle is split once, at a critical factorization, into a
        // left part and a right part. Each window of the text is compared over the right part forward, then over the
        // left part backward; a mismatch on the right moves the window past it, one on the left by the needle's period.
        // Each text byte is compared a bounded number of times, so the search is linear, and it keeps no table.

        // The needle's split: the left part's length, and how far a window moves when the left part fails. A needle
        // whose left part repeats one period on is periodic: its windows then overlap by `remembered` bytes, which a
        // window moved by the period has already matched.
        struct _factorization_t
        {
            uint32_t left_length;
            uint32_t shift;
            uint32_t remembered;
        };

        // The start of the needle's greatest suffix, ordered by the bytes or, `reversed`, by their reverse, and that
        // suffix's period. The greatest suffix so far starts at `best`; the one compared with it at `rival`, the two
        // agreeing on `matched` bytes. Agreeing for a whole period moves the rival on by it; a smaller byte in the
        // rival rules out every start up to it and stretches the period over them; a greater one makes it the best.
        static void _greatest_suffix(const uint8_t *needle, uint32_t length, bool reversed, uint32_t *start, uint32_t *period)
        {
            uint32_t best = 0;
            uint32_t rival = 1;
            uint32_t matched = 0;
            uint32_t repeat = 1;
            while (rival + matched < length)
            {
                uint8_t ours = needle[best + matched];
                uint8_t theirs = needle[rival + matched];
                if (ours == theirs)
                {
                    matched++;
                    if (matched == repeat)
                    {
                        rival += repeat;
                        matched = 0;
                    }
                }
                else if (reversed ? theirs > ours : theirs < ours)
                {
                    rival += matched + 1;
                    matched = 0;
                    repeat = rival - best;
                }
                else
                {
                    best = rival;
                    rival = best + 1;
                    matched = 0;
                    repeat = 1;
                }
            }
            *start = best;
            *period = repeat;
        }

        // The critical factorization: the later of the two greatest suffixes' starts, with its suffix's period, which
        // is the whole needle's when the left part occurs again one period on. Otherwise the needle's period is
        // longer than either part, so a window failing on the left moves by one more than the longer part and
        // remembers nothing.
        static _factorization_t _factorize(const uint8_t *needle, uint32_t length)
        {
            uint32_t forward_start = 0;
            uint32_t forward_period = 0;
            uint32_t reversed_start = 0;
            uint32_t reversed_period = 0;
            _greatest_suffix(needle, length, false, &forward_start, &forward_period);
            _greatest_suffix(needle, length, true, &reversed_start, &reversed_period);
            bool forward = forward_start >= reversed_start;
            uint32_t left_length = forward ? forward_start : reversed_start;
            uint32_t period = forward ? forward_period : reversed_period;
            // The suffix's period is at most its length, so the left part's copy one period on lies in the needle.
            if (left_length == 0 || memcmp(needle, needle + period, left_length) == 0)
            {
                return {.left_length = left_length, .shift = period, .remembered = length - period};
            }
            uint32_t right_length = length - left_length;
            uint32_t longer = left_length > right_length ? left_length : right_length;
            return {.left_length = left_length, .shift = longer + 1, .remembered = 0};
        }

        bool find_bytes(string_view_t text, string_view_t needle, uint32_t *offset)
        {
            if (needle.length == 0)
            {
                *offset = 0;
                return true;
            }
            if (needle.length > text.length)
            {
                return false;
            }
            const uint8_t *bytes = reinterpret_cast<const uint8_t *>(text.data);
            const uint8_t *sought = reinterpret_cast<const uint8_t *>(needle.data);
            uint32_t length = needle.length;
            _factorization_t split = _factorize(sought, length);
            // `known`: how many of the window's first bytes the last window already matched (periodic needles only).
            uint32_t known = 0;
            // `at` is wider than a length, so a shift past the text's last window cannot wrap.
            for (uint64_t at = 0; at <= uint64_t{text.length} - length;)
            {
                const uint8_t *window = bytes + at;
                uint32_t right = split.left_length > known ? split.left_length : known;
                while (right < length && sought[right] == window[right])
                {
                    right++;
                }
                if (right < length)
                {
                    at += right - split.left_length + 1;
                    known = 0;
                    continue;
                }
                uint32_t left = split.left_length;
                while (left > known && sought[left - 1] == window[left - 1])
                {
                    left--;
                }
                if (left <= known)
                {
                    *offset = static_cast<uint32_t>(at);
                    return true;
                }
                at += split.shift;
                known = split.remembered;
            }
            return false;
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

        void append(clipped_t *out, string_view_t text)
        {
            uint32_t room = out->capacity - out->length;
            uint32_t taken = out->cut || out->bytes == nullptr ? 0 : text.length < room ? text.length : room;
            if (taken > 0)
            {
                memcpy(out->bytes + out->length, text.data, taken);
                out->length += taken;
            }
            out->cut = out->cut || taken < text.length;
        }

        void append(clipped_t *out, const char *text)
        {
            append(out, core::text(text));
        }

        void append_unsigned(clipped_t *out, uint64_t number)
        {
            char digits[20] = {};
            uint32_t first = sizeof(digits);
            do
            {
                digits[--first] = static_cast<char>('0' + number % 10);
                number /= 10;
            } while (number > 0);
            append(out, string_view_t{.data = digits + first, .length = static_cast<uint32_t>(sizeof(digits)) - first});
        }

        void append_shown(clipped_t *out, string_view_t text)
        {
            uint32_t at = 0;
            while (at < text.length && !out->cut) // no more of it is shown
            {
                uint32_t whole = valid_utf8_length(text.data + at, text.length - at);
                uint32_t plain = 0;
                while (plain < whole && static_cast<uint8_t>(text.data[at + plain]) >= 0x20 && text.data[at + plain] != 0x7F)
                {
                    plain++;
                }
                append(out, slice(text, at, at + plain));
                at += plain;
                if (at < text.length)
                {
                    append(out, "?");
                    at++;
                }
            }
        }

        uint32_t finish(clipped_t *out)
        {
            static const char MORE[] = "...";
            constexpr uint32_t MORE_LENGTH = sizeof(MORE) - 1;
            if (out->cut && out->bytes != nullptr && out->capacity >= MORE_LENGTH)
            {
                uint32_t kept = out->capacity - MORE_LENGTH;
                kept = kept < out->length ? kept : out->length;
                while (kept > 0 && (static_cast<uint8_t>(out->bytes[kept]) & 0xC0) == 0x80)
                {
                    kept--;
                }
                memcpy(out->bytes + kept, MORE, MORE_LENGTH);
                out->length = kept + MORE_LENGTH;
            }
            return out->length;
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
            if (!copy || !reserve_grown(&interner->_texts, interner->_texts.count + 1) || !reserve(&interner->_ids, interner->_ids.count + 1))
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
