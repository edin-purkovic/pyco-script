// tests/api/entry_tests.cpp - a host's call of a script's function (docs/language/20, "Entry points",
// plans/007-boundary 03-2): how one is found and why another isn't; a value of every kind in and out, by every mode;
// each thing a call is refused for, before anything runs; and what stands on a context after an entry gave it.

#include "cases.h"

#include <pyco-script/pyco_script.h>
#include <pyco-script/src/api/api.h>

#include <stdio.h>
#include <string.h>

using namespace pyco_script;

namespace
{
    struct spot_t
    {
        float32_t x;
        float32_t y;
    };

    // The script's `mover`, as it lies in memory.
    struct mover_t
    {
        spot_t at;
        string_t name;
        array_t<int32_t> items;
        float32_t speed;
        bool awake;
    };

    // The script's `shape`, a `line`.
    struct shape_t
    {
        uint32_t tag;
        spot_t to;
        int32_t kind;
    };

    enum class tag_t : int32_t
    {
        low = 0,
        high = 7,
    };

    // What a host's function below hands on to the entry it starts.
    struct handed_t
    {
        const program_t *program;
        spot_t *kept; // of the outer entry's own, or null for what the script lent
        bool writes;
        char said[256];
    };

    struct found_t
    {
        const char *name;
        const char *signature;
        const char *why; // null for one that is found
    };

    struct refused_t
    {
        const char *name;
        const char *signature;
        uint32_t count;
        argument_t values[4];
        const char *why;
    };
} // namespace

static const char *const TEXT = R"(import nested

spot :: struct { x float, y float }
tag :: enum { low, high = 7 }
problem :: enum { bad, worse }
mover :: struct { at spot, name string, items []int, speed float = 2.0, awake bool }
box[T] :: struct { held T }
sized :: interface { size :: function() int }
shape :: enum { dot, line(to spot, kind tag) }
spot.size :: function() int { return int(this.x) }

moved :: function(s spot, gain float) spot { return spot { .x = s.x + gain, .y = s.y } }
push :: function(&mutable s spot, gain float) { s.x += gain }
both :: function(s spot, &mutable to spot) float {
    to.x = 100.0
    return s.x
}
swapped :: function(&mutable a int, &mutable b int) int {
    a, b = b, a
    return a - b
}
total :: function(&values span[int]) int {
    sum := 0
    for value in values {
        sum += value
    }
    return sum
}
scale :: function(&mutable values span[spot], gain float) {
    for &mutable value in values {
        value.x *= gain
    }
}
named :: function(name string, &other string) string { return "<{name}{other}>" }
many :: function(count int) ([]string, spot, int) {
    made := []string{}
    for index in 0 ..< count {
        made.push("item {index}")
    }
    return made, spot { .x = 1.0, .y = 2.0 }, count
}
mover.grow :: mutable function(gain int) int {
    this.items.push(gain)
    this.name += "+"
    this.speed += 1.0
    return this.items.length()
}
flagged :: function(t tag, on bool, maybe ?tag) int {
    kept := if on then int(t) else -1
    return kept + int(maybe ?? tag.low)
}
either :: function(n int) spot or problem {
    if n < 0 {
        fail problem.worse
    }
    return spot { .x = float(n) }
}
counts :: function(seen [string: int], &mutable more [string: int]) [string: int] {
    more["c"] = seen["a"] ?? 0
    return more
}
ends :: function(s shape) float {
    return match s {
        .dot => 0.0
        .line(to, _) => to.x
    }
}
asleep :: function(&all span[mover]) int {
    count := 0
    for one in all {
        count += if one.awake then 0 else 1
    }
    return count
}
made_sized :: function(n int) sized { return spot { .x = float(n) } }
sized_of :: function(value sized) int { return value.size() }
twice_of :: function(work function(int) int, n int) int { return work(work(n)) }
largest :: function[T: ordered](a T, b T) T { return if a > b then a else b }
shove :: function(&mutable s nested.spot, gain float) { s.x += gain }
viewed :: function(&s nested.spot, &t nested.spot) float { return s.x + t.x }
hands :: function(&mutable s nested.spot) int {
    kept := nested.spot { .x = 1.0 }
    given := nested.hand(&mutable kept)
    return given + int(kept.x)
}
lends :: function(&mutable s nested.spot) int {
    given := nested.read(s)
    return given + int(s.x)
}
uses :: function() int { return largest(1, 2) + twice_of(function(n int) int { return n + 1 }, 1) + box[int] { .held = 1 }.held }
)";

template <typename T> static argument_t _of(const T *value)
{
    return {.address = value, .size = sizeof(T), .kind = argument_kind_t::value};
}

static argument_t _text(const text_t *text)
{
    return {.address = text, .size = sizeof(*text), .kind = argument_kind_t::text};
}

static text_t _said(const reason_t &why)
{
    return {.data = why.text, .length = why.length};
}

