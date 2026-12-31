// tests/ir/verifier_tests.cpp - the IR's verifier (plans/003 06 R6): it passes what the builder makes, and each rule
// fails on IR broken in that one way, naming the rule. Each case builds the program afresh, breaks one thing, and
// holds the first violation's text to the rule's.

#include "programs.h"

#include <stdio.h>
#include <string.h>

using namespace pyco_script;

// A function with a selection that returns, and a caller with a loop whose body holds a `defer`, and a `break` and a
// `continue` through it, so its chain ends in a `switch` of two cases; a call, an `assert` and a trapping conversion.
static const char PROGRAM[] = "helper :: function(value int) int {\n    if value > 100 {\n        return 0\n    }\n    return value + 1\n}\n\n"
                              "main :: function() int8 {\n    total := 0\n    while total < 10 {\n        defer { total += 1 }\n        if total > 5 {\n            break\n        }\n        if total == 3 {\n            continue\n        }\n"
                              "        total = helper(total)\n    }\n    assert(total > 0)\n    return int8(total)\n}\n";

enum class _broken_t : uint32_t
{
    terminator,
    operand,
    operand_type,
    arguments,
    dominance,
    reachability,
    exit,
    return_exit,
    step_missing,
    step_elsewhere,
    constant,
    trap,
    call,
    conversion,
    range,
    switch_case,
    switch_repeated,
    region_shape,
    header,
    block_region,     // a block's (`_check_blocks`), a violation and never a refusal (AQ382)
    slot_zero,        // a slot's (`_check_slots`), likewise
};

static uint32_t _find(const ir::function_t *function, ir::opcode_t opcode)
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

static uint32_t _region_of_kind(const ir::function_t *function, ir::region_kind_t kind, uint32_t after)
{
    for (uint32_t index = after + 1; index < function->regions.count; index++)
    {
        if (function->regions.data[index].kind == kind)
        {
            return index;
        }
    }
    return UINT32_MAX;
}

// Breaks `function` in one way; false when the program lacks what that needs.
static bool _break(ir::program_t *program, _broken_t broken)
{
    ir::function_t *helper = &program->functions.data[0];
    ir::function_t *main = &program->functions.data[1];
    switch (broken)
    {
    case _broken_t::terminator:
    {
        // main's entry ends in a jump; a step there leaves it with no terminator.
        ir::block_t &entry = main->blocks.data[0];
        main->instructions.data[entry.first_instruction + entry.instruction_count - 1].opcode = ir::opcode_t::step;
        return true;
    }
    case _broken_t::operand:
    {
        uint32_t add = _find(helper, ir::opcode_t::add);
        if (add == UINT32_MAX)
        {
            return false;
        }
        helper->operands.data[helper->instructions.data[add].first_operand] = {0};
        return true;
    }
    case _broken_t::operand_type:
    {
        uint32_t add = _find(main, ir::opcode_t::add);
        uint32_t less = _find(main, ir::opcode_t::less);
        if (add == UINT32_MAX || less == UINT32_MAX)
        {
            return false;
        }
        main->operands.data[main->instructions.data[add].first_operand] = {main->instructions.data[less].first_result};
        return true;
    }
    case _broken_t::arguments:
    {
        for (uint32_t edge = 0; edge < main->edges.count; edge++)
        {
            if (main->edges.data[edge].argument_count > 0)
            {
                main->edges.data[edge].argument_count--;
                return true;
            }
        }
        return false;
    }
    case _broken_t::dominance:
    {
        // helper's add reads its own result.
        uint32_t add = _find(helper, ir::opcode_t::add);
        if (add == UINT32_MAX)
        {
            return false;
        }
        helper->operands.data[helper->instructions.data[add].first_operand] = {helper->instructions.data[add].first_result};
        return true;
    }
    case _broken_t::reachability:
    {
        // The assert's branch taken to its trap both ways: the block after it is reached no more.
        uint32_t trap = _find(main, ir::opcode_t::trap);
        for (uint32_t instruction = 0; instruction < main->instructions.count && trap != UINT32_MAX; instruction++)
        {
            const ir::instruction_t &row = main->instructions.data[instruction];
            if (row.opcode == ir::opcode_t::branch && main->edges.data[row.first_edge + 1].target == main->instructions.data[trap].block)
            {
                main->edges.data[row.first_edge].target = main->instructions.data[trap].block;
                return true;
            }
        }
        return false;
    }
    case _broken_t::exit:
    {
        // The `if` in the loop's body, whose `break` enters the defer chain.
        uint32_t loop = _region_of_kind(main, ir::region_kind_t::loop, 0);
        uint32_t selection = loop == UINT32_MAX ? UINT32_MAX : _region_of_kind(main, ir::region_kind_t::selection, loop);
        if (selection == UINT32_MAX || main->regions.data[selection].exits == 0)
        {
            return false;
        }
        main->regions.data[selection].exits = 0;
        return true;
    }
    case _broken_t::return_exit:
    {
        uint32_t selection = _region_of_kind(helper, ir::region_kind_t::selection, 0);
        if (selection == UINT32_MAX)
        {
            return false;
        }
        helper->regions.data[selection].exits = 0;
        return true;
    }
    case _broken_t::step_missing:
    {
        // The loop's body taken to be another of its blocks, which starts with no step.
        uint32_t loop = _region_of_kind(main, ir::region_kind_t::loop, 0);
        for (uint32_t block = 0; block < main->blocks.count && loop != UINT32_MAX; block++)
        {
            if (main->blocks.data[block].region == loop && block != main->regions.data[loop].body && block != main->regions.data[loop].header)
            {
                main->regions.data[loop].body = block;
                return true;
            }
        }
        return false;
    }
    case _broken_t::step_elsewhere:
    {
        // The loop made a selection headed by the entry, so its step stands at no loop body's entry.
        uint32_t loop = _region_of_kind(main, ir::region_kind_t::loop, 0);
        if (loop == UINT32_MAX)
        {
            return false;
        }
        main->regions.data[loop].kind = ir::region_kind_t::selection;
        main->regions.data[loop].header = 0;
        return true;
    }
    case _broken_t::constant:
    {
        for (uint32_t value = 1; value < main->values.count; value++)
        {
            ir::value_row_t &row = main->values.data[value];
            if (row.kind == ir::value_kind_t::constant && ir::same(row.type, ir::TYPE_INT32))
            {
                row.bits = 1ull << 40;
                return true;
            }
        }
        return false;
    }
    case _broken_t::trap:
    {
        uint32_t trap = _find(main, ir::opcode_t::trap);
        if (trap == UINT32_MAX)
        {
            return false;
        }
        main->instructions.data[trap].immediate = static_cast<uint32_t>(ir::trap_t::integer_overflow);
        return true;
    }
    case _broken_t::call:
    {
        // main's own signature, of no parameters, in place of helper's one.
        uint32_t call = _find(main, ir::opcode_t::call);
        if (call == UINT32_MAX)
        {
            return false;
        }
        main->instructions.data[call].immediate = 1;
        return true;
    }
    case _broken_t::conversion:
    {
        // int32 to int8 may trap, so `convert`, which never does, does not hold it.
        uint32_t conversion = _find(main, ir::opcode_t::convert_checked);
        if (conversion == UINT32_MAX)
        {
            return false;
        }
        main->instructions.data[conversion].opcode = ir::opcode_t::convert;
        return true;
    }
    case _broken_t::range:
    {
        uint32_t add = _find(helper, ir::opcode_t::add);
        if (add == UINT32_MAX)
        {
            return false;
        }
        helper->instructions.data[add].range = {};
        return true;
    }
    case _broken_t::switch_case:
    {
        // A case that is the selector itself, no constant.
        uint32_t found = _find(main, ir::opcode_t::switch_branch);
        if (found == UINT32_MAX)
        {
            return false;
        }
        const ir::instruction_t &row = main->instructions.data[found];
        main->operands.data[row.first_operand + 1] = main->operands.data[row.first_operand];
        return true;
    }
    case _broken_t::switch_repeated:
    {
        // Two cases one constant.
        uint32_t found = _find(main, ir::opcode_t::switch_branch);
        if (found == UINT32_MAX || main->instructions.data[found].operand_count < 3)
        {
            return false;
        }
        const ir::instruction_t &row = main->instructions.data[found];
        main->operands.data[row.first_operand + 2] = main->operands.data[row.first_operand + 1];
        return true;
    }
    case _broken_t::region_shape:
    {
        // A selection headed by a block inside it.
        uint32_t selection = _region_of_kind(helper, ir::region_kind_t::selection, 0);
        for (uint32_t block = 0; block < helper->blocks.count && selection != UINT32_MAX; block++)
        {
            if (helper->blocks.data[block].region == selection)
            {
                helper->regions.data[selection].header = block;
                return true;
            }
        }
        return false;
    }
    case _broken_t::header:
    {
        // The assert's trap block put in the loop's `if`, whose header, in the loop's body, does not dominate it.
        uint32_t loop = _region_of_kind(main, ir::region_kind_t::loop, 0);
        uint32_t selection = loop == UINT32_MAX ? UINT32_MAX : _region_of_kind(main, ir::region_kind_t::selection, loop);
        uint32_t trap = _find(main, ir::opcode_t::trap);
        if (selection == UINT32_MAX || trap == UINT32_MAX)
        {
            return false;
        }
        main->blocks.data[main->instructions.data[trap].block].region = selection;
        return true;
    }
    case _broken_t::block_region:
        // helper's entry in a region past its regions.
        if (helper->blocks.count == 0)
        {
            return false;
        }
        helper->blocks.data[0].region = helper->regions.count;
        return true;
    case _broken_t::slot_zero:
        // helper's slot 0, none, made a local's.
        if (helper->slots.count == 0)
        {
            return false;
        }
        helper->slots.data[0].kind = ir::slot_kind_t::local;
        return true;
    }
    return false;
}

void the_verifier_finds_each_violation(test::context_t *context)
{
    struct row_t
    {
        _broken_t broken;
        const char *rule; // the violation's text names it
    };
    const row_t ROWS[] = {
        {_broken_t::terminator, "a block ends in exactly one terminator, its last instruction"},
        {_broken_t::operand, "an operand is no value"},
        {_broken_t::operand_type, "its operands and its result are not of one type its operation takes"},
        {_broken_t::arguments, "an edge passes another number of arguments than its target has parameters"},
        {_broken_t::dominance, "an operand's definition does not dominate it"},
        {_broken_t::reachability, "it is not reachable from the entry"},
        {_broken_t::exit, "an edge leaves a region that does not record it as an exit"},
        {_broken_t::return_exit, "a return leaves a region that does not record it"},
        {_broken_t::step_missing, "a loop body's entry does not start with its step"},
        {_broken_t::step_elsewhere, "a step stands elsewhere than at a loop body's entry"},
        {_broken_t::constant, "a constant's bits are not canonical for its type"},
        {_broken_t::trap, "a trap raises one its operation's row does not hold"},
        {_broken_t::call, "it passes or takes another number of values than its callee's signature"},
        {_broken_t::conversion, "it is no conversion its table holds"},
        {_broken_t::range, "an instruction that may trap has no range"},
        {_broken_t::switch_case, "a switch's cases are distinct constants of its selector's type"},
        {_broken_t::switch_repeated, "a switch's cases are distinct constants of its selector's type"},
        {_broken_t::region_shape, "a region is not shaped as its kind is"},
        {_broken_t::header, "a region it is in has a header that does not dominate it"},
        {_broken_t::block_region, "its region is out of range"},
        {_broken_t::slot_zero, "its slot 0 is not none"},
    };
    built_program_t built = {};
    build_text(context->allocator, PROGRAM, &built);
    PYCO_SCRIPT_REQUIRE(context, built.built && built.ir.functions.count == 2);
    destroy(&built);
    for (const row_t &row : ROWS)
    {
        build_text(context->allocator, PROGRAM, &built);
        bool broken = built.built && _break(&built.ir, row.broken);
        core::string_builder_t message = {.bytes = {.allocator = context->allocator}};
        // The first function not held is violated, never refused (AQ382: a value's, a block's or a slot's violation
        // came back as an allocator's refusal).
        ir::verified_t verified = ir::verify(&built.ir, 0, &message);
        verified = verified == ir::verified_t::held ? ir::verify(&built.ir, 1, &message) : verified;
        uint32_t at = 0;
        bool named = verified == ir::verified_t::violated && core::find(core::view(&message), core::text(row.rule), &at);
        if (!broken || !named)
        {
            printf("rule %u (%s): %s%.*s\n", static_cast<uint32_t>(row.broken), row.rule, broken ? "" : "not broken; ", static_cast<int>(message.bytes.count), message.bytes.data);
        }
        PYCO_SCRIPT_CHECK(context, broken && named);
        core::destroy(&message.bytes);
        destroy(&built);
    }
}

// The transcendentals' class is the float types (005/09 R2; float64 since 09-3, where it was `float32s`). `wave`'s
// float32 `sin` holds; made a float64's (its operand the parameter itself, its result a float64, and the conversion
// after it taking the float32 before it) it holds too; with its result alone made a float64, its operand and result
// differ, a violation.
static const char *const SINE = "import math\n\nwave :: function(x float64) float64 {\n    return float64(math.sin(float32(x)))\n}\n\n"
                                "main :: function() float64 {\n    return wave(2.0)\n}\n";

