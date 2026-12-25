// tests/semantic/optional_tests.cpp - optionals and results in the checker (plans/005-data 04, R1-R4, R6-R8, R11, R13):
// `?T` as a type of its own, nested, through containment; `none` and `?T{}`; the wrapping, once; equality; E0802
// wherever an optional's value is needed; `??`, `if :=`, the `else` guard, `must`, `?.` and `try`, with E0803-E0808;
// the checked built-ins and their folding; `T or E`, `fail`, and the same forms on a result, with `match` and `is`. The
// examples of 08 are the spec suite's; these hold what no example shows, each diagnostic at its place.

#include "cases.h"
#include "programs.h"

#include <stdio.h>

using namespace pyco_script;

static program_case_t _one(const char *name, const char *text, const char *listing)
{
    return {.name = name, .files = {{"main.pyco", text}}, .count = 1, .listing = listing};
}

void optionals_are_types_of_their_own(test::context_t *context)
{
    // R1: `?T` structural, of every type, nested; E0603 through one; R2: `none` typed by its context, `?T{}` its
    // default, E0801 where nothing gives one, the wrapping once, an untyped constant taking `T` first.
    const program_case_t PROGRAMS[] = {
        _one("a parameter, a field and a result", "point :: struct { x int, next ?int }\n\nfollow :: function(maybe ?int) ?int {\n    return maybe\n}\n\nmain :: function() int {\n    p := point{}\n    return follow(p.next) ?? p.x\n}\n", ""),
        _one("two spellings of one type", "keep :: function(maybe ?int) ?int {\n    return maybe\n}\n\nwide :: function(maybe ?int32) ?int32 {\n    return maybe\n}\n\nmain :: function() int {\n    return wide(keep(none)) ?? 0\n}\n", ""),
        _one("nested", "main :: function() int {\n    deep := ??int{}\n    inner := ?int{}\n    deep = inner\n    return (deep ?? inner) ?? 0\n}\n", ""),
        _one("a struct holding itself through two optionals", "node :: struct { value int, next ??node }\n\nmain :: function() int {\n    return 0\n}\n",
             "E0603 main.pyco:1 `??node`\n"),
        _one("none by a declared type, an argument, a return and a field", "point :: struct { next ?int = none }\n\ntake :: function(maybe ?int) ?int {\n    if maybe == none {\n        return none\n    }\n    return maybe\n}\n\nmain :: function() int {\n    held := ?int{}\n    held = none\n    return take(none) ?? take(held) ?? point{}.next ?? 0\n}\n", ""),
        _one("none in a ternary beside an optional", "main :: function() int {\n    maybe := ?int{}\n    ready := true\n    other := if ready then none else maybe\n    return other ?? 1\n}\n", ""),
        _one("none in a ternary beside a value alone", "main :: function() int {\n    ready := true\n    other := if ready then none else 5\n    return 0\n}\n", "E0801 main.pyco:3 `none`\n"),
        _one("a value beside an optional arm wraps", "main :: function() int {\n    maybe := ?int{}\n    ready := true\n    other := if ready then 5 else maybe\n    return other ?? 1\n}\n", ""),
        _one("none in a match beside an optional", "color :: enum { red, green }\n\nmain :: function() int {\n    c := color.red\n    maybe := ?int{}\n    picked := match c {\n        .red => none\n        .green => maybe\n    }\n    return picked ?? 0\n}\n", ""),
        _one("a value for an optional of an optional", "main :: function() int {\n    deep := ??int{}\n    deep = 5\n    return (deep ?? none) ?? 0\n}\n", "E0316 main.pyco:3 `5`\n"),
        _one("an optional for an optional of an optional", "main :: function() int {\n    inner := ?int{}\n    inner = 5\n    deep := ??int{}\n    deep = inner\n    return (deep ?? inner) ?? 0\n}\n", ""),
        _one("a constant past its type", "main :: function() int {\n    small := ?uint8{}\n    small = 300\n    return int(small ?? 0)\n}\n", "E0304 main.pyco:3 `300`\n"),
        _one("an empty optional with values", "main :: function() int {\n    maybe := ?int { .x = 1 }\n    return 0\n}\n", "E0604 main.pyco:2 `x`\n"),
        // A type where a value goes is E0607, `?int(5)` too, a call of no function (005/04-1: the spec's checker fuzz
        // met it quiet).
        _one("an optional type as a value", "main :: function() int {\n    maybe := ?int\n    return 0\n}\n", "E0607 main.pyco:2 `?int`\n"),
        _one("an optional type called", "main :: function() int {\n    maybe := ?int(5)\n    return maybe ?? 0\n}\n", "E0607 main.pyco:2 `?int`\n"),
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), "main", __FILE__, __LINE__);
}

void optionals_compare_and_need_their_values(test::context_t *context)
{
    // R2, R6: `==` and `!=`, a `T` beside a `?T` wrapped, `none` on either side, constants folded; R3: E0802 for an
    // order, an operator, a condition, a conversion, an argument and an assignment, each at the optional.
    const program_case_t PROGRAMS[] = {
        _one("equality", "main :: function() bool {\n    maybe := ?int{}\n    count := 3\n    return maybe == 5 || 5 == maybe || maybe == none || none == maybe || maybe != count || count == maybe\n}\n", ""),
        _one("an order", "main :: function() bool {\n    maybe := ?int{}\n    return maybe < 5\n}\n", "E0802 main.pyco:3 `maybe`\n"),
        _one("an operator", "main :: function() int {\n    maybe := ?int{}\n    return -maybe\n}\n", "E0802 main.pyco:3 `maybe`\n"),
        _one("a condition", "main :: function() int {\n    maybe := ?bool{}\n    if maybe {\n        return 1\n    }\n    return 0\n}\n", "E0802 main.pyco:3 `maybe`\n"),
        _one("a conversion", "main :: function() float {\n    maybe := ?int{}\n    return float(maybe)\n}\n", "E0802 main.pyco:3 `maybe`\n"),
        _one("an argument", "twice :: function(value int) int {\n    return value * 2\n}\n\nmain :: function() int {\n    maybe := ?int{}\n    return twice(maybe)\n}\n",
             "E0802 main.pyco:7 `maybe`\n  label main.pyco:1 `value` this parameter takes `int`\n"),
        _one("an assignment", "main :: function() int {\n    maybe := ?int{}\n    count := 0\n    count = maybe\n    return count\n}\n", "E0802 main.pyco:4 `maybe`\n"),
        _one("a field", "main :: function() int {\n    maybe := ?int{}\n    return maybe.x\n}\n", "E0802 main.pyco:3 `maybe`\n"),
        _one("an optional of another type", "main :: function() bool {\n    maybe := ?int{}\n    other := ?float{}\n    return maybe == other\n}\n",
             "E0301 main.pyco:4 `maybe == other`\n  label main.pyco:4 `maybe` this is `?int`\n  label main.pyco:4 `other` this is `?float`\n"),
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), "main", __FILE__, __LINE__);
    // Constants fold: an optional constant's value, then its presence; `==` by presence, then value.
    const program_file_t files[] = {{"main.pyco", "SOME :: checked_add(int8(100), 27)\nNONE :: checked_add(int8(100), 28)\nWIDE :: checked_convert[uint8](300)\nNEGATED :: checked_neg(uint8(0))\nPAST :: checked_neg(uint8(1))\nSAME :: SOME == int8(127)\nEMPTY :: NONE == none\nPICKED :: NONE ?? SOME ?? int8(0)\n\nmain :: function() int8 {\n    return PICKED\n}\n"}};
    compiled_program_t compiled = {};
    compile_program(context->allocator, context->allocator, files, 1, "main", &compiled);
    PYCO_SCRIPT_CHECK(context, lists_as(context, &compiled, "W0203 main.pyco:3 `WIDE`\nW0203 main.pyco:4 `NEGATED`\nW0203 main.pyco:5 `PAST`\nW0203 main.pyco:6 `SAME`\nW0203 main.pyco:7 `EMPTY`\n", "constants"));
    PYCO_SCRIPT_CHECK(context, value_is(context, &compiled, "SOME", "?int8 { 127, true }") && value_is(context, &compiled, "NONE", "?int8 { 0, false }") && value_is(context, &compiled, "WIDE", "?uint8 { 0, false }"));
    PYCO_SCRIPT_CHECK(context, value_is(context, &compiled, "NEGATED", "?uint8 { 0, true }") && value_is(context, &compiled, "PAST", "?uint8 { 0, false }"));
    PYCO_SCRIPT_CHECK(context, value_is(context, &compiled, "SAME", "true") && value_is(context, &compiled, "EMPTY", "true") && value_is(context, &compiled, "PICKED", "127"));
    destroy_program(&compiled);
}

