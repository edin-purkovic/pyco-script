// tests/codegen/differential_tests.cpp - programs run on bytecode by the evaluator and on the IR by the interpreter, at
// O0 and optimized, alike (plans/003 07 R10): each family of operations, branches fused and not, constants in and out
// of loops, calls with several results and write-backs, recursion, the defer chain's switch, traps at their ranges,
// integer bit casts, the shapes each of selection's and emission's rules makes (immediates past 15 bits and on the
// left, a comparison read twice, a return from registers apart, an empty block's renames), and the host's limits; and
// a branch whose two edges go to one block, built by hand, since the IR allows it and no M3 source makes one.

#include "programs.h"
#include "../semantic/fixed_matrix.h"

#include <stdio.h>
#include <string.h>

using namespace pyco_script;

void every_family_runs_alike_on_bytecode(test::context_t *context)
{
    struct program_row_t
    {
        const char *name;
        const char *text;
    };
    static const program_row_t PROGRAMS[] = {
        {"arithmetic", "main :: function() (int, int, int, int) {\n    a := 7\n    b := 3\n    return a + b, a - b, a * b, a / b\n}\n"},
        {"a loop", "main :: function() int {\n    total := 0\n    for index in 0 ..< 10 {\n        total += index\n    }\n    return total\n}\n"},
        {"a while with a break", "main :: function() int {\n    count := 0\n    while {\n        count++\n        if count > 5 {\n            break\n        }\n    }\n    return count\n}\n"},
        // A block statement on the line after an increment is a statement of its own (AQ371).
        {"an increment, then a block", "main :: function() int {\n    count := 1\n    count++\n    {\n        count *= 10\n    }\n    return count\n}\n"},
        {"calls", "pair :: function(value int) (int, int) {\n    return value + 1, value * 2\n}\n\nmain :: function() (int, int) {\n    first, second := pair(20)\n    return second, first\n}\n"},
        {"recursion", "fib :: function(n int) int {\n    if n < 2 {\n        return n\n    }\n    return fib(n - 1) + fib(n - 2)\n}\n\nmain :: function() int {\n    return fib(15)\n}\n"},
        {"write-backs", "bump :: function(&mutable total int, amount int) {\n    total += amount\n}\n\nmain :: function() int {\n    total := 1\n    bump(&mutable total, 5)\n    bump(&mutable total, 7)\n    return total\n}\n"},
        {"a swap in a loop", "main :: function() (int, int) {\n    a := 1\n    b := 2\n    for _index in 0 ..< 5 {\n        a, b = b, a\n    }\n    return a, b\n}\n"},
        {"a trap", "main :: function() int {\n    big := 2147483647\n    return big + 1\n}\n"},
        {"floats", "main :: function() (float, bool, bool) {\n    x := 1.5\n    y := 2.25\n    return x * y, x < y, x >= y\n}\n"},
        {"a defer chain", "main :: function() int {\n    total := 0\n    for index in 0 ..< 4 {\n        defer { total += 10 }\n        if index == 2 {\n            continue\n        }\n        total += index\n    }\n    return total\n}\n"},
        {"an assert", "main :: function() int {\n    value := 3\n    assert(value == 4)\n    return value\n}\n"},
        // Each outside its target's range, so a checked conversion in the wrap's place would trap.
        {"integer bit casts",
         "casts :: function(a uint8, b int16, c uint32, d int32) (int8, uint16, int32, uint32) {\n    return bit_cast[int8](a), bit_cast[uint16](b), bit_cast[int32](c), bit_cast[uint32](d)\n}\n\n"
         "main :: function() (int8, uint16, int32, uint32) {\n    return casts(200, -2, 4000000000, -5)\n}\n"},
        // A signed branch's short immediate is sign-extended: 40000 and 32768 fit 16 bits only unsigned, so they are
        // loaded, and -25536 is 40000's low bits.
        {"compares past 15 bits",
         "far :: function(n int) int {\n    if n == 40000 {\n        return 1\n    }\n    if n < -40000 {\n        return 2\n    }\n    if n >= 32768 {\n        return 3\n    }\n    return 4\n}\n\n"
         "main :: function() (int, int, int, int) {\n    return far(40000), far(-50000), far(32768), far(-25536)\n}\n"},
        // `add` takes its constant on either side as its immediate, `subtract` only on the right.
        {"constants on the left", "left :: function(x int, y int) (int, int, int) {\n    return 7 - x, 9 + y, 100 - y\n}\n\nmain :: function() (int, int, int) {\n    return left(2, 30)\n}\n"},
        // A narrow type's constant stands in 16 bits beside its type's name, so a negative one's sign stays out of that
        // (AQ804).
        {"negative constants of narrow types",
         "near :: function(a int8, b int16) (int8, int16, int16, int8) {\n    return a + -5, -300 + b, b - -7, a - -128 - 100\n}\n\n"
         "main :: function() (int8, int16, int16, int8) {\n    return near(-20, 1000)\n}\n"},
        // A comparison read again after its branch is not fused, so it has a register.
        {"a comparison used twice",
         "both :: function(a int, b int) (bool, int) {\n    less := a < b\n    total := 0\n    if less {\n        total = 5\n    }\n    return less, total\n}\n\n"
         "main :: function() (bool, int, bool, int) {\n    first, total := both(1, 2)\n    second, other := both(3, 2)\n    return first, total, second, other\n}\n"},
        // Values in r0 and r2 return through a move: they are not consecutive.
        {"a return of values apart", "pick :: function(a int, b int, c int) (int, int) {\n    return a, c\n}\n\nmain :: function() (int, int) {\n    return pick(1, 2, 3)\n}\n"},
        // The empty `else` passes `a`, already in the merge's register, and falls into the merge: its jump carries the
        // rename.
        {"an empty else carrying its value",
         "pick :: function(c bool, a int) int {\n    x := a\n    if c {\n        x = 5\n    } else {\n    }\n    return x\n}\n\nmain :: function() int {\n    return pick(true, 1) * 10 + pick(false, 3)\n}\n"},
    };
    for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(PROGRAMS); index++)
    {
        PYCO_SCRIPT_CHECK(context, runs_alike(context, PROGRAMS[index].text, PROGRAMS[index].name));
    }
    // The host's limits: a recursion past its limit traps at the same call, and a loop spends the step budget at the
    // same step, on bytecode as on the IR.
    const interpreter::limits_t limits = {.recursion_limit = 50, .step_budget = 5000};
    const char *recursion = "down :: function(n int) int {\n    if n == 0 {\n        return 0\n    }\n    return down(n - 1) + 1\n}\n\nmain :: function() int {\n    return down(1000)\n}\n";
    const char *endless = "main :: function() int {\n    count := 0\n    while count >= 0 {\n        count++\n    }\n    return count\n}\n";
    PYCO_SCRIPT_CHECK(context, runs_as(context, recursion, limits, "trapped with stack_overflow at 5:12", "recursion past its limit") && runs_alike(context, recursion, limits, "recursion past its limit"));
    PYCO_SCRIPT_CHECK(context, runs_as(context, endless, limits, "trapped with budget_exhausted at 3:5", "the step budget spent") && runs_alike(context, endless, limits, "the step budget spent"));
    // A function with a result that never returns still has a frame for it, so its call is no malformed program
    // (AQ9): both runs spend the budget in its loop.
    const char *spinning = "spin :: function() int {\n    while {\n    }\n}\n\nmain :: function() int {\n    return spin()\n}\n";
    PYCO_SCRIPT_CHECK(context, runs_as(context, spinning, limits, "trapped with budget_exhausted at 2:5", "a call that never returns") && runs_alike(context, spinning, limits, "a call that never returns"));
}

void structs_run_alike_on_bytecode(test::context_t *context)
{
    // plans/005-data 01 R18 and R19, on bytecode three ways at O0 and optimized: the interpreter, the evaluator and the
    // VM. R18's compiled forms, each struct ternary's slot written whole by each way to its read after the merge, and
    // by nothing before them (plans/008-speed 04 U16); then R19's slots reused by live range, each case's value read
    // after the temporaries that could have taken its slot: a local's interval ends at its last read, a loop's at the
    // loop's end, and each record has its own free list.
    struct program_row_t
    {
        const char *name;
        const char *text;
    };
    static const program_row_t PROGRAMS[] = {
        {"a ternary of structs", "point :: struct { x int }\n\npick :: function(left bool) point {\n    return if left then point { .x = 1 } else point { .x = 2 }\n}\n\nmain :: function() (point, point) {\n    return pick(true), pick(false)\n}\n"},
        {"nested ternaries",
         "point :: struct { x int }\n\npick :: function(a bool, b bool) point {\n    return if a then (if b then point { .x = 1 } else point { .x = 2 }) else point { .x = 3 }\n}\n\n"
         "main :: function() (point, point, point) {\n    return pick(true, true), pick(true, false), pick(false, true)\n}\n"},
        {"an else-if chain of structs",
         "point :: struct { x int }\n\npick :: function(n int) point {\n    return if n == 0 then point { .x = 10 } else if n == 1 then point { .x = 11 } else point { .x = 12 }\n}\n\n"
         "main :: function() (point, point, point) {\n    return pick(0), pick(1), pick(2)\n}\n"},
        {"a ternary as an argument",
         "point :: struct { x int }\n\nwidth :: function(spot point) int {\n    return spot.x\n}\n\nmain :: function() int {\n    flag := true\n    return width(if flag then point { .x = 4 } else point { .x = 5 })\n}\n"},
        {"a local from a ternary", "point :: struct { x int }\n\nmain :: function() int {\n    flag := false\n    spot := if flag then point { .x = 6 } else point { .x = 7 }\n    spot.x += 1\n    return spot.x\n}\n"},
        {"a struct result from a ternary of locals",
         "point :: struct { x int }\n\nmake :: function(n int) point {\n    p := point { .x = n }\n    q := point { .x = n * 2 }\n    return if q.x > 4 then p else q\n}\n\nmain :: function() (int, int) {\n    return make(1).x, make(3).x\n}\n"},
        {"locals read after temporaries",
         "point :: struct { x int, y int }\n\nmake :: function(n int) point {\n    return point { .x = n, .y = n + 1 }\n}\n\n"
         "main :: function() (int, int, int) {\n    flag := true\n    a := if flag then point { .x = 1 } else point { .x = 2 }\n    b := make(10)\n    c := point { .x = 3, .y = 4 }\n"
         "    t := make(20).x + make(30).y\n    t += make(40).x\n    return a.x + t, b.y, c.y\n}\n"},
        {"a local read in a loop around temporaries",
         "point :: struct { x int, y int }\n\nmake :: function(n int) point {\n    return point { .x = n, .y = n + 1 }\n}\n\n"
         "main :: function() int {\n    keep := point { .x = 5, .y = 6 }\n    total := 0\n    for index in 0 ..< 3 {\n        total += make(index).x\n        total += keep.x\n        total += make(index).y\n    }\n    return total\n}\n"},
        {"a loop's temporaries and a local after it",
         "point :: struct { x int, y int }\n\nmake :: function(n int) point {\n    return point { .x = n, .y = n + 1 }\n}\n\n"
         "main :: function() int {\n    total := 0\n    for index in 0 ..< 3 {\n        total += make(index).x\n    }\n    after := point { .x = 100 }\n    total += make(7).y\n    return total + after.x\n}\n"},
        {"structs of one shape and of others",
         "point :: struct { x int, y int }\nsize :: struct { x int, y int }\nline :: struct { from point, to point }\n\n"
         "make :: function(n int) point {\n    return point { .x = n, .y = n + 1 }\n}\n\ngrow :: function(n int) size {\n    return size { .x = n, .y = n * 2 }\n}\n\n"
         "join :: function(n int) line {\n    return line { .from = point { .x = n }, .to = point { .y = n } }\n}\n\n"
         "main :: function() int {\n    total := make(1).x\n    total += join(2).to.y\n    total += grow(3).y\n    total += make(4).y + join(5).from.x + grow(6).x\n    return total\n}\n"},
        // 008/06-1: what the builder no longer writes before the ways: a way that traps, on it and past it; ways that
        // leave by a failure; a slot that holds the round before's value; one read by a way before that way writes it;
        // a choice in a choice's own literal; a part of a struct chosen; and a value that holds what is counted, whose
        // slot is still written first.
        {"a way that traps", "point :: struct { x int, y int }\n\npick :: function(n int) point {\n    kept := [point { .x = 1 }, point { .y = 2 }]\n    return if n < 5 then kept[n] else point { .x = n }\n}\n\nmain :: function() (int, int, int) {\n    return pick(1).y, pick(7).x, pick(2).x\n}\n"},
        {"a way that traps, and one that doesn't", "point :: struct { x int, y int }\n\npick :: function(n int, part int) point {\n    return match n {\n        0 => point { .x = 7 / part }\n        1 => point { .y = 8 }\n        _ => (if part == 0 then point { .x = n } else point { .y = 9 % part })\n    }\n}\n\nmain :: function() (point, point, point, point) {\n    return pick(1, 0), pick(2, 0), pick(3, 4), pick(0, 0)\n}\n"},
        {"ways that leave by a failure",
         "problem :: enum { odd(n int) }\npoint :: struct { x int, y int }\n\nhalf :: function(n int) point or problem {\n    if n % 2 != 0 {\n        fail problem.odd(n)\n    }\n    return point { .x = n / 2, .y = n }\n}\n\n"
         "maybe :: function(n int) ?point {\n    return if n > 4 then point { .x = n } else none\n}\n\n"
         "all :: function(a int, b int, c int) int or problem {\n    p := if a > 9 then point { .x = 100 } else try half(a)\n    q := match b {\n        1 => point { .y = 1000 }\n        _ => try half(b)\n    }\n    r := maybe(c) ?? try half(c)\n    return p.x + p.y + q.x + q.y + r.x + r.y\n}\n\n"
         "told :: function(a int, b int, c int) int {\n    return match all(a, b, c) {\n        .ok(sum) => sum\n        .failed(why) => match why {\n            .odd(n) => -n\n        }\n    }\n}\n\nmain :: function() (int, int, int, int, int, int) {\n    return told(11, 1, 5), told(2, 4, 2), told(3, 1, 5), told(2, 7, 5), told(2, 2, 1), told(4, 1, 4)\n}\n"},
        {"a choice in a loop, over the round before's",
         "point :: struct { x int, y int }\n\nmain :: function() (int, int) {\n    last := point { .x = 3, .y = 5 }\n    total := 0\n    for index in 0 ..< 9 {\n        now := if index % 3 == 0 then point { .x = index } else last\n        if index == 7 {\n            break\n        }\n"
         "        last = if now.x > 2 then point { .x = now.y, .y = now.x } else point { .x = last.y + 1, .y = last.x }\n        if index % 2 == 0 {\n            continue\n        }\n        next := match index {\n            1 => last\n            3 | 5 => point { .x = now.x, .y = last.y }\n            _ => point { .y = total }\n        }\n"
         "        total = total * 3 + next.x + next.y\n    }\n    return total, last.x * 100 + last.y\n}\n"},
        {"a choice written over what its ways read",
         "point :: struct { x int, y int }\n\nmain :: function() (point, point) {\n    spot := point { .x = 1, .y = 2 }\n    other := point { .x = 3, .y = 4 }\n    flag := true\n    for index in 0 ..< 5 {\n        spot = if flag then point { .x = spot.y, .y = spot.x + index } else spot\n        other = if flag then spot else point { .x = other.y, .y = other.x }\n        flag = !flag\n    }\n    return spot, other\n}\n"},
        {"choices in choices' literals, and a part chosen",
         "point :: struct { x int, y int }\nline :: struct { from point, to point, wide int }\n\nmake :: function(a bool, b bool) line {\n    return if a then line { .from = if b then point { .x = 1 } else point { .y = 2 }, .to = point { .x = 3 } } else line { .to = if b then point { .x = 4 } else point { .y = 5 }, .wide = 6 }\n}\n\n"
         "main :: function() (line, line, line, line, line) {\n    held := line { .wide = 7 }\n    held.to = if held.wide > 6 then point { .x = 8 } else point{}\n    rows := [line{}, held]\n    rows[0].from = match rows[1].wide {\n        7 => point { .y = 9 }\n        _ => held.to\n    }\n    return make(true, true), make(true, false), make(false, true), make(false, false), rows[0]\n}\n"},
        {"a chosen value that holds a string",
         "named :: struct { text string, n int }\n\npick :: function(n int) named {\n    base := \"n{n}\"\n    return if n > 2 then named { .text = base + \"!\", .n = n } else named { .text = base }\n}\n\nmain :: function() (string, string, int) {\n    kept := pick(0)\n    all := \"\"\n    for index in 0 ..< 6 {\n        kept = if index % 2 == 0 then pick(index) else kept\n        all += kept.text\n    }\n    return all, kept.text, kept.n\n}\n"},
        // A struct result after a scalar parameter the body never reads, from a ternary of literals: the frame is the
        // larger of the parameters, the result's address among them, and the registers the code names.
        // AQ80: a struct result returned through a defer chain, whose exit to the function's return another exit
        // reaches too, so the builder zeroes the result at the entry: R18's whole write that dominates each return.
        {"a struct returned twice through a defer chain", "point :: struct { x int }\n\nmake :: function(c bool) point {\n    defer {\n    }\n    if c {\n        return point { .x = 1 }\n    }\n    return point { .x = 2 }\n}\n\nmain :: function() int {\n    return make(true).x * 10 + make(false).x\n}\n"},
        {"a struct returned three times through a defer chain, once in a loop", "point :: struct { x int }\n\nmake :: function(n int) point {\n    total := 0\n    defer {\n        total += 1\n    }\n    if n == 0 {\n        return point { .x = 100 }\n    }\n    for index in 0 ..< 5 {\n        if index == n {\n            return point { .x = index }\n        }\n    }\n    return point { .x = 9 }\n}\n\nmain :: function() (int, int, int) {\n    return make(0).x, make(3).x, make(7).x\n}\n"},
        {"a struct returned through nested defer chains", "point :: struct { x int }\n\nmake :: function(n int) point {\n    defer {\n    }\n    {\n        defer {\n        }\n        if n == 1 {\n            return point { .x = 1 }\n        }\n        {\n            defer {\n            }\n            if n == 2 {\n                return point { .x = 2 }\n            }\n        }\n    }\n    return point { .x = 3 }\n}\n\nmain :: function() (int, int, int) {\n    return make(1).x, make(2).x, make(3).x\n}\n"},
        {"two struct results returned through a defer chain", "point :: struct { x int }\nsize :: struct { w int, h int }\n\nmake :: function(c bool) (point, int, size) {\n    defer {\n    }\n    if c {\n        return point { .x = 1 }, 5, size { .w = 2, .h = 3 }\n    }\n    return point { .x = 4 }, 6, size { .h = 7 }\n}\n\nmain :: function() (int, int, int) {\n    a, b, c := make(true)\n    d, e, f := make(false)\n    return a.x + d.x, b + e, c.w + c.h * 10 + f.w * 100 + f.h * 1000\n}\n"},
        {"a struct returned through a chain a break enters too", "point :: struct { x int }\n\nmake :: function(n int) point {\n    for index in 0 ..< 3 {\n        defer {\n        }\n        if index == n {\n            return point { .x = index }\n        }\n        if index == 2 {\n            break\n        }\n    }\n    return point { .x = 9 }\n}\n\nmain :: function() int {\n    return make(1).x * 10 + make(5).x\n}\n"},
        {"a struct returned through a chain its block's end enters too", "point :: struct { x int }\n\nmake :: function(c bool) point {\n    {\n        defer {\n        }\n        if c {\n            return point { .x = 1 }\n        }\n    }\n    return point { .x = 2 }\n}\n\nmain :: function() int {\n    return make(true).x * 10 + make(false).x\n}\n"},
        // AQ82: a declaration's value built in its own slot, which nothing can reference yet: from a call taking
        // another's reference, from a literal reading another, in a nested block reading an outer one, from a call of
        // a call's result (the outer call alone takes the slot), and in a loop.
        {"a declaration from a call taking another's reference", "point :: struct { x int, y int }\n\nmirror :: function(&spot point) point {\n    return point { .x = spot.y, .y = spot.x }\n}\n\nmain :: function() (int, int) {\n    y := point { .x = 1, .y = 2 }\n    x := mirror(y)\n    return x.x * 10 + x.y, y.x * 10 + y.y\n}\n"},
        {"a declaration from a literal reading another", "point :: struct { x int, y int }\n\nmain :: function() (int, int) {\n    y := point { .x = 3, .y = 4 }\n    x := point { .x = y.y, .y = y.x + 1 }\n    return x.x * 10 + x.y, y.x * 10 + y.y\n}\n"},
        {"a declaration in a nested block reading an outer one", "point :: struct { x int }\n\nmain :: function() int {\n    p := point { .x = 1 }\n    total := 0\n    {\n        q := point { .x = p.x + 1 }\n        total = q.x * 10 + p.x\n    }\n    return total\n}\n"},
        {"a declaration from a call of a call's result", "point :: struct { x int, y int }\n\nmake :: function(n int) point {\n    return point { .x = n, .y = n * 2 }\n}\n\nwrap :: function(spot point) point {\n    return point { .x = spot.y, .y = spot.x + 100 }\n}\n\nmain :: function() (int, int) {\n    x := wrap(make(3))\n    return x.x, x.y\n}\n"},
        {"a declaration from a call in a loop", "point :: struct { x int }\n\nmake :: function(n int) point {\n    return point { .x = n * n }\n}\n\nmain :: function() int {\n    total := 0\n    for index in 0 ..< 4 {\n        p := make(index)\n        total += p.x\n    }\n    return total\n}\n"},
        // A struct result beside two scalars: the frame's window is the bytecode signature's, one address parameter
        // and two results, not the IR's three results.
        {"a struct result beside two scalar results", "point :: struct { x float }\n\nmake :: function() (point, float64, bool) {\n    return point { .x = 2.5 }, float64(0.1), false\n}\n\nmain :: function() (float, float64, bool) {\n    spot, wide, flag := make()\n    return spot.x, wide, flag\n}\n"},
        {"a struct result past an unread parameter",
         "point :: struct { x uint32 }\n\nmake :: function(unused float) point {\n    return if false then point { .x = 1 } else point{}\n}\n\n"
         "main :: function() uint32 {\n    return make(0.5).x\n}\n"},
        // R22: a field's reference by address_field, a copy into a nested field at 8 and at 0, each passed on.
        {"nested fields copied and passed",
         "point :: struct { x int, y int }\nline :: struct { from point, to point }\n\nwidth :: function(spot point) int {\n    return spot.x * 10 + spot.y\n}\n\n"
         "main :: function() (int, int, line) {\n    l := line{}\n    p := point { .x = 3, .y = 4 }\n    l.to = p\n    l.from = point { .x = 1, .y = 2 }\n    return width(l.to), width(l.from), l\n}\n"},
        // R22a: inner's spot begins at 0 of held, at 4 of outer, so the path takes two steps, each the shallowest
        // record at its offset.
        {"a path through a record at 0",
         "point :: struct { x int, y int }\ninner :: struct { spot point, z int }\nouter :: struct { w int, held inner }\n\nwidth :: function(spot point) int {\n    return spot.x + spot.y * 100\n}\n\n"
         "main :: function() (int, outer) {\n    o := outer{}\n    o.held.spot = point { .x = 5, .y = 6 }\n    o.held.z = 7\n    return width(o.held.spot), o\n}\n"},
    };
    for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(PROGRAMS); index++)
    {
        PYCO_SCRIPT_CHECK(context, runs_alike(context, PROGRAMS[index].text, PROGRAMS[index].name));
    }
}

