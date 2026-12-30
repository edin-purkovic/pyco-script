// tests/api/taken_tests.cpp - what a host's function takes out of a state that its script is writing (docs/language/20,
// "Memory and types", plans/008-speed 02 S14, AQ816): it stays as it was, however it was taken and whatever reference
// the script writes through next; and nothing is copied that no reference was made into.

#include "cases.h"

#include <pyco-script/pyco_script.h>
#include <pyco-script/src/api/api.h>

#include <stdio.h>
#include <string.h>

using namespace pyco_script;

namespace
{
    // The host's own types, and its state, which begins as the script's `state` does.
    struct part_t
    {
        int32_t n;
        int32_t pad;
    };
    struct item_t
    {
        int32_t n;
        int32_t pad;
        array_t<part_t> parts;
    };
    struct state_t
    {
        array_t<item_t> items;
        alignas(8) uint8_t rest[56];
    };

    enum class way_t : uint32_t
    {
        copied = 0,
        assigned,
        returned, // by value to an entry inside, whose result is kept
        entered,  // the same, and the entry puts it in another state of the host's
        batched,  // so by `run_batch`, its bytes read out first: a batch reads nothing in place that is held for writing
        lent_on,  // a copy of its bytes lent to an entry inside for writing, which puts it there too
        count,
    };

    // How the script holds what it writes: the code before the host's function is called and after, and what `seen`
    // makes of the state then and at the end. The first three take the host's array of items in too.
    struct holding_t
    {
        const char *what;
        const char *before;
        const char *after;
        int32_t kept;
        int32_t left;
        bool gives; // the host's function puts what it takes in `got`
    };

    struct taking_t
    {
        const program_t *program;
        const state_t *state;
        state_t kept[2]; // the second a batch's alone
        uint32_t size;
        way_t way;
        bool took;
    };
} // namespace

static constexpr uint32_t OF_ITEMS = 3; // of the holdings below
static const holding_t HOLDINGS[] = {
    {"an item by reference", "    for &mutable x in s.items {\n        x.n += 1\n        x.parts[0].n += 1\n        ", "        x.n += 10\n        x.parts[0].n += 10\n    }\n", 101, 1111, false},
    {"a part inside an item", "    for &mutable y in s.items[0].parts {\n        y.n += 1\n        ", "        y.n += 10\n    }\n", 100, 1100, false},
    {"an item lent to a function", "", "", 101, 1111, false}, // `lent_` below
    {"a map's value", "    if &mutable x := s.named[1] {\n        x.n += 1\n        ", "        x.n += 10\n    }\n", 10000, 110000, false},
    {"an interface's value", "    s.held.move()\n", "", 1000000, 11000000, false},
    {"a span", "    shift(&mutable s.items)\n", "", 1, 11, false},
    {"the elements that a host's function is lent", "    test.inside(&mutable s.items[0].parts)\n", "", 100, 1100, false},
    {"what a function takes into its argument's own copy, and writes on", "    test.past(&mutable got, &mutable s.items[0].parts)\n", "", 100, 1100, true},
};
static const char *const WAYS[] = {"copy", "assign", "a call's result", "a call by value", "a batch by value", "a copy lent for writing"};
// What the script calls, and what the host's function gives of the state's items: `got` is what is kept.
static const char *const GIVEN[] = {"test.keep()\n", "got = test.given()\n", "test.written(&mutable got)\n", "test.element(&mutable got)\n", "got = test.array()\n", "at := test.map()\n        got = at[1] ?? []test.item{}\n", "test.over(&mutable got)\n"};

static const char TYPES[] = "import test\n\nexport mover :: interface { move :: mutable function(), at :: function() int }\n\nexport walker :: struct { n int }\n\n"
                            "walker.move :: mutable function() {\n    this.n += 1\n    test.keep()\n    this.n += 10\n}\n\nwalker.at :: function() int { return this.n }\n\n"
                            "export state :: struct { items []test.item, named [int: test.item], held mover }\n\n"
                            "item :: function(n int) test.item { return test.item { .n = n, .parts = [test.part { .n = n }] } }\n\n"
                            "export make :: function() state { return state { .items = [item(0)], .named = [1: item(0)], .held = walker { .n = 0 } } }\n\n"
                            "export same :: function(s state) state { return s }\n\nexport put :: function(s state, &mutable into state) { into = s }\n\nexport put_on :: function(&mutable s state, &mutable into state) { into = s }\n\n"
                            "export read :: function(&s state) int {\n    test.keep()\n    return s.items.length()\n}\n\n"
                            "export seen :: function(&s state) int {\n    x := s.named[1] ?? item(0)\n    return s.items[0].n + s.items[0].parts[0].n * 100 + x.n * 10000 + s.held.at() * 1000000\n}\n\n"
                            "shift :: function(&mutable all span[test.item]) {\n    all[0].n += 1\n    test.keep()\n    all[0].n += 10\n}\n\n";

