// tests/vm/limit_tests.cpp - what the VM checks itself (plans/003 09 R2, R5, R9): calls through windows, the depth and
// the budget where the evaluator meets them, a zero budget and the interrupt, a trap's call stack, the stacks' growth
// to the limit and no further, each frame within a memory page, a refused frame, a refusal at every allocation, and
// debug builds' poison (R3).

#include "cases.h"

#include <stdio.h>
#include <string.h>

using namespace pyco_script;
using bytecode::instruction_t;
using bytecode::opcode_t;
using bytecode::slot_kind_t;
using bytecode::type_t;

static instruction_t _op(opcode_t opcode, uint8_t a, uint8_t b, uint8_t c)
{
    return {.opcode = opcode, .a = a, .b = b, .c = c, .d = 0, .word = 0};
}

static instruction_t _word(opcode_t opcode, uint8_t a, uint8_t b, uint32_t word)
{
    return {.opcode = opcode, .a = a, .b = b, .c = 0, .d = 0, .word = word};
}

static instruction_t _call(uint8_t window, uint8_t arguments, uint8_t results, uint32_t function)
{
    return {.opcode = opcode_t::call, .a = window, .b = arguments, .c = results, .d = 0, .word = function};
}

static uint8_t _type(type_t type)
{
    return static_cast<uint8_t>(type);
}

static const type_t INT32_[] = {type_t::int32};
static const type_t INT32_INT32_[] = {type_t::int32, type_t::int32};
static const type_t INT32_3_[] = {type_t::int32, type_t::int32, type_t::int32};

// 0, `count`: itself to its argument's depth, then the depth back: count(n) nests n + 1 frames.
static const instruction_t COUNT[] = {{.opcode = opcode_t::branch_equal_signed_short, .a = 0, .b = 0, .c = 0, .d = 0, .word = 7}, // 0
                                      _word(opcode_t::subtract_immediate_int32, 1, 0, 1),                                         // 2
                                      _call(1, 1, 1, 0),                                                                          // 4
                                      _word(opcode_t::add_immediate_int32, 1, 1, 1),                                              // 6
                                      _op(opcode_t::return_values, 1, 1, 0),                                                      // 8
                                      _op(opcode_t::return_values, 0, 1, 0)};                                                     // 9
// 1, `spin`: a step a turn, `n` turns.
static const instruction_t SPIN[] = {_op(opcode_t::step, 0, 0, 0),                                                                                // 0
                                     _word(opcode_t::subtract_immediate_int32, 0, 0, 1),                                                          // 1
                                     {.opcode = opcode_t::branch_not_equal_signed_short, .a = 0, .b = 0, .c = 0, .d = 0, .word = UINT32_MAX - 4}, // 3: to 0
                                     _op(opcode_t::return_values, 0, 1, 0)};                                                                      // 5
// 2, 3 and 4, `outer`, `middle` and `inner`: inner divides by zero two calls down, each call's window at its r0.
static const instruction_t OUTER[] = {_call(0, 1, 1, 3), _op(opcode_t::return_values, 0, 1, 0)};
static const instruction_t MIDDLE[] = {_call(0, 1, 1, 4), _op(opcode_t::return_values, 0, 1, 0)};
static const instruction_t INNER[] = {_word(opcode_t::load_immediate, 1, _type(type_t::int32), 0), _op(opcode_t::divide_int32, 2, 0, 1), _op(opcode_t::return_values, 2, 1, 0)};
// 5, `caller`: two values kept below a window of two arguments to `divide`, whose two results come back there.
static const instruction_t CALLER[] = {_word(opcode_t::load_immediate, 1, _type(type_t::int32), 7), // 0
                                       _op(opcode_t::move, 3, 0, 0),                                // 2
                                       _op(opcode_t::move, 4, 1, 0),                                // 3
                                       _call(3, 2, 2, 6),                                           // 4
                                       _op(opcode_t::move, 2, 1, 0),                                // 6
                                       _op(opcode_t::return_values, 2, 3, 0)};                      // 7
// 6, `divide`: the quotient and the remainder.
static const instruction_t DIVIDE[] = {_op(opcode_t::divide_int32, 2, 0, 1), _op(opcode_t::remainder_int32, 3, 0, 1), _op(opcode_t::return_values, 2, 2, 0)};
// 7, `swap`: both of its `&mutable` parameters written back, swapped.
static const instruction_t SWAP[] = {_op(opcode_t::move, 2, 0, 0), _op(opcode_t::return_values, 1, 2, 0)};
// 8, `calls`: `count(0)` once a turn, a step a turn, `n` turns.
static const instruction_t CALLS[] = {_op(opcode_t::step, 0, 0, 0),                                                                                // 0
                                      _word(opcode_t::load_immediate, 1, _type(type_t::int32), 0),                                                 // 1
                                      _call(1, 1, 1, 0),                                                                                           // 3
                                      _word(opcode_t::subtract_immediate_int32, 0, 0, 1),                                                          // 5
                                      {.opcode = opcode_t::branch_not_equal_signed_short, .a = 0, .b = 0, .c = 0, .d = 0, .word = UINT32_MAX - 8}, // 7: to 0
                                      _op(opcode_t::return_values, 0, 1, 0)};                                                                      // 9
// 9, `wide`: a frame of 256 calling itself with its window at r255, so its callee's frame ends 511 registers up.
static const instruction_t WIDE[] = {{.opcode = opcode_t::branch_equal_signed_short, .a = 0, .b = 0, .c = 0, .d = 0, .word = 5}, // 0: to 7
                                     _word(opcode_t::subtract_immediate_int32, 255, 0, 1),                                       // 2
                                     _call(255, 1, 1, 9),                                                                        // 4
                                     _op(opcode_t::return_values, 255, 1, 0),                                                    // 6
                                     _op(opcode_t::return_values, 0, 1, 0)};                                                     // 7
// 10, `table`: a jump table from 1, its entries to 5, 8 and 11 and its default to 2, each loading its own value.
static const instruction_t TABLE_CODE[] = {_word(opcode_t::jump_table, 0, 0, 0),                          // 0
                                           _word(opcode_t::load_immediate, 1, _type(type_t::int32), 100), // 2
                                           _op(opcode_t::return_values, 1, 1, 0),                         // 4
                                           _word(opcode_t::load_immediate, 1, _type(type_t::int32), 1),   // 5
                                           _op(opcode_t::return_values, 1, 1, 0),                         // 7
                                           _word(opcode_t::load_immediate, 1, _type(type_t::int32), 2),   // 8
                                           _op(opcode_t::return_values, 1, 1, 0),                         // 10
                                           _word(opcode_t::load_immediate, 1, _type(type_t::int32), 3),   // 11
                                           _op(opcode_t::return_values, 1, 1, 0)};                        // 13
static const int32_t TABLE[] = {3, 6, 9};
static const type_t UINT32_[] = {type_t::uint32};
// 12 and 13, `signed_table` and `unsigned_table`: `table`'s code on a 64-bit selector, from -1 on int64 and from
// 2^32 - 1 on uint64, so their entries cross zero and the 32-bit boundary.
static const type_t INT64_[] = {type_t::int64};
static const type_t UINT64_[] = {type_t::uint64};
constexpr uint64_t UNSIGNED_TABLE_LOW = 0xFFFFFFFFull;
// 11, `swaps`: `swap` called with its window at r0, so the callee's return moves its r1 and r2 to its r0 and r1, each
// value one register below itself, over the other.
static const instruction_t SWAPS[] = {_call(0, 2, 2, 7), _op(opcode_t::return_values, 0, 2, 0)};

