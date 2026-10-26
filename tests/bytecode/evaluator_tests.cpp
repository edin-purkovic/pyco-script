// tests/bytecode/evaluator_tests.cpp - the bytecode evaluator (plans/003 07 R10) on hand-built programs: each family of
// the table run on its operands, calls through windows with several results and write-backs, the host's limits counted
// as the IR interpreter counts them, and malformed code refused. From 07-2 every example is run by it as well.

#include "cases.h"

#include "evaluator/evaluator.h"

#include <stdio.h>

using namespace pyco;
using bytecode::instruction_t;
using bytecode::opcode_t;
using bytecode::type_t;

static const evaluator::limits_t LIMITS = {.recursion_limit = 64, .step_budget = 10000};

static instruction_t _op(opcode_t opcode, uint8_t a, uint8_t b, uint8_t c)
{
    return {.opcode = opcode, .a = a, .b = b, .c = c, .d = 0, .word = 0};
}

static instruction_t _word(opcode_t opcode, uint8_t a, uint8_t b, uint32_t word)
{
    return {.opcode = opcode, .a = a, .b = b, .c = 0, .d = 0, .word = word};
}

static uint8_t _type(type_t type)
{
    return static_cast<uint8_t>(type);
}

// Whether the function returned `expected`, each result's bits, printed when it did not.
static bool _returned(test::context_t *context, const bytecode::program_t *program, uint32_t function, core::view_t<const uint64_t> arguments, const evaluator::limits_t &limits, core::view_t<const uint64_t> expected, const char *name)
{
    evaluator::outcome_t outcome = {.allocator = context->allocator};
    evaluator::ran_t ran = evaluator::run(program, function, arguments, limits, &outcome);
    bool same = ran == evaluator::ran_t::ran && outcome.trap == bytecode::trap_t::none && outcome.results.count == expected.count;
    for (uint32_t index = 0; same && index < expected.count; index++)
    {
        same = outcome.results.data[index] == expected.data[index];
    }
    if (!same)
    {
        printf("%s: ran %u, trap %u, %u results:", name, static_cast<uint32_t>(ran), static_cast<uint32_t>(outcome.trap), outcome.results.count);
        for (uint32_t index = 0; index < outcome.results.count; index++)
        {
            printf(" 0x%llx", static_cast<unsigned long long>(outcome.results.data[index]));
        }
        printf("\n");
    }
    evaluator::destroy(&outcome);
    return same;
}

// Whether the function trapped with `trap` at the instruction at `offset`, its range starting at `start`.
static bool _trapped(test::context_t *context, const bytecode::program_t *program, uint32_t function, core::view_t<const uint64_t> arguments, const evaluator::limits_t &limits, bytecode::trap_t trap, uint32_t in, uint32_t offset, uint32_t start,
                     const char *name)
{
    evaluator::outcome_t outcome = {.allocator = context->allocator};
    evaluator::ran_t ran = evaluator::run(program, function, arguments, limits, &outcome);
    bool same = ran == evaluator::ran_t::ran && outcome.trap == trap && outcome.function == in && outcome.offset == offset && outcome.range.start._value == start;
    if (!same)
    {
        printf("%s: ran %u, trap %u in function %u at %u, range from %u\n", name, static_cast<uint32_t>(ran), static_cast<uint32_t>(outcome.trap), outcome.function, outcome.offset, outcome.range.start._value);
    }
    evaluator::destroy(&outcome);
    return same;
}

static uint64_t _float64(double value)
{
    return core::bits_of(value);
}

