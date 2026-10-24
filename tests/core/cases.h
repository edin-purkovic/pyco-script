#pragma once
// core/cases.h - the cases of pyco-core-tests that live outside run_tests.cpp, which lists every case in its table.

#include "test/test.h"

// core/allocation_tests.cpp: the allocator wrappers, the heap, arenas and the tracking allocator.
void heap_malloc_alignment_holds_the_default(pyco::test::context_t *context);
void heap_aligns_every_alignment(pyco::test::context_t *context);
void reallocate_without_a_reallocate_copies(pyco::test::context_t *context);
void huge_requests_are_refused(pyco::test::context_t *context);
void arena_zero_value_uses_the_heap(pyco::test::context_t *context);
void arena_aligns_every_alignment(pyco::test::context_t *context);
void arena_growth_never_moves_a_block(pyco::test::context_t *context);
void arena_large_request_gets_its_own_chunk(pyco::test::context_t *context);
void arena_rewind_reuses_its_chunks(pyco::test::context_t *context);
void arena_rewind_fills_released_memory(pyco::test::context_t *context);
void arena_reallocates_its_last_block_in_place(pyco::test::context_t *context);
void arena_growth_in_place_stops_at_the_last_mark(pyco::test::context_t *context);
void arena_parent_failure_changes_nothing(pyco::test::context_t *context);
void tracking_counts_and_lists_leaks(pyco::test::context_t *context);
void tracking_records_misuse_without_passing_it_on(pyco::test::context_t *context);
void tracking_check_finds_damage_on_live_blocks(pyco::test::context_t *context);
void tracking_fail_at_fails_that_allocation(pyco::test::context_t *context);
void tracking_survives_churn(pyco::test::context_t *context);
void tracking_fills_freed_memory(pyco::test::context_t *context);
void case_allocator_is_tracked(pyco::test::context_t *context);
