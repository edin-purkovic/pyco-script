#pragma once
// differential/host_bridge.h - an oracle's call of a host's function, made as the VM makes it (plans/007-boundary 02
// B9): the caller each oracle is given (host_caller.h), over a context of its own and the program's functions as the
// host gave them, so one function serves the VM and both oracles, and each run has its own context's `user_data`.

#include "differential.h"

#include "host_caller/host_caller.h"

#include <pyco-script/src/api/api.h>

namespace pyco_script
{
    namespace differential
    {
        struct host_bridge_t
        {
            context_t context; // the public header's, whose `user_data` a host's function asks for
            host_caller::caller_t caller; // what the oracle's limits hold
            const allocator_t *allocator;
            const bytecode::verified_program_t *program;
            // The program with each enum of integers alone read as its integer, by which an argument is made: a program
            // no compiler wrote may pass a value that is no case, and the VM hands the host what it is given.
            bytecode::verified_program_t caseless;
            uint32_t calls;
            // How the last call that ended a run did, as the context says it (vm.h).
            uint32_t host_trap;
            vm::breach_t breach;
            uint32_t breach_value;
        };

        // A bridge to `program`'s host, whose functions are given (`bytecode::host_functions_given`). It stays where it
        // is while its caller is used. `user_data` is its context's, the run's own. False when the allocator refused.
        [[nodiscard]] bool make_bridge(const allocator_t *allocator, const bytecode::verified_program_t *program, host_bridge_t *bridge, void *user_data = nullptr);
        void destroy(host_bridge_t *bridge);
        hosted_end_t end_of(const host_bridge_t *bridge);

        // The `entry` of `ir` interpreted and then run as `run_alike` runs it, with the host of `hosted`, whose `ends`
        // say how. `*trap` is what ended it.
        [[nodiscard]] compared_t hosted_alike(const allocator_t *allocator, const ir::program_t *ir, const source::registry_t *registry, uint32_t entry, const interpreter::limits_t &limits, compared_host_t *hosted,
                                              core::string_builder_t *difference, bytecode::trap_t *trap, core::view_t<const ir::function_t> plain = {});
    } // namespace differential
} // namespace pyco_script
