// tests/api/seed_tests.cpp - the seed a host gives its context's maps (docs/language/20, "Steps and depth",
// plans/007-boundary 06 G10): no output turns on it, a map keeps the one it was made under in whatever context it is
// used, and no text of a host's holds the bytes that would make a key's hash the same under every seed (AQ243).

#include "cases.h"

#include <pyco-script/pyco_script.h>
#include <pyco-script/src/api/api.h>

#include <stdio.h>
#include <string.h>

using namespace pyco_script;

static const char *const TEXT = R"(
import game

cell :: struct { x int, y int }

FIRST :: ["one": 1, "two": 2, "three": 3]

written :: function(n int) string {
    names := FIRST
    cells := [cell: string]{}
    numbers := [int64: int]{}
    for index in 0 ..< n {
        names["key {index * 7 % n}"] = index
        cells[cell { .x = index % 5, .y = index }] = "{index}"
        numbers[int64(index) * 65536] = index
    }
    for index in 0 ..< n {
        if index % 3 == 0 {
            _ = names.remove("key {index}")
            _ = numbers.remove(int64(index) * 65536)
        }
    }
    again := names
    equal := again == names
    again["key 1"] = -1
    total := 0
    for key, value in numbers {
        total = total * 7 % 100003 + value + int(key % 11)
    }
    return "{names} {cells} {numbers} {equal} {again == names} {names.length()} {total}"
}

put :: function(&mutable held [string: int], first int, last int) {
    for index in first ..< last {
        held["k{index}"] = index * 3
    }
}

compared :: function(&one [string: int], &other [string: int]) bool {
    return one == other && one.length() == other.length()
}

shown :: function(held [string: int]) string {
    return "{held}"
}

keyed :: function(key string) int {
    held := [string: int]{}
    held[key] = 1
    return held.length()
}

told :: function() int {
    return keyed(game.told())
}
)";

// The host's text with a secret of the hash's in it, eight bytes from the ninth, between letters.
static const char *_with_secret(uint32_t secret, char (&bytes)[24])
{
    memset(bytes, 'a', sizeof(bytes));
    for (uint32_t at = 0; at < 8; at++)
    {
        bytes[8 + at] = static_cast<char>(static_cast<uint8_t>(core::HASH_SECRETS[secret] >> (8 * at)));
    }
    return bytes;
}

static void _told(host_call_t *call, void *function_data)
{
    give_text(call, 0, *static_cast<const text_t *>(function_data));
}

// `game.told() string`, which gives the text at `telling`.
static bool _offers_told(module_t game, text_t *telling)
{
    const function_row_t row = {.name = "told", .signature = "function() string", .parameters = nullptr, .parameter_count = 0, .results = nullptr, .result_count = 0, .called = _told, .function_data = telling, .effect = effect_t::reads, .traps = nullptr, .trap_count = 0};
    return add_function(game, &row);
}

static program_t *_compiled(test::context_t *context, host_t *host)
{
    compiler_t *compiler = create_compiler({.allocator = context->allocator});
    program_t *program = nullptr;
    compile_options_t options = {};
    options.host = host;
    if (compile_text(compiler, {.data = TEXT, .length = static_cast<uint32_t>(strlen(TEXT))}, options, &program) != compiled_t::compiled)
    {
        const text_t listed = diagnostics_text(compiler);
        printf("%.*s", static_cast<int>(listed.length), listed.data);
    }
    destroy(compiler);
    return program;
}

// The seed the map was made under, by its block (bytecode.h's map_header_t).
static uint64_t _seed_of(const map_t<string_t, int32_t> &map)
{
    return static_cast<const bytecode::map_header_t *>(map._block)->seed;
}