// What a script lent, by `&mutable` for `hand` and by `&` for `read`, handed on to an entry, or `kept` in its place.
static void _handed(host_call_t *call, void *mutable_lent)
{
    handed_t *handed = static_cast<handed_t *>(user_data(call));
    context_t *context = context_of(call);
    const void *lent = mutable_lent != nullptr ? lent_bytes(call, 0, sizeof(spot_t)) : argument_bytes(call, 0, sizeof(spot_t));
    const void *at = handed->kept != nullptr ? handed->kept : lent;
    const float32_t by = 5.0f;
    float32_t x = 0.0f;
    const argument_t shoved[] = {{.address = at, .size = sizeof(spot_t), .kind = argument_kind_t::value}, _of(&by)};
    const argument_t read[] = {{.address = at, .size = sizeof(spot_t), .kind = argument_kind_t::value}, {.address = at, .size = sizeof(spot_t), .kind = argument_kind_t::value}, _of(&x)};
    call_status_t status = handed->writes ? pyco_script::call(context, find(handed->program, "shove", "function(&mutable s nested.spot, gain float)"), shoved, 2)
                                          : pyco_script::call(context, find(handed->program, "viewed", "function(&s nested.spot, &t nested.spot) float"), read, 3);
    text_t said = trap_message(context);
    snprintf(handed->said, sizeof(handed->said), "%.*s", static_cast<int>(said.length), said.data);
    give(call, 0, {.type = value_type_t::int32, .as = {.int32 = status == call_status_t::returned ? 1000 : 0}});
}

static host_t *_host(test::context_t *context)
{
    static const char LENDS[] = "lends";
    host_t *host = create_host(context->allocator);
    module_t nested = add_module(host, "nested");
    const function_row_t hand = {.name = "hand", .signature = "function(&mutable lent nested.spot) int", .parameters = nullptr, .parameter_count = 0, .results = nullptr, .result_count = 0, .called = _handed, .function_data = const_cast<char *>(LENDS), .effect = effect_t::may_call_script, .traps = nullptr, .trap_count = 0};
    const function_row_t read = {.name = "read", .signature = "function(&lent nested.spot) int", .parameters = nullptr, .parameter_count = 0, .results = nullptr, .result_count = 0, .called = _handed, .function_data = nullptr, .effect = effect_t::may_call_script, .traps = nullptr, .trap_count = 0};
    bool offered = add_type(nested, "spot", {field("x", &spot_t::x), field("y", &spot_t::y)}) && add_function(nested, &hand) && add_function(nested, &read);
    text_t errors = host_errors(host);
    printf("%.*s", static_cast<int>(errors.length), errors.data);
    PYCO_SCRIPT_CHECK(context, offered && is_valid(host));
    return host;
}

static program_t *_compiled(test::context_t *context, host_t *host, bool unoptimized)
{
    compiler_t *compiler = create_compiler({.allocator = context->allocator});
    program_t *program = nullptr;
    compile_options_t options = {.host = host};
    options.unoptimized = unoptimized;
    compiled_t compiled = compile_text(compiler, {.data = TEXT, .length = static_cast<uint32_t>(strlen(TEXT))}, options, &program);
    if (compiled != compiled_t::compiled) // it calls none of its functions, a warning each
    {
        text_t listed = diagnostics_text(compiler);
        text_t broken = fault(compiler);
        printf("%.*s%.*s", static_cast<int>(listed.length), listed.data, static_cast<int>(broken.length), broken.data);
    }
    PYCO_SCRIPT_CHECK(context, compiled == compiled_t::compiled);
    destroy(compiler);
    return program;
}

