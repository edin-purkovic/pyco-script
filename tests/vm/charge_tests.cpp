// tests/vm/charge_tests.cpp - the compile-time VM's charges counted by hand (plans/006-abstraction 04 R24 to R28):
// each routine that lends its count to its caller reaching the budget through that count alone, a key's bytes by its
// parts, and the limit's edge on both objects of vm.cpp.
//
// A case runs `work(on, ...)` twice on each VM, once doing its operation and once not, so everything else cancels:
// E = S(on) - S(off), S a run's steps with no budget. Two arguments (or two programs) whose operation differs only in
// the lent count then differ in E by exactly that count's steps, counted here by hand from the rates
// (vm_compile_time.h); on the run's VM, which charges nothing, they do not differ. At its own steps a run returns, and
// at one fewer it traps `budget_exhausted`, on both objects.
//
// The keys are int64s chosen through the inverse of the VM's integer key hash (`core::mix64`, seed 0), each held here
// to `bytecode::map_hash`: keys of one place share the hash's high 32 bits, so they share a home slot at every size
// and the i-th of them is i slots past it; keys apart have distinct top bits, so each has its own home at every size
// their map reaches. A program of the one and of the other runs the same instructions, and differs in probes alone.

#include "cases.h"

#include <pyco-script/src/vm/vm_compile_time.h>

#include <stdio.h>
#include <string.h>

using namespace pyco_script;
namespace charges = pyco_script::vm::compile_time;

namespace
{
    // core::mix64 and its inverse: each `x ^= x >> 33` is its own inverse (33 is past half the width), and each
    // multiply by an odd constant is undone by its inverse modulo 2^64 (Newton's iteration, five rounds for 64 bits).
    uint64_t _inverse(uint64_t odd)
    {
        uint64_t inverse = odd;
        for (uint32_t round = 0; round < 5; round++)
        {
            inverse *= 2 - odd * inverse;
        }
        return inverse;
    }

    uint64_t _unmix(uint64_t hash)
    {
        hash ^= hash >> 33;
        hash *= _inverse(0xC4CEB9FE1A85EC53ull);
        hash ^= hash >> 33;
        hash *= _inverse(0xFF51AFD7ED558CCDull);
        hash ^= hash >> 33;
        return hash;
    }

    // The key whose hash is `hash`.
    int64_t _key_of(uint64_t hash)
    {
        uint64_t key = _unmix(hash);
        return static_cast<int64_t>(key);
    }

    // The hash of the `index`-th key of one place, and of the `index`-th key apart, among `count` (a power of two):
    // the one place's high half the same, its low half the key's own; apart, the index in the top log2(count) bits.
    uint64_t _one_place(uint32_t index)
    {
        return (uint64_t{0x5A5A5A5A} << 32) | (uint64_t{index} << 1);
    }

    uint64_t _apart(uint32_t index, uint32_t count)
    {
        uint32_t bits = 0;
        while ((uint32_t{1} << bits) < count)
        {
            bits++;
        }
        return (uint64_t{index} << (64 - bits)) | 0x10;
    }

    // A program's text: `signature`, then `keys := [int64(...), ...]` of `count` keys of one place or apart inside
    // `work`, then `body`, into `text` of `room` bytes.
    bool _keyed(char *text, size_t room, uint32_t count, bool one_place, const char *signature, const char *body)
    {
        size_t length = static_cast<size_t>(snprintf(text, room, "%s {\n    keys := [", signature));
        for (uint32_t index = 0; index < count && length < room; index++)
        {
            int64_t key = _key_of(one_place ? _one_place(index) : _apart(index, count));
            length += static_cast<size_t>(snprintf(text + length, room - length, "%sint64(%lld)", index == 0 ? "" : ", ", static_cast<long long>(key)));
        }
        if (length < room)
        {
            length += static_cast<size_t>(snprintf(text + length, room - length, "]\n%s", body));
        }
        return length < room;
    }

    // Whether every key of the program's set hashes as it was chosen to, by `bytecode::map_hash` under seed 0.
    bool _hashes_hold(const bytecode::verified_program_t *program, uint32_t count, bool one_place)
    {
        for (uint32_t index = 0; index < count; index++)
        {
            uint64_t wanted = one_place ? _one_place(index) : _apart(index, count);
            int64_t key = _key_of(wanted);
            uint8_t bytes[8] = {};
            memcpy(bytes, &key, sizeof(key));
            if (bytecode::map_hash(program, static_cast<uint32_t>(bytecode::type_t::int64), bytes, 0) != wanted)
            {
                printf("the key %u of %s hashes to %llx, not %llx\n", index, one_place ? "one place" : "apart", static_cast<unsigned long long>(bytecode::map_hash(program, static_cast<uint32_t>(bytecode::type_t::int64), bytes, 0)),
                       static_cast<unsigned long long>(wanted));
                return false;
            }
        }
        return true;
    }

