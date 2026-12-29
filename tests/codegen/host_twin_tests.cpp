// tests/codegen/host_twin_tests.cpp - a host's functions in every place a script's stand (docs/language/20, "Host
// functions", plans/007-boundary 02): each program is made twice, once calling the host's functions and once a
// script's of the same names that do the same, and the two end alike at both levels, on every engine. Every type that
// crosses is met with a value from every place a value comes from, constants and live ones both.

#include "programs.h"

#include "differential/host_bridge.h"
#include "scalars/scalars.h"

#include <pyco-script/pyco_script.h>
#include <pyco-script/src/api/api.h>

#include <stdio.h>
#include <string.h>

using namespace pyco_script;

namespace
{
    enum class level_t : uint8_t
    {
        low = 1,
        high = 4,
    };

    struct spot_t
    {
        float32_t x;
        int32_t count;
    };

    // Holds what a script counts, and the host's own bytes nowhere.
    struct bag_t
    {
        string_t name;
        array_t<int32_t> items;
        optional_t<level_t> level;
    };

    struct thing_t
    {
        uint64_t bits;
    };

    // `[3]int`, which C++ passes by value and gives inside a struct alone.
    struct three_t
    {
        int32_t at[3];
    };

    // A type that crosses: its name in a function's, how a script writes it, a scalar's kind or a record's bytes, a
    // constant value of it, a live one of `n`, and whether the constant alone has the type, so a module's constant can
    // be made of it.
    struct crossing_t
    {
        const char *id;
        const char *script;
        value_type_t scalar;
        uint32_t size;
        const char *constant;
        const char *live;
        bool typed;
    };
} // namespace

template <> struct pyco_script::stands_for<three_t>
{
    using type = int32_t[3];
};

static constexpr crossing_t TYPES[] = {
    {"bool", "bool", value_type_t::boolean, 1, "true", "n > 2", true},
    {"int8", "int8", value_type_t::int8, 1, "int8(-5)", "int8(n)", true},
    {"int16", "int16", value_type_t::int16, 2, "int16(-300)", "int16(n)", true},
    {"int", "int", value_type_t::int32, 4, "7", "n + 40", true},
    {"int64", "int64", value_type_t::int64, 8, "int64(-9000000000)", "int64(n) * 9000000000", true},
    {"uint8", "uint8", value_type_t::uint8, 1, "uint8(200)", "uint8(n)", true},
    {"uint16", "uint16", value_type_t::uint16, 2, "uint16(60000)", "uint16(n)", true},
    {"uint32", "uint32", value_type_t::uint32, 4, "uint32(4000000000)", "uint32(n)", true},
    {"uint64", "uint64", value_type_t::uint64, 8, "uint64(12000000000)", "uint64(n)", true},
    {"float", "float", value_type_t::float32, 4, "1.5", "float(n) * 0.25", true},
    {"float64", "float64", value_type_t::float64, 8, "float64(2.25)", "float64(n) * 0.5", true},
    {"level", "probe.level", value_type_t::uint8, 1, "probe.level.high", "(if n > 2 then probe.level.high else probe.level.low)", true},
    {"thing", "probe.thing", value_type_t::uint64, 8, nullptr, "probe.thing{}", false},
    {"string", "string", value_type_t::none, sizeof(string_t), "\"abc\"", "\"n is {n}\"", true},
    {"vec2", "vec2", value_type_t::none, sizeof(vector2_t), "vec2(1.0, 2.0)", "vec2(float(n), 0.5)", true},
    {"vec3", "vec3", value_type_t::none, sizeof(vector3_t), "vec3(1.0, 2.0, 3.0)", "vec3(float(n), 0.5, 2.0)", true},
    {"vec4", "vec4", value_type_t::none, sizeof(vector4_t), "vec4(1.0, 2.0, 3.0, 4.0)", "vec4(float(n), 0.5, 2.0, 1.0)", true},
    {"mat3", "mat3", value_type_t::none, sizeof(matrix3_t), "mat3{}", "mat3(vec3(float(n), 0.0, 1.0), vec3(1.0, 2.0, 0.0), vec3(0.0, 0.0, 3.0))", true},
    {"spot", "probe.spot", value_type_t::none, sizeof(spot_t), "probe.spot { .x = 1.5, .count = 3 }", "probe.spot { .x = float(n), .count = n }", true},
    {"bag", "probe.bag", value_type_t::none, sizeof(bag_t), "probe.bag { .name = \"a bag\", .items = [1, 2], .level = probe.level.low }", "probe.bag { .name = \"bag {n}\", .items = [n, n + 1, n + 2] }", true},
    {"maybe_int", "?int", value_type_t::none, sizeof(optional_t<int32_t>), "5", "(if n > 90 then none else n + 1)", false},
    {"maybe_text", "?string", value_type_t::none, sizeof(optional_t<string_t>), "\"held\"", "\"held {n}\"", false},
    {"maybe_spot", "?probe.spot", value_type_t::none, sizeof(optional_t<spot_t>), "none", "probe.spot { .x = 0.5, .count = n }", false},
    {"three", "[3]int", value_type_t::none, sizeof(int32_t[3]), "[1, 2, 3]", "[n, n + 1, 9]", false},
    {"ints", "[]int", value_type_t::none, sizeof(array_t<int32_t>), "[1, 2, 3]", "[n, n + 1]", true},
    {"texts", "[]string", value_type_t::none, sizeof(array_t<string_t>), "[\"a\", \"b\"]", "[\"a\", \"n {n}\"]", true},
    {"spots", "[]probe.spot", value_type_t::none, sizeof(array_t<spot_t>), "[probe.spot { .x = 1.0, .count = 2 }]", "[probe.spot { .x = 1.0, .count = n }, probe.spot{}]", true},
    {"ages", "[string: int]", value_type_t::none, sizeof(map_t<string_t, int32_t>), "[\"ana\": 1, \"bo\": 2]", "[\"ana\": n, \"n {n}\": 2]", true},
};

// ---- the host ------------------------------------------------------------------------------------------------------

static value_t _given(host_call_t *call, uint32_t index, value_type_t type)
{
    return {.type = type, .as = argument(call, index, type)};
}

static void _give_int(host_call_t *call, int32_t number)
{
    give(call, 0, {.type = value_type_t::int32, .as = {.int32 = number}});
}

// `same(value T) T` and `seen(&value T) T`: what they are given.
static void _same(host_call_t *call, void *data)
{
    const crossing_t &type = *static_cast<const crossing_t *>(data);
    if (type.scalar != value_type_t::none)
    {
        give(call, 0, _given(call, 0, type.scalar));
        return;
    }
    const void *bytes = argument_bytes(call, 0, type.size);
    if (bytes != nullptr)
    {
        give_bytes(call, 0, bytes, type.size);
    }
}

// `swap(&mutable at T, value T) T`: gives what stood at `at`, and leaves `value` there.
static void _swap(host_call_t *call, void *data)
{
    const crossing_t &type = *static_cast<const crossing_t *>(data);
    if (type.scalar != value_type_t::none)
    {
        value_t value = _given(call, 1, type.scalar);
        give(call, 0, _given(call, 0, type.scalar));
        write(call, 0, value);
        return;
    }
    uint8_t held[2][128];
    for (uint32_t index = 0; index < 2; index++)
    {
        const void *bytes = argument_bytes(call, index, type.size);
        if (bytes == nullptr)
        {
            return;
        }
        memcpy(held[index], bytes, type.size);
    }
    give_bytes(call, 0, held[0], type.size); // before what it holds may be let go
    write_bytes(call, 0, held[1], type.size);
}

// `two(first T, count int, second T) (T, int)`: the second, and one more than the count.
static void _two(host_call_t *call, void *data)
{
    const crossing_t &type = *static_cast<const crossing_t *>(data);
    give(call, 1, {.type = value_type_t::int32, .as = {.int32 = argument(call, 1, value_type_t::int32).int32 + 1}});
    if (type.scalar != value_type_t::none)
    {
        give(call, 0, _given(call, 2, type.scalar));
        return;
    }
    uint8_t held[128];
    const void *bytes = argument_bytes(call, 2, type.size);
    if (bytes != nullptr)
    {
        memcpy(held, bytes, type.size);
        give_bytes(call, 0, held, type.size);
    }
}

static bool _add(module_t probe, const char *name, const crossing_t &type, const char *signature, void (*called)(host_call_t *call, void *function_data))
{
    char whole[48];
    char written[160];
    snprintf(whole, sizeof(whole), "%s_%s", name, type.id);
    // `$` is the type.
    uint32_t length = 0;
    for (const char *at = signature; *at != 0; at++)
    {
        length += static_cast<uint32_t>(snprintf(written + length, sizeof(written) - length, *at == '$' ? "%s" : "%.1s", *at == '$' ? type.script : at));
    }
    const function_row_t row = {.name = whole, .signature = written, .parameters = nullptr, .parameter_count = 0, .results = nullptr, .result_count = 0, .called = called, .function_data = const_cast<crossing_t *>(&type), .effect = effect_t::writes, .traps = nullptr, .trap_count = 0};
    return add_function(probe, &row);
}

// The same four as C++ functions, offered by a line each.
template <typename type> static type _typed_same(type value)
{
    return value;
}

template <typename type> static type _typed_seen(const type &value)
{
    return value;
}

template <typename type> static type _typed_swap(type &at, type value)
{
    type held = at;
    at = value;
    return held;
}

template <typename type> static values_t<type, int32_t> _typed_two(type, int32_t count, const type &second)
{
    return {.first = second, .second = count + 1};
}

template <typename type> static void _add_typed(module_t probe, const char *id)
{
    char names[4][48];
    snprintf(names[0], sizeof(names[0]), "same_%s", id);
    snprintf(names[1], sizeof(names[1]), "seen_%s", id);
    snprintf(names[2], sizeof(names[2]), "swap_%s", id);
    snprintf(names[3], sizeof(names[3]), "two_%s", id);
    PYCO_SCRIPT_UNUSED(add_function(probe, names[0], _typed_same<type>) && add_function(probe, names[1], _typed_seen<type>) && add_function(probe, names[2], _typed_swap<type>) &&
                       add_function(probe, names[3], _typed_two<type>)); // `is_valid` tells
}

// And what calls a function that its script gives it: once, by reference, writing, and again and again.
template <typename type> static type _typed_apply(host_call_t *call, entry_t<type(type)> called, type value)
{
    type given = {};
    PYCO_SCRIPT_UNUSED(pyco_script::call(context_of(call), called, &given, value)); // what it gave is told
    return given;
}

template <typename type> static type _typed_see(host_call_t *call, entry_t<type(const type &)> called, const type &value)
{
    type given = {};
    PYCO_SCRIPT_UNUSED(pyco_script::call(context_of(call), called, &given, value));
    return given;
}

template <typename type> static type _typed_change(host_call_t *call, entry_t<type(type &, type)> called, type &at, type value)
{
    type given = {};
    PYCO_SCRIPT_UNUSED(pyco_script::call(context_of(call), called, &given, at, value));
    return given;
}

template <typename type> static values_t<type, int32_t> _typed_repeat(host_call_t *call, entry_t<values_t<type, int32_t>(type, int32_t)> called, type value, int32_t times)
{
    values_t<type, int32_t> held = {.first = value, .second = 0};
    for (int32_t index = 0; index < times; index++)
    {
        values_t<type, int32_t> given = {};
        PYCO_SCRIPT_UNUSED(pyco_script::call(context_of(call), called, &given, held.first, held.second + index));
        held = given;
    }
    return held;
}

template <typename type> static void _add_given(module_t probe, const char *id)
{
    const function_options_t enters = {.effect = effect_t::may_call_script, .traps = {}};
    char names[4][48];
    snprintf(names[0], sizeof(names[0]), "apply_%s", id);
    snprintf(names[1], sizeof(names[1]), "see_%s", id);
    snprintf(names[2], sizeof(names[2]), "change_%s", id);
    snprintf(names[3], sizeof(names[3]), "repeat_%s", id);
    PYCO_SCRIPT_UNUSED(add_function(probe, names[0], _typed_apply<type>, enters) && add_function(probe, names[1], _typed_see<type>, enters) && add_function(probe, names[2], _typed_change<type>, enters) &&
                       add_function(probe, names[3], _typed_repeat<type>, enters)); // `is_valid` tells
}

template <typename type> static void _add_of(module_t probe, const char *id, bool given)
{
    _add_typed<type>(probe, id);
    if (given)
    {
        _add_given<type>(probe, id);
    }
}

static void _add_every_typed(module_t probe, bool given)
{
    _add_of<bool>(probe, "bool", given);
    _add_of<int8_t>(probe, "int8", given);
    _add_of<int16_t>(probe, "int16", given);
    _add_of<int32_t>(probe, "int", given);
    _add_of<int64_t>(probe, "int64", given);
    _add_of<uint8_t>(probe, "uint8", given);
    _add_of<uint16_t>(probe, "uint16", given);
    _add_of<uint32_t>(probe, "uint32", given);
    _add_of<uint64_t>(probe, "uint64", given);
    _add_of<float32_t>(probe, "float", given);
    _add_of<float64_t>(probe, "float64", given);
    _add_of<level_t>(probe, "level", given);
    _add_of<thing_t>(probe, "thing", given);
    _add_of<string_t>(probe, "string", given);
    _add_of<vector2_t>(probe, "vec2", given);
    _add_of<vector3_t>(probe, "vec3", given);
    _add_of<vector4_t>(probe, "vec4", given);
    _add_of<matrix3_t>(probe, "mat3", given);
    _add_of<spot_t>(probe, "spot", given);
    _add_of<bag_t>(probe, "bag", given);
    _add_of<optional_t<int32_t>>(probe, "maybe_int", given);
    _add_of<optional_t<string_t>>(probe, "maybe_text", given);
    _add_of<optional_t<spot_t>>(probe, "maybe_spot", given);
    _add_of<three_t>(probe, "three", given);
    _add_of<array_t<int32_t>>(probe, "ints", given);
    _add_of<array_t<string_t>>(probe, "texts", given);
    _add_of<array_t<spot_t>>(probe, "spots", given);
    _add_of<map_t<string_t, int32_t>>(probe, "ages", given);
}

