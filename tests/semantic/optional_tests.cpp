// tests/semantic/optional_tests.cpp - optionals in the checker (plans/005-data 04, R1-R3, R6-R8, R11, R13): `?T` as
// a type of its own, nested, through containment; `none` and `?T{}`; the wrapping, once; equality; E0802 wherever an
// optional's value is needed; `??`, `if :=`, the `else` guard, `must`, `?.` and `try`, with E0803-E0808; the checked
// built-ins and their folding. The examples of 08 are the spec suite's; these hold what no example shows, each
// diagnostic at its place.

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