void optionals_give_their_values(test::context_t *context)
{
    // R3: `??` as one list, `if :=` and `else if`, the guard (E0807), `must`, `?.` (one level, E0609, E0413), `try`
    // (E0808, E0416), E0803, E0804, E0805, E0806 and E0515, each at its place.
    const program_case_t PROGRAMS[] = {
        _one("a fallback chain", "main :: function() int {\n    first := ?int{}\n    second := ?int{}\n    return first ?? second ?? 3\n}\n", ""),
        _one("an optional fallback", "main :: function() int {\n    first := ?int{}\n    second := ?int{}\n    return first ?? second\n}\n", "E0802 main.pyco:4 `second`\n"),
        _one("a fallback of another type", "main :: function() int {\n    first := ?int{}\n    return first ?? 1.5\n}\n", "E0305 main.pyco:3 `1.5`\n"),
        _one("links of two types", "main :: function() int {\n    first := ?int{}\n    second := ?int64{}\n    return first ?? second ?? 0\n}\n", "E0316 main.pyco:4 `second ?? 0`\n"),
        _one("a fallback on a value", "main :: function() int {\n    count := 5\n    return count ?? 0\n}\n", "E0804 main.pyco:3 `??`\n"),
        _one("a binding and else if", "main :: function() int {\n    first := ?int{}\n    second := ?int{}\n    if value := first {\n        value += 1\n        return value\n    } else if other := second {\n        return other\n    }\n    return 0\n}\n", ""),
        _one("a binding never read", "main :: function() int {\n    first := ?int{}\n    if value := first {\n        return 1\n    }\n    return 0\n}\n", "W0201 main.pyco:3 `value`\n"),
        _one("a binding past its block", "main :: function() int {\n    first := ?int{}\n    if value := first {\n        return value\n    }\n    return value\n}\n", "E0202 main.pyco:6 `value`\n"),
        _one("a binding of two names", "main :: function() int {\n    first := ?int{}\n    if a, b := first {\n        return a + b\n    }\n    return 0\n}\n", "E0515 main.pyco:3 `a, b`\n"),
        _one("a binding named like a member", "box :: struct { size int }\n\nbox.take :: mutable function(maybe ?int) {\n    if size := maybe {\n        this.size = size\n    }\n}\n\nmain :: function() int {\n    b := box{}\n    b.take(5)\n    return b.size\n}\n",
             "E0614 main.pyco:4 `size`\n"),
        _one("a guard", "main :: function() int {\n    first := ?int{}\n    value := first else {\n        return 0\n    }\n    return value\n}\n", ""),
        _one("a guard that falls through", "main :: function() int {\n    first := ?int{}\n    value := first else {\n        first = 1\n    }\n    return value\n}\n", "E0807 main.pyco:5 `}`\n"),
        _one("a guard's names inside its block", "main :: function() int {\n    first := ?int{}\n    value := first else {\n        return value\n    }\n    return value\n}\n", "E0202 main.pyco:4 `value`\n"),
        _one("a guard on a value", "main :: function() int {\n    count := 5\n    value := count else {\n        return 0\n    }\n    return value\n}\n", "E0803 main.pyco:3 `count`\n"),
        _one("must", "main :: function() int {\n    first := ?int{}\n    return must(first)\n}\n", ""),
        _one("must on a value", "main :: function() int {\n    count := 5\n    return must(count)\n}\n", "E0804 main.pyco:3 `must(count)`\n"),
        _one("must of three", "main :: function() int {\n    first := ?int{}\n    return must(first, 1, 2)\n}\n", "E0505 main.pyco:3 `must(first, 1, 2)`\n"),
        _one("a field and a method through ?.", "player :: struct { health int, position ?point }\npoint :: struct { x float }\n\nplayer.heal :: mutable function() {\n    this.health += 1\n}\n\nplayer.score :: function() ?int {\n    return this.health\n}\n\nmain :: function() float {\n    maybe := ?player{}\n    maybe?.heal()\n    score := maybe?.score() ?? 0\n    return maybe?.position?.x ?? float(score)\n}\n", ""),
        _one("a step past ?.", "point :: struct { x float }\nplayer :: struct { position point }\n\nmain :: function() float {\n    maybe := ?player{}\n    return maybe?.position.x\n}\n", "E0802 main.pyco:6 `maybe?.position`\n"),
        _one("?. on a value", "point :: struct { x float }\n\nmain :: function() float {\n    p := point{}\n    return p?.x\n}\n", "E0804 main.pyco:5 `?.`\n"),
        _one("?. assigned", "point :: struct { x float }\n\nmain :: function() int {\n    maybe := ?point{}\n    maybe?.x = 1.0\n    return 0\n}\n", "E0413 main.pyco:5 `maybe?.x`\n"),
        _one("a mutable method on a call's optional", "counter :: struct { value int }\n\ncounter.advance :: mutable function() {\n    this.value += 1\n}\n\nmake :: function() ?counter {\n    return counter{}\n}\n\nmain :: function() int {\n    make()?.advance()\n    return 0\n}\n",
             "E0609 main.pyco:12 `make()`\n"),
        _one("unwrap", "main :: function() int {\n    maybe := ?int{}\n    return maybe.unwrap()\n}\n", "E0805 main.pyco:3 `.unwrap()`\n"),
        _one("match on an optional", "main :: function() int {\n    maybe := ?int{}\n    return match maybe {\n        _ => 0\n    }\n}\n", "E0806 main.pyco:3 `match`\n"),
        _one("is on an optional", "main :: function() bool {\n    maybe := ?int{}\n    return maybe is _\n}\n", "E0806 main.pyco:3 `is`\n"),
        _one("try", "first_even :: function(limit int) ?int {\n    if limit > 2 {\n        return 2\n    }\n    return none\n}\n\ntwice :: function(limit int) ?int {\n    found := try first_even(limit)\n    return found * 2\n}\n\nmain :: function() int {\n    return twice(4) ?? 0\n}\n", ""),
        _one("try where none can be returned", "maybe :: function() ?int {\n    return 1\n}\n\nmain :: function() int {\n    return try maybe()\n}\n", "E0808 main.pyco:6 `try maybe()`\n"),
        _one("try in a deferred block", "maybe :: function() ?int {\n    return 1\n}\n\nwork :: function() ?int {\n    defer {\n        _ = try maybe()\n    }\n    return 1\n}\n\nmain :: function() int {\n    return work() ?? 0\n}\n",
             "E0416 main.pyco:7 `try maybe()`\n"),
        _one("try on a value", "work :: function(count int) ?int {\n    return try count\n}\n\nmain :: function() int {\n    return work(1) ?? 0\n}\n", "E0804 main.pyco:2 `try`\n"),
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), "main", __FILE__, __LINE__);
}