void the_evaluator_runs_each_family(test::context_t *context)
{
    static const type_t INT32_INT32[] = {type_t::int32, type_t::int32};
    static const type_t INT32_3[] = {type_t::int32, type_t::int32, type_t::int32};
    static const type_t INT8[] = {type_t::int8};
    static const type_t IMMEDIATES[] = {type_t::int8, type_t::uint16, type_t::float32, type_t::int8};
    static const type_t LOADS[] = {type_t::float64, type_t::int64, type_t::int64};
    static const type_t FLOAT64_FLOAT64[] = {type_t::float64, type_t::float64};
    static const type_t INT32[] = {type_t::int32};
    static const type_t UINT32[] = {type_t::uint32};
    static const type_t EXTENDED_IN[] = {type_t::int8, type_t::int8, type_t::uint32};
    static const type_t EXTENDED_OUT[] = {type_t::int8, type_t::uint32, type_t::int8, type_t::float64};
    static const type_t INT16_3[] = {type_t::int16, type_t::int16, type_t::int16};
    static const type_t CLAMPED[] = {type_t::int16, type_t::boolean, type_t::boolean};
    // 0: the sum, the product and a shift, all checked.
    static const instruction_t ARITHMETIC[] = {_op(opcode_t::add_int32, 2, 0, 1), _op(opcode_t::multiply_int32, 3, 0, 1), _op(opcode_t::shift_left_int32, 4, 0, 1), _op(opcode_t::return_values, 2, 3, 0)};
    // 1: immediates, each extended as its type: offsets 0, 2, 4, 6, 8.
    static const instruction_t IMMEDIATE[] = {_word(opcode_t::add_immediate_int8, 1, 0, 0xFFFFFFFF), _word(opcode_t::load_immediate, 2, _type(type_t::uint16), 0xFFFF),
                                              _word(opcode_t::load_immediate, 3, _type(type_t::float32), 0x3FC00000), _word(opcode_t::subtract_immediate_int8, 4, 0, 100), _op(opcode_t::return_values, 1, 4, 0)};
    // 2: the pool and a move.
    static const instruction_t LOAD[] = {_word(opcode_t::load_constant, 0, _type(type_t::float64), 0), _word(opcode_t::load_constant, 1, _type(type_t::int64), 1), _op(opcode_t::move, 2, 1, 0), _op(opcode_t::return_values, 0, 3, 0)};
    static const uint64_t POOL[] = {0x4004000000000000ull, UINT64_MAX};
    // 3: 1 when x < y, else 0, through `unless`, which a NaN takes: offsets 0, 2, 4, 5, 7.
    static const instruction_t BRANCH[] = {_word(opcode_t::branch_unless_less_float64, 0, 1, 3), _word(opcode_t::load_immediate, 2, _type(type_t::int32), 1), _op(opcode_t::return_values, 2, 1, 0),
                                           _word(opcode_t::load_immediate, 2, _type(type_t::int32), 0), _op(opcode_t::return_values, 2, 1, 0)};
    // 4: 20 below -3, else 10, by a short immediate: offsets 0, 2, 4, 5, 7.
    static const instruction_t SHORT[] = {{.opcode = opcode_t::branch_less_signed_short, .a = 0, .b = 0xFD, .c = 0xFF, .d = 0, .word = 3}, _word(opcode_t::load_immediate, 1, _type(type_t::int32), 10), _op(opcode_t::return_values, 1, 1, 0), _word(opcode_t::load_immediate, 1, _type(type_t::int32), 20), _op(opcode_t::return_values, 1, 1, 0)};
    // 5: a jump table from 1, its entries at 5, 8 and 11, its default at 2.
    static const instruction_t TABLE_CODE[] = {_word(opcode_t::jump_table, 0, 0, 0),
                                               _word(opcode_t::load_immediate, 1, _type(type_t::int32), 100),
                                               _op(opcode_t::return_values, 1, 1, 0),
                                               _word(opcode_t::load_immediate, 1, _type(type_t::int32), 1),
                                               _op(opcode_t::return_values, 1, 1, 0),
                                               _word(opcode_t::load_immediate, 1, _type(type_t::int32), 2),
                                               _op(opcode_t::return_values, 1, 1, 0),
                                               _word(opcode_t::load_immediate, 1, _type(type_t::int32), 3),
                                               _op(opcode_t::return_values, 1, 1, 0)};
    static const int32_t TABLE[] = {3, 6, 9};
    // 6: the extended page, an abc row, an abc_count one with a narrower count, and two ab ones.
    static const instruction_t EXTENDED[] = {_op(opcode_t::saturating_add_int8, 3, 0, 1), _op(opcode_t::rotate_left_uint32, 4, 2, 0), _op(opcode_t::wrap_to_int8, 5, 2, 0), _op(opcode_t::convert_unsigned_to_float64, 6, 2, 0),
                                             _op(opcode_t::return_values, 3, 4, 0)};
    // 7: clamp's fourth register, and comparisons as values.
    static const instruction_t CLAMP[] = {{.opcode = opcode_t::clamp_signed, .a = 3, .b = 0, .c = 1, .d = 2, .word = 0}, _op(opcode_t::less_signed, 4, 0, 1), _op(opcode_t::equal, 5, 3, 0), _op(opcode_t::return_values, 3, 3, 0)};
    const hand_function_t functions[] = {
        {.name = "arithmetic", .parameters = {INT32_INT32, 2}, .results = {INT32_3, 3}, .write_back_count = 0, .frame_size = 5, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {ARITHMETIC, 4}, .name_range = {}},
        {.name = "immediates", .parameters = {INT8, 1}, .results = {IMMEDIATES, 4}, .write_back_count = 0, .frame_size = 5, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {IMMEDIATE, 5}, .name_range = {}},
        {.name = "loads", .parameters = {}, .results = {LOADS, 3}, .write_back_count = 0, .frame_size = 3, .constants = {POOL, 2}, .table = {}, .table_low = 0, .table_default = 0, .code = {LOAD, 4}, .name_range = {}},
        {.name = "less", .parameters = {FLOAT64_FLOAT64, 2}, .results = {INT32, 1}, .write_back_count = 0, .frame_size = 3, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {BRANCH, 5}, .name_range = {}},
        {.name = "small", .parameters = {INT32, 1}, .results = {INT32, 1}, .write_back_count = 0, .frame_size = 2, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {SHORT, 5}, .name_range = {}},
        {.name = "table", .parameters = {UINT32, 1}, .results = {INT32, 1}, .write_back_count = 0, .frame_size = 2, .constants = {}, .table = {TABLE, 3}, .table_low = 1, .table_default = 0, .code = {TABLE_CODE, 9}, .name_range = {}},
        {.name = "extended", .parameters = {EXTENDED_IN, 3}, .results = {EXTENDED_OUT, 4}, .write_back_count = 0, .frame_size = 7, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {EXTENDED, 5}, .name_range = {}},
        {.name = "clamp", .parameters = {INT16_3, 3}, .results = {CLAMPED, 3}, .write_back_count = 0, .frame_size = 6, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {CLAMP, 4}, .name_range = {}},
    };
    bytecode::program_t program = {};
    PYCO_REQUIRE(context, build_hand(context->allocator, functions, PYCO_COUNT_OF(functions), true, &program));
    {
        const uint64_t arguments[] = {3, 4};
        const uint64_t expected[] = {7, 12, 48};
        PYCO_CHECK(context, _returned(context, &program, 0, {arguments, 2}, LIMITS, {expected, 3}, "arithmetic"));
        const uint64_t overflowing[] = {INT32_MAX, 1};
        PYCO_CHECK(context, _trapped(context, &program, 0, {overflowing, 2}, LIMITS, bytecode::trap_t::integer_overflow, 0, 0, 10, "an overflowing sum"));
        const uint64_t past[] = {1, 32};
        PYCO_CHECK(context, _trapped(context, &program, 0, {past, 2}, LIMITS, bytecode::trap_t::shift_out_of_range, 0, 2, 12, "a shift past the width"));
    }
    {
        const uint64_t arguments[] = {5};
        const uint64_t expected[] = {4, 0xFFFF, 0x3FC00000, static_cast<uint64_t>(-95)};
        PYCO_CHECK(context, _returned(context, &program, 1, {arguments, 1}, LIMITS, {expected, 4}, "immediates"));
        const uint64_t minimum[] = {static_cast<uint64_t>(-128)};
        PYCO_CHECK(context, _trapped(context, &program, 1, {minimum, 1}, LIMITS, bytecode::trap_t::integer_overflow, 1, 0, 10, "an immediate's overflow"));
    }
    {
        const uint64_t expected[] = {_float64(2.5), UINT64_MAX, UINT64_MAX};
        PYCO_CHECK(context, _returned(context, &program, 2, {}, LIMITS, {expected, 3}, "loads"));
    }
    {
        const uint64_t below[] = {_float64(1.0), _float64(2.0)};
        const uint64_t above[] = {_float64(2.0), _float64(1.0)};
        const uint64_t nan[] = {_float64(__builtin_nan("")), _float64(1.0)};
        const uint64_t one[] = {1};
        const uint64_t zero[] = {0};
        PYCO_CHECK(context, _returned(context, &program, 3, {below, 2}, LIMITS, {one, 1}, "1 < 2"));
        PYCO_CHECK(context, _returned(context, &program, 3, {above, 2}, LIMITS, {zero, 1}, "2 < 1"));
        PYCO_CHECK(context, _returned(context, &program, 3, {nan, 2}, LIMITS, {zero, 1}, "NaN < 1"));
    }
    {
        const uint64_t ten[] = {10};
        const uint64_t twenty[] = {20};
        const uint64_t minus_four[] = {static_cast<uint64_t>(-4)};
        const uint64_t minus_three[] = {static_cast<uint64_t>(-3)};
        PYCO_CHECK(context, _returned(context, &program, 4, {minus_four, 1}, LIMITS, {twenty, 1}, "-4 < -3"));
        PYCO_CHECK(context, _returned(context, &program, 4, {minus_three, 1}, LIMITS, {ten, 1}, "-3 < -3"));
    }
    {
        const uint64_t selectors[] = {0, 1, 2, 3, 4};
        const uint64_t expected[] = {100, 1, 2, 3, 100};
        for (uint32_t index = 0; index < 5; index++)
        {
            PYCO_CHECK(context, _returned(context, &program, 5, {selectors + index, 1}, LIMITS, {expected + index, 1}, "a table's entry"));
        }
    }
    {
        const uint64_t arguments[] = {100, 100, 0x80000001};
        const uint64_t expected[] = {127, 0x18, 1, _float64(2147483649.0)};
        PYCO_CHECK(context, _returned(context, &program, 6, {arguments, 3}, LIMITS, {expected, 4}, "the extended page"));
    }
    {
        const uint64_t above[] = {5, 0, 3};
        const uint64_t expected_above[] = {3, 0, 0};
        const uint64_t below[] = {static_cast<uint64_t>(-1), 0, 3};
        const uint64_t expected_below[] = {0, 1, 0};
        const uint64_t inside[] = {2, 0, 3};
        const uint64_t expected_inside[] = {2, 0, 1};
        PYCO_CHECK(context, _returned(context, &program, 7, {above, 3}, LIMITS, {expected_above, 3}, "clamped from above"));
        PYCO_CHECK(context, _returned(context, &program, 7, {below, 3}, LIMITS, {expected_below, 3}, "clamped from below"));
        PYCO_CHECK(context, _returned(context, &program, 7, {inside, 3}, LIMITS, {expected_inside, 3}, "not clamped"));
    }
    bytecode::destroy(&program);
}

