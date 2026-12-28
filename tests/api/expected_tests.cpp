// tests/api/expected_tests.cpp - the entry points a host expects (docs/language/20, "Entry points", plans/007-boundary
// 03 T14): what a script is held to while it compiles is what its functions are found by when it runs, over one table
// of functions and signatures; and what `expect_entry` refuses.

#include "cases.h"

#include <pyco-script/pyco_script.h>
#include <pyco-script/src/api/api.h>

#include <stdio.h>
#include <string.h>

using namespace pyco_script;

namespace
{
    struct refused_t
    {
        entry_row_t row;
        const char *said;
    };

    struct node_t
    {
        uint64_t serial;
    };
} // namespace

static const char MAIN[] = "import scene\nimport gfx\n\n"
                           "mover :: struct { speed float, name string }\n"
                           "fault :: enum { bad, code(n int) }\n"
                           "stack[T] :: struct { items []T }\n"
                           "meters :: distinct float\n"
                           "shape :: interface { area :: function() float }\n"
                           "mover.update :: mutable function(dt float) { this.speed += dt }\n"
                           "mover.named :: function() string { return this.name }\n"
                           "update :: function(dt float, &m mover) {\n    _ = dt\n    _ = m.speed\n}\n"
                           "total :: function(xs []int, known [string: ?mover]) int { return xs.length() + known.length() }\n"
                           "pair :: function(&mutable all span[vec3], q quat) (int, string) { return all.length(), \"{q.w}\" }\n"
                           "parsed :: function(text string) int or fault { return text.length() }\n"
                           "both :: function(n int) (int, []int) or fault { return n, [n] }\n"
                           "tried :: function(r int or fault, all [](int or fault), m [2]?(int or fault)) bool { return true }\n"
                           "far :: function(p gfx.point, near scene.node, at ivec2) gfx.point { return p }\n"
                           "held :: function(s stack[int], l meters, w int64, u uint8) meters { return l }\n"
                           "drawn :: function(what shape) float { return what.area() }\n"
                           "calls :: function(f function(int) int) int { return f(1) }\n"
                           "largest :: function[T](a T) T { return a }\n"
                           "stack[T].push :: mutable function(item T) { this.items.push(item) }\n"
                           "runner :: mover\n"
                           "SPEED :: 5\n";

static const char *const NAMES[] = {"mover.update", "mover.named", "update", "total", "pair", "parsed", "both", "tried", "far", "held", "drawn", "calls", "largest", "mover", "mover.speed", "nowhere", "mover.nothing", "point.moved", "stack.push", "stack.nothing", "runner.update", "runner"};

static const char *const SIGNATURES[] = {
    "function(&mutable this mover, dt float)",
    "function(&this main.mover) string",
    "function(this mover) string",
    "function(dt float32, &m main.mover)",
    "function(dt float, m mover)",
    "function(dt float, &m gfx.mover)",
    "function(xs []int32, known [ string : ?main.mover ]) int",
    "function(xs []int, known [string: mover]) int",
    "function(xs []int, known [string: ?mover]) (int)",
    "function(&mutable all span[vec3], q quat) (int, string)",
    "function(&mutable all span[vec3], q quat) (int, string, int)",
    "function(&all span[vec3], q quat) (int, string)",
    "function(&mutable all span[vec4], q quat) (int, string)",
    "function(text string) int or main.fault",
    "function(text string) int",
    "function(text string) (int or fault)",
    "function(text string) ?int or fault",
    "function(n int) (int, []int) or fault",
    "function(n int) (int, []int)",
    "function(r int or fault, all [](int or fault), m [2]?(int or fault)) bool",
    "function(r int or fault, all []int or fault, m [2]?(int or fault)) bool",
    "function(r int or fault, all [](int or fault), m [3]?(int or fault)) bool",
    "function(p gfx.point, near scene.node, at ivec2) gfx.point",
    "function(p point, near scene.node, at ivec2) gfx.point",
    "function(p main.gfx.point, near scene.node, at ivec2) gfx.point",
    "function(p gfx.point, near scene.node, at vec2) gfx.point",
    "function(s stack[int], l meters, w int64, u uint8) main.meters",
    "function(s stack[float], l meters, w int64, u uint8) meters",
    "function(s stack[int], l float, w int64, u uint8) meters",
    "function(s stack[int], l meters, w int, u uint8) meters",
    "function(what main.shape) float",
    "function(a int) int",
    "function()",
};

