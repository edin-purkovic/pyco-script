// benchmarks/sorted/sorted.cpp - sorted's C++ references (runner/benchmarks.h): the same generator and keys, the
// arrays grown by doubling from 4 as the VM's (06 R5); `sorted_structs`'s the same heap sort over the same 8-byte
// struct, `sorted_keys`'s the algorithm the library's `sort()` runs (core::stable_sort: runs merged pairwise from the
// elements into a scratch of their size and back, doubling the width, the second run's element taken only when strictly
// less), written here, its scratch from the heap as the VM's is from the run's allocator. Their integer operations
// can't trap: an array of 8-byte entries holds at most 2^29 of them (06 R1's 4 GiB), so no index arithmetic passes
// 2^31, and the generator's arithmetic wraps in Pyco Script as in C++. So each checked reference fails only where an
// array can't be made, where Pyco Script traps out of memory.

#include "runner/benchmarks.h"

#include <stdlib.h>

namespace benchmarks
{
    struct _entry_t
    {
        int32_t key;
        int32_t index;
    };

    static uint32_t _next_state(uint32_t state)
    {
        return state * 1664525u + 1013904223u;
    }

    static int32_t _key_of(uint32_t state)
    {
        return static_cast<int32_t>(state >> 8) % 100000;
    }

    // An array's room for one more element, doubled from 4 when full; false where the allocator refused.
    template <typename T>
    static bool _room(T **elements, int32_t length, int32_t *capacity)
    {
        if (length < *capacity)
        {
            return true;
        }
        int32_t grown_capacity = *capacity < 4 ? 4 : *capacity * 2;
        auto *grown = static_cast<T *>(realloc(*elements, sizeof(T) * static_cast<uint32_t>(grown_capacity)));
        if (grown == nullptr)
        {
            return false;
        }
        *elements = grown;
        *capacity = grown_capacity;
        return true;
    }

    static void _swap(_entry_t *items, int32_t first, int32_t second)
    {
        _entry_t kept = items[first];
        items[first] = items[second];
        items[second] = kept;
    }

    static void _sift_down(_entry_t *items, int32_t start, int32_t end)
    {
        int32_t root = start;
        while (root * 2 + 1 < end)
        {
            int32_t child = root * 2 + 1;
            if (child + 1 < end && items[child].key < items[child + 1].key)
            {
                child += 1;
            }
            if (items[root].key >= items[child].key)
            {
                return;
            }
            _swap(items, root, child);
            root = child;
        }
    }

    static BENCHMARK_NOINLINE bool _sorted_structs(int32_t n, uint32_t *result)
    {
        _entry_t *items = nullptr;
        int32_t capacity = 0;
        uint32_t state = 12345u;
        for (int32_t index = 0; index < n; index++)
        {
            state = _next_state(state);
            if (!_room(&items, index, &capacity))
            {
                free(items);
                return false;
            }
            items[index] = {.key = _key_of(state), .index = index};
        }
        int32_t length = n > 0 ? n : 0;
        for (int32_t start = length / 2; start > 0;)
        {
            start -= 1;
            _sift_down(items, start, length);
        }
        for (int32_t end = length; end > 1;)
        {
            end -= 1;
            _swap(items, 0, end);
            _sift_down(items, 0, end);
        }
        uint32_t h = 2166136261u;
        for (int32_t index = 0; index < length; index++)
        {
            h = (h ^ static_cast<uint32_t>(items[index].key)) * 16777619u;
            h = (h ^ static_cast<uint32_t>(items[index].index)) * 16777619u;
        }
        free(items);
        *result = h;
        return true;
    }

    // core::stable_sort's merge, on int32 keys compared as signed.
    static bool _merge_sort(int32_t *elements, int32_t count)
    {
        if (count < 2)
        {
            return true;
        }
        auto *other = static_cast<int32_t *>(malloc(sizeof(int32_t) * static_cast<uint32_t>(count)));
        if (other == nullptr)
        {
            return false;
        }
        int32_t *from = elements;
        int32_t *to = other;
        uint64_t total = static_cast<uint64_t>(count);
        for (uint64_t width = 1; width < total; width *= 2)
        {
            for (uint64_t left = 0; left < total; left += 2 * width)
            {
                uint64_t middle = left + width < total ? left + width : total;
                uint64_t right = left + 2 * width < total ? left + 2 * width : total;
                uint64_t first = left;
                uint64_t second = middle;
                for (uint64_t out = left; out < right; out++)
                {
                    bool take_second = second < right && (first >= middle || from[second] < from[first]);
                    to[out] = take_second ? from[second++] : from[first++];
                }
            }
            int32_t *swapped = from;
            from = to;
            to = swapped;
        }
        if (from != elements)
        {
            for (int32_t index = 0; index < count; index++)
            {
                elements[index] = from[index];
            }
        }
        free(other);
        return true;
    }

    static BENCHMARK_NOINLINE bool _sorted_keys(int32_t n, uint32_t *result)
    {
        int32_t *keys = nullptr;
        int32_t capacity = 0;
        uint32_t state = 12345u;
        for (int32_t index = 0; index < n; index++)
        {
            state = _next_state(state);
            if (!_room(&keys, index, &capacity))
            {
                free(keys);
                return false;
            }
            keys[index] = _key_of(state);
        }
        int32_t length = n > 0 ? n : 0;
        if (!_merge_sort(keys, length))
        {
            free(keys);
            return false;
        }
        uint32_t h = 2166136261u;
        for (int32_t index = 0; index < length; index++)
        {
            h = (h ^ static_cast<uint32_t>(keys[index])) * 16777619u;
        }
        free(keys);
        *result = h;
        return true;
    }

    uint64_t sorted_structs(const int32_t *arguments)
    {
        uint32_t value = 0;
        return _sorted_structs(arguments[0], &value) ? value : UINT64_MAX;
    }

    bool sorted_structs_checked(const int32_t *arguments, uint64_t *result)
    {
        uint32_t value = 0;
        bool made = _sorted_structs(arguments[0], &value);
        *result = value;
        return made;
    }

    uint64_t sorted_keys(const int32_t *arguments)
    {
        uint32_t value = 0;
        return _sorted_keys(arguments[0], &value) ? value : UINT64_MAX;
    }

    bool sorted_keys_checked(const int32_t *arguments, uint64_t *result)
    {
        uint32_t value = 0;
        bool made = _sorted_keys(arguments[0], &value);
        *result = value;
        return made;
    }
} // namespace benchmarks
