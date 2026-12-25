// tests/vm/value_form_tests.cpp - a value read from a path, by every use of it whose other part writes that path, and
// an element whose index does, on an array and on a span (11 "Exclusivity", AQ632 to AQ635), run at O0 and optimized,
// the VM held to the evaluator (runs_to). The checker's refusals are the semantic suite's.

#include "cases.h"

#include <stdio.h>
#include <string.h>

using namespace pyco_script;

// A name, and a text or a use's text with what it gives; `$V` in one is the value's form and `$R` the variable its path
// starts at.
struct form_t
{
    const char *name;
    const char *text;
};

struct form_use_t
{
    const char *name;
    const char *text;
    uint32_t gives;
};

// `f`, the function runs_to runs, whose lines, `$L`, a use is written in, its holder where the root says.
static const form_t ROOTS[] = {
    {"a local", "f :: function(_n int) int {\n    return step() ?? 999\n}\n\nstep :: function() ?int {\n    h := holder{}\n    $L\n}\n"},
    {"a parameter", "f :: function(_n int) int {\n    h := holder{}\n    return step(&mutable h) ?? 999\n}\n\nstep :: function(&mutable p holder) ?int {\n    $L\n}\n"},
    {"this", "f :: function(_n int) int {\n    h := holder{}\n    return h.step() ?? 999\n}\n\nholder.step :: mutable function() ?int {\n    $L\n}\n"},
    {"an element", "f :: function(_n int) int {\n    return step() ?? 999\n}\n\nstep :: function() ?int {\n    hs := [holder{}]\n    $L\n}\n"},
};

static const char *const PATHS[] = {"h", "p", "this", "hs[0]"};
static_assert(PYCO_SCRIPT_COUNT_OF(PATHS) == PYCO_SCRIPT_COUNT_OF(ROOTS), "a path for each root");

static const char VALUE_HEAD[] =
    "kinds :: enum { nothing, dot(n int) }\n\n"
    "bag :: struct {\n    items []int = [1, 2],\n    grid [2]int = [1, 2],\n    count int = 2,\n    name string = \"ab\",\n    table [string: int] = [\"a\": 1, \"b\": 2],\n    dir vec3 = vec3{ .x = 1 },\n    kind kinds = kinds.dot(2),\n}\n\n"
    "sack :: distinct bag\n\n"
    "reader :: interface {\n    at :: function(i int) int,\n}\n\n"
    "holder :: struct {\n    b bag = bag{},\n    s sack = sack(bag{}),\n    m ?bag = bag{},\n    list []bag = [bag{}, bag{}],\n    yes bool = true,\n}\n\n"
    "bag.at :: function(i int) int {\n    return this.items[1] * 10 + this.count + i\n}\n\n"
    "bag.with :: function(&mutable h holder) int {\n    _ = h.wreck()\n    return this.items[1] * 10 + this.count\n}\n\n"
    "bag.spoil :: mutable function() {\n    this.items.push(5)\n    this.items[1] = 50\n    this.grid[1] = 50\n    this.count = 70\n    this.name = \"zzzz\"\n    _ = this.table.remove(\"b\")\n    this.dir = vec3{ .x = 5 }\n    this.kind = kinds.dot(70)\n}\n\n"
    "holder.wreck :: mutable function() int {\n    this.b.spoil()\n    base := bag(this.s)\n    base.spoil()\n    this.s = sack(base)\n    this.m?.spoil()\n    this.list[0].spoil()\n    this.yes = false\n    return 0\n}\n\n"
    "holder.mixed :: mutable function(&a bag) int {\n    _ = this.wreck()\n    return a.items[1] * 10 + a.count\n}\n\n"
    "wreck :: function(&mutable h holder) int {\n    return h.wreck()\n}\n\n"
    "word :: function(&mutable h holder, text string) string {\n    _ = h.wreck()\n    return text\n}\n\n"
    "fresh :: function(&mutable h holder) bag {\n    _ = h.wreck()\n    return bag{}\n}\n\n"
    "turned :: function(&mutable h holder) vec3 {\n    _ = h.wreck()\n    return vec3{ .x = 1 }\n}\n\n"
    "with :: function(&a bag, &mutable h holder) int {\n    return a.with(&mutable h)\n}\n\n"
    "later :: function(&mutable h holder, &a bag) int {\n    _ = h.wreck()\n    return a.items[1] * 10 + a.count\n}\n\n"
    "after :: function(&a bag, i int) int {\n    return a.items[1] * 10 + a.count + i\n}\n\n"
    "taken :: function(a bag, i int) int {\n    return a.items[1] * 10 + a.count + i\n}\n\n"
    "list :: function(&a []int, i int) int {\n    return a[1] * 10 + a.length() + i\n}\n\n"
    "list_with :: function(&a []int, &mutable h holder) int {\n    _ = h.wreck()\n    return a[1] * 10 + a.length()\n}\n\n"
    "grid_with :: function(&a [2]int, &mutable h holder) int {\n    _ = h.wreck()\n    return a[1]\n}\n\n"
    "total :: function(&values span[int], i int) int {\n    sum := i\n    for value in values {\n        sum += value\n    }\n    return sum\n}\n\n"
    "total_with :: function(&values span[int], &mutable h holder) int {\n    _ = h.wreck()\n    return total(values, 0)\n}\n\n"
    "look :: function(&r reader, i int) int {\n    return r.at(i)\n}\n\n"
    "read :: function(r reader, i int) int {\n    return r.at(i)\n}\n\n"
    "count_with :: function(&n int, &mutable h holder) int {\n    _ = h.wreck()\n    return n\n}\n\n"
    "copied :: function(&a bag) bag {\n    return a\n}\n\n"
    "main :: function() int {\n    return 0\n}\n\n";

