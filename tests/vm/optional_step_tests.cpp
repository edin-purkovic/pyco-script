// tests/vm/optional_step_tests.cpp - `?.` to an array's, a fixed array's and a map's own methods (08, 09, AQ614), run
// at O0 and optimized, the VM held to the evaluator (runs_to): each method there is, by its element's type and by where
// the optional stands, held to the same method on the value itself; then the step beside what else a program does.

#include "cases.h"

#include <pyco-script/src/semantic/semantic.h>

#include <stdio.h>
#include <string.h>

using namespace pyco_script;
using semantic::resolution_t;

// What the plain method gives, and so what the step does: nothing, a value, or an optional, kept at one level.
enum class gives_t : uint32_t
{
    nothing,
    value,
    optional,
};

// A method and its arguments, `$0` to `$3` the element type's values, `%` its key function.
struct step_method_t
{
    resolution_t resolution;
    const char *call;
    gives_t gives;
    bool fixed;   // a fixed array has it too
    bool ordered; // an ordered element's alone
};

static const step_method_t ARRAY_METHODS[] = {
    {resolution_t::array_length, "length()", gives_t::value, true, false},      {resolution_t::array_push, "push($3)", gives_t::nothing, false, false},     {resolution_t::array_pop, "pop()", gives_t::value, false, false},
    {resolution_t::array_last, "last()", gives_t::optional, false, false},      {resolution_t::array_insert, "insert(1, $3)", gives_t::nothing, false, false}, {resolution_t::array_remove, "remove(1)", gives_t::value, false, false},
    {resolution_t::array_clear, "clear()", gives_t::nothing, false, false},     {resolution_t::array_reserve, "reserve(9)", gives_t::nothing, false, false}, {resolution_t::array_contains, "contains($1)", gives_t::value, true, false},
    {resolution_t::array_index_of, "index_of($2)", gives_t::optional, true, false}, {resolution_t::array_sort, "sort()", gives_t::nothing, true, true},     {resolution_t::array_sort_by, "sort_by(%)", gives_t::nothing, true, false},
    {resolution_t::array_reversed, "reversed()", gives_t::value, true, false},  {resolution_t::array_swap, "swap(0, 2)", gives_t::nothing, true, false},
};
static_assert(PYCO_SCRIPT_COUNT_OF(ARRAY_METHODS) == static_cast<uint32_t>(resolution_t::array_swap) - static_cast<uint32_t>(resolution_t::array_length) + 1, "every method of an array");

static const step_method_t MAP_METHODS[] = {
    {resolution_t::map_length, "length()", gives_t::value, false, false},  {resolution_t::map_contains, "contains(\"b\")", gives_t::value, false, false}, {resolution_t::map_remove, "remove(\"b\")", gives_t::optional, false, false},
    {resolution_t::map_clear, "clear()", gives_t::nothing, false, false}, {resolution_t::map_keys, "keys()", gives_t::value, false, false},             {resolution_t::map_values, "values()", gives_t::value, false, false},
};
static_assert(PYCO_SCRIPT_COUNT_OF(MAP_METHODS) == static_cast<uint32_t>(resolution_t::map_values) - static_cast<uint32_t>(resolution_t::map_length) + 1, "every method of a map");

struct step_element_t
{
    const char *type;
    const char *values[4];
    const char *key;
    bool ordered;
};

static const step_element_t ELEMENTS[] = {
    {"int", {"5", "1", "4", "9"}, "function(e int) int { return 0 - e }", true},
    {"string", {"\"pear\"", "\"fig\"", "\"apple\"", "\"ab\""}, "function(e string) int { return e.length() }", true},
    {"spot", {"spot { .x = 5 }", "spot { .x = 1 }", "spot { .x = 4 }", "spot { .x = 9 }"}, "function(e spot) int { return e.x }", false},
    {"?int", {"some(5)", "nothing()", "some(4)", "some(9)"}, "function(e ?int) int { return e ?? 7 }", false},
    {"[]int", {"[5, 5]", "[1]", "[4, 4, 4]", "[9]"}, "function(e []int) int { return e.length() }", false},
};

// Where the optional stands: how it is made, the path the step is taken on, the path it is read by afterwards, and how
// often the step's path is walked to it.
struct step_place_t
{
    const char *name;
    const char *made;
    const char *path;
    const char *read;
    uint32_t walked;
};

