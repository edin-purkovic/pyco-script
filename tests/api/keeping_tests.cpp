// tests/api/keeping_tests.cpp - whose a string, an array or a map is once it has crossed to a host and back
// (docs/language/20, "What an entry is given", plans/007-boundary 03-2): what a host makes for an entry, and what it
// lends one for writing, the context's or its own, each mistake between the two refused before anything runs.

#include "cases.h"

#include <pyco-script/pyco_script.h>
#include <pyco-script/src/api/api.h>

#include <stdio.h>
#include <string.h>
#include <time.h>

using namespace pyco_script;

namespace
{
    // The script's `kept` and `note`, as they lie in memory.
    struct kept_t
    {
        string_t name;
        array_t<int32_t> items;
        map_t<string_t, int32_t> seen;
        optional_t<string_t> maybe;
    };

    struct note_t
    {
        uint32_t tag;
        string_t said;
    };

    struct thing_t
    {
        int32_t weight;
        string_t name;
    };

    // A value lent to a function for writing that is not held as its host says.
    struct mistaken_t
    {
        const char *function;
        const char *signature;
        argument_t value;
        const char *why; // null for one that runs
    };
} // namespace

static const char *const TEXT = R"(import scene

kept :: struct { name string, items []int, seen [string: int], maybe ?string }
note :: enum { empty, said(text string) }
tag :: enum { low, high = 7 }
listed :: interface { count :: function() int }
kept.count :: function() int { return this.items.length() }

add :: function(&mutable items []int, n int) { items.push(n) }
fill :: function(&mutable k kept, n int) {
    k.items.push(n)
    k.name += "x"
    k.seen["{n}"] = n
    k.maybe = "m{n}"
}
rename :: function(&mutable name string) { name += "!" }
count :: function(&mutable seen [string: int]) { seen["n"] = (seen["n"] ?? 0) + 1 }
say :: function(&mutable n note, times int) { n = note.said("said {times}") }
perhaps :: function(&mutable n ?string) { n = "{n ?? "none"}?" }
grow :: function(&mutable value listed) { value = kept { .items = [1, 2] } }
rename_all :: function(&mutable names span[string]) {
    for &mutable name in names {
        name += "!"
    }
}
both :: function(&a string, &b string) int { return a.length() + b.length() }
breaks :: function(&mutable items []int) {
    items.push(1)
    assert(false, "broken")
}
made :: function(n int) (string, []int, kept) { return "a{n}", [n, 2, 3], kept { .name = "k{n}", .items = [n], .seen = ["s": n], .maybe = "p{n}" } }
several :: function(n int) ([]kept, [string: kept], ?[][]string) {
    one := kept { .name = "one {n}", .items = [n], .seen = ["s": n], .maybe = "p{n}" }
    return [one, kept { .name = "two {n}", .items = [n, n] }], ["k": kept { .name = "three {n}", .maybe = "q{n}" }], [["four {n}"], ["five {n}", "six {n}"]]
}
constant :: function() string { return "constant" }
named :: function() note { return note.said("n{1}") }

told :: function(names []string, marks [string: tag]) string {
    whole := ""
    for name in names {
        whole += "{name}={marks[name] ?? tag.low} "
    }
    return whole
}
deep :: function(boxes [tag: []kept], flags []bool) string { return "{boxes} {flags}" }
weighed :: function(things []scene.thing) int {
    sum := 0
    for thing in things {
        sum += thing.weight * thing.name.length()
    }
    return sum
}
borrows :: function() int { return scene.borrows() }
keeps :: function() int { return scene.keeps() }
hands :: function(n int) (int, int) {
    items := [n]
    given := scene.hand(&mutable items)
    return items.length(), given
}
)";

template <typename T> static argument_t _of(const T *value)
{
    return {.address = value, .size = sizeof(T), .kind = argument_kind_t::value};
}

template <typename T> static argument_t _own(const T *value)
{
    return {.address = value, .size = sizeof(T), .kind = argument_kind_t::owned};
}

static text_t _said(const reason_t &why)
{
    return {.data = why.text, .length = why.length};
}

static text_t _text(const char *text)
{
    return {.data = text, .length = static_cast<uint32_t>(strlen(text))};
}

// A value of another program's type made for an entry of it, inside a call of this one's, and that program let go
// before the call ends: what the call made still names its types.
static void _borrows(host_call_t *call, void *data)
{
    program_t **other = static_cast<program_t **>(data);
    context_t *context = context_of(call);
    const int32_t numbers[] = {1, 2, 3};
    kept_t kept = {};
    array_t<kept_t> boxes = {};
    map_t<int32_t, array_t<kept_t>> held = {};
    array_t<bool> none = {};
    const int32_t high = 7;
    string_t said = {};
    const argument_t values[] = {_of(&held), _of(&none), _of(&said)};
    bool made = *other != nullptr && make_text(context, _text("a name of the host's"), &kept.name) && make_array(context, *other, type_spelled("[]int"), numbers, 3, sizeof(int32_t), &kept.items) && make_array(context, *other, type_spelled("[]kept"), &kept, 1, sizeof(kept_t), &boxes) &&
                insert_entry(context, *other, type_spelled("[tag: []kept]"), &high, sizeof(high), &boxes, sizeof(boxes), &held);
    bool ran = made && pyco_script::call(context, find(*other, "deep", "function(boxes [tag: []kept], flags []bool) string"), values, 3) == call_status_t::returned;
    destroy(*other);
    *other = nullptr;
    // What the entry gave stands until this function returns, and so does what was made for it.
    text_t text = ran ? text_of(said) : text_t{};
    const span_t<const kept_t> standing = elements_of(boxes);
    bool stands = ran && text.length > 40 && standing.count == 1 && same_text(text_of(standing.first[0].name), "a name of the host's") && elements_of(standing.first[0].items).first[2] == 3;
    give(call, 0, {.type = value_type_t::int32, .as = {.int32 = stands ? static_cast<int32_t>(text.length) : -1}});
}

