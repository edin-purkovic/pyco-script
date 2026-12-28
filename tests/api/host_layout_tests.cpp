// tests/api/host_layout_tests.cpp - a host's struct as its C++ lays it out (docs/language/20 "Host layouts",
// plans/007-boundary 01 Q9): each type a script shares beside each other, declared by pyco_script.h's typed forms, its
// size, its alignment and each field's place held to C++'s own `sizeof`, `alignof` and `offsetof`, and to what 06 works
// out for a script's struct of the same fields.

#include "cases.h"

#include <pyco-script/src/api/api.h>

#include <stdio.h>
#include <string.h>

using namespace pyco_script;

namespace
{
    enum class small_t : uint8_t
    {
        low,
        high,
    };

    enum class wide_t : int64_t
    {
        low,
        high,
    };

    struct handle_t
    {
        uint64_t bits;
    };

    struct nested_t
    {
        bool first;
        float64_t second;
    };

    struct alignas(16) aligned_t
    {
        float32_t held[4];
        bool changed;
    };

    template <typename a, typename b> struct two_t
    {
        a first;
        b second;
    };

    template <typename a, typename b> struct three_t
    {
        bool lead;
        a first;
        b second;
    };

    // What a base gives a struct that inherits it, two of them, neither at the other's place.
    struct mass_t
    {
        float32_t mass;
    };

    struct team_t
    {
        int32_t team;
    };

    struct derived_t : mass_t, team_t
    {
        float64_t speed;

        explicit derived_t(int32_t) // no default constructor
        {
        }
    };

    struct declaring_t
    {
        test::context_t *context;
        host_t *host;
        module_t types;
        uint32_t structs;
        uint32_t apart;
    };
} // namespace

// The last type declared, held to C++'s own figures for it and to 06's for its fields.
static void _held(declaring_t *declaring, bool taken, uint64_t size, uint64_t alignment, const uint64_t *offsets, uint32_t count, const char *what)
{
    const host::declarations_t declared = host::declarations(&declaring->host->registry);
    bool right = taken;
    if (taken)
    {
        const host::type_t &type = declared.types.data[declared.types.count - 1];
        bytecode::layout_t of[3] = {};
        uint64_t worked[3] = {};
        right = type.kind == host::type_kind_t::structure && type.count == count && type.size == size && type.alignment == alignment;
        for (uint32_t index = 0; index < count && right; index++)
        {
            const host::field_t &field = declared.fields.data[type.first + index];
            const host::type_t &held = declared.types.data[field.type];
            right = field.offset == offsets[index];
            of[index] = {.size = held.size, .alignment = held.alignment, .depth = held.depth};
        }
        const bytecode::layout_t laid = bytecode::lay_out({.data = of, .count = count}, worked);
        right = right && laid.size == size && laid.alignment == alignment;
        for (uint32_t index = 0; index < count && right; index++)
        {
            right = worked[index] == offsets[index];
        }
    }
    declaring->structs++;
    if (!right && declaring->apart++ < 8)
    {
        core::string_view_t said = api::view(host_errors(declaring->host));
        printf("apart: %s\n%.*s", what, static_cast<int>(said.length), said.data);
    }
}

template <typename a, typename b> static void _pair(declaring_t *declaring)
{
    using two = two_t<a, b>;
    using three = three_t<a, b>;
    char name[32];
    const uint64_t of_two[] = {offsetof(two, first), offsetof(two, second)};
    snprintf(name, sizeof(name), "made_%u", declaring->structs);
    _held(declaring, add_type(declaring->types, name, {field("first", &two::first), field("second", &two::second)}), sizeof(two), alignof(two), of_two, 2, typed::SPELLING<two>.text);
    const uint64_t of_three[] = {offsetof(three, lead), offsetof(three, first), offsetof(three, second)};
    snprintf(name, sizeof(name), "made_%u", declaring->structs);
    _held(declaring, add_type(declaring->types, name, {field("lead", &three::lead), field("first", &three::first), field("second", &three::second)}), sizeof(three), alignof(three), of_three, 3, typed::SPELLING<three>.text);
}

template <typename a, typename... all> static void _row(declaring_t *declaring)
{
    (_pair<a, all>(declaring), ...);
}

template <typename... all> static void _every(declaring_t *declaring)
{
    (_row<all, all...>(declaring), ...);
}

void a_hosts_types_are_laid_out_as_cpp_lays_them(test::context_t *context)
{
    host_t *host = create_host(context->allocator);
    PYCO_SCRIPT_REQUIRE(context, host != nullptr);
    declaring_t declaring = {.context = context, .host = host, .types = add_module(host, "types"), .structs = 0, .apart = 0};
    add_enum<small_t>(declaring.types, "small", {{"low", small_t::low}, {"high", small_t::high}});
    add_enum<wide_t>(declaring.types, "wide", {{"low", wide_t::low}, {"high", wide_t::high}});
    add_handle<handle_t>(declaring.types, "handle");
    add_type(declaring.types, "nested", {field("first", &nested_t::first), field("second", &nested_t::second)});
    add_type(declaring.types, "aligned", {field("held", &aligned_t::held), field("changed", &aligned_t::changed)});
    PYCO_SCRIPT_REQUIRE(context, is_valid(host));
    _every<bool, int16_t, uint8_t, int32_t, uint64_t, float32_t, float64_t, vector2_t, vector3_t, integer_vector4_t, matrix3_t, optional_t<bool>, optional_t<float64_t>, optional_t<vector3_t>, string_t, array_t<int32_t>, handle_t, small_t, wide_t, nested_t, aligned_t,
           bool[5], nested_t[2]>(&declaring);
    PYCO_SCRIPT_CHECK_EQUAL(context, declaring.structs, 2 * 23 * 23);
    PYCO_SCRIPT_CHECK_EQUAL(context, declaring.apart, 0);
    // A base's members among a derived struct's, each at its place in the whole.
    const derived_t shown(0);
    const unsigned char *start = reinterpret_cast<const unsigned char *>(&shown);
    const uint64_t of_derived[] = {static_cast<uint64_t>(reinterpret_cast<const unsigned char *>(&shown.mass) - start), static_cast<uint64_t>(reinterpret_cast<const unsigned char *>(&shown.team) - start),
                                   static_cast<uint64_t>(reinterpret_cast<const unsigned char *>(&shown.speed) - start)};
    _held(&declaring, add_type<derived_t>(declaring.types, "derived", {field("mass", &derived_t::mass), field("team", &derived_t::team), field("speed", &derived_t::speed)}), sizeof(derived_t), alignof(derived_t), of_derived, 3, "a derived struct");
    PYCO_SCRIPT_CHECK(context, declaring.apart == 0 && is_valid(host));
    destroy(host);
}
