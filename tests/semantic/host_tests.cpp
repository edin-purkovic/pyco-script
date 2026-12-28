// tests/semantic/host_tests.cpp - a host's functions, methods and properties in the checker (docs/language/20, "Host
// functions", "Properties"; plans/007-boundary 02): what a script may do with each, and each refusal at its place with
// its notes, over the runner's test host.

#include "programs.h"

#include <pyco-script/pyco_script.h>
#include <pyco-script/src/api/api.h>

#include <stdio.h>
#include <string.h>

using namespace pyco_script;

static const char *const HEAD = "import test\n\n";

namespace
{
    struct host_case_t
    {
        const char *name;
        const char *text; // after HEAD, so its first line is the file's third
        const char *listed;
    };
} // namespace

static void _run(test::context_t *context, const host_case_t *cases, uint32_t count, int line)
{
    for (uint32_t index = 0; index < count; index++)
    {
        core::string_builder_t text = {.bytes = {.allocator = context->allocator}};
        PYCO_SCRIPT_REQUIRE(context, core::append(&text, core::text(HEAD)) && core::append(&text, core::text(cases[index].text)) && core::append_byte(&text, '\0'));
        const program_case_t program = {cases[index].name, {{"main.pyco", text.bytes.data}}, 1, cases[index].listed};
        run_programs(context, &program, 1, nullptr, __FILE__, line);
        core::destroy(&text.bytes);
    }
}

void a_hosts_functions_are_called_as_a_scripts_are(test::context_t *context)
{
    // 05's and 12's rules unchanged, the host's signature written out where a script's would be labelled (Y6).
    const host_case_t CASES[] = {
        {"calls", "export main :: function() (int, bool, ?test.object) {\n    made := test.make(4)\n    test.log(\"made\")\n    return test.square(3) + made.doubled(), made == test.make(1), test.find(1)\n}\n", ""},
        {"a result not used", "export main :: function() {\n    test.square(3)\n}\n", "E0403 main.pyco:4 `test.square(3)`\n"},
        {"a count of arguments", "export main :: function() int {\n    return test.square()\n}\n", "E0505 main.pyco:4 `test.square()`\n  note `test.square` is the host's: `function(int) int`\n"},
        {"an argument's type", "export main :: function() int {\n    return test.square(\"3\")\n}\n", "E0506 main.pyco:4 `\"3\"`\n  note `test.square` is the host's: `function(int) int`\n"},
        {"a marker", "export main :: function() int {\n    three := 3\n    return test.square(&mutable three)\n}\n", "E0509 main.pyco:5 `&mutable`\n"},
        {"a method's argument", "export main :: function(object test.object) int {\n    return object.doubled(1)\n}\n", "E0505 main.pyco:4 `object.doubled(1)`\n  note `test.object.doubled` is the host's: `function(test.object) int`\n"},
        {"a method not called", "export main :: function(object test.object) int {\n    twice := object.doubled\n    return 1\n}\n", "E1202 main.pyco:4 `object.doubled`\n"},
        {"no such function", "export main :: function() {\n    test.logs(\"a\")\n}\n", "E1713 main.pyco:4 `test.logs`\n"},
        {"no such member", "export main :: function(object test.object) int {\n    return object.values\n}\n", "E0604 main.pyco:4 `values`\n  note the nearest property is `value`\n"},
        {"no such method", "export main :: function(object test.object) int {\n    return object.double()\n}\n", "E0604 main.pyco:4 `double`\n  note the nearest method is `doubled`\n"},
        {"a distinct handle has none", "export door :: distinct test.object\n\nexport main :: function(front door) int {\n    return front.doubled() + front.value\n}\n", "E0604 main.pyco:6 `doubled`\nE0604 main.pyco:6 `value`\n"},
        {"a value", "apply :: function(called function(int) int, value int) int {\n    return called(value)\n}\n\nexport main :: function() int {\n    return apply(test.square, 4)\n}\n", ""},
        {"a value of another type", "apply :: function(called function(string) int) int {\n    return called(\"a\")\n}\n\nexport main :: function() int {\n    return apply(test.square)\n}\n", "E0506 main.pyco:8 `test.square`\n  label main.pyco:3 `called` this parameter takes `function(string) int`\n  note the parameter takes `function(string) int`, and this is `function(int) int`\n"},
        {"a value stored", "export main :: function() int {\n    kept := test.square\n    return 1\n}\n", "E1103 main.pyco:4 `test.square`\n  label main.pyco:4 `test.square` stored in a variable\n"},
        {"an interface", "doubling :: interface { doubled :: function() int }\n\nexport main :: function() int {\n    held := doubling(test.make(2))\n    return held.doubled()\n}\n", ""},
        {"an interface it lacks", "tripling :: interface { tripled :: function() int }\n\nexport main :: function() int {\n    held := tripling(test.make(2))\n    return held.tripled()\n}\n", "E1301 main.pyco:6 `test.make(2)`\n  label main.pyco:6 `test.make(2)` this is `object`, which does not satisfy `tripling`\n  note `object` has no method `tripled`, which is `function() int`\n"},
        {"an interface of another signature", "doubling :: interface { doubled :: function(times int) int }\n\nexport main :: function() int {\n    held := doubling(test.make(2))\n    return held.doubled(1)\n}\n", "E1301 main.pyco:6 `test.make(2)`\n  label main.pyco:6 `test.make(2)` this is `object`, which does not satisfy `doubling`\n  note `object.doubled` is `function() int`, and the member is `function(int) int`\n"},
        {"assigned", "export main :: function() {\n    test.square = 1\n}\n", "E0413 main.pyco:4 `test.square`\n"},
        {"a generic's argument", "twice :: function[T](called function(T) T, value T) T {\n    return called(called(value))\n}\n\nexport main :: function() int {\n    return twice(test.square, 2)\n}\n", ""},
    };
    _run(context, CASES, PYCO_SCRIPT_COUNT_OF(CASES), __LINE__);
}