static taking_t *_taking(host_call_t *call)
{
    return static_cast<taking_t *>(user_data(call));
}

// The state is taken once, the first time.
static void _keep(host_call_t *call)
{
    taking_t *taking = _taking(call);
    context_t *context = context_of(call);
    const host_type_t type = type_spelled("main.state");
    if (taking->took)
    {
        return;
    }
    state_t gave = {};
    state_t bytes = {};
    memcpy(&bytes, taking->state, taking->size);
    const argument_t state = {.address = const_cast<state_t *>(taking->state), .size = taking->size, .kind = argument_kind_t::value};
    const argument_t read_out = {.address = &bytes, .size = taking->size, .kind = argument_kind_t::value};
    const argument_t result = {.address = &gave, .size = taking->size, .kind = argument_kind_t::value};
    const argument_t into = {.address = &taking->kept[0], .size = taking->size, .kind = argument_kind_t::owned};
    const argument_t returning[] = {state, result};
    const argument_t putting[] = {state, into};
    const argument_t putting_on[] = {read_out, into};
    const state_t two[2] = {bytes, bytes}; // an element after the first is taken by a routine of its own
    const batch_value_t each[] = {{.value = {.address = const_cast<state_t *>(two), .size = taking->size, .kind = argument_kind_t::value}, .stride = sizeof(state_t)}, {.value = into, .stride = sizeof(state_t)}};
    const function_t put = find(taking->program, "put", "function(s main.state, &mutable into main.state)");
    switch (taking->way)
    {
    case way_t::copied:
        taking->took = copy(context, taking->program, type, &taking->kept[0], taking->state, taking->size);
        return;
    case way_t::assigned:
        taking->took = assign(context, taking->program, type, &taking->kept[0], taking->state, taking->size);
        return;
    case way_t::returned:
        taking->took = pyco_script::call(context, find(taking->program, "same", "function(s main.state) main.state"), returning, 2) == call_status_t::returned && copy(context, taking->program, type, &taking->kept[0], &gave, taking->size);
        return;
    case way_t::entered:
        taking->took = pyco_script::call(context, put, putting, 2) == call_status_t::returned;
        return;
    case way_t::batched:
        taking->took = run_batch(context, put, 2, each, 2) == call_status_t::returned;
        return;
    case way_t::lent_on:
        taking->took = pyco_script::call(context, find(taking->program, "put_on", "function(&mutable s main.state, &mutable into main.state)"), putting_on, 2) == call_status_t::returned;
        return;
    case way_t::count:
        return;
    }
}

// The function writes its argument's elements itself, and takes the state between.
static void _inside(host_call_t *call, void *)
{
    uint32_t count = 0;
    part_t *lent = static_cast<part_t *>(lent_elements(call, 0, sizeof(part_t), &count));
    if (lent == nullptr)
    {
        return; // a refusal, which the call says
    }
    lent[0].n += 1;
    _keep(call);
    lent[0].n += 10;
}

