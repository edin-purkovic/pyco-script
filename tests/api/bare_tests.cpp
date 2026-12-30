// tests/api/bare_tests.cpp - programs that have little or nothing to call (plans/007-boundary 07-3, AQ762): a root of
// types alone, as a game's file of data types is, one with a generic beside them, one that imports what it doesn't
// call, and one whose host has a trap and no function. Every function of a host's own values does to each type there
// what it does beside a `main`.

#include "cases.h"

#include "test_host/test_host.h"

#include <pyco-script/pyco_script.h>

#include <stdio.h>
#include <string.h>

using namespace pyco_script;

namespace
{
    // The scripts' types, as they lie in memory.
    struct one_t
    {
        bool a;
        int32_t b;
    };

    struct three_t
    {
        uint32_t tag; // 0 empty, 1 some
        one_t some;
    };

    struct two_t
    {
        string_t name;
        array_t<int32_t> items;
        int32_t kind; // 3 low, 4 high
        optional_t<one_t> held;
        three_t which;
    };

    const char _TYPES[] = "one :: struct { a bool, b int = 7 }\n\n"
                          "kind :: enum { low = 3, high = 4 }\n\n"
                          "three :: enum { empty, some(x one) }\n\n"
                          "two :: struct { name string = \"ab\", items []int, kind kind = kind.high, held ?one, which three }\n\n"
                          "other :: distinct two\n\n"
                          "@mark\nSIZE :: 5\n\n";

    enum class host_kind_t : uint32_t
    {
        marks = 0, // an annotation, and no module
        traps,     // a module of a trap alone
        functions, // the test host, none of whose functions is called
    };

    struct root_t
    {
        const char *what;
        const char *before;
        const char *after;
        host_kind_t host;
    };

    const root_t _ROOTS[] = {
        {"types alone", "", "", host_kind_t::marks},
        {"types and a generic", "", "same :: function[T](value T) T {\n    return value\n}\n", host_kind_t::marks},
        {"types and an import that isn't called", "import test\n\n", "held :: struct { owner test.object }\n", host_kind_t::functions},
        {"types over a host of a trap alone", "import trap_only\n\n", "", host_kind_t::traps},
    };

    host_trap_t _traps[2];

    // One of the two programs of a root, bare and with a `main`.
    struct side_t
    {
        program_t *program;
        context_t *context;
        host_type_t types[5];
    };

    constexpr const char *_NAMES[5] = {"one", "kind", "three", "two", "other"};
    constexpr uint32_t _SIZES[5] = {sizeof(one_t), sizeof(int32_t), sizeof(three_t), sizeof(two_t), sizeof(two_t)};
} // namespace

static host_t *_host_of(test::context_t *context, host_kind_t kind)
{
    host_t *host = create_host(context->allocator);
    bool kept = add_annotation(host, "mark");
    if (kind == host_kind_t::traps)
    {
        _traps[0] = add_trap(add_module(host, "trap_only"), "stopped");
    }
    if (kind == host_kind_t::functions)
    {
        kept = test_host::offer(host, &_traps[1]) && kept;
    }
    PYCO_SCRIPT_CHECK(context, kept && is_valid(host));
    return host;
}

static program_t *_compiled(test::context_t *context, const root_t &root, const host_t *host, bool has_main, bool unoptimized)
{
    char text[2048];
    const int32_t length = snprintf(text, sizeof(text), "%s%s%s%s", root.before, _TYPES, root.after, has_main ? "\nmain :: function() int {\n    return 1\n}\n" : "");
    compiler_t *compiler = create_compiler({.allocator = context->allocator});
    program_t *program = nullptr;
    compile_options_t options = {};
    options.unoptimized = unoptimized;
    options.host = const_cast<host_t *>(host);
    if (compile_text(compiler, {.data = text, .length = static_cast<uint32_t>(length)}, options, &program) != compiled_t::compiled)
    {
        const text_t said = diagnostics_text(compiler);
        printf("%s: %.*s\n", root.what, static_cast<int>(said.length), said.data);
    }
    destroy(compiler);
    return program;
}

// Whether two reasons are one, and where one is told, that it says something.
static bool _alike(const reason_t reasons[2])
{
    return reasons[0].length == reasons[1].length && memcmp(reasons[0].text, reasons[1].text, reasons[0].length) == 0;
}

static bool _is_two(const two_t &value, const char *name, int32_t kind, bool held, uint32_t tag)
{
    const text_t text = text_of(value.name);
    return text.length == strlen(name) && memcmp(text.data, name, text.length) == 0 && value.kind == kind && value.held.present == held && value.which.tag == tag;
}

