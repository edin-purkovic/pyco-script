// tests/api/host_tests.cpp - what a host offers its scripts (docs/language/20, plans/007-boundary 01), through
// pyco_script.h: each declaration refused with its reason's words, a program over a host's module held to its twin
// over a script's that declares the same, what a program records of its host, and the host closed by its compile.

#include "cases.h"

#include "test_host/test_host.h"

#include <pyco-script/src/api/api.h>

#include <stdio.h>
#include <string.h>

using namespace pyco_script;

namespace
{
    // ---- the twins' host --------------------------------------------------------------------------------------------

    enum class level_t : uint8_t
    {
        low = 0,
        high,
    };

    // Its values neither its cases' places nor in their order, one below 0.
    enum class kind_t : int16_t
    {
        far = 40,
        below = -5,
        near = 7,
    };

    struct particle_t
    {
        vector3_t position;
        vector3_t velocity;
    };

    // Bytes of the host's own before, between and after what it names, and an alignment of 16.
    struct body_t
    {
        level_t strength;
        uint8_t own_low[3];
        float32_t mass;
        uint64_t id;
        void *own_middle;
        vector3_t position;
        alignas(16) vector3_t velocity;
        uint32_t own_last;
    };

    struct crate_t
    {
        int32_t count;
        body_t held;
        uint8_t own[24];
    };

    struct tag_t
    {
        int16_t rank;
        float64_t own;
        string_t name;
    };

    struct object_t
    {
        uint64_t id;
    };

    struct link_t
    {
        object_t target;
        int32_t count;
        optional_t<object_t> way;
    };

    // A host's own type that stands for a script's.
    struct own_vector_t
    {
        float32_t at[3];
    };

    // What a script module declares to be the host's twin, but for the bytes only the host knows of.
    const char *const TWIN_MODULE = "export LIMIT :: int(100)\n"
                                    "export NAME :: \"boss\"\n"
                                    "export NOTHING :: \"\"\n"
                                    "export UP :: vec3(0.0, 1.0, 0.0)\n"
                                    "export SPEED :: 2.5\n"
                                    "export LARGEST :: uint64(18446744073709551615)\n"
                                    "export WARNING :: level.high\n"
                                    "export KIND :: kind.near\n"
                                    "export BELOW :: kind.below\n"
                                    "export START :: body { .strength = level.high, .mass = 1.5, .id = 7, .position = vec3(1.0, 2.0, 3.0), .velocity = vec3(4.0, 5.0, 6.0) }\n"
                                    "export EMPTY :: crate{}\n"
                                    "export UNTITLED :: tag { .rank = -3 }\n"
                                    "export CELLS :: cells()\n"
                                    "export SEVENS :: sevens()\n"
                                    "export ZEROS :: zeros()\n"
                                    "export MAYBE :: maybe(true)\n"
                                    "export NEVER :: maybe(false)\n"
                                    "\n"
                                    "cells :: function() [3]int {\n"
                                    "    made := [3]int{}\n"
                                    "    made[0] = 1\n"
                                    "    made[2] = 3\n"
                                    "    return made\n"
                                    "}\n"
                                    "\n"
                                    "sevens :: function() [300]int {\n"
                                    "    made := [300]int{}\n"
                                    "    for index in 0 ..< 300 {\n"
                                    "        made[index] = 7\n"
                                    "    }\n"
                                    "    return made\n"
                                    "}\n"
                                    "\n"
                                    "zeros :: function() [300]int {\n"
                                    "    return [300]int{}\n"
                                    "}\n"
                                    "\n"
                                    "maybe :: function(held bool) ?level {\n"
                                    "    return if held then level.high else none\n"
                                    "}\n"
                                    "\n"
                                    "export level :: enum uint8 { low, high }\n"
                                    "\n"
                                    "export kind :: enum int16 { far = 40, below = -5, near = 7 }\n"
                                    "\n"
                                    "export particle :: struct { position vec3, velocity vec3 }\n"
                                    "\n"
                                    "export body :: struct { strength level, mass float, id uint64, position vec3, velocity vec3 }\n"
                                    "\n"
                                    "export crate :: struct { count int, held body }\n"
                                    "\n"
                                    "export tag :: struct { rank int16, name string }\n";
} // namespace

template <> struct pyco_script::stands_for<own_vector_t>
{
    using type = vector3_t;
};

// The twins' module and what a script can't declare: a handle, and a struct that holds one.
static bool _offer(host_t *host)
{
    module_t test = add_module(host, "test");
    add_enum<level_t>(test, "level", {{"low", level_t::low}, {"high", level_t::high}});
    add_enum<kind_t>(test, "kind", {{"far", kind_t::far}, {"below", kind_t::below}, {"near", kind_t::near}});
    add_type(test, "particle", {field("position", &particle_t::position), field("velocity", &particle_t::velocity)});
    // Not in their offsets' order, which is the script's all the same (H11).
    add_type(test, "body", {field("velocity", &body_t::velocity), field("strength", &body_t::strength), field("id", &body_t::id), field("mass", &body_t::mass), field("position", &body_t::position)});
    add_type(test, "crate", {field("count", &crate_t::count), field("held", &crate_t::held)});
    add_type(test, "tag", {field("rank", &tag_t::rank), field("name", &tag_t::name)});
    add_handle<object_t>(test, "object");
    add_type(test, "link", {field("target", &link_t::target), field("count", &link_t::count), field("way", &link_t::way)});
    add_constant(test, "LIMIT", 100);
    add_constant(test, "NAME", "boss");
    add_constant(test, "NOTHING", "");
    add_constant(test, "UP", own_vector_t{{0.0f, 1.0f, 0.0f}});
    add_constant(test, "SPEED", 2.5f);
    add_constant(test, "LARGEST", UINT64_MAX);
    add_constant(test, "WARNING", level_t::high);
    add_constant(test, "KIND", kind_t::near);
    add_constant(test, "BELOW", kind_t::below);
    // Its own bytes hold what no script sees and no program may keep.
    body_t start;
    memset(&start, 0xA5, sizeof(start));
    start.strength = level_t::high;
    start.mass = 1.5f;
    start.id = 7;
    start.position = {1.0f, 2.0f, 3.0f};
    start.velocity = {4.0f, 5.0f, 6.0f};
    add_constant(test, "START", start);
    add_constant(test, "EMPTY", crate_t{});
    add_constant(test, "UNTITLED", tag_t{.rank = -3, .own = 1.0, .name = {}});
    const int32_t cells[3] = {1, 0, 3};
    add_constant(test, "CELLS", cells);
    int32_t sevens[300];
    int32_t zeros[300];
    for (uint32_t index = 0; index < 300; index++)
    {
        sevens[index] = 7;
        zeros[index] = 0;
    }
    add_constant(test, "SEVENS", sevens);
    add_constant(test, "ZEROS", zeros);
    add_constant(test, "MAYBE", optional_t<level_t>{.held = level_t::high, .present = true});
    add_constant(test, "NEVER", optional_t<level_t>{.held = level_t::high, .present = false});
    return is_valid(host);
}

static bool _is(core::string_view_t text, const char *expected)
{
    return core::equal(text, core::text(expected));
}

// ---- how a program ends --------------------------------------------------------------------------------------------

namespace
{
    // How a program ended at one level, all of it that a script can tell, as one text.
    struct ended_t
    {
        compiled_t compiled;
        call_status_t status;
        core::string_builder_t said;
    };
} // namespace

// `main() int` of `files`, compiled with `host`, run, and written down: each diagnostic, then the value or the trap.
// The program is held against what the host declares, which must be what it was compiled with.
static ended_t _end(test::context_t *context, const api_files_t *files, host_t *host, bool unoptimized)
{
    ended_t ended = {.compiled = compiled_t::none, .status = call_status_t::none, .said = {.bytes = {.allocator = context->allocator}}};
    compiler_t *compiler = create_compiler({.allocator = context->allocator});
    program_t *program = nullptr;
    compile_options_t options = {.root = text_of("main.pyco"), .files = source_files(files), .unoptimized = unoptimized};
    options.host = host;
    ended.compiled = compile(compiler, options, &program);
    bool kept = true;
    for (uint32_t index = 0; index < diagnostic_count(compiler); index++)
    {
        diagnostic_t shown = diagnostic(compiler, index);
        kept = kept && core::append(&ended.said, api::view(shown.code)) && core::append_byte(&ended.said, ' ') && core::append(&ended.said, api::view(shown.position.file)) && core::append_byte(&ended.said, ':') &&
               core::append_unsigned(&ended.said, shown.position.line) && core::append_byte(&ended.said, ':') && core::append_unsigned(&ended.said, shown.position.column) && core::append_byte(&ended.said, ' ') &&
               core::append(&ended.said, api::view(shown.message)) && core::append_byte(&ended.said, '\n');
    }
    kept = kept && core::append(&ended.said, api::view(fault(compiler)));
    destroy(compiler);
    if (program != nullptr)
    {
        if (host != nullptr)
        {
            const host::declarations_t declared = host::declarations(&host->registry);
            core::string_builder_t difference = {.bytes = {.allocator = context->allocator}};
            PYCO_SCRIPT_CHECK(context, host::held_against(&program->verified, &declared, context->allocator, &difference) == host::held_t::alike);
            core::destroy(&difference.bytes);
        }
        const value_type_t result = value_type_t::int32;
        function_t function = find(program, text_of("main"), {.parameters = nullptr, .parameter_count = 0, .results = &result, .result_count = 1});
        context_t *running = create_context({.allocator = context->allocator, .step_budget = 2000000});
        value_t value = {};
        ended.status = call(running, function, nullptr, 0, &value, 1);
        kept = kept && (ended.status == call_status_t::returned ? core::append_integer(&ended.said, value.as.int32) : core::append(&ended.said, api::view(render_trap(running))));
        destroy(running);
        destroy(program);
    }
    PYCO_SCRIPT_CHECK(context, kept);
    return ended;
}

