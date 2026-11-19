// benchmarks/particles/particles.cpp - the particles' C++ references (runner/benchmarks.h): 10,000 structs of two
// three-float vectors, each step's update a multiply and an add per component, as Pyco Script's `velocity * dt` and
// `+=` round them, built with -ffp-contract=off as the library is, then FNV-1a over the positions' bits. Its float
// arithmetic is unchecked in Pyco Script as in C++, and its integer operations can't trap (a remainder by a constant,
// the loops' counters bounded by the array's length), so the checked reference fails only where the array can't be
// made, where Pyco Script traps out of memory.

#include "runner/benchmarks.h"

#include <stdlib.h>
#include <string.h>

namespace benchmarks
{
    static constexpr int32_t _COUNT = 10000;

    struct _particle_t
    {
        float position[3];
        float velocity[3];
    };

    static uint32_t _bits(float value)
    {
        uint32_t bits = 0;
        memcpy(&bits, &value, sizeof(bits));
        return bits;
    }

    static BENCHMARK_NOINLINE bool _particles(int32_t steps, uint32_t *result)
    {
        auto *items = static_cast<_particle_t *>(malloc(sizeof(_particle_t) * _COUNT));
        if (items == nullptr)
        {
            return false;
        }
        for (int32_t index = 0; index < _COUNT; index++)
        {
            items[index].position[0] = static_cast<float>(index) * 0.5f;
            items[index].position[1] = static_cast<float>(index % 7);
            items[index].position[2] = static_cast<float>(index) * -0.25f;
            items[index].velocity[0] = static_cast<float>(index % 13) * 0.125f - 0.75f;
            items[index].velocity[1] = 1.0f;
            items[index].velocity[2] = static_cast<float>(index % 5) * 0.0625f;
        }
        float dt = 0.015625f;
        for (int32_t step = 0; step < steps; step++)
        {
            BENCHMARK_BARRIER();
            for (int32_t index = 0; index < _COUNT; index++)
            {
                for (int32_t component = 0; component < 3; component++)
                {
                    items[index].position[component] = items[index].position[component] + items[index].velocity[component] * dt;
                }
            }
        }
        uint32_t h = 2166136261u;
        for (int32_t index = 0; index < _COUNT; index++)
        {
            for (int32_t component = 0; component < 3; component++)
            {
                h = (h ^ _bits(items[index].position[component])) * 16777619u;
            }
        }
        free(items);
        *result = h;
        return true;
    }

    uint64_t particles(const int32_t *arguments)
    {
        uint32_t value = 0;
        return _particles(arguments[0], &value) ? value : UINT64_MAX;
    }

    bool particles_checked(const int32_t *arguments, uint64_t *result)
    {
        uint32_t value = 0;
        bool made = _particles(arguments[0], &value);
        *result = value;
        return made;
    }
} // namespace benchmarks
