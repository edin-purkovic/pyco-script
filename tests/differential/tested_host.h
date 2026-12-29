#pragma once
// differential/tested_host.h - the runner's test host in a comparison (docs/language/README, "The runner's test host"):
// each run of a program has the objects and the log of its own (test_host::run_t), and they are held alike.

#include "differential.h"

#include "test_host/test_host.h"

namespace pyco_script
{
    namespace differential
    {
        struct tested_host_t
        {
            compared_host_t hosted; // what `interpret` and `run_alike` are given
            test_host::run_t runs[HOSTED_RUNS];
            uint32_t begun; // a bit for each run begun since the interpreter's
            test_host::run_t kept; // what one level's left, where `keeps`
            bool keeps;
        };

        // Ready for a program's runs, and for the next's after them. It stays where it is until it is destroyed.
        void make_tested_host(tested_host_t *tested);
        void destroy(tested_host_t *tested);
        // The test host's functions given to a program that was compiled with it; false when the allocator refuses.
        [[nodiscard]] bool give_tested(bytecode::verified_program_t *program, void *user = nullptr);
    } // namespace differential
} // namespace pyco_script
