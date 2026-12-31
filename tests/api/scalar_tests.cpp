// tests/api/scalar_tests.cpp - what an entry is given by value (plans/008-speed 03 T15): it is read before anything is
// written, so it may lie where a value goes, the outer entry's too; and what is written is held apart from all else
// that is, by the same words as before. A batch reads its next element's after it has written this one's, so there it
// may not; what all its elements share it has read before the first.

#include "cases.h"

#include <pyco-script/pyco_script.h>
#include <pyco-script/src/api/api.h>

#include <stdio.h>
#include <string.h>

using namespace pyco_script;

static const char *const SCALARS = R"(import nested

pair :: struct { x int, y int }

doubled :: function(&mutable at int, times int) int {
    at = at * times
    return at + times
}
split :: function(n int) (int, int) { return n + 1, n + 2 }
outer :: function(&mutable kept int, n int) int {
    kept = nested.poke(n)
    return kept + n
}
turned :: function(p pair) pair { return pair { .x = p.y, .y = p.x } }
around :: function(p pair, n int) int {
    given := nested.poke(n)
    return p.x * 100 + p.y * 10 + given
}
)";

static const char SPLIT[] = "function(n int) (int, int)";
static const char DOUBLED[] = "function(&mutable at int, times int) int";
static const char OUTER[] = "function(&mutable kept int, n int) int";
static const char TURNED[] = "function(p pair) pair";
static const char AROUND[] = "function(p pair, n int) int";

namespace
{
    struct pair_t
    {
        int32_t x;
        int32_t y;
    };

    // Where the host's function has the first result of the entry it starts written: null for a place of its own.
    struct poked_t
    {
        const program_t *program;
        int32_t *at;
        char said[256];
    };

    struct refused_scalar_t
    {
        argument_t values[3];
        const char *why; // null for a call that returns
    };
} // namespace

static argument_t _at(const void *address, uint32_t size = sizeof(int32_t))
{
    return {.address = address, .size = size, .kind = argument_kind_t::value};
}

static batch_value_t _each(const void *address, uint32_t stride, uint32_t size = sizeof(int32_t))
{
    return {.value = _at(address, size), .stride = stride};
}

static void _poked(host_call_t *call, void *)
{
    poked_t *poked = static_cast<poked_t *>(user_data(call));
    int32_t own = 0;
    int32_t second = 0;
    int32_t *first = poked->at != nullptr ? poked->at : &own;
    const int32_t given = argument(call, 0, value_type_t::int32).int32;
    const argument_t values[] = {_at(&given), _at(first), _at(&second)};
    const call_status_t status = pyco_script::call(context_of(call), find(poked->program, "split", SPLIT), values, 3);
    const text_t said = trap_message(context_of(call));
    snprintf(poked->said, sizeof(poked->said), "%.*s", static_cast<int>(said.length), said.data);
    give(call, 0, {.type = value_type_t::int32, .as = {.int32 = status == call_status_t::returned ? *first * 100 + second : -1}});
}

static program_t *_scalars(test::context_t *context, host_t *host, bool unoptimized)
{
    compiler_t *compiler = create_compiler({.allocator = context->allocator});
    program_t *program = nullptr;
    compile_options_t options = {.host = host};
    options.unoptimized = unoptimized;
    const compiled_t compiled = compile_text(compiler, {.data = SCALARS, .length = static_cast<uint32_t>(strlen(SCALARS))}, options, &program);
    if (compiled != compiled_t::compiled)
    {
        const text_t listed = diagnostics_text(compiler);
        printf("%.*s", static_cast<int>(listed.length), listed.data);
    }
    PYCO_SCRIPT_CHECK(context, compiled == compiled_t::compiled);
    destroy(compiler);
    return program;
}

