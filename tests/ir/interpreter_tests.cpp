// tests/ir/interpreter_tests.cpp - the builder's IR run by the interpreter (plans/003 06 R4, R5, R10): what each
// construct computes, where each trap is reported, and the host's two limits as V14 counts them. Each expected outcome
// is what docs/language says the program does.

#include "programs.h"

using namespace pyco;

void the_interpreter_runs_what_the_builder_makes(test::context_t *context)
{
    struct row_t
    {
        const char *name;
        const char *text;
        const char *expected;
    };
    const row_t ROWS[] = {
        // 04 "Assignment": every value first, then each target, so this swaps; a call's results in order.
        {"multiple assignment", "pair :: function() (int, int) {\n    return 3, 4\n}\n\nmain :: function() (int, int, int, int) {\n    a, b := 1, 2\n    a, b = b, a\n    c, d := pair()\n    return a, b, c, d\n}\n",
         "returned 2, 1, 3, 4"},
        // R4: `total += f(&mutable total)` reads `total` before the call and writes after it, so the write-back is
        // overwritten by the sum (04).
        {"a write-back overwritten", "bump :: function(&mutable value int) int {\n    value = 50\n    return 1\n}\n\nmain :: function() int {\n    total := 10\n    total += bump(&mutable total)\n    return total\n}\n",
         "returned 11"},
        // R4: a range's advance never computes a value past its end, so the type's maximum ends it without a trap.
        {"a range to the maximum", "main :: function() (int, int) {\n    count := 0\n    last := 0\n    for index in int8(120) ..= int8(127) {\n        count++\n        last = int(index)\n    }\n    return count, last\n}\n",
         "returned 8, 127"},
        {"an empty range", "main :: function() int {\n    count := 0\n    for index in 5 ..< 5 {\n        count++\n    }\n    for index in 5 ..= 4 {\n        count++\n    }\n    return count\n}\n", "returned 0"},
        // 04 "defer": the deferred blocks of each block left, innermost first, at a labelled `break` past a loop.
        {"defers left by a labelled break",
         "main :: function() (int, int) {\n    log := 0\n    steps := 0\n    outer: while {\n        defer { log = log * 10 + 1 }\n        while {\n            defer { log = log * 10 + 2 }\n            steps++\n"
         "            if steps == 2 {\n                break outer\n            }\n            break\n        }\n    }\n    return log, steps\n}\n",
         "returned 2121, 2"},
        // The `continue outer` of the defer chain's golden enters the chain, and so does the body's end.
        {"a labelled continue through a chain",
         "main :: function() int {\n    total := 0\n    outer: for index in 0 ..< 3 {\n        defer { total += 100 }\n        for inner in 0 ..< 3 {\n            if inner == 1 {\n                continue outer\n            }\n"
         "            total += 1\n        }\n    }\n    return total\n}\n",
         "returned 303"},
        // A labelled `break` past a loop with no chain between, straight to the outer loop's merge.
        {"a labelled break past a loop",
         "main :: function() int {\n    count := 0\n    outer: for first in 0 ..< 3 {\n        for second in 0 ..< 3 {\n            if second == 1 {\n                break outer\n            }\n            count++\n        }\n    }\n"
         "    return count\n}\n",
         "returned 1"},
        // A `&mutable` argument writes its variable, so a loop around the call carries the write-back (the pre-walk).
        {"a write-back inside a loop", "bump :: function(&mutable value int) {\n    value += 1\n}\n\nmain :: function() int {\n    count := 0\n    for index in 0 ..< 3 {\n        bump(&mutable count)\n    }\n    return count\n}\n",
         "returned 3"},
        // A loop header's parameters take their arguments in parallel, so a swap carried around the loop holds.
        {"a swap through a loop", "main :: function() (int, int) {\n    a, b := 1, 2\n    for index in 0 ..< 3 {\n        a, b = b, a\n    }\n    return a, b\n}\n", "returned 2, 1"},
        // 05 "Returns": a return's values are evaluated before the deferred blocks run.
        {"a return's values before its defers", "main :: function() int {\n    value := 1\n    {\n        defer { value = 100 }\n        return value\n    }\n}\n", "returned 1"},
        // A `&mutable` parameter's write-back carries what the callee's deferred blocks wrote (04's count_down).
        {"a write-back after the defers",
         "count_down :: function(&mutable exits int) int {\n    remaining := 3\n    while remaining > 0 {\n        defer { exits++ }\n        remaining--\n        if remaining == 1 { continue }\n    }\n"
         "    defer { exits += 100 }\n    return remaining\n}\n\nmain :: function() (int, int) {\n    exits := 0\n    result := count_down(&mutable exits)\n    return result, exits\n}\n",
         "returned 0, 103"},
        // 03 "Logic": the right operand runs only when the left does not decide.
        {"short circuits", "main :: function() (bool, bool) {\n    count := 0\n    guarded := count != 0 && 10 / count > 1\n    either := count == 0 || 10 / count > 1\n    return guarded, either\n}\n",
         "returned false, true"},
        {"a ternary chain", "pick :: function(value int) int {\n    return if value < 0 then -1 else if value == 0 then 0 else 1\n}\n\nmain :: function() (int, int, int) {\n    return pick(-5), pick(0), pick(9)\n}\n",
         "returned -1, 0, 1"},
        // Floats never trap, and a conversion to an integer truncates (03).
        {"floats and conversions", "main :: function() (int, float, uint8) {\n    ratio := 1.5\n    wide := float64(ratio) * 2.0\n    return int(ratio * 3.0), float(wide), saturating_convert[uint8](-ratio)\n}\n",
         "returned 4, 3.0, 0"},
        // The traps of 03 and 04, each at its operation (R3).
        {"an overflow at its operator", "main :: function() int8 {\n    small := int8(100)\n    return small + small\n}\n", "trapped with integer_overflow at 3:18"},
        {"a conversion at its postfix", "main :: function() uint8 {\n    wide := 300\n    return uint8(wide)\n}\n", "trapped with conversion_out_of_range at 3:12"},
        {"a shift at its operator", "main :: function() int {\n    count := 32\n    return 1 << count\n}\n", "trapped with shift_out_of_range at 3:14"},
        {"a division at its operator", "main :: function() int {\n    zero := 0\n    return 7 % zero\n}\n", "trapped with division_by_zero at 3:14"},
        {"an assert at its call", "main :: function() int {\n    count := 2\n    assert(count == 3)\n    return count\n}\n", "trapped with assertion_failed at 3:5"},
        {"a compound assignment at its operator", "main :: function() uint32 {\n    count := uint32(0)\n    count -= 1\n    return count\n}\n", "trapped with integer_overflow at 3:11"},
        {"an increment at its operator", "main :: function() int8 {\n    count := int8(127)\n    count++\n    return count\n}\n", "trapped with integer_overflow at 3:10"},
    };
    for (const row_t &row : ROWS)
    {
        PYCO_CHECK(context, runs_as(context, row.text, row.expected, row.name));
    }
}

