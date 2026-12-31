// tests/ir/interpreter_tests.cpp - the builder's IR run by the interpreter (plans/003 06 R4, R5, R10): what each
// construct computes, where each trap is reported, and the host's two limits as V14 counts them, each program again
// optimized (runs_as); and what makes two runs alike. Each expected outcome is what docs/language says the program
// does.

#include "programs.h"

#include <stdio.h>

using namespace pyco_script;

void a_deferred_blocks_own_defers_keep_the_way_out(test::context_t *context)
{
    // AQ821: the chain of a deferred block's own `defer` ends by that block, and what the outer one was entered for, a
    // `break`, a `continue`, a `return` or a `try`, is still what its end goes to (04).
    static const struct
    {
        const char *name;
        const char *text;
        const char *expected;
    } ROWS[] = {
        {"a break",
         "closed :: function(n int) int {\n    log := 0\n    for k in 0 ..< 3 {\n        defer {\n            log = log * 10 + 1\n            defer { log = log * 10 + 2 }\n        }\n        if k == n { break }\n        log = log * 10 + 3\n    }\n    return log\n}\n\nmain :: function() (int, int, int) { return closed(0), closed(1), closed(9) }\n",
         "returned 12, 31212, 312312312"},
        {"a continue",
         "passed :: function(n int) int {\n    log := 0\n    for k in 0 ..< 2 {\n        {\n            defer {\n                log = log * 10 + 1\n                defer { log = log * 10 + 2 }\n            }\n            if k == n { continue }\n            log = log * 10 + 3\n        }\n        log = log * 10 + 4\n    }\n    return log\n}\n\nmain :: function() (int, int) { return passed(0), passed(1) }\n",
         "returned 123124, 312412"},
        {"a return",
         "left :: function(&mutable log int) int {\n    while {\n        defer {\n            log = log * 10 + 1\n            defer { log = log * 10 + 2 }\n        }\n        log = log * 10 + 3\n        if log > 300 { return log }\n    }\n}\n\nmain :: function() (int, int) {\n    log := 0\n    first := left(&mutable log)\n    return first, log\n}\n",
         "returned 3123, 312312"},
        {"a try",
         "half :: function(n int) ?int {\n    if n % 2 == 1 { return none }\n    return n / 2\n}\n\nasked :: function(&mutable log int, n int) ?int {\n    {\n        defer {\n            log = log * 10 + 1\n            defer { log = log * 10 + 2 }\n        }\n        log = log * 10 + try half(n)\n    }\n    return log\n}\n\nmain :: function() (int, int, int) {\n    log := 0\n    a := asked(&mutable log, 4) ?? 99\n    b := asked(&mutable log, 3) ?? 98\n    return a, b, log\n}\n",
         "returned 212, 98, 21212"},
        {"a fail and a try of it",
         "problem :: enum { odd, zero }\n\nhalf :: function(&mutable log int, n int) int or problem {\n    defer {\n        log = log * 10 + 1\n        defer { log = log * 10 + 2 }\n    }\n    if n % 2 == 1 { fail problem.odd }\n    log = log * 10 + 3\n    return n / 2\n}\n\nasked :: function(&mutable log int, n int) int or problem {\n    defer {\n        defer { log = log * 10 + 5 }\n        log = log * 10 + 4\n    }\n    n2 := try half(&mutable log, n)\n    log = log * 10 + n2\n    return n2\n}\n\nmain :: function() (int, int, int, int) {\n    log := 0\n    a := asked(&mutable log, 4) ?? 99\n    first := log\n    log = 0\n    b := asked(&mutable log, 3) ?? 98\n    return a, first, b, log\n}\n",
         "returned 2, 312245, 98, 1245"},
        {"one three deep",
         "deep :: function(n int) int {\n    log := 0\n    for k in 0 ..< 2 {\n        defer {\n            log = log * 10 + 1\n            defer {\n                log = log * 10 + 2\n                defer { log = log * 10 + 5 }\n            }\n        }\n        if k == n { break }\n        log = log * 10 + 3\n    }\n    return log\n}\n\nmain :: function() (int, int, int) { return deep(0), deep(1), deep(2) }\n",
         "returned 125, 3125125, 31253125"},
        {"two of one block, each with its own",
         "both :: function(n int) int {\n    log := 0\n    for k in 0 ..< 2 {\n        defer {\n            log = log * 10 + 1\n            defer { log = log * 10 + 2 }\n        }\n        defer {\n            defer { log = log * 10 + 5 }\n            log = log * 10 + 4\n        }\n        if k == n { break }\n        log = log * 10 + 3\n    }\n    return log\n}\n\nmain :: function() (int, int) { return both(0), both(1) }\n",
         "returned 4512, 345124512"},
        {"two of one block, the last with its own",
         "last :: function(n int) int {\n    log := 0\n    for k in 0 ..< 2 {\n        defer { log = log * 10 + 1 }\n        defer {\n            log = log * 10 + 4\n            defer { log = log * 10 + 5 }\n        }\n        if k == n { break }\n        log = log * 10 + 3\n    }\n    return log\n}\n\nmain :: function() (int, int) { return last(0), last(1) }\n",
         "returned 451, 3451451"},
        {"two of one block, the first with its own",
         "first :: function(n int) int {\n    log := 0\n    for k in 0 ..< 2 {\n        defer {\n            defer { log = log * 10 + 2 }\n            log = log * 10 + 1\n        }\n        defer { log = log * 10 + 4 }\n        if k == n { break }\n        log = log * 10 + 3\n    }\n    return log\n}\n\nmain :: function() (int, int) { return first(0), first(1) }\n",
         "returned 412, 3412412"},
        {"a labelled break past two of them",
         "main :: function() int {\n    log := 0\n    outer: for i in 0 ..< 3 {\n        defer {\n            log = log * 10 + 1\n            defer { log = log * 10 + 2 }\n        }\n        for k in 0 ..< 3 {\n            defer {\n                defer { log = log * 10 + 4 }\n                log = log * 10 + 3\n            }\n            if k == 1 { break outer }\n        }\n        log = log * 10 + 5\n    }\n    return log\n}\n",
         "returned 343412"},
        {"a loop in the deferred block, with a defer and a break",
         "main :: function() int {\n    log := 0\n    for k in 0 ..< 3 {\n        defer {\n            for l in 0 ..< 2 {\n                defer { log = log * 10 + 1 }\n                if l == 1 { break }\n                log = log * 10 + 2\n            }\n        }\n        if k == 1 { break }\n        log = log * 10 + 3\n    }\n    return log\n}\n",
         "returned 3211211"},
    };
    for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(ROWS); index++)
    {
        PYCO_SCRIPT_CHECK(context, runs_as(context, ROWS[index].text, ROWS[index].expected, ROWS[index].name));
    }
}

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
        // R13 (plans/005-data 06): a `by` step up and down, `..<` and `..=`, to each type's ends without a value past
        // them, a run-time step of either sign by its mask, `continue` to the second test, and a zero step's trap.
        {"steps up and down", "main :: function() (int, int, int, int, int) {\n    a, b, c, d, e := 0, 0, 0, 0, 0\n    for v in 0 ..< 10 by 3 {\n        a += v\n    }\n    for v in 0 ..= 9 by 3 {\n        b += v\n    }\n"
         "    for v in 0 ..< 9 by 3 {\n        c += v\n    }\n    for v in 5 ..= 1 by -2 {\n        d += v\n    }\n    for v in 5 ..< 1 by -2 {\n        e += v\n    }\n    return a, b, c, d, e\n}\n",
         "returned 18, 18, 9, 9, 8"},
        {"steps to each type's ends", "main :: function() (int, int, int, int, int, int) {\n    up, down, small := 0, 0, 0\n    last_up, last_down, last_small := 0, 0, 0\n"
         "    for v in int8(100) ..= int8(127) by 10 {\n        up++\n        last_up = int(v)\n    }\n    for v in int8(-100) ..= int8(-128) by -10 {\n        down++\n        last_down = int(v)\n    }\n"
         "    for v in uint8(250) ..< uint8(255) by 10 {\n        small++\n        last_small = int(v)\n    }\n    return up, last_up, down, last_down, small, last_small\n}\n",
         "returned 3, 120, 3, -120, 1, 250"},
        {"run-time steps of either sign", "main :: function() (int, int, int, int) {\n    wide := int8(127)\n    lowest := int8(-128)\n    count, total, back, sum := 0, 0, 0, 0\n"
         "    for v in int8(-128) ..= int8(127) by wide {\n        count++\n        total += int(v)\n    }\n    for v in int8(127) ..= int8(-128) by lowest {\n        back++\n        sum += int(v)\n    }\n    return count, total, back, sum\n}\n",
         "returned 3, -3, 2, 126"},
        // A step the builder can't know, a parameter, so the run-time mask makes each test: to each end and down.
        {"steps passed in", "closed :: function(first int8, last int8, step int8) (int, int) {\n    count, total := 0, 0\n    for v in first ..= last by step {\n        count++\n        total += int(v)\n    }\n"
         "    return count, total\n}\n\nhalf_open :: function(first int, last int, step int) (int, int) {\n    count, total := 0, 0\n    for v in first ..< last by step {\n        count++\n        total += v\n    }\n    return count, total\n}\n\n"
         "main :: function() (int, int, int, int, int, int, int, int, int, int) {\n    a, b := closed(-128, 127, 127)\n    c, d := closed(127, -128, -128)\n    e, f := closed(5, 1, -2)\n    g, h := half_open(5, 1, -2)\n"
         "    i, j := half_open(0, 10, 3)\n    return a, b, c, d, e, f, g, h, i, j\n}\n",
         "returned 3, -3, 2, 126, 3, 9, 2, 8, 4, 18"},
        {"`continue` to the second test", "main :: function() int {\n    total := 0\n    for v in 0 ..< 10 by 4 {\n        if v == 4 {\n            continue\n        }\n        total += v\n    }\n    return total\n}\n", "returned 8"},
        {"a zero step at run time", "main :: function() int {\n    total := 0\n    step := 0\n    for value in 0 ..< 5 by step {\n        total += value\n    }\n    return total\n}\n",
         "trapped with invalid_step at 4:29"},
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
         "    defer { exits += 100 }\n    return remaining\n}\n\nmain :: function() (int, int) {\n    exits := 0\n    left := count_down(&mutable exits)\n    return left, exits\n}\n",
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
        PYCO_SCRIPT_CHECK(context, runs_as(context, row.text, row.expected, row.name));
    }
}

