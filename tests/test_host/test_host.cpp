// test_host/test_host.cpp - the runner's test host (test_host.h).

#include "test_host.h"

#include <pyco-script/src/api/api.h>
#include <pyco-script/src/internal.h>

namespace pyco_script
{
    namespace test_host
    {
        // A name of README's table that this version can't use yet, of the module, or of its type `type`.
        struct _later_t
        {
            const char *type;
            const char *name;
            host::later_kind_t kind;
        };

        static constexpr _later_t _LATER[] = {
            {"object", "value", host::later_kind_t::function},    {"object", "serial", host::later_kind_t::function}, {"object", "doubled", host::later_kind_t::function}, {nullptr, "make", host::later_kind_t::function},
            {nullptr, "find", host::later_kind_t::function},      {nullptr, "square", host::later_kind_t::function},  {nullptr, "log", host::later_kind_t::function},      {nullptr, "refuse", host::later_kind_t::function},
            {nullptr, "run_batch", host::later_kind_t::function}, {nullptr, "happened", host::later_kind_t::event},   {nullptr, "turns", host::later_kind_t::coroutine},   {nullptr, "never", host::later_kind_t::coroutine},
            {nullptr, "keep", host::later_kind_t::coroutine},     {nullptr, "kept", host::later_kind_t::coroutine},
        };

        bool offer(host_t *host)
        {
            module_t test = add_module(host, "test");
            add_constant(test, "LIMIT", LIMIT);
            add_enum<level_t>(test, "level", {{"low", level_t::low}, {"high", level_t::high}});
            add_handle<object_t>(test, "object");
            add_type(test, "particle", {field("position", &particle_t::position), field("velocity", &particle_t::velocity)});
            bool kept = is_valid(host);
            for (const _later_t &later : _LATER)
            {
                kept = kept && api::add_later(test, later.type, later.name, later.kind);
            }
            return kept;
        }

        static host_t *_made()
        {
            host_t *host = create_host(heap_allocator());
            bool kept = offer(host);
            PYCO_SCRIPT_ASSERT(kept, "the test host's declarations taken");
            PYCO_SCRIPT_UNUSED(kept); // checked by the assert only
            return host;
        }

        static host::declarations_t _declared()
        {
            host::close(&shared()->registry);
            return host::declarations(&shared()->registry);
        }

        host_t *shared()
        {
            static host_t *const HOST = _made();
            return HOST;
        }

        const host::declarations_t *declarations()
        {
            static const host::declarations_t DECLARED = _declared();
            return &DECLARED;
        }
    } // namespace test_host
} // namespace pyco_script
