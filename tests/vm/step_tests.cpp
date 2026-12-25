// tests/vm/step_tests.cpp - a `?.` step names what a plain selector names (08): each kind of value's fields,
// components, columns, swizzles and methods, its own and its base's, by where the step stands in its chain, the value
// there or absent; and a named type's own method through a constraint and an interface. Run at O0 and optimized, the
// VM held to the evaluator (runs_to; AQ637 to AQ639).

#include "cases.h"

#include <stdio.h>
#include <string.h>

using namespace pyco_script;

static const char STEP_HEAD[] =
    "pair :: struct { n int = 4, s string = \"ab\", o ?int = 6, e ?int, d maybe = maybe(8), g maybe, v vec3 = vec3{ .x = 2.0, .y = 3.0 }, l []int = [5, 6, 7], b box[int] = box[int]{ .value = 3 } }\n\n"
    "pair.at :: function(i int) int {\n    return this.n + i\n}\n\n"
    "pair.found :: function(i int) ?int {\n    return if i == 0 then none else this.n + i\n}\n\n"
    "pair.held :: function() maybe {\n    return this.d\n}\n\n"
    "pair.words :: function() string {\n    return this.s + \"c\"\n}\n\n"
    "pair.whole :: function() pair {\n    return pair{ .n = this.n + 1 }\n}\n\n"
    "pair.aim :: function() vec3 {\n    return this.v\n}\n\n"
    "pair.add :: mutable function(i int) int {\n    this.n += i\n    return this.n\n}\n\n"
    "base :: ?int\n\n"
    "maybe :: distinct ?int\n\n"
    "maybe.size :: function() int {\n    return (base(this) ?? 70) + 1\n}\n\n"
    "count :: distinct int\n\n"
    "count.twice :: function() int {\n    return int(this) * 2\n}\n\n"
    "name :: distinct string\n\n"
    "name.size :: function() int {\n    return string(this).length()\n}\n\n"
    "name.join :: mutable function(text string) int {\n    this = name(string(this) + text)\n    return this.length()\n}\n\n"
    "spot :: distinct vec3\n\n"
    "spot.wide :: function() float {\n    return this.x + this.y\n}\n\n"
    "ints :: []int\n\n"
    "list :: distinct []int\n\n"
    "list.total :: function() int {\n    n := 0\n    for one in ints(this) {\n        n += one\n    }\n    return n\n}\n\n"
    "box[T] :: struct { value T }\n\n"
    "box[T].get :: function() T {\n    return this.value\n}\n\n"
    "color :: enum { red, green }\n\n"
    "color.code :: function() int {\n    return if this == color.green then 1 else 0\n}\n\n"
    "form :: enum { dot, line(length int) }\n\n"
    "form.size :: function() int {\n    return match this {\n        .dot => 0\n        .line(length) => length\n    }\n}\n\n"
    "trio :: function() [3]int {\n    three := [3]int{}\n    three[0] = 5\n    three[1] = 6\n    three[2] = 7\n    return three\n}\n\n"
    "sized :: interface {\n    size :: function() int,\n    grow :: mutable function(by_how int) int,\n}\n\n"
    "pair.size :: function() int {\n    return this.n\n}\n\n"
    "pair.grow :: mutable function(by_how int) int {\n    this.n += by_how\n    return this.n\n}\n\n"
    "tile :: distinct pair\n\n"
    "tile.area :: function() int {\n    return this.n * 10\n}\n\n"
    "hue :: distinct color\n\n"
    "hue.deep :: function() int {\n    return if this == hue(color.green) then 8 else 0\n}\n\n"
    "counts :: [string: int]\n\n"
    "table :: distinct counts\n\n"
    "table.total :: function() int {\n    n := 0\n    for one in counts(this).values() {\n        n += one\n    }\n    return n\n}\n\n"
    "triple :: [3]int\n\n"
    "row :: distinct triple\n\n"
    "row.second :: function() int {\n    return triple(this)[1]\n}\n\n"
    "turn :: distinct quat\n\n"
    "turn.still :: function() int {\n    return int(this.w) + 1\n}\n\n"
    "grid :: distinct mat3\n\n"
    "grid.corner :: function() int {\n    return int(this.c1.x) + 1\n}\n\n"
    "flag :: distinct bool\n\n"
    "flag.number :: function() int {\n    return if bool(this) then 6 else 0\n}\n\n"
    "thing :: distinct sized\n\n"
    "thing.twice :: function() int {\n    return sized(this).size() * 2\n}\n\n"
    "measured :: interface {\n    measure :: function() int,\n}\n\n"
    "main :: function() int {\n    return 0\n}\n\n";