void a_transcendental_takes_the_float_types(test::context_t *context)
{
    for (uint32_t patched = 0; patched < 3; patched++)
    {
        built_program_t built = {};
        build_text(context->allocator, SINE, &built);
        PYCO_SCRIPT_REQUIRE(context, built.built);
        uint32_t found = UINT32_MAX;
        uint32_t sine = UINT32_MAX;
        for (uint32_t function = 0; function < built.ir.functions.count && found == UINT32_MAX; function++)
        {
            sine = _find(&built.ir.functions.data[function], ir::opcode_t::math_sin);
            found = sine == UINT32_MAX ? UINT32_MAX : function;
        }
        PYCO_SCRIPT_REQUIRE(context, found != UINT32_MAX);
        ir::function_t *wave = &built.ir.functions.data[found];
        ir::instruction_t *sin_row = &wave->instructions.data[sine];
        uint32_t before = UINT32_MAX;
        uint32_t after = UINT32_MAX;
        for (uint32_t index = 0; index < wave->instructions.count; index++)
        {
            const ir::instruction_t &row = wave->instructions.data[index];
            if (row.opcode == ir::opcode_t::convert && row.result_count == 1 && row.first_result == wave->operands.data[sin_row->first_operand]._value)
            {
                before = index;
            }
            if (row.opcode == ir::opcode_t::convert && row.operand_count == 1 && wave->operands.data[row.first_operand]._value == sin_row->first_result)
            {
                after = index;
            }
        }
        PYCO_SCRIPT_REQUIRE(context, before != UINT32_MAX && after != UINT32_MAX);
        if (patched == 1)
        {
            const ir::instruction_t &conversion = wave->instructions.data[before];
            wave->operands.data[sin_row->first_operand] = wave->operands.data[conversion.first_operand];
            wave->values.data[sin_row->first_result].type = ir::TYPE_FLOAT64;
            wave->operands.data[wave->instructions.data[after].first_operand] = {conversion.first_result};
        }
        if (patched == 2)
        {
            wave->values.data[sin_row->first_result].type = ir::TYPE_FLOAT64;
        }
        core::string_builder_t message = {.bytes = {.allocator = context->allocator}};
        ir::verified_t verified = ir::verify(&built.ir, found, &message);
        uint32_t at = 0;
        bool expected = patched == 2 ? verified == ir::verified_t::violated &&
                                           core::find(core::view(&message), core::text("its operands and its result are not of one type its operation takes"), &at)
                                     : verified == ir::verified_t::held;
        if (!expected)
        {
            const char *const FORMS[3] = {"", " of a float64", " to a float64"};
            printf("wave's sin%s: verified %u: %.*s\n", FORMS[patched], static_cast<uint32_t>(verified), static_cast<int>(message.bytes.count), message.bytes.data);
        }
        PYCO_SCRIPT_CHECK(context, expected);
        core::destroy(&message.bytes);
        destroy(&built);
    }
}

void a_refusal_is_no_violation(test::context_t *context)
{
    // D8, on 06-2's audit: under a refusal sweep, a refused run of the verifier or of `optimize` says it was refused,
    // with nothing in `message`, and a whole one says what it finds: sound IR held, IR broken in one way violated, and
    // sound IR optimized held. A refused `optimize` leaves IR that still verifies. Nothing leaks.
    const char *const FORMS[3] = {"verifying sound IR", "verifying broken IR", "optimizing"};
    for (uint32_t form = 0; form < 3; form++)
    {
        bool clean = true;
        uint64_t refused = 1;
        for (; refused < 4000 && clean; refused++)
        {
            core::tracking_allocator_t tracking = {.parent = context->allocator};
            built_program_t built = {};
            build_text(core::allocator_of(&tracking), PROGRAM, &built);
            clean = built.built && (form != 1 || _break(&built.ir, _broken_t::operand_type));
            core::string_builder_t message = {.bytes = {.allocator = context->allocator}};
            tracking.fail_at = core::allocation_count(&tracking) + refused;
            ir::verified_t verified = ir::verified_t::held;
            for (uint32_t function = 0; function < 2 && clean && verified == ir::verified_t::held; function++)
            {
                verified = form == 2 ? ir::optimize(&built.ir, function, &message) : ir::verify(&built.ir, function, &message);
            }
            bool whole = tracking.fail_at > core::allocation_count(&tracking);
            tracking.fail_at = 0;
            if (whole)
            {
                clean = clean && verified == (form == 1 ? ir::verified_t::violated : ir::verified_t::held) && (form == 1) == (message.bytes.count > 0);
            }
            else
            {
                clean = clean && verified == ir::verified_t::refused && message.bytes.count == 0;
            }
            for (uint32_t function = 0; function < 2 && clean && form == 2; function++)
            {
                clean = ir::verify(&built.ir, function, &message) == ir::verified_t::held;
            }
            if (!clean)
            {
                printf("%s, refusing allocation %llu from the start: verdict %u%s: %.*s\n", FORMS[form], static_cast<unsigned long long>(refused), static_cast<uint32_t>(verified), whole ? ", whole" : "",
                       static_cast<int>(message.bytes.count), message.bytes.data);
            }
            core::destroy(&message.bytes);
            destroy(&built);
            clean = clean && core::live_count(&tracking) == 0 && core::error_count(&tracking) == 0;
            core::destroy(&tracking);
            if (whole)
            {
                break;
            }
        }
        PYCO_SCRIPT_CHECK(context, clean && refused >= 2 && refused < 4000);
    }
}

// ---- dominance on random graphs ------------------------------------------------------------------------------------

// A function built by hand: `count` blocks, block i jumping to i + 1 or branching to i + 1 and a random block,
// forward or back, so every block is reached and dominance varies; the last returns. Block `defined` holds an `add`,
// and block `used` an `add` of its result, after it when the two are one block and `after`.
static void _random_function(ir::program_t *program, test::random_t *random, uint32_t count, uint32_t defined, uint32_t used, bool after, core::array_t<uint32_t> *successors)
{
    const allocator_t *allocator = program->allocator;
    ir::function_t function = {
        .symbol = {0},
        .file = 0,
        .name = {.start = {1}, .end = {2}},
        .signature = {.first_type = 0, .parameter_count = 0, .result_count = 0, .write_back_count = 0},
        .built = true,
    };
    ir::_empty_body(&function, allocator, 0);
    source::range_t range = {.start = {1}, .end = {2}};
    bool kept = core::push(&function.values, ir::value_row_t{}) && core::push(&function.values, ir::value_row_t{.kind = ir::value_kind_t::constant, .type = ir::TYPE_INT32, .owner = 0, .index = 0, .bits = 1}) &&
                core::push(&function.values, ir::value_row_t{.kind = ir::value_kind_t::constant, .type = ir::TYPE_BOOL, .owner = 0, .index = 0, .bits = 1}) &&
                core::push(&function.regions, ir::region_t{.kind = ir::region_kind_t::function, .parent = 0, .header = 0, .merge = ir::NO_BLOCK, .body = ir::NO_BLOCK, .continue_target = ir::NO_BLOCK, .exits = 0});
    const ir::value_t one = {1};
    const ir::value_t truth = {2};
    // The value `defined` gives: its add's result, numbered once its instruction is made.
    ir::value_t result = {0};
    // The use's instruction, whose operand is set once the definition's result is known.
    uint32_t use = UINT32_MAX;
    core::clear(successors);
    for (uint32_t block = 0; block < count && kept; block++)
    {
        kept = core::push(&function.blocks, ir::block_t{.first_parameter = 0, .parameter_count = 0, .first_instruction = function.instructions.count, .instruction_count = 0, .region = 0, .flags = 0});
        // The definition and the use, in the order asked when they share the block.
        for (uint32_t place = 0; place < 2 && kept; place++)
        {
            bool defines = block == defined && (place == 0) == (block != used || after);
            bool uses = block == used && !defines && (block != defined || (place == 0) != after);
            if (!defines && !uses)
            {
                continue;
            }
            uint32_t instruction = function.instructions.count;
            uint32_t first_operand = function.operands.count;
            kept = core::push(&function.operands, defines ? one : result) && core::push(&function.operands, one);
            uint32_t first_result = function.values.count;
            kept = kept && core::push(&function.values, ir::value_row_t{.kind = ir::value_kind_t::result, .type = ir::TYPE_INT32, .owner = instruction, .index = 0, .bits = 0});
            kept = kept && core::push(&function.instructions, ir::instruction_t{.opcode = ir::opcode_t::add, .block = block, .first_operand = first_operand, .operand_count = 2, .first_result = first_result, .result_count = 1, .first_edge = 0, .edge_count = 0, .immediate = 0, .range = range});
            if (defines)
            {
                result = {first_result};
            }
            else
            {
                use = instruction;
            }
            function.blocks.data[block].instruction_count++;
        }
        // The terminator: the last block returns, and every other one goes on to the next, and maybe elsewhere too.
        uint32_t first_edge = function.edges.count;
        uint32_t other = test::below(random, count);
        bool branches = block + 1 < count && test::below(random, 3) != 0;
        ir::opcode_t opcode = block + 1 == count ? ir::opcode_t::return_values : (branches ? ir::opcode_t::branch : ir::opcode_t::jump);
        uint32_t first_operand = function.operands.count;
        if (branches)
        {
            kept = kept && core::push(&function.operands, truth);
        }
        if (block + 1 < count)
        {
            kept = kept && core::push(&function.edges, ir::edge_t{.target = block + 1, .first_argument = 0, .argument_count = 0}) && core::push(successors, block * count + block + 1);
        }
        if (branches)
        {
            kept = kept && core::push(&function.edges, ir::edge_t{.target = other, .first_argument = 0, .argument_count = 0}) && core::push(successors, block * count + other);
        }
        uint32_t edges = function.edges.count - first_edge;
        kept = kept && core::push(&function.instructions, ir::instruction_t{.opcode = opcode, .block = block, .first_operand = first_operand, .operand_count = branches ? 1u : 0u, .first_result = 0, .result_count = 0, .first_edge = first_edge, .edge_count = edges, .immediate = 0, .range = range});
        function.blocks.data[block].instruction_count++;
    }
    // The use reads the definition's result, whichever came first.
    if (kept && use != UINT32_MAX)
    {
        function.operands.data[function.instructions.data[use].first_operand] = result;
    }
    PYCO_SCRIPT_UNUSED(kept && core::push(&program->functions, function));
}

// Whether `defined` dominates `used`: no path from the entry reaches `used` without passing `defined`.
static bool _dominates_by_search(uint32_t count, uint32_t defined, uint32_t used, const core::array_t<uint32_t> *successors, core::array_t<uint32_t> *stack)
{
    if (defined == 0 || defined == used)
    {
        return true;
    }
    core::array_t<uint8_t> seen = {.allocator = stack->allocator};
    bool kept = core::resize(&seen, count);
    for (uint32_t block = 0; block < count && kept; block++)
    {
        seen.data[block] = block == defined ? 1 : 0;
    }
    core::clear(stack);
    kept = kept && core::push(stack, 0u);
    if (kept)
    {
        seen.data[0] = 1;
    }
    bool reached = false;
    while (kept && stack->count > 0 && !reached)
    {
        uint32_t block = stack->data[--stack->count];
        reached = block == used;
        for (uint32_t index = 0; index < successors->count && kept; index++)
        {
            uint32_t from = successors->data[index] / count;
            uint32_t to = successors->data[index] % count;
            if (from == block && !seen.data[to])
            {
                seen.data[to] = 1;
                kept = core::push(stack, to);
            }
        }
    }
    core::destroy(&seen);
    return !reached;
}

void the_verifier_judges_dominance_on_random_graphs(test::context_t *context)
{
    // The verifier's dominators against a search that removes the definition's block (AM1): a use is accepted
    // exactly when its definition's block dominates its own, or stands before it in one block, on random graphs of
    // forward and back edges.
    test::random_t random = {.state = test::seed(context)};
    uint32_t iterations = test::iterations(context, 2000);
    core::array_t<uint32_t> successors = {.allocator = context->allocator};
    core::array_t<uint32_t> stack = {.allocator = context->allocator};
    uint32_t wrong = 0;
    uint32_t dominated = 0;
    for (uint32_t iteration = 0; iteration < iterations; iteration++)
    {
        ir::program_t program = {.allocator = context->allocator, .functions = {.allocator = context->allocator}, .types = {.allocator = context->allocator}, .modes = {.allocator = context->allocator}, .module_paths = {.allocator = context->allocator}, ._by_symbol = {.allocator = context->allocator}, .entry = -1};
        uint32_t count = 2 + test::below(&random, 40);
        uint32_t defined = test::below(&random, count);
        uint32_t used = test::below(&random, count);
        bool after = test::below(&random, 2) == 0;
        _random_function(&program, &random, count, defined, used, after, &successors);
        PYCO_SCRIPT_REQUIRE(context, program.functions.count == 1);
        bool expected = defined == used ? after : _dominates_by_search(count, defined, used, &successors, &stack);
        core::string_builder_t message = {.bytes = {.allocator = context->allocator}};
        bool accepted = ir::verify(&program, 0, &message) == ir::verified_t::held;
        if (accepted != expected)
        {
            if (wrong++ == 0)
            {
                printf("%u blocks, defined in b%u, used in b%u%s: expected %s, verified %s: %.*s\n", count, defined, used, defined == used ? (after ? " after it" : " before it") : "", expected ? "valid" : "invalid", accepted ? "valid" : "invalid",
                       static_cast<int>(message.bytes.count), message.bytes.data);
            }
        }
        dominated += expected ? 1 : 0;
        core::destroy(&message.bytes);
        ir::destroy(&program);
    }
    // Both answers come up often enough to be tested.
    PYCO_SCRIPT_CHECK(context, wrong == 0 && dominated > iterations / 8 && dominated < iterations - iterations / 8);
    core::destroy(&successors);
    core::destroy(&stack);
}

void constants_hold_their_leaves_exactly(test::context_t *context)
{
    // The program's leaves partitioned exactly by its struct constants' own and its arrays', each a run in the order
    // made (005/06-2b, the gap a fixed value read as one leaf showed: `world { cells [4096]tile, n }` a constant of two
    // leaves passed, and the run read the leaves past it). Sound IR holds; a leaf past every run, the last run moved
    // by one, a constant short of a leaf, and the first run moved by one onto the next (the runs' end still the
    // leaves', so only the partition sees it) are each violated.
    const char *const TEXT = "point :: struct { x int = 1, y int = 2, items []int = [3, 4] }\n\nmain :: function() int {\n    p := point{}\n    return p.x + p.items.length()\n}\n";
    for (uint32_t trial = 0; trial < 5; trial++)
    {
        built_program_t built = {};
        build_text(context->allocator, TEXT, &built);
        PYCO_SCRIPT_REQUIRE(context, built.built && built.ir.constants.count == 1 && built.ir.arrays.count == 1);
        ir::program_t *ir = &built.ir;
        uint32_t last = ir->constants.count - 1;
        switch (trial)
        {
        case 1:
            PYCO_SCRIPT_REQUIRE(context, core::push(&ir->leaves, uint64_t{0}));
            break;
        case 2:
            ir->constants.data[last].first_leaf++;
            break;
        case 3:
            ir->leaves.count--;
            break;
        case 4:
            // Two runs, `point`'s and its array's: the one at leaf 0 moved onto the other.
            if (ir->constants.data[0].first_leaf == 0)
            {
                ir->constants.data[0].first_leaf++;
            }
            else
            {
                PYCO_SCRIPT_REQUIRE(context, ir->arrays.data[0].first_leaf == 0);
                ir->arrays.data[0].first_leaf++;
            }
            break;
        default:
            break;
        }
        core::string_builder_t message = {.bytes = {.allocator = context->allocator}};
        ir::verified_t verified = ir::verify_program(ir, &message);
        bool held = trial == 0 ? verified == ir::verified_t::held : verified == ir::verified_t::violated && message.bytes.count > 0;
        if (!held)
        {
            printf("constants' leaves, trial %u: verified %u, %.*s\n", trial, static_cast<uint32_t>(verified), static_cast<int>(message.bytes.count), message.bytes.data);
        }
        PYCO_SCRIPT_CHECK(context, held);
        core::destroy(&message.bytes);
        destroy(&built);
    }
}