static host_t *_probe(bool typed, bool given)
{
    host_t *host = create_host();
    module_t probe = add_module(host, "probe");
    add_enum<level_t>(probe, "level", {{"low", level_t::low}, {"high", level_t::high}});
    add_handle<thing_t>(probe, "thing");
    add_type(probe, "spot", {field("x", &spot_t::x), field("count", &spot_t::count)});
    add_type(probe, "bag", {field("name", &bag_t::name), field("items", &bag_t::items), field("level", &bag_t::level)});
    if (typed)
    {
        _add_every_typed(probe, given);
        return host;
    }
    for (const crossing_t &type : TYPES)
    {
        PYCO_SCRIPT_UNUSED(_add(probe, "same", type, "function(value $) $", _same) && _add(probe, "seen", type, "function(&value $) $", _same) && _add(probe, "swap", type, "function(&mutable at $, value $) $", _swap) &&
                           _add(probe, "two", type, "function(first $, count int, second $) ($, int)", _two)); // `is_valid` tells
    }
    return host;
}

static bool _give(bytecode::verified_program_t *program, void *user)
{
    return host::give_functions(program, static_cast<const host::declarations_t *>(user), nullptr);
}

// ---- the programs --------------------------------------------------------------------------------------------------

// Where a value comes from, an expression of `main`'s: `$C` the type's constant and `$L` its live value.
static constexpr const char *SOURCES[] = {
    "$C", "CONSTANT", "$L", "local", "held.value", "many[1]", "boxes[1].value", "make_$i(n)", "$Hsame_$i($L)", "parameter",
};

// `$T` the type, `$i` its name in a function's, `$H` what the functions' names have before them, `$X` the value and
// `$L` another of the type's.
static const char *const TEXT = R"(import probe

box_$i :: struct { value $T, tag int }

make_$i :: function(n int) $T { return $L }
fixed_$i :: function(n int) $T { return if n > 0 then make_$i(n) else make_$i(1) }
through_$i :: function(value $T) $T { return $Hsame_$i(value) }
by_reference_$i :: function(&value $T) $T { return $Hseen_$i(value) }
wrapped_$i :: function(value $T, there bool) [1]$T { return if there then [$Hsame_$i(value)] else [value] }
applied_$i :: function(called function($T) $T, value $T) $T { return called(value) }

uses :: function(parameter $T, n int) string {
    out := ""
    local := make_$i(n + 1)
    held := box_$i { .value = make_$i(n + 2), .tag = 1 }
    many := [make_$i(n), make_$i(n + 3)]
    boxes := [box_$i { .value = make_$i(1), .tag = n }, box_$i { .value = make_$i(n + 4), .tag = 2 }]
    out += "{$Hsame_$i($X)};"
    first := $Hsame_$i($X)
    out += "{first};"
    out += "{$Hsame_$i($Hsame_$i($X))};{through_$i($Hsame_$i($X))};"
    out += "{$Hseen_$i($X)};{by_reference_$i($X)};"
    out += "{wrapped_$i($X, n > 1)};{applied_$i($Hsame_$i, $X)};"
    made := box_$i { .value = $Hsame_$i($X), .tag = 3 }
    listed := [$Hsame_$i($X), make_$i(n)]
    named := ["one": $Hsame_$i($X)]
    out += "{made};{listed};{named};"
    chosen := if n > 1 then $Hsame_$i($X) else make_$i(n)
    out += "{chosen};"
    second, count := $Htwo_$i(make_$i(n), n, $X)
    out += "{second};{count};"
    spare := make_$i(n + 5)
    out += "{$Hswap_$i(&mutable spare, $X)};{spare};"
    out += "{$Hswap_$i(&mutable held.value, $X)};{held};"
    out += "{$Hswap_$i(&mutable many[0], $X)};{many};"
    out += "{$Hswap_$i(&mutable boxes[0].value, $X)};{boxes};"
    spare = $Hsame_$i($X)
    held.value = $Hsame_$i(spare)
    many[1] = $Hsame_$i(held.value)
    out += "{spare};{held};{many};"
    for round in 0 ..< 3 {
        spare = $Hsame_$i(make_$i(round))
        out += "{spare};"
    }
    $E
    return out
}

main :: function() string {
    return uses(make_$i(3), 5) + uses(make_$i(2), 1)
}
)";

// The same of what a host is given: `$Hx(f, ...)` is the host's call of a script's function, and `own_x` a script's
// that calls the same function the same way, in both programs, so every engine runs each function given itself too.
static const char *const GIVEN_TEXT = R"(import probe

box_$i :: struct { value $T, tag int }

make_$i :: function(n int) $T { return $L }
kept_$i :: function(value $T) $T { return value }
seen_by_$i :: function(&value $T) $T { return value }
left_$i :: function(&mutable at $T, value $T) $T {
    old := at
    at = value
    return old
}
counted_$i :: function(value $T, count int) ($T, int) { return value, count + 1 }
any_kept :: function[E](value E) E { return value }

own_apply_$i :: function(called function($T) $T, value $T) $T { return called(value) }
own_see_$i :: function(called function(&$T) $T, &value $T) $T { return called(value) }
own_change_$i :: function(called function(&mutable $T, $T) $T, &mutable at $T, value $T) $T { return called(&mutable at, value) }
own_repeat_$i :: function(called function($T, int) ($T, int), value $T, times int) ($T, int) {
    held := value
    count := 0
    for index in 0 ..< times {
        next, more := called(held, count + index)
        held = next
        count = more
    }
    return held, count
}

both_$i :: function(called function($T) $T, value $T) string {
    theirs := $Happly_$i(called, value)
    mine := own_apply_$i(called, value)
    return "{theirs};{mine};"
}
both_seen_$i :: function(called function(&$T) $T, &value $T) string {
    theirs := $Hsee_$i(called, value)
    mine := own_see_$i(called, value)
    return "{theirs};{mine};"
}
both_changed_$i :: function(called function(&mutable $T, $T) $T, at $T, value $T) string {
    first := at
    second := at
    theirs := $Hchange_$i(called, &mutable first, value)
    mine := own_change_$i(called, &mutable second, value)
    return "{theirs};{first};{mine};{second};"
}
both_repeated_$i :: function(called function($T, int) ($T, int), value $T, times int) string {
    theirs, count := $Hrepeat_$i(called, value, times)
    mine, other := own_repeat_$i(called, value, times)
    return "{theirs};{count};{mine};{other};"
}

uses :: function(parameter $T, n int) string {
    out := ""
    local := make_$i(n + 1)
    held := box_$i { .value = make_$i(n + 2), .tag = 1 }
    many := [make_$i(n), make_$i(n + 3)]
    boxes := [box_$i { .value = make_$i(1), .tag = n }, box_$i { .value = make_$i(n + 4), .tag = 2 }]
    fixed := [2]$T{}
    fixed[1] = $X
    named := ["one": make_$i(n), "two": kept_$i($X)]
    kept := kept_$i($X)
    plain := $Happly_$i(kept_$i, $X)
    theirs := $Happly_$i($Hsame_$i, $X)
    generic := $Happly_$i(any_kept[$T], $X)
    out += "{plain};{theirs};{generic};"
    captured := $Happly_$i(function(value $T) $T { return if n > 2 then kept else value }, $X)
    again := $Happly_$i(function(value $T) $T { return if n > 2 then value else kept }, make_$i(n + 6))
    out += "{captured};{again};{kept};"
    out += both_$i(function(value $T) $T { return if held.tag > 5 then value else held.value }, $X)
    out += both_$i(function(value $T) $T { return if many.length() > n then value else many[1] }, $X)
    out += both_$i(function(value $T) $T { return boxes[n % 2].value }, $X)
    out += both_$i(function(value $T) $T { return fixed[1] }, $X)
    out += both_$i(function(value $T) $T { return named["two"] ?? value }, $X)
    out += both_$i(function(value $T) $T { return $Happly_$i(function(inner $T) $T { return if n > 1 then kept else inner }, value) }, make_$i(n))
    out += both_$i(kept_$i, $X)
    out += both_seen_$i(seen_by_$i, $X)
    out += both_seen_$i(function(&value $T) $T { return if n > 1 then kept else value }, local)
    out += both_changed_$i(left_$i, make_$i(n + 7), $X)
    out += both_changed_$i(function(&mutable at $T, value $T) $T {
        old := at
        at = if n > 1 then kept else value
        return old
    }, make_$i(n + 7), $X)
    out += both_repeated_$i(counted_$i, $X, 3)
    out += both_repeated_$i(function(value $T, count int) ($T, int) { return if count % 2 == 0 then kept else value, count + held.tag + n }, make_$i(n), 3)
    spare := $Hchange_$i(left_$i, &mutable held.value, $X)
    out += "{spare};{held};"
    spare = $Hchange_$i(left_$i, &mutable many[0], $X)
    out += "{spare};{many};"
    for round in 0 ..< 3 {
        spare = $Happly_$i(function(value $T) $T { return if round > 1 then kept else value }, make_$i(round))
        out += "{spare};"
    }
    return "{out}{local}{boxes}{fixed}{named}"
}

main :: function() string {
    return uses(make_$i(3), 5) + uses(make_$i(2), 1)
}
)";
static const char *const GIVEN_TWIN_TEXT = R"(
same_$i :: function(value $T) $T { return value }
apply_$i :: function(called function($T) $T, value $T) $T { return called(value) }
see_$i :: function(called function(&$T) $T, &value $T) $T { return called(value) }
change_$i :: function(called function(&mutable $T, $T) $T, &mutable at $T, value $T) $T { return called(&mutable at, value) }
repeat_$i :: function(called function($T, int) ($T, int), value $T, times int) ($T, int) { return own_repeat_$i(called, value, times) }
)";

static const char *const CONSTANT_TEXT = "CONSTANT :: $C\n";
static const char *const EQUAL_TEXT = "out += \"{$Hsame_$i($X) == spare};{if $Hsame_$i(spare) == spare then 1 else 2};\"";
static const char *const TWIN_TEXT = R"(
same_$i :: function(value $T) $T { return value }
seen_$i :: function(&value $T) $T { return value }
swap_$i :: function(&mutable at $T, value $T) $T {
    old := at
    at = value
    return old
}
two_$i :: function(first $T, count int, second $T) ($T, int) { return second, count + 1 }
)";

// `text` written with each `$` letter's words, a word's own letters written in turn.
static bool _written(core::string_builder_t *out, const char *text, const crossing_t &type, const char *source, bool hosted)
{
    bool kept = true;
    for (const char *at = text; *at != 0 && kept; at++)
    {
        if (*at != '$')
        {
            kept = core::append_byte(out, *at);
            continue;
        }
        at++;
        kept = *at == 'T'   ? core::append(out, core::text(type.script))
               : *at == 'i' ? core::append(out, core::text(type.id))
               : *at == 'H' ? core::append(out, core::text(hosted ? "probe." : ""))
               : *at == 'L' ? core::append(out, core::text(type.live))
               : *at == 'C' ? core::append(out, core::text(type.constant))
               : *at == 'X' ? _written(out, source, type, source, hosted)
                            : *at == 'E' && _written(out, EQUAL_TEXT, type, source, hosted);
    }
    return kept;
}

// What `text`'s `main` gives on every engine at `level`, the engines held alike, into `out`; false, and said, when it
// can't be built or they part.
static bool _runs_with(test::context_t *context, const char *text, const host::declarations_t *host, uint32_t level, differential::compared_host_t *hosted, core::string_builder_t *out, const char *library = nullptr, ir::trap_t ends = ir::trap_t::none)
{
    built_program_t built = {};
    const ir_file_t files[2] = {{"main.pyco", text}, {"lib.pyco", library}};
    build_hosted(context->allocator, files, library != nullptr ? 2 : 1, host, &built);
    if (level == 1 && built.built)
    {
        optimize_program(&built);
    }
    core::string_builder_t difference = {.bytes = {.allocator = context->allocator}};
    interpreter::outcome_t outcome = {.allocator = context->allocator};
    bool alike = built.built && built.ir.entry >= 0;
    if (!alike)
    {
        PYCO_SCRIPT_UNUSED(listing(&built, &difference) && core::append(&difference, core::view(&built.violation)));
    }
    const interpreter::limits_t limits = {.recursion_limit = 64, .step_budget = 200000};
    bytecode::verified_program_t program = {};
    if (alike)
    {
        uint32_t entry = static_cast<uint32_t>(built.ir.entry);
        interpreter::ran_t ran = interpreter::ran_t::refused;
        alike = differential::interpret(context->allocator, &built.ir, &built.registry, entry, limits, hosted, &outcome, &ran, &difference, plain_forms(&built)) == differential::compared_t::alike && ran == interpreter::ran_t::ran &&
                differential::run_alike(context->allocator, &built.ir, &built.registry, entry, limits, &outcome, &program, &difference, nullptr, plain_forms(&built), hosted) == differential::compared_t::alike;
    }
    if (!alike || outcome.trap != ends)
    {
        printf("level %u, trap %u: %.*s\n%s\n", level, static_cast<uint32_t>(outcome.trap), static_cast<int>(difference.bytes.count), difference.bytes.data, text);
        alike = false;
    }
    alike = alike && core::append(out, {.data = reinterpret_cast<const char *>(outcome.text.data), .length = outcome.text.count});
    bytecode::destroy(&program);
    interpreter::destroy(&outcome);
    core::destroy(&difference.bytes);
    destroy(&built);
    return alike;
}

static bool _runs(test::context_t *context, const char *text, const host::declarations_t *host, uint32_t level, core::string_builder_t *out)
{
    differential::compared_host_t hosted = {.give = _give, .begin = nullptr, .alike = nullptr, .keep = nullptr, .as_kept = nullptr, .user = const_cast<host::declarations_t *>(host), .ends = {}};
    return _runs_with(context, text, host, level, &hosted, out);
}