// A type, a value of it, and whether a constant may hold one.
struct step_kind_t
{
    const char *type;
    const char *value;
    bool constant;
};

static const step_kind_t KINDS[] = {
    {"pair", "pair{}", true},
    {"vec2", "vec2{ .x = 2.0, .y = 3.0 }", true},
    {"vec3", "vec3{ .x = 2.0, .z = 4.0 }", true},
    {"ivec3", "ivec3{ .x = 2, .z = 4 }", true},
    {"quat", "quat{}", true},
    {"mat3", "mat3{ .c1 = vec3{ .x = 5.0 } }", true},
    {"spot", "spot(vec3{ .x = 2.0, .y = 3.0 })", true},
    {"maybe", "maybe(5)", true},
    {"count", "count(5)", true},
    {"name", "name(\"abc\")", true},
    {"list", "list([4, 5])", true},
    {"tile", "tile(pair{})", true},
    {"hue", "hue(color.green)", true},
    {"table", "table([\"k\": 5])", true},
    {"row", "row(trio())", true},
    {"turn", "turn(quat{})", true},
    {"grid", "grid(mat3{ .c1 = vec3{ .x = 5.0 } })", true},
    {"flag", "flag(true)", true},
    {"thing", "thing(sized(pair{}))", false},
    {"box[int]", "box[int]{ .value = 7 }", true},
    {"box[?int]", "box[?int]{ .value = 7 }", true},
    {"box[maybe]", "box[maybe]{ .value = maybe(7) }", true},
    {"color", "color.green", true},
    {"form", "form.line(5)", true},
    {"sized", "sized(pair{})", false},
    {"string", "\"a,b\"", true},
    {"[]int", "[5, 6, 7]", true},
    {"[]maybe", "[maybe(5), maybe{}]", true},
    {"[]pair", "[pair{}]", true},
    {"[3]int", "trio()", true},
    {"[string: int]", "[\"k\": 5]", true},
    {"[string: maybe]", "[\"k\": maybe(5)]", true},
};

// One step on a kind: its text after the dot, the int its value `one` gives, and what that is, ABSENT where the step
// itself gives none; whether what a plain selector gives is an optional already, and whether the step writes.
struct named_step_t
{
    uint32_t kind;
    const char *text;
    const char *one;
    uint32_t gives;
    bool optional;
    bool writes;
};

static constexpr uint32_t ABSENT = 90;

