// bytecode/maps.cpp - a map key's hash and equality (plans/005-data 07 R3, AQ243), one walk every engine calls: the
// loader building the program's maps, the VM and the bytecode evaluator, so no two disagree on where a key lies.

#include "bytecode.h"

#include <string.h>

namespace pyco_script
{
    namespace bytecode
    {
        // A scalar's bits as they lie in memory, its size's bytes zero-extended: one fact for equal keys, which hold
        // no float (E0904), so equal values have equal bits.
        static uint64_t _scalar_bits(uint32_t type, const uint8_t *at)
        {
            uint64_t size = scalar_layout(static_cast<type_t>(type)).size;
            uint64_t bits = 0;
            memcpy(&bits, at, static_cast<size_t>(size));
            return bits;
        }

        // A string's header from its word: an address, or, `indexed`, the block's string index plus 1 (map_keys_t).
        static const string_header_t *_text_of(const map_keys_t &keys, const uint8_t *at)
        {
            uint64_t word = 0;
            memcpy(&word, at, sizeof(word));
            if (keys.indexed)
            {
                return word == 0 ? nullptr : string(keys.program, static_cast<uint32_t>(word - 1));
            }
            return reinterpret_cast<const string_header_t *>(static_cast<uintptr_t>(word));
        }

        // A string's bytes and length from its word, the empty string's word 0.
        static core::view_t<const uint8_t> _text_view(const map_keys_t &keys, const uint8_t *at)
        {
            const string_header_t *header = _text_of(keys, at);
            if (header == nullptr)
            {
                return {.data = nullptr, .count = 0};
            }
            return {.data = reinterpret_cast<const uint8_t *>(header + 1), .count = header->length};
        }

        // A key's parts in order, each a scalar's bits or a string's bytes (R3's kinds: integers, `bool`, strings,
        // enums with or without payloads, and structs of them), handed to `visit` one at a time on a stack of the
        // records open, their next field and their bytes, at most RECORD_DEPTH_MAXIMUM + 1 deep, never allocated.
        struct _part_t
        {
            bool text;
            uint64_t bits;
            core::view_t<const uint8_t> bytes;
            bool ranked; // an indexed string's, its hash under seed 0 in `bits` and its rank in `rank`
            uint32_t rank;
            bool hashed; // an indexed string's with no ranks, its hash under seed 0 in `bits` and its bytes
        };

        // A string word's part: indexed with the strings ranked, its hash and rank looked up, its bytes never read.
        static _part_t _text_part(const map_keys_t &keys, const uint8_t *at)
        {
            if (keys.indexed && keys.string_ranks != nullptr)
            {
                uint64_t word = 0;
                memcpy(&word, at, sizeof(word));
                return {.text = true, .bits = keys.string_hashes[word], .bytes = {.data = nullptr, .count = 0}, .ranked = true, .rank = keys.string_ranks[word], .hashed = false};
            }
            if (keys.indexed && keys.string_hashes != nullptr)
            {
                uint64_t word = 0;
                memcpy(&word, at, sizeof(word));
                return {.text = true, .bits = keys.string_hashes[word], .bytes = _text_view(keys, at), .ranked = false, .rank = 0, .hashed = true};
            }
            return {.text = true, .bits = 0, .bytes = _text_view(keys, at), .ranked = false, .rank = 0, .hashed = false};
        }

        struct _open_t
        {
            const uint8_t *at;
            uint32_t record;
            uint32_t next;
        };

        // The next part of the walk at `walk` (`depth` its entries), or false when the walk is done. A top-level
        // scalar is a walk of one part with no record.
        static uint64_t _field_offset(const map_keys_t &keys, const record_t &row, uint32_t field)
        {
            return keys.wide != nullptr ? keys.wide[row.first + field] : keys.narrow[row.first + field];
        }

