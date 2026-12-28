// tests/ir/capability_tests.cpp - what a program uses of a target's capabilities (plans/003 06 R8): every capability
// read from the IR as built, bytecode declaring them all, each operation of the table using what its trap kinds need,
// and a test-only target lacking one told the first use, in function order, and where it is; and none found where the
// program uses nothing the target lacks.

#include "programs.h"

#include <stdio.h>

using namespace pyco_script;

// A program's capabilities against `declared`, and where the first lack is as `line:column` of the function at
// `function`, or `none`.
static bool _checks_as(test::context_t *context, const char *text, uint32_t declared, uint32_t used, const char *expected, const char *name)
{
    built_program_t built = {};
    build_text(context->allocator, text, &built);
    ir::capabilities_t found = {};
    core::string_builder_t out = {.bytes = {.allocator = context->allocator}};
    bool written = built.built && ir::check_capabilities(&built.ir, declared, &found);
    if (written && found.lacking == 0)
    {
        written = core::append(&out, core::text("none"));
    }
    else if (written)
    {
        source::position_t position = source::position(&built.registry, found.range.start);
        written = core::append(&out, ir::capability_name(found.lacking)) && core::append(&out, core::text(" in function ")) && core::append_unsigned(&out, found.function) &&
                  core::append(&out, core::text(" at ")) && core::append_unsigned(&out, position.line) && core::append_byte(&out, ':') && core::append_unsigned(&out, position.column);
    }
    bool same = written && found.used == used && core::equal(core::view(&out), core::text(expected));
    if (!same)
    {
        printf("%s: %.*s, using 0x%x (built %u)\n", name, static_cast<int>(out.bytes.count), out.bytes.data, found.used, built.built);
    }
    core::destroy(&out.bytes);
    destroy(&built);
    return same;
}

static uint32_t _without(uint32_t capability)
{
    return ir::CAPABILITIES_BYTECODE & ~capability;
}

// M3's capabilities, every one but structs' (005/01), an enum with payloads' (005/03), strings' (005/05), arrays'
// (005/06), maps' (005/07), `math`'s (005/09) and a host's functions' (007-boundary 02).
static const uint32_t M3_CAPABILITIES =
    ir::CAPABILITIES_BYTECODE & ~(ir::CAPABILITY_STRUCTURES | ir::CAPABILITY_ENUMERATIONS | ir::CAPABILITY_STRINGS | ir::CAPABILITY_ARRAYS | ir::CAPABILITY_MAPS | ir::CAPABILITY_MATH | ir::CAPABILITY_HOST);

