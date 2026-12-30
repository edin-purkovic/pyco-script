// tests/api/scripted_tests.cpp - a script's functions called by C++'s own types (docs/language/20, "Entry points",
// plans/007-boundary 03-4): every type a host names, by value, by `&`, by `&mutable`, as a result alone and beside
// others, and in a span; a struct of the host's that stands for a script's, held to it where the entry is found; and
// the host's own values, lent as such.

#include "cases.h"

#include <pyco-script/pyco_script.h>
#include <pyco-script/src/api/api.h>

#include <stdio.h>
#include <string.h>

using namespace pyco_script;

namespace scripted
{
    enum class sign_t : int32_t
    {
        minus = -1,
        plus = 1,
    };
    struct thing_t
    {
        uint64_t id;
    };
    struct spot_t
    {
        vector3_t at;
        int32_t count;
    };

    // The script's `mover`, by plain types and by ones that say whose they are, and what holds it.
    struct mover_t
    {
        float32_t speed;
        string_t name;
        array_t<int32_t> targets;
        array_t<mover_t> next; // of itself
    };
    struct own_mover_t
    {
        float32_t speed;
        owned_t<string_t> name;
        owned_t<array_t<int32_t>> targets;
        owned_t<array_t<own_mover_t>> next;
    };
    struct squad_t
    {
        mover_t lead;
        mover_t all[2];
        optional_t<mover_t> maybe;
        map_t<string_t, mover_t> by_name;
    };
    // One whose fields differ, and one that holds it.
    struct wrong_t
    {
        float32_t speed;
        string_t name;
        array_t<float32_t> targets;
        array_t<mover_t> next;
    };
    struct wrong_squad_t
    {
        mover_t lead;
        mover_t all[2];
        optional_t<wrong_t> maybe;
        map_t<string_t, mover_t> by_name;
    };

    static uint32_t asked; // how often a layout was asked for
} // namespace scripted

using namespace scripted;

template <typename mover> static bool _mover_fields(const layout_check_t &check)
{
    asked++;
    return has_fields(check, {field("speed", &mover::speed), field("name", &mover::name), field("targets", &mover::targets), field("next", &mover::next)});
}

template <typename squad> static bool _squad_fields(const layout_check_t &check)
{
    asked++;
    return has_fields(check, {field("lead", &squad::lead), field("all", &squad::all), field("maybe", &squad::maybe), field("by_name", &squad::by_name)});
}

template <> struct pyco_script::script_type<mover_t>
{
    static constexpr const char *NAME = "main.mover";
    static bool has_layout(const layout_check_t &check)
    {
        return _mover_fields<mover_t>(check);
    }
};
template <> struct pyco_script::script_type<own_mover_t>
{
    static constexpr const char *NAME = "mover";
    static bool has_layout(const layout_check_t &check)
    {
        return _mover_fields<own_mover_t>(check);
    }
};
template <> struct pyco_script::script_type<wrong_t>
{
    static constexpr const char *NAME = "main.mover";
    static bool has_layout(const layout_check_t &check)
    {
        return _mover_fields<wrong_t>(check);
    }
};
template <> struct pyco_script::script_type<squad_t>
{
    static constexpr const char *NAME = "squad"; // of whichever root module, as the others name `main`'s
    static bool has_layout(const layout_check_t &check)
    {
        return _squad_fields<squad_t>(check);
    }
};
template <> struct pyco_script::script_type<wrong_squad_t>
{
    static constexpr const char *NAME = "main.squad";
    static bool has_layout(const layout_check_t &check)
    {
        return _squad_fields<wrong_squad_t>(check);
    }
};

static const char DECLARED[] = "import scene\n\n"
                               "mover :: struct { speed float = 2.0, name string, targets []int, next []mover }\n"
                               "squad :: struct { lead mover, all [2]mover, maybe ?mover, by_name [string: mover] }\n\n"
                               "ana :: function(n int) mover { return mover { .name = \"ana {n}\", .targets = [n, 2], .next = [mover { .name = \"next {n}\" }] } }\n"
                               "named :: function(n int) int or string {\n    if n < 0 {\n        fail \"no {n}\"\n    }\n    return n\n}\n"
                               "found_near :: function(n int) mover or scene.sign {\n    if n < 0 {\n        fail scene.sign.minus\n    }\n    return ana(n)\n}\n\n";