void results_are_types_of_their_own(test::context_t *context)
{
    // R1: `T or E` of every kind, a success of several values, E0810 for a second error type, E0603 through one; R2:
    // the wrapping, once; R4: `fail` (E0316, E0809, E0416), a `return`'s values counted against the success's (E0504);
    // R6: equality; E0802 where a result's value is needed.
    const program_case_t PROGRAMS[] = {
        _one("a result of every kind", "problem :: enum { bad, worse(code int) }\n\npoint :: struct { x int }\nholder :: struct { r point or problem }\n\nf :: function(a int or int, b ?point or problem) (point, int) or problem {\n    h := holder{}\n    return h.r ?? point{}, (a ?? 0) + ((b ?? none) ?? point{}).x\n}\n\nmain :: function() int {\n    q := ?point{}\n    p, n := f(1, q) else {\n        return 0\n    }\n    return p.x + n\n}\n", ""),
        _one("an array of results and a result of an array, named (AQ536)", "fault :: enum { worse, bad(code int) }\n\nbuild :: function() []int or fault {\n    return []int{}\n}\n\nmain :: function() bool {\n    first := [](int or fault){}\n    second := build()\n    return first == second\n}\n",
             "E0301 main.pyco:10 `first == second`\n  label main.pyco:10 `first` this is `[](int or fault)`\n  label main.pyco:10 `second` this is `[]int or fault`\n"),
        _one("a fixed array of results, and one of results of results, named (AQ536)", "fault :: enum { worse, bad(code int) }\n\nmain :: function() bool {\n    first := [2](int or fault){}\n    second := [2]((int or fault) or fault){}\n    return first == second\n}\n",
             "E0301 main.pyco:6 `first == second`\n  label main.pyco:6 `first` this is `[2](int or fault)`\n  label main.pyco:6 `second` this is `[2]((int or fault) or fault)`\n"),
        _one("a result whose error is one, and whose success is, named (AQ536)", "fault :: enum { worse, bad(code int) }\n\nmain :: function() bool {\n    first := [](int or (int or fault)){}\n    second := []((int or int) or fault){}\n    return first == second\n}\n",
             "E0301 main.pyco:6 `first == second`\n  label main.pyco:6 `first` this is `[](int or (int or fault))`\n  label main.pyco:6 `second` this is `[]((int or int) or fault)`\n"),
        _one("an array of optional results and of results of an optional, named (AQ536)", "fault :: enum { worse, bad(code int) }\n\nmain :: function() bool {\n    first := []?(int or fault){}\n    second := [](?int or fault){}\n    return first == second\n}\n",
             "E0301 main.pyco:6 `first == second`\n  label main.pyco:6 `first` this is `[]?(int or fault)`\n  label main.pyco:6 `second` this is `[](?int or fault)`\n"),
        // `a or b` where a type or a value could stand is the operator other languages write when a side names a value:
        // E0313 at the word, and an undeclared name's own error beside it (AQ539).
        _one("two values joined by `or` in an index", "main :: function() int {\n    items := [1, 2]\n    ready := 0\n    done := 1\n    return items[ready or done]\n}\n", "E0313 main.pyco:5 `or`\n"),
        _one("the same in a definition, its uses quiet", "READY :: true\n\nDONE :: false\n\nLIMIT :: READY or DONE\n\nNEXT :: LIMIT\n\nmain :: function() int {\n    return if LIMIT && NEXT then 1 else 0\n}\n", "E0313 main.pyco:5 `or`\n"),
        _one("a type and a value joined in a definition", "fault :: enum { worse, bad(code int) }\n\nlevel :: int\n\nDONE :: false\n\nLIMIT :: level or DONE\n\nother :: DONE or level\n\nmain :: function() int {\n    return 1\n}\n", "E0313 main.pyco:7 `or`\nE0206 main.pyco:9 `other`\nE0313 main.pyco:9 `or`\n"),
        _one("a type and a value joined in an index", "main :: function() int {\n    items := [1, 2]\n    done := 1\n    return items[int or done]\n}\n", "E0313 main.pyco:4 `or`\n"),
        _one("a value and an undeclared name joined", "main :: function() int {\n    items := [1, 2]\n    done := 1\n    return items[done or missing]\n}\n", "E0313 main.pyco:4 `or`\nE0202 main.pyco:4 `missing`\n"),
        _one("a type and an undeclared name joined", "main :: function() int {\n    items := [1, 2]\n    return items[int or missing]\n}\n", "E0315 main.pyco:3 `missing`\n"),
        _one("two fields joined in an index", "spot :: struct { ready int, done int }\n\nmain :: function() int {\n    items := [1, 2]\n    at := spot{}\n    return items[at.ready or at.done]\n}\n", "E0313 main.pyco:6 `or`\n"),
        _one("two values joined in a map's entry", "main :: function() int {\n    count := 1\n    ready := true\n    done := false\n    held := [count: ready or done]\n    return held.length()\n}\n", "E0313 main.pyco:5 `or`\n"),
        _one("two values joined in a map's entry, in a header", "main :: function() int {\n    count := 1\n    ready := true\n    done := false\n    total := 0\n    for key, _ in [count: ready or done] {\n        total += key\n    }\n    return total\n}\n", "E0313 main.pyco:6 `or`\n"),
        _one("a map of an enum's cases, a definition whose sides are values", "phase :: enum { waiting, running, done }\n\nNEXT :: [phase.waiting: phase.running]\n\nmain :: function() int {\n    return if (NEXT[phase.waiting] ?? phase.done) == phase.running then NEXT.length() else 0\n}\n", ""),
        _one("two values joined in a map's key", "main :: function() int {\n    ready := true\n    done := false\n    held := [ready or done: 1]\n    return held.length()\n}\n", "E0313 main.pyco:4 `or`\n"),
        _one("two values joined as a type argument", "pair[T] :: struct { first T }\n\nREADY :: true\n\nDONE :: false\n\nHELD :: pair[READY or DONE]{}\n\nmain :: function() int {\n    return 1\n}\n", "E0313 main.pyco:7 `or`\n"),
        _one("two values joined in a local definition", "main :: function() int {\n    READY :: true\n    DONE :: false\n    LIMIT :: READY or DONE\n    return if LIMIT then 1 else 0\n}\n", "E0313 main.pyco:4 `or`\n"),
        // A result's type where a value goes, and a map's before a header's brace, ended the compile with nothing
        // reported (AQ538).
        _one("a result's type as an index", "fault :: enum { worse, bad(code int) }\n\nmain :: function() int {\n    items := [1, 2]\n    return items[int or fault]\n}\n", "E0607 main.pyco:5 `int or fault`\n"),
        _one("the same of two aliases", "fault :: enum { worse, bad(code int) }\n\ncount :: int\n\nproblem :: fault\n\nmain :: function() int {\n    items := [1, 2]\n    return items[count or problem]\n}\n", "E0607 main.pyco:9 `count or problem`\n"),
        _one("the same of a generic's instance", "fault :: enum { worse, bad(code int) }\n\npair[T] :: struct { first T }\n\nmain :: function() int {\n    items := [1, 2]\n    return items[pair[int] or fault]\n}\n", "E0607 main.pyco:7 `pair[int] or fault`\n"),
        _one("the same of a type with parts", "fault :: enum { worse, bad(code int) }\n\nmain :: function() int {\n    items := [1, 2]\n    return items[[]int or fault]\n}\n", "E0607 main.pyco:5 `[]int or fault`\n"),
        _one("an alias of a result's type as an index", "fault :: enum { worse, bad(code int) }\n\noutcome :: int or fault\n\nmain :: function() int {\n    items := [1, 2]\n    return items[outcome]\n}\n", "E0607 main.pyco:7 `outcome`\n"),
        _one("a result's type as an index, a side undeclared", "fault :: enum { worse, bad(code int) }\n\nmain :: function() int {\n    items := [1, 2]\n    return items[int or missing]\n}\n", "E0315 main.pyco:5 `missing`\n"),
        _one("the same, a side's alias in error", "fault :: enum { worse, bad(code int) }\n\nbroken :: [2]missing\n\nmain :: function() int {\n    items := [1, 2]\n    return items[broken or fault]\n}\n", "E0315 main.pyco:3 `missing`\n"),
        _one("a result's type as a constant's index", "fault :: enum { worse, bad(code int) }\n\nITEMS :: [1, 2]\n\nX :: ITEMS[int or fault]\n\nmain :: function() int {\n    return X\n}\n", "E0607 main.pyco:5 `int or fault`\n"),
        _one("a result's type as a map's key", "fault :: enum { worse, bad(code int) }\n\nmain :: function() int {\n    held := [int or fault: 1]\n    return held.length()\n}\n", "E0607 main.pyco:4 `int or fault`\n"),
        _one("a map literal of types, a result's among them", "fault :: enum { worse, bad(code int) }\n\nmain :: function() int {\n    held := [int: int or fault]\n    return held.length()\n}\n", "E0607 main.pyco:4 `int`\nE0607 main.pyco:4 `int or fault`\n"),
        _one("the same, its error undeclared", "fault :: enum { worse, bad(code int) }\n\nmain :: function() int {\n    held := [int: int or missing]\n    return held.length()\n}\n", "E0607 main.pyco:4 `int`\nE0315 main.pyco:4 `missing`\n"),
        _one("a map's type in a header", "main :: function() int {\n    total := 0\n    for key, _ in [int: int] {\n        total += key\n    }\n    return total\n}\n", "E0607 main.pyco:3 `[int: int]`\n"),
        _one("a map's type of results in a header", "fault :: enum { worse, bad(code int) }\n\nmain :: function() int {\n    total := 0\n    for key, _ in [int: int or fault] {\n        total += key\n    }\n    return total\n}\n", "E0607 main.pyco:5 `[int: int or fault]`\n"),
        _one("a map's type in a header, its value undeclared", "main :: function() int {\n    total := 0\n    for key, _ in [int: missing] {\n        total += key\n    }\n    return total\n}\n", "E0315 main.pyco:3 `missing`\n"),
        _one("a second error type", "problem :: enum { bad, worse(code int) }\n\nf :: function() int or problem or problem {\n    return 1\n}\n\nmain :: function() int {\n    return 0\n}\n", "E0810 main.pyco:3 `or problem`\n"),
        _one("an undeclared error", "f :: function() int or problem {\n    return 1\n}\n\nmain :: function() int {\n    return 0\n}\n", "E0315 main.pyco:1 `problem`\n"),
        _one("an undeclared error in a type definition", "outcome :: int or problem\n\nmain :: function() int {\n    return 1\n}\n", "E0315 main.pyco:1 `problem`\n"),
        _one("several values, one missing", "f :: function() (int, int) or problem {\n    return 1, missing\n}\n\nmain :: function() int {\n    return 0\n}\n", "E0315 main.pyco:1 `problem`\nE0202 main.pyco:2 `missing`\n"),
        _one("a struct holding itself through a result", "problem :: enum { bad, worse(code int) }\n\nnode :: struct { value int, next int or node }\n\nmain :: function() int {\n    return 0\n}\n", "E0603 main.pyco:3 `int or node`\n"),
        // Its error a record laid out first (005-06-3d, RT12): `holder` is declared before `half` and passes 2^31 bytes
        // only through its result's error, so the layouts' walk must reach `half` through it, or `holder` is left with
        // no layout and E9915 is missed.
        _one("a struct past its size through a result's error, declared first", "holder :: struct { r int or half, more [1000000000]uint8 }\n\nhalf :: struct { data [1500000000]uint8 }\n\nmain :: function() int {\n    return 0\n}\n",
             "E9915 main.pyco:1 `holder`\n"),
        _one("fail", "problem :: enum { bad, worse(code int) }\n\nf :: function(n int) int or problem {\n    if n < 0 {\n        fail problem.worse(n)\n    }\n    return n\n}\n\nmain :: function() int {\n    return f(1) ?? 0\n}\n", ""),
        _one("fail of another type", "problem :: enum { bad, worse(code int) }\n\nf :: function() int or problem {\n    fail 1\n}\n\nmain :: function() int {\n    return 0\n}\n", "E0316 main.pyco:4 `1`\n"),
        _one("fail outside a result", "f :: function() {\n    fail 1\n}\n\nmain :: function() int {\n    return 0\n}\n", "E0809 main.pyco:2 `fail`\n"),
        _one("fail of a missing name outside a result", "f :: function() int {\n    fail missing\n}\n\nmain :: function() int {\n    return 0\n}\n", "E0809 main.pyco:2 `fail`\nE0202 main.pyco:2 `missing`\n"),
        _one("fail in a deferred block", "problem :: enum { bad, worse(code int) }\n\nf :: function() int or problem {\n    defer {\n        fail problem.bad\n    }\n    return 1\n}\n\nmain :: function() int {\n    return 0\n}\n", "E0416 main.pyco:5 `fail`\n"),
        _one("one value for several", "problem :: enum { bad, worse(code int) }\n\nf :: function() (int, int) or problem {\n    return 1\n}\n\nmain :: function() int {\n    return 0\n}\n", "E0504 main.pyco:4 `return 1`\n"),
        _one("three values for two", "problem :: enum { bad, worse(code int) }\n\nf :: function() (int, int) or problem {\n    return 1, 2, 3\n}\n\nmain :: function() int {\n    return 0\n}\n", "E0504 main.pyco:4 `return 1, 2, 3`\n"),
        _one("a value wrapped twice", "problem :: enum { bad, worse(code int) }\n\nf :: function() ?int or problem {\n    return 5\n}\n\nmain :: function() int {\n    return 0\n}\n", "E0316 main.pyco:4 `5`\n"),
        _one("a result where its value is needed", "problem :: enum { bad, worse(code int) }\n\nparse :: function(n int) int or problem {\n    if n < 0 {\n        fail problem.worse(n)\n    }\n    return n\n}\n\nmain :: function() int {\n    return parse(1) + 1\n}\n", "E0802 main.pyco:11 `parse(1)`\n"),
        _one("results compared", "problem :: enum { bad, worse(code int) }\n\nparse :: function(n int) int or problem {\n    if n < 0 {\n        fail problem.worse(n)\n    }\n    return n\n}\n\nmain :: function() bool {\n    return parse(1) == parse(2) || parse(1) != 3\n}\n", ""),
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), "main", __FILE__, __LINE__);
}