static const hand_function_t FUNCTIONS[] = {
    {.name = "count", .parameters = {INT32_, 1}, .results = {INT32_, 1}, .write_back_count = 0, .frame_size = 2, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {COUNT, 6}, .name_range = {{1}, {6}}},
    {.name = "spin", .parameters = {INT32_, 1}, .results = {INT32_, 1}, .write_back_count = 0, .frame_size = 1, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {SPIN, 4}, .name_range = {{2}, {6}}},
    {.name = "outer", .parameters = {INT32_, 1}, .results = {INT32_, 1}, .write_back_count = 0, .frame_size = 1, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {OUTER, 2}, .name_range = {{3}, {8}}},
    {.name = "middle", .parameters = {INT32_, 1}, .results = {INT32_, 1}, .write_back_count = 0, .frame_size = 1, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {MIDDLE, 2}, .name_range = {{4}, {10}}},
    {.name = "inner", .parameters = {INT32_, 1}, .results = {INT32_, 1}, .write_back_count = 0, .frame_size = 3, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {INNER, 3}, .name_range = {{5}, {10}}},
    {.name = "caller", .parameters = {INT32_, 1}, .results = {INT32_3_, 3}, .write_back_count = 0, .frame_size = 5, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {CALLER, 6}, .name_range = {}},
    {.name = "divide", .parameters = {INT32_INT32_, 2}, .results = {INT32_INT32_, 2}, .write_back_count = 0, .frame_size = 4, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {DIVIDE, 3}, .name_range = {}},
    {.name = "swap", .parameters = {INT32_INT32_, 2}, .results = {INT32_INT32_, 2}, .write_back_count = 2, .frame_size = 3, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {SWAP, 2}, .name_range = {}},
    {.name = "calls", .parameters = {INT32_, 1}, .results = {INT32_, 1}, .write_back_count = 0, .frame_size = 2, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {CALLS, 6}, .name_range = {{9}, {14}}},
    {.name = "wide", .parameters = {INT32_, 1}, .results = {INT32_, 1}, .write_back_count = 0, .frame_size = 256, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {WIDE, 5}, .name_range = {}},
    {.name = "table", .parameters = {UINT32_, 1}, .results = {INT32_, 1}, .write_back_count = 0, .frame_size = 2, .constants = {}, .table = {TABLE, 3}, .table_low = 1, .table_default = 0, .code = {TABLE_CODE, 9}, .name_range = {}},
    {.name = "swaps", .parameters = {INT32_INT32_, 2}, .results = {INT32_INT32_, 2}, .write_back_count = 0, .frame_size = 2, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {SWAPS, 2}, .name_range = {}},
    {.name = "signed_table", .parameters = {INT64_, 1}, .results = {INT32_, 1}, .write_back_count = 0, .frame_size = 2, .constants = {}, .table = {TABLE, 3}, .table_low = static_cast<uint64_t>(int64_t{-1}), .table_default = 0, .code = {TABLE_CODE, 9}, .name_range = {}},
    {.name = "unsigned_table", .parameters = {UINT64_, 1}, .results = {INT32_, 1}, .write_back_count = 0, .frame_size = 2, .constants = {}, .table = {TABLE, 3}, .table_low = UNSIGNED_TABLE_LOW, .table_default = 0, .code = {TABLE_CODE, 9}, .name_range = {}},
};

constexpr uint32_t COUNT_FUNCTION = 0;
constexpr uint32_t SPIN_FUNCTION = 1;
constexpr uint32_t OUTER_FUNCTION = 2;
constexpr uint32_t INNER_FUNCTION = 4;
constexpr uint32_t CALLER_FUNCTION = 5;
constexpr uint32_t SWAP_FUNCTION = 7;
constexpr uint32_t CALLS_FUNCTION = 8;
constexpr uint32_t WIDE_FUNCTION = 9;
constexpr uint32_t TABLE_FUNCTION = 10;
constexpr uint32_t SWAPS_FUNCTION = 11;
constexpr uint32_t SIGNED_TABLE_FUNCTION = 12;
constexpr uint32_t UNSIGNED_TABLE_FUNCTION = 13;

static bool _built(test::context_t *context, bool debug, bytecode::verified_program_t *program)
{
    return verify_hand(context->allocator, FUNCTIONS, PYCO_SCRIPT_COUNT_OF(FUNCTIONS), debug, program);
}

// Whether the VM's last entry trapped as `trap` in `function` at `offset`, its range from `start` to `end`, after
// `steps` at `deepest`, with `frames` standing; printed when not.
static bool _trapped_as(const vm::context_t *machine, vm::ran_t ran, bytecode::trap_t trap, uint32_t function, uint32_t offset, uint32_t start, uint32_t end, uint64_t steps, uint32_t deepest, uint32_t frames, const char *name)
{
    bool same = ran == vm::ran_t::trapped && machine->trap == trap && machine->trap_function == function && machine->trap_offset == offset && machine->trap_range.start._value == start && machine->trap_range.end._value == end &&
                machine->steps == steps && machine->deepest == deepest && machine->frame_count == frames;
    if (!same)
    {
        printf("%s: ran %u, trap %u in function %u at %u, range %u-%u, %llu steps at depth %u, %u frames\n", name, static_cast<uint32_t>(ran), static_cast<uint32_t>(machine->trap), machine->trap_function, machine->trap_offset,
               machine->trap_range.start._value, machine->trap_range.end._value, static_cast<unsigned long long>(machine->steps), machine->deepest, machine->frame_count);
    }
    return same;
}

void calls_and_limits_run_as_the_evaluator_runs_them(test::context_t *context)
{
    // Every function under the limits the evaluator's own cases meet, held to it by vm_alike's rule in both of R2's
    // modes: the depth first at a call, then its step, the entry's level and step, a loop's steps, and windows with
    // values kept below them, several results, write-backs, and a return's values moved down over themselves.
    bytecode::verified_program_t program = {};
    PYCO_SCRIPT_REQUIRE(context, _built(context, true, &program));
    const uint64_t five[] = {5};
    const uint64_t zero[] = {0};
    const uint64_t three[] = {3};
    const uint64_t one[] = {1};
    const uint64_t pair[] = {7, static_cast<uint64_t>(-2)};
    struct run_t
    {
        uint32_t function;
        core::view_t<const uint64_t> arguments;
        evaluator::limits_t limits;
        const char *name;
    };
    const run_t runs[] = {
        {COUNT_FUNCTION, {five, 1}, {64, 10000}, "count(5)"},
        {COUNT_FUNCTION, {five, 1}, {3, 100}, "count(5) past the depth"},
        {COUNT_FUNCTION, {five, 1}, {100, 3}, "count(5) past the budget at a call"},
        {COUNT_FUNCTION, {five, 1}, {3, 3}, "count(5) at both limits"},
        {COUNT_FUNCTION, {five, 1}, {1, 100}, "count(5) at the entry's level"},
        {COUNT_FUNCTION, {zero, 1}, {1, 1}, "count(0) at the entry's level and step"},
        {SPIN_FUNCTION, {three, 1}, {1, 4}, "spin(3) within the budget"},
        {SPIN_FUNCTION, {three, 1}, {1, 3}, "spin(3) past it"},
        {OUTER_FUNCTION, {five, 1}, {64, 100}, "a division by zero two calls down"},
        {CALLER_FUNCTION, {five, 1}, {64, 100}, "a window above kept values"},
        {CALLER_FUNCTION, {zero, 1}, {64, 100}, "a window's callee trapping"},
        {SWAP_FUNCTION, {pair, 2}, {1, 1}, "write-backs"},
        {SWAPS_FUNCTION, {pair, 2}, {2, 100}, "a callee's results moved down over themselves"},
        {CALLS_FUNCTION, {three, 1}, {2, 100}, "calls in a loop"},
        {CALLS_FUNCTION, {one, 1}, {2, 2}, "a call's step past the budget in a loop"},
        {WIDE_FUNCTION, {one, 1}, {2, 100}, "a frame of 256 calling one at its r255"},
    };
    for (const run_t &run : runs)
    {
        PYCO_SCRIPT_CHECK(context, vm_runs_alike(context, &program, run.function, run.arguments, run.limits, run.name));
    }
    // A jump table's every entry from its low, and its default below and above them.
    const uint64_t selectors[] = {0, 1, 2, 3, 4};
    for (uint32_t index = 0; index < 5; index++)
    {
        PYCO_SCRIPT_CHECK(context, vm_runs_alike(context, &program, TABLE_FUNCTION, {selectors + index, 1}, {1, 1}, "a jump table's entry"));
    }
    // 64-bit selectors (plans/003 09 AQ17): each entry of both tables, the selectors just outside them, one 2^32 past
    // an entry, which an index cut to 32 bits would take as that entry, and the extremes. Each is held to the
    // evaluator, and to what its entry or the default loads: 1, 2 and 3, or 100.
    struct wide_t
    {
        uint32_t function;
        uint64_t selector;
        uint64_t loaded;
    };
    const uint64_t past = uint64_t{1} << 32;
    const wide_t wide[] = {
        {SIGNED_TABLE_FUNCTION, static_cast<uint64_t>(int64_t{-2}), 100},
        {SIGNED_TABLE_FUNCTION, static_cast<uint64_t>(int64_t{-1}), 1},
        {SIGNED_TABLE_FUNCTION, 0, 2},
        {SIGNED_TABLE_FUNCTION, 1, 3},
        {SIGNED_TABLE_FUNCTION, 2, 100},
        {SIGNED_TABLE_FUNCTION, past - 1, 100},
        {SIGNED_TABLE_FUNCTION, past + 1, 100},
        {SIGNED_TABLE_FUNCTION, static_cast<uint64_t>(INT64_MIN), 100},
        {SIGNED_TABLE_FUNCTION, static_cast<uint64_t>(INT64_MAX), 100},
        {UNSIGNED_TABLE_FUNCTION, UNSIGNED_TABLE_LOW - 1, 100},
        {UNSIGNED_TABLE_FUNCTION, UNSIGNED_TABLE_LOW, 1},
        {UNSIGNED_TABLE_FUNCTION, UNSIGNED_TABLE_LOW + 1, 2},
        {UNSIGNED_TABLE_FUNCTION, UNSIGNED_TABLE_LOW + 2, 3},
        {UNSIGNED_TABLE_FUNCTION, UNSIGNED_TABLE_LOW + 3, 100},
        {UNSIGNED_TABLE_FUNCTION, UNSIGNED_TABLE_LOW + past, 100},
        {UNSIGNED_TABLE_FUNCTION, 0, 100},
        {UNSIGNED_TABLE_FUNCTION, UINT64_MAX, 100},
    };
    vm::context_t tables = {};
    PYCO_SCRIPT_REQUIRE(context, vm::create({.allocator = context->allocator, .recursion_limit = 0, .step_budget = 0, .register_capacity = 0, .relocate_at_every_call = false}, &tables));
    for (const wide_t &run : wide)
    {
        PYCO_SCRIPT_CHECK(context, vm_runs_alike(context, &program, run.function, {&run.selector, 1}, {1, 1}, "a 64-bit selector"));
        uint64_t result = 0;
        bool loaded = vm::run(&tables, &program, run.function, {&run.selector, 1}, &result) == vm::ran_t::returned && result == run.loaded;
        if (!loaded)
        {
            printf("function %u's selector %llu loaded %llu, not %llu\n", run.function, static_cast<unsigned long long>(run.selector), static_cast<unsigned long long>(result), static_cast<unsigned long long>(run.loaded));
        }
        PYCO_SCRIPT_CHECK(context, loaded);
    }
    vm::destroy(&tables);
    // And where, as the evaluator's cases give it: count's call is at 4, its range 12-13.
    vm::context_t machine = {};
    PYCO_SCRIPT_REQUIRE(context, vm::create({.allocator = context->allocator, .recursion_limit = 3, .step_budget = 3, .register_capacity = 0, .relocate_at_every_call = false}, &machine));
    uint64_t result = 0;
    PYCO_SCRIPT_CHECK(context, _trapped_as(&machine, vm::run(&machine, &program, COUNT_FUNCTION, {five, 1}, &result), bytecode::trap_t::stack_overflow, COUNT_FUNCTION, 4, 12, 13, 3, 3, 3, "both limits: the depth"));
    vm::destroy(&machine);
    bytecode::destroy(&program);
}

