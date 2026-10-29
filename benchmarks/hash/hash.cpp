// benchmarks/hash/hash.cpp - the hash's C++ references (runner/benchmarks.h). Its multiply is wrapping_mul, which
// Pyco Script does not check, and `index & 255` always fits uint32, so the checked reference is the plain one's loop.

#include "runner/benchmarks.h"

namespace benchmarks
{
    static BENCHMARK_NOINLINE uint32_t _hash(int32_t count)
    {
        uint32_t h = 2166136261u;
        for (int32_t index = 0; index < count; index++)
        {
            h = (h ^ static_cast<uint32_t>(index & 255)) * 16777619u;
        }
        return h;
    }

    uint64_t hash(const int32_t *arguments)
    {
        return _hash(arguments[0]);
    }

    bool hash_checked(const int32_t *arguments, uint64_t *result)
    {
        *result = _hash(arguments[0]);
        return true;
    }
} // namespace benchmarks
