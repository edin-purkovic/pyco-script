// tests/semantic/body_tests.cpp - function bodies (pyco-script/src/semantic/bodies.cpp, plans/003 05), listed in
// run_tests.cpp's table: blocks and scopes, locals and local constants, assignment, every statement of 04, calls with
// D15's checks, and the constructs beyond M3's subset in bodies, each diagnostic at its place and with its fix, held to
// docs/language 02, 04 and 05 and to 05's rulings.

#include "programs.h"

#include <stdio.h>

using namespace pyco_script;
using code_t = diagnostics::code_t;

// Functions the tables call: one result, several, and none.
#define CALLEES                                                            \
    "square :: function(value int) int {\n    return value * value\n}\n\n" \
    "pair :: function() (int, int) {\n    return 1, 2\n}\n\n"              \
    "reset :: function() {\n}\n\n"

// A table's row of one file. A row after CALLEES, 11 lines, has its function on line 12.
static program_case_t _one(const char *name, const char *text, const char *listing)
{
    return {.name = name, .files = {{"main.pyco", text}}, .count = 1, .listing = listing};
}

void forms_of_other_languages_note_what_to_write(test::context_t *context)
{
    // 006/05 R13: the notes the catalogue promises for E0116, E0314 and E0315, which the tags of the examples and the
    // syntax suite's codes don't hold.
    const program_case_t PROGRAMS[] = {
        _one("a comment inside an interpolation", "main :: function() int {\n    text := \"a {1 # b}\"\n    return text.length()\n}\n",
             "E0116 main.pyco:2 `{`\n  label main.pyco:2 `#` this `#` starts a comment\n  note A `#` inside an interpolation starts a comment, which runs to the end of the line, so the interpolation is not closed on it.\n"),
        _one("a power operator", "main :: function() int {\n    return 2 ** 3\n}\n", "E0314 main.pyco:2 `**`\n  note Pyco Script has no power operator: `math.pow(x, y)` raises a float to a power.\n"),
        _one("a type a module defines", "half :: function(a byte, b rune) int {\n    return 0\n}\n\nmain :: function() int {\n    return 0\n}\n",
             "E0315 main.pyco:1 `byte`\n  note `byte` is not built in: a module that wants one defines it, `byte :: uint8`\n"
             "E0315 main.pyco:1 `rune`\n  note `rune` is not built in: a module that wants one defines it, `rune :: uint32`\n"),
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), "main", __FILE__, __LINE__);
}

