// tests/api/given_tests.cpp - a function of the script's in its host's hands (docs/language/20, "Function values",
// plans/007-boundary 04-3): each kind of function a script may pass, with what it captured, called by the host once,
// several times, as a batch and inside another entry, beside the same calls the script makes itself; what the handle is
// good for and what it is refused for; and what a host may not register.

#include "cases.h"

#include <pyco-script/pyco_script.h>
#include <pyco-script/src/api/api.h>

#include <stdio.h>
#include <string.h>

using namespace pyco_script;

namespace
{
    // What the host's functions were given last, for the calls that come too late.
    struct kept_t
    {
        function_t handle;
        context_t *other;  // one whose call gave none
        call_status_t status;
        char said[256];
        uint32_t done;
        trap_t trapped;
        char rendered[512];
        call_status_t stale; // of an earlier call's handle, used inside a call that has one of its own
    };
} // namespace

template <typename type> static argument_t _at(const type *value)
{
    return {.address = value, .size = static_cast<uint32_t>(sizeof(type)), .kind = argument_kind_t::value};
}

static void _keep_text(char *to, size_t capacity, text_t text)
{
    snprintf(to, capacity, "%.*s", static_cast<int>(text.length), text.data);
}

// `apply(change, value)`: what `change` gives of `value`.
static void _apply(host_call_t *call, void *)
{
    kept_t *kept = static_cast<kept_t *>(user_data(call));
    context_t *context = context_of(call);
    const int32_t value = argument(call, 1, value_type_t::int32).int32;
    int32_t given = 0;
    const argument_t values[] = {_at(&value), _at(&given)};
    kept->handle = argument_function(call, 0);
    kept->status = pyco_script::call(context, kept->handle, values, 2);
    if (kept->status == call_status_t::trapped)
    {
        kept->trapped = trap_frame(context, trap_frame_count(context) - 1);
        _keep_text(kept->rendered, sizeof(kept->rendered), render_trap(context));
        given = -1;
    }
    give(call, 0, {.type = value_type_t::int32, .as = {.int32 = given}});
}

// `fold(joined, words)`: a text made of `words`, one call after another, each with the text so far.
static void _fold(host_call_t *call, void *)
{
    context_t *context = context_of(call);
    const array_t<string_t> words = *static_cast<const array_t<string_t> *>(argument_bytes(call, 1, sizeof(array_t<string_t>)));
    string_t so_far = {};
    bool right = true;
    for (uint32_t index = 0; index < elements_of(words).count && right; index++)
    {
        const argument_t values[] = {_at(&so_far), _at(&elements_of(words).first[index]), _at(&so_far)};
        right = pyco_script::call(context, argument_function(call, 0), values, 3) == call_status_t::returned;
    }
    give_bytes(call, 0, &so_far, sizeof(so_far));
}

// `over(work, values, step)`: `work` over each of the values, as one batch.
static void _over(host_call_t *call, void *)
{
    kept_t *kept = static_cast<kept_t *>(user_data(call));
    context_t *context = context_of(call);
    const span_t<int32_t> all = *static_cast<const span_t<int32_t> *>(argument_bytes(call, 1, sizeof(span_t<int32_t>)));
    const int32_t step = argument(call, 2, value_type_t::int32).int32;
    const batch_value_t values[] = {{.value = _at(all.first), .stride = all.stride}, {.value = _at(&step), .stride = 0}};
    kept->status = run_batch(context, argument_function(call, 0), all.count, values, 2);
    kept->done = elements_done(context);
    if (kept->status == call_status_t::trapped)
    {
        kept->trapped = trap_frame(context, trap_frame_count(context) - 1);
        _keep_text(kept->rendered, sizeof(kept->rendered), render_trap(context));
    }
}

