// tests/semantic/type_definition_tests.cpp - aliases and distinct types in the checker (plans/005-data 02, R4, R4a,
// R5, R8): an alias as its target's handle and the name the source wrote, E1601's cycles, E1602, a method through an
// alias, a distinct type's operators, conversions and own operations, what it takes a conversion for, a distinct
// struct, and the warnings and public faces of both. The examples of 16 are the spec suite's; these hold what no
// example shows, each diagnostic at its place.

#include "cases.h"
#include "programs.h"

#include <stdio.h>

using namespace pyco_script;

static program_case_t _one(const char *name, const char *text, const char *listing)
{
    return {.name = name, .files = {{"main.pyco", text}}, .count = 1, .listing = listing};
}

void aliases_are_their_targets(test::context_t *context)
{
    // R5: an alias is its target's handle, followed through aliases, named as a type is; a cycle is E1601 at its
    // first definition in path and source order, each other member labelled, through a distinct type too; a method
    // through an alias is E0611 with its target named; a parameter's type, a method's too, is written as the source
    // wrote it (E0506's label); an alias or a distinct type nothing uses is W0203 (R8); one in a body is E0212 alone.
    const program_case_t PROGRAMS[] = {
        _one("an alias is its target", "tile_index :: int\n\nnext :: function(at tile_index) int {\n    return at + 1\n}\n\nmain :: function() int {\n    return next(tile_index(3)) + next(4)\n}\n", ""),
        _one("an alias of an alias", "a :: b\nb :: int\n\nmain :: function() a {\n    return 1\n}\n", ""),
        _one("named as types", "A :: B\nB :: int\n\nmain :: function() A {\n    return 1\n}\n", "E0207 main.pyco:1 `A`\nE0207 main.pyco:2 `B`\n"),
        // AQ571: `[K: V]` alone is a map type when its sides name types, and a map's literal when one names a value.
        _one("an alias of a map", "pairs :: [string: int]\n\ntotal :: function(given pairs) int {\n    return given[\"a\"] ?? 0\n}\n\nmain :: function() int {\n    return total([\"a\": 3]) + total(pairs{})\n}\n", ""),
        _one("an alias of a map of names defined after it", "pairs :: [key_type: value_type]\nkey_type :: int\nvalue_type :: maybe\nmaybe :: ?int\n\nmain :: function() int {\n    return pairs{}.length()\n}\n", ""),
        _one("an alias of a map of maps", "deep :: [string: [int: []string]]\n\nmain :: function() int {\n    return deep{}.length()\n}\n", ""),
        _one("an alias of a map of an instance", "stack[T] :: struct { items []T }\nheld :: [string: stack[int]]\nkept :: [string: stack[held]]\n\nmain :: function() int {\n    return held{}.length() + kept{}.length()\n}\n", ""),
        _one("an alias of a map of results", "level :: enum { low }\nproblem :: enum { bad }\nmade :: [string: level or problem]\n\nmain :: function() int {\n    return made{}.length()\n}\n", ""),
        _one("an alias of a map or an error", "problem :: enum { bad }\nmade :: [string: int] or problem\n\nmake :: function() made {\n    return [\"a\": 1]\n}\n\nmain :: function() int {\n    if held := make() {\n        return held.length()\n    }\n    return 0\n}\n", ""),
        _one("a map's literal of two constants", "SIZE :: 3\nLOOKUP :: [SIZE: LATER]\nLATER :: 5\n\nmain :: function() int {\n    return LOOKUP[3] ?? 0\n}\n", ""),
        _one("a map of a value and a type", "SIZE :: 3\nLOOKUP :: [SIZE: int]\n\nmain :: function() int {\n    return SIZE\n}\n", "E0607 main.pyco:2 `int`\n"),
        _one("an alias of a map of an unknown type", "pairs :: [string: missing]\n\nmain :: function() int {\n    return 1\n}\n", "E0315 main.pyco:1 `missing`\n"),
        _one("a map's literal of unknown names", "LOOKUP :: [missing: other]\n\nmain :: function() int {\n    return 1\n}\n", "E0202 main.pyco:1 `missing`\nE0202 main.pyco:1 `other`\n"),
        _one("maps' aliases that name each other", "first :: [string: second]\nsecond :: [string: first]\n\nmain :: function() int {\n    return 1\n}\n", "E1601 main.pyco:1 `first`\n  label main.pyco:2 `second` in the cycle\n"),
        _one("a map's alias in a body", "main :: function() int {\n    pairs :: [string: int]\n    return pairs{}.length()\n}\n", "E0212 main.pyco:2 `pairs`\n"),
        _one("an alias of a struct", "point :: struct { x int }\npt :: point\n\nmain :: function() int {\n    return pt { .x = 2 }.x + pt{}.x\n}\n", ""),
        _one("a cycle", "first_type :: second_type\nsecond_type :: first_type\n\nmain :: function() int {\n    return 1\n}\n",
             "E1601 main.pyco:1 `first_type`\n  label main.pyco:2 `second_type` in the cycle\n"),
        // Entered at its later member, through `outer`: reported at its first in source order still.
        _one("a cycle met from its later member", "outer :: second_type\nfirst_type :: second_type\nsecond_type :: first_type\n\nmain :: function() outer {\n    return 1\n}\n",
             "E1601 main.pyco:2 `first_type`\n  label main.pyco:3 `second_type` in the cycle\n"),
        _one("a cycle through a distinct type", "a :: distinct b\nb :: a\n\nmain :: function() int {\n    return 1\n}\n", "E1601 main.pyco:1 `a`\n  label main.pyco:2 `b` in the cycle\n"),
        _one("distinct before a constant", "LIMIT :: 3\nhalf :: distinct LIMIT\n\nmain :: function() int {\n    return LIMIT\n}\n", "E1602 main.pyco:2 `LIMIT`\n"),
        // AQ100: a call, and a qualified name of a constant, are values too; a qualified name of a type is a type.
        _one("distinct before a call", "make :: function() int {\n    return 1\n}\n\ncount :: distinct make()\n\nmain :: function() int {\n    return make()\n}\n", "E1602 main.pyco:5 `make()`\n"),
        {.name = "distinct before a qualified constant", .files = {{"main.pyco", "import shapes\n\ncount :: distinct shapes.LIMIT\nsize :: distinct shapes.width\n\nmain :: function() int {\n    return shapes.LIMIT + int(size(2))\n}\n"},
                                                                   {"shapes.pyco", "export LIMIT :: 3\nexport width :: int\n"}},
         .count = 2, .listing = "E1602 main.pyco:3 `shapes.LIMIT`\n"},
        _one("a method through an alias", "point :: struct { x int }\npt :: point\n\npt.get :: function() int {\n    return this.x\n}\n\nmain :: function() int {\n    return pt{}.x\n}\n",
             "E0611 main.pyco:4 `pt`\n  note `pt` is another name of `point`: a method is defined on the type itself\n"),
        _one("a parameter's type as written", "tile_index :: int\n\nnext :: function(at tile_index) int {\n    return at\n}\n\nmain :: function() int {\n    return next(true)\n}\n",
             "E0506 main.pyco:8 `true`\n  label main.pyco:3 `at` this parameter takes `tile_index`\n"),
        _one("a method's parameter's type as written", "tile_index :: int\npoint :: struct { x int }\n\npoint.moved :: function(amount tile_index) int {\n    return this.x + amount\n}\n\nmain :: function() int {\n    return point{}.moved(true)\n}\n",
             "E0506 main.pyco:9 `true`\n  label main.pyco:4 `amount` this parameter takes `tile_index`\n"),
        _one("unused", "unused :: int\nnothing :: distinct float\n\nmain :: function() int {\n    return 1\n}\n", "W0203 main.pyco:1 `unused`\nW0203 main.pyco:2 `nothing`\n"),
        _one("in a body", "main :: function() int {\n    small :: int8\n    return 1\n}\n", "E0212 main.pyco:2 `small`\n"),
        _one("an exported alias of a private type", "point :: struct { x int }\nexport pt :: point\n\nmain :: function() int {\n    return 1\n}\n", "E1709 main.pyco:2 `point`\n"),
        _one("a private distinct type in a public face", "meters :: distinct float\n\nexport far :: function(d meters) float {\n    return float(d)\n}\n\nmain :: function() int {\n    return 1\n}\n",
             "E1709 main.pyco:3 `meters`\n"),
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), "main", __FILE__, __LINE__);
}