// Whether a program ended as `codes` says: at each of its errors in order, `trap`, or, with none, at its end.
static bool _ends(const ended_t &ended, const char *codes)
{
    if (strcmp(codes, "trap") == 0)
    {
        return ended.compiled == compiled_t::compiled && ended.status == call_status_t::trapped;
    }
    core::string_view_t said = core::view(&ended.said);
    const char *at = codes;
    bool right = true;
    uint32_t line = 0;
    while (line < said.length && ended.compiled != compiled_t::compiled && right)
    {
        core::string_view_t rest = core::slice(said, line, said.length);
        uint32_t length = 0;
        right = core::find(rest, core::text("\n"), &length);
        if (rest.data[0] == 'E')
        {
            right = right && strncmp(at, rest.data, 5) == 0;
            at += right ? (at[5] == ',' ? 6 : 5) : 0;
        }
        line += length + 1;
    }
    return right && *at == 0 && (codes[0] != 0 ? ended.compiled == compiled_t::failed : ended.compiled == compiled_t::compiled && ended.status == call_status_t::returned);
}

namespace
{
    struct twin_t
    {
        const char *name;
        const char *codes; // host_twins.inc
        const char *text;
        const char *second; // another file's path, or null
        const char *second_text;
    };

    const twin_t TWINS[] = {
#include "host_twins.inc"
    };
} // namespace

void a_program_over_a_host_ends_as_its_twin(test::context_t *context)
{
    // The stage's proof (plans/007-boundary 01, "The halves and their checks"): what a script writes over a host's
    // module and over a script's module that declares the same ends alike, at both levels, in what it returns or how it
    // traps and in every diagnostic, its place and its words; a note may differ (H3).
    host_t *host = create_host(context->allocator);
    PYCO_SCRIPT_REQUIRE(context, _offer(host));
    for (const twin_t &twin : TWINS)
    {
        const api_file_t files[] = {{"main.pyco", twin.text}, {twin.second == nullptr ? "test.pyco" : twin.second, twin.second == nullptr ? TWIN_MODULE : twin.second_text}, {"test.pyco", TWIN_MODULE}};
        const api_files_t scripts = {.files = files, .count = twin.second == nullptr ? 2u : 3u};
        const api_files_t hosted = {.files = files, .count = twin.second == nullptr ? 1u : 2u};
        for (uint32_t level = 0; level < 2; level++)
        {
            ended_t over_host = _end(context, &hosted, host, level == 1);
            ended_t over_script = _end(context, &scripts, nullptr, level == 1);
            bool alike = over_host.compiled == over_script.compiled && over_host.status == over_script.status && core::equal(core::view(&over_host.said), core::view(&over_script.said));
            if (!alike || !_ends(over_host, twin.codes))
            {
                core::string_view_t first = core::view(&over_host.said);
                core::string_view_t second = core::view(&over_script.said);
                printf("%s, level %u: over the host %u, %u:\n%.*s\nover the script %u, %u:\n%.*s\n", twin.name, level, static_cast<uint32_t>(over_host.compiled), static_cast<uint32_t>(over_host.status), static_cast<int>(first.length), first.data,
                       static_cast<uint32_t>(over_script.compiled), static_cast<uint32_t>(over_script.status), static_cast<int>(second.length), second.data);
                test::fail_at(context, __FILE__, __LINE__, twin.name);
            }
            core::destroy(&over_host.said.bytes);
            core::destroy(&over_script.said.bytes);
        }
    }
    destroy(host);
}

// ---- a handle, which no script can declare
// ---------------------------------------------------------------------------

namespace
{
    struct alone_t
    {
        const char *name;
        const char *codes;
        const char *said; // what a program that compiles ends with: its value, or its trap's text; null for any
        const char *text;
    };

    // A script makes only the zero handle, until a host's function gives it another (stage 02): what one may do is
    // held here, with each answer worked out by hand.
    const alone_t ALONE[] = {
        {"its default, equal to itself", "", "1", "main :: function() int {\n    a := test.object{}\n    b := test.object{}\n    b = a\n    return if a == b && !(a != b) then 1 else 0\n}\n"},
        {"its text", "", "1", "HELD :: \"{test.object{}}\"\n\nmain :: function() int {\n    a := test.object{}\n    return if \"{a}\" == HELD && HELD == \"test.object(0x0000000000000000)\" then 1 else 0\n}\n"},
        {"a map's key", "", "21", "main :: function() int {\n    held := [test.object: int]{}\n    held[test.object{}] = 1\n    held[test.object{}] = 2\n    return (held[test.object{}] ?? 0) * 10 + held.length()\n}\n"},
        {"in an array, a fixed array, an optional and a result", "", "1111",
         "find :: function(up bool) test.object or string {\n    if up {\n        return test.object{}\n    }\n    fail \"no\"\n}\n\nmain :: function() int {\n    zero := test.object{}\n    list := [zero, zero]\n    total := 0\n"
         "    if (list.index_of(zero) ?? 9) == 0 && list.contains(zero) {\n        total += 1\n    }\n    cells := [3]test.object{}\n    if cells[2] == list[1] {\n        total += 10\n    }\n    maybe := ?test.object{}\n    if maybe == none {\n"
         "        maybe = zero\n    }\n    if held := maybe {\n        if held == zero {\n            total += 100\n        }\n    }\n    if find(true) is .ok(held) {\n        if held == zero {\n            total += 1000\n        }\n    }\n    return total\n}\n"},
        {"in a script's struct and a payload", "", "2",
         "event :: enum { nothing, met(who test.object) }\n\nrow :: struct { up bool, who test.object, tail int8 }\n\nmain :: function() int {\n    held := row{}\n    met := event.met(held.who)\n"
         "    total := if \"{held}\".contains(\"test.object(0x0000000000000000)\") then 1 else 0\n    return match met {\n        .met(who) => (if who == test.object{} then total + 1 else total)\n        _ => 0\n    }\n}\n"},
        {"in the host's own struct", "", "2",
         "main :: function() int {\n    link := test.link { .count = 2 }\n    other := link\n    other.way = test.object{}\n    return if other != link && link != test.link{} && link.way == none then link.count else 0\n}\n"},
        {"by value, by reference and returned", "", "3",
         "set :: function(&mutable who test.object) {\n    who = test.object{}\n}\n\nsame :: function(who test.object) test.object {\n    return who\n}\n\nlook :: function(&who test.object) bool {\n    return who == test.object{}\n}\n\n"
         "main :: function() int {\n    who := test.object{}\n    set(&mutable who)\n    back := same(who)\n    return if look(back) && back == who then 3 else 0\n}\n"},
        {"a distinct type of one, with methods and both conversions", "", "7",
         "door :: distinct test.object\n\ndoor.enter :: function() int {\n    return if test.object(this) == test.object{} then 7 else 0\n}\n\nmain :: function() int {\n    front := door(test.object{})\n"
         "    assert(\"{front}\" == \"door(test.object(0x0000000000000000))\", \"{front}\")\n    return front.enter()\n}\n"},
        {"an interface over a distinct one", "", "5",
         "opening :: interface { enter :: function() int }\n\ndoor :: distinct test.object\n\ndoor.enter :: function() int {\n    return if this == door(test.object{}) then 5 else 0\n}\n\nmain :: function() int {\n"
         "    held := opening(door(test.object{}))\n    return held.enter()\n}\n"},
        {"a generic, comparable, hashable, defaulted and printable", "", "1111",
         "one :: function[T: comparable](a T, b T) int {\n    return if a == b then 1 else 0\n}\n\ntwo :: function[T: hashable](a T) int {\n    held := [T: int]{}\n    held[a] = 10\n    return held[a] ?? 0\n}\n\n"
         "three :: function[T: defaulted](a T) T {\n    return T{}\n}\n\nfour :: function[T: printable](a T) string {\n    return \"{a}\"\n}\n\nmain :: function() int {\n    zero := test.object{}\n    total := one(zero, zero) + two(zero)\n"
         "    if three(zero) == zero {\n        total += 100\n    }\n    if four(zero).length() == 31 {\n        total += 1000\n    }\n    return total\n}\n"},
        {"captured, and in a span", "", "4",
         "apply :: function(work function(int) int) int {\n    return work(1)\n}\n\ncount :: function(&all span[test.object], who test.object) int {\n    total := 0\n    for one in all {\n        if one == who {\n            total += 1\n        }\n    }\n"
         "    return total\n}\n\nmain :: function() int {\n    who := test.object{}\n    list := [who, test.object{}, who]\n    return apply(function(value int) int {\n        return if who == test.object{} then value else 0\n    }) + count(list, who)\n}\n"},
        {"compared by a constant's run", "", "1", "same :: function(who test.object) bool {\n    return who == test.object{}\n}\n\nSAME :: same(test.object{})\n\nmain :: function() int {\n    return if SAME then 1 else 0\n}\n"},
        {"an alias of one", "", "1", "thing :: test.object\n\nmain :: function() int {\n    held := thing{}\n    return if held == test.object{} && thing{} == held then 1 else 0\n}\n"},
        {"to a number", "E0310", nullptr, "main :: function() int {\n    return int(uint64(test.object{}))\n}\n"},
        {"from a number", "E0310", nullptr, "main :: function() int {\n    held := test.object(5)\n    return 1\n}\n"},
        {"its bits by bit_cast", "E0310", nullptr, "main :: function() int {\n    held := bit_cast[uint64](test.object{})\n    return 1\n}\n"},
        {"ordered", "E0302", nullptr, "main :: function() int {\n    return if test.object{} < test.object{} then 1 else 0\n}\n"},
        {"added", "E0302", nullptr, "main :: function() int {\n    held := test.object{} + test.object{}\n    return 1\n}\n"},
        {"a literal with a field", "E0604", nullptr, "main :: function() int {\n    held := test.object { .id = 1 }\n    return 1\n}\n"},
        {"as a value", "E0607", nullptr, "main :: function() int {\n    held := test.object\n    return 1\n}\n"},
        {"numeric asked of it", "E1403", nullptr, "twice :: function[T: numeric](a T) T {\n    return a + a\n}\n\nmain :: function() int {\n    held := twice(test.object{})\n    return 1\n}\n"},
        {"its limit", "E0317", nullptr, "main :: function() int {\n    held := test.object.MAXIMUM\n    return 1\n}\n"},
    };
} // namespace