// `late()`: the handle that an earlier call was given, used once that has returned.
static void _late(host_call_t *call, void *)
{
    kept_t *kept = static_cast<kept_t *>(user_data(call));
    context_t *context = context_of(call);
    const int32_t value = 1;
    int32_t given = 0;
    const argument_t values[] = {_at(&value), _at(&given)};
    kept->status = pyco_script::call(context, kept->handle, values, 2);
    _keep_text(kept->said, sizeof(kept->said), trap_message(context));
}

// `again(change, value)`: the handle that an earlier call was given, and then its own.
static void _again(host_call_t *call, void *)
{
    kept_t *kept = static_cast<kept_t *>(user_data(call));
    context_t *context = context_of(call);
    const int32_t value = argument(call, 1, value_type_t::int32).int32;
    int32_t given = -1;
    const argument_t values[] = {_at(&value), _at(&given)};
    kept->stale = pyco_script::call(context, kept->handle, values, 2);
    bool own = pyco_script::call(context, argument_function(call, 0), values, 2) == call_status_t::returned;
    give(call, 0, {.type = value_type_t::int32, .as = {.int32 = own ? given : -2}});
}

// `both(first, second, value)`: what `first` gives, while `other` calls `second` by the handle of this call.
static void _both(host_call_t *call, void *)
{
    kept_t *kept = static_cast<kept_t *>(user_data(call));
    const int32_t value = argument(call, 2, value_type_t::int32).int32;
    int32_t given = -1;
    const argument_t values[] = {_at(&value), _at(&given)};
    kept->handle = argument_function(call, 1);
    kept->status = pyco_script::call(context_of(call), argument_function(call, 0), values, 2);
    give(call, 0, {.type = value_type_t::int32, .as = {.int32 = given}});
}

// `other(value)`: what the function whose handle was kept gives, that of a call which stands around this one.
static void _other(host_call_t *call, void *)
{
    kept_t *kept = static_cast<kept_t *>(user_data(call));
    const int32_t value = argument(call, 0, value_type_t::int32).int32;
    int32_t given = -1;
    const argument_t values[] = {_at(&value), _at(&given)};
    PYCO_SCRIPT_UNUSED(pyco_script::call(context_of(call), kept->handle, values, 2)); // -1 where it is refused
    give(call, 0, {.type = value_type_t::int32, .as = {.int32 = given}});
}

static const char TOOLS[] = "export tripled :: function(n int) int { return n * 3 }\n";

static const char SCRIPT[] = R"(import scene
import math
import tools

pair :: struct { name string, tags []string, at vec3 }

twice :: function(n int) int { return n * 2 }
largest :: function[T](a T) T { return a }
own :: function(change function(int) int, n int) int { return change(n) }
passed_on :: function(change function(int) int, n int) int { return scene.apply(change, n) }
own_fold :: function(joined function(string, string) string, words []string) string {
    all := ""
    for word in words {
        all = joined(all, word)
    }
    return all
}
drive :: function(how function(function(int) int, int) int, change function(int) int, n int) int { return how(change, n) }
worker :: interface { run :: function(change function(int) int, n int) int }
driver :: struct { base int }
driver.run :: function(change function(int) int, n int) int { return scene.apply(change, n) + this.base }
plain :: struct { factor int }
plain.run :: function(change function(int) int, n int) int { return change(n) * this.factor }
through :: function(with worker, n int) int {
    offset := n * 5
    return with.run(function(v int) int { return v + offset }, n) + with.run(twice, n)
}
own_over :: function(work function(&mutable int, int), &mutable values span[int], step int) {
    for &mutable value in values {
        work(&mutable value, step)
    }
}