void a_function_is_found_by_its_signature(test::context_t *context)
{
    // Every kind of type written in a signature, a type of the root module with its path and without; and each reason
    // another isn't found, whole.
    static const found_t FOUND[] = {
        {"moved", "function(s spot, gain float) spot", nullptr},
        {"moved", "function( s main.spot,gain float32 )main.spot", nullptr},
        {"moved", "function(s spot, gain float,) (spot)", nullptr},
        {"push", "function(&mutable s spot, gain float)", nullptr},
        {"swapped", "function(&mutable a int, &mutable b int32) int", nullptr},
        {"total", "function(&values span[int]) int", nullptr},
        {"scale", "function(&mutable values span[main.spot], gain float)", nullptr},
        {"named", "function(name string, &other string) string", nullptr},
        {"many", "function(count int) ([]string, spot, int)", nullptr},
        {"mover.grow", "function(&mutable this mover, gain int) int", nullptr},
        {"flagged", "function(t tag, on bool, maybe ?main.tag) int", nullptr},
        {"either", "function(n int) spot or problem", nullptr},
        {"either", "function(n (int)) (spot) or ((problem))", nullptr},
        {"either", "function(n int) (spot, int) or problem", "`either` is `function(int) spot or problem`, and was asked for as `function(n int) (spot, int) or problem`"},
        {"either", "function(n int or problem) spot or problem", "`either` is `function(int) spot or problem`, and was asked for as `function(n int or problem) spot or problem`"},
        {"either", "function(n int) spot or", "`either` is `function(int) spot or problem`, and what it was asked for as is no signature: `function(n int) spot or`. One is written `function(count int, &near scene.node) int`, each parameter's name before its type"},
        {"counts", "function(seen [string: int], &mutable more [string: int]) [string: int]", nullptr},
        {"made_sized", "function(n int) main.sized", nullptr},
        {"shove", "function(&mutable s nested.spot, gain float)", nullptr},
        {"uses", "function() int", nullptr},
        {"moved", "function(s spot, gain int) spot", "`moved` is `function(spot, float) spot`, and was asked for as `function(s spot, gain int) spot`"},
        {"moved", "function(s nested.spot, gain float) spot", "`moved` is `function(spot, float) spot`, and was asked for as `function(s nested.spot, gain float) spot`"},
        {"push", "function(&s spot, gain float)", "`push` is `function(&mutable spot, float)`, and was asked for as `function(&s spot, gain float)`"},
        {"push", "function(&mutable s spot)", "`push` is `function(&mutable spot, float)`, and was asked for as `function(&mutable s spot)`"},
        {"push", "function(&mutable s spot, gain float) int", "`push` is `function(&mutable spot, float)`, and was asked for as `function(&mutable s spot, gain float) int`"},
        {"many", "function(count int) ([]string, spot)", "`many` is `function(int) ([]string, spot, int)`, and was asked for as `function(count int) ([]string, spot)`"},
        {"either", "function(n int) spot", "`either` is `function(int) spot or problem`, and was asked for as `function(n int) spot`"},
        {"either", "function(n int) spot or tag", "`either` is `function(int) spot or problem`, and was asked for as `function(n int) spot or tag`"},
        {"flagged", "function(t int, on bool, maybe ?tag) int", "`flagged` is `function(tag, bool, ?tag) int`, and was asked for as `function(t int, on bool, maybe ?tag) int`"},
        {"total", "function(&values []int) int", "`total` is `function(&span[int]) int`, and was asked for as `function(&values []int) int`"},
        {"total", "function(span[int]) int", "`total` is `function(&span[int]) int`, and what it was asked for as is no signature: `function(span[int]) int`. One is written `function(count int, &near scene.node) int`, each parameter's name before its type"},
        {"uses", "() int", "`uses` is `function() int`, and what it was asked for as is no signature: `() int`. One is written `function(count int, &near scene.node) int`, each parameter's name before its type"},
        {"uses", "function() int\n!", "`uses` is `function() int`, and what it was asked for as is no signature: `function() int?!`. One is written `function(count int, &near scene.node) int`, each parameter's name before its type"},
        {"nowhere", "function() int", "`nowhere` is no function of the program"},
        {"grow", "function() int", "`grow` is no function of the program"},
        {"largest", "function(a int, b int) int", "`largest` is generic, and a host calls no instance of one"},
        {"twice_of", "function(n int) int", "`twice_of` takes a function value, which no host gives: call one that takes none and passes its own"},
    };
    host_t *host = _host(context);
    program_t *program = _compiled(context, host, false);
    PYCO_SCRIPT_REQUIRE(context, program != nullptr);
    for (const found_t &asked : FOUND)
    {
        reason_t why = {};
        function_t found = find(program, asked.name, asked.signature, &why);
        bool right = (found._of == program) == (asked.why == nullptr) && same_text(_said(why), asked.why == nullptr ? "" : asked.why) && find(program, asked.name, asked.signature)._of == found._of;
        if (!right)
        {
            printf("%s, %s: %s, `%.*s`\n", asked.name, asked.signature, found._of != nullptr ? "found" : "not found", static_cast<int>(why.length), why.text);
        }
        PYCO_SCRIPT_CHECK(context, right);
    }
    // A reason past its room is cut at a whole character.
    char wide[1024] = "function(";
    for (uint32_t at = 9; at + 2 < sizeof(wide); at += 2)
    {
        memcpy(wide + at, "\xC3\xA9", 2);
    }
    reason_t cut = {};
    PYCO_SCRIPT_CHECK(context, find(program, "uses", wide, &cut)._of == nullptr && cut.length < sizeof(cut.text) && cut.length > sizeof(cut.text) - 3 && core::valid_utf8_length(cut.text, cut.length) == cut.length && memcmp(cut.text + cut.length - 3, "...", 3) == 0);
    PYCO_SCRIPT_CHECK(context, find(nullptr, "uses", "function() int", &cut)._of == nullptr && same_text(_said(cut), "there is no program: the compile gave none"));
    destroy(program);
    destroy(host);
}

