// tests/ir/structure_tests.cpp - structs in the IR (plans/005-data 01, R3, R5, R7): their slots and operations as a
// golden dump, what they compute as values (06, 11), each run again optimized (runs_as), and the verifier's rules for
// slots and accesses, each broken alone. Each expected outcome is what docs/language says the program does.

#include "programs.h"

#include <stdio.h>
#include <string.h>

using namespace pyco_script;

void the_dump_shows_slots_and_their_operations(test::context_t *context)
{
    // A literal is its type's default copied, then each field it gives stored (R7), so its field is not constant
    // here; a declaration's value built in its own slot, the literal's and the call's result alike (AQ82); a field
    // read a load; a copy between locals; `==` of two structs, its left kept in a temporary of its own (R5); a struct
    // argument by value copied into a temporary, by `&mutable` the caller's own slot, the callee's result slot before
    // its parameters; a scalar `&mutable` field read before the call and stored after it.
    built_program_t built = {};
    build_text(context->allocator,
               "point :: struct { x int, y int = 5 }\n\n"
               "shift :: function(spot point, &mutable moved point, &mutable count int) point {\n    moved.x = spot.y\n    count += 1\n    return spot\n}\n\n"
               "main :: function() (bool, int) {\n    base := 1\n    first := point { .x = base }\n    second := first\n    third := shift(first, &mutable second, &mutable first.y)\n    return first == third, second.x\n}\n",
               &built);
    PYCO_SCRIPT_CHECK(context, dumps_as(context, &built, R"dump(function 0 shift (point, point, int32) -> (point, int32), write-backs 1 @3:1
  region 0 function, header b0
  slot s1 result point 0
  slot s2 parameter point 0
  slot s3 parameter point 1
  b0(%1 int32) in 0:
    %2 int32 = load s2.1
    store s3.0, %2
    %4 int32 = add %1, int32 1 @5:11
    copy s1, s2
    return %4
function 1 main () -> (bool, int32) @9:1
  region 0 function, header b0
  slot s1 local point
  slot s2 local point
  slot s3 local point
  slot s4 temporary point
  b0 in 0:
    copy_constant s1, constant 0
    store s1.0, int32 1
    copy s2, s1
    copy s4, s1
    %2 int32 = load s1.1
    %3 int32 = call 0 shift(%2; s4, s2, s3) @13:14
    store s1.1, %3
    %4 bool = equal_structures s1, s3 @14:18
    %5 int32 = load s2.0
    return %4, %5
)dump",
                                        "slots and their operations"));
    destroy(&built);
}

void structs_run_as_values(test::context_t *context)
{
    struct row_t
    {
        const char *name;
        const char *text;
        const char *expected;
    };
    const row_t ROWS[] = {
        // 006/02 R10: a struct holding an interface value has no default, so a literal of it writes each field it
        // leaves out with that field's own default, a scalar's stored (AQ494: read as a struct value, an assert).
        {"a holder's fields left out", "shape :: interface {\n    area :: function() int\n}\n\nsquare :: struct { side int }\n\nsquare.area :: function() int {\n    return this.side * this.side\n}\n\nholder :: struct { s shape, n int = 3, m int }\n\nmain :: function() int {\n    held := holder { .s = square { .side = 2 } }\n    return held.n * 100 + held.m * 10 + held.s.area()\n}\n", "returned 304"},
        // 11 "Value semantics": a copy is its own value, to any depth.
        {"a copy changed", "inner :: struct { x int }\nouter :: struct { held inner, z int }\n\nmain :: function() (int, int, outer) {\n    first := outer { .z = 1 }\n    second := first\n    second.held.x = 9\n    return first.held.x, second.held.x, second\n}\n",
         "returned 0, 9, outer { inner { 9 }, 1 }"},
        // 06 "Default values": every field at its default, or at its type's.
        {"defaults", "inner :: struct { x int = 3, y float }\nouter :: struct { held inner, flag bool = true }\n\nmain :: function() outer {\n    return outer{}\n}\n", "returned outer { inner { 3, 0.0 }, true }"},
        // 05 and 11: `&mutable` writes the caller's struct, a by-value parameter its own copy, `&` reads it.
        {"parameters of each mode",
         "point :: struct { x int, y int }\n\nbump :: function(&mutable spot point) {\n    spot.x += 1\n}\n\nown :: function(spot point) int {\n    copy := spot\n    copy.x = 100\n    return copy.x + spot.x\n}\n\nread :: function(&spot point) int {\n    return spot.x + spot.y\n}\n\n"
         "main :: function() (int, int, int) {\n    spot := point { .y = 10 }\n    bump(&mutable spot)\n    changed := own(spot)\n    return spot.x, changed, read(spot)\n}\n",
         "returned 1, 101, 11"},
        // A struct result, and several with scalars among them, each in its place.
        {"struct results",
         "point :: struct { x int, y int }\n\nmake :: function(x int) (int, point, bool) {\n    return x * 2, point { .x = x, .y = -x }, x > 0\n}\n\nmain :: function() (point, int, bool) {\n    twice, spot, positive := make(4)\n    return spot, twice, positive\n}\n",
         "returned point { 4, -4 }, 8, true"},
        {"a forwarded result", "point :: struct { x int }\n\nmake :: function() (point, int) {\n    return point { .x = 7 }, 2\n}\n\nforward :: function() (point, int) {\n    return make()\n}\n\nmain :: function() (point, int) {\n    return forward()\n}\n",
         "returned point { 7 }, 2"},
        // 11 "Equality": field by field, a NaN unequal to itself, `-0.0` equal to `0.0`.
        {"equality with floats",
         "pair :: struct { a float, b float }\n\nmain :: function() (bool, bool, bool) {\n    zero := 0.0\n    odd := pair { .a = zero / zero }\n    signed := pair { .a = -zero }\n    return odd == odd, signed == pair{}, odd != pair{}\n}\n",
         "returned false, true, true"},
        // A ternary of structs, each arm copied into its value.
        {"a ternary of structs", "point :: struct { x int }\n\npick :: function(left bool) point {\n    return if left then point { .x = 1 } else point { .x = 2 }\n}\n\nmain :: function() (point, point) {\n    return pick(true), pick(false)\n}\n",
         "returned point { 1 }, point { 2 }"},
        // R18's compiled forms (005/01): each struct ternary's slot written whole by every way to its read after the
        // merge, at O0 and optimized: nested ternaries, an `else if` chain, a ternary as an argument, and a local from
        // one (`return if c then a else b` is the row above).
        {"nested ternaries",
         "point :: struct { x int }\n\npick :: function(a bool, b bool) point {\n    return if a then (if b then point { .x = 1 } else point { .x = 2 }) else point { .x = 3 }\n}\n\n"
         "main :: function() (point, point, point) {\n    return pick(true, true), pick(true, false), pick(false, true)\n}\n",
         "returned point { 1 }, point { 2 }, point { 3 }"},
        {"an else-if chain of structs",
         "point :: struct { x int }\n\npick :: function(n int) point {\n    return if n == 0 then point { .x = 10 } else if n == 1 then point { .x = 11 } else point { .x = 12 }\n}\n\n"
         "main :: function() (point, point, point) {\n    return pick(0), pick(1), pick(2)\n}\n",
         "returned point { 10 }, point { 11 }, point { 12 }"},
        {"a ternary as an argument",
         "point :: struct { x int }\n\nwidth :: function(spot point) int {\n    return spot.x\n}\n\nmain :: function() int {\n    flag := true\n    return width(if flag then point { .x = 4 } else point { .x = 5 })\n}\n",
         "returned 4"},
        {"a local from a ternary",
         "point :: struct { x int }\n\nmain :: function() int {\n    flag := false\n    spot := if flag then point { .x = 6 } else point { .x = 7 }\n    spot.x += 1\n    return spot.x\n}\n",
         "returned 8"},
        // AQ80: a struct result returned twice through a defer chain, zeroed at the entry so a whole write of it
        // dominates the chain's one return.
        {"a struct returned twice through a defer chain",
         "point :: struct { x int }\n\nmake :: function(c bool) point {\n    defer {\n    }\n    if c {\n        return point { .x = 1 }\n    }\n    return point { .x = 2 }\n}\n\nmain :: function() int {\n    return make(true).x * 10 + make(false).x\n}\n",
         "returned 12"},
        // 05 "Returns": a struct's value is taken before the deferred blocks run.
        {"a return before its defers", "point :: struct { x int }\n\nmain :: function() point {\n    spot := point { .x = 1 }\n    {\n        defer { spot.x = 100 }\n        return spot\n    }\n}\n",
         "returned point { 1 }"},
        // A scalar `&mutable` field is the caller's field when the function runs: read before, written after.
        {"a field passed `&mutable`", "point :: struct { x int, y int }\n\nswap :: function(&mutable first int, &mutable second int) {\n    held := first\n    first = second\n    second = held\n}\n\nmain :: function() point {\n    spot := point { .x = 1, .y = 2 }\n    swap(&mutable spot.x, &mutable spot.y)\n    return spot\n}\n",
         "returned point { 2, 1 }"},
        // A struct local declared in a loop is its declaration's value each time round.
        {"a struct in a loop", "point :: struct { x int }\n\nmain :: function() int {\n    total := 0\n    for index in 0 ..< 4 {\n        spot := point{}\n        spot.x += index\n        total += spot.x\n    }\n    return total\n}\n",
         "returned 6"},
        // Recursion keeps each frame's struct its own.
        {"recursion", "point :: struct { depth int }\n\ndown :: function(spot point) int {\n    if spot.depth == 0 {\n        return 0\n    }\n    next := point { .depth = spot.depth - 1 }\n    return down(next) + spot.depth\n}\n\nmain :: function() int {\n    return down(point { .depth = 5 })\n}\n",
         "returned 15"},
        // A field's trap at its operator, and a struct of no fields.
        {"a trap in a field", "point :: struct { small int8 = 100 }\n\nmain :: function() int8 {\n    spot := point{}\n    spot.small += spot.small\n    return spot.small\n}\n", "trapped with integer_overflow at 5:16"},
        {"an empty struct", "marker :: struct {}\n\nmain :: function() (marker, bool) {\n    return marker{}, marker{} == marker{}\n}\n", "returned marker {}, true"},
    };
    for (const row_t &row : ROWS)
    {
        PYCO_SCRIPT_CHECK(context, runs_as(context, row.text, row.expected, row.name));
    }
}

