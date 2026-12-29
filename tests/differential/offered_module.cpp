// differential/offered_module.cpp - a drawn module in a comparison (offered_module.h).

#include "offered_module.h"

#include <pyco-script/src/api/api.h>
#include <pyco-script/src/host/host.h>
#include <pyco-script/src/host/registry.h>

namespace pyco_script
{
    namespace differential
    {
        static bool _give_module(bytecode::verified_program_t *program, void *user)
        {
            return host::give_functions(program, &static_cast<const offered_module_t *>(user)->declared, nullptr);
        }

        static void *_begin_module(void *user, uint32_t run)
        {
            offered_module_t *made = static_cast<offered_module_t *>(user);
            made->begun = (run == 0 ? 0 : made->begun) | 1u << run;
            drawn_module::begin(&made->runs[run], made->allocator);
            return &made->runs[run];
        }

        static bool _modules_alike(void *user, core::string_builder_t *difference)
        {
            static const char *const NAMES[HOSTED_RUNS] = {"the interpreter", "the evaluator", "the VM", "the VM, moving its stacks at every call,", "the VM that charges"};
            const offered_module_t *made = static_cast<const offered_module_t *>(user);
            for (uint32_t run = 0; run < HOSTED_RUNS; run++)
            {
                const drawn_module::run_t &told = made->runs[run];
                const bool begun = (made->begun & 1u << run) != 0;
                if (begun && (told.refused || !drawn_module::same(&made->runs[0], &told)))
                {
                    PYCO_SCRIPT_UNUSED(core::append(difference, core::text(NAMES[run])) && core::append(difference, core::text(told.refused ? " had a call of the drawn module past its room, or refused a value" : " told the drawn module another thing than the interpreter:\n")) &&
                                       core::append(difference, {.data = told.told, .length = told.told_length}) && core::append(difference, core::text("against:\n")) && core::append(difference, {.data = made->runs[0].told, .length = made->runs[0].told_length}));
                    return false;
                }
            }
            return true;
        }

        static void _keep_module(void *user)
        {
            offered_module_t *made = static_cast<offered_module_t *>(user);
            drawn_module::destroy(&made->kept);
            made->keeps = (made->begun & 1u) != 0;
            made->kept = made->keeps ? made->runs[0] : drawn_module::run_t{};
            made->runs[0] = made->keeps ? drawn_module::run_t{} : made->runs[0];
            made->begun = 0;
        }

        static bool _module_as_kept(void *user, core::string_builder_t *difference)
        {
            const offered_module_t *made = static_cast<const offered_module_t *>(user);
            const bool begun = (made->begun & 1u) != 0;
            const drawn_module::run_t &told = made->runs[0];
            const bool same = begun == made->keeps && (!begun || drawn_module::same(&made->kept, &told));
            PYCO_SCRIPT_UNUSED(same || (core::append(difference, core::text("the drawn module was told another thing at one level than at the other:\n")) && core::append(difference, {.data = told.told, .length = told.told_length}) &&
                                        core::append(difference, core::text("against:\n")) && core::append(difference, {.data = made->kept.told, .length = made->kept.told_length})));
            return same;
        }

        bool make_offered_module(const allocator_t *allocator, const drawn_module::table_t *table, bool named_alone, offered_module_t *made, core::string_builder_t *refused)
        {
            *made = {.hosted = {.give = _give_module, .begin = _begin_module, .alike = _modules_alike, .keep = _keep_module, .as_kept = _module_as_kept, .user = made, .ends = {}}, .allocator = allocator};
            if (!drawn_module::offer(table, allocator, named_alone, &made->offered))
            {
                const text_t why = host_errors(made->offered.host);
                PYCO_SCRIPT_UNUSED(core::append(refused, core::text("the drawn module was refused: ")) && core::append(refused, {.data = why.data, .length = why.length}));
                return false;
            }
            host::close(&made->offered.host->registry);
            made->declared = host::declarations(&made->offered.host->registry);
            return true;
        }

        void destroy(offered_module_t *made)
        {
            for (drawn_module::run_t &run : made->runs)
            {
                drawn_module::destroy(&run);
            }
            drawn_module::destroy(&made->kept);
            drawn_module::destroy(&made->offered);
        }
    } // namespace differential
} // namespace pyco_script