// `$` a type, `@0` and `@1` two values of it.
static const char FUNCTIONS[] = "make_0 :: function() $ { return @0 }\n"
                                "make_1 :: function() $ { return @1 }\n"
                                "show :: function(v $) string { return \"{v}\" }\n"
                                "read :: function(&v $) string { return \"{v}\" }\n"
                                "text_0 :: function() string { return show(make_0()) }\n"
                                "text_1 :: function() string { return show(make_1()) }\n"
                                "set :: function(&mutable v $, from $) { v = from }\n"
                                "swap :: function(&mutable v $, &mutable w $) { v, w = w, v }\n"
                                "first :: function(v $, &w $) ($, int, $) { return w, 7, v }\n"
                                "every :: function(&v span[$]) string {\n    out := \"\"\n    for x in v {\n        out += \"{x};\"\n    }\n    return out\n}\n"
                                "fill :: function(&mutable v span[$], from $) {\n    for &mutable x in v {\n        x = from\n    }\n}\n";

static host_t *_host_of(const allocator_t *allocator)
{
    host_t *host = create_host(allocator);
    module_t scene = add_module(host, "scene");
    bool offered = add_enum<sign_t>(scene, "sign", {{"minus", sign_t::minus}, {"plus", sign_t::plus}}) && add_handle<thing_t>(scene, "thing") && add_type(scene, "spot", {field("at", &spot_t::at), field("count", &spot_t::count)});
    if (!offered)
    {
        printf("%.*s", static_cast<int>(host_errors(host).length), host_errors(host).data);
    }
    return host;
}

static program_t *_program_of(const allocator_t *allocator, host_t *host, const char *text, bool unoptimized)
{
    compiler_t *compiler = create_compiler({.allocator = allocator});
    program_t *program = nullptr;
    compile_options_t options = {.host = host};
    options.unoptimized = unoptimized;
    compiled_t compiled = compile_text(compiler, {.data = text, .length = static_cast<uint32_t>(strlen(text))}, options, &program);
    if (compiled != compiled_t::compiled) // its warnings are of what only the host calls (W0203)
    {
        const text_t said = diagnostics_text(compiler);
        printf("%.*s", static_cast<int>(said.length), said.data);
    }
    destroy(compiler);
    return program;
}

namespace
{
    // A type's program, its functions found and called, and what was not as it should be.
    struct calling_t
    {
        const program_t *program;
        context_t *running;
        const char *type;
        bool right;
    };
} // namespace

template <typename signature> static entry_t<signature> _entry(calling_t *calling, const char *name)
{
    reason_t why = {};
    const entry_t<signature> found = find_entry<signature>(calling->program, name, &why);
    if (!found)
    {
        printf("`%s` of `%s`: %.*s\n", name, calling->type, static_cast<int>(why.length), why.text);
        calling->right = false;
    }
    return found;
}

static void _held(calling_t *calling, bool right, const char *what)
{
    if (!right && calling->right)
    {
        const text_t said = trap_message(calling->running);
        printf("`%s`: %s: %.*s\n", calling->type, what, static_cast<int>(said.length), said.data);
    }
    calling->right = calling->right && right;
}

static bool _returned(call_status_t status)
{
    return status == call_status_t::returned;
}

template <typename type> static span_t<const type> _both(const type (&values)[2])
{
    return {.first = values, .count = 2, .stride = sizeof(type)};
}

// Whether a value is written as `wanted`, given by value and by `&`.
template <typename type> static bool _reads(calling_t *calling, const type &value, const char *wanted)
{
    string_t text = {};
    bool right = _returned(call(calling->running, _entry<string_t(type)>(calling, "show"), &text, value)) && same_text(text_of(text), wanted);
    return _returned(call(calling->running, _entry<string_t(const type &)>(calling, "read"), &text, value)) && same_text(text_of(text), wanted) && right;
}

