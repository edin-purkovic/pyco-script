// tests/api/compile_tests.cpp - compiling through the public API (plans/003 09 R6, R13): a program of a host's files,
// its diagnostics read back as structs and rendered as text and JSON, an unsupported construct named, and the float
// environment at compile, so a folded float has the bits a run gives whatever the host's register.

#include "cases.h"

#include <pyco-script/src/api/api.h>
#include <pyco-script/src/compile_time/compile_time.h>
#include <pyco-script/src/core/float_environment.h>
#include <pyco-script/src/core/scalars.h>

#include <stdio.h>
#include <string.h>
#include <time.h>

using namespace pyco_script;

// Whether `text` holds `part`.
static bool _contains(text_t text, const char *part)
{
    size_t length = strlen(part);
    for (size_t at = 0; at + length <= text.length; at++)
    {
        if (memcmp(text.data + at, part, length) == 0)
        {
            return true;
        }
    }
    return false;
}

static const value_type_t INT32[] = {value_type_t::int32};

static const char SUM[] = "add :: function(a int, b int) int {\n    return a + b\n}\n\nmain :: function() int {\n    return add(2, 3)\n}\n";

void a_host_compiles_a_program_of_its_files(test::context_t *context)
{
    // Compiled at both levels, its entry runs: the optimized program and the unoptimized give the same results.
    compiler_t *compiler = create_compiler({.allocator = context->allocator});
    PYCO_SCRIPT_REQUIRE(context, compiler != nullptr);
    context_t *machine = create_context({.allocator = context->allocator, .recursion_limit = 0, .step_budget = 0, .register_capacity = 0});
    for (uint32_t level = 0; level < 2 && machine; level++)
    {
        compiled_t compiled = compiled_t::none;
        program_t *program = compile_printed(compiler, SUM, {.root = {}, .files = {}, .required_entry = text_of("main"), .unoptimized = level == 0, .without_debug_info = false, .warnings_as_errors = false}, &compiled);
        PYCO_SCRIPT_CHECK(context, compiled == compiled_t::compiled && program != nullptr && diagnostic_count(compiler) == 0);
        if (program)
        {
            function_t main = find(program, text_of("main"), {.parameters = nullptr, .parameter_count = 0, .results = INT32, .result_count = 1});
            value_t result = {};
            PYCO_SCRIPT_CHECK(context, call(machine, main, nullptr, 0, &result, 1) == call_status_t::returned && result.type == value_type_t::int32 && result.as.int32 == 5);
            destroy(program);
        }
    }
    PYCO_SCRIPT_CHECK(context, machine != nullptr);
    destroy(machine);
    destroy(compiler);
}

void diagnostics_read_back_as_structs_text_and_json(test::context_t *context)
{
    // An undefined name: E0202 at its line and column, then the same rendered for people and as JSON; an index past the
    // list a zero diagnostic, the host's error as a value (V8); the next compile replaces them.
    compiler_t *compiler = create_compiler({.allocator = context->allocator});
    PYCO_SCRIPT_REQUIRE(context, compiler != nullptr);
    compiled_t compiled = compiled_t::none;
    program_t *program = compile_printed(compiler, "main :: function() int {\n    return missing\n}\n", {}, &compiled);
    PYCO_SCRIPT_CHECK(context, compiled == compiled_t::failed && program == nullptr && diagnostic_count(compiler) == 1);
    if (diagnostic_count(compiler) == 1)
    {
        diagnostic_t shown = diagnostic(compiler, 0);
        PYCO_SCRIPT_CHECK(context, same_text(shown.code, "E0202") && shown.severity == severity_t::error && same_text(shown.position.file, "main.pyco"));
        PYCO_SCRIPT_CHECK(context, shown.position.line == 2 && shown.position.column == 12 && shown.position.end_line == 2 && shown.position.end_column == 19 && shown.message.length > 0);
    }
    diagnostic_t past = diagnostic(compiler, diagnostic_count(compiler));
    PYCO_SCRIPT_CHECK(context, past.code.length == 0 && past.message.length == 0 && past.position.line == 0 && past.position.file.length == 0);
    text_t rendered = diagnostics_text(compiler);
    text_t json = diagnostics_json(compiler);
    PYCO_SCRIPT_CHECK(context, _contains(rendered, "E0202"));
    PYCO_SCRIPT_CHECK(context, json.length > 0 && json.data[0] == '{' && _contains(json, "\"E0202\""));
    program = compile_printed(compiler, SUM, {.root = {}, .files = {}, .required_entry = text_of("main"), .unoptimized = false, .without_debug_info = false, .warnings_as_errors = false}, &compiled);
    PYCO_SCRIPT_CHECK(context, compiled == compiled_t::compiled && diagnostic_count(compiler) == 0);
    destroy(program);
    destroy(compiler);
}

void an_unsupported_construct_is_named(test::context_t *context)
{
    // A construct beyond the checker's subset, a generic struct, is neither an error nor a program: the compile names
    // it. A struct compiles since 005/01's compiler (R20's 01-3), at O0 and optimized alike, whether a function uses it
    // or not.
    compiler_t *compiler = create_compiler({.allocator = context->allocator});
    PYCO_SCRIPT_REQUIRE(context, compiler != nullptr);
    struct case_t
    {
        const char *text;
        bool unoptimized;
        const char *feature; // null: it compiles
    };
    const case_t CASES[] = {
        {"pending :: async[int]\n\nmain :: function() int {\n    return 0\n}\n", false, "coroutines"},
        {"point :: struct {\n    x int\n}\n\nmain :: function() int {\n    spot := point{}\n    return spot.x\n}\n", false, nullptr},
        {"point :: struct {\n    x int\n}\n\nmain :: function() int {\n    spot := point{}\n    return spot.x\n}\n", true, nullptr},
        {"point :: struct {\n    x int\n}\n\nmain :: function() int {\n    return 0\n}\n", false, nullptr},
    };
    for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(CASES); index++)
    {
        program_t *program = nullptr;
        const api_file_t file = {"main.pyco", CASES[index].text};
        const api_files_t files = {&file, 1};
        compiled_t compiled = compile(compiler, {.root = text_of("main.pyco"), .files = source_files(&files), .required_entry = {}, .unoptimized = CASES[index].unoptimized, .without_debug_info = false, .warnings_as_errors = false}, &program);
        if (CASES[index].feature)
        {
            PYCO_SCRIPT_CHECK(context, compiled == compiled_t::unsupported && program == nullptr && same_text(unsupported_feature(compiler), CASES[index].feature) && fault(compiler).length == 0);
        }
        else
        {
            PYCO_SCRIPT_CHECK(context, compiled == compiled_t::compiled && program != nullptr);
        }
        destroy(program);
    }
    destroy(compiler);
}

// A construct this version doesn't support in what a constant's call reaches (AQ648), `made` the function called.
struct _reached_t
{
    const char *name;
    const char *feature;
    const char *text;
};
static const _reached_t _REACHED[] = {
    {"a function", "annotations", "@test_note(text = \"x\")\nstep :: function(n int) int {\n    return n + 1\n}\n\nmade :: function() int {\n    return step(1)\n}\n"},
    {"the function called", "annotations", "step :: function[T: numeric](n T) T {\n    return n\n}\n\n@test_note(text = \"x\")\nmade :: function() int {\n    return step(2)\n}\n"},
    {"a function above two", "annotations", "@test_level(3)\n@test_note @test_note(text = \"y\")\nstep :: function(n int) int {\n    return n + 1\n}\n\nmade :: function() int {\n    return step(1)\n}\n"},
    {"a generic function", "annotations", "@test_note\nstep :: function[T: numeric](n T) T {\n    return n\n}\n\nmade :: function() int {\n    return step(2)\n}\n"},
    {"a parameter", "annotations", "step :: function(@test_range(0, 9) n int) int {\n    return n + 1\n}\n\nmade :: function() int {\n    return step(1)\n}\n"},
    {"a method", "annotations", "kept :: struct { n int }\n\n@test_note(text = \"x\")\nkept.more :: function(step int) int {\n    return this.n + step\n}\n\nmade :: function() int {\n    return kept { .n = 1 }.more(1)\n}\n"},
    {"a method's parameter", "annotations", "kept :: struct { n int }\n\nkept.more :: function(@test_note step int) int {\n    return this.n + step\n}\n\nmade :: function() int {\n    return kept { .n = 1 }.more(1)\n}\n"},
    {"a struct", "annotations", "@test_note(text = \"x\")\nkept :: struct { n int = 2 }\n\nmade :: function() int {\n    return kept{}.n\n}\n"},
    {"a field", "annotations", "kept :: struct {\n    @test_range(0, 9) n int = 2,\n    m int,\n}\n\nmade :: function() int {\n    return kept{}.n\n}\n"},
    {"a field beside it", "annotations", "kept :: struct {\n    n int = 2,\n    @test_note m int,\n}\n\nmade :: function() int {\n    return kept{}.n\n}\n"},
    {"an enum", "annotations", "@test_note\nlevel :: enum { low, high = 2 }\n\nmade :: function() int {\n    return int(level.high)\n}\n"},
    {"a case", "annotations", "level :: enum {\n    low,\n    @test_note high = 2,\n}\n\nmade :: function() int {\n    return int(level.high)\n}\n"},
    {"a constant", "annotations", "@test_note\nBASE :: 2\n\nmade :: function() int {\n    return BASE\n}\n"},
    {"an interface", "annotations", "@test_note\nsized :: interface { size :: function() int }\n\nbox :: struct { n int }\n\nbox.size :: function() int {\n    return this.n\n}\n\nsize_of :: function(held sized) int {\n    return held.size()\n}\n\n"
                                     "made :: function() int {\n    return size_of(box { .n = 2 })\n}\n"},
    {"a member", "annotations", "sized :: interface { @test_note size :: function() int }\n\nbox :: struct { n int }\n\nbox.size :: function() int {\n    return this.n\n}\n\nsize_of :: function(held sized) int {\n    return held.size()\n}\n\n"
                                "made :: function() int {\n    return size_of(box { .n = 2 })\n}\n"},
    {"a type definition", "annotations", "@test_note\nmetres :: distinct int\n\nmade :: function() int {\n    return int(metres(2))\n}\n"},
    {"a task started", "coroutines", "later :: async function(n int) int {\n    return n\n}\n\nmade :: function() int {\n    task := async later(1)\n    return 2\n}\n"},
    {"a task awaited", "coroutines", "later :: async function(n int) int {\n    return n\n}\n\nmade :: function() int {\n    return await later(2)\n}\n"},
    {"a task held", "coroutines", "kept :: struct { n int = 2, task ?async[int] }\n\nmade :: function() int {\n    return kept{}.n\n}\n"},
    {"an event", "events", "made :: function() int {\n    emit happened(1)\n    return 2\n}\n"},
    {"nothing of it", "annotations", "made :: function() int {\n    return 2\n}\n\n@test_note\nunused :: function() int {\n    return 1\n}\n"},
};