        // COUNTED adds each turn to `visits` (map_key_size), and any other walk leaves it null and unread.
        template <bool COUNTED = false>
        static bool _next_part(const map_keys_t &keys, _open_t *walk, uint32_t *depth, _part_t *part, uint64_t *visits = nullptr)
        {
            const program_t *program = keys.program;
            while (*depth > 0)
            {
                if constexpr (COUNTED)
                {
                    (*visits)++;
                }
                _open_t &top = walk[*depth - 1];
                record_t row = record(program, top.record);
                if (row.kind == record_kind_t::string)
                {
                    *part = _text_part(keys, top.at);
                    (*depth)--;
                    return true;
                }
                if (row.kind == record_kind_t::enumeration && top.next == 0)
                {
                    // Its tag, a part, then its case's payload alone: the other cases' bytes are zero but never read.
                    uint32_t tag = 0;
                    memcpy(&tag, top.at, sizeof(tag));
                    PYCO_SCRIPT_ASSERT(tag < row.fields.count, "an enum's tag one of its cases");
                    top.next = 1;
                    *part = {.text = false, .bits = tag, .bytes = {.data = nullptr, .count = 0}, .ranked = false, .rank = 0, .hashed = false};
                    uint32_t payload = row.fields.data[tag];
                    if (payload >= RECORD_BASE)
                    {
                        PYCO_SCRIPT_ASSERT(*depth < RECORD_DEPTH_MAXIMUM + 1, "a key's walk within its nesting");
                        walk[(*depth)++] = {.at = top.at + _field_offset(keys, row, tag), .record = payload - RECORD_BASE, .next = 0};
                    }
                    return true;
                }
                if (row.kind == record_kind_t::enumeration || top.next == row.fields.count)
                {
                    (*depth)--;
                    continue;
                }
                // A key's record left is the fields shape's, a struct's or an int vector's (the verifier's `hashable`
                // names them), never a kind fallen through (AQ295).
                PYCO_SCRIPT_ASSERT(record_shape(row.kind) == record_shape_t::fields, "a key's struct or vector");
                uint32_t field = top.next++;
                uint32_t type = row.fields.data[field];
                const uint8_t *at = top.at + _field_offset(keys, row, field);
                if (type < TYPE_COUNT)
                {
                    *part = {.text = false, .bits = _scalar_bits(type, at), .bytes = {.data = nullptr, .count = 0}, .ranked = false, .rank = 0, .hashed = false};
                    return true;
                }
                PYCO_SCRIPT_ASSERT(*depth < RECORD_DEPTH_MAXIMUM + 1, "a key's walk within its nesting");
                walk[(*depth)++] = {.at = at, .record = type - RECORD_BASE, .next = 0};
            }
            return false;
        }

        static uint64_t _part_hash(const _part_t &part, uint64_t seed)
        {
            if (part.ranked || part.hashed)
            {
                PYCO_SCRIPT_ASSERT(seed == 0, "the ranked strings' hashes are seed 0's, the program's maps'");
                return part.bits;
            }
            return part.text ? core::hash_bytes(part.bytes.data, part.bytes.count, seed) : core::mix64(part.bits ^ seed);
        }

        map_keys_t map_keys_of(const verified_program_t *verified)
        {
            return {.program = program(verified), .wide = nullptr, .narrow = verified->_offsets, .indexed = false, .string_hashes = nullptr, .string_ranks = nullptr};
        }

        // The strings' sort for `map_rank_strings`, in two steps (AQ247): the words by hash and length, reading no
        // byte; then each run of one hash and one length by its bytes on its own, `bytes` set.
        struct _string_sort_t
        {
            const program_t *program;
            const uint64_t *hashes;
            bool bytes;
        };

        static core::view_t<const uint8_t> _word_text(const program_t *program, uint32_t word)
        {
            if (word == 0)
            {
                return {.data = nullptr, .count = 0};
            }
            const string_header_t *header = string(program, word - 1);
            return {.data = reinterpret_cast<const uint8_t *>(header + 1), .count = header->length};
        }

