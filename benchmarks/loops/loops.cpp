// benchmarks/loops/loops.cpp - the nested loops' C++ references (runner/benchmarks.h). clang's scalar evolution could
// close a summing loop into a formula; this one's remainder keeps it a loop, which the guard of 11-2 watches.

#include "runner/benchmarks.h"

namespace benchmarks
{
    static BENCHMARK_NOINLINE int64_t _loops(int32_t n)
    {
        int64_t total = 0;
        for (int32_t i = 0; i < n; i++)
        {
            for (int32_t j = 0; j < n; j++)
            {
                total += static_cast<int64_t>((i * j + i) % 7);
            }
        }
        return total;
    }

    static BENCHMARK_NOINLINE bool _loops_checked(int32_t n, int64_t *result)
    {
        int64_t total = 0;
        for (int32_t i = 0; i < n; i++)
        {
            for (int32_t j = 0; j < n; j++)
            {
                int32_t product = 0;
                int32_t sum = 0;
                int32_t remainder = 0;
                if (!mul_checked(i, j, &product) || !add_checked(product, i, &sum) || !remainder_checked(sum, 7, &remainder) || !add_checked(total, static_cast<int64_t>(remainder), &total))
                {
                    return false;
                }
            }
        }
        *result = total;
        return true;
    }

    uint64_t loops(const int32_t *arguments)
    {
        return bits_of(_loops(arguments[0]));
    }

    bool loops_checked(const int32_t *arguments, uint64_t *result)
    {
        int64_t value = 0;
        bool fits = _loops_checked(arguments[0], &value);
        *result = bits_of(value);
        return fits;
    }
} // namespace benchmarks