void a_handle_is_copied_compared_and_kept(test::context_t *context)
{
    host_t *host = create_host(context->allocator);
    PYCO_SCRIPT_REQUIRE(context, _offer(host));
    for (const alone_t &alone : ALONE)
    {
        core::string_builder_t text = {.bytes = {.allocator = context->allocator}};
        PYCO_SCRIPT_REQUIRE(context, core::append(&text, core::text("import test\n\n")) && core::append(&text, core::text(alone.text)) && core::append_byte(&text, '\0'));
        const api_file_t file = {"main.pyco", text.bytes.data};
        const api_files_t files = {.files = &file, .count = 1};
        for (uint32_t level = 0; level < 2; level++)
        {
            ended_t ended = _end(context, &files, host, level == 1);
            core::string_view_t said = core::view(&ended.said);
            // A program that runs may be warned; its value is what stands last.
            bool right = _ends(ended, alone.codes) && (alone.said == nullptr || (said.length >= strlen(alone.said) && _is(core::slice(said, said.length - static_cast<uint32_t>(strlen(alone.said)), said.length), alone.said)));
            if (!right)
            {
                printf("%s, level %u: %u, %u:\n%.*s\n", alone.name, level, static_cast<uint32_t>(ended.compiled), static_cast<uint32_t>(ended.status), static_cast<int>(said.length), said.data);
                test::fail_at(context, __FILE__, __LINE__, alone.name);
            }
            core::destroy(&ended.said.bytes);
        }
        core::destroy(&text.bytes);
    }
    // No host finds a function that takes or gives one, whatever it says the type is, until a signature can name it.
    compiler_t *compiler = create_compiler({.allocator = context->allocator});
    program_t *program = compile_printed(compiler, "import test\n\ntake :: function(who test.object) int {\n    return 1\n}\n\ngive :: function() test.object {\n    return test.object{}\n}\n", {.host = host});
    PYCO_SCRIPT_REQUIRE(context, program != nullptr);
    const parameter_t parameter = {.type = value_type_t::uint64, .mode = parameter_mode_t::value};
    const value_type_t whole = value_type_t::int32;
    const value_type_t bits = value_type_t::uint64;
    PYCO_SCRIPT_CHECK(context, find(program, text_of("take"), {.parameters = &parameter, .parameter_count = 1, .results = &whole, .result_count = 1})._of == nullptr);
    PYCO_SCRIPT_CHECK(context, find(program, text_of("give"), {.parameters = nullptr, .parameter_count = 0, .results = &bits, .result_count = 1})._of == nullptr);
    destroy(program);
    destroy(compiler);
    destroy(host);
}

// ---- what a program records of its host (Y3, Q6)
// ---------------------------------------------------------------------

namespace
{
    struct used_t
    {
        const char *name;
        const char *uses; // each declaration's name, the types in the order of their forms, then the constants, rising
        const char *text;
    };

    const used_t USED[] = {
        {"an import alone", "", "import test\n\nmain :: function() int {\n    return 1\n}\n"},
        {"names listed and not used", "", "import test { level, body, object, LIMIT }\n\nmain :: function() int {\n    return 1\n}\n"},
        {"a constant", "test.LIMIT", "import test\n\nmain :: function() int {\n    return test.LIMIT\n}\n"},
        {"a constant folded into a length", "test.LIMIT", "import test { LIMIT }\n\nmain :: function() int {\n    held := [LIMIT / 50]int{}\n    return held.length()\n}\n"},
        {"a constant folded away", "test.LIMIT", "import test\n\nmain :: function() int {\n    return if test.LIMIT > 5 then 1 else 2\n}\n"},
        {"a private constant's own", "test.LIMIT", "import test\n\nHELD :: test.LIMIT\n\nmain :: function() int {\n    return 1\n}\n"},
        {"each kind of constant", "test.LARGEST test.LIMIT test.NAME test.NOTHING test.SPEED test.UP",
         "import test\n\nmain :: function() int {\n    return if test.NAME != test.NOTHING && test.UP.y < test.SPEED && test.LARGEST > uint64(5) then test.LIMIT else 0\n}\n"},
        {"arrays that are constants", "test.CELLS test.SEVENS test.ZEROS", "import test\n\nmain :: function() int {\n    at := 2\n    return test.CELLS[at] + test.SEVENS[at] + test.ZEROS[at]\n}\n"},
        {"an enum's constant", "test.level test.WARNING", "import test\n\nmain :: function() int {\n    return int(uint8(test.WARNING))\n}\n"},
        {"an optional's constant", "test.level test.MAYBE test.NEVER", "import test\n\nmain :: function() int {\n    return if test.MAYBE != test.NEVER then 1 else 0\n}\n"},
        {"a struct's constant, whose types no text names", "test.level test.body test.START", "import test\n\nmain :: function() int {\n    held := test.START\n    return int(held.id)\n}\n"},
        {"a struct that holds a struct", "test.level test.body test.crate test.EMPTY", "import test\n\nmain :: function() int {\n    return test.EMPTY.count\n}\n"},
        {"a struct with a string", "test.tag test.UNTITLED", "import test\n\nmain :: function() int {\n    return test.UNTITLED.name.length()\n}\n"},
        {"a type as a parameter", "test.level", "import test\n\nrank :: function(held test.level) int {\n    return 1\n}\n\nmain :: function() int {\n    return 1\n}\n"},
        {"a type as a result", "test.particle", "import test\n\nmade :: function() ?test.particle {\n    return none\n}\n\nmain :: function() int {\n    return if made() == none then 1 else 0\n}\n"},
        {"a type in a field alone", "test.level", "import test\n\nholder :: struct { held []test.level }\n\nmain :: function() int {\n    return 1\n}\n"},
        {"a type in a map's key and value", "test.level test.particle", "import test\n\nmain :: function() int {\n    held := [test.level: test.particle]{}\n    return held.length()\n}\n"},
        {"a type behind an alias", "test.particle", "import test\n\nplace :: test.particle\n\nmain :: function() int {\n    held := place{}\n    return int(held.position.x)\n}\n"},
        {"a type under a distinct one", "test.level", "import test\n\ngrade :: distinct test.level\n\nmain :: function() int {\n    return 1\n}\n"},
        {"a type given to a generic", "test.particle", "import test\n\nbox[T] :: struct { value T }\n\nmain :: function() int {\n    held := box[test.particle]{}\n    return int(held.value.position.x)\n}\n"},
        {"a case alone", "test.level", "import test\n\nmain :: function() int {\n    return int(uint8(test.level.high))\n}\n"},
        {"a handle", "test.object", "import test\n\nmain :: function() int {\n    return if test.object{} == test.object{} then 1 else 0\n}\n"},
        {"a struct that holds a handle", "test.object test.link", "import test\n\nmain :: function() int {\n    return test.link{}.count\n}\n"},
        {"a type in a constant's run alone", "test.particle", "import test\n\nmade :: function() int {\n    held := test.particle { .position = vec3(2.0) }\n    return int(held.position.x)\n}\n\nHELD :: made()\n\nmain :: function() int {\n    return HELD\n}\n"},
    };
} // namespace