static void _stand_where_a_scripts_do(test::context_t *context, bool typed, bool functions)
{
    host_t *host = _probe(typed, functions);
    text_t errors = host_errors(host);
    if (errors.length > 0)
    {
        printf("%.*s", static_cast<int>(errors.length), errors.data);
    }
    PYCO_SCRIPT_REQUIRE(context, is_valid(host));
    host::close(&host->registry);
    const host::declarations_t declared = host::declarations(&host->registry);
    uint32_t programs = 0;
    uint32_t apart = 0;
    for (const crossing_t &type : TYPES)
    {
        for (const char *source : SOURCES)
        {
            if ((type.constant == nullptr && source[1] == 'C') || (source[0] == 'C' && !type.typed))
            {
                continue;
            }
            core::string_builder_t texts[2] = {{.bytes = {.allocator = context->allocator}}, {.bytes = {.allocator = context->allocator}}};
            core::string_builder_t gives[4] = {{.bytes = {.allocator = context->allocator}}, {.bytes = {.allocator = context->allocator}}, {.bytes = {.allocator = context->allocator}}, {.bytes = {.allocator = context->allocator}}};
            bool held = true;
            for (uint32_t twin = 0; twin < 2 && held; twin++)
            {
                held = _written(&texts[twin], functions ? GIVEN_TEXT : TEXT, type, source, twin == 0) && (!type.typed || _written(&texts[twin], CONSTANT_TEXT, type, source, twin == 0)) && (twin == 0 || _written(&texts[twin], functions ? GIVEN_TWIN_TEXT : TWIN_TEXT, type, source, false)) && core::append_byte(&texts[twin], '\0');
                for (uint32_t level = 0; level < 2 && held; level++)
                {
                    held = _runs(context, texts[twin].bytes.data, &declared, level, &gives[2 * twin + level]);
                }
            }
            for (uint32_t other = 1; other < 4 && held; other++)
            {
                if (!core::equal(core::view(&gives[0]), core::view(&gives[other])) || gives[0].bytes.count == 0)
                {
                    printf("%s from `%s`: the host's program at O0 gives\n%.*s\nand %s\n%.*s\n%s\n", type.id, source, static_cast<int>(gives[0].bytes.count), gives[0].bytes.data, other == 1 ? "optimized" : other == 2 ? "its twin at O0" : "its twin optimized",
                           static_cast<int>(gives[other].bytes.count), gives[other].bytes.data, texts[0].bytes.data);
                    held = false;
                }
            }
            programs++;
            apart += held ? 0 : 1;
            for (core::string_builder_t &text : texts)
            {
                core::destroy(&text.bytes);
            }
            for (core::string_builder_t &given : gives)
            {
                core::destroy(&given.bytes);
            }
            if (apart > 3)
            {
                break;
            }
        }
    }
    printf("pyco-script-codegen-tests: a host's functions%s and their twins: %u programs, %u apart\n", functions ? " that take a script's" : typed ? ", offered by a line each," : "", programs, apart);
    PYCO_SCRIPT_CHECK(context, programs > 200 && apart == 0);
    destroy(host);
}

void a_hosts_functions_stand_where_a_scripts_do(test::context_t *context)
{
    _stand_where_a_scripts_do(context, false, false);
}

void a_hosts_typed_functions_stand_where_a_scripts_do(test::context_t *context)
{
    _stand_where_a_scripts_do(context, true, false);
}

void a_function_given_to_the_host_does_what_one_given_to_a_script_does(test::context_t *context)
{
    _stand_where_a_scripts_do(context, true, true);
}

// ---- events beside a function's calls (05-1) ------------------------------------------------------------------------

namespace
{
    // What a run's host was told: each call's and each event's place and value, in their order.
    struct heard_t
    {
        const host::declarations_t *host;
        core::string_builder_t runs[differential::HOSTED_RUNS];
        uint32_t begun;
        uint32_t run; // the last begun
    };

    // A function of the host's or an event of one type, which its `function_data` says.
    struct telling_t
    {
        const crossing_t *type;
        const char *kind;
    };
} // namespace

static void _append_number(core::string_builder_t *out, uint64_t number)
{
    char written[24];
    snprintf(written, sizeof(written), "%llx ", static_cast<unsigned long long>(number));
    PYCO_SCRIPT_UNUSED(core::append(out, core::text(written)));
}

static void _append_string(core::string_builder_t *out, const string_t &string)
{
    const text_t text = text_of(string);
    PYCO_SCRIPT_UNUSED(core::append(out, {.data = text.data, .length = text.length}) && core::append_byte(out, ' '));
}

static void _append_ints(core::string_builder_t *out, const array_t<int32_t> &items)
{
    const span_t<const int32_t> all = elements_of(items);
    _append_number(out, all.count);
    for (uint32_t index = 0; index < all.count; index++)
    {
        _append_number(out, static_cast<uint32_t>(all.first[index]));
    }
}

// A record's value by its parts, so nothing of its padding is read.
static void _append_record(core::string_builder_t *out, const crossing_t &type, const void *bytes)
{
    const char *const id = type.id;
    if (strcmp(id, "string") == 0)
    {
        _append_string(out, *static_cast<const string_t *>(bytes));
    }
    else if (strcmp(id, "bag") == 0)
    {
        const bag_t &bag = *static_cast<const bag_t *>(bytes);
        _append_string(out, bag.name);
        _append_ints(out, bag.items);
        _append_number(out, bag.level.present ? 1 + static_cast<uint64_t>(bag.level.held) : 0);
    }
    else if (strcmp(id, "maybe_text") == 0)
    {
        const optional_t<string_t> &maybe = *static_cast<const optional_t<string_t> *>(bytes);
        _append_number(out, maybe.present ? 1 : 0);
        _append_string(out, maybe.present ? maybe.held : string_t{});
    }
    else if (strcmp(id, "maybe_int") == 0)
    {
        const optional_t<int32_t> &maybe = *static_cast<const optional_t<int32_t> *>(bytes);
        _append_number(out, maybe.present ? 1 + static_cast<uint64_t>(static_cast<uint32_t>(maybe.held)) : 0);
    }
    else if (strcmp(id, "maybe_spot") == 0)
    {
        const optional_t<spot_t> &maybe = *static_cast<const optional_t<spot_t> *>(bytes);
        _append_number(out, maybe.present ? 1 + static_cast<uint64_t>(static_cast<uint32_t>(maybe.held.count)) : 0);
    }
    else if (strcmp(id, "ints") == 0)
    {
        _append_ints(out, *static_cast<const array_t<int32_t> *>(bytes));
    }
    else if (strcmp(id, "texts") == 0 || strcmp(id, "spots") == 0)
    {
        const array_t<string_t> &texts = *static_cast<const array_t<string_t> *>(bytes);
        const array_t<spot_t> &spots = *static_cast<const array_t<spot_t> *>(bytes);
        const uint32_t count = id[0] == 't' ? elements_of(texts).count : elements_of(spots).count;
        _append_number(out, count);
        for (uint32_t index = 0; index < count; index++)
        {
            id[0] == 't' ? _append_string(out, elements_of(texts).first[index]) : _append_number(out, static_cast<uint32_t>(elements_of(spots).first[index].count));
        }
    }
    else if (strcmp(id, "ages") == 0)
    {
        _append_number(out, entry_count(static_cast<const map_t<string_t, int32_t> *>(bytes)));
    }
    else
    {
        const uint8_t *const all = static_cast<const uint8_t *>(bytes); // components and elements side by side
        for (uint32_t index = 0; index < type.size; index++)
        {
            _append_number(out, all[index]);
        }
    }
}

static void _hears(host_call_t *call, void *data)
{
    const telling_t &telling = *static_cast<const telling_t *>(data);
    heard_t *heard = static_cast<heard_t *>(user_data(call));
    core::string_builder_t *out = &heard->runs[heard->run];
    PYCO_SCRIPT_UNUSED(core::append(out, core::text(telling.kind)) && core::append_byte(out, ' '));
    _append_number(out, static_cast<uint32_t>(argument(call, 1, value_type_t::int32).int32));
    if (telling.type->scalar != value_type_t::none)
    {
        _append_number(out, argument(call, 0, telling.type->scalar).uint64 & (telling.type->size == 8 ? UINT64_MAX : (uint64_t{1} << (8 * telling.type->size)) - 1));
    }
    else
    {
        _append_record(out, *telling.type, argument_bytes(call, 0, telling.type->size));
    }
    PYCO_SCRIPT_UNUSED(core::append_byte(out, '\n'));
}

static bool _give_heard(bytecode::verified_program_t *program, void *user)
{
    return host::give_functions(program, static_cast<heard_t *>(user)->host, nullptr);
}

static void *_begin_heard(void *user, uint32_t run)
{
    heard_t *heard = static_cast<heard_t *>(user);
    heard->begun = (run == 0 ? 0 : heard->begun) | 1u << run;
    heard->run = run;
    core::clear(&heard->runs[run].bytes);
    return heard;
}

static bool _heard_alike(void *user, core::string_builder_t *difference)
{
    const heard_t *heard = static_cast<const heard_t *>(user);
    for (uint32_t run = 1; run < differential::HOSTED_RUNS; run++)
    {
        if ((heard->begun & 1u << run) != 0 && !core::equal(core::view(&heard->runs[run]), core::view(&heard->runs[0])))
        {
            PYCO_SCRIPT_UNUSED(core::append(difference, core::text("run ")) && core::append_unsigned(difference, run) && core::append(difference, core::text(" told its host\n")) && core::append(difference, core::view(&heard->runs[run])) &&
                               core::append(difference, core::text("and the interpreter\n")) && core::append(difference, core::view(&heard->runs[0])));
            return false;
        }
    }
    return true;
}

// How many pairs a run told: a call and an event of one place and value, side by side, whichever came first; or
// UINT32_MAX where one has none.
static uint32_t _pairs_of(core::string_view_t told)
{
    uint32_t pairs = 0;
    uint32_t at = 0;
    while (at < told.length)
    {
        core::string_view_t lines[2] = {};
        for (core::string_view_t &line : lines)
        {
            uint32_t end = at;
            while (end < told.length && told.data[end] != '\n')
            {
                end++;
            }
            line = core::slice(told, at, end);
            at = end + 1;
        }
        const bool right = lines[0].length > 6 && lines[1].length > 6 && !core::equal(core::slice(lines[0], 0, 5), core::slice(lines[1], 0, 5)) && core::equal(core::slice(lines[0], 5, lines[0].length), core::slice(lines[1], 5, lines[1].length));
        if (!right)
        {
            return UINT32_MAX;
        }
        pairs++;
    }
    return pairs;
}

// Each place tells the host by `calls_$i` and by `event_$i`, both of a value from `$X`: as a statement, by a function
// that was given it by value and by `&`, in a loop, by an arm, in a `defer`, whose place is its block's end, in an
// inline function, and before a write of what was told. `$Z` is 0 where the program ends by a trap after them.
static const char *const EVENT_TEXT = R"(import probe

box_$i :: struct { value $T, tag int }

make_$i :: function(n int) $T { return $L }
told_$i :: function(value $T, place int) {
    $Hcalls_$i(value, place)
    emit $Hevent_$i(value, place)
}
by_reference_$i :: function(&value $T, place int) {
    emit $Hevent_$i(value, place)
    $Hcalls_$i(value, place)
}
applied :: function(work function(int), n int) { work(n) }

uses :: function(parameter $T, n int) string {
    local := make_$i(n + 1)
    held := box_$i { .value = make_$i(n + 2), .tag = 1 }
    many := [make_$i(n), make_$i(n + 3)]
    boxes := [box_$i { .value = make_$i(1), .tag = n }, box_$i { .value = make_$i(n + 4), .tag = 2 }]
    $Hcalls_$i($X, 1)
    emit $Hevent_$i($X, 1)
    told_$i($X, 2)
    by_reference_$i($X, 3)
    for round in 0 ..< 3 {
        if round == 1 { continue }
        emit $Hevent_$i(make_$i(round), 4 + round)
        $Hcalls_$i(make_$i(round), 4 + round)
    }
    match n % 2 {
        0 => emit $Hevent_$i($X, 7)
        _ => emit $Hevent_$i($X, 8)
    }
    match n % 2 {
        0 => $Hcalls_$i($X, 7)
        _ => $Hcalls_$i($X, 8)
    }
    {
        defer {
            $Hcalls_$i($X, 9)
            emit $Hevent_$i($X, 9)
        }
        defer { told_$i(local, 10) }
        $Hcalls_$i($X, 11)
        emit $Hevent_$i($X, 11)
    }
    applied(function(v int) {
        $Hcalls_$i(make_$i(v), 12)
        emit $Hevent_$i(make_$i(v), 12)
    }, n)
    spare := make_$i(n)
    spare = $X
    $Hcalls_$i(spare, 13)
    emit $Hevent_$i(spare, 13)
    spare = make_$i(n + 7)
    told_$i(spare, 14)
    return "{spare}{local}{held}{many}{boxes}"
}

main :: function() string {
    out := uses(make_$i(3), 5) + uses(make_$i(2), 4)
    ends := [$Z]
    if 6 / ends[0] > 0 { told_$i(make_$i(1), 15) }
    return out
}
)";