    struct _ran_t
    {
        bool made;
        bool returned;
        bytecode::trap_t trap;
        uint64_t steps;
        uint32_t offset;  // the trapping instruction's word offset
        uint64_t pending; // what the compile-time VM's last row owes, not settled at the run's end (R30, AQ517)
    };

    // `function` of `program` run once on the compile-time VM or the run's, with `budget`: 0 none, every step counted;
    // on the compile-time VM with a count whose limit is `limit` (R6), which counts its blocks made (R30).
    _ran_t _run_limited(test::context_t *context, const bytecode::verified_program_t *program, uint32_t function, const uint64_t *arguments, uint32_t count, bool compile_time, uint64_t budget, uint64_t limit)
    {
        vm::options_t options = {.allocator = context->allocator, .recursion_limit = 1024, .step_budget = budget, .register_capacity = 4096, .relocate_at_every_call = false, .map_seed = 0, .memory_chunk_size = uint64_t{1} << 16, .first_chunk = true};
        vm::context_t machine = {};
        vm::counter_t counter = {.base = 0, .used = 0, .kept = 0, .limit = limit, .past = false, .owed = 0, .inner = nullptr, .counting = {}};
        _ran_t ran = {};
        ran.made = compile_time ? charges::create(options, &machine) : vm::create(options, &machine);
        if (!ran.made)
        {
            return ran;
        }
        machine.counter = compile_time ? &counter : nullptr;
        uint64_t results[8] = {};
        core::view_t<const uint64_t> given = {.data = arguments, .count = count};
        vm::ran_t ended = compile_time ? charges::run(&machine, program, function, given, results) : vm::run(&machine, program, function, given, results);
        ran.returned = ended == vm::ran_t::returned;
        ran.trap = machine.trap;
        ran.steps = machine.steps;
        ran.offset = machine.trap_offset;
        ran.pending = counter.owed;
        if (compile_time)
        {
            charges::destroy(&machine);
        }
        else
        {
            vm::destroy(&machine);
        }
        return ran;
    }

    // As `_run_limited`, with a count of no limit.
    _ran_t _run(test::context_t *context, const bytecode::verified_program_t *program, uint32_t function, const uint64_t *arguments, uint32_t count, bool compile_time, uint64_t budget)
    {
        return _run_limited(context, program, function, arguments, count, compile_time, budget, UINT64_MAX);
    }

    // E, a run's steps with its operation less its steps without, and the steps with it: `arguments`' first word is
    // `on`, set here.
    struct _difference_t
    {
        bool held;
        uint64_t with;
        uint64_t operation;
    };

    _difference_t _difference(test::context_t *context, const bytecode::verified_program_t *program, uint32_t function, uint64_t *arguments, uint32_t count, bool compile_time)
    {
        arguments[0] = 1;
        _ran_t on = _run(context, program, function, arguments, count, compile_time, 0);
        arguments[0] = 0;
        _ran_t off = _run(context, program, function, arguments, count, compile_time, 0);
        bool held = on.made && off.made && on.returned && off.returned && on.steps >= off.steps;
        return {.held = held, .with = on.steps, .operation = held ? on.steps - off.steps : 0};
    }

    // At its own steps the run with its operation returns, and at one fewer traps by the budget, on each object. A
    // budget of 0 is none, so a run of one step has no edge to show, and is refused here.
    bool _edge(test::context_t *context, const bytecode::verified_program_t *program, uint32_t function, uint64_t *arguments, uint32_t count, bool compile_time, uint64_t steps, const char *name)
    {
        if (steps < 2)
        {
            printf("%s, the %s VM: %llu steps, no edge to show\n", name, compile_time ? "compile-time" : "run's", static_cast<unsigned long long>(steps));
            return false;
        }
        arguments[0] = 1;
        _ran_t at = _run(context, program, function, arguments, count, compile_time, steps);
        _ran_t under = _run(context, program, function, arguments, count, compile_time, steps - 1);
        bool held = at.returned && at.steps == steps && !under.returned && under.trap == bytecode::trap_t::budget_exhausted;
        if (!held)
        {
            printf("%s, the %s VM: at %llu steps returned %u (%llu steps), at one fewer returned %u, trap %u\n", name, compile_time ? "compile-time" : "run's", static_cast<unsigned long long>(steps), at.returned, static_cast<unsigned long long>(at.steps),
                   under.returned, static_cast<uint32_t>(under.trap));
        }
        return held;
    }

