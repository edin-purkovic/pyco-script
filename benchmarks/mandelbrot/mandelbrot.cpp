// benchmarks/mandelbrot/mandelbrot.cpp - the mandelbrot's C++ references (runner/benchmarks.h). Its float64 arithmetic
// is unchecked in Pyco Script as in C++, and built with -ffp-contract=off as the library is, so the checked reference
// checks only its two counters' adds.

#include "runner/benchmarks.h"

namespace benchmarks
{
    static BENCHMARK_NOINLINE int32_t _mandelbrot(int32_t size)
    {
        int32_t inside = 0;
        for (int32_t y = 0; y < size; y++)
        {
            for (int32_t x = 0; x < size; x++)
            {
                double cr = static_cast<double>(x) * 3.0 / static_cast<double>(size) - 2.0;
                double ci = static_cast<double>(y) * 2.0 / static_cast<double>(size) - 1.0;
                double zr = 0;
                double zi = 0;
                int32_t iteration = 0;
                while (iteration < 100 && zr * zr + zi * zi <= 4.0)
                {
                    double next = zr * zr - zi * zi + cr;
                    zi = 2.0 * zr * zi + ci;
                    zr = next;
                    iteration++;
                }
                inside += iteration == 100 ? 1 : 0;
            }
        }
        return inside;
    }

    static BENCHMARK_NOINLINE bool _mandelbrot_checked(int32_t size, int32_t *result)
    {
        int32_t inside = 0;
        for (int32_t y = 0; y < size; y++)
        {
            for (int32_t x = 0; x < size; x++)
            {
                double cr = static_cast<double>(x) * 3.0 / static_cast<double>(size) - 2.0;
                double ci = static_cast<double>(y) * 2.0 / static_cast<double>(size) - 1.0;
                double zr = 0;
                double zi = 0;
                int32_t iteration = 0;
                while (iteration < 100 && zr * zr + zi * zi <= 4.0)
                {
                    double next = zr * zr - zi * zi + cr;
                    zi = 2.0 * zr * zi + ci;
                    zr = next;
                    if (!add_checked(iteration, 1, &iteration))
                    {
                        return false;
                    }
                }
                if (iteration == 100 && !add_checked(inside, 1, &inside))
                {
                    return false;
                }
            }
        }
        *result = inside;
        return true;
    }

    uint64_t mandelbrot(const int32_t *arguments)
    {
        return bits_of(_mandelbrot(arguments[0]));
    }

    bool mandelbrot_checked(const int32_t *arguments, uint64_t *result)
    {
        int32_t value = 0;
        bool fits = _mandelbrot_checked(arguments[0], &value);
        *result = bits_of(value);
        return fits;
    }
} // namespace benchmarks
