// test_host/test_host.cpp - the runner's test host (test_host.h).

#include "test_host.h"

#include <pyco-script/src/api/api.h>
#include <pyco-script/src/internal.h>

#include <string.h>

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
            {nullptr, "run_batch", host::later_kind_t::function}, {nullptr, "happened", host::later_kind_t::event}, {nullptr, "turns", host::later_kind_t::coroutine}, {nullptr, "never", host::later_kind_t::coroutine},
            {nullptr, "keep", host::later_kind_t::coroutine},     {nullptr, "kept", host::later_kind_t::coroutine},
        };

        // ---- a run's objects and its log ----------------------------------------------------------------------------

        void begin(run_t *run)
        {
            core::clear(&run->values);
            core::clear(&run->log.bytes);
            core::clear(&run->lines);
        }

        void destroy(run_t *run)
        {
            core::destroy(&run->values);
            core::destroy(&run->log.bytes);
            core::destroy(&run->lines);
        }

        core::string_view_t line(const run_t *run, uint32_t index)
        {
            return core::slice(core::view(&run->log), index == 0 ? 0 : run->lines.data[index - 1], run->lines.data[index]);
        }

        bool same(const run_t *one, const run_t *other)
        {
            return one->values.count == other->values.count && (one->values.count == 0 || memcmp(one->values.data, other->values.data, sizeof(int32_t) * one->values.count) == 0) && one->lines.count == other->lines.count &&
                   (one->lines.count == 0 || memcmp(one->lines.data, other->lines.data, sizeof(uint32_t) * one->lines.count) == 0) && core::equal(core::view(&one->log), core::view(&other->log));
        }

        // ---- its functions ------------------------------------------------------------------------------------------

        static run_t *_run_of(host_call_t *call)
        {
            run_t *run = static_cast<run_t *>(user_data(call));
            PYCO_SCRIPT_ASSERT(run != nullptr, "a run of the test host's as its context's `user_data`");
            return run;
        }

        static void _give_int(host_call_t *call, int32_t value)
        {
            give(call, 0, {.type = value_type_t::int32, .as = {.int32 = value}});
        }

        // `value`, which an int's own arithmetic would trap on, wrapped.
        static int32_t _wrapped(int64_t value)
        {
            return static_cast<int32_t>(static_cast<uint32_t>(static_cast<uint64_t>(value)));
        }

        // The number of the object that is the first argument, or null for a handle no object has.
        static int32_t *_number_of(host_call_t *call)
        {
            run_t *run = _run_of(call);
            uint64_t serial = argument(call, 0, value_type_t::uint64).uint64;
            return serial > 0 && serial <= run->values.count ? &run->values.data[serial - 1] : nullptr;
        }

        static void _make(host_call_t *call, void *)
        {
            run_t *run = _run_of(call);
            bool kept = core::push(&run->values, argument(call, 0, value_type_t::int32).int32);
            PYCO_SCRIPT_ASSERT(kept, "room for an object");
            PYCO_SCRIPT_UNUSED(kept); // checked by the assert only
            give(call, 0, {.type = value_type_t::uint64, .as = {.uint64 = run->values.count}});
        }

        static void _find(host_call_t *call, void *)
        {
            int32_t serial = argument(call, 0, value_type_t::int32).int32;
            bool made = serial > 0 && static_cast<uint32_t>(serial) <= _run_of(call)->values.count;
            optional_t<object_t> found = {.held = {.serial = made ? static_cast<uint64_t>(serial) : 0}, .present = made};
            give_bytes(call, 0, &found, sizeof(found));
        }

        static void _square(host_call_t *call, void *)
        {
            int64_t value = argument(call, 0, value_type_t::int32).int32;
            _give_int(call, _wrapped(value * value));
        }

        static void _log(host_call_t *call, void *)
        {
            run_t *run = _run_of(call);
            const string_t *given = static_cast<const string_t *>(argument_bytes(call, 0, sizeof(string_t)));
            text_t text = given == nullptr ? text_t{} : text_of(*given);
            bool kept = core::append(&run->log, {.data = text.data, .length = text.length}) && core::push(&run->lines, run->log.bytes.count);
            PYCO_SCRIPT_ASSERT(kept, "room for a line of the log");
            PYCO_SCRIPT_UNUSED(kept); // checked by the assert only
        }

        static void _refuse(host_call_t *call, void *trap)
        {
            raise(call, *static_cast<const host_trap_t *>(trap));
        }

        static void _value(host_call_t *call, void *)
        {
            const int32_t *number = _number_of(call);
            _give_int(call, number == nullptr ? 0 : *number);
        }

        static void _set_value(host_call_t *call, void *)
        {
            int32_t *number = _number_of(call);
            int32_t value = argument(call, 1, value_type_t::int32).int32;
            if (number != nullptr)
            {
                *number = value;
            }
        }

        static void _serial(host_call_t *call, void *)
        {
            _give_int(call, _wrapped(static_cast<int64_t>(argument(call, 0, value_type_t::uint64).uint64)));
        }

        static void _doubled(host_call_t *call, void *)
        {
            const int32_t *number = _number_of(call);
            _give_int(call, number == nullptr ? 0 : _wrapped(2 * int64_t{*number}));
        }

        static function_row_t _row(const char *name, const char *signature, effect_t effect, void (*called)(host_call_t *call, void *function_data))
        {
            return {.name = name, .signature = signature, .parameters = nullptr, .parameter_count = 0, .results = nullptr, .result_count = 0, .called = called, .function_data = nullptr, .effect = effect, .traps = nullptr, .trap_count = 0};
        }

        bool offer(host_t *host, host_trap_t *refused)
        {
            module_t test = add_module(host, "test");
            add_constant(test, "LIMIT", LIMIT);
            add_enum<level_t>(test, "level", {{"low", level_t::low}, {"high", level_t::high}});
            add_handle<object_t>(test, "object");
            add_type(test, "particle", {field("position", &particle_t::position), field("velocity", &particle_t::velocity)});
            *refused = add_trap(test, "refused");
            const function_row_t functions[] = {
                _row("make", "function(value int) test.object", effect_t::writes, _make), _row("find", "function(serial int) ?test.object", effect_t::reads, _find), _row("square", "function(value int) int", effect_t::pure, _square),
                _row("log", "function(text string)", effect_t::writes, _log),
            };
            for (const function_row_t &function : functions)
            {
                add_function(test, &function);
            }
            function_row_t refuse = _row("refuse", "function()", effect_t::writes, _refuse);
            refuse.function_data = refused;
            refuse.traps = refused;
            refuse.trap_count = 1;
            add_function(test, &refuse);
            const function_row_t doubled = _row("doubled", "function(object test.object) int", effect_t::reads, _doubled);
            add_method(test, &doubled);
            const property_row_t value = {.name = "value", .get = _row(nullptr, "function(object test.object) int", effect_t::reads, _value), .set = _row(nullptr, "function(object test.object, value int)", effect_t::writes, _set_value)};
            add_property(test, &value);
            const property_row_t serial = {.name = "serial", .get = _row(nullptr, "function(object test.object) int", effect_t::pure, _serial), .set = {}};
            add_property(test, &serial);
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
            static host_trap_t refused = {};
            bool kept = offer(host, &refused);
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