void references_name_fields_of_leaves(test::context_t *context)
{
    // AQ190: a field of no leaves shares its first leaf with the next field, so no reference can name it; the builder
    // holds none for it (codegen writes its zeros from its type) and the verifier refuses one. `holder`'s `cells` is
    // 2,000 bytes of no leaf beside `n`: as built, no reference; given a zero reference to `cells`, violated.
    const char *const TEXT = "holder :: struct { cells [2000][0]int, n int = 4 }\n\nmain :: function() int {\n    first := holder{}\n    return first.cells.length() + first.n\n}\n";
    for (uint32_t trial = 0; trial < 2; trial++)
    {
        built_program_t built = {};
        build_text(context->allocator, TEXT, &built);
        PYCO_SCRIPT_REQUIRE(context, built.built && built.ir.constants.count == 1);
        ir::program_t *ir = &built.ir;
        ir::structure_constant_t &node = ir->constants.data[0];
        PYCO_SCRIPT_CHECK(context, node.reference_count == 0);
        if (trial == 1)
        {
            ir::type_t cells = ir->fields.data[ir::structure(ir, node.type).first_field];
            PYCO_SCRIPT_REQUIRE(context, ir::leaf_count(ir, cells) == 0 && core::push(&ir->constant_references, ir::constant_reference_t{.leaf = 0, .constant = ir::CONSTANT_ZERO, .type = cells}));
            node.first_reference = ir->constant_references.count - 1;
            node.reference_count = 1;
        }
        core::string_builder_t message = {.bytes = {.allocator = context->allocator}};
        ir::verified_t verified = ir::verify_program(ir, &message);
        bool held = trial == 0 ? verified == ir::verified_t::held : verified == ir::verified_t::violated;
        if (!held)
        {
            printf("references of no leaves, trial %u: verified %u, %.*s\n", trial, static_cast<uint32_t>(verified), static_cast<int>(message.bytes.count), message.bytes.data);
        }
        PYCO_SCRIPT_CHECK(context, held);
        core::destroy(&message.bytes);
        destroy(&built);
    }
}

void references_name_elements(test::context_t *context)
{
    // AQ589: a fixed array's row has one field for all its elements, and a reference to any but the first was found in
    // no field, so a constant list of structs past the inline bytes was refused. As built, held: an element's node
    // between two zero ones. Violated: the node a leaf past its element's first, no reference after it, so only the
    // element it does not start is wrong; and that leaf with the type of the element's own array, which starts at the
    // next one.
    const char *const TEXT = "set :: struct { depth int, tiles [300]int }\n\nsets :: struct { all [3]set }\n\nSETS :: sets { .all = [set{}, set { .depth = 4 }, set{}] }\n\nmain :: function() int {\n    at := 1\n    return SETS.all[at].depth\n}\n";
    for (uint32_t trial = 0; trial < 3; trial++)
    {
        built_program_t built = {};
        build_text(context->allocator, TEXT, &built);
        PYCO_SCRIPT_REQUIRE(context, built.built);
        ir::program_t *ir = &built.ir;
        ir::structure_constant_t *holder = nullptr;
        ir::constant_reference_t *held = nullptr;
        for (uint32_t constant = 0; constant < ir->constants.count; constant++)
        {
            ir::structure_constant_t &node = ir->constants.data[constant];
            holder = node.reference_count == 3 ? &node : holder;
            held = node.reference_count == 3 ? &ir->constant_references.data[node.first_reference + 1] : held;
        }
        PYCO_SCRIPT_REQUIRE(context, held != nullptr && held->constant != ir::CONSTANT_ZERO && held->leaf == ir::leaf_count(ir, held->type));
        if (trial == 1)
        {
            held->leaf++;
            holder->reference_count = 2;
        }
        else if (trial == 2)
        {
            held->type = ir->fields.data[ir::structure(ir, held->type).first_field + 1];
            held->constant = ir::CONSTANT_ZERO;
        }
        core::string_builder_t message = {.bytes = {.allocator = context->allocator}};
        ir::verified_t verified = ir::verify_program(ir, &message);
        uint32_t at = 0;
        bool named = core::find(core::view(&message), core::text("its references are not its fields held apart"), &at);
        bool right = trial == 0 ? verified == ir::verified_t::held : verified == ir::verified_t::violated && named;
        if (!right)
        {
            printf("references of elements, trial %u: verified %u, %.*s\n", trial, static_cast<uint32_t>(verified), static_cast<int>(message.bytes.count), message.bytes.data);
        }
        PYCO_SCRIPT_CHECK(context, right);
        core::destroy(&message.bytes);
        destroy(&built);
    }
}

// ---- an element's pin (plans/005-data 06 R4, R43) ----------------------------------------------------------------

// The element_reference instructions of `function`, in order: the `which`th's index, or UINT32_MAX.
static uint32_t _binding(const ir::function_t *function, uint32_t which)
{
    for (uint32_t index = 0; index < function->instructions.count; index++)
    {
        if (function->instructions.data[index].opcode == ir::opcode_t::element_reference && which-- == 0)
        {
            return index;
        }
    }
    return UINT32_MAX;
}

// The first `opcode` whose access `access` is a whole slot of the first binding's array's type other than that array,
// retargeted to the array: a write, a copy or a pass of another array made one of the array a reference is bound in.
static bool _retarget(ir::function_t *function, ir::opcode_t opcode, uint32_t access)
{
    uint32_t binding = _binding(function, 0);
    if (binding == UINT32_MAX)
    {
        return false;
    }
    uint32_t array = function->accesses.data[function->instructions.data[binding].first_access + 1].slot;
    for (uint32_t index = 0; index < function->instructions.count; index++)
    {
        const ir::instruction_t &row = function->instructions.data[index];
        if (row.opcode != opcode || access >= row.access_count)
        {
            continue;
        }
        ir::access_t &taken = function->accesses.data[row.first_access + access];
        if (taken.slot != array && taken.index_count == 0 && ir::same(function->slots.data[taken.slot].type, function->slots.data[array].type))
        {
            taken.slot = array;
            return true;
        }
    }
    return false;
}

// Every access of the second binding's element slot made the first's: one slot bound at two bindings.
static bool _one_slot(ir::function_t *function)
{
    uint32_t first = _binding(function, 0);
    uint32_t second = _binding(function, 1);
    if (first == UINT32_MAX || second == UINT32_MAX)
    {
        return false;
    }
    uint32_t kept = function->accesses.data[function->instructions.data[first].first_access].slot;
    uint32_t replaced = function->accesses.data[function->instructions.data[second].first_access].slot;
    for (uint32_t index = 0; index < function->accesses.count; index++)
    {
        function->accesses.data[index].slot = function->accesses.data[index].slot == replaced ? kept : function->accesses.data[index].slot;
    }
    return kept != replaced;
}

void the_verifier_holds_an_elements_pin(test::context_t *context)
{
    // R43's pin in the IR: from an element's binding to its slot's last access, its array is never written, moved or
    // passed `&mutable`, and under a writable binding never copied or passed `&`, under a read one never bound for
    // writing; a read, a read binding and a pass by `&` beside a read binding are allowed (`f(values[0], values)` to
    // two `&` parameters), and so is a further writable binding under a writable one (AQ623). Each
    // program verifies as built; each change of one access, or of one binding, then verifies or fails as the row says,
    // naming the rule. The changes reach a write in a block the element is live through, one after its last access, a
    // call's arguments, a binding under another, a nested element's outer array (its pin's chain), the bindings' own
    // rules, and an element slot written whole with its binding gone (only a binding writes one whole).
    enum class change_t : uint32_t
    {
        none,
        push,      // the first array_push_record's array
        copy,      // the first copy's source
        call,      // the first call's first struct argument
        bind,      // the second binding's array
        one_slot,  // the second binding's slot made the first's
        read_only, // the first binding's immediate made 0
        call_second, // the first call's second struct argument
        rebind,      // the first binding binds the second binding's slot
        slice,       // the first array_slice's source (AQ209)
        load_record, // the first array_load_record's array (AQ209)
        reversed,    // the first array_reversed's array (AQ209)
        filled,      // the first array_fill's array (plans/008-speed 06 V7)
    };
    struct row_t
    {
        const char *name;
        const char *text;
        change_t change;
        const char *rule; // nullptr: it verifies
    };
    static const char WRITES[] = "it writes, moves or passes by `&mutable` a place an element's reference pins";
    static const char BINDS[] = "it binds for writing a place an element's reference bound for reading pins";
    static const char COPIES[] = "it copies, or passes by `&`, a place a writable element's reference pins";
#define PYCO_SCRIPT_CELL "cell :: struct {\n    x int\n}\n\n"
#define PYCO_SCRIPT_CELLS "    cells := [cell{ .x = 1 }, cell{ .x = 2 }]\n    others := [cell{ .x = 3 }]\n    total := 0\n"
    const row_t ROWS[] = {
        {"a push under a read pin, in a block it is live through", PYCO_SCRIPT_CELL "main :: function() int {\n" PYCO_SCRIPT_CELLS "    for &c in cells {\n        if total > 100 {\n            others.push(cell{ .x = 4 })\n        }\n        total += c.x\n    }\n    return total + others.length()\n}\n", change_t::push, WRITES},
        {"a push after the element's last access", PYCO_SCRIPT_CELL "main :: function() int {\n" PYCO_SCRIPT_CELLS "    for &mutable c in cells {\n        c.x += 1\n        others.push(cell{ .x = 4 })\n    }\n    return cells[0].x + others.length()\n}\n", change_t::push, nullptr},
        {"a copy under a writable pin", PYCO_SCRIPT_CELL "main :: function() int {\n" PYCO_SCRIPT_CELLS "    for &mutable c in cells {\n        snapshot := others\n        c.x += snapshot.length()\n    }\n    return cells[0].x\n}\n", change_t::copy, COPIES},
        {"a copy under a read pin", PYCO_SCRIPT_CELL "main :: function() int {\n" PYCO_SCRIPT_CELLS "    for &c in cells {\n        snapshot := others\n        total += c.x + snapshot.length()\n    }\n    return total\n}\n", change_t::copy, nullptr},
        // AQ209: a row that retains the pinned storage is a copy, refused under a writable pin alone.
        {"a slice under a writable pin", PYCO_SCRIPT_CELL "main :: function() int {\n" PYCO_SCRIPT_CELLS "    for &mutable c in cells {\n        part := others[0 ..< 1]\n        c.x += part.length()\n    }\n    return cells[0].x\n}\n", change_t::slice, COPIES},
        {"a slice under a read pin", PYCO_SCRIPT_CELL "main :: function() int {\n" PYCO_SCRIPT_CELLS "    for &c in cells {\n        part := others[0 ..< 1]\n        total += c.x + part.length()\n    }\n    return total\n}\n", change_t::slice, nullptr},
        {"a record element loaded out under a writable pin", PYCO_SCRIPT_CELL "main :: function() int {\n" PYCO_SCRIPT_CELLS "    for &mutable c in cells {\n        o := others[0]\n        c.x += o.x\n    }\n    return cells[0].x\n}\n", change_t::load_record, COPIES},
        {"a record element loaded out under a read pin", PYCO_SCRIPT_CELL "main :: function() int {\n" PYCO_SCRIPT_CELLS "    for &c in cells {\n        o := others[0]\n        total += c.x + o.x\n    }\n    return total\n}\n", change_t::load_record, nullptr},
        {"a reversal under a writable pin", PYCO_SCRIPT_CELL "main :: function() int {\n" PYCO_SCRIPT_CELLS "    for &mutable c in cells {\n        r := others.reversed()\n        c.x += r.length()\n    }\n    return cells[0].x\n}\n", change_t::reversed, COPIES},
        {"a reversal under a read pin", PYCO_SCRIPT_CELL "main :: function() int {\n" PYCO_SCRIPT_CELLS "    for &c in cells {\n        r := others.reversed()\n        total += c.x + r.length()\n    }\n    return total\n}\n", change_t::reversed, nullptr},
        {"a fill under a read pin", PYCO_SCRIPT_CELL "main :: function() int {\n" PYCO_SCRIPT_CELLS "    for &c in cells {\n        others.fill(cell{ .x = 4 })\n        total += c.x\n    }\n    return total + others.length()\n}\n", change_t::filled, WRITES},
        {"a fill after the element's last access", PYCO_SCRIPT_CELL "main :: function() int {\n" PYCO_SCRIPT_CELLS "    for &mutable c in cells {\n        c.x += 1\n        others.fill(cell{ .x = 4 })\n    }\n    return cells[0].x + others.length()\n}\n", change_t::filled, nullptr},
        {"a pass by `&` under a writable pin", PYCO_SCRIPT_CELL "look :: function(&items []cell) int {\n    return items.length()\n}\n\nmain :: function() int {\n" PYCO_SCRIPT_CELLS "    for &mutable c in cells {\n        c.x += look(others)\n    }\n    return cells[0].x\n}\n", change_t::call, COPIES},
        {"a pass by `&` under a read pin", PYCO_SCRIPT_CELL "look :: function(&items []cell) int {\n    return items.length()\n}\n\nmain :: function() int {\n" PYCO_SCRIPT_CELLS "    for &c in cells {\n        total += c.x + look(others)\n    }\n    return total\n}\n", change_t::call, nullptr},
        {"a pass by `&mutable` beside a read element argument", PYCO_SCRIPT_CELL "both :: function(&mutable items []cell, &first cell) int {\n    return first.x + items.length()\n}\n\nmain :: function() int {\n" PYCO_SCRIPT_CELLS "    return both(&mutable others, cells[0])\n}\n", change_t::call, WRITES},
        {"an element and its array, both by `&`", PYCO_SCRIPT_CELL "both :: function(&first cell, &items []cell) int {\n    return first.x + items.length()\n}\n\nmain :: function() int {\n" PYCO_SCRIPT_CELLS "    return both(cells[0], cells) + others.length()\n}\n", change_t::none, nullptr},
        {"a writable binding under a read one", PYCO_SCRIPT_CELL "pair :: function(&first cell, &mutable second cell) int {\n    second.x += first.x\n    return second.x\n}\n\nmain :: function() int {\n" PYCO_SCRIPT_CELLS "    return pair(cells[0], &mutable others[0])\n}\n", change_t::bind, BINDS},
        {"two read bindings of one array", PYCO_SCRIPT_CELL "pair :: function(&first cell, &second cell) int {\n    return first.x + second.x\n}\n\nmain :: function() int {\n" PYCO_SCRIPT_CELLS "    return pair(cells[0], others[0])\n}\n", change_t::bind, nullptr},
        {"one element slot bound in two arrays", PYCO_SCRIPT_CELL "main :: function() int {\n" PYCO_SCRIPT_CELLS "    for &c in cells {\n        total += c.x\n    }\n    for &c in others {\n        total += c.x\n    }\n    return total\n}\n", change_t::one_slot, "an element slot is bound by more than one instruction"},
        {"one element slot bound twice to one place, for reading each time (AQ208)", PYCO_SCRIPT_CELL "main :: function() int {\n" PYCO_SCRIPT_CELLS "    for &c in cells {\n        total += c.x\n    }\n    for &c in cells {\n        total += c.x\n    }\n    return total + others.length()\n}\n", change_t::one_slot, "an element slot is bound by more than one instruction"},
        {"one element slot bound for reading and for writing", PYCO_SCRIPT_CELL "main :: function() int {\n" PYCO_SCRIPT_CELLS "    for &c in cells {\n        total += c.x\n    }\n    for &mutable c in cells {\n        c.x += total\n    }\n    return cells[0].x + others.length()\n}\n", change_t::one_slot, "an element slot is bound by more than one instruction"},
        {"a write through a read binding", PYCO_SCRIPT_CELL "main :: function() int {\n" PYCO_SCRIPT_CELLS "    for &mutable c in cells {\n        c.x = 5\n    }\n    return cells[0].x + others.length() + total\n}\n", change_t::read_only, "it writes through an element bound for reading"},
        {"a nested element's outer array passed by `&mutable`", PYCO_SCRIPT_CELL "pairs :: function(&first cell, &mutable rows [][]cell) int {\n    return first.x + rows.length()\n}\n\nmain :: function() int {\n    grid := [[cell{ .x = 1 }], [cell{ .x = 2 }]]\n    spare := [[cell{ .x = 3 }]]\n    return pairs(grid[0][0], &mutable spare)\n}\n", change_t::call_second, WRITES},
        {"an element slot written whole with no binding", PYCO_SCRIPT_CELL "main :: function() int {\n" PYCO_SCRIPT_CELLS "    for &mutable c in cells {\n        c = cell{ .x = 5 }\n        total += c.x\n    }\n    for &mutable d in others {\n        total += d.x\n    }\n    return total\n}\n", change_t::rebind, "it reads, or writes a field of, a slot no whole write of it dominates"},
    };
#undef PYCO_SCRIPT_CELL
#undef PYCO_SCRIPT_CELLS
    for (const row_t &row : ROWS)
    {
        for (uint32_t trial = 0; trial < 2; trial++)
        {
            built_program_t built = {};
            build_text(context->allocator, row.text, &built);
            if (!built.built || built.ir.functions.count == 0)
            {
                printf("%s: not built (compiled %d): %.*s\n", row.name, built.compiled ? 1 : 0, static_cast<int>(built.violation.bytes.count), built.violation.bytes.data);
                PYCO_SCRIPT_CHECK(context, false);
                destroy(&built);
                break;
            }
            ir::function_t *main = &built.ir.functions.data[built.ir.functions.count - 1];
            bool changed = trial == 0 || row.change == change_t::none;
            if (trial == 1)
            {
                switch (row.change)
                {
                case change_t::none:
                    break;
                case change_t::push:
                    changed = _retarget(main, ir::opcode_t::array_push_record, 0);
                    break;
                case change_t::copy:
                    changed = _retarget(main, ir::opcode_t::copy, 1);
                    break;
                case change_t::call:
                    changed = _retarget(main, ir::opcode_t::call, 0);
                    break;
                case change_t::call_second:
                    changed = _retarget(main, ir::opcode_t::call, 1);
                    break;
                case change_t::slice:
                    changed = _retarget(main, ir::opcode_t::array_slice, 1);
                    break;
                case change_t::load_record:
                    changed = _retarget(main, ir::opcode_t::array_load_record, 1);
                    break;
                case change_t::reversed:
                    changed = _retarget(main, ir::opcode_t::array_reversed, 1);
                    break;
                case change_t::filled:
                    changed = _retarget(main, ir::opcode_t::array_fill, 0);
                    break;
                case change_t::rebind:
                {
                    uint32_t first = _binding(main, 0);
                    uint32_t second = _binding(main, 1);
                    changed = first != UINT32_MAX && second != UINT32_MAX;
                    if (changed)
                    {
                        main->accesses.data[main->instructions.data[first].first_access].slot = main->accesses.data[main->instructions.data[second].first_access].slot;
                    }
                    break;
                }
                case change_t::bind:
                    changed = _binding(main, 1) != UINT32_MAX && _retarget(main, ir::opcode_t::element_reference, 1);
                    break;
                case change_t::one_slot:
                    changed = _one_slot(main);
                    break;
                case change_t::read_only:
                {
                    uint32_t binding = _binding(main, 0);
                    changed = binding != UINT32_MAX && main->instructions.data[binding].immediate == 1;
                    main->instructions.data[binding == UINT32_MAX ? 0 : binding].immediate = binding == UINT32_MAX ? main->instructions.data[0].immediate : 0;
                    break;
                }
                }
            }
            core::string_builder_t message = {.bytes = {.allocator = context->allocator}};
            ir::verified_t verified = ir::verify(&built.ir, built.ir.functions.count - 1, &message);
            const char *rule = trial == 0 ? nullptr : row.rule;
            uint32_t at = 0;
            bool held = changed && (rule == nullptr ? verified == ir::verified_t::held : verified == ir::verified_t::violated && core::find(core::view(&message), core::text(rule), &at));
            if (!held)
            {
                printf("%s, trial %u: %s verified %u, %.*s\n", row.name, trial, changed ? "" : "not changed;", static_cast<uint32_t>(verified), static_cast<int>(message.bytes.count), message.bytes.data);
            }
            PYCO_SCRIPT_CHECK(context, held);
            core::destroy(&message.bytes);
            destroy(&built);
        }
    }
}