void the_limits_count_as_the_source_writes(test::context_t *context)
{
    // V14 and R5: a step per loop body's iteration and per call, depth per call, and the entry counting one of each.
    // A call that meets both limits traps with `stack_overflow`, since a call not made is no step.
    const char *recursion = "deeper :: function(depth int) int {\n    return deeper(depth + 1)\n}\n\nmain :: function() int {\n    return deeper(0)\n}\n";
    PYCO_SCRIPT_CHECK(context, runs_as(context, recursion, {.recursion_limit = 3, .step_budget = 3}, "trapped with stack_overflow at 2:12", "both limits at once"));
    PYCO_SCRIPT_CHECK(context, runs_as(context, recursion, {.recursion_limit = 4, .step_budget = 3}, "trapped with budget_exhausted at 2:12", "the budget first"));
    PYCO_SCRIPT_CHECK(context, runs_as(context, recursion, {.recursion_limit = 1, .step_budget = 100}, "trapped with stack_overflow at 6:12", "the entry's level"));
    const char *loop = "main :: function() int {\n    count := 0\n    while count < 5 {\n        count++\n    }\n    return count\n}\n";
    // The entry's step and the loop's five iterations: six steps, and the condition's last evaluation is none.
    PYCO_SCRIPT_CHECK(context, runs_as(context, loop, {.recursion_limit = 1, .step_budget = 6}, "returned 5", "six steps"));
    PYCO_SCRIPT_CHECK(context, runs_as(context, loop, {.recursion_limit = 1, .step_budget = 5}, "trapped with budget_exhausted at 3:5", "five steps"));
    const char *skipped = "main :: function() int {\n    count := 0\n    while count < 0 {\n        count++\n    }\n    for index in 0 ..< 0 {\n        count++\n    }\n    return count\n}\n";
    PYCO_SCRIPT_CHECK(context, runs_as(context, skipped, {.recursion_limit = 1, .step_budget = 1}, "returned 0", "bodies that never run"));
    // A `continue` enters the body again, so its next iteration counts.
    const char *continued = "main :: function() int {\n    count := 0\n    for index in 0 ..< 3 {\n        count++\n        continue\n    }\n    return count\n}\n";
    PYCO_SCRIPT_CHECK(context, runs_as(context, continued, {.recursion_limit = 1, .step_budget = 4}, "returned 3", "continued iterations"));
    PYCO_SCRIPT_CHECK(context, runs_as(context, continued, {.recursion_limit = 1, .step_budget = 3}, "trapped with budget_exhausted at 3:5", "continued iterations past the budget"));
}