void methods_run_as_values(test::context_t *context)
{
    // plans/005-data 02 R2 by the interpreter, each value as 06 and 11 give it: a mutable method writes the caller's
    // value, through a path and a `&mutable` parameter too; a plain one reads it, never a copy; chains and `this`
    // passed on; a method's struct result built into a declaration's slot while its receiver is a call's (AQ82's
    // destination, kept from the receiver); a mutable method in a loop and under a defer.
    struct row_t
    {
        const char *name;
        const char *text;
        const char *expected;
    };
    const row_t ROWS[] = {
        {"06's counter",
         "counter :: struct { value int, step int = 1 }\n\ncounter.next :: function() int {\n    return this.value + this.step\n}\n\ncounter.advance :: mutable function() {\n    this.value = this.next()\n}\n\n"
         "counter.set :: mutable function(value int) {\n    this.value = value\n}\n\nmain :: function() counter {\n    ticks := counter { .step = 2 }\n    ticks.set(10)\n    ticks.advance()\n    ticks.advance()\n    return ticks\n}\n",
         "returned counter { 14, 2 }"},
        {"through a path and a parameter",
         "point :: struct { x int }\nline :: struct { from point, to point }\n\npoint.grow :: mutable function() {\n    this.x = this.x * 2 + 1\n}\n\ntwice :: function(&mutable spot point) {\n    spot.grow()\n    spot.grow()\n}\n\n"
         "main :: function() line {\n    l := line{}\n    l.to.grow()\n    twice(&mutable l.from)\n    return l\n}\n",
         "returned line { point { 3 }, point { 1 } }"},
        {"a chain and this passed on",
         "vector :: struct { x int, y int }\n\nsum :: function(of vector) int {\n    return of.x + of.y\n}\n\nvector.add :: function(other vector) vector {\n    return vector { .x = this.x + other.x, .y = this.y + other.y }\n}\n\n"
         "vector.scaled :: function(factor int) vector {\n    return vector { .x = this.x * factor, .y = this.y * factor }\n}\n\nvector.total :: function() int {\n    return sum(this) + this.scaled(10).x\n}\n\n"
         "main :: function() (vector, int) {\n    first := vector { .x = 1, .y = 2 }\n    return first.add(vector { .x = 10, .y = 20 }).scaled(2), first.total()\n}\n",
         "returned vector { 22, 44 }, 13"},
        {"a declaration from a method of a call",
         "point :: struct { x int, y int }\n\nmake :: function(n int) point {\n    return point { .x = n, .y = n * 2 }\n}\n\npoint.swapped :: function() point {\n    return point { .x = this.y, .y = this.x }\n}\n\n"
         "main :: function() point {\n    p := make(4).swapped()\n    return p\n}\n",
         "returned point { 8, 4 }"},
        // Its receiver can't be the declaration's slot too: a result returned through a defer chain is zeroed at the
        // method's entry (AQ80), which would zero `this` before it is read.
        {"a declaration from a method of a call, through a defer",
         "point :: struct { x int, y int }\n\nmake :: function(n int) point {\n    return point { .x = n, .y = n * 2 }\n}\n\npoint.swapped :: function() point {\n    defer {\n    }\n    return point { .x = this.y, .y = this.x }\n}\n\n"
         "main :: function() point {\n    p := make(4).swapped()\n    return p\n}\n",
         "returned point { 8, 4 }"},
        {"a mutable method in a loop and under a defer",
         "total :: struct { sum int, count int }\n\ntotal.add :: mutable function(value int) {\n    this.sum += value\n    this.count++\n}\n\nrun :: function() total {\n    t := total{}\n    defer {\n        t.add(100)\n    }\n    for index in 0 ..< 4 {\n        t.add(index)\n    }\n    return t\n}\n\n"
         "main :: function() total {\n    return run()\n}\n",
         "returned total { 6, 4 }"},
    };
    for (const row_t &row : ROWS)
    {
        PYCO_SCRIPT_CHECK(context, runs_as(context, row.text, row.expected, row.name));
    }
}