// A struct of `size` bytes, a field a byte, copied and made zero in a place between two others, pushed into an array,
// loaded from it and stored in it, and what stands there and beside it read after.
static bool _write_record_of(core::string_builder_t *text, uint32_t size)
{
    bool written = core::append(text, core::text("held :: struct { "));
    for (uint32_t field = 0; field < size && written; field++)
    {
        written = core::append(text, core::text(field == 0 ? "f" : ", f")) && core::append_unsigned(text, field) && core::append(text, core::text(" uint8"));
    }
    written = written && core::append(text, core::text(" }\nplace :: struct { before uint8, a held, middle uint8, b held, after uint8 }\n\nfill :: function(&mutable one held, from int) {\n"));
    for (uint32_t field = 0; field < size && written; field++)
    {
        written = core::append(text, core::text("    one.f")) && core::append_unsigned(text, field) && core::append(text, core::text(" = uint8((from + ")) && core::append_unsigned(text, field * 7 + 1) && core::append(text, core::text(") % 251)\n"));
    }
    written = written && core::append(text, core::text("}\n\nsum :: function(&one held) int {\n    total := 0\n"));
    for (uint32_t field = 0; field < size && written; field++)
    {
        written = core::append(text, core::text("    total = total * 3 % 100003 + int(one.f")) && core::append_unsigned(text, field) && core::append(text, core::text(")\n"));
    }
    return written && core::append(text, core::text("    return total\n}\n\nmain :: function() (int, int, int, int, int) {\n    kept := place { .before = 201, .middle = 202, .after = 203 }\n    fill(&mutable kept.a, 1)\n    fill(&mutable kept.b, 90)\n    all := []held{}\n"
                                                    "    for index in 0 ..< 3 {\n        all.push(if index % 2 == 0 then kept.a else kept.b)\n    }\n    kept.b = all[0]\n    all[0] = all[1]\n    all[2] = held{}\n    first := sum(kept.b)\n    kept.a = held{}\n"
                                                    "    guards := int(kept.before) * 10000 + int(kept.middle) * 100 + int(kept.after)\n    return first, sum(kept.a), sum(all[0]), sum(all[1]) + sum(all[2]), guards\n}\n")) &&
           core::append_byte(text, '\0');
}

void records_of_every_size_are_copied_whole(test::context_t *context)
{
    // plans/008-speed 06 W8: the VM copies a record of 8 to 64 bytes by a load and a store from either end, and a
    // smaller or a larger one by the library's routine: each size, past both ends of that, at places that no size
    // aligns.
    core::string_builder_t text = {.bytes = {.allocator = context->allocator}};
    for (uint32_t size = 1; size <= 80; size++)
    {
        core::clear(&text);
        PYCO_SCRIPT_REQUIRE(context, _write_record_of(&text, size));
        char name[32];
        snprintf(name, sizeof(name), "a record of %u bytes", size);
        PYCO_SCRIPT_CHECK(context, runs_alike(context, text.bytes.data, name));
    }
    core::destroy(&text.bytes);
}

// A branch whose two edges go to one block: the IR's rules allow it, though no M3 source makes one, so its body is
// built by hand over SHARED_TEXT's `shared`, whose signature, types and name it keeps. On `c`, values 2 and 3 being `a`
// and `b`, the true edge passes `first` and the false edge `second` to a block of `count` int32 parameters, which
// returns its first, or its first less its second; `results` are its returns for `c` false and true, `a` 3 and `b` 30.
struct _shared_t
{
    const char *name;
    uint32_t count;
    uint32_t first[2];
    uint32_t second[2];
    int32_t results[2];
};

static const char SHARED_TEXT[] = "shared :: function(c bool, a int, b int) int {\n    if c {\n        return a\n    }\n    return b\n}\n\nmain :: function() int {\n    return shared(true, 3, 30)\n}\n";

static bool _build_shared(ir::function_t *function, const _shared_t &shared)
{
    core::clear(&function->values);
    core::clear(&function->blocks);
    core::clear(&function->instructions);
    core::clear(&function->operands);
    core::clear(&function->edges);
    core::clear(&function->arguments);
    core::clear(&function->regions);
    source::range_t range = function->name;
    // %1-%3 the entry's `c`, `a` and `b`; %4 and %5 the block's; then the difference, its subtract's result.
    bool kept = core::push(&function->values, ir::value_row_t{}) && core::push(&function->values, ir::value_row_t{.kind = ir::value_kind_t::parameter, .type = ir::TYPE_BOOL, .owner = 0, .index = 0, .bits = 0}) &&
                core::push(&function->values, ir::value_row_t{.kind = ir::value_kind_t::parameter, .type = ir::TYPE_INT32, .owner = 0, .index = 1, .bits = 0}) &&
                core::push(&function->values, ir::value_row_t{.kind = ir::value_kind_t::parameter, .type = ir::TYPE_INT32, .owner = 0, .index = 2, .bits = 0});
    for (uint32_t index = 0; index < shared.count && kept; index++)
    {
        kept = core::push(&function->values, ir::value_row_t{.kind = ir::value_kind_t::parameter, .type = ir::TYPE_INT32, .owner = 1, .index = index, .bits = 0});
    }
    uint32_t returned = 4;
    if (shared.count == 2)
    {
        returned = function->values.count;
        kept = kept && core::push(&function->values, ir::value_row_t{.kind = ir::value_kind_t::result, .type = ir::TYPE_INT32, .owner = 1, .index = 0, .bits = 0});
    }
    // As an `if`'s: the entry a selection's header, the block its merge.
    kept = kept && core::push(&function->regions, ir::region_t{.kind = ir::region_kind_t::function, .parent = 0, .header = 0, .merge = ir::NO_BLOCK, .body = ir::NO_BLOCK, .continue_target = ir::NO_BLOCK, .exits = 0}) &&
           core::push(&function->regions, ir::region_t{.kind = ir::region_kind_t::selection, .parent = 0, .header = 0, .merge = 1, .body = ir::NO_BLOCK, .continue_target = ir::NO_BLOCK, .exits = 0});
    kept = kept && core::push(&function->blocks, ir::block_t{.first_parameter = 1, .parameter_count = 3, .first_instruction = 0, .instruction_count = 1, .region = 0, .flags = 0}) &&
           core::push(&function->blocks, ir::block_t{.first_parameter = 4, .parameter_count = shared.count, .first_instruction = 1, .instruction_count = shared.count == 2 ? 2u : 1u, .region = 0, .flags = 0});
    for (uint32_t index = 0; index < shared.count && kept; index++)
    {
        kept = core::push(&function->arguments, ir::value_t{shared.first[index]});
    }
    for (uint32_t index = 0; index < shared.count && kept; index++)
    {
        kept = core::push(&function->arguments, ir::value_t{shared.second[index]});
    }
    kept = kept && core::push(&function->edges, ir::edge_t{.target = 1, .first_argument = 0, .argument_count = shared.count}) && core::push(&function->edges, ir::edge_t{.target = 1, .first_argument = shared.count, .argument_count = shared.count});
    kept = kept && core::push(&function->operands, ir::value_t{1}) &&
           core::push(&function->instructions, ir::instruction_t{.opcode = ir::opcode_t::branch, .block = 0, .first_operand = 0, .operand_count = 1, .first_result = 0, .result_count = 0, .first_edge = 0, .edge_count = 2, .immediate = 0, .range = range});
    if (shared.count == 2)
    {
        kept = kept && core::push(&function->operands, ir::value_t{4}) && core::push(&function->operands, ir::value_t{5}) &&
               core::push(&function->instructions, ir::instruction_t{.opcode = ir::opcode_t::subtract, .block = 1, .first_operand = 1, .operand_count = 2, .first_result = returned, .result_count = 1, .first_edge = 0, .edge_count = 0, .immediate = 0, .range = range});
    }
    uint32_t first_operand = function->operands.count;
    kept = kept && core::push(&function->operands, ir::value_t{returned}) &&
           core::push(&function->instructions, ir::instruction_t{.opcode = ir::opcode_t::return_values, .block = 1, .first_operand = first_operand, .operand_count = 1, .first_result = 0, .result_count = 0, .first_edge = 0, .edge_count = 0, .immediate = 0, .range = range});
    return kept;
}

void methods_run_alike_on_bytecode(test::context_t *context)
{
    // plans/005-data 02 R2 on bytecode three ways at O0 and optimized: a method is a function whose first parameter is
    // its receiver, by address. Plain and mutable methods on locals, on fields and on `&mutable` parameters' paths; a
    // plain method on a temporary, a literal or a call's result; chains, `this` passed on and `this.other()`;
    // recursion through a method; a method's struct result, built into a declaration's slot, its receiver a call of its
    // own; a mutable method in a loop.
    struct program_row_t
    {
        const char *name;
        const char *text;
    };
    static const program_row_t PROGRAMS[] = {
        {"06's counter",
         "counter :: struct { value int, step int = 1 }\n\ncounter.next :: function() int {\n    return this.value + this.step\n}\n\ncounter.advance :: mutable function() {\n    this.value = this.next()\n}\n\n"
         "counter.set :: mutable function(value int) {\n    this.value = value\n}\n\nmain :: function() (int, counter) {\n    ticks := counter { .step = 2 }\n    ticks.set(10)\n    ticks.advance()\n    ticks.advance()\n    return ticks.value, ticks\n}\n"},
        {"on fields and paths",
         "point :: struct { x int, y int }\nline :: struct { from point, to point }\n\npoint.shift :: mutable function(amount int) {\n    this.x += amount\n    this.y -= amount\n}\n\npoint.sum :: function() int {\n    return this.x * 10 + this.y\n}\n\n"
         "line.span :: function() int {\n    return this.to.sum() - this.from.sum()\n}\n\nmain :: function() (int, int, line) {\n    l := line { .to = point { .x = 5, .y = 6 } }\n    l.from.shift(2)\n    l.to.shift(-1)\n    return l.span(), l.to.sum(), l\n}\n"},
        {"through a &mutable parameter",
         "point :: struct { x int }\n\npoint.grow :: mutable function() {\n    this.x = this.x * 2 + 1\n}\n\ntwice :: function(&mutable spot point) {\n    spot.grow()\n    spot.grow()\n}\n\nmain :: function() int {\n    p := point { .x = 1 }\n    twice(&mutable p)\n    return p.x\n}\n"},
        {"on temporaries",
         "point :: struct { x int, y int }\n\nmake :: function(n int) point {\n    return point { .x = n, .y = n + 1 }\n}\n\npoint.sum :: function() int {\n    return this.x + this.y\n}\n\n"
         "main :: function() (int, int, int) {\n    return make(3).sum(), point { .x = 7 }.sum(), point{}.sum()\n}\n"},
        {"chains and results",
         "vector :: struct { x int, y int }\n\nvector.add :: function(other vector) vector {\n    return vector { .x = this.x + other.x, .y = this.y + other.y }\n}\n\nvector.scale :: function(factor int) vector {\n    return vector { .x = this.x * factor, .y = this.y * factor }\n}\n\n"
         "main :: function() (vector, int) {\n    first := vector { .x = 1, .y = 2 }\n    second := vector { .x = 10, .y = 20 }\n    third := first.add(second).scale(2)\n    return third, first.add(second).add(first).scale(3).x\n}\n"},
        {"this passed on",
         "point :: struct { x int }\n\nwidth :: function(spot point) int {\n    return spot.x + 100\n}\n\nbump :: function(&mutable spot point) {\n    spot.x += 1\n}\n\n"
         "point.measure :: function() int {\n    return width(this) + this.double()\n}\n\npoint.double :: function() int {\n    return this.x * 2\n}\n\npoint.touch :: mutable function() {\n    bump(&mutable this)\n    this.x = width(this)\n}\n\n"
         "main :: function() (int, int) {\n    p := point { .x = 3 }\n    first := p.measure()\n    p.touch()\n    return first, p.x\n}\n"},
        {"recursion through a method",
         "node :: struct { depth int }\n\nnode.count :: function(n int) int {\n    if n == 0 {\n        return this.depth\n    }\n    return this.count(n - 1) + 1\n}\n\nmain :: function() int {\n    return node { .depth = 5 }.count(10)\n}\n"},
        {"a declaration from a method of a call",
         "point :: struct { x int, y int }\n\nmake :: function(n int) point {\n    return point { .x = n, .y = n * 2 }\n}\n\npoint.swapped :: function() point {\n    return point { .x = this.y, .y = this.x }\n}\n\n"
         "main :: function() (int, int) {\n    p := make(4).swapped()\n    return p.x, p.y\n}\n"},
        {"a mutable method in a loop",
         "total :: struct { sum int, count int }\n\ntotal.add :: mutable function(value int) {\n    this.sum += value\n    this.count++\n}\n\nmain :: function() (int, int) {\n    t := total{}\n    for index in 0 ..< 5 {\n        t.add(index * index)\n    }\n    return t.sum, t.count\n}\n"},
        {"a mutable method under a defer",
         "point :: struct { x int }\n\npoint.grow :: mutable function() {\n    this.x += 10\n}\n\nrun :: function() point {\n    p := point { .x = 1 }\n    defer {\n        p.grow()\n    }\n    p.grow()\n    return p\n}\n\nmain :: function() int {\n    return run().x\n}\n"},
    };
    for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(PROGRAMS); index++)
    {
        PYCO_SCRIPT_CHECK(context, runs_alike(context, PROGRAMS[index].text, PROGRAMS[index].name));
    }
}

void distinct_types_run_alike_on_bytecode(test::context_t *context)
{
    // plans/005-data 02 R4, R6 on bytecode three ways at O0 and optimized: a distinct type is its representation below
    // the checker, so nothing new is in the bytecode (R2); its operators and own functions, a distinct scalar's
    // methods with their receivers by value and written back, a distinct struct on its base's record, aliases.
    struct program_row_t
    {
        const char *name;
        const char *text;
    };
    static const program_row_t PROGRAMS[] = {
        {"16's meters",
         "meters :: distinct float\nseconds :: distinct float\ntile_index :: int\n\nseconds.milliseconds :: function() float {\n    return float(this) * 1000.0\n}\n\n"
         "speed :: function(distance meters, time seconds) float {\n    return float(distance) / float(time)\n}\n\n"
         "main :: function() (float, meters, int, float) {\n    run := meters(100.0)\n    run += meters(10.0)\n    first := tile_index(3)\n    return speed(run, seconds(10.0)), run * 2.0, first + 1, seconds(0.25).milliseconds()\n}\n"},
        {"a mutable method on a distinct scalar, through a path and a parameter",
         "tile :: distinct int\nspot :: struct { at tile, count int }\n\ntile.step :: mutable function(by_much tile) {\n    this = wrapping_add(this, by_much)\n}\n\ntile.doubled :: function() tile {\n    return this * 2\n}\n\n"
         "twice :: function(&mutable t tile) {\n    t.step(tile(1))\n    t.step(t.doubled())\n}\n\n"
         "main :: function() (int, int, int) {\n    s := spot { .at = tile(2), .count = 5 }\n    s.at.step(tile(3))\n    local := tile(1)\n    twice(&mutable local)\n    local.step(tile(10))\n    return int(s.at), int(local), int(tile(4).doubled().doubled())\n}\n"},
        {"a distinct struct",
         "point :: struct { x int, y int = 2 }\n\npoint.sum :: function() int {\n    return this.x + this.y\n}\n\npose :: distinct point\n\npose.shift :: mutable function(by_much int) {\n    this.x += by_much\n}\n\n"
         "main :: function() (int, int, bool) {\n    p := pose { .x = 1 }\n    p.shift(10)\n    q := pose(point { .x = 11 })\n    return point(p).sum(), p.y, p == q\n}\n"},
        {"an alias of a struct converting a distinct struct (AQ99)",
         "point :: struct { x int, y int }\nspot :: point\npose :: distinct point\n\nmain :: function() (int, int, int) {\n    q := pose { .x = 3 }\n    back := pose(spot { .x = 4, .y = 5 })\n    return spot(q).x, spot(back).y + point(q).y, spot(pose(spot(back))).x\n}\n"},
        {"aliases",
         "point :: struct { x int }\npt :: point\ncount :: int\nnumber :: count\n\nmake :: function(n number) pt {\n    return pt { .x = n }\n}\n\nmain :: function() (count, int) {\n    p := make(4)\n    return p.x + count(1), pt{}.x\n}\n"},
        {"a distinct type's own operations",
         "tile :: distinct int\nflag :: distinct bool\n\nmain :: function() (int, int, bool, int) {\n    t := tile(-7)\n    u := min(t, tile(3)) + max(t, 1) + abs(t) + clamp(t, 0, 9) + rotate_left(tile(1), 3) + saturating_sub(tile(2), 5)\n    f := flag(t < tile(0)) && flag(true)\n    return int(u), int(-t), bool(!f), int(t << 1)\n}\n"},
    };
    for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(PROGRAMS); index++)
    {
        PYCO_SCRIPT_CHECK(context, runs_alike(context, PROGRAMS[index].text, PROGRAMS[index].name));
    }
}

void enums_and_matches_run_alike_on_bytecode(test::context_t *context)
{
    // plans/005-data 03 R3, R9 on bytecode three ways at O0 and optimized: an enum without payloads is its underlying
    // integer below the checker; `priority(n)` checks its value by a range for a dense set and by a `switch` for a
    // sparse one, trapping through the `trap` row's `conversion_out_of_range` (U2); a `match` is a `switch` when its
    // arms test one value each, else a chain of tests, its default its last arm; `is` is one test.
    struct program_row_t
    {
        const char *name;
        const char *text;
    };
    static const program_row_t PROGRAMS[] = {
        {"07's priority",
         "priority :: enum { low = 1, normal = 5, high = 10 }\n\nmain :: function() (int, priority, priority) {\n    level := priority(5)\n    return int(priority.high), level, priority{}\n}\n"},
        {"a sparse conversion that traps",
         "priority :: enum { low = 1, normal = 5, high = 10 }\n\nmain :: function() priority {\n    value := 7\n    return priority(value)\n}\n"},
        {"a dense conversion, and one that traps past it",
         "layer :: enum uint8 { ground, water, air }\n\nlift :: function(n int) layer {\n    return layer(n)\n}\n\nmain :: function() (layer, int) {\n    total := 0\n    for index in 0 ..< 3 {\n        total += int(lift(index))\n    }\n    return lift(2), int(lift(total))\n}\n"},
        {"a match on an enum, as a switch",
         "step :: enum { north, east = 7, south, west = 9, up, down = 20 }\n\nturn :: function(s step) step {\n    return match s {\n        .north => step.east\n        .east => step.south\n        .south => step.west\n        .west => step.up\n        .up => step.down\n        .down => step.north\n    }\n}\n\n"
         "main :: function() (int, step) {\n    s := step.north\n    total := 0\n    for index in 0 ..< 9 {\n        s = turn(s)\n        match s {\n            .west => total += 100\n            .down => {\n                total += 1\n            }\n            _ => total += int(s)\n        }\n    }\n    return total, s\n}\n"},
        {"a match on integers, by ranges, constants and gaps",
         "classify :: function(value int) int {\n    return match value {\n        -1 => 10\n        0 => 20\n        1 ..= 3 => 30\n        'a' ..= 'z' => 40\n        _ => 50\n    }\n}\n\nhalf :: function(value uint8) int {\n    return match value {\n        0 ..< 128 => 1\n        128 ..= 255 => 2\n    }\n}\n\n"
         "wide :: function(value int64) int {\n    return match value {\n        -9223372036854775808 ..= -1 => -1\n        0 => 0\n        1 ..= 9223372036854775807 => 1\n    }\n}\n\n"
         "main :: function() (int, int, int, int) {\n    total := 0\n    for index in -3 ..< 120 {\n        total += classify(index)\n    }\n    return total, half(uint8(5)) + half(uint8(200)), wide(int64.MINIMUM) + wide(int64(0)) * 10, wide(int64.MAXIMUM)\n}\n"},
        {"a match on bools, its arms' statements",
         "main :: function() int {\n    total := 0\n    for index in 0 ..< 4 {\n        match index % 2 == 0 {\n            true => total += 10\n            false => {\n                total += 1\n            }\n        }\n    }\n    count := 0\n    while true {\n        count += 1\n        match count {\n            5 => break\n            2 => continue\n            _ => total += count\n        }\n    }\n    return total\n}\n"},
        {"is, in conditions and as values",
         "priority :: enum { low, normal, high }\n\nmain :: function() (int, bool, bool) {\n    p := priority.low\n    total := 0\n    while p is .low || p is .normal {\n        total += 1\n        p = if p is .low then priority.normal else priority.high\n    }\n    count := 3\n    return total, count is 1 ..= 3, p is .low\n}\n"},
        {"methods on an enum, written back through a field",
         "priority :: enum uint8 { low, high = 7 }\nplan :: struct { level priority, count int }\n\npriority.raise :: mutable function() {\n    this = priority.high\n}\n\npriority.weight :: function() int {\n    return int(this) + 1\n}\n\n"
         "main :: function() (int, int, priority) {\n    p := plan{}\n    p.level.raise()\n    q := priority.low\n    q.raise()\n    return p.level.weight(), priority.low.weight(), q\n}\n"},
        // Patterns joined by `|` (005/04 R15): a chain, a switch of points to one arm, a payload bound by either of two
        // cases in a match and in an `if`'s `is`, and an `is` of alternatives as a value.
        // A match of one arm taking every value, a construct in it (005/04-2).
        {"a match of one arm", "kind :: enum { x, y, z }\n\nmain :: function() (int, int, int) {\n    n := 2\n    a := match n {\n        _ => (if n > 1 then 10 else 20)\n    }\n    b := match kind(n) {\n        .x | .y | .z => (if n > 5 then 1 else 2)\n    }\n    c := 0\n    match n {\n        _ => {\n            if n > 0 {\n                c = 7\n            }\n        }\n    }\n    return a, b, c\n}\n"},
        {"alternatives", "token :: enum { a(n int), b(n int), c, d }\nkind :: enum { x, y, z, w }\n\nclassify :: function(ch uint8) int {\n    return match ch {\n        'a' ..= 'z' | 'A' ..= 'Z' | '_' => 1\n        '0' ..= '9' => 2\n        _ => 0\n    }\n}\n\npick :: function(k kind) int {\n    return match k {\n        .x | .z => 10\n        .y => 20\n        .w => 30\n    }\n}\n\nvalue :: function(t token) int {\n    return match t {\n        .a(n) | .b(n) => n\n        .c | .d => -1\n    }\n}\n\nheld :: function(t token) int {\n    total := 0\n    if t is .b(n) | .a(n) {\n        total = n * 10\n    }\n    return total\n}\n\nmain :: function() (int, int, int, int, int, int, int, int, int, int, int, bool) {\n    return classify('q'), classify('Q'), classify('5'), classify('-'), pick(kind.z), pick(kind.y), value(token.b(7)), value(token.a(3)), value(token.d), held(token.a(4)), held(token.c), token.c is .c | .d\n}\n"},
        {"a distinct enum and an alias, compared",
         "priority :: enum { low, high }\nrank :: distinct priority\nlevel :: priority\n\nmain :: function() (bool, bool, int) {\n    r := rank.high\n    l := level.low\n    return priority(r) == priority.high, l != level.high, match r {\n        .low => 1\n        .high => 2\n    }\n}\n"},
        // A payload's struct built in place (AQ111, AQ112): a literal whose field does not fold, a call's struct and a
        // ternary of one, each copied into its field, never a call's result address there.
        {"payloads of literals, calls and ternaries",
         "point :: struct { x int, y int }\nwrapper :: struct { p point }\nshape :: enum { dot(at point, size int), pair(size int, at point), held(w wrapper) }\n\n"
         "make :: function(n int) point {\n    return point { .x = n, .y = n + 1 }\n}\n\n"
         "main :: function() (shape, shape, shape, shape, shape) {\n    n := 3\n    return shape.dot(point { .x = n, .y = 4 }, 7), shape.pair(7, point { .x = n }), shape.held(wrapper { .p = point { .x = n } }), shape.pair(7, make(n)), "
         "shape.pair(8, if n > 0 then make(n) else point{})\n}\n"},
    };
    for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(PROGRAMS); index++)
    {
        PYCO_SCRIPT_CHECK(context, runs_alike(context, PROGRAMS[index].text, PROGRAMS[index].name));
    }
}