void capabilities_are_read_from_the_ir(test::context_t *context)
{
    // Each of M3's: 64-bit integers and float64 in a signature, a subtraction and a conversion that may trap, a step
    // and calls, a function that calls itself, and a `return` inside an `if`. Bytecode declares them all, structs'
    // since 005/01's compiler and an enum with payloads' since 005/03-2's.
    const char *everything = "deeper :: function(depth int64) float64 {\n    if depth == 0 {\n        return 0.5\n    }\n    return deeper(depth - 1)\n}\n\n"
                             "main :: function() int {\n    count := 0\n    while count < 2 {\n        count = wrapping_add(count, 1)\n    }\n    return int(deeper(3)) + count\n}\n";
    PYCO_SCRIPT_CHECK(context, _checks_as(context, everything, ir::CAPABILITIES_BYTECODE, M3_CAPABILITIES, "none", "every capability"));
    PYCO_SCRIPT_CHECK(context, _checks_as(context, "main :: function() int {\n    return 1\n}\n", ir::CAPABILITIES_BYTECODE, 0, "none", "no capability"));
    // A `math` operation needs `math` (005/09 R15), and a target without it is refused at the call.
    const char *rounded = "import math\n\nmain :: function() float {\n    return math.floor(2.5)\n}\n";
    PYCO_SCRIPT_CHECK(context, _checks_as(context, rounded, ir::CAPABILITIES_BYTECODE, ir::CAPABILITY_MATH, "none", "math"));
    PYCO_SCRIPT_CHECK(context, _checks_as(context, rounded, _without(ir::CAPABILITY_MATH), ir::CAPABILITY_MATH, "math in function 0 at 4:12", "math without it"));
    // Mutual recursion is one component of the call graph; a chain of calls with no cycle is none.
    const char *mutual = "even :: function(n int) bool {\n    if n == 0 {\n        return true\n    }\n    return odd(wrapping_sub(n, 1))\n}\n\n"
                         "odd :: function(n int) bool {\n    if n == 0 {\n        return false\n    }\n    return even(wrapping_sub(n, 1))\n}\n\nmain :: function() bool {\n    return even(4)\n}\n";
    PYCO_SCRIPT_CHECK(context, _checks_as(context, mutual, ir::CAPABILITIES_BYTECODE, ir::CAPABILITY_COUNTS | ir::CAPABILITY_RECURSION | ir::CAPABILITY_EXITS, "none", "mutual recursion"));
    PYCO_SCRIPT_CHECK(context, _checks_as(context, mutual, _without(ir::CAPABILITY_RECURSION), ir::CAPABILITY_COUNTS | ir::CAPABILITY_RECURSION | ir::CAPABILITY_EXITS, "recursion in function 0 at 5:12", "mutual recursion lacked"));
    // A cycle of three: each function's low link reaches the first only through the one it called (Tarjan's).
    const char *three = "first :: function(n int) int {\n    if n == 0 {\n        return 0\n    }\n    return second(wrapping_sub(n, 1))\n}\n\n"
                        "second :: function(n int) int {\n    return third(n)\n}\n\nthird :: function(n int) int {\n    return first(n)\n}\n\nmain :: function() int {\n    return first(3)\n}\n";
    PYCO_SCRIPT_CHECK(context, _checks_as(context, three, _without(ir::CAPABILITY_RECURSION), ir::CAPABILITY_COUNTS | ir::CAPABILITY_RECURSION | ir::CAPABILITY_EXITS, "recursion in function 0 at 5:12", "a cycle of three lacked"));
    const char *chain = "inner :: function() int {\n    return 1\n}\n\nouter :: function() int {\n    return inner()\n}\n\nmain :: function() int {\n    return outer()\n}\n";
    PYCO_SCRIPT_CHECK(context, _checks_as(context, chain, _without(ir::CAPABILITY_RECURSION), ir::CAPABILITY_COUNTS, "none", "calls with no cycle"));
    // AQ295: a vector, a `quat` and a matrix are structs' alone, never an enum's (their kinds fell through a list of
    // what an enum's is not).
    const char *math = "main :: function() float {\n    v := vec3(1.0, 2.0, 3.0)\n    q := quat{}\n    m := mat3{}\n    return v.x + q.w + m.c0.x\n}\n";
    PYCO_SCRIPT_CHECK(context, _checks_as(context, math, ir::CAPABILITIES_BYTECODE, ir::CAPABILITY_STRUCTURES, "none", "vectors, a quat and a matrix"));
    // The passes only remove what a program uses: a checked product of constants folds, and with it the trap.
    built_program_t built = {};
    build_text(context->allocator, "main :: function() int {\n    small := 3\n    return small * 4\n}\n", &built);
    ir::capabilities_t before = {};
    ir::capabilities_t after = {};
    PYCO_SCRIPT_CHECK(context, built.built && ir::check_capabilities(&built.ir, ir::CAPABILITIES_BYTECODE, &before) && before.used == ir::CAPABILITY_TRAPS);
    PYCO_SCRIPT_CHECK(context, optimize_program(&built) && ir::check_capabilities(&built.ir, ir::CAPABILITIES_BYTECODE, &after) && after.used == 0);
    destroy(&built);
    // Refused, the check says so and leaks nothing; whole, it finds what it finds with nothing refused.
    bool clean = true;
    uint64_t refused = 1;
    for (; refused < 1000 && clean; refused++)
    {
        core::tracking_allocator_t tracking = {.parent = context->allocator};
        built_program_t checked = {};
        build_text(core::allocator_of(&tracking), everything, &checked);
        ir::capabilities_t found = {};
        tracking.fail_at = core::allocation_count(&tracking) + refused;
        bool whole = checked.built && ir::check_capabilities(&checked.ir, ir::CAPABILITIES_BYTECODE, &found);
        tracking.fail_at = 0;
        clean = checked.built && (!whole || (found.used == M3_CAPABILITIES && found.lacking == 0));
        destroy(&checked);
        clean = clean && core::live_count(&tracking) == 0 && core::error_count(&tracking) == 0;
        core::destroy(&tracking);
        if (whole)
        {
            break;
        }
    }
    PYCO_SCRIPT_CHECK(context, clean && refused >= 2 && refused < 1000);
}

