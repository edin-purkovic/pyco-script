// tests/core/lane_tests.cpp - a `float32`'s register worked on as two lanes (core/lanes.h, plans/008-speed 06 W14):
// each operation's whole register, its upper half 0, beside the scalar form's and core's scalar evaluator's, over both
// zeros, NaNs, infinities, subnormals, the ends of the range and drawn bits.

#include "cases.h"

#include <pyco-script/src/internal.h>

#include <stdio.h>
#include <string.h>

using namespace pyco_script;

using kind_t = core::scalar_kind_t;
using operation_t = core::operation_t;

// Both zeros, the least and the greatest subnormal, the least normal, 1.0, the greatest, both infinities, and NaNs of
// several payloads and either sign.
constexpr uint32_t _EDGES[] = {0x00000000u, 0x80000000u, 0x00000001u, 0x807FFFFFu, 0x00800000u, 0x80800000u, 0x3F800000u, 0xBF800000u, 0x3F000000u,
                               0x4B000001u, 0x7F7FFFFFu, 0xFF7FFFFFu, 0x7F800000u, 0xFF800000u, 0x7FC00000u, 0xFFC00000u, 0x7F800001u, 0xFFC12345u};

static bool _is_nan(uint64_t only)
{
    return (only & 0x7F800000u) == 0x7F800000u && (only & 0x007FFFFFu) != 0;
}

// Whether two registers are one: every bit of them, or a NaN in each with nothing above, whose payload no program sees
// (03).
static bool _alike(uint64_t one, uint64_t other)
{
    return one == other || (one >> 32 == 0 && other >> 32 == 0 && _is_nan(one) && _is_nan(other));
}

static uint64_t _drawn(test::random_t *random)
{
    return test::below(random, 3) == 0 ? _EDGES[test::below(random, PYCO_SCRIPT_COUNT_OF(_EDGES))] : static_cast<uint32_t>(test::next(random));
}

struct one_t
{
    const char *name;
    operation_t evaluated;
    uint64_t (*scalar)(uint64_t);
    uint64_t (*lanes)(uint64_t);
};

struct two_t
{
    const char *name;
    operation_t evaluated;
    uint64_t (*scalar)(uint64_t, uint64_t);
    uint64_t (*lanes)(uint64_t, uint64_t);
};

#if PYCO_SCRIPT_FLOAT_LANES
using lanes_t = core::float32_lanes_t;
#else
using lanes_t = core::float32_scalars_t;
#endif
using scalars_t = core::float32_scalars_t;

constexpr one_t _ONES[] = {
    {"-x", operation_t::negate, scalars_t::negate, lanes_t::negate},          {"abs", operation_t::absolute, scalars_t::absolute, lanes_t::absolute},
    {"sqrt", operation_t::math_sqrt, scalars_t::square_root, lanes_t::square_root}, {"floor", operation_t::math_floor, scalars_t::floor, lanes_t::floor},
    {"ceil", operation_t::math_ceil, scalars_t::ceil, lanes_t::ceil},         {"trunc", operation_t::math_trunc, scalars_t::trunc, lanes_t::trunc},
    {"round", operation_t::math_round, scalars_t::round, lanes_t::round},
};
constexpr two_t _TWOS[] = {
    {"+", operation_t::add, scalars_t::add, lanes_t::add},
    {"-", operation_t::subtract, scalars_t::subtract, lanes_t::subtract},
    {"*", operation_t::multiply, scalars_t::multiply, lanes_t::multiply},
    {"/", operation_t::divide, scalars_t::divide, lanes_t::divide},
    {"min", operation_t::minimum, scalars_t::minimum, lanes_t::minimum},
    {"max", operation_t::maximum, scalars_t::maximum, lanes_t::maximum},
};

static bool _one_holds(const one_t &one, uint64_t only)
{
    uint64_t expected = 0;
    const uint64_t operands[] = {only};
    const bool evaluated = core::evaluate(one.evaluated, kind_t::float32, kind_t::float32, {operands, 1}, &expected) == core::scalar_trap_t::none;
    const uint64_t scalar = one.scalar(only);
    const uint64_t lanes = one.lanes(only);
    const bool held = evaluated && _alike(scalar, expected) && _alike(lanes, expected);
    if (!held)
    {
        printf("%s of %08llx: %016llx, by one scalar %016llx, by lanes %016llx\n", one.name, static_cast<unsigned long long>(only), static_cast<unsigned long long>(expected), static_cast<unsigned long long>(scalar),
               static_cast<unsigned long long>(lanes));
    }
    return held;
}

static bool _two_hold(const two_t &two, uint64_t first, uint64_t second)
{
    uint64_t expected = 0;
    const uint64_t operands[] = {first, second};
    const bool evaluated = core::evaluate(two.evaluated, kind_t::float32, kind_t::float32, {operands, 2}, &expected) == core::scalar_trap_t::none;
    const uint64_t scalar = two.scalar(first, second);
    const uint64_t lanes = two.lanes(first, second);
    const bool held = evaluated && _alike(scalar, expected) && _alike(lanes, expected);
    if (!held)
    {
        printf("%08llx %s %08llx: %016llx, by one scalar %016llx, by lanes %016llx\n", static_cast<unsigned long long>(first), two.name, static_cast<unsigned long long>(second), static_cast<unsigned long long>(expected),
               static_cast<unsigned long long>(scalar), static_cast<unsigned long long>(lanes));
    }
    return held;
}

