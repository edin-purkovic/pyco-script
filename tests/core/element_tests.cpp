// tests/core/element_tests.cpp - a whole run of elements added, compared or written at once (core/elements.h, 09's
// `sum`, `min`, `max` and `fill`): each held to the loop it stands for, core's scalar evaluator applied to one element
// after another, over drawn elements of every kind and count of components, about the sizes the blocks and the elements
// taken side by side end at.

#include "cases.h"

#include <pyco-script/src/internal.h>

#include <stdio.h>
#include <string.h>

using namespace pyco_script;

using kind_t = core::scalar_kind_t;
using scalar_trap_t = core::scalar_trap_t;

constexpr uint32_t _MOST = 3000;       // elements of one drawn run
constexpr uint32_t _MOST_NUMBERS = 16; // components of one element, a mat4's
constexpr uint32_t _EDGES[] = {0, 1, 2, 3, 4, 5, 15, 16, 17, 31, 33, 1023, 1024, 1025, 2047, 2048, 2049};
constexpr uint8_t _UNTOUCHED = 0x5A;

// How a run of integers is drawn: small ones; ones whose totals stay within the type, right up to both ends of it; the
// same with one that passes it, whatever follows; small ones after a first near an end; and any bits.
enum struct drawn_t
{
    small,
    held,
    passing,
    near,
    any,
};
constexpr uint32_t _DRAWN_COUNT = 5;

// A number's canonical bits, as core's evaluator takes them.
template <typename T>
static uint64_t _bits(T value)
{
    if constexpr (core::scalar_traits_t<T>::is_integer)
    {
        return core::scalar_traits_t<T>::is_signed ? static_cast<uint64_t>(static_cast<int64_t>(value)) : static_cast<uint64_t>(value);
    }
    else
    {
        return core::bits_of(value);
    }
}

// Whether `held` is the number whose canonical bits are `wanted`, any NaN being any other (03).
template <typename T>
static bool _alike(T held, uint64_t wanted)
{
    if constexpr (core::scalar_traits_t<T>::is_integer)
    {
        return _bits(held) == wanted;
    }
    else
    {
        const T other = core::from_bits<T>(static_cast<typename core::scalar_traits_t<T>::bits_t>(wanted));
        return _bits(held) == wanted || (held != held && other != other);
    }
}

// An integer between `low` and `high`, one of the two a third of the time each.
template <typename T>
static T _between(test::random_t *random, T low, T high)
{
    const uint32_t which = test::below(random, 3);
    const uint64_t width = static_cast<uint64_t>(high) - static_cast<uint64_t>(low);
    const uint64_t past = width == UINT64_MAX ? test::next(random) : test::next(random) % (width + 1);
    return which == 0 ? low : which == 1 ? high : static_cast<T>(static_cast<uint64_t>(low) + past);
}

// The next element of a component whose total so far is `total`; `passes` makes it one the total can't take.
template <typename T>
static T _next_integer(test::random_t *random, drawn_t drawn, bool is_first, T total, bool passes)
{
    using traits = core::scalar_traits_t<T>;
    const T low = total < T{0} ? static_cast<T>(traits::minimum - total) : traits::minimum;
    const T high = total < T{0} ? traits::maximum : static_cast<T>(traits::maximum - total);
    const T small = static_cast<T>(static_cast<int64_t>(test::below(random, 9)) - (traits::is_signed ? 4 : 0));
    switch (drawn)
    {
    case drawn_t::small:
        return small;
    case drawn_t::held:
        return _between(random, low, high);
    case drawn_t::passing:
        if (passes && high < traits::maximum)
        {
            return static_cast<T>(high + 1);
        }
        return passes && low > traits::minimum ? static_cast<T>(low - 1) : _between(random, low, high);
    case drawn_t::near:
        if (is_first)
        {
            return test::below(random, 2) == 0 ? static_cast<T>(traits::maximum - static_cast<T>(test::below(random, 64))) : static_cast<T>(traits::minimum + static_cast<T>(test::below(random, 64)));
        }
        return small;
    case drawn_t::any:
        break;
    }
    return static_cast<T>(test::next(random));
}