// The forms of a value a path gives, each equal to `bag{}` until the holder is written.
static const form_t FORMS[] = {
    {"paren", "($R.b)"},
    {"twice", "(($R.b))"},
    {"root", "($R).b"},
    {"conversion", "bag($R.s)"},
    {"conversion paren", "(bag($R.s))"},
    {"conversion of paren", "bag(($R.s))"},
    {"must", "must($R.m, \"held\")"},
    {"must bare", "must($R.m)"},
    {"try", "(try $R.m)"},
    {"ternary", "(if $R.yes then $R.b else bag{})"},
    {"fallback", "($R.m ?? bag{})"},
    {"call", "copied($R.b)"},
    {"element", "($R.list[0])"},
    {"element root", "($R.list)[0]"},
    {"element deep", "($R).list[0]"},
};

static const form_use_t USES[] = {
    {"method", "return $V.at(wreck(&mutable $R))", 22},
    {"method with", "return $V.with(&mutable $R)", 22},
    {"argument", "return after($V, wreck(&mutable $R))", 22},
    {"argument with", "return with($V, &mutable $R)", 22},
    {"argument later", "return later(&mutable $R, $V)", 22},
    {"mutable receiver", "return $R.mixed($V)", 22},
    {"value", "return taken($V, wreck(&mutable $R))", 22},
    {"field argument", "return list($V.items, wreck(&mutable $R))", 22},
    {"field with", "return list_with($V.items, &mutable $R)", 22},
    {"grid with", "return grid_with($V.grid, &mutable $R)", 2},
    {"span", "return total($V.items, wreck(&mutable $R))", 3},
    {"span with", "return total_with($V.items, &mutable $R)", 3},
    {"span part", "return total($V.items[0 ..< 2], wreck(&mutable $R))", 3},
    {"span part with", "return total_with($V.items[0 ..< 2], &mutable $R)", 3},
    {"grid span with", "return total_with($V.grid, &mutable $R)", 3},
    {"grid part with", "return total_with($V.grid[0 ..< 2], &mutable $R)", 3},
    {"scalar with", "return count_with($V.count, &mutable $R)", 2},
    {"element with", "return count_with($V.items[1], &mutable $R)", 2},
    {"contains", "return (if $V.items.contains(2 + wreck(&mutable $R)) then 1 else 0)", 1},
    {"index of", "return ($V.items.index_of(2 + wreck(&mutable $R)) ?? 9)", 1},
    {"grid contains", "return (if $V.grid.contains(2 + wreck(&mutable $R)) then 1 else 0)", 1},
    {"index", "return $V.items[1 + wreck(&mutable $R)]", 2},
    {"grid index", "return $V.grid[1 + wreck(&mutable $R)]", 2},
    {"slice", "return $V.items[wreck(&mutable $R) ..< 2][1]", 2},
    {"byte", "return int($V.name.byte(wreck(&mutable $R)))", 97},
    {"find", "return ($V.name.find(word(&mutable $R, \"ab\")) ?? 9)", 0},
    {"split", "return $V.name.split(word(&mutable $R, \"ab\")).length()", 2},
    {"concatenation", "return ($V.name + word(&mutable $R, \"ab\")).length()", 4},
    {"key", "return ($V.table[word(&mutable $R, \"b\")] ?? 9)", 2},
    {"map contains", "return (if $V.table.contains(word(&mutable $R, \"b\")) then 1 else 0)", 1},
    {"sum", "return ($V.count + wreck(&mutable $R))", 2},
    {"equal", "return (if $V == fresh(&mutable $R) then 1 else 0)", 1},
    {"vector", "return int(($V.dir + turned(&mutable $R)).x)", 2},
    {"dot", "return int(max($V.dir, turned(&mutable $R)).x)", 1},
    {"interface", "return read($V, wreck(&mutable $R))", 22},
    {"interface reference", "return look(reader($V), wreck(&mutable $R))", 22},
    {"interface with", "return reader($V).at(wreck(&mutable $R))", 22},
    {"text", "return \"{$V.count}{word(&mutable $R, \"ab\")}\".length()", 3},
    {"literal", "return bag{ .items = $V.items, .count = wreck(&mutable $R) }.items[1]", 2},
    {"for", "sum := 0\n    for x in $V.items {\n        sum += x * 10 + wreck(&mutable $R)\n    }\n    return sum", 30},
    {"for grid", "sum := 0\n    for x in $V.grid {\n        sum += x * 10 + wreck(&mutable $R)\n    }\n    return sum", 30},
    {"for map", "sum := 0\n    for _, n in $V.table {\n        sum += n * 10 + wreck(&mutable $R)\n    }\n    return sum", 30},
    {"for text", "sum := 0\n    for c in $V.name {\n        sum += 1 + wreck(&mutable $R)\n    }\n    return sum", 2},
    {"match", "return match $V.kind {\n        .dot(n) => wreck(&mutable $R) + n\n        .nothing => 9\n    }", 2},
    {"is", "if $V.kind is .dot(n) {\n        return wreck(&mutable $R) + n\n    }\n    return 9", 2},
    {"declared", "one := $V\n    return wreck(&mutable $R) + one.at(0)", 22},
};

