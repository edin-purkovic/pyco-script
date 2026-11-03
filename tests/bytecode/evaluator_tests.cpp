// tests/bytecode/evaluator_tests.cpp - the bytecode evaluator (plans/003 07 R10) on hand-built programs: each family of
// the table run on its operands, calls through windows with several results and write-backs, the host's limits counted
// as the IR interpreter counts them, and malformed code refused. From 07-2 every example is run by it as well.

#include "cases.h"

#include "evaluator/evaluator.h"

#include <pyco-script/src/bytecode/block.h>

#include <stdio.h>
#include <string.h>

using namespace pyco_script;
using bytecode::instruction_t;
using bytecode::opcode_t;
using bytecode::type_t;

static const evaluator::limits_t LIMITS = {.recursion_limit = 64, .step_budget = 10000};

// The heap, whose blocks are exactly as large as asked for, as ASan sees them.
static const allocator_t *const HEAP = nullptr;

// `program`'s block copied to a heap block of exactly its size, so a read or a write past it is ASan's to see.
static bool _exact_copy(const bytecode::program_t *program, bytecode::program_t *copy)
{
    *copy = {.allocator = HEAP, .block = static_cast<uint8_t *>(core::allocate(HEAP, program->size, 8)), .size = program->size};
    if (copy->block != nullptr)
    {
        memcpy(copy->block, program->block, program->size);
    }
    return copy->block != nullptr;
}

// The record of the function at `index`, written in place (block.h, by its path as the verifier's cases reach it).
static bytecode::_function_record_t *_record(bytecode::program_t *program, uint32_t index)
{
    const bytecode::_header_t *header = reinterpret_cast<const bytecode::_header_t *>(program->block);
    return reinterpret_cast<bytecode::_function_record_t *>(program->block + header->sections[static_cast<uint32_t>(bytecode::_section_t::functions)].offset) + index;
}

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
    PYCO_SCRIPT_REQUIRE(context, build_hand(context->allocator, functions, PYCO_SCRIPT_COUNT_OF(functions), true, &program));
    {
        const uint64_t arguments[] = {3, 4};
        const uint64_t expected[] = {7, 12, 48};
        PYCO_SCRIPT_CHECK(context, _returned(context, &program, 0, {arguments, 2}, LIMITS, {expected, 3}, "arithmetic"));
        const uint64_t overflowing[] = {INT32_MAX, 1};
        PYCO_SCRIPT_CHECK(context, _trapped(context, &program, 0, {overflowing, 2}, LIMITS, bytecode::trap_t::integer_overflow, 0, 0, 10, "an overflowing sum"));
        const uint64_t past[] = {1, 32};
        PYCO_SCRIPT_CHECK(context, _trapped(context, &program, 0, {past, 2}, LIMITS, bytecode::trap_t::shift_out_of_range, 0, 2, 12, "a shift past the width"));
    }
    {
        const uint64_t arguments[] = {5};
        const uint64_t expected[] = {4, 0xFFFF, 0x3FC00000, static_cast<uint64_t>(-95)};
        PYCO_SCRIPT_CHECK(context, _returned(context, &program, 1, {arguments, 1}, LIMITS, {expected, 4}, "immediates"));
        const uint64_t minimum[] = {static_cast<uint64_t>(-128)};
        PYCO_SCRIPT_CHECK(context, _trapped(context, &program, 1, {minimum, 1}, LIMITS, bytecode::trap_t::integer_overflow, 1, 0, 10, "an immediate's overflow"));
    }
    {
        const uint64_t expected[] = {_float64(2.5), UINT64_MAX, UINT64_MAX};
        PYCO_SCRIPT_CHECK(context, _returned(context, &program, 2, {}, LIMITS, {expected, 3}, "loads"));
    }
    {
        const uint64_t below[] = {_float64(1.0), _float64(2.0)};
        const uint64_t above[] = {_float64(2.0), _float64(1.0)};
        const uint64_t nan[] = {_float64(__builtin_nan("")), _float64(1.0)};
        const uint64_t one[] = {1};
        const uint64_t zero[] = {0};
        PYCO_SCRIPT_CHECK(context, _returned(context, &program, 3, {below, 2}, LIMITS, {one, 1}, "1 < 2"));
        PYCO_SCRIPT_CHECK(context, _returned(context, &program, 3, {above, 2}, LIMITS, {zero, 1}, "2 < 1"));
        PYCO_SCRIPT_CHECK(context, _returned(context, &program, 3, {nan, 2}, LIMITS, {zero, 1}, "NaN < 1"));
    }
    {
        const uint64_t ten[] = {10};
        const uint64_t twenty[] = {20};
        const uint64_t minus_four[] = {static_cast<uint64_t>(-4)};
        const uint64_t minus_three[] = {static_cast<uint64_t>(-3)};
        PYCO_SCRIPT_CHECK(context, _returned(context, &program, 4, {minus_four, 1}, LIMITS, {twenty, 1}, "-4 < -3"));
        PYCO_SCRIPT_CHECK(context, _returned(context, &program, 4, {minus_three, 1}, LIMITS, {ten, 1}, "-3 < -3"));
    }
    {
        const uint64_t selectors[] = {0, 1, 2, 3, 4};
        const uint64_t expected[] = {100, 1, 2, 3, 100};
        for (uint32_t index = 0; index < 5; index++)
        {
            PYCO_SCRIPT_CHECK(context, _returned(context, &program, 5, {selectors + index, 1}, LIMITS, {expected + index, 1}, "a table's entry"));
        }
    }
    {
        const uint64_t arguments[] = {100, 100, 0x80000001};
        const uint64_t expected[] = {127, 0x18, 1, _float64(2147483649.0)};
        PYCO_SCRIPT_CHECK(context, _returned(context, &program, 6, {arguments, 3}, LIMITS, {expected, 4}, "the extended page"));
    }
    {
        const uint64_t above[] = {5, 0, 3};
        const uint64_t expected_above[] = {3, 0, 0};
        const uint64_t below[] = {static_cast<uint64_t>(-1), 0, 3};
        const uint64_t expected_below[] = {0, 1, 0};
        const uint64_t inside[] = {2, 0, 3};
        const uint64_t expected_inside[] = {2, 0, 1};
        PYCO_SCRIPT_CHECK(context, _returned(context, &program, 7, {above, 3}, LIMITS, {expected_above, 3}, "clamped from above"));
        PYCO_SCRIPT_CHECK(context, _returned(context, &program, 7, {below, 3}, LIMITS, {expected_below, 3}, "clamped from below"));
        PYCO_SCRIPT_CHECK(context, _returned(context, &program, 7, {inside, 3}, LIMITS, {expected_inside, 3}, "not clamped"));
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
    PYCO_SCRIPT_REQUIRE(context, build_hand(context->allocator, CALLS, PYCO_SCRIPT_COUNT_OF(CALLS), true, &program));
    const uint64_t twenty_three[] = {23};
    const uint64_t divided[] = {7, 3, 2};
    PYCO_SCRIPT_CHECK(context, _returned(context, &program, 0, {twenty_three, 1}, LIMITS, {divided, 3}, "a window"));
    const uint64_t by_zero[] = {1, 0};
    PYCO_SCRIPT_CHECK(context, _trapped(context, &program, 1, {by_zero, 2}, LIMITS, bytecode::trap_t::division_by_zero, 1, 0, 10, "a division by zero"));
    const uint64_t five[] = {5};
    PYCO_SCRIPT_CHECK(context, _returned(context, &program, 2, {five, 1}, LIMITS, {five, 1}, "a recursion"));
    const uint64_t pair[] = {1, 2};
    const uint64_t swapped[] = {2, 1};
    PYCO_SCRIPT_CHECK(context, _returned(context, &program, 3, {pair, 2}, LIMITS, {swapped, 2}, "two write-backs"));
    // Two values and three, each from one register past where it goes, come back to the window's start in order.
    const uint64_t zero[] = {0};
    const uint64_t turned[] = {2, 1};
    const uint64_t rotated[] = {2, 3, 1};
    PYCO_SCRIPT_CHECK(context, _returned(context, &program, 7, {zero, 1}, LIMITS, {turned, 2}, "two values from r1"));
    PYCO_SCRIPT_CHECK(context, _returned(context, &program, 8, {zero, 1}, LIMITS, {rotated, 3}, "three values from r1"));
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
    PYCO_SCRIPT_CHECK(context, clean && refused >= 2 && refused < 1000);
    bytecode::destroy(&program);
}