        static int32_t _string_order(const _string_sort_t &sort, uint32_t left, uint32_t right)
        {
            core::view_t<const uint8_t> one = _word_text(sort.program, left);
            core::view_t<const uint8_t> other = _word_text(sort.program, right);
            if (!sort.bytes)
            {
                if (sort.hashes[left] != sort.hashes[right])
                {
                    return sort.hashes[left] < sort.hashes[right] ? -1 : 1;
                }
                return one.count < other.count ? -1 : one.count > other.count ? 1 : 0;
            }
            int compared = one.count > 0 ? memcmp(one.data, other.data, one.count) : 0;
            return compared < 0 ? -1 : compared > 0 ? 1 : 0;
        }

        static void _sift_strings(const _string_sort_t &sort, uint32_t *order, uint32_t root, uint32_t count)
        {
            for (;;)
            {
                uint64_t child = 2 * uint64_t{root} + 1;
                if (child >= count)
                {
                    return;
                }
                if (child + 1 < count && _string_order(sort, order[child], order[child + 1]) < 0)
                {
                    child++;
                }
                if (_string_order(sort, order[root], order[child]) >= 0)
                {
                    return;
                }
                uint32_t swapped = order[root];
                order[root] = order[child];
                order[child] = swapped;
                root = static_cast<uint32_t>(child);
            }
        }

        // A heap's sort of `count` words from `order`, in place.
        static void _sort_strings(const _string_sort_t &sort, uint32_t *order, uint32_t count)
        {
            for (uint32_t root = count / 2; root > 0; root--)
            {
                _sift_strings(sort, order, root - 1, count);
            }
            for (uint32_t left = count; left > 1; left--)
            {
                uint32_t largest = order[0];
                order[0] = order[left - 1];
                order[left - 1] = largest;
                _sift_strings(sort, order, 0, left - 1);
            }
        }

        void map_rank_strings(const program_t *program, uint64_t *hashes, uint32_t *ranks, uint32_t *order)
        {
            uint32_t count = string_count(program) + 1;
            for (uint32_t word = 0; word < count; word++)
            {
                core::view_t<const uint8_t> text = _word_text(program, word);
                hashes[word] = core::hash_bytes(text.data, text.count, 0);
                order[word] = word;
            }
            // By hash and length, then each run of one hash and one length by its bytes: a run of r strings of L bytes
            // costs its own sort's r log r comparisons of L bytes, and r times L is those strings' bytes in the pool.
            _string_sort_t sort = {.program = program, .hashes = hashes, .bytes = false};
            _sort_strings(sort, order, count);
            _string_sort_t by_bytes = {.program = program, .hashes = hashes, .bytes = true};
            uint32_t rank = 0;
            for (uint32_t run = 0; run < count;)
            {
                uint32_t end = run + 1;
                while (end < count && _string_order(sort, order[run], order[end]) == 0)
                {
                    end++;
                }
                _sort_strings(by_bytes, order + run, end - run);
                for (uint32_t at = run; at < end; at++)
                {
                    rank += at > 0 && (at == run || _string_order(by_bytes, order[at - 1], order[at]) != 0) ? 1 : 0;
                    ranks[order[at]] = rank;
                }
                run = end;
            }
        }

        uint64_t map_hash(const verified_program_t *verified, uint32_t type, const uint8_t *key, uint64_t seed)
        {
            return map_hash(map_keys_of(verified), type, key, seed);
        }

        uint64_t map_hash(const map_keys_t &keys, uint32_t type, const uint8_t *key, uint64_t seed)
        {
            if (type < TYPE_COUNT)
            {
                return core::mix64(_scalar_bits(type, key) ^ seed);
            }
            uint32_t record = type - RECORD_BASE;
            if (bytecode::record(keys.program, record).kind == record_kind_t::string)
            {
                return _part_hash(_text_part(keys, key), seed);
            }
            // AQ243's keyed chain: every product's operand holds the running hash, which holds the seed, so no key's
            // bits alone are a multiply's operand.
            _open_t walk[RECORD_DEPTH_MAXIMUM + 1];
            uint32_t depth = 0;
            walk[depth++] = {.at = key, .record = record, .next = 0};
            uint64_t hash = core::mix64(seed ^ MAP_CHAIN);
            _part_t part = {};
            while (_next_part(keys, walk, &depth, &part))
            {
                hash = core::mix64(hash ^ _part_hash(part, seed));
            }
            return hash;
        }

