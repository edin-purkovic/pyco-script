// tests/core/vector_tests.cpp - core's one routine of 15's vector operations (core/vectors.h, plans/005-data 08 R10):
// each operation on random components of each kind and count held to core's scalar evaluator component by component,
// its trap the first component's in order with nothing written; a destination that is a source or overlaps one (R11);
// a float vector's `==` by IEEE (R1); and a conversion's trap order (R3).

#include "cases.h"

#include <pyco-script/src/internal.h>

#include <stdio.h>
#include <string.h>

using namespace pyco_script;

using kind_t = core::scalar_kind_t;
using vector_operation_t = core::vector_operation_t;
using scalar_trap_t = core::scalar_trap_t;

constexpr uint64_t _UNTOUCHED = 0x5A5A5A5A5A5A5A5Aull; // a result's bits before a call, which a trap leaves
constexpr uint32_t _COUNTS[] = {2, 3, 4, 9, 16};
constexpr vector_operation_t _OPERATIONS[] = {vector_operation_t::add,           vector_operation_t::subtract,         vector_operation_t::multiply,
                                              vector_operation_t::divide,        vector_operation_t::remainder,        vector_operation_t::scale,
                                              vector_operation_t::divide_scalar, vector_operation_t::scalar_divide,    vector_operation_t::remainder_scalar,
                                              vector_operation_t::scalar_remainder, vector_operation_t::negate,        vector_operation_t::absolute,
                                              vector_operation_t::minimum,       vector_operation_t::maximum,          vector_operation_t::clamp,
                                              vector_operation_t::equal};

// A component's canonical bits: an int32 from a few edges or anywhere, sign-extended; a float32 from a few edges
// (zeros, NaN, infinities, the largest) or any bits.
static uint64_t _component(test::random_t *random, kind_t kind)
{
    if (kind == kind_t::int32)
    {
        static const int32_t EDGES[] = {0, 1, -1, 2, -2, INT32_MIN, INT32_MAX, 7, -7};
        int32_t value = test::below(random, 3) == 0 ? EDGES[test::below(random, PYCO_SCRIPT_COUNT_OF(EDGES))] : static_cast<int32_t>(test::next(random));
        return static_cast<uint64_t>(static_cast<int64_t>(value));
    }
    static const uint32_t EDGES[] = {0x00000000u, 0x80000000u, 0x7FC00000u, 0x7F800000u, 0xFF800000u, 0x7F7FFFFFu, 0x3F800000u, 0xBF800000u, 0x00000001u};
    return test::below(random, 3) == 0 ? EDGES[test::below(random, PYCO_SCRIPT_COUNT_OF(EDGES))] : static_cast<uint32_t>(test::next(random));
}

// Whether `bits` are a float32's NaN. 03: NaN bits are never observable, every operation that exposes them giving the
// canonical NaN, so a component's NaN is alike with any NaN (AQ299: on release the 9- and 16-component forms are
// vectorized with add and multiply commuted, so two NaN operands give the second's payload where the scalar gives
// the first's).
static bool _nan(kind_t kind, uint64_t bits)
{
    return kind == kind_t::float32 && (bits & 0x7F800000u) == 0x7F800000u && (bits & 0x007FFFFFu) != 0;
}

static bool _scalar_form(vector_operation_t operation)
{
    return operation == vector_operation_t::scale || operation == vector_operation_t::divide_scalar || operation == vector_operation_t::scalar_divide || operation == vector_operation_t::remainder_scalar ||
           operation == vector_operation_t::scalar_remainder;
}

static bool _unary(vector_operation_t operation)
{
    return operation == vector_operation_t::negate || operation == vector_operation_t::absolute;
}

static core::operation_t _scalar_operation(vector_operation_t operation)
{
    switch (operation)
    {
    case vector_operation_t::add:
        return core::operation_t::add;
    case vector_operation_t::subtract:
        return core::operation_t::subtract;
    case vector_operation_t::multiply:
    case vector_operation_t::scale:
        return core::operation_t::multiply;
    case vector_operation_t::divide:
    case vector_operation_t::divide_scalar:
    case vector_operation_t::scalar_divide:
        return core::operation_t::divide;
    case vector_operation_t::remainder:
    case vector_operation_t::remainder_scalar:
    case vector_operation_t::scalar_remainder:
        return core::operation_t::remainder;
    case vector_operation_t::negate:
        return core::operation_t::negate;
    case vector_operation_t::absolute:
        return core::operation_t::absolute;
    case vector_operation_t::minimum:
        return core::operation_t::minimum;
    case vector_operation_t::maximum:
        return core::operation_t::maximum;
    case vector_operation_t::clamp:
        return core::operation_t::clamp;
    case vector_operation_t::equal:
        return core::operation_t::equal;
    }
    return core::operation_t::add;
}

