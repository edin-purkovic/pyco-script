// tests/ir/pass_tests.cpp - M3's passes (plans/003 06 R7): each pass's golden dump, for what it does and for what it
// must not do (fold or remove an operation that may trap, change a count, break a region); runs that must end alike at
// O0 and optimized; `optimize`'s verifier after each pass (R6); and each pass under a refusal sweep.

#include "programs.h"

#include <stdio.h>

using namespace pyco_script;

// The program built, then R7's passes in order up to `last`, each followed by the verifier, then its dump against the
// golden.
static bool _dumps_after(test::context_t *context, const char *text, ir::pass_t last, const char *expected, const char *name)
{
    built_program_t built = {};
    build_text(context->allocator, text, &built);
    for (uint32_t pass = 0; pass <= static_cast<uint32_t>(last) && built.built; pass++)
    {
        PYCO_SCRIPT_UNUSED(run_pass_on(&built, static_cast<ir::pass_t>(pass)));
    }
    bool same = dumps_as(context, &built, expected, name);
    destroy(&built);
    return same;
}

// `pick(false)`: products and sums of constants through locals, a division that would trap, a comparison that decides
// a branch, and a join whose one executable edge gives it a constant.
static const char *const FOLDED = "pick :: function(flag bool) int {\n    small := 3\n    large := small * 4 + 1\n    zero := 0\n    if flag {\n        return large / zero\n    }\n"
                                  "    count := 0\n    if large > 10 {\n        count = 1\n    } else {\n        count = 2\n    }\n    return count + large\n}\n\n"
                                  "main :: function() int {\n    return pick(false)\n}\n";

// A defer chain entered by its block's end and by a `return` that can't run, so its selector is one constant.
static const char *const DISPATCHED = "main :: function() int {\n    never := false\n    total := 0\n    {\n        defer { total += 1 }\n        if never {\n            return 5\n        }\n"
                                      "        total += 10\n    }\n    return total + 100\n}\n";

void constant_propagation_folds_through_the_evaluator(test::context_t *context)
{
    // The products and sums fold, and so does the checked `*` and `+`, since the evaluator reports no trap on them;
    // `13 / 0` stays where it is, to trap when it runs (03). The comparison folds, so its branch is a branch on a
    // constant, and the join takes `1` from its only executable edge, so the last sum folds too. Nothing else changes:
    // the branches and the arm no execution reaches are CFG simplification's.
    PYCO_SCRIPT_CHECK(context, _dumps_after(context, FOLDED, ir::pass_t::constants, R"dump(function 0 pick (bool) -> (int32) @1:1
  region 0 function, header b0
  region 1 selection in 0, header b0, merge b2, exits return
  region 2 selection in 0, header b2, merge b5
  b0(%1 bool) in 0:
    branch %1, b1, b2
  b1 in 1:
    %4 int32 = divide int32 13, int32 0 @6:22
    return %4
  b2 in 0:
    branch bool true, b3, b4
  b3 in 2:
    jump b5(int32 1)
  b4 in 2:
    jump b5(int32 2)
  b5(%8 int32) in 0:
    return int32 14
function 1 main () -> (int32) @17:1
  region 0 function, header b0
  b0 in 0:
    %2 int32 = call 0 pick(bool false) @18:12
    return %2
)dump",
                                            "constants"));
}

void constant_propagation_reads_a_shift_count_as_its_own_type(test::context_t *context)
{
    // A shift's count is read as its own type, wider or narrower than its value's: `int8 << int32 6` and
    // `int64 << int8 40` fold, and `int8 << int32 256` stays to trap, though its count's low 8 bits, 0, are in range.
    const char *shifts = "main :: function() (int8, int64, int8) {\n    one := int8(1)\n    six := 6\n    wide := int64(1)\n    forty := int8(40)\n    large := 256\n"
                         "    return one << six, wide << forty, one << large\n}\n";
    PYCO_SCRIPT_CHECK(context, _dumps_after(context, shifts, ir::pass_t::constants, R"dump(function 0 main () -> (int8, int64, int8) @1:1
  region 0 function, header b0
  b0 in 0:
    %3 int8 = shift_left int8 1, int32 256 @7:43
    return int8 64, int64 1099511627776, %3
)dump",
                                            "shifts"));
    PYCO_SCRIPT_CHECK(context, runs_as(context, shifts, "trapped with shift_out_of_range at 7:43", "shifts, run"));
    const char *folded = "main :: function() (int8, int64) {\n    one := int8(1)\n    six := 6\n    wide := int64(1)\n    forty := int8(40)\n    return one << six, wide << forty\n}\n";
    PYCO_SCRIPT_CHECK(context, runs_as(context, folded, "returned 64, 1099511627776", "shifts folded, run"));
    // A narrower count out of the wider value's range traps as well.
    const char *narrower = "main :: function() int64 {\n    wide := int64(1)\n    count := uint8(64)\n    return wide << count\n}\n";
    PYCO_SCRIPT_CHECK(context, runs_as(context, narrower, "trapped with shift_out_of_range at 4:17", "a narrower count out of range, run"));
}