void results_give_their_values(test::context_t *context)
{
    // R3 on a result: `if :=` and the guard of one value and of several (E0515), `??` (E0811), `must` and `try` of
    // several values (E0514 as one), `try`'s error type (E0808), `?.` (E0804); `match` and `is` on `.ok` and `.failed`,
    // with E0704, E0705, E0706 and E0709.
    const program_case_t PROGRAMS[] = {
        _one("if := and the guard", "problem :: enum { bad, worse(code int) }\n\nsplit :: function(n int) (int, int) or problem {\n    if n < 0 {\n        fail problem.bad\n    }\n    return n / 10, n % 10\n}\n\nparse :: function(n int) int or problem {\n    if n < 0 {\n        fail problem.worse(n)\n    }\n    return n\n}\n\nmain :: function() int {\n    if tens, ones := split(42) {\n        return tens + ones\n    }\n    value := parse(3) else {\n        return 0\n    }\n    return value\n}\n", ""),
        _one("one name for several values", "problem :: enum { bad, worse(code int) }\n\nsplit :: function(n int) (int, int) or problem {\n    if n < 0 {\n        fail problem.bad\n    }\n    return n / 10, n % 10\n}\n\nmain :: function() int {\n    if both := split(42) {\n        return 1\n    }\n    return 0\n}\n", "E0515 main.pyco:11 `both`\n"),
        _one("a fallback on several values", "problem :: enum { bad, worse(code int) }\n\nsplit :: function(n int) (int, int) or problem {\n    if n < 0 {\n        fail problem.bad\n    }\n    return n / 10, n % 10\n}\n\nmain :: function() int {\n    return split(42) ?? 0\n}\n", "E0811 main.pyco:11 `??`\n"),
        _one("a fallback mixing a result and an optional", "problem :: enum { bad, worse(code int) }\n\nparse :: function(n int) int or problem {\n    if n < 0 {\n        fail problem.worse(n)\n    }\n    return n\n}\n\nmain :: function() int {\n    maybe := ?int{}\n    return parse(-1) ?? maybe ?? parse(2) ?? 0\n}\n", ""),
        _one("must of several values", "problem :: enum { bad, worse(code int) }\n\nsplit :: function(n int) (int, int) or problem {\n    if n < 0 {\n        fail problem.bad\n    }\n    return n / 10, n % 10\n}\n\nmain :: function() int {\n    tens, ones := must(split(42))\n    return tens + ones\n}\n", ""),
        _one("must of several values as one", "problem :: enum { bad, worse(code int) }\n\nsplit :: function(n int) (int, int) or problem {\n    if n < 0 {\n        fail problem.bad\n    }\n    return n / 10, n % 10\n}\n\nmain :: function() int {\n    both := must(split(42))\n    return 0\n}\n", "E0514 main.pyco:11 `must(split(42))`\n"),
        _one("?. on a result", "problem :: enum { bad, worse(code int) }\n\npoint :: struct { x int }\n\nlocate :: function() point or problem {\n    return point{}\n}\n\nmain :: function() int {\n    return locate()?.x ?? 0\n}\n", "E0804 main.pyco:10 `?.`\n"),
        _one("try of several values", "problem :: enum { bad, worse(code int) }\n\nsplit :: function(n int) (int, int) or problem {\n    if n < 0 {\n        fail problem.bad\n    }\n    return n / 10, n % 10\n}\n\nsum :: function(n int) int or problem {\n    tens, ones := try split(n)\n    return tens + ones\n}\n\nmain :: function() int {\n    return sum(42) ?? 0\n}\n", ""),
        _one("try of several values as one", "problem :: enum { bad, worse(code int) }\n\nsplit :: function(n int) (int, int) or problem {\n    if n < 0 {\n        fail problem.bad\n    }\n    return n / 10, n % 10\n}\n\nsum :: function(n int) int or problem {\n    return try split(n)\n}\n\nmain :: function() int {\n    return sum(42) ?? 0\n}\n", "E0514 main.pyco:11 `try split(n)`\n"),
        _one("try into another error type", "problem :: enum { bad, worse(code int) }\n\nparse :: function(n int) int or problem {\n    if n < 0 {\n        fail problem.worse(n)\n    }\n    return n\n}\n\nother :: enum { missing }\n\nload :: function(n int) int or other {\n    return try parse(n)\n}\n\nmain :: function() int {\n    return load(1) ?? 0\n}\n", "E0808 main.pyco:13 `try parse(n)`\n"),
        _one("try of a result into an optional", "problem :: enum { bad, worse(code int) }\n\nparse :: function(n int) int or problem {\n    if n < 0 {\n        fail problem.worse(n)\n    }\n    return n\n}\n\nload :: function(n int) ?int {\n    return try parse(n)\n}\n\nmain :: function() int {\n    return load(1) ?? 0\n}\n", "E0808 main.pyco:11 `try parse(n)`\n"),
        _one("try of an optional into a result", "problem :: enum { bad, worse(code int) }\n\nfind :: function() ?int {\n    return 1\n}\n\nload :: function() int or problem {\n    return try find()\n}\n\nmain :: function() int {\n    return load() ?? 0\n}\n", "E0808 main.pyco:8 `try find()`\n"),
        _one("try where nothing can be returned, beside a missing name", "find :: function() int or int {\n    return 1\n}\n\nmain :: function() int {\n    return try find() + missing\n}\n", "E0808 main.pyco:6 `try find()`\nE0202 main.pyco:6 `missing`\n"),
        _one("match on a result", "problem :: enum { bad, worse(code int) }\n\nsplit :: function(n int) (int, int) or problem {\n    if n < 0 {\n        fail problem.bad\n    }\n    return n / 10, n % 10\n}\n\nmain :: function() int {\n    return match split(42) {\n        .ok(tens, _) => tens\n        .failed(error) => match error {\n            .bad => -1\n            .worse(code) => code\n        }\n    }\n}\n", ""),
        _one("match missing a case", "problem :: enum { bad, worse(code int) }\n\nparse :: function(n int) int or problem {\n    if n < 0 {\n        fail problem.worse(n)\n    }\n    return n\n}\n\nmain :: function() int {\n    return match parse(1) {\n        .ok(value) => value\n    }\n}\n", "E0704 main.pyco:11 `match`\n  note missing: `.failed`\n"),
        _one("an arm of another kind", "problem :: enum { bad, worse(code int) }\n\nparse :: function(n int) int or problem {\n    if n < 0 {\n        fail problem.worse(n)\n    }\n    return n\n}\n\nmain :: function() int {\n    return match parse(1) {\n        .some(value) => value\n        _ => 0\n    }\n}\n", "E0706 main.pyco:12 `.some(value)`\n"),
        _one("a case without its bindings", "problem :: enum { bad, worse(code int) }\n\nsplit :: function(n int) (int, int) or problem {\n    if n < 0 {\n        fail problem.bad\n    }\n    return n / 10, n % 10\n}\n\nmain :: function() int {\n    return match split(1) {\n        .ok => 1\n        .failed(_) => 0\n    }\n}\n", "E0709 main.pyco:12 `.ok`\n"),
        _one("a case of too few bindings", "problem :: enum { bad, worse(code int) }\n\nsplit :: function(n int) (int, int) or problem {\n    if n < 0 {\n        fail problem.bad\n    }\n    return n / 10, n % 10\n}\n\nmain :: function() int {\n    return match split(1) {\n        .ok(tens) => tens\n        .failed(_) => 0\n    }\n}\n", "E0705 main.pyco:12 `.ok(tens)`\n"),
        _one("alternatives of both cases", "problem :: enum { bad, worse(code int) }\n\nparse :: function(n int) int or problem {\n    if n < 0 {\n        fail problem.worse(n)\n    }\n    return n\n}\n\nmain :: function() int {\n    return match parse(1) {\n        .ok(_) | .failed(_) => 1\n    }\n}\n", ""),
        _one("is on a result", "problem :: enum { bad, worse(code int) }\n\nparse :: function(n int) int or problem {\n    if n < 0 {\n        fail problem.worse(n)\n    }\n    return n\n}\n\nmain :: function() int {\n    r := parse(1)\n    if r is .failed(error) {\n        return if error == problem.bad then 1 else 2\n    }\n    return 0\n}\n", ""),
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), "main", __FILE__, __LINE__);
}

