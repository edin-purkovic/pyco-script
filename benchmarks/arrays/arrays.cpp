// benchmarks/arrays/arrays.cpp - arrays' C++ references (runner/benchmarks.h): an int32 array of 1000 made at run time,
// summed by index n times, a barrier between rounds so the compiler can't take a round's sum out of the loop; an
// array grown by doubling from 4, as the VM's (06 R5), pushed to 1000 n times; and a sieve over n bools.

#include "runner/benchmarks.h"

#include <stdlib.h>

namespace benchmarks
{
    static constexpr int32_t _COUNT = 1000;

    static int32_t *_numbers()
    {
        auto *made = static_cast<int32_t *>(malloc(sizeof(int32_t) * _COUNT));
        for (int32_t index = 0; made != nullptr && index < _COUNT; index++)
        {
            made[index] = index % 3;
        }
        return made;
    }

    static BENCHMARK_NOINLINE bool _sum(int32_t n, bool checked, int32_t *result)
    {
        int32_t *values = _numbers();
        if (values == nullptr)
        {
            return false;
        }
        int32_t total = 0;
        bool fits = true;
        for (int32_t round = 0; round < n && fits; round++)
        {
            BENCHMARK_BARRIER();
            for (int32_t index = 0; index < _COUNT && fits; index++)
            {
                if (checked)
                {
                    fits = add_checked(total, values[index], &total);
                }
                else
                {
                    total += values[index];
                }
            }
        }
        free(values);
        *result = total;
        return fits;
    }

    static BENCHMARK_NOINLINE bool _pushed(int32_t n, bool checked, int32_t *result)
    {
        int32_t total = 0;
        for (int32_t round = 0; round < n; round++)
        {
            int32_t *values = nullptr;
            int32_t capacity = 0;
            for (int32_t index = 0; index < _COUNT; index++)
            {
                if (index == capacity)
                {
                    capacity = capacity < 4 ? 4 : capacity * 2;
                    auto *grown = static_cast<int32_t *>(realloc(values, sizeof(int32_t) * static_cast<uint32_t>(capacity)));
                    if (grown == nullptr)
                    {
                        free(values);
                        return false;
                    }
                    values = grown;
                }
                values[index] = index;
            }
            int32_t added = _COUNT + values[round % _COUNT];
            free(values);
            if (checked && !add_checked(total, added, &total))
            {
                return false;
            }
            total += checked ? 0 : added;
        }
        *result = total;
        return true;
    }

    static BENCHMARK_NOINLINE bool _sieve(int32_t n, bool checked, int32_t *result)
    {
        auto *composite = static_cast<bool *>(calloc(n > 0 ? static_cast<uint32_t>(n) : 1, sizeof(bool)));
        if (composite == nullptr)
        {
            return false;
        }
        int32_t count = 0;
        bool fits = true;
        for (int32_t candidate = 2; candidate < n && fits; candidate++)
        {
            if (composite[candidate])
            {
                continue;
            }
            count++;
            int32_t multiple = 0;
            fits = !checked || add_checked(candidate, candidate, &multiple);
            multiple = checked ? multiple : candidate + candidate;
            while (fits && multiple < n)
            {
                composite[multiple] = true;
                if (checked)
                {
                    fits = add_checked(multiple, candidate, &multiple);
                }
                else
                {
                    multiple += candidate;
                }
            }
        }
        free(composite);
        *result = count;
        return fits;
    }

    uint64_t sum_index(const int32_t *arguments)
    {
        int32_t total = 0;
        return _sum(arguments[0], false, &total) ? bits_of(total) : UINT64_MAX;
    }

    bool sum_index_checked(const int32_t *arguments, uint64_t *result)
    {
        int32_t total = 0;
        bool fits = _sum(arguments[0], true, &total);
        *result = bits_of(total);
        return fits;
    }

    uint64_t pushed(const int32_t *arguments)
    {
        int32_t total = 0;
        return _pushed(arguments[0], false, &total) ? bits_of(total) : UINT64_MAX;
    }

    bool pushed_checked(const int32_t *arguments, uint64_t *result)
    {
        int32_t total = 0;
        bool fits = _pushed(arguments[0], true, &total);
        *result = bits_of(total);
        return fits;
    }

    uint64_t sieve(const int32_t *arguments)
    {
        int32_t count = 0;
        return _sieve(arguments[0], false, &count) ? bits_of(count) : UINT64_MAX;
    }

    bool sieve_checked(const int32_t *arguments, uint64_t *result)
    {
        int32_t count = 0;
        bool fits = _sieve(arguments[0], true, &count);
        *result = bits_of(count);
        return fits;
    }
} // namespace benchmarks
