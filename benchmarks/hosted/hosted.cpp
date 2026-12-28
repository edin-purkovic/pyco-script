// benchmarks/hosted/hosted.cpp - hosted.pyco's host, offered as an embedder offers one, through pyco_script.h's own
// lines, and its C++ references (runner/benchmarks.h): the same loops calling the same functions, noinline, a method
// behind an interface through a table of one, and a string made as C++ makes one, by malloc.

#include "hosted/hosted.h"
#include "runner/benchmarks.h"

#include <pyco-script/pyco_script.h>

#include <stdlib.h>
#include <string.h>

namespace game
{
    struct body_t
    {
        pyco_script::vector3_t at;
        int32_t weight;
    };

    struct thing_t
    {
        uint64_t number;
    };

    static int32_t _energy;
    static const char *const _NAMES[] = {"ash", "birch", "cedar", "dogwood", "elm", "fir", "ginkgo", "hawthorn"};

    // A sum that never passes an int's end at any size a kernel runs at, so what it costs is the call.
    BENCHMARK_NOINLINE static int32_t _added(int32_t a, int32_t b)
    {
        return a + b;
    }

    BENCHMARK_NOINLINE static int32_t _weighed(const body_t &body)
    {
        return body.weight;
    }

    BENCHMARK_NOINLINE static thing_t _thing_of(int32_t number)
    {
        return {.number = static_cast<uint64_t>(static_cast<uint32_t>(number))};
    }

    BENCHMARK_NOINLINE static int32_t _energy_of(thing_t)
    {
        return _energy;
    }

    BENCHMARK_NOINLINE static void _set_energy(thing_t, int32_t energy)
    {
        _energy = energy;
    }

    BENCHMARK_NOINLINE static int32_t _lifted(thing_t thing, int32_t by)
    {
        return static_cast<int32_t>(thing.number) + by;
    }

    BENCHMARK_NOINLINE static pyco_script::text_t _named(int32_t index)
    {
        const char *name = _NAMES[index % 8];
        return {.data = name, .length = static_cast<uint32_t>(strlen(name))};
    }

    BENCHMARK_NOINLINE static int32_t _length_of(pyco_script::text_t text)
    {
        return static_cast<int32_t>(text.length);
    }

    // Calls a function of the script's, given by it, once.
    static int32_t _applied(pyco_script::host_call_t *call, pyco_script::entry_t<int32_t(int32_t)> change, int32_t to)
    {
        int32_t changed = 0;
        return pyco_script::call(context_of(call), change, &changed, to) == pyco_script::call_status_t::returned ? changed : 0;
    }

    // What the script's own `stepped` does, and `_applied` over it, for the C++ reference.
    BENCHMARK_NOINLINE static int32_t _stepped(int32_t value)
    {
        return value + 1;
    }

    BENCHMARK_NOINLINE static int32_t _applied_to(int32_t (*change)(int32_t), int32_t to)
    {
        return change(to);
    }

    // Read anew each round, as the script gives its function anew, so the compiler can't call `_stepped` in its place.
    static int32_t (*volatile _change)(int32_t) = _stepped;

    static int32_t _way;

    // An event's: each `emit` of it.
    BENCHMARK_NOINLINE static void _moved(int32_t index, int32_t by, pyco_script::float32_t speed)
    {
        _way += speed > 0.0f ? by : index;
    }

    static void _rest()
    {
        _way = 0;
    }

    static int32_t _way_moved()
    {
        return _way;
    }

    static pyco_script::entry_t<void()> _bounced;
    static uint64_t _bounces;

    static void _bounce(pyco_script::host_call_t *call)
    {
        _bounces += pyco_script::call(context_of(call), _bounced) == pyco_script::call_status_t::returned ? 1 : 0;
    }
} // namespace game

