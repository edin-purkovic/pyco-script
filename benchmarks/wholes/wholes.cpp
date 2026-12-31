// benchmarks/wholes/wholes.cpp - wholes' C++ references (runner/benchmarks.h): the same three arrays of 4,096,
// heap-owned, and the same five walks over them, each a loop of its own. The plain one may take several ints at once,
// never the floats' sum, whose order is the program's (built with -ffp-contract=off, without fast math). The checked
// reference holds every addition as Pyco Script does; a walk's sum is under 2^31, so none traps.

#include "runner/benchmarks.h"

#include <stdlib.h>
#include <string.h>

namespace benchmarks
{
    constexpr int32_t _COUNT = 4096;

    struct _arrays_t
    {
        int32_t numbers[_COUNT];
        float heights[_COUNT];
        int32_t marks[_COUNT];
    };

    static uint32_t _bits(float value)
    {
        uint32_t bits = 0;
        memcpy(&bits, &value, sizeof(bits));
        return bits;
    }

    template <bool checked>
    static BENCHMARK_NOINLINE bool _wholes(int32_t n, uint32_t *result)
    {
        _arrays_t *arrays = static_cast<_arrays_t *>(malloc(sizeof(_arrays_t)));
        if (arrays == nullptr)
        {
            return false;
        }
        uint32_t drawn = 2463534242u;
        for (int32_t index = 0; index < _COUNT; index++)
        {
            drawn = (drawn ^ (drawn >> 15)) * 2654435769u;
            arrays->numbers[index] = static_cast<int32_t>(drawn >> 14);
            arrays->heights[index] = static_cast<float>(static_cast<int32_t>(drawn >> 20)) * 0.25f;
            arrays->marks[index] = 0;
        }
        uint32_t h = 2166136261u;
        bool held = true;
        for (int32_t walk = 0; walk < n && held; walk++)
        {
            BENCHMARK_BARRIER();
            int32_t sum = 0;
            for (int32_t index = 0; index < _COUNT && held; index++)
            {
                if (checked)
                {
                    held = add_checked(sum, arrays->numbers[index], &sum);
                }
                else
                {
                    sum += arrays->numbers[index];
                }
            }
            int32_t least = arrays->numbers[0];
            for (int32_t index = 0; index < _COUNT; index++)
            {
                least = arrays->numbers[index] < least ? arrays->numbers[index] : least;
            }
            float highest = arrays->heights[0];
            for (int32_t index = 0; index < _COUNT; index++)
            {
                highest = arrays->heights[index] > highest ? arrays->heights[index] : highest;
            }
            float total = 0.0f;
            for (int32_t index = 0; index < _COUNT; index++)
            {
                total += arrays->heights[index];
            }
            for (int32_t index = 0; index < _COUNT; index++)
            {
                arrays->marks[index] = walk;
            }
            const int32_t at = walk & 4095;
            arrays->numbers[at] = (sum ^ least) & 262143;
            arrays->heights[at] = highest * 0.5f;
            int32_t marked = sum + arrays->marks[at];
            if (checked && held)
            {
                held = add_checked(sum, arrays->marks[at], &marked);
            }
            h = (h ^ static_cast<uint32_t>(marked)) * 16777619u;
            h = (h ^ _bits(total)) * 16777619u;
        }
        free(arrays);
        *result = h;
        return held;
    }

    uint64_t wholes(const int32_t *arguments)
    {
        uint32_t value = 0;
        return _wholes<false>(arguments[0], &value) ? value : UINT64_MAX;
    }

    bool wholes_checked(const int32_t *arguments, uint64_t *result)
    {
        uint32_t value = 0;
        const bool made = _wholes<true>(arguments[0], &value);
        *result = value;
        return made;
    }
} // namespace benchmarks