void a_branch_with_both_edges_to_one_block_runs_alike(test::context_t *context)
{
    // Whichever stub the landing gives an edge, each is held by the verifier, generated alike with the structural
    // check, and run on bytecode against the IR with `c` false and true, so each edge's code runs, and on the VM
    // against the evaluator.
    static const _shared_t SHARED[] = {
        {"both edges passing the same argument", 1, {2, 0}, {2, 0}, {3, 3}},
        // One edge's argument is the block's register and the other's a move, through a stub.
        {"the edges passing different arguments", 1, {2, 0}, {3, 0}, {30, 3}},
        // The other edge's moves a cycle, through the temporary.
        {"two parameters crossed", 2, {2, 3}, {3, 2}, {27, -27}},
    };
    const interpreter::limits_t limits = {.recursion_limit = 64, .step_budget = 10000};
    for (const _shared_t &shared : SHARED)
    {
        built_program_t built = {};
        build_text(context->allocator, SHARED_TEXT, &built);
        PYCO_SCRIPT_REQUIRE(context, built.built);
        uint32_t index = 0;
        while (index < built.ir.functions.count && !core::equal(source::text(&built.registry, built.ir.functions.data[index].name), core::text("shared")))
        {
            index++;
        }
        PYCO_SCRIPT_REQUIRE(context, index < built.ir.functions.count && _build_shared(&built.ir.functions.data[index], shared));
        core::string_builder_t message = {.bytes = {.allocator = context->allocator}};
        bool alike = ir::verify(&built.ir, index, &message) == ir::verified_t::held;
        bytecode::verified_program_t program = {};
        alike = alike && differential::generates_alike(context->allocator, &built.ir, &built.registry, &program, &message) == differential::compared_t::alike;
        for (uint32_t truth = 0; truth < 2 && alike; truth++)
        {
            const uint64_t arguments[3] = {truth, 3, 30};
            interpreter::outcome_t expected = {.allocator = context->allocator};
            core::tracking_allocator_t evaluated = {.parent = context->allocator, .limit_bytes = differential::RUN_BYTES_MOST};
            evaluator::outcome_t outcome = {.allocator = context->allocator};
            alike = interpreter::run(&built.ir, index, {.data = arguments, .count = 3}, limits, &expected) == interpreter::ran_t::ran &&
                    differential::run_evaluator(&evaluated, bytecode::program(&program), index, {.data = arguments, .count = 3}, {.recursion_limit = limits.recursion_limit, .step_budget = limits.step_budget}, &outcome, evaluator::mode_t::checking) == evaluator::ran_t::ran &&
                    differential::same(&expected, &outcome, &message) && expected.results.count == 1 && static_cast<int32_t>(expected.results.data[0]) == shared.results[truth] &&
                    differential::vm_alike(context->allocator, &program, index, {.data = arguments, .count = 3}, {.recursion_limit = limits.recursion_limit, .step_budget = limits.step_budget}, &outcome, core::peak_bytes(&evaluated), &message) ==
                        differential::compared_t::alike;
            interpreter::destroy(&expected);
            evaluator::destroy(&outcome);
            core::destroy(&evaluated);
        }
        if (!alike)
        {
            printf("%s: not alike: %.*s\n", shared.name, static_cast<int>(message.bytes.count), message.bytes.data);
        }
        PYCO_SCRIPT_CHECK(context, alike);
        bytecode::destroy(&program);
        core::destroy(&message.bytes);
        destroy(&built);
    }
}

// An IR run's outcome and a bytecode run's alike: `main`'s one int32 result, 1, or `trap` at 3-5 in function 0, after 4
// steps at depth 2.
static bool _outcomes(interpreter::outcome_t *ir, evaluator::outcome_t *bytecode, ir::trap_t trap)
{
    ir->trap = trap;
    bytecode->trap = static_cast<bytecode::trap_t>(static_cast<uint32_t>(trap));
    ir->range = bytecode->range = {.start = {3}, .end = {5}};
    ir->function = bytecode->function = 0;
    ir->steps = bytecode->steps = 4;
    ir->deepest = bytecode->deepest = 2;
    return trap != ir::trap_t::none ||
           (core::push(&ir->results, uint64_t{1}) && core::push(&ir->types, ir::TYPE_INT32) && core::push(&bytecode->results, uint64_t{1}) && core::push(&bytecode->types, bytecode::type_t::int32));
}

void a_bytecode_run_is_alike_only_whole(test::context_t *context)
{
    // R10, as the IR's two runs are held: a bytecode run ends as the IR's only with the same trap at the same range in
    // the same function, or the same results of the same types, after as many steps and at the same depth. Each
    // difference alone makes them unlike, and says what it is.
    const uint32_t CHANGES = 11;
    for (uint32_t change = 0; change < CHANGES; change++)
    {
        bool trapped = change >= 7;
        interpreter::outcome_t ir = {.allocator = context->allocator};
        evaluator::outcome_t bytecode = {.allocator = context->allocator};
        PYCO_SCRIPT_REQUIRE(context, _outcomes(&ir, &bytecode, trapped ? ir::trap_t::integer_overflow : ir::trap_t::none));
        switch (change)
        {
        case 1:
            bytecode.steps++;
            break;
        case 2:
            bytecode.deepest++;
            break;
        case 3:
            bytecode.results.data[0] = 2;
            break;
        case 4:
            bytecode.types.data[0] = bytecode::type_t::uint32;
            break;
        case 5:
            PYCO_SCRIPT_REQUIRE(context, core::push(&bytecode.results, uint64_t{1}) && core::push(&bytecode.types, bytecode::type_t::int32));
            break;
        case 6:
            bytecode.trap = bytecode::trap_t::integer_overflow;
            break;
        case 8:
            bytecode.range.end._value++;
            break;
        case 9:
            bytecode.function = 1;
            break;
        case 10:
            bytecode.range.start._value--;
            break;
        default:
            break;
        }
        core::string_builder_t difference = {.bytes = {.allocator = context->allocator}};
        bool alike = differential::same(&ir, &bytecode, &difference);
        bool expected = change == 0 || change == 7;
        if (alike != expected || (!alike && difference.bytes.count == 0))
        {
            printf("change %u: alike %u, %.*s\n", change, alike, static_cast<int>(difference.bytes.count), difference.bytes.data);
        }
        PYCO_SCRIPT_CHECK(context, alike == expected && (alike || difference.bytes.count > 0));
        core::destroy(&difference.bytes);
        evaluator::destroy(&bytecode);
        interpreter::destroy(&ir);
    }
}

// ---- R7's tests in existing rows (plans/005-data 04 R7, R16) -------------------------------------------------------

struct _integer_type_t
{
    const char *name;
    uint32_t width;
    bool is_signed;
};

static const _integer_type_t _INTEGERS[] = {{"int8", 8, true},   {"int16", 16, true},   {"int32", 32, true},   {"int64", 64, true},
                                            {"uint8", 8, false}, {"uint16", 16, false}, {"uint32", 32, false}, {"uint64", 64, false}};

// A type's edges, as `T(n)` or its extremes: either end and one past it, around 0, and around the square root of its
// range, where a product starts to overflow.
static bool _integer_edges(core::string_builder_t *out, const _integer_type_t &type)
{
    uint32_t half = type.width / 2;
    bool written = core::append(out, core::text("edge :: function(i int) ")) && core::append(out, core::text(type.name)) && core::append(out, core::text(" {\n    return match i {\n"));
    uint32_t arm = 0;
    auto value = [&](bool negative, uint64_t magnitude) {
        written = written && core::append(out, core::text("        ")) && core::append_unsigned(out, arm++) && core::append(out, core::text(" => ")) && core::append(out, core::text(type.name)) && core::append(out, core::text("(")) &&
                  (!negative || core::append(out, core::text("-"))) && core::append_unsigned(out, magnitude) && core::append(out, core::text(")\n"));
    };
    auto extreme = [&](const char *which) {
        written = written && core::append(out, core::text("        ")) && core::append_unsigned(out, arm++) && core::append(out, core::text(" => ")) && core::append(out, core::text(type.name)) && core::append(out, core::text(".")) &&
                  core::append(out, core::text(which)) && core::append(out, core::text("\n"));
    };
    uint64_t maximum = type.is_signed ? (type.width == 64 ? uint64_t{INT64_MAX} : (uint64_t{1} << (type.width - 1)) - 1) : (type.width == 64 ? UINT64_MAX : (uint64_t{1} << type.width) - 1);
    extreme("MINIMUM");
    extreme("MAXIMUM");
    value(false, 0);
    value(false, 1);
    value(false, 2);
    value(false, maximum - 1);
    value(false, uint64_t{1} << (half - (type.is_signed ? 1 : 0)));
    value(false, (uint64_t{1} << (half - (type.is_signed ? 1 : 0))) - 1);
    value(false, (uint64_t{1} << (half - (type.is_signed ? 1 : 0))) + 1);
    value(false, maximum / 2);
    value(false, maximum / 2 + 1);
    if (type.is_signed)
    {
        value(true, 1);
        value(true, 2);
        value(true, maximum);
        value(true, uint64_t{1} << (half - 1));
        value(true, (uint64_t{1} << (half - 1)) + 1);
        value(true, maximum / 2 + 1);
    }
    written = written && core::append(out, core::text("        _ => ")) && core::append(out, core::text(type.name)) && core::append(out, core::text("(3)\n    }\n}\n\n"));
    // The count of edges, the default's included.
    return written && core::append(out, core::text("EDGES :: ")) && core::append_unsigned(out, arm + 1) && core::append(out, core::text("\n\n"));
}

// `checked_add`, `checked_sub`, `checked_mul` and `checked_neg` of every pair of edges: each one's `none`s counted and
// its values folded into a checksum.
static bool _arithmetic_program(core::string_builder_t *out, const _integer_type_t &type)
{
    core::clear(out);
    bool written = _integer_edges(out, type) && core::append(out, core::text("fold :: function(total int64, maybe ?")) && core::append(out, core::text(type.name)) &&
                   core::append(out, core::text(", &mutable nones int) int64 {\n    if v := maybe {\n        return wrapping_add(wrapping_mul(total, 31), wrapping_convert[int64](v))\n    }\n    nones++\n    return wrapping_mul(total, 37)\n}\n\n"));
    written = written && core::append(out, core::text("main :: function() (int64, int, int64, int, int64, int, int64, int) {\n    a_total := int64(0)\n    s_total := int64(0)\n    m_total := int64(0)\n    n_total := int64(0)\n"
                                                      "    a_nones := 0\n    s_nones := 0\n    m_nones := 0\n    n_nones := 0\n    for i in 0 ..< EDGES {\n        a := edge(i)\n        n_total = fold(n_total, checked_neg(a), &mutable n_nones)\n"
                                                      "        for j in 0 ..< EDGES {\n            b := edge(j)\n            a_total = fold(a_total, checked_add(a, b), &mutable a_nones)\n            s_total = fold(s_total, checked_sub(a, b), &mutable s_nones)\n"
                                                      "            m_total = fold(m_total, checked_mul(a, b), &mutable m_nones)\n        }\n    }\n    return a_total, a_nones, s_total, s_nones, m_total, m_nones, n_total, n_nones\n}\n"));
    return written;
}

// `checked_convert[T]` of every edge of an integer type into each integer type.
static bool _integer_conversions_program(core::string_builder_t *out, const _integer_type_t &type)
{
    core::clear(out);
    bool written = _integer_edges(out, type);
    for (const _integer_type_t &target : _INTEGERS)
    {
        written = written && core::append(out, core::text("to_")) && core::append(out, core::text(target.name)) && core::append(out, core::text(" :: function(total int64, x ")) && core::append(out, core::text(type.name)) &&
                  core::append(out, core::text(", &mutable nones int) int64 {\n    if v := checked_convert[")) && core::append(out, core::text(target.name)) &&
                  core::append(out, core::text("](x) {\n        return wrapping_add(wrapping_mul(total, 31), wrapping_convert[int64](v))\n    }\n    nones++\n    return wrapping_mul(total, 37)\n}\n\n"));
    }
    written = written && core::append(out, core::text("main :: function() (int64, int) {\n    total := int64(0)\n    nones := 0\n    for i in 0 ..< EDGES {\n        x := edge(i)\n"));
    for (const _integer_type_t &target : _INTEGERS)
    {
        written = written && core::append(out, core::text("        total = to_")) && core::append(out, core::text(target.name)) && core::append(out, core::text("(total, x, &mutable nones)\n"));
    }
    return written && core::append(out, core::text("    }\n    return total, nones\n}\n"));
}

// `checked_convert[T]` of a float's edges into each integer type: NaN, the infinities, each target's bounds and the
// floats either side of them, and fractions, as core's truncation reads them.
static bool _float_conversions_program(core::string_builder_t *out, const char *type)
{
    core::clear(out);
    static const char *const EDGES[] = {"0.0", "-0.0", "0.5", "-0.5", "0.999", "-0.999", "1.0", "-1.0", "1.5", "-1.5", "127.0", "127.9", "128.0", "-128.0", "-128.9", "-129.0", "255.0", "255.9", "256.0", "32767.0", "32768.0", "-32768.0",
                                        "-32769.0", "65535.0", "65536.0", "2147483520.0", "2147483647.0", "2147483648.0", "-2147483648.0", "-2147483649.0", "-2147483904.0", "4294967295.0", "4294967296.0",
                                        "9223372036854774784.0", "9223372036854775808.0", "-9223372036854775808.0", "-9223372036854777856.0", "18446744073709549568.0", "18446744073709551616.0", "1.0e30", "-1.0e30"};
    bool written = core::append(out, core::text("edge :: function(i int) ")) && core::append(out, core::text(type)) && core::append(out, core::text(" {\n    zero := ")) && core::append(out, core::text(type)) &&
                   core::append(out, core::text("(0.0)\n    return match i {\n        0 => zero / zero\n        1 => 1.0 / zero\n        2 => -1.0 / zero\n"));
    uint32_t arm = 3;
    for (const char *edge : EDGES)
    {
        written = written && core::append(out, core::text("        ")) && core::append_unsigned(out, arm++) && core::append(out, core::text(" => ")) && core::append(out, core::text(type)) && core::append(out, core::text("(")) &&
                  core::append(out, core::text(edge)) && core::append(out, core::text(")\n"));
    }
    written = written && core::append(out, core::text("        _ => zero\n    }\n}\n\nEDGES :: ")) && core::append_unsigned(out, arm + 1) && core::append(out, core::text("\n\n"));
    for (const _integer_type_t &target : _INTEGERS)
    {
        written = written && core::append(out, core::text("to_")) && core::append(out, core::text(target.name)) && core::append(out, core::text(" :: function(total int64, x ")) && core::append(out, core::text(type)) &&
                  core::append(out, core::text(", &mutable nones int) int64 {\n    if v := checked_convert[")) && core::append(out, core::text(target.name)) &&
                  core::append(out, core::text("](x) {\n        return wrapping_add(wrapping_mul(total, 31), wrapping_convert[int64](v))\n    }\n    nones++\n    return wrapping_mul(total, 37)\n}\n\n"));
    }
    written = written && core::append(out, core::text("main :: function() (int64, int) {\n    total := int64(0)\n    nones := 0\n    for i in 0 ..< EDGES {\n        x := edge(i)\n"));
    for (const _integer_type_t &target : _INTEGERS)
    {
        written = written && core::append(out, core::text("        total = to_")) && core::append(out, core::text(target.name)) && core::append(out, core::text("(total, x, &mutable nones)\n"));
    }
    return written && core::append(out, core::text("    }\n    return total, nones\n}\n"));
}

// What gives a value of an integer type, of one of its edges `x`, each with no trap: `x` as it stands, and every row
// that a type of 8 or 16 bits has (008/01 L1), whose result is known by the type that the row names.
static const char *const _GIVEN[] = {"x", "x / 3", "x % 5", "x / 3 + x / 5", "x / 3 - x / 5", "x / 3 * 2", "x / 3 + 1", "x / 3 + 2 - 1", "abs(x / 3)", "wrapping_add(x, x)", "wrapping_sub(x, 77)", "wrapping_mul(x, 3)", "wrapping_neg(x)", "~x", "x << 3", "x >> 2", "x & 29", "x | 9", "x ^ 5", "-(x / 3)"};

// `-` alone traps on what an unsigned type holds, so its way, the last, is a signed type's.
static uint32_t _ways_of(const _integer_type_t &type)
{
    return PYCO_SCRIPT_COUNT_OF(_GIVEN) - (type.is_signed ? 0 : 1);
}

static bool _append(core::string_builder_t *out, const char *const *pieces, uint32_t count)
{
    bool written = true;
    for (uint32_t piece = 0; piece < count; piece++)
    {
        written = written && core::append(out, core::text(pieces[piece]));
    }
    return written;
}

// Each edge of `type`, given each way, into `target` by the three conversions, the one that traps only where
// `checked_convert` says that it gives a value; each result folded as it stands and as an operand of its own type.
static bool _every_conversion_program(core::string_builder_t *out, const _integer_type_t &type, const _integer_type_t &target)
{
    core::clear(out);
    bool written = _integer_edges(out, type) && core::append(out, core::text("mix :: function(total int64, one int64, other int64) int64 {\n    return wrapping_add(wrapping_mul(wrapping_add(wrapping_mul(total, 31), one), 37), other)\n}\n\n"));
    for (uint32_t way = 0; way < _ways_of(type); way++)
    {
        const char *const pieces[] = {" :: function(before int64, x ", type.name, ") int64 {\n    y := ", _GIVEN[way], "\n    total := before\n    low := saturating_convert[", target.name, "](y)\n    total = mix(total, wrapping_convert[int64](low), wrapping_convert[int64](low % 7))\n    bits := wrapping_convert[",
                                      target.name, "](y)\n    total = mix(total, wrapping_convert[int64](bits), wrapping_convert[int64](bits % 7))\n    if held := checked_convert[", target.name, "](y) {\n        whole := ", target.name,
                                      "(y)\n        total = mix(total, wrapping_convert[int64](whole), wrapping_convert[int64](whole % 7 + held % 5))\n    }\n    return total\n}\n\n"};
        written = written && core::append(out, core::text("way_")) && core::append_unsigned(out, way) && _append(out, pieces, PYCO_SCRIPT_COUNT_OF(pieces));
    }
    written = written && core::append(out, core::text("main :: function() int64 {\n    total := int64(0)\n    for i in 0 ..< EDGES {\n        x := edge(i)\n"));
    for (uint32_t way = 0; way < _ways_of(type); way++)
    {
        written = written && core::append(out, core::text("        total = way_")) && core::append_unsigned(out, way) && core::append(out, core::text("(total, x)\n"));
    }
    return written && core::append(out, core::text("    }\n    return total\n}\n")) && core::append_byte(out, '\0');
}

// `target(y)` of the edges of `type` from one on, each given one way: a trap at the first that it doesn't hold.
static bool _failing_program(core::string_builder_t *out, const _integer_type_t &type, const _integer_type_t &target, const char *way, const char *first)
{
    core::clear(out);
    const char *const pieces[] = {"to :: function(x ", type.name, ") ", target.name, " {\n    return ", target.name, "(", way, ")\n}\n\nmain :: function() int64 {\n    total := int64(0)\n    for i in ", first,
                                  " ..< EDGES {\n        total = wrapping_add(total, wrapping_convert[int64](to(edge(i))))\n    }\n    return total\n}\n"};
    return _integer_edges(out, type) && _append(out, pieces, PYCO_SCRIPT_COUNT_OF(pieces)) && core::append_byte(out, '\0');
}

void conversions_of_every_edge_run_alike_on_bytecode(test::context_t *context)
{
    // A conversion is left out only where it gives its operand's own value (plans/008-speed 04 U13), so each integer
    // type into each other by each of the three, of values at the type's edges and of what its rows give of them, is
    // held to the IR's; and `T(x)` from the least, the largest and -1 on, whose trap and place are the IR's.
    core::string_builder_t text = {.bytes = {.allocator = context->allocator}};
    core::string_builder_t name = {.bytes = {.allocator = context->allocator}};
    static const char *const FIRSTS[] = {"0", "1", "11"}; // `_integer_edges`' own order: a signed type's -1 the last
    static const char *const WAYS[] = {"x", "x / 3"};
    for (uint32_t pair = 0; pair < PYCO_SCRIPT_COUNT_OF(_INTEGERS) * PYCO_SCRIPT_COUNT_OF(_INTEGERS); pair++)
    {
        const _integer_type_t &type = _INTEGERS[pair / PYCO_SCRIPT_COUNT_OF(_INTEGERS)];
        const _integer_type_t &target = _INTEGERS[pair % PYCO_SCRIPT_COUNT_OF(_INTEGERS)];
        if (&type == &target)
        {
            continue;
        }
        const char *const said[] = {type.name, " to ", target.name};
        core::clear(&name);
        PYCO_SCRIPT_REQUIRE(context, _append(&name, said, PYCO_SCRIPT_COUNT_OF(said)) && core::append_byte(&name, '\0'));
        PYCO_SCRIPT_REQUIRE(context, _every_conversion_program(&text, type, target));
        PYCO_SCRIPT_CHECK(context, runs_alike(context, text.bytes.data, name.bytes.data));
        for (uint32_t failing = 0; failing < PYCO_SCRIPT_COUNT_OF(WAYS) * (type.is_signed ? 3 : 2); failing++)
        {
            PYCO_SCRIPT_REQUIRE(context, _failing_program(&text, type, target, WAYS[failing % PYCO_SCRIPT_COUNT_OF(WAYS)], FIRSTS[failing / PYCO_SCRIPT_COUNT_OF(WAYS)]));
            PYCO_SCRIPT_CHECK(context, runs_alike(context, text.bytes.data, name.bytes.data));
        }
    }
    core::destroy(&text.bytes);
    core::destroy(&name.bytes);
}

void checked_functions_run_alike_on_bytecode(test::context_t *context)
{
    // R7's tests in existing rows (R16), held to the IR's, whose meaning is core's: at every integer type, each of
    // `checked_add`, `checked_sub`, `checked_mul` and `checked_neg` of every pair of its edges, and `checked_convert`
    // of every edge of every integer and float type into every integer type, each run's `none`s counted and its values
    // folded into a checksum, at O0 and optimized.
    core::string_builder_t text = {.bytes = {.allocator = context->allocator}};
    core::string_builder_t name = {.bytes = {.allocator = context->allocator}};
    for (const _integer_type_t &type : _INTEGERS)
    {
        PYCO_SCRIPT_REQUIRE(context, _arithmetic_program(&text, type) && core::append_byte(&text, '\0'));
        core::clear(&name);
        PYCO_SCRIPT_REQUIRE(context, core::append(&name, core::text("checked arithmetic at ")) && core::append(&name, core::text(type.name)) && core::append_byte(&name, '\0'));
        PYCO_SCRIPT_CHECK(context, runs_alike(context, text.bytes.data, name.bytes.data));
        PYCO_SCRIPT_REQUIRE(context, _integer_conversions_program(&text, type) && core::append_byte(&text, '\0'));
        core::clear(&name);
        PYCO_SCRIPT_REQUIRE(context, core::append(&name, core::text("checked conversions from ")) && core::append(&name, core::text(type.name)) && core::append_byte(&name, '\0'));
        PYCO_SCRIPT_CHECK(context, runs_alike(context, text.bytes.data, name.bytes.data));
    }
    // An empty optional of an enum no case of which is 0, a constant, as the loader's rule holds it: all zero (R5).
    PYCO_SCRIPT_CHECK(context, runs_alike(context,
                                          "priority :: enum { low = 1, normal = 5, high = 10 }\nNOTHING :: checked_convert[priority](7)\n\n"
                                          "main :: function() (?priority, ?priority, int) {\n    return ?priority{}, NOTHING, int(NOTHING ?? priority.high)\n}\n",
                                          "an enum's empty optional, a constant"));
    static const char *const FLOATS[] = {"float32", "float64"};
    for (const char *type : FLOATS)
    {
        PYCO_SCRIPT_REQUIRE(context, _float_conversions_program(&text, type) && core::append_byte(&text, '\0'));
        core::clear(&name);
        PYCO_SCRIPT_REQUIRE(context, core::append(&name, core::text("checked conversions from ")) && core::append(&name, core::text(type)) && core::append_byte(&name, '\0'));
        PYCO_SCRIPT_CHECK(context, runs_alike(context, text.bytes.data, name.bytes.data));
    }
    core::destroy(&text.bytes);
    core::destroy(&name.bytes);
}