void control_flow_simplification_keeps_the_regions(test::context_t *context)
{
    // After folding: each branch on a constant is a jump, the arm it no longer takes goes, its selection is dissolved
    // into the function's region, and each block of one edge is merged into its predecessor.
    PYCO_SCRIPT_CHECK(context, _dumps_after(context, FOLDED, ir::pass_t::control_flow, R"dump(function 0 pick (bool) -> (int32) @1:1
  region 0 function, header b0
  region 1 selection in 0, header b0, merge b2, exits return
  b0(%1 bool) in 0:
    branch %1, b1, b2
  b1 in 1:
    %4 int32 = divide int32 13, int32 0 @6:22
    return %4
  b2 in 0:
    return int32 14
function 1 main () -> (int32) @17:1
  region 0 function, header b0
  b0 in 0:
    %2 int32 = call 0 pick(bool false) @18:12
    return %2
)dump",
                                            "control flow after folding"));
    // A loop whose condition is false at its first test loses its body, and so its step, and is dissolved; a loop on a
    // constant `true` keeps its body's entry apart from its header, so its step still counts each iteration (R5); and
    // an `assert` the passes can't decide keeps its trap.
    const char *loops = "main :: function() int {\n    count := 0\n    while count > 0 {\n        count--\n    }\n    always := true\n    total := 0\n    while always {\n        total++\n"
                        "        if total == 3 {\n            break\n        }\n    }\n    assert(total == 3)\n    return total\n}\n";
    // A cleanup entered by one edge from inside a loop is not merged into the block that jumps to it: they are in two
    // regions, and no block moves from one to another (R2).
    const char *left = "main :: function() int {\n    count := 0\n    {\n        defer { count += 100 }\n        while {\n            count++\n            if count == 3 {\n"
                       "                return count\n            }\n        }\n    }\n}\n";
    PYCO_SCRIPT_CHECK(context, _dumps_after(context, left, ir::pass_t::control_flow, R"dump(function 0 main () -> (int32) @1:1
  region 0 function, header b0
  region 1 loop in 0, header b1, body b1, continue b1, merge none, exits defer
  region 2 selection in 1, header b1, merge b4, exits defer
  b0 in 0:
    jump b1(uint32 0, int32 0, int32 0)
  b1(%3 uint32, %4 int32, %5 int32) in 1:
    step @5:9
    %7 int32 = add %5, int32 1 @6:18
    %9 bool = equal %7, int32 3
    branch %9, b2, b4
  b2 in 2:
    jump b3
  b3 in 0, cleanup:
    %11 int32 = add %7, int32 100 @4:23
    return %7
  b4 in 1:
    jump b1(uint32 0, int32 0, %7)
)dump",
                                            "control flow of a cleanup in another region"));
    PYCO_SCRIPT_CHECK(context, runs_as(context, left, "returned 3", "control flow of a cleanup in another region, run"));
    // A defer chain's dispatch on a selector found constant folds to the edge of its case, the chain's continuation.
    PYCO_SCRIPT_CHECK(context, _dumps_after(context, DISPATCHED, ir::pass_t::control_flow, R"dump(function 0 main () -> (int32) @1:1
  region 0 function, header b0
  b0 in 0:
    return int32 111
)dump",
                                            "control flow of a dispatch"));
    PYCO_SCRIPT_CHECK(context, _dumps_after(context, loops, ir::pass_t::control_flow, R"dump(function 0 main () -> (int32) @1:1
  region 0 function, header b0
  region 1 loop in 0, header b1, body b2, continue b1, merge b4
  region 2 selection in 1, header b2, merge b7
  region 3 selection in 0, header b4, merge b5
  b0 in 0:
    jump b1(int32 0)
  b1(%2 int32) in 1:
    jump b2
  b2 in 1:
    step @8:5
    %4 int32 = add %2, int32 1 @9:14
    %6 bool = equal %4, int32 3
    branch %6, b3, b7
  b3 in 2:
    jump b4
  b4 in 0:
    %7 bool = equal %4, int32 3
    branch %7, b5, b6
  b5 in 0:
    return %4
  b6 in 3:
    trap assertion_failed @14:5
  b7 in 1:
    jump b1(%4)
)dump",
                                            "control flow of loops"));
}

