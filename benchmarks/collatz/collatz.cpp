// benchmarks/collatz/collatz.cpp - collatz's C++ references (runner/benchmarks.h).

#include "runner/benchmarks.h"

namespace benchmarks
{
    static BENCHMARK_NOINLINE int32_t _collatz(int32_t limit)
    {
        int32_t best = 0;
        int32_t best_length = 0;
        for (int32_t start = 1; start < limit; start++)
        {
            int64_t value = start;
            int32_t length = 1;
            while (value != 1)
            {
                value = value % 2 == 0 ? value / 2 : 3 * value + 1;
                length++;
            }
            if (length > best_length)
            {
                best_length = length;
                best = start;
            }
        }
        return best;
    }

    static BENCHMARK_NOINLINE bool _collatz_checked(int32_t limit, int32_t *result)
    {
        int32_t best = 0;
        int32_t best_length = 0;
        for (int32_t start = 1; start < limit; start++)
        {
            int64_t value = start;
            int32_t length = 1;
            while (value != 1)
            {
                int64_t remainder = 0;
                if (!remainder_checked(value, int64_t{2}, &remainder))
                {
                    return false;
                }
                if (remainder == 0)
                {
                    if (!divide_checked(value, int64_t{2}, &value))
                    {
                        return false;
                    }
                }
                else if (!mul_checked(int64_t{3}, value, &value) || !add_checked(value, int64_t{1}, &value))
                {
                    return false;
                }
                if (!add_checked(length, 1, &length))
                {
                    return false;
                }
            }
            if (length > best_length)
            {
                best_length = length;
                best = start;
            }
        }
        *result = best;
        return true;
    }

    uint64_t collatz(const int32_t *arguments)
    {
        return bits_of(_collatz(arguments[0]));
    }

    bool collatz_checked(const int32_t *arguments, uint64_t *result)
    {
        int32_t value = 0;
        bool fits = _collatz_checked(arguments[0], &value);
        *result = bits_of(value);
        return fits;
    }
} // namespace benchmarks
