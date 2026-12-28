#pragma once
// test_host/test_host.h - the runner's test host (docs/language/README, "The runner's test host"): the module `test`,
// offered through pyco_script.h alone, as a game offers its own (plans/007-boundary Y7). What this version can't use
// yet, its functions, its object's members, its event and what coroutines wait for, is known by name through
// `api::add_later`, so an example that reaches one ends `unsupported` by what it waits for.

#include <pyco-script/src/host/host.h>

#include <pyco-script/pyco_script.h>

namespace pyco_script
{
    namespace test_host
    {
        // `test.object`: the object's serial.
        struct object_t
        {
            uint64_t serial;
        };

        // `test.level`
        enum class level_t : uint8_t
        {
            low = 0,
            high,
        };

        // `test.particle`
        struct particle_t
        {
            vector3_t position;
            vector3_t velocity;
        };

        constexpr int32_t LIMIT = 100; // `test.LIMIT`

        // `test` added to `host`; false when a declaration was refused.
        bool offer(host_t *host);

        // The one every compile of the suites is given, made at its first use and never destroyed, as a game's is; and
        // what it declares, for those that compile through the library's own stages.
        host_t *shared();
        const host::declarations_t *declarations();
    } // namespace test_host
} // namespace pyco_script
