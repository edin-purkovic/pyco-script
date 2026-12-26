#pragma once
// core/containers.h - the containers Pyco Script's own code is built on: views, growable arrays, a hash map and a pool
// with generational handles. internal.h includes this file at its end, after the allocation functions and
// PYCO_SCRIPT_ASSERT it uses; include internal.h, not this.
//
// Every container is usable after `= {}`, allocates through the `const allocator_t *allocator` it holds (null is the
// heap), and frees through the same one, so no call takes an allocator. Elements, keys and values are trivially
// copyable: containers move them with memcpy and memmove, and never construct or destroy them. Counts are uint32_t.
// An operation the allocator refuses returns false (or a null handle) and changes nothing.

#include <string.h>

// The build's setting (cmake/pyco_script_flags.cmake): one value for every source of a program, since it is part of an
// array's and a hash map's layout. Every line it adds is inside `#if PYCO_SCRIPT_MOVED_BELOW`, so a build without it
// reads the containers as they are.
#if !defined(PYCO_SCRIPT_MOVED_BELOW)
#error "PYCO_SCRIPT_MOVED_BELOW must be defined by the build (cmake/pyco_script_flags.cmake)"
#endif

namespace pyco_script
{
    namespace core
    {
        // ---- growth -------------------------------------------------------------------------------------------------

        // The largest count any container holds.
        constexpr uint32_t CONTAINER_MAXIMUM_COUNT = UINT32_MAX;
        // An array's capacity on its first growth.
        constexpr uint32_t ARRAY_FIRST_CAPACITY = 8;

        // The capacity a container of `capacity` grows to so that it holds `minimum`: doubling from
        // ARRAY_FIRST_CAPACITY, up to CONTAINER_MAXIMUM_COUNT, and never less than `minimum`. 0 when `minimum` is more
        // than any container holds.
        constexpr uint32_t grown_capacity(uint32_t capacity, uint64_t minimum)
        {
            if (minimum > CONTAINER_MAXIMUM_COUNT)
            {
                return 0;
            }
            uint64_t grown = capacity ? capacity : ARRAY_FIRST_CAPACITY;
            while (grown < minimum)
            {
                grown *= 2;
            }
            return grown > CONTAINER_MAXIMUM_COUNT ? CONTAINER_MAXIMUM_COUNT : static_cast<uint32_t>(grown);
        }

#if PYCO_SCRIPT_MOVED_BELOW
        // An array's or a hash map's storage with room for fewer elements than this moves at every growth of its count
        // past the room `reserve` or `reserve_grown` was asked for, not only when it is full: the sanitize preset's
        // setting (CMakePresets.json), 0 in every other build. So a reference held across a growth is the address
        // sanitizer's on every program that takes that path, not only on the one whose count stands at a capacity
        // (AQ561, AQ565). By the room, not the count: a long array cleared and filled again would move all its room
        // at each element. A move is a reallocation to the block's own size, which nothing else asks for, so whoever
        // counts allocations tells one apart: a constant's run is charged nothing for it, and the tracking allocator
        // neither numbers nor refuses it unless asked (`counts_moves`).
        constexpr uint32_t MOVED_BELOW = PYCO_SCRIPT_MOVED_BELOW;
#endif

        // A script array's room for `room` elements, the one rule the VM and the tests' evaluator both call (005's N11,
        // plans/005-data 06 R5, plans/006-abstraction 04 AQ483, AQ485), from its present room: a push's, an insert's or
        // a copy's doubling from 4 until it holds `room`; or, `reserving`, the room asked, or twice the present room
        // when that is more, never past `most` (the most an array holds of its element, by its length's and its bytes'
        // bounds), so a first reserve takes exactly its count and a series of reserves each a little more is amortized
        // as a push's growth is. `room` is at most `most`'s length bound, which the caller holds first.
        inline uint64_t array_room(uint64_t present, uint64_t room, uint64_t most, bool reserving)
        {
            if (reserving)
            {
                uint64_t doubled = present * 2 > most ? most : present * 2;
                return doubled > room ? doubled : room;
            }
            uint64_t grown = present < 4 ? 4 : present;
            while (grown < room)
            {
                // A room past an array's bound is its caller's refusal before any growth is reckoned, so a refusal put
                // back fails here at once, not at a case's time limit (AQ223).
                PYCO_SCRIPT_ASSERT(grown < (uint64_t{1} << 32), "a storage's room within an array's bound, refused by its caller first (AQ223)");
                grown *= 2;
            }
            return grown;
        }

        // `count` elements of `element_size` bytes, in bytes, or false when that does not fit a size_t (it can, on a
        // 32-bit host).
        constexpr bool byte_size(uint64_t count, size_t element_size, size_t *bytes)
        {
            if (element_size && count > SIZE_MAX / element_size)
            {
                return false;
            }
            *bytes = static_cast<size_t>(count) * element_size;
            return true;
        }

        // ---- views --------------------------------------------------------------------------------------------------

        // Elements someone else owns: what a function takes when it only reads or writes them. A view never owns its
        // elements and never allocates. `view_t<const T>` reads.
        template <typename T>
        struct view_t
        {
            T *data;
            uint32_t count;
        };

        template <typename T>
        T &at(view_t<T> elements, uint32_t index)
        {
            PYCO_SCRIPT_ASSERT(index < elements.count, "an index inside the view");
            return elements.data[index];
        }

        // ---- arrays -------------------------------------------------------------------------------------------------