void distinct_types_run_as_values(test::context_t *context)
{
    // plans/005-data 02 R4, R6 by the interpreter: a distinct type's values on its representation, its conversions at
    // no cost and its operators, its own built-in functions; a distinct scalar's methods, its receiver by value and a
    // mutable one written back into a local, a field and a `&mutable` parameter, a temporary's too (R2); a distinct
    // struct on its base's record, its own methods and its base's through a conversion; aliases as their targets.
    struct row_t
    {
        const char *name;
        const char *text;
        const char *expected;
    };
    const row_t ROWS[] = {
        // AQ163: a distinct type over an optional, a result, a string, an array or a struct, converted both ways, from
        // a constant taking the root's type as an assignment's value would and from a value of the base, through a
        // chain of distinct types too.
        // R22: `none` and an array literal take the base's type, through a chain too.
        {"none and a literal converted to distinct types over records",
         "maybe :: distinct ?float\nagain :: distinct maybe\nids :: distinct []int\nopt :: ?float\nlist :: []int\n\n"
         "main :: function() (float, float, int) {\n    a := maybe(none)\n    b := again(none)\n    i := ids([4, 5, 6])\n    return opt(a) ?? -2.0, opt(maybe(b)) ?? -3.0, list(i).length()\n}\n",
         "returned -2.0, -3.0, 3"},
        {"distinct types over records",
         "point :: struct { x int }\nproblem :: enum { low }\nmaybe :: distinct ?float\nagain :: distinct maybe\nlevel :: distinct ?int\noutcome :: distinct int or problem\n"
         "tag :: distinct string\nids :: distinct []int\nspot :: distinct point\nopt :: ?float\niopt :: ?int\nlist :: []int\nwhole :: int or problem\n\n"
         "main :: function() (float, float, int, int, int, int, int, float) {\n    a := maybe(1.5)\n    held := ?float{}\n    b := maybe(held)\n    c := again(2.5)\n    d := level(7)\n"
         "    e := outcome(4)\n    t := tag(\"abc\")\n    i := ids([1, 2])\n    s := spot(point { .x = 9 })\n"
         "    return opt(a) ?? 0.0, opt(b) ?? -1.0, (iopt(d) ?? 0) + string(t).length(), list(i).length(), point(s).x, whole(e) ?? 0, if opt(maybe(c)) == opt(maybe(c)) then 1 else 0, opt(maybe(c)) ?? 0.0\n}\n",
         "returned 1.5, -1.0, 10, 2, 9, 4, 1, 2.5"},
        {"16's meters",
         "meters :: distinct float\nseconds :: distinct float\ntile_index :: int\n\nseconds.milliseconds :: function() float {\n    return float(this) * 1000.0\n}\n\n"
         "speed :: function(distance meters, time seconds) float {\n    return float(distance) / float(time)\n}\n\n"
         "main :: function() (float, meters, int, float) {\n    run := meters(100.0)\n    run += meters(10.0)\n    first := tile_index(3)\n    return speed(run, seconds(10.0)), run * 2.0, first + 1, seconds(0.25).milliseconds()\n}\n",
         "returned 11.0, 220.0, 4, 250.0"},
        {"a mutable method on a distinct scalar, through a path and a parameter",
         "tile :: distinct int\nspot :: struct { at tile, count int }\n\ntile.step :: mutable function(by_much tile) {\n    this = wrapping_add(this, by_much)\n}\n\ntile.doubled :: function() tile {\n    return this * 2\n}\n\n"
         "twice :: function(&mutable t tile) {\n    t.step(tile(1))\n    t.step(t.doubled())\n}\n\n"
         "main :: function() (int, int, int) {\n    s := spot { .at = tile(2), .count = 5 }\n    s.at.step(tile(3))\n    local := tile(1)\n    twice(&mutable local)\n    local.step(tile(10))\n    return int(s.at), int(local), int(tile(4).doubled().doubled())\n}\n",
         "returned 5, 16, 16"},
        {"a distinct struct",
         "point :: struct { x int, y int = 2 }\n\npoint.sum :: function() int {\n    return this.x + this.y\n}\n\npose :: distinct point\n\npose.shift :: mutable function(by_much int) {\n    this.x += by_much\n}\n\n"
         "main :: function() (int, int, bool) {\n    p := pose { .x = 1 }\n    p.shift(10)\n    q := pose(point { .x = 11 })\n    return point(p).sum(), p.y, p == q\n}\n",
         "returned 13, 2, true"},
        {"aliases",
         "point :: struct { x int }\npt :: point\ncount :: int\nnumber :: count\n\nmake :: function(n number) pt {\n    return pt { .x = n }\n}\n\nmain :: function() (count, int) {\n    p := make(4)\n    return p.x + count(1), pt{}.x\n}\n",
         "returned 5, 0"},
        {"a distinct type's own operations",
         "tile :: distinct int\nflag :: distinct bool\n\nmain :: function() (int, int, bool, int) {\n    t := tile(-7)\n    u := min(t, tile(3)) + max(t, 1) + abs(t) + clamp(t, 0, 9) + rotate_left(tile(1), 3) + saturating_sub(tile(2), 5)\n    f := flag(t < tile(0)) && flag(true)\n    return int(u), int(-t), bool(!f), int(t << 1)\n}\n",
         "returned 6, 7, false, -14"},
    };
    for (const row_t &row : ROWS)
    {
        PYCO_SCRIPT_CHECK(context, runs_as(context, row.text, row.expected, row.name));
    }
}

