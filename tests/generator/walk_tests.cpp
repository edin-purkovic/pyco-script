// tests/generator/walk_tests.cpp - generated programs called by a host that knows only what they say of themselves
// (differential/host_walk.h, plans/007-boundary 07-5), and that host held to see what it looks for: two programs that
// differ in one thing each, walked as if they were one program's two levels.

#include "cases.h"

#include "differential/host_walk.h"
#include "generator/generator.h"
#include "test_host/test_host.h"

#include <stdio.h>
#include <string.h>

using namespace pyco_script;

// Programs a run walks, and how many calls or batches of each entry.
static constexpr uint32_t WALKED_PROGRAMS = 120;
static constexpr uint32_t WALKED_ROUNDS = 3;
// Calls refused for another program's text that a whole run makes: few entries take a text, so a run whose programs
// held too few goes on, to four times as many programs.
static constexpr uint32_t WALKED_ANOTHERS = 11;
static constexpr uint32_t WALKED_PROGRAMS_MOST = WALKED_PROGRAMS * 4;

void a_host_calls_every_program_alike(test::context_t *context)
{
    const uint64_t seed = test::seed(context);
    test::random_t random = {.state = seed};
    differential::walk_report_t all = {};
    uint32_t walked = 0;
    bool whole = true;
    const uint32_t inputs = test::iterations(context, WALKED_PROGRAMS);
    for (uint32_t input = 0; whole && (input < inputs || (inputs == WALKED_PROGRAMS && input < WALKED_PROGRAMS_MOST && all.anothers < WALKED_ANOTHERS)); input++)
    {
        generator::program_t program = {.allocator = context->allocator};
        PYCO_SCRIPT_REQUIRE(context, generator::generate(&random, generator::DEFAULT_OPTIONS, &program));
        core::array_t<differential::hosted_file_t> files = {.allocator = context->allocator};
        for (uint32_t file = 0; file < program.files.count; file++)
        {
            PYCO_SCRIPT_REQUIRE(context, core::push(&files, {.path = generator::path(&program, file), .text = generator::text(&program, file)}));
        }
        differential::walk_report_t report = {};
        whole = differential::walk_files(context->allocator, {.data = files.data, .count = files.count}, WALKED_ROUNDS, test::next(&random), &report);
        if (!whole)
        {
            printf("a host's walk, seed %llu, input %u: %.*s\n", static_cast<unsigned long long>(seed), input, static_cast<int>(report.difference.bytes.count), report.difference.bytes.data);
            for (uint32_t file = 0; file < files.count; file++)
            {
                printf("# file: %.*s\n%.*s\n", static_cast<int>(files.data[file].path.length), files.data[file].path.data, static_cast<int>(files.data[file].text.length), files.data[file].text.data);
            }
        }
        walked++;
        differential::add(&all, report);
        differential::destroy(&report);
        core::destroy(&files);
        generator::destroy(&program);
    }
    differential::print("pyco-script-generator-tests: a host's walk", walked, all);
    PYCO_SCRIPT_CHECK(context, whole);
    // Each thing it does, over a sample, and by itself, so a failure names the one that was drawn too seldom; the line
    // above gives its count.
    if (whole && walked >= WALKED_PROGRAMS)
    {
        PYCO_SCRIPT_CHECK(context, all.calls > 5000);
        PYCO_SCRIPT_CHECK(context, all.trapped > 100);
        PYCO_SCRIPT_CHECK(context, all.batches > 2000);
        PYCO_SCRIPT_CHECK(context, all.kept > 100);
        PYCO_SCRIPT_CHECK(context, all.given_again > 100);
        PYCO_SCRIPT_CHECK(context, all.spoiled > 500);
        PYCO_SCRIPT_CHECK(context, all.anothers >= WALKED_ANOTHERS);
        PYCO_SCRIPT_CHECK(context, all.echoed > 2000);
    }
}

// ---- what the walk sees ---------------------------------------------------------------------------------------------

// `text`, with the `main` that the test host expects of each program after it.
static program_t *_compiled(test::context_t *context, const char *text)
{
    char whole[1024];
    const int32_t length = snprintf(whole, sizeof(whole), "%s\nmain :: function() int {\n    return 0\n}\n", text);
    PYCO_SCRIPT_ASSERT(length > 0 && length < static_cast<int32_t>(sizeof(whole)), "a planted program of the room's size");
    compiler_t *compiler = create_compiler({.allocator = context->allocator});
    program_t *program = nullptr;
    const compiled_t status = compile_text(compiler, {.data = whole, .length = static_cast<uint32_t>(length)}, {.work_budgets = true, .host = test_host::shared()}, &program);
    if (status != compiled_t::compiled)
    {
        const text_t said = diagnostics_text(compiler);
        printf("%.*s\n", static_cast<int>(said.length), said.data);
    }
    destroy(compiler);
    return program;
}

static bool _says(core::string_view_t said, const char *what)
{
    const uint32_t length = static_cast<uint32_t>(strlen(what));
    bool found = false;
    for (uint32_t at = 0; at + length <= said.length && !found; at++)
    {
        found = memcmp(said.data + at, what, length) == 0;
    }
    return found;
}

