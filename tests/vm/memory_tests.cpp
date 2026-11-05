// tests/vm/memory_tests.cpp - the frames' memory (plans/005-data 01 R4, R17): the bytecode suite's struct program run
// on the VM as the trusting evaluator runs it, with and without debug info, as a host runs it and with the stacks moved
// and every frame's memory a chunk of its own at every call, and its results the program's own.

#include "cases.h"

#include <stdio.h>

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
