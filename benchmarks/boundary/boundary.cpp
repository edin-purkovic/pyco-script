// benchmarks/boundary/boundary.cpp - the boundary's C++ counterparts (runner/benchmarks.h): calls across translation
// units, noinline, that a host's call through pyco_script.h is set beside.

#include "runner/benchmarks.h"

namespace benchmarks
{
    BENCHMARK_NOINLINE int32_t nothing()
    {
        return 0;
    }

    BENCHMARK_NOINLINE void four(int32_t a, int32_t b, int32_t c, int32_t d, int32_t *first, int32_t *second)
    {
        *first = a + b;
        *second = c + d;
    }
} // namespace benchmarks