// The two accesses a change moves: the first call's first and second, whichever kind of call it is.
static ir::instruction_t *_first_call(ir::function_t *function)
{
    for (uint32_t index = 0; index < function->instructions.count; index++)
    {
        ir::instruction_t &row = function->instructions.data[index];
        ir::form_t form = ir::operation_info(row.opcode).form;
        if ((form == ir::form_t::call || form == ir::form_t::call_indirect || form == ir::form_t::member_call) && row.access_count >= 2)
        {
            return &row;
        }
    }
    return nullptr;
}

// Every access of the second made span's slot made the first's: one slot two instructions make.
static bool _one_made(ir::function_t *function)
{
    uint32_t slots[2] = {UINT32_MAX, UINT32_MAX};
    uint32_t found = 0;
    for (uint32_t index = 0; index < function->instructions.count; index++)
    {
        const ir::instruction_t &row = function->instructions.data[index];
        if (row.opcode == ir::opcode_t::span_make && found < 2)
        {
            slots[found++] = function->accesses.data[row.first_access].slot;
        }
    }
    for (uint32_t index = 0; index < function->accesses.count && found == 2; index++)
    {
        function->accesses.data[index].slot = function->accesses.data[index].slot == slots[1] ? slots[0] : function->accesses.data[index].slot;
    }
    return found == 2 && slots[0] != slots[1];
}

void the_verifier_holds_a_calls_references_apart(test::context_t *context)
{
    // AQ623: a reference a call writes through lies in the place of no other of its references, and holds none: two
    // elements of one array one place, an element's fields apart by their paths, a made span its source's place. Each
    // program verifies as built, both arguments into one struct or one array where it can be written; then its second
    // reference is moved onto the first's place, or into it, and it fails unless both are read.
    enum class move_t : uint32_t
    {
        bind, // the second element's binding, to the first's array
        copy, // the second access made the first, slot and path
        path, // its path alone: another binding of the array, the same field
        slot, // its slot alone: a place inside the first's
        span, // the first made span's source, to the first element's array
        made, // the second made span's slot, the first's at every access
        whole, // the second access's slot, a struct result's, the first's at every access
        captured, // the second access, to the first field of the first's function value's captures
    };
    struct row_t
    {
        const char *name;
        const char *functions;
        const char *body; // main's, before its `return b.left.x`
        move_t move;
        bool held; // after the move too: neither is written
        const char *rule = nullptr; // another than the overlap's
    };
    static const char HEAD[] = "cell :: struct { x int }\n\nbox :: struct { left cell, right cell }\n\ncase_of :: struct { inner box, other cell }\n\nsteps :: interface { mix :: mutable function(&mutable other steps) int }\n\n"
                               "cell.mix :: mutable function(&mutable other steps) int {\n    this.x += 1\n    return this.x\n}\n\npair_of :: struct { first steps, second steps }\n\n";
    static const char LOCALS[] = "main :: function() int {\n    b := box{}\n    c := case_of{}\n    d := case_of{}\n    cells := [cell{ .x = 1 }, cell{ .x = 2 }]\n    others := [cell{ .x = 3 }]\n    boxes := [box{}, box{}]\n";
    static const char OVERLAP[] = "a call writes through a reference that overlaps another of its arguments";
    static const char WRITTEN[] = "two :: function(&mutable one cell, &mutable other cell) int {\n    one.x += 1\n    other.x += 2\n    return one.x + other.x\n}\n\n";
    static const char READ_FIRST[] = "two :: function(&one cell, &mutable other cell) int {\n    other.x += one.x\n    return other.x\n}\n\n";
    static const char READ_BOTH[] = "two :: function(&one cell, &other cell) int {\n    return one.x + other.x\n}\n\n";
    const row_t ROWS[] = {
        {"two elements of two arrays, both written", WRITTEN, "    b.left.x = two(&mutable cells[0], &mutable others[0])\n", move_t::bind, false},
        {"two fields of one struct, both written", WRITTEN, "    b.left.x = two(&mutable b.left, &mutable b.right)\n", move_t::copy, false},
        {"two fields of one struct, one written", READ_FIRST, "    b.left.x = two(b.left, &mutable b.right)\n", move_t::copy, false},
        {"two fields of one struct, both read", READ_BOTH, "    b.left.x = two(b.left, b.right)\n", move_t::copy, true},
        {"two fields of one element, both written", WRITTEN, "    b.left.x = two(&mutable boxes[0].left, &mutable boxes[0].right)\n", move_t::path, false},
        {"two fields of two elements of one array, one written", READ_FIRST, "    b.left.x = two(boxes[0].left, &mutable boxes[1].right)\n", move_t::path, false},
        {"two fields of one element, both read", READ_BOTH, "    b.left.x = two(boxes[0].left, boxes[0].right)\n", move_t::path, true},
        {"a cell inside another's box", "two :: function(&one box, &mutable other cell) int {\n    other.x += one.left.x\n    return other.x\n}\n\n", "    b.left.x = two(c.inner, &mutable d.inner.left)\n", move_t::slot, false},
        {"a box around another's cell", "two :: function(&mutable one cell, &other box) int {\n    one.x += other.left.x\n    return one.x\n}\n\n", "    b.left.x = two(&mutable c.inner.left, d.inner)\n", move_t::slot, false},
        {"a span of an array beside another's element", "two :: function(&mutable some span[cell], &mutable other cell) int {\n    some[0].x += 1\n    other.x += 2\n    return some[0].x + other.x\n}\n\n", "    b.left.x = two(&mutable cells[0 ..< 1], &mutable others[0])\n",
         move_t::span, false},
        {"a span's slot made by two instructions", "two :: function(&mutable some span[cell], &mutable other cell) int {\n    some[0].x += 1\n    other.x += 2\n    return some[0].x + other.x\n}\n\n",
         "    b.left.x = two(&mutable cells[0 ..< 1], &mutable others[0])\n    b.left.x += two(&mutable cells[1 ..< 2], &mutable others[0])\n", move_t::made, false, "a span's or a function value's slot is made by more than one instruction"},
        {"a member's receiver and its argument", "", "    p := pair_of { .first = cell { .x = 1 }, .second = cell { .x = 2 } }\n    b.left.x = p.first.mix(&mutable p.second)\n", move_t::copy, false},
        {"a struct by value and one written", "two :: function(one cell, &mutable other cell) int {\n    other.x += one.x\n    return other.x\n}\n\n", "    b.left.x = two(b.left, &mutable b.right)\n", move_t::copy, false},
        {"a function value and what it captured", "two :: function(work function(int) int, &mutable other cell) int {\n    other.x += work(1)\n    return other.x\n}\n\n",
         "    held := cell { .x = 4 }\n    b.left.x = two(function(n int) int { return held.x + n }, &mutable b.right)\n", move_t::captured, false},
        {"a struct result and an argument", "two :: function(&one cell) cell {\n    return cell { .x = one.x + 1 }\n}\n\n", "    given := cell { .x = 3 }\n    taken := two(given)\n    b.left.x = taken.x\n", move_t::whole, false},
    };
    for (const row_t &row : ROWS)
    {
        core::string_builder_t text = {.bytes = {.allocator = context->allocator}};
        PYCO_SCRIPT_REQUIRE(context, core::append(&text, core::text(HEAD)) && core::append(&text, core::text(row.functions)) && core::append(&text, core::text(LOCALS)) && core::append(&text, core::text(row.body)) &&
                                         core::append(&text, core::text("    return b.left.x\n}\n")) && core::append_byte(&text, '\0'));
        for (uint32_t trial = 0; trial < 2; trial++)
        {
            built_program_t built = {};
            build_text(context->allocator, text.bytes.data, &built);
            if (!built.built || built.ir.functions.count == 0)
            {
                printf("%s: not built (compiled %d): %.*s\n", row.name, built.compiled ? 1 : 0, static_cast<int>(built.violation.bytes.count), built.violation.bytes.data);
                PYCO_SCRIPT_CHECK(context, false);
                destroy(&built);
                break;
            }
            uint32_t entry = built.ir.functions.count - 1; // main: the one function that takes nothing, its methods built after it
            while (entry > 0 && built.ir.functions.data[entry].signature.parameter_count != 0)
            {
                entry--;
            }
            ir::function_t *main = &built.ir.functions.data[entry];
            bool changed = trial == 0;
            ir::instruction_t *call = trial == 0 ? nullptr : _first_call(main);
            if (call != nullptr)
            {
                const ir::access_t &one = main->accesses.data[call->first_access];
                ir::access_t &other = main->accesses.data[call->first_access + 1];
                switch (row.move)
                {
                case move_t::bind:
                    changed = _retarget(main, ir::opcode_t::element_reference, 1);
                    break;
                case move_t::copy:
                    changed = true;
                    other = one;
                    break;
                case move_t::path:
                    changed = other.index_count == one.index_count && other.index_count > 0;
                    other.first_index = one.first_index;
                    break;
                case move_t::slot:
                    changed = other.slot != one.slot;
                    other.slot = one.slot;
                    break;
                case move_t::span:
                    changed = _retarget(main, ir::opcode_t::span_make, 1);
                    break;
                case move_t::made:
                    changed = _one_made(main);
                    break;
                case move_t::captured:
                    for (uint32_t index = 0; index < main->instructions.count; index++)
                    {
                        const ir::instruction_t &made = main->instructions.data[index];
                        if (made.opcode == ir::opcode_t::function_make && made.access_count == 2)
                        {
                            other = {.slot = main->accesses.data[made.first_access + 1].slot, .first_index = main->path.count, .index_count = 1};
                            changed = core::push(&main->path, 0u);
                        }
                    }
                    break;
                case move_t::whole:
                {
                    uint32_t kept = one.slot;
                    uint32_t replaced = other.slot;
                    changed = kept != replaced;
                    for (uint32_t index = 0; index < main->accesses.count; index++)
                    {
                        main->accesses.data[index].slot = main->accesses.data[index].slot == replaced ? kept : main->accesses.data[index].slot;
                    }
                    break;
                }
                }
            }
            core::string_builder_t message = {.bytes = {.allocator = context->allocator}};
            ir::verified_t verified = ir::verify(&built.ir, entry, &message);
            uint32_t at = 0;
            bool held = changed && (trial == 0 || row.held ? verified == ir::verified_t::held : verified == ir::verified_t::violated && core::find(core::view(&message), core::text(row.rule != nullptr ? row.rule : OVERLAP), &at));
            if (!held)
            {
                printf("%s, trial %u: %s verified %u, %.*s\n", row.name, trial, changed ? "" : "not changed;", static_cast<uint32_t>(verified), static_cast<int>(message.bytes.count), message.bytes.data);
            }
            PYCO_SCRIPT_CHECK(context, held);
            core::destroy(&message.bytes);
            destroy(&built);
        }
        core::destroy(&text.bytes);
    }
}