void a_program_records_what_it_uses_of_its_host(test::context_t *context)
{
    host_t *host = create_host(context->allocator);
    PYCO_SCRIPT_REQUIRE(context, _offer(host));
    for (const used_t &used : USED)
    {
        for (uint32_t level = 0; level < 2; level++)
        {
            compiler_t *compiler = create_compiler({.allocator = context->allocator});
            program_t *program = compile_printed(compiler, used.text, {.unoptimized = level == 1, .host = host});
            PYCO_SCRIPT_REQUIRE(context, program != nullptr);
            const bytecode::program_t *block = bytecode::program(&program->verified);
            core::string_builder_t uses = {.bytes = {.allocator = context->allocator}};
            bool kept = true;
            for (uint32_t index = 0; index < bytecode::host_type_count(block); index++)
            {
                const bytecode::text_form_t &form = bytecode::text_form(block, bytecode::host_type(block, index));
                kept = kept && (uses.bytes.count == 0 || core::append_byte(&uses, ' ')) && core::append(&uses, bytecode::text_name(block, form.name_first, form.name_length));
            }
            for (uint32_t index = 0; index < bytecode::host_constant_count(block); index++)
            {
                kept = kept && (uses.bytes.count == 0 || core::append_byte(&uses, ' ')) && core::append(&uses, bytecode::host_constant(block, index).name);
            }
            PYCO_SCRIPT_REQUIRE(context, kept);
            if (!_is(core::view(&uses), used.uses))
            {
                printf("%s, level %u: `%.*s`, not `%s`\n", used.name, level, static_cast<int>(uses.bytes.count), uses.bytes.data, used.uses);
                test::fail_at(context, __FILE__, __LINE__, used.name);
            }
            core::destroy(&uses.bytes);
            destroy(program);
            destroy(compiler);
        }
    }
    destroy(host);
}

// ---- what registration refuses (20 "What the host API refuses", the stage's table)
// -----------------------------------

namespace
{
    // C++ types no `add_*` declares, or that a script can't share.
    struct undeclared_t
    {
        int32_t held;
    };

    struct undeclared_handle_t
    {
        uint64_t id;
    };

    struct holder_t
    {
        undeclared_t inside;
        int32_t *pointer;
        level_t rank;
        float32_t many[4];
        bool flag;
        optional_t<bool> maybe;
        string_t name;
        array_t<int32_t> list;
        map_t<int32_t, bool> table;
        object_t who;
    };

    enum class signed_t : int8_t
    {
        below = -5,
        above = 100,
    };

    enum class boolean_t : bool
    {
        no,
        yes,
    };

    struct alignas(32) wide_t
    {
        float32_t held[8];
    };
} // namespace

static shared_type_t _written(const char *text)
{
    return {.text = text, .form = shared_form_t::written, .length = 0, .identity = nullptr, .element = nullptr, .value = nullptr};
}

// A struct of one field, by the plain form.
static bool _add_one(module_t module, const char *name, uint32_t size, uint32_t alignment, const field_row_t &field)
{
    const type_row_t row = {.name = name, .size = size, .alignment = alignment, .fields = &field, .field_count = 1, .identity = nullptr, .spelling = nullptr};
    return add_type(module, &row);
}

static bool _add_sized(module_t module, uint32_t size, uint32_t alignment)
{
    const type_row_t row = {.name = "sized", .size = size, .alignment = alignment, .fields = nullptr, .field_count = 0, .identity = nullptr, .spelling = nullptr};
    return add_type(module, &row);
}

static bool _add_raw(module_t module, const char *name, const char *type, const void *value, uint64_t size)
{
    const constant_row_t row = {.name = name, .type = _written(type), .value = value, .size = size};
    return add_constant(module, &row);
}

static bool _add_cases(module_t module, value_type_t integer, const case_row_t *cases, uint32_t count)
{
    const enum_row_t row = {.name = "kind", .integer = integer, .cases = cases, .case_count = count, .identity = nullptr, .spelling = nullptr};
    return add_enum(module, &row);
}

// The host being offered what it must refuse, and how much of its refusals was read already.
struct refusing_t
{
    test::context_t *context;
    host_t *host;
    uint32_t read;
};

// Whether an `add_*` that answered `taken` refused, in one line that is `expected`, whole.
static void _refuses(refusing_t *refusing, bool taken, const char *expected, int32_t line)
{
    core::string_view_t errors = api::view(host_errors(refusing->host));
    core::string_view_t said = core::slice(errors, refusing->read, errors.length);
    uint32_t length = core::text(expected).length;
    if (taken || is_valid(refusing->host) || said.length != length + 1 || !core::equal(core::slice(said, 0, length), core::text(expected)) || said.data[length] != '\n')
    {
        printf("%s: `%.*s`, not `%s`\n", taken ? "taken" : "refused", static_cast<int>(said.length), said.data, expected);
        test::fail_at(refusing->context, __FILE__, line, expected);
    }
    refusing->read = errors.length;
}
#define REFUSES(taken, expected) _refuses(&refusing, (taken), (expected), __LINE__)

