// tests/api/nested_tests.cpp - an entry inside an entry (docs/language/20, "Nested entries", plans/007-boundary 03-1):
// a host's function that a script called starts another entry on the same context, and each way that one can end, what
// it leaves for its host function to read, and what the entry it stood in then does.

#include "cases.h"

#include <pyco-script/pyco_script.h>
#include <pyco-script/src/api/api.h>

#include <stdio.h>
#include <string.h>

using namespace pyco_script;

namespace
{
    // What the host's functions below use: the programs they enter, what the last nested entry told them, and what they
    // do with one that trapped.
    struct nest_t
    {
        const program_t *program;
        const program_t *other;
        host_trap_t lost;
        call_status_t ended;
        uint32_t frames;
        uint32_t line;
        uint32_t deepest; // how many entries stood at the most, the outermost counted
        uint32_t standing;
        uint32_t refused; // how many never began, past the depth or the 16: each one frame, of the function asked for
        uintptr_t shallow; // where the thread's stack stood in the outermost entry's call, and in the deepest
        uintptr_t deep;
        char name[32];
        char message[160];
        char function[32]; // where it trapped
    };

    // One entry of the table below: which function, with what, and how it ends.
    struct ending_t
    {
        const char *entry;
        int32_t given;
        call_status_t status;
        int32_t gives;      // of one that returned
        const char *trap;   // of one that trapped, its name
        const char *inside; // the last nested entry's trap, empty for none
        uint32_t frames;    // and its frames
        uint32_t line;      // where it trapped, in its own program's text
        const char *message;
    };
} // namespace

static nest_t *_nest(host_call_t *call)
{
    return static_cast<nest_t *>(user_data(call));
}

static text_t _text(const char *text)
{
    return {.data = text, .length = static_cast<uint32_t>(strlen(text))};
}

// An entry of `program` by its name, of one int each way, started inside the call: its result, or 0 with its report
// kept.
static int32_t _entered(host_call_t *call, const program_t *program, const char *name, int32_t given, uint64_t step_budget = 0)
{
    nest_t *nest = _nest(call);
    context_t *context = context_of(call);
    function_t entry = find(program, name, "function(n int) int");
    int32_t result = 0;
    const argument_t values[] = {{.address = &given, .size = sizeof(given), .kind = argument_kind_t::value}, {.address = &result, .size = sizeof(result), .kind = argument_kind_t::value}};
    nest->standing++;
    if (nest->standing + 1 > nest->deepest)
    {
        nest->deepest = nest->standing + 1;
        nest->deep = reinterpret_cast<uintptr_t>(&result);
        nest->shallow = nest->standing == 1 ? nest->deep : nest->shallow;
    }
    nest->ended = pyco_script::call(context, entry, values, 2, {.run_allocator = nullptr, .step_budget = step_budget});
    nest->standing--;
    nest->frames = trap_frame_count(context);
    nest->line = trap(context).position.line;
    text_t trapped = trap(context).name;
    text_t message = trap_message(context);
    text_t function = trap(context).function;
    snprintf(nest->function, sizeof(nest->function), "%.*s", static_cast<int>(function.length), function.data);
    snprintf(nest->name, sizeof(nest->name), "%.*s", static_cast<int>(trapped.length), trapped.data);
    snprintf(nest->message, sizeof(nest->message), "%.*s", static_cast<int>(message.length), message.data);
    bool named = strcmp(nest->name, "stack_overflow") == 0 && nest->frames == 1 && strcmp(nest->function, name) == 0;
    nest->refused += nest->ended == call_status_t::trapped && named ? 1 : 0;
    return nest->ended == call_status_t::returned ? result : 0;
}

// `again(n int) int`: the program's `step` entered with `n`; -1 for one that trapped.
static int32_t _again(host_call_t *call, int32_t n)
{
    int32_t gave = _entered(call, _nest(call)->program, "step", n);
    return _nest(call)->ended == call_status_t::returned ? gave : -1;
}

// `or_lost(n int) int`: `bad` entered, and its trap made the host's own.
static int32_t _or_lost(host_call_t *call, int32_t n)
{
    int32_t gave = _entered(call, _nest(call)->program, "bad", n);
    if (_nest(call)->ended != call_status_t::returned)
    {
        raise(call, _nest(call)->lost);
    }
    return gave;
}

