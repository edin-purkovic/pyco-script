// tests/api/annotation_tests.cpp - a host's annotations (docs/language/19, plans/007-boundary 05-2): what it may
// register, by a row and by a line, each refusal's words; and the functions an annotation makes entry points of, found,
// called and held to the signature the host gave.

#include "cases.h"

#include <pyco-script/pyco_script.h>
#include <pyco-script/src/api/api.h>

#include <stddef.h>
#include <stdio.h>
#include <string.h>

using namespace pyco_script;

namespace
{
    enum class rank_t : uint8_t
    {
        low = 1,
        high = 4,
    };

    struct node_t
    {
        uint64_t bits;
    };

    // Its fields in another order than its parameters, and bytes between them that no script sees.
    struct range_t
    {
        void *own = nullptr;
        float32_t high = 20.0f;
        float32_t low = 0.0f;
        string_t unit = {};
        rank_t rank = rank_t::high;
        optional_t<int32_t> step = {};
        array_t<int32_t> stops = {};
    };

    struct refused_type_t
    {
        const char *type;
        const char *said;
    };

    struct registering_t
    {
        test::context_t *context;
        host_t *host;
        uint32_t read; // how much of its refusals was read already
    };
} // namespace

static void _refuses(registering_t *registering, bool taken, const char *expected, int32_t line)
{
    const text_t errors = host_errors(registering->host);
    const text_t said = {.data = errors.data + registering->read, .length = errors.length - registering->read};
    if (taken || said.length != strlen(expected) + 1 || memcmp(said.data, expected, said.length - 1) != 0 || said.data[said.length - 1] != '\n')
    {
        printf("%s: `%.*s`, not `%s`\n", taken ? "taken" : "refused", static_cast<int>(said.length), said.data, expected);
        test::fail_at(registering->context, __FILE__, line, expected);
    }
    registering->read = errors.length;
}
#define REFUSES(taken, expected) _refuses(&registering, (taken), (expected), __LINE__)

static shared_type_t _written(const char *text)
{
    return {.text = text, .form = shared_form_t::written, .length = 0, .identity = nullptr, .element = nullptr, .value = nullptr};
}