void a_host_refuses_what_the_specification_does(test::context_t *context)
{
    host_t *host = create_host(context->allocator);
    PYCO_SCRIPT_REQUIRE(context, host != nullptr && is_valid(host) && host_errors(host).length == 0);
    module_t scene = add_module(host, "scene");
    module_t queries = add_module(host, "physics.queries");
    PYCO_SCRIPT_REQUIRE(context, add_enum<level_t>(scene, "level", {{"low", level_t::low}, {"high", level_t::high}}) && add_handle<object_t>(scene, "object") && add_constant(scene, "LIMIT", 100) && is_valid(host));
    refusing_t refusing = {.context = context, .host = host, .read = 0};

    // Modules' paths, a refused one's declarations then refused without another word.
    REFUSES(add_module(host, nullptr)._host != nullptr, "a module with no name: a script imports a module by its path");
    REFUSES(add_module(host, "")._host != nullptr, ": a name is ASCII letters, digits and `_`, and begins with no digit");
    REFUSES(add_module(host, "scene.")._host != nullptr, "scene.: a name is ASCII letters, digits and `_`, and begins with no digit");
    REFUSES(add_module(host, "scene/node")._host != nullptr, "scene/node: a name is ASCII letters, digits and `_`, and begins with no digit");
    REFUSES(add_module(host, "scene\nnode\x7F")._host != nullptr, "scene\\x0Anode\\x7F: a name is ASCII letters, digits and `_`, and begins with no digit");
    REFUSES(add_module(host, "Scene")._host != nullptr, "Scene: its name is in lower case, as `max_speed`");
    REFUSES(add_module(host, "scene.while")._host != nullptr, "scene.while: a word of the language names nothing");
    REFUSES(add_module(host, "scene")._host != nullptr, "scene: it is registered already");
    REFUSES(add_module(host, "math")._host != nullptr, "math: it is one of the language's own modules");
    module_t refused = add_module(host, "strings");
    REFUSES(refused._host != nullptr, "strings: it is one of the language's own modules");
    PYCO_SCRIPT_CHECK(context, !add_constant(refused, "LIMIT", 1) && !add_handle<object_t>(refused, "object") && host_errors(host).length == refusing.read);
    PYCO_SCRIPT_CHECK(context, add_module(nullptr, "scene")._host == nullptr && !add_constant({}, "LIMIT", 1));

    // Names.
    REFUSES(add_constant(scene, nullptr, 1), "scene: a constant with no name: a declaration needs one");
    REFUSES(add_constant(scene, "4", 1), "scene.4: a name is ASCII letters, digits and `_`, and begins with no digit");
    REFUSES(add_constant(scene, "_", 1), "scene._: a name is ASCII letters, digits and `_`, and begins with no digit");
    REFUSES(add_constant(scene, "H\xC3\x96HE", 1), "scene.H\xC3\x96HE: a name is ASCII letters, digits and `_`, and begins with no digit");
    REFUSES(add_constant(scene, "A\xFF", 1), "scene.A\\xFF: a name is ASCII letters, digits and `_`, and begins with no digit");
    REFUSES(add_constant(scene, "limit", 1), "scene.limit: a constant's name is in upper case, as `MAX_SPEED`");
    REFUSES(add_constant(scene, "MAX__SPEED", 1), "scene.MAX__SPEED: `__` is kept for names the compiler makes");
    REFUSES(add_handle<undeclared_handle_t>(scene, "Node"), "scene.Node: its name is in lower case, as `max_speed`");
    REFUSES(add_handle<undeclared_handle_t>(scene, "match"), "scene.match: a word of the language names nothing");
    REFUSES(add_handle<undeclared_handle_t>(scene, "vec3"), "scene.vec3: every script has a name like it already, of the language's own");
    REFUSES(add_constant(scene, "LIMIT", 1), "scene.LIMIT: it is declared already");
    REFUSES(add_handle<undeclared_handle_t>(scene, "level"), "scene.level: it is declared already");
    PYCO_SCRIPT_CHECK(context, add_constant(queries, "LIMIT", 1)); // another module's own
    // One past the most a reason shows of a name, cut at a character.
    char name[102] = {};
    memset(name, 'A', 101);
    name[95] = '\xC3';
    name[96] = '\x96';
    REFUSES(add_constant(scene, name, 1), "scene.AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA...: a name is ASCII letters, digits and `_`, and begins with no digit");

    // A value type's size, alignment and fields.
    REFUSES(add_type(scene, static_cast<const type_row_t *>(nullptr)), "scene: a type with no name: its row is null");
    REFUSES(_add_sized(scene, 0, 4), "scene.sized: its size is 0");
    REFUSES(_add_sized(scene, 4, 0), "scene.sized: its alignment is no power of two");
    REFUSES(_add_sized(scene, 12, 12), "scene.sized: its alignment is no power of two");
    REFUSES(_add_sized(scene, 32, 32), "scene.sized: it is aligned past 16");
    REFUSES(_add_sized(scene, 6, 4), "scene.sized: its size is no multiple of its alignment");
    REFUSES(_add_sized(scene, 0x80000000u, 4), "scene.sized: it takes 2^31 bytes or more");
    const type_row_t no_rows = {.name = "sized", .size = 4, .alignment = 4, .fields = nullptr, .field_count = 1, .identity = nullptr, .spelling = nullptr};
    REFUSES(add_type(scene, &no_rows), "scene.sized: its fields are null");
    REFUSES(add_type(scene, "wide", {field("held", &wide_t::held)}), "scene.wide: it is aligned past 16");
    REFUSES(_add_one(scene, "one", 8, 4, {.name = "at", .type = _written("int"), .offset = 2, .size = 0}), "scene.one: the field `at`: it stands at 2, and `int` stands at a multiple of 4");
    REFUSES(_add_one(scene, "one", 8, 4, {.name = "at", .type = _written("int"), .offset = 8, .size = 0}), "scene.one: the field `at`: it ends at 12, past the type's 8 bytes");
    REFUSES(_add_one(scene, "one", 8, 4, {.name = "at", .type = _written("int"), .offset = 0xFFFFFFFCu, .size = 0}), "scene.one: the field `at`: it ends at 4294967296, past the type's 8 bytes");
    REFUSES(_add_one(scene, "one", 8, 4, {.name = "at", .type = _written("int64"), .offset = 0, .size = 0}), "scene.one: the field `at`: `int64` is aligned to 8, and the type to 4");
    REFUSES(_add_one(scene, "one", 8, 4, {.name = "at", .type = _written("int"), .offset = 0, .size = 8}), "scene.one: the field `at`: it takes 8 bytes, and `int` takes 4");
    REFUSES(_add_one(scene, "one", 8, 4, {.name = nullptr, .type = _written("int"), .offset = 0, .size = 0}), "scene.one: the field `0`: it has no name");
    REFUSES(_add_one(scene, "one", 8, 4, {.name = "At", .type = _written("int"), .offset = 0, .size = 0}), "scene.one: the field `At`: its name is in lower case, as `max_speed`");
    const field_row_t twice[] = {{.name = "at", .type = _written("int"), .offset = 0, .size = 0}, {.name = "at", .type = _written("int"), .offset = 4, .size = 0}};
    const type_row_t twice_row = {.name = "one", .size = 8, .alignment = 4, .fields = twice, .field_count = 2, .identity = nullptr, .spelling = nullptr};
    REFUSES(add_type(scene, &twice_row), "scene.one: the field `at`: two fields have its name");
    const field_row_t over[] = {{.name = "second", .type = _written("int16"), .offset = 6, .size = 0}, {.name = "first", .type = _written("vec2"), .offset = 0, .size = 0}};
    const type_row_t over_row = {.name = "one", .size = 8, .alignment = 4, .fields = over, .field_count = 2, .identity = nullptr, .spelling = nullptr};
    REFUSES(add_type(scene, &over_row), "scene.one: the fields `first` and `second` both hold byte 6");

    // Its fields' types, by C++'s and by their text.
    REFUSES(add_type(scene, "holder", {field("inside", &holder_t::inside)}), "scene.holder: the field `inside`: `(anonymous namespace)::undeclared_t` was never declared: add it to a module first");
    REFUSES(add_type(scene, "holder", {field("pointer", &holder_t::pointer)}), "scene.holder: the field `pointer`: `int *` was never declared: add it to a module first");
    REFUSES(_add_one(scene, "one", 8, 8, {.name = "at", .type = _written("scene.node"), .offset = 0, .size = 0}), "scene.one: the field `at`: `scene.node` is no type of this host: declare it before what uses it");
    REFUSES(_add_one(scene, "one", 8, 8, {.name = "at", .type = _written("level"), .offset = 0, .size = 0}), "scene.one: the field `at`: `level` is no type: one of the host's own is written with its module's path, as `scene.level`");
    REFUSES(_add_one(scene, "one", 8, 8, {.name = "at", .type = _written("scene.LIMIT"), .offset = 0, .size = 0}), "scene.one: the field `at`: `scene.LIMIT` is no type of this host: declare it before what uses it");
    REFUSES(_add_one(scene, "one", 8, 8, {.name = "at", .type = _written("function(int) int"), .offset = 0, .size = 0}),
            "scene.one: the field `at`: `function(int) int` is no type a host shares: those are numbers, `bool`, `string`, vectors, the host's own types, and `?T`, `[N]T`, `[]T` and `[K: V]` of them");
    REFUSES(_add_one(scene, "one", 8, 8, {.name = "at", .type = _written("int or string"), .offset = 0, .size = 0}),
            "scene.one: the field `at`: `int or string` is no type a host shares: those are numbers, `bool`, `string`, vectors, the host's own types, and `?T`, `[N]T`, `[]T` and `[K: V]` of them");
    REFUSES(_add_one(scene, "one", 8, 8, {.name = "at", .type = _written("[float: int]"), .offset = 0, .size = 0}), "scene.one: the field `at`: a map's key can't be of type `float`: only `bool`, integers, `string`, integer vectors, enums, handles and structs of these are");
    REFUSES(_add_one(scene, "one", 8, 8, {.name = "at", .type = _written("[size]int"), .offset = 0, .size = 0}), "scene.one: the field `at`: `[size]int` has no length a host's array has: a number below 2^31");
    REFUSES(_add_one(scene, "one", 8, 8, {.name = "at", .type = _written("[]"), .offset = 0, .size = 0}), "scene.one: the field `at`: `[]` is no type: it ends before its type does");
    REFUSES(_add_one(scene, "one", 8, 8, {.name = "at", .type = _written("[]int]"), .offset = 0, .size = 0}), "scene.one: the field `at`: `[]int]` is more than one type");
    REFUSES(_add_one(scene, "one", 8, 8, {.name = "at", .type = _written(""), .offset = 0, .size = 0}), "scene.one: the field `at`: `` is no type: it ends before its type does");
    REFUSES(_add_one(scene, "one", 8, 8, {.name = "at", .type = _written("[int: "), .offset = 0, .size = 0}), "scene.one: the field `at`: `[int: ` is no type: it ends before its type does");
    REFUSES(_add_one(scene, "one", 8, 8, {.name = "at", .type = _written("[1, 2]int"), .offset = 0, .size = 0}), "scene.one: the field `at`: `[1, 2]int` has no length a host's array has: a number below 2^31");
    REFUSES(_add_one(scene, "one", 8, 8, {.name = "at", .type = _written("[2147483648]int"), .offset = 0, .size = 0}), "scene.one: the field `at`: `[2147483648]int` has no length a host's array has: a number below 2^31");
    REFUSES(_add_one(scene, "one", 8, 8, {.name = "at", .type = _written("[536870912]int"), .offset = 0, .size = 0}), "scene.one: the field `at`: `[536870912]int` takes 2^31 bytes or more");
    REFUSES(_add_one(scene, "one", 8, 8, {.name = "at", .type = _written("span[int]"), .offset = 0, .size = 0}), "scene.one: the field `at`: `span[int]` is no type a host shares: those are numbers, `bool`, `string`, vectors, the host's own types, and `?T`, `[N]T`, `[]T` and `[K: V]` of them");
    REFUSES(_add_one(scene, "one", 8, 8, {.name = "at", .type = _written("(int)"), .offset = 0, .size = 0}), "scene.one: the field `at`: `(int)` is no type a host shares: those are numbers, `bool`, `string`, vectors, the host's own types, and `?T`, `[N]T`, `[]T` and `[K: V]` of them");
    REFUSES(_add_one(scene, "one", 8, 8, {.name = "at", .type = _written("int\xFF"), .offset = 0, .size = 0}), "scene.one: the field `at`: its type's text is not UTF-8");
    REFUSES(_add_one(scene, "one", 8, 8, {.name = "at", .type = _written("int, other int"), .offset = 0, .size = 0}), "scene.one: the field `at`: `int, other int` is more than one type");
    REFUSES(_add_one(scene, "one", 8, 8, {.name = "at", .type = _written(nullptr), .offset = 0, .size = 0}), "scene.one: the field `at`: its type has no text");
    REFUSES(_add_one(scene, "one", 8, 8, {.name = "at", .type = _written("int\nint"), .offset = 0, .size = 0}), "scene.one: the field `at`: `int\\x0Aint` is more than one type");
    REFUSES(_add_one(scene, "one", 8, 8, {.name = "at", .type = _written("scene.node\r\n$"), .offset = 0, .size = 0}), "scene.one: the field `at`: `scene.node\\x0D\\x0A$` is no type: `$` starts no token");
    // A long text's reason is no longer for it.
    char long_text[4097] = {};
    memset(long_text, '[', 4096);
    REFUSES(_add_one(scene, "one", 8, 8, {.name = "at", .type = _written(long_text), .offset = 0, .size = 0}),
            "scene.one: the field `at`: `[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[...` has no length a host's array has: a number below 2^31");
    char deep[70] = {};
    memset(deep, '?', 65);
    memcpy(deep + 65, "int", 3);
    REFUSES(_add_one(scene, "one", 1024, 4, {.name = "at", .type = _written(deep), .offset = 0, .size = 0}), "scene.one: the field `at`: `?????????????????????????????????????????????????????????????????int` nests past 64 deep");
    REFUSES(_add_one(scene, "one", 8, 8, {.name = "at", .type = _written("int $"), .offset = 0, .size = 0}), "scene.one: the field `at`: `int $` is no type: `$` starts no token");
    const shared_type_t whole = _written("int");
    const shared_type_t no_element = {.text = nullptr, .form = shared_form_t::optional, .length = 0, .identity = nullptr, .element = nullptr, .value = nullptr};
    const shared_type_t no_value = {.text = nullptr, .form = shared_form_t::map, .length = 0, .identity = nullptr, .element = &whole, .value = nullptr};
    const shared_type_t no_form = {.text = nullptr, .form = static_cast<shared_form_t>(9), .length = 0, .identity = nullptr, .element = nullptr, .value = nullptr};
    REFUSES(_add_one(scene, "one", 8, 8, {.name = "at", .type = no_element, .offset = 0, .size = 0}), "scene.one: the field `at`: a part of its type is null");
    REFUSES(_add_one(scene, "one", 8, 8, {.name = "at", .type = no_value, .offset = 0, .size = 0}), "scene.one: the field `at`: a part of its type is null");
    REFUSES(_add_one(scene, "one", 8, 8, {.name = "at", .type = no_form, .offset = 0, .size = 0}), "scene.one: the field `at`: its type's form is 9, past the last, 8");
    const shared_type_t no_function = {.text = nullptr, .form = shared_form_t::function, .length = 0, .identity = nullptr, .element = nullptr, .value = nullptr};
    REFUSES(_add_one(scene, "one", 16, 8, {.name = "at", .type = no_function, .offset = 0, .size = 0}), "scene.one: the field `at`: a part of its type is null");
    REFUSES(_add_one(scene, "one", 16, 8, {.name = "at", .type = _written("function(int) int"), .offset = 0, .size = 0}), "scene.one: the field `at`: `function(int) int` is no type a host shares: those are numbers, `bool`, `string`, vectors, the host's own types, and `?T`, `[N]T`, `[]T` and `[K: V]` of them");
    shared_type_t nested[66];
    nested[0] = whole;
    for (uint32_t level = 1; level < 66; level++)
    {
        nested[level] = {.text = nullptr, .form = shared_form_t::optional, .length = 0, .identity = nullptr, .element = &nested[level - 1], .value = nullptr};
    }
    REFUSES(_add_one(scene, "one", 1024, 4, {.name = "at", .type = nested[65], .offset = 0, .size = 0}), "scene.one: the field `at`: its type nests past 64 deep");
    // One spelling at two addresses, as two libraries' copies of a type are: a reason for each of the two causes.
    const int32_t first_copy = 0;
    const int32_t second_copy = 0;
    const field_row_t int_field = {.name = "at", .type = whole, .offset = 0, .size = 4};
    const type_row_t copied = {.name = "copied", .size = 4, .alignment = 4, .fields = &int_field, .field_count = 1, .identity = &first_copy, .spelling = "copied_t"};
    PYCO_SCRIPT_CHECK(context, add_type(scene, &copied));
    REFUSES(_add_one(scene, "one", 4, 4, {.name = "at", .type = {.text = "copied_t", .form = shared_form_t::declared, .length = 0, .identity = &second_copy, .element = nullptr, .value = nullptr}, .offset = 0, .size = 0}),
            "scene.one: the field `at`: `copied_t` here isn't the one declared as `scene.copied`: it is another library's copy of that type, or another file's own type of the same name. For the first, declare it and use it in one library, or export the type; for the "
            "second, give one of them another name");
    REFUSES(add_enum<level_t>(scene, "rank", {{"low", level_t::low}}), "scene.rank: its type is declared as `scene.level` already: give this one a type of its own");

    // Enums.
    const case_row_t cases[] = {{.name = "low", .value = 1}, {.name = "high", .value = 2}, {.name = "low", .value = 3}, {.name = "top", .value = 2}, {.name = "far", .value = 256}, {.name = nullptr, .value = 9}};
    const case_row_t same_value[] = {cases[1], cases[3]};
    REFUSES(add_enum(scene, static_cast<const enum_row_t *>(nullptr)), "scene: an enum with no name: its row is null");
    REFUSES(_add_cases(scene, value_type_t::uint8, cases, 0), "scene.kind: it has no case");
    REFUSES(_add_cases(scene, value_type_t::uint8, nullptr, 2), "scene.kind: its cases are null");
    REFUSES(_add_cases(scene, value_type_t::float32, cases, 2), "scene.kind: its integer is one of int8 to uint64");
    REFUSES(_add_cases(scene, value_type_t::none, cases, 2), "scene.kind: its integer is one of int8 to uint64");
    REFUSES(_add_cases(scene, static_cast<value_type_t>(12), cases, 2), "scene.kind: its integer is one of int8 to uint64");
    REFUSES(_add_cases(scene, value_type_t::uint8, cases, 3), "scene.kind: the case `low`: two cases have its name");
    REFUSES(_add_cases(scene, value_type_t::uint8, same_value, 2), "scene.kind: the case `top`: its value is `high`'s too");
    REFUSES(_add_cases(scene, value_type_t::uint8, cases + 4, 1), "scene.kind: the case `far`: its value is past what the enum's integer holds");
    REFUSES(_add_cases(scene, value_type_t::uint8, cases + 5, 1), "scene.kind: the case `0`: it has no name");
    REFUSES(add_enum<boolean_t>(scene, "kind", {{"no", boolean_t::no}, {"yes", boolean_t::yes}}), "scene.kind: its integer is one of int8 to uint64");
    PYCO_SCRIPT_CHECK(context, add_enum<signed_t>(scene, "signed_kind", {{"below", signed_t::below}, {"above", signed_t::above}}));

    // Constants.
    const int32_t five = 5;
    const uint8_t two = 2;
    const uint8_t bytes[] = {0x61, 0xFF};
    REFUSES(add_constant(scene, static_cast<const constant_row_t *>(nullptr)), "scene: a constant with no name: its row is null");
    REFUSES(add_constant(scene, "FRONT", object_t{5}), "scene.FRONT: no constant holds a handle, which names something only while the host has it");
    REFUSES(add_constant(scene, "FRONT", optional_t<object_t>{}), "scene.FRONT: no constant holds a handle, which names something only while the host has it");
    REFUSES(_add_raw(scene, "FLAG", "bool", &two, 1), "scene.FLAG: it holds a `bool` that is neither 0 nor 1");
    REFUSES(_add_raw(scene, "RANK", "scene.level", &two, 1), "scene.RANK: it holds a value no case has in `scene.level`");
    REFUSES(_add_raw(scene, "MAYBE", "?scene.level", "\x02\x01", 2), "scene.MAYBE: it holds a value no case has in `scene.level`");
    REFUSES(_add_raw(scene, "MAYBE", "?bool", "\x01\x02", 2), "scene.MAYBE: it holds an optional whose `present` is neither 0 nor 1");
    REFUSES(_add_raw(scene, "TITLE", "string", bytes, 2), "scene.TITLE: its text is not UTF-8: `a\\xFF`");
    REFUSES(_add_raw(scene, "COUNT", "int", &five, 8), "scene.COUNT: its value takes 8 bytes, and `int` takes 4");
    REFUSES(_add_raw(scene, "COUNT", "int", nullptr, 4), "scene.COUNT: it has no value");
    REFUSES(add_constant(scene, "TITLE", static_cast<const char *>(nullptr)), "scene.TITLE: it has no value");
    REFUSES(add_constant(scene, "TITLE", undeclared_t{5}), "scene.TITLE: `(anonymous namespace)::undeclared_t` was never declared: add it to a module first");
    REFUSES(add_constant(scene, "LIST", array_t<int32_t>{._block = &refusing}), "scene.LIST: it holds a block that a run made, and a constant's string, array or map inside a struct is empty");

    // What was refused declared nothing, and what was right is there: the last of each can be given its name now.
    PYCO_SCRIPT_CHECK(context, add_type(scene, "holder", {field("flag", &holder_t::flag), field("rank", &holder_t::rank), field("many", &holder_t::many), field("maybe", &holder_t::maybe), field("name", &holder_t::name), field("list", &holder_t::list),
                                                          field("table", &holder_t::table), field("who", &holder_t::who)}));
    PYCO_SCRIPT_CHECK(context, _add_cases(scene, value_type_t::uint8, cases, 2) && _add_sized(scene, 16, 16) && add_constant(scene, "FLAG", true) && add_constant(scene, "COUNT", 5));
    PYCO_SCRIPT_CHECK(context, !is_valid(host) && host_errors(host).length == refusing.read);
    destroy(host);
    // No host is no valid one, and says so (P2).
    PYCO_SCRIPT_CHECK(context, !is_valid(nullptr) && same_text(host_errors(nullptr), "there is no host: its allocator refused it, or it was never created\n"));
    destroy(static_cast<host_t *>(nullptr));
}

