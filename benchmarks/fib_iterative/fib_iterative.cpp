// benchmarks/fib_iterative/fib_iterative.cpp - the iterative fib's C++ references (runner/benchmarks.h). Its one
// operation is wrapping_add, which Pyco Script does not check, so the checked reference is the plain one's loop.

#include "runner/benchmarks.h"

namespace benchmarks
{
    static BENCHMARK_NOINLINE uint64_t _fib_iterative(int32_t n)
    {
        uint64_t a = 0;
        uint64_t b = 1;
        for (int32_t step = 0; step < n; step++)
        {
            uint64_t next = a + b;
            a = b;
            b = next;
        }
        return a;
    }

    uint64_t fib_iterative(const int32_t *arguments)
    {
        return _fib_iterative(arguments[0]);
    }

    bool fib_iterative_checked(const int32_t *arguments, uint64_t *result)
    {
        *result = _fib_iterative(arguments[0]);
        return true;
    }
} // namespace benchmarks