// The host's own array, which an entry inside the one that called this adds to: how it ended, and what it said.
struct kept_here_t
{
    array_t<int32_t> own;
    char said[256];
};

static void _keeps(host_call_t *call, void *data)
{
    kept_here_t *kept = static_cast<kept_here_t *>(data);
    context_t *context = context_of(call);
    const int32_t nine = 9;
    const argument_t values[] = {_own(&kept->own), _of(&nine)};
    call_status_t status = pyco_script::call(context, find(static_cast<const program_t *>(user_data(call)), "add", "function(&mutable items []int, n int)"), values, 2);
    snprintf(kept->said, sizeof(kept->said), "%.*s", static_cast<int>(trap_message(context).length), trap_message(context).data);
    give(call, 0, {.type = value_type_t::int32, .as = {.int32 = status == call_status_t::returned ? 1 : 0}});
}

// An array the script lent, handed on to `add`, and one made here handed to it after, whose length is given back.
static void _hand(host_call_t *call, void *)
{
    const program_t *program = static_cast<const program_t *>(user_data(call));
    context_t *context = context_of(call);
    function_t add = find(program, "add", "function(&mutable items []int, n int)");
    const int32_t seven = 7;
    const int32_t numbers[] = {1, 2, 3};
    const argument_t handed[] = {{.address = argument_bytes(call, 0, sizeof(uint64_t)), .size = sizeof(uint64_t), .kind = argument_kind_t::value}, _of(&seven)};
    array_t<int32_t> made = {};
    const argument_t adding[] = {_of(&made), _of(&seven)};
    bool ran = pyco_script::call(context, add, handed, 2) == call_status_t::returned && make_array(context, program, type_spelled("[]int"), numbers, 3, sizeof(int32_t), &made) &&
               pyco_script::call(context, add, adding, 2) == call_status_t::returned && pyco_script::call(context, add, adding, 2) == call_status_t::returned;
    give(call, 0, {.type = value_type_t::int32, .as = {.int32 = ran ? static_cast<int32_t>(elements_of(made).count) : -1}});
}

static program_t *_other; // what `scene.borrows` is given
static kept_here_t _kept_here;

static host_t *_host(test::context_t *context)
{
    host_t *host = create_host(context->allocator);
    module_t scene = add_module(host, "scene");
    const function_row_t hand = {.name = "hand", .signature = "function(&mutable items []int) int", .parameters = nullptr, .parameter_count = 0, .results = nullptr, .result_count = 0, .called = _hand, .function_data = nullptr, .effect = effect_t::may_call_script, .traps = nullptr, .trap_count = 0};
    const function_row_t borrows = {.name = "borrows", .signature = "function() int", .parameters = nullptr, .parameter_count = 0, .results = nullptr, .result_count = 0, .called = _borrows, .function_data = &_other, .effect = effect_t::may_call_script, .traps = nullptr, .trap_count = 0};
    const function_row_t keeps = {.name = "keeps", .signature = "function() int", .parameters = nullptr, .parameter_count = 0, .results = nullptr, .result_count = 0, .called = _keeps, .function_data = &_kept_here, .effect = effect_t::may_call_script, .traps = nullptr, .trap_count = 0};
    bool offered = add_type(scene, "thing", {field("weight", &thing_t::weight), field("name", &thing_t::name)}) && add_function(scene, &hand) && add_function(scene, &borrows) && add_function(scene, &keeps);
    text_t errors = host_errors(host);
    printf("%.*s", static_cast<int>(errors.length), errors.data);
    PYCO_SCRIPT_CHECK(context, offered && is_valid(host));
    return host;
}

static program_t *_compiled(test::context_t *context, host_t *host, bool unoptimized)
{
    compiler_t *compiler = create_compiler({.allocator = context->allocator});
    program_t *program = nullptr;
    compile_options_t options = {.host = host};
    options.unoptimized = unoptimized;
    options.work_budgets = true;
    compiled_t compiled = compile_text(compiler, _text(TEXT), options, &program);
    if (compiled != compiled_t::compiled)
    {
        text_t listed = diagnostics_text(compiler);
        text_t broken = fault(compiler);
        printf("%.*s%.*s", static_cast<int>(listed.length), listed.data, static_cast<int>(broken.length), broken.data);
    }
    PYCO_SCRIPT_CHECK(context, compiled == compiled_t::compiled);
    destroy(compiler);
    return program;
}

// `counted`: its entries' work too, by a budget that none passes, so they run by the VM that charges.
static context_t *_context(const allocator_t *allocator, void *user_data, bool counted = false)
{
    return create_context({.allocator = allocator, .recursion_limit = 0, .step_budget = 0, .work_budget = counted ? UINT64_MAX : 0, .register_capacity = 0, .user_data = user_data});
}