void the_verifier_holds_an_optionals_value_in_place(test::context_t *context)
{
    // 006/05, AQ626: an optional's value bound for writing where it stands, an `element_reference` with no index. Its
    // form; its container no place inside another optional; and its pin, by its container's place, as an element's: no
    // other argument of its call reaches the value, the optional, or what holds it, by a plain path or by a reference
    // of its own. Each program verifies as built; its one change then fails, naming the rule. An optional that holds
    // no value, which no step's test lets through, traps in the interpreter.
    enum class change_t : uint32_t
    {
        reads,         // the binding's immediate made 0
        indexed,       // an index given to it
        within,        // its container moved into another optional's value
        absent,        // its container made another optional, which holds none: it verifies, and traps
        beside_value,  // the call's second argument made the value, by its plain path
        beside_other,  // its second argument made the optional
        beside_holder, // its second argument made the struct that holds it
        beside_array,  // its second argument made the array that holds it
        member,        // the first call's receiver made the optional's value, by its plain path
    };
    struct row_t
    {
        const char *name;
        const char *body; // main's
        change_t change;
        const char *rule; // nullptr: it verifies, and traps `none_unwrapped`
    };
    static const char HEAD[] = "cell :: struct { x int = 1 }\n\ncell.add :: mutable function(n int) int {\n    this.x += n\n    return this.x\n}\n\ncell.mix :: mutable function(&mutable other cell) int {\n    this.x += other.x\n    return this.x\n}\n\n"
                               "cell.near :: mutable function(&other cell) int {\n    this.x += other.x\n    return this.x\n}\n\ncell.look :: mutable function(&other ?cell) int {\n    this.x += if other == none then 0 else 1\n    return this.x\n}\n\n"
                               "box :: struct { o ?cell = cell{}, gone ?cell = none, left cell }\n\ncell.hold :: mutable function(&other box) int {\n    this.x += other.left.x\n    return this.x\n}\n\n"
                               "cell.all :: mutable function(&others []?cell) int {\n    this.x += others.length()\n    return this.x\n}\n\nouter :: struct { c ?box = box{}, b box }\n\n"
                               "sized :: interface {\n    grow :: mutable function(n int) int,\n}\n\ncell.grow :: mutable function(n int) int {\n    this.x += n\n    return this.x\n}\n\nsocket :: struct { i ?sized = none }\n\n";
    static const char FORM[] = "an element's reference binds no element slot of an array's record element, or its index or immediate is not of its form";
    static const char WITHIN[] = "an element's reference for writing reaches a place inside an optional or an enum, which only their whole writes write";
    static const char WRITES[] = "it lets its callee write into an optional, which only whole writes do";
    static const char PINNED[] = "it copies, or passes by `&`, a place a writable element's reference pins";
    static const char MEMBER[] = "a `mutable` member's call writes an interface value inside an optional, which only whole writes do";
    static const row_t ROWS[] = {
        {"a reference that reads", "b := box{}\n    return b.o?.add(1) ?? 9", change_t::reads, FORM},
        {"one with an index", "b := box{}\n    n := b.left.x\n    return b.o?.add(n) ?? 9", change_t::indexed, FORM},
        {"one within another optional's value", "a := outer{}\n    return a.b.o?.add(1) ?? 9", change_t::within, WITHIN},
        {"one of an optional that holds none", "b := box{}\n    return b.o?.add(1) ?? 9", change_t::absent, nullptr},
        {"the value itself beside it, written", "b := box{}\n    return b.o?.mix(&mutable b.left) ?? 9", change_t::beside_value, WRITES},
        {"the value itself beside it, read", "b := box{}\n    return b.o?.near(b.left) ?? 9", change_t::beside_value, PINNED},
        {"its optional beside it", "b := box{}\n    return b.o?.look(b.gone) ?? 9", change_t::beside_other, PINNED},
        {"its holder beside it", "b := box{}\n    d := box{}\n    return b.o?.hold(d) ?? 9", change_t::beside_holder, PINNED},
        {"its array beside it", "all := [box{}.o]\n    others := [box{}.gone]\n    return all[0]?.all(others) ?? 9", change_t::beside_array, PINNED},
        {"a member's call on the value by its plain path", "s := socket{}\n    return s.i?.grow(1) ?? 9", change_t::member, MEMBER},
    };
    for (const row_t &row : ROWS)
    {
        char text[4096] = {};
        int length = snprintf(text, sizeof text, "%smain :: function() int {\n    %s\n}\n", HEAD, row.body);
        PYCO_SCRIPT_REQUIRE(context, length > 0 && static_cast<size_t>(length) < sizeof text);
        for (uint32_t trial = 0; trial < 2; trial++)
        {
            built_program_t built = {};
            build_text(context->allocator, text, &built);
            if (!built.built || built.ir.entry < 0)
            {
                printf("%s: not built (compiled %d): %.*s\n", row.name, built.compiled ? 1 : 0, static_cast<int>(built.violation.bytes.count), built.violation.bytes.data);
                PYCO_SCRIPT_CHECK(context, false);
                destroy(&built);
                break;
            }
            uint32_t entry = static_cast<uint32_t>(built.ir.entry);
            ir::function_t *main = &built.ir.functions.data[entry];
            uint32_t binding = UINT32_MAX;
            for (uint32_t which = 0; _binding(main, which) != UINT32_MAX && binding == UINT32_MAX; which++)
            {
                binding = main->instructions.data[_binding(main, which)].operand_count == 0 ? _binding(main, which) : UINT32_MAX;
            }
            bool changed = trial == 0 && binding != UINT32_MAX;
            if (trial == 1 && binding != UINT32_MAX)
            {
                ir::instruction_t &bound = main->instructions.data[binding];
                ir::access_t &container = main->accesses.data[bound.first_access + 1];
                ir::instruction_t *call = _first_call(main);
                // A path of its own for the changed access, past the function's others.
                uint32_t path = main->path.count;
                for (uint32_t index = 0; index < container.index_count; index++)
                {
                    changed = core::push(&main->path, uint32_t{main->path.data[container.first_index + index]});
                }
                ir::access_t copied = {.slot = container.slot, .first_index = path, .index_count = container.index_count};
                changed = true;
                switch (row.change)
                {
                    case change_t::reads: bound.immediate = 0; break;
                    case change_t::indexed:
                    {
                        changed = false;
                        for (uint32_t index = 0; index < binding && !changed; index++)
                        {
                            const ir::instruction_t &made = main->instructions.data[index];
                            if (made.result_count == 1 && ir::same(main->values.data[made.first_result].type, ir::TYPE_INT32))
                            {
                                bound.first_operand = main->operands.count;
                                bound.operand_count = 1;
                                changed = core::push(&main->operands, ir::value_t{made.first_result});
                            }
                        }
                        break;
                    }
                    case change_t::within:
                        // outer's `c`, its value the box, that box's `o`: {0, OPTIONAL_PAYLOAD, 0, 0} for {1, 0}.
                        changed = container.index_count == 2 && core::push(&main->path, 0u) && core::push(&main->path, ir::OPTIONAL_PAYLOAD) && core::push(&main->path, 0u) && core::push(&main->path, 0u);
                        container.first_index = path + 2;
                        container.index_count = 4;
                        break;
                    case change_t::absent:
                        changed = container.index_count == 1;
                        main->path.data[path] = 1;
                        container = copied;
                        break;
                    case change_t::beside_value:
                    case change_t::beside_other:
                    {
                        changed = call != nullptr && call->access_count >= 2;
                        if (row.change == change_t::beside_value)
                        {
                            changed = changed && core::push(&main->path, ir::OPTIONAL_PAYLOAD) && core::push(&main->path, 0u);
                            copied.index_count += 2;
                        }
                        main->accesses.data[call->first_access + 1] = copied;
                        break;
                    }
                    case change_t::beside_holder:
                        changed = call != nullptr && call->access_count >= 2;
                        main->accesses.data[call->first_access + 1] = {.slot = container.slot, .first_index = path, .index_count = 0};
                        break;
                    case change_t::beside_array:
                    {
                        // The container is the array's element's slot: its array, at the element's own binding.
                        changed = false;
                        for (uint32_t which = 0; _binding(main, which) != UINT32_MAX; which++)
                        {
                            const ir::instruction_t &element = main->instructions.data[_binding(main, which)];
                            if (element.operand_count == 1 && main->accesses.data[element.first_access].slot == container.slot)
                            {
                                changed = call != nullptr && call->access_count >= 2;
                                main->accesses.data[call->first_access + 1] = main->accesses.data[element.first_access + 1];
                            }
                        }
                        break;
                    }
                    case change_t::member:
                        changed = core::push(&main->path, ir::OPTIONAL_PAYLOAD) && core::push(&main->path, 0u);
                        copied.index_count += 2;
                        for (uint32_t index = 0; index < main->instructions.count; index++)
                        {
                            const ir::instruction_t &made = main->instructions.data[index];
                            if (ir::operation_info(made.opcode).form == ir::form_t::member_call)
                            {
                                main->accesses.data[made.first_access] = copied;
                            }
                        }
                        break;
                }
            }
            core::string_builder_t message = {.bytes = {.allocator = context->allocator}};
            ir::verified_t verified = ir::verify(&built.ir, entry, &message);
            uint32_t at = 0;
            bool held = changed && (trial == 0 || row.rule == nullptr ? verified == ir::verified_t::held : verified == ir::verified_t::violated && core::find(core::view(&message), core::text(row.rule), &at));
            if (!held)
            {
                printf("%s, trial %u: %s verified %u, %.*s\n", row.name, trial, changed ? "" : "not changed;", static_cast<uint32_t>(verified), static_cast<int>(message.bytes.count), message.bytes.data);
            }
            PYCO_SCRIPT_CHECK(context, held);
            if (held && row.change == change_t::absent)
            {
                interpreter::outcome_t outcome = {.allocator = context->allocator};
                interpreter::ran_t ran = interpreter::run(&built.ir, entry, {.data = nullptr, .count = 0}, {.recursion_limit = 10, .step_budget = 100}, &outcome);
                PYCO_SCRIPT_CHECK(context, ran == interpreter::ran_t::ran && outcome.trap == (trial == 0 ? ir::trap_t::none : ir::trap_t::none_unwrapped));
                interpreter::destroy(&outcome);
            }
            core::destroy(&message.bytes);
            destroy(&built);
        }
    }
}

// The first `opcode` whose access `access` is a whole slot: turned onto the array's own holder, the slot the array
// access of the same instruction starts at, as a whole slot (06 R25, AQ227: the source made the destination's root).
static bool _source_onto_holder(ir::function_t *function, ir::opcode_t opcode, uint32_t array_access, uint32_t source_access)
{
    for (uint32_t index = 0; index < function->instructions.count; index++)
    {
        const ir::instruction_t &row = function->instructions.data[index];
        if (row.opcode != opcode || source_access >= row.access_count)
        {
            continue;
        }
        ir::access_t &source = function->accesses.data[row.first_access + source_access];
        const ir::access_t &array = function->accesses.data[row.first_access + array_access];
        source = {.slot = array.slot, .first_index = array.first_index, .index_count = 0};
        return true;
    }
    return false;
}

