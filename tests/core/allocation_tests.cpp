// core/allocation_tests.cpp - pyco-script-core-tests' cases for allocation (pyco-script/src/internal.h): the wrappers
// and the heap, arenas, and the tracking allocator. Where a case needs to see what an allocator asked its parent for,
// the parent is a tracking allocator of the case's own, so its counts are the parent's calls.

#include "cases.h"

#include <pyco-script/src/internal.h>

#include <string.h>

using namespace pyco_script;

static bool _aligned(const void *pointer, size_t alignment)
{
    return (reinterpret_cast<uintptr_t>(pointer) & (alignment - 1)) == 0;
}

static void _fill(void *block, size_t size, uint8_t seed)
{
    uint8_t *bytes = static_cast<uint8_t *>(block);
    for (size_t byte_index = 0; byte_index < size; byte_index++)
    {
        bytes[byte_index] = static_cast<uint8_t>(seed + byte_index);
    }
}

static bool _filled(const void *block, size_t size, uint8_t seed)
{
    const uint8_t *bytes = static_cast<const uint8_t *>(block);
    for (size_t byte_index = 0; byte_index < size; byte_index++)
    {
        if (bytes[byte_index] != static_cast<uint8_t>(seed + byte_index))
        {
            return false;
        }
    }
    return true;
}

static bool _all_bytes(const void *block, size_t size, uint8_t value)
{
    const uint8_t *bytes = static_cast<const uint8_t *>(block);
    for (size_t byte_index = 0; byte_index < size; byte_index++)
    {
        if (bytes[byte_index] != value)
        {
            return false;
        }
    }
    return true;
}

// ---- the wrappers and the heap --------------------------------------------------------------------------------------

void heap_malloc_alignment_holds_the_default(test::context_t *context)
{
    // What malloc guarantees is what the compiler declares for operator new, which on some targets is more than
    // alignof(max_align_t): 16 against 8 on Apple arm64. Assuming only the smaller would over-allocate every block of
    // the default alignment there.
    PYCO_SCRIPT_CHECK(context, HEAP_MALLOC_ALIGNMENT >= __STDCPP_DEFAULT_NEW_ALIGNMENT__);
    PYCO_SCRIPT_CHECK(context, HEAP_MALLOC_ALIGNMENT >= alignof(max_align_t));
    if constexpr (sizeof(void *) == 8)
    {
        PYCO_SCRIPT_CHECK(context, HEAP_MALLOC_ALIGNMENT >= DEFAULT_ALIGNMENT); // a 64-bit target's default blocks come straight from malloc
    }
}

void heap_aligns_every_alignment(test::context_t *context)
{
    // A null allocator is the heap (C1), and heap_allocator() is the same allocator by name. The null is typed, as a
    // caller's would be: a bare nullptr could be an arena as well as an allocator.
    const allocator_t *none = nullptr;
    for (size_t alignment = 1; alignment <= MAXIMUM_ALIGNMENT; alignment *= 2)
    {
        void *block = core::allocate(none, 40, alignment);
        void *named = core::allocate(heap_allocator(), 24, alignment);
        PYCO_SCRIPT_REQUIRE(context, block && named);
        PYCO_SCRIPT_CHECK(context, _aligned(block, alignment) && _aligned(named, alignment));
        _fill(block, 40, 7);
        void *grown = core::reallocate(none, block, 40, 5000, alignment);
        PYCO_SCRIPT_REQUIRE(context, grown != nullptr);
        PYCO_SCRIPT_CHECK(context, _aligned(grown, alignment));
        PYCO_SCRIPT_CHECK(context, _filled(grown, 40, 7));
        void *shrunk = core::reallocate(none, grown, 5000, 16, alignment);
        PYCO_SCRIPT_REQUIRE(context, shrunk != nullptr);
        PYCO_SCRIPT_CHECK(context, _aligned(shrunk, alignment) && _filled(shrunk, 16, 7));
        core::free(none, shrunk, 16, alignment);
        core::free(heap_allocator(), named, 24, alignment);
    }
}

void reallocate_without_a_reallocate_copies(test::context_t *context)
{
    core::tracking_allocator_t parent = {};
    allocator_t without = *core::allocator_of(&parent); // a copy, to take its reallocate away
    without.reallocate = nullptr;
    void *block = core::reallocate(&without, nullptr, 0, 32); // reallocating nothing allocates
    PYCO_SCRIPT_REQUIRE(context, block != nullptr);
    _fill(block, 32, 3);
    void *grown = core::reallocate(&without, block, 32, 200);
    PYCO_SCRIPT_REQUIRE(context, grown != nullptr);
    PYCO_SCRIPT_CHECK(context, _filled(grown, 32, 3));
    PYCO_SCRIPT_CHECK_EQUAL(context, core::live_count(&parent), 1u);       // the old block was freed
    PYCO_SCRIPT_CHECK_EQUAL(context, core::allocation_count(&parent), 2u); // two allocations, no reallocate
    PYCO_SCRIPT_CHECK_EQUAL(context, core::error_count(&parent), 0u);
    core::free(&without, grown, 200);
    PYCO_SCRIPT_CHECK_EQUAL(context, core::live_count(&parent), 0u);
    core::destroy(&parent);
}