void control_flow_simplification_resolves_chains_of_replacements(test::context_t *context)
{
    // The `if true` folds, so its arm's block, of one edge, takes that edge's arguments, one of which is the loop
    // header's parameter, itself replaced in the same pass by the argument of the header's one edge left: each operand
    // is the end of its chain of replacements, not its first step.
    const char *chained = "main :: function() int {\n    total := 0\n    for i in 0 ..< 3 {\n        if true {\n            total += i\n            continue\n        }\n    }\n"
                          "    return total\n}\n";
    PYCO_SCRIPT_CHECK(context, _dumps_after(context, chained, ir::pass_t::control_flow, R"dump(function 0 main () -> (int32) @1:1
  region 0 function, header b0
  region 1 loop in 0, header b1, body b1, continue b2, merge b3
  b0 in 0:
    jump b1(int32 0, int32 0)
  b1(%2 int32, %3 int32) in 1:
    step @3:5
    %4 int32 = add %3, %2 @5:19
    jump b2
  b2 in 1:
    %6 int32 = wrapping_add %2, int32 1
    %8 bool = less %6, int32 3
    branch %8, b1(%6, %4), b3
  b3 in 0:
    return %4
)dump",
                                            "control flow of a chain of replacements"));
    PYCO_SCRIPT_CHECK(context, runs_as(context, chained, "returned 3", "control flow of a chain of replacements, run"));
}

void copy_propagation_replaces_parameters(test::context_t *context)
{
    // `kept` is `value` on every edge: the loop header's parameter and the `if`'s join pass each other one outside
    // value, so both are `value`, found together, though neither is one value alone at first.
    const char *copied = "keep :: function(value int, limit int) int {\n    kept := value\n    count := 0\n    while count < limit {\n        if count == 1 {\n            kept = value\n        }\n"
                         "        count++\n    }\n    return kept\n}\n\nmain :: function() int {\n    return keep(5, 3)\n}\n";
    PYCO_SCRIPT_CHECK(context, _dumps_after(context, copied, ir::pass_t::copies, R"dump(function 0 keep (int32, int32) -> (int32) @1:1
  region 0 function, header b0
  region 1 loop in 0, header b1, body b2, continue b1, merge b5
  region 2 selection in 1, header b2, merge b4
  b0(%1 int32, %2 int32) in 0:
    jump b1(int32 0)
  b1(%4 int32) in 1:
    %5 bool = less %4, %2
    branch %5, b2, b5
  b2 in 1:
    step @4:5
    %7 bool = equal %4, int32 1
    branch %7, b3, b4
  b3 in 2:
    jump b4
  b4 in 1:
    %8 int32 = add %4, int32 1 @8:14
    jump b1(%8)
  b5 in 0:
    return %1
function 1 main () -> (int32) @13:1
  region 0 function, header b0
  b0 in 0:
    %3 int32 = call 0 keep(int32 5, int32 3) @14:12
    return %3
)dump",
                                            "copies"));
}

void copy_propagation_passes_through_a_continue(test::context_t *context)
{
    // A `continue` passes the loop header's parameter back to itself, which is no other value: `kept` is `value`.
    const char *continued = "keep :: function(value int, limit int) int {\n    kept := value\n    count := 0\n    while count < limit {\n        count++\n        if count == 2 {\n"
                            "            continue\n        }\n        kept = value\n    }\n    return kept\n}\n\nmain :: function() int {\n    return keep(5, 3)\n}\n";
    PYCO_SCRIPT_CHECK(context, _dumps_after(context, continued, ir::pass_t::copies, R"dump(function 0 keep (int32, int32) -> (int32) @1:1
  region 0 function, header b0
  region 1 loop in 0, header b1, body b2, continue b1, merge b5
  region 2 selection in 1, header b2, merge b4
  b0(%1 int32, %2 int32) in 0:
    jump b1(int32 0)
  b1(%4 int32) in 1:
    %5 bool = less %4, %2
    branch %5, b2, b5
  b2 in 1:
    step @4:5
    %7 int32 = add %4, int32 1 @5:14
    %9 bool = equal %7, int32 2
    branch %9, b3, b4
  b3 in 2:
    jump b1(%7)
  b4 in 1:
    jump b1(%7)
  b5 in 0:
    return %1
function 1 main () -> (int32) @14:1
  region 0 function, header b0
  b0 in 0:
    %3 int32 = call 0 keep(int32 5, int32 3) @15:12
    return %3
)dump",
                                            "copies through a continue"));
    PYCO_SCRIPT_CHECK(context, runs_as(context, continued, "returned 5", "copies through a continue, run"));
}