void the_verifier_refuses_a_record_from_its_arrays_holder(test::context_t *context)
{
    // 06 R25, AQ227, 07 R12: a record pushed, stored or inserted into an array or a map from a place that holds its
    // word is refused, the storage else holding itself. Each program verifies as built, since the builder copies such
    // a source to a temporary (`_apart_from`); each source access then turned back onto the array's or the map's own
    // holder, the instruction's array or map slot whole, fails naming the rule. The chain case: the array inside an
    // element slot, its holder the slot the element was bound in.
    static const char RULE[] = "a record stored, pushed or inserted into an array or a map from a place that holds its word";
    struct row_t
    {
        const char *name;
        const char *text;
        ir::opcode_t opcode;
        uint32_t array_access;
        uint32_t source_access;
    };
    static const row_t ROWS[] = {
        {"a push of the tree into its children", "node :: struct { value int, children []node }\n\nmain :: function() int {\n    tree := node{ .value = 1 }\n    tree.children.push(tree)\n    return tree.children.length()\n}\n",
         ir::opcode_t::array_push_record, 0, 1},
        {"a store of the tree into its element", "node :: struct { value int, children []node }\n\nmain :: function() int {\n    tree := node{ .value = 1 }\n    tree.children.push(node{})\n    tree.children[0] = tree\n    return tree.children.length()\n}\n",
         ir::opcode_t::array_store_record, 0, 1},
        {"an insert of the tree into its children", "node :: struct { value int, children []node }\n\nmain :: function() int {\n    tree := node{ .value = 1 }\n    tree.children.insert(0, tree)\n    return tree.children.length()\n}\n",
         ir::opcode_t::array_insert, 0, 1},
        {"a fill of its children with the tree", "node :: struct { value int, children []node }\n\nmain :: function() int {\n    tree := node{ .value = 1 }\n    tree.children.fill(tree)\n    return tree.children.length()\n}\n",
         ir::opcode_t::array_fill, 0, 1},
        // 07 R12: a map's insert likewise, its map access 0, its string key 1 and its value 2.
        {"a map insert of the tree into its children", "node :: struct { value int, children [string: node] }\n\nmain :: function() int {\n    tree := node{ .value = 1 }\n    tree.children[\"self\"] = tree\n    return tree.children.length()\n}\n",
         ir::opcode_t::map_insert, 0, 2},
    };
    for (const row_t &row : ROWS)
    {
        for (uint32_t trial = 0; trial < 2; trial++)
        {
            built_program_t built = {};
            build_text(context->allocator, row.text, &built);
            if (!built.built || built.ir.functions.count == 0)
            {
                printf("%s: not built (compiled %d): %.*s\n", row.name, built.compiled ? 1 : 0, static_cast<int>(built.violation.bytes.count), built.violation.bytes.data);
                PYCO_SCRIPT_CHECK(context, false);
                destroy(&built);
                break;
            }
            ir::function_t *main = &built.ir.functions.data[built.ir.functions.count - 1];
            bool changed = trial == 0 || _source_onto_holder(main, row.opcode, row.array_access, row.source_access);
            core::string_builder_t message = {.bytes = {.allocator = context->allocator}};
            ir::verified_t verified = ir::verify(&built.ir, built.ir.functions.count - 1, &message);
            uint32_t at = 0;
            bool held = changed && (trial == 0 ? verified == ir::verified_t::held : verified == ir::verified_t::violated && core::find(core::view(&message), core::text(RULE), &at));
            if (!held)
            {
                printf("%s, %s: changed %d, verified %u: %.*s\n", row.name, trial == 0 ? "as built" : "the source onto the holder", changed ? 1 : 0, static_cast<uint32_t>(verified), static_cast<int>(message.bytes.count), reinterpret_cast<const char *>(message.bytes.data));
            }
            PYCO_SCRIPT_CHECK(context, held);
            core::destroy(&message.bytes);
            destroy(&built);
        }
    }
}

void the_verifier_holds_a_row_onto_what_it_reads(test::context_t *context)
{
    // plans/008-speed 02 S12: `f` writes `s` with one row of `t`, and that row then reads `s` itself. An operation that
    // reads each operand before it writes holds so; one that writes as it reads is refused, by the operations' table.
    static const char RULE[] = "it writes a place it reads, which its operation doesn't read first";
    struct row_t
    {
        const char *type;
        const char *text;
        const char *start;
        ir::opcode_t opcode;
        bool shared;
    };
    static const row_t ROWS[] = {
        {"string", "t + \"cd\"", "\"ab\"", ir::opcode_t::string_join, true},
        {"string", "t[1 ..< 2]", "\"ab\"", ir::opcode_t::string_slice, true},
        {"string", "t", "\"ab\"", ir::opcode_t::copy, true},
        {"vec3", "t * 2.0", "vec3(1.0, 2.0, 3.0)", ir::opcode_t::vector_scale, true},
        {"vec3", "t.zyx", "vec3(1.0, 2.0, 3.0)", ir::opcode_t::swizzle_read, true},
        {"[]int", "t[1 ..< 2]", "[1, 2]", ir::opcode_t::array_slice, true},
        {"[]int", "t.reversed()", "[1, 2]", ir::opcode_t::array_reversed, false},
    };
    for (const row_t &row : ROWS)
    {
        char text[512] = {};
        snprintf(text, sizeof(text), "f :: function(&mutable s %s, &t %s) {\n    s = %s\n}\n\nmain :: function() bool {\n    s := %s\n    t := %s\n    f(&mutable s, t)\n    return s == t\n}\n", row.type, row.type, row.text, row.start, row.start);
        built_program_t built = {};
        build_text(context->allocator, text, &built);
        bool held = built.built && optimize_program(&built, 0);
        ir::function_t *function = held ? &built.ir.functions.data[0] : nullptr;
        const uint32_t at = held ? _find(function, row.opcode) : UINT32_MAX;
        core::string_builder_t message = {.bytes = {.allocator = context->allocator}};
        ir::verified_t verified = ir::verified_t::refused;
        held = at != UINT32_MAX;
        if (held)
        {
            const uint32_t first = function->instructions.data[at].first_access;
            function->accesses.data[first + 1] = function->accesses.data[first];
            verified = ir::verify(&built.ir, 0, &message);
            uint32_t found = 0;
            held = row.shared ? verified == ir::verified_t::held : verified == ir::verified_t::violated && core::find(core::view(&message), core::text(RULE), &found);
        }
        if (!held)
        {
            printf("s = %s of a %s: built %d, at %u, verified %u: %.*s%.*s\n", row.text, row.type, built.built ? 1 : 0, at, static_cast<uint32_t>(verified), static_cast<int>(message.bytes.count), reinterpret_cast<const char *>(message.bytes.data), static_cast<int>(built.violation.bytes.count), built.violation.bytes.data);
        }
        PYCO_SCRIPT_CHECK(context, held);
        core::destroy(&message.bytes);
        destroy(&built);
    }
}

void a_row_that_gives_a_value_writes_nothing(test::context_t *context)
{
    // Each of a vector's and a matrix's rows that gives a value, over a slot that nothing writes: `n`, whose making is
    // put in `m`'s slot instead. It reads that slot, so it is refused, and is no whole write of it.
    static const char RULE[] = "it reads, or writes a field of, a slot no whole write of it dominates";
    struct row_t
    {
        const char *type;
        const char *start;
        const char *row;
        ir::opcode_t opcode;
    };
    static const row_t ROWS[] = {
        {"mat3", "mat3(vec3(2.0, 0.0, 0.0), vec3(0.0, 3.0, 0.0), vec3(0.0, 0.0, 4.0))", "math.determinant(n)", ir::opcode_t::matrix_determinant},
        {"vec3", "vec3(1.0, 2.0, 3.0)", "math.length(n)", ir::opcode_t::vector_length},
        {"vec3", "vec3(1.0, 2.0, 3.0)", "math.dot(n, m)", ir::opcode_t::vector_dot},
        {"vec3", "vec3(1.0, 2.0, 3.0)", "math.distance(n, m)", ir::opcode_t::vector_distance},
        {"vec3", "vec3(1.0, 2.0, 3.0)", "if n == m then 1.0 else 0.0", ir::opcode_t::vector_equal},
    };
    for (const row_t &row : ROWS)
    {
        char text[512] = {};
        snprintf(text, sizeof(text), "import math\n\nmain :: function() float {\n    m := %s\n    n := %s\n    return %s\n}\n", row.start, row.start, row.row);
        built_program_t built = {};
        build_text(context->allocator, text, &built);
        ir::function_t *function = built.built ? &built.ir.functions.data[0] : nullptr;
        const uint32_t reads = built.built ? _find(function, row.opcode) : UINT32_MAX;
        const uint32_t made = built.built ? _find(function, ir::opcode_t::copy_constant) : UINT32_MAX;
        core::string_builder_t message = {.bytes = {.allocator = context->allocator}};
        bool held = reads != UINT32_MAX && made != UINT32_MAX && ir::verify(&built.ir, 0, &message) == ir::verified_t::held;
        if (held)
        {
            const uint32_t unwritten = function->accesses.data[function->instructions.data[reads].first_access].slot;
            for (uint32_t instruction = 0; instruction < function->instructions.count; instruction++)
            {
                const ir::instruction_t &making = function->instructions.data[instruction];
                if (making.opcode == ir::opcode_t::copy_constant && function->accesses.data[making.first_access].slot == unwritten)
                {
                    function->accesses.data[making.first_access].slot = function->accesses.data[function->instructions.data[made].first_access].slot;
                }
            }
            uint32_t found = 0;
            held = ir::verify(&built.ir, 0, &message) == ir::verified_t::violated && core::find(core::view(&message), core::text(RULE), &found);
        }
        if (!held)
        {
            printf("%s of a %s: built %d, at %u: %.*s%.*s\n", row.row, row.type, built.built ? 1 : 0, reads, static_cast<int>(message.bytes.count), message.bytes.data, static_cast<int>(built.violation.bytes.count), built.violation.bytes.data);
        }
        PYCO_SCRIPT_CHECK(context, held);
        core::destroy(&message.bytes);
        destroy(&built);
    }
}

void a_row_that_gives_a_value_reads_what_is_bound_for_reading(test::context_t *context)
{
    // AQ819: the same five over what may be read alone: an element bound by `&`, a field of one, a span's
    // element, and what an inline function captured, whole and a field of it. Each was refused where its first operand
    // was taken for written.
    struct row_t
    {
        const char *type;
        const char *start;
        const char *row;
        const char *expected;
    };
    static const row_t ROWS[] = {
        {"mat3", "mat3(vec3(2.0, 0.0, 0.0), vec3(0.0, 3.0, 0.0), vec3(0.0, 0.0, 4.0))", "math.determinant(n)", "returned 24.0, 24.0, 24.0, 24.0, 24.0"},
        {"vec3", "vec3(2.0, 3.0, 6.0)", "math.length(n)", "returned 7.0, 7.0, 7.0, 7.0, 7.0"},
        {"vec3", "vec3(2.0, 3.0, 6.0)", "math.dot(n, m)", "returned 49.0, 49.0, 49.0, 49.0, 49.0"},
        {"vec3", "vec3(2.0, 3.0, 6.0)", "math.distance(n, m)", "returned 0.0, 0.0, 0.0, 0.0, 0.0"},
        {"vec3", "vec3(2.0, 3.0, 6.0)", "if n == m then 1.0 else 0.0", "returned 1.0, 1.0, 1.0, 1.0, 1.0"},
    };
    static const char *const PLACES[] = {"one", "each.of", "n", "held.of"};
    for (const row_t &row : ROWS)
    {
        // Each place's name in the row's stead of `n`: its letter is a whole word there.
        char said[4][64] = {};
        for (uint32_t place = 0; place < 4; place++)
        {
            const char *from = row.row;
            for (uint32_t to = 0; *from != 0 && to + 8 < sizeof(said[place]); from++)
            {
                const bool named = *from == 'n' && (from == row.row || from[-1] == '(' || from[-1] == ' ') && (from[1] == ')' || from[1] == ',' || from[1] == ' ');
                const char *put = named ? PLACES[place] : nullptr;
                said[place][to++] = put == nullptr ? *from : *put;
                for (put = put == nullptr ? "" : put + 1; *put != 0; put++)
                {
                    said[place][to++] = *put;
                }
            }
        }
        char whole[1024] = {};
        snprintf(whole, sizeof(whole),
                 "import math\n\ncell :: struct { id int, of %s }\n\ncall :: function(read function() float) float { return read() }\n\nover :: function(&list span[%s], m %s) float {\n    c := 0.0\n    for &one in list { c += %s }\n    return c\n}\n\nmain :: function() (float, float, float, float, float) {\n    m := %s\n    n := m\n    held := cell { .of = m }\n    all := [m]\n    cells := [held]\n"
                 "    a := 0.0\n    b := 0.0\n    for &one in all { a += %s }\n    for &each in cells { b += %s }\n    return a, b, over(all, m), call(function() float { return %s }), call(function() float { return %s })\n}\n",
                 row.type, row.type, row.type, said[0], row.start, said[0], said[1], said[2], said[3]);
        PYCO_SCRIPT_CHECK(context, runs_as(context, whole, row.expected, row.row));
    }
}

void an_element_converts_for_a_reference(test::context_t *context)
{
    // AQ820: an argument for a `&` parameter of `?T`, of `T or E` or of an interface, given an array's element, a fixed
    // array's by a constant and by a variable, or a field of one: a value made of it, which the
    // call reads. By a function, by a method and through a function's value.
    static const char TEXT[] =
        "pen :: struct { ink string, size int }\n"
        "\n"
        "pen.width :: function() int { return this.size }\n"
        "\n"
        "drawable :: interface { width :: function() int }\n"
        "\n"
        "bad :: enum { broken }\n"
        "\n"
        "box :: struct { id int, one pen, name string }\n"
        "\n"
        "number :: function(&item ?int) int { return item ?? 0 }\n"
        "\n"
        "text :: function(&item ?string) int {\n"
        "    if got := item { return got.length() }\n"
        "    return 0\n"
        "}\n"
        "\n"
        "record :: function(&item ?pen) int {\n"
        "    if got := item { return got.size }\n"
        "    return 0\n"
        "}\n"
        "\n"
        "either :: function(&item pen or bad) int {\n"
        "    if got := item { return got.size }\n"
        "    return 0\n"
        "}\n"
        "\n"
        "drawn :: function(&item drawable) int { return item.width() }\n"
        "\n"
        "each :: function(&a ?int, &b ?string, &c ?pen, &d pen or bad, &e drawable) int {\n"
        "    return number(a) * 10000 + text(b) * 1000 + record(c) * 100 + either(d) * 10 + drawn(e)\n"
        "}\n"
        "\n"
        "pen.taken :: function(&a ?int, &b drawable) int { return this.size * 100 + (a ?? 0) * 10 + b.width() }\n"
        "\n"
        "through :: function(read function(&?int) int, &list []int, index int) int { return read(list[index]) }\n"
        "\n"
        "main :: function() (int, int, int, int, int) {\n"
        "    i := 1\n"
        "    ints := [4, 5]\n"
        "    texts := [\"a\", \"bc\"]\n"
        "    pens := [pen { .size = 6 }, pen { .ink = \"z\", .size = 7 }]\n"
        "    fixed_ints := [2]int{}\n"
        "    fixed_ints[i] = 3\n"
        "    fixed_texts := [2]string{}\n"
        "    fixed_texts[i] = \"four\"\n"
        "    fixed_pens := [2]pen{}\n"
        "    fixed_pens[i].size = 8\n"
        "    boxes := [box { .id = 1, .one = pens[0], .name = \"abc\" }, box { .id = 2, .one = pens[1], .name = \"abcde\" }]\n"
        "    return each(ints[i], texts[i], pens[i], pens[i], pens[i]), each(fixed_ints[i], fixed_texts[1], fixed_pens[i], fixed_pens[1], fixed_pens[i]),\n"
        "        each(boxes[i].id, boxes[i].name, boxes[i].one, boxes[i].one, boxes[i].one), pens[0].taken(ints[i], pens[i]), through(number, ints, i)\n"
        "}\n";
    PYCO_SCRIPT_CHECK(context, runs_as(context, TEXT, "returned 52777, 34888, 25777, 657, 5", "elements that convert"));
}

