// tests/api/program_tests.cpp - a value given to an entry of another program than the one that made it
// (docs/language/20, "What an entry is given", plans/007-boundary 03 T3, AQ723): a constant that stands in its own
// program, and a block that names its types by that program's numbers, each by every mode, alone and inside another
// value.

#include "cases.h"

#include <pyco-script/pyco_script.h>
#include <pyco-script/src/api/api.h>

#include <stdio.h>
#include <string.h>

using namespace pyco_script;

namespace
{
    struct sack_t
    {
        int32_t id;
        string_t name;
    };

    struct holding_t
    {
        string_t word;
        array_t<sack_t> all;
        map_t<string_t, sack_t> seen;
    };

    // What the giver's entry leaves its host: run-made but for the constants, the last three.
    struct given_t
    {
        string_t made;
        array_t<sack_t> all;
        map_t<string_t, sack_t> seen;
        array_t<int32_t> numbers;
        holding_t holding;
        string_t word;
        array_t<string_t> words;
        map_t<string_t, int32_t> ages;
    };

    // How a value is told to be another program's: in every build, with asserts alone, by a constant alone, or not.
    enum class told_t : uint32_t
    {
        always = 0,
        with_asserts,
        never,
    };

    struct crossed_t
    {
        const char *type;
        const char *name; // of the keeper's three functions for it
        uint32_t value;   // its place in `given_t`'s order, or past them one below
        told_t apart;     // between programs whose types are numbered apart
        told_t alike;     // and between two of one text
        const char *said; // after `argument 0`
    };
} // namespace

// Types before the shared ones, so that the giver's numbers are no keeper's.
static const char APART[] = "pad :: struct { a float, b [3]float, names []string, more ?[]float }\n"
                            "first :: function(p pad, q ?pad) float { return p.a }\n";
static const char SHARED[] = "sack :: struct { id int, name string }\n"
                             "holding :: struct { word string, all []sack, seen [string: sack] }\n"
                             "given :: function(n int) (string, []sack, [string: sack], []int, holding, string, []string, [string: int]) {\n"
                             "    one := sack { .id = n, .name = \"n{n}\" }\n"
                             "    return \"made {n}\", [one], [\"k\": one], [n, n], holding { .all = [one] }, \"a constant\", [\"first\", \"second\"], [\"ana\": 1]\n}\n"
                             "constant :: function() string { return \"a constant\" }\n";

static const crossed_t CROSSED[] = {
    {"string", "string", 0, told_t::never, told_t::never, nullptr},
    {"[]sack", "sacks", 1, told_t::always, told_t::never, " is an array of another program's: make it one of this program's by `make_array`"},
    {"[string: sack]", "seen", 2, told_t::always, told_t::never, " is a map of another program's: make it one of this program's by `insert_entry`"},
    {"[]int", "numbers", 3, told_t::never, told_t::never, nullptr},
    {"holding", "holding", 4, told_t::with_asserts, told_t::never, " holds an array of another program's: make it one of this program's by `make_array`"},
    {"string", "string", 5, told_t::always, told_t::always, " is a string of another program's: "},
    {"[]string", "words", 6, told_t::always, told_t::always, " is an array of another program's: make it one of this program's by `make_array`"},
    {"[string: int]", "ages", 7, told_t::always, told_t::always, " is a map of another program's: make it one of this program's by `insert_entry`"},
    {"?string", "maybe", 8, told_t::with_asserts, told_t::with_asserts, " holds a string of another program's: make it one of this program's by `make_text`"},
    {"[2]string", "pair", 9, told_t::with_asserts, told_t::with_asserts, " holds a string of another program's: make it one of this program's by `make_text`"},
    {"string", "string", 11, told_t::always, told_t::always, " is a string of another program's: "}, // an element of its array
    {"span[string]", "span", 10, told_t::with_asserts, told_t::with_asserts, " holds a string of another program's: make it one of this program's by `make_text`"},
};