static const named_step_t STEPS[] = {
    {0, "n", "one", 4, false, false},
    {0, "s", "one.length()", 2, false, false},
    {0, "o", "one", 6, true, false},
    {0, "e", "one", ABSENT, true, false},
    {0, "d", "one.size()", 9, false, false},
    {0, "g", "one.size()", 71, false, false},
    {0, "v", "int(one.x)", 2, false, false},
    {0, "l", "one.length()", 3, false, false},
    {0, "b", "one.value", 3, false, false},
    {0, "at(1)", "one", 5, false, false},
    {0, "found(1)", "one", 5, true, false},
    {0, "found(0)", "one", ABSENT, true, false},
    {0, "held()", "one.size()", 9, false, false},
    {0, "words()", "one.length()", 3, false, false},
    {0, "whole()", "one.n", 5, false, false},
    {0, "aim()", "int(one.x)", 2, false, false},
    {0, "add(3)", "one", 7, false, true},
    {1, "x", "int(one)", 2, false, false},
    {1, "y", "int(one)", 3, false, false},
    {1, "yx", "int(one.x)", 3, false, false},
    {1, "xxy", "int(one.x)", 2, false, false},
    {2, "x", "int(one)", 2, false, false},
    {2, "z", "int(one)", 4, false, false},
    {2, "b", "int(one)", 4, false, false},
    {2, "zx", "int(one.x)", 4, false, false},
    {2, "zyx", "int(one.x)", 4, false, false},
    {3, "x", "one", 2, false, false},
    {3, "z", "one", 4, false, false},
    {4, "w", "int(one)", 1, false, false},
    {4, "x", "int(one)", 0, false, false},
    {5, "c0", "int(one.x)", 1, false, false},
    {5, "c1", "int(one.x)", 5, false, false},
    {6, "y", "int(one)", 3, false, false},
    {6, "yx", "int(one.x)", 3, false, false},
    {6, "wide()", "int(one)", 5, false, false},
    {7, "size()", "one", 6, false, false},
    {8, "twice()", "one", 10, false, false},
    {9, "size()", "one", 3, false, false},
    {9, "length()", "one", 3, false, false},
    {9, "trim()", "one.length()", 3, false, false},
    {9, "find(\"c\")", "one", 2, true, false},
    {9, "byte(0)", "int(one)", 97, false, false},
    {9, "join(\"de\")", "one", 5, false, true},
    {10, "total()", "one", 9, false, false},
    {11, "n", "one", 4, false, false},
    {11, "e", "one", ABSENT, true, false},
    {11, "d", "one.size()", 9, false, false},
    {11, "area()", "one", 40, false, false},
    {12, "deep()", "one", 8, false, false},
    {13, "total()", "one", 5, false, false},
    {14, "second()", "one", 6, false, false},
    {15, "w", "int(one)", 1, false, false},
    {15, "still()", "one", 2, false, false},
    {16, "c1", "int(one.x)", 5, false, false},
    {16, "corner()", "one", 6, false, false},
    {17, "number()", "one", 6, false, false},
    {18, "twice()", "one", 8, false, false},
    {19, "value", "one", 7, false, false},
    {19, "get()", "one", 7, false, false},
    {20, "value", "one", 7, true, false},
    {20, "get()", "one", 7, true, false},
    {21, "value", "one.size()", 8, false, false},
    {21, "get()", "one.size()", 8, false, false},
    {22, "code()", "one", 1, false, false},
    {23, "size()", "one", 5, false, false},
    {24, "size()", "one", 4, false, false},
    {24, "grow(2)", "one", 6, false, true},
    {25, "length()", "one", 3, false, false},
    {25, "byte(1)", "int(one)", 44, false, false},
    {25, "find(\"b\")", "one", 2, true, false},
    {25, "find(\"z\")", "one", ABSENT, true, false},
    {25, "contains(\"b\")", "(if one then 1 else 0)", 1, false, false},
    {25, "starts_with(\"b\")", "(if one then 1 else 0)", 0, false, false},
    {25, "ends_with(\"b\")", "(if one then 1 else 0)", 1, false, false},
    {25, "trim()", "one.length()", 3, false, false},
    {25, "split(\",\")", "one.length()", 2, false, false},
    {26, "length()", "one", 3, false, false},
    {26, "contains(6)", "(if one then 1 else 0)", 1, false, false},
    {26, "index_of(7)", "one", 2, true, false},
    {26, "index_of(9)", "one", ABSENT, true, false},
    {26, "last()", "one", 7, true, false},
    {26, "reversed()", "one.length()", 3, false, false},
    {26, "pop()", "one", 7, false, true},
    {26, "remove(0)", "one", 5, false, true},
    {27, "last()", "one.size()", 71, true, false},
    {27, "length()", "one", 2, false, false},
    {27, "pop()", "one.size()", 71, false, true},
    {27, "remove(0)", "one.size()", 6, false, true},
    {28, "last()", "one.n", 4, true, false},
    {28, "pop()", "one.n", 4, false, true},
    {29, "length()", "one", 3, false, false},
    {29, "contains(6)", "(if one then 1 else 0)", 1, false, false},
    {29, "index_of(7)", "one", 2, true, false},
    {29, "reversed()", "one[0]", 7, false, false},
    {30, "length()", "one", 1, false, false},
    {30, "contains(\"k\")", "(if one then 1 else 0)", 1, false, false},
    {30, "keys()", "one.length()", 1, false, false},
    {30, "values()", "one.length()", 1, false, false},
    {30, "remove(\"k\")", "one", 5, true, true},
    {30, "remove(\"z\")", "one", ABSENT, true, true},
    {31, "length()", "one", 1, false, false},
    {31, "remove(\"k\")", "one.size()", 6, true, true},
};

// Where a step stands: its program, `$T` the type, `$V` the value or `none` and `$L` the lines that take the step; the
// chain before it; whether it may write there, whether the optional may be absent there, and whether it is a
// constant's.
struct step_place_t
{
    const char *name;
    const char *text;
    const char *chain;
    bool writable;
    bool absent;
    bool constant;
};