void the_evaluator_counts_as_the_interpreter_does(test::context_t *context)
{
    // 06 R5, as the IR interpreter counts: the entry one level and one step; a call checks the depth, then counts its
    // step, so a call past both limits is `stack_overflow`; a loop body's step counts each iteration.
    bytecode::program_t program = {};
    PYCO_SCRIPT_REQUIRE(context, build_hand(context->allocator, CALLS, PYCO_SCRIPT_COUNT_OF(CALLS), true, &program));
    const uint64_t five[] = {5};
    const uint64_t three[] = {3};
    evaluator::outcome_t outcome = {.allocator = context->allocator};
    PYCO_SCRIPT_CHECK(context, evaluator::run(&program, 2, {five, 1}, LIMITS, &outcome) == evaluator::ran_t::ran && outcome.steps == 6 && outcome.deepest == 6);
    evaluator::destroy(&outcome);
    PYCO_SCRIPT_CHECK(context, evaluator::run(&program, 4, {three, 1}, LIMITS, &outcome) == evaluator::ran_t::ran && outcome.steps == 4 && outcome.deepest == 1);
    evaluator::destroy(&outcome);
    // The entry's own level and step, at its name.
    PYCO_SCRIPT_CHECK(context, _trapped(context, &program, 2, {five, 1}, {.recursion_limit = 0, .step_budget = 10}, bytecode::trap_t::stack_overflow, 2, 0, 7, "no level for the entry"));
    PYCO_SCRIPT_CHECK(context, _trapped(context, &program, 2, {five, 1}, {.recursion_limit = 10, .step_budget = 0}, bytecode::trap_t::budget_exhausted, 2, 0, 7, "no step for the entry"));
    // The fourth level's call, the third instruction of `count`, at offset 4: the depth first.
    PYCO_SCRIPT_CHECK(context, _trapped(context, &program, 2, {five, 1}, {.recursion_limit = 3, .step_budget = 100}, bytecode::trap_t::stack_overflow, 2, 4, 12, "the depth"));
    PYCO_SCRIPT_CHECK(context, _trapped(context, &program, 2, {five, 1}, {.recursion_limit = 100, .step_budget = 3}, bytecode::trap_t::budget_exhausted, 2, 4, 12, "the calls' steps"));
    PYCO_SCRIPT_CHECK(context, _trapped(context, &program, 2, {five, 1}, {.recursion_limit = 3, .step_budget = 3}, bytecode::trap_t::stack_overflow, 2, 4, 12, "both"));
    PYCO_SCRIPT_CHECK(context, _trapped(context, &program, 4, {three, 1}, {.recursion_limit = 1, .step_budget = 3}, bytecode::trap_t::budget_exhausted, 4, 0, 10, "a loop's steps"));
    // The step's budget at its edge: `spin(3)`'s four steps, the entry's and the loop's three, fit a budget of exactly
    // four, and a budget of three is spent at the loop's last step.
    PYCO_SCRIPT_CHECK(context, evaluator::run(&program, 4, {three, 1}, {.recursion_limit = 1, .step_budget = 4}, &outcome) == evaluator::ran_t::ran && outcome.trap == bytecode::trap_t::none && outcome.steps == 4);
    evaluator::destroy(&outcome);
    PYCO_SCRIPT_CHECK(context, evaluator::run(&program, 4, {three, 1}, {.recursion_limit = 1, .step_budget = 3}, &outcome) == evaluator::ran_t::ran && outcome.trap == bytecode::trap_t::budget_exhausted && outcome.steps == 4);
    evaluator::destroy(&outcome);
    bytecode::destroy(&program);
}