void no_constant_is_run_beside_an_unsupported_construct(test::context_t *context)
{
    // A program that holds a construct this version doesn't support ends `unsupported` by its name, whatever a
    // constant's call would have run: nothing is built below the checker for it, at compile time either, so no fault
    // of ours is met (AQ648: the builder read an annotated function's children at another's places). Each construct a
    // call reaches, where each place that requires a constant calls, before its definition and after it. (A host
    // module's needs a host to declare it: the spec suite's examples of 18 and 20.)
    static const char *const PLACES[] = {"HELD :: made()\n\nmain :: function() int {\n    return HELD\n}\n",
                                         "row :: struct { cells [made()]int }\n\nmain :: function() int {\n    return row{}.cells.length()\n}\n",
                                         "main :: function() int {\n    return [made()]int{}.length()\n}\n",
                                         "tuned :: struct { grade int = made() }\n\nmain :: function() int {\n    return tuned{}.grade\n}\n",
                                         "rank :: enum { first = made(), second }\n\nmain :: function() int {\n    return int(rank.second)\n}\n",
                                         "main :: function() int {\n    HELD :: made()\n    return HELD\n}\n"};
    compiler_t *compiler = create_compiler({.allocator = context->allocator});
    PYCO_SCRIPT_REQUIRE(context, compiler != nullptr);
    uint32_t programs = 0;
    for (const _reached_t &reached : _REACHED)
    {
        for (uint32_t which = 0; which < 2 * PYCO_SCRIPT_COUNT_OF(PLACES); which++)
        {
            const char *place = PLACES[which / 2];
            char text[2048] = {};
            snprintf(text, sizeof(text), "%s\n%s", which % 2 == 0 ? reached.text : place, which % 2 == 0 ? place : reached.text);
            program_t *program = nullptr;
            const api_file_t file = {"main.pyco", text};
            const api_files_t files = {&file, 1};
            compiled_t compiled = compile(compiler, {.root = text_of("main.pyco"), .files = source_files(&files), .required_entry = text_of("main"), .unoptimized = false, .without_debug_info = false, .warnings_as_errors = false}, &program);
            text_t feature = unsupported_feature(compiler);
            text_t said = fault(compiler);
            bool held = compiled == compiled_t::unsupported && program == nullptr && same_text(feature, reached.feature) && said.length == 0;
            if (!held)
            {
                text_t shown = diagnostics_text(compiler);
                printf("a constant reaching %s: ended %u, `%.*s`, fault `%.*s`\n%s%.*s\n", reached.name, static_cast<uint32_t>(compiled), static_cast<int>(feature.length), feature.data, static_cast<int>(said.length), said.data, text,
                       static_cast<int>(shown.length), shown.data);
            }
            PYCO_SCRIPT_CHECK(context, held);
            destroy(program);
            programs++;
        }
    }
    printf("pyco-script-api-tests: %u programs whose constants reach a construct beyond this version, each unsupported\n", programs);
    PYCO_SCRIPT_CHECK_EQUAL(context, programs, 2 * PYCO_SCRIPT_COUNT_OF(PLACES) * PYCO_SCRIPT_COUNT_OF(_REACHED));
    destroy(compiler);
}

void a_function_with_a_struct_is_found_by_no_host(test::context_t *context)
{
    // R10 (005/01): a root function whose signature holds a struct, a parameter or a result, compiles but is no
    // host's to call in stage 01: find gives the zero handle under every signature a host can write, `none` and int32
    // alike, while main beside it, all scalars, is found and runs.
    compiler_t *compiler = create_compiler({.allocator = context->allocator});
    PYCO_SCRIPT_REQUIRE(context, compiler != nullptr);
    const char *text = "point :: struct {\n    x int\n}\n\nmade :: function() point {\n    return point { .x = 4 }\n}\n\nread :: function(spot point) int {\n    return spot.x\n}\n\n"
                       "main :: function() int {\n    return read(made())\n}\n";
    program_t *program = nullptr;
    const api_file_t file = {"main.pyco", text};
    const api_files_t files = {&file, 1};
    compiled_t compiled = compile(compiler, {.root = text_of("main.pyco"), .files = source_files(&files), .required_entry = {}, .unoptimized = false, .without_debug_info = false, .warnings_as_errors = false}, &program);
    PYCO_SCRIPT_REQUIRE(context, compiled == compiled_t::compiled && program != nullptr);
    const value_type_t NONE[] = {value_type_t::none};
    const parameter_t TAKES_INT32[] = {{.type = value_type_t::int32, .mode = parameter_mode_t::value}};
    const parameter_t TAKES_NONE[] = {{.type = value_type_t::none, .mode = parameter_mode_t::value}};
    PYCO_SCRIPT_CHECK(context, find(program, text_of("made"), {.parameters = nullptr, .parameter_count = 0, .results = INT32, .result_count = 1})._program == nullptr);
    PYCO_SCRIPT_CHECK(context, find(program, text_of("made"), {.parameters = nullptr, .parameter_count = 0, .results = NONE, .result_count = 1})._program == nullptr);
    PYCO_SCRIPT_CHECK(context, find(program, text_of("made"), {.parameters = TAKES_NONE, .parameter_count = 1, .results = nullptr, .result_count = 0})._program == nullptr);
    PYCO_SCRIPT_CHECK(context, find(program, text_of("read"), {.parameters = TAKES_INT32, .parameter_count = 1, .results = INT32, .result_count = 1})._program == nullptr);
    PYCO_SCRIPT_CHECK(context, find(program, text_of("read"), {.parameters = TAKES_NONE, .parameter_count = 1, .results = INT32, .result_count = 1})._program == nullptr);
    function_t main = find(program, text_of("main"), {.parameters = nullptr, .parameter_count = 0, .results = INT32, .result_count = 1});
    PYCO_SCRIPT_CHECK(context, main._program == program);
    context_t *machine = create_context({.allocator = context->allocator});
    PYCO_SCRIPT_REQUIRE(context, machine != nullptr);
    value_t result = {};
    PYCO_SCRIPT_CHECK(context, call(machine, main, nullptr, 0, &result, 1) == call_status_t::returned && result.type == value_type_t::int32 && result.as.int32 == 4);
    destroy(machine);
    destroy(program);
    destroy(compiler);
}

// A struct with one method of `count` declared parameters, called once when `called`: its receiver is one parameter
// more.
static void _write_method_program(char *out, size_t size, uint32_t count, bool called)
{
    size_t at = static_cast<size_t>(snprintf(out, size, "point :: struct { x int }\n\npoint.take :: function("));
    for (uint32_t index = 0; index < count && at < size; index++)
    {
        at += static_cast<size_t>(snprintf(out + at, size - at, "%sp%u int", index == 0 ? "" : ", ", index));
    }
    at += at < size ? static_cast<size_t>(snprintf(out + at, size - at, ") int {\n    return this.x + p0\n}\n\nmain :: function() int {\n    return %s", called ? "point{}.take(" : "0\n}\n")) : 0;
    for (uint32_t index = 0; index < count && at < size && called; index++)
    {
        at += static_cast<size_t>(snprintf(out + at, size - at, "%s%u", index == 0 ? "" : ", ", index));
    }
    at += at < size && called ? static_cast<size_t>(snprintf(out + at, size - at, ")\n}\n")) : 0;
    PYCO_SCRIPT_ASSERT(at < size, "the method's program fits");
}

void a_methods_receiver_counts_toward_e9910(test::context_t *context)
{
    // R11 (005/02): a method's receiver is its parameter 0, so 254 declared parameters fit the 255, called, and 255 are
    // E9910 at the method's name, `point.take` on line 3, uncalled, since a call of 256 would meet E9909 in `main`
    // first. W0501 for the unread parameters past p0, and W0203, are no errors.
    compiler_t *compiler = create_compiler({.allocator = context->allocator});
    PYCO_SCRIPT_REQUIRE(context, compiler != nullptr);
    for (uint32_t count = 254; count <= 255; count++)
    {
        static char text[16384];
        _write_method_program(text, sizeof(text), count, count == 254);
        compiled_t compiled = compiled_t::none;
        program_t *program = compile_printed(compiler, text, {}, &compiled);
        bool limited = false;
        for (uint32_t index = 0; index < diagnostic_count(compiler); index++)
        {
            diagnostic_t shown = diagnostic(compiler, index);
            limited = limited || (same_text(shown.code, "E9910") && shown.position.line == 3 && shown.position.column == 1);
        }
        if (count == 254)
        {
            PYCO_SCRIPT_CHECK(context, compiled == compiled_t::compiled && program != nullptr && !limited);
        }
        else
        {
            PYCO_SCRIPT_CHECK(context, compiled == compiled_t::failed && program == nullptr && limited);
        }
        destroy(program);
    }
    destroy(compiler);
}