// AQ763: a reason's text ends in a NUL, so a host prints it by `%s`: in memory that held something else before, the
// longest there is, a short one after it, and none, from each kind of function that says why.
void a_reasons_text_ends_in_a_nul(test::context_t *context)
{
    host_t *host = _host(context);
    program_t *program = _compiled(context, host, false);
    PYCO_SCRIPT_REQUIRE(context, program != nullptr);
    char wide[1024];
    memset(wide, 'x', sizeof(wide));
    wide[sizeof(wide) - 1] = '\0';
    const shared_type_t types[3] = {{.text = wide}, {.text = "!"}, {.text = "int"}};
    const char *const signatures[3] = {wide, "function(n int) int", "function() int"};
    int32_t number = 0;
    for (uint32_t which = 0; which < 3; which++)
    {
        reason_t why;
        memset(static_cast<void *>(&why), 0xFF, sizeof(why));
        for (uint32_t step = 0; step < 6; step++)
        {
            const uint32_t at = step % 3; // too long, short, none: over what the last one left
            bool done = false;
            switch (which)
            {
            case 0:
                done = find(program, "uses", signatures[at], &why)._of != nullptr;
                break;
            case 1:
                done = static_cast<bool>(at == 2 ? find_entry<int32_t()>(program, "uses", &why) : find_entry<int32_t()>(program, at == 0 ? wide : "nowhere", &why));
                break;
            default:
            {
                const host_type_t type = type_of(program, &types[at], &why);
                done = at == 2 && initialize(program, type, &number, sizeof(number), &why);
                break;
            }
            }
            const size_t written = strnlen(why.text, sizeof(why.text));
            const bool right = done == (at == 2) && written == why.length && (at == 0 ? why.length == sizeof(why.text) - 1 : at == 1 ? why.length > 0 && why.length < 200 : why.length == 0);
            if (!right)
            {
                printf("%u, step %u: %s, length %u, %zu bytes before a NUL\n", which, step, done ? "done" : "refused", why.length, written);
            }
            PYCO_SCRIPT_CHECK(context, right);
        }
    }
    destroy(program);
    destroy(host);
}