        // Two parts' order: a scalar's bits as unsigned, before any string; two ranked strings' by their ranks (AQ247);
        // two hashed ones' by their hashes first; another string's by its length, then its bytes.
        static int32_t _part_order(const _part_t &one, const _part_t &other)
        {
            if (one.text != other.text)
            {
                return one.text ? 1 : -1;
            }
            if (!one.text)
            {
                return one.bits < other.bits ? -1 : one.bits > other.bits ? 1 : 0;
            }
            if (one.ranked && other.ranked)
            {
                return one.rank < other.rank ? -1 : one.rank > other.rank ? 1 : 0;
            }
            // The ranks' order, unranked (04 R3 (b)): by hash, then length, then bytes, as `map_rank_strings` ranks.
            if (one.hashed && other.hashed && one.bits != other.bits)
            {
                return one.bits < other.bits ? -1 : 1;
            }
            if (one.bytes.count != other.bytes.count)
            {
                return one.bytes.count < other.bytes.count ? -1 : 1;
            }
            int compared = one.bytes.count > 0 ? memcmp(one.bytes.data, other.bytes.data, one.bytes.count) : 0;
            return compared < 0 ? -1 : compared > 0 ? 1 : 0;
        }

        int32_t map_keys_order(const verified_program_t *verified, uint32_t type, const uint8_t *left, const uint8_t *right)
        {
            return map_keys_order(map_keys_of(verified), type, left, right);
        }

        int32_t map_keys_order(const map_keys_t &keys, uint32_t type, const uint8_t *left, const uint8_t *right)
        {
            if (type < TYPE_COUNT)
            {
                uint64_t one = _scalar_bits(type, left);
                uint64_t other = _scalar_bits(type, right);
                return one < other ? -1 : one > other ? 1 : 0;
            }
            _open_t walks[2][RECORD_DEPTH_MAXIMUM + 1];
            uint32_t depths[2] = {1, 1};
            walks[0][0] = {.at = left, .record = type - RECORD_BASE, .next = 0};
            walks[1][0] = {.at = right, .record = type - RECORD_BASE, .next = 0};
            for (;;)
            {
                _part_t one = {};
                _part_t other = {};
                bool more = _next_part(keys, walks[0], &depths[0], &one);
                bool more_other = _next_part(keys, walks[1], &depths[1], &other);
                if (!more || !more_other)
                {
                    // Two enums' cases of other payloads differ at their tags first, so a walk ends early only past
                    // them; the shorter first.
                    return more == more_other ? 0 : more ? 1 : -1;
                }
                int32_t order = _part_order(one, other);
                if (order != 0)
                {
                    return order;
                }
            }
        }

        bool map_keys_equal(const verified_program_t *verified, uint32_t type, const uint8_t *left, const uint8_t *right)
        {
            return map_keys_order(verified, type, left, right) == 0;
        }

        map_key_size_t map_key_size(const verified_program_t *verified, uint32_t type, const uint8_t *key)
        {
            if (type < TYPE_COUNT)
            {
                return {.bytes = 8, .visits = 0};
            }
            map_keys_t keys = map_keys_of(verified);
            if (bytecode::record(keys.program, type - RECORD_BASE).kind == record_kind_t::string)
            {
                return {.bytes = _text_view(keys, key).count, .visits = 0};
            }
            _open_t walk[RECORD_DEPTH_MAXIMUM + 1];
            uint32_t depth = 0;
            walk[depth++] = {.at = key, .record = type - RECORD_BASE, .next = 0};
            map_key_size_t size = {.bytes = 0, .visits = 0};
            _part_t part = {};
            while (_next_part<true>(keys, walk, &depth, &part, &size.visits))
            {
                size.bytes += part.text ? part.bytes.count : 8;
            }
            return size;
        }