// `caller` keeps two values below a window of two arguments to `divide`, whose two results come back there; `count`
// calls itself to its argument's depth; `swap` writes both of its `&mutable` parameters back.
static const type_t INT32_[] = {type_t::int32};
static const type_t INT32_INT32_[] = {type_t::int32, type_t::int32};
static const type_t INT32_3_[] = {type_t::int32, type_t::int32, type_t::int32};
static const instruction_t CALLER[] = {_word(opcode_t::load_immediate, 1, _type(type_t::int32), 7),           // 0
                                       _op(opcode_t::move, 3, 0, 0),                                          // 2
                                       _op(opcode_t::move, 4, 1, 0),                                          // 3
                                       {.opcode = opcode_t::call, .a = 3, .b = 2, .c = 2, .d = 0, .word = 1}, // 4
                                       _op(opcode_t::move, 2, 1, 0),                                          // 6
                                       _op(opcode_t::return_values, 2, 3, 0)};                                // 7
static const instruction_t DIVIDE[] = {_op(opcode_t::divide_int32, 2, 0, 1), _op(opcode_t::remainder_int32, 3, 0, 1), _op(opcode_t::return_values, 2, 2, 0)};
static const instruction_t COUNT[] = {{.opcode = opcode_t::branch_equal_signed_short, .a = 0, .b = 0, .c = 0, .d = 0, .word = 7}, // 0
                                      _word(opcode_t::subtract_immediate_int32, 1, 0, 1),                                         // 2
                                      {.opcode = opcode_t::call, .a = 1, .b = 1, .c = 1, .d = 0, .word = 2},                      // 4
                                      _word(opcode_t::add_immediate_int32, 1, 1, 1),                                              // 6
                                      _op(opcode_t::return_values, 1, 1, 0),                                                      // 8
                                      _op(opcode_t::return_values, 0, 1, 0)};                                                     // 9