void a_zero_budget_is_no_budget(test::context_t *context)
{
    // R9: 05 lets a host give no budget, which is 0: steps are still counted, and a run of more steps than any small
    // budget returns, as the evaluator's run with the largest budget does.
    bytecode::verified_program_t program = {};
    PYCO_SCRIPT_REQUIRE(context, _built(context, true, &program));
    vm::context_t machine = {};
    PYCO_SCRIPT_REQUIRE(context, vm::create({.allocator = context->allocator, .recursion_limit = 0, .step_budget = 0, .register_capacity = 0, .relocate_at_every_call = false}, &machine));
    const uint64_t turns[] = {100000};
    uint64_t result = 1;
    PYCO_SCRIPT_CHECK(context, vm::run(&machine, &program, SPIN_FUNCTION, {turns, 1}, &result) == vm::ran_t::returned && result == 0 && machine.steps == 100001 && machine.deepest == 1);
    PYCO_SCRIPT_CHECK(context, machine.recursion_limit == VM_RECURSION_LIMIT && machine.step_budget == 0);
    PYCO_SCRIPT_CHECK(context, vm_runs_alike(context, &program, SPIN_FUNCTION, {turns, 1}, {.recursion_limit = 1, .step_budget = UINT64_MAX}, "spin(100000) under the largest budget"));
    vm::destroy(&machine);
    bytecode::destroy(&program);
}

// An allocator that interrupts a context at its `at`-th allocation, as another thread might at any moment.
struct _interrupting_t
{
    const allocator_t *parent;
    vm::context_t *target;
    uint32_t at;
    uint32_t count;
    allocator_t view;
};

static void *_interrupting_allocate(void *user_data, size_t size, size_t alignment)
{
    _interrupting_t *interrupting = static_cast<_interrupting_t *>(user_data);
    if (++interrupting->count == interrupting->at)
    {
        vm::interrupt(interrupting->target);
    }
    return core::allocate(interrupting->parent, size, alignment);
}

static void _interrupting_free(void *user_data, void *pointer, size_t size, size_t alignment)
{
    core::free(static_cast<_interrupting_t *>(user_data)->parent, pointer, size, alignment);
}

void an_interrupt_stops_the_next_step_or_call(test::context_t *context)
{
    // R9: an interrupt sent between entries stops the next at its own step, at the function's name, and the trap
    // consumes it, so the entry after runs; one sent during a run stops it at its next step or call. Without a
    // budget, only the interrupt stops the run.
    bytecode::verified_program_t program = {};
    PYCO_SCRIPT_REQUIRE(context, _built(context, true, &program));
    vm::context_t machine = {};
    PYCO_SCRIPT_REQUIRE(context, vm::create({.allocator = context->allocator, .recursion_limit = 0, .step_budget = 0, .register_capacity = 0, .relocate_at_every_call = false}, &machine));
    const uint64_t three[] = {3};
    uint64_t result = 0;
    vm::interrupt(&machine);
    PYCO_SCRIPT_CHECK(context, _trapped_as(&machine, vm::run(&machine, &program, COUNT_FUNCTION, {three, 1}, &result), bytecode::trap_t::budget_exhausted, COUNT_FUNCTION, 0, 1, 6, 1, 1, 1, "interrupted between entries"));
    PYCO_SCRIPT_CHECK(context, vm::run(&machine, &program, COUNT_FUNCTION, {three, 1}, &result) == vm::ran_t::returned && result == 3 && machine._step_limit != 0);
    vm::destroy(&machine);
    // During a run: the stacks move at every call, so each call allocates twice, and the 9th allocation interrupts.
    // The context's own 2 come first and the entry's move third, so the 3rd call's second move sends it, after the
    // call's own check: `count` makes no step or call, so the next is `calls`' step at 0 on its 4th turn, the 8th
    // step: the entry's, and each turn's step and call.
    _interrupting_t interrupting = {.parent = context->allocator, .target = &machine, .at = 9, .count = 0, .view = {}};
    interrupting.view = {.allocate = _interrupting_allocate, .reallocate = nullptr, .free = _interrupting_free, .user_data = &interrupting};
    PYCO_SCRIPT_REQUIRE(context, vm::create({.allocator = &interrupting.view, .recursion_limit = 0, .step_budget = 0, .register_capacity = 0, .relocate_at_every_call = true}, &machine));
    const uint64_t forever[] = {1000000}; // far past the 4th turn, and over in moments when no interrupt stops it
    PYCO_SCRIPT_CHECK(context, _trapped_as(&machine, vm::run(&machine, &program, CALLS_FUNCTION, {forever, 1}, &result), bytecode::trap_t::budget_exhausted, CALLS_FUNCTION, 0, 10, 11, 8, 2, 1, "interrupted during a run"));
    PYCO_SCRIPT_CHECK(context, machine._step_limit != 0);
    vm::destroy(&machine);
    bytecode::destroy(&program);
}

void an_interrupt_stops_a_comparison_within_a_pair(test::context_t *context)
{
    // R33: `==` reads the interrupt at each pair of a dynamic array's elements, as the `step` row does. With no budget,
    // the run's first allocation (the push's) sends the interrupt; the program meets no loop and no call after it, so
    // only the comparison can see it: it traps `budget_exhausted` at `a == b` after one pair, two steps with the
    // entry's, and the trap consumes the interrupt. No clock decides anything.
    const char *const TEXT = "main :: function() bool {\n    a := [1, 2, 3]\n    a.push(4)\n    b := a\n    return a == b\n}\n";
    built_program_t built = {};
    bytecode::verified_program_t program = {};
    PYCO_SCRIPT_REQUIRE(context, generate_text(context, TEXT, false, true, &built, &program));
    uint32_t entry = function_named(&program, "main");
    PYCO_SCRIPT_REQUIRE(context, entry != UINT32_MAX);
    vm::context_t machine = {};
    PYCO_SCRIPT_REQUIRE(context, vm::create({.allocator = context->allocator, .recursion_limit = 0, .step_budget = 0, .register_capacity = 0, .relocate_at_every_call = false}, &machine));
    _interrupting_t interrupting = {.parent = context->allocator, .target = &machine, .at = 1, .count = 0, .view = {}};
    interrupting.view = {.allocate = _interrupting_allocate, .reallocate = nullptr, .free = _interrupting_free, .user_data = &interrupting};
    uint64_t result = 0;
    vm::ran_t ran = vm::run(&machine, &program, entry, {}, &result, &interrupting.view);
    // At the comparison's `==`, a range of two bytes, its debug range (the registry's locations start at 1).
    uint32_t start = static_cast<uint32_t>(strstr(TEXT, "== b") - TEXT) + 1;
    bool stopped = ran == vm::ran_t::trapped && machine.trap == bytecode::trap_t::budget_exhausted && machine.steps == 2 && machine._step_limit != 0 && interrupting.count >= 1 &&
                   machine.trap_range.start._value == start && machine.trap_range.end._value == start + 2;
    if (!stopped)
    {
        printf("a comparison interrupted: ran %u, trap %u, %llu steps, range %u-%u (`==` at %u), %u allocations\n", static_cast<uint32_t>(ran), static_cast<uint32_t>(machine.trap), static_cast<unsigned long long>(machine.steps),
               machine.trap_range.start._value, machine.trap_range.end._value, start, interrupting.count);
    }
    PYCO_SCRIPT_CHECK(context, stopped);
    vm::destroy(&machine);
    bytecode::destroy(&program);
    destroy(&built);
}