    // One program's case: its E at `first` arguments less its E at `second`, on the compile-time VM, is `expected`;
    // on the run's VM 0; and the edge holds at `first`, on both.
    void _counted(test::context_t *context, const char *text, const uint64_t *first, const uint64_t *second, uint32_t count, uint64_t expected, const char *name)
    {
        built_program_t built = {};
        bytecode::verified_program_t program = {};
        PYCO_SCRIPT_REQUIRE(context, generate_text(context, text, false, false, &built, &program));
        uint32_t function = function_named(&program, "work");
        PYCO_SCRIPT_REQUIRE(context, function != UINT32_MAX);
        uint64_t arguments[4] = {};
        PYCO_SCRIPT_REQUIRE(context, count <= 4);
        _difference_t found[2][2] = {};
        for (uint32_t object = 0; object < 2; object++)
        {
            memcpy(arguments, first, count * sizeof(uint64_t));
            found[object][0] = _difference(context, &program, function, arguments, count, object == 0);
            memcpy(arguments, second, count * sizeof(uint64_t));
            found[object][1] = _difference(context, &program, function, arguments, count, object == 0);
        }
        bool ran = found[0][0].held && found[0][1].held && found[1][0].held && found[1][1].held;
        uint64_t charged = found[0][0].operation - found[0][1].operation;
        bool counted = ran && found[0][0].operation >= found[0][1].operation && charged == expected && found[1][0].operation == found[1][1].operation;
        printf("pyco-script-vm-tests: %s: the compile-time VM %llu steps apart, by hand %llu; the run's VM %llu and %llu\n", name, static_cast<unsigned long long>(charged), static_cast<unsigned long long>(expected),
               static_cast<unsigned long long>(found[1][0].operation), static_cast<unsigned long long>(found[1][1].operation));
        PYCO_SCRIPT_CHECK(context, counted);
        if (ran)
        {
            memcpy(arguments, first, count * sizeof(uint64_t));
            PYCO_SCRIPT_CHECK(context, _edge(context, &program, function, arguments, count, true, found[0][0].with, name));
            PYCO_SCRIPT_CHECK(context, _edge(context, &program, function, arguments, count, false, found[1][0].with, name));
        }
        bytecode::destroy(&program);
        destroy(&built);
    }

    // Two programs' case, keys of one place against keys apart: their E apart at `arguments`, on the compile-time VM,
    // is `expected`, on the run's 0; and the edge holds for the one place's, on both.
    void _placed(test::context_t *context, uint32_t keys, const char *signature, const char *body, const uint64_t *given, uint32_t count, uint64_t expected, const char *name)
    {
        static char text[2][65536];
        built_program_t built[2] = {};
        bytecode::verified_program_t program[2] = {};
        uint32_t function[2] = {};
        for (uint32_t set = 0; set < 2; set++)
        {
            PYCO_SCRIPT_REQUIRE(context, _keyed(text[set], sizeof text[set], keys, set == 0, signature, body));
            PYCO_SCRIPT_REQUIRE(context, generate_text(context, text[set], false, false, &built[set], &program[set]));
            PYCO_SCRIPT_REQUIRE(context, _hashes_hold(&program[set], keys, set == 0));
            function[set] = function_named(&program[set], "work");
            PYCO_SCRIPT_REQUIRE(context, function[set] != UINT32_MAX);
        }
        uint64_t arguments[4] = {};
        PYCO_SCRIPT_REQUIRE(context, count <= 4);
        _difference_t found[2][2] = {};
        for (uint32_t object = 0; object < 2; object++)
        {
            for (uint32_t set = 0; set < 2; set++)
            {
                memcpy(arguments, given, count * sizeof(uint64_t));
                found[object][set] = _difference(context, &program[set], function[set], arguments, count, object == 0);
            }
        }
        bool ran = found[0][0].held && found[0][1].held && found[1][0].held && found[1][1].held;
        uint64_t charged = found[0][0].operation - found[0][1].operation;
        bool counted = ran && found[0][0].operation >= found[0][1].operation && charged == expected && found[1][0].operation == found[1][1].operation;
        printf("pyco-script-vm-tests: %s: the compile-time VM %llu steps apart, by hand %llu; the run's VM %llu and %llu\n", name, static_cast<unsigned long long>(charged), static_cast<unsigned long long>(expected),
               static_cast<unsigned long long>(found[1][0].operation), static_cast<unsigned long long>(found[1][1].operation));
        PYCO_SCRIPT_CHECK(context, counted);
        if (ran)
        {
            memcpy(arguments, given, count * sizeof(uint64_t));
            PYCO_SCRIPT_CHECK(context, _edge(context, &program[0], function[0], arguments, count, true, found[0][0].with, name));
            PYCO_SCRIPT_CHECK(context, _edge(context, &program[0], function[0], arguments, count, false, found[1][0].with, name));
        }
        for (uint32_t set = 0; set < 2; set++)
        {
            bytecode::destroy(&program[set]);
            destroy(&built[set]);
        }
    }

