// benchmarks/fib/fib.cpp - fib's C++ references (runner/benchmarks.h). clang -O3 keeps one of the plain one's two
// calls and turns the other into a loop (the auditor's preview), so it makes about half of Pyco Script's calls; the
// third, fib_both_calls, recurses through a pointer it can't see into, and so makes them all.

#include "runner/benchmarks.h"

namespace benchmarks
{
    static BENCHMARK_NOINLINE int32_t _fib(int32_t n)
    {
        return n < 2 ? n : _fib(n - 1) + _fib(n - 2);
    }

    static BENCHMARK_NOINLINE bool _fib_checked(int32_t n, int32_t *result)
    {
        if (n < 2)
        {
            *result = n;
            return true;
        }
        int32_t minus_one = 0;
        int32_t minus_two = 0;
        int32_t first = 0;
        int32_t second = 0;
        return sub_checked(n, 1, &minus_one) && sub_checked(n, 2, &minus_two) && _fib_checked(minus_one, &first) && _fib_checked(minus_two, &second) && add_checked(first, second, result);
    }

    uint64_t fib(const int32_t *arguments)
    {
        return bits_of(_fib(arguments[0]));
    }

    bool fib_checked(const int32_t *arguments, uint64_t *result)
    {
        int32_t value = 0;
        bool fits = _fib_checked(arguments[0], &value);
        *result = bits_of(value);
        return fits;
    }

    int32_t fib_both_calls_of(int32_t n)
    {
        return n < 2 ? n : fib_self(n - 1) + fib_self(n - 2);
    }

    uint64_t fib_both_calls(const int32_t *arguments)
    {
        return bits_of(fib_self(arguments[0]));
    }
} // namespace benchmarks
