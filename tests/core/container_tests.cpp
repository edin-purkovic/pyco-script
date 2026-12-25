// core/container_tests.cpp - pyco-script-core-tests' cases for the containers (pyco-script/src/core/containers.h):
// arrays and views, the hash map and the pool. The map and the pool are also driven at random against brute-force
// models written here, on fixed seeds and the run's own, and every operation that allocates is run again under a
// tracking allocator that refuses each of its allocations in turn, to show that a refusal changes nothing.

#include "cases.h"

#include <pyco-script/src/internal.h>

#include <string.h>
#include <time.h>

using namespace pyco_script;

// Seeds every randomized case runs, besides the run's own (test::seed).
static const uint64_t _FIXED_SEEDS[] = {1, 2, 3, 0xC0FFEE};

// ---- arrays and views -----------------------------------------------------------------------------------------------

void array_zero_value_uses_the_heap(test::context_t *context)
{
    // A container left `= {}` allocates from the heap (C1). Test cases set `.allocator = context->allocator`, so their
    // leaks are seen; this one shows the zero form working, and cleans up after itself.
    core::array_t<int32_t> values = {};
    for (int32_t value = 0; value < 100; value++)
    {
        PYCO_SCRIPT_REQUIRE(context, core::push(&values, value));
    }
    PYCO_SCRIPT_CHECK_EQUAL(context, values.count, 100u);
    PYCO_SCRIPT_CHECK_EQUAL(context, values.data[99], 99);
    core::destroy(&values);
    PYCO_SCRIPT_CHECK(context, values.data == nullptr && values.count == 0 && values.capacity == 0);
}

void array_grows_by_doubling(test::context_t *context)
{
    core::array_t<int32_t> values = {.allocator = context->allocator};
    PYCO_SCRIPT_REQUIRE(context, core::push(&values, 0));
    PYCO_SCRIPT_CHECK_EQUAL(context, values.capacity, core::ARRAY_FIRST_CAPACITY);
    for (int32_t value = 1; value <= 8; value++)
    {
        PYCO_SCRIPT_REQUIRE(context, core::push(&values, value));
    }
    PYCO_SCRIPT_CHECK_EQUAL(context, values.capacity, 16u);
    PYCO_SCRIPT_CHECK_EQUAL(context, core::grown_capacity(0, 1), 8u);
    PYCO_SCRIPT_CHECK_EQUAL(context, core::grown_capacity(8, 9), 16u);
    PYCO_SCRIPT_CHECK_EQUAL(context, core::grown_capacity(8, 100), 128u);
    PYCO_SCRIPT_CHECK_EQUAL(context, core::grown_capacity(0x80000000u, 0x80000001u), UINT32_MAX); // doubling would pass the limit
    PYCO_SCRIPT_CHECK_EQUAL(context, core::grown_capacity(5, 0x100000000ull), 0u);                // more than any container holds
    size_t bytes = 0;
    PYCO_SCRIPT_CHECK(context, !core::byte_size(3, SIZE_MAX / 2, &bytes));
    PYCO_SCRIPT_CHECK(context, core::byte_size(UINT32_MAX, 1, &bytes) && bytes == UINT32_MAX);
    core::destroy(&values);
}

void array_edits_keep_their_order(test::context_t *context)
{
    core::array_t<int32_t> values = {.allocator = context->allocator};
    for (int32_t value = 1; value <= 5; value++)
    {
        PYCO_SCRIPT_REQUIRE(context, core::push(&values, value)); // 1 2 3 4 5
    }
    PYCO_SCRIPT_REQUIRE(context, core::insert(&values, 0, 0));            // 0 1 2 3 4 5
    PYCO_SCRIPT_REQUIRE(context, core::insert(&values, 3, 30));           // 0 1 2 30 3 4 5
    PYCO_SCRIPT_REQUIRE(context, core::insert(&values, values.count, 6)); // 0 1 2 30 3 4 5 6
    core::remove(&values, 3);                                             // 0 1 2 3 4 5 6
    core::remove_swap(&values, 1);                                        // 0 6 2 3 4 5
    PYCO_SCRIPT_CHECK_EQUAL(context, core::pop(&values), 5);              // 0 6 2 3 4
    const int32_t expected[] = {0, 6, 2, 3, 4};
    PYCO_SCRIPT_REQUIRE(context, values.count == PYCO_SCRIPT_COUNT_OF(expected));
    PYCO_SCRIPT_CHECK(context, memcmp(values.data, expected, sizeof(expected)) == 0);
    core::clear(&values);
    PYCO_SCRIPT_CHECK(context, values.count == 0 && values.capacity == 8);
    core::destroy(&values);
}

void array_reserve_and_resize_are_exact(test::context_t *context)
{
    core::array_t<int64_t> values = {.allocator = context->allocator};
    PYCO_SCRIPT_REQUIRE(context, core::reserve(&values, 5));
    PYCO_SCRIPT_CHECK(context, values.capacity == 5 && values.count == 0);
    PYCO_SCRIPT_REQUIRE(context, core::reserve(&values, 2)); // never shrinks
    PYCO_SCRIPT_CHECK_EQUAL(context, values.capacity, 5u);
    PYCO_SCRIPT_REQUIRE(context, core::push(&values, int64_t{7}));
    PYCO_SCRIPT_REQUIRE(context, core::resize(&values, 7));
    PYCO_SCRIPT_CHECK(context, values.capacity == 7 && values.count == 7);
    PYCO_SCRIPT_CHECK(context, values.data[0] == 7 && values.data[1] == 0 && values.data[6] == 0); // new elements are zero
    PYCO_SCRIPT_REQUIRE(context, core::resize(&values, 3));
    PYCO_SCRIPT_CHECK(context, values.capacity == 7 && values.count == 3);
    core::destroy(&values);
}

void array_reserve_grown_doubles(test::context_t *context)
{
    // reserve_grown grows as push does (005/04-1): a reserve of one more each time doubles the capacity, so 1,000 of
    // them change it a handful of times, not a thousand; within the capacity it changes nothing, and past the
    // containers' limit it refuses.
    core::array_t<uint32_t> values = {.allocator = context->allocator};
    uint32_t changes = 0;
    for (uint32_t index = 0; index < 1000; index++)
    {
        uint32_t before = values.capacity;
        PYCO_SCRIPT_REQUIRE(context, core::reserve_grown(&values, uint64_t{index} + 1) && core::push(&values, index));
        changes += values.capacity != before ? 1 : 0;
    }
    PYCO_SCRIPT_CHECK(context, values.capacity == 1024 && values.count == 1000 && changes <= 10);
    PYCO_SCRIPT_REQUIRE(context, core::reserve_grown(&values, 1024));
    PYCO_SCRIPT_CHECK_EQUAL(context, values.capacity, 1024u);
    PYCO_SCRIPT_CHECK(context, !core::reserve_grown(&values, uint64_t{core::CONTAINER_MAXIMUM_COUNT} + 1));
    core::destroy(&values);
}