void optionals_run_alike_on_bytecode(test::context_t *context)
{
    // plans/005-data 04 R2-R5 on bytecode three ways at O0 and optimized: an optional's record, its payload and its
    // presence byte; the wrapping, a call's struct included (AQ112); `??`, `?.` on a field and a mutable method, `if
    // :=`, the guard, `try` and `must`, its trap through the `trap` row's `none_unwrapped`; equality by presence, then
    // value.
    struct program_row_t
    {
        const char *name;
        const char *text;
    };
    static const program_row_t PROGRAMS[] = {
        {"08's find_index",
         "find_index :: function(target int) ?int {\n    for index in 0 ..< 10 {\n        if index * index == target {\n            return index\n        }\n    }\n    return none\n}\n\n"
         "main :: function() (int, int, bool, ?int) {\n    root := find_index(49) ?? -1\n    missing := find_index(50) ?? -1\n    found := false\n    if value := find_index(16) {\n        found = value == 4\n    }\n"
         "    return root, missing, found, find_index(81)\n}\n"},
        {"a call's struct wrapped, and ?. on a field and a mutable method",
         "point :: struct { x int, y int }\n\npoint.grow :: mutable function() {\n    this.x += 10\n}\n\nmake :: function(n int) point {\n    return point { .x = n, .y = n * 2 }\n}\n\n"
         "main :: function() (?point, ?point, ?int, int) {\n    a := ?point{}\n    a = make(3)\n    n := 5\n    b := if n > 4 then make(n) else ?point{}\n    b?.grow()\n    c := ?point{}\n    c?.grow()\n    return a, b, b?.y, c?.x ?? -1\n}\n"},
        {"the guard, try and equality",
         "half :: function(value int) ?int {\n    if value % 2 != 0 {\n        return none\n    }\n    return value / 2\n}\n\nquarter :: function(value int) ?int {\n    h := try half(value)\n    return try half(h)\n}\n\n"
         "scaled :: function(value int) int {\n    q := quarter(value) else {\n        return -1\n    }\n    return q * 10\n}\n\n"
         "main :: function() (int, int, bool, bool, bool, bool) {\n    a := half(4)\n    b := half(5)\n    z := ?int{}\n    z = 0\n    return scaled(8), scaled(6), a == 2, a == b, b == none, z == none\n}\n"},
        // An optional of an enum with payloads (AQ120): `none`, `?E{}`, a field's default, a constant, an argument, and
        // a present value read back by `if :=` and a match.
        {"an optional of an enum with payloads",
         "shape :: enum { a(x int), b }\nlater :: enum { empty, full(n int) }\nholder :: struct { s ?shape, t ?shape = shape.b }\nNOTHING :: ?shape{}\n\n"
         "take :: function(s ?shape) int {\n    if v := s {\n        return match v {\n            .a(x) => x\n            .b => -1\n        }\n    }\n    return -2\n}\n\n"
         "main :: function() (?shape, ?shape, int, int, int, holder, ?later, later) {\n    n := 5\n    p := ?shape{}\n    p = shape.a(n)\n"
         "    return none, NOTHING, take(p), take(none), take(shape.b), holder{}, ?later{}, later{}\n}\n"},
        {"must on an empty optional traps", "main :: function() int {\n    full := ?int{}\n    full = 4\n    empty := ?int{}\n    return must(full) + must(empty)\n}\n"},
        // AQ152: an empty optional of a string inside a constant, its value all zero, never the program's first
        // string's word: `some(none)` of `??string` as built (the checker's long fuzz, seed 3257899700, 10's example
        // mutated), a struct's empty `?string` field, and an empty `?string` in a present optional of a struct.
        {"an empty optional string inside a constant",
         "named :: struct { name ?string }\npair :: struct { first ?string, second int }\n\n"
         "main :: function() (?string, ??string, named, named, ?pair, string) {\n    found := ?string{}\n    found = \"hello\"\n"
         "    return found, ?string{}, named { .name = \"ana\" }, named { .name = ?string{} }, pair { .first = ?string{}, .second = 2 }, found ?? \"\"\n}\n"},
    };
    for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(PROGRAMS); index++)
    {
        PYCO_SCRIPT_CHECK(context, runs_alike(context, PROGRAMS[index].text, PROGRAMS[index].name));
    }
}

void arrays_run_alike_on_bytecode(test::context_t *context)
{
    // plans/005-data 06-1 on bytecode three ways at O0 and optimized, the IR suite's array programs
    // (ir/array_tests.cpp): an array's header word, the program's arrays made at verify, every row of 06-1 and its
    // traps, and every count released.
    struct program_row_t
    {
        const char *name;
        const char *text;
    };
    static const program_row_t PROGRAMS[] = {
        {"a literal, its length and an element",
         "main :: function() ([]int, int, int) {\n    items := [10, 20, 30]\n    return items, items.length(), items[1]\n}\n"},
        {"the empty array",
         "main :: function() ([]int, int) {\n    items := []int{}\n    return items, items.length()\n}\n"},
        {"09's index past the end",
         "main :: function() int {\n    numbers := [1, 2, 3]\n    position := 3\n    return numbers[position]\n}\n"},
        {"09's pop of the empty array",
         "main :: function() int {\n    stack := []int{}\n    return stack.pop()\n}\n"},
        {"push and pop",
         "main :: function() ([]int, int) {\n    items := [1, 2]\n    items.push(3)\n    items.push(4)\n    last := items.pop()\n    return items, last\n}\n"},
        {"slices",
         "main :: function() ([]int, []int, []int) {\n    numbers := [10, 20, 30, 40]\n    return numbers[1 ..= 2], numbers[0 ..< 0], numbers[3 ..< 4]\n}\n"},
        // R24: a slice's bounds of any one integer type, each compared in full: a narrow one read whole, a wide one
        // never cut to 32 bits, and `..=` to an all-ones `last`, -1 for a signed type and past any length for uint64.
        {"slices by bounds of every integer type (R24)",
         "main :: function() ([]int, []int, []int, string) {\n    numbers := [10, 20, 30, 40]\n    first := uint8(1)\n    last := int64(-1)\n    text := \"abcd\"\n"
         "    return numbers[first ..< 3], numbers[0 ..= last], numbers[int16(2) ..= int16(3)], text[uint32(1) ..= uint32(2)]\n}\n"},
        {"a slice's int64 bound past 2^32 (R24)",
         "main :: function() []int {\n    numbers := [10, 20, 30]\n    first := int64(4294967297)\n    return numbers[first ..< int64(4294967298)]\n}\n"},
        {"a string's slice to the last uint64 (R24)",
         "main :: function() string {\n    text := \"abc\"\n    last := uint64(18446744073709551615)\n    return text[uint64(0) ..= last]\n}\n"},
        {"09's push in a by-value loop",
         "main :: function() []int {\n    list := [1, 2]\n    for item in list {\n        list.push(item * 10)\n    }\n    return list\n}\n"},
        {"11's value semantics",
         "point :: struct { x int, y int }\n\nmain :: function() (int, int, int, int) {\n    first := point { .x = 1 }\n    second := first\n    second.x = 5\n    numbers := [1, 2, 3]\n    alias := numbers\n    alias[0] = 9\n"
         "    return first.x, second.x, numbers[0], alias[0]\n}\n"},
        {"an element's compound store",
         "main :: function() []int {\n    items := [1, 2, 3]\n    items[1] += 5\n    items[2]++\n    return items\n}\n"},
        {"18's constant array of structs",
         "point :: struct { x int, y int }\n\nCORNERS :: [point { .x = 1, .y = 2 }, point { .x = 4, .y = 2 }]\n\nmain :: function() (int, []point) {\n    return CORNERS[1].x, CORNERS\n}\n"},
        {"18's constant copied out and changed",
         "DIGITS :: [1, 2, 3]\n\nmain :: function() ([]int, []int) {\n    changed := DIGITS\n    changed.push(4)\n    return DIGITS, changed\n}\n"},
        {"equality",
         "main :: function() (bool, bool, bool) {\n    a := [1, 2]\n    b := [1]\n    b.push(2)\n    return a == b, a != b, a == [1, 2, 3]\n}\n"},
        {"arrays of arrays and of strings",
         "main :: function() ([][]int, []string, int) {\n    grid := [[1], [2, 3]]\n    grid[0] = [1, 5]\n    grid.push([8, 9])\n    row := grid[2]\n    row.push(10)\n    words := [\"a\", \"bc\"]\n    words[1] += \"d\"\n"
         "    return grid, words, row.length()\n}\n"},
        {"10's split",
         "main :: function() ([]string, []string) {\n    return \"a,b,c\".split(\",\"), \",a,,b\".split(\",\")\n}\n"},
        {"10's split by an empty separator",
         "main :: function() []string {\n    separator := \"\"\n    return \"a,b\".split(separator)\n}\n"},
        {"a by-value loop with positions",
         "main :: function() int {\n    total := 0\n    for index, value in [10, 20, 30] {\n        total += index * value\n    }\n    return total\n}\n"},
        {"a by-value loop over strings and over structs",
         "point :: struct { x int }\n\nmain :: function() int {\n    total := 0\n    for index, name in [\"a\", \"bc\"] {\n        total += index + name.length()\n    }\n    for spot in [point { .x = 5 }, point { .x = 7 }] {\n        total += spot.x\n    }\n"
         "    return total\n}\n"},
        {"a by-value loop over floats", "main :: function() float {\n    sum := 0.0\n    for value in [1.5, 2.5] {\n        sum += value\n    }\n    return sum\n}\n"},
        // ST25's aimed case: records and arrays holding strings of equal bytes in storage of their own, so a comparison
        // of their words (the row of 005/05-1) differs from the evaluator's, which compares bytes.
        {"equal strings in different storage compared",
         "named :: struct { name string, count int }\n\nmain :: function() (bool, bool, bool, bool) {\n    a := \"x\"\n    a += \"y\"\n    b := \"xy\"\n"
         "    p := named { .name = a, .count = 1 }\n    q := named { .name = b, .count = 1 }\n    return p == q, p != q, [a] == [b], ?string{} == ?string{}\n}\n"},
        {"none and a literal converted to distinct types over records",
         "maybe :: distinct ?float\nagain :: distinct maybe\nids :: distinct []int\nopt :: ?float\nlist :: []int\n\n"
         "main :: function() (float, float, int) {\n    a := maybe(none)\n    b := again(none)\n    i := ids([4, 5, 6])\n    return opt(a) ?? -2.0, opt(maybe(b)) ?? -3.0, list(i).length()\n}\n"},
        // AQ163: distinct types over records converted both ways (ir/structure_tests.cpp's row).
        {"distinct types over records",
         "point :: struct { x int }\nproblem :: enum { low }\nmaybe :: distinct ?float\nagain :: distinct maybe\nlevel :: distinct ?int\noutcome :: distinct int or problem\n"
         "tag :: distinct string\nids :: distinct []int\nspot :: distinct point\nopt :: ?float\niopt :: ?int\nlist :: []int\nwhole :: int or problem\n\n"
         "main :: function() (float, float, int, int, int, int, int, float) {\n    a := maybe(1.5)\n    held := ?float{}\n    b := maybe(held)\n    c := again(2.5)\n    d := level(7)\n"
         "    e := outcome(4)\n    t := tag(\"abc\")\n    i := ids([1, 2])\n    s := spot(point { .x = 9 })\n"
         "    return opt(a) ?? 0.0, opt(b) ?? -1.0, (iopt(d) ?? 0) + string(t).length(), list(i).length(), point(s).x, whole(e) ?? 0, if opt(maybe(c)) == opt(maybe(c)) then 1 else 0, opt(maybe(c)) ?? 0.0\n}\n"},
        // The API suite's refusal sweep's program (api/call_tests.cpp), every form of 06-1 at once.
        {"every form at once",
         "PRIMES :: [2, 3, 5, 7]\nTHIRD :: PRIMES[2]\nMIDDLE :: PRIMES[1 ..< 3]\npoint :: struct { x int }\n\n"
         "main :: function() int {\n    items := [1, 2, 3]\n    names := [\"a\", \"b\"]\n    points := [point { .x = 1 }]\n    empty := []float{}\n"
         "    items[0] = 4\n    items.push(5)\n    last := items.pop()\n    total := items[1] + items[0 ..< 2].length() + last + THIRD + MIDDLE.length()\n"
         "    for index, name in names {\n        total += index + name.length()\n    }\n    parts := \"a,b\".split(\",\")\n"
         "    return total + (if items == [4, 2] then 1 else 0) + points.length() + empty.length() + parts.length()\n}\n"},
    };
    for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(PROGRAMS); index++)
    {
        PYCO_SCRIPT_CHECK(context, runs_alike(context, PROGRAMS[index].text, PROGRAMS[index].name));
    }
}

void results_run_alike_on_bytecode(test::context_t *context)
{
    // plans/005-data 04 R2-R5 on bytecode three ways at O0 and optimized: a result as R9's enum record of `ok` and
    // `failed`; the wrapping, `fail`, a success of several values made and forwarded; `if :=`, the guard, `??`, `try`
    // passing a failure up and `must`, of one value and of several, a struct among them and an error with a payload;
    // `must`'s trap through the `trap` row's `failure_unwrapped`; equality, `match` and `is`, constants and defaults.
    struct program_row_t
    {
        const char *name;
        const char *text;
    };
    static const program_row_t PROGRAMS[] = {
        {"fail and the wrapping",
         "parse_error :: enum { bad_digit(at int), empty }\n\nparse :: function(text int) int or parse_error {\n    if text < 0 {\n        fail parse_error.bad_digit(text)\n    }\n"
         "    if text == 0 {\n        fail parse_error.empty\n    }\n    return text * 2\n}\n\n"
         "split :: function(n int) (int, int) or parse_error {\n    if n < 0 {\n        fail parse_error.empty\n    }\n    return n / 10, n % 10\n}\n\n"
         "main :: function() (int or parse_error, int or parse_error, int or parse_error) {\n    return parse(21), parse(-3), parse(0)\n}\n"},
        {"a success of several values",
         "parse_error :: enum { bad_digit(at int), empty }\n\nparse :: function(text int) int or parse_error {\n    if text < 0 {\n        fail parse_error.bad_digit(text)\n    }\n"
         "    if text == 0 {\n        fail parse_error.empty\n    }\n    return text * 2\n}\n\n"
         "split :: function(n int) (int, int) or parse_error {\n    if n < 0 {\n        fail parse_error.empty\n    }\n    return n / 10, n % 10\n}\n\n"
         "main :: function() (int, int) or parse_error {\n    return split(42)\n}\n"},
        {"if := and the guard",
         "parse_error :: enum { bad_digit(at int), empty }\n\nparse :: function(text int) int or parse_error {\n    if text < 0 {\n        fail parse_error.bad_digit(text)\n    }\n"
         "    if text == 0 {\n        fail parse_error.empty\n    }\n    return text * 2\n}\n\n"
         "split :: function(n int) (int, int) or parse_error {\n    if n < 0 {\n        fail parse_error.empty\n    }\n    return n / 10, n % 10\n}\n\n"
         "both :: function(n int) int {\n    if tens, ones := split(n) {\n        return tens * 100 + ones\n    }\n    return -1\n}\n\n"
         "guarded :: function(n int) int {\n    tens, _ := split(n) else {\n        return -2\n    }\n    value := parse(n) else {\n        return -3\n    }\n    return tens + value\n}\n\n"
         "main :: function() (int, int, int, int, int) {\n    return both(57), both(-1), guarded(30), guarded(-5), guarded(0)\n}\n"},
        {"??, try and must",
         "parse_error :: enum { bad_digit(at int), empty }\n\nparse :: function(text int) int or parse_error {\n    if text < 0 {\n        fail parse_error.bad_digit(text)\n    }\n"
         "    if text == 0 {\n        fail parse_error.empty\n    }\n    return text * 2\n}\n\n"
         "split :: function(n int) (int, int) or parse_error {\n    if n < 0 {\n        fail parse_error.empty\n    }\n    return n / 10, n % 10\n}\n\n"
         "number :: function(a int, b int) int or parse_error {\n    x := try parse(a)\n    y := try parse(b)\n    return x + y\n}\n\n"
         "pair :: function(n int) int or parse_error {\n    tens, ones := try split(n)\n    return tens * 10 + ones + 1\n}\n\n"
         "sure :: function(n int) int {\n    tens, ones := must(split(n))\n    return must(parse(n)) + tens + ones\n}\n\n"
         "main :: function() (int, int, int, int or parse_error, int, int, int or parse_error, int) {\n"
         "    return parse(5) ?? -1, parse(0) ?? -1, parse(-1) ?? parse(3) ?? 0, number(1, -4), number(2, 3) ?? -1, pair(57) ?? -1, pair(-5), sure(12)\n}\n"},
        {"a success holding a struct",
         "point :: struct { x int, y int }\nproblem :: enum { far(d int), lost }\n\n"
         "locate :: function(n int) (point, int) or problem {\n    if n > 100 {\n        fail problem.far(n)\n    }\n    if n < 0 {\n        fail problem.lost\n    }\n"
         "    return point { .x = n, .y = -n }, n * 3\n}\n\n"
         "moved :: function(n int) (int, point) or problem {\n    p, k := try locate(n)\n    return k, p\n}\n\n"
         "score :: function(n int) int {\n    k, p := moved(n) else {\n        return -1\n    }\n    return k * 1000 + p.x * 10 + p.y\n}\n\n"
         "main :: function() (int, int, int, int) {\n    q, r := must(locate(7))\n    return score(4), score(500), score(-3), q.x + q.y + r\n}\n"},
        {"an error with a payload passed up", "point :: struct { x int, y int }\nproblem :: enum { far(d int), lost }\n\n"
         "locate :: function(n int) (point, int) or problem {\n    if n > 100 {\n        fail problem.far(n)\n    }\n    if n < 0 {\n        fail problem.lost\n    }\n"
         "    return point { .x = n, .y = -n }, n * 3\n}\n\n"
         "moved :: function(n int) (int, point) or problem {\n    p, k := try locate(n)\n    return k, p\n}\n\n" "main :: function() (int, point) or problem {\n    return moved(500)\n}\n"},
        {"equality, match and is",
         "parse_error :: enum { bad_digit(at int), empty }\n\nparse :: function(text int) int or parse_error {\n    if text < 0 {\n        fail parse_error.bad_digit(text)\n    }\n"
         "    if text == 0 {\n        fail parse_error.empty\n    }\n    return text * 2\n}\n\n"
         "split :: function(n int) (int, int) or parse_error {\n    if n < 0 {\n        fail parse_error.empty\n    }\n    return n / 10, n % 10\n}\n\n"
                  "kind :: function(n int) int {\n    return match parse(n) {\n        .ok(value) => value\n        .failed(error) => match error {\n            .bad_digit(at) => -100 + at\n            .empty => -1\n        }\n    }\n}\n\n"
         "main :: function() (bool, bool, bool, bool, bool, int, int, int, bool) {\n"
         "    return parse(2) == parse(2), parse(2) == parse(3), parse(-1) == parse(-1), parse(-1) != parse(0), split(42) == split(42), kind(4), kind(-3), kind(0), parse(0) is .failed(_)\n}\n"},
        {"constants and defaults",
         "parse_error :: enum { bad_digit(at int), empty }\n\nparse :: function(text int) int or parse_error {\n    if text < 0 {\n        fail parse_error.bad_digit(text)\n    }\n"
         "    if text == 0 {\n        fail parse_error.empty\n    }\n    return text * 2\n}\n\n"
         "split :: function(n int) (int, int) or parse_error {\n    if n < 0 {\n        fail parse_error.empty\n    }\n    return n / 10, n % 10\n}\n\n"
                  "point :: struct { x int = 3, y int }\noutcome :: int or parse_error\nplace :: point or parse_error\nholder :: struct { r int or parse_error = 7, s outcome, p place }\n"
         "START :: outcome{}\nSEVEN :: holder{}.r\n\nmain :: function() (outcome, int or parse_error, holder, bool, bool, bool) {\n    return START, SEVEN, holder{}, START != parse(0), SEVEN == holder{}.r, START == SEVEN\n}\n"},
        {"must on a failed result traps", "parse_error :: enum { bad_digit(at int), empty }\n\nparse :: function(text int) int or parse_error {\n    if text < 0 {\n        fail parse_error.bad_digit(text)\n    }\n"
         "    if text == 0 {\n        fail parse_error.empty\n    }\n    return text * 2\n}\n\n"
         "split :: function(n int) (int, int) or parse_error {\n    if n < 0 {\n        fail parse_error.empty\n    }\n    return n / 10, n % 10\n}\n\n" "main :: function() int {\n    return must(parse(4)) + must(parse(0))\n}\n"},
        // A `must`'s message (005/05 R28) made on its failing path inside a call's arguments, an `is` and a ternary,
        // the error an enum with a payload: its text form after the message.
        {"must's message inside a call's arguments", "e :: enum { low, high(at int32) }\n\nf :: function(a int32, b int32) int32 or e {\n    if a < b {\n        fail e.low\n    }\n    v := checked_sub(a, b) else {\n        fail e.high(a)\n    }\n    return v\n}\n\n"
         "main :: function() (int, int) {\n    n := if f(int(0), must(f(int32(6), int32(0)), \"six\")) is .ok(_) then 1 else 2\n    return n, must(f(int32(1), int32(5)), \"one {n}\")\n}\n"},
        {"must's message in a function of struct results", "s :: struct { a int }\ne :: enum { low, high(at int32) }\n\nf :: function(a int32, b int32) int32 or e {\n    if a < b {\n        fail e.low\n    }\n    return a - b\n}\n\n"
         "g :: function(v uint32) (s, int16, s) {\n    return s { .a = 1 }, int16(0), (if f(int32(0), must(f(int32(6), int32(0)))) is .ok(_) then s { .a = 2 } else s { .a = int(v) })\n}\n\n"
         "main :: function() int {\n    x, y, z := g(uint32(3))\n    return x.a + z.a + int(y)\n}\n"},
    };
    for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(PROGRAMS); index++)
    {
        PYCO_SCRIPT_CHECK(context, runs_alike(context, PROGRAMS[index].text, PROGRAMS[index].name));
    }
}

#define PYCO_SCRIPT_WIDE_LIST "set :: struct { depth int, tiles [20][16]int }\n\nsets_of :: function() [4]set {\n    made := [4]set{}\n    made[1].depth = 4\n    made[1].tiles[19][15] = 7\n    made[3].tiles[0][2] = 2\n    return made\n}\n\nSETS :: sets_of()\n\n"