// Structs doubling from `s0`, one int64, to `s27`, 2^30 bytes (AQ83's), then a generic holding two values of its `T`
// live at once, its instance at `s26` and at `s27`, the call of the second on line 38.
static void _write_instance_frames(char *out, size_t size)
{
    int at = snprintf(out, size, "s0 :: struct { a int64 }\n");
    for (uint32_t index = 1; index < 28; index++)
    {
        at += snprintf(out + at, size - static_cast<size_t>(at), "s%u :: struct { a s%u, b s%u }\n", index, index - 1, index - 1);
    }
    snprintf(out + at, size - static_cast<size_t>(at),
             "\nboth :: function[T: defaulted]() int {\n    x := T{}\n    y := T{}\n    return [x, y].length()\n}\n\nmain :: function() int {\n    small := both[s26]()\n    return small + both[s27]()\n}\n");
}

void a_limit_of_an_instances_function_is_at_its_call(test::context_t *context)
{
    // AQ453 (03 R4): a code generator's limit that an instance's function alone passes, E9916 here, two values of 2^30
    // bytes live at once, is reported at the call that asked for the instance, never at its generic's name, its note
    // naming the instance; the instance at half the size compiles.
    compiler_t *compiler = create_compiler({.allocator = context->allocator});
    PYCO_SCRIPT_REQUIRE(context, compiler != nullptr);
    static char text[4096];
    _write_instance_frames(text, sizeof(text));
    compiled_t compiled = compiled_t::none;
    program_t *program = compile_printed(compiler, text, {}, &compiled);
    bool placed = false;
    for (uint32_t index = 0; index < diagnostic_count(compiler); index++)
    {
        diagnostic_t shown = diagnostic(compiler, index);
        placed = placed || (same_text(shown.code, "E9916") && shown.position.line == 38 && shown.position.column == 20);
    }
    PYCO_SCRIPT_CHECK(context, compiled == compiled_t::failed && program == nullptr && diagnostic_count(compiler) == 1 && placed);
    PYCO_SCRIPT_CHECK(context, _contains(diagnostics_text(compiler), "in its instance `both[s27]`"));
    destroy(program);
    destroy(compiler);
}

void a_method_is_found_by_no_host(test::context_t *context)
{
    // R1 and R7 (005/02): a method is never an entry and never a host's to call, by its own name or `type.name`.
    compiler_t *compiler = create_compiler({.allocator = context->allocator});
    PYCO_SCRIPT_REQUIRE(context, compiler != nullptr);
    const char *text = "point :: struct { x int }\n\npoint.get :: function() int {\n    return this.x + 3\n}\n\nmain :: function() int {\n    return point { .x = 4 }.get()\n}\n";
    compiled_t compiled = compiled_t::none;
    program_t *program = compile_printed(compiler, text, {}, &compiled);
    PYCO_SCRIPT_REQUIRE(context, compiled == compiled_t::compiled && program != nullptr);
    const signature_t RETURNS_INT32 = {.parameters = nullptr, .parameter_count = 0, .results = INT32, .result_count = 1};
    PYCO_SCRIPT_CHECK(context, find(program, text_of("get"), RETURNS_INT32)._program == nullptr && find(program, text_of("point.get"), RETURNS_INT32)._program == nullptr);
    function_t main = find(program, text_of("main"), RETURNS_INT32);
    PYCO_SCRIPT_CHECK(context, main._program == program);
    context_t *machine = create_context({.allocator = context->allocator});
    PYCO_SCRIPT_REQUIRE(context, machine != nullptr);
    value_t result = {};
    PYCO_SCRIPT_CHECK(context, call(machine, main, nullptr, 0, &result, 1) == call_status_t::returned && result.type == value_type_t::int32 && result.as.int32 == 7);
    destroy(machine);
    destroy(program);
    // A distinct scalar's methods, whose receivers are a host's types (R7), are no host's to call either: a plain one
    // takes `&` its receiver, a mutable one `&mutable`.
    const char *scalar = "seconds :: distinct float\n\nseconds.twice :: function() float {\n    return float(this) * 2.0\n}\n\n"
                         "seconds.add :: mutable function(amount float) {\n    this += seconds(amount)\n}\n\n"
                         "main :: function() float {\n    s := seconds(1.0)\n    s.add(0.5)\n    return s.twice()\n}\n";
    program = compile_printed(compiler, scalar, {}, &compiled);
    PYCO_SCRIPT_REQUIRE(context, compiled == compiled_t::compiled && program != nullptr);
    const value_type_t FLOAT[] = {value_type_t::float32};
    const parameter_t READ[] = {{.type = value_type_t::float32, .mode = parameter_mode_t::reference}};
    const parameter_t WRITTEN[] = {{.type = value_type_t::float32, .mode = parameter_mode_t::mutable_reference}, {.type = value_type_t::float32, .mode = parameter_mode_t::value}};
    const signature_t TWICE = {.parameters = READ, .parameter_count = 1, .results = FLOAT, .result_count = 1};
    const signature_t ADD = {.parameters = WRITTEN, .parameter_count = 2, .results = nullptr, .result_count = 0};
    PYCO_SCRIPT_CHECK(context, find(program, text_of("seconds.twice"), TWICE)._program == nullptr && find(program, text_of("twice"), TWICE)._program == nullptr);
    PYCO_SCRIPT_CHECK(context, find(program, text_of("seconds.add"), ADD)._program == nullptr && find(program, text_of("add"), ADD)._program == nullptr);
    PYCO_SCRIPT_CHECK(context, find(program, text_of("main"), {.parameters = nullptr, .parameter_count = 0, .results = FLOAT, .result_count = 1})._program == program);
    destroy(program);
    destroy(compiler);
}

void a_distinct_scalar_is_called_as_its_base(test::context_t *context)
{
    // A function whose signature holds a distinct type is found by that type's name and given a value of its base,
    // whose bytes are the same (007-boundary 03-2): of a scalar's and of a struct's.
    compiler_t *compiler = create_compiler({.allocator = context->allocator});
    PYCO_SCRIPT_REQUIRE(context, compiler != nullptr);
    const char *text = "meters :: distinct float\npoint :: struct { x int }\npose :: distinct point\n\nscaled :: function(d meters, by_much float) meters {\n    return d * meters(by_much)\n}\n\n"
                       "first :: function(p pose) int {\n    return p.x\n}\n\nmain :: function() int {\n    return first(pose { .x = int(float(scaled(meters(1.5), 2.0))) })\n}\n";
    compiled_t compiled = compiled_t::none;
    program_t *program = compile_printed(compiler, text, {}, &compiled);
    PYCO_SCRIPT_REQUIRE(context, compiled == compiled_t::compiled && program != nullptr);
    function_t scaled = find(program, "scaled", "function(d meters, by_much float) main.meters");
    PYCO_SCRIPT_CHECK(context, scaled._program == program && find(program, "scaled", "function(d float, by_much float) meters")._program == nullptr);
    context_t *machine = create_context({.allocator = context->allocator});
    PYCO_SCRIPT_REQUIRE(context, machine != nullptr);
    const value_t arguments[] = {{.type = value_type_t::float32, .as = {.float32 = 1.5f}}, {.type = value_type_t::float32, .as = {.float32 = 2.0f}}};
    value_t result = {};
    PYCO_SCRIPT_CHECK(context, call(machine, scaled, arguments, 2, &result, 1) == call_status_t::returned && result.type == value_type_t::float32 && result.as.float32 == 3.0f);
    const int32_t point = 41;
    int32_t x = 0;
    const argument_t values[] = {{.address = &point, .size = sizeof(point), .kind = argument_kind_t::value}, {.address = &x, .size = sizeof(x), .kind = argument_kind_t::value}};
    PYCO_SCRIPT_CHECK(context, find(program, "first", "function(p point) int")._program == nullptr && call(machine, find(program, "first", "function(p pose) int"), values, 2) == call_status_t::returned && x == 41);
    destroy(machine);
    destroy(program);
    destroy(compiler);
}