    uint64_t _probes(uint64_t count)
    {
        return charges::steps_of(count, charges::STEPS_PER_1024_PROBE);
    }
}

void a_struct_keys_bytes_are_its_parts(test::context_t *context)
{
    // map_key_bytes (R28) of a key of an int and a string: 8 bytes the int, as every scalar part, and the string's
    // length. A present key looked up is hashed once and compared once, two keys' bytes, so the lookup counts
    // 3 x (8 + L) bytes into the operation, lent by `_map_entry_of` and `_map_find`, and settled at the byte's rate:
    // by hand, at L = 5000 against L = 0, floor(15024 x 59 / 1024) - floor(24 x 59 / 1024) = 865 - 1 steps. Its loop
    // gives the run's VM steps enough for an edge.
    const char *const TEXT = "import strings\n\nnamed :: struct { id int, name string }\n\n"
                             "work :: function(on bool, length int) int {\n    total := 0\n    for index in 0 ..< 2 {\n        total += index\n    }\n    held := [named: int]{}\n    held[named{ .id = 7, .name = strings.repeat(\"x\", length) }] = 1\n"
                             "    probe := named{ .id = 7, .name = strings.repeat(\"x\", length) }\n    if on {\n        return (held[probe] ?? 0) + total\n    }\n    return total\n}\n\n"
                             "main :: function() int {\n    return work(false, 0)\n}\n";
    const uint64_t LONG[2] = {0, 5000};
    const uint64_t EMPTY[2] = {0, 0};
    uint64_t expected = charges::steps_of(3 * (8 + 5000), charges::STEPS_PER_1024_BYTE) - charges::steps_of(3 * 8, charges::STEPS_PER_1024_BYTE);
    PYCO_SCRIPT_CHECK(context, expected == 864);
    _counted(context, TEXT, LONG, EMPTY, 2, expected, "a struct key of an int and 5,000 bytes looked up");
}

void a_lookup_among_keys_of_one_place_is_charged_its_probes(test::context_t *context)
{
    // `_map_find` by collided keys (R28): 64 keys of one place, the 63rd looked up 63 slots past its home, the first at
    // it; the keys' bytes, 8 hashed and 16 compared, alike. By hand: floor(63 x 1411 / 1024) = 86 steps.
    const char *const SIGNATURE = "work :: function(on bool, at int) int";
    const char *const BODY = "    held := [int64: int]{}\n    for index in 0 ..< keys.length() {\n        held[keys[index]] = index\n    }\n    if on {\n        return held[keys[at]] ?? 0\n    }\n    return 0\n}\n\n"
                             "main :: function() int {\n    return work(false, 0)\n}\n";
    static char text[65536];
    PYCO_SCRIPT_REQUIRE(context, _keyed(text, sizeof text, 64, true, SIGNATURE, BODY));
    const uint64_t LAST[2] = {0, 63};
    const uint64_t FIRST[2] = {0, 0};
    PYCO_SCRIPT_CHECK(context, _probes(63) == 86);
    _counted(context, text, LAST, FIRST, 2, _probes(63), "the 63rd of 64 keys of one place looked up");
}

void a_walk_past_dead_entries_is_charged_them(test::context_t *context)
{
    // `_map_next` by dead entries (R28, AQ499): 1,024 keys apart, half removed, the first live entry read by a loop
    // that breaks. Removing the first half leaves 512 dead entries before it; removing the last half, none. Dead as
    // many as live, so no compaction; keys apart, so no probe either way. By hand: floor(512 x 612 / 1024) = 306.
    const char *const SIGNATURE = "work :: function(on bool, offset int) int";
    const char *const BODY = "    held := [int64: int]{}\n    for index in 0 ..< keys.length() {\n        held[keys[index]] = index\n    }\n    for index in 0 ..< 512 {\n        _ = held.remove(keys[index + offset])\n    }\n"
                             "    total := 0\n    if on {\n        for key, value in held {\n            total += value\n            break\n        }\n    }\n    return total\n}\n\n"
                             "main :: function() int {\n    return work(false, 0)\n}\n";
    static char text[65536];
    PYCO_SCRIPT_REQUIRE(context, _keyed(text, sizeof text, 1024, false, SIGNATURE, BODY));
    built_program_t built = {};
    bytecode::verified_program_t program = {};
    PYCO_SCRIPT_REQUIRE(context, generate_text(context, text, false, false, &built, &program));
    PYCO_SCRIPT_CHECK(context, _hashes_hold(&program, 1024, false));
    bytecode::destroy(&program);
    destroy(&built);
    const uint64_t FIRST_HALF[2] = {0, 0};
    const uint64_t LAST_HALF[2] = {0, 512};
    uint64_t expected = charges::steps_of(512, charges::STEPS_PER_1024_DEAD_ENTRY);
    PYCO_SCRIPT_CHECK(context, expected == 306);
    _counted(context, text, FIRST_HALF, LAST_HALF, 2, expected, "a walk's first entry after 512 dead");
}