static const instruction_t SWAP[] = {_op(opcode_t::move, 2, 0, 0), _op(opcode_t::return_values, 1, 2, 0)};
static const instruction_t SPIN[] = {_op(opcode_t::step, 0, 0, 0),                                                                                           // 0
                                     _word(opcode_t::subtract_immediate_int32, 0, 0, 1),                                                                     // 1
                                     {.opcode = opcode_t::branch_not_equal_signed_short, .a = 0, .b = 0, .c = 0, .d = 0, .word = static_cast<uint32_t>(-5)}, // 3
                                     _op(opcode_t::return_values, 0, 1, 0)};                                                                                 // 5
// `turn` and `rotate` return their values from r1, so each value's register is one later than where it goes and the
// two overlap: `turns` and `rotations` call them through a window at r1 and return what came back.
static const instruction_t TURN[] = {_op(opcode_t::move, 2, 0, 0), _op(opcode_t::return_values, 1, 2, 0)};
static const instruction_t ROTATE[] = {_op(opcode_t::move, 3, 0, 0), _op(opcode_t::return_values, 1, 3, 0)};
static const instruction_t TURNS[] = {_word(opcode_t::load_immediate, 1, _type(type_t::int32), 1),               // 0
                                      _word(opcode_t::load_immediate, 2, _type(type_t::int32), 2),               // 2
                                      {.opcode = opcode_t::call, .a = 1, .b = 2, .c = 2, .d = 0, .word = 5},     // 4
                                      _op(opcode_t::return_values, 1, 2, 0)};                                    // 6