void a_function_with_an_enum_is_found_by_no_host(test::context_t *context)
{
    // R10 (005/03): no enum is a host's to call until M5, one without payloads included, though it is its underlying
    // integer below the checker: 20 traps a value from the host that no case has, M5's boundary check. A function of
    // the integer beside it is found, so the refusal is the enum's alone.
    compiler_t *compiler = create_compiler({.allocator = context->allocator});
    PYCO_SCRIPT_REQUIRE(context, compiler != nullptr);
    const char *text = "priority :: enum { low, high }\nrank :: distinct priority\n\nlevel :: function(n int) priority {\n    return priority(n)\n}\n\nweight :: function(p priority) int {\n    return int(p)\n}\n\n"
                       "ranked :: function(r rank) int {\n    return int(priority(r))\n}\n\nplain :: function(n int) int {\n    return n\n}\n\nmain :: function() int {\n    return weight(level(1)) + ranked(rank.low) + plain(0)\n}\n";
    compiled_t compiled = compiled_t::none;
    program_t *program = compile_printed(compiler, text, {}, &compiled);
    PYCO_SCRIPT_REQUIRE(context, compiled == compiled_t::compiled && program != nullptr);
    const parameter_t TAKES[] = {{.type = value_type_t::int32, .mode = parameter_mode_t::value}};
    const value_type_t GIVES[] = {value_type_t::int32};
    const signature_t integer = {.parameters = TAKES, .parameter_count = 1, .results = GIVES, .result_count = 1};
    // Each by its own types alone, an enum being no integer to a host; the reason has both signatures.
    reason_t why = {};
    PYCO_SCRIPT_CHECK(context, find(program, text_of("level"), integer)._program == nullptr && find(program, "level", "function(n int) priority", &why)._program == program && why.length == 0);
    PYCO_SCRIPT_CHECK(context, find(program, text_of("weight"), integer)._program == nullptr && find(program, "weight", "function(p main.priority) int")._program == program);
    PYCO_SCRIPT_CHECK(context, find(program, "ranked", "function(r priority) int", &why)._program == nullptr && find(program, "ranked", "function(r rank) int")._program == program);
    PYCO_SCRIPT_CHECK(context, same_text({.data = why.text, .length = why.length}, "`ranked` is `function(rank) int`, and was asked for as `function(r priority) int`"));
    PYCO_SCRIPT_CHECK(context, find(program, text_of("plain"), integer)._program == program);
    destroy(program);
    destroy(compiler);
}

void a_function_with_an_interface_is_a_hosts_to_call(test::context_t *context)
{
    // A function whose signature holds an interface value, a distinct one's included, a parameter's, a result's or one
    // of several results', is found by the interface's name (plans/007-boundary 03): a host gives one only where an
    // entry gave it that value.
    compiler_t *compiler = create_compiler({.allocator = context->allocator});
    PYCO_SCRIPT_REQUIRE(context, compiler != nullptr);
    const char *text = "measured :: interface {\n    size :: function() int,\n}\n\nline :: struct { length int }\n\nline.size :: function() int {\n    return this.length\n}\n\n"
                       "handle :: distinct measured\n\n"
                       "take :: function(item measured) int {\n    return item.size()\n}\n\ngive :: function(n int) measured {\n    return line{ .length = n }\n}\n\n"
                       "both :: function(n int) (int, measured) {\n    return n, line{ .length = n }\n}\n\nheld :: function(item handle) int {\n    return measured(item).size()\n}\n\n"
                       "plain :: function(n int) int {\n    return n\n}\n\n"
                       "main :: function() int {\n    a, b := both(2)\n    return take(give(1)) + a + b.size() + held(handle(give(3))) + plain(0)\n}\n";
    compiled_t compiled = compiled_t::none;
    program_t *program = compile_printed(compiler, text, {}, &compiled);
    PYCO_SCRIPT_REQUIRE(context, compiled == compiled_t::compiled && program != nullptr);
    static const char *const EXPECTED[][2] = {{"take", "function(item measured) int"}, {"give", "function(n int) main.measured"}, {"both", "function(n int) (int, measured)"}, {"held", "function(item handle) int"}, {"plain", "function(n int) int"}, {"main", "function() int"}};
    for (const char *const *one : EXPECTED)
    {
        reason_t why = {};
        PYCO_SCRIPT_CHECK(context, find(program, one[0], one[1], &why)._program == program && why.length == 0);
    }
    const parameter_t TAKES[] = {{.type = value_type_t::int32, .mode = parameter_mode_t::value}};
    PYCO_SCRIPT_CHECK(context, find(program, text_of("plain"), {.parameters = TAKES, .parameter_count = 1, .results = INT32, .result_count = 1})._program == program);
    destroy(program);
    destroy(compiler);
}

// One text with a warning in it, an unused local, so the diagnostics both ways are compared too.
static const char WARNED[] = "add :: function(a int, b int) int {\n    unused := 1\n    return a + b\n}\n\nmain :: function() int {\n    return add(2, 3)\n}\n";

void one_text_compiles_as_its_files_do(test::context_t *context)
{
    // R16: compile_text is compile over a one-file source: the same block's bytes, the same diagnostics, the file named
    // main.pyco or options.root; and an import from it finds no module, E1702.
    compiler_t *compiler = create_compiler({.allocator = context->allocator});
    compiler_t *second = create_compiler({.allocator = context->allocator});
    PYCO_SCRIPT_REQUIRE(context, compiler != nullptr && second != nullptr);
    const api_file_t file = {"main.pyco", WARNED};
    const api_files_t files = {&file, 1};
    program_t *from_files = nullptr;
    program_t *from_text = nullptr;
    compiled_t first_compiled = compile(compiler, {.root = text_of("main.pyco"), .files = source_files(&files), .required_entry = {}, .unoptimized = false, .without_debug_info = false, .warnings_as_errors = false}, &from_files);
    compiled_t second_compiled = compile_text(second, text_of(WARNED), {}, &from_text);
    PYCO_SCRIPT_CHECK(context, first_compiled == compiled_t::compiled && second_compiled == compiled_t::compiled && from_files && from_text);
    if (from_files && from_text)
    {
        const bytecode::program_t *first_block = bytecode::program(&from_files->verified);
        const bytecode::program_t *second_block = bytecode::program(&from_text->verified);
        PYCO_SCRIPT_CHECK(context, first_block->size == second_block->size && memcmp(first_block->block, second_block->block, first_block->size) == 0);
    }
    PYCO_SCRIPT_CHECK(context, diagnostic_count(compiler) > 0 && diagnostic_count(compiler) == diagnostic_count(second));
    for (uint32_t index = 0; index < diagnostic_count(compiler) && index < diagnostic_count(second); index++)
    {
        diagnostic_t one = diagnostic(compiler, index);
        diagnostic_t other = diagnostic(second, index);
        PYCO_SCRIPT_CHECK(context, one.severity == severity_t::warning && other.severity == severity_t::warning);
        PYCO_SCRIPT_CHECK(context, one.code.length == other.code.length && memcmp(one.code.data, other.code.data, one.code.length) == 0 && one.position.line == other.position.line && one.position.column == other.position.column);
    }
    text_t first_text = diagnostics_text(compiler);
    text_t second_text = diagnostics_text(second);
    PYCO_SCRIPT_CHECK(context, first_text.length > 0 && first_text.length == second_text.length && memcmp(first_text.data, second_text.data, first_text.length) == 0);
    destroy(from_files);
    destroy(from_text);
    // Named by options.root, and an import of another module, which a one-text program has none of.
    program_t *imported = nullptr;
    compiled_t compiled = compile_text(second, text_of("import physics\n\nmain :: function() int {\n    return 0\n}\n"), {.root = text_of("game.pyco"), .files = {}, .required_entry = {}, .unoptimized = false, .without_debug_info = false, .warnings_as_errors = false}, &imported);
    PYCO_SCRIPT_CHECK(context, compiled == compiled_t::failed && imported == nullptr && diagnostic_count(second) >= 1);
    if (diagnostic_count(second) >= 1)
    {
        diagnostic_t shown = diagnostic(second, 0);
        PYCO_SCRIPT_CHECK(context, same_text(shown.code, "E1702") && same_text(shown.position.file, "game.pyco") && shown.position.line == 1 && shown.position.column == 8);
    }
    destroy(second);
    destroy(compiler);
}

// Constants whose runs take a loop, calls, a string's work and a map's (R30): each instruction a step at compile time.
namespace
{
    // A kind of value a constant keeps many of: the function's body that makes them, `made` its value, and what 18
    // counts for each (vm_compile_time.h).
    struct _kept_t
    {
        const char *name;
        const char *declared;
        const char *type;
        const char *body;
        uint64_t each;
        double most; // the most bytes the compile holds for each byte counted
    };

    // An allocator that adds up what is held, a block's old and new place both while one is copied.
    struct _holding_t
    {
        const allocator_t *inner;
        uint64_t held;
        uint64_t most;
    };

    void *_holding_allocate(void *user_data, size_t size, size_t alignment)
    {
        auto *holding = static_cast<_holding_t *>(user_data);
        void *block = core::allocate(holding->inner, size, alignment);
        holding->held += block != nullptr ? size : 0;
        holding->most = holding->held > holding->most ? holding->held : holding->most;
        return block;
    }

    void *_holding_reallocate(void *user_data, void *pointer, size_t old_size, size_t new_size, size_t alignment)
    {
        auto *holding = static_cast<_holding_t *>(user_data);
        holding->most = holding->held + new_size > holding->most ? holding->held + new_size : holding->most;
        void *block = core::reallocate(holding->inner, pointer, old_size, new_size, alignment);
        holding->held = block != nullptr ? holding->held - old_size + new_size : holding->held;
        return block;
    }

    void _holding_free(void *user_data, void *pointer, size_t size, size_t alignment)
    {
        auto *holding = static_cast<_holding_t *>(user_data);
        core::free(holding->inner, pointer, size, alignment);
        holding->held -= size;
    }

    // The most a compile of `text` holds from its allocator, or 0 when it did not compile.
    uint64_t _compiled_most(test::context_t *context, const char *text)
    {
        _holding_t holding = {.inner = context->allocator, .held = 0, .most = 0};
        const allocator_t allocator = {.allocate = _holding_allocate, .reallocate = _holding_reallocate, .free = _holding_free, .user_data = &holding};
        compiler_t *compiler = create_compiler({.allocator = &allocator});
        compiled_t compiled = compiled_t::none;
        program_t *program = compiler != nullptr ? compile_printed(compiler, text, {}, &compiled) : nullptr;
        uint64_t most = compiled == compiled_t::compiled && program != nullptr ? holding.most : 0;
        destroy(program);
        destroy(compiler);
        PYCO_SCRIPT_CHECK(context, holding.held == 0);
        return most;
    }
} // namespace