void a_host_registers_its_annotations(test::context_t *context)
{
    host_t *host = create_host(context->allocator);
    const module_t game = add_module(host, "game");
    PYCO_SCRIPT_CHECK(context, add_enum<rank_t>(game, "rank", {{"low", rank_t::low}, {"high", rank_t::high}}) && add_handle<node_t>(game, "node"));
    PYCO_SCRIPT_CHECK(context, add_annotation<range_t>(host, "range", {field("low", &range_t::low), optional_field("high", &range_t::high), optional_field("unit", &range_t::unit, "m"), optional_field("rank", &range_t::rank), optional_field("step", &range_t::step), optional_field("stops", &range_t::stops)}, {.targets = ON_FIELD | ON_PARAMETER, .repeatable = true}));
    PYCO_SCRIPT_CHECK(context, add_annotation(host, "match", {.targets = 0, .repeatable = false}) && add_annotation(host, "on_hit", {.targets = ON_FUNCTION | ON_METHOD, .repeatable = false}) && is_valid(host));
    const text_t errors = host_errors(host);
    printf("%.*s", static_cast<int>(errors.length), errors.data);

    // What the registry kept of it: the list's order, the struct's places, and what is left out.
    host::declarations_t declared = host::declarations(&host->registry);
    const uint32_t range = host::find_annotation(&declared, core::text("range"));
    PYCO_SCRIPT_REQUIRE(context, range == 0 && declared.annotations.data[0].parameter_count == 6 && declared.annotations.data[0].repeatable && declared.annotations.data[0].targets == (ON_FIELD | ON_PARAMETER) && declared.annotations.data[1].targets == 2047);
    static const char *const NAMES[] = {"low", "high", "unit", "rank", "step", "stops"};
    static const uint32_t OFFSETS[] = {offsetof(range_t, low), offsetof(range_t, high), offsetof(range_t, unit), offsetof(range_t, rank), offsetof(range_t, step), offsetof(range_t, stops)};
    for (uint32_t index = 0; index < 6; index++)
    {
        const host::annotation_parameter_t &parameter = declared.annotation_parameters.data[index];
        const host::field_t &field = declared.fields.data[declared.types.data[declared.annotations.data[0].type].first + parameter.field];
        PYCO_SCRIPT_CHECK(context, core::equal(field.name, core::text(NAMES[index])) && field.offset == OFFSETS[index] && (parameter.left_out == host::NO_DEFAULT) == (index == 0));
    }
    PYCO_SCRIPT_CHECK(context, declared.left_out.data[0].bits == 0x41A00000 && core::equal(declared.left_out.data[1].text, core::text("m")) && declared.left_out.data[2].bits == 4);

    registering_t registering = {.context = context, .host = host, .read = 0};
    int32_t seven = 7;
    const uint8_t two = 2;
    uint64_t words[4] = {5, 0, 0, 0};
    annotation_parameter_row_t parameters[] = {{.name = "value", .type = _written("int"), .offset = 0, .size = 4, .left_out = nullptr, .left_out_size = 0}, {.name = "other", .type = _written("int"), .offset = 4, .size = 4, .left_out = &seven, .left_out_size = 4}};
    annotation_row_t row = {.name = "one", .size = 8, .alignment = 4, .parameters = parameters, .parameter_count = 2, .targets = 0, .repeatable = false};
    REFUSES(add_annotation(host, static_cast<const annotation_row_t *>(nullptr)), "an annotation with no name: its row is null");
    row.name = nullptr;
    REFUSES(add_annotation(host, &row), "an annotation with no name: a declaration needs one");
    row.name = "range";
    REFUSES(add_annotation(host, &row), "@range: it is registered already");
    row.name = "Range";
    REFUSES(add_annotation(host, &row), "@Range: its name is in lower case, as `max_speed`");
    row.name = "two words";
    REFUSES(add_annotation(host, &row), "@two words: a name is ASCII letters, digits and `_`, and begins with no digit");
    row.name = "one";
    row.targets = 4096;
    REFUSES(add_annotation(host, &row), "@one: it stands on something past the last, `ON_PARAMETER`");
    row.targets = ON_FIELD;
    row.parameters = nullptr;
    REFUSES(add_annotation(host, &row), "@one: its parameters are null");
    row.parameters = parameters;
    row.size = 6;
    REFUSES(add_annotation(host, &row), "@one: its size is no multiple of its alignment");
    row.size = 8;
    // A parameter's name, its type, its place and what it leaves out.
    parameters[1].name = "value";
    REFUSES(add_annotation(host, &row), "@one: the parameter `value`: two parameters have its name");
    parameters[1].name = "Other";
    REFUSES(add_annotation(host, &row), "@one: the parameter `Other`: its name is in lower case, as `max_speed`");
    parameters[1].name = "other";
    parameters[1].offset = 0;
    REFUSES(add_annotation(host, &row), "@one: the parameters `value` and `other` both hold byte 0");
    parameters[1].offset = 8;
    REFUSES(add_annotation(host, &row), "@one: the parameter `other`: it ends at 12, past the struct's 8 bytes");
    parameters[1].offset = 4;
    parameters[0].type = _written("bool");
    parameters[0].size = 1;
    parameters[0].left_out = &two;
    parameters[0].left_out_size = 1;
    REFUSES(add_annotation(host, &row), "@one: the parameter `value`: where it is left out, it holds a `bool` that is neither 0 nor 1");
    parameters[0].type = _written("game.rank");
    REFUSES(add_annotation(host, &row), "@one: the parameter `value`: where it is left out, it holds a value no case has in `game.rank`");
    parameters[0].left_out_size = 2;
    REFUSES(add_annotation(host, &row), "@one: the parameter `value`: where it is left out, its value takes 2 bytes, and `game.rank` takes 1");
    row.size = 24;
    row.alignment = 8;
    parameters[0].offset = 8;
    parameters[0].size = 8;
    parameters[0].left_out_size = 8;
    parameters[0].left_out = words;
    static const refused_type_t TYPES[] = {
        {"game.node", "no constant holds a handle, which names something only while the host has it"},
        {"[string: int]", "no annotation takes a map"},
        {"[][string: int]", "no annotation takes a map"},
        {"[]int", "where it is left out, it holds a block that a run made, and a constant's string, array or map inside a struct is empty"},
        {"game.nowhere", "`game.nowhere` is no type of this host: declare it before what uses it"},
        {"span[int]", "`span[int]` is no type a host shares: those are numbers, `bool`, `string`, vectors, the host's own types, and `?T`, `[N]T`, `[]T` and `[K: V]` of them"},
        {"function(int)", "`function(int)` is no type a host shares: those are numbers, `bool`, `string`, vectors, the host's own types, and `?T`, `[N]T`, `[]T` and `[K: V]` of them"},
    };
    for (const refused_type_t &type : TYPES)
    {
        char said[256];
        snprintf(said, sizeof(said), "@one: the parameter `value`: %s", type.said);
        parameters[0].type = _written(type.type);
        REFUSES(add_annotation(host, &row), said);
    }
    parameters[0].type = _written("string");
    parameters[0].left_out = "a\xFF";
    parameters[0].left_out_size = 2;
    REFUSES(add_annotation(host, &row), "@one: the parameter `value`: where it is left out, its text is not UTF-8: `a\\xFF`");

    // An entry by an annotation.
    entry_row_t entry = {.name = nullptr, .signature = "function(count int)", .parameters = nullptr, .parameter_count = 0, .results = nullptr, .result_count = 0, .any_results = false, .optional = false};
    REFUSES(expect_annotated(host, "missing", &entry), "missing: no annotation of its name is registered: register it first");
    REFUSES(expect_annotated(host, nullptr, &entry), ": no annotation of its name is registered: register it first");
    REFUSES(expect_annotated(host, "on_hit", nullptr), "an entry point with no name: its row is null");
    entry.name = "update";
    REFUSES(expect_annotated(host, "on_hit", &entry), "on_hit: an entry point is known by its name or by its annotation, not by both");
    entry.name = nullptr;
    PYCO_SCRIPT_CHECK(context, expect_annotated(host, "on_hit", &entry));
    REFUSES(expect_annotated(host, "on_hit", &entry), "on_hit: it is expected already");
    host::close(&host->registry);
    row.name = "late";
    REFUSES(add_annotation(host, &row), "@late: it was added after a program was compiled with this host");
    destroy(host);
}
#undef REFUSES