        // A growable array. `data` and `count` are read directly, which is the fast path; `at` is the checked one.
        template <typename T>
        struct array_t
        {
            const allocator_t *allocator; // 0 = the heap
            T *data;
            uint32_t count;
            uint32_t capacity;
#if PYCO_SCRIPT_MOVED_BELOW
            uint32_t _reserved; // the elements room was asked for, which move nothing until there are more
#endif
        };

#if PYCO_SCRIPT_MOVED_BELOW
        // In this build the room past both an array's count and what room was asked for is poisoned (AQ592): the
        // library reads `data[index]` itself on most of its paths, and a word past the count lies in the array's own
        // block, so no sanitizer sees a read of it otherwise. Room that was asked for stays open, since whoever asked
        // writes there before it sets the count. A count made less leaves what it held open until the next growth or
        // move: less is seen there, and nothing sound is stopped on.
        template <typename T>
        void _close_room(array_t<T> *array)
        {
            uint32_t open = array->count > array->_reserved ? array->count : array->_reserved;
            if (open < array->capacity)
            {
                poison(array->data + open, sizeof(T) * (static_cast<size_t>(array->capacity) - open));
            }
        }
#endif

        // Gives the array room for `capacity` elements in all, by exactly that much.
        template <typename T>
        [[nodiscard]] bool _set_capacity(array_t<T> *array, uint32_t capacity)
        {
            static_assert(__is_trivially_copyable(T), "containers hold trivially copyable elements");
            static_assert(alignof(T) <= MAXIMUM_ALIGNMENT, "an element's alignment is one an allocator gives");
            size_t old_bytes = 0;
            size_t new_bytes = 0;
            if (!byte_size(array->capacity, sizeof(T), &old_bytes) || !byte_size(capacity, sizeof(T), &new_bytes))
            {
                return false;
            }
#if PYCO_SCRIPT_MOVED_BELOW
            unpoison(array->data, old_bytes); // the reallocation copies the room whole
#endif
            void *data = reallocate(array->allocator, array->data, old_bytes, new_bytes, alignof(T));
            if (!data)
            {
#if PYCO_SCRIPT_MOVED_BELOW
                _close_room(array);
#endif
                return false;
            }
            array->data = static_cast<T *>(data);
            array->capacity = capacity;
#if PYCO_SCRIPT_MOVED_BELOW
            _close_room(array);
#endif
            return true;
        }

#if PYCO_SCRIPT_MOVED_BELOW
        // Moves the elements when `count` of them fit where they stand, in room for fewer than MOVED_BELOW, and are
        // more than room was asked for; a growth past the capacity moves them itself. `asked`: this asks for that room.
        template <typename T>
        [[nodiscard]] bool _moved(array_t<T> *array, uint64_t count, bool asked)
        {
            bool stays = count > array->capacity || array->capacity >= MOVED_BELOW || count <= array->_reserved;
            if (!stays && !_set_capacity(array, array->capacity))
            {
                return false;
            }
            if (asked && count > array->_reserved)
            {
                // Only what this asks for besides: a caller asking for one more each time would pay for all of it.
                uint32_t open = array->count > array->_reserved ? array->count : array->_reserved;
                uint32_t end = count < array->capacity ? static_cast<uint32_t>(count) : array->capacity;
                if (open < end)
                {
                    unpoison(array->data + open, sizeof(T) * (static_cast<size_t>(end) - open));
                }
                array->_reserved = static_cast<uint32_t>(count);
            }
            return true;
        }
#endif

        // Room for one more element than the array holds, doubling.
        template <typename T>
        [[nodiscard]] bool _grow_by_one(array_t<T> *array)
        {
#if PYCO_SCRIPT_MOVED_BELOW
            if (!_moved(array, static_cast<uint64_t>(array->count) + 1, false))
            {
                return false;
            }
#endif
            if (array->count == array->capacity)
            {
                uint32_t capacity = grown_capacity(array->capacity, static_cast<uint64_t>(array->count) + 1);
                if (capacity == 0 || !_set_capacity(array, capacity))
                {
                    return false;
                }
            }
#if PYCO_SCRIPT_MOVED_BELOW
            unpoison(array->data + array->count, sizeof(T)); // the caller writes it, then counts it
#endif
            return true;
        }

        template <typename T>
        T &at(array_t<T> *array, uint32_t index)
        {
            PYCO_SCRIPT_ASSERT(index < array->count, "an index inside the array");
            return array->data[index];
        }

        template <typename T>
        const T &at(const array_t<T> *array, uint32_t index)
        {
            PYCO_SCRIPT_ASSERT(index < array->count, "an index inside the array");
            return array->data[index];
        }

        template <typename T>
        view_t<T> view(array_t<T> *array)
        {
            return {.data = array->data, .count = array->count};
        }

        template <typename T>
        view_t<const T> view(const array_t<T> *array)
        {
            return {.data = array->data, .count = array->count};
        }

        // Room for `capacity` elements in all, so that pushing up to it allocates nothing. Never shrinks.
        template <typename T>
        [[nodiscard]] bool reserve(array_t<T> *array, uint32_t capacity)
        {
#if PYCO_SCRIPT_MOVED_BELOW
            if (!_moved(array, capacity, true))
            {
                return false;
            }
#endif
            return capacity <= array->capacity || _set_capacity(array, capacity);
        }