void array_push_of_its_own_element(test::context_t *context)
{
    // The value is copied before the array grows. The array's allocator here has no reallocate, so growth allocates,
    // copies and frees, and the tracker fills the freed block with 0xDD: a push that read its argument after growing
    // would push 0xDDDDDDDD, in every build.
    core::tracking_allocator_t tracking = {.parent = context->allocator};
    allocator_t copying = *core::allocator_of(&tracking); // a copy, to take its reallocate away
    copying.reallocate = nullptr;
    core::array_t<int32_t> values = {.allocator = &copying};
    for (int32_t value = 0; value < 8; value++)
    {
        PYCO_SCRIPT_REQUIRE(context, core::push(&values, value + 40));
    }
    PYCO_SCRIPT_REQUIRE(context, values.count == values.capacity);
    PYCO_SCRIPT_REQUIRE(context, core::push(&values, values.data[0]));
    PYCO_SCRIPT_CHECK_EQUAL(context, values.data[8], 40);
    while (values.count < values.capacity)
    {
        PYCO_SCRIPT_REQUIRE(context, core::push(&values, 0));
    }
    PYCO_SCRIPT_REQUIRE(context, core::insert(&values, 0, values.data[8]));
    PYCO_SCRIPT_CHECK_EQUAL(context, values.data[0], 40);
    core::destroy(&values);
    core::destroy(&tracking);
}

void arrays_kept_in_step_take_their_room_together(test::context_t *context)
{
    // `reserve_each` (AQ576): room in every array before any is pushed to. A refusal at any of them leaves each count
    // as it was, and once it holds, no push after it allocates, so none can be refused.
    for (uint64_t fail_at = 1; fail_at <= 10; fail_at++)
    {
        core::tracking_allocator_t tracking = {.parent = context->allocator};
        const allocator_t *allocator = core::allocator_of(&tracking);
        core::array_t<uint8_t> first = {.allocator = allocator};
        core::array_t<uint64_t> second = {.allocator = allocator};
        core::array_t<uint32_t> third = {.allocator = allocator};
        tracking.fail_at = fail_at;
        bool refused = false;
        for (uint32_t index = 0; index < 3 * core::ARRAY_FIRST_CAPACITY; index++)
        {
            uint32_t count = first.count;
            uint64_t before = core::allocation_count(&tracking);
            bool kept = core::reserve_each(uint64_t{count} + 1, &first, &second, &third);
            uint64_t after = core::allocation_count(&tracking);
            PYCO_SCRIPT_CHECK(context, kept == (fail_at <= before || fail_at > after));
            refused = refused || !kept;
            PYCO_SCRIPT_REQUIRE(context, first.count == count && second.count == count && third.count == count);
            if (kept)
            {
                PYCO_SCRIPT_CHECK(context, core::push(&first, uint8_t{1}) && core::push(&second, uint64_t{index}) && core::push(&third, index));
                PYCO_SCRIPT_CHECK_EQUAL(context, core::allocation_count(&tracking), after);
            }
        }
        // Three growths of three arrays: 8, 16 and 32 elements.
        PYCO_SCRIPT_CHECK_EQUAL(context, refused, fail_at <= 9);
        core::destroy(&first);
        core::destroy(&second);
        core::destroy(&third);
        PYCO_SCRIPT_CHECK_EQUAL(context, core::live_count(&tracking), 0u);
        core::destroy(&tracking);
    }
}

// Whether an array's bytes are open up to `open` elements and closed after them, to its room's end (AQ592); in a build
// that moves nothing every byte of the room is open.
template <typename T>
static bool _opens(const core::array_t<T> &array, uint32_t open)
{
    size_t room = sizeof(T) * array.capacity;
    size_t expected = PYCO_SCRIPT_MOVED_BELOW ? sizeof(T) * open : room;
    return test::open_bytes(array.data, room, expected) == expected && (!PYCO_SCRIPT_MOVED_BELOW || test::closed(reinterpret_cast<const uint8_t *>(array.data) + expected, room - expected));
}

template <typename T>
static void _room_is_closed(test::context_t *context)
{
    alignas(16) static uint8_t buffer[262144];
    pyco_script::arena_t whole = {};
    initialize(&whole, buffer, sizeof(buffer));
    core::array_t<T> array = {.allocator = allocator_of(&whole)};
    for (uint32_t count = 1; count <= 40; count++)
    {
        PYCO_SCRIPT_REQUIRE(context, core::push(&array, T{}));
        PYCO_SCRIPT_CHECK(context, _opens(array, count));
    }
    core::array_t<T> copy = {.allocator = allocator_of(&whole)};
    PYCO_SCRIPT_REQUIRE(context, core::insert(&copy, 0, T{}) && core::insert(&copy, 0, T{}));
    PYCO_SCRIPT_CHECK(context, _opens(copy, 2));
    PYCO_SCRIPT_CHECK(context, !core::reserve(&copy, UINT32_MAX / 2) && _opens(copy, copy.capacity)); // refused: what was asked for stays open
    // Room asked for is open though nothing stands in it, by each of the three that ask; what is past it is closed.
    PYCO_SCRIPT_REQUIRE(context, core::reserve_grown(&array, 43));
    PYCO_SCRIPT_CHECK(context, _opens(array, 43));
    PYCO_SCRIPT_REQUIRE(context, core::reserve(&array, 45));
    PYCO_SCRIPT_CHECK(context, _opens(array, 45));
    PYCO_SCRIPT_REQUIRE(context, core::resize(&array, 47));
    PYCO_SCRIPT_CHECK(context, _opens(array, 47));
    PYCO_SCRIPT_REQUIRE(context, core::push(&array, T{}));
    PYCO_SCRIPT_CHECK(context, _opens(array, 48));
    // A growth past every move, whose room is closed by its reallocation alone.
    core::array_t<T> large = {.allocator = allocator_of(&whole)};
    PYCO_SCRIPT_REQUIRE(context, core::reserve(&large, 600));
    large.count = 600;
    PYCO_SCRIPT_REQUIRE(context, core::push(&large, T{}));
    PYCO_SCRIPT_CHECK(context, large.capacity > 601 && _opens(large, 601));
    PYCO_SCRIPT_REQUIRE(context, core::push(&large, T{}));
    PYCO_SCRIPT_CHECK(context, _opens(large, 602));
    core::destroy(&large);
    core::destroy(&copy);
    core::destroy(&array);
    PYCO_SCRIPT_CHECK_EQUAL(context, test::open_bytes(buffer, sizeof(buffer), sizeof(buffer)), sizeof(buffer));
}

void room_past_a_count_is_closed(test::context_t *context)
{
    // AQ592: the library indexes `data` itself, so nothing saw a read past an array's count and inside its room. Every
    // byte of the room is open or closed as the count and the room asked for say, after each change, and the allocator
    // has the whole of it back open. By elements of one byte, of four and of 24.
    struct three_t
    {
        uint64_t values[3];
    };
    _room_is_closed<uint8_t>(context);
    _room_is_closed<uint32_t>(context);
    _room_is_closed<three_t>(context);
    // A map's empty slots, through insertions, a growth, removals and a clear.
    alignas(16) static uint8_t buffer[8192];
    pyco_script::arena_t whole = {};
    initialize(&whole, buffer, sizeof(buffer));
    core::hash_map_t<uint64_t, uint64_t> map = {.allocator = allocator_of(&whole)};
    for (uint64_t change = 0; change < 40; change++)
    {
        bool done = change < 20 ? core::insert(&map, change, change * 3) : change < 36 ? core::remove(&map, change - 20) : true;
        PYCO_SCRIPT_REQUIRE(context, done);
        if (change == 38)
        {
            core::clear(&map);
        }
        bool right = true;
        for (uint32_t slot = 0; slot < map._capacity; slot++)
        {
            bool held = map._hashes[slot] != 0 || !PYCO_SCRIPT_MOVED_BELOW;
            right = right && (held ? test::open_bytes(&map._keys[slot], 8, 8) == 8 && test::open_bytes(&map._values[slot], 8, 8) == 8 : test::closed(&map._keys[slot], 8) && test::closed(&map._values[slot], 8));
        }
        PYCO_SCRIPT_CHECK(context, right);
    }
    core::destroy(&map);
    PYCO_SCRIPT_CHECK_EQUAL(context, test::open_bytes(buffer, sizeof(buffer), sizeof(buffer)), sizeof(buffer));
}