void a_none_in_a_place_in_error_is_quiet(test::context_t *context)
{
    // AQ570 (08): `none` in a place whose type is itself in error says nothing of its own; one no type is given to, in
    // a place that has none, is E0801 still.
    const program_case_t PROGRAMS[] = {
        _one("a result", "take :: function(given int) missing {\n    return none\n}\n\nmain :: function() int {\n    return 1\n}\n",
             "E0315 main.pyco:1 `missing`\n"),
        _one("an optional of one", "take :: function(given int) ?missing {\n    return none\n}\n\nmain :: function() int {\n    return 1\n}\n",
             "E0315 main.pyco:1 `missing`\n"),
        _one("a result type's success", "take :: function(given int) missing or int {\n    return none\n}\n\nmain :: function() int {\n    return 1\n}\n",
             "E0315 main.pyco:1 `missing`\n"),
        _one("one of several results", "take :: function(given int) (missing, int) {\n    return none, given\n}\n\nmain :: function() int {\n    return 1\n}\n",
             "E0315 main.pyco:1 `missing`\n"),
        _one("each arm of an `if` expression", "take :: function(given int) missing {\n    return if given == 1 then none else none\n}\n\nmain :: function() int {\n    return 1\n}\n",
             "E0315 main.pyco:1 `missing`\n"),
        _one("each arm of a `match`", "take :: function(given int) missing {\n    return match given {\n        1 => none\n        _ => none\n    }\n}\n\nmain :: function() int {\n    return 1\n}\n",
             "E0315 main.pyco:1 `missing`\n"),
        _one("a field", "box :: struct { held missing }\n\nmore :: function() int {\n    held := box { .held = none }\n    return 1\n}\n\nmain :: function() int {\n    return 1\n}\n",
             "E0315 main.pyco:1 `missing`\n"),
        _one("a constant's field", "HELD :: box { .held = none }\n\nbox :: struct { held missing }\n\nmain :: function() int {\n    return 1\n}\n",
             "E0315 main.pyco:3 `missing`\n"),
        _one("an array's elements", "box :: struct { held []missing }\n\nmore :: function() int {\n    held := box { .held = [none, none] }\n    return 1\n}\n\nmain :: function() int {\n    return 1\n}\n",
             "E0315 main.pyco:1 `missing`\n"),
        _one("a map's value", "box :: struct { held [int: missing] }\n\nmore :: function() int {\n    held := box { .held = [1: none] }\n    return 1\n}\n\nmain :: function() int {\n    return 1\n}\n",
             "E0315 main.pyco:1 `missing`\n"),
        _one("an argument", "take :: function(given missing) int {\n    return 1\n}\n\nmore :: function() int {\n    return take(none)\n}\n\nmain :: function() int {\n    return 1\n}\n",
             "E0315 main.pyco:1 `missing`\n"),
        _one("a local of one", "take :: function(given missing) int {\n    held := given\n    held = none\n    return 1\n}\n\nmain :: function() int {\n    return 1\n}\n",
             "E0315 main.pyco:1 `missing`\n"),
        _one("beside an arm in error", "take :: function(given int) int {\n    held := if given == 1 then absent else none\n    return 1\n}\n\nmain :: function() int {\n    return 1\n}\n",
             "E0202 main.pyco:2 `absent`\n"),
        _one("beside a match's arm in error", "take :: function(given int) int {\n    held := match given {\n        1 => absent\n        _ => none\n    }\n    return 1\n}\n\nmain :: function() int {\n    return 1\n}\n",
             "E0202 main.pyco:3 `absent`\n"),
        _one("a place that has its type, the parameter alone in error", "take :: function(given missing) ?int {\n    return none\n}\n\nmain :: function() int {\n    return 1\n}\n",
             "E0315 main.pyco:1 `missing`\n"),
        _one("arms that give no type, though nothing is in error", "take :: function(given int) int {\n    held := if given == 1 then none else none\n    return 1\n}\n\nmain :: function() int {\n    return 1\n}\n",
             "E0801 main.pyco:2 `none`\nE0801 main.pyco:2 `none`\n"),
        _one("a condition in error, which says nothing of the arms", "take :: function(given int) int {\n    held := if absent then none else none\n    return 1\n}\n\nmain :: function() int {\n    return 1\n}\n",
             "E0202 main.pyco:2 `absent`\nE0801 main.pyco:2 `none`\nE0801 main.pyco:2 `none`\n"),
        _one("a return of too few", "take :: function(given int) (int, int) {\n    return none\n}\n\nmain :: function() int {\n    return 1\n}\n",
             "E0801 main.pyco:2 `none`\n"),
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), "main", __FILE__, __LINE__);
}