static const item_t *_first(host_call_t *call)
{
    return elements_of(_taking(call)->state->items).first;
}
static void _given(host_call_t *call, void *)
{
    give_bytes(call, 0, &_taking(call)->state->items, sizeof(array_t<item_t>));
}
static void _written(host_call_t *call, void *)
{
    write_bytes(call, 0, &_taking(call)->state->items, sizeof(array_t<item_t>));
}
static void _element(host_call_t *call, void *)
{
    write_element(call, 0, 0, _first(call), sizeof(item_t));
}
static void _array(host_call_t *call, void *)
{
    array_t<item_t> made = {};
    if (make_array(call, type_spelled("[]test.item"), _first(call), 1, sizeof(item_t), &made))
    {
        give_bytes(call, 0, &made, sizeof(made));
        return;
    }
    raise_out_of_memory(call);
}
static void _map(host_call_t *call, void *)
{
    uint64_t made = 0;
    const int32_t one = 1;
    if (insert_entry(call, type_spelled("[int: []test.item]"), &one, sizeof(one), &_taking(call)->state->items, sizeof(array_t<item_t>), &made))
    {
        give_bytes(call, 0, &made, sizeof(made));
        return;
    }
    raise_out_of_memory(call);
}
// Over the copy that the function has of its argument, which is written back when it returns.
static void _over(host_call_t *call, array_t<item_t> &to)
{
    const taking_t *taking = _taking(call);
    if (!assign(context_of(call), taking->program, type_spelled("[]test.item"), &to, &taking->state->items, sizeof(to)))
    {
        raise_out_of_memory(call);
    }
}

// The same into a copy that is taken before the function writes on through its other argument.
static void _past(host_call_t *call, array_t<item_t> &to, span_t<part_t> parts)
{
    parts.first[0].n += 1;
    _over(call, to);
    parts.first[0].n += 10;
}

static bool _offer(module_t test, const char *name, const char *signature, void (*called)(host_call_t *, void *), effect_t effect = effect_t::writes)
{
    const function_row_t row = {.name = name, .signature = signature, .parameters = nullptr, .parameter_count = 0, .results = nullptr, .result_count = 0, .called = called, .function_data = nullptr, .effect = effect, .traps = nullptr, .trap_count = 0};
    return add_function(test, &row);
}

static host_t *_host(test::context_t *context)
{
    host_t *host = create_host(context->allocator);
    module_t test = add_module(host, "test");
    const bool offered = add_type(test, "part", {field("n", &part_t::n), field("pad", &part_t::pad)}) && add_type(test, "item", {field("n", &item_t::n), field("pad", &item_t::pad), field("parts", &item_t::parts)}) &&
                         add_function(test, "keep", _keep, {.effect = effect_t::may_call_script, .traps = {}}) && add_function(test, "over", _over) && add_function(test, "past", _past) && _offer(test, "given", "function() []test.item", _given) &&
                         _offer(test, "written", "function(&mutable to []test.item)", _written) && _offer(test, "element", "function(&mutable to []test.item)", _element) && _offer(test, "array", "function() []test.item", _array) &&
                         _offer(test, "map", "function() [int: []test.item]", _map) &&
                         _offer(test, "inside", "function(&mutable to []test.part)", _inside, effect_t::may_call_script);
    if (!offered || !is_valid(host))
    {
        printf("%.*s\n", static_cast<int>(host_errors(host).length), host_errors(host).data);
    }
    PYCO_SCRIPT_CHECK(context, offered && is_valid(host));
    return host;
}

// The program: a function `run_<holding>_<what is called>` for each pair, which gives what `got` came to be, or 0 where
// the state itself was taken.
static bool _write(core::string_builder_t *out)
{
    bool written = core::append(out, core::text(TYPES));
    for (uint32_t holding = 0; holding < PYCO_SCRIPT_COUNT_OF(HOLDINGS) && written; holding++)
    {
        for (uint32_t given = 0; given < (holding < OF_ITEMS ? PYCO_SCRIPT_COUNT_OF(GIVEN) : 1) && written; given++)
        {
            const holding_t &held = HOLDINGS[holding];
            const bool lent = holding == OF_ITEMS - 1;
            char name[256] = {};
            snprintf(name, sizeof(name), lent ? "export run_%u_%u :: function(&mutable s state) int { return lent_%u(&mutable s.items[0]) }\n\nlent_%u :: function(&mutable x test.item) int {\n" : "export run_%u_%u :: function(&mutable s state) int {\n", holding, given, given, given);
            const bool calls = lent || held.after[0] != '\0';
            const char *const parts[] = {name, "    got := [item(0)]\n", lent ? "    x.n += 1\n    x.parts[0].n += 1\n        " : held.before, calls ? GIVEN[given] : "", lent ? "    x.n += 10\n    x.parts[0].n += 10\n" : held.after, "    return got[0].n + got[0].parts[0].n * 100\n}\n\n"};
            for (uint32_t part = 0; part < PYCO_SCRIPT_COUNT_OF(parts) && written; part++)
            {
                written = core::append(out, core::text(parts[part]));
            }
        }
    }
    return written;
}