export same :: function(n int) int {
    offset := n * 3
    words := ["w{n}", "x", "a longer word than the rest {n}"]
    held := pair { .name = "held {n}", .tags = words, .at = vec3(1.0, 2.0, float(n)) }
    if scene.apply(twice, n) != own(twice, n) {
        return 1
    }
    if scene.apply(function(v int) int { return v + offset }, n) != n + offset {
        return 2
    }
    if scene.apply(largest[int], n) != n {
        return 3
    }
    if scene.apply(abs, -n) != own(abs, -n) {
        return 4
    }
    if scene.apply(scene.halved, n) != own(scene.halved, n) {
        return 5
    }
    if passed_on(function(v int) int { return v * offset + held.tags.length() }, n) != n * offset + 3 {
        return 6
    }
    if scene.apply(function(v int) int { return held.name.length() + held.tags[2].length() + int(held.at.z) + v }, 1) != held.name.length() + words[2].length() + n + 1 {
        return 7
    }
    if scene.apply(function(v int) int { return scene.apply(function(w int) int { return w + offset }, v) * 2 }, 5) != (5 + offset) * 2 {
        return 8
    }
    if scene.fold(function(all string, word string) string { return "{all}{word}/{offset};" }, words) != own_fold(function(all string, word string) string { return "{all}{word}/{offset};" }, words) {
        return 9
    }
    theirs := [1, 2, 3, n]
    mine := [1, 2, 3, n]
    scene.over(function(&mutable value int, step int) { value = value * step + offset }, &mutable theirs, 7)
    own_over(function(&mutable value int, step int) { value = value * step + offset }, &mutable mine, 7)
    if theirs != mine {
        return 10
    }
    if scene.applied(function(v int) int { return v - offset }, n) != n - offset || scene.applied(twice, n) != n * 2 {
        return 11
    }
    count := n
    text, length := scene.told(function(name string, &tags []string, &mutable sum int) (string, int) {
        sum += tags.length() + offset
        return "{name}:{tags[0]}:{offset}", name.length()
    }, "a name", words, &mutable count)
    if text != "a name:w{n}:{offset}" || length != 6 || count != n + 3 + offset {
        return 12
    }
    first := scene.both(function(v int) int { return scene.other(v + offset) + 1 }, function(v int) int { return v * 10 + words.length() }, n)
    if first != (n + offset) * 10 + 4 {
        return 13
    }
    if scene.apply(tools.tripled, n) != n * 3 || passed_on(tools.tripled, n) != n * 3 {
        return 14
    }
    if drive(scene.apply, twice, n) != n * 2 || drive(own, tools.tripled, n) != n * 3 || drive(scene.apply, function(v int) int { return v + offset }, n) != n + offset {
        return 15
    }
    if through(driver { .base = 100 }, n) != n * 6 + n * 2 + 200 || through(plain { .factor = 7 }, n) != (n * 6 + n * 2) * 7 {
        return 16
    }
    return 0
}

export bad :: function(n int) int {
    return scene.apply(function(v int) int { return 10 / (v - n) }, n) * 100 + scene.apply(twice, 4)
}
export bad_over :: function(n int) []int {
    values := [1, 2, 3, 4]
    scene.over(function(&mutable value int, step int) { value = 12 / (value - n) + step }, &mutable values, 0)
    return values
}
export too_late :: function() int {
    given := scene.apply(twice, 21)
    scene.late()
    return given
}
export too_late_again :: function() int {
    return scene.apply(twice, 21) + scene.again(function(v int) int { return v + 1 }, 7)
}
)";

static int32_t _halved(int32_t value)
{
    return value / 2;
}

// `apply` and `over` by C++'s own types.
static int32_t _applied(host_call_t *call, entry_t<int32_t(int32_t)> change, int32_t value)
{
    int32_t given = 0;
    kept_t *kept = static_cast<kept_t *>(user_data(call));
    kept->status = pyco_script::call(context_of(call), change, &given, value);
    return kept->status == call_status_t::returned ? given : -1;
}

static values_t<string_t, int32_t> _told(host_call_t *call, const entry_t<values_t<string_t, int32_t>(text_t, const array_t<string_t> &, int32_t &)> &work, text_t name, const array_t<string_t> &tags, int32_t &count)
{
    values_t<string_t, int32_t> given = {};
    kept_t *kept = static_cast<kept_t *>(user_data(call));
    kept->status = pyco_script::call(context_of(call), work, &given, name, tags, count);
    return given;
}