void copy_propagation_meets_what_a_lowered_parameter_gave(test::context_t *context)
{
    // The first sweep gives `y`'s join `x`'s one value so far, `n`, which it gives `keep` in turn; `x` stands for
    // itself only once its back edge passes it `m`, after that. So `y` must meet `x` again, and then `keep` meet `y`:
    // neither is `n`, and nothing here is a copy.
    const char *lowered = "walk :: function(n int, m int) int {\n    x := n\n    keep := n\n    total := 0\n    for i in 0 ..< 4 {\n        total = total * 10 + keep\n        y := x\n"
                          "        if i == 1 {\n            y = n\n        }\n        keep = y\n        x = m\n    }\n    return total\n}\n\nmain :: function() int {\n    return walk(1, 2)\n}\n";
    PYCO_SCRIPT_CHECK(context, _dumps_after(context, lowered, ir::pass_t::copies, R"dump(function 0 walk (int32, int32) -> (int32) @1:1
  region 0 function, header b0
  region 1 loop in 0, header b1, body b1, continue b4, merge b5
  region 2 selection in 1, header b1, merge b3
  b0(%1 int32, %2 int32) in 0:
    jump b1(int32 0, %1, %1, int32 0)
  b1(%4 int32, %5 int32, %6 int32, %7 int32) in 1:
    step @5:5
    %9 int32 = multiply %7, int32 10 @6:23
    %10 int32 = add %9, %6 @6:28
    %12 bool = equal %4, int32 1
    branch %12, b2, b3(%5)
  b2 in 2:
    jump b3(%1)
  b3(%13 int32) in 1:
    jump b4
  b4 in 1:
    %14 int32 = wrapping_add %4, int32 1
    %16 bool = less %14, int32 4
    branch %16, b1(%14, %2, %13, %10), b5
  b5 in 0:
    return %10
function 1 main () -> (int32) @17:1
  region 0 function, header b0
  b0 in 0:
    %3 int32 = call 0 walk(int32 1, int32 2) @18:12
    return %3
)dump",
                                            "copies of a lowered parameter"));
    PYCO_SCRIPT_CHECK(context, runs_as(context, lowered, "returned 1112", "copies of a lowered parameter, run"));
}

void dead_code_elimination_keeps_every_effect(test::context_t *context)
{
    // Each discarded value: the checked `+` stays, since it may trap, and so does the call, which counts a step and a
    // level; `wrapping_add` and the comparison go. A join's parameter nothing reads goes with its arguments.
    const char *discarded = "twice :: function(value int) int {\n    return value * 2\n}\n\nuse :: function(value int, other int) int {\n    _ = value + 1\n    _ = wrapping_add(value, 1)\n"
                            "    _ = value < other\n    _ = twice(value)\n    unread := 0\n    if other > 0 {\n        unread = 1\n    }\n    return other\n}\n\n"
                            "main :: function() int {\n    return use(1, 2)\n}\n";
    PYCO_SCRIPT_CHECK(context, _dumps_after(context, discarded, ir::pass_t::dead_code, R"dump(function 0 twice (int32) -> (int32) @1:1
  region 0 function, header b0
  b0(%1 int32) in 0:
    %3 int32 = multiply %1, int32 2 @2:18
    return %3
function 1 use (int32, int32) -> (int32) @5:1
  region 0 function, header b0
  region 1 selection in 0, header b0, merge b2
  b0(%1 int32, %2 int32) in 0:
    %4 int32 = add %1, int32 1 @6:15
    %5 int32 = call 0 twice(%1) @9:9
    %7 bool = greater %2, int32 0
    branch %7, b1, b2
  b1 in 1:
    jump b2
  b2 in 0:
    return %2
function 2 main () -> (int32) @17:1
  region 0 function, header b0
  b0 in 0:
    %3 int32 = call 1 use(int32 1, int32 2) @18:12
    return %3
)dump",
                                            "dead code"));
}

