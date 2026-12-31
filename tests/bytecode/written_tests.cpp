// tests/bytecode/written_tests.cpp - a slot written whole on every way to a read (plans/008-speed 03 T18): functions by
// hand whose ways part and meet, by an `if`, a loop and its `continue`, a loop entered at two places and a return on
// each way; the 64 slots that are asked about so and the one past them; and the scratch that it takes, which is none.

#include "cases.h"

#include <stdio.h>
#include <string.h>
#include <time.h>

using namespace pyco_script;
using bytecode::instruction_t;
using bytecode::opcode_t;
using bytecode::slot_kind_t;
using bytecode::type_t;

namespace
{
    constexpr uint8_t INT32_TYPE = static_cast<uint8_t>(type_t::int32);

    instruction_t _i(opcode_t opcode, uint8_t a, uint8_t b, uint8_t c, uint32_t word)
    {
        return {.opcode = opcode, .a = a, .b = b, .c = c, .d = 0, .word = word};
    }

    uint32_t _back(uint32_t words)
    {
        return 0u - words;
    }

    // A read of the point at 0 of the function's memory into r2, and its return.
    const instruction_t READ = _i(opcode_t::load_frame, 2, INT32_TYPE, 0, 0);
    const instruction_t GIVE = _i(opcode_t::return_values, 2, 1, 0, 0);
    const instruction_t PLACE = _i(opcode_t::address_of, 1, 0, 0, 0);
    const instruction_t ZERO = _i(opcode_t::zero, 1, 0, 0, 0);
    const instruction_t COPY = _i(opcode_t::copy_constant, 1, 0, 0, 0);
    const instruction_t STEP = _i(opcode_t::step, 0, 0, 0, 0);

    // Each instruction but `step` and a return is two words; a jump's word counts from the one after it.
    const instruction_t BOTH[] = {PLACE, _i(opcode_t::branch_true, 0, 0, 0, 4), COPY, _i(opcode_t::jump, 0, 0, 0, 2), ZERO, READ, GIVE};
    const instruction_t ONE[] = {PLACE, _i(opcode_t::branch_true, 0, 0, 0, 2), ZERO, READ, GIVE};
    // Three ways: r0 to the third, r3 to the second.
    const instruction_t THREE[] = {PLACE, _i(opcode_t::branch_true, 0, 0, 0, 10), _i(opcode_t::branch_true, 3, 0, 0, 4), COPY, _i(opcode_t::jump, 0, 0, 0, 6), ZERO, _i(opcode_t::jump, 0, 0, 0, 2), COPY, READ, GIVE};
    // A loop run at least once, whose round writes on both its ways, one of them a `continue`; read after it.
    const instruction_t ROUNDS[] = {PLACE, STEP, _i(opcode_t::branch_true, 0, 0, 0, 4), COPY, _i(opcode_t::jump, 0, 0, 0, 2), ZERO, _i(opcode_t::branch_true, 0, 0, 0, _back(11)), READ, GIVE};
    // The same with the `continue`'s way writing nothing.
    const instruction_t ROUNDS_ONE[] = {PLACE, STEP, _i(opcode_t::branch_true, 0, 0, 0, 2), COPY, _i(opcode_t::branch_true, 0, 0, 0, _back(7)), READ, GIVE};
    // A loop that may run no round, its body the only write; read after it.
    const instruction_t BODY[] = {PLACE, _i(opcode_t::branch_true, 0, 0, 0, 5), STEP, ZERO, _i(opcode_t::jump, 0, 0, 0, _back(7)), READ, GIVE};
    // Read in a loop, written on both ways before it and by nothing in it.
    const instruction_t BEFORE[] = {PLACE, _i(opcode_t::branch_true, 0, 0, 0, 4), COPY, _i(opcode_t::jump, 0, 0, 0, 2), ZERO, STEP, READ, _i(opcode_t::branch_true, 0, 0, 0, _back(5)), GIVE};
    // A loop entered at two places, a write before each; and the same with none before the second.
    const instruction_t TWO_ENTRIES[] = {PLACE, _i(opcode_t::branch_true, 0, 0, 0, 5), ZERO, STEP, _i(opcode_t::jump, 0, 0, 0, 2), COPY, STEP, _i(opcode_t::branch_true, 0, 0, 0, _back(8)), READ, GIVE};
    const instruction_t TWO_ENTRIES_ONE[] = {PLACE, _i(opcode_t::branch_true, 0, 0, 0, 3), ZERO, STEP, _i(opcode_t::jump, 0, 0, 0, 0), STEP, _i(opcode_t::branch_true, 0, 0, 0, _back(6)), READ, GIVE};
    // A loop whose test stands at its end and holds a branch, as codegen writes `while n < 1 && f(n)`: it is entered at
    // 4 and at 8. What 4 writes is read in its round; and past the loop a write on each of two ways is, so that the
    // slot is asked about at all.
    const instruction_t TEST_AT_END[] = {PLACE, _i(opcode_t::branch_true, 0, 0, 0, 4), COPY, READ, STEP, _i(opcode_t::branch_true, 0, 0, 0, _back(7)), _i(opcode_t::branch_true, 3, 0, 0, _back(5)), _i(opcode_t::branch_true, 0, 0, 0, 4), COPY, _i(opcode_t::jump, 0, 0, 0, 2), ZERO, READ, GIVE};
    // Written after the ways have met, then read: no question of ways.
    const instruction_t AFTER[] = {PLACE, _i(opcode_t::branch_true, 0, 0, 0, 2), ZERO, COPY, READ, GIVE};
    // Both ways write, and each reads a part of it before the ways meet.
    const instruction_t PARTS[] = {PLACE, _i(opcode_t::branch_true, 0, 0, 0, 8), COPY, _i(opcode_t::load_frame, 3, INT32_TYPE, 0, 0), _i(opcode_t::store_frame, 3, INT32_TYPE, 0, 4), _i(opcode_t::jump, 0, 0, 0, 2), ZERO, READ, GIVE};