static const instruction_t ROTATIONS[] = {_word(opcode_t::load_immediate, 1, _type(type_t::int32), 1),           // 0
                                          _word(opcode_t::load_immediate, 2, _type(type_t::int32), 2),           // 2
                                          _word(opcode_t::load_immediate, 3, _type(type_t::int32), 3),           // 4
                                          {.opcode = opcode_t::call, .a = 1, .b = 3, .c = 3, .d = 0, .word = 6}, // 6
                                          _op(opcode_t::return_values, 1, 3, 0)};                                // 8
static const hand_function_t CALLS[] = {
    {.name = "caller", .parameters = {INT32_, 1}, .results = {INT32_3_, 3}, .write_back_count = 0, .frame_size = 5, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {CALLER, 6}, .name_range = {{5}, {6}}},
    {.name = "divide", .parameters = {INT32_INT32_, 2}, .results = {INT32_INT32_, 2}, .write_back_count = 0, .frame_size = 4, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {DIVIDE, 3}, .name_range = {{6}, {7}}},
    {.name = "count", .parameters = {INT32_, 1}, .results = {INT32_, 1}, .write_back_count = 0, .frame_size = 2, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {COUNT, 6}, .name_range = {{7}, {8}}},
    {.name = "swap", .parameters = {INT32_INT32_, 2}, .results = {INT32_INT32_, 2}, .write_back_count = 2, .frame_size = 3, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {SWAP, 2}, .name_range = {{8}, {9}}},
    {.name = "spin", .parameters = {INT32_, 1}, .results = {INT32_, 1}, .write_back_count = 0, .frame_size = 1, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {SPIN, 4}, .name_range = {{9}, {10}}},
    {.name = "turn", .parameters = {INT32_INT32_, 2}, .results = {INT32_INT32_, 2}, .write_back_count = 0, .frame_size = 3, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {TURN, 2}, .name_range = {{10}, {11}}},
    {.name = "rotate", .parameters = {INT32_3_, 3}, .results = {INT32_3_, 3}, .write_back_count = 0, .frame_size = 4, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {ROTATE, 2}, .name_range = {{11}, {12}}},
    {.name = "turns", .parameters = {INT32_, 1}, .results = {INT32_INT32_, 2}, .write_back_count = 0, .frame_size = 3, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {TURNS, 4}, .name_range = {{12}, {13}}},
    {.name = "rotations", .parameters = {INT32_, 1}, .results = {INT32_3_, 3}, .write_back_count = 0, .frame_size = 4, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {ROTATIONS, 5}, .name_range = {{13}, {14}}},
};

