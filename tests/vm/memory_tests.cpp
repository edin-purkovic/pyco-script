// tests/vm/memory_tests.cpp - the frames' memory (plans/005-data 01 R4, R17): the bytecode suite's struct program run
// on the VM as the trusting evaluator runs it, with and without debug info, as a host runs it and with the stacks moved
// and every frame's memory a chunk of its own at every call, and its results the program's own.

#include "cases.h"

#include <stdio.h>
#include <string.h>
#include <time.h>

using namespace pyco_script;

void struct_programs_run_as_the_evaluator_runs_them(test::context_t *context)
{
    const evaluator::limits_t limits = {.recursion_limit = 64, .step_budget = 1000};
    for (uint32_t debug = 0; debug < 2; debug++)
    {
        bytecode::verified_program_t program = {};
        PYCO_SCRIPT_REQUIRE(context, verify_hand(context->allocator, STRUCT_FUNCTIONS, 2, debug == 1, &program, &STRUCT_MEMORY));
        PYCO_SCRIPT_CHECK(context, vm_runs_alike(context, &program, 1, {}, limits, debug == 1 ? "the struct program with debug info" : "the struct program"));
        // What it computes, the evaluator's and the VM's alike: s3 == s0 after the call, and q.x = p.y = 2.
        evaluator::outcome_t outcome = {.allocator = context->allocator};
        evaluator::ran_t ran = evaluator::run(bytecode::program(&program), 1, {}, limits, &outcome, evaluator::mode_t::trusting);
        bool returned = ran == evaluator::ran_t::ran && outcome.trap == bytecode::trap_t::none && outcome.results.count == 2 && outcome.results.data[0] == 1 && outcome.results.data[1] == 2;
        if (!returned)
        {
            printf("the struct program: ran %u, trap %u, %u results, broken %u\n", static_cast<uint32_t>(ran), static_cast<uint32_t>(outcome.trap), outcome.results.count, static_cast<uint32_t>(outcome.broken));
        }
        PYCO_SCRIPT_CHECK(context, returned);
        evaluator::destroy(&outcome);
        bytecode::destroy(&program);
    }
}

void function_programs_run_as_the_evaluator_runs_them(test::context_t *context)
{
    // plans/006-abstraction 01 R1, R5: a module function's value made and called by its own frame, an inline function's
    // value with captures passed to a function that calls it through its parameter, and a value with captures made
    // again and called at every turn of a loop (AQ381), (40, 22, 9) on the VM, its stacks moved at every call among its
    // runs (AQ379: the captures' address written past every hold), and on the evaluator alike.
    const evaluator::limits_t limits = {.recursion_limit = 64, .step_budget = 1000};
    for (uint32_t debug = 0; debug < 2; debug++)
    {
        bytecode::verified_program_t program = {};
        PYCO_SCRIPT_REQUIRE(context, verify_hand(context->allocator, FUNCTION_FUNCTIONS, 4, debug == 1, &program, &FUNCTION_MEMORY));
        PYCO_SCRIPT_CHECK(context, vm_runs_alike(context, &program, 0, {}, limits, debug == 1 ? "the function value program with debug info" : "the function value program"));
        // At a depth of 1 the first call through a value traps `stack_overflow`, and a budget of 4 steps runs out in
        // the loop's calls, each counted before the call is made, alike on both.
        PYCO_SCRIPT_CHECK(context, vm_runs_alike(context, &program, 0, {}, {.recursion_limit = 1, .step_budget = 1000}, "the function value program at a depth of 1"));
        PYCO_SCRIPT_CHECK(context, vm_runs_alike(context, &program, 0, {}, {.recursion_limit = 64, .step_budget = 4}, "the function value program at 4 steps"));
        evaluator::outcome_t deep = {.allocator = context->allocator};
        PYCO_SCRIPT_CHECK(context, evaluator::run(bytecode::program(&program), 0, {}, {.recursion_limit = 1, .step_budget = 1000}, &deep, evaluator::mode_t::checking) == evaluator::ran_t::ran && deep.trap == bytecode::trap_t::stack_overflow);
        evaluator::destroy(&deep);
        evaluator::outcome_t outcome = {.allocator = context->allocator};
        evaluator::ran_t ran = evaluator::run(bytecode::program(&program), 0, {}, limits, &outcome, evaluator::mode_t::checking);
        const uint64_t expected[] = {40, 22, 9};
        bool returned = ran == evaluator::ran_t::ran && outcome.trap == bytecode::trap_t::none && outcome.results.count == 3;
        for (uint32_t index = 0; index < 3 && returned; index++)
        {
            returned = outcome.results.data[index] == expected[index];
        }
        if (!returned)
        {
            printf("the function value program: ran %u, trap %u, %u results, broken %u\n", static_cast<uint32_t>(ran), static_cast<uint32_t>(outcome.trap), outcome.results.count, static_cast<uint32_t>(outcome.broken));
        }
        PYCO_SCRIPT_CHECK(context, returned);
        evaluator::destroy(&outcome);
        bytecode::destroy(&program);
    }
}

void interface_programs_run_as_the_evaluator_runs_them(test::context_t *context)
{
    // plans/006-abstraction 02 R1 to R6: a point made into an interface value, copied, grown through a `mutable`
    // member (its block copied first, the copy kept), both summed (17 and 7), and a scalar made over the copy (its old
    // block released) and summed (5): 29 on the VM, with debug info and without, and on the evaluator alike; nothing
    // leaked (vm_runs_alike's count of live allocations). At a depth of 1 the first member call traps `stack_overflow`.
    // A member called on a zero slot traps `empty_interface` on both (R4).
    const evaluator::limits_t limits = {.recursion_limit = 64, .step_budget = 1000};
    for (uint32_t debug = 0; debug < 2; debug++)
    {
        bytecode::verified_program_t program = {};
        PYCO_SCRIPT_REQUIRE(context, verify_hand(context->allocator, INTERFACE_FUNCTIONS, 5, debug == 1, &program, &INTERFACE_MEMORY));
        PYCO_SCRIPT_CHECK(context, vm_runs_alike(context, &program, 0, {}, limits, debug == 1 ? "the interface value program with debug info" : "the interface value program"));
        PYCO_SCRIPT_CHECK(context, vm_runs_alike(context, &program, 0, {}, {.recursion_limit = 1, .step_budget = 1000}, "the interface value program at a depth of 1"));
        evaluator::outcome_t outcome = {.allocator = context->allocator};
        evaluator::ran_t ran = evaluator::run(bytecode::program(&program), 0, {}, limits, &outcome, evaluator::mode_t::checking);
        bool returned = ran == evaluator::ran_t::ran && outcome.trap == bytecode::trap_t::none && outcome.results.count == 1 && outcome.results.data[0] == 29;
        if (!returned)
        {
            printf("the interface value program: ran %u, trap %u, %u results, broken %u at function %u, offset %u\n", static_cast<uint32_t>(ran), static_cast<uint32_t>(outcome.trap), outcome.results.count,
                   static_cast<uint32_t>(outcome.broken), outcome.function, outcome.offset);
        }
        PYCO_SCRIPT_CHECK(context, returned);
        evaluator::destroy(&outcome);
        bytecode::destroy(&program);
    }
    // main made a zero slot's sum: s1 never made, its member called.
    const bytecode::instruction_t empty[] = {{.opcode = bytecode::opcode_t::address_of, .a = 2, .b = 0, .c = 0, .d = 0, .word = 8},
                                             {.opcode = bytecode::opcode_t::member_call, .a = 3, .b = 1, .c = 1, .d = 2, .word = 0u << 16 | 0u << 8},
                                             {.opcode = bytecode::opcode_t::return_values, .a = 3, .b = 1, .c = 0, .d = 0, .word = 0}};
    hand_function_t functions[5] = {INTERFACE_FUNCTIONS[0], INTERFACE_FUNCTIONS[1], INTERFACE_FUNCTIONS[2], INTERFACE_FUNCTIONS[3], INTERFACE_FUNCTIONS[4]};
    functions[0].code = {empty, 3};
    functions[0].frame_size = 4; // its frame exact: the window's r3 its last register
    bytecode::verified_program_t program = {};
    PYCO_SCRIPT_REQUIRE(context, verify_hand(context->allocator, functions, 5, false, &program, &INTERFACE_MEMORY));
    PYCO_SCRIPT_CHECK(context, vm_runs_alike(context, &program, 0, {}, limits, "a zero slot's member called"));
    evaluator::outcome_t outcome = {.allocator = context->allocator};
    PYCO_SCRIPT_CHECK(context, evaluator::run(bytecode::program(&program), 0, {}, limits, &outcome, evaluator::mode_t::checking) == evaluator::ran_t::ran && outcome.trap == bytecode::trap_t::empty_interface);
    evaluator::destroy(&outcome);
    bytecode::destroy(&program);
}

// A box `{ shape }` held by an interface value (plans/006-abstraction 02 R7): records 0 point, 1 the interface, 2 a
// wrapper, as programs.cpp's INTERFACE program has them, and 3 the box, its one field the interface; table 0 the
// point's (sum, grow), table 1 the box's (sum_box, grow_box), whose members call the inner value's. main's slots: s0
// the point at 0, s1 an interface value at 8, s2 the box at 24, s3 an interface value at 40, s1 to s3 its counted run.
namespace
{
    using bytecode::instruction_t;
    using bytecode::opcode_t;
    using bytecode::slot_kind_t;
    using bytecode::type_t;

    constexpr uint8_t BOX_INT32 = static_cast<uint8_t>(type_t::int32);
    const uint32_t BOX_POINT_FIELDS[] = {static_cast<uint32_t>(type_t::int32), static_cast<uint32_t>(type_t::int32)};
    const uint32_t BOX_MEMBERS[] = {0, 1 | bytecode::MEMBER_MUTABLE};
    const uint32_t BOX_WRAPPER_FIELDS[] = {static_cast<uint32_t>(type_t::int32)};
    const uint32_t BOX_FIELDS[] = {bytecode::RECORD_BASE + 1};
    const hand_record_t BOX_RECORDS[] = {{{BOX_POINT_FIELDS, 2}}, {{BOX_MEMBERS, 2}, bytecode::record_kind_t::interface, 0}, {{BOX_WRAPPER_FIELDS, 1}}, {{BOX_FIELDS, 1}}};
    const type_t BOX_ONE_INT[] = {type_t::int32};
    const type_t BOX_ONE_ADDRESS[] = {type_t::address};
    const type_t BOX_ADDRESS_AND_INT[] = {type_t::address, type_t::int32};
    const bytecode::parameter_mode_t BOX_VALUE[] = {bytecode::parameter_mode_t::value};
    const bytecode::parameter_mode_t BOX_READ[] = {bytecode::parameter_mode_t::reference};
    const bytecode::parameter_mode_t BOX_MUTABLE_AND_VALUE[] = {bytecode::parameter_mode_t::mutable_reference, bytecode::parameter_mode_t::value};
    const bytecode::signature_t BOX_SIGNATURES[] = {{.parameters = {}, .modes = {}, .results = {BOX_ONE_INT, 1}, .write_back_count = 0, .slots = {}},
                                                    {.parameters = {BOX_ONE_INT, 1}, .modes = {BOX_VALUE, 1}, .results = {}, .write_back_count = 0, .slots = {}}};
    const uint32_t BOX_POINT_TABLE[] = {1, 2};
    const uint32_t BOX_BOX_TABLE[] = {3, 4};
    const hand_method_table_t BOX_TABLES[] = {{.record = 1, .held = bytecode::RECORD_BASE + 0, .functions = {BOX_POINT_TABLE, 2}}, {.record = 1, .held = bytecode::RECORD_BASE + 3, .functions = {BOX_BOX_TABLE, 2}}};
    const hand_memory_t BOX_MEMORY = {.records = {BOX_RECORDS, 4}, .constants = {}, .strings = {}, .text_forms = {}, .text_formats = {}, .arrays = {}, .maps = {}, .signatures = {BOX_SIGNATURES, 2}, .method_tables = {BOX_TABLES, 2}};

    constexpr instruction_t _box(opcode_t opcode, uint8_t a, uint8_t b, uint8_t c, uint8_t d, uint32_t word)
    {
        return {.opcode = opcode, .a = a, .b = b, .c = c, .d = d, .word = word};
    }

    // sum_box(&box): the inner value's sum; grow_box(&mutable box, int32): the inner value grown.
    const bytecode::slot_t BOX_RECEIVER[] = {{slot_kind_t::parameter, 3, 0}};
    const instruction_t SUM_BOX[] = {_box(opcode_t::address_field, 1, 0, 0, 0, 0), _box(opcode_t::member_call, 2, 1, 1, 1, 0u << 16 | 0u << 8), _box(opcode_t::return_values, 2, 1, 0, 0, 0)};
    const instruction_t GROW_BOX[] = {_box(opcode_t::address_field, 2, 0, 0, 0, 0), _box(opcode_t::move, 4, 1, 0, 0, 0), _box(opcode_t::member_call_mutable, 3, 2, 0, 2, 1u << 16 | 1u << 8),
                                      _box(opcode_t::return_values, 0, 0, 0, 0, 0)};
    // main: s0 = (3, 4); s1 = s0 as table 0; s2 zeroed and its field given s1, the block shared; s3 = s2 as table 1,
    // the box copied into its block and the inner block retained; s3.sum() = 7; then s3 = s0 as table 0, the make's
    // release of the box's block, its last count, walking the box (`_release_interface`); and s4 = s2 as table 1, left
    // for the frame's end to release.
    const bytecode::slot_t BOX_MAIN_SLOTS[] = {{slot_kind_t::memory, 0, 0}, {slot_kind_t::memory, 1, 8}, {slot_kind_t::memory, 3, 24}, {slot_kind_t::memory, 1, 40},
                                               {slot_kind_t::memory, 1, 56}};
    const instruction_t BOX_MAIN[] = {
        _box(opcode_t::address_of, 0, 0, 0, 0, 0),         _box(opcode_t::zero, 0, 0, 0, 0, 0 << 8),          _box(opcode_t::load_immediate, 1, BOX_INT32, 0, 0, 3),
        _box(opcode_t::store_through, 1, 0, BOX_INT32, 0, 0), _box(opcode_t::load_immediate, 1, BOX_INT32, 0, 0, 4), _box(opcode_t::store_through, 1, 0, BOX_INT32, 0, 4),
        _box(opcode_t::address_of, 2, 0, 0, 0, 8),         _box(opcode_t::interface_make, 2, 0, 0, 0, 0),     _box(opcode_t::address_of, 3, 0, 0, 0, 24),
        _box(opcode_t::zero, 3, 0, 0, 0, 3 << 8),          _box(opcode_t::address_field, 4, 3, 0, 0, 0),      _box(opcode_t::copy, 4, 2, 0, 0, 1 << 8),
        _box(opcode_t::address_of, 5, 0, 0, 0, 40),        _box(opcode_t::interface_make, 5, 3, 0, 0, 1),     _box(opcode_t::member_call, 6, 1, 1, 5, 0u << 16 | 0u << 8),
        _box(opcode_t::interface_make, 5, 0, 0, 0, 0),     _box(opcode_t::address_of, 5, 0, 0, 0, 56),        _box(opcode_t::interface_make, 5, 3, 0, 0, 1),
        _box(opcode_t::return_values, 6, 1, 0, 0, 0)};
} // namespace

void a_released_block_releases_what_it_holds(test::context_t *context)
{
    // plans/006-abstraction 02 R7: s3's block holds the box, whose field holds s1's block. A make over s3 releases that
    // block, the last count of the box it holds, so the release walks the box and releases its inner block's count; at
    // the frame's end s1 to s4 are released, the inner block reaching 0 only if that walk ran. s4's block holds a box
    // too, its last count released at the frame's end by the record's walk (`_count_record`), which walks the box the
    // same way. A block whose release did not walk what it holds, by either, leaves the inner block live, which the
    // leak check of vm_runs_alike sees. 7 on the VM and on the evaluator alike.
    const hand_function_t functions[] = {
        {.name = "main", .parameters = {}, .results = {BOX_ONE_INT, 1}, .write_back_count = 0, .frame_size = 7, .constants = {}, .table = {}, .table_low = 0, .table_default = 0,
         .code = {BOX_MAIN, PYCO_SCRIPT_COUNT_OF(BOX_MAIN)}, .name_range = {}, .modes = {}, .slots = {BOX_MAIN_SLOTS, 5}, .memory_size = 72, .counted_first = 1, .counted_count = 4},
        INTERFACE_FUNCTIONS[1],
        INTERFACE_FUNCTIONS[2],
        {.name = "sum_box", .parameters = {BOX_ONE_ADDRESS, 1}, .results = {BOX_ONE_INT, 1}, .write_back_count = 0, .frame_size = 3, .constants = {}, .table = {}, .table_low = 0, .table_default = 0,
         .code = {SUM_BOX, 3}, .name_range = {}, .modes = {BOX_READ, 1}, .slots = {BOX_RECEIVER, 1}, .memory_size = 0, .counted_first = 0, .counted_count = 0},
        {.name = "grow_box", .parameters = {BOX_ADDRESS_AND_INT, 2}, .results = {}, .write_back_count = 0, .frame_size = 5, .constants = {}, .table = {}, .table_low = 0, .table_default = 0,
         .code = {GROW_BOX, 4}, .name_range = {}, .modes = {BOX_MUTABLE_AND_VALUE, 2}, .slots = {BOX_RECEIVER, 1}, .memory_size = 0, .counted_first = 0, .counted_count = 0},
    };
    const evaluator::limits_t limits = {.recursion_limit = 64, .step_budget = 1000};
    bytecode::verified_program_t program = {};
    PYCO_SCRIPT_REQUIRE(context, verify_hand(context->allocator, functions, PYCO_SCRIPT_COUNT_OF(functions), false, &program, &BOX_MEMORY));
    PYCO_SCRIPT_CHECK(context, vm_runs_alike(context, &program, 0, {}, limits, "a box held by an interface value"));
    evaluator::outcome_t outcome = {.allocator = context->allocator};
    bool returned = evaluator::run(bytecode::program(&program), 0, {}, limits, &outcome, evaluator::mode_t::checking) == evaluator::ran_t::ran && outcome.trap == bytecode::trap_t::none &&
                    outcome.results.count == 1 && outcome.results.data[0] == 7;
    if (!returned)
    {
        printf("a box held by an interface value: trap %u, %u results, broken %u at function %u, offset %u\n", static_cast<uint32_t>(outcome.trap), outcome.results.count,
               static_cast<uint32_t>(outcome.broken), outcome.function, outcome.offset);
    }
    PYCO_SCRIPT_CHECK(context, returned);
    evaluator::destroy(&outcome);
    bytecode::destroy(&program);
}

void a_count_stops_far_under_its_mark(test::context_t *context)
{
    // plans/008-speed 02, AQ817: the top bit of a block's count is a mark of its own, so a count is neither lowered
    // from 2^29 holders on nor raised from 2^30 on, and never comes to carry the mark by itself. Each count set by
    // hand, marked and not: what one holder more makes of it, and then what two fewer do.
    struct row_t
    {
        uint32_t count;
        uint32_t raised;
        uint32_t lowered;
    };
    constexpr uint32_t KEPT = 1u << 29;
    constexpr uint32_t MOST = 1u << 30;
    constexpr uint32_t MARK = 1u << 31;
    static const row_t ROWS[] = {
        {3, 4, 2}, {KEPT - 2, KEPT - 1, KEPT - 3}, {KEPT - 1, KEPT, KEPT}, {KEPT, KEPT + 1, KEPT + 1}, {MOST - 1, MOST, MOST}, {MOST, MOST, MOST}, {MOST + 1, MOST + 1, MOST + 1},
    };
    built_program_t built = {};
    bytecode::verified_program_t program = {};
    PYCO_SCRIPT_REQUIRE(context, generate_text(context, "start :: function(&mutable s []int) {\n    s = []int{}\n    s.push(3)\n}\n\nmain :: function() int {\n    s := [1]\n    start(&mutable s)\n    return s.length()\n}\n", true, false, &built, &program));
    uint32_t record = 0;
    while (record < bytecode::record_count(bytecode::program(&program)) && bytecode::record(bytecode::program(&program), record).kind != bytecode::record_kind_t::array)
    {
        record++;
    }
    core::tracking_allocator_t tracking = {.parent = context->allocator};
    vm::context_t machine = {};
    PYCO_SCRIPT_REQUIRE(context, record < bytecode::record_count(bytecode::program(&program)) && vm::create({.allocator = core::allocator_of(&tracking), .recursion_limit = 0, .step_budget = 0, .register_capacity = 0, .relocate_at_every_call = false}, &machine));
    uint64_t slot = 0;
    uint8_t *at = reinterpret_cast<uint8_t *>(&slot);
    const uint64_t arguments[] = {reinterpret_cast<uintptr_t>(at)};
    uint64_t gave = 0;
    PYCO_SCRIPT_REQUIRE(context, vm::run(&machine, &program, function_named(&program, "start"), {arguments, 1}, &gave) == vm::ran_t::returned && slot != 0);
    const uint64_t word = slot; // which a release takes out of its slot
    uint32_t *count = &reinterpret_cast<bytecode::array_header_t *>(static_cast<uintptr_t>(word))->count;
    PYCO_SCRIPT_CHECK_EQUAL(context, *count, 1);
    for (const row_t &row : ROWS)
    {
        for (uint32_t marked = 0; marked < 2; marked++)
        {
            const uint32_t mark = marked == 0 ? 0 : MARK;
            *count = row.count | mark;
            vm::retain_value(&program, record, at);
            PYCO_SCRIPT_CHECK_EQUAL(context, *count, row.raised | mark);
            for (uint32_t fewer = 0; fewer < 2; fewer++)
            {
                vm::release_value(&machine, &program, record, at);
                slot = word;
            }
            PYCO_SCRIPT_CHECK_EQUAL(context, *count, row.lowered | mark);
        }
    }
    *count = bytecode::ARRAY_PROGRAMS;
    vm::retain_value(&program, record, at);
    vm::release_value(&machine, &program, record, at);
    slot = word;
    PYCO_SCRIPT_CHECK_EQUAL(context, *count, bytecode::ARRAY_PROGRAMS);
    *count = MARK | 1;
    vm::release_value(&machine, &program, record, at);
    vm::destroy(&machine);
    PYCO_SCRIPT_CHECK_EQUAL(context, core::live_count(&tracking), 0);
    core::destroy(&tracking);
    bytecode::destroy(&program);
    destroy(&built);
}

void sort_by_programs_run_as_the_evaluator_runs_them(test::context_t *context)
{
    // plans/006-abstraction 01 R13: a dynamic and a fixed array each sorted by a keys' array by core's one routine,
    // (20, 10, 20) on the VM and on the evaluator alike.
    const evaluator::limits_t limits = {.recursion_limit = 64, .step_budget = 1000};
    bytecode::verified_program_t program = {};
    PYCO_SCRIPT_REQUIRE(context, verify_hand(context->allocator, SORT_BY_FUNCTIONS, 1, false, &program, &SORT_BY_MEMORY));
    PYCO_SCRIPT_CHECK(context, vm_runs_alike(context, &program, 0, {}, limits, "the sort_by program"));
    evaluator::outcome_t outcome = {.allocator = context->allocator};
    evaluator::ran_t ran = evaluator::run(bytecode::program(&program), 0, {}, limits, &outcome, evaluator::mode_t::checking);
    bool returned = ran == evaluator::ran_t::ran && outcome.trap == bytecode::trap_t::none && outcome.results.count == 3 && outcome.results.data[0] == 20 && outcome.results.data[1] == 10 &&
                    outcome.results.data[2] == 20;
    if (!returned)
    {
        printf("the sort_by program: ran %u, trap %u, %u results, broken %u\n", static_cast<uint32_t>(ran), static_cast<uint32_t>(outcome.trap), outcome.results.count, static_cast<uint32_t>(outcome.broken));
    }
    PYCO_SCRIPT_CHECK(context, returned);
    evaluator::destroy(&outcome);
    bytecode::destroy(&program);
}

void a_round_over_an_array_begins_at_any_counter(test::context_t *context)
{
    // plans/008-speed 04 E: a round over [10, 20, 30], and over an array of none, whose first is at any counter: one
    // more is an element's index, or below 0, which is under the length and no element's, so the load after the step
    // traps; or past the last, the largest int's among them, whose one more is wrapped. Under each budget too: a step
    // refused is refused at its own row.
    struct row_t
    {
        int32_t start;
        bool traps;
        int32_t sum;
        int32_t end;
    };
    const row_t ROWS[2][9] = {
        {{INT32_MIN, true, 0, 0}, {-3, true, 0, 0}, {-2, true, 0, 0}, {-1, false, 60, 3}, {0, false, 50, 3}, {1, false, 30, 3}, {2, false, 0, 3}, {3, false, 0, 4}, {INT32_MAX, false, 0, INT32_MIN}},
        {{INT32_MIN, true, 0, 0}, {-3, true, 0, 0}, {-2, true, 0, 0}, {-1, false, 0, 0}, {0, false, 0, 1}, {1, false, 0, 2}, {2, false, 0, 3}, {3, false, 0, 4}, {INT32_MAX, false, 0, INT32_MIN}},
    };
    for (uint32_t which = 0; which < 6; which++)
    {
        const uint32_t none = which % 2;
        bytecode::instruction_t code[11] = {};
        hand_function_t function = WALKED_FUNCTIONS[which / 2];
        PYCO_SCRIPT_REQUIRE(context, function.code.count <= PYCO_SCRIPT_COUNT_OF(code));
        memcpy(code, function.code.data, function.code.count * sizeof(bytecode::instruction_t));
        code[1] = none == 1 ? bytecode::instruction_t{.opcode = bytecode::opcode_t::zero, .a = 1, .b = 0, .c = 0, .d = 0, .word = (which / 2 == 0 ? 1u : 2u) << 8} : code[1];
        function.code = {code, function.code.count};
        bytecode::verified_program_t program = {};
        PYCO_SCRIPT_REQUIRE(context, verify_hand(context->allocator, &function, 1, false, &program, &WALKED_MEMORY));
        for (const row_t &row : ROWS[none])
        {
            const uint64_t start = static_cast<uint64_t>(static_cast<int64_t>(row.start));
            for (uint32_t budget = 1; budget < 7; budget++)
            {
                PYCO_SCRIPT_CHECK(context, vm_runs_alike(context, &program, 0, {&start, 1}, {.recursion_limit = 64, .step_budget = budget}, "a round over an array"));
            }
            evaluator::outcome_t outcome = {.allocator = context->allocator};
            const evaluator::ran_t ran = evaluator::run(bytecode::program(&program), 0, {&start, 1}, {.recursion_limit = 64, .step_budget = 1000}, &outcome, evaluator::mode_t::checking);
            const bool right = ran == evaluator::ran_t::ran && (row.traps ? outcome.trap == bytecode::trap_t::index_out_of_bounds && outcome.offset == 9
                                                                          : outcome.trap == bytecode::trap_t::none && outcome.results.count == 2 && static_cast<int32_t>(outcome.results.data[0]) == row.sum && static_cast<int32_t>(outcome.results.data[1]) == row.end);
            if (!right)
            {
                printf("the round %u over an array of %u from %d: ran %u, trap %u at %u, %u results\n", which / 2, none == 1 ? 0u : 3u, row.start, static_cast<uint32_t>(ran), static_cast<uint32_t>(outcome.trap), outcome.offset, outcome.results.count);
            }
            PYCO_SCRIPT_CHECK(context, right);
            evaluator::destroy(&outcome);
        }
        bytecode::destroy(&program);
    }
}

void enum_programs_run_as_the_evaluator_runs_them(test::context_t *context)
{
    // plans/005-data 03 R9, C6: the bytecode suite's enum program, its cases made, unpacked and compared, its tags
    // loaded, a case unpacked from an enum of another, whose payload is zeros (R9's (i)), and a case made into a
    // struct's field through its reference: (1, 7, true, 0, 1), the evaluator's and the VM's alike.
    const evaluator::limits_t limits = {.recursion_limit = 64, .step_budget = 1000};
    for (uint32_t debug = 0; debug < 2; debug++)
    {
        bytecode::verified_program_t program = {};
        PYCO_SCRIPT_REQUIRE(context, verify_hand(context->allocator, ENUM_FUNCTIONS, 1, debug == 1, &program, &ENUM_MEMORY));
        PYCO_SCRIPT_CHECK(context, vm_runs_alike(context, &program, 0, {}, limits, debug == 1 ? "the enum program with debug info" : "the enum program"));
        evaluator::outcome_t outcome = {.allocator = context->allocator};
        evaluator::ran_t ran = evaluator::run(bytecode::program(&program), 0, {}, limits, &outcome, evaluator::mode_t::checking);
        const uint64_t expected[] = {1, 7, 1, 0, 1};
        bool returned = ran == evaluator::ran_t::ran && outcome.trap == bytecode::trap_t::none && outcome.results.count == 5;
        for (uint32_t index = 0; index < 5 && returned; index++)
        {
            returned = outcome.results.data[index] == expected[index];
        }
        if (!returned)
        {
            printf("the enum program: ran %u, trap %u, %u results, broken %u\n", static_cast<uint32_t>(ran), static_cast<uint32_t>(outcome.trap), outcome.results.count, static_cast<uint32_t>(outcome.broken));
        }
        PYCO_SCRIPT_CHECK(context, returned);
        evaluator::destroy(&outcome);
        bytecode::destroy(&program);
    }
}

void optional_programs_run_as_the_evaluator_runs_them(test::context_t *context)
{
    // plans/005-data 04 R5, R6: the bytecode suite's optional program, a constant copied into one, a load of its value
    // and of its presence, `some` made from a payload and into a struct's field through its reference, two compared
    // by presence and value, and a load through a read-only reference into one's value: (3, true, false, 3, 4), the
    // evaluator's and the VM's alike.
    const evaluator::limits_t limits = {.recursion_limit = 64, .step_budget = 1000};
    for (uint32_t debug = 0; debug < 2; debug++)
    {
        bytecode::verified_program_t program = {};
        PYCO_SCRIPT_REQUIRE(context, verify_hand(context->allocator, OPTIONAL_FUNCTIONS, 1, debug == 1, &program, &OPTIONAL_MEMORY));
        PYCO_SCRIPT_CHECK(context, vm_runs_alike(context, &program, 0, {}, limits, debug == 1 ? "the optional program with debug info" : "the optional program"));
        evaluator::outcome_t outcome = {.allocator = context->allocator};
        evaluator::ran_t ran = evaluator::run(bytecode::program(&program), 0, {}, limits, &outcome, evaluator::mode_t::checking);
        const uint64_t expected[] = {3, 1, 0, 3, 4};
        bool returned = ran == evaluator::ran_t::ran && outcome.trap == bytecode::trap_t::none && outcome.results.count == 5;
        for (uint32_t index = 0; index < 5 && returned; index++)
        {
            returned = outcome.results.data[index] == expected[index];
        }
        if (!returned)
        {
            printf("the optional program: ran %u, trap %u, %u results, broken %u\n", static_cast<uint32_t>(ran), static_cast<uint32_t>(outcome.trap), outcome.results.count, static_cast<uint32_t>(outcome.broken));
        }
        PYCO_SCRIPT_CHECK(context, returned);
        evaluator::destroy(&outcome);
        bytecode::destroy(&program);
    }
}

void some_from_its_own_value_keeps_it(test::context_t *context)
{
    // AQ122: `some` made into an optional from a read-only reference into its own value, which the verifier accepts and
    // codegen never makes: the payload is read before the optional is written, so (3, 4, true), the evaluator's and the
    // VM's alike.
    const evaluator::limits_t limits = {.recursion_limit = 64, .step_budget = 1000};
    bytecode::verified_program_t program = {};
    PYCO_SCRIPT_REQUIRE(context, verify_hand(context->allocator, SELF_SOME_FUNCTIONS, 1, false, &program, &OPTIONAL_MEMORY));
    PYCO_SCRIPT_CHECK(context, vm_runs_alike(context, &program, 0, {}, limits, "some from its own value"));
    evaluator::outcome_t outcome = {.allocator = context->allocator};
    evaluator::ran_t ran = evaluator::run(bytecode::program(&program), 0, {}, limits, &outcome, evaluator::mode_t::checking);
    bool returned = ran == evaluator::ran_t::ran && outcome.trap == bytecode::trap_t::none && outcome.results.count == 3 && outcome.results.data[0] == 3 && outcome.results.data[1] == 4 && outcome.results.data[2] == 1;
    if (!returned)
    {
        printf("some from its own value: ran %u, trap %u, %u results, first %llu\n", static_cast<uint32_t>(ran), static_cast<uint32_t>(outcome.trap), outcome.results.count, static_cast<unsigned long long>(outcome.results.count > 0 ? outcome.results.data[0] : 0));
    }
    PYCO_SCRIPT_CHECK(context, returned);
    evaluator::destroy(&outcome);
    bytecode::destroy(&program);
}

void string_programs_run_as_the_evaluator_runs_them(test::context_t *context)
{
    // plans/005-data 05: the bytecode suite's string program, each string row, a counted copy, constant and move, and a
    // field of a counted struct loaded: (12, 195, 233, 2, false, 0, 7), the evaluator's and the VM's alike, with and
    // without debug info, every string released by the case's end.
    const evaluator::limits_t limits = {.recursion_limit = 64, .step_budget = 1000};
    for (uint32_t debug = 0; debug < 2; debug++)
    {
        bytecode::verified_program_t program = {};
        PYCO_SCRIPT_REQUIRE(context, verify_hand(context->allocator, STRING_FUNCTIONS, 2, debug == 1, &program, &STRING_MEMORY));
        PYCO_SCRIPT_CHECK(context, vm_runs_alike(context, &program, 0, {}, limits, debug == 1 ? "the string program with debug info" : "the string program"));
        evaluator::outcome_t outcome = {.allocator = context->allocator};
        evaluator::ran_t ran = evaluator::run(bytecode::program(&program), 0, {}, limits, &outcome, evaluator::mode_t::checking);
        const uint64_t expected[] = {12, 195, 233, 2, 0, 0, 7};
        bool returned = ran == evaluator::ran_t::ran && outcome.trap == bytecode::trap_t::none && outcome.results.count == 7;
        for (uint32_t index = 0; index < 7 && returned; index++)
        {
            returned = outcome.results.data[index] == expected[index];
        }
        if (!returned)
        {
            printf("the string program: ran %u, trap %u, %u results, broken %u\n", static_cast<uint32_t>(ran), static_cast<uint32_t>(outcome.trap), outcome.results.count, static_cast<uint32_t>(outcome.broken));
        }
        PYCO_SCRIPT_CHECK(context, returned);
        evaluator::destroy(&outcome);
        bytecode::destroy(&program);
    }
}