void a_kept_constant_costs_at_most_twice_what_it_counts(test::context_t *context)
{
    // 18 counts 64 bytes for each value inside a constant's value, and for a string twice its bytes and 32 more
    // (AQ664): what the compile holds for one, in the checker's model, the IR and the bytecode, is at most twice that.
    // So a compile whose constant is the list is held to its twin's peak, whose constant is the list's length alone,
    // at counts that fill the tables' room and pass it by a little. Many short strings, each a row of its own in every
    // table, cost up to 2.4 times: held there, since a larger number for a string would be one no reader could use.
    const _kept_t KINDS[] = {
        {"numbers of a byte", "", "[]uint8", "made := []uint8{}", 64, 2.0},
        {"numbers", "", "[]float64", "made := []float64{}", 64, 2.0},
        {"structs of two fields", "pair :: struct { left int, right float }\n\n", "[]pair", "made := []pair{}", 3 * 64, 2.0},
        {"vectors", "", "[]vec4", "made := []vec4{}", 5 * 64, 2.0},
        {"optionals", "", "[]?int", "made := []?int{}", 3 * 64, 2.0},
        {"an enum's cases with a payload", "shape :: enum { empty, sized(side int) }\n\n", "[]shape", "made := []shape{}", 3 * 64, 2.0},
        {"a map", "", "[int: int]", "made := [int: int]{}", 2 * 64, 2.0},
        {"short strings", "", "[]string", "made := []string{}", 64 + 32 + 2 * 6, 2.4},
        {"strings of 1,024 bytes", "", "[]string", "made := []string{}", 64 + 32 + 2 * 1024, 2.0},
    };
    static const char *const VALUES[] = {"made.push(uint8(at % 200))", "made.push(float64(at) * 0.5)", "made.push(pair { .left = at, .right = 0.5 })", "made.push(vec4(float(at)))", "made.push(at)",
                                         "made.push(shape.sized(at))", "made[at] = at", "made.push(\"{100000 + at}\")", "made.push(\"{100000 + at:01024}\")"};
    static_assert(PYCO_SCRIPT_COUNT_OF(KINDS) == PYCO_SCRIPT_COUNT_OF(VALUES), "a value for each kind");
    for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(KINDS); index++)
    {
        const _kept_t &kind = KINDS[index];
        const uint32_t COUNTS[] = {10000, 16384, 16400};
        for (uint32_t count : COUNTS)
        {
            uint32_t made = kind.each > 1024 ? count / 8 : count;
            uint64_t most[2] = {};
            for (uint32_t kept = 0; kept < 2; kept++)
            {
                static char text[1024];
                int written = snprintf(text, sizeof text, "%swork :: function(count int) %s {\n    %s\n    for at in 0 ..< count {\n        %s\n    }\n    return made%s\n}\n\nK :: work(%u)\n\nmain :: function() int {\n    return K%s\n}\n",
                                       kind.declared, kept == 1 ? kind.type : "int", kind.body, VALUES[index], kept == 1 ? "" : ".length()", made, kept == 1 ? ".length()" : "");
                PYCO_SCRIPT_REQUIRE(context, written > 0 && static_cast<size_t>(written) < sizeof text);
                most[kept] = _compiled_most(context, text);
            }
            double ratio = static_cast<double>(most[1] - most[0]) / static_cast<double>(kind.each * made);
            bool held = most[0] > 0 && most[1] > most[0] && ratio <= kind.most;
            if (!held || count == COUNTS[2])
            {
                printf("a constant of %u %s: %llu bytes held past its twin's, %.2f for each counted\n", made, kind.name, static_cast<unsigned long long>(most[1] - most[0]), ratio);
            }
            PYCO_SCRIPT_CHECK(context, held);
        }
    }
}

void a_kept_constant_ends_at_the_memory_limit(test::context_t *context)
{
    // The edge of 18's 2^26 bytes for each count a kept value has (AQ664): 64 bytes a value, an optional's presence, a
    // case's tag, a vector's component and a matrix's column values of their own (AQ678), and a string 32 more and
    // twice its bytes. The most that fits compiles, and one more is E9903.
    struct edge_t
    {
        const char *name;
        const char *declared;
        const char *type;
        const char *made;
        uint32_t most;
    };
    static const edge_t EDGES[] = {
        {"numbers of a byte, 64 each", "import strings\n\n", "[]uint8", "    return strings.to_bytes(strings.repeat(\"x\", count))\n", 1048576},
        {"optionals, 3 x 64 each", "", "[]?int", "    made := []?int{}\n    made.reserve(count)\n    for at in 0 ..< count {\n        made.push(at)\n    }\n    return made\n", 349525},
        {"an enum's cases with a payload, 3 x 64 each", "shape :: enum { empty, sized(side int) }\n\n", "[]shape", "    made := []shape{}\n    made.reserve(count)\n    for at in 0 ..< count {\n        made.push(shape.sized(at))\n    }\n    return made\n", 349525},
        {"vectors of four, 5 x 64 each", "", "[]vec4", "    made := []vec4{}\n    made.reserve(count)\n    for at in 0 ..< count {\n        made.push(vec4(float(at)))\n    }\n    return made\n", 209715},
        {"quaternions, 5 x 64 each", "", "[]quat", "    made := []quat{}\n    made.reserve(count)\n    for at in 0 ..< count {\n        made.push(quat {})\n    }\n    return made\n", 209715},
        {"matrices of four columns, 21 x 64 each", "", "[]mat4", "    made := []mat4{}\n    made.reserve(count)\n    for at in 0 ..< count {\n        made.push(mat4 {})\n    }\n    return made\n", 49932},
        {"strings of 1,024 bytes, 64 + 32 + 2 x 1,024 each", "import strings\n\n", "[]string", "    one := strings.repeat(\"x\", 1024)\n    made := []string{}\n    for at in 0 ..< count {\n        made.push(one)\n    }\n    return made\n", 31300},
        {"a string, 32 + twice its bytes", "import strings\n\n", "string", "    return strings.repeat(\"x\", count)\n", 33554416},
    };
    for (const edge_t &edge : EDGES)
    {
        for (uint32_t past = 0; past < 2; past++)
        {
            static char text[1024];
            int written = snprintf(text, sizeof text, "%skeep :: function(count int) %s {\n%s}\n\nK :: keep(%u)\n\nmain :: function() int {\n    return K.length()\n}\n", edge.declared, edge.type, edge.made, edge.most + past);
            PYCO_SCRIPT_REQUIRE(context, written > 0 && static_cast<size_t>(written) < sizeof text);
            compiler_t *compiler = create_compiler({.allocator = context->allocator});
            PYCO_SCRIPT_REQUIRE(context, compiler != nullptr);
            program_t *program = nullptr;
            compiled_t compiled = compile_text(compiler, text_of(text), {}, &program);
            bool limited = _contains(diagnostics_text(compiler), "error E9903") && _contains(diagnostics_text(compiler), "memory limit");
            bool held = past == 0 ? compiled == compiled_t::compiled && !limited : compiled == compiled_t::failed && limited;
            if (!held)
            {
                printf("a constant of %u of %s: compiled_t %u%s\n", edge.most + past, edge.name, static_cast<uint32_t>(compiled), limited ? ", past the memory limit" : "");
            }
            PYCO_SCRIPT_CHECK(context, held);
            destroy(program);
            destroy(compiler);
        }
    }
}

static const char CONSTANT_WORK[] = "import strings\n\nsquare :: function(x int) int {\n    return x * x\n}\n\n"
                                    "work :: function(count int) int {\n    total := 0\n    held := [int: int]{}\n    for step in 0 ..< count {\n"
                                    "        total += square(step % 7)\n        held[step] = step\n    }\n"
                                    "    return total + strings.repeat(\"x\", count).length() + held.length()\n}\n\n"
                                    "K :: work(100)\nL :: work(7) + square(3)\n\nmain :: function() int {\n    return K + L\n}\n";

void a_constants_steps_are_alike_under_every_option(test::context_t *context)
{
    // plans/006-abstraction 04 R30: the compile-time program is generated one way whatever the host asked, so its
    // constants' steps are the same under each compile option, `unoptimized` and `without_debug_info` included.
    uint64_t first = 0;
    for (uint32_t form = 0; form < 4; form++)
    {
        compiler_t *compiler = create_compiler({.allocator = context->allocator});
        PYCO_SCRIPT_REQUIRE(context, compiler != nullptr);
        program_t *program = nullptr;
        compile_options_t options = {.root = {}, .files = {}, .required_entry = {}, .unoptimized = (form & 1) != 0, .without_debug_info = (form & 2) != 0, .warnings_as_errors = false};
        compiled_t compiled = compile_text(compiler, text_of(CONSTANT_WORK), options, &program);
        uint64_t steps = compiler->constant_steps;
        first = form == 0 ? steps : first;
        if (compiled != compiled_t::compiled || steps == 0 || steps != first)
        {
            printf("unoptimized %d, without debug info %d: compiled %u, the constants' steps %llu, %llu with no option\n", form & 1, (form >> 1) & 1, static_cast<uint32_t>(compiled),
                   static_cast<unsigned long long>(steps), static_cast<unsigned long long>(first));
        }
        PYCO_SCRIPT_CHECK(context, compiled == compiled_t::compiled && steps > 0 && steps == first);
        if (program != nullptr)
        {
            destroy(program);
        }
        destroy(compiler);
    }
}