        void map_entry_layout(const verified_program_t *verified, uint32_t key, uint32_t value, uint32_t *entry_bytes, uint32_t *value_offset)
        {
            layout_t key_layout = key < TYPE_COUNT ? scalar_layout(static_cast<type_t>(key)) : record_layout(verified, key - RECORD_BASE);
            layout_t value_layout = value < TYPE_COUNT ? scalar_layout(static_cast<type_t>(value)) : record_layout(verified, value - RECORD_BASE);
            uint64_t entry = 0;
            uint64_t offset = 0;
            map_entry_layout_of(key_layout, value_layout, &entry, &offset);
            *value_offset = static_cast<uint32_t>(offset);
            *entry_bytes = static_cast<uint32_t>(entry);
        }
        bool map_block_holds(const verified_program_t *verified, const map_header_t *header)
        {
            if (header->length > header->used || header->used > header->capacity || header->index_bits != map_index_bits(header->capacity) || (header->reserved[0] | header->reserved[1] | header->reserved[2]) != 0)
            {
                return false;
            }
            uint32_t entry_bytes = 0;
            uint32_t value_offset = 0;
            map_entry_layout(verified, header->key, header->value, &entry_bytes, &value_offset);
            if (entry_bytes != header->entry_bytes || value_offset != header->value_offset)
            {
                return false;
            }
            const uint8_t *entries = reinterpret_cast<const uint8_t *>(header + 1);
            const uint64_t *index = reinterpret_cast<const uint64_t *>(entries + uint64_t{header->capacity} * header->entry_bytes);
            uint64_t slots = uint64_t{1} << header->index_bits;
            uint64_t mask = slots - 1;
            // Each slot names an entry it used, with that entry's hash's high bits.
            uint64_t named = 0;
            for (uint64_t slot = 0; slot < slots; slot++)
            {
                if (index[slot] == 0)
                {
                    continue;
                }
                uint64_t at = (index[slot] & 0xFFFFFFFFull) - 1;
                if (at >= header->used)
                {
                    return false;
                }
                uint64_t stored = 0;
                memcpy(&stored, entries + at * header->entry_bytes, sizeof(stored));
                if (stored != MAP_DEAD && (stored >> 32) != (index[slot] >> 32))
                {
                    return false;
                }
                named++;
            }
            // Each entry dead and zero, or live with its key's hash, reached from its home by its own slot alone.
            uint32_t live = 0;
            for (uint32_t at = 0; at < header->used; at++)
            {
                const uint8_t *entry = entries + uint64_t{at} * header->entry_bytes;
                uint64_t stored = 0;
                memcpy(&stored, entry, sizeof(stored));
                if (stored == MAP_DEAD)
                {
                    for (uint32_t byte = 0; byte < header->entry_bytes; byte++)
                    {
                        if (entry[byte] != 0)
                        {
                            return false;
                        }
                    }
                    continue;
                }
                live++;
                if ((stored & 1) == 0 || stored != (map_hash(verified, header->key, entry + MAP_KEY_OFFSET, header->seed) | 1))
                {
                    return false;
                }
                uint64_t slot = stored >> (64 - header->index_bits);
                uint64_t probes = 0;
                while (index[slot] != (stored & 0xFFFFFFFF00000000ull) + at + 1)
                {
                    if (index[slot] == 0 || ++probes > slots)
                    {
                        return false;
                    }
                    slot = (slot + 1) & mask;
                }
            }
            // Its room past what it used is zero.
            for (uint64_t byte = uint64_t{header->used} * header->entry_bytes; byte < uint64_t{header->capacity} * header->entry_bytes; byte++)
            {
                if (entries[byte] != 0)
                {
                    return false;
                }
            }
            return live == header->length && named <= header->used;
        }
    } // namespace bytecode
} // namespace pyco_script