void array_programs_run_as_the_evaluator_runs_them(test::context_t *context)
{
    // plans/005-data 06: the bytecode suite's array program, every array row, a copy on write of the program's array
    // and of a slice, a record element's copy out, in, push and pop, split, `==`, a nested constant's element and an
    // array's text form, full and empty (R12): (4, 2, 7, 7, 0, 2, false, 3, 18), the evaluator's and the VM's alike,
    // with and without debug info, every array and string released by the case's end. The fixed program (005/06-2b):
    // each fixed row, a constant index's offset, a reference into an element and a slice, run alike and returning (7,
    // 5, 7, 5, 7, 2); the counted one, a fill with a run's array, each copy retained, so a push after it copies on
    // write: (1, 2); and the methods program (005/06-2c), every method row of each element kind: (5, true, 2, 3, 7, 4,
    // 8, 0, true, 3, 0, 6, 3).
    {
        struct fixed_program_t
        {
            const hand_function_t *functions;
            const hand_memory_t *memory;
            const char *name;
            const char *with_debug;
            uint64_t expected[13];
            uint32_t count;
        };
        const fixed_program_t fixed_programs[] = {
            {FIXED_FUNCTIONS, &FIXED_MEMORY, "the fixed program", "the fixed program with debug info", {7, 5, 7, 5, 7, 2}, 6},
            {FIXED_COUNTED_FUNCTIONS, &FIXED_COUNTED_MEMORY, "the counted fixed program", "the counted fixed program with debug info", {1, 2}, 2},
            {METHOD_FUNCTIONS, &METHOD_MEMORY, "the methods program", "the methods program with debug info", {5, 1, 2, 3, 7, 4, 8, 0, 1, 3, 0, 6, 3}, 13},
            // The map program (005/07): every map row, a copy on write of the program's map built at load.
            {MAP_FUNCTIONS, &MAP_MEMORY, "the map program", "the map program with debug info", {5, 2, 1, 2, 0, 3, 7, 0}, 8},
        };
        const evaluator::limits_t fixed_limits = {.recursion_limit = 64, .step_budget = 1000};
        for (const fixed_program_t &fixed : fixed_programs)
        {
            for (uint32_t debug = 0; debug < 2; debug++)
            {
                bytecode::verified_program_t program = {};
                PYCO_SCRIPT_REQUIRE(context, verify_hand(context->allocator, fixed.functions, 1, debug == 1, &program, fixed.memory));
                PYCO_SCRIPT_CHECK(context, vm_runs_alike(context, &program, 0, {}, fixed_limits, debug == 1 ? fixed.with_debug : fixed.name));
                evaluator::outcome_t outcome = {.allocator = context->allocator};
                evaluator::ran_t ran = evaluator::run(bytecode::program(&program), 0, {}, fixed_limits, &outcome, evaluator::mode_t::checking);
                bool returned = ran == evaluator::ran_t::ran && outcome.trap == bytecode::trap_t::none && outcome.results.count == fixed.count;
                for (uint32_t index = 0; index < fixed.count && returned; index++)
                {
                    returned = outcome.results.data[index] == fixed.expected[index];
                }
                if (!returned)
                {
                    printf("%s: ran %u, trap %u, %u results, broken %u\n", fixed.name, static_cast<uint32_t>(ran), static_cast<uint32_t>(outcome.trap), outcome.results.count, static_cast<uint32_t>(outcome.broken));
                    for (uint32_t index = 0; index < outcome.results.count; index++)
                    {
                        printf("  result %u: %llu\n", index, static_cast<unsigned long long>(outcome.results.data[index]));
                    }
                }
                PYCO_SCRIPT_CHECK(context, returned);
                evaluator::destroy(&outcome);
                bytecode::destroy(&program);
            }
        }
    }
    const evaluator::limits_t limits = {.recursion_limit = 64, .step_budget = 1000};
    for (uint32_t debug = 0; debug < 2; debug++)
    {
        bytecode::verified_program_t program = {};
        PYCO_SCRIPT_REQUIRE(context, verify_hand(context->allocator, ARRAY_FUNCTIONS, 1, debug == 1, &program, &ARRAY_MEMORY));
        PYCO_SCRIPT_CHECK(context, vm_runs_alike(context, &program, 0, {}, limits, debug == 1 ? "the array program with debug info" : "the array program"));
        evaluator::outcome_t outcome = {.allocator = context->allocator};
        evaluator::ran_t ran = evaluator::run(bytecode::program(&program), 0, {}, limits, &outcome, evaluator::mode_t::checking);
        const uint64_t expected[] = {4, 2, 7, 7, 0, 2, 0, 3, 18};
        bool returned = ran == evaluator::ran_t::ran && outcome.trap == bytecode::trap_t::none && outcome.results.count == 9;
        for (uint32_t index = 0; index < 9 && returned; index++)
        {
            returned = outcome.results.data[index] == expected[index];
        }
        if (!returned)
        {
            printf("the array program: ran %u, trap %u, %u results, broken %u\n", static_cast<uint32_t>(ran), static_cast<uint32_t>(outcome.trap), outcome.results.count, static_cast<uint32_t>(outcome.broken));
            for (uint32_t index = 0; index < outcome.results.count; index++)
            {
                printf("  result %u: %llu\n", index, static_cast<unsigned long long>(outcome.results.data[index]));
            }
        }
        PYCO_SCRIPT_CHECK(context, returned);
        evaluator::destroy(&outcome);
        bytecode::destroy(&program);
    }
}

void a_bound_decides_its_trap_before_a_copy(test::context_t *context)
{
    // plans/005-data 06 R16 (the auditor's addition at 06-1's design): a store out of bounds into a shared array traps
    // with index_out_of_bounds, the evaluator's and the VM's alike, and so does the VM's run under a run allocator that
    // refuses every allocation past the push's, the copy the store would make among them: the bound is decided before
    // the array is made its own, never out_of_memory.
    const evaluator::limits_t limits = {.recursion_limit = 64, .step_budget = 1000};
    bytecode::verified_program_t program = {};
    PYCO_SCRIPT_REQUIRE(context, verify_hand(context->allocator, ARRAY_BOUNDS_FUNCTIONS, 1, false, &program, &ARRAY_MEMORY));
    PYCO_SCRIPT_CHECK(context, vm_runs_alike(context, &program, 0, {}, limits, "a shared array stored out of bounds"));
    vm::context_t machine = {};
    PYCO_SCRIPT_REQUIRE(context, vm::create({.allocator = context->allocator, .recursion_limit = limits.recursion_limit, .step_budget = limits.step_budget, .register_capacity = 0, .relocate_at_every_call = false}, &machine));
    core::tracking_allocator_t tracking = {.parent = context->allocator, .fail_at = 2};
    uint64_t result = 0;
    vm::ran_t ran = vm::run(&machine, &program, 0, {}, &result, core::allocator_of(&tracking));
    bool bounded = ran == vm::ran_t::trapped && machine.trap == bytecode::trap_t::index_out_of_bounds && core::allocation_count(&tracking) == 1 && core::live_count(&tracking) == 0;
    if (!bounded)
    {
        printf("a shared array stored out of bounds under a refusing allocator: ran %u, trap %u, %llu allocations, %u live\n", static_cast<uint32_t>(ran), static_cast<uint32_t>(machine.trap),
               static_cast<unsigned long long>(core::allocation_count(&tracking)), core::live_count(&tracking));
    }
    PYCO_SCRIPT_CHECK(context, bounded);
    tracking.fail_at = 0;
    core::destroy(&tracking);
    vm::destroy(&machine);
    bytecode::destroy(&program);
}

void a_trap_message_is_copied_out_as_the_evaluator_reads_it(test::context_t *context)
{
    // plans/005-data 05 R28: the bytecode suite's message program traps with assertion_failed and its string slot's
    // bytes as its message, the evaluator's and the VM's alike, with and without debug info; and the VM's copy is
    // its own, the string released, freed at the next run.
    const evaluator::limits_t limits = {.recursion_limit = 64, .step_budget = 1000};
    for (uint32_t debug = 0; debug < 2; debug++)
    {
        bytecode::verified_program_t program = {};
        PYCO_SCRIPT_REQUIRE(context, verify_hand(context->allocator, MESSAGE_FUNCTIONS, 1, debug == 1, &program, &TEXT_MEMORY));
        PYCO_SCRIPT_CHECK(context, vm_runs_alike(context, &program, 0, {}, limits, debug == 1 ? "the message program with debug info" : "the message program"));
        vm::context_t machine = {};
        PYCO_SCRIPT_REQUIRE(context, vm::create({.allocator = context->allocator, .recursion_limit = 0, .step_budget = 0, .register_capacity = 0, .relocate_at_every_call = false}, &machine));
        size_t length = strlen(MESSAGE_EXPECTED);
        bool trapped = vm::run(&machine, &program, 0, {}, nullptr) == vm::ran_t::trapped && machine.trap == bytecode::trap_t::assertion_failed;
        bool copied = trapped && machine.has_message && !machine.message_lost && machine.message_word == 0 && machine.message_length == length && memcmp(machine.message, MESSAGE_EXPECTED, length) == 0;
        PYCO_SCRIPT_CHECK(context, copied);
        vm::destroy(&machine);
        bytecode::destroy(&program);
    }
}

void text_forms_write_as_the_evaluator_writes_them(test::context_t *context)
{
    // plans/005-data 05 R25, R27: the bytecode suite's text program, each kind of form written by `string_call` by its
    // format, a struct's string quoted and escaped, a specifier's padding, a payload-less enum's case and a distinct
    // type's name: (true, the expected text's length), and 10's methods (005/05-2): (false, true, true, 0, 1, 4), the
    // evaluator's and the VM's alike, with and without debug info.
    const evaluator::limits_t limits = {.recursion_limit = 64, .step_budget = 1000};
    const uint64_t length = strlen(TEXT_EXPECTED);
    for (uint32_t debug = 0; debug < 2; debug++)
    {
        bytecode::verified_program_t program = {};
        PYCO_SCRIPT_REQUIRE(context, verify_hand(context->allocator, TEXT_FUNCTIONS, 1, debug == 1, &program, &TEXT_MEMORY));
        PYCO_SCRIPT_CHECK(context, vm_runs_alike(context, &program, 0, {}, limits, debug == 1 ? "the text program with debug info" : "the text program"));
        evaluator::outcome_t outcome = {.allocator = context->allocator};
        evaluator::ran_t ran = evaluator::run(bytecode::program(&program), 0, {}, limits, &outcome, evaluator::mode_t::checking);
        const uint64_t expected[] = {1, length, 0, 1, 1, 0, 1, 4};
        bool returned = ran == evaluator::ran_t::ran && outcome.trap == bytecode::trap_t::none && outcome.results.count == PYCO_SCRIPT_COUNT_OF(expected);
        for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(expected) && returned; index++)
        {
            returned = outcome.results.data[index] == expected[index];
        }
        if (!returned)
        {
            printf("the text program: ran %u, trap %u, %u results, broken %u, (%llu, %llu)\n", static_cast<uint32_t>(ran), static_cast<uint32_t>(outcome.trap), outcome.results.count, static_cast<uint32_t>(outcome.broken),
                   static_cast<unsigned long long>(outcome.results.count > 0 ? outcome.results.data[0] : 0), static_cast<unsigned long long>(outcome.results.count > 1 ? outcome.results.data[1] : 0));
        }
        PYCO_SCRIPT_CHECK(context, returned);
        evaluator::destroy(&outcome);
        // The library's writer alone, each format's text at its limit and one short of it (R26).
        const bytecode::program_t *block = bytecode::program(&program);
        PYCO_SCRIPT_CHECK(context, bytecode::text_format_count(block) == 7);
        core::string_builder_t out = {.bytes = {.allocator = context->allocator}};
        bool held = bytecode::append_text(&out, &program, 3, 255, 5) == bytecode::text_written_t::written && core::equal(core::view(&out), core::text("000ff"));
        held = held && bytecode::append_text(&out, &program, 3, 255, 9) == bytecode::text_written_t::too_long && out.bytes.count == 5;
        held = held && bytecode::append_text(&out, &program, 4, 7, 100) == bytecode::text_written_t::written && core::equal(core::view(&out), core::text("000ff7"));
        PYCO_SCRIPT_CHECK(context, held);
        core::destroy(&out);
        bytecode::destroy(&program);
    }
}

void a_hosts_types_write_and_run_as_the_evaluator_runs_them(test::context_t *context)
{
    // plans/007-boundary 01: the bytecode suite's host program, three structs of declared layouts, gaps, trailing bytes
    // and an alignment of 16 among them, a handle's text and an enum's of the host's, the evaluator's and the VM's
    // alike, with and without debug info: (true, 20).
    const evaluator::limits_t limits = {.recursion_limit = 64, .step_budget = 1000};
    for (uint32_t debug = 0; debug < 2; debug++)
    {
        bytecode::verified_program_t program = {};
        PYCO_SCRIPT_REQUIRE(context, verify_hand(context->allocator, HOST_FUNCTIONS, 1, debug == 1, &program, &HOST_MEMORY));
        PYCO_SCRIPT_CHECK(context, vm_runs_alike(context, &program, 0, {}, limits, debug == 1 ? "the host program with debug info" : "the host program"));
        evaluator::outcome_t outcome = {.allocator = context->allocator};
        evaluator::ran_t ran = evaluator::run(bytecode::program(&program), 0, {}, limits, &outcome, evaluator::mode_t::checking);
        bool returned = ran == evaluator::ran_t::ran && outcome.trap == bytecode::trap_t::none && outcome.results.count == 2 && outcome.results.data[0] == 1 && outcome.results.data[1] == 20;
        if (!returned)
        {
            printf("the host program: ran %u, trap %u, broken %u\n", static_cast<uint32_t>(ran), static_cast<uint32_t>(outcome.trap), static_cast<uint32_t>(outcome.broken));
        }
        PYCO_SCRIPT_CHECK(context, returned);
        evaluator::destroy(&outcome);
        // The library's writer alone: the particle, the holder, the level and the object, as `main` appends them.
        core::string_builder_t out = {.bytes = {.allocator = context->allocator}};
        const bytecode::memory_constant_t particle = bytecode::memory_constant(bytecode::program(&program), 1);
        const bytecode::memory_constant_t holder = bytecode::memory_constant(bytecode::program(&program), 3);
        bool written = bytecode::append_text(&out, &program, 2, 30, 100) == bytecode::text_written_t::written && core::equal(core::view(&out), core::text("test.level.high"));
        written = written && bytecode::append_text(&out, &program, 3, 5, 100) == bytecode::text_written_t::written && core::equal(core::view(&out), core::text("test.level.hightest.object(0x0000000000000005)"));
        PYCO_SCRIPT_CHECK(context, written && particle.bytes.count == 96 && holder.bytes.count == 40);
        core::destroy(&out);
        bytecode::destroy(&program);
    }
}

void a_distinct_types_form_in_a_cycle_of_forms_writes_and_is_held(test::context_t *context)
{
    // `slot :: struct { value int, next []chained }`, `chained :: distinct slot`, in forms no text type makes in this
    // order alone: 0 the int32, 1 the array, its element the later form 3 (06 R25), 2 the struct, 3 the distinct type,
    // its base form 2 (AQ625). The text of a value three deep, then of an empty array, each exact. Then a distinct
    // whose base is of another record than its array's element's, and one whose base is no earlier form: each refused.
    constexpr uint32_t CHAIN = 1;   // its element the later record, as its form's is
    constexpr uint32_t SLOTTED = 2;
    static const char DEEP[] = "[chained(slot { .value = 3, .next = [chained(slot { .value = 2, .next = [chained(slot { .value = 1, .next = []chained{} })] })] })]";
    static const char EMPTY[] = "[]chained{}";
    const uint32_t SLOTTED_FIELDS[] = {static_cast<uint32_t>(type_t::int32), bytecode::RECORD_BASE + CHAIN};
    const uint32_t CHAIN_ELEMENT[] = {static_cast<uint32_t>(type_t::int32)}; // until its later record is there
    const hand_record_t RECORDS[] = {{{}, bytecode::record_kind_t::string}, {{CHAIN_ELEMENT, 1}, bytecode::record_kind_t::array, 0, bytecode::RECORD_BASE + SLOTTED}, {{SLOTTED_FIELDS, 2}}};
    const core::string_view_t STRINGS[] = {{.data = DEEP, .length = sizeof(DEEP) - 1}, {.data = EMPTY, .length = sizeof(EMPTY) - 1}};
    const uint8_t DEEP_WORD[] = {1, 0, 0, 0, 0, 0, 0, 0};
    const uint8_t EMPTY_WORD[] = {2, 0, 0, 0, 0, 0, 0, 0};
    const hand_constant_t CONSTANTS[] = {{0, {DEEP_WORD, 8}}, {0, {EMPTY_WORD, 8}}};
    const bytecode::slot_t SLOTS[] = {{slot_kind_t::memory, 0, 0}, {slot_kind_t::memory, CHAIN, 8}, {slot_kind_t::memory, SLOTTED, 16}, {slot_kind_t::memory, 0, 32}};
    constexpr uint32_t WRITES = static_cast<uint32_t>(bytecode::built_in_t::text) | 0u << 8;
    // r0 the text, r1 the array, r2 the slot, r3 the expected text, r5 the slot's array; each round's array holds the
    // slot of the round before.
    instruction_t code[48] = {};
    uint32_t count = 0;
    for (uint32_t slot = 0; slot < 4; slot++)
    {
        code[count++] = _box(opcode_t::address_of, static_cast<uint8_t>(slot), 0, 0, 0, SLOTS[slot].place);
        code[count++] = _box(opcode_t::zero, static_cast<uint8_t>(slot), 0, 0, 0, SLOTS[slot].record << 8);
    }
    code[count++] = _box(opcode_t::address_field, 5, 2, 0, 0, 8);
    for (uint32_t depth = 1; depth <= 3; depth++)
    {
        code[count++] = _box(opcode_t::load_immediate, 4, BOX_INT32, 0, 0, depth);
        code[count++] = _box(opcode_t::store_through, 4, 2, BOX_INT32, 0, 0);
        code[count++] = _box(opcode_t::copy, 5, 1, 0, 0, CHAIN << 8);
        code[count++] = _box(opcode_t::zero, 1, 0, 0, 0, CHAIN << 8);
        code[count++] = _box(opcode_t::array_push_record, 1, 2, 0, 0, SLOTTED << 8);
    }
    for (uint32_t text = 0; text < 2; text++)
    {
        code[count++] = _box(opcode_t::string_call, 0, 1, 0, 0, WRITES);
        code[count++] = _box(opcode_t::copy_constant, 3, 0, 0, 0, text);
        code[count++] = _box(opcode_t::equal_records, static_cast<uint8_t>(6 + text), 0, 3, 0, 0);
        code[count++] = _box(opcode_t::zero, 0, 0, 0, 0, 0);
        code[count++] = _box(opcode_t::zero, 1, 0, 0, 0, CHAIN << 8);
    }
    code[count++] = _box(opcode_t::return_values, 6, 2, 0, 0, 0);
    PYCO_SCRIPT_REQUIRE(context, count <= PYCO_SCRIPT_COUNT_OF(code));
    const type_t RESULTS[] = {type_t::boolean, type_t::boolean};
    const hand_function_t FUNCTIONS[] = {{.name = "main", .parameters = {}, .results = {RESULTS, 2}, .write_back_count = 0, .frame_size = 8, .constants = {}, .table = {}, .table_low = 0, .table_default = 0,
                                          .code = {code, count}, .name_range = {}, .modes = {}, .slots = {SLOTS, 4}, .memory_size = 40, .counted_first = 0, .counted_count = 4}};
    struct base_t
    {
        const char *name;
        uint32_t base; // the distinct form's
        bool accepted;
        bytecode::rule_t rule;
    };
    const base_t BASES[] = {{"the slot's form", 2, true, bytecode::rule_t::text_form_operand},
                            {"an int32's form, of another type than the array's element", 0, false, bytecode::rule_t::text_form_child},
                            {"the array's form, of another record", 1, false, bytecode::rule_t::text_form_child},
                            {"its own form", 3, false, bytecode::rule_t::text_form_operand}};
    for (const base_t &row : BASES)
    {
        const bytecode::text_child_input_t ELEMENT[] = {{{}, 3, 0}};
        const bytecode::text_child_input_t FIELDS[] = {{core::text("value"), 0, 0}, {core::text("next"), 1, 0}};
        const hand_text_form_t FORMS[] = {{bytecode::text_kind_t::scalar, {}, static_cast<uint32_t>(type_t::int32), {}},
                                          {bytecode::text_kind_t::array, core::text("[]chained"), CHAIN, {ELEMENT, 1}},
                                          {bytecode::text_kind_t::structure, core::text("slot"), SLOTTED, {FIELDS, 2}},
                                          {bytecode::text_kind_t::distinct, core::text("chained"), row.base, {}}};
        const hand_text_format_t FORMATS[] = {{1, {}}};
        const hand_memory_t MEMORY = {{RECORDS, 3}, {CONSTANTS, 2}, {STRINGS, 2}, {FORMS, 4}, {FORMATS, 1}};
        if (!row.accepted)
        {
            bytecode::program_t block = {};
            PYCO_SCRIPT_REQUIRE(context, build_unverified(context->allocator, FUNCTIONS, 1, false, &block, &MEMORY));
            bytecode::rejection_t rejection = {};
            bool held = bytecode::verify(context->allocator, &block, &rejection) == bytecode::verified_t::rejected && rejection.rule == row.rule;
            if (!held)
            {
                core::string_view_t rule = bytecode::rule_name(rejection.rule);
                printf("a distinct type's form over %s: %.*s\n", row.name, static_cast<int>(rule.length), rule.data);
            }
            PYCO_SCRIPT_CHECK(context, held);
            bytecode::destroy(&block);
            continue;
        }
        const evaluator::limits_t limits = {.recursion_limit = 64, .step_budget = 10000};
        bytecode::verified_program_t program = {};
        PYCO_SCRIPT_REQUIRE(context, verify_hand(context->allocator, FUNCTIONS, 1, false, &program, &MEMORY));
        PYCO_SCRIPT_CHECK(context, vm_runs_alike(context, &program, 0, {}, limits, "a distinct type's form in a cycle"));
        evaluator::outcome_t outcome = {.allocator = context->allocator};
        evaluator::ran_t ran = evaluator::run(bytecode::program(&program), 0, {}, limits, &outcome, evaluator::mode_t::checking);
        bool written = ran == evaluator::ran_t::ran && outcome.trap == bytecode::trap_t::none && outcome.results.count == 2 && outcome.results.data[0] == 1 && outcome.results.data[1] == 1;
        if (!written)
        {
            printf("a distinct type's form in a cycle: ran %u, trap %u, broken %u, texts as expected %llu and %llu\n", static_cast<uint32_t>(ran), static_cast<uint32_t>(outcome.trap), static_cast<uint32_t>(outcome.broken),
                   static_cast<unsigned long long>(outcome.results.count > 0 ? outcome.results.data[0] : 0), static_cast<unsigned long long>(outcome.results.count > 1 ? outcome.results.data[1] : 0));
        }
        PYCO_SCRIPT_CHECK(context, written);
        evaluator::destroy(&outcome);
        bytecode::destroy(&program);
    }
}

void deep_records_compare_as_the_evaluator_compares_them(test::context_t *context)
{
    // R8 and R21: records nested 64 deep, the first a float32 and a float64, each other holding the one before, so no
    // level is plain and `==` walks every one to its floats. -0.0 equals 0.0 though their bytes differ, and a NaN
    // equals nothing though its bytes are the same: (true, false, true) for ==, == and != in turn.
    using bytecode::instruction_t;
    using bytecode::opcode_t;
    using bytecode::type_t;
    uint32_t nested[bytecode::RECORD_DEPTH_MAXIMUM] = {};
    hand_record_t records[bytecode::RECORD_DEPTH_MAXIMUM] = {};
    const uint32_t FLOATS[] = {static_cast<uint32_t>(type_t::float32), static_cast<uint32_t>(type_t::float64)};
    records[0] = {{FLOATS, 2}};
    for (uint32_t index = 1; index < bytecode::RECORD_DEPTH_MAXIMUM; index++)
    {
        nested[index] = bytecode::RECORD_BASE + index - 1;
        records[index] = {{nested + index, 1}};
    }
    const hand_memory_t memory = {{records, bytecode::RECORD_DEPTH_MAXIMUM}, {}};
    constexpr uint32_t DEEPEST = (bytecode::RECORD_DEPTH_MAXIMUM - 1) << 8;
    const uint64_t constants[] = {0x80000000u, 0x7FF8000000000000ull}; // -0.0 as a float32, and a NaN as a float64
    const instruction_t code[] = {
        {.opcode = opcode_t::address_of, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::zero, .a = 0, .b = 0, .c = 0, .d = 0, .word = DEEPEST},
        {.opcode = opcode_t::address_of, .a = 1, .b = 0, .c = 0, .d = 0, .word = 16},
        {.opcode = opcode_t::zero, .a = 1, .b = 0, .c = 0, .d = 0, .word = DEEPEST},
        {.opcode = opcode_t::load_constant, .a = 2, .b = static_cast<uint8_t>(type_t::float32), .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::store_frame, .a = 2, .b = static_cast<uint8_t>(type_t::float32), .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::equal_records, .a = 4, .b = 0, .c = 1, .d = 0, .word = DEEPEST},
        {.opcode = opcode_t::load_constant, .a = 3, .b = static_cast<uint8_t>(type_t::float64), .c = 0, .d = 0, .word = 1},
        {.opcode = opcode_t::store_frame, .a = 3, .b = static_cast<uint8_t>(type_t::float64), .c = 0, .d = 0, .word = 8},
        {.opcode = opcode_t::store_frame, .a = 3, .b = static_cast<uint8_t>(type_t::float64), .c = 0, .d = 0, .word = 24},
        {.opcode = opcode_t::equal_records, .a = 5, .b = 0, .c = 1, .d = 0, .word = DEEPEST},
        {.opcode = opcode_t::not_equal_records, .a = 6, .b = 0, .c = 1, .d = 0, .word = DEEPEST},
        {.opcode = opcode_t::return_values, .a = 4, .b = 3, .c = 0, .d = 0, .word = 0},
    };
    const type_t RESULTS[] = {type_t::boolean, type_t::boolean, type_t::boolean};
    const bytecode::slot_t slots[] = {{bytecode::slot_kind_t::memory, bytecode::RECORD_DEPTH_MAXIMUM - 1, 0}, {bytecode::slot_kind_t::memory, bytecode::RECORD_DEPTH_MAXIMUM - 1, 16}};
    const hand_function_t function = {.name = "deep", .parameters = {}, .results = {RESULTS, 3}, .write_back_count = 0, .frame_size = 7, .constants = {constants, 2}, .table = {}, .table_low = 0, .table_default = 0,
                                      .code = {code, PYCO_SCRIPT_COUNT_OF(code)}, .name_range = {}, .modes = {}, .slots = {slots, 2}, .memory_size = 32};
    const evaluator::limits_t limits = {.recursion_limit = 64, .step_budget = 1000};
    bytecode::verified_program_t program = {};
    PYCO_SCRIPT_REQUIRE(context, verify_hand(context->allocator, &function, 1, false, &program, &memory));
    PYCO_SCRIPT_CHECK(context, vm_runs_alike(context, &program, 0, {}, limits, "records 64 deep"));
    evaluator::outcome_t outcome = {.allocator = context->allocator};
    evaluator::ran_t ran = evaluator::run(bytecode::program(&program), 0, {}, limits, &outcome, evaluator::mode_t::checking);
    bool compared = ran == evaluator::ran_t::ran && outcome.broken == evaluator::assumption_t::none && outcome.results.count == 3 && outcome.results.data[0] == 1 && outcome.results.data[1] == 0 && outcome.results.data[2] == 1;
    if (!compared)
    {
        printf("records 64 deep: ran %u, broken %u, %u results\n", static_cast<uint32_t>(ran), static_cast<uint32_t>(outcome.broken), outcome.results.count);
    }
    PYCO_SCRIPT_CHECK(context, compared);
    evaluator::destroy(&outcome);
    bytecode::destroy(&program);
}

// The words from the instruction after `from` to `to`, back when `to` is not past it: a branch's offset.
static uint32_t _offset(const bytecode::instruction_t *code, uint32_t from, uint32_t to)
{
    int32_t words = 0;
    for (uint32_t index = from + 1; index < to; index++)
    {
        words += static_cast<int32_t>(bytecode::instruction_words(code[index].opcode));
    }
    for (uint32_t index = to; index <= from; index++)
    {
        words -= static_cast<int32_t>(bytecode::instruction_words(code[index].opcode));
    }
    return static_cast<uint32_t>(words);
}

void frames_memory_crosses_chunks_and_comes_back(test::context_t *context)
{
    // R4: `deep(n int32) int32`, whose frame holds a struct of 2,200 int32s, 8,800 bytes, writes n into its first
    // and last fields, calls deep(n - 1), then reads the first back, and `cleared()` zeroes the struct where deep(40)'s
    // frame was and reads its last field, 0: deep(40) is 820 only if 41 frames' memory, past 5 chunks of
    // 64 KiB, each frame its own, is held across every call. Then `loop()`, 1,000 calls of `holder()`, whose frame
    // holds 128 bytes, ends with the one chunk it began with: a return gives its memory back.
    using bytecode::instruction_t;
    using bytecode::opcode_t;
    using bytecode::type_t;
    constexpr uint8_t INT32_BYTE = static_cast<uint8_t>(type_t::int32);
    static uint32_t big[2200] = {};
    static uint32_t small[32] = {};
    for (uint32_t &field : big)
    {
        field = static_cast<uint32_t>(type_t::int32);
    }
    for (uint32_t &field : small)
    {
        field = static_cast<uint32_t>(type_t::int32);
    }
    const hand_record_t records[] = {{{big, 2200}}, {{small, 32}}};
    const hand_memory_t memory = {{records, 2}, {}};
    instruction_t deep[] = {
        {.opcode = opcode_t::address_of, .a = 1, .b = 0, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::zero, .a = 1, .b = 0, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::store_frame, .a = 0, .b = INT32_BYTE, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::store_frame, .a = 0, .b = INT32_BYTE, .c = 0, .d = 0, .word = 8796},
        {.opcode = opcode_t::branch_not_equal_signed_short, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::return_values, .a = 0, .b = 1, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::subtract_immediate_int32, .a = 2, .b = 0, .c = 0, .d = 0, .word = 1},
        {.opcode = opcode_t::call, .a = 2, .b = 1, .c = 1, .d = 0, .word = 0},
        {.opcode = opcode_t::load_frame, .a = 3, .b = INT32_BYTE, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::add_int32, .a = 4, .b = 2, .c = 3, .d = 0, .word = 0},
        {.opcode = opcode_t::return_values, .a = 4, .b = 1, .c = 0, .d = 0, .word = 0},
    };
    deep[4].word = _offset(deep, 4, 6);
    const instruction_t cleared[] = {
        {.opcode = opcode_t::address_of, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::zero, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::load_frame, .a = 1, .b = INT32_BYTE, .c = 0, .d = 0, .word = 8796},
        {.opcode = opcode_t::return_values, .a = 1, .b = 1, .c = 0, .d = 0, .word = 0},
    };
    instruction_t loop[] = {
        {.opcode = opcode_t::load_immediate, .a = 0, .b = INT32_BYTE, .c = 0, .d = 0, .word = 1000},
        {.opcode = opcode_t::call, .a = 1, .b = 0, .c = 0, .d = 0, .word = 1},
        {.opcode = opcode_t::subtract_immediate_int32, .a = 0, .b = 0, .c = 0, .d = 0, .word = 1},
        {.opcode = opcode_t::branch_not_equal_signed_short, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::return_values, .a = 0, .b = 1, .c = 0, .d = 0, .word = 0},
    };
    loop[3].word = _offset(loop, 3, 1);
    const instruction_t holder[] = {
        {.opcode = opcode_t::address_of, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::zero, .a = 0, .b = 0, .c = 0, .d = 0, .word = 1u << 8},
        {.opcode = opcode_t::return_values, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0},
    };
    const type_t INT32_ONLY[] = {type_t::int32};
    const bytecode::slot_t big_slot[] = {{bytecode::slot_kind_t::memory, 0, 0}};
    const bytecode::slot_t small_slot[] = {{bytecode::slot_kind_t::memory, 1, 0}};
    const hand_function_t deep_functions[] = {
        {.name = "deep", .parameters = {INT32_ONLY, 1}, .results = {INT32_ONLY, 1}, .write_back_count = 0, .frame_size = 5, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {deep, PYCO_SCRIPT_COUNT_OF(deep)}, .name_range = {},
         .modes = {}, .slots = {big_slot, 1}, .memory_size = 8800},
        {.name = "cleared", .parameters = {}, .results = {INT32_ONLY, 1}, .write_back_count = 0, .frame_size = 2, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {cleared, PYCO_SCRIPT_COUNT_OF(cleared)},
         .name_range = {}, .modes = {}, .slots = {big_slot, 1}, .memory_size = 8800},
    };
    const hand_function_t loop_functions[] = {
        {.name = "loop", .parameters = {}, .results = {INT32_ONLY, 1}, .write_back_count = 0, .frame_size = 1, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {loop, PYCO_SCRIPT_COUNT_OF(loop)}, .name_range = {}},
        {.name = "holder", .parameters = {}, .results = {}, .write_back_count = 0, .frame_size = 1, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {holder, PYCO_SCRIPT_COUNT_OF(holder)}, .name_range = {},
         .modes = {}, .slots = {small_slot, 1}, .memory_size = 128},
    };
    const evaluator::limits_t limits = {.recursion_limit = 64, .step_budget = 100000};
    bytecode::verified_program_t program = {};
    PYCO_SCRIPT_REQUIRE(context, verify_hand(context->allocator, deep_functions, 2, false, &program, &memory));
    const uint64_t forty[] = {40};
    PYCO_SCRIPT_CHECK(context, vm_runs_alike(context, &program, 0, {forty, 1}, limits, "deep(40)"));
    vm::context_t machine = {};
    PYCO_SCRIPT_REQUIRE(context, vm::create({.allocator = context->allocator, .recursion_limit = 64, .step_budget = 0, .register_capacity = 0, .relocate_at_every_call = false}, &machine));
    uint64_t result = 0;
    bool summed = vm::run(&machine, &program, 0, {forty, 1}, &result) == vm::ran_t::returned && result == 820 && machine.chunk_count > 5;
    if (!summed)
    {
        printf("deep(40): %llu, in %u chunks\n", static_cast<unsigned long long>(result), machine.chunk_count);
    }
    PYCO_SCRIPT_CHECK(context, summed);
    // The first frame's last field held 40; a zeroing of the struct there, on the same chunk, reads 0.
    bool zeroed = vm::run(&machine, &program, 1, {}, &result) == vm::ran_t::returned && result == 0;
    if (!zeroed)
    {
        printf("cleared(): %llu\n", static_cast<unsigned long long>(result));
    }
    PYCO_SCRIPT_CHECK(context, zeroed);
    vm::destroy(&machine);
    bytecode::destroy(&program);
    PYCO_SCRIPT_REQUIRE(context, verify_hand(context->allocator, loop_functions, 2, false, &program, &memory));
    PYCO_SCRIPT_CHECK(context, vm_runs_alike(context, &program, 0, {}, limits, "loop()"));
    PYCO_SCRIPT_REQUIRE(context, vm::create({.allocator = context->allocator, .recursion_limit = 64, .step_budget = 0, .register_capacity = 0, .relocate_at_every_call = false}, &machine));
    bool reused = vm::run(&machine, &program, 0, {}, &result) == vm::ran_t::returned && result == 0 && machine.chunk_count == 1;
    if (!reused)
    {
        printf("loop(): %llu, in %u chunks\n", static_cast<unsigned long long>(result), machine.chunk_count);
    }
    PYCO_SCRIPT_CHECK(context, reused);
    vm::destroy(&machine);
    bytecode::destroy(&program);
}