        // Room for `count` elements, grown as push grows, doubling, so a reserve of a few more before each of many
        // appends costs linear time in all, where reserve's exact capacity copies the array each time (005/04-1: the
        // type table's, quadratic where the allocator could not extend in place). False past the containers' limit or
        // when the allocator refused.
        template <typename T>
        [[nodiscard]] bool reserve_grown(array_t<T> *array, uint64_t count)
        {
#if PYCO_SCRIPT_MOVED_BELOW
            if (count > CONTAINER_MAXIMUM_COUNT || !_moved(array, count, true))
            {
                return false;
            }
#endif
            if (count <= array->capacity)
            {
                return true;
            }
            uint32_t capacity = grown_capacity(array->capacity, count);
            return capacity >= count && _set_capacity(array, capacity);
        }

        // Room for `count` elements where one addition may hold nearly all of them: exactly that, or the present room
        // and half of it more when that is larger, so one long list takes no room it never fills and many short ones
        // still cost linear time in all (006/05, AQ664). False past the containers' limit or when the allocator
        // refused.
        template <typename T>
        [[nodiscard]] bool reserve_long(array_t<T> *array, uint64_t count)
        {
            if (count > CONTAINER_MAXIMUM_COUNT)
            {
                return false;
            }
            uint64_t grown = uint64_t{array->capacity} + array->capacity / 2;
            uint64_t wanted = count <= array->capacity || count > grown ? count : grown;
            return reserve(array, wanted > CONTAINER_MAXIMUM_COUNT ? CONTAINER_MAXIMUM_COUNT : static_cast<uint32_t>(wanted));
        }

        // Room for `count` elements in each of several arrays one index reads, taken in all before any is pushed to:
        // the pushes after it take room they have, so a refusal leaves the arrays of one length and a later index is
        // never past one of them (AQ576). False when any was refused, their counts as they were.
        template <typename... T>
        [[nodiscard]] bool reserve_each(uint64_t count, array_t<T> *...arrays)
        {
            return (reserve_grown(arrays, count) && ...);
        }

        // Makes the count `count`. New elements are zero, every type's default here; growing past the capacity
        // allocates exactly what is needed. Shrinking keeps the capacity.
        template <typename T>
        [[nodiscard]] bool resize(array_t<T> *array, uint32_t count)
        {
            if (!reserve(array, count))
            {
                return false;
            }
            if (count > array->count)
            {
                memset(static_cast<void *>(array->data + array->count), 0, sizeof(T) * (count - array->count));
            }
            array->count = count;
            return true;
        }

        // `value` is copied before the array grows, so pushing one of the array's own elements is safe.
        template <typename T>
        [[nodiscard]] bool push(array_t<T> *array, const T &value)
        {
            T copy = value;
            if (!_grow_by_one(array))
            {
                return false;
            }
            array->data[array->count++] = copy;
            return true;
        }

        template <typename T>
        T pop(array_t<T> *array)
        {
            PYCO_SCRIPT_ASSERT(array->count > 0, "popping an array that holds something");
            return array->data[--array->count];
        }

        // Puts `value` at `index` (at most the count), moving the elements from there up by one.
        template <typename T>
        [[nodiscard]] bool insert(array_t<T> *array, uint32_t index, const T &value)
        {
            PYCO_SCRIPT_ASSERT(index <= array->count, "an insertion point inside the array or at its end");
            T copy = value;
            if (!_grow_by_one(array))
            {
                return false;
            }
            memmove(static_cast<void *>(array->data + index + 1), array->data + index, sizeof(T) * (array->count - index));
            array->data[index] = copy;
            array->count++;
            return true;
        }

        // Removes the element at `index`, keeping the order of the rest.
        template <typename T>
        void remove(array_t<T> *array, uint32_t index)
        {
            PYCO_SCRIPT_ASSERT(index < array->count, "an index inside the array");
            memmove(static_cast<void *>(array->data + index), array->data + index + 1, sizeof(T) * (array->count - index - 1));
            array->count--;
        }

        // Removes the element at `index` by moving the last one into its place: O(1), and the order changes.
        template <typename T>
        void remove_swap(array_t<T> *array, uint32_t index)
        {
            PYCO_SCRIPT_ASSERT(index < array->count, "an index inside the array");
            array->data[index] = array->data[array->count - 1];
            array->count--;
        }

        template <typename T>
        void clear(array_t<T> *array)
        {
            array->count = 0;
        }

        // Frees the elements; the array keeps its allocator.
        template <typename T>
        void destroy(array_t<T> *array)
        {
#if PYCO_SCRIPT_MOVED_BELOW
            unpoison(array->data, sizeof(T) * array->capacity); // the allocator has the block back open (AQ592)
#endif
            free(array->allocator, array->data, sizeof(T) * array->capacity, alignof(T));
            *array = {.allocator = array->allocator};
        }

        // ---- sorting ------------------------------------------------------------------------------------------------

        // Whether `first` goes before `second`. A strict order: false for equal elements.
        template <typename T>
        using less_function_t = bool (*)(const T &first, const T &second, void *user_data);