void huge_requests_are_refused(test::context_t *context)
{
    // Sizes whose rounding would overflow are refused before any allocator sees them, so the heap's own limits (and
    // the sanitizer's, which would stop the program) never come into it.
    core::tracking_allocator_t parent = {};
    const allocator_t *tracked = core::allocator_of(&parent);
    const allocator_t *none = nullptr;
    PYCO_SCRIPT_CHECK(context, core::allocate(none, SIZE_MAX - 4, 16) == nullptr);
    PYCO_SCRIPT_CHECK(context, core::allocate(tracked, SIZE_MAX, 1) == nullptr);
    core::arena_t arena = {.parent = tracked};
    PYCO_SCRIPT_CHECK(context, core::allocate(&arena, SIZE_MAX - 8) == nullptr);
    PYCO_SCRIPT_CHECK_EQUAL(context, core::allocation_count(&parent), 0u);
    core::destroy(&arena);
    core::destroy(&parent);
}

// ---- arenas ---------------------------------------------------------------------------------------------------------

void arena_zero_value_uses_the_heap(test::context_t *context)
{
    core::arena_t arena = {};
    void *block = core::allocate(&arena, 100);
    PYCO_SCRIPT_REQUIRE(context, block != nullptr);
    PYCO_SCRIPT_CHECK(context, _aligned(block, DEFAULT_ALIGNMENT));
    _fill(block, 100, 1);
    PYCO_SCRIPT_CHECK(context, _filled(block, 100, 1));
    core::destroy(&arena);
}

void arena_aligns_every_alignment(test::context_t *context)
{
    core::tracking_allocator_t parent = {};
    const allocator_t *tracked = core::allocator_of(&parent);
    core::arena_t arena = {.parent = tracked, .first_chunk_size = 2048};
    void *blocks[13] = {};
    uint32_t count = 0;
    for (size_t alignment = 1; alignment <= MAXIMUM_ALIGNMENT; alignment *= 2)
    {
        void *block = core::allocate(&arena, 24, alignment);
        PYCO_SCRIPT_REQUIRE(context, block != nullptr);
        PYCO_SCRIPT_CHECK(context, _aligned(block, alignment));
        _fill(block, 24, static_cast<uint8_t>(count));
        blocks[count++] = block;
    }
    for (uint32_t block_index = 0; block_index < count; block_index++)
    {
        PYCO_SCRIPT_CHECK(context, _filled(blocks[block_index], 24, static_cast<uint8_t>(block_index))); // no block overlaps another
    }
    core::destroy(&arena);
    PYCO_SCRIPT_CHECK_EQUAL(context, core::live_count(&parent), 0u);
    core::destroy(&parent);
}

void arena_growth_never_moves_a_block(test::context_t *context)
{
    core::tracking_allocator_t parent = {};
    const allocator_t *tracked = core::allocator_of(&parent);
    core::arena_t arena = {.parent = tracked};
    constexpr uint32_t COUNT = 5000;
    constexpr size_t SIZE = 400;
    void **blocks = static_cast<void **>(core::allocate(context->allocator, sizeof(void *) * COUNT));
    PYCO_SCRIPT_REQUIRE(context, blocks != nullptr);
    for (uint32_t block_index = 0; block_index < COUNT; block_index++)
    {
        blocks[block_index] = core::allocate(&arena, SIZE);
        PYCO_SCRIPT_REQUIRE(context, blocks[block_index] != nullptr);
        _fill(blocks[block_index], SIZE, static_cast<uint8_t>(block_index));
    }
    bool intact = true;
    for (uint32_t block_index = 0; block_index < COUNT; block_index++)
    {
        intact = intact && _filled(blocks[block_index], SIZE, static_cast<uint8_t>(block_index));
    }
    PYCO_SCRIPT_CHECK(context, intact);
    // 2 MB in chunks doubling from 64 KiB: a handful of parent calls, not thousands.
    PYCO_SCRIPT_CHECK(context, core::live_count(&parent) >= 2 && core::live_count(&parent) <= 7);
    core::destroy(&arena);
    PYCO_SCRIPT_CHECK_EQUAL(context, core::live_count(&parent), 0u);
    core::destroy(&parent);
    core::free(context->allocator, blocks, sizeof(void *) * COUNT);
}

