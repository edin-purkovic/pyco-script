// tests/vm/charge_tests.cpp - the charging VM's charges counted by hand (plans/006-abstraction 04 R24 to R28):
// each routine that lends its count to its caller reaching the budget through that count alone, a key's bytes by its
// parts, and the limit's edge on both objects of vm.cpp.
//
// A case runs `work(on, ...)` twice on each VM, once doing its operation and once not, so everything else cancels:
// E = S(on) - S(off), S a run's steps with no budget. Two arguments (or two programs) whose operation differs only in
// the lent count then differ in E by exactly that count's steps, counted here by hand from the rates
// (bytecode/charges.h), or by a step more or fewer where the rows owe them; on the run's VM, which charges nothing,
// they do not differ. At its own steps a run returns, and at one fewer it traps `budget_exhausted`, on both objects.
//
// The keys are int64s chosen through the inverse of the VM's integer key hash (`core::mix64`, seed 0), each held here
// to `bytecode::map_hash`: keys of one place share the hash's high 32 bits, so they share a home slot at every size
// and the i-th of them is i slots past it; keys apart have distinct top bits, so each has its own home at every size
// their map reaches. A program of the one and of the other runs the same instructions, and differs in probes alone.

#include "cases.h"

#include "differential/each_row.h"

#include <pyco-script/src/vm/vm_charging.h>

#include <stdio.h>
#include <string.h>

using namespace pyco_script;
using bytecode::CHARGES;
using bytecode::steps_of;
namespace charges = pyco_script::vm::charging;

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
        uint64_t pending; // what the charging VM's last rows owe, not settled at the run's end (R30, AQ517)
    };

    // `function` of `program` run once on the charging VM or the run's, with `budget`: 0 none, every step counted.
    // On the charging VM the count is of work, its budget with it, and its memory's limit is `limit` (R6).
    _ran_t _run_limited(test::context_t *context, const bytecode::verified_program_t *program, uint32_t function, const uint64_t *arguments, uint32_t count, bool compile_time, uint64_t budget, uint64_t limit)
    {
        vm::options_t options = {.allocator = context->allocator, .recursion_limit = 1024, .step_budget = compile_time ? 0 : budget, .register_capacity = 4096, .relocate_at_every_call = false, .map_seed = 0, .memory_chunk_size = uint64_t{1} << 16, .first_chunk = true};
        vm::context_t machine = {};
        vm::counter_t counter = vm::run_counter(limit, budget == 0 ? UINT64_MAX : budget);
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
        ran.steps = compile_time ? counter.work : machine.steps;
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

    // One program's case: its E at `first` arguments less its E at `second`, on the charging VM, is `expected`;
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
        printf("pyco-script-vm-tests: %s: the charging VM %llu steps apart, by hand %llu; the run's VM %llu and %llu\n", name, static_cast<unsigned long long>(charged), static_cast<unsigned long long>(expected),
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

    // Two programs' E apart at `given`, on the charging VM, is `expected`, on the run's 0; and the edge holds for
    // the first, on both. A step more or fewer is `expected` too: what rows owe is one sum with all owed since the
    // count was last held to its budget, rounded down once (07/06), so the same units may make a step more in one
    // program than in the other. The least unit owed, a visit, is 10.
    void _apart(test::context_t *context, const bytecode::verified_program_t program[2], const uint32_t function[2], const uint64_t *given, uint32_t count, uint64_t expected, const char *name)
    {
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
        bool counted = ran && found[0][0].operation >= found[0][1].operation && charged + 1 >= expected && charged <= expected + 1 && found[1][0].operation == found[1][1].operation;
        printf("pyco-script-vm-tests: %s: the charging VM %llu steps apart, by hand %llu; the run's VM %llu and %llu\n", name, static_cast<unsigned long long>(charged), static_cast<unsigned long long>(expected),
               static_cast<unsigned long long>(found[1][0].operation), static_cast<unsigned long long>(found[1][1].operation));
        PYCO_SCRIPT_CHECK(context, counted);
        if (ran)
        {
            memcpy(arguments, given, count * sizeof(uint64_t));
            PYCO_SCRIPT_CHECK(context, _edge(context, &program[0], function[0], arguments, count, true, found[0][0].with, name));
            PYCO_SCRIPT_CHECK(context, _edge(context, &program[0], function[0], arguments, count, false, found[1][0].with, name));
        }
    }

    // Two programs' case, the operation on what the first counts and on what the second doesn't, `on` its one argument.
    void _programs_apart(test::context_t *context, const char *const texts[2], uint32_t count, uint64_t expected, const char *name)
    {
        built_program_t built[2] = {};
        bytecode::verified_program_t program[2] = {};
        uint32_t function[2] = {};
        for (uint32_t set = 0; set < 2; set++)
        {
            PYCO_SCRIPT_REQUIRE(context, generate_text(context, texts[set], false, false, &built[set], &program[set]));
            function[set] = function_named(&program[set], "work");
            PYCO_SCRIPT_REQUIRE(context, function[set] != UINT32_MAX);
        }
        const uint64_t ON[1] = {0};
        _apart(context, program, function, ON, count, expected, name);
        for (uint32_t set = 0; set < 2; set++)
        {
            bytecode::destroy(&program[set]);
            destroy(&built[set]);
        }
    }

    // Two programs' case, keys of one place against keys apart: their E apart at `arguments`, on the charging VM,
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
        _apart(context, program, function, given, count, expected, name);
        for (uint32_t set = 0; set < 2; set++)
        {
            bytecode::destroy(&program[set]);
            destroy(&built[set]);
        }
    }

    // A value that is one counted value: its program's declarations and its literal, and the plain struct of its size.
    struct _lone_value_t
    {
        const char *name;
        const char *declared;
        const char *made;
        uint32_t plain;
    };

    // An operation that copies elements, its body before their type's name and after it, and its steps past the same on
    // elements that count nothing; `held` where each is a struct that holds a string, not a string.
    struct _copy_form_t
    {
        bool held;
        const char *name;
        const char *before;
        const char *after;
        uint64_t expected;
    };

    // The run's allocator behind a wrapper that holds what it gives to a run's count (AQ664): each block given is held,
    // a grown one beside the one it was, against twice what the count says by then.
    struct _held_t
    {
        const allocator_t *inner;
        const vm::counter_t *counter;
        uint64_t bytes;
        uint64_t blocks;
        uint64_t past;       // the blocks given past twice the count
        double most;         // the most held a byte counted,
        uint64_t most_bytes; // and the bytes and the count then
        uint64_t most_count;
        uint64_t most_counted; // the most counted as a block was given
    };

    void _hold(_held_t *held, uint64_t bytes)
    {
        uint64_t counted = held->counter->used;
        double ratio = counted == 0 ? 1e9 : static_cast<double>(bytes) / static_cast<double>(counted);
        held->blocks++;
        held->past += bytes > 2 * counted ? 1 : 0;
        held->most_counted = counted > held->most_counted ? counted : held->most_counted;
        if (ratio > held->most)
        {
            held->most = ratio;
            held->most_bytes = bytes;
            held->most_count = counted;
        }
    }

    void *_held_allocate(void *user_data, size_t size, size_t alignment)
    {
        auto *held = static_cast<_held_t *>(user_data);
        void *block = core::allocate(held->inner, size, alignment);
        held->bytes += block != nullptr ? size : 0;
        _hold(held, held->bytes);
        return block;
    }

    void *_held_reallocate(void *user_data, void *pointer, size_t old_size, size_t new_size, size_t alignment)
    {
        auto *held = static_cast<_held_t *>(user_data);
        _hold(held, held->bytes + new_size); // the two beside each other while one is copied
        void *block = core::reallocate(held->inner, pointer, old_size, new_size, alignment);
        held->bytes = block != nullptr ? held->bytes - old_size + new_size : held->bytes;
        return block;
    }

    void _held_free(void *user_data, void *pointer, size_t size, size_t alignment)
    {
        auto *held = static_cast<_held_t *>(user_data);
        core::free(held->inner, pointer, size, alignment);
        held->bytes -= size;
    }

    // A program that makes many of one kind of value, `work(count)`.
    struct _kept_kind_t
    {
        const char *name;
        const char *declared;
        const char *body;
    };

    uint64_t _probes(uint64_t count)
    {
        return steps_of(count, CHARGES.probe);
    }
}

