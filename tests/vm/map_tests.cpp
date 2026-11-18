// tests/vm/map_tests.cpp - a map's block on the VM (plans/005-data 07 R1, R2, R8, R14, R22): its growth and a queue's
// counted by the allocator's calls, a refusal at each of its allocations, the program's constants read with none, a
// position naming no entry trapping as the evaluator traps it, and a constant map read through its cell.

#include "cases.h"

#include <stdio.h>
#include <string.h>

using namespace pyco_script;

namespace
{
    // `text`'s function `name` run on the VM with `argument`, its run's allocations counted by a tracker of its own:
    // the calls made, the peak of live bytes, and whether it returned `expected` with nothing left live.
    struct _counted_run_t
    {
        uint64_t calls;
        size_t peak;
        bool held;
    };

    _counted_run_t _counted(test::context_t *context, const bytecode::verified_program_t *program, uint32_t function, uint64_t argument, uint64_t expected)
    {
        core::tracking_allocator_t tracking = {.parent = context->allocator};
        vm::context_t machine = {};
        _counted_run_t counted = {};
        if (!vm::create({.allocator = context->allocator, .recursion_limit = 0, .step_budget = 0, .register_capacity = 0, .relocate_at_every_call = false}, &machine))
        {
            return counted;
        }
        const uint64_t arguments[1] = {argument};
        uint64_t result = 0;
        vm::ran_t ran = vm::run(&machine, program, function, {arguments, 1}, &result, core::allocator_of(&tracking));
        counted = {.calls = core::allocation_count(&tracking), .peak = core::peak_bytes(&tracking), .held = ran == vm::ran_t::returned && result == expected && core::live_count(&tracking) == 0};
        vm::destroy(&machine);
        core::destroy(&tracking);
        return counted;
    }
} // namespace

void inserts_grow_a_maps_block_by_doubling(test::context_t *context)
{
    // R1, R14: an insert loop of n keys makes at most ceil(log2 n) + 2 of the run allocator's calls, its block made
    // with room for 4 and doubled, the index rebuilt from its own slots. Counted, not timed (AQ135); room grown by
    // the need alone would make n calls.
    const char *const TEXT = "inserted :: function(count int) int {\n    numbers := [int: int]{}\n    for index in 0 ..< count {\n        numbers[index] = index\n    }\n    return numbers.length()\n}\n\n"
                             "main :: function() int {\n    return inserted(3)\n}\n";
    built_program_t built = {};
    bytecode::verified_program_t program = {};
    PYCO_SCRIPT_REQUIRE(context, generate_text(context, TEXT, true, false, &built, &program));
    uint32_t function = function_named(&program, "inserted");
    PYCO_SCRIPT_REQUIRE(context, function != UINT32_MAX);
    const uint64_t counts[3] = {1000, 4096, 100000};
    const uint64_t bounds[3] = {12, 14, 19}; // ceil(log2 n) + 2
    for (uint32_t run = 0; run < 3; run++)
    {
        _counted_run_t counted = _counted(context, &program, function, counts[run], counts[run]);
        bool within = counted.held && counted.calls <= bounds[run];
        if (!within)
        {
            printf("inserts of %llu keys: held %u, the run allocator's calls %llu\n", static_cast<unsigned long long>(counts[run]), counted.held, static_cast<unsigned long long>(counted.calls));
        }
        PYCO_SCRIPT_CHECK(context, within);
    }
    bytecode::destroy(&program);
    destroy(&built);
}

void items_grouped_through_a_binding_grow_their_list_by_doubling(test::context_t *context)
{
    // R20's growth case: n items pushed onto the list one key holds, through `if &mutable group := groups[key]`, make
    // at most ceil(log2 n) + 3 of the run allocator's calls: the map's block once, and the list where the map holds
    // it, grown by doubling. Counted, not timed (AQ135). A copy put back, the list read out, pushed to and assigned
    // back, copies it at every push while the map still shares it: n calls.
    const char *const TEXT = "grouped :: function(count int) int {\n    groups := [int: []int]{}\n    groups[0] = []int{}\n    for item in 0 ..< count {\n        if &mutable group := groups[0] {\n            group.push(item)\n        }\n    }\n"
                             "    return (groups[0] ?? []int{}).length()\n}\n\nmain :: function() int {\n    return grouped(3)\n}\n";
    built_program_t built = {};
    bytecode::verified_program_t program = {};
    PYCO_SCRIPT_REQUIRE(context, generate_text(context, TEXT, true, false, &built, &program));
    uint32_t function = function_named(&program, "grouped");
    PYCO_SCRIPT_REQUIRE(context, function != UINT32_MAX);
    const uint64_t counts[3] = {1000, 4096, 100000};
    const uint64_t bounds[3] = {13, 15, 20}; // ceil(log2 n) + 3
    for (uint32_t run = 0; run < 3; run++)
    {
        _counted_run_t counted = _counted(context, &program, function, counts[run], counts[run]);
        bool within = counted.held && counted.calls <= bounds[run];
        printf("pyco-script-vm-tests: %llu items grouped through a binding: the run allocator's calls %llu, its bound %llu\n", static_cast<unsigned long long>(counts[run]), static_cast<unsigned long long>(counted.calls),
               static_cast<unsigned long long>(bounds[run]));
        PYCO_SCRIPT_CHECK(context, within);
    }
    bytecode::destroy(&program);
    destroy(&built);
}

void a_queue_holds_its_level_and_allocates_nothing_more(test::context_t *context)
{
    // R2's queue, both forms: a map of ten keys, one inserted and the oldest removed each turn, makes the same run
    // allocations and the same peak of live bytes over 100,000 turns as over 1,000. A removal past R2's bound compacts
    // its block in place, and an insert into a full block compacts before it grows, so once the block stands no turn
    // allocates.
    const char *const TEXT = "turned :: function(count int) int {\n    queue := [int: int]{}\n    for turn in 0 ..< count {\n        queue[turn] = turn\n        if turn >= 10 {\n            _ = queue.remove(turn - 10)\n        }\n    }\n"
                             "    return queue.length()\n}\n\nmain :: function() int {\n    return turned(3)\n}\n";
    built_program_t built = {};
    bytecode::verified_program_t program = {};
    PYCO_SCRIPT_REQUIRE(context, generate_text(context, TEXT, true, false, &built, &program));
    uint32_t function = function_named(&program, "turned");
    PYCO_SCRIPT_REQUIRE(context, function != UINT32_MAX);
    _counted_run_t few = _counted(context, &program, function, 1000, 10);
    _counted_run_t many = _counted(context, &program, function, 100000, 10);
    bool level = few.held && many.held && many.calls == few.calls && many.peak == few.peak;
    if (!level)
    {
        printf("a queue: 1,000 turns %llu calls and a peak of %zu bytes, 100,000 turns %llu and %zu (held %u, %u)\n", static_cast<unsigned long long>(few.calls), few.peak, static_cast<unsigned long long>(many.calls), many.peak, few.held, many.held);
    }
    PYCO_SCRIPT_CHECK(context, level);
    bytecode::destroy(&program);
    destroy(&built);
}

void each_map_allocation_refused_ends_out_of_memory(test::context_t *context)
{
    // The refusal sweep (the auditor's item 3): each run allocation a map makes refused in turn, its block made, grown
    // and copied on write and its keys' and values' arrays among them, ends `out_of_memory` with nothing left live, the
    // trap decided before anything changed; past the last, the run returns. A compaction makes none (the queue's case).
    // R20: a `&mutable` binding on a shared map with removed entries owns it first, an absent key's and a present
    // one's, so the copy's allocation is swept too.
    const char *const TEXT = "built :: function(count int) int {\n    numbers := [int: int]{}\n    for index in 0 ..< count {\n        numbers[index] = index * 2\n    }\n    copied := numbers\n    copied[100] = 1\n"
                             "    keys := copied.keys()\n    values := numbers.values()\n    _ = copied.remove(3)\n    _ = numbers.remove(0)\n    _ = numbers.remove(1)\n    shared := numbers\n"
                             "    if &mutable absent := numbers[1] {\n        absent = 5\n    } else {\n        numbers[1] = 7\n    }\n    if &mutable present := numbers[4] {\n        present += 1\n    }\n"
                             "    return numbers.length() + copied.length() + keys.length() + values.length() + shared.length()\n}\n\n"
                             "main :: function() int {\n    return built(3)\n}\n";
    built_program_t built = {};
    bytecode::verified_program_t program = {};
    PYCO_SCRIPT_REQUIRE(context, generate_text(context, TEXT, true, false, &built, &program));
    uint32_t function = function_named(&program, "built");
    PYCO_SCRIPT_REQUIRE(context, function != UINT32_MAX);
    const uint64_t argument[1] = {20};
    bool swept = true;
    uint64_t refused = 1;
    for (; refused < 1000 && swept; refused++)
    {
        core::tracking_allocator_t tracking = {.parent = context->allocator, .fail_at = refused};
        vm::context_t machine = {};
        PYCO_SCRIPT_REQUIRE(context, vm::create({.allocator = context->allocator, .recursion_limit = 0, .step_budget = 0, .register_capacity = 0, .relocate_at_every_call = false}, &machine));
        uint64_t result = 0;
        vm::ran_t ran = vm::run(&machine, &program, function, {argument, 1}, &result, core::allocator_of(&tracking));
        bool reached = refused <= core::allocation_count(&tracking);
        swept = reached ? ran == vm::ran_t::trapped && machine.trap == bytecode::trap_t::out_of_memory && core::live_count(&tracking) == 0 : ran == vm::ran_t::returned && result == 98;
        if (!swept)
        {
            printf("refusing run allocation %llu of %llu: ran %u, trap %u, %u live, result %llu\n", static_cast<unsigned long long>(refused), static_cast<unsigned long long>(core::allocation_count(&tracking)), static_cast<uint32_t>(ran),
                   static_cast<uint32_t>(machine.trap), core::live_count(&tracking), static_cast<unsigned long long>(result));
        }
        bool past = !reached;
        tracking.fail_at = 0;
        vm::destroy(&machine);
        core::destroy(&tracking);
        if (past)
        {
            break;
        }
    }
    printf("pyco-script-vm-tests: a map's allocations refused in turn: %llu\n", static_cast<unsigned long long>(refused - 1));
    PYCO_SCRIPT_CHECK(context, swept && refused > 4);
    bytecode::destroy(&program);
    destroy(&built);
}