void a_types_one_use_declares_it(test::context_t *context)
{
    // AQ652: a string and a vector are structures only in a program that uses them, so each use is one the walk of the
    // program's types reads: a program whose one use of the type is that way, by each way a type is used. The string's
    // walk had no case for a fixed array and none for a span: `[0]string` stopped at an assert, or was no type of the
    // IR's (compiled_t 5), and so did an uncalled function of a `span[string]`.
    struct way_t
    {
        const char *name;
        const char *text; // `@` stands for the type
    };
    static const way_t WAYS[] = {
        {"a field", "box :: struct { one @ }\n\nmain :: function() int {\n    return 7\n}\n"},
        {"a parameter", "taken :: function(one @) int {\n    return 3\n}\n\nmain :: function() int {\n    return 7\n}\n"},
        {"a member's result", "asked :: interface { one :: function() @ }\n\nmain :: function() int {\n    return 7\n}\n"},
        {"one of a member's results", "asked :: interface { both :: function() (int, @) }\n\nmain :: function() int {\n    return 7\n}\n"},
        {"an optional's value", "asked :: interface { one :: function() ?@ }\n\nmain :: function() int {\n    return 7\n}\n"},
        {"a list's element", "asked :: interface { one :: function() []@ }\n\nmain :: function() int {\n    return 7\n}\n"},
        {"a map's key", "asked :: interface { one :: function() [@: int] }\n\nmain :: function() int {\n    return 7\n}\n"},
        {"a map's value", "asked :: interface { one :: function() [int: @] }\n\nmain :: function() int {\n    return 7\n}\n"},
        {"a fixed array's element", "asked :: interface { one :: function() [3]@ }\n\nmain :: function() int {\n    return 7\n}\n"},
        {"an empty fixed array's element", "asked :: interface { one :: function() [0]@ }\n\nmain :: function() int {\n    return 7\n}\n"},
        {"a result's success", "kind :: enum { bad }\n\nasked :: interface { one :: function() @ or kind }\n\nmain :: function() int {\n    return 7\n}\n"},
        {"a result's error", "asked :: interface { one :: function() int or @ }\n\nmain :: function() int {\n    return 7\n}\n"},
        {"a span's element, nothing calling it", "taken :: function(&xs span[@]) int {\n    return xs.length()\n}\n\nmain :: function() int {\n    return 7\n}\n"},
        {"a function value's parameter", "taken :: function(f function(@) int) int {\n    return 3\n}\n\nmain :: function() int {\n    return 7\n}\n"},
        {"a function value's result", "taken :: function(f function() @) int {\n    return 3\n}\n\nmain :: function() int {\n    return 7\n}\n"},
        {"an empty list", "main :: function() int {\n    xs := []@{}\n    return xs.length() + 7\n}\n"},
        {"a map's, empty, by its key", "main :: function() int {\n    xs := [@: int]{}\n    return xs.length() + 7\n}\n"},
        {"a map's, empty, by its value", "main :: function() int {\n    xs := [int: @]{}\n    return xs.length() + 7\n}\n"},
        {"an optional of none", "none_of :: function() ?@ {\n    return none\n}\n\nmain :: function() int {\n    return if none_of() == none then 7 else 1\n}\n"},
        {"a result that failed", "kind :: enum { bad }\n\nfailed_of :: function() @ or kind {\n    fail kind.bad\n}\n\nmain :: function() int {\n    one := failed_of() else {\n        return 7\n    }\n    _ = one\n    return 1\n}\n"},
        {"an empty fixed array", "main :: function() int {\n    xs := [0]@{}\n    return xs.length() + 7\n}\n"},
        {"empty fixed arrays in a fixed array, compared", "main :: function() int {\n    xs := [2][0]@{}\n    ys := [2][0]@{}\n    return if xs == ys then 7 else 1\n}\n"},
        {"an empty fixed array in a struct", "box :: struct { gap [0]@ }\n\nmain :: function() int {\n    x := box { .gap = [0]@{} }\n    return x.gap.length() + 7\n}\n"},
        {"an empty fixed array in a case never made", "pick :: enum { held(gap [0]@), gone }\n\nmain :: function() int {\n    x := pick.gone\n    return if x == pick.gone then 7 else 1\n}\n"},
        {"an empty fixed array given back", "made :: function() [0]@ {\n    return [0]@{}\n}\n\nmain :: function() int {\n    return made().length() + 7\n}\n"},
        {"an empty fixed array taken", "taken :: function(xs [0]@) int {\n    return xs.length()\n}\n\nmain :: function() int {\n    return taken([0]@{}) + 7\n}\n"},
        {"an empty fixed array a constant", "X :: [0]@{}\n\nmain :: function() int {\n    return X.length() + 7\n}\n"},
    };
    static const char *const TYPES[] = {"string", "vec3", "tag"};
    for (const char *type : TYPES)
    {
        for (const way_t &way : WAYS)
        {
            if (core::equal(core::text(type), core::text("vec3")) && strstr(way.text, "[@: int]") != nullptr)
            {
                continue; // no float is a map's key (E0904)
            }
            core::string_builder_t text = {.bytes = {.allocator = context->allocator}};
            bool made = !core::equal(core::text(type), core::text("tag")) || core::append(&text, core::text("tag :: distinct string\n\n"));
            for (const char *at = way.text; *at != '\0' && made; at++)
            {
                made = *at == '@' ? core::append(&text, core::text(type)) : core::append_byte(&text, *at);
            }
            PYCO_SCRIPT_REQUIRE(context, made && core::append_byte(&text, '\0'));
            bool held = runs_as(context, text.bytes.data, "returned 7", way.name) && runs_alike(context, text.bytes.data, way.name);
            if (!held)
            {
                printf("%s of %s\n", way.name, type);
            }
            PYCO_SCRIPT_CHECK(context, held);
            core::destroy(&text.bytes);
        }
    }
    // An expression's alone, no constant's: a vector of a value made at run time. And a constant's alone: a string
    // converted where it is written, whose expression has the interface's type.
    static const way_t ALONE[] = {
        {"a vector's expression", "main :: function() int {\n    n := 7.0\n    return int(vec3(n, 0.0, 0.0).x)\n}\n"},
        {"a converted string", "sized :: interface { length :: function() int }\n\nmain :: function() int {\n    one := sized(\"abcdefg\")\n    return one.length()\n}\n"},
    };
    for (const way_t &way : ALONE)
    {
        PYCO_SCRIPT_CHECK(context, runs_as(context, way.text, "returned 7", way.name) && runs_alike(context, way.text, way.name));
    }
}

void fixed_arrays_run_alike_on_bytecode(test::context_t *context)
{
    // plans/005-data 06-2b on bytecode three ways at O0 and optimized: a fixed array in place in its slot or its
    // holder's (R2), its elements read and written by `fixed_load` and `fixed_store` and their record rows, an index's
    // trap, `length()`, a loop over it, `==`, a copy, a parameter and a result, strings in it counted, a struct's field
    // of one, and a read through an element, which copies the element out (06-2b's boundary: a write or a reference
    // through one is 06-3's).
    struct program_row_t
    {
        const char *name;
        const char *text;
    };
    static const program_row_t PROGRAMS[] = {
        {"09's example", "main :: function() ([4]int, int, []int) {\n    grid := [4]int{}\n    grid[2] = 7\n    numbers := [10, 20, 30, 40]\n    return grid, grid.length(), numbers[1 ..= 2]\n}\n"},
        {"a run-time index, a compound store and a loop",
         "main :: function() (int, [5]int) {\n    cells := [5]int{}\n    for index in 0 ..< 5 {\n        cells[index] = index * index\n        cells[index] += 1\n    }\n    total := 0\n    for value in cells {\n        total += value\n    }\n    return total, cells\n}\n"},
        {"an index outside it traps", "main :: function() int {\n    cells := [3]int{}\n    at := 3\n    return cells[at]\n}\n"},
        {"a negative index traps", "main :: function() int {\n    cells := [3]int{}\n    at := -1\n    cells[at] = 2\n    return cells[0]\n}\n"},
        {"a listed literal, equality and a copy",
         "listed :: function() [3]int {\n    return [1, 2, 3]\n}\n\nmain :: function() (bool, bool, [3]int) {\n    a := [3]int{}\n    b := listed()\n    c := b\n    c[0] = 9\n    a[0] = 1\n    a[1] = 2\n    a[2] = 3\n    return a == b, b == c, c\n}\n"},
        {"a parameter and a result", "sum :: function(values [4]int) int {\n    total := 0\n    for value in values {\n        total += value\n    }\n    return total\n}\n\nmake :: function(first int) [4]int {\n    made := [4]int{}\n    made[0] = first\n    made[3] = first * 2\n    return made\n}\n\nmain :: function() int {\n    return sum(make(5))\n}\n"},
        {"structs as elements, copied out", "point :: struct { x int = 1, y int = 2 }\n\nmain :: function() (int, point, int) {\n    cells := [4]point{}\n    cells[1] = point { .x = 5 }\n    copy := cells[1]\n    at := 3\n    return copy.x + cells[at].y, cells[2], cells[1].x\n}\n"},
        {"strings as elements, counted", "main :: function() ([3]string, string, int) {\n    names := [3]string{}\n    names[1] = \"ab\"\n    names[1] += \"c\"\n    other := names\n    other[0] = \"z\"\n    return names, other[0] + names[1], names[2].length()\n}\n"},
        {"a struct's field of one", "holder :: struct { cells [4]int, n int = 2 }\n\nmain :: function() (holder, int) {\n    h := holder{}\n    h.cells[1] = 5\n    h.cells[h.n] += 3\n    return h, h.cells[1] + h.cells[2]\n}\n"},
        {"a fixed array of fixed arrays", "row :: function() [3]int {\n    return [1, 2, 3]\n}\n\nmain :: function() ([2][3]int, int) {\n    grid := [2][3]int{}\n    grid[1] = row()\n    return grid, grid[1][2] + grid[0][0]\n}\n"},
        {"of length 0", "main :: function() (int, [0]int, bool) {\n    empty := [0]int{}\n    other := [0]int{}\n    return empty.length(), empty, empty == other\n}\n"},
        {"of arrays", "main :: function() ([2][]int, int) {\n    lists := [2][]int{}\n    lists[0] = [1, 2]\n    copy := lists\n    copy[0] = [3]\n    return lists, copy[0][0] + lists[0].length()\n}\n"},
        // R35's lowering: a repeated element past the inline bytes filled in place, a scalar's and a record's, in a
        // local and in a struct's default, and an all-zero one past them a zero run of its constant.
        {"a repeated record filled", "tile :: struct { kind int = 1, height int = 2 }\n\nmain :: function() (int, int) {\n    grid := [4096]tile{}\n    at := 4095\n    return grid[at].height, grid[7].kind\n}\n"},
        // Its function has no operand anywhere, whose first a selection read before its form (AQ591).
        {"a repeated record filled in a function of nothing else", "tile :: struct { kind int = 1 }\n\ngrid_of :: function() [302]tile {\n    return [302]tile{}\n}\n\nmain :: function() (int, [302]tile) {\n    return grid_of()[5].kind, grid_of()\n}\n"},
        {"a repeated scalar filled", "color :: enum { red = 3, green }\n\nmain :: function() (int, int) {\n    grid := [2048]color{}\n    grid[5] = color.green\n    return int(grid[100]), int(grid[5])\n}\n"},
        {"a struct holding one filled", "tile :: struct { kind int = 1 }\n\nworld :: struct { cells [4096]tile, n int = 3 }\n\nmain :: function() (int, bool) {\n    w := world{}\n    other := w\n    other.n = 4\n    return w.n + w.cells[4000].kind, w == other\n}\n"},
        {"a zero one past the inline bytes", "world :: struct { cells [4096]int, n int = 3, name string = \"w\" }\n\nmain :: function() (int, string, bool) {\n    w := world{}\n    w.cells[9] = 5\n    return w.n + w.cells[9] + w.cells[10], w.name, w == world{}\n}\n"},
        // Floats are no plain record's, so `==` walks the elements, the last one telling them apart.
        {"floats compared element by element", "main :: function() (bool, bool) {\n    a := [3]float{}\n    b := a\n    b[2] = 1.5\n    c := a\n    return a == b, a == c\n}\n"},
        {"a listed literal of values made at run time", "make :: function(first int) [3]int {\n    return [first, first + 1, first * 2]\n}\n\nmain :: function() ([3]int, int) {\n    made := make(5)\n    return made, made[2]\n}\n"},
        // The IR's interpreter moves its frames' leaves as they grow, and what is lent is followed there (AQ642).
        {"an element lent to a call that needs room of its own",
         "cell :: struct { x int = 1, y int = 2 }\n\ndeeper :: function(&mutable c cell, n int) int {\n    room := [32]int{}\n    room[n] = n\n    if n == 0 {\n        c.x += 5\n        return room[0]\n    }\n    return deeper(&mutable c, n - 1) + room[n]\n}\n\nmain :: function() ([3]cell, int) {\n    cells := [3]cell{}\n    at := 1\n    got := deeper(&mutable cells[at], 20)\n    return cells, got\n}\n"},
        {"an optional's value lent to a call that needs room of its own",
         "cell :: struct { x int = 1 }\n\ncell.deepen :: mutable function(n int) int {\n    room := [32]int{}\n    room[n] = n\n    if n == 0 {\n        this.x += 5\n        return room[0]\n    }\n    return this.deepen(n - 1) + room[n]\n}\n\nmade :: function() ?cell { return cell{} }\n\nmain :: function() (int, int) {\n    o := made()\n    got := o?.deepen(20) ?? 0\n    return o?.x ?? 0, got\n}\n"},
        {"its text form", "point :: struct { x int = 1 }\n\nmain :: function() (string, string, string) {\n    grid := [3]int{}\n    grid[1] = 4\n    cells := [2]point{}\n    empty := [0]int{}\n    return \"{grid}\", \"{cells}\", \"{empty}\"\n}\n"},
        {"strings filled", "named :: struct { name string = \"ab\", count int = 1 }\n\nmain :: function() (string, int) {\n    all := [2048]named{}\n    all[3] = named { .name = \"c\" }\n    return all[2000].name + all[3].name, all[3].count\n}\n"},
        // AQ186: a fixed array through an alias, its literal `row{}` and a field of its type; AQ185: a loop's value
        // over a fixed array of a scalar type that is no `int`, declared by its element.
        {"an alias's literal", "row :: [4]int\n\nmain :: function() (int, row) {\n    second := row{}\n    second[3] = 9\n    return second.length(), second\n}\n"},
        {"a field of an aliased fixed type", "row :: [4]int\n\nholder :: struct { cells row, n int = 2 }\n\nmain :: function() (int, holder) {\n    h := holder{}\n    h.cells[1] = 5\n    return h.cells.length() + h.cells[1], h\n}\n"},
        {"loops over strings and structs", "point :: struct { x int = 1 }\n\nmain :: function() (string, int) {\n    names := [3]string{}\n    names[1] = \"b\"\n    joined := \"a\"\n    for name in names {\n        joined += name\n    }\n    spots := [2]point{}\n    total := 0\n    for index, spot in spots {\n        total += spot.x + index + name_length(joined)\n    }\n    return joined, total\n}\n\nname_length :: function(text string) int {\n    return text.length()\n}\n"},
        {"loops over floats and bytes", "main :: function() (float, int) {\n    values := [3]float{}\n    values[1] = 1.5\n    small := [3]uint8{}\n    small[2] = 200\n    total := 0.0\n    for value in values {\n        total += value\n    }\n    count := 0\n    for each in small {\n        count += int(each)\n    }\n    return total, count\n}\n"},
        // AQ184: a fixed array's slices of every element kind, and each way one traps.
        {"fixed slices", "point :: struct { x int = 1 }\n\nmain :: function() ([]int, []string, []point, int) {\n    grid := [4]int{}\n    grid[2] = 7\n    names := [3]string{}\n    letter := \"b\"\n    letter += \"x\"\n    names[1] = letter\n    letter = \"\"\n    spots := [2]point{}\n    first := uint8(1)\n    kept := names[first ..= 2]\n    names[1] = \"c\"\n    return grid[1 ..< 3], kept, spots[0 ..< 1], kept[0].length()\n}\n"},
        {"a fixed slice past its end traps", "main :: function() int {\n    grid := [4]int{}\n    at := 5\n    return grid[1 ..< at].length()\n}\n"},
        {"a fixed slice ending before its first traps", "main :: function() int {\n    grid := [4]int{}\n    at := 3\n    return grid[at ..< 2].length()\n}\n"},
        // AQ190: a field of no leaves past the inline bytes beside another, first and second, nested, beside strings,
        // of an empty struct's elements, in a constant and a constant array; and one under the inline bytes.
        {"a field of no leaves past the inline bytes", "holder :: struct { cells [2000][0]int, n int = 4 }\n\nmain :: function() (int, int, holder) {\n    first := holder{}\n    return first.cells.length(), first.n, first\n}\n"},
        {"a field of no leaves second", "holder :: struct { n int = 4, cells [2][1000][0]int }\n\nH :: holder{}\n\nmain :: function() (int, int) {\n    return H.cells.length(), H.n\n}\n"},
        {"fields of no leaves beside strings", "empty :: struct {}\n\nholder :: struct { name string = \"a\", cells [2000][0]string, n int = 4, blanks [3000]empty, last string = \"b\" }\n\nALL :: [holder{}, holder { .n = 5 }]\n\nmain :: function() (int, string, holder) {\n    at := 1\n    return ALL[at].n + ALL[0].cells.length() + ALL[0].blanks.length(), ALL[at].name + ALL[at].last, ALL[0]\n}\n"},
        {"a field of no leaves under the inline bytes", "holder :: struct { cells [100][0]int, n int = 4 }\n\nmain :: function() (int, holder) {\n    first := holder{}\n    return first.n, first\n}\n"},
        // AQ651: a fixed array of no element holds nothing, whatever its element holds, so it is counted nowhere and a
        // frame of one has no word for a call to zero: as a local, a result, a constant and across a call, alone, in a
        // struct, an optional, a case, a fixed array, a list and a map, and of every kind that is counted.
        {"none of a string",
         "BLANKS :: [0]string{}\n\nmade :: function(given [0]string) [0]string {\n    return given\n}\n\n"
         "main :: function() (int, int, bool) {\n    one := made(BLANKS)\n    other := one\n    joined := \"\"\n    for name in one {\n        joined += name\n    }\n    return one.length() + joined.length(), made(other).length(), one == BLANKS\n}\n"},
        {"a struct whose one counted field is none of a string",
         "flags :: struct { set bool, blanks [0]string, more bool }\n\nFLAGS :: flags { .set = true }\n\nmade :: function(given flags) flags {\n    other := given\n    other.more = given.set\n    return other\n}\n\n"
         "main :: function() (bool, bool, int, bool, flags) {\n    one := made(FLAGS)\n    blanks := one.blanks\n    return one.set, one.more, blanks.length(), one == FLAGS, one\n}\n"},
        {"an optional none of a string",
         "given_of :: function() ?[0]string {\n    return [0]string{}\n}\n\nGIVEN :: given_of()\n\nmade :: function(given ?[0]string, there bool) ?[0]string {\n    if there {\n        return given\n    }\n    return none\n}\n\n"
         "main :: function() (int, int, int) {\n    one := made(GIVEN, true)\n    other := made(one, false)\n    return one?.length() ?? 7, other?.length() ?? 8, made(GIVEN, false)?.length() ?? 9\n}\n"},
        {"a case of none of a string",
         "held :: enum { empty, some(blanks [0]string, n int) }\n\nHELD :: held.some([0]string{}, 4)\n\nmade :: function(given held, more int) held {\n    return match given {\n        .some(blanks, n) => held.some(blanks, n + more)\n        .empty => given\n    }\n}\n\ncount_of :: function(given held) int {\n    return match given {\n        .some(blanks, n) => blanks.length() + n\n        .empty => 9\n    }\n}\n\n"
         "main :: function() (int, int, held) {\n    one := made(HELD, 3)\n    return count_of(one), count_of(made(held.empty, 1)), one\n}\n"},
        {"a fixed array, a list and a map of none of a string",
         "ROWS :: [3][0]string{}\n\nLISTS :: [[0]string{}, [0]string{}]\n\nNAMED :: [\"a\": [0]string{}]\n\nrows_of :: function(given [3][0]string) [3][0]string {\n    other := given\n    other[1] = [0]string{}\n    return other\n}\n\nlists_of :: function(given [][0]string) [][0]string {\n    other := given\n    other.push([0]string{})\n    return other\n}\n\nnamed_of :: function(given [string: [0]string]) [string: [0]string] {\n    other := given\n    other[\"b\"] = [0]string{}\n    return other\n}\n\n"
         "main :: function() (int, int, int, int) {\n    rows := rows_of(ROWS)\n    lists := lists_of(LISTS)\n    named := named_of(NAMED)\n    at := 2\n    return rows.length() + rows[at].length(), lists.length() + lists[at].length(), named.length(), named[\"b\"]?.length() ?? 9\n}\n"},
        {"none of an array, a map and an interface",
         "measured :: interface {\n    size :: function() int,\n}\n\nheld :: struct { lists [0][]int, ages [0][string: int], all [0]measured }\n\nheld_of :: function(lists [0][]int, ages [0][string: int], all [0]measured) held {\n    return held { .lists = lists, .ages = ages, .all = all }\n}\n\n"
         "main :: function() (int, int) {\n    lists := [0][]int{}\n    ages := [0][string: int]{}\n    all := [0]measured{}\n    one := held_of(lists, ages, all)\n    total := 0\n    for each in one.all {\n        total += each.size()\n    }\n    return one.lists.length() + one.ages.length() + one.all.length(), total\n}\n"},
        {"none of a string beside a string",
         "named :: struct { blanks [0]string, name string = \"a\" }\n\nmade :: function(given named) named {\n    other := given\n    other.name += \"b\"\n    return other\n}\n\n"
         "main :: function() (string, int, bool) {\n    one := made(named{})\n    return one.name, one.blanks.length(), one == named{}\n}\n"},
        // A program array's elements' bytes, each fixed element at its own offset in its field.
        {"fixed fields in a constant array", "cell :: struct { v [2]int = [1, 2] }\n\nCELLS :: [cell{}, cell { .v = [3, 4] }]\n\nmain :: function() (int, int, []cell) {\n    at := 1\n    return CELLS[0].v[1], CELLS[at].v[0], CELLS\n}\n"},
    };
    for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(PROGRAMS); index++)
    {
        PYCO_SCRIPT_CHECK(context, runs_alike(context, PROGRAMS[index].text, PROGRAMS[index].name));
    }
    // A constant list whose elements are past the inline bytes, each a node of its own or a zero run (005/06 R36),
    // read by a run-time index (AQ589: refused by the IR's verifier unless every element was zero).
    static const program_row_t WIDE[] = {
        {"a wide list, its elements' fields", PYCO_SCRIPT_WIDE_LIST "main :: function() (int, int) {\n    total := 0\n    for at in 0 ..< 4 {\n        total = total * 10 + SETS[at].depth + SETS[at].tiles[19][15]\n    }\n    return total, SETS[3].tiles[0][2]\n}\n"},
        {"a wide list, its elements whole", PYCO_SCRIPT_WIDE_LIST "main :: function() (set, bool, bool) {\n    at := 1\n    one := SETS[at]\n    one.tiles[0][0] = 5\n    return one, SETS[at] == SETS[at + 2], SETS[at - 1] == SETS[at + 1]\n}\n"},
        {"a wide list, looped over", PYCO_SCRIPT_WIDE_LIST "main :: function() int {\n    total := 0\n    for &one in SETS {\n        total = total * 3 + one.depth + one.tiles[19][15] + one.tiles[0][2]\n    }\n    return total\n}\n"},
        {"a wide list, copied and changed", PYCO_SCRIPT_WIDE_LIST "main :: function() ([4]set, int) {\n    mine := SETS\n    at := 2\n    mine[at].depth = 9\n    return mine, SETS[at].depth\n}\n"},
        {"a wide list made of another's elements", PYCO_SCRIPT_WIDE_LIST "again_of :: function() [3]set {\n    return [SETS[1], SETS[0], SETS[1]]\n}\n\nAGAIN :: again_of()\n\nONE :: SETS[1]\n\nmain :: function() (int, int, set) {\n    at := 2\n    return AGAIN[at].depth, AGAIN[at - 1].depth, ONE\n}\n"},
        {"a wide list in a struct, written out", "set :: struct { depth int, tiles [300]int }\n\nworld :: struct { name string, all [3]set, n int }\n\nWORLD :: world { .name = \"w\", .all = [set{}, set { .depth = 4 }, set { .depth = 5 }], .n = 6 }\n\nmain :: function() (int, int, string) {\n    at := 2\n    return WORLD.all[at].depth * 10 + WORLD.all[at - 1].depth, WORLD.n, WORLD.name\n}\n"},
        {"a wide list of what holds strings", "named :: struct { name string, tiles [300]int, notes []int }\n\nnamed_of :: function() [3]named {\n    made := [3]named{}\n    made[2].name = \"two\"\n    made[2].notes = [1, 2]\n    made[0].tiles[4] = 8\n    return made\n}\n\nNAMED :: named_of()\n\nmain :: function() (string, []int, int) {\n    at := 2\n    return NAMED[at].name + NAMED[at - 1].name, NAMED[at].notes, NAMED[at - 2].tiles[4]\n}\n"},
        {"a wide list of wide lists", "row :: struct { cells [300]int }\n\ngrid_of :: function() [2][3]row {\n    made := [2][3]row{}\n    made[1][2].cells[299] = 3\n    made[0][1].cells[0] = 2\n    return made\n}\n\nGRID :: grid_of()\n\nmain :: function() (int, int, int) {\n    at := 1\n    return GRID[at][at + 1].cells[299], GRID[at - 1][at].cells[0], GRID[at][at].cells[7]\n}\n"},
        // On both sides of the inline bytes: 256 ints lie in the list, 257 stand apart.
        {"a list of structs of 1,024 bytes", "row :: struct { cells [256]int }\n\nrows_of :: function() [3]row {\n    made := [3]row{}\n    made[1].cells[255] = 3\n    made[2].cells[0] = 2\n    return made\n}\n\nROWS :: rows_of()\n\nmain :: function() (int, int, int, bool) {\n    at := 1\n    return ROWS[at].cells[255], ROWS[at + 1].cells[0], ROWS[at - 1].cells[0], ROWS[at] == ROWS[at + 1]\n}\n"},
        {"a list of structs of 1,028 bytes", "row :: struct { cells [257]int }\n\nrows_of :: function() [3]row {\n    made := [3]row{}\n    made[1].cells[256] = 3\n    made[2].cells[0] = 2\n    return made\n}\n\nROWS :: rows_of()\n\nmain :: function() (int, int, int, bool) {\n    at := 1\n    return ROWS[at].cells[256], ROWS[at + 1].cells[0], ROWS[at - 1].cells[0], ROWS[at] == ROWS[at + 1]\n}\n"},
        {"a wide list in an optional and an enum", "row :: struct { cells [300]int }\n\nheld :: enum { none_of, some(rows [2]row, n int) }\n\nheld_of :: function() held {\n    made := [2]row{}\n    made[1].cells[3] = 6\n    return held.some(made, 2)\n}\n\nHELD :: held_of()\n\nmaybe_of :: function(yes bool) ?[2]row {\n    made := [2]row{}\n    made[1].cells[1] = 5\n    if yes {\n        return made\n    }\n    return none\n}\n\nMAYBE :: maybe_of(true)\n\nNOT :: maybe_of(false)\n\nmain :: function() (int, int, bool) {\n    at := 1\n    found := match HELD {\n        .none_of => -1\n        .some(rows, n) => rows[at].cells[3] + n\n    }\n    rows := MAYBE ?? [2]row{}\n    return found, rows[at].cells[1], NOT == none\n}\n"},
    };
    for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(WIDE); index++)
    {
        PYCO_SCRIPT_CHECK(context, runs_alike(context, WIDE[index].text, WIDE[index].name));
    }
    // `fixed_fill`'s scalar source (005/07-1): a listed fixed array of one scalar constant past the inline bytes filled
    // from it once, and the IR suite's other shapes, listed as before.
    const int32_t SHAPES[][3] = {{300, 7, 7}, {300, 7, 8}, {200, 7, 7}, {1000, -3, -3}};
    for (uint32_t shape = 0; shape < PYCO_SCRIPT_COUNT_OF(SHAPES); shape++)
    {
        core::string_builder_t text = {.bytes = {.allocator = context->allocator}};
        PYCO_SCRIPT_REQUIRE(context, listed_fixed_program(&text, static_cast<uint32_t>(SHAPES[shape][0]), SHAPES[shape][1], SHAPES[shape][2]));
        PYCO_SCRIPT_CHECK(context, runs_alike(context, text.bytes.data, "a listed fixed array of one scalar"));
        core::destroy(&text.bytes);
    }
}