void what_a_script_fills_is_the_contexts_or_its_hosts(test::context_t *context)
{
    // T11: an array lent as a `value` is the context's whatever the script does to it, so a host fills one by three
    // calls in a row and frees nothing; the same as `owned` is written where it stands, its block not copied, and the
    // host's to give back.
    host_t *host = _host(context);
    for (uint32_t which = 0; which < 8; which++) // each level, the stacks still and moved at every call, its work counted or not
    {
        program_t *program = _compiled(context, host, (which & 1) != 0);
        PYCO_SCRIPT_REQUIRE(context, program != nullptr);
        core::tracking_allocator_t tracking = {.parent = context->allocator};
        context_t *running = _context(core::allocator_of(&tracking), program, (which & 4) != 0);
        running->machine.relocate_at_every_call = (which & 2) != 0;
        function_t add = find(program, "add", "function(&mutable items []int, n int)");
        array_t<int32_t> own = {};
        const int32_t *stood = nullptr;
        bool right = true;
        for (int32_t turn = 0; turn < 3; turn++)
        {
            const argument_t owning[] = {_own(&own), _of(&turn)};
            right = right && call(running, add, owning, 2) == call_status_t::returned;
            stood = turn == 1 ? elements_of(own).first : stood;
        }
        PYCO_SCRIPT_CHECK(context, right);
        right = right && elements_of(own).count == 3 && elements_of(own).first == stood && elements_of(own).first[2] == 2 && running->machine.made_count == 0;
        const int32_t three = 3;
        array_t<int32_t> filled = {};
        const argument_t filling[] = {_of(&filled), _of(&three)};
        for (uint32_t turn = 0; turn < 3; turn++)
        {
            right = right && call(running, add, filling, 2) == call_status_t::returned && elements_of(filled).count == turn + 1 && elements_of(filled).first[turn] == 3;
        }
        PYCO_SCRIPT_CHECK(context, right);
        // Lent on by the script it is the script's variable, of either kind; what the host's function makes is its own.
        int32_t length = 0;
        int32_t gave = 0;
        const argument_t handing[] = {_of(&three), _of(&length), _of(&gave)};
        right = right && call(running, find(program, "hands", "function(n int) (int, int)"), handing, 3) == call_status_t::returned && length == 2 && gave == 5;
        PYCO_SCRIPT_CHECK(context, right);
        // After a trap a `value` is as it was.
        array_t<int32_t> before = {};
        const argument_t first[] = {_of(&before), _of(&three)};
        right = right && call(running, add, first, 2) == call_status_t::returned;
        const array_t<int32_t> was = before;
        right = right && call(running, find(program, "breaks", "function(&mutable items []int)"), first, 1) == call_status_t::trapped && memcmp(&was, &before, sizeof(was)) == 0;
        PYCO_SCRIPT_CHECK(context, right);
        // One result lent twice at once for reading.
        string_t name = {};
        const argument_t giving[] = {_of(&name)};
        right = right && call(running, find(program, "constant", "function() string"), giving, 1) == call_status_t::returned;
        const argument_t reading[] = {_of(&name), _of(&name), _of(&gave)};
        right = right && call(running, find(program, "both", "function(&a string, &b string) int"), reading, 3) == call_status_t::returned && gave == 16;
        PYCO_SCRIPT_CHECK(context, right);
        PYCO_SCRIPT_CHECK(context, destroy(running, program, type_spelled("[]int"), &own, sizeof(own)));
        destroy(running);
        PYCO_SCRIPT_CHECK(context, core::live_count(&tracking) == 0 && core::error_count(&tracking) == 0);
        core::destroy(&tracking);
        destroy(program);
    }
    destroy(host);
}