        // Sorts `elements` by `less`, stably: equal elements keep their order, so a sort's result never depends on how
        // equal elements happened to be arranged (plans/003 V13). A bottom-up merge sort, O(n log n), with a scratch
        // copy of the elements taken from `scratch` (0 = the heap) and given back before it returns. False, with the
        // elements as they were, when the scratch can't be had.
        template <typename T>
        [[nodiscard]] bool stable_sort(view_t<T> elements, less_function_t<T> less, void *user_data, const allocator_t *scratch)
        {
            static_assert(__is_trivially_copyable(T), "a sort moves trivially copyable elements");
            if (elements.count < 2)
            {
                return true;
            }
            size_t bytes = 0;
            if (!byte_size(elements.count, sizeof(T), &bytes))
            {
                return false;
            }
            T *other = static_cast<T *>(allocate(scratch, bytes, alignof(T)));
            if (!other)
            {
                return false;
            }
            // Runs of `width` are merged pairwise from `from` into `to`, doubling the width, until one run is left.
            T *from = elements.data;
            T *to = other;
            for (uint64_t width = 1; width < elements.count; width *= 2)
            {
                for (uint64_t left = 0; left < elements.count; left += 2 * width)
                {
                    uint64_t middle = left + width < elements.count ? left + width : elements.count;
                    uint64_t right = left + 2 * width < elements.count ? left + 2 * width : elements.count;
                    uint64_t first = left;
                    uint64_t second = middle;
                    for (uint64_t out = left; out < right; out++)
                    {
                        // From the second run only when strictly less: that is what keeps equal elements in order.
                        bool take_second = second < right && (first >= middle || less(from[second], from[first], user_data));
                        to[out] = take_second ? from[second++] : from[first++];
                    }
                }
                T *swap = from;
                from = to;
                to = swap;
            }
            if (from != elements.data)
            {
                memcpy(static_cast<void *>(elements.data), from, bytes);
            }
            free(scratch, other, bytes, alignof(T));
            return true;
        }

        // Whether the item at index `first` goes before the one at `second`: a strict order, false for equal ones.
        using index_less_t = bool (*)(uint32_t first, uint32_t second, void *user_data);

        struct _index_order_t
        {
            index_less_t less;
            void *user_data;
        };

        inline bool _index_before(const uint32_t &first, const uint32_t &second, void *user_data)
        {
            const _index_order_t *order = static_cast<const _index_order_t *>(user_data);
            return order->less(first, second, order->user_data);
        }

        // `sort_by`'s order (plans/006-abstraction 01 R13): `order` given the indexes 0 to `count` - 1, sorted stably
        // by `less`, which compares two items by their indexes, so items whose keys are equal keep their order. The one
        // routine every engine orders a `sort_by` by (005's N11), each then moving its elements by it in its own form.
        // False, `order` then holding some order of the indexes, when the scratch can't be had.
        [[nodiscard]] inline bool stable_order(uint32_t *order, uint32_t count, index_less_t less, void *user_data, const allocator_t *scratch)
        {
            for (uint32_t index = 0; index < count; index++)
            {
                order[index] = index;
            }
            _index_order_t by = {.less = less, .user_data = user_data};
            return stable_sort<uint32_t>({.data = order, .count = count}, _index_before, &by, scratch);
        }

        // ---- hashing ------------------------------------------------------------------------------------------------

        // MurmurHash3's 64-bit finalizer: every input bit reaches every output bit.
        constexpr uint64_t mix64(uint64_t value)
        {
            value ^= value >> 33;
            value *= 0xFF51AFD7ED558CCDull;
            value ^= value >> 33;
            value *= 0xC4CEB9FE1A85EC53ull;
            value ^= value >> 33;
            return value;
        }

        // A key's hash and equality, as the hash map finds them: by overload, at instantiation. These cover every
        // integer type, enums and pointers. A key type of the compiler's own declares `hash(const K &, uint64_t)` and
        // `equal(const K &, const K &)` beside itself, in its own namespace, where argument-dependent lookup finds
        // them. Integers go through one template rather than overloads named after the fixed-width types, which would
        // miss some of the platform's integer types and make others ambiguous (size_t is a third type on macOS).
        template <typename K>
        uint64_t hash(const K &key, uint64_t seed)
        {
            if constexpr (!__is_enum(K))
            {
                static_assert(static_cast<K>(1) / static_cast<K>(2) == static_cast<K>(0), "a key type that is not an integer, an enum or a pointer declares core::hash and core::equal overloads of its own");
            }
            return mix64(static_cast<uint64_t>(key) ^ seed);
        }

        template <typename T>
        uint64_t hash(T *const &key, uint64_t seed)
        {
            return mix64(static_cast<uint64_t>(reinterpret_cast<uintptr_t>(key)) ^ seed);
        }

        template <typename K>
        bool equal(const K &first, const K &second)
        {
            return first == second;
        }

        // ---- the hash map -------------------------------------------------------------------------------------------

        // Open addressing with linear probing over a power-of-two number of slots, kept at most 7/8 full, in the Robin
        // Hood order: an entry is never further from its home slot than an entry it passed. Removal shifts the
        // entries after a hole back by one until one is at home, so there are no tombstones. Each slot keeps its
        // key's 32-bit hash, never 0, so 0 marks an empty slot and most mismatches are rejected without comparing keys.
        //
        // The order of iteration is unspecified, and nothing may depend on it (plan 003's V13). `seed` changes every
        // hash; 0 is the fixed default, so a `= {}` map behaves the same on every run and every machine.
        template <typename K, typename V>
        struct hash_map_t
        {
            const allocator_t *allocator; // 0 = the heap
            uint64_t seed;
            uint32_t count;
            uint32_t _capacity;      // slots: 0, or a power of two
            uint32_t _modifications; // changes that move entries, which a cursor checks
            uint32_t *_hashes;       // the slots' hashes, 0 for an empty slot; the keys and values follow in one block
            K *_keys;
            V *_values;
#if PYCO_SCRIPT_MOVED_BELOW
            uint32_t _reserved; // the entries room was asked for, which move nothing until there are more
#endif
        };