template <typename type> static void _called(calling_t *calling)
{
    context_t *running = calling->running;
    char texts[2][1024] = {};
    for (uint32_t which = 0; which < 2; which++)
    {
        string_t text = {};
        _held(calling, _returned(call(running, _entry<string_t()>(calling, which == 0 ? "text_0" : "text_1"), &text)) && text_of(text).length < sizeof(texts[0]), "its text");
        memcpy(texts[which], text_of(text).data, text_of(text).length);
    }
    // Each value given as a result, and kept in memory of the host's own.
    type own[2] = {};
    for (uint32_t which = 0; which < 2; which++)
    {
        type given = {};
        _held(calling, _returned(call(running, _entry<type()>(calling, which == 0 ? "make_0" : "make_1"), &given)) && copy(calling->running, calling->program, type_of<type>(calling->program), &own[which], &given, sizeof(type)), "a result");
        _held(calling, _reads(calling, own[which], texts[which]), "a result read");
    }
    // Written by `&mutable`: the host's own where it stands, and what the context holds.
    const entry_t<void(type &, type)> set = _entry<void(type &, type)>(calling, "set");
    type given = {};
    _held(calling, _returned(call(running, _entry<type()>(calling, "make_0"), &given)) && _returned(call(running, set, given, own[1])) && _reads(calling, given, texts[1]), "the context's written");
    _held(calling, _returned(call(running, _entry<void(type &, type &)>(calling, "swap"), owned(own[0]), owned(own[1]))) && _reads(calling, own[0], texts[1]) && _reads(calling, own[1], texts[0]), "exchanged");
    // Several results, two of the type with a number between them.
    values_t<type, int32_t, type> several = {};
    const entry_t<values_t<type, int32_t, type>(type, const type &)> first = _entry<values_t<type, int32_t, type>(type, const type &)>(calling, "first");
    _held(calling, _returned(call(running, first, &several, own[0], own[1])) && several.second == 7 && _reads(calling, several.first, texts[0]), "the first of three results");
    _held(calling, _returned(call(running, first, &several, own[0], own[1])) && _reads(calling, several.third, texts[1]), "the last of three results");
    // Both in a span, read and written.
    char both[2 * sizeof(texts[0]) + 2] = {};
    snprintf(both, sizeof(both), "%s;%s;", texts[1], texts[0]);
    string_t text = {};
    _held(calling, _returned(call(running, _entry<string_t(span_t<const type>)>(calling, "every"), &text, _both(own))) && same_text(text_of(text), both), "a span read");
    _held(calling, _returned(call(running, _entry<void(span_t<type>, type)>(calling, "fill"), owned(span_t<type>{.first = own, .count = 2, .stride = sizeof(type)}), own[1])) && _reads(calling, own[0], texts[0]) && _reads(calling, own[1], texts[0]), "a span filled");
    for (type &value : own)
    {
        _held(calling, destroy(running, calling->program, type_of<type>(calling->program), &value, sizeof(type)), "let go");
    }
}

// One type's program at both levels, what it left on its context nothing.
template <typename type> static bool _crosses(test::context_t *context, const char *name, const char *first, const char *second)
{
    bool right = true;
    for (uint32_t level = 0; level < 2 && right; level++)
    {
        core::string_builder_t text = {.bytes = {.allocator = context->allocator}};
        bool kept = core::append(&text, core::text(DECLARED));
        for (const char *at = FUNCTIONS; *at != 0 && kept; at++)
        {
            const char *part = *at == '$' ? name : *at != '@' ? nullptr : at[1] == '0' ? first : second;
            kept = part != nullptr ? core::append(&text, core::text(part)) : core::append_byte(&text, *at);
            at += *at == '@' ? 1 : 0;
        }
        host_t *host = _host_of(context->allocator);
        right = kept && expect_entry<type()>(host, "make_0") && expect_entry<void(type &, type)>(host, "set") && expect_entry<values_t<type, int32_t, type>(type, const type &)>(host, "first") && expect_entry<void(span_t<type>, type)>(host, "fill");
        program_t *program = right ? _program_of(context->allocator, host, core::c_string(&text), level == 0) : nullptr;
        destroy(host);
        core::tracking_allocator_t tracking = {.parent = context->allocator};
        calling_t calling = {.program = program, .running = create_context({.allocator = core::allocator_of(&tracking)}), .type = name, .right = program != nullptr};
        if (calling.right)
        {
            calling.running->machine.relocate_at_every_call = level == 0;
            _called<type>(&calling);
        }
        destroy(calling.running);
        right = calling.right && core::live_count(&tracking) == 0 && core::error_count(&tracking) == 0;
        core::destroy(&tracking);
        core::destroy(&text);
        destroy(program);
        if (!right)
        {
            printf("`%s`, %s\n", name, level == 0 ? "at O0" : "optimized");
        }
    }
    return right;
}