void an_event_is_told_as_a_functions_call_is(test::context_t *context)
{
    host_t *host = _probe(false, false);
    const module_t probe = {._host = host, ._index = 1}; // the first;
    static telling_t tellings[2 * PYCO_SCRIPT_COUNT_OF(TYPES)];
    for (uint32_t index = 0; index < 2 * PYCO_SCRIPT_COUNT_OF(TYPES); index++)
    {
        const crossing_t &type = TYPES[index / 2];
        char name[48];
        char signature[96];
        tellings[index] = {.type = &type, .kind = index % 2 == 0 ? "call" : "sent"};
        snprintf(name, sizeof(name), "%s_%s", index % 2 == 0 ? "calls" : "event", type.id);
        snprintf(signature, sizeof(signature), "function(value %s, place int)", type.script);
        const function_row_t row = {.name = name, .signature = signature, .parameters = nullptr, .parameter_count = 0, .results = nullptr, .result_count = 0, .called = _hears, .function_data = &tellings[index], .effect = effect_t::writes, .traps = nullptr, .trap_count = 0};
        const event_row_t event = {.name = name, .signature = signature, .parameters = nullptr, .parameter_count = 0, .received = _hears, .function_data = &tellings[index]};
        PYCO_SCRIPT_CHECK(context, index % 2 == 0 ? add_function(probe, &row) : add_event(probe, &event));
    }
    const text_t errors = host_errors(host);
    printf("%.*s", static_cast<int>(errors.length), errors.data);
    PYCO_SCRIPT_REQUIRE(context, is_valid(host));
    host::close(&host->registry);
    const host::declarations_t declared = host::declarations(&host->registry);
    uint32_t programs = 0;
    uint32_t apart = 0;
    for (uint32_t which = 0; which < PYCO_SCRIPT_COUNT_OF(TYPES) * PYCO_SCRIPT_COUNT_OF(SOURCES) && apart < 4; which++)
    {
        const crossing_t &type = TYPES[which / PYCO_SCRIPT_COUNT_OF(SOURCES)];
        const char *const source = SOURCES[which % PYCO_SCRIPT_COUNT_OF(SOURCES)];
        if ((type.constant == nullptr && source[1] == 'C') || (source[0] == 'C' && !type.typed))
        {
            continue;
        }
        for (uint32_t way = 0; way < 4; way++) // each level, ending whole and by a trap
        {
            core::string_builder_t text = {.bytes = {.allocator = context->allocator}};
            core::string_builder_t gives = {.bytes = {.allocator = context->allocator}};
            heard_t heard = {.host = &declared, .runs = {}, .begun = 0, .run = 0};
            for (core::string_builder_t &run : heard.runs)
            {
                run.bytes.allocator = context->allocator;
            }
            differential::compared_host_t hosted = {.give = _give_heard, .begin = _begin_heard, .alike = _heard_alike, .keep = nullptr, .as_kept = nullptr, .user = &heard, .ends = {}};
            const bool ends = way >= 2;
            char whole[4096];
            const char *place = strstr(EVENT_TEXT, "$Z");
            snprintf(whole, sizeof(whole), "%.*s%s%s", static_cast<int>(place - EVENT_TEXT), EVENT_TEXT, ends ? "0" : "2", place + 2);
            bool held = _written(&text, whole, type, source, true) && (!type.typed || _written(&text, CONSTANT_TEXT, type, source, true)) && core::append_byte(&text, '\0');
            held = held && _runs_with(context, text.bytes.data, &declared, way % 2, &hosted, &gives, nullptr, ends ? ir::trap_t::division_by_zero : ir::trap_t::none);
            const uint32_t pairs = held ? _pairs_of(core::view(&heard.runs[0])) : 0;
            const uint32_t wanted = 2 * 12 + (ends ? 0 : 1);
            if (!held || pairs != wanted)
            {
                printf("%s from `%s`, way %u: %u pairs of %u\n%.*s\n", type.id, source, way, pairs, wanted, static_cast<int>(heard.runs[0].bytes.count), heard.runs[0].bytes.data);
                apart++;
            }
            programs++;
            for (core::string_builder_t &run : heard.runs)
            {
                core::destroy(&run.bytes);
            }
            core::destroy(&gives.bytes);
            core::destroy(&text.bytes);
        }
    }
    printf("pyco-script-codegen-tests: events beside a function's calls: %u programs, %u apart\n", programs, apart);
    PYCO_SCRIPT_CHECK(context, programs > 800 && apart == 0);
    destroy(host);
}

// ---- N3 ------------------------------------------------------------------------------------------------------------

// `turned(&at spot) spot`: gives a first result, reads its argument again, and gives the one that is right.
static void _turned(host_call_t *call, void *)
{
    const spot_t wrong = {.x = -1.0f, .count = -1};
    give_bytes(call, 0, &wrong, sizeof(wrong));
    const void *at = argument_bytes(call, 0, sizeof(spot_t));
    if (at != nullptr)
    {
        spot_t read = {};
        memcpy(&read, at, sizeof(read));
        const spot_t turned = {.x = static_cast<float32_t>(read.count), .count = static_cast<int32_t>(read.x)};
        give_bytes(call, 0, &turned, sizeof(turned));
    }
}

void a_hosts_result_stands_apart_from_its_arguments(test::context_t *context)
{
    // N3: a result that goes where an argument stands is written once the function has returned, so what it reads of
    // its argument after giving a result is still the argument: a variable, a field, an element, and a property's
    // own way of it, at both levels on every engine.
    host_t *host = create_host();
    module_t probe = add_module(host, "probe");
    add_type(probe, "spot", {field("x", &spot_t::x), field("count", &spot_t::count)});
    const function_row_t row = {.name = "turned", .signature = "function(&at probe.spot) probe.spot", .parameters = nullptr, .parameter_count = 0, .results = nullptr, .result_count = 0, .called = _turned, .function_data = nullptr, .effect = effect_t::pure, .traps = nullptr, .trap_count = 0};
    PYCO_SCRIPT_REQUIRE(context, add_function(probe, &row) && is_valid(host));
    host::close(&host->registry);
    const host::declarations_t declared = host::declarations(&host->registry);
    static const char *const PROGRAM = R"pyco(import probe

row :: struct { at probe.spot }

main :: function() string {
    spot := probe.spot { .x = 3.0, .count = 7 }
    held := row { .at = spot }
    many := [spot, spot]
    spot = probe.turned(spot)
    held.at = probe.turned(held.at)
    many[1] = probe.turned(many[1])
    many[0] = probe.turned(many[1])
    return "{spot} {held.at} {many}"
}
)pyco";
    static const char *const WANTED = "probe.spot { .x = 7.0, .count = 3 } probe.spot { .x = 7.0, .count = 3 } [probe.spot { .x = 3.0, .count = 7 }, probe.spot { .x = 7.0, .count = 3 }]";
    for (uint32_t level = 0; level < 2; level++)
    {
        core::string_builder_t gives = {.bytes = {.allocator = context->allocator}};
        bool ran = _runs(context, PROGRAM, &declared, level, &gives);
        if (ran && !core::equal(core::view(&gives), core::text(WANTED)))
        {
            printf("level %u gives %.*s\n", level, static_cast<int>(gives.bytes.count), gives.bytes.data);
            ran = false;
        }
        PYCO_SCRIPT_CHECK(context, ran);
        core::destroy(&gives.bytes);
    }
    destroy(host);
}

// ---- properties against a script's own fields ----------------------------------------------------------------------

namespace
{
    struct object_t
    {
        int32_t value;
        vector3_t position;
        vector3_t velocity;
        spot_t spot;
        int32_t grid[3];
        matrix3_t basis;
        optional_t<int32_t> maybe;
        char name[512]; // the host's own copy of a string, its bytes and their count
        uint32_t name_length;
    };

    // What one run's host holds, and how often it was asked.
    struct world_t
    {
        object_t objects[16];
        uint32_t count;
        uint32_t gets;
        uint32_t sets;
    };

    struct worlds_t
    {
        const host::declarations_t *host;
        world_t runs[differential::HOSTED_RUNS];
        uint32_t begun;
    };

    struct property_case_t
    {
        const char *name;
        const char *type;
        uint32_t offset;
        uint32_t size; // 0 for the string
    };

    // A statement of a program, `$` the object it is of, and the gets and the sets it makes: 20's one of each for each
    // target, and a get for each read.
    struct statement_t
    {
        const char *text;
        uint32_t gets;
        uint32_t sets;
    };
} // namespace

static constexpr property_case_t PROPERTIES[] = {
    {"value", "int", __builtin_offsetof(object_t, value), sizeof(int32_t)},
    {"position", "vec3", __builtin_offsetof(object_t, position), sizeof(vector3_t)},
    {"velocity", "vec3", __builtin_offsetof(object_t, velocity), sizeof(vector3_t)},
    {"spot", "probe.spot", __builtin_offsetof(object_t, spot), sizeof(spot_t)},
    {"grid", "[3]int", __builtin_offsetof(object_t, grid), sizeof(int32_t[3])},
    {"basis", "mat3", __builtin_offsetof(object_t, basis), sizeof(matrix3_t)},
    {"maybe", "?int", __builtin_offsetof(object_t, maybe), sizeof(optional_t<int32_t>)},
    {"name", "string", 0, 0},
};

static constexpr statement_t STATEMENTS[] = {
    {"$.value = n + 1", 0, 1},
    {"$.value += n", 1, 1},
    {"$.value++", 1, 1},
    {"$.value--", 1, 1},
    {"$.value *= $.value % 5", 2, 1},
    {"$.value <<= 1", 1, 1},
    {"$.value, $.spot.count = $.spot.count, $.value", 3, 2},
    {"$.position = vec3(float(n), 1.0, 2.0)", 0, 1},
    {"$.position.x = 1.5", 1, 1},
    {"$.position.x, $.position.y = $.position.y, $.position.x", 4, 2},
    {"$.position.y += $.velocity.x + 0.5", 2, 1},
    {"$.position.z++", 1, 1},
    {"$.position.zx = vec2(4.0, 5.0)", 1, 1},
    {"$.position.xy *= 0.5", 1, 1},
    {"$.position *= 0.5", 1, 1},
    {"$.position += $.velocity", 2, 1},
    {"$.velocity = $.position * 0.25", 1, 1},
    {"$.velocity -= vec3(0.5)", 1, 1},
    {"$.spot = probe.spot { .x = float(n), .count = n }", 0, 1},
    {"$.spot.count--", 1, 1},
    {"$.spot.x += float($.spot.count)", 2, 1},
    {"$.grid[1] = n", 1, 1},
    {"$.grid[n % 3] += $.value % 100", 2, 1},
    {"$.grid[0]++", 1, 1},
    {"$.grid = [n, 2, 3]", 0, 1},
    {"$.grid[index(n)], $.value = $.value % 50, $.grid[2]", 3, 2},
    {"$.basis.c1 = $.position", 2, 1},
    {"$.basis.c0.y = 0.5", 1, 1},
    {"$.basis *= 0.5", 1, 1},
    {"$.maybe = none", 0, 1},
    {"$.maybe = $.value % 9", 1, 1},
    {"$.name = \"n{n}\"", 0, 1},
    {"$.name += \"x\"", 1, 1},
    {"$.name += \"{$.value % 7}\"", 2, 1},
    {"for each in $.grid { out += \"{each}-\" }", 1, 0},
    {"for &each in $.grid { out += \"{each}-\" }", 1, 0},
    {"if got := $.maybe { $.value = got } else { $.value = 0 }", 1, 1},
    {"out += \"{read($.position)}\"", 1, 0},
    {"defer { $.value = n }", 0, 1},
    {"out += \"{maybe_of($)?.position ?? vec3(0.0)}\"", 1, 0},
    {"out += \"{maybe_of($)?.name?.length() ?? -1}\"", 1, 0},
    {"out += \"{kept[1]?.name?.contains(touched(&mutable count)) ?? false}\"", 1, 0}, // read once, before its argument
};

static world_t *_world(host_call_t *call)
{
    return static_cast<world_t *>(user_data(call));
}

static object_t *_object(host_call_t *call)
{
    uint64_t bits = argument(call, 0, value_type_t::uint64).uint64;
    return &_world(call)->objects[bits % 16];
}

static void _make_object(host_call_t *call, void *)
{
    world_t *world = _world(call);
    uint32_t index = world->count++ % 16;
    object_t &made = world->objects[index];
    made = {};
    made.value = argument(call, 0, value_type_t::int32).int32;
    made.basis.columns[0].x = 1.0f;
    made.basis.columns[1].y = 1.0f;
    made.basis.columns[2].z = 1.0f;
    give(call, 0, {.type = value_type_t::uint64, .as = {.uint64 = index}});
}

static void _get(host_call_t *call, void *data)
{
    const property_case_t &property = *static_cast<const property_case_t *>(data);
    const object_t *object = _object(call);
    _world(call)->gets++;
    if (property.size == 0)
    {
        string_t name = {};
        if (make_text(call, {.data = object->name, .length = object->name_length}, &name))
        {
            give_bytes(call, 0, &name, sizeof(name));
        }
        return;
    }
    if (property.size == sizeof(int32_t))
    {
        give(call, 0, {.type = value_type_t::int32, .as = {.int32 = object->value}});
        return;
    }
    give_bytes(call, 0, reinterpret_cast<const uint8_t *>(object) + property.offset, property.size);
}

static void _set(host_call_t *call, void *data)
{
    const property_case_t &property = *static_cast<const property_case_t *>(data);
    object_t *object = _object(call);
    _world(call)->sets++;
    if (property.size == 0)
    {
        string_t name = {};
        memcpy(&name, argument_bytes(call, 1, sizeof(name)), sizeof(name));
        text_t text = text_of(name);
        object->name_length = text.length < sizeof(object->name) ? text.length : static_cast<uint32_t>(sizeof(object->name));
        if (object->name_length > 0)
        {
            memcpy(object->name, text.data, object->name_length);
        }
        return;
    }
    if (property.size == sizeof(int32_t))
    {
        object->value = argument(call, 1, value_type_t::int32).int32;
        return;
    }
    memcpy(reinterpret_cast<uint8_t *>(object) + property.offset, argument_bytes(call, 1, property.size), property.size);
}

static bool _give_worlds(bytecode::verified_program_t *program, void *user)
{
    return host::give_functions(program, static_cast<worlds_t *>(user)->host, nullptr);
}

