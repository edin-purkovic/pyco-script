// tests/api/event_tests.cpp - a host's events (docs/language/20, "Events and emit", plans/007-boundary 05-1): what a
// host may declare as one, by a row and by a line; that each reaches its function in the order it was emitted, beside a
// plain function's calls, in a loop, a `defer`, a batch, an entry inside another and before a trap; that a host which
// doesn't listen has its script do the same; what an event's function may not do; and that a program is held to them.

#include "cases.h"

#include <pyco-script/pyco_script.h>
#include <pyco-script/src/api/api.h>

#include <stdio.h>
#include <string.h>

using namespace pyco_script;

namespace
{
    struct node_t
    {
        uint64_t bits;
    };

    struct spot_t
    {
        vector2_t at;
        int32_t count;
    };

    // What a host was told in one run: a line for each call, `said` a function's and `heard` an event's.
    struct told_t
    {
        const program_t *program;
        char lines[8192];
        uint32_t length;
        uint32_t function; // the function's calls
        uint32_t events;
        call_status_t inner; // the last entry's a host's function started
        uint32_t wrong;      // what the event's function does that it may not: 0 for nothing
    };
} // namespace

static void _nothing(host_call_t *, void *)
{
}

// ---- what a host may declare ----------------------------------------------------------------------------------------

struct declaring_t
{
    test::context_t *context;
    host_t *host;
    uint32_t read; // how much of its refusals was read already
};

// Whether an event's row was refused in one line that is `expected`, whole.
static void _refuses(declaring_t *declaring, bool taken, const char *expected, int32_t line)
{
    const text_t errors = host_errors(declaring->host);
    const text_t said = {.data = errors.data + declaring->read, .length = errors.length - declaring->read};
    if (taken || said.length != strlen(expected) + 1 || memcmp(said.data, expected, said.length - 1) != 0 || said.data[said.length - 1] != '\n')
    {
        printf("%s: `%.*s`, not `%s`\n", taken ? "taken" : "refused", static_cast<int>(said.length), said.data, expected);
        test::fail_at(declaring->context, __FILE__, line, expected);
    }
    declaring->read = errors.length;
}
#define REFUSES(taken, expected) _refuses(&declaring, (taken), (expected), __LINE__)

static bool _event(module_t module, const char *name, const char *signature)
{
    const event_row_t row = {.name = name, .signature = signature, .parameters = nullptr, .parameter_count = 0, .received = _nothing, .function_data = nullptr};
    return add_event(module, &row);
}

static void _left(node_t)
{
}
static void _all(host_call_t *, bool, int32_t, float64_t, text_t, node_t, spot_t, vector3_t, array_t<string_t>, map_t<int32_t, string_t>, optional_t<int32_t>)
{
}