void enums_and_matches_run_as_values(test::context_t *context)
{
    // plans/005-data 03 R3, R9 by the interpreter, each result held to its value, which the differential runs cannot
    // tell from a wrong IR: an enum as its underlying integer, `priority(n)` checked against a sparse set and a dense
    // one, trapping where no case has it; a match on an enum, on integers by values and ranges at their ends, `int64`'s
    // whole range, and its statement's writes; `is`.
    struct row_t
    {
        const char *name;
        const char *text;
        const char *expected;
    };
    const row_t ROWS[] = {
        // Patterns joined by `|` (005/04 R15): a chain of ranges and points, a switch of points to one arm, a payload
        // bound by either of two cases in a match and in an `if`'s `is`, and an `is` of alternatives as a value.
        // A match whose one arm takes every value, `_` or alternatives of every case, a construct in it: no region of
        // its own (005/04-2: its selection's header held the ternary's branch, which the verifier refused).
        {"a match of one arm", "kind :: enum { x, y, z }\n\nmain :: function() (int, int, int) {\n    n := 2\n    a := match n {\n        _ => (if n > 1 then 10 else 20)\n    }\n    b := match kind(n) {\n        .x | .y | .z => (if n > 5 then 1 else 2)\n    }\n    c := 0\n    match n {\n        _ => {\n            if n > 0 {\n                c = 7\n            }\n        }\n    }\n    return a, b, c\n}\n", "returned 10, 2, 7"},
        // A first arm that takes every value before others, which W0701 reports, built as that arm alone (AQ124).
        {"a match whose first arm takes every value", "main :: function() int {\n    n := 1\n    return match n {\n        _ => (if n > 0 then 3 else 4)\n        1 => 2\n    }\n}\n", "returned 3"},
        {"alternatives", "token :: enum { a(n int), b(n int), c, d }\nkind :: enum { x, y, z, w }\n\nclassify :: function(ch uint8) int {\n    return match ch {\n        'a' ..= 'z' | 'A' ..= 'Z' | '_' => 1\n        '0' ..= '9' => 2\n        _ => 0\n    }\n}\n\npick :: function(k kind) int {\n    return match k {\n        .x | .z => 10\n        .y => 20\n        .w => 30\n    }\n}\n\nvalue :: function(t token) int {\n    return match t {\n        .a(n) | .b(n) => n\n        .c | .d => -1\n    }\n}\n\nheld :: function(t token) int {\n    total := 0\n    if t is .b(n) | .a(n) {\n        total = n * 10\n    }\n    return total\n}\n\nmain :: function() (int, int, int, int, int, int, int, int, int, int, int, bool) {\n    return classify('q'), classify('Q'), classify('5'), classify('-'), pick(kind.z), pick(kind.y), value(token.b(7)), value(token.a(3)), value(token.d), held(token.a(4)), held(token.c), token.c is .c | .d\n}\n", "returned 1, 1, 2, 0, 10, 20, 7, 3, -1, 40, 0, true"},
        {"07's priority", "priority :: enum { low = 1, normal = 5, high = 10 }\n\nmain :: function() (int, priority, priority) {\n    level := priority(5)\n    return int(priority.high), level, priority{}\n}\n",
         "returned 10, 5, 1"},
        {"a sparse set's trap", "priority :: enum { low = 1, normal = 5, high = 10 }\n\nmain :: function() priority {\n    value := 7\n    return priority(value)\n}\n", "trapped with conversion_out_of_range at 5:12"},
        {"a dense set, and its trap past it",
         "layer :: enum uint8 { ground, water, air }\n\nlift :: function(n int) layer {\n    return layer(n)\n}\n\nmain :: function() (layer, layer) {\n    return lift(2), lift(3)\n}\n", "trapped with conversion_out_of_range at 4:12"},
        {"values and ranges at their ends",
         "classify :: function(value int) int {\n    return match value {\n        -1 => 10\n        0 => 20\n        1 ..= 3 => 30\n        'a' ..= 'z' => 40\n        _ => 50\n    }\n}\n\n"
         "half :: function(value uint8) int {\n    return match value {\n        0 ..< 128 => 1\n        128 ..= 255 => 2\n    }\n}\n\n"
         "wide :: function(value int64) int {\n    return match value {\n        -9223372036854775808 ..= -1 => -1\n        0 => 0\n        1 ..= 9223372036854775807 => 1\n    }\n}\n\n"
         "main :: function() (int, int, int, int, int) {\n    return classify(-1) + classify(0) + classify(3) + classify('q') + classify(4), half(uint8(127)) * 10 + half(uint8(128)), wide(int64.MINIMUM), wide(int64(0)), wide(int64.MAXIMUM)\n}\n",
         "returned 150, 12, -1, 0, 1"},
        {"a match on an enum, and its statement's writes",
         "step :: enum { north, east = 7, south, west = 9 }\n\nturn :: function(s step) step {\n    return match s {\n        .north => step.east\n        .east => step.south\n        .south => step.west\n        .west => step.north\n    }\n}\n\n"
         "main :: function() (int, step) {\n    s := step.north\n    total := 0\n    for index in 0 ..< 5 {\n        s = turn(s)\n        match s {\n            .west => total += 100\n            _ => total += int(s)\n        }\n    }\n    return total, s\n}\n",
         "returned 116, 7"},
        {"is", "priority :: enum { low, normal, high }\n\nmain :: function() (bool, bool, bool) {\n    p := priority.normal\n    count := 3\n    return p is .normal, p is .high, count is 1 ..= 3\n}\n", "returned true, false, true"},
    };
    for (const row_t &row : ROWS)
    {
        PYCO_SCRIPT_CHECK(context, runs_as(context, row.text, row.expected, row.name));
    }
}