    // A struct result, by a function of (cond bool, its address): a write on each way and one return after them, and a
    // return on each way; and one way without a write.
    const type_t RESULT_PARAMETERS[] = {type_t::boolean, type_t::address};
    const bytecode::slot_t RESULT_SLOT[] = {{slot_kind_t::result, 0, 0}};
    const instruction_t NOTHING_GIVEN = _i(opcode_t::return_values, 0, 0, 0, 0);
    const instruction_t RESULT_MET[] = {_i(opcode_t::branch_true, 0, 0, 0, 4), COPY, _i(opcode_t::jump, 0, 0, 0, 2), ZERO, NOTHING_GIVEN};
    const instruction_t RESULT_EACH[] = {_i(opcode_t::branch_true, 0, 0, 0, 3), COPY, NOTHING_GIVEN, ZERO, NOTHING_GIVEN};
    const instruction_t RESULT_ONE[] = {_i(opcode_t::branch_true, 0, 0, 0, 2), ZERO, NOTHING_GIVEN};

    const type_t TWO_BOOLS[] = {type_t::boolean, type_t::boolean, type_t::boolean, type_t::boolean};
    const type_t INT32_RESULT[] = {type_t::int32};
    const bytecode::slot_t ONE_POINT[] = {{slot_kind_t::memory, 0, 0}};

    struct written_case_t
    {
        const char *name;
        const instruction_t *code;
        uint32_t count;
        bool result; // its slot is the function's result
        bool accepted;
        uint32_t offset; // where it is refused
    };

    // `count` slots, each written on both ways and read after them: the most that are asked about so are 64.
    constexpr uint32_t _MANY = 66;
    instruction_t _many_code[6 * _MANY + 8];
    bytecode::slot_t _many_slots[_MANY];

    uint32_t _write_many(uint32_t count)
    {
        uint32_t at = 0;
        _many_code[at++] = _i(opcode_t::branch_true, 0, 0, 0, 4 * count + 2);
        for (uint32_t way = 0; way < 2; way++)
        {
            for (uint32_t slot = 0; slot < count; slot++)
            {
                _many_slots[slot] = {slot_kind_t::memory, 0, 8 * slot};
                _many_code[at++] = _i(opcode_t::address_of, 1, 0, 0, 8 * slot);
                _many_code[at++] = way == 0 ? COPY : ZERO;
            }
            if (way == 0)
            {
                _many_code[at++] = _i(opcode_t::jump, 0, 0, 0, 4 * count);
            }
        }
        for (uint32_t slot = 0; slot < count; slot++)
        {
            _many_code[at++] = _i(opcode_t::load_frame, 2, INT32_TYPE, 0, 8 * slot);
        }
        _many_code[at++] = GIVE;
        return at;
    }

