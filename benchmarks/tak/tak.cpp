// benchmarks/tak/tak.cpp - tak's C++ references (runner/benchmarks.h): three subtractions checked in the checked one.

#include "runner/benchmarks.h"

namespace benchmarks
{
    static BENCHMARK_NOINLINE int32_t _tak(int32_t x, int32_t y, int32_t z)
    {
        return y < x ? _tak(_tak(x - 1, y, z), _tak(y - 1, z, x), _tak(z - 1, x, y)) : z;
    }

    static BENCHMARK_NOINLINE bool _tak_checked(int32_t x, int32_t y, int32_t z, int32_t *result)
    {
        if (!(y < x))
        {
            *result = z;
            return true;
        }
        int32_t x_less = 0;
        int32_t y_less = 0;
        int32_t z_less = 0;
        int32_t first = 0;
        int32_t second = 0;
        int32_t third = 0;
        return sub_checked(x, 1, &x_less) && _tak_checked(x_less, y, z, &first) && sub_checked(y, 1, &y_less) && _tak_checked(y_less, z, x, &second) && sub_checked(z, 1, &z_less) && _tak_checked(z_less, x, y, &third) &&
               _tak_checked(first, second, third, result);
    }

    uint64_t tak(const int32_t *arguments)
    {
        return bits_of(_tak(arguments[0], arguments[1], arguments[2]));
    }

    bool tak_checked(const int32_t *arguments, uint64_t *result)
    {
        int32_t value = 0;
        bool fits = _tak_checked(arguments[0], arguments[1], arguments[2], &value);
        *result = bits_of(value);
        return fits;
    }
} // namespace benchmarks