void a_struct_keys_bytes_are_its_parts(test::context_t *context)
{
    // map_key_bytes (R28) of a key of an int and a string: 8 bytes the int, as every scalar part, and the string's
    // length. A present key looked up is hashed once and compared once, two keys' bytes, so the lookup counts
    // 3 x (8 + L) bytes into the operation, lent by `_map_entry_of` and `_map_find`, beside the 8 of the value it
    // copies out (`_charge_map_part`), one count settled at the byte's rate: by hand, at L = 5000 against L = 0,
    // floor(15032 x 86 / 1024) - floor(32 x 86 / 1024) = 1262 - 2 steps. Its loop gives the run's VM steps enough for
    // an edge.
    const char *const TEXT = "import strings\n\nnamed :: struct { id int, name string }\n\n"
                             "work :: function(on bool, length int) int {\n    total := 0\n    for index in 0 ..< 2 {\n        total += index\n    }\n    held := [named: int]{}\n    held[named{ .id = 7, .name = strings.repeat(\"x\", length) }] = 1\n"
                             "    probe := named{ .id = 7, .name = strings.repeat(\"x\", length) }\n    if on {\n        return (held[probe] ?? 0) + total\n    }\n    return total\n}\n\n"
                             "main :: function() int {\n    return work(false, 0)\n}\n";
    const uint64_t LONG[2] = {0, 5000};
    const uint64_t EMPTY[2] = {0, 0};
    uint64_t expected = steps_of(8 + 3 * (8 + 5000), CHARGES.byte) - steps_of(8 + 3 * 8, CHARGES.byte);
    PYCO_SCRIPT_CHECK(context, expected == 1260);
    _counted(context, TEXT, LONG, EMPTY, 2, expected, "a struct key of an int and 5,000 bytes looked up");
}

void a_lone_counted_value_owes_its_count(test::context_t *context)
{
    // A record that is itself one counted value is counted where it stands, with no walk, and owes a visit for each
    // count (AQ660), an empty one's too. One written over another retains the new and releases the old: 2 visits, by
    // hand floor(2 x 10711 / 1024) = 20 steps more than the same row pays for a struct of its size that counts nothing.
    // The program's loop gives the run's VM steps enough for an edge.
    const char *const SHAPES = "sized :: interface {\n    size :: function() int,\n}\n\nbox :: struct { side int }\n\nbox.size :: function() int {\n    return this.side\n}\n\n";
    const char *const PLAIN[2] = {"plain :: struct { a int, b int }\n\n", "plain :: struct { a int, b int, c int, d int }\n\n"};
    const char *const PLAIN_MADE[2] = {"plain { .a = 7, .b = 8 }", "plain { .a = 7, .b = 8, .c = 9, .d = 10 }"};
    const _lone_value_t VALUES[5] = {
        {"a string written over a string", "import strings\n\n", "strings.repeat(\"x\", 3)", 0},
        {"an empty string written over one", "import strings\n\n", "strings.repeat(\"x\", 0)", 0},
        {"a list written over a list", "", "[1, 2]", 0},
        {"a map written over a map", "", "[int: int]{}", 0},
        {"an interface value written over one", SHAPES, "sized(box { .side = 3 })", 1},
    };
    uint64_t expected = steps_of(2, CHARGES.counted_visit);
    PYCO_SCRIPT_CHECK(context, expected == 20);
    for (const _lone_value_t &value : VALUES)
    {
        static char text[2][4096];
        for (uint32_t which = 0; which < 2; which++)
        {
            int written = snprintf(text[which], sizeof text[which],
                                   "%swork :: function(on bool) int {\n    total := 0\n    for index in 0 ..< 2 {\n        total += index\n    }\n    held := %s\n    made := %s\n"
                                   "    if on {\n        made = held\n    }\n    kept := made\n    made = held\n    held = kept\n    return total\n}\n\nmain :: function() int {\n    return work(false)\n}\n",
                                   which == 0 ? value.declared : PLAIN[value.plain], which == 0 ? value.made : PLAIN_MADE[value.plain], which == 0 ? value.made : PLAIN_MADE[value.plain]);
            PYCO_SCRIPT_REQUIRE(context, written > 0 && static_cast<size_t>(written) < sizeof text[which]);
        }
        const char *const TEXTS[2] = {text[0], text[1]};
        _programs_apart(context, TEXTS, 1, expected, value.name);
    }
}