// Room asked for by one more element each time, `count` times, in an array that has it all.
static bool _measure_asking(test::context_t *context, void *user_data, uint32_t count, double *seconds)
{
    PYCO_SCRIPT_UNUSED(user_data);
    core::array_t<uint32_t> array = {.allocator = context->allocator};
    bool asked = true;
    for (uint32_t index = 0; index < count && asked; index++)
    {
        asked = core::push(&array, index);
    }
    core::clear(&array);
    clock_t start = clock();
    for (uint32_t index = 1; index <= count && asked; index++)
    {
        asked = core::reserve(&array, index);
    }
    seconds[0] = static_cast<double>(clock() - start) / CLOCKS_PER_SEC;
    core::destroy(&array);
    return asked;
}

void asking_for_room_grows_linearly(test::context_t *context)
{
    // Where a build closes the room past a count, asking for one more opens that one, never the whole room again, so a
    // caller that asks before each push pays for what it asks (RMC10).
    const char *name = "reserve by one more each time";
    PYCO_SCRIPT_CHECK(context, test::grows_linearly(context, &name, 1, _measure_asking, nullptr, 1u << 20));
}

void small_containers_move_when_the_build_says(test::context_t *context)
{
    // MOVED_BELOW, the sanitize preset's: a growth of the count past the room asked for moves an array's and a map's
    // storage though it fits; within that room, or where the setting is 0, it stays. The allocator has no reallocate,
    // so a move is a new block while the old one still stands.
    core::tracking_allocator_t tracking = {.parent = context->allocator};
    allocator_t copying = *core::allocator_of(&tracking);
    copying.reallocate = nullptr;
    core::array_t<int32_t> values = {.allocator = &copying};
    PYCO_SCRIPT_REQUIRE(context, core::reserve(&values, 5));
    const int32_t *asked = values.data;
    for (int32_t value = 0; value < 5; value++)
    {
        PYCO_SCRIPT_REQUIRE(context, core::push(&values, value) && values.data == asked);
    }
    PYCO_SCRIPT_REQUIRE(context, core::push(&values, 5)); // past what it has: ten
    PYCO_SCRIPT_CHECK(context, values.data != asked && values.capacity == 10);
    const int32_t *full = values.data;
    PYCO_SCRIPT_REQUIRE(context, core::push(&values, 6));
    PYCO_SCRIPT_CHECK(context, (values.data != full) == (PYCO_SCRIPT_MOVED_BELOW > 7) && values.capacity == 10 && values.data[6] == 6);
    const int32_t *grown = values.data;
    PYCO_SCRIPT_REQUIRE(context, core::reserve_grown(&values, 9));
    PYCO_SCRIPT_CHECK(context, (values.data != grown) == (PYCO_SCRIPT_MOVED_BELOW > 9) && values.capacity == 10);
    grown = values.data;
    PYCO_SCRIPT_REQUIRE(context, core::push(&values, 7) && core::push(&values, 8) && values.data == grown);
    core::destroy(&values);

    core::hash_map_t<uint32_t, uint32_t> map = {.allocator = &copying};
    PYCO_SCRIPT_REQUIRE(context, core::reserve(&map, 3));
    const uint32_t *hashes = map._hashes;
    for (uint32_t key = 0; key < 3; key++)
    {
        PYCO_SCRIPT_REQUIRE(context, core::insert(&map, key, key) && map._hashes == hashes);
    }
    PYCO_SCRIPT_REQUIRE(context, core::insert(&map, 0u, 9u) && map._hashes == hashes); // a key already there moves nothing
    PYCO_SCRIPT_REQUIRE(context, core::insert(&map, 3u, 3u));
    PYCO_SCRIPT_CHECK(context, (map._hashes != hashes) == (PYCO_SCRIPT_MOVED_BELOW > 4) && map._capacity == core::HASH_MAP_FIRST_CAPACITY);
    PYCO_SCRIPT_CHECK(context, map.count == 4 && *core::find(&map, 0u) == 9u && *core::find(&map, 3u) == 3u);
    core::destroy(&map);
    PYCO_SCRIPT_CHECK_EQUAL(context, core::live_count(&tracking), 0u);
    core::destroy(&tracking);
    // Nothing moves while a tracker has a refusal ahead, since a sweep makes that run whole first, and everything does
    // again from the refusal on.
    core::tracking_allocator_t refusing = {.parent = context->allocator, .fail_at = 2};
    core::array_t<int32_t> held = {.allocator = core::allocator_of(&refusing)};
    PYCO_SCRIPT_REQUIRE(context, core::push(&held, 0));
    const int32_t *before = held.data;
    PYCO_SCRIPT_REQUIRE(context, core::push(&held, 1) && core::push(&held, 2) && held.data == before);
    core::array_t<int32_t> refused = {.allocator = core::allocator_of(&refusing)};
    PYCO_SCRIPT_REQUIRE(context, !core::push(&refused, 0));
    // The new block may stand where the old one did but under the address sanitizer, which keeps a freed one aside.
    PYCO_SCRIPT_REQUIRE(context, core::push(&held, 3));
    PYCO_SCRIPT_CHECK(context, (held.data != before) == (PYCO_SCRIPT_MOVED_BELOW > 4) && held.count == 4);
    core::destroy(&held);
    core::destroy(&refusing);
    // Through an allocator that reallocates, a move is neither numbered nor refused, unless the tracker is told to:
    // then each push past the first may be the one refused, the array and the map as they were.
    for (uint32_t moves = 0; moves < (PYCO_SCRIPT_MOVED_BELOW > 0 ? 2u : 1u); moves++)
    {
        core::tracking_allocator_t counted = {.parent = context->allocator, .fail_at = 5};
#if PYCO_SCRIPT_MOVED_BELOW
        counted.counts_moves = moves == 1;
#endif
        core::array_t<int32_t> pushed = {.allocator = core::allocator_of(&counted)};
        core::hash_map_t<uint32_t, uint32_t> inserted = {.allocator = core::allocator_of(&counted)};
        bool whole = true;
        for (uint32_t index = 0; index < 7 && whole; index++)
        {
            whole = core::push(&pushed, 1) && core::insert(&inserted, index, index);
        }
        PYCO_SCRIPT_CHECK_EQUAL(context, whole, moves == 0);
        PYCO_SCRIPT_CHECK_EQUAL(context, core::allocation_count(&counted), moves == 0 ? uint64_t{2} : uint64_t{5});
        PYCO_SCRIPT_CHECK(context, pushed.count == (moves == 0 ? 7u : 2u) && inserted.count == (moves == 0 ? 7u : 2u));
        for (uint32_t index = 0; index < inserted.count; index++)
        {
            const uint32_t *found = core::find(&inserted, index);
            PYCO_SCRIPT_CHECK(context, found != nullptr && *found == index);
        }
        core::destroy(&inserted);
        core::destroy(&pushed);
        PYCO_SCRIPT_CHECK(context, core::live_count(&counted) == 0 && core::error_count(&counted) == 0);
        core::destroy(&counted);
    }
}

void view_reads_and_writes_an_array(test::context_t *context)
{
    core::array_t<int32_t> values = {.allocator = context->allocator};
    PYCO_SCRIPT_REQUIRE(context, core::resize(&values, 4));
    core::view_t<int32_t> elements = core::view(&values);
    core::at(elements, 2) = 9;
    const core::array_t<int32_t> *reading = &values;
    core::view_t<const int32_t> read_only = core::view(reading);
    PYCO_SCRIPT_CHECK(context, read_only.count == 4 && core::at(read_only, 2) == 9 && core::at(reading, 2) == 9);
    core::at(&values, 3) = 5;
    PYCO_SCRIPT_CHECK_EQUAL(context, elements.data[3], 5);
    core::destroy(&values);
}