void what_is_lent_for_writing_is_held_as_its_host_says(test::context_t *context)
{
    // T11, each kind by each mistake: what the context alone holds lent as the host's own, whose first write would free
    // it under the context, and the host's own lent as the context's, which would be read once it is gone. A string's
    // word, an array's, a map's, an interface value's, a struct's and what an optional, a payload and a span hold.
    host_t *host = _host(context);
    program_t *program = _compiled(context, host, false);
    PYCO_SCRIPT_REQUIRE(context, program != nullptr);
    core::tracking_allocator_t tracking = {.parent = context->allocator};
    context_t *running = _context(core::allocator_of(&tracking), program);
    context_t *other = _context(core::allocator_of(&tracking), program);
    const int32_t one = 1;
    // The host's own, each filled by the script where it stands: the counts are its own from then on.
    kept_t own = {};
    note_t noted = {};
    optional_t<string_t> perhaps = {};
    uint64_t listed[2] = {};
    string_t names[2] = {};
    const span_t<string_t> all = {.first = names, .count = 2, .stride = sizeof(string_t)};
    const argument_t filling[] = {_own(&own), _of(&one)};
    const argument_t saying[] = {_own(&noted), _of(&one)};
    const argument_t asking[] = {_own(&perhaps)};
    const argument_t growing[] = {_own(&listed)};
    const argument_t renaming[] = {_own(&all)};
    function_t fill = find(program, "fill", "function(&mutable k kept, n int)");
    function_t say = find(program, "say", "function(&mutable n note, times int)");
    function_t ask = find(program, "perhaps", "function(&mutable n ?string)");
    function_t grow = find(program, "grow", "function(&mutable value listed)");
    function_t rename_all = find(program, "rename_all", "function(&mutable names span[string])");
    PYCO_SCRIPT_CHECK(context, call(running, fill, filling, 2) == call_status_t::returned && call(running, say, saying, 2) == call_status_t::returned && call(running, ask, asking, 1) == call_status_t::returned && call(running, grow, growing, 1) == call_status_t::returned &&
                                   call(running, rename_all, renaming, 1) == call_status_t::returned);
    PYCO_SCRIPT_CHECK(context, same_text(text_of(own.name), "x") && same_text(text_of(noted.said), "said 1") && perhaps.present && same_text(text_of(perhaps.held), "none?") && listed[0] != 0 && same_text(text_of(names[1]), "!"));
    // What the last entry gave, on this context and on the other.
    string_t name = {};
    array_t<int32_t> items = {};
    kept_t given = {};
    const argument_t making[] = {_of(&one), _of(&name), _of(&items), _of(&given)};
    function_t made = find(program, "made", "function(n int) (string, []int, kept)");
    string_t foreign = {};
    array_t<int32_t> foreign_items = {};
    kept_t foreign_given = {};
    const argument_t making_there[] = {_of(&one), _of(&foreign), _of(&foreign_items), _of(&foreign_given)};
    PYCO_SCRIPT_CHECK(context, call(other, made, making_there, 4) == call_status_t::returned);
    const span_t<string_t> given_names = {.first = &name, .count = 1, .stride = sizeof(string_t)};
    const char *const TAKE = " that the context alone holds, and gives back: copy it into memory of your own first";
    const char *const LEND = " this context doesn't hold: `owned` lends what `initialize`, `copy` or `take` gave you";
    const mistaken_t MISTAKEN[] = {
        {"rename", "function(&mutable name string)", _own(&name), "`rename`: argument 0 holds a string"},
        {"add", "function(&mutable items []int, n int)", _own(&items), "`add`: argument 0 holds an array"},
        {"fill", "function(&mutable k kept, n int)", _own(&given), "`fill`: argument 0 holds a string"},
        {"count", "function(&mutable seen [string: int])", _own(&given.seen), "`count`: argument 0 holds a map"},
        {"perhaps", "function(&mutable n ?string)", _own(&given.maybe), "`perhaps`: argument 0 holds a string"},
        {"rename_all", "function(&mutable names span[string])", _own(&given_names), "`rename_all`: argument 0 holds a string"},
        {"rename", "function(&mutable name string)", _of(&own.name), "`rename`: argument 0 holds a string"},
        {"add", "function(&mutable items []int, n int)", _of(&own.items), "`add`: argument 0 holds an array"},
        {"fill", "function(&mutable k kept, n int)", _of(&own), "`fill`: argument 0 holds a string"},
        {"count", "function(&mutable seen [string: int])", _of(&own.seen), "`count`: argument 0 holds a map"},
        {"perhaps", "function(&mutable n ?string)", _of(&perhaps), "`perhaps`: argument 0 holds a string"},
        {"say", "function(&mutable n note, times int)", _of(&noted), "`say`: argument 0 holds a string"},
        {"grow", "function(&mutable value listed)", _of(&listed), "`grow`: argument 0 holds an interface's value"},
        {"rename_all", "function(&mutable names span[string])", _of(&all), "`rename_all`: argument 0 holds a string"},
        {"rename", "function(&mutable name string)", _of(&foreign), "`rename`: argument 0 holds a string"},
        {"add", "function(&mutable items []int, n int)", _of(&foreign_items), "`add`: argument 0 holds an array"},
        {"fill", "function(&mutable k kept, n int)", _of(&foreign_given), "`fill`: argument 0 holds a string"},
        // And right: the context's lent as its own, each kind; an empty one is anybody's.
        {"rename", "function(&mutable name string)", _of(&name), nullptr},
        {"add", "function(&mutable items []int, n int)", _of(&items), nullptr},
        {"fill", "function(&mutable k kept, n int)", _of(&given), nullptr},
        {"count", "function(&mutable seen [string: int])", _of(&given.seen), nullptr},
        {"perhaps", "function(&mutable n ?string)", _of(&given.maybe), nullptr},
        {"rename_all", "function(&mutable names span[string])", _of(&given_names), nullptr},
        {"rename", "function(&mutable name string)", _own(&own.name), nullptr},
        {"add", "function(&mutable items []int, n int)", _own(&own.items), nullptr},
        {"count", "function(&mutable seen [string: int])", _own(&own.seen), nullptr},
    };
    for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(MISTAKEN); index++)
    {
        const mistaken_t &mistaken = MISTAKEN[index];
        // Anew before each, since the entry before gave what was there back.
        PYCO_SCRIPT_CHECK(context, call(running, made, making, 4) == call_status_t::returned);
        const argument_t values[] = {mistaken.value, _of(&one)};
        function_t asked = find(program, mistaken.function, mistaken.signature);
        call_status_t status = call(running, asked, values, bytecode::entry_callee(&program->verified, asked._index).parameter_count);
        text_t said = trap_message(running);
        char expected[256] = {};
        snprintf(expected, sizeof(expected), "%s%s", mistaken.why == nullptr ? "" : mistaken.why, mistaken.why == nullptr ? "" : mistaken.value.kind == argument_kind_t::owned ? TAKE : LEND);
        bool right = status == (mistaken.why == nullptr ? call_status_t::returned : call_status_t::mismatched) && same_text(said, expected);
        if (!right)
        {
            printf("mistake %u, `%s`: status %u, `%.*s`\n", index, mistaken.function, static_cast<uint32_t>(status), static_cast<int>(said.length), said.data);
        }
        PYCO_SCRIPT_CHECK(context, right);
    }
    // A program's own text counts nothing, so it is anybody's, long after the entry that gave it.
    string_t constant = {};
    const argument_t constantly[] = {_of(&constant)};
    PYCO_SCRIPT_CHECK(context, call(running, find(program, "constant", "function() string"), constantly, 1) == call_status_t::returned && call(running, made, making, 4) == call_status_t::returned);
    PYCO_SCRIPT_CHECK(context, call(running, find(program, "rename", "function(&mutable name string)"), constantly, 1) == call_status_t::returned && same_text(text_of(constant), "constant!"));
    // A result is the context's until it is taken, and what an entry leaves its host outlives an allocator of its own.
    const argument_t owning[] = {_of(&one), _own(&name), _of(&items), _of(&given)};
    PYCO_SCRIPT_CHECK(context, call(running, made, owning, 4) == call_status_t::mismatched && same_text(trap_message(running), "`made`: result 0 is given as the host's own, and is the context's: copy it into memory of your own once it is given"));
    PYCO_SCRIPT_CHECK(context, call(running, rename_all, renaming, 1, {.run_allocator = context->allocator, .step_budget = 0}) == call_status_t::mismatched);
    // The host's own given back.
    PYCO_SCRIPT_CHECK(context, destroy(running, program, type_spelled("kept"), &own, sizeof(own)) && destroy(running, program, type_spelled("note"), &noted, sizeof(noted)) && destroy(running, program, type_spelled("?string"), &perhaps, sizeof(perhaps)) &&
                                   destroy(running, program, type_spelled("listed"), &listed, sizeof(listed)) && destroy(running, program, type_spelled("string"), &names[0], sizeof(string_t)) && destroy(running, program, type_spelled("string"), &names[1], sizeof(string_t)));
    destroy(other);
    destroy(running);
    PYCO_SCRIPT_CHECK(context, core::live_count(&tracking) == 0 && core::error_count(&tracking) == 0);
    core::destroy(&tracking);
    destroy(program);
    destroy(host);
}