static program_t *_compiled(test::context_t *context, host_t *host, const core::string_builder_t &text, bool unoptimized)
{
    compiler_t *compiler = create_compiler({.allocator = context->allocator});
    compile_options_t options = {.host = host};
    options.unoptimized = unoptimized;
    program_t *program = nullptr;
    if (compile_text(compiler, {.data = reinterpret_cast<const char *>(text.bytes.data), .length = text.bytes.count}, options, &program) != compiled_t::compiled)
    {
        printf("%.*s", static_cast<int>(diagnostics_text(compiler).length), diagnostics_text(compiler).data);
    }
    destroy(compiler);
    return program;
}

static int32_t _seen(context_t *running, const program_t *program, const state_t *state, uint32_t size)
{
    int32_t sees = -1;
    const argument_t values[] = {{.address = const_cast<state_t *>(state), .size = size, .kind = argument_kind_t::owned}, {.address = &sees, .size = sizeof(sees), .kind = argument_kind_t::value}};
    return call(running, find(program, "seen", "function(&s main.state) int"), values, 2) == call_status_t::returned ? sees : -1;
}

void what_a_host_takes_of_a_state_stays_as_it_was(test::context_t *context)
{
    // Every way of taking by every reference that the script holds, at both levels, and then with each request of the
    // run refused in turn: taken, it is what it was; refused, the run says so, and nothing stays allocated.
    host_t *host = _host(context);
    core::string_builder_t text = {.bytes = {.allocator = context->allocator}};
    PYCO_SCRIPT_REQUIRE(context, _write(&text));
    const host_type_t type = type_spelled("main.state");
    uint32_t refusals = 0;
    uint32_t runs = 0;
    for (uint32_t turn = 0; turn < 2 * PYCO_SCRIPT_COUNT_OF(HOLDINGS); turn++)
    {
        const uint32_t holding = turn / 2;
        const holding_t &held = HOLDINGS[holding];
        program_t *program = _compiled(context, host, text, turn % 2 == 0);
        PYCO_SCRIPT_REQUIRE(context, program != nullptr);
        const uint32_t size = layout_of(program, type).size;
        PYCO_SCRIPT_REQUIRE(context, size >= sizeof(array_t<item_t>) && size <= sizeof(state_t));
        const uint32_t ways = held.gives ? 1 : static_cast<uint32_t>(way_t::count);
        for (uint32_t way = 0; way < (holding < OF_ITEMS ? ways + PYCO_SCRIPT_COUNT_OF(GIVEN) - 1 : ways); way++)
        {
            const uint32_t given = way < ways ? 0 : way - ways + 1;
            char name[32];
            snprintf(name, sizeof(name), "run_%u_%u", holding, given);
            bool whole = false;
            for (uint32_t refused = 0; refused < 200 && !whole; refused++)
            {
                core::tracking_allocator_t tracking = {.parent = context->allocator};
                state_t state = {};
                taking_t taking = {.program = program, .state = &state, .kept = {}, .size = size, .way = given == 0 && !held.gives ? static_cast<way_t>(way) : way_t::count, .took = false};
                context_t *running = create_context({.allocator = core::allocator_of(&tracking), .user_data = &taking});
                state_t made = {};
                int32_t gave = 0;
                const argument_t making[] = {{.address = &made, .size = size, .kind = argument_kind_t::value}};
                const argument_t values[] = {{.address = &state, .size = size, .kind = argument_kind_t::owned}, {.address = &gave, .size = sizeof(gave), .kind = argument_kind_t::value}};
                bool right = call(running, find(program, "make", "function() main.state"), making, 1) == call_status_t::returned && copy(running, program, type, &state, &made, size);
                tracking.fail_at = refused == 0 ? 0 : core::allocation_count(&tracking) + refused;
                const call_status_t status = call(running, find(program, name, "function(&mutable s main.state) int"), values, 2);
                const bool reached = refused > 0 && tracking.fail_at <= core::allocation_count(&tracking);
                tracking.fail_at = 0;
                int32_t kept = -1;
                const bool got = given > 0 || held.gives;
                if (status == call_status_t::returned && (got || taking.took))
                {
                    kept = got ? gave : _seen(running, program, &taking.kept[0], size);
                    right = right && kept == held.kept && (got || taking.way != way_t::batched || _seen(running, program, &taking.kept[1], size) == held.kept) && _seen(running, program, &state, size) == held.left;
                }
                else
                {
                    right = right && reached;
                }
                right = destroy(running, program, type, &taking.kept[0], size) && destroy(running, program, type, &taking.kept[1], size) && destroy(running, program, type, &state, size) && right;
                destroy(running);
                right = right && core::live_count(&tracking) == 0 && core::error_count(&tracking) == 0;
                if (!right)
                {
                    printf("%s, %s, %s, request %u refused: status %u, kept %d, not %d\n", held.what, held.gives ? "its own copy" : given == 0 ? WAYS[way] : GIVEN[given], turn % 2 == 0 ? "unoptimized" : "optimized", refused, static_cast<uint32_t>(status), kept, held.kept);
                }
                PYCO_SCRIPT_CHECK(context, right);
                whole = refused > 0 && !reached;
                refusals += reached ? 1 : 0;
                runs++;
                core::destroy(&tracking);
            }
            PYCO_SCRIPT_CHECK(context, whole);
        }
        destroy(program);
    }
    printf("pyco-script-api-tests: %u runs that take of a state, %u with a request refused\n", runs, refusals);
    core::destroy(&text);
    destroy(host);
}