void distinct_types_are_their_own(test::context_t *context)
{
    // R4: a distinct type's operators between two of it, an untyped constant adapting, E0301 beside its base;
    // conversions to and from its base alone, E0310 with its note otherwise, a distinct of a distinct's own base, the
    // deliberate conversions alike; `T{}` and constants through the representation; a distinct struct's base's fields
    // and its own methods alone. R4a: its own built-in functions, and a conversion where a rule names a type or a
    // family: E0401, E0409, E0301 for a count, E0506 for a parameter.
    const program_case_t PROGRAMS[] = {
        // R30: a constant given to a distinct type takes its base's type, never converted through it: 03's error at the
        // constant when the base can't hold it, E0310 with its note when the base takes none of its kind; the
        // deliberate conversions alike. On 035352c `small(2.5)`, `wide(2.5)` and `paint(1)` compiled, converted
        // through the base, and `small(300)` was E0304 at the whole conversion.
        _one("a constant the base can't hold (R30)", "small :: distinct int8\nwide :: distinct uint64\n\nmain :: function() (small, small, wide) {\n    return small(300), small(2.5), wide(2.5)\n}\n",
             "E0304 main.pyco:5 `300`\nE0305 main.pyco:5 `2.5`\nE0305 main.pyco:5 `2.5`\n"),
        _one("a constant of a kind the base takes none of (R30)", "color :: enum { red, green }\npaint :: distinct color\n\nmain :: function() paint {\n    return paint(1)\n}\n",
             "E0310 main.pyco:5 `paint(1)`\n  note `paint` converts to and from `color` alone: convert through it\n"),
        _one("the deliberate conversions to a distinct type (R30)",
             "small :: distinct int8\n\nmain :: function() (?small, small, small, small) {\n    return checked_convert[small](2.5), saturating_convert[small](300), wrapping_convert[small](300), bit_cast[small](1.5)\n}\n",
             "E0305 main.pyco:4 `2.5`\nE0304 main.pyco:4 `300`\nE0304 main.pyco:4 `300`\nE0305 main.pyco:4 `1.5`\n"),
        // A typed declaration (E0205) and a typed definition (E0211) give their constant to the distinct type alike.
        _one("a typed declaration's constant (R30)", "small :: distinct int8\n\nmain :: function() small {\n    count: small = 300\n    return count\n}\n",
             "E0205 main.pyco:4 `count: small`\nE0304 main.pyco:4 `300`\n"),
        _one("a typed definition's constant (R30)", "small :: distinct int8\nLIMIT :: small = 300\n\nmain :: function() small {\n    return LIMIT\n}\n",
             "E0211 main.pyco:2 `small = 300`\nE0304 main.pyco:2 `300`\n"),
        _one("operators", "meters :: distinct float\n\nmain :: function() float {\n    d := meters(2.0)\n    e := d + d * 2.0 - meters(1.0)\n    e += meters(0.5)\n    e++\n    return float(-e)\n}\n", ""),
        _one("beside its base", "meters :: distinct float\n\nmain :: function() float {\n    d := meters(2.0)\n    x := 1.0\n    return float(d + x)\n}\n",
             "E0301 main.pyco:6 `d + x`\n  label main.pyco:6 `d` this is `meters`\n  label main.pyco:6 `x` this is `float`\n"),
        _one("converted to another type", "meters :: distinct float\n\nmain :: function() int {\n    d := meters(2.0)\n    return int(d)\n}\n",
             "E0310 main.pyco:5 `int(d)`\n  note `meters` converts to and from `float` alone: convert through it\n"),
        _one("a distinct of a distinct", "meters :: distinct float\nsteps :: distinct meters\n\nmain :: function() float {\n    s := steps(meters(1.0))\n    return float(meters(s)) + float(s)\n}\n",
             "E0310 main.pyco:6 `float(s)`\n  note `steps` converts to and from `meters` alone: convert through it\n"),
        // To its base, as `int(t)` would; to another type, as `int8(t)` would not.
        _one("a deliberate conversion", "tile :: distinct int\n\nmain :: function() int {\n    t := tile(3)\n    return saturating_convert[int](t) + int(saturating_convert[int8](t))\n}\n",
             "E0310 main.pyco:5 `saturating_convert[int8](t)`\n  note `tile` converts to and from `int` alone: convert through it\n"),
        _one("defaults and constants", "meters :: distinct float\nLIMIT :: meters(3.0)\n\nmain :: function() float {\n    return float(LIMIT + meters{} + meters.MAXIMUM * 0.0)\n}\n", ""),
        _one("a distinct struct", "point :: struct { x int }\n\npoint.get :: function() int {\n    return this.x\n}\n\npose :: distinct point\n\npose.twice :: function() int {\n    return this.x * 2\n}\n\nmain :: function() int {\n    p := pose { .x = 2 }\n    return p.twice() + p.x + point(p).get()\n}\n",
             ""),
        // AQ99: an alias of a struct is its target, its conversion from a distinct struct over it too.
        _one("an alias of a struct converting a distinct struct", "point :: struct { x int, y int }\nspot :: point\npose :: distinct point\n\nmain :: function() int {\n    q := pose { .x = 3 }\n    r := pose(spot { .y = 4 })\n    return spot(q).x + point(r).y\n}\n", ""),
        _one("a distinct struct's base's method", "point :: struct { x int }\n\npoint.get :: function() int {\n    return this.x\n}\n\npose :: distinct point\n\nmain :: function() int {\n    return pose{}.get()\n}\n",
             "E0604 main.pyco:10 `get`\n  note the nearest field is `x`\n"),
        _one("its own built-in functions", "tile :: distinct int\n\nmain :: function() int {\n    t := tile(3)\n    u := min(t, tile(5)) + max(t, 1) + abs(t) + clamp(t, 0, 9) + wrapping_add(t, t) + saturating_sub(t, 1) + rotate_left(t, 2) + rotate_right(t, t)\n    return int(u)\n}\n",
             ""),
        _one("logic beside a bool", "flag :: distinct bool\n\nmain :: function() int {\n    f := flag(true)\n    b := true\n    return int(bool(f || b))\n}\n",
             "E0301 main.pyco:6 `f || b`\n  label main.pyco:6 `f` this is `flag`\n  label main.pyco:6 `b` this is `bool`\n"),
        _one("a condition", "flag :: distinct bool\n\nmain :: function() int {\n    f := flag(true)\n    if f {\n        return 1\n    }\n    return int(bool(f && f))\n}\n", "E0401 main.pyco:5 `f`\n"),
        _one("a range", "tile :: distinct int\n\nmain :: function() int {\n    total := 0\n    for index in 0 ..< tile(3) {\n        total += index\n    }\n    for index in tile(0) ..< 3 {\n        total += index\n    }\n    return total\n}\n",
             "E0409 main.pyco:5 `0 ..< tile(3)`\nE0409 main.pyco:8 `tile(0) ..< 3`\n"),
        _one("a count beside a built-in", "tile :: distinct int\n\nmain :: function() int {\n    count := 2\n    t := tile(3) << count\n    return int(t) + int(rotate_left(tile(1), count))\n}\n",
             "E0301 main.pyco:5 `tile(3) << count`\n  label main.pyco:5 `tile(3)` this is `tile`\n  label main.pyco:5 `count` this is `int`\nE0301 main.pyco:6 `rotate_left(tile(1), count)`\n"),
        _one("a parameter of its base", "meters :: distinct float\n\nhalf :: function(value float) float {\n    return value / 2.0\n}\n\nmain :: function() float {\n    return half(meters(2.0))\n}\n",
             "E0506 main.pyco:8 `meters(2.0)`\n  label main.pyco:3 `value` this parameter takes `float`\n"),
        _one("a method's receiver", "seconds :: distinct float\n\nseconds.milliseconds :: function() float {\n    return float(this) * 1000.0\n}\n\nseconds.add :: mutable function(amount seconds) {\n    this += amount\n}\n\nmain :: function() float {\n    s := seconds(0.25)\n    s.add(seconds(1.0))\n    return s.milliseconds() + seconds(2.0).milliseconds()\n}\n",
             ""),
        // AQ163: a distinct type over a record, from a constant taking the root's type as an assignment's value would,
        // an optional's by its wrapping; a value of another type, or a constant the root does not take, E0310 with its
        // note; the source target's long run's input, two distinct types added, E0301.
        _one("over records, from constants", "problem :: enum { low }\nmaybe :: distinct ?float\nagain :: distinct maybe\nlevel :: distinct ?int\noutcome :: distinct int or problem\n\nmain :: function() int {\n    a := maybe(1.0)\n    b := again(2.5)\n    c := level(1)\n    d := outcome(4)\n    return 0\n}\n",
             "W0201 main.pyco:8 `a`\nW0201 main.pyco:9 `b`\nW0201 main.pyco:10 `c`\nW0201 main.pyco:11 `d`\n"),
        _one("over an optional, from a float", "maybe :: distinct ?float\n\nmain :: function() int {\n    f := 2.5\n    value := maybe(f)\n    return 0\n}\n",
             "E0310 main.pyco:5 `maybe(f)`\n  note `maybe` converts to and from `?float` alone: convert through it\n"),
        _one("over a string, an array, a struct and an enum, from an integer", "point :: struct { x int }\nshape :: enum { dot, circle(r int) }\ntag :: distinct string\nids :: distinct []int\nspot :: distinct point\nform :: distinct shape\n\nmain :: function() int {\n    a := tag(1)\n    b := ids(2)\n    c := spot(3)\n    d := form(4)\n    return 0\n}\n",
             "E0310 main.pyco:9 `tag(1)`\n  note `tag` converts to and from `string` alone: convert through it\nE0310 main.pyco:10 `ids(2)`\n  note `ids` converts to and from `[]int` alone: convert through it\n"
             "E0310 main.pyco:11 `spot(3)`\n  note `spot` converts to and from `point` alone: convert through it\nE0310 main.pyco:12 `form(4)`\n  note `form` converts to and from `shape` alone: convert through it\n"),
        _one("none, an array literal and the empty literal, R22", "maybe :: distinct ?float\nids :: distinct []int\n\nmain :: function() int {\n    a := maybe(none)\n    b := ids([1, 2])\n    c := ids([])\n    return 0\n}\n",
             "E0912 main.pyco:7 `[]`\n"),
        _one("a literal in parentheses of another count (AQ693)", "pair :: distinct [2]int\nnames :: distinct []uint8\ntable :: distinct [string: uint8]\n\nat :: function(c bool, n int) bool {\n    _ = n\n    _ = c\n    return pair(([n])) == pair([1, 2])\n}\n\nmain :: function() int {\n    return if at(true, 1) then 1 else 0\n}\n",
             "E0902 main.pyco:8 `[n]`\n"),
        _one("a literal in an arm the base can't hold", "pair :: distinct [2]int\nnames :: distinct []uint8\ntable :: distinct [string: uint8]\n\nat :: function(c bool, n int) bool {\n    _ = n\n    _ = c\n    return names(if c then [300] else [1]) == names([1])\n}\n\nmain :: function() int {\n    return if at(true, 1) then 1 else 0\n}\n",
             "E0304 main.pyco:8 `300`\n"),
        _one("a literal in an arm of another element", "pair :: distinct [2]int\nnames :: distinct []uint8\ntable :: distinct [string: uint8]\n\nat :: function(c bool, n int) bool {\n    _ = n\n    _ = c\n    return names(if c then [n] else [1]) == names([1])\n}\n\nmain :: function() int {\n    return if at(true, 1) then 1 else 0\n}\n",
             "E0310 main.pyco:8 `names(if c then [n] else [1])`\n  note `names` converts to and from `[]uint8` alone: convert through it\n"),
        _one("a typed map in an arm", "pair :: distinct [2]int\nnames :: distinct []uint8\ntable :: distinct [string: uint8]\n\nat :: function(c bool, n int) bool {\n    _ = n\n    _ = c\n    return table(if c then [\"a\": n] else [\"a\": 1]) == table([\"a\": 1])\n}\n\nmain :: function() int {\n    return if at(true, 1) then 1 else 0\n}\n",
             "E0310 main.pyco:8 `table(if c then [\"a\": n] else [\"a\": 1])`\n  note `table` converts to and from `[string: uint8]` alone: convert through it\n"),
        _one("a typed optional into a chain, R22", "maybe :: distinct ?float\nagain :: distinct maybe\n\nmain :: function() int {\n    held := ?float{}\n    value := again(held)\n    return 0\n}\n",
             "E0310 main.pyco:6 `again(held)`\n  note `again` converts to and from `maybe` alone: convert through it\n"),
        // AQ639: a distinct string has a string's own methods beside its own, called as any type's are, through `?.`
        // too; and what a step gives of a distinct type over an optional is one optional of that type (08, 16, AQ638).
        _one("a distinct string's methods, its own and a string's", "name :: distinct string\n\nname.size :: function() int {\n    return this.length()\n}\n\nmain :: function() int {\n    n := name(\"abc\")\n    o := ?name{}\n    o = n\n    return n.size() + n.length() + (o?.size() ?? 0) + (o?.length() ?? 0)\n}\n", ""),
        _one("a name a distinct string has not", "name :: distinct string\n\nname.size :: function() int {\n    return 1\n}\n\nmain :: function() int {\n    return name(\"abc\").sized()\n}\n",
             "E0604 main.pyco:8 `sized`\n  note the nearest method is `size`\n"),
        _one("a step to a distinct optional", "maybe :: distinct ?int\n\nholder :: struct { held maybe, plain ?int }\n\nmain :: function() int {\n    h := ?holder{}\n    h = holder{}\n    first := ?maybe{}\n    first = h?.held\n    second := ?int{}\n    second = h?.plain\n    second = h?.held\n    return if first == none && second == none then 1 else 2\n}\n",
             "E0316 main.pyco:12 `h?.held`\n"),
        _one("the long run's input", "meters :: distinct float\nseconds :: distinct? float\n\nmain :: function() float {\n    total := meters(1.0) + seconds(1.0)\n    return 0.0\n}\n",
             "E0301 main.pyco:5 `meters(1.0) + seconds(1.0)`\n  label main.pyco:5 `meters(1.0)` this is `meters`\n  label main.pyco:5 `seconds(1.0)` this is `seconds`\n"),
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), "main", __FILE__, __LINE__);
}