static host_t *_host(test::context_t *context, kept_t *)
{
    host_t *host = create_host(context->allocator);
    module_t scene = add_module(host, "scene");
    const function_row_t rows[] = {{.name = "apply", .signature = "function(change function(int) int, value int) int", .called = _apply, .effect = effect_t::may_call_script},
                                   {.name = "fold", .signature = "function(joined function(string, string) string, words []string) string", .called = _fold, .effect = effect_t::may_call_script},
                                   {.name = "over", .signature = "function(work function(&mutable int, int), &mutable values span[int], step int)", .called = _over, .effect = effect_t::may_call_script},
                                   {.name = "late", .signature = "function()", .called = _late, .effect = effect_t::may_call_script},
                                   {.name = "again", .signature = "function(change function(int) int, value int) int", .called = _again, .effect = effect_t::may_call_script},
                                   {.name = "both", .signature = "function(first function(int) int, second function(int) int, value int) int", .called = _both, .effect = effect_t::may_call_script},
                                   {.name = "other", .signature = "function(value int) int", .called = _other, .effect = effect_t::may_call_script}};
    for (const function_row_t &row : rows)
    {
        PYCO_SCRIPT_CHECK(context, add_function(scene, &row));
    }
    const function_options_t enters = {.effect = effect_t::may_call_script, .traps = {}};
    PYCO_SCRIPT_CHECK(context, add_function(scene, "halved", _halved, {.effect = effect_t::pure, .traps = {}}) && add_function(scene, "applied", _applied, enters) && add_function(scene, "told", _told, enters) && is_valid(host));
    printf("%.*s", static_cast<int>(host_errors(host).length), host_errors(host).data);
    return host;
}

static program_t *_compiled(test::context_t *context, host_t *host, bool unoptimized)
{
    program_t *program = nullptr;
    compiler_t *compiler = create_compiler({.allocator = context->allocator});
    compile_options_t options = {.host = host};
    options.unoptimized = unoptimized;
    static const api_file_t FILES[] = {{"main.pyco", SCRIPT}, {"tools.pyco", TOOLS}};
    const api_files_t files = {FILES, PYCO_SCRIPT_COUNT_OF(FILES)};
    options.root = text_of("main.pyco");
    options.files = source_files(&files);
    if (compile(compiler, options, &program) != compiled_t::compiled)
    {
        printf("%.*s%.*s", static_cast<int>(diagnostics_text(compiler).length), diagnostics_text(compiler).data, static_cast<int>(fault(compiler).length), fault(compiler).data);
    }
    destroy(compiler);
    return program;
}

