#pragma once
// differential/drawn_host.h - a host for programs no one wrote one for (plans/007-boundary 02): one function that
// serves every function of a program's host, giving each result and each value it is lent something drawn, of its type
// or, as often as asked, not. What it draws is a function of its seed, the function called and the numbers passed, so
// each engine that runs the program is answered alike.

#include <pyco-script/src/vm/vm.h>

namespace pyco_script
{
    namespace differential
    {
        struct drawn_host_t
        {
            uint64_t seed;
            // Of 256: how often a value is one its type does not hold; and how often a call breaks something else, a
            // result not given or given twice or as another type, a trap raised, its own, another's or for want of
            // memory, an entry started.
            uint32_t wrong_values;
            uint32_t broken_calls;
        };

        // Every function of its host's that `program` calls, given to `host`, which lives as long as the program runs.
        void give_drawn_host(bytecode::verified_program_t *program, const drawn_host_t *host);
    } // namespace differential
} // namespace pyco_script