// Two calls whose arguments the host makes, on `running`; whether each text was right where its call returned, and
// `*whole` whether both did.
static bool _makes(context_t *running, const program_t *program, bool *whole)
{
    static const char *const NAMES[] = {"ann", "bob", "a name that is longer"};
    const int32_t TAGS[] = {7, 0, 7};
    string_t names[3] = {};
    array_t<string_t> listed = {};
    map_t<string_t, int32_t> by = {};
    host_type_t names_type = type_spelled("[]string");
    host_type_t by_type = type_spelled("[string: main.tag]");
    bool made = true;
    for (uint32_t index = 0; index < 3 && made; index++)
    {
        made = make_text(running, _text(NAMES[index]), &names[index]) && insert_entry(running, program, by_type, &names[index], sizeof(string_t), &TAGS[index], sizeof(int32_t), &by);
    }
    made = made && make_array(running, program, names_type, names, 3, sizeof(string_t), &listed);
    string_t told = {};
    const argument_t telling[] = {_of(&listed), _of(&by), _of(&told)};
    call_status_t status = made ? call(running, find(program, "told", "function(names []string, marks [string: tag]) string"), telling, 3) : call_status_t::none;
    bool right = status != call_status_t::returned || same_text(text_of(told), "ann=tag.high bob=tag.low a name that is longer=tag.high ");
    // A map of arrays of the script's own structs, one of them holding what the last entry gave.
    const int32_t numbers[] = {4, 5};
    const bool flags[] = {true, false};
    kept_t kept = {};
    kept.name = told;
    array_t<kept_t> boxes = {};
    map_t<int32_t, array_t<kept_t>> held = {};
    array_t<bool> flagged = {};
    made = status == call_status_t::returned && make_array(running, program, type_spelled("[]int"), numbers, 2, sizeof(int32_t), &kept.items) && make_array(running, program, type_spelled("[]kept"), &kept, 1, sizeof(kept_t), &boxes) &&
           insert_entry(running, program, type_spelled("[main.tag: []main.kept]"), &TAGS[0], sizeof(int32_t), &boxes, sizeof(boxes), &held) && make_array(running, program, type_spelled("[]bool"), flags, 2, sizeof(bool), &flagged);
    string_t deep = {};
    const argument_t deeply[] = {_of(&held), _of(&flagged), _of(&deep)};
    status = made ? call(running, find(program, "deep", "function(boxes [tag: []kept], flags []bool) string"), deeply, 3) : call_status_t::none;
    static const char DEEP[] = "[tag.high: [kept { .name = \"ann=tag.high bob=tag.low a name that is longer=tag.high \", .items = [4, 5], .seen = [string: int]{}, .maybe = none }]] [true, false]";
    if (status == call_status_t::returned && !same_text(text_of(deep), DEEP))
    {
        printf("made: `%.*s`\n", static_cast<int>(text_of(deep).length), text_of(deep).data);
        right = false;
    }
    *whole = status == call_status_t::returned;
    return right;
}