void constants_of_each_nesting_read_with_no_allocation(test::context_t *context)
{
    // R22: constants of each nesting, an array of maps, a map of arrays of maps and an array of structs holding a map
    // of arrays, are made at load in their one order and read in place: 100,000 reads make the run allocations one
    // does, none.
    const char *const TEXT = "cell :: struct { name string, spots [string: []int] }\n\nTABLE :: [[\"a\": 1], [\"b\": 2, \"c\": 3]]\n\nNESTED :: [\"x\": [[1: true], [2: false, 3: true]], \"y\": [][int: bool]{}]\n\n"
                             "CELLS :: [cell { .name = \"a\", .spots = [\"p\": [1, 2]] }, cell { .name = \"b\", .spots = [\"q\": [3]] }]\n\n"
                             "read :: function(count int) int {\n    total := 0\n    for turn in 0 ..< count {\n        total += (TABLE[1][\"c\"] ?? 0) + (NESTED[\"x\"] ?? [][int: bool]{})[1].length() + (CELLS[1].spots[\"q\"] ?? []int{})[0]\n    }\n"
                             "    return total\n}\n\nmain :: function() int {\n    return read(3)\n}\n";
    built_program_t built = {};
    bytecode::verified_program_t program = {};
    PYCO_SCRIPT_REQUIRE(context, generate_text(context, TEXT, true, false, &built, &program));
    uint32_t function = function_named(&program, "read");
    PYCO_SCRIPT_REQUIRE(context, function != UINT32_MAX);
    _counted_run_t once = _counted(context, &program, function, 1, 8);
    _counted_run_t many = _counted(context, &program, function, 100000, 800000);
    bool none = once.held && many.held && many.calls == once.calls;
    if (!none)
    {
        printf("constants read: once %llu calls, 100,000 times %llu (held %u, %u)\n", static_cast<unsigned long long>(once.calls), static_cast<unsigned long long>(many.calls), once.held, many.held);
    }
    PYCO_SCRIPT_CHECK(context, none);
    bytecode::destroy(&program);
    destroy(&built);
}

namespace
{
    using bytecode::instruction_t;
    using bytecode::opcode_t;
    using bytecode::slot_kind_t;
    using bytecode::type_t;

    // A map's value read at a position no live entry holds, past its end or negative (R22's position trap): the map
    // program's constant map, `map_value_at` at r1's position.
    const type_t POSITION_RESULTS[] = {type_t::int32};
    const bytecode::slot_t POSITION_SLOTS[] = {{slot_kind_t::memory, 1, 0}};
    const instruction_t PAST_CODE[] = {
        {.opcode = opcode_t::address_of, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::copy_constant, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::load_immediate, .a = 1, .b = static_cast<uint8_t>(type_t::int32), .c = 0, .d = 0, .word = 2},
        {.opcode = opcode_t::map_value_at, .a = 2, .b = 0, .c = 1, .d = 0, .word = static_cast<uint32_t>(type_t::int32) | 1u << 8},
        {.opcode = opcode_t::return_values, .a = 2, .b = 1, .c = 0, .d = 0, .word = 0},
    };
    const instruction_t NEGATIVE_CODE[] = {
        {.opcode = opcode_t::address_of, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::copy_constant, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::load_immediate, .a = 1, .b = static_cast<uint8_t>(type_t::int32), .c = 0, .d = 0, .word = 0xFFFFFFFFu},
        {.opcode = opcode_t::map_value_at, .a = 2, .b = 0, .c = 1, .d = 0, .word = static_cast<uint32_t>(type_t::int32) | 1u << 8},
        {.opcode = opcode_t::return_values, .a = 2, .b = 1, .c = 0, .d = 0, .word = 0},
    };
    const hand_function_t PAST_FUNCTIONS[1] = {
        {.name = "main", .parameters = {}, .results = {POSITION_RESULTS, 1}, .write_back_count = 0, .frame_size = 3, .constants = {}, .table = {}, .table_low = 0, .table_default = 0,
         .code = {PAST_CODE, PYCO_SCRIPT_COUNT_OF(PAST_CODE)}, .name_range = {}, .modes = {}, .slots = {POSITION_SLOTS, 1}, .memory_size = 8, .counted_first = 0, .counted_count = 1},
    };
    const hand_function_t NEGATIVE_FUNCTIONS[1] = {
        {.name = "main", .parameters = {}, .results = {POSITION_RESULTS, 1}, .write_back_count = 0, .frame_size = 3, .constants = {}, .table = {}, .table_low = 0, .table_default = 0,
         .code = {NEGATIVE_CODE, PYCO_SCRIPT_COUNT_OF(NEGATIVE_CODE)}, .name_range = {}, .modes = {}, .slots = {POSITION_SLOTS, 1}, .memory_size = 8, .counted_first = 0, .counted_count = 1},
    };
} // namespace

void a_position_naming_no_entry_traps_alike(test::context_t *context)
{
    // R22: a position no live entry holds, past the map's two entries or negative, which `map_next` never gives but no
    // rule can rule out, traps `index_out_of_bounds` on the VM as on the evaluator, with and without debug info.
    const evaluator::limits_t limits = {.recursion_limit = 64, .step_budget = 1000};
    const hand_function_t *const BASES[2] = {PAST_FUNCTIONS, NEGATIVE_FUNCTIONS};
    const char *const NAMES[2] = {"a position past the map", "a negative position"};
    for (uint32_t base = 0; base < 2; base++)
    {
        for (uint32_t debug = 0; debug < 2; debug++)
        {
            bytecode::verified_program_t program = {};
            PYCO_SCRIPT_REQUIRE(context, verify_hand(context->allocator, BASES[base], 1, debug == 1, &program, &MAP_MEMORY));
            PYCO_SCRIPT_CHECK(context, vm_runs_alike(context, &program, 0, {}, limits, NAMES[base]));
            evaluator::outcome_t outcome = {.allocator = context->allocator};
            evaluator::ran_t ran = evaluator::run(bytecode::program(&program), 0, {}, limits, &outcome, evaluator::mode_t::checking);
            bool trapped = ran == evaluator::ran_t::ran && outcome.trap == bytecode::trap_t::index_out_of_bounds;
            if (!trapped)
            {
                printf("%s: ran %u, trap %u\n", NAMES[base], static_cast<uint32_t>(ran), static_cast<uint32_t>(outcome.trap));
            }
            PYCO_SCRIPT_CHECK(context, trapped);
            evaluator::destroy(&outcome);
            bytecode::destroy(&program);
        }
    }
}

namespace
{
    // AQ255: records 0 the payload {int32}, 1 its optional, 2 the map [int32: int32]; slots the map at 0 and a `?int32`
    // at 8. `_keyed_block` writes the rows that make the map: keys 0 to 6 inserted, each its value ten times it, then
    // keys 0 to 4 removed, so the block holds 7 entries, 2 live (keys 5 and 6 at positions 5 and 6), its room 8.
    const uint32_t KEYED_PAYLOAD[] = {static_cast<uint32_t>(bytecode::type_t::int32)};
    const uint32_t KEYED_OPTIONAL[] = {bytecode::RECORD_BASE + 0};
    const uint32_t KEYED_MAP[] = {static_cast<uint32_t>(bytecode::type_t::int32), static_cast<uint32_t>(bytecode::type_t::int32)};
    const hand_record_t KEYED_RECORDS[] = {{{KEYED_PAYLOAD, 1}}, {{KEYED_OPTIONAL, 1}, bytecode::record_kind_t::optional}, {{KEYED_MAP, 2}, bytecode::record_kind_t::map}};
    const hand_memory_t KEYED_MEMORY = {.records = {KEYED_RECORDS, 3}};
    const bytecode::slot_t KEYED_SLOTS[] = {{bytecode::slot_kind_t::memory, 2, 0}, {bytecode::slot_kind_t::memory, 1, 8}};
    constexpr uint32_t KEYED_MAP_WORD = 2u << 8;
    constexpr uint8_t INT32 = static_cast<uint8_t>(bytecode::type_t::int32);

    void _put(bytecode::instruction_t *code, uint32_t *count, bytecode::instruction_t row)
    {
        code[(*count)++] = row;
    }

    void _insert(bytecode::instruction_t *code, uint32_t *count, uint32_t key)
    {
        _put(code, count, {.opcode = bytecode::opcode_t::load_immediate, .a = 2, .b = INT32, .c = 0, .d = 0, .word = key});
        _put(code, count, {.opcode = bytecode::opcode_t::load_immediate, .a = 3, .b = INT32, .c = 0, .d = 0, .word = 10 * key});
        _put(code, count, {.opcode = bytecode::opcode_t::map_insert, .a = 0, .b = 2, .c = 3, .d = 0, .word = KEYED_MAP_WORD});
    }