void a_compactions_placements_are_charged_their_probes(test::context_t *context)
{
    // `_compact_map` (R28): 16 keys, the first 8 removed, then the 9th, which puts the map past R2's bound (9 dead,
    // 7 live): it compacts, its 7 live entries placed again in order. Of one place, the removal finds its key 8 slots
    // past its home twice, by its lookup and again once the map is its own, and the placements probe 0 + 1 + ... + 6
    // = 21 slots; apart, none. The bytes, a compaction's included, are the same for both. By hand:
    // floor(37 x 1411 / 1024) = 50 steps. With 7 removed first, the 8th's removal compacts nothing (8 dead, 8 live),
    // and only its 2 x 7 probes differ: floor(14 x 1411 / 1024) = 19.
    const char *const SIGNATURE = "work :: function(on bool, removed int) int";
    const char *const BODY = "    held := [int64: int]{}\n    for index in 0 ..< keys.length() {\n        held[keys[index]] = index\n    }\n    for index in 0 ..< removed {\n        _ = held.remove(keys[index])\n    }\n"
                             "    if on {\n        _ = held.remove(keys[removed])\n    }\n    return held.length()\n}\n\n"
                             "main :: function() int {\n    return work(false, 0)\n}\n";
    const uint64_t COMPACTING[2] = {0, 8};
    const uint64_t KEPT[2] = {0, 7};
    PYCO_SCRIPT_CHECK(context, _probes(2 * 8 + 21) == 50 && _probes(2 * 7) == 19);
    _placed(context, 16, SIGNATURE, BODY, COMPACTING, 2, _probes(2 * 8 + 21), "the removal that compacts 16 keys of one place");
    _placed(context, 16, SIGNATURE, BODY, KEPT, 2, _probes(2 * 7), "the removal before it");
}

void a_growths_placements_are_charged_their_probes(test::context_t *context)
{
    // `_own_map`'s placements (R28): a map's first block holds 4 entries; the 5th key's insert grows it to 8, its 4
    // entries placed again from the old index. Of one place: the insert's lookup passes 4 slots, the growth's
    // placements 0 + 1 + 2 + 3 = 6, and its own placement 4, 14 probes; apart, none. By hand: floor(14 x 1411 / 1024)
    // = 19 steps. The 6th key's insert grows nothing: 5 and 5 probes, floor(10 x 1411 / 1024) = 13.
    const char *const SIGNATURE = "work :: function(on bool, inserted int) int";
    const char *const BODY = "    held := [int64: int]{}\n    for index in 0 ..< inserted {\n        held[keys[index]] = index\n    }\n    if on {\n        held[keys[inserted]] = inserted\n    }\n    return held.length()\n}\n\n"
                             "main :: function() int {\n    return work(false, 0)\n}\n";
    const uint64_t GROWING[2] = {0, 4};
    const uint64_t ROOMY[2] = {0, 5};
    PYCO_SCRIPT_CHECK(context, _probes(14) == 19 && _probes(10) == 13);
    _placed(context, 8, SIGNATURE, BODY, GROWING, 2, _probes(14), "the insert that grows a map of 4 keys of one place");
    _placed(context, 8, SIGNATURE, BODY, ROOMY, 2, _probes(10), "the insert after it");
}

namespace
{
    using bytecode::instruction_t;
    using bytecode::opcode_t;
    using bytecode::type_t;