// `tried(n int) int`: `bad` entered twice, the first time to trap; what the second gives, and the first's line.
static int32_t _tried(host_call_t *call, int32_t n)
{
    _entered(call, _nest(call)->program, "bad", n);
    int32_t line = static_cast<int32_t>(_nest(call)->line);
    return _entered(call, _nest(call)->program, "step", 0) + line * 1000;
}

// `elsewhere(n int) int`: the other program's `step`, whose own constants, types and strings are its own.
static int32_t _elsewhere(host_call_t *call, int32_t n)
{
    return _entered(call, _nest(call)->other, "step", n);
}

// `bounded(steps int) int`: `forever` entered with a budget of its own, whose steps aren't the outer's.
static int32_t _bounded(host_call_t *call, int32_t steps)
{
    _entered(call, _nest(call)->program, "forever", 0, static_cast<uint64_t>(steps));
    return _nest(call)->ended == call_status_t::trapped ? 1 : 0;
}

// `unbounded(n int) int`: `forever` entered with none, so it counts on in the one it stands in.
static int32_t _unbounded(host_call_t *call, int32_t n)
{
    _entered(call, _nest(call)->program, "forever", n);
    return 1;
}

// `stopped(n int) int`: the context told to stop, and then an entry.
static int32_t _stopped(host_call_t *call, int32_t n)
{
    interrupt(context_of(call));
    _entered(call, _nest(call)->program, "step", n);
    return 1;
}

// `unknown(n int) int`: an entry the program has none of.
static int32_t _unknown(host_call_t *call, int32_t n)
{
    _entered(call, _nest(call)->program, "nowhere", n);
    return _nest(call)->ended == call_status_t::mismatched ? 5 : 6;
}

// `elsewhere_bad(n int) int`: the other program's `bad`, whose trap is told by its own names and lines.
static int32_t _elsewhere_bad(host_call_t *call, int32_t n)
{
    _entered(call, _nest(call)->other, "bad", n);
    return strcmp(_nest(call)->function, "worse") == 0 && _nest(call)->ended == call_status_t::trapped ? 7 : 8;
}

// `breaking(n int) int`: `undeclared` entered, whose host's function breaks its promise: that entry's end alone.
static int32_t _breaking(host_call_t *call, int32_t n)
{
    _entered(call, _nest(call)->program, "undeclared", n);
    return _nest(call)->ended == call_status_t::broken_promise ? 8 : 9;
}

// `undeclared(n int) int`: the same as `again`, of a function that doesn't say it may.
static int32_t _undeclared(host_call_t *call, int32_t n)
{
    return _entered(call, _nest(call)->program, "step", n);
}

static host_t *_host(test::context_t *context, nest_t *nest)
{
    host_t *host = create_host(context->allocator);
    module_t nested = add_module(host, "nested");
    nest->lost = add_trap(nested, "lost");
    const function_options_t enters = {.effect = effect_t::may_call_script, .traps = {}};
    bool offered = add_function(nested, "again", _again, enters) && add_function(nested, "or_lost", _or_lost, {.effect = effect_t::may_call_script, .traps = {.first = &nest->lost, .count = 1, .stride = 0}}) &&
                   add_function(nested, "tried", _tried, enters) && add_function(nested, "elsewhere", _elsewhere, enters) && add_function(nested, "bounded", _bounded, enters) && add_function(nested, "unbounded", _unbounded, enters) &&
                   add_function(nested, "stopped", _stopped, enters) && add_function(nested, "unknown", _unknown, enters) && add_function(nested, "undeclared", _undeclared) && add_function(nested, "elsewhere_bad", _elsewhere_bad, enters) &&
                   add_function(nested, "breaking", _breaking, enters);
    text_t errors = host_errors(host);
    printf("%.*s", static_cast<int>(errors.length), errors.data);
    PYCO_SCRIPT_CHECK(context, offered && is_valid(host));
    return host;
}

static program_t *_compiled(test::context_t *context, host_t *host, const char *text, bool unoptimized, bool work_budgets = false)
{
    compiler_t *compiler = create_compiler();
    program_t *program = nullptr;
    compile_options_t options = {.host = host};
    options.unoptimized = unoptimized;
    options.work_budgets = work_budgets;
    compiled_t compiled = compile_text(compiler, _text(text), options, &program);
    text_t listed = diagnostics_text(compiler);
    printf("%.*s", static_cast<int>(listed.length), listed.data);
    PYCO_SCRIPT_CHECK(context, compiled == compiled_t::compiled);
    destroy(compiler);
    return program;
}