void an_optionals_constant_dumps(test::context_t *context)
{
    // R5's empty optional of an enum without payloads, folded: its value the 0 of the enum's underlying type, as a
    // case's value is typed, though no case is 0 (AQ110: typed by the enum, the dump's annotation asserted), and the
    // value of one present, in the dump as a record of its value and its presence.
    const program_file_t files[] = {{"main.pyco", "priority :: enum { low = 1, normal = 5, high = 10 }\nNOTHING :: checked_convert[priority](7)\nSOME :: checked_convert[priority](5)\n\n"
                                                  "main :: function() (?priority, ?priority) {\n    return NOTHING, SOME\n}\n"}};
    compiled_program_t compiled = {};
    compile_program(context->allocator, context->allocator, files, PYCO_SCRIPT_COUNT_OF(files), "main", &compiled);
    PYCO_SCRIPT_REQUIRE(context, compiled.checked);
    core::string_builder_t out = {.bytes = {.allocator = context->allocator}};
    PYCO_SCRIPT_REQUIRE(context, semantic::dump(&compiled.model, &compiled.program, &compiled.registry, &compiled.interner, &out));
    uint32_t at = 0;
    bool empty = core::find(core::view(&out), core::text("= ?priority { 0, false }"), &at);
    bool present = core::find(core::view(&out), core::text("= ?priority { 5, true }"), &at);
    if (!empty || !present)
    {
        printf("%.*s\n", static_cast<int>(out.bytes.count), out.bytes.data);
    }
    PYCO_SCRIPT_CHECK(context, empty && present);
    core::destroy(&out.bytes);
    destroy_program(&compiled);
}