void a_script_gives_its_host_every_function(test::context_t *context)
{
    kept_t kept = {};
    host_t *host = _host(context, &kept);
    for (uint32_t which = 0; which < 4; which++) // each level, the stacks still and moved at every call
    {
        program_t *program = _compiled(context, host, which < 2);
        PYCO_SCRIPT_REQUIRE(context, program != nullptr);
        core::tracking_allocator_t tracking = {.parent = context->allocator};
        context_t *running = create_context({.allocator = core::allocator_of(&tracking), .user_data = &kept});
        running->machine.relocate_at_every_call = which % 2 == 1;
        const entry_t<int32_t(int32_t)> same = find_entry<int32_t(int32_t)>(program, "same");
        for (int32_t n = 1; n < 6; n++)
        {
            int32_t gave = -1;
            const call_status_t status = call(running, same, &gave, n);
            if (status != call_status_t::returned || gave != 0)
            {
                printf("same(%d) at %u: status %u, gave %d, %.*s\n", n, which, static_cast<uint32_t>(status), gave, static_cast<int>(render_trap(running).length), render_trap(running).data);
            }
            PYCO_SCRIPT_CHECK(context, status == call_status_t::returned && gave == 0);
        }
        // A trap in it is the host's function's to read, and what it did goes on.
        int32_t gave = 0;
        PYCO_SCRIPT_CHECK(context, call(running, find_entry<int32_t(int32_t)>(program, "bad"), &gave, 5) == call_status_t::returned && gave == -100 + 8 && kept.trapped.kind == trap_kind_t::division_by_zero && kept.trapped.has_source && !kept.trapped.has_element);
        array_t<int32_t> values = {};
        PYCO_SCRIPT_CHECK(context, call(running, find_entry<array_t<int32_t>(int32_t)>(program, "bad_over"), &values, 3) == call_status_t::returned && kept.done == 2 && kept.status == call_status_t::trapped && kept.trapped.has_element && kept.trapped.element == 2);
        PYCO_SCRIPT_CHECK(context, elements_of(values).count == 4 && elements_of(values).first[0] == -6 && elements_of(values).first[1] == -12 && elements_of(values).first[2] == 3 && elements_of(values).first[3] == 4);
        // Kept past its call.
        PYCO_SCRIPT_CHECK(context, call(running, find_entry<int32_t()>(program, "too_late"), &gave) == call_status_t::returned && gave == 42 && kept.status == call_status_t::mismatched && strcmp(kept.said, "the handle is of a function that a script gave a call which has returned: it is good inside that call alone") == 0);
        PYCO_SCRIPT_CHECK(context, call(running, find_entry<int32_t()>(program, "too_late_again"), &gave) == call_status_t::returned && gave == 42 + 8 && kept.stale == call_status_t::mismatched);
        const int32_t one = 1;
        const argument_t late[] = {_at(&one), _at(&gave)};
        PYCO_SCRIPT_CHECK(context, call(running, kept.handle, late, 2) == call_status_t::mismatched);
        context_t *other = create_context({.allocator = context->allocator});
        PYCO_SCRIPT_CHECK(context, call(other, kept.handle, late, 2) == call_status_t::mismatched && same_text(trap_message(other), "the handle is of a function that a script gave another context's call"));
        destroy(other);
        destroy(running);
        PYCO_SCRIPT_CHECK(context, core::live_count(&tracking) == 0 && core::error_count(&tracking) == 0);
        core::destroy(&tracking);
        destroy(program);
    }
    destroy(host);
}

// ---- a function with no source --------------------------------------------------------------------------------------

namespace
{
    struct sourceless_t
    {
        host_trap_t picky;
        call_status_t status;
        trap_t trapped;
        uint32_t frames;
        uint32_t done;
        char rendered[256];
    };
} // namespace

// `each(change, values, results)`: what `change` gives of each value, as one batch, and what its trap was.
static void _each(host_call_t *call, void *)
{
    sourceless_t *met = static_cast<sourceless_t *>(user_data(call));
    context_t *context = context_of(call);
    const span_t<const int32_t> all = *static_cast<const span_t<const int32_t> *>(argument_bytes(call, 1, sizeof(span_t<const int32_t>)));
    const span_t<int32_t> to = *static_cast<const span_t<int32_t> *>(argument_bytes(call, 2, sizeof(span_t<int32_t>)));
    const batch_value_t values[] = {{.value = _at(all.first), .stride = all.stride}, {.value = _at(to.first), .stride = to.stride}};
    met->status = run_batch(context, argument_function(call, 0), all.count, values, 2);
    met->done = elements_done(context);
    met->frames = trap_frame_count(context);
    met->trapped = trap_frame(context, 0);
    _keep_text(met->rendered, sizeof(met->rendered), render_trap(context));
}

static int32_t _picky(host_call_t *call, int32_t value)
{
    if (value == 3)
    {
        raise(call, static_cast<const sourceless_t *>(user_data(call))->picky);
    }
    return value + 100;
}

