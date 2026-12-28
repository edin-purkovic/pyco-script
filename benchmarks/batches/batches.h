#pragma once
// benchmarks/batches/batches.h - the batches' C++ counterparts (batches.cpp) and the memory both sides run over, which
// the runner's `the_batches_are_timed` calls and holds to batches.pyco.

#include <pyco-script/pyco_script.h>

namespace benchmarks
{
    constexpr uint32_t PARTICLE_COUNT = 10000;
    constexpr uint32_t CHUNK_COUNT = 64;
    constexpr uint32_t CHUNK_ENTITIES = 256;
    constexpr uint32_t MOVER_COUNT = 1024;

    // `particles/particles.cpp`'s, as the script's own kernel makes them.
    struct particle_t
    {
        pyco_script::vector3_t position;
        pyco_script::vector3_t velocity;
    };
    // An engine's chunk: each component an array of its own.
    struct chunk_t
    {
        pyco_script::vector3_t velocities[CHUNK_ENTITIES];
        pyco_script::vector3_t forces[CHUNK_ENTITIES];
        pyco_script::float32_t masses[CHUNK_ENTITIES];
    };
    // The script's `mover`, the host's own.
    struct mover_t
    {
        pyco_script::float32_t speed;
        pyco_script::owned_t<pyco_script::string_t> name;
        pyco_script::float32_t travelled;
    };

    void make_particles(particle_t *particles);
    uint32_t hash_particles(const particle_t *particles); // FNV-1a over the positions' bits, as the kernel's
    void make_chunks(chunk_t *chunks);

    void batch_nothing(uint32_t count);
    void batch_moved(particle_t *particles, uint32_t count, pyco_script::float32_t dt);
    void batch_pushed(chunk_t *chunk, uint32_t count, pyco_script::float32_t dt);
    void batch_updated(mover_t *movers, uint32_t count, pyco_script::float32_t dt);
} // namespace benchmarks

template <> struct pyco_script::script_type<benchmarks::mover_t>
{
    static constexpr const char *NAME = "main.mover";
    static bool has_layout(const layout_check_t &check)
    {
        return has_fields(check, {field("speed", &benchmarks::mover_t::speed), field("name", &benchmarks::mover_t::name), field("travelled", &benchmarks::mover_t::travelled)});
    }
};
