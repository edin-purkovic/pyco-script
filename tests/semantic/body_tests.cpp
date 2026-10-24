// tests/semantic/body_tests.cpp - function bodies (pyco/src/semantic/bodies.cpp, plans/003 05), listed in
// run_tests.cpp's table: blocks and scopes, locals and local constants, assignment, every statement of 04, calls with
// D15's checks, and the constructs beyond M3's subset in bodies, each diagnostic at its place and with its fix, held to
// docs/language 02, 04 and 05 and to 05's rulings.

#include "programs.h"

#include <stdio.h>

using namespace pyco;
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

void bodies_report_each_statements_mistakes(test::context_t *context)
{
    // 02's, 04's and 05's errors in a body, each at its place (05 R2): declarations and their counts, `_`, typed
    // declarations, misplaced definitions, assignment and its targets, compound assignment, `++`, expression
    // statements, conditions, loops and labels, `defer`, `return`, and the ternary's arms.
    const program_case_t PROGRAMS[] = {
        _one("a local", "f :: function() int {\n    count := 1\n    return count\n}\n", ""),
        _one("more values", "f :: function() int {\n    first, second := 1, 2, 3\n    return first + second\n}\n", "E0420 main.pyco:2 `1, 2, 3`\n"),
        _one("one value for two", "f :: function() int {\n    first, second := 1\n    return first\n}\n", "E0420 main.pyco:2 `1`\n"),
        _one("three names for two results", CALLEES "f :: function() int {\n    low, middle, high := pair()\n    return low\n}\n", "E0515 main.pyco:13 `low, middle, high`\n"),
        _one("one name for two results", CALLEES "f :: function() int {\n    both := pair()\n    return both\n}\n", "E0514 main.pyco:13 `pair()`\n"),
        _one("a name for none", CALLEES "f :: function() int {\n    nothing := reset()\n    return 1\n}\n", "E0514 main.pyco:13 `reset()`\n"),
        _one("two results as an argument", CALLEES "f :: function() int {\n    return square(pair())\n}\n", "E0514 main.pyco:13 `pair()`\n"),
        _one("none discarded", CALLEES "f :: function() {\n    _ = reset()\n}\n", "E0514 main.pyco:13 `reset()`\n"),
        _one("two results discarded", CALLEES "f :: function() {\n    _ = pair()\n    _ = square(2)\n    _ = 5\n}\n", ""),
        _one("destructured", CALLEES "f :: function() int {\n    low, _ := pair()\n    return low\n}\n", ""),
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
        _one("a `&mutable` parameter", "f :: function(&mutable value int) {\n    value = 0\n    value += 1\n    value++\n}\n", ""),
        _one("a loop variable", "f :: function() {\n    for index in 0 ..< 3 {\n        index += 2\n    }\n}\n", "E0408 main.pyco:3 `index`\n"),
        _one("a call", CALLEES "f :: function() {\n    square(2) = 2\n}\n", "E0413 main.pyco:13 `square(2)`\n"),
        _one("a function", CALLEES "f :: function() {\n    reset = 1\n}\n", "E0413 main.pyco:13 `reset`\n"),
        _one("parenthesized", "f :: function() {\n    count := 1\n    (count) = 2\n}\n", "E0413 main.pyco:3 `(count)`\n"),
        _one("an undeclared target", "f :: function() {\n    total = 5\n}\n", "E0202 main.pyco:2 `total`\n  note `:=` declares a new local\n"),
        _one("another type", "f :: function() {\n    count := 1\n    count = true\n}\n", "E0316 main.pyco:3 `true`\n"),
        _one("a constant too large", "f :: function() {\n    small := uint8(1)\n    small = 300\n}\n", "E0304 main.pyco:3 `300`\n"),
        _one("a swap", "f :: function() int {\n    first := 1\n    second := 2\n    first, second = second, first\n    return first\n}\n", ""),
        _one("three values for two", "f :: function() {\n    first := 1\n    second := 2\n    first, second = 1, 2, 3\n}\n", "E0420 main.pyco:4 `1, 2, 3`\n"),
        _one("results assigned", CALLEES "f :: function() {\n    low := 0\n    high := 0\n    low, high = pair()\n}\n", ""),
        _one("a result of another type", CALLEES "f :: function() {\n    low := 0.5\n    high := 0\n    low, high = pair()\n}\n", "E0316 main.pyco:15 `pair()`\n"),
        // Compound assignment and `++` take the operator's rules (04).
        _one("a float into an int", "f :: function() {\n    count := 1\n    count += 0.5\n}\n", "E0305 main.pyco:3 `0.5`\n"),
        _one("two types", "f :: function() {\n    count := 1\n    ratio := 0.5\n    count += ratio\n}\n",
             "E0301 main.pyco:4 `count += ratio`\n  label main.pyco:4 `count` this is `int`\n  label main.pyco:4 `ratio` this is `float`\n"),
        _one("a bool", "f :: function() {\n    ready := true\n    ready += 1\n}\n", "E0302 main.pyco:3 `ready += 1`\n"),
        _one("a zero divisor", "f :: function() {\n    count := 1\n    count /= 0\n}\n", "E0306 main.pyco:3 `0`\n"),
        _one("a shift by another type", "f :: function() {\n    bits := 1\n    count := uint8(2)\n    bits <<= count\n}\n", ""),
        _one("a bool incremented", "f :: function() {\n    ready := true\n    ready++\n}\n", "E0302 main.pyco:3 `ready++`\n"),
        _one("`_` compounded", "f :: function() {\n    _ += 1\n    _++\n}\n", "E0404 main.pyco:2 `_`\nE0404 main.pyco:3 `_`\n"),
        // Expression statements (04).
        _one("a comparison", "f :: function() {\n    count := 1\n    count == 2\n}\n", "E0402 main.pyco:3 `count == 2`\n  note `==` compares, and `=` assigns\n"),
        _one("a conversion", "f :: function() {\n    count := 1\n    int64(count)\n}\n", "E0402 main.pyco:3 `int64(count)`\n"),
        _one("a value dropped", CALLEES "f :: function() {\n    square(2)\n}\n", "E0403 main.pyco:13 `square(2)`\n"),
        _one("a built-in's value dropped", "f :: function() {\n    count := 1\n    abs(count)\n    saturating_convert[uint8](count)\n}\n", "E0403 main.pyco:3 `abs(count)`\nE0403 main.pyco:4 `saturating_convert[uint8](count)`\n"),
        _one("results dropped", CALLEES "f :: function() {\n    pair()\n}\n", "E0403 main.pyco:13 `pair()`\n"),
        _one("calls that return nothing", CALLEES "f :: function() {\n    reset()\n    assert(true)\n}\n", ""),
        // Conditions (04).
        _one("an assertion's condition", "f :: function() {\n    count := 1\n    assert(count)\n}\n", "E0401 main.pyco:3 `count`\n"),
        _one("an assertion's arguments", "f :: function() {\n    assert()\n}\n", "E0505 main.pyco:2 `assert()`\n"),
        _one("an `if`'s", "f :: function() {\n    count := 1\n    if count {\n    } else if count > 0 {\n    }\n}\n", "E0401 main.pyco:3 `count`\n"),
        _one("a `while`'s", "f :: function() {\n    count := 1\n    while count {\n    }\n    while {\n        break\n    }\n}\n", "E0401 main.pyco:3 `count`\n"),
        // Ranges (04 "for").
        _one("floats", "f :: function() {\n    for step in 0.0 ..< 1.0 {\n    }\n}\n", "E0409 main.pyco:2 `0.0 ..< 1.0`\n"),
        _one("two integer types", "f :: function() {\n    for step in int8(0) ..< int16(3) {\n    }\n}\n",
             "E0301 main.pyco:2 `int8(0) ..< int16(3)`\n  label main.pyco:2 `int8(0)` this is `int8`\n  label main.pyco:2 `int16(3)` this is `int16`\n"),
        _one("an untyped bound adapting", "f :: function() int8 {\n    total := int8(0)\n    for step in 0 ..= int8(3) {\n        total += step\n    }\n    return total\n}\n", ""),
        _one("an untyped bound too large", "f :: function() {\n    for step in 0 ..= int8(300) {\n    }\n}\n", "E0304 main.pyco:2 `int8(300)`\n"),
        // Jumps and labels (04).
        _one("`break` outside a loop", "f :: function() {\n    break\n}\n", "E0405 main.pyco:2 `break`\n"),
        _one("`continue` outside a loop", "f :: function() {\n    continue\n}\n", "E0405 main.pyco:2 `continue`\n"),
        _one("a label no loop has", "f :: function() {\n    while true {\n        break outer\n    }\n}\n", "E0406 main.pyco:3 `outer`\n"),
        _one("a label an enclosing loop has", "f :: function() {\n    grid: while true {\n        grid: while true {\n            break grid\n        }\n    }\n}\n", "E0407 main.pyco:3 `grid`\n"),
        _one("sibling loops' labels", "f :: function() {\n    grid: while true {\n        break grid\n    }\n    grid: while true {\n        continue grid\n    }\n}\n", ""),
        _one("a label's case", "f :: function() {\n    Outer: while true {\n        break Outer\n    }\n}\n", "E0207 main.pyco:2 `Outer`\n"),
        _one("a label beside a local", "f :: function() int {\n    outer := 1\n    outer: while true {\n        break outer\n    }\n    return outer\n}\n", ""),
        // `defer` (04).
        _one("a return in a deferred block", "f :: function() int {\n    defer {\n        return 1\n    }\n    return 0\n}\n", "E0416 main.pyco:3 `return`\n"),
        _one("a break out of one", "f :: function() {\n    while true {\n        defer {\n            break\n        }\n    }\n}\n", "E0416 main.pyco:4 `break`\n"),
        _one("a labelled break out of one", "f :: function() {\n    outer: while true {\n        defer {\n            while true {\n                break outer\n            }\n        }\n    }\n}\n", "E0416 main.pyco:5 `break`\n"),
        _one("a loop inside one", "f :: function() {\n    defer {\n        while true {\n            break\n        }\n    }\n}\n", ""),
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
        _one("forwarded", CALLEES "f :: function() (int, int) {\n    return pair()\n}\n", ""),
        _one("forwarded from another count", CALLEES "f :: function() (int, int, int) {\n    return pair()\n}\n", "E0504 main.pyco:13 `return pair()`\n"),
        _one("forwarded from other types", CALLEES "f :: function() (int, float) {\n    return pair()\n}\n", "E0316 main.pyco:13 `pair()`\n"),
        _one("a value of another type", "f :: function() int {\n    return true\n}\n", "E0316 main.pyco:2 `true`\n"),
        _one("a float for an int", "f :: function() int {\n    return 2.5\n}\n", "E0305 main.pyco:2 `2.5`\n"),
        _one("two results for one", CALLEES "f :: function() int {\n    return pair()\n}\n", "E0514 main.pyco:13 `pair()`\n"),
        _one("values taking the results' types", "f :: function() (uint8, float64) {\n    return 200, 0.1\n}\n", ""),
        // The ternary's arms (04).
        _one("arms of two types", "f :: function() {\n    ready := true\n    count := 1\n    ratio := 0.5\n    value := if ready then count else ratio\n}\n", "E0418 main.pyco:5 `ratio`\n"),
        _one("an arm that returns nothing", CALLEES "f :: function() {\n    ready := true\n    value := if ready then reset() else 1\n}\n", "E0419 main.pyco:14 `reset()`\n"),
        _one("untyped arms taking their place's type", "f :: function() uint8 {\n    ready := true\n    small := uint8(1)\n    small = if ready then 1 else 2\n    return if ready then 3 else small\n}\n", ""),
        _one("untyped arms at their default", "f :: function() float {\n    ready := true\n    ratio := if ready then 1 else 2.5\n    return ratio\n}\n", ""),
        _one("an arm too large for its place", "f :: function() {\n    ready := true\n    small := uint8(1)\n    small = if ready then 300 else 2\n}\n", "E0304 main.pyco:4 `300`\n"),
    };
    run_programs(context, PROGRAMS, PYCO_COUNT_OF(PROGRAMS), nullptr, __FILE__, __LINE__);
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
        _one("sibling blocks", "f :: function() int {\n    total := 0\n    if total == 0 {\n        step := 5\n        total += step\n    }\n    if total > 0 {\n        step := 1\n        total -= step\n    }\n    step := 10\n    return total + step\n}\n", ""),
        _one("a loop variable's scope", "f :: function() int {\n    for index in 0 ..< 3 {\n    }\n    index := 1\n    return index\n}\n", ""),
        _one("a deferred block's scope", "f :: function() int {\n    defer {\n        step := 1\n    }\n    step := 2\n    return step\n}\n", ""),
        // Order (02 "Blocks and scopes").
        _one("used before", "f :: function() int {\n    doubled := base * 2\n    base := 21\n    return doubled + base\n}\n", "E0203 main.pyco:2 `base`\n  label main.pyco:3 `base` declared here\n"),
        _one("in its own initializer", "f :: function() int {\n    count := count + 1\n    return count\n}\n", "E0203 main.pyco:2 `count`\n  label main.pyco:2 `count` declared here\n"),
        _one("a local constant in its own", "f :: function() int {\n    LIMIT :: LIMIT + 1\n    return LIMIT\n}\n", "E0203 main.pyco:2 `LIMIT`\n  label main.pyco:2 `LIMIT` declared here\n"),
        _one("in an enclosing block, further down", "f :: function() int {\n    if true {\n        total = 1\n    }\n    total := 0\n    return total\n}\n", "E0203 main.pyco:3 `total`\n  label main.pyco:5 `total` declared here\n"),
        _one("in a block that has ended", "f :: function() int {\n    {\n        inner := 1\n    }\n    return inner\n}\n", "E0202 main.pyco:5 `inner`\n"),
        _one("once per name of a body", "f :: function() int {\n    return missing + missing\n}\n\ng :: function() int {\n    return missing\n}\n", "E0202 main.pyco:2 `missing`\nE0202 main.pyco:6 `missing`\n"),
        _one("a misplaced function's own scope", "f :: function() {\n    helper :: function(count int) int {\n        return count\n    }\n    count := 1\n}\n", "E0212 main.pyco:2 `helper`\n"),
        // Local constants (02): constant expressions, through 04's checker.
        _one("a local in one", "f :: function() int {\n    base := 4\n    LIMIT :: base * 2\n    return LIMIT\n}\n", "E0209 main.pyco:3 `base`\n"),
        _one("a parameter in one", "f :: function(count int) int {\n    LIMIT :: count\n    return LIMIT\n}\n", "E0209 main.pyco:2 `count`\n"),
        _one("its type written", "f :: function() int64 {\n    LIMIT :: int64 = 5\n    return LIMIT\n}\n", "E0211 main.pyco:2 `int64 = 5`\n"),
        {.name = "an import's constant in one", .files = {{"main.pyco", "import shapes\nimport shapes { SIDE }\n\nf :: function() int {\n    AREA :: SIDE * shapes.SIDE\n    return AREA\n}\n"}, {"shapes.pyco", "export SIDE :: 3\n"}}, .count = 2, .listing = ""},
        _one("its case", "f :: function() int {\n    tile :: 16\n    return tile\n}\n", "E0206 main.pyco:2 `tile`\n"),
        _one("an alias in a body", "f :: function() {\n    small :: uint8\n}\n", "E0212 main.pyco:2 `small`\n"),
        _one("names' case and `__`", "f :: function() {\n    playerHealth := 100\n    player__health := 100\n}\n", "E0207 main.pyco:2 `playerHealth`\nE0208 main.pyco:3 `player__health`\n"),
    };
    run_programs(context, PROGRAMS, PYCO_COUNT_OF(PROGRAMS), nullptr, __FILE__, __LINE__);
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
        _one("an untyped argument taking its parameter's type", "small :: function(value uint8, ratio float64) {\n}\n\nf :: function() {\n    small(200, 0.1)\n}\n", ""),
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
        _one("a `&mutable` parameter passed on", MODES "f :: function(&mutable value int) {\n    reset(&mutable value)\n}\n", ""),
        _one("a variable of another type", MODES "f :: function() {\n    ratio := 0.5\n    reset(&mutable ratio)\n}\n", "E0506 main.pyco:25 `ratio`\n  label main.pyco:1 `value` this parameter takes `int`\n"),
        _one("one variable twice", MODES "f :: function() {\n    count := 5\n    swap(&mutable count, &mutable count)\n}\n", "E0511 main.pyco:25 `count`\n  label main.pyco:25 `count` passed here too\n"),
        _one("and to a `&` parameter", MODES "f :: function() {\n    count := 5\n    peek(&mutable count, count)\n}\n", "E0511 main.pyco:25 `count`\n  label main.pyco:25 `count` passed here too\n"),
        _one("and by value", MODES "f :: function() {\n    count := 5\n    update(&mutable count, count)\n}\n", ""),
        _one("to two `&` parameters", MODES "f :: function() int {\n    count := 5\n    return look(count, count)\n}\n", ""),
        _one("in two calls", MODES "f :: function() {\n    count := 5\n    reset(&mutable count)\n    reset(&mutable count)\n}\n", ""),
        _one("in a call inside the call", MODES "bump :: function(&mutable value int) int {\n    value += 1\n    return value\n}\n\nf :: function() {\n    count := 5\n    update(&mutable count, bump(&mutable count))\n}\n", ""),
        _one("recursion", "fibonacci :: function(n int) int {\n    if n < 2 {\n        return n\n    }\n    return fibonacci(n - 1) + fibonacci(n - 2)\n}\n\n"
                          "is_even :: function(n int) bool {\n    return if n == 0 then true else is_odd(n - 1)\n}\n\nis_odd :: function(n int) bool {\n    return if n == 0 then false else is_even(n - 1)\n}\n",
             ""),
        {.name = "through imports", .files = {{"main.pyco", "import shapes\nimport shapes { area }\n\nf :: function() int {\n    return shapes.area(2, 3) + area(1, 1)\n}\n"}, {"shapes.pyco", "export area :: function(width int, height int) int {\n    return width * height\n}\n"}}, .count = 2, .listing = ""},
        {.name = "an import's count", .files = {{"main.pyco", "import shapes\n\nf :: function() int {\n    return shapes.area(2)\n}\n"}, {"shapes.pyco", "export area :: function(width int, height int) int {\n    return width * height\n}\n"}}, .count = 2, .listing = "E0505 main.pyco:4 `shapes.area(2)`\n  label shapes.pyco:1 `area` defined here\n"},
        {.name = "a private name through its module", .files = {{"main.pyco", "import shapes\n\nf :: function() int {\n    return shapes.scale(3)\n}\n"}, {"shapes.pyco", "scale :: function(value int) int {\n    return value * 2\n}\n"}}, .count = 2, .listing = "E1713 main.pyco:4 `shapes.scale`\n  note `scale` exists but is not exported\n"},
        {.name = "a module as a value", .files = {{"main.pyco", "import shapes\n\nf :: function() int {\n    return shapes\n}\n"}, {"shapes.pyco", "export SIDE :: 1\n"}}, .count = 2, .listing = "E1715 main.pyco:4 `shapes`\n  note a module is reached through its exports, as `shapes.name`\n"},
    };