void bodies_report_each_statements_mistakes(test::context_t *context)
{
    // 02's, 04's and 05's errors in a body, each at its place (05 R2): declarations and their counts, `_`, typed
    // declarations, misplaced definitions, assignment and its targets, compound assignment, `++`, expression
    // statements, conditions, loops and labels, `defer`, `return`, and the ternary's arms.
    const program_case_t PROGRAMS[] = {
        _one("a local", "f :: function() int {\n    count := 1\n    return count\n}\n", "W0203 main.pyco:1 `f`\n"),
        _one("more values", "f :: function() int {\n    first, second := 1, 2, 3\n    return first + second\n}\n", "E0420 main.pyco:2 `1, 2, 3`\n"),
        _one("one value for two", "f :: function() int {\n    first, second := 1\n    return first\n}\n", "E0420 main.pyco:2 `1`\n"),
        _one("three names for two results", CALLEES "f :: function() int {\n    low, middle, high := pair()\n    return low\n}\n", "E0515 main.pyco:13 `low, middle, high`\n"),
        _one("one name for two results", CALLEES "f :: function() int {\n    both := pair()\n    return both\n}\n", "E0514 main.pyco:13 `pair()`\n"),
        _one("a name for none", CALLEES "f :: function() int {\n    nothing := reset()\n    return 1\n}\n", "E0514 main.pyco:13 `reset()`\n"),
        _one("two results as an argument", CALLEES "f :: function() int {\n    return square(pair())\n}\n", "E0514 main.pyco:13 `pair()`\n"),
        _one("none discarded", CALLEES "f :: function() {\n    _ = reset()\n}\n", "E0514 main.pyco:13 `reset()`\n"),
        _one("two results discarded", CALLEES "f :: function() {\n    _ = pair()\n    _ = square(2)\n    _ = 5\n}\n", "W0203 main.pyco:1 `square`\n"
                                                                                                                      "W0203 main.pyco:5 `pair`\n"
                                                                                                                      "W0203 main.pyco:9 `reset`\n"
                                                                                                                      "W0203 main.pyco:12 `f`\n"),
        _one("destructured", CALLEES "f :: function() int {\n    low, _ := pair()\n    return low\n}\n", "W0203 main.pyco:1 `square`\n"
                                                                                                         "W0203 main.pyco:5 `pair`\n"
                                                                                                         "W0203 main.pyco:9 `reset`\n"
                                                                                                         "W0203 main.pyco:12 `f`\n"),
        _one("`_` read", "f :: function() int {\n    value := _\n    return value\n}\n", "E0404 main.pyco:2 `_`\n"),
        _one("`_` declared", "f :: function() {\n    _ := 5\n}\n", "E0404 main.pyco:2 `_`\n"),
        _one("a written type", "f :: function() int {\n    count: int = 5\n    return count\n}\n", "E0205 main.pyco:2 `count: int`\n"),
        _one("a written type, its value too large", "f :: function() {\n    small: uint8 = 300\n}\n", "E0205 main.pyco:2 `small: uint8`\nE0304 main.pyco:2 `300`\n"),
        _one("a function in a body", "f :: function() int {\n    helper :: function() int {\n        return 1\n    }\n    return helper()\n}\n", "E0212 main.pyco:2 `helper`\n"),
        _one("its own body checked", "f :: function() {\n    helper :: function() int {\n        return missing\n    }\n}\n", "E0212 main.pyco:2 `helper`\nE0202 main.pyco:3 `missing`\n"),
        _one("an enclosing local unseen by it", "f :: function() {\n    count := 1\n    helper :: function() int {\n        return count\n    }\n}\n", "E0212 main.pyco:3 `helper`\nE0202 main.pyco:4 `count`\n"),
        // Assignment and its targets (04).
        _one("a module constant", "PI :: 3.0\n\nf :: function() {\n    PI = 2.0\n}\n", "E0204 main.pyco:4 `PI`\n"),
        _one("a local constant", "f :: function() {\n    TILE :: 16\n    TILE = 2\n}\n", "E0204 main.pyco:3 `TILE`\n"),
        {.name = "a qualified constant", .files = {{"main.pyco", "import shapes\n\nf :: function() {\n    shapes.SIDE = 2\n}\n"}, {"shapes.pyco", "export SIDE :: 1\n"}}, .count = 2, .listing = "E0204 main.pyco:4 `shapes.SIDE`\n"},
        _one("a by-value parameter", "f :: function(steps int) int {\n    steps -= 1\n    return steps\n}\n",
             "E0507 main.pyco:2 `steps`\n  note a by-value parameter is the caller's value, copied: make it `&mutable` for the caller's variable to change, or copy it into a local\n"),
        _one("a `&` parameter", "f :: function(&value int) {\n    value = 0\n}\n", "E0512 main.pyco:2 `value`\n  note a `&` parameter only reads the caller's value: make it `&mutable` for the caller's variable to change\n"),
        _one("a `&mutable` parameter", "f :: function(&mutable value int) {\n    value = 0\n    value += 1\n    value++\n}\n", "W0203 main.pyco:1 `f`\n"),
        _one("a loop variable", "f :: function() {\n    for index in 0 ..< 3 {\n        index += 2\n    }\n}\n", "E0408 main.pyco:3 `index`\n"),
        _one("a call", CALLEES "f :: function() {\n    square(2) = 2\n}\n", "E0413 main.pyco:13 `square(2)`\n"),
        _one("a function", CALLEES "f :: function() {\n    reset = 1\n}\n", "E0413 main.pyco:13 `reset`\n"),
        _one("parenthesized", "f :: function() {\n    count := 1\n    (count) = 2\n}\n", "E0413 main.pyco:3 `(count)`\n"),
        _one("an undeclared target", "f :: function() {\n    total = 5\n}\n", "E0202 main.pyco:2 `total`\n  note `:=` declares a new local\n"),
        _one("another type", "f :: function() {\n    count := 1\n    count = true\n}\n", "E0316 main.pyco:3 `true`\n"),
        _one("a constant too large", "f :: function() {\n    small := uint8(1)\n    small = 300\n}\n", "E0304 main.pyco:3 `300`\n"),
        _one("a swap", "f :: function() int {\n    first := 1\n    second := 2\n    first, second = second, first\n    return first\n}\n", "W0203 main.pyco:1 `f`\n"),
        _one("three values for two", "f :: function() {\n    first := 1\n    second := 2\n    first, second = 1, 2, 3\n}\n", "E0420 main.pyco:4 `1, 2, 3`\n"),
        _one("results assigned", CALLEES "f :: function() {\n    low := 0\n    high := 0\n    low, high = pair()\n}\n", "W0203 main.pyco:1 `square`\n"
                                                                                                                        "W0203 main.pyco:5 `pair`\n"
                                                                                                                        "W0203 main.pyco:9 `reset`\n"
                                                                                                                        "W0203 main.pyco:12 `f`\n"
                                                                                                                        "W0202 main.pyco:13 `low`\n"
                                                                                                                        "W0202 main.pyco:14 `high`\n"),
        _one("a result of another type", CALLEES "f :: function() {\n    low := 0.5\n    high := 0\n    low, high = pair()\n}\n", "E0316 main.pyco:15 `pair()`\n"),
        // Compound assignment and `++` take the operator's rules (04).
        _one("a float into an int", "f :: function() {\n    count := 1\n    count += 0.5\n}\n", "E0305 main.pyco:3 `0.5`\n"),
        _one("two types", "f :: function() {\n    count := 1\n    ratio := 0.5\n    count += ratio\n}\n",
             "E0301 main.pyco:4 `count += ratio`\n  label main.pyco:4 `count` this is `int`\n  label main.pyco:4 `ratio` this is `float`\n"),
        _one("a bool", "f :: function() {\n    ready := true\n    ready += 1\n}\n", "E0302 main.pyco:3 `ready += 1`\n"),
        _one("a zero divisor", "f :: function() {\n    count := 1\n    count /= 0\n}\n", "E0306 main.pyco:3 `0`\n"),
        _one("a shift by another type", "f :: function() {\n    bits := 1\n    count := uint8(2)\n    bits <<= count\n}\n", "W0203 main.pyco:1 `f`\n"
                                                                                                                            "W0202 main.pyco:2 `bits`\n"),
        _one("a bool incremented", "f :: function() {\n    ready := true\n    ready++\n}\n", "E0302 main.pyco:3 `ready++`\n"),
        _one("`_` compounded", "f :: function() {\n    _ += 1\n    _++\n}\n", "E0404 main.pyco:2 `_`\nE0404 main.pyco:3 `_`\n"),
        // Expression statements (04).
        _one("a comparison", "f :: function() {\n    count := 1\n    count == 2\n}\n", "E0402 main.pyco:3 `count == 2`\n  note `==` compares, and `=` assigns\n"),
        _one("a conversion", "f :: function() {\n    count := 1\n    int64(count)\n}\n", "E0402 main.pyco:3 `int64(count)`\n"),
        _one("a value dropped", CALLEES "f :: function() {\n    square(2)\n}\n", "E0403 main.pyco:13 `square(2)`\n"),
        _one("a built-in's value dropped", "f :: function() {\n    count := 1\n    abs(count)\n    saturating_convert[uint8](count)\n}\n", "E0403 main.pyco:3 `abs(count)`\nE0403 main.pyco:4 `saturating_convert[uint8](count)`\n"),
        _one("results dropped", CALLEES "f :: function() {\n    pair()\n}\n", "E0403 main.pyco:13 `pair()`\n"),
        _one("calls that return nothing", CALLEES "f :: function() {\n    reset()\n    assert(true)\n}\n", "W0203 main.pyco:1 `square`\n"
                                                                                                           "W0203 main.pyco:5 `pair`\n"
                                                                                                           "W0203 main.pyco:9 `reset`\n"
                                                                                                           "W0203 main.pyco:12 `f`\n"),
        // Conditions (04).
        _one("an assertion's condition", "f :: function() {\n    count := 1\n    assert(count)\n}\n", "E0401 main.pyco:3 `count`\n"),
        _one("an assertion's arguments", "f :: function() {\n    assert()\n}\n", "E0505 main.pyco:2 `assert()`\n"),
        _one("an `if`'s", "f :: function() {\n    count := 1\n    if count {\n    } else if count > 0 {\n    }\n}\n", "E0401 main.pyco:3 `count`\n"),
        _one("a `while`'s", "f :: function() {\n    count := 1\n    while count {\n    }\n    while {\n        break\n    }\n}\n", "E0401 main.pyco:3 `count`\n"),
        // Ranges (04 "for").
        _one("floats", "f :: function() {\n    for step in 0.0 ..< 1.0 {\n    }\n}\n", "E0409 main.pyco:2 `0.0 ..< 1.0`\n"),
        _one("two integer types", "f :: function() {\n    for step in int8(0) ..< int16(3) {\n    }\n}\n",
             "E0301 main.pyco:2 `int8(0) ..< int16(3)`\n  label main.pyco:2 `int8(0)` this is `int8`\n  label main.pyco:2 `int16(3)` this is `int16`\n"),
        _one("an untyped bound adapting", "f :: function() int8 {\n    total := int8(0)\n    for step in 0 ..= int8(3) {\n        total += step\n    }\n    return total\n}\n", "W0203 main.pyco:1 `f`\n"),
        _one("an untyped bound too large", "f :: function() {\n    for step in 0 ..= int8(300) {\n    }\n}\n", "E0304 main.pyco:2 `int8(300)`\n"),
        // Steps (09, 005/06 R13): of the bounds' type, a constant adapting; E0908 for a constant zero, E0304 with its
        // note for a negative constant on unsigned bounds, E0301 for a step of another type.
        _one("steps up and down", "f :: function() int {\n    total := 0\n    for value in 0 ..< 10 by 3 {\n        total += value\n    }\n    step := -2\n    for value in 5 ..= 1 by step {\n        total += value\n    }\n    return total\n}\n",
             "W0203 main.pyco:1 `f`\n"),
        _one("a constant zero step", "f :: function() {\n    for value in 0 ..< 5 by 0 {\n    }\n}\n", "E0908 main.pyco:2 `0`\n"),
        _one("an unsigned range counted down", "f :: function() {\n    for value in uint8(9) ..= uint8(1) by -2 {\n    }\n}\n",
             "E0304 main.pyco:2 `-2`\n  note an unsigned range does not count down: count a signed range down instead\n"),
        _one("a step of another type", "f :: function() {\n    step := int16(2)\n    for value in int8(0) ..< int8(9) by step {\n    }\n}\n",
             "E0301 main.pyco:3 `int8(0) ..< int8(9) by step`\n  label main.pyco:3 `int8(0)` this is `int8`\n  label main.pyco:3 `step` this is `int16`\n"),
        _one("a typed step giving untyped bounds no type", "f :: function() {\n    stride := int8(2)\n    for value in 0 ..< 10 by stride {\n    }\n}\n",
             "E0301 main.pyco:3 `0 ..< 10 by stride`\n  label main.pyco:3 `0` this is `int`\n  label main.pyco:3 `stride` this is `int8`\n"),
        _one("a step too large for its type", "f :: function() {\n    for value in int8(0) ..< int8(9) by 300 {\n    }\n}\n", "E0304 main.pyco:2 `300`\n"),
        // Jumps and labels (04).
        _one("`break` outside a loop", "f :: function() {\n    break\n}\n", "E0405 main.pyco:2 `break`\n"),
        _one("`continue` outside a loop", "f :: function() {\n    continue\n}\n", "E0405 main.pyco:2 `continue`\n"),
        _one("a label no loop has", "f :: function() {\n    while true {\n        break outer\n    }\n}\n", "E0406 main.pyco:3 `outer`\n"),
        _one("a label an enclosing loop has", "f :: function() {\n    grid: while true {\n        grid: while true {\n            break grid\n        }\n    }\n}\n", "E0407 main.pyco:3 `grid`\n"),
        _one("sibling loops' labels", "f :: function() {\n    grid: while true {\n        break grid\n    }\n    grid: while true {\n        continue grid\n    }\n}\n", "W0203 main.pyco:1 `f`\n"),
        _one("a label's case", "f :: function() {\n    Outer: while true {\n        break Outer\n    }\n}\n", "E0207 main.pyco:2 `Outer`\n"),
        _one("a label beside a local", "f :: function() int {\n    outer := 1\n    outer: while true {\n        break outer\n    }\n    return outer\n}\n", "W0203 main.pyco:1 `f`\n"),
        // `defer` (04).
        _one("a return in a deferred block", "f :: function() int {\n    defer {\n        return 1\n    }\n    return 0\n}\n", "E0416 main.pyco:3 `return`\n"),
        _one("a break out of one", "f :: function() {\n    while true {\n        defer {\n            break\n        }\n    }\n}\n", "E0416 main.pyco:4 `break`\n"),
        _one("a labelled break out of one", "f :: function() {\n    outer: while true {\n        defer {\n            while true {\n                break outer\n            }\n        }\n    }\n}\n", "E0416 main.pyco:5 `break`\n"),
        _one("a loop inside one", "f :: function() {\n    defer {\n        while true {\n            break\n        }\n    }\n}\n", "W0203 main.pyco:1 `f`\n"),
        // A return out of one is held to nothing more than E0416, whose remedy removes it (one mistake, one report),
        // but its values are still checked as expressions.
        _one("no value out of one, for a result", "f :: function() int {\n    defer {\n        return\n    }\n    return 0\n}\n", "E0416 main.pyco:3 `return`\n"),
        _one("a value out of one, for none", "f :: function() {\n    defer {\n        return 1\n    }\n}\n", "E0416 main.pyco:3 `return`\n"),
        _one("a float out of one, for an int", "f :: function() int {\n    defer {\n        return 2.5\n    }\n    return 0\n}\n", "E0416 main.pyco:3 `return`\n"),
        _one("three values out of one, for two", "f :: function() (int, int) {\n    defer {\n        return 1, 2, 3\n    }\n    return 1, 2\n}\n", "E0416 main.pyco:3 `return`\n"),
        _one("an undefined value out of one", "f :: function() int {\n    defer {\n        return missing\n    }\n    return 0\n}\n", "E0416 main.pyco:3 `return`\nE0202 main.pyco:3 `missing`\n"),
        // `return` (05).
        _one("no value", "f :: function() int {\n    return\n}\n", "E0502 main.pyco:2 `return`\n"),
        _one("a value for none", "f :: function() {\n    return 0\n}\n", "E0503 main.pyco:2 `0`\n"),
        _one("one value for two", "f :: function() (int, int) {\n    return 1\n}\n", "E0504 main.pyco:2 `return 1`\n"),
        _one("three values for two", "f :: function() (int, int) {\n    return 1, 2, 3\n}\n", "E0504 main.pyco:2 `return 1, 2, 3`\n"),
        _one("forwarded", CALLEES "f :: function() (int, int) {\n    return pair()\n}\n", "W0203 main.pyco:1 `square`\n"
                                                                                          "W0203 main.pyco:5 `pair`\n"
                                                                                          "W0203 main.pyco:9 `reset`\n"
                                                                                          "W0203 main.pyco:12 `f`\n"),
        _one("forwarded from another count", CALLEES "f :: function() (int, int, int) {\n    return pair()\n}\n", "E0504 main.pyco:13 `return pair()`\n"),
        _one("forwarded from other types", CALLEES "f :: function() (int, float) {\n    return pair()\n}\n", "E0316 main.pyco:13 `pair()`\n"),
        _one("a value of another type", "f :: function() int {\n    return true\n}\n", "E0316 main.pyco:2 `true`\n"),
        _one("a float for an int", "f :: function() int {\n    return 2.5\n}\n", "E0305 main.pyco:2 `2.5`\n"),
        _one("two results for one", CALLEES "f :: function() int {\n    return pair()\n}\n", "E0514 main.pyco:13 `pair()`\n"),
        _one("values taking the results' types", "f :: function() (uint8, float64) {\n    return 200, 0.1\n}\n", "W0203 main.pyco:1 `f`\n"),
        // The ternary's arms (04).
        _one("arms of two types", "f :: function() {\n    ready := true\n    count := 1\n    ratio := 0.5\n    value := if ready then count else ratio\n}\n", "E0418 main.pyco:5 `ratio`\n"),
        _one("an arm that returns nothing", CALLEES "f :: function() {\n    ready := true\n    value := if ready then reset() else 1\n}\n", "E0419 main.pyco:14 `reset()`\n"),
        _one("untyped arms taking their place's type", "f :: function() uint8 {\n    ready := true\n    small := uint8(1)\n    small = if ready then 1 else 2\n    return if ready then 3 else small\n}\n", "W0203 main.pyco:1 `f`\n"),
        _one("untyped arms at their default", "f :: function() float {\n    ready := true\n    ratio := if ready then 1 else 2.5\n    return ratio\n}\n", "W0203 main.pyco:1 `f`\n"),
        _one("an arm too large for its place", "f :: function() {\n    ready := true\n    small := uint8(1)\n    small = if ready then 300 else 2\n}\n", "E0304 main.pyco:4 `300`\n"),
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), nullptr, __FILE__, __LINE__);
}