void an_entry_takes_and_gives_every_kind_of_value(test::context_t *context)
{
    host_t *host = _host(context);
    for (uint32_t which = 0; which < 4; which++) // each level, the stacks still and moved at every call
    {
        program_t *program = _compiled(context, host, (which & 1) != 0);
        PYCO_SCRIPT_REQUIRE(context, program != nullptr);
        context_t *running = create_context({.allocator = context->allocator, .recursion_limit = 0, .step_budget = 0, .register_capacity = 1, .user_data = nullptr});
        PYCO_SCRIPT_REQUIRE(context, running != nullptr);
        running->machine.relocate_at_every_call = (which & 2) != 0;
        const float32_t by = 2.5f;
        spot_t spot = {1.0f, 2.0f};
        spot_t other = {};
        // A struct by value, its result over itself: the entry reads it as it was.
        const argument_t moved[] = {_of(&spot), _of(&by), _of(&spot)};
        PYCO_SCRIPT_CHECK(context, call(running, find(program, "moved", "function(s spot, gain float) spot"), moved, 3) == call_status_t::returned && spot.x == 3.5f && spot.y == 2.0f);
        const argument_t pushed[] = {_of(&spot), _of(&by)};
        PYCO_SCRIPT_CHECK(context, call(running, find(program, "push", "function(&mutable s spot, gain float)"), pushed, 2) == call_status_t::returned && spot.x == 6.0f);
        float32_t was = 0.0f;
        const argument_t both[] = {_of(&spot), _of(&spot), _of(&was)}; // by value and by `&mutable` at once
        PYCO_SCRIPT_CHECK(context, call(running, find(program, "both", "function(s spot, &mutable to spot) float"), both, 3) == call_status_t::returned && was == 6.0f && spot.x == 100.0f);
        int32_t one = 3;
        int32_t two = 8;
        int32_t gave = 0;
        const argument_t swapped[] = {_of(&one), _of(&two), _of(&gave)};
        PYCO_SCRIPT_CHECK(context, call(running, find(program, "swapped", "function(&mutable a int, &mutable b int) int"), swapped, 3) == call_status_t::returned && one == 8 && two == 3 && gave == 5);
        // Spans, one written.
        int32_t numbers[] = {4, 5, 6};
        const span_t<int32_t> values = {.first = numbers, .count = 3, .stride = sizeof(int32_t)};
        const argument_t total[] = {_of(&values), _of(&gave)};
        PYCO_SCRIPT_CHECK(context, call(running, find(program, "total", "function(&values span[int]) int"), total, 2) == call_status_t::returned && gave == 15);
        spot_t spots[] = {{1.0f, 1.0f}, {2.0f, 2.0f}};
        const span_t<spot_t> written = {.first = spots, .count = 2, .stride = sizeof(spot_t)};
        const argument_t scaled[] = {_of(&written), _of(&by)};
        PYCO_SCRIPT_CHECK(context, call(running, find(program, "scale", "function(&mutable values span[spot], gain float)"), scaled, 2) == call_status_t::returned && spots[0].x == 2.5f && spots[1].x == 5.0f && spots[1].y == 2.0f);
        // A text, and a result that is the next call's argument.
        const text_t first = {.data = "an", .length = 2};
        const text_t second = {.data = " apple", .length = 6};
        string_t name = {};
        string_t again = {};
        function_t named = find(program, "named", "function(name string, &other string) string");
        const argument_t naming[] = {_text(&first), _text(&second), _of(&name)};
        PYCO_SCRIPT_CHECK(context, call(running, named, naming, 3) == call_status_t::returned && same_text(text_of(name), "<an apple>"));
        const argument_t renaming[] = {_of(&name), _text(&first), _of(&again)};
        PYCO_SCRIPT_CHECK(context, call(running, named, renaming, 3) == call_status_t::returned && same_text(text_of(again), "<<an apple>an>"));
        // Several results, one of them counted.
        array_t<string_t> items = {};
        const int32_t three = 3;
        const argument_t many[] = {_of(&three), _of(&items), _of(&other), _of(&gave)};
        PYCO_SCRIPT_CHECK(context, call(running, find(program, "many", "function(count int) ([]string, spot, int)"), many, 4) == call_status_t::returned && other.y == 2.0f && gave == 3);
        span_t<const string_t> listed = elements_of(items);
        PYCO_SCRIPT_CHECK(context, listed.count == 3 && same_text(text_of(listed.first[2]), "item 2"));
        // A state's method, on the host's own struct, written where it stands.
        mover_t mover = {.at = {}, .name = {}, .items = {}, .speed = 2.0f, .awake = true};
        const argument_t grown[] = {{.address = &mover, .size = sizeof(mover), .kind = argument_kind_t::owned}, _of(&three), _of(&gave)};
        function_t grow = find(program, "mover.grow", "function(&mutable this mover, gain int) int");
        PYCO_SCRIPT_CHECK(context, call(running, grow, grown, 3) == call_status_t::returned && call(running, grow, grown, 3) == call_status_t::returned && gave == 2 && mover.speed == 4.0f && same_text(text_of(mover.name), "++"));
        PYCO_SCRIPT_CHECK(context, elements_of(mover.items).count == 2 && elements_of(mover.items).first[1] == 3);
        // Enums, a bool, an optional; a result or a failure.
        const tag_t high = tag_t::high;
        const bool on = true;
        const optional_t<tag_t> maybe = {.held = tag_t::high, .present = true};
        const argument_t flagged[] = {_of(&high), _of(&on), _of(&maybe), _of(&gave)};
        PYCO_SCRIPT_CHECK(context, call(running, find(program, "flagged", "function(t tag, on bool, maybe ?tag) int"), flagged, 4) == call_status_t::returned && gave == 14);
        result_t<spot_t, int32_t> either = {.tag = 9, .held = {}};
        const int32_t negative = -1;
        const argument_t failed[] = {_of(&negative), _of(&either)};
        function_t eitherly = find(program, "either", "function(n int) spot or problem");
        PYCO_SCRIPT_CHECK(context, call(running, eitherly, failed, 2) == call_status_t::returned && either.tag == 1 && either.failed == 1);
        const argument_t held[] = {_of(&three), _of(&either)};
        PYCO_SCRIPT_CHECK(context, call(running, eitherly, held, 2) == call_status_t::returned && either.tag == 0 && either.held.x == 3.0f);
        // An interface's value, given back to the program that made it.
        struct sized_t
        {
            void *words[2];
        };
        sized_t sized = {};
        const argument_t made[] = {_of(&three), _of(&sized)};
        PYCO_SCRIPT_CHECK(context, call(running, find(program, "made_sized", "function(n int) sized"), made, 2) == call_status_t::returned && sized.words[0] != nullptr);
        const argument_t measured[] = {_of(&sized), _of(&gave)};
        PYCO_SCRIPT_CHECK(context, call(running, find(program, "sized_of", "function(value sized) int"), measured, 2) == call_status_t::returned && gave == 3);
        PYCO_SCRIPT_CHECK(context, destroy(running, program, type_spelled("mover"), &mover, sizeof(mover))); // the state's counts are the host's
        release_results(running);
        destroy(running);
        destroy(program);
    }
    destroy(host);
}

