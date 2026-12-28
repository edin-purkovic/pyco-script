// benchmarks/batches/batches.cpp - batches.pyco's C++ counterparts: each a loop over the same memory, noinline and
// called across translation units as a host's system is, its float arithmetic rounded as Pyco Script's (built with
// -ffp-contract=off as the library is), and the memory they run over.

#include "batches/batches.h"

#include "runner/benchmarks.h"

#include <string.h>

using pyco_script::float32_t;

namespace benchmarks
{
    void make_particles(particle_t *particles)
    {
        for (uint32_t index = 0; index < PARTICLE_COUNT; index++)
        {
            particles[index].position = {.x = static_cast<float32_t>(index) * 0.5f, .y = static_cast<float32_t>(index % 7), .z = static_cast<float32_t>(index) * -0.25f};
            particles[index].velocity = {.x = static_cast<float32_t>(index % 13) * 0.125f - 0.75f, .y = 1.0f, .z = static_cast<float32_t>(index % 5) * 0.0625f};
        }
    }

    uint32_t hash_particles(const particle_t *particles)
    {
        uint32_t hash = 2166136261u;
        for (uint32_t index = 0; index < PARTICLE_COUNT; index++)
        {
            uint32_t bits[3];
            memcpy(bits, &particles[index].position, sizeof(bits));
            for (uint32_t component : bits)
            {
                hash = (hash ^ component) * 16777619u;
            }
        }
        return hash;
    }

    void make_chunks(chunk_t *chunks)
    {
        for (uint32_t which = 0; which < CHUNK_COUNT; which++)
        {
            for (uint32_t index = 0; index < CHUNK_ENTITIES; index++)
            {
                chunks[which].velocities[index] = {.x = 0.0f, .y = static_cast<float32_t>(which), .z = 1.0f};
                chunks[which].forces[index] = {.x = static_cast<float32_t>(index % 9) - 4.0f, .y = -9.75f, .z = static_cast<float32_t>(index) * 0.125f};
                chunks[which].masses[index] = static_cast<float32_t>(1 + index % 4);
            }
        }
    }

    // One element of a loop that does nothing: the barrier keeps the loop, as a call out would be kept.
    BENCHMARK_NOINLINE void batch_nothing(uint32_t count)
    {
        for (uint32_t index = 0; index < count; index++)
        {
            BENCHMARK_BARRIER();
        }
    }

    BENCHMARK_NOINLINE void batch_moved(particle_t *particles, uint32_t count, float32_t dt)
    {
        for (uint32_t index = 0; index < count; index++)
        {
            particles[index].position.x = particles[index].position.x + particles[index].velocity.x * dt;
            particles[index].position.y = particles[index].position.y + particles[index].velocity.y * dt;
            particles[index].position.z = particles[index].position.z + particles[index].velocity.z * dt;
        }
    }

    BENCHMARK_NOINLINE void batch_pushed(chunk_t *chunk, uint32_t count, float32_t dt)
    {
        for (uint32_t index = 0; index < count; index++)
        {
            const float32_t gain = dt / chunk->masses[index];
            chunk->velocities[index].x = chunk->velocities[index].x + chunk->forces[index].x * gain;
            chunk->velocities[index].y = chunk->velocities[index].y + chunk->forces[index].y * gain;
            chunk->velocities[index].z = chunk->velocities[index].z + chunk->forces[index].z * gain;
        }
    }

    BENCHMARK_NOINLINE void batch_updated(mover_t *movers, uint32_t count, float32_t dt)
    {
        for (uint32_t index = 0; index < count; index++)
        {
            movers[index].travelled = movers[index].travelled + movers[index].speed * dt;
        }
    }
} // namespace benchmarks