// ---- a host and its compiles
// -----------------------------------------------------------------------------------------

static compiled_t _compiled(compiler_t *compiler, const char *text, host_t *host, program_t **program)
{
    return compile_text(compiler, text_of(text), {.host = host}, program);
}

void a_host_is_closed_by_its_first_compile(test::context_t *context)
{
    // Q2, P1 and P2: what is added after a compile is refused and makes the host one no compile takes; a program needs
    // its host no more once it is compiled.
    const char *const TEXT = "import test\n\nmain :: function() int {\n    held := test.START\n    return int(held.id) + test.LIMIT + test.NAME.length()\n}\n";
    host_t *host = create_host(context->allocator);
    PYCO_SCRIPT_REQUIRE(context, _offer(host));
    compiler_t *compiler = create_compiler({.allocator = context->allocator});
    program_t *program = nullptr;
    program_t *none = nullptr;
    PYCO_SCRIPT_REQUIRE(context, _compiled(compiler, TEXT, host, &program) == compiled_t::compiled);
    refusing_t refusing = {.context = context, .host = host, .read = 0};
    module_t test = {._host = host, ._index = 1};
    REFUSES(add_constant(test, "LATE", 1), "test.LATE: it was added after a program was compiled with this host");
    REFUSES(add_module(host, "late")._host != nullptr, "late: it was added after a program was compiled with this host");
    PYCO_SCRIPT_CHECK(context, _compiled(compiler, TEXT, host, &none) == compiled_t::bad_host && none == nullptr && diagnostic_count(compiler) == 0 && diagnostics_text(compiler).length == 0 && fault(compiler).length == 0);
    // One whose declarations were refused before any compile is no better; and with none, its module isn't there.
    host_t *wrong = create_host(context->allocator);
    add_module(wrong, "math");
    PYCO_SCRIPT_CHECK(context, _compiled(compiler, "main :: function() int {\n    return 1\n}\n", wrong, &none) == compiled_t::bad_host && none == nullptr);
    destroy(wrong);
    PYCO_SCRIPT_CHECK(context, _compiled(compiler, TEXT, nullptr, &none) == compiled_t::failed && diagnostic_count(compiler) > 0 && same_text(diagnostic(compiler, 0).code, "E1702"));
    destroy(host);
    destroy(compiler);
    const value_type_t result = value_type_t::int32;
    function_t function = find(program, text_of("main"), {.parameters = nullptr, .parameter_count = 0, .results = &result, .result_count = 1});
    context_t *running = create_context({.allocator = context->allocator});
    value_t value = {};
    PYCO_SCRIPT_CHECK(context, call(running, function, nullptr, 0, &value, 1) == call_status_t::returned && value.as.int32 == 111);
    destroy(running);
    destroy(program);
}