void a_hosts_seed_changes_no_output(test::context_t *context)
{
    host_t *host = create_host(context->allocator);
    text_t telling = {.data = "told", .length = 4};
    PYCO_SCRIPT_REQUIRE(context, _offers_told(add_module(host, "game"), &telling));
    program_t *program = _compiled(context, host);
    PYCO_SCRIPT_REQUIRE(context, program != nullptr);
    test::random_t random = {.state = test::seed(context)};
    const uint64_t SEEDS[4] = {0, 1, uint64_t{test::below(&random, UINT32_MAX)} << 32 | test::below(&random, UINT32_MAX), UINT64_MAX};
    const entry_t<string_t(int32_t)> written = find_entry<string_t(int32_t)>(program, "written");
    const entry_t<void(map_t<string_t, int32_t> &, int32_t, int32_t)> put = find_entry<void(map_t<string_t, int32_t> &, int32_t, int32_t)>(program, "put");
    const entry_t<bool(const map_t<string_t, int32_t> &, const map_t<string_t, int32_t> &)> compared = find_entry<bool(const map_t<string_t, int32_t> &, const map_t<string_t, int32_t> &)>(program, "compared");
    const entry_t<string_t(map_t<string_t, int32_t>)> shown = find_entry<string_t(map_t<string_t, int32_t>)>(program, "shown");
    PYCO_SCRIPT_REQUIRE(context, written && put && compared && shown);
    core::string_builder_t first = {.bytes = {.allocator = context->allocator}};
    context_t *running[4] = {};
    map_t<string_t, int32_t> held[4] = {};
    const host_type_t type = type_spelled("[string: int]");
    for (uint32_t at = 0; at < 4; at++)
    {
        context_options_t options = {};
        options.allocator = context->allocator;
        options.hash_seed = SEEDS[at];
        running[at] = create_context(options);
        PYCO_SCRIPT_REQUIRE(context, running[at] != nullptr);
        string_t gave = {};
        PYCO_SCRIPT_CHECK(context, call(running[at], written, &gave, 40) == call_status_t::returned);
        const text_t text = text_of(gave);
        PYCO_SCRIPT_CHECK(context, at != 0 || core::append(&first, {.data = text.data, .length = text.length}));
        PYCO_SCRIPT_CHECK(context, text.length > 400 && text.length == first.bytes.count && memcmp(text.data, first.bytes.data, text.length) == 0);
        // The host's own map, begun here and grown, under this context's seed.
        PYCO_SCRIPT_CHECK(context, call(running[at], put, owned(held[at]), 0, 20) == call_status_t::returned && _seed_of(held[at]) == SEEDS[at]);
    }
    // Each map written, read and compared in the next context, whose seed is another: the keys go on being found, and
    // it keeps the seed it was made under, grown there too.
    for (uint32_t at = 0; at < 4; at++)
    {
        context_t *other = running[(at + 1) % 4];
        PYCO_SCRIPT_CHECK(context, call(other, put, owned(held[at]), 10, 60) == call_status_t::returned && _seed_of(held[at]) == SEEDS[at]);
    }
    for (uint32_t at = 0; at < 4; at++)
    {
        bool alike = false;
        PYCO_SCRIPT_CHECK(context, call(running[0], compared, &alike, held[at], held[(at + 1) % 4]) == call_status_t::returned && alike);
        // Each written out by a context that is not its own: the same text, which the next entry takes back.
        string_t gave = {};
        PYCO_SCRIPT_CHECK(context, call(running[(at + 2) % 4], shown, &gave, held[at]) == call_status_t::returned);
        const text_t text = text_of(gave);
        PYCO_SCRIPT_CHECK(context, at != 0 || (core::clear(&first.bytes), core::append(&first, {.data = text.data, .length = text.length})));
        PYCO_SCRIPT_CHECK(context, text.length > 400 && text.length == first.bytes.count && memcmp(text.data, first.bytes.data, text.length) == 0);
    }
    for (uint32_t at = 0; at < 4; at++)
    {
        PYCO_SCRIPT_CHECK(context, destroy(running[at], program, type, &held[at], sizeof(held[at])));
        destroy(running[at]);
    }
    core::destroy(&first.bytes);
    destroy(program);
    destroy(host);
}

void a_hosts_key_holds_no_secret_of_the_hashs(test::context_t *context)
{
    // A key with a secret's bytes where the hash multiplies by them would hash alike under every seed (AQ243), and no
    // UTF-8 holds them: so each place that takes a host's text, an entry's argument, a batch's, a string of its own
    // written, one made in a context, one its function gives and a constant's, refuses each of the three.
    char bytes[24] = {};
    text_t telling = {.data = bytes, .length = sizeof(bytes)};
    host_t *host = create_host(context->allocator);
    const module_t game = add_module(host, "game");
    PYCO_SCRIPT_REQUIRE(context, _offers_told(game, &telling));
    program_t *program = _compiled(context, host);
    PYCO_SCRIPT_REQUIRE(context, program != nullptr);
    context_t *running = create_context({.allocator = context->allocator, .hash_seed = 77});
    const entry_t<int32_t(text_t)> keyed = find_entry<int32_t(text_t)>(program, "keyed");
    const entry_t<int32_t()> told = find_entry<int32_t()>(program, "told");
    PYCO_SCRIPT_REQUIRE(context, running != nullptr && keyed && told);
    uint32_t refused = 0;
    for (uint32_t secret = 0; secret < PYCO_SCRIPT_COUNT_OF(core::HASH_SECRETS); secret++)
    {
        PYCO_SCRIPT_REQUIRE(context, _with_secret(secret, bytes) == bytes);
        int32_t gave[2] = {};
        text_t given[2] = {{.data = "fine", .length = 4}, telling};
        string_t own = {};
        reason_t why = {};
        const bool entry = call(running, keyed, &gave[0], telling) == call_status_t::mismatched && same_text(trap_message(running), "`keyed`: argument 0 is a text that is no UTF-8");
        const bool batch = run_batch(running, keyed, each(gave), each(given)) == call_status_t::mismatched && elements_done(running) == 1 && gave[0] == 1;
        const bool written = !assign(running, &own, telling, &why) && same_text({.data = why.text, .length = why.length}, "the text is no UTF-8");
        const bool made = !make_text(running, telling, &own) && own._block == nullptr;
        const bool function = call(running, told, &gave[0]) == call_status_t::broken_promise;
        const bool constant = !add_constant(game, "KEY", telling);
        PYCO_SCRIPT_CHECK(context, entry && batch && written && made && function && constant);
        refused += entry + batch + written + made + function + constant;
    }
    // The same bytes but for the secret are a key like any other.
    memset(bytes, 'a', sizeof(bytes));
    int32_t gave = 0;
    PYCO_SCRIPT_CHECK(context, refused == 18 && call(running, keyed, &gave, telling) == call_status_t::returned && gave == 1);
    PYCO_SCRIPT_CHECK(context, call(running, told, &gave) == call_status_t::returned && gave == 1);
    destroy(running);
    destroy(program);
    destroy(host);
}
