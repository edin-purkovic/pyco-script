// benchmarks/runner/fixtures.cpp - the references of the runner's self-test (run_benchmarks.cpp,
// the_runner_reports_a_wrong_benchmark): one that gives its input, and one that gives 7 whatever its input, as a
// reference folded on a constant would.

#include "runner/benchmarks.h"

namespace benchmarks
{
    uint64_t identity(const int32_t *arguments)
    {
        return bits_of(arguments[0]);
    }

    bool identity_checked(const int32_t *arguments, uint64_t *result)
    {
        *result = bits_of(arguments[0]);
        return true;
    }

    uint64_t constant(const int32_t *arguments)
    {
        static_cast<void>(arguments);
        return 7;
    }

    bool constant_checked(const int32_t *arguments, uint64_t *result)
    {
        static_cast<void>(arguments);
        *result = 7;
        return true;
    }
} // namespace benchmarks