static void *_begin_world(void *user, uint32_t run)
{
    worlds_t *worlds = static_cast<worlds_t *>(user);
    worlds->begun = (run == 0 ? 0 : worlds->begun) | 1u << run;
    worlds->runs[run] = {};
    return &worlds->runs[run];
}

static bool _worlds_alike(void *user, core::string_builder_t *difference)
{
    const worlds_t *worlds = static_cast<const worlds_t *>(user);
    for (uint32_t run = 1; run < differential::HOSTED_RUNS; run++)
    {
        const world_t &world = worlds->runs[run];
        if ((worlds->begun & 1u << run) != 0 && (world.gets != worlds->runs[0].gets || world.sets != worlds->runs[0].sets || world.count != worlds->runs[0].count))
        {
            PYCO_SCRIPT_UNUSED(core::append(difference, core::text("the host was asked otherwise in run ")) && core::append_unsigned(difference, run));
            return false;
        }
    }
    return true;
}

static host_t *_object_host()
{
    host_t *host = create_host();
    module_t probe = add_module(host, "probe");
    add_type(probe, "spot", {field("x", &spot_t::x), field("count", &spot_t::count)});
    add_handle<thing_t>(probe, "thing");
    function_row_t row = {.name = "make", .signature = "function(value int) probe.thing", .parameters = nullptr, .parameter_count = 0, .results = nullptr, .result_count = 0, .called = _make_object, .function_data = nullptr, .effect = effect_t::writes, .traps = nullptr, .trap_count = 0};
    add_function(probe, &row);
    for (const property_case_t &property : PROPERTIES)
    {
        char get[64];
        char set[80];
        snprintf(get, sizeof(get), "function(of probe.thing) %s", property.type);
        snprintf(set, sizeof(set), "function(of probe.thing, &to %s)", property.type);
        property_row_t made = {.name = property.name, .get = row, .set = row};
        made.get.signature = get;
        made.get.called = _get;
        made.get.function_data = const_cast<property_case_t *>(&property);
        made.get.effect = effect_t::reads;
        made.set.signature = set;
        made.set.called = _set;
        made.set.function_data = const_cast<property_case_t *>(&property);
        add_property(probe, &made);
    }
    return host;
}

void a_property_is_written_as_a_field_is(test::context_t *context)
{
    // 20's "Properties" and U7: statements drawn over a host's object, and over a struct of a script's own with a
    // field for each property, end alike at both levels on every engine; and the host is asked as often as the
    // statements say, one get and one set for each target. The object is met through a variable, a field, an element
    // and `this`.
    host_t *host = _object_host();
    text_t errors = host_errors(host);
    printf("%.*s", static_cast<int>(errors.length), errors.data);
    PYCO_SCRIPT_REQUIRE(context, is_valid(host));
    host::close(&host->registry);
    const host::declarations_t declared = host::declarations(&host->registry);
    test::random_t random = {.state = test::seed(context)};
    static const char *const PLACES[] = {"thing", "held.who", "many[1]", "rows[0].who", "this.who"};
    static const char *const SHOWN = "out += \"{$.value} {$.position} {$.velocity} {$.spot} {$.grid} {$.basis} {$.maybe ?? -1} {$.name};\"\n"; // eight gets
    static worlds_t worlds = {};
    worlds.host = &declared;
    uint32_t met[PYCO_SCRIPT_COUNT_OF(STATEMENTS)] = {};
    bool held = true;
    for (uint32_t program = 0; program < 60 && held; program++)
    {
        // The statements first, then each program's own words around them.
        core::string_builder_t bodies[2] = {{.bytes = {.allocator = context->allocator}}, {.bytes = {.allocator = context->allocator}}}; // `main`'s and the method's
        uint32_t gets = 0;
        uint32_t sets = 0;
        for (uint32_t at = 0; at < 14; at++)
        {
            uint32_t which = program * 14 + at < PYCO_SCRIPT_COUNT_OF(STATEMENTS) ? program * 14 + at : static_cast<uint32_t>(test::next(&random) % PYCO_SCRIPT_COUNT_OF(STATEMENTS));
            const char *place = PLACES[test::next(&random) % PYCO_SCRIPT_COUNT_OF(PLACES)];
            core::string_builder_t *body = &bodies[place[0] == 't' && place[2] == 'i' && place[3] == 's' ? 1 : 0];
            const char *texts[2] = {STATEMENTS[which].text, SHOWN};
            for (const char *text : texts)
            {
                for (const char *letter = text; *letter != 0; letter++)
                {
                    held = held && (*letter == '$' ? core::append(body, core::text(place)) : core::append_byte(body, *letter));
                }
                held = held && core::append_byte(body, '\n');
            }
            gets += STATEMENTS[which].gets + 8;
            sets += STATEMENTS[which].sets;
            met[which]++;
        }
        core::string_builder_t gives[4] = {{.bytes = {.allocator = context->allocator}}, {.bytes = {.allocator = context->allocator}}, {.bytes = {.allocator = context->allocator}}, {.bytes = {.allocator = context->allocator}}};
        core::string_builder_t text = {.bytes = {.allocator = context->allocator}};
        for (uint32_t twin = 0; twin < 2 && held; twin++)
        {
            core::clear(&text.bytes);
            held = core::append(&text, core::text("import probe\n\n")) &&
                   core::append(&text, core::text(twin == 0 ? "object :: probe.thing\n\nmake :: function(value int) object { return probe.make(value) }\n"
                                                            : "object :: struct { value int, position vec3, velocity vec3, spot probe.spot, grid [3]int, basis mat3, maybe ?int, name string }\n\n"
                                                              "make :: function(value int) object { return object { .value = value } }\n")) &&
                   core::append(&text, core::text("row :: struct { who object }\n\nread :: function(&at vec3) vec3 { return at * 2.0 }\nindex :: function(n int) int { return n % 3 }\n"
                                                  "maybe_of :: function(at object) ?object { return at }\ntouched :: function(&mutable count int) string {\n    count++\n    return \"x\"\n}\n\n"
                                                  "row.step :: mutable function(n int) string {\n    out := \"\"\n    count := 0\n    kept := [maybe_of(make(1)), maybe_of(make(8))]\n")) &&
                   core::append(&text, core::view(&bodies[1])) && core::append(&text, core::text("    return out\n}\n\nsteps :: function(n int) string {\n    out := \"\"\n    thing := make(n)\n    held := row { .who = make(2) }\n"
                                                                                                 "    many := [make(3), make(4)]\n    rows := [row { .who = make(5) }]\n    method := row { .who = make(6) }\n    count := 0\n    kept := [maybe_of(make(1)), maybe_of(make(8))]\n    out += method.step(n)\n")) &&
                   core::append(&text, core::view(&bodies[0])) && core::append(&text, core::text("    return out\n}\n\nmain :: function() string { return steps(7) }\n")) && core::append_byte(&text, '\0');
            for (uint32_t level = 0; level < 2 && held; level++)
            {
                differential::compared_host_t hosted = {.give = _give_worlds, .begin = _begin_world, .alike = _worlds_alike, .keep = nullptr, .as_kept = nullptr, .user = &worlds, .ends = {}};
                held = _runs_with(context, text.bytes.data, &declared, level, &hosted, &gives[2 * twin + level]);
                if (held && twin == 0 && (worlds.runs[2].gets != gets || worlds.runs[2].sets != sets))
                {
                    printf("level %u: %u gets and %u sets, where the statements make %u and %u\n%s\n", level, worlds.runs[2].gets, worlds.runs[2].sets, gets, sets, text.bytes.data);
                    held = false;
                }
            }
        }
        for (uint32_t other = 1; other < 4 && held; other++)
        {
            if (!core::equal(core::view(&gives[0]), core::view(&gives[other])))
            {
                printf("a property's program %u and %u:\n%.*s\n%.*s\n%s\n", 0u, other, static_cast<int>(gives[0].bytes.count), gives[0].bytes.data, static_cast<int>(gives[other].bytes.count), gives[other].bytes.data, text.bytes.data);
                held = false;
            }
        }
        for (core::string_builder_t &given : gives)
        {
            core::destroy(&given.bytes);
        }
        core::destroy(&text.bytes);
        core::destroy(&bodies[0].bytes);
        core::destroy(&bodies[1].bytes);
    }
    for (uint32_t which = 0; which < PYCO_SCRIPT_COUNT_OF(STATEMENTS); which++)
    {
        PYCO_SCRIPT_CHECK(context, !held || met[which] > 0);
    }
    PYCO_SCRIPT_CHECK(context, held);
    destroy(host);
}

// ---- behind an interface --------------------------------------------------------------------------------------------

// `spot.measured(&at spot, by int) int` and `thing.measured(of thing, by int) int`.
static void _measured(host_call_t *call, void *data)
{
    int32_t by = argument(call, 1, value_type_t::int32).int32;
    if (data != nullptr)
    {
        _give_int(call, static_cast<int32_t>(argument(call, 0, value_type_t::uint64).uint64) + by);
        return;
    }
    spot_t at = {};
    memcpy(&at, argument_bytes(call, 0, sizeof(at)), sizeof(at));
    _give_int(call, at.count * by + static_cast<int32_t>(at.x));
}

// `spot.grown(&mutable at spot, by int) spot`: gives what it was.
static void _grown(host_call_t *call, void *)
{
    int32_t by = argument(call, 1, value_type_t::int32).int32;
    spot_t *at = static_cast<spot_t *>(lent_bytes(call, 0, sizeof(spot_t)));
    spot_t before = *at;
    at->count += by;
    give_bytes(call, 0, &before, sizeof(before));
}

void a_hosts_methods_stand_behind_an_interface(test::context_t *context)
{
    // B7: a handle's method and a value type's, by `&` and by `&mutable`, each called through an interface value, a
    // table of its own, beside a script's; and a method of the host's by its own name.
    host_t *host = create_host();
    module_t probe = add_module(host, "probe");
    add_type(probe, "spot", {field("x", &spot_t::x), field("count", &spot_t::count)});
    add_handle<thing_t>(probe, "thing");
    function_row_t row = {.name = "measured", .signature = "function(&at probe.spot, times int) int", .parameters = nullptr, .parameter_count = 0, .results = nullptr, .result_count = 0, .called = _measured, .function_data = nullptr, .effect = effect_t::pure, .traps = nullptr, .trap_count = 0};
    bool offered = add_method(probe, &row);
    row.signature = "function(of probe.thing, times int) int";
    row.function_data = host;
    offered = add_method(probe, &row) && offered;
    row = {.name = "grown", .signature = "function(&mutable at probe.spot, times int) probe.spot", .parameters = nullptr, .parameter_count = 0, .results = nullptr, .result_count = 0, .called = _grown, .function_data = nullptr, .effect = effect_t::writes, .traps = nullptr, .trap_count = 0};
    offered = add_method(probe, &row) && offered;
    text_t errors = host_errors(host);
    printf("%.*s", static_cast<int>(errors.length), errors.data);
    PYCO_SCRIPT_REQUIRE(context, offered && is_valid(host));
    host::close(&host->registry);
    const host::declarations_t declared = host::declarations(&host->registry);
    static const char *const PROGRAM = R"pyco(import probe

measured :: interface { measured :: function(times int) int }
growing :: interface {
    measured :: function(times int) int,
    grown :: mutable function(times int) probe.spot,
}
own :: struct { count int }

own.measured :: function(times int) int { return this.count * times }

total :: function(items []measured) int {
    sum := 0
    for item in items {
        sum = sum * 100 + item.measured(3)
    }
    return sum
}

main :: function() string {
    spot := probe.spot { .x = 2.0, .count = 5 }
    held := growing(spot)
    before := held.grown(10)
    out := "{before} {held.measured(1)} {spot} {spot.grown(1)} {spot} {probe.thing{}.measured(7)} "
    return out + "{total([measured(spot), probe.thing{}, own { .count = 7 }])} {held.measured(3)}"
}
)pyco";
    static const char *const WANTED = "probe.spot { .x = 2.0, .count = 5 } 17 probe.spot { .x = 2.0, .count = 5 } probe.spot { .x = 2.0, .count = 5 } probe.spot { .x = 2.0, .count = 6 } 7 200321 47";
    for (uint32_t level = 0; level < 2; level++)
    {
        core::string_builder_t gives = {.bytes = {.allocator = context->allocator}};
        bool ran = _runs(context, PROGRAM, &declared, level, &gives);
        if (ran && !core::equal(core::view(&gives), core::text(WANTED)))
        {
            printf("level %u gives %.*s\n", level, static_cast<int>(gives.bytes.count), gives.bytes.data);
            ran = false;
        }
        PYCO_SCRIPT_CHECK(context, ran);
        core::destroy(&gives.bytes);
    }
    destroy(host);
}

// ---- how its names are reached --------------------------------------------------------------------------------------

// `twice(n int) int`, `thing_of(n int) thing` and the property `bits`, of `thing`.
static void _twice(host_call_t *call, void *)
{
    _give_int(call, argument(call, 0, value_type_t::int32).int32 * 2);
}

static void _thing_of(host_call_t *call, void *)
{
    give(call, 0, {.type = value_type_t::uint64, .as = {.uint64 = static_cast<uint64_t>(argument(call, 0, value_type_t::int32).int32)}});
}

static void _bits(host_call_t *call, void *)
{
    _give_int(call, static_cast<int32_t>(argument(call, 0, value_type_t::uint64).uint64));
}

