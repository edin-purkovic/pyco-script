#pragma once
// differential/host_bridge.h - an oracle's call of a host's function, made as the VM makes it (plans/007-boundary 02
// B9): the caller each oracle is given (host_caller.h), over a context of its own and the program's functions as the
// host gave them, so one function serves the VM and both oracles, and each run has its own context's `user_data`.

#include "differential.h"

#include "host_caller/host_caller.h"

#include <pyco-script/src/vm/vm.h>

namespace pyco_script
{
    namespace differential
    {
        struct host_bridge_t
        {
            vm::context_t machine;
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
        // is while its caller is used. False when the allocator refused.
        [[nodiscard]] bool make_bridge(const allocator_t *allocator, const bytecode::verified_program_t *program, host_bridge_t *bridge);
        void destroy(host_bridge_t *bridge);

        // What a host gives the functions a program calls of it, `user` its own.
        using given_host_t = void (*)(bytecode::verified_program_t *program, void *user);

        // The `entry` of `ir` run by the interpreter, then on the bytecode the IR generates by the evaluator and by the
        // VM, each calling the same functions, `give`'s, through a context of its own, held alike as `run_alike` holds
        // them: that generates before anything runs, since a host's function is called through the program's. `*trap`,
        // `*host_trap` and `*breach` say how the entry ended, the last two with the bridge's words.
        [[nodiscard]] compared_t hosted_alike(const allocator_t *allocator, const ir::program_t *ir, const source::registry_t *registry, uint32_t entry, const interpreter::limits_t &limits, given_host_t give, void *user,
                                              core::string_builder_t *difference, bytecode::trap_t *trap, uint32_t *host_trap, vm::breach_t *breach, core::view_t<const ir::function_t> plain = {});
    } // namespace differential
} // namespace pyco_script