    // Verifies `function` alone and holds the verdict, and its scratch to the block's bound; prints what differs.
    bool _held(test::context_t *context, const char *name, const hand_function_t &function, uint64_t words, bool accepted, bytecode::rule_t rule, uint32_t offset)
    {
        bytecode::program_t program = {};
        if (!build_unverified(context->allocator, &function, 1, false, &program, &STRUCT_MEMORY))
        {
            printf("%s: not built\n", name);
            return false;
        }
        core::tracking_allocator_t tracking = {.parent = context->allocator};
        bytecode::rejection_t rejection = {};
        const bytecode::verified_t verified = bytecode::verify(core::allocator_of(&tracking), &program, &rejection);
        const uint64_t bound = bytecode::verify_scratch_bound(words, 0, 0, 2, 5, function.slots.count);
        const bool right = verified == (accepted ? bytecode::verified_t::accepted : bytecode::verified_t::rejected) && (accepted || (rejection.rule == rule && rejection.offset == offset)) && core::peak_bytes(&tracking) <= bound && core::live_count(&tracking) == 0;
        if (!right)
        {
            const core::string_view_t said = bytecode::rule_name(rejection.rule);
            printf("%s: verdict %u, %.*s at %u, scratch %zu of %llu\n", name, static_cast<uint32_t>(verified), static_cast<int>(said.length), said.data, rejection.offset, core::peak_bytes(&tracking), static_cast<unsigned long long>(bound));
        }
        core::destroy(&tracking);
        bytecode::destroy(&program);
        return right;
    }
} // namespace

void a_slot_is_written_on_every_way_to_a_read(test::context_t *context)
{
    const written_case_t CASES_HERE[] = {
        {"both ways write", BOTH, PYCO_SCRIPT_COUNT_OF(BOTH), false, true, 0},
        {"one way writes", ONE, PYCO_SCRIPT_COUNT_OF(ONE), false, false, 6},
        {"three ways write", THREE, PYCO_SCRIPT_COUNT_OF(THREE), false, true, 0},
        {"a round's two ways write, one a `continue`", ROUNDS, PYCO_SCRIPT_COUNT_OF(ROUNDS), false, true, 0},
        {"a round's `continue` writes nothing", ROUNDS_ONE, PYCO_SCRIPT_COUNT_OF(ROUNDS_ONE), false, false, 9},
        {"a loop's body writes, read after the loop", BODY, PYCO_SCRIPT_COUNT_OF(BODY), false, false, 9},
        {"both ways write, read in a loop after them", BEFORE, PYCO_SCRIPT_COUNT_OF(BEFORE), false, true, 0},
        {"a loop entered at two places", TWO_ENTRIES, PYCO_SCRIPT_COUNT_OF(TWO_ENTRIES), false, true, 0},
        {"a loop entered at two places, one without a write", TWO_ENTRIES_ONE, PYCO_SCRIPT_COUNT_OF(TWO_ENTRIES_ONE), false, false, 12},
        {"a loop whose test at its end holds a branch", TEST_AT_END, PYCO_SCRIPT_COUNT_OF(TEST_AT_END), false, true, 0},
        {"written again where the ways have met", AFTER, PYCO_SCRIPT_COUNT_OF(AFTER), false, true, 0},
        {"both ways write, and one reads and stores", PARTS, PYCO_SCRIPT_COUNT_OF(PARTS), false, true, 0},
        {"a result written on both ways, one return", RESULT_MET, PYCO_SCRIPT_COUNT_OF(RESULT_MET), true, true, 0},
        {"a result written before each of two returns", RESULT_EACH, PYCO_SCRIPT_COUNT_OF(RESULT_EACH), true, true, 0},
        {"a result written on one way", RESULT_ONE, PYCO_SCRIPT_COUNT_OF(RESULT_ONE), true, false, 4},
    };
    for (const written_case_t &row : CASES_HERE)
    {
        const hand_function_t function = row.result ? hand_function_t{.name = "given", .parameters = {RESULT_PARAMETERS, 2}, .results = {}, .write_back_count = 0, .frame_size = 2, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {row.code, row.count}, .name_range = {}, .modes = {}, .slots = {RESULT_SLOT, 1}, .memory_size = 0}
                                                    : hand_function_t{.name = "read", .parameters = {TWO_BOOLS, 4}, .results = {INT32_RESULT, 1}, .write_back_count = 0, .frame_size = 4, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {row.code, row.count}, .name_range = {}, .modes = {}, .slots = {ONE_POINT, 1}, .memory_size = 8};
        PYCO_SCRIPT_CHECK(context, _held(context, row.name, function, 2 * row.count, row.accepted, row.result ? bytecode::rule_t::result_unwritten : bytecode::rule_t::slot_unwritten, row.offset));
    }
    // The 64th slot asked about has a bit, and the 65th none: refused where it is read.
    for (uint32_t count = 63; count <= _MANY; count++)
    {
        const uint32_t rows = _write_many(count);
        const hand_function_t many = {.name = "many", .parameters = {TWO_BOOLS, 4}, .results = {INT32_RESULT, 1}, .write_back_count = 0, .frame_size = 4, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {_many_code, rows}, .name_range = {}, .modes = {}, .slots = {_many_slots, count}, .memory_size = 8 * count};
        char name[32] = {};
        snprintf(name, sizeof(name), "%u slots", count);
        PYCO_SCRIPT_CHECK(context, _held(context, name, many, 2 * rows, count <= 64, bytecode::rule_t::slot_unwritten, 4 + 8 * count + 2 * 64));
    }
}