void the_passes_change_nothing_that_runs(test::context_t *context)
{
    // Each runs alike at O0 and optimized, its trap at the same place after as many steps (runs_as).
    struct row_t
    {
        const char *name;
        const char *text;
        const char *expected;
    };
    const row_t ROWS[] = {
        // A discarded division by zero still traps, at its operator (03, R7's reversion row).
        {"a discarded trap", "main :: function() int {\n    zero := 0\n    _ = 7 / zero\n    return 1\n}\n", "trapped with division_by_zero at 3:11"},
        // A fold that would trap is no fold: the overflow happens when the sum runs.
        {"a sum of constants that overflows", "main :: function() int {\n    large := 2147483647\n    return large + 1\n}\n", "trapped with integer_overflow at 3:18"},
        // One that would not is: its result is the evaluator's, bit for bit.
        {"sums of constants", "main :: function() (int8, uint8, float32) {\n    a := int8(-100)\n    b := uint8(200)\n    c := float32(0.1)\n    return a - 28, b + 55, c * 3.0\n}\n",
         "returned -128, 255, 0.3"},
        // A loop SCCP finds runs once: no back edge is left, and its step still counts.
        {"a loop that runs once", "main :: function() int {\n    count := 0\n    for index in 0 ..< 1 {\n        count += 10\n    }\n    return count\n}\n", "returned 10"},
        // A switch of a defer chain on a selector the passes find constant: the `return` that would set it otherwise
        // can't run.
        {"a defer chain's dispatch", DISPATCHED, "returned 111"},
        // Calls whose results are discarded still run, so their steps, depth and traps happen.
        {"a discarded call that traps", "deeper :: function(depth int) int {\n    return 100 / depth\n}\n\nmain :: function() int {\n    _ = deeper(0)\n    return 1\n}\n",
         "trapped with division_by_zero at 2:16"},
    };
    for (const row_t &row : ROWS)
    {
        PYCO_SCRIPT_CHECK(context, runs_as(context, row.text, row.expected, row.name));
    }
    // R5 and V14: a body that can't run, removed with its step, counted no step at O0 either; and a discarded call's
    // step, kept, so a budget of exactly what O0 needs holds at both levels.
    const char *removed = "main :: function() int {\n    count := 0\n    while count > 0 {\n        count--\n    }\n    return count\n}\n";
    PYCO_SCRIPT_CHECK(context, runs_as(context, removed, {.recursion_limit = 1, .step_budget = 1}, "returned 0", "a removed body's step"));
    const char *called = "one :: function() int {\n    return 1\n}\n\nmain :: function() int {\n    _ = one()\n    _ = one()\n    return 0\n}\n";
    PYCO_SCRIPT_CHECK(context, runs_as(context, called, {.recursion_limit = 2, .step_budget = 3}, "returned 0", "discarded calls' steps"));
    PYCO_SCRIPT_CHECK(context, runs_as(context, called, {.recursion_limit = 2, .step_budget = 2}, "trapped with budget_exhausted at 7:9", "discarded calls past the budget"));
    // The removed loop's body, step and all, is gone from the optimized IR, and the program counts one step, the
    // entry's, at both levels.
    built_program_t built = {};
    build_text(context->allocator, removed, &built);
    interpreter::outcome_t before = {.allocator = context->allocator};
    interpreter::outcome_t after = {.allocator = context->allocator};
    PYCO_SCRIPT_REQUIRE(context, built.built && built.ir.functions.data[0].regions.count == 2);
    PYCO_SCRIPT_CHECK(context, interpreter::run(&built.ir, 0, {.data = nullptr, .count = 0}, {.recursion_limit = 1, .step_budget = 10}, &before) == interpreter::ran_t::ran && before.steps == 1);
    PYCO_SCRIPT_CHECK(context, optimize_program(&built) && built.ir.functions.data[0].regions.count == 1 && built.ir.functions.data[0].blocks.count == 1);
    PYCO_SCRIPT_CHECK(context, interpreter::run(&built.ir, 0, {.data = nullptr, .count = 0}, {.recursion_limit = 1, .step_budget = 10}, &after) == interpreter::ran_t::ran && after.steps == 1);
    interpreter::destroy(&after);
    interpreter::destroy(&before);
    destroy(&built);
}