void payloads_run_as_values(test::context_t *context)
{
    // plans/005-data 03 R5, R7, R9 by the interpreter: an enum with payloads as a record of its tag and every case's
    // payload, the inactive ones zero; a value of each case, `T{}` its first case at its fields' defaults; a match's
    // arms unpacking their bindings, as an expression, a statement and a method's on `this`; `_` bindings, a struct
    // field bound, an enum within a payload; `is` binding in an `if`'s and a `while`'s block; `==` of two values; R3's
    // constants of one, a match binding and `is` on a constant.
    struct row_t
    {
        const char *name;
        const char *text;
        const char *expected;
    };
    const row_t ROWS[] = {
        {"07's shape",
         "shape :: enum {\n    circle(radius float),\n    rectangle(width float, height float),\n    empty,\n}\n\n"
         "shape.area :: function() float {\n    return match this {\n        .circle(radius) => 3.0 * radius * radius\n        .rectangle(width, height) => width * height\n        .empty => 0.0\n    }\n}\n\n"
         "main :: function() (float, float, float, shape) {\n    return shape.circle(2.0).area(), shape.rectangle(2.0, 3.0).area(), shape.empty.area(), shape.rectangle(4.0, 5.0)\n}\n",
         "returned 12.0, 6.0, 0.0, shape { 1, circle { 0.0 }, rectangle { 4.0, 5.0 }, empty {} }"},
        {"a statement's arms, and is in an if and a while",
         "point :: struct { x int, y int }\ntoken :: enum { number(value int), pair(at point, scale int), nothing }\n\n"
         "weigh :: function(t token) int {\n    total := 0\n    match t {\n        .number(value) => total = value\n        .pair(at, _) => {\n            total = at.x + at.y\n        }\n        _ => total = -1\n    }\n    return total\n}\n\n"
         "main :: function() (int, int, int, int) {\n    first := weigh(token.number(7))\n    second := weigh(token.pair(point { .x = 2, .y = 3 }, 10))\n    third := weigh(token.nothing)\n    sum := 0\n"
         "    t := token.pair(point { .x = 1, .y = 1 }, 4)\n    if t is .pair(at, scale) {\n        sum = at.x * scale + at.y\n    }\n    count := 0\n"
         "    while t is .pair(at, scale) {\n        if scale == 0 {\n            t = token.nothing\n        } else {\n            t = token.pair(at, scale - 1)\n        }\n        count++\n    }\n"
         "    return first, second, third, sum * 100 + count\n}\n",
         "returned 7, 5, -1, 505"},
        {"an enum within a payload, equality and T{}",
         "inner :: enum { some(n int), absent }\nouter :: enum { wrap(i inner, flag bool), bare }\n\n"
         "unwrap :: function(o outer) int {\n    return match o {\n        .wrap(i, _) => match i {\n            .some(n) => n\n            .absent => 0\n        }\n        .bare => -1\n    }\n}\n\n"
         "main :: function() (int, int, int, bool, bool, outer) {\n    a := outer.wrap(inner.some(5), true)\n    b := outer.wrap(inner.some(5), true)\n"
         "    return unwrap(a), unwrap(outer.wrap(inner.absent, false)), unwrap(outer.bare), a == b, a == outer.wrap(inner.some(6), true), outer{}\n}\n",
         "returned 5, 0, -1, true, false, outer { 0, wrap { inner { 0, some { 0 }, absent {} }, false }, bare {} }"},
        {"a case without a payload tested first, its arm no default",
         "step :: enum { forward(by_much int), halt, back(by_much int) }\n\n"
         "score :: function(s step) int {\n    return match s {\n        .halt => 100\n        .forward(n) => n\n        .back(n) => -n\n    }\n}\n\n"
         "main :: function() (int, int, int) {\n    return score(step.halt), score(step.forward(3)), score(step.back(4))\n}\n",
         "returned 100, 3, -4"},
        {"R3's payload constants, a match and is on one",
         "shape :: enum { circle(radius float), empty }\nUNIT :: shape.circle(1.5)\n\n"
         "main :: function() (shape, bool, bool, float, bool) {\n    r := match UNIT {\n        .circle(radius) => radius\n        .empty => -1.0\n    }\n"
         "    return UNIT, UNIT is .empty, UNIT is .circle(_), r, UNIT == shape.circle(1.5)\n}\n",
         "returned shape { 0, circle { 1.5 }, empty {} }, false, true, 1.5, true"},
        // A payload's struct built in place (AQ111, AQ112): a literal whose field does not fold, first and second in
        // its case and within a struct, and a call's struct and a ternary of one, copied in, never the call's result
        // there.
        // A declared case of a call's struct (AQ112): the declaration's slot the case's, never the call's among its
        // values (005/04-1's generator found it with an empty struct).
        {"a declared case of a call's struct",
         "empty :: struct {}\npoint :: struct { x int, y int }\nholder :: enum { held(e empty), pair(n int, at point) }\n\n"
         "make :: function() empty {\n    return empty{}\n}\n\nplace :: function(n int) point {\n    return point { .x = n, .y = 1 }\n}\n\n"
         "main :: function() (holder, holder, holder) {\n    h := holder.held(make())\n    n := 2\n    p := holder.pair(8, place(n))\n    q := holder.pair(9, if n > 0 then place(n) else point{})\n    return h, p, q\n}\n",
         "returned holder { 0, held { empty {} }, pair { 0, point { 0, 0 } } }, holder { 1, held { empty {} }, pair { 8, point { 2, 1 } } }, holder { 1, held { empty {} }, pair { 9, point { 2, 1 } } }"},
        {"payloads of literals, calls and ternaries",
         "point :: struct { x int, y int }\nwrapper :: struct { p point }\nshape :: enum { dot(at point, size int), pair(size int, at point), held(w wrapper) }\n\n"
         "make :: function(n int) point {\n    return point { .x = n, .y = n + 1 }\n}\n\n"
         "main :: function() (shape, shape, shape, shape, shape) {\n    n := 3\n    return shape.dot(point { .x = n, .y = 4 }, 7), shape.pair(7, point { .x = n }), shape.held(wrapper { .p = point { .x = n } }), shape.pair(7, make(n)), "
         "shape.pair(8, if n > 0 then make(n) else point{})\n}\n",
         "returned shape { 0, dot { point { 3, 4 }, 7 }, pair { 0, point { 0, 0 } }, held { wrapper { point { 0, 0 } } } }, shape { 1, dot { point { 0, 0 }, 0 }, pair { 7, point { 3, 0 } }, held { wrapper { point { 0, 0 } } } }, "
         "shape { 2, dot { point { 0, 0 }, 0 }, pair { 0, point { 0, 0 } }, held { wrapper { point { 3, 0 } } } }, shape { 1, dot { point { 0, 0 }, 0 }, pair { 7, point { 3, 4 } }, held { wrapper { point { 0, 0 } } } }, "
         "shape { 1, dot { point { 0, 0 }, 0 }, pair { 8, point { 3, 4 } }, held { wrapper { point { 0, 0 } } } }"},
    };
    for (const row_t &row : ROWS)
    {
        PYCO_SCRIPT_CHECK(context, runs_as(context, row.text, row.expected, row.name));
    }
}

// Two struct types, one inside the other: a callee with a struct parameter of each mode and a struct result, and a
// caller whose literals, copies, loads, stores, comparison and call each take slots. The point's y defaults to 2, so
// its literal copies its default constant, not a `zero` (R7).
static const char SLOTS_PROGRAM[] = "point :: struct { x int, y int = 2 }\npair :: struct { a point, flag bool, last int = 3 }\n\n"
                                    "shift :: function(spot point, &mutable moved point) point {\n    moved.x = spot.y\n    return spot\n}\n\n"
                                    "main :: function() (bool, int) {\n    base := 1\n    first := point { .x = base }\n    second := first\n    third := shift(first, &mutable second)\n"
                                    "    both := pair { .a = third, .flag = base > 0 }\n    return first == third, both.a.x\n}\n";

enum class _broken_slot_t : uint32_t
{
    slot_zero,
    slot_type,
    slot_kind,
    parameter_place,
    parameter_missing,
    access_slot,
    access_path,
    load,
    store,
    copy,
    copy_constant,
    call_struct,
    call_count,
    form,
    no_slot_taken,
    struct_result,
    slot_unwritten,
};

static uint32_t _instruction(const ir::function_t *function, ir::opcode_t opcode)
{
    for (uint32_t index = 0; index < function->instructions.count; index++)
    {
        if (function->instructions.data[index].opcode == opcode)
        {
            return index;
        }
    }
    return UINT32_MAX;
}

// A slot of another struct type than `type`'s.
static uint32_t _slot_not_of(const ir::function_t *function, ir::type_t type)
{
    for (uint32_t slot = 1; slot < function->slots.count; slot++)
    {
        if (!ir::same(function->slots.data[slot].type, type))
        {
            return slot;
        }
    }
    return UINT32_MAX;
}

static uint32_t _slot_of_kind(const ir::function_t *function, ir::slot_kind_t kind, uint32_t index)
{
    for (uint32_t slot = 1; slot < function->slots.count; slot++)
    {
        if (function->slots.data[slot].kind == kind && function->slots.data[slot].index == index)
        {
            return slot;
        }
    }
    return UINT32_MAX;
}