void an_entry_is_refused_before_it_runs(test::context_t *context)
{
    host_t *host = _host(context);
    program_t *program = _compiled(context, host, false);
    PYCO_SCRIPT_REQUIRE(context, program != nullptr);
    context_t *running = create_context({.allocator = context->allocator, .recursion_limit = 0, .step_budget = 0, .register_capacity = 0, .user_data = nullptr});
    PYCO_SCRIPT_REQUIRE(context, running != nullptr);
    spot_t spots[4] = {};
    const float32_t by = 1.0f;
    float32_t was = 0.0f;
    int32_t numbers[4] = {1, 2, 3, 4};
    int32_t gave = 5;
    const uint8_t two = 2;
    const tag_t none = static_cast<tag_t>(3);
    const tag_t low = tag_t::low;
    const bool on = true;
    const optional_t<tag_t> maybe = {};
    optional_t<tag_t> odd = {};
    memcpy(reinterpret_cast<uint8_t *>(&odd) + 4, &two, 1);
    const span_t<int32_t> apart = {.first = numbers, .count = 2, .stride = 8};
    const span_t<int32_t> nowhere = {.first = nullptr, .count = 2, .stride = 4};
    const span_t<spot_t> all = {.first = spots, .count = 4, .stride = sizeof(spot_t)};
    const text_t broken = {.data = "\xFF", .length = 1};
    const text_t fine = {.data = "a", .length = 1};
    string_t name = {};
    const shape_t no_shape = {.tag = 5, .to = {}, .kind = 0};
    const shape_t odd_line = {.tag = 1, .to = {}, .kind = -9};
    mover_t movers[2] = {};
    memcpy(&movers[1].awake, &two, 1);
    const span_t<mover_t> moving = {.first = movers, .count = 2, .stride = sizeof(mover_t)};
    // A value of an interface made by a program that is another, though compiled from the same text.
    program_t *other = _compiled(context, host, false);
    context_t *there = create_context({.allocator = context->allocator});
    uint64_t foreign[2] = {};
    const argument_t making[] = {_of(&numbers[0]), _of(&foreign)};
    PYCO_SCRIPT_CHECK(context, call(there, find(other, "made_sized", "function(n int) sized"), making, 2) == call_status_t::returned && foreign[0] != 0);
    const refused_t REFUSED[] = {
        {"push", "function(&mutable s spot, gain float)", 1, {_of(&spots[0])}, "`push`: it takes 2 arguments and gives 0 results, and was given 1 value for them"},
        {"moved", "function(s spot, gain float) spot", 3, {_of(&spots[0]), _of(&two), _of(&spots[1])}, "`moved`: argument 1 takes 4 bytes, and is given 1"},
        {"moved", "function(s spot, gain float) spot", 3, {_of(&spots[0]), _of(&by), {.address = nullptr, .size = sizeof(spot_t), .kind = argument_kind_t::value}}, "`moved`: result 0 has no address"},
        {"moved", "function(s spot, gain float) spot", 3, {{.address = reinterpret_cast<const uint8_t *>(spots) + 2, .size = sizeof(spot_t), .kind = argument_kind_t::value}, _of(&by), _of(&spots[1])}, "`moved`: argument 0 stands at no multiple of 4, its type's alignment"},
        {"moved", "function(s spot, gain float) spot", 3, {_text(&fine), _of(&by), _of(&spots[1])}, "`moved`: argument 0 is given as a text, and is no string by value or by `&`"},
        {"named", "function(name string, &other string) string", 3, {_text(&broken), _text(&fine), _of(&name)}, "`named`: argument 0 is a text that is no UTF-8"},
        {"total", "function(&values span[int]) int", 2, {_of(&apart), _of(&gave)}, "`total`: argument 0 is a span whose elements stand further apart than their size"},
        {"total", "function(&values span[int]) int", 2, {_of(&nowhere), _of(&gave)}, "`total`: argument 0 is a span whose elements have no address of their alignment"},
        {"flagged", "function(t tag, on bool, maybe ?tag) int", 4, {_of(&none), _of(&on), _of(&maybe), _of(&gave)}, "`flagged`: argument 0 holds 3, which is no case of `tag`"},
        {"flagged", "function(t tag, on bool, maybe ?tag) int", 4, {_of(&low), _of(&two), _of(&maybe), _of(&gave)}, "`flagged`: argument 1 holds 2, and a `bool` is 0 or 1"},
        {"flagged", "function(t tag, on bool, maybe ?tag) int", 4, {_of(&low), _of(&on), _of(&odd), _of(&gave)}, "`flagged`: argument 2 has a presence of 2, which is 0 for `none` and 1 for a value"},
        {"ends", "function(s shape) float", 2, {_of(&no_shape), _of(&was)}, "`ends`: argument 0 has a tag of 5, which is no case of `shape`"},
        {"ends", "function(s shape) float", 2, {_of(&odd_line), _of(&was)}, "`ends`: argument 0, its case's value 1 holds -9, which is no case of `tag`"},
        {"asleep", "function(&all span[mover]) int", 2, {_of(&moving), _of(&gave)}, "`asleep`: argument 0, element 1, its field `awake` holds 2, and a `bool` is 0 or 1"},
        {"sized_of", "function(value sized) int", 2, {_of(&foreign), _of(&gave)}, "`sized_of`: argument 0 holds an interface's value that this program didn't make"},
        {"swapped", "function(&mutable a int, &mutable b int) int", 3, {_of(&numbers[0]), _of(&numbers[0]), _of(&gave)}, "`swapped`: argument 0 is written, and lies over argument 1"},
        {"swapped", "function(&mutable a int, &mutable b int) int", 3, {_of(&numbers[0]), _of(&numbers[1]), _of(&numbers[1])}, "`swapped`: argument 1 is written, and lies over result 0"},
        {"scale", "function(&mutable values span[spot], gain float)", 2, {_of(&all), _of(&by)}, nullptr},
        {"many", "function(count int) ([]string, spot, int)", 4, {_of(&numbers[0]), _of(&name), _of(&spots[0]), _of(&spots[0].y)}, "`many`: result 1 is written, and lies over result 2"},
    };
    PYCO_SCRIPT_UNUSED(was);
    for (const refused_t &row : REFUSED)
    {
        call_status_t status = call(running, find(program, row.name, row.signature), row.values, row.count);
        text_t said = trap_message(running);
        bool right = status == (row.why == nullptr ? call_status_t::returned : call_status_t::mismatched) && same_text(said, row.why == nullptr ? "" : row.why) && trap(running).kind == trap_kind_t::none;
        if (!right)
        {
            printf("%s: status %u, `%.*s`\n", row.name, static_cast<uint32_t>(status), static_cast<int>(said.length), said.data);
        }
        PYCO_SCRIPT_CHECK(context, right);
    }
    PYCO_SCRIPT_CHECK(context, gave == 5 && numbers[0] == 1 && numbers[1] == 2); // nothing ran, so nothing was written
    PYCO_SCRIPT_CHECK(context, call(running, {}, nullptr, 0) == call_status_t::mismatched && same_text(trap_message(running), "the handle names no function: `find` gave none"));
    // An allocator of the call's own, where what the entry makes may outlive it.
    core::tracking_allocator_t tracking = {.parent = context->allocator};
    const argument_t naming[] = {_text(&fine), _text(&fine), _of(&name)};
    PYCO_SCRIPT_CHECK(context, call(running, find(program, "named", "function(name string, &other string) string"), naming, 3, {.run_allocator = core::allocator_of(&tracking), .step_budget = 0}) == call_status_t::mismatched &&
                                   same_text(trap_message(running), "`named`: it leaves its host a string, an array or a map, which may outlive the call: it takes no allocator of its own"));
    core::destroy(&tracking);
    destroy(there);
    destroy(other);
    destroy(running);
    destroy(program);
    destroy(host);
}