void every_trap_kind_needs_its_capability(test::context_t *context)
{
    // From the operation table, not from programs picked by hand: each operation in turn as the one instruction of
    // `main`, which uses what its row's kinds need, `traps` for 03's four, 04's `assertion_failed` and 08's two (005/04
    // R11), and 10's two (005/05), `array_empty`, `empty_separator`, `invalid_step` and `negative_count` (005/06), and
    // an interface value's `empty_interface` (006/02 R4); and `counts` for V14's budget and depth and a call's room;
    // and `host` for a host's function's ends (007-boundary 02). Every kind is one of the three, and some row gives
    // each, so each is held.
    const uint32_t trapping = ir::TRAP_INTEGER_OVERFLOW | ir::TRAP_DIVISION_BY_ZERO | ir::TRAP_SHIFT_OUT_OF_RANGE | ir::TRAP_CONVERSION_OUT_OF_RANGE | ir::TRAP_ASSERTION_FAILED | ir::TRAP_NONE_UNWRAPPED |
                              ir::TRAP_FAILURE_UNWRAPPED | ir::TRAP_INDEX_OUT_OF_BOUNDS | ir::TRAP_STRING_BOUNDARY | ir::TRAP_ARRAY_EMPTY | ir::TRAP_EMPTY_SEPARATOR | ir::TRAP_INVALID_STEP | ir::TRAP_NEGATIVE_COUNT |
                              ir::TRAP_EMPTY_INTERFACE;
    const uint32_t counting = ir::TRAP_BUDGET_EXHAUSTED | ir::TRAP_STACK_OVERFLOW | ir::TRAP_OUT_OF_MEMORY;
    const uint32_t hosted = ir::TRAP_HOST_TRAP | ir::TRAP_HOST_BREACH | ir::TRAP_NO_HOST;
    uint32_t every = 0;
    for (uint32_t kind = static_cast<uint32_t>(ir::trap_t::integer_overflow); kind < ir::TRAP_COUNT; kind++)
    {
        every |= ir::trap_bit(static_cast<ir::trap_t>(kind));
    }
    PYCO_SCRIPT_CHECK(context, (trapping | counting | hosted) == every && (trapping & counting) == 0 && ((trapping | counting) & hosted) == 0);
    built_program_t built = {};
    build_text(context->allocator, "main :: function() int {\n    return 1\n}\n", &built);
    PYCO_SCRIPT_REQUIRE(context, built.built && built.ir.functions.count == 1 && built.ir.functions.data[0].instructions.count == 1);
    ir::instruction_t *only = &built.ir.functions.data[0].instructions.data[0];
    uint32_t given = 0;
    for (uint32_t index = 0; index < ir::opcode_count(); index++)
    {
        ir::opcode_t opcode = static_cast<ir::opcode_t>(index);
        const ir::operation_info_t &info = ir::operation_info(opcode);
        only->opcode = opcode;
        // A call's immediate, 0, is `main` itself.
        uint32_t expected = ((info.traps & trapping) != 0 ? ir::CAPABILITY_TRAPS : 0) | ((info.traps & counting) != 0 ? ir::CAPABILITY_COUNTS : 0) | ((info.traps & hosted) != 0 ? ir::CAPABILITY_HOST : 0) |
                            (opcode == ir::opcode_t::call ? ir::CAPABILITY_RECURSION : 0) | (ir::is_math_operation(opcode) ? ir::CAPABILITY_MATH : 0);
        ir::capabilities_t found = {};
        bool held = ir::check_capabilities(&built.ir, ir::CAPABILITIES_BYTECODE, &found) && found.used == expected && found.lacking == 0;
        if (!held)
        {
            printf("%.*s: its row gives traps 0x%x, and it uses 0x%x, not 0x%x\n", static_cast<int>(info.name.length), info.name.data, info.traps, found.used, expected);
        }
        PYCO_SCRIPT_CHECK(context, held);
        given |= info.traps;
    }
    PYCO_SCRIPT_CHECK(context, given == every);
    destroy(&built);
}

