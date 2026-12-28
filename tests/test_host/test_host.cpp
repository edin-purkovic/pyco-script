// test_host/test_host.cpp - the runner's test host (test_host.h).

#include "test_host.h"

#include <pyco-script/src/api/api.h>
#include <pyco-script/src/internal.h>

#include <stdio.h>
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
            {nullptr, "turns", host::later_kind_t::coroutine}, {nullptr, "never", host::later_kind_t::coroutine}, {nullptr, "keep", host::later_kind_t::coroutine}, {nullptr, "kept", host::later_kind_t::coroutine},
        };

        // ---- a run's objects and its log ----------------------------------------------------------------------------

        void begin(run_t *run)
        {
            core::clear(&run->values);
            core::clear(&run->log.bytes);
            core::clear(&run->lines);
            core::clear(&run->emitted.bytes);
        }

        void destroy(run_t *run)
        {
            core::destroy(&run->values);
            core::destroy(&run->log.bytes);
            core::destroy(&run->lines);
            core::destroy(&run->emitted.bytes);
        }

        core::string_view_t line(const run_t *run, uint32_t index)
        {
            return core::slice(core::view(&run->log), index == 0 ? 0 : run->lines.data[index - 1], run->lines.data[index]);
        }

        bool same(const run_t *one, const run_t *other)
        {
            return one->values.count == other->values.count && (one->values.count == 0 || memcmp(one->values.data, other->values.data, sizeof(int32_t) * one->values.count) == 0) && one->lines.count == other->lines.count &&
                   (one->lines.count == 0 || memcmp(one->lines.data, other->lines.data, sizeof(uint32_t) * one->lines.count) == 0) && core::equal(core::view(&one->log), core::view(&other->log)) &&
                   core::equal(core::view(&one->emitted), core::view(&other->emitted));
        }

        // ---- its functions ------------------------------------------------------------------------------------------

        static run_t *_run_of(host_call_t *call)
        {
            run_t *run = static_cast<run_t *>(user_data(call));
            PYCO_SCRIPT_ASSERT(run != nullptr, "a run of the test host's as its context's `user_data`");
            return run;
        }

        // `value`, which an int's own arithmetic would trap on, wrapped.
        static int32_t _wrapped(int64_t value)
        {
            return static_cast<int32_t>(static_cast<uint32_t>(static_cast<uint64_t>(value)));
        }

        // The number of an object, or null for a handle no object has.
        static int32_t *_number_of(host_call_t *call, object_t object)
        {
            run_t *run = _run_of(call);
            return object.serial > 0 && object.serial <= run->values.count ? &run->values.data[object.serial - 1] : nullptr;
        }

        static object_t _make(host_call_t *call, int32_t value)
        {
            run_t *run = _run_of(call);
            bool kept = core::push(&run->values, value);
            PYCO_SCRIPT_ASSERT(kept, "room for an object");
            PYCO_SCRIPT_UNUSED(kept); // checked by the assert only
            return {.serial = run->values.count};
        }

        static optional_t<object_t> _find(host_call_t *call, int32_t serial)
        {
            bool made = serial > 0 && static_cast<uint32_t>(serial) <= _run_of(call)->values.count;
            return {.held = {.serial = made ? static_cast<uint64_t>(serial) : 0}, .present = made};
        }

        static int32_t _square(int32_t value)
        {
            return _wrapped(int64_t{value} * value);
        }

        static void _log(host_call_t *call, text_t text)
        {
            run_t *run = _run_of(call);
            bool kept = core::append(&run->log, {.data = text.data, .length = text.length}) && core::push(&run->lines, run->log.bytes.count);
            PYCO_SCRIPT_ASSERT(kept, "room for a line of the log");
            PYCO_SCRIPT_UNUSED(kept); // checked by the assert only
        }

        // The event, which a tag lists as `test.happened(3)`.
        static void _happened(host_call_t *call, int32_t value)
        {
            run_t *run = _run_of(call);
            char text[32] = {};
            snprintf(text, sizeof(text), "%stest.happened(%d)", run->emitted.bytes.count > 0 ? ", " : "", value);
            bool kept = core::append(&run->emitted, core::text(text));
            PYCO_SCRIPT_ASSERT(kept, "room for an event");
            PYCO_SCRIPT_UNUSED(kept); // checked by the assert only
        }

        static int32_t _value(host_call_t *call, object_t object)
        {
            const int32_t *number = _number_of(call, object);
            return number == nullptr ? 0 : *number;
        }

        static void _set_value(host_call_t *call, object_t object, int32_t value)
        {
            int32_t *number = _number_of(call, object);
            if (number != nullptr)
            {
                *number = value;
            }
        }

        static int32_t _serial(object_t object)
        {
            return _wrapped(static_cast<int64_t>(object.serial));
        }

        static int32_t _doubled(host_call_t *call, object_t object)
        {
            const int32_t *number = _number_of(call, object);
            return number == nullptr ? 0 : _wrapped(2 * int64_t{*number});
        }

        // By a row, whose `function_data` is the trap it raises.
        static void _refuse(host_call_t *call, void *trap)
        {
            raise(call, *static_cast<const host_trap_t *>(trap));
        }

        // By a row too, for its trap: what the script's function comes to when it traps.
        static void _run_batch(host_call_t *call, void *trap)
        {
            const span_t<int32_t> all = *static_cast<const span_t<int32_t> *>(argument_bytes(call, 1, sizeof(span_t<int32_t>)));
            const int32_t step = argument(call, 2, value_type_t::int32).int32;
            const batch_value_t values[] = {{.value = {.address = all.first, .size = sizeof(int32_t), .kind = argument_kind_t::value}, .stride = all.stride}, {.value = {.address = &step, .size = sizeof(step), .kind = argument_kind_t::value}, .stride = 0}};
            if (run_batch(context_of(call), argument_function(call, 0), all.count, values, 2) != call_status_t::returned)
            {
                raise(call, *static_cast<const host_trap_t *>(trap));
            }
        }

        bool offer(host_t *host, host_trap_t *refused)
        {
            module_t test = add_module(host, "test");
            add_constant(test, "LIMIT", LIMIT);
            add_enum<level_t>(test, "level", {{"low", level_t::low}, {"high", level_t::high}});
            add_handle<object_t>(test, "object");
            add_type(test, "particle", {field("position", &particle_t::position), field("velocity", &particle_t::velocity)});
            *refused = add_trap(test, "refused");
            add_function(test, "make", _make);
            add_function(test, "find", _find, {.effect = effect_t::reads, .traps = {}});
            add_function(test, "square", _square, {.effect = effect_t::pure, .traps = {}});
            add_function(test, "log", _log);
            const function_row_t refuse = {.name = "refuse", .signature = "function()", .parameters = nullptr, .parameter_count = 0, .results = nullptr, .result_count = 0, .called = _refuse, .function_data = refused, .effect = effect_t::writes, .traps = refused, .trap_count = 1};
            add_function(test, &refuse);
            const function_row_t batch = {.name = "run_batch", .signature = "function(kernel function(&mutable int, int), &mutable values span[int], step int)", .parameters = nullptr, .parameter_count = 0, .results = nullptr, .result_count = 0, .called = _run_batch, .function_data = refused, .effect = effect_t::may_call_script, .traps = refused, .trap_count = 1};
            add_function(test, &batch);
            add_event(test, "happened", _happened);
            add_annotation<range_t>(host, "test_range", {field("low", &range_t::low), field("high", &range_t::high)}, {.targets = ON_FIELD | ON_PARAMETER, .repeatable = false});
            add_annotation<note_t>(host, "test_note", {optional_field("text", &note_t::text, "")}, {.targets = 0, .repeatable = true});
            add_annotation<level_note_t>(host, "test_level", {field("value", &level_note_t::value)}, {.targets = ON_FUNCTION, .repeatable = false});
            add_annotation(host, "test_entry", {.targets = ON_FUNCTION, .repeatable = false});
            expect_annotated<void()>(host, "test_entry");
            add_method(test, "doubled", _doubled, {.effect = effect_t::reads, .traps = {}});
            add_property(test, "value", _value, _set_value);
            add_property(test, "serial", _serial);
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
            // The runner's one entry point (README): `main`, with no parameters and any results.
            const entry_row_t main = {.name = "main", .signature = "function()", .parameters = nullptr, .parameter_count = 0, .results = nullptr, .result_count = 0, .any_results = true, .optional = false};
            bool kept = offer(host, &refused) && expect_entry(host, &main);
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