void vectors_compute_as_their_components_do(test::context_t *context)
{
    test::random_t random = {test::seed(context)};
    uint32_t rounds = test::iterations(context, 400);
    uint32_t checked = 0;
    for (uint32_t round = 0; round < rounds; round++)
    {
        kind_t kind = test::below(&random, 2) == 0 ? kind_t::int32 : kind_t::float32;
        uint32_t count = _COUNTS[test::below(&random, PYCO_SCRIPT_COUNT_OF(_COUNTS))];
        for (vector_operation_t operation : _OPERATIONS)
        {
            bool integer_only = operation == vector_operation_t::remainder || operation == vector_operation_t::remainder_scalar || operation == vector_operation_t::scalar_remainder;
            if (integer_only && kind != kind_t::int32)
            {
                continue;
            }
            uint64_t left[16] = {};
            uint64_t right[16] = {};
            uint64_t third[16] = {};
            for (uint32_t index = 0; index < count; index++)
            {
                left[index] = _component(&random, kind);
                right[index] = _component(&random, kind);
                third[index] = _component(&random, kind);
            }
            // What each component gives by the scalar evaluator, in order: the first trap the vector's.
            uint64_t expected[16] = {};
            scalar_trap_t expected_trap = scalar_trap_t::none;
            bool all_equal = true;
            for (uint32_t index = 0; index < count && expected_trap == scalar_trap_t::none; index++)
            {
                uint64_t operands[3] = {left[index], _scalar_form(operation) ? right[0] : right[index], third[index]};
                if (operation == vector_operation_t::scalar_divide || operation == vector_operation_t::scalar_remainder)
                {
                    operands[0] = right[0];
                    operands[1] = left[index];
                }
                uint32_t arity = _unary(operation) ? 1 : operation == vector_operation_t::clamp ? 3 : 2;
                uint64_t bits = 0;
                expected_trap = core::evaluate(_scalar_operation(operation), kind, kind, {operands, arity}, &bits);
                expected[index] = bits;
                all_equal = all_equal && bits != 0;
            }
            uint64_t result[16] = {};
            for (uint64_t &bits : result)
            {
                bits = _UNTOUCHED;
            }
            scalar_trap_t trap = core::evaluate_vector(operation, kind, left, right, operation == vector_operation_t::clamp ? third : nullptr, count, result);
            bool held = trap == expected_trap;
            if (held && operation == vector_operation_t::equal)
            {
                held = result[0] == (all_equal ? 1u : 0u);
            }
            for (uint32_t index = 0; held && operation != vector_operation_t::equal && index < count; index++)
            {
                uint64_t wanted = trap == scalar_trap_t::none ? expected[index] : _UNTOUCHED;
                held = result[index] == wanted || (trap == scalar_trap_t::none && _nan(kind, result[index]) && _nan(kind, wanted));
            }
            if (!held)
            {
                printf("vector operation %u on %u components of kind %u: trap %u, expected %u\n", static_cast<uint32_t>(operation), count, static_cast<uint32_t>(kind), static_cast<uint32_t>(trap), static_cast<uint32_t>(expected_trap));
            }
            PYCO_SCRIPT_CHECK(context, held);
            checked++;
        }
    }
    PYCO_SCRIPT_CHECK(context, checked > rounds * 10);
}

void a_vector_traps_at_its_first_component_and_writes_nothing(test::context_t *context)
{
    // x divides fine, y overflows (the minimum by -1), z divides by zero: the trap is y's, and nothing is written.
    int32_t left[3] = {6, INT32_MIN, 1};
    int32_t right[3] = {3, -1, 0};
    int32_t result[3] = {9, 9, 9};
    scalar_trap_t trap = core::vector_binary<int32_t, 3, vector_operation_t::divide>(left, right, result);
    PYCO_SCRIPT_CHECK(context, trap == scalar_trap_t::integer_overflow);
    PYCO_SCRIPT_CHECK(context, result[0] == 9 && result[1] == 9 && result[2] == 9);
    // Swapped, z's division by zero comes after y's overflow still: the order is the components'.
    int32_t later[3] = {6, 1, INT32_MIN};
    int32_t divisors[3] = {3, 0, -1};
    trap = core::vector_binary<int32_t, 3, vector_operation_t::divide>(later, divisors, result);
    PYCO_SCRIPT_CHECK(context, trap == scalar_trap_t::division_by_zero);
    // `-v` traps on the minimum, `abs` too; a scalar form traps per component.
    int32_t minimum[2] = {1, INT32_MIN};
    PYCO_SCRIPT_CHECK(context, (core::vector_unary<int32_t, 2, vector_operation_t::negate>(minimum, result)) == scalar_trap_t::integer_overflow);
    PYCO_SCRIPT_CHECK(context, (core::vector_unary<int32_t, 2, vector_operation_t::absolute>(minimum, result)) == scalar_trap_t::integer_overflow);
    PYCO_SCRIPT_CHECK(context, (core::vector_scalar<int32_t, 2, vector_operation_t::scalar_remainder>(minimum, 5, result)) == scalar_trap_t::none && result[0] == 0 && result[1] == 5);
    PYCO_SCRIPT_CHECK(context, result[2] == 9);
}