void the_evaluator_calls_through_windows(test::context_t *context)
{
    // A window's arguments are the callee's first registers, its results come back to the window's start, and the
    // caller's registers below the window stay as they were. A division by zero in the callee is the callee's trap.
    bytecode::program_t program = {};
    PYCO_REQUIRE(context, build_hand(context->allocator, CALLS, PYCO_COUNT_OF(CALLS), true, &program));
    const uint64_t twenty_three[] = {23};
    const uint64_t divided[] = {7, 3, 2};
    PYCO_CHECK(context, _returned(context, &program, 0, {twenty_three, 1}, LIMITS, {divided, 3}, "a window"));
    const uint64_t by_zero[] = {1, 0};
    PYCO_CHECK(context, _trapped(context, &program, 1, {by_zero, 2}, LIMITS, bytecode::trap_t::division_by_zero, 1, 0, 10, "a division by zero"));
    const uint64_t five[] = {5};
    PYCO_CHECK(context, _returned(context, &program, 2, {five, 1}, LIMITS, {five, 1}, "a recursion"));
    const uint64_t pair[] = {1, 2};
    const uint64_t swapped[] = {2, 1};
    PYCO_CHECK(context, _returned(context, &program, 3, {pair, 2}, LIMITS, {swapped, 2}, "two write-backs"));
    // Two values and three, each from one register past where it goes, come back to the window's start in order.
    const uint64_t zero[] = {0};
    const uint64_t turned[] = {2, 1};
    const uint64_t rotated[] = {2, 3, 1};
    PYCO_CHECK(context, _returned(context, &program, 7, {zero, 1}, LIMITS, {turned, 2}, "two values from r1"));
    PYCO_CHECK(context, _returned(context, &program, 8, {zero, 1}, LIMITS, {rotated, 3}, "three values from r1"));
    // Refused at each allocation of a run in turn, the evaluator says so, with nothing leaked.
    bool clean = true;
    uint64_t refused = 1;
    for (; refused < 1000 && clean; refused++)
    {
        core::tracking_allocator_t tracking = {.parent = context->allocator, .fail_at = refused};
        evaluator::outcome_t outcome = {.allocator = core::allocator_of(&tracking)};
        evaluator::ran_t ran = evaluator::run(&program, 2, {five, 1}, LIMITS, &outcome);
        bool reached = tracking.fail_at <= core::allocation_count(&tracking);
        tracking.fail_at = 0;
        clean = reached ? ran == evaluator::ran_t::refused : (ran == evaluator::ran_t::ran && outcome.results.count == 1 && outcome.results.data[0] == 5);
        evaluator::destroy(&outcome);
        clean = clean && core::live_count(&tracking) == 0 && core::error_count(&tracking) == 0;
        core::destroy(&tracking);
        if (!reached)
        {
            break;
        }
    }
    PYCO_CHECK(context, clean && refused >= 2 && refused < 1000);
    bytecode::destroy(&program);
}