void a_target_lacking_a_capability_is_told_where(test::context_t *context)
{
    // The first use in function order, at its instruction's range, or at the function's name for a signature's type
    // and a region's exit.
    PYCO_SCRIPT_CHECK(context, _checks_as(context, "main :: function() int {\n    wide := int64(5)\n    return int(wide + 1)\n}\n", _without(ir::CAPABILITY_INT64), ir::CAPABILITY_INT64 | ir::CAPABILITY_TRAPS,
                                          "int64 in function 0 at 3:21", "int64 lacked"));
    const char *halves = "half :: function(value float64) float64 {\n    return value / 2.0\n}\n\nmain :: function() int {\n    return int(half(3.0))\n}\n";
    PYCO_SCRIPT_CHECK(context, _checks_as(context, halves, _without(ir::CAPABILITY_FLOAT64), ir::CAPABILITY_FLOAT64 | ir::CAPABILITY_TRAPS | ir::CAPABILITY_COUNTS, "float64 in function 0 at 1:1", "float64 lacked"));
    PYCO_SCRIPT_CHECK(context, _checks_as(context, "main :: function() int {\n    count := 7\n    return count / 2\n}\n", _without(ir::CAPABILITY_TRAPS), ir::CAPABILITY_TRAPS, "traps in function 0 at 3:18", "traps lacked"));
    const char *loop = "main :: function() int {\n    count := 0\n    while count < 3 {\n        count = wrapping_add(count, 1)\n    }\n    return count\n}\n";
    PYCO_SCRIPT_CHECK(context, _checks_as(context, loop, _without(ir::CAPABILITY_COUNTS), ir::CAPABILITY_COUNTS, "counts in function 0 at 3:5", "counts lacked"));
    const char *again = "again :: function(n int) int {\n    if n <= 0 {\n        return 0\n    }\n    return again(wrapping_sub(n, 1))\n}\n\nmain :: function() int {\n    return again(3)\n}\n";
    uint32_t again_uses = ir::CAPABILITY_COUNTS | ir::CAPABILITY_RECURSION | ir::CAPABILITY_EXITS;
    PYCO_SCRIPT_CHECK(context, _checks_as(context, again, _without(ir::CAPABILITY_RECURSION), again_uses, "recursion in function 0 at 5:12", "recursion lacked"));
    PYCO_SCRIPT_CHECK(context, _checks_as(context, again, _without(ir::CAPABILITY_EXITS), again_uses, "exits in function 0 at 1:1", "exits lacked"));
    // A 64-bit value only ever passed between blocks, as a loop's slot no instruction reads.
    const char *carried = "main :: function() int {\n    wide := int64(0)\n    count := 0\n    while count < 2 {\n        count = wrapping_add(count, 1)\n        wide = int64(1)\n    }\n    return count\n}\n";
    PYCO_SCRIPT_CHECK(context, _checks_as(context, carried, _without(ir::CAPABILITY_INT64), ir::CAPABILITY_INT64 | ir::CAPABILITY_COUNTS, "int64 in function 0 at 4:5", "int64 in edges' arguments lacked"));
    // A struct only in a function's slots, never its signature: at the first instruction that reaches a slot. Bytecode
    // has structs, so a target without them is made for the case.
    const char *spot = "point :: struct { x int }\n\nmain :: function() int {\n    base := 2\n    spot := point { .x = base }\n    return spot.x\n}\n";
    PYCO_SCRIPT_CHECK(context, _checks_as(context, spot, _without(ir::CAPABILITY_STRUCTURES), ir::CAPABILITY_STRUCTURES, "structs in function 0 at 5:13", "structs lacked"));
    PYCO_SCRIPT_CHECK(context, _checks_as(context, spot, ir::CAPABILITIES_BYTECODE, ir::CAPABILITY_STRUCTURES, "none", "structs on bytecode"));
    // A string, and a struct whose field holds one: at the literal's copy into `first`, the first instruction that
    // reaches a slot of a type that holds one.
    const char *named = "named :: struct { name string, count int }\n\nmain :: function() int {\n    first := \"a\"\n    held := named { .name = first + first }\n    plain := named{}\n    return held.count + plain.count\n}\n";
    PYCO_SCRIPT_CHECK(context, _checks_as(context, named, _without(ir::CAPABILITY_STRINGS), ir::CAPABILITY_STRUCTURES | ir::CAPABILITY_STRINGS | ir::CAPABILITY_COUNTS | ir::CAPABILITY_TRAPS, "strings in function 0 at 4:14", "strings lacked"));
    // A target lacking only what the program does not use finds nothing.
    PYCO_SCRIPT_CHECK(context, _checks_as(context, loop, _without(ir::CAPABILITY_FLOAT64), ir::CAPABILITY_COUNTS, "none", "a lack the program does not meet"));
}