void arena_large_request_gets_its_own_chunk(test::context_t *context)
{
    core::tracking_allocator_t parent = {};
    const allocator_t *tracked = core::allocator_of(&parent);
    core::arena_t arena = {.parent = tracked, .first_chunk_size = 1024, .largest_chunk_size = 4096};
    void *small = core::allocate(&arena, 64);
    PYCO_SCRIPT_REQUIRE(context, small != nullptr);
    _fill(small, 64, 9);
    void *large = core::allocate(&arena, 10000);
    PYCO_SCRIPT_REQUIRE(context, large != nullptr);
    PYCO_SCRIPT_CHECK_EQUAL(context, core::live_count(&parent), 2u);
    PYCO_SCRIPT_CHECK(context, core::live_bytes(&parent) >= 1024 + 10000);
    void *after = core::allocate(&arena, 64); // the dedicated chunk is full, so this takes a regular one
    PYCO_SCRIPT_REQUIRE(context, after != nullptr);
    PYCO_SCRIPT_CHECK_EQUAL(context, core::live_count(&parent), 3u);
    PYCO_SCRIPT_CHECK(context, _filled(small, 64, 9));
    core::destroy(&arena);
    core::destroy(&parent);
}

void arena_rewind_reuses_its_chunks(test::context_t *context)
{
    core::tracking_allocator_t parent = {};
    const allocator_t *tracked = core::allocator_of(&parent);
    core::arena_t arena = {.parent = tracked, .first_chunk_size = 1024, .largest_chunk_size = 4096};
    void *kept = core::allocate(&arena, 64);
    PYCO_SCRIPT_REQUIRE(context, kept != nullptr);
    _fill(kept, 64, 5);
    core::arena_marker_t marker = core::mark(&arena);
    void *first_after_mark = nullptr;
    for (uint32_t round = 0; round < 20; round++)
    {
        void *block = core::allocate(&arena, 500);
        PYCO_SCRIPT_REQUIRE(context, block != nullptr);
        first_after_mark = first_after_mark ? first_after_mark : block;
    }
    uint64_t calls = core::allocation_count(&parent);
    PYCO_SCRIPT_CHECK(context, core::live_count(&parent) > 2); // the rounds took several chunks
    core::rewind(&arena, marker);
    void *first_again = nullptr;
    for (uint32_t round = 0; round < 20; round++)
    {
        void *block = core::allocate(&arena, 500);
        PYCO_SCRIPT_REQUIRE(context, block != nullptr);
        first_again = first_again ? first_again : block;
    }
    PYCO_SCRIPT_CHECK_EQUAL(context, core::allocation_count(&parent), calls); // every chunk came back from the spares
    PYCO_SCRIPT_CHECK(context, first_again == first_after_mark);
    PYCO_SCRIPT_CHECK(context, _filled(kept, 64, 5)); // what came before the marker stays
    core::reset(&arena);
    void *after_reset = core::allocate(&arena, 64);
    PYCO_SCRIPT_CHECK(context, after_reset == kept); // the same first chunk, from the start
    PYCO_SCRIPT_CHECK_EQUAL(context, core::allocation_count(&parent), calls);
    core::reset(&arena);
    core::trim(&arena);
    PYCO_SCRIPT_CHECK_EQUAL(context, core::live_count(&parent), 0u); // every chunk was a spare, and trim returned them
    core::destroy(&arena);
    core::destroy(&parent);
}

void arena_rewind_fills_released_memory(test::context_t *context)
{
    core::arena_t arena = {};
    PYCO_SCRIPT_REQUIRE(context, core::allocate(&arena, 16) != nullptr);
    core::arena_marker_t marker = core::mark(&arena);
    uint8_t *block = static_cast<uint8_t *>(core::allocate(&arena, 32));
    PYCO_SCRIPT_REQUIRE(context, block != nullptr);
    memset(block, 0x11, 32);
    core::rewind(&arena, marker);
    // The bytes are still the arena's, so reading them is reading the arena: filled when asserts are on, as they were
    // otherwise. The address sanitizer is told of them, since no block holds them.
    core::unpoison(block, 32);
    PYCO_SCRIPT_CHECK(context, _all_bytes(block, 32, PYCO_SCRIPT_TEST_EXPECTS_ASSERTS ? 0xDD : 0x11));
    core::destroy(&arena);
}