void typed_entries_take_and_give_every_type(test::context_t *context)
{
    PYCO_SCRIPT_CHECK(context, _crosses<bool>(context, "bool", "true", "false"));
    PYCO_SCRIPT_CHECK(context, _crosses<int8_t>(context, "int8", "int8(-5)", "int8(127)"));
    PYCO_SCRIPT_CHECK(context, _crosses<int16_t>(context, "int16", "int16(-300)", "int16(300)"));
    PYCO_SCRIPT_CHECK(context, _crosses<int32_t>(context, "int", "7", "-7"));
    PYCO_SCRIPT_CHECK(context, _crosses<int64_t>(context, "int64", "int64(-9000000000)", "int64(1)"));
    PYCO_SCRIPT_CHECK(context, _crosses<uint8_t>(context, "uint8", "uint8(200)", "uint8(1)"));
    PYCO_SCRIPT_CHECK(context, _crosses<uint16_t>(context, "uint16", "uint16(60000)", "uint16(1)"));
    PYCO_SCRIPT_CHECK(context, _crosses<uint32_t>(context, "uint32", "uint32(4000000000)", "uint32(1)"));
    PYCO_SCRIPT_CHECK(context, _crosses<uint64_t>(context, "uint64", "uint64(12000000000)", "uint64(1)"));
    PYCO_SCRIPT_CHECK(context, _crosses<float32_t>(context, "float", "1.5", "-0.0"));
    PYCO_SCRIPT_CHECK(context, _crosses<float64_t>(context, "float64", "float64(2.25)", "float64(-1.0)"));
    PYCO_SCRIPT_CHECK(context, _crosses<vector2_t>(context, "vec2", "vec2(1.0, 2.0)", "vec2(3.0, 4.0)"));
    PYCO_SCRIPT_CHECK(context, _crosses<vector3_t>(context, "vec3", "vec3(1.0, 2.0, 3.0)", "vec3{}"));
    PYCO_SCRIPT_CHECK(context, _crosses<vector4_t>(context, "vec4", "vec4(1.0, 2.0, 3.0, 4.0)", "vec4{}"));
    PYCO_SCRIPT_CHECK(context, _crosses<integer_vector2_t>(context, "ivec2", "ivec2(1, 2)", "ivec2(3, 4)"));
    PYCO_SCRIPT_CHECK(context, _crosses<integer_vector3_t>(context, "ivec3", "ivec3(1, 2, 3)", "ivec3{}"));
    PYCO_SCRIPT_CHECK(context, _crosses<integer_vector4_t>(context, "ivec4", "ivec4(1, 2, 3, 4)", "ivec4{}"));
    PYCO_SCRIPT_CHECK(context, _crosses<quaternion_t>(context, "quat", "quat{}", "quat { .x = 1.0, .y = 2.0, .z = 3.0, .w = 4.0 }"));
    PYCO_SCRIPT_CHECK(context, _crosses<matrix3_t>(context, "mat3", "mat3{}", "mat3{} * 2.0"));
    PYCO_SCRIPT_CHECK(context, _crosses<matrix4_t>(context, "mat4", "mat4{}", "mat4{} * 3.0"));
    PYCO_SCRIPT_CHECK(context, _crosses<sign_t>(context, "scene.sign", "scene.sign.plus", "scene.sign.minus"));
    PYCO_SCRIPT_CHECK(context, _crosses<thing_t>(context, "scene.thing", "scene.thing{}", "scene.thing{}"));
    PYCO_SCRIPT_CHECK(context, _crosses<spot_t>(context, "scene.spot", "scene.spot { .count = 3 }", "scene.spot { .at = vec3(1.0, 0.0, 2.0) }"));
    PYCO_SCRIPT_CHECK(context, _crosses<string_t>(context, "string", "\"\"", "\"a text {1}\""));
    PYCO_SCRIPT_CHECK(context, _crosses<optional_t<int32_t>>(context, "?int", "5", "none"));
    PYCO_SCRIPT_CHECK(context, _crosses<optional_t<string_t>>(context, "?string", "\"some {2}\"", "none"));
    PYCO_SCRIPT_CHECK(context, _crosses<array_t<int32_t>>(context, "[]int", "[1, 2, 3]", "[]int{}"));
    PYCO_SCRIPT_CHECK(context, _crosses<array_t<string_t>>(context, "[]string", "[\"a {1}\", \"b\"]", "[\"\"]"));
    PYCO_SCRIPT_CHECK(context, _crosses<array_t<array_t<string_t>>>(context, "[][]string", "[[\"a {1}\"], [\"b\", \"c\"]]", "[][]string{}"));
    PYCO_SCRIPT_CHECK(context, _crosses<array_t<vector3_t>>(context, "[]vec3", "[vec3(1.0, 2.0, 3.0)]", "[]vec3{}"));
    PYCO_SCRIPT_CHECK(context, (_crosses<map_t<string_t, int32_t>>(context, "[string: int]", "[\"a {1}\": 1, \"b\": 2]", "[string: int]{}")));
    PYCO_SCRIPT_CHECK(context, (_crosses<map_t<int32_t, array_t<string_t>>>(context, "[int: []string]", "[1: [\"a {1}\"]]", "[2: []string{}]")));
    PYCO_SCRIPT_CHECK(context, (_crosses<result_t<int32_t, string_t>>(context, "int or string", "named(4)", "named(-4)")));
    PYCO_SCRIPT_CHECK(context, (_crosses<result_t<mover_t, sign_t>>(context, "mover or scene.sign", "found_near(4)", "found_near(-4)")));
    PYCO_SCRIPT_CHECK(context, _crosses<mover_t>(context, "mover", "ana(1)", "mover{}"));
    PYCO_SCRIPT_CHECK(context, _crosses<optional_t<mover_t>>(context, "?mover", "ana(1)", "none"));
    PYCO_SCRIPT_CHECK(context, _crosses<array_t<mover_t>>(context, "[]mover", "[ana(1), ana(2)]", "[]mover{}"));
    PYCO_SCRIPT_CHECK(context, (_crosses<map_t<string_t, mover_t>>(context, "[string: mover]", "[\"a\": ana(1)]", "[string: mover]{}")));
    PYCO_SCRIPT_CHECK(context, _crosses<squad_t>(context, "squad", "squad { .lead = ana(1), .maybe = ana(2), .by_name = [\"c\": ana(3)] }", "squad{}"));
}