void a_host_declares_its_events(test::context_t *context)
{
    host_t *host = create_host(context->allocator);
    module_t scene = add_module(host, "scene");
    PYCO_SCRIPT_CHECK(context, add_handle<node_t>(scene, "node") && add_type(scene, "spot", {field("at", &spot_t::at), field("count", &spot_t::count)}));
    const host_trap_t lost = add_trap(scene, "lost");
    PYCO_SCRIPT_UNUSED(lost);
    // By rows and by lines, of every kind of value, and with no function for either.
    PYCO_SCRIPT_CHECK(context, _event(scene, "began", "function()") && _event(scene, "hit", "function(from scene.node, damage float, names []string)") && _event(scene, "seen", "function(text string, ages [string: int], at ?scene.spot)"));
    PYCO_SCRIPT_CHECK(context, add_event(scene, "left", _left) && add_event(scene, "all", _all) && add_event<void(int32_t, text_t)>(scene, "unheard"));
    const shared_type_t number = {.text = "int", .form = shared_form_t::written, .length = 0, .identity = nullptr, .element = nullptr, .value = nullptr};
    const parameter_row_t two[] = {{.name = "count", .type = number, .mode = parameter_mode_t::value}, {.name = nullptr, .type = number, .mode = parameter_mode_t::value}};
    const event_row_t parted = {.name = "parted", .signature = nullptr, .parameters = two, .parameter_count = 2, .received = nullptr, .function_data = nullptr};
    PYCO_SCRIPT_CHECK(context, add_event(scene, &parted) && is_valid(host));
    const text_t errors = host_errors(host);
    printf("%.*s", static_cast<int>(errors.length), errors.data);

    // An event takes values, gives nothing back, and has a name of its own beside the module's others.
    static const char ALONE[] = "an event takes each of its parameters by value, and none that is a span or a function";
    char said[200];
    declaring_t declaring = {.context = context, .host = host, .read = 0};
    REFUSES(_event(scene, "one", "function(count int) int"), "scene.one: it gives something back, and nothing is there to take it");
    static const char *const MODES[] = {"&", "&mutable "};
    for (const char *mode : MODES)
    {
        char signature[64];
        snprintf(signature, sizeof(signature), "function(near scene.node, %svalue string)", mode);
        snprintf(said, sizeof(said), "scene.one: the parameter `value`: %s", ALONE);
        REFUSES(_event(scene, "one", signature), said);
    }
    snprintf(said, sizeof(said), "scene.one: the parameter `values`: %s", ALONE);
    REFUSES(_event(scene, "one", "function(&values span[int])"), said);
    REFUSES(_event(scene, "one", "function(values span[int])"), said);
    snprintf(said, sizeof(said), "scene.one: the parameter `called`: %s", ALONE);
    REFUSES(_event(scene, "one", "function(called function(int) int)"), said);
    REFUSES(_event(scene, "one", "function(either int or bool)"), "scene.one: `function(either int or bool)` is no signature a host's function has: one is written `function(count int, &near scene.node) int`, each parameter's name before its type");
    const parameter_row_t written[] = {{.name = "count", .type = number, .mode = parameter_mode_t::mutable_reference}};
    snprintf(said, sizeof(said), "scene.one: the parameter `count`: %s", ALONE);
    const event_row_t row = {.name = "one", .signature = nullptr, .parameters = written, .parameter_count = 1, .received = _nothing, .function_data = nullptr};
    REFUSES(add_event(scene, &row), said);
    REFUSES(add_event(scene, nullptr), "scene: an event with no name: its row is null");
    REFUSES(_event(scene, nullptr, "function()"), "scene: an event with no name: a declaration needs one");
    REFUSES(_event(scene, "Left", "function()"), "scene.Left: its name is in lower case, as `max_speed`");
    REFUSES(_event(scene, "left", "function()"), "scene.left: it is declared already");
    REFUSES(add_function(scene, "left", _left), "scene.left: it is declared already");
    REFUSES(_event(scene, "one", "function(at scene.nowhere)"), "scene.one: `scene.nowhere` is no type of this host: declare it before what uses it");
    destroy(host);
}
#undef REFUSES

// ---- what reaches it ------------------------------------------------------------------------------------------------

static void _tell(host_call_t *call, const char *which, int32_t place, text_t text, const array_t<string_t> &names, const spot_t &spot)
{
    told_t *told = static_cast<told_t *>(user_data(call));
    const span_t<const string_t> all = elements_of(names);
    const text_t last = all.count > 0 ? text_of(all.first[all.count - 1]) : text_t{};
    told->length += static_cast<uint32_t>(snprintf(told->lines + told->length, sizeof(told->lines) - told->length, "%s %d %.*s %u %.*s %g %d\n", which, place, static_cast<int>(text.length), text.data, all.count, static_cast<int>(last.length), last.data,
                                                   static_cast<double>(spot.at.y), spot.count));
}

static void _said(host_call_t *call, int32_t place, text_t text, array_t<string_t> names, spot_t spot)
{
    static_cast<told_t *>(user_data(call))->function++;
    _tell(call, "said", place, text, names, spot);
}