void bodies_resolve_names_in_their_scopes(test::context_t *context)
{
    // One map per body under the shadowing ban (05 R1): a block's names end with it, siblings may reuse a name, and a
    // declaration meets everything visible where it stands. A name used before its declaration in an enclosing block is
    // E0203, labelled there; one no enclosing block declares is E0202, each once per name of a body (V3).
    const program_case_t PROGRAMS[] = {
        _one("an enclosing block's local", "f :: function() int {\n    count := 1\n    if count > 0 {\n        count := 2\n    }\n    return count\n}\n",
             "E0201 main.pyco:4 `count`\n  label main.pyco:2 `count` declared here first\n"),
        _one("a universe name", "f :: function() int {\n    max := 1\n    return max + 1\n}\n", "E0201 main.pyco:2 `max`\n  note it is a built-in name of the universe scope, which no declaration may reuse\n"),
        _one("a parameter", "f :: function(value int) int {\n    value := 2\n    return value\n}\n", "E0201 main.pyco:2 `value`\n  label main.pyco:1 `value` declared here first\n"),
        _one("a module-level definition", "LIMIT :: 1\n\nf :: function() int {\n    LIMIT :: 2\n    return LIMIT\n}\n", "E0201 main.pyco:4 `LIMIT`\n  label main.pyco:1 `LIMIT` declared here first\n"),
        {.name = "an import", .files = {{"main.pyco", "import shapes { area }\n\nf :: function() int {\n    area := 2\n    return area\n}\n"}, {"shapes.pyco", "export area :: function() int {\n    return 1\n}\n"}}, .count = 2, .listing = "E0201 main.pyco:4 `area`\n  label main.pyco:1 `area` declared here first\n"},
        _one("a loop variable", "f :: function() {\n    count := 1\n    for count in 0 ..< 3 {\n    }\n}\n", "E0201 main.pyco:3 `count`\n  label main.pyco:2 `count` declared here first\n"),
        _one("sibling blocks", "f :: function() int {\n    total := 0\n    if total == 0 {\n        step := 5\n        total += step\n    }\n    if total > 0 {\n        step := 1\n        total -= step\n    }\n    step := 10\n    return total + step\n}\n", "W0203 main.pyco:1 `f`\n"),
        _one("a loop variable's scope", "f :: function() int {\n    for index in 0 ..< 3 {\n    }\n    index := 1\n    return index\n}\n", "W0203 main.pyco:1 `f`\n"
                                                                                                                                           "W0201 main.pyco:2 `index`\n"),
        _one("a deferred block's scope", "f :: function() int {\n    defer {\n        step := 1\n    }\n    step := 2\n    return step\n}\n", "W0203 main.pyco:1 `f`\n"
                                                                                                                                              "W0201 main.pyco:3 `step`\n"),
        // Order (02 "Blocks and scopes").
        _one("used before", "f :: function() int {\n    doubled := base * 2\n    base := 21\n    return doubled + base\n}\n", "E0203 main.pyco:2 `base`\n  label main.pyco:3 `base` declared here\n"),
        _one("in its own initializer", "f :: function() int {\n    count := count + 1\n    return count\n}\n", "E0203 main.pyco:2 `count`\n  label main.pyco:2 `count` declared here\n"),
        _one("a local constant in its own", "f :: function() int {\n    LIMIT :: LIMIT + 1\n    return LIMIT\n}\n", "E0203 main.pyco:2 `LIMIT`\n  label main.pyco:2 `LIMIT` declared here\n"),
        _one("in an enclosing block, further down", "f :: function() int {\n    if true {\n        total = 1\n    }\n    total := 0\n    return total\n}\n", "E0203 main.pyco:3 `total`\n  label main.pyco:5 `total` declared here\n"),
        _one("in a block that has ended", "f :: function() int {\n    {\n        inner := 1\n    }\n    return inner\n}\n", "E0202 main.pyco:5 `inner`\n"),
        _one("once per name of a body", "f :: function() int {\n    return missing + missing\n}\n\ng :: function() int {\n    return missing\n}\n", "E0202 main.pyco:2 `missing`\nE0202 main.pyco:6 `missing`\n"),
        _one("a misplaced function's own scope", "f :: function() {\n    helper :: function(count int) int {\n        return count\n    }\n    count := 1\n}\n", "E0212 main.pyco:2 `helper`\n"),
        // Local constants (02): constant expressions, through 04's checker.
        _one("a local passed by `&mutable` in one, which runs nothing (AQ600)", "bump :: function(&mutable value int) int {\n    value += 1\n    return value\n}\n\nmain :: function() int {\n    count := 1\n    SECOND :: bump(&mutable count)\n    return SECOND\n}\n", "E0209 main.pyco:8 `count`\n"),
        _one("the same in an argument's own call, and beside it (AQ600)", "bump :: function(&mutable value int) int {\n    value += 1\n    return value\n}\n\nadd_into :: function(amount int, &mutable total int) int {\n    total += amount\n    return total\n}\n\nmain :: function() (int, int) {\n    count := 1\n    SECOND :: add_into(bump(&mutable count), &mutable count)\n    return SECOND, count\n}\n", "E0209 main.pyco:13 `count`\nE0209 main.pyco:13 `count`\n"),
        _one("the same in a call that takes a value (AQ600)", "bump :: function(&mutable value int) int {\n    value += 1\n    return value\n}\n\nplain :: function(a int) int {\n    return a\n}\n\nmain :: function() int {\n    count := 1\n    SECOND :: plain(bump(&mutable count))\n    return SECOND\n}\n", "E0209 main.pyco:12 `count`\n"),
        _one("a local in one", "f :: function() int {\n    base := 4\n    LIMIT :: base * 2\n    return LIMIT\n}\n", "E0209 main.pyco:3 `base`\n"),
        _one("the same in an inline function inside one, its parameter captured beside it (AQ601)", "apply :: function(f function(int) int) int {\n    return f(1)\n}\n\nmain :: function() int {\n    count := 1\n    SECOND :: apply(function(a int) int { return a + count })\n    return SECOND\n}\n", "E0209 main.pyco:7 `count`\n"),
        _one("the same in one no call reaches, dropped (AQ601)", "ignore :: function(f function(int) int) int {\n    return if false then f(1) else 7\n}\n\nmain :: function() int {\n    count := 1\n    SECOND :: ignore(function(a int) int {\n        _ = count\n        return a\n    })\n    return SECOND\n}\n", "E0209 main.pyco:8 `count`\n"),
        _one("the same through a second inline function, whose own capture is the constant's (AQ601)", "apply :: function(f function(int) int) int {\n    return f(1)\n}\n\nmain :: function() int {\n    count := 1\n    SECOND :: apply(function(a int) int {\n        more := a + 4\n        return apply(function(b int) int { return more * a + b + count })\n    })\n    return SECOND\n}\n", "E0209 main.pyco:9 `count`\n"),
        _one("a parameter, a loop's variables and a binding so (AQ601)", "apply :: function(f function(int) int) int {\n    return f(1)\n}\n\nmain :: function() int {\n    return first(2) + second(3)\n}\n\nfirst :: function(count int) int {\n    SECOND :: apply(function(a int) int { return a + count })\n    return SECOND\n}\n\nsecond :: function(count ?int) int {\n    total := 0\n    for value, place in [4, 5] {\n        EACH :: apply(function(a int) int { return a + value * place })\n        total += EACH\n    }\n    if held := count {\n        HELD :: apply(function(a int) int { return a + held })\n        total += HELD\n    }\n    return total\n}\n", "E0209 main.pyco:10 `count`\nE0209 main.pyco:17 `value`\nE0209 main.pyco:17 `place`\nE0209 main.pyco:21 `held`\n"),
        _one("`this` so, and through a second inline function (AQ601)", "apply :: function(f function(int) int) int {\n    return f(1)\n}\n\npoint :: struct { x int }\n\npoint.sum :: function() int {\n    SECOND :: apply(function(a int) int { return a + this.x })\n    THIRD :: apply(function(a int) int { return apply(function(b int) int { return a + b + this.x }) })\n    return SECOND + THIRD\n}\n\nmain :: function() int {\n    return point{ .x = 2 }.sum()\n}\n", "E0209 main.pyco:8 `this`\nE0209 main.pyco:9 `this`\n"),
        _one("a fixed array's length so (AQ601)", "apply :: function(f function(int) int) int {\n    return f(1)\n}\n\nmain :: function() int {\n    count := 1\n    made := [apply(function(a int) int { return a + count })]int{}\n    return made.length()\n}\n", "E0209 main.pyco:7 `count`\n"),
        _one("an inline function's own constant, of its parameter and of what it captures (AQ601)", "apply :: function(f function(int) int) int {\n    return f(1)\n}\n\nmain :: function() int {\n    count := 1\n    return apply(function(a int) int {\n        FIRST :: a + 1\n        SECOND :: count + 1\n        THIRD :: apply(function(b int) int { return b + a + count })\n        return FIRST + SECOND + THIRD\n    })\n}\n", "E0209 main.pyco:8 `a`\nE0209 main.pyco:9 `count`\nE0209 main.pyco:10 `a`\nE0209 main.pyco:10 `count`\n"),
        _one("a path of one written, no constant and no variable there (AQ601)", "apply :: function(f function(int) int) int {\n    return f(1)\n}\n\npoint :: struct { x int }\n\nmain :: function() int {\n    held := point{}\n    SECOND :: apply(function(a int) int {\n        held.x = 3\n        return a\n    })\n    return SECOND + held.x\n}\n", "E1201 main.pyco:10 `held`\n  note an inline function captures a copy of the variable when it is made: assigning it would change the copy, not the variable\nE0209 main.pyco:10 `held`\n"),
        _one("a constant's inline functions reading their own parameters, locals and constants (AQ601)", "apply :: function(f function(int) int) int {\n    return f(1)\n}\n\nexport main :: function() int {\n    LIMIT :: 4\n    SECOND :: apply(function(a int) int {\n        more := a + LIMIT\n        return apply(function(b int) int { return more * 10 + b + a })\n    })\n    return SECOND\n}\n", ""),
        _one("a parameter in one", "f :: function(count int) int {\n    LIMIT :: count\n    return LIMIT\n}\n", "E0209 main.pyco:2 `count`\n"),
        _one("its type written", "f :: function() int64 {\n    LIMIT :: int64 = 5\n    return LIMIT\n}\n", "E0211 main.pyco:2 `int64 = 5`\n"),
        {.name = "an import's constant in one", .files = {{"main.pyco", "import shapes\nimport shapes { SIDE }\n\nf :: function() int {\n    AREA :: SIDE * shapes.SIDE\n    return AREA\n}\n"}, {"shapes.pyco", "export SIDE :: 3\n"}}, .count = 2, .listing = "W0203 main.pyco:4 `f`\n"},
        _one("its case", "f :: function() int {\n    tile :: 16\n    return tile\n}\n", "E0206 main.pyco:2 `tile`\n"),
        _one("an alias in a body", "f :: function() {\n    small :: uint8\n}\n", "E0212 main.pyco:2 `small`\n"),
        _one("names' case and `__`", "f :: function() {\n    playerHealth := 100\n    player__health := 100\n}\n", "E0207 main.pyco:2 `playerHealth`\nE0208 main.pyco:3 `player__health`\n"),
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), nullptr, __FILE__, __LINE__);
}