// A float: a few edges, a small number of quarters, or any bits.
template <typename T>
static T _next_float(test::random_t *random, bool with_edges)
{
    using bits_t = typename core::scalar_traits_t<T>::bits_t;
    static const float EDGES[] = {0.0f, -0.0f, 1.0f, -1.0f, 3.4e38f, 1.0e-45f};
    const uint32_t which = test::below(random, with_edges ? 8 : 4);
    if (which < 4)
    {
        return static_cast<T>(static_cast<int32_t>(test::below(random, 4000)) - 2000) / static_cast<T>(which == 0 ? 4 : 3);
    }
    return which < 7 ? static_cast<T>(EDGES[test::below(random, PYCO_SCRIPT_COUNT_OF(EDGES))]) : core::from_bits<T>(static_cast<bits_t>(test::next(random)));
}

static uint32_t _count(test::random_t *random)
{
    return test::below(random, 3) == 0 ? test::below(random, _MOST) : _EDGES[test::below(random, PYCO_SCRIPT_COUNT_OF(_EDGES))];
}

struct tally_t
{
    uint32_t held;    // runs a sum of which a type could take
    uint32_t trapped; // runs a sum of which passed the type
};

// One run's sum, least and greatest beside their loops: false, with what differed printed, where any differs.
template <typename T>
static bool _run_matches(test::random_t *random, kind_t kind, uint32_t components, tally_t *tally)
{
    alignas(16) static T storage[(_MOST + 4) * _MOST_NUMBERS];
    T *elements = storage + test::below(random, 4); // where an element of a struct or a span may stand
    const uint32_t count = components == 16 ? _count(random) / 4 : _count(random);
    const drawn_t drawn = static_cast<drawn_t>(test::below(random, _DRAWN_COUNT));
    const bool with_edges = test::below(random, 2) == 0;
    const uint32_t passes_at = count == 0 ? 0 : test::below(random, count);
    uint64_t total[_MOST_NUMBERS] = {};
    uint64_t least[_MOST_NUMBERS] = {};
    uint64_t greatest[_MOST_NUMBERS] = {};
    bool fits = true;
    for (uint32_t element = 0; element < count; element++)
    {
        for (uint32_t component = 0; component < components; component++)
        {
            T *at = elements + element * components + component;
            if constexpr (core::scalar_traits_t<T>::is_integer)
            {
                const T so_far = static_cast<T>(total[component]);
                *at = _next_integer<T>(random, drawn, element == 0, so_far, element == passes_at && component == components - 1);
            }
            else
            {
                *at = _next_float<T>(random, with_edges);
            }
            const uint64_t bits = _bits(*at);
            const uint64_t added[] = {total[component], bits};
            const uint64_t lower[] = {least[component], bits};
            const uint64_t higher[] = {greatest[component], bits};
            fits = core::evaluate(core::operation_t::add, kind, kind, {added, 2}, &total[component]) == scalar_trap_t::none && fits;
            least[component] = bits;
            greatest[component] = bits;
            if (element > 0)
            {
                core::evaluate(core::operation_t::minimum, kind, kind, {lower, 2}, &least[component]);
                core::evaluate(core::operation_t::maximum, kind, kind, {higher, 2}, &greatest[component]);
            }
        }
    }

    // One element more than a result holds, so a byte written past it is seen.
    T sum[_MOST_NUMBERS + 1];
    T low[_MOST_NUMBERS + 1];
    T high[_MOST_NUMBERS + 1];
    T untouched = T{};
    memset(&untouched, _UNTOUCHED, sizeof(untouched));
    memset(sum, _UNTOUCHED, sizeof(sum));
    memset(low, _UNTOUCHED, sizeof(low));
    memset(high, _UNTOUCHED, sizeof(high));
    const uint8_t *at = reinterpret_cast<const uint8_t *>(elements);
    const scalar_trap_t trap = core::sum_of_elements(kind, components, at, count, reinterpret_cast<uint8_t *>(sum));
    bool right = trap == (fits ? scalar_trap_t::none : scalar_trap_t::integer_overflow);
    if (count > 0)
    {
        core::bound_of_elements(kind, components, false, at, count, reinterpret_cast<uint8_t *>(low));
        core::bound_of_elements(kind, components, true, at, count, reinterpret_cast<uint8_t *>(high));
    }
    for (uint32_t component = 0; component < components && right; component++)
    {
        right = (fits ? _alike(sum[component], total[component]) : _bits(sum[component]) == _bits(untouched)) &&
                (count == 0 || (_alike(low[component], least[component]) && _alike(high[component], greatest[component])));
    }
    right = right && _bits(sum[components]) == _bits(untouched) && _bits(low[components]) == _bits(untouched) && _bits(high[components]) == _bits(untouched);
    if (!right)
    {
        printf("%u elements of %u components of kind %u, drawn as %u: trap %u where the loop %s\n", count, components, static_cast<uint32_t>(kind), static_cast<uint32_t>(drawn), static_cast<uint32_t>(trap), fits ? "gives a sum" : "traps");
    }
    tally->held += fits ? 1 : 0;
    tally->trapped += fits ? 0 : 1;
    return right;
}