void a_vector_operation_reads_its_sources_before_it_writes(test::context_t *context)
{
    // R11: a destination that is a source, both sources the destination, and a destination one component into a
    // source, each as if the sources had been copied first.
    float v[4] = {1.0f, 2.0f, 3.0f, 4.0f};
    PYCO_SCRIPT_CHECK(context, (core::vector_binary<float, 4, vector_operation_t::add>(v, v, v)) == scalar_trap_t::none);
    PYCO_SCRIPT_CHECK(context, v[0] == 2.0f && v[1] == 4.0f && v[2] == 6.0f && v[3] == 8.0f);
    float w[5] = {1.0f, 2.0f, 3.0f, 4.0f, 5.0f};
    PYCO_SCRIPT_CHECK(context, (core::vector_scalar<float, 4, vector_operation_t::scale>(w, 10.0f, w + 1)) == scalar_trap_t::none);
    PYCO_SCRIPT_CHECK(context, w[0] == 1.0f && w[1] == 10.0f && w[2] == 20.0f && w[3] == 30.0f && w[4] == 40.0f);
    float u[5] = {1.0f, 2.0f, 3.0f, 4.0f, 5.0f};
    core::vector_clamp<float, 4>(u + 1, u, u, u);
    PYCO_SCRIPT_CHECK(context, u[0] == 1.0f && u[1] == 2.0f && u[2] == 3.0f && u[3] == 4.0f);
    // A swizzle its own source: `v = v.zyx` reads lanes 2, 1, 0 whole first, and `v.yx = v.xy` writes lane 1 the old
    // x and lane 0 the old y.
    float s[4] = {1.0f, 2.0f, 3.0f, 4.0f};
    core::vector_swizzle_read(s, 2u | 1u << 2, 3, s);
    PYCO_SCRIPT_CHECK(context, s[0] == 3.0f && s[1] == 2.0f && s[2] == 1.0f && s[3] == 4.0f);
    int32_t t[4] = {1, 2, 3, 4};
    core::vector_swizzle_write(t, 1u, 2, t);
    PYCO_SCRIPT_CHECK(context, t[0] == 2 && t[1] == 1 && t[2] == 3 && t[3] == 4);
}

void a_float_vectors_equality_is_ieee(test::context_t *context)
{
    // R1: -0.0 equals 0.0 though their bytes differ, and a NaN component makes `==` false though the bytes agree.
    float zeros[3] = {0.0f, -0.0f, 1.0f};
    float others[3] = {-0.0f, 0.0f, 1.0f};
    PYCO_SCRIPT_CHECK(context, (core::vector_equal<float, 3>(zeros, others)));
    uint32_t nan_bits = 0x7FC00000u;
    float nan = 0.0f;
    memcpy(&nan, &nan_bits, sizeof(nan));
    float with_nan[3] = {1.0f, nan, 1.0f};
    PYCO_SCRIPT_CHECK(context, !(core::vector_equal<float, 3>(with_nan, with_nan)));
    int32_t first[2] = {1, 2};
    int32_t second[2] = {1, 3};
    PYCO_SCRIPT_CHECK(context, !(core::vector_equal<int32_t, 2>(first, second)) && (core::vector_equal<int32_t, 2>(first, first)));
}

void vector_conversions_trap_in_order(test::context_t *context)
{
    // R3: a float vector to an integer one truncates each component, the first that cannot be held trapping, and
    // nothing written; an integer vector to a float one rounds to nearest and never traps.
    uint32_t nan_bits = 0x7FC00000u;
    float nan = 0.0f;
    memcpy(&nan, &nan_bits, sizeof(nan));
    float floats[3] = {1.5f, -2.5f, 3.0e9f};
    int32_t made[3] = {7, 7, 7};
    PYCO_SCRIPT_CHECK(context, (core::vector_convert<int32_t, float, 3>(floats, made)) == scalar_trap_t::conversion_out_of_range);
    PYCO_SCRIPT_CHECK(context, made[0] == 7 && made[1] == 7 && made[2] == 7);
    float held[3] = {1.5f, -2.5f, nan};
    PYCO_SCRIPT_CHECK(context, (core::vector_convert<int32_t, float, 3>(held, made)) == scalar_trap_t::conversion_out_of_range);
    float fine[2] = {1.5f, -2.5f};
    PYCO_SCRIPT_CHECK(context, (core::vector_convert<int32_t, float, 2>(fine, made)) == scalar_trap_t::none && made[0] == 1 && made[1] == -2);
    int32_t integers[2] = {16777217, -3};
    float rounded[2] = {};
    PYCO_SCRIPT_CHECK(context, (core::vector_convert<float, int32_t, 2>(integers, rounded)) == scalar_trap_t::none && rounded[0] == 16777216.0f && rounded[1] == -3.0f);
    // The run-time entry agrees with the templates on bits.
    uint64_t bits[2] = {core::bits_of(1.5f), core::bits_of(nan)};
    uint64_t out[2] = {_UNTOUCHED, _UNTOUCHED};
    PYCO_SCRIPT_CHECK(context, core::evaluate_vector_convert(kind_t::int32, kind_t::float32, bits, 2, out) == scalar_trap_t::conversion_out_of_range && out[0] == _UNTOUCHED);
}