void calls_follow_their_signatures(test::context_t *context)
{
    // D15 (05 "Calls"): each call's count (E0505, labelled at the definition) and its arguments' types (E0506, labelled
    // at the parameter) and modes (E0507-E0512, E0522), through imports too; recursion and mutual recursion need
    // nothing.
#define MODES                                                                                                                      \
    "reset :: function(&mutable value int) {\n    value = 0\n}\n\n"                                                                \
    "swap :: function(&mutable first int, &mutable second int) {\n    held := first\n    first = second\n    second = held\n}\n\n" \
    "peek :: function(&mutable first int, &second int) {\n    first = second\n}\n\n"                                               \
    "update :: function(&mutable first int, second int) {\n    first = second\n}\n\n"                                              \
    "look :: function(&first int, &second int) int {\n    return first + second\n}\n\n"
    const program_case_t PROGRAMS[] = {
        _one("too many arguments", CALLEES "f :: function() int {\n    return square(2, 3)\n}\n", "E0505 main.pyco:13 `square(2, 3)`\n  label main.pyco:1 `square` defined here\n"),
        _one("an argument of another type", CALLEES "f :: function() int {\n    ratio := 0.5\n    return square(ratio)\n}\n", "E0506 main.pyco:14 `ratio`\n  label main.pyco:1 `value` this parameter takes `int`\n"),
        _one("an untyped argument too large", "small :: function(value uint8) {\n}\n\nf :: function() {\n    small(300)\n}\n", "E0304 main.pyco:5 `300`\n"),
        _one("an untyped argument taking its parameter's type", "small :: function(value uint8, ratio float64) {\n}\n\nf :: function() {\n    small(200, 0.1)\n}\n", "W0203 main.pyco:1 `small`\n"
                                                                                                                                                                     "W0501 main.pyco:1 `value`\n"
                                                                                                                                                                     "W0501 main.pyco:1 `ratio`\n"
                                                                                                                                                                     "W0203 main.pyco:4 `f`\n"),
        _one("a local called", "f :: function() int {\n    count := 3\n    return count(2)\n}\n", "E0521 main.pyco:3 `count`\n"),
        _one("a marker missing", MODES "f :: function() {\n    count := 5\n    reset(count)\n}\n", "E0508 main.pyco:25 `count`\n"),
        _one("a bare `&` for `&mutable`", MODES "f :: function() {\n    count := 5\n    reset(&count)\n}\n", "E0522 main.pyco:25 `&`\n"),
        _one("a marker for a value", CALLEES "f :: function() int {\n    count := 5\n    return square(&mutable count)\n}\n", "E0509 main.pyco:14 `&mutable`\n"),
        _one("a bare `&` for a value", CALLEES "f :: function() int {\n    count := 5\n    return square(&count)\n}\n", "E0522 main.pyco:14 `&`\n"),
        _one("a literal", MODES "f :: function() {\n    reset(&mutable 5)\n}\n", "E0510 main.pyco:24 `5`\n"),
        _one("a constant", MODES "LIMIT :: 1\n\nf :: function() {\n    reset(&mutable LIMIT)\n}\n", "E0510 main.pyco:26 `LIMIT`\n"),
        _one("a by-value parameter", MODES "f :: function(value int) {\n    reset(&mutable value)\n}\n", "E0510 main.pyco:24 `value`\n"),
        _one("a loop variable", MODES "f :: function() {\n    for index in 0 ..< 3 {\n        reset(&mutable index)\n    }\n}\n", "E0510 main.pyco:25 `index`\n"),
        _one("an expression, unmarked", MODES "f :: function() {\n    count := 5\n    reset(count + 1)\n}\n", "E0510 main.pyco:25 `count + 1`\n"),
        _one("a `&mutable` parameter passed on", MODES "f :: function(&mutable value int) {\n    reset(&mutable value)\n}\n", "W0203 main.pyco:1 `reset`\n"
                                                                                                                              "W0203 main.pyco:5 `swap`\n"
                                                                                                                              "W0203 main.pyco:11 `peek`\n"
                                                                                                                              "W0203 main.pyco:15 `update`\n"
                                                                                                                              "W0203 main.pyco:19 `look`\n"
                                                                                                                              "W0203 main.pyco:23 `f`\n"),
        _one("a variable of another type", MODES "f :: function() {\n    ratio := 0.5\n    reset(&mutable ratio)\n}\n", "E0506 main.pyco:25 `ratio`\n  label main.pyco:1 `value` this parameter takes `int`\n"),
        _one("one variable twice", MODES "f :: function() {\n    count := 5\n    swap(&mutable count, &mutable count)\n}\n", "E0511 main.pyco:25 `count`\n  label main.pyco:25 `count` passed here too\n"),
        _one("and to a `&` parameter", MODES "f :: function() {\n    count := 5\n    peek(&mutable count, count)\n}\n", "E0511 main.pyco:25 `count`\n  label main.pyco:25 `count` passed here too\n"),
        _one("and by value", MODES "f :: function() {\n    count := 5\n    update(&mutable count, count)\n}\n", "W0203 main.pyco:1 `reset`\n"
                                                                                                                "W0203 main.pyco:5 `swap`\n"
                                                                                                                "W0203 main.pyco:11 `peek`\n"
                                                                                                                "W0203 main.pyco:15 `update`\n"
                                                                                                                "W0203 main.pyco:19 `look`\n"
                                                                                                                "W0203 main.pyco:23 `f`\n"),
        _one("to two `&` parameters", MODES "f :: function() int {\n    count := 5\n    return look(count, count)\n}\n", "W0203 main.pyco:1 `reset`\n"
                                                                                                                         "W0203 main.pyco:5 `swap`\n"
                                                                                                                         "W0203 main.pyco:11 `peek`\n"
                                                                                                                         "W0203 main.pyco:15 `update`\n"
                                                                                                                         "W0203 main.pyco:19 `look`\n"
                                                                                                                         "W0203 main.pyco:23 `f`\n"),
        _one("in two calls", MODES "f :: function() {\n    count := 5\n    reset(&mutable count)\n    reset(&mutable count)\n}\n", "W0203 main.pyco:1 `reset`\n"
                                                                                                                                   "W0203 main.pyco:5 `swap`\n"
                                                                                                                                   "W0203 main.pyco:11 `peek`\n"
                                                                                                                                   "W0203 main.pyco:15 `update`\n"
                                                                                                                                   "W0203 main.pyco:19 `look`\n"
                                                                                                                                   "W0203 main.pyco:23 `f`\n"),
        // AQ60's (B): a later argument may not change, through a call inside it, a path an earlier argument passes by
        // reference (05 and 11 "Exclusivity"); it may read it, and an earlier argument may change it first.
        _one("in a call inside a later argument", MODES "bump :: function(&mutable value int) int {\n    value += 1\n    return value\n}\n\nf :: function() {\n    count := 5\n    update(&mutable count, bump(&mutable count))\n}\n",
             "E0511 main.pyco:30 `count`\n  label main.pyco:30 `count` passed by reference here, earlier in the call\n"),
        _one("in a call inside a later argument to a `&` parameter", MODES "bump :: function(&mutable value int) int {\n    value += 1\n    return value\n}\n\nf :: function() int {\n    count := 5\n    return look(count, bump(&mutable count))\n}\n",
             "E0511 main.pyco:30 `count`\n  label main.pyco:30 `count` passed by reference here, earlier in the call\n"),
        _one("in a call deeper inside a later argument", MODES "bump :: function(&mutable value int) int {\n    value += 1\n    return value\n}\n\ntwice :: function(value int) int {\n    return value * 2\n}\n\nf :: function() {\n    count := 5\n    update(&mutable count, twice(twice(bump(&mutable count))))\n}\n",
             "E0511 main.pyco:34 `count`\n  label main.pyco:34 `count` passed by reference here, earlier in the call\n"),
        _one("read by a later argument", MODES "f :: function() {\n    count := 5\n    update(&mutable count, count + 1)\n}\n", "W0203 main.pyco:1 `reset`\n"
                                                                                                                                "W0203 main.pyco:5 `swap`\n"
                                                                                                                                "W0203 main.pyco:11 `peek`\n"
                                                                                                                                "W0203 main.pyco:15 `update`\n"
                                                                                                                                "W0203 main.pyco:19 `look`\n"
                                                                                                                                "W0203 main.pyco:23 `f`\n"),
        _one("changed by an earlier argument", MODES "bump :: function(&mutable value int) int {\n    value += 1\n    return value\n}\n\ng :: function() int {\n    count := 5\n    return look(bump(&mutable count), count)\n}\n",
             "W0203 main.pyco:1 `reset`\n"
             "W0203 main.pyco:5 `swap`\n"
             "W0203 main.pyco:11 `peek`\n"
             "W0203 main.pyco:15 `update`\n"
             "W0203 main.pyco:19 `look`\n"
             "W0203 main.pyco:23 `bump`\n"
             "W0203 main.pyco:28 `g`\n"),
        _one("recursion", "fibonacci :: function(n int) int {\n    if n < 2 {\n        return n\n    }\n    return fibonacci(n - 1) + fibonacci(n - 2)\n}\n\n"
                          "is_even :: function(n int) bool {\n    return if n == 0 then true else is_odd(n - 1)\n}\n\nis_odd :: function(n int) bool {\n    return if n == 0 then false else is_even(n - 1)\n}\n",
             "W0203 main.pyco:1 `fibonacci`\n"
             "W0203 main.pyco:8 `is_even`\n"
             "W0203 main.pyco:12 `is_odd`\n"),
        {.name = "through imports", .files = {{"main.pyco", "import shapes\nimport shapes { area }\n\nf :: function() int {\n    return shapes.area(2, 3) + area(1, 1)\n}\n"}, {"shapes.pyco", "export area :: function(width int, height int) int {\n    return width * height\n}\n"}}, .count = 2, .listing = "W0203 main.pyco:4 `f`\n"},
        {.name = "an import's count", .files = {{"main.pyco", "import shapes\n\nf :: function() int {\n    return shapes.area(2)\n}\n"}, {"shapes.pyco", "export area :: function(width int, height int) int {\n    return width * height\n}\n"}}, .count = 2, .listing = "E0505 main.pyco:4 `shapes.area(2)`\n  label shapes.pyco:1 `area` defined here\n"},
        {.name = "a private name through its module", .files = {{"main.pyco", "import shapes\n\nf :: function() int {\n    return shapes.scale(3)\n}\n"}, {"shapes.pyco", "scale :: function(value int) int {\n    return value * 2\n}\n"}}, .count = 2, .listing = "E1713 main.pyco:4 `shapes.scale`\n"
                                                                                                                                                                                                                                                                    "  note `scale` exists but is not exported\n"
                                                                                                                                                                                                                                                                    "W0203 shapes.pyco:1 `scale`\n"},
        {.name = "a module as a value", .files = {{"main.pyco", "import shapes\n\nf :: function() int {\n    return shapes\n}\n"}, {"shapes.pyco", "export SIDE :: 1\n"}}, .count = 2, .listing = "E1715 main.pyco:4 `shapes`\n  note a module is reached through its exports, as `shapes.name`\n"},
    };
#undef MODES
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), nullptr, __FILE__, __LINE__);
}