// A malformed program's run: malformed, naming the assumption it broke, printed when it did not.
static bool _breaks(test::context_t *context, const bytecode::program_t *program, uint32_t function, core::view_t<const uint64_t> arguments, evaluator::assumption_t assumption, const char *name)
{
    evaluator::outcome_t outcome = {.allocator = context->allocator};
    evaluator::ran_t ran = evaluator::run(program, function, arguments, LIMITS, &outcome);
    bool named = ran == evaluator::ran_t::malformed && outcome.broken == assumption;
    if (!named)
    {
        core::string_view_t broken = evaluator::assumption_name(outcome.broken);
        core::string_view_t expected = evaluator::assumption_name(assumption);
        printf("%s: ran %u, broke %.*s, not %.*s\n", name, static_cast<uint32_t>(ran), static_cast<int>(broken.length), broken.data, static_cast<int>(expected.length), expected.data);
    }
    evaluator::destroy(&outcome);
    return named;
}

// Whether the run, in trusting mode, ended in a verifier's gap that broke `assumption` (plans/003 08 R21), printed
// when it did not: what the evaluator alone names, the verifier passed by.
static bool _gap(test::context_t *context, const bytecode::program_t *program, uint32_t function, core::view_t<const uint64_t> arguments, evaluator::assumption_t assumption, const char *name)
{
    evaluator::outcome_t outcome = {.allocator = context->allocator};
    evaluator::ran_t ran = evaluator::run(program, function, arguments, LIMITS, &outcome, evaluator::mode_t::trusting);
    bool named = ran == evaluator::ran_t::gap && outcome.broken == assumption;
    if (!named)
    {
        core::string_view_t broken = evaluator::assumption_name(outcome.broken);
        core::string_view_t expected = evaluator::assumption_name(assumption);
        printf("%s: ran %u, broke %.*s, not a gap of %.*s\n", name, static_cast<uint32_t>(ran), static_cast<int>(broken.length), broken.data, static_cast<int>(expected.length), expected.data);
    }
    evaluator::destroy(&outcome);
    return named;
}