        constexpr uint32_t HASH_MAP_FIRST_CAPACITY = 8;
        constexpr uint32_t HASH_MAP_MAXIMUM_CAPACITY = 1u << 31;

        // The most entries `capacity` slots hold: 7/8 of them.
        constexpr uint32_t hash_map_load_limit(uint32_t capacity)
        {
            return capacity - capacity / 8;
        }

        template <typename K, typename V>
        uint32_t _stored_hash(const hash_map_t<K, V> *map, const K &key)
        {
            uint64_t full = hash(key, map->seed);
            uint32_t folded = static_cast<uint32_t>(full ^ (full >> 32));
            return folded ? folded : 1;
        }

        // How far the entry with `stored` hash, sitting in `slot`, is from its home slot.
        constexpr uint32_t _probe_distance(uint32_t stored, uint32_t slot, uint32_t capacity)
        {
            return (slot - stored) & (capacity - 1);
        }

        // One block holding the hashes, then the keys, then the values, each at its own alignment. The offsets and the
        // block's size, or false when they do not fit a size_t.
        template <typename K, typename V>
        bool _layout(uint32_t capacity, size_t *keys_offset, size_t *values_offset, size_t *size)
        {
            size_t hashes_bytes = 0;
            size_t keys_bytes = 0;
            size_t values_bytes = 0;
            if (!byte_size(capacity, sizeof(uint32_t), &hashes_bytes) || !byte_size(capacity, sizeof(K), &keys_bytes) || !byte_size(capacity, sizeof(V), &values_bytes))
            {
                return false;
            }
            size_t keys_at = (hashes_bytes + alignof(K) - 1) & ~(alignof(K) - 1);
            if (keys_at > SIZE_MAX - keys_bytes - alignof(V))
            {
                return false;
            }
            size_t values_at = (keys_at + keys_bytes + alignof(V) - 1) & ~(alignof(V) - 1);
            if (values_at > SIZE_MAX - values_bytes)
            {
                return false;
            }
            *keys_offset = keys_at;
            *values_offset = values_at;
            *size = values_at + values_bytes;
            return true;
        }

        template <typename K, typename V>
        constexpr size_t _block_alignment()
        {
            size_t alignment = alignof(uint32_t);
            alignment = alignof(K) > alignment ? alignof(K) : alignment;
            return alignof(V) > alignment ? alignof(V) : alignment;
        }

#if PYCO_SCRIPT_MOVED_BELOW
        // As an array's room past its count: an empty slot's key and value are poisoned, by the 8 bytes the sanitizer
        // keeps, so a small one beside an entry's stays open (AQ592).
        template <typename K, typename V>
        void _close_slot(hash_map_t<K, V> *map, uint32_t slot)
        {
            poison(&map->_keys[slot], sizeof(K));
            poison(&map->_values[slot], sizeof(V));
        }
#endif

        // Places an entry known to be absent, in Robin Hood order; the map has room for it.
        template <typename K, typename V>
        void _place(hash_map_t<K, V> *map, uint32_t stored, K key, V value)
        {
            uint32_t mask = map->_capacity - 1;
            uint32_t slot = stored & mask;
            uint32_t distance = 0;
            while (map->_hashes[slot])
            {
                uint32_t resident = _probe_distance(map->_hashes[slot] & mask, slot, map->_capacity);
                if (resident < distance)
                {
                    // The resident is nearer its home than the newcomer is: it gives up its slot and moves on instead.
                    uint32_t displaced_hash = map->_hashes[slot];
                    K displaced_key = map->_keys[slot];
                    V displaced_value = map->_values[slot];
                    map->_hashes[slot] = stored;
                    map->_keys[slot] = key;
                    map->_values[slot] = value;
                    stored = displaced_hash;
                    key = displaced_key;
                    value = displaced_value;
                    distance = resident;
                }
                slot = (slot + 1) & mask;
                distance++;
            }
#if PYCO_SCRIPT_MOVED_BELOW
            unpoison(&map->_keys[slot], sizeof(K));
            unpoison(&map->_values[slot], sizeof(V));
#endif
            map->_hashes[slot] = stored;
            map->_keys[slot] = key;
            map->_values[slot] = value;
        }

        // Moves every entry into a block of `capacity` slots. On failure the map is as it was.
        template <typename K, typename V>
        [[nodiscard]] bool _rehash(hash_map_t<K, V> *map, uint32_t capacity)
        {
            static_assert(__is_trivially_copyable(K) && __is_trivially_copyable(V), "a hash map holds trivially copyable keys and values");
            size_t keys_offset = 0;
            size_t values_offset = 0;
            size_t size = 0;
            if (!_layout<K, V>(capacity, &keys_offset, &values_offset, &size))
            {
                return false;
            }
            uint8_t *block = static_cast<uint8_t *>(allocate(map->allocator, size, _block_alignment<K, V>()));
            if (!block)
            {
                return false;
            }
            memset(block, 0, sizeof(uint32_t) * capacity);
            hash_map_t<K, V> old = *map;
            map->_capacity = capacity;
            map->_hashes = reinterpret_cast<uint32_t *>(block);
            map->_keys = reinterpret_cast<K *>(block + keys_offset);
            map->_values = reinterpret_cast<V *>(block + values_offset);
            map->_modifications++;
#if PYCO_SCRIPT_MOVED_BELOW
            poison(block + keys_offset, size - keys_offset); // every slot is empty, `_place` opening each it fills
#endif
            for (uint32_t slot = 0; slot < old._capacity; slot++)
            {
                if (old._hashes[slot])
                {
                    _place(map, old._hashes[slot], old._keys[slot], old._values[slot]);
                }
            }
            if (old._hashes)
            {
                size_t old_keys_offset = 0;
                size_t old_values_offset = 0;
                size_t old_size = 0;
                _layout<K, V>(old._capacity, &old_keys_offset, &old_values_offset, &old_size);
#if PYCO_SCRIPT_MOVED_BELOW
                unpoison(old._hashes, old_size);
#endif
                free(map->allocator, old._hashes, old_size, _block_alignment<K, V>());
            }
            return true;
        }