void a_containers_step_is_refused_as_its_method_is(test::context_t *context)
{
    // AQ614 (08, 09): a writing method through `?.` needs an assignable optional, and a map's index gives a copy
    // (E0905, as a struct's `mutable` method's is, AQ620, `sort_by` with the rest); every other refusal is the
    // method's own, at its own place.
    static const char HEAD[] = "export box :: struct { o ?[]int }\n\nmade :: function() ?[]int { return [5, 1, 4] }\n\nthree :: function() ?[3]int { return none }\n\nscores :: function() ?[string: int] { return [\"a\": 1] }\n\ntaken :: function(&mutable o ?[]int) int {\n    o = none\n    return 1\n}\n\nexport uses :: function() int {\n    b := box { .o = made() }\n    t := three()\n    s := scores()\n    return taken(&mutable b.o) + (t?.length() ?? 1) + (s?.length() ?? 1)\n}\n\n";
    struct step_case_t
    {
        const char *name;
        const char *more;
        const char *body;
        const char *listing;
    };
    static const step_case_t STEPS[] = {
        {"on a call's result", "", "made()?.push(1)", "E0609 main.pyco:22 `made()`\n"},
        {"on a step's result", "", "s := scores()\n    s?.keys()?.push(\"c\")", "E0609 main.pyco:23 `s?.keys()`\n"},
        {"on a map's value", "", "m := [\"a\": [1]]\n    m[\"a\"]?.push(1)", "E0905 main.pyco:23 `m[\"a\"]?.push(1)`\n  note a map's index reads a copy of its value as an optional: change the value where the map holds it with `if &mutable value := scores[key] { ... }`\n"},
        {"on a map's map", "", "m := [\"a\": [1: 2]]\n    m[\"a\"]?.clear()", "E0905 main.pyco:23 `m[\"a\"]?.clear()`\n  note a map's index reads a copy of its value as an optional: change the value where the map holds it with `if &mutable value := scores[key] { ... }`\n"},
        {"on a map's value with no step", "", "m := [\"a\": [1]]\n    m[\"a\"].sort_by(function(e int) int { return e })", "E0905 main.pyco:23 `m[\"a\"].sort_by(function(e int) int { return e })`\n  note a map's index reads a copy of its value as an optional: change the value where the map holds it with `if &mutable value := scores[key] { ... }`\n"},
        {"on a constant", "KEPT :: made()\n\n", "KEPT?.push(1)", "E0609 main.pyco:24 `KEPT`\n"},
        {"on a parameter by value", "export with :: function(o ?[]int) {\n    o?.push(1)\n}\n\n", "", "E0609 main.pyco:22 `o`\n"},
        {"in a method that is not mutable", "box.grow :: function() {\n    this.o?.push(1)\n}\n\n", "", "E0609 main.pyco:22 `this.o`\n"},
        {"on a capture", "export runs :: function(f function(int) int) int { return f(1) }\n\n", "o := made()\n    _ = runs(function(n int) int {\n        o?.push(n)\n        return n\n    })", "E1201 main.pyco:26 `o`\n  note an inline function captures a copy of the variable when it is made: assigning it would change the copy, not the variable\n"},
        {"its result as a value", "", "o := made()\n    _ = o?.push(1)", "E0514 main.pyco:23 `o?.push(1)`\n"},
        {"its result dropped", "", "o := made()\n    o?.pop()", "E0403 main.pyco:23 `o?.pop()`\n"},
        {"no such method", "", "o := made()\n    o?.pushed(1)", "E0604 main.pyco:23 `pushed`\n"},
        {"a fixed array's push", "", "o := three()\n    o?.push(1)", "E0604 main.pyco:23 `push`\n"},
        {"`length` without parentheses", "", "o := made()\n    _ = o?.length", "E0911 main.pyco:23 `length`\n"},
        {"`size()`", "", "o := made()\n    _ = o?.size()", "E0911 main.pyco:23 `size`\n"},
        {"a method as a value", "", "o := made()\n    _ = o?.push", "E1202 main.pyco:23 `o?.push`\n"},
        {"on an array that is no optional", "", "o := [1]\n    _ = o?.length()", "E0804 main.pyco:23 `?.`\n"},
        {"a value of another type", "", "o := made()\n    o?.push(\"a\")", "E0316 main.pyco:23 `\"a\"`\n"},
        {"an index of another type", "", "o := made()\n    _ = o?.remove(1.5)", "E0910 main.pyco:23 `1.5`\n"},
        {"too many arguments", "", "o := made()\n    _ = o?.pop(1)", "E0505 main.pyco:23 `o?.pop(1)`\n"},
        {"a fixed array's index outside it", "", "o := three()\n    o?.swap(0, 3)", "E0901 main.pyco:23 `3`\n"},
        {"an argument that writes the optional", "", "o := made()\n    o?.push(taken(&mutable o))", "E0511 main.pyco:23 `o`\n  label main.pyco:23 `o` passed by reference here, earlier in the call\n"},
        {"an argument that writes the field's", "", "b := box { .o = made() }\n    b.o?.push(taken(&mutable b.o))", "E0511 main.pyco:23 `b.o`\n  label main.pyco:23 `b` passed by reference here, earlier in the call\n"},
        {"a `T`'s sort with no constraint", "export arranged :: function[T](given ?[]T) ?[]T {\n    o := given\n    o?.sort()\n    return o\n}\n\n", "", "E1404 main.pyco:23 `sort`\n  note `T` needs `ordered`\n"},
    };
    for (const step_case_t &step : STEPS)
    {
        char text[2048];
        int length = snprintf(text, sizeof text, "%s%smain :: function() int {\n    %s\n    return 0\n}\n", HEAD, step.more, step.body);
        PYCO_SCRIPT_CHECK(context, length > 0 && static_cast<size_t>(length) < sizeof text);
        const program_case_t one = {.name = step.name, .files = {{"main.pyco", text}}, .count = 1, .listing = step.listing};
        run_programs(context, &one, 1, "main", __FILE__, __LINE__);
    }
}