void a_compile_gives_every_byte_back_open(test::context_t *context)
{
    // With the address sanitizer the library closes what no value stands in: a container's room, an arena's gaps, the
    // room between a program's copies of its constants. A block goes back to its allocator open whole, so a host that
    // uses its memory again is never stopped there. The tests' own allocator opens every block itself; an arena_t keeps
    // each as it was given back. Each constant read by a run stands in a growth of the compile-time program, whose
    // copies past the first growth's are blocks of their own.
    const char *const TEXT = "made :: function(seed int) [16]int {\n    cells := [16]int{}\n    for index in 0 ..< 16 {\n        cells[index] = seed * index\n    }\n    return cells\n}\n\n"
                             "FIRST :: made(3)\nSECOND :: made(4)\nTHIRD :: made(5)\n\n"
                             "first :: function(at int) int {\n    return FIRST[at]\n}\n\nsecond :: function(at int) int {\n    return SECOND[at]\n}\n\nthird :: function(at int) int {\n    return THIRD[at]\n}\n\n"
                             "A :: first(5)\nB :: second(6)\nC :: third(7)\n\nexport sum :: function(at int) int {\n    return A + B + C + FIRST[at]\n}\n";
    alignas(16) static uint8_t buffer[uint32_t{64} << 20];
    for (uint32_t unoptimized = 0; unoptimized < 2; unoptimized++)
    {
        arena_t arena = {};
        initialize(&arena, buffer, sizeof(buffer));
        compiler_t *compiler = create_compiler({.allocator = allocator_of(&arena)});
        PYCO_SCRIPT_REQUIRE(context, compiler != nullptr);
        program_t *program = nullptr;
        compile_options_t options = {.root = {}, .files = {}, .required_entry = {}, .unoptimized = unoptimized == 1, .without_debug_info = false, .warnings_as_errors = false};
        PYCO_SCRIPT_CHECK(context, compile_text(compiler, text_of(TEXT), options, &program) == compiled_t::compiled);
        if (program != nullptr)
        {
            destroy(program);
        }
        destroy(compiler);
        PYCO_SCRIPT_CHECK_EQUAL(context, test::open_bytes(buffer, arena.used, arena.used), arena.used);
    }
}

void the_kernels_constants_keep_their_margin(test::context_t *context)
{
    // plans/006-abstraction 05 R7: a benchmark's constant far enough under the language's step limit that a rate of the
    // charge that rises fails here, by its counted steps, before a compile is refused: `baked`'s table at a quarter of
    // it at most, and the compile entry's charged work between a twentieth and a tenth, so its line stays a measure of
    // the work.
    struct _kernel_t
    {
        const char *path;
        uint64_t least;
        uint64_t most;
    };
    const _kernel_t KERNELS[] = {
        {PYCO_SCRIPT_BENCHMARK_DIRECTORY "/baked/baked.pyco", 1, compile_time::STEPS / 4},
        {PYCO_SCRIPT_BENCHMARK_DIRECTORY "/compiled/charged.pyco", compile_time::STEPS / 20, compile_time::STEPS / 10},
    };
    for (const _kernel_t &kernel : KERNELS)
    {
        FILE *file = test::open_input(kernel.path, "rb");
        PYCO_SCRIPT_REQUIRE(context, file != nullptr);
        static char text[8192];
        size_t length = fread(text, 1, sizeof(text), file);
        fclose(file);
        PYCO_SCRIPT_REQUIRE(context, length > 0 && length < sizeof(text));
        compiler_t *compiler = create_compiler({.allocator = context->allocator});
        PYCO_SCRIPT_REQUIRE(context, compiler != nullptr);
        program_t *program = nullptr;
        compile_options_t options = {.root = {}, .files = {}, .required_entry = {}, .unoptimized = false, .without_debug_info = false, .warnings_as_errors = false};
        compiled_t compiled = compile_text(compiler, {.data = text, .length = static_cast<uint32_t>(length)}, options, &program);
        uint64_t steps = compiler->constant_steps;
        printf("pyco-script-api-tests: the constants of %s: %llu steps of the %llu it may take\n", kernel.path, static_cast<unsigned long long>(steps), static_cast<unsigned long long>(kernel.most));
        PYCO_SCRIPT_CHECK(context, compiled == compiled_t::compiled && steps >= kernel.least && steps <= kernel.most);
        if (program != nullptr)
        {
            destroy(program);
        }
        destroy(compiler);
    }
}

static const char FLOATS[] = "folded :: function() float64 {\n    return 1.0 / 10.0\n}\n\nunfolded :: function(one float64, ten float64) float64 {\n    return one / ten\n}\n\n"
                             "tiny :: function() float64 {\n    return 1.0e-300 * 1.0e-10\n}\n\nuntiny :: function(a float64, b float64) float64 {\n    return a * b\n}\n\nmain :: function() int {\n    return 0\n}\n";

void compiling_runs_in_pycos_float_environment(test::context_t *context)
{
    // R13: compiled while the host flushes denormals to zero and rounds toward zero, the folded tenth has round to
    // nearest's bits, 0x3FB999999999999A, not toward zero's, and the folded product of 1e-300 and 1e-10 stays the
    // denormal; each equals the run of the same expression unfolded, and the host's register is as it was.
    compiler_t *compiler = create_compiler({.allocator = context->allocator});
    context_t *machine = create_context({.allocator = context->allocator, .recursion_limit = 0, .step_budget = 0, .register_capacity = 0});
    PYCO_SCRIPT_REQUIRE(context, compiler != nullptr && machine != nullptr);
    uint64_t host = core::float_control();
    uint64_t flushing = host | core::FLOAT_CONTROL_FLUSH_TO_ZERO | core::FLOAT_CONTROL_TOWARD_ZERO;
    core::set_float_control(flushing);
    compiled_t compiled = compiled_t::none;
    program_t *program = compile_printed(compiler, FLOATS, {}, &compiled);
    uint64_t after = core::float_control();
    core::set_float_control(host);
    PYCO_SCRIPT_CHECK_EQUAL(context, after, flushing);
    PYCO_SCRIPT_CHECK(context, compiled == compiled_t::compiled && program != nullptr);
    if (program)
    {
        const value_type_t float64[] = {value_type_t::float64};
        const parameter_t pair[] = {{.type = value_type_t::float64, .mode = parameter_mode_t::value}, {.type = value_type_t::float64, .mode = parameter_mode_t::value}};
        value_t folded = {};
        value_t unfolded = {};
        value_t tiny = {};
        value_t untiny = {};
        const value_t tenth[] = {{.type = value_type_t::float64, .as = {.float64 = 1.0}}, {.type = value_type_t::float64, .as = {.float64 = 10.0}}};
        const value_t small[] = {{.type = value_type_t::float64, .as = {.float64 = 1.0e-300}}, {.type = value_type_t::float64, .as = {.float64 = 1.0e-10}}};
        PYCO_SCRIPT_CHECK(context, call(machine, find(program, text_of("folded"), {.parameters = nullptr, .parameter_count = 0, .results = float64, .result_count = 1}), nullptr, 0, &folded, 1) == call_status_t::returned);
        PYCO_SCRIPT_CHECK(context, call(machine, find(program, text_of("unfolded"), {.parameters = pair, .parameter_count = 2, .results = float64, .result_count = 1}), tenth, 2, &unfolded, 1) == call_status_t::returned);
        PYCO_SCRIPT_CHECK(context, call(machine, find(program, text_of("tiny"), {.parameters = nullptr, .parameter_count = 0, .results = float64, .result_count = 1}), nullptr, 0, &tiny, 1) == call_status_t::returned);
        PYCO_SCRIPT_CHECK(context, call(machine, find(program, text_of("untiny"), {.parameters = pair, .parameter_count = 2, .results = float64, .result_count = 1}), small, 2, &untiny, 1) == call_status_t::returned);
        PYCO_SCRIPT_CHECK_EQUAL(context, core::to_bits<float64_t>(folded.as.float64), 0x3FB999999999999Aull);
        PYCO_SCRIPT_CHECK_EQUAL(context, core::to_bits<float64_t>(folded.as.float64), core::to_bits<float64_t>(unfolded.as.float64));
        PYCO_SCRIPT_CHECK(context, tiny.as.float64 != 0.0 && tiny.as.float64 < 2.2250738585072014e-308);
        PYCO_SCRIPT_CHECK_EQUAL(context, core::to_bits<float64_t>(tiny.as.float64), core::to_bits<float64_t>(untiny.as.float64));
        destroy(program);
    }
    destroy(machine);
    destroy(compiler);
}

// One way of holding `count` nested optionals of an int, `?` written `count` times: its text into `text`, its form's
// limit and the line of E9918 one past it.
struct _nesting_t
{
    const char *name;
    const char *before; // the text before the `?`s
    const char *after;  // and after them
    uint32_t limit;
    uint32_t line;
};

