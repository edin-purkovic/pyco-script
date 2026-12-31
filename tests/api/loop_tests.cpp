// tests/api/loop_tests.cpp - where a loop's steps stand in every form of it (plans/008-speed 01 B, C): each budget
// and each interrupt ends an entry at the step the source says, by the run's VM and by the one that counts work,
// however the optimizer wrote the loop.

#include "cases.h"

#include <string.h>

using namespace pyco_script;

namespace
{
    constexpr int32_t _ROUNDS = 5;

    // What the host's function sees: how often it was called in this entry, and at which call it interrupts, or 0.
    struct watch_t
    {
        int32_t seen;
        int32_t stops_at;
    };

    const char *const TEXT = R"(import watch

below :: function(value int, end int) bool {
    return value < end
}

export ranged :: function(n int) int {
    total := 0
    for index in 0 ..< n { total += watch.seen(index) }
    return total
}

export fixed :: function(n int) int {
    total := n - n
    for index in 0 ..< 5 { total += watch.seen(index) }
    return total
}

export closed :: function(n int) int {
    total := 0
    for index in 1 ..= n { total += watch.seen(index - 1) }
    return total
}

export tested :: function(n int) int {
    total := 0
    index := 0
    while index < n {
        total += watch.seen(index)
        index += 1
    }
    return total
}

export asked :: function(n int) int {
    total := 0
    index := 0
    while below(index, n) {
        total += watch.seen(index)
        index += 1
    }
    return total
}

export endless :: function(n int) int {
    total := 0
    index := 0
    while {
        if index == n { break }
        total += watch.seen(index)
        index += 1
    }
    return total
}
)";

    // A loop of TEXT's: its line, the steps of a round, its test's call among them, and those of its end, after its
    // last round: a test that calls, or a round begun and left.
    struct loop_t
    {
        const char *name;
        uint32_t line;
        uint32_t round;
        uint32_t end;
    };

    const loop_t LOOPS[] = {
        {"ranged", 9, 1, 0}, {"fixed", 15, 1, 0}, {"closed", 21, 1, 0}, {"tested", 28, 1, 0}, {"asked", 38, 2, 1}, {"endless", 48, 1, 1},
    };

    int32_t _seen(host_call_t *call, int32_t index)
    {
        watch_t *watch = static_cast<watch_t *>(user_data(call));
        watch->seen++;
        if (watch->seen == watch->stops_at)
        {
            interrupt(context_of(call));
        }
        return index;
    }

    // An entry of `loop`, held to end at its line with `steps` spent, or, with none, to return the sum of its rounds.
    void _hold(test::context_t *context, context_t *running, watch_t *watch, const program_t *program, const loop_t &loop, const call_options_t &options, uint64_t steps, const char *what)
    {
        watch->seen = 0;
        int32_t gave = 0;
        const call_status_t status = call(running, options, find_entry<int32_t(int32_t)>(program, loop.name), &gave, _ROUNDS);
        const trap_t ended = trap(running);
        const uint64_t whole = 1 + uint64_t{loop.round} * _ROUNDS + loop.end;
        const bool held = steps == 0 ? status == call_status_t::returned && gave == _ROUNDS * (_ROUNDS - 1) / 2 && spent(running).steps == whole
                                     : status == call_status_t::trapped && ended.kind == trap_kind_t::budget_exhausted && ended.position.line == loop.line && spent(running).steps == steps;
        if (!held)
        {
            printf("%s, %s: status %d, line %u and %llu steps, not %u and %llu\n", loop.name, what, static_cast<int>(status), ended.position.line, static_cast<unsigned long long>(spent(running).steps), loop.line,
                   static_cast<unsigned long long>(steps == 0 ? whole : steps));
        }
        PYCO_SCRIPT_CHECK(context, held);
    }
} // namespace