void the_optimized_dumps_hold(test::context_t *context)
{
    // The golden programs of dump_tests.cpp after every pass (R7, R9): each function renumbered in reverse postorder.
    const char *branches = "classify :: function(value int) int {\n    if value < 0 {\n        return -1\n    } else if value == 0 {\n        return 0\n    } else {\n        return 1\n    }\n}\n\n"
                           "main :: function() int {\n    total := 0\n    count := 0\n    while count < 3 && total >= 0 {\n        count++\n        total += classify(count)\n    }\n"
                           "    for index in 0 ..= 2 {\n        total += if index > 0 then index else 10\n    }\n    return total\n}\n";
    PYCO_SCRIPT_CHECK(context, _dumps_after(context, branches, ir::pass_t::dead_code, R"dump(function 0 classify (int32) -> (int32) @1:1
  region 0 function, header b0
  region 1 selection in 0, header b0, merge none, exits return
  b0(%1 int32) in 0:
    %3 bool = less %1, int32 0
    branch %3, b1, b2
  b1 in 1:
    return int32 -1
  b2 in 1:
    %5 bool = equal %1, int32 0
    branch %5, b3, b4
  b3 in 1:
    return int32 0
  b4 in 1:
    return int32 1
function 1 main () -> (int32) @11:1
  region 0 function, header b0
  region 1 loop in 0, header b1, body b4, continue b1, merge b5
  region 2 selection in 1, header b1, merge b3
  region 3 loop in 0, header b6, body b6, continue b10, merge b11
  region 4 selection in 3, header b6, merge b9
  b0 in 0:
    jump b1(int32 0, int32 0)
  b1(%2 int32, %3 int32) in 1:
    %5 bool = less %3, int32 3
    branch %5, b2, b3(bool false)
  b2 in 2:
    %7 bool = greater_equal %2, int32 0
    jump b3(%7)
  b3(%8 bool) in 1:
    branch %8, b4, b5
  b4 in 1:
    step @14:5
    %10 int32 = add %3, int32 1 @15:14
    %11 int32 = call 0 classify(%10) @16:18
    %12 int32 = add %2, %11 @16:15
    jump b1(%12, %10)
  b5 in 0:
    jump b6(int32 0, %2)
  b6(%13 int32, %14 int32) in 3:
    step @18:5
    %15 bool = greater %13, int32 0
    branch %15, b7, b8
  b7 in 4:
    jump b9(%13)
  b8 in 4:
    jump b9(int32 10)
  b9(%17 int32) in 3:
    %18 int32 = add %14, %17 @19:15
    jump b10
  b10 in 3:
    %19 int32 = wrapping_add %13, int32 1
    %21 bool = equal %13, int32 2
    branch %21, b11, b6(%19, %18)
  b11 in 0:
    return %18
)dump",
                                            "branches and loops, optimized"));
    const char *chain = "main :: function() int {\n    total := 0\n    outer: for index in 0 ..< 3 {\n        defer { total += 100 }\n        for inner in 0 ..< 3 {\n"
                        "            if inner == 1 {\n                continue outer\n            }\n            total += 1\n        }\n    }\n    return total\n}\n";
    PYCO_SCRIPT_CHECK(context, _dumps_after(context, chain, ir::pass_t::dead_code, R"dump(function 0 main () -> (int32) @1:1
  region 0 function, header b0
  region 1 loop in 0, header b1, body b1, continue b9, merge b10
  region 2 loop in 1, header b2, body b2, continue b5, merge b6, exits defer
  region 3 selection in 2, header b2, merge b4, exits defer
  b0 in 0:
    jump b1(int32 0, int32 0)
  b1(%2 int32, %3 int32) in 1:
    step @3:12
    jump b2(int32 0, %3)
  b2(%4 int32, %5 int32) in 2:
    step @5:9
    %7 bool = equal %4, int32 1
    branch %7, b3, b4
  b3 in 3:
    jump b7(uint32 3, %5)
  b4 in 2:
    %9 int32 = add %5, int32 1 @9:19
    jump b5
  b5 in 2:
    %10 int32 = wrapping_add %4, int32 1
    %12 bool = less %10, int32 3
    branch %12, b2(%10, %9), b6
  b6 in 1:
    jump b7(uint32 0, %9)
  b7(%14 uint32, %15 int32) in 1, cleanup, dispatch:
    %17 int32 = add %15, int32 100 @4:23
    switch %14, uint32 0: b8, else: b9
  b8 in 1:
    jump b9
  b9 in 1:
    %18 int32 = wrapping_add %2, int32 1
    %19 bool = less %18, int32 3
    branch %19, b1(%18, %17), b10
  b10 in 0:
    return %17
)dump",
                                            "a defer chain, optimized"));
}