// Whether `held`, saying of which root it isn't.
static bool _of_root(const char *what, bool held)
{
    if (!held)
    {
        printf("in %s:\n", what);
    }
    return held;
}
#define HOLDS(...) PYCO_SCRIPT_CHECK(context, _of_root(what, (__VA_ARGS__)))

// Each function of a host's own values on every type, on both programs, one's answer the other's.
static void _hold(test::context_t *context, const char *what, const side_t sides[2])
{
    constexpr uint32_t TWO = 3;
    alignas(two_t) uint8_t values[2][4][sizeof(two_t)] = {}; // the default, one of the host's own, and two more places
    for (uint32_t type = 0; type < 5; type++)
    {
        const uint32_t size = _SIZES[type];
        reason_t reasons[2] = {};
        type_info_t infos[2];
        for (uint32_t side = 0; side < 2; side++)
        {
            const side_t &of = sides[side];
            infos[side] = type_info(of.program, of.types[type]);
            const layout_t layout = layout_of(of.program, of.types[type]);
            HOLDS(layout.size == size && infos[side].size == size && infos[side].has_default && !infos[side].zero_is_default == (type != 2));
            uint8_t *made = values[side][0];
            uint8_t *own = values[side][1];
            uint8_t *held = values[side][2];
            HOLDS(initialize(of.program, of.types[type], made, size, &reasons[side]));
            HOLDS(copy(of.context, of.program, of.types[type], own, made, size, &reasons[side]) && copy(of.context, of.program, of.types[type], held, own, size, &reasons[side]));
            HOLDS(assign(of.context, of.program, of.types[type], held, made, size, &reasons[side]));
        }
        HOLDS(infos[0].kind == infos[1].kind && infos[0].alignment == infos[1].alignment && _alike(reasons));
        // From each program to the other, over memory that holds nothing yet.
        for (uint32_t side = 0; side < 2; side++)
        {
            const side_t &to = sides[side];
            const side_t &from = sides[1 - side];
            reason_t told = {};
            HOLDS(copy_across(to.context, to.program, to.types[type], values[side][3], size, from.program, from.types[type], values[1 - side][1], size, &told) && told.length == 0);
        }
        for (uint32_t side = 0; side < 2; side++)
        {
            for (uint32_t at = 1; at < 4; at++)
            {
                if (type >= TWO)
                {
                    two_t held;
                    memcpy(static_cast<void *>(&held), values[side][at], sizeof(held));
                    HOLDS(_is_two(held, "ab", 4, false, 0));
                }
                else
                {
                    HOLDS(memcmp(values[side][at], values[side][0], size) == 0);
                }
                HOLDS(destroy(sides[side].context, sides[side].program, sides[side].types[type], values[side][at], size, &reasons[side]));
            }
            memset(values[side], 0, sizeof(values[side]));
        }
        HOLDS(_alike(reasons));
    }
    // A value the host wrote, and a byte its type has none for, refused in the same words with nothing written.
    reason_t refused[2] = {};
    for (uint32_t side = 0; side < 2; side++)
    {
        const side_t &of = sides[side];
        reason_t why = {};
        const one_t given = {.a = true, .b = -9};
        one_t taken = {};
        HOLDS(copy(of.context, of.program, of.types[0], &taken, &given, sizeof(given), &why) && taken.a && taken.b == -9);
        three_t some = {.tag = 1, .some = given};
        three_t kept = {};
        HOLDS(copy(of.context, of.program, of.types[2], &kept, &some, sizeof(some), &why) && kept.tag == 1 && kept.some.a && kept.some.b == -9);
        two_t two = {};
        HOLDS(initialize(of.program, of.types[TWO], &two, sizeof(two), &why) && _is_two(two, "ab", 4, false, 0));
        two.held = {.held = given, .present = true};
        two_t again = {};
        HOLDS(assign(of.context, &two.name, {.data = "zebra", .length = 5}, &why) && copy(of.context, of.program, of.types[TWO], &again, &two, sizeof(two), &why) && _is_two(again, "zebra", 4, true, 0));
        two.kind = 5;
        HOLDS(!assign(of.context, of.program, of.types[TWO], &again, &two, sizeof(two), &refused[side]) && refused[side].length > 0 && _is_two(again, "zebra", 4, true, 0));
        two.kind = 3;
        HOLDS(destroy(of.context, of.program, of.types[TWO], &two, sizeof(two), &why) && destroy(of.context, of.program, of.types[TWO], &again, sizeof(again), &why));
        HOLDS(has_layout(of.program, "one", {field("a", &one_t::a), field("b", &one_t::b)}, &why) && !has_layout(of.program, "one", {field("a", &one_t::a)}, &why) && why.length > 0);
    }
    HOLDS(_alike(refused));
}

