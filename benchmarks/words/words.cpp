// benchmarks/words/words.cpp - words' C++ references (runner/benchmarks.h), of the library's design throughout (12 R3):
// - a string is a counted, heap-owned block, a header of its count, length and room before its bytes, as the VM's
//   string_header_t: the text grows in place by doubling from 8 (core::grown_capacity) while it is the one holder, and
//   each piece `split` cuts is a block of its own, its room its length, in an array of their words made once at the
//   pieces' count, which `split` counts first, as the VM does;
// - the map is a hash table of the library's map (bytecode::map_header_t): its entries in insertion order, each its
//   stored hash (the low bit set), its key's word and its value; then its index, twice the entries' room in 8-byte
//   slots, each the hash's high 32 bits above the entry's number plus 1, probed linearly from the hash's top bits; its
//   room 4, doubled when full, the index rebuilt from the old slots' high bits, reading no key. A key is the piece's
//   block, counted again, as the VM's map holds a string key. The hash is the library's (core::hash_bytes, after
//   rapidhash), written here, under a fixed seed, since where a key lies changes no result;
// - `counts[word] = (counts[word] ?? 0) + 1` is a lookup, then an insert of the key, each hashing it and probing once.
// Its integer operations can't trap: a word's number times 7 passes 2^31 only past 300 million words, whose text no
// string holds (05 R1), and a count is at most the words'. So the checked reference fails only where a block can't be
// made, where Pyco Script traps out of memory.

#include "runner/benchmarks.h"
#include "runner/counted_text.h"

#include <stdlib.h>
#include <string.h>

namespace benchmarks
{
    using counted_text::text_t;

    // ---- the library's byte hash (core::hash_bytes) ----------------------------------------------------------------

    static constexpr uint64_t _SECRET_0 = 0x2D358DCCAA6C78A5ull;
    static constexpr uint64_t _SECRET_1 = 0x8BB84B93962EACC9ull;
    static constexpr uint64_t _SECRET_2 = 0x4B33A62ED433D4A3ull;

    static void _multiply(uint64_t first, uint64_t second, uint64_t *low, uint64_t *high)
    {
#if defined(_MSC_VER)
        *low = _umul128(first, second, high);
#else
        __uint128_t product = static_cast<__uint128_t>(first) * second;
        *low = static_cast<uint64_t>(product);
        *high = static_cast<uint64_t>(product >> 64);
#endif
    }

    static uint64_t _mix(uint64_t first, uint64_t second)
    {
        uint64_t low = 0;
        uint64_t high = 0;
        _multiply(first, second, &low, &high);
        return low ^ high;
    }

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