// A result held twice a step, `rN :: []rM or []rM`, and what the cases below name it in.
#define HELD_TWICE                                                                                                                                                                                                                                                     \
    "fault :: enum { bad }\nr0 :: int or fault\nr1 :: []r0 or []r0\nr2 :: []r1 or []r1\nr3 :: []r2 or []r2\nr4 :: []r3 or []r3\nr5 :: []r4 or []r4\nr6 :: []r5 or []r5\nr7 :: []r6 or []r6\nbox[T, U, V] :: struct { a []T, b []U, c []V }\n"

// `rN` as a diagnostic would write it whole.
static bool _append_held_twice(core::string_builder_t *out, uint32_t steps)
{
    if (steps == 0)
    {
        return core::append(out, core::text("int or fault"));
    }
    return core::append(out, core::text("[](")) && _append_held_twice(out, steps - 1) && core::append(out, core::text(") or [](")) && _append_held_twice(out, steps - 1) && core::append(out, core::text(")"));
}

// `type` given to a function whose `T` is `ordered`, below `before`: E1403's note names it `written`; a function type,
// which no type argument is, beside an int in `given + count`: the label at `given`.
static bool _named_as(test::context_t *context, const char *before, core::string_view_t type, core::string_view_t written, const char *name)
{
    bool function = core::starts_with(type, core::text("function("));
    core::string_builder_t text = {.bytes = {.allocator = context->allocator}};
    core::string_builder_t listing = {.bytes = {.allocator = context->allocator}};
    uint32_t line = 5;
    for (const char *at = before; *at != 0; at++)
    {
        line += *at == '\n' ? 1 : 0;
    }
    const char *body = function ? ", count int) bool {\n    return given + count\n}\n\nmain :: function() int {\n    return 1\n}\n" : ", count int) bool {\n    return need(given)\n}\n\nmain :: function() int {\n    return 1\n}\n";
    bool kept = core::append(&text, core::text(before)) && core::append(&text, core::text("need :: function[T: ordered](given T) bool {\n    return true\n}\nuse :: function(given ")) && core::append(&text, type) &&
                core::append(&text, core::text(body)) && core::append_byte(&text, '\0');
    if (function)
    {
        kept = kept && core::append(&listing, core::text("E0301 main.pyco:")) && core::append_unsigned(&listing, line) && core::append(&listing, core::text(" `given + count`\n  label main.pyco:")) && core::append_unsigned(&listing, line) &&
               core::append(&listing, core::text(" `given` this is `")) && core::append(&listing, written) && core::append(&listing, core::text("`\n  label main.pyco:")) && core::append_unsigned(&listing, line) &&
               core::append(&listing, core::text(" `count` this is `int`\n")) && core::append_byte(&listing, '\0');
    }
    else
    {
        kept = kept && core::append(&listing, core::text("E1403 main.pyco:")) && core::append_unsigned(&listing, line) && core::append(&listing, core::text(" `given`\n  note `")) && core::append(&listing, written) &&
               core::append(&listing, core::text("` is not `ordered`, which `T` asks for\n")) && core::append_byte(&listing, '\0');
    }
    bool same = false;
    if (kept)
    {
        const program_file_t files[] = {{"main.pyco", text.bytes.data}};
        compiled_program_t compiled = {};
        compile_program(context->allocator, context->allocator, files, 1, "main", &compiled);
        same = lists_as(context, &compiled, listing.bytes.data, name);
        destroy_program(&compiled);
    }
    core::destroy(&text.bytes);
    core::destroy(&listing.bytes);
    return same;
}

