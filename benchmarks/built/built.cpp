// benchmarks/built/built.cpp - built's C++ references (runner/benchmarks.h), each string a counted block
// (runner/counted_text.h) made and released where Pyco Script's is (12 R3):
// - an interpolation appends each piece's text form to the literal before it, so its first piece makes a block whose
//   room is doubled from 8, as the VM's `text` row appends; digits are written by a loop, never `snprintf`;
// - `pad_left` makes a block of exactly the padded length, or holds the text again when it is already that long;
// - the array literal is a block of three words, each string held again, as the VM's array holds a string;
// - `join` makes a block of exactly the parts' and separators' length;
// - `parse_int` reads the digits by a loop, holding the value to int32's range as the VM's does, never `strtol`.
// The checked reference holds `index * 37` to int32's range, the one operation of the program's that could pass it.

#include "runner/benchmarks.h"
#include "runner/counted_text.h"

#include <stdlib.h>
#include <string.h>

namespace benchmarks
{
    using counted_text::text_t;

    // `value`'s digits in `base` (10 or 16, lower case), at least `width` of them with zeros before; `value` >= 0.
    static uint32_t _digits(int32_t value, uint32_t base, uint32_t width, char *out)
    {
        char reversed[16];
        uint32_t count = 0;
        uint32_t left = static_cast<uint32_t>(value);
        do
        {
            uint32_t digit = left % base;
            reversed[count++] = static_cast<char>(digit < 10 ? '0' + digit : 'a' + digit - 10);
            left /= base;
        } while (left != 0);
        while (count < width)
        {
            reversed[count++] = '0';
        }
        for (uint32_t at = 0; at < count; at++)
        {
            out[at] = reversed[count - 1 - at];
        }
        return count;
    }

    // An interpolation of `prefix` then `value`'s digits: the prefix's block made by its append, the digits appended.
    static text_t *_interpolated(const char *prefix, uint32_t prefix_length, int32_t value, uint32_t base, uint32_t width)
    {
        text_t *made = nullptr;
        char digits[16];
        uint32_t count = _digits(value, base, width, digits);
        if (!counted_text::append(&made, prefix, prefix_length) || !counted_text::append(&made, digits, count))
        {
            counted_text::release(made);
            return nullptr;
        }
        return made;
    }

    // strings.pad_left(text, width, '0') on ASCII text, whose characters are its bytes.
    static text_t *_pad_left(text_t *text, uint32_t width)
    {
        uint32_t length = counted_text::length_of(text);
        if (length >= width)
        {
            return counted_text::retain(text);
        }
        text_t *made = counted_text::make(width, width);
        if (made == nullptr)
        {
            return nullptr;
        }
        memset(counted_text::bytes(made), '0', width - length);
        memcpy(counted_text::bytes(made) + (width - length), counted_text::bytes(text), length);
        return made;
    }

    // strings.join(parts, separator) of `count` parts and a one-byte separator.
    static text_t *_join(text_t *const *parts, uint32_t count, char separator)
    {
        uint32_t length = count > 0 ? count - 1 : 0;
        for (uint32_t at = 0; at < count; at++)
        {
            length += counted_text::length_of(parts[at]);
        }
        text_t *made = counted_text::make(length, length);
        if (made == nullptr)
        {
            return nullptr;
        }
        uint8_t *out = counted_text::bytes(made);
        for (uint32_t at = 0; at < count; at++)
        {
            if (at > 0)
            {
                *out++ = static_cast<uint8_t>(separator);
            }
            memcpy(out, counted_text::bytes(parts[at]), counted_text::length_of(parts[at]));
            out += counted_text::length_of(parts[at]);
        }
        return made;
    }

    // strings.parse_int[int](text): an optional sign, then one or more ASCII digits; false for anything else or a
    // value past int32.
    static bool _parse_int(const text_t *text, int32_t *value)
    {
        const uint8_t *at = counted_text::bytes(text);
        uint32_t length = counted_text::length_of(text);
        uint32_t offset = 0;
        bool negative = length > 0 && at[0] == '-';
        offset += length > 0 && (at[0] == '-' || at[0] == '+') ? 1 : 0;
        if (offset == length)
        {
            return false;
        }
        int64_t read = 0;
        for (; offset < length; offset++)
        {
            if (at[offset] < '0' || at[offset] > '9')
            {
                return false;
            }
            read = read * 10 + (at[offset] - '0');
            if (read > int64_t{INT32_MAX} + 1)
            {
                return false;
            }
        }
        read = negative ? -read : read;
        if (read > INT32_MAX)
        {
            return false;
        }
        *value = static_cast<int32_t>(read);
        return true;
    }

    static BENCHMARK_NOINLINE bool _built(int32_t n, bool checked, uint32_t *result)
    {
        uint32_t h = 2166136261u;
        for (int32_t index = 0; index < n; index++)
        {
            int32_t product = 0;
            if (checked && !mul_checked(index, 37, &product))
            {
                return false;
            }
            int32_t score = (checked ? product : index * 37) % 100000;
            text_t *label = _interpolated("p", 1, index % 1000, 10, 4);
            text_t *hex = _interpolated("", 0, score, 16, 0);
            text_t *decimal = _interpolated("", 0, score, 10, 0);
            text_t *padded = decimal != nullptr ? _pad_left(decimal, 6) : nullptr;
            counted_text::release(decimal);
            text_t *parts[3] = {label, hex, padded};
            auto *array = static_cast<text_t **>(malloc(32 + sizeof(parts)));
            text_t *line = nullptr;
            int32_t read = -1;
            bool made = label != nullptr && hex != nullptr && padded != nullptr && array != nullptr;
            if (made)
            {
                for (uint32_t at = 0; at < 3; at++)
                {
                    array[at] = counted_text::retain(parts[at]);
                }
                line = _join(array, 3, '|');
                made = line != nullptr;
                for (uint32_t at = 0; at < 3; at++)
                {
                    counted_text::release(array[at]);
                }
                if (made && !_parse_int(padded, &read))
                {
                    read = -1;
                }
            }
            free(array);
            if (made)
            {
                h = (h ^ line->length) * 16777619u;
                h = (h ^ static_cast<uint32_t>(read)) * 16777619u;
            }
            counted_text::release(line);
            counted_text::release(padded);
            counted_text::release(hex);
            counted_text::release(label);
            if (!made)
            {
                return false;
            }
        }
        *result = h;
        return true;
    }

    uint64_t built(const int32_t *arguments)
    {
        uint32_t value = 0;
        return _built(arguments[0], false, &value) ? value : UINT64_MAX;
    }

    bool built_checked(const int32_t *arguments, uint64_t *result)
    {
        uint32_t value = 0;
        bool made = _built(arguments[0], true, &value);
        *result = value;
        return made;
    }
} // namespace benchmarks
