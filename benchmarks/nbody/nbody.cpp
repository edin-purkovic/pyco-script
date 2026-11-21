// benchmarks/nbody/nbody.cpp - nbody's C++ references (runner/benchmarks.h): 64 bodies of a three-float position and
// velocity and a float mass, each step every pair's pull, then every position moved, each operation rounded as Pyco
// Script's `vec3` arithmetic and `math.dot` round them (`dot` as ((x*x + y*y) + z*z)), built with -ffp-contract=off as
// the library is, and `sqrtf`, correctly rounded as `math.sqrt` is; then FNV-1a over the positions' bits. Its float
// arithmetic is unchecked in Pyco Script as in C++, and its integer operations can't trap (remainders and a quotient by
// constants, the loops' counters bounded by the array's length), so the checked reference fails only where the array
// can't be made, where Pyco Script traps out of memory. The array grows by doubling from 4, as the VM's (06 R5).

#include "runner/benchmarks.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

namespace benchmarks
{
    static constexpr int32_t _BODIES = 64;

    struct _body_t
    {
        float position[3];
        float velocity[3];
        float mass;
    };

    static uint32_t _bits(float value)
    {
        uint32_t bits = 0;
        memcpy(&bits, &value, sizeof(bits));
        return bits;
    }

    static BENCHMARK_NOINLINE bool _nbody(int32_t steps, uint32_t *result)
    {
        _body_t *bodies = nullptr;
        int32_t capacity = 0;
        for (int32_t index = 0; index < _BODIES; index++)
        {
            if (index == capacity)
            {
                capacity = capacity < 4 ? 4 : capacity * 2;
                auto *grown = static_cast<_body_t *>(realloc(bodies, sizeof(_body_t) * static_cast<uint32_t>(capacity)));
                if (grown == nullptr)
                {
                    free(bodies);
                    return false;
                }
                bodies = grown;
            }
            bodies[index].position[0] = static_cast<float>(index % 8) * 1.5f;
            int32_t row = index / 8;
            bodies[index].position[1] = static_cast<float>(row) * 1.25f;
            bodies[index].position[2] = static_cast<float>(index % 5) * 0.5f;
            bodies[index].velocity[0] = static_cast<float>(index % 3) * 0.0625f;
            bodies[index].velocity[1] = static_cast<float>(index % 7) * -0.03125f;
            bodies[index].velocity[2] = 0.0f;
            bodies[index].mass = 1.0f + static_cast<float>(index % 4) * 0.25f;
        }
        float dt = 0.0078125f;
        for (int32_t step = 0; step < steps; step++)
        {
            BENCHMARK_BARRIER();
            for (int32_t i = 0; i < _BODIES; i++)
            {
                for (int32_t j = i + 1; j < _BODIES; j++)
                {
                    float d[3];
                    for (int32_t component = 0; component < 3; component++)
                    {
                        d[component] = bodies[i].position[component] - bodies[j].position[component];
                    }
                    float dot = d[0] * d[0];
                    dot = dot + d[1] * d[1];
                    dot = dot + d[2] * d[2];
                    float squared = dot + 0.015625f;
                    float distance = sqrtf(squared);
                    float magnitude = dt / (squared * distance);
                    float pulled = bodies[j].mass * magnitude;
                    float pulling = bodies[i].mass * magnitude;
                    for (int32_t component = 0; component < 3; component++)
                    {
                        bodies[i].velocity[component] = bodies[i].velocity[component] - d[component] * pulled;
                    }
                    for (int32_t component = 0; component < 3; component++)
                    {
                        bodies[j].velocity[component] = bodies[j].velocity[component] + d[component] * pulling;
                    }
                }
            }
            for (int32_t index = 0; index < _BODIES; index++)
            {
                for (int32_t component = 0; component < 3; component++)
                {
                    bodies[index].position[component] = bodies[index].position[component] + bodies[index].velocity[component] * dt;
                }
            }
        }
        uint32_t h = 2166136261u;
        for (int32_t index = 0; index < _BODIES; index++)
        {
            for (int32_t component = 0; component < 3; component++)
            {
                h = (h ^ _bits(bodies[index].position[component])) * 16777619u;
            }
        }
        free(bodies);
        *result = h;
        return true;
    }

    uint64_t nbody(const int32_t *arguments)
    {
        uint32_t value = 0;
        return _nbody(arguments[0], &value) ? value : UINT64_MAX;
    }

    bool nbody_checked(const int32_t *arguments, uint64_t *result)
    {
        uint32_t value = 0;
        bool made = _nbody(arguments[0], &value);
        *result = value;
        return made;
    }
} // namespace benchmarks