void a_batch_of_a_function_with_no_source_tells_its_element(test::context_t *context)
{
    // A built-in and another function of the host's stand in no source, so the entry's frame has no place: it says the
    // element all the same, and what the elements before it gave is there. One the script wrote says its place too.
    static const char *const TEXT = "import scene\n\n"
                                    "steep :: function(value int) int { return 12 / (value - 3) }\n\n"
                                    "export run :: function(which int) []int {\n"
                                    "    values := [1, -2, 3, 4]\n"
                                    "    if which == 0 {\n        values[2] = -2147483647 - 1\n    }\n"
                                    "    results := [0, 0, 0, 0]\n"
                                    "    if which == 0 {\n        scene.each(abs, values, &mutable results)\n    } else if which == 1 {\n        scene.each(scene.picky, values, &mutable results)\n"
                                    "    } else {\n        scene.each(steep, values, &mutable results)\n    }\n"
                                    "    return results\n}\n";
    struct told_t
    {
        int32_t results[4];
        trap_kind_t kind;
        bool has_source;
        const char *rendered;
    };
    static constexpr told_t TOLD[] = {{{1, 2, 0, 0}, trap_kind_t::integer_overflow, false, "integer_overflow in abs, element 2\n"},
                                      {{101, 98, 0, 0}, trap_kind_t::host_trap, false, "scene.wrong in scene.picky, element 2\n"},
                                      {{-6, -2, 0, 0}, trap_kind_t::division_by_zero, true, "division_by_zero in steep at main.pyco:3:46, element 2\n"}};
    sourceless_t met = {};
    host_t *host = create_host(context->allocator);
    module_t scene = add_module(host, "scene");
    met.picky = add_trap(scene, "wrong");
    const function_row_t row = {.name = "each", .signature = "function(change function(int) int, &values span[int], &mutable results span[int])", .called = _each, .effect = effect_t::may_call_script};
    PYCO_SCRIPT_CHECK(context, add_function(scene, &row) && add_function(scene, "picky", _picky, {.effect = effect_t::writes, .traps = {.first = &met.picky, .count = 1, .stride = 0}}) && is_valid(host));
    for (uint32_t level = 0; level < 2; level++)
    {
        program_t *program = nullptr;
        compiler_t *compiler = create_compiler({.allocator = context->allocator});
        compile_options_t options = {.host = host};
        options.unoptimized = level == 0;
        const compiled_t compiled = compile_text(compiler, {.data = TEXT, .length = static_cast<uint32_t>(strlen(TEXT))}, options, &program);
        printf("%.*s", static_cast<int>(diagnostics_text(compiler).length), diagnostics_text(compiler).data);
        PYCO_SCRIPT_REQUIRE(context, compiled == compiled_t::compiled);
        context_t *running = create_context({.allocator = context->allocator, .user_data = &met});
        for (int32_t which = 0; which < 3; which++)
        {
            const told_t &told = TOLD[which];
            array_t<int32_t> results = {};
            bool right = call(running, find_entry<array_t<int32_t>(int32_t)>(program, "run"), &results, which) == call_status_t::returned && elements_of(results).count == 4 && memcmp(elements_of(results).first, told.results, sizeof(told.results)) == 0;
            right = right && met.status == call_status_t::trapped && met.done == 2 && met.frames == 1 && met.trapped.kind == told.kind && met.trapped.has_element && met.trapped.element == 2 && met.trapped.has_source == told.has_source && strcmp(met.rendered, told.rendered) == 0;
            if (!right)
            {
                printf("%d at %u: status %u, %u done, %u frames, element %u of %u, source %u: %s", which, level, static_cast<uint32_t>(met.status), met.done, met.frames, met.trapped.element, met.trapped.has_element ? 1u : 0u, met.trapped.has_source ? 1u : 0u, met.rendered);
            }
            PYCO_SCRIPT_CHECK(context, right);
        }
        destroy(running);
        destroy(program);
        destroy(compiler);
    }
    destroy(host);
}