void optimize_verifies_after_each_pass(test::context_t *context)
{
    // R6: `twice`'s sum given a bool result, which no pass looks at, since its operand is the function's parameter, so
    // the verifier after the first pass stops `optimize`, naming that pass before its own text.
    const char *text = "twice :: function(value int) int {\n    return value + value\n}\n\nmain :: function() int {\n    return twice(2)\n}\n";
    built_program_t built = {};
    build_text(context->allocator, text, &built);
    core::string_builder_t message = {.bytes = {.allocator = context->allocator}};
    PYCO_SCRIPT_REQUIRE(context, built.built && ir::optimize(&built.ir, 0, &message) == ir::verified_t::held && message.bytes.count == 0);
    destroy(&built);
    build_text(context->allocator, text, &built);
    PYCO_SCRIPT_REQUIRE(context, built.built);
    ir::function_t *twice = &built.ir.functions.data[0];
    uint32_t add = 0;
    while (add < twice->instructions.count && twice->instructions.data[add].opcode != ir::opcode_t::add)
    {
        add++;
    }
    PYCO_SCRIPT_REQUIRE(context, add < twice->instructions.count);
    twice->values.data[twice->instructions.data[add].first_result].type = ir::TYPE_BOOL;
    uint32_t at = 0;
    bool named = ir::optimize(&built.ir, 0, &message) == ir::verified_t::violated && core::starts_with(core::view(&message), core::text("after the constants pass: ")) &&
                 core::find(core::view(&message), core::text("its operands and its result are not of one type its operation takes"), &at);
    if (!named)
    {
        printf("optimize after a violation: %.*s\n", static_cast<int>(message.bytes.count), message.bytes.data);
    }
    PYCO_SCRIPT_CHECK(context, named);
    core::destroy(&message.bytes);
    destroy(&built);
}

// Every pass has something to do in each function: folds, a loop whose body goes, a selection dissolved, merges, two
// parameters that are copies, and an unread join.
static const char *const REFUSED = "keep :: function(value int, limit int) int {\n    kept := value\n    count := 0\n    while count < limit {\n        if count == 1 {\n            kept = value\n        }\n"
                                   "        count++\n    }\n    unread := 0\n    if limit > 0 {\n        unread = 1\n    }\n    return kept\n}\n\n"
                                   "main :: function() int {\n    small := 3\n    large := small * 4 + 1\n    total := 0\n    while total > 0 {\n        total--\n    }\n    if large > 10 {\n"
                                   "        total = keep(large, 2)\n    }\n    return total\n}\n";

void a_refused_pass_leaves_the_function_as_it_was(test::context_t *context)
{
    // D8, R9: under a refusal sweep of each pass on each function, the passes before it run whole, a pass either
    // completes, giving what it gives with nothing refused, or is refused with the function as it was, which still
    // verifies; and nothing leaks. The sweep goes on until the pass is whole.
    for (uint32_t pass = 0; pass < ir::PASS_COUNT; pass++)
    {
        for (uint32_t function = 0; function < 2; function++)
        {
            core::string_builder_t expected = {.bytes = {.allocator = context->allocator}};
            bool clean = true;
            uint64_t refused = 0; // 0: nothing refused, for what the pass gives whole
            for (; refused < 4000 && clean; refused++)
            {
                core::tracking_allocator_t tracking = {.parent = context->allocator};
                built_program_t built = {};
                build_text(core::allocator_of(&tracking), REFUSED, &built);
                for (uint32_t before = 0; before < pass && built.built; before++)
                {
                    PYCO_SCRIPT_UNUSED(run_pass_on(&built, static_cast<ir::pass_t>(before)));
                }
                core::string_builder_t was = {.bytes = {.allocator = context->allocator}};
                core::string_builder_t now = {.bytes = {.allocator = context->allocator}};
                core::string_builder_t message = {.bytes = {.allocator = context->allocator}};
                clean = built.built && ir::dump_function(&built.ir, &built.model, &built.interner, &built.registry, function, &was);
                tracking.fail_at = refused == 0 ? 0 : core::allocation_count(&tracking) + refused;
                bool passed = clean && ir::run_pass(&built.ir, function, static_cast<ir::pass_t>(pass));
                tracking.fail_at = 0;
                clean = clean && ir::verify(&built.ir, function, &message) == ir::verified_t::held && ir::dump_function(&built.ir, &built.model, &built.interner, &built.registry, function, &now);
                if (refused == 0)
                {
                    clean = clean && passed && core::append(&expected, core::view(&now));
                }
                else
                {
                    clean = clean && core::equal(core::view(&now), core::view(passed ? &expected : &was));
                }
                core::destroy(&message.bytes);
                core::destroy(&now.bytes);
                core::destroy(&was.bytes);
                destroy(&built);
                clean = clean && core::live_count(&tracking) == 0 && core::error_count(&tracking) == 0;
                core::destroy(&tracking);
                if (refused > 0 && passed)
                {
                    break;
                }
            }
            if (!clean || refused < 2 || refused >= 4000)
            {
                core::string_view_t name = ir::pass_name(static_cast<ir::pass_t>(pass));
                printf("the %.*s pass on function %u: %s after %llu refusals\n", static_cast<int>(name.length), name.data, function, clean ? "whole too soon or never" : "not clean", static_cast<unsigned long long>(refused));
            }
            PYCO_SCRIPT_CHECK(context, clean && refused >= 2 && refused < 4000);
            core::destroy(&expected.bytes);
        }
    }
}