void the_evaluator_refuses_malformed_code(test::context_t *context)
{
    // What stage 08's verifier rejects before a program runs, the evaluator refuses where it meets it, naming which of
    // R1's twelve assumptions broke, one list in both modes (plans/003 08 R21). Each program is malformed on purpose,
    // so built unverified (AQ11).
    static const type_t INT32[] = {type_t::int32};
    static const instruction_t PAST_FRAME[] = {_op(opcode_t::add_int32, 1, 0, 0), _op(opcode_t::return_values, 0, 1, 0)};
    static const instruction_t PAST_CODE[] = {_word(opcode_t::jump, 0, 0, 100)};
    // The jump at 2 goes to word 1, the load's second.
    static const instruction_t INTO_A_SECOND_WORD[] = {_word(opcode_t::load_immediate, 0, _type(type_t::int32), 1), _word(opcode_t::jump, 0, 0, static_cast<uint32_t>(-3))};
    static const instruction_t NO_CONSTANT[] = {_word(opcode_t::load_constant, 0, _type(type_t::int32), 5), _op(opcode_t::return_values, 0, 1, 0)};
    static const instruction_t NO_TABLE[] = {_word(opcode_t::jump_table, 0, 0, 3)};
    static const instruction_t WRONG_CALL[] = {{.opcode = opcode_t::call, .a = 0, .b = 2, .c = 1, .d = 0, .word = 0}, _op(opcode_t::return_values, 0, 1, 0)};
    static const instruction_t WRONG_RETURN[] = {_op(opcode_t::return_values, 0, 2, 0)};
    static const instruction_t FALLS_OFF[] = {_op(opcode_t::move, 0, 0, 0)};
    static const instruction_t BOOL_OF_SEVEN[] = {_word(opcode_t::load_immediate, 0, _type(type_t::boolean), 7), _op(opcode_t::return_values, 0, 1, 0)};
    static const instruction_t UNWRITTEN[] = {_op(opcode_t::return_values, 1, 1, 0)};
    static const instruction_t NARROWING[] = {_op(opcode_t::add_int8, 0, 0, 0), _op(opcode_t::return_values, 0, 1, 0)};
    static const instruction_t WRONG_TRAP[] = {_op(opcode_t::trap, static_cast<uint8_t>(bytecode::trap_t::budget_exhausted), 0, 0)};
    static const instruction_t STEPLESS[] = {_word(opcode_t::jump, 0, 0, static_cast<uint32_t>(-2))};
    static const instruction_t TRAPS_ADDING[] = {_op(opcode_t::add_int32, 0, 0, 0), _op(opcode_t::return_values, 0, 1, 0)};
    static const instruction_t PAST_THE_FUNCTIONS[] = {{.opcode = opcode_t::call, .a = 0, .b = 1, .c = 1, .d = 0, .word = 99}, _op(opcode_t::return_values, 0, 1, 0)};
    static const instruction_t WIDE_IMMEDIATE[] = {_word(opcode_t::add_immediate_int8, 0, 0, 200), _op(opcode_t::return_values, 0, 1, 0)};
    static const instruction_t RETURNING[] = {_op(opcode_t::return_values, 0, 0, 0)};
    static const type_t INT8[] = {type_t::int8};
    struct expected_t
    {
        hand_function_t function;
        evaluator::assumption_t assumption;
    };
    const expected_t expected[] = {
        {{.name = "past_frame", .parameters = {INT32, 1}, .results = {INT32, 1}, .write_back_count = 0, .frame_size = 1, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {PAST_FRAME, 2}, .name_range = {}}, evaluator::assumption_t::registers},
        {{.name = "past_code", .parameters = {INT32, 1}, .results = {INT32, 1}, .write_back_count = 0, .frame_size = 1, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {PAST_CODE, 1}, .name_range = {}}, evaluator::assumption_t::targets},
        {{.name = "into_a_second_word", .parameters = {INT32, 1}, .results = {INT32, 1}, .write_back_count = 0, .frame_size = 1, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {INTO_A_SECOND_WORD, 2}, .name_range = {}}, evaluator::assumption_t::targets},
        {{.name = "no_constant", .parameters = {INT32, 1}, .results = {INT32, 1}, .write_back_count = 0, .frame_size = 1, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {NO_CONSTANT, 2}, .name_range = {}}, evaluator::assumption_t::operands},
        {{.name = "no_table", .parameters = {INT32, 1}, .results = {INT32, 1}, .write_back_count = 0, .frame_size = 1, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {NO_TABLE, 1}, .name_range = {}}, evaluator::assumption_t::operands},
        {{.name = "wrong_call", .parameters = {INT32, 1}, .results = {INT32, 1}, .write_back_count = 0, .frame_size = 2, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {WRONG_CALL, 2}, .name_range = {}}, evaluator::assumption_t::calls},
        {{.name = "wrong_return", .parameters = {INT32, 1}, .results = {INT32, 1}, .write_back_count = 0, .frame_size = 2, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {WRONG_RETURN, 1}, .name_range = {}}, evaluator::assumption_t::calls},
        {{.name = "falls_off", .parameters = {INT32, 1}, .results = {INT32, 1}, .write_back_count = 0, .frame_size = 1, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {FALLS_OFF, 1}, .name_range = {}}, evaluator::assumption_t::falls_off},
        {{.name = "bool_of_seven", .parameters = {INT32, 1}, .results = {INT32, 1}, .write_back_count = 0, .frame_size = 1, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {BOOL_OF_SEVEN, 2}, .name_range = {}}, evaluator::assumption_t::immediates},
        {{.name = "unwritten", .parameters = {INT32, 1}, .results = {INT32, 1}, .write_back_count = 0, .frame_size = 2, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {UNWRITTEN, 1}, .name_range = {}}, evaluator::assumption_t::types},
        {{.name = "narrowing", .parameters = {INT32, 1}, .results = {INT32, 1}, .write_back_count = 0, .frame_size = 1, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {NARROWING, 2}, .name_range = {}}, evaluator::assumption_t::types},
        {{.name = "wrong_trap", .parameters = {INT32, 1}, .results = {INT32, 1}, .write_back_count = 0, .frame_size = 1, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {WRONG_TRAP, 1}, .name_range = {}}, evaluator::assumption_t::traps},
        {{.name = "spin", .parameters = {INT32, 1}, .results = {INT32, 1}, .write_back_count = 0, .frame_size = 1, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {STEPLESS, 1}, .name_range = {}}, evaluator::assumption_t::counts},
        {{.name = "past_the_functions", .parameters = {INT32, 1}, .results = {INT32, 1}, .write_back_count = 0, .frame_size = 1, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {PAST_THE_FUNCTIONS, 2}, .name_range = {}}, evaluator::assumption_t::calls},
        {{.name = "wide_immediate", .parameters = {INT8, 1}, .results = {INT8, 1}, .write_back_count = 0, .frame_size = 1, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {WIDE_IMMEDIATE, 2}, .name_range = {}}, evaluator::assumption_t::immediates},
        // A frame below its parameter, though its code names no register.
        {{.name = "narrow_frame", .parameters = {INT32, 1}, .results = {}, .write_back_count = 0, .frame_size = 0, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {RETURNING, 1}, .name_range = {}}, evaluator::assumption_t::registers},
    };
    hand_function_t functions[PYCO_SCRIPT_COUNT_OF(expected)] = {};
    for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(expected); index++)
    {
        functions[index] = expected[index].function;
    }
    bytecode::program_t program = {};
    PYCO_SCRIPT_REQUIRE(context, build_unverified(context->allocator, functions, PYCO_SCRIPT_COUNT_OF(functions), false, &program));
    const uint64_t one[] = {1};
    for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(expected); index++)
    {
        PYCO_SCRIPT_CHECK(context, _breaks(context, &program, index, {one, 1}, expected[index].assumption, functions[index].name));
    }
    // Arguments of another count than the parameters'.
    PYCO_SCRIPT_CHECK(context, _breaks(context, &program, 0, {}, evaluator::assumption_t::calls, "no argument"));
    // Trusting mode: the same list, a broken assumption the verifier's gap (R21).
    evaluator::outcome_t outcome = {.allocator = context->allocator};
    PYCO_SCRIPT_CHECK(context, evaluator::run(&program, 9, {one, 1}, LIMITS, &outcome, evaluator::mode_t::trusting) == evaluator::ran_t::gap && outcome.broken == evaluator::assumption_t::types);
    evaluator::destroy(&outcome);
    // A view of the block cut inside the last function's code, which then passes its end (R1's 1).
    bytecode::program_t shorter = program;
    shorter.size = static_cast<uint32_t>(reinterpret_cast<const uint8_t *>(bytecode::function(&program, PYCO_SCRIPT_COUNT_OF(expected) - 1).code.data) - program.block) + 2;
    PYCO_SCRIPT_CHECK(context, _breaks(context, &shorter, PYCO_SCRIPT_COUNT_OF(expected) - 1, {one, 1}, evaluator::assumption_t::structure, "a view of the block 8 bytes short"));
    bytecode::destroy(&program);
    // The memory assumption (plans/005-data 01 R17), on struct programs malformed on purpose: a slot read before any
    // whole write, a load at no field, a reference read from a value, an address inside a slot, a copy of another
    // record, a store through a read-only reference, a result never written, and a read-only reference for a
    // `&mutable` parameter; and records nested past 64 (R21).
    {
        using bytecode::slot_kind_t;
        static const bytecode::slot_t ONE_POINT[] = {{slot_kind_t::memory, 0, 0}};
        static const bytecode::slot_t ONE_PARAMETER[] = {{slot_kind_t::parameter, 0, 0}};
        static const bytecode::slot_t ONE_RESULT[] = {{slot_kind_t::result, 0, 0}};
        static const type_t ONE_ADDRESS[] = {type_t::address};
        static const bytecode::parameter_mode_t READ_ONLY[] = {bytecode::parameter_mode_t::reference};
        static const bytecode::parameter_mode_t WRITABLE[] = {bytecode::parameter_mode_t::mutable_reference};
        static const instruction_t READ_UNWRITTEN[] = {_word(opcode_t::load_frame, 0, _type(type_t::int32), 0), _op(opcode_t::return_values, 0, 1, 0)};
        static const instruction_t AT_NO_FIELD[] = {_word(opcode_t::address_of, 0, 0, 0), _word(opcode_t::zero, 0, 0, 0), _word(opcode_t::load_frame, 1, _type(type_t::int32), 2), _op(opcode_t::return_values, 1, 1, 0)};
        static const instruction_t THROUGH_A_VALUE[] = {_word(opcode_t::load_immediate, 0, _type(type_t::int32), 8), {.opcode = opcode_t::load_through, .a = 1, .b = 0, .c = _type(type_t::int32), .d = 0, .word = 0},
                                                        _op(opcode_t::return_values, 1, 1, 0)};
        static const instruction_t INSIDE_A_SLOT[] = {_word(opcode_t::address_of, 0, 0, 4), _op(opcode_t::return_values, 0, 0, 0)};
        static const instruction_t OTHER_RECORD[] = {_word(opcode_t::address_of, 0, 0, 0), _word(opcode_t::zero, 0, 0, 1u << 8), _op(opcode_t::return_values, 0, 0, 0)};
        static const instruction_t THROUGH_READ_ONLY[] = {_word(opcode_t::zero, 0, 0, 0), _op(opcode_t::return_values, 0, 0, 0)};
        static const instruction_t NEVER_WRITTEN[] = {_op(opcode_t::return_values, 0, 0, 0)};
        static const instruction_t PASSED_READ_ONLY[] = {{.opcode = opcode_t::call, .a = 0, .b = 1, .c = 0, .d = 0, .word = 8}, _op(opcode_t::return_values, 0, 0, 0)};
        const hand_function_t memory_functions[] = {
            {.name = "read_unwritten", .parameters = {}, .results = {INT32, 1}, .write_back_count = 0, .frame_size = 1, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {READ_UNWRITTEN, 2}, .name_range = {}, .modes = {}, .slots = {ONE_POINT, 1}, .memory_size = 8},
            {.name = "at_no_field", .parameters = {}, .results = {INT32, 1}, .write_back_count = 0, .frame_size = 2, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {AT_NO_FIELD, 4}, .name_range = {}, .modes = {}, .slots = {ONE_POINT, 1}, .memory_size = 8},
            {.name = "through_a_value", .parameters = {}, .results = {INT32, 1}, .write_back_count = 0, .frame_size = 2, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {THROUGH_A_VALUE, 3}, .name_range = {}, .modes = {}, .slots = {ONE_POINT, 1}, .memory_size = 8},
            {.name = "inside_a_slot", .parameters = {}, .results = {}, .write_back_count = 0, .frame_size = 1, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {INSIDE_A_SLOT, 2}, .name_range = {}, .modes = {}, .slots = {ONE_POINT, 1}, .memory_size = 8},
            {.name = "other_record", .parameters = {}, .results = {}, .write_back_count = 0, .frame_size = 1, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {OTHER_RECORD, 3}, .name_range = {}, .modes = {}, .slots = {ONE_POINT, 1}, .memory_size = 8},
            {.name = "through_read_only", .parameters = {ONE_ADDRESS, 1}, .results = {}, .write_back_count = 0, .frame_size = 1, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {THROUGH_READ_ONLY, 2}, .name_range = {}, .modes = {READ_ONLY, 1}, .slots = {ONE_PARAMETER, 1}, .memory_size = 0},
            {.name = "never_written", .parameters = {ONE_ADDRESS, 1}, .results = {}, .write_back_count = 0, .frame_size = 1, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {NEVER_WRITTEN, 1}, .name_range = {}, .modes = {}, .slots = {ONE_RESULT, 1}, .memory_size = 0},
            {.name = "passed_read_only", .parameters = {ONE_ADDRESS, 1}, .results = {}, .write_back_count = 0, .frame_size = 1, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {PASSED_READ_ONLY, 2}, .name_range = {}, .modes = {READ_ONLY, 1}, .slots = {ONE_PARAMETER, 1}, .memory_size = 0},
            // Function 8, which passed_read_only calls: zeroes its `&mutable` point.
            {.name = "bump", .parameters = {ONE_ADDRESS, 1}, .results = {}, .write_back_count = 0, .frame_size = 1, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {THROUGH_READ_ONLY, 2}, .name_range = {}, .modes = {WRITABLE, 1}, .slots = {ONE_PARAMETER, 1}, .memory_size = 0},
        };
        bytecode::program_t memory_program = {};
        PYCO_SCRIPT_REQUIRE(context, build_unverified(context->allocator, memory_functions, PYCO_SCRIPT_COUNT_OF(memory_functions), false, &memory_program, &STRUCT_MEMORY));
        const uint64_t none = 0;
        for (uint32_t index = 0; index + 1 < PYCO_SCRIPT_COUNT_OF(memory_functions); index++)
        {
            uint32_t count = memory_functions[index].parameters.count;
            PYCO_SCRIPT_CHECK(context, _breaks(context, &memory_program, index, {&none, count}, evaluator::assumption_t::memory, memory_functions[index].name));
        }
        bytecode::destroy(&memory_program);
        // Records nested 65 deep, each holding the one before, which no walk of the evaluator's may meet (R21), in a
        // function that touches none of them.
        uint32_t nested[bytecode::RECORD_DEPTH_MAXIMUM + 1] = {static_cast<uint32_t>(type_t::int32)};
        hand_record_t records[bytecode::RECORD_DEPTH_MAXIMUM + 1] = {};
        for (uint32_t index = 0; index <= bytecode::RECORD_DEPTH_MAXIMUM; index++)
        {
            nested[index] = index == 0 ? nested[0] : bytecode::RECORD_BASE + index - 1;
            records[index] = {{nested + index, 1}};
        }
        const hand_memory_t deep = {{records, bytecode::RECORD_DEPTH_MAXIMUM + 1}, {}};
        const hand_function_t lone = {.name = "lone", .parameters = {}, .results = {}, .write_back_count = 0, .frame_size = 0, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {NEVER_WRITTEN, 1}, .name_range = {}, .modes = {}, .slots = {}, .memory_size = 0};
        PYCO_SCRIPT_REQUIRE(context, build_unverified(context->allocator, &lone, 1, false, &memory_program, &deep));
        PYCO_SCRIPT_CHECK(context, _breaks(context, &memory_program, 0, {}, evaluator::assumption_t::memory, "records 65 deep"));
        bytecode::destroy(&memory_program);
        // Its twin at 64, which runs.
        const hand_memory_t deepest = {{records, bytecode::RECORD_DEPTH_MAXIMUM}, {}};
        PYCO_SCRIPT_REQUIRE(context, build_unverified(context->allocator, &lone, 1, false, &memory_program, &deepest));
        PYCO_SCRIPT_CHECK(context, _returned(context, &memory_program, 0, {}, LIMITS, {}, "records 64 deep"));
        bytecode::destroy(&memory_program);
        // A constant with a padding byte set, copied into its slot: one value in a second form (AQ67).
        static const uint32_t BYTE_THEN_INT[] = {static_cast<uint32_t>(type_t::uint8), static_cast<uint32_t>(type_t::int32)};
        static const hand_record_t padded_record[] = {{{BYTE_THEN_INT, 2}}};
        static const uint8_t PADDING_SET[] = {7, 1, 0, 0, 9, 0, 0, 0};
        static const hand_constant_t padded_constant[] = {{0, {PADDING_SET, 8}}};
        static const instruction_t COPIED[] = {_word(opcode_t::address_of, 0, 0, 0), _word(opcode_t::copy_constant, 0, 0, 0), _op(opcode_t::return_values, 0, 0, 0)};
        const hand_memory_t padded = {{padded_record, 1}, {padded_constant, 1}};
        const hand_function_t copier = {.name = "copier", .parameters = {}, .results = {}, .write_back_count = 0, .frame_size = 1, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {COPIED, 3}, .name_range = {},
                                        .modes = {}, .slots = {ONE_POINT, 1}, .memory_size = 8};
        PYCO_SCRIPT_REQUIRE(context, build_unverified(context->allocator, &copier, 1, false, &memory_program, &padded));
        PYCO_SCRIPT_CHECK(context, _breaks(context, &memory_program, 0, {}, evaluator::assumption_t::immediates, "a constant's padding set"));
        bytecode::destroy(&memory_program);
        // Memory well-typed only while no two memory slots share a byte (AQ69), each a verifier's gap in trusting mode:
        // a flag (one bool) at 4 first and a point at 0 after it, the point's second int32 stored as 5 and the flag's
        // bool loaded from the frame and through a reference, so a bool of 5, which the slots' order names and, past
        // it, the load; and slots that break only the order, with nothing loaded: a memory slot after a parameter's,
        // a point at 2, and two points sharing four bytes.
        static const uint32_t TWO_INT32[] = {static_cast<uint32_t>(type_t::int32), static_cast<uint32_t>(type_t::int32)};
        static const uint32_t ONE_BOOL[] = {static_cast<uint32_t>(type_t::boolean)};
        static const hand_record_t layered_records[] = {{{TWO_INT32, 2}}, {{ONE_BOOL, 1}}};
        const hand_memory_t layered = {{layered_records, 2}, {}};
        static const type_t BOOL[] = {type_t::boolean};
        static const bytecode::slot_t FLAG_OVER_POINT[] = {{slot_kind_t::memory, 1, 4}, {slot_kind_t::memory, 0, 0}};
        static const bytecode::slot_t MEMORY_AFTER_PARAMETER[] = {{slot_kind_t::parameter, 0, 0}, {slot_kind_t::memory, 0, 0}};
        static const bytecode::slot_t POINT_AT_2[] = {{slot_kind_t::memory, 0, 2}};
        static const bytecode::slot_t POINTS_SHARING[] = {{slot_kind_t::memory, 0, 0}, {slot_kind_t::memory, 0, 4}};
        static const instruction_t FRAME_BOOL_OF_5[] = {_word(opcode_t::address_of, 0, 0, 4), _word(opcode_t::zero, 0, 0, 1u << 8), _word(opcode_t::address_of, 1, 0, 0), _word(opcode_t::zero, 1, 0, 0),
                                                        _word(opcode_t::load_immediate, 2, _type(type_t::int32), 5), {.opcode = opcode_t::store_through, .a = 2, .b = 1, .c = _type(type_t::int32), .d = 0, .word = 4},
                                                        _word(opcode_t::load_frame, 3, _type(type_t::boolean), 4), _op(opcode_t::return_values, 3, 1, 0)};
        static const instruction_t THROUGH_BOOL_OF_5[] = {_word(opcode_t::address_of, 0, 0, 4), _word(opcode_t::zero, 0, 0, 1u << 8), _word(opcode_t::address_of, 1, 0, 0), _word(opcode_t::zero, 1, 0, 0),
                                                          _word(opcode_t::load_immediate, 2, _type(type_t::int32), 5), {.opcode = opcode_t::store_through, .a = 2, .b = 1, .c = _type(type_t::int32), .d = 0, .word = 4},
                                                          {.opcode = opcode_t::load_through, .a = 3, .b = 0, .c = _type(type_t::boolean), .d = 0, .word = 0}, _op(opcode_t::return_values, 3, 1, 0)};
        const hand_function_t layered_functions[] = {
            {.name = "frame_bool_of_5", .parameters = {}, .results = {BOOL, 1}, .write_back_count = 0, .frame_size = 4, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {FRAME_BOOL_OF_5, 8}, .name_range = {}, .modes = {}, .slots = {FLAG_OVER_POINT, 2}, .memory_size = 8},
            {.name = "through_bool_of_5", .parameters = {}, .results = {BOOL, 1}, .write_back_count = 0, .frame_size = 4, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {THROUGH_BOOL_OF_5, 8}, .name_range = {}, .modes = {}, .slots = {FLAG_OVER_POINT, 2}, .memory_size = 8},
            {.name = "memory_after_parameter", .parameters = {ONE_ADDRESS, 1}, .results = {}, .write_back_count = 0, .frame_size = 1, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {NEVER_WRITTEN, 1}, .name_range = {}, .modes = {READ_ONLY, 1}, .slots = {MEMORY_AFTER_PARAMETER, 2}, .memory_size = 8},
            {.name = "point_at_2", .parameters = {}, .results = {}, .write_back_count = 0, .frame_size = 0, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {NEVER_WRITTEN, 1}, .name_range = {}, .modes = {}, .slots = {POINT_AT_2, 1}, .memory_size = 10},
            {.name = "points_sharing", .parameters = {}, .results = {}, .write_back_count = 0, .frame_size = 0, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {NEVER_WRITTEN, 1}, .name_range = {}, .modes = {}, .slots = {POINTS_SHARING, 2}, .memory_size = 12},
        };
        PYCO_SCRIPT_REQUIRE(context, build_unverified(context->allocator, layered_functions, PYCO_SCRIPT_COUNT_OF(layered_functions), false, &memory_program, &layered));
        for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(layered_functions); index++)
        {
            uint32_t count = layered_functions[index].parameters.count;
            PYCO_SCRIPT_CHECK(context, _gap(context, &memory_program, index, {&none, count}, evaluator::assumption_t::memory, layered_functions[index].name));
        }
        bytecode::destroy(&memory_program);
    }
    // A jump table whose count runs past the block, its selector past the entries it has (R1's 1).
    static const instruction_t SWITCHING[] = {_word(opcode_t::jump_table, 0, 0, 0), _op(opcode_t::return_values, 0, 1, 0)};
    static const int32_t TO_THE_RETURN[] = {0, 0};
    const hand_function_t switching = {.name = "switching", .parameters = {INT32, 1}, .results = {INT32, 1}, .write_back_count = 0, .frame_size = 1, .constants = {}, .table = {TO_THE_RETURN, 2}, .table_low = 0, .table_default = 0, .code = {SWITCHING, 2}, .name_range = {}};
    PYCO_SCRIPT_REQUIRE(context, build_unverified(context->allocator, &switching, 1, false, &program));
    const int32_t *offsets = bytecode::table(&program, 0, 0).offsets;
    const_cast<uint32_t *>(reinterpret_cast<const uint32_t *>(offsets))[-2] = 0x10000000;
    const uint64_t third[] = {2};
    PYCO_SCRIPT_CHECK(context, _breaks(context, &program, 0, {third, 1}, evaluator::assumption_t::structure, "a table past the block"));
    bytecode::destroy(&program);
    // Code the records put where the evaluator must not read it, on copies of exactly the block's size (R1's 1, 4):
    // first a callee's past the block's end, refused at the call; then function 1's before function 0's, which breaks
    // none of the twelve, R12's order being the verifier's, so function 0 runs and returns.
    static const instruction_t CALLING[] = {{.opcode = opcode_t::call, .a = 0, .b = 0, .c = 1, .d = 0, .word = 1}, _op(opcode_t::return_values, 0, 1, 0)};
    static const instruction_t ONE[] = {_word(opcode_t::load_immediate, 0, _type(type_t::int32), 1), _op(opcode_t::return_values, 0, 1, 0)};
    static const instruction_t TWO[] = {_word(opcode_t::load_immediate, 0, _type(type_t::int32), 2), _op(opcode_t::return_values, 0, 1, 0)};
    const hand_function_t calling[] = {
        {.name = "calling", .parameters = {}, .results = {INT32, 1}, .write_back_count = 0, .frame_size = 1, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {CALLING, 2}, .name_range = {}},
        {.name = "one", .parameters = {}, .results = {INT32, 1}, .write_back_count = 0, .frame_size = 1, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {ONE, 2}, .name_range = {}},
    };
    PYCO_SCRIPT_REQUIRE(context, build_unverified(context->allocator, calling, 2, false, &program));
    bytecode::program_t exact = {};
    PYCO_SCRIPT_REQUIRE(context, _exact_copy(&program, &exact));
    const bytecode::_header_t *header = reinterpret_cast<const bytecode::_header_t *>(exact.block);
    _record(&exact, 1)->code_first = (exact.size - header->sections[static_cast<uint32_t>(bytecode::_section_t::code)].offset) / sizeof(uint32_t);
    PYCO_SCRIPT_CHECK(context, _breaks(context, &exact, 0, {}, evaluator::assumption_t::structure, "a callee's code past the block"));
    core::free(HEAP, exact.block, exact.size, 8);
    bytecode::destroy(&program);
    const hand_function_t swapped[] = {
        {.name = "one", .parameters = {}, .results = {INT32, 1}, .write_back_count = 0, .frame_size = 1, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {ONE, 2}, .name_range = {}},
        {.name = "two", .parameters = {}, .results = {INT32, 1}, .write_back_count = 0, .frame_size = 1, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {TWO, 2}, .name_range = {}},
    };
    PYCO_SCRIPT_REQUIRE(context, build_unverified(context->allocator, swapped, 2, false, &program));
    PYCO_SCRIPT_REQUIRE(context, _exact_copy(&program, &exact));
    bytecode::_function_record_t first = *_record(&exact, 0);
    _record(&exact, 0)->code_first = _record(&exact, 1)->code_first;
    _record(&exact, 0)->code_count = _record(&exact, 1)->code_count;
    _record(&exact, 1)->code_first = first.code_first;
    _record(&exact, 1)->code_count = first.code_count;
    const uint64_t two[] = {2};
    PYCO_SCRIPT_CHECK(context, _returned(context, &exact, 0, {}, LIMITS, {two, 1}, "function 1's code before function 0's"));
    core::free(HEAP, exact.block, exact.size, 8);
    bytecode::destroy(&program);
    // With debug info, a trapping instruction without its entry: the add's moved to the return (R1's 12).
    const hand_function_t adding = {.name = "adding", .parameters = {INT32, 1}, .results = {INT32, 1}, .write_back_count = 0, .frame_size = 1, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {TRAPS_ADDING, 2}, .name_range = {{1}, {2}}};
    PYCO_SCRIPT_REQUIRE(context, build_unverified(context->allocator, &adding, 1, true, &program));
    bytecode::function_t function = bytecode::function(&program, 0);
    const_cast<bytecode::debug_entry_t *>(function.entries.data)[0].offset = 1;
    const uint64_t biggest[] = {0x7FFFFFFF};
    PYCO_SCRIPT_CHECK(context, _breaks(context, &program, 0, {biggest, 1}, evaluator::assumption_t::debug, "a trap's entry moved"));
    // The entry back at the add, its range backwards; then the name range backwards, which a trap at the entry reports
    // (R1's 12, as amended at 08-2's table).
    bytecode::debug_entry_t *entry = const_cast<bytecode::debug_entry_t *>(function.entries.data);
    entry[0].offset = 0;
    entry[0].range = {{5}, {2}};
    PYCO_SCRIPT_CHECK(context, _breaks(context, &program, 0, {biggest, 1}, evaluator::assumption_t::debug, "a trap's range backwards"));
    bytecode::_function_record_t *record = _record(&program, 0);
    uint32_t start = record->name_start;
    record->name_start = record->name_end;
    record->name_end = start;
    evaluator::outcome_t entered = {.allocator = context->allocator};
    bool named = evaluator::run(&program, 0, {biggest, 1}, {.recursion_limit = 0, .step_budget = 10000}, &entered) == evaluator::ran_t::malformed && entered.broken == evaluator::assumption_t::debug;
    PYCO_SCRIPT_CHECK(context, named);
    evaluator::destroy(&entered);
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
                                       .modes = {.allocator = context->allocator},
                                       .constants = {.allocator = context->allocator},
                                       .code = {.allocator = context->allocator},
                                       .table_directory = {.allocator = context->allocator},
                                       .tables = {.allocator = context->allocator},
                                       .names = {.allocator = context->allocator},
                                       .entries = {.allocator = context->allocator},
                                       .callable = {.allocator = context->allocator},
                                       ._pool = {.allocator = context->allocator},
                                       ._open = false};
        PYCO_SCRIPT_CHECK(context, bytecode::begin_function(&builder, core::text("unknown"), {}, {}, {}, {}, 0, true) == bytecode::built_t::kept);
        PYCO_SCRIPT_CHECK(context, bytecode::emit(&builder, _op(opcode_t::step, 0, 0, 0), {}) == bytecode::built_t::kept && bytecode::emit(&builder, _op(opcode_t::step, 0, 0, 0), {}) == bytecode::built_t::kept);
        builder.code.data[builder.code.count - 1] = free_code;
        PYCO_SCRIPT_CHECK(context, bytecode::end_function(&builder, 0, 0) == bytecode::built_t::kept && bytecode::finish(&builder, &program) == bytecode::built_t::kept);
        PYCO_SCRIPT_CHECK(context, _breaks(context, &program, 0, {}, evaluator::assumption_t::decoding, "a word no row has"));
        bytecode::destroy(&program);
        bytecode::destroy(&builder);
    }
}