void a_hosts_names_are_reached_in_every_way(test::context_t *context)
{
    // What a host's module declares, by the module's name, by another given it and by its own name, listed in the
    // import: a function called and as a value, a type in every place a type is written, a conversion to it, a
    // generic's argument, a constant, an enum's case; and a method and a property, whose names are the type's alone.
    host_t *host = create_host();
    module_t probe = add_module(host, "probe");
    add_enum<level_t>(probe, "level", {{"low", level_t::low}, {"high", level_t::high}});
    add_type(probe, "spot", {field("x", &spot_t::x), field("count", &spot_t::count)});
    add_handle<thing_t>(probe, "thing");
    bool offered = add_constant(probe, "LIMIT", 5);
    function_row_t row = {.name = "twice", .signature = "function(n int) int", .parameters = nullptr, .parameter_count = 0, .results = nullptr, .result_count = 0, .called = _twice, .function_data = nullptr, .effect = effect_t::pure, .traps = nullptr, .trap_count = 0};
    offered = add_function(probe, &row) && offered;
    row.name = "thing_of";
    row.signature = "function(n int) probe.thing";
    row.called = _thing_of;
    offered = add_function(probe, &row) && offered;
    row.name = "measured";
    row.signature = "function(&at probe.spot, times int) int";
    row.called = _measured;
    offered = add_method(probe, &row) && offered;
    property_row_t bits = {.name = "bits", .get = row, .set = {}};
    bits.get.signature = "function(of probe.thing) int";
    bits.get.called = _bits;
    offered = add_property(probe, &bits) && offered;
    text_t errors = host_errors(host);
    printf("%.*s", static_cast<int>(errors.length), errors.data);
    PYCO_SCRIPT_REQUIRE(context, offered && is_valid(host));
    host::close(&host->registry);
    const host::declarations_t declared = host::declarations(&host->registry);
    // `$` is what stands before each name of the module's.
    static const char *const PROGRAM = R"pyco(

measured :: interface { measured :: function(times int) int }
boxed[T] :: struct { held T, beside []T }
row :: struct { at $spot, who ?$thing, levels [$level: int] }
object :: $thing
mine :: distinct $spot
owned :: distinct $thing

TOP :: $LIMIT * 2
HIGH :: $level.high
START :: $spot { .x = 1.5, .count = $LIMIT }

apply :: function(how function(int) int, n int) int { return how(n) }
moved :: function(&mutable at $spot, more int) $spot {
    at.count += more
    return at
}
called :: function(at_level $level) string {
    return match at_level {
        .low => "low"
        .high => "high"
    }
}
first :: function[T](values []T) T { return values[0] }
bits_of :: function(made object) int { return made.bits }
mine.wide :: function() int { return $spot(this).count + $LIMIT }

main :: function() string {
    here := $spot { .x = 2.0, .count = 5 }
    before := moved(&mutable here, $twice(1))
    made := $thing_of(9)
    held := row { .at = here, .who = $thing_of($LIMIT), .levels = [$level.low: 1, HIGH: 2] }
    things := []$thing{}
    things.push($thing_of(3))
    things.push($thing{})
    inside := boxed[$spot] { .held = START, .beside = [here, $spot{}] }
    own := mine(here)
    kept := owned($thing_of(8))
    out := "{apply(function(n int) int { return $twice(n) + 1 }, 3)} {apply($twice, 4)} {here} {bits_of(made)} {held.at.measured(2)} {held.who?.bits ?? 0} {held.levels[$level.high] ?? 0} "
    out += "{before.count} {things.length()} {things[0].bits} {things[1] == $thing{}} {inside.held.count} {inside.beside[0].count} {first[$spot](inside.beside).measured(1)} "
    out += "{called($level.low)} {called(HIGH)} {called($level(4))} {TOP} {START.x} {own.wide()} {$spot(own).measured(3)} {$thing(kept).bits} {$twice($thing_of(2).bits)} "
    return out + "{measured($spot { .count = 4 }).measured($LIMIT)} {$spot { .x = 3.0 }.measured(1)}"
}
)pyco";
    static const char *const WANTED = "7 8 probe.spot { .x = 2.0, .count = 7 } 9 16 5 2 7 2 3 true 5 7 9 low high high 10 1.5 12 23 8 4 20 3";
    static const char *const WAYS[][2] = {
        {"import probe", "probe."},
        {"import probe as other", "other."},
        {"import probe { twice, thing_of, spot, thing, level, LIMIT }", ""},
    };
    for (const char *const(&way)[2] : WAYS)
    {
        core::string_builder_t text = {.bytes = {.allocator = context->allocator}};
        bool written = core::append(&text, core::text(way[0]));
        for (const char *at = PROGRAM; *at != 0 && written; at++)
        {
            written = *at == '$' ? core::append(&text, core::text(way[1])) : core::append_byte(&text, *at);
        }
        written = written && core::append_byte(&text, '\0');
        for (uint32_t level = 0; level < 2 && written; level++)
        {
            core::string_builder_t gives = {.bytes = {.allocator = context->allocator}};
            bool ran = _runs(context, text.bytes.data, &declared, level, &gives);
            if (ran && !core::equal(core::view(&gives), core::text(WANTED)))
            {
                printf("%s, level %u gives %.*s\n", way[0], level, static_cast<int>(gives.bytes.count), gives.bytes.data);
                ran = false;
            }
            PYCO_SCRIPT_CHECK(context, ran);
            core::destroy(&gives.bytes);
        }
        PYCO_SCRIPT_CHECK(context, written);
        core::destroy(&text.bytes);
    }
    destroy(host);
}

// ---- what a method is called on -------------------------------------------------------------------------------------

namespace
{
    // A type of the host's with methods: how its functions take it, a value of it holding `n`, a constant one, and the
    // same type as a script declares it, with the same methods.
    struct receiver_t
    {
        const char *type;
        const char *changes; // `mutable ` where its `changed` writes it
        const char *made;
        const char *constant;
        const char *twin;
    };

    // Its properties are a value of each.
    struct holder_t
    {
        uint64_t number;
    };
} // namespace

static constexpr receiver_t RECEIVERS[] = {
    {"spot", "mutable ", "$spot { .x = 0.5, .count = n }", "$spot { .count = 7 }",
     "spot :: struct { x float, count int }\nspot.read :: function(n int) int { return this.count * 10 + n }\nspot.changed :: mutable function(n int) int {\n    this.count += n\n    return this.count\n}\n"},
    {"bag", "mutable ", "$bag { .name = \"b{n}\", .items = [n, 1] }", "$bag { .name = \"abc\", .items = [5] }",
     "bag :: struct { name string, items []int, level ?$level }\nbag.read :: function(n int) int {\n    sum := this.name.length()\n    for item in this.items {\n        sum = sum * 3 + item\n    }\n    return sum * 10 + n\n}\n"
     "bag.changed :: mutable function(n int) int {\n    this.items.push(n)\n    return this.items.length()\n}\n"},
    {"thing", "", "$thing_of(n)", nullptr,
     "thing :: struct { bits int }\nthing.read :: function(n int) int { return this.bits * 10 + n }\nthing.changed :: function(n int) int { return this.bits + n }\nthing_of :: function(n int) thing { return thing { .bits = n } }\n"},
};

// Each place a method's value stands in, `$` before the module's names, `$T` the type, `$M` its `mutable`.
static const char *const RECEIVER_TEXT = R"(
row :: struct { at $T, tag int }
nested :: struct { row row, more []row }
seen :: interface { read :: function(n int) int }
both :: interface {
    read :: function(n int) int,
    changed :: $Mfunction(n int) int,
}
own :: distinct $T

make :: function(n int) $T { return $V }
maybe :: function(n int) ?$T { return if n > 1 then make(n) else none }
index :: function(n int) int { return n % 2 }
through :: function(&at $T, n int) int { return at.read(n) }
into :: function(&mutable at $T, n int) int { return at.changed(n) * 100 + at.read(n) }
valued :: function(at $T, n int) int { return at.read(n) }
across :: function(&mutable places span[$T], n int) int { return places[0].changed(n) * 100 + places[index(n)].read(n) }
called :: function(what function(int) int, n int) int { return what(n) }
reads :: function[X: seen](value X, n int) int { return value.read(n) }
changes :: function[X: both](&mutable value X, n int) int { return value.changed(n) * 100 + value.read(n) }
own.read_own :: function(n int) int { return $T(this).read(n) }
row.inside :: mutable function(n int) int { return this.at.changed(n) * 100 + this.at.read(n) }

main :: function() string {
    out := ""
    local := make(3)
    out += "variable {local.read(1)} {local.changed(2)} {local.read(local.read(4))}\n"
    held := row { .at = make(4), .tag = 1 }
    out += "field {held.at.read(1)} {held.at.changed(2)} {held.at.read(3)} {held.inside(1)}\n"
    deep := nested { .row = held, .more = [held, row { .at = make(5) }] }
    out += "path {deep.row.at.changed(2)} {deep.more[1].at.changed(3)} {deep.more[index(1)].at.read(index(3))} {deep.row.at.read(0)}\n"
    many := [make(6), make(7)]
    out += "element {many[0].read(1)} {many[1].changed(2)} {many[index(3)].read(index(1))} {many[index(2)].changed(many.length())}\n"
    out += "span {across(&mutable many, 3)} {across(&mutable many[1 ..< 2], 2)}\n"
    named := ["one": make(8)]
    out += "map {named["one"]?.read(1) ?? -1} {named["two"]?.read(1) ?? -1}\n"
    there := maybe(9)
    nothing := maybe(1)
    out += "step {there?.read(1) ?? -1} {there?.changed(2) ?? -1} {there?.read(3) ?? -1} {nothing?.read(1) ?? -1} {nothing?.changed(1) ?? -1} {maybe(4)?.read(1) ?? -1}\n"
    out += "result {make(5).read(1)} {maybe(5)?.read(2) ?? -1} {(nothing ?? make(6)).read(1)} {(if many.length() > 1 then make(2) else make(3)).read(1)}\n"
    out += "converted {$T(own(make(4))).read(3)} {own(local).read_own(2)}\n"
    n := 6
    out += "literal {($V).read(n)}\n"
    for item in many {
        out += "loop {item.read(1)} "
    }
    for &mutable item in many {
        out += "each {item.changed(1)} {item.read(2)} "
    }
    if found := there {
        out += "bound {found.read(1)}\n"
    }
    out += "passed {through(local, 1)} {into(&mutable local, 2)} {valued(local, 3)} {into(&mutable many[index(1)], 4)} {into(&mutable held.at, 5)}\n"
    out += "inside {called(function(m int) int { return local.read(m) }, 6)}\n"
    out += "constraint {reads(local, 1)} {changes(&mutable local, 2)} {reads(make(3), 1)}\n"
    first := seen(local)
    second := both(local)
    out += "interface {first.read(1)} {second.changed(2)} {second.read(3)} {local.read(4)} {seen(make(2)).read(5)}\n"
    list := [both(make(1)), local]
    out += "interfaces {list[0].changed(2)} {list[index(1)].read(3)} {list[1].changed(1)}\n"
    out += "property {$holder_of(3).$P.read(1)} {$holder_of(4).$P.read(2)}\n"$K
    return out
}
)";
static const char *const RECEIVER_CONSTANT = "\n    out += \"constant {START.read(1)} {START.read(index(3))}\\n\"";

static int32_t _bag_read(const bag_t *bag)
{
    uint32_t count = 0;
    const int32_t *items = static_cast<const int32_t *>(elements_of(&bag->items, &count));
    int32_t sum = static_cast<int32_t>(text_of(bag->name).length);
    for (uint32_t at = 0; at < count; at++)
    {
        sum = sum * 3 + items[at];
    }
    return sum;
}

static void _read(host_call_t *call, void *data)
{
    const receiver_t *of = static_cast<const receiver_t *>(data);
    int32_t n = argument(call, 1, value_type_t::int32).int32;
    int32_t held = 0;
    if (of == &RECEIVERS[0])
    {
        spot_t spot = {};
        memcpy(&spot, argument_bytes(call, 0, sizeof(spot)), sizeof(spot));
        held = spot.count;
    }
    else if (of == &RECEIVERS[1])
    {
        bag_t bag = {};
        memcpy(&bag, argument_bytes(call, 0, sizeof(bag)), sizeof(bag));
        held = _bag_read(&bag);
    }
    else
    {
        held = static_cast<int32_t>(argument(call, 0, value_type_t::uint64).uint64);
    }
    _give_int(call, held * 10 + n);
}

static host_type_t _numbers; // `[]int` of the host of the case below

static void _changed(host_call_t *call, void *data)
{
    const receiver_t *of = static_cast<const receiver_t *>(data);
    int32_t n = argument(call, 1, value_type_t::int32).int32;
    if (of == &RECEIVERS[0])
    {
        spot_t *spot = static_cast<spot_t *>(lent_bytes(call, 0, sizeof(spot_t)));
        spot->count += n;
        _give_int(call, spot->count);
        return;
    }
    if (of == &RECEIVERS[2])
    {
        _give_int(call, static_cast<int32_t>(argument(call, 0, value_type_t::uint64).uint64) + n);
        return;
    }
    bag_t bag = {};
    memcpy(&bag, argument_bytes(call, 0, sizeof(bag)), sizeof(bag));
    uint32_t count = 0;
    const int32_t *items = static_cast<const int32_t *>(elements_of(&bag.items, &count));
    int32_t numbers[32] = {};
    memcpy(numbers, items, count * sizeof(int32_t));
    numbers[count] = n;
    if (make_array(call, _numbers, numbers, count + 1, sizeof(int32_t), &bag.items))
    {
        write_bytes(call, 0, &bag, sizeof(bag));
        _give_int(call, static_cast<int32_t>(count + 1));
    }
}

// A holder's properties: a spot, a bag or a thing that holds the holder's number.
static void _held_receiver(host_call_t *call, void *data)
{
    const receiver_t *of = static_cast<const receiver_t *>(data);
    int32_t n = static_cast<int32_t>(argument(call, 0, value_type_t::uint64).uint64);
    if (of == &RECEIVERS[0])
    {
        const spot_t spot = {.x = 0.5f, .count = n};
        give_bytes(call, 0, &spot, sizeof(spot));
        return;
    }
    if (of == &RECEIVERS[2])
    {
        give(call, 0, {.type = value_type_t::uint64, .as = {.uint64 = static_cast<uint64_t>(n)}});
        return;
    }
    bag_t bag = {};
    const char name[2] = {'b', static_cast<char>('0' + n)};
    const int32_t numbers[] = {n, 1};
    if (make_text(call, {.data = name, .length = 2}, &bag.name) && make_array(call, _numbers, numbers, 2, sizeof(int32_t), &bag.items))
    {
        give_bytes(call, 0, &bag, sizeof(bag));
    }
}