void the_verifier_holds_a_span_to_its_rows(test::context_t *context)
{
    // 005/07 R23, R27, AQ263: a span is written by its make and its slice alone, and only a span parameter's elements
    // and length are read. `outer` makes a span from its own parameter, passes it to `inner` and reads its parameter's
    // length, and compares two spans in place. As built it verifies, and its IR holds no copy, move or zeroing of a
    // span; then its make made a copy of the span (the copy refused), and its length read through the made span (the
    // read refused).
    static const char TEXT[] = "inner :: function(&values span[int]) int {\n    return values.length()\n}\n\n"
                               "outer :: function(&values span[int], &others span[int]) int {\n    same := values == others\n    return inner(values) + values.length() + (if same then 1 else 0)\n}\n\n"
                               "main :: function() int {\n    numbers := [1, 2]\n    return outer(numbers, numbers)\n}\n";
    for (uint32_t trial = 0; trial < 3; trial++)
    {
        built_program_t built = {};
        build_text(context->allocator, TEXT, &built);
        if (!built.built || built.ir.functions.count != 3)
        {
            printf("spans: not built (compiled %d): %.*s\n", built.compiled ? 1 : 0, static_cast<int>(built.violation.bytes.count), built.violation.bytes.data);
            PYCO_SCRIPT_CHECK(context, false);
            destroy(&built);
            return;
        }
        ir::function_t *outer = &built.ir.functions.data[1];
        uint32_t make = _find(outer, ir::opcode_t::span_make);
        uint32_t length = _find(outer, ir::opcode_t::span_length);
        bool copies = false;
        for (uint32_t function = 0; function < built.ir.functions.count; function++)
        {
            const ir::function_t &shown = built.ir.functions.data[function];
            for (uint32_t index = 0; index < shown.instructions.count; index++)
            {
                const ir::instruction_t &row = shown.instructions.data[index];
                ir::form_t form = ir::operation_info(row.opcode).form;
                uint32_t leaf = 0;
                bool written = form == ir::form_t::copy || form == ir::form_t::move || form == ir::form_t::zero;
                copies = copies || (written && ir::is_span(&built.ir, ir::access_type(&built.ir, &shown, shown.accesses.data[row.first_access], &leaf)));
            }
        }
        const char *expected = nullptr;
        bool changed = make != UINT32_MAX && length != UINT32_MAX && !copies;
        if (changed && trial == 1)
        {
            outer->instructions.data[make].opcode = ir::opcode_t::copy;
            outer->instructions.data[make].immediate = 0;
            expected = "a span is copied or moved";
        }
        if (changed && trial == 2)
        {
            const ir::access_t &made = outer->accesses.data[outer->instructions.data[make].first_access];
            outer->accesses.data[outer->instructions.data[length].first_access].slot = made.slot;
            expected = "reads a span that is no parameter's";
        }
        core::string_builder_t message = {.bytes = {.allocator = context->allocator}};
        ir::verified_t verified = ir::verify(&built.ir, 1, &message);
        uint32_t at = 0;
        bool held = changed && (trial == 0 ? verified == ir::verified_t::held : verified == ir::verified_t::violated && core::find(core::view(&message), core::text(expected), &at));
        if (!held)
        {
            printf("spans, trial %u: changed %d, verified %u: %.*s\n", trial, changed ? 1 : 0, static_cast<uint32_t>(verified), static_cast<int>(message.bytes.count), reinterpret_cast<const char *>(message.bytes.data));
        }
        PYCO_SCRIPT_CHECK(context, held);
        core::destroy(&message.bytes);
        destroy(&built);
    }
}

void the_verifier_holds_a_quaternion_to_its_rows(test::context_t *context)
{
    // 005/08 AQ288, AQ290: a `quat` is held to the bytecode verifier's list, the rows that take it (`+ -`, a scalar's
    // `*` and `/`, `-` and `==`) and its lanes, a swizzle read's source or a swizzle write's target, the other vector
    // a float one. As built it verifies (AQ288: a swizzle write into a `quat` was refused); then its `+` made a `*`,
    // component-wise but no row of a `quat`'s (refused), and its swizzle read's destination an `ivec2` (refused).
    static const char TEXT[] = "main :: function() (quat, vec2, quat, ivec2) {\n    q := quat(1.0, 2.0, 3.0, 4.0)\n    r := q + q\n    v := q.xy\n    q.zw = vec2(5.0, 6.0)\n"
                               "    cell := ivec2(1, 2)\n    return r, v, q, cell\n}\n";
    for (uint32_t trial = 0; trial < 3; trial++)
    {
        built_program_t built = {};
        build_text(context->allocator, TEXT, &built);
        if (!built.built || built.ir.functions.count != 1)
        {
            printf("quaternions: not built (compiled %d): %.*s\n", built.compiled ? 1 : 0, static_cast<int>(built.violation.bytes.count), built.violation.bytes.data);
            PYCO_SCRIPT_CHECK(context, false);
            destroy(&built);
            return;
        }
        ir::function_t *main = &built.ir.functions.data[0];
        uint32_t add = _find(main, ir::opcode_t::vector_add);
        uint32_t read = _find(main, ir::opcode_t::swizzle_read);
        bool written = _find(main, ir::opcode_t::swizzle_write) != UINT32_MAX;
        // The `ivec2`'s slot: an access of no path whose type is an int vector.
        uint32_t cell = UINT32_MAX;
        for (uint32_t index = 0; index < main->instructions.count && cell == UINT32_MAX; index++)
        {
            const ir::instruction_t &row = main->instructions.data[index];
            for (uint32_t access = 0; access < row.access_count && cell == UINT32_MAX; access++)
            {
                const ir::access_t &held = main->accesses.data[row.first_access + access];
                uint32_t leaf = 0;
                ir::type_t type = ir::access_type(&built.ir, main, held, &leaf);
                if (held.index_count == 0 && ir::is_vector(&built.ir, type) && ir::same(ir::vector_component(&built.ir, type), ir::TYPE_INT32))
                {
                    cell = held.slot;
                }
            }
        }
        const char *expected = nullptr;
        bool changed = add != UINT32_MAX && read != UINT32_MAX && written && cell != UINT32_MAX;
        if (changed && trial == 1)
        {
            main->instructions.data[add].opcode = ir::opcode_t::vector_multiply;
            expected = "a quaternion's or a matrix's operation is a vector's of one that takes no such operand";
        }
        if (changed && trial == 2)
        {
            main->accesses.data[main->instructions.data[read].first_access].slot = cell;
            expected = "a vector's operation's vectors, scalar, result or lanes are not of the types its opcode holds";
        }
        core::string_builder_t message = {.bytes = {.allocator = context->allocator}};
        ir::verified_t verified = ir::verify(&built.ir, 0, &message);
        uint32_t at = 0;
        bool held = changed && (trial == 0 ? verified == ir::verified_t::held : verified == ir::verified_t::violated && core::find(core::view(&message), core::text(expected), &at));
        if (!held)
        {
            printf("quaternions, trial %u: changed %d, verified %u: %.*s\n", trial, changed ? 1 : 0, static_cast<uint32_t>(verified), static_cast<int>(message.bytes.count), reinterpret_cast<const char *>(message.bytes.data));
        }
        PYCO_SCRIPT_CHECK(context, held);
        core::destroy(&message.bytes);
        destroy(&built);
    }
}

void the_verifier_holds_a_quaternion_to_mix_alone(test::context_t *context)
{
    // 005/09 AQ308: of `vector_math`'s functions a `quat` takes `mix` alone (R11), as the bytecode verifier holds. As
    // built `mix(q, q, 0.25)` verifies; its code made `floor`'s, it is refused.
    static const char TEXT[] = "import math\n\nmain :: function() quat {\n    q := quat(1.0, 2.0, 3.0, 4.0)\n    return math.mix(q, q, 0.25)\n}\n";
    for (uint32_t trial = 0; trial < 2; trial++)
    {
        built_program_t built = {};
        build_text(context->allocator, TEXT, &built);
        uint32_t mix = built.built && built.ir.functions.count == 1 ? _find(&built.ir.functions.data[0], ir::opcode_t::vector_math) : UINT32_MAX;
        if (mix != UINT32_MAX && trial == 1)
        {
            built.ir.functions.data[0].instructions.data[mix].immediate = static_cast<uint32_t>(core::math_function_t::floor);
            built.ir.functions.data[0].instructions.data[mix].access_count = 2; // floor's destination and one source
        }
        core::string_builder_t message = {.bytes = {.allocator = context->allocator}};
        ir::verified_t verified = mix == UINT32_MAX ? ir::verified_t::held : ir::verify(&built.ir, 0, &message);
        uint32_t at = 0;
        bool held = mix != UINT32_MAX && (trial == 0 ? verified == ir::verified_t::held
                                                     : verified == ir::verified_t::violated && core::find(core::view(&message), core::text("a vector's math operation's places or result are not of the types its opcode holds"), &at));
        if (!held)
        {
            printf("a quaternion's mix, trial %u: found %d, verified %u: %.*s\n", trial, mix != UINT32_MAX ? 1 : 0, static_cast<uint32_t>(verified), static_cast<int>(message.bytes.count), reinterpret_cast<const char *>(message.bytes.data));
        }
        PYCO_SCRIPT_CHECK(context, held);
        core::destroy(&message.bytes);
        destroy(&built);
    }
}

// The operation `which` of those named `opcode` in `function`, in their order, or UINT32_MAX.
static uint32_t _find_nth(const ir::function_t *function, ir::opcode_t opcode, uint32_t which)
{
    for (uint32_t index = 0; index < function->instructions.count; index++)
    {
        if (function->instructions.data[index].opcode == opcode && which-- == 0)
        {
            return index;
        }
    }
    return UINT32_MAX;
}

// Whether a changed program's function `function` is refused by a message that holds `rule`, or held where `rule` is
// null; `found` says that the change was made. It destroys the program.
static bool _refused_as(test::context_t *context, const char *name, built_program_t *built, uint32_t function, bool found, const char *rule)
{
    core::string_builder_t message = {.bytes = {.allocator = context->allocator}};
    const ir::verified_t verified = found ? ir::verify(&built->ir, function, &message) : ir::verified_t::refused;
    uint32_t at = 0;
    const bool held = found && (rule == nullptr ? verified == ir::verified_t::held : verified == ir::verified_t::violated && core::find(core::view(&message), core::text(rule), &at));
    if (!held)
    {
        printf("%s: built %d, found %d, verified %u: %.*s%.*s\n", name, built->built ? 1 : 0, found ? 1 : 0, static_cast<uint32_t>(verified), static_cast<int>(message.bytes.count), reinterpret_cast<const char *>(message.bytes.data),
               static_cast<int>(built->violation.bytes.count), reinterpret_cast<const char *>(built->violation.bytes.data));
    }
    core::destroy(&message.bytes);
    destroy(built);
    return held;
}

void the_verifier_holds_a_matrix_function_to_its_places(test::context_t *context)
{
    // 005/09-4 (R26): `matrix_math` and `matrix_determinant` as built verify; then each refused: `quat_axis_angle`'s
    // code made past the routine's; made `transpose3`'s, whose places are a `mat3`'s, over its `quat` and `vec3`; and
    // the determinant's code made `transpose3`'s, no determinant in `matrix_determinant`.
    static const char TEXT[] = "import math\n\nmain :: function() (quat, float) {\n    m := mat3(vec3(2.0, 0.0, 0.0), vec3(0.0, 3.0, 0.0), vec3(0.0, 0.0, 4.0))\n"
                               "    return math.quat_axis_angle(vec3(0.0, 0.0, 1.0), 0.5), math.determinant(m)\n}\n";
    static const char *const MESSAGES[4] = {"", "a matrix's math function is none the routine has",
                                            "a matrix's math operation has another number of operands, results or accesses than its function",
                                            "a matrix's math function is a determinant exactly where its operation is `matrix_determinant`"};
    for (uint32_t trial = 0; trial < 4; trial++)
    {
        built_program_t built = {};
        build_text(context->allocator, TEXT, &built);
        ir::function_t *function = built.built && built.ir.functions.count == 1 ? &built.ir.functions.data[0] : nullptr;
        uint32_t turn = function != nullptr ? _find(function, ir::opcode_t::matrix_math) : UINT32_MAX;
        uint32_t determinant = function != nullptr ? _find(function, ir::opcode_t::matrix_determinant) : UINT32_MAX;
        bool found = turn != UINT32_MAX && determinant != UINT32_MAX;
        if (found && trial == 1)
        {
            function->instructions.data[turn].immediate = core::MATRIX_FUNCTION_COUNT;
        }
        if (found && trial == 2)
        {
            function->instructions.data[turn].immediate = static_cast<uint32_t>(core::matrix_function_t::transpose3);
        }
        if (found && trial == 3)
        {
            function->instructions.data[determinant].immediate = static_cast<uint32_t>(core::matrix_function_t::transpose3);
        }
        core::string_builder_t message = {.bytes = {.allocator = context->allocator}};
        ir::verified_t verified = found ? ir::verify(&built.ir, 0, &message) : ir::verified_t::held;
        uint32_t at = 0;
        bool held = found && (trial == 0 ? verified == ir::verified_t::held : verified == ir::verified_t::violated && core::find(core::view(&message), core::text(MESSAGES[trial]), &at));
        if (!held)
        {
            printf("a matrix function, trial %u: found %d, verified %u: %.*s\n", trial, found ? 1 : 0, static_cast<uint32_t>(verified), static_cast<int>(message.bytes.count),
                   reinterpret_cast<const char *>(message.bytes.data));
        }
        PYCO_SCRIPT_CHECK(context, held);
        core::destroy(&message.bytes);
        destroy(&built);
    }
}