    // A fixed array of 4,096 bytes, record 0, in one memory slot: `on` zeroes it and reverses it into itself, `off`
    // zeroes it alone; each takes a step first, so the run's VM has an edge to show, and returns 0.
    constexpr uint32_t IN_PLACE_LENGTH = 4096;
    const uint32_t IN_PLACE_ELEMENT[] = {static_cast<uint32_t>(type_t::uint8)};
    const hand_record_t IN_PLACE_RECORDS[] = {{{IN_PLACE_ELEMENT, 1}, bytecode::record_kind_t::fixed, IN_PLACE_LENGTH}};
    const type_t IN_PLACE_RESULTS[] = {type_t::int32};
    const bytecode::slot_t IN_PLACE_SLOTS[] = {{bytecode::slot_kind_t::memory, 0, 0}};
    const instruction_t IN_PLACE_ON[] = {
        {.opcode = opcode_t::step, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::address_of, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::zero, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0u << 8},
        {.opcode = opcode_t::fixed_reversed, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0u << 8},
        {.opcode = opcode_t::load_immediate, .a = 1, .b = static_cast<uint8_t>(type_t::int32), .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::return_values, .a = 1, .b = 1, .c = 0, .d = 0, .word = 0},
    };
    const instruction_t IN_PLACE_OFF[] = {
        {.opcode = opcode_t::step, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::address_of, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::zero, .a = 0, .b = 0, .c = 0, .d = 0, .word = 0u << 8},
        {.opcode = opcode_t::load_immediate, .a = 1, .b = static_cast<uint8_t>(type_t::int32), .c = 0, .d = 0, .word = 0},
        {.opcode = opcode_t::return_values, .a = 1, .b = 1, .c = 0, .d = 0, .word = 0},
    };
    const hand_memory_t IN_PLACE_MEMORY = {{IN_PLACE_RECORDS, 1}, {}, {}, {}, {}, {}};
    const hand_function_t IN_PLACE_FUNCTIONS[2] = {
        {.name = "on", .parameters = {}, .results = {IN_PLACE_RESULTS, 1}, .write_back_count = 0, .frame_size = 2, .constants = {}, .table = {}, .table_low = 0, .table_default = 0,
         .code = {IN_PLACE_ON, PYCO_SCRIPT_COUNT_OF(IN_PLACE_ON)}, .name_range = {}, .modes = {}, .slots = {IN_PLACE_SLOTS, 1}, .memory_size = IN_PLACE_LENGTH, .counted_first = 0, .counted_count = 0},
        {.name = "off", .parameters = {}, .results = {IN_PLACE_RESULTS, 1}, .write_back_count = 0, .frame_size = 2, .constants = {}, .table = {}, .table_low = 0, .table_default = 0,
         .code = {IN_PLACE_OFF, PYCO_SCRIPT_COUNT_OF(IN_PLACE_OFF)}, .name_range = {}, .modes = {}, .slots = {IN_PLACE_SLOTS, 1}, .memory_size = IN_PLACE_LENGTH, .counted_first = 0, .counted_count = 0},
    };
}

void a_reversal_in_place_is_charged_its_swapped_bytes(test::context_t *context)
{
    // The fixed reversal in place (R28, the auditor's ruling of 04-3): no source reaches it, since codegen reverses
    // into a temporary and copies back, so a hand-built program does, `fixed_reversed` with its place the source's.
    // Half its elements are exchanged with the other half a byte at a time, `swap`'s work, charged at the swapped
    // byte's rate: by hand, 2,048 x 1 bytes, floor(2048 x 23 / 1024) = 46 steps over `off`, which zeroes the same
    // array, and eight more, the reversal's own instruction and its fixed charge of 7 (R30), 54; on the run's VM,
    // none. At its own steps `on` returns and at one fewer traps by the budget, on both.
    bytecode::verified_program_t program = {};
    PYCO_SCRIPT_REQUIRE(context, verify_hand(context->allocator, IN_PLACE_FUNCTIONS, 2, false, &program, &IN_PLACE_MEMORY));
    uint64_t expected = charges::steps_of(uint64_t{IN_PLACE_LENGTH / 2} * 1, charges::STEPS_PER_1024_SWAPPED_BYTE);
    expected += 1 + charges::fixed_row(opcode_t::fixed_reversed);
    PYCO_SCRIPT_CHECK(context, expected == 54);
    _ran_t ran[2][2] = {};
    for (uint32_t object = 0; object < 2; object++)
    {
        for (uint32_t function = 0; function < 2; function++)
        {
            ran[object][function] = _run(context, &program, function, nullptr, 0, object == 0, 0);
            PYCO_SCRIPT_CHECK(context, ran[object][function].returned);
        }
    }
    uint64_t charged = ran[0][0].steps - ran[0][1].steps;
    printf("pyco-script-vm-tests: a fixed array of 4,096 bytes reversed in place: the compile-time VM %llu steps over its zeroing alone, by hand %llu; the run's VM %llu and %llu\n", static_cast<unsigned long long>(charged),
           static_cast<unsigned long long>(expected), static_cast<unsigned long long>(ran[1][0].steps), static_cast<unsigned long long>(ran[1][1].steps));
    PYCO_SCRIPT_CHECK(context, ran[0][0].steps >= ran[0][1].steps && charged == expected && ran[1][0].steps == ran[1][1].steps);
    for (uint32_t object = 0; object < 2; object++)
    {
        uint64_t steps = ran[object][0].steps;
        bool edged = steps >= 2;
        if (edged)
        {
            _ran_t at = _run(context, &program, 0, nullptr, 0, object == 0, steps);
            _ran_t under = _run(context, &program, 0, nullptr, 0, object == 0, steps - 1);
            edged = at.returned && !under.returned && under.trap == bytecode::trap_t::budget_exhausted;
        }
        if (!edged)
        {
            printf("a fixed array reversed in place, the %s VM: no edge at %llu steps\n", object == 0 ? "compile-time" : "run's", static_cast<unsigned long long>(steps));
        }
        PYCO_SCRIPT_CHECK(context, edged);
    }
    bytecode::destroy(&program);
}