        // The smallest capacity that holds `count` entries within the load limit, or 0 when none does.
        constexpr uint32_t hash_map_capacity_for(uint64_t count)
        {
            uint64_t capacity = HASH_MAP_FIRST_CAPACITY;
            while (capacity - capacity / 8 < count)
            {
                capacity *= 2;
                if (capacity > HASH_MAP_MAXIMUM_CAPACITY)
                {
                    return 0;
                }
            }
            return static_cast<uint32_t>(capacity);
        }

#if PYCO_SCRIPT_MOVED_BELOW
        // As an array's: the entries moved when `count` of them fit where they stand, each to its own slot.
        template <typename K, typename V>
        [[nodiscard]] bool _moved(hash_map_t<K, V> *map, uint64_t count, bool asked)
        {
            bool stays = count > hash_map_load_limit(map->_capacity) || map->_capacity >= MOVED_BELOW || count <= map->_reserved;
            if (!stays)
            {
                size_t keys_offset = 0;
                size_t values_offset = 0;
                size_t size = 0;
                _layout<K, V>(map->_capacity, &keys_offset, &values_offset, &size);
                unpoison(map->_hashes, size);
                uint8_t *block = static_cast<uint8_t *>(reallocate(map->allocator, map->_hashes, size, size, _block_alignment<K, V>()));
                if (block)
                {
                    map->_hashes = reinterpret_cast<uint32_t *>(block);
                    map->_keys = reinterpret_cast<K *>(block + keys_offset);
                    map->_values = reinterpret_cast<V *>(block + values_offset);
                }
                for (uint32_t slot = 0; slot < map->_capacity; slot++)
                {
                    if (map->_hashes[slot] == 0)
                    {
                        _close_slot(map, slot);
                    }
                }
                if (!block)
                {
                    return false;
                }
            }
            map->_reserved = asked && count > map->_reserved ? static_cast<uint32_t>(count) : map->_reserved;
            return true;
        }
#endif

        // Room for `count` entries in all, so that inserting up to it allocates nothing.
        template <typename K, typename V>
        [[nodiscard]] bool reserve(hash_map_t<K, V> *map, uint32_t count)
        {
#if PYCO_SCRIPT_MOVED_BELOW
            if (!_moved(map, count, true))
            {
                return false;
            }
#endif
            if (count <= hash_map_load_limit(map->_capacity))
            {
                return true;
            }
            uint32_t capacity = hash_map_capacity_for(count);
            return capacity != 0 && _rehash(map, capacity);
        }

        // The slot holding `key`, or the capacity when it is absent.
        template <typename K, typename V>
        uint32_t _find_slot(const hash_map_t<K, V> *map, const K &key)
        {
            if (!map->count)
            {
                return map->_capacity;
            }
            uint32_t stored = _stored_hash(map, key);
            uint32_t mask = map->_capacity - 1;
            uint32_t slot = stored & mask;
            for (uint32_t distance = 0; map->_hashes[slot]; distance++)
            {
                // Robin Hood order: once the entries here are nearer home than the key would be, it is not further on.
                if (_probe_distance(map->_hashes[slot] & mask, slot, map->_capacity) < distance)
                {
                    break;
                }
                if (map->_hashes[slot] == stored && equal(map->_keys[slot], key))
                {
                    return slot;
                }
                slot = (slot + 1) & mask;
            }
            return map->_capacity;
        }

        // The value stored for `key`, or 0 when there is none: a miss, not an error.
        template <typename K, typename V>
        V *find(hash_map_t<K, V> *map, const K &key)
        {
            uint32_t slot = _find_slot(map, key);
            return slot < map->_capacity ? &map->_values[slot] : nullptr;
        }

        template <typename K, typename V>
        const V *find(const hash_map_t<K, V> *map, const K &key)
        {
            uint32_t slot = _find_slot(map, key);
            return slot < map->_capacity ? &map->_values[slot] : nullptr;
        }

        // Stores `value` for `key`, replacing the value of a key already there (which moves nothing). False when the
        // map had to grow and its allocator refused, with nothing changed.
        template <typename K, typename V>
        [[nodiscard]] bool insert(hash_map_t<K, V> *map, const K &key, const V &value)
        {
            if (V *existing = find(map, key))
            {
                *existing = value;
                return true;
            }
#if PYCO_SCRIPT_MOVED_BELOW
            if (!_moved(map, static_cast<uint64_t>(map->count) + 1, false))
            {
                return false;
            }
#endif
            if (map->count >= hash_map_load_limit(map->_capacity))
            {
                // The one sizing rule: at the load limit this is twice the capacity, and 0 past the largest.
                uint32_t capacity = hash_map_capacity_for(static_cast<uint64_t>(map->count) + 1);
                if (!capacity || !_rehash(map, capacity))
                {
                    return false;
                }
            }
            _place(map, _stored_hash(map, key), key, value);
            map->count++;
            map->_modifications++;
            return true;
        }