void a_root_with_nothing_to_call_is_as_one_with_a_main(test::context_t *context)
{
    for (const root_t &root : _ROOTS)
    {
        for (uint32_t level = 0; level < 2; level++)
        {
            host_t *host = _host_of(context, root.host);
            side_t sides[2] = {};
            bool ready = true;
            for (uint32_t side = 0; side < 2; side++)
            {
                side_t &of = sides[side];
                of.program = _compiled(context, root, host, side == 1, level == 0);
                of.context = create_context({.allocator = context->allocator});
                ready = ready && of.program != nullptr && of.context != nullptr;
                for (uint32_t type = 0; type < 5 && ready; type++)
                {
                    const shared_type_t named = {.text = _NAMES[type]};
                    reason_t why = {};
                    of.types[type] = type_of(of.program, &named, &why);
                    ready = why.length == 0;
                }
            }
            PYCO_SCRIPT_REQUIRE(context, ready);
            _hold(context, root.what, sides);
            for (uint32_t side = 0; side < 2; side++)
            {
                uint32_t marked = 0;
                for (uint32_t index = 0; index < declaration_count(sides[side].program); index++)
                {
                    const declaration_t declared = declaration_at(sides[side].program, index);
                    const void *value = value_of(sides[side].program, declared);
                    marked += value != nullptr && has_annotation(sides[side].program, declared, "mark") && *static_cast<const int32_t *>(value) == 5 ? 1 : 0;
                }
                PYCO_SCRIPT_CHECK(context, _of_root(root.what, marked == 1));
            }
            for (uint32_t side = 0; side < 2; side++)
            {
                destroy(sides[side].context);
                destroy(sides[side].program);
            }
            destroy(host);
        }
    }
}

// AQ761: what a type is, asked for a struct of two of the one before it, costs no more for each level: the least
// of three runs of many questions about the deepest beside the same about the first, whose answers are the same but for
// the size.
void what_a_type_is_costs_no_more_with_its_depth(test::context_t *context)
{
    constexpr uint32_t LEVELS = 24;
    constexpr uint32_t ASKED = 4000;
    char text[4096];
    int32_t length = snprintf(text, sizeof(text), "s_0 :: struct { a bool, b uint8 = uint8(1) }\n\n");
    for (uint32_t level = 1; level <= LEVELS; level++)
    {
        length += snprintf(text + length, sizeof(text) - static_cast<size_t>(length), "s_%u :: struct { a s_%u, b s_%u }\n\n", level, level - 1, level - 1);
    }
    compiler_t *compiler = create_compiler({.allocator = context->allocator});
    program_t *program = nullptr;
    PYCO_SCRIPT_REQUIRE(context, compile_text(compiler, {.data = text, .length = static_cast<uint32_t>(length)}, {}, &program) == compiled_t::compiled);
    destroy(compiler);
    const test::thread_clock_t clock = test::this_thread_clock();
    uint64_t least[2] = {UINT64_MAX, UINT64_MAX};
    for (uint32_t run = 0; run < 3; run++)
    {
        for (uint32_t which = 0; which < 2; which++)
        {
            char name[16];
            snprintf(name, sizeof(name), "s_%u", which == 0 ? 1 : LEVELS);
            const shared_type_t named = {.text = name};
            const host_type_t type = type_of(program, &named);
            const uint64_t started = test::thread_nanoseconds(clock);
            uint32_t right = 0;
            // The deepest is asked once where one question already costs what the first's do together.
            for (uint32_t asked = 0; asked < ASKED; asked++)
            {
                const type_info_t info = type_info(program, type);
                right += info.kind == type_kind_t::structure && info.has_default && !info.zero_is_default && info.size == (which == 0 ? 4u : 2u << LEVELS) ? 1 : 0;
                if (which == 1 && asked == 0 && test::thread_nanoseconds(clock) - started > 100 * least[0])
                {
                    printf("one question about the deepest took %llu ns, and %u about the first %llu\n", static_cast<unsigned long long>(test::thread_nanoseconds(clock) - started), ASKED, static_cast<unsigned long long>(least[0]));
                    PYCO_SCRIPT_CHECK(context, false);
                    right = ASKED;
                    break;
                }
            }
            const uint64_t taken = test::thread_nanoseconds(clock) - started;
            least[which] = taken < least[which] ? taken : least[which];
            PYCO_SCRIPT_CHECK(context, right == ASKED);
        }
    }
    test::release_thread_clock(clock);
    // Some 1 in truth, and 2^23 where each level is walked twice.
    PYCO_SCRIPT_CHECK(context, least[1] <= 20 * least[0] + 1000000);
    destroy(program);
}