// What an entry of scalars takes and what it refuses, the program at one level and the stacks still or moved.
static void _hold_scalars(test::context_t *context, const program_t *program, context_t *running)
{
    int32_t at = 3;
    int32_t gave = 4;
    int32_t numbers[4] = {5, 0, 0, 0};
    const argument_t squared[] = {_at(&at), _at(&at), _at(&gave)}; // `times` where `at` is written
    PYCO_SCRIPT_CHECK(context, call(running, find(program, "doubled", DOUBLED), squared, 3) == call_status_t::returned && at == 9 && gave == 12);
    const argument_t over[] = {_at(&at), _at(&gave), _at(&gave)}; // and where the result goes
    PYCO_SCRIPT_CHECK(context, call(running, find(program, "doubled", DOUBLED), over, 3) == call_status_t::returned && at == 108 && gave == 120);
    const text_t word = {.data = "5", .length = 1};
    const uint8_t *bytes = reinterpret_cast<const uint8_t *>(numbers);
    const refused_scalar_t REFUSED[] = {
        {{_at(&numbers[0]), _at(&numbers[0]), _at(&numbers[1])}, nullptr},
        {{_at(&numbers[0]), _at(&numbers[2]), _at(&numbers[2])}, "`split`: result 0 is written, and lies over result 1"},
        {{_at(&numbers[0], 8), _at(&numbers[2]), _at(&numbers[3])}, "`split`: argument 0 takes 4 bytes, and is given 8"},
        {{_at(nullptr), _at(&numbers[2]), _at(&numbers[3])}, "`split`: argument 0 has no address"},
        {{_at(&numbers[0]), _at(&numbers[2]), _at(nullptr)}, "`split`: result 1 has no address"},
        {{_at(bytes + 2), _at(&numbers[2]), _at(&numbers[3])}, "`split`: argument 0 stands at no multiple of 4, its type's alignment"},
        {{_at(&numbers[0]), _at(bytes + 9), _at(&numbers[3])}, "`split`: result 0 stands at no multiple of 4, its type's alignment"},
        {{_at(reinterpret_cast<const void *>(UINTPTR_MAX - 3)), _at(&numbers[2]), _at(&numbers[3])}, "`split`: argument 0 runs past the end of the address space"},
        {{{.address = &word, .size = sizeof(word), .kind = argument_kind_t::text}, _at(&numbers[2]), _at(&numbers[3])}, "`split`: argument 0 is given as a text, and is no string by value or by `&`"},
    };
    for (const refused_scalar_t &row : REFUSED)
    {
        const call_status_t status = call(running, find(program, "split", SPLIT), row.values, 3);
        const text_t said = trap_message(running);
        const bool right = status == (row.why == nullptr ? call_status_t::returned : call_status_t::mismatched) && same_text(said, row.why == nullptr ? "" : row.why);
        if (!right)
        {
            printf("`split`, where %s: status %u, `%.*s`\n", row.why == nullptr ? "it returns" : row.why, static_cast<uint32_t>(status), static_cast<int>(said.length), said.data);
        }
        PYCO_SCRIPT_CHECK(context, right);
    }
    PYCO_SCRIPT_CHECK(context, numbers[0] == 6 && numbers[1] == 7 && numbers[2] == 0 && numbers[3] == 0); // the first ran, its result over its argument
}

// The outer entry's own values, where the entry inside it is given each as the place of a result.
static void _hold_outer(test::context_t *context, const program_t *program, context_t *running, poked_t *poked)
{
    for (uint32_t which = 0; which < 4; which++)
    {
        int32_t kept = 0;
        int32_t count = 5;
        int32_t gave = 0;
        int32_t *const PLACES[] = {nullptr, &count, &kept, &gave};
        const char *const WHY[] = {"", "",
                                   "`split`: result 0 is held by `outer`, which the context still runs, by `&mutable`: start this entry once that one has ended, or have the script lend it to the host's function",
                                   "`split`: result 0 is held by `outer`, which the context still runs, by `&mutable`: start this entry once that one has ended, or have the script lend it to the host's function"};
        poked->at = PLACES[which];
        const argument_t values[] = {_at(&kept), _at(&count), _at(&gave)};
        const call_status_t status = call(running, find(program, "outer", OUTER), values, 3);
        const int32_t given = which < 2 ? 607 : -1;
        const bool right = status == call_status_t::returned && kept == given && gave == given + 5 && count == (which == 1 ? 6 : 5) && strcmp(poked->said, WHY[which]) == 0;
        if (!right)
        {
            printf("place %u: status %u, kept %d, gave %d, the count %d, `%s`\n", which, static_cast<uint32_t>(status), kept, gave, count, poked->said);
        }
        PYCO_SCRIPT_CHECK(context, right);
    }
}

// A struct by value, its result over it, and written by the entry inside its own: each has read it as it was.
static void _hold_structs(test::context_t *context, const program_t *program, context_t *running, poked_t *poked)
{
    pair_t pair = {.x = 1, .y = 2};
    const argument_t over[] = {_at(&pair, sizeof(pair)), _at(&pair, sizeof(pair))};
    PYCO_SCRIPT_CHECK(context, call(running, find(program, "turned", TURNED), over, 2) == call_status_t::returned && pair.x == 2 && pair.y == 1);
    int32_t gave = 0;
    const int32_t count = 5;
    poked->at = &pair.y;
    const argument_t values[] = {_at(&pair, sizeof(pair)), _at(&count), _at(&gave)};
    PYCO_SCRIPT_CHECK(context, call(running, find(program, "around", AROUND), values, 3) == call_status_t::returned && gave == 817 && pair.x == 2 && pair.y == 6 && poked->said[0] == 0);
}