void a_loop_ends_at_the_step_that_is_refused(test::context_t *context)
{
    host_t *host = create_host(context->allocator);
    PYCO_SCRIPT_REQUIRE(context, add_function(add_module(host, "watch"), "seen", _seen) && is_valid(host));
    for (uint32_t form = 0; form < 4; form++)
    {
        compiler_t *compiler = create_compiler();
        compile_options_t options = {.host = host};
        options.unoptimized = (form & 1) != 0;
        options.work_budgets = (form & 2) != 0;
        program_t *program = nullptr;
        const compiled_t compiled = compile_text(compiler, {.data = TEXT, .length = static_cast<uint32_t>(strlen(TEXT))}, options, &program);
        const text_t said = diagnostics_text(compiler);
        printf("%.*s", static_cast<int>(said.length), said.data);
        PYCO_SCRIPT_REQUIRE(context, compiled == compiled_t::compiled);
        watch_t watch = {};
        context_t *running = create_context({.allocator = context->allocator, .user_data = &watch});
        const uint64_t plenty = (form & 2) != 0 ? uint64_t{1} << 40 : 0;
        for (const loop_t &loop : LOOPS)
        {
            const uint32_t whole = 1 + loop.round * _ROUNDS + loop.end;
            _hold(context, running, &watch, program, loop, {.work_budget = plenty}, 0, "whole");
            for (uint32_t budget = 1; budget < whole; budget++)
            {
                _hold(context, running, &watch, program, loop, {.step_budget = budget, .work_budget = plenty}, uint64_t{budget} + 1, "under a budget");
            }
            _hold(context, running, &watch, program, loop, {.step_budget = whole, .work_budget = plenty}, 0, "under a budget of all its steps");
            // An interrupt from the round's own call: met at the next step, the loop's, whatever its form; after the
            // last round only where a step follows it.
            for (int32_t at = 1; at <= _ROUNDS; at++)
            {
                watch.stops_at = at;
                const bool met = at < _ROUNDS || loop.end != 0;
                _hold(context, running, &watch, program, loop, {.work_budget = plenty}, met ? 2 + uint64_t{loop.round} * static_cast<uint32_t>(at) : 0, "interrupted");
                watch.stops_at = 0;
                if (!met)
                {
                    // One that none met stops the next entry at its first step, and is then over.
                    int32_t gave = 0;
                    PYCO_SCRIPT_CHECK(context, call(running, {.work_budget = plenty}, find_entry<int32_t(int32_t)>(program, loop.name), &gave, _ROUNDS) == call_status_t::trapped && trap(running).kind == trap_kind_t::budget_exhausted);
                }
                _hold(context, running, &watch, program, loop, {.work_budget = plenty}, 0, "after an interrupt");
            }
        }
        destroy(running);
        destroy(program);
        destroy(compiler);
    }
    destroy(host);
}