// Breaks the program in one way; false when it lacks what that needs.
static bool _break_slots(ir::program_t *program, _broken_slot_t broken)
{
    ir::function_t *shift = &program->functions.data[0];
    ir::function_t *main = &program->functions.data[1];
    uint32_t found = UINT32_MAX;
    switch (broken)
    {
    case _broken_slot_t::slot_zero:
        main->slots.data[0].kind = ir::slot_kind_t::local;
        main->slots.data[0].type = main->slots.data[1].type;
        return true;
    case _broken_slot_t::slot_type:
        main->slots.data[1].type = ir::TYPE_INT32;
        return true;
    case _broken_slot_t::slot_kind:
        main->slots.data[1].kind = ir::slot_kind_t::none;
        return true;
    case _broken_slot_t::parameter_place:
        // The second parameter's slot claims the first's place.
        found = _slot_of_kind(shift, ir::slot_kind_t::parameter, 1);
        if (found != UINT32_MAX)
        {
            shift->slots.data[found].index = 0;
        }
        return found != UINT32_MAX;
    case _broken_slot_t::parameter_missing:
        found = _slot_of_kind(shift, ir::slot_kind_t::result, 0);
        if (found != UINT32_MAX)
        {
            shift->slots.data[found].kind = ir::slot_kind_t::local;
        }
        return found != UINT32_MAX;
    case _broken_slot_t::access_slot:
        found = _instruction(main, ir::opcode_t::load);
        if (found != UINT32_MAX)
        {
            main->accesses.data[main->instructions.data[found].first_access].slot = main->slots.count;
        }
        return found != UINT32_MAX;
    case _broken_slot_t::access_path:
    {
        // A field index past the struct's last field.
        found = _instruction(main, ir::opcode_t::load);
        if (found == UINT32_MAX)
        {
            return false;
        }
        const ir::access_t &access = main->accesses.data[main->instructions.data[found].first_access];
        if (access.index_count == 0)
        {
            return false;
        }
        main->path.data[access.first_index + access.index_count - 1] = 7;
        return true;
    }
    case _broken_slot_t::load:
        // A load of a whole struct.
        found = _instruction(main, ir::opcode_t::load);
        if (found != UINT32_MAX)
        {
            main->accesses.data[main->instructions.data[found].first_access].index_count = 0;
        }
        return found != UINT32_MAX;
    case _broken_slot_t::store:
        found = _instruction(shift, ir::opcode_t::store);
        if (found != UINT32_MAX)
        {
            shift->accesses.data[shift->instructions.data[found].first_access].index_count = 0;
        }
        return found != UINT32_MAX;
    case _broken_slot_t::copy:
    {
        // A copy from a point into a pair.
        found = _instruction(main, ir::opcode_t::copy);
        if (found == UINT32_MAX)
        {
            return false;
        }
        ir::access_t &access = main->accesses.data[main->instructions.data[found].first_access];
        uint32_t other = _slot_not_of(main, main->slots.data[access.slot].type);
        if (access.index_count != 0 || other == UINT32_MAX)
        {
            return false;
        }
        access.slot = other;
        return true;
    }
    case _broken_slot_t::copy_constant:
    {
        // The point's default copied into the pair's slot.
        uint32_t first = UINT32_MAX;
        for (uint32_t index = 0; index < main->instructions.count; index++)
        {
            const ir::instruction_t &row = main->instructions.data[index];
            if (row.opcode != ir::opcode_t::copy_constant)
            {
                continue;
            }
            if (first == UINT32_MAX)
            {
                first = index;
            }
            else if (main->instructions.data[first].immediate != row.immediate)
            {
                main->instructions.data[index].immediate = main->instructions.data[first].immediate;
                return true;
            }
        }
        return false;
    }
    case _broken_slot_t::call_struct:
    {
        // The call's first struct argument a pair.
        found = _instruction(main, ir::opcode_t::call);
        if (found == UINT32_MAX || main->instructions.data[found].access_count == 0)
        {
            return false;
        }
        ir::access_t &access = main->accesses.data[main->instructions.data[found].first_access];
        uint32_t other = _slot_not_of(main, main->slots.data[access.slot].type);
        if (other == UINT32_MAX)
        {
            return false;
        }
        access.slot = other;
        access.index_count = 0;
        return true;
    }
    case _broken_slot_t::call_count:
        found = _instruction(main, ir::opcode_t::call);
        if (found != UINT32_MAX)
        {
            main->instructions.data[found].access_count--;
        }
        return found != UINT32_MAX;
    case _broken_slot_t::form:
    {
        // A load with two accesses, the one before its own as well.
        found = _instruction(main, ir::opcode_t::load);
        if (found == UINT32_MAX || main->instructions.data[found].first_access == 0)
        {
            return false;
        }
        main->instructions.data[found].first_access--;
        main->instructions.data[found].access_count = 2;
        return true;
    }
    case _broken_slot_t::no_slot_taken:
    {
        // A return given a slot.
        found = _instruction(main, ir::opcode_t::return_values);
        if (found == UINT32_MAX)
        {
            return false;
        }
        main->instructions.data[found].first_access = 0;
        main->instructions.data[found].access_count = 1;
        return true;
    }
    case _broken_slot_t::slot_unwritten:
    {
        // The first copy of a constant made into another local or temporary of its type, so its own is read with no
        // whole write of it dominating the read (005/01 R18).
        found = _instruction(main, ir::opcode_t::copy_constant);
        if (found == UINT32_MAX)
        {
            return false;
        }
        ir::access_t &access = main->accesses.data[main->instructions.data[found].first_access];
        for (uint32_t slot = 1; slot < main->slots.count; slot++)
        {
            const ir::slot_t &other = main->slots.data[slot];
            if (slot != access.slot && (other.kind == ir::slot_kind_t::temporary || other.kind == ir::slot_kind_t::local) && ir::same(other.type, main->slots.data[access.slot].type))
            {
                access.slot = slot;
                return true;
            }
        }
        return false;
    }
    case _broken_slot_t::struct_result:
    {
        // A value returned for a struct result, which is its slot.
        found = _instruction(shift, ir::opcode_t::return_values);
        uint32_t store = _instruction(shift, ir::opcode_t::store);
        if (found == UINT32_MAX || store == UINT32_MAX)
        {
            return false;
        }
        shift->instructions.data[found].first_operand = shift->instructions.data[store].first_operand;
        shift->instructions.data[found].operand_count = 1;
        return true;
    }
    }
    return false;
}

void a_methods_result_is_built_into_its_declaration(test::context_t *context)
{
    // AQ82's destination with a method (005/02 R2): `p := make(4).swapped()` builds swapped's result in p's slot, and
    // make's, its receiver, in a temporary, so `main` copies nothing. (Were p's slot make's too, nothing would be
    // copied either, but `this` would be p: methods_run_as_values's defer case holds that.)
    const char *const TEXT = "point :: struct { x int, y int }\n\nmake :: function(n int) point {\n    return point { .x = n, .y = n * 2 }\n}\n\n"
                             "point.swapped :: function() point {\n    return point { .x = this.y, .y = this.x }\n}\n\nmain :: function() int {\n    p := make(4).swapped()\n    return p.x\n}\n";
    built_program_t built = {};
    build_text(context->allocator, TEXT, &built);
    PYCO_SCRIPT_REQUIRE(context, built.built && built.ir.functions.count == 3);
    const ir::function_t *main = &built.ir.functions.data[1]; // make, main, then point.swapped: methods are collected last (R1)
    PYCO_SCRIPT_CHECK(context, _instruction(main, ir::opcode_t::copy) == UINT32_MAX && _instruction(main, ir::opcode_t::call) != UINT32_MAX);
    destroy(&built);
}