static const step_place_t STEP_PLACES[] = {
    {"a local", "o := made()", "o", "o", 0},
    {"a field", "b := box { .o = made() }", "b.o", "b.o", 0},
    {"an array's element", "os := [made(), made()]", "os[told(1, &mutable seen)]", "os[1]", 1},
    {"a fixed array's element", "os := two()", "os[told(1, &mutable seen)]", "os[1]", 1},
    {"a field of an element", "bs := [box {}, box { .o = made() }]", "bs[told(1, &mutable seen)].o", "bs[1].o", 1},
    {"an element of a field", "h := hold { .os = [made(), made()] }", "h.os[told(1, &mutable seen)]", "h.os[1]", 1},
};

enum class shape_t : uint32_t
{
    array,
    fixed,
    map,
    count,
};

// `pattern` with each `$0` to `$3` as the element's value and `%` as its key function.
static void _called(char *out, size_t room, const char *pattern, const step_element_t &element)
{
    size_t length = 0;
    for (const char *at = pattern; *at != '\0'; at++)
    {
        const char *part = *at == '%' ? element.key : *at == '$' ? element.values[at[1] - '0'] : nullptr;
        at += *at == '$' ? 1 : 0;
        length += static_cast<size_t>(part != nullptr ? snprintf(out + length, room - length, "%s", part) : snprintf(out + length, room - length, "%c", *at));
    }
}

void every_method_of_a_container_goes_through_an_optional_step(test::context_t *context)
{
    // The step on an optional that holds the value, and on one that doesn't, beside the method on the value itself: the
    // result's text, the optional's after it, a copy's taken before it, which keeps its value, and the count of the
    // path's index walked, once. Every method at every element type, the place drawn by the seed, and at `int` every
    // place.
    test::random_t random = {.state = test::seed(context)};
    uint32_t programs = 0;
    for (const step_element_t &element : ELEMENTS)
    {
        for (uint32_t shape = 0; shape < static_cast<uint32_t>(shape_t::count); shape++)
        {
            const bool map = shape == static_cast<uint32_t>(shape_t::map);
            const bool fixed = shape == static_cast<uint32_t>(shape_t::fixed);
            char type[32];
            char value[256];
            snprintf(type, sizeof type, "%s%s", map ? "[string: " : fixed ? "[3]" : "[]", element.type);
            snprintf(type + strlen(type), sizeof type - strlen(type), "%s", map ? "]" : "");
            snprintf(value, sizeof value, map ? "[\"a\": %s, \"b\": %s, \"c\": %s]" : "[%s, %s, %s]", element.values[0], element.values[1], element.values[2]);
            const step_method_t *methods = map ? MAP_METHODS : ARRAY_METHODS;
            const uint32_t count = map ? PYCO_SCRIPT_COUNT_OF(MAP_METHODS) : PYCO_SCRIPT_COUNT_OF(ARRAY_METHODS);
            for (uint32_t which = 0; which < count; which++)
            {
                const step_method_t &method = methods[which];
                if ((fixed && !method.fixed) || (method.ordered && !element.ordered))
                {
                    continue;
                }
                char call[128] = {};
                _called(call, sizeof call, method.call, element);
                // An element that is an optional, taken out, is kept at one level.
                const bool taken = method.resolution == resolution_t::array_pop || method.resolution == resolution_t::array_remove;
                const gives_t gives = taken && element.type[0] == '?' ? gives_t::optional : method.gives;
                const bool every = &element == &ELEMENTS[0];
                const uint32_t drawn = test::below(&random, PYCO_SCRIPT_COUNT_OF(STEP_PLACES));
                for (uint32_t at = 0; at < PYCO_SCRIPT_COUNT_OF(STEP_PLACES); at++)
                {
                    const step_place_t &place = STEP_PLACES[at];
                    for (uint32_t there = 0; there < 2 && (every || at == drawn); there++)
                    {
                        static char text[4096];
                        const bool nothing = gives == gives_t::nothing;
                        const char *expected = there == 0 ? (nothing ? "" : "{nothing()}") : nothing ? "" : gives == gives_t::value ? "{wrapped(plainly)}" : "{plainly}";
                        int length = snprintf(text, sizeof text,
                                              "spot :: struct { x int }\n\nbox :: struct { o ?%s }\n\nhold :: struct { os []?%s }\n\n"
                                              "some :: function(n int) ?int { return n }\n\nnothing :: function() ?int { return none }\n\nwrapped :: function[T](given T) ?T { return given }\n\n"
                                              "told :: function(n int, &mutable seen int) int {\n    seen += 1\n    return n\n}\n\n"
                                              "value :: function() %s { return %s }\n\nmade :: function() ?%s { return %s }\n\ntwo :: function() [2]?%s { return [made(), made()] }\n\n"
                                              "f :: function(n int) int {\n    seen := n - 1\n    %s\n    kept := %s\n    plain := value()\n    %s%s?.%s\n    %splain.%s\n"
                                              "    after := %s\n    said := \"%s|{%s}|{kept}|{seen}\"\n    meant := \"%s|{after}|{made()}|%u\"\n"
                                              "    return if said == meant && plain.length() >= 0 then 1 else 0\n}\n\nmain :: function() int {\n    return f(1)\n}\n",
                                              type, type, type, value, type, there == 1 ? "value()" : "none", type, place.made, place.read, nothing ? "" : "got := ", place.path, call, nothing ? "" : "plainly := ", call,
                                              there == 1 ? "wrapped(plain)" : "made()", nothing ? "" : "{got}", place.read, expected, place.walked);
                        PYCO_SCRIPT_REQUIRE(context, length > 0 && static_cast<size_t>(length) < sizeof text);
                        char name[160];
                        snprintf(name, sizeof name, "%s of %s, %s, %s: %s", map ? "a map" : fixed ? "a fixed array" : "an array", element.type, place.name, there == 1 ? "there" : "none", call);
                        runs_to(context, name, text, 1, bytecode::trap_t::none);
                        programs++;
                    }
                }
            }
        }
    }
    printf("pyco-script-vm-tests: %u programs of a container's method through a step\n", programs);
}