void a_hosts_struct_is_held_where_an_entry_is_found(test::context_t *context)
{
    // A struct that stands for a script's lies as that does, or no entry whose signature has it is found: by itself, in
    // what holds it to any depth, and once however often it stands there, one that holds itself among them.
    host_t *host = _host_of(context->allocator);
    char text[2048];
    snprintf(text, sizeof(text), "%sled :: function(&s squad) int { return s.all[1].targets.length() }\nmoved :: function(&mutable m mover, gain float) { m.speed += gain }\n"
             "found :: function(n int) (int, []mover) { return n, [ana(n)] }\nviewed :: function(&all span[mover]) int { return all.length() }\n", DECLARED);
    program_t *program = _program_of(context->allocator, host, text, false);
    destroy(host);
    PYCO_SCRIPT_REQUIRE(context, program != nullptr);
    static const char DIFFERS[] = "`main.mover`: `targets` is `[]int` in the script, and in the host's `[]float`";
    reason_t why = {};
    asked = 0;
    PYCO_SCRIPT_CHECK(context, static_cast<bool>(find_entry<int32_t(const squad_t &)>(program, "led", &why)) && why.length == 0 && asked == 2);
    asked = 0;
    PYCO_SCRIPT_CHECK(context, static_cast<bool>(find_entry<void(own_mover_t &, float32_t)>(program, "moved", &why)) && asked == 1);
    PYCO_SCRIPT_CHECK(context, !find_entry<int32_t(const wrong_squad_t &)>(program, "led", &why) && same_text({.data = why.text, .length = why.length}, DIFFERS));
    PYCO_SCRIPT_CHECK(context, !find_entry<void(wrong_t &, float32_t)>(program, "moved", &why) && same_text({.data = why.text, .length = why.length}, DIFFERS));
    PYCO_SCRIPT_CHECK(context, (!find_entry<values_t<int32_t, array_t<wrong_t>>(int32_t)>(program, "found", &why) && same_text({.data = why.text, .length = why.length}, DIFFERS)));
    PYCO_SCRIPT_CHECK(context, !find_entry<int32_t(span_t<const wrong_t>)>(program, "viewed", &why) && same_text({.data = why.text, .length = why.length}, DIFFERS));
    PYCO_SCRIPT_CHECK(context, (static_cast<bool>(find_entry<values_t<int32_t, array_t<mover_t>>(int32_t)>(program, "found", &why)) && static_cast<bool>(find_entry<int32_t(span_t<const own_mover_t>)>(program, "viewed", &why))));
    // One of another signature says both, and a name of none says so.
    PYCO_SCRIPT_CHECK(context, !find_entry<void(mover_t &, int32_t)>(program, "moved", &why) &&
                                   same_text({.data = why.text, .length = why.length}, "`moved` is `function(&mutable mover, float)`, and was asked for as `function(&mutable main.mover, int)`"));
    PYCO_SCRIPT_CHECK(context, !find_entry<void()>(program, "nowhere", &why) && why.length > 0);
    destroy(program);
}