// Every `zero` of the program's `main` moved into `other`'s slot, so what it zeroed is written by the ways after it
// alone; how many.
static uint32_t _zeros_moved(ir::function_t *holder)
{
    const uint32_t first = _instruction(holder, ir::opcode_t::copy_constant); // `other`'s, the first row
    uint32_t moved = 0;
    for (uint32_t index = 0; index < holder->instructions.count && first != UINT32_MAX; index++)
    {
        if (holder->instructions.data[index].opcode == ir::opcode_t::zero)
        {
            holder->accesses.data[holder->instructions.data[index].first_access].slot = holder->accesses.data[holder->instructions.data[first].first_access].slot;
            moved++;
        }
    }
    return moved;
}

void the_verifier_takes_a_write_on_every_way(test::context_t *context)
{
    // T18 (plans/008-speed 03): a struct ternary's temporary, written whole in each arm and read after the merge. No
    // whole write of it dominates the read, and every way to it has one: held, as the builder writes it (04 U16). With
    // one arm's write moved away, one way has none: refused, by the words that it had when one write had to come before
    // all ways (005/01 R18). Of 64 such slots each is asked about, and the builder zeroes the 65th before its ways;
    // without that zero it is refused.
    for (uint32_t form = 0; form < 4; form++)
    {
        const uint32_t count = form < 2 ? 1 : 62 + form; // 1, 1, 64, 65
        core::string_builder_t text = {.bytes = {.allocator = context->allocator}};
        bool written = core::append(&text, core::text("point :: struct { x int }\n\nmain :: function() int {\n    c := true\n    other := point { .x = 3 }\n    total := other.x\n"));
        for (uint32_t at = 0; at < count && written; at++)
        {
            written = core::append(&text, core::text("    x")) && core::append_unsigned(&text, at) && core::append(&text, core::text(" := if c then point { .x = 1 } else point { .x = 2 }\n    total += x")) && core::append_unsigned(&text, at) && core::append(&text, core::text(".x\n"));
        }
        written = written && core::append(&text, core::text("    return total\n}\n")) && core::append_byte(&text, 0);
        PYCO_SCRIPT_REQUIRE(context, written);
        built_program_t built = {};
        build_text(context->allocator, reinterpret_cast<const char *>(text.bytes.data), &built);
        PYCO_SCRIPT_REQUIRE(context, built.built && built.ir.functions.count == 1);
        ir::function_t *holder = &built.ir.functions.data[0];
        bool right = _zeros_moved(holder) == (count > ir::SLOTS_BY_WAYS ? count - ir::SLOTS_BY_WAYS : 0);
        if (form == 1)
        {
            // The last arm's copy into the ternary's slot goes into `other` too.
            uint32_t last = UINT32_MAX;
            for (uint32_t index = 0; index < holder->instructions.count; index++)
            {
                last = holder->instructions.data[index].opcode == ir::opcode_t::copy ? index : last;
            }
            const uint32_t first = _instruction(holder, ir::opcode_t::copy_constant);
            right = right && last != UINT32_MAX;
            holder->accesses.data[holder->instructions.data[last == UINT32_MAX ? 0 : last].first_access].slot = holder->accesses.data[holder->instructions.data[first].first_access].slot;
        }
        core::string_builder_t message = {.bytes = {.allocator = context->allocator}};
        uint32_t at = 0;
        const bool held = ir::verify(&built.ir, 0, &message) == ir::verified_t::held;
        right = right && (form % 2 == 0 ? held : !held && core::find(core::view(&message), core::text("a slot no whole write of it dominates"), &at));
        if (!right)
        {
            printf("%u ternaries, form %u: %s %.*s\n", count, form, held ? "held" : "refused", static_cast<int>(message.bytes.count), message.bytes.data);
        }
        PYCO_SCRIPT_CHECK(context, right);
        core::destroy(&message.bytes);
        core::destroy(&text.bytes);
        destroy(&built);
    }
}

void the_verifier_refuses_a_field_copied_before_a_whole_write(test::context_t *context)
{
    // R18: a copy into a field of a slot is no whole write of it. `o.held = i` copies into a field of o, its only
    // access after o's own whole write; with that whole write moved to another slot of its type, the field copy alone
    // must be refused, though nothing reads o after it.
    const char *const TEXT = "inner :: struct { x int }\nouter :: struct { held inner, z int }\n\n"
                             "main :: function() int {\n    i := inner { .x = 1 }\n    other := outer {}\n    o := outer {}\n    o.held = i\n    return other.z + i.x\n}\n";
    built_program_t built = {};
    build_text(context->allocator, TEXT, &built);
    PYCO_SCRIPT_REQUIRE(context, built.built && built.ir.functions.count == 1);
    ir::function_t *holder = &built.ir.functions.data[0]; // main
    // The field copy: a copy whose first access, its destination, has a path; its slot is o's.
    uint32_t target = 0;
    for (uint32_t index = 0; index < holder->instructions.count && target == 0; index++)
    {
        const ir::instruction_t &row = holder->instructions.data[index];
        const ir::access_t *first = row.access_count > 0 ? &holder->accesses.data[row.first_access] : nullptr;
        target = row.opcode == ir::opcode_t::copy && first && first->index_count > 0 ? first->slot : 0;
    }
    // o's whole writes moved to another slot of its type.
    bool moved = false;
    for (uint32_t index = 0; index < holder->instructions.count && target != 0; index++)
    {
        const ir::instruction_t &row = holder->instructions.data[index];
        ir::access_t *first = row.access_count > 0 ? &holder->accesses.data[row.first_access] : nullptr;
        bool whole = (row.opcode == ir::opcode_t::copy || row.opcode == ir::opcode_t::copy_constant || row.opcode == ir::opcode_t::zero) && first && first->slot == target && first->index_count == 0;
        for (uint32_t slot = 1; slot < holder->slots.count && whole; slot++)
        {
            if (slot != target && ir::same(holder->slots.data[slot].type, holder->slots.data[target].type))
            {
                first->slot = slot;
                moved = true;
                whole = false;
            }
        }
    }
    core::string_builder_t message = {.bytes = {.allocator = context->allocator}};
    uint32_t at = 0;
    bool refused = moved && ir::verify(&built.ir, 0, &message) != ir::verified_t::held && core::find(core::view(&message), core::text("a slot no whole write of it dominates"), &at);
    if (!refused)
    {
        printf("a field copied first: %s%.*s\n", moved ? "" : "no whole write moved; ", static_cast<int>(message.bytes.count), message.bytes.data);
    }
    PYCO_SCRIPT_CHECK(context, refused);
    core::destroy(&message.bytes);
    destroy(&built);
}