void a_containers_step_beside_what_a_program_does(test::context_t *context)
{
    // 08's "in place" on an assignable optional, its arguments evaluated where it holds a value and once; the steps
    // past a method's result, one of whose type the step before records; the traps, and a constant's run (18, AQ605).
    struct program_t
    {
        const char *name;
        const char *more; // definitions of its own
        const char *body; // f's
        uint32_t result;
        bytecode::trap_t trap;
    };
    static const char HEAD[] = "spot :: struct { x int }\n\nbox :: struct { o ?[]int, m ?[string: []int] }\n\nmade :: function() ?[]int { return [5, 1, 4] }\n\nnothing :: function() ?[]int { return none }\n\n"
                               "scores :: function() ?[string: int] { return [\"a\": 1, \"b\": 2] }\n\nspots :: function() ?[]spot { return [spot { .x = 5 }, spot { .x = 7 }] }\n\nwords :: function() ?string { return \"a,b,c\" }\n\n"
                               "tick :: function(&mutable n int, v int) int {\n    n += 1\n    return v\n}\n\ntaken :: function(&mutable o ?[]int) int {\n    o = none\n    return 1\n}\n\n"
                               "main :: function() int {\n    return 0\n}\n\n";
    using bytecode::trap_t;
    static const program_t PROGRAMS[] = {
        {"a call's result, its length", "", "return made()?.length() ?? 9", 3, trap_t::none},
        {"a call's absent result", "", "return nothing()?.length() ?? 9", 9, trap_t::none},
        {"last, then a field", "", "return spots()?.last()?.x ?? 9", 7, trap_t::none},
        {"keys, then length", "", "return scores()?.keys()?.length() ?? 9", 2, trap_t::none},
        {"values, then last", "", "return scores()?.values()?.last() ?? 9", 2, trap_t::none},
        {"keys, then last, then length", "", "return scores()?.keys()?.last()?.length() ?? 9", 1, trap_t::none},
        {"keys reversed, then index_of", "", "return scores()?.keys()?.reversed()?.index_of(\"a\") ?? 9", 1, trap_t::none},
        {"split, then length", "", "return words()?.split(\",\")?.length() ?? 9", 3, trap_t::none},
        {"split, then last, then byte", "", "return int(words()?.split(\",\")?.last()?.byte(0) ?? 9)", 99, trap_t::none},
        {"a map's arrays, in a field", "", "b := box { .m = [\"a\": [1, 2]] }\n    return b.m?.values()?.last()?.length() ?? 9", 2, trap_t::none},
        {"an argument that writes a sibling", "", "b := box { .o = made() }\n    c := box { .o = made() }\n    b.o?.push(taken(&mutable c.o))\n    return b.o?.length() ?? 9", 4, trap_t::none},
        {"an argument that reads the optional", "", "o := made()\n    o?.push(o?.length() ?? 9)\n    return o?.last() ?? 9", 3, trap_t::none},
        {"a reading method's argument that writes it", "", "o := made()\n    got := o?.contains(taken(&mutable o)) ?? false\n    return if got && o == none then 1 else 2", 1, trap_t::none},
        {"its arguments left when absent", "", "n := 0\n    o := nothing()\n    o?.push(tick(&mutable n, 3))\n    return n", 0, trap_t::none},
        {"its arguments evaluated once", "", "n := 0\n    o := made()\n    o?.push(tick(&mutable n, 3))\n    return n * 10 + (o?.last() ?? 9)", 13, trap_t::none},
        {"an index outside", "", "o := made()\n    return o?.remove(9) ?? 1", 0, trap_t::index_out_of_bounds},
        {"an empty one popped", "", "o := made()\n    o?.clear()\n    return o?.pop() ?? 1", 0, trap_t::array_empty},
        {"an `if`'s binding", "", "o := made()\n    if n := o?.length() {\n        return n\n    }\n    return 9", 3, trap_t::none},
        {"a guard's binding", "", "o := made()\n    n := o?.last() else {\n        return 9\n    }\n    return n", 4, trap_t::none},
        {"a constant", "N :: made()?.length() ?? 9\n\n", "return N", 3, trap_t::none},
        {"a constant of a constant", "KEPT :: made()\n\nN :: KEPT?.reversed()?.last() ?? 9\n\n", "return N", 5, trap_t::none},
        {"a constant's function that pushes", "grown :: function() int {\n    o := made()\n    o?.push(6)\n    return o?.length() ?? 9\n}\n\nN :: grown()\n\n", "return N", 4, trap_t::none},
        {"a generic's", "grown :: function[T](given ?[]T, more T) int {\n    o := given\n    o?.push(more)\n    return o?.length() ?? 9\n}\n\n", "return grown(made(), 6) * 10 + grown(spots(), spot {})", 43, trap_t::none},
        {"a parameter by `&mutable`", "grow :: function(&mutable o ?[]int) {\n    o?.push(6)\n}\n\n", "o := made()\n    kept := o\n    grow(&mutable o)\n    return (o?.length() ?? 9) * 10 + (kept?.length() ?? 9)", 43, trap_t::none},
        {"a mutable method's own field", "box.grow :: mutable function() {\n    this.o?.push(6)\n}\n\n", "b := box { .o = made() }\n    b.grow()\n    return b.o?.length() ?? 9", 4, trap_t::none},
        {"a loop's elements", "", "os := [made(), nothing(), made()]\n    for &mutable o in os {\n        o?.push(6)\n    }\n    return (os[0]?.length() ?? 1) * 100 + (os[1]?.length() ?? 1) * 10 + (os[2]?.length() ?? 1)", 414, trap_t::none},
        {"sort_by with a capture", "", "o := made()\n    w := 0 - 1\n    o?.sort_by(function(e int) int { return e * w })\n    return o?.last() ?? 9", 1, trap_t::none},
        {"a record of its own pushed", "", "o := spots()\n    if s := o {\n        o?.push(s[0])\n    }\n    return (o?.last()?.x ?? 9) * 10 + (o?.length() ?? 9)", 53, trap_t::none},
    };
    for (const program_t &program : PROGRAMS)
    {
        static char text[4096];
        int length = snprintf(text, sizeof text, "%s%sf :: function(_n int) int {\n    %s\n}\n", HEAD, program.more, program.body);
        PYCO_SCRIPT_REQUIRE(context, length > 0 && static_cast<size_t>(length) < sizeof text);
        runs_to(context, program.name, text, program.result, program.trap);
    }
}