#undef MODES
    run_programs(context, PROGRAMS, PYCO_COUNT_OF(PROGRAMS), nullptr, __FILE__, __LINE__);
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
        {"twice :: function(value int) int {\n    return value * 2\n}\n\nf :: function() int {\n    count := 1\n    return twice(&mutable count)\n}\n", code_t::e0509, "machine `remove it: the parameter takes a value`\ntwice :: function(value int) int {\n    return value * 2\n}\n\nf :: function() int {\n    count := 1\n    return twice(count)\n}\n"},
    };
    uint32_t rows = 0;
    for (uint32_t index = 0; index < PYCO_COUNT_OF(FIXES); index++)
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
    PYCO_CHECK_EQUAL(context, rows, PYCO_COUNT_OF(FIXES));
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
        {"f :: function() {\n    name := \"ana\"\n    count := name + 1\n}\n", "strings", ""},
        {"f :: function() {\n    ready := true\n    assert(ready, \"ready\")\n}\n", "strings", ""},
        {"f :: function() {\n    items := []int{1, missing}\n}\n", "arrays", "E0202 main.pyco:2 `missing`\n"},
        {"f :: function() {\n    nothing := ?int{}\n}\n", "optionals", ""},
        {"f :: function() {\n    for value in 0 ..< 10 by 2 {\n    }\n}\n", "range_steps", ""},
        {"f :: function() {\n    for &value in 0 ..< 10 {\n    }\n}\n", "arrays", ""},
        {"f :: function() {\n    for index, value in 0 ..< 10 {\n    }\n}\n", "arrays", ""},
        {"find :: function() int {\n    return 1\n}\n\nf :: function() int {\n    if value := find() {\n        return value\n    }\n    return 0\n}\n", "optionals", ""},
        {"square :: function(value int) int {\n    return value * value\n}\n\nf :: function() {\n    step := square\n}\n", "function_values", ""},
        {"square :: function(value int) int {\n    return value * value\n}\n\nf :: function() int {\n    return square[int](2)\n}\n", "generics", ""},
        {"f :: function() {\n    point :: struct { x int }\n    spot := point\n}\n", "structs", "E0212 main.pyco:2 `point`\n"},
        {"f :: function() int {\n    count := 1\n    return count.size\n}\n", "structs", ""},
        {"f :: function() int {\n    count := 1\n    return count.size(missing)\n}\n", "methods", "E0202 main.pyco:3 `missing`\n"},
        {"f :: function() int {\n    count := 1\n    return count[missing]\n}\n", "arrays", "E0202 main.pyco:3 `missing`\n"},
        // A type's form where a value goes is 06's E0607, M4's, and goes by its form's feature as where a type goes
        // (on 003-05-1's AK2), wherever the value stands.
        {"f :: function() {\n    items := []int\n}\n", "arrays", ""},
        {"f :: function() {\n    items := [3]int\n}\n", "arrays", ""},
        {"f :: function() {\n    table := [int: float]\n}\n", "maps", ""},
        {"f :: function() {\n    nothing := ?int\n}\n", "optionals", ""},
        {"f :: function() {\n    step := function(int) int\n}\n", "function_values", ""},
        {"f :: function() {\n    total := uint64(1) + []int\n}\n", "arrays", ""},
        {"show :: function(value int) {\n}\n\nf :: function() {\n    show([]int)\n}\n", "arrays", ""},
        // The earliest construct, a body's before a later definition's.
        {"f :: function() {\n    name := \"ana\"\n}\n\npoint :: struct { x int }\n", "strings", ""},
    };
    uint32_t rows = 0;
    for (uint32_t index = 0; index < PYCO_COUNT_OF(CASES); index++)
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
    PYCO_CHECK_EQUAL(context, rows, PYCO_COUNT_OF(CASES));
}