// AQ586: `outer()`, whose frame's one slot is a `[4]uint8`, calls `inner()`, whose frame's is a `[3]uint8` and which
// calls itself, so at a recursion limit of 2 the run traps with both frames as they stood; and `quiet()` and
// `wide()`, which return, the one's frame `outer`'s size, the other's 32 bytes.
static bool _small_frames(const allocator_t *allocator, bytecode::verified_program_t *program)
{
    using bytecode::instruction_t;
    using bytecode::opcode_t;
    static const uint32_t BYTE_FIELD[] = {static_cast<uint32_t>(bytecode::type_t::uint8)};
    static const hand_record_t RECORDS[] = {{{BYTE_FIELD, 1}, bytecode::record_kind_t::fixed, 4}, {{BYTE_FIELD, 1}, bytecode::record_kind_t::fixed, 3}, {{BYTE_FIELD, 1}, bytecode::record_kind_t::fixed, 32}};
    static const hand_memory_t MEMORY = {{RECORDS, 3}, {}};
    static const instruction_t OUTER[] = {
        {.opcode = opcode_t::address_of, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::zero, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::call, .a = 1, .b = 0, .c = 0, .d = 0, .word = 1},
        {.opcode = opcode_t::return_values, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0},
    };
    static const instruction_t INNER[] = {
        {.opcode = opcode_t::address_of, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::zero, .a = 0, .b = 0, .c = 0, .d = 0, .word = 1u << 8},
        {.opcode = opcode_t::call, .a = 1, .b = 0, .c = 0, .d = 0, .word = 1},
        {.opcode = opcode_t::return_values, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0},
    };
    static const instruction_t QUIET[] = {
        {.opcode = opcode_t::address_of, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::zero, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::return_values, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0},
    };
    static const instruction_t WIDE[] = {
        {.opcode = opcode_t::address_of, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::zero, .a = 0, .b = 0, .c = 0, .d = 0, .word = 2u << 8},
        {.opcode = opcode_t::return_values, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0},
    };
    static const bytecode::slot_t THIRTY_TWO[] = {{bytecode::slot_kind_t::memory, 2, 0}};
    static const bytecode::slot_t FOUR[] = {{bytecode::slot_kind_t::memory, 0, 0}};
    static const bytecode::slot_t THREE[] = {{bytecode::slot_kind_t::memory, 1, 0}};
    static const hand_function_t FUNCTIONS[] = {
        {.name = "outer", .parameters = {}, .results = {}, .write_back_count = 0, .frame_size = 1, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {OUTER, PYCO_SCRIPT_COUNT_OF(OUTER)}, .name_range = {},
         .modes = {}, .slots = {FOUR, 1}, .memory_size = 4},
        {.name = "inner", .parameters = {}, .results = {}, .write_back_count = 0, .frame_size = 1, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {INNER, PYCO_SCRIPT_COUNT_OF(INNER)}, .name_range = {},
         .modes = {}, .slots = {THREE, 1}, .memory_size = 3},
        {.name = "quiet", .parameters = {}, .results = {}, .write_back_count = 0, .frame_size = 1, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {QUIET, PYCO_SCRIPT_COUNT_OF(QUIET)}, .name_range = {},
         .modes = {}, .slots = {FOUR, 1}, .memory_size = 4},
        {.name = "wide", .parameters = {}, .results = {}, .write_back_count = 0, .frame_size = 1, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {WIDE, PYCO_SCRIPT_COUNT_OF(WIDE)}, .name_range = {},
         .modes = {}, .slots = {THIRTY_TWO, 1}, .memory_size = 32},
    };
    return verify_hand(allocator, FUNCTIONS, PYCO_SCRIPT_COUNT_OF(FUNCTIONS), false, program, &MEMORY);
}

void a_fixed_array_of_none_is_no_counted_slot(test::context_t *context)
{
    // AQ651: a frame of a byte array and, at its last byte, a `[0]string`, whose memory is a chunk of its own. Called
    // counted, the last slot was a run of one byte, which the entry zeroed as a word, seven bytes past the chunk: the
    // block is refused (`record_counted`), and with no counted run accepted and run, nothing past the frame written.
    using bytecode::instruction_t;
    using bytecode::opcode_t;
    constexpr uint32_t ROOM = 1u << 20; // past a chunk's size, so the chunk is the frame's
    static const uint32_t OF_NAME[] = {bytecode::RECORD_BASE + 0};
    static const uint32_t BYTE_FIELD[] = {static_cast<uint32_t>(bytecode::type_t::uint8)};
    static const hand_record_t RECORDS[] = {{{nullptr, 0}, bytecode::record_kind_t::string}, {{OF_NAME, 1}, bytecode::record_kind_t::fixed, 0}, {{BYTE_FIELD, 1}, bytecode::record_kind_t::fixed, ROOM - 1}};
    static const hand_memory_t MEMORY = {{RECORDS, 3}, {}};
    static const instruction_t CODE[] = {{.opcode = opcode_t::return_values, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0}};
    static const bytecode::slot_t SLOTS[] = {{bytecode::slot_kind_t::memory, 2, 0}, {bytecode::slot_kind_t::memory, 1, ROOM - 1}};
    for (uint32_t run = 0; run < 2; run++)
    {
        const hand_function_t function = {.name = "main", .parameters = {}, .results = {}, .write_back_count = 0, .frame_size = 0, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {CODE, 1}, .name_range = {},
                                          .modes = {}, .slots = {SLOTS, 2}, .memory_size = ROOM, .counted_first = run, .counted_count = run};
        bytecode::program_t block = {};
        PYCO_SCRIPT_REQUIRE(context, build_unverified(context->allocator, &function, 1, false, &block, &MEMORY));
        bytecode::rejection_t rejection = {};
        bytecode::verified_program_t program = {};
        bytecode::verified_t outcome = bytecode::verify(context->allocator, &block, &rejection, &program);
        PYCO_SCRIPT_CHECK(context, run == 1 ? outcome == bytecode::verified_t::rejected && rejection.rule == bytecode::rule_t::record_counted : outcome == bytecode::verified_t::accepted);
        if (outcome == bytecode::verified_t::accepted)
        {
            vm::context_t machine = {};
            PYCO_SCRIPT_REQUIRE(context, vm::create({.allocator = context->allocator}, &machine));
            PYCO_SCRIPT_CHECK(context, vm::run(&machine, &program, 0, {}, nullptr) == vm::ran_t::returned);
            vm::destroy(&machine);
        }
        bytecode::destroy(&program);
        bytecode::destroy(&block);
    }
}

void a_frames_memory_is_open_to_its_last_byte(test::context_t *context)
{
    // The frames stand side by side in a chunk, each one's room rounded up to 16, so a read past a frame's last slot
    // was sound to the address sanitizer. A chunk is poisoned but the frames' own bytes, with the stacks moved at
    // every call and without, after a trap, after a return, and in the chunk's next run; and the host's allocator has
    // it back open, which its arena shows.
    alignas(16) static uint8_t buffer[1u << 18];
    bytecode::verified_program_t program = {};
    PYCO_SCRIPT_REQUIRE(context, _small_frames(context->allocator, &program));
    for (uint32_t mode = 0; mode < 4; mode++) // moved at every call, and the first chunk made with the context
    {
        arena_t arena = {};
        initialize(&arena, buffer, sizeof(buffer));
        vm::context_t machine = {};
        PYCO_SCRIPT_REQUIRE(context, vm::create({.allocator = allocator_of(&arena), .recursion_limit = 2, .step_budget = 0, .register_capacity = 0, .relocate_at_every_call = mode % 2 == 1, .first_chunk = mode >= 2}, &machine));
        for (uint32_t round = 0; round < 2; round++)
        {
            PYCO_SCRIPT_CHECK(context, vm::run(&machine, &program, 0, {}, nullptr) == vm::ran_t::trapped && machine.trap == bytecode::trap_t::stack_overflow);
            PYCO_SCRIPT_REQUIRE(context, machine.frame_count == 2);
            PYCO_SCRIPT_CHECK_EQUAL(context, test::open_bytes(machine.frames[0].memory, 5, 4), 4u);
            PYCO_SCRIPT_CHECK_EQUAL(context, test::open_bytes(machine.frames[1].memory, 4, 3), 3u);
            PYCO_SCRIPT_CHECK(context, test::closed(machine.frames[0].memory + 4, 12) && test::closed(machine.frames[1].memory + 3, 13));
            const uint8_t *first = machine.frames[0].memory;
            PYCO_SCRIPT_CHECK(context, vm::run(&machine, &program, 2, {}, nullptr) == vm::ran_t::returned);
            // Moved at every call, the frame's chunk is freed at its return; else it stays, closed whole, the frames
            // the trap left included.
            PYCO_SCRIPT_CHECK(context, mode % 2 == 1 || (machine.chunk_count == 1 && machine.chunks[0].bytes == first && test::closed(first, 64)));
        }
        vm::destroy(&machine);
        PYCO_SCRIPT_CHECK_EQUAL(context, test::open_bytes(buffer, sizeof(buffer), sizeof(buffer)), sizeof(buffer));
    }
    // With chunks of 16 bytes each frame has its own, and one too small for the frame that comes to it is given back,
    // as `shrink` gives back every one the context was not made with.
    arena_t arena = {};
    initialize(&arena, buffer, sizeof(buffer));
    vm::context_t machine = {};
    PYCO_SCRIPT_REQUIRE(context, vm::create({.allocator = allocator_of(&arena), .recursion_limit = 2, .step_budget = 0, .register_capacity = 0, .relocate_at_every_call = false, .memory_chunk_size = 16}, &machine));
    PYCO_SCRIPT_CHECK(context, vm::run(&machine, &program, 0, {}, nullptr) == vm::ran_t::trapped);
    PYCO_SCRIPT_REQUIRE(context, machine.chunk_count == 2);
    const uint8_t *small = machine.chunks[1].bytes;
    PYCO_SCRIPT_CHECK(context, vm::run(&machine, &program, 3, {}, nullptr) == vm::ran_t::returned && machine.chunks[1].bytes != small);
    PYCO_SCRIPT_CHECK_EQUAL(context, test::open_bytes(small, 16, 16), 16u);
    const uint8_t *kept = machine.chunks[1].bytes;
    PYCO_SCRIPT_CHECK(context, test::closed(kept, 32) && vm::shrink(&machine));
    PYCO_SCRIPT_CHECK_EQUAL(context, test::open_bytes(kept, 32, 32), 32u);
    vm::destroy(&machine);
    bytecode::destroy(&program);
}

int deliberate_past_a_frame()
{
    bytecode::verified_program_t program = {};
    vm::context_t machine = {};
    if (!_small_frames(nullptr, &program) || !vm::create({.allocator = nullptr, .recursion_limit = 2, .step_budget = 0, .register_capacity = 0, .relocate_at_every_call = false}, &machine))
    {
        printf("the program with small frames was not made\n");
        return 4;
    }
    bool stood = vm::run(&machine, &program, 0, {}, nullptr) == vm::ran_t::trapped && machine.frame_count == 2;
    uint8_t last = stood ? machine.frames[0].memory[3] : uint8_t{1};
    uint8_t past = stood ? machine.frames[0].memory[4] : uint8_t{1}; // stopped on
    vm::destroy(&machine);
    bytecode::destroy(&program);
    return last == 0 && past != 1 ? 3 : 4;
}

void narrow_fields_load_as_the_evaluator_loads_them(test::context_t *context)
{
    // R4: an int8, an int16 and an int32 field, each stored -1 and loaded back, sign-extended to a register's 64 bits
    // as the evaluator extends them.
    using bytecode::instruction_t;
    using bytecode::opcode_t;
    using bytecode::type_t;
    const uint32_t fields[] = {static_cast<uint32_t>(type_t::int8), static_cast<uint32_t>(type_t::int16), static_cast<uint32_t>(type_t::int32)};
    const hand_record_t records[] = {{{fields, 3}}};
    const hand_memory_t memory = {{records, 1}, {}};
    const uint8_t types[3] = {static_cast<uint8_t>(type_t::int8), static_cast<uint8_t>(type_t::int16), static_cast<uint8_t>(type_t::int32)};
    const uint32_t offsets[3] = {0, 2, 4};
    instruction_t code[2 + 3 + 3 + 3 + 1] = {};
    uint32_t at = 0;
    code[at++] = {.opcode = opcode_t::address_of, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0};
    code[at++] = {.opcode = opcode_t::zero, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0};
    for (uint32_t field = 0; field < 3; field++)
    {
        code[at++] = {.opcode = opcode_t::load_immediate, .a = static_cast<uint8_t>(1 + field), .b = types[field], .c = 0, .d = 0, .word = 0xFFFFFFFFu};
        code[at++] = {.opcode = opcode_t::store_frame, .a = static_cast<uint8_t>(1 + field), .b = types[field], .c = 0, .d = 0, .word = offsets[field]};
    }
    for (uint32_t field = 0; field < 3; field++)
    {
        code[at++] = {.opcode = opcode_t::load_frame, .a = static_cast<uint8_t>(4 + field), .b = types[field], .c = 0, .d = 0, .word = offsets[field]};
    }
    code[at++] = {.opcode = opcode_t::return_values, .a = 4, .b = 3, .c = 0, .d = 0, .word = 0};
    const type_t RESULTS[] = {type_t::int8, type_t::int16, type_t::int32};
    const bytecode::slot_t slots[] = {{bytecode::slot_kind_t::memory, 0, 0}};
    const hand_function_t function = {.name = "narrow", .parameters = {}, .results = {RESULTS, 3}, .write_back_count = 0, .frame_size = 7, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {code, at}, .name_range = {},
                                      .modes = {}, .slots = {slots, 1}, .memory_size = 8};
    bytecode::verified_program_t program = {};
    PYCO_SCRIPT_REQUIRE(context, verify_hand(context->allocator, &function, 1, false, &program, &memory));
    PYCO_SCRIPT_CHECK(context, vm_runs_alike(context, &program, 0, {}, {.recursion_limit = 64, .step_budget = 1000}, "narrow fields"));
    vm::context_t machine = {};
    PYCO_SCRIPT_REQUIRE(context, vm::create({.allocator = context->allocator, .recursion_limit = 64, .step_budget = 0, .register_capacity = 0, .relocate_at_every_call = false}, &machine));
    uint64_t results[3] = {};
    bool extended = vm::run(&machine, &program, 0, {}, results) == vm::ran_t::returned && results[0] == UINT64_MAX && results[1] == UINT64_MAX && results[2] == UINT64_MAX;
    if (!extended)
    {
        printf("narrow fields: 0x%llx 0x%llx 0x%llx\n", static_cast<unsigned long long>(results[0]), static_cast<unsigned long long>(results[1]), static_cast<unsigned long long>(results[2]));
    }
    PYCO_SCRIPT_CHECK(context, extended);
    vm::destroy(&machine);
    bytecode::destroy(&program);
}

void plain_records_compare_every_byte(test::context_t *context)
{
    // R8: a point is plain, so `==` compares its bytes. Two points from the constant {1, 2}, the second's y then
    // 0x01000002, differ in their last byte alone: == is false and != true, as the evaluator has them.
    using bytecode::instruction_t;
    using bytecode::opcode_t;
    using bytecode::type_t;
    const instruction_t code[] = {
        {.opcode = opcode_t::address_of, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::copy_constant, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::address_of, .a = 1, .b = 0, .c = 0, .d = 0, .word = 8},
        {.opcode = opcode_t::copy_constant, .a = 1, .b = 0, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::load_immediate, .a = 2, .b = static_cast<uint8_t>(type_t::int32), .c = 0, .d = 0, .word = 0x01000002u},
        {.opcode = opcode_t::store_frame, .a = 2, .b = static_cast<uint8_t>(type_t::int32), .c = 0, .d = 0, .word = 12},
        {.opcode = opcode_t::equal_records, .a = 3, .b = 0, .c = 1, .d = 0, .word = 0},
        {.opcode = opcode_t::not_equal_records, .a = 4, .b = 0, .c = 1, .d = 0, .word = 0},
        {.opcode = opcode_t::return_values, .a = 3, .b = 2, .c = 0, .d = 0, .word = 0},
    };
    const type_t RESULTS[] = {type_t::boolean, type_t::boolean};
    const bytecode::slot_t slots[] = {{bytecode::slot_kind_t::memory, 0, 0}, {bytecode::slot_kind_t::memory, 0, 8}};
    const hand_function_t function = {.name = "plain", .parameters = {}, .results = {RESULTS, 2}, .write_back_count = 0, .frame_size = 5, .constants = {}, .table = {}, .table_low = 0, .table_default = 0,
                                      .code = {code, PYCO_SCRIPT_COUNT_OF(code)}, .name_range = {}, .modes = {}, .slots = {slots, 2}, .memory_size = 16};
    bytecode::verified_program_t program = {};
    PYCO_SCRIPT_REQUIRE(context, verify_hand(context->allocator, &function, 1, false, &program, &STRUCT_MEMORY));
    PYCO_SCRIPT_CHECK(context, vm_runs_alike(context, &program, 0, {}, {.recursion_limit = 64, .step_budget = 1000}, "plain records"));
    vm::context_t machine = {};
    PYCO_SCRIPT_REQUIRE(context, vm::create({.allocator = context->allocator, .recursion_limit = 64, .step_budget = 0, .register_capacity = 0, .relocate_at_every_call = false}, &machine));
    uint64_t results[2] = {};
    bool compared = vm::run(&machine, &program, 0, {}, results) == vm::ran_t::returned && results[0] == 0 && results[1] == 1;
    if (!compared)
    {
        printf("plain records: == %llu, != %llu\n", static_cast<unsigned long long>(results[0]), static_cast<unsigned long long>(results[1]));
    }
    PYCO_SCRIPT_CHECK(context, compared);
    vm::destroy(&machine);
    bytecode::destroy(&program);
}

void field_references_run_as_the_evaluator_runs_them(test::context_t *context)
{
    // R22 and R22a: a frame {int32, line {point, point}} zeroed; its line's reference at 4 and the line's second
    // point's at 8 past it, 12 in the frame; 7 stored through the point's y, 16, and 9 through the line's first x, 4;
    // the point passed to bump's `&mutable point`, which zeroes it. (7, 0, 9): y before the call, y after it, and the
    // x bump leaves alone, each read from the frame.
    using bytecode::instruction_t;
    using bytecode::opcode_t;
    using bytecode::type_t;
    constexpr uint8_t INT32 = static_cast<uint8_t>(type_t::int32);
    const uint32_t POINT[] = {static_cast<uint32_t>(type_t::int32), static_cast<uint32_t>(type_t::int32)};
    const uint32_t LINE[] = {bytecode::RECORD_BASE + 0, bytecode::RECORD_BASE + 0};
    const uint32_t FRAME[] = {static_cast<uint32_t>(type_t::int32), bytecode::RECORD_BASE + 1};
    const hand_record_t records[] = {{{POINT, 2}}, {{LINE, 2}}, {{FRAME, 2}}};
    const hand_memory_t memory = {{records, 3}, {}};
    const instruction_t bump_code[] = {
        {.opcode = opcode_t::zero, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::return_values, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0},
    };
    const instruction_t code[] = {
        {.opcode = opcode_t::address_of, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::zero, .a = 0, .b = 0, .c = 0, .d = 0, .word = 2u << 8},
        {.opcode = opcode_t::address_field, .a = 1, .b = 0, .c = 0, .d = 0, .word = 4},
        {.opcode = opcode_t::address_field, .a = 6, .b = 1, .c = 0, .d = 0, .word = 8},
        {.opcode = opcode_t::load_immediate, .a = 2, .b = INT32, .c = 0, .d = 0, .word = 7},
        {.opcode = opcode_t::store_through, .a = 2, .b = 6, .c = INT32, .d = 0, .word = 4},
        {.opcode = opcode_t::load_immediate, .a = 2, .b = INT32, .c = 0, .d = 0, .word = 9},
        {.opcode = opcode_t::store_through, .a = 2, .b = 1, .c = INT32, .d = 0, .word = 0},
        {.opcode = opcode_t::load_frame, .a = 3, .b = INT32, .c = 0, .d = 0, .word = 16},
        {.opcode = opcode_t::call, .a = 6, .b = 1, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::load_frame, .a = 4, .b = INT32, .c = 0, .d = 0, .word = 16},
        {.opcode = opcode_t::load_frame, .a = 5, .b = INT32, .c = 0, .d = 0, .word = 4},
        {.opcode = opcode_t::return_values, .a = 3, .b = 3, .c = 0, .d = 0, .word = 0},
    };
    const type_t ADDRESS[] = {type_t::address};
    const bytecode::parameter_mode_t MUTABLE[] = {bytecode::parameter_mode_t::mutable_reference};
    const bytecode::slot_t bump_slots[] = {{bytecode::slot_kind_t::parameter, 0, 0}};
    const type_t RESULTS[] = {type_t::int32, type_t::int32, type_t::int32};
    const bytecode::slot_t slots[] = {{bytecode::slot_kind_t::memory, 2, 0}};
    const hand_function_t functions[] = {
        {.name = "bump", .parameters = {ADDRESS, 1}, .results = {}, .write_back_count = 0, .frame_size = 1, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {bump_code, PYCO_SCRIPT_COUNT_OF(bump_code)},
         .name_range = {}, .modes = {MUTABLE, 1}, .slots = {bump_slots, 1}, .memory_size = 0},
        {.name = "fields", .parameters = {}, .results = {RESULTS, 3}, .write_back_count = 0, .frame_size = 7, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {code, PYCO_SCRIPT_COUNT_OF(code)},
         .name_range = {}, .modes = {}, .slots = {slots, 1}, .memory_size = 20},
    };
    const evaluator::limits_t limits = {.recursion_limit = 64, .step_budget = 1000};
    bytecode::verified_program_t program = {};
    PYCO_SCRIPT_REQUIRE(context, verify_hand(context->allocator, functions, 2, false, &program, &memory));
    PYCO_SCRIPT_CHECK(context, vm_runs_alike(context, &program, 1, {}, limits, "field references"));
    vm::context_t machine = {};
    PYCO_SCRIPT_REQUIRE(context, vm::create({.allocator = context->allocator, .recursion_limit = 64, .step_budget = 0, .register_capacity = 0, .relocate_at_every_call = false}, &machine));
    uint64_t results[3] = {};
    bool reached = vm::run(&machine, &program, 1, {}, results) == vm::ran_t::returned && results[0] == 7 && results[1] == 0 && results[2] == 9;
    if (!reached)
    {
        printf("field references: %llu, %llu, %llu\n", static_cast<unsigned long long>(results[0]), static_cast<unsigned long long>(results[1]), static_cast<unsigned long long>(results[2]));
    }
    PYCO_SCRIPT_CHECK(context, reached);
    vm::destroy(&machine);
    bytecode::destroy(&program);
}

void strings_are_released_at_every_exit(test::context_t *context)
{
    // plans/005-data 05 R3, R11, R13: a frame's strings released at each return, and every frame's at a trap. Each
    // program runs three times on one context of its own allocator, whose frames' chunks it keeps, so a string left
    // counted would grow the live count from one run to the next; then the context, destroyed with the last trap
    // standing, leaves nothing. Each run is held to the evaluator's too.
    const evaluator::limits_t limits = {.recursion_limit = 64, .step_budget = 100000};
    const char *const texts[] = {
        "grow :: function(text string) string {\n    return text + \"x\"\n}\n\n"
        "main :: function() int {\n    total := 0\n    for index in 0 ..< 50 {\n        made := grow(\"ab\")\n        made += made\n        total += made.length()\n        if made == \"abxabx\" {\n            total++\n        }\n    }\n    return total\n}\n",
        "deep :: function(text string, depth int) uint8 {\n    held := text + \"!\"\n    if depth == 0 {\n        return held.byte(99)\n    }\n    return deep(held, depth - 1)\n}\n\n"
        "main :: function() uint8 {\n    first := \"a\"\n    first += \"b\"\n    return deep(first, 3)\n}\n",
    };
    for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(texts); index++)
    {
        bool trapping = index == 1;
        built_program_t built = {};
        bytecode::verified_program_t program = {};
        PYCO_SCRIPT_REQUIRE(context, generate_text(context, texts[index], false, true, &built, &program));
        uint32_t main = function_named(&program, "main");
        PYCO_SCRIPT_REQUIRE(context, main != UINT32_MAX);
        PYCO_SCRIPT_CHECK(context, vm_runs_alike(context, &program, main, {}, limits, trapping ? "a trap through frames of strings" : "returns of strings"));
        core::tracking_allocator_t tracking = {.parent = context->allocator};
        const allocator_t *allocator = core::allocator_of(&tracking);
        vm::context_t machine = {};
        PYCO_SCRIPT_REQUIRE(context, vm::create({.allocator = allocator, .recursion_limit = limits.recursion_limit, .step_budget = limits.step_budget, .register_capacity = 0, .relocate_at_every_call = false}, &machine));
        uint64_t results[2] = {};
        uint64_t live[3] = {};
        bool ended = true;
        for (uint32_t run = 0; run < 3; run++)
        {
            vm::ran_t ran = vm::run(&machine, &program, main, {}, results);
            ended = ended && ran == (trapping ? vm::ran_t::trapped : vm::ran_t::returned) && (trapping ? machine.trap == bytecode::trap_t::index_out_of_bounds : results[0] == 50 * 7);
            live[run] = core::live_count(&tracking);
        }
        if (!ended || live[1] != live[0] || live[2] != live[0])
        {
            printf("%s: ended %u, live after each run %llu, %llu, %llu\n", trapping ? "a trap" : "returns", ended, static_cast<unsigned long long>(live[0]), static_cast<unsigned long long>(live[1]), static_cast<unsigned long long>(live[2]));
        }
        PYCO_SCRIPT_CHECK(context, ended && live[1] == live[0] && live[2] == live[0]);
        vm::destroy(&machine);
        PYCO_SCRIPT_CHECK(context, core::live_count(&tracking) == 0 && core::error_count(&tracking) == 0);
        core::destroy(&tracking);
        bytecode::destroy(&program);
        destroy(&built);
    }
}

void a_string_assigned_to_itself_keeps_it(test::context_t *context)
{
    // R3: a copy retains its source before it releases its destination, so `text = text`, and a struct holding one
    // assigned to itself, keep their strings, which the reads after them find whole; the evaluator's and the VM's
    // alike.
    const evaluator::limits_t limits = {.recursion_limit = 64, .step_budget = 10000};
    const char *text = "named :: struct { name string }\n\n"
                       "main :: function() int {\n    word := \"ab\"\n    word += \"c\"\n    word = word\n    n := named { .name = word }\n    n = n\n    n.name = n.name\n"
                       "    return word.length() + n.name.length()\n}\n";
    built_program_t built = {};
    bytecode::verified_program_t program = {};
    PYCO_SCRIPT_REQUIRE(context, generate_text(context, text, false, true, &built, &program));
    uint32_t main = function_named(&program, "main");
    PYCO_SCRIPT_CHECK(context, main != UINT32_MAX && vm_runs_alike(context, &program, main, {}, limits, "a string assigned to itself"));
    evaluator::outcome_t outcome = {.allocator = context->allocator};
    evaluator::ran_t ran = evaluator::run(bytecode::program(&program), main, {}, limits, &outcome, evaluator::mode_t::trusting);
    PYCO_SCRIPT_CHECK(context, ran == evaluator::ran_t::ran && outcome.trap == bytecode::trap_t::none && outcome.results.count == 1 && outcome.results.data[0] == 6);
    evaluator::destroy(&outcome);
    bytecode::destroy(&program);
    destroy(&built);
}

namespace
{
    struct _appended_t
    {
        const bytecode::verified_program_t *program;
        uint32_t main;
    };
} // namespace

// `text += "x"` `count` times on the VM, timed alone: a run of its one call.
static bool _measure_appends(test::context_t *context, void *user_data, uint32_t count, double *seconds)
{
    const _appended_t *appended = static_cast<const _appended_t *>(user_data);
    vm::context_t machine = {};
    if (!vm::create({.allocator = context->allocator, .recursion_limit = 0, .step_budget = 0, .register_capacity = 0, .relocate_at_every_call = false}, &machine))
    {
        return false;
    }
    const uint64_t argument[1] = {count};
    uint64_t result = 0;
    clock_t started = clock();
    vm::ran_t ran = vm::run(&machine, appended->program, appended->main, {argument, 1}, &result);
    seconds[0] = static_cast<double>(clock() - started) / CLOCKS_PER_SEC;
    vm::destroy(&machine);
    return ran == vm::ran_t::returned && result == count;
}

// An allocator over the context's that moves a block at every reallocation (its `reallocate` null: allocate, copy,
// free), so a growth by a constant each time copies the whole storage each time (AQ119, AQ477, AQ483).
static void *_moving_allocate(void *user_data, size_t size, size_t alignment)
{
    return core::allocate(static_cast<const allocator_t *>(user_data), size, alignment);
}

static void _moving_free(void *user_data, void *pointer, size_t size, size_t alignment)
{
    core::free(static_cast<const allocator_t *>(user_data), pointer, size, alignment);
}

// `values.reserve(values.length() + 1)` then a push, `count` times, on the VM over the moving allocator, timed alone.
static bool _measure_reserves(test::context_t *context, void *user_data, uint32_t count, double *seconds)
{
    const _appended_t *reserved = static_cast<const _appended_t *>(user_data);
    const allocator_t moving = {.allocate = _moving_allocate, .reallocate = nullptr, .free = _moving_free, .user_data = const_cast<allocator_t *>(context->allocator)};
    vm::context_t machine = {};
    if (!vm::create({.allocator = &moving, .recursion_limit = 0, .step_budget = 0, .register_capacity = 0, .relocate_at_every_call = false}, &machine))
    {
        return false;
    }
    const uint64_t argument[1] = {count};
    uint64_t result = 0;
    clock_t started = clock();
    vm::ran_t ran = vm::run(&machine, reserved->program, reserved->main, {argument, 1}, &result, &moving);
    seconds[0] = static_cast<double>(clock() - started) / CLOCKS_PER_SEC;
    vm::destroy(&machine);
    return ran == vm::ran_t::returned && result == count;
}

void reserves_of_one_more_scale_linearly(test::context_t *context)
{
    // plans/006-abstraction 04 AQ483: `reserve` takes the room asked, or twice the array's room when that is more, so
    // a reserve of one more element before each push is amortized as the push's own growth is, linear under an
    // allocator that moves the storage at every reallocation; a room taken exactly each time would copy the array at
    // every call, quadratic, and fail the ladder.
    const char *text = "reserved :: function(count int) int {\n    values := []int{}\n    for index in 0 ..< count {\n        values.reserve(values.length() + 1)\n        values.push(index)\n    }\n"
                       "    return values.length()\n}\n\nmain :: function() int {\n    return reserved(3)\n}\n";
    built_program_t built = {};
    bytecode::verified_program_t program = {};
    PYCO_SCRIPT_REQUIRE(context, generate_text(context, text, true, false, &built, &program));
    _appended_t reserved = {.program = &program, .main = function_named(&program, "reserved")};
    PYCO_SCRIPT_REQUIRE(context, reserved.main != UINT32_MAX);
    const char *const names[1] = {"reserves of one more before each push"};
    PYCO_SCRIPT_UNUSED(test::grows_linearly(context, names, 1, _measure_reserves, &reserved, 2000000));
    bytecode::destroy(&program);
    destroy(&built);
}

void appends_in_a_loop_scale_linearly(test::context_t *context)
{
    // R5: an append grows its string in place when it holds the only count, doubling its room (core::grown_capacity),
    // so `count` appends of a byte cost time linear in `count`: room grown by a constant each time would copy the
    // string at every append, quadratic, and fail the ladder.
    const char *text = "appended :: function(count int) int {\n    text := \"\"\n    for index in 0 ..< count {\n        text += \"x\"\n    }\n    return text.length()\n}\n\n"
                       "main :: function() int {\n    return appended(3)\n}\n";
    built_program_t built = {};
    bytecode::verified_program_t program = {};
    PYCO_SCRIPT_REQUIRE(context, generate_text(context, text, true, false, &built, &program));
    _appended_t appended = {.program = &program, .main = function_named(&program, "appended")};
    PYCO_SCRIPT_REQUIRE(context, appended.main != UINT32_MAX);
    const char *const names[1] = {"appends of a byte"};
    PYCO_SCRIPT_UNUSED(test::grows_linearly(context, names, 1, _measure_appends, &appended, 4000000));
    bytecode::destroy(&program);
    destroy(&built);
}

namespace
{
    // 22's functions' phases (005-data 10, Deliverables' cost): each its own script function of `n`.
    constexpr uint32_t _STRINGS_PHASES = 7;

    struct _strings_scaled_t
    {
        const bytecode::verified_program_t *program;
        uint32_t functions[_STRINGS_PHASES];
    };
} // namespace

// Each phase's function run once on the VM with `count`, timed alone.
static bool _measure_strings(test::context_t *context, void *user_data, uint32_t count, double *seconds)
{
    const _strings_scaled_t *scaled = static_cast<const _strings_scaled_t *>(user_data);
    bool all = true;
    for (uint32_t phase = 0; phase < _STRINGS_PHASES && all; phase++)
    {
        vm::context_t machine = {};
        if (!vm::create({.allocator = context->allocator, .recursion_limit = 0, .step_budget = 0, .register_capacity = 0, .relocate_at_every_call = false}, &machine))
        {
            return false;
        }
        const uint64_t argument[1] = {count};
        uint64_t result = 0;
        clock_t started = clock();
        vm::ran_t ran = vm::run(&machine, scaled->program, scaled->functions[phase], {argument, 1}, &result);
        seconds[phase] = static_cast<double>(clock() - started) / CLOCKS_PER_SEC;
        vm::destroy(&machine);
        all = ran == vm::ran_t::returned && result > 0;
    }
    return all;
}