void elements_charged_by_their_number_owe_no_count(test::context_t *context)
{
    // A copy of strings is charged an element for each before it retains them, so the counts it makes owe nothing more
    // (AQ660). The same operation on structs of a string's size, which count nothing: three strings are by hand
    // floor(3 x 9326 / 1024) = 27 steps more. A fixed array's place is released before it is written, a walk of a turn
    // for each element and one that ends it, floor(4 x 10711 / 1024) = 41. `keys` and `values` are charged an element
    // whatever they hold, so none. A map of three entries made its own is read against one of one entry, a write of the
    // same key each: 27 - 9 = 18 steps. A string's 16 bytes are what the struct's two ints count as a key. A struct of
    // an int and a string is walked, a turn for each field and one that ends the walk, which its element's charge does
    // not cover: nine turns, owed together with the copy's block, floor((84254 + 9 x 10711) / 1024) - 82 = 94 more.
    const uint64_t THREE = steps_of(3, CHARGES.element);
    const uint64_t TWO_MORE = THREE - steps_of(1, CHARGES.element);
    const uint64_t WALKED = steps_of(4, CHARGES.counted_visit);
    const uint64_t HELD = (uint64_t{CHARGES.block_made} + 9 * CHARGES.counted_visit) / 1024 - CHARGES.block_made / 1024;
    PYCO_SCRIPT_CHECK(context, THREE == 27 && TWO_MORE == 18 && WALKED == 41 && HELD == 94);
    const _copy_form_t FORMS[9] = {
        {false, "a list of strings made its own", "    names := []", "{}\n    for at in 0 ..< 3 {\n        names.push(made(at))\n    }\n    if on {\n        changed := names\n        changed.swap(0, 1)\n        return changed.length() + names.length()\n    }\n", THREE},
        {false, "a slice of a fixed array's strings", "    names := [3]", "{}\n    for at in 0 ..< 3 {\n        names[at] = made(at)\n    }\n    if on {\n        return names[0 ..< 3].length() + 3\n    }\n", THREE},
        {false, "a list of strings reversed", "    names := []", "{}\n    for at in 0 ..< 3 {\n        names.push(made(at))\n    }\n    if on {\n        return names.reversed().length() + names.length()\n    }\n", THREE},
        {false, "a fixed array of strings reversed", "    names := [3]", "{}\n    for at in 0 ..< 3 {\n        names[at] = made(at)\n    }\n    if on {\n        back := names.reversed()\n        return back.length() + 3\n    }\n", THREE + WALKED},
        {false, "a map's string keys", "    names := [", ": int]{}\n    for at in 0 ..< 3 {\n        names[made(at)] = at\n    }\n    if on {\n        return names.keys().length() + names.length()\n    }\n", 0},
        {false, "a map's string values", "    names := [int: ", "]{}\n    for at in 0 ..< 3 {\n        names[at] = made(at)\n    }\n    if on {\n        return names.values().length() + names.length()\n    }\n", 0},
        {false, "a map of string keys made its own",
         "    many := [", ": int]{}\n    one := many\n    one[made(0)] = 0\n    for at in 0 ..< 3 {\n        many[made(at)] = at\n    }\n    changed := if on then many else one\n    changed[made(0)] = 5\n    if changed.length() + many.length() + one.length() == 7 {\n        return 6\n    }\n", TWO_MORE},
        {false, "a map of string values made its own",
         "    many := [int: ", "]{}\n    one := many\n    one[0] = made(0)\n    for at in 0 ..< 3 {\n        many[at] = made(at)\n    }\n    changed := if on then many else one\n    changed[0] = made(0)\n    if changed.length() + many.length() + one.length() == 7 {\n        return 6\n    }\n", TWO_MORE},
        {true, "a list of structs of a string made its own", "    names := []",
         "{}\n    for at in 0 ..< 3 {\n        names.push(made(at))\n    }\n    if on {\n        changed := names\n        changed.swap(0, 1)\n        return changed.length() + names.length()\n    }\n", THREE + HELD},
    };
    const char *const MADE[2][2] = {{"import strings\n\nmade :: function(at int) string {\n    return strings.repeat(\"x\", at + 16)\n}\n\n",
                                     "plain :: struct { a int, b int }\n\nmade :: function(at int) plain {\n    return plain { .a = at, .b = 8 }\n}\n\n"},
                                    {"import strings\n\nnamed :: struct { id int, name string }\n\nmade :: function(at int) named {\n    return named { .id = at, .name = strings.repeat(\"x\", at + 16) }\n}\n\n",
                                     "wide :: struct { a int, b int, c int, d int }\n\nmade :: function(at int) wide {\n    return wide { .a = at, .b = 8, .c = 9, .d = 10 }\n}\n\n"}};
    const char *const TYPES[2][2] = {{"string", "plain"}, {"named", "wide"}};
    for (const _copy_form_t &form : FORMS)
    {
        static char text[2][4096];
        for (uint32_t which = 0; which < 2; which++)
        {
            int written = snprintf(text[which], sizeof text[which], "%swork :: function(on bool) int {\n%s%s%s    return 6\n}\n\nmain :: function() int {\n    return work(false)\n}\n",
                                   MADE[form.held ? 1 : 0][which], form.before, TYPES[form.held ? 1 : 0][which], form.after);
            PYCO_SCRIPT_REQUIRE(context, written > 0 && static_cast<size_t>(written) < sizeof text[which]);
        }
        const char *const TEXTS[2] = {text[0], text[1]};
        _programs_apart(context, TEXTS, 1, form.expected, form.name);
    }
}

void a_row_over_a_whole_array_is_charged_its_elements(test::context_t *context)
{
    // 09's `sum`, `min`, `max` and `fill` (plans/008-speed 06 V7): each element's bytes, and each element as one moved
    // by itself, 1,024 of them against 512, so no charge leaves a part of a step; a filled array that shares its
    // storage, that storage's bytes besides, since it is made its own first; one filled with a string, two counts an
    // element, the new one's and the old one's. By hand, of 4-byte elements, 512 x (4 x 86 + 814) / 1024 = 579.
    struct row_t
    {
        const char *name;
        const char *element;
        const char *made;
        const char *before; // what `work` does before it asks `on`
        const char *work;
        uint64_t size;    // an element's bytes
        uint64_t numbers; // what an element counts as, of those a whole row adds or compares
        uint64_t copied;  // of its bytes, those a shared array's copy moves
        bool counts;
    };
    const row_t ROWS[] = {
        {"an array of ints summed", "int", "at % 7", "", "total = data.sum()", 4, 1, 0, false},
        {"an array of vectors summed", "vec3", "vec3(1.0, float(at % 7), 2.0)", "", "total = int(data.sum().x) % 7", 12, 1, 0, false},
        {"an array of ivec3s summed", "ivec3", "ivec3(1, at % 7, 2)", "", "total = data.sum().x % 7", 12, 3, 0, false},
        {"the greatest of an array of int64s", "int64", "int64(at)", "", "total = int(data.max() ?? 0)", 8, 1, 0, false},
        {"the least of a span of bytes", "uint8", "uint8(at % 100)", "", "total = least(data)", 1, 1, 0, false},
        {"an array of ints filled", "int", "at", "", "data.fill(5)", 4, 0, 0, false},
        {"a shared array of ints filled", "int", "at", "    kept := data\n", "data.fill(5)\n        total = kept[0]", 4, 0, 4, false},
        {"an array of strings filled", "string", "\"a\"", "", "data.fill(\"b\")", 8, 0, 0, true},
    };
    for (const row_t &row : ROWS)
    {
        static char text[4096];
        const int written = snprintf(text, sizeof text,
                                     "least :: function(&values span[uint8]) int {\n    return int(values.min() ?? 0)\n}\n\nwork :: function(on bool, count int) int {\n    total := 0\n    data := []%s{}\n    data.reserve(count)\n"
                                     "    for at in 0 ..< count {\n        data.push(%s)\n    }\n%s    if on {\n        %s\n    }\n    return total + data.length()\n}\n\n"
                                     "main :: function() int {\n    return work(false, 1) + least([1])\n}\n",
                                     row.element, row.made, row.before, row.work);
        PYCO_SCRIPT_REQUIRE(context, written > 0 && static_cast<size_t>(written) < sizeof text);
        const uint64_t MANY[2] = {0, 1024};
        const uint64_t FEW[2] = {0, 512};
        uint64_t expected = 0;
        for (uint32_t which = 0; which < 2; which++)
        {
            const uint64_t count = which == 0 ? MANY[1] : FEW[1];
            const uint64_t steps = steps_of(count * row.size, CHARGES.byte) + steps_of(count * row.numbers, CHARGES.whole_number) + steps_of(count * row.copied, CHARGES.byte) + (row.counts ? steps_of(2 * count, CHARGES.counted_visit) : 0);
            expected = which == 0 ? steps : expected - steps;
        }
        _counted(context, text, MANY, FEW, 2, expected, row.name);
    }
    PYCO_SCRIPT_CHECK(context, steps_of(512 * 4, CHARGES.byte) + steps_of(512, CHARGES.whole_number) == 579);
}