void a_hosts_own_values_are_lent_as_its_types_say(test::context_t *context)
{
    // A struct with an `owned_t` is the host's own by its type, a plain one where `owned` says so, and a span of
    // either; one that nothing says it of is the context's to hold, and refused where it isn't.
    host_t *host = _host_of(context->allocator);
    char text[2048];
    snprintf(text, sizeof(text), "%stagged :: function(&mutable m mover, tag string) int {\n    m.name += tag\n    m.targets.push(m.targets.length())\n    return m.targets.length()\n}\n"
             "all_tagged :: function(&mutable all span[mover], tag string) {\n    for &mutable m in all {\n        m.name += tag\n    }\n}\n"
             "two :: function(n int) (string, int) { return \"n{n}\", n + 1 }\nfour :: function(n int) (int, string, float, bool) { return n, \"m{n}\", 0.5, true }\n"
             "renamed :: function(&mutable name string, tag string) { name = name + tag }\nsteps :: function() {\n    for index in 0 ..< 1000 {\n    }\n}\n", DECLARED);
    bool offered = expect_entry<int32_t(mover_t &, text_t)>(host, "tagged") && expect_entry<void()>(host, "steps") && expect_entry<void(int32_t)>(host, "not_there", false);
    program_t *program = offered ? _program_of(context->allocator, host, text, false) : nullptr;
    destroy(host);
    PYCO_SCRIPT_REQUIRE(context, program != nullptr);
    core::tracking_allocator_t tracking = {.parent = context->allocator};
    context_t *running = create_context({.allocator = core::allocator_of(&tracking)});
    reason_t why = {};
    const host_type_t type = type_of<mover_t>(program);
    own_mover_t own = {};
    mover_t plain[2] = {};
    owned_t<string_t> name = {};
    PYCO_SCRIPT_REQUIRE(context, initialize(program, &own, &why) && initialize(program, &plain[0]) && initialize(program, type, &plain[1], sizeof(mover_t)) && assign(running, &name, {.data = "a", .length = 1}));
    const entry_t<int32_t(own_mover_t &, text_t)> tagged_own = find_entry<int32_t(own_mover_t &, text_t)>(program, "tagged", &why);
    const entry_t<int32_t(mover_t &, text_t)> tagged = find_entry<int32_t(mover_t &, text_t)>(program, "tagged", &why);
    const entry_t<void(span_t<mover_t>, text_t)> all_tagged = find_entry<void(span_t<mover_t>, text_t)>(program, "all_tagged", &why);
    const entry_t<void(string_t &, text_t)> renamed = find_entry<void(string_t &, text_t)>(program, "renamed", &why);
    PYCO_SCRIPT_REQUIRE(context, tagged_own && tagged && all_tagged && renamed);
    int32_t count = 0;
    const text_t tag = {.data = " and", .length = 4};
    PYCO_SCRIPT_CHECK(context, _returned(call(running, tagged_own, &count, own, "one")) && _returned(call(running, tagged_own, &count, own, tag)) && count == 2 && same_text(text_of(own.name.value()), "one and"));
    PYCO_SCRIPT_CHECK(context, _returned(call(running, tagged, &count, owned(plain[0]), "two")) && count == 1 && same_text(text_of(plain[0].name), "two"));
    PYCO_SCRIPT_CHECK(context, call(running, tagged, &count, plain[0], "three") == call_status_t::mismatched && same_text(trap_message(running), "`tagged`: argument 0 holds a string this context doesn't hold: `owned` lends what `initialize`, `copy` or `take` gave you"));
    PYCO_SCRIPT_CHECK(context, _returned(call(running, all_tagged, owned(span_t<mover_t>{.first = plain, .count = 2, .stride = sizeof(mover_t)}), "!")) && same_text(text_of(plain[0].name), "two!") && same_text(text_of(plain[1].name), "!"));
    PYCO_SCRIPT_CHECK(context, _returned(call(running, renamed, name, "b")) && _returned(call(running, renamed, own.name, "?")) && same_text(text_of(name.value()), "ab") && same_text(text_of(own.name.value()), "one and?"));
    // A result kept as the host's own, beside another and over it, by the types alone.
    mover_t given = {};
    own_mover_t kept = {};
    PYCO_SCRIPT_CHECK(context, _returned(call(running, find_entry<mover_t(int32_t)>(program, "ana"), &given, 7)) && copy(running, program, &kept, given, &why) && assign(running, program, &kept, own) && assign(running, program, &kept, given));
    release_results(running);
    PYCO_SCRIPT_CHECK(context, same_text(text_of(kept.name.value()), "ana 7") && elements_of(kept.targets.value()).count == 2 && destroy(running, program, &kept) && text_of(kept.name.value()).length == 0);
    PYCO_SCRIPT_CHECK(context, is_one_type(program, type_spelled("mover"), type_spelled("main.mover")) && !is_one_type(program, type, type_spelled("[]mover")) && !is_one_type(program, type_spelled("nowhere"), type_spelled("nowhere")) && !is_one_type(nullptr, type, type));
    PYCO_SCRIPT_CHECK(context, !initialize(nullptr, &kept, &why) && same_text({.data = why.text, .length = why.length}, "there is no program: the compile gave none"));
    // Two results, and four.
    values_t<string_t, int32_t> two = {};
    values_t<int32_t, string_t, float32_t, bool> four = {};
    PYCO_SCRIPT_CHECK(context, (_returned(call(running, find_entry<values_t<string_t, int32_t>(int32_t)>(program, "two"), &two, 3)) && same_text(text_of(two.first), "n3") && two.second == 4));
    PYCO_SCRIPT_CHECK(context, (_returned(call(running, find_entry<values_t<int32_t, string_t, float32_t, bool>(int32_t)>(program, "four"), &four, 5)) && four.first == 5 && same_text(text_of(four.second), "m5") && four.third == 0.5f && four.fourth));
    // With options, and by an entry that wasn't found.
    call_options_t few = {};
    few.step_budget = 100;
    PYCO_SCRIPT_CHECK(context, call(running, few, find_entry<void()>(program, "steps")) == call_status_t::trapped && trap(running).kind == trap_kind_t::budget_exhausted && _returned(call(running, find_entry<void()>(program, "steps"))));
    PYCO_SCRIPT_CHECK(context, call(running, find_entry<void(int32_t)>(program, "not_there", &why), 3) == call_status_t::mismatched && why.length > 0);
    PYCO_SCRIPT_CHECK(context, destroy(running, program, &own) && destroy(running, program, &plain[0]) && destroy(running, program, type, &plain[1], sizeof(mover_t)) && assign(running, &name, {}));
    destroy(running);
    PYCO_SCRIPT_CHECK(context, core::live_count(&tracking) == 0 && core::error_count(&tracking) == 0);
    core::destroy(&tracking);
    destroy(program);
}