void a_property_is_no_variable(test::context_t *context)
{
    // 20's "Properties", U7 and T10: read and written wherever a value is, and lent nowhere.
    const host_case_t CASES[] = {
        {"read and written", "export main :: function(thing test.object) int {\n    thing.value = 1\n    thing.value += thing.serial\n    thing.value++\n    thing.value, _ = thing.value * 2, 5\n    return thing.value\n}\n", ""},
        {"of a parameter, a constant's field and `this`", "export row :: struct { who test.object }\n\nrow.write :: function() {\n    this.who.value = 1\n}\n\nexport main :: function(&held row, many []test.object) {\n    held.who.value = 2\n    many[0].value--\n    test.make(3).value = 4\n    held.write()\n}\n", ""},
        {"by reference", "read :: function(&value int) int {\n    return value\n}\n\nexport main :: function(thing test.object) int {\n    return read(thing.value) + read(thing.value * 2)\n}\n", ""},
        {"read-only", "export main :: function(thing test.object) {\n    thing.serial = 5\n    thing.serial += 1\n    thing.serial--\n}\n", "E2001 main.pyco:4 `thing.serial`\nE2001 main.pyco:5 `thing.serial`\nE2001 main.pyco:6 `thing.serial`\n"},
        {"a mutable argument", "bump :: function(&mutable value int) {\n    value++\n}\n\nexport main :: function(thing test.object) {\n    bump(&mutable thing.value)\n    bump(thing.value)\n}\n", "E2002 main.pyco:8 `thing.value`\n  note each read of `value` is a value the host gives: read it into a local, change that, and assign it back\nE2002 main.pyco:9 `thing.value`\n  note each read of `value` is a value the host gives: read it into a local, change that, and assign it back\n"},
        {"of another type", "export main :: function(thing test.object) {\n    thing.value = \"5\"\n    thing.value += 1.5\n}\n", "E0316 main.pyco:4 `\"5\"`\nE0305 main.pyco:5 `1.5`\n"},
        {"called", "export main :: function(thing test.object) int {\n    return thing.value()\n}\n", "E0521 main.pyco:4 `thing.value`\n"},
        {"indexed", "export main :: function(thing test.object) {\n    thing.value[0] = 1\n}\n", "E0914 main.pyco:4 `thing.value[0]`\n"},
        {"through an optional", "export main :: function() int {\n    return (test.find(1)?.value ?? 0) + (test.find(2)?.doubled() ?? 0)\n}\n", ""},
        {"written through an optional", "export main :: function() {\n    found := test.find(1)\n    found?.value = 3\n    test.find(1)?.value = 4\n    test.find(1)?.value += 4\n    found?.value++\n    count := 0\n    count, test.find(1)?.value = 2, 3\n    found?.serial = count\n}\n",
         "E0413 main.pyco:5 `found?.value`\nE0413 main.pyco:6 `test.find(1)?.value`\nE0413 main.pyco:7 `test.find(1)?.value`\nE0413 main.pyco:8 `found?.value`\nE0413 main.pyco:10 `test.find(1)?.value`\nE0413 main.pyco:11 `found?.serial`\n"},
        {"of a constant and of parentheses", "NOTHING :: test.object{}\n\nexport main :: function(thing test.object) {\n    NOTHING.value = 3\n    (thing).value = 4\n    (thing).value++\n}\n", ""},
        {"of a method's result", "export main :: function(thing test.object) {\n    thing.doubled() = 3\n}\n", "E0413 main.pyco:4 `thing.doubled()`\n"},
    };
    _run(context, CASES, PYCO_SCRIPT_COUNT_OF(CASES), __LINE__);
}

