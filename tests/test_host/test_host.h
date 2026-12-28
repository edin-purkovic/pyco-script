#pragma once
// test_host/test_host.h - the runner's test host (docs/language/README, "The runner's test host"): the module `test`,
// offered through pyco_script.h alone, as a game offers its own (plans/007-boundary Y7). What this version can't use
// yet, what coroutines wait for, is known by name through `api::add_later`, so an example that reaches one ends
// `unsupported` by what it waits for.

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

        // What a use of `@test_range`, `@test_note` and `@test_level` holds.
        struct range_t
        {
            float32_t low;
            float32_t high;
        };
        struct note_t
        {
            string_t text;
        };
        struct level_note_t
        {
            level_t value;
        };

        constexpr int32_t LIMIT = 100; // `test.LIMIT`

        // What the runner expects of an example, as its host does (docs/language/20 "Entry points"): for the suites
        // that hand it to the check themselves. `main` by its name, and each function that carries `@test_entry`.
        constexpr host::expected_t MAIN[] = {{.name = {.data = "main", .length = 4}, .signature = {.data = "function()", .length = 10}, .shown = {.data = "function()", .length = 10}, .any_results = true, .required = true, .annotated = false},
                                             {.name = {.data = "test_entry", .length = 10}, .signature = {.data = "function()", .length = 10}, .shown = {.data = "function()", .length = 10}, .any_results = false, .required = false, .annotated = true}};

        // What `test` holds in one run of a program: its objects' numbers, the first's serial 1, its log and the events
        // it was told. A run's context has it as its `user_data`, so each engine's run of a program has its own, and
        // they are compared.
        struct run_t
        {
            core::array_t<int32_t> values;
            core::string_builder_t log;    // its lines, one after the other
            core::array_t<uint32_t> lines; // where each ends
            // The events in their order, as a tag lists them, each a call's text form.
            core::string_builder_t emitted;
        };

        void begin(run_t *run); // with no object, an empty log and no event, whatever it held
        void destroy(run_t *run);
        core::string_view_t line(const run_t *run, uint32_t index);
        // Whether two runs wrote the same log, emitted the same events and left the same objects.
        bool same(const run_t *one, const run_t *other);

        // `test` added to `host`, with its trap in `*refused`, which stays where it is for as long as a program that
        // calls `test.refuse` runs; false when a declaration was refused.
        bool offer(host_t *host, host_trap_t *refused);

        // The one every compile of the suites is given, made at its first use and never destroyed, as a game's is; and
        // what it declares, for those that compile through the library's own stages.
        host_t *shared();
        const host::declarations_t *declarations();
    } // namespace test_host
} // namespace pyco_script