template <typename T>
static void _runs_match(test::context_t *context, test::random_t *random, kind_t kind, uint32_t components, uint32_t rounds)
{
    tally_t tally = {};
    for (uint32_t round = 0; round < rounds; round++)
    {
        PYCO_SCRIPT_CHECK(context, _run_matches<T>(random, kind, components, &tally));
    }
    PYCO_SCRIPT_CHECK(context, tally.held > 0 && (tally.trapped > 0) == core::scalar_traits_t<T>::is_integer);
}

void a_whole_run_adds_and_compares_as_its_loop_does(test::context_t *context)
{
    test::random_t random = {test::seed(context)};
    const uint32_t rounds = test::iterations(context, 60);
    _runs_match<int8_t>(context, &random, kind_t::int8, 1, rounds);
    _runs_match<int16_t>(context, &random, kind_t::int16, 1, rounds);
    _runs_match<int64_t>(context, &random, kind_t::int64, 1, rounds);
    _runs_match<uint8_t>(context, &random, kind_t::uint8, 1, rounds);
    _runs_match<uint16_t>(context, &random, kind_t::uint16, 1, rounds);
    _runs_match<uint32_t>(context, &random, kind_t::uint32, 1, rounds);
    _runs_match<uint64_t>(context, &random, kind_t::uint64, 1, rounds);
    _runs_match<double>(context, &random, kind_t::float64, 1, rounds);
    static const uint32_t VECTORS[] = {1, 2, 3, 4};
    for (uint32_t components : VECTORS)
    {
        _runs_match<int32_t>(context, &random, kind_t::int32, components, rounds);
        _runs_match<float>(context, &random, kind_t::float32, components, rounds);
    }
    _runs_match<float>(context, &random, kind_t::float32, 9, rounds);
    _runs_match<float>(context, &random, kind_t::float32, 16, rounds);
}

void a_sum_traps_where_a_total_passes_its_type_and_comes_back(test::context_t *context)
{
    // The whole of each run fits the type, and one total on the way doesn't: at a block's first element, within one, at
    // its last, and in the last block, which is a part of one. Then the same run with that one element a unit less.
    static const uint32_t PLACES[] = {1, 2, 700, 1023, 1024, 1025, 2047, 2048, 2900};
    static int32_t numbers[_MOST];
    static int64_t wide[_MOST];
    static uint8_t bytes[_MOST];
    for (uint32_t place : PLACES)
    {
        memset(numbers, 0, sizeof(numbers));
        memset(wide, 0, sizeof(wide));
        memset(bytes, 0, sizeof(bytes));
        numbers[0] = INT32_MAX - 5;
        numbers[place] = 6;
        numbers[place + 1] = -100;
        wide[0] = INT64_MIN + 5;
        wide[place] = -6;
        wide[place + 1] = 100;
        bytes[0] = 250;
        bytes[place] = 6;
        int32_t sum = 77;
        int64_t wide_sum = 77;
        uint8_t byte_sum = 77;
        PYCO_SCRIPT_CHECK(context, core::sum_of_elements(kind_t::int32, 1, reinterpret_cast<const uint8_t *>(numbers), _MOST, reinterpret_cast<uint8_t *>(&sum)) == scalar_trap_t::integer_overflow && sum == 77);
        PYCO_SCRIPT_CHECK(context, core::sum_of_elements(kind_t::int64, 1, reinterpret_cast<const uint8_t *>(wide), _MOST, reinterpret_cast<uint8_t *>(&wide_sum)) == scalar_trap_t::integer_overflow && wide_sum == 77);
        PYCO_SCRIPT_CHECK(context, core::sum_of_elements(kind_t::uint8, 1, bytes, _MOST, &byte_sum) == scalar_trap_t::integer_overflow && byte_sum == 77);
        numbers[place] = 5;
        wide[place] = -5;
        bytes[place] = 5;
        PYCO_SCRIPT_CHECK(context, core::sum_of_elements(kind_t::int32, 1, reinterpret_cast<const uint8_t *>(numbers), _MOST, reinterpret_cast<uint8_t *>(&sum)) == scalar_trap_t::none && sum == INT32_MAX - 100);
        PYCO_SCRIPT_CHECK(context, core::sum_of_elements(kind_t::int64, 1, reinterpret_cast<const uint8_t *>(wide), _MOST, reinterpret_cast<uint8_t *>(&wide_sum)) == scalar_trap_t::none && wide_sum == INT64_MIN + 100);
        PYCO_SCRIPT_CHECK(context, core::sum_of_elements(kind_t::uint8, 1, bytes, _MOST, &byte_sum) == scalar_trap_t::none && byte_sum == 255);
    }
}