void an_event_is_emitted_and_nothing_else(test::context_t *context)
{
    // 20's "Events and emit": an event is called after `emit` alone (E2003), `emit` stands before nothing else (E2004),
    // and neither an event nor its `emit` is a value (E2005); each once, whatever stands around it.
    const host_case_t CASES[] = {
        {"emitted", "export main :: function() {\n    emit test.happened(3)\n    if true { emit test.happened(4) }\n    defer { emit test.happened(5) }\n}\n", ""},
        {"emitted by the arms of a statement", "export main :: function() {\n    match 1 {\n        1 => emit test.happened(1)\n        _ => emit test.happened(2)\n    }\n}\n", ""},
        {"emitted by an inline function", "apply :: function(work function(int)) {\n    work(1)\n}\n\nexport main :: function() {\n    apply(function(n int) { emit test.happened(n) })\n}\n", ""},
        {"not emitted", "export main :: function() {\n    test.happened(3)\n}\n", "E2003 main.pyco:4 `test.happened(3)`\n"},
        {"not emitted, where a value goes", "export main :: function() {\n    kept := test.happened(3)\n    _ = test.happened(4)\n}\n", "E2003 main.pyco:4 `test.happened(3)`\nE2003 main.pyco:5 `test.happened(4)`\n"},
        {"not emitted, by an arm", "export main :: function() {\n    match 1 {\n        1 => test.happened(1)\n        _ => emit test.happened(2)\n    }\n}\n", "E2003 main.pyco:5 `test.happened(1)`\n"},
        {"not emitted, as an argument", "export main :: function() {\n    test.log(\"{test.happened(3)}\")\n}\n", "E2003 main.pyco:4 `test.happened(3)`\n"},
        {"a host's function emitted", "export main :: function() {\n    emit test.log(\"a\")\n    emit test.square(3)\n}\n", "E2004 main.pyco:4 `emit`\nE2004 main.pyco:5 `emit`\n"},
        {"a method, a built-in, a conversion and a value's function emitted", "apply :: function(work function(int)) {\n    emit work(1)\n}\n\nexport main :: function() {\n    made := test.make(1)\n    emit made.doubled()\n    emit assert(true)\n    emit int64(3)\n    numbers := [1]\n    emit numbers.push(2)\n    emit main()\n}\n", "E2004 main.pyco:4 `emit`\nE2004 main.pyco:9 `emit`\nE2004 main.pyco:10 `emit`\nE2004 main.pyco:11 `emit`\nE2004 main.pyco:13 `emit`\nE2004 main.pyco:14 `emit`\n"},
        {"another emitted where a value goes", "export main :: function() {\n    kept := emit test.square(3)\n    test.log(\"{kept}\")\n}\n", "E2004 main.pyco:4 `emit`\n"},
        {"another emitted, an event among its arguments", "export main :: function() {\n    emit test.square(test.happened(3))\n    kept := emit test.square(test.happened(4))\n    emit test.happened(test.happened(5))\n}\n", "E2004 main.pyco:4 `emit`\nE2003 main.pyco:4 `test.happened(3)`\nE2004 main.pyco:5 `emit`\nE2003 main.pyco:5 `test.happened(4)`\nE2003 main.pyco:6 `test.happened(5)`\n"},
        {"what is no name's emitted", "export main :: function() {\n    emit nothing(3)\n    emit test.nothing(3)\n}\n", "E0202 main.pyco:4 `nothing`\nE1713 main.pyco:5 `test.nothing`\n"},
        {"an event as a value", "apply :: function(work function(int)) {\n    work(1)\n}\n\nexport main :: function() {\n    apply(test.happened)\n    kept := test.happened\n    _ = test.happened\n    same := test.happened == test.happened\n}\n", "E2005 main.pyco:8 `test.happened`\nE2005 main.pyco:9 `test.happened`\nE2005 main.pyco:10 `test.happened`\nE2005 main.pyco:11 `test.happened`\nE2005 main.pyco:11 `test.happened`\n"},
        {"`emit` where a value goes", "export main :: function() {\n    kept := emit test.happened(3)\n    _ = emit test.happened(4)\n    (emit test.happened(5))\n    test.log(\"{emit test.happened(6)}\")\n}\n", "E2005 main.pyco:4 `emit test.happened(3)`\n  note `emit` is a statement, and gives nothing back\nE2005 main.pyco:5 `emit test.happened(4)`\n  note `emit` is a statement, and gives nothing back\nE2005 main.pyco:6 `emit test.happened(5)`\n  note `emit` is a statement, and gives nothing back\nE2005 main.pyco:7 `emit test.happened(6)`\n  note `emit` is a statement, and gives nothing back\n"},
        {"`emit` by a value's arm", "export main :: function(n int) int {\n    return match n {\n        1 => emit test.happened(1)\n        _ => 2\n    }\n}\n", "E2005 main.pyco:5 `emit test.happened(1)`\n  note `emit` is a statement, and gives nothing back\n"},
        {"its arguments", "export main :: function() {\n    emit test.happened(\"3\")\n    emit test.happened()\n    emit test.happened(1, 2)\n    emit test.happened(&3)\n}\n", "E0506 main.pyco:4 `\"3\"`\n  note `test.happened` is the host's: `function(int)`\nE0505 main.pyco:5 `test.happened()`\n  note `test.happened` is the host's: `function(int)`\nE0505 main.pyco:6 `test.happened(1, 2)`\n  note `test.happened` is the host's: `function(int)`\nE0522 main.pyco:7 `&`\n"},
        {"assigned", "export main :: function() {\n    test.happened = 1\n}\n", "E0413 main.pyco:4 `test.happened`\n"},
    };
    _run(context, CASES, PYCO_SCRIPT_COUNT_OF(CASES), __LINE__);
    // By every name an import gives it.
    const program_case_t NAMED[] = {
        {"by its own name, listed", {{"main.pyco", "import test { happened }\n\nexport main :: function() {\n    emit happened(1)\n    happened(2)\n    _ = happened\n}\n"}}, 1, "E2003 main.pyco:5 `happened(2)`\nE2005 main.pyco:6 `happened`\n"},
        {"by the module's, given another", {{"main.pyco", "import test as host\n\nexport main :: function() {\n    emit host.happened(1)\n    host.happened(2)\n    _ = host.happened\n}\n"}}, 1, "E2003 main.pyco:5 `host.happened(2)`\nE2005 main.pyco:6 `host.happened`\n"},
    };
    run_programs(context, NAMED, PYCO_SCRIPT_COUNT_OF(NAMED), nullptr, __FILE__, __LINE__);

    // The fixes: `emit` written before a call that is a whole statement and before no other, and taken away.
    struct fix_t
    {
        const char *text;
        const char *fixed;
    };
    const fix_t FIXES[] = {
        {"    test.happened(3)", "machine `emit it`\nimport test\n\nexport main :: function() {\n    emit test.happened(3)\n}\n"},
        {"    match 1 {\n        1 => test.happened(1)\n        _ => {}\n    }", "machine `emit it`\nimport test\n\nexport main :: function() {\n    match 1 {\n        1 => emit test.happened(1)\n        _ => {}\n    }\n}\n"},
        {"    kept := test.happened(3)", ""},
        {"    _ = test.happened(3)", ""},
        {"    test.log(\"{test.happened(3)}\")", ""},
        {"    emit  test.log(\"a\")", "manual `call it without `emit``\nimport test\n\nexport main :: function() {\n    test.log(\"a\")\n}\n"},
    };
    for (const fix_t &fix : FIXES)
    {
        char text[256];
        snprintf(text, sizeof(text), "import test\n\nexport main :: function() {\n%s\n}\n", fix.text);
        const program_file_t files[] = {{"main.pyco", text}};
        compiled_program_t compiled = {};
        compile_program(context->allocator, context->allocator, files, 1, nullptr, &compiled);
        core::string_builder_t out = {.bytes = {.allocator = context->allocator}};
        const bool right = compiled.checked && diagnostics::count(&compiled.diagnostics) == 1 && fixed_text(&compiled, 0, &out) && core::equal(core::view(&out), core::text(fix.fixed));
        if (!right)
        {
            printf("the fixes of `%s` are:\n%.*s", fix.text, static_cast<int>(out.bytes.count), out.bytes.data);
            lists_as(context, &compiled, "", fix.text);
        }
        PYCO_SCRIPT_CHECK(context, right);
        core::destroy(&out);
        destroy_program(&compiled);
    }
    // No fix where a value goes, though a whole statement of another file stands at the same place among its file's
    // nodes: every distance between the two, each way about (AQ737).
    uint32_t fixes = 0;
    uint32_t rows = 0;
    for (uint32_t way = 0; way < 2; way++)
    {
        for (uint32_t before = 0; before < 14; before++)
        {
            for (uint32_t after = 0; after < 30; after++)
            {
                static const char *const FILL[] = {"    _ = 1\n", "    _ = -(1)\n", "    _ = 1 + 2 * 3\n"};
                char text[2][1024];
                uint32_t length = static_cast<uint32_t>(snprintf(text[0], sizeof(text[0]), "import lib\nimport test\n\nexport main :: function() {\n"));
                for (uint32_t index = 0; index < before; index++)
                {
                    length += static_cast<uint32_t>(snprintf(text[0] + length, sizeof(text[0]) - length, "    a%u := 1\n    _ = a%u\n", index, index));
                }
                snprintf(text[0] + length, sizeof(text[0]) - length, "    lib.aid()\n    %s\n}\n", way == 0 ? "test.log(\"a\")" : "_ = test.happened(3)");
                length = static_cast<uint32_t>(snprintf(text[1], sizeof(text[1]), "import test\n\nexport aid :: function() {\n"));
                for (uint32_t index = 0; index < after; index++)
                {
                    length += static_cast<uint32_t>(snprintf(text[1] + length, sizeof(text[1]) - length, "%s", FILL[index % 3]));
                }
                snprintf(text[1] + length, sizeof(text[1]) - length, "    %s\n}\n", way == 0 ? "_ = test.happened(3)" : "test.log(\"a\")");
                const program_file_t files[] = {{"main.pyco", text[0]}, {"lib.pyco", text[1]}};
                compiled_program_t compiled = {};
                compile_program(context->allocator, context->allocator, files, 2, nullptr, &compiled);
                core::string_builder_t out = {.bytes = {.allocator = context->allocator}};
                const bool right = compiled.checked && diagnostics::count(&compiled.diagnostics) == 1 && fixed_text(&compiled, 0, &out) && out.bytes.count == 0;
                if (!right && fixes++ == 0)
                {
                    printf("the fixes of\n%s---\n%sare:\n%.*s", text[0], text[1], static_cast<int>(out.bytes.count), out.bytes.data);
                    lists_as(context, &compiled, "", "a statement of another file");
                }
                rows++;
                core::destroy(&out);
                destroy_program(&compiled);
            }
        }
    }
    PYCO_SCRIPT_CHECK(context, fixes == 0 && rows == 840);
}