void the_verifier_refuses_a_struct_result_never_written(test::context_t *context)
{
    // R18: each return is dominated by a whole write of each struct result. `make`'s return writes its result slot by a
    // copy of p; with that copy moved to another slot of its type, the return leaves the result unwritten.
    const char *const TEXT = "point :: struct { x int }\n\nmake :: function() point {\n    p := point { .x = 1 }\n    q := point { .x = 2 }\n    return if q.x > 1 then p else q\n}\n\n"
                             "main :: function() int {\n    return make().x\n}\n";
    built_program_t built = {};
    build_text(context->allocator, TEXT, &built);
    PYCO_SCRIPT_REQUIRE(context, built.built);
    bool moved = false;
    uint32_t function = 0;
    for (; function < built.ir.functions.count && !moved; function++)
    {
        ir::function_t *holder = &built.ir.functions.data[function];
        for (uint32_t index = 0; index < holder->instructions.count && !moved; index++)
        {
            const ir::instruction_t &row = holder->instructions.data[index];
            ir::access_t *first = row.access_count > 0 ? &holder->accesses.data[row.first_access] : nullptr;
            bool into_result = (row.opcode == ir::opcode_t::copy || row.opcode == ir::opcode_t::copy_constant || row.opcode == ir::opcode_t::zero) && first && holder->slots.data[first->slot].kind == ir::slot_kind_t::result;
            for (uint32_t slot = 1; slot < holder->slots.count && into_result && !moved; slot++)
            {
                if (holder->slots.data[slot].kind != ir::slot_kind_t::result && ir::same(holder->slots.data[slot].type, holder->slots.data[first->slot].type))
                {
                    first->slot = slot;
                    moved = true;
                }
            }
        }
    }
    core::string_builder_t message = {.bytes = {.allocator = context->allocator}};
    uint32_t at = 0;
    bool refused = moved && ir::verify(&built.ir, function - 1, &message) != ir::verified_t::held && core::find(core::view(&message), core::text("a return leaves a struct result no whole write of it dominates"), &at);
    if (!refused)
    {
        printf("a struct result never written: %s%.*s\n", moved ? "" : "no write moved; ", static_cast<int>(message.bytes.count), message.bytes.data);
    }
    PYCO_SCRIPT_CHECK(context, refused);
    core::destroy(&message.bytes);
    destroy(&built);
}

void the_verifier_holds_slots_and_accesses(test::context_t *context)
{
    // R3's rules for slots and accesses, each broken alone in the program the builder made, the first violation
    // naming its rule.
    struct row_t
    {
        _broken_slot_t broken;
        const char *rule;
    };
    const row_t ROWS[] = {
        {_broken_slot_t::slot_zero, "its slot 0 is not none"},
        {_broken_slot_t::slot_type, "a slot is no struct's"},
        {_broken_slot_t::slot_kind, "a slot has no kind"},
        {_broken_slot_t::parameter_place, "a parameter's or a result's slot is not the signature's struct at its place, once, in order"},
        {_broken_slot_t::parameter_missing, "a struct of the signature has no slot"},
        {_broken_slot_t::access_slot, "an access is no slot, or its path leaves the slot's type"},
        {_broken_slot_t::access_path, "an access is no slot, or its path leaves the slot's type"},
        {_broken_slot_t::load, "a load reads no scalar of its result's type"},
        {_broken_slot_t::store, "a store writes no scalar of its operand's type"},
        {_broken_slot_t::copy, "its accesses are not of one struct type, or a comparison's result is no bool"},
        {_broken_slot_t::copy_constant, "it copies no constant of its access's type"},
        {_broken_slot_t::call_struct, "a struct argument or result is not its callee's struct"},
        {_broken_slot_t::call_count, "it passes or takes another number of values than its callee's signature"},
        {_broken_slot_t::form, "it has another number of operands, results, accesses or edges than its form"},
        {_broken_slot_t::no_slot_taken, "it has another number of operands, results, accesses or edges than its form"},
        {_broken_slot_t::struct_result, "a return takes a value for each of the function's scalar results, its write-backs included"},
        {_broken_slot_t::slot_unwritten, "it reads, or writes a field of, a slot no whole write of it dominates"},
    };
    built_program_t built = {};
    build_text(context->allocator, SLOTS_PROGRAM, &built);
    PYCO_SCRIPT_REQUIRE(context, built.built && built.ir.functions.count == 2);
    destroy(&built);
    for (const row_t &row : ROWS)
    {
        build_text(context->allocator, SLOTS_PROGRAM, &built);
        bool broken = built.built && _break_slots(&built.ir, row.broken);
        core::string_builder_t message = {.bytes = {.allocator = context->allocator}};
        bool passed = ir::verify(&built.ir, 0, &message) == ir::verified_t::held && ir::verify(&built.ir, 1, &message) == ir::verified_t::held;
        uint32_t at = 0;
        bool named = !passed && core::find(core::view(&message), core::text(row.rule), &at);
        if (!broken || !named)
        {
            printf("slot rule %u (%s): %s%.*s\n", static_cast<uint32_t>(row.broken), row.rule, broken ? "" : "not broken; ", static_cast<int>(message.bytes.count), message.bytes.data);
        }
        PYCO_SCRIPT_CHECK(context, broken && named);
        core::destroy(&message.bytes);
        destroy(&built);
    }
}

void a_default_of_zeros_is_a_zero(test::context_t *context)
{
    // R7: a literal whose default is all zero bits is a `zero` of its slot, not a copy of a constant, so no constant
    // of its size is made, a struct of 2^30 bytes among them (AQ82); a default that holds -0.0, whose bits are not
    // zero, a nested struct's or a field's set to one, is copied.
    struct row_t
    {
        const char *text;
        bool zeroed;
    };
    const row_t ROWS[] = {
        {"point :: struct { x int, y float64 }\n\nmain :: function() int {\n    p := point{}\n    return p.x\n}\n", true},
        {"inner :: struct { flag bool }\npoint :: struct { x int, held inner }\n\nmain :: function() int {\n    p := point { .x = 0 }\n    return p.x\n}\n", true},
        {"point :: struct { x int, y float64 = -0.0 }\n\nmain :: function() int {\n    p := point{}\n    return p.x\n}\n", false},
        {"inner :: struct { flag bool = true }\npoint :: struct { x int, held inner }\n\nmain :: function() int {\n    p := point{}\n    return p.x\n}\n", false},
    };
    for (const row_t &row : ROWS)
    {
        built_program_t built = {};
        build_text(context->allocator, row.text, &built);
        PYCO_SCRIPT_REQUIRE(context, built.built && built.ir.functions.count == 1);
        const ir::function_t *main = &built.ir.functions.data[0];
        bool zeroed = _instruction(main, ir::opcode_t::zero) != UINT32_MAX && _instruction(main, ir::opcode_t::copy_constant) == UINT32_MAX;
        bool copied = _instruction(main, ir::opcode_t::zero) == UINT32_MAX && _instruction(main, ir::opcode_t::copy_constant) != UINT32_MAX;
        bool held = row.zeroed ? zeroed && built.ir.constants.count == 0 : copied;
        if (!held)
        {
            printf("%s: %s expected\n", row.text, row.zeroed ? "a zero" : "a copied constant");
        }
        PYCO_SCRIPT_CHECK(context, held);
        destroy(&built);
    }
}