static const step_place_t PLACES[] = {
    {"local", "f :: function(_n int) int {\n    o := ?$T{}\n    o = $V\n$L}\n", "o", true, true, false},
    {"field", "held :: struct { o ?$T }\n\nf :: function(_n int) int {\n    h := held{}\n    h.o = $V\n$L}\n", "h.o", true, true, false},
    {"element", "f :: function(_n int) int {\n    xs := [?$T{}, ?$T{}]\n    xs[1] = $V\n$L}\n", "xs[1]", true, true, false},
    {"map", "f :: function(_n int) int {\n    m := [string: $T]{}\n    m[\"a\"] = $V\n$L}\n", "m[\"a\"]", false, false, false},
    {"call", "made :: function() ?$T {\n    o := ?$T{}\n\n    o = $V\n    return o\n}\n\nf :: function(_n int) int {\n$L}\n", "made()", false, true, false},
    {"second", "held :: struct { f $T }\n\nf :: function(_n int) int {\n    i := held{ .f = $V }\n    h := ?held{}\n    h = i\n$L}\n", "h?.f", false, false, false},
    {"second optional", "held :: struct { f ?$T }\n\nf :: function(_n int) int {\n    i := held{ .f = $V }\n    h := ?held{}\n    h = i\n$L}\n", "h?.f", false, true, false},
    {"third", "held :: struct { f $T }\n\nouter :: struct { i ?held }\n\nf :: function(_n int) int {\n    i := held{ .f = $V }\n    e := outer{}\n    e.i = i\n    h := ?outer{}\n    h = e\n$L}\n", "h?.i?.f", false, false, false},
    {"after method", "held :: struct { f $T }\n\nheld.give :: function() $T {\n    return this.f\n}\n\nf :: function(_n int) int {\n    i := held{ .f = $V }\n    h := ?held{}\n    h = i\n$L}\n", "h?.give()", false, false, false},
    {"after optional method", "held :: struct { f ?$T }\n\nheld.give :: function() ?$T {\n    return this.f\n}\n\nf :: function(_n int) int {\n    i := held{ .f = $V }\n    h := ?held{}\n    h = i\n$L}\n", "h?.give()", false, true, false},
    {"element chain", "held :: struct { f $T }\n\nf :: function(_n int) int {\n    i := held{ .f = $V }\n    hs := [?held{}]\n    hs[0] = i\n$L}\n", "hs[0]?.f", false, false, false},
    {"map chain", "held :: struct { f $T }\n\nf :: function(_n int) int {\n    i := held{ .f = $V }\n    hs := [\"a\": i]\n$L}\n", "hs[\"a\"]?.f", false, false, false},
    {"constant", "held :: struct { f ?$T }\n\nHELD :: held{ .f = $V }\n\nf :: function(_n int) int {\n$L}\n", "HELD.f", false, true, true},
    {"parameter", "read :: function(&o ?$T) int {\n$L}\n\nf :: function(_n int) int {\n    h := ?$T{}\n    h = $V\n    return read(h)\n}\n", "o", false, true, false},
    {"parentheses", "f :: function(_n int) int {\n    o := ?$T{}\n    o = $V\n$L}\n", "(o)", false, true, false},
};

// `text` appended with each mark written: `$T`, `$V` and `$L` by `type`, `value` and `lines`.
static bool _filled(core::string_builder_t *into, const char *text, const char *type, const char *value, const char *lines)
{
    bool kept = true;
    for (const char *at = text; *at != 0 && kept; at++)
    {
        const char *mark = at[0] == '$' && at[1] == 'T' ? type : at[0] == '$' && at[1] == 'V' ? value : at[0] == '$' && at[1] == 'L' ? lines : nullptr;
        kept = mark != nullptr ? core::append(into, core::string_view_t{.data = mark, .length = static_cast<uint32_t>(strlen(mark))}) : core::append(into, {.data = at, .length = 1});
        at += mark != nullptr ? 1 : 0;
    }
    return kept;
}

static void _run_step(test::context_t *context, const named_step_t &step, const step_place_t *place, bool there)
{
    const step_kind_t &kind = KINDS[step.kind];
    char lines[256];
    const char *chain = place != nullptr ? place->chain : "v";
    snprintf(lines, sizeof lines, place != nullptr || step.optional ? "    if one := %s%s%s {\n        return %s\n    }\n    return 90\n" : "    one := %s%s%s\n    return %s\n", chain, place != nullptr ? "?." : ".", step.text, step.one);
    core::string_builder_t program = {.bytes = {.allocator = nullptr}};
    bool kept = core::append(&program, core::text(STEP_HEAD)) && _filled(&program, place != nullptr ? place->text : "f :: function(_n int) int {\n    v := $V\n$L}\n", kind.type, there ? kind.value : "none", lines) &&
                core::append(&program, {.data = "", .length = 1});
    PYCO_SCRIPT_REQUIRE(context, kept);
    char name[160];
    snprintf(name, sizeof name, "`%s` of a `%s`, %s, %s", step.text, kind.type, place != nullptr ? place->name : "the value itself", there ? "there" : "absent");
    runs_to(context, name, program.bytes.data, there ? step.gives : ABSENT, bytecode::trap_t::none);
    core::destroy(&program.bytes);
}