void arena_reallocates_its_last_block_in_place(test::context_t *context)
{
    core::arena_t arena = {};
    const allocator_t *view = core::allocator_of(&arena);
    void *block = core::allocate(view, 64);
    PYCO_SCRIPT_REQUIRE(context, block != nullptr);
    _fill(block, 64, 2);
    void *grown = core::reallocate(view, block, 64, 128);
    PYCO_SCRIPT_CHECK(context, grown == block); // the last block, with room after it
    void *other = core::allocate(view, 16);
    PYCO_SCRIPT_REQUIRE(context, other != nullptr);
    void *moved = core::reallocate(view, grown, 128, 256);
    PYCO_SCRIPT_REQUIRE(context, moved != nullptr);
    PYCO_SCRIPT_CHECK(context, moved != grown); // no longer the last block
    PYCO_SCRIPT_CHECK(context, _filled(moved, 64, 2));
    void *shrunk = core::reallocate(view, moved, 256, 32);
    PYCO_SCRIPT_CHECK(context, shrunk == moved);
    core::free(view, other, 16); // does nothing
    core::destroy(&arena);
}

void arena_growth_in_place_stops_at_the_last_mark(test::context_t *context)
{
    // A block from before a mark that grew in place would end past the mark, and a rewind to the mark would give its
    // end back while it is still in use: the next allocation would overwrite it.
    core::arena_t arena = {.parent = context->allocator};
    const allocator_t *view = core::allocator_of(&arena);
    void *block = core::allocate(view, 16);
    PYCO_SCRIPT_REQUIRE(context, block != nullptr);
    _fill(block, 16, 3);
    core::arena_marker_t marker = core::mark(&arena);
    void *grown = core::reallocate(view, block, 16, 32);
    PYCO_SCRIPT_REQUIRE(context, grown != nullptr);
    PYCO_SCRIPT_CHECK(context, grown != block); // it starts before the mark, so it moves
    PYCO_SCRIPT_CHECK(context, _filled(grown, 16, 3));
    core::rewind(&arena, marker); // gives back the grown copy, made after the mark
    void *next = core::allocate(view, 16);
    PYCO_SCRIPT_REQUIRE(context, next != nullptr);
    _fill(next, 16, 9);
    uintptr_t block_start = reinterpret_cast<uintptr_t>(block);
    uintptr_t next_start = reinterpret_cast<uintptr_t>(next);
    PYCO_SCRIPT_CHECK(context, next_start >= block_start + 16 || next_start + 16 <= block_start);
    core::unpoison(block, 16); // the move gave it back, but nothing after the mark may have written there
    PYCO_SCRIPT_CHECK(context, _filled(block, 16, 3));
    // A block made after the mark still grows in place.
    void *later = core::reallocate(view, next, 16, 48);
    PYCO_SCRIPT_CHECK(context, later == next);
    // A rewind puts the floor back at its marker: once a later mark has been rewound past, a block made after the
    // earlier one grows in place again.
    core::mark(&arena);
    PYCO_SCRIPT_REQUIRE(context, core::allocate(view, 16) != nullptr);
    core::rewind(&arena, marker);
    void *again = core::allocate(view, 16);
    PYCO_SCRIPT_REQUIRE(context, again != nullptr);
    PYCO_SCRIPT_CHECK(context, core::reallocate(view, again, 16, 32) == again);
    core::destroy(&arena);
}

void arena_parent_failure_changes_nothing(test::context_t *context)
{
    core::tracking_allocator_t parent = {};
    const allocator_t *tracked = core::allocator_of(&parent);
    core::arena_t arena = {.parent = tracked, .first_chunk_size = 1024};
    PYCO_SCRIPT_REQUIRE(context, core::allocate(&arena, 64) != nullptr);
    parent.fail_at = core::allocation_count(&parent) + 1;
    core::arena_marker_t before = core::mark(&arena);
    PYCO_SCRIPT_CHECK(context, core::allocate(&arena, 2000) == nullptr); // needs a new chunk, which the parent refuses
    core::arena_marker_t after = core::mark(&arena);
    PYCO_SCRIPT_CHECK(context, after._chunk == before._chunk && after._offset == before._offset && after._position == before._position);
    PYCO_SCRIPT_CHECK_EQUAL(context, core::live_count(&parent), 1u);
    PYCO_SCRIPT_CHECK(context, core::allocate(&arena, 2000) != nullptr); // the next call succeeds
    core::destroy(&arena);
    core::destroy(&parent);
}

// ---- the tracking allocator -----------------------------------------------------------------------------------------