static void _heard(host_call_t *call, int32_t place, text_t text, array_t<string_t> names, spot_t spot)
{
    static_cast<told_t *>(user_data(call))->events++;
    _tell(call, "heard", place, text, names, spot);
}

// `within(place)`: the script's `inside`, called before this one returns.
static void _within(host_call_t *call, int32_t place)
{
    told_t *told = static_cast<told_t *>(user_data(call));
    told->inner = pyco_script::call(context_of(call), find_entry<void(int32_t)>(told->program, "inside"), place);
}

static const char TELLING[] = R"(import scene

both :: function(place int, text string, names []string) {
    spot := scene.spot { .at = vec2(0.5, float(place)), .count = place * 2 }
    scene.said(place, text, names, spot)
    emit scene.heard(place, text, names, spot)
}

inside :: function(place int) {
    defer { both(place + 1, "inside, at its end", []string{}) }
    both(place, "inside", ["one"])
}

export told :: function(n int) int {
    names := ["first", "n {n}"]
    both(1, "plain", names)
    names.push("after")
    for round in 0 ..< n {
        if round == 1 { continue }
        both(10 + round, "round {round}", names)
    }
    {
        defer {
            both(20, "deferred last", names)
        }
        defer { both(21, "deferred first", []string{}) }
        names[0] = "written over"
        both(22, "in the block", names)
    }
    scene.within(30)
    match n % 2 {
        0 => both(40, "even", []string{})
        _ => both(41, "odd", []string{})
    }
    return names.length()
}

export stepped :: function(id int, name string, &mutable count int) {
    both(id, name, ["of {id}"])
    if id == 2 { scene.within(100) }
    count += 1
}

export ending :: function(n int) int {
    both(1, "before", []string{})
    held := 10 / n
    both(2, "after", []string{})
    return held
}

counted :: function(&mutable calls int, text string) string {
    calls += 1
    return text
}

export unheard :: function() int {
    calls := 0
    emit scene.unheard(calls, counted(&mutable calls, "a"))
    emit scene.unheard(calls + 1, counted(&mutable calls, "b{calls}"))
    return calls
}
)";

static program_t *_compiled(test::context_t *context, host_t *host, const char *text, bool unoptimized)
{
    program_t *program = nullptr;
    compiler_t *compiler = create_compiler({.allocator = context->allocator});
    compile_options_t options = {.host = host};
    options.unoptimized = unoptimized;
    if (compile_text(compiler, {.data = text, .length = static_cast<uint32_t>(strlen(text))}, options, &program) != compiled_t::compiled)
    {
        printf("%.*s%.*s", static_cast<int>(diagnostics_text(compiler).length), diagnostics_text(compiler).data, static_cast<int>(fault(compiler).length), fault(compiler).data);
    }
    destroy(compiler);
    return program;
}

// Whether each event was told what the function called just before it was, `pairs` of them.
static bool _paired(const told_t &told, uint32_t pairs)
{
    bool right = told.function == pairs && told.events == pairs;
    const char *at = told.lines;
    for (uint32_t pair = 0; pair < pairs && right; pair++)
    {
        const char *end = strchr(at, '\n');
        const char *next = end != nullptr ? strchr(end + 1, '\n') : nullptr;
        right = next != nullptr && strncmp(at, "said ", 5) == 0 && strncmp(end + 1, "heard ", 6) == 0 && end - (at + 5) == next - (end + 7) && memcmp(at + 5, end + 7, static_cast<size_t>(end - (at + 5))) == 0;
        at = next != nullptr ? next + 1 : at;
    }
    right = right && *at == 0;
    if (!right)
    {
        printf("%u calls and %u events, of %u pairs:\n%s", told.function, told.events, pairs, told.lines);
    }
    return right;
}