namespace benchmarks
{
    static pyco_script::host_t *_made()
    {
        using namespace pyco_script;
        host_t *host = create_host();
        module_t module = add_module(host, "game");
        add_type(module, "body", {field("at", &game::body_t::at), field("weight", &game::body_t::weight)});
        add_handle<game::thing_t>(module, "thing");
        add_function(module, "added", game::_added, {.effect = effect_t::pure, .traps = {}});
        add_function(module, "weighed", game::_weighed, {.effect = effect_t::pure, .traps = {}});
        add_function(module, "thing_of", game::_thing_of, {.effect = effect_t::pure, .traps = {}});
        add_property(module, "energy", game::_energy_of, game::_set_energy);
        add_method(module, "lifted", game::_lifted, {.effect = effect_t::pure, .traps = {}});
        add_function(module, "named", game::_named, {.effect = effect_t::pure, .traps = {}});
        add_function(module, "length_of", game::_length_of, {.effect = effect_t::pure, .traps = {}});
        add_function(module, "bounce", game::_bounce, {.effect = effect_t::may_call_script, .traps = {}});
        add_function(module, "applied", game::_applied, {.effect = effect_t::may_call_script, .traps = {}});
        add_event(module, "moved", game::_moved);
        add_function(module, "rest", game::_rest);
        add_function(module, "way", game::_way_moved);
        return is_valid(host) ? host : nullptr;
    }

    pyco_script::host_t *hosted_host()
    {
        static pyco_script::host_t *const HOST = _made();
        return HOST;
    }

    void set_bounced(pyco_script::entry_t<void()> entry)
    {
        game::_bounced = entry;
        game::_bounces = 0;
    }

    uint64_t bounces()
    {
        return game::_bounces;
    }

    // ---- the references: each loop once, its arithmetic checked where `checked`
    // ----------------------------------------

    static BENCHMARK_NOINLINE bool _numbers(int32_t n, int32_t *total)
    {
        for (int32_t index = 0; index < n; index++)
        {
            *total = game::_added(*total, index % 2);
        }
        return true;
    }

    template <bool checked> static BENCHMARK_NOINLINE bool _structs(int32_t n, int32_t *total)
    {
        game::body_t body = {.at = {1.0f, 2.0f, 3.0f}, .weight = 0};
        for (int32_t index = 0; index < n; index++)
        {
            body.weight = index % 3;
            BENCHMARK_ESCAPE(&body);
            int32_t weight = game::_weighed(body);
            if (checked && !add_checked(*total, weight, total))
            {
                return false;
            }
            *total += checked ? 0 : weight;
        }
        return true;
    }

    template <bool checked> static BENCHMARK_NOINLINE bool _properties(int32_t n, int32_t *total)
    {
        game::thing_t thing = game::_thing_of(0);
        game::_set_energy(thing, 0);
        for (int32_t index = 0; index < n; index++)
        {
            BENCHMARK_BARRIER();
            int32_t energy = game::_energy_of(thing);
            if (checked && !add_checked(energy, index % 2, &energy))
            {
                return false;
            }
            game::_set_energy(thing, energy + (checked ? 0 : index % 2));
        }
        *total = game::_energy_of(thing);
        return true;
    }

    // A thing behind its table, as an interface value holds one.
    struct _lifting_t
    {
        game::thing_t thing;
        int32_t (*const *table)(game::thing_t, int32_t);
    };

    template <bool checked> static BENCHMARK_NOINLINE bool _interfaces(int32_t n, int32_t *total)
    {
        static int32_t (*const TABLE[])(game::thing_t, int32_t) = {game::_lifted};
        _lifting_t items[2] = {{game::_thing_of(1), TABLE}, {game::_thing_of(2), TABLE}};
        BENCHMARK_ESCAPE(items);
        for (int32_t index = 0; index < n; index++)
        {
            const _lifting_t &item = items[index % 2];
            int32_t lifted = item.table[0](item.thing, 1);
            if (checked && !add_checked(*total, lifted, total))
            {
                return false;
            }
            *total += checked ? 0 : lifted;
        }
        return true;
    }