void tracking_counts_and_lists_leaks(test::context_t *context)
{
    core::tracking_allocator_t outer = {};
    const allocator_t *outer_view = core::allocator_of(&outer);
    core::tracking_allocator_t inner = {.parent = outer_view};
    const allocator_t *inner_view = core::allocator_of(&inner);
    void *first = core::allocate(inner_view, 10);
    void *second = core::allocate(inner_view, 20);
    void *third = core::allocate(inner_view, 30);
    PYCO_SCRIPT_REQUIRE(context, first && second && third);
    core::free(inner_view, second, 20);
    PYCO_SCRIPT_CHECK_EQUAL(context, core::live_count(&inner), 2u);
    PYCO_SCRIPT_CHECK_EQUAL(context, core::live_bytes(&inner), 40u);
    PYCO_SCRIPT_CHECK_EQUAL(context, core::peak_bytes(&inner), 60u);
    PYCO_SCRIPT_CHECK_EQUAL(context, core::allocation_count(&inner), 3u);
    core::tracking_leak_t leaks[4] = {};
    PYCO_SCRIPT_CHECK_EQUAL(context, core::leaks(&inner, leaks, 4), 2u);
    PYCO_SCRIPT_CHECK(context, leaks[0].sequence == 1 && leaks[0].size == 10);
    PYCO_SCRIPT_CHECK(context, leaks[1].sequence == 3 && leaks[1].size == 30);
    core::destroy(&inner); // returns both blocks and the table
    PYCO_SCRIPT_CHECK_EQUAL(context, core::live_count(&outer), 0u);
    PYCO_SCRIPT_CHECK_EQUAL(context, core::error_count(&outer), 0u);
    core::destroy(&outer);
}

void tracking_records_misuse_without_passing_it_on(test::context_t *context)
{
    core::tracking_allocator_t outer = {};
    const allocator_t *outer_view = core::allocator_of(&outer);
    core::tracking_allocator_t inner = {.parent = outer_view};
    const allocator_t *inner_view = core::allocator_of(&inner);
    void *freed = core::allocate(inner_view, 16);
    PYCO_SCRIPT_REQUIRE(context, freed != nullptr);
    core::free(inner_view, freed, 16);
    uint32_t parent_live = core::live_count(&outer);
    core::free(inner_view, freed, 16); // twice
    uint32_t local = 0;
    core::free(inner_view, &local, sizeof(local), alignof(uint32_t));        // never allocated here
    PYCO_SCRIPT_CHECK_EQUAL(context, core::live_count(&outer), parent_live); // neither reached the parent
    void *block = core::allocate(inner_view, 16);
    PYCO_SCRIPT_REQUIRE(context, block != nullptr);
    core::free(inner_view, block, 8);      // the wrong size: refused, the block stays
    core::free(inner_view, block, 16, 32); // the wrong alignment: refused
    PYCO_SCRIPT_CHECK_EQUAL(context, core::live_count(&inner), 1u);
    core::free(inner_view, block, 16);
    uint8_t *overrun = static_cast<uint8_t *>(core::allocate(inner_view, 16));
    PYCO_SCRIPT_REQUIRE(context, overrun != nullptr);
    core::unpoison(overrun + 16, 1);     // or the address sanitizer stops the write itself
    overrun[16] = 0;                     // the first guard byte
    core::free(inner_view, overrun, 16); // recorded, and still freed
    PYCO_SCRIPT_CHECK_EQUAL(context, core::live_count(&inner), 0u);
    PYCO_SCRIPT_REQUIRE(context, core::error_count(&inner) == 5);
    PYCO_SCRIPT_CHECK(context, core::error(&inner, 0).kind == core::tracking_error_kind_t::unknown_free);
    PYCO_SCRIPT_CHECK(context, core::error(&inner, 1).kind == core::tracking_error_kind_t::unknown_free);
    core::tracking_error_t size = core::error(&inner, 2);
    PYCO_SCRIPT_CHECK(context, size.kind == core::tracking_error_kind_t::size_mismatch && size.size == 16 && size.given == 8 && size.sequence == 2);
    core::tracking_error_t alignment = core::error(&inner, 3);
    PYCO_SCRIPT_CHECK(context, alignment.kind == core::tracking_error_kind_t::alignment_mismatch && alignment.alignment == 16 && alignment.given == 32);
    PYCO_SCRIPT_CHECK(context, core::error(&inner, 4).kind == core::tracking_error_kind_t::guard_damaged);
    core::destroy(&inner);
    PYCO_SCRIPT_CHECK_EQUAL(context, core::live_count(&outer), 0u);
    core::destroy(&outer);
}

void tracking_check_finds_damage_on_live_blocks(test::context_t *context)
{
    core::tracking_allocator_t tracking = {};
    const allocator_t *view = core::allocator_of(&tracking);
    uint8_t *block = static_cast<uint8_t *>(core::allocate(view, 24));
    PYCO_SCRIPT_REQUIRE(context, block != nullptr);
    core::unpoison(block + 24, 4); // or the address sanitizer stops the write itself
    block[24 + 3] = 0;             // inside the guard, past the block
    core::check(&tracking);
    PYCO_SCRIPT_REQUIRE(context, core::error_count(&tracking) == 1);
    PYCO_SCRIPT_CHECK(context, core::error(&tracking, 0).kind == core::tracking_error_kind_t::guard_damaged && core::error(&tracking, 0).sequence == 1);
    core::destroy(&tracking);
}