static program_t *_compiled(test::context_t *context, const char *before, bool keeper)
{
    core::string_builder_t text = {.bytes = {.allocator = context->allocator}};
    bool kept = core::append(&text, core::text(before)) && core::append(&text, core::text(SHARED));
    for (const crossed_t &crossed : CROSSED)
    {
        if (!keeper || crossed.value == 5 || crossed.value == 11) // the string's three once
        {
            continue;
        }
        bool span = crossed.value == 10;
        const char *const MODES[] = {"", "&", "&mutable "};
        const char *const NAMES[] = {"take_", "see_", "write_"};
        for (uint32_t mode = span ? 1 : 0; mode < 3 && kept; mode++)
        {
            kept = core::append(&text, core::text(NAMES[mode])) && core::append(&text, core::text(crossed.name)) && core::append(&text, core::text(" :: function(")) && core::append(&text, core::text(MODES[mode])) && core::append(&text, core::text("v ")) &&
                   core::append(&text, core::text(crossed.type)) && core::append(&text, core::text(") int { return 1 }\n"));
        }
    }
    compiler_t *compiler = create_compiler({.allocator = context->allocator});
    program_t *program = nullptr;
    if (!kept || compile_text(compiler, {.data = text.bytes.data, .length = text.bytes.count}, {}, &program) != compiled_t::compiled)
    {
        text_t listed = diagnostics_text(compiler);
        printf("%.*s", static_cast<int>(listed.length), listed.data);
    }
    PYCO_SCRIPT_CHECK(context, program != nullptr);
    destroy(compiler);
    core::destroy(&text);
    return program;
}

void a_value_is_its_programs(test::context_t *context)
{
    // What asserts alone tell is given to a build that has them: with none the entry would let another program's nested
    // value go by its own program's records.
    uint32_t untold = 0;
    for (uint32_t twin = 0; twin < 2; twin++) // the giver's types numbered apart, and as the keeper's are
    {
        program_t *giver = _compiled(context, twin == 0 ? APART : "", twin == 1);
        program_t *keeper = _compiled(context, "", true);
        PYCO_SCRIPT_REQUIRE(context, giver != nullptr && keeper != nullptr);
        context_t *running = create_context({.allocator = context->allocator});
        const int32_t one = 1;
        function_t gives = find(giver, "given", "function(n int) (string, []sack, [string: sack], []int, holding, string, []string, [string: int])");
        for (const crossed_t &crossed : CROSSED)
        {
            const told_t told = twin == 0 ? crossed.apart : crossed.alike;
            for (uint32_t mode = crossed.value == 10 ? 1 : 0; mode < 3; mode++)
            {
                if (told == told_t::with_asserts && PYCO_SCRIPT_ASSERTS == 0)
                {
                    untold++;
                    continue;
                }
                given_t given = {};
                const argument_t giving[] = {{.address = &one, .size = 4, .kind = argument_kind_t::value},
                                             {.address = &given.made, .size = 8, .kind = argument_kind_t::value},
                                             {.address = &given.all, .size = 8, .kind = argument_kind_t::value},
                                             {.address = &given.seen, .size = 8, .kind = argument_kind_t::value},
                                             {.address = &given.numbers, .size = 8, .kind = argument_kind_t::value},
                                             {.address = &given.holding, .size = sizeof(holding_t), .kind = argument_kind_t::value},
                                             {.address = &given.word, .size = 8, .kind = argument_kind_t::value},
                                             {.address = &given.words, .size = 8, .kind = argument_kind_t::value},
                                             {.address = &given.ages, .size = 8, .kind = argument_kind_t::value}};
                PYCO_SCRIPT_CHECK(context, call(running, gives, giving, 9) == call_status_t::returned);
                const optional_t<string_t> maybe = {.held = given.word, .present = true};
                string_t pair[2] = {{}, given.word};
                const span_t<string_t> all = {.first = pair, .count = 2, .stride = sizeof(string_t)};
                const void *const OTHERS[] = {&maybe, pair, &all, elements_of(given.words).first};
                const uint32_t SIZES[] = {sizeof(maybe), sizeof(pair), sizeof(all), sizeof(string_t)};
                int32_t gave = 0;
                const argument_t taking[] = {{.address = crossed.value < 8 ? giving[1 + crossed.value].address : OTHERS[crossed.value - 8], .size = crossed.value < 8 ? giving[1 + crossed.value].size : SIZES[crossed.value - 8], .kind = argument_kind_t::value},
                                             {.address = &gave, .size = sizeof(gave), .kind = argument_kind_t::value}};
                char name[32];
                char signature[64];
                snprintf(name, sizeof(name), "%s%s", mode == 0 ? "take_" : mode == 1 ? "see_" : "write_", crossed.name);
                snprintf(signature, sizeof(signature), "function(%sv %s) int", mode == 0 ? "" : mode == 1 ? "&" : "&mutable ", crossed.type);
                call_status_t status = call(running, find(keeper, name, signature), taking, 2);
                bool refused = told != told_t::never;
                char wanted[256] = "";
                if (refused)
                {
                    snprintf(wanted, sizeof(wanted), "`%s`: argument 0%s%s", name, crossed.said, crossed.value != 5 && crossed.value != 11 ? "" : mode < 2 ? "give its text, as a `text`" : "make it one of this program's by `make_text`");
                }
                bool right = status == (refused ? call_status_t::mismatched : call_status_t::returned) && same_text(trap_message(running), wanted) && (refused || gave == 1);
                if (!right)
                {
                    text_t said = trap_message(running);
                    printf("%s, numbered %s: status %u, `%.*s`, not `%s`\n", name, twin == 0 ? "apart" : "alike", static_cast<uint32_t>(status), static_cast<int>(said.length), said.data, wanted);
                }
                PYCO_SCRIPT_CHECK(context, right);
            }
        }
        destroy(running);
        destroy(giver);
        destroy(keeper);
    }
    PYCO_SCRIPT_CHECK(context, untold == (PYCO_SCRIPT_ASSERTS != 0 ? 0 : 19));
}

