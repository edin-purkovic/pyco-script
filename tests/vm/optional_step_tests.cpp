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
    bool number;  // a number's alone
};

static const step_method_t ARRAY_METHODS[] = {
    {resolution_t::array_length, "length()", gives_t::value, true, false, false},      {resolution_t::array_push, "push($3)", gives_t::nothing, false, false, false},     {resolution_t::array_pop, "pop()", gives_t::value, false, false, false},
    {resolution_t::array_last, "last()", gives_t::optional, false, false, false},      {resolution_t::array_insert, "insert(1, $3)", gives_t::nothing, false, false, false}, {resolution_t::array_remove, "remove(1)", gives_t::value, false, false, false},
    {resolution_t::array_clear, "clear()", gives_t::nothing, false, false, false},     {resolution_t::array_reserve, "reserve(9)", gives_t::nothing, false, false, false}, {resolution_t::array_contains, "contains($1)", gives_t::value, true, false, false},
    {resolution_t::array_index_of, "index_of($2)", gives_t::optional, true, false, false}, {resolution_t::array_sort, "sort()", gives_t::nothing, true, true, false},     {resolution_t::array_sort_by, "sort_by(%)", gives_t::nothing, true, false, false},
    {resolution_t::array_reversed, "reversed()", gives_t::value, true, false, false},  {resolution_t::array_swap, "swap(0, 2)", gives_t::nothing, true, false, false},
    {resolution_t::array_sum, "sum()", gives_t::value, true, false, true},     {resolution_t::array_least, "min()", gives_t::optional, true, false, true},     {resolution_t::array_greatest, "max()", gives_t::optional, true, false, true},
    {resolution_t::array_fill, "fill($1)", gives_t::nothing, true, false, false},
};
static_assert(PYCO_SCRIPT_COUNT_OF(ARRAY_METHODS) == static_cast<uint32_t>(resolution_t::array_swap) - static_cast<uint32_t>(resolution_t::array_length) + 1, "every method of an array");

static const step_method_t MAP_METHODS[] = {
    {resolution_t::map_length, "length()", gives_t::value, false, false, false},  {resolution_t::map_contains, "contains(\"b\")", gives_t::value, false, false, false}, {resolution_t::map_remove, "remove(\"b\")", gives_t::optional, false, false, false},
    {resolution_t::map_clear, "clear()", gives_t::nothing, false, false, false}, {resolution_t::map_keys, "keys()", gives_t::value, false, false, false},             {resolution_t::map_values, "values()", gives_t::value, false, false, false},
};
static_assert(PYCO_SCRIPT_COUNT_OF(MAP_METHODS) == static_cast<uint32_t>(resolution_t::map_values) - static_cast<uint32_t>(resolution_t::map_length) + 1, "every method of a map");

struct step_element_t
{
    const char *type;
    const char *values[4];
    const char *key;
    bool ordered;
    bool number;
};

static const step_element_t ELEMENTS[] = {
    {"int", {"5", "1", "4", "9"}, "function(e int) int { return 0 - e }", true, true},
    {"string", {"\"pear\"", "\"fig\"", "\"apple\"", "\"ab\""}, "function(e string) int { return e.length() }", true, false},
    {"spot", {"spot { .x = 5 }", "spot { .x = 1 }", "spot { .x = 4 }", "spot { .x = 9 }"}, "function(e spot) int { return e.x }", false, false},
    {"?int", {"some(5)", "nothing()", "some(4)", "some(9)"}, "function(e ?int) int { return e ?? 7 }", false, false},
    {"[]int", {"[5, 5]", "[1]", "[4, 4, 4]", "[9]"}, "function(e []int) int { return e.length() }", false, false},
};

// Where the optional stands: how it is made, the path the step is taken on, the path it is read by afterwards, and how
// often the step's path is walked to it.
struct optional_place_t
{
    const char *name;
    const char *made;
    const char *path;
    const char *read;
    uint32_t walked;
};