    void _keyed_block(bytecode::instruction_t *code, uint32_t *count, uint32_t optional_at)
    {
        _put(code, count, {.opcode = bytecode::opcode_t::address_of, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0});
        _put(code, count, {.opcode = bytecode::opcode_t::zero, .a = 0, .b = 0, .c = 0, .d = 0, .word = 2u << 8});
        _put(code, count, {.opcode = bytecode::opcode_t::address_of, .a = 1, .b = 0, .c = 0, .d = 0, .word = optional_at});
        _put(code, count, {.opcode = bytecode::opcode_t::zero, .a = 1, .b = 0, .c = 0, .d = 0, .word = 1u << 8});
        for (uint32_t key = 0; key < 7; key++)
        {
            _insert(code, count, key);
        }
        for (uint32_t key = 0; key < 5; key++)
        {
            _put(code, count, {.opcode = bytecode::opcode_t::load_immediate, .a = 2, .b = INT32, .c = 0, .d = 0, .word = key});
            _put(code, count, {.opcode = bytecode::opcode_t::map_remove, .a = 1, .b = 0, .c = 2, .d = 0, .word = KEYED_MAP_WORD});
        }
    }

    // `into` = map_next from `from`, or the key (`key`) or value at position `from`, a crafted position.
    void _at(bytecode::instruction_t *code, uint32_t *count, bytecode::opcode_t opcode, uint8_t into, uint32_t from)
    {
        _put(code, count, {.opcode = bytecode::opcode_t::load_immediate, .a = 4, .b = INT32, .c = 0, .d = 0, .word = from});
        uint32_t word = opcode == bytecode::opcode_t::map_next ? KEYED_MAP_WORD : KEYED_MAP_WORD | INT32;
        _put(code, count, {.opcode = opcode, .a = into, .b = 0, .c = 4, .d = 0, .word = word});
    }
} // namespace

void positions_name_the_vms_entries_alike(test::context_t *context)
{
    // AQ255: a position is the VM's, an entry's number in its block, dead ones counted, renumbered by a compaction;
    // the evaluator models the block, so a crafted position names one entry on both. After the removals (no
    // compaction: 7 entries used, under R2's 8), `map_next` from 0, 3, 5, 6 and 7 gives 5, 5, 5, 6 and -1, and the key
    // at 5 is 5 and the value at 6 is 60. Keys 7 and 8 inserted: the block full at 8 with 3 live is past R2's bound,
    // so the insert compacts it first, keys 5 to 8 at 0 to 3: `map_next` from 0, 1 and 3 gives 0, 1 and 3, and the key
    // at 1 is 6. Keys 9 to 13 inserted: at 13 the block is full and not past the bound, so its room doubles, 13 at
    // position 8. A dead entry's position traps `index_out_of_bounds` on both. A removal compacts too: key 7 inserted
    // into the block as made (8 used, 3 live), then key 5 removed, 2 live of 8 past R2's bound, so keys 6 and 7 move
    // to 0 and 1: `map_next` from 0 gives 0, the keys at 0 and 1 are 6 and 7, the value at 1 is 70.
    bytecode::instruction_t code[96] = {};
    uint32_t count = 0;
    _keyed_block(code, &count, 8);
    const uint32_t FIRST_FROM[] = {0, 3, 5, 6, 7};
    for (uint32_t index = 0; index < 5; index++)
    {
        _at(code, &count, bytecode::opcode_t::map_next, static_cast<uint8_t>(10 + index), FIRST_FROM[index]);
    }
    _at(code, &count, bytecode::opcode_t::map_key_at, 15, 5);
    _at(code, &count, bytecode::opcode_t::map_value_at, 16, 6);
    _insert(code, &count, 7);
    _insert(code, &count, 8);
    const uint32_t SECOND_FROM[] = {0, 1, 3};
    for (uint32_t index = 0; index < 3; index++)
    {
        _at(code, &count, bytecode::opcode_t::map_next, static_cast<uint8_t>(17 + index), SECOND_FROM[index]);
    }
    _at(code, &count, bytecode::opcode_t::map_key_at, 20, 1);
    for (uint32_t key = 9; key < 14; key++)
    {
        _insert(code, &count, key);
    }
    _at(code, &count, bytecode::opcode_t::map_next, 21, 8);
    _at(code, &count, bytecode::opcode_t::map_key_at, 22, 8);
    _put(code, &count, {.opcode = bytecode::opcode_t::return_values, .a = 10, .b = 13, .c = 0, .d = 0, .word = 0});
    PYCO_SCRIPT_REQUIRE(context, count <= 96);
    static const bytecode::type_t RESULTS[13] = {bytecode::type_t::int32, bytecode::type_t::int32, bytecode::type_t::int32, bytecode::type_t::int32, bytecode::type_t::int32, bytecode::type_t::int32, bytecode::type_t::int32,
                                                 bytecode::type_t::int32, bytecode::type_t::int32, bytecode::type_t::int32, bytecode::type_t::int32, bytecode::type_t::int32, bytecode::type_t::int32};
    const int32_t EXPECTED[13] = {5, 5, 5, 6, -1, 5, 60, 0, 1, 3, 6, 8, 13};
    // The trap: the block as made, then the key at position 0, a dead entry's.
    bytecode::instruction_t dead[64] = {};
    uint32_t dead_count = 0;
    _keyed_block(dead, &dead_count, 8);
    _at(dead, &dead_count, bytecode::opcode_t::map_key_at, 10, 0);
    _put(dead, &dead_count, {.opcode = bytecode::opcode_t::return_values, .a = 10, .b = 1, .c = 0, .d = 0, .word = 0});
    bytecode::instruction_t compacted[64] = {};
    uint32_t compacted_count = 0;
    _keyed_block(compacted, &compacted_count, 8);
    _insert(compacted, &compacted_count, 7);
    _put(compacted, &compacted_count, {.opcode = bytecode::opcode_t::load_immediate, .a = 2, .b = INT32, .c = 0, .d = 0, .word = 5});
    _put(compacted, &compacted_count, {.opcode = bytecode::opcode_t::map_remove, .a = 1, .b = 0, .c = 2, .d = 0, .word = KEYED_MAP_WORD});
    _at(compacted, &compacted_count, bytecode::opcode_t::map_next, 10, 0);
    _at(compacted, &compacted_count, bytecode::opcode_t::map_key_at, 11, 0);
    _at(compacted, &compacted_count, bytecode::opcode_t::map_key_at, 12, 1);
    _at(compacted, &compacted_count, bytecode::opcode_t::map_value_at, 13, 1);
    _put(compacted, &compacted_count, {.opcode = bytecode::opcode_t::return_values, .a = 10, .b = 4, .c = 0, .d = 0, .word = 0});
    PYCO_SCRIPT_REQUIRE(context, compacted_count <= 64);
    const int32_t COMPACTED[4] = {0, 6, 7, 70};
    const hand_function_t FUNCTIONS[3] = {
        {.name = "main", .parameters = {}, .results = {RESULTS, 13}, .write_back_count = 0, .frame_size = 23, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {code, count}, .name_range = {}, .modes = {},
         .slots = {KEYED_SLOTS, 2}, .memory_size = 16, .counted_first = 0, .counted_count = 1},
        {.name = "dead", .parameters = {}, .results = {RESULTS, 1}, .write_back_count = 0, .frame_size = 11, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {dead, dead_count}, .name_range = {}, .modes = {},
         .slots = {KEYED_SLOTS, 2}, .memory_size = 16, .counted_first = 0, .counted_count = 1},
        {.name = "compacted", .parameters = {}, .results = {RESULTS, 4}, .write_back_count = 0, .frame_size = 14, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {compacted, compacted_count}, .name_range = {},
         .modes = {}, .slots = {KEYED_SLOTS, 2}, .memory_size = 16, .counted_first = 0, .counted_count = 1},
    };
    const evaluator::limits_t limits = {.recursion_limit = 64, .step_budget = 10000};
    bytecode::verified_program_t program = {};
    PYCO_SCRIPT_REQUIRE(context, verify_hand(context->allocator, FUNCTIONS, 3, false, &program, &KEYED_MEMORY));
    const char *const NAMES[3] = {"the positions", "a dead entry's position", "a removal compacting"};
    for (uint32_t function = 0; function < 3; function++)
    {
        PYCO_SCRIPT_CHECK(context, vm_runs_alike(context, &program, function, {}, limits, NAMES[function]));
        evaluator::outcome_t outcome = {.allocator = context->allocator};
        evaluator::ran_t ran = evaluator::run(bytecode::program(&program), function, {}, limits, &outcome, evaluator::mode_t::checking);
        bool held = ran == evaluator::ran_t::ran;
        if (held && function == 0)
        {
            held = outcome.trap == bytecode::trap_t::none && outcome.results.count == 13;
            for (uint32_t index = 0; index < 13 && held; index++)
            {
                held = static_cast<int32_t>(outcome.results.data[index]) == EXPECTED[index];
                if (!held)
                {
                    printf("the positions: result %u is %d, the VM's model %d\n", index, static_cast<int32_t>(outcome.results.data[index]), EXPECTED[index]);
                }
            }
        }
        else if (held && function == 2)
        {
            held = outcome.trap == bytecode::trap_t::none && outcome.results.count == 4;
            for (uint32_t index = 0; index < 4 && held; index++)
            {
                held = static_cast<int32_t>(outcome.results.data[index]) == COMPACTED[index];
                if (!held)
                {
                    printf("a removal compacting: result %u is %d, the VM's model %d\n", index, static_cast<int32_t>(outcome.results.data[index]), COMPACTED[index]);
                }
            }
        }
        else if (held)
        {
            held = outcome.trap == bytecode::trap_t::index_out_of_bounds;
        }
        if (!held)
        {
            printf("function %u: ran %u, trap %u, %u results\n", function, static_cast<uint32_t>(ran), static_cast<uint32_t>(outcome.trap), outcome.results.count);
        }
        PYCO_SCRIPT_CHECK(context, held);
        evaluator::destroy(&outcome);
    }
    bytecode::destroy(&program);
}

