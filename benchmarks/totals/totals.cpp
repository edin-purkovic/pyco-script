// benchmarks/totals/totals.cpp - totals' C++ references (runner/benchmarks.h): the same struct of four fields, a local
// of the walk's, over the same 4,096 numbers in a heap-owned array, grown by doubling as the VM's array grows. C++
// keeps the four in registers, and the plain one may take several numbers at once. The checked reference holds every
// addition and the store's index as Pyco Script does; a walk's sum is under 2^30, so none traps.

#include "runner/benchmarks.h"

#include <stdlib.h>

namespace benchmarks
{
    constexpr int32_t _COUNT = 4096;

    struct _summary_t
    {
        int32_t count;
        int32_t sum;
        int32_t least;
        int32_t greatest;
    };

    static BENCHMARK_NOINLINE bool _drawn(int32_t **numbers, int32_t *length)
    {
        uint32_t drawn = 2463534242u;
        int32_t room = 0;
        for (*length = 0; *length < _COUNT; (*length)++)
        {
            if (*length == room)
            {
                room = room == 0 ? 8 : room * 2;
                auto *grown = static_cast<int32_t *>(realloc(*numbers, sizeof(int32_t) * static_cast<uint32_t>(room)));
                if (grown == nullptr)
                {
                    return false;
                }
                *numbers = grown;
            }
            drawn = (drawn ^ (drawn >> 15)) * 2654435769u;
            (*numbers)[*length] = static_cast<int32_t>(drawn >> 14);
        }
        return true;
    }

    template <bool checked>
    static BENCHMARK_NOINLINE bool _walked(int32_t *numbers, int32_t length, int32_t n, uint32_t *result)
    {
        uint32_t h = 2166136261u;
        for (int32_t walk = 0; walk < n; walk++)
        {
            _summary_t kept = {0, 0, 1000000, -1};
            for (int32_t index = 0; index < length; index++)
            {
                const int32_t number = numbers[index];
                if (checked)
                {
                    if (!add_checked(kept.count, 1, &kept.count) || !add_checked(kept.sum, number, &kept.sum))
                    {
                        return false;
                    }
                }
                else
                {
                    kept.count += 1;
                    kept.sum += number;
                }
                if (number < kept.least)
                {
                    kept.least = number;
                }
                if (number > kept.greatest)
                {
                    kept.greatest = number;
                }
            }
            if (checked && (kept.count == 0 || kept.sum < 0 || kept.least < 0 || kept.greatest < 0))
            {
                return false;
            }
            const int32_t at = walk % kept.count;
            if (checked && at >= length)
            {
                return false;
            }
            numbers[at] = kept.sum & 262143;
            h = (h ^ static_cast<uint32_t>(kept.sum)) * 16777619u;
            h = (h ^ static_cast<uint32_t>(kept.least)) * 16777619u;
            h = (h ^ static_cast<uint32_t>(kept.greatest)) * 16777619u;
        }
        *result = h;
        return true;
    }

    template <bool checked>
    static bool _totals(const int32_t *arguments, uint64_t *result)
    {
        int32_t *numbers = nullptr;
        int32_t length = 0;
        uint32_t h = 0;
        const bool held = _drawn(&numbers, &length) && _walked<checked>(numbers, length, arguments[0], &h);
        free(numbers);
        *result = h;
        return held;
    }

    uint64_t totals(const int32_t *arguments)
    {
        uint64_t result = 0;
        return _totals<false>(arguments, &result) ? result : 0;
    }

    bool totals_checked(const int32_t *arguments, uint64_t *result)
    {
        return _totals<true>(arguments, result);
    }
} // namespace benchmarks