void a_block_of_wide_integers_is_added_whole_only_where_it_can_be(test::context_t *context)
{
    // 1,024 elements of 2^54 add up to 2^64, which no 64-bit part of a block holds; of 2^52 to 2^62, which one does.
    static int64_t numbers[1024];
    static uint64_t unsigned_numbers[1024];
    for (uint32_t shift = 51; shift <= 54; shift++)
    {
        for (uint32_t index = 0; index < 1024; index++)
        {
            numbers[index] = -(int64_t{1} << shift);
            unsigned_numbers[index] = uint64_t{1} << shift;
        }
        int64_t sum = 77;
        uint64_t unsigned_sum = 77;
        const scalar_trap_t trap = core::sum_of_elements(kind_t::int64, 1, reinterpret_cast<const uint8_t *>(numbers), 1024, reinterpret_cast<uint8_t *>(&sum));
        const scalar_trap_t unsigned_trap = core::sum_of_elements(kind_t::uint64, 1, reinterpret_cast<const uint8_t *>(unsigned_numbers), 1024, reinterpret_cast<uint8_t *>(&unsigned_sum));
        PYCO_SCRIPT_CHECK(context, shift < 54 ? trap == scalar_trap_t::none && sum == INT64_MIN >> (53 - shift) : trap == scalar_trap_t::integer_overflow && sum == 77);
        PYCO_SCRIPT_CHECK(context, shift < 54 ? unsigned_trap == scalar_trap_t::none && unsigned_sum == uint64_t{1} << (shift + 10) : unsigned_trap == scalar_trap_t::integer_overflow && unsigned_sum == 77);
    }
}

void a_fill_writes_each_element_and_nothing_past_them(test::context_t *context)
{
    // Sizes of a number, a vector, a matrix and a struct, one past the run the copies grow to; counts from none to
    // several of those runs.
    static const uint32_t SIZES[] = {1, 2, 4, 8, 12, 16, 24, 36, 64, 100, 5000, 8192, 9000};
    constexpr uint32_t ROOM = 40000;
    constexpr uint32_t GUARD = 64;
    static uint8_t bytes[GUARD + ROOM + GUARD];
    uint8_t value[9000];
    test::random_t random = {test::seed(context)};
    const uint32_t rounds = test::iterations(context, 20);
    for (uint32_t round = 0; round < rounds; round++)
    {
        for (uint32_t size : SIZES)
        {
            const uint32_t count = test::below(&random, 4) == 0 ? ROOM / size : test::below(&random, ROOM / size + 1);
            for (uint32_t index = 0; index < size; index++)
            {
                value[index] = static_cast<uint8_t>(test::next(&random));
            }
            memset(bytes, _UNTOUCHED, sizeof(bytes));
            core::fill_elements(bytes + GUARD, count, value, size);
            bool right = true;
            for (uint32_t element = 0; element < count && right; element++)
            {
                right = memcmp(bytes + GUARD + element * size, value, size) == 0;
            }
            for (uint32_t index = 0; index < GUARD && right; index++)
            {
                right = bytes[index] == _UNTOUCHED && bytes[GUARD + count * size + index] == _UNTOUCHED;
            }
            if (!right)
            {
                printf("a fill of %u elements of %u bytes\n", count, size);
            }
            PYCO_SCRIPT_CHECK(context, right);
        }
    }
}