void body_fixes_say_what_was_meant(test::context_t *context)
{
    // Each fix applied to its file: E0205's three forms (02), `=` for a comparison (E0402), the discard (E0403, E0404),
    // `=` for a redeclared local (E0201) and `:=` for an undeclared one (E0202), `&mutable` for a parameter written
    // (E0507, E0512), and the markers (E0508, E0509, E0522).
    struct fix_t
    {
        const char *text;
        code_t code;
        const char *fixed;
    };
    const fix_t FIXES[] = {
        {"f :: function() int {\n    count: int = 5\n    return count\n}\n", code_t::e0205, "machine `let the value give the type`\nf :: function() int {\n    count := int(5)\n    return count\n}\n"},
        {"f :: function() int {\n    count: int\n    return count\n}\n", code_t::e0205, "machine `the type's default value`\nf :: function() int {\n    count := int{}\n    return count\n}\n"},
        {"f :: function() int {\n    other := 1\n    count: int = other\n    return count\n}\n", code_t::e0205, "machine `let the value give the type`\nf :: function() int {\n    other := 1\n    count := other\n    return count\n}\n"},
        {"f :: function() float {\n    other := 1\n    ratio: float = other\n    return ratio\n}\n", code_t::e0205, "manual `let the value give the type`\nf :: function() float {\n    other := 1\n    ratio := float(other)\n    return ratio\n}\n"},
        {"f :: function() {\n    count := 1\n    count == 2\n}\n", code_t::e0402, "manual `assign`\nf :: function() {\n    count := 1\n    count = 2\n}\n"},
        {"square :: function(value int) int {\n    return value * value\n}\n\nf :: function() {\n    square(2)\n}\n", code_t::e0403, "machine `drop it on purpose`\nsquare :: function(value int) int {\n    return value * value\n}\n\nf :: function() {\n    _ = square(2)\n}\n"},
        {"f :: function() {\n    _ := 5\n}\n", code_t::e0404, "machine `drop the value`\nf :: function() {\n    _ = 5\n}\n"},
        {"f :: function() int {\n    count := 1\n    {\n        count := 2\n    }\n    return count\n}\n", code_t::e0201, "manual `assign the local instead`\nf :: function() int {\n    count := 1\n    {\n        count = 2\n    }\n    return count\n}\n"},
        {"f :: function() {\n    total = 5\n}\n", code_t::e0202, "manual `declare it`\nf :: function() {\n    total := 5\n}\n"},
        {"f :: function(steps int) {\n    steps = 1\n}\n", code_t::e0507, "manual `make it `&mutable``\nf :: function(&mutable steps int) {\n    steps = 1\n}\n"},
        {"f :: function(&steps int) {\n    steps = 1\n}\n", code_t::e0512, "manual `make it `&mutable``\nf :: function(&mutable steps int) {\n    steps = 1\n}\n"},
        {"reset :: function(&mutable value int) {\n    value = 0\n}\n\nf :: function() {\n    count := 1\n    reset(count)\n}\n", code_t::e0508, "machine `mark it`\nreset :: function(&mutable value int) {\n    value = 0\n}\n\nf :: function() {\n    count := 1\n    reset(&mutable count)\n}\n"},
        {"reset :: function(&mutable value int) {\n    value = 0\n}\n\nf :: function() {\n    count := 1\n    reset(&count)\n}\n", code_t::e0522, "machine `the parameter is `&mutable``\nreset :: function(&mutable value int) {\n    value = 0\n}\n\nf :: function() {\n    count := 1\n    reset(&mutable count)\n}\n"},
        // The parentheses around a span dropped (E1103, AQ632).
        {"sum :: function(&values span[int]) int {\n    return ( values )[0]\n}\n", code_t::e1103, "machine `remove the parentheses`\nsum :: function(&values span[int]) int {\n    return values[0]\n}\n"},
        // A range's second name dropped (E0917, AQ504).
        {"f :: function() int {\n    total := 0\n    for index, value in 0 ..< 3 {\n        total += value\n    }\n    return total\n}\n", code_t::e0917, "machine `drop the first name`\nf :: function() int {\n    total := 0\n    for value in 0 ..< 3 {\n        total += value\n    }\n    return total\n}\n"},
        {"twice :: function(value int) int {\n    return value * 2\n}\n\nf :: function() int {\n    count := 1\n    return twice(&mutable count)\n}\n", code_t::e0509, "machine `remove it: the parameter takes a value`\ntwice :: function(value int) int {\n    return value * 2\n}\n\nf :: function() int {\n    count := 1\n    return twice(count)\n}\n"},
    };
    uint32_t rows = 0;
    for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(FIXES); index++)
    {
        const program_file_t files[] = {{"main.pyco", FIXES[index].text}};
        compiled_program_t compiled = {};
        compile_program(context->allocator, context->allocator, files, 1, nullptr, &compiled);
        core::string_builder_t out = {.bytes = {.allocator = context->allocator}};
        bool right = compiled.checked && diagnostics::count(&compiled.diagnostics) == 1 && diagnostics::diagnostic(&compiled.diagnostics, 0).code == FIXES[index].code && fixed_text(&compiled, 0, &out) &&
                     same_text(core::view(&out), FIXES[index].fixed);
        if (!right)
        {
            printf("the fixes of `%s` are:\n%.*s", FIXES[index].text, static_cast<int>(out.bytes.count), out.bytes.data);
            lists_as(context, &compiled, "", FIXES[index].text);
            test::fail_at(context, __FILE__, __LINE__, FIXES[index].text);
        }
        core::destroy(&out);
        destroy_program(&compiled);
        rows++;
    }
    PYCO_SCRIPT_CHECK_EQUAL(context, rows, PYCO_SCRIPT_COUNT_OF(FIXES));
}

void bodies_go_on_past_what_m3_lacks(test::context_t *context)
{
    // A construct beyond the subset in a body ends the compilation `unsupported` with its feature, the earliest in
    // program order naming the status whichever pass meets it (05 R9). Checking goes on past it: its parts that are
    // expressions are checked, and a local it initializes is in error, quietly.
    struct case_t
    {
        const char *text;
        const char *feature;
        const char *listing;
    };
    const case_t CASES[] = {
        // A map's reference loop compiles since 07-2 (R7), and a function's type where a value goes is E0607 since
        // 006/01-2; a task type's value stands for what is still beyond the subset since 006/03 made generics whole. A
        // range's `&` and second name are E0909 and E0917 since 006/04-3 (AQ504).
        {"f :: function() {\n    step := async[int]{}\n    count := missing + 1\n}\n", "coroutines", "E0202 main.pyco:3 `missing`\n"},
        {"f :: function() {\n    step := async[int]{}\n    for value in 0 ..< 2 {\n        count := missing + value\n    }\n}\n", "coroutines", "E0202 main.pyco:4 `missing`\n"},
        {"f :: function() {\n    shape :: interface { area :: function() int }\n    spot := shape\n}\n", "interfaces", "E0212 main.pyco:2 `shape`\n"},
        // A map literal of type names: its parts' own errors are found (05 R9), each a type where a value goes (06),
        // beside a construct still unsupported.
        {"f :: function() {\n    table := [int: float]\n    step := async[int]{}\n}\n", "coroutines", "E0607 main.pyco:2 `int`\nE0607 main.pyco:2 `float`\n"},
        {"f :: function() {\n    step := async[int]{}\n}\n", "coroutines", ""},
        // What `await` takes is a call, checked with no expected type, so its arguments' own errors are found (B82).
        {"fetch :: function(at int) int {\n    return at\n}\n\nf :: function() {\n    value := await fetch(missing)\n}\n", "coroutines", "E0202 main.pyco:6 `missing`\n"},
        // The earliest construct, a body's before a later definition's, which the declarations' pass meets first (B87).
        {"f :: function() {\n    step := async[int]{}\n}\n\n@inline\narea :: function() {\n}\n", "coroutines", ""},
        // A task's type where a value goes (AK2).
        {"f :: function() {\n    step := async[int]\n}\n", "coroutines", ""},
        // A slice is 09's, after any value and as any target or argument, its bounds checked (AQ89: it ended in an
        // error unreported, or compiled with the slice dropped after a call).
    };
    uint32_t rows = 0;
    for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(CASES); index++)
    {
        const program_file_t files[] = {{"main.pyco", CASES[index].text}};
        compiled_program_t compiled = {};
        compile_program(context->allocator, context->allocator, files, 1, nullptr, &compiled);
        bool right = lists_as(context, &compiled, CASES[index].listing, CASES[index].text) && compiled.model.status == semantic::status_t::unsupported && same_text(semantic::feature_name(compiled.model.feature), CASES[index].feature);
        if (!right)
        {
            printf("`%s` ends %s\n", CASES[index].text, compiled.model.status == semantic::status_t::unsupported ? semantic::feature_name(compiled.model.feature).data : "supported");
            test::fail_at(context, __FILE__, __LINE__, CASES[index].text);
        }
        destroy_program(&compiled);
        rows++;
    }
    PYCO_SCRIPT_CHECK_EQUAL(context, rows, PYCO_SCRIPT_COUNT_OF(CASES));
}