void fixed_matrix_runs_alike_on_bytecode(test::context_t *context)
{
    // 09's forms over a fixed array (005/06-2b-b, the matrix of fixed_matrix.h), each run on bytecode three ways at O0
    // and optimized, alike; the IR suite holds each one's value.
    using namespace fixed_matrix;
    uint32_t ran = 0;
    uint32_t wrong = 0;
    for (uint32_t form = 0; form < FORM_COUNT; form++)
    {
        for (uint32_t element = 0; element < ELEMENT_COUNT; element++)
        {
            for (uint32_t written = 0; written < WRITTEN_COUNT; written++)
            {
                if (!applies(static_cast<form_t>(form), static_cast<written_t>(written)))
                {
                    continue;
                }
                char text[4096];
                PYCO_SCRIPT_REQUIRE(context, program(static_cast<form_t>(form), static_cast<element_t>(element), static_cast<written_t>(written), text, sizeof(text)));
                char name[160];
                snprintf(name, sizeof(name), "fixed matrix: %s over [3]%s %s", form_name(static_cast<form_t>(form)), element_name(static_cast<element_t>(element)), written_name(static_cast<written_t>(written)));
                wrong += runs_alike(context, text, name) ? 0 : 1;
                ran++;
            }
        }
    }
    printf("pyco-script-codegen-tests: the fixed matrix: %u programs run alike, %u wrong\n", ran, wrong);
    PYCO_SCRIPT_CHECK_EQUAL(context, wrong, 0u);
}

void comparisons_charge_their_pairs(test::context_t *context)
{
    // R33: `==` spends one step for each pair of a dynamic array's elements it compares, the differing pair included,
    // in every array it reaches, and past the budget traps `budget_exhausted` at the comparison, on every engine after
    // as many steps. AQ175's shape, `a_k := [a_(k-1), a_(k-1)]` to 20 levels (2^20 pairs of leaves, k storages), under
    // budgets that end it early, at a nested array and not, and with room to finish; a fixed array's own elements count
    // nothing, of floats so it is no plain record and is walked element by element.
    core::string_builder_t text = {.bytes = {.allocator = context->allocator}};
    bool written = core::append(&text, core::text("main :: function() (bool, bool, bool) {\n    a1 := [1, 2]\n"));
    for (uint32_t level = 2; level <= 20 && written; level++)
    {
        written = core::append(&text, core::text("    a")) && core::append_unsigned(&text, level) && core::append(&text, core::text(" := [a")) && core::append_unsigned(&text, level - 1) &&
                  core::append(&text, core::text(", a")) && core::append_unsigned(&text, level - 1) && core::append(&text, core::text("]\n"));
    }
    written = written && core::append(&text, core::text("    grid := [64]float{}\n    other := grid\n    return a20 == a20, a3 != a3, grid == other\n}\n")) && core::append_byte(&text, '\0');
    PYCO_SCRIPT_REQUIRE(context, written);
    const uint64_t BUDGETS[] = {50, 10000, 4000000};
    for (uint64_t budget : BUDGETS)
    {
        char name[96];
        snprintf(name, sizeof(name), "AQ175's shape compared under a budget of %llu", static_cast<unsigned long long>(budget));
        PYCO_SCRIPT_CHECK(context, runs_alike(context, text.bytes.data, {.recursion_limit = 200, .step_budget = budget}, name));
    }
    core::destroy(&text.bytes);
}

void constant_indexes_fold_to_offsets(test::context_t *context)
{
    // 06-2b: a fixed array's constant index inside it is no index row: `store_through` and `load_through` at the
    // element's offset through the array's reference, the verifier holding the offset inside the array; a run-time one
    // keeps `fixed_load`, which traps when it runs.
    const char *const TEXT = "pick :: function(at int) int {\n    grid := [4]int{}\n    grid[2] = 7\n    return grid[2] + grid[at]\n}\n\nmain :: function() int {\n    return pick(3)\n}\n";
    const char *const EXPECTED = "record 0: fixed 4 of int32\n"
                                 "text form 0: scalar, int32\n"
                                 "callable main: forms 0\n"
                                 "callable pick: forms 0, 0\n"
                                 "function 0 pick (int32) -> (int32), frame 3, memory 16\n"
                                 "  slot 0: memory, record 0 at 0\n"
                                 "     0  address_of r1, [frame + 0]\n"
                                 "     2  zero r1, record 0\n"
                                 "     4  load_immediate r2, int32 7\n"
                                 "     6  address_of r1, [frame + 0]\n"
                                 "     8  store_through int32 [r1 + 8], r2\n"
                                 "    10  address_of r1, [frame + 0]\n"
                                 "    12  load_through r1, int32 [r1 + 8]\n"
                                 "    14  address_of r2, [frame + 0]\n"
                                 "    16  fixed_load r0, r2[r0], int32, record 0\n"
                                 "    18  add_int32 r0, r1, r0\n"
                                 "    19  return_value r0\n"
                                 "function 1 main () -> (int32), frame 1\n"
                                 "     0  load_immediate r0, int32 3\n"
                                 "     2  call 0 pick, r0, 1 in, 1 out\n"
                                 "     4  return_value r0\n";
    PYCO_SCRIPT_CHECK(context, disassembles_as(context, TEXT, false, EXPECTED, "constant indexes folded"));
}

void array_methods_run_alike_on_bytecode(test::context_t *context)
{
    // 09's other methods (005/06-2c) on bytecode three ways at O0 and optimized: each on a dynamic array of ints, of
    // strings and of records holding strings, a fixed array's five, a shared array written (made its own first) and
    // cleared (let go of), `sort` of every scalar width and of strings, `last` of an empty array, and each trap at its
    // call: an index outside, a negative `reserve`, a `uint64` count past R1's bound, and `sort`'s charge.
    struct program_row_t
    {
        const char *name;
        const char *text;
    };
    static const program_row_t PROGRAMS[] = {
        {"ints", "main :: function() (int, int, int, bool, bool, []int, []int, int, int) {\n    a := [5, 3, 9, 1]\n    a.insert(1, 7)\n    removed := a.remove(3)\n    a.swap(0, 3)\n    first := a.index_of(3) ?? -1\n"
                 "    missing := a.index_of(8) ?? -1\n    has := a.contains(7)\n    lacks := a.contains(4)\n    r := a.reversed()\n    a.sort()\n    b := a\n    b.clear()\n    b.reserve(10)\n"
                 "    return removed, first, missing, has, lacks, a, r, a.last() ?? 0, b.length()\n}\n"},
        {"strings and records", "point :: struct { x int = 0, name string = \"p\" }\n\nmain :: function() (string, int, int, int, int, []point) {\n    names := [\"b\", \"a\", \"c\"]\n    names.sort()\n"
                                "    names.insert(0, \"z\")\n    gone := names.remove(1)\n    spots := [point { .x = 1 }, point { .x = 2 }]\n    spots.insert(1, point { .x = 5, .name = \"q\" })\n"
                                "    taken := spots.remove(0)\n    where := spots.index_of(point { .x = 2 }) ?? -1\n    last := spots.last() ?? point{}\n"
                                "    return names[0] + names[2] + gone + taken.name, gone.length() + taken.x, spots.reversed()[0].x, where, last.x, spots\n}\n"},
        {"a shared array written and cleared", "main :: function() ([]string, []string, []string, int) {\n    a := [\"x\", \"y\", \"z\"]\n    b := a\n    b.swap(0, 2)\n    c := a\n    c.clear()\n"
                                               "    d := a[1 ..< 3]\n    d.insert(0, \"w\")\n    return a, b, d, c.length()\n}\n"},
        {"its own array cleared keeps nothing", "main :: function() ([]string, int) {\n    a := [\"x\", \"y\"]\n    a.clear()\n    a.push(\"z\")\n    return a, a.length()\n}\n"},
        {"sorts of every width", "main :: function() ([]int8, []uint16, []int32, []uint64, []float32, []float, []string) {\n    a := [int8(3), -2, 7, -128]\n    a.sort()\n    b := [uint16(300), 2, 65535]\n    b.sort()\n"
                                 "    c := [int32(5), -5, 0]\n    c.sort()\n    d := [uint64(18446744073709551615), 1, 0]\n    d.sort()\n    zero := float32(0.0)\n    e := [float32(2.5), zero / zero, -1.0, -0.0, 0.0]\n    e.sort()\n"
                                 "    f := [1.5, -0.5]\n    f.sort()\n    g := [\"bb\", \"b\", \"\", \"ab\"]\n    g.sort()\n    return a, b, c, d, e[0 ..< 4], f, g\n}\n"},
        // Strings made at run time through every copying method, so a count a method fails to move shows as a string
        // freed while held, or held past the run.
        {"strings made at run time", "point :: struct { x int = 0, name string = \"p\" }\n\nmain :: function() ([]point, point, int, []string, [2]point) {\n    made := \"a\"\n    made += \"b\"\n"
                                     "    spots := [point { .name = made }]\n    spots.insert(0, point { .x = 2, .name = made + \"c\" })\n    last := spots.last() ?? point{}\n    flipped := spots.reversed()\n    spots.clear()\n"
                                     "    names := [made, made + \"d\"]\n    gone := names.remove(0)\n    names.insert(1, gone)\n    pair := [2]point{}\n    pair[0] = point { .name = made + \"e\" }\n    other := pair.reversed()\n    pair = other\n"
                                     "    return flipped, last, spots.length(), names, pair\n}\n"},
        {"elements popped over what their target held", "point :: struct { x int = 0, name string = \"p\" }\n\nmain :: function() (point, []point, string) {\n    made := \"a\"\n    made += \"b\"\n"
                                                        "    spots := [point { .x = 1, .name = made + \"c\" }, point { .x = 2, .name = made + \"d\" }, point { .x = 3, .name = made + \"e\" }]\n    held := point { .x = 4, .name = made + \"f\" }\n"
                                                        "    kept := held\n    held = spots.pop()\n    held = spots.pop()\n    text := \"\"\n    for _ in 0 ..< 2 {\n        text += held.name + kept.name\n        spots.push(kept)\n        held = spots.pop()\n    }\n"
                                                        "    return held, spots, text\n}\n"},
        // NaNs first, where an order by `<` alone would leave them: each is placed after every number.
        {"NaNs sorted last", "main :: function() ([]float32, []float) {\n    zero := float32(0.0)\n    narrow := [zero / zero, 2.5, zero / zero, -1.0, 0.5]\n    narrow.sort()\n    wide := float(zero) / float(zero)\n"
                             "    values := [wide, 1.5, wide, -2.0]\n    values.sort()\n    return narrow, values\n}\n"},
        {"a stable sort of equal strings", "main :: function() ([]string, int) {\n    a := [\"b\", \"a\", \"b\", \"a\"]\n    a.sort()\n    return a, a.length()\n}\n"},
        {"last of an empty array", "point :: struct { x int = 3, name string = \"n\" }\n\nmain :: function() (int, string, bool) {\n    a := []int{}\n    b := []point{}\n    return a.last() ?? -1, (b.last() ?? point{}).name, b.last() == none\n}\n"},
        {"contains and index_of of nested arrays", "main :: function() (bool, int, bool) {\n    lists := [[1, 2], [3], []int{}]\n    probe := [3]\n    return lists.contains(probe), lists.index_of([]int{}) ?? -1, lists.contains([4])\n}\n"},
        {"a fixed array's five", "main :: function() (bool, int, int, int, int) {\n    g := [4]int{}\n    g[0] = 4\n    g[1] = 2\n    g[2] = 8\n    g[3] = 6\n    has := g.contains(8)\n    where := g.index_of(6) ?? -1\n    r := g.reversed()\n"
                                 "    g.swap(0, 2)\n    swapped := g[0] * 1000 + g[1] * 100 + g[2] * 10 + g[3]\n    g.sort()\n    return has, where, r[0] * 1000 + r[1] * 100 + r[2] * 10 + r[3], swapped, g[0] * 1000 + g[1] * 100 + g[2] * 10 + g[3]\n}\n"},
        {"a fixed array of strings reversed into itself", "main :: function() ([3]string, [3]string, bool, int) {\n    names := [3]string{}\n    names[0] = \"a\"\n    names[2] = \"c\"\n    other := names.reversed()\n    names = names.reversed()\n"
                                                         "    names.sort()\n    return names, other, other.contains(\"c\"), other.index_of(\"\") ?? -1\n}\n"},
        {"a fixed array of records", "point :: struct { x int = 0, name string = \"p\" }\n\nmain :: function() ([2]point, int) {\n    spots := [2]point{}\n    spots[1] = point { .x = 4, .name = \"q\" }\n    flipped := spots.reversed()\n    spots.swap(0, 1)\n"
                                     "    return spots, flipped.index_of(point{}) ?? -1\n}\n"},
        {"an insert past the end", "main :: function() int {\n    a := [1]\n    at := 2\n    a.insert(at, 2)\n    return a.length()\n}\n"},
        {"an insert of a negative index", "main :: function() int {\n    a := [\"a\"]\n    at := -1\n    a.insert(at, \"b\")\n    return a.length()\n}\n"},
        {"a remove outside", "point :: struct { x int = 0 }\n\nmain :: function() int {\n    a := [point{}]\n    at := uint8(1)\n    return a.remove(at).x\n}\n"},
        {"a swap outside", "main :: function() []int {\n    a := [1, 2]\n    at := -1\n    a.swap(0, at)\n    return a\n}\n"},
        {"a fixed swap outside", "main :: function() [2]int {\n    a := [2]int{}\n    at := 2\n    a.swap(at, 0)\n    return a\n}\n"},
        {"a negative reserve", "main :: function() int {\n    a := [1]\n    count := int8(-1)\n    a.reserve(count)\n    return a.length()\n}\n"},
        {"a reserve past the bound", "main :: function() int {\n    a := [\"a\"]\n    count := uint64(18446744073709551615)\n    a.reserve(count)\n    return a.length()\n}\n"},
        {"a reserve within the length", "main :: function() ([]int, int) {\n    a := [1, 2, 3]\n    b := a\n    b.reserve(1)\n    b.push(4)\n    return a, b.length()\n}\n"},
        {"an insert at the end", "point :: struct { x int = 0, name string = \"p\" }\n\nmain :: function() ([]int, []point) {\n    a := [1]\n    at := 1\n    a.insert(at, 2)\n    b := [point{}]\n    b.insert(at, point { .x = 3 })\n    return a, b\n}\n"},
    };
    for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(PROGRAMS); index++)
    {
        PYCO_SCRIPT_CHECK(context, runs_alike(context, PROGRAMS[index].text, PROGRAMS[index].name));
    }
    // `sort` of 8 elements charges 24 steps before it starts, with the entry's 25; a `contains` its pairs, the nested
    // arrays' too: 2 for the first list (unequal by length, none), then 1 + 2 for the second.
    const char *const SORTED = "main :: function() []int {\n    a := [5, 4, 3, 2, 1, 0, 9, 8]\n    a.sort()\n    return a\n}\n";
    const char *const FOUND = "main :: function() bool {\n    lists := [[1], [7, 8]]\n    return lists.contains([7, 8])\n}\n";
    // A fixed array's own pairs count nothing, a dynamic array's reached through them their own: the `[4]int`'s none,
    // then the `[3][]int`'s two for `[7, 8]`, its shorter elements none (R33). Its sort is charged as a dynamic one's.
    const char *const FIXED_FOUND = "main :: function() (bool, bool) {\n    g := [4]int{}\n    lists := [3][]int{}\n    lists[1] = [7]\n    lists[2] = [7, 8]\n    return g.contains(1), lists.contains([7, 8])\n}\n";
    const char *const FIXED_SORTED = "main :: function() [8]int {\n    g := [8]int{}\n    g[0] = 5\n    g[7] = -1\n    g.sort()\n    return g\n}\n";
    for (uint64_t budget = 1; budget <= 27; budget++)
    {
        PYCO_SCRIPT_CHECK(context, runs_alike(context, SORTED, {.recursion_limit = 64, .step_budget = budget}, "a sort near its budget"));
        PYCO_SCRIPT_CHECK(context, runs_alike(context, FOUND, {.recursion_limit = 64, .step_budget = budget}, "a contains near its budget"));
        PYCO_SCRIPT_CHECK(context, runs_alike(context, FIXED_FOUND, {.recursion_limit = 64, .step_budget = budget}, "a fixed contains near its budget"));
        PYCO_SCRIPT_CHECK(context, runs_alike(context, FIXED_SORTED, {.recursion_limit = 64, .step_budget = budget}, "a fixed sort near its budget"));
    }
}

void sources_meeting_their_destination_by_any_road_run_alike(test::context_t *context)
{
    // AQ232: the builder copies a by-value source to a temporary first when its place meets the destination's chain,
    // by the IR verifier's own test (ir::meets_chain), whatever road the place came by: in parentheses, through a
    // distinct type's conversion, through two of them, a field of the holder, into an array, into an element and into
    // an element's field, by a push, a store, an insert and an assignment. Each three ways at O0 and optimized, and
    // its results held.
    struct program_row_t
    {
        const char *name;
        const char *text;
        const char *expected;
    };
    static const program_row_t PROGRAMS[] = {
        {"the holder in parentheses, pushed and stored",
         "node :: struct { value int, children []node }\n\nmain :: function() (int, int, int, int) {\n    tree := node{ .value = 1 }\n    tree.children.push((tree))\n    tree.children[0] = (tree)\n"
         "    return tree.children.length(), tree.children[0].children.length(), tree.children[0].children[0].children.length(), tree.children[0].value\n}\n",
         "returned 1, 1, 0, 1"},
        {"the holder through a distinct type's conversion",
         "node :: struct { value int, children []node }\n\nbranch :: distinct node\n\nmain :: function() (int, int, int) {\n    held := branch(node{ .value = 1 })\n    held.children.push(node{ .value = 2 })\n"
         "    held.children.push(node(held))\n    return held.children.length(), held.children[1].children.length(), held.children[1].children[0].children.length()\n}\n",
         "returned 2, 1, 0"},
        {"the holder through two distinct types, pushed, stored and inserted",
         "node :: struct { value int, children []node }\n\ninner :: distinct node\n\nouter :: distinct inner\n\nmain :: function() (int, int, int, int) {\n    held := outer(inner(node{ .value = 1 }))\n"
         "    held.children.push(node{ .value = 2 })\n    held.children.push(node(inner(held)))\n    held.children[0] = node(inner(held))\n    held.children.insert(0, node(inner(held)))\n"
         "    return held.children.length(), held.children[0].children.length(), held.children[1].children.length(), held.children[2].children.length()\n}\n",
         "returned 3, 2, 2, 1"},
        {"a field of the holder in parentheses, into an element's array and an element's field",
         "a :: struct { n int, bs []b }\n\nb :: struct { m int, holders []a, leader a }\n\nwrap :: struct { x a }\n\nmain :: function() (int, int, int, int) {\n    w := wrap{ .x = a{ .n = 1 } }\n    w.x.bs.push(b{ .m = 2 })\n"
         "    w.x.bs[0].holders.push((w.x))\n    w.x.bs.insert(0, b{ .m = 3 })\n    w.x.bs[1].leader = (w.x)\n    return w.x.bs.length(), w.x.bs[1].holders.length(), w.x.bs[1].leader.bs.length(), w.x.bs[0].m\n}\n",
         "returned 2, 1, 2, 3"},
    };
    for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(PROGRAMS); index++)
    {
        PYCO_SCRIPT_CHECK(context, runs_alike(context, PROGRAMS[index].text, PROGRAMS[index].name));
        PYCO_SCRIPT_CHECK(context, runs_as(context, PROGRAMS[index].text, PROGRAMS[index].expected, PROGRAMS[index].name));
    }
}

void text_forms_of_many_fields_of_one_type_run_alike(test::context_t *context)
{
    // AQ233: a struct of six fields of one type, that type holding four of another, written as text when none of their
    // forms is made yet, the struct holding an array of itself too: codegen's forms' walk takes one child without a
    // form at a time, so its stack stays a chain; pushing every such child at once passed twice the table with no
    // cycle (the generator's seed 11441546643379430105 on `sanitize`). Three ways at O0 and optimized, and its result.
    static const char TEXT[] = "q :: struct { n int = 1 }\n\np :: struct { a q, b q, c q, d q }\n\nw :: struct { a p, b p, c p, d p, e p, f p, kids []w }\n\n"
                               "main :: function() (int, string) {\n    value := w{}\n    text := \"{value}\"\n    return text.length(), text[0 ..< 60]\n}\n";
    PYCO_SCRIPT_CHECK(context, runs_alike(context, TEXT, "many fields of one type as text"));
    PYCO_SCRIPT_CHECK(context, runs_as(context, TEXT, "returned 541, \"w { .a = p { .a = q { .n = 1 }, .b = q { .n = 1 }, .c = q { \"", "many fields of one type as text"));
}

void dropped_values_that_do_nothing_are_not_built(test::context_t *context)
{
    // What `_` drops (04 "Discarding a result") and does nothing is not built: a constant, whatever its type and when
    // it has none, as `3` has where nothing gives it one (AQ719), and a name that stands for a function (AQ720). Each
    // kind alone, and first and last of two values; and what does something still does it, once and in its place.
    static const char *const DROPPED[] = {
        "3", "-2.5", "5_000_000_000", "(3)", "1 + 2 * 3", "\"s\"", "\"{3} {HALF}\"", "true", "1 < 2", "int8(3)", "math.PI", "COUNT", "HALF", "HALF * 2 + COUNT", "WORD", "WORDS", "WORDS[1]", "AT", "AT.x", "[1, 2]", "[0.5, 1]", "[2]int{}", "[\"a\": 1]",
        "point { .x = 3 }", "tone.low", "shape.line(3)", "vec3(1.0)", "UP", "UP.xy", "if YES then 1 else 2", "if YES then \"a\" else \"b\"",
        "grown", "(grown)", "largest[int]", "(largest[float])", "work", "(work)", "items", "held", "held.x", "\"{n}\"", "[n]", "1 << n", "if n > 1 then 1 else 2.5",
    };
    static const char HEAD[] = "import math\n\nHALF :: 0.5\nCOUNT :: 3\nYES :: true\nWORD :: \"w\"\nWORDS :: [\"a\", \"b\"]\nAT :: point { .x = 1 }\nUP :: vec3 { .y = 1 }\n\npoint :: struct { x int, y int = 2 }\n\ntone :: enum { low, high }\n\n"
                               "shape :: enum { dot, line(length int) }\n\nlargest :: function[T: ordered](a T, b T) T {\n    return if a > b then a else b\n}\n\ngrown :: function(n int) int {\n    return n + 1\n}\n\n"
                               "main :: function() int {\n    at := AT\n    numbers := [1, 2]\n    return dropped(numbers, grown, at)\n}\n\ndropped :: function(&items span[int], work function(int) int, &held point) int {\n    n := 4\n";
    static const char *const FORMS[][2] = {{"    _ = ", "\n"}, {"    _, n = ", ", 4\n"}, {"    n, _ = 4, ", "\n"}, {"    _, m := ", ", 4\n    n = m\n"}, {"    m, _ := 4, ", "\n    n = m\n"}};
    for (const char *dropped : DROPPED)
    {
        for (const char *const *form : FORMS)
        {
            bool wide = strcmp(dropped, "5_000_000_000") == 0 && strstr(form[0], ":=") != nullptr; // a declaration's takes its default type
            char line[96] = {};
            char text[1536] = {};
            snprintf(line, sizeof(line), "%s%s%s", form[0], dropped, form[1]);
            snprintf(text, sizeof(text), "%s%s    return n + 3\n}\n", HEAD, line);
            PYCO_SCRIPT_CHECK(context, wide || runs_as(context, text, "returned 7", line));
        }
    }
    static const char DOES[] = "counted :: function(&mutable n int, more int) int {\n    n = n * 10 + more\n    return n\n}\n\nnamed :: function(&mutable n int, more int) string {\n    n = n * 10 + more\n    return \"at {n}\"\n}\n\n"
                               "main :: function() (int, int) {\n    n := 0\n    _ = counted(&mutable n, 1)\n    _, kept, _ := named(&mutable n, 2), counted(&mutable n, 3), counted(&mutable n, 4)\n    _, _ = counted(&mutable n, 5), 7\n    return n, kept\n}\n";
    PYCO_SCRIPT_CHECK(context, runs_as(context, DOES, "returned 12345, 123", "what is dropped and does something"));
}