void a_type_past_its_bound_is_cut(test::context_t *context)
{
    // AQ562: a type's text is whole at 1,024 bytes; one byte more, it is the type's own form, each part that no longer
    // fits `...`, and a list ends at its first such one. So the text of a type that holds another twice a step does not
    // double with every line.
    struct _row_t
    {
        const char *type;
        const char *written;
    };
    const _row_t ROWS[] = {
        {"r7", "... or ..."},
        {"[]r7", "[]..."},
        {"?[]r7", "?..."},
        {"[4](r7)", "[4]..."},
        {"[string: []r7]", "[string: ...]"},
        {"function(int, []r7, bool) bool", "function(int, ...) bool"},
        {"function(&[]r7) bool", "function(&...) bool"},
        {"function(int) (int, []r7, bool)", "function(int) (int, ...)"},
        {"function(int) []r7", "function(int) ..."},
        {"box[int, []r7, bool]", "box[int, ...]"},
        {"box[[string: int], (int or fault), []r7]", "box[[string: int], int or fault, ...]"},
        {"box[[]r7, int, bool]", "box[...]"},
        {"[]box[[]r7, int, bool]", "[]..."},
        {"box[int, box[int, []r7, bool], bool]", "box[int, ...]"}, // cut inside an argument that holds a comma
    };
    for (const _row_t &row : ROWS)
    {
        PYCO_SCRIPT_CHECK(context, _named_as(context, HELD_TWICE, core::text(row.type), core::text(row.written), row.type));
    }
    // 756 bytes whole; twice that and more, its first part whole and its second cut.
    core::string_builder_t written = {.bytes = {.allocator = context->allocator}};
    PYCO_SCRIPT_REQUIRE(context, _append_held_twice(&written, 5));
    PYCO_SCRIPT_CHECK_EQUAL(context, core::view(&written).length, 756u);
    PYCO_SCRIPT_CHECK(context, _named_as(context, HELD_TWICE, core::text("r5"), core::view(&written), "r5"));
    written.bytes.count = 0;
    PYCO_SCRIPT_REQUIRE(context, core::append(&written, core::text("[](")) && _append_held_twice(&written, 5) && core::append(&written, core::text(") or ...")));
    PYCO_SCRIPT_CHECK(context, _named_as(context, HELD_TWICE, core::text("r6"), core::view(&written), "r6"));
    // A list of many short parts: `function(`, then `int` and `, int` while they fit, which leaves no room for `bool`.
    core::string_builder_t list = {.bytes = {.allocator = context->allocator}};
    written.bytes.count = 0;
    PYCO_SCRIPT_REQUIRE(context, core::append(&list, core::text("function(int")) && core::append(&written, core::text("function(int")));
    for (uint32_t index = 1; index < 400; index++)
    {
        PYCO_SCRIPT_REQUIRE(context, core::append(&list, core::text(", int")) && (index >= 203 || core::append(&written, core::text(", int"))));
    }
    PYCO_SCRIPT_REQUIRE(context, core::append(&list, core::text(") bool")) && core::append(&written, core::text(", ...) ...")));
    PYCO_SCRIPT_CHECK(context, _named_as(context, "", core::view(&list), core::view(&written), "400 parameters"));
    core::destroy(&list.bytes);
    core::destroy(&written.bytes);
}