// An outcome as a run leaves it: one int32 result, or a trap at a range, after three steps at depth one.
static bool _outcome(interpreter::outcome_t *outcome, ir::trap_t trap)
{
    outcome->trap = trap;
    outcome->range = trap == ir::trap_t::none ? source::range_t{} : source::range_t{.start = {5}, .end = {6}};
    outcome->function = 0;
    outcome->steps = 3;
    outcome->deepest = 1;
    return trap != ir::trap_t::none || (core::push(&outcome->results, uint64_t{1}) && core::push(&outcome->types, ir::TYPE_INT32));
}

void two_runs_are_alike_only_whole(test::context_t *context)
{
    // V5 and R5: two runs are alike only with the same trap at the same range in the same function, or the same results
    // of the same types, after as many steps and at the same depth; each difference alone makes them unlike, and says
    // what it is.
    const uint32_t CHANGES = 10;
    for (uint32_t change = 0; change < CHANGES; change++)
    {
        bool trapped = change >= 7;
        interpreter::outcome_t first = {.allocator = context->allocator};
        interpreter::outcome_t second = {.allocator = context->allocator};
        PYCO_SCRIPT_REQUIRE(context, _outcome(&first, trapped ? ir::trap_t::integer_overflow : ir::trap_t::none) && _outcome(&second, trapped ? ir::trap_t::integer_overflow : ir::trap_t::none));
        switch (change)
        {
        case 1:
            second.steps++;
            break;
        case 2:
            second.deepest++;
            break;
        case 3:
            second.results.data[0] = 2;
            break;
        case 4:
            second.types.data[0] = ir::TYPE_UINT32;
            break;
        case 5:
            PYCO_SCRIPT_REQUIRE(context, core::push(&second.results, uint64_t{1}) && core::push(&second.types, ir::TYPE_INT32));
            break;
        case 6:
            second.trap = ir::trap_t::integer_overflow;
            break;
        case 8:
            second.range.end._value++;
            break;
        case 9:
            second.function = 1;
            break;
        default:
            break;
        }
        core::string_builder_t difference = {.bytes = {.allocator = context->allocator}};
        bool alike = interpreter::same(&first, &second, &difference);
        bool expected = change == 0 || change == 7;
        if (alike != expected || (!alike && difference.bytes.count == 0))
        {
            printf("change %u: alike %u, %.*s\n", change, alike, static_cast<int>(difference.bytes.count), difference.bytes.data);
        }
        PYCO_SCRIPT_CHECK(context, alike == expected && (alike || difference.bytes.count > 0));
        core::destroy(&difference.bytes);
        interpreter::destroy(&second);
        interpreter::destroy(&first);
    }
    // A trap's start alone differs too.
    interpreter::outcome_t first = {.allocator = context->allocator};
    interpreter::outcome_t second = {.allocator = context->allocator};
    PYCO_SCRIPT_REQUIRE(context, _outcome(&first, ir::trap_t::division_by_zero) && _outcome(&second, ir::trap_t::division_by_zero));
    second.range.start._value--;
    core::string_builder_t difference = {.bytes = {.allocator = context->allocator}};
    PYCO_SCRIPT_CHECK(context, !interpreter::same(&first, &second, &difference));
    core::destroy(&difference.bytes);
    interpreter::destroy(&second);
    interpreter::destroy(&first);
}