void nested_optionals_compile_to_their_limit(test::context_t *context)
{
    // plans/005-data 04 R17 (AQ115): an optional is two levels deeper than its value, its record and its `some`
    // payload, as bytecode lays it out, so a local, a parameter, a result and an alias hold 32 nested `?` of an int (64
    // deep), and a struct's field and an enum's payload 31 (their own levels added); one more is E9918, at the
    // written type or at the struct or enum, never the bytecode verifier's fault. A result is two levels deeper than
    // what it holds too, as an enum with payloads of `ok` and `failed`, so a parameter's success holds 31 and a field's
    // or a payload's 30. Then E9915 for an optional whose own bytes reach 2^31 though its value's don't: a value of
    // 2^31 - 8 bytes, aligned to 8, and its presence byte.
    static const _nesting_t FORMS[] = {
        {"a local", "main :: function() int {\n    x := ", "int{}\n    return 0\n}\n", 32, 2},
        {"a parameter", "take :: function(p ", "int) int {\n    return 0\n}\n\nmain :: function() int {\n    return 0\n}\n", 32, 1},
        {"a result", "make :: function() ", "int {\n    return none\n}\n\nmain :: function() int {\n    return 0\n}\n", 32, 1},
        {"an alias", "t :: ", "int\n\nmain :: function() int {\n    x := t{}\n    return 0\n}\n", 32, 1},
        {"a field", "s :: struct { f ", "int }\n\nmain :: function() int {\n    v := s{}\n    return 0\n}\n", 31, 1},
        {"a payload", "e :: enum { c(f ", "int), d }\n\nmain :: function() int {\n    v := e.d\n    return 0\n}\n", 31, 1},
        {"a parameter's result", "take :: function(p ", "int or e) int {\n    return 0\n}\n\ne :: enum { bad }\n\nmain :: function() int {\n    return 0\n}\n", 31, 1},
        {"a field's result", "s :: struct { f ", "int or e }\n\ne :: enum { bad }\n\nmain :: function() int {\n    v := s{}\n    return 0\n}\n", 30, 1},
        {"a payload's result", "p :: enum { c(f ", "int or e), d }\n\ne :: enum { bad }\n\nmain :: function() int {\n    v := p.d\n    return 0\n}\n", 30, 1},
    };
    compiler_t *compiler = create_compiler({.allocator = context->allocator});
    PYCO_SCRIPT_REQUIRE(context, compiler != nullptr);
    for (const _nesting_t &form : FORMS)
    {
        for (uint32_t count = form.limit; count <= form.limit + 1; count++)
        {
            static char text[1024];
            char marks[80] = {};
            memset(marks, '?', count);
            snprintf(text, sizeof(text), "%s%s%s", form.before, marks, form.after);
            compiled_t compiled = compiled_t::none;
            program_t *program = compile_printed(compiler, text, {}, &compiled);
            bool limited = false;
            for (uint32_t index = 0; index < diagnostic_count(compiler); index++)
            {
                diagnostic_t shown = diagnostic(compiler, index);
                limited = limited || (same_text(shown.code, "E9918") && shown.position.line == form.line);
            }
            bool right = count == form.limit ? compiled == compiled_t::compiled && program != nullptr && !limited : compiled == compiled_t::failed && program == nullptr && limited;
            if (!right)
            {
                printf("%s of %u: compiled %u, E9918 at line %u %s\n", form.name, count, static_cast<uint32_t>(compiled), form.line, limited ? "reported" : "not reported");
            }
            PYCO_SCRIPT_CHECK(context, right);
            destroy(program);
        }
    }
    // A definition past a limit is in error, so its uses are quiet: a call that gives a parameter of it a `none` says
    // nothing more, where the definition's own error is said. One element fewer, 2^31 - 4 bytes, and the call's error
    // is said alone (AQ115).
    static const char *const DEFINITIONS[] = {"t :: ", "t :: distinct "};
    for (const char *definition : DEFINITIONS)
    {
        for (uint32_t count = 536870911; count <= 536870912; count++)
        {
            char used[256];
            snprintf(used, sizeof(used), "%s[%u]int\n\ntake :: function(p t) int {\n    return 0\n}\n\nmain :: function() int {\n    return take(none)\n}\n", definition, count);
            compiled_t compiled = compiled_t::none;
            program_t *program = compile_printed(compiler, used, {}, &compiled);
            const char *expected = count == 536870911 ? "E0801" : "E9915";
            bool alone = compiled == compiled_t::failed && program == nullptr && diagnostic_count(compiler) == 1 && same_text(diagnostic(compiler, 0).code, expected);
            if (!alone)
            {
                printf("%s[%u]int misused: compiled %u, %u reported, not %s alone\n", definition, count, static_cast<uint32_t>(compiled), diagnostic_count(compiler), expected);
            }
            PYCO_SCRIPT_CHECK(context, alone);
            destroy(program);
        }
    }
    // s0 is 8 bytes, each later s{k} two of the one before, and `big` one of each of s0 to s27: 8 * (2^28 - 1) bytes.
    static char text[8192];
    size_t written = static_cast<size_t>(snprintf(text, sizeof(text), "s0 :: struct { a int64 }\n"));
    for (uint32_t index = 1; index < 28; index++)
    {
        written += static_cast<size_t>(snprintf(text + written, sizeof(text) - written, "s%u :: struct { a s%u, b s%u }\n", index, index - 1, index - 1));
    }
    written += static_cast<size_t>(snprintf(text + written, sizeof(text) - written, "big :: struct {"));
    for (uint32_t index = 0; index < 28; index++)
    {
        written += static_cast<size_t>(snprintf(text + written, sizeof(text) - written, "%s f%u s%u", index == 0 ? "" : ",", index, index));
    }
    snprintf(text + written, sizeof(text) - written, " }\n\nmain :: function() int {\n    x := ?big{}\n    return 0\n}\n");
    compiled_t compiled = compiled_t::none;
    program_t *program = compile_printed(compiler, text, {}, &compiled);
    bool sized = diagnostic_count(compiler) == 1 && same_text(diagnostic(compiler, 0).code, "E9915") && diagnostic(compiler, 0).position.line == 32;
    PYCO_SCRIPT_CHECK(context, compiled == compiled_t::failed && program == nullptr && sized);
    destroy(program);
    destroy(compiler);
}

void a_compilation_and_its_run_never_default_to_the_heap(test::context_t *context)
{
    // AQ128: a program that fills every container a build has, records, slots, a struct constant and strings, compiled
    // and run through the API on an allocator given explicitly, its parent the heap by name: no allocation,
    // reallocation or free anywhere in it takes the heap by a null allocator, and everything it took is given back.
    core::tracking_allocator_t tracking = {.parent = heap_allocator()};
    const allocator_t *allocator = core::allocator_of(&tracking);
    const char *text = "named :: struct { name string, count int }\nDEFAULT :: named { .name = \"ann\", .count = 2 }\n\n"
                       "main :: function() int {\n    a := DEFAULT\n    a.name += \"e\"\n    b := a.name + \"!\"\n    return a.name.length() + b.length() + a.count\n}\n";
    uint64_t before = core::heap_defaults();
    compiler_t *compiler = create_compiler({.allocator = allocator});
    PYCO_SCRIPT_REQUIRE(context, compiler != nullptr);
    program_t *program = nullptr;
    const api_file_t file = {"main.pyco", text};
    const api_files_t files = {&file, 1};
    compiled_t compiled = compile(compiler, {.root = text_of("main.pyco"), .files = source_files(&files), .required_entry = {}, .unoptimized = false, .without_debug_info = false, .warnings_as_errors = false}, &program);
    PYCO_SCRIPT_CHECK(context, compiled == compiled_t::compiled && program != nullptr);
    context_t *machine = create_context({.allocator = allocator});
    PYCO_SCRIPT_CHECK(context, machine != nullptr);
    if (program && machine)
    {
        function_t main = find(program, text_of("main"), {.parameters = nullptr, .parameter_count = 0, .results = INT32, .result_count = 1});
        value_t result = {};
        PYCO_SCRIPT_CHECK(context, call(machine, main, nullptr, 0, &result, 1) == call_status_t::returned && result.type == value_type_t::int32 && result.as.int32 == 11);
    }
    destroy(machine);
    destroy(program);
    destroy(compiler);
    uint64_t defaulted = core::heap_defaults() - before;
    if (defaulted != 0)
    {
        printf("%llu allocations took the heap by a null allocator\n", static_cast<unsigned long long>(defaulted));
    }
    PYCO_SCRIPT_CHECK(context, defaulted == 0 && core::live_count(&tracking) == 0 && core::error_count(&tracking) == 0);
    core::destroy(&tracking);
}

// `f(v)` with `dead` locals only an unused xor reads and `kept` the return's xor reads, all of `v + i`; or, when
// `chained`, one local stepped `kept` times, so its values outnumber the frame while two are live at once.
static void _write_pressure(char *out, size_t size, uint32_t dead, uint32_t kept, bool chained)
{
    size_t at = static_cast<size_t>(snprintf(out, size, "f :: function(v int) int {\n"));
    if (chained)
    {
        at += static_cast<size_t>(snprintf(out + at, size - at, "    t := v\n"));
        for (uint32_t index = 0; index < kept; index++)
        {
            at += static_cast<size_t>(snprintf(out + at, size - at, "    t = wrapping_add(t, %u)\n", index));
        }
        snprintf(out + at, size - at, "    return t\n}\n\nmain :: function() int {\n    return f(3)\n}\n");
        return;
    }
    for (uint32_t index = 0; index < dead + kept; index++)
    {
        at += static_cast<size_t>(snprintf(out + at, size - at, "    a_%u := wrapping_add(v, %u)\n", index, index));
    }
    for (uint32_t part = 0; part < 2; part++)
    {
        at += static_cast<size_t>(snprintf(out + at, size - at, part == 0 ? "    _unused := " : "    return "));
        uint32_t first = part == 0 ? 0 : dead;
        uint32_t count = part == 0 ? dead : kept;
        for (uint32_t index = first; index < first + count; index++)
        {
            at += static_cast<size_t>(snprintf(out + at, size - at, index == first ? "a_%u" : " ^ a_%u", index));
        }
        at += static_cast<size_t>(snprintf(out + at, size - at, part == 0 && count == 0 ? "0\n" : "\n"));
    }
    snprintf(out + at, size - at, "}\n\nmain :: function() int {\n    return f(3)\n}\n");
}