static const char *const TEXT = R"(import nested

export step :: function(n int) int {
    held := "held at {n}"
    if n <= 0 {
        return held.length()
    }
    many := [held, "and {held}"]
    inner := nested.again(n - 1)
    return if inner < 0 then inner else inner + many[1].length() * 100
}

export bad :: function(n int) int {
    held := ["one {n}", "two"]
    return deeper(held, n)
}

deeper :: function(held []string, n int) int {
    assert(n < 0, "too deep: {held[0]}")
    return n
}

export forever :: function(n int) int {
    count := n
    while {
        count = (count + 1) % 7
    }
}

export lost :: function(n int) int {
    kept := "kept {n}"
    given := nested.or_lost(n)
    return given + kept.length()
}

export tried :: function(n int) int { return nested.tried(n) }
export elsewhere :: function(n int) int {
    kept := ["mine {n}"]
    return nested.elsewhere(n) * 100 + kept[0].length()
}
export bounded :: function(n int) int {
    sum := 0
    for index in 0 ..< 5 {
        sum += nested.bounded(n) + index
    }
    return sum
}
export unbounded :: function(n int) int { return nested.unbounded(n) + 1 }
export spent :: function(n int) int {
    given := nested.unbounded(n)
    for index in 0 ..< 3 {
        given += index
    }
    return given
}
export stopped :: function(n int) int {
    given := nested.stopped(n)
    for index in 0 ..< 3 {
        given += index
    }
    return given
}
export unknown :: function(n int) int { return nested.unknown(n) }
export undeclared :: function(n int) int { return nested.undeclared(n) }
export elsewhere_bad :: function(n int) int { return nested.elsewhere_bad(n) * 10 }
export breaking :: function(n int) int { return nested.breaking(n) * 10 }
export after :: function(n int) int { return n + 1 }
)";

static const char *const OTHER = "names :: struct { all []string, count int }\n\nexport step :: function(n int) int {\n    made := names { .all = [\"other {n}\", \"x\", \"yy\"], .count = n }\n    return made.all.length() * 10 + made.all[0].length() + made.count\n}\n\n\nexport bad :: function(n int) int {\n    return worse([n, 2])\n}\n\nworse :: function(many []int) int {\n    return many[many.length() + 1]\n}\n";

static bool _ends(test::context_t *context, context_t *running, const program_t *program, nest_t *nest, const ending_t &ending, const allocator_t *allocator, bool *refused)
{
    static const parameter_t NUMBER = {.type = value_type_t::int32, .mode = parameter_mode_t::value};
    static const value_type_t GIVES = value_type_t::int32;
    PYCO_SCRIPT_UNUSED(context);
    function_t entry = find(program, _text(ending.entry), {.parameters = &NUMBER, .parameter_count = 1, .results = &GIVES, .result_count = 1});
    const value_t argument = {.type = value_type_t::int32, .as = {.int32 = ending.given}};
    value_t result = {};
    nest->name[0] = 0;
    nest->message[0] = 0;
    nest->frames = 0;
    nest->line = 0;
    call_status_t status = call(running, entry, &argument, 1, &result, 1, {.run_allocator = allocator, .step_budget = 0});
    text_t named = trap(running).name;
    if (refused != nullptr && *refused)
    {
        return true;
    }
    bool right = status == ending.status && (status != call_status_t::returned || result.as.int32 == ending.gives) && named.length == strlen(ending.trap) && memcmp(named.data, ending.trap, named.length) == 0 &&
                 strcmp(nest->name, ending.inside) == 0 && nest->frames == ending.frames && nest->line == ending.line && strcmp(nest->message, ending.message) == 0;
    if (!right)
    {
        text_t message = trap_message(running);
        printf("%s(%d): status %u, gives %d, trap `%.*s` %.*s; inside `%s` at %u, %u frames, `%s`\n", ending.entry, ending.given, static_cast<uint32_t>(status), result.as.int32, static_cast<int>(named.length), named.data, static_cast<int>(message.length), message.data, nest->name, nest->line, nest->frames, nest->message);
    }
    return right;
}

