// benchmarks/baked/baked.cpp - baked's C++ references (runner/benchmarks.h): the same 4,096 entries of 64 rounds, for
// `baked` computed by the compiler into a constexpr table, within clang's default limit on constant evaluation, and for
// `unbaked` by the same function for every 65,536 lookups. The checked references hold each read to the table's
// bounds, as Pyco Script does, a test the compiler drops, since a masked index is always inside; the kernel's other
// operations wrap and can't trap.

#include "runner/benchmarks.h"

namespace benchmarks
{
    constexpr uint32_t _COUNT = 4096;
    constexpr int32_t _BLOCK = 65536;

    struct _table_t
    {
        uint32_t entries[_COUNT];
    };

    static constexpr uint32_t _entry_of(uint32_t index)
    {
        uint32_t value = index ^ 2166136261u;
        for (uint32_t round = 0; round < 64; round++)
        {
            value = (value ^ (value >> 15)) * 2654435769u;
        }
        return value;
    }

    static constexpr _table_t _table_of()
    {
        _table_t table = {};
        for (uint32_t index = 0; index < _COUNT; index++)
        {
            table.entries[index] = _entry_of(index);
        }
        return table;
    }

    static constexpr _table_t _TABLE = _table_of();

    // The same table made at run time: not constexpr's, so no compiler folds it into _TABLE.
    static BENCHMARK_NOINLINE void _table_made(_table_t *table, uint32_t count)
    {
        for (uint32_t index = 0; index < count; index++)
        {
            table->entries[index] = _entry_of(index);
        }
    }

    template <bool checked>
    static BENCHMARK_NOINLINE bool _walk(const _table_t &table, uint32_t count, int32_t first, int32_t last, uint32_t *result)
    {
        uint32_t h = *result;
        for (int32_t index = first; index < last; index++)
        {
            uint32_t at = h & 4095u;
            if (checked && at >= count)
            {
                return false;
            }
            h = (h + static_cast<uint32_t>(index)) ^ table.entries[at];
        }
        *result = h;
        return true;
    }

    // The table made anew for each block of lookups, then the block's.
    template <bool checked>
    static bool _made_and_walked(int32_t n, uint32_t *result)
    {
        for (int32_t first = 0; first < n;)
        {
            _table_t table;
            _table_made(&table, _COUNT);
            int32_t last = n - first < _BLOCK ? n : first + _BLOCK;
            if (!_walk<checked>(table, _COUNT, first, last, result))
            {
                return false;
            }
            first = last;
        }
        return true;
    }

    uint64_t baked(const int32_t *arguments)
    {
        uint32_t value = 1;
        _walk<false>(_TABLE, _COUNT, 0, arguments[0], &value);
        return value;
    }

    bool baked_checked(const int32_t *arguments, uint64_t *result)
    {
        uint32_t value = 1;
        bool held = _walk<true>(_TABLE, _COUNT, 0, arguments[0], &value);
        *result = value;
        return held;
    }

    uint64_t unbaked(const int32_t *arguments)
    {
        uint32_t value = 1;
        _made_and_walked<false>(arguments[0], &value);
        return value;
    }

    bool unbaked_checked(const int32_t *arguments, uint64_t *result)
    {
        uint32_t value = 1;
        bool held = _made_and_walked<true>(arguments[0], &value);
        *result = value;
        return held;
    }
} // namespace benchmarks