void a_run_holds_at_most_twice_what_it_counts(test::context_t *context)
{
    // 18's memory limit counts bytes by a type's layout and a fixed number for each block (AQ664), so that no constant
    // takes the machine: what a run holds from its allocator, its scratch among it, is never more than twice its count
    // when a block is given. Each program makes one kind of value in numbers where its blocks' own bytes weigh most:
    // elements of a byte, strings of one byte, maps whose entries' hashes and places outweigh them, slices, interface
    // values, and what a sort, a comparison and an interpolation hold for themselves. All is given back at the end.
    const char *const SHAPES = "sized :: interface {\n    size :: function() int,\n}\n\nbox :: struct { side int8 }\n\nbox.size :: function() int {\n    return int(this.side)\n}\n\n";
    const char *const NODE = "node :: struct { kids []node }\n\n";
    const _kept_kind_t KINDS[] = {
        {"a list of bytes", "", "    made := []int8{}\n    for at in 0 ..< count {\n        made.push(int8(at % 100))\n    }\n    return made.length()\n"},
        {"lists of one byte each", "", "    made := [][]int8{}\n    for at in 0 ..< count {\n        made.push([int8(at % 100)])\n    }\n    return made.length()\n"},
        {"strings of one byte each", "import strings\n\n", "    made := []string{}\n    for at in 0 ..< count {\n        made.push(strings.repeat(\"x\", 1 + at % 1))\n    }\n    return made.length()\n"},
        {"a map of a byte to a byte", "", "    made := [int8: int8]{}\n    for at in 0 ..< count {\n        made[int8(at % 128)] = 1\n    }\n    return made.length()\n"},
        {"maps of one entry each", "", "    made := [][int8: int8]{}\n    for at in 0 ..< count {\n        one := [int8: int8]{}\n        one[int8(at % 100)] = 1\n        made.push(one)\n    }\n    return made.length()\n"},
        {"a map of whole numbers", "", "    made := [int64: int64]{}\n    for at in 0 ..< count {\n        made[int64(at)] = 1\n    }\n    return made.length()\n"},
        {"slices of one list", "", "    all := [1, 2, 3, count]\n    made := [][]int{}\n    for at in 0 ..< count {\n        made.push(all[0 ..< 1 + at % 3])\n    }\n    return made.length()\n"},
        {"interface values of a byte each", SHAPES, "    made := []sized{}\n    for at in 0 ..< count {\n        made.push(sized(box { .side = int8(at % 100) }))\n    }\n    return made.length()\n"},
        {"a list sorted by a key", "", "    made := []uint8{}\n    for at in 0 ..< count {\n        made.push(uint8(at * 7 % 200))\n    }\n    made.sort_by(function(one uint8) uint8 { return one })\n    made.sort()\n    return made.length()\n"},
        {"lists inside lists compared", NODE, "    first := node{}\n    second := node{}\n    for _ in 0 ..< count {\n        first = node { .kids = [first] }\n        second = node { .kids = [second] }\n    }\n    return if first.kids == second.kids then count else 0\n"},
        {"a list written as text", "", "    made := []int{}\n    for at in 0 ..< count {\n        made.push(-2147483647 + at)\n    }\n    text := \"{made}\"\n    return if text.length() > 0 then made.length() else 0\n"},
    };
    for (const _kept_kind_t &kind : KINDS)
    {
        static char text[4096];
        int written = snprintf(text, sizeof text, "%swork :: function(count int) int {\n%s}\n\nmain :: function() int {\n    return work(1)\n}\n", kind.declared, kind.body);
        PYCO_SCRIPT_REQUIRE(context, written > 0 && static_cast<size_t>(written) < sizeof text);
        built_program_t built = {};
        bytecode::verified_program_t program = {};
        PYCO_SCRIPT_REQUIRE(context, generate_text(context, text, false, false, &built, &program));
        uint32_t function = function_named(&program, "work");
        PYCO_SCRIPT_REQUIRE(context, function != UINT32_MAX);
        const uint64_t COUNTS[] = {1, 2, 5, 9, 100};
        for (uint64_t count : COUNTS)
        {
            vm::options_t options = {.allocator = context->allocator, .recursion_limit = 1024, .step_budget = 0, .register_capacity = 4096, .relocate_at_every_call = false, .map_seed = 0, .memory_chunk_size = uint64_t{1} << 16, .first_chunk = true};
            vm::context_t machine = {};
            vm::counter_t counter = vm::run_counter(charges::MEMORY, UINT64_MAX);
            _held_t held = {.inner = context->allocator, .counter = &counter, .bytes = 0, .blocks = 0, .past = 0, .most = 0, .most_bytes = 0, .most_count = 0, .most_counted = 0};
            const allocator_t holding = {.allocate = _held_allocate, .reallocate = _held_reallocate, .free = _held_free, .user_data = &held};
            PYCO_SCRIPT_REQUIRE(context, charges::create(options, &machine));
            machine.counter = &counter;
            uint64_t results[8] = {};
            vm::ran_t ended = charges::run(&machine, &program, function, {.data = &count, .count = 1}, results, &holding);
            bool kept = ended == vm::ran_t::returned && results[0] == count && held.blocks > 0 && held.past == 0 && held.bytes == 0 && counter.used == 0;
            if (count == 100 || !kept)
            {
                printf("pyco-script-vm-tests: %s, %llu of them: %llu blocks, at most %.2f bytes held a byte counted (%llu and %llu); at its end %llu held, %llu counted\n", kind.name, static_cast<unsigned long long>(count),
                       static_cast<unsigned long long>(held.blocks), held.most, static_cast<unsigned long long>(held.most_bytes), static_cast<unsigned long long>(held.most_count), static_cast<unsigned long long>(held.bytes),
                       static_cast<unsigned long long>(counter.used));
            }
            PYCO_SCRIPT_CHECK(context, kept);
            charges::destroy(&machine);
        }
        bytecode::destroy(&program);
        destroy(&built);
    }
}

void a_block_counts_what_its_layout_says(test::context_t *context)
{
    // The property above holds a count from below, twice over, so a string's 16 bytes or a map's whole room could go
    // uncounted beside an array that holds them (006/05-3's rows MBC2 and MBC4). Here each program makes one value, and
    // the most its run counts is 18's sum by hand, for 1,000 of what it takes.
    const char *const SHAPES = "sized :: interface {\n    size :: function() int,\n}\n\nbox :: struct { side int64, tag int64 }\n\nbox.size :: function() int {\n    return int(this.side + this.tag)\n}\n\n";
    struct counted_t
    {
        const char *name;
        const char *declared;
        const char *body;
        uint64_t result;
        uint64_t counted;
    };
    const counted_t COUNTED[] = {
        {"a string: its room and 16", "import strings\n\n", "    return strings.repeat(\"x\", count).length()\n", 1000, 1000 + 16},
        {"a list's room: its elements' bytes and 32", "", "    made := []int16{}\n    made.reserve(count)\n    return made.length()\n", 0, 1000 * 2 + 32},
        {"a slice of a list: 32 more", "", "    made := []int{}\n    made.reserve(count)\n    made.push(7)\n    part := made[0 ..< 1]\n    return part[0] + made.length()\n", 8, 1000 * 4 + 32 + 32},
        {"a map: four entries of its key, its value and 24, and 32", "", "    made := [int64: int]{}\n    made[int64(count)] = 7\n    return made.length()\n", 1, 4 * (8 + 4 + 24) + 32},
        {"an interface value: its value and 16", SHAPES, "    made := sized(box { .side = int64(count), .tag = 7 })\n    return made.size()\n", 1007, 16 + 16},
        {"a list sorted: a copy of its elements beside it", "", "    made := []int{}\n    made.reserve(count)\n    for at in 0 ..< count {\n        made.push(count - at)\n    }\n    made.sort()\n    return made[0] + made.length()\n", 1001, 1000 * 4 + 32 + 1000 * 4},
    };
    for (const counted_t &kind : COUNTED)
    {
        static char text[4096];
        int written = snprintf(text, sizeof text, "%swork :: function(count int) int {\n%s}\n\nmain :: function() int {\n    return work(1)\n}\n", kind.declared, kind.body);
        PYCO_SCRIPT_REQUIRE(context, written > 0 && static_cast<size_t>(written) < sizeof text);
        built_program_t built = {};
        bytecode::verified_program_t program = {};
        PYCO_SCRIPT_REQUIRE(context, generate_text(context, text, false, false, &built, &program));
        uint32_t function = function_named(&program, "work");
        PYCO_SCRIPT_REQUIRE(context, function != UINT32_MAX);
        vm::options_t options = {.allocator = context->allocator, .recursion_limit = 1024, .step_budget = 0, .register_capacity = 4096, .relocate_at_every_call = false, .map_seed = 0, .memory_chunk_size = uint64_t{1} << 16, .first_chunk = true};
        vm::context_t machine = {};
        vm::counter_t counter = vm::run_counter(charges::MEMORY, UINT64_MAX);
        _held_t held = {.inner = context->allocator, .counter = &counter, .bytes = 0, .blocks = 0, .past = 0, .most = 0, .most_bytes = 0, .most_count = 0, .most_counted = 0};
        const allocator_t holding = {.allocate = _held_allocate, .reallocate = _held_reallocate, .free = _held_free, .user_data = &held};
        PYCO_SCRIPT_REQUIRE(context, charges::create(options, &machine));
        machine.counter = &counter;
        uint64_t results[8] = {};
        const uint64_t count = 1000;
        vm::ran_t ended = charges::run(&machine, &program, function, {.data = &count, .count = 1}, results, &holding);
        if (ended != vm::ran_t::returned || results[0] != kind.result || held.most_counted != kind.counted || counter.used != 0)
        {
            printf("%s: ended %u with %llu, not %llu; at most %llu counted, by hand %llu; at its end %llu\n", kind.name, static_cast<uint32_t>(ended), static_cast<unsigned long long>(results[0]),
                   static_cast<unsigned long long>(kind.result), static_cast<unsigned long long>(held.most_counted), static_cast<unsigned long long>(kind.counted), static_cast<unsigned long long>(counter.used));
        }
        PYCO_SCRIPT_CHECK(context, ended == vm::ran_t::returned && results[0] == kind.result && held.most_counted == kind.counted && counter.used == 0);
        charges::destroy(&machine);
        bytecode::destroy(&program);
        destroy(&built);
    }
}