void tracking_fail_at_fails_that_allocation(test::context_t *context)
{
    core::tracking_allocator_t tracking = {.fail_at = 2};
    const allocator_t *view = core::allocator_of(&tracking);
    void *first = core::allocate(view, 8);
    void *second = core::allocate(view, 8);
    void *third = core::allocate(view, 8);
    PYCO_SCRIPT_CHECK(context, first != nullptr && second == nullptr && third != nullptr);
    PYCO_SCRIPT_CHECK_EQUAL(context, core::allocation_count(&tracking), 3u);
    PYCO_SCRIPT_CHECK_EQUAL(context, core::live_count(&tracking), 2u);
    void *grown = core::reallocate(view, first, 8, 64); // allocation 4
    PYCO_SCRIPT_REQUIRE(context, grown != nullptr);
    tracking.fail_at = 5;
    PYCO_SCRIPT_CHECK(context, core::reallocate(view, grown, 64, 128) == nullptr); // allocation 5, refused: the block stays
    PYCO_SCRIPT_CHECK_EQUAL(context, core::live_bytes(&tracking), 64u + 8u);
    core::free(view, grown, 64);
    core::free(view, third, 8);
    core::destroy(&tracking);
}

// AQ101: the live bytes held to `limit_bytes`, an allocation or a growth past it refused and counted, the block a
// refused growth names kept, and the limit kept through destroy, as fail_at is.
void tracking_limit_bytes_refuses_past_it(test::context_t *context)
{
    core::tracking_allocator_t tracking = {.limit_bytes = 100};
    const allocator_t *view = core::allocator_of(&tracking);
    void *first = core::allocate(view, 60);
    void *second = core::allocate(view, 40); // 100: at the limit, kept
    PYCO_SCRIPT_REQUIRE(context, first != nullptr && second != nullptr);
    PYCO_SCRIPT_CHECK(context, core::allocate(view, 1) == nullptr);
    PYCO_SCRIPT_CHECK(context, core::reallocate(view, second, 40, 41) == nullptr);
    PYCO_SCRIPT_CHECK_EQUAL(context, core::past_limit(&tracking), 2u);
    PYCO_SCRIPT_CHECK_EQUAL(context, core::live_bytes(&tracking), 100u);
    void *shrunk = core::reallocate(view, second, 40, 10); // a shrink is never refused
    PYCO_SCRIPT_REQUIRE(context, shrunk != nullptr);
    void *third = core::allocate(view, 30);
    PYCO_SCRIPT_REQUIRE(context, third != nullptr);
    PYCO_SCRIPT_CHECK(context, core::allocate(view, SIZE_MAX / 2) == nullptr); // past the limit by itself, with no overflow
    PYCO_SCRIPT_CHECK_EQUAL(context, core::past_limit(&tracking), 3u);
    core::free(view, first, 60);
    core::free(view, shrunk, 10);
    core::free(view, third, 30);
    core::destroy(&tracking);
    PYCO_SCRIPT_CHECK(context, tracking.limit_bytes == 100 && core::past_limit(&tracking) == 0);
}

void tracking_survives_churn(test::context_t *context)
{
    // Hundreds of blocks freed in an order unlike the one they were made in, across the table's growth: every lookup
    // after a removal still finds its block, which only holds if removal keeps the table's probe chains whole.
    core::tracking_allocator_t tracking = {};
    const allocator_t *view = core::allocator_of(&tracking);
    constexpr uint32_t COUNT = 600;
    void **blocks = static_cast<void **>(core::allocate(context->allocator, sizeof(void *) * COUNT));
    PYCO_SCRIPT_REQUIRE(context, blocks != nullptr);
    for (uint32_t block_index = 0; block_index < COUNT; block_index++)
    {
        blocks[block_index] = core::allocate(view, 8 + block_index % 40);
    }
    for (uint32_t pass = 0; pass < 3; pass++)
    {
        for (uint32_t block_index = pass; block_index < COUNT; block_index += 3)
        {
            core::free(view, blocks[block_index], 8 + block_index % 40);
        }
    }
    PYCO_SCRIPT_CHECK_EQUAL(context, core::error_count(&tracking), 0u);
    PYCO_SCRIPT_CHECK_EQUAL(context, core::live_count(&tracking), 0u);
    PYCO_SCRIPT_CHECK_EQUAL(context, core::live_bytes(&tracking), 0u);
    core::destroy(&tracking);
    core::free(context->allocator, blocks, sizeof(void *) * COUNT);
}

void tracking_fills_freed_memory(test::context_t *context)
{
    // Over an arena, whose free gives nothing back, freed bytes can still be read, and show the fill.
    core::arena_t arena = {};
    const allocator_t *arena_view = core::allocator_of(&arena);
    core::tracking_allocator_t tracking = {.parent = arena_view};
    const allocator_t *view = core::allocator_of(&tracking);
    uint8_t *block = static_cast<uint8_t *>(core::allocate(view, 32));
    PYCO_SCRIPT_REQUIRE(context, block != nullptr);
    memset(block, 0x11, 32);
    core::free(view, block, 32);
    core::unpoison(block, 32); // the arena's, which no block holds
    PYCO_SCRIPT_CHECK(context, _all_bytes(block, 32, 0xDD));
    core::destroy(&tracking);
    core::destroy(&arena);
}