static program_t *_compiled(test::context_t *context, host_t *host, compiled_t *compiled, core::string_builder_t *said)
{
    const api_file_t files[] = {{"main.pyco", MAIN}, {"gfx.pyco", "export point :: struct { x float }\nexport point.moved :: function() point { return this }\n"}};
    const api_files_t listed = {files, 2};
    compiler_t *compiler = create_compiler({.allocator = context->allocator});
    program_t *program = nullptr;
    compile_options_t options = {.root = text_of("main.pyco"), .files = source_files(&listed)};
    options.host = host;
    *compiled = compile(compiler, options, &program);
    core::clear(said);
    bool kept = true;
    for (uint32_t index = 0; index < diagnostic_count(compiler) && kept; index++)
    {
        diagnostic_t shown = diagnostic(compiler, index);
        kept = shown.severity != severity_t::error || (core::append(said, api::view(shown.code)) && core::append(said, core::text(" ")) && core::append(said, api::view(shown.message)) && core::append(said, core::text("\n")));
    }
    text_t whole = diagnostics_text(compiler);
    kept = kept && core::append(said, api::view(whole)) && core::append(said, api::view(fault(compiler)));
    PYCO_SCRIPT_CHECK(context, kept);
    destroy(compiler);
    return program;
}

static host_t *_host(test::context_t *context, const entry_row_t *entry)
{
    host_t *host = create_host(context->allocator);
    PYCO_SCRIPT_CHECK(context, add_handle<node_t>(add_module(host, "scene"), "node") && (entry == nullptr || expect_entry(host, entry)) && is_valid(host));
    return host;
}

void what_a_host_expects_is_what_it_finds(test::context_t *context)
{
    core::string_builder_t said = {.bytes = {.allocator = context->allocator}};
    compiled_t compiled = compiled_t::none;
    host_t *plain = _host(context, nullptr);
    program_t *program = _compiled(context, plain, &compiled, &said);
    if (compiled != compiled_t::compiled)
    {
        printf("%s", core::c_string(&said));
    }
    PYCO_SCRIPT_REQUIRE(context, compiled == compiled_t::compiled);
    uint32_t met = 0;
    for (const char *name : NAMES)
    {
        for (const char *signature : SIGNATURES)
        {
            reason_t why = {};
            bool found = find(program, name, signature, &why)._program != nullptr;
            met += found ? 1 : 0;
            const entry_row_t entry = {.name = name, .signature = signature, .parameters = nullptr, .parameter_count = 0, .results = nullptr, .result_count = 0, .any_results = false, .optional = false};
            host_t *host = _host(context, &entry);
            program_t *held = _compiled(context, host, &compiled, &said);
            // No function of the root module's is E2006, and of another signature, or none a host calls, E2007.
            bool missing = strcmp(name, "nowhere") == 0 || strcmp(name, "mover.nothing") == 0 || strcmp(name, "mover.speed") == 0 || strcmp(name, "point.moved") == 0 || strcmp(name, "stack.nothing") == 0 || strcmp(name, "runner.update") == 0;
            char shown[256];
            snprintf(shown, sizeof(shown), "the host registered `%s :: %s`\n", name, signature);
            const char *all = core::c_string(&said);
            bool right = found ? compiled == compiled_t::compiled && strstr(all, "E200") == nullptr
                               : compiled == compiled_t::failed && strncmp(all, missing ? "E2006" : "E2007", 5) == 0 && (missing || strstr(all, shown) != nullptr);
            if (!right)
            {
                printf("`%s` as `%s`: %s, compiled %u\n%.*s\n%s", name, signature, found ? "found" : "not found", static_cast<uint32_t>(compiled), static_cast<int>(why.length), why.text, all);
            }
            PYCO_SCRIPT_CHECK(context, right);
            destroy(held);
            destroy(host);
        }
    }
    PYCO_SCRIPT_CHECK_EQUAL(context, met, 13u);
    core::destroy(&said);
    destroy(program);
    destroy(plain);
}

static entry_row_t _entry(const char *name, const char *signature, bool any_results = false, bool optional = false)
{
    return {.name = name, .signature = signature, .parameters = nullptr, .parameter_count = 0, .results = nullptr, .result_count = 0, .any_results = any_results, .optional = optional};
}