static const form_t OPTIONAL_FORMS[] = {
    {"paren", "($R.m)"},
    {"root", "($R).m"},
    {"twice", "(($R.m))"},
};

static const form_use_t OPTIONAL_USES[] = {
    {"step", "return ($V?.at(wreck(&mutable $R)) ?? 9)", 22},
    {"step with", "return ($V?.with(&mutable $R) ?? 9)", 22},
    {"step field with", "return count_with($V?.count ?? 9, &mutable $R)", 2},
    {"if", "if one := $V {\n        return wreck(&mutable $R) + one.at(0)\n    }\n    return 9", 22},
    {"guard", "one := $V else {\n        return 9\n    }\n    return wreck(&mutable $R) + one.at(0)", 22},
    {"must", "return must($V).at(wreck(&mutable $R))", 22},
    {"try", "return (try $V).at(wreck(&mutable $R))", 22},
    {"fallback", "return ($V ?? bag{}).at(wreck(&mutable $R))", 22},
    {"step items", "return (if $V?.items?.contains(2 + wreck(&mutable $R)) ?? false then 1 else 0)", 1},
};

// `text` with its marks replaced, after what `program` holds.
static bool _written(core::string_builder_t *program, const char *text, const char *lines, const char *form, const char *path)
{
    bool kept = true;
    for (const char *at = text; *at != 0 && kept; at++)
    {
        const char *mark = *at == '$' ? (at[1] == 'L' ? lines : at[1] == 'V' ? form : path) : nullptr;
        kept = mark != nullptr ? _written(program, mark, lines, form, path) : core::append(program, {.data = at, .length = 1});
        at += mark != nullptr ? 1 : 0;
    }
    return kept;
}