// The fixed array `g` of a_sort_is_charged_before_it_starts's program in the standing entry frame, as its eight
// int32s, into `values`: its memory slot is the frame's one of a fixed record.
static bool _standing_fixed(const vm::context_t *machine, const bytecode::verified_program_t *program, uint32_t entry, int32_t *values)
{
    bytecode::function_t function = bytecode::function(bytecode::program(program), entry);
    for (uint32_t index = 0; index < function.slots.count; index++)
    {
        const bytecode::slot_t &slot = function.slots.data[index];
        if (slot.kind == bytecode::slot_kind_t::memory && bytecode::record(bytecode::program(program), slot.record).kind == bytecode::record_kind_t::fixed && machine->frames[0].memory != nullptr)
        {
            memcpy(values, machine->frames[0].memory + slot.place, 8 * sizeof(int32_t));
            return true;
        }
    }
    return false;
}

void a_sort_is_charged_before_it_starts(test::context_t *context)
{
    // R33 (005/06-2c, ruled for a fixed array's sort): `sort` is charged length x ceil(log2(length)) steps before it
    // starts, a fixed array's as a dynamic one's, the budget and the interrupt read then, before an element moves.
    // `[8]int`'s 24 with the entry's step is 25: a budget of 24 traps at the sort, 25 runs it. Interrupted by the
    // push's allocation, the run's first, with no step or call after it, it traps at the sort with 25 steps, the trap
    // consuming the interrupt. Either trap leaves the array as it was, read in the standing frame.
    const char *const TEXT = "main :: function() int {\n    a := [1]\n    a.push(2)\n    g := [8]int{}\n    g[0] = 8\n    g[1] = 7\n    g[2] = 6\n    g[3] = 5\n    g[4] = 4\n    g[5] = 3\n    g[6] = 2\n    g[7] = 1\n"
                             "    g.sort()\n    return g[0] * 10 + a[1]\n}\n";
    const int32_t UNSORTED[8] = {8, 7, 6, 5, 4, 3, 2, 1};
    built_program_t built = {};
    bytecode::verified_program_t program = {};
    PYCO_SCRIPT_REQUIRE(context, generate_text(context, TEXT, false, true, &built, &program));
    uint32_t entry = function_named(&program, "main");
    PYCO_SCRIPT_REQUIRE(context, entry != UINT32_MAX);
    uint32_t start = static_cast<uint32_t>(strstr(TEXT, "g.sort()") - TEXT) + 1;
    for (uint32_t budget = 24; budget <= 25; budget++)
    {
        vm::context_t machine = {};
        PYCO_SCRIPT_REQUIRE(context, vm::create({.allocator = context->allocator, .recursion_limit = 0, .step_budget = budget, .register_capacity = 0, .relocate_at_every_call = false}, &machine));
        uint64_t result = 0;
        vm::ran_t ran = vm::run(&machine, &program, entry, {}, &result);
        int32_t values[8] = {};
        bool held = budget == 25 ? ran == vm::ran_t::returned && result == 12 && machine.steps == 25
                                 : ran == vm::ran_t::trapped && machine.trap == bytecode::trap_t::budget_exhausted && machine.steps == 25 && machine.trap_range.start._value >= start &&
                                       _standing_fixed(&machine, &program, entry, values) && memcmp(values, UNSORTED, sizeof(UNSORTED)) == 0;
        if (!held)
        {
            printf("a fixed sort under a budget of %u: ran %u, trap %u, %llu steps, result %llu, g[0] %d\n", budget, static_cast<uint32_t>(ran), static_cast<uint32_t>(machine.trap), static_cast<unsigned long long>(machine.steps),
                   static_cast<unsigned long long>(result), values[0]);
        }
        PYCO_SCRIPT_CHECK(context, held);
        vm::destroy(&machine);
    }
    vm::context_t machine = {};
    PYCO_SCRIPT_REQUIRE(context, vm::create({.allocator = context->allocator, .recursion_limit = 0, .step_budget = 0, .register_capacity = 0, .relocate_at_every_call = false}, &machine));
    _interrupting_t interrupting = {.parent = context->allocator, .target = &machine, .at = 1, .count = 0, .view = {}};
    interrupting.view = {.allocate = _interrupting_allocate, .reallocate = nullptr, .free = _interrupting_free, .user_data = &interrupting};
    uint64_t result = 0;
    vm::ran_t ran = vm::run(&machine, &program, entry, {}, &result, &interrupting.view);
    int32_t values[8] = {};
    bool stopped = ran == vm::ran_t::trapped && machine.trap == bytecode::trap_t::budget_exhausted && machine.steps == 25 && machine._step_limit != 0 && machine.trap_range.start._value >= start &&
                   _standing_fixed(&machine, &program, entry, values) && memcmp(values, UNSORTED, sizeof(UNSORTED)) == 0;
    if (!stopped)
    {
        printf("a fixed sort interrupted: ran %u, trap %u, %llu steps, range %u (the sort at %u), g[0] %d\n", static_cast<uint32_t>(ran), static_cast<uint32_t>(machine.trap), static_cast<unsigned long long>(machine.steps),
               machine.trap_range.start._value, start, values[0]);
    }
    PYCO_SCRIPT_CHECK(context, stopped);
    vm::destroy(&machine);
    bytecode::destroy(&program);
    destroy(&built);
}

void a_trap_keeps_its_call_stack(test::context_t *context)
{
    // R5: a trap two calls down is a value: the trapping instruction's function, offset and range, and the frames as
    // they stood, each with its call's offset in its caller, the entry's NO_OFFSET. Without debug info the range is
    // empty and the rest the same. Nothing is allocated at the trap.
    for (uint32_t debug = 0; debug < 2; debug++)
    {
        bytecode::verified_program_t program = {};
        PYCO_SCRIPT_REQUIRE(context, _built(context, debug == 1, &program));
        core::tracking_allocator_t tracking = {.parent = context->allocator};
        vm::context_t machine = {};
        PYCO_SCRIPT_REQUIRE(context, vm::create({.allocator = core::allocator_of(&tracking), .recursion_limit = 0, .step_budget = 0, .register_capacity = 0, .relocate_at_every_call = false}, &machine));
        uint64_t before = core::allocation_count(&tracking);
        const uint64_t five[] = {5};
        uint64_t result = 0;
        uint32_t start = debug == 1 ? 11 : 0;
        uint32_t end = debug == 1 ? 12 : 0;
        PYCO_SCRIPT_CHECK(context, _trapped_as(&machine, vm::run(&machine, &program, OUTER_FUNCTION, {five, 1}, &result), bytecode::trap_t::division_by_zero, INNER_FUNCTION, 2, start, end, 3, 3, 3, "two calls down"));
        PYCO_SCRIPT_CHECK(context, core::allocation_count(&tracking) == before);
        PYCO_SCRIPT_CHECK(context, machine.frames[0].function == OUTER_FUNCTION && machine.frames[1].function == OUTER_FUNCTION + 1 && machine.frames[2].function == INNER_FUNCTION);
        PYCO_SCRIPT_CHECK(context, vm::call_offset(&machine, &program, 0) == bytecode::NO_OFFSET && vm::call_offset(&machine, &program, 1) == 0 && vm::call_offset(&machine, &program, 2) == 0);
        vm::destroy(&machine);
        core::destroy(&tracking);
        bytecode::destroy(&program);
    }
}

void the_stacks_grow_to_the_limit_and_no_further(test::context_t *context)
{
    // R2: from one register, the stacks grow by doubling as the depth needs them, the registers never past the
    // limit's (limit + 1) * 256 and the records never past the limit, which the depth, checked first, keeps; a first
    // capacity past what the limit lets a run use is that, and a limit past the most a context counts is that.
    bytecode::verified_program_t program = {};
    PYCO_SCRIPT_REQUIRE(context, _built(context, true, &program));
    vm::context_t machine = {};
    PYCO_SCRIPT_REQUIRE(context, vm::create({.allocator = context->allocator, .recursion_limit = 100, .step_budget = 0, .register_capacity = 1, .relocate_at_every_call = false}, &machine));
    PYCO_SCRIPT_CHECK(context, machine.register_capacity == 1 && machine.frame_capacity == 1);
    const uint64_t deepest[] = {99};
    uint64_t result = 0;
    PYCO_SCRIPT_CHECK(context, vm::run(&machine, &program, COUNT_FUNCTION, {deepest, 1}, &result) == vm::ran_t::returned && result == 99 && machine.deepest == 100);
    PYCO_SCRIPT_CHECK(context, machine.register_capacity >= 101 && machine.register_capacity <= 101 * 256 && machine.frame_capacity >= 100 && machine.frame_capacity <= 100);
    const uint64_t past[] = {100};
    PYCO_SCRIPT_CHECK(context, _trapped_as(&machine, vm::run(&machine, &program, COUNT_FUNCTION, {past, 1}, &result), bytecode::trap_t::stack_overflow, COUNT_FUNCTION, 4, 12, 13, 100, 100, 100, "the limit's call"));
    PYCO_SCRIPT_CHECK(context, machine.frame_capacity == 100);
    vm::destroy(&machine);
    // A doubling past the limit's registers stops at them: under a limit of 2, 768, from 500 to the 511 `wide`'s
    // callee needs.
    PYCO_SCRIPT_REQUIRE(context, vm::create({.allocator = context->allocator, .recursion_limit = 2, .step_budget = 0, .register_capacity = 500, .relocate_at_every_call = false}, &machine));
    const uint64_t one[] = {1};
    PYCO_SCRIPT_CHECK(context, machine.register_capacity == 500 && machine.frame_capacity == 2);
    PYCO_SCRIPT_CHECK(context, vm::run(&machine, &program, WIDE_FUNCTION, {one, 1}, &result) == vm::ran_t::returned && result == 0 && machine.register_capacity == 3 * 256);
    vm::destroy(&machine);
    PYCO_SCRIPT_REQUIRE(context, vm::create({.allocator = context->allocator, .recursion_limit = 3, .step_budget = 0, .register_capacity = UINT32_MAX, .relocate_at_every_call = false}, &machine));
    PYCO_SCRIPT_CHECK(context, machine.register_capacity == 4 * 256 && machine.frame_capacity == 3);
    vm::destroy(&machine);
    PYCO_SCRIPT_REQUIRE(context, vm::create({.allocator = context->allocator, .recursion_limit = UINT32_MAX, .step_budget = 0, .register_capacity = 1, .relocate_at_every_call = false}, &machine));
    PYCO_SCRIPT_CHECK(context, machine.recursion_limit == vm::RECURSION_LIMIT_MAXIMUM && machine.frame_capacity == 1);
    vm::destroy(&machine);
    bytecode::destroy(&program);
}

