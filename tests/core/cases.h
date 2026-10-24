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

// core/container_tests.cpp: arrays and views, the hash map, the pool, and allocator views.
void array_zero_value_uses_the_heap(pyco::test::context_t *context);
void array_grows_by_doubling(pyco::test::context_t *context);
void array_edits_keep_their_order(pyco::test::context_t *context);
void array_reserve_and_resize_are_exact(pyco::test::context_t *context);
void array_push_of_its_own_element(pyco::test::context_t *context);
void view_reads_and_writes_an_array(pyco::test::context_t *context);
void array_in_an_arena_grows_in_place(pyco::test::context_t *context);
void array_refusal_changes_nothing(pyco::test::context_t *context);
void hash_map_zero_value_is_empty(pyco::test::context_t *context);
void hash_map_inserts_finds_and_removes(pyco::test::context_t *context);
void hash_map_matches_a_model(pyco::test::context_t *context);
void hash_map_iteration_is_the_same_for_the_same_seed(pyco::test::context_t *context);
void hash_map_takes_keys_of_every_kind(pyco::test::context_t *context);
void hash_map_refusal_changes_nothing(pyco::test::context_t *context);
void hash_map_counts_only_changes_that_move_entries(pyco::test::context_t *context);
void hash_map_iteration_allows_replacing_values(pyco::test::context_t *context);
void hash_map_grows_exactly_at_its_load_limit(pyco::test::context_t *context);
void hash_map_capacity_edges(pyco::test::context_t *context);
void pool_zero_value_and_null_handle(pyco::test::context_t *context);
void pool_refuses_stale_and_foreign_handles(pyco::test::context_t *context);
void pool_retires_a_slot_whose_generation_would_wrap(pyco::test::context_t *context);
void pool_slots_never_move(pyco::test::context_t *context);
void pool_matches_a_model(pyco::test::context_t *context);
void pool_refusal_changes_nothing(pyco::test::context_t *context);
void allocator_of_gives_each_allocator_its_own_view(pyco::test::context_t *context);