void one_functions_passes_leave_nothing_to_the_next(test::context_t *context)
{
    // The passes over one function share their scratch and a body to make it anew in (008/02 S11): a smaller function
    // optimized after a larger one, whose optimizing was refused at each request in turn, or at none, gives what it
    // gives alone, and the larger one still verifies.
    static const char *const WIDE = "wide :: function(n int) int {\n    t := n\n    for i in 0 ..< n {\n        if i % 3 == 0 { t += i * n } else { t -= i * n + 1 }\n        t = t * 3 + n * 5 + i * 7\n        t = wrapping_add(t, i * n)\n    }\n    return t\n}\n\n"
                                    "main :: function() int {\n    small := 3\n    if small > 10 { return 7 }\n    return wide(small)\n}\n";
    core::string_builder_t alone = {.bytes = {.allocator = context->allocator}};
    built_program_t built = {};
    build_text(context->allocator, WIDE, &built);
    PYCO_SCRIPT_REQUIRE(context, built.built && ir::optimize(&built.ir, 1, &built.violation) == ir::verified_t::held && ir::dump_function(&built.ir, &built.model, &built.interner, &built.registry, 1, &alone));
    destroy(&built);
    uint64_t refused = 0;
    bool clean = true;
    bool whole = false;
    for (; refused < 4000 && clean && !whole; refused++)
    {
        core::tracking_allocator_t tracking = {.parent = context->allocator};
        core::string_builder_t now = {.bytes = {.allocator = context->allocator}};
        core::string_builder_t message = {.bytes = {.allocator = context->allocator}};
        build_text(core::allocator_of(&tracking), WIDE, &built);
        clean = built.built && built.ir.functions.data[0].instructions.count > built.ir.functions.data[1].instructions.count;
        tracking.fail_at = refused == 0 ? 0 : core::allocation_count(&tracking) + refused;
        const ir::verified_t larger = clean ? ir::optimize(&built.ir, 0, &message) : ir::verified_t::violated;
        tracking.fail_at = 0;
        whole = refused > 0 && larger == ir::verified_t::held;
        clean = clean && larger != ir::verified_t::violated && ir::verify(&built.ir, 0, &message) == ir::verified_t::held && ir::optimize(&built.ir, 1, &message) == ir::verified_t::held &&
                ir::dump_function(&built.ir, &built.model, &built.interner, &built.registry, 1, &now) && core::equal(core::view(&now), core::view(&alone));
        core::destroy(&message.bytes);
        core::destroy(&now.bytes);
        destroy(&built);
        clean = clean && core::live_count(&tracking) == 0 && core::error_count(&tracking) == 0;
        core::destroy(&tracking);
    }
    if (!clean || !whole)
    {
        printf("after %llu refusals: %s\n", static_cast<unsigned long long>(refused), clean ? "never whole" : "not clean");
    }
    PYCO_SCRIPT_CHECK(context, clean && whole);
    core::destroy(&alone.bytes);
}