// An allocator that gives each block the worst place its contract allows: the block's first byte stands its own
// alignment before a memory page's end, so records aligned to less than their size have the first of them across it.
// The word before a block keeps what `parent` gave. A page is the smallest a system has: a larger one's end is one of
// its ends too.
constexpr size_t PAGE = 4096;
static_assert(MAXIMUM_ALIGNMENT <= PAGE, "a block's alignment before a page's end is within the page");

struct page_end_allocator_t
{
    const allocator_t *parent;
};

static void *_page_end_allocate(void *user_data, size_t size, size_t alignment)
{
    const page_end_allocator_t *placing = static_cast<const page_end_allocator_t *>(user_data);
    uint8_t *given = static_cast<uint8_t *>(core::allocate(placing->parent, size + PAGE + sizeof(uint8_t *), alignof(uint8_t *)));
    if (given == nullptr)
    {
        return nullptr;
    }
    uintptr_t from = reinterpret_cast<uintptr_t>(given);
    uintptr_t end = (from + sizeof(uint8_t *) + alignment + PAGE - 1) & ~static_cast<uintptr_t>(PAGE - 1);
    uint8_t *block = given + (end - alignment - from);
    memcpy(block - sizeof(uint8_t *), &given, sizeof(uint8_t *));
    return block;
}

static void _page_end_free(void *user_data, void *pointer, size_t size, size_t alignment)
{
    PYCO_SCRIPT_UNUSED(alignment);
    const page_end_allocator_t *placing = static_cast<const page_end_allocator_t *>(user_data);
    uint8_t *given = nullptr;
    memcpy(&given, static_cast<const uint8_t *>(pointer) - sizeof(uint8_t *), sizeof(uint8_t *));
    core::free(placing->parent, given, size + PAGE + sizeof(uint8_t *), alignof(uint8_t *));
}

void no_frame_lies_across_a_pages_end(test::context_t *context)
{
    // AQ673: a call and a return write and read a frame by pairs of words, slow where a page's end parts them, so a
    // program could run its calls up to 2.9 times slower by where the host's allocator put the frames. None is across
    // one wherever an allocator that keeps its contract puts them, the first record's and each growth's.
    bytecode::verified_program_t program = {};
    PYCO_SCRIPT_REQUIRE(context, _built(context, true, &program));
    page_end_allocator_t placing = {.parent = context->allocator};
    const allocator_t allocator = {.allocate = _page_end_allocate, .reallocate = nullptr, .free = _page_end_free, .user_data = &placing};
    const uint64_t past[] = {100};
    for (uint32_t mode = 0; mode < 2; mode++)
    {
        vm::context_t machine = {};
        PYCO_SCRIPT_REQUIRE(context, vm::create({.allocator = &allocator, .recursion_limit = 100, .step_budget = 0, .register_capacity = 1, .relocate_at_every_call = mode == 1}, &machine));
        uint64_t result = 0;
        PYCO_SCRIPT_REQUIRE(context, vm::run(&machine, &program, COUNT_FUNCTION, {past, 1}, &result) == vm::ran_t::trapped && machine.frame_count == 100);
        PYCO_SCRIPT_CHECK(context, (reinterpret_cast<uintptr_t>(machine.frames) + alignof(vm::frame_t)) % PAGE == 0); // the allocator's worst place
        uint32_t across = 0;
        for (uint32_t index = 0; index < machine.frame_count; index++)
        {
            uintptr_t first = reinterpret_cast<uintptr_t>(&machine.frames[index]);
            across += first / PAGE != (first + sizeof(vm::frame_t) - 1) / PAGE;
        }
        PYCO_SCRIPT_CHECK_EQUAL(context, across, 0u);
        vm::destroy(&machine);
    }
    bytecode::destroy(&program);
}

void a_refused_frame_traps_out_of_memory(test::context_t *context)
{
    // R2: a refusal of the room for a frame traps with out_of_memory where stack_overflow would be: at the call, the
    // step counted, or at the entry for the entry's own; the context keeps its stacks, runs again, and leaks nothing.
    bytecode::verified_program_t program = {};
    PYCO_SCRIPT_REQUIRE(context, _built(context, true, &program));
    const uint64_t five[] = {5};
    uint64_t result = 0;
    {
        // Two registers hold count's frame and one record its entry: the first call grows the registers, then the
        // records, refused.
        core::tracking_allocator_t tracking = {.parent = context->allocator};
        vm::context_t machine = {};
        PYCO_SCRIPT_REQUIRE(context, vm::create({.allocator = core::allocator_of(&tracking), .recursion_limit = 0, .step_budget = 0, .register_capacity = 2, .relocate_at_every_call = false}, &machine));
        tracking.fail_at = core::allocation_count(&tracking) + 2;
        PYCO_SCRIPT_CHECK(context, _trapped_as(&machine, vm::run(&machine, &program, COUNT_FUNCTION, {five, 1}, &result), bytecode::trap_t::out_of_memory, COUNT_FUNCTION, 4, 12, 13, 2, 1, 1, "the records' growth refused"));
        PYCO_SCRIPT_CHECK(context, vm::run(&machine, &program, COUNT_FUNCTION, {five, 1}, &result) == vm::ran_t::returned && result == 5);
        vm::destroy(&machine);
        PYCO_SCRIPT_CHECK(context, core::live_count(&tracking) == 0 && core::error_count(&tracking) == 0);
        core::destroy(&tracking);
    }
    {
        // One register cannot hold the entry's frame of two: the entry's growth, refused, traps at the entry.
        core::tracking_allocator_t tracking = {.parent = context->allocator};
        vm::context_t machine = {};
        PYCO_SCRIPT_REQUIRE(context, vm::create({.allocator = core::allocator_of(&tracking), .recursion_limit = 0, .step_budget = 0, .register_capacity = 1, .relocate_at_every_call = false}, &machine));
        tracking.fail_at = core::allocation_count(&tracking) + 1;
        PYCO_SCRIPT_CHECK(context, _trapped_as(&machine, vm::run(&machine, &program, COUNT_FUNCTION, {five, 1}, &result), bytecode::trap_t::out_of_memory, COUNT_FUNCTION, 0, 1, 6, 1, 1, 1, "the entry's growth refused"));
        vm::destroy(&machine);
        PYCO_SCRIPT_CHECK(context, core::live_count(&tracking) == 0 && core::error_count(&tracking) == 0);
        core::destroy(&tracking);
    }
    bytecode::destroy(&program);
}

void a_refusal_anywhere_in_the_vm_ends_clean(test::context_t *context)
{
    // R2's sweep: each allocation of a context's and its run's refused in turn, the stacks moving at every call from
    // one register, ends as create's false or the run's out_of_memory, and the rest as the whole run; nothing leaks.
    bytecode::verified_program_t program = {};
    PYCO_SCRIPT_REQUIRE(context, _built(context, true, &program));
    const uint64_t twenty[] = {20};
    bool clean = true;
    uint64_t refused = 1;
    for (; refused < 10000 && clean; refused++)
    {
        core::tracking_allocator_t tracking = {.parent = context->allocator, .fail_at = refused};
        vm::context_t machine = {};
        bool created = vm::create({.allocator = core::allocator_of(&tracking), .recursion_limit = 64, .step_budget = 0, .register_capacity = 1, .relocate_at_every_call = true}, &machine);
        uint64_t result = 0;
        vm::ran_t ran = created ? vm::run(&machine, &program, COUNT_FUNCTION, {twenty, 1}, &result) : vm::ran_t::trapped;
        bool reached = tracking.fail_at <= core::allocation_count(&tracking);
        tracking.fail_at = 0;
        if (reached)
        {
            clean = !created || (ran == vm::ran_t::trapped && machine.trap == bytecode::trap_t::out_of_memory);
        }
        else
        {
            clean = created && ran == vm::ran_t::returned && result == 20;
        }
        if (!clean)
        {
            printf("refusing allocation %llu of the VM's: created %u, ran %u, trap %u\n", static_cast<unsigned long long>(refused), created, static_cast<uint32_t>(ran), static_cast<uint32_t>(machine.trap));
        }
        vm::destroy(&machine);
        clean = clean && core::live_count(&tracking) == 0 && core::error_count(&tracking) == 0;
        core::destroy(&tracking);
        if (!reached)
        {
            break;
        }
    }
    PYCO_SCRIPT_CHECK(context, clean);
    printf("the VM's refusal sweep: %llu allocations refused in turn\n", static_cast<unsigned long long>(refused - 1));
    bytecode::destroy(&program);
}

