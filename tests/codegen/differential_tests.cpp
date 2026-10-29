// tests/codegen/differential_tests.cpp - programs run on bytecode by the evaluator and on the IR by the interpreter, at
// O0 and optimized, alike (plans/003 07 R10): each family of operations, branches fused and not, constants in and out
// of loops, calls with several results and write-backs, recursion, the defer chain's switch, traps at their ranges,
// integer bit casts, the shapes each of selection's and emission's rules makes (immediates past 15 bits and on the
// left, a comparison read twice, a return from registers apart, an empty block's renames), and the host's limits; and
// a branch whose two edges go to one block, built by hand, since the IR allows it and no M3 source makes one.

#include "programs.h"

#include <stdio.h>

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
            evaluator::outcome_t outcome = {.allocator = context->allocator};
            alike = interpreter::run(&built.ir, index, {.data = arguments, .count = 3}, limits, &expected) == interpreter::ran_t::ran &&
                    evaluator::run(bytecode::program(&program), index, {.data = arguments, .count = 3}, {.recursion_limit = limits.recursion_limit, .step_budget = limits.step_budget}, &outcome) == evaluator::ran_t::ran &&
                    differential::same(&expected, &outcome, &message) && expected.results.count == 1 && static_cast<int32_t>(expected.results.data[0]) == shared.results[truth] &&
                    differential::vm_alike(context->allocator, &program, index, {.data = arguments, .count = 3}, {.recursion_limit = limits.recursion_limit, .step_budget = limits.step_budget}, &outcome, &message) ==
                        differential::compared_t::alike;
            interpreter::destroy(&expected);
            evaluator::destroy(&outcome);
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