void deep_trees_run_alike(test::context_t *context)
{
    // 06 R46: a type that holds an array of itself nests as deep as its data, and no walk over a value recurses, the
    // VM's and both oracles': a tree 100,000 deep built, copied, compared with its copy and with a changed one, walked
    // down by assignment and dropped; returned whole, so each run's outcome walks it; written as text; a slice of it
    // kept past its owner; released by a trap. Then an expression tree evaluated by a recursive function with `match`
    // and written as text; a constant tree, its array a program array, copied out and pushed; and a type 100 arrays
    // deep. Each three ways at O0 and optimized, each run ending with nothing live, and its results held by runs_as.
    struct program_row_t
    {
        const char *name;
        const char *text;
        const char *expected; // what the IR's run returns, held by runs_as, or null for a value too large to write
    };
    static const char DEEP[] = "node :: struct { value int, children []node }\n\nbuild :: function(depth int) node {\n    tree := node{ .value = -1 }\n    for index in 0 ..< depth {\n"
                               "        outer := node{ .value = index }\n        outer.children.push(tree)\n        tree = outer\n    }\n    return tree\n}\n\n";
    static const program_row_t PROGRAMS[] = {
        {"a tree 100,000 deep built, copied, compared, walked and dropped",
         "main :: function() (int, bool, bool, int) {\n    tree := build(100000)\n    copy := tree\n    same := tree == copy\n    copy.children[0].children[0].value = 7\n    differs := tree == copy\n"
         "    depth := 0\n    at := tree\n    while at.children.length() > 0 {\n        at = at.children[0]\n        depth++\n    }\n    return depth, same, differs, at.value\n}\n",
         "returned 100000, true, false, -1"},
        {"a tree 100,000 deep returned whole", "main :: function() node {\n    return build(100000)\n}\n", nullptr},
        {"a tree 100,000 deep written as text",
         "main :: function() (int, string) {\n    tree := build(100000)\n    text := \"{tree}\"\n    return text.length(), text[0 ..< 60]\n}\n",
         "returned 3888932, \"node { .value = 99999, .children = [node { .value = 99998, .\""},
        {"a slice of a deep tree kept past its owner",
         "main :: function() (int, int) {\n    tree := build(100000)\n    part := tree.children[0 ..< 1]\n    tree = node{}\n    return part[0].value, part[0].children[0].value\n}\n", "returned 99998, 99997"},
        {"a deep tree released by a trap", "main :: function() int {\n    tree := build(100000)\n    at := 1\n    return tree.children[at].value\n}\n", "trapped with index_out_of_bounds at 16:12"},
    };
    for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(PROGRAMS); index++)
    {
        core::string_builder_t text = {.bytes = {.allocator = context->allocator}};
        PYCO_SCRIPT_REQUIRE(context, core::append(&text, core::text(DEEP)) && core::append(&text, core::text(PROGRAMS[index].text)) && core::append_byte(&text, '\0'));
        // Building is about 10 steps a level and each walk 1 a pair, far under this budget.
        interpreter::limits_t limits = {.recursion_limit = 200, .step_budget = 100000000};
        PYCO_SCRIPT_CHECK(context, runs_alike(context, text.bytes.data, limits, PROGRAMS[index].name));
        PYCO_SCRIPT_CHECK(context, PROGRAMS[index].expected == nullptr || runs_as(context, text.bytes.data, limits, PROGRAMS[index].expected, PROGRAMS[index].name));
        core::destroy(&text);
    }
    static const char EXPRESSION[] = "expr :: enum { number(value int), sum(terms []expr), product(terms []expr) }\n\nevaluate :: function(e expr) int {\n    match e {\n        .number(value) => return value\n"
                                     "        .sum(terms) => {\n            total := 0\n            for term in terms {\n                total += evaluate(term)\n            }\n            return total\n        }\n"
                                     "        .product(terms) => {\n            total := 1\n            for term in terms {\n                total *= evaluate(term)\n            }\n            return total\n        }\n    }\n}\n\n"
                                     "main :: function() (int, string) {\n    inner := expr.sum([expr.number(2), expr.number(3)])\n    whole := expr.sum([expr.product([inner, expr.number(4)]), expr.sum([]expr{}), expr.number(1)])\n"
                                     "    return evaluate(whole), \"{whole}\"\n}\n";
    PYCO_SCRIPT_CHECK(context, runs_alike(context, EXPRESSION, "an expression tree evaluated by a recursive function with match"));
    // A constant of the type whose literal is not empty (R46, 18): its array a program array, copied out and pushed.
    static const char ROOTED[] = "node :: struct { value int, children []node }\n\nROOT :: node{ .value = 1, .children = [node{ .value = 2 }] }\n\n"
                                 "main :: function() (int, int, int) {\n    tree := ROOT\n    tree.children.push(ROOT)\n    return ROOT.children.length(), tree.children.length(), tree.children[1].children[0].value\n}\n";
    PYCO_SCRIPT_CHECK(context, runs_alike(context, ROOTED, "a constant tree"));
    PYCO_SCRIPT_CHECK(context, runs_as(context, ROOTED, "returned 1, 2, 2", "a constant tree"));
    // A type 100 arrays deep with no cycle, which E9918 counts as 2 levels since R25: a literal of it built at run
    // time, copied, an element written in the copy, compared, written as text and released.
    core::string_builder_t nested = {.bytes = {.allocator = context->allocator}};
    core::string_builder_t expected = {.bytes = {.allocator = context->allocator}};
    bool made = core::append(&nested, core::text("main :: function() (bool, bool, string) {\n    seven := 7\n    deep := "));
    for (uint32_t level = 0; level < 100 && made; level++)
    {
        made = core::append_byte(&nested, '[');
    }
    made = made && core::append(&nested, core::text("seven"));
    for (uint32_t level = 0; level < 100 && made; level++)
    {
        made = core::append_byte(&nested, ']');
    }
    made = made && core::append(&nested, core::text("\n    copy := deep\n    same := copy == deep\n    copy"));
    for (uint32_t level = 0; level < 99 && made; level++)
    {
        made = core::append(&nested, core::text("[0]"));
    }
    made = made && core::append(&nested, core::text("[0] = 8\n    return same, copy == deep, \"{deep}\"\n}\n")) && core::append_byte(&nested, '\0');
    made = made && core::append(&expected, core::text("returned true, false, \""));
    for (uint32_t level = 0; level < 100 && made; level++)
    {
        made = core::append_byte(&expected, '[');
    }
    made = made && core::append(&expected, core::text("7"));
    for (uint32_t level = 0; level < 100 && made; level++)
    {
        made = core::append_byte(&expected, ']');
    }
    made = made && core::append(&expected, core::text("\"")) && core::append_byte(&expected, '\0');
    PYCO_SCRIPT_REQUIRE(context, made);
    PYCO_SCRIPT_CHECK(context, runs_alike(context, nested.bytes.data, "a type 100 arrays deep"));
    PYCO_SCRIPT_CHECK(context, runs_as(context, nested.bytes.data, expected.bytes.data, "a type 100 arrays deep"));
    core::destroy(&nested);
    core::destroy(&expected);
    PYCO_SCRIPT_CHECK(context, runs_as(context, EXPRESSION, "returned 21, \"expr.sum([expr.product([expr.sum([expr.number(2), expr.number(3)]), expr.number(4)]), expr.sum([]expr{}), expr.number(1)])\"",
                                       "an expression tree evaluated by a recursive function with match"));
}

void types_holding_arrays_of_themselves_run_alike(test::context_t *context)
{
    // 06 R25 on bytecode three ways at O0 and optimized: a struct holding an array of itself built by `push` and read
    // two and three deep; a cycle of two structs through arrays; 092's shape, the tree assigned its own child, popped
    // child and removed child (R29's order: the storage held across the slot's release); `last` and `==` of trees,
    // equal, unequal and sharing one storage; `contains` and `index_of` on `[]node`; a reference loop over the children
    // pushing into each; a tree's text form; and trees released at a scope's end, by assignment and at the run's end,
    // which the evaluator's leak check holds.
    struct program_row_t
    {
        const char *name;
        const char *text;
    };
    static const program_row_t PROGRAMS[] = {
        {"a tree built and read three deep",
         "node :: struct { value int, children []node }\n\nmain :: function() (int, int, int) {\n    tree := node{ .value = 1 }\n    tree.children.push(node{ .value = 2 })\n    tree.children[0].children.push(node{ .value = 3 })\n"
         "    tree.children.push(node{ .value = 4 })\n    return tree.children[0].children[0].value, tree.children.length(), tree.children[1].value\n}\n"},
        {"two structs through arrays, and the tree pushed into its own children",
         "a :: struct { n int, bs []b }\nb :: struct { m int, holders []a }\n\nmain :: function() (int, int, int) {\n    x := a{ .n = 1 }\n    x.bs.push(b{ .m = 2 })\n    inner := a{ .n = 5 }\n    inner.bs.push(b{ .m = 6 })\n    x.bs[0].holders.push(inner)\n    x.bs[0].holders[0].n = 7\n"
         "    x.bs.push(x.bs[0])\n    return x.bs[0].holders[0].n + x.n, x.bs[0].holders[0].bs.length(), x.bs[1].m\n}\n"},
        // AQ226, AQ227: a by-value source that is a path meeting the destination's is copied first, so the storage
        // never holds itself (the reading cut's interpreter leak check showed the shape); each run ends with nothing
        // live.
        {"the tree pushed into and stored into its own children",
         "node :: struct { value int, children []node }\n\nmain :: function() (int, int, int) {\n    tree := node{ .value = 1 }\n    tree.children.push(node{ .value = 2 })\n    tree.children.push(tree)\n    tree.children[0] = tree\n"
         "    tree.children.insert(0, tree)\n    return tree.children.length(), tree.children[2].children.length(), tree.children[1].children[0].value\n}\n"},
        {"the tree pushed through an element receiver, a field and a mutable parameter",
         "a :: struct { n int, bs []b }\nb :: struct { m int, holders []a }\nwrap :: struct { x a }\n\nfill :: function(&mutable t a) {\n    t.bs[0].holders.push(t)\n    t.bs[0].holders[0].bs[0].holders.push(t.bs[0].holders[0])\n}\n\n"
         "main :: function() (int, int, int) {\n    x := a{ .n = 1 }\n    x.bs.push(b{ .m = 2 })\n    x.bs[0].holders.push(x)\n    w := wrap{ .x = x }\n    w.x.bs[0].holders.push(w.x)\n    fill(&mutable x)\n"
         "    return x.bs[0].holders.length(), w.x.bs[0].holders.length(), x.bs[0].holders[0].bs[0].holders.length()\n}\n"},
        {"the tree assigned its own child",
         "node :: struct { value int, children []node }\n\nmain :: function() (int, int) {\n    tree := node{ .value = 1 }\n    tree.children.push(node{ .value = 2 })\n    tree.children[0].children.push(node{ .value = 3 })\n"
         "    tree = tree.children[0]\n    return tree.value, tree.children[0].value\n}\n"},
        {"the tree assigned its own popped child",
         "node :: struct { value int, children []node }\n\nmain :: function() (int, int) {\n    tree := node{ .value = 1 }\n    tree.children.push(node{ .value = 2 })\n    tree.children[0].children.push(node{ .value = 3 })\n"
         "    tree = tree.children.pop()\n    return tree.value, tree.children.length()\n}\n"},
        {"the tree assigned its own removed child",
         "node :: struct { value int, children []node }\n\nmain :: function() (int, int) {\n    tree := node{ .value = 1 }\n    tree.children.push(node{ .value = 2 })\n    tree.children.push(node{ .value = 5 })\n"
         "    tree.children[0].children.push(node{ .value = 3 })\n    tree = tree.children.remove(0)\n    return tree.value, tree.children[0].value\n}\n"},
        {"last and the children of a child",
         "node :: struct { value int, children []node }\n\nmain :: function() (int, int) {\n    tree := node{ .value = 1 }\n    tree.children.push(node{ .value = 2 })\n    tree.children.push(node{ .value = 3 })\n"
         "    tree.children[1].children.push(node{ .value = 4 })\n    kid := tree.children.last() ?? node{}\n    none_of := kid.children[0].children.last() ?? node{ .value = -1 }\n    return kid.children[0].value, none_of.value\n}\n"},
        {"equality of trees, and of a tree with itself",
         "node :: struct { value int, children []node }\n\nmake :: function(v int) node {\n    tree := node{ .value = v }\n    tree.children.push(node{ .value = v + 1 })\n    tree.children[0].children.push(node{ .value = v + 2 })\n    return tree\n}\n\n"
         "main :: function() (bool, bool, bool, bool) {\n    one := make(1)\n    two := make(1)\n    three := make(2)\n    same := one\n    two.children[0].children.push(node{})\n    return one == same, one == three, one == two, one.children == same.children\n}\n"},
        {"contains and index_of on a tree's children",
         "node :: struct { value int, children []node }\n\nmain :: function() (bool, bool, int, int) {\n    tree := node{}\n    tree.children.push(node{ .value = 2 })\n    tree.children.push(node{ .value = 3 })\n    tree.children[1].children.push(node{ .value = 4 })\n"
         "    probe := node{ .value = 3 }\n    probe.children.push(node{ .value = 4 })\n    return tree.children.contains(node{ .value = 2 }), tree.children.contains(node{ .value = 4 }), tree.children.index_of(probe) ?? -1, tree.children.index_of(node{ .value = 9 }) ?? -1\n}\n"},
        {"a reference loop over the children pushing into each",
         "node :: struct { value int, children []node }\n\nmain :: function() (int, int) {\n    tree := node{ .value = 1 }\n    tree.children.push(node{ .value = 2 })\n    tree.children.push(node{ .value = 3 })\n"
         "    for &mutable child in tree.children {\n        child.children.push(node{ .value = child.value * 10 })\n    }\n    total := 0\n    for child in tree.children {\n        for grand in child.children {\n            total += grand.value\n        }\n    }\n"
         "    return total, tree.children[1].children.length()\n}\n"},
        {"a tree's text form",
         "node :: struct { value int, children []node }\n\nmain :: function() (int, string) {\n    tree := node{ .value = 1 }\n    tree.children.push(node{ .value = 2 })\n    tree.children[0].children.push(node{ .value = 3 })\n"
         "    text := \"{tree}\"\n    return text.length(), \"{tree.children[0].children}\"\n}\n"},
        {"a tree of floats with a NaN compared with itself",
         "fnode :: struct { value float, children []fnode }\n\nmain :: function() (bool, bool, bool) {\n    zero := 0.0\n    tree := fnode{ .value = 1.0 }\n    tree.children.push(fnode{ .value = zero / zero })\n    same := tree\n"
         "    plain := fnode{ .value = 2.0 }\n    plain.children.push(fnode{ .value = 3.0 })\n    copy := plain\n    return tree == same, tree.children == same.children, plain == copy\n}\n"},
        {"trees released at a scope's end, by assignment and at the run's end",
         "node :: struct { value int, children []node }\n\nmake :: function(depth int) node {\n    tree := node{ .value = depth }\n    if depth > 0 {\n        tree.children.push(make(depth - 1))\n        tree.children.push(make(depth - 1))\n    }\n    return tree\n}\n\n"
         "main :: function() (int, int) {\n    kept := make(3)\n    count := 0\n    {\n        dropped := make(4)\n        count += dropped.children.length()\n    }\n    kept = make(2)\n    kept = kept.children[0]\n    return count, kept.value\n}\n"},
    };
    for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(PROGRAMS); index++)
    {
        PYCO_SCRIPT_CHECK(context, runs_alike(context, PROGRAMS[index].text, PROGRAMS[index].name));
    }
}

void maps_run_alike_on_bytecode(test::context_t *context)
{
    // plans/005-data 07-1 on bytecode three ways at O0 and optimized, the IR suite's map programs (ir/map_tests.cpp)
    // and more: a map's block, its rows, copy on write, `==`, the text form, the program's maps built at load in the
    // one order R22 makes constants in, a struct holding a map (the checker's map arm of `_type_layout`), and the
    // queue's shape, each run's results compared entry by entry in order and every count released.
    struct program_row_t
    {
        const char *name;
        const char *text;
    };
    static const program_row_t PROGRAMS[] = {
        {"a literal, its length and a read", "main :: function() ([string: int], int, int, int) {\n    scores := [\"ana\": 3, \"bo\": 5]\n    return scores, scores.length(), scores[\"ana\"] ?? 0, scores[\"cy\"] ?? -1\n}\n"},
        {"the empty map", "main :: function() ([string: int], int) {\n    scores := [string: int]{}\n    return scores, scores.length()\n}\n"},
        {"an insert keeps its order, a replace its place",
         "main :: function() [string: int] {\n    scores := [\"ana\": 3]\n    scores[\"cy\"] = 1\n    scores[\"bo\"] = 5\n    scores[\"ana\"] = 4\n    return scores\n}\n"},
        // AQ443: a replace in a shared map with a dead entry before its key, which the copy that makes it its own
        // compacts: the value at the key's position in the copy (the evaluator wrote it at the shared block's, past the
        // copy's end).
        {"a replace in a shared map past a dead entry",
         "main :: function() ([string: int], [string: int], int) {\n    scores := [\"a\": 1, \"b\": 2, \"c\": 3]\n    _ = scores.remove(\"a\")\n    other := scores\n    scores[\"c\"] = 30\n"
         "    return scores, other, (scores[\"c\"] ?? 0) + (other[\"c\"] ?? 0)\n}\n"},
        {"remove gives the value and a reinsert goes last",
         "main :: function() (?int, ?int, [string: int]) {\n    scores := [\"ana\": 3, \"bo\": 5, \"cy\": 1]\n    taken := scores.remove(\"ana\")\n    missing := scores.remove(\"zed\")\n    scores[\"ana\"] = 7\n"
         "    return taken, missing, scores\n}\n"},
        {"contains, keys, values and clear",
         "main :: function() (bool, bool, []string, []int, int) {\n    scores := [\"ana\": 3, \"bo\": 5]\n    keys := scores.keys()\n    values := scores.values()\n    has := scores.contains(\"bo\")\n"
         "    lacks := scores.contains(\"cy\")\n    scores.clear()\n    return has, lacks, keys, values, scores.length()\n}\n"},
        {"the by-value loops in insertion order",
         "main :: function() (int, string) {\n    scores := [\"bo\": 5, \"ana\": 3]\n    scores[\"cy\"] = 1\n    total := 0\n    order := \"\"\n    for value in scores {\n        total += value\n    }\n"
         "    for name, value in scores {\n        order += \"{name}{value} \"\n    }\n    return total, order\n}\n"},
        {"a loop walks the map as it began",
         "main :: function() (int, [int: int]) {\n    counts := [1: 1, 2: 2]\n    seen := 0\n    for key, value in counts {\n        counts[key + 10] = value\n        seen += 1\n    }\n    return seen, counts\n}\n"},
        {"a copy is shared until one side changes it",
         "main :: function() ([string: int], [string: int]) {\n    first := [\"a\": 1]\n    second := first\n    second[\"b\"] = 2\n    first[\"a\"] = 9\n    return first, second\n}\n"},
        {"equality in any order",
         "main :: function() (bool, bool, bool) {\n    a := [\"x\": 1, \"y\": 2]\n    b := [\"y\": 2, \"x\": 1]\n    c := [\"x\": 1, \"y\": 3]\n    return a == b, a == c, a != c\n}\n"},
        {"the text form", "main :: function() (string, string) {\n    scores := [\"ana\": 4, \"cy\": 1]\n    empty := [int: bool]{}\n    return \"{scores}\", \"{empty}\"\n}\n"},
        {"strings made at run time, found and kept past their map's change",
         "main :: function() (?string, string, ?string, [int: string]) {\n    made := \"a\"\n    made += \"b\"\n    names := [1: made + \"c\", 2: made + \"d\"]\n    found := names[1]\n    other := names[2] ?? \"\"\n    names[1] = made + \"e\"\n"
         "    last := names[1]\n    last = names[2]\n    names.clear()\n    names[3] = made + \"f\"\n    return found, other, last, names\n}\n"},
        {"a literal of values made at run time, equal keys keep the first's place (R10)",
         "make :: function(first string, second string) [string: int] {\n    return [first: 1, \"z\": 2, second: 3]\n}\n\nmain :: function() ([string: int], [string: int]) {\n    return make(\"a\", \"b\"), make(\"a\", \"a\")\n}\n"},
        {"a constant map copied out and changed",
         "SCORES :: [\"ana\": 3, \"bo\": 5]\n\nmain :: function() ([string: int], [string: int], int) {\n    mine := SCORES\n    mine[\"cy\"] = 1\n    return SCORES, mine, SCORES[\"bo\"] ?? 0\n}\n"},
        {"struct keys and struct values",
         "cell :: struct { x int, name string }\n\npoint :: struct { x int, y int }\n\nmain :: function() (int, ?point, [cell: point]) {\n    spots := [cell { .x = 1, .name = \"a\" }: point { .x = 2, .y = 3 }]\n"
         "    spots[cell { .x = 1, .name = \"b\" }] = point { .x = 4, .y = 5 }\n    spots[cell { .x = 1, .name = \"a\" }] = point { .x = 6, .y = 7 }\n    return spots.length(), spots[cell { .x = 1, .name = \"b\" }], spots\n}\n"},
        {"maps of arrays and of maps",
         "main :: function() ([string: []int], [int: [string: bool]], int) {\n    lists := [\"a\": [1, 2]]\n    lists[\"b\"] = [3]\n    nested := [1: [\"x\": true]]\n    inner := nested[1] ?? [string: bool]{}\n"
         "    inner[\"y\"] = false\n    nested[2] = inner\n    return lists, nested, (lists[\"a\"] ?? []int{}).length()\n}\n"},
        {"enum keys and integer keys of every width",
         "level :: enum { low, high }\n\nmain :: function() (int, int, int) {\n    by_level := [level.low: 1, level.high: 2]\n    small := [int8(-1): 5, int8(1): 6]\n    wide := [uint64(18446744073709551615): 7]\n"
         "    return by_level[level.high] ?? 0, small[int8(-1)] ?? 0, wide[uint64(18446744073709551615)] ?? 0\n}\n"},
        {"a struct holding a map, its field laid out as a word",
         "bag :: struct { name string, counts [string: int], total int }\n\nmain :: function() (bag, int) {\n    held := bag { .name = \"a\", .counts = [\"x\": 1], .total = 2 }\n    held.counts[\"y\"] = 3\n"
         "    copied := held\n    copied.counts[\"z\"] = 4\n    return held, copied.counts.length()\n}\n"},
        {"constants of each nesting, in R22's one order",
         "cell :: struct { name string, spots [string: []int] }\n\nTABLE :: [[\"a\": 1], [\"b\": 2, \"c\": 3]]\n\nNESTED :: [\"x\": [[1: true], [2: false, 3: true]], \"y\": [][int: bool]{}]\n\n"
         "CELLS :: [cell { .name = \"a\", .spots = [\"p\": [1, 2]] }, cell { .name = \"b\", .spots = [\"q\": [3]] }]\n\n"
         "main :: function() ([][string: int], [string: [][int: bool]], []cell, int) {\n    total := (TABLE[1][\"c\"] ?? 0) + ((NESTED[\"x\"] ?? [][int: bool]{})[1].length()) + ((CELLS[1].spots[\"q\"] ?? []int{})[0])\n"
         "    return TABLE, NESTED, CELLS, total\n}\n"},
        {"a removal past R2's bound compacts, a queue's shape",
         "main :: function() (int, int, [int: int]) {\n    queue := [int: int]{}\n    for turn in 0 ..< 200 {\n        queue[turn] = turn * 2\n        if turn >= 5 {\n            _ = queue.remove(turn - 5)\n        }\n    }\n"
         "    total := 0\n    for value in queue {\n        total += value\n    }\n    return queue.length(), total, queue\n}\n"},
    };
    for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(PROGRAMS); index++)
    {
        PYCO_SCRIPT_CHECK(context, runs_alike(context, PROGRAMS[index].text, PROGRAMS[index].name));
    }
}