        // Whether `key` was there to remove.
        template <typename K, typename V>
        bool remove(hash_map_t<K, V> *map, const K &key)
        {
            uint32_t slot = _find_slot(map, key);
            if (slot >= map->_capacity)
            {
                return false;
            }
            uint32_t mask = map->_capacity - 1;
            uint32_t next = (slot + 1) & mask;
            // Backward shift: each following entry that is away from its home slot moves one slot back, into the hole.
            while (map->_hashes[next] && _probe_distance(map->_hashes[next] & mask, next, map->_capacity) > 0)
            {
                map->_hashes[slot] = map->_hashes[next];
                map->_keys[slot] = map->_keys[next];
                map->_values[slot] = map->_values[next];
                slot = next;
                next = (next + 1) & mask;
            }
            map->_hashes[slot] = 0;
            memset(static_cast<void *>(&map->_keys[slot]), 0, sizeof(K));
            memset(static_cast<void *>(&map->_values[slot]), 0, sizeof(V));
#if PYCO_SCRIPT_MOVED_BELOW
            _close_slot(map, slot);
#endif
            map->count--;
            map->_modifications++;
            return true;
        }

        // Removes every entry and keeps the slots.
        template <typename K, typename V>
        void clear(hash_map_t<K, V> *map)
        {
            if (map->_hashes)
            {
                memset(map->_hashes, 0, sizeof(uint32_t) * map->_capacity);
#if PYCO_SCRIPT_MOVED_BELOW
                for (uint32_t slot = 0; slot < map->_capacity; slot++)
                {
                    _close_slot(map, slot);
                }
#endif
            }
            map->count = 0;
            map->_modifications++;
        }

        // Frees the slots; the map keeps its allocator and seed.
        template <typename K, typename V>
        void destroy(hash_map_t<K, V> *map)
        {
            if (map->_hashes)
            {
                size_t keys_offset = 0;
                size_t values_offset = 0;
                size_t size = 0;
                _layout<K, V>(map->_capacity, &keys_offset, &values_offset, &size);
#if PYCO_SCRIPT_MOVED_BELOW
                unpoison(map->_hashes, size);
#endif
                free(map->allocator, map->_hashes, size, _block_alignment<K, V>());
            }
            *map = {.allocator = map->allocator, .seed = map->seed};
        }

        // Empties the map at the cost of what it held, where `clear` costs its capacity: a map far larger than its
        // count gives its slots back and grows again as it is used, so a map reused after one large use costs each
        // later use its own size (plans/003, 003-05-2's AL2 sweep).
        template <typename K, typename V>
        void reset(hash_map_t<K, V> *map)
        {
            if (map->_capacity > 4 * map->count + 16)
            {
                destroy(map);
                return;
            }
            clear(map);
        }

        // Where an iteration stands. `= {}` is the start.
        struct hash_map_cursor_t
        {
            uint32_t _next_slot;
            uint32_t _modifications;
        };

        template <typename K, typename V>
        struct hash_map_entry_t
        {
            const K *key;
            V *value;
        };

        // The next entry, in slot order, or false when there are no more. Inserting a new key, removing, clearing or
        // growing the map during the iteration is an assert: any of them can move entries the iteration has not
        // reached. Changing a value through an entry, or replacing one with insert, moves nothing and is fine.
        template <typename K, typename V>
        bool next(hash_map_t<K, V> *map, hash_map_cursor_t *cursor, hash_map_entry_t<K, V> *entry)
        {
            if (cursor->_next_slot == 0)
            {
                cursor->_modifications = map->_modifications;
            }
            PYCO_SCRIPT_ASSERT(cursor->_modifications == map->_modifications, "a hash map unchanged during its iteration");
            while (cursor->_next_slot < map->_capacity)
            {
                uint32_t slot = cursor->_next_slot++;
                if (map->_hashes[slot])
                {
                    *entry = {.key = &map->_keys[slot], .value = &map->_values[slot]};
                    return true;
                }
            }
            return false;
        }

        // ---- the pool -----------------------------------------------------------------------------------------------

        // Stable slots with generational handles. `H` is the resource's own handle type, `struct node_handle_t {
        // uint64_t _value; };`, so the handles of two pools never convert into each other. A handle is the slot's
        // index (low 32 bits), its generation (24 bits) and the pool's tag (top 8 bits); generation 0 is never
        // valid, so `H{}` is the null handle every lookup refuses. A slot whose generation would wrap is retired and
        // never reused, so a stale handle can never match a later occupant. Slots live in blocks that never move: a
        // pointer from `get` stays valid until its handle is destroyed.
        template <typename T>
        struct _pool_slot_t
        {
            T value;
            uint32_t generation; // the current occupant's, or the next one's while the slot is free
            uint32_t next_free;  // the next free slot's index plus 1; 0 ends the list
            bool live;
        };

        constexpr uint32_t POOL_FIRST_BLOCK = 32;
        constexpr uint32_t POOL_BLOCK_COUNT = 28; // POOL_FIRST_BLOCK * (2^28 - 1) slots cover every 32-bit index
        constexpr uint32_t POOL_MAXIMUM_GENERATION = (1u << 24) - 1;

