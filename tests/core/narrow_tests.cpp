// tests/core/narrow_tests.cpp - a row of 8 or 16 bits worked on in 64 (core/narrow.h, plans/008-speed 06 W23): each
// operation's whole register, or its trap with the result unchanged, beside core's scalar evaluator's: over every pair
// of 8 bits, and over 16 bits' edges and drawn ones, a shift by every count from under 0 to past the width.

#include "cases.h"

#include <pyco-script/src/internal.h>

#include <stdio.h>

using namespace pyco_script;

using kind_t = core::scalar_kind_t;
using operation_t = core::operation_t;

struct narrow_kind_t
{
    const char *name;
    kind_t kind;
    core::narrow_t type;
    int64_t least;
    int64_t most;
};

constexpr narrow_kind_t _KINDS[] = {
    {"int8", kind_t::int8, {.above = 56, .is_unsigned = false}, INT8_MIN, INT8_MAX},
    {"uint8", kind_t::uint8, {.above = 56, .is_unsigned = true}, 0, UINT8_MAX},
    {"int16", kind_t::int16, {.above = 48, .is_unsigned = false}, INT16_MIN, INT16_MAX},
    {"uint16", kind_t::uint16, {.above = 48, .is_unsigned = true}, 0, UINT16_MAX},
};

enum class takes_t : uint8_t
{
    two,
    count,        // the second a shift's count of 64 bits
    one,
    one_signed,   // and only a type with a sign
    one_unsigned, // and only one without
};

struct narrow_case_t
{
    const char *name;
    operation_t operation;
    takes_t takes;
    core::scalar_trap_t (*narrow)(core::narrow_t, int64_t, int64_t, uint64_t *);
};

template <operation_t E>
static core::scalar_trap_t _narrow(core::narrow_t type, int64_t first, int64_t other, uint64_t *result)
{
    return core::narrow<E>(type, first, other, result);
}

constexpr narrow_case_t _CASES[] = {
    {"+", operation_t::add, takes_t::two, _narrow<operation_t::add>},
    {"-", operation_t::subtract, takes_t::two, _narrow<operation_t::subtract>},
    {"*", operation_t::multiply, takes_t::two, _narrow<operation_t::multiply>},
    {"/", operation_t::divide, takes_t::two, _narrow<operation_t::divide>},
    {"%", operation_t::remainder, takes_t::two, _narrow<operation_t::remainder>},
    {"wrapping_add", operation_t::wrapping_add, takes_t::two, _narrow<operation_t::wrapping_add>},
    {"wrapping_subtract", operation_t::wrapping_subtract, takes_t::two, _narrow<operation_t::wrapping_subtract>},
    {"wrapping_multiply", operation_t::wrapping_multiply, takes_t::two, _narrow<operation_t::wrapping_multiply>},
    {"<<", operation_t::shift_left, takes_t::count, _narrow<operation_t::shift_left>},
    {">>", operation_t::shift_right, takes_t::count, _narrow<operation_t::shift_right>},
    {"wrapping_negate", operation_t::wrapping_negate, takes_t::one, _narrow<operation_t::wrapping_negate>},
    {"negate", operation_t::negate, takes_t::one_signed, _narrow<operation_t::negate>},
    {"abs", operation_t::absolute, takes_t::one_signed, _narrow<operation_t::absolute>},
    {"~", operation_t::bit_not, takes_t::one_unsigned, _narrow<operation_t::bit_not>},
};

// A register that no result of the four types gives, to see that a trap leaves it.
constexpr uint64_t _UNTOUCHED = 0x0123456789ABCDEFu;

static bool _holds(const narrow_case_t &row, const narrow_kind_t &of, int64_t first, int64_t other)
{
    uint64_t expected = _UNTOUCHED;
    uint64_t made = _UNTOUCHED;
    const uint64_t operands[] = {static_cast<uint64_t>(first), static_cast<uint64_t>(other)};
    const uint32_t count = row.takes == takes_t::two || row.takes == takes_t::count ? 2 : 1;
    const core::scalar_trap_t trap = core::evaluate(row.operation, of.kind, row.takes == takes_t::count ? kind_t::int64 : of.kind, {operands, count}, &expected);
    const core::scalar_trap_t ended = row.narrow(of.type, first, other, &made);
    const bool held = ended == trap && made == expected && (trap == core::scalar_trap_t::none || made == _UNTOUCHED);
    if (!held)
    {
        printf("%s: %lld %s %lld: %016llx and trap %u, by the evaluator %016llx and trap %u\n", of.name, static_cast<long long>(first), row.name, static_cast<long long>(other),
               static_cast<unsigned long long>(made), static_cast<uint32_t>(ended), static_cast<unsigned long long>(expected), static_cast<uint32_t>(trap));
    }
    return held;
}