void a_hosts_modules_name_each_others_types(test::context_t *context)
{
    // `scene` alone is imported, and `physics`, whose types its own are made of, is met through it: its types are named
    // with their own module's path, and importing it is still what lets a script write one.
    host_t *host = create_host(context->allocator);
    PYCO_SCRIPT_CHECK(context, calls_main(host));
    module_t physics = add_module(host, "physics.shapes");
    module_t unmet = add_module(host, "sound");
    module_t scene = add_module(host, "scene");
    add_enum<level_t>(physics, "layer", {{"low", level_t::low}, {"high", level_t::high}});
    add_type(physics, "place", {field("position", &particle_t::position)});
    const field_row_t fields[] = {{.name = "shape", .type = _written("physics.shapes.place"), .offset = 0, .size = 0}, {.name = "layers", .type = _written("[2]physics.shapes.layer"), .offset = 24, .size = 0},
                                  {.name = "maybe", .type = _written("??physics.shapes.layer"), .offset = 26, .size = 3}, {.name = "table", .type = _written("[physics.shapes.layer: []physics.shapes.place]"), .offset = 32, .size = 8}};
    const type_row_t node = {.name = "node", .size = 40, .alignment = 8, .fields = fields, .field_count = 4, .identity = nullptr, .spelling = nullptr};
    add_type(scene, &node);
    add_constant(scene, "LAYER", level_t::high);
    add_constant(unmet, "VOLUME", 1.0f);
    PYCO_SCRIPT_REQUIRE(context, is_valid(host));
    const char *const RUNS = "import scene\n\nmain :: function() int {\n    held := scene.node{}\n    held.shape.position.x = 3.0\n    held.layers[1] = scene.LAYER\n    assert(held != scene.node{}, \"\")\n"
                             "    assert(\"{held}\" == \"scene.node {{ .shape = physics.shapes.place {{ .position = vec3(3.0, 0.0, 0.0) }}, .layers = [physics.shapes.layer.low, physics.shapes.layer.high], .maybe = none, .table = [physics.shapes.layer: []physics.shapes.place]{{}} }}\", \"{held}\")\n    return int(held.shape.position.x)\n}\n";
    const api_file_t file = {"main.pyco", RUNS};
    const api_files_t files = {.files = &file, .count = 1};
    ended_t ended = _end(context, &files, host, false);
    if (!_is(core::view(&ended.said), "3"))
    {
        printf("%.*s\n", static_cast<int>(ended.said.bytes.count), ended.said.bytes.data);
        PYCO_SCRIPT_CHECK(context, false);
    }
    core::destroy(&ended.said.bytes);
    // A script's module of a host's path is an error at its import, whichever file has it (E1712); one of a path the
    // host's only begins is not.
    const api_file_t clash[] = {{"main.pyco", "import scene\n\nmain :: function() int {\n    return 1\n}\n"}, {"scene.pyco", "export HELD :: 1\n"}};
    const api_file_t beside[] = {{"main.pyco", "import physics\n\nmain :: function() int {\n    return physics.HELD\n}\n"}, {"physics.pyco", "export HELD :: 4\n"}};
    const api_files_t clashing = {.files = clash, .count = 2};
    const api_files_t standing = {.files = beside, .count = 2};
    ended = _end(context, &clashing, host, false);
    PYCO_SCRIPT_CHECK(context, _ends(ended, "E1712"));
    core::destroy(&ended.said.bytes);
    ended = _end(context, &standing, host, false);
    PYCO_SCRIPT_CHECK(context, _is(core::view(&ended.said), "4"));
    core::destroy(&ended.said.bytes);
    destroy(host);
    // Each way a type is made of another alone, since a second field brought the module in all the same (NED1 of
    // 007-01-6's rows): the module met through that one field, its type written out by the script's text.
    const struct
    {
        const char *type;
        uint32_t size;
        uint32_t alignment;
    } alone[] = {{"physics.shapes.place", 12, 4}, {"physics.shapes.layer", 1, 1},   {"physics.shapes.thing", 8, 8},     {"?physics.shapes.place", 16, 4},
                 {"[2]physics.shapes.layer", 2, 1}, {"[]physics.shapes.place", 8, 8}, {"[physics.shapes.layer: int]", 8, 8}, {"[int: physics.shapes.place]", 8, 8}};
    for (uint32_t index = 0; index < PYCO_SCRIPT_COUNT_OF(alone); index++)
    {
        host_t *lone = create_host(context->allocator);
        PYCO_SCRIPT_CHECK(context, calls_main(lone));
        module_t shapes = add_module(lone, "physics.shapes");
        module_t scene_alone = add_module(lone, "scene");
        const field_row_t place_field = {.name = "position", .type = _written("vec3"), .offset = 0, .size = 0};
        const type_row_t place = {.name = "place", .size = 12, .alignment = 4, .fields = &place_field, .field_count = 1, .identity = nullptr, .spelling = nullptr};
        add_type(shapes, &place);
        add_enum<level_t>(shapes, "layer", {{"low", level_t::low}, {"high", level_t::high}});
        add_handle<object_t>(shapes, "thing");
        const field_row_t only = {.name = "held", .type = _written(alone[index].type), .offset = 0, .size = 0};
        const type_row_t holder = {.name = "holder", .size = alone[index].size, .alignment = alone[index].alignment, .fields = &only, .field_count = 1, .identity = nullptr, .spelling = nullptr};
        add_type(scene_alone, &holder);
        const char *const HOLDS = "import scene\n\nmain :: function() int {\n    held := scene.holder{}\n    return \"{held}\".length()\n}\n";
        const api_file_t lone_file = {"main.pyco", HOLDS};
        const api_files_t lone_files = {.files = &lone_file, .count = 1};
        ended_t held = _end(context, &lone_files, lone, false);
        bool ran = is_valid(lone) && held.said.bytes.count > 0 && held.said.bytes.data[0] >= '1' && held.said.bytes.data[0] <= '9';
        if (!ran)
        {
            printf("%s alone: %.*s\n", alone[index].type, static_cast<int>(held.said.bytes.count), held.said.bytes.data);
        }
        PYCO_SCRIPT_CHECK(context, ran);
        core::destroy(&held.said.bytes);
        destroy(lone);
    }
}