void the_verifier_holds_a_whole_method_to_its_elements(test::context_t *context)
{
    // plans/008-speed 06 V7: `sum`, `min`, `max` and `fill` as built verify over arrays and spans; then one access of
    // one of them turned onto another slot, or its operation made another, each refused: elements that `+` doesn't add
    // or `min(a, b)` doesn't take, a sum's or a bound's slot of another type, a value of another type than the element,
    // an element's record where a number stood, a method that no span has, and a span that is no parameter's.
    static const char TYPES[] = "an array's method's element, index, value, result or other slot is not of the types its method holds";
    static const char COUNTS[] = "an array's method has another number of operands, results or accesses than its method and element";
    static const char TEXT[] = "point :: struct { x int }\n\nmain :: function() (int, ?int, vec3, ?vec3) {\n    ints := [1, 2]\n    flags := [true]\n    points := [point{}]\n    turns := [quat{}]\n    places := [vec3(1.0, 2.0, 3.0)]\n"
                               "    flags.clear()\n    points.clear()\n    turns.clear()\n    ints.clear()\n    places.clear()\n"
                               "    ints.fill(5)\n    places.fill(vec3(0.0, 1.0, 2.0))\n    return ints.sum(), ints.min(), places.sum(), places.max()\n}\n";
    enum class held_t : uint32_t // the slot that the access is turned onto: the one that this `clear` empties
    {
        flags,
        points,
        turns,
        ints,
        places,
    };
    struct trial_t
    {
        const char *name;
        ir::opcode_t opcode;
        uint32_t which; // of the operations of this name
        uint32_t access;
        held_t other;
        const char *rule;
    };
    static const trial_t TRIALS[] = {
        {"a sum of bools", ir::opcode_t::array_sum, 0, 0, held_t::flags, TYPES},
        {"a number's sum of vectors", ir::opcode_t::array_sum, 0, 0, held_t::places, COUNTS},
        {"a sum of structs", ir::opcode_t::array_sum, 1, 1, held_t::points, TYPES},
        {"a sum of quaternions into a vector", ir::opcode_t::array_sum, 1, 1, held_t::turns, TYPES},
        {"a vector's sum of numbers", ir::opcode_t::array_sum, 1, 1, held_t::ints, COUNTS},
        {"a least of bools", ir::opcode_t::array_least, 0, 1, held_t::flags, TYPES},
        {"a least of vectors into a number's", ir::opcode_t::array_least, 0, 1, held_t::places, TYPES},
        {"a greatest of quaternions", ir::opcode_t::array_greatest, 0, 1, held_t::turns, TYPES},
        {"a greatest of structs", ir::opcode_t::array_greatest, 0, 1, held_t::points, TYPES},
        {"bools filled with a number", ir::opcode_t::array_fill, 0, 0, held_t::flags, TYPES},
        {"vectors filled with a number", ir::opcode_t::array_fill, 0, 0, held_t::places, COUNTS},
        {"structs filled with a vector", ir::opcode_t::array_fill, 1, 0, held_t::points, TYPES},
        {"numbers filled with a vector", ir::opcode_t::array_fill, 1, 0, held_t::ints, COUNTS},
        {"as built", ir::opcode_t::array_sum, 0, 0, held_t::ints, nullptr},
    };
    for (const trial_t &trial : TRIALS)
    {
        built_program_t built = {};
        build_text(context->allocator, TEXT, &built);
        ir::function_t *function = built.built && built.ir.functions.count == 1 ? &built.ir.functions.data[0] : nullptr;
        const uint32_t row = function != nullptr ? _find_nth(function, trial.opcode, trial.which) : UINT32_MAX;
        const uint32_t clear = function != nullptr ? _find_nth(function, ir::opcode_t::array_clear, static_cast<uint32_t>(trial.other)) : UINT32_MAX;
        const bool found = row != UINT32_MAX && clear != UINT32_MAX;
        if (found)
        {
            function->accesses.data[function->instructions.data[row].first_access + trial.access] = function->accesses.data[function->instructions.data[clear].first_access];
        }
        PYCO_SCRIPT_CHECK(context, _refused_as(context, trial.name, &built, 0, found, trial.rule));
    }

    // Methods that any element has, each made one of these, its slots and its result of the element's own type.
    static const char ANY[] = "point :: struct { x int }\n\nmain :: function() (bool, ?bool, point, ?point) {\n    flags := [true, false]\n    points := [point{}, point{}]\n"
                              "    return flags.pop(), flags.last(), points.pop(), points.last()\n}\n";
    struct made_t
    {
        const char *name;
        ir::opcode_t from;
        uint32_t which;
        ir::opcode_t to;
    };
    static const made_t MADE[] = {{"a sum of bools that is one", ir::opcode_t::array_pop, 0, ir::opcode_t::array_sum},
                                  {"a sum of structs that is one", ir::opcode_t::array_pop_record, 0, ir::opcode_t::array_sum},
                                  {"a least of bools that is one", ir::opcode_t::array_last, 0, ir::opcode_t::array_least},
                                  {"a greatest of structs that is one", ir::opcode_t::array_last, 1, ir::opcode_t::array_greatest}};
    for (const made_t &made : MADE)
    {
        built_program_t built = {};
        build_text(context->allocator, ANY, &built);
        ir::function_t *function = built.built && built.ir.functions.count == 1 ? &built.ir.functions.data[0] : nullptr;
        const uint32_t row = function != nullptr ? _find_nth(function, made.from, made.which) : UINT32_MAX;
        if (row != UINT32_MAX)
        {
            function->instructions.data[row].opcode = made.to;
        }
        PYCO_SCRIPT_CHECK(context, _refused_as(context, made.name, &built, 0, row != UINT32_MAX, TYPES));
    }

    static const char SPANS[] = "filled :: function(&mutable values span[int]) {\n    values.fill(1)\n}\n\ntotal :: function(&mutable values span[int]) int {\n    filled(&mutable values)\n    return values.sum()\n}\n\n"
                                "main :: function() int {\n    numbers := [1, 2]\n    return total(&mutable numbers)\n}\n";
    for (uint32_t trial = 0; trial < 3; trial++)
    {
        built_program_t built = {};
        build_text(context->allocator, SPANS, &built);
        const bool whole = built.built && built.ir.functions.count == 3;
        const uint32_t changed = trial == 1 ? 0 : 1; // `filled`, or `total`
        ir::function_t *function = whole ? &built.ir.functions.data[changed] : nullptr;
        const uint32_t row = whole ? _find(function, trial == 1 ? ir::opcode_t::array_fill : ir::opcode_t::array_sum) : UINT32_MAX;
        const uint32_t make = whole && trial == 2 ? _find(function, ir::opcode_t::span_make) : 0;
        const bool found = row != UINT32_MAX && make != UINT32_MAX;
        if (found && trial == 1)
        {
            function->instructions.data[row].opcode = ir::opcode_t::array_contains;
        }
        if (found && trial == 2)
        {
            function->accesses.data[function->instructions.data[row].first_access].slot = function->accesses.data[function->instructions.data[make].first_access].slot;
        }
        static const char *const RULES[3] = {nullptr, "reaches no array, or a fixed array or a span a method it has not", "an array's method reads a span that is no parameter's"};
        PYCO_SCRIPT_CHECK(context, _refused_as(context, trial == 0 ? "spans as built" : trial == 1 ? "a method no span has" : "a span made here and summed", &built, changed, found, RULES[trial]));
    }
}

// The first `strings_call` of `function` whose function is `code`, or UINT32_MAX.
static uint32_t _strings_call(const ir::function_t *function, core::strings_function_t code)
{
    for (uint32_t index = 0; index < function->instructions.count; index++)
    {
        const ir::instruction_t &row = function->instructions.data[index];
        if (row.opcode == ir::opcode_t::strings_call && row.immediate == static_cast<uint32_t>(code))
        {
            return index;
        }
    }
    return UINT32_MAX;
}

void the_verifier_holds_a_strings_function_to_its_places(test::context_t *context)
{
    // 005-data 10 R5: every `strings_call` as built verifies; then each rule refuses one change of a function's code:
    // past the table's; `to_upper`'s made `to_bytes`'s, its string no []uint8; `from_bytes`' made `to_bytes`'s, its
    // `?string` no []uint8; `to_bytes`' made `from_bytes`', its []uint8 no `?string`; `join`'s made `to_upper`'s,
    // three places for two; and `repeat`'s made a padding's, one operand for two. 10-2's parsers: `parse_int`'s made
    // `parse_float`'s, its `?int` no float's; `parse_float`'s made `parse_int`'s, its `?float64` no integer's;
    // `to_upper`'s made `parse_int`'s, its string no `?T`; `parse_int`'s made `to_upper`'s, its `?int` no string.
    static const char TEXT[] = "import strings\n\nmain :: function() (string, ?string, ?int, ?float64) {\n    bytes := strings.to_bytes(\"hi\")\n"
                               "    text := strings.to_upper(\"a\") + strings.repeat(\"b\", 2) + strings.join([\"c\", \"d\"], \",\") + strings.pad_left(\"e\", 3, '.')\n"
                               "    return text, strings.from_bytes(bytes), strings.parse_int[int](\"7\"), strings.parse_float[float64](\".5\")\n}\n";
    const char *types = "a strings function's destination, sources or operands are not of its signature's types, or it writes into an optional or an enum";
    const char *counts = "it has another number of operands, results, accesses or edges than its form";
    struct trial_t
    {
        core::strings_function_t found;
        uint32_t made;
        const char *message;
    };
    const trial_t TRIALS[] = {
        {core::strings_function_t::to_upper, static_cast<uint32_t>(core::strings_function_t::to_upper), ""},
        {core::strings_function_t::to_upper, core::STRINGS_FUNCTION_COUNT, "a strings function past the table's"},
        {core::strings_function_t::to_upper, static_cast<uint32_t>(core::strings_function_t::to_bytes), types},
        {core::strings_function_t::from_bytes, static_cast<uint32_t>(core::strings_function_t::to_bytes), types},
        {core::strings_function_t::to_bytes, static_cast<uint32_t>(core::strings_function_t::from_bytes), types},
        {core::strings_function_t::join, static_cast<uint32_t>(core::strings_function_t::to_upper), counts},
        {core::strings_function_t::repeat, static_cast<uint32_t>(core::strings_function_t::pad_left), counts},
        {core::strings_function_t::parse_int, static_cast<uint32_t>(core::strings_function_t::parse_float), types},
        {core::strings_function_t::parse_float, static_cast<uint32_t>(core::strings_function_t::parse_int), types},
        {core::strings_function_t::to_upper, static_cast<uint32_t>(core::strings_function_t::parse_int), types},
        {core::strings_function_t::parse_int, static_cast<uint32_t>(core::strings_function_t::to_upper), types},
    };
    for (uint32_t trial = 0; trial < PYCO_SCRIPT_COUNT_OF(TRIALS); trial++)
    {
        built_program_t built = {};
        build_text(context->allocator, TEXT, &built);
        ir::function_t *function = built.built && built.ir.functions.count == 1 ? &built.ir.functions.data[0] : nullptr;
        uint32_t found = function != nullptr ? _strings_call(function, TRIALS[trial].found) : UINT32_MAX;
        if (found != UINT32_MAX)
        {
            function->instructions.data[found].immediate = TRIALS[trial].made;
        }
        core::string_builder_t message = {.bytes = {.allocator = context->allocator}};
        ir::verified_t verified = found != UINT32_MAX ? ir::verify(&built.ir, 0, &message) : ir::verified_t::held;
        uint32_t at = 0;
        bool held = found != UINT32_MAX && (trial == 0 ? verified == ir::verified_t::held : verified == ir::verified_t::violated && core::find(core::view(&message), core::text(TRIALS[trial].message), &at));
        if (!held)
        {
            printf("a strings function, trial %u: found %d, verified %u: %.*s\n", trial, found != UINT32_MAX ? 1 : 0, static_cast<uint32_t>(verified), static_cast<int>(message.bytes.count),
                   reinterpret_cast<const char *>(message.bytes.data));
        }
        PYCO_SCRIPT_CHECK(context, held);
        core::destroy(&message.bytes);
        destroy(&built);
    }
}

// AQ294's program: a construction read through a selector, compiled, and the type the checker recorded at the
// construction's arguments cleared, as a checker that missed it would leave them. The count cleared.
static uint32_t _unrecorded_suffix(const allocator_t *allocator, built_program_t *built)
{
    static const ir_file_t FILE = {"main.pyco", "main :: function() float {\n    a := vec4(1.0, 2.0, 3.0, 4.0)\n    return vec4(a).w\n}\n"};
    compile_program(allocator, allocator, &FILE, 1, true, built);
    uint32_t cleared = 0;
    semantic::file_model_t *file = &built->model.files.data[0];
    for (uint32_t node = 0; built->compiled && node < file->types.count; node++)
    {
        if (semantic::resolution_of(&built->model, 0, node) == semantic::resolution_t::vector_make)
        {
            file->types.data[node] = {0};
            cleared++;
        }
    }
    return cleared;
}

// What `--deliberate-unrecorded-suffix` runs, where asserts are on: the builder's assert that a suffix another follows
// has its type recorded (AQ294) reports and traps (its ctest entry, pyco-script-builder-asserts-a-recorded-suffix).
int deliberate_unrecorded_suffix(void)
{
    built_program_t built = {};
    uint32_t cleared = _unrecorded_suffix(heap_allocator(), &built);
    bool constructed = cleared > 0 && build_ir(&built);
    destroy(&built);
    return constructed ? 0 : 1;
}

void an_unrecorded_suffix_is_refused(test::context_t *context)
{
    // AQ294: a construction a selector follows, with no type recorded at its arguments, is the checker's gap, which
    // the builder refuses, never reading the selector's type as the construction's. With asserts on it is their
    // assert (the ctest entry); without, the build is refused and nothing is built.
    built_program_t built = {};
    uint32_t cleared = _unrecorded_suffix(context->allocator, &built);
    PYCO_SCRIPT_CHECK(context, cleared > 0);
    if constexpr (PYCO_SCRIPT_ASSERTS == 0)
    {
        PYCO_SCRIPT_CHECK(context, !build_ir(&built));
    }
    destroy(&built);
}