namespace
{
    // R7 on a shared block with dead entries: `_keyed_block`'s map (keys 5 and 6 live at block positions 5 and 6), then
    // copied to a second slot at 8, so the block is shared; the counted slots the two maps, the `?int32` at 16 after.
    const bytecode::slot_t SHARED_SLOTS[] = {{bytecode::slot_kind_t::memory, 2, 0}, {bytecode::slot_kind_t::memory, 2, 8}, {bytecode::slot_kind_t::memory, 1, 16}};

    void _shared_block(bytecode::instruction_t *code, uint32_t *count)
    {
        _keyed_block(code, count, 16);
        _put(code, count, {.opcode = bytecode::opcode_t::address_of, .a = 5, .b = 0, .c = 0, .d = 0, .word = 8});
        _put(code, count, {.opcode = bytecode::opcode_t::zero, .a = 5, .b = 0, .c = 0, .d = 0, .word = 2u << 8});
        _put(code, count, {.opcode = bytecode::opcode_t::copy, .a = 5, .b = 0, .c = 0, .d = 0, .word = 2u << 8});
    }
} // namespace

void a_shared_blocks_position_is_its_own_after_a_copy(test::context_t *context)
{
    // R7, the auditor's condition: a position is taken only from a block the map already owns. `map_own` copies the
    // shared block, compacting it, so `map_next` from 0 then gives 0, key 5's, and `map_value_store` writes 99 there:
    // the map reads 99 at 0 and the copy still 50 at its own position 5. A store at the stale position 5 on the shared
    // block owns first, in which 5 names no live entry: `index_out_of_bounds`. Alike on the evaluator and the VM.
    bytecode::instruction_t owned[96] = {};
    uint32_t owned_count = 0;
    _shared_block(owned, &owned_count);
    _put(owned, &owned_count, {.opcode = bytecode::opcode_t::map_own, .a = 0, .b = 0, .c = 0, .d = 0, .word = KEYED_MAP_WORD});
    _at(owned, &owned_count, bytecode::opcode_t::map_next, 6, 0);
    _put(owned, &owned_count, {.opcode = bytecode::opcode_t::load_immediate, .a = 7, .b = INT32, .c = 0, .d = 0, .word = 99});
    _put(owned, &owned_count, {.opcode = bytecode::opcode_t::map_value_store, .a = 0, .b = 6, .c = 7, .d = 0, .word = KEYED_MAP_WORD});
    _put(owned, &owned_count, {.opcode = bytecode::opcode_t::map_value_at, .a = 10, .b = 0, .c = 6, .d = 0, .word = KEYED_MAP_WORD | INT32});
    _put(owned, &owned_count, {.opcode = bytecode::opcode_t::load_immediate, .a = 4, .b = INT32, .c = 0, .d = 0, .word = 5});
    _put(owned, &owned_count, {.opcode = bytecode::opcode_t::map_value_at, .a = 11, .b = 5, .c = 4, .d = 0, .word = KEYED_MAP_WORD | INT32});
    _put(owned, &owned_count, {.opcode = bytecode::opcode_t::return_values, .a = 10, .b = 2, .c = 0, .d = 0, .word = 0});
    bytecode::instruction_t stale[96] = {};
    uint32_t stale_count = 0;
    _shared_block(stale, &stale_count);
    _put(stale, &stale_count, {.opcode = bytecode::opcode_t::load_immediate, .a = 4, .b = INT32, .c = 0, .d = 0, .word = 5});
    _put(stale, &stale_count, {.opcode = bytecode::opcode_t::load_immediate, .a = 7, .b = INT32, .c = 0, .d = 0, .word = 99});
    _put(stale, &stale_count, {.opcode = bytecode::opcode_t::map_value_store, .a = 0, .b = 4, .c = 7, .d = 0, .word = KEYED_MAP_WORD});
    _put(stale, &stale_count, {.opcode = bytecode::opcode_t::return_values, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0});
    static const bytecode::type_t RESULTS[2] = {bytecode::type_t::int32, bytecode::type_t::int32};
    const hand_function_t FUNCTIONS[2] = {
        {.name = "owned", .parameters = {}, .results = {RESULTS, 2}, .write_back_count = 0, .frame_size = 12, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {owned, owned_count}, .name_range = {},
         .modes = {}, .slots = {SHARED_SLOTS, 3}, .memory_size = 24, .counted_first = 0, .counted_count = 2},
        {.name = "stale", .parameters = {}, .results = {}, .write_back_count = 0, .frame_size = 8, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {stale, stale_count}, .name_range = {},
         .modes = {}, .slots = {SHARED_SLOTS, 3}, .memory_size = 24, .counted_first = 0, .counted_count = 2},
    };
    const evaluator::limits_t limits = {.recursion_limit = 64, .step_budget = 10000};
    bytecode::verified_program_t program = {};
    PYCO_SCRIPT_REQUIRE(context, verify_hand(context->allocator, FUNCTIONS, 2, false, &program, &KEYED_MEMORY));
    for (uint32_t function = 0; function < 2; function++)
    {
        PYCO_SCRIPT_CHECK(context, vm_runs_alike(context, &program, function, {}, limits, function == 0 ? "a store at an owned position" : "a store at a stale position"));
        evaluator::outcome_t outcome = {.allocator = context->allocator};
        evaluator::ran_t ran = evaluator::run(bytecode::program(&program), function, {}, limits, &outcome, evaluator::mode_t::checking);
        bool held = ran == evaluator::ran_t::ran &&
                    (function == 0 ? outcome.trap == bytecode::trap_t::none && outcome.results.count == 2 && static_cast<int32_t>(outcome.results.data[0]) == 99 && static_cast<int32_t>(outcome.results.data[1]) == 50
                                   : outcome.trap == bytecode::trap_t::index_out_of_bounds);
        if (!held)
        {
            printf("function %u: ran %u, trap %u, %u results\n", function, static_cast<uint32_t>(ran), static_cast<uint32_t>(outcome.trap), outcome.results.count);
        }
        PYCO_SCRIPT_CHECK(context, held);
        evaluator::destroy(&outcome);
    }
    bytecode::destroy(&program);
}

void a_found_position_is_its_own_after_a_copy(test::context_t *context)
{
    // R20, under the auditor's condition: a `&mutable` binding's map is made its own (`map_own`) before `map_find`
    // takes the key's position, so on the shared block with dead entries key 6 is found at 1 in the compacted copy and
    // the store there writes 99; the other holder keeps the old block, where key 6 is still at 6 with 60; a removed
    // key is absent, -1. Alike on the evaluator and the VM.
    bytecode::instruction_t code[96] = {};
    uint32_t count = 0;
    _shared_block(code, &count);
    _put(code, &count, {.opcode = bytecode::opcode_t::map_own, .a = 0, .b = 0, .c = 0, .d = 0, .word = KEYED_MAP_WORD});
    _put(code, &count, {.opcode = bytecode::opcode_t::load_immediate, .a = 4, .b = INT32, .c = 0, .d = 0, .word = 6});
    _put(code, &count, {.opcode = bytecode::opcode_t::map_find, .a = 10, .b = 0, .c = 4, .d = 0, .word = KEYED_MAP_WORD});
    _put(code, &count, {.opcode = bytecode::opcode_t::load_immediate, .a = 7, .b = INT32, .c = 0, .d = 0, .word = 99});
    _put(code, &count, {.opcode = bytecode::opcode_t::map_value_store, .a = 0, .b = 10, .c = 7, .d = 0, .word = KEYED_MAP_WORD});
    _put(code, &count, {.opcode = bytecode::opcode_t::map_value_at, .a = 11, .b = 0, .c = 10, .d = 0, .word = KEYED_MAP_WORD | INT32});
    _put(code, &count, {.opcode = bytecode::opcode_t::map_find, .a = 12, .b = 5, .c = 4, .d = 0, .word = KEYED_MAP_WORD});
    _put(code, &count, {.opcode = bytecode::opcode_t::map_value_at, .a = 13, .b = 5, .c = 12, .d = 0, .word = KEYED_MAP_WORD | INT32});
    _put(code, &count, {.opcode = bytecode::opcode_t::load_immediate, .a = 4, .b = INT32, .c = 0, .d = 0, .word = 3});
    _put(code, &count, {.opcode = bytecode::opcode_t::map_find, .a = 14, .b = 0, .c = 4, .d = 0, .word = KEYED_MAP_WORD});
    _put(code, &count, {.opcode = bytecode::opcode_t::return_values, .a = 10, .b = 5, .c = 0, .d = 0, .word = 0});
    static const bytecode::type_t RESULTS[5] = {bytecode::type_t::int32, bytecode::type_t::int32, bytecode::type_t::int32, bytecode::type_t::int32, bytecode::type_t::int32};
    const hand_function_t FUNCTIONS[1] = {
        {.name = "found", .parameters = {}, .results = {RESULTS, 5}, .write_back_count = 0, .frame_size = 15, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {code, count}, .name_range = {},
         .modes = {}, .slots = {SHARED_SLOTS, 3}, .memory_size = 24, .counted_first = 0, .counted_count = 2},
    };
    const evaluator::limits_t limits = {.recursion_limit = 64, .step_budget = 10000};
    bytecode::verified_program_t program = {};
    PYCO_SCRIPT_REQUIRE(context, verify_hand(context->allocator, FUNCTIONS, 1, false, &program, &KEYED_MEMORY));
    PYCO_SCRIPT_CHECK(context, vm_runs_alike(context, &program, 0, {}, limits, "a found position after a copy"));
    evaluator::outcome_t outcome = {.allocator = context->allocator};
    evaluator::ran_t ran = evaluator::run(bytecode::program(&program), 0, {}, limits, &outcome, evaluator::mode_t::checking);
    const int32_t EXPECTED[5] = {1, 99, 6, 60, -1};
    bool held = ran == evaluator::ran_t::ran && outcome.trap == bytecode::trap_t::none && outcome.results.count == 5;
    for (uint32_t index = 0; index < 5 && held; index++)
    {
        held = static_cast<int32_t>(outcome.results.data[index]) == EXPECTED[index];
        if (!held)
        {
            printf("a found position: result %u is %d, expected %d\n", index, static_cast<int32_t>(outcome.results.data[index]), EXPECTED[index]);
        }
    }
    PYCO_SCRIPT_CHECK(context, held);
    evaluator::destroy(&outcome);
    bytecode::destroy(&program);
}