void what_a_host_makes_is_for_the_next_entry(test::context_t *context)
{
    // Q2: a string, an array and a map made between entries, of a host's types and a script's own by its name with its
    // module's path and without, given to the next entry and gone once that has ended; each allocation refused in turn.
    host_t *host = _host(context);
    program_t *program = _compiled(context, host, false);
    PYCO_SCRIPT_REQUIRE(context, program != nullptr);
    uint32_t refused = 0;
    for (uint64_t at = 1; at < 400; at++)
    {
        core::tracking_allocator_t tracking = {.parent = context->allocator, .fail_at = at};
        context_t *running = _context(core::allocator_of(&tracking), program);
        bool whole = false;
        bool right = running == nullptr || _makes(running, program, &whole);
        bool reached = core::refused_count(&tracking) > 0;
        destroy(running);
        right = right && reached != whole && core::live_count(&tracking) == 0 && core::error_count(&tracking) == 0;
        if (!right)
        {
            printf("allocation %llu refused: %s, %llu left, %llu errors\n", static_cast<unsigned long long>(at), whole ? "all made" : "not all made", static_cast<unsigned long long>(core::live_count(&tracking)), static_cast<unsigned long long>(core::error_count(&tracking)));
        }
        PYCO_SCRIPT_CHECK(context, right);
        core::destroy(&tracking);
        refused += reached ? 1 : 0;
        if (!reached || !right)
        {
            break;
        }
    }
    printf("pyco-script-api-tests: values made between entries: %u allocations refused in turn\n", refused);
    PYCO_SCRIPT_CHECK(context, refused > 15);

    core::tracking_allocator_t tracking = {.parent = context->allocator};
    context_t *running = _context(core::allocator_of(&tracking), program);
    uint64_t empty = core::live_count(&tracking);
    // A host's own type, and what stays of a call that is refused: it ran nothing, so what was made for it stands.
    thing_t things[2] = {{.weight = 2, .name = {}}, {.weight = 3, .name = {}}};
    array_t<thing_t> listed = {};
    int32_t gave = 0;
    PYCO_SCRIPT_CHECK(context, make_text(running, _text("four"), &things[0].name) && make_text(running, _text("fives"), &things[1].name) && make_array(running, program, type_spelled("[]scene.thing"), things, 2, sizeof(thing_t), &listed));
    const argument_t weighing[] = {_of(&listed), _of(&gave)};
    function_t weighed = find(program, "weighed", "function(things []scene.thing) int");
    PYCO_SCRIPT_CHECK(context, call(running, weighed, weighing, 1) == call_status_t::mismatched && call(running, weighed, weighing, 2) == call_status_t::returned && gave == 23);
    PYCO_SCRIPT_CHECK(context, running->machine.made_count == 0);
    // Made and never given: `release_results` gives it back, or the context's end.
    PYCO_SCRIPT_CHECK(context, make_text(running, _text("dropped"), &things[0].name) && core::live_count(&tracking) > empty);
    release_results(running);
    PYCO_SCRIPT_CHECK(context, running->machine.made_count == 0);
    PYCO_SCRIPT_CHECK(context, make_text(running, _text("dropped too"), &things[0].name));

    // Why a value isn't made, and what it was to write as it was.
    const uint8_t wrong[] = {1, 2};
    const int32_t numbers[] = {1, 2};
    reason_t why = {};
    uint64_t kept = 5;
    PYCO_SCRIPT_CHECK(context, !make_text(running, {.data = "a\xFF", .length = 2}, reinterpret_cast<string_t *>(&kept), &why) && same_text(_said(why), "the text is no UTF-8"));
    PYCO_SCRIPT_CHECK(context, !make_text(running, {.data = nullptr, .length = 2}, reinterpret_cast<string_t *>(&kept), &why) && same_text(_said(why), "the text has no address"));
    PYCO_SCRIPT_CHECK(context, !make_array(running, program, type_spelled("[]bool"), wrong, 2, 1, &kept, &why) && same_text(_said(why), "element 1 holds 2, and a `bool` is 0 or 1"));
    PYCO_SCRIPT_CHECK(context, !make_array(running, program, type_spelled("[]int"), numbers, 1, 8, &kept, &why) && same_text(_said(why), "`[]int` takes elements of 4 bytes, and was given 8"));
    PYCO_SCRIPT_CHECK(context, !make_array(running, program, type_spelled("[string: int]"), numbers, 1, 8, &kept, &why) && same_text(_said(why), "`[string: int]` is no array"));
    PYCO_SCRIPT_CHECK(context, !make_array(running, program, type_spelled("[]uint8"), numbers, 1, 1, &kept, &why) && same_text(_said(why), "no function that the program calls, nor one a host can call, takes, gives or holds a value of the type given"));
    PYCO_SCRIPT_CHECK(context, !make_array(running, program, {}, numbers, 1, 4, &kept, &why) && same_text(_said(why), "the type given is none"));
    PYCO_SCRIPT_CHECK(context, !make_array(running, nullptr, type_spelled("[]int"), numbers, 1, 4, &kept, &why) && same_text(_said(why), "there is no program: the compile gave none"));
    const uint64_t no_key = 0;
    PYCO_SCRIPT_CHECK(context, !insert_entry(running, program, type_spelled("[string: tag]"), &no_key, 8, &numbers[0], 4, &kept, &why) && same_text(_said(why), "the value holds 1, which is no case of `tag`"));
    PYCO_SCRIPT_CHECK(context, !insert_entry(running, program, type_spelled("[string: tag]"), &no_key, 4, &numbers[0], 4, &kept, &why) && same_text(_said(why), "`[string: tag]` takes a key and a value of 8 and 4 bytes, and was given 4 and 4"));
    PYCO_SCRIPT_CHECK(context, !insert_entry(running, program, type_spelled("[]int"), &no_key, 8, &numbers[0], 4, &kept, &why) && same_text(_said(why), "`[]int` is no map"));
    PYCO_SCRIPT_CHECK(context, !make_array(running, program, type_spelled("[]int"), numbers, 1, 8, &kept) && kept == 5);
    destroy(running);
    PYCO_SCRIPT_CHECK(context, core::live_count(&tracking) == 0 && core::error_count(&tracking) == 0);
    core::destroy(&tracking);
    destroy(program);
    destroy(host);
}

void what_a_host_makes_of_another_program_holds_it(test::context_t *context)
{
    // A made value holds the program it is of wherever nothing else does: here an entry of one program stands outside
    // the makers, and the other's last hold but theirs goes before the call that made them ends.
    host_t *host = _host(context);
    program_t *program = _compiled(context, host, false);
    PYCO_SCRIPT_REQUIRE(context, program != nullptr);
    context_t *running = _context(context->allocator, program);
    for (uint32_t turn = 0; turn < 2; turn++) // the stacks still and moved at every call
    {
        running->machine.relocate_at_every_call = turn == 1;
        _other = _compiled(context, host, turn == 1);
        int32_t length = 0;
        const argument_t giving[] = {_of(&length)};
        PYCO_SCRIPT_CHECK(context, call(running, find(program, "borrows", "function() int"), giving, 1) == call_status_t::returned && length > 40 && _other == nullptr);
    }
    destroy(running);
    destroy(program);
    destroy(host);
}