// ---- entry points ---------------------------------------------------------------------------------------------------

namespace
{
    struct marked_t
    {
        const char *name;
        const char *text;
        const char *library; // `lib`, or null
        const char *listed;  // the diagnostics' lines that begin with a code, each `CODE line:column`
        const char *note;    // held by the text, or null
    };
} // namespace

void an_annotation_marks_the_entry_points(test::context_t *context)
{
    host_t *host = create_host(context->allocator);
    PYCO_SCRIPT_CHECK(context, add_annotation(host, "on_hit", {.targets = ON_FUNCTION | ON_METHOD, .repeatable = true}) && add_annotation(host, "on_start", {.targets = ON_FUNCTION, .repeatable = false}) && add_annotation(host, "plain", {.targets = 0, .repeatable = false}) &&
                                   expect_annotated<int32_t(int32_t)>(host, "on_hit") && expect_annotated<void()>(host, "on_start") && expect_entry<void()>(host, "main") && is_valid(host));
    const text_t refused = host_errors(host);
    printf("%.*s", static_cast<int>(refused.length), refused.data);
    static const char NOTE[] = "`@on_hit` marks an entry point of the root module's, and the host registered it as `function(int) int`";
    static const marked_t PROGRAMS[] = {
        {"used, whoever calls it", "@on_hit\nhurt :: function(by_much int) int {\n    return by_much * 2\n}\n\n@on_hit @plain healed :: function(n int) int {\n    return n\n}\n\n@on_start\nbegin :: function() {\n}\n\nmain :: function() {\n}\n", nullptr, "", nullptr},
        {"unused without one", "@plain\nhurt :: function(n int) int {\n    return n\n}\n\nmain :: function() {\n}\n", nullptr, "W0203 2:1\n", nullptr},
        {"of another signature", "@on_hit\nhurt :: function(n float) int {\n    return int(n)\n}\n\nmain :: function() {\n}\n", nullptr, "E2007 2:1\n", NOTE},
        {"another result", "@on_hit\nhurt :: function(n int) {\n    _ = n\n}\n\nmain :: function() {\n}\n", nullptr, "E2007 2:1\n", NOTE},
        {"generic", "@on_hit\nhurt :: function[T](n T) T {\n    return n\n}\n\nmain :: function() {\n}\n", nullptr, "E2007 2:1\n", NOTE},
        {"a method", "kept :: struct { n int }\n\n@on_hit\nkept.hurt :: function(n int) int {\n    return this.n + n\n}\n\nmain :: function() {\n}\n", nullptr, "E2007 4:6\n", NOTE},
        {"twice on one", "@on_hit @on_hit\nhurt :: function() {\n}\n\nmain :: function() {\n}\n", nullptr, "E2007 2:1\n", NOTE},
        {"by two annotations, one right", "@on_hit @on_start\nhurt :: function() {\n}\n\nmain :: function() {\n}\n", nullptr, "E2007 2:1\n", NOTE},
        {"in another module", "import lib\n\nmain :: function() {\n    _ = lib.hurt(1)\n}\n", "@on_hit\nexport hurt :: function(n int) int {\n    return n\n}\n", "E2007 2:8\n", NOTE},
        {"where it doesn't stand", "@on_start\nLIMIT :: 5\n\nmain :: function() {\n}\n", nullptr, "E1902 1:1\n", "goes on a function"},
        {"what one marks calls another", "@on_start\nbegin :: function() {\n    helper()\n}\n\nhelper :: function() {\n}\n\nmain :: function() {\n}\n", nullptr, "", nullptr},
    };
    compiler_t *compiler = create_compiler({.allocator = context->allocator});
    for (const marked_t &marked : PROGRAMS)
    {
        const api_file_t files[] = {{"main.pyco", marked.text}, {"lib.pyco", marked.library}};
        const api_files_t given = {files, marked.library != nullptr ? 2u : 1u};
        compile_options_t options = {.root = text_of("main.pyco"), .files = source_files(&given), .host = host};
        program_t *program = nullptr;
        const compiled_t compiled = compile(compiler, options, &program);
        char listed[512] = "";
        uint32_t length = 0;
        for (uint32_t index = 0; index < diagnostic_count(compiler); index++)
        {
            const diagnostic_t said = diagnostic(compiler, index);
            length += static_cast<uint32_t>(snprintf(listed + length, sizeof(listed) - length, "%.*s %u:%u\n", static_cast<int>(said.code.length), said.code.data, said.position.line, said.position.column));
        }
        const text_t all = diagnostics_text(compiler);
        const bool noted = marked.note == nullptr || strstr(all.data, marked.note) != nullptr;
        const bool right = strcmp(listed, marked.listed) == 0 && noted && (compiled == compiled_t::compiled) == (strchr(marked.listed, 'E') == nullptr);
        if (!right)
        {
            printf("%s: %u\n%s%.*s", marked.name, static_cast<uint32_t>(compiled), listed, static_cast<int>(all.length), all.data);
            test::fail_at(context, __FILE__, __LINE__, marked.name);
        }
        if (program != nullptr && strstr(marked.text, "healed") != nullptr)
        {
            context_t *running = create_context({.allocator = context->allocator});
            int32_t gave[2] = {};
            PYCO_SCRIPT_CHECK(context, call(running, find_entry<int32_t(int32_t)>(program, "hurt"), &gave[0], 4) == call_status_t::returned && call(running, find_entry<int32_t(int32_t)>(program, "healed"), &gave[1], 4) == call_status_t::returned && gave[0] == 8 && gave[1] == 4);
            destroy(running);
        }
        destroy(program);
    }
    destroy(compiler);
    destroy(host);
}
