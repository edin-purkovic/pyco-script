// benchmarks/sorted_by/sorted_by.cpp - sorted_by's C++ references (runner/benchmarks.h): the same generator, the
// records in an array grown by doubling from 4 as the VM's (06 R5), then the design of the library's `sort_by` (09,
// core::stable_order): each record's key computed once, through a function pointer as the VM calls a function value,
// its captured value beside it; the indices merged by their keys, runs doubling, the second run's taken only when
// strictly less; and the records copied out in that order and back whole. The scratch is from the heap, as the VM's is
// from the run's allocator. The checked reference's key divides as Pyco Script does, trapping on a divisor of 0; no
// other operation of the kernel can trap but an array that can't be made.

#include "runner/benchmarks.h"

#include <stdlib.h>
#include <string.h>

namespace benchmarks
{
    struct _record_t
    {
        uint32_t draw;
        int32_t index;
        int64_t payload;
    };

    // A key and what it captures; false where Pyco Script would trap.
    using _key_t = bool (*)(const _record_t *item, const int32_t *captured, int32_t *key);

    static BENCHMARK_NOINLINE bool _key_of(const _record_t *item, const int32_t *, int32_t *key)
    {
        *key = static_cast<int32_t>(item->draw >> 8) % 100000;
        return true;
    }

    static BENCHMARK_NOINLINE bool _key_captured(const _record_t *item, const int32_t *captured, int32_t *key)
    {
        *key = static_cast<int32_t>(item->draw >> 8) % *captured;
        return true;
    }

    static BENCHMARK_NOINLINE bool _key_captured_checked(const _record_t *item, const int32_t *captured, int32_t *key)
    {
        return remainder_checked(static_cast<int32_t>(item->draw >> 8), *captured, key);
    }

    static _record_t *_records_of(int32_t n)
    {
        int32_t capacity = 0;
        _record_t *items = nullptr;
        uint32_t state = 12345u;
        for (int32_t index = 0; index < n; index++)
        {
            state = state * 1664525u + 1013904223u;
            if (index == capacity)
            {
                capacity = capacity < 4 ? 4 : capacity * 2;
                auto *grown = static_cast<_record_t *>(realloc(items, sizeof(_record_t) * static_cast<uint32_t>(capacity)));
                if (grown == nullptr)
                {
                    free(items);
                    return nullptr;
                }
                items = grown;
            }
            items[index] = {.draw = state, .index = index, .payload = static_cast<int64_t>(index) * 3};
        }
        return items;
    }

    // `order`'s indices by their keys, `other` a scratch of their size; gives the one of the two that holds them.
    static uint32_t *_ordered(uint32_t *order, uint32_t *other, const int32_t *keys, uint64_t count)
    {
        uint32_t *from = order;
        uint32_t *to = other;
        for (uint64_t width = 1; width < count; width *= 2)
        {
            for (uint64_t left = 0; left < count; left += 2 * width)
            {
                uint64_t middle = left + width < count ? left + width : count;
                uint64_t right = left + 2 * width < count ? left + 2 * width : count;
                uint64_t first = left;
                uint64_t second = middle;
                for (uint64_t out = left; out < right; out++)
                {
                    bool take_second = second < right && (first >= middle || keys[from[second]] < keys[from[first]]);
                    to[out] = take_second ? from[second++] : from[first++];
                }
            }
            uint32_t *swapped = from;
            from = to;
            to = swapped;
        }
        return from;
    }

    static BENCHMARK_NOINLINE bool _sort_by(_record_t *items, uint32_t count, _key_t key, const int32_t *captured)
    {
        auto *keys = static_cast<int32_t *>(malloc(sizeof(int32_t) * count));
        auto *order = static_cast<uint32_t *>(malloc(sizeof(uint32_t) * count));
        auto *other = static_cast<uint32_t *>(malloc(sizeof(uint32_t) * count));
        auto *moved = static_cast<_record_t *>(malloc(sizeof(_record_t) * count));
        bool made = keys != nullptr && order != nullptr && other != nullptr && moved != nullptr;
        for (uint32_t index = 0; index < count && made; index++)
        {
            made = key(&items[index], captured, &keys[index]);
            order[index] = index;
        }
        if (made)
        {
            const uint32_t *sorted = _ordered(order, other, keys, count);
            for (uint32_t index = 0; index < count; index++)
            {
                moved[index] = items[sorted[index]];
            }
            memcpy(items, moved, sizeof(_record_t) * count);
        }
        free(keys);
        free(order);
        free(other);
        free(moved);
        return made;
    }

    static BENCHMARK_NOINLINE bool _sorted_by(int32_t n, _key_t key, uint32_t *result)
    {
        uint32_t count = n > 0 ? static_cast<uint32_t>(n) : 0;
        _record_t *items = _records_of(n);
        if (items == nullptr && count > 0)
        {
            return false;
        }
        const int32_t keys = 100000 + n * 0;
        if (count > 1 && !_sort_by(items, count, key, &keys))
        {
            free(items);
            return false;
        }
        uint32_t h = 2166136261u;
        for (uint32_t index = 0; index < count; index++)
        {
            h = (h ^ static_cast<uint32_t>(items[index].index)) * 16777619u;
            h = (h ^ static_cast<uint32_t>(items[index].payload)) * 16777619u;
        }
        free(items);
        *result = h;
        return true;
    }

    uint64_t sorted_by(const int32_t *arguments)
    {
        uint32_t value = 0;
        return _sorted_by(arguments[0], _key_of, &value) ? value : UINT64_MAX;
    }

    bool sorted_by_checked(const int32_t *arguments, uint64_t *result)
    {
        uint32_t value = 0;
        bool made = _sorted_by(arguments[0], _key_of, &value);
        *result = value;
        return made;
    }

    uint64_t sorted_by_captured(const int32_t *arguments)
    {
        uint32_t value = 0;
        return _sorted_by(arguments[0], _key_captured, &value) ? value : UINT64_MAX;
    }

    bool sorted_by_captured_checked(const int32_t *arguments, uint64_t *result)
    {
        uint32_t value = 0;
        bool made = _sorted_by(arguments[0], _key_captured_checked, &value);
        *result = value;
        return made;
    }
} // namespace benchmarks