void an_entry_stands_inside_another(test::context_t *context)
{
    nest_t nest = {};
    host_t *host = _host(context, &nest);
    // `step`'s text at each depth is "held at n", 9 bytes and 10 past 9, and "and " before it.
    const ending_t ENDINGS[] = {
        {"step", 0, call_status_t::returned, 9, "", "", 0, 0, ""},
        {"step", 1, call_status_t::returned, 1309, "", "", 0, 0, ""},
        {"step", 5, call_status_t::returned, 6509, "", "", 0, 0, ""},
        {"tried", 3, call_status_t::returned, 19009, "", "", 0, 0, ""},
        {"lost", 3, call_status_t::trapped, 0, "nested.lost", "assertion_failed", 2, 19, "too deep: one 3"},
        {"lost", -2, call_status_t::returned, 5, "", "", 0, 0, ""},
        {"elsewhere", 4, call_status_t::returned, 4106, "", "", 0, 0, ""},
        {"bounded", 2000, call_status_t::returned, 15, "", "budget_exhausted", 1, 25, "its step budget of 2,000 ran out"}, // more steps in all than the outer's own budget
        {"unbounded", 2, call_status_t::returned, 2, "", "budget_exhausted", 1, 25, "its step budget of 5,000 ran out"}, // with no step left to take
        {"spent", 2, call_status_t::trapped, 0, "budget_exhausted", "budget_exhausted", 1, 25, "its step budget of 5,000 ran out"},
        {"stopped", 2, call_status_t::trapped, 0, "budget_exhausted", "budget_exhausted", 1, 3, "it was interrupted"},
        {"after", 6, call_status_t::returned, 7, "", "", 0, 0, ""},
        {"unknown", 2, call_status_t::returned, 5, "", "", 0, 0, "the handle names no function: `find` gave none"},
        {"undeclared", 2, call_status_t::broken_promise, 0, "broken_promise", "", 0, 0, ""},
        {"after", 7, call_status_t::returned, 8, "", "", 0, 0, ""},
        {"elsewhere_bad", 2, call_status_t::returned, 70, "", "index_out_of_bounds", 2, 14, ""},
        {"breaking", 2, call_status_t::returned, 80, "", "broken_promise", 1, 64, "nested.undeclared called a script's function on the context that was running it, and isn't declared to"},
        {"after", 8, call_status_t::returned, 9, "", "", 0, 0, ""},
    };
    uint32_t refusals = 0;
    uint64_t stack = 0;
    for (uint32_t which = 0; which < 8; which++) // each level, the stacks still and moved at every call, its work counted or not
    {
        const bool counted = (which & 4) != 0;
        program_t *program = _compiled(context, host, TEXT, (which & 1) != 0, counted);
        program_t *other = _compiled(context, host, OTHER, (which & 1) != 0, counted);
        PYCO_SCRIPT_REQUIRE(context, program != nullptr && other != nullptr);
        nest.program = program;
        nest.other = other;
        context_t *running = create_context({.allocator = context->allocator, .recursion_limit = 64, .step_budget = 5000, .work_budget = counted ? 10000000u : 0u, .register_capacity = 1, .user_data = &nest});
        PYCO_SCRIPT_REQUIRE(context, running != nullptr);
        running->machine.relocate_at_every_call = (which & 2) != 0;
        for (const ending_t &ending : ENDINGS)
        {
            PYCO_SCRIPT_CHECK(context, _ends(context, running, program, &nest, ending, nullptr, nullptr));
            const spent_t cost = spent(running);
            PYCO_SCRIPT_CHECK(context, cost.steps > 0 && cost.work_counted == counted && (cost.work > cost.steps) == counted);
        }
        // How deep they nest: the entry past the limit traps before it runs, and those it stands in go on.
        const ending_t DEEPEST = {"step", 40, call_status_t::returned, -1, "", "", 0, 0, ""};
        nest.deepest = 0;
        nest.refused = 0;
        PYCO_SCRIPT_CHECK(context, _ends(context, running, program, &nest, DEEPEST, nullptr, nullptr) && nest.deepest == VM_NESTED_ENTRIES + 1 && nest.refused == 1);
        stack = (nest.shallow - nest.deep) / (nest.deepest - 2);
        // And past the context's own depth, which an entry's frames and its host's calls' entries share: `step` is one
        // level and starts one, so the seventh is refused.
        context_t *shallow = create_context({.allocator = context->allocator, .recursion_limit = 6, .step_budget = 5000, .register_capacity = 0, .user_data = &nest});
        PYCO_SCRIPT_REQUIRE(context, shallow != nullptr);
        nest.deepest = 0;
        nest.refused = 0;
        PYCO_SCRIPT_CHECK(context, _ends(context, shallow, program, &nest, DEEPEST, nullptr, nullptr) && nest.deepest == 7 && nest.refused == 1);
        PYCO_SCRIPT_CHECK(context, _ends(context, shallow, program, &nest, ENDINGS[2], nullptr, nullptr)); // six fit
        destroy(shallow);
        // Each allocation of a run refused in turn: whatever ends where, nothing is left and nothing given back twice.
        const char *const ENTRIES[] = {"step", "lost", "tried", "elsewhere"};
        for (const char *entry : ENTRIES)
        {
            for (uint64_t at = 1; at < 200; at++)
            {
                core::tracking_allocator_t tracking = {.parent = context->allocator, .fail_at = at};
                const ending_t any = {entry, 4, call_status_t::none, 0, "", "", 0, 0, ""};
                bool refused = true;
                PYCO_SCRIPT_UNUSED(_ends(context, running, program, &nest, any, core::allocator_of(&tracking), &refused));
                bool reached = core::refused_count(&tracking) > 0;
                PYCO_SCRIPT_CHECK(context, core::live_count(&tracking) == 0 && core::error_count(&tracking) == 0);
                core::destroy(&tracking);
                refusals += reached ? 1 : 0;
                if (!reached)
                {
                    break;
                }
            }
        }
        destroy(running);
        destroy(program);
        destroy(other);
    }
    printf("pyco-script-api-tests: entries inside entries: %u allocations refused in turn; %llu bytes of the thread's stack a level\n", refusals, static_cast<unsigned long long>(stack));
    PYCO_SCRIPT_CHECK(context, refusals > 40);
    destroy(host);
}