void targets_with_bindings_run_alike(test::context_t *context)
{
    // AQ245: a path written through whose index holds a `match` arm's binding, in every place a path is written: a
    // store, `+=`, `++`, a `&mutable` argument, an element's field, a fixed array's element and a map's key, three ways
    // at O0 and optimized. Each faulted the compile since its form was built (the pre-walk walked none of its path).
    struct program_row_t
    {
        const char *name;
        const char *text;
    };
#define PYCO_SCRIPT_LEVEL "level :: enum { low, high(a int) }\n\npoint :: struct { x int, y int }\n\nbump :: function(&mutable value int) {\n    value += 100\n}\n\n"
    static const program_row_t PROGRAMS[] = {
        {"a store", PYCO_SCRIPT_LEVEL "main :: function() []int {\n    items := [1, 2, 3]\n    x := level.high(5)\n    items[match x {\n        .low => 0\n        .high(y) => y - 4\n    }] = 7\n    return items\n}\n"},
        {"a compound store", PYCO_SCRIPT_LEVEL "main :: function() []int {\n    items := [1, 2, 3]\n    x := level.high(5)\n    items[match x {\n        .low => 0\n        .high(y) => y - 3\n    }] += 10\n    return items\n}\n"},
        {"an increment", PYCO_SCRIPT_LEVEL "main :: function() []int {\n    items := [1, 2, 3]\n    x := level.high(5)\n    items[match x {\n        .low => 1\n        .high(y) => y - 5\n    }]++\n    return items\n}\n"},
        {"a reference argument", PYCO_SCRIPT_LEVEL "main :: function() []int {\n    items := [1, 2, 3]\n    x := level.high(5)\n    bump(&mutable items[match x {\n        .low => 0\n        .high(y) => y - 4\n    }])\n    return items\n}\n"},
        {"an element's field", PYCO_SCRIPT_LEVEL "main :: function() []point {\n    points := [point { .x = 1 }, point { .x = 2 }]\n    x := level.high(5)\n    points[match x {\n        .low => 0\n        .high(y) => y - 4\n    }].y = 9\n    return points\n}\n"},
        {"a fixed array's element", PYCO_SCRIPT_LEVEL "main :: function() [3]int {\n    fixed := [3]int{}\n    x := level.high(5)\n    fixed[match x {\n        .low => 0\n        .high(y) => y - 3\n    }] = 4\n    return fixed\n}\n"},
        {"a map's key", PYCO_SCRIPT_LEVEL "main :: function() [int: int] {\n    m := [int: int]{}\n    x := level.high(5)\n    m[match x {\n        .low => 0\n        .high(y) => y\n    }] = 1\n    return m\n}\n"},
        {"an index that traps", PYCO_SCRIPT_LEVEL "main :: function() []int {\n    items := [1, 2, 3]\n    x := level.high(9)\n    items[match x {\n        .low => 0\n        .high(y) => y\n    }] = 7\n    return items\n}\n"},
    };
#undef PYCO_SCRIPT_LEVEL
    for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(PROGRAMS); index++)
    {
        PYCO_SCRIPT_CHECK(context, runs_alike(context, PROGRAMS[index].text, PROGRAMS[index].name));
    }
}

void a_type_holding_a_map_of_itself_runs_alike(test::context_t *context)
{
    // 005/07 R12, AQ254: a struct that holds a map of its own type, its record made as an array's (R25): built,
    // walked, copied, written, compared, written as text and released alike on the interpreter, the evaluator and the
    // VM, at O0 and optimized, nothing left live. Chains 50,000 deep are released and compared, and one 5,000 deep
    // written as text, with no recursion on the native stack (06 R47's queue and stacks); and a tree stored in its own
    // map is copied apart first (R47: no storage reaches itself).
    struct program_row_t
    {
        const char *name;
        const char *text;
    };
#define PYCO_SCRIPT_NODE "node :: struct { value int, children [string: node] }\n\ntotal :: function(&tree node) int {\n    sum := tree.value\n    for child in tree.children {\n        sum += total(child)\n    }\n    return sum\n}\n\n"
    static const program_row_t PROGRAMS[] = {
        {"a tree of three", PYCO_SCRIPT_NODE "main :: function() int {\n    root := node{ .value = 1 }\n    leaf := node{ .value = 2 }\n    root.children[\"a\"] = leaf\n    root.children[\"b\"] = node{ .value = 3 }\n    return total(root)\n}\n"},
        {"a chain 50,000 deep", PYCO_SCRIPT_NODE "main :: function() int {\n    chain := node{ .value = 0 }\n    for step in 1 ..< 50000 {\n        next := node{ .value = step }\n        next.children[\"next\"] = chain\n        chain = next\n    }\n    return chain.value + chain.children.length()\n}\n"},
        {"a tree stored in its own map", PYCO_SCRIPT_NODE "main :: function() int {\n    tree := node{ .value = 1 }\n    tree.children[\"a\"] = node{ .value = 2 }\n    tree.children[\"self\"] = tree\n    return total(tree)\n}\n"},
        {"two chains 50,000 deep compared", PYCO_SCRIPT_NODE "chain :: function(depth int) node {\n    made := node{ .value = 0 }\n    for step in 1 ..< depth {\n        next := node{ .value = step }\n        next.children[\"next\"] = made\n        made = next\n    }\n    return made\n}\n\nmain :: function() (bool, bool) {\n    a := chain(50000)\n    b := chain(50000)\n    c := chain(49999)\n    return a == b, a == c\n}\n"},
        {"a chain 5,000 deep written as text", PYCO_SCRIPT_NODE "main :: function() int {\n    made := node{ .value = 0 }\n    for step in 1 ..< 5000 {\n        next := node{ .value = step % 10 }\n        next.children[\"n\"] = made\n        made = next\n    }\n    return \"{made}\".length()\n}\n"},
        {"a copy written apart", PYCO_SCRIPT_NODE "main :: function() (int, int) {\n    root := node{ .value = 1 }\n    root.children[\"a\"] = node{ .value = 2 }\n    copy := root\n    copy.children[\"b\"] = node{ .value = 5 }\n    return total(root), total(copy)\n}\n"},
    };
#undef PYCO_SCRIPT_NODE
    for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(PROGRAMS); index++)
    {
        PYCO_SCRIPT_CHECK(context, runs_alike(context, PROGRAMS[index].text, PROGRAMS[index].name));
    }
}

void map_reference_bindings_run_alike(test::context_t *context)
{
    // 005/07 R20: `if &value := scores[key]` and `if &mutable value := scores[key]`, one key's value bound where the
    // map holds it, alike on the interpreter, the evaluator and the VM at O0 and optimized: 09's grouping example, a
    // scalar written back (`map_value_store`) and a record in place (`map_value_element_mutable`), `&` reads, `else
    // if`, the `else` that inserts, a map through a field and an element with a struct key, writes kept through
    // `return` and `break`, and, the auditor's condition, a shared map with removed entries, made its own (`map_own`)
    // before the key's position is taken (`map_find`), so the binding writes the entry it names and the other holder
    // keeps its own; and an absent key on such a map under `&mutable` and under `&`, the map inserted into after the
    // `if`, where the hold has ended.
    struct program_row_t
    {
        const char *name;
        const char *text;
    };
#define PYCO_SCRIPT_POINT "point :: struct { x int, y int }\n\n"
    static const program_row_t PROGRAMS[] = {
        {"the grouping example", "main :: function() [string: []int] {\n    groups := [string: []int]{}\n    for item in [1, 2, 3, 4, 5] {\n        key := if item % 2 == 0 then \"even\" else \"odd\"\n        if &mutable group := groups[key] {\n            group.push(item)\n        } else {\n            groups[key] = [item]\n        }\n    }\n    return groups\n}\n"},
        {"a scalar counted in place", "main :: function() [string: int] {\n    counts := [\"a\": 1]\n    for word in [\"a\", \"b\", \"a\", \"c\", \"b\"] {\n        if &mutable count := counts[word] {\n            count += 1\n        } else {\n            counts[word] = 1\n        }\n    }\n    return counts\n}\n"},
        {"a `&` binding reads", PYCO_SCRIPT_POINT "main :: function() (int, int) {\n    spots := [\"a\": point { .x = 1, .y = 2 }, \"b\": point { .x = 3, .y = 4 }]\n    scores := [\"a\": 10]\n    total := 0\n    if &spot := spots[\"b\"] {\n        total += spot.x + spot.y\n    }\n    if &score := scores[\"z\"] {\n        total += score\n    } else {\n        total += 1000\n    }\n    return total, spots.length()\n}\n"},
        {"a record written in place, `else if` beside it", PYCO_SCRIPT_POINT "main :: function() [string: point] {\n    spots := [\"a\": point { .x = 1, .y = 2 }]\n    if &mutable spot := spots[\"z\"] {\n        spot.x = 50\n    } else if &mutable other := spots[\"a\"] {\n        other.y += 100\n    } else {\n        spots[\"n\"] = point {}\n    }\n    return spots\n}\n"},
        {"a shared map with removed entries, scalars", "main :: function() ([string: int], [string: int]) {\n    scores := [\"a\": 1, \"b\": 2, \"c\": 3, \"d\": 4]\n    _ = scores.remove(\"a\")\n    _ = scores.remove(\"b\")\n    kept := scores\n    if &mutable value := scores[\"d\"] {\n        value += 100\n    }\n    return scores, kept\n}\n"},
        {"a shared map with removed entries, records", PYCO_SCRIPT_POINT "main :: function() ([string: point], [string: point]) {\n    spots := [\"a\": point { .x = 1 }, \"b\": point { .x = 2 }, \"c\": point { .x = 3 }]\n    _ = spots.remove(\"a\")\n    kept := spots\n    if &mutable spot := spots[\"c\"] {\n        spot.y = 9\n    }\n    return spots, kept\n}\n"},
        {"through a field and an element, a struct key", PYCO_SCRIPT_POINT "holder :: struct { maps [][point: int] }\n\nmain :: function() holder {\n    h := holder { .maps = [[point { .x = 1 }: 5]] }\n    if &mutable n := h.maps[0][point { .x = 1 }] {\n        n *= 3\n    }\n    got := 0\n    if &n := h.maps[0][point { .x = 1 }] {\n        got = n\n    } else {\n        h.maps[0][point { .x = 3 }] = 1\n    }\n    if &n := h.maps[0][point { .x = 2 }] {\n        got += n\n    } else {\n        h.maps[0][point { .x = 3 }] = got\n    }\n    return h\n}\n"},
        {"an absent key on a shared map with removed entries, both modes, the hold ended with the block", "main :: function() ([string: int], [string: int], int) {\n    scores := [\"a\": 1, \"b\": 2, \"c\": 3]\n    _ = scores.remove(\"a\")\n    kept := scores\n    other := kept\n    got := 0\n    if &mutable value := scores[\"a\"] {\n        value = 100\n    } else {\n        got = -1\n    }\n    if &value := kept[\"c\"] {\n        got += value\n    }\n    if &value := other[\"zz\"] {\n        got += value\n    } else {\n        got -= 10\n    }\n    scores[\"d\"] = 4\n    return scores, kept, got\n}\n"},
        {"a write kept through `return` and `break`", "bump :: function(&mutable counts [int: int], key int) int {\n    for step in 0 ..< 3 {\n        if &mutable count := counts[key] {\n            count += step\n            if step == 1 {\n                return count\n            }\n        }\n    }\n    return 0\n}\n\nmain :: function() ([int: int], int) {\n    counts := [1: 10, 2: 20]\n    got := bump(&mutable counts, 2)\n    for _ in 0 ..< 2 {\n        if &mutable count := counts[1] {\n            count = 7\n            break\n        }\n    }\n    return counts, got\n}\n"},
    };
#undef PYCO_SCRIPT_POINT
    for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(PROGRAMS); index++)
    {
        PYCO_SCRIPT_CHECK(context, runs_alike(context, PROGRAMS[index].text, PROGRAMS[index].name));
    }
}

void maps_written_through_this_run_alike(test::context_t *context)
{
    // AQ260: a map that is a field of `this`, written in a mutable method, alike on the interpreter, the evaluator and
    // the VM at O0 and optimized. The checker took `this.counts[word]` as the read's `?V`, not an insert of a `V`, so
    // the value was checked as an optional and the build failed (`faulted`, or `refused`). An insert of a scalar by a
    // string key and of a record by an int key, a count kept with and without a binding, an insert after a `&`
    // binding's block, and a reference loop over the map then an insert.
    struct program_row_t
    {
        const char *name;
        const char *text;
    };
#define PYCO_SCRIPT_TALLY "tally :: struct { counts [string: int] }\n\n"
#define PYCO_SCRIPT_WORDS "main :: function() tally {\n    words := tally {}\n    for word in [\"a\", \"b\", \"a\", \"c\", \"a\"] {\n        words.add(word)\n    }\n    return words\n}\n"
    static const program_row_t PROGRAMS[] = {
        {"a scalar inserted by a string key", PYCO_SCRIPT_TALLY "tally.add :: mutable function(word string) {\n    this.counts[word] = 1\n}\n\nmain :: function() int {\n    words := tally {}\n    words.add(\"a\")\n    return words.counts[\"a\"] ?? 0\n}\n"},
        {"a record inserted by an int key", "point :: struct { x int, y int }\n\ngrid :: struct { cells [int: point] }\n\ngrid.put :: mutable function(key int, x int) {\n    this.cells[key] = point { .x = x, .y = key }\n}\n\nmain :: function() grid {\n    g := grid {}\n    g.put(1, 10)\n    g.put(2, 20)\n    g.put(1, 30)\n    return g\n}\n"},
        {"a count kept through a binding", PYCO_SCRIPT_TALLY "tally.add :: mutable function(word string) {\n    if &mutable count := this.counts[word] {\n        count += 1\n    } else {\n        this.counts[word] = 1\n    }\n}\n\n" PYCO_SCRIPT_WORDS},
        {"a count kept without a binding", PYCO_SCRIPT_TALLY "tally.add :: mutable function(word string) {\n    if this.counts.contains(word) {\n        this.counts[word] = (this.counts[word] ?? 0) + 1\n    } else {\n        this.counts[word] = 1\n    }\n}\n\n" PYCO_SCRIPT_WORDS},
        {"an insert after a `&` binding's block", PYCO_SCRIPT_TALLY "tally.add :: mutable function(word string) int {\n    seen := 0\n    if &count := this.counts[word] {\n        seen = count\n    }\n    this.counts[word] = (this.counts[word] ?? 0) + 10\n    return seen\n}\n\nmain :: function() (tally, int) {\n    words := tally {}\n    seen := 0\n    for word in [\"a\", \"b\", \"a\"] {\n        seen += words.add(word)\n    }\n    return words, seen\n}\n"},
        {"a reference loop over the map, then an insert", PYCO_SCRIPT_TALLY "tally.bump :: mutable function() {\n    for key, &mutable count in this.counts {\n        count += key.length()\n    }\n    this.counts[\"z\"] = 5\n}\n\nmain :: function() tally {\n    words := tally { .counts = [\"a\": 1, \"bb\": 2] }\n    words.bump()\n    words.bump()\n    return words\n}\n"},
        {"a record written in place through a binding, else inserted", "point :: struct { x int, y int }\n\nspots :: struct { at [string: point] }\n\nspots.move :: mutable function(name string) {\n    if &mutable spot := this.at[name] {\n        spot.x += 1\n    } else {\n        this.at[name] = point { .y = 7 }\n    }\n}\n\nmain :: function() spots {\n    s := spots {}\n    s.move(\"a\")\n    s.move(\"a\")\n    s.move(\"b\")\n    return s\n}\n"},
    };
#undef PYCO_SCRIPT_WORDS
#undef PYCO_SCRIPT_TALLY
    for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(PROGRAMS); index++)
    {
        PYCO_SCRIPT_CHECK(context, runs_alike(context, PROGRAMS[index].text, PROGRAMS[index].name));
    }
}

void map_reference_loops_run_alike(test::context_t *context)
{
    // 005/07 R7: a reference loop over a map, its values where they are, alike on the interpreter, the evaluator and
    // the VM at O0 and optimized: a `&` loop reads them; a `&mutable` one writes a scalar back (`map_value_store`) and
    // a record in place (`map_value_element_mutable`), its key by value, through `continue`, `break` and `return`;
    // and, the auditor's condition, a shared map with removed entries before its live ones, made its own before the
    // loop's first position (`map_own`), so each step writes the entry it names and the other holder keeps its own;
    // and loops nested inside a map's arrays and maps, each inner reference pinning the outer map by its chain.
    struct program_row_t
    {
        const char *name;
        const char *text;
    };
#define PYCO_SCRIPT_POINT "point :: struct { x int, y int }\n\n"
    static const program_row_t PROGRAMS[] = {
        {"a `&` loop reads values", "main :: function() int {\n    scores := [\"a\": 1, \"b\": 2]\n    total := 0\n    for &value in scores {\n        total += value\n    }\n    return total\n}\n"},
        {"a `&mutable` loop writes scalars", "main :: function() [string: int] {\n    scores := [\"a\": 1, \"b\": 2, \"c\": 3]\n    for key, &mutable value in scores {\n        if key == \"b\" {\n            continue\n        }\n        value *= 10\n    }\n    return scores\n}\n"},
        {"a `&mutable` loop writes records", PYCO_SCRIPT_POINT "main :: function() [string: point] {\n    spots := [\"a\": point { .x = 1, .y = 2 }, \"b\": point { .x = 3, .y = 4 }]\n    for &mutable spot in spots {\n        spot.x += 100\n    }\n    return spots\n}\n"},
        {"a write kept through `break`", "main :: function() [int: int] {\n    counts := [1: 10, 2: 20, 3: 30]\n    for key, &mutable count in counts {\n        count += 1\n        if key == 2 {\n            break\n        }\n    }\n    return counts\n}\n"},
        {"a write kept through `return`", PYCO_SCRIPT_POINT "bump :: function(&mutable spots [string: point]) int {\n    for key, &mutable spot in spots {\n        spot.y = 7\n        if key == \"a\" {\n            return 1\n        }\n    }\n    return 0\n}\n\nmain :: function() ([string: point], int) {\n    spots := [\"a\": point { .x = 1, .y = 2 }, \"b\": point { .x = 3, .y = 4 }]\n    done := bump(&mutable spots)\n    return spots, done\n}\n"},
        {"a shared map with removed entries, scalars", "main :: function() ([string: int], [string: int]) {\n    scores := [\"a\": 1, \"b\": 2, \"c\": 3, \"d\": 4]\n    _ = scores.remove(\"a\")\n    _ = scores.remove(\"b\")\n    kept := scores\n    for &mutable value in scores {\n        value += 100\n    }\n    return scores, kept\n}\n"},
        {"a shared map with removed entries, records", PYCO_SCRIPT_POINT "main :: function() ([string: point], [string: point]) {\n    spots := [\"a\": point { .x = 1, .y = 2 }, \"b\": point { .x = 3, .y = 4 }, \"c\": point { .x = 5, .y = 6 }]\n    _ = spots.remove(\"a\")\n    kept := spots\n    for &mutable spot in spots {\n        spot.y = 0\n    }\n    return spots, kept\n}\n"},
        {"nested loops into a map's arrays", PYCO_SCRIPT_POINT "main :: function() ([string: []point], [string: []point]) {\n    lists := [\"a\": [point { .x = 1 }, point { .x = 2 }], \"b\": [point { .x = 3 }]]\n    _ = lists.remove(\"a\")\n    lists[\"c\"] = [point { .y = 4 }]\n    kept := lists\n    for &mutable row in lists {\n        for &mutable spot in row {\n            spot.y += spot.x\n        }\n        row.push(point { .x = 9 })\n    }\n    return lists, kept\n}\n"},
        {"nested loops into a map's maps", "main :: function() [int: [string: int]] {\n    grid := [1: [\"a\": 1, \"b\": 2], 2: [\"c\": 3]]\n    total := 0\n    for key, &mutable row in grid {\n        for &mutable cell in row {\n            cell += key\n            total += cell\n        }\n        row[\"t\"] = total\n    }\n    return grid\n}\n"},
    };
#undef PYCO_SCRIPT_POINT
    for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(PROGRAMS); index++)
    {
        PYCO_SCRIPT_CHECK(context, runs_alike(context, PROGRAMS[index].text, PROGRAMS[index].name));
    }
}

void map_slots_read_out_keep_their_zeros_run_alike(test::context_t *context)
{
    // AQ291: a key or a value read out of a map's entry into a slot (`map_key_at`, `map_value_at`) writes the slot,
    // so a later `zero` of an IR slot sharing its frame slot is kept at the optimized level a host gets (plain forms
    // given): `m[""] = 0` after a loop over `m` inserts "", never the last key the loop left there. Each runs alike on
    // the interpreter, the evaluator and the VM, and its optimized program keeps a `zero`, or a `release` before it,
    // which leaves the slot as empty (007/07-8).
    struct program_row_t
    {
        const char *name;
        const char *text;
    };
    static const program_row_t PROGRAMS[] = {
        {"a key read out, then \"\" inserted",
         "weight :: function() int {\n    return 4\n}\n\nmain :: function() (int, bool) {\n    v := weight()\n    m := [\"a\": v, \"bc\": 0]\n    for key, &value in m {\n        _ = key\n        _ = value\n    }\n"
         "    if &mutable held := m[\"zz\"] {\n        held = held ^ 9\n    } else {\n        m[\"\"] = 0\n    }\n    return m.length(), m == m\n}\n"},
        {"a value read out, then \"\" stored",
         "word :: function() string {\n    return \"yz\"\n}\n\nmain :: function() (int, string) {\n    names := [1: \"x\", 2: word()]\n    seen := 0\n    for key, value in names {\n        seen += key + value.length()\n    }\n"
         "    names[3] = \"\"\n    return seen, names[3] ?? \"none\"\n}\n"},
    };
    for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(PROGRAMS); index++)
    {
        PYCO_SCRIPT_CHECK(context, runs_alike(context, PROGRAMS[index].text, PROGRAMS[index].name));
        uint32_t zeros = opcodes_in(context, PROGRAMS[index].text, true, bytecode::opcode_t::zero);
        uint32_t releases = opcodes_in(context, PROGRAMS[index].text, true, bytecode::opcode_t::release);
        if (zeros == 0 && releases == 0)
        {
            printf("%s: no zero kept and nothing let go of, optimized\n", PROGRAMS[index].name);
        }
        PYCO_SCRIPT_CHECK(context, zeros > 0 || releases > 0);
    }
}

void a_payload_is_of_the_enum_that_stands_there_now(test::context_t *context)
{
    // Two functions that each compare a payload in the place of a field's enum, called one after the other, so the
    // second's enum has the first's field's index in the evaluator, and its case and its tag: its payload is a record
    // of its own (AQ824). By every engine, each called again after the other.
    static const char TEXT[] = R"(pair :: struct { x int, y int }
trio :: struct { x int, y int, z int }
one :: enum { nothing, held(p pair) }
two :: enum { nothing, held(p trio) }
box_one :: struct { n int, e one }
box_two :: struct { n int, e two }

of_one :: function(&b box_one, &p pair) bool {
    return match b.e {
        .held(q) => q == p
        .nothing => false
    }
}

of_two :: function(&b box_two, &p trio) bool {
    return match b.e {
        .held(q) => q == p
        .nothing => false
    }
}

main :: function() int {
    first := pair { .x = 1, .y = 2 }
    second := trio { .x = 1, .y = 2, .z = 3 }
    a := box_one { .n = 1, .e = one.held(first) }
    b := box_two { .n = 1, .e = two.held(second) }
    total := 0
    for round in 0 ..< 3 {
        total += if of_one(a, first) then 1 else 0
        total += if of_two(b, second) then 10 else 0
        second.z += 1
    }
    return total
}
)";
    PYCO_SCRIPT_CHECK(context, runs_alike(context, TEXT, "two enums' payloads at one field's place"));
}