// A batch: its results over its own elements or over the next one's are refused, with nothing written; between them
// they are not, and nor over what all of them share, which is read once, before the first.
static void _hold_batches(test::context_t *context, const program_t *program, context_t *running)
{
    int32_t numbers[12] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12};
    pair_t pairs[4] = {{.x = 1, .y = 2}, {.x = 3, .y = 4}, {.x = 5, .y = 6}, {.x = 7, .y = 8}};
    struct lain_t
    {
        const char *name;
        const char *signature;
        batch_value_t values[3];
        uint32_t count;
        const char *why;
    };
    const lain_t REFUSED[] = {
        {"split", SPLIT, {_each(&numbers[0], 4), _each(&numbers[0], 4), _each(&numbers[4], 4)}, 3, "`split`: result 0 is written, and lies over argument 0"},
        {"split", SPLIT, {_each(&numbers[0], 4), _each(&numbers[4], 4), _each(&numbers[1], 4)}, 3, "`split`: result 1 is written, and lies over argument 0"},
        {"turned", TURNED, {_each(&pairs[0], 8, 8), _each(&pairs[0], 8, 8)}, 2, "`turned`: result 0 is written, and lies over argument 0"},
        {"turned", TURNED, {_each(&pairs[0], 8, 8), _each(&pairs[1], 8, 8)}, 2, "`turned`: result 0 is written, and lies over argument 0"},
    };
    for (const lain_t &row : REFUSED)
    {
        const call_status_t status = run_batch(running, find(program, row.name, row.signature), 3, row.values, row.count);
        const text_t said = trap_message(running);
        const bool right = status == call_status_t::mismatched && same_text(said, row.why) && elements_done(running) == 0;
        if (!right)
        {
            printf("a batch of `%s`: status %u, `%.*s`\n", row.name, static_cast<uint32_t>(status), static_cast<int>(said.length), said.data);
        }
        PYCO_SCRIPT_CHECK(context, right);
    }
    bool kept = true;
    for (int32_t at = 0; at < 12; at++)
    {
        kept = kept && numbers[at] == at + 1 && (at >= 8 || (at % 2 == 0 ? pairs[at / 2].x : pairs[at / 2].y) == at + 1);
    }
    PYCO_SCRIPT_CHECK(context, kept);
    const batch_value_t between[] = {_each(&numbers[0], 12), _each(&numbers[1], 12), _each(&numbers[2], 12)};
    PYCO_SCRIPT_CHECK(context, run_batch(running, find(program, "split", SPLIT), 4, between, 3) == call_status_t::returned && elements_done(running) == 4);
    for (int32_t at = 0; at < 12; at++)
    {
        kept = kept && numbers[at] == at + 1; // each element's results are what stood there
    }
    PYCO_SCRIPT_CHECK(context, kept);
    const batch_value_t shared[] = {_each(&numbers[6], 0), _each(&numbers[5], 4), _each(&numbers[9], 4)};
    PYCO_SCRIPT_CHECK(context, run_batch(running, find(program, "split", SPLIT), 3, shared, 3) == call_status_t::returned && elements_done(running) == 3);
    PYCO_SCRIPT_CHECK(context, numbers[5] == 8 && numbers[6] == 8 && numbers[7] == 8 && numbers[9] == 9 && numbers[11] == 9);
    const batch_value_t one[] = {_each(&pairs[1], 0, 8), _each(&pairs[0], 8, 8)};
    PYCO_SCRIPT_CHECK(context, run_batch(running, find(program, "turned", TURNED), 4, one, 2) == call_status_t::returned && elements_done(running) == 4);
    for (const pair_t &pair : pairs)
    {
        PYCO_SCRIPT_CHECK(context, pair.x == 4 && pair.y == 3);
    }
}

void what_is_given_by_value_is_read_before_anything_is_written(test::context_t *context)
{
    host_t *host = create_host(context->allocator);
    const module_t nested = add_module(host, "nested");
    const function_row_t poke = {.name = "poke", .signature = "function(n int) int", .parameters = nullptr, .parameter_count = 0, .results = nullptr, .result_count = 0, .called = _poked, .function_data = nullptr, .effect = effect_t::may_call_script, .traps = nullptr, .trap_count = 0};
    PYCO_SCRIPT_REQUIRE(context, add_function(nested, &poke) && is_valid(host));
    for (uint32_t which = 0; which < 4; which++) // each level, the stacks still and moved at every call
    {
        program_t *program = _scalars(context, host, (which & 1) != 0);
        PYCO_SCRIPT_REQUIRE(context, program != nullptr);
        poked_t poked = {.program = program, .at = nullptr, .said = {}};
        context_t *running = create_context({.allocator = context->allocator, .recursion_limit = 0, .step_budget = 0, .register_capacity = 0, .user_data = &poked});
        PYCO_SCRIPT_REQUIRE(context, running != nullptr);
        running->machine.relocate_at_every_call = (which & 2) != 0;
        _hold_scalars(context, program, running);
        _hold_outer(context, program, running, &poked);
        _hold_structs(context, program, running, &poked);
        _hold_batches(context, program, running);
        destroy(running);
        destroy(program);
    }
    destroy(host);
}