namespace
{
    // R7's record value: records 0 the value {int32}, 1 its payload {record 0}, 2 its optional, 3 the map
    // [int32: record 0]; slots the map at 0 and its copy at 8 (the counted run), the value's slot at 16 and the `?V` at
    // 24. The map as `_keyed_block`'s: keys 0 to 6 inserted, each its value ten times it, keys 0 to 4 removed, then
    // copied to 8, so the block is shared, keys 5 and 6 live at block positions 5 and 6.
    const uint32_t VALUE_FIELDS[] = {static_cast<uint32_t>(bytecode::type_t::int32)};
    const uint32_t VALUE_PAYLOAD[] = {bytecode::RECORD_BASE + 0};
    const uint32_t VALUE_OPTIONAL[] = {bytecode::RECORD_BASE + 1};
    const uint32_t VALUE_MAP[] = {static_cast<uint32_t>(bytecode::type_t::int32), bytecode::RECORD_BASE + 0};
    const hand_record_t VALUE_RECORDS[] = {{{VALUE_FIELDS, 1}}, {{VALUE_PAYLOAD, 1}}, {{VALUE_OPTIONAL, 1}, bytecode::record_kind_t::optional}, {{VALUE_MAP, 2}, bytecode::record_kind_t::map}};
    const hand_memory_t VALUE_MEMORY = {.records = {VALUE_RECORDS, 4}};
    const bytecode::slot_t VALUE_SLOTS[] = {{bytecode::slot_kind_t::memory, 3, 0}, {bytecode::slot_kind_t::memory, 3, 8}, {bytecode::slot_kind_t::memory, 0, 16}, {bytecode::slot_kind_t::memory, 2, 24}};
    constexpr uint32_t VALUE_MAP_WORD = 3u << 8;

    void _shared_record_block(bytecode::instruction_t *code, uint32_t *count)
    {
        _put(code, count, {.opcode = bytecode::opcode_t::address_of, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0});
        _put(code, count, {.opcode = bytecode::opcode_t::zero, .a = 0, .b = 0, .c = 0, .d = 0, .word = VALUE_MAP_WORD});
        _put(code, count, {.opcode = bytecode::opcode_t::address_of, .a = 1, .b = 0, .c = 0, .d = 0, .word = 24});
        _put(code, count, {.opcode = bytecode::opcode_t::zero, .a = 1, .b = 0, .c = 0, .d = 0, .word = 2u << 8});
        _put(code, count, {.opcode = bytecode::opcode_t::address_of, .a = 3, .b = 0, .c = 0, .d = 0, .word = 16});
        _put(code, count, {.opcode = bytecode::opcode_t::zero, .a = 3, .b = 0, .c = 0, .d = 0, .word = 0u << 8});
        for (uint32_t key = 0; key < 7; key++)
        {
            _put(code, count, {.opcode = bytecode::opcode_t::load_immediate, .a = 2, .b = INT32, .c = 0, .d = 0, .word = key});
            _put(code, count, {.opcode = bytecode::opcode_t::load_immediate, .a = 6, .b = INT32, .c = 0, .d = 0, .word = 10 * key});
            _put(code, count, {.opcode = bytecode::opcode_t::store_through, .a = 6, .b = 3, .c = INT32, .d = 0, .word = 0});
            _put(code, count, {.opcode = bytecode::opcode_t::map_insert, .a = 0, .b = 2, .c = 3, .d = 0, .word = VALUE_MAP_WORD});
        }
        for (uint32_t key = 0; key < 5; key++)
        {
            _put(code, count, {.opcode = bytecode::opcode_t::load_immediate, .a = 2, .b = INT32, .c = 0, .d = 0, .word = key});
            _put(code, count, {.opcode = bytecode::opcode_t::map_remove, .a = 1, .b = 0, .c = 2, .d = 0, .word = VALUE_MAP_WORD});
        }
        _put(code, count, {.opcode = bytecode::opcode_t::address_of, .a = 5, .b = 0, .c = 0, .d = 0, .word = 8});
        _put(code, count, {.opcode = bytecode::opcode_t::zero, .a = 5, .b = 0, .c = 0, .d = 0, .word = VALUE_MAP_WORD});
        _put(code, count, {.opcode = bytecode::opcode_t::copy, .a = 5, .b = 0, .c = 0, .d = 0, .word = VALUE_MAP_WORD});
    }
} // namespace

void a_shared_blocks_value_is_bound_after_a_copy(test::context_t *context)
{
    // R7 with a record value, as the store's case: `map_own` copies the shared block, compacting it, so `map_next` from
    // 0 gives 0 and `map_value_element_mutable` binds key 5's value there, written 99 through it; the copy still reads
    // 50 at its own position 5 through `map_value_element`. The mutable row at the stale position 5 on the shared block
    // owns first, in which 5 names no live entry: `index_out_of_bounds`. Alike on the evaluator and the VM.
    bytecode::instruction_t owned[128] = {};
    uint32_t owned_count = 0;
    _shared_record_block(owned, &owned_count);
    _put(owned, &owned_count, {.opcode = bytecode::opcode_t::map_own, .a = 0, .b = 0, .c = 0, .d = 0, .word = VALUE_MAP_WORD});
    _put(owned, &owned_count, {.opcode = bytecode::opcode_t::load_immediate, .a = 4, .b = INT32, .c = 0, .d = 0, .word = 0});
    _put(owned, &owned_count, {.opcode = bytecode::opcode_t::map_next, .a = 6, .b = 0, .c = 4, .d = 0, .word = VALUE_MAP_WORD});
    _put(owned, &owned_count, {.opcode = bytecode::opcode_t::map_value_element_mutable, .a = 7, .b = 0, .c = 6, .d = 0, .word = VALUE_MAP_WORD});
    _put(owned, &owned_count, {.opcode = bytecode::opcode_t::load_immediate, .a = 8, .b = INT32, .c = 0, .d = 0, .word = 99});
    _put(owned, &owned_count, {.opcode = bytecode::opcode_t::store_through, .a = 8, .b = 7, .c = INT32, .d = 0, .word = 0});
    _put(owned, &owned_count, {.opcode = bytecode::opcode_t::load_through, .a = 10, .b = 7, .c = INT32, .d = 0, .word = 0});
    _put(owned, &owned_count, {.opcode = bytecode::opcode_t::load_immediate, .a = 4, .b = INT32, .c = 0, .d = 0, .word = 5});
    _put(owned, &owned_count, {.opcode = bytecode::opcode_t::map_value_element, .a = 9, .b = 5, .c = 4, .d = 0, .word = VALUE_MAP_WORD});
    _put(owned, &owned_count, {.opcode = bytecode::opcode_t::load_through, .a = 11, .b = 9, .c = INT32, .d = 0, .word = 0});
    _put(owned, &owned_count, {.opcode = bytecode::opcode_t::return_values, .a = 10, .b = 2, .c = 0, .d = 0, .word = 0});
    bytecode::instruction_t stale[128] = {};
    uint32_t stale_count = 0;
    _shared_record_block(stale, &stale_count);
    _put(stale, &stale_count, {.opcode = bytecode::opcode_t::load_immediate, .a = 4, .b = INT32, .c = 0, .d = 0, .word = 5});
    _put(stale, &stale_count, {.opcode = bytecode::opcode_t::map_value_element_mutable, .a = 7, .b = 0, .c = 4, .d = 0, .word = VALUE_MAP_WORD});
    _put(stale, &stale_count, {.opcode = bytecode::opcode_t::return_values, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0});
    static const bytecode::type_t RESULTS[2] = {bytecode::type_t::int32, bytecode::type_t::int32};
    const hand_function_t FUNCTIONS[2] = {
        {.name = "owned", .parameters = {}, .results = {RESULTS, 2}, .write_back_count = 0, .frame_size = 12, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {owned, owned_count}, .name_range = {},
         .modes = {}, .slots = {VALUE_SLOTS, 4}, .memory_size = 32, .counted_first = 0, .counted_count = 2},
        {.name = "stale", .parameters = {}, .results = {}, .write_back_count = 0, .frame_size = 8, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {stale, stale_count}, .name_range = {},
         .modes = {}, .slots = {VALUE_SLOTS, 4}, .memory_size = 32, .counted_first = 0, .counted_count = 2},
    };
    const evaluator::limits_t limits = {.recursion_limit = 64, .step_budget = 10000};
    bytecode::verified_program_t program = {};
    PYCO_SCRIPT_REQUIRE(context, verify_hand(context->allocator, FUNCTIONS, 2, false, &program, &VALUE_MEMORY));
    for (uint32_t function = 0; function < 2; function++)
    {
        PYCO_SCRIPT_CHECK(context, vm_runs_alike(context, &program, function, {}, limits, function == 0 ? "a value bound at an owned position" : "a value bound at a stale position"));
        evaluator::outcome_t outcome = {.allocator = context->allocator};
        evaluator::ran_t ran = evaluator::run(bytecode::program(&program), function, {}, limits, &outcome, evaluator::mode_t::checking);
        bool held = ran == evaluator::ran_t::ran &&
                    (function == 0 ? outcome.trap == bytecode::trap_t::none && outcome.results.count == 2 && static_cast<int32_t>(outcome.results.data[0]) == 99 && static_cast<int32_t>(outcome.results.data[1]) == 50
                                   : outcome.trap == bytecode::trap_t::index_out_of_bounds);
        if (!held)
        {
            printf("function %u: ran %u, trap %u, %u results\n", function, static_cast<uint32_t>(ran), static_cast<uint32_t>(outcome.trap), outcome.results.count);
        }
        PYCO_SCRIPT_CHECK(context, held);
        evaluator::destroy(&outcome);
    }
    bytecode::destroy(&program);
}