void what_no_reference_was_made_into_is_shared(test::context_t *context)
{
    // The price is paid where it is owed: a copy shares every array of a state that no reference was made into, inside
    // an entry too, and of any state outside one; one that the script has written by reference is made anew.
    host_t *host = _host(context);
    core::string_builder_t text = {.bytes = {.allocator = context->allocator}};
    PYCO_SCRIPT_REQUIRE(context, _write(&text));
    program_t *program = _compiled(context, host, text, false);
    PYCO_SCRIPT_REQUIRE(context, program != nullptr);
    const host_type_t type = type_spelled("main.state");
    const uint32_t size = layout_of(program, type).size;
    state_t state = {};
    taking_t taking = {.program = program, .state = &state, .kept = {}, .size = size, .way = way_t::copied, .took = false};
    context_t *running = create_context({.allocator = context->allocator, .user_data = &taking});
    state_t made = {};
    int32_t gave = 0;
    const argument_t making[] = {{.address = &made, .size = size, .kind = argument_kind_t::value}};
    const argument_t values[] = {{.address = &state, .size = size, .kind = argument_kind_t::owned}, {.address = &gave, .size = sizeof(gave), .kind = argument_kind_t::value}};
    PYCO_SCRIPT_CHECK(context, call(running, find(program, "make", "function() main.state"), making, 1) == call_status_t::returned && copy(running, program, type, &state, &made, size));
    const function_t read = find(program, "read", "function(&s main.state) int");
    // Read by an entry, whose host's function copies it; then written by reference, and copied inside one and outside.
    for (uint32_t step = 0; step < 3; step++)
    {
        taking.took = false;
        if (step == 1)
        {
            taking.took = true; // the run's own call takes nothing
            PYCO_SCRIPT_CHECK(context, call(running, find(program, "run_0_0", "function(&mutable s main.state) int"), values, 2) == call_status_t::returned);
            taking.took = false;
        }
        PYCO_SCRIPT_CHECK(context, step == 2 ? copy(running, program, type, &taking.kept[0], &state, size) : call(running, read, values, 2) == call_status_t::returned && taking.took);
        const bool shared = elements_of(taking.kept[0].items).first == elements_of(state.items).first;
        PYCO_SCRIPT_CHECK_EQUAL(context, shared, step != 1);
        PYCO_SCRIPT_CHECK(context, _seen(running, program, &taking.kept[0], size) == (step == 0 ? 0 : 1111));
        PYCO_SCRIPT_CHECK(context, destroy(running, program, type, &taking.kept[0], size));
    }
    PYCO_SCRIPT_CHECK(context, destroy(running, program, type, &state, size));
    destroy(running);
    destroy(program);
    core::destroy(&text);
    destroy(host);
}