void strings_functions_scale_linearly(test::context_t *context)
{
    // 005-data 10 (the cost): each of 22's functions linear in its text and its result, by core's routines on the
    // VM: `repeat`; the case change; `join` of `n / 32` parts; a padding by a three-byte fill counting the text's code
    // points; and the bytes and back, 05's one UTF-8 check among them. 10-2's parsers (Q4): `parse_int` of n leading
    // zeros, read in one scan, and `parse_float` of n significant digits, whose exact comparison reads a bounded number
    // of them and folds the rest into one bit. Each phase's text is made by `repeat`, linear itself, so a cost put back
    // in any function fails its phase's ladder.
    const char *text = "import strings\n\n"
                       "repeated :: function(n int) int {\n    return strings.repeat(\"ab\", n).length()\n}\n\n"
                       "cased :: function(n int) int {\n    return strings.to_upper(strings.repeat(\"ab\", n)).length()\n}\n\n"
                       "joined :: function(n int) int {\n    return strings.join(strings.repeat(\"abcd,\", n / 32).split(\",\"), \"--\").length()\n}\n\n"
                       "padded :: function(n int) int {\n    return strings.pad_left(strings.repeat(\"\xC3\xA9\", n), 2 * n, 0x20AC).length()\n}\n\n"
                       "bytes :: function(n int) int {\n    return (strings.from_bytes(strings.to_bytes(strings.repeat(\"\xC3\xA9\", n))) ?? \"\").length()\n}\n\n"
                       "parsed_int :: function(n int) int {\n    return strings.parse_int[int](strings.repeat(\"0\", n) + \"7\") ?? 0\n}\n\n"
                       "parsed_float :: function(n int) int {\n    return if (strings.parse_float[float64](strings.repeat(\"1\", n)) ?? 0.0) > 0.0 then 1 else 0\n}\n\n"
                       "main :: function() int {\n    return repeated(1) + cased(1) + joined(1) + padded(1) + bytes(1) + parsed_int(1) + parsed_float(1)\n}\n";
    built_program_t built = {};
    bytecode::verified_program_t program = {};
    PYCO_SCRIPT_REQUIRE(context, generate_text(context, text, true, false, &built, &program));
    const char *const names[_STRINGS_PHASES] = {"strings.repeat", "strings.to_upper", "strings.join of n / 32 parts", "strings.pad_left by a three-byte fill", "strings.from_bytes(strings.to_bytes(text))",
                                                "strings.parse_int[int] of leading zeros", "strings.parse_float[float64] of n digits"};
    _strings_scaled_t scaled = {.program = &program,
                                .functions = {function_named(&program, "repeated"), function_named(&program, "cased"), function_named(&program, "joined"), function_named(&program, "padded"),
                                              function_named(&program, "bytes"), function_named(&program, "parsed_int"), function_named(&program, "parsed_float")}};
    bool named = true;
    for (uint32_t phase = 0; phase < _STRINGS_PHASES; phase++)
    {
        named = named && scaled.functions[phase] != UINT32_MAX;
    }
    PYCO_SCRIPT_REQUIRE(context, named);
    // `join`'s parts are a string each, 28 bytes and its word in the list, so it joins fewer of them: a million took
    // 15.7 to 21.1 times for 8 times the items on dev and release, near the bound though linear (006/05-3).
    PYCO_SCRIPT_UNUSED(test::grows_linearly(context, names, _STRINGS_PHASES, _measure_strings, &scaled, 4000000));
    bytecode::destroy(&program);
    destroy(&built);
}

void strings_results_share_their_text(test::context_t *context)
{
    // 005-data 10 R4: a result equal to its text is the text's own string, its count raised: `to_upper` of a text with
    // no letter to change, `repeat` by 1, a padding that adds nothing, `join` of one part. Each such call makes no
    // allocation, where its twin, whose result differs, makes one; both return their length, and the VM's run leaves
    // no allocation live once the machine is destroyed, so a count raised once too often or too seldom shows.
    struct pair_t
    {
        const char *name;
        const char *shared;
        const char *made;
        uint64_t made_length;
    };
    const pair_t PAIRS[] = {
        {"to_upper with no letter to change", "strings.to_upper(s)", "strings.to_lower(s)", 6},
        {"repeat by 1", "strings.repeat(s, 1)", "strings.repeat(s, 2)", 12},
        {"a padding that adds nothing", "strings.pad_left(s, 6, ' ')", "strings.pad_left(s, 7, ' ')", 7},
        {"join of one part", "strings.join([s], \",\")", "strings.join([s, s], \",\")", 13},
    };
    for (const pair_t &pair : PAIRS)
    {
        uint64_t calls[2] = {};
        uint64_t results[2] = {};
        uint32_t live[2] = {};
        bool ran = true;
        for (uint32_t which = 0; which < 2; which++)
        {
            char text[512];
            snprintf(text, sizeof(text), "import strings\n\nf :: function() int {\n    s := strings.repeat(\"AB\", 3)\n    t := %s\n    return t.length() + s.length() - 6\n}\n\n"
                                         "main :: function() int {\n    return f()\n}\n",
                     which == 0 ? pair.shared : pair.made);
            built_program_t built = {};
            bytecode::verified_program_t program = {};
            PYCO_SCRIPT_REQUIRE(context, generate_text(context, text, true, false, &built, &program));
            uint32_t f = function_named(&program, "f");
            core::tracking_allocator_t tracking = {.parent = context->allocator};
            vm::context_t machine = {};
            PYCO_SCRIPT_REQUIRE(context, vm::create({.allocator = core::allocator_of(&tracking), .recursion_limit = 0, .step_budget = 0, .register_capacity = 0, .relocate_at_every_call = false}, &machine));
            uint64_t before = core::allocation_count(&tracking);
            ran = ran && f != UINT32_MAX && vm::run(&machine, &program, f, {}, &results[which]) == vm::ran_t::returned;
            calls[which] = core::allocation_count(&tracking) - before;
            vm::destroy(&machine);
            live[which] = core::live_count(&tracking);
            core::destroy(&tracking);
            bytecode::destroy(&program);
            destroy(&built);
        }
        bool held = ran && results[0] == 6 && results[1] == pair.made_length && calls[1] == calls[0] + 1 && live[0] == 0 && live[1] == 0;
        if (!held)
        {
            printf("%s: ran %u, results %llu and %llu, the allocator's calls %llu and %llu, live %u and %u\n", pair.name, ran, static_cast<unsigned long long>(results[0]), static_cast<unsigned long long>(results[1]),
                   static_cast<unsigned long long>(calls[0]), static_cast<unsigned long long>(calls[1]), live[0], live[1]);
        }
        PYCO_SCRIPT_CHECK(context, held);
    }
}

void appends_grow_their_room_by_doubling(test::context_t *context)
{
    // R5's doubling counted, not timed: 2048 more appends of a byte take one more growth of the string's room, and a
    // few of the frames' own, where room grown by the need alone would take 2048 (ST24). The platform's realloc may
    // grow a block in place, which hides the copies from the timed ladder, so the allocator's calls are counted. So it
    // is wherever the string stands and whatever its piece's evaluation may change: a second holder of the string while
    // it is appended to makes each append a string of its own.
#define DECLARED "named :: struct { name string, names []string }\n\npiece :: function(at int) string {\n    return if at < 0 then \"y\" else \"x\"\n}\n\nnamed.next :: mutable function() string {\n    this.names.clear()\n    return \"x\"\n}\n\nreplace :: function(&mutable text string) string {\n    text = \"z\"\n    return \"x\"\n}\n\n"
#define APPENDED(before, append, length) DECLARED "appended :: function(count int) int {\n    " before "\n    for index in 0 ..< count {\n        " append "\n    }\n    return " length "\n}\n\nmain :: function() int {\n    return appended(3)\n}\n"
    struct row_t
    {
        const char *name;
        const char *text;
    };
    const row_t ROWS[] = {
        {"a variable", APPENDED("text := \"\"", "text += \"x\"", "text.length()")},
        {"a field", APPENDED("held := named{}", "held.name += \"x\"", "held.name.length()")},
        {"an element", APPENDED("texts := [\"\", \"\"]", "texts[1] += \"x\"", "texts[1].length()")},
        {"a fixed array's element", APPENDED("texts := [2]string{}", "texts[1] += \"x\"", "texts[1].length()")},
        {"an element's field", APPENDED("held := [named{}]", "held[0].name += \"x\"", "held[0].name.length()")},
        {"an element's field's element", APPENDED("held := [named { .names = [\"\"] }]", "held[0].names[0] += \"x\"", "held[0].names[0].length()")},
        {"an element of an element", APPENDED("texts := [[\"\"]]", "texts[0][0] += \"x\"", "texts[0][0].length()")},
        {"a variable, its piece from a call", APPENDED("text := \"\"", "text += piece(index)", "text.length()")},
        {"an element, its piece from a call", APPENDED("texts := [\"\"]", "texts[0] += piece(index)", "texts[0].length()")},
        {"an element's field, its piece from a call", APPENDED("held := [named{}]", "held[0].name += piece(index)", "held[0].name.length()")},
        {"a field, its piece from a call that may change it", APPENDED("held := named{}", "held.name += held.next()", "held.name.length()")},
        {"a variable, its piece from a call that replaces it", APPENDED("text := \"\"", "text += replace(&mutable text)", "text.length()")},
        {"a variable, by such a call and by a constant in turn", APPENDED("text := \"\"", "if index % 2 == 0 {\n            text += replace(&mutable text)\n        } else {\n            text += \"x\"\n        }", "text.length()")},
        {"an element's field, its piece from a call that may change it", APPENDED("held := [named{}]", "held[0].name += held[0].next()", "held[0].name.length()")},
    };
#undef APPENDED
#undef DECLARED
    for (uint32_t at = 0; at < 2 * PYCO_SCRIPT_COUNT_OF(ROWS); at++)
    {
        const row_t &row = ROWS[at / 2];
        bool optimized = at % 2 == 0;
        built_program_t built = {};
        bytecode::verified_program_t program = {};
        PYCO_SCRIPT_REQUIRE(context, generate_text(context, row.text, optimized, false, &built, &program));
        uint32_t main = function_named(&program, "appended");
        PYCO_SCRIPT_REQUIRE(context, main != UINT32_MAX);
        uint64_t calls[2] = {};
        bool ran = true;
        for (uint32_t run = 0; run < 2; run++)
        {
            core::tracking_allocator_t tracking = {.parent = context->allocator};
            vm::context_t machine = {};
            PYCO_SCRIPT_REQUIRE(context, vm::create({.allocator = core::allocator_of(&tracking), .recursion_limit = 0, .step_budget = 0, .register_capacity = 0, .relocate_at_every_call = false}, &machine));
            const uint64_t argument[1] = {run == 0 ? 2048u : 4096u};
            uint64_t result = 0;
            uint64_t before = core::allocation_count(&tracking);
            ran = ran && vm::run(&machine, &program, main, {argument, 1}, &result) == vm::ran_t::returned && result == argument[0];
            calls[run] = core::allocation_count(&tracking) - before;
            vm::destroy(&machine);
            core::destroy(&tracking);
        }
        if (!ran || calls[1] > calls[0] + 4)
        {
            printf("appends to %s, %s: ran %u, the allocator's calls %llu for 2048 and %llu for 4096\n", row.name, optimized ? "optimized" : "unoptimized", ran, static_cast<unsigned long long>(calls[0]), static_cast<unsigned long long>(calls[1]));
        }
        PYCO_SCRIPT_CHECK(context, ran && calls[1] <= calls[0] + 4);
        bytecode::destroy(&program);
        destroy(&built);
    }
}

void pushes_grow_their_room_by_doubling(test::context_t *context)
{
    // plans/005-data 06 R5: a `push` loop of n makes at most ceil(log2 n) + 2 of the allocator's calls past the same
    // loop of none, its storage's room doubling from 4 (`_grown`), for a scalar element and a record's. Counted, not
    // timed: the platform's realloc may grow a block in place, which hides the copies from a timed ladder (AQ135).
    // Room grown by the need alone would make n calls.
    const char *const texts[2] = {
        "pushed :: function(count int) int {\n    items := []int{}\n    for index in 0 ..< count {\n        items.push(index)\n    }\n    return items.length()\n}\n\n"
        "main :: function() int {\n    return pushed(3)\n}\n",
        "point :: struct { x int, y int }\n\npushed :: function(count int) int {\n    items := []point{}\n    for index in 0 ..< count {\n        items.push(point { .x = index })\n    }\n    return items.length()\n}\n\n"
        "main :: function() int {\n    return pushed(3)\n}\n",
    };
    const uint64_t counts[4] = {0, 1000, 4096, 100000};
    const uint64_t bounds[4] = {0, 12, 14, 19}; // ceil(log2 n) + 2
    for (uint32_t text = 0; text < 2; text++)
    {
        built_program_t built = {};
        bytecode::verified_program_t program = {};
        PYCO_SCRIPT_REQUIRE(context, generate_text(context, texts[text], true, false, &built, &program));
        uint32_t main = function_named(&program, "pushed");
        PYCO_SCRIPT_REQUIRE(context, main != UINT32_MAX);
        uint64_t calls[4] = {};
        bool ran = true;
        for (uint32_t run = 0; run < 4; run++)
        {
            core::tracking_allocator_t tracking = {.parent = context->allocator};
            vm::context_t machine = {};
            PYCO_SCRIPT_REQUIRE(context, vm::create({.allocator = core::allocator_of(&tracking), .recursion_limit = 0, .step_budget = 0, .register_capacity = 0, .relocate_at_every_call = false}, &machine));
            const uint64_t argument[1] = {counts[run]};
            uint64_t result = 0;
            uint64_t before = core::allocation_count(&tracking);
            ran = ran && vm::run(&machine, &program, main, {argument, 1}, &result) == vm::ran_t::returned && result == counts[run];
            calls[run] = core::allocation_count(&tracking) - before;
            vm::destroy(&machine);
            ran = ran && core::live_count(&tracking) == 0;
            core::destroy(&tracking);
        }
        for (uint32_t run = 1; run < 4; run++)
        {
            bool within = ran && calls[run] >= calls[0] && calls[run] - calls[0] <= bounds[run];
            if (!within)
            {
                printf("pushes of %s: ran %u, the allocator's calls %llu for %llu pushes, %llu for none\n", text == 0 ? "ints" : "points", ran, static_cast<unsigned long long>(calls[run]), static_cast<unsigned long long>(counts[run]),
                       static_cast<unsigned long long>(calls[0]));
            }
            PYCO_SCRIPT_CHECK(context, within);
        }
        bytecode::destroy(&program);
        destroy(&built);
    }
}

void reserves_at_the_bound_run_alike(test::context_t *context)
{
    // AQ485: `reserve`'s room is one rule the VM and the evaluator both call (core::array_room): the count asked, or
    // twice the present room when that is more, never past the most an array of its element holds. At the bound both
    // trap alike, allocating nothing: a count past the length's bound (2^31 - 1), and one past the bytes' bound of an
    // `int64` array (UINT32_MAX bytes); a reserve each of one more after pushes, within, runs alike too.
    const char *text = "reserved :: function(count int64) int {\n    items := []int64{}\n    items.push(1)\n    items.reserve(count)\n    for index in 0 ..< 9 {\n        items.reserve(items.length() + 1)\n        items.push(int64(index))\n    }\n"
                       "    return items.length()\n}\n\nmain :: function() int {\n    return reserved(3)\n}\n";
    built_program_t built = {};
    bytecode::verified_program_t program = {};
    PYCO_SCRIPT_REQUIRE(context, generate_text(context, text, true, false, &built, &program));
    uint32_t function = function_named(&program, "reserved");
    PYCO_SCRIPT_REQUIRE(context, function != UINT32_MAX);
    const evaluator::limits_t limits = {.recursion_limit = 16, .step_budget = 100000};
    const uint64_t most_bytes = (UINT32_MAX - sizeof(bytecode::array_header_t)) / 8;
    const uint64_t COUNTS[] = {2147483648ull, 2147483647ull, most_bytes + 1, 5, 2, 300000000};
    const bytecode::trap_t TRAPS[] = {bytecode::trap_t::out_of_memory, bytecode::trap_t::out_of_memory, bytecode::trap_t::out_of_memory, bytecode::trap_t::none, bytecode::trap_t::none, bytecode::trap_t::none};
    for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(COUNTS); index++)
    {
        // Within the bounds and past the run's cap (300,000,000 `int64`s): the evaluator takes the room asked, as the
        // VM does, so its run is refused at the cap, as the VM's is, never a trap a doubling past the bytes' bound
        // made.
        if (COUNTS[index] == 300000000)
        {
            const uint64_t argument[1] = {COUNTS[index]};
            core::tracking_allocator_t evaluated = {.parent = context->allocator, .limit_bytes = differential::RUN_BYTES_MOST};
            evaluator::outcome_t outcome = {.allocator = context->allocator};
            evaluator::ran_t ran = differential::run_evaluator(&evaluated, bytecode::program(&program), function, {argument, 1}, limits, &outcome, evaluator::mode_t::trusting);
            PYCO_SCRIPT_CHECK(context, ran == evaluator::ran_t::refused && core::past_limit(&evaluated) > 0);
            evaluator::destroy(&outcome);
            core::destroy(&evaluated);
            continue;
        }
        const uint64_t argument[1] = {COUNTS[index]};
        core::string_builder_t difference = {.bytes = {.allocator = context->allocator}};
        core::tracking_allocator_t evaluated = {.parent = context->allocator, .limit_bytes = differential::RUN_BYTES_MOST};
        evaluator::outcome_t outcome = {.allocator = context->allocator};
        evaluator::ran_t ran = differential::run_evaluator(&evaluated, bytecode::program(&program), function, {argument, 1}, limits, &outcome, evaluator::mode_t::trusting);
        bool alike = ran == evaluator::ran_t::ran && outcome.trap == TRAPS[index] && core::past_limit(&evaluated) == 0 &&
                     differential::vm_alike(context->allocator, &program, function, {argument, 1}, limits, &outcome, core::peak_bytes(&evaluated), &difference) == differential::compared_t::alike;
        if (!alike)
        {
            printf("a reserve of %llu: the evaluator ran %u, trap %u, past its cap %llu: %.*s\n", static_cast<unsigned long long>(COUNTS[index]), static_cast<uint32_t>(ran), static_cast<uint32_t>(outcome.trap),
                   static_cast<unsigned long long>(core::past_limit(&evaluated)), static_cast<int>(difference.bytes.count), difference.bytes.data);
            test::fail_at(context, __FILE__, __LINE__, "a reserve at the bound");
        }
        evaluator::destroy(&outcome);
        core::destroy(&evaluated);
        core::destroy(&difference.bytes);
    }
    bytecode::destroy(&program);
    destroy(&built);
}

void a_run_the_cap_ends_is_told_from_a_difference(test::context_t *context)
{
    // N16, AQ161: each run the fuzzes make holds at most RUN_BYTES_MOST live. A string doubled 40 times passes it: the
    // evaluator's run under the cap ends refused, its tracker past the limit; the VM's beside it is `capped`, which a
    // fuzz passes over; the VM's capped beside an evaluator whose peak stayed below a quarter of the cap is a
    // difference; and an out_of_memory its allocator's refusal caused, as a refusal sweep makes one, is `refused`,
    // neither passed over as the cap's nor compared as R1's (the spec suite's a_refused_judgement_is_no_mismatch).
    const char *text = "doubled :: function(count int) int {\n    text := \"x\"\n    for index in 0 ..< count {\n        text += text\n    }\n    return text.length()\n}\n\n"
                       "main :: function() int {\n    return doubled(3)\n}\n";
    built_program_t built = {};
    bytecode::verified_program_t program = {};
    PYCO_SCRIPT_REQUIRE(context, generate_text(context, text, true, false, &built, &program));
    uint32_t function = function_named(&program, "doubled");
    PYCO_SCRIPT_REQUIRE(context, function != UINT32_MAX);
    const evaluator::limits_t limits = {.recursion_limit = 16, .step_budget = 100000};
    const uint64_t past[1] = {40};
    core::string_builder_t difference = {.bytes = {.allocator = context->allocator}};
    core::tracking_allocator_t evaluated = {.parent = context->allocator, .limit_bytes = differential::RUN_BYTES_MOST};
    evaluator::outcome_t outcome = {.allocator = context->allocator};
    evaluator::ran_t ran = differential::run_evaluator(&evaluated, bytecode::program(&program), function, {past, 1}, limits, &outcome, evaluator::mode_t::trusting);
    PYCO_SCRIPT_CHECK(context, ran == evaluator::ran_t::refused && core::past_limit(&evaluated) > 0 && core::peak_bytes(&evaluated) >= differential::CAPPED_PEAK_LEAST);
    differential::compared_t capped = differential::vm_alike(context->allocator, &program, function, {past, 1}, limits, &outcome, core::peak_bytes(&evaluated), &difference);
    differential::compared_t unexplained = differential::vm_alike(context->allocator, &program, function, {past, 1}, limits, &outcome, differential::CAPPED_PEAK_LEAST - 1, &difference);
    PYCO_SCRIPT_CHECK(context, capped == differential::compared_t::capped && unexplained == differential::compared_t::different);
    evaluator::destroy(&outcome);
    core::destroy(&evaluated);
    // Three doublings return 8; each allocation of vm_alike's refused in turn, the VM's context's, its stacks' and its
    // run's strings' among them, until the run needs no more, which then runs alike: every one ends `refused`, none a
    // difference (DA19: the context's own refusal alone hid a compared one).
    const uint64_t few[1] = {3};
    evaluator::outcome_t returned = {.allocator = context->allocator};
    PYCO_SCRIPT_REQUIRE(context, evaluator::run(bytecode::program(&program), function, {few, 1}, limits, &returned, evaluator::mode_t::trusting) == evaluator::ran_t::ran && returned.trap == bytecode::trap_t::none);
    bool compared = true;
    for (uint64_t refused = 1; refused < 4096 && compared; refused++)
    {
        core::tracking_allocator_t refusing = {.parent = context->allocator, .fail_at = refused};
        core::clear(&difference);
        differential::compared_t ended = differential::vm_alike(core::allocator_of(&refusing), &program, function, {few, 1}, limits, &returned, 0, &difference);
        bool reached = refused <= core::allocation_count(&refusing);
        compared = reached ? ended == differential::compared_t::refused && difference.bytes.count == 0 : ended == differential::compared_t::alike;
        if (!compared)
        {
            printf("refusing allocation %llu of %llu: ended %u, reached %u: %.*s\n", static_cast<unsigned long long>(refused), static_cast<unsigned long long>(core::allocation_count(&refusing)), static_cast<uint32_t>(ended), reached, static_cast<int>(difference.bytes.count), difference.bytes.data);
        }
        refusing.fail_at = 0;
        core::destroy(&refusing);
        if (!reached)
        {
            break;
        }
    }
    if (capped != differential::compared_t::capped || !compared)
    {
        printf("the run's cap: capped %u, unexplained %u, an out_of_memory of the allocator's refused %u: %.*s\n", static_cast<uint32_t>(capped), static_cast<uint32_t>(unexplained), compared, static_cast<int>(difference.bytes.count), difference.bytes.data);
    }
    PYCO_SCRIPT_CHECK(context, compared);
    evaluator::destroy(&returned);
    core::destroy(&difference.bytes);
    bytecode::destroy(&program);
    destroy(&built);
}

void a_run_the_work_ends_is_told_from_a_difference(test::context_t *context)
{
    // AQ200: each side of a fuzz input counts the bytes its runs make over the input, and past its limit refuses the
    // allocation. A wide `text` grown each step and appended whole into an emptied string makes them under the budget
    // and the live cap. Under the bound the runs compare alike; with the evaluator's side small its run ends refused at
    // the allocation that crosses it, the work's and not the live cap's, and a later run that makes no string still
    // runs; with the VM's side small the VM's runs are `work_capped`, which a fuzz passes over, unless the VM's run
    // made more than WORK_RUN_TIMES times what the evaluator's run of it made, a difference (AQ293).
    const char *text = "wide :: function(count int) int {\n    s := \"\"\n    t := \"\"\n    for index in 0 ..< count {\n        s += \"{index:4096}\"\n        t = \"\"\n        t += s\n    }\n    return t.length()\n}\n\n"
                       "main :: function() int {\n    return wide(3)\n}\n";
    built_program_t built = {};
    bytecode::verified_program_t program = {};
    PYCO_SCRIPT_REQUIRE(context, generate_text(context, text, true, false, &built, &program));
    uint32_t function = function_named(&program, "wide");
    PYCO_SCRIPT_REQUIRE(context, function != UINT32_MAX);
    const evaluator::limits_t limits = {.recursion_limit = 16, .step_budget = 100000};
    const uint64_t steps[1] = {200};
    const uint64_t none[1] = {0};
    constexpr uint64_t SMALL = uint64_t{4} << 20;
    core::string_builder_t difference = {.bytes = {.allocator = context->allocator}};
    // Under the bound: alike, the evaluator's side past what a small side holds.
    differential::input_work_t work = differential::input_work();
    differential::work_allocator_t evaluator_work = {.parent = context->allocator, .work = &work.evaluator, .view = {}};
    core::tracking_allocator_t evaluated = {.parent = differential::working(&evaluator_work), .limit_bytes = differential::RUN_BYTES_MOST};
    evaluator::outcome_t outcome = {.allocator = context->allocator};
    evaluator::ran_t ran = differential::run_evaluator(&evaluated, bytecode::program(&program), function, {steps, 1}, limits, &outcome, evaluator::mode_t::trusting);
    bool under = ran == evaluator::ran_t::ran && outcome.trap == bytecode::trap_t::none && !work.evaluator.refused && work.evaluator.made > 4 * SMALL;
    differential::compared_t alike = under ? differential::vm_alike(context->allocator, &program, function, {steps, 1}, limits, &outcome, core::peak_bytes(&evaluated), &difference, &work) : differential::compared_t::refused;
    // The VM's side small: work_capped beside an evaluator's side that made the bytes, a difference beside one that
    // made under a quarter of its limit.
    differential::input_work_t vm_small = {.evaluator = work.evaluator, .vm = {.limit = SMALL, .made = 0, .refused = false}, .interpreter = work.interpreter};
    // The evaluator's run made what its side made (one run); judged against it, the VM's capped run is within
    // WORK_RUN_TIMES of it, and against an evaluator's run of a sixty-fourth of SMALL it is past it.
    uint64_t evaluator_made = work.evaluator.made;
    differential::compared_t worked = under ? differential::vm_alike(context->allocator, &program, function, {steps, 1}, limits, &outcome, core::peak_bytes(&evaluated), &difference, &vm_small, evaluator_made) : differential::compared_t::refused;
    differential::input_work_t unexplained_work = {.evaluator = {.limit = differential::work_bytes(), .made = 0, .refused = false}, .vm = {.limit = SMALL, .made = 0, .refused = false}, .interpreter = work.interpreter};
    core::clear(&difference);
    differential::compared_t unexplained = under ? differential::vm_alike(context->allocator, &program, function, {steps, 1}, limits, &outcome, core::peak_bytes(&evaluated), &difference, &unexplained_work, SMALL / (4 * differential::WORK_RUN_TIMES))
                                                 : differential::compared_t::refused;
    // AQ296: a run under the cap is judged too: against an evaluator's run of the floor, the VM's whole run is past
    // WORK_RUN_TIMES times it, a difference with no cap met.
    differential::input_work_t roomy = {.evaluator = work.evaluator, .vm = {.limit = differential::work_bytes(), .made = 0, .refused = false}, .interpreter = work.interpreter};
    core::clear(&difference);
    differential::compared_t past = under ? differential::vm_alike(context->allocator, &program, function, {steps, 1}, limits, &outcome, core::peak_bytes(&evaluated), &difference, &roomy, differential::WORK_RATIO_FLOOR)
                                          : differential::compared_t::refused;
    bool uncapped = !roomy.vm.refused;
    evaluator::destroy(&outcome);
    core::destroy(&evaluated);
    // The evaluator's side small: refused at the crossing allocation, by the work and not the cap; then a run that
    // makes the bytes again is refused, the count never past its limit, and one that makes only its machine's tables,
    // which fit what is left, runs.
    differential::input_work_t small = {.evaluator = {.limit = SMALL, .made = 0, .refused = false}, .vm = {.limit = SMALL, .made = 0, .refused = false}, .interpreter = work.interpreter};
    differential::work_allocator_t small_work = {.parent = context->allocator, .work = &small.evaluator, .view = {}};
    core::tracking_allocator_t cut = {.parent = differential::working(&small_work), .limit_bytes = differential::RUN_BYTES_MOST};
    evaluator::outcome_t cut_outcome = {.allocator = context->allocator};
    ran = differential::run_evaluator(&cut, bytecode::program(&program), function, {steps, 1}, limits, &cut_outcome, evaluator::mode_t::trusting);
    bool refused = ran == evaluator::ran_t::refused && small.evaluator.refused && core::past_limit(&cut) == 0 && small.evaluator.made <= SMALL;
    evaluator::destroy(&cut_outcome);
    core::destroy(&cut);
    core::tracking_allocator_t again = {.parent = differential::working(&small_work), .limit_bytes = differential::RUN_BYTES_MOST};
    evaluator::outcome_t again_outcome = {.allocator = context->allocator};
    uint64_t made = small.evaluator.made;
    bool spent = differential::run_evaluator(&again, bytecode::program(&program), function, {steps, 1}, limits, &again_outcome, evaluator::mode_t::trusting) == evaluator::ran_t::refused && small.evaluator.made >= made &&
                 small.evaluator.made <= SMALL;
    evaluator::destroy(&again_outcome);
    core::destroy(&again);
    core::tracking_allocator_t idle = {.parent = differential::working(&small_work), .limit_bytes = differential::RUN_BYTES_MOST};
    evaluator::outcome_t idle_outcome = {.allocator = context->allocator};
    bool runs = differential::run_evaluator(&idle, bytecode::program(&program), function, {none, 1}, limits, &idle_outcome, evaluator::mode_t::trusting) == evaluator::ran_t::ran && idle_outcome.trap == bytecode::trap_t::none;
    evaluator::destroy(&idle_outcome);
    core::destroy(&idle);
    if (!under || alike != differential::compared_t::alike || worked != differential::compared_t::work_capped || unexplained != differential::compared_t::different || past != differential::compared_t::different || !uncapped || !refused ||
        !spent || !runs)
    {
        printf("the input's work: under %u (made %llu), alike %u, worked %u, unexplained %u, refused %u (made %llu), spent %u, runs %u: %.*s\n", under, static_cast<unsigned long long>(work.evaluator.made), static_cast<uint32_t>(alike), static_cast<uint32_t>(worked),
               static_cast<uint32_t>(unexplained), refused, static_cast<unsigned long long>(small.evaluator.made), spent, runs, static_cast<int>(difference.bytes.count), difference.bytes.data);
    }
    PYCO_SCRIPT_CHECK(context, under && alike == differential::compared_t::alike && worked == differential::compared_t::work_capped && unexplained == differential::compared_t::different);
    PYCO_SCRIPT_CHECK(context, past == differential::compared_t::different && uncapped); // AQ296
    PYCO_SCRIPT_CHECK(context, refused && spent && runs);
    core::destroy(&difference.bytes);
    bytecode::destroy(&program);
    destroy(&built);
}

void an_empty_optional_string_constant_keeps_its_word_zero(test::context_t *context)
{
    // AQ157, AQ152's skip by a white-box row: an empty `?string` of a struct constant names the program's string 0 by
    // its zero, and copied into a result area its string word stays 0 on the VM and on the evaluator, with and without
    // debug info. The differential reads no absent optional's value (record_leaves), so only the area's bytes show it.
    for (uint32_t debug = 0; debug < 2; debug++)
    {
        bytecode::verified_program_t program = {};
        PYCO_SCRIPT_REQUIRE(context, verify_hand(context->allocator, EMPTY_STRING_FUNCTIONS, 1, debug == 1, &program, &EMPTY_STRING_MEMORY));
        // A valid empty value, as the API's zeroed areas are, its padding past the presence byte marked, which the
        // constant's copy writes whole, so a copy that never ran fails too.
        alignas(8) uint8_t area[16] = {};
        memset(area + 9, 0xAB, sizeof(area) - 9);
        vm::context_t machine = {};
        PYCO_SCRIPT_REQUIRE(context, vm::create({.allocator = context->allocator, .recursion_limit = 0, .step_budget = 0, .register_capacity = 0, .relocate_at_every_call = false}, &machine));
        const uint64_t arguments[1] = {reinterpret_cast<uint64_t>(area)};
        uint64_t results[1] = {};
        bool ran = vm::run(&machine, &program, 0, {arguments, 1}, results) == vm::ran_t::returned;
        uint64_t word = 0;
        memcpy(&word, area, sizeof(word));
        bool padding = true;
        for (uint32_t at = 9; at < sizeof(area); at++)
        {
            padding = padding && area[at] == 0;
        }
        PYCO_SCRIPT_CHECK(context, ran && word == 0 && area[8] == 0 && padding);
        vm::release_area(&machine, 2, area);
        vm::destroy(&machine);
        evaluator::outcome_t outcome = {.allocator = context->allocator};
        bool evaluated = evaluator::run(bytecode::program(&program), 0, {arguments, 1}, {.recursion_limit = 16, .step_budget = 100}, &outcome, evaluator::mode_t::trusting) == evaluator::ran_t::ran && outcome.trap == bytecode::trap_t::none &&
                         outcome.areas.count >= 16;
        uint64_t evaluated_word = 1;
        if (evaluated)
        {
            memcpy(&evaluated_word, outcome.areas.data, sizeof(evaluated_word));
        }
        PYCO_SCRIPT_CHECK(context, evaluated && evaluated_word == 0 && outcome.areas.data[8] == 0);
        if (!ran || word != 0 || !evaluated || evaluated_word != 0)
        {
            printf("an empty ?string constant (debug %u): the VM ran %u, its word %llx; the evaluator ran %u, its word %llx\n", debug, ran, static_cast<unsigned long long>(word), evaluated, static_cast<unsigned long long>(evaluated_word));
        }
        evaluator::destroy(&outcome);
        bytecode::destroy(&program);
    }
}