void a_lookup_among_keys_of_one_place_is_charged_its_probes(test::context_t *context)
{
    // `_map_find` by collided keys (R28): 64 keys of one place, the 63rd looked up 63 slots past its home, the first at
    // it; the keys' bytes, 8 hashed and 16 compared, alike. By hand: floor(63 x 2825 / 1024) = 173 steps.
    const char *const SIGNATURE = "work :: function(on bool, at int) int";
    const char *const BODY = "    held := [int64: int]{}\n    for index in 0 ..< keys.length() {\n        held[keys[index]] = index\n    }\n    if on {\n        return held[keys[at]] ?? 0\n    }\n    return 0\n}\n\n"
                             "main :: function() int {\n    return work(false, 0)\n}\n";
    static char text[65536];
    PYCO_SCRIPT_REQUIRE(context, _keyed(text, sizeof text, 64, true, SIGNATURE, BODY));
    const uint64_t LAST[2] = {0, 63};
    const uint64_t FIRST[2] = {0, 0};
    PYCO_SCRIPT_CHECK(context, _probes(63) == 173);
    _counted(context, text, LAST, FIRST, 2, _probes(63), "the 63rd of 64 keys of one place looked up");
}

void a_walk_past_dead_entries_is_charged_them(test::context_t *context)
{
    // `_map_next` by dead entries (R28, AQ499): 1,024 keys apart, half removed, the first live entry read by a loop
    // that breaks. Removing the first half leaves 512 dead entries before it; removing the last half, none. Dead as
    // many as live, so no compaction; keys apart, so no probe either way. By hand: floor(512 x 972 / 1024) = 486.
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
    uint64_t expected = steps_of(512, CHARGES.dead_entry);
    PYCO_SCRIPT_CHECK(context, expected == 486);
    _counted(context, text, FIRST_HALF, LAST_HALF, 2, expected, "a walk's first entry after 512 dead");
}

void a_compactions_placements_are_charged_their_probes(test::context_t *context)
{
    // `_compact_map` (R28): 16 keys, the first 8 removed, then the 9th, which puts the map past R2's bound (9 dead,
    // 7 live): it compacts, its 7 live entries placed again in order. Of one place, the removal finds its key 8 slots
    // past its home twice, by its lookup and again once the map is its own, and the placements probe 0 + 1 + ... + 6
    // = 21 slots; apart, none. The bytes, a compaction's included, are the same for both. By hand:
    // floor(37 x 2825 / 1024) = 102 steps. With 7 removed first, the 8th's removal compacts nothing (8 dead, 8 live),
    // and only its 2 x 7 probes differ: floor(14 x 2825 / 1024) = 38.
    const char *const SIGNATURE = "work :: function(on bool, removed int) int";
    const char *const BODY = "    held := [int64: int]{}\n    for index in 0 ..< keys.length() {\n        held[keys[index]] = index\n    }\n    for index in 0 ..< removed {\n        _ = held.remove(keys[index])\n    }\n"
                             "    if on {\n        _ = held.remove(keys[removed])\n    }\n    return held.length()\n}\n\n"
                             "main :: function() int {\n    return work(false, 0)\n}\n";
    const uint64_t COMPACTING[2] = {0, 8};
    const uint64_t KEPT[2] = {0, 7};
    PYCO_SCRIPT_CHECK(context, _probes(2 * 8 + 21) == 102 && _probes(2 * 7) == 38);
    _placed(context, 16, SIGNATURE, BODY, COMPACTING, 2, _probes(2 * 8 + 21), "the removal that compacts 16 keys of one place");
    _placed(context, 16, SIGNATURE, BODY, KEPT, 2, _probes(2 * 7), "the removal before it");
}