void a_step_names_what_a_plain_selector_names(test::context_t *context)
{
    // Each step on the value itself, on a local's optional there and absent, and in two more places the seed draws, one
    // of them absent.
    test::random_t random = {.state = test::seed(context)};
    for (const named_step_t &step : STEPS)
    {
        _run_step(context, step, nullptr, true);
        _run_step(context, step, &PLACES[0], true);
        _run_step(context, step, &PLACES[0], false);
        for (uint32_t pass = 0; pass < 2; pass++)
        {
            const bool there = pass == 0;
            const step_place_t *place = nullptr;
            while (place == nullptr || (step.writes && !place->writable) || (!there && !place->absent) || (place->constant && !KINDS[step.kind].constant))
            {
                place = &PLACES[1 + test::below(&random, PYCO_SCRIPT_COUNT_OF(PLACES) - 1)];
            }
            _run_step(context, step, place, there);
        }
    }
}

// The types a script names, each given a method `measure` of its own.
static const char *const NAMED[] = {"pair", "spot", "maybe", "count", "name", "list", "tile", "hue", "table", "row", "turn", "grid", "flag", "thing", "color", "form"};

void a_named_types_own_method_is_found_wherever_it_is_called(test::context_t *context)
{
    // Its own method through a constraint, on a parameter by value and by `&`, on an optional and on an element, and
    // through an interface value and an optional of one.
    struct way_t
    {
        const char *name;
        const char *text;
    };
    static const way_t WAYS[] = {
        {"a constraint", "asked :: function[T: measured](x T) int {\n    return x.measure()\n}\n\nf :: function(_n int) int {\n    return asked($V)\n}\n"},
        {"an optional of a constraint's", "asked :: function[T: measured](x ?T) int {\n    return x?.measure() ?? 90\n}\n\nf :: function(_n int) int {\n    o := ?$T{}\n    o = $V\n    return asked(o)\n}\n"},
        {"a reference", "asked :: function[T: measured](&x T) int {\n    return x.measure()\n}\n\nf :: function(_n int) int {\n    v := $V\n    return asked(v)\n}\n"},
        {"an element", "asked :: function[T: measured](xs []T) int {\n    return xs[0].measure() + (xs.last()?.measure() ?? 90)\n}\n\nf :: function(_n int) int {\n    return asked([$V]) / 2\n}\n"},
        {"an interface", "f :: function(_n int) int {\n    v := measured($V)\n    return v.measure()\n}\n"},
        {"an optional interface", "f :: function(_n int) int {\n    o := ?measured{}\n    o = measured($V)\n    return o?.measure() ?? 90\n}\n"},
    };
    uint32_t gives = 30;
    for (const char *type : NAMED)
    {
        const step_kind_t *kind = nullptr;
        for (const step_kind_t &row : KINDS)
        {
            kind = strcmp(row.type, type) == 0 ? &row : kind;
        }
        PYCO_SCRIPT_REQUIRE(context, kind != nullptr);
        char method[128];
        snprintf(method, sizeof method, "%s.measure :: function() int {\n    return %u\n}\n\n", type, gives);
        for (const way_t &way : WAYS)
        {
            core::string_builder_t program = {.bytes = {.allocator = nullptr}};
            bool kept = core::append(&program, core::text(STEP_HEAD)) && core::append(&program, core::string_view_t{.data = method, .length = static_cast<uint32_t>(strlen(method))}) && _filled(&program, way.text, type, kind->value, "") &&
                        core::append(&program, {.data = "", .length = 1});
            PYCO_SCRIPT_REQUIRE(context, kept);
            char name[96];
            snprintf(name, sizeof name, "`%s`, by %s", type, way.name);
            runs_to(context, name, program.bytes.data, gives, bytecode::trap_t::none);
            core::destroy(&program.bytes);
        }
        gives++;
    }
}