void an_empty_optional_string_in_a_program_array_keeps_its_word_zero(test::context_t *context)
{
    // AQ164, the verifier's own skip by a white-box row: a program array's element holding an empty `?string`, a
    // `[]?string`'s and a holder struct's beside an int32, names the program's string 0 by its zero; the verified copy
    // keeps its word 0, so copied into the result areas the words are 0 on the VM and on the evaluator, with and
    // without debug info, the holder's int32 7 showing the copy ran.
    for (uint32_t debug = 0; debug < 2; debug++)
    {
        bytecode::verified_program_t program = {};
        PYCO_SCRIPT_REQUIRE(context, verify_hand(context->allocator, ARRAY_STRING_FUNCTIONS, 1, debug == 1, &program, &ARRAY_STRING_MEMORY));
        alignas(8) uint8_t first[16] = {};
        alignas(8) uint8_t second[24] = {};
        vm::context_t machine = {};
        PYCO_SCRIPT_REQUIRE(context, vm::create({.allocator = context->allocator, .recursion_limit = 0, .step_budget = 0, .register_capacity = 0, .relocate_at_every_call = false}, &machine));
        const uint64_t arguments[2] = {reinterpret_cast<uint64_t>(first), reinterpret_cast<uint64_t>(second)};
        uint64_t results[1] = {};
        bool ran = vm::run(&machine, &program, 0, {arguments, 2}, results) == vm::ran_t::returned;
        uint64_t words[2] = {};
        memcpy(&words[0], first, sizeof(uint64_t));
        memcpy(&words[1], second, sizeof(uint64_t));
        int32_t count = 0;
        memcpy(&count, second + 16, sizeof(count));
        PYCO_SCRIPT_CHECK(context, ran && words[0] == 0 && words[1] == 0 && first[8] == 0 && second[8] == 0 && count == 7);
        vm::release_area(&machine, 2, first);
        vm::release_area(&machine, 4, second);
        vm::destroy(&machine);
        evaluator::outcome_t outcome = {.allocator = context->allocator};
        bool evaluated = evaluator::run(bytecode::program(&program), 0, {arguments, 2}, {.recursion_limit = 16, .step_budget = 100}, &outcome, evaluator::mode_t::trusting) == evaluator::ran_t::ran && outcome.trap == bytecode::trap_t::none &&
                         outcome.areas.count >= 40;
        uint64_t evaluated_words[2] = {1, 1};
        int32_t evaluated_count = 0;
        if (evaluated)
        {
            memcpy(&evaluated_words[0], outcome.areas.data, sizeof(uint64_t));
            memcpy(&evaluated_words[1], outcome.areas.data + 16, sizeof(uint64_t));
            memcpy(&evaluated_count, outcome.areas.data + 32, sizeof(evaluated_count));
        }
        PYCO_SCRIPT_CHECK(context, evaluated && evaluated_words[0] == 0 && evaluated_words[1] == 0 && evaluated_count == 7);
        if (!ran || words[0] != 0 || words[1] != 0 || count != 7 || !evaluated || evaluated_words[0] != 0 || evaluated_words[1] != 0 || evaluated_count != 7)
        {
            printf("an empty ?string in a program array (debug %u): the VM ran %u, its words %llx %llx, its count %d; the evaluator ran %u, its words %llx %llx, its count %d\n", debug, ran,
                   static_cast<unsigned long long>(words[0]), static_cast<unsigned long long>(words[1]), count, evaluated, static_cast<unsigned long long>(evaluated_words[0]), static_cast<unsigned long long>(evaluated_words[1]),
                   evaluated_count);
        }
        evaluator::destroy(&outcome);
        bytecode::destroy(&program);
    }
}

void a_counted_slot_reads_zero_at_every_entry(test::context_t *context)
{
    // R41 (plans/005-data 06): every entry zeroes the counted run whole, so a string slot nothing has written reads as
    // "": `read` returns its length, 0, entered by the host and by `caller`'s call; then again after `fill`, whose
    // frame held "ab" in the same slot when it trapped; in both stack modes, the VM and the evaluator, which checks
    // every read against the slots written, alike.
    using bytecode::instruction_t;
    using bytecode::opcode_t;
    using bytecode::type_t;
    const hand_record_t records[] = {{{nullptr, 0}, bytecode::record_kind_t::string}};
    const core::string_view_t strings[] = {core::text("ab"), core::text("")};
    const uint8_t ab[] = {1, 0, 0, 0, 0, 0, 0, 0};
    const hand_constant_t constants[] = {{0, {ab, 8}, {}}};
    const hand_memory_t memory = {{records, 1}, {constants, 1}, {strings, 2}, {}, {}, {}};
    const instruction_t read[] = {
        {.opcode = opcode_t::address_of, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::string_length, .a = 1, .b = 0, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::return_values, .a = 1, .b = 1, .c = 0, .d = 0, .word = 0},
    };
    const instruction_t caller[] = {
        {.opcode = opcode_t::call, .a = 0, .b = 0, .c = 1, .d = 0, .word = 0},
        {.opcode = opcode_t::return_values, .a = 0, .b = 1, .c = 0, .d = 0, .word = 0},
    };
    const instruction_t fill[] = {
        {.opcode = opcode_t::address_of, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::copy_constant, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::trap, .a = static_cast<uint8_t>(bytecode::trap_t::assertion_failed), .b = 0, .c = 0, .d = 0, .word = 0},
    };
    // A move leaves its source zero (05's R3), which R41's data-flow counts on: "ab" moved from s0 to s1, so s0 reads
    // as "" and s1 as "ab": (0, 2).
    const instruction_t moved[] = {
        {.opcode = opcode_t::address_of, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::address_of, .a = 1, .b = 0, .c = 0, .d = 0, .word = 8},
        {.opcode = opcode_t::copy_constant, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::move_record, .a = 1, .b = 0, .c = 0, .d = 0, .word = 0u << 8},
        {.opcode = opcode_t::string_length, .a = 2, .b = 0, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::string_length, .a = 3, .b = 1, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::return_values, .a = 2, .b = 2, .c = 0, .d = 0, .word = 0},
    };
    const type_t INT32_ONLY[] = {type_t::int32};
    const type_t INT32_TWO[] = {type_t::int32, type_t::int32};
    const bytecode::slot_t string_slot[] = {{bytecode::slot_kind_t::memory, 0, 0}};
    const bytecode::slot_t string_slots[] = {{bytecode::slot_kind_t::memory, 0, 0}, {bytecode::slot_kind_t::memory, 0, 8}};
    const hand_function_t functions[] = {
        {.name = "read", .parameters = {}, .results = {INT32_ONLY, 1}, .write_back_count = 0, .frame_size = 2, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {read, PYCO_SCRIPT_COUNT_OF(read)},
         .name_range = {}, .modes = {}, .slots = {string_slot, 1}, .memory_size = 8, .counted_first = 0, .counted_count = 1},
        {.name = "caller", .parameters = {}, .results = {INT32_ONLY, 1}, .write_back_count = 0, .frame_size = 1, .constants = {}, .table = {}, .table_low = 0, .table_default = 0,
         .code = {caller, PYCO_SCRIPT_COUNT_OF(caller)}, .name_range = {}},
        {.name = "fill", .parameters = {}, .results = {}, .write_back_count = 0, .frame_size = 1, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {fill, PYCO_SCRIPT_COUNT_OF(fill)},
         .name_range = {}, .modes = {}, .slots = {string_slot, 1}, .memory_size = 8, .counted_first = 0, .counted_count = 1},
        {.name = "moved", .parameters = {}, .results = {INT32_TWO, 2}, .write_back_count = 0, .frame_size = 4, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {moved, PYCO_SCRIPT_COUNT_OF(moved)},
         .name_range = {}, .modes = {}, .slots = {string_slots, 2}, .memory_size = 16, .counted_first = 0, .counted_count = 2},
    };
    const evaluator::limits_t limits = {.recursion_limit = 64, .step_budget = 1000};
    bytecode::verified_program_t program = {};
    PYCO_SCRIPT_REQUIRE(context, verify_hand(context->allocator, functions, 4, false, &program, &memory));
    PYCO_SCRIPT_CHECK(context, vm_runs_alike(context, &program, 0, {}, limits, "a counted slot read at the host's entry"));
    PYCO_SCRIPT_CHECK(context, vm_runs_alike(context, &program, 1, {}, limits, "a counted slot read at a call's entry"));
    PYCO_SCRIPT_CHECK(context, vm_runs_alike(context, &program, 3, {}, limits, "a move's source read after it"));
    {
        evaluator::outcome_t outcome = {.allocator = context->allocator};
        evaluator::ran_t ran = evaluator::run(bytecode::program(&program), 3, {}, limits, &outcome, evaluator::mode_t::checking);
        bool held = ran == evaluator::ran_t::ran && outcome.broken == evaluator::assumption_t::none && outcome.results.count == 2 && outcome.results.data[0] == 0 && outcome.results.data[1] == 2;
        PYCO_SCRIPT_CHECK(context, held);
        evaluator::destroy(&outcome);
        vm::context_t machine = {};
        PYCO_SCRIPT_REQUIRE(context, vm::create({.allocator = context->allocator, .recursion_limit = 64, .step_budget = 0, .register_capacity = 0, .relocate_at_every_call = false}, &machine));
        uint64_t results[2] = {99, 99};
        bool moved_held = vm::run(&machine, &program, 3, {}, results) == vm::ran_t::returned && results[0] == 0 && results[1] == 2;
        if (!held || !moved_held)
        {
            printf("a move's source: the evaluator %u, the VM (%llu, %llu)\n", held ? 1u : 0u, static_cast<unsigned long long>(results[0]), static_cast<unsigned long long>(results[1]));
        }
        PYCO_SCRIPT_CHECK(context, moved_held);
        vm::destroy(&machine);
    }
    for (uint32_t function = 0; function < 2; function++)
    {
        evaluator::outcome_t outcome = {.allocator = context->allocator};
        evaluator::ran_t ran = evaluator::run(bytecode::program(&program), function, {}, limits, &outcome, evaluator::mode_t::checking);
        bool held = ran == evaluator::ran_t::ran && outcome.broken == evaluator::assumption_t::none && outcome.trap == bytecode::trap_t::none && outcome.results.count == 1 && outcome.results.data[0] == 0;
        if (!held)
        {
            printf("the evaluator, function %u: ran %u, broken %u, trap %u\n", function, static_cast<uint32_t>(ran), static_cast<uint32_t>(outcome.broken), static_cast<uint32_t>(outcome.trap));
        }
        PYCO_SCRIPT_CHECK(context, held);
        evaluator::destroy(&outcome);
    }
    for (uint32_t relocating = 0; relocating < 2; relocating++)
    {
        vm::context_t machine = {};
        PYCO_SCRIPT_REQUIRE(context, vm::create({.allocator = context->allocator, .recursion_limit = 64, .step_budget = 0, .register_capacity = 0, .relocate_at_every_call = relocating == 1}, &machine));
        uint64_t result = 99;
        bool trapped = vm::run(&machine, &program, 2, {}, &result) == vm::ran_t::trapped;
        uint64_t by_host = 99;
        uint64_t by_call = 99;
        bool reads = vm::run(&machine, &program, 0, {}, &by_host) == vm::ran_t::returned && vm::run(&machine, &program, 1, {}, &by_call) == vm::ran_t::returned;
        bool held = trapped && reads && by_host == 0 && by_call == 0;
        if (!held)
        {
            printf("after a trap with the slot full, relocating %u: trapped %u, read %u, %llu by the host, %llu by a call\n", relocating, trapped ? 1u : 0u, reads ? 1u : 0u, static_cast<unsigned long long>(by_host),
                   static_cast<unsigned long long>(by_call));
        }
        PYCO_SCRIPT_CHECK(context, held);
        vm::destroy(&machine);
    }
    bytecode::destroy(&program);
}

void a_constants_place_is_read_in_place(test::context_t *context)
{
    // R41 (plans/005-data 06) and R16 (plans/006-abstraction 05): `constant_address` gives a program constant's place,
    // a read-only reference, which every reading row takes as it takes a slot's: "héllo"'s length (6), [1, 2, 3]'s
    // (3), the string copied out of it and appended to with it (12 bytes), and compared with that (true); then of a
    // struct, { "héllo", 7 }, its string through its field's reference (6) and its int32 (7); and of a [2]point,
    // [1, 2] and [3, 4], the second element's second field (4) through the element's reference. Twice on the VM in both
    // stack modes, the places' bytes unchanged after; and the evaluator in checking mode alike. A constant with nothing
    // counted in it stands in the block itself, one with a string or an array has a copy with its words translated,
    // aligned as its record, and one that no `constant_address` names has none. With the address sanitizer the first
    // has a copy too, and every place is open to its last byte and closed on both sides of it (R16's ruling 9), for as
    // many bytes after it as it holds, so a read past a constant stops the program and finds no other constant's bytes.
    using bytecode::instruction_t;
    using bytecode::opcode_t;
    using bytecode::type_t;
    constexpr uint8_t INT32 = static_cast<uint8_t>(type_t::int32);
    constexpr uint32_t CONSTANTS = 5;
    const uint32_t INT32_ELEMENT[] = {static_cast<uint32_t>(type_t::int32)};
    const uint32_t NAMED_FIELDS[] = {bytecode::RECORD_BASE + 0, static_cast<uint32_t>(type_t::int32)};
    const uint32_t POINT_FIELDS[] = {static_cast<uint32_t>(type_t::int32), static_cast<uint32_t>(type_t::int32)};
    const uint32_t POINT_ELEMENT[] = {bytecode::RECORD_BASE + 3};
    const hand_record_t records[] = {
        {{nullptr, 0}, bytecode::record_kind_t::string}, {{INT32_ELEMENT, 1}, bytecode::record_kind_t::array}, {{NAMED_FIELDS, 2}}, {{POINT_FIELDS, 2}}, {{POINT_ELEMENT, 1}, bytecode::record_kind_t::fixed, 2},
    };
    const core::string_view_t strings[] = {core::text("h\xc3\xa9llo"), core::text("")};
    const uint8_t INT32_BYTES[] = {1, 0, 0, 0, 2, 0, 0, 0, 3, 0, 0, 0};
    const hand_array_t arrays[] = {{static_cast<uint32_t>(type_t::int32), 3, {INT32_BYTES, 12}}};
    const uint8_t first[] = {1, 0, 0, 0, 0, 0, 0, 0}; // string 0, array 0: each index plus 1
    const uint8_t named[] = {1, 0, 0, 0, 0, 0, 0, 0, 7, 0, 0, 0, 0, 0, 0, 0};
    const uint8_t unread[] = {1, 0, 0, 0, 0, 0, 0, 0, 8, 0, 0, 0, 0, 0, 0, 0};
    const uint8_t points[] = {1, 0, 0, 0, 2, 0, 0, 0, 3, 0, 0, 0, 4, 0, 0, 0};
    const hand_constant_t constants[CONSTANTS] = {{0, {first, 8}, {}}, {1, {first, 8}, {}}, {2, {named, 16}, {}}, {4, {points, 16}, {}}, {2, {unread, 16}, {}}};
    const hand_memory_t memory = {{records, 5}, {constants, CONSTANTS}, {strings, 2}, {}, {}, {arrays, 1}};
    const instruction_t read[] = {
        {.opcode = opcode_t::constant_address, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::string_length, .a = 10, .b = 0, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::constant_address, .a = 1, .b = 0, .c = 0, .d = 0, .word = 1},
        {.opcode = opcode_t::array_length, .a = 11, .b = 1, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::address_of, .a = 2, .b = 0, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::copy, .a = 2, .b = 0, .c = 0, .d = 0, .word = 0u << 8},
        {.opcode = opcode_t::string_append, .a = 2, .b = 0, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::string_length, .a = 12, .b = 2, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::string_compare, .a = 13, .b = 0, .c = 2, .d = 0, .word = static_cast<uint32_t>(bytecode::string_condition_t::less) << 8},
        {.opcode = opcode_t::constant_address, .a = 3, .b = 0, .c = 0, .d = 0, .word = 2},
        {.opcode = opcode_t::address_field, .a = 4, .b = 3, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::string_length, .a = 14, .b = 4, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::load_through, .a = 15, .b = 3, .c = INT32, .d = 0, .word = 8},
        {.opcode = opcode_t::constant_address, .a = 5, .b = 0, .c = 0, .d = 0, .word = 3},
        {.opcode = opcode_t::load_immediate, .a = 6, .b = INT32, .c = 0, .d = 0, .word = 1},
        {.opcode = opcode_t::fixed_element, .a = 7, .b = 5, .c = 6, .d = 0, .word = 4u << 8},
        {.opcode = opcode_t::load_through, .a = 16, .b = 7, .c = INT32, .d = 0, .word = 4},
        {.opcode = opcode_t::return_values, .a = 10, .b = 7, .c = 0, .d = 0, .word = 0},
    };
    const type_t RESULTS[] = {type_t::int32, type_t::int32, type_t::int32, type_t::boolean, type_t::int32, type_t::int32, type_t::int32};
    const uint64_t EXPECTED[] = {6, 3, 12, 1, 6, 7, 4};
    constexpr uint32_t GIVEN = PYCO_SCRIPT_COUNT_OF(EXPECTED);
    const bytecode::slot_t slots[] = {{bytecode::slot_kind_t::memory, 0, 0}};
    const hand_function_t functions[] = {
        {.name = "read", .parameters = {}, .results = {RESULTS, GIVEN}, .write_back_count = 0, .frame_size = 17, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {read, PYCO_SCRIPT_COUNT_OF(read)},
         .name_range = {}, .modes = {}, .slots = {slots, 1}, .memory_size = 8, .counted_first = 0, .counted_count = 1},
    };
    const evaluator::limits_t limits = {.recursion_limit = 16, .step_budget = 1000};
    bytecode::verified_program_t program = {};
    PYCO_SCRIPT_REQUIRE(context, verify_hand(context->allocator, functions, 1, false, &program, &memory));
    PYCO_SCRIPT_CHECK(context, vm_runs_alike(context, &program, 0, {}, limits, "a constant read in place"));
    const uint8_t *places[CONSTANTS] = {};
    uint64_t before[CONSTANTS][2] = {};
    for (uint32_t constant = 0; constant < CONSTANTS; constant++)
    {
        places[constant] = bytecode::constant_place(&program, constant);
        core::view_t<const uint8_t> bytes = bytecode::memory_constant(bytecode::program(&program), constant).bytes;
        bool counted = constant != 3;
        bool held = constant == 4 ? places[constant] == nullptr : places[constant] != nullptr && (places[constant] == bytes.data) == (!counted && !PYCO_SCRIPT_ADDRESS_SANITIZED) && reinterpret_cast<uintptr_t>(places[constant]) % (counted ? 8 : 4) == 0;
        if (!held)
        {
            printf("constant %u's place: %p, its bytes at %p\n", constant, static_cast<const void *>(places[constant]), static_cast<const void *>(bytes.data));
        }
        PYCO_SCRIPT_REQUIRE(context, held);
        bool apart = places[constant] == nullptr || (test::open_bytes(places[constant], 2 * bytes.count, bytes.count) == bytes.count && test::closed(places[constant] - 8, 8) && test::closed(places[constant] + bytes.count, bytes.count));
        if (!apart)
        {
            printf("constant %u's place is not closed around its %u bytes\n", constant, bytes.count);
        }
        PYCO_SCRIPT_CHECK(context, apart);
        for (uint32_t word = 0; word < bytes.count / 8 && places[constant] != nullptr; word++)
        {
            memcpy(&before[constant][word], places[constant] + 8 * word, sizeof(uint64_t));
        }
    }
    for (uint32_t relocating = 0; relocating < 2; relocating++)
    {
        vm::context_t machine = {};
        PYCO_SCRIPT_REQUIRE(context, vm::create({.allocator = context->allocator, .recursion_limit = 16, .step_budget = 0, .register_capacity = 0, .relocate_at_every_call = relocating == 1}, &machine));
        for (uint32_t run = 0; run < 2; run++)
        {
            uint64_t results[GIVEN] = {99, 99, 99, 99, 99, 99, 99};
            bool returned = vm::run(&machine, &program, 0, {}, results) == vm::ran_t::returned;
            PYCO_SCRIPT_CHECK(context, returned);
            for (uint32_t result = 0; result < GIVEN; result++)
            {
                if (results[result] != EXPECTED[result])
                {
                    printf("a constant read in place, relocating %u, run %u: result %u is %llu\n", relocating, run, result, static_cast<unsigned long long>(results[result]));
                }
                PYCO_SCRIPT_CHECK(context, results[result] == EXPECTED[result]);
            }
        }
        vm::destroy(&machine);
    }
    for (uint32_t constant = 0; constant < CONSTANTS - 1; constant++)
    {
        PYCO_SCRIPT_CHECK(context, memcmp(before[constant], places[constant], constant < 2 ? 8 : 16) == 0);
    }
    evaluator::outcome_t outcome = {.allocator = context->allocator};
    evaluator::ran_t ran = evaluator::run(bytecode::program(&program), 0, {}, limits, &outcome, evaluator::mode_t::checking);
    bool held = ran == evaluator::ran_t::ran && outcome.broken == evaluator::assumption_t::none && outcome.trap == bytecode::trap_t::none && outcome.results.count == GIVEN;
    for (uint32_t result = 0; result < GIVEN && held; result++)
    {
        held = outcome.results.data[result] == EXPECTED[result];
    }
    if (!held)
    {
        printf("a constant read in place, the evaluator: ran %u, broken %u, trap %u\n", static_cast<uint32_t>(ran), static_cast<uint32_t>(outcome.broken), static_cast<uint32_t>(outcome.trap));
    }
    PYCO_SCRIPT_CHECK(context, held);
    evaluator::destroy(&outcome);
    bytecode::destroy(&program);
    // Destroyed, the program gives its allocator the copies back open, the room between them too: an arena keeps each
    // block as it was given back.
    alignas(16) static uint8_t buffer[1u << 20];
    arena_t arena = {};
    initialize(&arena, buffer, sizeof(buffer));
    PYCO_SCRIPT_REQUIRE(context, verify_hand(allocator_of(&arena), functions, 1, false, &program, &memory));
    PYCO_SCRIPT_CHECK(context, !PYCO_SCRIPT_ADDRESS_SANITIZED || test::open_bytes(buffer, sizeof(buffer), 0) < sizeof(buffer));
    bytecode::destroy(&program);
    PYCO_SCRIPT_CHECK_EQUAL(context, test::open_bytes(buffer, sizeof(buffer), sizeof(buffer)), sizeof(buffer));
}

int deliberate_past_a_constants_place()
{
    // Two points of 8 bytes, side by side in the block: a read there one byte past the first is the second's 3.
    using bytecode::instruction_t;
    using bytecode::opcode_t;
    using bytecode::type_t;
    const uint32_t POINT_FIELDS[] = {static_cast<uint32_t>(type_t::int32), static_cast<uint32_t>(type_t::int32)};
    const hand_record_t records[] = {{{POINT_FIELDS, 2}}};
    const uint8_t FIRST[] = {1, 0, 0, 0, 2, 0, 0, 0};
    const uint8_t SECOND[] = {3, 0, 0, 0, 4, 0, 0, 0};
    const hand_constant_t constants[] = {{0, {FIRST, 8}, {}}, {0, {SECOND, 8}, {}}};
    const hand_memory_t memory = {{records, 1}, {constants, 2}, {}, {}, {}, {}};
    const instruction_t code[] = {
        {.opcode = opcode_t::constant_address, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::load_through, .a = 1, .b = 0, .c = static_cast<uint8_t>(type_t::int32), .d = 0, .word = 4},
        {.opcode = opcode_t::return_values, .a = 1, .b = 1, .c = 0, .d = 0, .word = 0},
    };
    const type_t RESULT[] = {type_t::int32};
    const hand_function_t function = {.name = "read", .parameters = {}, .results = {RESULT, 1}, .write_back_count = 0, .frame_size = 2, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {code, PYCO_SCRIPT_COUNT_OF(code)},
                                      .name_range = {}, .modes = {}};
    bytecode::verified_program_t program = {};
    if (!verify_hand(nullptr, &function, 1, false, &program, &memory))
    {
        printf("the program with two constants was not made\n");
        return 4;
    }
    const uint8_t *place = bytecode::constant_place(&program, 0);
    uint8_t last = place[4];
    uint8_t past = place[8]; // stopped on
    bytecode::destroy(&program);
    return last == 2 && past != 1 ? 3 : 4;
}

void a_return_releases_a_slot_whose_first_word_is_zero(test::context_t *context)
{
    // R42 (plans/005-data 06): a return tests a string's or an array's slot's one word before its walk, and walks every
    // other counted slot whole. `held` is a holder { int32 count, string name } whose count is 0, so its first word is
    // zero, and whose name is "abab", made at run time; then an empty string slot the frame never writes. The run
    // releases "abab" at the return: no allocation left, by the case's tracking allocator, in both stack modes, the
    // checking evaluator alike.
    using bytecode::instruction_t;
    using bytecode::opcode_t;
    using bytecode::type_t;
    const uint32_t HOLDER_FIELDS[] = {static_cast<uint32_t>(type_t::int32), bytecode::RECORD_BASE + 0};
    const hand_record_t records[] = {{{nullptr, 0}, bytecode::record_kind_t::string}, {{HOLDER_FIELDS, 2}}};
    const core::string_view_t strings[] = {core::text("ab"), core::text("")};
    const uint8_t ab[] = {1, 0, 0, 0, 0, 0, 0, 0};
    const hand_constant_t constants[] = {{0, {ab, 8}, {}}};
    const hand_memory_t memory = {{records, 2}, {constants, 1}, {strings, 2}, {}, {}, {}};
    const instruction_t held[] = {
        {.opcode = opcode_t::address_of, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::address_field, .a = 1, .b = 0, .c = 0, .d = 0, .word = 8},
        {.opcode = opcode_t::constant_address, .a = 2, .b = 0, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::string_append, .a = 1, .b = 2, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::string_append, .a = 1, .b = 2, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::string_length, .a = 3, .b = 1, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::return_values, .a = 3, .b = 1, .c = 0, .d = 0, .word = 0},
    };
    const type_t INT32_ONLY[] = {type_t::int32};
    const bytecode::slot_t slots[] = {{bytecode::slot_kind_t::memory, 1, 0}, {bytecode::slot_kind_t::memory, 0, 16}};
    const hand_function_t functions[] = {
        {.name = "held", .parameters = {}, .results = {INT32_ONLY, 1}, .write_back_count = 0, .frame_size = 4, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {held, PYCO_SCRIPT_COUNT_OF(held)},
         .name_range = {}, .modes = {}, .slots = {slots, 2}, .memory_size = 24, .counted_first = 0, .counted_count = 2},
    };
    const evaluator::limits_t limits = {.recursion_limit = 16, .step_budget = 1000};
    bytecode::verified_program_t program = {};
    PYCO_SCRIPT_REQUIRE(context, verify_hand(context->allocator, functions, 1, false, &program, &memory));
    PYCO_SCRIPT_CHECK(context, vm_runs_alike(context, &program, 0, {}, limits, "a slot whose first word is zero, released"));
    for (uint32_t relocating = 0; relocating < 2; relocating++)
    {
        vm::context_t machine = {};
        PYCO_SCRIPT_REQUIRE(context, vm::create({.allocator = context->allocator, .recursion_limit = 16, .step_budget = 0, .register_capacity = 0, .relocate_at_every_call = relocating == 1}, &machine));
        uint64_t result = 0;
        bool held_run = vm::run(&machine, &program, 0, {}, &result) == vm::ran_t::returned && result == 4;
        PYCO_SCRIPT_CHECK(context, held_run);
        vm::destroy(&machine);
    }
    // The evaluator's machine on a tracker of its own: a string it left counted keeps its bytes past the run, so the
    // tracker holds nothing once the run has released what it should.
    core::tracking_allocator_t tracker = {.parent = context->allocator};
    evaluator::outcome_t outcome = {.allocator = core::allocator_of(&tracker)};
    evaluator::ran_t ran = evaluator::run(bytecode::program(&program), 0, {}, limits, &outcome, evaluator::mode_t::checking);
    bool returned = ran == evaluator::ran_t::ran && outcome.results.count == 1 && outcome.results.data[0] == 4;
    evaluator::destroy(&outcome);
    uint32_t left = core::live_count(&tracker);
    if (!returned || left != 0)
    {
        printf("a slot whose first word is zero, the evaluator: ran %u, %u allocations left\n", static_cast<uint32_t>(ran), left);
    }
    PYCO_SCRIPT_CHECK(context, returned && left == 0);
    core::destroy(&tracker);
    bytecode::destroy(&program);
}