namespace
{
    // `x / y` of two int32 parameters, returned: with y zero, the division's own trap.
    const type_t DIVIDING_PARAMETERS[] = {type_t::int32, type_t::int32};
    const type_t DIVIDING_RESULTS[] = {type_t::int32};
    const instruction_t DIVIDING[] = {
        {.opcode = opcode_t::divide_int32, .a = 2, .b = 0, .c = 1, .d = 0, .word = 0},
        {.opcode = opcode_t::return_values, .a = 2, .b = 1, .c = 0, .d = 0, .word = 0},
    };
    const hand_function_t DIVIDING_FUNCTIONS[1] = {
        {.name = "divide", .parameters = {DIVIDING_PARAMETERS, 2}, .results = {DIVIDING_RESULTS, 1}, .write_back_count = 0, .frame_size = 3, .constants = {}, .table = {}, .table_low = 0, .table_default = 0,
         .code = {DIVIDING, PYCO_SCRIPT_COUNT_OF(DIVIDING)}, .name_range = {}},
    };
}

void a_rows_step_is_spent_before_its_own_trap(test::context_t *context)
{
    // R30's order (18, the auditor's condition): at compile time an instruction's step, its fixed charge with it, is
    // spent at its dispatch, before its own work, so a division by zero reached with the budget spent ends by the
    // budget, and reached within it by its own trap. Counted whole: the entry's step and the division's, then its trap.
    bytecode::verified_program_t program = {};
    PYCO_SCRIPT_REQUIRE(context, verify_hand(context->allocator, DIVIDING_FUNCTIONS, 1, false, &program));
    const uint64_t arguments[2] = {5, 0};
    _ran_t whole = _run(context, &program, 0, arguments, 2, true, 0);
    uint64_t steps = whole.steps;
    _ran_t at = _run(context, &program, 0, arguments, 2, true, steps);
    _ran_t under = _run(context, &program, 0, arguments, 2, true, steps - 1);
    core::string_view_t at_name = bytecode::trap_name(at.trap);
    core::string_view_t under_name = bytecode::trap_name(under.trap);
    printf("pyco-script-vm-tests: a division by zero, %llu steps: at them %.*s, at one fewer %.*s\n", static_cast<unsigned long long>(steps), static_cast<int>(at_name.length), at_name.data,
           static_cast<int>(under_name.length), under_name.data);
    PYCO_SCRIPT_CHECK(context, whole.made && !whole.returned && whole.trap == bytecode::trap_t::division_by_zero && steps == 2);
    PYCO_SCRIPT_CHECK(context, !at.returned && at.trap == bytecode::trap_t::division_by_zero);
    PYCO_SCRIPT_CHECK(context, !under.returned && under.trap == bytecode::trap_t::budget_exhausted);
    bytecode::destroy(&program);
}