void an_entry_inside_another_takes_what_it_was_lent(test::context_t *context)
{
    // T6: what the script lent to the host's function may be handed on, and written where it was lent so; what the
    // outer entry holds, which nobody lent on, may not.
    host_t *host = _host(context);
    program_t *program = _compiled(context, host, false);
    PYCO_SCRIPT_REQUIRE(context, program != nullptr);
    handed_t handed = {.program = program, .kept = nullptr, .writes = true, .said = {}};
    context_t *running = create_context({.allocator = context->allocator, .recursion_limit = 0, .step_budget = 0, .register_capacity = 0, .user_data = &handed});
    PYCO_SCRIPT_REQUIRE(context, running != nullptr);
    spot_t state = {3.0f, 4.0f};
    spot_t free = {};
    int32_t gave = 0;
    const argument_t values[] = {_of(&state), _of(&gave)};
    struct ending_t
    {
        const char *entry;
        spot_t *kept;
        bool writes;
        int32_t gives;
        const char *said;
    };
    const ending_t ENDINGS[] = {
        {"hands", nullptr, true, 1006, ""},  // the local lent by `&mutable`, written
        {"hands", nullptr, false, 1001, ""}, // and read, twice at once
        {"hands", &state, true, 1, "`shove`: argument 0 is held by `hands`, which the context still runs, by `&mutable`: start this entry once that one has ended, or have the script lend it to the host's function"},
        {"hands", &state, false, 1, "`viewed`: argument 0 is held by `hands`, which the context still runs, by `&mutable`: start this entry once that one has ended, or have the script lend it to the host's function"},
        {"hands", &free, true, 1001, ""},
        {"lends", nullptr, false, 1003, ""}, // the state, which the script lent on by `&`
        {"lends", nullptr, true, 3, "`shove`: argument 0 is written, and the script lent it to the host's function by `&`"},
    };
    for (const ending_t &ending : ENDINGS)
    {
        handed.kept = ending.kept;
        handed.writes = ending.writes;
        call_status_t status = call(running, find(program, ending.entry, "function(&mutable s nested.spot) int"), values, 2);
        bool right = status == call_status_t::returned && gave == ending.gives && strcmp(handed.said, ending.said) == 0 && state.x == 3.0f && trap_message(running).length == 0;
        if (!right)
        {
            printf("%s, %s: status %u, gives %d, the state's x %f, `%s`\n", ending.entry, ending.writes ? "written" : "read", static_cast<uint32_t>(status), gave, static_cast<double>(state.x), handed.said);
        }
        PYCO_SCRIPT_CHECK(context, right);
    }
    destroy(running);
    destroy(program);
    destroy(host);
}