void array_in_an_arena_grows_in_place(test::context_t *context)
{
    // Growth goes through core::reallocate, and an arena grows its last block in place: an array that is the arena's
    // only user never moves while its chunk has room.
    core::arena_t arena = {.parent = context->allocator};
    core::array_t<int32_t> values = {.allocator = core::allocator_of(&arena)};
    PYCO_SCRIPT_REQUIRE(context, core::push(&values, 0));
    int32_t *first = values.data;
    for (int32_t value = 1; value < 1000; value++)
    {
        PYCO_SCRIPT_REQUIRE(context, core::push(&values, value));
    }
    PYCO_SCRIPT_CHECK(context, values.data == first);
    PYCO_SCRIPT_CHECK(context, values.capacity == 1024 && values.data[999] == 999);
    core::destroy(&values); // frees nothing in an arena; the arena gives the memory back
    core::destroy(&arena);
}

// Runs an array script under a tracker refusing allocation `fail_at`, checking that each refused operation left the
// array exactly as it was. Returns whether any operation was refused.
static bool _array_script_refused(test::context_t *context, uint64_t fail_at)
{
    core::tracking_allocator_t tracking = {.parent = context->allocator, .fail_at = fail_at};
    core::array_t<int32_t> values = {.allocator = core::allocator_of(&tracking)};
    bool refused = false;
    for (int32_t step = 0; step < 40; step++)
    {
        core::array_t<int32_t> before = values;
        int32_t first = values.count ? values.data[0] : 0;
        bool done = false;
        if (step == 20)
        {
            done = core::reserve(&values, 200);
        }
        else if (step == 30)
        {
            done = core::resize(&values, 300);
        }
        else if (step % 3 == 0)
        {
            done = core::insert(&values, 0, step);
        }
        else
        {
            done = core::push(&values, step);
        }
        if (!done)
        {
            refused = true;
            bool untouched = values.data == before.data && values.count == before.count && values.capacity == before.capacity;
            PYCO_SCRIPT_CHECK(context, untouched);
            if (!untouched)
            {
                values = before; // so the script stops on a report, not on the damage
                break;
            }
            PYCO_SCRIPT_CHECK(context, !values.count || values.data[0] == first);
        }
    }
    core::destroy(&values);
    PYCO_SCRIPT_CHECK_EQUAL(context, core::live_count(&tracking), 0u);
    PYCO_SCRIPT_CHECK_EQUAL(context, core::error_count(&tracking), 0u);
    core::destroy(&tracking);
    return refused;
}

void array_refusal_changes_nothing(test::context_t *context)
{
    uint64_t fail_at = 1;
    while (_array_script_refused(context, fail_at) && fail_at < 100)
    {
        fail_at++;
    }
    PYCO_SCRIPT_CHECK(context, fail_at > 3 && fail_at < 100); // every allocation of the script was refused once
}

// ---- sorting --------------------------------------------------------------------------------------------------------

struct _sort_item_t
{
    uint32_t key;
    uint32_t sequence;
};

static bool _key_before(const _sort_item_t &first, const _sort_item_t &second, void *user_data)
{
    PYCO_SCRIPT_UNUSED(user_data); // the comparison needs nothing more
    return first.key < second.key;
}

void stable_sort_keeps_equal_elements_in_order(test::context_t *context)
{
    // Random arrays of every small size and some large ones, with few distinct keys so equal keys are common, against
    // an insertion sort, which is stable by construction.
    test::random_t random = {.state = test::seed(context)};
    uint32_t count = test::iterations(context, 300);
    core::array_t<_sort_item_t> sorted = {.allocator = context->allocator};
    core::array_t<_sort_item_t> model = {.allocator = context->allocator};
    bool same = true;
    for (uint32_t step = 0; step < count && same; step++)
    {
        uint32_t length = step < 70 ? step : test::below(&random, 2000);
        PYCO_SCRIPT_REQUIRE(context, core::resize(&sorted, length) && core::resize(&model, length));
        uint32_t keys = 1 + test::below(&random, 8);
        for (uint32_t index = 0; index < length; index++)
        {
            sorted.data[index] = {.key = test::below(&random, keys), .sequence = index};
            model.data[index] = sorted.data[index];
        }
        PYCO_SCRIPT_REQUIRE(context, core::stable_sort(core::view(&sorted), _key_before, nullptr, context->allocator));
        for (uint32_t index = 1; index < length; index++)
        {
            _sort_item_t held = model.data[index];
            uint32_t at = index;
            for (; at > 0 && model.data[at - 1].key > held.key; at--)
            {
                model.data[at] = model.data[at - 1];
            }
            model.data[at] = held;
        }
        for (uint32_t index = 0; index < length && same; index++)
        {
            same = sorted.data[index].key == model.data[index].key && sorted.data[index].sequence == model.data[index].sequence;
        }
    }
    PYCO_SCRIPT_CHECK(context, same);
    core::destroy(&sorted);
    core::destroy(&model);
}

void stable_sort_refusal_changes_nothing(test::context_t *context)
{
    core::tracking_allocator_t tracking = {.parent = context->allocator, .fail_at = 1};
    _sort_item_t items[] = {{3, 0}, {1, 1}, {2, 2}, {1, 3}};
    PYCO_SCRIPT_CHECK(context, !core::stable_sort(core::view_t<_sort_item_t>{.data = items, .count = 4}, _key_before, nullptr, core::allocator_of(&tracking)));
    PYCO_SCRIPT_CHECK(context, items[0].key == 3 && items[1].key == 1 && items[2].key == 2 && items[3].key == 1);
    // Fewer than two elements need no scratch at all.
    PYCO_SCRIPT_CHECK(context, core::stable_sort(core::view_t<_sort_item_t>{.data = items, .count = 1}, _key_before, nullptr, core::allocator_of(&tracking)));
    PYCO_SCRIPT_CHECK(context, core::live_count(&tracking) == 0 && core::error_count(&tracking) == 0);
    core::destroy(&tracking);
}

// ---- the hash map ---------------------------------------------------------------------------------------------------

// What the map must hold, kept the simplest way: pairs searched one by one.
struct _map_model_t
{
    uint32_t keys[256];
    uint32_t values[256];
    uint32_t count;
};

static uint32_t _model_find(const _map_model_t &model, uint32_t key)
{
    for (uint32_t index = 0; index < model.count; index++)
    {
        if (model.keys[index] == key)
        {
            return index;
        }
    }
    return model.count;
}

static void _model_insert(_map_model_t *model, uint32_t key, uint32_t value)
{
    uint32_t index = _model_find(*model, key);
    if (index == model->count)
    {
        model->keys[model->count++] = key;
    }
    model->values[index] = value;
}

static bool _model_remove(_map_model_t *model, uint32_t key)
{
    uint32_t index = _model_find(*model, key);
    if (index == model->count)
    {
        return false;
    }
    model->count--;
    model->keys[index] = model->keys[model->count];
    model->values[index] = model->values[model->count];
    return true;
}