    template <bool checked> static BENCHMARK_NOINLINE bool _texts(int32_t n, int32_t *total)
    {
        for (int32_t index = 0; index < n; index++)
        {
            pyco_script::text_t name = game::_named(index);
            char *own = static_cast<char *>(malloc(name.length));
            if (own == nullptr)
            {
                return false;
            }
            memcpy(own, name.data, name.length);
            BENCHMARK_ESCAPE(own);
            int32_t length = game::_length_of({.data = own, .length = name.length});
            free(own);
            if (checked && !add_checked(*total, length, total))
            {
                return false;
            }
            *total += checked ? 0 : length;
        }
        return true;
    }

    template <bool checked> static BENCHMARK_NOINLINE bool _callbacks(int32_t n, int32_t *total)
    {
        for (int32_t index = 0; index < n; index++)
        {
            int32_t to = *total;
            if (checked && !add_checked(to, index % 2, &to))
            {
                return false;
            }
            *total = game::_applied_to(game::_change, to + (checked ? 0 : index % 2));
        }
        return true;
    }

    static BENCHMARK_NOINLINE bool _events(int32_t n, int32_t *total)
    {
        game::_rest();
        for (int32_t index = 0; index < n; index++)
        {
            game::_moved(index, index % 2, 0.5f);
        }
        *total = game::_way_moved();
        return true;
    }

    static uint64_t _bits(bool (*kernel)(int32_t n, int32_t *total), int32_t n)
    {
        int32_t total = 0;
        return kernel(n, &total) ? bits_of(total) : UINT64_MAX;
    }

    static bool _checked(bool (*kernel)(int32_t n, int32_t *total), int32_t n, uint64_t *result)
    {
        int32_t total = 0;
        bool fits = kernel(n, &total);
        *result = bits_of(total);
        return fits;
    }

    uint64_t host_numbers(const int32_t *arguments)
    {
        return _bits(_numbers, arguments[0]);
    }

    bool host_numbers_checked(const int32_t *arguments, uint64_t *result)
    {
        return _checked(_numbers, arguments[0], result); // whose one sum is the host's own in both
    }

    uint64_t host_struct(const int32_t *arguments)
    {
        return _bits(_structs<false>, arguments[0]);
    }

    bool host_struct_checked(const int32_t *arguments, uint64_t *result)
    {
        return _checked(_structs<true>, arguments[0], result);
    }

    uint64_t host_property(const int32_t *arguments)
    {
        return _bits(_properties<false>, arguments[0]);
    }

    bool host_property_checked(const int32_t *arguments, uint64_t *result)
    {
        return _checked(_properties<true>, arguments[0], result);
    }

    uint64_t host_interface(const int32_t *arguments)
    {
        return _bits(_interfaces<false>, arguments[0]);
    }

    bool host_interface_checked(const int32_t *arguments, uint64_t *result)
    {
        return _checked(_interfaces<true>, arguments[0], result);
    }

    uint64_t host_text(const int32_t *arguments)
    {
        return _bits(_texts<false>, arguments[0]);
    }

    bool host_text_checked(const int32_t *arguments, uint64_t *result)
    {
        return _checked(_texts<true>, arguments[0], result);
    }

    uint64_t host_callback(const int32_t *arguments)
    {
        return _bits(_callbacks<false>, arguments[0]);
    }

    bool host_callback_checked(const int32_t *arguments, uint64_t *result)
    {
        return _checked(_callbacks<true>, arguments[0], result);
    }

    uint64_t host_emit(const int32_t *arguments)
    {
        return _bits(_events, arguments[0]);
    }

    bool host_emit_checked(const int32_t *arguments, uint64_t *result)
    {
        return _checked(_events, arguments[0], result); // whose one sum is the host's own in both
    }
} // namespace benchmarks