void a_constant_calls_no_host(test::context_t *context)
{
    // 18's rule and E1801's label on each call of the stack (B8), as a value, a method and a property too.
    const host_case_t CASES[] = {
        {"a call", "export SIDE :: test.square(3)\n", "E1801 main.pyco:3 `test.square(3)`\n"},
        {"a call in a function", "area :: function(side int) int {\n    return test.square(side)\n}\n\ntwo :: function(side int) int {\n    return area(side) * 2\n}\n\nexport AREA :: two(3)\n", "E1801 main.pyco:11 `two(3)`\n  label main.pyco:4 `test.square(side)` called here, in `area`\n  label main.pyco:8 `area(side)` called here, in `two`\n"},
        {"a value's call", "apply :: function(called function(int) int) int {\n    return called(3)\n}\n\nexport SIDE :: apply(test.square)\n", "E1801 main.pyco:7 `apply(test.square)`\n  label main.pyco:4 `called(3)` `test.square` called here, in `apply`\n"},
        {"a method", "zero :: function() int {\n    return test.object{}.doubled()\n}\n\nexport SIDE :: zero()\n", "E1801 main.pyco:7 `zero()`\n  label main.pyco:4 `test.object{}.doubled()` called here, in `zero`\n"},
        {"a property", "zero :: function() int {\n    return test.object{}.value\n}\n\nexport SIDE :: zero()\n", "E1801 main.pyco:7 `zero()`\n  label main.pyco:4 `test.object{}.value` called here, in `zero`\n"},
        {"a property written", "zero :: function() int {\n    thing := test.object{}\n    thing.value += 1\n    return 3\n}\n\nexport SIDE :: zero()\n", "E1801 main.pyco:9 `zero()`\n  label main.pyco:5 `thing.value` called here, in `zero`\n"},
        {"an event", "count :: function() int {\n    emit test.happened(1)\n    return 2\n}\n\nexport COUNT :: count()\n", "E1801 main.pyco:8 `count()`\n  label main.pyco:4 `test.happened(1)` called here, in `count`\n"},
        {"not reached", "either :: function(count int) int {\n    return if count > 2 then count else test.square(count)\n}\n\nexport SIDE :: either(3)\n", ""},
    };
    _run(context, CASES, PYCO_SCRIPT_COUNT_OF(CASES), __LINE__);
}