void what_an_entry_gave_stands_until_the_next_has_ended(test::context_t *context)
{
    // T11: each allocation of a call refused in turn, the result read after it and passed on to the next; nothing is
    // left once the context is gone, and nothing given back twice.
    host_t *host = _host(context);
    program_t *program = _compiled(context, host, true);
    PYCO_SCRIPT_REQUIRE(context, program != nullptr);
    function_t named = find(program, "named", "function(name string, &other string) string");
    function_t many = find(program, "many", "function(count int) ([]string, spot, int)");
    uint32_t refused = 0;
    for (uint64_t at = 1; at < 200; at++)
    {
        core::tracking_allocator_t tracking = {.parent = context->allocator, .fail_at = at};
        context_t *running = create_context({.allocator = core::allocator_of(&tracking), .recursion_limit = 0, .step_budget = 0, .register_capacity = 0, .user_data = nullptr});
        const text_t first = {.data = "one", .length = 3};
        string_t names[2] = {};
        array_t<string_t> items = {};
        spot_t spot = {};
        int32_t gave = 0;
        const int32_t four = 4;
        const argument_t naming[] = {_text(&first), _text(&first), _of(&names[0])};
        const argument_t renaming[] = {_of(&names[0]), _text(&first), _of(&names[1])};
        const argument_t listing[] = {_of(&four), _of(&items), _of(&spot), _of(&gave)};
        bool right = true;
        call_status_t status = running == nullptr ? call_status_t::trapped : call(running, named, naming, 3);
        right = status != call_status_t::returned || same_text(text_of(names[0]), "<oneone>");
        status = status == call_status_t::returned ? call(running, named, renaming, 3) : status;
        right = right && (status != call_status_t::returned || same_text(text_of(names[1]), "<<oneone>one>"));
        status = status == call_status_t::returned ? call(running, many, listing, 4) : status;
        right = right && (status != call_status_t::returned || (elements_of(items).count == 4 && same_text(text_of(elements_of(items).first[3]), "item 3")));
        right = right && (status == call_status_t::returned || running == nullptr || trap(running).kind == trap_kind_t::out_of_memory);
        bool reached = core::refused_count(&tracking) > 0;
        destroy(running);
        right = right && reached == (status != call_status_t::returned) && core::live_count(&tracking) == 0 && core::error_count(&tracking) == 0;
        if (!right)
        {
            printf("allocation %llu refused: status %u, %llu left, %llu errors\n", static_cast<unsigned long long>(at), static_cast<uint32_t>(status), static_cast<unsigned long long>(core::live_count(&tracking)), static_cast<unsigned long long>(core::error_count(&tracking)));
        }
        PYCO_SCRIPT_CHECK(context, right);
        core::destroy(&tracking);
        refused += reached ? 1 : 0;
        if (!reached || !right)
        {
            break;
        }
    }
    printf("pyco-script-api-tests: entries' results: %u allocations refused in turn\n", refused);
    PYCO_SCRIPT_CHECK(context, refused > 10);
    destroy(program);
    destroy(host);
}

void a_program_lives_while_what_it_gave_stands(test::context_t *context)
{
    // A host may destroy a program at any time but while a context runs it: its last entry's result, a constant's text
    // among them, and its trap's report stay good, and its allocator has everything back once the next entry has ended,
    // `release_results` was called or the context is gone. It is then freed once, whoever held it last.
    host_t *host = _host(context);
    for (uint32_t way = 0; way < 6; way++) // a result, then a trap, let go in each of the three ways
    {
        core::tracking_allocator_t tracking = {.parent = context->allocator};
        static const char GIVING[] = "same :: function() string { return \"kept\" }\nbreaks :: function() int {\n    assert(false, \"broken\")\n    return 1\n}\nmain :: function() int { return 7 }\n";
        program_t *programs[2] = {}; // the first by an allocator of its own, which its compiler gives it
        for (uint32_t index = 0; index < 2; index++)
        {
            compiler_t *compiler = create_compiler({.allocator = index == 0 ? core::allocator_of(&tracking) : context->allocator});
            compile_options_t options = {.host = host};
            PYCO_SCRIPT_CHECK(context, compile_text(compiler, {.data = GIVING, .length = sizeof(GIVING) - 1}, options, &programs[index]) == compiled_t::compiled);
            destroy(compiler);
        }
        program_t *program = programs[0];
        program_t *other = programs[1];
        PYCO_SCRIPT_REQUIRE(context, program != nullptr && other != nullptr);
        context_t *running = create_context({.allocator = context->allocator, .recursion_limit = 0, .step_budget = 0, .register_capacity = 0, .user_data = nullptr});
        string_t kept = {};
        int32_t gave = 0;
        const argument_t giving[] = {_of(&kept)};
        const argument_t breaking[] = {_of(&gave)};
        bool traps = way >= 3;
        call_status_t status = call(running, find(program, traps ? "breaks" : "same", traps ? "function() int" : "function() string"), traps ? breaking : giving, 1);
        PYCO_SCRIPT_CHECK(context, status == (traps ? call_status_t::trapped : call_status_t::returned));
        uint64_t before = core::live_count(&tracking);
        destroy(program);
        PYCO_SCRIPT_CHECK(context, before > 0 && core::live_count(&tracking) == before);
        PYCO_SCRIPT_CHECK(context, traps ? trap_frame_count(running) == 1 && same_text(trap(running).function, "breaks") && same_text(trap_message(running), "broken") : same_text(text_of(kept), "kept"));
        if (way % 3 == 0)
        {
            PYCO_SCRIPT_CHECK(context, call(running, find(other, "main", "function() int"), breaking, 1) == call_status_t::returned && gave == 7);
        }
        else if (way % 3 == 1)
        {
            release_results(running);
        }
        else
        {
            destroy(running);
            running = nullptr;
        }
        PYCO_SCRIPT_CHECK(context, core::live_count(&tracking) == 0 && core::error_count(&tracking) == 0);
        destroy(running);
        destroy(other);
        core::destroy(&tracking);
    }
    destroy(host);
}