namespace
{
    // The map program's constant map read through a constant's cell (R41, 07), and through a copy of it: its length,
    // whether it holds "c" (that key's own cell or slot), its first live position and that position's value.
    const type_t CELL_RESULTS[] = {type_t::int32, type_t::boolean, type_t::int32, type_t::int32};
    const instruction_t CELL_READS[] = {
        {.opcode = opcode_t::constant_address, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::constant_address, .a = 1, .b = 0, .c = 0, .d = 0, .word = 1},
        {.opcode = opcode_t::map_length, .a = 2, .b = 0, .c = 0, .d = 0, .word = 1u << 8},
        {.opcode = opcode_t::map_contains, .a = 3, .b = 0, .c = 1, .d = 0, .word = 1u << 8},
        {.opcode = opcode_t::load_immediate, .a = 6, .b = static_cast<uint8_t>(type_t::int32), .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::map_next, .a = 4, .b = 0, .c = 6, .d = 0, .word = 1u << 8},
        {.opcode = opcode_t::map_value_at, .a = 5, .b = 0, .c = 4, .d = 0, .word = static_cast<uint32_t>(type_t::int32) | 1u << 8},
        {.opcode = opcode_t::return_values, .a = 2, .b = 4, .c = 0, .d = 0, .word = 0},
    };
    const bytecode::slot_t COPY_SLOTS[] = {{slot_kind_t::memory, 1, 0}, {slot_kind_t::memory, 0, 8}};
    const instruction_t COPY_READS[] = {
        {.opcode = opcode_t::address_of, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::address_of, .a = 1, .b = 0, .c = 0, .d = 0, .word = 8},
        {.opcode = opcode_t::copy_constant, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::copy_constant, .a = 1, .b = 0, .c = 0, .d = 0, .word = 1},
        {.opcode = opcode_t::map_length, .a = 2, .b = 0, .c = 0, .d = 0, .word = 1u << 8},
        {.opcode = opcode_t::map_contains, .a = 3, .b = 0, .c = 1, .d = 0, .word = 1u << 8},
        {.opcode = opcode_t::load_immediate, .a = 6, .b = static_cast<uint8_t>(type_t::int32), .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::map_next, .a = 4, .b = 0, .c = 6, .d = 0, .word = 1u << 8},
        {.opcode = opcode_t::map_value_at, .a = 5, .b = 0, .c = 4, .d = 0, .word = static_cast<uint32_t>(type_t::int32) | 1u << 8},
        {.opcode = opcode_t::return_values, .a = 2, .b = 4, .c = 0, .d = 0, .word = 0},
    };
    const hand_function_t CELL_FUNCTIONS[1] = {
        {.name = "main", .parameters = {}, .results = {CELL_RESULTS, 4}, .write_back_count = 0, .frame_size = 7, .constants = {}, .table = {}, .table_low = 0, .table_default = 0,
         .code = {CELL_READS, PYCO_SCRIPT_COUNT_OF(CELL_READS)}, .name_range = {}, .modes = {}, .slots = {}, .memory_size = 0, .counted_first = 0, .counted_count = 0},
    };
    const hand_function_t COPY_FUNCTIONS[1] = {
        {.name = "main", .parameters = {}, .results = {CELL_RESULTS, 4}, .write_back_count = 0, .frame_size = 7, .constants = {}, .table = {}, .table_low = 0, .table_default = 0,
         .code = {COPY_READS, PYCO_SCRIPT_COUNT_OF(COPY_READS)}, .name_range = {}, .modes = {}, .slots = {COPY_SLOTS, 2}, .memory_size = 16, .counted_first = 0, .counted_count = 2},
    };
} // namespace

void a_constant_maps_cell_is_read_in_place(test::context_t *context)
{
    // R41, 07: the verifier and the loader make a map's constant a cell, as a string's and an array's, so every row
    // that reads a map takes its read-only reference. The map program's map read through its cell and through a copy
    // gives the same on the VM and the evaluator, the latter in checking mode, where a cell it does not hold is a
    // broken assumption (the bytecode fuzz's map mutation, 005/07 Q18): 2 entries, "c" held, position 0, value 3.
    const evaluator::limits_t limits = {.recursion_limit = 64, .step_budget = 1000};
    const hand_function_t *const BASES[2] = {CELL_FUNCTIONS, COPY_FUNCTIONS};
    const char *const NAMES[2] = {"the map read through its cell", "the map read through a copy"};
    const uint64_t EXPECTED[4] = {2, 1, 0, 3};
    for (uint32_t base = 0; base < 2; base++)
    {
        for (uint32_t debug = 0; debug < 2; debug++)
        {
            bytecode::verified_program_t program = {};
            PYCO_SCRIPT_REQUIRE(context, verify_hand(context->allocator, BASES[base], 1, debug == 1, &program, &MAP_MEMORY));
            PYCO_SCRIPT_CHECK(context, vm_runs_alike(context, &program, 0, {}, limits, NAMES[base]));
            evaluator::outcome_t outcome = {.allocator = context->allocator};
            evaluator::ran_t ran = evaluator::run(bytecode::program(&program), 0, {}, limits, &outcome, evaluator::mode_t::checking);
            bool read = ran == evaluator::ran_t::ran && outcome.trap == bytecode::trap_t::none && outcome.results.count == 4;
            for (uint32_t result = 0; result < 4 && read; result++)
            {
                read = outcome.results.data[result] == EXPECTED[result];
            }
            if (!read)
            {
                core::string_view_t broken = evaluator::assumption_name(outcome.broken);
                printf("%s: ran %u, trap %u, %u results, broke %.*s\n", NAMES[base], static_cast<uint32_t>(ran), static_cast<uint32_t>(outcome.trap), outcome.results.count, static_cast<int>(broken.length), broken.data);
            }
            PYCO_SCRIPT_CHECK(context, read);
            evaluator::destroy(&outcome);
            bytecode::destroy(&program);
        }
    }
}

namespace
{
    // Records for R3's case: 0 a string; 1 { uint8, int64 }, seven bytes of padding between; 2 the payload { int32 };
    // 3 the payload { uint8, int64 }; 4 an enum of payloads 2 and 3; 5 { string, record 1, record 4 }.
    const uint32_t HASH_PADDED[] = {static_cast<uint32_t>(bytecode::type_t::uint8), static_cast<uint32_t>(bytecode::type_t::int64)};
    const uint32_t HASH_SMALL[] = {static_cast<uint32_t>(bytecode::type_t::int32)};
    const uint32_t HASH_CASES[] = {bytecode::RECORD_BASE + 2, bytecode::RECORD_BASE + 3};
    const uint32_t HASH_NESTED[] = {bytecode::RECORD_BASE + 0, bytecode::RECORD_BASE + 1, bytecode::RECORD_BASE + 4};
    const hand_record_t HASH_RECORDS[] = {{{nullptr, 0}, bytecode::record_kind_t::string}, {{HASH_PADDED, 2}}, {{HASH_SMALL, 1}}, {{HASH_PADDED, 2}}, {{HASH_CASES, 2}, bytecode::record_kind_t::enumeration}, {{HASH_NESTED, 3}}};
    const hand_memory_t HASH_MEMORY = {.records = {HASH_RECORDS, 6}};
    const bytecode::instruction_t HASH_CODE[] = {{.opcode = bytecode::opcode_t::return_values, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0}};
    const hand_function_t HASH_FUNCTIONS[1] = {
        {.name = "main", .parameters = {}, .results = {}, .write_back_count = 0, .frame_size = 0, .constants = {}, .table = {}, .table_low = 0, .table_default = 0, .code = {HASH_CODE, 1}, .name_range = {}, .modes = {}, .slots = {},
         .memory_size = 0, .counted_first = 0, .counted_count = 0},
    };