// ---- texts given to an entry inside another (AQ734)
// ------------------------------------------------------------------

namespace
{
    struct texted_t
    {
        const program_t *program;
        char joined[32];
        int32_t total;
        call_status_t called;
        call_status_t ran;
        char each[64];
        call_status_t spanned;
    };
} // namespace

template <typename type> static argument_t _of(const type *value, argument_kind_t kind = argument_kind_t::value)
{
    return {.address = value, .size = static_cast<uint32_t>(sizeof(type)), .kind = kind};
}

static void _texted(host_call_t *call)
{
    texted_t *texted = static_cast<texted_t *>(user_data(call));
    context_t *context = context_of(call);
    const text_t first = _text("one");
    const text_t second = _text("three");
    string_t joined = {};
    const argument_t values[] = {_of(&first, argument_kind_t::text), _of(&second, argument_kind_t::text), _of(&joined)};
    texted->called = pyco_script::call(context, find(texted->program, "joined", "function(a string, &b string) string"), values, 3);
    const text_t given = text_of(joined);
    snprintf(texted->joined, sizeof(texted->joined), "%.*s", static_cast<int>(given.length), given.data);
    // The same two for every element of a batch.
    const int32_t numbers[] = {1, 2, 3, 4};
    texted->total = 0;
    const batch_value_t spans[] = {{.value = _of(&numbers[0]), .stride = 4}, {.value = values[0], .stride = 0}, {.value = values[1], .stride = 0}, {.value = _of(&texted->total), .stride = 0}};
    texted->ran = run_batch(context, find(texted->program, "measured", "function(n int, a string, &b string, &mutable total int)"), 4, spans, 4);
    // And one for each element, by value and by `&`, whose results are strings.
    const text_t many[] = {_text("a"), _text(""), _text("ccc")};
    string_t all[3] = {};
    const batch_value_t each[] = {{.value = _of(&many[0], argument_kind_t::text), .stride = sizeof(text_t)}, {.value = _of(&many[0], argument_kind_t::text), .stride = sizeof(text_t)}, {.value = _of(&all[0]), .stride = sizeof(string_t)}};
    texted->spanned = run_batch(context, find(texted->program, "joined", "function(a string, &b string) string"), 3, each, 3);
    texted->each[0] = 0;
    for (const string_t &one : all)
    {
        const size_t length = strlen(texted->each);
        snprintf(texted->each + length, sizeof(texted->each) - length, "%.*s;", static_cast<int>(text_of(one).length), text_of(one).data);
    }
}

