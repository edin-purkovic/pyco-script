#pragma once
// benchmarks/runner/counted_text.h - a string as the string kernels' C++ references hold one (plans/005-data 12 R3): a
// counted, heap-owned block, a header of its count, its length and its room before its bytes, as the VM's
// bytecode::string_header_t, allocated and freed where Pyco Script's is. `text += piece` grows it in place by doubling
// from 8 (core::grown_capacity) while it is its block's one holder, as the VM's append does; a string another call
// makes whole (a padding, a join, a piece `split` cuts) is a block of its own whose room is its length.

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

namespace benchmarks
{
    namespace counted_text
    {
        struct text_t
        {
            uint32_t count;
            uint32_t length;
            uint32_t capacity;
        };

        inline uint8_t *bytes(text_t *text)
        {
            return reinterpret_cast<uint8_t *>(text + 1);
        }

        inline const uint8_t *bytes(const text_t *text)
        {
            return reinterpret_cast<const uint8_t *>(text + 1);
        }

        // A block of `length` bytes and room for `capacity`, held once; null where the allocator refused.
        inline text_t *make(uint32_t length, uint32_t capacity)
        {
            auto *made = static_cast<text_t *>(malloc(sizeof(text_t) + capacity));
            if (made != nullptr)
            {
                *made = {.count = 1, .length = length, .capacity = capacity};
            }
            return made;
        }

        inline text_t *retain(text_t *text)
        {
            text->count++;
            return text;
        }

        // One holder gone: the block freed when it was the last. Null is the empty string, which no block holds.
        inline void release(text_t *text)
        {
            if (text != nullptr && --text->count == 0)
            {
                free(text);
            }
        }

        // core::grown_capacity: doubling from 8 until it holds `minimum`.
        inline uint32_t grown(uint32_t capacity, uint32_t minimum)
        {
            uint32_t room = capacity != 0 ? capacity : 8;
            while (room < minimum)
            {
                room *= 2;
            }
            return room;
        }

        // `*text += piece`, `*text` null for the empty string: a first block's room by `grown`, then grown in place,
        // the caller its one holder; false where the allocator refused, `*text` then as it was.
        inline bool append(text_t **text, const char *piece, uint32_t piece_length)
        {
            if (piece_length == 0)
            {
                return true;
            }
            uint32_t length = (*text == nullptr ? 0 : (*text)->length) + piece_length;
            if (*text == nullptr)
            {
                text_t *made = make(0, grown(0, length));
                if (made == nullptr)
                {
                    return false;
                }
                *text = made;
            }
            else if ((*text)->capacity < length)
            {
                uint32_t capacity = grown((*text)->capacity, length);
                auto *larger = static_cast<text_t *>(realloc(*text, sizeof(text_t) + capacity));
                if (larger == nullptr)
                {
                    return false;
                }
                larger->capacity = capacity;
                *text = larger;
            }
            memcpy(bytes(*text) + (*text)->length, piece, piece_length);
            (*text)->length = length;
            return true;
        }

        inline uint32_t length_of(const text_t *text)
        {
            return text == nullptr ? 0 : text->length;
        }
    } // namespace counted_text
} // namespace benchmarks