void what_a_host_owns_outlives_the_entry_around(test::context_t *context)
{
    // T1 for an entry inside another: it has the other's allocator, so where that one was given its own for the call,
    // which the host resets after it, nothing the host keeps may be written there.
    host_t *host = _host(context);
    program_t *program = _compiled(context, host, false);
    PYCO_SCRIPT_REQUIRE(context, program != nullptr);
    for (uint32_t turn = 0; turn < 2; turn++) // the work of its entries counted on the second
    {
        core::tracking_allocator_t tracking = {.parent = context->allocator};
        context_t *running = _context(core::allocator_of(&tracking), program, turn == 1);
        function_t keeps = find(program, "keeps", "function() int");
        int32_t gave = 0;
        const argument_t giving[] = {_of(&gave)};
        _kept_here = {};
        PYCO_SCRIPT_CHECK(context, call(running, keeps, giving, 1, {.run_allocator = context->allocator, .step_budget = 0}) == call_status_t::returned && gave == 0);
        PYCO_SCRIPT_CHECK(context, strcmp(_kept_here.said, "`add`: argument 0 is the host's own, and the entry this one would stand inside has an allocator of its own, whose memory it would keep") == 0);
        PYCO_SCRIPT_CHECK(context, call(running, keeps, giving, 1) == call_status_t::returned && gave == 1 && _kept_here.said[0] == 0);
        PYCO_SCRIPT_CHECK(context, elements_of(_kept_here.own).count == 1 && elements_of(_kept_here.own).first[0] == 9);
        PYCO_SCRIPT_CHECK(context, destroy(running, program, type_spelled("[]int"), &_kept_here.own, sizeof(_kept_here.own)));
        destroy(running);
        PYCO_SCRIPT_CHECK(context, core::live_count(&tracking) == 0 && core::error_count(&tracking) == 0);
        core::destroy(&tracking);
    }
    destroy(program);
    destroy(host);
}

void what_is_read_out_of_a_result_is_the_contexts(test::context_t *context)
{
    // T11 to any depth (AQ722): what stands in an array or a map the context holds is the context's too, however deep,
    // so a host may lend an element it read there for writing, and what an entry left in a span's elements. The array
    // keeps its own. Lent as the host's own it would be written in the array's memory and let go of twice: refused with
    // asserts, and with none the host's word is taken, so there it isn't lent so.
    host_t *host = _host(context);
    program_t *program = _compiled(context, host, false);
    PYCO_SCRIPT_REQUIRE(context, program != nullptr);
    core::tracking_allocator_t tracking = {.parent = context->allocator};
    context_t *running = _context(core::allocator_of(&tracking), program);
    const int32_t one = 1;
    array_t<kept_t> listed = {};
    map_t<string_t, kept_t> by_name = {};
    optional_t<array_t<array_t<string_t>>> nested = {};
    const argument_t giving[] = {_of(&one), _of(&listed), _of(&by_name), _of(&nested)};
    function_t several = find(program, "several", "function(n int) ([]kept, [string: kept], ?[][]string)");
    function_t fill = find(program, "fill", "function(&mutable k kept, n int)");
    function_t rename = find(program, "rename", "function(&mutable name string)");
    function_t rename_all = find(program, "rename_all", "function(&mutable names span[string])");
    const uint32_t kinds = PYCO_SCRIPT_ASSERTS != 0 ? 2 : 1;
    uint32_t wrongly = 0;
    for (uint32_t which = 0; which < 5; which++)
    {
        for (uint32_t kind = 0; kind < kinds; kind++) // the context's as the host says, and wrongly the host's own
        {
            PYCO_SCRIPT_CHECK(context, call(running, several, giving, 4) == call_status_t::returned);
            uint64_t position = 0;
            const void *key = nullptr;
            const void *value = nullptr;
            PYCO_SCRIPT_CHECK(context, next_entry(&by_name, &position, &key, &value));
            kept_t element = {};
            memcpy(&element, which == 0 ? static_cast<const void *>(&elements_of(listed).first[1]) : value, sizeof(element));
            string_t text = which == 2 ? elements_of(listed).first[0].maybe.held : elements_of(elements_of(nested.held).first[1]).first[1];
            string_t names[] = {elements_of(listed).first[0].name, elements_of(elements_of(nested.held).first[0]).first[0]};
            const span_t<string_t> all = {.first = names, .count = 2, .stride = sizeof(string_t)};
            const argument_kind_t said = kind == 0 ? argument_kind_t::value : argument_kind_t::owned;
            const argument_t filling[] = {{.address = &element, .size = sizeof(element), .kind = said}, _of(&one)};
            const argument_t renaming[] = {{.address = &text, .size = sizeof(text), .kind = said}};
            const argument_t renaming_all[] = {{.address = &all, .size = sizeof(all), .kind = said}};
            call_status_t status = which < 2 ? call(running, fill, filling, 2) : which < 4 ? call(running, rename, renaming, 1) : call(running, rename_all, renaming_all, 1);
            if (kind == 1)
            {
                PYCO_SCRIPT_CHECK(context, status == call_status_t::mismatched);
                wrongly++;
                continue;
            }
            bool right = status == call_status_t::returned;
            right = right && (which != 0 || (same_text(text_of(element.name), "two 1x") && elements_of(element.items).count == 3 && same_text(text_of(element.maybe.held), "m1")));
            right = right && (which != 1 || (same_text(text_of(element.name), "three 1x") && elements_of(element.items).count == 1));
            right = right && (which != 2 || same_text(text_of(text), "p1!")) && (which != 3 || same_text(text_of(text), "six 1!"));
            right = right && (which != 4 || (same_text(text_of(names[0]), "one 1!") && same_text(text_of(names[1]), "four 1!")));
            // And what the entry left in a span's elements is lent on.
            const argument_t again[] = {_of(&names[1])};
            right = right && (which != 4 || (call(running, rename, again, 1) == call_status_t::returned && same_text(text_of(names[1]), "four 1!!")));
            if (!right)
            {
                text_t why = trap_message(running);
                printf("element %u: status %u, `%.*s`\n", which, static_cast<uint32_t>(status), static_cast<int>(why.length), why.data);
            }
            PYCO_SCRIPT_CHECK(context, right);
        }
    }
    PYCO_SCRIPT_CHECK(context, wrongly == (PYCO_SCRIPT_ASSERTS != 0 ? 5 : 0));
    destroy(running);
    PYCO_SCRIPT_CHECK(context, core::live_count(&tracking) == 0 && core::error_count(&tracking) == 0);
    core::destroy(&tracking);
    destroy(program);
    destroy(host);
}