void an_event_is_told_in_its_order(test::context_t *context)
{
    host_t *host = create_host(context->allocator);
    module_t scene = add_module(host, "scene");
    PYCO_SCRIPT_CHECK(context, add_type(scene, "spot", {field("at", &spot_t::at), field("count", &spot_t::count)}) && add_function(scene, "said", _said) && add_event(scene, "heard", _heard) &&
                                   add_function(scene, "within", _within, {.effect = effect_t::may_call_script, .traps = {}}) && add_event<void(int32_t, text_t)>(scene, "unheard") && is_valid(host));
    // The places each run comes to, in their order.
    static const int32_t TOLD[] = {1, 10, 12, 13, 22, 21, 20, 30, 31, 40};
    static const int32_t STEPPED[] = {0, 1, 2, 100, 101, 3};
    for (uint32_t which = 0; which < 4; which++) // each level, the stacks still and moved at every call
    {
        program_t *program = _compiled(context, host, TELLING, which < 2);
        PYCO_SCRIPT_REQUIRE(context, program != nullptr);
        core::tracking_allocator_t tracking = {.parent = context->allocator};
        static told_t told;
        told = {.program = program, .lines = {}, .length = 0, .function = 0, .events = 0, .inner = call_status_t::none, .wrong = 0};
        context_t *running = create_context({.allocator = core::allocator_of(&tracking), .user_data = &told});
        running->machine.relocate_at_every_call = which % 2 == 1;
        int32_t gave = 0;
        PYCO_SCRIPT_CHECK(context, call(running, find_entry<int32_t(int32_t)>(program, "told"), &gave, 4) == call_status_t::returned && gave == 3 && told.inner == call_status_t::returned && _paired(told, PYCO_SCRIPT_COUNT_OF(TOLD)));
        const char *at = told.lines;
        for (int32_t place : TOLD)
        {
            char wanted[24];
            snprintf(wanted, sizeof(wanted), "said %d ", place);
            const char *heard = strstr(at, "heard ");
            PYCO_SCRIPT_CHECK(context, strncmp(at, wanted, strlen(wanted)) == 0 && heard != nullptr);
            at = heard != nullptr ? strchr(heard, '\n') + 1 : at;
        }
        // One element after another, the events of an entry inside one among them.
        told = {.program = program, .lines = {}, .length = 0, .function = 0, .events = 0, .inner = call_status_t::none, .wrong = 0};
        const int32_t ids[4] = {0, 1, 2, 3};
        const text_t names[4] = {{.data = "a", .length = 1}, {.data = "", .length = 0}, {.data = "third", .length = 5}, {.data = "d", .length = 1}};
        int32_t count = 0;
        PYCO_SCRIPT_CHECK(context, run_batch(running, find_entry<void(int32_t, text_t, int32_t &)>(program, "stepped"), each(ids), each(names), count) == call_status_t::returned && count == 4 && _paired(told, PYCO_SCRIPT_COUNT_OF(STEPPED)));
        at = told.lines;
        for (int32_t place : STEPPED)
        {
            char wanted[24];
            snprintf(wanted, sizeof(wanted), "said %d ", place);
            const char *heard = strstr(at, "heard ");
            PYCO_SCRIPT_CHECK(context, strncmp(at, wanted, strlen(wanted)) == 0 && heard != nullptr);
            at = heard != nullptr ? strchr(heard, '\n') + 1 : at;
        }
        // What was told before a trap stands (05's T1).
        told = {.program = program, .lines = {}, .length = 0, .function = 0, .events = 0, .inner = call_status_t::none, .wrong = 0};
        PYCO_SCRIPT_CHECK(context, call(running, find_entry<int32_t(int32_t)>(program, "ending"), &gave, 0) == call_status_t::trapped && trap(running).kind == trap_kind_t::division_by_zero && _paired(told, 1));
        // A host that doesn't listen: the arguments are worked out all the same.
        PYCO_SCRIPT_CHECK(context, call(running, find_entry<int32_t()>(program, "unheard"), &gave) == call_status_t::returned && gave == 2);
        destroy(running);
        PYCO_SCRIPT_CHECK(context, core::live_count(&tracking) == 0 && core::error_count(&tracking) == 0);
        core::destroy(&tracking);
        destroy(program);
    }
    destroy(host);
}