// AQ273 (plans/005-data 08): every row the table gives TRAP_OUT_OF_MEMORY is refused at its own row. The sweep above
// runs `count`, which allocates through no row, and the fuzzes refuse one allocation an input, so a writable span's
// make of a shared array (`span_make_mutable`) was refused by none since 07-3c. This program reaches each such row
// with an operand that makes it allocate (a shared array, string or map written, made its own, or grown), every
// allocation of its run refused in turn; each refusal ends out_of_memory with nothing leaked, the row at each trap
// recorded, and any row of the table's out_of_memory set never seen there fails, so the next allocating row is swept
// as soon as the table names it.
static const char ALLOCATING[] = "point :: struct { x int, name string }\n"
    "\n"
    "grow :: function(&mutable values span[int]) {\n"
    "    for &mutable value in values {\n"
    "        value += 1\n"
    "    }\n"
    "}\n"
    "\n"
    "main :: function() int {\n"
    "    numbers := [1, 2, 3]\n"
    "    names := [\"b\", \"a\"]\n"
    "    points := [point { .x = 1, .name = \"p\" }]\n"
    "    ages := [\"a\": 1, \"b\": 2]\n"
    "    word := \"ab\" + names[0]\n"
    "    word += \"c\"\n"
    "    part := word[1 ..< 3]\n"
    "    trimmed := \" x \".trim()\n"
    "    said := \"{word}:{numbers[0]}\"\n"
    "    stored := numbers\n"
    "    stored[0] = 9\n"
    "    pushed := numbers\n"
    "    pushed.push(4)\n"
    "    popped := numbers\n"
    "    total := popped.pop()\n"
    "    sliced := numbers[0 ..< 2]\n"
    "    records := points\n"
    "    records[0] = point { .x = 2, .name = \"q\" }\n"
    "    grown := points\n"
    "    grown.push(point { .x = 3, .name = \"r\" })\n"
    "    shrunk := points\n"
    "    taken := shrunk.pop()\n"
    "    pieces := \"a,b\".split(\",\")\n"
    "    removed := numbers\n"
    "    total += removed.remove(0)\n"
    "    inserted := numbers\n"
    "    inserted.insert(0, 7)\n"
    "    placed := points\n"
    "    placed.insert(0, point { .x = 4, .name = \"s\" })\n"
    "    room := numbers\n"
    "    room.reserve(10)\n"
    "    record_room := points\n"
    "    record_room.reserve(10)\n"
    "    fixed := [3]int{}\n"
    "    fixed[0] = 3\n"
    "    fixed[1] = 1\n"
    "    fixed.sort()\n"
    "    fixed_part := fixed[0 ..< 2]\n"
    "    added := ages\n"
    "    added[\"c\"] = 3\n"
    "    dropped := ages\n"
    "    total += dropped.remove(\"a\") ?? 0\n"
    "    keys := ages.keys()\n"
    "    values := ages.values()\n"
    "    looped := ages\n"
    "    for &mutable count in looped {\n"
    "        count += 1\n"
    "    }\n"
    "    owners := [\"a\": point { .x = 5, .name = \"t\" }]\n"
    "    moved := owners\n"
    "    if &mutable owner := moved[\"a\"] {\n"
    "        owner.x += 1\n"
    "    }\n"
    "    marked := points\n"
    "    for &mutable marking in marked {\n"
    "        marking.x += 1\n"
    "    }\n"
    "    walked := numbers\n"
    "    for &mutable value in walked {\n"
    "        value += 1\n"
    "    }\n"
    "    held := ages\n"
    "    if &mutable value := held[\"b\"] {\n"
    "        value += 1\n"
    "    }\n"
    "    spanned := numbers\n"
    "    grow(&mutable spanned)\n"
    "    filled := numbers\n"
    "    filled.fill(6)\n"
    "    record_filled := points\n"
    "    record_filled.fill(point { .x = 7, .name = \"u\" })\n"
    "    total += filled.sum() + record_filled[0].x\n"
    "    return total + part.length() + trimmed.length() + said.length() + stored[0] + pushed.length() + sliced.length() + records[0].x + grown.length() + taken.x + pieces.length() + inserted[0] + placed[0].x + room.length() + record_room.length() + fixed_part.length() + added.length() + keys.length() + values.length() + (looped[\"a\"] ?? 0) + (moved[\"a\"]?.x ?? 0) + walked[0] + marked[0].x + (held[\"b\"] ?? 0) + spanned[0]\n"
    "}\n"
    "";

// Each allocation of `function`'s run refused in turn: each refusal ends out_of_memory with nothing leaked, its row
// marked in `seen`, and past the last the run ends as it does unrefused. False, printed, when one did not; `swept`
// counts the refusals. The stacks move at every call, but where `still`: a host's function moves them itself then, and
// goes on where they could not be.
static bool _rows_refused(test::context_t *context, const bytecode::verified_program_t *program, uint32_t function, bool *seen, uint64_t *swept, bool still = false)
{
    const vm::options_t options = {.allocator = context->allocator, .recursion_limit = 64, .step_budget = 0, .register_capacity = 1, .relocate_at_every_call = !still};
    // Room for every result a swept program gives (006/01's give three), compared whole.
    uint64_t whole[16] = {};
    {
        vm::context_t machine = {};
        if (!vm::create(options, &machine) || vm::run(&machine, program, function, {}, whole) != vm::ran_t::returned)
        {
            printf("the allocating rows' program %u did not run whole\n", function);
            vm::destroy(&machine);
            return false;
        }
        vm::destroy(&machine);
    }
    const bytecode::program_t *code = bytecode::program(program);
    bool clean = true;
    for (uint64_t refused = 1; refused < 100000 && clean; refused++)
    {
        core::tracking_allocator_t tracking = {.parent = context->allocator, .fail_at = refused};
        vm::context_t machine = {};
        vm::options_t refusing = options;
        refusing.allocator = core::allocator_of(&tracking);
        bool created = vm::create(refusing, &machine);
        uint64_t result[16] = {};
        vm::ran_t ran = created ? vm::run(&machine, program, function, {}, result) : vm::ran_t::trapped;
        bool reached = tracking.fail_at <= core::allocation_count(&tracking);
        tracking.fail_at = 0;
        if (reached)
        {
            clean = !created || (ran == vm::ran_t::trapped && machine.trap == bytecode::trap_t::out_of_memory);
            bytecode::function_t trapping = created && clean ? bytecode::function(code, machine.trap_function) : bytecode::function_t{};
            bytecode::instruction_t instruction = {};
            uint32_t words = 0;
            if (created && clean && bytecode::decode(trapping.code.data, trapping.code.count, machine.trap_offset, &instruction, &words))
            {
                seen[static_cast<uint32_t>(instruction.opcode)] = true;
            }
        }
        else
        {
            clean = created && ran == vm::ran_t::returned && memcmp(result, whole, sizeof(whole)) == 0;
        }
        if (!clean)
        {
            printf("refusing allocation %llu of the allocating rows' program %u: created %u, ran %u, trap %u\n", static_cast<unsigned long long>(refused), function, created, static_cast<uint32_t>(ran), static_cast<uint32_t>(machine.trap));
        }
        vm::destroy(&machine);
        clean = clean && core::live_count(&tracking) == 0 && core::error_count(&tracking) == 0;
        core::destroy(&tracking);
        *swept += 1;
        if (!reached)
        {
            break;
        }
    }
    return clean;
}