static void _run_form(test::context_t *context, const form_t &form, const form_use_t &use, uint32_t root)
{
    core::string_builder_t program = {.bytes = {.allocator = nullptr}};
    bool kept = core::append(&program, core::text(VALUE_HEAD)) && _written(&program, ROOTS[root].text, use.text, form.text, PATHS[root]) && core::append(&program, {.data = "", .length = 1});
    PYCO_SCRIPT_REQUIRE(context, kept);
    char name[160];
    snprintf(name, sizeof name, "%s, %s, of %s", form.name, use.name, ROOTS[root].name);
    runs_to(context, name, program.bytes.data, use.gives, bytecode::trap_t::none);
    core::destroy(&program.bytes);
}

void a_value_is_what_it_was_where_it_is_written(test::context_t *context)
{
    // Each form by each use, its holder under one root the seed draws, and a path in parentheses under every root.
    test::random_t random = {.state = test::seed(context)};
    for (const form_use_t &use : USES)
    {
        for (const form_t &form : FORMS)
        {
            const uint32_t drawn = test::below(&random, PYCO_SCRIPT_COUNT_OF(ROOTS));
            for (uint32_t root = 0; root < PYCO_SCRIPT_COUNT_OF(ROOTS); root++)
            {
                if (root == drawn || &form == &FORMS[0])
                {
                    _run_form(context, form, use, root);
                }
            }
        }
    }
    for (const form_use_t &use : OPTIONAL_USES)
    {
        for (const form_t &form : OPTIONAL_FORMS)
        {
            _run_form(context, form, use, test::below(&random, PYCO_SCRIPT_COUNT_OF(ROOTS)));
        }
    }
}

static const char CELL_HEAD[] =
    "cell :: struct {\n    v int = 2,\n    l []int = [1, 2],\n    m ?bag = bag{},\n    t [string: int] = [\"k\": 2],\n    s string = \"ab\",\n    p vec3 = vec3{ .x = 2 },\n}\n\n"
    "bag :: struct {\n    n int = 2,\n}\n\n"
    "bag.at :: function(i int) int {\n    return this.n + i\n}\n\n"
    "bag.add :: mutable function(i int) int {\n    this.n += i\n    return this.n\n}\n\n"
    "cell.at :: function(i int) int {\n    return this.v + i\n}\n\n"
    "cell.add :: mutable function(i int) int {\n    this.v += i\n    return this.v\n}\n\n"
    "wipe :: function(&mutable s $H) int {\n    for index in 0 ..< s.length() {\n        s[index] = cell{ .v = 7, .l = [7, 7, 7], .m = bag{ .n = 7 }, .t = [\"k\": 7], .s = \"qqqq\", .p = vec3{ .x = 7 } }\n    }\n    return 0\n}\n\n"
    "read :: function(&c cell, i int) int {\n    return c.v + i\n}\n\n"
    "number :: function(&n int, i int) int {\n    return n + i\n}\n\n"
    "taken :: function(c cell, i int) int {\n    return c.v + i\n}\n\n"
    "put :: function(&mutable c cell, i int) int {\n    c.v += i\n    return c.v\n}\n\n"
    "sum :: function(&l span[int]) int {\n    n := 0\n    for one in l {\n        n += one\n    }\n    return n\n}\n\n"
    "first :: function[T](&l []T, i int) T {\n    return l[1 + i]\n}\n\n"
    "part :: function(&l span[cell]) int {\n    n := 0\n    for one in l {\n        n += one.v\n    }\n    return n\n}\n\n"
    "main :: function() int {\n    return 0\n}\n\n"
    "f :: function(_n int) int {\n    xs := [cell{}, cell{}, cell{}]\n    return step(&mutable xs)\n}\n\n"
    "step :: function(&mutable s $H) int {\n    $L\n}\n";