    // A string's header and bytes, as the run holds one: count 1, its length its capacity.
    struct _text_block_t
    {
        bytecode::string_header_t header;
        char bytes[8];
    };

    bool _alike(const bytecode::verified_program_t *program, uint32_t type, const uint8_t *one, const uint8_t *other, const uint64_t *seeds, uint32_t seed_count)
    {
        bool alike = bytecode::map_keys_equal(program, type, one, other);
        for (uint32_t seed = 0; seed < seed_count && alike; seed++)
        {
            alike = bytecode::map_hash(program, type, one, seeds[seed]) == bytecode::map_hash(program, type, other, seeds[seed]);
        }
        return alike;
    }
} // namespace

void equal_keys_hash_alike(test::context_t *context)
{
    // R3 (the auditor's item 1): for every kind a key may be, two keys `==` holds equal give one hash under every seed
    // and are equal to the map: a struct whose padding bytes differ, an enum whose union past its case's payload
    // differs, two strings of the same bytes in storage of their own, and a struct of them; and keys that differ are
    // unequal.
    bytecode::verified_program_t program = {};
    PYCO_SCRIPT_REQUIRE(context, verify_hand(context->allocator, HASH_FUNCTIONS, 1, false, &program, &HASH_MEMORY));
    test::random_t random = {.state = test::seed(context)};
    const uint64_t seeds[3] = {0, 1, test::next(&random)};
    // Integers of each width and `bool`, by their bits as the entry holds them.
    const uint8_t minus_one[8] = {0xFF};
    const uint8_t also_minus_one[8] = {0xFF};
    bool held = _alike(&program, static_cast<uint32_t>(bytecode::type_t::int8), minus_one, also_minus_one, seeds, 3);
    // A padded struct: { 1, 7 } with its padding zero, and with its padding set.
    uint8_t padded[2][16] = {};
    padded[0][0] = 1;
    padded[1][0] = 1;
    memset(padded[1] + 1, 0xAB, 7);
    padded[0][8] = 7;
    padded[1][8] = 7;
    held = held && _alike(&program, bytecode::RECORD_BASE + 1, padded[0], padded[1], seeds, 3);
    // An enum's case 0, { 5 }, the rest of its union zero, and set.
    uint64_t union_size = bytecode::record_layout(&program, 4).size;
    uint8_t cases[2][32] = {};
    PYCO_SCRIPT_REQUIRE(context, union_size <= 32);
    uint32_t payload = bytecode::field_offset(&program, 4, 0);
    for (uint32_t which = 0; which < 2; which++)
    {
        int32_t five = 5;
        memcpy(cases[which] + payload, &five, sizeof(five));
    }
    memset(cases[1] + payload + 4, 0xCD, static_cast<size_t>(union_size - payload - 4));
    held = held && _alike(&program, bytecode::RECORD_BASE + 4, cases[0], cases[1], seeds, 3);
    // Two strings of the same bytes, each its own storage, by their words.
    _text_block_t texts[2] = {{.header = {.count = 1, .length = 3, .capacity = 3}, .bytes = "abc"}, {.header = {.count = 1, .length = 3, .capacity = 3}, .bytes = "abc"}};
    uint64_t words[2] = {reinterpret_cast<uintptr_t>(&texts[0].header), reinterpret_cast<uintptr_t>(&texts[1].header)};
    held = held && _alike(&program, bytecode::RECORD_BASE + 0, reinterpret_cast<const uint8_t *>(&words[0]), reinterpret_cast<const uint8_t *>(&words[1]), seeds, 3);
    // A struct of them all.
    uint64_t nested_size = bytecode::record_layout(&program, 5).size;
    uint8_t nested[2][64] = {};
    PYCO_SCRIPT_REQUIRE(context, nested_size <= 64);
    for (uint32_t which = 0; which < 2; which++)
    {
        memcpy(nested[which] + bytecode::field_offset(&program, 5, 0), &words[which], sizeof(uint64_t));
        memcpy(nested[which] + bytecode::field_offset(&program, 5, 1), padded[which], 16);
        memcpy(nested[which] + bytecode::field_offset(&program, 5, 2), cases[which], static_cast<size_t>(union_size));
    }
    held = held && _alike(&program, bytecode::RECORD_BASE + 5, nested[0], nested[1], seeds, 3);
    // Keys that differ in a field, a tag or a byte are unequal.
    uint8_t other_padded[16] = {};
    memcpy(other_padded, padded[0], 16);
    other_padded[8] = 8;
    _text_block_t other_text = {.header = {.count = 1, .length = 3, .capacity = 3}, .bytes = "abd"};
    uint64_t other_word = reinterpret_cast<uintptr_t>(&other_text.header);
    uint8_t other_case[32] = {};
    memcpy(other_case, cases[0], 32);
    other_case[0] = 1; // the tag of case 1, its payload { 5, 0 }
    held = held && !bytecode::map_keys_equal(&program, bytecode::RECORD_BASE + 1, padded[0], other_padded) && !bytecode::map_keys_equal(&program, bytecode::RECORD_BASE + 0, reinterpret_cast<const uint8_t *>(&words[0]), reinterpret_cast<const uint8_t *>(&other_word)) &&
           !bytecode::map_keys_equal(&program, bytecode::RECORD_BASE + 4, cases[0], other_case);
    PYCO_SCRIPT_CHECK(context, held);
    bytecode::destroy(&program);
}

namespace
{
    // AQ243 item 3's records: 0 a string; 1 { int64, string }.
    const uint32_t TRANSFER_PAIR[] = {static_cast<uint32_t>(bytecode::type_t::int64), bytecode::RECORD_BASE + 0};
    const hand_record_t TRANSFER_RECORDS[] = {{{nullptr, 0}, bytecode::record_kind_t::string}, {{TRANSFER_PAIR, 2}}};
    const hand_memory_t TRANSFER_MEMORY = {.records = {TRANSFER_RECORDS, 2}};

    constexpr uint32_t _TRANSFER_BITS = 10; // an index of 1,024 slots
    constexpr uint32_t _TRANSFER_KEYS = 500;

    // The probes, on average, a lookup of each of `count` keys of `type` (each `size` bytes from `keys`) takes in an
    // index of 2^_TRANSFER_BITS slots filled with them in order by linear probing from their homes under `seed`, as
    // the VM's: a key's probes the slots from its home to its own, both counted.
    double _average_probes(const bytecode::verified_program_t *program, uint32_t type, const uint8_t *keys, uint32_t count, uint32_t size, uint64_t seed, uint8_t *taken)
    {
        constexpr uint64_t SLOTS = uint64_t{1} << _TRANSFER_BITS;
        memset(taken, 0, SLOTS);
        uint64_t probes = 0;
        for (uint32_t key = 0; key < count; key++)
        {
            uint64_t slot = (bytecode::map_hash(program, type, keys + uint64_t{key} * size, seed) | 1) >> (64 - _TRANSFER_BITS);
            probes++;
            while (taken[slot] != 0)
            {
                slot = (slot + 1) & (SLOTS - 1);
                probes++;
            }
            taken[slot] = 1;
        }
        return static_cast<double>(probes) / count;
    }
} // namespace