// The map holds exactly the model: the same count, every model key found with its value, and an iteration that visits
// each model key once.
static bool _map_matches(core::hash_map_t<uint32_t, uint32_t> *map, const _map_model_t &model)
{
    if (map->count != model.count)
    {
        return false;
    }
    for (uint32_t index = 0; index < model.count; index++)
    {
        const uint32_t *value = core::find(map, model.keys[index]);
        if (!value || *value != model.values[index])
        {
            return false;
        }
    }
    bool seen[256] = {};
    uint32_t visited = 0;
    core::hash_map_cursor_t cursor = {};
    core::hash_map_entry_t<uint32_t, uint32_t> entry = {};
    while (core::next(map, &cursor, &entry))
    {
        uint32_t index = _model_find(model, *entry.key);
        if (index == model.count || seen[index] || *entry.value != model.values[index])
        {
            return false;
        }
        seen[index] = true;
        visited++;
    }
    return visited == model.count;
}

void hash_map_zero_value_is_empty(test::context_t *context)
{
    core::hash_map_t<uint32_t, uint32_t> map = {.allocator = context->allocator};
    PYCO_SCRIPT_CHECK(context, core::find(&map, 7u) == nullptr);
    PYCO_SCRIPT_CHECK(context, !core::remove(&map, 7u));
    core::hash_map_cursor_t cursor = {};
    core::hash_map_entry_t<uint32_t, uint32_t> entry = {};
    PYCO_SCRIPT_CHECK(context, !core::next(&map, &cursor, &entry));
    PYCO_SCRIPT_REQUIRE(context, core::reserve(&map, 0)); // holds nothing, so allocates nothing
    PYCO_SCRIPT_CHECK(context, map._hashes == nullptr);
    core::clear(&map);
    core::destroy(&map);
}

void hash_map_inserts_finds_and_removes(test::context_t *context)
{
    core::hash_map_t<uint32_t, uint32_t> map = {.allocator = context->allocator};
    for (uint32_t key = 0; key < 100; key++)
    {
        PYCO_SCRIPT_REQUIRE(context, core::insert(&map, key, key * 3));
    }
    PYCO_SCRIPT_CHECK_EQUAL(context, map.count, 100u);
    PYCO_SCRIPT_REQUIRE(context, core::insert(&map, 5u, 500u)); // replaces
    PYCO_SCRIPT_CHECK_EQUAL(context, map.count, 100u);
    PYCO_SCRIPT_CHECK_EQUAL(context, *core::find(&map, 5u), 500u);
    for (uint32_t key = 0; key < 100; key += 2)
    {
        PYCO_SCRIPT_CHECK(context, core::remove(&map, key));
    }
    PYCO_SCRIPT_CHECK_EQUAL(context, map.count, 50u);
    bool all = true;
    for (uint32_t key = 0; key < 100; key++)
    {
        const uint32_t *value = core::find(&map, key);
        uint32_t expected = key == 5 ? 500 : key * 3; // 5 was replaced above
        all = all && (key % 2 == 0 ? value == nullptr : value && *value == expected);
    }
    PYCO_SCRIPT_CHECK(context, all);
    PYCO_SCRIPT_CHECK(context, map._capacity == 128 && map.count <= core::hash_map_load_limit(map._capacity));
    core::destroy(&map);
}

void hash_map_matches_a_model(test::context_t *context)
{
    uint64_t seeds[PYCO_SCRIPT_COUNT_OF(_FIXED_SEEDS) + 1] = {};
    memcpy(seeds, _FIXED_SEEDS, sizeof(_FIXED_SEEDS));
    seeds[PYCO_SCRIPT_COUNT_OF(_FIXED_SEEDS)] = test::seed(context);
    uint32_t steps = test::iterations(context, 4000);
    for (uint64_t seed : seeds)
    {
        test::random_t random = {.state = seed};
        core::hash_map_t<uint32_t, uint32_t> map = {.allocator = context->allocator, .seed = seed % 3}; // three map seeds
        _map_model_t model = {};
        bool agrees = true;
        for (uint32_t step = 0; step < steps && agrees; step++)
        {
            uint32_t key = test::below(&random, 200); // few keys, so they collide and are removed and inserted again
            uint32_t choice = test::below(&random, 100);
            if (choice < 45)
            {
                uint32_t value = static_cast<uint32_t>(test::next(&random));
                agrees = core::insert(&map, key, value);
                _model_insert(&model, key, value);
            }
            else if (choice < 75)
            {
                agrees = core::remove(&map, key) == _model_remove(&model, key);
            }
            else if (choice < 95)
            {
                const uint32_t *found = core::find(&map, key);
                uint32_t index = _model_find(model, key);
                agrees = index == model.count ? found == nullptr : found && *found == model.values[index];
            }
            else if (choice < 99)
            {
                agrees = _map_matches(&map, model);
            }
            else if (test::below(&random, 2))
            {
                core::clear(&map);
                model.count = 0;
            }
            else
            {
                agrees = core::reserve(&map, test::below(&random, 300));
            }
            agrees = agrees && map.count == model.count && map.count <= core::hash_map_load_limit(map._capacity);
        }
        PYCO_SCRIPT_CHECK(context, agrees && _map_matches(&map, model));
        core::destroy(&map);
    }
}

void hash_map_iteration_is_the_same_for_the_same_seed(test::context_t *context)
{
    // A `= {}` map behaves the same on every run (N8): two maps built alike iterate alike.
    core::hash_map_t<uint32_t, uint32_t> first = {.allocator = context->allocator};
    core::hash_map_t<uint32_t, uint32_t> second = {.allocator = context->allocator};
    for (uint32_t key = 0; key < 50; key++)
    {
        PYCO_SCRIPT_REQUIRE(context, core::insert(&first, key * 7919, key) && core::insert(&second, key * 7919, key));
    }
    core::hash_map_cursor_t first_cursor = {};
    core::hash_map_cursor_t second_cursor = {};
    core::hash_map_entry_t<uint32_t, uint32_t> first_entry = {};
    core::hash_map_entry_t<uint32_t, uint32_t> second_entry = {};
    bool same = true;
    while (core::next(&first, &first_cursor, &first_entry))
    {
        same = same && core::next(&second, &second_cursor, &second_entry) && *first_entry.key == *second_entry.key;
    }
    PYCO_SCRIPT_CHECK(context, same && !core::next(&second, &second_cursor, &second_entry));
    core::destroy(&first);
    core::destroy(&second);
}

namespace probe
{
    // A key type of its own, with the two overloads beside it, where the map finds them. Every key hashes to 0, which
    // the map stores as 1: all of them share one home slot, so this is the worst collision there is.
    struct colliding_key_t
    {
        uint32_t value;
    };

    static uint64_t hash(const colliding_key_t &key, uint64_t seed)
    {
        PYCO_SCRIPT_UNUSED(key); // the point is that every key collides
        PYCO_SCRIPT_UNUSED(seed);
        return 0;
    }

    static bool equal(const colliding_key_t &first, const colliding_key_t &second)
    {
        return first.value == second.value;
    }
} // namespace probe

enum class _shade_t : uint32_t
{
    none = 0,
    light,
    dark,
};