void the_dump_shows_a_body(test::context_t *context)
{
    // K6 for bodies (05 R8): every local, local constant, label and loop variable a symbol, a parameter's mode on its
    // row, every expression's use type and value, a call's resolution and its result's type, and a labelled `break`'s
    // label.
    const program_file_t files[] = {{"main.pyco", "swap :: function(&mutable first int, &second int) {\n    first = second\n}\n\nmain :: function() int {\n    total := 0\n    LIMIT :: 2\n"
                                                  "    outer: for index in 0 ..< LIMIT {\n        total += index\n        if total > 3 {\n            break outer\n        }\n    }\n    swap(&mutable total, 1)\n    return total * 2\n}\n"}};
    compiled_program_t compiled = {};
    compile_program(context->allocator, context->allocator, files, PYCO_SCRIPT_COUNT_OF(files), "main", &compiled);
    PYCO_SCRIPT_REQUIRE(context, compiled.checked);
    core::string_builder_t out = {.bytes = {.allocator = context->allocator}};
    PYCO_SCRIPT_REQUIRE(context, semantic::dump(&compiled.model, &compiled.program, &compiled.registry, &compiled.interner, &out));
    const char *expected = R"dump(symbols
  #57 function swap main.pyco 1:1-1:5 : function(&mutable int, &int) used 1
  #58 function main main.pyco 5:1-5:5 : function() int
  #59 parameter first main.pyco 1:27-1:32 : int by &mutable written 1
  #60 parameter second main.pyco 1:39-1:45 : int by & used 1
  #61 local total main.pyco 6:5-6:10 : int used 3 written 1
  #62 local_constant LIMIT main.pyco 7:5-7:10 : untyped integer = 2 used 1
  #63 label outer main.pyco 8:5-8:11 used 1
  #64 loop_variable index main.pyco 8:16-8:21 : int used 1
module main
file main.pyco
(module 1:1-17:1
  (function 1:1-3:2
    (name swap 1:1-1:5 -> #57 swap)
    (parameters 1:17-1:50
      (parameter &mutable 1:18-1:36 -> #59 first
        (name first 1:27-1:32 -> #59 first)
        (name int 1:33-1:36 -> #2 int : int))
      (parameter & 1:38-1:49 -> #60 second
        (name second 1:39-1:45 -> #60 second)
        (name int 1:46-1:49 -> #2 int : int)))
    (block 1:51-3:2
      (assignment 2:5-2:19
        (targets 2:5-2:10
          (name first 2:5-2:10 -> #59 first : int))
        (expressions 2:13-2:19
          (name second 2:13-2:19 -> #60 second : int)))))
  (function 5:1-16:2
    (name main 5:1-5:5 -> #58 main)
    (parameters 5:17-5:19)
    (results 5:20-5:23
      (name int 5:20-5:23 -> #2 int : int))
    (block 5:24-16:2
      (declaration 6:5-6:15
        (bindings 6:5-6:10
          (name total 6:5-6:10 -> #61 total))
        (expressions 6:14-6:15
          (integer 0 6:14-6:15 : int = 0)))
      (definition 7:5-7:15
        (name LIMIT 7:5-7:10 -> #62 LIMIT)
        (integer 2 7:14-7:15 : untyped integer = 2))
      (for 8:5-13:6
        (label outer 8:5-8:11 -> #63 outer)
        (bindings 8:16-8:21
          (name index 8:16-8:21 -> #64 index))
        (range ..< 8:25-8:36 : int
          (integer 0 8:25-8:26 : int = 0)
          (name LIMIT 8:31-8:36 -> #62 LIMIT : int = 2))
        (block 8:37-13:6
          (compound_assignment += 9:9-9:23 : int
            (name total 9:9-9:14 -> #61 total : int)
            (name index 9:18-9:23 -> #64 index : int))
          (if 10:9-12:10
            (comparison > 10:12-10:21 : bool
              (name total 10:12-10:17 -> #61 total : int)
              (integer 3 10:20-10:21 : int = 3))
            (block 10:22-12:10
              (break 11:13-11:24
                (name outer 11:19-11:24 -> #63 outer))))))
      (expression 14:5-14:28
        (postfix 14:5-14:28 : ()
          (name swap 14:5-14:9 -> #57 swap)
          (arguments 14:9-14:28 ~ call
            (mutable_argument 14:10-14:24
              (name total 14:19-14:24 -> #61 total : int))
            (integer 1 14:26-14:27 : int = 1))))
      (return 15:5-15:21
        (product 15:12-15:21 : int
          (name total 15:12-15:17 -> #61 total : int)
          * (integer 2 15:20-15:21 : int = 2))))))
status compiled
)dump";
    bool same = same_text(core::view(&out), expected);
    if (!same)
    {
        printf("the dump is:\n%.*s", static_cast<int>(out.bytes.count), out.bytes.data);
    }
    PYCO_SCRIPT_CHECK(context, same);
    core::destroy(&out);
    destroy_program(&compiled);
}

void the_model_holds_every_value_the_ir_builder_reads(test::context_t *context)
{
    // Two places where 03's rules give a constant a type that no node held before 06 (plans/003 06, found while
    // building): a chain's untyped constants folded into one, which its first typed operand then gives its type, kept
    // by the chain's node, in an arithmetic chain, a bitwise one and a float one computed in its type; and an untyped
    // shift count, which takes its default type, `int`, at its node, in `<<=` as in `>>`. A lone untyped first operand,
    // `2 * value`, takes its type at its own node, as before.
    const program_file_t files[] = {{"main.pyco", "f :: function(small int8, ratio float32) (int8, float32) {\n    value := small\n    value <<= 2\n    return 100 + 20 + value - 3 + (0x30 | 0x0F | (value >> 1)) - (2 * value), 1.5 * 2.0 * ratio\n}\n"}};
    compiled_program_t compiled = {};
    compile_program(context->allocator, context->allocator, files, PYCO_SCRIPT_COUNT_OF(files), nullptr, &compiled);
    PYCO_SCRIPT_REQUIRE(context, compiled.checked);
    core::string_builder_t out = {.bytes = {.allocator = context->allocator}};
    PYCO_SCRIPT_REQUIRE(context, semantic::dump(&compiled.model, &compiled.program, &compiled.registry, &compiled.interner, &out));
    const char *expected = R"dump(symbols
  #57 function f main.pyco 1:1-1:2 : function(int8, float) (int8, float)
  #58 parameter small main.pyco 1:15-1:20 : int8 used 1
  #59 parameter ratio main.pyco 1:27-1:32 : float used 1
  #60 local value main.pyco 2:5-2:10 : int8 used 3 written 1
module main
file main.pyco
(module 1:1-6:1
  (function 1:1-5:2
    (name f 1:1-1:2 -> #57 f)
    (parameters 1:14-1:41
      (parameter 1:15-1:25 -> #58 small
        (name small 1:15-1:20 -> #58 small)
        (name int8 1:21-1:25 -> #3 int8 : int8))
      (parameter 1:27-1:40 -> #59 ratio
        (name ratio 1:27-1:32 -> #59 ratio)
        (name float32 1:33-1:40 -> #12 float32 : float)))
    (results 1:42-1:57
      (name int8 1:43-1:47 -> #3 int8 : int8)
      (name float32 1:49-1:56 -> #12 float32 : float))
    (block 1:58-5:2
      (declaration 2:5-2:19
        (bindings 2:5-2:10
          (name value 2:5-2:10 -> #60 value))
        (expressions 2:14-2:19
          (name small 2:14-2:19 -> #58 small : int8)))
      (compound_assignment <<= 3:5-3:16 : int8
        (name value 3:5-3:10 -> #60 value : int8)
        (integer 2 3:15-3:16 : int = 2))
      (return 4:5-4:96
        (sum 4:12-4:77 : int8 prefix = 120
          (integer 100 4:12-4:15 : untyped integer = 100)
          + (integer 20 4:18-4:20 : untyped integer = 20)
          + (name value 4:23-4:28 -> #60 value : int8)
          - (integer 3 4:31-4:32 : int8 = 3)
          + (parenthesized 4:35-4:63 : int8
            (bit_or 4:36-4:62 : int8 prefix = 63
              (integer 0x30 4:36-4:40 : untyped integer = 48)
              | (integer 0x0F 4:43-4:47 : untyped integer = 15)
              | (parenthesized 4:50-4:62 : int8
                (shift 4:51-4:61 : int8
                  (name value 4:51-4:56 -> #60 value : int8)
                  >> (integer 1 4:60-4:61 : int = 1)))))
          - (parenthesized 4:66-4:77 : int8
            (product 4:67-4:76 : int8
              (integer 2 4:67-4:68 : int8 = 2)
              * (name value 4:71-4:76 -> #60 value : int8))))
        (product 4:79-4:96 : float prefix = 3.0
          (float 1.5 4:79-4:82 : untyped float = 1.5 | 1.5)
          * (float 2.0 4:85-4:88 : untyped float = 2.0 | 2.0)
          * (name ratio 4:91-4:96 -> #59 ratio : float))))))
status compiled
)dump";
    bool same = same_text(core::view(&out), expected);
    if (!same)
    {
        printf("the dump is:\n%.*s", static_cast<int>(out.bytes.count), out.bytes.data);
    }
    PYCO_SCRIPT_CHECK(context, same);
    core::destroy(&out);
    destroy_program(&compiled);
}

// The value a body's local constant `name` folded to, as the dump writes it.
static bool _local_constant_is(test::context_t *context, const compiled_program_t *compiled, const char *name, const char *expected)
{
    core::string_builder_t out = {.bytes = {.allocator = context->allocator}};
    bool written = false;
    for (uint32_t index = compiled->model.first_declared; index < compiled->model.symbols.count && !written; index++)
    {
        const semantic::symbol_row_t &row = semantic::symbol(&compiled->model, {index});
        if (row.kind == semantic::symbol_kind_t::local_constant && same_text(core::text_of(&compiled->interner, row.name), name))
        {
            written = row.value._value != 0 && semantic::append_constant(&out, &compiled->model, row.value);
        }
    }
    bool same = written && same_text(core::view(&out), expected);
    if (!same)
    {
        printf("`%s` is: %.*s\n", name, static_cast<int>(out.bytes.count), out.bytes.data);
    }
    core::destroy(&out);
    return same;
}

void local_constants_fold_and_untyped_floats_wait_for_every_use(test::context_t *context)
{
    // A local constant folds as a module-level one does, naming module constants and earlier local ones (02). An
    // untyped float constant nothing uses takes its default type once every body is checked (04 C4, 05 R6): unused,
    // module-level or local, it is checked in `float`; used in a body, in the type its use gives.
    const program_file_t folded[] = {{"main.pyco", "SPEED :: 4\n\nf :: function() int64 {\n    TILE :: SPEED * 4\n    WIDE :: int64(TILE) + 1\n    return WIDE\n}\n"}};
    compiled_program_t compiled = {};
    compile_program(context->allocator, context->allocator, folded, 1, nullptr, &compiled);
    PYCO_SCRIPT_CHECK(context, lists_as(context, &compiled, "W0203 main.pyco:1 `SPEED`\nW0203 main.pyco:3 `f`\n", "folded") && _local_constant_is(context, &compiled, "TILE", "16") && _local_constant_is(context, &compiled, "WIDE", "17"));
    destroy_program(&compiled);
    const program_case_t PROGRAMS[] = {
        _one("unused at the module level", "INFINITE :: 1.0 / 0.0\n\nf :: function() int {\n    return 1\n}\n", "E0309 main.pyco:1 `1.0 / 0.0`\n"),
        _one("unused in a body", "f :: function() int {\n    INFINITE :: 1.0 / 0.0\n    return 1\n}\n", "E0309 main.pyco:2 `1.0 / 0.0`\n"),
        _one("used in a body's float64", "LARGE :: 1e300 * 10.0\n\nf :: function() float64 {\n    return LARGE\n}\n", "W0203 main.pyco:1 `LARGE`\n"
                                                                                                                      "W0203 main.pyco:3 `f`\n"),
        _one("used in an expression in error", "LARGE :: 1e300 * 10.0\n\nf :: function() float64 {\n    return LARGE + missing\n}\n", "E0202 main.pyco:4 `missing`\n"),
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), nullptr, __FILE__, __LINE__);
}

void long_bodies_cost_no_stack(test::context_t *context)
{
    // A body of 10,000 statements is walked by a loop, not by recursion (05 R10), with one local per statement.
    core::string_builder_t text = {.bytes = {.allocator = context->allocator}};
    bool built = core::append(&text, core::text("f :: function() int {\n    total := 0\n"));
    for (uint32_t index = 0; index < 10000 && built; index++)
    {
        built = core::append(&text, core::text("    step")) && core::append_unsigned(&text, index) && core::append(&text, core::text(" := total + 1\n    total = step")) && core::append_unsigned(&text, index) &&
                core::append_byte(&text, '\n');
    }
    built = built && core::append(&text, core::text("    return total\n}\n")) && core::append_byte(&text, '\0');
    PYCO_SCRIPT_REQUIRE(context, built);
    const program_file_t files[] = {{"main.pyco", text.bytes.data}};
    compiled_program_t compiled = {};
    compile_program(context->allocator, context->allocator, files, 1, nullptr, &compiled);
    PYCO_SCRIPT_CHECK(context, lists_as(context, &compiled, "W0203 main.pyco:1 `f`\n", "a long body") && compiled.model.status == semantic::status_t::compiled);
    destroy_program(&compiled);
    core::destroy(&text);
}

void flow_follows_04s_and_05s_rules(test::context_t *context)
{
    // One answer per statement, by 04's and 05's structural rules alone (05 R4): a function with results whose body can
    // reach its end is E0501 at its `}`, and a block's first statement that can never run is W0401, once per block and
    // never inside code that can't run already, which is still checked. Only the literal `true` makes an endless loop;
    // a constant's value never decides anything.
    const program_case_t PROGRAMS[] = {
        _one("an empty body with a result", "main :: function() int {\n}\n", "E0501 main.pyco:2 `}`\n"),
        _one("an if without an else", "main :: function() int {\n    ready := true\n    if ready {\n        return 1\n    }\n}\n", "E0501 main.pyco:6 `}`\n"),
        _one("every branch returns", "main :: function() int {\n    ready := true\n    if ready {\n        return 1\n    } else {\n        return 2\n    }\n}\n", ""),
        _one("an else if without an else", "main :: function() int {\n    count := 1\n    if count > 0 {\n        return 1\n    } else if count < 0 {\n        return -1\n    }\n}\n", "E0501 main.pyco:8 `}`\n"),
        _one("only the else returns", "main :: function() int {\n    ready := true\n    if ready {\n        ready = false\n    } else {\n        return 2\n    }\n}\n", "E0501 main.pyco:8 `}`\n"),
        _one("an endless loop", "main :: function() int {\n    count := 0\n    while {\n        if count > 3 {\n            return count\n        }\n        count++\n    }\n}\n", ""),
        _one("an endless `while true`", "main :: function() int {\n    count := 0\n    while true {\n        if count > 3 {\n            return count\n        }\n        count++\n    }\n}\n", ""),
        _one("a parenthesized `true`", "main :: function() int {\n    count := 0\n    while (true) {\n        if count > 3 {\n            return count\n        }\n        count++\n    }\n}\n", ""),
        _one("a constant holding `true`", "ALWAYS :: true\n\nmain :: function() int {\n    while ALWAYS {\n        return 1\n    }\n}\n", "E0501 main.pyco:7 `}`\n"),
        _one("a `break` leaves it", "main :: function() int {\n    while true {\n        break\n    }\n}\n", "E0501 main.pyco:5 `}`\n"),
        _one("a `continue` leaves nothing", "main :: function() int {\n    count := 0\n    while true {\n        count++\n        if count > 3 {\n            return count\n        }\n        continue\n    }\n}\n", ""),
        _one("an inner loop's `break`", "main :: function() int {\n    while true {\n        while true {\n            break\n        }\n    }\n}\n", ""),
        _one("a labelled `break` of it", "main :: function() int {\n    outer: while true {\n        while true {\n            break outer\n        }\n    }\n}\n", "E0501 main.pyco:7 `}`\n"),
        _one("a `for` whose range may be empty", "main :: function() int {\n    for index in 0 ..< 3 {\n        return index\n    }\n}\n", "E0501 main.pyco:5 `}`\n"),
        _one("a deferred block ends nothing", "main :: function() int {\n    defer {\n        return 1\n    }\n}\n", "E0416 main.pyco:3 `return`\nE0501 main.pyco:5 `}`\n"),
        _one("a `break` in error leaves nothing", "main :: function() int {\n    while true {\n        defer {\n            break\n        }\n    }\n}\n", "E0416 main.pyco:4 `break`\n"),
        _one("a result in error", "main :: function() missing {\n}\n", "E0315 main.pyco:1 `missing`\n"),
        _one("one of several results in error", "main :: function() (int, missing) {\n}\n", "E0315 main.pyco:1 `missing`\n"),
        _one("a statement the parser could not read", "main :: function() int {\n    )\n}\n", "E0121 main.pyco:2 `)`\n"),
        // A declaration whose value the parser could not read keeps its names, declared in error (07-1's audit): one
        // mistake, one report, whether the names are used later or not.
        _one("a name kept from a value that could not be read", "main :: function() int {\n    first := 1 * )\n    return first\n}\n", "E0121 main.pyco:2 `)`\n"),
        _one("names kept from a value that could not be read", "main :: function() int {\n    first, second := 1 * )\n    return first + second\n}\n", "E0121 main.pyco:2 `)`\n"),
        _one("a name kept and never used", "main :: function() {\n    first := 1 * )\n}\n", "E0121 main.pyco:2 `)`\n"),
        _one("a guard of two values keeps its name", "main :: function() int {\n    value := 1, 2 else {\n        return 0\n    }\n    return value\n}\n", "E0121 main.pyco:2 `else`\n"),
        _one("a `match` may end it", "main :: function() int {\n    value := 1\n    match value {\n        _ => return 1\n    }\n}\n", ""),
        // W0401.
        _one("code after a `return`", "main :: function() int {\n    return 1\n    assert(true)\n}\n", "W0401 main.pyco:3 `assert(true)`\n"),
        _one("once per block", "main :: function() int {\n    return 1\n    assert(true)\n    assert(false)\n}\n", "W0401 main.pyco:3 `assert(true)`\n"),
        _one("nothing more inside it", "main :: function() int {\n    return 1\n    if true {\n        return 2\n        assert(false)\n    }\n}\n", "W0401 main.pyco:3 `if true {\n        return 2\n        assert(false)\n    }`\n"),
        _one("after a `continue`", "main :: function() int {\n    for _index in 0 ..< 3 {\n        continue\n        assert(true)\n    }\n    return 1\n}\n", "W0401 main.pyco:4 `assert(true)`\n"),
        _one("after an `if` whose branches end", "main :: function() int {\n    ready := true\n    if ready {\n        return 1\n    } else {\n        return 2\n    }\n    assert(true)\n}\n", "W0401 main.pyco:8 `assert(true)`\n"),
        _one("after an endless loop", "main :: function() {\n    while true {\n    }\n    assert(true)\n}\n", "W0401 main.pyco:4 `assert(true)`\n"),
        _one("`if false` makes nothing unreachable", "main :: function() int {\n    if false {\n        return 1\n    }\n    return 2\n}\n", ""),
        _one("unreachable code still checked", "main :: function() int {\n    return 1\n    assert(missing)\n}\n", "E0202 main.pyco:3 `missing`\n"),
        _one("two blocks, each with code that can't run", "main :: function() {\n    for _index in 0 ..< 2 {\n        continue\n        assert(true)\n    }\n    for _other in 0 ..< 2 {\n        continue\n        assert(false)\n    }\n}\n", "W0401 main.pyco:4 `assert(true)`\nW0401 main.pyco:8 `assert(false)`\n"),
        _one("a deferred block's own flow", "main :: function() {\n    defer {\n        for _index in 0 ..< 2 {\n            continue\n            assert(true)\n        }\n    }\n}\n", "W0401 main.pyco:5 `assert(true)`\n"),
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), "main", __FILE__, __LINE__);
}

void warnings_follow_02_04_05_17(test::context_t *context)
{
    // Each warning a body or a module's definitions can have, at its name (02, 04, 05, 05 R5): a local never used
    // (W0201) or only written (W0202), by `=`, `op=` or `++` alike; a parameter never read (W0501), but a `&mutable`
    // one only assigned; a label no jump names (W0402); and a private definition nothing reaches from the entry point
    // or an export (W0203), so one only itself or an unused one uses is unused. A name starting with `_` is exempt. A
    // module with an error, or a compilation that ended `unsupported`, reports none.
    const program_case_t PROGRAMS[] = {
        _one("a local never used", "main :: function() int {\n    unused := 5\n    _kept := 6\n    return 1\n}\n", "W0201 main.pyco:2 `unused`\n"),
        _one("a local constant never used", "main :: function() int {\n    TILE :: 16\n    return 1\n}\n", "W0201 main.pyco:2 `TILE`\n"),
        _one("a loop variable never used", "main :: function() int {\n    total := 0\n    for index in 0 ..< 3 {\n        total += 1\n    }\n    return total\n}\n", "W0201 main.pyco:3 `index`\n"),
        _one("assigned, never read", "main :: function() int {\n    score := 0\n    score = 10\n    return 1\n}\n", "W0202 main.pyco:2 `score`\n"),
        _one("only ever incremented", "main :: function() int {\n    count := 0\n    count++\n    return 1\n}\n", "W0202 main.pyco:2 `count`\n"),
        _one("only ever compounded", "main :: function() int {\n    total := 0\n    total += 5\n    return 1\n}\n", "W0202 main.pyco:2 `total`\n"),
        _one("read after a write", "main :: function() int {\n    total := 0\n    total = total + 1\n    return total\n}\n", ""),
        _one("passed as `&mutable`", "reset :: function(&mutable value int) {\n    value = 0\n}\n\nmain :: function() int {\n    count := 5\n    reset(&mutable count)\n    return 1\n}\n", ""),
        _one("a parameter never read", "ignore :: function(value int) int {\n    return 0\n}\n\nmain :: function() int {\n    return ignore(3)\n}\n", "W0501 main.pyco:1 `value`\n"),
        _one("a `&` parameter never read", "peek :: function(&value int) int {\n    return 0\n}\n\nmain :: function() int {\n    count := 1\n    return peek(count)\n}\n", "W0501 main.pyco:1 `value`\n"),
        _one("a `&mutable` parameter only assigned", "reset :: function(&mutable value int) {\n    value = 0\n}\n\nmain :: function() int {\n    count := 5\n    reset(&mutable count)\n    return count\n}\n", ""),
        _one("a parameter starting with `_`", "update :: function(delta int, _frame int) int {\n    return delta * 2\n}\n\nmain :: function() int {\n    return update(1, 7)\n}\n", ""),
        _one("a label never named", "main :: function() int {\n    total := 0\n    outer: for value in 0 ..< 3 {\n        total += value\n    }\n    return total\n}\n", "W0402 main.pyco:3 `outer`\n"),
        _one("a label starting with `_`", "main :: function() int {\n    total := 0\n    _outer: for value in 0 ..< 3 {\n        total += value\n    }\n    return total\n}\n", ""),
        _one("private definitions nothing uses", "LIMIT :: 10\n_SPARE :: 3\n\nhelper :: function() int {\n    return 2\n}\n\nmain :: function() int {\n    return 1\n}\n", "W0203 main.pyco:1 `LIMIT`\nW0203 main.pyco:4 `helper`\n"),
        _one("used only by an unused one", "LIMIT :: 2\n\nhelper :: function() int {\n    return LIMIT\n}\n\nmain :: function() int {\n    return 1\n}\n", "W0203 main.pyco:1 `LIMIT`\nW0203 main.pyco:3 `helper`\n"),
        _one("a function only it calls", "count_down :: function(n int) int {\n    return if n == 0 then 0 else count_down(n - 1)\n}\n\nmain :: function() int {\n    return 1\n}\n", "W0203 main.pyco:1 `count_down`\n"),
        _one("two that call each other",
             "is_even :: function(n int) bool {\n    return if n == 0 then true else is_odd(n - 1)\n}\n\nis_odd :: function(n int) bool {\n    return if n == 0 then false else is_even(n - 1)\n}\n\nmain :: function() int {\n    return 1\n}\n",
             "W0203 main.pyco:1 `is_even`\nW0203 main.pyco:5 `is_odd`\n"),
        _one("reached from the entry point", "LIMIT :: 2\n\nhelper :: function() int {\n    return LIMIT\n}\n\nmain :: function() int {\n    return helper()\n}\n", ""),
        _one("a constant through a constant", "BASE :: 2\nLIMIT :: BASE * 3\n\nmain :: function() int {\n    return LIMIT\n}\n", ""),
        _one("used by an exported one", "helper :: function() int {\n    return 2\n}\n\nexport api :: function() int {\n    return helper()\n}\n\nmain :: function() int {\n    return 1\n}\n", ""),
        _one("a constant only an unused constant uses", "BASE :: 2\nLIMIT :: BASE * 3\n\nmain :: function() int {\n    return 1\n}\n", "W0203 main.pyco:1 `BASE`\nW0203 main.pyco:2 `LIMIT`\n"),
        _one("an exported one", "export helper :: function() int {\n    return 2\n}\n\nmain :: function() int {\n    return 1\n}\n", ""),
        _one("none in an unsupported compilation", "main :: function() int {\n    unused := 5\n    step := async[int]{}\n    return 1\n}\n", ""),
        _one("none in a module with an error", "main :: function() int {\n    unused := 5\n    return missing\n}\n", "E0202 main.pyco:3 `missing`\n"),
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), "main", __FILE__, __LINE__);
}

void renames_reach_every_use(test::context_t *context)
{
    // E0206's and E0207's rename (02 "Names", 05 R11): the declaration and every use, reported once every body is
    // checked. Machine when the new name is free, which a local, a parameter, a label, a constant and a function show;
    // manual when it could collide, with a local, the universe or a keyword, or when the compilation ended
    // `unsupported`, where a use may stand unseen. A name no rename puts in its case gets none.
    struct rename_t
    {
        const char *text;
        code_t code;
        const char *fixed;
    };
    const rename_t RENAMES[] = {
        {"main :: function() int {\n    playerHealth := 100\n    return playerHealth\n}\n", code_t::e0207, "machine `rename it `player_health` at every use`\nmain :: function() int {\n    player_health := 100\n    return player_health\n}\n"},
        // A word ends at a digit as at a lower-case letter (003-05-2's AL4).
        {"main :: function() int {\n    value2Count := 1\n    return value2Count\n}\n", code_t::e0207, "machine `rename it `value2_count` at every use`\nmain :: function() int {\n    value2_count := 1\n    return value2_count\n}\n"},
        {"max_health :: 100\n\nmain :: function() int {\n    return max_health\n}\n", code_t::e0206, "machine `rename it `MAX_HEALTH` at every use`\nMAX_HEALTH :: 100\n\nmain :: function() int {\n    return MAX_HEALTH\n}\n"},
        {"maxHealth :: 100\n\nmain :: function() int {\n    return maxHealth + maxHealth\n}\n", code_t::e0206, "machine `rename it `MAX_HEALTH` at every use`\nMAX_HEALTH :: 100\n\nmain :: function() int {\n    return MAX_HEALTH + MAX_HEALTH\n}\n"},
        {"doubleIt :: function(value int) int {\n    return value * 2\n}\n\nmain :: function() int {\n    return doubleIt(2)\n}\n", code_t::e0207, "machine `rename it `double_it` at every use`\ndouble_it :: function(value int) int {\n    return value * 2\n}\n\nmain :: function() int {\n    return double_it(2)\n}\n"},
        {"HTTPServer :: function() int {\n    return 1\n}\n\nmain :: function() int {\n    return HTTPServer()\n}\n", code_t::e0207, "machine `rename it `http_server` at every use`\nhttp_server :: function() int {\n    return 1\n}\n\nmain :: function() int {\n    return http_server()\n}\n"},
        {"scaled :: function(Factor int) int {\n    return Factor * 2\n}\n\nmain :: function() int {\n    return scaled(2)\n}\n", code_t::e0207, "machine `rename it `factor` at every use`\nscaled :: function(factor int) int {\n    return factor * 2\n}\n\nmain :: function() int {\n    return scaled(2)\n}\n"},
        {"main :: function() int {\n    Outer: while true {\n        break Outer\n    }\n    return 1\n}\n", code_t::e0207, "machine `rename it `outer` at every use`\nmain :: function() int {\n    outer: while true {\n        break outer\n    }\n    return 1\n}\n"},
        {"main :: function() int {\n    player_health := 1\n    playerHealth := 2\n    return player_health + playerHealth\n}\n", code_t::e0207, "manual `rename it `player_health` at every use`\nmain :: function() int {\n    player_health := 1\n    player_health := 2\n    return player_health + player_health\n}\n"},
        {"Max :: function() int {\n    return 1\n}\n\nmain :: function() int {\n    return Max()\n}\n", code_t::e0207, "manual `rename it `max` at every use`\nmax :: function() int {\n    return 1\n}\n\nmain :: function() int {\n    return max()\n}\n"},
        {"For :: function() int {\n    return 1\n}\n\nmain :: function() int {\n    return For()\n}\n", code_t::e0207, "manual `rename it `for` at every use`\nfor :: function() int {\n    return 1\n}\n\nmain :: function() int {\n    return for()\n}\n"},
        {"main :: function() int {\n    playerHealth := 100\n    step := async[int]{}\n    return playerHealth\n}\n", code_t::e0207,
         "manual `rename it `player_health` at every use`\nmain :: function() int {\n    player_health := 100\n    step := async[int]{}\n    return player_health\n}\n"},
        {"_1st :: 5\n\nmain :: function() int {\n    return _1st\n}\n", code_t::e0206, ""},
    };
    uint32_t rows = 0;
    for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(RENAMES); index++)
    {
        const program_file_t files[] = {{"main.pyco", RENAMES[index].text}};
        compiled_program_t compiled = {};
        compile_program(context->allocator, context->allocator, files, 1, "main", &compiled);
        core::string_builder_t out = {.bytes = {.allocator = context->allocator}};
        bool right = compiled.checked && diagnostics::count(&compiled.diagnostics) == 1 && diagnostics::diagnostic(&compiled.diagnostics, 0).code == RENAMES[index].code && fixed_text(&compiled, 0, &out) &&
                     same_text(core::view(&out), RENAMES[index].fixed);
        if (!right)
        {
            printf("the fixes of `%s` are:\n%.*s", RENAMES[index].text, static_cast<int>(out.bytes.count), out.bytes.data);
            lists_as(context, &compiled, "", RENAMES[index].text);
            test::fail_at(context, __FILE__, __LINE__, RENAMES[index].text);
        }
        core::destroy(&out);
        destroy_program(&compiled);
        rows++;
    }
    PYCO_SCRIPT_CHECK_EQUAL(context, rows, PYCO_SCRIPT_COUNT_OF(RENAMES));
}

void no_fix_writes_a_name_with_an_invalid_byte(test::context_t *context)
{
    // AQ696: a name with a byte that isn't UTF-8 is spelled `\xFF` where the compiler writes it, and the source's own
    // bytes are no text, so a fix that would write either is left out and its diagnostic stands: the name of a case's
    // enum, a match's missing arm, a field's name and a declaration's type and value. Each beside the same program
    // with `z` for the byte, which has its fix, so a row whose fix is gone for another reason fails.
    struct fix_t
    {
        const char *name;
        const char *text; // `?` where the byte goes
        code_t code;
    };
    const fix_t FIXES[] = {
        {"a case's enum", "le?vel :: enum { low, high }\n\nmain :: function() int {\n    held := le?vel.high\n    held = .low\n    return 1\n}\n", code_t::e0702},
        {"a missing arm", "level :: enum { lo?w, high }\n\nmain :: function() int {\n    held := level.high\n    match held {\n        .high => return 2\n    }\n    return 1\n}\n", code_t::e0704},
        {"a field's name", "pair :: struct { lo?w int }\n\nmain :: function() int {\n    held := pair{3}\n    return 1\n}\n", code_t::e0606},
        {"a type", "lo?w :: struct { n int }\n\nmain :: function() int {\n    held: lo?w\n    return held.n\n}\n", code_t::e0205},
        {"a value moved", "main :: function() int {\n    lo?w := 1\n    held: int = lo?w\n    return held\n}\n", code_t::e0205},
    };
    core::string_builder_t text = {.bytes = {.allocator = context->allocator}};
    for (const fix_t &row : FIXES)
    {
        for (uint32_t pass = 0; pass < 2; pass++)
        {
            core::clear(&text.bytes);
            bool built = true;
            for (const char *at = row.text; *at != '\0'; at++)
            {
                built = built && core::append_byte(&text, *at != '?' ? *at : pass == 0 ? '\xFF' : 'z');
            }
            PYCO_SCRIPT_REQUIRE(context, built && core::append_byte(&text, '\0'));
            const program_file_t FILES[] = {{"main.pyco", text.bytes.data}};
            compiled_program_t compiled = {};
            compile_program(context->allocator, context->allocator, FILES, 1, "main", &compiled);
            uint32_t found = 0;
            uint32_t fixes = 0;
            for (uint32_t index = 0; compiled.checked && index < diagnostics::count(&compiled.diagnostics); index++)
            {
                const diagnostics::diagnostic_t &shown = diagnostics::diagnostic(&compiled.diagnostics, index);
                found += shown.code == row.code ? 1 : 0;
                fixes += shown.code == row.code ? shown.fixes.count : 0;
            }
            if (found != 1 || fixes != pass)
            {
                printf("%s, %s: %u of its code, %u fixes\n", row.name, pass == 0 ? "with the byte" : "without it", found, fixes);
                lists_as(context, &compiled, "", row.name);
                test::fail_at(context, __FILE__, __LINE__, row.name);
            }
            destroy_program(&compiled);
        }
    }
    core::destroy(&text.bytes);
    // Nor is the member of `this` a bare name matches suggested (06), as it is without the byte. Such a name's case is
    // not judged beside its E0101, one mistake once, so it has no rename to leave out.
    const program_case_t PROGRAMS[] = {
        _one("a rename", "main :: function() int {\n    Lo\xFFw := 1\n    return Lo\xFFw\n}\n", "E0101 main.pyco:2 `\xFF`\nE0101 main.pyco:3 `\xFF`\n"),
        _one("a suggestion", "counter :: struct { val\xFFue int }\n\ncounter.read :: function() int {\n    return val\xFFue\n}\n\nmain :: function() int {\n    return counter{}.read()\n}\n",
             "E0101 main.pyco:1 `\xFF`\nE0202 main.pyco:4 `val\xFFue`\nE0101 main.pyco:4 `\xFF`\n"),
        _one("a suggestion of a name that can be written", "counter :: struct { value int }\n\ncounter.read :: function() int {\n    return value\n}\n\nmain :: function() int {\n    return counter{}.read()\n}\n",
             "E0202 main.pyco:4 `value`\n  note did you mean `this.value`?\n"),
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), "main", __FILE__, __LINE__);
}

void scalar_default_values_are_constants(test::context_t *context)
{
    // `T{}` of a scalar type is its default value, `0`, `0.0` or `false`, a constant expression (06, 05's F3), so
    // E0205's fix `x := T{}` compiles in M3; with a value it is a literal of a type with no fields (E0606).
    const program_file_t files[] = {{"main.pyco", "ZERO :: int8{}\n\nmain :: function() int {\n    count := int{}\n    NOTHING :: float64{}\n    READY :: bool{}\n    if READY {\n        return 1\n    }\n    return count + int(NOTHING) + int(ZERO)\n}\n"}};
    compiled_program_t compiled = {};
    compile_program(context->allocator, context->allocator, files, 1, "main", &compiled);
    PYCO_SCRIPT_CHECK(context, lists_as(context, &compiled, "", "defaults") && compiled.model.status == semantic::status_t::compiled);
    PYCO_SCRIPT_CHECK(context, value_is(context, &compiled, "ZERO", "0") && _local_constant_is(context, &compiled, "NOTHING", "0.0") && _local_constant_is(context, &compiled, "READY", "false"));
    destroy_program(&compiled);
    const program_case_t PROGRAMS[] = {
        _one("E0205's fix, applied", "main :: function() int {\n    count := int{}\n    return count\n}\n", ""),
        _one("a field value", "main :: function() int {\n    count := int{1}\n    return 1\n}\n", "E0606 main.pyco:2 `1`\n"),
    };
    run_programs(context, PROGRAMS, PYCO_SCRIPT_COUNT_OF(PROGRAMS), "main", __FILE__, __LINE__);
    const program_file_t field[] = {{"main.pyco", PROGRAMS[1].files[0].text}};
    compile_program(context->allocator, context->allocator, field, 1, "main", &compiled);
    PYCO_SCRIPT_CHECK(context, compiled.model.status == semantic::status_t::failed);
    destroy_program(&compiled);
}

void an_operator_after_a_dropped_prefix_is_read_as_written(test::context_t *context)
{
    // AQ27: E0414 reads `--x` as `x`, so the token before `x` is `--`. The checker reads each operator as the parser
    // recorded it: a chain's, a shift's and a comparison's after such an operand, and a compound assignment's, of
    // constants the checker folds, each E0414 alone, with no assert (the checker fuzz's mutant, reduced), and a
    // constant the operator's own value: `1 << 2` is 4, `6 ^ 3` is 5, `1 < 2` is true.
    struct written_t
    {
        const char *text;
        const char *listing;
        const char *constant;
        const char *value;
    };
    static const written_t WRITTEN[] = {
        {"f :: function() {\n    assert((-(int16(52)) ^ --(int16(52))) == int16(0))\n}\n", "E0414 main.pyco:2 `--`\n", nullptr, nullptr},
        {"X :: 1 << --(2)\n", "E0414 main.pyco:1 `--`\n", "X", "4"},
        {"X :: 6 ^ --(3)\n", "E0414 main.pyco:1 `--`\n", "X", "5"},
        {"X :: 1 < --(2)\n", "E0414 main.pyco:1 `--`\n", "X", "true"},
        {"f :: function() int {\n    x := 3\n    x <<= --(1)\n    return x\n}\n", "E0414 main.pyco:3 `--`\n", nullptr, nullptr},
    };
    for (const written_t &row : WRITTEN)
    {
        const program_file_t files[] = {{"main.pyco", row.text}};
        compiled_program_t compiled = {};
        compile_program(context->allocator, context->allocator, files, 1, nullptr, &compiled);
        PYCO_SCRIPT_CHECK(context, lists_as(context, &compiled, row.listing, row.text));
        PYCO_SCRIPT_CHECK(context, row.constant == nullptr || value_is(context, &compiled, row.constant, row.value));
        destroy_program(&compiled);
    }
}