// `clamp`, as the VM's row makes it: the greater of the value and the low end, and the lesser of that and the high one.
static bool _clamp_holds(uint64_t value, uint64_t low, uint64_t high)
{
    uint64_t expected = 0;
    const uint64_t operands[] = {value, low, high};
    const bool evaluated = core::evaluate(operation_t::clamp, kind_t::float32, kind_t::float32, {operands, 3}, &expected) == core::scalar_trap_t::none;
    const uint64_t lanes = lanes_t::minimum(lanes_t::maximum(value, low), high);
    const bool held = evaluated && _alike(lanes, expected);
    if (!held)
    {
        printf("clamp of %08llx, %08llx, %08llx: %016llx, by lanes %016llx\n", static_cast<unsigned long long>(value), static_cast<unsigned long long>(low), static_cast<unsigned long long>(high),
               static_cast<unsigned long long>(expected), static_cast<unsigned long long>(lanes));
    }
    return held;
}

void a_floats_register_is_whole_by_lanes_as_by_one(test::context_t *context)
{
    test::random_t random = {test::seed(context)};
    const uint32_t rounds = test::iterations(context, 20000);
    uint32_t wrong = 0;
    for (const one_t &one : _ONES)
    {
        for (uint32_t edge : _EDGES)
        {
            wrong += _one_holds(one, edge) ? 0 : 1;
        }
        for (uint32_t round = 0; round < rounds; round++)
        {
            wrong += _one_holds(one, _drawn(&random)) ? 0 : 1;
        }
    }
    for (const two_t &two : _TWOS)
    {
        for (uint32_t first : _EDGES)
        {
            for (uint32_t second : _EDGES)
            {
                wrong += _two_hold(two, first, second) ? 0 : 1;
            }
        }
        for (uint32_t round = 0; round < rounds; round++)
        {
            const uint64_t first = _drawn(&random);
            wrong += _two_hold(two, first, _drawn(&random)) ? 0 : 1;
        }
    }
    for (uint32_t value : _EDGES)
    {
        for (uint32_t low : _EDGES)
        {
            for (uint32_t high : _EDGES)
            {
                wrong += _clamp_holds(value, low, high) ? 0 : 1;
            }
        }
    }
    for (uint32_t round = 0; round < rounds; round++)
    {
        const uint64_t value = _drawn(&random);
        const uint64_t low = _drawn(&random);
        wrong += _clamp_holds(value, low, _drawn(&random)) ? 0 : 1;
    }
    PYCO_SCRIPT_CHECK(context, wrong == 0);
}

// 15's `dot`, `length` and `distance` of `N` components, each a register, beside math.h's.
template <uint32_t N>
static bool _vectors_hold(const uint32_t *first, const uint32_t *second)
{
    const uint64_t scalar[] = {scalars_t::dot<N>(first, second), scalars_t::length<N>(first), scalars_t::distance<N>(first, second)};
    const uint64_t lanes[] = {lanes_t::dot<N>(first, second), lanes_t::length<N>(first), lanes_t::distance<N>(first, second)};
    const float32_t expected[] = {core::vector_dot<N>(first, second), core::vector_length<N>(first), core::vector_distance<N>(first, second)};
    bool held = true;
    for (uint32_t which = 0; which < 3; which++)
    {
        const uint64_t bits = core::to_bits(expected[which]);
        held = held && _alike(scalar[which], bits) && _alike(lanes[which], bits);
    }
    if (!held)
    {
        printf("a vec%u of %08x %08x and %08x %08x: by lanes %016llx, %016llx, %016llx\n", N, first[0], first[1], second[0], second[1], static_cast<unsigned long long>(lanes[0]), static_cast<unsigned long long>(lanes[1]),
               static_cast<unsigned long long>(lanes[2]));
    }
    return held;
}

void a_vectors_float_is_a_whole_register_by_lanes(test::context_t *context)
{
    test::random_t random = {test::seed(context)};
    const uint32_t rounds = test::iterations(context, 20000);
    uint32_t wrong = 0;
    for (uint32_t round = 0; round < rounds; round++)
    {
        uint32_t first[4] = {};
        uint32_t second[4] = {};
        for (uint32_t component = 0; component < 4; component++)
        {
            // Half the vectors of moderate numbers, whose sums round at each step.
            first[component] = round % 2 == 0 ? static_cast<uint32_t>(_drawn(&random)) : static_cast<uint32_t>(core::to_bits(static_cast<float32_t>(static_cast<int32_t>(test::below(&random, 200001)) - 100000) / 7.0f));
            second[component] = round % 2 == 0 ? static_cast<uint32_t>(_drawn(&random)) : static_cast<uint32_t>(core::to_bits(static_cast<float32_t>(static_cast<int32_t>(test::below(&random, 200001)) - 100000) / 3.0f));
        }
        wrong += _vectors_hold<2>(first, second) && _vectors_hold<3>(first, second) && _vectors_hold<4>(first, second) ? 0 : 1;
    }
    PYCO_SCRIPT_CHECK(context, wrong == 0);
}