void hash_map_takes_keys_of_every_kind(test::context_t *context)
{
    core::hash_map_t<probe::colliding_key_t, uint32_t> colliding = {.allocator = context->allocator};
    for (uint32_t value = 0; value < 60; value++)
    {
        PYCO_SCRIPT_REQUIRE(context, core::insert(&colliding, probe::colliding_key_t{value}, value + 1));
    }
    for (uint32_t value = 0; value < 60; value += 3)
    {
        PYCO_SCRIPT_CHECK(context, core::remove(&colliding, probe::colliding_key_t{value}));
    }
    bool found = true;
    for (uint32_t value = 0; value < 60; value++)
    {
        const uint32_t *entry = core::find(&colliding, probe::colliding_key_t{value});
        found = found && (value % 3 == 0 ? entry == nullptr : entry && *entry == value + 1);
    }
    PYCO_SCRIPT_CHECK(context, found && colliding.count == 40);
    core::destroy(&colliding);

    core::hash_map_t<_shade_t, int32_t> shades = {.allocator = context->allocator};
    PYCO_SCRIPT_REQUIRE(context, core::insert(&shades, _shade_t::dark, -1));
    PYCO_SCRIPT_CHECK(context, core::find(&shades, _shade_t::dark) && !core::find(&shades, _shade_t::light));
    core::destroy(&shades);

    int32_t numbers[3] = {};
    core::hash_map_t<const int32_t *, uint32_t> places = {.allocator = context->allocator};
    PYCO_SCRIPT_REQUIRE(context, core::insert(&places, static_cast<const int32_t *>(&numbers[1]), 1u));
    PYCO_SCRIPT_CHECK(context, core::find(&places, static_cast<const int32_t *>(&numbers[1])) && !core::find(&places, static_cast<const int32_t *>(&numbers[2])));
    core::destroy(&places);
}

// The map script under a tracker refusing allocation `fail_at`; returns whether an operation was refused.
static bool _map_script_refused(test::context_t *context, uint64_t fail_at)
{
    core::tracking_allocator_t tracking = {.parent = context->allocator, .fail_at = fail_at};
    core::hash_map_t<uint32_t, uint32_t> map = {.allocator = core::allocator_of(&tracking)};
    _map_model_t model = {};
    bool refused = false;
    for (uint32_t step = 0; step < 120; step++)
    {
        core::hash_map_t<uint32_t, uint32_t> before = map;
        bool done = true;
        if (step == 60)
        {
            done = core::reserve(&map, 250);
        }
        else if (step % 5 == 4)
        {
            PYCO_SCRIPT_CHECK(context, core::remove(&map, step - 2) == _model_remove(&model, step - 2)); // never allocates
        }
        else
        {
            done = core::insert(&map, step, step * 11);
            if (done)
            {
                _model_insert(&model, step, step * 11);
            }
        }
        if (!done)
        {
            refused = true;
            bool untouched = map._capacity == before._capacity && map._hashes == before._hashes && map.count == before.count;
            PYCO_SCRIPT_CHECK(context, untouched);
            if (!untouched)
            {
                map = before; // so the script stops on a report, not on the damage
                break;
            }
        }
        PYCO_SCRIPT_CHECK(context, _map_matches(&map, model)); // a refused insert or reserve left the map as it was
    }
    core::destroy(&map);
    PYCO_SCRIPT_CHECK_EQUAL(context, core::live_count(&tracking), 0u);
    PYCO_SCRIPT_CHECK_EQUAL(context, core::error_count(&tracking), 0u);
    core::destroy(&tracking);
    return refused;
}

void hash_map_refusal_changes_nothing(test::context_t *context)
{
    uint64_t fail_at = 1;
    while (_map_script_refused(context, fail_at) && fail_at < 100)
    {
        fail_at++;
    }
    PYCO_SCRIPT_CHECK(context, fail_at > 3 && fail_at < 100);
}

// Whether the map's modification counter moved since `seen`, which then catches up.
static bool _changed(const core::hash_map_t<uint32_t, uint32_t> &map, uint32_t *seen)
{
    bool changed = map._modifications != *seen;
    *seen = map._modifications;
    return changed;
}

void hash_map_counts_only_changes_that_move_entries(test::context_t *context)
{
    // What `next` asserts on: a change that can move entries moves the counter (a new key, a removal that removes, a
    // clear, a rehash), and nothing else does (a replaced value, a removal that finds nothing, a reserve that fits, a
    // find, a write through an entry). Read from the counter itself, around each operation.
    core::hash_map_t<uint32_t, uint32_t> map = {.allocator = context->allocator};
    uint32_t seen = map._modifications;
    PYCO_SCRIPT_REQUIRE(context, core::reserve(&map, 4));
    PYCO_SCRIPT_CHECK(context, _changed(map, &seen)); // a rehash, from nothing
    PYCO_SCRIPT_REQUIRE(context, core::insert(&map, 1u, 10u));
    PYCO_SCRIPT_CHECK(context, _changed(map, &seen)); // a new key
    PYCO_SCRIPT_REQUIRE(context, core::insert(&map, 1u, 11u));
    PYCO_SCRIPT_CHECK(context, !_changed(map, &seen)); // a replaced value
    PYCO_SCRIPT_CHECK(context, !core::remove(&map, 2u));
    PYCO_SCRIPT_CHECK(context, !_changed(map, &seen)); // a removal that finds nothing
    PYCO_SCRIPT_CHECK(context, core::remove(&map, 1u));
    PYCO_SCRIPT_CHECK(context, _changed(map, &seen)); // a removal that removes
    PYCO_SCRIPT_REQUIRE(context, core::insert(&map, 3u, 30u));
    PYCO_SCRIPT_CHECK(context, _changed(map, &seen));
    PYCO_SCRIPT_REQUIRE(context, core::reserve(&map, 3));
    PYCO_SCRIPT_CHECK(context, !_changed(map, &seen)); // a reserve that fits
    PYCO_SCRIPT_CHECK(context, core::find(&map, 3u) != nullptr);
    PYCO_SCRIPT_CHECK(context, !_changed(map, &seen)); // a find
    core::hash_map_cursor_t cursor = {};
    core::hash_map_entry_t<uint32_t, uint32_t> entry = {};
    PYCO_SCRIPT_REQUIRE(context, core::next(&map, &cursor, &entry));
    *entry.value = 31;
    PYCO_SCRIPT_CHECK(context, !_changed(map, &seen)); // a write through an entry
    PYCO_SCRIPT_REQUIRE(context, core::reserve(&map, 100));
    PYCO_SCRIPT_CHECK(context, _changed(map, &seen)); // a reserve that grows: a rehash
    core::clear(&map);
    PYCO_SCRIPT_CHECK(context, _changed(map, &seen)); // a clear
    core::destroy(&map);
}

void hash_map_iteration_allows_replacing_values(test::context_t *context)
{
    // The allowed side, end to end: a whole iteration replacing every value, half through insert and half through
    // the entry. A change counted wrongly would trip next's assert here.
    core::hash_map_t<uint32_t, uint32_t> map = {.allocator = context->allocator};
    for (uint32_t key = 0; key < 64; key++)
    {
        PYCO_SCRIPT_REQUIRE(context, core::insert(&map, key, key));
    }
    core::hash_map_cursor_t cursor = {};
    core::hash_map_entry_t<uint32_t, uint32_t> entry = {};
    uint32_t visited = 0;
    while (core::next(&map, &cursor, &entry))
    {
        uint32_t key = *entry.key;
        if (key % 2)
        {
            PYCO_SCRIPT_REQUIRE(context, core::insert(&map, key, key + 1000));
        }
        else
        {
            *entry.value = key + 1000;
        }
        visited++;
    }
    bool replaced = true;
    for (uint32_t key = 0; key < 64; key++)
    {
        const uint32_t *value = core::find(&map, key);
        replaced = replaced && value && *value == key + 1000;
    }
    PYCO_SCRIPT_CHECK(context, visited == 64 && replaced);
    core::destroy(&map);
}