        template <typename T, typename H>
        struct pool_t
        {
            const allocator_t *allocator; // 0 = the heap
            uint8_t tag;                  // carried in every handle, so a handle from another pool of the owner is refused
            uint32_t count;               // live objects
            uint32_t _used;               // slots ever handed out; the free list holds the ones given back
            uint32_t _free;               // the first free slot's index plus 1; 0 when there is none
            _pool_slot_t<T> *_blocks[POOL_BLOCK_COUNT];
        };

        // Block `b` holds POOL_FIRST_BLOCK * 2^b slots and starts at index POOL_FIRST_BLOCK * (2^b - 1).
        constexpr uint32_t _pool_block_of(uint32_t index, uint32_t *offset)
        {
            uint64_t scaled = static_cast<uint64_t>(index) / POOL_FIRST_BLOCK + 1;
            uint32_t block = 0;
            while ((scaled >> (block + 1)) != 0)
            {
                block++;
            }
            *offset = index - POOL_FIRST_BLOCK * ((1u << block) - 1);
            return block;
        }

        template <typename T, typename H>
        _pool_slot_t<T> *_pool_slot(pool_t<T, H> *pool, uint32_t index)
        {
            uint32_t offset = 0;
            uint32_t block = _pool_block_of(index, &offset);
            return &pool->_blocks[block][offset];
        }

        template <typename T, typename H>
        constexpr H _pool_handle(const pool_t<T, H> *pool, uint32_t index, uint32_t generation)
        {
            return {._value = static_cast<uint64_t>(pool->tag) << 56 | static_cast<uint64_t>(generation) << 32 | index};
        }

        // The live slot a handle names, or 0 when it is null, stale, foreign or out of range.
        template <typename T, typename H>
        _pool_slot_t<T> *_pool_lookup(pool_t<T, H> *pool, H handle)
        {
            uint32_t index = static_cast<uint32_t>(handle._value);
            uint32_t generation = static_cast<uint32_t>(handle._value >> 32) & POOL_MAXIMUM_GENERATION;
            uint8_t tag = static_cast<uint8_t>(handle._value >> 56);
            // A slot handed out has a generation of 1 or more (create starts it at 1), so a generation of 0 never
            // matches: that is what refuses the null handle.
            if (tag != pool->tag || index >= pool->_used)
            {
                return nullptr;
            }
            _pool_slot_t<T> *slot = _pool_slot(pool, index);
            return slot->live && slot->generation == generation ? slot : nullptr;
        }

        // A new zeroed object, or the null handle when the allocator refuses (nothing changed).
        template <typename T, typename H>
        H create(pool_t<T, H> *pool)
        {
            static_assert(__is_trivially_copyable(T), "a pool holds trivially copyable objects");
            uint32_t index = 0;
            if (pool->_free)
            {
                index = pool->_free - 1;
            }
            else
            {
                if (pool->_used == UINT32_MAX)
                {
                    return {};
                }
                index = pool->_used;
                uint32_t offset = 0;
                uint32_t block = _pool_block_of(index, &offset);
                if (!pool->_blocks[block])
                {
                    size_t bytes = 0;
                    void *memory = nullptr;
                    if (byte_size(static_cast<uint64_t>(POOL_FIRST_BLOCK) << block, sizeof(_pool_slot_t<T>), &bytes))
                    {
                        memory = allocate(pool->allocator, bytes, alignof(_pool_slot_t<T>));
                    }
                    if (!memory)
                    {
                        return {};
                    }
                    memset(memory, 0, bytes);
                    pool->_blocks[block] = static_cast<_pool_slot_t<T> *>(memory);
                }
                pool->_used++;
            }
            _pool_slot_t<T> *slot = _pool_slot(pool, index);
            if (pool->_free)
            {
                pool->_free = slot->next_free;
            }
            if (slot->generation == 0)
            {
                slot->generation = 1;
            }
            slot->next_free = 0;
            slot->live = true;
            pool->count++;
            return _pool_handle(pool, index, slot->generation);
        }

        // The object a handle names, or 0 for a null, stale or foreign handle: a refusal, not an error.
        template <typename T, typename H>
        T *get(pool_t<T, H> *pool, H handle)
        {
            _pool_slot_t<T> *slot = _pool_lookup(pool, handle);
            return slot ? &slot->value : nullptr;
        }

        // Gives the object's slot back, zeroed, with the next generation; false when the handle is refused.
        template <typename T, typename H>
        bool destroy(pool_t<T, H> *pool, H handle)
        {
            _pool_slot_t<T> *slot = _pool_lookup(pool, handle);
            if (!slot)
            {
                return false;
            }
            memset(static_cast<void *>(&slot->value), 0, sizeof(T));
            slot->live = false;
            pool->count--;
            if (slot->generation == POOL_MAXIMUM_GENERATION)
            {
                return true; // retired: off the free list for good, so no handle to it can ever match again
            }
            slot->generation++;
            slot->next_free = pool->_free;
            pool->_free = static_cast<uint32_t>(handle._value) + 1;
            return true;
        }

        // Frees every block; the pool keeps its allocator and tag.
        template <typename T, typename H>
        void destroy(pool_t<T, H> *pool)
        {
            for (uint32_t block = 0; block < POOL_BLOCK_COUNT; block++)
            {
                if (pool->_blocks[block])
                {
                    free(pool->allocator, pool->_blocks[block], sizeof(_pool_slot_t<T>) * (static_cast<size_t>(POOL_FIRST_BLOCK) << block), alignof(_pool_slot_t<T>));
                }
            }
            *pool = {.allocator = pool->allocator, .tag = pool->tag};
        }
    } // namespace core
} // namespace pyco_script