void an_entry_inside_another_is_given_texts(test::context_t *context)
{
    // Each text is a string made as the entry begins, while a host's function stands on the stacks that hold the
    // entry's registers: with the stacks moved at every call and still, at both levels.
    static const char *const SCRIPT = "import scene\n\nexport joined :: function(a string, &b string) string { return a + b }\n"
                                      "export measured :: function(n int, a string, &b string, &mutable total int) { total += n * (a.length() * 10 + b.length()) }\n"
                                      "export outer :: function() int {\n    scene.texted()\n    return 3\n}\n";
    texted_t texted = {};
    host_t *host = create_host(context->allocator);
    PYCO_SCRIPT_CHECK(context, add_function(add_module(host, "scene"), "texted", _texted, {.effect = effect_t::may_call_script, .traps = {}}));
    for (uint32_t which = 0; which < 4; which++)
    {
        program_t *program = _compiled(context, host, SCRIPT, which < 2);
        PYCO_SCRIPT_REQUIRE(context, program != nullptr);
        texted.program = program;
        core::tracking_allocator_t tracking = {.parent = context->allocator};
        context_t *running = create_context({.allocator = core::allocator_of(&tracking), .user_data = &texted});
        running->machine.relocate_at_every_call = which % 2 == 1;
        int32_t gave = 0;
        const argument_t result[] = {_of(&gave)};
        PYCO_SCRIPT_CHECK(context, call(running, find(program, "outer", "function() int"), result, 1) == call_status_t::returned && gave == 3);
        PYCO_SCRIPT_CHECK(context, texted.called == call_status_t::returned && strcmp(texted.joined, "onethree") == 0 && texted.ran == call_status_t::returned && texted.total == 10 * 35);
        PYCO_SCRIPT_CHECK(context, texted.spanned == call_status_t::returned && strcmp(texted.each, "aa;;cccccc;") == 0);
        destroy(running);
        PYCO_SCRIPT_CHECK(context, core::live_count(&tracking) == 0 && core::error_count(&tracking) == 0);
        core::destroy(&tracking);
        destroy(program);
    }
    destroy(host);
}

namespace
{
    struct unit_t
    {
        int32_t life;
        int32_t hits;
    };

    // What the entry inside is started with, on the state that the script lends.
    struct struck_t
    {
        const program_t *program;
        int32_t many;
        call_status_t ended;
    };
} // namespace

// `strike(&mutable at scene.unit)`: `hit` entered with the state that the script lent.
static void _strike(host_call_t *call, void *)
{
    struck_t *struck = static_cast<struck_t *>(user_data(call));
    const argument_t values[] = {{.address = lent_bytes(call, 0, sizeof(unit_t)), .size = sizeof(unit_t), .kind = argument_kind_t::value}, _of(&struck->many)};
    struck->ended = pyco_script::call(context_of(call), find(struck->program, "hit", "function(&mutable at scene.unit, many int)"), values, 2);
}

void a_state_is_read_again_after_an_entry_inside(test::context_t *context)
{
    // 008/02 M2: the one way that an entry inside another writes what that one holds is by the state that a script
    // lends to a host's function, here or in a function that it calls, so the state's fields are read again after
    // either.
    static const char *const SCRIPT = "import scene\n\nexport hit :: function(&mutable at scene.unit, many int) {\n    at.life -= many\n    at.hits += 1\n}\n\n"
                                      "through :: function(&mutable at scene.unit) {\n    scene.strike(&mutable at)\n}\n\n"
                                      "export turn :: function(&mutable at scene.unit) int {\n    before := at.life\n    scene.strike(&mutable at)\n    between := at.life\n    through(&mutable at)\n"
                                      "    return before * 1000000 + between * 1000 + at.life + at.hits * 100000000\n}\n";
    host_t *host = create_host(context->allocator);
    module_t scene = add_module(host, "scene");
    const function_row_t strike = {.name = "strike", .signature = "function(&mutable at scene.unit)", .parameters = nullptr, .parameter_count = 0, .results = nullptr, .result_count = 0, .called = _strike, .function_data = nullptr, .effect = effect_t::may_call_script, .traps = nullptr, .trap_count = 0};
    PYCO_SCRIPT_CHECK(context, add_type(scene, "unit", {field("life", &unit_t::life), field("hits", &unit_t::hits)}) && add_function(scene, &strike) && is_valid(host));
    for (uint32_t unoptimized = 0; unoptimized < 2; unoptimized++)
    {
        program_t *program = _compiled(context, host, SCRIPT, unoptimized != 0);
        PYCO_SCRIPT_REQUIRE(context, program != nullptr);
        struck_t struck = {.program = program, .many = 3, .ended = call_status_t::trapped};
        context_t *running = create_context({.allocator = context->allocator, .user_data = &struck});
        unit_t unit = {.life = 100, .hits = 0};
        int32_t gave = 0;
        const argument_t values[] = {_of(&unit), _of(&gave)};
        const call_status_t ended = call(running, find(program, "turn", "function(&mutable at scene.unit) int"), values, 2);
        PYCO_SCRIPT_CHECK(context, ended == call_status_t::returned && struck.ended == call_status_t::returned && unit.life == 94 && unit.hits == 2);
        PYCO_SCRIPT_CHECK_EQUAL(context, gave, 100 * 1000000 + 97 * 1000 + 94 + 2 * 100000000);
        destroy(running);
        destroy(program);
    }
    destroy(host);
}