    static uint64_t _hash_bytes(const uint8_t *at, size_t length, uint64_t seed)
    {
        seed ^= _mix(seed ^ _SECRET_0, _SECRET_1) ^ length;
        uint64_t first = 0;
        uint64_t second = 0;
        if (length <= 16)
        {
            if (length >= 4)
            {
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
            first = _read64(at + left - 16);
            second = _read64(at + left - 8);
        }
        first ^= _SECRET_1;
        second ^= seed;
        uint64_t low = 0;
        uint64_t high = 0;
        _multiply(first, second, &low, &high);
        return _mix(low ^ _SECRET_0 ^ length, high ^ _SECRET_1);
    }

    // ---- the map: string keys to int32 counts, in insertion order ---------------------------------------------------

    static constexpr uint64_t _SEED = 0x6A09E667F3BCC908ull;

    struct _entry_t
    {
        uint64_t stored;
        text_t *key;
        int32_t value;
    };

    struct _map_t
    {
        _entry_t *entries;
        uint64_t *index;
        uint32_t used;
        uint32_t capacity;
        uint32_t index_bits;
    };

    static uint32_t _index_bits(uint32_t capacity)
    {
        uint32_t bits = 1;
        while ((uint64_t{1} << bits) < 2 * uint64_t{capacity})
        {
            bits++;
        }
        return bits;
    }

    static bool _make_room(_map_t *map, uint32_t capacity)
    {
        uint32_t bits = _index_bits(capacity);
        auto *entries = static_cast<_entry_t *>(malloc(sizeof(_entry_t) * capacity));
        auto *index = static_cast<uint64_t *>(calloc(size_t{1} << bits, sizeof(uint64_t)));
        if (entries == nullptr || index == nullptr)
        {
            free(entries);
            free(index);
            return false;
        }
        if (map->entries != nullptr)
        {
            // Grown: the entries as they are, the index from the old slots' high bits.
            memcpy(entries, map->entries, sizeof(_entry_t) * map->used);
            uint64_t mask = (uint64_t{1} << bits) - 1;
            for (uint64_t at = 0; at < (uint64_t{1} << map->index_bits); at++)
            {
                if (map->index[at] == 0)
                {
                    continue;
                }
                uint64_t place = (map->index[at] >> 32) >> (32 - bits);
                while (index[place] != 0)
                {
                    place = (place + 1) & mask;
                }
                index[place] = map->index[at];
            }
            free(map->entries);
            free(map->index);
        }
        map->entries = entries;
        map->index = index;
        map->capacity = capacity;
        map->index_bits = bits;
        return true;
    }

    // The entry of `key` whose hash is `stored`, or UINT32_MAX.
    static uint32_t _find(const _map_t *map, const text_t *key, uint64_t stored)
    {
        if (map->entries == nullptr)
        {
            return UINT32_MAX;
        }
        uint64_t mask = (uint64_t{1} << map->index_bits) - 1;
        uint64_t slot = stored >> (64 - map->index_bits);
        for (;;)
        {
            uint64_t named = map->index[slot];
            if (named == 0)
            {
                return UINT32_MAX;
            }
            if ((named >> 32) == (stored >> 32))
            {
                uint32_t at = static_cast<uint32_t>(named) - 1;
                const _entry_t &entry = map->entries[at];
                if (entry.stored == stored && entry.key->length == key->length && memcmp(counted_text::bytes(entry.key), counted_text::bytes(key), key->length) == 0)
                {
                    return at;
                }
            }
            slot = (slot + 1) & mask;
        }
    }

    static uint64_t _stored(text_t *key)
    {
        return _hash_bytes(counted_text::bytes(key), key->length, _SEED) | 1;
    }

    // The value at `key`, or none: false.
    static bool _lookup(const _map_t *map, text_t *key, int32_t *value)
    {
        uint32_t at = _find(map, key, _stored(key));
        if (at == UINT32_MAX)
        {
            return false;
        }
        *value = map->entries[at].value;
        return true;
    }

    // The value at `key` set: in its place when present, else appended, the room doubled when full; false where the
    // allocator refused.
    static bool _insert(_map_t *map, text_t *key, int32_t value)
    {
        uint64_t stored = _stored(key);
        uint32_t at = _find(map, key, stored);
        if (at != UINT32_MAX)
        {
            map->entries[at].value = value;
            return true;
        }
        if (map->used == map->capacity && !_make_room(map, map->capacity == 0 ? 4 : map->capacity * 2))
        {
            return false;
        }
        at = map->used++;
        counted_text::retain(key);
        map->entries[at] = {.stored = stored, .key = key, .value = value};
        uint64_t mask = (uint64_t{1} << map->index_bits) - 1;
        uint64_t slot = stored >> (64 - map->index_bits);
        while (map->index[slot] != 0)
        {
            slot = (slot + 1) & mask;
        }
        map->index[slot] = (stored & 0xFFFFFFFF00000000ull) | (uint64_t{at} + 1);
        return true;
    }

    static const char *const _SYLLABLES[11] = {"ka", "lo", "mi", "nu", "pe", "ra", "si", "to", "ve", "xa", "zo"};

    static BENCHMARK_NOINLINE bool _words(int32_t n, uint32_t *result)
    {
        text_t *text = nullptr;
        bool made = true;
        for (int32_t index = 0; index < n && made; index++)
        {
            made = (index == 0 || counted_text::append(&text, " ", 1)) && counted_text::append(&text, _SYLLABLES[index * 7 % 11], 2) && counted_text::append(&text, _SYLLABLES[index * 3 % 11 * (index % 5) % 11], 2);
        }
        const uint8_t *whole = text == nullptr ? nullptr : counted_text::bytes(text);
        uint32_t length = text == nullptr ? 0 : text->length;
        // `split(" ")`: the pieces counted, then each cut into a block of its own; the empty piece is the empty word.
        uint32_t pieces = 1;
        for (uint32_t at = 0; at < length; at++)
        {
            pieces += whole[at] == ' ' ? 1 : 0;
        }
        auto *words = made ? static_cast<text_t **>(malloc(sizeof(text_t *) * pieces)) : nullptr;
        uint32_t cut = 0;
        for (uint32_t at = 0; words != nullptr && cut < pieces; cut++)
        {
            uint32_t found = at;
            while (found < length && whole[found] != ' ')
            {
                found++;
            }
            words[cut] = counted_text::make(found - at, found - at);
            if (words[cut] == nullptr)
            {
                break;
            }
            memcpy(counted_text::bytes(words[cut]), whole + at, found - at);
            at = found + 1;
        }
        _map_t counts = {.entries = nullptr, .index = nullptr, .used = 0, .capacity = 0, .index_bits = 0};
        made = words != nullptr && cut == pieces;
        for (uint32_t at = 0; made && at < pieces; at++)
        {
            int32_t count = 0;
            if (!_lookup(&counts, words[at], &count))
            {
                count = 0;
            }
            made = _insert(&counts, words[at], count + 1);
        }
        uint32_t h = 2166136261u;
        for (uint32_t at = 0; made && at < counts.used; at++)
        {
            const _entry_t &entry = counts.entries[at];
            h = (h ^ entry.key->length) * 16777619u;
            for (uint32_t offset = 0; offset < entry.key->length; offset++)
            {
                h = (h ^ counted_text::bytes(entry.key)[offset]) * 16777619u;
            }
            h = (h ^ static_cast<uint32_t>(entry.value)) * 16777619u;
        }
        for (uint32_t at = 0; at < counts.used; at++)
        {
            counted_text::release(counts.entries[at].key);
        }
        free(counts.entries);
        free(counts.index);
        for (uint32_t at = 0; words != nullptr && at < cut; at++)
        {
            counted_text::release(words[at]);
        }
        free(words);
        counted_text::release(text);
        *result = h;
        return made;
    }

    uint64_t words(const int32_t *arguments)
    {
        uint32_t value = 0;
        return _words(arguments[0], &value) ? value : UINT64_MAX;
    }

    bool words_checked(const int32_t *arguments, uint64_t *result)
    {
        uint32_t value = 0;
        bool made = _words(arguments[0], &value);
        *result = value;
        return made;
    }
} // namespace benchmarks