void a_growths_placements_are_charged_their_probes(test::context_t *context)
{
    // `_own_map`'s placements (R28): a map's first block holds 4 entries; the 5th key's insert grows it to 8, its 4
    // entries placed again from the old index. Of one place: the insert's lookup passes 4 slots, the growth's
    // placements 0 + 1 + 2 + 3 = 6, and its own placement 4, 14 probes; apart, none. By hand: floor(14 x 2825 / 1024)
    // = 38 steps. The 6th key's insert grows nothing: 5 and 5 probes, floor(10 x 2825 / 1024) = 27.
    const char *const SIGNATURE = "work :: function(on bool, inserted int) int";
    const char *const BODY = "    held := [int64: int]{}\n    for index in 0 ..< inserted {\n        held[keys[index]] = index\n    }\n    if on {\n        held[keys[inserted]] = inserted\n    }\n    return held.length()\n}\n\n"
                             "main :: function() int {\n    return work(false, 0)\n}\n";
    const uint64_t GROWING[2] = {0, 4};
    const uint64_t ROOMY[2] = {0, 5};
    PYCO_SCRIPT_CHECK(context, _probes(14) == 38 && _probes(10) == 27);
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
    // byte's rate: by hand, 2,048 x 1 bytes, floor(2048 x 32 / 1024) = 64 steps over `off`, which zeroes the same
    // array, and 5 more, the reversal's own instruction and its fixed charge of 4 (R30), 69; on the run's VM,
    // none. At its own steps `on` returns and at one fewer traps by the budget, on both.
    bytecode::verified_program_t program = {};
    PYCO_SCRIPT_REQUIRE(context, verify_hand(context->allocator, IN_PLACE_FUNCTIONS, 2, false, &program, &IN_PLACE_MEMORY));
    uint64_t expected = steps_of(uint64_t{IN_PLACE_LENGTH / 2} * 1, CHARGES.swapped_byte);
    expected += 1 + CHARGES.rows[static_cast<uint32_t>(opcode_t::fixed_reversed)];
    PYCO_SCRIPT_CHECK(context, expected == 69);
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
    printf("pyco-script-vm-tests: a fixed array of 4,096 bytes reversed in place: the charging VM %llu steps over its zeroing alone, by hand %llu; the run's VM %llu and %llu\n", static_cast<unsigned long long>(charged),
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

namespace
{
    // Where a run comes to a row but by going past the one before it (plans/007-boundary 06 G5).
    enum class _arrival_t : uint32_t
    {
        none = 0,
        entry,         // the entry's first row
        branch_taken,  // a branch's target
        branch_passed, // the row after a branch
        jump,
        switched, // a switch's case, or its default
        callee,   // a callee's first row
        resumed,  // the row after a call
    };
    const char *const ARRIVALS[] = {"no arrival", "the entry", "a branch taken", "a branch passed", "a jump", "a switch", "a callee", "a call's return"};

    // Which arrival each word of the program's code is, by the rows that lead there, `entry` the function run.
    bool _find_arrivals(const bytecode::verified_program_t *program, uint32_t entry, core::array_t<_arrival_t> *arrivals)
    {
        const bytecode::program_t *block = bytecode::program(program);
        const uint32_t *base = program->_stretch_code;
        bool kept = core::resize(arrivals, program->_stretch_room);
        for (uint32_t word = 0; word < arrivals->count; word++)
        {
            arrivals->data[word] = _arrival_t::none;
        }
        for (uint32_t index = 0; index < bytecode::function_count(block) && kept; index++)
        {
            const core::view_t<const uint32_t> code = bytecode::function(block, index).code;
            _arrival_t *own = arrivals->data + (code.data - base);
            own[0] = index == entry ? _arrival_t::entry : _arrival_t::callee;
            uint32_t words = 0;
            for (uint32_t at = 0; at < code.count && kept; at += words)
            {
                bytecode::instruction_t row = {};
                kept = bytecode::decode(code.data, code.count, at, &row, &words);
                const uint32_t after = at + words;
                const bytecode::format_t format = bytecode::opcode_info(row.opcode).format;
                if (format == bytecode::format_t::branch_registers || format == bytecode::format_t::branch_registers_unless || format == bytecode::format_t::branch_short || format == bytecode::format_t::branch_bool ||
                    format == bytecode::format_t::branch_bool_unless || format == bytecode::format_t::round_registers || format == bytecode::format_t::round_short ||
                    format == bytecode::format_t::round_array)
                {
                    own[after] = own[after] == _arrival_t::none ? _arrival_t::branch_passed : own[after];
                    own[bytecode::target_of(at, words, row.word)] = _arrival_t::branch_taken;
                }
                else if (format == bytecode::format_t::jump)
                {
                    own[bytecode::target_of(at, words, row.word)] = _arrival_t::jump;
                }
                else if (format == bytecode::format_t::switch_table)
                {
                    const bytecode::table_t table = bytecode::table(block, index, row.word);
                    own[static_cast<int64_t>(after) + table.default_offset] = _arrival_t::switched;
                    for (uint32_t each = 0; each < table.count; each++)
                    {
                        own[static_cast<int64_t>(after) + table.offsets[each]] = _arrival_t::switched;
                    }
                }
                else if (format == bytecode::format_t::call || format == bytecode::format_t::call_function || format == bytecode::format_t::member_call)
                {
                    own[after] = _arrival_t::resumed;
                }
            }
        }
        return kept;
    }

    const char *const ARRIVING = R"(
turning :: interface {
    turned :: function() int,
    grow :: mutable function(more int),
}

wheel :: struct { size int }

wheel.turned :: function() int {
    return this.size * 3
}

wheel.grow :: mutable function(more int) {
    this.size += more
}

rolled :: function(given turning, more int) int {
    held := given
    held.grow(more)
    return held.turned()
}

twice :: function(n int) int {
    return n * 2
}

chosen :: function(way int) int {
    match way {
        0 => { return 5 }
        1 => { return 11 }
        2 => { return twice(way) }
        3 => { return 23 }
        4 => { return 31 }
        _ => { return 47 }
    }
}

through :: function(call function(int) int, n int) int {
    return call(n) + 1
}

work :: function(n int) int {
    total := 0
    for index in 0 ..< n {
        if index % 3 == 1 {
            total += chosen(index)
        } else {
            total += through(twice, index)
        }
        total += rolled(wheel { .size = index }, 1)
    }
    return total
}

main :: function() int {
    return work(1)
}
)";
} // namespace

void every_arrival_counts_its_stretch(test::context_t *context)
{
    // The sums held from the other side (07/06 G5): a run of the VM that counts each row it executes adds as much where
    // it arrives, and one step planted in a stretch's sum is seen exactly where a run arrives, by every kind of
    // arrival, and nowhere else. The same count for every program the differential compares (each_row.h).
    built_program_t built = {};
    bytecode::verified_program_t program = {};
    PYCO_SCRIPT_REQUIRE(context, generate_text(context, ARRIVING, false, false, &built, &program));
    const uint32_t function = function_named(&program, "work");
    PYCO_SCRIPT_REQUIRE(context, function != UINT32_MAX);
    core::array_t<_arrival_t> arrivals = {.allocator = context->allocator};
    PYCO_SCRIPT_REQUIRE(context, _find_arrivals(&program, function, &arrivals));
    vm::options_t options = {.allocator = context->allocator, .recursion_limit = 64, .step_budget = 0, .register_capacity = 0, .relocate_at_every_call = false, .map_seed = 0, .memory_chunk_size = 0, .first_chunk = false};
    vm::context_t machine = {};
    PYCO_SCRIPT_REQUIRE(context, vm::each_row::create(options, &machine));
    const uint64_t arguments[1] = {9};
    uint64_t result[1] = {};
    vm::each_row::counts_t counts = {};
    bool returned = vm::each_row::run_counted(&machine, &counts, &program, function, {arguments, 1}, result) == vm::ran_t::returned;
    printf("pyco-script-vm-tests: a program of every arrival: %llu steps by its stretches, %llu by its rows, giving %lld\n", static_cast<unsigned long long>(counts.arrived), static_cast<unsigned long long>(counts.rows),
           static_cast<long long>(result[0]));
    PYCO_SCRIPT_CHECK(context, returned && counts.arrived == counts.rows && counts.rows > 0);
    uint32_t seen[PYCO_SCRIPT_COUNT_OF(ARRIVALS)] = {};
    uint32_t planted = 0;
    for (uint32_t word = 0; word < arrivals.count; word++)
    {
        if (program._stretch_steps[word] == 0)
        {
            continue; // no instruction begins there
        }
        program._stretch_steps[word]++;
        const bool ended = vm::each_row::run_counted(&machine, &counts, &program, function, {arguments, 1}, result) == vm::ran_t::returned;
        program._stretch_steps[word]--;
        const bool differs = counts.arrived != counts.rows;
        planted++;
        seen[static_cast<uint32_t>(arrivals.data[word])] += differs ? 1 : 0;
        PYCO_SCRIPT_CHECK(context, ended && counts.arrived >= counts.rows && (!differs || arrivals.data[word] != _arrival_t::none));
    }
    printf("pyco-script-vm-tests: a step planted at each of %u rows:", planted);
    for (uint32_t kind = 0; kind < PYCO_SCRIPT_COUNT_OF(ARRIVALS); kind++)
    {
        printf("%s %u seen at %s", kind == 0 ? "" : ",", seen[kind], ARRIVALS[kind]);
        PYCO_SCRIPT_CHECK(context, (seen[kind] > 0) == (kind != 0));
    }
    printf("\n");
    vm::each_row::destroy(&machine);
    core::destroy(&arrivals);
    bytecode::destroy(&program);
    destroy(&built);
}

void a_stretch_is_counted_where_it_is_entered(test::context_t *context)
{
    // What 18 says of a trap inside a stretch: the operations of a straight stretch are counted together as it is
    // entered, and the count is held to its budget where the stretch says, so a division by zero ends by its own trap
    // whatever the budget, the whole stretch counted: the entry's step, the division's and its fixed charge of 3, and
    // the return's, 6 by hand. The same division by 1 returns with 6 and at 5 ends by the budget, at its return.
    bytecode::verified_program_t program = {};
    PYCO_SCRIPT_REQUIRE(context, verify_hand(context->allocator, DIVIDING_FUNCTIONS, 1, false, &program));
    const uint64_t by_zero[2] = {5, 0};
    const uint64_t by_one[2] = {5, 1};
    PYCO_SCRIPT_CHECK(context, CHARGES.rows[static_cast<uint32_t>(opcode_t::divide_int32)] == 3);
    for (uint64_t budget = 0; budget <= 7; budget++)
    {
        const _ran_t ran = _run(context, &program, 0, by_zero, 2, true, budget);
        PYCO_SCRIPT_CHECK(context, ran.made && !ran.returned && ran.trap == bytecode::trap_t::division_by_zero && ran.steps == 6 && ran.offset == 0);
        const _ran_t other = _run(context, &program, 0, by_one, 2, true, budget);
        const bool within = budget == 0 || budget >= 6;
        PYCO_SCRIPT_CHECK(context, other.made && other.returned == within && other.steps == 6 && (within || (other.trap == bytecode::trap_t::budget_exhausted && other.offset == 1)));
    }
    bytecode::destroy(&program);
}

void a_run_counts_the_same_again(test::context_t *context)
{
    // The whole count, what data costs with it (07/06): one program's run counts the same steps again on its context,
    // and on another whose stacks begin at one register and move at every call, as no step may turn on where a run's
    // memory stands or on what a run before it left.
    const char *text = "import strings\n\npart :: struct {\n    name string,\n    marks []int\n}\n\nwork :: function(n int) int {\n    held := [string: part]{}\n    for index in 0 ..< n {\n"
                       "        name := strings.repeat(\"k\", index % 7 + 1)\n        one := held[name] ?? part { .name = name, .marks = [index] }\n        one.marks.push(index * 31 % 17)\n        one.marks.sort()\n"
                       "        held[name] = one\n    }\n    total := 0\n    for name, one in held {\n        total += \"{name}{one.marks}\".length() + one.marks[0]\n    }\n    return total\n}\n\n"
                       "main :: function() int {\n    return work(1)\n}\n";
    built_program_t built = {};
    bytecode::verified_program_t program = {};
    PYCO_SCRIPT_REQUIRE(context, generate_text(context, text, false, false, &built, &program));
    const uint32_t function = function_named(&program, "work");
    PYCO_SCRIPT_REQUIRE(context, function != UINT32_MAX);
    const uint64_t arguments[1] = {60};
    uint64_t steps[4] = {};
    uint64_t results[4] = {};
    for (uint32_t place = 0; place < 2; place++)
    {
        vm::options_t options = {.allocator = context->allocator, .recursion_limit = 64, .step_budget = 0, .register_capacity = place == 0 ? 0u : 1u, .relocate_at_every_call = place == 1, .map_seed = 0, .memory_chunk_size = 0, .first_chunk = place == 1};
        vm::context_t machine = {};
        PYCO_SCRIPT_REQUIRE(context, charges::create(options, &machine));
        for (uint32_t run = 0; run < 2; run++)
        {
            vm::counter_t counter = vm::run_counter(UINT64_MAX, UINT64_MAX);
            machine.counter = &counter;
            PYCO_SCRIPT_CHECK(context, charges::run(&machine, &program, function, {arguments, 1}, &results[2 * place + run]) == vm::ran_t::returned);
            steps[2 * place + run] = counter.work;
        }
        charges::destroy(&machine);
    }
    printf("pyco-script-vm-tests: one program four times, on two contexts: %llu, %llu, %llu and %llu steps, giving %lld\n", static_cast<unsigned long long>(steps[0]), static_cast<unsigned long long>(steps[1]),
           static_cast<unsigned long long>(steps[2]), static_cast<unsigned long long>(steps[3]), static_cast<long long>(results[0]));
    for (uint32_t run = 1; run < 4; run++)
    {
        PYCO_SCRIPT_CHECK(context, steps[run] == steps[0] && results[run] == results[0]);
    }
    PYCO_SCRIPT_CHECK(context, steps[0] > 60);
    bytecode::destroy(&program);
    destroy(&built);
}

void a_block_made_is_charged_where_the_count_is_held(test::context_t *context)
{
    // R30's block made, 07/06's G5: the blocks that rows allocate are charged where the count is next held to its
    // budget, a step row, a call or the run's end, all since the last such place as one operation's units. Here none
    // stands before the function's return. Three lists each let go of what stood in their slot, a count, and make a
    // block, floor(3 x (10711 + 84254) / 1024) = 278: so 278 budgets in a row, from the
    // run's own steps down, end at that return, and one fewer ends at the first row that charges its data, since the
    // whole stretch is counted by then. On the charging VM.
    constexpr uint32_t BUDGETS = 352;
    const char *text = "work :: function(on int) int {\n    one := [on]\n    two := [on]\n    three := [on]\n    return one.length() + two.length() + three.length()\n}\n\nmain :: function() int {\n    return work(0)\n}\n";
    built_program_t built = {};
    bytecode::verified_program_t program = {};
    PYCO_SCRIPT_REQUIRE(context, generate_text(context, text, false, false, &built, &program));
    const uint32_t function = function_named(&program, "work");
    PYCO_SCRIPT_REQUIRE(context, function != UINT32_MAX);
    const uint64_t arguments[1] = {0};
    const _ran_t whole = _run(context, &program, function, arguments, 1, true, 0);
    PYCO_SCRIPT_REQUIRE(context, whole.returned && whole.steps > BUDGETS);
    const uint64_t owed = 3 * (uint64_t{CHARGES.counted_visit} + CHARGES.block_made) / 1024;
    PYCO_SCRIPT_CHECK(context, owed == 278);
    const core::view_t<const uint32_t> code = bytecode::function(bytecode::program(&program), function).code;
    uint32_t at_return = 0; // the budgets in a row, from one fewer than the run's steps, that end at its return
    uint32_t next = 0;      // where the one after them ends
    for (uint32_t less = 1; less <= BUDGETS; less++)
    {
        const _ran_t under = _run(context, &program, function, arguments, 1, true, whole.steps - less);
        PYCO_SCRIPT_CHECK(context, !under.returned && under.trap == bytecode::trap_t::budget_exhausted);
        bytecode::instruction_t row = {};
        uint32_t words = 0;
        PYCO_SCRIPT_REQUIRE(context, bytecode::decode(code.data, code.count, under.offset, &row, &words));
        const bool returning = row.opcode == opcode_t::return_value;
        at_return += returning && at_return + 1 == less ? 1 : 0;
        next = !returning && at_return + 1 == less ? under.offset : next;
        PYCO_SCRIPT_CHECK(context, returning == (less <= owed) && (returning || under.offset == next));
    }
    printf("pyco-script-vm-tests: three blocks made: %llu steps; %u budgets under them end at the return (%llu), the next at word %u\n", static_cast<unsigned long long>(whole.steps), at_return,
           static_cast<unsigned long long>(owed), next);
    PYCO_SCRIPT_CHECK(context, at_return == owed);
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
    const uint64_t BLOCKS = 2 * uint64_t{CHARGES.block_made};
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
           static_cast<unsigned long long>(out.steps), static_cast<unsigned long long>(out.pending / CHARGES.block_made), static_cast<int>(name.length), name.data);
    PYCO_SCRIPT_CHECK(context, !at.returned && at.trap == bytecode::trap_t::out_of_memory && at.steps == out.steps && at.pending == out.pending);
    bytecode::destroy(&program);
    destroy(&built);
}