// An element whose place is taken, found after its index, or one its index reaches past: what an array and a span give.
static const form_use_t PLACE_USES[] = {
    {"method", "return s[1 + wipe(&mutable s)].at(0)", 7},
    {"mutable method", "return s[1 + wipe(&mutable s)].add(1)", 8},
    {"list length", "return s[1 + wipe(&mutable s)].l.length()", 3},
    {"list contains", "return if s[1 + wipe(&mutable s)].l.contains(7) then 1 else 0", 1},
    {"list push", "s[1 + wipe(&mutable s)].l.push(4)\n    return s[1].l.length()", 4},
    {"map contains", "return if s[1 + wipe(&mutable s)].t.contains(\"k\") then 1 else 0", 1},
    {"step write", "return s[1 + wipe(&mutable s)].m?.add(1) ?? 9", 8},
    {"reference", "return read(s[1 + wipe(&mutable s)], 0)", 7},
    {"scalar reference", "return number(s[1 + wipe(&mutable s)].v, 0)", 7},
    {"span reference", "return sum(s[1 + wipe(&mutable s)].l)", 21},
    {"span part", "return sum(s[1 + wipe(&mutable s)].l[0 ..< 2])", 14},
    {"mutable reference", "return put(&mutable s[1 + wipe(&mutable s)], 1)", 8},
    {"target", "s[1 + wipe(&mutable s)] = cell{ .v = 5 }\n    return s[1].v", 5},
    {"field target", "s[1 + wipe(&mutable s)].v = 5\n    return s[1].v + s[1].l.length()", 8},
    {"compound", "s[1 + wipe(&mutable s)].v += 5\n    return s[1].v", 12},
    {"increment", "s[1 + wipe(&mutable s)].v++\n    return s[1].v", 8},
    {"map target", "s[1 + wipe(&mutable s)].t[\"k\"] = 3\n    return s[1].t[\"k\"] ?? 9", 3},
    {"reference loop", "n := 0\n    for &one in s[1 + wipe(&mutable s)].l {\n        n += one\n    }\n    return n", 21},
    {"mutable loop", "for &mutable one in s[1 + wipe(&mutable s)].l {\n        one += 1\n    }\n    return s[1].l[0]", 8},
    {"reference binding", "if &one := s[1 + wipe(&mutable s)].t[\"k\"] {\n        return one\n    }\n    return 9", 7},
    {"inner index", "return s[1].l[1 + wipe(&mutable s)]", 2},
    {"part bounds", "return part(s[wipe(&mutable s) ..< 2])", 14},
    {"operand", "return s[1].v + wipe(&mutable s)", 2},
    {"other", "other := [cell{}]\n    return s[1 + wipe(&mutable other)].v", 2},
    {"read index", "return s[s[0].v - 1].v", 2},
};

void a_span_gives_what_its_array_gives(test::context_t *context)
{
    // Every use of an element whose index writes the array that a span takes too (AQ635): the same on both. The reads,
    // which a span would give as they are after the write, are E0511 there.
    static const char *const HOLDS[] = {"[]cell", "span[cell]"};
    for (const form_use_t &use : PLACE_USES)
    {
        for (const char *holds : HOLDS)
        {
            core::string_builder_t program = {.bytes = {.allocator = nullptr}};
            bool kept = _written(&program, CELL_HEAD, use.text, nullptr, holds) && core::append(&program, {.data = "", .length = 1});
            PYCO_SCRIPT_REQUIRE(context, kept);
            char name[96];
            snprintf(name, sizeof name, "%s, of `%s`", use.name, holds);
            runs_to(context, name, program.bytes.data, use.gives, bytecode::trap_t::none);
            core::destroy(&program.bytes);
        }
    }
}