// ---- what its function may not do -----------------------------------------------------------------------------------

static host_trap_t _lost;

static void _breaking(host_call_t *call, int32_t wrong)
{
    told_t *told = static_cast<told_t *>(user_data(call));
    string_t made = {};
    switch (wrong)
    {
    case 1:
        told->inner = pyco_script::call(context_of(call), find_entry<void()>(told->program, "quiet"));
        break;
    case 2:
        raise(call, _lost);
        break;
    case 3:
        if (!make_text(call, {.data = "a text of its own, made to be let go", .length = 36}, &made))
        {
            raise_out_of_memory(call);
        }
        break;
    default:
        break;
    }
    told->events++;
}

void an_event_starts_nothing_and_raises_nothing(test::context_t *context)
{
    host_t *host = create_host(context->allocator);
    module_t scene = add_module(host, "scene");
    _lost = add_trap(scene, "lost");
    PYCO_SCRIPT_CHECK(context, add_event(scene, "broken", _breaking) && is_valid(host));
    program_t *program = _compiled(context, host, "import scene\n\nexport quiet :: function() {\n}\n\nexport run :: function(wrong int) int {\n    text := \"{wrong}\"\n    emit scene.broken(wrong)\n    return text.length()\n}\n", false);
    PYCO_SCRIPT_REQUIRE(context, program != nullptr);
    static const char *const SAID[] = {"", "scene.broken called a script's function on the context that was running it, which an event never may", "scene.broken raised a trap its declaration doesn't name"};
    static told_t told;
    told = {.program = program, .lines = {}, .length = 0, .function = 0, .events = 0, .inner = call_status_t::none, .wrong = 0};
    context_t *running = create_context({.allocator = context->allocator, .user_data = &told});
    const entry_t<int32_t(int32_t)> run = find_entry<int32_t(int32_t)>(program, "run");
    for (int32_t wrong = 0; wrong < 3; wrong++)
    {
        int32_t gave = 0;
        const call_status_t status = call(running, run, &gave, wrong);
        PYCO_SCRIPT_CHECK(context, status == (wrong == 0 ? call_status_t::returned : call_status_t::broken_promise) && gave == (wrong == 0 ? 1 : 0) && told.events == static_cast<uint32_t>(wrong) + 1);
        if (wrong > 0 && !same_text(trap_message(running), SAID[wrong]))
        {
            printf("%.*s\n", static_cast<int>(trap_message(running).length), trap_message(running).data);
        }
        PYCO_SCRIPT_CHECK(context, wrong == 0 || (same_text(trap_message(running), SAID[wrong]) && trap(running).position.line == 8));
    }
    PYCO_SCRIPT_CHECK(context, told.inner == call_status_t::busy);
    // Each allocation of a run refused in turn: one its function asked for ends the entry `out_of_memory`, as any
    // function's of the host's does.
    uint32_t ended = 0;
    for (uint64_t refused = 1; refused < 60; refused++)
    {
        core::tracking_allocator_t tracking = {.parent = context->allocator, .fail_at = refused};
        int32_t gave = 0;
        const call_options_t options = {.run_allocator = core::allocator_of(&tracking), .step_budget = 0};
        const call_status_t status = call(running, options, run, &gave, 3);
        const bool reached = core::refused_count(&tracking) > 0;
        const bool right = reached ? status == call_status_t::trapped && trap(running).kind == trap_kind_t::out_of_memory && trap(running).position.line >= 7 : status == call_status_t::returned && gave == 1;
        if (!right)
        {
            printf("allocation %llu refused: status %u, trap %u, gave %d\n", static_cast<unsigned long long>(refused), static_cast<uint32_t>(status), static_cast<uint32_t>(trap(running).kind), gave);
        }
        PYCO_SCRIPT_CHECK(context, right && core::live_count(&tracking) == 0 && core::error_count(&tracking) == 0);
        ended += reached ? 1 : 0;
        core::destroy(&tracking);
        if (!reached)
        {
            break;
        }
    }
    printf("pyco-script-api-tests: an event out of memory: %u runs ended by it\n", ended);
    PYCO_SCRIPT_CHECK(context, ended >= 2);
    destroy(running);
    destroy(program);
    destroy(host);
}

