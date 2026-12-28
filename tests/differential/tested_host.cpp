// differential/tested_host.cpp - the runner's test host in a comparison (tested_host.h).

#include "tested_host.h"

namespace pyco_script
{
    namespace differential
    {
        bool give_tested(bytecode::verified_program_t *program, void *)
        {
            return host::give_functions(program, test_host::declarations(), nullptr);
        }

        static void *_begin(void *user, uint32_t run)
        {
            tested_host_t *tested = static_cast<tested_host_t *>(user);
            tested->begun = (run == 0 ? 0 : tested->begun) | 1u << run;
            test_host::begin(&tested->runs[run]);
            return &tested->runs[run];
        }

        static bool _alike(void *user, core::string_builder_t *difference)
        {
            static const char *const NAMES[HOSTED_RUNS] = {"the interpreter", "the evaluator", "the VM", "the VM, moving its stacks at every call,"};
            const tested_host_t *tested = static_cast<const tested_host_t *>(user);
            for (uint32_t run = 1; run < HOSTED_RUNS; run++)
            {
                if ((tested->begun & 1u << run) != 0 && !test_host::same(&tested->runs[0], &tested->runs[run]))
                {
                    PYCO_SCRIPT_UNUSED(core::append(difference, core::text(NAMES[run])) && core::append(difference, core::text(" left another log, other events or other objects than the interpreter: ")) &&
                                       core::append_unsigned(difference, tested->runs[run].lines.count) && core::append(difference, core::text(" lines and ")) && core::append_unsigned(difference, tested->runs[run].values.count) &&
                                       core::append(difference, core::text(" objects, against ")) && core::append_unsigned(difference, tested->runs[0].lines.count) && core::append(difference, core::text(" and ")) &&
                                       core::append_unsigned(difference, tested->runs[0].values.count));
                    return false;
                }
            }
            return true;
        }

        void make_tested_host(tested_host_t *tested)
        {
            *tested = {.hosted = {.give = give_tested, .begin = _begin, .alike = _alike, .user = tested, .ends = {}}, .runs = {}, .begun = 0};
        }

        void destroy(tested_host_t *tested)
        {
            for (test_host::run_t &run : tested->runs)
            {
                test_host::destroy(&run);
            }
        }
    } // namespace differential
} // namespace pyco_script