void an_elements_place_is_found_last(test::context_t *context)
{
    // 11 "Element arguments": a receiver or an argument behind an index is found after every other argument, whether it
    // is read or written, so a call among them may write the field beside it (AQ633), and its trap comes before the
    // index's. A step's result, `xs[0]?.h`, is a value and no such place (AQ634).
    struct row_t
    {
        const char *name;
        const char *body;
        uint32_t gives;
        bytecode::trap_t trap;
    };
    static const char HEAD[] = "unit :: struct {\n    m [int: int] = [1: 10, 2: 20],\n    l []int = [1, 2],\n    o ?[]int = [3, 4],\n    n int = 1,\n}\n\n"
                               "key :: function(&mutable n int) int {\n    n += 5\n    return 1\n}\n\n"
                               "length :: function(&l ?[]int) int {\n    return l?.length() ?? 9\n}\n\n"
                               "cleared :: function(&l ?[]int, &mutable from []?unit) int {\n    from[0] = none\n    return l?.length() ?? 9\n}\n\n"
                               "number :: function(&n ?int) int {\n    return n ?? 99\n}\n\n"
                               "main :: function() int {\n    return 0\n}\n\n";
    using bytecode::trap_t;
    static const row_t ROWS[] = {
        {"contains, its key's call beside it", "return if xs[1].m.contains(key(&mutable xs[1].n)) then xs[1].n else 0", 6, trap_t::none},
        {"remove, its key's call beside it", "return (xs[1].m.remove(key(&mutable xs[1].n)) ?? 9) + xs[1].n + xs[1].m.length()", 17, trap_t::none},
        {"an array's contains", "return if xs[1].l.contains(key(&mutable xs[1].n)) then xs[1].n else 0", 6, trap_t::none},
        {"an array's push", "xs[1].l.push(key(&mutable xs[1].n))\n    return xs[1].l.length() * 10 + xs[1].n", 36, trap_t::none},
        {"contains, a key that traps", "z := 0\n    return if xs[9].m.contains(1 / z) then 1 else 0", 0, trap_t::division_by_zero},
        {"remove, a key that traps", "z := 0\n    return xs[9].m.remove(1 / z) ?? 9", 0, trap_t::division_by_zero},
        {"push, a value that traps", "z := 0\n    xs[9].l.push(1 / z)\n    return 0", 0, trap_t::division_by_zero},
        {"contains, past the end", "return if xs[9].m.contains(1) then 1 else 0", 0, trap_t::index_out_of_bounds},
        {"a step's field by reference", "ys := []?unit{}\n    ys.push(xs[0])\n    ys.push(none)\n    return length(ys[0]?.o) * 10 + length(ys[1]?.o)", 29, trap_t::none},
        {"a step beside its optional's write", "ys := []?unit{}\n    ys.push(xs[0])\n    return cleared(ys[0]?.o, &mutable ys)", 2, trap_t::none},
        {"a step's scalar by reference", "ys := []?unit{}\n    ys.push(xs[0])\n    ys.push(none)\n    return number(ys[0]?.n) * 100 + number(ys[1]?.n)", 199, trap_t::none},
    };
    for (const row_t &row : ROWS)
    {
        char text[2048];
        int length = snprintf(text, sizeof text, "%sf :: function(_n int) int {\n    xs := [unit{}, unit{}]\n    %s\n}\n", HEAD, row.body);
        PYCO_SCRIPT_REQUIRE(context, length > 0 && static_cast<size_t>(length) < sizeof text);
        runs_to(context, row.name, text, row.gives, row.trap);
    }
}