void a_loop_over_an_array_ends_as_its_plain_form(test::context_t *context)
{
    // plans/008-speed 04 E: the round spends the loop's step and does the load after it at once. So each budget ends
    // these at the step, and each trap at the row, that the plain form's rows, one after another, end them at.
    static const run_shape_t SHAPES[] = {
        {"an array by value and by index",
         "export main :: function(n int) int {\n    items := []int{}\n    for index in 0 ..< n { items.push(index * 3 - 4) }\n    total := 0\n    for item in items { total += item }\n    for index in 0 ..< items.length() { total = total * 2 - items[index] }\n    return total\n}\n",
         {0, 1, 5, 0}, 3, 0, 1},
        {"one that a sum past the largest int ends",
         "export main :: function(n int) int {\n    items := []int{}\n    for index in 0 ..< n { items.push(index * 3 - 4) }\n    total := 0\n    for item in items { total += item * 700000000 }\n    return total\n}\n",
         {2, 4, 5, 0}, 3, 0, 1},
        {"one from an index given, below 0 too",
         "export main :: function(n int) int {\n    items := []int{}\n    for index in 0 ..< n { items.push(index * 3 - 4) }\n    total := 0\n    for index in n - 3 ..< items.length() { total += items[index] }\n    return total\n}\n",
         {2, 3, 6, 0}, 3, 0, 1},
        {"one that loses its last in the loop",
         "export main :: function(n int) int {\n    items := []int{}\n    for index in 0 ..< n { items.push(index * 3 - 4) }\n    total := 0\n    for index in 0 ..< items.length() {\n        total += items[index]\n        if index % 2 == 0 { total += items.pop() }\n    }\n    return total\n}\n",
         {1, 4, 7, 0}, 3, 0, 1},
        {"one passed over on some ways",
         "export main :: function(n int) int {\n    items := []int{}\n    for index in 0 ..< n { items.push(index * 3 - 4) }\n    total := 0\n    for item in items {\n        if item % 2 == 0 { continue }\n        if item > 14 { break }\n        total += item\n    }\n    return total\n}\n",
         {0, 6, 8, 0}, 3, 0, 1},
        {"two in one another, and one around a call",
         "added :: function(x int, y int) int {\n    return x + y\n}\n\nexport main :: function(n int) int {\n    items := []int{}\n    for index in 0 ..< n { items.push(index * 3 - 4) }\n    total := 0\n    for item in items {\n        for other in items { total += item ^ other }\n    }\n    for item in items { total = added(total, item) }\n    return total\n}\n",
         {0, 2, 4, 0}, 3, 1, 3},
        {"in a function that lends it for writing",
         "last :: function(&mutable items []int, n int) int {\n    total := 0\n    for index in 0 ..< items.length() {\n        total += items[index]\n        if index == n { items.push(9) }\n        items[index] = 0\n    }\n    return total * 100 + items.length()\n}\n\nexport main :: function(n int) int {\n    items := []int{}\n    for index in 0 ..< n { items.push(index * 3 - 4) }\n    total := 0\n    total = last(&mutable items, 1)\n    for item in items { total += item }\n    return total\n}\n",
         {0, 1, 4, 0}, 3, 0, 3},
        {"structs, read and written where they stand",
         "point :: struct { x int, y int }\n\nexport main :: function(n int) int {\n    items := []point{}\n    for index in 0 ..< n { items.push(point { .x = index, .y = index * 3 - 4 }) }\n    total := 0\n    for &item in items { total += 12 / item.y }\n    for &mutable item in items {\n        item.x -= 1\n        total += 12 / item.x\n    }\n    return total\n}\n",
         {0, 1, 2, 5}, 4, 0, 1},
        {"structs that a copy made in the loop holds too",
         "point :: struct { x int, y int }\n\nexport main :: function(n int) int {\n    items := []point{}\n    for index in 0 ..< n { items.push(point { .x = index, .y = index * 3 - 4 }) }\n    total := 0\n    kept := items\n    for index in 0 ..< items.length() {\n        items[index].x = 100\n        total += kept[index].x\n        kept = items\n    }\n    return total\n}\n",
         {0, 2, 5, 0}, 3, 0, 1},
        {"structs that another array holds too",
         "point :: struct { x int, y int }\n\nexport main :: function(n int) int {\n    items := []point{}\n    for index in 0 ..< n { items.push(point { .x = index, .y = index * 3 - 4 }) }\n    total := 0\n    other := items\n    for &mutable item in items { item.y = total }\n    for &item in other { total += item.y }\n    kept := items\n    for index in 0 ..< items.length() { items[index].x = items[index].y + 1 }\n    for index in 0 ..< kept.length() { total += kept[index].x * 100 + items[index].x }\n    return total\n}\n",
         {0, 1, 5, 0}, 3, 0, 1},
        {"one of each type",
         "export main :: function(n int) int {\n    total := 0\n    all_bool := []bool{}\n    for index in 0 ..< n { all_bool.push(index % 2 == 1) }\n    for item in all_bool { if item { total += 1 } }\n    all_int8 := []int8{}\n    for index in 0 ..< n { all_int8.push(int8(index * 9)) }\n    for item in all_int8 { total += int(item) }\n    all_int16 := []int16{}\n    for index in 0 ..< n { all_int16.push(int16(index * 9)) }\n    for item in all_int16 { total += int(item) }\n    all_int64 := []int64{}\n    for index in 0 ..< n { all_int64.push(int64(index * 9)) }\n    for item in all_int64 { total += int(item) }\n    all_uint8 := []uint8{}\n    for index in 0 ..< n { all_uint8.push(uint8(index * 9)) }\n    for item in all_uint8 { total += int(item) }\n    all_uint16 := []uint16{}\n    for index in 0 ..< n { all_uint16.push(uint16(index * 9)) }\n    for item in all_uint16 { total += int(item) }\n    all_uint32 := []uint32{}\n    for index in 0 ..< n { all_uint32.push(uint32(index * 9)) }\n    for item in all_uint32 { total += int(item) }\n    all_uint64 := []uint64{}\n    for index in 0 ..< n { all_uint64.push(uint64(index * 9)) }\n    for item in all_uint64 { total += int(item) }\n    all_float := []float{}\n    for index in 0 ..< n { all_float.push(float(index * 9)) }\n    for item in all_float { total += int(item) }\n    all_float64 := []float64{}\n    for index in 0 ..< n { all_float64.push(float64(index * 9)) }\n    for item in all_float64 { total += int(item) }\n    return total\n}\n",
         {0, 3, 0, 0}, 2, 0, 1},
    };
    compiler_t *compiler = create_compiler({.allocator = context->allocator});
    PYCO_SCRIPT_REQUIRE(context, compiler != nullptr);
    for (const run_shape_t &shape : SHAPES)
    {
        ends_as_its_plain_form(context, compiler, shape);
    }
    destroy(compiler);
}