void tracking_fills_what_nothing_wrote(test::context_t *context)
{
    // A new block, and what a growth adds, which starts where the block's guard stood; what was written stays.
    core::tracking_allocator_t tracking = {};
    const allocator_t *view = core::allocator_of(&tracking);
    uint8_t *block = static_cast<uint8_t *>(core::allocate(view, 24));
    PYCO_SCRIPT_REQUIRE(context, block != nullptr);
    PYCO_SCRIPT_CHECK(context, _all_bytes(block, 24, 0xCD));
    _fill(block, 24, 4);
    uint8_t *grown = static_cast<uint8_t *>(core::reallocate(view, block, 24, 100));
    PYCO_SCRIPT_REQUIRE(context, grown != nullptr);
    PYCO_SCRIPT_CHECK(context, _filled(grown, 24, 4) && _all_bytes(grown + 24, 76, 0xCD));
    uint8_t *shrunk = static_cast<uint8_t *>(core::reallocate(view, grown, 100, 10));
    PYCO_SCRIPT_REQUIRE(context, shrunk != nullptr);
    PYCO_SCRIPT_CHECK(context, _filled(shrunk, 10, 4));
    core::free(view, shrunk, 10);
    PYCO_SCRIPT_CHECK(context, core::error_count(&tracking) == 0 && core::live_count(&tracking) == 0);
    core::destroy(&tracking);
}

// AQ586: a read past a block of a tracker's landed in its guard, which is the parent's block's own memory, so the
// address sanitizer let it pass on every suite. The guard is poisoned from the byte after the block on, at every size,
// after each of a block's changes, and the parent has all of it back.
void a_guard_is_poisoned_to_the_byte(test::context_t *context)
{
    alignas(16) static uint8_t buffer[4096];
    for (size_t size = 1; size <= 40; size++)
    {
        pyco_script::arena_t whole = {};
        initialize(&whole, buffer, sizeof(buffer));
        core::tracking_allocator_t tracking = {.parent = allocator_of(&whole)};
        const allocator_t *view = core::allocator_of(&tracking);
        uint8_t *block = static_cast<uint8_t *>(core::allocate(view, size));
        PYCO_SCRIPT_REQUIRE(context, block != nullptr);
        PYCO_SCRIPT_CHECK_EQUAL(context, test::open_bytes(block, size + 1, size), size);
        PYCO_SCRIPT_CHECK(context, test::closed(block + size, core::TRACKING_GUARD_SIZE / 2)); // all but what the sanitizer's 8 bytes leave open
        core::check(&tracking); // reads the guard
        PYCO_SCRIPT_CHECK_EQUAL(context, test::open_bytes(block, size + 1, size), size);
        tracking.fail_at = core::allocation_count(&tracking) + 1;
        PYCO_SCRIPT_CHECK(context, core::reallocate(view, block, size, size + 100) == nullptr); // refused by its number
        PYCO_SCRIPT_CHECK_EQUAL(context, test::open_bytes(block, size + 1, size), size);
        PYCO_SCRIPT_CHECK(context, core::reallocate(view, block, size, sizeof(buffer)) == nullptr); // refused by the parent
        PYCO_SCRIPT_CHECK_EQUAL(context, test::open_bytes(block, size + 1, size), size);
        uint8_t *grown = static_cast<uint8_t *>(core::reallocate(view, block, size, size + 23));
        PYCO_SCRIPT_REQUIRE(context, grown != nullptr);
        PYCO_SCRIPT_CHECK_EQUAL(context, test::open_bytes(grown, size + 24, size + 23), size + 23);
        uint8_t *shrunk = static_cast<uint8_t *>(core::reallocate(view, grown, size + 23, 1));
        PYCO_SCRIPT_REQUIRE(context, shrunk != nullptr);
        PYCO_SCRIPT_CHECK_EQUAL(context, test::open_bytes(shrunk, 2, 1), 1u);
        void *leaked = core::allocate(view, size); // given back by destroy
        PYCO_SCRIPT_REQUIRE(context, leaked != nullptr);
        core::free(view, shrunk, 1);
        PYCO_SCRIPT_CHECK_EQUAL(context, core::error_count(&tracking), 0u);
        core::destroy(&tracking);
        PYCO_SCRIPT_CHECK_EQUAL(context, test::open_bytes(buffer, sizeof(buffer), sizeof(buffer)), sizeof(buffer));
    }
    // A chunk of an arena that is never destroyed is given back by its tracker, which writes over the poison inside it.
    core::tracking_allocator_t tracking = {};
    core::arena_t abandoned = {.parent = core::allocator_of(&tracking)};
    PYCO_SCRIPT_REQUIRE(context, core::allocate(&abandoned, 8) != nullptr);
    core::destroy(&tracking);
    PYCO_SCRIPT_CHECK_EQUAL(context, core::live_count(&tracking), 0u);
}