void what_a_host_expects_is_held_to_its_rules(test::context_t *context)
{
    const shared_type_t number = {.text = "int", .form = shared_form_t::written, .length = 0, .identity = nullptr, .element = nullptr, .value = nullptr};
    static const char HERE = 0;
    const shared_type_t unknown = {.text = "widget_t", .form = shared_form_t::declared, .length = 0, .identity = &HERE, .element = nullptr, .value = nullptr};
    const parameter_row_t parameters[] = {{"n", number, parameter_mode_t::value, false}, {nullptr, unknown, parameter_mode_t::reference, false}};
    static char longest[4200];
    snprintf(longest, sizeof(longest), "function(%0*d int)", 4150, 0);
    memset(longest + 9, 'n', 4150);
    refused_t rows[] = {
        {_entry(nullptr, "function()"), "an entry point with no name: a declaration needs one\n"},
        {_entry("Update", "function()"), "Update: its name is in lower case, as `max_speed`\n"},
        {_entry("mover.2", "function()"), "mover.2: a name is ASCII letters, digits and `_`, and begins with no digit\n"},
        {_entry("mover.", "function()"), "mover.: a name is ASCII letters, digits and `_`, and begins with no digit\n"},
        {_entry("update", "function(int)"), "update: its signature is none: one is written `function(count int, &near scene.node) int`, each parameter's name before its type\n"},
        {_entry("update", "function() int", true), "update: it may give any results, and its signature names some\n"},
        {_entry("update", longest), "update: its signature is longer than 4,096 bytes\n"},
        {_entry("update", "function()"), "update: its signature is given both as text and by its parts\n"},
        {_entry("update", nullptr), "update: its signature's rows are null\n"},
        {_entry("update", nullptr), "update: `widget_t` was never declared: add it to a module first, or give the name of the script's type it stands for\n"},
        {_entry("taken", "function()"), "taken: it is expected already\n"},
    };
    rows[7].row.parameters = parameters;
    rows[7].row.parameter_count = 1;
    rows[8].row.result_count = 1;
    rows[9].row.parameters = parameters;
    rows[9].row.parameter_count = 2;
    for (const refused_t &row : rows)
    {
        host_t *host = create_host(context->allocator);
        const entry_row_t taken = _entry("taken", "function(n int)");
        PYCO_SCRIPT_CHECK(context, expect_entry(host, &taken));
        bool refused = !expect_entry(host, &row.row) && !is_valid(host) && same_text(host_errors(host), row.said);
        if (!refused)
        {
            printf("`%s`: `%.*s`\n", row.said, static_cast<int>(host_errors(host).length), host_errors(host).data);
        }
        PYCO_SCRIPT_CHECK(context, refused);
        destroy(host);
    }
    PYCO_SCRIPT_CHECK(context, !expect_entry(nullptr, &rows[0].row));
    // Its rows are written as a script writes them, a type of the host's by its name, and what a program lacks is no
    // error where the entry is optional. One expected is used, whichever way it is found.
    host_t *host = create_host(context->allocator);
    module_t scene = add_module(host, "scene");
    const shared_type_t many = {.text = nullptr, .form = shared_form_t::array, .length = 0, .identity = nullptr, .element = &typed::shared_t<node_t>::TYPE, .value = nullptr};
    const shared_type_t failing = {.text = nullptr, .form = shared_form_t::result, .length = 0, .identity = nullptr, .element = &number, .value = &typed::shared_t<string_t>::TYPE};
    const shared_type_t maybe = {.text = nullptr, .form = shared_form_t::optional, .length = 0, .identity = nullptr, .element = &failing, .value = nullptr};
    const parameter_row_t given[] = {{"near", many, parameter_mode_t::mutable_reference, false}, {nullptr, maybe, parameter_mode_t::reference, false}};
    const shared_type_t results[] = {failing, number};
    entry_row_t spelled = _entry("moved", nullptr);
    spelled.parameters = given;
    spelled.parameter_count = 2;
    spelled.results = results;
    spelled.result_count = 2;
    const entry_row_t expected[] = {spelled, _entry("start", "function()", true), _entry("absent", "function()", false, true), _entry("mover.stop", "function(&mutable this mover)")};
    PYCO_SCRIPT_CHECK(context, add_handle<node_t>(scene, "node"));
    for (const entry_row_t &entry : expected)
    {
        PYCO_SCRIPT_CHECK(context, expect_entry(host, &entry));
    }
    static const char TEXT[] = "import scene\n\nmover :: struct { speed float }\nmover.stop :: mutable function() { this.speed = 0.0 }\nstart :: function() (int, int) { return 1, 2 }\nmoved :: function(near []scene.node) {\n}\nspare :: function() {\n}\n";
    compiler_t *compiler = create_compiler({.allocator = context->allocator});
    program_t *program = nullptr;
    compile_options_t options = {};
    options.host = host;
    PYCO_SCRIPT_CHECK(context, compile_text(compiler, {.data = TEXT, .length = sizeof(TEXT) - 1}, options, &program) == compiled_t::failed);
    const text_t said = diagnostics_text(compiler);
    core::string_builder_t whole = {.bytes = {.allocator = context->allocator}};
    const char *all = core::append(&whole, api::view(said)) ? core::c_string(&whole) : "";
    PYCO_SCRIPT_CHECK(context, strstr(all, "the host registered `moved :: function(&mutable near []scene.node, &?(int or string)) (int or string, int)`") != nullptr);
    PYCO_SCRIPT_CHECK(context, diagnostic_count(compiler) == 1 || (diagnostic_count(compiler) == 2 && strstr(all, "`spare`") != nullptr && strstr(all, "`start`") == nullptr && strstr(all, "`mover.stop`") == nullptr));
    const entry_row_t late = _entry("late", "function()");
    PYCO_SCRIPT_CHECK(context, !expect_entry(host, &late) && same_text(host_errors(host), "late: it was added after a program was compiled with this host\n"));
    core::destroy(&whole);
    destroy(compiler);
    destroy(host);
}