void a_container_lives_while_an_element_of_it_is_lent(test::context_t *context)
{
    // A container whose last use lends an element or a span of it to a call that gives a container of its type: its
    // frame slot is its own until the call has read what it was lent (AQ641). Each program has one slot of the type
    // free, so what the call gives would take it.
    struct program_t
    {
        const char *name;
        const char *body; // f's
        uint32_t result;
    };
    static const char HEAD[] = "row :: struct { n int = 0, s string = \"s\", l []int = [1] }\n\nheld :: struct { rows []row }\n\nlent :: function(&one row) []row { return [row { .n = 7 }, one] }\n\n"
                               "written :: function(&mutable one row) []row {\n    one.n += 1\n    return [row { .n = 7 }, one]\n}\n\nboth :: function(&one row, &two row) []row { return [one, two] }\n\n"
                               "row.all :: function() []row { return [row { .n = 7 }, this] }\n\nrow.raised :: mutable function() []row {\n    this.n += 1\n    return [row { .n = 7 }, this]\n}\n\n"
                               "row.nested :: function() [][]row { return [[row { .n = 7 }], [this]] }\n\nrow.kept :: function() held { return held { .rows = [row { .n = 7 }, this] } }\n\n"
                               "row.pair :: function() [2]row {\n    two := [2]row{}\n    two[1] = this\n    return two\n}\n\nrow.keyed :: function() [string: row] { return [\"a\": row { .n = 7 }, \"b\": this] }\n\n"
                               "row.again :: function() row { return row { .n = this.n } }\n\nmaybe :: function() ?row { return row { .n = 2 } }\n\n"
                               "beside :: function(&one []int) [][]int { return [[7], one] }\n\nwords :: function(&one string) []string { return [\"zzz\", one] }\n\n"
                               "doubled :: function(&values span[int]) []int {\n    out := []int{}\n    for value in values {\n        out.push(value * 2)\n    }\n    return out\n}\n\n"
                               "tripled :: function(&mutable values span[int]) []int {\n    out := []int{}\n    for &mutable value in values {\n        value *= 3\n        out.push(value)\n    }\n    return out\n}\n\n"
                               "main :: function() int {\n    return 0\n}\n\n";
    static const program_t PROGRAMS[] = {
        {"an array's element by `&`", "xs := [row { .n = 1 }, row { .n = 2 }]\n    ys := lent(xs[1])\n    return ys[1].n * 10 + ys.length()", 22},
        {"by `&mutable`", "xs := [row { .n = 1 }, row { .n = 2 }]\n    ys := written(&mutable xs[1])\n    return ys[1].n * 10 + ys.length()", 32},
        {"two elements", "xs := [row { .n = 1 }, row { .n = 2 }]\n    ys := both(xs[0], xs[1])\n    return ys[0].n * 10 + ys[1].n", 12},
        {"a method that reads", "xs := [row { .n = 1 }, row { .n = 2 }]\n    ys := xs[1].all()\n    return ys[1].n * 10 + ys.length()", 22},
        {"a method that writes", "xs := [row { .n = 1 }, row { .n = 2 }]\n    ys := xs[1].raised()\n    return ys[1].n * 10 + ys.length()", 32},
        {"an array's array's element", "xs := [[row { .n = 1 }], [row { .n = 2 }]]\n    ys := xs[1][0].nested()\n    return ys[1][0].n * 10 + ys.length()", 22},
        {"an element of a field", "xs := held { .rows = [row { .n = 1 }, row { .n = 2 }] }\n    ys := xs.rows[1].kept()\n    return ys.rows[1].n * 10 + ys.rows.length()", 22},
        {"a fixed array's element", "xs := [2]row{}\n    xs[1].n = 2\n    ys := xs[1].pair()\n    return ys[1].n * 10 + ys.length()", 22},
        {"an array's element that is an array", "xs := [[1], [2, 3]]\n    ys := beside(xs[1])\n    return ys[1][1] * 10 + ys.length()", 32},
        {"a string's element", "xs := [\"a\", \"bc\"]\n    ys := words(xs[1])\n    return ys[1].length() * 10 + ys.length()", 22},
        {"a string's element split", "xs := [\"a\", \"b,c\"]\n    ys := xs[1].split(\",\")\n    return ys[1].length() * 10 + ys.length()", 12},
        {"a map's value bound", "xs := [\"a\": row { .n = 1 }, \"b\": row { .n = 2 }]\n    ys := [string: row]{}\n    if &v := xs[\"b\"] {\n        ys = v.keyed()\n    }\n    return (ys[\"b\"]?.n ?? 9) * 10 + ys.length()", 22},
        {"a step on an optional", "o := maybe()\n    p := o?.again() ?? row {}\n    return p.n", 2},
        {"a span of an array", "xs := [1, 2, 3]\n    ys := doubled(xs)\n    return ys[2] * 10 + ys.length()", 63},
        {"a span written", "xs := [1, 2, 3]\n    ys := tripled(&mutable xs)\n    return ys[2] * 10 + ys.length()", 93},
        {"a part of a span", "xs := [1, 2, 3]\n    ys := doubled(xs[1 ..< 3])\n    return ys[1] * 10 + ys.length()", 62},
        {"a loop's element", "xs := [row { .n = 1 }, row { .n = 2 }]\n    ys := []row{}\n    for &x in xs {\n        ys = x.all()\n    }\n    return ys[1].n * 10 + ys.length()", 22},
        {"in a loop's body", "sum := 0\n    for i in 0 ..< 3 {\n        xs := [row { .n = 1 }, row { .n = i }]\n        ys := xs[1].all()\n        sum += ys[1].n * 10 + ys.length()\n    }\n    return sum", 36}
    };
    for (const program_t &program : PROGRAMS)
    {
        static char text[4096];
        int length = snprintf(text, sizeof text, "%sf :: function(_n int) int {\n    %s\n}\n", HEAD, program.body);
        PYCO_SCRIPT_REQUIRE(context, length > 0 && static_cast<size_t>(length) < sizeof text);
        runs_to(context, program.name, text, program.result, bytecode::trap_t::none);
    }
}