// The same of an arena's chunks, whose blocks touch in every other build: a source's text and the next, a name and the
// next (AQ586). A block's bytes are open and no other, through a shrink, a move, a free, a rewind and a chunk's reuse,
// and the parent has every chunk back open.
void an_arenas_bytes_are_poisoned_but_its_blocks(test::context_t *context)
{
    alignas(16) static uint8_t buffer[32768];
    pyco_script::arena_t whole = {};
    initialize(&whole, buffer, sizeof(buffer));
    core::arena_t arena = {.parent = allocator_of(&whole), .first_chunk_size = 8192, .largest_chunk_size = 8192};
    const allocator_t *view = core::allocator_of(&arena);
    for (uint32_t round = 0; round < 2; round++) // the second in the first's chunk, taken again
    {
        uint8_t *first = static_cast<uint8_t *>(core::allocate(&arena, 3, 1));
        PYCO_SCRIPT_REQUIRE(context, first != nullptr);
        core::arena_marker_t marker = core::mark(&arena);
        uint8_t *from = nullptr;
        for (size_t size = 1; size <= 40; size++)
        {
            uint8_t *block = static_cast<uint8_t *>(core::allocate(&arena, size, size_t{1} << size % 7));
            PYCO_SCRIPT_REQUIRE(context, block != nullptr);
            PYCO_SCRIPT_CHECK_EQUAL(context, test::open_bytes(block, size + 1, size), size);
            PYCO_SCRIPT_CHECK(context, test::closed(block - 1, 1) && test::closed(block + size, 1));
            from = from ? from : block;
        }
        uint8_t *last = static_cast<uint8_t *>(core::allocate(view, 9));
        PYCO_SCRIPT_REQUIRE(context, last != nullptr);
        PYCO_SCRIPT_CHECK(context, core::reallocate(view, last, 9, 70) == last); // in place, the gap moved after it
        PYCO_SCRIPT_CHECK_EQUAL(context, test::open_bytes(last, 71, 70), 70u);
        PYCO_SCRIPT_CHECK(context, core::reallocate(view, last, 70, 21) == last);
        PYCO_SCRIPT_CHECK_EQUAL(context, test::open_bytes(last, 22, 21), 21u);
        uint8_t *moved = static_cast<uint8_t *>(core::reallocate(view, last, 21, 60)); // shrunk, so no longer at the arena's end
        PYCO_SCRIPT_REQUIRE(context, moved != nullptr && moved != last);
        PYCO_SCRIPT_CHECK_EQUAL(context, test::open_bytes(moved, 61, 60), 60u);
        PYCO_SCRIPT_CHECK(context, test::closed(last, 70));
        core::free(view, moved, 60);
        PYCO_SCRIPT_CHECK(context, test::closed(moved, 60));
        core::rewind(&arena, marker);
        PYCO_SCRIPT_CHECK_EQUAL(context, test::open_bytes(first, 4, 3), 3u);
        PYCO_SCRIPT_CHECK(context, test::closed(from - 8, 1024));
        // One past the largest chunk's size has a chunk of its own, which ends where it does: no room for a gap there,
        // and the next block takes another chunk.
        uint8_t *large = static_cast<uint8_t *>(core::allocate(&arena, 8192, 1));
        PYCO_SCRIPT_REQUIRE(context, large != nullptr && core::allocate(&arena, 1, 1) != nullptr);
        PYCO_SCRIPT_CHECK_EQUAL(context, test::open_bytes(large, 8192, 8192), 8192u);
        core::reset(&arena);
        PYCO_SCRIPT_CHECK(context, test::closed(first, 1024) && test::closed(large, 8192));
    }
    PYCO_SCRIPT_REQUIRE(context, core::allocate(&arena, 100) != nullptr); // given back with its chunk
    core::destroy(&arena);
    PYCO_SCRIPT_CHECK_EQUAL(context, test::open_bytes(buffer, sizeof(buffer), sizeof(buffer)), sizeof(buffer));
}

void case_allocator_is_tracked(test::context_t *context)
{
    // Every case allocates from the runner's tracker; one that frees what it allocates passes, which the runner's own
    // suite shows the other way round.
    void *block = core::allocate(context->allocator, 48);
    PYCO_SCRIPT_REQUIRE(context, block != nullptr);
    core::free(context->allocator, block, 48);
}
