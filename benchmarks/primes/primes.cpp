// benchmarks/primes/primes.cpp - the primes' C++ references (runner/benchmarks.h).

#include "runner/benchmarks.h"

namespace benchmarks
{
    static BENCHMARK_NOINLINE int32_t _primes(int32_t limit)
    {
        int32_t count = 0;
        for (int32_t candidate = 2; candidate < limit; candidate++)
        {
            bool prime = true;
            for (int32_t divisor = 2; divisor * divisor <= candidate; divisor++)
            {
                if (candidate % divisor == 0)
                {
                    prime = false;
                    break;
                }
            }
            count += prime ? 1 : 0;
        }
        return count;
    }

    static BENCHMARK_NOINLINE bool _primes_checked(int32_t limit, int32_t *result)
    {
        int32_t count = 0;
        for (int32_t candidate = 2; candidate < limit; candidate++)
        {
            bool prime = true;
            int32_t divisor = 2;
            int32_t square = 0;
            while (true)
            {
                if (!mul_checked(divisor, divisor, &square))
                {
                    return false;
                }
                if (square > candidate)
                {
                    break;
                }
                int32_t remainder = 0;
                if (!remainder_checked(candidate, divisor, &remainder))
                {
                    return false;
                }
                if (remainder == 0)
                {
                    prime = false;
                    break;
                }
                if (!add_checked(divisor, 1, &divisor))
                {
                    return false;
                }
            }
            if (prime && !add_checked(count, 1, &count))
            {
                return false;
            }
        }
        *result = count;
        return true;
    }

    uint64_t primes(const int32_t *arguments)
    {
        return bits_of(_primes(arguments[0]));
    }

    bool primes_checked(const int32_t *arguments, uint64_t *result)
    {
        int32_t value = 0;
        bool fits = _primes_checked(arguments[0], &value);
        *result = bits_of(value);
        return fits;
    }
} // namespace benchmarks