static host_t *_receiver_host()
{
    host_t *host = create_host();
    module_t probe = add_module(host, "probe");
    add_enum<level_t>(probe, "level", {{"low", level_t::low}, {"high", level_t::high}});
    add_type(probe, "spot", {field("x", &spot_t::x), field("count", &spot_t::count)});
    add_type(probe, "bag", {field("name", &bag_t::name), field("items", &bag_t::items), field("level", &bag_t::level)});
    add_handle<thing_t>(probe, "thing");
    add_handle<holder_t>(probe, "holder");
    const shared_type_t numbers = {.text = "[]int", .form = shared_form_t::written, .length = 0, .identity = nullptr, .element = nullptr, .value = nullptr};
    _numbers = type_of(host, &numbers);
    function_row_t row = {.name = "thing_of", .signature = "function(n int) probe.thing", .parameters = nullptr, .parameter_count = 0, .results = nullptr, .result_count = 0, .called = _thing_of, .function_data = nullptr, .effect = effect_t::pure, .traps = nullptr, .trap_count = 0};
    add_function(probe, &row);
    row.name = "holder_of";
    row.signature = "function(n int) probe.holder";
    add_function(probe, &row);
    for (const receiver_t &receiver : RECEIVERS)
    {
        bool written = receiver.changes[0] != 0;
        char signature[2][80];
        snprintf(signature[0], sizeof(signature[0]), "function(%sat probe.%s, n int) int", written ? "&" : "", receiver.type);
        snprintf(signature[1], sizeof(signature[1]), "function(%sat probe.%s, n int) int", written ? "&mutable " : "", receiver.type);
        row.function_data = const_cast<receiver_t *>(&receiver);
        row.name = "read";
        row.signature = signature[0];
        row.called = _read;
        add_method(probe, &row);
        row.name = "changed";
        row.signature = signature[1];
        row.called = _changed;
        row.effect = effect_t::writes;
        add_method(probe, &row);
        row.effect = effect_t::reads;
        snprintf(signature[0], sizeof(signature[0]), "function(at probe.holder) probe.%s", receiver.type);
        char name[16];
        snprintf(name, sizeof(name), "the_%s", receiver.type);
        property_row_t property = {.name = name, .get = row, .set = {}};
        property.get.signature = signature[0];
        property.get.called = _held_receiver;
        add_property(probe, &property);
    }
    return host;
}

// `text` of `receiver` with each `$` letter's words, a word's own written in turn, and `probe.` for a `$` before a name
// where `hosted`.
static bool _written_receiver(core::string_builder_t *out, const char *text, const receiver_t &receiver, bool hosted)
{
    bool kept = true;
    for (const char *at = text; *at != 0 && kept; at++)
    {
        if (*at != '$')
        {
            kept = core::append_byte(out, *at);
            continue;
        }
        char letter = at[1];
        at += letter >= 'A' && letter <= 'Z' ? 1 : 0;
        kept = letter == 'T'   ? core::append(out, core::text(hosted ? "probe." : "")) && core::append(out, core::text(receiver.type))
               : letter == 'M' ? core::append(out, core::text(receiver.changes))
               : letter == 'V' ? _written_receiver(out, receiver.made, receiver, hosted)
               : letter == 'P' ? core::append(out, core::text("the_")) && core::append(out, core::text(receiver.type))
               : letter == 'K' ? receiver.constant == nullptr || core::append(out, core::text(RECEIVER_CONSTANT))
                               : core::append(out, core::text(hosted ? "probe." : ""));
    }
    return kept;
}

void a_hosts_method_is_called_on_what_a_scripts_is(test::context_t *context)
{
    // AQ712: a value type's methods, by `&` and by `&mutable`, of scalars and of what a script counts, and a handle's,
    // on a value from every place one stands: each program beside its twin, whose types and methods are the script's.
    host_t *host = _receiver_host();
    text_t errors = host_errors(host);
    printf("%.*s", static_cast<int>(errors.length), errors.data);
    PYCO_SCRIPT_REQUIRE(context, is_valid(host));
    host::close(&host->registry);
    const host::declarations_t declared = host::declarations(&host->registry);
    for (const receiver_t &receiver : RECEIVERS)
    {
        core::string_builder_t gives[4] = {{.bytes = {.allocator = context->allocator}}, {.bytes = {.allocator = context->allocator}}, {.bytes = {.allocator = context->allocator}}, {.bytes = {.allocator = context->allocator}}};
        bool held = true;
        for (uint32_t twin = 0; twin < 2 && held; twin++)
        {
            bool hosted = twin == 0;
            core::string_builder_t text = {.bytes = {.allocator = context->allocator}};
            held = core::append(&text, core::text("import probe\n\n")) && (hosted || core::append(&text, core::text("level :: enum { low, high }\n"))) && (hosted || _written_receiver(&text, receiver.twin, receiver, false));
            if (!hosted)
            {
                held = held && core::append(&text, core::text("holder :: struct { the_")) && core::append(&text, core::text(receiver.type)) && core::append_byte(&text, ' ') && core::append(&text, core::text(receiver.type)) &&
                       core::append(&text, core::text(" }\nholder_of :: function(n int) holder { return holder { .the_")) && core::append(&text, core::text(receiver.type)) && core::append(&text, core::text(" = make(n) } }\n"));
            }
            held = held && (receiver.constant == nullptr || (core::append(&text, core::text("START :: ")) && _written_receiver(&text, receiver.constant, receiver, hosted) && core::append_byte(&text, '\n'))) && _written_receiver(&text, RECEIVER_TEXT, receiver, hosted) &&
                   core::append_byte(&text, '\0');
            for (uint32_t level = 0; level < 2 && held; level++)
            {
                held = _runs(context, text.bytes.data, &declared, level, &gives[2 * twin + level]);
            }
            core::destroy(&text.bytes);
        }
        for (uint32_t other = 1; other < 4 && held; other++)
        {
            if (!core::equal(core::view(&gives[0]), core::view(&gives[other])) || gives[0].bytes.count < 200)
            {
                printf("%s: the host's at O0 gives\n%.*s\nand %s\n%.*s\n", receiver.type, static_cast<int>(gives[0].bytes.count), gives[0].bytes.data, other == 1 ? "optimized" : other == 2 ? "its twin at O0" : "its twin optimized",
                       static_cast<int>(gives[other].bytes.count), gives[other].bytes.data);
                held = false;
            }
        }
        PYCO_SCRIPT_CHECK(context, held);
        for (core::string_builder_t &given : gives)
        {
            core::destroy(&given.bytes);
        }
    }
    destroy(host);
}

// ---- a function as a value, by every name it has --------------------------------------------------------------------

namespace
{
    // A way a function is named: what the program imports for it, and the names of a key of a number, of a spot and of
    // a spot by `&`; whether a constant may call it; and whether its key is the number, not the number negated.
    struct named_t
    {
        const char *imports;
        const char *number;
        const char *spot;
        const char *reference;
        bool constant;
        bool rising;
    };
} // namespace

static void _negated(host_call_t *call, void *)
{
    _give_int(call, -argument(call, 0, value_type_t::int32).int32);
}

// `count_of(at spot) int` and `seen_count(&at spot) int`, the count negated.
static void _count_of(host_call_t *call, void *)
{
    spot_t at = {};
    memcpy(&at, argument_bytes(call, 0, sizeof(at)), sizeof(at));
    _give_int(call, -at.count);
}

void a_function_is_one_value_by_every_name(test::context_t *context)
{
    // AQ709, AQ717: a function passed as an argument, passed on, and as `sort_by`'s key over an array and a fixed
    // array, of numbers and of structs, by value and by `&`; in a function, a constant's run, a generic's instance and
    // a method behind an interface; by its own name, a listed one, a module's, a module's under another name, a host's
    // and an instance's, each in parentheses too. The answers are worked out, and no list begins as it ends.
    host_t *host = create_host();
    module_t probe = add_module(host, "probe");
    add_type(probe, "spot", {field("x", &spot_t::x), field("count", &spot_t::count)});
    function_row_t row = {.name = "negated", .signature = "function(n int) int", .parameters = nullptr, .parameter_count = 0, .results = nullptr, .result_count = 0, .called = _negated, .function_data = nullptr, .effect = effect_t::pure, .traps = nullptr, .trap_count = 0};
    bool offered = add_function(probe, &row);
    row.name = "count_of";
    row.signature = "function(at probe.spot) int";
    row.called = _count_of;
    offered = add_function(probe, &row) && offered;
    row.name = "seen_count";
    row.signature = "function(&at probe.spot) int";
    offered = add_function(probe, &row) && offered;
    PYCO_SCRIPT_REQUIRE(context, offered && is_valid(host));
    host::close(&host->registry);
    const host::declarations_t declared = host::declarations(&host->registry);
    static const char *const LIBRARY = R"pyco(import probe

export negated :: function(n int) int { return -n }
export count_of :: function(at probe.spot) int { return -at.count }
export seen_count :: function(&at probe.spot) int { return -at.count }
export same :: function[T](value T) T { return value }
)pyco";
    const named_t WAYS[] = {
        {"", "own_negated", "own_count_of", "own_seen_count", true, false},
        {"import lib { negated, count_of, seen_count }\n", "negated", "count_of", "seen_count", true, false},
        {"import lib\n", "lib.negated", "lib.count_of", "lib.seen_count", true, false},
        {"import lib as far\n", "far.negated", "far.count_of", "far.seen_count", true, false},
        {"", "probe.negated", "probe.count_of", "probe.seen_count", false, false},
        {"", "own_same[int]", "own_count_of", "own_seen_count", true, true},
        {"import lib { same }\n", "same[int]", "own_count_of", "own_seen_count", true, true},
        {"import lib\n", "lib.same[int]", "lib.count_of", "lib.seen_count", true, true},
        {"import lib as far\n", "far.same[int]", "far.count_of", "far.seen_count", true, true},
    };
    // `$N`, `$S` and `$R` the three names, `$C` whether the last lines run.
    static const char *const PROGRAM = R"pyco(
own_negated :: function(n int) int { return -n }
own_count_of :: function(at probe.spot) int { return -at.count }
own_seen_count :: function(&at probe.spot) int { return -at.count }
own_same :: function[T](value T) T { return value }

apply :: function(called function(int) int, n int) int { return called(n) }
passed_on :: function(called function(int) int, n int) int { return apply(called, n) + 100 }
sorted_with :: function(items []int, key function(int) int) []int {
    kept := items
    kept.sort_by(key)
    return kept
}
of_spot :: function(called function(probe.spot) int, at probe.spot) int { return called(at) }
by_spot :: function(called function(&probe.spot) int, &at probe.spot) int { return called(at) }
numbers :: function() string {
    items := [2, 3, 1, 4]
    items.sort_by($N)
    fixed := [3]int{}
    fixed[0] = 2
    fixed[1] = 9
    fixed[2] = 5
    fixed.sort_by($N)
    lists := [[1, 3, 2], [4, 6, 5]]
    lists[1].sort_by($N)
    return "{items} {fixed} {lists} {sorted_with([7, 9, 8], $N)} {apply($N, 4)} {passed_on($N, 5)}"
}
spots :: function() string {
    first := [probe.spot { .count = 1 }, probe.spot { .count = 3 }, probe.spot { .count = 2 }]
    second := first
    third := [2]probe.spot{}
    third[1].count = 7
    first.sort_by($S)
    second.sort_by($R)
    third.sort_by($R)
    return "{first[0].count}{first[1].count}{first[2].count} {second[0].count}{second[1].count}{second[2].count} {third[0].count} {of_spot($S, first[0])} {by_spot($R, first[1])}"
}
in_generic :: function[T](value T) int { return apply($N, 6) }
speaking :: interface { said :: function() string }
speaker :: struct { items []int }
speaker.said :: function() string {
    kept := this.items
    kept.sort_by($N)
    return "{kept} {apply($N, 8)}"
}
)pyco";
    static const char *const CONSTANTS = "NUMBERS :: numbers()\nmain :: function() string { return NUMBERS + \" \" + spots() + \" {in_generic(\"\")} \" + speaking(speaker { .items = [5, 6, 4] }).said() + (if numbers() == NUMBERS then \"\" else \" apart\") }\n";
    static const char *const LIVE = "main :: function() string { return numbers() + \" \" + spots() + \" {in_generic(\"\")} \" + speaking(speaker { .items = [5, 6, 4] }).said() }\n";
    static const char *const WANTED[2] = {"[4, 3, 2, 1] [9, 5, 2] [[1, 3, 2], [6, 5, 4]] [9, 8, 7] -4 95 321 321 7 -3 -2 -6 [6, 5, 4] -8", "[1, 2, 3, 4] [2, 5, 9] [[1, 3, 2], [4, 5, 6]] [7, 8, 9] 4 105 321 321 7 -3 -2 6 [4, 5, 6] 8"};
    uint32_t programs = 0;
    for (const named_t &way : WAYS)
    {
        for (uint32_t parenthesized = 0; parenthesized < 3; parenthesized++)
        {
            core::string_builder_t text = {.bytes = {.allocator = context->allocator}};
            bool written = core::append(&text, core::text("import probe\n")) && core::append(&text, core::text(way.imports));
            for (const char *at = PROGRAM; *at != 0 && written; at++)
            {
                if (*at != '$')
                {
                    written = core::append_byte(&text, *at);
                    continue;
                }
                at++;
                const char *name = *at == 'N' ? way.number : *at == 'S' ? way.spot : way.reference;
                written = core::append(&text, core::text(parenthesized == 0 ? "" : parenthesized == 1 ? "(" : "((")) && core::append(&text, core::text(name)) && core::append(&text, core::text(parenthesized == 0 ? "" : parenthesized == 1 ? ")" : "))"));
            }
            written = written && core::append(&text, core::text(way.constant ? CONSTANTS : LIVE)) && core::append_byte(&text, '\0');
            for (uint32_t level = 0; level < 2 && written; level++)
            {
                differential::compared_host_t hosted = {.give = _give, .begin = nullptr, .alike = nullptr, .keep = nullptr, .as_kept = nullptr, .user = const_cast<host::declarations_t *>(&declared), .ends = {}};
                core::string_builder_t gives = {.bytes = {.allocator = context->allocator}};
                bool ran = _runs_with(context, text.bytes.data, &declared, level, &hosted, &gives, way.imports[0] != 0 ? LIBRARY : nullptr);
                if (ran && !core::equal(core::view(&gives), core::text(WANTED[way.rising ? 1 : 0])))
                {
                    printf("%s in %u parentheses at level %u gives %.*s\n", way.number, parenthesized, level, static_cast<int>(gives.bytes.count), gives.bytes.data);
                    ran = false;
                }
                programs++;
                PYCO_SCRIPT_CHECK(context, ran);
                core::destroy(&gives.bytes);
            }
            PYCO_SCRIPT_CHECK(context, written);
            core::destroy(&text.bytes);
        }
    }
    printf("pyco-script-codegen-tests: a function by every name it has: %u programs\n", programs);
    destroy(host);
}