void a_block_made_is_charged_at_the_next_row(test::context_t *context)
{
    // R30's block made: the blocks a row allocates are charged at the next row's dispatch, as one operation's units,
    // floor(1 x 69901 / 1024) = 68 for one. So the row after a join spends 1 + 68 steps at its dispatch: 69 budgets
    // in a row, from the run's own steps down, end by the budget at that row, and the join's own dispatch one budget
    // past them. On the compile-time VM, over enough budgets to hold that run and the join before it.
    constexpr uint32_t BUDGETS = 128;
    const char *text = "import strings\n\nwork :: function(on int) int {\n    text := strings.repeat(\"x\", 2 + on)\n    word := strings.repeat(\"y\", 2)\n"
                       "    made := text + word\n    return made.length() + on\n}\n\nmain :: function() int {\n    return work(0)\n}\n";
    built_program_t built = {};
    bytecode::verified_program_t program = {};
    PYCO_SCRIPT_REQUIRE(context, generate_text(context, text, false, false, &built, &program));
    uint32_t function = function_named(&program, "work");
    PYCO_SCRIPT_REQUIRE(context, function != UINT32_MAX);
    const uint64_t arguments[1] = {0};
    _ran_t whole = _run(context, &program, function, arguments, 1, true, 0);
    PYCO_SCRIPT_REQUIRE(context, whole.returned && whole.steps > BUDGETS);
    uint64_t block = charges::steps_of(1, charges::STEPS_PER_1024_BLOCK_MADE);
    PYCO_SCRIPT_CHECK(context, block == 68);
    // Each budget's trapping row, from the run's steps less one down: the rows' dispatches from the last back.
    uint32_t offsets[BUDGETS] = {};
    for (uint32_t less = 1; less <= BUDGETS; less++)
    {
        _ran_t under = _run(context, &program, function, arguments, 1, true, whole.steps - less);
        PYCO_SCRIPT_CHECK(context, !under.returned && under.trap == bytecode::trap_t::budget_exhausted);
        offsets[less - 1] = under.offset;
    }
    // The join's row: the one whose run of budgets comes right after the run of 69.
    uint32_t longest = 0;
    uint32_t at = 0;
    for (uint32_t first = 0; first < BUDGETS;)
    {
        uint32_t last = first;
        while (last + 1 < BUDGETS && offsets[last + 1] == offsets[first])
        {
            last++;
        }
        if (last - first + 1 > longest && last + 1 < BUDGETS)
        {
            longest = last - first + 1;
            at = last + 1;
        }
        first = last + 1;
    }
    bytecode::function_t code = bytecode::function(bytecode::program(&program), function);
    bytecode::instruction_t row = {};
    uint32_t words = 0;
    bool joined = at < BUDGETS && bytecode::decode(code.code.data, code.code.count, offsets[at], &row, &words) && row.opcode == bytecode::opcode_t::string_join;
    printf("pyco-script-vm-tests: a join's block: %llu steps; the longest run of budgets ending at one row %u (1 + %llu), the row before it %s\n", static_cast<unsigned long long>(whole.steps), longest,
           static_cast<unsigned long long>(block), joined ? "the join" : "NOT THE JOIN");
    PYCO_SCRIPT_CHECK(context, longest == 1 + block && joined);
    bytecode::destroy(&program);
    destroy(&built);
}

void a_rows_own_trap_stands_over_its_blocks_made(test::context_t *context)
{
    // A row that makes blocks and then traps by its own rule ends by that trap: the blocks it made are not settled
    // (R30), so at the budget of its own steps it still ends by it, never by the budget. A split of 64 pieces under a
    // count that holds its array and some pieces runs out of memory part way, its array and the pieces before made.
    const char *text = "import strings\n\nwork :: function(on int) int {\n    text := strings.repeat(\"x,\", 64 + on)\n    parts := text.split(\",\")\n"
                       "    return parts.length()\n}\n\nmain :: function() int {\n    return work(0)\n}\n";
    built_program_t built = {};
    bytecode::verified_program_t program = {};
    PYCO_SCRIPT_REQUIRE(context, generate_text(context, text, false, false, &built, &program));
    uint32_t function = function_named(&program, "work");
    PYCO_SCRIPT_REQUIRE(context, function != UINT32_MAX);
    const uint64_t arguments[1] = {0};
    // The least limit at which the split runs out of memory with at least two of its blocks made.
    constexpr uint64_t BLOCKS = 2 * charges::STEPS_PER_1024_BLOCK_MADE;
    _ran_t out = {};
    uint64_t limit = 0;
    for (; limit < 4096 && !(out.trap == bytecode::trap_t::out_of_memory && out.pending >= BLOCKS); limit++)
    {
        out = _run_limited(context, &program, function, arguments, 1, true, 0, limit);
    }
    PYCO_SCRIPT_REQUIRE(context, out.trap == bytecode::trap_t::out_of_memory && out.pending >= BLOCKS);
    _ran_t at = _run_limited(context, &program, function, arguments, 1, true, out.steps, limit - 1);
    core::string_view_t name = bytecode::trap_name(at.trap);
    printf("pyco-script-vm-tests: a split out of memory at a count of %llu: %llu steps, %llu blocks made and not settled; at its own steps %.*s\n", static_cast<unsigned long long>(limit - 1),
           static_cast<unsigned long long>(out.steps), static_cast<unsigned long long>(out.pending / charges::STEPS_PER_1024_BLOCK_MADE), static_cast<int>(name.length), name.data);
    PYCO_SCRIPT_CHECK(context, !at.returned && at.trap == bytecode::trap_t::out_of_memory && at.steps == out.steps && at.pending == out.pending);
    bytecode::destroy(&program);
    destroy(&built);
}