void a_note_writes_a_hosts_declaration_out(test::context_t *context)
{
    // H3: where a script's declaration would be labelled, a host's, which stands in no file, is written in a note.
    struct noted_t
    {
        const char *text;
        const char *note;
    };
    const noted_t NOTED[] = {
        {"import test\n\nrank :: function(held test.level) int {\n    return match held {\n        .low(value) => 1\n        _ => 2\n    }\n}\n\nmain :: function() int {\n    return rank(test.level.low)\n}\n", "`test.level` is the host's: `enum uint8 { low, high }`"},
        {"import test\n\nmain :: function() int {\n    held := test.level.high(1)\n    return 1\n}\n", "`test.level` is the host's: `enum uint8 { low, high }`"},
        {"import test\n\npose :: distinct test.particle\n\npose.position :: function() int {\n    return 1\n}\n\nmain :: function() int {\n    return 1\n}\n", "`test.particle` is the host's: `struct { position vec3, velocity vec3 }`"},
    };
    host_t *host = create_host(context->allocator);
    PYCO_SCRIPT_REQUIRE(context, _offer(host));
    compiler_t *compiler = create_compiler({.allocator = context->allocator});
    for (const noted_t &noted : NOTED)
    {
        program_t *program = nullptr;
        uint32_t at = 0;
        bool failed = _compiled(compiler, noted.text, host, &program) == compiled_t::failed;
        text_t shown = diagnostics_text(compiler);
        if (!failed || !core::find(api::view(shown), core::text(noted.note), &at))
        {
            printf("no note `%s` in:\n%.*s\n", noted.note, static_cast<int>(shown.length), shown.data);
            test::fail_at(context, __FILE__, __LINE__, noted.note);
        }
    }
    destroy(compiler);
    destroy(host);
}

// ---- refusals of the allocator, and threads -------------------------------------------------------------------------

void a_refusal_while_a_host_is_offered_ends_clean(test::context_t *context)
{
    // Each allocation of the registration, then of a compile with the host, refused in turn: the host invalid with a
    // reason that needs no memory, or the compile refused; nothing kept, and nothing given back that was not taken.
    const char *const TEXT = "import test\nimport test { body, level }\n\nHELD :: test.START\n\nmain :: function() int {\n    held := [level.high: body{}]\n    return held.length() + int(HELD.id) + test.CELLS[2]\n}\n";
    uint32_t invalid = 0;
    uint32_t refused = 0;
    bool whole = false;
    for (uint64_t at = 1; at < 100000 && !whole; at++)
    {
        core::tracking_allocator_t tracking = {.parent = context->allocator, .fail_at = at};
        const allocator_t *allocator = core::allocator_of(&tracking);
        host_t *host = create_host(allocator);
        bool offered = _offer(host);
        bool said = host == nullptr || offered || host_errors(host).length > 0;
        compiler_t *compiler = offered ? create_compiler({.allocator = allocator}) : nullptr;
        program_t *program = nullptr;
        compiled_t compiled = compiler != nullptr ? _compiled(compiler, TEXT, host, &program) : compiled_t::refused;
        whole = tracking.fail_at > core::allocation_count(&tracking);
        invalid += offered ? 0 : 1;
        refused += offered && compiled == compiled_t::refused ? 1 : 0;
        bool right = said && (whole ? compiled == compiled_t::compiled : compiled == compiled_t::refused && program == nullptr);
        destroy(program);
        destroy(compiler);
        destroy(host);
        right = right && core::live_count(&tracking) == 0 && core::error_count(&tracking) == 0;
        core::destroy(&tracking);
        if (!right)
        {
            printf("allocation %llu refused: offered %u, compiled %u\n", static_cast<unsigned long long>(at), offered ? 1u : 0u, static_cast<uint32_t>(compiled));
            test::fail_at(context, __FILE__, __LINE__, "a refusal");
            break;
        }
    }
    PYCO_SCRIPT_CHECK(context, whole && invalid > 50 && refused > 50);
}

namespace
{
    struct compiling_t
    {
        host_t *host;
        uint32_t wrong;
    };
} // namespace

// Compiles and runs one program with a host another thread compiles with too, each thread its own compiler.
static void _compile_rounds(void *argument)
{
    compiling_t *compiling = static_cast<compiling_t *>(argument);
    const char *const TEXT = "import test\n\nmain :: function() int {\n    held := [test.level: test.body]{}\n    held[test.WARNING] = test.START\n    return int((held[test.level.high] ?? test.body{}).id) + test.LIMIT\n}\n";
    for (uint32_t round = 0; round < 20; round++)
    {
        compiler_t *compiler = create_compiler({.allocator = heap_allocator()});
        program_t *program = nullptr;
        bool right = _compiled(compiler, TEXT, compiling->host, &program) == compiled_t::compiled;
        const value_type_t result = value_type_t::int32;
        context_t *running = right ? create_context({.allocator = heap_allocator()}) : nullptr;
        value_t value = {};
        right = right && call(running, find(program, text_of("main"), {.parameters = nullptr, .parameter_count = 0, .results = &result, .result_count = 1}), nullptr, 0, &value, 1) == call_status_t::returned && value.as.int32 == 107;
        compiling->wrong += right ? 0 : 1;
        destroy(running);
        destroy(program);
        destroy(compiler);
    }
}

void one_host_serves_two_compiles_at_once(test::context_t *context)
{
    host_t *host = create_host(context->allocator);
    PYCO_SCRIPT_REQUIRE(context, _offer(host));
    compiling_t first = {.host = host, .wrong = 0};
    compiling_t second = {.host = host, .wrong = 0};
    test::thread_t thread = {};
    bool started = test::start_thread(&thread, _compile_rounds, &first);
    _compile_rounds(&second);
    if (started)
    {
        test::join_thread(&thread);
    }
    PYCO_SCRIPT_CHECK(context, started && first.wrong == 0 && second.wrong == 0 && is_valid(host));
    destroy(host);
}