void the_evaluator_counts_as_the_interpreter_does(test::context_t *context)
{
    // 06 R5, as the IR interpreter counts: the entry one level and one step; a call checks the depth, then counts its
    // step, so a call past both limits is `stack_overflow`; a loop body's step counts each iteration.
    bytecode::program_t program = {};
    PYCO_REQUIRE(context, build_hand(context->allocator, CALLS, PYCO_COUNT_OF(CALLS), true, &program));
    const uint64_t five[] = {5};
    const uint64_t three[] = {3};
    evaluator::outcome_t outcome = {.allocator = context->allocator};
    PYCO_CHECK(context, evaluator::run(&program, 2, {five, 1}, LIMITS, &outcome) == evaluator::ran_t::ran && outcome.steps == 6 && outcome.deepest == 6);
    evaluator::destroy(&outcome);
    PYCO_CHECK(context, evaluator::run(&program, 4, {three, 1}, LIMITS, &outcome) == evaluator::ran_t::ran && outcome.steps == 4 && outcome.deepest == 1);
    evaluator::destroy(&outcome);
    // The entry's own level and step, at its name.
    PYCO_CHECK(context, _trapped(context, &program, 2, {five, 1}, {.recursion_limit = 0, .step_budget = 10}, bytecode::trap_t::stack_overflow, 2, 0, 7, "no level for the entry"));
    PYCO_CHECK(context, _trapped(context, &program, 2, {five, 1}, {.recursion_limit = 10, .step_budget = 0}, bytecode::trap_t::budget_exhausted, 2, 0, 7, "no step for the entry"));
    // The fourth level's call, the third instruction of `count`, at offset 4: the depth first.
    PYCO_CHECK(context, _trapped(context, &program, 2, {five, 1}, {.recursion_limit = 3, .step_budget = 100}, bytecode::trap_t::stack_overflow, 2, 4, 12, "the depth"));
    PYCO_CHECK(context, _trapped(context, &program, 2, {five, 1}, {.recursion_limit = 100, .step_budget = 3}, bytecode::trap_t::budget_exhausted, 2, 4, 12, "the calls' steps"));
    PYCO_CHECK(context, _trapped(context, &program, 2, {five, 1}, {.recursion_limit = 3, .step_budget = 3}, bytecode::trap_t::stack_overflow, 2, 4, 12, "both"));
    PYCO_CHECK(context, _trapped(context, &program, 4, {three, 1}, {.recursion_limit = 1, .step_budget = 3}, bytecode::trap_t::budget_exhausted, 4, 0, 10, "a loop's steps"));
    // The step's budget at its edge: `spin(3)`'s four steps, the entry's and the loop's three, fit a budget of exactly
    // four, and a budget of three is spent at the loop's last step.
    PYCO_CHECK(context, evaluator::run(&program, 4, {three, 1}, {.recursion_limit = 1, .step_budget = 4}, &outcome) == evaluator::ran_t::ran && outcome.trap == bytecode::trap_t::none && outcome.steps == 4);
    evaluator::destroy(&outcome);
    PYCO_CHECK(context, evaluator::run(&program, 4, {three, 1}, {.recursion_limit = 1, .step_budget = 3}, &outcome) == evaluator::ran_t::ran && outcome.trap == bytecode::trap_t::budget_exhausted && outcome.steps == 4);
    evaluator::destroy(&outcome);
    bytecode::destroy(&program);
}