void a_receiver_is_held_while_its_arguments_are_checked(test::context_t *context)
{
    // 11 "Later arguments": a method's receiver is a `&` argument, or a `&mutable` one, whoever declares the method: a
    // struct's, an array's, a map's and a string's own (AQ640), through a `?.` step and a chain of them, one path by
    // the fields it names (AQ626). So an argument that writes what holds the receiver is E0511 wherever that stands;
    // one that reads it, or writes a field beside it, is not, and nor is a value's.
    static const char HEAD[] = "export inner :: struct { n int = 1 }\n\nexport inner.at :: function(i int) int { return this.n + i }\n\nexport pair :: struct { n int = 1, part ?inner = inner{} }\n\nexport pair.at :: function(i int) int { return this.n + i }\n\n"
                               "export pair.add :: mutable function(i int) { this.n += i }\n\nexport unit :: struct { o ?pair = pair{}, l ?[]int = [1], xs []int = [1], m [int: int] = [1: 1], s string = \"a\", n int = 1 }\n\n"
                               "export unit.change :: mutable function() int {\n    this = unit{}\n    return 0\n}\n\nexport unit.word :: mutable function() string {\n    this = unit{}\n    return \"a\"\n}\n\nexport unit.count :: function() int { return this.n }\n\n"
                               "export unit.name :: function() string { return this.s }\n\nexport grown :: function(&mutable n int) int {\n    n += 1\n    return n\n}\n\nexport worded :: function(&mutable n int) string {\n    n += 1\n    return \"a\"\n}\n\n"
                               "export box :: struct { u unit = unit{} }\n\n";
    struct place_t
    {
        const char *name;
        const char *before; // main's, `$` the call's statement
        const char *more;   // a function of its own that holds the call instead
        const char *path;   // to a unit
        const char *base;
    };
    static const place_t PLACES[] = {
        {"a local", "u := unit{}\n    $", "", "u", "u"},
        {"a field", "b := box{}\n    $", "", "b.u", "b"},
        {"an element", "us := [unit{}, unit{}]\n    $", "", "us[1]", "us"},
        {"an element's element", "us := [[unit{}]]\n    $", "", "us[0][0]", "us"},
        {"a loop's element", "us := [unit{}, unit{}]\n    for &mutable u in us {\n        $\n    }", "", "u", "u"},
        {"a map's value bound", "m := [\"a\": unit{}]\n    if &mutable u := m[\"a\"] {\n        $\n    }", "", "u", "u"},
        {"a `&mutable` parameter", "", "export held :: function(&mutable u unit) {\n    $\n}\n\n", "u", "u"},
        {"`this`", "", "export unit.held :: mutable function() {\n    $\n}\n\n", "this", "this"},
    };
    struct method_t
    {
        const char *name;
        const char *call; // `$` the unit's path, `@` the argument
        bool text;        // its argument a string
    };
    static const method_t METHODS[] = {
        {"a step's method that reads", "_ = $.o?.at(@)", false},     {"a step's method that writes", "$.o?.add(@)", false},     {"a chain's method", "_ = $.o?.part?.at(@)", false},
        {"a step to an array's push", "$.l?.push(@)", false},        {"a step to an array's contains", "_ = $.l?.contains(@)", false}, {"a step to an array's index_of", "_ = $.l?.index_of(@)", false},
        {"an array's contains", "_ = $.xs.contains(@)", false},      {"an array's index_of", "_ = $.xs.index_of(@)", false},    {"an array's push", "$.xs.push(@)", false},
        {"an array's insert", "$.xs.insert(0, @)", false},           {"an array's remove", "_ = $.xs.remove(@)", false},        {"an array's reserve", "$.xs.reserve(@)", false},
        {"an array's swap", "$.xs.swap(0, @)", false},               {"a map's contains", "_ = $.m.contains(@)", false},        {"a map's remove", "_ = $.m.remove(@)", false},
        {"a string's byte", "_ = $.s.byte(@)", false},               {"a string's contains", "_ = $.s.contains(@)", true},      {"a string's find", "_ = $.s.find(@)", true},
        {"a string's starts_with", "_ = $.s.starts_with(@)", true},  {"a string's ends_with", "_ = $.s.ends_with(@)", true},    {"a string's split", "_ = $.s.split(@)", true},
    };
    struct argument_t
    {
        const char *name;
        const char *number; // `$` the unit's path
        const char *text;
        bool refused;
    };
    static const argument_t ARGUMENTS[] = {
        {"writes the unit", "$.change()", "$.word()", true},
        {"reads the unit", "$.count()", "$.name()", false},
        {"writes a field beside it", "grown(&mutable $.n)", "worded(&mutable $.n)", false},
    };
    uint32_t programs = 0;
    for (const place_t &place : PLACES)
    {
        for (const method_t &method : METHODS)
        {
            for (const argument_t &argument : ARGUMENTS)
            {
                // The call's statement, its `$` and `@` filled in, then the program around it.
                char statement[256] = {};
                char text[4096] = {};
                size_t length = 0;
                for (const char *at = method.call; *at != 0; at++)
                {
                    for (const char *part = *at == '@' ? (method.text ? argument.text : argument.number) : at; *part != 0; part++)
                    {
                        length += static_cast<size_t>(snprintf(statement + length, sizeof statement - length, *part == '$' ? "%s" : "%.1s", *part == '$' ? place.path : part));
                        if (*at != '@')
                        {
                            break;
                        }
                    }
                }
                length = static_cast<size_t>(snprintf(text, sizeof text, "%s", HEAD));
                uint32_t line = 0;
                const char *const SHAPES[] = {place.more, "main :: function() int {\n    ", place.before, "\n    return 0\n}\n"};
                for (const char *shape : SHAPES)
                {
                    for (const char *at = shape; *at != 0; at++)
                    {
                        for (uint32_t before = 0; *at == '$' && before < length; before++)
                        {
                            line += text[before] == '\n' ? 1 : 0;
                        }
                        length += static_cast<size_t>(snprintf(text + length, sizeof text - length, *at == '$' ? "%s" : "%.1s", *at == '$' ? statement : at));
                    }
                }
                PYCO_SCRIPT_REQUIRE(context, length + 1 < sizeof text);
                char listing[256] = {};
                char name[160] = {};
                snprintf(listing, sizeof listing, "E0511 main.pyco:%u `%s`\n  label main.pyco:%u `%s` passed by reference here, earlier in the call\n", line + 1, place.base, line + 1, place.base);
                snprintf(name, sizeof name, "%s of %s, its argument one that %s", method.name, place.name, argument.name);
                const program_case_t one = {.name = name, .files = {{"main.pyco", text}}, .count = 1, .listing = argument.refused ? listing : ""};
                run_programs(context, &one, 1, "main", __FILE__, __LINE__);
                programs++;
            }
        }
    }
    // The hold ends with its call: what stands after it in the same call may write the receiver.
    for (const method_t &method : METHODS)
    {
        if (method.call[0] != '_')
        {
            continue; // gives nothing, so no argument
        }
        char text[4096] = {};
        size_t length = static_cast<size_t>(snprintf(text, sizeof text, "%sexport two :: function[T](first T, second int) int {\n    _ = first\n    return second\n}\n\nmain :: function() int {\n    u := unit{}\n    return two(", HEAD));
        for (const char *at = method.call + 4; *at != 0; at++)
        {
            const char *part = *at == '$' ? "u" : *at == '@' ? (method.text ? "u.name()" : "u.count()") : nullptr;
            length += static_cast<size_t>(part != nullptr ? snprintf(text + length, sizeof text - length, "%s", part) : snprintf(text + length, sizeof text - length, "%c", *at));
        }
        snprintf(text + length, sizeof text - length, ", u.change())\n}\n");
        char name[160] = {};
        snprintf(name, sizeof name, "%s, then an argument that writes the unit", method.name);
        const program_case_t one = {.name = name, .files = {{"main.pyco", text}}, .count = 1, .listing = ""};
        run_programs(context, &one, 1, "main", __FILE__, __LINE__);
        programs++;
    }
    printf("pyco-script-semantic-tests: %u programs of a method's receiver and its argument\n", programs);
}