// ---- a program and another host -------------------------------------------------------------------------------------

void a_program_is_held_to_its_hosts_events(test::context_t *context)
{
    // An event and a function are two things (D18), whatever their signatures; what the program doesn't emit is none.
    struct other_t
    {
        const char *event; // its signature, or null for a function of the same
        const char *function;
        const char *said;
    };
    static const other_t OTHERS[] = {
        {"function(count int, name string)", nullptr, ""},
        {nullptr, "function(count int, name string)", "scene.told: it is an event, and a function in this host"},
        {"function(count int64, name string)", nullptr, "scene.told: it is `function(int, string)`, and `function(count int64, name string)` in this host"},
        {nullptr, nullptr, "scene.told: this host declares no such function"},
    };
    program_t *programs[2] = {};
    for (uint32_t which = 0; which < 2; which++) // the event, and a function called where it was emitted
    {
        host_t *host = create_host(context->allocator);
        module_t scene = add_module(host, "scene");
        const function_row_t row = {.name = "told", .signature = OTHERS[0].event, .called = _nothing, .effect = effect_t::writes};
        PYCO_SCRIPT_CHECK(context, (which == 0 ? _event(scene, "told", OTHERS[0].event) : add_function(scene, &row)) && _event(scene, "unused", "function()") && is_valid(host));
        programs[which] = _compiled(context, host, which == 0 ? "import scene\n\nexport run :: function() {\n    emit scene.told(1, \"a\")\n}\n" : "import scene\n\nexport run :: function() {\n    scene.told(1, \"a\")\n}\n", false);
        PYCO_SCRIPT_REQUIRE(context, programs[which] != nullptr);
        destroy(host);
    }
    for (uint32_t which = 0; which <= PYCO_SCRIPT_COUNT_OF(OTHERS); which++)
    {
        const bool turned = which == PYCO_SCRIPT_COUNT_OF(OTHERS); // the function's program, and a host whose is an event
        const other_t &other = OTHERS[turned ? 0 : which];
        host_t *host = create_host(context->allocator);
        module_t scene = add_module(host, "scene");
        const function_row_t row = {.name = "told", .signature = other.function, .called = _nothing, .effect = effect_t::writes};
        PYCO_SCRIPT_CHECK(context, (other.event == nullptr || _event(scene, "told", other.event)) && (other.function == nullptr || add_function(scene, &row)) && is_valid(host));
        host::close(&host->registry);
        const host::declarations_t declared = host::declarations(&host->registry);
        core::string_builder_t difference = {.bytes = {.allocator = context->allocator}};
        const host::held_t held = host::held_against(&programs[turned ? 1 : 0]->verified, &declared, context->allocator, &difference);
        const char *said = turned ? "scene.told: it is a function, and an event in this host" : other.said;
        const bool right = held == (said[0] == 0 ? host::held_t::alike : host::held_t::different) && core::equal(core::view(&difference), core::text(said));
        if (!right)
        {
            printf("host %u: held %u, `%.*s`\n", which, static_cast<uint32_t>(held), static_cast<int>(difference.bytes.count), difference.bytes.data);
        }
        PYCO_SCRIPT_CHECK(context, right);
        core::destroy(&difference.bytes);
        destroy(host);
    }
    destroy(programs[0]);
    destroy(programs[1]);
}