namespace
{
    // `main.state` as its host has it, and the copies that `keep` makes of it while the script runs on it.
    struct item_t
    {
        int32_t n;
    };

    struct state_t
    {
        array_t<item_t> items;
        array_t<int32_t> numbers;
    };

    struct kept_t
    {
        const program_t *program;
        const state_t *state;
        state_t copies[2];
        uint32_t count;
    };
} // namespace

static void _keep(host_call_t *call)
{
    kept_t *kept = static_cast<kept_t *>(user_data(call));
    kept->count += kept->count < 2 && copy(context_of(call), kept->program, type_spelled("main.state"), &kept->copies[kept->count], kept->state, sizeof(state_t)) ? 1 : 0;
}

void a_copy_kept_inside_an_entry_stands(test::context_t *context)
{
    // 008/02 S2: a host's function may copy the state that its script holds, and the copy shares the state's arrays
    // until one is written. So an element written before the call is found again after it, and the write makes the
    // state's array its own.
    static const char *const SCRIPT = "import scene\n\nexport item :: struct { n int }\n\nexport state :: struct { items []item, numbers []int }\n\n"
                                      "export make :: function() state {\n    return state { .items = [item { .n = 0 }], .numbers = [0] }\n}\n\n"
                                      "export written :: function(&mutable s state) int {\n    s.items[0].n += 1\n    s.numbers[0] += 2\n    scene.keep()\n    s.items[0].n += 10\n    s.numbers[0] += 20\n    scene.keep()\n"
                                      "    s.items[0].n += 100\n    return s.items[0].n * 1000 + s.numbers[0]\n}\n";
    host_t *host = create_host(context->allocator);
    PYCO_SCRIPT_CHECK(context, add_function(add_module(host, "scene"), "keep", _keep) && is_valid(host));
    const host_type_t type = type_spelled("main.state");
    for (uint32_t unoptimized = 0; unoptimized < 2; unoptimized++)
    {
        program_t *program = _compiled(context, host, SCRIPT, unoptimized != 0);
        PYCO_SCRIPT_REQUIRE(context, program != nullptr);
        state_t state = {};
        kept_t kept = {.program = program, .state = &state, .copies = {}, .count = 0};
        context_t *running = create_context({.allocator = context->allocator, .user_data = &kept});
        state_t made = {};
        int32_t gave = 0;
        const argument_t making[] = {_of(&made)};
        const argument_t values[] = {_of(&state, argument_kind_t::owned), _of(&gave)};
        PYCO_SCRIPT_CHECK(context, call(running, find(program, "make", "function() main.state"), making, 1) == call_status_t::returned && copy(running, program, type, &state, &made, sizeof(state)));
        PYCO_SCRIPT_CHECK(context, call(running, find(program, "written", "function(&mutable s main.state) int"), values, 2) == call_status_t::returned && kept.count == 2);
        PYCO_SCRIPT_CHECK_EQUAL(context, gave, 111 * 1000 + 22);
        for (uint32_t copied = 0; copied < kept.count; copied++)
        {
            PYCO_SCRIPT_CHECK_EQUAL(context, elements_of(kept.copies[copied].items).first[0].n, copied == 0 ? 1 : 11);
            PYCO_SCRIPT_CHECK_EQUAL(context, elements_of(kept.copies[copied].numbers).first[0], copied == 0 ? 2 : 22);
            PYCO_SCRIPT_CHECK(context, destroy(running, program, type, &kept.copies[copied], sizeof(state_t)));
        }
        PYCO_SCRIPT_CHECK(context, destroy(running, program, type, &state, sizeof(state)));
        destroy(running);
        destroy(program);
    }
    destroy(host);
}