void reads_far_apart_are_told_by_their_pages(test::context_t *context)
{
    // A read of a block past 4 MB on a page of it that isn't among the last ones read (007/06 G7, AQ663): counted by
    // hand where every page is read once in order, and by what a table of 1,024 pages holds elsewhere. The count is the
    // same again, and the same where no block is ever put where another was, so it turns on no address.
    const char *text = "import strings\n\nspot :: struct { x int64, y int64, more [14]int64 }\n\n"
                       "made :: function(count int) []uint8 { return strings.to_bytes(strings.repeat(\"x\", count)) }\n\n"
                       // sixteen reads of each page, in order
                       "walked :: function(count int) int {\n    cells := made(count)\n    sum := 0\n    for at in 0 ..< count by 256 { sum += int(cells[at]) }\n    return sum\n}\n\n"
                       // all over the array
                       "chased :: function(count int) int {\n    cells := made(count)\n    sum := 0\n    at := 0\n    for _ in 0 ..< 100000 {\n        at = (at * 77 + 7919) & (count - 1)\n        sum += int(cells[at])\n    }\n    return sum\n}\n\n"
                       // two arrays turn by turn, each in order: the pages of both
                       "beside :: function(count int) int {\n    one := made(count)\n    two := made(count)\n    sum := 0\n    for at in 0 ..< count by 256 { sum += int(one[at]) + int(two[at]) }\n    return sum\n}\n\n"
                       // one after another, each let go: every array is a new block, wherever it is put
                       "again :: function(count int) int {\n    sum := 0\n    for turn in 0 ..< 3 {\n        cells := made(count)\n        for near in 0 ..< 1024 { sum += int(cells[near * 28 + turn]) }\n    }\n    return sum\n}\n\n"
                       // the last of one array and the first of another
                       "edges :: function(count int) int {\n    one := made(count)\n    two := made(count)\n    sum := 0\n    for _ in 0 ..< 10 { sum += int(one[count - 1]) + int(two[0]) }\n    return sum\n}\n\n"
                       // a list of structs read by its elements' places, and written
                       "spots :: function(count int) int {\n    held := []spot{}\n    held.reserve(count)\n    for at in 0 ..< count { held.push(spot { .x = int64(at) }) }\n    sum := 0\n    for at in 0 ..< count {\n        held[at].y = 1\n        sum = (sum + int(held[at].x + held[at].y)) & 0xFFFF\n    }\n    return sum\n}\n\n"
                       // two that grow turn by turn, in place but for the first time, each read at its end by its own
                       // name, and through a span that sees more of it each time (AQ785)
                       "last :: function(&view span[uint8]) int { return int(view[view.length() - 1]) }\n\n"
                       "grown :: function(count int) int {\n    one := made(count)\n    two := made(count)\n    sum := 0\n    for turn in 0 ..< 20480 {\n        one.push(1)\n        two.push(1)\n        end := count + turn\n"
                       "        sum += int(one[end]) + int(two[end]) + last(one) + last(two)\n    }\n    return sum\n}\n\n"
                       // slices of one, each beginning a page before the last, and spans of the same
                       "slid :: function(count int) int {\n    cells := made(count)\n    sum := 0\n    for turn in 0 ..< 64 {\n        part := cells[count - 1 - turn * 4096 ..< count]\n        sum += int(part[0]) + last(part)\n    }\n    return sum\n}\n\n"
                       // two reserved, the first full to its end, which stands inside a page. An arena puts the
                       // second's start where the rest of that page would be (AQ799)
                       "touching :: function(count int) int {\n    one := []spot{}\n    one.reserve(count)\n    two := []spot{}\n    two.reserve(count)\n    for at in 0 ..< count { one.push(spot { .x = int64(at) }) }\n    two.push(spot { .x = 3 })\n"
                       "    sum := 0\n    for _ in 0 ..< 10 { sum += int(one[count - 1].x & 7) + int(two[0].x) }\n    return sum\n}\n\n"
                       // one array, seen through spans alone, each from four bytes before the last to its end (AQ799)
                       "first :: function(&view span[uint8]) int { return int(view[0]) }\n\n"
                       "crept :: function(count int) int {\n    cells := made(count)\n    sum := 0\n    for turn in 0 ..< 512 { sum += first(cells[count / 4 - turn * 4 ..< count]) }\n    return sum\n}\n\n"
                       "main :: function() int {\n    return walked(8) + chased(8) + beside(8) + again(28672) + edges(8) + spots(8) + grown(8) + slid(262144) + touching(8) + crept(8192)\n}\n";
    built_program_t built = {};
    bytecode::verified_program_t program = {};
    PYCO_SCRIPT_REQUIRE(context, generate_text(context, text, true, false, &built, &program));
    constexpr uint64_t LARGE = uint64_t{8} << 20;
    constexpr uint64_t SMALL = uint64_t{1} << 20;
    struct read_t
    {
        const char *name;
        uint64_t count;
        uint64_t least;
        uint64_t most;
    };
    const read_t READS[] = {
        {"walked", LARGE, 2048, 2048},
        {"walked", SMALL, 0, 0},
        {"chased", SMALL, 0, 0},
        {"chased", LARGE, 100000 / 3, 100000 * 2 / 3}, // of 2,048 pages the table holds half
        {"beside", LARGE, 2 * 2048, 2 * 2048 + 2 * 2048 / 16}, // and a page again where one of the other's took its place
        {"again", LARGE, 3 * 7, 3 * 8},      // 28 KB of each
        {"edges", LARGE + 100, 2, 2},
        {"spots", 40960, 1280, 1280},        // 5 MB, 32 to a page
        {"grown", LARGE, 2 * 5, 2 * 6},      // 20 KB more of each
        {"slid", LARGE, 64, 64},
        {"touching", 40961, 2, 2},           // 1,280 pages and 128 bytes: the last page, and the second's first
        {"crept", LARGE, 2, 2},              // the page of the first span's start and the one before it
    };
    constexpr size_t ROOM = size_t{128} << 20;
    uint8_t *room = static_cast<uint8_t *>(core::allocate(context->allocator, ROOM, 64));
    PYCO_SCRIPT_REQUIRE(context, room != nullptr);
    for (const read_t &read : READS)
    {
        const uint32_t function = function_named(&program, read.name);
        PYCO_SCRIPT_REQUIRE(context, function != UINT32_MAX);
        uint64_t seen[3] = {};
        uint64_t work[3] = {};
        uint64_t results[3] = {};
        vm::far_pages_t *far = nullptr;
        for (uint32_t run = 0; run < 3; run++) // twice on one table, then by an arena, which puts nothing where another stood
        {
            arena_t arena = {};
            initialize(&arena, room, ROOM);
            vm::context_t machine = {};
            PYCO_SCRIPT_REQUIRE(context, charges::create({.allocator = context->allocator, .recursion_limit = 64}, &machine));
            vm::counter_t counter = vm::run_counter(UINT64_MAX, UINT64_MAX, &far);
            machine.counter = &counter;
            if (far != nullptr)
            {
                far->fresh = true;
            }
            PYCO_SCRIPT_CHECK(context, charges::run(&machine, &program, function, {&read.count, 1}, &results[run], run < 2 ? nullptr : allocator_of(&arena)) == vm::ran_t::returned);
            seen[run] = counter.far_reads;
            work[run] = counter.work;
            charges::destroy(&machine);
        }
        core::free(context->allocator, far, sizeof(vm::far_pages_t), alignof(vm::far_pages_t));
        printf("pyco-script-vm-tests: `%s` of %llu: %llu reads far apart\n", read.name, static_cast<unsigned long long>(read.count), static_cast<unsigned long long>(seen[0]));
        PYCO_SCRIPT_CHECK(context, seen[0] >= read.least && seen[0] <= read.most);
        PYCO_SCRIPT_CHECK(context, seen[1] == seen[0] && seen[2] == seen[0] && work[1] == work[0] && work[2] == work[0] && results[1] == results[0] && results[2] == results[0]);
    }
    core::free(context->allocator, room, ROOM, 64);
    bytecode::destroy(&program);
    destroy(&built);
}