// ---- a host of the case's own ---------------------------------------------------------------------------------------

namespace
{
    struct node_t
    {
        uint64_t bits;
    };

    struct spot_t
    {
        vector2_t at;
        int32_t steps[2];
    };
} // namespace

static void _nothing(host_call_t *, void *)
{
}

static bool _property(module_t scene, const char *name, const char *type, bool written)
{
    char get[64];
    char set[80];
    snprintf(get, sizeof(get), "function(of scene.node) %s", type);
    snprintf(set, sizeof(set), "function(of scene.node, &to %s)", type);
    property_row_t row = {.name = name, .get = {.signature = get, .called = _nothing, .effect = effect_t::reads}, .set = {.signature = written ? set : nullptr, .called = written ? _nothing : nullptr}};
    return add_property(scene, &row);
}

void a_property_lends_nothing(test::context_t *context)
{
    // T9, T10 and U7: what stands inside a property's value is written through it, get, change and set; an element of
    // a dynamic array and a map's key are not, nor is any of it lent to a parameter, a method, a loop or a binding
    // that writes, and what only reads takes a temporary.
    host_t *host = create_host();
    module_t scene = add_module(host, "scene");
    add_handle<node_t>(scene, "node");
    add_type(scene, "spot", {field("at", &spot_t::at), field("steps", &spot_t::steps)});
    const function_row_t moved = {.name = "move", .signature = "function(&mutable spot scene.spot, shift float)", .called = _nothing};
    bool offered = _property(scene, "spot", "scene.spot", true) && _property(scene, "items", "[]int", true) && _property(scene, "spots", "[]scene.spot", true) && _property(scene, "counts", "[string: int]", true) && _property(scene, "rows", "[2][]int", true) &&
                   _property(scene, "parent", "scene.node", true) && _property(scene, "fixed", "scene.spot", false) && add_method(scene, &moved);
    text_t errors = host_errors(host);
    printf("%.*s", static_cast<int>(errors.length), errors.data);
    PYCO_SCRIPT_REQUIRE(context, offered && is_valid(host));
    host::close(&host->registry);
    const host::declarations_t declared = host::declarations(&host->registry);
    static const char *const HELD = "import scene\n\nexport bump :: function(&mutable value int) {\n    value++\n}\n\nexport fill :: function(&mutable values span[int]) {\n    values[0] = 1\n}\n\nexport sum :: function(&values []int) int {\n    return values.length()\n}\n\n"
                                    "export main :: function(node scene.node) {\n    PLACE\n}\n";
    static const host_case_t CASES[] = {
        // Written through the property, and read into a temporary.
        {"inside", "node.spot.at.x = 1.0; node.spot.at.xy *= 2.0; node.spot.steps[1]++; node.spot.steps[0] = 3; node.parent.parent.spot.at.y = 2.0; node.parent.items = [1]", ""},
        {"read", "for &each in node.items { total := each }", "W0201 main.pyco:16 `total`\n"},
        {"read by a binding", "if &found := node.counts[\"a\"] { log := found }", "W0201 main.pyco:16 `log`\n"},
        {"read by a parameter", "total := sum(node.items) + node.items[0]", "W0201 main.pyco:16 `total`\n"},
        {"an array whole", "node.rows[1] = [1, 2]", ""},
        // And what is refused.
        {"an element", "node.items[0] = 3", "E2002 main.pyco:16 `node.items[0]`\n  note each read of `items` is a value the host gives: read it into a local, change that, and assign it back\n"},
        {"an element's field", "node.spots[0].at.x = 3.0", "E2002 main.pyco:16 `node.spots[0].at.x`\n  note each read of `spots` is a value the host gives: read it into a local, change that, and assign it back\n"},
        {"an element of a fixed array's array", "node.rows[1][0] = 3", "E2002 main.pyco:16 `node.rows[1][0]`\n  note each read of `rows` is a value the host gives: read it into a local, change that, and assign it back\n"},
        {"an element, compound", "node.items[0] += 3", "E2002 main.pyco:16 `node.items[0]`\n  note each read of `items` is a value the host gives: read it into a local, change that, and assign it back\n"},
        {"an element, stepped", "node.parent.items[0]++", "E2002 main.pyco:16 `node.parent.items[0]`\n  note each read of `items` is a value the host gives: read it into a local, change that, and assign it back\n"},
        {"a key", "node.counts[\"a\"] = 3", "E2002 main.pyco:16 `node.counts[\"a\"]`\n  note each read of `counts` is a value the host gives: read it into a local, change that, and assign it back\n"},
        {"a key, compound", "node.counts[\"a\"] += 3", "E2002 main.pyco:16 `node.counts[\"a\"]`\n  note each read of `counts` is a value the host gives: read it into a local, change that, and assign it back\n"},
        {"a method that writes", "node.items.push(3)", "E2002 main.pyco:16 `node.items`\n  note each read of `items` is a value the host gives: read it into a local, change that, and assign it back\n"},
        {"a method that writes a part", "node.spot.steps.sort()", "E2002 main.pyco:16 `node.spot.steps`\n  note each read of `spot` is a value the host gives: read it into a local, change that, and assign it back\n"},
        {"a map's method that writes", "node.counts.clear()", "E2002 main.pyco:16 `node.counts`\n  note each read of `counts` is a value the host gives: read it into a local, change that, and assign it back\n"},
        {"a host's method that writes", "node.spot.move(1.0)", "E2002 main.pyco:16 `node.spot`\n  note each read of `spot` is a value the host gives: read it into a local, change that, and assign it back\n"},
        {"a parameter that writes", "bump(&mutable node.spot.steps[0])", "E2002 main.pyco:16 `node.spot.steps[0]`\n  note each read of `spot` is a value the host gives: read it into a local, change that, and assign it back\n"},
        {"a parameter that writes, from a local", "own := node; bump(&mutable own.spot.steps[0])", "E2002 main.pyco:17 `own.spot.steps[0]`\n  note each read of `spot` is a value the host gives: read it into a local, change that, and assign it back\n"},
        {"a span that writes", "fill(&mutable node.items[0 ..< 1])", "E2002 main.pyco:16 `node.items[0 ..< 1]`\n  note each read of `items` is a value the host gives: read it into a local, change that, and assign it back\n"},
        {"a loop that writes", "for &mutable each in node.items { each++ }", "E2002 main.pyco:16 `node.items`\n  note each read of `items` is a value the host gives: read it into a local, change that, and assign it back\n"},
        {"a binding that writes", "if &mutable found := node.counts[\"a\"] { found++ }", "E2002 main.pyco:16 `node.counts`\n  note each read of `counts` is a value the host gives: read it into a local, change that, and assign it back\n"},
        {"read-only", "node.fixed.at.x = 1.0", "E2001 main.pyco:16 `node.fixed`\n"},
        {"read-only, an element", "node.fixed.steps[0] = 1", "E2001 main.pyco:16 `node.fixed`\n"},
        {"a swizzle's part", "node.spot.at.xy.x = 1.0", "E0413 main.pyco:16 `node.spot.at.xy.x`\n"},
        {"a swizzle that repeats", "node.spot.at.xx = vec2(1.0, 2.0)", "E1501 main.pyco:16 `xx`\n"},
    };
    for (const host_case_t &shown : CASES)
    {
        core::string_builder_t text = {.bytes = {.allocator = context->allocator}};
        const char *place = strstr(HELD, "PLACE");
        bool kept = core::append(&text, {.data = HELD, .length = static_cast<uint32_t>(place - HELD)});
        for (const char *at = shown.text; *at != 0 && kept; at++)
        {
            kept = at[0] == ';' && at[1] == ' ' ? core::append(&text, core::text("\n   ")) : core::append_byte(&text, *at);
        }
        PYCO_SCRIPT_REQUIRE(context, kept && core::append(&text, core::text(place + 5)) && core::append_byte(&text, '\0'));
        const program_file_t file = {"main.pyco", text.bytes.data};
        compiled_program_t compiled = {};
        compile_hosted(context->allocator, context->allocator, &file, 1, nullptr, &declared, &compiled);
        if (!lists_as(context, &compiled, shown.listed, shown.name))
        {
            test::fail_at(context, __FILE__, __LINE__, shown.name);
        }
        destroy_program(&compiled);
        core::destroy(&text.bytes);
    }
    destroy(host);
}