// How the text compiles at a level, E9909 at `f` or not.
static compiled_t _compiled_at(compiler_t *compiler, const char *text, bool unoptimized, bool *e9909)
{
    program_t *program = nullptr;
    compiled_t compiled = compile_text(compiler, text_of(text), {.root = {}, .files = {}, .required_entry = text_of("main"), .unoptimized = unoptimized, .without_debug_info = false, .warnings_as_errors = false}, &program);
    destroy(program);
    *e9909 = compiled == compiled_t::failed && diagnostic_count(compiler) == 1 && _contains(diagnostic(compiler, 0).code, "E9909") && diagnostic(compiler, 0).position.line == 1;
    return compiled;
}

void every_limit_is_decided_alike_at_both_levels(test::context_t *context)
{
    // AQ136 (D6): whether a program compiles never depends on the level, so E9909 is decided on a function's form
    // before its passes. Stage 04's long fuzz found a function whose unused xor kept locals live at O0 alone: 60 dead
    // locals and 200 kept are E9909 at both levels now, though the optimized form, the dead ones gone, would fit.
    // At the boundary found at O0, n locals the return reads compile at both levels and n + 1 are E9909 at both; and
    // a local stepped 300 times, its values past the frame's register bound while two are live, compiles at both, its
    // plain form allocated to say so.
    compiler_t *compiler = create_compiler({.allocator = context->allocator});
    PYCO_SCRIPT_REQUIRE(context, compiler != nullptr);
    static char text[1 << 16];
    bool held = true;
    _write_pressure(text, sizeof(text), 60, 200, false);
    for (uint32_t level = 0; level < 2; level++)
    {
        bool e9909 = false;
        held = held && _compiled_at(compiler, text, level == 0, &e9909) == compiled_t::failed && e9909;
    }
    PYCO_SCRIPT_CHECK(context, held);
    uint32_t boundary = 0;
    for (uint32_t kept = 240; kept < 270 && boundary == 0; kept++)
    {
        _write_pressure(text, sizeof(text), 0, kept, false);
        bool e9909 = false;
        boundary = _compiled_at(compiler, text, true, &e9909) == compiled_t::failed && e9909 ? kept - 1 : 0;
    }
    PYCO_SCRIPT_REQUIRE(context, boundary > 0);
    for (uint32_t kept = boundary; kept <= boundary + 1; kept++)
    {
        _write_pressure(text, sizeof(text), 0, kept, false);
        for (uint32_t level = 0; level < 2; level++)
        {
            bool e9909 = false;
            compiled_t compiled = _compiled_at(compiler, text, level == 0, &e9909);
            bool alike = kept == boundary ? compiled == compiled_t::compiled : compiled == compiled_t::failed && e9909;
            if (!alike)
            {
                printf("%u kept locals at %s: compiled %u\n", kept, level == 0 ? "O0" : "the optimized level", static_cast<uint32_t>(compiled));
            }
            held = held && alike;
        }
    }
    _write_pressure(text, sizeof(text), 0, 300, true);
    for (uint32_t level = 0; level < 2; level++)
    {
        bool e9909 = false;
        held = held && _compiled_at(compiler, text, level == 0, &e9909) == compiled_t::compiled;
    }
    printf("pyco-script-api-tests: AQ136's boundary, %u locals live at once, compiles at both levels and %u is E9909 at both\n", boundary, boundary + 1);
    PYCO_SCRIPT_CHECK(context, held);
    destroy(compiler);
}

namespace
{
    // AQ252's ladder: `count` structs naming one string constant of 32 * `count` bytes, in one array constant, so a
    // compile that reads the string's bytes once a use is n squared in the text, and linear when it reads them once a
    // pass. The whole public compile is timed, the checker's, the IR's and codegen's together.
    struct _long_constant_t
    {
        uint32_t largest;
        bool compiled;
    };

    bool _measure_long_constant(test::context_t *context, void *user_data, uint32_t count, double *seconds)
    {
        _long_constant_t *measured = static_cast<_long_constant_t *>(user_data);
        core::string_builder_t text = {.bytes = {.allocator = context->allocator}};
        bool written = core::append(&text, core::text("key :: struct { name string, number int }\n\nLONG :: \""));
        for (uint32_t index = 0; index < count && written; index++)
        {
            written = core::append(&text, core::text("abcdefghijklmnopqrstuvwxyzabcdef"));
        }
        written = written && core::append(&text, core::text("\"\n\nITEMS :: ["));
        for (uint32_t index = 0; index < count && written; index++)
        {
            written = core::append(&text, core::text(index == 0 ? "key{ .name = LONG, .number = " : ", key{ .name = LONG, .number = ")) && core::append_unsigned(&text, index) &&
                      core::append(&text, core::text(" }"));
        }
        written = written && core::append(&text, core::text("]\n\nmain :: function() int {\n    return ITEMS.length()\n}\n"));
        compiler_t *compiler = written ? create_compiler({.allocator = context->allocator}) : nullptr;
        program_t *program = nullptr;
        bool compiled = false;
        if (compiler != nullptr)
        {
            clock_t started = clock();
            compiled = compile_text(compiler, {.data = text.bytes.data, .length = text.bytes.count}, {}, &program) == compiled_t::compiled;
            seconds[0] = static_cast<double>(clock() - started) / CLOCKS_PER_SEC;
            destroy(program);
            destroy(compiler);
        }
        measured->compiled = count == measured->largest ? compiled : measured->compiled;
        core::destroy(&text);
        return compiler != nullptr;
    }
} // namespace

void one_long_string_named_n_times_compiles_linearly(test::context_t *context)
{
    // AQ252: a string constant's bytes are read once a pass, the IR's string kept by its checker's value and codegen's
    // by its IR string, as arrays and maps are; the largest size compiles.
    const char *const names[] = {"compiling an array of structs naming one long string constant"};
    _long_constant_t measured = {.largest = 8000, .compiled = false};
    if (test::grows_linearly(context, names, 1, _measure_long_constant, &measured, measured.largest))
    {
        PYCO_SCRIPT_CHECK(context, measured.compiled);
    }
}

void a_compile_ends_refused_only_when_its_allocator_refuses(test::context_t *context)
{
    // AQ254: `refused` is a compile's verdict only for an allocator that gave nothing. Types that hold a map of
    // themselves (07 R12), whose records' walk once grew its stack until an allocation failed, compile at both levels
    // through the case's allocator, which refuses nothing, and end `compiled`. So do a mutable method's writes of a map
    // that is a field of `this` (AQ260), checked as the read's `?V`, which ended `faulted` or `refused`.
    static const char *const TEXTS[] = {
        "node :: struct { value int, children [string: node] }\n\nmain :: function() int {\n    root := node{ .value = 1 }\n    root.children[\"a\"] = node{ .value = 2 }\n    return root.children.length()\n}\n",
        "node :: struct { value int, next ?[int: node] }\n\nmain :: function() int {\n    n := node{ .value = 1 }\n    return n.value\n}\n",
        "node :: struct { children [string: []node] }\n\nmain :: function() int {\n    n := node{}\n    n.children[\"a\"] = [node{}]\n    return n.children.length()\n}\n",
        "tally :: struct { counts [string: int] }\n\ntally.add :: mutable function(word string) {\n    this.counts[word] = 1\n}\n\nmain :: function() int {\n    words := tally {}\n    words.add(\"a\")\n    return words.counts[\"a\"] ?? 0\n}\n",
        "tally :: struct { counts [string: int] }\n\ntally.add :: mutable function(word string) {\n    if this.counts.contains(word) {\n        this.counts[word] = (this.counts[word] ?? 0) + 1\n    } else {\n        this.counts[word] = 1\n    }\n}\n\nmain :: function() int {\n    words := tally {}\n    words.add(\"a\")\n    words.add(\"a\")\n    return words.counts[\"a\"] ?? 0\n}\n",
        "tally :: struct { counts [string: int] }\n\ntally.add :: mutable function(word string) {\n    if &count := this.counts[word] {\n        _ = count\n    }\n    this.counts[word] = (this.counts[word] ?? 0) + 10\n}\n\nmain :: function() int {\n    words := tally {}\n    words.add(\"a\")\n    return words.counts[\"a\"] ?? 0\n}\n",
    };
    for (const char *text : TEXTS)
    {
        for (uint32_t level = 0; level < 2; level++)
        {
            compiler_t *compiler = create_compiler({.allocator = context->allocator});
            PYCO_SCRIPT_REQUIRE(context, compiler != nullptr);
            program_t *program = nullptr;
            compiled_t compiled = compile_text(compiler, text_of(text), {.root = {}, .files = {}, .required_entry = {}, .unoptimized = level == 1, .without_debug_info = false, .warnings_as_errors = false}, &program);
            if (compiled != compiled_t::compiled)
            {
                text_t why = compiled == compiled_t::failed ? diagnostics_text(compiler) : compiled == compiled_t::unsupported ? unsupported_feature(compiler) : fault(compiler);
                printf("%s at %s: ended %u: %.*s\n", text, level == 1 ? "O0" : "optimized", static_cast<uint32_t>(compiled), static_cast<int>(why.length), why.data);
            }
            PYCO_SCRIPT_CHECK(context, compiled == compiled_t::compiled);
            destroy(program);
            destroy(compiler);
        }
    }
}