void a_fix_never_writes_a_cut_type(test::context_t *context)
{
    // AQ562: where a fix would write a type of 1,025 bytes there is none; one of 1,024 it writes. The empty array of
    // its type (E0912), a value for `??` (E0802) and an entry's assignment read with one (E0905).
    struct _row_t
    {
        const char *name;
        uint32_t around;  // the type's bytes besides its name's
        const char *body; // `@` is the name
    };
    const _row_t ROWS[] = {
        {"E0912", 2, "make :: function() []@ {\n    return []\n}\n"},
        {"E0802", 0, "read :: function(held ?@) @ {\n    return held + 1\n}\n"},
        {"E0905", 0, "count :: function() int {\n    held := [int: @]{}\n    held[1] += @(2)\n    return held.length()\n}\n"},
    };
    for (const _row_t &row : ROWS)
    {
        for (uint32_t past = 0; past < 2; past++)
        {
            core::string_builder_t name = {.bytes = {.allocator = context->allocator}};
            core::string_builder_t text = {.bytes = {.allocator = context->allocator}};
            bool kept = core::append_repeated(&name, 'x', 1024 - row.around + past) && core::append(&text, core::view(&name)) && core::append(&text, core::text(" :: distinct int\n\n"));
            for (const char *at = row.body; *at != 0; at++)
            {
                kept = kept && (*at == '@' ? core::append(&text, core::view(&name)) : core::append_byte(&text, *at));
            }
            kept = kept && core::append(&text, core::text("\nmain :: function() int {\n    return 1\n}\n")) && core::append_byte(&text, '\0');
            PYCO_SCRIPT_REQUIRE(context, kept);
            const program_file_t files[] = {{"main.pyco", text.bytes.data}};
            compiled_program_t compiled = {};
            compile_program(context->allocator, context->allocator, files, 1, "main", &compiled);
            core::string_builder_t fixed = {.bytes = {.allocator = context->allocator}};
            bool right = diagnostics::count(&compiled.diagnostics) > 0 && fixed_text(&compiled, 0, &fixed) && (core::view(&fixed).length == 0) == (past == 1);
            if (!right)
            {
                printf("%s at a type of %u bytes: %u diagnostics, a fix of %u bytes\n", row.name, 1024 + past, diagnostics::count(&compiled.diagnostics), core::view(&fixed).length);
            }
            PYCO_SCRIPT_CHECK(context, right);
            core::destroy(&fixed.bytes);
            destroy_program(&compiled);
            core::destroy(&text.bytes);
            core::destroy(&name.bytes);
        }
    }
}