void each_rows_unpaid_work_is_its_formula(test::context_t *context)
{
    // AQ201: each family of the closed tables (evaluator::unpaid_of, interpreter::unpaid_of) counted by its formula,
    // held by an exact count. Each program's `f`, run alone at its argument by the evaluator and by the IR interpreter
    // at O0, gives the outcome's `unpaid_bytes`: the frame's memory at the call's entry and at its return (the
    // evaluator's) or its slots' leaves, 8 bytes each (the interpreter's), and then the family's own rows.
    struct row_t
    {
        const char *name;
        const char *text;
        uint64_t argument;
        uint64_t evaluator;
        uint64_t interpreter;
    };
#define PYCO_SCRIPT_MAIN "\n\nmain :: function() int {\n    return f(1)\n}\n"
    static const row_t ROWS[] = {
        {"a frame alone", "f :: function(n int) int {\n    return n\n}" PYCO_SCRIPT_MAIN, 1, 0, 0},
        {"a struct copied", "s :: struct { a int64, b int64, c int64, d int64 }\n\nf :: function(n int) int {\n    x := s{ .a = int64(n) }\n    y := x\n    y.b = 2\n    return int(x.a + y.b)\n}" PYCO_SCRIPT_MAIN, 1, 128, 128}, // the frame's two structs at the return 64, the zero 32, the copy 32
        {"two structs compared", "s :: struct { a int64, b int64, c int64, d int64 }\n\nf :: function(n int) int {\n    x := s{ .a = int64(n) }\n    y := s{ .a = int64(n) }\n    return if x == y then 1 else 0\n}" PYCO_SCRIPT_MAIN, 1, 640, 2176}, // the frame's two structs 64, two zeros 64, and the compare's record 32 walked, weighted 16 and 64; neither is copied to be kept (007/07-8)
        {"two strings compared", "f :: function(n int) int {\n    x := \"abcdefgh{n}\"\n    y := \"abcdefg\"\n    return if x < y then 1 else 0\n}" PYCO_SCRIPT_MAIN, 1, 167, 231}, // the ordering's shorter string, 7 bytes, beside the frame and the strings' rows; and its counted leaves, 32 and 48 bytes, weighted 4 (AQ204)
        {"a string searched", "f :: function(n int) int {\n    x := \"abcdefghij{n}\"\n    return if x.contains(\"hij\") then 1 else 0\n}" PYCO_SCRIPT_MAIN, 1, 216, 1120}, // the search's text and pattern, 11 + 3, weighted 4 and 64; and its counted leaves, 32 and 48 bytes, weighted 4 (AQ204)
        {"a string's prefix", "f :: function(n int) int {\n    x := \"abcdefghij{n}\"\n    return if x.starts_with(\"abcd\") then 1 else 0\n}" PYCO_SCRIPT_MAIN, 1, 164, 228}, // the prefix's pattern, 4; and its counted leaves, 32 and 48 bytes, weighted 4 (AQ204)
        {"an element inserted at the front", "f :: function(n int) int {\n    a := [n, 2, 3, 4, 5]\n    a.insert(0, 9)\n    return a.length()\n}" PYCO_SCRIPT_MAIN, 1, 100, 152}, // five `int`s moved, 20 bytes, 40 as the interpreter's leaves; and its counted leaves, 16 and 24 bytes, weighted 4 (AQ204)
        {"an element removed at the front", "f :: function(n int) int {\n    a := [n, 2, 3, 4, 5]\n    _ = a.remove(0)\n    return a.length()\n}" PYCO_SCRIPT_MAIN, 1, 96, 144}, // four `int`s moved, 16 bytes, 32 as leaves; and its counted leaves, 16 and 24 bytes, weighted 4 (AQ204)
        {"a fixed array filled and searched", "f :: function(n int) int {\n    a := [8]int{}\n    a[1] = n\n    return if a.contains(n) then 1 else 0\n}" PYCO_SCRIPT_MAIN, 1, 576, 4224}, // the frame's [8]int and its zero, 32 each, 64 as leaves, and its search walked, weighted 16 and 64
        {"strings sorted", "f :: function(n int) int {\n    a := [\"ccc{n}\", \"bb\", \"a\"]\n    a.sort()\n    return a[0].length()\n}" PYCO_SCRIPT_MAIN, 1, 372, 667}, // a temporary's string word let go of by a row of its own before the last push, 8 bytes, not at the return (007/07-8); each comparison's shorter string, the evaluator's insertion and core's merge comparing other pairs; and its counted leaves, 72 and 144 bytes, weighted 4 (AQ204)
        {"a record element copied out", "s :: struct { a int64, b int64 }\n\nf :: function(n int) int {\n    a := [s{ .a = int64(n) }, s{}]\n    x := a[0]\n    return int(x.a)\n}" PYCO_SCRIPT_MAIN, 1, 176, 240}, // the element copied out 16, 16 as leaves; and its counted leaves, 16 and 24 bytes, weighted 4 (AQ204)
        {"an array cleared", "f :: function(n int) int {\n    a := [n, 2, 3, 4]\n    a.clear()\n    return a.length()\n}" PYCO_SCRIPT_MAIN, 1, 80, 112}, // a scalar array's clear walks nothing (AQ204); the array's word zeroed and released, its counted leaves, 16 and 24 bytes, weighted 4
        {"a fixed array reversed", "f :: function(n int) int {\n    a := [4]int{}\n    a[0] = n\n    b := a.reversed()\n    return b[3]\n}" PYCO_SCRIPT_MAIN, 1, 64, 128}, // the [4]int reversed 16, 32 as leaves, beside its frame and zero
        {"a call's frame", "s :: struct { a int64, b int64 }\n\ng :: function(n int) int {\n    x := s{ .a = int64(n) }\n    return int(x.a)\n}\n\nf :: function(n int) int {\n    return g(n)\n}" PYCO_SCRIPT_MAIN, 1, 48, 48}, // g's struct at the call and at the return, 16 each, and its zero
        {"a case made", "e :: enum { empty, some(a int64, b int64) }\n\nf :: function(n int) int {\n    x := e.some(int64(n), 2)\n    return if x is .empty then 0 else 1\n}" PYCO_SCRIPT_MAIN, 1, 80, 80}, // the enum made whole, beside the payload's zero and the frame
        {"an array's last", "f :: function(n int) int {\n    a := [n, 2, 3]\n    l := a.last()\n    return l ?? 0\n}" PYCO_SCRIPT_MAIN, 1, 92, 136}, // the element copied out, 4 bytes, 8 as a leaf, beside the frame and the array's zero; and its counted leaves, 16 and 24 bytes, weighted 4 (AQ204)
        {"an array's swap", "f :: function(n int) int {\n    a := [n, 2, 3]\n    a.swap(0, 2)\n    return a[0]\n}" PYCO_SCRIPT_MAIN, 1, 88, 128}, // two `int`s, 8 bytes, 16 as leaves; and its counted leaves, 16 and 24 bytes, weighted 4 (AQ204)
        {"a fixed array's swap", "f :: function(n int) int {\n    a := [4]int{}\n    a[0] = n\n    a.swap(0, 3)\n    return a[3]\n}" PYCO_SCRIPT_MAIN, 1, 40, 80}, // two `int`s of the [4]int, 8 bytes, 16 as leaves, beside its frame and its zero
        {"a string trimmed", "f :: function(n int) int {\n    x := \"   ab{n}   \"\n    return x.trim().length()\n}" PYCO_SCRIPT_MAIN, 1, 196, 840}, // the text scanned, 9 bytes, searched, weighted 4 and 64; and its counted leaves, 32 and 56 bytes, weighted 4 (AQ204)
        {"a string found", "f :: function(n int) int {\n    x := \"abcdefghij{n}\"\n    i := x.find(\"ghi\")\n    return i ?? 0\n}" PYCO_SCRIPT_MAIN, 1, 224, 1136}, // the search's text and pattern, 11 + 3, weighted 4 and 64; and its counted leaves, 32 and 48 bytes, weighted 4 (AQ204)
        {"a string's suffix", "f :: function(n int) int {\n    x := \"abcdefghij{n}\"\n    return if x.ends_with(\"j1\") then 1 else 0\n}" PYCO_SCRIPT_MAIN, 1, 162, 226}, // the suffix's pattern, 2; and its counted leaves, 32 and 48 bytes, weighted 4 (AQ204)
        {"an index found", "f :: function(n int) int {\n    a := [5, 6, n]\n    i := a.index_of(n)\n    return i ?? 0\n}" PYCO_SCRIPT_MAIN, 1, 88, 128}, // a dynamic array's search a step a pair, so only the frame and the array's zero; and its counted leaves, 16 and 24 bytes, weighted 4 (AQ204)
        {"a fixed array of records filled", "s :: struct { a int64 = 7 }\n\nf :: function(n int) int {\n    a := [160]s{}\n    a[0] = s{ .a = int64(n) }\n    return int(a[1].a)\n}" PYCO_SCRIPT_MAIN, 1, 3872, 3880}, // every element of the [160]s, 1,280 bytes, 160 leaves, beside its frame, its zero, two constants and one element: `a[1].a` is read in place, no element copied (005/11 R15: 3880 and 3896 before)
        {"a struct constant copied", "s :: struct { a int64 = 5, b int64 = 6 }\n\nf :: function(n int) int {\n    x := s{}\n    return int(x.a) + n\n}" PYCO_SCRIPT_MAIN, 1, 32, 32}, // the constant's 16 bytes, 2 leaves
        {"a case unpacked", "e :: enum { empty, some(a int64, b int64) }\n\nf :: function(n int) int {\n    x := e.some(int64(n), 2)\n    return match x {\n        .some(a, b) => int(a + b)\n        .empty => 0\n    }\n}" PYCO_SCRIPT_MAIN, 1, 96, 112}, // the enum made whole 24, 3 leaves, and its payload unpacked 16, 2 leaves
        {"record elements stored, pushed and popped", "s :: struct { a int64, b int64 }\n\nf :: function(n int) int {\n    a := [s{ .a = int64(n) }]\n    a[0] = s{ .a = 3 }\n    a.push(s{ .b = 4 })\n    x := a.pop()\n    return int(x.b)\n}" PYCO_SCRIPT_MAIN, 1, 208, 288}, // two pushes, a store and a pop, each the element's 16 bytes, 2 leaves; and its counted leaves, 16 and 24 bytes, weighted 4 (AQ204)
        {"a record removed", "s :: struct { a int64, b int64 }\n\nf :: function(n int) int {\n    a := [s{ .a = int64(n) }, s{}]\n    x := a.remove(0)\n    return int(x.a)\n}" PYCO_SCRIPT_MAIN, 1, 192, 256}, // the element after the index moved and the removed one moved out, 32 bytes, 4 leaves; and its counted leaves, 16 and 24 bytes, weighted 4 (AQ204)
        {"a string pair inside a record's compare", "s :: struct { name string, a int64 }\n\nf :: function(n int) int {\n    x := s{ .name = \"abcd{n}\" }\n    y := s{ .name = \"abcd{n}\" }\n    return if x == y then 1 else 0\n}" PYCO_SCRIPT_MAIN, 1, 621, 1653}, // the record's 16 bytes walked, weighted 16 and 64, and its strings' shorter 5 bytes; and its counted leaves, 64 and 128 bytes, weighted 4 (AQ204)
        {"strings' array searched", "f :: function(n int) int {\n    a := [\"ab{n}\", \"cd{n}\"]\n    return if a.contains(\"cd{n}\") then 1 else 0\n}" PYCO_SCRIPT_MAIN, 1, 582, 1622}, // two pairs, each a string's record of 8 walked and its 3 bytes compared; and its counted leaves, 64 and 128 bytes, weighted 4 (AQ204)
        {"records' array searched", "s :: struct { a int64, b int64 }\n\nf :: function(n int) int {\n    a := [s{ .a = 9 }, s{ .a = int64(n) }]\n    return if a.contains(s{ .a = int64(n) }) then 1 else 0\n}" PYCO_SCRIPT_MAIN, 1, 688, 2288}, // two pairs, each the record's 16 bytes walked, weighted 16 and 64; and its counted leaves, 16 and 24 bytes, weighted 4 (AQ204)
        {"a compare under a dynamic array", "s :: struct { items []int, a int64 }\n\nf :: function(n int) int {\n    x := s{ .items = [n, 2, 3] }\n    y := s{ .items = [n, 2, 3] }\n    return if x == y then 1 else 0\n}" PYCO_SCRIPT_MAIN, 1, 616, 1648}, // the record's 16 bytes walked; its arrays' pairs are steps; and its counted leaves, 64 and 128 bytes, weighted 4 (AQ204)
        {"a string split", "f :: function(n int) int {\n    x := \"a,b,c{n}\"\n    return x.split(\",\").length()\n}" PYCO_SCRIPT_MAIN, 1, 212, 264}, // the evaluator's scans, 2 x (6 - 1 + 1) x 1 (AQ203); the interpreter's are linear, its pieces an allocation; and its counted leaves, 40 and 56 bytes, weighted 4 (AQ204; an array's bound its word alone since 06 R25)
        // A record of strings copied, then a trap no payment precedes, and then a scalar returned instead: every limit
        // short of the count ends `unpaid` at the copy's walk, never at the trap with the copy's strings uncounted.
        {"a record of strings copied, then a trap", "s :: struct { a string, b string }\n\nf :: function(n int) int {\n    x := s{ .a = \"ab{n}\", .b = \"cd{n}\" }\n    y := x\n    assert(n == 0)\n    return y.a.length()\n}" PYCO_SCRIPT_MAIN, 1, 320, 576},
        {"a record of strings copied, then a scalar returned", "s :: struct { a string, b string }\n\nf :: function(n int) int {\n    x := s{ .a = \"ab{n}\", .b = \"cd{n}\" }\n    y := x\n    return n + y.b.length()\n}" PYCO_SCRIPT_MAIN, 1, 488, 816},
        // AQ204: the `counted` class, a record's counted leaves walked to retain or release them.
        {"a struct of strings copied", "s :: struct { a string, b string }\n\nf :: function(n int) int {\n    x := s{ .a = \"ab{n}\" }\n    y := x\n    return y.a.length()\n}" PYCO_SCRIPT_MAIN, 1, 408, 632}, // the struct's 16 counted bytes zeroed, moved and released, its string's 8 copied and moved, in the `counted` class (AQ204), weighted 4 and 4
        {"a string array cleared", "f :: function(n int) int {\n    a := [\"ab{n}\", \"cd\"]\n    a.clear()\n    return a.length()\n}" PYCO_SCRIPT_MAIN, 1, 352, 544}, // each string's 8 counted bytes retained, released at the clear and at the second push's growth, weighted 4; a temporary's word let go of by a row of its own, 8 bytes (007/07-8)
        {"a fixed array of strings zeroed", "f :: function(n int) int {\n    a := [4]string{}\n    a[0] = \"x{n}\"\n    a = [4]string{}\n    return a[0].length()\n}" PYCO_SCRIPT_MAIN, 1, 952, 1368}, // the [4]string's 32 counted bytes zeroed, moved and released, its element's 8 stored, weighted 4; its length read in place
        // 005/07 R13: a map's rows, in the `hashed`, `probed`, `rebuilt`, `copied` and `counted` classes.
        // Each literal of a run-time part is its inserts in order; an entry is its key's bytes and its value's, the
        // interpreter's their leaves, 8 bytes each; an insert's index share is two slots, 16 bytes.
        {"a map's string key looked up", "f :: function(n int) int {\n    m := [\"ab\": 1, \"cd{n}\": 2]\n    return m[\"cd{n}\"] ?? 0\n}" PYCO_SCRIPT_MAIN, 1, 867, 1152}, // the map itself looked up in, no copy of it kept from its key (007/07-8); hashed 2 + 3 + 3; probed 0, one key and two (8 + 16 of words, 24 as leaves); two entries appended (12 + 16 each, 32 as leaves)
        {"a map copied on write", "f :: function(n int) int {\n    m := [1: 2, 3: n]\n    c := m\n    c[5] = 6\n    return c.length() + m.length()\n}" PYCO_SCRIPT_MAIN, 1, 328, 1072}, // the copy's two entries copied; probed 0, one key and two (12 bytes, 24 as leaves); three entries appended (8 + 16 each, 32 as leaves)
        {"a map's keys", "f :: function(n int) int {\n    m := [n: 1, 2: 3]\n    k := m.keys()\n    return k.length()\n}" PYCO_SCRIPT_MAIN, 1, 224, 704}, // the two keys copied; probed one key (4, 8 as a leaf); two entries appended (24 each, 32 as leaves)
        {"a program's map written", "f :: function(n int) int {\n    m := [\"ab\": 1, \"cde\": 2]\n    m[\"x\"] = n\n    return m.length()\n}" PYCO_SCRIPT_MAIN, 1, 636, 680}, // hashed 2 + 3, the copy's keys hashed again under the run's seed (AQ248), and "x"'s 1;
        // by class, the evaluator's 58 16 0 56 6 16 28 and the interpreter's 72 0 0 72 6 16 32
        {"a map's key removed", "f :: function(n int) int {\n    m := [1: n, 2: 3, 4: 5]\n    _ = m.remove(1)\n    return m.length()\n}" PYCO_SCRIPT_MAIN, 1, 276, 1360}, // probed 0, 1, 2 keys and the removal's 3 (24 bytes, 48 as leaves); three entries appended and the removal's later two moved, the interpreter's bound all three (88, 144)
        // 005/11 AQ354: 10-2's `strings` calls, each paid in both oracles as its class says.
        {"a string padded", "import strings\n\nf :: function(n int) int {\n    x := \"12{n}\"\n    return strings.pad_left(x, 8, '.').length()\n}" PYCO_SCRIPT_MAIN, 1, 131, 163}, // the pad's text and result, 3 + 8 bytes, copied, beside the frame and the result's word (005/11 AQ354)
        {"a string repeated", "import strings\n\nf :: function(n int) int {\n    x := \"12{n}\"\n    return strings.repeat(x, 3).length()\n}" PYCO_SCRIPT_MAIN, 1, 132, 164}, // the repeat's text and result, 3 + 9 bytes, copied, beside the frame and the result's word (AQ354)
        {"a string parsed", "import strings\n\nf :: function(n int) int {\n    x := \"12{n}\"\n    return strings.parse_int[int](x) ?? 0\n}" PYCO_SCRIPT_MAIN, 1, 100, 320}, // the parse's text, 3 bytes, searched, weighted 4 and 64 (the interpreter's by the row's form)
        {"strings joined", "import strings\n\nf :: function(n int) int {\n    x := \"12{n}\"\n    return strings.join([x, \"cd\"], \",\").length()\n}" PYCO_SCRIPT_MAIN, 1, 622, 1662}, // the join's two parts walked, 16 bytes, weighted 16 and 64, and its result, 6, copied (AQ354)
        {"a string's case changed", "import strings\n\nf :: function(n int) int {\n    x := \"12{n}\"\n    return strings.to_upper(x).length()\n}" PYCO_SCRIPT_MAIN, 1, 135, 347}, // the text, 3 bytes, copied and scanned, searched, weighted 4 and 64; its digits change nothing, so it is kept (AQ354)
        {"a string to bytes and back", "import strings\n\nf :: function(n int) int {\n    x := \"12{n}\"\n    return (strings.from_bytes(strings.to_bytes(x)) ?? \"\").length()\n}" PYCO_SCRIPT_MAIN, 1, 346, 624}, // the bytes' temporary let go of by a row of its own, 8 (007/07-8); 3 bytes copied each way, 24 as the interpreter's leaves, and `from_bytes`'s check of them, searched (AQ354)
    };
#undef PYCO_SCRIPT_MAIN
    for (const row_t &row : ROWS)
    {
        built_program_t built = {};
        bytecode::verified_program_t program = {};
        PYCO_SCRIPT_REQUIRE(context, generate_text(context, row.text, false, false, &built, &program));
        uint32_t function = function_named(&program, "f");
        PYCO_SCRIPT_REQUIRE(context, function != UINT32_MAX);
        const uint64_t arguments[1] = {row.argument};
        evaluator::outcome_t outcome = {.allocator = context->allocator};
        bool ran = evaluator::run(bytecode::program(&program), function, {arguments, 1}, {.recursion_limit = 16, .step_budget = 100000}, &outcome, evaluator::mode_t::trusting) == evaluator::ran_t::ran;
        interpreter::outcome_t expected = {.allocator = context->allocator};
        bool interpreted = interpreter::run(&built.ir, function, {arguments, 1}, {.recursion_limit = 16, .step_budget = 100000}, &expected) == interpreter::ran_t::ran;
        bool held = ran && interpreted && outcome.unpaid_bytes == row.evaluator && expected.unpaid_bytes == row.interpreter;
        if (!held)
        {
            printf("%s: ran %u, interpreted %u, the evaluator's unpaid bytes %llu (%llu expected), the interpreter's %llu (%llu expected)\n", row.name, ran, interpreted, static_cast<unsigned long long>(outcome.unpaid_bytes),
                   static_cast<unsigned long long>(row.evaluator), static_cast<unsigned long long>(expected.unpaid_bytes), static_cast<unsigned long long>(row.interpreter));
            printf("  by class, copied, walked, searched, counted, hashed, probed and rebuilt: the evaluator's");
            for (uint32_t index = 0; index < evaluator::UNPAID_CLASSES; index++)
            {
                printf(" %llu", static_cast<unsigned long long>(outcome.unpaid_by_class[index]));
            }
            printf("; the interpreter's");
            for (uint32_t index = 0; index < interpreter::UNPAID_CLASSES; index++)
            {
                printf(" %llu", static_cast<unsigned long long>(expected.unpaid_by_class[index]));
            }
            printf("\n");
            core::string_builder_t out = {.bytes = {.allocator = context->allocator}};
            if (ir::dump_function(&built.ir, &built.model, &built.interner, &built.registry, function, &out) && bytecode::disassemble(bytecode::program(&program), &built.registry, &out))
            {
                printf("%.*s\n", static_cast<int>(out.bytes.count), reinterpret_cast<const char *>(out.bytes.data));
            }
            core::destroy(&out);
        }
        PYCO_SCRIPT_CHECK(context, held);
        // Every limit short of the program's own count ends `unpaid` in each oracle, never run, trapped or a gap, with
        // nothing live after (the case's allocator holds that), and the full count runs: no row drops a refusal. Each
        // byte where the program pays little, else about 4,096 limits across its count and its last byte.
        for (uint32_t oracle = 0; oracle < 2 && held; oracle++)
        {
            uint64_t full = oracle == 0 ? outcome.unpaid_bytes : expected.unpaid_bytes;
            uint64_t stride = full <= 4096 ? 1 : full / 4096;
            for (uint64_t at = 0; at <= full + stride - 1; at += stride)
            {
                uint64_t limit = at < full ? at : full; // the last step the full count, the runs' own
                uint64_t spent = 0;
                bool ended = false;
                core::tracking_allocator_t own = {.parent = context->allocator, .limit_bytes = 0}; // nothing live after
                if (oracle == 0)
                {
                    evaluator::outcome_t swept = {.allocator = core::allocator_of(&own)};
                    evaluator::ran_t swept_ran =
                        evaluator::run(bytecode::program(&program), function, {arguments, 1}, {.recursion_limit = 16, .step_budget = 100000, .unpaid = &spent, .unpaid_limit = limit}, &swept, evaluator::mode_t::trusting);
                    ended = limit < full ? swept_ran == evaluator::ran_t::unpaid : swept_ran == evaluator::ran_t::ran;
                    evaluator::destroy(&swept);
                }
                else
                {
                    interpreter::outcome_t swept = {.allocator = core::allocator_of(&own)};
                    interpreter::ran_t swept_ran = interpreter::run(&built.ir, function, {arguments, 1}, {.recursion_limit = 16, .step_budget = 100000, .run_parent = nullptr, .unpaid = &spent, .unpaid_limit = limit}, &swept);
                    ended = limit < full ? swept_ran == interpreter::ran_t::unpaid : swept_ran == interpreter::ran_t::ran;
                    interpreter::destroy(&swept);
                }
                uint32_t live = core::live_count(&own);
                core::destroy(&own);
                if (!ended || live != 0)
                {
                    printf("%s: the %s's run at a limit of %llu of its %llu bytes did not end as it should, %u blocks live after\n", row.name, oracle == 0 ? "evaluator" : "interpreter", static_cast<unsigned long long>(limit),
                           static_cast<unsigned long long>(full), live);
                }
                ended = ended && live == 0;
                PYCO_SCRIPT_CHECK(context, ended);
                held = held && ended;
                if (limit == full)
                {
                    break; // the full count run, and every step short of it
                }
            }
        }
        interpreter::destroy(&expected);
        evaluator::destroy(&outcome);
        bytecode::destroy(&program);
        destroy(&built);
    }
}

void every_row_says_what_pays_its_work(test::context_t *context)
{
    // AQ201: the evaluator's table has an entry for every opcode, every array method and every built-in, and the
    // interpreter's for the form of every IR operation, so no row arrives without saying what pays for its work. Each
    // table is a switch with no default, so a format or a form added unlisted is also a build's warning, an error.
    uint32_t unlisted = 0;
    for (uint32_t index = 0; index < bytecode::opcode_count(); index++)
    {
        unlisted += evaluator::unpaid_of(static_cast<bytecode::opcode_t>(index)) == evaluator::unpaid_t::unlisted ? 1 : 0;
    }
    for (uint32_t index = 0; index < bytecode::ARRAY_METHOD_COUNT; index++)
    {
        unlisted += evaluator::unpaid_of(static_cast<bytecode::array_method_t>(index)) == evaluator::unpaid_t::unlisted ? 1 : 0;
    }
    for (uint32_t index = 0; index < bytecode::BUILT_IN_COUNT; index++)
    {
        unlisted += evaluator::unpaid_of(static_cast<bytecode::built_in_t>(index)) == evaluator::unpaid_t::unlisted ? 1 : 0;
    }
    for (uint32_t index = 0; index < ir::opcode_count(); index++)
    {
        unlisted += interpreter::unpaid_of(ir::operation_info(static_cast<ir::opcode_t>(index)).form) == interpreter::unpaid_t::unlisted ? 1 : 0;
    }
    if (unlisted != 0)
    {
        printf("%u rows, methods, built-ins or forms say nothing of what pays their work\n", unlisted);
    }
    PYCO_SCRIPT_CHECK(context, unlisted == 0);
}

void every_row_says_what_it_retains(test::context_t *context)
{
    // AQ214: the bytecode's table of what a row retains (`retained_of`) has an entry for every opcode and every array
    // method. It is a switch over formats with no default, so a format added unlisted is also a build's error.
    uint32_t unlisted = 0;
    for (uint32_t index = 0; index < bytecode::opcode_count(); index++)
    {
        bytecode::instruction_t row = {.opcode = static_cast<bytecode::opcode_t>(index), .a = 0, .b = 1, .c = 2, .d = 0, .word = 0};
        unlisted += bytecode::retained_of(row) == bytecode::retains_t::unlisted ? 1 : 0;
    }
    for (uint32_t index = 0; index < bytecode::ARRAY_METHOD_COUNT; index++)
    {
        unlisted += bytecode::retained_of(static_cast<bytecode::array_method_t>(index)) == bytecode::retains_t::unlisted ? 1 : 0;
    }
    PYCO_SCRIPT_CHECK(context, unlisted == 0);
}

void retaining_rows_are_the_irs_copies(test::context_t *context)
{
    // AQ214: the bytecode's `retained_of` and the IR's `touch_of` held to each other by codegen as it emits. Each row
    // that retains is emitted for an IR instruction one of whose accesses copies, and each instruction that copies,
    // but a call, emits a row that retains or moves, or none; either broken is emission's fault. So a row that copies
    // in one table and reads in the other fails every compile that selects it. These programs reach every row that
    // retains, at both levels, each compile its own check: a struct's copy, a case made and unpacked, a record element
    // loaded, stored, pushed and inserted, an array's and a fixed array's slice, `last`, `reversed` of each, and a
    // fixed array's repeated record, and an array filled with a record that counts.
    static const char *const PROGRAMS[] = {
        "cell :: struct { x int, y int }\n\n"
        "bag :: struct { rows []cell, n int }\n\nf :: function(n int) int {\n    a := bag{ .rows = [cell{ .x = n }] }\n    b := a\n    b.rows.push(cell{ .x = 2 })\n    c := b.rows[0]\n    bags := [a, b]\n    bags.fill(a)\n    b.n = bags[1].rows.length()\n    b.rows[1] = c\n    b.rows.insert(0, c)\n    d := b.rows[0 ..< 2]\n    e := b.rows.reversed()\n    last := b.rows.last()\n    return a.rows.length() + b.rows.length() + d.length() + e.length() + c.x + (last ?? cell{}).x\n}\n\nmain :: function() int {\n    return f(1)\n}\n",
        "cell :: struct { x int, y int }\n\n"
        "shape :: enum { empty, full(rows []cell, n int) }\n\nsize :: function(s shape) int {\n    return match s {\n        .full(rows, n) => rows.length() + n\n        .empty => 0\n    }\n}\n\nf :: function(n int) int {\n    rows := [cell{ .x = n }]\n    s := shape.full(rows, 3)\n    t := s\n    return size(s) + size(t) + size(shape.empty)\n}\n\nmain :: function() int {\n    return f(1)\n}\n",
        "cell :: struct { x int, y int }\n\n"
        "bin :: struct { items []cell, n int }\n\ntile :: struct { kind uint8 = 1 }\n\nf :: function(n int) int {\n    tiles := [100000]tile{}\n    fs := [3]bin{}\n    fs[0].items.push(cell{ .x = n })\n    g := fs[n]\n    fs[2] = g\n    h := fs[0 ..< 2]\n    r := fs.reversed()\n    many := [64]cell{}\n    many[n] = cell{ .x = 4 }\n    copied := many\n    return g.items.length() + h.length() + r[2].items.length() + fs[2].items.length() + copied[1].x + int(tiles[n].kind)\n}\n\nmain :: function() int {\n    return f(1)\n}\n",
    };
    // The rows that retain, by opcode, and by array method for `array_call`.
    uint32_t by_opcode[512] = {};
    uint32_t by_method[bytecode::ARRAY_METHOD_COUNT] = {};
    for (const char *text : PROGRAMS)
    {
        for (uint32_t optimized = 0; optimized < 2; optimized++)
        {
            built_program_t built = {};
            bytecode::verified_program_t program = {};
            bool generated = generate_text(context, text, optimized == 1, false, &built, &program);
            PYCO_SCRIPT_CHECK(context, generated);
            if (generated)
            {
                const bytecode::program_t *block = bytecode::program(&program);
                for (uint32_t function = 0; function < bytecode::function_count(block); function++)
                {
                    bytecode::function_t shown = bytecode::function(block, function);
                    uint32_t words = 0;
                    bytecode::instruction_t row = {};
                    for (uint32_t at = 0; at < shown.code.count && bytecode::decode(shown.code.data, shown.code.count, at, &row, &words); at += words)
                    {
                        if (bytecode::retained_of(row) == bytecode::retains_t::none)
                        {
                            continue;
                        }
                        by_opcode[static_cast<uint32_t>(row.opcode) % 512]++;
                        if (bytecode::opcode_info(row.opcode).format == bytecode::format_t::array_call)
                        {
                            by_method[static_cast<uint32_t>(bytecode::array_method_of(row)) % bytecode::ARRAY_METHOD_COUNT]++;
                        }
                    }
                }
                bytecode::destroy(&program);
            }
            destroy(&built);
        }
    }
    const bytecode::opcode_t REACHED[] = {bytecode::opcode_t::copy, bytecode::opcode_t::make_case, bytecode::opcode_t::unpack_case, bytecode::opcode_t::array_load_record, bytecode::opcode_t::array_store_record,
                                          bytecode::opcode_t::array_push_record, bytecode::opcode_t::array_insert_record, bytecode::opcode_t::array_slice, bytecode::opcode_t::fixed_load_record,
                                          bytecode::opcode_t::fixed_store_record, bytecode::opcode_t::fixed_slice, bytecode::opcode_t::fixed_reversed, bytecode::opcode_t::fixed_fill_record,
                                          bytecode::opcode_t::whole_fill_record};
    printf("pyco-script-vm-tests: the rows that retain, as compiled:");
    for (bytecode::opcode_t opcode : REACHED)
    {
        core::string_view_t name = bytecode::opcode_info(opcode).name;
        printf(" %.*s %u", static_cast<int>(name.length), name.data, by_opcode[static_cast<uint32_t>(opcode) % 512]);
        PYCO_SCRIPT_CHECK(context, by_opcode[static_cast<uint32_t>(opcode) % 512] > 0);
    }
    printf(", array_call's last %u and reversed %u\n", by_method[static_cast<uint32_t>(bytecode::array_method_t::last)], by_method[static_cast<uint32_t>(bytecode::array_method_t::reversed)]);
    PYCO_SCRIPT_CHECK(context, by_method[static_cast<uint32_t>(bytecode::array_method_t::last)] > 0 && by_method[static_cast<uint32_t>(bytecode::array_method_t::reversed)] > 0);
}

// Runs `f(1)` of a program at both levels, the VM's run held to the evaluator's in both stack modes (vm_runs_alike) and
// the checking evaluator's to `result`, or to `trap`.
static void _runs_to(test::context_t *context, const char *name, const char *text, uint64_t result, bytecode::trap_t trap)
{
    const evaluator::limits_t limits = {.recursion_limit = 64, .step_budget = 10000};
    for (uint32_t optimized = 0; optimized < 2; optimized++)
    {
        built_program_t built = {};
        bytecode::verified_program_t program = {};
        bool generated = generate_text(context, text, optimized == 1, false, &built, &program);
        if (!generated)
        {
            core::string_builder_t said = {.bytes = {.allocator = context->allocator}};
            bool rendered = diagnostics::render_text(&built.diagnostics, &built.registry, &said);
            printf("%s (optimized %u): not generated: %.*s\n", name, optimized, rendered ? static_cast<int>(said.bytes.count) : 0, said.bytes.data);
            core::destroy(&said);
        }
        PYCO_SCRIPT_REQUIRE(context, generated);
        uint32_t function = function_named(&program, "f");
        PYCO_SCRIPT_REQUIRE(context, function != UINT32_MAX);
        const uint64_t arguments[1] = {1};
        PYCO_SCRIPT_CHECK(context, verifies_audited(context, &program, name));
        PYCO_SCRIPT_CHECK(context, vm_runs_alike(context, &program, function, {arguments, 1}, limits, name));
        evaluator::outcome_t outcome = {.allocator = context->allocator};
        evaluator::ran_t ran = evaluator::run(bytecode::program(&program), function, {arguments, 1}, limits, &outcome, evaluator::mode_t::checking);
        bool held = ran == evaluator::ran_t::ran && outcome.trap == trap && (trap != bytecode::trap_t::none || (outcome.results.count == 1 && outcome.results.data[0] == result));
        if (!held)
        {
            printf("%s (optimized %u): ran %u, trap %u, %u results, first %llu\n", name, optimized, static_cast<uint32_t>(ran), static_cast<uint32_t>(outcome.trap), outcome.results.count,
                   static_cast<unsigned long long>(outcome.results.count > 0 ? outcome.results.data[0] : 0));
        }
        PYCO_SCRIPT_CHECK(context, held);
        evaluator::destroy(&outcome);
        bytecode::destroy(&program);
        destroy(&built);
    }
}

void runs_to(test::context_t *context, const char *name, const char *text, uint64_t result, bytecode::trap_t trap)
{
    _runs_to(context, name, text, result, trap);
}

void an_element_is_written_through_its_reference(test::context_t *context)
{
    // 06 R4: a record element written through its reference, at O0 and optimized, the VM's run held to the
    // evaluator's in both stack modes (vm_runs_alike) and the checking evaluator's result exact:
    // - a reference loop over an array whose storage another variable shares, so the writable reference makes the array
    //   its own first (R5) and the other keeps its value: 1 x 100 + 11;
    // - a nested element written through its path, `grid[1][n].x += 40`: 43;
    // - an element argument past the array's length, which traps `index_out_of_bounds` at its binding;
    // - AQ207's: a method's receiver through an element, its indexes before the arguments and its binding after them,
    //   so an argument's trap comes first, a by-value argument is copied before a writable binding, and an array's
    //   writing method through an element may read the array in its arguments;
    // - AQ211's: a by-value walk of a fixed array under each of 06-3's writes of it, which walks a snapshot.
    struct row_t
    {
        const char *name;
        const char *text;
        uint64_t result;
        bytecode::trap_t trap;
    };
#define PYCO_SCRIPT_CELL "cell :: struct { x int, y int }\n\n"
    static const row_t ROWS[] = {
        {"a reference loop over shared storage", PYCO_SCRIPT_CELL "f :: function(n int) int {\n    a := [cell{ .x = n }, cell{ .x = 2 }]\n    b := a\n    for &mutable c in a {\n        c.x += 10\n    }\n    return b[0].x * 100 + a[0].x\n}\n\nmain :: function() int {\n    return f(1)\n}\n", 111, bytecode::trap_t::none},
        {"an array written between two reference loops", PYCO_SCRIPT_CELL "f :: function(n int) int {\n    a := [cell{ .x = n }]\n    b := [cell{ .x = 2 }]\n    for &mutable c in a {\n        c.x += 1\n    }\n    a.push(cell{ .x = 5 })\n    for &mutable d in b {\n        d.x += a.length()\n    }\n    return a[0].x * 100 + b[0].x\n}\n\nmain :: function() int {\n    return f(1)\n}\n", 204, bytecode::trap_t::none},
        {"an array written between two element arguments", PYCO_SCRIPT_CELL "look :: function(&c cell) int {\n    return c.x\n}\n\nf :: function(n int) int {\n    a := [cell{ .x = n }]\n    b := [cell{ .x = 2 }]\n    total := look(a[0])\n    a.push(cell{ .x = 5 })\n    total += look(b[0])\n    return total * 10 + a.length()\n}\n\nmain :: function() int {\n    return f(1)\n}\n", 32, bytecode::trap_t::none},
        {"a nested element written", PYCO_SCRIPT_CELL "f :: function(n int) int {\n    grid := [[cell{ .x = n }], [cell{ .x = 2 }, cell{ .x = 3 }]]\n    grid[1][n].x += 40\n    return grid[1][1].x\n}\n\nmain :: function() int {\n    return f(1)\n}\n", 43, bytecode::trap_t::none},
        {"an element argument past the length", PYCO_SCRIPT_CELL "bump :: function(&mutable c cell) {\n    c.x += 1\n}\n\nf :: function(n int) int {\n    a := [cell{ .x = n }]\n    bump(&mutable a[n + 4])\n    return a[0].x\n}\n\nmain :: function() int {\n    return f(1)\n}\n", 0, bytecode::trap_t::index_out_of_bounds},
        // AQ207: a method's receiver through an element is found after every argument, as a `&mutable` or `&` one is.
        {"a receiver's bounds after its argument's trap", PYCO_SCRIPT_CELL "cell.grow :: mutable function(amount int) {\n    this.x += amount\n}\n\nf :: function(n int) int {\n    cells := [cell{ .x = n }]\n    zero := n - 1\n    cells[9].grow(1 / zero)\n    return cells[0].x\n}\n\nmain :: function() int {\n    return f(1)\n}\n", 0, bytecode::trap_t::division_by_zero},
        {"an array method's receiver bounds after its argument's trap", "split :: function(a int, b int) int {\n    return a / b\n}\n\nf :: function(n int) int {\n    grid := [[n], [2]]\n    zero := n - 1\n    grid[7].push(split(1, zero))\n    return grid.length()\n}\n\nmain :: function() int {\n    return f(1)\n}\n", 0, bytecode::trap_t::division_by_zero},
        {"a by-value argument copied before its receiver's binding", PYCO_SCRIPT_CELL "cell.absorb :: mutable function(others []cell) {\n    this.x += others.length()\n}\n\nf :: function(n int) int {\n    cells := [cell{ .x = n }, cell{ .x = 2 }]\n    cells[0].absorb(cells)\n    return cells[0].x * 10 + cells.length()\n}\n\nmain :: function() int {\n    return f(1)\n}\n", 32, bytecode::trap_t::none},
        {"a push through an element reading its array", "f :: function(n int) int {\n    grid := [[n], [2, 3]]\n    grid[n].push(grid.length())\n    return grid[1].length() * 10 + grid[1][2]\n}\n\nmain :: function() int {\n    return f(1)\n}\n", 32, bytecode::trap_t::none},
        {"an insert through an element reading another", "f :: function(n int) int {\n    grid := [[n], [5, 6]]\n    grid[0].insert(0, grid[1][0])\n    return grid[0][0] * 10 + grid[0].length()\n}\n\nmain :: function() int {\n    return f(1)\n}\n", 52, bytecode::trap_t::none},
        {"a fixed array's element written at a constant index once its references are dead (R43 counts)", PYCO_SCRIPT_CELL "bin :: struct { items []cell, n int }\n\nf :: function(n int) int {\n    fs := [2]bin{}\n    fs[0].items.push(cell{ .x = n })\n    for &mutable c in fs[0].items {\n        c.x += 1\n    }\n    fs[1].n = 5\n    for &mutable b in fs {\n        b.n += 1\n    }\n    fs[1].n += 10\n    return fs[0].items[0].x * 100 + fs[1].n\n}\n\nmain :: function() int {\n    return f(1)\n}\n", 216, bytecode::trap_t::none},
        {"a scalar field's receiver through an element", "meters :: distinct int\n\nmeters.grow :: mutable function(amount int) {\n    this = this + meters(amount)\n}\n\nholder :: struct { m meters, k int }\n\nf :: function(n int) int {\n    hs := [holder{ .m = meters(n) }, holder{}]\n    hs[0].m.grow(hs.length())\n    return int(hs[0].m)\n}\n\nmain :: function() int {\n    return f(1)\n}\n", 3, bytecode::trap_t::none},
        // AQ211: each way 06-3 adds to write an array but by its name is a write for a by-value walk of it, which
        // then walks a snapshot (09, AQ188).
        {"a reference loop's scalar stores under a by-value walk", "f :: function(n int) int {\n    grid := [3]int{}\n    grid[0] = n\n    grid[1] = 2\n    grid[2] = 3\n    total := 0\n    for value in grid {\n        for &mutable slot in grid {\n            slot += 10\n        }\n        total += value\n    }\n    return grid[0] * 100 + total\n}\n\nmain :: function() int {\n    return f(1)\n}\n", 3106, bytecode::trap_t::none},
        {"a reference loop's record bindings under a by-value walk", PYCO_SCRIPT_CELL "f :: function(n int) int {\n    cells := [2]cell{}\n    cells[0] = cell{ .x = n }\n    cells[1] = cell{ .x = 2 }\n    total := 0\n    for c in cells {\n        for &mutable d in cells {\n            d.x += 10\n        }\n        total += c.x\n    }\n    return cells[0].x * 100 + total\n}\n\nmain :: function() int {\n    return f(1)\n}\n", 2103, bytecode::trap_t::none},
        {"a reference loop over a field under a by-value walk of it", PYCO_SCRIPT_CELL "holder :: struct { cells [2]cell }\n\nf :: function(n int) int {\n    h := holder{}\n    h.cells[0] = cell{ .x = n }\n    h.cells[1] = cell{ .x = 2 }\n    total := 0\n    for c in h.cells {\n        for &mutable d in h.cells {\n            d.x += 10\n        }\n        total += c.x\n    }\n    return h.cells[0].x * 100 + total\n}\n\nmain :: function() int {\n    return f(1)\n}\n", 2103, bytecode::trap_t::none},
        {"a write through an element path under a by-value walk", PYCO_SCRIPT_CELL "f :: function(n int) int {\n    cells := [2]cell{}\n    cells[0] = cell{ .x = n }\n    cells[1] = cell{ .x = 2 }\n    total := 0\n    for c in cells {\n        cells[1].x += 10\n        total += c.x\n    }\n    return cells[1].x * 100 + total\n}\n\nmain :: function() int {\n    return f(1)\n}\n", 2203, bytecode::trap_t::none},
        {"a writing method through an element under a by-value walk", "f :: function(n int) int {\n    rows := [2][]int{}\n    rows[1] = [7]\n    total := n - 1\n    for r in rows {\n        rows[1].push(5)\n        total += r.length()\n    }\n    return rows[1].length() * 100 + total\n}\n\nmain :: function() int {\n    return f(1)\n}\n", 301, bytecode::trap_t::none},
        {"an element passed by `&mutable` under a by-value walk", PYCO_SCRIPT_CELL "bump :: function(&mutable c cell) {\n    c.x += 10\n}\n\nf :: function(n int) int {\n    cells := [2]cell{}\n    cells[0] = cell{ .x = n }\n    cells[1] = cell{ .x = 2 }\n    total := 0\n    for c in cells {\n        bump(&mutable cells[1])\n        total += c.x\n    }\n    return cells[1].x * 100 + total\n}\n\nmain :: function() int {\n    return f(1)\n}\n", 2203, bytecode::trap_t::none},
        {"a mutable method on an element under a by-value walk", PYCO_SCRIPT_CELL "cell.grow :: mutable function(amount int) {\n    this.x += amount\n}\n\nf :: function(n int) int {\n    cells := [2]cell{}\n    cells[0] = cell{ .x = n }\n    cells[1] = cell{ .x = 2 }\n    total := 0\n    for c in cells {\n        cells[1].grow(10)\n        total += c.x\n    }\n    return cells[1].x * 100 + total\n}\n\nmain :: function() int {\n    return f(1)\n}\n", 2203, bytecode::trap_t::none},
    };
#undef PYCO_SCRIPT_CELL
    for (const row_t &row : ROWS)
    {
        _runs_to(context, row.name, row.text, row.result, row.trap);
    }
}