static const optional_place_t STEP_PLACES[] = {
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
                if ((fixed && !method.fixed) || (method.ordered && !element.ordered) || (method.number && !element.number))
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
                    const optional_place_t &place = STEP_PLACES[at];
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
        {"an optional in parentheses, which the argument writes", "", "o := made()\n    got := (o)?.contains(taken(&mutable o)) ?? false\n    return if got && o == none then 1 else 2", 1, trap_t::none},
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

void a_step_reaches_its_optionals_value_in_place(test::context_t *context)
{
    // 08 and 11 (006/05, AQ626): a step's method works on the value where its optional stands, whatever the place; its
    // place is found after its arguments, so one that writes beside it, or another holder of the same arrays, changes
    // nothing the method sees. `given` shares every array the place holds. A program returns what the call gave, then
    // each box's tally, its parts weighed apart.
    static const char HEAD[] = "sized :: interface {\n    area :: function(m int) int,\n    grow :: mutable function(m int) int,\n}\n\nsquare :: struct { side int = 6 }\n\nsquare.area :: function(m int) int { return this.side * m }\n\n"
                               "square.grow :: mutable function(m int) int {\n    this.side += m\n    return this.side\n}\n\nbag :: struct { xs []int = [2, 3] }\n\nbag.at :: function(i int) int { return this.xs[i] }\n\n"
                               "bag.add :: mutable function(x int) int {\n    this.xs.push(x)\n    return this.xs.length()\n}\n\nbox :: struct { o ?bag = bag{}, l ?[]int = [4, 5], i ?sized = none, n int = 0 }\n\n"
                               "summed :: function(xs []int) int {\n    total := 0\n    for x in xs {\n        total += x\n    }\n    return total\n}\n\n"
                               "tally :: function(b box) int {\n    o := b.o ?? bag { .xs = []int{} }\n    return summed(o.xs) + 3 * summed(b.l ?? []int{}) + 7 * (b.i?.area(1) ?? 0) + 20 * b.n\n}\n\n"
                               "tick :: function(&mutable n int) int {\n    n += 1\n    return 1\n}\n\n"
                               "bag.put :: mutable function(x int) { this.xs[0] = x }\n\nchanged :: function(&mutable b box) int {\n    b.o?.put(50)\n    b.l?.push(50)\n    return 1\n}\n\n"
                               "hold :: struct { b box, c ?box = none }\n\ndeep :: struct { h ?hold = none }\n\nmain :: function() int {\n    return 0\n}\n\n";
    static constexpr uint32_t BASE = 5 + 3 * 9 + 7 * 6; // a box's tally as it is made
    struct place_t
    {
        const char *name;
        const char *more;    // a function that holds the call instead of f
        const char *body;    // f's, `$` the call and the return
        const char *path;    // to the box, its `?.` with it where the box is an optional's value
        const char *value;   // the box itself
        const char *sibling; // an int beside the optional, that an argument may write; null where none may
        const char *another; // one in another element; null where there is none
        bool writes;         // a method that writes may be called on it (08: through one `?.`)
    };
    static const place_t PLACES[] = {
        {"a local", "", "b := given\n    $", "b", "b", "b.n", nullptr, true},
        {"a field", "", "h := hold { .b = given }\n    $", "h.b", "h.b", "h.b.n", nullptr, true},
        {"an element", "", "bs := [box{}, given]\n    $", "bs[1]", "bs[1]", "bs[1].n", "bs[0].n", true},
        {"an element's field", "", "hs := [hold { .b = box{} }, hold { .b = given }]\n    $", "hs[1].b", "hs[1].b", "hs[1].b.n", "hs[0].b.n", true},
        {"an element's element", "", "bs := [[box{}, given]]\n    $", "bs[0][1]", "bs[0][1]", "bs[0][1].n", "bs[0][0].n", true},
        {"a fixed array's element", "", "bs := [2]box{}\n    bs[1] = given\n    $", "bs[1]", "bs[1]", "bs[1].n", "bs[0].n", true},
        {"an element behind an index that is worked out", "", "bs := [box{}, given]\n    at := given.n + 1\n    $", "bs[at]", "bs[at]", "bs[at].n", "bs[at - 1].n", true},
        {"a loop's element", "", "bs := [given]\n    for &mutable b in bs {\n        $\n    }\n    return 0", "b", "b", "b.n", nullptr, true},
        {"a map's value bound", "", "m := [\"a\": given]\n    if &mutable b := m[\"a\"] {\n        $\n    }\n    return 0", "b", "b", "b.n", nullptr, true},
        {"a map's value", "", "m := [\"a\": given]\n    $", "m[\"a\"]?", "(m[\"a\"] ?? box{})", nullptr, nullptr, false},
        {"a chain of two", "", "h := hold { .b = box{}, .c = given }\n    $", "h.c?", "(h.c ?? box{})", nullptr, "h.b.n", false},
        {"a chain of three", "", "d := deep { .h = hold { .b = box{}, .c = given } }\n    $", "d.h?.c?", "(d.h?.c ?? box{})", nullptr, nullptr, false},
        {"a chain behind an element", "", "hs := [hold { .b = box{}, .c = given }]\n    $", "hs[0].c?", "(hs[0].c ?? box{})", nullptr, "hs[0].b.n", false},
        {"a chain behind a map's value", "", "m := [\"a\": hold { .b = box{}, .c = given }]\n    $", "m[\"a\"]?.c?", "(m[\"a\"]?.c ?? box{})", nullptr, nullptr, false},
        {"`this`", "box.run :: mutable function(&mutable given box, &mutable other int) int {\n    $\n}\n\n", "b := given\n    return b.run(&mutable given, &mutable other)", "this", "this", "this.n", nullptr, true},
        {"a `&mutable` parameter", "run :: function(&mutable b box, &mutable given box, &mutable other int) int {\n    $\n}\n\n", "b := given\n    return run(&mutable b, &mutable given, &mutable other)", "b", "b", "b.n", nullptr, true},
        {"a span's element", "run :: function(&mutable bs span[box], &mutable given box, &mutable other int) int {\n    $\n}\n\n", "bs := [box{}, given]\n    return run(&mutable bs, &mutable given, &mutable other)", "bs[1]", "bs[1]", "bs[1].n", "bs[0].n", true},
    };
    struct step_t
    {
        const char *name;
        const char *call; // `$` the path, `@` the argument
        bool writes;
        uint32_t gives;
        uint32_t adds; // to the box's tally
    };
    static const step_t STEPS[] = {
        {"a method that reads", "got := $.o?.at(@) ?? 90", false, 3, 0},
        {"a method that writes", "got := $.o?.add(@) ?? 90", true, 3, 1},
        {"an array's method that reads", "got := $.l?.index_of(@ + 4) ?? 90", false, 1, 0},
        {"an array's method that writes", "got := 2\n    $.l?.push(@)", true, 2, 3},
        {"an interface's member that reads", "got := $.i?.area(@) ?? 90", false, 6, 0},
        {"an interface's member that writes", "got := $.i?.grow(@) ?? 90", true, 7, 7},
    };
    enum class argument_t : uint32_t
    {
        constant,
        reads_itself,
        writes_sibling,
        writes_another,
        writes_a_sharer,
        count,
    };
    static const char *const ARGUMENTS[] = {"one that changes nothing", "one that reads the optional", "one that writes beside it", "one that writes another element", "one that writes a holder of the same arrays"};
    static_assert(PYCO_SCRIPT_COUNT_OF(ARGUMENTS) == static_cast<uint32_t>(argument_t::count), "every argument has its name");
    uint32_t programs = 0;
    for (const place_t &place : PLACES)
    {
        for (const step_t &step : STEPS)
        {
            for (uint32_t kind = 0; kind < static_cast<uint32_t>(argument_t::count); kind++)
            {
                argument_t written = static_cast<argument_t>(kind);
                const char *target = written == argument_t::writes_sibling ? place.sibling : written == argument_t::writes_another ? place.another : "";
                if ((step.writes && !place.writes) || target == nullptr)
                {
                    continue;
                }
                char argument[96] = "1";
                switch (written)
                {
                    case argument_t::constant: break;
                    case argument_t::reads_itself: snprintf(argument, sizeof argument, "((%s.o?.at(0) ?? 0) - 1)", place.path); break;
                    case argument_t::writes_sibling:
                    case argument_t::writes_another: snprintf(argument, sizeof argument, "tick(&mutable %s)", target); break;
                    case argument_t::writes_a_sharer: snprintf(argument, sizeof argument, "changed(&mutable given)"); break;
                    case argument_t::count: break;
                }
                char call[512] = {};
                size_t length = 0;
                for (const char *at = step.call; *at != '\0'; at++)
                {
                    const char one[2] = {*at, '\0'};
                    length += static_cast<size_t>(snprintf(call + length, sizeof call - length, "%s", *at == '$' ? place.path : *at == '@' ? argument : one));
                }
                snprintf(call + length, sizeof call - length, "\n    return got * 1000000 + tally(%s) * 1000 + tally(given) + 0 * other", place.value);
                static char text[8192];
                length = static_cast<size_t>(snprintf(text, sizeof text, "%s", HEAD));
                const char *const PARTS[] = {place.more, "f :: function(_n int) int {\n    given := box { .i = square{} }\n    other := 0\n    other += 0\n    ", place.body, "\n}\n"};
                for (const char *part : PARTS)
                {
                    for (const char *at = part; *at != '\0'; at++)
                    {
                        const char one[2] = {*at, '\0'};
                        length += static_cast<size_t>(snprintf(text + length, sizeof text - length, "%s", *at == '$' ? call : one));
                    }
                }
                PYCO_SCRIPT_REQUIRE(context, length + 1 < sizeof text);
                uint32_t tally = BASE + step.adds + (written == argument_t::writes_sibling ? 20 : 0);
                uint32_t shared = BASE + (written == argument_t::writes_a_sharer ? 48 + 3 * 50 : 0);
                char name[192] = {};
                snprintf(name, sizeof name, "%s on %s, its argument %s", step.name, place.name, ARGUMENTS[kind]);
                runs_to(context, name, text, step.gives * 1000000 + tally * 1000 + shared, bytecode::trap_t::none);
                programs++;
            }
        }
    }
    printf("pyco-script-vm-tests: %u programs of a step's method, its place and its argument\n", programs);
}

void a_steps_write_leaves_the_other_holders(test::context_t *context)
{
    // The arrays and maps on the way to an optional are made its holder's own before the value's reference is made, at
    // every level (AQ207, AQ626): with `ys := xs` before it, a write through a step on one is not seen by the other,
    // both ways round, nor by a holder of the value's own array.
    static const char HEAD[] = "bag :: struct { xs []int = [2], n int = 0 }\n\nbag.add :: mutable function(x int) {\n    this.n += x\n    this.xs.push(x)\n}\n\nbag.sum :: function() int { return this.n * 10 + this.xs.length() }\n\n"
                               "made :: function() ?bag { return bag{} }\n\nfirst :: function(all []?bag) int { return all[0]?.sum() ?? 90 }\n\nbox :: struct { o ?bag = bag{}, l ?[]int = [1] }\n\nmain :: function() int {\n    return 0\n}\n\n";
    struct holder_t
    {
        const char *name;
        const char *made;  // `xs` made
        const char *write; // `$` the variable written
        const char *read;  // its sum: 1 as it was made, 12 once written; an array's 1 and 2
        uint32_t after;
    };
    static const holder_t HOLDERS[] = {
        {"an optional's own array", "xs := made()", "$?.add(1)", "($?.sum() ?? 90)", 12},
        {"an optional array", "xs := box{}.l", "$?.push(1)", "($?.length() ?? 90)", 2},
        {"an array of optionals", "xs := [made(), made()]", "$[1]?.add(1)", "($[1]?.sum() ?? 90)", 12},
        {"an array of structs", "xs := [box{}, box{}]", "$[1].o?.add(1)", "($[1].o?.sum() ?? 90)", 12},
        {"an array of structs, an array's step", "xs := [box{}, box{}]", "$[1].l?.push(1)", "($[1].l?.length() ?? 90)", 2},
        {"an array in an array", "xs := [[made()], [made()]]", "$[1][0]?.add(1)", "($[1][0]?.sum() ?? 90)", 12},
        {"an array in an array in an array", "xs := [[[made()]]]", "$[0][0][0]?.add(1)", "($[0][0][0]?.sum() ?? 90)", 12},
        {"a map of arrays", "xs := [\"a\": [made()]]", "if &mutable at := $[\"a\"] {\n        at[0]?.add(1)\n    }", "first($[\"a\"] ?? []?bag{})", 12},
        {"a map of structs", "xs := [\"a\": box{}]", "if &mutable at := $[\"a\"] {\n        at.o?.add(1)\n    }", "($[\"a\"]?.o?.sum() ?? 90)", 12},
        {"a fixed array of optionals", "xs := [2]?bag{}\n    xs[1] = made()", "$[1]?.add(1)", "($[1]?.sum() ?? 90)", 12},
        {"a loop over the elements", "xs := [made()]", "for &mutable at in $ {\n        at?.add(1)\n    }", "($[0]?.sum() ?? 90)", 12},
    };
    for (const holder_t &holder : HOLDERS)
    {
        for (uint32_t other = 0; other < 2; other++)
        {
            char write[256] = {};
            char read[2][192] = {};
            size_t length = 0;
            for (const char *at = holder.write; *at != '\0'; at++)
            {
                const char one[2] = {*at, '\0'};
                length += static_cast<size_t>(snprintf(write + length, sizeof write - length, "%s", *at == '$' ? (other == 0 ? "xs" : "ys") : one));
            }
            for (uint32_t side = 0; side < 2; side++)
            {
                length = 0;
                for (const char *at = holder.read; *at != '\0'; at++)
                {
                    const char one[2] = {*at, '\0'};
                    length += static_cast<size_t>(snprintf(read[side] + length, sizeof read[side] - length, "%s", *at == '$' ? (side == 0 ? "xs" : "ys") : one));
                }
            }
            char text[4096] = {};
            length = static_cast<size_t>(snprintf(text, sizeof text, "%sf :: function(_n int) int {\n    %s\n    ys := xs\n    %s\n    return %s * 100 + %s\n}\n", HEAD, holder.made, write, read[0], read[1]));
            PYCO_SCRIPT_REQUIRE(context, length < sizeof text);
            char name[96] = {};
            snprintf(name, sizeof name, "%s, written by %s", holder.name, other == 0 ? "the first" : "the second");
            uint32_t values[2] = {other == 0 ? holder.after : 1, other == 0 ? 1 : holder.after};
            runs_to(context, name, text, values[0] * 100 + values[1], bytecode::trap_t::none);
        }
    }
}

void a_step_that_traps_leaves_what_its_method_did(test::context_t *context)
{
    // A trap half way through a method leaves the value as the method left it, a step's as the plain call's: the
    // method adds to its cells, then reads past them, and the value is read in the standing entry frame, since a host
    // gets no state back from a trapped call. Its cells are a fixed array: a trap releases what a frame counts.
    static const char HEAD[] = "bag :: struct { cells [3]int, count int = 1 }\n\nbag.grown :: mutable function(i int) int {\n    this.cells[this.count] = 9\n    this.count += 1\n    return this.cells[i]\n}\n\nmade :: function() ?bag { return bag{} }\n\n";
    struct program_t
    {
        const char *name;
        const char *main;
        bool optional;
    };
    static const program_t PROGRAMS[] = {
        {"a plain call", "main :: function() int {\n    o := bag{}\n    got := o.grown(5)\n    return got + o.count\n}\n", false},
        {"a step", "main :: function() int {\n    o := made()\n    got := o?.grown(5) ?? 0\n    return got + (o?.count ?? 0)\n}\n", true},
    };
    struct bag_t
    {
        int32_t cells[3];
        int32_t count;
    };
    for (const program_t &one : PROGRAMS)
    {
        for (uint32_t optimized = 0; optimized < 2; optimized++)
        {
            char text[1024] = {};
            snprintf(text, sizeof text, "%s%s", HEAD, one.main);
            built_program_t built = {};
            bytecode::verified_program_t program = {};
            PYCO_SCRIPT_REQUIRE(context, generate_text(context, text, optimized == 1, true, &built, &program));
            uint32_t entry = function_named(&program, "main");
            PYCO_SCRIPT_REQUIRE(context, entry != UINT32_MAX);
            vm::context_t machine = {};
            PYCO_SCRIPT_REQUIRE(context, vm::create({.allocator = context->allocator, .recursion_limit = 0, .step_budget = 0, .register_capacity = 0, .relocate_at_every_call = false}, &machine));
            uint64_t result = 0;
            vm::ran_t ran = vm::run(&machine, &program, entry, {}, &result);
            uint32_t found = 0;
            bool left = true;
            bytecode::function_t function = bytecode::function(bytecode::program(&program), entry);
            for (uint32_t index = 0; index < function.slots.count && ran == vm::ran_t::trapped; index++)
            {
                // The one slot of the bag, or of the optional that holds it: its presence byte past the bag's bytes.
                const bytecode::slot_t &slot = function.slots.data[index];
                if (slot.kind != bytecode::slot_kind_t::memory)
                {
                    continue;
                }
                bytecode::record_kind_t kind = bytecode::record(bytecode::program(&program), slot.record).kind;
                bool holds = one.optional ? kind == bytecode::record_kind_t::optional && bytecode::presence_offset(&program, slot.record) == sizeof(bag_t)
                                          : kind == bytecode::record_kind_t::structure && bytecode::record(bytecode::program(&program), slot.record).fields.count == 2;
                if (!holds)
                {
                    continue;
                }
                const uint8_t *place = machine.frames[0].memory + slot.place;
                bag_t bag = {};
                memcpy(&bag, place, sizeof bag);
                left = left && bag.count == 2 && bag.cells[0] == 0 && bag.cells[1] == 9 && bag.cells[2] == 0 && (!one.optional || place[sizeof(bag_t)] == 1);
                found++;
            }
            if (ran != vm::ran_t::trapped || found != 1 || !left)
            {
                printf("%s that traps at O%u: ran %u, trap %u, %u slots of the bag, as the method left it %u\n", one.name, optimized, static_cast<uint32_t>(ran), static_cast<uint32_t>(machine.trap), found, left ? 1u : 0u);
            }
            PYCO_SCRIPT_CHECK(context, ran == vm::ran_t::trapped && machine.trap == bytecode::trap_t::index_out_of_bounds && found == 1 && left);
            vm::destroy(&machine);
            bytecode::destroy(&program);
            destroy(&built);
        }
    }
}

// How many rows of `opcode` a function named f has.
static uint32_t _rows_of(const bytecode::verified_program_t *program, bytecode::opcode_t opcode)
{
    uint32_t entry = function_named(program, "f");
    if (entry == UINT32_MAX)
    {
        return UINT32_MAX;
    }
    bytecode::function_t function = bytecode::function(bytecode::program(program), entry);
    uint32_t rows = 0;
    uint32_t words = 0;
    for (uint32_t offset = 0; offset < function.code.count; offset += words)
    {
        bytecode::instruction_t row = {};
        if (!bytecode::decode(function.code.data, function.code.count, offset, &row, &words) || words == 0)
        {
            return UINT32_MAX;
        }
        rows += row.opcode == opcode ? 1 : 0;
    }
    return rows;
}

void a_step_finds_its_place_again_only_after_a_write(test::context_t *context)
{
    // The place of a step's optional is found for the test, let go, and found again last only where an argument may
    // write (006/05, AQ626): with none, or with arguments that only read, the test and the call use one reference. A
    // call counts as one that may write, whatever it takes. A map's key is looked up once in any case: its entry's
    // position stands, since 11 refuses an argument that writes the map. The rows that find a place are counted, at O0
    // and optimized, where numbering finds both places one, since no argument here writes what holds it (008/02).
    static const char HEAD[] = "bag :: struct { count int = 3, xs []int = [1, 2, 3] }\n\nbag.at :: function(i int) int { return this.xs[i] }\n\nbag.add :: mutable function(x int) { this.xs.push(x) }\n\nbox :: struct { o ?bag = bag{} }\n\n"
                               "grow :: function(&mutable xs []int) int {\n    xs.push(1)\n    return 1\n}\n\nlooked :: function(&xs []int) int { return xs.length() }\n\n";
    using bytecode::opcode_t;
    struct counted_t
    {
        const char *made;
        const char *body;
        opcode_t opcode;
        uint32_t rows[2]; // as built, and optimized
    };
    static const char MAP[] = "m := [\"a\": bag{}]";
    static const char ARRAY[] = "xs := [box{}]";
    static const counted_t COUNTED[] = {
        {MAP, "return m[\"a\"]?.count ?? 0", opcode_t::map_find, {1, 1}},
        {MAP, "return m[\"a\"]?.count ?? 0", opcode_t::map_value_element, {1, 1}},
        {MAP, "n := 1\n    return m[\"a\"]?.at(n + 1) ?? 0", opcode_t::map_find, {1, 1}},
        {MAP, "n := 1\n    return m[\"a\"]?.at(n + 1) ?? 0", opcode_t::map_value_element, {1, 1}},
        {MAP, "other := [1]\n    return m[\"a\"]?.at(grow(&mutable other)) ?? 0", opcode_t::map_find, {1, 1}},
        {MAP, "other := [1]\n    return m[\"a\"]?.at(grow(&mutable other)) ?? 0", opcode_t::map_value_element, {2, 1}},
        {ARRAY, "return xs[0].o?.count ?? 0", opcode_t::array_element, {1, 1}},
        {ARRAY, "n := 1\n    return xs[0].o?.at(n + 1) ?? 0", opcode_t::array_element, {1, 1}},
        {ARRAY, "other := [1]\n    return xs[0].o?.at(looked(other)) ?? 0", opcode_t::array_element, {2, 1}},
        {ARRAY, "other := [1]\n    return xs[0].o?.at(grow(&mutable other)) ?? 0", opcode_t::array_element, {2, 1}},
        {ARRAY, "xs[0].o?.add(1)\n    return 0", opcode_t::optional_value_mutable, {1, 1}},
        {ARRAY, "xs[0].o?.add(1)\n    return 0", opcode_t::array_element_mutable, {1, 1}},
    };
    for (const counted_t &counted : COUNTED)
    {
        char text[2048] = {};
        snprintf(text, sizeof text, "%sf :: function() int {\n    %s\n    %s\n}\n\nmain :: function() int {\n    return f()\n}\n", HEAD, counted.made, counted.body);
        for (uint32_t optimized = 0; optimized < 2; optimized++)
        {
            built_program_t built = {};
            bytecode::verified_program_t program = {};
            PYCO_SCRIPT_REQUIRE(context, generate_text(context, text, optimized == 1, true, &built, &program));
            uint32_t rows = _rows_of(&program, counted.opcode);
            if (rows != counted.rows[optimized])
            {
                printf("%s at O%u: %u rows that find the place, not %u\n", counted.body, optimized, rows, counted.rows[optimized]);
            }
            PYCO_SCRIPT_CHECK(context, rows == counted.rows[optimized]);
            bytecode::destroy(&program);
            destroy(&built);
        }
    }
}

namespace
{
    using bytecode::instruction_t;
    using bytecode::opcode_t;
    using bytecode::type_t;

    // An optional of a struct of one int32: 0 the struct, 1 the payload that holds it, 2 the optional, its presence at
    // 4.
    const uint32_t CELL_FIELDS[] = {static_cast<uint32_t>(type_t::int32)};
    const uint32_t CELL_PAYLOAD[] = {bytecode::RECORD_BASE};
    const uint32_t CELL_OPTIONAL[] = {bytecode::RECORD_BASE + 1};
    const hand_record_t CELL_RECORDS[] = {{{CELL_FIELDS, 1}}, {{CELL_PAYLOAD, 1}}, {{CELL_OPTIONAL, 1}, bytecode::record_kind_t::optional}};
    const hand_memory_t CELL_MEMORY = {{CELL_RECORDS, 3}, {}, {}, {}, {}, {}};
    const type_t CELL_RESULTS[] = {type_t::int32};
    const bytecode::slot_t CELL_SLOTS[] = {{bytecode::slot_kind_t::memory, 2, 0}};
    // The optional zeroed, so it holds none, its value bound and read.
    const instruction_t CELL_OF_NONE[] = {
        {.opcode = opcode_t::address_of, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::zero, .a = 0, .b = 0, .c = 0, .d = 0, .word = 2u << 8},
        {.opcode = opcode_t::optional_value_mutable, .a = 1, .b = 0, .c = 0, .d = 0, .word = 2u << 8},
        {.opcode = opcode_t::load_through, .a = 1, .b = 1, .c = static_cast<uint8_t>(type_t::int32), .d = 0, .word = 0},
        {.opcode = opcode_t::return_values, .a = 1, .b = 1, .c = 0, .d = 0, .word = 0},
    };
    const hand_function_t CELL_FUNCTIONS[] = {{.name = "none", .parameters = {}, .results = {CELL_RESULTS, 1}, .write_back_count = 0, .frame_size = 2, .constants = {}, .table = {}, .table_low = 0, .table_default = 0,
                                               .code = {CELL_OF_NONE, PYCO_SCRIPT_COUNT_OF(CELL_OF_NONE)}, .name_range = {}, .modes = {}, .slots = {CELL_SLOTS, 1}, .memory_size = 8, .counted_first = 0, .counted_count = 0}};
}

void the_value_of_none_traps(test::context_t *context)
{
    // `optional_value_mutable` on an optional that holds none (AQ626): `none_unwrapped` at the row, its value never
    // read. By hand, since a step tests its optional first and 11 refuses an argument that would empty it.
    bytecode::verified_program_t program = {};
    PYCO_SCRIPT_REQUIRE(context, verify_hand(context->allocator, CELL_FUNCTIONS, 1, false, &program, &CELL_MEMORY));
    vm::context_t machine = {};
    PYCO_SCRIPT_REQUIRE(context, vm::create({.allocator = context->allocator, .recursion_limit = 0, .step_budget = 0, .register_capacity = 0, .relocate_at_every_call = false}, &machine));
    uint64_t result = 0;
    vm::ran_t ran = vm::run(&machine, &program, 0, {}, &result);
    PYCO_SCRIPT_CHECK(context, ran == vm::ran_t::trapped && machine.trap == bytecode::trap_t::none_unwrapped && machine.trap_offset == 4);
    vm::destroy(&machine);
    PYCO_SCRIPT_CHECK(context, vm_runs_alike(context, &program, 0, {}, {.recursion_limit = 4, .step_budget = 100}, "an optional's value where it holds none"));
    bytecode::destroy(&program);
}