namespace
{
    // What a host's function gets of another program and hands to its own caller.
    struct passing_t
    {
        const program_t *other;
        uint32_t way;
    };
} // namespace

static void _passes(host_call_t *call, void *data)
{
    const passing_t *passing = static_cast<const passing_t *>(data);
    context_t *context = context_of(call);
    string_t word = {};
    const argument_t values[] = {{.address = &word, .size = sizeof(word), .kind = argument_kind_t::value}};
    bool ran = pyco_script::call(context, find(passing->other, "constant", "function() string"), values, 1) == call_status_t::returned;
    if (ran && passing->way == 1)
    {
        write_bytes(call, 0, &word, sizeof(word));
    }
    if (ran && passing->way == 0)
    {
        give_bytes(call, 0, &word, sizeof(word));
        return;
    }
    give_text(call, 0, text_of(word)); // its text is any program's
}

void a_hosts_function_gives_values_of_its_callers_program(test::context_t *context)
{
    passing_t passing = {.other = nullptr, .way = 0};
    host_t *host = create_host(context->allocator);
    module_t scene = add_module(host, "scene");
    const function_row_t passes = {.name = "passes", .signature = "function(&mutable word string) string", .parameters = nullptr, .parameter_count = 0, .results = nullptr, .result_count = 0, .called = _passes, .function_data = &passing, .effect = effect_t::may_call_script, .traps = nullptr, .trap_count = 0};
    PYCO_SCRIPT_CHECK(context, add_function(scene, &passes) && is_valid(host));
    static const char TEXT[] = "import scene\n\nconstant :: function() string { return \"a constant\" }\npasses :: function() string {\n    word := \"mine\"\n    return scene.passes(&mutable word) + word\n}\n";
    program_t *programs[2] = {};
    compiler_t *compiler = create_compiler({.allocator = context->allocator});
    for (program_t *&program : programs)
    {
        compile_options_t options = {.host = host};
        PYCO_SCRIPT_CHECK(context, compile_text(compiler, {.data = TEXT, .length = sizeof(TEXT) - 1}, options, &program) == compiled_t::compiled);
    }
    destroy(compiler);
    context_t *running = create_context({.allocator = context->allocator});
    const char *const SAID[] = {"scene.passes gave a value of another program's as result 0", "scene.passes left a value of another program's in argument 0, `word`", ""};
    for (uint32_t own = 0; own < 2; own++)
    {
        passing.other = programs[own];
        for (passing.way = 0; passing.way < 3; passing.way++)
        {
            string_t text = {};
            const argument_t values[] = {{.address = &text, .size = sizeof(text), .kind = argument_kind_t::value}};
            call_status_t status = call(running, find(programs[0], "passes", "function() string"), values, 1);
            bool refused = own == 1 && passing.way < 2;
            PYCO_SCRIPT_CHECK(context, status == (refused ? call_status_t::broken_promise : call_status_t::returned) && same_text(trap_message(running), refused ? SAID[passing.way] : ""));
            PYCO_SCRIPT_CHECK(context, refused || same_text(text_of(text), passing.way == 1 ? "a constanta constant" : "a constantmine"));
        }
    }
    destroy(running);
    destroy(programs[0]);
    destroy(programs[1]);
    destroy(host);
}