void the_evaluator_refuses_malformed_code(test::context_t *context)
{
    // What stage 08's verifier rejects before a program runs, the evaluator refuses where it meets it: a register past
    // the frame, a branch past the code, a constant or a table the function lacks, a call or a return of another count
    // than the signature's, and a word no row has. Each is malformed on purpose, so built unverified (AQ11).
    static const type_t INT32[] = {type_t::int32};
    static const instruction_t PAST_FRAME[] = {_op(opcode_t::add_int32, 1, 0, 0), _op(opcode_t::return_values, 0, 1, 0)};
    static const instruction_t PAST_CODE[] = {_word(opcode_t::jump, 0, 0, 100)};
    static const instruction_t NO_CONSTANT[] = {_word(opcode_t::load_constant, 0, _type(type_t::int32), 5), _op(opcode_t::return_values, 0, 1, 0)};
    static const instruction_t NO_TABLE[] = {_word(opcode_t::jump_table, 0, 0, 3)};
    static const instruction_t WRONG_CALL[] = {{.opcode = opcode_t::call, .a = 0, .b = 2, .c = 1, .d = 0, .word = 0}, _op(opcode_t::return_values, 0, 1, 0)};
    static const instruction_t WRONG_RETURN[] = {_op(opcode_t::return_values, 0, 2, 0)};
    const hand_function_t functions[] = {
        {.name = "past_frame", .parameters = {INT32, 1}, .results = {INT32, 1}, .write_back_count = 0, .frame_size = 1, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {PAST_FRAME, 2}, .name_range = {}},
        {.name = "past_code", .parameters = {INT32, 1}, .results = {INT32, 1}, .write_back_count = 0, .frame_size = 1, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {PAST_CODE, 1}, .name_range = {}},
        {.name = "no_constant", .parameters = {INT32, 1}, .results = {INT32, 1}, .write_back_count = 0, .frame_size = 1, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {NO_CONSTANT, 2}, .name_range = {}},
        {.name = "no_table", .parameters = {INT32, 1}, .results = {INT32, 1}, .write_back_count = 0, .frame_size = 1, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {NO_TABLE, 1}, .name_range = {}},
        {.name = "wrong_call", .parameters = {INT32, 1}, .results = {INT32, 1}, .write_back_count = 0, .frame_size = 2, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {WRONG_CALL, 2}, .name_range = {}},
        {.name = "wrong_return", .parameters = {INT32, 1}, .results = {INT32, 1}, .write_back_count = 0, .frame_size = 2, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {WRONG_RETURN, 1}, .name_range = {}},
    };
    bytecode::program_t program = {};
    PYCO_REQUIRE(context, build_unverified(context->allocator, functions, PYCO_COUNT_OF(functions), false, &program));
    const uint64_t one[] = {1};
    for (uint32_t index = 0; index < PYCO_COUNT_OF(functions); index++)
    {
        evaluator::outcome_t outcome = {.allocator = context->allocator};
        evaluator::ran_t ran = evaluator::run(&program, index, {one, 1}, LIMITS, &outcome);
        if (ran != evaluator::ran_t::malformed)
        {
            printf("%s: ran %u\n", functions[index].name, static_cast<uint32_t>(ran));
        }
        PYCO_CHECK(context, ran == evaluator::ran_t::malformed);
        evaluator::destroy(&outcome);
    }
    // Arguments of another count than the parameters'.
    evaluator::outcome_t outcome = {.allocator = context->allocator};
    PYCO_CHECK(context, evaluator::run(&program, 0, {}, LIMITS, &outcome) == evaluator::ran_t::malformed);
    evaluator::destroy(&outcome);
    bytecode::destroy(&program);
    // A word no row has: the primary page's first free code, after `step` alone.
    uint32_t free_code = bytecode::page_count(bytecode::page_t::primary);
    if (free_code < 256)
    {
        bytecode::builder_t builder = {.allocator = context->allocator,
                                       .debug = false,
                                       .function_words_maximum = 0,
                                       .program_bytes_maximum = 0,
                                       .functions = {.allocator = context->allocator},
                                       .types = {.allocator = context->allocator},
                                       .constants = {.allocator = context->allocator},
                                       .code = {.allocator = context->allocator},
                                       .table_directory = {.allocator = context->allocator},
                                       .tables = {.allocator = context->allocator},
                                       .names = {.allocator = context->allocator},
                                       .entries = {.allocator = context->allocator},
                                       .callable = {.allocator = context->allocator},
                                       ._pool = {.allocator = context->allocator},
                                       ._open = false};
        PYCO_CHECK(context, bytecode::begin_function(&builder, core::text("unknown"), {}, {}, {}, 0, true) == bytecode::built_t::kept);
        PYCO_CHECK(context, bytecode::emit(&builder, _op(opcode_t::step, 0, 0, 0), {}) == bytecode::built_t::kept && bytecode::emit(&builder, _op(opcode_t::step, 0, 0, 0), {}) == bytecode::built_t::kept);
        builder.code.data[builder.code.count - 1] = free_code;
        PYCO_CHECK(context, bytecode::end_function(&builder, 0) == bytecode::built_t::kept && bytecode::finish(&builder, &program) == bytecode::built_t::kept);
        PYCO_CHECK(context, evaluator::run(&program, 0, {}, LIMITS, &outcome) == evaluator::ran_t::malformed && outcome.steps == 2);
        evaluator::destroy(&outcome);
        bytecode::destroy(&program);
        bytecode::destroy(&builder);
    }
}