// ---- where a write's parts are evaluated and its place is bound (04, 08, AQ616 to AQ619) ----------------------------

static const char _WRITES[] =
                           "point :: struct { x int, y int = 2 }\n"
                           "\n"
                           "point.bump :: mutable function() { this.x += 100 }\n"
                           "\n"
                           "point.take :: mutable function() int {\n"
                           "    this.x += 100\n"
                           "    return this.x\n"
                           "}\n"
                           "\n"
                           "point.grow :: mutable function(more int) point {\n"
                           "    this.x += more\n"
                           "    return point { .x = this.x }\n"
                           "}\n"
                           "\n"
                           "point.seen :: function() int { return this.x }\n"
                           "\n"
                           "meters :: distinct int\n"
                           "\n"
                           "meters.up :: mutable function() { this = meters(int(this) + 100) }\n"
                           "\n"
                           "steps :: interface {\n"
                           "    step :: mutable function() int,\n"
                           "    at :: function() int,\n"
                           "}\n"
                           "\n"
                           "walker :: struct { n int }\n"
                           "\n"
                           "walker.step :: mutable function() int {\n"
                           "    this.n += 100\n"
                           "    return this.n\n"
                           "}\n"
                           "\n"
                           "walker.at :: function() int { return this.n }\n"
                           "\n"
                           "hold :: struct { o ?point = point { .x = 7 }, m [string: int] = [\"a\": 1], l []int = [1, 2, 3], c [3]int = [1, 2, 0], k int = 2, v vec3 = vec3(1.0, 2.0, 3.0), s string = \"ab\", w ?meters = meters(7), g [][]int = [[1, 2], [2, 0]] }\n"
                           "\n"
                           "hold.write :: mutable function(at int) {\n"
                           "    this.g[at][this.g[0][0]] = this.g[1][0] + 7\n"
                           "}\n"
                           "\n"
                           "spot :: struct { x int }\n"
                           "\n"
                           "next :: function(&mutable n int) int {\n"
                           "    n += 1\n"
                           "    return n\n"
                           "}\n"
                           "\n"
                           "pair :: function(&mutable n int) (int, int) {\n"
                           "    n += 2\n"
                           "    return n - 1, n\n"
                           "}\n"
                           "\n";
// A program: `declared`, then `f`, its body `made` and `body`, whose statements "; " parts.
struct write_t
{
    const char *name;
    const char *declared;
    const char *made;
    const char *body;
    uint64_t result;
    bytecode::trap_t trap;
};

// Appends a text, `%` in it a call that counts `n` up by 1, `@` the place, and "; " a statement's end; false past the
// room.
static bool _append_statements(char *out, size_t size, size_t *at, const char *text, const char *place)
{
    bool kept = true;
    for (const char *next = text; *next != '\0' && kept; next++)
    {
        bool parted = next[0] == ';' && next[1] == ' ';
        const char *part = parted ? "\n    " : *next == '%' ? "next(&mutable n)" : *next == '@' ? place : nullptr;
        int written = part != nullptr ? snprintf(out + *at, size - *at, "%s", part) : snprintf(out + *at, size - *at, "%c", *next);
        kept = written >= 0 && static_cast<size_t>(written) < size - *at;
        *at += kept ? static_cast<size_t>(written) : 0;
        next += parted ? 1 : 0;
    }
    return kept;
}

static void _write_runs(test::context_t *context, const write_t &row, const char *place)
{
    static char text[8192];
    int head = snprintf(text, sizeof text, "%s%sf :: function(one int) int {\n    ", _WRITES, row.declared != nullptr ? row.declared : "");
    size_t at = head > 0 ? static_cast<size_t>(head) : sizeof text;
    bool kept = at < sizeof text && (row.made == nullptr || _append_statements(text, sizeof text, &at, row.made, place)) && _append_statements(text, sizeof text, &at, row.body, place) &&
                _append_statements(text, sizeof text, &at, "\n}\n\nmain :: function() int {\n    return f(1)\n}\n", place);
    PYCO_SCRIPT_REQUIRE(context, kept);
    _runs_to(context, row.name, text, row.result, row.trap);
}

void a_targets_parts_come_before_its_values(test::context_t *context)
{
    // 04's order: every target's indexes and map keys, in order, then every value, then each write (AQ618: an array's
    // index was evaluated after the value); and no place is bound for writing while anything is still read or called
    // (AQ616: a map in an array's element was, so a value that read the array ended `faulted`). An index's bounds are
    // checked at the write.
    static const char ONES[] = "n := one - 1; xs := [0, 0, 0, 0, 0]; g := [[0, 0, 0, 0], [0, 0, 0, 0], [0, 0, 0, 0]]; ps := [point{}, point{}, point{}, point{}]; hs := [hold{}, hold{}, hold{}, hold{}]; m := [int: int]{}; ms := [[int: int]{}, [int: int]{}, [int: int]{}, [int: int]{}]; cs := [5]int{}; gs := [3][4]int{}; ";
    static const char TWO[] = "g := [[1, 2], [2, 0]]; hs := [hold{}, hold{}]; ms := [[\"a\": 1], [\"b\": 2]]; ks := [[\"a\", \"b\"], [\"c\"]]; mk := [[1: 1], [2: 2]]; mp := [[1: point { .x = 4 }], [2: point { .x = 5 }]]; gm := [[\"a\": [1]], [\"b\": [2]]]; ";
    static const char TOTAL[] = "total :: function(g [][]int) int {\n    sum := 0\n    for row in g {\n        for v in row { sum += v }\n    }\n    return sum\n}\n\n";
    static const write_t ROWS[] = {
        {"an array's", nullptr, ONES, "xs[%] = % * 10; return xs[1] + xs[2] * 1000", 20, bytecode::trap_t::none},
        {"a fixed array's", nullptr, ONES, "cs[%] = % * 10; return cs[1] + cs[2] * 1000", 20, bytecode::trap_t::none},
        {"an array's in an array's", nullptr, ONES, "g[%][%] = %; return g[1][2]", 3, bytecode::trap_t::none},
        {"a fixed array's in a fixed array's", nullptr, ONES, "gs[%][%] = %; return gs[1][2]", 3, bytecode::trap_t::none},
        {"a record element's", nullptr, ONES, "ps[%] = point { .x = % }; return ps[1].x + ps[2].x * 1000", 2, bytecode::trap_t::none},
        {"an element's field", nullptr, ONES, "ps[%].x = %; return ps[1].x + ps[2].x * 1000", 2, bytecode::trap_t::none},
        {"an element's field's element", nullptr, ONES, "hs[%].l[%] = %; return hs[1].l[2]", 3, bytecode::trap_t::none},
        {"an element's field's cell", nullptr, ONES, "hs[%].c[%] = %; return hs[1].c[2]", 3, bytecode::trap_t::none},
        {"a map's", nullptr, ONES, "m[%] = %; return m[1] ?? 0", 2, bytecode::trap_t::none},
        {"a map's in an array", nullptr, ONES, "ms[%][%] = %; return ms[1][2] ?? 0", 3, bytecode::trap_t::none},
        {"a swizzle's", nullptr, ONES, "hs[%].v.zx = vec2(float(%), float(%)); return int(hs[1].v.z * 10.0 + hs[1].v.x)", 23, bytecode::trap_t::none},
        {"a component's", nullptr, ONES, "hs[%].v.y = float(%); return int(hs[1].v.y)", 2, bytecode::trap_t::none},
        {"a string's", nullptr, ONES, "hs[%].s = \"{%}\"; return hs[1].s.length() * 10 + int(hs[1].s.byte(0)) - 48", 12, bytecode::trap_t::none},
        {"two at once", nullptr, ONES, "xs[%], xs[%] = %, %; return xs[1] * 10 + xs[2]", 34, bytecode::trap_t::none},
        {"two of a call's", nullptr, ONES, "xs[%], xs[%] = pair(&mutable n); return xs[1] * 10 + xs[2]", 34, bytecode::trap_t::none},
        {"an element's and a map's at once", nullptr, ONES, "g[%][%], m[%] = %, %; return g[1][2] * 10 + (m[3] ?? 0)", 45, bytecode::trap_t::none},
        {"an index of the values swapped", nullptr, ONES, "xs[0], xs[1] = 1, 0; xs[xs[0]], xs[0] = 9, 8; return xs[1] * 10 + xs[0]", 98, bytecode::trap_t::none},
        {"an index the value's call changes", nullptr, ONES, "xs[n] = %; return xs[0] * 10 + xs[1]", 10, bytecode::trap_t::none},
        {"a compound's", nullptr, ONES, "xs[%] += %; return xs[1] + xs[2] * 1000", 2, bytecode::trap_t::none},
        {"a compound's in an array's", nullptr, ONES, "g[%][%] += %; return g[1][2]", 3, bytecode::trap_t::none},
        {"a compound field's", nullptr, ONES, "ps[%].x += %; return ps[1].x", 2, bytecode::trap_t::none},
        {"a value that reads another element of its target's array", nullptr, ONES, "xs[0] = 1; xs[1] = 6 / xs[0]; return xs[1]", 6, bytecode::trap_t::none},
        {"a map's text key the value's call changes", "renamed :: function(&mutable s string) int {\n    s = \"b\"\n    return 9\n}\n\n", nullptr, "m := [\"a\": 1]; s := \"a\"; m[s] = renamed(&mutable s); return m.length() * 10 + (m[\"a\"] ?? 0)", 19, bytecode::trap_t::none},
        {"a map's text key a later target's value changes", nullptr, nullptr, "m := [string: int]{}; s := \"a\"; m[s], s = 1, \"b\"; return m[\"a\"] ?? 0", 1, bytecode::trap_t::none},
        {"a map's text key an earlier target writes (AQ621)", nullptr, nullptr, "m := [string: int]{}; s := \"a\"; s, m[s] = \"b\", 5; return m[\"a\"] ?? 0", 5, bytecode::trap_t::none},
        {"a map's record key an earlier target writes a part of (AQ621)", nullptr, nullptr, "m := [spot: int]{}; k := spot { .x = 1 }; k.x, m[k] = 2, 5; return (m[spot { .x = 1 }] ?? 0) * 10 + k.x", 52, bytecode::trap_t::none},
        {"a map's key in the struct an earlier target writes (AQ621)", nullptr, nullptr, "h := hold{}; h.s, h.m[h.s] = \"b\", 5; return (h.m[\"ab\"] ?? 0) * 10 + h.m.length()", 52, bytecode::trap_t::none},
        {"an index past the length after its value's trap", nullptr, ONES, "xs[one + 8] = 1 / n; return 0", 0, bytecode::trap_t::division_by_zero},
        {"an array's bounds after its element's index's trap", nullptr, ONES, "g[one + 8][1 / n] = 1; return 0", 0, bytecode::trap_t::division_by_zero},
        {"an index past the length", nullptr, ONES, "xs[one + 8] = %; return 0", 0, bytecode::trap_t::index_out_of_bounds},
        {"a map's own value", nullptr, TWO, "ms[1][\"b\"] = (ms[1][\"b\"] ?? 0) + 4; return ms[1][\"b\"] ?? 0", 6, bytecode::trap_t::none},
        {"another map's value", nullptr, TWO, "ms[1][\"b\"] = ms[0][\"a\"] ?? 0; return ms[1][\"b\"] ?? 0", 1, bytecode::trap_t::none},
        {"a map's length", nullptr, TWO, "ms[1][\"c\"] = ms.length() + ms[1].length(); return ms[1][\"c\"] ?? 0", 3, bytecode::trap_t::none},
        {"a key of the maps", nullptr, TWO, "mk[1][mk[0].keys()[0]] = 9; return mk[1][1] ?? 0", 9, bytecode::trap_t::none},
        {"a key and a value of the maps", nullptr, TWO, "mk[1][mk[0][1] ?? 0] = mk[1][2] ?? 0; return mk[1][1] ?? 0", 2, bytecode::trap_t::none},
        {"a text key of the elements", nullptr, TWO, "hs[1].m[hs[0].s] = hs[0].k + 5; return hs[1].m[\"ab\"] ?? 0", 7, bytecode::trap_t::none},
        {"a map's in an element's field", nullptr, TWO, "hs[1].m[\"a\"] = (hs[1].m[\"a\"] ?? 0) + (hs[0].m[\"a\"] ?? 0); return hs[1].m[\"a\"] ?? 0", 2, bytecode::trap_t::none},
        {"a record value of the maps", nullptr, TWO, "mp[1][2] = must(mp[0][1]); return must(mp[1][2]).x", 4, bytecode::trap_t::none},
        {"a record value of its own map", nullptr, TWO, "mp[1][3] = must(mp[1][2]); return must(mp[1][3]).x", 5, bytecode::trap_t::none},
        {"an array value of the maps", nullptr, TWO, "gm[1][\"b\"] = gm[0][\"a\"] ?? []int{}; return must(gm[1][\"b\"])[0]", 1, bytecode::trap_t::none},
        {"a call that takes the maps", "total :: function(ms [][string: int]) int {\n    sum := 0\n    for m in ms {\n        for v in m { sum += v }\n    }\n    return sum\n}\n\n", TWO, "ms[1][\"b\"] = total(ms); return ms[1][\"b\"] ?? 0", 3, bytecode::trap_t::none},
        {"a value that writes the maps", "emptied :: function(&mutable ms [][string: int]) int {\n    ms[0].clear()\n    return 9\n}\n\n", TWO, "ms[1][\"b\"] = emptied(&mutable ms); return ms.length() * 10 + (ms[1][\"b\"] ?? 0)", 29, bytecode::trap_t::none},
        {"an array's index of itself", nullptr, TWO, "g[1][g[0][0]] = 5; return g[1][1]", 5, bytecode::trap_t::none},
        {"a value of the arrays", nullptr, TWO, "g[1][g[0][0]] = g[1][0] + g[0][1]; return g[1][1]", 4, bytecode::trap_t::none},
        {"both indexes of the arrays", nullptr, TWO, "g[g[0][0]][g[1][0] - 1] = g[0][1] + 5; return g[1][1]", 7, bytecode::trap_t::none},
        {"an element's field's element", nullptr, TWO, "hs[1].l[hs[0].l[0]] = 9; return hs[1].l[1]", 9, bytecode::trap_t::none},
        {"an element's field's cell", nullptr, TWO, "hs[1].c[hs[0].c[0]] = 9; return hs[1].c[1]", 9, bytecode::trap_t::none},
        {"a deep one", nullptr, TWO, "hs[1].g[hs[0].g[0][0]][hs[1].g[0][0] - 1] = 9; return hs[1].g[1][0]", 9, bytecode::trap_t::none},
        {"this", nullptr, TWO, "hs[1].write(1); return hs[1].g[1][1]", 9, bytecode::trap_t::none},
        {"an element's field from it", nullptr, TWO, "hs[1].k = hs[hs[0].k - 1].k + hs[0].l[2]; return hs[1].k", 5, bytecode::trap_t::none},
        {"a swizzle's index", nullptr, TWO, "hs[hs[0].k - 1].v.zx = hs[0].v.xy; return int(hs[1].v.z * 10.0 + hs[1].v.x)", 12, bytecode::trap_t::none},
        {"a compound's index of itself", nullptr, TWO, "g[1][g[0][0]] += g[0][1]; return g[1][1]", 2, bytecode::trap_t::none},
        {"an increment's index of itself", nullptr, TWO, "g[1][g[0][0]]++; return g[1][1]", 1, bytecode::trap_t::none},
        {"a deep increment's", nullptr, TWO, "hs[1].g[hs[0].g[0][0]][hs[1].g[0][0]]++; return hs[1].g[1][1]", 1, bytecode::trap_t::none},
        {"an increment field's", nullptr, TWO, "hs[hs[0].l[0]].k++; return hs[1].k", 3, bytecode::trap_t::none},
        {"a push's argument", nullptr, TWO, "g[1].push(g[0][1]); return g[1][2]", 2, bytecode::trap_t::none},
        {"a remove's argument", nullptr, TWO, "_ = mk[1].remove(mk[1].keys()[0]); return mk[1].length()", 0, bytecode::trap_t::none},
        {"a string's piece", nullptr, TWO, "hs[1].s += hs[0].s + hs[1].s; return hs[1].s.length()", 6, bytecode::trap_t::none},
        {"a string element's piece", nullptr, TWO, "ks[1][0] += ks[0][0] + ks[1][0]; return ks[1][0].length()", 3, bytecode::trap_t::none},
        {"two at once", nullptr, TWO, "g[1][g[0][0]], g[0][g[1][1]] = g[0][1], g[1][0]; return g[1][1] * 10 + g[0][0]", 22, bytecode::trap_t::none},
        {"two maps at once", nullptr, TWO, "ms[1][\"b\"], ms[0][\"a\"] = ms[0][\"a\"] ?? 0, ms[1][\"b\"] ?? 0; return (ms[1][\"b\"] ?? 0) * 10 + (ms[0][\"a\"] ?? 0)", 12, bytecode::trap_t::none},
        {"a record element of the arrays", nullptr, nullptr, "ps := [[point { .x = 1 }], [point { .x = 2 }, point{}]]; ps[1][ps[0][0].x] = ps[1][0]; return ps[1][1].x", 2, bytecode::trap_t::none},
        {"an index and a value of calls that take the arrays", TOTAL, TWO, "g[1][total(g) - 4] = total(g); return g[1][1]", 5, bytecode::trap_t::none},
        {"an increment's index of a call that takes the arrays", TOTAL, TWO, "g[1][total(g) - 4]++; return g[1][1]", 1, bytecode::trap_t::none},
        {"a reference loop's subject of a call that takes the arrays", "count :: function(g [][][]int) int { return g.length() }\n\n", nullptr, "g := [[[1, 2], [3]], [[4], [5, 6]]]; for &mutable v in g[1][count(g) - 1] { v += 1 }; return g[1][1][0] * 10 + g[1][1][1]", 67, bytecode::trap_t::none},
        {"a reference loop's element's map by its own text", nullptr, TWO, "for &mutable h in hs { h.m[h.s] = h.k + 1 }; return hs[1].m[\"ab\"] ?? 0", 3, bytecode::trap_t::none},
    };
    for (const write_t &row : ROWS)
    {
        _write_runs(context, row, "");
    }
}

void a_step_writes_its_optional_where_it_stands(test::context_t *context)
{
    // 08: `maybe?.method()` of a `mutable` method changes the value the optional holds, in place, wherever that is
    // (AQ617: behind an index it changed a copy), and of an interface's `mutable` member too (AQ619: on a field it
    // ended `faulted`). Each place by each use, the optional holding 7; then the other roads to one.
    struct place_t
    {
        const char *made;
        const char *path;
    };
    static const char DEEP[] = "deep :: struct { l []?point = [point { .x = 1 }, point { .x = 7 }], c [3]?point }\n\n";
    static const place_t PLACES[] = {
        {"o := ?point{}; o = point { .x = 7 }", "o"},
        {"h := hold{}", "h.o"},
        {"xs := [?point{}, ?point{}]; xs[1] = point { .x = 7 }", "xs[1]"},
        {"xs := [hold{}, hold{}]", "xs[1].o"},
        {"xs := [2]?point{}; xs[1] = point { .x = 7 }", "xs[1]"},
        {"d := deep{}", "d.l[1]"},
        {"d := deep{}; d.c[2] = point { .x = 7 }", "d.c[2]"},
        {"xs := [[?point{}], [?point{}, ?point{}]]; xs[1][1] = point { .x = 7 }", "xs[1][1]"},
        {"ds := [deep{}, deep{}]", "ds[1].l[1]"},
        {"ds := [deep{}, deep{}]", "ds[ds[0].l.length() - 1].l[1]"},
    };
    static const write_t USES[] = {
        {"nothing given", DEEP, nullptr, "; @?.bump(); return must(@).x", 107, bytecode::trap_t::none},
        {"a value given", DEEP, nullptr, "; got := @?.take() ?? 0; return got * 1000 + must(@).x", 107107, bytecode::trap_t::none},
        {"a record given", DEEP, nullptr, "; got := @?.grow(3); return must(got).x * 1000 + must(@).x", 10010, bytecode::trap_t::none},
        {"a step after it", DEEP, nullptr, "; got := @?.grow(3)?.seen() ?? 0; return got * 1000 + must(@).x", 10010, bytecode::trap_t::none},
        {"an argument read from it", DEEP, nullptr, "; got := @?.grow(@?.x ?? 0); return must(got).x * 1000 + must(@).x", 14014, bytecode::trap_t::none},
        {"a method that only reads", DEEP, nullptr, "; return (@?.seen() ?? 0) + must(@).x", 14, bytecode::trap_t::none},
        {"twice", DEEP, nullptr, "; @?.bump(); @?.bump(); return must(@).x", 207, bytecode::trap_t::none},
        {"none there", DEEP, nullptr, "; @ = none; @?.bump(); return if @ == none then 3 else 4", 3, bytecode::trap_t::none},
        {"a copy kept beside", DEEP, nullptr, "; kept := @; @?.bump(); return must(kept).x * 1000 + must(@).x", 7107, bytecode::trap_t::none},
    };
    char name[128];
    for (const place_t &place : PLACES)
    {
        for (const write_t &use : USES)
        {
            write_t row = use;
            snprintf(name, sizeof name, "%s, %s", place.path, use.name);
            row.name = name;
            row.made = place.made;
            _write_runs(context, row, place.path);
        }
    }
    static const char WALK[] = "walk :: struct { k int, s ?steps }\n\nouter :: struct { k int, w walk }\n\n";
    static const place_t INTERFACES[] = {
        {"o := ?steps{}; o = walker { .n = 7 }", "o"},
        {"h := walk{}; h.s = walker { .n = 7 }", "h.s"},
        {"d := outer{}; d.w.s = walker { .n = 7 }", "d.w.s"},
        {"xs := [?steps{}, ?steps{}]; xs[1] = walker { .n = 7 }", "xs[1]"},
        {"xs := [walk{}, walk{}]; xs[1].s = walker { .n = 7 }", "xs[1].s"},
        {"xs := [2]?steps{}; xs[1] = walker { .n = 7 }", "xs[1]"},
        {"xs := [2]walk{}; xs[1].s = walker { .n = 7 }", "xs[1].s"},
    };
    static const write_t MEMBERS[] = {
        {"an interface's member", WALK, nullptr, "; got := @?.step() ?? 0; return got * 1000 + (@?.at() ?? 0)", 107107, bytecode::trap_t::none},
        {"an interface's member, a copy kept beside", WALK, nullptr, "; kept := @; _ = @?.step(); return (kept?.at() ?? 0) * 1000 + (@?.at() ?? 0)", 7107, bytecode::trap_t::none},
        {"an interface's member, none there", WALK, nullptr, "; @ = none; got := @?.step() ?? 4; return got", 4, bytecode::trap_t::none},
    };
    for (const place_t &place : INTERFACES)
    {
        for (const write_t &use : MEMBERS)
        {
            write_t row = use;
            snprintf(name, sizeof name, "%s, %s", place.path, use.name);
            row.name = name;
            row.made = place.made;
            _write_runs(context, row, place.path);
        }
    }
    static const write_t ROADS[] = {
        {"a distinct number's field", nullptr, nullptr, "h := hold{}; h.w?.up(); return int(must(h.w))", 107, bytecode::trap_t::none},
        {"a distinct number's element", nullptr, nullptr, "xs := [?meters{}, ?meters{}]; xs[1] = meters(7); xs[1]?.up(); return int(must(xs[1]))", 107, bytecode::trap_t::none},
        {"a distinct number's element's field", nullptr, nullptr, "xs := [hold{}, hold{}]; xs[1].w?.up(); return int(must(xs[1].w))", 107, bytecode::trap_t::none},
        {"a span's element", "change :: function(&mutable s span[?point]) { s[1]?.bump() }\n\n", nullptr, "xs := [?point{}, ?point{}]; xs[1] = point { .x = 7 }; change(&mutable xs); return must(xs[1]).x", 107, bytecode::trap_t::none},
        {"a span's element's field", "change :: function(&mutable s span[hold]) { s[1].o?.bump() }\n\n", nullptr, "xs := [hold{}, hold{}]; change(&mutable xs); return must(xs[1].o).x", 107, bytecode::trap_t::none},
        {"a reference's element", "change :: function(&mutable xs []hold) { xs[1].o?.bump() }\n\n", nullptr, "xs := [hold{}, hold{}]; change(&mutable xs); return must(xs[1].o).x", 107, bytecode::trap_t::none},
        {"this's field and its element", "nest :: struct { h hold, l []hold = [hold{}] }\n\nnest.change :: mutable function() {\n    this.h.o?.bump()\n    this.l[0].o?.bump()\n}\n\n", nullptr, "d := nest{}; d.change(); return must(d.h.o).x + must(d.l[0].o).x", 214, bytecode::trap_t::none},
        {"a reference loop's elements", nullptr, nullptr, "xs := [hold{}, hold{}]; for &mutable h in xs { h.o?.bump() }; return must(xs[0].o).x + must(xs[1].o).x", 214, bytecode::trap_t::none},
        {"a map's binding", nullptr, nullptr, "m := [\"a\": hold{}]; if &mutable h := m[\"a\"] { h.o?.bump() }; return must(must(m[\"a\"]).o).x", 107, bytecode::trap_t::none},
        {"a map's binding's interface", "walk :: struct { k int, s ?steps }\n\n", nullptr, "m := [\"a\": walk{ .s = walker { .n = 7 } }]; if &mutable w := m[\"a\"] { _ = w.s?.step() }; return must(must(m[\"a\"]).s).at()", 107, bytecode::trap_t::none},
        {"this's interface", "walk :: struct { k int, s ?steps }\n\nwalk.go :: mutable function() int { return this.s?.step() ?? 0 }\n\n", nullptr, "w := walk{ .s = walker { .n = 7 } }; return w.go() * 1000 + must(w.s).at()", 107107, bytecode::trap_t::none},
        {"an index past the length", nullptr, nullptr, "xs := [hold{}]; xs[one].o?.bump(); return 0", 0, bytecode::trap_t::index_out_of_bounds},
    };
    for (const write_t &row : ROADS)
    {
        _write_runs(context, row, "");
    }
}

// The input's unpaid limit for the case below, which the loop's first `last` passes.
static constexpr uint64_t UNPAID_LIMIT = 300;

void a_spent_count_ends_the_run_at_its_walk(test::context_t *context)
{
    // AQ204: a walk by `_count` refused past the input's unpaid limit ends the run `unpaid` at once, whichever row
    // called the walk: an array of strings' `last` each step to a budget, under a limit its walk passes, ends within
    // the loop's first steps, not at its end.
    const char *text = "f :: function(n int) int {\n    xs := [\"ab{n}\", \"cd\"]\n    total := 0\n    for _ in 0 ..< 100 {\n        l := xs.last()\n        total += if l == none then 0 else 1\n    }\n    return total\n}\n\nmain :: function() int {\n    return f(1)\n}\n";
    built_program_t built = {};
    bytecode::verified_program_t program = {};
    PYCO_SCRIPT_REQUIRE(context, generate_text(context, text, false, false, &built, &program));
    uint32_t function = function_named(&program, "f");
    PYCO_SCRIPT_REQUIRE(context, function != UINT32_MAX);
    const uint64_t arguments[1] = {1};
    uint64_t spent = 0;
    evaluator::outcome_t outcome = {.allocator = context->allocator};
    evaluator::ran_t ran = evaluator::run(bytecode::program(&program), function, {arguments, 1}, {.recursion_limit = 16, .step_budget = 100000, .unpaid = &spent, .unpaid_limit = UNPAID_LIMIT}, &outcome, evaluator::mode_t::trusting);
    bool held = ran == evaluator::ran_t::unpaid && outcome.steps < 10 && outcome.unpaid_by_class[static_cast<uint32_t>(evaluator::unpaid_class_t::counted)] > 0;
    if (!held)
    {
        printf("a spent count's walk: ran %u, %llu steps, %llu unpaid bytes (copied %llu, counted %llu)\n", static_cast<uint32_t>(ran), static_cast<unsigned long long>(outcome.steps), static_cast<unsigned long long>(outcome.unpaid_bytes),
               static_cast<unsigned long long>(outcome.unpaid_by_class[0]), static_cast<unsigned long long>(outcome.unpaid_by_class[3]));
    }
    PYCO_SCRIPT_CHECK(context, held);
    evaluator::destroy(&outcome);
    bytecode::destroy(&program);
    destroy(&built);
}

void a_deep_comparison_refused_ends_out_of_memory(test::context_t *context)
{
    // 06 R25, R46: `==` of two trees 1,000 deep, sharing one storage, walks past its own stack's entries into the run
    // allocator's. With that first spill refused the compare ends `out_of_memory`, never `budget_exhausted`, and the
    // trap's release leaves nothing live; with it allowed the trees are equal. `built` makes the same allocations up to
    // the compare and none after, so its count places the spill.
    const char *text = "node :: struct { value int, children []node }\n\nbuild :: function(depth int) node {\n    tree := node{ .value = -1 }\n    for index in 0 ..< depth {\n        outer := node{ .value = index }\n"
                       "        outer.children.push(tree)\n        tree = outer\n    }\n    return tree\n}\n\nbuilt :: function(depth int) bool {\n    a := build(depth)\n    b := a\n    return a.value == b.value\n}\n\n"
                       "compared :: function(depth int) bool {\n    a := build(depth)\n    b := a\n    return a == b\n}\n\nmain :: function() bool {\n    return compared(3) && built(3)\n}\n";
    for (uint32_t optimized = 0; optimized < 2; optimized++)
    {
        built_program_t built = {};
        bytecode::verified_program_t program = {};
        PYCO_SCRIPT_REQUIRE(context, generate_text(context, text, optimized == 1, false, &built, &program));
        uint32_t building = function_named(&program, "built");
        uint32_t comparing = function_named(&program, "compared");
        PYCO_SCRIPT_REQUIRE(context, building != UINT32_MAX && comparing != UINT32_MAX);
        const uint64_t depth[1] = {1000};
        vm::context_t machine = {};
        PYCO_SCRIPT_REQUIRE(context, vm::create({.allocator = context->allocator, .recursion_limit = 64, .step_budget = 1000000, .register_capacity = 0, .relocate_at_every_call = false}, &machine));
        core::tracking_allocator_t counting = {.parent = context->allocator};
        uint64_t result = 0;
        bool held = vm::run(&machine, &program, building, {depth, 1}, &result, core::allocator_of(&counting)) == vm::ran_t::returned && result == 1 && core::live_count(&counting) == 0;
        uint64_t before = core::allocation_count(&counting);
        core::tracking_allocator_t whole = {.parent = context->allocator};
        held = held && vm::run(&machine, &program, comparing, {depth, 1}, &result, core::allocator_of(&whole)) == vm::ran_t::returned && result == 1 && core::allocation_count(&whole) > before && core::live_count(&whole) == 0;
        core::tracking_allocator_t refusing = {.parent = context->allocator, .fail_at = before + 1};
        vm::ran_t ran = vm::run(&machine, &program, comparing, {depth, 1}, &result, core::allocator_of(&refusing));
        held = held && ran == vm::ran_t::trapped && machine.trap == bytecode::trap_t::out_of_memory && core::live_count(&refusing) == 0;
        if (!held)
        {
            printf("a deep comparison refused, %s: %llu allocations to the compare, %llu with it; refused: ran %u, trap %u, %u live\n", optimized == 1 ? "optimized" : "at O0", static_cast<unsigned long long>(before),
                   static_cast<unsigned long long>(core::allocation_count(&whole)), static_cast<uint32_t>(ran), static_cast<uint32_t>(machine.trap), core::live_count(&refusing));
        }
        PYCO_SCRIPT_CHECK(context, held);
        refusing.fail_at = 0;
        core::destroy(&refusing);
        core::destroy(&whole);
        core::destroy(&counting);
        vm::destroy(&machine);
        bytecode::destroy(&program);
        destroy(&built);
    }
}