static bool _takes_kind(const narrow_case_t &row, const narrow_kind_t &of)
{
    return !(row.takes == takes_t::one_signed && of.type.is_unsigned) && !(row.takes == takes_t::one_unsigned && !of.type.is_unsigned);
}

// One value of `of` with every second that stands for its pairs: the counts about its width for a shift, nothing for an
// operation of one, and else `others`.
static uint32_t _wrong_over(const narrow_case_t &row, const narrow_kind_t &of, int64_t first, core::view_t<const int64_t> others)
{
    const int64_t width = 64 - static_cast<int64_t>(of.type.above);
    const int64_t COUNTS[] = {0, 1, 2, width - 1, width, width + 1, 63, 64, -1, INT64_MIN, INT64_MAX};
    const int64_t NOTHING[] = {0};
    core::view_t<const int64_t> seconds = others;
    if (row.takes == takes_t::count)
    {
        seconds = {COUNTS, PYCO_SCRIPT_COUNT_OF(COUNTS)};
    }
    else if (row.takes != takes_t::two)
    {
        seconds = {NOTHING, 1};
    }
    uint32_t wrong = 0;
    for (uint32_t index = 0; index < seconds.count; index++)
    {
        wrong += _holds(row, of, first, seconds.data[index]) ? 0 : 1;
    }
    return wrong;
}

void every_pair_of_eight_bits_is_worked_on_as_its_type(test::context_t *context)
{
    uint32_t wrong = 0;
    for (uint32_t kind = 0; kind < 2; kind++)
    {
        const narrow_kind_t &of = _KINDS[kind];
        int64_t every[256];
        for (uint32_t index = 0; index < 256; index++)
        {
            every[index] = of.least + static_cast<int64_t>(index);
        }
        for (const narrow_case_t &row : _CASES)
        {
            for (uint32_t index = 0; index < 256 && _takes_kind(row, of) && wrong < 20; index++)
            {
                wrong += _wrong_over(row, of, every[index], {every, 256});
            }
        }
    }
    PYCO_SCRIPT_CHECK(context, wrong == 0);
}

void sixteen_bits_are_worked_on_as_their_type(test::context_t *context)
{
    test::random_t random = {test::seed(context)};
    const uint32_t rounds = test::iterations(context, 2000);
    uint32_t wrong = 0;
    for (uint32_t kind = 2; kind < 4; kind++)
    {
        const narrow_kind_t &of = _KINDS[kind];
        // The ends, what stands beside them, and about 0, 8 bits' ends and the roots of the ends; then drawn ones.
        const int64_t about[] = {of.least, of.least + 1, of.most, of.most - 1, of.most / 2, of.most / 2 + 1, 0, 1, 2, 127, 128, 181, 182, 255, 256, 257};
        int64_t values[64];
        for (uint32_t index = 0; index < 64; index++)
        {
            values[index] = index < PYCO_SCRIPT_COUNT_OF(about) ? about[index] : of.least + static_cast<int64_t>(test::below(&random, static_cast<uint32_t>(of.most - of.least + 1)));
        }
        values[16] = of.type.is_unsigned ? 3 : -1;
        values[17] = of.type.is_unsigned ? 5 : -181;
        for (const narrow_case_t &row : _CASES)
        {
            for (uint32_t index = 0; index < 64 && _takes_kind(row, of) && wrong < 20; index++)
            {
                wrong += _wrong_over(row, of, values[index], {values, 64});
            }
            for (uint32_t round = 0; round < rounds && _takes_kind(row, of) && wrong < 20; round++)
            {
                const int64_t first = of.least + static_cast<int64_t>(test::below(&random, static_cast<uint32_t>(of.most - of.least + 1)));
                const int64_t other = of.least + static_cast<int64_t>(test::below(&random, static_cast<uint32_t>(of.most - of.least + 1)));
                wrong += _wrong_over(row, of, first, {&other, 1});
            }
        }
    }
    PYCO_SCRIPT_CHECK(context, wrong == 0);
}