void hash_map_grows_exactly_at_its_load_limit(test::context_t *context)
{
    // One key at a time, across nine growths: after every insert the map is within its load limit and has the smallest
    // capacity that holds it, and the allocations number exactly one per growth, so it never rehashes to the size it
    // has and never skips a growth. A move of the build's setting is none.
    core::tracking_allocator_t tracking = {.parent = context->allocator};
    core::hash_map_t<uint32_t, uint32_t> map = {.allocator = core::allocator_of(&tracking)};
    bool held = true;
    uint32_t growths = 0;
    uint32_t capacity = 0;
    for (uint32_t key = 0; key < 1000; key++)
    {
        PYCO_SCRIPT_REQUIRE(context, core::insert(&map, key, key));
        held = held && map.count <= core::hash_map_load_limit(map._capacity) && map._capacity == core::hash_map_capacity_for(map.count);
        if (map._capacity != capacity)
        {
            growths++;
            capacity = map._capacity;
        }
    }
    PYCO_SCRIPT_CHECK(context, held);
    PYCO_SCRIPT_CHECK_EQUAL(context, growths, 9u); // 8, 16, 32, ... 2048
    PYCO_SCRIPT_CHECK_EQUAL(context, core::allocation_count(&tracking), uint64_t{growths});
    core::destroy(&map);
    core::destroy(&tracking);
}

void hash_map_capacity_edges(test::context_t *context)
{
    // The map's one sizing rule, at its edges: hash_map_capacity_for, which insert also grows by.
    using core::HASH_MAP_FIRST_CAPACITY;
    using core::HASH_MAP_MAXIMUM_CAPACITY;
    PYCO_SCRIPT_CHECK_EQUAL(context, core::hash_map_capacity_for(0), HASH_MAP_FIRST_CAPACITY);
    PYCO_SCRIPT_CHECK_EQUAL(context, core::hash_map_capacity_for(1), HASH_MAP_FIRST_CAPACITY);
    PYCO_SCRIPT_CHECK_EQUAL(context, core::hash_map_capacity_for(core::hash_map_load_limit(HASH_MAP_FIRST_CAPACITY)), HASH_MAP_FIRST_CAPACITY);
    PYCO_SCRIPT_CHECK_EQUAL(context, core::hash_map_capacity_for(core::hash_map_load_limit(HASH_MAP_FIRST_CAPACITY) + 1), 2 * HASH_MAP_FIRST_CAPACITY);
    PYCO_SCRIPT_CHECK_EQUAL(context, core::hash_map_capacity_for(core::hash_map_load_limit(HASH_MAP_MAXIMUM_CAPACITY)), HASH_MAP_MAXIMUM_CAPACITY);
    PYCO_SCRIPT_CHECK_EQUAL(context, core::hash_map_capacity_for(core::hash_map_load_limit(HASH_MAP_MAXIMUM_CAPACITY) + 1), 0u);
    PYCO_SCRIPT_CHECK_EQUAL(context, core::hash_map_capacity_for(UINT32_MAX), 0u);
    // A reserve past the limit is refused with the map unchanged, and asks its allocator for nothing.
    core::tracking_allocator_t tracking = {.parent = context->allocator};
    core::hash_map_t<uint32_t, uint32_t> map = {.allocator = core::allocator_of(&tracking)};
    for (uint32_t key = 0; key < 3; key++)
    {
        PYCO_SCRIPT_REQUIRE(context, core::insert(&map, key, key));
    }
    core::hash_map_t<uint32_t, uint32_t> before = map;
    uint64_t calls = core::allocation_count(&tracking);
    PYCO_SCRIPT_CHECK(context, !core::reserve(&map, UINT32_MAX));
    PYCO_SCRIPT_CHECK(context, map._capacity == before._capacity && map._hashes == before._hashes && map.count == before.count && map._modifications == before._modifications);
    PYCO_SCRIPT_CHECK_EQUAL(context, core::allocation_count(&tracking), calls);
    core::destroy(&map);
    PYCO_SCRIPT_CHECK_EQUAL(context, core::live_count(&tracking), 0u);
    core::destroy(&tracking);
}

void hash_map_reset_costs_what_it_held(test::context_t *context)
{
    // reset empties a map at the cost of what it held, not of its capacity (plans/003, 003-05-2's AL2 sweep): one far
    // larger than its count gives its slots back, one near its count keeps them, and either is an empty map that works.
    core::tracking_allocator_t tracking = {.parent = context->allocator};
    core::hash_map_t<uint32_t, uint32_t> map = {.allocator = core::allocator_of(&tracking)};
    for (uint32_t key = 0; key < 10000; key++)
    {
        PYCO_SCRIPT_REQUIRE(context, core::insert(&map, key, key + 1));
    }
    for (uint32_t key = 2; key < 10000; key++)
    {
        PYCO_SCRIPT_REQUIRE(context, core::remove(&map, key));
    }
    PYCO_SCRIPT_CHECK(context, map.count == 2 && map._capacity > 4 * map.count + 16);
    core::reset(&map);
    PYCO_SCRIPT_CHECK(context, map.count == 0 && map._capacity == 0 && core::live_count(&tracking) == 0);
    PYCO_SCRIPT_CHECK(context, core::insert(&map, 7u, 8u) && core::find(&map, 7u) && *core::find(&map, 7u) == 8u && !core::find(&map, 0u));
    core::destroy(&map);
    // Full to its first capacity's load limit, it keeps its slots and forgets its keys.
    for (uint32_t key = 0; key < core::hash_map_load_limit(core::HASH_MAP_FIRST_CAPACITY); key++)
    {
        PYCO_SCRIPT_REQUIRE(context, core::insert(&map, key, key));
    }
    uint32_t capacity = map._capacity;
    core::reset(&map);
    PYCO_SCRIPT_CHECK(context, map.count == 0 && map._capacity == capacity && !core::find(&map, 0u));
    PYCO_SCRIPT_CHECK(context, core::insert(&map, 3u, 4u) && core::find(&map, 3u) && *core::find(&map, 3u) == 4u);
    core::destroy(&map);
    PYCO_SCRIPT_CHECK_EQUAL(context, core::live_count(&tracking), 0u);
    core::destroy(&tracking);
}

// ---- the pool -------------------------------------------------------------------------------------------------------

struct _thing_handle_t
{
    uint64_t _value;
};

struct _thing_t
{
    uint64_t value;
    uint32_t weight;
};

void pool_zero_value_and_null_handle(test::context_t *context)
{
    core::pool_t<_thing_t, _thing_handle_t> things = {.allocator = context->allocator};
    PYCO_SCRIPT_CHECK(context, core::get(&things, _thing_handle_t{}) == nullptr);
    PYCO_SCRIPT_CHECK(context, !core::destroy(&things, _thing_handle_t{}));
    _thing_handle_t first = core::create(&things);
    PYCO_SCRIPT_REQUIRE(context, first._value != 0);
    _thing_t *thing = core::get(&things, first);
    PYCO_SCRIPT_REQUIRE(context, thing != nullptr);
    PYCO_SCRIPT_CHECK(context, thing->value == 0 && thing->weight == 0);          // a new object is zeroed
    PYCO_SCRIPT_CHECK(context, core::get(&things, _thing_handle_t{}) == nullptr); // slot 0 is live now, and still refuses it
    core::destroy(&things);
}

void pool_refuses_stale_and_foreign_handles(test::context_t *context)
{
    core::pool_t<_thing_t, _thing_handle_t> first = {.allocator = context->allocator, .tag = 1};
    core::pool_t<_thing_t, _thing_handle_t> second = {.allocator = context->allocator, .tag = 2};
    _thing_handle_t old = core::create(&first);
    _thing_handle_t other = core::create(&second);
    core::get(&first, old)->value = 11;
    PYCO_SCRIPT_CHECK(context, core::get(&second, old) == nullptr); // the same index and generation, from another pool
    PYCO_SCRIPT_CHECK(context, core::get(&first, other) == nullptr);
    PYCO_SCRIPT_REQUIRE(context, core::destroy(&first, old));
    PYCO_SCRIPT_CHECK(context, core::get(&first, old) == nullptr);
    PYCO_SCRIPT_CHECK(context, !core::destroy(&first, old));
    _thing_handle_t reused = core::create(&first); // the same slot, with the next generation
    PYCO_SCRIPT_CHECK(context, static_cast<uint32_t>(reused._value) == static_cast<uint32_t>(old._value) && reused._value != old._value);
    PYCO_SCRIPT_CHECK(context, core::get(&first, old) == nullptr && core::get(&first, reused)->value == 0);
    core::destroy(&first);
    core::destroy(&second);
}