void the_limits_count_as_the_source_writes(test::context_t *context)
{
    // V14 and R5: a step per loop body's iteration and per call, depth per call, and the entry counting one of each.
    // A call that meets both limits traps with `stack_overflow`, since a call not made is no step.
    const char *recursion = "deeper :: function(depth int) int {\n    return deeper(depth + 1)\n}\n\nmain :: function() int {\n    return deeper(0)\n}\n";
    PYCO_CHECK(context, runs_as(context, recursion, {.recursion_limit = 3, .step_budget = 3}, "trapped with stack_overflow at 2:12", "both limits at once"));
    PYCO_CHECK(context, runs_as(context, recursion, {.recursion_limit = 4, .step_budget = 3}, "trapped with budget_exhausted at 2:12", "the budget first"));
    PYCO_CHECK(context, runs_as(context, recursion, {.recursion_limit = 1, .step_budget = 100}, "trapped with stack_overflow at 6:12", "the entry's level"));
    const char *loop = "main :: function() int {\n    count := 0\n    while count < 5 {\n        count++\n    }\n    return count\n}\n";
    // The entry's step and the loop's five iterations: six steps, and the condition's last evaluation is none.
    PYCO_CHECK(context, runs_as(context, loop, {.recursion_limit = 1, .step_budget = 6}, "returned 5", "six steps"));
    PYCO_CHECK(context, runs_as(context, loop, {.recursion_limit = 1, .step_budget = 5}, "trapped with budget_exhausted at 3:5", "five steps"));
    const char *skipped = "main :: function() int {\n    count := 0\n    while count < 0 {\n        count++\n    }\n    for index in 0 ..< 0 {\n        count++\n    }\n    return count\n}\n";
    PYCO_CHECK(context, runs_as(context, skipped, {.recursion_limit = 1, .step_budget = 1}, "returned 0", "bodies that never run"));
    // A `continue` enters the body again, so its next iteration counts.
    const char *continued = "main :: function() int {\n    count := 0\n    for index in 0 ..< 3 {\n        count++\n        continue\n    }\n    return count\n}\n";
    PYCO_CHECK(context, runs_as(context, continued, {.recursion_limit = 1, .step_budget = 4}, "returned 3", "continued iterations"));
    PYCO_CHECK(context, runs_as(context, continued, {.recursion_limit = 1, .step_budget = 3}, "trapped with budget_exhausted at 3:5", "continued iterations past the budget"));
}