// ---- what its effect lets the optimizer do --------------------------------------------------------------------------

namespace
{
    // The calls of each run's host, in order: the function's number in the thousands and what it was given.
    struct called_t
    {
        const host::declarations_t *host;
        int32_t calls[differential::HOSTED_RUNS][64];
        uint32_t counts[differential::HOSTED_RUNS];
        uint32_t begun;
        uint32_t run; // the last begun
    };

    // A call a program makes, and whether it may go: its result unused, its function one that only reads or less, that
    // names no trap and gives no struct.
    struct expected_t
    {
        int32_t call;
        bool goes;
    };
} // namespace

static host_trap_t _effect_lost;

static void _called(host_call_t *call, int32_t number, int32_t given)
{
    called_t *called = static_cast<called_t *>(user_data(call));
    if (called->counts[called->run] < 64)
    {
        called->calls[called->run][called->counts[called->run]++] = number * 1000 + given;
    }
}

template <int32_t number> static int32_t _told(host_call_t *call, int32_t given)
{
    _called(call, number, given);
    return given * 10;
}

static spot_t _told_spot(host_call_t *call, int32_t given)
{
    _called(call, 5, given);
    return {.x = 1.0f, .count = given};
}

static void _told_nothing(host_call_t *call, int32_t given)
{
    _called(call, 6, given);
}

static values_t<int32_t, int32_t> _told_two(host_call_t *call, int32_t given)
{
    _called(call, 7, given);
    return {.first = given, .second = given * 10};
}

// One of each kind of parameter: what it is told is the sum of the numbers it is given, or a text's length.
static int32_t _told_span(host_call_t *call, span_t<const int32_t> numbers)
{
    int32_t sum = 0;
    for (uint32_t at = 0; at < numbers.count; at++)
    {
        sum += numbers.first[at];
    }
    _called(call, 10, sum);
    return sum * 10;
}

static int32_t _told_list(host_call_t *call, array_t<int32_t> numbers)
{
    _called(call, 11, static_cast<int32_t>(elements_of(numbers).count));
    return 0;
}

static int32_t _told_seen_list(host_call_t *call, const array_t<int32_t> &numbers)
{
    _called(call, 12, static_cast<int32_t>(elements_of(numbers).count));
    return 0;
}

static int32_t _told_map(host_call_t *call, const map_t<string_t, int32_t> &ages)
{
    _called(call, 13, static_cast<int32_t>(entry_count(&ages)));
    return 0;
}

static int32_t _told_seen_spot(host_call_t *call, const spot_t &spot)
{
    _called(call, 14, spot.count);
    return 0;
}

static int32_t _told_by_spot(host_call_t *call, spot_t spot)
{
    _called(call, 15, spot.count);
    return 0;
}

static int32_t _told_text(host_call_t *call, text_t text)
{
    _called(call, 16, static_cast<int32_t>(text.length));
    return 0;
}

static array_t<int32_t> _items_of(host_call_t *call, thing_t)
{
    _called(call, 17, 0);
    const int32_t items[] = {4, 5};
    array_t<int32_t> made = {};
    if (!make_array(call, items, 2, &made))
    {
        raise_out_of_memory(call);
    }
    return made;
}

static int32_t _raised(host_call_t *call, int32_t given)
{
    _called(call, 8, given);
    raise(call, _effect_lost);
    return 0;
}

static bool _give_called(bytecode::verified_program_t *program, void *user)
{
    return host::give_functions(program, static_cast<called_t *>(user)->host, nullptr);
}

static void *_begin_called(void *user, uint32_t run)
{
    called_t *called = static_cast<called_t *>(user);
    called->begun = (run == 0 ? 0 : called->begun) | 1u << run;
    called->counts[run] = 0;
    called->run = run;
    return called;
}

static bool _called_alike(void *user, core::string_builder_t *difference)
{
    const called_t *called = static_cast<const called_t *>(user);
    for (uint32_t run = 1; run < differential::HOSTED_RUNS; run++)
    {
        if ((called->begun & 1u << run) != 0 && (called->counts[run] != called->counts[0] || memcmp(called->calls[run], called->calls[0], called->counts[0] * sizeof(int32_t)) != 0))
        {
            PYCO_SCRIPT_UNUSED(core::append(difference, core::text("the host was called otherwise in run ")) && core::append_unsigned(difference, run));
            return false;
        }
    }
    return true;
}

void a_host_call_goes_only_where_its_effect_lets_it(test::context_t *context)
{
    // T1, N2 and Q5: over one level's code every engine makes the same calls in the same order; and the optimized
    // program's are the other's but for those that may go: none added, none moved, one that names a trap kept in its
    // place between two that write; with an argument of every kind, whose span goes with its call (AQ718).
    host_t *host = create_host();
    module_t probe = add_module(host, "probe");
    add_type(probe, "spot", {field("x", &spot_t::x), field("count", &spot_t::count)});
    _effect_lost = add_trap(probe, "lost");
    const span_t<const host_trap_t> lost = {.first = &_effect_lost, .count = 1, .stride = 0};
    bool offered = add_function(probe, "pure", _told<0>, {.effect = effect_t::pure, .traps = {}}) && add_function(probe, "reads", _told<1>, {.effect = effect_t::reads, .traps = {}}) && add_function(probe, "writes", _told<2>) &&
                   add_function(probe, "pure_raising", _told<3>, {.effect = effect_t::pure, .traps = lost}) && add_function(probe, "reads_raising", _told<4>, {.effect = effect_t::reads, .traps = lost}) &&
                   add_function(probe, "spot_of", _told_spot, {.effect = effect_t::pure, .traps = {}}) && add_function(probe, "nothing", _told_nothing, {.effect = effect_t::reads, .traps = {}}) &&
                   add_function(probe, "two", _told_two, {.effect = effect_t::pure, .traps = {}}) && add_function(probe, "raised", _raised, {.effect = effect_t::reads, .traps = lost}) &&
                   add_function(probe, "total", _told_span, {.effect = effect_t::reads, .traps = {}}) && add_function(probe, "listed", _told_list, {.effect = effect_t::reads, .traps = {}}) &&
                   add_function(probe, "seen_list", _told_seen_list, {.effect = effect_t::reads, .traps = {}}) && add_function(probe, "mapped", _told_map, {.effect = effect_t::pure, .traps = {}}) &&
                   add_function(probe, "seen_spot", _told_seen_spot, {.effect = effect_t::pure, .traps = {}}) && add_function(probe, "by_spot", _told_by_spot, {.effect = effect_t::pure, .traps = {}}) &&
                   add_function(probe, "lettered", _told_text, {.effect = effect_t::pure, .traps = {}}) && add_handle<thing_t>(probe, "thing") && add_property(probe, "items", _items_of);
    text_t errors = host_errors(host);
    printf("%.*s", static_cast<int>(errors.length), errors.data);
    PYCO_SCRIPT_REQUIRE(context, offered && is_valid(host));
    host::close(&host->registry);
    const host::declarations_t declared = host::declarations(&host->registry);
    static const char *const PROGRAMS[] = {R"pyco(import probe

main :: function() string {
    _ = probe.writes(1)
    _ = probe.pure(2)
    _ = probe.reads(3)
    _ = probe.writes(4)
    _ = probe.pure_raising(5)
    _ = probe.reads_raising(6)
    _ = probe.spot_of(7)
    probe.nothing(8)
    _, second := probe.two(9)
    _ = probe.two(10)
    _ = probe.pure(probe.writes(11))
    held := probe.pure(12)
    if probe.reads(14) > 3 {
        _ = probe.reads(probe.pure(15))
    }
    for index in 0 ..< 2 {
        _ = probe.reads(index)
        _ = probe.writes(index + 20)
    }
    return "{held} {second}"
}
)pyco",
                                           R"pyco(import probe

main :: function() string {
    _ = probe.writes(1)
    _ = probe.pure(2)
    _ = probe.raised(3)
    _ = probe.writes(4)
    return ""
}
)pyco",
                                           R"pyco(import probe

row :: struct { items []int }

passed_on :: function(&numbers span[int]) int {
    _ = probe.total(numbers)
    return probe.total(numbers[0 ..< 1])
}

main :: function() string {
    xs := [1, 2]
    fixed := [2]int{}
    fixed[0] = 5
    ages := ["a": 1, "b": 2]
    spot := probe.spot { .count = 4 }
    held := row { .items = [7] }
    thing := probe.thing{}
    _ = probe.total(xs)
    _ = probe.total(fixed)
    _ = probe.total([6, 8])
    _ = probe.total(held.items)
    _ = probe.total(thing.items)
    _ = probe.total(xs[0 ..< 1])
    _ = probe.pure(probe.total(xs))
    _ = probe.pure(probe.total(xs[1 ..< 2]))
    _ = probe.pure(probe.total(thing.items))
    _ = probe.listed(xs)
    _ = probe.seen_list(xs)
    _ = probe.mapped(ages)
    _ = probe.seen_spot(spot)
    _ = probe.by_spot(spot)
    _ = probe.lettered("n{xs[0]}")
    for index in 0 ..< 2 {
        _ = probe.total(xs)
        _ = probe.total([index])
        _ = probe.pure(probe.seen_spot(probe.spot { .count = index }))
    }
    total := 1
    total = probe.total(xs)
    total = 3
    used := probe.total(xs)
    return "{total} {used} {passed_on(xs)}"
}
)pyco"};
    static const expected_t WANTED[] = {{2001, false}, {2, true},   {1003, true}, {2004, false}, {3005, false}, {4006, false}, {5007, false}, {6008, true},  {7009, false},  {7010, true}, {2011, false},
                                        {110, true},   {12, false}, {1014, false}, {15, true},   {1150, true},  {1000, true},  {2020, false}, {1001, true}, {2021, false}};
    static const expected_t RAISED[] = {{2001, false}, {2, true}, {8003, false}};
    // A call that takes a slice stays, since the slice may trap; and a property's array is got, a struct as it lies.
    static const expected_t KINDS[] = {{10003, true}, {10005, true}, {10014, true}, {10007, true}, {17000, false}, {10009, true}, {10001, false}, {10003, true}, {30, true},     {10002, false}, {20, true},     {17000, false}, {10009, true}, {90, true},
                                       {11002, true}, {12002, true}, {13002, true}, {14004, true}, {15004, true},  {16002, true}, {10003, true},  {10000, true}, {14000, true},  {0, true},      {10003, true}, {10001, true},   {14001, true}, {0, true},
                                       {10003, true}, {10003, false}, {10003, true}, {10001, false}};
    const core::view_t<const expected_t> LOGS[] = {{.data = WANTED, .count = PYCO_SCRIPT_COUNT_OF(WANTED)}, {.data = RAISED, .count = PYCO_SCRIPT_COUNT_OF(RAISED)}, {.data = KINDS, .count = PYCO_SCRIPT_COUNT_OF(KINDS)}};
    static const char *const GIVEN[] = {"120 90", "", "3 30 10"};
    for (uint32_t which = 0; which < 3; which++)
    {
        const core::view_t<const expected_t> wanted = LOGS[which];
        for (uint32_t level = 0; level < 2; level++)
        {
            called_t called = {.host = &declared, .calls = {}, .counts = {}, .begun = 0, .run = 0};
            differential::compared_host_t hosted = {.give = _give_called, .begin = _begin_called, .alike = _called_alike, .keep = nullptr, .as_kept = nullptr, .user = &called, .ends = {}};
            core::string_builder_t gives = {.bytes = {.allocator = context->allocator}};
            bool held = _runs_with(context, PROGRAMS[which], &declared, level, &hosted, &gives, nullptr, which == 1 ? ir::trap_t::host_trap : ir::trap_t::none) && core::equal(core::view(&gives), core::text(GIVEN[which]));
            uint32_t made = 0;
            for (uint32_t at = 0; at < wanted.count && held; at++)
            {
                if (level == 1 && wanted.data[at].goes)
                {
                    continue;
                }
                held = made < called.counts[0] && called.calls[0][made] == wanted.data[at].call;
                made++;
            }
            held = held && made == called.counts[0];
            if (!held)
            {
                printf("program %u at level %u gives `%.*s` and calls", which, level, static_cast<int>(gives.bytes.count), gives.bytes.data);
                for (uint32_t at = 0; at < called.counts[0]; at++)
                {
                    printf(" %d", called.calls[0][at]);
                }
                printf("\n");
            }
            PYCO_SCRIPT_CHECK(context, held);
            core::destroy(&gives.bytes);
        }
    }
    destroy(host);
}
