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
            static const char *const NAMES[HOSTED_RUNS] = {"the interpreter", "the evaluator", "the VM", "the VM, moving its stacks at every call,", "the VM that charges"};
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

        static void _keep(void *user)
        {
            tested_host_t *tested = static_cast<tested_host_t *>(user);
            test_host::destroy(&tested->kept);
            tested->keeps = (tested->begun & 1u) != 0;
            tested->kept = tested->keeps ? tested->runs[0] : test_host::run_t{};
            tested->runs[0] = tested->keeps ? test_host::run_t{} : tested->runs[0];
            tested->begun = 0;
        }

        static bool _as_kept(void *user, core::string_builder_t *difference)
        {
            const tested_host_t *tested = static_cast<const tested_host_t *>(user);
            const bool begun = (tested->begun & 1u) != 0;
            const bool same = begun == tested->keeps && (!begun || test_host::same(&tested->kept, &tested->runs[0]));
            PYCO_SCRIPT_UNUSED(same || (core::append(difference, core::text("the test host was told another log or other events at one level than at the other: `")) && core::append(difference, core::view(&tested->runs[0].log)) && core::append(difference, core::text("` and `")) &&
                                        core::append(difference, core::view(&tested->runs[0].emitted)) && core::append(difference, core::text("`, against `")) && core::append(difference, core::view(&tested->kept.log)) && core::append(difference, core::text("` and `")) &&
                                        core::append(difference, core::view(&tested->kept.emitted)) && core::append(difference, core::text("`"))));
            return same;
        }

        void make_tested_host(tested_host_t *tested)
        {
            *tested = {.hosted = {.give = give_tested, .begin = _begin, .alike = _alike, .keep = _keep, .as_kept = _as_kept, .user = tested, .ends = {}}, .runs = {}, .begun = 0, .kept = {}, .keeps = false};
        }

        void destroy(tested_host_t *tested)
        {
            for (test_host::run_t &run : tested->runs)
            {
                test_host::destroy(&run);
            }
            test_host::destroy(&tested->kept);
        }
    } // namespace differential
} // namespace pyco_script