namespace
{
    struct lending_t
    {
        const program_t *program;
        context_t *running;
        function_t rename_all;
        core::array_t<string_t> names;
    };
} // namespace

// `count` strings made and lent for writing in a span: each looked for among as many the context holds.
static bool _lends(test::context_t *context, void *user_data, uint32_t count, double *seconds)
{
    lending_t *lending = static_cast<lending_t *>(user_data);
    PYCO_SCRIPT_UNUSED(context);
    release_results(lending->running); // what the size measured before this one left, which each word is looked for in
    bool made = core::resize(&lending->names, count);
    for (uint32_t index = 0; index < count && made; index++)
    {
        made = make_text(lending->running, _text("a name"), &lending->names.data[index]);
    }
    const span_t<string_t> all = {.first = lending->names.data, .count = count, .stride = sizeof(string_t)};
    const argument_t renaming[] = {_of(&all)};
    clock_t started = clock();
    made = made && call(lending->running, lending->rename_all, renaming, 1) == call_status_t::returned;
    seconds[0] = static_cast<double>(clock() - started) / CLOCKS_PER_SEC;
    return made && same_text(text_of(lending->names.data[count - 1]), "a name!");
}

void a_call_grows_with_what_it_is_lent(test::context_t *context)
{
    // AQ721: a span of strings lent for writing beside as many the context holds, its words looked up in a table.
    host_t *host = _host(context);
    program_t *program = _compiled(context, host, false);
    PYCO_SCRIPT_REQUIRE(context, program != nullptr);
    lending_t lending = {.program = program, .running = _context(context->allocator, program), .rename_all = find(program, "rename_all", "function(&mutable names span[string])"), .names = {.allocator = context->allocator}};
    const char *const PHASES[1] = {"a span of strings lent beside as many made"};
    PYCO_SCRIPT_UNUSED(test::grows_linearly(context, PHASES, 1, _lends, &lending, 100000));
    core::destroy(&lending.names);
    destroy(lending.running);
    destroy(program);
    destroy(host);
}

void what_is_made_between_entries_is_the_contexts(test::context_t *context)
{
    // Q2: between entries a host makes from the context's allocator, whatever the last entry had of its own, which its
    // host may take back whole once that has ended.
    static const char SCRIPT[] = "measured :: function(name string) int {\n    longer := name + \"!\"\n    return longer.length()\n}\n";
    program_t *program = nullptr;
    compiler_t *compiler = create_compiler({.allocator = context->allocator});
    PYCO_SCRIPT_CHECK(context, compile_text(compiler, {.data = SCRIPT, .length = sizeof(SCRIPT) - 1}, {}, &program) == compiled_t::compiled);
    destroy(compiler);
    PYCO_SCRIPT_REQUIRE(context, program != nullptr);
    core::tracking_allocator_t kept = {.parent = context->allocator};
    core::tracking_allocator_t entrys = {.parent = context->allocator};
    context_t *running = create_context({.allocator = core::allocator_of(&kept)});
    const function_t measured = find(program, "measured", "function(name string) int");
    string_t name = {};
    int32_t length = 0;
    PYCO_SCRIPT_CHECK(context, make_text(running, _text("a name of its own"), &name));
    for (uint32_t turn = 0; turn < 3; turn++)
    {
        const argument_t values[] = {_of(&name), _of(&length)};
        PYCO_SCRIPT_CHECK(context, call(running, measured, values, 2, {.run_allocator = core::allocator_of(&entrys), .step_budget = 0}) == call_status_t::returned && length == 18);
        PYCO_SCRIPT_CHECK(context, core::live_count(&entrys) == 0);
        const uint64_t held = core::live_count(&kept);
        PYCO_SCRIPT_CHECK(context, make_text(running, _text("a name of its own"), &name) && core::live_count(&entrys) == 0 && core::live_count(&kept) == held + 1);
    }
    destroy(running);
    PYCO_SCRIPT_CHECK(context, core::live_count(&kept) == 0 && core::live_count(&entrys) == 0 && core::error_count(&kept) == 0 && core::error_count(&entrys) == 0);
    core::destroy(&kept);
    core::destroy(&entrys);
    destroy(program);
}

void a_function_is_found_by_each_parameters_mode(test::context_t *context)
{
    // 20: a signature is the function's own, each parameter's mode with it: nine of one's and another's, three found.
    static const char SCRIPT[] = "mover :: struct { speed float }\n"
                                 "held :: function(m mover, n int) float { return m.speed }\n"
                                 "read :: function(&m mover, &n int) float { return m.speed }\n"
                                 "moved :: function(&mutable m mover, &mutable n int) float {\n    m.speed += 1.0\n    n += 1\n    return m.speed\n}\n";
    static const char *const NAMES[] = {"held", "read", "moved"};
    static const char *const MODES[] = {"", "&", "&mutable "};
    program_t *program = nullptr;
    compiler_t *compiler = create_compiler({.allocator = context->allocator});
    PYCO_SCRIPT_CHECK(context, compile_text(compiler, {.data = SCRIPT, .length = sizeof(SCRIPT) - 1}, {}, &program) == compiled_t::compiled);
    destroy(compiler);
    PYCO_SCRIPT_REQUIRE(context, program != nullptr);
    for (uint32_t name = 0; name < 3; name++)
    {
        for (uint32_t which = 0; which < 9; which++)
        {
            char signature[96];
            snprintf(signature, sizeof(signature), "function(%sm mover, %sn int) float", MODES[which / 3], MODES[which % 3]);
            const bool found = find(program, NAMES[name], signature)._of != nullptr;
            PYCO_SCRIPT_CHECK(context, found == (which / 3 == name && which % 3 == name));
        }
    }
    destroy(program);
}