void allowed_element_pairs_verify_and_run_alike(test::context_t *context)
{
    // R43: every pair of references 09 and 11 allow verifies and runs alike, at O0 and optimized, the VM held to the
    // evaluator, each shape through three roots: a local, a struct's field and a `&mutable` parameter. Each overlapping
    // shape is refused by the checker (E0511, E1101); the bytecode fuzz's aimed mutations of the same shapes meet the
    // verifier's rules.
    struct shape_t
    {
        const char *name;
        const char *body; // `A` and `B` the two arrays of `cell`, `total` an `int` the body adds to
        const char *refused; // the checker's code, or none
    };
    static const shape_t SHAPES[] = {
        {"a read element beside a writable one of another array", "    total += both(A[0], &mutable B[0])\n", nullptr},
        {"two read elements of one array", "    total += pair(A[0], A[1])\n", nullptr},
        {"an element and its array, both by `&`", "    total += with(A[0], A)\n", nullptr},
        {"a writable element beside its array by value", "    total += copied(&mutable A[0], A)\n", nullptr},
        {"a writable loop reading another array", "    for &mutable c in A {\n        c.x += B.length()\n        total += c.x\n    }\n", nullptr},
        {"a read loop writing another array's element", "    for &c in A {\n        bump(&mutable B[0])\n        total += c.y\n    }\n", nullptr},
        {"a nested writable loop", "    for &mutable c in A {\n        c.y += 1\n    }\n    for &mutable d in B {\n        total += d.y\n    }\n", nullptr},
        {"two elements of one array, one writable", "    total += both(A[0], &mutable A[1])\n", "E0511"},
        {"a writable element beside its array by `&`", "    total += mixed(&mutable A[0], A)\n", "E0511"},
        {"a use of the array under its reference loop", "    for &mutable c in A {\n        c.x += A.length()\n    }\n", "E1101"},
    };
    static const char HEAD[] = "cell :: struct { x int, y int }\n\nholder :: struct { a []cell, b []cell }\n\n"
                               "both :: function(&first cell, &mutable second cell) int {\n    second.y += first.x\n    return second.y\n}\n\n"
                               "pair :: function(&first cell, &second cell) int {\n    return first.x + second.x\n}\n\n"
                               "with :: function(&first cell, &items []cell) int {\n    return first.x + items.length()\n}\n\n"
                               "copied :: function(&mutable first cell, items []cell) int {\n    first.x += 10\n    return items[0].x\n}\n\n"
                               "mixed :: function(&mutable first cell, &items []cell) int {\n    first.x += 10\n    return items[0].x\n}\n\n"
                               "bump :: function(&mutable spot cell) {\n    spot.y += 1\n}\n\n";
    const evaluator::limits_t limits = {.recursion_limit = 64, .step_budget = 10000};
    for (const shape_t &shape : SHAPES)
    {
        for (uint32_t root = 0; root < 3; root++)
        {
            // A and B a local's, a field's of a local holder, or a `&mutable` parameter's.
            core::string_builder_t text = {.bytes = {.allocator = context->allocator}};
            bool made = core::append(&text, core::text(HEAD));
            const char *a = root == 1 ? "h.a" : root == 2 ? "rows" : "first_rows";
            const char *b = root == 1 ? "h.b" : root == 2 ? "others" : "second_rows";
            core::string_builder_t body = {.bytes = {.allocator = context->allocator}};
            for (const char *at = shape.body; *at != 0 && made; at++)
            {
                made = *at == 'A' ? core::append(&body, core::text(a)) : *at == 'B' ? core::append(&body, core::text(b)) : core::append(&body, core::string_view_t{at, 1});
            }
            const char *opening = root == 2 ? "run :: function(&mutable rows []cell, &mutable others []cell) int {\n    total := 0\n"
                                  : root == 1 ? "run :: function(n int) int {\n    h := holder{ .a = [cell{ .x = n }, cell{ .x = 2 }], .b = [cell{ .x = 3 }] }\n    total := 0\n"
                                              : "run :: function(n int) int {\n    first_rows := [cell{ .x = n }, cell{ .x = 2 }]\n    second_rows := [cell{ .x = 3 }]\n    total := 0\n";
            const char *closing = root == 2 ? "    return total + rows[0].x + others[0].y\n}\n\nf :: function(n int) int {\n    rows := [cell{ .x = n }, cell{ .x = 2 }]\n    others := [cell{ .x = 3 }]\n    return run(&mutable rows, &mutable others)\n}\n"
                                  : root == 1 ? "    return total + h.a[0].x + h.b[0].y\n}\n\nf :: function(n int) int {\n    return run(n)\n}\n"
                                              : "    return total + first_rows[0].x + second_rows[0].y\n}\n\nf :: function(n int) int {\n    return run(n)\n}\n";
            made = made && core::append(&text, core::text(opening)) && core::append(&text, core::view(&body)) && core::append(&text, core::text(closing)) &&
                   core::append(&text, core::text("\nmain :: function() int {\n    return f(1)\n}\n")) && core::append(&text, core::string_view_t{"", 1}); // its NUL, so the text is a C string
            PYCO_SCRIPT_REQUIRE(context, made);
            const char *source = reinterpret_cast<const char *>(text.bytes.data);
            for (uint32_t optimized = 0; optimized < 2; optimized++)
            {
                built_program_t built = {};
                bytecode::verified_program_t program = {};
                bool generated = generate_text(context, source, optimized == 1, false, &built, &program);
                if (shape.refused != nullptr)
                {
                    core::string_builder_t said = {.bytes = {.allocator = context->allocator}};
                    uint32_t at = 0;
                    bool refused = !generated && diagnostics::render_text(&built.diagnostics, &built.registry, &said) && core::find(core::view(&said), core::text(shape.refused), &at);
                    if (!refused)
                    {
                        printf("%s (root %u, optimized %u): not refused with %s: %.*s\n", shape.name, root, optimized, shape.refused, static_cast<int>(said.bytes.count), said.bytes.data);
                    }
                    PYCO_SCRIPT_CHECK(context, refused);
                    core::destroy(&said);
                    if (generated)
                    {
                        bytecode::destroy(&program);
                    }
                    destroy(&built);
                    continue;
                }
                if (!generated)
                {
                    core::string_builder_t said = {.bytes = {.allocator = context->allocator}};
                    bool rendered = diagnostics::render_text(&built.diagnostics, &built.registry, &said);
                    printf("%s (root %u, optimized %u): not generated: %.*s\n", shape.name, root, optimized, rendered ? static_cast<int>(said.bytes.count) : 0, said.bytes.data);
                    core::destroy(&said);
                }
                PYCO_SCRIPT_CHECK(context, generated);
                if (generated)
                {
                    uint32_t function = function_named(&program, "f");
                    const uint64_t arguments[1] = {1};
                    PYCO_SCRIPT_CHECK(context, verifies_audited(context, &program, shape.name));
                    PYCO_SCRIPT_CHECK(context, function != UINT32_MAX && vm_runs_alike(context, &program, function, {arguments, 1}, limits, shape.name));
                    bytecode::destroy(&program);
                }
                destroy(&built);
            }
            core::destroy(&body);
            core::destroy(&text);
        }
    }
}

void two_places_of_one_array_go_to_one_call_as_11_says(test::context_t *context)
{
    // R43 with AQ623: every pair of references 11 allows verifies and runs, whatever arrays the two share, and every
    // other is E0511. Two places by where they stand in one local's arrays: each a chain of its fields and its arrays'
    // elements, `[]` whatever the index, since two elements of one array are one place (11). A pair is refused when
    // one's chain begins the other's and either is written. Every pair in both orders, each by `&` and by `&mutable`;
    // the value holds what the callee reads of each after its writes, then what the caller sees there.
    struct place_t
    {
        const char *text;
        const char *chain;
        const char *type;
        const char *read;  // of the parameter, `@`
        const char *write; // of the parameter
        const char *seen;  // by the caller
        uint32_t held;
        uint32_t written;
    };
    static const place_t PLACES[] = {
        {"xs", "xs", "[]hold", "@.length()", "@.push(hold{})", "xs.length()", 2, 3},
        {"xs[0]", "xs[]", "hold", "@.k", "@.k += 100", "xs[0].k", 3, 103},
        {"xs[0].l", "xs[].l", "[]cell", "@.length()", "@.push(cell{})", "xs[0].l.length()", 2, 3},
        {"xs[0].p", "xs[].p", "spot", "@.x", "@.x += 100", "xs[0].p.x", 1, 101},
        {"xs[0].c", "xs[].c", "[2]cell", "@[1].n", "@[1].n += 100", "xs[0].c[1].n", 5, 105},
        {"xs[0].l[1]", "xs[].l[]", "cell", "@.n", "@.n += 100", "xs[0].l[1].n", 5, 105},
        {"xs[0].c[1]", "xs[].c[]", "cell", "@.n", "@.n += 100", "xs[0].c[1].n", 5, 105},
        {"xs[0].l[1].m", "xs[].l[].m", "[]spot", "@.length()", "@.push(spot{})", "xs[0].l[1].m.length()", 1, 2},
        {"xs[0].l[1].b", "xs[].l[].b", "spot", "@.x", "@.x += 100", "xs[0].l[1].b.x", 7, 107},
        {"xs[0].l[1].m[0]", "xs[].l[].m[]", "spot", "@.x", "@.x += 100", "xs[0].l[1].m[0].x", 4, 104},
        {"xs[0].l[0 ..< 2]", "xs[].l", "span[cell]", "@[1].n", "@[1].n += 100", "xs[0].l[1].n", 5, 105},
        {"xs[1].p", "xs[].p", "spot", "@.x", "@.x += 100", "xs[1].p.x", 1, 101},
        {"ys[0].p", "ys[].p", "spot", "@.x", "@.x += 100", "ys[0].p.x", 1, 101},
    };
    static const char HEAD[] = "spot :: struct { x int, y int }\n\ncell :: struct { m []spot = [spot{ .x = 4 }], b spot = spot{ .x = 7 }, n int = 5 }\n\n"
                               "hold :: struct { l []cell = [cell{}, cell{}], c [2]cell, p spot = spot{ .x = 1 }, k int = 3 }\n\n";
    constexpr uint32_t COUNT = PYCO_SCRIPT_COUNT_OF(PLACES);
    uint32_t allowed = 0;
    for (uint32_t pair = 0; pair < COUNT * COUNT * 4; pair++)
    {
        const place_t *two[2] = {&PLACES[pair / 4 / COUNT], &PLACES[pair / 4 % COUNT]};
        const bool writes[2] = {(pair & 1) != 0, (pair & 2) != 0};
        size_t shorter = strlen(two[0]->chain) < strlen(two[1]->chain) ? strlen(two[0]->chain) : strlen(two[1]->chain);
        const char *longer = strlen(two[0]->chain) < strlen(two[1]->chain) ? two[1]->chain : two[0]->chain;
        bool overlap = memcmp(two[0]->chain, two[1]->chain, shorter) == 0 && (longer[shorter] == '\0' || longer[shorter] == '.' || longer[shorter] == '[');
        bool refused = overlap && (writes[0] || writes[1]);
        char parts[2][3][64] = {}; // each parameter's declaration's type, its read and its write, `@` its name
        for (uint32_t which = 0; which < 2; which++)
        {
            const char *names[2] = {"one", "two"};
            const char *patterns[2] = {two[which]->read, two[which]->write};
            for (uint32_t part = 0; part < 2; part++)
            {
                snprintf(parts[which][part], sizeof parts[which][part], "%s%s", names[which], patterns[part] + 1);
            }
            snprintf(parts[which][2], sizeof parts[which][2], "%s%s", writes[which] ? "&mutable " : "", two[which]->text);
        }
        static char text[2048];
        int length = snprintf(text, sizeof text,
                              "%scall :: function(%sone %s, %stwo %s) int {\n    %s\n    %s\n    return %s * 1000 + %s\n}\n\n"
                              "f :: function(n int) int {\n    xs := [hold{}, hold{}]\n    ys := [hold{}]\n    got := call(%s, %s)\n    return got * 1000 + %s + %s\n}\n\nmain :: function() int {\n    return f(1)\n}\n",
                              HEAD, writes[0] ? "&mutable " : "&", two[0]->type, writes[1] ? "&mutable " : "&", two[1]->type, writes[0] ? parts[0][1] : "", writes[1] ? parts[1][1] : "", parts[0][0], parts[1][0], parts[0][2],
                              parts[1][2], two[0]->seen, two[1]->seen);
        PYCO_SCRIPT_REQUIRE(context, length > 0 && static_cast<size_t>(length) < sizeof text);
        char name[96];
        snprintf(name, sizeof name, "call(%s, %s)", parts[0][2], parts[1][2]);
        if (!refused)
        {
            uint32_t values[2] = {writes[0] ? two[0]->written : two[0]->held, writes[1] ? two[1]->written : two[1]->held};
            _runs_to(context, name, text, (uint64_t{values[0]} * 1000 + values[1]) * 1000 + values[0] + values[1], bytecode::trap_t::none);
            allowed++;
            continue;
        }
        built_program_t built = {};
        bytecode::verified_program_t program = {};
        bool generated = generate_text(context, text, false, false, &built, &program);
        core::string_builder_t said = {.bytes = {.allocator = context->allocator}};
        uint32_t at = 0;
        bool right = !generated && diagnostics::count(&built.diagnostics) == 1 && diagnostics::render_text(&built.diagnostics, &built.registry, &said) && core::find(core::view(&said), core::text("E0511"), &at);
        if (!right)
        {
            printf("%s: not refused with E0511 alone: %.*s\n", name, static_cast<int>(said.bytes.count), said.bytes.data);
        }
        PYCO_SCRIPT_CHECK(context, right);
        core::destroy(&said);
        if (generated)
        {
            bytecode::destroy(&program);
        }
        destroy(&built);
    }
    printf("pyco-script-vm-tests: two places of one array: %u calls run, %u refused\n", allowed, COUNT * COUNT * 4 - allowed);
    // Three at once: an array bound for reading for one reference and whole for another, under one bound for writing.
    struct three_t
    {
        const char *name;
        const char *functions;
        const char *body; // f's
        uint32_t result;
    };
    static const three_t THREE[] = {
        {"an element, its array, another field written", "call :: function(&one cell, &two []cell, &mutable three spot) {\n    three.x = one.n * 10 + two.length()\n}\n\n",
         "    xs := [hold{}, hold{}]\n    call(xs[0].l[1], xs[0].l, &mutable xs[0].p)\n    return xs[0].p.x\n", 52},
        {"a part, its array, another field written", "call :: function(&one span[cell], &two []cell, &mutable three spot) {\n    three.x = one[0].n * 10 + two.length()\n}\n\n",
         "    xs := [hold{}, hold{}]\n    call(xs[0].l[0 ..< 1], xs[0].l, &mutable xs[0].p)\n    return xs[0].p.x\n", 52},
        {"an element, the whole element around it, a field of another's written", "far :: struct { h hold, p spot }\n\ncall :: function(&one cell, &two hold, &mutable three spot) {\n    three.x = one.n * 10 + two.k\n}\n\n",
         "    fs := [far{}, far{}]\n    call(fs[0].h.l[1], fs[0].h, &mutable fs[0].p)\n    return fs[0].p.x\n", 53},
        {"two elements of one array read, a field written", "call :: function(&one cell, &two cell, &mutable three spot) {\n    three.x = one.n * 10 + two.b.x\n}\n\n",
         "    xs := [hold{}, hold{}]\n    call(xs[0].l[1], xs[1].l[0], &mutable xs[1].p)\n    return xs[1].p.x\n", 57},
    };
    for (const three_t &row : THREE)
    {
        static char text[2048];
        int length = snprintf(text, sizeof text, "%s%sf :: function(n int) int {\n%s}\n\nmain :: function() int {\n    return f(1)\n}\n", HEAD, row.functions, row.body);
        PYCO_SCRIPT_REQUIRE(context, length > 0 && static_cast<size_t>(length) < sizeof text);
        _runs_to(context, row.name, text, row.result, bytecode::trap_t::none);
    }
}

// `pattern` written into `out` with `$` as `type` and `@` as `value`; its length, or 0 when `room` doesn't hold it.
static size_t _filled(char *out, size_t room, const char *pattern, const char *type, const char *value)
{
    size_t length = 0;
    for (const char *at = pattern; *at != '\0'; at++)
    {
        const char *part = *at == '$' ? type : *at == '@' ? value : nullptr;
        size_t bytes = part != nullptr ? strlen(part) : 1;
        if (length + bytes >= room)
        {
            return 0;
        }
        memcpy(out + length, part != nullptr ? part : at, bytes);
        length += bytes;
    }
    out[length] = '\0';
    return length;
}
void a_type_that_holds_itself_has_a_text_from_each_type_of_its_cycle(test::context_t *context)
{
    // 06 R25 and 07 R12 with AQ625: the walk that makes the text types enters a type's cycle at whichever type a text
    // is asked of first, so every type of a cycle is once the one met open, by an array's element, a map's value, an
    // optional, a fixed array, a distinct type, a struct's field or an enum's payload. `slot` holds itself through one
    // or two of them, one an array or a map, each such cycle there is, then through three to five, drawn by the seed;
    // the text of a value three slots deep is asked of each type of the cycle, of itself or held by a struct, an
    // optional or an array, in a body and of a constant, and is exact.
    enum class step_t : uint32_t
    {
        array,
        map,
        optional,
        fixed,
        distinct,
        structure,
        enumeration,
        count,
    };
    constexpr uint32_t STEPS = static_cast<uint32_t>(step_t::count);
    constexpr uint32_t DEEPEST = 2;
    constexpr uint32_t LONGEST = 5;
    constexpr uint32_t DRAWN = 40;
    static char values[LONGEST + 1][DEEPEST + 1][1024]; // each value's text, by its type's place in the cycle and its depth
    test::random_t random = {.state = test::seed(context)};
    uint32_t programs = 0;
    uint32_t drawn_programs = 0;
    for (uint32_t shape = 0; shape < STEPS + STEPS * STEPS + DRAWN; shape++)
    {
        const bool drawn = shape >= STEPS + STEPS * STEPS;
        const uint32_t length = drawn ? 3 + test::below(&random, LONGEST - 2) : shape < STEPS ? 1 : 2;
        step_t steps[LONGEST] = {static_cast<step_t>(shape < STEPS ? shape : (shape - STEPS) / STEPS), static_cast<step_t>(shape < STEPS ? 0 : (shape - STEPS) % STEPS)};
        bool ends = false; // a cycle has an array or a map (06 R25), and no optional is one of an optional's
        bool nested = false;
        for (uint32_t at = 0; at < length; at++)
        {
            steps[at] = drawn ? static_cast<step_t>(test::below(&random, STEPS)) : steps[at];
            ends = ends || steps[at] == step_t::array || steps[at] == step_t::map;
            nested = nested || (at > 0 && steps[at] == step_t::optional && steps[at - 1] == step_t::optional);
        }
        if (!ends || nested)
        {
            continue;
        }
        for (uint32_t holder = 0; holder < 2; holder++)
        {
            // The definitions, each type's text, and a function that makes each value.
            char types[LONGEST + 1][96] = {};
            static char made[8192];
            size_t used = 0;
            snprintf(types[length], sizeof types[length], "slot");
            for (uint32_t at = length; at-- > 0;)
            {
                // A type's own text, `$` its name, and its definition when it has one.
                static const char *const FORMS[STEPS] = {"[]@", "[string: @]", "?@", "[1]@", "$", "$", "$"};
                static const char *const DEFINED[STEPS] = {"", "", "", "", "$ :: distinct @\n", "$ :: struct { held @ }\n", "$ :: enum { one(held @) }\n"};
                static const char *const NAMES[LONGEST] = {"first", "second", "third", "fourth", "fifth"};
                uint32_t step = static_cast<uint32_t>(steps[at]);
                PYCO_SCRIPT_REQUIRE(context, _filled(types[at], sizeof types[at], FORMS[step], NAMES[at], types[at + 1]) > 0);
                used += _filled(made + used, sizeof made - used, DEFINED[step], NAMES[at], types[at + 1]);
            }
            used += static_cast<size_t>(snprintf(made + used, sizeof made - used, holder == 0 ? "slot :: struct { value int, next %s }\n" : "slot :: enum { node(value int, next %s) }\n", types[0]));
            for (uint32_t depth = 0; depth <= DEEPEST; depth++)
            {
                for (uint32_t at = length + 1; at-- > 0;)
                {
                    bool slot = at == length;
                    bool stops = !slot && depth == 0 && steps[at] <= step_t::optional;
                    const char *inner = slot ? (depth > 0 ? values[0][depth - 1] : "") : values[at + 1][depth];
                    values[at][depth][0] = '\0';
                    if (!stops && inner[0] == '\0')
                    {
                        continue; // past the array, map or optional the deepest slot's cycle ends at
                    }
                    static const char *const EMPTY[] = {"${}", "${}", "none"};
                    static const char *const WRITTEN[STEPS] = {"[@]", "[\"a\": @]", "@", "[@]", "$(@)", "$ { .held = @ }", "$.one(@)"};
                    char body[1100];
                    char call[16];
                    snprintf(call, sizeof call, "v%u_%u()", slot ? 0u : at + 1, slot ? depth - 1 : depth);
                    char name[32]; // the type's, or the slot's with its value
                    snprintf(name, sizeof name, holder == 0 ? "slot { .value = %u" : "slot.node(%u", depth);
                    const char *pattern = stops ? EMPTY[static_cast<uint32_t>(steps[at])] : !slot ? WRITTEN[static_cast<uint32_t>(steps[at])] : holder == 0 ? "$, .next = @ }" : "$, @)";
                    const char *named = slot ? name : types[at];
                    PYCO_SCRIPT_REQUIRE(context, _filled(body, sizeof body, pattern, named, call) > 0 && _filled(values[at][depth], sizeof values[at][depth], pattern, named, inner) > 0);
                    used += static_cast<size_t>(snprintf(made + used, sizeof made - used, "v%u_%u :: function() %s { return %s }\n", at, depth, types[at], body));
                    PYCO_SCRIPT_REQUIRE(context, used < sizeof made);
                }
            }
            for (uint32_t asked = 0; asked < (length + 1) * 8; asked++)
            {
                if (drawn && test::below(&random, 8) != 0)
                {
                    continue; // one of a drawn cycle's eight a type
                }
                // The type asked of, what holds it, and whether the text is a constant's.
                uint32_t at = asked / 8;
                uint32_t held = asked / 2 % 4;
                bool constant = asked % 2 != 0;
                if (held == 2 && at < length && steps[at] == step_t::optional)
                {
                    continue; // an optional's optional
                }
                static const char *const HOLDER_TYPES[] = {"@", "w", "?@", "[]@"};
                static const char *const HOLDER_VALUES[] = {"@", "w { .held = @ }", "@", "[@]"};
                char type[112];
                char call[64];
                static char want[1100];
                static char escaped[2300];
                char asks[16];
                snprintf(asks, sizeof asks, "v%u_%u()", at, DEEPEST);
                PYCO_SCRIPT_REQUIRE(context, _filled(type, sizeof type, HOLDER_TYPES[held], "", types[at]) > 0 && _filled(call, sizeof call, HOLDER_VALUES[held], "", asks) > 0 &&
                                                 _filled(want, sizeof want, HOLDER_VALUES[held], "", values[at][DEEPEST]) > 0);
                size_t end = 0;
                for (const char *byte = want; *byte != '\0'; byte++)
                {
                    if (*byte == '{' || *byte == '}' || *byte == '"')
                    {
                        escaped[end++] = *byte == '"' ? '\\' : *byte;
                    }
                    escaped[end++] = *byte;
                }
                escaped[end] = '\0';
                static char text[12288];
                int wrote = snprintf(text, sizeof text,
                                     constant ? "%sw :: struct { held %s }\nmake :: function() %s { return %s }\nMADE :: make()\nSAID :: \"{MADE}\"\nf :: function(n int) int {\n    return if SAID == \"%s\" then n else 0\n}\nmain :: function() int { return f(1) }\n"
                                              : "%sw :: struct { held %s }\nmake :: function() %s { return %s }\nf :: function(n int) int {\n    made := make()\n    return if \"{made}\" == \"%s\" then n else 0\n}\nmain :: function() int { return f(1) }\n",
                                     made, types[at], type, call, escaped);
                PYCO_SCRIPT_REQUIRE(context, wrote > 0 && static_cast<size_t>(wrote) < sizeof text);
                char name[128];
                snprintf(name, sizeof name, "%s's text where slot holds %s, %s", type, types[0], constant ? "a constant's" : "in a body");
                _runs_to(context, name, text, 1, bytecode::trap_t::none);
                (drawn ? drawn_programs : programs)++;
            }
        }
    }
    printf("pyco-script-vm-tests: %u texts of types that hold themselves, every cycle of one or two steps, and %u of drawn ones of three to five\n", programs, drawn_programs);
    PYCO_SCRIPT_CHECK(context, drawn_programs > 0);
}

// AQ275 (aefc7c7's coverage run, blocks_3): a record copied out of an array into a destination that holds the array's
// last count, so the destination's release would free the storage under the copy, as `tree = tree.children[0]` would
// if codegen loaded into the variable itself rather than its temporary (R29's order, 06 R25). Records: 0 `[]node`, 1
// `node { value int32, children []node }` (16 bytes, the children at 8), 2 `some`'s payload { node }, 3 `?node` (24
// bytes, its presence at 16). Each function makes `tree` with one child of value 2, then copies that child over `tree`
// itself, the array a field of the destination: `load` by `array_load_record`, `pop` by `array_pop_record`, `remove`
// by `array_call`'s `remove_record`, and `last` by `array_call`'s `last` into a `?node` that holds the array, made
// by `make_case` from a payload slot zeroed after, so the optional holds the array's last count; each returns the
// child's value, 2. The VM holds the storage across the release (`_hold_storage`), and the evaluator does the same
// (`_hold_array`); both run alike, and the evaluator's leak check finds nothing left.
namespace
{
    using bytecode::instruction_t;
    using bytecode::opcode_t;
    using bytecode::slot_kind_t;
    using bytecode::type_t;

    constexpr uint8_t HELD_INT32 = static_cast<uint8_t>(type_t::int32);
    // The array's element is the node, a later record, set once both are made (06 R25), its placeholder an int32.
    const uint32_t HELD_ARRAY_ELEMENT[] = {HELD_INT32};
    const uint32_t HELD_NODE_FIELDS[] = {HELD_INT32, bytecode::RECORD_BASE + 0};
    const uint32_t HELD_PAYLOAD_FIELDS[] = {bytecode::RECORD_BASE + 1};
    const uint32_t HELD_OPTIONAL_FIELDS[] = {bytecode::RECORD_BASE + 2};
    const hand_record_t HELD_RECORDS[] = {{{HELD_ARRAY_ELEMENT, 1}, bytecode::record_kind_t::array, 0, bytecode::RECORD_BASE + 1},
                                          {{HELD_NODE_FIELDS, 2}},
                                          {{HELD_PAYLOAD_FIELDS, 1}},
                                          {{HELD_OPTIONAL_FIELDS, 1}, bytecode::record_kind_t::optional}};
    const hand_memory_t HELD_MEMORY = {.records = {HELD_RECORDS, 4}, .constants = {}, .strings = {}, .text_forms = {}, .text_formats = {}, .arrays = {}, .maps = {}};
    const type_t HELD_RESULTS[] = {type_t::int32};
    const bytecode::slot_t HELD_SLOTS[] = {{slot_kind_t::memory, 1, 0}, {slot_kind_t::memory, 1, 16}};
    // `tree` at 0 with one child of value 2 pushed from the node at 16; r1 the children's address, r4 index 0.
#define PYCO_SCRIPT_HELD_TREE                                                                                       \
    {.opcode = opcode_t::address_of, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0},                                 \
        {.opcode = opcode_t::zero, .a = 0, .b = 0, .c = 0, .d = 0, .word = 1u << 8},                             \
        {.opcode = opcode_t::address_field, .a = 1, .b = 0, .c = 0, .d = 0, .word = 8},                          \
        {.opcode = opcode_t::address_of, .a = 2, .b = 0, .c = 0, .d = 0, .word = 16},                            \
        {.opcode = opcode_t::zero, .a = 2, .b = 0, .c = 0, .d = 0, .word = 1u << 8},                             \
        {.opcode = opcode_t::load_immediate, .a = 3, .b = HELD_INT32, .c = 0, .d = 0, .word = 2},                \
        {.opcode = opcode_t::store_through, .a = 3, .b = 2, .c = HELD_INT32, .d = 0, .word = 0},                 \
        {.opcode = opcode_t::array_push_record, .a = 1, .b = 2, .c = 0, .d = 0, .word = 1u << 8},                \
        {.opcode = opcode_t::load_immediate, .a = 4, .b = HELD_INT32, .c = 0, .d = 0, .word = 0}
    const instruction_t HELD_LOAD[] = {
        PYCO_SCRIPT_HELD_TREE,
        {.opcode = opcode_t::array_load_record, .a = 0, .b = 1, .c = 4, .d = 0, .word = 1u << 8},
        {.opcode = opcode_t::load_through, .a = 5, .b = 0, .c = HELD_INT32, .d = 0, .word = 0},
        {.opcode = opcode_t::return_values, .a = 5, .b = 1, .c = 0, .d = 0, .word = 0},
    };
    const instruction_t HELD_POP[] = {
        PYCO_SCRIPT_HELD_TREE,
        {.opcode = opcode_t::array_pop_record, .a = 0, .b = 1, .c = 0, .d = 0, .word = 1u << 8},
        {.opcode = opcode_t::load_through, .a = 5, .b = 0, .c = HELD_INT32, .d = 0, .word = 0},
        {.opcode = opcode_t::return_values, .a = 5, .b = 1, .c = 0, .d = 0, .word = 0},
    };
    const instruction_t HELD_REMOVE[] = {
        PYCO_SCRIPT_HELD_TREE,
        {.opcode = opcode_t::array_call, .a = 0, .b = 1, .c = 0, .d = 0, .word = static_cast<uint32_t>(bytecode::array_method_t::remove_record) | 4u << 8},
        {.opcode = opcode_t::load_through, .a = 5, .b = 0, .c = HELD_INT32, .d = 0, .word = 0},
        {.opcode = opcode_t::return_values, .a = 5, .b = 1, .c = 0, .d = 0, .word = 0},
    };
#undef PYCO_SCRIPT_HELD_TREE
    // `last`'s: the `?node` at 0, the payload at 24 and the child at 40; r1 the children inside the optional's node.
    const bytecode::slot_t HELD_LAST_SLOTS[] = {{slot_kind_t::memory, 3, 0}, {slot_kind_t::memory, 2, 24}, {slot_kind_t::memory, 1, 40}};
    const instruction_t HELD_LAST[] = {
        {.opcode = opcode_t::address_of, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::zero, .a = 0, .b = 0, .c = 0, .d = 0, .word = 3u << 8},
        {.opcode = opcode_t::address_of, .a = 2, .b = 0, .c = 0, .d = 0, .word = 24},
        {.opcode = opcode_t::zero, .a = 2, .b = 0, .c = 0, .d = 0, .word = 2u << 8},
        {.opcode = opcode_t::address_field, .a = 1, .b = 2, .c = 0, .d = 0, .word = 8},
        {.opcode = opcode_t::address_of, .a = 3, .b = 0, .c = 0, .d = 0, .word = 40},
        {.opcode = opcode_t::zero, .a = 3, .b = 0, .c = 0, .d = 0, .word = 1u << 8},
        {.opcode = opcode_t::load_immediate, .a = 4, .b = HELD_INT32, .c = 0, .d = 0, .word = 2},
        {.opcode = opcode_t::store_through, .a = 4, .b = 3, .c = HELD_INT32, .d = 0, .word = 0},
        {.opcode = opcode_t::array_push_record, .a = 1, .b = 3, .c = 0, .d = 0, .word = 1u << 8},
        {.opcode = opcode_t::make_case, .a = 0, .b = 2, .c = 0, .d = 0, .word = 2u << 8},
        {.opcode = opcode_t::zero, .a = 2, .b = 0, .c = 0, .d = 0, .word = 2u << 8},
        {.opcode = opcode_t::address_field, .a = 1, .b = 0, .c = 0, .d = 0, .word = 8},
        {.opcode = opcode_t::array_call, .a = 0, .b = 1, .c = 0, .d = 0, .word = static_cast<uint32_t>(bytecode::array_method_t::last) | 3u << 8},
        {.opcode = opcode_t::load_through, .a = 5, .b = 0, .c = HELD_INT32, .d = 0, .word = 0}, // the value, in place (04 R5)
        {.opcode = opcode_t::return_values, .a = 5, .b = 1, .c = 0, .d = 0, .word = 0},
    };
} // namespace

void a_record_copied_over_its_arrays_holder_runs_alike(test::context_t *context)
{
    struct held_t
    {
        const char *name;
        core::view_t<const instruction_t> code;
        core::view_t<const bytecode::slot_t> slots;
        uint32_t memory_size;
    };
    const held_t HELD[] = {{"load", {HELD_LOAD, PYCO_SCRIPT_COUNT_OF(HELD_LOAD)}, {HELD_SLOTS, 2}, 32},
                           {"pop", {HELD_POP, PYCO_SCRIPT_COUNT_OF(HELD_POP)}, {HELD_SLOTS, 2}, 32},
                           {"remove", {HELD_REMOVE, PYCO_SCRIPT_COUNT_OF(HELD_REMOVE)}, {HELD_SLOTS, 2}, 32},
                           {"last", {HELD_LAST, PYCO_SCRIPT_COUNT_OF(HELD_LAST)}, {HELD_LAST_SLOTS, 3}, 56}};
    const evaluator::limits_t limits = {.recursion_limit = 16, .step_budget = 1000};
    for (const held_t &held : HELD)
    {
        const hand_function_t function = {.name = held.name, .parameters = {}, .results = {HELD_RESULTS, 1}, .write_back_count = 0, .frame_size = 6, .constants = {}, .table = {}, .table_low = 0, .table_default = 0,
                                          .code = held.code, .name_range = {}, .modes = {}, .slots = held.slots, .memory_size = held.memory_size, .counted_first = 0, .counted_count = held.slots.count};
        bytecode::verified_program_t program = {};
        bool verified = verify_hand(context->allocator, &function, 1, false, &program, &HELD_MEMORY);
        if (!verified)
        {
            printf("AQ275's %s program did not verify\n", held.name);
        }
        PYCO_SCRIPT_CHECK(context, verified);
        if (!verified)
        {
            continue;
        }
        PYCO_SCRIPT_CHECK(context, vm_runs_alike(context, &program, 0, {}, limits, held.name));
        evaluator::outcome_t outcome = {.allocator = context->allocator};
        evaluator::ran_t ran = evaluator::run(bytecode::program(&program), 0, {}, limits, &outcome, evaluator::mode_t::trusting);
        bool returned = ran == evaluator::ran_t::ran && outcome.trap == bytecode::trap_t::none && outcome.results.count == 1 && outcome.results.data[0] == 2;
        if (!returned)
        {
            printf("AQ275's %s program: ran %u, trap %u, %u results\n", held.name, static_cast<uint32_t>(ran), static_cast<uint32_t>(outcome.trap), outcome.results.count);
        }
        PYCO_SCRIPT_CHECK(context, returned);
        evaluator::destroy(&outcome);
        bytecode::destroy(&program);
    }
}