// The two map rows codegen reaches only on a map `map_own` has made its own (005/07 R8), each by hand on a shared one:
// records 0 a string, 1 { int32 }, 2 [string: record 1], 3 [string: int32]; map 0 ["ab": {3}, "c": {5}] of record 2 in
// constant 0 and map 1 ["ab": 3, "c": 5] of record 3 in constant 1, one set of bytes (a one-field value is laid out as
// its int32). `store` copies map 1 into s0 and stores 9 at position 0 with `map_value_store`, whose value is a
// scalar; `element` copies map 0 and takes position 0's value by `map_value_element_mutable`, writing 9.
namespace
{
    const uint32_t SHARED_MAP_FIELDS[] = {bytecode::RECORD_BASE + 0, bytecode::RECORD_BASE + 1};
    const uint32_t SHARED_VALUE_FIELDS[] = {static_cast<uint32_t>(type_t::int32)};
    const uint32_t SHARED_SCALAR_FIELDS[] = {bytecode::RECORD_BASE + 0, static_cast<uint32_t>(type_t::int32)};
    const hand_record_t SHARED_RECORDS[] = {{{nullptr, 0}, bytecode::record_kind_t::string}, {{SHARED_VALUE_FIELDS, 1}}, {{SHARED_MAP_FIELDS, 2}, bytecode::record_kind_t::map},
                                            {{SHARED_SCALAR_FIELDS, 2}, bytecode::record_kind_t::map}};
    const core::string_view_t SHARED_TEXTS[] = {core::text("ab"), core::text("c")};
    const uint8_t SHARED_MAP_BYTES[] = {1, 0, 0, 0, 0, 0, 0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 3, 0, 0, 0, 5, 0, 0, 0};
    const hand_map_t SHARED_MAPS[] = {{2, 2, {SHARED_MAP_BYTES, 24}, 0}, {3, 2, {SHARED_MAP_BYTES, 24}, 0}};
    const uint8_t SHARED_MAP_WORD[] = {1, 0, 0, 0, 0, 0, 0, 0};
    const uint8_t SHARED_SCALAR_WORD[] = {2, 0, 0, 0, 0, 0, 0, 0};
    const hand_constant_t SHARED_CONSTANTS[] = {{2, {SHARED_MAP_WORD, 8}}, {3, {SHARED_SCALAR_WORD, 8}}};
    const hand_memory_t SHARED_MEMORY = {.records = {SHARED_RECORDS, 4}, .constants = {SHARED_CONSTANTS, 2}, .strings = {SHARED_TEXTS, 2}, .text_forms = {}, .text_formats = {}, .arrays = {}, .maps = {SHARED_MAPS, 2}};
    const bytecode::slot_t SHARED_SLOTS[] = {{slot_kind_t::memory, 2, 0}};
    const bytecode::slot_t SCALAR_SLOTS[] = {{slot_kind_t::memory, 3, 0}};
    const instruction_t SHARED_STORE[] = {
        {.opcode = opcode_t::address_of, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::copy_constant, .a = 0, .b = 0, .c = 0, .d = 0, .word = 1},
        {.opcode = opcode_t::load_immediate, .a = 1, .b = static_cast<uint8_t>(type_t::int32), .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::load_immediate, .a = 2, .b = static_cast<uint8_t>(type_t::int32), .c = 0, .d = 0, .word = 9},
        {.opcode = opcode_t::map_value_store, .a = 0, .b = 1, .c = 2, .d = 0, .word = 3u << 8},
        {.opcode = opcode_t::return_values, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0},
    };
    const instruction_t SHARED_ELEMENT[] = {
        {.opcode = opcode_t::address_of, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::copy_constant, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::load_immediate, .a = 1, .b = static_cast<uint8_t>(type_t::int32), .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::map_value_element_mutable, .a = 2, .b = 0, .c = 1, .d = 0, .word = 2u << 8}, // the map's record (codegen's)
        {.opcode = opcode_t::load_immediate, .a = 3, .b = static_cast<uint8_t>(type_t::int32), .c = 0, .d = 0, .word = 9},
        {.opcode = opcode_t::store_through, .a = 3, .b = 2, .c = static_cast<uint8_t>(type_t::int32), .d = 0, .word = 0},
        {.opcode = opcode_t::return_values, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0},
    };
    const hand_function_t SHARED_FUNCTIONS[2] = {
        {.name = "store", .parameters = {}, .results = {}, .write_back_count = 0, .frame_size = 3, .constants = {}, .table = {}, .table_low = 0, .table_default = 0,
         .code = {SHARED_STORE, PYCO_SCRIPT_COUNT_OF(SHARED_STORE)}, .name_range = {}, .modes = {}, .slots = {SCALAR_SLOTS, 1}, .memory_size = 8, .counted_first = 0, .counted_count = 1},
        {.name = "element", .parameters = {}, .results = {}, .write_back_count = 0, .frame_size = 4, .constants = {}, .table = {}, .table_low = 0, .table_default = 0,
         .code = {SHARED_ELEMENT, PYCO_SCRIPT_COUNT_OF(SHARED_ELEMENT)}, .name_range = {}, .modes = {}, .slots = {SHARED_SLOTS, 1}, .memory_size = 8, .counted_first = 0, .counted_count = 1},
    };
} // namespace

// A call of a host's function, `test.made() bool`, which makes a string and drops it, and ends the entry with no memory
// where it can't (plans/007-boundary 02).
namespace
{
    const type_t MADE_RESULTS[] = {type_t::boolean};
    const instruction_t MADE_CODE[] = {
        {.opcode = opcode_t::host_call, .a = 0, .b = 0, .c = 1, .d = 0, .word = 0},
        {.opcode = opcode_t::return_values, .a = 0, .b = 1, .c = 0, .d = 0, .word = 0},
    };
    const hand_function_t MADE_FUNCTIONS[] = {
        {.name = "main", .parameters = {}, .results = {MADE_RESULTS, 1}, .write_back_count = 0, .frame_size = 1, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {MADE_CODE, 2}, .name_range = {}, .modes = {}, .slots = {},
         .memory_size = 0, .counted_first = 0, .counted_count = 0},
    };
    const hand_text_form_t MADE_FORMS[] = {{bytecode::text_kind_t::scalar, {}, static_cast<uint32_t>(type_t::boolean), {}}};
    const uint32_t MADE_RESULT_FORMS[] = {0};
    const bytecode::signature_t MADE_SIGNATURES[] = {{.parameters = {}, .modes = {}, .results = {MADE_RESULTS, 1}, .write_back_count = 0, .slots = {}}};
    const bytecode::host_function_t MADE_CALLED[] = {{.module = core::text("test"), .type_form = bytecode::NO_TYPE_FORM, .name = core::text("made"), .signature = 0, .effect = bytecode::host_effect_t::reads, .forms = {MADE_RESULT_FORMS, 1}, .traps = {}}};
    const hand_memory_t MADE_MEMORY = {.records = {}, .constants = {}, .strings = {}, .text_forms = {MADE_FORMS, 1}, .text_formats = {}, .arrays = {}, .maps = {}, .signatures = {MADE_SIGNATURES, 1}, .method_tables = {}, .host_types = {}, .host_constants = {}, .host_functions = {MADE_CALLED, 1}, .host_traps = {}};
} // namespace

static void _makes_a_string(host_call_t *call, void *)
{
    uint64_t word = 0;
    if (!vm::make_string(call->context, "made and dropped", 16, &word))
    {
        call->raised = vm::RAISED_OUT_OF_MEMORY;
        return;
    }
    vm::give_scalar(call, 0, 1);
}

void every_allocating_row_is_refused_at_its_row(test::context_t *context)
{
    built_program_t built = {};
    bytecode::verified_program_t program = {};
    PYCO_SCRIPT_REQUIRE(context, generate_text(context, ALLOCATING, false, false, &built, &program));
    uint32_t entry = function_named(&program, "main");
    PYCO_SCRIPT_REQUIRE(context, entry != UINT32_MAX);
    bytecode::verified_program_t shared = {};
    PYCO_SCRIPT_REQUIRE(context, verify_hand(context->allocator, SHARED_FUNCTIONS, 2, false, &shared, &SHARED_MEMORY));
    constexpr uint32_t OPCODES = PYCO_SCRIPT_COUNT_OF(bytecode::_PAGES);
    bool seen[OPCODES] = {};
    uint64_t swept = 0;
    bool clean = _rows_refused(context, &program, entry, seen, &swept);
    clean = _rows_refused(context, &shared, 0, seen, &swept) && clean;
    clean = _rows_refused(context, &shared, 1, seen, &swept) && clean;
    // A call through a function value's frame and `sort_by`'s rows (006/01 R1, R13), hand-built.
    bytecode::verified_program_t valued = {};
    PYCO_SCRIPT_REQUIRE(context, verify_hand(context->allocator, FUNCTION_FUNCTIONS, 4, false, &valued, &FUNCTION_MEMORY));
    bytecode::verified_program_t sorted = {};
    PYCO_SCRIPT_REQUIRE(context, verify_hand(context->allocator, SORT_BY_FUNCTIONS, 1, false, &sorted, &SORT_BY_MEMORY));
    clean = _rows_refused(context, &valued, 0, seen, &swept) && clean;
    clean = _rows_refused(context, &sorted, 0, seen, &swept) && clean;
    // An interface value's makes, from a record and from a scalar, and its member calls, a `mutable` one copying a
    // shared block (006/02 R2, R6), hand-built.
    bytecode::verified_program_t interfaced = {};
    PYCO_SCRIPT_REQUIRE(context, verify_hand(context->allocator, INTERFACE_FUNCTIONS, 5, false, &interfaced, &INTERFACE_MEMORY));
    clean = _rows_refused(context, &interfaced, 0, seen, &swept) && clean;
    bytecode::verified_program_t making = {};
    PYCO_SCRIPT_REQUIRE(context, verify_hand(context->allocator, MADE_FUNCTIONS, 1, true, &making, &MADE_MEMORY));
    bytecode::set_host_function(&making, 0, _makes_a_string, nullptr);
    clean = _rows_refused(context, &making, 0, seen, &swept, true) && clean;
    uint32_t rows = 0;
    uint32_t missed = 0;
    for (uint32_t index = 0; index < OPCODES; index++)
    {
        const bytecode::opcode_info_t &info = bytecode::opcode_info(static_cast<bytecode::opcode_t>(index));
        if ((info.traps & bytecode::TRAP_OUT_OF_MEMORY) == 0)
        {
            continue;
        }
        rows++;
        if (!seen[index])
        {
            missed++;
            printf("an allocating row never refused at its row: %.*s\n", static_cast<int>(info.name.length), info.name.data);
        }
    }
    PYCO_SCRIPT_CHECK(context, clean);
    PYCO_SCRIPT_CHECK(context, missed == 0);
    printf("the allocating rows' refusal sweep: %llu allocations refused in turn, %u of the table's %u allocating rows refused at their row\n", static_cast<unsigned long long>(swept), rows - missed, rows);
    bytecode::destroy(&valued);
    bytecode::destroy(&sorted);
    bytecode::destroy(&interfaced);
    bytecode::destroy(&making);
    bytecode::destroy(&shared);
    bytecode::destroy(&program);
    destroy(&built);
}