// 64 slots that are asked about, over `count` blocks in a row. Before them each slot has a stage of its own: one way
// writes it, and one goes round by more blocks than the last stage's, so that no two are lost at the same turn. With
// `waves` every block in the row is asked again for each: the most work that the exact answer can take (T18).
static bool _measure_lost(test::context_t *context, void *user_data, uint32_t count, double *seconds)
{
    const bool waves = *static_cast<const bool *>(user_data);
    constexpr uint32_t SLOTS = 64;
    core::array_t<instruction_t> code = {.allocator = context->allocator};
    bool kept = core::reserve(&code, count + 4 * SLOTS * SLOTS);
    const instruction_t onward = _i(opcode_t::jump, 0, 0, 0, 0);
    for (uint32_t slot = 0; slot < SLOTS; slot++)
    {
        _many_slots[slot] = {slot_kind_t::memory, 0, 8 * slot};
    }
    for (uint32_t slot = 0; slot < SLOTS && kept && waves; slot++)
    {
        kept = core::push(&code, _i(opcode_t::branch_true, 0, 0, 0, 6)) && core::push(&code, _i(opcode_t::address_of, 1, 0, 0, 8 * slot)) && core::push(&code, ZERO) && core::push(&code, _i(opcode_t::jump, 0, 0, 0, 2 * (slot + 1)));
        for (uint32_t block = 0; block <= slot && kept; block++)
        {
            kept = core::push(&code, onward);
        }
    }
    for (uint32_t block = 0; block < count && kept; block++)
    {
        kept = core::push(&code, onward);
    }
    for (uint32_t slot = 0; slot < SLOTS && kept; slot++)
    {
        const instruction_t place = _i(opcode_t::address_of, 1, 0, 0, 8 * slot);
        kept = core::push(&code, _i(opcode_t::branch_true, 0, 0, 0, 6)) && core::push(&code, place) && core::push(&code, ZERO) && core::push(&code, _i(opcode_t::jump, 0, 0, 0, 4)) && core::push(&code, place) && core::push(&code, COPY) &&
               core::push(&code, _i(opcode_t::load_frame, 2, INT32_TYPE, 0, 8 * slot));
    }
    kept = kept && core::push(&code, GIVE);
    const hand_function_t function = {.name = "lost", .parameters = {TWO_BOOLS, 4}, .results = {INT32_RESULT, 1}, .write_back_count = 0, .frame_size = 4, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {code.data, code.count}, .name_range = {}, .modes = {}, .slots = {_many_slots, SLOTS}, .memory_size = 8 * SLOTS};
    bytecode::program_t program = {};
    kept = kept && build_unverified(context->allocator, &function, 1, false, &program, &STRUCT_MEMORY);
    if (kept)
    {
        bytecode::rejection_t rejection = {};
        const clock_t started = clock();
        kept = bytecode::verify(context->allocator, &program, &rejection) == bytecode::verified_t::accepted;
        seconds[0] = static_cast<double>(clock() - started) / CLOCKS_PER_SEC;
        if (!kept)
        {
            const core::string_view_t name = bytecode::rule_name(rejection.rule);
            printf("%u blocks: %.*s at offset %u\n", count, static_cast<int>(name.length), name.data, rejection.offset);
        }
    }
    bytecode::destroy(&program);
    core::destroy(&code);
    return kept;
}

void slots_lost_one_after_another_scale_linearly(test::context_t *context)
{
    const bool waves[2] = {false, true};
    const char *const names[2][1] = {{"verifying a row of blocks"}, {"verifying a row of blocks that 64 slots are lost over"}};
    for (uint32_t shape = 0; shape < 2; shape++)
    {
        PYCO_SCRIPT_UNUSED(test::grows_linearly(context, names[shape], 1, _measure_lost, const_cast<bool *>(waves + shape), 64000));
    }
}