void pool_retires_a_slot_whose_generation_would_wrap(test::context_t *context)
{
    core::pool_t<_thing_t, _thing_handle_t> things = {.allocator = context->allocator};
    _thing_handle_t handle = core::create(&things);
    PYCO_SCRIPT_REQUIRE(context, core::destroy(&things, handle));
    // Skip the slot's sixteen million reuses: give it the last generation directly.
    core::_pool_slot(&things, 0)->generation = core::POOL_MAXIMUM_GENERATION;
    _thing_handle_t last = core::create(&things);
    PYCO_SCRIPT_REQUIRE(context, static_cast<uint32_t>(last._value) == 0);
    PYCO_SCRIPT_REQUIRE(context, core::destroy(&things, last));
    _thing_handle_t next = core::create(&things);
    PYCO_SCRIPT_CHECK_EQUAL(context, static_cast<uint32_t>(next._value), 1u); // slot 0 is retired, never handed out again
    PYCO_SCRIPT_CHECK(context, core::get(&things, last) == nullptr && core::get(&things, handle) == nullptr);
    core::destroy(&things);
}

void pool_slots_never_move(test::context_t *context)
{
    core::pool_t<_thing_t, _thing_handle_t> things = {.allocator = context->allocator};
    _thing_handle_t handles[300] = {};
    _thing_t *places[300] = {};
    for (uint32_t index = 0; index < 300; index++) // past the first blocks of 32, 64 and 128 slots
    {
        handles[index] = core::create(&things);
        places[index] = core::get(&things, handles[index]);
        PYCO_SCRIPT_REQUIRE(context, places[index] != nullptr);
        places[index]->value = index;
    }
    bool stable = true;
    for (uint32_t index = 0; index < 300; index++)
    {
        stable = stable && core::get(&things, handles[index]) == places[index] && places[index]->value == index;
    }
    PYCO_SCRIPT_CHECK(context, stable && things.count == 300);
    core::destroy(&things);
}

void pool_matches_a_model(test::context_t *context)
{
    struct model_slot_t
    {
        _thing_handle_t handle;
        uint64_t value;
        bool live;
    };
    uint64_t seeds[PYCO_SCRIPT_COUNT_OF(_FIXED_SEEDS) + 1] = {};
    memcpy(seeds, _FIXED_SEEDS, sizeof(_FIXED_SEEDS));
    seeds[PYCO_SCRIPT_COUNT_OF(_FIXED_SEEDS)] = test::seed(context);
    uint32_t steps = test::iterations(context, 4000);
    for (uint64_t seed : seeds)
    {
        test::random_t random = {.state = seed};
        core::pool_t<_thing_t, _thing_handle_t> things = {.allocator = context->allocator, .tag = 5};
        model_slot_t model[512] = {}; // every handle ever made, live or stale
        uint32_t made = 0;
        uint32_t live = 0;
        bool agrees = true;
        for (uint32_t step = 0; step < steps && agrees; step++)
        {
            uint32_t choice = test::below(&random, 100);
            if (choice < 40 && live < 200)
            {
                // Once the model is full, a stale handle's entry makes room: it is forgotten, so long runs keep
                // reusing slots and their generations.
                uint32_t place = made;
                if (made == PYCO_SCRIPT_COUNT_OF(model))
                {
                    place = test::below(&random, made);
                    while (model[place].live)
                    {
                        place = (place + 1) % made;
                    }
                }
                _thing_handle_t handle = core::create(&things);
                _thing_t *thing = core::get(&things, handle);
                agrees = thing != nullptr;
                if (agrees)
                {
                    thing->value = test::next(&random);
                    model[place] = {.handle = handle, .value = thing->value, .live = true};
                    made = place == made ? made + 1 : made;
                    live++;
                }
            }
            else if (made && choice < 70)
            {
                model_slot_t &slot = model[test::below(&random, made)];
                agrees = core::destroy(&things, slot.handle) == slot.live;
                if (slot.live)
                {
                    slot.live = false;
                    live--;
                }
            }
            else if (made)
            {
                const model_slot_t &slot = model[test::below(&random, made)];
                _thing_t *thing = core::get(&things, slot.handle);
                agrees = slot.live ? thing && thing->value == slot.value : thing == nullptr;
            }
            agrees = agrees && things.count == live;
        }
        PYCO_SCRIPT_CHECK(context, agrees);
        core::destroy(&things);
    }
}

void pool_refusal_changes_nothing(test::context_t *context)
{
    bool all_refused_cleanly = true;
    uint64_t fail_at = 1;
    for (; fail_at < 20; fail_at++)
    {
        core::tracking_allocator_t tracking = {.parent = context->allocator, .fail_at = fail_at};
        core::pool_t<_thing_t, _thing_handle_t> things = {.allocator = core::allocator_of(&tracking)};
        bool refused = false;
        for (uint32_t index = 0; index < 100; index++) // three blocks: slots 0, 32 and 96 allocate
        {
            uint32_t count = things.count;
            _thing_handle_t handle = core::create(&things);
            if (!handle._value)
            {
                refused = true;
                all_refused_cleanly = all_refused_cleanly && things.count == count;
            }
        }
        core::destroy(&things);
        all_refused_cleanly = all_refused_cleanly && core::live_count(&tracking) == 0 && core::error_count(&tracking) == 0;
        core::destroy(&tracking);
        if (!refused)
        {
            break;
        }
    }
    PYCO_SCRIPT_CHECK(context, all_refused_cleanly && fail_at == 4); // allocations 1 to 3 were each refused once
}

// ---- views of allocators (N7) ---------------------------------------------------------------------------------------

void allocator_of_gives_each_allocator_its_own_view(test::context_t *context)
{
    core::arena_t first = {.parent = context->allocator};
    core::arena_t second = {.parent = context->allocator};
    const allocator_t *first_view = core::allocator_of(&first);
    const allocator_t *second_view = core::allocator_of(&second);
    PYCO_SCRIPT_CHECK(context, first_view != second_view);
    PYCO_SCRIPT_CHECK(context, core::allocator_of(&first) == first_view); // the same view every time
    PYCO_SCRIPT_CHECK(context, first_view->user_data == &first && second_view->user_data == &second);
    PYCO_SCRIPT_REQUIRE(context, core::allocate(first_view, 16) != nullptr); // still the first arena's, after the second's view was made
    PYCO_SCRIPT_CHECK(context, core::mark(&first)._position > 0 && core::mark(&second)._position == 0);
    core::destroy(&first);
    PYCO_SCRIPT_CHECK(context, first_view->allocate != nullptr); // a destroyed arena keeps its view
    core::destroy(&second);

    core::tracking_allocator_t outer = {.parent = context->allocator};
    core::tracking_allocator_t inner = {.parent = context->allocator};
    const allocator_t *outer_view = core::allocator_of(&outer);
    PYCO_SCRIPT_CHECK(context, core::allocator_of(&inner) != outer_view && core::allocator_of(&outer) == outer_view);
    core::destroy(&outer);
    core::destroy(&inner);
}