void the_dump_shows_a_body(test::context_t *context)
{
    // K6 for bodies (05 R8): every local, local constant, label and loop variable a symbol, a parameter's mode on its
    // row, every expression's use type and value, a call's resolution and its result's type, and a labelled `break`'s
    // label.
    const program_file_t files[] = {{"main.pyco", "swap :: function(&mutable first int, &second int) {\n    first = second\n}\n\nmain :: function() int {\n    total := 0\n    LIMIT :: 2\n"
                                                  "    outer: for index in 0 ..< LIMIT {\n        total += index\n        if total > 3 {\n            break outer\n        }\n    }\n    swap(&mutable total, 1)\n    return total * 2\n}\n"}};
    compiled_program_t compiled = {};
    compile_program(context->allocator, context->allocator, files, PYCO_COUNT_OF(files), "main", &compiled);
    PYCO_REQUIRE(context, compiled.checked);
    core::string_builder_t out = {.bytes = {.allocator = context->allocator}};
    PYCO_REQUIRE(context, semantic::dump(&compiled.model, &compiled.program, &compiled.registry, &compiled.interner, &out));
    const char *expected = R"dump(symbols
  #54 function swap main.pyco 1:1-1:5 : function(&mutable int, &int) used 1
  #55 function main main.pyco 5:1-5:5 : function() int
  #56 parameter first main.pyco 1:27-1:32 : int by &mutable
  #57 parameter second main.pyco 1:39-1:45 : int by & used 1
  #58 local total main.pyco 6:5-6:10 : int used 3
  #59 local_constant LIMIT main.pyco 7:5-7:10 : untyped integer = 2 used 1
  #60 label outer main.pyco 8:5-8:11 used 1
  #61 loop_variable index main.pyco 8:16-8:21 : int used 1
module main
file main.pyco
(module 1:1-17:1
  (function 1:1-3:2
    (name swap 1:1-1:5 -> #54 swap)
    (parameters 1:17-1:50
      (parameter &mutable 1:18-1:36 -> #56 first
        (name first 1:27-1:32 -> #56 first)
        (name int 1:33-1:36 -> #2 int : int))
      (parameter & 1:38-1:49 -> #57 second
        (name second 1:39-1:45 -> #57 second)
        (name int 1:46-1:49 -> #2 int : int)))
    (block 1:51-3:2
      (assignment 2:5-2:19
        (targets 2:5-2:10
          (name first 2:5-2:10 -> #56 first : int))
        (expressions 2:13-2:19
          (name second 2:13-2:19 -> #57 second : int)))))
  (function 5:1-16:2
    (name main 5:1-5:5 -> #55 main)
    (parameters 5:17-5:19)
    (results 5:20-5:23
      (name int 5:20-5:23 -> #2 int : int))
    (block 5:24-16:2
      (declaration 6:5-6:15
        (bindings 6:5-6:10
          (name total 6:5-6:10 -> #58 total))
        (expressions 6:14-6:15
          (integer 0 6:14-6:15 : int = 0)))
      (definition 7:5-7:15
        (name LIMIT 7:5-7:10 -> #59 LIMIT)
        (integer 2 7:14-7:15 : untyped integer = 2))
      (for 8:5-13:6
        (label outer 8:5-8:11 -> #60 outer)
        (bindings 8:16-8:21
          (name index 8:16-8:21 -> #61 index))
        (range ..< 8:25-8:36 : int
          (integer 0 8:25-8:26 : int = 0)
          (name LIMIT 8:31-8:36 -> #59 LIMIT : int = 2))
        (block 8:37-13:6
          (compound_assignment += 9:9-9:23 : int
            (name total 9:9-9:14 -> #58 total : int)
            (name index 9:18-9:23 -> #61 index : int))
          (if 10:9-12:10
            (comparison > 10:12-10:21 : bool
              (name total 10:12-10:17 -> #58 total : int)
              (integer 3 10:20-10:21 : int = 3))
            (block 10:22-12:10
              (break 11:13-11:24
                (name outer 11:19-11:24 -> #60 outer))))))
      (expression 14:5-14:28
        (postfix 14:5-14:28 : ()
          (name swap 14:5-14:9 -> #54 swap)
          (arguments 14:9-14:28 ~ call
            (mutable_argument 14:10-14:24
              (name total 14:19-14:24 -> #58 total : int))
            (integer 1 14:26-14:27 : int = 1))))
      (return 15:5-15:21
        (product 15:12-15:21 : int
          (name total 15:12-15:17 -> #58 total : int)
          * (integer 2 15:20-15:21 : int = 2))))))
status compiled
)dump";
    bool same = same_text(core::view(&out), expected);
    if (!same)
    {
        printf("the dump is:\n%.*s", static_cast<int>(out.bytes.count), out.bytes.data);
    }
    PYCO_CHECK(context, same);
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
    PYCO_CHECK(context, lists_as(context, &compiled, "", "folded") && _local_constant_is(context, &compiled, "TILE", "16") && _local_constant_is(context, &compiled, "WIDE", "17"));
    destroy_program(&compiled);
    const program_case_t PROGRAMS[] = {
        _one("unused at the module level", "INFINITE :: 1.0 / 0.0\n\nf :: function() int {\n    return 1\n}\n", "E0309 main.pyco:1 `1.0 / 0.0`\n"),
        _one("unused in a body", "f :: function() int {\n    INFINITE :: 1.0 / 0.0\n    return 1\n}\n", "E0309 main.pyco:2 `1.0 / 0.0`\n"),
        _one("used in a body's float64", "LARGE :: 1e300 * 10.0\n\nf :: function() float64 {\n    return LARGE\n}\n", ""),
        _one("used in an expression in error", "LARGE :: 1e300 * 10.0\n\nf :: function() float64 {\n    return LARGE + missing\n}\n", "E0202 main.pyco:4 `missing`\n"),
    };
    run_programs(context, PROGRAMS, PYCO_COUNT_OF(PROGRAMS), nullptr, __FILE__, __LINE__);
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
    PYCO_REQUIRE(context, built);
    const program_file_t files[] = {{"main.pyco", text.bytes.data}};
    compiled_program_t compiled = {};
    compile_program(context->allocator, context->allocator, files, 1, nullptr, &compiled);
    PYCO_CHECK(context, lists_as(context, &compiled, "", "a long body") && compiled.model.status == semantic::status_t::compiled);
    destroy_program(&compiled);
    core::destroy(&text);
}