void the_walk_sees_each_difference(test::context_t *context)
{
    // Two texts of one shape, as if they were one program at two levels, and the words the walk has for what differs. A
    // walk ends at the first difference, a call's or a batch's as its seed draws them, so what both look for is walked
    // by one seed after another until each has said it.
    constexpr uint32_t SEEDS = 64;
    static const struct
    {
        const char *what;
        const char *one;
        const char *other;
        const char *said;    // null where nothing does
        const char *batched; // the same as a batch's comparison says it, where it makes one of its own (AQ813)
    } PLANTED[] = {
        {"one program", "go :: function(a int) int { return a }\n", "go :: function(a int) int { return a }\n", nullptr, nullptr},
        {"a result", "go :: function(a int) int { return wrapping_add(a, 1) }\n", "go :: function(a int) int { return wrapping_add(a, 2) }\n", "the two levels give or write another value: ", "a batch and its calls give or write another value: "},
        {"a string in a struct in an array", "s :: struct { n int, t string }\n\ngo :: function() []s { return [s { .t = \"a\" }] }\n",
         "s :: struct { n int, t string }\n\ngo :: function() []s { return [s { .t = \"b\" }] }\n", "the two levels give or write another value: ", "a batch and its calls give or write another value: "},
        {"a map's value", "go :: function() [int: ?string] { return [1: \"a\"] }\n", "go :: function() [int: ?string] { return [1: none] }\n", "the two levels give or write another value: ", "a batch and its calls give or write another value: "},
        {"what is written", "go :: function(&mutable a int) { a = 5 }\n", "go :: function(&mutable a int) { a = 6 }\n", "the two levels give or write another value: ", "a batch and its calls give or write another value: "},
        {"what is written into a span", "go :: function(&mutable a span[int]) {\n    for index in 0 ..< a.length() { a[index] = 5 }\n}\n",
         "go :: function(&mutable a span[int]) {\n    for index in 0 ..< a.length() { a[index] = 6 }\n}\n", "the two levels give or write another value: ", "a batch and its calls give or write another value: "},
        {"a trap for a return", "go :: function(a int) int {\n    assert(false)\n    return a\n}\n", "go :: function(a int) int { return a }\n", "it ends unlike: ", nullptr},
        {"another trap", "go :: function() int {\n    assert(false)\n    return 1\n}\n", "go :: function() int { return must(?int{}) }\n", "it traps unlike", nullptr},
        {"what the test host is told", "import test\n\ngo :: function() { test.log(\"a\") }\n", "import test\n\ngo :: function() { test.log(\"b\") }\n", "the test host was told otherwise", nullptr},
        {"how many steps it takes", "go :: function() {\n    for index in 0 ..< 5 { _ = index }\n}\n", "go :: function() {\n    for index in 0 ..< 50 { _ = index }\n}\n", "the two levels count other steps: ", nullptr},
        {"an echo of a value", "walk_given_0 :: function(value int) int { return if value == 7 then 8 else value }\n", "walk_given_0 :: function(value int) int { return if value == 7 then 8 else value }\n",
         "what it was given isn't what came back", "what a batch was given isn't what came back"},
        {"an echo of what is written", "walk_put_0 :: function(&mutable to string, value string) { to = value + \".\" }\n", "walk_put_0 :: function(&mutable to string, value string) { to = value + \".\" }\n",
         "what it was given isn't what came back", "what a batch was given isn't what came back"},
        {"an interface's value under what can be without one", "meter :: interface { read :: function() int }\nspot :: struct { x int }\nrec :: struct { p0 spot, p1 ?[]meter, p2 spot }\n\ngo :: function(value rec) int { return value.p0.x }\n",
         "meter :: interface { read :: function() int }\nspot :: struct { x int }\nrec :: struct { p0 spot, p1 ?[]meter, p2 spot }\n\ngo :: function(value rec) int { return value.p0.x }\n", nullptr, nullptr},
        {"another name", "go :: function() {}\n", "gone :: function() {}\n", "the two levels declare unlike", nullptr},
    };
    for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(PLANTED); index++)
    {
        program_t *programs[2] = {_compiled(context, PLANTED[index].one), _compiled(context, PLANTED[index].other)};
        PYCO_SCRIPT_REQUIRE(context, programs[0] != nullptr && programs[1] != nullptr);
        const char *const words[2] = {PLANTED[index].said, PLANTED[index].batched};
        bool told[2] = {words[0] == nullptr, words[1] == nullptr};
        bool right = true;
        for (uint32_t seed = 1; right && seed <= SEEDS && (seed == 1 || !told[0] || !told[1]); seed++)
        {
            differential::walk_report_t report = {};
            const bool whole = differential::walk(context->allocator, programs[0], programs[1], 200, seed, &report);
            const core::string_view_t said = core::view(&report.difference);
            const bool by_call = words[0] != nullptr && _says(said, words[0]);
            const bool by_batch = words[1] != nullptr && _says(said, words[1]);
            right = words[0] == nullptr ? whole && said.length == 0 : !whole && (by_call || by_batch);
            told[0] = told[0] || by_call;
            told[1] = told[1] || by_batch;
            if (!right)
            {
                printf("%s, seed %u: %s, `%.*s`\n", PLANTED[index].what, seed, whole ? "whole" : "it differs", static_cast<int>(said.length), said.data);
            }
            differential::destroy(&report);
        }
        if (right && (!told[0] || !told[1]))
        {
            printf("%s: never told by %s in %u walks\n", PLANTED[index].what, told[0] ? "a batch" : "a call", SEEDS);
        }
        PYCO_SCRIPT_CHECK(context, right && told[0] && told[1]);
        destroy(programs[0]);
        destroy(programs[1]);
    }
}