void a_collided_key_set_spreads_under_another_seed(test::context_t *context)
{
    // AQ243 item 3, R3, R21: a key set built to share one home slot under seed 0, the cost a known seed lets a program
    // make, probes as a random hash's under seed 1 and under the case's random seed, for strings, integers and a struct
    // of an integer and a string: about half its keys a lookup at seed 0, under 3 under the others (a random hash's is
    // about 1.5 at this load, half the index).
    bytecode::verified_program_t program = {};
    PYCO_SCRIPT_REQUIRE(context, verify_hand(context->allocator, HASH_FUNCTIONS, 1, false, &program, &TRANSFER_MEMORY));
    test::random_t random = {.state = test::seed(context)};
    const uint64_t seeds[2] = {1, test::next(&random)};
    static uint8_t taken[uint64_t{1} << _TRANSFER_BITS];
    // Strings `key_<n>` whose hash's home under seed 0 is slot 0, each tried in a header of its own on the stack.
    static char spelled[_TRANSFER_KEYS][24];
    static uint64_t words[_TRANSFER_KEYS];
    static uint64_t integers[_TRANSFER_KEYS];
    static uint8_t pairs[_TRANSFER_KEYS][16];
    uint32_t found = 0;
    for (uint64_t candidate = 0; found < _TRANSFER_KEYS && candidate < 100000000; candidate++)
    {
        char name[24];
        int length = snprintf(name, sizeof(name), "key_%llu", static_cast<unsigned long long>(candidate));
        uint8_t block[sizeof(bytecode::string_header_t) + 24] = {};
        bytecode::string_header_t header = {.count = 1, .length = static_cast<uint32_t>(length), .capacity = static_cast<uint32_t>(length)};
        memcpy(block, &header, sizeof(header));
        memcpy(block + sizeof(header), name, static_cast<size_t>(length));
        uint64_t word = reinterpret_cast<uintptr_t>(block);
        if ((bytecode::map_hash(&program, bytecode::RECORD_BASE + 0, reinterpret_cast<const uint8_t *>(&word), 0) | 1) >> (64 - _TRANSFER_BITS) == 0)
        {
            memcpy(spelled[found], name, static_cast<size_t>(length));
            found++;
        }
    }
    PYCO_SCRIPT_REQUIRE(context, found == _TRANSFER_KEYS);
    // Each string's own storage: a header, then its bytes, the word its header's address.
    static uint8_t storage[_TRANSFER_KEYS][sizeof(bytecode::string_header_t) + 24];
    for (uint32_t key = 0; key < _TRANSFER_KEYS; key++)
    {
        uint32_t length = static_cast<uint32_t>(strlen(spelled[key]));
        bytecode::string_header_t header = {.count = 1, .length = length, .capacity = length};
        memcpy(storage[key], &header, sizeof(header));
        memcpy(storage[key] + sizeof(header), spelled[key], length);
        words[key] = reinterpret_cast<uintptr_t>(storage[key]);
    }
    // Integers likewise, and pairs of one of them and the string "abc".
    found = 0;
    for (uint64_t candidate = 0; found < _TRANSFER_KEYS && candidate < 100000000; candidate++)
    {
        if ((bytecode::map_hash(&program, static_cast<uint32_t>(bytecode::type_t::int64), reinterpret_cast<const uint8_t *>(&candidate), 0) | 1) >> (64 - _TRANSFER_BITS) == 0)
        {
            integers[found++] = candidate;
        }
    }
    PYCO_SCRIPT_REQUIRE(context, found == _TRANSFER_KEYS);
    static uint8_t abc[sizeof(bytecode::string_header_t) + 8];
    bytecode::string_header_t abc_header = {.count = 1, .length = 3, .capacity = 3};
    memcpy(abc, &abc_header, sizeof(abc_header));
    memcpy(abc + sizeof(abc_header), "abc", 3);
    uint64_t abc_word = reinterpret_cast<uintptr_t>(abc);
    uint32_t text_at = bytecode::field_offset(&program, 1, 1);
    found = 0;
    for (uint64_t candidate = 0; found < _TRANSFER_KEYS && candidate < 100000000; candidate++)
    {
        uint8_t pair[16] = {};
        memcpy(pair + bytecode::field_offset(&program, 1, 0), &candidate, sizeof(candidate));
        memcpy(pair + text_at, &abc_word, sizeof(abc_word));
        if ((bytecode::map_hash(&program, bytecode::RECORD_BASE + 1, pair, 0) | 1) >> (64 - _TRANSFER_BITS) == 0)
        {
            memcpy(pairs[found++], pair, sizeof(pair));
        }
    }
    PYCO_SCRIPT_REQUIRE(context, found == _TRANSFER_KEYS);
    struct set_t
    {
        const char *name;
        uint32_t type;
        const uint8_t *keys;
        uint32_t size;
    };
    const set_t SETS[3] = {{"strings", bytecode::RECORD_BASE + 0, reinterpret_cast<const uint8_t *>(words), 8},
                           {"integers", static_cast<uint32_t>(bytecode::type_t::int64), reinterpret_cast<const uint8_t *>(integers), 8},
                           {"pairs of an integer and a string", bytecode::RECORD_BASE + 1, &pairs[0][0], 16}};
    for (const set_t &set : SETS)
    {
        double collided = _average_probes(&program, set.type, set.keys, _TRANSFER_KEYS, set.size, 0, taken);
        double first = _average_probes(&program, set.type, set.keys, _TRANSFER_KEYS, set.size, seeds[0], taken);
        double second = _average_probes(&program, set.type, set.keys, _TRANSFER_KEYS, set.size, seeds[1], taken);
        printf("pyco-script-vm-tests: %s built to collide under seed 0 probe %.4f there, %.4f under seed 1 and %.4f under %llu\n", set.name, collided, first, second, static_cast<unsigned long long>(seeds[1]));
        PYCO_SCRIPT_CHECK(context, collided > _TRANSFER_KEYS / 4.0 && first < 3.0 && second < 3.0);
    }
    bytecode::destroy(&program);
}

namespace
{
    // A block's average probe, read from its own index: each slot naming an entry, its distance from that entry's
    // home, plus 1, over its entries.
    double _block_probes(const bytecode::map_header_t *header)
    {
        const uint8_t *entries = reinterpret_cast<const uint8_t *>(header + 1);
        const uint64_t *index = reinterpret_cast<const uint64_t *>(entries + uint64_t{header->capacity} * header->entry_bytes);
        uint64_t slots = uint64_t{1} << header->index_bits;
        uint64_t total = 0;
        for (uint64_t slot = 0; slot < slots; slot++)
        {
            if (index[slot] == 0)
            {
                continue;
            }
            uint64_t stored = 0;
            memcpy(&stored, entries + ((index[slot] & 0xFFFFFFFFull) - 1) * header->entry_bytes, sizeof(stored));
            total += ((slot - (stored >> (64 - header->index_bits))) & (slots - 1)) + 1;
        }
        return header->length == 0 ? 0.0 : static_cast<double>(total) / header->length;
    }
} // namespace

void a_written_constant_map_takes_the_runs_seed(test::context_t *context)
{
    // AQ248, R21: a map begun as a constant literal, the program's under seed 0, then given a key set built to share
    // one home slot under seed 0, is copied on its first write under the run's seed, its keys hashed again: under seed
    // 0 the set collides (the control), and under seed 1 and the case's random seed it spreads as a random hash's, its
    // block holding R15's rules and its seed the run's.
    constexpr uint32_t KEYS = 500;
    constexpr uint32_t BITS = 10; // 501 keys: room for 512, an index of 1,024 slots
    bytecode::verified_program_t keyed = {};
    PYCO_SCRIPT_REQUIRE(context, verify_hand(context->allocator, HASH_FUNCTIONS, 1, false, &keyed, &TRANSFER_MEMORY));
    core::string_builder_t text = {.bytes = {.allocator = context->allocator}};
    bool kept = core::append(&text, core::text("KEYS :: ["));
    uint32_t found = 0;
    for (uint32_t candidate = 0; found < KEYS && candidate < 100000000 && kept; candidate++)
    {
        uint64_t bits = candidate;
        if ((bytecode::map_hash(&keyed, static_cast<uint32_t>(bytecode::type_t::int32), reinterpret_cast<const uint8_t *>(&bits), 0) | 1) >> (64 - BITS) == 0)
        {
            kept = (found == 0 || core::append(&text, core::text(", "))) && core::append_unsigned(&text, candidate);
            found++;
        }
    }
    kept = kept && core::append(&text, core::text("]\n\nmain :: function() [int: int] {\n    numbers := [-1: 0]\n    for key in KEYS {\n        numbers[key] = 1\n    }\n    return numbers\n}\n"));
    bytecode::destroy(&keyed);
    PYCO_SCRIPT_REQUIRE(context, kept && found == KEYS);
    core::string_builder_t terminated = {.bytes = {.allocator = context->allocator}};
    PYCO_SCRIPT_REQUIRE(context, core::append(&terminated, core::view(&text)) && core::push(&terminated.bytes, '\0'));
    built_program_t built = {};
    bytecode::verified_program_t program = {};
    PYCO_SCRIPT_REQUIRE(context, generate_text(context, terminated.bytes.data, true, false, &built, &program));
    // The entry, run as a host runs it, its result's area an argument (the spec runner's way).
    PYCO_SCRIPT_REQUIRE(context, built.ir.entry >= 0);
    uint32_t function = static_cast<uint32_t>(built.ir.entry);
    const bytecode::function_t shown = bytecode::function(bytecode::program(&program), function);
    uint32_t record = UINT32_MAX;
    for (uint32_t slot = 0; slot < shown.slots.count; slot++)
    {
        record = shown.slots.data[slot].kind == bytecode::slot_kind_t::memory ? record : shown.slots.data[slot].record;
    }
    PYCO_SCRIPT_REQUIRE(context, record != UINT32_MAX && shown.parameters.count == 1);
    test::random_t random = {.state = test::seed(context)};
    const uint64_t seeds[3] = {0, 1, test::next(&random)};
    for (uint64_t seed : seeds)
    {
        vm::context_t machine = {};
        PYCO_SCRIPT_REQUIRE(context, vm::create({.allocator = context->allocator, .recursion_limit = 0, .step_budget = 0, .register_capacity = 0, .relocate_at_every_call = false, .map_seed = seed}, &machine));
        alignas(8) uint8_t area[8] = {};
        const uint64_t arguments[1] = {reinterpret_cast<uint64_t>(area)};
        uint64_t results[1] = {};
        bool ran = vm::run(&machine, &program, function, {arguments, 1}, results) == vm::ran_t::returned;
        uint64_t word = 0;
        memcpy(&word, area, sizeof(word));
        const bytecode::map_header_t *header = reinterpret_cast<const bytecode::map_header_t *>(static_cast<uintptr_t>(word));
        bool held = ran && header != nullptr && header->length == KEYS + 1 && header->index_bits == BITS && header->seed == seed && bytecode::map_block_holds(&program, header);
        double probes = held ? _block_probes(header) : 0.0;
        printf("pyco-script-vm-tests: a constant map given a key set collided under seed 0, run under %llu: held %u, %.4f probes a key\n", static_cast<unsigned long long>(seed), held, probes);
        PYCO_SCRIPT_CHECK(context, held && (seed == 0 ? probes > KEYS / 4.0 : probes < 3.0));
        vm::release_area(&machine, record, area);
        vm::destroy(&machine);
    }
    bytecode::destroy(&program);
    destroy(&built);
    core::destroy(&terminated.bytes);
    core::destroy(&text.bytes);
}