void debug_builds_poison_a_new_frame(test::context_t *context)
{
    // R3: no register of a new frame past its arguments is zeroed, and a build with asserts fills them with
    // vm::POISON, which the trap two calls down leaves standing in `inner`'s r2, never written; a release build
    // writes nothing there.
    bytecode::verified_program_t program = {};
    PYCO_SCRIPT_REQUIRE(context, _built(context, true, &program));
    vm::context_t machine = {};
    PYCO_SCRIPT_REQUIRE(context, vm::create({.allocator = context->allocator, .recursion_limit = 0, .step_budget = 0, .register_capacity = 0, .relocate_at_every_call = false}, &machine));
    machine.registers[2] = 0;
    const uint64_t five[] = {5};
    uint64_t result = 0;
    PYCO_SCRIPT_REQUIRE(context, vm::run(&machine, &program, OUTER_FUNCTION, {five, 1}, &result) == vm::ran_t::trapped && machine.frame_count == 3 && machine.frames[2].base == 0);
    PYCO_SCRIPT_CHECK(context, machine.registers[0] == 5 && machine.registers[1] == 0);
    PYCO_SCRIPT_CHECK(context, machine.registers[2] == (PYCO_SCRIPT_ASSERTS != 0 ? vm::POISON : 0));
    vm::destroy(&machine);
    bytecode::destroy(&program);
}

// ---- the control rows' cost of a step (`--step-costs`, row_tests.cpp) ----------------------------------------------

// The widest window: 255 parameters in, the same 255 back as results, its frame exactly those registers (the
// verifier's frame_exact), so an entry into it and its return each move the most values a call can move; and the `trap`
// row alone. wide's frame, 256 registers, is the widest a call pushes.
static type_t _wide_types[bytecode::PARAMETERS_MAXIMUM];
static const instruction_t WIDEST[] = {_op(opcode_t::return_values, 0, 255, 0)};
static const instruction_t TRAPPING[] = {_op(opcode_t::trap, static_cast<uint8_t>(bytecode::trap_t::assertion_failed), 0, 0)};

// Each engine's processor time a step for `function` of `program` on `arguments`, under the block target's limits
// (tests/spec/bytecode_fuzz.cpp's _run_accepted: recursion 16, 2,000 steps), over repeated runs.
static void _cost(test::context_t *context, vm::context_t *machine, const bytecode::verified_program_t *program, uint32_t function, core::view_t<const uint64_t> arguments, const char *what, step_costs_t *costs)
{
    const evaluator::limits_t limits = {.recursion_limit = 16, .step_budget = 2000};
    constexpr uint32_t RUNS = 50;
    uint64_t results[bytecode::RESULTS_MAXIMUM] = {};
    evaluator::outcome_t first = {.allocator = context->allocator};
    PYCO_SCRIPT_UNUSED(evaluator::run(bytecode::program(program), function, arguments, limits, &first, evaluator::mode_t::trusting));
    uint64_t evaluator_steps = first.steps > 0 ? first.steps : 1;
    evaluator::destroy(&first);
    PYCO_SCRIPT_UNUSED(vm::run(machine, program, function, arguments, results));
    uint64_t vm_steps = machine->steps > 0 ? machine->steps : 1;
    test::thread_clock_t clock = test::this_thread_clock();
    uint64_t started = test::thread_nanoseconds(clock);
    for (uint32_t run = 0; run < RUNS; run++)
    {
        evaluator::outcome_t outcome = {.allocator = context->allocator};
        PYCO_SCRIPT_UNUSED(evaluator::run(bytecode::program(program), function, arguments, limits, &outcome, evaluator::mode_t::trusting));
        evaluator::destroy(&outcome);
    }
    uint64_t evaluated = test::thread_nanoseconds(clock);
    for (uint32_t run = 0; run < RUNS; run++)
    {
        PYCO_SCRIPT_UNUSED(vm::run(machine, program, function, arguments, results));
    }
    uint64_t ended = test::thread_nanoseconds(clock);
    test::release_thread_clock(clock);
    keep_step_cost(&costs->evaluator, static_cast<double>(evaluated - started) / (RUNS * evaluator_steps), what);
    keep_step_cost(&costs->vm, static_cast<double>(ended - evaluated) / (RUNS * vm_steps), what);
    printf("pyco-script-vm-tests: step costs, %s: %llu steps evaluated, %llu on the VM\n", what, static_cast<unsigned long long>(evaluator_steps), static_cast<unsigned long long>(vm_steps));
}

void calls_and_steps_cost(test::context_t *context, step_costs_t *costs)
{
    // The control rows per step: jump and the short branches in count's and wide's recursion (wide's frame the
    // widest, 256 registers), call and return in outer's, middle's and calls', step in spin's and calls' loops, the
    // table's jump in the three tables, a trap ending a run in inner's division by zero, and windows below a call in
    // caller's, swap's and swaps'; then the widest window, 255 values each way, and the `trap` row alone.
    bytecode::verified_program_t program = {};
    PYCO_SCRIPT_REQUIRE(context, _built(context, false, &program));
    vm::context_t machine = {};
    PYCO_SCRIPT_REQUIRE(context, vm::create({.allocator = context->allocator, .recursion_limit = 16, .step_budget = 2000, .register_capacity = 0, .relocate_at_every_call = false}, &machine));
    const uint64_t twelve[] = {12};
    const uint64_t seven[] = {7};
    const uint64_t many[] = {5000};
    const uint64_t pair[] = {7, 2};
    const uint64_t selector[] = {1};
    const uint64_t signed_selector[] = {0};
    const uint64_t unsigned_selector[] = {UNSIGNED_TABLE_LOW};
    struct
    {
        uint32_t function;
        core::view_t<const uint64_t> arguments;
    } const runs[] = {{COUNT_FUNCTION, {twelve, 1}}, {SPIN_FUNCTION, {many, 1}}, {OUTER_FUNCTION, {seven, 1}}, {INNER_FUNCTION, {seven, 1}}, {CALLER_FUNCTION, {seven, 1}}, {SWAP_FUNCTION, {pair, 2}}, {CALLS_FUNCTION, {many, 1}}, {WIDE_FUNCTION, {twelve, 1}}, {TABLE_FUNCTION, {selector, 1}}, {SWAPS_FUNCTION, {pair, 2}}, {SIGNED_TABLE_FUNCTION, {signed_selector, 1}}, {UNSIGNED_TABLE_FUNCTION, {unsigned_selector, 1}}};
    for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(runs); index++)
    {
        _cost(context, &machine, &program, runs[index].function, runs[index].arguments, FUNCTIONS[runs[index].function].name, costs);
    }
    bytecode::destroy(&program);
    for (uint32_t index = 0; index < bytecode::PARAMETERS_MAXIMUM; index++)
    {
        _wide_types[index] = type_t::int32;
    }
    const hand_function_t wide[] = {{.name = "the widest window", .parameters = {_wide_types, bytecode::PARAMETERS_MAXIMUM}, .results = {_wide_types, bytecode::RESULTS_MAXIMUM}, .write_back_count = 0, .frame_size = bytecode::PARAMETERS_MAXIMUM, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {WIDEST, 1}, .name_range = {}},
                                    {.name = "the trap row", .parameters = {}, .results = {}, .write_back_count = 0, .frame_size = 0, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {TRAPPING, 1}, .name_range = {}}};
    uint64_t arguments[bytecode::PARAMETERS_MAXIMUM] = {};
    for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(wide); index++)
    {
        bytecode::verified_program_t built = {};
        bool verified = verify_hand(context->allocator, &wide[index], 1, false, &built);
        PYCO_SCRIPT_CHECK(context, verified);
        if (verified)
        {
            _cost(context, &machine, &built, 0, {arguments, wide[index].parameters.count}, wide[index].name, costs);
            bytecode::destroy(&built);
        }
    }
    vm::destroy(&machine);
}
